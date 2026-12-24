#pragma once

#include <stdbool.h>

#include "settings/settings.h"

enum {
    LANGUAGE_BUILTIN_COUNT = 2
};

const char *language_files_code(Language language);
bool language_files_available(Language language);
bool language_files_attach(Language language);
