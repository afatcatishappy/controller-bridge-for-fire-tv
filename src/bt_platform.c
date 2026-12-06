// bt_platform.c - Bluepad32 "platform" for the bridge (core 0, Bluetooth).
//
// - Publishes every Bluetooth gamepad as a source (bridge_shared.h).
// - Pairing window: new controllers are only accepted while it is open (60 s after power-up,
//   with no time limit while nothing is paired, and after Guide + Y). Paired controllers can
//   always reconnect. Scanning stays on all the time, because Bluetooth LE controllers (Steam
//   Controller) need it to reconnect; unpaired devices are simply ignored.
// - Runs requests from core 1 (rumble, trackpad pulses, player LEDs, pairing, forget).
// - Feeds the watchdog while both cores are running.
#include <string.h>

#include <btstack.h>
#include <pico/cyw43_arch.h>
#include <uni.h>

#include "bridge_diag.h"
#include "bridge_shared.h"
#include "bridge_steam.h"
#include "hardware/watchdog.h"
#include "pico/time.h"
#include "settings.h"

#define TICK_MS 5
#define HEARTBEAT_LIMIT_MS 1000
#define RAD_TO_RAW (57.29578f * 16.384f)  // rad/s -> Steam raw gyro units (16.384 per degree/s)

static btstack_timer_source_t tick_timer;
static uint32_t conn_ids[SRC_BT_COUNT];
static uint32_t seqs[SRC_BT_COUNT];
static bool published[SRC_BT_COUNT];
static uint32_t next_conn_id = 0x10000;  // USB pads count from 1; never the same value

static bool has_bonds;
static uint32_t pairing_until_ms;
static bool led_state;

static uint32_t now_ms(void) {
    return to_ms_since_boot(get_absolute_time());
}

// ----- Pairings -----
static bool le_bonded(const bd_addr_t addr) {
    for (int i = 0; i < le_device_db_max_count(); i++) {
        int type = (int)BD_ADDR_TYPE_UNKNOWN;
        bd_addr_t a;
        le_device_db_info(i, &type, a, NULL);
        if (type != (int)BD_ADDR_TYPE_UNKNOWN && memcmp(a, addr, sizeof(bd_addr_t)) == 0)
            return true;
    }
    return false;
}

static bool is_bonded(bd_addr_t addr) {
    link_key_t key;
    link_key_type_t type;
    if (gap_get_link_key_for_bd_addr(addr, key, &type))
        return true;
    return le_bonded(addr);
}

static void refresh_bonds(void) {
    int n = 0;
    for (int i = 0; i < le_device_db_max_count(); i++) {
        int type = (int)BD_ADDR_TYPE_UNKNOWN;
        bd_addr_t a;
        le_device_db_info(i, &type, a, NULL);
        if (type != (int)BD_ADDR_TYPE_UNKNOWN)
            n++;
    }
    btstack_link_key_iterator_t it;
    if (gap_link_key_iterator_init(&it)) {
        bd_addr_t a;
        link_key_t key;
        link_key_type_t type;
        while (gap_link_key_iterator_get_next(&it, a, key, &type))
            n++;
        gap_link_key_iterator_done(&it);
    }
    has_bonds = n > 0;
}

static bool pairing_open(uint32_t now) {
    return !has_bonds || (int32_t)(pairing_until_ms - now) > 0;
}

// ----- Platform callbacks -----
static void plat_init(int argc, const char** argv) {
    (void)argc;
    (void)argv;
    bridge_steam_gyro_enable = GYRO_AIMING;
    bridge_steam_dpad_diagonal_deg = DPAD_DIAGONAL_DEGREES;
    bridge_steam_dpad_deadzone_pct = DPAD_CENTER_DEADZONE_PERCENT;
    bridge_steam_dpad_rotation_deg = DPAD_PAD_ROTATION_DEGREES;
    bridge_steam_dpad_hysteresis_deg = DPAD_HYSTERESIS_DEGREES;
}

static void tick(btstack_timer_source_t* ts);

static void plat_on_init_complete(void) {
    refresh_bonds();
    pairing_until_ms = now_ms() + PAIRING_WINDOW_MS;
    logi("Bridge: Bluetooth ready, %s; accepting new controllers for %d s%s\n",
         has_bonds ? "pairings stored" : "nothing paired", PAIRING_WINDOW_MS / 1000,
         has_bonds ? "" : " (no limit until one is paired)");
    uni_bt_start_scanning_and_autoconnect_unsafe();
    uni_bt_allow_incoming_connections(true);
    cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 0);

    btstack_run_loop_set_timer_handler(&tick_timer, tick);
    btstack_run_loop_set_timer(&tick_timer, TICK_MS);
    btstack_run_loop_add_timer(&tick_timer);

    watchdog_enable(WATCHDOG_MS, true);
    diag_stage(0, 5);
}

