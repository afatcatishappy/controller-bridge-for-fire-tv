#pragma once
#include <stdint.h>
typedef struct { uint8_t pin_dp, pio_tx_num, sm_tx, tx_ch, pio_rx_num, sm_rx, sm_eop; void* alarm_pool; } pio_usb_configuration_t;
#define PIO_USB_DEFAULT_CONFIG {0, 0, 0, 0, 0, 1, 2, 0}
