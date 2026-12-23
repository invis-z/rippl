#pragma once

#include <stdbool.h>
#include <stdint.h>

enum {
    POOL_BLOCK_BYTES = 512,
    POOL_ITEMS = 16,
    POOL_LEAST_GLYPH_BLOCKS = 32
};

typedef enum PoolKind {
    POOL_NOTHING,
    POOL_SMALL_COVER,
    POOL_LARGE_COVER,
    POOL_SCENES
} PoolKind;

void pool_start(void *memory, uint32_t bytes);
void pool_step(void);

void *pool_get(PoolKind kind, uint32_t id, uint32_t bytes, bool *there);
void *pool_find(PoolKind kind, uint32_t id);
void pool_release(PoolKind kind, uint32_t id);
void pool_clear(PoolKind kind);

void *pool_borrow(uint32_t bytes);
void pool_give_back(void);

void *pool_take_end(uint32_t bytes);
void pool_give_end_back(void);
