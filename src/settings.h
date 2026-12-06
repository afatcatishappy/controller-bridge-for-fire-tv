// settings.h - Controller Bridge for Fire TV, Pico 2 W firmware: settings you may change.
// Rebuild after changing anything here. Times are in milliseconds.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define BRIDGE_VERSION "pico-2.4"

// ----- USB identity (what the Fire TV sees) -----
// TEST ID ONLY: 1209:0001 is pid.codes' shared test ID. It is not unique and must not be used
// outside testing. This project's own ID from pid.codes replaces it before the first firmware
// release. If you change the firmware and share it as your own project, get your own ID.
#define USB_VENDOR_ID 0x1209
#define USB_PRODUCT_ID 0x0001
#define USB_DEVICE_VERSION 0x0100
#define USB_MANUFACTURER_NAME "DIY"
#define USB_PRODUCT_NAME "Controller Bridge"

// Gamepad layout. true: a "Game Pad": listed in Windows Game
// Controllers (joy.cpl) and works on the Fire TV; Elite paddles P3 / P4 are buttons 16 / 17
// (Windows shows them, Android may not use them). false: the "Multi-axis" layout: Android
// gets P3 / P4 as BUTTON_1 / BUTTON_2 and no extra stick dead zone, but Windows does not
// list the gamepads at all.
#define GAMEPAD_WINDOWS_COMPATIBLE true

// Triggers (pico-1.8): the bridge tells Windows from the Fire TV while it is being connected
// (Windows asks for the configuration with a 255-byte request, the Fire TV with 9 bytes).
// TRIGGERS_AUTO: on Windows the triggers are Rx / Ry (shown in Game Controllers), elsewhere
// Brake / Accelerator (what the Fire TV reads as triggers). Or force one of the two.
#define TRIGGERS_AUTO 0
#define TRIGGERS_BRAKE_GAS 1  // always Brake / Accelerator (Fire TV style)
#define TRIGGERS_RX_RY 2      // always Rx / Ry (Windows style)
#define TRIGGER_AXES TRIGGERS_AUTO

// Steam Controller D-pad (the left trackpad, pressed in): pico-1.9 gives it diagonals like an
// Xbox D-pad (two neighbouring directions at once, e.g. up + right). The direction comes from
// where the thumb is when the pad clicks: eight zones, each diagonal DPAD_DIAGONAL_DEGREES wide
// (45 = all eight equal; smaller = straight directions easier to hit; 0 = four directions only,
// the controller's own). A click near the centre keeps the controller's own direction.
// pico-2.3 (testing showed straight left read as left + down, and sliding round the pad gave
// only diagonals): diagonals narrowed to 35; the reading is turned back by the pad's 15-degree
// rotation in the controller body (as SDL does); a 4-degree hysteresis stops edge flicker; and
// the direction follows the thumb while the pad stays clicked.
// pico-2.4 (after testing 2.3): diagonals widened again to 40 for fighting-game
// motions (45 = all eight zones equal, like an even 8-way split).
#define DPAD_DIAGONAL_DEGREES 40
#define DPAD_CENTRE_DEADZONE_PERCENT 20
#define DPAD_PAD_ROTATION_DEGREES 15    // 0 = raw pad position
#define DPAD_HYSTERESIS_DEGREES 4

// Log on a USB serial port (a COM port on Windows; open it in the Arduino IDE Serial Monitor).
// Not part of the normal build (since pico-2.1): only when a test fails and the log is
// needed, build with the CMake option -DBRIDGE_USB_LOG=ON, which adds src/usb_log.c and sets
// this to 1. With it on, the device version reads 1.01, so Windows does not mix up the two
// layouts. The log always goes to UART0 (GP0, 115200 baud) as well.
#ifndef USB_DEBUG_SERIAL
#define USB_DEBUG_SERIAL 0
#endif

// Players: one USB gamepad per player, always present (Moonlight passes every one of them to
// the PC as its own controller). 1 to 4.
#define PLAYER_SLOTS 4

