#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef struct UsbFeedback {
    uint32_t nominal;
    int32_t limit;
    int32_t target;
    int32_t smoothed;
    bool filled;
} UsbFeedback;

void usb_feedback_start(UsbFeedback *feedback, uint32_t rate, uint32_t target);
uint32_t usb_feedback_value(UsbFeedback *feedback, int32_t fill);
