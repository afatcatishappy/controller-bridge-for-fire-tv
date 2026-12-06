// players.cpp - turns every connected controller (Bluetooth or wired) into a player's USB
// gamepad, plus the keyboard, mouse and media keys. Core 1 only.
//
// Per controller ("source"):
//   - a player number (slot): the lowest free one when it connects; Guide + LB / RB moves it
//     (swapping with whoever has that number). Shown on Xbox 360 ring lights, or by buzzing
//     once per player number on other controllers.
//   - stick centering at connect, dead zone, trigger handling, button mapping.
//   - the Guide button functions (Home, volume, play/pause, pairing, forget pairings).
//   - lizard mode on Steam Controllers (Start + Select): mouse, scroll and a few keys.
//   - gyro aiming on Steam Controllers (hold both grips; one grip alone is its button).
//   - low-battery warning.
// Also: turning off Xbox 360 wireless pads while the Fire TV sleeps, and waking the Fire TV.
#include "players.h"

#include <stdio.h>
#include <string.h>

#include "bridge_shared.h"
#include "lizard.h"
#include "settings.h"
#include "usb_device.h"
#include "xinput_host.h"

// ----- Constants from settings.h -----
static const int32_t STICK_DEADZONE = 32767 * STICK_DEADZONE_PERCENT / 100;
static const int32_t CENTER_MAX = 32767 * STICK_CENTER_MAX_PERCENT / 100;
static const int TRIGGER_PRESS_LEVEL = 1023 * TRIGGER_PRESS_PERCENT / 100;
static const int TRIGGER_RELEASE_LEVEL = 1023 * TRIGGER_RELEASE_PERCENT / 100;
static const int32_t ARROW_PRESS = 32767 * LIZARD_ARROW_PERCENT / 100;
static const int32_t ARROW_RELEASE = ARROW_PRESS * 4 / 5;

static const GyroConfig GYRO_CONFIG = {GYRO_FULL_STICK_DPS, GYRO_MIN_STICK_PERCENT / 100.0f, GYRO_DEADZONE_DPS,
                                       GYRO_INVERT_X, GYRO_INVERT_Y};
// Pad units per mouse count at 100 % speed (one pad width is about 1,250 counts)
static const float PAD_UNITS_PER_COUNT = 52.0f;
static const ScrollConfig SCROLL_CONFIG = {LIZARD_SCROLL_STEP, LIZARD_SCROLL_NATURAL, LIZARD_SCROLL_HORIZONTAL};
static const PointerConfig POINTER_CONFIG = {
    PAD_UNITS_PER_COUNT * 100.0f / (LIZARD_MOUSE_SPEED > 0 ? LIZARD_MOUSE_SPEED : 100),
    LIZARD_TRACKBALL,
    0.3f,    // glide only after a flick of at least 0.3 counts per ms
    0.02f,   // glide stops below 0.02 counts per ms
    LIZARD_TRACKBALL_FRICTION <= 1 ? 0.997f : LIZARD_TRACKBALL_FRICTION == 2 ? 0.993f : 0.985f,  // friction
    40,      // the finger must have been moving within 40 ms of lifting off
    LIZARD_PRECISION_PERCENT / 100.0f,
    (float)LIZARD_PRECISION_SLOW,
    (float)LIZARD_PRECISION_FAST,
    LIZARD_SMOOTHING_PERCENT / 100.0f,
    (float)LIZARD_START_THRESHOLD,
    60       // still this long = at rest again
};

static const uint32_t CENTER_START_MS = 150;  // centering samples taken 150..400 ms after the first report
static const uint32_t CENTER_END_MS = 400;
static const uint32_t PLAYER_SHOW_DELAY_MS = 500;
static const uint32_t HOME_TAP_MS = 100;
static const uint32_t WAKEUP_GAP_MS = 1000;

// ----- Per-controller state -----
struct Pulses {
    uint8_t left = 0;
    uint8_t strength = 0;
    uint16_t onMs = 0, gapMs = 0;
    uint32_t nextMs = 0;
};

struct LizardState {
    bool on = false;
    uint16_t keys = 0;
    uint8_t mouseButtons = 0;
    PointerTracker pointer;
    ScrollTracker scroll;
    TickCounter rightTicks, leftTicks;
    bool stickRight = false, stickLeft = false, stickDown = false, stickUp = false;
};

