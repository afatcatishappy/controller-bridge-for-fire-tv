// usb_device.c - USB descriptors and report sending (see usb_device.h).
//
// Each player has its own HID interface, so Android shows one gamepad per player. There is
// no USB serial number on purpose: Android then keeps the gamepads, keyboard and mouse as
// separate input devices (with a serial number it merges devices of the same USB device, and
// Moonlight then treats the arrow keys as D-pad presses).
//
// Gamepad report descriptor (GAMEPAD_WINDOWS_COMPATIBLE false): the application collection
// is a "Multi-axis Controller" with
// the 15 main buttons inside a "Game Pad" physical collection, so Linux maps them to the
// standard gamepad codes (A, B, C, X, Y, Z, L1, R1, L2, R2, SELECT, START, MODE, THUMBL,
// THUMBR). Two more buttons sit in a physical collection of their own, which Linux maps to
// BTN_0 / BTN_1 and Android to BUTTON_1 / BUTTON_2 (Elite paddles P3 / P4). With a "Game Pad"
// application they would land on codes Android does not map. Windows does not list a
// Multi-axis Controller as a game controller, so the default (GAMEPAD_WINDOWS_COMPATIBLE
// true) is the "Game Pad" layout instead (pico-1.5).
#include "usb_device.h"

#include <stdio.h>
#include <string.h>

#include "device/dcd.h"
#include "host_detect.h"
#include "settings.h"
#include "usb_log.h"
#include "tusb.h"

#define REPORT_ID_KEYBOARD 1
#define REPORT_ID_MOUSE 2
#define REPORT_ID_CONSUMER 3

#define ITF_COMBO PLAYER_SLOTS  // interface number of the keyboard / mouse / media keys
#define ITF_COUNT (PLAYER_SLOTS + 1)

#if PLAYER_SLOTS < 1 || PLAYER_SLOTS > 4
#error PLAYER_SLOTS must be 1..4
#endif

