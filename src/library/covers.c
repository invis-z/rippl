#include "library/covers.h"

#include <stddef.h>

#include "core/bytes.h"
#include "library/store_layout.h"

static void init_empty_sector(uint8_t *sector)
{
    for (uint32_t index = 0; index < ALBUM_TABLE_SECTOR_BYTES; index++) {
        sector[index] = 0;
    }
    for (uint32_t row = 0; row < ALBUM_TABLE_ROWS_PER_SECTOR; row++) {
        bytes_put32(sector + row * ALBUM_TABLE_ROW_BYTES, COVER_NONE);
    }
}

static bool load_sector(Covers *covers, uint32_t sector_index)
{
    if (covers->cache_valid && covers->cached_sector == sector_index) {
        return true;
    }
    if (!segment_store_read_sector(covers->store, LIBRARY_STREAM_ALBUM_TABLE, sector_index,
                                   covers->sector)) {
        init_empty_sector(covers->sector);
        covers->cache_valid = false;
        covers->cached_sector = UINT32_MAX;
        return false;
    }
    covers->cached_sector = sector_index;
    covers->cache_valid = true;
    return true;
}

uint32_t covers_offset(uint32_t slot)
{
    return slot / COVERS_PER_SEGMENT * SEGMENT_COVERS_SIZE + COVER_HEADER_BYTES +
           slot % COVERS_PER_SEGMENT * COVER_RECORD_BYTES;
}

uint32_t covers_table_sectors(uint32_t albums)
{
    return albums == 0 ? 0
                       : (albums + ALBUM_TABLE_ROWS_PER_SECTOR - 1u) / ALBUM_TABLE_ROWS_PER_SECTOR;
}

bool covers_open(Covers *covers, SegmentStore *store, uint32_t album_count)
{
    SegmentRegion region = segment_store_region(store, LIBRARY_REGION_ALBUM_TABLE);
    uint32_t stream = segment_store_value(store, LIBRARY_VALUE_COVERS);
    *covers = (Covers){.store = store,
                       .stream = (uint8_t)stream,
                       .albums = 0,
                       .slots = 0,
                       .revision = 0,
                       .cached_sector = UINT32_MAX,
                       .cache_valid = false};
    if (region.stream != LIBRARY_STREAM_ALBUM_TABLE || region.offset != 0 ||
        region.length % ALBUM_TABLE_SECTOR_BYTES != 0 ||
        (stream != LIBRARY_STREAM_COVERS_A && stream != LIBRARY_STREAM_COVERS_B)) {
        return false;
    }
    uint32_t max_rows = (region.length / ALBUM_TABLE_SECTOR_BYTES) * ALBUM_TABLE_ROWS_PER_SECTOR;
    covers->albums = album_count > 0 && album_count <= max_rows ? album_count : max_rows;
    covers->slots = segment_store_value(store, LIBRARY_VALUE_COVER_SLOTS);
    return covers->albums > 0;
}

static bool read_row(Covers *covers, uint32_t rank, uint32_t *slot_and_fav)
{
    if (covers->store == NULL || rank >= covers->albums) {
        return false;
    }
    uint32_t sector_index = rank / ALBUM_TABLE_ROWS_PER_SECTOR;
    uint32_t row = rank % ALBUM_TABLE_ROWS_PER_SECTOR;
    if (!load_sector(covers, sector_index)) {
        return false;
    }
    *slot_and_fav = bytes_get32(covers->sector + row * ALBUM_TABLE_ROW_BYTES);
    return true;
}

bool covers_slot(Covers *covers, uint32_t rank, uint32_t *slot)
{
    uint32_t slot_and_fav = 0;
    if (!read_row(covers, rank, &slot_and_fav)) {
        return false;
    }
    *slot = slot_and_fav & ALBUM_TABLE_SLOT_MASK;
    return *slot < covers->slots;
}

bool covers_read(Covers *covers, uint32_t rank, CoverSize size, uint16_t *pixels)
{
    uint32_t slot = 0;
    if (!covers_slot(covers, rank, &slot)) {
        return false;
    }
    bool full = size == COVER_FULL;
    uint32_t offset = covers_offset(slot) + (full ? 0 : COVER_FULL_BYTES);
    uint32_t length = full ? COVER_FULL_BYTES : COVER_HALF_BYTES;
    if (!segment_store_read(covers->store, covers->stream, offset, pixels, length)) {
        return false;
    }
#if __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
    uint8_t *bytes = (uint8_t *)pixels;
    for (uint32_t index = 0; index < length / 2; index++) {
        pixels[index] = (uint16_t)(bytes[index * 2] | bytes[index * 2 + 1] << 8);
    }
#endif
    return true;
}

