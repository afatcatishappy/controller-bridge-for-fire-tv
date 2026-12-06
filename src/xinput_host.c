// xinput_host.c - USB host driver for wired Xbox controllers (see xinput_host.h).
//
// Supported:
//   Xbox 360 wired pads (and third-party "XInput" pads): interface class 0xFF/0x5D/0x01
//   Xbox 360 wireless receiver (up to 4 pads):            interface class 0xFF/0x5D/0x81
//   Xbox One / Series / Elite wired ("GIP"):              interface class 0xFF/0x47/0xD0
// A USB hub between the board and the controllers is fine.
//
// The packet formats are publicly documented by many open drivers; the byte layouts here
// follow the Linux xpad driver's documented behaviour, written from scratch for this firmware
// (no code copied).
//
// Xbox 360 ring light codes (xinput_led_code):
//   0 off, 1 all blink then previous, 2..5 player 1..4 flash then on, 6..9 player 1..4 on,
//   10 rotate, 11 blink, 12 slow blink, 13 rotate (2 lights), 14 slow blink all,
//   15 blink once then previous
#include "xinput_host.h"

#include <stdio.h>
#include <string.h>

#include "bridge_shared.h"
#include "hardware/dma.h"
#include "hardware/pio.h"
#include "host/usbh.h"
#include "host/usbh_pvt.h"
#include "pico/time.h"
#include "pio_usb.h"
#include "settings.h"
#include "tusb.h"

typedef enum { XI_360_WIRED, XI_360_WIRELESS, XI_ONE } xi_type_t;

// Elite controllers report their paddles in different places
typedef enum { ELITE_NONE, ELITE_1, ELITE_2_OLD, ELITE_2_5_EARLY, ELITE_2_5_11 } elite_kind_t;

#define XI_PADS SRC_USB_COUNT
#define OUT_QUEUE_LEN 10
#define PKT_MAX 16

typedef struct {
    uint8_t data[PKT_MAX];
    uint8_t len;
} out_pkt_t;

typedef struct {
    bool used;
    uint8_t dev_addr;
    uint8_t itf_num;
    uint8_t ep_in, ep_out;
    uint16_t ep_in_size;
    xi_type_t type;
    uint16_t vid, pid;
    elite_kind_t elite;
    bool configured;  // set_config done, IN transfers running
    bool present;     // a pad is there (wireless: pad switched on and linked)
    uint32_t conn_id;
    uint32_t seq;
    pad_input_t in;
    bool guide;          // GIP: the Guide button comes in its own packet
    uint32_t paddles;    // GIP Elite 2 (firmware 5.11+): paddles come in their own packet
    uint8_t gip_seq;
    uint8_t led_code;    // 360: last ring light code requested (0 = none yet)
    bool rumble_on;
    uint32_t rumble_off_ms;
    bool out_busy;
    out_pkt_t out_q[OUT_QUEUE_LEN];
    uint8_t out_head, out_tail;
    CFG_TUSB_MEM_ALIGN uint8_t in_buf[64];
    CFG_TUSB_MEM_ALIGN uint8_t out_buf[PKT_MAX];
    CFG_TUSB_MEM_ALIGN uint8_t dev_desc[18];
} xi_pad_t;

static xi_pad_t pads[XI_PADS];
static uint32_t next_conn_id = 1;

// ----- Helpers -----
static int16_t rd16(const uint8_t* p) {
    return (int16_t)(p[0] | (p[1] << 8));
}

static int16_t clamp16(int32_t v) {
    if (v > 32767)
        return 32767;
    if (v < -32767)
        return -32767;
    return (int16_t)v;
}

static int16_t inv16(int16_t v) {  // up-positive -> down-positive
    return clamp16(-(int32_t)v);
}

static uint16_t trig8(uint8_t v) {  // 0..255 -> 0..1023
    return (uint16_t)((v << 2) | (v >> 6));
}

