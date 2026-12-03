#include "cover_cache.h"

#include "core/i18n.h"
#include "hal/system.h"

static void clear_slots(CoverCache *cache)
{
    for (int slot = 0; slot < COVER_CACHE_SLOTS; slot++) {
        cache->halves[slot].state = COVER_EMPTY;
        cache->halves[slot].position = -1;
    }
    cache->full_state = COVER_EMPTY;
}

static bool pixels_ready(const CoverCache *cache)
{
    return cache->pixels != NULL && cache->wipes == hal_system_scratch_wipes();
}

static void sync_wipes(CoverCache *cache)
{
    uint32_t wipes = hal_system_scratch_wipes();
    if (cache->wipes != wipes) {
        clear_slots(cache);
        cache->wipes = wipes;
    }
}

void cover_cache_close(CoverCache *cache)
{
    cache->available = false;
}

void cover_cache_open(CoverCache *cache, const Library *library, SegmentStore *store)
{
    uint32_t size = 0;
    void *memory = hal_system_cover_cache(&size);
    cache->pixels = memory != NULL && size >= sizeof(CoverCachePixels) ? memory : NULL;
    cache->wipes = hal_system_scratch_wipes();
    cache->library = library;
    clear_slots(cache);
    uint32_t albums = library != NULL ? library_count(library, LIBRARY_ALBUMS) : 0;
    cache->available = store != NULL && albums > 0 && covers_open(&cache->covers, store, albums);
}

static int slot_of(int position)
{
    return position % COVER_CACHE_SLOTS;
}

static CoverState state_of(CoverState state, Image *image, Image loaded)
{
    if (state == COVER_LOADED) {
        *image = loaded;
    }
    return state;
}

CoverState cover_cache_half(const CoverCache *cache, int position, uint32_t album, Image *image)
{
    if (!pixels_ready(cache)) {
        return COVER_EMPTY;
    }
    int index = slot_of(position);
    const CoverSlot *slot = &cache->halves[index];
    if (slot->position != position || slot->album != album) {
        return COVER_EMPTY;
    }
    Image loaded = {.pixels = cache->pixels->halves[index],
                    .width = COVER_HALF_SIZE,
                    .height = COVER_HALF_SIZE};
    return state_of(slot->state, image, loaded);
}

CoverState cover_cache_full(const CoverCache *cache, uint32_t album, Image *image)
{
    if (!pixels_ready(cache) || cache->full_state == COVER_EMPTY || cache->full_album != album) {
        return COVER_EMPTY;
    }
    Image loaded = {
        .pixels = cache->pixels->full, .width = COVER_FULL_SIZE, .height = COVER_FULL_SIZE};
    return state_of(cache->full_state, image, loaded);
}

static CoverState read_cover(CoverCache *cache, uint32_t album, CoverSize size, Color *pixels)
{
    uint32_t rank = 0;
    bool found = cache->available && library_album_rank(cache->library, album, &rank) &&
                 covers_read(&cache->covers, rank, size, pixels);
    return found ? COVER_LOADED : COVER_MISSING;
}

bool cover_cache_has_cover(CoverCache *cache, uint32_t album)
{
    uint32_t rank = 0;
    uint32_t slot = 0;
    return cache->available && library_album_rank(cache->library, album, &rank) &&
           covers_slot(&cache->covers, rank, &slot);
}

bool cover_cache_load_half(CoverCache *cache, int position, uint32_t album)
{
    sync_wipes(cache);
    if (cache->pixels == NULL) {
        return false;
    }
    Image ignored;
    if (cover_cache_half(cache, position, album, &ignored) != COVER_EMPTY) {
        return false;
    }
    int index = slot_of(position);
    CoverSlot *slot = &cache->halves[index];
    slot->position = position;
    slot->album = album;
    slot->state = read_cover(cache, album, COVER_HALF, cache->pixels->halves[index]);
    return true;
}

bool cover_cache_load_full(CoverCache *cache, uint32_t album)
{
    sync_wipes(cache);
    if (cache->pixels == NULL) {
        return false;
    }
    Image ignored;
    if (cover_cache_full(cache, album, &ignored) != COVER_EMPTY) {
        return false;
    }
    cache->full_album = album;
    cache->full_state = read_cover(cache, album, COVER_FULL, cache->pixels->full);
    return true;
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
