#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "library/library.h"
#include "library/spoken_path.h"

enum {
    SPOKEN_JUMP_FORWARD_MS = 30000,
    SPOKEN_JUMP_BACK_MS = 15000,
    SPOKEN_FINISH_MARGIN_MS = 30000,
    SPOKEN_FINISH_DIVISOR = 10
};

bool spoken_near_end(uint32_t position_ms, uint32_t duration_ms);
bool spoken_is_spoken_type(uint8_t media_type);
SpokenKind spoken_kind_from_media(uint8_t media_type);
bool spoken_chapter_of(const Library *library, uint32_t track, uint32_t *chapter);
bool spoken_chapter_track(const Library *library, uint32_t album, uint32_t chapter,
                          uint32_t *track);