struct Source {
    bool connected = false;
    uint32_t connId = 0;
    src_kind_t kind = SRC_KIND_NONE;
    int slot = -1;
    pad_input_t in{};
    uint32_t lastSeq = 0;
    bool haveReport = false;
    uint32_t firstReportMs = 0;
    uint32_t waitingSinceMs = 0;

    // stick centering
    bool centerDone = false;
    int32_t sum[4] = {0, 0, 0, 0};
    int32_t samples = 0;
    int32_t off[4] = {0, 0, 0, 0};  // lx, ly, rx, ry

    // Guide button
    bool guideDown = false;
    uint32_t guideSinceMs = 0;
    bool guideUsed = false;
    uint32_t guideTapUntilMs = 0;
    bool guideTapActive = false;
    uint32_t homeUntilMs = 0;
    bool homeActive = false;
    uint16_t mediaKey = 0;
    uint32_t prevLbRb = 0;
    bool yHeld = false;
    uint32_t ySinceMs = 0;
    uint8_t pairStage = 0;
    uint32_t suppressButtons = 0;  // combo buttons kept from the game until released
    uint8_t suppressDpad = 0;

    // game mode
    bool l2Down = false, r2Down = false;
    ComboFilter combo;
    LizardState lizard;
    ComboFilter grips;     // both grips together = gyro aiming
    bool gyroOn = false;

    // feedback
    Pulses pulses;
    bool batteryLow = false;
    uint32_t batteryWarnMs = 0;
    bool prevAnyInput = false;
};

static Source sources[SRC_COUNT];
static int slotOwner[PLAYER_SLOTS];

// Shared outputs
static gamepad_report_t sentPad[PLAYER_SLOTS];
static bool sentPadValid[PLAYER_SLOTS];
static uint32_t lastMountCount = 0xffffffffu;
static uint16_t sentKeys = 0;
static uint8_t sentMouseButtons = 0;
static uint16_t sentConsumer = 0;
static bool comboOutputsValid = false;
static int32_t pendX = 0, pendY = 0, pendWheel = 0, pendPan = 0;

static uint32_t lastRunMs = 0;
static bool asleep = false;
static uint32_t asleepSinceMs = 0;
static bool wirelessPoweredOff = false;
static uint32_t lastWakeupMs = 0;

// ----- Helpers -----
static bool isBt(int src) {
    return src >= SRC_BT_FIRST && src < SRC_BT_FIRST + SRC_BT_COUNT;
}

static bool isSteam(const Source& s) {
    return s.kind == SRC_KIND_BT_STEAM && s.in.has_pads;
}

static int16_t clampAxis(int32_t v) {
    if (v > 32767)
        return 32767;
    if (v < -32767)
        return -32767;
    return (int16_t)v;
}

static int32_t recenter(int32_t v, int32_t off) {
    if (off == 0)
        return v;
    int32_t d = v - off;
    if (d > 0)
        return d * 32767 / (32767 - off);
    return d * 32767 / (32767 + off);
}

static int16_t deadzone(int32_t v) {
    int32_t mag = v < 0 ? -v : v;
    if (mag <= STICK_DEADZONE)
        return 0;
    int32_t out = (mag - STICK_DEADZONE) * 32767 / (32767 - STICK_DEADZONE);
    if (out > 32767)
        out = 32767;
    return (int16_t)(v < 0 ? -out : out);
}

static uint8_t dpadToHat(uint8_t d) {
    bool up = d & PAD_DPAD_UP, down = d & PAD_DPAD_DOWN, left = d & PAD_DPAD_LEFT, right = d & PAD_DPAD_RIGHT;
    if (up && right) return HAT_NE;
    if (up && left) return HAT_NW;
    if (down && right) return HAT_SE;
    if (down && left) return HAT_SW;
    if (up) return HAT_N;
    if (down) return HAT_S;
    if (right) return HAT_E;
    if (left) return HAT_W;
    return HAT_C;
}

static gamepad_report_t neutralReport() {
    gamepad_report_t r;
    memset(&r, 0, sizeof(r));
    r.hat = HAT_C;
    return r;
}

static bool timeReached(uint32_t now, uint32_t t) {
    return (int32_t)(now - t) >= 0;
}

// ----- Feedback (buzz / rumble / trackpad pulses) -----
static void pulseOnce(int src, const Source& s, uint8_t strength, uint16_t ms) {
    if (isBt(src)) {
        btcmd_t c = {};
        c.dev = (uint8_t)(src - SRC_BT_FIRST);
        c.ms = ms;
        if (s.kind == SRC_KIND_BT_STEAM) {
            c.type = BTCMD_STEAM_HAPTIC;
            c.a = strength;
            c.b = strength;
        } else {
            c.type = BTCMD_RUMBLE;
            c.a = strength;
        }
        btcmd_push(&c);
    } else {
        xinput_rumble(src, strength, ms);
    }
}

