#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef struct UsbDescriptors {
    const uint8_t *device;
    const uint8_t *qualifier;
    const uint8_t *configuration;
    const uint8_t *other_speed;
} UsbDescriptors;

void usb_stack_start(const UsbDescriptors *(*choose)(void), const char *serial, bool high_speed);
bool usb_stack_high_speed(void);
void usb_stack_use_full_speed(void);
void usb_stack_stop(void);