static xi_pad_t* find_pad_ep(uint8_t dev_addr, uint8_t ep_addr) {
    for (int i = 0; i < XI_PADS; i++) {
        xi_pad_t* p = &pads[i];
        if (p->used && p->dev_addr == dev_addr && (p->ep_in == ep_addr || p->ep_out == ep_addr))
            return p;
    }
    return NULL;
}

static xi_pad_t* find_pad_itf(uint8_t dev_addr, uint8_t itf_num) {
    for (int i = 0; i < XI_PADS; i++) {
        xi_pad_t* p = &pads[i];
        if (p->used && p->dev_addr == dev_addr && p->itf_num == itf_num)
            return p;
    }
    return NULL;
}

static int pad_index(const xi_pad_t* p) {
    return (int)(p - pads);
}

static xi_pad_t* pad_for_src(int src) {
    int i = src - SRC_USB_FIRST;
    if (i < 0 || i >= XI_PADS || !pads[i].used || !pads[i].present)
        return NULL;
    return &pads[i];
}

static void publish(xi_pad_t* p) {
    src_state_t st;
    memset(&st, 0, sizeof(st));
    st.connected = p->used && p->present;
    switch (p->type) {
        case XI_360_WIRED: st.kind = SRC_KIND_X360_WIRED; break;
        case XI_360_WIRELESS: st.kind = SRC_KIND_X360_WIRELESS; break;
        default: st.kind = SRC_KIND_XONE; break;
    }
    st.conn_id = p->conn_id;
    st.seq = p->seq;
    st.in = p->in;
    src_publish(SRC_USB_FIRST + pad_index(p), &st);
}

static void set_present(xi_pad_t* p, bool present) {
    if (p->present == present)
        return;
    p->present = present;
    memset(&p->in, 0, sizeof(p->in));
    p->guide = false;
    p->paddles = 0;
    p->seq = 0;
    p->led_code = 0;
    p->rumble_on = false;
    if (present)
        p->conn_id = next_conn_id++;
    publish(p);
}

// ----- Output (one OUT transfer at a time per pad, queued) -----
static void out_kick(xi_pad_t* p) {
    if (p->out_busy || p->out_head == p->out_tail || !p->configured || p->ep_out == 0)
        return;
    out_pkt_t* pkt = &p->out_q[p->out_tail % OUT_QUEUE_LEN];
    memcpy(p->out_buf, pkt->data, pkt->len);
    if (!usbh_edpt_claim(p->dev_addr, p->ep_out))
        return;
    if (usbh_edpt_xfer(p->dev_addr, p->ep_out, p->out_buf, pkt->len)) {
        p->out_busy = true;
        p->out_tail++;
    } else {
        usbh_edpt_release(p->dev_addr, p->ep_out);
    }
}

// GIP packets get the next sequence number in byte 2, unless keep_seq is set.
static bool out_send_ex(xi_pad_t* p, const uint8_t* data, uint8_t len, bool keep_seq) {
    if (len > PKT_MAX)
        return false;
    if ((uint8_t)(p->out_head - p->out_tail) >= OUT_QUEUE_LEN)
        return false;  // full: drop
    out_pkt_t* pkt = &p->out_q[p->out_head % OUT_QUEUE_LEN];
    memcpy(pkt->data, data, len);
    pkt->len = len;
    if (p->type == XI_ONE && len >= 3 && !keep_seq)
        pkt->data[2] = p->gip_seq++;  // GIP sequence number
    p->out_head++;
    out_kick(p);
    return true;
}

static bool out_send(xi_pad_t* p, const uint8_t* data, uint8_t len) {
    return out_send_ex(p, data, len, false);
}

