#include "library/bookmarks.h"

#include <stddef.h>

#include "core/crc32.h"
#include "library/store_layout.h"

enum {
    RPBK_VERSION = 1,
    SECTOR_CRC_OFFSET = SEGMENT_SECTOR_SIZE - 4,
    RECORD_CRC_OFFSET = BOOKMARK_RECORD_BYTES - 4,
    SHARD_SECTORS = BOOKMARK_SHARD_BYTES / SEGMENT_SECTOR_SIZE,
    ALIGNMENT = 8
};

#define SLOT_MATCHED_BIT UINT32_C(0x80000000)

static const uint8_t MAGIC[4] = {'R', 'P', 'B', 'K'};
static const char SHARD_PREFIX[] = "/.rippl/bookmarks/B";
static const char SHARD_SUFFIX[] = ".BIN";

static void put_u16(uint8_t *bytes, uint32_t value)
{
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8);
}

static void put_u32(uint8_t *bytes, uint32_t value)
{
    put_u16(bytes, value & 0xFFFFu);
    put_u16(bytes + 2, value >> 16);
}

static void put_u64(uint8_t *bytes, uint64_t value)
{
    put_u32(bytes, (uint32_t)value);
    put_u32(bytes + 4, (uint32_t)(value >> 32));
}

static uint16_t get_u16(const uint8_t *bytes)
{
    return (uint16_t)(bytes[0] | bytes[1] << 8);
}

static uint32_t get_u32(const uint8_t *bytes)
{
    return (uint32_t)get_u16(bytes) | (uint32_t)get_u16(bytes + 2) << 16;
}

static uint64_t get_u64(const uint8_t *bytes)
{
    return (uint64_t)get_u32(bytes + 4) << 32 | get_u32(bytes);
}

bool bookmark_finished(Bookmark bookmark)
{
    return (bookmark.flags & BOOKMARK_FINISHED) != 0;
}

void bookmark_shard_path(uint16_t shard, char *path)
{
    size_t pos = 0;
    for (size_t index = 0; SHARD_PREFIX[index] != '\0'; index++) {
        path[pos++] = SHARD_PREFIX[index];
    }
    path[pos++] = (char)('0' + (shard / 1000) % 10);
    path[pos++] = (char)('0' + (shard / 100) % 10);
    path[pos++] = (char)('0' + (shard / 10) % 10);
    path[pos++] = (char)('0' + shard % 10);
    for (size_t index = 0; SHARD_SUFFIX[index] != '\0'; index++) {
        path[pos++] = SHARD_SUFFIX[index];
    }
    path[pos] = '\0';
}

void bookmark_header_encode(uint16_t shard, uint8_t *sector_512)
{
    for (uint32_t index = 0; index < BOOKMARK_HEADER_BYTES; index++) {
        sector_512[index] = index < sizeof MAGIC ? MAGIC[index] : 0;
    }
    sector_512[4] = RPBK_VERSION;
    sector_512[5] = 0;
    put_u16(sector_512 + 6, shard);
    put_u32(sector_512 + SECTOR_CRC_OFFSET, crc32_ieee(sector_512, SECTOR_CRC_OFFSET));
}

bool bookmark_header_valid(const uint8_t *sector_512, uint16_t shard)
{
    for (uint32_t index = 0; index < sizeof MAGIC; index++) {
        if (sector_512[index] != MAGIC[index]) {
            return false;
        }
    }
    return sector_512[4] == RPBK_VERSION && sector_512[5] == 0 &&
           get_u16(sector_512 + 6) == shard &&
           get_u32(sector_512 + SECTOR_CRC_OFFSET) == crc32_ieee(sector_512, SECTOR_CRC_OFFSET);
}

void bookmark_record_encode(Bookmark bookmark, uint8_t *record_32)
{
    for (uint32_t index = 0; index < BOOKMARK_RECORD_BYTES; index++) {
        record_32[index] = 0;
    }
    put_u64(record_32, bookmark.item_id);
    put_u64(record_32 + 8, bookmark.chapter_id);
    put_u32(record_32 + 16, bookmark.position_ms);
    put_u16(record_32 + 20, bookmark.chapter);
    record_32[22] = bookmark.flags;
    put_u32(record_32 + RECORD_CRC_OFFSET, crc32_ieee(record_32, RECORD_CRC_OFFSET));
}

