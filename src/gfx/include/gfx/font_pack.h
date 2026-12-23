#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "gfx/font.h"

enum {
    FONT_PACK_FACES = 10,
    FONT_PACK_HEADER_BYTES = 32,
    FONT_PACK_ENTRY_BYTES = 12,
    FONT_PACK_ENTRIES_PER_SECTOR = 42,
    FONT_PACK_SECTOR_BYTES = 512,
    FONT_PACK_DIRECTORY_SECTORS = 1280,
    FONT_PACK_PAGE_BYTES = 1024,
    FONT_PACK_MAX_PAGES = 136,
    FONT_PACK_MAX_BITMAP = 768,
    FONT_PACK_VERSION = 1
};

typedef struct FontPackReader {
    bool (*read)(void *context, uint32_t face, uint32_t offset, void *buffer, uint32_t length);
    void *context;
} FontPackReader;

void font_pack_attach(FontPackReader reader);
void font_pack_detach(void);
void font_pack_use_pages(void *base, uint32_t first, uint32_t end);
void font_pack_next_frame(void);
bool font_pack_was_full(void);
void font_pack_forget(void);
const Glyph *font_pack_find(uint32_t face, uint32_t codepoint);
const Glyph *font_pack_find_levels(uint32_t face, uint32_t codepoint, uint8_t levels);
const uint8_t *font_pack_bitmap(const Glyph *glyph);