static void startPulses(Source& s, uint8_t count, uint16_t onMs, uint16_t gapMs, uint32_t startMs) {
    s.pulses.left = count;
    s.pulses.strength = FEEDBACK_STRENGTH;
    s.pulses.onMs = onMs;
    s.pulses.gapMs = gapMs;
    s.pulses.nextMs = startMs;
}

static void servicePulses(int src, Source& s, uint32_t now) {
    if (s.pulses.left == 0 || !timeReached(now, s.pulses.nextMs))
        return;
    pulseOnce(src, s, s.pulses.strength, s.pulses.onMs);
    s.pulses.left--;
    s.pulses.nextMs = now + s.pulses.onMs + s.pulses.gapMs;
}

// Show the player number: ring lights on Xbox 360 pads, LEDs where Bluetooth pads have them,
// and one buzz per player number on the others.
static void showPlayer(int src, Source& s, uint32_t when) {
    if (s.kind == SRC_KIND_X360_WIRED || s.kind == SRC_KIND_X360_WIRELESS) {
        xinput_show_player(src, s.slot);
        return;
    }
    if (isBt(src) && s.slot >= 0) {
        btcmd_t c = {};
        c.type = BTCMD_PLAYER_LEDS;
        c.dev = (uint8_t)(src - SRC_BT_FIRST);
        c.a = (uint8_t)(1u << s.slot);
        btcmd_push(&c);
    }
    if (PLAYER_NUMBER_BUZZ && s.slot >= 0)
        startPulses(s, (uint8_t)(s.slot + 1), 120, 180, when);
}

// ----- Player numbers -----
static void assignWaiting(uint32_t now) {
    for (int slot = 0; slot < PLAYER_SLOTS; slot++) {
        if (slotOwner[slot] >= 0)
            continue;
        // the source that has waited longest
        int best = -1;
        for (int i = 0; i < SRC_COUNT; i++) {
            Source& s = sources[i];
            if (s.connected && s.slot < 0 &&
                (best < 0 || (int32_t)(s.waitingSinceMs - sources[best].waitingSinceMs) < 0))
                best = i;
        }
        if (best < 0)
            return;
        slotOwner[slot] = best;
        sources[best].slot = slot;
        showPlayer(best, sources[best], now + PLAYER_SHOW_DELAY_MS);
    }
}

static void moveSlot(int src, int dir, uint32_t now) {
    Source& s = sources[src];
    if (s.slot < 0 || PLAYER_SLOTS < 2)
        return;
    int target = (s.slot + dir + PLAYER_SLOTS) % PLAYER_SLOTS;
    int other = slotOwner[target];
    slotOwner[target] = src;
    slotOwner[s.slot] = other;
    if (other >= 0) {
        sources[other].slot = s.slot;
        showPlayer(other, sources[other], now);
    }
    s.slot = target;
    showPlayer(src, s, now);
    assignWaiting(now);  // the old number may now be free for a controller without one
}

// ----- Connect / disconnect -----
static void onConnect(int src, const src_state_t& st, uint32_t now) {
    Source& s = sources[src];
    s = Source();
    s.connected = true;
    s.connId = st.conn_id;
    s.kind = st.kind;
    s.waitingSinceMs = now;
    assignWaiting(now);
    if (s.slot < 0)
        showPlayer(src, s, now);  // all player numbers taken; 360 ring light: "no player number"
    if (s.kind == SRC_KIND_X360_WIRELESS) {
        asleepSinceMs = now;  // a pad switched on while the Fire TV sleeps gets the full delay
        wirelessPoweredOff = false;
    }
}

static void onDisconnect(int src, uint32_t now) {
    Source& s = sources[src];
    if (s.slot >= 0 && slotOwner[s.slot] == src)
        slotOwner[s.slot] = -1;
    s = Source();
    assignWaiting(now);
}

