#include "language_files.h"

#include <stdint.h>

#include "core/i18n.h"
#include "core/string_builder.h"
#include "hal/language.h"
#include "hal/storage.h"
#include "internal_files.h"

enum {
    NAME_CAPACITY = 24
};

static const char LANGUAGE_CODES[LANGUAGE_COUNT][3] = {"en", "zh", "ja", "ko", "de", "fr",
                                                       "es", "it", "pt", "nl", "sv", "da",
                                                       "no", "fi", "ru", "uk", "pl", "id"};

const char *language_files_code(Language language)
{
    return (unsigned)language < LANGUAGE_COUNT ? LANGUAGE_CODES[language] : "";
}

static bool find_pack(Language language, InternalFile *file, uint32_t capacity)
{
    char name[NAME_CAPACITY];
    if ((unsigned)language >= LANGUAGE_COUNT || (int)language < LANGUAGE_BUILTIN_COUNT) {
        return false;
    }
    StringBuilder builder = string_builder_make(name, sizeof name);
    string_builder_append(&builder, "languages/");
    string_builder_append(&builder, LANGUAGE_CODES[language]);
    string_builder_append(&builder, ".bin");
    return internal_files_find(name, file) && file->size >= I18N_HEADER_BYTES &&
           file->size <= capacity;
}

bool language_files_available(Language language)
{
    if ((unsigned)language >= LANGUAGE_COUNT) {
        return false;
    }
    if ((int)language < LANGUAGE_BUILTIN_COUNT) {
        return true;
    }
    uint32_t capacity = 0;
    (void)hal_language_buffer(&capacity);
    InternalFile file;
    if (!find_pack(language, &file, capacity)) {
        return false;
    }
    uint8_t header[I18N_HEADER_BYTES];
    return hal_internal_read(file.offset, header, sizeof header) &&
           i18n_header_valid(header, file.size);
}

bool language_files_attach(Language language)
{
    i18n_detach();
    uint32_t capacity = 0;
    uint8_t *buffer = hal_language_buffer(&capacity);
    InternalFile file;
    if (buffer == NULL || !find_pack(language, &file, capacity)) {
        return false;
    }
    return hal_internal_read(file.offset, buffer, file.size) && i18n_attach(buffer, file.size);
}
