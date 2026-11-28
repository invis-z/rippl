#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "library/music_folders.h"
#include "settings_store.h"
#include "ui/choice_screen.h"
#include "ui/list_view.h"
#include "ui/screen.h"
#include "ui/theme.h"
#include "ui/toast.h"

enum {
    FOLDERS_SCREEN_ROWS = FOLDER_ROLES_MAX,
    FOLDER_NAMES_CAPACITY = 512,
    FOLDERS_SUMMARY_CAPACITY = 16
};

typedef struct FoldersConfig {
    SettingsStore *settings;
    Toast *toast;
    bool *rescan_requested;
    const Theme *theme;
} FoldersConfig;

typedef struct FolderRow {
    uint64_t key;
    uint16_t label;
    uint8_t role;
    uint8_t was_role;
    bool has_override;
} FolderRow;

typedef struct FoldersScreen FoldersScreen;

struct FoldersScreen {
    Screen screen;
    FoldersScreen *self;
    FoldersConfig config;
    ListModel model;
    ListView list;
    ChoiceScreen role_choice;
    int editing_folder;
    uint32_t now_ms;
    bool listed;
    bool all_other;
    bool was_all_other;
    int count;
    uint32_t used;
    FolderRow rows[FOLDERS_SCREEN_ROWS];
    char names[FOLDER_NAMES_CAPACITY];
    char summary[FOLDERS_SUMMARY_CAPACITY];
};

Screen *folders_screen_init(FoldersScreen *folders, FoldersConfig config);
ScreenAction folders_screen_open(void *context);
const char *folders_screen_summary(const void *context);
