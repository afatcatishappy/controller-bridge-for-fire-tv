# Controller Bridge for Fire TV

The purpose of this project is to use a 2015 Steam Controller over Bluetooth, and various other controllers I have lying around unused, with the Amazon Luna service and with Sunshine/Moonlight streaming from a local PC, using the Fire TV as hassle-free as possible. The goal is to make wired and wireless controllers all work through a single controller hub. There is no affiliation with these brands, and the project is free to use. The Windows compatibility and detection are not needed, but were used for testing. The Steam Controller was the main focus of this project. Maybe someone will find this useful. I will add more details and instructions later.

Free, open-source firmware for the Raspberry Pi Pico 2 W (version pico-2.4).

**Status: source preview.** The first firmware download follows once the project has its own
USB product ID (see "License").

Plugs into a Fire TV (through a USB OTG hub) and shows up as up to four ordinary USB gamepads,
plus a small keyboard, a mouse and media keys. Controllers connect to the board, not to the
Fire TV:

- **Bluetooth**: anything Bluepad32 supports (Steam Controller, Xbox Wireless Controllers,
  DualShock 4, DualSense, Nintendo Switch Pro Controller, 8BitDo and more). The Steam
  Controller also gets lizard mode (trackpad mouse with a trackball feel, scrolling and keys),
  an on-screen keyboard button, trackpad haptics and gyro aiming.
- **USB, on the board's second USB port**: Xbox 360 wired pads, the Xbox 360 wireless receiver
  (up to 4 pads), Xbox One / Series / Elite wired. A USB hub on that port is fine.

No vendor IDs are copied: the Fire TV sees a generic "Controller Bridge".

## Hardware needed

| Part | What it is for | Used and tested |
|---|---|---|
| Raspberry Pi Pico 2 W | runs the bridge (Bluetooth and USB) | Freenove Raspberry Pi Pico 2 W with pre-soldered headers |
| Micro-USB data cable | Pico to the Fire TV adapter (or to a PC) | the micro-USB cable that comes with the Freenove board (charge-only cables do not work) |
| USB OTG adapter for the Fire TV | gives the Fire TV Stick a USB-A port and power | AuviPal 3-in-1 micro-USB OTG adapter (2 USB-A ports, Ethernet, power input) |
| USB-A socket for wired controllers (optional) | the bridge's second USB port, wired to GP16 / GP17 | USB-A female to 9-pin motherboard header (Dupont) cable |
| Fire TV | the TV device | Fire TV Stick 4K Plus |

Tested controllers: Steam Controller (2015, Bluetooth LE firmware) and a wired Xbox Elite
controller, also both at once. Also tested on a Windows PC. Similar parts from other makers
should work; these are simply the ones used for testing.

## Wiring the second USB port (for wired controllers)

| Pico 2 W pin | Signal | USB-A socket (or 9-pin header cable) |
|---|---|---|
| 40 (VBUS) | 5 V | VCC (red, header pin 1) |
| 38 (GND) | ground | GND (black, header pin 7) |
| 21 (GP16) | D+ | D+ (green, header pin 5) |
| 22 (GP17) | D- | D- (white, header pin 3) |

