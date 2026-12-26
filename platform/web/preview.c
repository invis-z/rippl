#define _XOPEN_SOURCE 700

#include <emscripten/emscripten.h>
#include <ftw.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app/app.h"
#include "app_internal.h"
#include "app_state.h"
#include "fake_hal.h"
#include "fixture_library.h"
#include "hal/display.h"
#include "library/store_layout.h"
#include "library_store.h"
#include "memory_source.h"
#include "preview.h"
#include "settings/settings.h"
#include "settings_store.h"
#include "sim_glyphs.h"
#include "theme_store.h"

enum {
    START_MS = 1000,
    BATTERY_PERCENT = 80,
    BATTERY_MILLIVOLTS = 3900,
    SAMPLE_RATE = 44100,
    SAMPLE_BITS = 16,
    BITRATE_KBPS = 912,
    BEAT_MS = 600,
    LOUD = 240,
    RED_SHIFT = 11,
    GREEN_SHIFT = 5,
    RED_MASK = 0x1F,
    GREEN_MASK = 0x3F,
    BLUE_MASK = 0x1F,
    OPEN_FOLDERS = 8,
    PIXELS = HAL_DISPLAY_LONG_SIDE * HAL_DISPLAY_SHORT_SIDE,
    STATUS_FIELDS = 6,
    LAYOUT_FIELDS = 5
};

static const char DEMO_LIBRARY[] = "/demo/library.db";
static const char DEMO_COVERS[] = "/demo/covers.bin";
static const char DEMO_CARD[] = "/demo/card";
static const char THEME_NAME[] = "Preview";

typedef struct Blob {
    uint8_t *bytes;
    uint32_t size;
} Blob;

typedef struct DemoCovers {
    const uint8_t *present;
    const uint8_t *records;
    uint32_t albums;
} DemoCovers;

static Blob library_bytes;
static Blob covers_bytes;
static Blob theme;
static char theme_path[128];
static uint8_t settings_bytes[SETTINGS_FILE_SIZE];
static uint32_t pixels[PIXELS];
static uint32_t now_ms = START_MS;
static uint32_t position_ms;
static int plays_seen;
static int seeks_seen;
static bool at_end;
static HalBattery battery = {
    .known = true, .percent = BATTERY_PERCENT, .millivolts = BATTERY_MILLIVOLTS};

static Blob read_whole(const char *path)
{
    Blob blob = {0};
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        return blob;
    }
    long size = fseek(file, 0, SEEK_END) == 0 ? ftell(file) : -1;
    uint8_t *bytes = size > 0 ? malloc((size_t)size) : NULL;
    if (bytes != NULL && fseek(file, 0, SEEK_SET) == 0 &&
        fread(bytes, 1, (size_t)size, file) == (size_t)size) {
        blob = (Blob){bytes, (uint32_t)size};
    } else {
        free(bytes);
    }
    fclose(file);
    return blob;
}

static uint32_t read_u32(const uint8_t *bytes)
{
    return (uint32_t)bytes[0] | (uint32_t)bytes[1] << 8 | (uint32_t)bytes[2] << 16 |
           (uint32_t)bytes[3] << 24;
}

static bool demo_cover(void *context, uint32_t album, uint8_t *out)
{
    const DemoCovers *covers = context;
    if (album >= covers->albums || covers->present[album] == 0) {
        return false;
    }
    uint32_t slot = 0;
    for (uint32_t before = 0; before < album; before++) {
        slot += covers->present[before];
    }
    memcpy(out, covers->records + (size_t)slot * FIXTURE_COVER_BYTES, FIXTURE_COVER_BYTES);
    return true;
}

static void install_library(void)
{
    static SegmentStore store;
    static MemorySource memory;
    static Library library;
    segment_store_open(&store, library_store_files());
    segment_store_begin(&store);
    segment_store_start(&store, LIBRARY_STREAM_INDEX, SEGMENT_POOL_LIBRARY);
    (void)segment_store_append(&store, LIBRARY_STREAM_INDEX, library_bytes.bytes,
                               library_bytes.size);
    segment_store_set_region(
        &store, LIBRARY_REGION_INDEX,
        (SegmentRegion){.stream = LIBRARY_STREAM_INDEX, .offset = 0, .length = library_bytes.size});
    (void)segment_store_commit(&store);
    if (covers_bytes.size < 4) {
        return;
    }
    DemoCovers covers = {.albums = read_u32(covers_bytes.bytes)};
    covers.present = covers_bytes.bytes + 4;
    covers.records = covers.present + covers.albums;
    memory = (MemorySource){.bytes = library_bytes.bytes, .size = library_bytes.size};
    library_open(&library, memory_source(&memory), library_bytes.size);
    segment_store_open(&store, library_store_files());
    (void)fixture_covers_install(&store, &library, demo_cover, &covers);
}

static int add_card_file(const char *path, const struct stat *info, int kind, struct FTW *place)
{
    (void)info;
    (void)place;
    if (kind == FTW_F) {
        Blob blob = read_whole(path);
        fake_hal_add_file(path + strlen(DEMO_CARD), blob.bytes, blob.size);
    }
    return 0;
}

