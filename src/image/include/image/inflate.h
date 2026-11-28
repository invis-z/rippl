#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "image/image_arena.h"

enum {
    INFLATE_WINDOW = 32768
};

typedef enum InflateResult {
    INFLATE_DONE,
    INFLATE_STOPPED,
    INFLATE_ERROR
} InflateResult;

typedef struct InflateInput {
    bool (*next)(void *context, uint8_t *byte);
    void *context;
} InflateInput;

typedef struct InflateOutput {
    bool (*write)(void *context, const uint8_t *bytes, uint32_t length);
    void *context;
} InflateOutput;

typedef struct Inflate {
    InflateInput input;
    InflateOutput output;
    void *decompressor;
    uint8_t *window;
    uint8_t *chunk;
} Inflate;

bool inflate_init(Inflate *inflate, InflateInput input, InflateOutput output, ImageArena *arena);
InflateResult inflate_run(Inflate *inflate);
