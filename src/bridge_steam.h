// bridge_steam.h - functions added to Bluepad32's Steam Controller parser by the patched copy
// in bp32_patches/uni_hid_parser_steam.c. Call them on core 0 (the Bluetooth core) only.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct uni_hid_device_s;

// Back grips, on gamepad.buttons bits that Bluepad32 does not use (patch 3)
#define BRIDGE_STEAM_GRIP_LEFT 0x4000
#define BRIDGE_STEAM_GRIP_RIGHT 0x8000

typedef struct {
    int32_t rpad_total_x, rpad_total_y;  // pad units (65536 across), y down-positive
    int32_t lpad_total_x, lpad_total_y;
    bool rpad_touch, lpad_touch;
} bridge_steam_pads_t;

// false if the device is not a Steam Controller (2015)
bool bridge_steam_get_pads(struct uni_hid_device_s* d, bridge_steam_pads_t* out);

// One trackpad pulse on each pad whose strength is above 0 (1..255).
void bridge_steam_haptic(struct uni_hid_device_s* d, uint8_t right_strength, uint8_t left_strength,
                         uint16_t duration_ms);

// One short, light trackpad click (patch 11, pico-2.0): a single pulse of pulse_us microseconds
// on each pad that is true, like the Steam Controller's own trackball ticks.
void bridge_steam_tick(struct uni_hid_device_s* d, bool right, bool left, uint16_t pulse_us);

// true (default): the controller is asked for raw gyro data when it connects
extern volatile bool bridge_steam_gyro_enable;

// Left-trackpad D-pad (patch 10, pico-1.9): width of each diagonal zone in degrees when the pad
// is clicked (0 = the controller's own four quadrants), and the centre dead zone in percent.
extern volatile uint8_t bridge_steam_dpad_diagonal_deg;
extern volatile uint8_t bridge_steam_dpad_deadzone_pct;
// pico-2.3: the pad's rotation in the controller body (degrees, turned back clockwise) and the
// hysteresis at zone edges (degrees).
extern volatile int8_t bridge_steam_dpad_rotation_deg;
extern volatile uint8_t bridge_steam_dpad_hysteresis_deg;

#ifdef __cplusplus
}
#endif
