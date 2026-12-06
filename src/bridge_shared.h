// bridge_shared.h - controller state shared between the two cores, and the request queue
// from core 1 (USB, player logic) to core 0 (Bluetooth).
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Normalized buttons (every controller type is converted to these)
enum {
    PAD_A = 1u << 0,
    PAD_B = 1u << 1,
    PAD_X = 1u << 2,
    PAD_Y = 1u << 3,
    PAD_LB = 1u << 4,
    PAD_RB = 1u << 5,
    PAD_L3 = 1u << 6,
    PAD_R3 = 1u << 7,
    PAD_BACK = 1u << 8,    // Select / View / Back
    PAD_START = 1u << 9,   // Start / Menu
    PAD_GUIDE = 1u << 10,  // Xbox / Steam / PS button
    PAD_L2 = 1u << 11,     // digital trigger click (only when the controller has one)
    PAD_R2 = 1u << 12,
    PAD_P1 = 1u << 13,     // Elite paddles: upper right
    PAD_P2 = 1u << 14,     // lower right
    PAD_P3 = 1u << 15,     // upper left
    PAD_P4 = 1u << 16,     // lower left
    PAD_GRIP_L = 1u << 17, // Steam Controller back grips
    PAD_GRIP_R = 1u << 18,
};

enum { PAD_DPAD_UP = 0x01, PAD_DPAD_DOWN = 0x02, PAD_DPAD_RIGHT = 0x04, PAD_DPAD_LEFT = 0x08 };

typedef struct {
    int16_t lx, ly, rx, ry;  // -32767..32767, y is down-positive
    uint16_t lt, rt;         // 0..1023
    uint8_t dpad;            // PAD_DPAD_*
    uint32_t buttons;        // PAD_*
    uint8_t battery;         // 0 = unknown, 1 = empty .. 255 = full
    bool has_trigger_clicks; // PAD_L2 / PAD_R2 are real clicks
    // Steam Controller (2015) extras
    bool has_pads;
    bool rpad_touch, lpad_touch;
    int32_t rpad_x, rpad_y, lpad_x, lpad_y;  // running totals of finger movement
    bool has_gyro;
    int32_t gyro_pitch, gyro_yaw;  // raw units, 16.384 per degree/s
} pad_input_t;

typedef enum {
    SRC_KIND_NONE = 0,
    SRC_KIND_BT,             // any Bluetooth gamepad
    SRC_KIND_BT_STEAM,       // Steam Controller (2015) over Bluetooth
    SRC_KIND_X360_WIRED,
    SRC_KIND_X360_WIRELESS,  // one pad on an Xbox 360 wireless receiver
    SRC_KIND_XONE,           // Xbox One / Series / Elite, wired
} src_kind_t;

typedef struct {
    bool connected;
    src_kind_t kind;
    uint32_t conn_id;  // changes on every new connection
    uint32_t seq;      // changes on every new report (0 = no report yet)
    pad_input_t in;
} src_state_t;

// Sources: Bluetooth devices 0..3 (Bluepad32 device index), then USB pads.
#define SRC_BT_FIRST 0
#define SRC_BT_COUNT 4
#define SRC_USB_FIRST (SRC_BT_FIRST + SRC_BT_COUNT)
#define SRC_USB_COUNT 8
#define SRC_COUNT (SRC_USB_FIRST + SRC_USB_COUNT)

void shared_init(void);
void src_publish(int src, const src_state_t* st);
void src_read(int src, src_state_t* out);

// Requests from core 1 to core 0 (Bluetooth work must run on core 0)
typedef enum {
    BTCMD_RUMBLE = 1,      // dev, strength, ms
    BTCMD_STEAM_HAPTIC,    // dev, a = right pad strength, b = left pad strength, ms
    BTCMD_STEAM_TICK,      // dev, a = right pad, b = left pad (0/1), ms = pulse length in microseconds
    BTCMD_PLAYER_LEDS,     // dev, a = LED bits
    BTCMD_PAIRING_OPEN,    // ms = window length
    BTCMD_FORGET_ALL,
} btcmd_type_t;

typedef struct {
    uint8_t type;
    uint8_t dev;
    uint8_t a, b;
    uint16_t ms;
} btcmd_t;

bool btcmd_push(const btcmd_t* c);
bool btcmd_pop(btcmd_t* c);

// Core 1 updates this every loop; core 0 only feeds the watchdog while it keeps changing.
extern volatile uint32_t core1_heartbeat_ms;
// Set by core 0 (for the status LED and the log)
extern volatile bool bt_pairing_open;

#ifdef __cplusplus
}
#endif
