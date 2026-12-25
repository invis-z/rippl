#include "settings/settings.h"

#include <stddef.h>

#include "core/bytes.h"
#include "core/record.h"

enum {
    VERSION = 1,
    MAGIC_SIZE = 4,
    VERSION_FIELD = 4,
    FLAGS_FIELD = 5,
    EXTRA_FIELD = 6,
    SEQUENCE_FIELD = 8,
    CORE_FIELD = 12,
    OPTIONS_FIELD = 28,
    THEME_NAME_FIELD = 52,
    EQ_PRESET_FIELD = 76,
    EQ_NAME_FIELD = 80,
    BT_ENABLED_FIELD = 144,
    BT_COUNT_FIELD = 145,
    BT_DEVICES_FIELD = 148,
    BT_DEVICE_BYTES = SETTINGS_BT_ADDRESS_SIZE + SETTINGS_BT_NAME_CAPACITY,
    MUSIC_ALL_OTHER_FIELD = 376,
    FOLDER_ROLE_COUNT_FIELD = 377,
    FOLDER_ROLES_FIELD = 384,
    FOLDER_ROLE_BYTES = 12,
    CRC_FIELD = SETTINGS_SLOT_SIZE - 4,
    STORED_HIRES_DAC = 2,
    DEFAULT_BRIGHTNESS = 7,
    DEFAULT_TIMEOUT_OPTION = 2,
    DEFAULT_VOLUME = 40,
    DEFAULT_AUTO_OFF_OPTION = 2,
    MILLISECONDS_PER_MINUTE = 60000,
    MILLISECONDS_PER_SECOND = 1000,
    BITS_PER_BYTE = 8
};

static const uint8_t MAGIC[MAGIC_SIZE] = {'R', 'P', 'S', 'T'};
static const uint16_t TIMEOUT_SECONDS[SCREEN_TIMEOUT_OPTION_COUNT] = {10, 20, 30, 60, 120, 300, 0};
static const uint8_t SLEEP_MINUTES[SLEEP_TIMER_OPTION_COUNT] = {0, 15, 30, 45, 60, 90, 120};
static const uint8_t AUTO_OFF_MINUTES[AUTO_OFF_OPTION_COUNT] = {0, 1, 5, 10};
static const uint8_t ANIMATION_PERCENT[ANIMATION_SPEED_COUNT] = {100, 150, 60};
static const uint8_t OPTION_COUNTS[SETTINGS_OPTION_COUNT] = {
    [OPTION_BATTERY] = 2,
    [OPTION_VOLUME_KEYS] = 2,
    [OPTION_ROCKER] = ROCKER_MODE_COUNT,
    [OPTION_MENU_KEY] = 2,
    [OPTION_ACCENT] = ACCENT_COUNT,
    [OPTION_HIGHLIGHT] = 2,
    [OPTION_COVER_ORDER] = 2,
    [OPTION_ARTIST_VIEW] = 2,
    [OPTION_COVER_FLOW_COVERS] = 2,
    [OPTION_ANIMATION_SPEED] = ANIMATION_SPEED_COUNT,
    [OPTION_CLOCK] = 2,
    [OPTION_USB_PROMPT] = 2,
    [OPTION_TIME_ZONE] = TIME_ZONE_OPTION_COUNT,
    [OPTION_THEME] = THEME_COUNT,
    [OPTION_LYRICS] = 2,
    [OPTION_STATUS_BAR] = 2,
    [OPTION_POWER_ON] = 2,
    [OPTION_PLAY_MODE_ICONS] = 2,
    [OPTION_DRE] = DRE_MODE_COUNT,
    [OPTION_DAYLIGHT] = DAYLIGHT_CHOICE_COUNT,
    [OPTION_DEBUG_LOG] = 2,
    [OPTION_DIAGNOSTICS] = 2,
    [OPTION_ALWAYS_UAC1] = 2,
    [OPTION_WIDE_EQUALIZER] = 2};