// Ask the Fire TV to wake up when a controller button is pressed while it sleeps (only works
// if the Fire TV allows it).
#define USB_REMOTE_WAKEUP true

// ----- Wired controllers (USB host port on GP16 = D+, GP17 = D-) -----
#define USB_HOST_ENABLED true
#define USB_HOST_DP_PIN 16  // D- is always the next pin

// ----- Mapping -----
#define STICK_DEADZONE_PERCENT 5        // stick travel ignored around the centre
#define TRIGGER_USE_CLICK true          // L2/R2 buttons follow the trigger's own click, if it has one
#define TRIGGER_PRESS_PERCENT 95        // otherwise pressed at this much travel...
#define TRIGGER_RELEASE_PERCENT 90      // ...and released below this
#define SEND_DIGITAL_TRIGGERS false     // false: triggers are analog only, like an Xbox controller
#define GRIPS_ALSO_A_AND_X false        // Steam Controller grips also press A (left) and X (right)

// Stick centring when a controller connects: the resting position is measured and taken as
// the centre, unless the stick is pushed further than this (then nothing is changed).
#define STICK_CENTERING true
#define STICK_CENTER_MAX_PERCENT 20

// ----- Guide (Xbox / Steam / PS) button -----
// The board holds the Guide button back while it is down:
//   quick press and release      -> Guide button for the game / Moonlight (sent on release)
//   hold alone GUIDE_HOME_MS     -> Fire TV Home
//   Guide + D-pad up / down      -> volume up / down
//   Guide + D-pad left           -> mute
//   Guide + D-pad right          -> play / pause
//   Guide + LB / RB              -> move this controller to the previous / next player number
//   Guide + Y for PAIRING_HOLD_MS -> accept new Bluetooth controllers for PAIRING_WINDOW_MS
//   Guide + Y for FORGET_HOLD_MS  -> forget all Bluetooth pairings
#define GUIDE_HOME_MS 1000
#define GUIDE_TAP_MS 100
#define PAIRING_HOLD_MS 3000
#define FORGET_HOLD_MS 10000

// ----- Bluetooth pairing window -----
// New Bluetooth controllers are accepted for PAIRING_WINDOW_MS after power-up (with no time
// limit while nothing is paired yet) and after Guide + Y. Paired controllers always reconnect.
#define PAIRING_WINDOW_MS 60000

// Bluetooth keyboards and mice: true = a keyboard or mouse that connects during the pairing
// window is dropped once Bluepad32 has identified it (its pairing is deleted, and it is
// ignored until the bridge restarts), so it cannot take a player place. Decided after
// connecting, from the vendor/product ID, so controllers that announce themselves as a mouse
// (the Steam Controller does) are kept. false = keep them too (they get no player place).
#define BT_DROP_KEYBOARDS_AND_MICE true

// ----- Lizard mode (Steam Controller only; Start + Select together) -----
#define LIZARD_MODE_ALLOWED true
#define COMBO_WINDOW_MS 150
#define COMBO_TAP_MS 40
#define LIZARD_MOUSE_SPEED 75           // percent at full speed (pico-1.6: 25 % slower than 100)
// Right trackpad as a trackball (pico-2.0, modelled on the Steam Controller's own trackball
// mode): slow finger movement moves the cursor LIZARD_PRECISION_PERCENT as far per mm as
// fast movement (fine control), rising to full between the two speeds below; a little
// smoothing removes jitter; a resting or pressing thumb does not nudge the cursor; a flick
// keeps the cursor rolling until friction stops it (touch the pad to stop it).
#define LIZARD_PRECISION_PERCENT 40
#define LIZARD_PRECISION_SLOW 15        // finger speed (pad units per ms; 1 mm = 1,640 units) for full precision
#define LIZARD_PRECISION_FAST 150       // finger speed for full speed
#define LIZARD_SMOOTHING_PERCENT 50     // 0 = none
#define LIZARD_START_THRESHOLD 600      // pad units (about 0.4 mm) a still thumb must move before the cursor does
#define LIZARD_TRACKBALL true           // flicks keep rolling
#define LIZARD_TRACKBALL_FRICTION 2     // 1 low (rolls long), 2 medium, 3 high (stops quickly)
#define LIZARD_ARROW_PERCENT 50
#define LIZARD_RIGHT_PAD_CLICK true
#define LIZARD_SCROLL true
#define LIZARD_SCROLL_NATURAL true
#define LIZARD_SCROLL_HORIZONTAL true
#define LIZARD_SCROLL_STEP 5333         // pad units per scroll notch; higher = slower (pico-1.6: 4000 / 0.75)
#define LIZARD_KEYBOARD_BUTTON true     // Y = Ctrl + Alt + O (on-screen keyboard shortcut on the PC)

