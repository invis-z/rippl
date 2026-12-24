#pragma once

#include <stdbool.h>
#include <stdint.h>

enum {
    INTERNAL_FILE_NAME_CAPACITY = 101
};

typedef struct InternalFile {
    uint32_t offset;
    uint32_t size;
    uint32_t next;
    char name[INTERNAL_FILE_NAME_CAPACITY];
} InternalFile;

bool internal_files_next(InternalFile *file);
bool internal_files_next_link(InternalFile *link, char target[INTERNAL_FILE_NAME_CAPACITY]);
bool internal_files_find(const char *name, InternalFile *file);
