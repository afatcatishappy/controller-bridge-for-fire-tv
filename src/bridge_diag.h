// bridge_diag.h - start-up trace kept across a watchdog restart, shown as LED blinks.
//
// Each core writes how far it got into a watchdog scratch register (these survive a
// watchdog restart). A crash (HardFault, or a panic, which ends in one) is recorded too.
// After a restart caused by the watchdog, the board blinks the record on its green LED:
//   first group  = how far the main core (Bluetooth) got:   1..6
//   pause
//   second group = how far the second core (USB) got:        1..6 (none: it never started)
//   then 1 long flash if the main core crashed, 2 long flashes if the USB core crashed.
// Stages are listed in bridge_diag.c.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void diag_capture_at_boot(void);  // first thing in main(): read and clear the record
void diag_stage(uint32_t core, uint32_t stage);
void diag_show_last_boot(void);   // after the radio is up (the LED is on the radio chip)

#ifdef __cplusplus
}
#endif
