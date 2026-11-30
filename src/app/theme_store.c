#include "theme_store.h"

#include <stddef.h>

#include "core/string_builder.h"
#include "core/text.h"
#include "core/volume_path.h"
#include "default_theme.h"
#include "hal/storage.h"
#include "hal/system.h"

enum {
    PATH_CAPACITY = 64,
    SUFFIX_BYTES = 11,
    CASE_BIT = 0x20,
    NO_BUILTIN = -1
};

const char THEME_STORE_FOLDER[] = "/" VOLUME_INTERNAL_NAME "/Themes";

static const char SUFFIX[SUFFIX_BYTES + 1] = ".rippltheme";

typedef struct ThemeMemory {
    ThemePackage package;
    bool active;
    bool card;
    int8_t builtin;
    uint8_t revision;
    uint8_t count;
    char names[THEME_STORE_FILES][THEME_PACKAGE_NAME_BYTES];
    const char *options[THEME_STORE_OPTIONS];
    ThemeIcons icons;
    ThemeAssets assets;
    uint32_t file_wipes;
    bool file_ready;
} ThemeMemory;

_Static_assert(sizeof(ThemeMemory) <= HAL_THEME_MEMORY_BYTES,
               "the theme memory the platform hands over holds the store");

_Static_assert((int)HAL_THEME_FILE_BYTES >= (int)THEME_PACKAGE_MAX_BYTES,
               "a theme's head fits its place in Buffer RAM");

static uint8_t *file_bytes(void)
{
    uint32_t size = 0;
    uint8_t *bytes = hal_system_theme_file(&size);
    return size >= THEME_PACKAGE_MAX_BYTES ? bytes : NULL;
}

static ThemeMemory *memory(void)
{
    uint32_t size = 0;
    ThemeMemory *block = hal_system_theme_memory(&size);
    return size >= sizeof(ThemeMemory) ? block : NULL;
}

static void copy_name(char *target, const char *source, size_t length)
{
    bool ended = false;
    for (size_t index = 0; index < THEME_PACKAGE_NAME_BYTES; index++) {
        ended = ended || index >= length || source[index] == '\0';
        target[index] = ended ? '\0' : source[index];
    }
}

static size_t stem_length(const char *file)
{
    size_t length = 0;
    while (file[length] != '\0') {
        length++;
    }
    if (length <= SUFFIX_BYTES || length - SUFFIX_BYTES >= THEME_PACKAGE_NAME_BYTES) {
        return 0;
    }
    for (size_t index = 0; index < SUFFIX_BYTES; index++) {
        char letter = file[length - SUFFIX_BYTES + index];
        if ((letter | (index > 0 ? CASE_BIT : 0)) != SUFFIX[index]) {
            return 0;
        }
    }
    return length - SUFFIX_BYTES;
}

static bool decode(ThemeMemory *block, uint32_t size)
{
    ThemePackage decoded = {.colors = DEFAULT_THEME_DARK_COLORS, .boxes = THEME_STANDARD_BOXES};
    uint8_t *file = file_bytes();
    if (file == NULL || !theme_package_decode(file, size, &decoded)) {
        return false;
    }
    for (int id = 0; id < THEME_ICON_COUNT; id++) {
        ThemePackageIcon icon = decoded.icons[id];
        const uint8_t *levels = icon.width > 0 ? file + icon.offset : NULL;
        block->icons.masks[id] = (IconMask){levels, icon.width, icon.height};
    }
    block->package = decoded;
    block->file_wipes = hal_system_theme_asset_wipes();
    block->file_ready = true;
    return true;
}

static bool open_card(const char *name, ThemeSource *source)
{
    char path[PATH_CAPACITY];
    StringBuilder builder = string_builder_make(path, sizeof path);
    string_builder_append(&builder, THEME_STORE_FOLDER);
    string_builder_append_char(&builder, '/');
    string_builder_append(&builder, name);
    string_builder_append(&builder, SUFFIX);
    source->builtin = NO_BUILTIN;
    if (!hal_file_open(&source->file, path)) {
        return false;
    }
    source->size = source->file.size;
    return true;
}

static bool open_builtin(int theme, ThemeSource *source)
{
    source->builtin = theme;
    source->size = theme >= 0 ? hal_system_builtin_theme_size((uint32_t)theme) : 0;
    return source->size > 0;
}

static void close_source(ThemeSource *source)
{
    if (source->builtin == NO_BUILTIN) {
        hal_file_close(&source->file);
    }
}

static bool open_worn(const ThemeMemory *block, ThemeSource *source)
{
    return block->card ? open_card(block->package.name, source)
                       : open_builtin(block->builtin, source);
}

static bool read_package(ThemeMemory *block, ThemeSource *source)
{
    uint8_t *file = file_bytes();
    uint32_t held = source->size < THEME_PACKAGE_MAX_BYTES ? source->size : THEME_PACKAGE_MAX_BYTES;
    bool read = file != NULL && theme_source_read(source, 0, file, held);
    close_source(source);
    return read && decode(block, held);
}

static bool read_card(ThemeMemory *block, const char *name)
{
    ThemeSource source;
    if (name[0] == '\0' || !open_card(name, &source) || !read_package(block, &source)) {
        return false;
    }
    copy_name(block->package.name, name, THEME_PACKAGE_NAME_BYTES - 1);
    return true;
}

