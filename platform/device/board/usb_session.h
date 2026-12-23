#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "device/usb_channel.h"
#include "emmc.h"
#include "hal/system.h"
#include "usb.h"

typedef enum UsbSessionEnd {
    USB_SESSION_NO_HOST,
    USB_SESSION_EJECTED,
    USB_SESSION_UNPLUGGED,
    USB_SESSION_FAILED
} UsbSessionEnd;

typedef struct UsbShared {
    EmmcInfo internal;
    HalUsbLast last_session;
    bool internal_ready;
    bool high_speed_failed;
    bool dac_volume_known;
    bool always_uac1;
    uint8_t dac_volume;
} UsbShared;

typedef struct UsbStorageOutcome {
    bool cable_back;
    bool card_changed;
} UsbStorageOutcome;

typedef struct UsbOverlayEntry {
    uint32_t magic;
    UsbStorageOutcome (*storage)(UsbShared *shared);
    UsbChannelAsk (*dac)(UsbShared *shared);
} UsbOverlayEntry;

typedef struct ChannelOverlayEntry {
    uint32_t magic;
    void (*start)(const UsbShared *shared);
    UsbChannelAsk (*service)(void);
    bool (*host_seen)(void);
    void (*stop)(void);
} ChannelOverlayEntry;

UsbShared *usb_session_shared(void);

UsbStorageOutcome usb_storage_session(UsbShared *shared);
UsbChannelAsk usb_dac_session(UsbShared *shared);
