#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "playback/play_queue.h"

enum {
    RESUME_STATE_SIZE = 56,
    RESUME_FILE_SIZE = 512
};

typedef struct ResumeState {
    uint32_t manifest_sequence;
    PlayQueuePlan plan;
    PlayQueueCursor cursor;
    uint64_t track_id;
    uint32_t position_ms;
    bool from_up_next;
} ResumeState;

void resume_state_encode(const ResumeState *state, uint8_t *bytes);
bool resume_state_decode(const uint8_t *bytes, uint32_t length, ResumeState *state);
