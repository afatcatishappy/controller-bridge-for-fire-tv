// Minimal TinyUSB stand-ins for testing xinput_host.c on a PC
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#define CFG_TUSB_MEM_ALIGN __attribute__((aligned(4)))
#define BOARD_TUH_RHPORT 1
#define TUH_CFGID_RPI_PIO_USB_CONFIGURATION 100
enum { TUSB_DESC_DEVICE = 1, TUSB_DESC_CONFIGURATION = 2, TUSB_DESC_INTERFACE = 4, TUSB_DESC_ENDPOINT = 5 };
enum { TUSB_XFER_CONTROL = 0, TUSB_XFER_ISOCHRONOUS, TUSB_XFER_BULK, TUSB_XFER_INTERRUPT };
enum { TUSB_DIR_OUT = 0, TUSB_DIR_IN = 1 };
typedef enum { XFER_RESULT_SUCCESS = 0, XFER_RESULT_FAILED, XFER_RESULT_STALLED, XFER_RESULT_TIMEOUT, XFER_RESULT_INVALID } xfer_result_t;
typedef enum { TUSB_ROLE_INVALID = 0, TUSB_ROLE_DEVICE, TUSB_ROLE_HOST } tusb_role_t;
typedef enum { TUSB_SPEED_FULL = 0, TUSB_SPEED_AUTO = 0xff } tusb_speed_t;
typedef struct { tusb_role_t role; tusb_speed_t speed; } tusb_rhport_init_t;
typedef struct __attribute__((packed)) { uint8_t bLength, bDescriptorType, bInterfaceNumber, bAlternateSetting, bNumEndpoints, bInterfaceClass, bInterfaceSubClass, bInterfaceProtocol, iInterface; } tusb_desc_interface_t;
typedef struct __attribute__((packed)) { uint8_t bLength, bDescriptorType, bEndpointAddress; struct __attribute__((packed)) { uint8_t xfer : 2; uint8_t sync : 2; uint8_t usage : 2; uint8_t : 2; } bmAttributes; uint16_t wMaxPacketSize; uint8_t bInterval; } tusb_desc_endpoint_t;
static inline const uint8_t* tu_desc_next(const void* d) { const uint8_t* p = (const uint8_t*)d; return p + p[0]; }
static inline uint8_t tu_desc_type(const void* d) { return ((const uint8_t*)d)[1]; }
static inline int tu_edpt_dir(uint8_t a) { return (a & 0x80) ? TUSB_DIR_IN : TUSB_DIR_OUT; }
static inline uint16_t tu_edpt_packet_size(const tusb_desc_endpoint_t* e) { return e->wMaxPacketSize & 0x7ff; }
typedef struct tuh_xfer_s tuh_xfer_t;
typedef void (*tuh_xfer_cb_t)(tuh_xfer_t* xfer);
struct tuh_xfer_s { uint8_t daddr; uint8_t ep_addr; xfer_result_t result; uint32_t actual_len; uint8_t* buffer; tuh_xfer_cb_t complete_cb; uintptr_t user_data; };
typedef struct { const char* name; bool (*init)(void); bool (*deinit)(void);
  bool (*open)(uint8_t rhport, uint8_t dev_addr, const tusb_desc_interface_t* itf, uint16_t max_len);
  bool (*set_config)(uint8_t dev_addr, uint8_t itf_num);
  bool (*xfer_cb)(uint8_t dev_addr, uint8_t ep_addr, xfer_result_t result, uint32_t xferred_bytes);
  void (*close)(uint8_t dev_addr); } usbh_class_driver_t;
bool tuh_edpt_open(uint8_t daddr, const tusb_desc_endpoint_t* ep);
bool usbh_edpt_claim(uint8_t daddr, uint8_t ep);
bool usbh_edpt_release(uint8_t daddr, uint8_t ep);
bool usbh_edpt_xfer(uint8_t daddr, uint8_t ep, uint8_t* buf, uint16_t len);
bool tuh_vid_pid_get(uint8_t daddr, uint16_t* vid, uint16_t* pid);
bool tuh_descriptor_get_device(uint8_t daddr, void* buf, uint16_t len, tuh_xfer_cb_t cb, uintptr_t arg);
void usbh_driver_set_config_complete(uint8_t daddr, uint8_t itf);
bool tuh_configure(uint8_t rhport, uint32_t id, const void* p);
bool tusb_init(uint8_t rhport, const tusb_rhport_init_t* r);
void tuh_task(void);
