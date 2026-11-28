#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "library/byte_source.h"

typedef enum MediaType {
    MEDIA_MUSIC = 0,
    MEDIA_AUDIOBOOK = 1,
    MEDIA_PODCAST = 2,
    MEDIA_TYPE_COUNT = 3
} MediaType;

typedef enum LibrarySection {
    LIBRARY_TRACKS = 0,
    LIBRARY_ALBUMS = 1,
    LIBRARY_ARTISTS = 2,
    LIBRARY_ALBUM_ARTISTS = 3,
    LIBRARY_GENRES = 4,
    LIBRARY_TITLE_ORDER = 5,
    LIBRARY_PLAYLISTS = 6,
    LIBRARY_LINKS = 7,
    LIBRARY_STRINGS = 8,
    LIBRARY_PATH_IDS = 9,
    LIBRARY_ALBUM_KEYS = 10,
    LIBRARY_ALBUM_RANKS = 11
} LibrarySection;

enum {
    LIBRARY_SECTION_COUNT = LIBRARY_ALBUM_RANKS + 1,
    LIBRARY_VERSION = 1,
    LIBRARY_HEADER_SIZE = 512,
    LIBRARY_ID_SIZE = 12
};

#define LIBRARY_NONE UINT32_C(0xFFFFFFFF)

typedef enum LibraryStatus {
    LIBRARY_OK,
    LIBRARY_UNREADABLE,
    LIBRARY_BAD_MAGIC,
    LIBRARY_BAD_VERSION,
    LIBRARY_BAD_LAYOUT
} LibraryStatus;

typedef struct LibrarySectionInfo {
    uint32_t offset;
    uint32_t count;
    uint16_t record_size;
    uint32_t counts[MEDIA_TYPE_COUNT];
} LibrarySectionInfo;

typedef struct Library {
    ByteSource source;
    LibrarySectionInfo sections[LIBRARY_SECTION_COUNT];
    uint32_t generation;
} Library;

typedef struct LibraryTrack {
    uint32_t title;
    uint32_t path;
    uint32_t album;
    uint32_t artist;
    uint32_t genre;
    uint32_t duration_ms;
    uint8_t disc;
    uint8_t number;
    uint8_t type;
    uint8_t chapters;
} LibraryTrack;

typedef struct LibraryAlbum {
    uint32_t title;
    uint32_t album_artist;
    uint32_t genre;
    uint32_t first_track;
    uint32_t track_count;
    uint16_t year;
    uint8_t type;
} LibraryAlbum;

typedef struct LibraryGroup {
    uint32_t name;
    uint32_t first_link;
    uint32_t link_count;
} LibraryGroup;

LibraryStatus library_open(Library *library, ByteSource source, uint32_t size);
uint32_t library_count(const Library *library, LibrarySection section);
uint32_t library_type_count(const Library *library, LibrarySection section, MediaType type);
void library_type_range(const Library *library, LibrarySection section, MediaType type,
                        uint32_t *first, uint32_t *count);
uint32_t library_music_count(const Library *library, LibrarySection section);
bool library_read_track(const Library *library, uint32_t index, LibraryTrack *track);
bool library_read_album(const Library *library, uint32_t index, LibraryAlbum *album);
bool library_read_group(const Library *library, LibrarySection section, uint32_t index,
                        LibraryGroup *group);
bool library_read_index(const Library *library, LibrarySection section, uint32_t position,
                        uint32_t *value);
bool library_read_string(const Library *library, uint32_t offset, char *buffer, size_t capacity);
uint64_t library_album_key(const Library *library, uint32_t album_index);
bool library_album_rank(const Library *library, uint32_t album, uint32_t *rank);
bool library_find_album(const Library *library, uint64_t key, uint32_t *album);
bool library_album_key_at(const Library *library, uint32_t position, uint64_t *key,
                          uint32_t *album);
uint64_t library_path_id(uint64_t hash, const char *bytes, uint32_t length);
bool library_track_id(const Library *library, uint32_t track, uint64_t *id);
bool library_find_track(const Library *library, uint64_t id, uint32_t *track);
bool library_audiobook_id(const Library *library, uint32_t album_index, uint64_t *id);