// ----- Xbox One (GIP) start-up packets -----
// byte 2 (sequence number) is filled in by out_send()
static const uint8_t gip_power_on[] = {0x05, 0x20, 0x00, 0x01, 0x00};
static const uint8_t gip_s_init[] = {0x05, 0x20, 0x00, 0x0f, 0x06};
static const uint8_t gip_extra_input[] = {0x4d, 0x10, 0x00, 0x02, 0x07, 0x00};
static const uint8_t gip_hori_ack[] = {0x01, 0x20, 0x00, 0x09, 0x00, 0x04, 0x20, 0x3a, 0x00, 0x00, 0x00, 0x80, 0x00};
static const uint8_t gip_led_on[] = {0x0a, 0x20, 0x00, 0x03, 0x00, 0x01, 0x14};
static const uint8_t gip_auth_done[] = {0x06, 0x20, 0x00, 0x02, 0x01, 0x00};
static const uint8_t gip_rumble_begin[] = {0x09, 0x00, 0x00, 0x09, 0x00, 0x0f, 0x00, 0x00, 0x1d, 0x1d, 0xff, 0x00, 0x00};
static const uint8_t gip_rumble_end[] = {0x09, 0x00, 0x00, 0x09, 0x00, 0x0f, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};

static bool is_vp(const xi_pad_t* p, uint16_t vid, uint16_t pid) {
    return p->vid == vid && p->pid == pid;
}

static void gip_start(xi_pad_t* p) {
    p->out_head = p->out_tail = 0;  // drop anything older
    if (is_vp(p, 0x0e6f, 0x0165) || is_vp(p, 0x0f0d, 0x0067))
        out_send(p, gip_hori_ack, sizeof(gip_hori_ack));
    out_send(p, gip_power_on, sizeof(gip_power_on));
    if (is_vp(p, 0x045e, 0x02ea) || is_vp(p, 0x045e, 0x0b00))
        out_send(p, gip_s_init, sizeof(gip_s_init));
    if (is_vp(p, 0x045e, 0x0b00))
        out_send(p, gip_extra_input, sizeof(gip_extra_input));
    out_send(p, gip_led_on, sizeof(gip_led_on));
    out_send(p, gip_auth_done, sizeof(gip_auth_done));
    if (p->vid == 0x24c6 && (p->pid == 0x541a || p->pid == 0x542a || p->pid == 0x543a)) {
        out_send(p, gip_rumble_begin, sizeof(gip_rumble_begin));
        out_send(p, gip_rumble_end, sizeof(gip_rumble_end));
    }
}

// ----- Input parsing -----
// Xbox 360 pad data (wired report, or wireless report from byte 4): d[2], d[3] buttons,
// d[4], d[5] triggers, d[6..13] sticks.
static void parse_360(xi_pad_t* p, const uint8_t* d) {
    pad_input_t* in = &p->in;
    uint8_t b2 = d[2], b3 = d[3];
    in->dpad = 0;
    if (b2 & 0x01) in->dpad |= PAD_DPAD_UP;
    if (b2 & 0x02) in->dpad |= PAD_DPAD_DOWN;
    if (b2 & 0x04) in->dpad |= PAD_DPAD_LEFT;
    if (b2 & 0x08) in->dpad |= PAD_DPAD_RIGHT;
    uint32_t b = 0;
    if (b2 & 0x10) b |= PAD_START;
    if (b2 & 0x20) b |= PAD_BACK;
    if (b2 & 0x40) b |= PAD_L3;
    if (b2 & 0x80) b |= PAD_R3;
    if (b3 & 0x01) b |= PAD_LB;
    if (b3 & 0x02) b |= PAD_RB;
    if (b3 & 0x04) b |= PAD_GUIDE;
    if (b3 & 0x10) b |= PAD_A;
    if (b3 & 0x20) b |= PAD_B;
    if (b3 & 0x40) b |= PAD_X;
    if (b3 & 0x80) b |= PAD_Y;
    in->buttons = b;
    in->lt = trig8(d[4]);
    in->rt = trig8(d[5]);
    in->lx = clamp16(rd16(d + 6));
    in->ly = inv16(rd16(d + 8));
    in->rx = clamp16(rd16(d + 10));
    in->ry = inv16(rd16(d + 12));
    in->has_trigger_clicks = false;
    p->seq++;
}

