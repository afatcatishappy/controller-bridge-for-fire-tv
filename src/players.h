// players.h - player numbers, button mapping, lizard mode and the Guide-button functions
// (core 1 only).
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void players_init(void);
// Call every loop; does its work once per millisecond.
void players_task(uint32_t now_ms);

#ifdef __cplusplus
}
#endif
