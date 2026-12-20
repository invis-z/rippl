#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef struct UsbDwc2Counters {
    uint32_t wrong_slots;
    uint32_t feedback_retries;
} UsbDwc2Counters;

void usb_dwc2_clear_counters(void);
UsbDwc2Counters usb_dwc2_counters(void);
uint16_t usb_dwc2_frame(void);
void usb_dwc2_stop_iso(void);