static void parse_360_wired(xi_pad_t* p, const uint8_t* d, uint32_t len) {
    if (len >= 14 && d[0] == 0x00 && d[1] >= 0x0e) {
        parse_360(p, d);
        publish(p);
    }
}

static uint8_t battery_from_level(uint8_t level) {  // 0..3 -> Bluepad32-style 1..255
    static const uint8_t map[4] = {20, 90, 170, 255};
    return map[level & 3];
}

static void parse_360_wireless(xi_pad_t* p, const uint8_t* d, uint32_t len) {
    if (len < 2)
        return;
    // Pad switched on / off
    if (d[0] & 0x08) {
        set_present(p, (d[1] & 0x80) != 0);
        return;
    }
    // Pad announcement (also carries the battery level)
    if (len >= 18 && d[0] == 0x00 && d[1] == 0x0f && d[2] == 0x00 && d[3] == 0xf0) {
        set_present(p, true);
        p->in.battery = battery_from_level(d[17]);
        publish(p);
        return;
    }
    // Battery status
    if (len >= 5 && d[0] == 0x00 && d[1] == 0x00 && d[2] == 0x00 && d[3] == 0x13) {
        if (p->present) {
            p->in.battery = battery_from_level(d[4]);
            publish(p);
        }
        return;
    }
    // Pad data
    if (len >= 18 && d[1] == 0x01) {
        if (!p->present)
            set_present(p, true);
        parse_360(p, d + 4);
        publish(p);
    }
}

