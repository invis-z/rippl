#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "library/library.h"
#include "library/library_scan.h"
#include "library/segment_store.h"

enum {
    BOOKMARK_HEADER_BYTES = SEGMENT_SECTOR_SIZE,
    BOOKMARK_RECORD_BYTES = 32,
    BOOKMARKS_PER_SHARD = 512,
    BOOKMARKS_PER_SECTOR = SEGMENT_SECTOR_SIZE / BOOKMARK_RECORD_BYTES,
    BOOKMARK_SHARD_BYTES = BOOKMARK_HEADER_BYTES + BOOKMARKS_PER_SHARD * BOOKMARK_RECORD_BYTES,
    BOOKMARK_SHARDS_MAX = 512,
    BOOKMARK_PATH_CAPACITY = 36,
    BOOKMARK_TABLE_ROWS_PER_SECTOR = 127,
    BOOKMARK_IN_USE = 0x01,
    BOOKMARK_FINISHED = 0x02
};

#define BOOKMARK_NONE UINT32_C(0xFFFFFFFF)

typedef struct Bookmark {
    uint64_t item_id;
    uint64_t chapter_id;
    uint32_t position_ms;
    uint16_t chapter;
    uint8_t flags;
} Bookmark;

bool bookmark_finished(Bookmark bookmark);
void bookmark_shard_path(uint16_t shard, char *path);
void bookmark_header_encode(uint16_t shard, uint8_t *sector_512);
bool bookmark_header_valid(const uint8_t *sector_512, uint16_t shard);
void bookmark_record_encode(Bookmark bookmark, uint8_t *record_32);
bool bookmark_record_decode(const uint8_t *record_32, Bookmark *bookmark);
uint32_t bookmark_table_sectors(uint32_t rows);
bool bookmark_read_slot(SegmentFiles files, uint32_t slot, Bookmark *bookmark);
bool bookmark_write_slot(SegmentFiles files, uint32_t slot, Bookmark bookmark);
bool bookmark_alloc_slot(SegmentFiles files, uint32_t *slot);
bool bookmark_table_row_for_album(const Library *library, uint32_t album, uint32_t *row);
bool bookmark_table_row_for_track(const Library *library, uint32_t track, uint32_t *row);
bool bookmark_table_get(const SegmentStore *store, uint32_t row, uint32_t *slot);
bool bookmark_table_set(SegmentStore *store, uint32_t row, uint32_t slot);
ScanResult bookmark_table_rebuild(SegmentStore *store, const Library *library, void *memory,
                                  uint32_t size);