22-ohm resistors in series with D+ and D- are optional. The 5 V comes from the Fire TV side
(the Pico's own USB port), so it is limited by what the OTG hub supplies; a powered hub helps
with several wired controllers.

The Pico's own micro-USB port goes to the Fire TV's OTG hub.

## Installing the firmware

1. Hold the BOOTSEL button on the Pico 2 W and plug it into a PC. A drive called RP2350 appears.
2. Copy `controller_bridge.uf2` onto that drive. The board restarts with the new firmware.

Pairings are kept when the firmware is updated.

## Using it

**Pairing Bluetooth controllers.** For 60 seconds after the board powers up, new controllers
are accepted (with no time limit while nothing is paired yet). Put the controller in pairing
mode as usual (Steam Controller: hold Steam + Y). Paired controllers reconnect at any time.
To pair another one later: hold **Guide + Y for 3 seconds** (the controller buzzes, Xbox 360
lights blink) and pair within 60 seconds. Hold **Guide + Y for 10 seconds** to forget all
pairings.

**The Guide button** (Xbox / Steam / PS button):

| Press | Does |
|---|---|
| quick press | Guide button for the game or Moonlight (sent when you let go) |
| hold 1 second | Fire TV Home |
| Guide + D-pad up / down | volume up / down |
| Guide + D-pad left | mute |
| Guide + D-pad right | play / pause |
| Guide + LB / RB | previous / next player number (swaps with whoever has it) |
| Guide + Y, 3 s / 10 s | pairing window / forget all pairings |

**Player numbers.** Each controller gets the lowest free player number when it connects.
Xbox 360 ring lights show it; other controllers buzz once per player number (Bluetooth pads
with player lights also show it there). A fifth controller waits for a free number.

**Steam Controller.** Start + Select together switches lizard mode (mouse on the right
trackpad, scroll on the left, A = Enter, B = Escape, Select = Tab, Y = Ctrl + Alt + O, trigger
clicks = mouse buttons). The right trackpad works like the Steam Controller's own trackball
mode: slow movements are fine and precise, a flick keeps the cursor rolling until friction
stops it (touch the pad to stop it), and light clicks follow the rolling (settings
`LIZARD_PRECISION_PERCENT`, `LIZARD_TRACKBALL_FRICTION`, `HAPTIC_TICK_PULSE_US`).

**Gyro aiming.** Press both grips together and hold them to aim with the gyro; one grip on
its own is its button (left = C, right = Z).

**D-pad.** The left trackpad, pressed in, is the D-pad with diagonals like an Xbox D-pad: the direction
comes from where your thumb is while it stays clicked, so sliding around the pad goes through
all eight (`DPAD_DIAGONAL_DEGREES` sets how wide the diagonals are, 40 by default, 0 = four
directions only; `DPAD_PAD_ROTATION_DEGREES` allows for the pad's 15-degree tilt in the
controller; `DPAD_HYSTERESIS_DEGREES` stops flicker at zone edges).

**Elite paddles.** Upper and lower right (P1, P2) are buttons C and Z; upper and lower left
(P3, P4) are buttons 16 and 17 (Windows shows them; Android may not use them). With
`GAMEPAD_WINDOWS_COMPATIBLE` false they are Android's BUTTON_1 and BUTTON_2 instead.

**Other features.** Stick centering when a controller connects; a warning buzz (3 pulses) at
low battery; Xbox 360 wireless pads switch off 30 seconds after the Fire TV goes to sleep; a
button press can wake the Fire TV (if it allows that); the board restarts itself if it ever
hangs (about 3 seconds).

All of this can be changed in `src/settings.h`.

## Windows or Fire TV

The bridge tells Windows from the Fire TV while it is being plugged in (Windows asks for its
configuration with a 255-byte request, the Fire TV with 9 bytes) and the log says which it
found. On Windows the analog triggers are the X / Y rotation axes, so Windows Game
Controllers shows them; on the Fire TV they are Brake / Accelerator, which Android reads as
triggers. `TRIGGER_AXES` in `src/settings.h` can force either one.

## Reading the log (testing on a PC)

The normal build has no USB log port (since pico-2.1). When a problem needs the log, build
with the CMake option `-DBRIDGE_USB_LOG=ON`: the bridge then also appears as a USB serial
port ("Controller Bridge log"; on Windows a COM port in Device Manager under Ports). Open it
in the Arduino IDE Serial Monitor (any speed) or PuTTY. The last 32 KB of the log are kept,
so the start-up messages are still there when you open the port later. The Fire TV ignores
the port. The same log also goes to UART0 (GP0, 115200 baud).

The green LED (with `STATUS_LED_ENABLED`): blinking = accepting new Bluetooth controllers,
steady = at least one controller connected, off = neither.

## If the board keeps restarting

The board restarts itself if it ever stops working (the watchdog). After such a restart it
blinks on its green LED how far it got, then starts again:

1. a first group of short blinks: how far the main core (Bluetooth) got, 1 to 6
2. a pause, then a second group: how far the USB core got, 1 to 6 (no second group: it never
   started)
3. then 1 long flash if the main core crashed, or 2 long flashes if the USB core crashed

| Number | Main core reached | USB core reached |
|---|---|---|
| 1 | started | started |
| 2 | radio ready | flash-pause support ready |
| 3 | USB core launched | USB to the Fire TV started |
| 4 | Bluetooth starting | USB host port started |
| 5 | Bluetooth ready | player logic ready |
| 6 | running | running |

Set `STARTUP_BLINK_CODES` to false in `src/settings.h` to turn this off.

## Notes

- Moonlight passes every one of the four gamepads to the PC, so the PC sees four controllers.
  Set `PLAYER_SLOTS` lower if that is a problem.
- Sunshine needs keyboard and mouse input turned on for lizard mode.
- Saving a new Bluetooth pairing pauses the USB port for wired controllers for a moment.
- Debug log: UART0, GP0 (TX) at 115200 baud.

## Building

Needs the Arm GNU toolchain, CMake, Ninja, and:

- Pico SDK 2.3.1 with its submodules
- Bluepad32, develop branch commit 36ece15 (unchanged; the patched files in `bp32_patches/`
  are swapped in by the build)
- Pico-PIO-USB commit c55e698

```
cmake -G Ninja -B build -DPICO_SDK_PATH=... -DBLUEPAD32_ROOT=... -DPICO_PIO_USB_PATH=...
ninja -C build
```

The result is `build/controller_bridge.uf2`. The tests in `tests/` run on a PC with gcc
(see the commands at the top of each file).

## License

MIT for this project's own code (`LICENSE`). Libraries and copied files keep their own
licenses; see `THIRD_PARTY_NOTICES.md`. The Bluetooth parts may only be used on Raspberry Pi
hardware or for personal, non-commercial use (see the notices).

USB ID: the project is waiting for its own product ID from pid.codes. Until then the source
uses pid.codes' shared test ID 1209:0001, which is for testing only, and no firmware download
is published. If you share changed firmware as your own project, get your own ID.

## Credits and thanks

This project is built on the work of others:

- [Bluepad32](https://github.com/ricardoquesada/bluepad32) by Ricardo Quesada (Apache 2.0):
  Bluetooth controller support. Patched copies of two of its files are in `bp32_patches/`, and
  `src/sdkconfig.h` / `src/btstack_config.h` come from its Pico W example.
- Bluepad32 pull request 225 (Steam Controller Bluetooth reconnect fix), applied by hand.
- [BTstack](https://github.com/bluekitchen/btstack) by BlueKitchen GmbH: the Bluetooth stack.
- [cyw43-driver](https://github.com/georgerobotics/cyw43-driver) by George Robotics: the radio
  chip driver.
- [Raspberry Pi Pico SDK](https://github.com/raspberrypi/pico-sdk) and
  [pico-examples](https://github.com/raspberrypi/pico-examples) by Raspberry Pi (BSD 3-Clause).
- [TinyUSB](https://github.com/hathach/tinyusb) by Ha Thach (hathach) (MIT): USB device and host
  stack.
- [Pico-PIO-USB](https://github.com/sekigon-gonnoc/Pico-PIO-USB) by sekigon-gonnoc (MIT): the
  second USB port.
- [pid.codes](https://pid.codes): free USB product IDs for open-source projects.

Thanks to these projects, used as references only (no code copied):

- [SDL](https://github.com/libsdl-org/SDL) (Simple DirectMedia Layer): the Steam Controller
  report layout, button bits and the 15-degree trackpad rotation.
- The Linux kernel's xpad and hid-steam drivers, and xboxdrv: Xbox controller protocols.
- The Linux kernel mailing list discussion of the 255-byte first configuration request, and
  public notes on USB enumeration by operating system: telling Windows from the Fire TV.
- Valve's Steam Input documentation of the trackpad mouse settings: the trackball feel.

Written with help from Claude, an AI assistant made by Anthropic.

## Trademarks

Fire TV and Luna are trademarks of Amazon.com, Inc. or its affiliates. Xbox, Xbox Elite and Windows are
trademarks of the Microsoft group of companies. Steam and Steam Controller are trademarks of
Valve Corporation. Android is a trademark of Google LLC. DualShock and DualSense are trademarks
of Sony Interactive Entertainment Inc. Nintendo Switch is a trademark of Nintendo. Raspberry Pi
and Pico are trademarks of Raspberry Pi Ltd. Bluetooth is a registered trademark of Bluetooth
SIG, Inc. Linux is the registered trademark of Linus Torvalds. macOS is a trademark of Apple
Inc. Freenove, AuviPal, 8BitDo, Arduino, Moonlight, Sunshine, PuTTY and other names belong to
their respective owners.

This project is not affiliated with, endorsed by or sponsored by any of these companies. Their
names are used only to say what the project works with or was tested with.