EMSCRIPTEN_KEEPALIVE int preview_theme(const uint8_t *bytes, uint32_t size)
{
    free(theme.bytes);
    theme = (Blob){malloc(size > 0 ? size : 1), size};
    if (theme.bytes == NULL) {
        theme.size = 0;
        return 0;
    }
    memcpy(theme.bytes, bytes, size);
    return 1;
}

EMSCRIPTEN_KEEPALIVE void preview_battery(int percent, int charging)
{
    battery.percent = (uint8_t)percent;
    battery.charging = charging != 0;
    fake_hal_set_battery(battery);
}

EMSCRIPTEN_KEEPALIVE int preview_start(int orientation, int accent, int volume, int shuffle,
                                       int repeat)
{
    if (library_bytes.bytes == NULL) {
        library_bytes = read_whole(DEMO_LIBRARY);
        covers_bytes = read_whole(DEMO_COVERS);
        (void)sim_glyphs_attach();
    }
    Settings settings = settings_defaults();
    settings.orientation = (Orientation)orientation;
    settings.options[OPTION_ACCENT] = (uint8_t)accent;
    settings.screen_timeout = SCREEN_TIMEOUT_OPTION_COUNT - 1;
    settings.auto_off = 0;
    settings.volume = (uint8_t)(volume < 0                     ? settings.volume
                                : volume > SETTINGS_VOLUME_MAX ? SETTINGS_VOLUME_MAX
                                                               : volume);
    settings.shuffle = (ShuffleMode)shuffle;
    settings.repeat = (RepeatMode)repeat;
    if (theme.size > 0) {
        snprintf(settings.theme_name, sizeof settings.theme_name, "%s", THEME_NAME);
    }
    settings_encode(&settings, settings_bytes);
    fake_hal_reset();
    fake_hal_set_battery(battery);
    fake_hal_add_file(SETTINGS_STORE_PATH, settings_bytes, sizeof settings_bytes);
    install_library();
    (void)nftw(DEMO_CARD, add_card_file, OPEN_FOLDERS, FTW_PHYS);
    if (theme.size > 0) {
        snprintf(theme_path, sizeof theme_path, "themes/%s.rippltheme", THEME_NAME);
        fake_hal_add_internal_file(theme_path, theme.bytes, theme.size);
    }
    now_ms = START_MS;
    fake_hal_set_milliseconds(now_ms);
    position_ms = 0;
    plays_seen = 0;
    seeks_seen = 0;
    app_start();
    return theme.size == 0 || theme_store_wear(THEME_NAME) ? 1 : 0;
}

EMSCRIPTEN_KEEPALIVE int preview_change(const uint8_t *bytes, uint32_t size)
{
    uint8_t *before = theme.bytes;
    bool shown = theme.size > 0 && theme_path[0] != '\0';
    theme = (Blob){NULL, 0};
    if (preview_theme(bytes, size) == 0 || !shown) {
        free(before);
        return 0;
    }
    fake_hal_drop_internal_files();
    fake_hal_add_internal_file(theme_path, theme.bytes, theme.size);
    free(before);
    return theme_store_wear(THEME_NAME) ? 1 : 0;
}

static void follow_playback(uint32_t elapsed_ms)
{
    if (fake_hal_audio_play_count() != plays_seen) {
        plays_seen = fake_hal_audio_play_count();
        position_ms = fake_hal_audio_play_start();
        at_end = false;
        fake_hal_audio_set_format((HalAudioFormat){.codec = HAL_AUDIO_CODEC_FLAC,
                                                   .sample_rate = SAMPLE_RATE,
                                                   .bits_per_sample = SAMPLE_BITS,
                                                   .channels = 2,
                                                   .bitrate_kbps = BITRATE_KBPS,
                                                   .equalized_rate = SAMPLE_RATE});
    }
    if (fake_hal_audio_seek_count() != seeks_seen) {
        seeks_seen = fake_hal_audio_seek_count();
        position_ms = fake_hal_audio_last_seek();
        at_end = false;
    }
    PlayerStatus status = app_player_status();
    if (status.state != PLAYER_PLAYING) {
        return;
    }
    position_ms += elapsed_ms;
    if (status.duration_ms > 0 && position_ms >= status.duration_ms) {
        if (at_end) {
            position_ms = status.duration_ms - 1;
        } else {
            position_ms = 0;
            fake_hal_audio_finish_track();
        }
    }
    fake_hal_audio_set_position(position_ms);
    uint32_t since_beat = position_ms % BEAT_MS;
    fake_hal_audio_set_loudness((uint8_t)(LOUD - since_beat * LOUD / BEAT_MS));
}

EMSCRIPTEN_KEEPALIVE void preview_step(uint32_t elapsed_ms)
{
    now_ms += elapsed_ms;
    fake_hal_set_milliseconds(now_ms);
    follow_playback(elapsed_ms);
    app_step();
}

EMSCRIPTEN_KEEPALIVE void preview_swap_volume(int swapped)
{
    app.settings.settings.options[OPTION_VOLUME_KEYS] = swapped != 0;
}

