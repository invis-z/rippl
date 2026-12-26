#include "theme_store.h"

#include <stddef.h>
#include <string.h>

#include "core/crc32.h"
#include "core/string_builder.h"
#include "core/text.h"
#include "default_theme.h"
#include "gfx/pool.h"
#include "hal/system.h"
#include "internal_files.h"
#include "language_files.h"
#include "np_faces/scene.h"

enum {
    PATH_CAPACITY = 64,
    FOLDER_BYTES = 7,
    CODE_BYTES = 2,
    SUFFIX_BYTES = 11,
    TITLE_BYTES = 64,
    NO_BUILTIN = -1,
    SCENES_MOST_BYTES = 6144,
    WORD_BYTES = 4
};

static const char FOLDER[FOLDER_BYTES + 1] = "themes/";
static const char SUFFIX[SUFFIX_BYTES + 1] = ".rippltheme";

typedef struct ThemeMemory {
    ThemePackage package;
    bool active;
    bool own;
    int8_t builtin;
    uint8_t revision;
    uint8_t count;
    bool listed;
    uint8_t language;
    char names[THEME_STORE_FILES][THEME_PACKAGE_NAME_BYTES];
    char titles[THEME_STORE_FILES][TITLE_BYTES];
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

static size_t stem_length(const char *name, size_t folder, size_t capacity)
{
    size_t length = strlen(name);
    if (length <= folder + SUFFIX_BYTES || length - folder - SUFFIX_BYTES >= capacity ||
        memcmp(name, FOLDER, FOLDER_BYTES) != 0 ||
        memcmp(name + length - SUFFIX_BYTES, SUFFIX, SUFFIX_BYTES) != 0) {
        return 0;
    }
    return length - folder - SUFFIX_BYTES;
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

static bool open_file(const char *name, ThemeSource *source)
{
    char path[PATH_CAPACITY];
    InternalFile file;
    StringBuilder builder = string_builder_make(path, sizeof path);
    string_builder_append(&builder, FOLDER);
    string_builder_append(&builder, name);
    string_builder_append(&builder, SUFFIX);
    if (!internal_files_find(path, &file)) {
        return false;
    }
    *source = (ThemeSource){.offset = file.offset, .size = file.size, .builtin = NO_BUILTIN};
    return true;
}

static bool open_builtin(int theme, ThemeSource *source)
{
    source->builtin = theme;
    source->size = theme >= 0 ? hal_system_builtin_theme_size((uint32_t)theme) : 0;
    return source->size > 0;
}

static bool open_worn(const ThemeMemory *block, ThemeSource *source)
{
    return block->own ? open_file(block->package.name, source)
                      : open_builtin(block->builtin, source);
}

static bool read_package(ThemeMemory *block, ThemeSource *source)
{
    uint8_t *file = file_bytes();
    uint32_t held = source->size < THEME_PACKAGE_MAX_BYTES ? source->size : THEME_PACKAGE_MAX_BYTES;
    char worn[THEME_PACKAGE_NAME_BYTES];
    memcpy(worn, block->package.name, sizeof worn);
    if (file == NULL || !theme_source_read(source, 0, file, held) || !decode(block, held)) {
        return false;
    }
    if (source->builtin < 0) {
        memcpy(block->package.name, worn, sizeof worn);
    }
    return true;
}

static bool read_file(ThemeMemory *block, const char *name)
{
    ThemeSource source;
    if (name[0] == '\0' || !open_file(name, &source)) {
        return false;
    }
    if (name != block->package.name) {
        strlcpy(block->package.name, name, THEME_PACKAGE_NAME_BYTES);
    }
    return read_package(block, &source);
}

static bool read_builtin(ThemeMemory *block)
{
    ThemeSource source;
    return open_builtin(block->builtin, &source) && read_package(block, &source);
}

static void apply(ThemeMemory *block, const char *own)
{
    block->own = read_file(block, own);
    block->active = block->own || read_builtin(block);
    theme_assets_reset(&block->assets);
    block->revision++;
}

void theme_store_start(int builtin, const char *name, Language language)
{
    ThemeMemory *block = memory();
    if (block == NULL) {
        return;
    }
    block->count = 0;
    block->listed = false;
    block->language = (uint8_t)language;
    block->builtin = (int8_t)builtin;
    apply(block, name != NULL ? name : "");
}

void theme_store_follow(int builtin)
{
    ThemeMemory *block = memory();
    if (block != NULL && !block->own && block->builtin != builtin) {
        block->builtin = (int8_t)builtin;
        apply(block, "");
    }
}

const ThemePackage *theme_store_package(void)
{
    const ThemeMemory *block = memory();
    return block != NULL && block->active ? &block->package : NULL;
}

bool theme_store_own(void)
{
    const ThemeMemory *block = memory();
    return block != NULL && block->own;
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
    return changed || reread;
}

static ThemePackageScene scene_slot(const ThemePackage *package, int which)
{
    return which == THEME_SCENE_HOME ? package->home_scene : package->scene;
}

bool theme_store_has_scene(int which)
{
    const ThemeMemory *block = memory();
    return block != NULL && block->active && scene_slot(&block->package, which).code_bytes > 0;
}

static uint32_t scene_bytes(ThemePackageScene scene)
{
    uint32_t chrome = (scene.flags & THEME_SCENE_CHROME) != 0 ? THEME_SCENE_CHROME_BYTES : 0;
    return chrome + scene.code_bytes + scene.string_bytes;
}

static uint32_t section_bytes(ThemePackageScene scene)
{
    return (scene_bytes(scene) + WORD_BYTES - 1) / WORD_BYTES * WORD_BYTES;
}

static bool read_scene(ThemeSource *source, ThemePackageScene scene, uint8_t *room)
{
    uint32_t bytes = scene_bytes(scene);
    return bytes == 0 || (theme_source_read(source, scene.offset, room, bytes) &&
                          crc32_ieee(room, bytes) == scene.checksum);
}

static uint32_t scenes_id(const ThemePackage *package)
{
    uint32_t checksums[2] = {package->scene.checksum, package->home_scene.checksum};
    return crc32_ieee(checksums, sizeof checksums);
}

static uint32_t scenes_bytes(const ThemePackage *package)
{
    return section_bytes(package->scene) + section_bytes(package->home_scene);
}

static bool load_scenes(ThemeMemory *block, uint8_t *item)
{
    uint8_t *room = item + SCENE_WORK_BYTES;
    ThemeSource source;
    if (!open_worn(block, &source)) {
        return false;
    }
    bool loaded =
        read_scene(&source, block->package.scene, room) &&
        read_scene(&source, block->package.home_scene, room + section_bytes(block->package.scene));
    return loaded;
}

void theme_store_get_scenes(void)
{
    ThemeMemory *block = memory();
    if (block == NULL || !block->active || scenes_bytes(&block->package) == 0 ||
        scenes_bytes(&block->package) > SCENES_MOST_BYTES) {
        return;
    }
    uint32_t id = scenes_id(&block->package);
    bool there = false;
    uint8_t *room =
        pool_get(POOL_SCENES, id, scenes_bytes(&block->package) + SCENE_WORK_BYTES, &there);
    if (!there && room != NULL && !load_scenes(block, room)) {
        pool_release(POOL_SCENES, id);
    }
}

bool theme_store_scene_whole_screen(int which)
{
    const ThemeMemory *block = memory();
    return theme_store_has_scene(which) &&
           (scene_slot(&block->package, which).flags & THEME_SCENE_WHOLE_SCREEN) != 0;
}

bool theme_store_scene_smooth(int which)
{
    const ThemeMemory *block = memory();
    return theme_store_has_scene(which) &&
           (scene_slot(&block->package, which).flags & THEME_SCENE_SMOOTH) != 0;
}

bool theme_store_scene_landscape(int which)
{
    const ThemeMemory *block = memory();
    uint8_t needed = THEME_SCENE_WHOLE_SCREEN | THEME_SCENE_LANDSCAPE;
    return theme_store_has_scene(which) &&
           (scene_slot(&block->package, which).flags & needed) == needed;
}

bool theme_store_scene(int which, SceneCode *code, const ThemeColors **chrome)
{
    ThemeMemory *block = memory();
    uint8_t *item =
        theme_store_has_scene(which) ? pool_find(POOL_SCENES, scenes_id(&block->package)) : NULL;
    if (item == NULL) {
        return false;
    }
    ThemePackageScene scene = scene_slot(&block->package, which);
    const uint8_t *section = item + SCENE_WORK_BYTES +
                             (which == THEME_SCENE_HOME ? section_bytes(block->package.scene) : 0);
    bool tinted = (scene.flags & THEME_SCENE_CHROME) != 0;
    *chrome = tinted ? (const ThemeColors *)(const void *)section : NULL;
    section += tinted ? THEME_SCENE_CHROME_BYTES : 0;
    void *cache = NULL;
    uint32_t cache_size = 0;
    uint32_t cache_stamp = 0;
    if (which == THEME_SCENE_NOW_PLAYING) {
        cache = theme_assets_spare(&block->package, &cache_size);
        uint32_t key[3] = {hal_system_theme_asset_wipes(), block->revision, scene.checksum};
        cache_stamp = crc32_ieee(key, sizeof key);
    }
    *code = (SceneCode){section,
                        scene.code_bytes,
                        (const char *)section + scene.code_bytes,
                        scene.string_bytes,
                        item,
                        SCENE_WORK_BYTES,
                        cache,
                        cache_size,
                        cache_stamp};
    return true;
}

uint8_t theme_store_revision(void)
{
    const ThemeMemory *block = memory();
    return block != NULL ? block->revision : 0;
}

static void read_titles(ThemeMemory *block, uint32_t files_end)
{
    const char *code = language_files_code((Language)block->language);
    InternalFile link = {.next = files_end};
    char target[INTERNAL_FILE_NAME_CAPACITY];
    while (code[0] != '\0' && internal_files_next_link(&link, target)) {
        const char *title = link.name + FOLDER_BYTES + CODE_BYTES + 1;
        size_t length = stem_length(link.name, FOLDER_BYTES + CODE_BYTES + 1, TITLE_BYTES);
        size_t named = stem_length(target, FOLDER_BYTES, THEME_PACKAGE_NAME_BYTES);
        bool own = memcmp(link.name + FOLDER_BYTES, code, CODE_BYTES) == 0;
        if (length == 0 || named == 0 || title[-1] != '/' ||
            (!own && memcmp(link.name + FOLDER_BYTES, "en", CODE_BYTES) != 0)) {
            continue;
        }
        target[FOLDER_BYTES + named] = '\0';
        for (int index = 0; index < block->count; index++) {
            const char *name = block->names[index];
            if (strcmp(name, target + FOLDER_BYTES) == 0 &&
                (own || strcmp(name, block->titles[index]) == 0)) {
                strlcpy(block->titles[index], title, length + 1);
            }
        }
    }
}

int theme_store_scan(void)
{
    ThemeMemory *block = memory();
    InternalFile file = {0};
    if (block == NULL) {
        return 0;
    }
    block->count = 0;
    uint32_t files_end = 0;
    while (internal_files_next(&file)) {
        size_t length = stem_length(file.name, FOLDER_BYTES, THEME_PACKAGE_NAME_BYTES);
        if (length > 0 && block->count < THEME_STORE_FILES) {
            strlcpy(block->names[block->count], file.name + FOLDER_BYTES, length + 1);
            strlcpy(block->titles[block->count++], file.name + FOLDER_BYTES, length + 1);
        }
        files_end = file.next;
    }
    read_titles(block, files_end);
    block->listed = true;
    return block->count;
}

const char *theme_store_name(int index)
{
    const ThemeMemory *block = memory();
    return block != NULL && index >= 0 && index < block->count ? block->names[index] : "";
}

const char *theme_store_title(const char *name)
{
    const ThemeMemory *block = memory();
    if (block != NULL && !block->listed) {
        (void)theme_store_scan();
    }
    for (int index = 0; block != NULL && index < block->count; index++) {
        if (strcmp(block->names[index], name) == 0) {
            return block->titles[index];
        }
    }
    return name;
}

int theme_store_current(void)
{
    const ThemeMemory *block = memory();
    for (int index = 0; block != NULL && block->own && index < block->count; index++) {
        if (strcmp(block->names[index], block->package.name) == 0) {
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
    return block->own;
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
    return block->own;
}

const char **theme_store_options(void)
{
    ThemeMemory *block = memory();
    return block != NULL ? block->options : NULL;
}
