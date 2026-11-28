#include "fixture_library.h"

#include "core/crc32.h"
#include "library/covers.h"
#include "library/store_layout.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t fixture_data[FIXTURE_CAPACITY];
static uint32_t fixture_size;

static uint32_t load_fixture(const char *path, uint8_t *buffer, size_t capacity)
{
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        fprintf(stderr, "missing fixture %s\n", path);
        exit(1);
    }
    uint32_t size = (uint32_t)fread(buffer, 1, capacity, file);
    fclose(file);
    return size;
}

const uint8_t *fixture_bytes(uint32_t *size)
{
    if (fixture_size == 0) {
        fixture_size =
            load_fixture(RIPPL_FIXTURE_DIR "/small_library.db", fixture_data, sizeof fixture_data);
    }
    *size = fixture_size;
    return fixture_data;
}

Library *fixture_library_open(FixtureLibrary *fixture)
{
    uint32_t size = 0;
    const uint8_t *bytes = fixture_bytes(&size);
    memcpy(fixture->bytes, bytes, size);
    fixture->size = size;
    fixture->memory = (MemorySource){.bytes = fixture->bytes, .size = size};
    library_open(&fixture->library, memory_source(&fixture->memory), size);
    return &fixture->library;
}

static uint16_t fixture_color(uint32_t album)
{
    return album == FIXTURE_RED_ALBUM    ? FIXTURE_RED
           : album == FIXTURE_BLUE_ALBUM ? FIXTURE_BLUE
                                         : 0;
}

static void put_u32(uint8_t *bytes, uint32_t value)
{
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8);
    bytes[2] = (uint8_t)(value >> 16);
    bytes[3] = (uint8_t)(value >> 24);
}

static bool append_cover(SegmentStore *store, uint32_t slot, uint16_t color)
{
    static uint8_t header[COVER_HEADER_BYTES];
    static uint8_t record[COVER_RECORD_BYTES];
    if (slot % COVERS_PER_SEGMENT == 0) {
        memset(header, 0, sizeof header);
        header[0] = 'R';
        header[1] = 'P';
        header[2] = 'C';
        header[3] = 'V';
        header[4] = 1;
        put_u32(header + COVER_HEADER_BYTES - 4, crc32_ieee(header, COVER_HEADER_BYTES - 4));
        if (segment_store_append(store, LIBRARY_STREAM_COVERS_A, header, sizeof header) !=
            SEGMENT_OK) {
            return false;
        }
    }
    memset(record, 0, sizeof record);
    uint32_t pixel_bytes = COVER_FULL_BYTES + COVER_HALF_BYTES;
    for (uint32_t index = 0; index < pixel_bytes; index += 2) {
        record[index] = (uint8_t)color;
        record[index + 1] = (uint8_t)(color >> 8);
    }
    return segment_store_append(store, LIBRARY_STREAM_COVERS_A, record, sizeof record) ==
           SEGMENT_OK;
}

static bool write_table(SegmentStore *store, const uint32_t *slots, uint32_t albums)
{
    uint32_t sectors = covers_table_sectors(albums);
    uint8_t sector[ALBUM_TABLE_SECTOR_BYTES];
    for (uint32_t index = 0; index < sectors; index++) {
        memset(sector, 0, sizeof sector);
        for (uint32_t row = 0; row < ALBUM_TABLE_ROWS_PER_SECTOR; row++) {
            uint32_t rank = index * ALBUM_TABLE_ROWS_PER_SECTOR + row;
            uint32_t slot = rank < albums ? slots[rank] : COVER_NONE;
            put_u32(sector + row * ALBUM_TABLE_ROW_BYTES, slot);
            put_u32(sector + row * ALBUM_TABLE_ROW_BYTES + 4, slot != COVER_NONE ? 1u : 0u);
        }
        put_u32(sector + ALBUM_TABLE_SECTOR_BYTES - 4,
                crc32_ieee(sector, ALBUM_TABLE_SECTOR_BYTES - 4));
        if (segment_store_append(store, LIBRARY_STREAM_ALBUM_TABLE, sector, sizeof sector) !=
            SEGMENT_OK) {
            return false;
        }
    }
    segment_store_set_region(store, LIBRARY_REGION_ALBUM_TABLE,
                             (SegmentRegion){.stream = LIBRARY_STREAM_ALBUM_TABLE,
                                             .offset = 0,
                                             .length = sectors * ALBUM_TABLE_SECTOR_BYTES});
    return true;
}

bool fixture_covers_none(SegmentStore *store, uint32_t albums)
{
    uint32_t *rows = malloc((albums > 0 ? albums : 1) * sizeof(uint32_t));
    if (rows == NULL) {
        return false;
    }
    for (uint32_t rank = 0; rank < albums; rank++) {
        rows[rank] = COVER_NONE;
    }
    segment_store_begin(store);
    segment_store_start(store, LIBRARY_STREAM_ALBUM_TABLE, SEGMENT_POOL_LIBRARY);
    segment_store_start(store, LIBRARY_STREAM_COVERS_A, SEGMENT_POOL_COVERS);
    bool ok = write_table(store, rows, albums);
    free(rows);
    segment_store_set_value(store, LIBRARY_VALUE_COVERS, LIBRARY_STREAM_COVERS_A);
    segment_store_set_value(store, LIBRARY_VALUE_COVER_SLOTS, 0);
    return ok && segment_store_commit(store) == SEGMENT_OK;
}

bool fixture_covers_write(SegmentStore *store, const Library *library)
{
    uint32_t albums = library_count(library, LIBRARY_ALBUMS);
    uint32_t *rows = malloc((albums > 0 ? albums : 1) * sizeof(uint32_t));
    if (rows == NULL) {
        return false;
    }
    uint32_t slots = 0;
    segment_store_begin(store);
    segment_store_start(store, LIBRARY_STREAM_ALBUM_TABLE, SEGMENT_POOL_LIBRARY);
    segment_store_start(store, LIBRARY_STREAM_COVERS_A, SEGMENT_POOL_COVERS);
    bool ok = true;
    for (uint32_t rank = 0; ok && rank < albums; rank++) {
        uint32_t album = 0;
        uint32_t found = 0;
        while (album < albums && (!library_album_rank(library, album, &found) || found != rank)) {
            album++;
        }
        uint16_t color = fixture_color(album);
        if (color == 0) {
            rows[rank] = COVER_NONE;
        } else {
            ok = append_cover(store, slots, color);
            rows[rank] = slots++;
        }
    }
    ok = ok && write_table(store, rows, albums);
    free(rows);
    segment_store_set_value(store, LIBRARY_VALUE_COVERS, LIBRARY_STREAM_COVERS_A);
    segment_store_set_value(store, LIBRARY_VALUE_COVER_SLOTS, slots);
    return ok && segment_store_commit(store) == SEGMENT_OK;
}
