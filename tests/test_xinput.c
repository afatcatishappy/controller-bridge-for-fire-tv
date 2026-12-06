// PC test of xinput_host.c (descriptor parsing, start-up packets, report decoding)
// Run: gcc -std=c11 -Wall -Wno-unused-function -I stubs -I ../src -o test_xinput test_xinput.c ../src/bridge_shared.c && ./test_xinput
#include <stdio.h>
#include <string.h>
#include "../src/xinput_host.c"

uint32_t test_now_ms = 1000;
static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

// ----- TinyUSB stand-ins -----
typedef struct { uint8_t daddr, ep; uint8_t data[64]; uint16_t len; } xfer_rec_t;
static xfer_rec_t outs[64]; static int n_outs;
static int n_in_xfers;
static uint16_t fake_vid, fake_pid;
static tuh_xfer_cb_t pending_desc_cb; static uintptr_t pending_desc_arg; static uint8_t* pending_desc_buf;
static int config_complete_calls;
bool tuh_edpt_open(uint8_t daddr, const tusb_desc_endpoint_t* ep) { (void)daddr; (void)ep; return true; }
bool usbh_edpt_claim(uint8_t daddr, uint8_t ep) { (void)daddr; (void)ep; return true; }
bool usbh_edpt_release(uint8_t daddr, uint8_t ep) { (void)daddr; (void)ep; return true; }
bool usbh_edpt_xfer(uint8_t daddr, uint8_t ep, uint8_t* buf, uint16_t len) {
  if (ep & 0x80) { n_in_xfers++; return true; }
  xfer_rec_t* r = &outs[n_outs++ % 64]; r->daddr = daddr; r->ep = ep; memcpy(r->data, buf, len); r->len = len; return true;
}
bool tuh_vid_pid_get(uint8_t daddr, uint16_t* vid, uint16_t* pid) { (void)daddr; *vid = fake_vid; *pid = fake_pid; return true; }
bool tuh_descriptor_get_device(uint8_t daddr, void* buf, uint16_t len, tuh_xfer_cb_t cb, uintptr_t arg) {
  (void)daddr; (void)len; pending_desc_cb = cb; pending_desc_arg = arg; pending_desc_buf = buf; return true; }
void usbh_driver_set_config_complete(uint8_t daddr, uint8_t itf) { (void)daddr; (void)itf; config_complete_calls++; }
static pio_usb_configuration_t last_cfg; static int n_configure, n_host_init, n_tuh_task;
bool tuh_configure(uint8_t r, uint32_t id, const void* p) { (void)r; (void)id; memcpy(&last_cfg, p, sizeof(last_cfg)); n_configure++; return true; }
bool tusb_init(uint8_t r, const tusb_rhport_init_t* i) { (void)r; (void)i; n_host_init++; return true; }
void tuh_task(void) { n_tuh_task++; }
// PIO stand-ins (stubs/hardware/pio.h)
pio_hw_t stub_pio[NUM_PIOS] = {{0}, {1}, {2}};
bool stub_pio_sm_claimed[NUM_PIOS][NUM_PIO_STATE_MACHINES];

// complete the oldest OUT transfer of a pad so the next queued packet goes out
static void complete_out(uint8_t daddr, uint8_t ep) { xi_xfer_cb(daddr, ep, XFER_RESULT_SUCCESS, 0); }

static src_state_t src(int i) { src_state_t s; src_read(i, &s); return s; }

static void feed(uint8_t daddr, uint8_t ep_in, const uint8_t* d, uint32_t len) {
  xi_pad_t* p = find_pad_ep(daddr, ep_in);
  memcpy(p->in_buf, d, len);
  xi_xfer_cb(daddr, ep_in, XFER_RESULT_SUCCESS, len);
}

