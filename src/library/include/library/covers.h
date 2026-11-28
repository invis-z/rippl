#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "library/library.h"
#include "library/segment_store.h"

enum {
    COVER_FULL_SIZE = 112,
    COVER_HALF_SIZE = 56,
    COVER_FULL_PIXELS = COVER_FULL_SIZE * COVER_FULL_SIZE,
    COVER_HALF_PIXELS = COVER_HALF_SIZE * COVER_HALF_SIZE,
    COVER_FULL_BYTES = COVER_FULL_PIXELS * 2,
    COVER_HALF_BYTES = COVER_HALF_PIXELS * 2,
    COVER_PAD_BYTES = 384,
    COVER_RECORD_BYTES = COVER_FULL_BYTES + COVER_HALF_BYTES + COVER_PAD_BYTES,
    COVER_HEADER_BYTES = SEGMENT_SECTOR_SIZE,
    COVERS_PER_SEGMENT = (SEGMENT_COVERS_SIZE - COVER_HEADER_BYTES) / COVER_RECORD_BYTES,
    ALBUM_TABLE_SECTOR_BYTES = SEGMENT_SECTOR_SIZE,
    ALBUM_TABLE_ROW_BYTES = 8,
    ALBUM_TABLE_ROWS_PER_SECTOR = 63
};

#define ALBUM_TABLE_FAV_BIT UINT32_C(0x80000000)
#define ALBUM_TABLE_SLOT_MASK UINT32_C(0x7FFFFFFF)
#define COVER_NONE ALBUM_TABLE_SLOT_MASK

typedef enum CoverSize {
    COVER_FULL,
    COVER_HALF
} CoverSize;

typedef struct Covers {
    SegmentStore *store;
    uint8_t stream;
    uint32_t albums;
    uint32_t slots;
    uint32_t revision;
    uint32_t cached_sector;
    bool cache_valid;
    uint8_t sector[ALBUM_TABLE_SECTOR_BYTES];
} Covers;

uint32_t covers_offset(uint32_t slot);
uint32_t covers_table_sectors(uint32_t albums);
bool covers_open(Covers *covers, SegmentStore *store, uint32_t album_count);
bool covers_slot(Covers *covers, uint32_t rank, uint32_t *slot);
bool covers_read(Covers *covers, uint32_t rank, CoverSize size, uint16_t *pixels);
bool covers_is_favorite(Covers *covers, uint32_t rank);
bool covers_toggle_favorite(Covers *covers, uint32_t rank, bool *favorite);
bool covers_album_is_favorite(Covers *covers, const Library *library, uint32_t album);
bool covers_toggle_album_favorite(Covers *covers, const Library *library, uint32_t album,
                                  bool *favorite);
uint32_t covers_favorite_count(Covers *covers, const Library *library);
uint32_t covers_favorite_page(Covers *covers, const Library *library, uint32_t min_album,
                              uint32_t *albums, uint32_t capacity, uint32_t *total);