static void parse_gip(xi_pad_t* p, uint8_t* d, uint32_t len) {
    if (len < 4)
        return;
    switch (d[0]) {
        case 0x02:  // announce: the pad wants the start-up packets (again)
            gip_start(p);
            return;
        case 0x07:  // Guide button
            if (len >= 5) {
                if (d[1] == 0x30) {  // the pad wants an acknowledgement
                    // the acknowledgement echoes the packet's own sequence number
                    uint8_t ack[13] = {0x01, 0x20, d[2], 0x09, 0x00, 0x07, 0x20, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00};
                    out_send_ex(p, ack, sizeof(ack), true);
                }
                p->guide = (d[4] & 0x03) != 0;
                if (p->guide)
                    p->in.buttons |= PAD_GUIDE;
                else
                    p->in.buttons &= ~PAD_GUIDE;
                p->seq++;
                publish(p);
            }
            return;
        case 0x0c:  // Elite 2, firmware 5.11 or later: paddles
            if (p->elite == ELITE_2_5_11 && len >= 20) {
                p->paddles = d[19] != 0 ? 0 : d[18];  // muted while a custom profile is active
                p->seq++;
                // applied with the next input packet below; also apply now
                p->in.buttons &= ~(PAD_P1 | PAD_P2 | PAD_P3 | PAD_P4);
                if (p->paddles & 0x01) p->in.buttons |= PAD_P1;
                if (p->paddles & 0x02) p->in.buttons |= PAD_P2;
                if (p->paddles & 0x04) p->in.buttons |= PAD_P3;
                if (p->paddles & 0x08) p->in.buttons |= PAD_P4;
                publish(p);
            }
            return;
        case 0x20:  // input
            break;
        default:
            return;
    }
    if (len < 18)
        return;
    pad_input_t* in = &p->in;
    uint8_t b4 = d[4], b5 = d[5];
    uint32_t b = 0;
    if (b4 & 0x04) b |= PAD_START;
    if (b4 & 0x08) b |= PAD_BACK;
    if (b4 & 0x10) b |= PAD_A;
    if (b4 & 0x20) b |= PAD_B;
    if (b4 & 0x40) b |= PAD_X;
    if (b4 & 0x80) b |= PAD_Y;
    if (b5 & 0x10) b |= PAD_LB;
    if (b5 & 0x20) b |= PAD_RB;
    if (b5 & 0x40) b |= PAD_L3;
    if (b5 & 0x80) b |= PAD_R3;
    if (p->guide) b |= PAD_GUIDE;
    in->dpad = 0;
    if (b5 & 0x01) in->dpad |= PAD_DPAD_UP;
    if (b5 & 0x02) in->dpad |= PAD_DPAD_DOWN;
    if (b5 & 0x04) in->dpad |= PAD_DPAD_LEFT;
    if (b5 & 0x08) in->dpad |= PAD_DPAD_RIGHT;
    uint16_t lt = (uint16_t)(d[6] | (d[7] << 8));
    uint16_t rt = (uint16_t)(d[8] | (d[9] << 8));
    in->lt = lt > 1023 ? 1023 : lt;
    in->rt = rt > 1023 ? 1023 : rt;
    in->lx = clamp16(rd16(d + 10));
    in->ly = inv16(rd16(d + 12));
    in->rx = clamp16(rd16(d + 14));
    in->ry = inv16(rd16(d + 16));
    in->has_trigger_clicks = false;

    // Elite paddles (P1 upper right, P2 lower right, P3 upper left, P4 lower left)
    uint8_t pb = 0;  // bit0 P1, bit1 P2, bit2 P3, bit3 P4
    switch (p->elite) {
        case ELITE_1:
            if (len >= 33 && memcmp(&d[4], &d[18], 2) == 0) {  // muted when remapped on the pad
                uint8_t v = d[32];
                if (v & 0x02) pb |= 0x01;
                if (v & 0x08) pb |= 0x02;
                if (v & 0x01) pb |= 0x04;
                if (v & 0x04) pb |= 0x08;
            }
            break;
        case ELITE_2_OLD:
            if (len >= 20 && d[19] == 0)
                pb = d[18] & 0x0f;
            break;
        case ELITE_2_5_EARLY:
            if (len >= 24 && d[23] == 0)
                pb = d[22] & 0x0f;
            break;
        case ELITE_2_5_11:
            pb = (uint8_t)(p->paddles & 0x0f);
            break;
        default:
            break;
    }
    if (pb & 0x01) b |= PAD_P1;
    if (pb & 0x02) b |= PAD_P2;
    if (pb & 0x04) b |= PAD_P3;
    if (pb & 0x08) b |= PAD_P4;
    in->buttons = b;
    p->seq++;
    publish(p);
}

// ----- TinyUSB class driver -----
static bool xi_init(void) {
    memset(pads, 0, sizeof(pads));
    return true;
}

static bool xi_deinit(void) {
    return true;
}