_Static_assert((int)SETTINGS_OPTION_COUNT <= (int)SETTINGS_OPTIONS_CAPACITY, "options fit in slot");
_Static_assert(BT_DEVICES_FIELD + SETTINGS_BT_DEVICES_MAX * BT_DEVICE_BYTES ==
                   MUSIC_ALL_OTHER_FIELD,
               "BT devices end at 376");
_Static_assert(FOLDER_ROLES_FIELD + FOLDER_ROLES_MAX * FOLDER_ROLE_BYTES == 768,
               "folder roles end at 768");

Settings settings_defaults(void)
{
    return (Settings){
        .brightness = DEFAULT_BRIGHTNESS,
        .screen_timeout = DEFAULT_TIMEOUT_OPTION,
        .gain = GAIN_LOW,
        .output = OUTPUT_AUTO,
        .start_screen = START_MAIN_MENU,
        .shuffle = SHUFFLE_OFF,
        .repeat = REPEAT_OFF,
        .volume = DEFAULT_VOLUME,
        .auto_off = DEFAULT_AUTO_OFF_OPTION,
        .usb_mode = USB_MODE_STORAGE,
        .dac_volume = SETTINGS_DEFAULT_DAC_VOLUME,
        .orientation = ORIENTATION_LANDSCAPE,
        .language = LANGUAGE_ENGLISH,
        .filter = 0,
        .balance = SETTINGS_BALANCE_CENTER,
        .folder_roles = folder_roles_defaults(),
    };
}

uint32_t settings_timeout_option_seconds(int option)
{
    return option >= 0 && option < SCREEN_TIMEOUT_OPTION_COUNT ? TIMEOUT_SECONDS[option] : 0;
}

uint32_t settings_sleep_option_minutes(int option)
{
    return option >= 0 && option < SLEEP_TIMER_OPTION_COUNT ? SLEEP_MINUTES[option] : 0;
}

uint32_t settings_screen_timeout_ms(const Settings *settings)
{
    return settings_timeout_option_seconds(settings->screen_timeout) * MILLISECONDS_PER_SECOND;
}

uint32_t settings_auto_off_option_minutes(int option)
{
    return option >= 0 && option < AUTO_OFF_OPTION_COUNT ? AUTO_OFF_MINUTES[option] : 0;
}

uint32_t settings_auto_off_ms(const Settings *settings)
{
    return settings_auto_off_option_minutes(settings->auto_off) * MILLISECONDS_PER_MINUTE;
}

uint32_t settings_animation_ms(const uint8_t *options, uint32_t normal_ms)
{
    uint8_t speed = options != NULL ? options[OPTION_ANIMATION_SPEED] : ANIMATION_NORMAL;
    uint32_t percent = speed < ANIMATION_SPEED_COUNT ? ANIMATION_PERCENT[speed] : 100;
    return normal_ms * percent / 100;
}

uint8_t settings_option_count(SettingOption option)
{
    return option < SETTINGS_OPTION_COUNT ? OPTION_COUNTS[option] : 0;
}

static void put_u64(uint8_t *bytes, uint32_t offset, uint64_t value)
{
    bytes_put32_at(bytes, offset, (uint32_t)value);
    bytes_put32_at(bytes, offset + 4, (uint32_t)(value >> 32));
}

static uint64_t get_u64(const uint8_t *bytes, uint32_t offset)
{
    return (uint64_t)bytes_get32_at(bytes, offset + 4) << 32 | bytes_get32_at(bytes, offset);
}

static void copy_string(uint8_t *dst, const char *src, uint32_t capacity)
{
    uint32_t index = 0;
    for (; index + 1 < capacity && src[index] != '\0'; index++) {
        dst[index] = (uint8_t)src[index];
    }
    dst[index] = 0;
}

static void read_string(char *dst, const uint8_t *src, uint32_t capacity)
{
    uint32_t index = 0;
    for (; index + 1 < capacity && src[index] != 0; index++) {
        dst[index] = (char)src[index];
    }
    dst[index] = '\0';
}

