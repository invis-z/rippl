#include "settings_store.h"

#include "app/rippl_log.h"
#include "core/crc32.h"
#include "default_settings.h"
#include "hal/audio.h"
#include "hal/display.h"
#include "hal/storage.h"
#include "hal/system.h"
#include "library/spoken_path.h"

const char SETTINGS_STORE_PATH[] = "/.rippl/settings.bin";

static const HalAudioGain HAL_GAINS[GAIN_LEVEL_COUNT] = {HAL_AUDIO_GAIN_LOW, HAL_AUDIO_GAIN_HIGH};
static const HalAudioDre HAL_DRES[DRE_MODE_COUNT] = {HAL_AUDIO_DRE_OFF, HAL_AUDIO_DRE_ON,
                                                     HAL_AUDIO_DRE_ON_FIX};
static const HalAudioOutput HAL_OUTPUTS[OUTPUT_JACK_COUNT] = {
    HAL_AUDIO_OUTPUT_AUTO, HAL_AUDIO_OUTPUT_SINGLE_ENDED, HAL_AUDIO_OUTPUT_BALANCED};
static const HalUsbMode HAL_USB_MODES[USB_MODE_COUNT] = {HAL_USB_MODE_STORAGE, HAL_USB_MODE_DAC};

enum {
    PAYLOAD_START = 12,
    PAYLOAD_BYTES = SETTINGS_SLOT_SIZE - 4 - PAYLOAD_START
};

static uint32_t read_settings(uint8_t *bytes)
{
    HalFile file;
    if (!hal_file_open(&file, SETTINGS_STORE_PATH)) {
        return 0;
    }
    uint32_t length = file.size < SETTINGS_FILE_SIZE ? file.size : SETTINGS_FILE_SIZE;
    if (!hal_file_read(file, 0, bytes, length)) {
        length = 0;
    }
    hal_file_close(&file);
    return length;
}

static uint32_t payload_crc(const Settings *settings)
{
    uint8_t slot[SETTINGS_SLOT_SIZE];
    settings_encode_slot(settings, 0, slot);
    return crc32_ieee(slot + PAYLOAD_START, PAYLOAD_BYTES);
}

static size_t text_length(const char *text)
{
    size_t length = 0;
    while (text[length] != '\0') {
        length++;
    }
    return length;
}

static void seed_fresh_folder_roles(FolderRoles *roles)
{
    HalDir dir;
    HalDirEntry entry;
    if (!hal_dir_open(&dir, "/")) {
        return;
    }
    while (hal_dir_next(&dir, &entry)) {
        if (!entry.directory || entry.hidden || entry.name[0] == '.') {
            continue;
        }
        SpokenKind kind = spoken_kind_of_name(entry.name, text_length(entry.name));
        if (kind == SPOKEN_AUDIOBOOK) {
            (void)folder_roles_set(roles, folder_roles_key(entry.name), FOLDER_ROLE_AUDIOBOOKS);
        } else if (kind == SPOKEN_PODCAST) {
            (void)folder_roles_set(roles, folder_roles_key(entry.name), FOLDER_ROLE_PODCASTS);
        }
    }
    hal_dir_close(&dir);
}

void settings_store_load(SettingsStore *store)
{
    uint8_t bytes[SETTINGS_FILE_SIZE];
    for (uint32_t index = 0; index < sizeof bytes; index++) {
        bytes[index] = 0;
    }
    store->has_saved = false;
    store->sequence = 0;
    store->active_slot = 1;
    store->saved_crc = 0;
    uint32_t length = read_settings(bytes);
    if (settings_decode_ab(bytes, length, &store->settings, &store->sequence,
                           &store->active_slot)) {
        store->saved_crc = payload_crc(&store->settings);
        store->has_saved = true;
        return;
    }
    store->settings = settings_defaults();
    DefaultLook look = default_settings_load();
    default_settings_wear(&look, &store->settings);
    seed_fresh_folder_roles(&store->settings.folder_roles);
}

static bool create_settings_file(const uint8_t *slot, uint32_t offset)
{
    uint8_t file[SETTINGS_FILE_SIZE];
    for (uint32_t index = 0; index < sizeof file; index++) {
        file[index] = 0;
    }
    for (uint32_t index = 0; index < SETTINGS_SLOT_SIZE; index++) {
        file[offset + index] = slot[index];
    }
    return hal_file_write(SETTINGS_STORE_PATH, file, sizeof file);
}

bool settings_store_save(SettingsStore *store)
{
    uint32_t crc = payload_crc(&store->settings);
    if (store->has_saved && crc == store->saved_crc) {
        return true;
    }
    uint8_t next_slot = (uint8_t)(store->active_slot ^ 1u);
    uint32_t next_sequence = store->has_saved ? store->sequence + 1u : 1u;
    uint8_t slot[SETTINGS_SLOT_SIZE];
    settings_encode_slot(&store->settings, next_sequence, slot);
    uint32_t offset = (uint32_t)next_slot * SETTINGS_SLOT_SIZE;
    bool written = hal_file_write_at(SETTINGS_STORE_PATH, offset, slot, sizeof slot);
    if (!written) {
        HalReserveResult reserved = hal_file_reserve(SETTINGS_STORE_PATH, SETTINGS_FILE_SIZE);
        if (reserved == HAL_RESERVE_EXISTS || reserved == HAL_RESERVE_CREATED) {
            written = hal_file_write_at(SETTINGS_STORE_PATH, offset, slot, sizeof slot) ||
                      create_settings_file(slot, offset);
        }
    }
    if (!written) {
        rippl_log_mark_save_failed(RIPPL_LOG_FLAG_SAVE_SETTINGS);
        return false;
    }
    store->active_slot = next_slot;
    store->sequence = next_sequence;
    store->saved_crc = crc;
    store->has_saved = true;
    rippl_log_clear_save_failed(RIPPL_LOG_FLAG_SAVE_SETTINGS);
    return true;
}

void settings_store_capture(SettingsStore *store, PlayerStatus playback)
{
    store->settings.volume = playback.volume;
    store->settings.shuffle = playback.shuffle;
    store->settings.repeat = playback.repeat;
}

void settings_store_restore_playback(const SettingsStore *store, Player *player, uint32_t seed)
{
    const Settings *settings = &store->settings;
    player_change_volume(player, (int)settings->volume - (int)player_status(player).volume);
    player_set_shuffle(player, settings->shuffle, seed);
    player_set_repeat(player, settings->repeat);
}

void settings_store_apply_hardware(const Settings *settings)
{
    hal_display_set_brightness(settings->brightness);
    hal_audio_set_gain(HAL_GAINS[settings->gain]);
    hal_audio_set_filter(settings->filter);
    hal_audio_set_balance(settings->balance);
    hal_audio_set_dre(HAL_DRES[settings->options[OPTION_DRE]]);
    hal_audio_set_output(HAL_OUTPUTS[settings->output]);
    hal_audio_set_wide_equalizer(settings->options[OPTION_WIDE_EQUALIZER] != 0);
    hal_system_set_usb_mode(HAL_USB_MODES[settings->usb_mode]);
    hal_system_set_dac_volume(settings->dac_volume);
    hal_system_set_usb_prompt(settings->options[OPTION_USB_PROMPT] == USB_PROMPT_ON);
    hal_system_set_usb_always_uac1(settings->options[OPTION_ALWAYS_UAC1] != 0);
}