// ----- Stick centering -----
static void centringUpdate(Source& s, bool newReport, uint32_t now) {
    if (s.centerDone)
        return;
    if (!STICK_CENTERING) {
        s.centerDone = true;
        return;
    }
    uint32_t age = now - s.firstReportMs;
    if (age < CENTER_START_MS)
        return;
    if (age < CENTER_END_MS) {
        if (newReport) {
            s.sum[0] += s.in.lx;
            s.sum[1] += s.in.ly;
            s.sum[2] += s.in.rx;
            s.sum[3] += s.in.ry;
            s.samples++;
        }
        return;
    }
    s.centerDone = true;
    if (s.samples == 0)
        return;
    for (int i = 0; i < 4; i++) {
        int32_t avg = s.sum[i] / s.samples;
        s.off[i] = (avg > CENTER_MAX || avg < -CENTER_MAX) ? 0 : avg;
    }
    // The Steam Controller's right "stick" is the trackpad (0 when not touched): never shift it.
    if (s.kind == SRC_KIND_BT_STEAM)
        s.off[2] = s.off[3] = 0;
}

// ----- Guide button -----
// Returns the buttons and D-pad the game should see, after taking out the Guide combos.
static void guideUpdate(int src, Source& s, uint32_t now, uint32_t& buttons, uint8_t& dpad) {
    const uint32_t COMBO_BUTTONS = PAD_LB | PAD_RB | PAD_Y;
    bool g = (buttons & PAD_GUIDE) != 0;

    if (g && !s.guideDown) {
        s.guideDown = true;
        s.guideSinceMs = now;
        s.guideUsed = false;
        s.prevLbRb = buttons & (PAD_LB | PAD_RB);  // already held: not a combo
        s.yHeld = false;
        s.pairStage = 0;
        // anything already held keeps going to the game, apart from the combo buttons
    }

    if (s.guideDown && !g) {
        s.guideDown = false;
        if (!s.guideUsed) {
            s.guideTapActive = true;
            s.guideTapUntilMs = now + GUIDE_TAP_MS;
        }
        s.mediaKey = 0;
    }

    if (s.guideDown) {
        // D-pad: media keys while held
        uint16_t media = 0;
        if (dpad & PAD_DPAD_UP) media = CONSUMER_VOLUME_UP;
        else if (dpad & PAD_DPAD_DOWN) media = CONSUMER_VOLUME_DOWN;
        else if (dpad & PAD_DPAD_LEFT) media = CONSUMER_MUTE;
        else if (dpad & PAD_DPAD_RIGHT) media = CONSUMER_PLAY_PAUSE;
        if (media)
            s.guideUsed = true;
        s.mediaKey = media;

        // LB / RB: move to the previous / next player number
        uint32_t lbrb = buttons & (PAD_LB | PAD_RB);
        uint32_t pressed = lbrb & ~s.prevLbRb;
        s.prevLbRb = lbrb;
        if (pressed & PAD_LB) {
            moveSlot(src, -1, now);
            s.guideUsed = true;
        }
        if (pressed & PAD_RB) {
            moveSlot(src, +1, now);
            s.guideUsed = true;
        }

        // Y held: pairing window, then forget all pairings
        if (buttons & PAD_Y) {
            if (!s.yHeld) {
                s.yHeld = true;
                s.ySinceMs = now;
                s.pairStage = 0;
            }
            s.guideUsed = true;
            uint32_t held = now - s.ySinceMs;
            if (held >= PAIRING_HOLD_MS && s.pairStage == 0) {
                s.pairStage = 1;
                btcmd_t c = {};
                c.type = BTCMD_PAIRING_OPEN;
                c.ms = PAIRING_WINDOW_MS > 65535 ? 65535 : PAIRING_WINDOW_MS;
                btcmd_push(&c);
                startPulses(s, 1, 400, 0, now);
                if (s.kind == SRC_KIND_X360_WIRED || s.kind == SRC_KIND_X360_WIRELESS)
                    xinput_led_code(src, 1);  // all blink, then the player number again
            }
            if (held >= FORGET_HOLD_MS && s.pairStage == 1) {
                s.pairStage = 2;
                btcmd_t c = {};
                c.type = BTCMD_FORGET_ALL;
                btcmd_push(&c);
                startPulses(s, 3, 150, 150, now);
                if (s.kind == SRC_KIND_X360_WIRED || s.kind == SRC_KIND_X360_WIRELESS)
                    xinput_led_code(src, 1);
            }
        } else {
            s.yHeld = false;
        }

        // Any other button: no Home and no Guide press for this hold
        uint32_t others = buttons & ~(PAD_GUIDE | COMBO_BUTTONS);
        if (others)
            s.guideUsed = true;

        // Guide alone, held: Fire TV Home
        if (!s.guideUsed && now - s.guideSinceMs >= GUIDE_HOME_MS) {
            s.guideUsed = true;
            s.homeActive = true;
            s.homeUntilMs = now + HOME_TAP_MS;
        }

        // Combo buttons pressed now stay away from the game until they are released
        s.suppressButtons |= buttons & COMBO_BUTTONS;
        s.suppressDpad |= dpad;
    }

    if (s.homeActive && timeReached(now, s.homeUntilMs))
        s.homeActive = false;
    if (s.guideTapActive && timeReached(now, s.guideTapUntilMs))
        s.guideTapActive = false;

    s.suppressButtons &= buttons;  // released buttons are free again
    s.suppressDpad &= dpad;
    buttons &= ~(s.suppressButtons | PAD_GUIDE);
    dpad &= (uint8_t)~s.suppressDpad;
    if (s.guideTapActive)
        buttons |= PAD_GUIDE;
}

