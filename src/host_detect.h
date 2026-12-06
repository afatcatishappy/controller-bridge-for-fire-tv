// host_detect.h - tells Windows apart from the Fire TV (pico-1.8).
//
// During enumeration Windows asks for the configuration descriptor with wLength = 255 at
// once (it has done so since Windows 95 OSR2.1); Linux, and so Android and the Fire TV,
// asks for the first 9 bytes and then the full length (macOS too). The first such request
// after each bus reset decides; usb_device.c watches the setup packets for it.
//
// On Windows the gamepad triggers are described as Rx / Ry (Windows Game Controllers shows
// those; it shows nothing for Brake / Accelerator); elsewhere they stay Brake / Accelerator
// (the Fire TV reads those as triggers; it reads Rx / Ry as a second stick).
// Only the usages change (6 bytes, same length), so the report itself is the same.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef enum { HOST_UNKNOWN = 0, HOST_WINDOWS = 1, HOST_OTHER = 2 } host_kind_t;

// From the wLength of the first GET_DESCRIPTOR(CONFIGURATION) request.
static inline host_kind_t host_from_first_config_request(uint16_t wLength) {
    return wLength == 255 ? HOST_WINDOWS : HOST_OTHER;
}

// Brake / Accelerator usages -> Rx / Ry in a copy of the gamepad report descriptor.
// Returns false (copy unchanged) if the trigger block is not found.
static inline bool host_patch_triggers_rx_ry(uint8_t* desc, size_t len) {
    static const uint8_t from[6] = {0x05, 0x02, 0x09, 0xC5, 0x09, 0xC4};  // Simulation: Brake, Accelerator
    static const uint8_t to[6] = {0x05, 0x01, 0x09, 0x33, 0x09, 0x34};    // Generic Desktop: Rx, Ry
    for (size_t i = 0; i + sizeof(from) <= len; i++) {
        if (memcmp(desc + i, from, sizeof(from)) == 0) {
            memcpy(desc + i, to, sizeof(to));
            return true;
        }
    }
    return false;
}