// Ignored devices keep advertising several times a second: log each one once a minute.
static bool log_ignored_now(const bd_addr_t addr) {
    static struct {
        bd_addr_t addr;
        uint32_t ms;
    } seen[8];
    static int next;
    uint32_t now = now_ms();
    for (int i = 0; i < 8; i++) {
        if (bd_addr_cmp(seen[i].addr, addr) == 0 && seen[i].ms != 0) {
            if (now - seen[i].ms < 60000)
                return false;
            seen[i].ms = now;
            return true;
        }
    }
    bd_addr_copy(seen[next].addr, addr);
    seen[next].ms = now ? now : 1;
    next = (next + 1) % 8;
    return true;
}

// Keyboards and mice dropped this session (BT_DROP_KEYBOARDS_AND_MICE)
static bd_addr_t dropped[8];
static int dropped_count;

static bool was_dropped(const bd_addr_t addr) {
    for (int i = 0; i < dropped_count; i++)
        if (bd_addr_cmp(dropped[i], addr) == 0)
            return true;
    return false;
}

// Deletes the stored pairing of one device (BR/EDR link key and LE bonding).
static void forget_device(const bd_addr_t addr) {
    gap_drop_link_key_for_bd_addr((uint8_t*)addr);
    for (int i = 0; i < le_device_db_max_count(); i++) {
        int type = (int)BD_ADDR_TYPE_UNKNOWN;
        bd_addr_t a;
        le_device_db_info(i, &type, a, NULL);
        if (type != (int)BD_ADDR_TYPE_UNKNOWN && bd_addr_cmp(a, addr) == 0)
            le_device_db_remove(i);
    }
}

static uni_error_t plat_on_device_discovered(bd_addr_t addr, const char* name, uint16_t cod, uint8_t rssi) {
    (void)rssi;
    (void)cod;
    const char* n = name ? name : "";
    if (is_bonded(addr)) {
        logi("Bridge: paired controller %s '%s' found\n", bd_addr_to_str(addr), n);
        return UNI_ERROR_SUCCESS;
    }
    // Keyboards and mice are judged after connecting (plat_on_device_ready), not from what
    // they advertise: the Steam Controller advertises itself as a mouse (pico-1.0 to 1.3
    // ignored it for that reason). One already dropped stays ignored until a restart.
    if (was_dropped(addr)) {
        if (log_ignored_now(addr))
            logi("Bridge: %s '%s' ignored (keyboard or mouse, dropped earlier)\n", bd_addr_to_str(addr), n);
        return UNI_ERROR_IGNORE_DEVICE;
    }
    if (pairing_open(now_ms())) {
        logi("Bridge: new controller %s '%s' accepted (pairing window open)\n", bd_addr_to_str(addr), n);
        return UNI_ERROR_SUCCESS;
    }
    if (log_ignored_now(addr))
        logi("Bridge: new controller %s '%s' ignored (pairing window closed; hold Guide + Y 3 s to open it)\n",
             bd_addr_to_str(addr), n);
    return UNI_ERROR_IGNORE_DEVICE;
}

static void plat_on_device_connected(uni_hid_device_t* d) {
    logi("Bridge: controller %s connected, setting up\n", bd_addr_to_str(d->conn.btaddr));
}

static void unpublish(int idx) {
    if (!published[idx])
        return;
    published[idx] = false;
    src_state_t st;
    memset(&st, 0, sizeof(st));
    src_publish(SRC_BT_FIRST + idx, &st);
}

static void plat_on_device_disconnected(uni_hid_device_t* d) {
    logi("Bridge: controller %s disconnected\n", bd_addr_to_str(d->conn.btaddr));
    int idx = uni_hid_device_get_idx_for_instance(d);
    if (idx >= 0 && idx < SRC_BT_COUNT)
        unpublish(idx);
}

