#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "gfx/image.h"
#include "library/covers.h"
#include "library/library.h"
#include "ui/cover_flow.h"

enum {
    COVER_CACHE_SLOTS = COVER_FLOW_MAX_VISIBLE
};

typedef enum CoverState {
    COVER_EMPTY,
    COVER_LOADED,
    COVER_MISSING
} CoverState;

typedef enum CoverFavoriteResult {
    COVER_FAVORITE_ADDED,
    COVER_FAVORITE_REMOVED,
    COVER_FAVORITE_FAILED
} CoverFavoriteResult;

typedef struct CoverSlot {
    int position;
    uint32_t album;
    CoverState state;
} CoverSlot;

typedef struct CoverCachePixels {
    Color halves[COVER_CACHE_SLOTS][COVER_HALF_PIXELS];
    Color full[COVER_FULL_PIXELS];
} CoverCachePixels;

typedef struct CoverCache {
    const Library *library;
    Covers covers;
    bool available;
    uint32_t wipes;
    CoverCachePixels *pixels;
    CoverSlot halves[COVER_CACHE_SLOTS];
    uint32_t full_album;
    CoverState full_state;
} CoverCache;

void cover_cache_open(CoverCache *cache, const Library *library, SegmentStore *store);
void cover_cache_close(CoverCache *cache);
CoverState cover_cache_half(const CoverCache *cache, int position, uint32_t album, Image *image);
CoverState cover_cache_full(const CoverCache *cache, uint32_t album, Image *image);
bool cover_cache_has_cover(CoverCache *cache, uint32_t album);
bool cover_cache_load_half(CoverCache *cache, int position, uint32_t album);
bool cover_cache_load_full(CoverCache *cache, uint32_t album);
bool cover_cache_is_favorite(CoverCache *cache, uint32_t album);
CoverFavoriteResult cover_cache_toggle_favorite(CoverCache *cache, uint32_t album);
uint32_t cover_cache_favorites_revision(const CoverCache *cache);
uint32_t cover_cache_favorite_page(CoverCache *cache, uint32_t min_album, uint32_t *albums,
                                   uint32_t capacity, uint32_t *total);
const char *cover_cache_favorite_message(CoverFavoriteResult result);