void settings_encode_slot(const Settings *settings, uint32_t sequence, uint8_t *slot)
{
    for (uint32_t index = 0; index < SETTINGS_SLOT_SIZE; index++) {
        slot[index] = index < MAGIC_SIZE ? MAGIC[index] : 0;
    }
    slot[VERSION_FIELD] = VERSION;
    slot[FLAGS_FIELD] = 0;
    bytes_put16_at(slot, EXTRA_FIELD, 0);
    bytes_put32_at(slot, SEQUENCE_FIELD, sequence);
    slot[CORE_FIELD + 0] = settings->brightness;
    slot[CORE_FIELD + 1] = settings->screen_timeout;
    slot[CORE_FIELD + 2] = (uint8_t)settings->gain;
    slot[CORE_FIELD + 3] = (uint8_t)settings->output;
    slot[CORE_FIELD + 4] = (uint8_t)settings->start_screen;
    slot[CORE_FIELD + 5] = (uint8_t)settings->shuffle;
    slot[CORE_FIELD + 6] = (uint8_t)settings->repeat;
    slot[CORE_FIELD + 7] = settings->volume;
    slot[CORE_FIELD + 8] = settings->auto_off;
    slot[CORE_FIELD + 9] = (uint8_t)settings->usb_mode;
    slot[CORE_FIELD + 10] = settings->dac_volume;
    slot[CORE_FIELD + 11] = (uint8_t)settings->orientation;
    slot[CORE_FIELD + 12] = (uint8_t)settings->language;
    slot[CORE_FIELD + 13] = settings->filter;
    slot[CORE_FIELD + 14] = settings->balance;
    slot[CORE_FIELD + 15] = 0;
    for (int option = 0; option < SETTINGS_OPTION_COUNT; option++) {
        slot[OPTIONS_FIELD + option] = settings->options[option];
    }
    copy_string(slot + THEME_NAME_FIELD, settings->theme_name, SETTINGS_THEME_NAME_CAPACITY);
    slot[EQ_PRESET_FIELD] = settings->eq_preset;
    copy_string(slot + EQ_NAME_FIELD, settings->eq_name, SETTINGS_EQ_NAME_CAPACITY);
    slot[BT_ENABLED_FIELD] = settings->bt_enabled ? 1 : 0;
    uint8_t bt_count = settings->bt_count <= SETTINGS_BT_DEVICES_MAX ? settings->bt_count
                                                                     : SETTINGS_BT_DEVICES_MAX;
    slot[BT_COUNT_FIELD] = bt_count;
    for (uint8_t index = 0; index < bt_count; index++) {
        uint32_t base = BT_DEVICES_FIELD + (uint32_t)index * BT_DEVICE_BYTES;
        for (uint32_t byte = 0; byte < SETTINGS_BT_ADDRESS_SIZE; byte++) {
            slot[base + byte] = settings->bt_devices[index].address[byte];
        }
        copy_string(slot + base + SETTINGS_BT_ADDRESS_SIZE, settings->bt_devices[index].name,
                    SETTINGS_BT_NAME_CAPACITY);
    }
    slot[MUSIC_ALL_OTHER_FIELD] = settings->folder_roles.music_all_other ? 1 : 0;
    uint8_t role_count = settings->folder_roles.count <= FOLDER_ROLES_MAX
                             ? settings->folder_roles.count
                             : FOLDER_ROLES_MAX;
    slot[FOLDER_ROLE_COUNT_FIELD] = role_count;
    for (uint8_t index = 0; index < role_count; index++) {
        uint32_t base = FOLDER_ROLES_FIELD + (uint32_t)index * FOLDER_ROLE_BYTES;
        put_u64(slot, base, settings->folder_roles.entries[index].key);
        slot[base + 8] = settings->folder_roles.entries[index].role;
    }
    record_seal(slot, CRC_FIELD);
}