// ----- Report descriptors -----
#if GAMEPAD_WINDOWS_COMPATIBLE
// "Game Pad" application (Windows only lists Joystick and Game Pad
// collections as game controllers): 15 buttons, then the two extras as buttons 16 and 17.
static const uint8_t desc_gamepad[] = {
    0x05, 0x01,              // Usage Page (Generic Desktop)
    0x09, 0x05,              // Usage (Game Pad)
    0xA1, 0x01,              // Collection (Application)
    0x09, 0x30,              //   Usage (X)
    0x09, 0x31,              //   Usage (Y)
    0x09, 0x32,              //   Usage (Z)
    0x09, 0x35,              //   Usage (Rz)
    0x16, 0x01, 0x80,        //   Logical Minimum (-32767)
    0x26, 0xFF, 0x7F,        //   Logical Maximum (32767)
    0x75, 0x10,              //   Report Size (16)
    0x95, 0x04,              //   Report Count (4)
    0x81, 0x02,              //   Input (Data, Var, Abs)
    0x05, 0x02,              //   Usage Page (Simulation Controls)
    0x09, 0xC5,              //   Usage (Brake)
    0x09, 0xC4,              //   Usage (Accelerator)
    0x15, 0x00,              //   Logical Minimum (0)
    0x26, 0xFF, 0x03,        //   Logical Maximum (1023)
    0x75, 0x10,              //   Report Size (16)
    0x95, 0x02,              //   Report Count (2)
    0x81, 0x02,              //   Input (Data, Var, Abs)
    0x05, 0x01,              //   Usage Page (Generic Desktop)
    0x09, 0x39,              //   Usage (Hat switch)
    0x15, 0x01,              //   Logical Minimum (1)
    0x25, 0x08,              //   Logical Maximum (8)
    0x35, 0x00,              //   Physical Minimum (0)
    0x46, 0x3B, 0x01,        //   Physical Maximum (315)
    0x65, 0x14,              //   Unit (Degrees)
    0x75, 0x04,              //   Report Size (4)
    0x95, 0x01,              //   Report Count (1)
    0x81, 0x42,              //   Input (Data, Var, Abs, Null state)
    0x65, 0x00,              //   Unit (None)
    0x75, 0x04,              //   Report Size (4)   padding
    0x95, 0x01,              //   Report Count (1)
    0x81, 0x03,              //   Input (Const)
    0x05, 0x09,              //   Usage Page (Button)
    0x19, 0x01,              //   Usage Minimum (1)
    0x29, 0x0F,              //   Usage Maximum (15)
    0x15, 0x00,              //   Logical Minimum (0)
    0x25, 0x01,              //   Logical Maximum (1)
    0x75, 0x01,              //   Report Size (1)
    0x95, 0x0F,              //   Report Count (15)
    0x81, 0x02,              //   Input (Data, Var, Abs)
    0x75, 0x01,              //   Report Size (1)   padding
    0x95, 0x01,              //   Report Count (1)
    0x81, 0x03,              //   Input (Const)
    0x19, 0x10,              //   Usage Minimum (16)
    0x29, 0x11,              //   Usage Maximum (17)
    0x75, 0x01,              //   Report Size (1)
    0x95, 0x02,              //   Report Count (2)
    0x81, 0x02,              //   Input (Data, Var, Abs)
    0x75, 0x01,              //   Report Size (1)   padding
    0x95, 0x06,              //   Report Count (6)
    0x81, 0x03,              //   Input (Const)
    0xC0                     // End Collection
};
#else
static const uint8_t desc_gamepad[] = {
    0x05, 0x01,              // Usage Page (Generic Desktop)
    0x09, 0x08,              // Usage (Multi-axis Controller)
    0xA1, 0x01,              // Collection (Application)
    0x09, 0x30,              //   Usage (X)
    0x09, 0x31,              //   Usage (Y)
    0x09, 0x32,              //   Usage (Z)
    0x09, 0x35,              //   Usage (Rz)
    0x16, 0x01, 0x80,        //   Logical Minimum (-32767)
    0x26, 0xFF, 0x7F,        //   Logical Maximum (32767)
    0x75, 0x10,              //   Report Size (16)
    0x95, 0x04,              //   Report Count (4)
    0x81, 0x02,              //   Input (Data, Var, Abs)
    0x05, 0x02,              //   Usage Page (Simulation Controls)
    0x09, 0xC5,              //   Usage (Brake)
    0x09, 0xC4,              //   Usage (Accelerator)
    0x15, 0x00,              //   Logical Minimum (0)
    0x26, 0xFF, 0x03,        //   Logical Maximum (1023)
    0x75, 0x10,              //   Report Size (16)
    0x95, 0x02,              //   Report Count (2)
    0x81, 0x02,              //   Input (Data, Var, Abs)
    0x05, 0x01,              //   Usage Page (Generic Desktop)
    0x09, 0x39,              //   Usage (Hat switch)
    0x15, 0x01,              //   Logical Minimum (1)
    0x25, 0x08,              //   Logical Maximum (8)
    0x35, 0x00,              //   Physical Minimum (0)
    0x46, 0x3B, 0x01,        //   Physical Maximum (315)
    0x65, 0x14,              //   Unit (Degrees)
    0x75, 0x04,              //   Report Size (4)
    0x95, 0x01,              //   Report Count (1)
    0x81, 0x42,              //   Input (Data, Var, Abs, Null state)
    0x65, 0x00,              //   Unit (None)
    0x75, 0x04,              //   Report Size (4)   padding
    0x95, 0x01,              //   Report Count (1)
    0x81, 0x03,              //   Input (Const)
    0x09, 0x05,              //   Usage (Game Pad)
    0xA1, 0x00,              //   Collection (Physical)
    0x05, 0x09,              //     Usage Page (Button)
    0x19, 0x01,              //     Usage Minimum (1)
    0x29, 0x0F,              //     Usage Maximum (15)
    0x15, 0x00,              //     Logical Minimum (0)
    0x25, 0x01,              //     Logical Maximum (1)
    0x75, 0x01,              //     Report Size (1)
    0x95, 0x0F,              //     Report Count (15)
    0x81, 0x02,              //     Input (Data, Var, Abs)
    0x75, 0x01,              //     Report Size (1)   padding
    0x95, 0x01,              //     Report Count (1)
    0x81, 0x03,              //     Input (Const)
    0xC0,                    //   End Collection
    0x05, 0x01,              //   Usage Page (Generic Desktop)
    0x09, 0x00,              //   Usage (Undefined)
    0xA1, 0x00,              //   Collection (Physical)
    0x05, 0x09,              //     Usage Page (Button)
    0x19, 0x01,              //     Usage Minimum (1)
    0x29, 0x02,              //     Usage Maximum (2)
    0x15, 0x00,              //     Logical Minimum (0)
    0x25, 0x01,              //     Logical Maximum (1)
    0x75, 0x01,              //     Report Size (1)
    0x95, 0x02,              //     Report Count (2)
    0x81, 0x02,              //     Input (Data, Var, Abs)
    0x75, 0x01,              //     Report Size (1)   padding
    0x95, 0x06,              //     Report Count (6)
    0x81, 0x03,              //     Input (Const)
    0xC0,                    //   End Collection
    0xC0                     // End Collection
};
#endif