EMSCRIPTEN_KEEPALIVE void preview_key(int key, int pressed)
{
    fake_hal_queue_transition((Key)key, pressed != 0, now_ms);
}

EMSCRIPTEN_KEEPALIVE void preview_seek(uint32_t position)
{
    uint32_t duration = app_player_status().duration_ms;
    at_end = duration > 0 && position + 1 >= duration;
    position_ms = position;
    fake_hal_audio_set_position(position_ms);
}

EMSCRIPTEN_KEEPALIVE void preview_skip(int direction)
{
    player_skip(&app.player, direction);
    app.screens.now_playing.feedback =
        direction > 0 ? NOW_PLAYING_FEEDBACK_NEXT : NOW_PLAYING_FEEDBACK_PREVIOUS;
    app.screens.now_playing.feedback_started_ms = now_ms;
}

EMSCRIPTEN_KEEPALIVE void preview_silence(void)
{
    player_release_output(&app.player);
    app.player.state = PLAYER_IDLE;
    app.player.loaded = false;
    app.player.has_next = false;
    app.player.has_track = false;
}

EMSCRIPTEN_KEEPALIVE void preview_toggle(void)
{
    player_toggle_pause(&app.player);
}

EMSCRIPTEN_KEEPALIVE void preview_modes(int shuffle, int repeat)
{
    player_set_shuffle(&app.player, (ShuffleMode)shuffle, now_ms);
    player_set_repeat(&app.player, (RepeatMode)repeat);
}

EMSCRIPTEN_KEEPALIVE void preview_volume(int volume)
{
    player_change_volume(&app.player, volume - (int)app_player_status().volume);
}

EMSCRIPTEN_KEEPALIVE int preview_place(void)
{
    return (int)app_player_status().place.number;
}

EMSCRIPTEN_KEEPALIVE const char *preview_song(void)
{
    return app.screens.now_playing.title;
}

EMSCRIPTEN_KEEPALIVE const char *preview_album(void)
{
    return app.screens.now_playing.album;
}

static bool portrait(void)
{
    return fake_hal_display_rotation() != HAL_DISPLAY_LANDSCAPE;
}

EMSCRIPTEN_KEEPALIVE int preview_width(void)
{
    return portrait() ? HAL_DISPLAY_SHORT_SIDE : HAL_DISPLAY_LONG_SIDE;
}

EMSCRIPTEN_KEEPALIVE int preview_height(void)
{
    return portrait() ? HAL_DISPLAY_LONG_SIDE : HAL_DISPLAY_SHORT_SIDE;
}

static uint32_t widened(uint32_t value, uint32_t bits)
{
    return value << (8 - bits) | value >> (2 * bits - 8);
}

static uint32_t opaque(uint16_t color)
{
    uint32_t red = widened((uint32_t)color >> RED_SHIFT & RED_MASK, 5);
    uint32_t green = widened((uint32_t)color >> GREEN_SHIFT & GREEN_MASK, 6);
    uint32_t blue = widened((uint32_t)color & BLUE_MASK, 5);
    return 0xFF000000u | blue << 16 | green << 8 | red;
}

EMSCRIPTEN_KEEPALIVE const uint32_t *preview_pixels(void)
{
    int width = preview_width();
    int height = preview_height();
    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {
            pixels[y * width + x] = opaque(fake_hal_pixel(x, y));
        }
    }
    return pixels;
}

EMSCRIPTEN_KEEPALIVE int preview_status(int32_t *out)
{
    PlayerStatus status = app_player_status();
    out[0] = (int32_t)status.state;
    out[1] = (int32_t)status.position_ms;
    out[2] = (int32_t)status.duration_ms;
    out[3] = (int32_t)status.volume;
    out[4] = (int32_t)status.shuffle;
    out[5] = (int32_t)status.repeat;
    return STATUS_FIELDS;
}

EMSCRIPTEN_KEEPALIVE int preview_spacing(int32_t *out)
{
    const ThemeMetrics *metrics = &app.theme.metrics;
    int count = 0;
#define THEME_SPACING(id, name, least, most) out[count++] = metrics->name;
#include "ui/theme_spacing.def"
#undef THEME_SPACING
    return count;
}

EMSCRIPTEN_KEEPALIVE int preview_layout(int32_t *out)
{
    ThemeLayout layout;
    now_playing_builtin_layout(&app.screens.now_playing, &layout);
    for (int id = 0; id < THEME_LAYOUT_COUNT; id++) {
        ThemeLayoutBox box = layout.boxes[id];
        int32_t values[LAYOUT_FIELDS] = {box.x, box.y, box.width, box.height, box.align};
        memcpy(out + (size_t)id * LAYOUT_FIELDS, values, sizeof values);
    }
    return THEME_LAYOUT_COUNT;
}

EMSCRIPTEN_KEEPALIVE const char *preview_title(void)
{
    return app_screen_title();
}

EMSCRIPTEN_KEEPALIVE int preview_depth(void)
{
    return app_screen_depth();
}
