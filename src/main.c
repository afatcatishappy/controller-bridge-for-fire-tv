// main.c - Controller Bridge for Fire TV, Raspberry Pi Pico 2 W firmware.
//
// Core 0: Bluetooth (CYW43 radio, BTstack, Bluepad32) - see bt_platform.c.
// Core 1: USB device to the Fire TV, USB host for wired Xbox controllers, player logic -
//         see usb_device.c, xinput_host.c, players.cpp.
// Debug log: UART0 on GP0 (TX) / GP1 (RX), 115200 baud.
#include <stdio.h>

#include <btstack_run_loop.h>
#include <pico/cyw43_arch.h>
#include <uni.h>

#include "bridge_diag.h"
#include "bridge_shared.h"
#include "usb_log.h"
#include "hardware/clocks.h"
#include "hardware/watchdog.h"
#include "pico/multicore.h"
#include "pico/stdlib.h"
#include "players.h"
#include "sdkconfig.h"
#include "settings.h"
#include "usb_device.h"
#include "xinput_host.h"

#ifndef CONFIG_BLUEPAD32_PLATFORM_CUSTOM
#error "Pico W must use BLUEPAD32_PLATFORM_CUSTOM"
#endif

struct uni_platform* bridge_bt_platform(void);

// The USB core's stack (the SDK default is 2 KB; USB host enumeration and the player logic
// get more room here).
static uint32_t core1_stack[8192 / sizeof(uint32_t)];

static void core1_main(void) {
    diag_stage(1, 1);
    // Core 0 pauses this core briefly while it saves Bluetooth pairings to flash.
    multicore_lockout_victim_init();
    diag_stage(1, 2);
    usbdev_init();
    diag_stage(1, 3);
    xinput_host_init();
    diag_stage(1, 4);
    players_init();
    diag_stage(1, 5);
    bool first = true;
    while (true) {
        if (first) {
            diag_stage(1, 6);
            first = false;
        }
        uint32_t now = to_ms_since_boot(get_absolute_time());
        core1_heartbeat_ms = now;
        usbdev_task();
        xinput_host_task(now);
        players_task(now);
    }
}

int main(void) {
    // The USB host port (Pico-PIO-USB) needs a system clock that is a multiple of 12 MHz.
    diag_capture_at_boot();
    diag_stage(0, 1);
    set_sys_clock_khz(120000, true);
    stdio_init_all();
#if USB_DEBUG_SERIAL
    usb_log_init();  // log copy for the USB serial port (debug builds only)
#endif
    bool restarted = watchdog_caused_reboot();
    watchdog_enable(8000, true);  // generous while the radio starts; shortened once running
    printf("\nController Bridge %s%s\n", BRIDGE_VERSION, restarted ? " (restarted by the watchdog)" : "");

    shared_init();
    if (cyw43_arch_init()) {
        printf("Radio start failed; restarting\n");
        while (true)
            tight_loop_contents();  // the watchdog restarts the board
    }
    diag_stage(0, 2);
    diag_show_last_boot();  // blink code if the last run ended in a watchdog restart
    cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 1);  // on until Bluetooth is ready

    multicore_launch_core1_with_stack(core1_main, core1_stack, sizeof(core1_stack));
    diag_stage(0, 3);

    uni_platform_set_custom(bridge_bt_platform());
    uni_init(0, NULL);
    diag_stage(0, 4);
    btstack_run_loop_execute();  // does not return
    return 0;
}