static const uint8_t desc_combo[] = {
    // Keyboard with only the keys lizard mode uses (no letter Q, so the Fire TV keeps its
    // on-screen keyboard: Android only treats a keyboard with Q as a full keyboard)
    0x05, 0x01,                      // Usage Page (Generic Desktop)
    0x09, 0x06,                      // Usage (Keyboard)
    0xA1, 0x01,                      // Collection (Application)
    0x85, REPORT_ID_KEYBOARD,        //   Report ID
    0x05, 0x07,                      //   Usage Page (Keyboard/Keypad)
    0x09, 0x28,                      //   Usage (Enter)
    0x09, 0x29,                      //   Usage (Escape)
    0x09, 0x2B,                      //   Usage (Tab)
    0x09, 0x4F,                      //   Usage (Right Arrow)
    0x09, 0x50,                      //   Usage (Left Arrow)
    0x09, 0x51,                      //   Usage (Down Arrow)
    0x09, 0x52,                      //   Usage (Up Arrow)
    0x09, 0xE0,                      //   Usage (Left Control)
    0x09, 0xE2,                      //   Usage (Left Alt)
    0x09, 0x12,                      //   Usage (O)
    0x15, 0x00,                      //   Logical Minimum (0)
    0x25, 0x01,                      //   Logical Maximum (1)
    0x75, 0x01,                      //   Report Size (1)
    0x95, 0x0A,                      //   Report Count (10)
    0x81, 0x02,                      //   Input (Data, Var, Abs)
    0x75, 0x01,                      //   Report Size (1)   padding
    0x95, 0x06,                      //   Report Count (6)
    0x81, 0x03,                      //   Input (Const)
    0xC0,                            // End Collection
    TUD_HID_REPORT_DESC_MOUSE(HID_REPORT_ID(REPORT_ID_MOUSE)),
    TUD_HID_REPORT_DESC_CONSUMER(HID_REPORT_ID(REPORT_ID_CONSUMER)),
};

_Static_assert(sizeof(gamepad_report_t) == 16, "gamepad report must be 16 bytes");

// ----- Device descriptor (no serial number) -----
// With the log port, the device says it uses interface association (class EF/02/01): Windows
// needs that to group the two serial-port interfaces.
static const tusb_desc_device_t desc_device = {
    .bLength = sizeof(tusb_desc_device_t),
    .bDescriptorType = TUSB_DESC_DEVICE,
    .bcdUSB = 0x0200,
    .bDeviceClass = USB_DEBUG_SERIAL ? TUSB_CLASS_MISC : 0x00,
    .bDeviceSubClass = USB_DEBUG_SERIAL ? MISC_SUBCLASS_COMMON : 0x00,
    .bDeviceProtocol = USB_DEBUG_SERIAL ? MISC_PROTOCOL_IAD : 0x00,
    .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor = USB_VENDOR_ID,
    .idProduct = USB_PRODUCT_ID,
    .bcdDevice = USB_DEVICE_VERSION + (USB_DEBUG_SERIAL ? 1 : 0),
    .iManufacturer = 0x01,
    .iProduct = 0x02,
    .iSerialNumber = 0x00,
    .bNumConfigurations = 0x01,
};

const uint8_t* tud_descriptor_device_cb(void) {
    return (const uint8_t*)&desc_device;
}

// ----- Configuration descriptor -----
#if USB_DEBUG_SERIAL
#define ITF_CDC ITF_COUNT  // log port: 2 interfaces (control + data)
#define ITF_TOTAL (ITF_COUNT + 2)
#define CDC_LEN TUD_CDC_DESC_LEN
#else
#define ITF_TOTAL ITF_COUNT
#define CDC_LEN 0
#endif
#define CONFIG_TOTAL_LEN (TUD_CONFIG_DESC_LEN + ITF_COUNT * TUD_HID_DESC_LEN + CDC_LEN)
#define CONFIG_ATTRIBUTES (USB_REMOTE_WAKEUP ? TUSB_DESC_CONFIG_ATT_REMOTE_WAKEUP : 0)

