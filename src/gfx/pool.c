#include "gfx/pool.h"

#include <stddef.h>

#include "gfx/font_pack.h"

typedef struct PoolItem {
    uint32_t id;
    uint16_t first;
    uint16_t count;
    uint8_t kind;
    bool held;
    bool used;
} PoolItem;

static uint8_t *pool_memory;
static uint32_t pool_blocks;
static uint32_t end_blocks;
static uint32_t borrowed_blocks;
static PoolItem items[POOL_ITEMS];
static uint32_t item_count;

enum {
    BLOCKS_PER_PAGE = FONT_PACK_PAGE_BYTES / POOL_BLOCK_BYTES
};

static uint32_t blocks_for(uint32_t bytes)
{
    return (bytes + POOL_BLOCK_BYTES - 1) / POOL_BLOCK_BYTES;
}

static uint8_t *block_at(uint32_t block)
{
    return pool_memory + block * POOL_BLOCK_BYTES;
}

static uint32_t items_end(void)
{
    return item_count == 0 ? 0
                           : (uint32_t)items[item_count - 1].first + items[item_count - 1].count;
}

static uint32_t open_end(void)
{
    return pool_blocks - end_blocks - borrowed_blocks;
}

static void lend_the_rest(uint32_t from)
{
    font_pack_use_pages(pool_memory, (from + BLOCKS_PER_PAGE - 1) / BLOCKS_PER_PAGE,
                        open_end() / BLOCKS_PER_PAGE);
}

void pool_start(void *memory, uint32_t bytes)
{
    pool_memory = memory;
    pool_blocks = bytes / POOL_BLOCK_BYTES;
    end_blocks = 0;
    borrowed_blocks = 0;
    item_count = 0;
    lend_the_rest(0);
}

static void drop(uint32_t index)
{
    uint32_t gap = items[index].count;
    uint32_t moved = items_end() - items[index].first - gap;
    __builtin_memmove(block_at(items[index].first), block_at((uint32_t)items[index].first + gap),
                      (size_t)moved * POOL_BLOCK_BYTES);
    item_count--;
    for (uint32_t later = index; later < item_count; later++) {
        items[later] = items[later + 1];
        items[later].first = (uint16_t)(items[later].first - gap);
    }
}

static bool drop_released(void)
{
    for (uint32_t index = 0; index < item_count; index++) {
        if (!items[index].held && !items[index].used) {
            drop(index);
            return true;
        }
    }
    return false;
}

void pool_step(void)
{
    for (uint32_t index = 0; index < item_count; index++) {
        items[index].held = items[index].used;
        items[index].used = false;
    }
    font_pack_next_frame();
    if (font_pack_was_full() && drop_released()) {
        lend_the_rest(items_end());
    }
}

static PoolItem *item_of(PoolKind kind, uint32_t id)
{
    for (uint32_t index = 0; index < item_count; index++) {
        if (items[index].kind == kind && items[index].id == id) {
            return &items[index];
        }
    }
    return NULL;
}

void *pool_find(PoolKind kind, uint32_t id)
{
    PoolItem *item = item_of(kind, id);
    if (item == NULL) {
        return NULL;
    }
    item->used = true;
    return block_at(item->first);
}

static PoolItem *released_of_size(uint32_t count)
{
    for (uint32_t index = 0; index < item_count; index++) {
        if (!items[index].held && !items[index].used && items[index].count == count) {
            return &items[index];
        }
    }
    return NULL;
}

static PoolItem *new_item(uint32_t count)
{
    while (item_count == POOL_ITEMS || items_end() + count + POOL_LEAST_GLYPH_BLOCKS > open_end()) {
        if (!drop_released()) {
            lend_the_rest(items_end());
            return NULL;
        }
    }
    uint32_t first = items_end();
    lend_the_rest(first + count);
    items[item_count] = (PoolItem){.first = (uint16_t)first, .count = (uint16_t)count};
    return &items[item_count++];
}

void *pool_get(PoolKind kind, uint32_t id, uint32_t bytes, bool *there)
{
    void *memory = pool_find(kind, id);
    *there = memory != NULL;
    if (*there || pool_memory == NULL) {
        return memory;
    }
    uint32_t count = blocks_for(bytes);
    PoolItem *item = released_of_size(count);
    item = item != NULL ? item : new_item(count);
    if (item == NULL) {
        return NULL;
    }
    item->kind = (uint8_t)kind;
    item->id = id;
    item->held = true;
    item->used = true;
    return block_at(item->first);
}

static void empty(PoolItem *item)
{
    item->kind = POOL_NOTHING;
    item->held = false;
    item->used = false;
}

void pool_release(PoolKind kind, uint32_t id)
{
    PoolItem *item = item_of(kind, id);
    if (item != NULL) {
        empty(item);
    }
}

void pool_clear(PoolKind kind)
{
    for (uint32_t index = 0; index < item_count; index++) {
        if (items[index].kind == kind) {
            empty(&items[index]);
        }
    }
}

void *pool_borrow(uint32_t bytes)
{
    uint32_t count = blocks_for(bytes);
    if (borrowed_blocks > 0 || items_end() + count > open_end()) {
        return NULL;
    }
    borrowed_blocks = count;
    lend_the_rest(items_end());
    return block_at(open_end());
}

void pool_give_back(void)
{
    borrowed_blocks = 0;
    lend_the_rest(items_end());
}

void *pool_take_end(uint32_t bytes)
{
    uint32_t count = blocks_for(bytes);
    if (count > pool_blocks) {
        return NULL;
    }
    while (items_end() + POOL_LEAST_GLYPH_BLOCKS + count > pool_blocks && drop_released()) {
    }
    while (item_count > 0 && items_end() + POOL_LEAST_GLYPH_BLOCKS + count > pool_blocks) {
        drop(item_count - 1);
    }
    end_blocks = count;
    lend_the_rest(items_end());
    return block_at(pool_blocks - count);
}

void pool_give_end_back(void)
{
    end_blocks = 0;
    lend_the_rest(items_end());
}
