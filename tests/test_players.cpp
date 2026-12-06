// PC test of players.cpp (player numbers, mapping, Guide functions, lizard mode, sleep)
// Run: g++ -std=c++17 -Wall -Wno-unused-function -I stubs -I ../src -o test_players test_players.cpp ../src/bridge_shared.c && ./test_players
#include <stdio.h>
#include <string.h>
#include "../src/players.cpp"

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

// ----- usb_device stand-ins -----
static gamepad_report_t pad_out[PLAYER_SLOTS];
static uint16_t keys_out, consumer_out;
static int32_t mouse_dx, mouse_dy, mouse_wheel;
static uint8_t mouse_buttons;
static bool mounted = true, susp = false;
static uint32_t mount_count = 1;
static int wakeups;
extern "C" {
bool usbdev_mounted(void) { return mounted; }
bool usbdev_suspended(void) { return susp; }
uint32_t usbdev_mount_count(void) { return mount_count; }
void usbdev_remote_wakeup(void) { wakeups++; }
bool usbdev_gamepad_send(uint8_t slot, const gamepad_report_t* r) { pad_out[slot] = *r; return true; }
bool usbdev_keys_send(uint16_t k) { keys_out = k; return true; }
bool usbdev_mouse_send(uint8_t b, int8_t x, int8_t y, int8_t w, int8_t p) { (void)p; mouse_buttons = b; mouse_dx += x; mouse_dy += y; mouse_wheel += w; return true; }
bool usbdev_consumer_send(uint16_t u) { consumer_out = u; return true; }
// ----- xinput stand-ins -----
static int show_player_src = -1, show_player_slot = -2, led_code = -1, rumbles = 0, poweroffs = 0;
bool xinput_rumble(int src, uint8_t s, uint16_t ms) { (void)src; (void)s; (void)ms; rumbles++; return true; }
bool xinput_show_player(int src, int slot) { show_player_src = src; show_player_slot = slot; return true; }
void xinput_led_code(int src, uint8_t code) { (void)src; led_code = code; }
void xinput_power_off_wireless_all(void) { poweroffs++; }
}

static uint32_t now = 1000;
static void run(uint32_t ms) { for (uint32_t i = 0; i < ms; i++) { now++; players_task(now); } }

static src_state_t st[SRC_COUNT];
static uint32_t conn_counter = 100;
static void connect(int s, src_kind_t kind) { memset(&st[s], 0, sizeof(st[s])); st[s].connected = true; st[s].kind = kind; st[s].conn_id = ++conn_counter; st[s].seq = 1; src_publish(s, &st[s]); }
static void disconnect(int s) { memset(&st[s], 0, sizeof(st[s])); src_publish(s, &st[s]); }
static void update(int s) { st[s].seq++; src_publish(s, &st[s]); }
static void press(int s, uint32_t b) { st[s].in.buttons |= b; update(s); }
static void release(int s, uint32_t b) { st[s].in.buttons &= ~b; update(s); }
static int count_cmds(int type) { btcmd_t c; int n = 0; while (btcmd_pop(&c)) if (c.type == type) n++; return n; }
static void drain() { btcmd_t c; while (btcmd_pop(&c)) {} }
static bool has_btn(int slot, int b) { return (pad_out[slot].buttons >> b) & 1; }