static bool read_builtin(ThemeMemory *block)
{
    ThemeSource source;
    return open_builtin(block->builtin, &source) && read_package(block, &source);
}

static void apply(ThemeMemory *block, const char *card)
{
    block->card = read_card(block, card);
    block->active = block->card || read_builtin(block);
    theme_assets_reset(&block->assets);
    block->revision++;
}

void theme_store_start(int builtin, const char *name)
{
    ThemeMemory *block = memory();
    if (block == NULL) {
        return;
    }
    block->count = 0;
    block->builtin = (int8_t)builtin;
    apply(block, name != NULL ? name : "");
}

void theme_store_follow(int builtin)
{
    ThemeMemory *block = memory();
    if (block != NULL && !block->card && block->builtin != builtin) {
        block->builtin = (int8_t)builtin;
        apply(block, "");
    }
}

const ThemePackage *theme_store_package(void)
{
    const ThemeMemory *block = memory();
    return block != NULL && block->active ? &block->package : NULL;
}

bool theme_store_card(void)
{
    const ThemeMemory *block = memory();
    return block != NULL && block->card;
}

const char *theme_store_accent_name(int index)
{
    ThemeMemory *block = memory();
    const uint8_t *file = file_bytes();
    if (block == NULL || file == NULL || !block->active || !block->file_ready || index < 0 ||
        index >= block->package.accent_count) {
        return "";
    }
    const char *name = (const char *)file + block->package.accents_at +
                       (uint32_t)index * THEME_PACKAGE_ACCENT_BYTES + THEME_ACCENT_NAME_FIELD;
    return name[THEME_ACCENT_NAME_BYTES - 1] == '\0' ? name : "";
}

const ThemeIcons *theme_store_icons(void)
{
    const ThemeMemory *block = memory();
    return block != NULL && block->active ? &block->icons : NULL;
}

const Wallpaper *theme_store_wallpaper(bool portrait)
{
    ThemeMemory *block = memory();
    if (block == NULL || !block->active) {
        return NULL;
    }
    return theme_assets_wallpaper(&block->assets, &block->package, portrait);
}

void theme_store_watch_assets(void)
{
    ThemeMemory *block = memory();
    if (block == NULL || !block->active) {
        return;
    }
    theme_assets_watch(&block->assets);
    if (block->file_ready && block->file_wipes != hal_system_theme_asset_wipes()) {
        block->file_ready = false;
        block->icons = (ThemeIcons){0};
    }
}

bool theme_store_tend_assets(void)
{
    theme_store_watch_assets();
    ThemeMemory *block = memory();
    ThemeSource source;
    if (block == NULL || !block->active ||
        (block->file_ready && !theme_assets_wanted(&block->assets))) {
        return false;
    }
    bool reread = !block->file_ready && open_worn(block, &source) && read_package(block, &source);
    if (!theme_assets_wanted(&block->assets) || !open_worn(block, &source)) {
        return reread;
    }
    bool changed = theme_assets_tend(&block->assets, &block->package, &source);
    close_source(&source);
    return changed || reread;
}

uint8_t theme_store_revision(void)
{
    const ThemeMemory *block = memory();
    return block != NULL ? block->revision : 0;
}

static void note_file(ThemeMemory *block, const HalDirEntry *entry)
{
    size_t length = entry->directory || entry->hidden ? 0 : stem_length(entry->name);
    if (length > 0 && block->count < THEME_STORE_FILES) {
        copy_name(block->names[block->count], entry->name, length);
        block->count++;
    }
}

int theme_store_scan(void)
{
    ThemeMemory *block = memory();
    HalDir dir;
    HalDirEntry entry;
    if (block == NULL) {
        return 0;
    }
    block->count = 0;
    if (!hal_dir_open(&dir, THEME_STORE_FOLDER)) {
        return 0;
    }
    while (block->count < THEME_STORE_FILES && hal_dir_next(&dir, &entry)) {
        note_file(block, &entry);
    }
    hal_dir_close(&dir);
    return block->count;
}

const char *theme_store_name(int index)
{
    const ThemeMemory *block = memory();
    return block != NULL && index >= 0 && index < block->count ? block->names[index] : "";
}

int theme_store_current(void)
{
    const ThemeMemory *block = memory();
    for (int index = 0; block != NULL && block->card && index < block->count; index++) {
        if (text_same(block->names[index], block->package.name)) {
            return index;
        }
    }
    return THEME_STORE_NONE;
}

bool theme_store_choose(int index)
{
    ThemeMemory *block = memory();
    if (block == NULL) {
        return false;
    }
    apply(block, theme_store_name(index));
    return block->card;
}

void theme_store_choose_builtin(int builtin)
{
    ThemeMemory *block = memory();
    if (block == NULL) {
        return;
    }
    block->builtin = (int8_t)builtin;
    apply(block, "");
}

bool theme_store_wear(const char *name)
{
    ThemeMemory *block = memory();
    if (block == NULL) {
        return false;
    }
    apply(block, name);
    return block->card;
}

const char **theme_store_options(void)
{
    ThemeMemory *block = memory();
    return block != NULL ? block->options : NULL;
}
