#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "player.h"
#include "ui/list_view.h"
#include "ui/screen.h"
#include "ui/theme.h"

enum {
    LIVE_FOLDERS_ROWS = 11,
    LIVE_FOLDERS_NAME_CAPACITY = PLAYER_NAME_CAPACITY,
    LIVE_FOLDERS_TITLE_CAPACITY = 96,
    LIVE_FOLDERS_MAX_DEPTH = 8
};

typedef struct LiveFoldersConfig {
    Player *player;
    Screen *now_playing;
    const Theme *theme;
} LiveFoldersConfig;

typedef struct LiveFoldersScreen {
    Screen screen;
    LiveFoldersConfig config;
    ListModel model;
    ListView list;
    uint32_t now_ms;
    int depth;
    int selected_stack[LIVE_FOLDERS_MAX_DEPTH];
    int total_dirs;
    int total_files;
    int count;
    int window_first;
    int window_count;
    bool is_dir[LIVE_FOLDERS_ROWS];
    char names[LIVE_FOLDERS_ROWS][LIVE_FOLDERS_NAME_CAPACITY];
    char path[PLAYER_PATH_CAPACITY];
    char title[LIVE_FOLDERS_TITLE_CAPACITY];
} LiveFoldersScreen;

Screen *live_folders_screen_init(LiveFoldersScreen *folders, LiveFoldersConfig config);
Screen *live_folders_screen_open(LiveFoldersScreen *folders);
