#include "overlay.h"

#include <stddef.h>
#include <stdint.h>

#include "board.h"
#include "core/bytes.h"
#include "device/image_crc.h"
#include "emmc.h"
#include "hal/system.h"
#include "ui/rippl_logo.h"

#define CODE_BASE 0x03050000u

enum {
    SECTOR_BYTES = 512,
    SECTORS_PER_READ = 8
};

extern const uint8_t device_code_end[];
extern const uint8_t device_constants_start[];
extern const uint8_t device_constants_end[];

static uint32_t scratch_wipes;

uint32_t board_code_crc(void)
{
    static uint32_t crc;
    static bool known;
    if (!known) {
        const uint8_t *code = (const uint8_t *)(uintptr_t)CODE_BASE;
        crc = image_crc_update(0, code, (uint32_t)((uintptr_t)device_code_end - CODE_BASE));
        crc = image_crc_update(crc, device_constants_start,
                               (uint32_t)(device_constants_end - device_constants_start));
        known = true;
    }
    return crc;
}

static bool read_sectors(uint32_t first_sector, uint32_t sectors, uint8_t *target)
{
    for (uint32_t done = 0; done < sectors; done += SECTORS_PER_READ) {
        uint32_t count = sectors - done < SECTORS_PER_READ ? sectors - done : SECTORS_PER_READ;
        if (!emmc_read(NULL, first_sector + done, count, target + done * SECTOR_BYTES)) {
            return false;
        }
    }
    return true;
}

static uint32_t header_size(const BoardOverlay *overlay)
{
    const uint8_t *base = overlay->base;
    uint32_t size = bytes_get32(base + 4);
    uint32_t sectors = (size + SECTOR_BYTES - 1) / SECTOR_BYTES;
    if (bytes_get32(base) != overlay->magic || size < OVERLAY_HEADER_BYTES ||
        sectors * SECTOR_BYTES > overlay->capacity || bytes_get32(base + 12) != board_code_crc()) {
        return 0;
    }
    return size;
}

static bool body_intact(const BoardOverlay *overlay, uint32_t size)
{
    const uint8_t *base = overlay->base;
    return image_crc_update(0, base + OVERLAY_HEADER_BYTES, size - OVERLAY_HEADER_BYTES) ==
           bytes_get32(base + 8);
}

static uint32_t already_loaded(const BoardOverlay *overlay)
{
    uint32_t size = header_size(overlay);
    return size != 0 && body_intact(overlay, size) ? size : 0;
}

static uint32_t load_from(uint32_t slot, const BoardOverlay *overlay)
{
    uint32_t first_sector = slot + overlay->image_offset / SECTOR_BYTES;
    if (!emmc_read(NULL, first_sector, 1, overlay->base)) {
        return 0;
    }
    uint32_t size = header_size(overlay);
    uint32_t sectors = (size + SECTOR_BYTES - 1) / SECTOR_BYTES;
    if (size == 0 || !read_sectors(first_sector + 1, sectors - 1, overlay->base + SECTOR_BYTES) ||
        !body_intact(overlay, size)) {
        return 0;
    }
    return size;
}

static bool installed_header_matches(const BoardOverlay *overlay, uint32_t slot)
{
    uint32_t sector[SECTOR_BYTES / 4];
    if (!emmc_read(NULL, slot + overlay->image_offset / SECTOR_BYTES, 1, sector)) {
        return false;
    }
    const uint8_t *installed = (const uint8_t *)sector;
    for (uint32_t index = 0; index < OVERLAY_HEADER_BYTES; index++) {
        if (installed[index] != overlay->base[index]) {
            return false;
        }
    }
    return true;
}

bool board_overlay_load(const BoardOverlay *overlay)
{
    EmmcInfo info;
    bool storage = emmc_start(&info);
    uint32_t size = already_loaded(overlay);
    if (size != 0 && storage && !installed_header_matches(overlay, info.layout.booted_slot)) {
        size = 0;
    }
    if (size == 0 && storage) {
        size = load_from(info.layout.booted_slot, overlay);
        size = size != 0 ? size : load_from(info.layout.other_slot, overlay);
    }
    if (size == 0) {
        return false;
    }
    for (uint32_t index = size; index < overlay->capacity; index++) {
        overlay->base[index] = 0;
    }
    __asm__ volatile("dsb\n\tisb" ::: "memory");
    return true;
}

void board_scratch_forget(void)
{
    scratch_wipes++;
}

uint32_t hal_system_scratch_wipes(void)
{
    return scratch_wipes;
}

uint32_t hal_system_scene_wipes(void)
{
    return scratch_wipes;
}

uint32_t hal_system_theme_asset_wipes(void)
{
    return 0;
}

static const void *load_window(uint32_t image_offset, uint32_t magic)
{
    uint8_t *base = (uint8_t *)(uintptr_t)OVERLAY_WINDOW_BASE;
    BoardOverlay overlay = {image_offset, magic, base, OVERLAY_WINDOW_BYTES};
    board_scratch_forget();
    board_audio_shut_down();
    return board_overlay_load(&overlay) ? base + OVERLAY_HEADER_BYTES : NULL;
}

const void *hal_system_load_rescan_code(void)
{
    return load_window(RESCAN_OVERLAY_IMAGE_OFFSET, RESCAN_OVERLAY_MAGIC);
}

const void *hal_system_load_fit_code(void)
{
    return load_window(FIT_OVERLAY_IMAGE_OFFSET, FIT_OVERLAY_MAGIC);
}

const void *board_usb_overlay_load(void)
{
    return load_window(USB_OVERLAY_IMAGE_OFFSET, USB_OVERLAY_MAGIC);
}

const uint8_t *hal_system_asset(HalAsset asset)
{
    uint32_t scratch_size = 0;
    uint8_t *base = hal_system_cover_scratch(&scratch_size);
    if (base == NULL || scratch_size < ASSETS_IMAGE_CAPACITY) {
        return NULL;
    }
    BoardOverlay assets = {ASSETS_IMAGE_OFFSET, ASSETS_IMAGE_MAGIC, base, ASSETS_IMAGE_CAPACITY};
    if (!board_overlay_load(&assets)) {
        return NULL;
    }
    uint32_t payload = bytes_get32(base + 4) - OVERLAY_HEADER_BYTES;
    if (asset == HAL_ASSET_SPLASH_LOGO && payload >= RIPPL_LOGO_SPLASH_BYTES) {
        return base + OVERLAY_HEADER_BYTES;
    }
    if (asset == HAL_ASSET_LABEL_LOGO &&
        payload >= RIPPL_LOGO_SPLASH_BYTES + RIPPL_LOGO_LABEL_BYTES) {
        return base + OVERLAY_HEADER_BYTES + RIPPL_LOGO_SPLASH_BYTES;
    }
    return NULL;
}
