// bridge_diag.c - see bridge_diag.h
//
// Main core (0) stages:  1 started, 2 radio ready, 3 USB core launched, 4 Bluetooth starting,
//                        5 Bluetooth ready, 6 running (watchdog timer ticking)
// USB core (1) stages:   1 started, 2 flash-pause support ready, 3 USB to the Fire TV started,
//                        4 USB host port started, 5 player logic ready, 6 running
#include "bridge_diag.h"

#include <stdio.h>

#include <pico/cyw43_arch.h>

#include "hardware/structs/watchdog.h"
#include "hardware/watchdog.h"
#include "pico/platform.h"
#include "pico/time.h"
#include "settings.h"

#define DIAG_MAGIC 0xB1D60000u
#define DIAG_MASK 0xFFFF0000u
#define SCRATCH_CORE0 0
#define SCRATCH_CORE1 1
#define SCRATCH_FAULT 2

static uint32_t last_stage[2];
static uint32_t last_fault;  // 0 none, 1 main core crashed, 2 USB core crashed
static bool last_was_watchdog;

void diag_capture_at_boot(void) {
    last_was_watchdog = watchdog_caused_reboot();
    for (int c = 0; c < 2; c++) {
        uint32_t v = watchdog_hw->scratch[SCRATCH_CORE0 + c];
        last_stage[c] = ((v & DIAG_MASK) == DIAG_MAGIC) ? (v & 0xFF) : 0;
    }
    uint32_t f = watchdog_hw->scratch[SCRATCH_FAULT];
    last_fault = ((f & DIAG_MASK) == DIAG_MAGIC) ? (f & 0xFF) : 0;
    watchdog_hw->scratch[SCRATCH_CORE0] = 0;
    watchdog_hw->scratch[SCRATCH_CORE1] = 0;
    watchdog_hw->scratch[SCRATCH_FAULT] = 0;
}

void __not_in_flash_func(diag_stage)(uint32_t core, uint32_t stage) {
    watchdog_hw->scratch[core ? SCRATCH_CORE1 : SCRATCH_CORE0] = DIAG_MAGIC | (stage & 0xFF);
}

// Replaces the Pico SDK's HardFault handler (a panic also ends here, through a breakpoint).
// Record which core crashed and wait: the watchdog restarts the board.
void __attribute__((used)) __not_in_flash_func(isr_hardfault)(void) {
    watchdog_hw->scratch[SCRATCH_FAULT] = DIAG_MAGIC | (get_core_num() ? 2u : 1u);
    while (true)
        __asm volatile("nop");
}

static void led(bool on) {
    cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, on);
}

static void blinks(uint32_t n, uint32_t on_ms, uint32_t off_ms) {
    for (uint32_t i = 0; i < n; i++) {
        led(true);
        sleep_ms(on_ms);
        led(false);
        sleep_ms(off_ms);
        watchdog_update();
    }
}

void diag_show_last_boot(void) {
    if (last_was_watchdog)
        printf("Last run ended in a watchdog restart: main core stage %lu, USB core stage %lu, crash %lu\n",
               (unsigned long)last_stage[0], (unsigned long)last_stage[1], (unsigned long)last_fault);
    if (!STARTUP_BLINK_CODES || !last_was_watchdog || (last_stage[0] == 0 && last_stage[1] == 0 && last_fault == 0))
        return;
    led(false);
    sleep_ms(800);
    watchdog_update();
    blinks(last_stage[0], 300, 300);  // main core
    sleep_ms(1200);
    watchdog_update();
    blinks(last_stage[1], 300, 300);  // USB core
    if (last_fault) {
        sleep_ms(1000);
        watchdog_update();
        blinks(last_fault, 1500, 500);  // 1 = main core crashed, 2 = USB core crashed
    }
    sleep_ms(1500);
    watchdog_update();
}
