#include "text_wrap.h"

#include "core/utf8.h"

enum {
    TIER_NONE = -1,
    TIER_SOFT_BREAK = 0,
    TIER_SPACE = 1,
    TIER_SOFT_PUNCT = 2,
    TIER_STRONG_PUNCT = 3
};

enum {
    FLAG_NO_START = 1,
    FLAG_NO_END = 2,
    FLAG_STRONG_END = 4,
    FLAG_SOFT_END = 8
};

static const uint16_t PUNCT_CP[] = {
    '%',    '(',    ')',    ',',    '.',    0x00B7, 0x2026, 0x3001, 0x3002,
    0x300C, 0x300D, 0xFF01, 0xFF08, 0xFF09, 0xFF0C, 0xFF1A, 0xFF1B, 0xFF1F,
};

static const uint8_t PUNCT_FL[] = {
    FLAG_NO_START,
    FLAG_NO_END,
    FLAG_NO_START,
    FLAG_NO_START,
    FLAG_NO_START,
    FLAG_NO_START | FLAG_STRONG_END,
    FLAG_NO_START | FLAG_STRONG_END,
    FLAG_NO_START | FLAG_SOFT_END,
    FLAG_NO_START | FLAG_STRONG_END,
    FLAG_NO_END,
    FLAG_NO_START | FLAG_SOFT_END,
    FLAG_NO_START | FLAG_STRONG_END,
    FLAG_NO_END,
    FLAG_NO_START | FLAG_SOFT_END,
    FLAG_NO_START | FLAG_STRONG_END,
    FLAG_NO_START | FLAG_SOFT_END,
    FLAG_NO_START | FLAG_STRONG_END,
    FLAG_NO_START | FLAG_STRONG_END,
};

static uint8_t punct_flags(uint32_t codepoint)
{
    for (size_t index = 0; index < sizeof PUNCT_CP / sizeof PUNCT_CP[0]; index++) {
        if (PUNCT_CP[index] == codepoint) {
            return PUNCT_FL[index];
        }
    }
    return 0;
}

static int glyph_advance(const Font *font, uint32_t codepoint)
{
    const Glyph *glyph = font_find_glyph(font, codepoint);
    return glyph != NULL ? glyph->advance : 0;
}

static int span_width(const Font *font, const char *text, size_t length)
{
    int width = 0;
    const char *cursor = text;
    const char *end = text + length;
    while (cursor < end) {
        uint32_t codepoint = utf8_next(&cursor);
        if (codepoint == 0) {
            break;
        }
        width += glyph_advance(font, codepoint);
    }
    return width;
}

bool text_wrap_line(const Font *font, const char *text, size_t length, int max_width, bool two_line,
                    TextWrapResult *result)
{
    while (length > 0 && text[length - 1] == ' ') {
        length--;
    }
    int total_width = two_line ? span_width(font, text, length) : 0;
    int space_advance = two_line ? glyph_advance(font, ' ') : 0;
    const char *cursor = text;
    const char *end = text + length;
    uint32_t prev = 0;
    int width = 0;
    bool found = false;
    int best_tier = TIER_NONE;
    int best_diff = 0;
    size_t best_force = 0;
    TextWrapResult best = {0};
    TextWrapResult strong = {0};

    while (cursor < end) {
        const char *before = cursor;
        uint32_t codepoint = utf8_next(&cursor);
        if (codepoint == 0) {
            break;
        }
        if (prev != 0 && prev != ' ') {
            uint8_t prev_flags = punct_flags(prev);
            int tier = TIER_NONE;
            int spaces = 0;
            size_t next_start = (size_t)(before - text);
            if (codepoint == ' ') {
                const char *after = cursor;
                spaces = 1;
                while (after < end && *after == ' ') {
                    after++;
                    spaces++;
                }
                if (after < end) {
                    const char *peek = after;
                    uint32_t next_cp = utf8_next(&peek);
                    bool digit_alpha =
                        prev >= '0' && prev <= '9' &&
                        ((next_cp >= 'A' && next_cp <= 'Z') || (next_cp >= 'a' && next_cp <= 'z'));
                    if ((prev_flags & FLAG_STRONG_END) != 0 || spaces >= 2) {
                        tier = TIER_STRONG_PUNCT;
                    } else if ((prev_flags & FLAG_SOFT_END) != 0) {
                        tier = TIER_SOFT_PUNCT;
                    } else {
                        tier = digit_alpha ? TIER_SOFT_BREAK : TIER_SPACE;
                    }
                    next_start = (size_t)(after - text);
                }
            } else if ((prev >= 0x2E80u || codepoint >= 0x2E80u) &&
                       (prev_flags & FLAG_NO_END) == 0 &&
                       (punct_flags(codepoint) & FLAG_NO_START) == 0) {
                if ((prev_flags & FLAG_STRONG_END) != 0) {
                    tier = TIER_STRONG_PUNCT;
                } else {
                    tier = (prev_flags & FLAG_SOFT_END) != 0 ? TIER_SOFT_PUNCT : TIER_SOFT_BREAK;
                }
            }
            if (tier != TIER_NONE) {
                size_t first_len = (size_t)(before - text);
                if (two_line) {
                    int second_width = total_width - width - spaces * space_advance;
                    if (second_width <= max_width) {
                        int diff =
                            width > second_width ? width - second_width : second_width - width;
                        if (!found || tier > best_tier || (tier == best_tier && diff < best_diff)) {
                            found = true;
                            best_tier = tier;
                            best_diff = diff;
                            best = (TextWrapResult){first_len, next_start, width, second_width};
                        }
                    }
                } else {
                    if (tier == TIER_STRONG_PUNCT && width >= max_width / 3) {
                        strong = (TextWrapResult){first_len, next_start, width, 0};
                    }
                    found = true;
                    best = (TextWrapResult){first_len, next_start, width, 0};
                }
            }
        }
        int advance = glyph_advance(font, codepoint);
        if (width + advance > max_width) {
            if (!two_line) {
                if (strong.length > 0) {
                    *result = strong;
                } else if (found) {
                    *result = best;
                } else {
                    size_t cut = best_force > 0 ? best_force : (size_t)(cursor - text);
                    *result = (TextWrapResult){cut, cut, width, 0};
                }
                return true;
            }
            break;
        }
        width += advance;
        best_force = (size_t)(cursor - text);
        prev = codepoint;
    }
    if (two_line) {
        if (!found) {
            return false;
        }
        *result = best;
        return true;
    }
    *result = (TextWrapResult){length, length, width, 0};
    return false;
}