// ----- Trackpad haptics (Steam Controller only) -----
#define HAPTIC_SWITCH_PULSE true
#define HAPTIC_LIZARD_TICKS true
// Lizard mode ticks (pico-2.0): short, light clicks like a trackball rolling, one per
// HAPTIC_TICK_COUNTS of cursor travel (also while the cursor glides), none for a resting
// thumb; also one per scroll notch on the left pad. HAPTIC_TICK_PULSE_US is the pulse length
// (lighter = shorter; pico-1.6's ticks were about 980 microseconds; pico-2.0 used 300,
// pico-2.2 is 25 % lighter on both pads).
#define HAPTIC_TICK_PULSE_US 225
#define HAPTIC_TICK_COUNTS 20
#define HAPTIC_TICK_GAP_MS 12
#define HAPTIC_PULSE_STRENGTH 220

// ----- Gyro aiming (Steam Controller only; hold both grips) -----
// pico-1.7: press both grips together and hold them to aim with the gyro (the
// turning speed is added to the right stick; no grip buttons are sent). One grip on its own
// is its button (left = C / button 3, right = Z / button 6), sent once GYRO_GRIPS_WINDOW_MS
// has passed without the other grip (a quick tap is still sent). A grip already held as a
// button, then the other grip = both buttons, no gyro.
#define GYRO_AIMING true
#define GYRO_GRIPS_WINDOW_MS 150        // how close together the two grips must be pressed
#define GYRO_FULL_STICK_DPS 150.0f
#define GYRO_MIN_STICK_PERCENT 15
#define GYRO_DEADZONE_DPS 1.5f
#define GYRO_INVERT_X false
#define GYRO_INVERT_Y false

// ----- Controller feedback -----
// Player number: Xbox 360 ring lights show it; other controllers buzz once per player number
// when they get one (Steam Controller trackpads, rumble on the others).
#define PLAYER_NUMBER_BUZZ true
#define FEEDBACK_STRENGTH 160           // 1..255, rumble and trackpad pulses
// Low battery: a warning buzz (3 short pulses) when the level drops to this or below
// (255 = full), repeated every LOW_BATTERY_REPEAT_MS.
#define LOW_BATTERY_WARNING true
#define LOW_BATTERY_LEVEL 25
#define LOW_BATTERY_REPEAT_MS 300000

// ----- Fire TV asleep -----
// Turn off Xbox 360 wireless controllers when the Fire TV has been asleep (USB suspended or
// disconnected) for this long. 0 = never.
#define SLEEP_POWER_OFF_360_MS 30000

// ----- Self-recovery -----
// The board restarts itself if either core stops for this long. Pairings are kept.
#define WATCHDOG_MS 3000
// After such a restart, blink on the green LED how far each core got (see bridge_diag.h).
#define STARTUP_BLINK_CODES true

// ----- Board LED (the small green LED on the Pico 2 W) -----
// Off by default. When on: blinks while new Bluetooth controllers are accepted, steady while
// at least one controller is connected.
#define STATUS_LED_ENABLED true  // on while testing (pico-1.3); false = LED always off