// ----- Lizard mode (Steam Controller) -----
static void stickArrows(int32_t v, bool& neg, bool& pos) {
    pos = pos ? (v > ARROW_RELEASE) : (v > ARROW_PRESS);
    neg = neg ? (v < -ARROW_RELEASE) : (v < -ARROW_PRESS);
}

static void lizardSetMode(int src, Source& s, bool on) {
    LizardState& z = s.lizard;
    if (z.on == on)
        return;
    z = LizardState();
    z.on = on;
    s.l2Down = s.r2Down = false;
    s.grips = ComboFilter();
    s.gyroOn = false;
    printf("Bridge: player %d lizard mode %s\n", s.slot + 1, on ? "ON (mouse and keys)" : "off (gamepad)");
    if (HAPTIC_SWITCH_PULSE) {
        btcmd_t c = {};
        c.type = BTCMD_STEAM_HAPTIC;
        c.dev = (uint8_t)(src - SRC_BT_FIRST);
        c.a = c.b = HAPTIC_PULSE_STRENGTH;
        c.ms = on ? 120 : 40;  // long buzz = on, short = off
        btcmd_push(&c);
    }
}

static void lizardUpdate(int src, Source& s, uint32_t buttons, uint8_t dpad, bool startOut, bool selectOut,
                         uint32_t now) {
    LizardState& z = s.lizard;
    const pad_input_t& in = s.in;

    // Keys
    stickArrows(in.lx, z.stickLeft, z.stickRight);
    stickArrows(in.ly, z.stickUp, z.stickDown);  // up = negative
    uint16_t k = 0;
    if (z.stickRight || (dpad & PAD_DPAD_RIGHT)) k |= KEY_BIT_RIGHT;
    if (z.stickLeft || (dpad & PAD_DPAD_LEFT)) k |= KEY_BIT_LEFT;
    if (z.stickDown || (dpad & PAD_DPAD_DOWN)) k |= KEY_BIT_DOWN;
    if (z.stickUp || (dpad & PAD_DPAD_UP)) k |= KEY_BIT_UP;
    if (buttons & PAD_A) k |= KEY_BIT_ENTER;
    if ((buttons & PAD_B) || startOut) k |= KEY_BIT_ESCAPE;
    if (selectOut) k |= KEY_BIT_TAB;
    if (LIZARD_KEYBOARD_BUTTON && (buttons & PAD_Y)) k |= KEY_BIT_LEFT_CTRL | KEY_BIT_LEFT_ALT | KEY_BIT_O;
    z.keys = k;

    // Mouse buttons: trigger clicks, and the right trackpad click
    uint8_t mb = 0;
    if ((buttons & PAD_R2) || (LIZARD_RIGHT_PAD_CLICK && (buttons & PAD_R3))) mb |= MOUSE_BIT_LEFT;
    if (buttons & PAD_L2) mb |= MOUSE_BIT_RIGHT;
    z.mouseButtons = mb;

    // Pointer: finger movement on the right trackpad
    pointerUpdate(z.pointer, POINTER_CONFIG, in.rpad_x, in.rpad_y, in.rpad_touch, now, &pendX, &pendY);

    // Scrolling: swipes on the left trackpad
    int32_t wheel = 0, pan = 0;
    if (LIZARD_SCROLL) {
        scrollUpdate(z.scroll, SCROLL_CONFIG, in.lpad_x, in.lpad_y, in.lpad_touch, dpad != 0, &wheel, &pan);
        pendWheel += wheel;
        pendPan += pan;
    }

    // Trackball ticks: one light click per HAPTIC_TICK_COUNTS the cursor rolls (finger or
    // glide); one per scroll notch on the left pad
    if (HAPTIC_LIZARD_TICKS) {
        bool tickRight = false;
        if (z.pointer.travel >= HAPTIC_TICK_COUNTS && now - z.rightTicks.lastTickMs >= HAPTIC_TICK_GAP_MS) {
            z.pointer.travel -= HAPTIC_TICK_COUNTS;
            z.rightTicks.lastTickMs = now;
            tickRight = true;
        }
        if (z.pointer.travel > 2 * HAPTIC_TICK_COUNTS)
            z.pointer.travel = 2 * HAPTIC_TICK_COUNTS;  // no backlog of clicks
        bool tickLeft = (wheel != 0 || pan != 0) && now - z.leftTicks.lastTickMs >= HAPTIC_TICK_GAP_MS;
        if (tickLeft)
            z.leftTicks.lastTickMs = now;
        if (tickRight || tickLeft) {
            btcmd_t c = {};
            c.type = BTCMD_STEAM_TICK;
            c.dev = (uint8_t)(src - SRC_BT_FIRST);
            c.a = tickRight;
            c.b = tickLeft;
            c.ms = HAPTIC_TICK_PULSE_US;
            btcmd_push(&c);
        }
    }
}