static bool header_valid(const uint8_t *slot, uint32_t length)
{
    if (length < SETTINGS_SLOT_SIZE || !record_magic_ok(slot, MAGIC, MAGIC_SIZE)) {
        return false;
    }
    return slot[VERSION_FIELD] == VERSION && slot[FLAGS_FIELD] == 0 &&
           bytes_get16_at(slot, EXTRA_FIELD) == 0 && record_checksum_ok(slot, CRC_FIELD);
}

static bool options_valid(const uint8_t *slot)
{
    for (int option = 0; option < SETTINGS_OPTION_COUNT; option++) {
        if (slot[OPTIONS_FIELD + option] >= OPTION_COUNTS[option]) {
            return false;
        }
    }
    return true;
}

static bool roles_valid(const uint8_t *slot)
{
    uint8_t count = slot[FOLDER_ROLE_COUNT_FIELD];
    if (slot[MUSIC_ALL_OTHER_FIELD] > 1 || count > FOLDER_ROLES_MAX) {
        return false;
    }
    for (uint8_t index = 0; index < count; index++) {
        uint32_t base = FOLDER_ROLES_FIELD + (uint32_t)index * FOLDER_ROLE_BYTES;
        if (slot[base + 8] >= FOLDER_ROLE_COUNT) {
            return false;
        }
    }
    return true;
}

static bool values_valid(const uint8_t *slot)
{
    return slot[CORE_FIELD + 0] >= SETTINGS_BRIGHTNESS_MIN &&
           slot[CORE_FIELD + 0] <= SETTINGS_BRIGHTNESS_MAX &&
           slot[CORE_FIELD + 1] < SCREEN_TIMEOUT_OPTION_COUNT &&
           slot[CORE_FIELD + 2] < GAIN_LEVEL_COUNT && slot[CORE_FIELD + 3] < OUTPUT_JACK_COUNT &&
           slot[CORE_FIELD + 4] < START_SCREEN_COUNT && slot[CORE_FIELD + 5] < SHUFFLE_MODE_COUNT &&
           slot[CORE_FIELD + 6] < REPEAT_MODE_COUNT &&
           slot[CORE_FIELD + 7] <= SETTINGS_VOLUME_MAX &&
           slot[CORE_FIELD + 8] < AUTO_OFF_OPTION_COUNT &&
           slot[CORE_FIELD + 9] <= STORED_HIRES_DAC &&
           slot[CORE_FIELD + 10] <= SETTINGS_VOLUME_MAX &&
           slot[CORE_FIELD + 11] < ORIENTATION_COUNT && slot[CORE_FIELD + 12] < LANGUAGE_COUNT &&
           slot[CORE_FIELD + 13] < DAC_FILTER_COUNT &&
           slot[CORE_FIELD + 14] < SETTINGS_BALANCE_STEPS && slot[EQ_PRESET_FIELD] <= 1 &&
           slot[BT_ENABLED_FIELD] <= 1 && slot[BT_COUNT_FIELD] <= SETTINGS_BT_DEVICES_MAX &&
           options_valid(slot) && roles_valid(slot);
}

