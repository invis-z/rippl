#include "device/usb_feedback.h"

enum {
    MICROFRAMES_PER_SECOND = 8000,
    UNIT = 1 << 16,
    SMOOTHING_SHIFT = 4,
    LIMIT_DIVISOR = 200
};

void usb_feedback_start(UsbFeedback *feedback, uint32_t rate, uint32_t target)
{
    uint32_t nominal = (uint32_t)(((uint64_t)rate * UNIT) / MICROFRAMES_PER_SECOND);
    *feedback = (UsbFeedback){
        .nominal = nominal, .limit = (int32_t)(nominal / LIMIT_DIVISOR), .target = (int32_t)target};
}

uint32_t usb_feedback_value(UsbFeedback *feedback, int32_t fill)
{
    int32_t error = feedback->target - fill;
    if (!feedback->filled) {
        feedback->smoothed = error;
        feedback->filled = true;
    } else {
        feedback->smoothed += (error - feedback->smoothed) / (1 << SMOOTHING_SHIFT);
    }
    int64_t correction = (int64_t)feedback->smoothed * UNIT / MICROFRAMES_PER_SECOND;
    if (correction > feedback->limit) {
        correction = feedback->limit;
    } else if (correction < -feedback->limit) {
        correction = -feedback->limit;
    }
    return (uint32_t)((int64_t)feedback->nominal + correction);
}