// ----- Game mode -----
static gamepad_report_t gameReport(Source& s, uint32_t buttons, uint8_t dpad, uint32_t now) {
    const pad_input_t& in = s.in;
    gamepad_report_t r = neutralReport();
    int32_t rx = deadzone(recenter(in.rx, s.off[2]));
    int32_t ry = deadzone(recenter(in.ry, s.off[3]));
    r.x = deadzone(recenter(in.lx, s.off[0]));
    r.y = deadzone(recenter(in.ly, s.off[1]));
    r.brake = in.lt > 1023 ? 1023 : in.lt;
    r.accel = in.rt > 1023 ? 1023 : in.rt;
    r.hat = dpadToHat(dpad);

    bool gripL = buttons & PAD_GRIP_L;
    bool gripR = buttons & PAD_GRIP_R;

    // Gyro aiming: both grips pressed together and held = turning speed added to the right
    // stick, no grip buttons. One grip alone is its button, held back for the window to see
    // whether the other follows (the same filter as the Start + Select switch).
    if (GYRO_AIMING && isSteam(s) && in.has_gyro) {
        bool raw[2] = {gripL, gripR};
        bool out[2];
        if (comboUpdate(s.grips, raw, false, now, GYRO_GRIPS_WINDOW_MS, COMBO_TAP_MS, out))
            s.gyroOn = true;
        if (s.gyroOn && !(gripL && gripR))
            s.gyroOn = false;  // one grip let go: aiming stops; the other sends nothing until released
        gripL = out[0];
        gripR = out[1];
        if (s.gyroOn) {
            int32_t gx = 0, gy = 0;
            gyroToStick(GYRO_CONFIG, in.gyro_pitch, in.gyro_yaw, &gx, &gy);
            rx += gx;
            ry += gy;
        }
    }
    r.z = clampAxis(rx);
    r.rz = clampAxis(ry);

    // Digital triggers
    if (TRIGGER_USE_CLICK && in.has_trigger_clicks) {
        s.l2Down = buttons & PAD_L2;
        s.r2Down = buttons & PAD_R2;
    } else {
        s.l2Down = s.l2Down ? (in.lt >= TRIGGER_RELEASE_LEVEL) : (in.lt >= TRIGGER_PRESS_LEVEL);
        s.r2Down = s.r2Down ? (in.rt >= TRIGGER_RELEASE_LEVEL) : (in.rt >= TRIGGER_PRESS_LEVEL);
    }

    uint16_t b = 0;
    if (buttons & PAD_A) b |= 1u << GP_BTN_A;
    if (buttons & PAD_B) b |= 1u << GP_BTN_B;
    if (buttons & PAD_X) b |= 1u << GP_BTN_X;
    if (buttons & PAD_Y) b |= 1u << GP_BTN_Y;
    if (buttons & PAD_LB) b |= 1u << GP_BTN_L1;
    if (buttons & PAD_RB) b |= 1u << GP_BTN_R1;
    if (SEND_DIGITAL_TRIGGERS && s.l2Down) b |= 1u << GP_BTN_L2;
    if (SEND_DIGITAL_TRIGGERS && s.r2Down) b |= 1u << GP_BTN_R2;
    if (buttons & PAD_BACK) b |= 1u << GP_BTN_SELECT;
    if (buttons & PAD_START) b |= 1u << GP_BTN_START;
    if (buttons & PAD_GUIDE) b |= 1u << GP_BTN_MODE;
    if (buttons & PAD_L3) b |= 1u << GP_BTN_L3;
    if (buttons & PAD_R3) b |= 1u << GP_BTN_R3;
    // Steam grips -> C (left) and Z (right); Elite paddles P1 / P2 -> C / Z, P3 / P4 -> extras
    if (gripL || (buttons & PAD_P1)) b |= 1u << GP_BTN_C;
    if (gripR || (buttons & PAD_P2)) b |= 1u << GP_BTN_Z;
    if (GRIPS_ALSO_A_AND_X && gripL) b |= 1u << GP_BTN_A;
    if (GRIPS_ALSO_A_AND_X && gripR) b |= 1u << GP_BTN_X;
    r.buttons = b;
    uint8_t e = 0;
    if (buttons & PAD_P3) e |= 1u << GP_EXTRA_1;
    if (buttons & PAD_P4) e |= 1u << GP_EXTRA_2;
    r.extra = e;
    return r;
}