bool covers_is_favorite(Covers *covers, uint32_t rank)
{
    uint32_t slot_and_fav = 0;
    return read_row(covers, rank, &slot_and_fav) && (slot_and_fav & ALBUM_TABLE_FAV_BIT) != 0;
}

bool covers_toggle_favorite(Covers *covers, uint32_t rank, bool *favorite)
{
    if (covers->store == NULL || rank >= covers->albums) {
        return false;
    }
    uint32_t sector_index = rank / ALBUM_TABLE_ROWS_PER_SECTOR;
    uint32_t row = rank % ALBUM_TABLE_ROWS_PER_SECTOR;
    if (!load_sector(covers, sector_index)) {
        init_empty_sector(covers->sector);
    }
    uint8_t *entry = covers->sector + row * ALBUM_TABLE_ROW_BYTES;
    uint32_t value = bytes_get32(entry) ^ ALBUM_TABLE_FAV_BIT;
    bytes_put32(entry, value);
    bytes_put32(covers->sector + ALBUM_TABLE_ROWS_PER_SECTOR * ALBUM_TABLE_ROW_BYTES, 0);
    if (!segment_store_write_sector(covers->store, LIBRARY_STREAM_ALBUM_TABLE, sector_index,
                                    covers->sector)) {
        covers->cache_valid = false;
        covers->cached_sector = UINT32_MAX;
        return false;
    }
    covers->cached_sector = sector_index;
    covers->cache_valid = true;
    covers->revision++;
    if (favorite != NULL) {
        *favorite = (value & ALBUM_TABLE_FAV_BIT) != 0;
    }
    return true;
}

bool covers_album_is_favorite(Covers *covers, const Library *library, uint32_t album)
{
    uint32_t rank = 0;
    return covers != NULL && library != NULL && library_album_rank(library, album, &rank) &&
           covers_is_favorite(covers, rank);
}

bool covers_toggle_album_favorite(Covers *covers, const Library *library, uint32_t album,
                                  bool *favorite)
{
    uint32_t rank = 0;
    return covers != NULL && library != NULL && library_album_rank(library, album, &rank) &&
           covers_toggle_favorite(covers, rank, favorite);
}

uint32_t covers_favorite_count(Covers *covers, const Library *library)
{
    uint32_t total = 0;
    covers_favorite_page(covers, library, 0, NULL, 0, &total);
    return total;
}

static void insert_sorted(uint32_t *albums, uint32_t *count, uint32_t capacity, uint32_t album)
{
    if (capacity == 0) {
        return;
    }
    if (*count == capacity && album >= albums[capacity - 1]) {
        return;
    }
    uint32_t limit = *count < capacity ? *count : capacity - 1;
    uint32_t pos = limit;
    while (pos > 0 && albums[pos - 1] > album) {
        albums[pos] = albums[pos - 1];
        pos--;
    }
    albums[pos] = album;
    if (*count < capacity) {
        (*count)++;
    }
}

uint32_t covers_favorite_page(Covers *covers, const Library *library, uint32_t min_album,
                              uint32_t *albums, uint32_t capacity, uint32_t *total)
{
    uint32_t found = 0;
    uint32_t all = 0;
    if (covers == NULL || library == NULL || covers->store == NULL) {
        if (total != NULL) {
            *total = 0;
        }
        return 0;
    }
    uint32_t limit = library_count(library, LIBRARY_ALBUMS);
    uint32_t music_albums = library_music_count(library, LIBRARY_ALBUMS);
    if (limit > covers->albums) {
        limit = covers->albums;
    }
    for (uint32_t rank = 0; rank < limit; rank++) {
        if (!covers_is_favorite(covers, rank)) {
            continue;
        }
        uint64_t key = 0;
        uint32_t album = 0;
        if (!library_album_key_at(library, rank, &key, &album) || album >= music_albums) {
            continue;
        }
        all++;
        if (album >= min_album) {
            insert_sorted(albums, &found, capacity, album);
        }
    }
    if (total != NULL) {
        *total = all;
    }
    return found;
}
