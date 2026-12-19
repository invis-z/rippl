#pragma once

#include <stdbool.h>
#include <stdint.h>

enum {
    BOOT_IMAGE_TAG_BYTES = 16
};

typedef enum BootSlotFault {
    BOOT_SLOT_FAULT_NONE,
    BOOT_SLOT_FAULT_MISSING,
    BOOT_SLOT_FAULT_READ,
    BOOT_SLOT_FAULT_HEADER,
    BOOT_SLOT_FAULT_CRC
} BootSlotFault;

typedef struct BootHandoff {
    bool from_boot_loader;
    bool slot_b;
    bool fell_back;
    BootSlotFault slot_a_fault;
    uint32_t image_crc;
} BootHandoff;

BootHandoff boot_handoff_decode(uint32_t r0, uint32_t r1);
bool boot_image_header_valid(const uint8_t *header);
bool boot_image_is_running(const uint8_t *header, BootHandoff handoff);
void boot_image_tag(const uint8_t *header, char tag[BOOT_IMAGE_TAG_BYTES]);
