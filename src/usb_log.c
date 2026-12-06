// usb_log.c - see usb_log.h.
#include "usb_log.h"

#include "settings.h"

#if USB_DEBUG_SERIAL
#include <stdint.h>

#include "hardware/sync.h"
#include "pico/stdio.h"
#include "pico/stdio/driver.h"
#include "tusb.h"

#define LOG_BUF_SIZE 32768u  // power of two
static char log_buf[LOG_BUF_SIZE];
static uint32_t head, tail;  // free-running write / read positions
static spin_lock_t* lock;
static uint32_t dropped;

// stdio output from either core: append, dropping the oldest text when full
static void log_out_chars(const char* s, int len) {
    uint32_t save = spin_lock_blocking(lock);
    for (int i = 0; i < len; i++) {
        log_buf[head % LOG_BUF_SIZE] = s[i];
        head++;
    }
    if (head - tail > LOG_BUF_SIZE) {
        dropped += head - tail - LOG_BUF_SIZE;
        tail = head - LOG_BUF_SIZE;
    }
    spin_unlock(lock, save);
}

static stdio_driver_t log_driver = {
    .out_chars = log_out_chars,
#if PICO_STDIO_ENABLE_CRLF_SUPPORT
    .crlf_enabled = true,
#endif
};

void usb_log_init(void) {
    lock = spin_lock_init((uint)spin_lock_claim_unused(true));
    stdio_set_driver_enabled(&log_driver, true);
}

void usb_log_task(void) {
    if (!tud_cdc_connected()) {  // no terminal open (DTR off): keep the text
        tud_cdc_read_flush();
        return;
    }
    tud_cdc_read_flush();  // typed text is ignored
    char chunk[64];
    uint32_t room = tud_cdc_write_available();
    while (room > 0) {
        uint32_t n = 0;
        uint32_t save = spin_lock_blocking(lock);
        while (n < room && n < sizeof(chunk) && tail != head) {
            chunk[n++] = log_buf[tail % LOG_BUF_SIZE];
            tail++;
        }
        spin_unlock(lock, save);
        if (n == 0)
            break;
        tud_cdc_write(chunk, n);
        room -= n;
    }
    tud_cdc_write_flush();
}

// A terminal opened the port: say so in the log (the text kept so far follows)
void tud_cdc_line_state_cb(uint8_t itf, bool dtr, bool rts) {
    (void)itf;
    (void)rts;
    if (dtr && dropped)
        printf("[log: %lu older bytes were dropped]\n", (unsigned long)dropped);
}

#else
void usb_log_init(void) {}
void usb_log_task(void) {}
#endif
