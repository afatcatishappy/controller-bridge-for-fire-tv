// usb_log.h - copy of the log (everything printed: the bridge's and Bluepad32's messages) on a
// USB serial port, when USB_DEBUG_SERIAL is on in settings.h. On Windows it is a COM port:
// open it in the Arduino IDE Serial Monitor (any speed) or PuTTY. The last 32 KB are kept,
// so the start-up log is still there when the port is opened later.
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

// Core 0, right after stdio_init_all().
void usb_log_init(void);
// Core 1, every loop: sends what is waiting to the USB serial port.
void usb_log_task(void);

#ifdef __cplusplus
}
#endif
