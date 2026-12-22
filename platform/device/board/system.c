#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "device/boot_image.h"
#include "device/image_date.h"
#include "emmc.h"
#include "hal/system.h"

#define INFO_MAGIC 0x464E4952u

enum {
    SECTOR_BYTES = 512,
    SECTOR_WORDS = SECTOR_BYTES / 4,
    INFO_OFFSET = 0x040E00,
    INFO_DATE_WORD = 1,
    THEME_MEMORY_WORDS = HAL_THEME_MEMORY_BYTES / sizeof(uint32_t)
};

static char tag[BOOT_IMAGE_TAG_BYTES];
static uint32_t theme_memory[THEME_MEMORY_WORDS];
static uint32_t asset_memory[HAL_THEME_ASSET_BYTES / sizeof(uint32_t)]
    __attribute__((section(".buffer_ram")));
static uint32_t build_day;
static bool tried;

static void read_tag(void)
{
    uint32_t sector[SECTOR_WORDS];
    EmmcInfo info;
    if (!emmc_start(&info)) {
        return;
    }
    if (emmc_read(NULL, info.layout.booted_slot, 1, sector)) {
        boot_image_tag((const uint8_t *)sector, tag);
    }
    if (emmc_read(NULL, info.layout.booted_slot + INFO_OFFSET / SECTOR_BYTES, 1, sector) &&
        sector[0] == INFO_MAGIC) {
        build_day = image_date_day(sector[INFO_DATE_WORD]);
    }
}

static void read_header(void)
{
    if (!tried) {
        tried = true;
        read_tag();
    }
}

const char *hal_system_version(void)
{
    read_header();
    return tag[0] != '\0' ? tag : "unknown";
}

uint32_t hal_system_build_day(void)
{
    read_header();
    return build_day;
}

void *hal_system_theme_memory(uint32_t *size)
{
    *size = sizeof theme_memory;
    return theme_memory;
}

static uint32_t theme_file[HAL_THEME_FILE_BYTES / sizeof(uint32_t)]
    __attribute__((section(".buffer_ram")));

void *hal_system_theme_file(uint32_t *size)
{
    *size = sizeof theme_file;
    return theme_file;
}

void *hal_system_theme_assets(uint32_t *size)
{
    *size = sizeof asset_memory;
    return asset_memory;
}
