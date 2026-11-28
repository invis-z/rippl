#include "library/music_folders.h"

#include <stddef.h>

#include "core/hash.h"

FolderRoles folder_roles_defaults(void)
{
    return (FolderRoles){.music_all_other = true, .count = 0};
}

uint64_t folder_roles_key(const char *name)
{
    uint32_t length = 0;
    while (name[length] != '\0') {
        length++;
    }
    return library_path_id(HASH64_START, name, length);
}

FolderRole folder_roles_get(const FolderRoles *roles, uint64_t key, bool *has_entry)
{
    if (has_entry != NULL) {
        *has_entry = false;
    }
    if (roles == NULL) {
        return FOLDER_ROLE_MUSIC;
    }
    for (uint8_t index = 0; index < roles->count; index++) {
        if (roles->entries[index].key == key) {
            if (has_entry != NULL) {
                *has_entry = true;
            }
            return roles->entries[index].role < FOLDER_ROLE_COUNT
                       ? (FolderRole)roles->entries[index].role
                       : FOLDER_ROLE_OFF;
        }
    }
    return roles->music_all_other ? FOLDER_ROLE_MUSIC : FOLDER_ROLE_OFF;
}

FolderRole folder_roles_for_name(const FolderRoles *roles, const char *name)
{
    if (name == NULL || name[0] == '\0' || name[0] == '.') {
        return FOLDER_ROLE_OFF;
    }
    return folder_roles_get(roles, folder_roles_key(name), NULL);
}

bool folder_roles_set(FolderRoles *roles, uint64_t key, FolderRole role)
{
    if (roles == NULL || role >= FOLDER_ROLE_COUNT) {
        return false;
    }
    for (uint8_t index = 0; index < roles->count; index++) {
        if (roles->entries[index].key == key) {
            roles->entries[index].role = (uint8_t)role;
            return true;
        }
    }
    if (roles->count >= FOLDER_ROLES_MAX) {
        return false;
    }
    roles->entries[roles->count++] = (FolderRoleEntry){.key = key, .role = (uint8_t)role};
    return true;
}

void folder_roles_remove(FolderRoles *roles, uint64_t key)
{
    if (roles == NULL) {
        return;
    }
    for (uint8_t index = 0; index < roles->count; index++) {
        if (roles->entries[index].key == key) {
            roles->entries[index] = roles->entries[--roles->count];
            return;
        }
    }
}

MediaType folder_role_media_type(FolderRole role)
{
    if (role == FOLDER_ROLE_AUDIOBOOKS) {
        return MEDIA_AUDIOBOOK;
    }
    if (role == FOLDER_ROLE_PODCASTS) {
        return MEDIA_PODCAST;
    }
    return MEDIA_MUSIC;
}

bool folder_roles_skips(const FolderRoles *roles, const char *folder, const char *name)
{
    if (roles == NULL || folder[0] != '/' || folder[1] != '\0') {
        return false;
    }
    return folder_roles_for_name(roles, name) == FOLDER_ROLE_OFF;
}
