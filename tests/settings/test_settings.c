#include <stdio.h>
#include <string.h>

#include "check.h"
#include "core/crc32.h"
#include "settings/settings.h"

enum {
    VERSION_FIELD = 4,
    SEQUENCE_FIELD = 8,
    BRIGHTNESS_FIELD = 12,
    USB_MODE_FIELD = 21,
    DAC_VOLUME_FIELD = 22,
    ORIENTATION_FIELD = 23,
    LANGUAGE_FIELD = 24,
    FILTER_FIELD = 25,
    BALANCE_FIELD = 26,
    OPTIONS_FIELD = 28,
    CRC_FIELD = SETTINGS_SLOT_SIZE - 4
};

static void rewrite_crc(uint8_t *slot)
{
    uint32_t crc = crc32_ieee(slot, CRC_FIELD);
    for (int index = 0; index < 4; index++) {
        slot[CRC_FIELD + index] = (uint8_t)(crc >> (8 * index));
    }
}

static Settings custom_settings(void)
{
    Settings settings = settings_defaults();
    settings.brightness = 9;
    settings.screen_timeout = 4;
    settings.gain = GAIN_HIGH;
    settings.output = OUTPUT_BALANCED;
    settings.start_screen = START_COVER_FLOW;
    settings.shuffle = SHUFFLE_ALBUMS;
    settings.repeat = REPEAT_ALL;
    settings.volume = 62;
    settings.auto_off = 3;
    settings.usb_mode = USB_MODE_DAC;
    settings.dac_volume = 73;
    settings.orientation = ORIENTATION_PORTRAIT_FLIPPED;
    settings.language = LANGUAGE_KOREAN;
    settings.filter = 3;
    settings.balance = 17;
    settings.options[OPTION_ACCENT] = 3;
    settings.options[OPTION_THEME] = THEME_HIGH_CONTRAST;
    settings.options[OPTION_DRE] = DRE_ON_FIX;
    strcpy(settings.theme_name, "midnight");
    settings.eq_preset = 1;
    strcpy(settings.eq_name, "warm.txt");
    settings.bt_enabled = true;
    settings.bt_count = 1;
    uint8_t address[SETTINGS_BT_ADDRESS_SIZE] = {1, 2, 3, 4, 5, 6};
    memcpy(settings.bt_devices[0].address, address, sizeof address);
    strcpy(settings.bt_devices[0].name, "Headphones");
    settings.folder_roles.music_all_other = false;
    folder_roles_set(&settings.folder_roles, folder_roles_key("Books"), FOLDER_ROLE_AUDIOBOOKS);
    folder_roles_set(&settings.folder_roles, folder_roles_key("Shows"), FOLDER_ROLE_PODCASTS);
    return settings;
}

static void check_same_values(const Settings *expected, const Settings *actual)
{
    CHECK_EQUAL(expected->brightness, actual->brightness);
    CHECK_EQUAL(expected->screen_timeout, actual->screen_timeout);
    CHECK_EQUAL(expected->gain, actual->gain);
    CHECK_EQUAL(expected->output, actual->output);
    CHECK_EQUAL(expected->start_screen, actual->start_screen);
    CHECK_EQUAL(expected->shuffle, actual->shuffle);
    CHECK_EQUAL(expected->repeat, actual->repeat);
    CHECK_EQUAL(expected->volume, actual->volume);
    CHECK_EQUAL(expected->auto_off, actual->auto_off);
    CHECK_EQUAL(expected->usb_mode, actual->usb_mode);
    CHECK_EQUAL(expected->dac_volume, actual->dac_volume);
    CHECK_EQUAL(expected->orientation, actual->orientation);
    CHECK_EQUAL(expected->language, actual->language);
    CHECK_EQUAL(expected->filter, actual->filter);
    CHECK_EQUAL(expected->balance, actual->balance);
    for (int option = 0; option < SETTINGS_OPTION_COUNT; option++) {
        CHECK_EQUAL(expected->options[option], actual->options[option]);
    }
    CHECK(strcmp(expected->theme_name, actual->theme_name) == 0);
    CHECK_EQUAL(expected->eq_preset, actual->eq_preset);
    CHECK(strcmp(expected->eq_name, actual->eq_name) == 0);
    CHECK_EQUAL(expected->bt_enabled, actual->bt_enabled);
    CHECK_EQUAL(expected->bt_count, actual->bt_count);
    for (uint8_t index = 0; index < expected->bt_count; index++) {
        CHECK(memcmp(expected->bt_devices[index].address, actual->bt_devices[index].address,
                     SETTINGS_BT_ADDRESS_SIZE) == 0);
        CHECK(strcmp(expected->bt_devices[index].name, actual->bt_devices[index].name) == 0);
    }
    CHECK_EQUAL(expected->folder_roles.music_all_other, actual->folder_roles.music_all_other);
    CHECK_EQUAL(expected->folder_roles.count, actual->folder_roles.count);
    for (uint8_t index = 0; index < expected->folder_roles.count; index++) {
        CHECK(expected->folder_roles.entries[index].key == actual->folder_roles.entries[index].key);
        CHECK_EQUAL(expected->folder_roles.entries[index].role,
                    actual->folder_roles.entries[index].role);
    }
}

