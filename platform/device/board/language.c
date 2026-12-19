#include <stdbool.h>
#include <stdint.h>

#include "board.h"
#include "device/image_crc.h"
#include "emmc.h"
#include "gfx/font_pack.h"
#include "hal/language.h"

enum {
    SECTOR_BYTES = 512,
    LANGUAGE_RAM_BYTES = 0x4000
};

static uint32_t pack[LANGUAGE_RAM_BYTES / 4] __attribute__((section(".language_ram")));

uint8_t *hal_language_buffer(uint32_t *capacity)
{
    *capacity = LANGUAGE_RAM_BYTES;
    return (uint8_t *)pack;
}

bool hal_language_pack(uint32_t language, const uint8_t **bytes, uint32_t *size)
{
    EmmcInfo info;
    uint32_t offset;
    uint32_t length;
    uint32_t crc;
    if (!board_glyphs_entry(FONT_PACK_FACES + language, &offset, &length, &crc) || length == 0 ||
        length > LANGUAGE_RAM_BYTES || offset % SECTOR_BYTES != 0 || !emmc_start(&info)) {
        return false;
    }
    uint32_t sectors = (length + SECTOR_BYTES - 1) / SECTOR_BYTES;
    if (!emmc_read(NULL, info.layout.booted_slot + offset / SECTOR_BYTES, sectors, pack) ||
        image_crc_update(0, (const uint8_t *)pack, length) != crc) {
        return false;
    }
    *bytes = (const uint8_t *)pack;
    *size = length;
    return true;
}
