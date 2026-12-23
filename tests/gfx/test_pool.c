#include <string.h>

#include "check.h"
#include "gfx/font_pack.h"
#include "gfx/pool.h"

enum {
    BLOCKS = 265,
    SMALL = 13 * POOL_BLOCK_BYTES,
    LARGE = 49 * POOL_BLOCK_BYTES,
    SCENES = 15 * POOL_BLOCK_BYTES,
    CHANNEL = 28 * POOL_BLOCK_BYTES,
    FLAC = 9 * POOL_BLOCK_BYTES
};

static uint32_t memory[BLOCKS * POOL_BLOCK_BYTES / sizeof(uint32_t)];

static void start(void)
{
    pool_start(memory, sizeof memory);
}

static bool load(PoolKind kind, uint32_t id, uint32_t bytes)
{
    bool there = false;
    uint8_t *place = pool_get(kind, id, bytes, &there);
    if (place != NULL && !there) {
        memset(place, (int)(id & 0xFF), bytes);
    }
    return place != NULL;
}

static bool holds(PoolKind kind, uint32_t id, uint32_t bytes)
{
    const uint8_t *place = pool_find(kind, id);
    for (uint32_t index = 0; place != NULL && index < bytes; index++) {
        if (place[index] != (id & 0xFF)) {
            return false;
        }
    }
    return place != NULL;
}

static void what_is_there_is_shared(void)
{
    start();
    bool there = true;
    void *first = pool_get(POOL_LARGE_COVER, 57, LARGE, &there);
    CHECK(first != NULL && !there);
    CHECK(pool_get(POOL_LARGE_COVER, 57, LARGE, &there) == first);
    CHECK(there);
    CHECK(pool_find(POOL_LARGE_COVER, 57) == first);
    CHECK(pool_find(POOL_SMALL_COVER, 57) == NULL);
}

static void a_released_item_stays_until_its_room_is_needed(void)
{
    start();
    CHECK(load(POOL_LARGE_COVER, 1, LARGE));
    pool_step();
    pool_step();
    pool_step();
    CHECK(holds(POOL_LARGE_COVER, 1, LARGE));
    pool_step();
    pool_step();
    CHECK(load(POOL_LARGE_COVER, 2, LARGE));
    CHECK(pool_find(POOL_LARGE_COVER, 1) == NULL);
}

static void what_was_used_in_the_last_step_is_never_given_up(void)
{
    start();
    uint32_t id = 0;
    while (load(POOL_LARGE_COVER, id, LARGE)) {
        id++;
    }
    CHECK_EQUAL((BLOCKS - POOL_LEAST_GLYPH_BLOCKS) / 49, id);
    pool_step();
    for (uint32_t held = 0; held < id; held++) {
        CHECK(holds(POOL_LARGE_COVER, held, LARGE));
    }
    pool_step();
    CHECK(!load(POOL_LARGE_COVER, 100, LARGE));
    for (uint32_t held = 1; held < id; held++) {
        CHECK(holds(POOL_LARGE_COVER, held, LARGE));
    }
    pool_step();
    CHECK(load(POOL_LARGE_COVER, 100, LARGE));
    CHECK(pool_find(POOL_LARGE_COVER, 0) == NULL);
}

static void gaps_close_and_the_rest_keeps_its_content(void)
{
    start();
    for (uint32_t id = 1; id <= 7; id++) {
        CHECK(load(POOL_SMALL_COVER, id, SMALL));
    }
    CHECK(load(POOL_LARGE_COVER, 8, LARGE));
    pool_step();
    for (uint32_t id = 2; id <= 6; id++) {
        CHECK(holds(POOL_SMALL_COVER, id, SMALL));
    }
    CHECK(holds(POOL_LARGE_COVER, 8, LARGE));
    pool_step();
    CHECK(load(POOL_SCENES, 9, SCENES));
    CHECK(load(POOL_LARGE_COVER, 10, LARGE));
    for (uint32_t id = 2; id <= 6; id++) {
        CHECK(holds(POOL_SMALL_COVER, id, SMALL));
    }
    CHECK(holds(POOL_LARGE_COVER, 8, LARGE));
    CHECK(holds(POOL_SCENES, 9, SCENES));
}

