#include "library/library.h"
#include "core/bytes.h"

#include "core/crc32.h"
#include "core/hash.h"
#include "core/utf8.h"

enum {
    VERSION_FIELD = 4,
    FLAGS_FIELD = 5,
    SECTION_COUNT_FIELD = 6,
    SECTION_TABLE = 8,
    SECTION_ENTRY_SIZE = 24,
    CRC_FIELD = LIBRARY_HEADER_SIZE - 4,
    TRACK_SIZE = 28,
    ALBUM_SIZE = 24,
    GROUP_SIZE = 12,
    INDEX_SIZE = 4,
    STRING_SIZE = 1,
    MAX_RECORD = TRACK_SIZE,
    BITS_PER_BYTE = 8,
    STRING_PIECE = 32,
    TEXT_CHUNK = 32,
    KEY_SEPARATOR = 0x1F
};

#define LIBRARY_MAGIC UINT32_C(0x424C5052)

static const uint16_t RECORD_SIZES[LIBRARY_SECTION_COUNT] = {
    [LIBRARY_TRACKS] = TRACK_SIZE,          [LIBRARY_ALBUMS] = ALBUM_SIZE,
    [LIBRARY_ARTISTS] = GROUP_SIZE,         [LIBRARY_ALBUM_ARTISTS] = GROUP_SIZE,
    [LIBRARY_GENRES] = GROUP_SIZE,          [LIBRARY_TITLE_ORDER] = INDEX_SIZE,
    [LIBRARY_PLAYLISTS] = GROUP_SIZE,       [LIBRARY_LINKS] = INDEX_SIZE,
    [LIBRARY_STRINGS] = STRING_SIZE,        [LIBRARY_PATH_IDS] = LIBRARY_ID_SIZE,
    [LIBRARY_ALBUM_KEYS] = LIBRARY_ID_SIZE, [LIBRARY_ALBUM_RANKS] = INDEX_SIZE,
};

static bool read_source(const Library *library, uint32_t offset, void *buffer, uint32_t length)
{
    return library->source.read(library->source.context, offset, buffer, length);
}

static bool is_typed_section(int section)
{
    return section >= LIBRARY_TRACKS && section <= LIBRARY_TITLE_ORDER;
}

static LibrarySectionInfo decode_section(const uint8_t *header, int section)
{
    uint32_t entry = (uint32_t)SECTION_TABLE + (uint32_t)section * SECTION_ENTRY_SIZE;
    return (LibrarySectionInfo){
        .offset = bytes_get32_at(header, entry),
        .count = bytes_get32_at(header, entry + 4),
        .record_size = bytes_get16_at(header, entry + 8),
        .counts = {bytes_get32_at(header, entry + 12), bytes_get32_at(header, entry + 16),
                   bytes_get32_at(header, entry + 20)},
    };
}

static bool section_fits(LibrarySectionInfo section, uint16_t expected_size, uint32_t size)
{
    uint64_t end = (uint64_t)section.offset + (uint64_t)section.count * section.record_size;
    return section.record_size == expected_size && section.offset >= LIBRARY_HEADER_SIZE &&
           end <= size;
}

static LibraryStatus decode_header(Library *library, const uint8_t *header, uint32_t size)
{
    if (bytes_get32_at(header, 0) != LIBRARY_MAGIC) {
        return LIBRARY_BAD_MAGIC;
    }
    if (header[VERSION_FIELD] != LIBRARY_VERSION) {
        return LIBRARY_BAD_VERSION;
    }
    if (header[FLAGS_FIELD] != 0 ||
        bytes_get16_at(header, SECTION_COUNT_FIELD) != LIBRARY_SECTION_COUNT ||
        bytes_get32_at(header, CRC_FIELD) != crc32_ieee(header, CRC_FIELD)) {
        return LIBRARY_BAD_LAYOUT;
    }
    for (int section = 0; section < LIBRARY_SECTION_COUNT; section++) {
        LibrarySectionInfo info = decode_section(header, section);
        if (!section_fits(info, RECORD_SIZES[section], size)) {
            return LIBRARY_BAD_LAYOUT;
        }
        if (is_typed_section(section)) {
            uint64_t sum = (uint64_t)info.counts[MEDIA_MUSIC] + info.counts[MEDIA_AUDIOBOOK] +
                           info.counts[MEDIA_PODCAST];
            if (sum != info.count) {
                return LIBRARY_BAD_LAYOUT;
            }
        }
        library->sections[section] = info;
    }
    if (library->sections[LIBRARY_PATH_IDS].count != library->sections[LIBRARY_TRACKS].count ||
        library->sections[LIBRARY_ALBUM_KEYS].count != library->sections[LIBRARY_ALBUMS].count ||
        library->sections[LIBRARY_ALBUM_RANKS].count != library->sections[LIBRARY_ALBUMS].count) {
        return LIBRARY_BAD_LAYOUT;
    }
    return LIBRARY_OK;
}

