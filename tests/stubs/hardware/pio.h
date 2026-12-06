#pragma once
#include <stdbool.h>
#include <stdint.h>
#ifndef UINT_DEFINED
#define UINT_DEFINED
typedef unsigned int uint;
#endif
// Test stand-in: PIO 2 is taken by the radio driver (as on the Pico 2 W), PIO 0 and 1 are free.
#define NUM_PIOS 3
#define NUM_PIO_STATE_MACHINES 4
typedef struct { int index; } pio_hw_t;
typedef pio_hw_t* PIO;
typedef struct { const uint16_t* instructions; uint8_t length; int8_t origin; } pio_program_t;
extern pio_hw_t stub_pio[NUM_PIOS];
extern bool stub_pio_sm_claimed[NUM_PIOS][NUM_PIO_STATE_MACHINES];
static inline PIO pio_get_instance(uint i) { return &stub_pio[i]; }
static inline bool pio_sm_is_claimed(PIO pio, uint sm) { return stub_pio_sm_claimed[pio->index][sm]; }
static inline bool pio_can_add_program_at_offset(PIO pio, const pio_program_t* p, uint off) {
    (void)p; (void)off;
    bool any = false;
    for (int sm = 0; sm < NUM_PIO_STATE_MACHINES; sm++) any |= stub_pio_sm_claimed[pio->index][sm];
    return !any;
}