static void the_tightest_slide_fits(void)
{
    start();
    CHECK(pool_take_end(CHANNEL) != NULL);
    for (uint32_t id = 1; id <= 7; id++) {
        CHECK(load(POOL_SMALL_COVER, id, SMALL));
    }
    CHECK(load(POOL_LARGE_COVER, 8, LARGE));
    for (int step = 0; step < 2; step++) {
        pool_step();
        for (uint32_t id = 2; id <= 6; id++) {
            CHECK(holds(POOL_SMALL_COVER, id, SMALL));
        }
        CHECK(holds(POOL_LARGE_COVER, 8, LARGE));
        (void)load(POOL_SCENES, 9, SCENES);
        (void)load(POOL_LARGE_COVER, 10, LARGE);
    }
    CHECK(holds(POOL_SCENES, 9, SCENES));
    CHECK(holds(POOL_LARGE_COVER, 10, LARGE));
    uint8_t *flac = pool_borrow(FLAC);
    CHECK(flac != NULL);
    memset(flac, 0xEE, FLAC);
    CHECK(holds(POOL_LARGE_COVER, 8, LARGE));
    CHECK(holds(POOL_LARGE_COVER, 10, LARGE));
    CHECK(holds(POOL_SCENES, 9, SCENES));
    pool_give_back();
}

static void loaded_code_ends_where_the_memory_does(void)
{
    start();
    CHECK(load(POOL_SMALL_COVER, 1, SMALL));
    CHECK(load(POOL_LARGE_COVER, 2, LARGE));
    uint8_t *code = pool_take_end(CHANNEL - 100);
    CHECK(code == (uint8_t *)memory + sizeof memory - CHANNEL);
    memset(code, 0xEE, CHANNEL);
    CHECK(holds(POOL_SMALL_COVER, 1, SMALL));
    CHECK(holds(POOL_LARGE_COVER, 2, LARGE));
    pool_give_end_back();
    CHECK(pool_take_end(180 * POOL_BLOCK_BYTES) != NULL);
    CHECK(pool_find(POOL_LARGE_COVER, 2) == NULL);
    CHECK(pool_take_end((BLOCKS + 1) * POOL_BLOCK_BYTES) == NULL);
    pool_give_end_back();
}

static void clearing_forgets_one_kind(void)
{
    start();
    CHECK(load(POOL_SMALL_COVER, 1, SMALL));
    CHECK(load(POOL_SCENES, 2, SCENES));
    pool_clear(POOL_SMALL_COVER);
    CHECK(pool_find(POOL_SMALL_COVER, 1) == NULL);
    CHECK(holds(POOL_SCENES, 2, SCENES));
    pool_release(POOL_SCENES, 2);
    CHECK(pool_find(POOL_SCENES, 2) == NULL);
}

static void without_memory_nothing_is_held(void)
{
    pool_start(memory, 0);
    CHECK(!load(POOL_SMALL_COVER, 1, SMALL));
    CHECK(pool_borrow(FLAC) == NULL);
    CHECK(pool_take_end(CHANNEL) == NULL);
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(what_is_there_is_shared),
        TEST_CASE(a_released_item_stays_until_its_room_is_needed),
        TEST_CASE(what_was_used_in_the_last_step_is_never_given_up),
        TEST_CASE(gaps_close_and_the_rest_keeps_its_content),
        TEST_CASE(the_tightest_slide_fits),
        TEST_CASE(loaded_code_ends_where_the_memory_does),
        TEST_CASE(clearing_forgets_one_kind),
        TEST_CASE(without_memory_nothing_is_held),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
