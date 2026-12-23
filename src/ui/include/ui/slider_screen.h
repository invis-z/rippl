#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "core/i18n.h"
#include "ui/screen.h"
#include "ui/theme.h"

enum {
    SLIDER_TEXT_CAPACITY = 48
};

typedef struct SliderConfig {
    const char *title;
    int least;
    int most;
    int origin;
    bool resets;
    StringId menu_label;
    void (*menu)(void *context, int value);
    const char *least_mark;
    const char *most_mark;
    void (*describe)(int value, char *text, size_t capacity);
    int (*current)(const void *context);
    void (*preview)(void *context, int value);
    void (*choose)(void *context, int value);
    void *context;
    const Theme *theme;
} SliderConfig;

typedef struct SliderScreen {
    Screen screen;
    SliderConfig config;
    int value;
    uint32_t held_until_ms;
    char text[SLIDER_TEXT_CAPACITY];
} SliderScreen;

Screen *slider_screen_init(SliderScreen *slider, SliderConfig config);
