#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "library/bookmarks.h"
#include "library/library.h"
#include "library/library_browse.h"
#include "library/segment_store.h"
#include "playback/spoken.h"
#include "player.h"

enum {
    SPOKEN_PUT_INTERVAL_MS = 5000,
    SPOKEN_SAVE_INTERVAL_MS = 30000
};

typedef struct SpokenFollow {
    bool known;
    bool active;
    bool embedded;
    uint32_t track;
    uint32_t row;
    uint32_t slot;
    uint32_t duration_ms;
    Bookmark bookmark;
} SpokenFollow;

typedef struct SpokenStore {
    const Library *library;
    SegmentStore *segments;
    SpokenFollow follow;
    PlayerState last_state;
    bool dirty;
    uint32_t last_put_ms;
    uint32_t last_save_ms;
} SpokenStore;

typedef struct SpokenRow {
    SpokenKind shelf;
    BrowseItem item;
    char *detail;
    size_t capacity;
} SpokenRow;

void spoken_store_load(SpokenStore *store, const Library *library, SegmentStore *segments);
void spoken_store_follow(SpokenStore *store, PlayerStatus status, uint32_t now_ms);
void spoken_store_flush(SpokenStore *store, PlayerStatus status, uint32_t now_ms);
PlayerResume spoken_store_resume(SpokenStore *store);
bool spoken_store_track(const SpokenStore *store, uint32_t track, Bookmark *bookmark);
bool spoken_store_book(const SpokenStore *store, uint32_t album, Bookmark *bookmark);
uint32_t spoken_store_resume_chapter(const SpokenStore *store, uint32_t album);
bool spoken_store_describe(const SpokenStore *store, SpokenRow row);
