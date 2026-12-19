#include "device/boot_image.h"

#include "core/bytes.h"
#include "device/ieee_crc.h"

#define HANDOFF_MAGIC 0x52480000u
#define HANDOFF_MAGIC_MASK 0xFFFF0000u
#define HANDOFF_SLOT_B 0x1u
#define HANDOFF_FALLBACK 0x2u
#define HANDOFF_FAULT_SHIFT 8u
#define HANDOFF_FAULT_MASK 0xF00u
#define HANDOFF_KNOWN_BITS                                                                         \
    (HANDOFF_MAGIC_MASK | HANDOFF_FAULT_MASK | HANDOFF_SLOT_B | HANDOFF_FALLBACK)
#define IMAGE_MAGIC 0x57464252u

enum {
    SECTOR_SIZE = 512,
    IMAGE_VERSION = 1,
    MODEL_ECHO_8GB = 1,
    VERSION_AT = 4,
    MODEL_AT = 6,
    TAG_AT = 12,
    BODY_CRC_AT = 44,
    CRC_AT = SECTOR_SIZE - 4
};

BootHandoff boot_handoff_decode(uint32_t r0, uint32_t r1)
{
    uint32_t fault = (r0 & HANDOFF_FAULT_MASK) >> HANDOFF_FAULT_SHIFT;
    bool slot_b = (r0 & HANDOFF_SLOT_B) != 0;
    bool fell_back = (r0 & HANDOFF_FALLBACK) != 0;
    bool valid = (r0 & HANDOFF_MAGIC_MASK) == HANDOFF_MAGIC && (r0 & ~HANDOFF_KNOWN_BITS) == 0 &&
                 slot_b == fell_back && fault <= BOOT_SLOT_FAULT_CRC &&
                 (fault != BOOT_SLOT_FAULT_NONE) == fell_back;
    if (!valid) {
        return (BootHandoff){.from_boot_loader = false};
    }
    return (BootHandoff){.from_boot_loader = true,
                         .slot_b = slot_b,
                         .fell_back = fell_back,
                         .slot_a_fault = (BootSlotFault)fault,
                         .image_crc = r1};
}

bool boot_image_header_valid(const uint8_t *header)
{
    return bytes_get32(header) == IMAGE_MAGIC &&
           bytes_get16(header + VERSION_AT) == IMAGE_VERSION &&
           bytes_get16(header + MODEL_AT) == MODEL_ECHO_8GB &&
           header[TAG_AT + BOOT_IMAGE_TAG_BYTES - 1] == 0 &&
           ieee_crc32(header, CRC_AT) == bytes_get32(header + CRC_AT);
}

bool boot_image_is_running(const uint8_t *header, BootHandoff handoff)
{
    return handoff.from_boot_loader && boot_image_header_valid(header) &&
           bytes_get32(header + BODY_CRC_AT) == handoff.image_crc;
}

void boot_image_tag(const uint8_t *header, char tag[BOOT_IMAGE_TAG_BYTES])
{
    bool ended = false;
    for (int index = 0; index < BOOT_IMAGE_TAG_BYTES; index++) {
        uint8_t value = header[TAG_AT + index];
        ended = ended || value < 0x20 || value >= 0x7F;
        tag[index] = ended ? '\0' : (char)value;
    }
    tag[BOOT_IMAGE_TAG_BYTES - 1] = '\0';
}
