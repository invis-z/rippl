#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "library/library.h"

typedef enum FolderRole {
    FOLDER_ROLE_OFF = 0,
    FOLDER_ROLE_MUSIC = 1,
    FOLDER_ROLE_AUDIOBOOKS = 2,
    FOLDER_ROLE_PODCASTS = 3,
    FOLDER_ROLE_COUNT = 4
} FolderRole;

enum {
    FOLDER_ROLES_MAX = 32
};

typedef struct FolderRoleEntry {
    uint64_t key;
    uint8_t role;
} FolderRoleEntry;

typedef struct FolderRoles {
    bool music_all_other;
    uint8_t count;
    FolderRoleEntry entries[FOLDER_ROLES_MAX];
} FolderRoles;

FolderRoles folder_roles_defaults(void);
uint64_t folder_roles_key(const char *name);
FolderRole folder_roles_get(const FolderRoles *roles, uint64_t key, bool *has_entry);
FolderRole folder_roles_for_name(const FolderRoles *roles, const char *name);
bool folder_roles_set(FolderRoles *roles, uint64_t key, FolderRole role);
void folder_roles_remove(FolderRoles *roles, uint64_t key);
MediaType folder_role_media_type(FolderRole role);
bool folder_roles_skips(const FolderRoles *roles, const char *folder, const char *name);
