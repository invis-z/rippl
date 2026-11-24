#pragma once

#include <stdint.h>

#include "gfx/canvas.h"
#include "gfx/color.h"
#include "gfx/image.h"

#define RIPPL_ORANGE COLOR_RGB(255, 147, 30)

enum {
    RIPPL_LOGO_SPLASH_SIDE = 80,
    RIPPL_LOGO_SPLASH_BYTES = RIPPL_LOGO_SPLASH_SIDE * RIPPL_LOGO_SPLASH_SIDE / 2,
    RIPPL_LOGO_LABEL_SIDE = 48,
    RIPPL_LOGO_LABEL_BYTES = RIPPL_LOGO_LABEL_SIDE * RIPPL_LOGO_LABEL_SIDE / 2,
    RIPPL_LOGO_LEVELS = 15
};

typedef struct RipplLogo {
    const uint8_t *coverage;
    int side;
} RipplLogo;

#ifndef RIPPL_EXTERNAL_ASSETS
extern const RipplLogo RIPPL_LOGO_SPLASH;
extern const RipplLogo RIPPL_LOGO_LABEL;
#endif

uint8_t rippl_logo_alpha(const RipplLogo *logo, int x, int y);
void rippl_logo_draw(Canvas *canvas, const RipplLogo *logo, Point origin, Color color,
                     uint8_t alpha);
Image rippl_logo_cover(void *scratch, uint32_t scratch_size, const uint8_t *(*load_logo)(void),
                       Color background, Color foreground);
