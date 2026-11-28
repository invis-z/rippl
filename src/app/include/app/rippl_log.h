#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "hal/system.h"

struct ClockStore;

extern const char RIPPL_LOG_PATH[];

enum {
    RIPPL_LOG_BANNER_BYTES = 512,
    RIPPL_LOG_LINE_CAPACITY = 320,
    RIPPL_LOG_SESSION_LINES = 64,
    RIPPL_LOG_BLOCK_MAX_LINES = 64,
    RIPPL_LOG_UPDATE_DETAIL_MAX = 45,
    RIPPL_LOG_FLAG_CARD_FULL = 1u << 0,
    RIPPL_LOG_FLAG_SAVE_BOOKMARK = 1u << 1,
    RIPPL_LOG_FLAG_SAVE_SETTINGS = 1u << 2,
    RIPPL_LOG_FLAG_SAVE_LIBRARY = 1u << 3,
    RIPPL_LOG_FLAG_SAVE_LOG = 1u << 4,
    RIPPL_LOG_FLAG_UPDATE_FAILED = 1u << 5,
    RIPPL_LOG_SAVE_MASK = RIPPL_LOG_FLAG_SAVE_BOOKMARK | RIPPL_LOG_FLAG_SAVE_SETTINGS |
                          RIPPL_LOG_FLAG_SAVE_LIBRARY | RIPPL_LOG_FLAG_SAVE_LOG
};

typedef struct RipplLogBanner {
    uint32_t flags;
    uint32_t session;
} RipplLogBanner;

void rippl_log_use_clock(const struct ClockStore *clock);
void rippl_log_set_debug(bool enabled);
bool rippl_log_debug_enabled(void);
void rippl_log_forget(void);
bool rippl_log_parse_banner(const uint8_t *bytes, size_t length, RipplLogBanner *banner);
bool rippl_log_prepare(bool *created, bool *card_full);
void rippl_log_add(const char *what, const char *path);
void rippl_log_debug(const char *text);
void rippl_log_update(HalUpdateRecord record);
void rippl_log_set_card_full(bool full);
void rippl_log_mark_save_failed(uint32_t flag);
void rippl_log_clear_save_failed(uint32_t flag);
void rippl_log_append_block(uint32_t session, const char *block_text, const char *last_error);