static bool read_record(const Library *library, LibrarySection section, uint32_t index,
                        uint8_t *record)
{
    LibrarySectionInfo info = library->sections[section];
    if (index >= info.count) {
        return false;
    }
    return read_source(library, info.offset + index * info.record_size, record, info.record_size);
}

static bool is_group_section(LibrarySection section)
{
    return section == LIBRARY_ARTISTS || section == LIBRARY_ALBUM_ARTISTS ||
           section == LIBRARY_GENRES || section == LIBRARY_PLAYLISTS;
}

static bool is_index_section(LibrarySection section)
{
    return section == LIBRARY_TITLE_ORDER || section == LIBRARY_LINKS;
}

static bool range_fits(const Library *library, LibrarySection section, uint32_t first,
                       uint64_t count)
{
    uint32_t available = library->sections[section].count;
    return first <= available && count <= available - first;
}

static void clear(Library *library, ByteSource source)
{
    *library = (Library){.source = source};
}

LibraryStatus library_open(Library *library, ByteSource source, uint32_t size)
{
    clear(library, source);
    uint8_t header[LIBRARY_HEADER_SIZE];
    if (size < LIBRARY_HEADER_SIZE || !read_source(library, 0, header, sizeof header)) {
        return LIBRARY_UNREADABLE;
    }
    LibraryStatus status = decode_header(library, header, size);
    if (status != LIBRARY_OK) {
        clear(library, source);
    }
    return status;
}

uint32_t library_count(const Library *library, LibrarySection section)
{
    return library->sections[section].count;
}

uint32_t library_type_count(const Library *library, LibrarySection section, MediaType type)
{
    if (!is_typed_section((int)section) || type >= MEDIA_TYPE_COUNT) {
        return type == MEDIA_MUSIC ? library->sections[section].count : 0;
    }
    return library->sections[section].counts[type];
}

void library_type_range(const Library *library, LibrarySection section, MediaType type,
                        uint32_t *first, uint32_t *count)
{
    *first = 0;
    *count = 0;
    if (!is_typed_section((int)section) || type >= MEDIA_TYPE_COUNT) {
        return;
    }
    uint32_t start = 0;
    for (int current = 0; current < (int)type; current++) {
        start += library->sections[section].counts[current];
    }
    *first = start;
    *count = library->sections[section].counts[type];
}

uint32_t library_music_count(const Library *library, LibrarySection section)
{
    return library_type_count(library, section, MEDIA_MUSIC);
}

bool library_read_track(const Library *library, uint32_t index, LibraryTrack *track)
{
    uint8_t record[TRACK_SIZE];
    if (!read_record(library, LIBRARY_TRACKS, index, record)) {
        return false;
    }
    *track = (LibraryTrack){
        .title = bytes_get32_at(record, 0),
        .path = bytes_get32_at(record, 4),
        .album = bytes_get32_at(record, 8),
        .artist = bytes_get32_at(record, 12),
        .genre = bytes_get32_at(record, 16),
        .duration_ms = bytes_get32_at(record, 20),
        .disc = record[24],
        .number = record[25],
        .type = record[26],
        .chapters = record[27],
    };
    return track->type < MEDIA_TYPE_COUNT;
}

bool library_read_album(const Library *library, uint32_t index, LibraryAlbum *album)
{
    uint8_t record[ALBUM_SIZE];
    if (!read_record(library, LIBRARY_ALBUMS, index, record)) {
        return false;
    }
    *album = (LibraryAlbum){
        .title = bytes_get32_at(record, 0),
        .album_artist = bytes_get32_at(record, 4),
        .genre = bytes_get32_at(record, 8),
        .first_track = bytes_get32_at(record, 12),
        .track_count = bytes_get32_at(record, 16),
        .year = bytes_get16_at(record, 20),
        .type = record[22],
    };
    return album->type < MEDIA_TYPE_COUNT &&
           range_fits(library, LIBRARY_TRACKS, album->first_track, album->track_count);
}

