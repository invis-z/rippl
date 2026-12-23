#include "cover_cache.h"

#include "core/i18n.h"
#include "gfx/pool.h"

static void forget_covers(CoverCache *cache)
{
    pool_clear(POOL_SMALL_COVER);
    pool_clear(POOL_LARGE_COVER);
    cache->missing_count = 0;
}

void cover_cache_close(CoverCache *cache)
{
    cache->available = false;
}

void cover_cache_open(CoverCache *cache, const Library *library, SegmentStore *store)
{
    cache->library = library;
    forget_covers(cache);
    uint32_t albums = library != NULL ? library_count(library, LIBRARY_ALBUMS) : 0;
    cache->available = store != NULL && albums > 0 && covers_open(&cache->covers, store, albums);
}

static bool known_missing(const CoverCache *cache, uint32_t album)
{
    for (uint32_t index = 0; index < cache->missing_count && index < COVER_CACHE_MISSING; index++) {
        if (cache->missing[index] == album) {
            return true;
        }
    }
    return false;
}

static void note_missing(CoverCache *cache, uint32_t album)
{
    if (!known_missing(cache, album)) {
        cache->missing[cache->missing_count % COVER_CACHE_MISSING] = album;
        cache->missing_count++;
    }
}

static CoverState cover_of(const CoverCache *cache, PoolKind kind, uint32_t album, Image *image)
{
    const Color *pixels = pool_find(kind, album);
    if (pixels == NULL) {
        return known_missing(cache, album) ? COVER_MISSING : COVER_EMPTY;
    }
    int size = kind == POOL_LARGE_COVER ? COVER_FULL_SIZE : COVER_HALF_SIZE;
    *image = (Image){.pixels = pixels, .width = size, .height = size};
    return COVER_LOADED;
}

CoverState cover_cache_half(const CoverCache *cache, uint32_t album, Image *image)
{
    return cover_of(cache, POOL_SMALL_COVER, album, image);
}

CoverState cover_cache_full(const CoverCache *cache, uint32_t album, Image *image)
{
    return cover_of(cache, POOL_LARGE_COVER, album, image);
}

bool cover_cache_has_cover(CoverCache *cache, uint32_t album)
{
    uint32_t rank = 0;
    uint32_t slot = 0;
    return cache->available && library_album_rank(cache->library, album, &rank) &&
           covers_slot(&cache->covers, rank, &slot);
}

static bool load_cover(CoverCache *cache, PoolKind kind, uint32_t album)
{
    if (known_missing(cache, album) || pool_find(kind, album) != NULL) {
        return false;
    }
    if (!cover_cache_has_cover(cache, album)) {
        note_missing(cache, album);
        return true;
    }
    bool large = kind == POOL_LARGE_COVER;
    bool there = false;
    Color *pixels = pool_get(
        kind, album, (large ? COVER_FULL_PIXELS : COVER_HALF_PIXELS) * sizeof(Color), &there);
    if (there || pixels == NULL) {
        return false;
    }
    uint32_t rank = 0;
    if (!library_album_rank(cache->library, album, &rank) ||
        !covers_read(&cache->covers, rank, large ? COVER_FULL : COVER_HALF, pixels)) {
        pool_release(kind, album);
        note_missing(cache, album);
    }
    return true;
}

bool cover_cache_load_half(CoverCache *cache, uint32_t album)
{
    return load_cover(cache, POOL_SMALL_COVER, album);
}

bool cover_cache_load_full(CoverCache *cache, uint32_t album)
{
    return load_cover(cache, POOL_LARGE_COVER, album);
}

bool cover_cache_is_favorite(CoverCache *cache, uint32_t album)
{
    return cache != NULL && cache->available &&
           covers_album_is_favorite(&cache->covers, cache->library, album);
}

CoverFavoriteResult cover_cache_toggle_favorite(CoverCache *cache, uint32_t album)
{
    bool favorite = false;
    if (cache == NULL || !cache->available ||
        !covers_toggle_album_favorite(&cache->covers, cache->library, album, &favorite)) {
        return COVER_FAVORITE_FAILED;
    }
    return favorite ? COVER_FAVORITE_ADDED : COVER_FAVORITE_REMOVED;
}

uint32_t cover_cache_favorites_revision(const CoverCache *cache)
{
    return cache != NULL && cache->available ? cache->covers.revision : 0;
}

uint32_t cover_cache_favorite_page(CoverCache *cache, uint32_t min_album, uint32_t *albums,
                                   uint32_t capacity, uint32_t *total)
{
    if (cache == NULL || !cache->available) {
        if (total != NULL) {
            *total = 0;
        }
        return 0;
    }
    return covers_favorite_page(&cache->covers, cache->library, min_album, albums, capacity, total);
}

const char *cover_cache_favorite_message(CoverFavoriteResult result)
{
    switch (result) {
    case COVER_FAVORITE_ADDED:
        return i18n_text(STR_MENU_FAVORITES_ADDED);
    case COVER_FAVORITE_REMOVED:
        return i18n_text(STR_MENU_FAVORITES_REMOVED);
    case COVER_FAVORITE_FAILED:
        return i18n_text(STR_MENU_FAVORITES_SAVE_FAILED);
    }
    return i18n_text(STR_MENU_FAVORITES_SAVE_FAILED);
}