static bool xi_open(uint8_t rhport, uint8_t dev_addr, const tusb_desc_interface_t* itf, uint16_t max_len) {
    (void)rhport;
    if (itf->bInterfaceClass != 0xFF || itf->bAlternateSetting != 0)
        return false;
    xi_type_t type;
    if (itf->bInterfaceSubClass == 0x5D && itf->bInterfaceProtocol == 0x01)
        type = XI_360_WIRED;
    else if (itf->bInterfaceSubClass == 0x5D && itf->bInterfaceProtocol == 0x81)
        type = XI_360_WIRELESS;
    else if (itf->bInterfaceSubClass == 0x47 && itf->bInterfaceProtocol == 0xD0 && itf->bInterfaceNumber == 0)
        type = XI_ONE;
    else
        return false;  // headset, audio, security interfaces...

    xi_pad_t* p = NULL;
    for (int i = 0; i < XI_PADS; i++) {
        if (!pads[i].used) {
            p = &pads[i];
            break;
        }
    }
    if (p == NULL)
        return false;  // no room

    memset(p, 0, sizeof(*p));
    p->dev_addr = dev_addr;
    p->itf_num = itf->bInterfaceNumber;
    p->type = type;

    const uint8_t* d = (const uint8_t*)itf;
    const uint8_t* end = d + max_len;
    d = tu_desc_next(d);
    while (d < end) {
        if (tu_desc_type(d) == TUSB_DESC_INTERFACE)
            break;
        if (tu_desc_type(d) == TUSB_DESC_ENDPOINT) {
            const tusb_desc_endpoint_t* ep = (const tusb_desc_endpoint_t*)d;
            if (ep->bmAttributes.xfer == TUSB_XFER_INTERRUPT) {
                bool in = tu_edpt_dir(ep->bEndpointAddress) == TUSB_DIR_IN;
                if (in && p->ep_in == 0) {
                    if (!tuh_edpt_open(dev_addr, ep))
                        return false;
                    p->ep_in = ep->bEndpointAddress;
                    p->ep_in_size = tu_edpt_packet_size(ep);
                } else if (!in && p->ep_out == 0) {
                    if (!tuh_edpt_open(dev_addr, ep))
                        return false;
                    p->ep_out = ep->bEndpointAddress;
                }
            }
        }
        d = tu_desc_next(d);
    }
    if (p->ep_in == 0)
        return false;
    p->used = true;
    return true;
}

static void start_in(xi_pad_t* p) {
    uint16_t len = p->ep_in_size > sizeof(p->in_buf) ? sizeof(p->in_buf) : p->ep_in_size;
    if (len == 0)
        len = 32;
    if (usbh_edpt_claim(p->dev_addr, p->ep_in)) {
        if (!usbh_edpt_xfer(p->dev_addr, p->ep_in, p->in_buf, len))
            usbh_edpt_release(p->dev_addr, p->ep_in);
    }
}

static void finish_config(xi_pad_t* p) {
    p->configured = true;
    start_in(p);
    switch (p->type) {
        case XI_360_WIRED:
            set_present(p, true);
            break;
        case XI_360_WIRELESS: {
            // ask the receiver whether a pad is linked to this slot
            static const uint8_t inquiry[12] = {0x08, 0x00, 0x0f, 0xc0};
            out_send(p, inquiry, sizeof(inquiry));
            break;
        }
        case XI_ONE:
            gip_start(p);
            set_present(p, true);
            break;
    }
}

static void dev_desc_done(tuh_xfer_t* xfer) {
    xi_pad_t* p = &pads[xfer->user_data];
    if (p->used && xfer->result == XFER_RESULT_SUCCESS) {
        uint16_t bcd = (uint16_t)(p->dev_desc[12] | (p->dev_desc[13] << 8));
        if (bcd < 0x0500)
            p->elite = ELITE_2_OLD;
        else if (bcd < 0x050b)
            p->elite = ELITE_2_5_EARLY;
        else
            p->elite = ELITE_2_5_11;
    } else if (p->used) {
        p->elite = ELITE_2_5_11;
    }
    if (p->used)
        finish_config(p);
    usbh_driver_set_config_complete(xfer->daddr, p->itf_num);
}

static bool xi_set_config(uint8_t dev_addr, uint8_t itf_num) {
    xi_pad_t* p = find_pad_itf(dev_addr, itf_num);
    if (p == NULL) {
        usbh_driver_set_config_complete(dev_addr, itf_num);
        return true;
    }
    tuh_vid_pid_get(dev_addr, &p->vid, &p->pid);
    if (p->type == XI_ONE && is_vp(p, 0x045e, 0x02e3))
        p->elite = ELITE_1;
    if (p->type == XI_ONE && is_vp(p, 0x045e, 0x0b00)) {
        // Elite 2: where the paddles are depends on its firmware version (bcdDevice)
        if (tuh_descriptor_get_device(dev_addr, p->dev_desc, sizeof(p->dev_desc), dev_desc_done,
                                      (uintptr_t)pad_index(p)))
            return true;  // dev_desc_done() finishes
        p->elite = ELITE_2_5_11;
    }
    finish_config(p);
    usbh_driver_set_config_complete(dev_addr, itf_num);
    return true;
}