static uni_error_t plat_on_device_ready(uni_hid_device_t* d) {
    if (BT_DROP_KEYBOARDS_AND_MICE &&
        (d->controller_type == CONTROLLER_TYPE_GenericKeyboard || d->controller_type == CONTROLLER_TYPE_GenericMouse)) {
        logi("Bridge: %s '%s' is a %s, not a controller: dropped and its pairing deleted\n",
             bd_addr_to_str(d->conn.btaddr), d->name,
             d->controller_type == CONTROLLER_TYPE_GenericKeyboard ? "keyboard" : "mouse");
        if (!was_dropped(d->conn.btaddr) && dropped_count < (int)(sizeof(dropped) / sizeof(dropped[0])))
            bd_addr_copy(dropped[dropped_count++], d->conn.btaddr);
        forget_device(d->conn.btaddr);
        refresh_bonds();
        return UNI_ERROR_IGNORE_DEVICE;  // Bluepad32 disconnects and deletes it
    }
    logi("Bridge: controller %s '%s' ready%s\n", bd_addr_to_str(d->conn.btaddr), d->name,
         bridge_steam_get_pads(d, &(bridge_steam_pads_t){0}) ? " (Steam Controller: Start + Select = lizard mode)" : "");
    refresh_bonds();  // a new controller may just have been paired
    return UNI_ERROR_SUCCESS;
}

static int16_t axis16(int32_t v) {  // Bluepad32 -512..511 -> -32767..32767
    int32_t o = v * 32767 / 511;
    if (o > 32767)
        o = 32767;
    if (o < -32767)
        o = -32767;
    return (int16_t)o;
}

static uint16_t trig10(int32_t v) {
    if (v < 0)
        return 0;
    if (v > 1023)
        return 1023;
    return (uint16_t)v;
}

static void plat_on_controller_data(uni_hid_device_t* d, uni_controller_t* ctl) {
    if (ctl->klass != UNI_CONTROLLER_CLASS_GAMEPAD)
        return;
    int idx = uni_hid_device_get_idx_for_instance(d);
    if (idx < 0 || idx >= SRC_BT_COUNT)
        return;
    if (!published[idx]) {
        published[idx] = true;
        conn_ids[idx] = next_conn_id++;
        seqs[idx] = 0;
        logi("Bridge: Bluetooth controller %d connected\n", idx);
    }

    const uni_gamepad_t* gp = &ctl->gamepad;
    src_state_t st;
    memset(&st, 0, sizeof(st));
    st.connected = true;
    st.conn_id = conn_ids[idx];
    st.seq = ++seqs[idx];
    if (st.seq == 0)
        st.seq = seqs[idx] = 1;
    pad_input_t* in = &st.in;
    in->lx = axis16(gp->axis_x);
    in->ly = axis16(gp->axis_y);
    in->rx = axis16(gp->axis_rx);
    in->ry = axis16(gp->axis_ry);
    in->lt = trig10(gp->brake);
    in->rt = trig10(gp->throttle);
    in->dpad = gp->dpad & 0x0f;  // same bit order as PAD_DPAD_*

    uint32_t b = 0;
    uint16_t bb = gp->buttons;
    if (bb & BUTTON_A) b |= PAD_A;
    if (bb & BUTTON_B) b |= PAD_B;
    if (bb & BUTTON_X) b |= PAD_X;
    if (bb & BUTTON_Y) b |= PAD_Y;
    if (bb & BUTTON_SHOULDER_L) b |= PAD_LB;
    if (bb & BUTTON_SHOULDER_R) b |= PAD_RB;
    if (bb & BUTTON_TRIGGER_L) b |= PAD_L2;
    if (bb & BUTTON_TRIGGER_R) b |= PAD_R2;
    if (bb & BUTTON_THUMB_L) b |= PAD_L3;
    if (bb & BUTTON_THUMB_R) b |= PAD_R3;
    if (bb & BRIDGE_STEAM_GRIP_LEFT) b |= PAD_GRIP_L;
    if (bb & BRIDGE_STEAM_GRIP_RIGHT) b |= PAD_GRIP_R;
    if (gp->misc_buttons & MISC_BUTTON_SELECT) b |= PAD_BACK;
    if (gp->misc_buttons & MISC_BUTTON_START) b |= PAD_START;
    if (gp->misc_buttons & MISC_BUTTON_SYSTEM) b |= PAD_GUIDE;
    in->buttons = b;
    in->has_trigger_clicks = true;
    in->battery = ctl->battery;

    bridge_steam_pads_t pads;
    if (bridge_steam_get_pads(d, &pads)) {
        st.kind = SRC_KIND_BT_STEAM;
        in->has_pads = true;
        in->rpad_x = pads.rpad_total_x;
        in->rpad_y = pads.rpad_total_y;
        in->lpad_x = pads.lpad_total_x;
        in->lpad_y = pads.lpad_total_y;
        in->rpad_touch = pads.rpad_touch;
        in->lpad_touch = pads.lpad_touch;
        in->has_gyro = bridge_steam_gyro_enable;
        in->gyro_pitch = (int32_t)(gp->gyro[0] * RAD_TO_RAW);
        in->gyro_yaw = (int32_t)(gp->gyro[1] * RAD_TO_RAW);
    } else {
        st.kind = SRC_KIND_BT;
    }
    src_publish(SRC_BT_FIRST + idx, &st);
}