#define GAMEPAD_ITF(n) \
    TUD_HID_DESCRIPTOR((n), 0, HID_ITF_PROTOCOL_NONE, sizeof(desc_gamepad), 0x81 + (n), CFG_TUD_HID_EP_BUFSIZE, 1)

static const uint8_t desc_configuration[] = {
    TUD_CONFIG_DESCRIPTOR(1, ITF_TOTAL, 0, CONFIG_TOTAL_LEN, CONFIG_ATTRIBUTES, 500),
    GAMEPAD_ITF(0),
#if PLAYER_SLOTS >= 2
    GAMEPAD_ITF(1),
#endif
#if PLAYER_SLOTS >= 3
    GAMEPAD_ITF(2),
#endif
#if PLAYER_SLOTS >= 4
    GAMEPAD_ITF(3),
#endif
    TUD_HID_DESCRIPTOR(ITF_COMBO, 0, HID_ITF_PROTOCOL_NONE, sizeof(desc_combo), 0x81 + ITF_COMBO,
                       CFG_TUD_HID_EP_BUFSIZE, 1),
#if USB_DEBUG_SERIAL
    // endpoints after the HID ones (0x81..0x85): notification 0x86, data out 0x07 / in 0x87
    TUD_CDC_DESCRIPTOR(ITF_CDC, 3, 0x86, 8, 0x07, 0x87, CFG_TUD_CDC_EP_BUFSIZE),
#endif
};

_Static_assert(sizeof(desc_configuration) == CONFIG_TOTAL_LEN, "configuration length");

const uint8_t* tud_descriptor_configuration_cb(uint8_t index) {
    (void)index;
    return desc_configuration;
}

// ----- Host detection (pico-1.8, see host_detect.h) -----
static volatile bool first_config_seen;
static volatile uint16_t first_config_len;
static volatile host_kind_t host_kind = HOST_UNKNOWN;

// Every event from the USB device driver passes here first (linker --wrap, see CMakeLists).
// Runs in the USB interrupt: only notes the first configuration request after a bus reset.
void __real_dcd_event_handler(dcd_event_t const* event, bool in_isr);
void __not_in_flash_func(__wrap_dcd_event_handler)(dcd_event_t const* event, bool in_isr) {
    if (event->event_id == DCD_EVENT_BUS_RESET) {
        first_config_seen = false;
        host_kind = HOST_UNKNOWN;
    } else if (event->event_id == DCD_EVENT_SETUP_RECEIVED && !first_config_seen) {
        const tusb_control_request_t* r = &event->setup_received;
        if (r->bmRequestType == 0x80 && r->bRequest == TUSB_REQ_GET_DESCRIPTOR &&
            (r->wValue >> 8) == TUSB_DESC_CONFIGURATION) {
            first_config_seen = true;
            first_config_len = r->wLength;
            host_kind = host_from_first_config_request(r->wLength);
        }
    }
    __real_dcd_event_handler(event, in_isr);
}

static uint8_t desc_gamepad_rx_ry[sizeof(desc_gamepad)];
static bool have_rx_ry;

static bool triggers_on_rx_ry(void) {
    if (TRIGGER_AXES == TRIGGERS_RX_RY)
        return true;
    if (TRIGGER_AXES == TRIGGERS_BRAKE_GAS)
        return false;
    return host_kind == HOST_WINDOWS;
}

const uint8_t* tud_hid_descriptor_report_cb(uint8_t instance) {
    if (instance == ITF_COMBO)
        return desc_combo;
    return (have_rx_ry && triggers_on_rx_ry()) ? desc_gamepad_rx_ry : desc_gamepad;
}

// ----- Strings -----
static const char* const strings[] = {
    NULL,  // 0: language (handled below)
    USB_MANUFACTURER_NAME,
    USB_PRODUCT_NAME,
    "Controller Bridge log",  // 3: log port (USB_DEBUG_SERIAL)
};

static uint16_t desc_str[32 + 1];