bool library_read_group(const Library *library, LibrarySection section, uint32_t index,
                        LibraryGroup *group)
{
    uint8_t record[GROUP_SIZE];
    if (!is_group_section(section) || !read_record(library, section, index, record)) {
        return false;
    }
    *group = (LibraryGroup){
        .name = bytes_get32_at(record, 0),
        .first_link = bytes_get32_at(record, 4),
        .link_count = bytes_get32_at(record, 8),
    };
    return range_fits(library, LIBRARY_LINKS, group->first_link, group->link_count);
}

bool library_read_index(const Library *library, LibrarySection section, uint32_t position,
                        uint32_t *value)
{
    uint8_t record[INDEX_SIZE];
    if (!is_index_section(section) || !read_record(library, section, position, record)) {
        return false;
    }
    *value = bytes_get32_at(record, 0);
    return true;
}

static size_t terminated_length(const char *buffer, uint32_t length)
{
    for (uint32_t index = 0; index < length; index++) {
        if (buffer[index] == '\0') {
            return index;
        }
    }
    return utf8_complete_length(buffer, length);
}

static bool has_end(const char *text, uint32_t length)
{
    for (uint32_t index = 0; index < length; index++) {
        if (text[index] == '\0') {
            return true;
        }
    }
    return false;
}

static bool read_until_end(const Library *library, uint32_t start, char *buffer, uint32_t *wanted)
{
    for (uint32_t done = 0; done < *wanted; done += STRING_PIECE) {
        uint32_t piece = *wanted - done < STRING_PIECE ? *wanted - done : STRING_PIECE;
        if (!read_source(library, start + done, buffer + done, piece)) {
            return false;
        }
        if (has_end(buffer + done, piece)) {
            *wanted = done + piece;
            return true;
        }
    }
    return true;
}

bool library_read_string(const Library *library, uint32_t offset, char *buffer, size_t capacity)
{
    LibrarySectionInfo strings = library->sections[LIBRARY_STRINGS];
    if (capacity == 0) {
        return false;
    }
    buffer[0] = '\0';
    if (offset >= strings.count) {
        return false;
    }
    uint32_t available = strings.count - offset;
    uint32_t wanted = capacity - 1 < available ? (uint32_t)(capacity - 1) : available;
    if (!read_until_end(library, strings.offset + offset, buffer, &wanted)) {
        buffer[0] = '\0';
        return false;
    }
    buffer[terminated_length(buffer, wanted)] = '\0';
    return true;
}

uint64_t library_path_id(uint64_t hash, const char *bytes, uint32_t length)
{
    for (uint32_t index = 0; index < length; index++) {
        uint8_t byte = (uint8_t)bytes[index];
        byte = byte >= 'A' && byte <= 'Z' ? (uint8_t)(byte - 'A' + 'a') : byte;
        hash = hash64_update(hash, &byte, 1);
    }
    return hash;
}

static bool hash_text(const Library *library, uint64_t *hash, uint32_t offset, bool folded)
{
    LibrarySectionInfo strings = library->sections[LIBRARY_STRINGS];
    char text[TEXT_CHUNK];
    if (offset >= strings.count) {
        return false;
    }
    for (uint32_t done = 0; offset + done < strings.count; done += TEXT_CHUNK) {
        uint32_t left = strings.count - offset - done;
        uint32_t wanted = left < TEXT_CHUNK ? left : TEXT_CHUNK;
        if (!read_source(library, strings.offset + offset + done, text, wanted)) {
            return false;
        }
        uint32_t length = 0;
        while (length < wanted && text[length] != '\0') {
            length++;
        }
        *hash = folded ? library_path_id(*hash, text, length) : hash64_update(*hash, text, length);
        if (length < wanted) {
            break;
        }
    }
    return true;
}

uint64_t library_album_key(const Library *library, uint32_t album_index)
{
    LibraryAlbum album;
    LibraryGroup artist;
    uint8_t separator = KEY_SEPARATOR;
    uint64_t hash = HASH64_START;
    if (!library_read_album(library, album_index, &album) ||
        !library_read_group(library, LIBRARY_ALBUM_ARTISTS, album.album_artist, &artist) ||
        !hash_text(library, &hash, artist.name, false)) {
        return 0;
    }
    hash = hash64_update(hash, &separator, sizeof separator);
    return hash_text(library, &hash, album.title, false) ? hash : 0;
}

