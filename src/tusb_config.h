// tusb_config.h - TinyUSB settings: device on the Pico's own USB port (to the Fire TV),
// host on GP16/GP17 through Pico-PIO-USB (wired Xbox controllers and the 360 receiver).
#pragma once

#include "settings.h"

#ifndef CFG_TUSB_MCU
#error CFG_TUSB_MCU must be defined by the build
#endif

#define CFG_TUSB_OS OPT_OS_PICO
#define CFG_TUSB_DEBUG 0

#define CFG_TUSB_MEM_SECTION
#define CFG_TUSB_MEM_ALIGN __attribute__((aligned(4)))

// ----- Device (rhport 0, native USB) -----
#define CFG_TUD_ENABLED 1
#define BOARD_TUD_RHPORT 0
#define CFG_TUD_MAX_SPEED OPT_MODE_FULL_SPEED
#define CFG_TUD_ENDPOINT0_SIZE 64

#define CFG_TUD_HID (PLAYER_SLOTS + 1)  // one gamepad per player + keyboard/mouse/consumer
#define CFG_TUD_CDC (USB_DEBUG_SERIAL ? 1 : 0)  // log port (usb_log.c)
#define CFG_TUD_CDC_RX_BUFSIZE 64
#define CFG_TUD_CDC_TX_BUFSIZE 1024
#define CFG_TUD_CDC_EP_BUFSIZE 64
#define CFG_TUD_MSC 0
#define CFG_TUD_MIDI 0
#define CFG_TUD_VENDOR 0
#define CFG_TUD_HID_EP_BUFSIZE 16

// ----- Host (rhport 1, Pico-PIO-USB) -----
#define CFG_TUH_ENABLED 1
#define CFG_TUH_RPI_PIO_USB 1
#define BOARD_TUH_RHPORT 1
#define CFG_TUH_MAX_SPEED OPT_MODE_FULL_SPEED

#define CFG_TUH_ENUMERATION_BUFSIZE 512
#define CFG_TUH_HUB 1
#define CFG_TUH_DEVICE_MAX (CFG_TUH_HUB ? 4 : 1)  // without counting the hub itself
#define CFG_TUH_ENDPOINT_MAX 16
#define CFG_TUH_INTERFACE_MAX 8  // the 360 wireless receiver has interfaces 0..7
#define CFG_TUH_HID 0
#define CFG_TUH_CDC 0
#define CFG_TUH_MSC 0
#define CFG_TUH_VENDOR 0