bool bookmark_record_decode(const uint8_t *record_32, Bookmark *bookmark)
{
    if (get_u32(record_32 + RECORD_CRC_OFFSET) != crc32_ieee(record_32, RECORD_CRC_OFFSET)) {
        return false;
    }
    *bookmark = (Bookmark){
        .item_id = get_u64(record_32),
        .chapter_id = get_u64(record_32 + 8),
        .position_ms = get_u32(record_32 + 16),
        .chapter = get_u16(record_32 + 20),
        .flags = record_32[22],
    };
    return (bookmark->flags & BOOKMARK_IN_USE) != 0;
}

uint32_t bookmark_table_sectors(uint32_t rows)
{
    return rows == 0
               ? 0
               : (rows + BOOKMARK_TABLE_ROWS_PER_SECTOR - 1u) / BOOKMARK_TABLE_ROWS_PER_SECTOR;
}

static bool slot_location(uint32_t slot, uint16_t *shard, uint32_t *sector_offset,
                          uint32_t *in_sector)
{
    uint32_t shard_index = slot / BOOKMARKS_PER_SHARD;
    if (shard_index >= BOOKMARK_SHARDS_MAX) {
        return false;
    }
    uint32_t local = slot % BOOKMARKS_PER_SHARD;
    *shard = (uint16_t)shard_index;
    *sector_offset = BOOKMARK_HEADER_BYTES + (local / BOOKMARKS_PER_SECTOR) * SEGMENT_SECTOR_SIZE;
    *in_sector = (local % BOOKMARKS_PER_SECTOR) * BOOKMARK_RECORD_BYTES;
    return true;
}

bool bookmark_read_slot(SegmentFiles files, uint32_t slot, Bookmark *bookmark)
{
    uint16_t shard = 0;
    uint32_t sector_offset = 0;
    uint32_t in_sector = 0;
    if (!slot_location(slot, &shard, &sector_offset, &in_sector)) {
        return false;
    }
    char path[BOOKMARK_PATH_CAPACITY];
    bookmark_shard_path(shard, path);
    uint8_t record[BOOKMARK_RECORD_BYTES];
    return files.read(files.context, path, sector_offset + in_sector, record, sizeof record) &&
           bookmark_record_decode(record, bookmark);
}

static bool init_shard(SegmentFiles files, uint16_t shard, const char *path)
{
    SegmentFileResult reserved = files.reserve(files.context, path, BOOKMARK_SHARD_BYTES);
    if (reserved != SEGMENT_FILE_OK) {
        return false;
    }
    uint8_t sector[SEGMENT_SECTOR_SIZE];
    bookmark_header_encode(shard, sector);
    if (!files.write(files.context, path, 0, sector, sizeof sector)) {
        return false;
    }
    for (uint32_t index = 0; index < sizeof sector; index++) {
        sector[index] = 0;
    }
    for (uint32_t sec = 1; sec < SHARD_SECTORS; sec++) {
        if (!files.write(files.context, path, sec * SEGMENT_SECTOR_SIZE, sector, sizeof sector)) {
            return false;
        }
    }
    return true;
}

bool bookmark_write_slot(SegmentFiles files, uint32_t slot, Bookmark bookmark)
{
    uint16_t shard = 0;
    uint32_t sector_offset = 0;
    uint32_t in_sector = 0;
    if (!slot_location(slot, &shard, &sector_offset, &in_sector)) {
        return false;
    }
    char path[BOOKMARK_PATH_CAPACITY];
    bookmark_shard_path(shard, path);
    uint8_t sector[SEGMENT_SECTOR_SIZE];
    if (!files.read(files.context, path, sector_offset, sector, sizeof sector)) {
        return false;
    }
    bookmark_record_encode(bookmark, sector + in_sector);
    return files.write(files.context, path, sector_offset, sector, sizeof sector);
}

