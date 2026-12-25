#include "internal_files.h"

#include <string.h>

#include "core/text.h"
#include "hal/storage.h"

enum {
    BLOCK_BYTES = 512,
    NAME_BYTES = 100,
    SIZE_AT = 124,
    SIZE_BYTES = 12,
    CHECKSUM_AT = 148,
    CHECKSUM_BYTES = 8,
    TYPE_AT = 156,
    TARGET_AT = 157,
    MAGIC_AT = 257,
    MAGIC_BYTES = 5,
    TYPE_FILE = '0',
    TYPE_HARD_LINK = '1'
};

static bool read_octal(const uint8_t *field, uint32_t length, uint32_t *value)
{
    *value = 0;
    for (uint32_t index = 0; index < length && field[index] != '\0' && field[index] != ' ';
         index++) {
        if (field[index] < '0' || field[index] > '7' || *value > UINT32_MAX / 8) {
            return false;
        }
        *value = *value * 8 + (uint32_t)(field[index] - '0');
    }
    return true;
}

static uint32_t checksum_of(const uint8_t *header)
{
    uint32_t sum = 0;
    for (uint32_t index = 0; index < BLOCK_BYTES; index++) {
        bool own = index >= CHECKSUM_AT && index < CHECKSUM_AT + CHECKSUM_BYTES;
        sum += own ? ' ' : header[index];
    }
    return sum;
}

static bool read_header(uint32_t at, InternalFile *file, uint8_t *type, char *target)
{
    uint8_t header[BLOCK_BYTES];
    uint32_t checksum = 0;
    if (!hal_internal_read(at, header, sizeof header) ||
        memcmp(header + MAGIC_AT, "ustar", MAGIC_BYTES) != 0 ||
        !read_octal(header + CHECKSUM_AT, CHECKSUM_BYTES, &checksum) ||
        checksum != checksum_of(header) || !read_octal(header + SIZE_AT, SIZE_BYTES, &file->size)) {
        return false;
    }
    uint32_t room = UINT32_MAX - BLOCK_BYTES - at;
    if (file->size > room - BLOCK_BYTES) {
        return false;
    }
    file->offset = at + BLOCK_BYTES;
    file->next = file->offset + (file->size + BLOCK_BYTES - 1) / BLOCK_BYTES * BLOCK_BYTES;
    memcpy(file->name, header, NAME_BYTES);
    file->name[NAME_BYTES] = '\0';
    *type = header[TYPE_AT];
    if (target != NULL) {
        memcpy(target, header + TARGET_AT, NAME_BYTES);
        target[NAME_BYTES] = '\0';
    }
    return true;
}

static bool next_of(uint8_t wanted, InternalFile *file, char *target)
{
    uint8_t type = 0;
    while (type != wanted) {
        if (file->next > UINT32_MAX - 2 * BLOCK_BYTES ||
            !read_header(file->next, file, &type, target)) {
            return false;
        }
    }
    return true;
}

bool internal_files_next(InternalFile *file)
{
    return next_of(TYPE_FILE, file, NULL);
}

bool internal_files_next_link(InternalFile *link, char target[INTERNAL_FILE_NAME_CAPACITY])
{
    return next_of(TYPE_HARD_LINK, link, target);
}

bool internal_files_find(const char *name, InternalFile *file)
{
    *file = (InternalFile){0};
    while (internal_files_next(file)) {
        if (strcmp(file->name, name) == 0) {
            return true;
        }
    }
    return false;
}