const uint16_t* tud_descriptor_string_cb(uint8_t index, uint16_t langid) {
    (void)langid;
    size_t chr_count;
    if (index == 0) {
        desc_str[1] = 0x0409;  // English
        chr_count = 1;
    } else {
        if (index >= sizeof(strings) / sizeof(strings[0]))
            return NULL;
        const char* str = strings[index];
        chr_count = strlen(str);
        if (chr_count > 32)
            chr_count = 32;
        for (size_t i = 0; i < chr_count; i++)
            desc_str[1 + i] = (uint8_t)str[i];
    }
    desc_str[0] = (uint16_t)((TUSB_DESC_STRING << 8) | (2 * chr_count + 2));
    return desc_str;
}

// ----- HID callbacks (no feature or output reports) -----
uint16_t tud_hid_get_report_cb(uint8_t instance, uint8_t report_id, hid_report_type_t report_type, uint8_t* buffer,
                               uint16_t reqlen) {
    (void)instance;
    (void)report_id;
    (void)report_type;
    (void)buffer;
    (void)reqlen;
    return 0;
}

void tud_hid_set_report_cb(uint8_t instance, uint8_t report_id, hid_report_type_t report_type, const uint8_t* buffer,
                           uint16_t bufsize) {
    (void)instance;
    (void)report_id;
    (void)report_type;
    (void)buffer;
    (void)bufsize;
}

// ----- State -----
static volatile bool suspended;
static volatile uint32_t mount_count;

void tud_mount_cb(void) {
    suspended = false;
    mount_count++;
    printf("USB: connected to %s (first configuration request %u bytes); triggers on %s\n",
           host_kind == HOST_WINDOWS ? "Windows" : "the TV (or another non-Windows host)",
           (unsigned)first_config_len, (have_rx_ry && triggers_on_rx_ry()) ? "Rx / Ry" : "Brake / Accelerator");
}

void tud_umount_cb(void) {
    suspended = false;
    printf("USB: disconnected\n");
}

void tud_suspend_cb(bool remote_wakeup_en) {
    (void)remote_wakeup_en;
    suspended = true;
}

void tud_resume_cb(void) {
    suspended = false;
    mount_count++;  // send everything again after a resume
}

void usbdev_init(void) {
    memcpy(desc_gamepad_rx_ry, desc_gamepad, sizeof(desc_gamepad));
    have_rx_ry = host_patch_triggers_rx_ry(desc_gamepad_rx_ry, sizeof(desc_gamepad_rx_ry));
    if (!have_rx_ry)
        printf("USB: trigger block not found; triggers stay Brake / Accelerator\n");
    tusb_rhport_init_t dev_init = {.role = TUSB_ROLE_DEVICE, .speed = TUSB_SPEED_AUTO};
    tusb_init(BOARD_TUD_RHPORT, &dev_init);
}

void usbdev_task(void) {
    tud_task();
#if USB_DEBUG_SERIAL
    usb_log_task();
#endif
}

bool usbdev_mounted(void) {
    return tud_mounted();
}

bool usbdev_suspended(void) {
    return suspended || tud_suspended();
}

uint32_t usbdev_mount_count(void) {
    return mount_count;
}

void usbdev_remote_wakeup(void) {
    if (tud_suspended())
        tud_remote_wakeup();  // ignored by TinyUSB if the host did not allow it
}

static bool ready(uint8_t itf) {
    return tud_mounted() && !tud_suspended() && tud_hid_n_ready(itf);
}

bool usbdev_gamepad_send(uint8_t slot, const gamepad_report_t* r) {
    if (slot >= PLAYER_SLOTS || !ready(slot))
        return false;
    return tud_hid_n_report(slot, 0, r, sizeof(*r));
}

bool usbdev_keys_send(uint16_t key_bits) {
    if (!ready(ITF_COMBO))
        return false;
    uint8_t rep[2] = {(uint8_t)(key_bits & 0xff), (uint8_t)(key_bits >> 8)};
    return tud_hid_n_report(ITF_COMBO, REPORT_ID_KEYBOARD, rep, sizeof(rep));
}

bool usbdev_mouse_send(uint8_t buttons, int8_t x, int8_t y, int8_t wheel, int8_t pan) {
    if (!ready(ITF_COMBO))
        return false;
    return tud_hid_n_mouse_report(ITF_COMBO, REPORT_ID_MOUSE, buttons, x, y, wheel, pan);
}

bool usbdev_consumer_send(uint16_t usage) {
    if (!ready(ITF_COMBO))
        return false;
    return tud_hid_n_report(ITF_COMBO, REPORT_ID_CONSUMER, &usage, sizeof(usage));
}
