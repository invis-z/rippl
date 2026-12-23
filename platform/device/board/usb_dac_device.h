#pragma once

#include <stdbool.h>
#include <stdint.h>

enum {
    USB_DAC_CHANGED_FORMAT = 1,
    USB_DAC_CHANGED_VOLUME = 2,
    USB_DAC_MUTED = 0xFF,
    USB_DAC_PLAY_PAUSE = 1,
    USB_DAC_NEXT = 2,
    USB_DAC_PREVIOUS = 4,
    USB_DAC_DEFAULT_RATE = 48000
};

typedef void (*UsbDacReceive)(const uint8_t *bytes, uint32_t length);

void usb_dac_device_start(bool always_uac1, uint32_t serial, UsbDacReceive receive);
void usb_dac_device_task(void);
bool usb_dac_device_host_seen(void);
bool usb_dac_device_uac2(void);
uint8_t usb_dac_device_take_changes(void);
uint32_t usb_dac_device_rate(void);
uint8_t usb_dac_device_sample_bytes(void);
uint8_t usb_dac_device_bits(void);
uint8_t usb_dac_device_attenuation(void);
uint32_t usb_dac_device_requests(void);
void usb_dac_device_set_feedback(uint32_t value);
bool usb_dac_device_send_key(uint8_t report);
void usb_dac_device_stop(void);