bool bookmark_alloc_slot(SegmentFiles files, uint32_t *slot)
{
    char path[BOOKMARK_PATH_CAPACITY];
    uint8_t sector[SEGMENT_SECTOR_SIZE];
    for (uint16_t shard = 0; shard < BOOKMARK_SHARDS_MAX; shard++) {
        bookmark_shard_path(shard, path);
        if (!files.read(files.context, path, 0, sector, sizeof sector) ||
            !bookmark_header_valid(sector, shard)) {
            if (!init_shard(files, shard, path)) {
                return false;
            }
            *slot = (uint32_t)shard * BOOKMARKS_PER_SHARD;
            return true;
        }
        for (uint32_t sec = 1; sec < SHARD_SECTORS; sec++) {
            if (!files.read(files.context, path, sec * SEGMENT_SECTOR_SIZE, sector,
                            sizeof sector)) {
                return false;
            }
            for (uint32_t rec = 0; rec < BOOKMARKS_PER_SECTOR; rec++) {
                Bookmark parsed;
                if (!bookmark_record_decode(sector + rec * BOOKMARK_RECORD_BYTES, &parsed)) {
                    *slot = (uint32_t)shard * BOOKMARKS_PER_SHARD +
                            (sec - 1u) * BOOKMARKS_PER_SECTOR + rec;
                    return true;
                }
            }
        }
    }
    return false;
}

bool bookmark_table_row_for_album(const Library *library, uint32_t album, uint32_t *row)
{
    uint32_t first = 0;
    uint32_t count = 0;
    library_type_range(library, LIBRARY_ALBUMS, MEDIA_AUDIOBOOK, &first, &count);
    if (album < first || album >= first + count) {
        return false;
    }
    *row = album - first;
    return true;
}

bool bookmark_table_row_for_track(const Library *library, uint32_t track, uint32_t *row)
{
    uint32_t first = 0;
    uint32_t count = 0;
    library_type_range(library, LIBRARY_TRACKS, MEDIA_PODCAST, &first, &count);
    if (track < first || track >= first + count) {
        return false;
    }
    uint32_t audiobooks = library_type_count(library, LIBRARY_ALBUMS, MEDIA_AUDIOBOOK);
    *row = audiobooks + (track - first);
    return true;
}

bool bookmark_table_get(const SegmentStore *store, uint32_t row, uint32_t *slot)
{
    if (store == NULL) {
        return false;
    }
    SegmentRegion region = segment_store_region(store, LIBRARY_REGION_BOOKMARK_TABLE);
    if (region.stream != LIBRARY_STREAM_BOOKMARK_TABLE || region.offset != 0) {
        return false;
    }
    uint32_t sector_index = row / BOOKMARK_TABLE_ROWS_PER_SECTOR;
    if ((sector_index + 1u) * SEGMENT_SECTOR_SIZE > region.length) {
        return false;
    }
    uint8_t sector[SEGMENT_SECTOR_SIZE];
    if (!segment_store_read_sector(store, LIBRARY_STREAM_BOOKMARK_TABLE, sector_index, sector)) {
        return false;
    }
    uint32_t value = get_u32(sector + (row % BOOKMARK_TABLE_ROWS_PER_SECTOR) * 4u);
    if (value == BOOKMARK_NONE) {
        return false;
    }
    *slot = value;
    return true;
}

bool bookmark_table_set(SegmentStore *store, uint32_t row, uint32_t slot)
{
    if (store == NULL) {
        return false;
    }
    SegmentRegion region = segment_store_region(store, LIBRARY_REGION_BOOKMARK_TABLE);
    if (region.stream != LIBRARY_STREAM_BOOKMARK_TABLE || region.offset != 0) {
        return false;
    }
    uint32_t sector_index = row / BOOKMARK_TABLE_ROWS_PER_SECTOR;
    if ((sector_index + 1u) * SEGMENT_SECTOR_SIZE > region.length) {
        return false;
    }
    uint8_t sector[SEGMENT_SECTOR_SIZE];
    if (!segment_store_read_sector(store, LIBRARY_STREAM_BOOKMARK_TABLE, sector_index, sector)) {
        for (uint32_t index = 0; index < BOOKMARK_TABLE_ROWS_PER_SECTOR; index++) {
            put_u32(sector + index * 4u, BOOKMARK_NONE);
        }
    }
    put_u32(sector + (row % BOOKMARK_TABLE_ROWS_PER_SECTOR) * 4u, slot);
    return segment_store_write_sector(store, LIBRARY_STREAM_BOOKMARK_TABLE, sector_index, sector);
}