static const uni_property_t* plat_get_property(uni_property_idx_t idx) {
    (void)idx;
    return NULL;
}

static void plat_on_oob_event(uni_platform_oob_event_t event, void* data) {
    (void)event;
    (void)data;  // the Guide button is handled on core 1
}

// ----- Requests from core 1 -----
static uni_hid_device_t* ready_device(int idx) {
    if (idx < 0 || idx >= SRC_BT_COUNT)
        return NULL;
    uni_hid_device_t* d = uni_hid_device_get_instance_for_idx(idx);
    if (d == NULL || uni_bt_conn_get_state(&d->conn) != UNI_BT_CONN_STATE_DEVICE_READY)
        return NULL;
    return d;
}

static void handle_cmd(const btcmd_t* c) {
    uni_hid_device_t* d;
    switch (c->type) {
        case BTCMD_RUMBLE:
            d = ready_device(c->dev);
            if (d == NULL)
                break;
            if (bridge_steam_get_pads(d, &(bridge_steam_pads_t){0}))
                bridge_steam_haptic(d, c->a, c->a, c->ms);
            else if (d->report_parser.play_dual_rumble != NULL)
                d->report_parser.play_dual_rumble(d, 0, c->ms, c->a, c->a);
            break;
        case BTCMD_STEAM_HAPTIC:
            d = ready_device(c->dev);
            if (d != NULL)
                bridge_steam_haptic(d, c->a, c->b, c->ms);
            break;
        case BTCMD_STEAM_TICK:
            d = ready_device(c->dev);
            if (d != NULL)
                bridge_steam_tick(d, c->a != 0, c->b != 0, c->ms);
            break;
        case BTCMD_PLAYER_LEDS:
            d = ready_device(c->dev);
            if (d != NULL && d->report_parser.set_player_leds != NULL)
                d->report_parser.set_player_leds(d, c->a);
            break;
        case BTCMD_PAIRING_OPEN:
            pairing_until_ms = now_ms() + c->ms;
            logi("Bridge: accepting new controllers for %u s\n", (unsigned)(c->ms / 1000));
            break;
        case BTCMD_FORGET_ALL:
            uni_bt_del_keys_unsafe();
            refresh_bonds();
            logi("Bridge: all Bluetooth pairings forgotten\n");
            break;
        default:
            break;
    }
}

static void tick(btstack_timer_source_t* ts) {
    uint32_t now = now_ms();
    static bool first_tick = true;
    if (first_tick) {
        diag_stage(0, 6);
        first_tick = false;
    }

    // Watchdog: only fed while core 1 is running too
    if ((int32_t)(now - core1_heartbeat_ms) < HEARTBEAT_LIMIT_MS)
        watchdog_update();

    btcmd_t c;
    for (int n = 0; n < 8 && btcmd_pop(&c); n++)
        handle_cmd(&c);

    bool open = pairing_open(now);
    if (open != bt_pairing_open) {
        bt_pairing_open = open;
        if (!open)
            logi("Bridge: pairing window closed\n");
    }

    if (STATUS_LED_ENABLED) {
        bool any = false;
        for (int i = 0; i < SRC_BT_COUNT; i++)
            any |= published[i];
        bool on = open ? ((now / 250) % 2) != 0 : any;
        if (on != led_state) {
            led_state = on;
            cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, on);
        }
    }

    btstack_run_loop_set_timer(ts, TICK_MS);
    btstack_run_loop_add_timer(ts);
}

struct uni_platform* bridge_bt_platform(void) {
    static struct uni_platform plat = {
        .name = "Controller Bridge",
        .init = plat_init,
        .on_init_complete = plat_on_init_complete,
        .on_device_discovered = plat_on_device_discovered,
        .on_device_connected = plat_on_device_connected,
        .on_device_disconnected = plat_on_device_disconnected,
        .on_device_ready = plat_on_device_ready,
        .on_oob_event = plat_on_oob_event,
        .on_controller_data = plat_on_controller_data,
        .get_property = plat_get_property,
    };
    return &plat;
}
