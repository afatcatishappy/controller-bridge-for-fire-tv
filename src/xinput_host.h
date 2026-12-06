// xinput_host.h - USB host driver for wired Xbox controllers and the Xbox 360 wireless
// receiver (TinyUSB class driver, core 1 only). Each pad is published as a source
// (SRC_USB_FIRST + n) in bridge_shared.h.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Start the USB host port (Pico-PIO-USB on USB_HOST_DP_PIN / +1). Call once on core 1.
void xinput_host_init(void);
// Call every loop on core 1 (runs the host stack and the rumble timers).
void xinput_host_task(uint32_t now_ms);

// Rumble on the pad behind source `src` for `ms` (strength 1..255). false if not possible.
bool xinput_rumble(int src, uint8_t strength, uint16_t ms);
// Xbox 360 ring light: show player `slot` (0..3), or -1 for "no player number". Other pads
// ignore it. Returns true if the pad has player lights.
bool xinput_show_player(int src, int slot);
// Xbox 360 ring light pattern code (see xinput_host.c), for feedback.
void xinput_led_code(int src, uint8_t code);
// Turn off every Xbox 360 wireless pad.
void xinput_power_off_wireless_all(void);

#ifdef __cplusplus
}
#endif
