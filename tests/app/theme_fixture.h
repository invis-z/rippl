#pragma once

#include <stdint.h>

#include "ui/theme.h"

uint8_t *theme_fixture_installed(const char *fixture, const char *name, uint32_t *size);
uint8_t *theme_fixture_placed(const char *name, const ThemeLayout *wide, const ThemeLayout *tall,
                              uint32_t *size);