typedef struct LiveEntry {
    uint64_t item_id;
    uint32_t slot;
} LiveEntry;

static void sift_down(LiveEntry *entries, uint32_t start, uint32_t end)
{
    uint32_t root = start;
    while (root * 2 + 1 <= end) {
        uint32_t child = root * 2 + 1;
        uint32_t swap = root;
        if (entries[swap].item_id < entries[child].item_id ||
            (entries[swap].item_id == entries[child].item_id &&
             entries[swap].slot < entries[child].slot)) {
            swap = child;
        }
        if (child + 1 <= end && (entries[swap].item_id < entries[child + 1].item_id ||
                                 (entries[swap].item_id == entries[child + 1].item_id &&
                                  entries[swap].slot < entries[child + 1].slot))) {
            swap = child + 1;
        }
        if (swap == root) {
            return;
        }
        LiveEntry temp = entries[root];
        entries[root] = entries[swap];
        entries[swap] = temp;
        root = swap;
    }
}

static void sort_entries(LiveEntry *entries, uint32_t count)
{
    if (count < 2) {
        return;
    }
    for (uint32_t start = count / 2; start-- > 0;) {
        sift_down(entries, start, count - 1);
    }
    for (uint32_t end = count - 1; end > 0; end--) {
        LiveEntry temp = entries[end];
        entries[end] = entries[0];
        entries[0] = temp;
        sift_down(entries, 0, end - 1);
    }
}

static uint32_t collect_live(SegmentFiles files, LiveEntry *entries, uint32_t capacity)
{
    uint32_t count = 0;
    char path[BOOKMARK_PATH_CAPACITY];
    uint8_t sector[SEGMENT_SECTOR_SIZE];
    for (uint16_t shard = 0; shard < BOOKMARK_SHARDS_MAX; shard++) {
        bookmark_shard_path(shard, path);
        if (!files.read(files.context, path, 0, sector, sizeof sector) ||
            !bookmark_header_valid(sector, shard)) {
            break;
        }
        for (uint32_t sec = 1; sec < SHARD_SECTORS; sec++) {
            if (!files.read(files.context, path, sec * SEGMENT_SECTOR_SIZE, sector,
                            sizeof sector)) {
                break;
            }
            for (uint32_t rec = 0; rec < BOOKMARKS_PER_SECTOR; rec++) {
                Bookmark bm;
                if (bookmark_record_decode(sector + rec * BOOKMARK_RECORD_BYTES, &bm) &&
                    count < capacity) {
                    entries[count++] = (LiveEntry){
                        .item_id = bm.item_id,
                        .slot = (uint32_t)shard * BOOKMARKS_PER_SHARD +
                                (sec - 1u) * BOOKMARKS_PER_SECTOR + rec,
                    };
                }
            }
        }
    }
    return count;
}

static uint32_t match_entry(LiveEntry *entries, uint32_t count, uint64_t item_id)
{
    uint32_t low = 0;
    uint32_t high = count;
    while (low < high) {
        uint32_t mid = low + (high - low) / 2;
        if (entries[mid].item_id < item_id) {
            low = mid + 1;
        } else {
            high = mid;
        }
    }
    if (low >= count || entries[low].item_id != item_id) {
        return BOOKMARK_NONE;
    }
    uint32_t slot = entries[low].slot & ~SLOT_MATCHED_BIT;
    entries[low].slot |= SLOT_MATCHED_BIT;
    return slot;
}

static ScanResult flush_table_sector(SegmentStore *store, uint8_t *sector, uint32_t *rows,
                                     uint32_t *sectors)
{
    if (*rows == 0) {
        return SCAN_OK;
    }
    for (uint32_t index = *rows; index < BOOKMARK_TABLE_ROWS_PER_SECTOR; index++) {
        put_u32(sector + index * 4u, BOOKMARK_NONE);
    }
    put_u32(sector + SECTOR_CRC_OFFSET, crc32_ieee(sector, SECTOR_CRC_OFFSET));
    SegmentResult res =
        segment_store_append(store, LIBRARY_STREAM_BOOKMARK_TABLE, sector, SEGMENT_SECTOR_SIZE);
    *rows = 0;
    (*sectors)++;
    if (res == SEGMENT_NO_SPACE || res == SEGMENT_FULL) {
        return SCAN_NO_ROOM;
    }
    return res == SEGMENT_OK ? SCAN_OK : SCAN_WRITE_FAILED;
}