static bool xi_xfer_cb(uint8_t dev_addr, uint8_t ep_addr, xfer_result_t result, uint32_t xferred_bytes) {
    xi_pad_t* p = find_pad_ep(dev_addr, ep_addr);
    if (p == NULL)
        return true;
    if (ep_addr == p->ep_out) {
        p->out_busy = false;
        out_kick(p);
        return true;
    }
    if (result == XFER_RESULT_SUCCESS && xferred_bytes > 0) {
        switch (p->type) {
            case XI_360_WIRED: parse_360_wired(p, p->in_buf, xferred_bytes); break;
            case XI_360_WIRELESS: parse_360_wireless(p, p->in_buf, xferred_bytes); break;
            case XI_ONE: parse_gip(p, p->in_buf, xferred_bytes); break;
        }
    }
    start_in(p);
    return true;
}

static void xi_close(uint8_t dev_addr) {
    for (int i = 0; i < XI_PADS; i++) {
        xi_pad_t* p = &pads[i];
        if (p->used && p->dev_addr == dev_addr) {
            set_present(p, false);
            p->used = false;
            p->configured = false;
            publish(p);
        }
    }
}

static const usbh_class_driver_t xi_driver = {
    .name = "XINPUT",
    .init = xi_init,
    .deinit = xi_deinit,
    .open = xi_open,
    .set_config = xi_set_config,
    .xfer_cb = xi_xfer_cb,
    .close = xi_close,
};

const usbh_class_driver_t* usbh_app_driver_get_cb(uint8_t* driver_count) {
    *driver_count = 1;
    return &xi_driver;
}

// ----- Public functions -----
// Pico-PIO-USB needs a whole PIO block: 3 state machines and all 32 instruction slots.
// The radio driver (cyw43) claims a state machine and loads its program in the HIGHEST free
// block (the SDK searches from the top), which is PIO 2 on the Pico 2 W. pico-1.0 forced PIO 2
// and crashed on core 1 at start-up (SDK panic: state machine already claimed).
// So pick the first block that nothing has touched.
static int free_pio_block(void) {
    static const uint16_t probe16[16] = {0};  // only used to test for free instruction space
    pio_program_t half = {.instructions = probe16, .length = 16, .origin = -1};
    for (uint i = 0; i < NUM_PIOS; i++) {
        PIO pio = pio_get_instance(i);
        bool used = false;
        for (uint sm = 0; sm < NUM_PIO_STATE_MACHINES; sm++)
            used |= pio_sm_is_claimed(pio, sm);
        if (!used && pio_can_add_program_at_offset(pio, &half, 0) &&
            pio_can_add_program_at_offset(pio, &half, 16))
            return (int)i;
    }
    return -1;
}

static bool host_running;

void xinput_host_init(void) {
    if (!USB_HOST_ENABLED)
        return;
    int block = free_pio_block();
    // A DMA channel the radio driver has not taken
    int ch = dma_claim_unused_channel(false);
    if (block < 0 || ch < 0) {
        printf("Bridge: USB host port not started (no free %s); Bluetooth controllers still work\n",
               block < 0 ? "PIO block" : "DMA channel");
        return;
    }
    dma_channel_unclaim((uint)ch);  // Pico-PIO-USB claims it itself
    pio_usb_configuration_t cfg = PIO_USB_DEFAULT_CONFIG;
    cfg.pin_dp = USB_HOST_DP_PIN;
    cfg.pio_tx_num = (uint8_t)block;
    cfg.pio_rx_num = (uint8_t)block;
    cfg.tx_ch = (uint8_t)ch;
    // Our own timer alarm for the 1 ms frame timer, on this core
    cfg.alarm_pool = (void*)alarm_pool_create_with_unused_hardware_alarm(1);
    tuh_configure(BOARD_TUH_RHPORT, TUH_CFGID_RPI_PIO_USB_CONFIGURATION, &cfg);
    tusb_rhport_init_t host_init = {.role = TUSB_ROLE_HOST, .speed = TUSB_SPEED_AUTO};
    host_running = tusb_init(BOARD_TUH_RHPORT, &host_init);
    printf("Bridge: USB host port on PIO %d, GP%d/GP%d%s\n", block, USB_HOST_DP_PIN, USB_HOST_DP_PIN + 1,
           host_running ? "" : " FAILED to start");
}