static void defaults_are_comfortable(void)
{
    Settings settings = settings_defaults();
    CHECK_EQUAL(7, settings.brightness);
    CHECK_EQUAL(30000u, settings_screen_timeout_ms(&settings));
    CHECK_EQUAL(GAIN_LOW, settings.gain);
    CHECK_EQUAL(OUTPUT_AUTO, settings.output);
    CHECK_EQUAL(START_MAIN_MENU, settings.start_screen);
    CHECK_EQUAL(SHUFFLE_OFF, settings.shuffle);
    CHECK_EQUAL(REPEAT_OFF, settings.repeat);
    CHECK_EQUAL(40, settings.volume);
    CHECK_EQUAL(5u * 60000u, settings_auto_off_ms(&settings));
    CHECK_EQUAL(USB_MODE_STORAGE, settings.usb_mode);
    CHECK_EQUAL(SETTINGS_DEFAULT_DAC_VOLUME, settings.dac_volume);
    CHECK_EQUAL(ORIENTATION_LANDSCAPE, settings.orientation);
    CHECK_EQUAL(LANGUAGE_ENGLISH, settings.language);
    CHECK_EQUAL(0, settings.filter);
    CHECK_EQUAL(SETTINGS_BALANCE_CENTER, settings.balance);
    CHECK(settings.folder_roles.music_all_other);
    CHECK_EQUAL(0, settings.folder_roles.count);
    CHECK_EQUAL(2, settings_option_count(OPTION_PLAY_MODE_ICONS));
    CHECK_EQUAL(PLAY_MODE_ICONS_OFF, settings.options[OPTION_PLAY_MODE_ICONS]);
}

static void tide_starts_a_card_with_the_same_settings(void)
{
    uint8_t tides[SETTINGS_SLOT_SIZE] = {0};
    FILE *file = fopen(RIPPL_FIXTURE_DIR "/settings_at_first.bin", "rb");
    CHECK(file != NULL);
    if (file != NULL) {
        CHECK_EQUAL(sizeof tides, fread(tides, 1, sizeof tides, file));
        fclose(file);
    }
    Settings settings = settings_defaults();
    uint8_t slot[SETTINGS_SLOT_SIZE];
    settings_encode_slot(&settings, 1, slot);
    CHECK(memcmp(tides, slot, sizeof slot) == 0);
}

