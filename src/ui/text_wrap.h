#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "gfx/font.h"

typedef struct TextWrapResult {
    size_t length;
    size_t advance;
    int first_width;
    int second_width;
} TextWrapResult;

bool text_wrap_line(const Font *font, const char *text, size_t length, int max_width, bool two_line,
                    TextWrapResult *result);