static ScanResult put_table_slot(SegmentStore *store, uint8_t *sector, uint32_t *rows,
                                 uint32_t *sectors, uint32_t slot)
{
    put_u32(sector + (*rows) * 4u, slot);
    (*rows)++;
    return *rows == BOOKMARK_TABLE_ROWS_PER_SECTOR
               ? flush_table_sector(store, sector, rows, sectors)
               : SCAN_OK;
}

static void release_unmatched(SegmentFiles files, const LiveEntry *entries, uint32_t count)
{
    Bookmark empty = {.flags = 0};
    for (uint32_t index = 0; index < count; index++) {
        if ((entries[index].slot & SLOT_MATCHED_BIT) == 0) {
            (void)bookmark_write_slot(files, entries[index].slot, empty);
        }
    }
}

ScanResult bookmark_table_rebuild(SegmentStore *store, const Library *library, void *memory,
                                  uint32_t size)
{
    segment_store_start(store, LIBRARY_STREAM_BOOKMARK_TABLE, SEGMENT_POOL_LIBRARY);
    uint32_t ab_first = 0;
    uint32_t ab_count = 0;
    uint32_t pod_first = 0;
    uint32_t pod_count = 0;
    library_type_range(library, LIBRARY_ALBUMS, MEDIA_AUDIOBOOK, &ab_first, &ab_count);
    library_type_range(library, LIBRARY_TRACKS, MEDIA_PODCAST, &pod_first, &pod_count);
    uintptr_t address = (uintptr_t)memory;
    uint32_t skip = (uint32_t)((ALIGNMENT - address % ALIGNMENT) % ALIGNMENT);
    uint32_t capacity = size > skip ? (size - skip) / (uint32_t)sizeof(LiveEntry) : 0;
    LiveEntry *entries = capacity > 0 ? (LiveEntry *)((uint8_t *)memory + skip) : NULL;
    uint32_t live_count = entries != NULL ? collect_live(store->files, entries, capacity) : 0;
    sort_entries(entries, live_count);
    uint8_t sector[SEGMENT_SECTOR_SIZE];
    uint32_t rows = 0;
    uint32_t sectors = 0;
    ScanResult result = SCAN_OK;
    for (uint32_t index = 0; result == SCAN_OK && index < ab_count; index++) {
        uint64_t id = 0;
        uint32_t slot = library_audiobook_id(library, ab_first + index, &id)
                            ? match_entry(entries, live_count, id)
                            : BOOKMARK_NONE;
        result = put_table_slot(store, sector, &rows, &sectors, slot);
    }
    for (uint32_t index = 0; result == SCAN_OK && index < pod_count; index++) {
        uint64_t id = 0;
        uint32_t slot = library_track_id(library, pod_first + index, &id)
                            ? match_entry(entries, live_count, id)
                            : BOOKMARK_NONE;
        result = put_table_slot(store, sector, &rows, &sectors, slot);
    }
    if (result == SCAN_OK) {
        result = flush_table_sector(store, sector, &rows, &sectors);
    }
    if (result != SCAN_OK) {
        segment_store_start(store, LIBRARY_STREAM_BOOKMARK_TABLE, SEGMENT_POOL_LIBRARY);
        segment_store_set_region(store, LIBRARY_REGION_BOOKMARK_TABLE,
                                 (SegmentRegion){.stream = LIBRARY_STREAM_BOOKMARK_TABLE});
        return result;
    }
    segment_store_set_region(store, LIBRARY_REGION_BOOKMARK_TABLE,
                             (SegmentRegion){.stream = LIBRARY_STREAM_BOOKMARK_TABLE,
                                             .offset = 0,
                                             .length = sectors * SEGMENT_SECTOR_SIZE});
    release_unmatched(store->files, entries, live_count);
    return SCAN_OK;
}
