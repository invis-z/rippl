#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum UsbConnectStep {
    USB_CONNECT_OK,
    USB_CONNECT_AHB_IDLE,
    USB_CONNECT_SOFT_RESET,
    USB_CONNECT_FLUSH
} UsbConnectStep;

typedef struct UsbProbe {
    uint32_t core_id;
    uint32_t otg_control;
    uint32_t hardware_3;
    uint32_t hardware_4;
    uint32_t interrupts;
    uint32_t rx_fifo_size;
    uint32_t tx_fifo_size;
} UsbProbe;

typedef struct UsbLink {
    UsbConnectStep step;
    bool high_speed_allowed;
    bool dedicated_fifos;
} UsbLink;

bool usb_vbus_present(void);
void usb_power_up(void);
void usb_power_down(void);
void usb_silence_audio(void);
bool usb_host_reset_pending(void);
bool usb_connect(UsbLink *link);
bool usb_flush_fifos(void);
UsbProbe usb_probe(void);