void xinput_host_task(uint32_t now_ms) {
    if (!USB_HOST_ENABLED || !host_running)
        return;
    tuh_task();
    for (int i = 0; i < XI_PADS; i++) {
        xi_pad_t* p = &pads[i];
        if (p->used && p->present && p->rumble_on && (int32_t)(now_ms - p->rumble_off_ms) >= 0) {
            p->rumble_on = false;
            xinput_rumble(SRC_USB_FIRST + i, 0, 0);
        }
    }
}

bool xinput_rumble(int src, uint8_t strength, uint16_t ms) {
    xi_pad_t* p = pad_for_src(src);
    if (p == NULL || p->ep_out == 0)
        return false;
    uint8_t s = strength;
    bool ok = false;
    switch (p->type) {
        case XI_360_WIRED: {
            uint8_t pkt[8] = {0x00, 0x08, 0x00, s, s, 0x00, 0x00, 0x00};
            ok = out_send(p, pkt, sizeof(pkt));
            break;
        }
        case XI_360_WIRELESS: {
            uint8_t pkt[12] = {0x00, 0x01, 0x0f, 0xc0, 0x00, s, s, 0x00, 0x00, 0x00, 0x00, 0x00};
            ok = out_send(p, pkt, sizeof(pkt));
            break;
        }
        case XI_ONE: {
            uint8_t pct = (uint8_t)((uint32_t)s * 100 / 255);
            uint8_t pkt[13] = {0x09, 0x00, 0x00, 0x09, 0x00, 0x0f, 0x00, 0x00, pct, pct, 0xff, 0x00, 0xff};
            if (s == 0)
                pkt[10] = pkt[12] = 0x00;
            ok = out_send(p, pkt, sizeof(pkt));
            break;
        }
    }
    if (ok && s > 0) {
        p->rumble_on = true;
        p->rumble_off_ms = to_ms_since_boot(get_absolute_time()) + ms;
    }
    return ok;
}

void xinput_led_code(int src, uint8_t code) {
    xi_pad_t* p = pad_for_src(src);
    if (p == NULL)
        return;
    if (p->type == XI_360_WIRED) {
        uint8_t pkt[3] = {0x01, 0x03, code};
        out_send(p, pkt, sizeof(pkt));
    } else if (p->type == XI_360_WIRELESS) {
        uint8_t pkt[12] = {0x00, 0x00, 0x08, (uint8_t)(0x40 + (code % 0x10))};
        out_send(p, pkt, sizeof(pkt));
    }
}

bool xinput_show_player(int src, int slot) {
    xi_pad_t* p = pad_for_src(src);
    if (p == NULL || p->type == XI_ONE)
        return false;
    uint8_t code = (slot >= 0 && slot < 4) ? (uint8_t)(2 + slot) : 14;
    p->led_code = code;
    xinput_led_code(src, code);
    return true;
}

void xinput_power_off_wireless_all(void) {
    for (int i = 0; i < XI_PADS; i++) {
        xi_pad_t* p = &pads[i];
        if (p->used && p->present && p->type == XI_360_WIRELESS) {
            uint8_t pkt[12] = {0x00, 0x00, 0x08, 0xc0};
            out_send(p, pkt, sizeof(pkt));
        }
    }
}
