# Third-party notices (Pico 2 W firmware)

The Pico 2 W firmware (`controller_bridge.uf2`) is built from this project's own code (MIT,
see `LICENSE`) and the libraries below. Their full license texts are in `third_party_licenses/`.
Anyone sharing the source or a built `.uf2` must keep this file and that folder with it.

| Component | Version used | License | Copyright |
|---|---|---|---|
| Bluepad32 (Bluetooth controller support) | develop branch, commit 36ece15 | Apache License 2.0 | Copyright 2019 Ricardo Quesada |
| BTstack (Bluetooth stack) | as bundled with Pico SDK 2.3.1 (commit eb0bb8b) | BlueKitchen license (personal / non-commercial), plus Raspberry Pi's license for Pico W, Pico 2 W and RM2 | Copyright (C) 2009 BlueKitchen GmbH |
| cyw43-driver (radio chip driver) | as bundled with Pico SDK 2.3.1 (commit 055d642) | George Robotics license (personal / non-commercial), plus Raspberry Pi's license for its chips | Copyright (C) 2019-2022 George Robotics Pty Ltd |
| Raspberry Pi Pico SDK | 2.3.1 | BSD 3-Clause | Copyright 2020 (c) 2020 Raspberry Pi (Trading) Ltd. |
| TinyUSB (USB device and host stack) | as bundled with Pico SDK 2.3.1 (0.18.0, commit 86ad6e5) | MIT | Copyright (c) 2018, hathach (tinyusb.org) |
| Pico-PIO-USB (USB host port on GP16/GP17) | commit c55e698 | MIT | Copyright (c) 2021 sekigon-gonnoc |

## Files in this repository that come from other projects

| File | From | License |
|---|---|---|
| `bp32_patches/uni_bt_le.c` | Bluepad32, with pull request 225 and this project's changes (marked in the file) | BlueKitchen license (header kept) and Copyright 2023 Ricardo Quesada |
| `bp32_patches/uni_bt_le_pr225.diff` | the change above, as a patch | as `uni_bt_le.c` |
| `bp32_patches/uni_hid_parser_steam.c` | Bluepad32, with this project's changes (listed at the top) | Apache License 2.0, Copyright 2023 Ricardo Quesada |
| `src/sdkconfig.h` | Bluepad32 Pico W example, unchanged | Apache License 2.0, Copyright 2019 Ricardo Quesada |
| `src/btstack_config.h` | Bluepad32 Pico W example, unchanged (based on Raspberry Pi's pico-examples) | Apache License 2.0; BSD 3-Clause (Raspberry Pi) |
| `pico_sdk_import.cmake` | Raspberry Pi Pico SDK, unchanged | BSD 3-Clause, Copyright 2020 Raspberry Pi (Trading) Ltd. |

Everything else is this project's own code under the MIT license (`LICENSE`).

## What this means in practice

- **Personal use, and sharing the project for free**: allowed.
- **Bluetooth parts (BTstack, cyw43-driver)**: on their own they are licensed for personal,
  non-commercial use only. Raspberry Pi's licenses (`BTstack-RaspberryPi.txt`,
  `cyw43-driver-RaspberryPi.txt`) also allow commercial use, but only on Raspberry Pi hardware
  (Pico W, Pico 2 W, RM2 module, Raspberry Pi chips). The firmware must not be moved to another
  Bluetooth chip without other licenses.
- **Bluepad32 files in `bp32_patches/`**: modified copies, still Apache License 2.0; each
  file says what was changed.
- **Controller protocols**: the Xbox and Steam Controller packet formats were taken from public
  documentation of open drivers (Linux xpad, SDL, xboxdrv) as reference only; no code from
  those GPL projects is included.

## USB vendor and product ID

The USB ID is set in `src/settings.h` (`USB_VENDOR_ID` / `USB_PRODUCT_ID`). The project is
waiting for its own product ID from pid.codes (vendor ID 0x1209); until then the public source
uses pid.codes' shared test ID 1209:0001, which is for testing only. Anyone sharing changed
firmware as their own project should get their own ID (pid.codes gives free ones to
open-source projects; Raspberry Pi also gives product IDs for products built on its chips).

## Names

Product and company names belong to their owners (see "Trademarks" in `README.md`). The
project only uses them to say what it works with; it is not affiliated with, endorsed by or
sponsored by any of them. Credits and thanks are in `README.md`.