int main(void) {
  shared_init();

  // ---------- USB host port start-up: PIO block choice (pico-1.0 crash) ----------
  // All PIO blocks taken: the host port is not started, nothing crashes, the task does nothing.
  for (int b = 0; b < NUM_PIOS; b++) stub_pio_sm_claimed[b][0] = true;
  xinput_host_init();
  CHECK(n_configure == 0 && n_host_init == 0 && !host_running);
  xinput_host_task(test_now_ms);
  CHECK(n_tuh_task == 0);
  // Radio driver on PIO 2 (as on the Pico 2 W), PIO 0 and 1 free: PIO-USB goes on PIO 0.
  stub_pio_sm_claimed[0][0] = false; stub_pio_sm_claimed[1][0] = false;
  xinput_host_init();
  CHECK(n_configure == 1 && n_host_init == 1 && host_running);
  CHECK(last_cfg.pio_tx_num == 0 && last_cfg.pio_rx_num == 0);
  CHECK(last_cfg.pin_dp == USB_HOST_DP_PIN && last_cfg.tx_ch == 3);
  CHECK(last_cfg.sm_tx != last_cfg.sm_rx && last_cfg.sm_rx != last_cfg.sm_eop && last_cfg.sm_tx != last_cfg.sm_eop);
  xinput_host_task(test_now_ms);
  CHECK(n_tuh_task == 1);
  // PIO 0 also taken: PIO 1
  stub_pio_sm_claimed[0][3] = true;
  xinput_host_init();
  CHECK(last_cfg.pio_tx_num == 1 && last_cfg.pio_rx_num == 1);

  xi_init();

  // ---------- Xbox 360 wired ----------
  uint8_t cfg360[] = {
    9, 4, 0, 0, 2, 0xFF, 0x5D, 0x01, 0,
    17, 0x21, 0x00, 0x01, 0x01, 0x25, 0x81, 0x14, 0, 0, 0, 0, 0x13, 0x02, 0x08, 0, 0,
    7, 5, 0x81, 0x03, 32, 0, 4,
    7, 5, 0x02, 0x03, 32, 0, 8 };
  CHECK(xi_open(1, 1, (const tusb_desc_interface_t*)cfg360, sizeof(cfg360)));
  fake_vid = 0x045e; fake_pid = 0x028e;
  CHECK(xi_set_config(1, 0));
  CHECK(config_complete_calls == 1);
  CHECK(n_in_xfers == 1);
  src_state_t s = src(SRC_USB_FIRST + 0);
  CHECK(s.connected && s.kind == SRC_KIND_X360_WIRED);
  uint8_t r360[20] = {0x00, 0x14, 0x01 | 0x20, 0x10 | 0x04, 0xFF, 0x00, 0xE8, 0x03, 0xE8, 0x03, 0x00, 0x80, 0x00, 0x00};
  feed(1, 0x81, r360, 20);
  s = src(SRC_USB_FIRST);
  CHECK(s.in.buttons == (PAD_A | PAD_GUIDE | PAD_BACK));
  CHECK(s.in.dpad == PAD_DPAD_UP);
  CHECK(s.in.lt == 1023 && s.in.rt == 0);
  CHECK(s.in.lx == 1000 && s.in.ly == -1000);
  CHECK(s.in.rx == -32767 && s.in.ry == 0);  // -32768 clamped
  CHECK(s.seq == 1);
  n_outs = 0;
  CHECK(xinput_show_player(SRC_USB_FIRST, 1));
  CHECK(n_outs == 1 && outs[0].len == 3 && outs[0].data[0] == 0x01 && outs[0].data[1] == 0x03 && outs[0].data[2] == 3);
  complete_out(1, 0x02);
  CHECK(xinput_rumble(SRC_USB_FIRST, 200, 100));
  CHECK(n_outs == 2 && outs[1].data[1] == 0x08 && outs[1].data[3] == 200 && outs[1].data[4] == 200);
  complete_out(1, 0x02);
  test_now_ms += 150;
  xinput_host_task(test_now_ms);
  CHECK(n_outs == 3 && outs[2].data[3] == 0 && outs[2].data[4] == 0);  // rumble stopped
  complete_out(1, 0x02);

  // ---------- Xbox 360 wireless receiver (2 of its interfaces) ----------
  uint8_t w0[] = { 9, 4, 0, 0, 2, 0xFF, 0x5D, 0x81, 0,
    20, 0x22, 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    7, 5, 0x81, 0x03, 32, 0, 1,  7, 5, 0x01, 0x03, 32, 0, 8 };
  uint8_t w1[] = { 9, 4, 1, 0, 4, 0xFF, 0x5D, 0x82, 0 };
  CHECK(xi_open(1, 2, (const tusb_desc_interface_t*)w0, sizeof(w0)));
  CHECK(!xi_open(1, 2, (const tusb_desc_interface_t*)w1, sizeof(w1)));  // headset: not ours
  fake_vid = 0x045e; fake_pid = 0x0719;
  n_outs = 0;
  CHECK(xi_set_config(2, 0));
  CHECK(n_outs == 1 && outs[0].len == 12 && outs[0].data[0] == 0x08 && outs[0].data[3] == 0xc0);  // presence inquiry
  complete_out(2, 0x01);
  int wsrc = SRC_USB_FIRST + 1;
  CHECK(!src(wsrc).connected);
  uint8_t on[2] = {0x08, 0x80};
  feed(2, 0x81, on, 2);
  s = src(wsrc);
  CHECK(s.connected && s.kind == SRC_KIND_X360_WIRELESS);
  uint8_t wr[29] = {0x00, 0x01, 0x00, 0xf0, 0x00, 0x13, 0x08, 0x80, 0x00, 0x7f};
  feed(2, 0x81, wr, 29);
  s = src(wsrc);
  CHECK(s.in.dpad == PAD_DPAD_RIGHT && s.in.buttons == PAD_Y && s.in.rt == trig8(0x7f));
  uint8_t ann[29] = {0x00, 0x0f, 0x00, 0xf0}; ann[17] = 0x00;  // battery empty
  feed(2, 0x81, ann, 29);
  CHECK(src(wsrc).in.battery == 20);
  uint32_t cid = src(wsrc).conn_id;
  uint8_t off[2] = {0x08, 0x00};
  feed(2, 0x81, off, 2);
  CHECK(!src(wsrc).connected);
  feed(2, 0x81, on, 2);
  CHECK(src(wsrc).connected && src(wsrc).conn_id != cid);
  n_outs = 0;
  xinput_power_off_wireless_all();
  CHECK(n_outs == 1 && outs[0].data[2] == 0x08 && outs[0].data[3] == 0xc0);
  complete_out(2, 0x01);
  n_outs = 0;
  xinput_show_player(wsrc, 0);
  CHECK(n_outs == 1 && outs[0].data[3] == 0x42);
  complete_out(2, 0x01);

  // ---------- Xbox One S (GIP) ----------
  uint8_t g[] = { 9, 4, 0, 0, 2, 0xFF, 0x47, 0xD0, 0,
    7, 5, 0x02, 0x03, 64, 0, 4,  7, 5, 0x82, 0x03, 64, 0, 4,
    9, 4, 1, 0, 0, 0xFF, 0x47, 0xD0, 0 };
  CHECK(xi_open(1, 3, (const tusb_desc_interface_t*)g, sizeof(g) - 9));
  fake_vid = 0x045e; fake_pid = 0x02ea;
  n_outs = 0;
  CHECK(xi_set_config(3, 0));
  int gsrc = SRC_USB_FIRST + 2;
  CHECK(src(gsrc).connected && src(gsrc).kind == SRC_KIND_XONE);
  // start-up packets go out one at a time
  CHECK(n_outs == 1 && outs[0].data[0] == 0x05 && outs[0].data[2] == 0 && outs[0].data[4] == 0x00);
  complete_out(3, 0x02);
  CHECK(n_outs == 2 && outs[1].data[0] == 0x05 && outs[1].data[2] == 1 && outs[1].data[3] == 0x0f);
  complete_out(3, 0x02);
  CHECK(n_outs == 3 && outs[2].data[0] == 0x0a && outs[2].data[2] == 2);
  complete_out(3, 0x02);
  CHECK(n_outs == 4 && outs[3].data[0] == 0x06 && outs[3].data[2] == 3);
  complete_out(3, 0x02);
  CHECK(n_outs == 4);
  uint8_t gi[18] = {0x20, 0x00, 0x10, 0x0e, 0x10 | 0x08, 0x01 | 0x20, 0xff, 0x03, 0x00, 0x00, 0x10, 0x27, 0xf0, 0xd8};
  feed(3, 0x82, gi, 18);
  s = src(gsrc);
  CHECK(s.in.buttons == (PAD_A | PAD_BACK | PAD_RB));
  CHECK(s.in.dpad == PAD_DPAD_UP && s.in.lt == 1023 && s.in.lx == 10000 && s.in.ly == 10000);
  uint8_t gg[6] = {0x07, 0x30, 0x2a, 0x02, 0x01, 0x5b};
  feed(3, 0x82, gg, 6);
  CHECK(src(gsrc).in.buttons & PAD_GUIDE);
  CHECK(n_outs == 5 && outs[4].data[0] == 0x01 && outs[4].data[2] == 0x2a && outs[4].data[5] == 0x07);  // ack echoes 0x2a
  complete_out(3, 0x02);
  feed(3, 0x82, gi, 18);
  CHECK(src(gsrc).in.buttons & PAD_GUIDE);  // guide state kept across input packets
  gg[1] = 0x20; gg[4] = 0x00;
  feed(3, 0x82, gg, 6);
  CHECK(!(src(gsrc).in.buttons & PAD_GUIDE));
  CHECK(n_outs == 5);  // no ack asked
  // rumble: percent
  CHECK(xinput_rumble(gsrc, 255, 50));
  CHECK(n_outs == 6 && outs[5].data[0] == 0x09 && outs[5].data[8] == 100 && outs[5].data[2] == 4);
  complete_out(3, 0x02);

  // ---------- Elite Series 2, firmware 5.13 ----------
  CHECK(xi_open(1, 4, (const tusb_desc_interface_t*)g, sizeof(g) - 9));
  fake_vid = 0x045e; fake_pid = 0x0b00;
  n_outs = 0; config_complete_calls = 0;
  CHECK(xi_set_config(4, 0));
  CHECK(config_complete_calls == 0 && pending_desc_cb != NULL);  // waits for the device descriptor
  pending_desc_buf[12] = 0x13; pending_desc_buf[13] = 0x05;
  tuh_xfer_t x = {.daddr = 4, .result = XFER_RESULT_SUCCESS, .user_data = pending_desc_arg};
  pending_desc_cb(&x);
  CHECK(config_complete_calls == 1);
  int esrc = SRC_USB_FIRST + 3;
  CHECK(pads[3].elite == ELITE_2_5_11 && src(esrc).connected);
  // power_on, s_init, extra input, led, auth = 5 packets
  for (int i = 0; i < 6; i++) complete_out(4, 0x02);
  CHECK(n_outs == 5 && outs[2].data[0] == 0x4d && outs[2].data[2] == 2);
  uint8_t pk[20] = {0x0c, 0x20, 0x00, 0x0f}; pk[18] = 0x05;
  feed(4, 0x82, pk, 20);
  CHECK((src(esrc).in.buttons & (PAD_P1 | PAD_P2 | PAD_P3 | PAD_P4)) == (PAD_P1 | PAD_P3));
  feed(4, 0x82, gi, 18);
  CHECK((src(esrc).in.buttons & (PAD_P1 | PAD_P3)) == (PAD_P1 | PAD_P3));  // kept with normal input
  pk[19] = 1;  // custom profile: paddles muted
  feed(4, 0x82, pk, 20);
  CHECK(!(src(esrc).in.buttons & PAD_P1));

  // ---------- Original Elite: paddles in the input packet ----------
  CHECK(xi_open(1, 5, (const tusb_desc_interface_t*)g, sizeof(g) - 9));
  fake_vid = 0x045e; fake_pid = 0x02e3;
  CHECK(xi_set_config(5, 0));
  uint8_t e1[33] = {0x20, 0x00, 0x01, 0x1d, 0x10};
  e1[18] = 0x10; e1[19] = 0x00;  // same as bytes 4..5: factory mapping
  e1[32] = 0x02 | 0x04;         // upper right (P1) and lower left (P4)
  feed(5, 0x82, e1, 33);
  CHECK((src(SRC_USB_FIRST + 4).in.buttons & (PAD_P1 | PAD_P2 | PAD_P3 | PAD_P4)) == (PAD_P1 | PAD_P4));

  // ---------- Unplug ----------
  xi_close(3);
  CHECK(!src(gsrc).connected);
  CHECK(!pads[2].used);
  CHECK(src(SRC_USB_FIRST).connected);  // others untouched

  printf("%s (%d failures)\n", fails ? "FAILED" : "all xinput tests passed", fails);
  return fails != 0;
}