static void slot_survives_a_round_trip(void)
{
    Settings original = custom_settings();
    uint8_t slot[SETTINGS_SLOT_SIZE];
    Settings decoded;
    uint32_t sequence = 0;
    settings_encode_slot(&original, 42, slot);
    CHECK(memcmp(slot, "RPST", 4) == 0);
    CHECK_EQUAL(1, slot[VERSION_FIELD]);
    CHECK_EQUAL(1024, SETTINGS_SLOT_SIZE);
    CHECK_EQUAL(2048, SETTINGS_FILE_SIZE);
    CHECK(settings_decode_slot(slot, sizeof slot, &decoded, &sequence));
    CHECK_EQUAL(42u, sequence);
    check_same_values(&original, &decoded);
    CHECK(!settings_decode_slot(slot, SETTINGS_SLOT_SIZE - 1, &decoded, &sequence));
}

static void corrupted_and_out_of_range_slots_are_rejected(void)
{
    Settings settings = custom_settings();
    uint8_t slot[SETTINGS_SLOT_SIZE];
    Settings decoded;
    settings_encode_slot(&settings, 1, slot);
    slot[40] ^= 0x01;
    CHECK(!settings_decode_slot(slot, sizeof slot, &decoded, NULL));

    settings_encode_slot(&settings, 1, slot);
    slot[VERSION_FIELD] = 2;
    rewrite_crc(slot);
    CHECK(!settings_decode_slot(slot, sizeof slot, &decoded, NULL));

    settings_encode_slot(&settings, 1, slot);
    slot[BRIGHTNESS_FIELD] = SETTINGS_BRIGHTNESS_MAX + 1;
    rewrite_crc(slot);
    CHECK(!settings_decode_slot(slot, sizeof slot, &decoded, NULL));

    settings_encode_slot(&settings, 1, slot);
    slot[USB_MODE_FIELD] = USB_MODE_COUNT + 1;
    rewrite_crc(slot);
    CHECK(!settings_decode_slot(slot, sizeof slot, &decoded, NULL));

    settings_encode_slot(&settings, 1, slot);
    slot[DAC_VOLUME_FIELD] = SETTINGS_VOLUME_MAX + 1;
    rewrite_crc(slot);
    CHECK(!settings_decode_slot(slot, sizeof slot, &decoded, NULL));

    settings_encode_slot(&settings, 1, slot);
    slot[ORIENTATION_FIELD] = ORIENTATION_COUNT;
    rewrite_crc(slot);
    CHECK(!settings_decode_slot(slot, sizeof slot, &decoded, NULL));

    settings_encode_slot(&settings, 1, slot);
    slot[LANGUAGE_FIELD] = LANGUAGE_COUNT;
    rewrite_crc(slot);
    CHECK(!settings_decode_slot(slot, sizeof slot, &decoded, NULL));

    settings_encode_slot(&settings, 1, slot);
    slot[FILTER_FIELD] = DAC_FILTER_COUNT;
    rewrite_crc(slot);
    CHECK(!settings_decode_slot(slot, sizeof slot, &decoded, NULL));

    settings_encode_slot(&settings, 1, slot);
    slot[BALANCE_FIELD] = SETTINGS_BALANCE_STEPS;
    rewrite_crc(slot);
    CHECK(!settings_decode_slot(slot, sizeof slot, &decoded, NULL));

    settings_encode_slot(&settings, 1, slot);
    slot[OPTIONS_FIELD + OPTION_THEME] = THEME_COUNT;
    rewrite_crc(slot);
    CHECK(!settings_decode_slot(slot, sizeof slot, &decoded, NULL));

    settings_encode_slot(&settings, 1, slot);
    slot[OPTIONS_FIELD + OPTION_DRE] = DRE_MODE_COUNT;
    rewrite_crc(slot);
    CHECK(!settings_decode_slot(slot, sizeof slot, &decoded, NULL));
}

static void an_old_hi_res_dac_choice_reads_as_dac(void)
{
    Settings settings = settings_defaults();
    uint8_t slot[SETTINGS_SLOT_SIZE];
    settings_encode_slot(&settings, 1, slot);
    slot[USB_MODE_FIELD] = USB_MODE_COUNT;
    rewrite_crc(slot);
    Settings decoded;
    CHECK(settings_decode_slot(slot, sizeof slot, &decoded, NULL));
    CHECK_EQUAL(USB_MODE_DAC, decoded.usb_mode);
}