// Process one controller; returns its gamepad report (neutral in lizard mode).
static gamepad_report_t processSource(int src, Source& s, uint32_t now) {
    uint32_t buttons = s.in.buttons;
    uint8_t dpad = s.in.dpad;
    guideUpdate(src, s, now, buttons, dpad);

    // Start + Select: lizard mode switch (Steam Controllers only)
    bool startOut = buttons & PAD_START;
    bool selectOut = buttons & PAD_BACK;
    if (LIZARD_MODE_ALLOWED && isSteam(s)) {
        bool raw[2] = {startOut, selectOut};
        bool out[2];
        uint32_t others = buttons & ~(PAD_START | PAD_BACK);
        bool otherHeld = others != 0 || dpad != 0;
        if (comboUpdate(s.combo, raw, otherHeld, now, COMBO_WINDOW_MS, COMBO_TAP_MS, out))
            lizardSetMode(src, s, !s.lizard.on);
        startOut = out[0];
        selectOut = out[1];
    } else if (s.lizard.on) {
        s.lizard = LizardState();
    }
    buttons &= ~(PAD_START | PAD_BACK);
    if (startOut) buttons |= PAD_START;
    if (selectOut) buttons |= PAD_BACK;

    if (s.lizard.on) {
        lizardUpdate(src, s, buttons, dpad, startOut, selectOut, now);
        return neutralReport();
    }
    return gameReport(s, buttons, dpad, now);
}

// ----- Low battery -----
static void batteryUpdate(int src, Source& s, uint32_t now) {
    if (!LOW_BATTERY_WARNING)
        return;
    uint8_t b = s.in.battery;
    if (b == 0)
        return;  // unknown
    if (b > LOW_BATTERY_LEVEL + 10) {
        s.batteryLow = false;
        return;
    }
    if (b > LOW_BATTERY_LEVEL)
        return;
    if (!s.batteryLow || now - s.batteryWarnMs >= LOW_BATTERY_REPEAT_MS) {
        s.batteryLow = true;
        s.batteryWarnMs = now;
        startPulses(s, 3, 80, 120, now + 1000);
        if (s.kind == SRC_KIND_X360_WIRELESS)
            xinput_led_code(src, 15);  // blink once
    }
}

// ----- Sending -----
static void sendCombo(uint16_t keys, uint8_t mouseButtons, uint16_t consumer) {
    if (!comboOutputsValid) {
        sentKeys = 0xffff;  // force a send of everything
        sentMouseButtons = 0xff;
        sentConsumer = 0xffff;
        comboOutputsValid = true;
    }
    // One report per USB frame on this interface: keys first, then media keys, then the mouse.
    if (keys != sentKeys) {
        if (usbdev_keys_send(keys))
            sentKeys = keys;
        return;
    }
    if (consumer != sentConsumer) {
        if (usbdev_consumer_send(consumer))
            sentConsumer = consumer;
        return;
    }
    if (mouseButtons != sentMouseButtons || pendX || pendY || pendWheel || pendPan) {
        auto step = [](int32_t v) -> int8_t { return (int8_t)(v > 127 ? 127 : (v < -127 ? -127 : v)); };
        int8_t sx = step(pendX), sy = step(pendY), sw = step(pendWheel), sp = step(pendPan);
        if (usbdev_mouse_send(mouseButtons, sx, sy, sw, sp)) {
            sentMouseButtons = mouseButtons;
            pendX -= sx;
            pendY -= sy;
            pendWheel -= sw;
            pendPan -= sp;
        }
    }
}