bool library_album_key_at(const Library *library, uint32_t position, uint64_t *key, uint32_t *album)
{
    uint8_t bytes[LIBRARY_ID_SIZE];
    LibrarySectionInfo info = library->sections[LIBRARY_ALBUM_KEYS];
    if (position >= info.count ||
        !read_source(library, info.offset + position * LIBRARY_ID_SIZE, bytes, sizeof bytes)) {
        return false;
    }
    *key = (uint64_t)bytes_get32_at(bytes, 4) << 32 | bytes_get32_at(bytes, 0);
    *album = bytes_get32_at(bytes, 8);
    return *album < library->sections[LIBRARY_ALBUMS].count;
}

bool library_album_rank(const Library *library, uint32_t album, uint32_t *rank)
{
    uint8_t bytes[INDEX_SIZE];
    LibrarySectionInfo info = library->sections[LIBRARY_ALBUM_RANKS];
    if (album >= info.count ||
        !read_source(library, info.offset + album * INDEX_SIZE, bytes, sizeof bytes)) {
        return false;
    }
    *rank = bytes_get32_at(bytes, 0);
    return *rank < library->sections[LIBRARY_ALBUM_KEYS].count;
}

bool library_find_album(const Library *library, uint64_t key, uint32_t *album)
{
    uint32_t low = 0;
    uint32_t high = library->sections[LIBRARY_ALBUM_KEYS].count;
    while (low < high) {
        uint32_t middle = low + (high - low) / 2;
        uint64_t found = 0;
        if (!library_album_key_at(library, middle, &found, album)) {
            return false;
        }
        if (found < key) {
            low = middle + 1;
        } else {
            high = middle;
        }
    }
    uint64_t found = 0;
    return library_album_key_at(library, low, &found, album) && found == key;
}

bool library_track_id(const Library *library, uint32_t track, uint64_t *id)
{
    LibraryTrack record;
    *id = HASH64_START;
    return library_read_track(library, track, &record) && hash_text(library, id, record.path, true);
}

static bool read_id(const Library *library, uint32_t row, uint64_t *id, uint32_t *track)
{
    uint8_t bytes[LIBRARY_ID_SIZE];
    LibrarySectionInfo info = library->sections[LIBRARY_PATH_IDS];
    if (!read_source(library, info.offset + row * LIBRARY_ID_SIZE, bytes, sizeof bytes)) {
        return false;
    }
    *id = (uint64_t)bytes_get32_at(bytes, 4) << 32 | bytes_get32_at(bytes, 0);
    *track = bytes_get32_at(bytes, 8);
    return true;
}

bool library_find_track(const Library *library, uint64_t id, uint32_t *track)
{
    LibrarySectionInfo info = library->sections[LIBRARY_PATH_IDS];
    uint32_t low = 0;
    uint32_t high = info.count;
    while (low < high) {
        uint32_t middle = low + (high - low) / 2;
        uint64_t value = 0;
        uint32_t found = 0;
        if (!read_id(library, middle, &value, &found)) {
            return false;
        }
        if (value < id) {
            low = middle + 1;
        } else {
            high = middle;
        }
    }
    uint64_t value = 0;
    return low < info.count && read_id(library, low, &value, track) && value == id &&
           *track < library->sections[LIBRARY_TRACKS].count;
}

bool library_audiobook_id(const Library *library, uint32_t album_index, uint64_t *id)
{
    LibraryAlbum album;
    LibraryTrack track;
    if (!library_read_album(library, album_index, &album) || album.track_count == 0 ||
        !library_read_track(library, album.first_track, &track)) {
        return false;
    }
    LibrarySectionInfo strings = library->sections[LIBRARY_STRINGS];
    if (track.path >= strings.count) {
        return false;
    }
    char chunk[TEXT_CHUNK];
    uint64_t hash = HASH64_START;
    uint32_t slashes = 0;
    for (uint32_t done = 0; track.path + done < strings.count; done += TEXT_CHUNK) {
        uint32_t left = strings.count - track.path - done;
        uint32_t wanted = left < TEXT_CHUNK ? left : TEXT_CHUNK;
        if (!read_source(library, strings.offset + track.path + done, chunk, wanted)) {
            return false;
        }
        uint32_t length = 0;
        bool stop = false;
        while (length < wanted && chunk[length] != '\0') {
            if (chunk[length] == '/') {
                slashes++;
                if (slashes == 2) {
                    stop = true;
                    break;
                }
            }
            length++;
        }
        hash = library_path_id(hash, chunk, length);
        if (stop || length < wanted) {
            break;
        }
    }
    *id = hash;
    return true;
}