bool settings_decode_slot(const uint8_t *slot, uint32_t length, Settings *settings,
                          uint32_t *sequence)
{
    if (!header_valid(slot, length) || !values_valid(slot)) {
        return false;
    }
    *settings = (Settings){
        .brightness = slot[CORE_FIELD + 0],
        .screen_timeout = slot[CORE_FIELD + 1],
        .gain = (GainLevel)slot[CORE_FIELD + 2],
        .output = (OutputJack)slot[CORE_FIELD + 3],
        .start_screen = (StartScreen)slot[CORE_FIELD + 4],
        .shuffle = (ShuffleMode)slot[CORE_FIELD + 5],
        .repeat = (RepeatMode)slot[CORE_FIELD + 6],
        .volume = slot[CORE_FIELD + 7],
        .auto_off = slot[CORE_FIELD + 8],
        .usb_mode =
            slot[CORE_FIELD + 9] == STORED_HIRES_DAC ? USB_MODE_DAC : (UsbMode)slot[CORE_FIELD + 9],
        .dac_volume = slot[CORE_FIELD + 10],
        .orientation = (Orientation)slot[CORE_FIELD + 11],
        .language = (Language)slot[CORE_FIELD + 12],
        .filter = slot[CORE_FIELD + 13],
        .balance = slot[CORE_FIELD + 14],
        .eq_preset = slot[EQ_PRESET_FIELD],
        .bt_enabled = slot[BT_ENABLED_FIELD] != 0,
        .bt_count = slot[BT_COUNT_FIELD],
        .folder_roles = {.music_all_other = slot[MUSIC_ALL_OTHER_FIELD] != 0,
                         .count = slot[FOLDER_ROLE_COUNT_FIELD]},
    };
    for (int option = 0; option < SETTINGS_OPTION_COUNT; option++) {
        settings->options[option] = slot[OPTIONS_FIELD + option];
    }
    read_string(settings->theme_name, slot + THEME_NAME_FIELD, SETTINGS_THEME_NAME_CAPACITY);
    read_string(settings->eq_name, slot + EQ_NAME_FIELD, SETTINGS_EQ_NAME_CAPACITY);
    for (uint8_t index = 0; index < settings->bt_count; index++) {
        uint32_t base = BT_DEVICES_FIELD + (uint32_t)index * BT_DEVICE_BYTES;
        for (uint32_t byte = 0; byte < SETTINGS_BT_ADDRESS_SIZE; byte++) {
            settings->bt_devices[index].address[byte] = slot[base + byte];
        }
        read_string(settings->bt_devices[index].name, slot + base + SETTINGS_BT_ADDRESS_SIZE,
                    SETTINGS_BT_NAME_CAPACITY);
    }
    for (uint8_t index = 0; index < settings->folder_roles.count; index++) {
        uint32_t base = FOLDER_ROLES_FIELD + (uint32_t)index * FOLDER_ROLE_BYTES;
        settings->folder_roles.entries[index] = (FolderRoleEntry){
            .key = get_u64(slot, base),
            .role = slot[base + 8],
        };
    }
    if (sequence != NULL) {
        *sequence = bytes_get32_at(slot, SEQUENCE_FIELD);
    }
    return true;
}

static bool newer_sequence(uint32_t candidate, uint32_t baseline)
{
    return (int32_t)(candidate - baseline) > 0;
}

bool settings_decode_ab(const uint8_t *bytes, uint32_t length, Settings *settings,
                        uint32_t *sequence, uint8_t *slot)
{
    Settings first;
    Settings second;
    uint32_t seq_a = 0;
    uint32_t seq_b = 0;
    bool valid_a = length >= SETTINGS_SLOT_SIZE &&
                   settings_decode_slot(bytes, SETTINGS_SLOT_SIZE, &first, &seq_a);
    bool valid_b =
        length >= SETTINGS_FILE_SIZE &&
        settings_decode_slot(bytes + SETTINGS_SLOT_SIZE, SETTINGS_SLOT_SIZE, &second, &seq_b);
    if (!valid_a && !valid_b) {
        return false;
    }
    bool choose_b = valid_b && (!valid_a || newer_sequence(seq_b, seq_a));
    *settings = choose_b ? second : first;
    if (sequence != NULL) {
        *sequence = choose_b ? seq_b : seq_a;
    }
    if (slot != NULL) {
        *slot = choose_b ? 1 : 0;
    }
    return true;
}

void settings_encode(const Settings *settings, uint8_t *bytes)
{
    settings_encode_slot(settings, 1, bytes);
    for (uint32_t index = SETTINGS_SLOT_SIZE; index < SETTINGS_FILE_SIZE; index++) {
        bytes[index] = 0;
    }
}

bool settings_decode(const uint8_t *bytes, uint32_t length, Settings *settings)
{
    return settings_decode_ab(bytes, length, settings, NULL, NULL);
}