static void always_uac1_is_off_by_default_and_kept(void)
{
    Settings settings = settings_defaults();
    CHECK_EQUAL(0, settings.options[OPTION_ALWAYS_UAC1]);
    settings.options[OPTION_ALWAYS_UAC1] = 1;
    uint8_t slot[SETTINGS_SLOT_SIZE];
    settings_encode_slot(&settings, 1, slot);
    Settings decoded;
    CHECK(settings_decode_slot(slot, sizeof slot, &decoded, NULL));
    CHECK_EQUAL(1, decoded.options[OPTION_ALWAYS_UAC1]);
    CHECK_EQUAL(0, decoded.options[OPTION_WIDE_EQUALIZER]);
}

static void ab_picks_the_newer_valid_slot_and_handles_rollover(void)
{
    uint8_t file[SETTINGS_FILE_SIZE];
    Settings first = settings_defaults();
    Settings second = custom_settings();
    first.volume = 12;
    second.volume = 55;

    settings_encode_slot(&first, 5, file);
    settings_encode_slot(&second, 6, file + SETTINGS_SLOT_SIZE);
    Settings decoded;
    uint32_t sequence = 0;
    uint8_t active = 0;
    CHECK(settings_decode_ab(file, sizeof file, &decoded, &sequence, &active));
    CHECK_EQUAL(6u, sequence);
    CHECK_EQUAL(1u, active);
    CHECK_EQUAL(55, decoded.volume);

    file[SETTINGS_SLOT_SIZE + 50] ^= 0xFF;
    CHECK(settings_decode_ab(file, sizeof file, &decoded, &sequence, &active));
    CHECK_EQUAL(5u, sequence);
    CHECK_EQUAL(0u, active);
    CHECK_EQUAL(12, decoded.volume);

    settings_encode_slot(&first, UINT32_MAX, file);
    settings_encode_slot(&second, 0u, file + SETTINGS_SLOT_SIZE);
    CHECK(settings_decode_ab(file, sizeof file, &decoded, &sequence, &active));
    CHECK_EQUAL(0u, sequence);
    CHECK_EQUAL(1u, active);
    CHECK_EQUAL(55, decoded.volume);

    settings_encode_slot(&second, 0u, file);
    settings_encode_slot(&first, UINT32_MAX, file + SETTINGS_SLOT_SIZE);
    CHECK(settings_decode_ab(file, sizeof file, &decoded, &sequence, &active));
    CHECK_EQUAL(0u, sequence);
    CHECK_EQUAL(0u, active);
    CHECK_EQUAL(55, decoded.volume);
}

static void animation_and_timers_match_tables(void)
{
    Settings settings = settings_defaults();
    CHECK_EQUAL(240u, settings_animation_ms(settings.options, 240));
    settings.options[OPTION_ANIMATION_SPEED] = ANIMATION_SLOWER;
    CHECK_EQUAL(360u, settings_animation_ms(settings.options, 240));
    settings.options[OPTION_ANIMATION_SPEED] = ANIMATION_FASTER;
    CHECK_EQUAL(144u, settings_animation_ms(settings.options, 240));
    CHECK_EQUAL(0u, settings_timeout_option_seconds(SCREEN_TIMEOUT_OPTION_COUNT - 1));
    CHECK_EQUAL(0u, settings_sleep_option_minutes(0));
    CHECK_EQUAL(10u, settings_auto_off_option_minutes(AUTO_OFF_OPTION_COUNT - 1));
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(defaults_are_comfortable),
        TEST_CASE(tide_starts_a_card_with_the_same_settings),
        TEST_CASE(slot_survives_a_round_trip),
        TEST_CASE(corrupted_and_out_of_range_slots_are_rejected),
        TEST_CASE(an_old_hi_res_dac_choice_reads_as_dac),
        TEST_CASE(always_uac1_is_off_by_default_and_kept),
        TEST_CASE(ab_picks_the_newer_valid_slot_and_handles_rollover),
        TEST_CASE(animation_and_timers_match_tables),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
