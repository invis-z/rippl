#include "core/i18n.h"

#include <stddef.h>

#include "core/bytes.h"
#include "core/record.h"

enum {
    MAGIC_SIZE = 4,
    VERSION_FIELD = 4,
    FLAGS_FIELD = 5,
    COUNT_FIELD = 6,
    SIZE_FIELD = 8,
    CRC_BYTES = 4,
    OFFSET_BYTES = 2,
    BITS_PER_BYTE = 8
};

static const uint8_t MAGIC[MAGIC_SIZE] = {'R', 'P', 'L', 'N'};

#ifdef RIPPL_BUILTIN_ENGLISH
typedef struct EnglishBlob {
#define STRING(id, text) char id[sizeof(text)];
#include "core/strings_all.def"
#undef STRING
} EnglishBlob;

static const EnglishBlob ENGLISH_BLOB = {
#define STRING(id, text) text,
#include "core/strings_all.def"
#undef STRING
};

static const uint16_t ENGLISH_OFFSETS[STRING_COUNT] = {
#define STRING(id, text) [id] = offsetof(EnglishBlob, id),
#include "core/strings_all.def"
#undef STRING
};
#endif

static const uint8_t *pack_bytes;

static uint32_t text_base(void)
{
    return I18N_HEADER_BYTES + (uint32_t)STRING_COUNT * OFFSET_BYTES;
}

static bool offsets_are_valid(const uint8_t *pack, uint32_t payload_end)
{
    uint32_t base = text_base();
    for (uint32_t id = 0; id < STRING_COUNT; id++) {
        uint32_t offset = bytes_get16(pack + I18N_HEADER_BYTES + id * OFFSET_BYTES);
        if (base + offset >= payload_end) {
            return false;
        }
        const uint8_t *cursor = pack + base + offset;
        const uint8_t *end = pack + payload_end;
        while (cursor < end && *cursor != '\0') {
            cursor++;
        }
        if (cursor == end) {
            return false;
        }
    }
    return true;
}

bool i18n_header_valid(const uint8_t *header, size_t file_size)
{
    if (header == NULL || file_size < I18N_HEADER_BYTES ||
        !record_magic_ok(header, MAGIC, MAGIC_SIZE)) {
        return false;
    }
    uint32_t declared = bytes_get32(header + SIZE_FIELD);
    return header[VERSION_FIELD] == I18N_VERSION && header[FLAGS_FIELD] == 0 &&
           bytes_get16(header + COUNT_FIELD) == STRING_COUNT && declared <= file_size &&
           text_base() + CRC_BYTES < declared;
}

bool i18n_attach(const uint8_t *pack, size_t size)
{
    i18n_detach();
    if (!i18n_header_valid(pack, size)) {
        return false;
    }
    uint32_t declared = bytes_get32(pack + SIZE_FIELD);
    uint32_t payload = declared - CRC_BYTES;
    if (!record_checksum_ok(pack, payload) || !offsets_are_valid(pack, payload)) {
        return false;
    }
    pack_bytes = pack;
    return true;
}

void i18n_detach(void)
{
    pack_bytes = NULL;
}

const char *i18n_english(StringId id)
{
#ifdef RIPPL_BUILTIN_ENGLISH
    return (uint32_t)id < STRING_COUNT ? (const char *)&ENGLISH_BLOB + ENGLISH_OFFSETS[id] : "";
#else
    (void)id;
    return "";
#endif
}

const char *i18n_text(StringId id)
{
    if ((uint32_t)id >= STRING_COUNT) {
        return "";
    }
    if (pack_bytes != NULL) {
        uint32_t offset = bytes_get16(pack_bytes + I18N_HEADER_BYTES + (uint32_t)id * OFFSET_BYTES);
        const char *text = (const char *)pack_bytes + text_base() + offset;
        if (text[0] != '\0') {
            return text;
        }
    }
    return i18n_english(id);
}

void i18n_format(StringBuilder *builder, StringId pattern, const char *const *arguments,
                 uint32_t count)
{
    for (const char *cursor = i18n_text(pattern); *cursor != '\0'; cursor++) {
        bool placeholder =
            cursor[0] == '{' && cursor[1] >= '0' && cursor[1] <= '9' && cursor[2] == '}';
        if (!placeholder) {
            string_builder_append_char(builder, *cursor);
            continue;
        }
        uint32_t index = (uint32_t)(cursor[1] - '0');
        if (index < count) {
            string_builder_append(builder, arguments[index]);
        }
        cursor += 2;
    }
}
