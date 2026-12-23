#pragma once

#include <stdbool.h>
#include <stdint.h>

#define OVERLAY_HEADER_BYTES 16u
#define RESCAN_OVERLAY_IMAGE_OFFSET 0x041000u
#define RESCAN_OVERLAY_MAGIC 0x4C564F52u
#define USB_OVERLAY_IMAGE_OFFSET 0x059000u
#define USB_OVERLAY_MAGIC 0x42535552u
#define FIT_OVERLAY_IMAGE_OFFSET 0x06B000u
#define FIT_OVERLAY_MAGIC 0x46514552u
#define CHANNEL_OVERLAY_IMAGE_OFFSET 0x070000u
#define CHANNEL_OVERLAY_MAGIC 0x4E484352u
#define ASSETS_IMAGE_OFFSET 0x11A000u
#define ASSETS_IMAGE_MAGIC 0x54534152u
#define ASSETS_IMAGE_CAPACITY 0x2000u

typedef struct BoardOverlay {
    uint32_t image_offset;
    uint32_t magic;
    uint8_t *base;
    uint32_t capacity;
} BoardOverlay;

bool board_overlay_load(const BoardOverlay *overlay);
uint32_t board_code_crc(void);
const void *board_usb_overlay_load(void);
const void *board_channel_overlay_load(void);
extern uint32_t board_channel_data[];
