// usb_device.h - the USB device the Fire TV sees: one gamepad per player, plus one interface
// with a small keyboard, a mouse and media keys. Core 1 only.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Gamepad report (16 bytes). Android sees:
//   x, y = left stick; z, rz = right stick; brake / accel = LT / RT (0..1023);
//   hat = D-pad (0 = centered, 1 = up, then clockwise to 8 = up-left);
//   buttons bit n = gamepad button n+1 (GP_BTN_*); extra bit 0/1 = BUTTON_1 / BUTTON_2.
typedef struct __attribute__((packed)) {
    int16_t x, y, z, rz;
    uint16_t brake, accel;
    uint8_t hat;
    uint16_t buttons;
    uint8_t extra;
} gamepad_report_t;

enum {
    GP_BTN_A = 0, GP_BTN_B = 1, GP_BTN_C = 2, GP_BTN_X = 3, GP_BTN_Y = 4, GP_BTN_Z = 5,
    GP_BTN_L1 = 6, GP_BTN_R1 = 7, GP_BTN_L2 = 8, GP_BTN_R2 = 9,
    GP_BTN_SELECT = 10, GP_BTN_START = 11, GP_BTN_MODE = 12, GP_BTN_L3 = 13, GP_BTN_R3 = 14
};
enum { GP_EXTRA_1 = 0, GP_EXTRA_2 = 1 };
enum { HAT_C = 0, HAT_N = 1, HAT_NE = 2, HAT_E = 3, HAT_SE = 4, HAT_S = 5, HAT_SW = 6, HAT_W = 7, HAT_NW = 8 };

// Keyboard keys (bits of the 2-byte keyboard report)
enum {
    KEY_BIT_ENTER = 1u << 0,
    KEY_BIT_ESCAPE = 1u << 1,
    KEY_BIT_TAB = 1u << 2,
    KEY_BIT_RIGHT = 1u << 3,
    KEY_BIT_LEFT = 1u << 4,
    KEY_BIT_DOWN = 1u << 5,
    KEY_BIT_UP = 1u << 6,
    KEY_BIT_LEFT_CTRL = 1u << 7,
    KEY_BIT_LEFT_ALT = 1u << 8,
    KEY_BIT_O = 1u << 9,
};
enum { MOUSE_BIT_LEFT = 1u << 0, MOUSE_BIT_RIGHT = 1u << 1, MOUSE_BIT_MIDDLE = 1u << 2 };

// Media keys (HID consumer usages)
enum {
    CONSUMER_NONE = 0,
    CONSUMER_PLAY_PAUSE = 0x00CD,
    CONSUMER_MUTE = 0x00E2,
    CONSUMER_VOLUME_UP = 0x00E9,
    CONSUMER_VOLUME_DOWN = 0x00EA,
    CONSUMER_AC_HOME = 0x0223,
    CONSUMER_AC_BACK = 0x0224,
};

void usbdev_init(void);
void usbdev_task(void);

bool usbdev_mounted(void);    // the Fire TV has set the device up
bool usbdev_suspended(void);  // the Fire TV is asleep (USB suspended)
uint32_t usbdev_mount_count(void);  // changes every time the host sets the device up again
void usbdev_remote_wakeup(void);

// Each returns true when the report was handed to USB (false: busy, try again later).
bool usbdev_gamepad_send(uint8_t slot, const gamepad_report_t* r);
bool usbdev_keys_send(uint16_t key_bits);
bool usbdev_mouse_send(uint8_t buttons, int8_t x, int8_t y, int8_t wheel, int8_t pan);
bool usbdev_consumer_send(uint16_t usage);

#ifdef __cplusplus
}
#endif