static bool anyInput(const pad_input_t& in) {
    return in.buttons != 0 || in.dpad != 0;
}

// ----- Main -----
void players_init(void) {
    for (int i = 0; i < PLAYER_SLOTS; i++) {
        slotOwner[i] = -1;
        sentPadValid[i] = false;
    }
    for (int i = 0; i < SRC_COUNT; i++)
        sources[i] = Source();
}

void players_task(uint32_t now) {
    if (now == lastRunMs)
        return;
    lastRunMs = now;

    // Read every source; handle connects and disconnects
    for (int i = 0; i < SRC_COUNT; i++) {
        src_state_t st;
        src_read(i, &st);
        Source& s = sources[i];
        if (s.connected && (!st.connected || st.conn_id != s.connId)) {
            onDisconnect(i, now);
        }
        if (!s.connected && st.connected) {
            onConnect(i, st, now);
        }
        if (!s.connected)
            continue;
        bool newReport = st.seq != 0 && st.seq != s.lastSeq;
        if (newReport) {
            s.lastSeq = st.seq;
            s.in = st.in;
            s.kind = st.kind;  // a Steam Controller is only known once its first report arrives
            if (!s.haveReport) {
                s.haveReport = true;
                s.firstReportMs = now;
            }
        }
        if (s.haveReport)
            centringUpdate(s, newReport, now);
    }

    // USB host (re)started: send everything again
    uint32_t mc = usbdev_mount_count();
    if (mc != lastMountCount) {
        lastMountCount = mc;
        for (int i = 0; i < PLAYER_SLOTS; i++)
            sentPadValid[i] = false;
        comboOutputsValid = false;
    }

    // Each controller
    gamepad_report_t want[PLAYER_SLOTS];
    for (int i = 0; i < PLAYER_SLOTS; i++)
        want[i] = neutralReport();
    uint16_t keys = 0;
    uint8_t mouseButtons = 0;
    uint16_t consumer = 0;
    bool wake = false;

    for (int i = 0; i < SRC_COUNT; i++) {
        Source& s = sources[i];
        if (!s.connected)
            continue;
        servicePulses(i, s, now);
        if (!s.haveReport)
            continue;
        gamepad_report_t r = processSource(i, s, now);
        if (s.slot >= 0)
            want[s.slot] = r;
        if (s.lizard.on) {
            keys |= s.lizard.keys;
            mouseButtons |= s.lizard.mouseButtons;
        }
        if (consumer == 0) {
            if (s.homeActive)
                consumer = CONSUMER_AC_HOME;
            else if (s.mediaKey)
                consumer = s.mediaKey;
        }
        batteryUpdate(i, s, now);
        bool any = anyInput(s.in);
        if (any && !s.prevAnyInput)
            wake = true;
        s.prevAnyInput = any;
    }

    // Do not pile up mouse movement while USB is not taking reports
    auto limit = [](int32_t& v, int32_t m) { v = v > m ? m : (v < -m ? -m : v); };
    limit(pendX, 2000);
    limit(pendY, 2000);
    limit(pendWheel, 50);
    limit(pendPan, 50);

    // Fire TV asleep: wake it on a button press; turn off 360 wireless pads after a while
    bool sleeping = !usbdev_mounted() || usbdev_suspended();
    if (sleeping) {
        if (!asleep) {
            asleep = true;
            asleepSinceMs = now;
            wirelessPoweredOff = false;
        }
        if (USB_REMOTE_WAKEUP && wake && usbdev_mounted() && now - lastWakeupMs >= WAKEUP_GAP_MS) {
            lastWakeupMs = now;
            usbdev_remote_wakeup();
        }
        if (SLEEP_POWER_OFF_360_MS > 0 && !wirelessPoweredOff && now - asleepSinceMs >= SLEEP_POWER_OFF_360_MS) {
            wirelessPoweredOff = true;
            xinput_power_off_wireless_all();
        }
        pendX = pendY = pendWheel = pendPan = 0;
        return;
    }
    asleep = false;

    for (int slot = 0; slot < PLAYER_SLOTS; slot++) {
        if (!sentPadValid[slot] || memcmp(&want[slot], &sentPad[slot], sizeof(gamepad_report_t)) != 0) {
            if (usbdev_gamepad_send((uint8_t)slot, &want[slot])) {
                sentPad[slot] = want[slot];
                sentPadValid[slot] = true;
            }
        }
    }
    sendCombo(keys, mouseButtons, consumer);
}