int main() {
  shared_init();
  players_init();
  run(5);

  // --- connect: player numbers ---
  connect(0, SRC_KIND_BT);
  run(10);
  CHECK(sources[0].slot == 0);
  connect(SRC_USB_FIRST, SRC_KIND_X360_WIRED);
  run(10);
  CHECK(sources[SRC_USB_FIRST].slot == 1 && show_player_src == SRC_USB_FIRST && show_player_slot == 1);
  drain();
  run(600);  // BT pad: LED + 1 buzz for player 1
  // (pulses were requested at connect; count what arrived)

  // --- mapping ---
  press(0, PAD_A | PAD_P3);
  st[0].in.lx = 32767; st[0].in.dpad = PAD_DPAD_UP; update(0);
  run(2);
  CHECK(has_btn(0, GP_BTN_A) && (pad_out[0].extra & 1) && pad_out[0].x == 32767 && pad_out[0].hat == HAT_N);
  st[0].in.lx = 0; st[0].in.dpad = 0; release(0, PAD_A | PAD_P3);
  run(2);
  CHECK(pad_out[0].buttons == 0 && pad_out[0].x == 0 && pad_out[0].hat == HAT_C);

  // --- stick centering at connect ---
  connect(1, SRC_KIND_BT);
  st[1].in.lx = 3000; st[1].in.ly = -2000; update(1);
  run(20);
  for (int i = 0; i < 40; i++) { update(1); run(10); }
  CHECK(sources[1].centerDone && sources[1].off[0] == 3000 && sources[1].off[1] == -2000);
  CHECK(pad_out[2].x == 0 && pad_out[2].y == 0);
  st[1].in.lx = 32767; update(1); run(2);
  CHECK(pad_out[2].x == 32767);
  st[1].in.lx = -32767; update(1); run(2);
  CHECK(pad_out[2].x == -32767);
  // pushed too far at connect: no centering
  connect(2, SRC_KIND_BT);
  st[2].in.lx = 20000; update(2);
  for (int i = 0; i < 50; i++) { update(2); run(10); }
  CHECK(sources[2].centerDone && sources[2].off[0] == 0);
  disconnect(1); disconnect(2); run(5);

  // --- Guide tap -> Guide button after release ---
  press(0, PAD_GUIDE); run(50);
  CHECK(!has_btn(0, GP_BTN_MODE));
  release(0, PAD_GUIDE); run(2);
  CHECK(has_btn(0, GP_BTN_MODE));
  run(GUIDE_TAP_MS + 5);
  CHECK(!has_btn(0, GP_BTN_MODE));
  CHECK(consumer_out == 0);

  // --- Guide held alone -> Home ---
  press(0, PAD_GUIDE); run(GUIDE_HOME_MS + 5);
  CHECK(consumer_out == CONSUMER_AC_HOME);
  run(HOME_TAP_MS + 5);
  CHECK(consumer_out == 0);
  release(0, PAD_GUIDE); run(5);
  CHECK(!has_btn(0, GP_BTN_MODE));  // no Guide press after Home

  // --- Guide + D-pad up -> volume up; D-pad kept from the game ---
  press(0, PAD_GUIDE); run(20);
  st[0].in.dpad = PAD_DPAD_UP; update(0); run(5);
  CHECK(consumer_out == CONSUMER_VOLUME_UP && pad_out[0].hat == HAT_C);
  release(0, PAD_GUIDE); run(5);  // Guide let go first, D-pad still held
  CHECK(consumer_out == 0 && pad_out[0].hat == HAT_C && !has_btn(0, GP_BTN_MODE));
  st[0].in.dpad = 0; update(0); run(5);
  st[0].in.dpad = PAD_DPAD_UP; update(0); run(5);
  CHECK(pad_out[0].hat == HAT_N);  // a new press reaches the game
  st[0].in.dpad = 0; update(0); run(5);

  // --- Guide + RB: swap player numbers ---
  press(0, PAD_GUIDE); run(10);
  press(0, PAD_RB); run(5);
  CHECK(sources[0].slot == 1 && sources[SRC_USB_FIRST].slot == 0);
  CHECK(show_player_src == SRC_USB_FIRST && show_player_slot == 0);
  CHECK(!has_btn(1, GP_BTN_R1));
  release(0, PAD_GUIDE | PAD_RB); run(5);
  press(0, PAD_A); run(2);
  CHECK(has_btn(1, GP_BTN_A) && !has_btn(0, GP_BTN_A));
  release(0, PAD_A); run(2);
  press(0, PAD_GUIDE); run(10); press(0, PAD_LB); run(5); release(0, PAD_GUIDE | PAD_LB); run(5);
  CHECK(sources[0].slot == 0 && sources[SRC_USB_FIRST].slot == 1);

  // --- Guide + Y: pairing window, then forget ---
  drain();
  press(0, PAD_GUIDE); run(10); press(0, PAD_Y);
  run(PAIRING_HOLD_MS + 10);
  btcmd_t c; int pair = 0, forget = 0;
  while (btcmd_pop(&c)) { if (c.type == BTCMD_PAIRING_OPEN) pair++; if (c.type == BTCMD_FORGET_ALL) forget++; }
  CHECK(pair == 1 && forget == 0);
  CHECK(!has_btn(0, GP_BTN_Y));
  run(FORGET_HOLD_MS - PAIRING_HOLD_MS + 10);
  pair = forget = 0;
  while (btcmd_pop(&c)) { if (c.type == BTCMD_PAIRING_OPEN) pair++; if (c.type == BTCMD_FORGET_ALL) forget++; }
  CHECK(pair == 0 && forget == 1);
  release(0, PAD_GUIDE | PAD_Y); run(5);
  CHECK(!has_btn(0, GP_BTN_MODE) && consumer_out == 0);

  // --- more controllers than players: the 5th waits, then gets a number ---
  connect(1, SRC_KIND_BT); connect(2, SRC_KIND_BT); connect(SRC_USB_FIRST + 1, SRC_KIND_X360_WIRELESS);
  run(5);
  CHECK(sources[SRC_USB_FIRST + 1].slot == -1 && show_player_src == SRC_USB_FIRST + 1 && show_player_slot == -1);
  disconnect(1); run(5);
  CHECK(sources[SRC_USB_FIRST + 1].slot == 2 && show_player_slot == 2);
  CHECK(pad_out[2].buttons == 0);

  // --- Steam Controller: lizard mode ---
  disconnect(2); run(5);
  connect(3, SRC_KIND_BT_STEAM);
  st[3].in.has_pads = true; st[3].in.has_trigger_clicks = true; st[3].in.has_gyro = true; update(3);
  run(5);
  int ss = sources[3].slot;
  CHECK(ss >= 0);
  drain();
  press(3, PAD_START | PAD_BACK); run(5);
  CHECK(sources[3].lizard.on);
  CHECK(count_cmds(BTCMD_STEAM_HAPTIC) == 1);
  release(3, PAD_START | PAD_BACK); run(5);
  press(3, PAD_A); run(5);
  CHECK(keys_out == KEY_BIT_ENTER && pad_out[ss].buttons == 0);
  release(3, PAD_A); run(5);
  CHECK(keys_out == 0);
  st[3].in.rpad_touch = true; update(3); run(5);
  for (int i = 0; i < 20; i++) { st[3].in.rpad_x += 520; update(3); run(5); }
  // about 200 counts at 100 % speed, scaled by LIZARD_MOUSE_SPEED
  CHECK(mouse_dx > 150 * LIZARD_MOUSE_SPEED / 100 && mouse_dx < 250 * LIZARD_MOUSE_SPEED / 100);
  // trackball ticks (pico-2.0): light clicks while the cursor rolls, none for a resting thumb
  CHECK(count_cmds(BTCMD_STEAM_TICK) >= 3);
  run(200);
  CHECK(count_cmds(BTCMD_STEAM_TICK) <= 1);
  run(300);
  CHECK(count_cmds(BTCMD_STEAM_TICK) == 0);
  press(3, PAD_R2); run(3);
  CHECK(mouse_buttons & MOUSE_BIT_LEFT);
  release(3, PAD_R2); st[3].in.rpad_touch = false; update(3); run(400);
  press(3, PAD_START | PAD_BACK); run(5); release(3, PAD_START | PAD_BACK); run(5);
  CHECK(!sources[3].lizard.on && keys_out == 0 && mouse_buttons == 0);
  // start alone is held back for the combo window, then sent
  press(3, PAD_START); run(COMBO_WINDOW_MS / 2);
  CHECK(!has_btn(ss, GP_BTN_START));
  run(COMBO_WINDOW_MS);
  CHECK(has_btn(ss, GP_BTN_START));
  release(3, PAD_START); run(COMBO_TAP_MS + 5);
  CHECK(!has_btn(ss, GP_BTN_START));
  // Start + Select on a non-Steam pad: passes straight through
  press(0, PAD_START | PAD_BACK); run(2);
  CHECK(has_btn(0, GP_BTN_START) && has_btn(0, GP_BTN_SELECT) && !sources[0].lizard.on);
  release(0, PAD_START | PAD_BACK); run(2);

  // --- gyro aiming (pico-1.7): both grips together = gyro, one grip alone = its button ---
  st[3].in.gyro_yaw = (int32_t)(-60 * 16.384f);  // turning right at 60 deg/s
  // both grips, the second 50 ms after the first: gyro on, no grip buttons
  press(3, PAD_GRIP_L); run(50);
  CHECK(!has_btn(ss, GP_BTN_C) && pad_out[ss].z == 0);  // held back while waiting
  press(3, PAD_GRIP_R); run(3);
  CHECK(pad_out[ss].z > 10000 && !has_btn(ss, GP_BTN_C) && !has_btn(ss, GP_BTN_Z));
  run(GYRO_GRIPS_WINDOW_MS * 2);
  CHECK(pad_out[ss].z > 10000 && !has_btn(ss, GP_BTN_C) && !has_btn(ss, GP_BTN_Z));
  // other buttons while aiming still work
  press(3, PAD_A); run(3);
  CHECK(has_btn(ss, GP_BTN_A) && pad_out[ss].z > 10000);
  release(3, PAD_A); run(3);
  // let go of one grip: aiming stops, the grip still held sends nothing until released
  release(3, PAD_GRIP_R); run(3);
  CHECK(pad_out[ss].z == 0 && !has_btn(ss, GP_BTN_C));
  run(GYRO_GRIPS_WINDOW_MS * 2);
  CHECK(!has_btn(ss, GP_BTN_C));
  release(3, PAD_GRIP_L); run(3);
  // left grip alone: button C after the window, no gyro
  press(3, PAD_GRIP_L); run(GYRO_GRIPS_WINDOW_MS + 5);
  CHECK(has_btn(ss, GP_BTN_C) && pad_out[ss].z == 0);
  // then the right grip (left already a button): both buttons, still no gyro
  press(3, PAD_GRIP_R); run(3);
  CHECK(has_btn(ss, GP_BTN_C) && has_btn(ss, GP_BTN_Z) && pad_out[ss].z == 0);
  release(3, PAD_GRIP_L | PAD_GRIP_R); run(3);
  CHECK(!has_btn(ss, GP_BTN_C) && !has_btn(ss, GP_BTN_Z));
  // right grip alone: button Z (button 6)
  press(3, PAD_GRIP_R); run(GYRO_GRIPS_WINDOW_MS + 5);
  CHECK(has_btn(ss, GP_BTN_Z) && pad_out[ss].z == 0);
  release(3, PAD_GRIP_R); run(3);
  // quick tap of one grip is still sent
  press(3, PAD_GRIP_L); run(20); release(3, PAD_GRIP_L); run(1);
  CHECK(has_btn(ss, GP_BTN_C));
  run(COMBO_TAP_MS + 5);
  CHECK(!has_btn(ss, GP_BTN_C));
  st[3].in.gyro_yaw = 0; update(3);

  // --- low battery: 3 pulses ---
  drain();
  st[3].in.battery = 20; update(3);
  run(2000);
  CHECK(count_cmds(BTCMD_STEAM_HAPTIC) == 3);
  run(5000);
  CHECK(count_cmds(BTCMD_STEAM_HAPTIC) == 0);  // not again until LOW_BATTERY_REPEAT_MS

  // --- Fire TV asleep: wake-up request and 360 wireless off ---
  susp = true; run(10);
  press(0, PAD_A); run(5);
  CHECK(wakeups == 1);
  release(0, PAD_A); run(SLEEP_POWER_OFF_360_MS);
  CHECK(poweroffs == 1);
  run(1000);
  CHECK(poweroffs == 1);
  susp = false; mount_count++; run(5);
  CHECK(pad_out[0].buttons == 0);

  // --- unplug: player number freed, neutral report ---
  int s0 = sources[0].slot;
  press(0, PAD_A); run(2);
  CHECK(has_btn(s0, GP_BTN_A));
  disconnect(0); run(3);
  CHECK(!has_btn(s0, GP_BTN_A) && slotOwner[s0] == -1);

  printf("%s (%d failures)\n", fails ? "FAILED" : "all player tests passed", fails);
  return fails != 0;
}
