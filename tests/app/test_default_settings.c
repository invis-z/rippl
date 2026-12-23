#include "check.h"
#include "default_settings.h"
#include "fake_hal.h"
#include "settings_store.h"

#include <string.h>

static DefaultLook chosen(void)
{
    return (DefaultLook){.language = LANGUAGE_GERMAN,
                         .orientation = ORIENTATION_PORTRAIT,
                         .brightness = 3,
                         .theme = THEME_LIGHT,
                         .theme_name = "Night Owl"};
}

static void check_chosen(DefaultLook look)
{
    CHECK_EQUAL(LANGUAGE_GERMAN, look.language);
    CHECK_EQUAL(ORIENTATION_PORTRAIT, look.orientation);
    CHECK_EQUAL(3, look.brightness);
    CHECK_EQUAL(THEME_LIGHT, look.theme);
    CHECK(strcmp("Night Owl", look.theme_name) == 0);
}

static void either_copy_is_enough(void)
{
    for (int copy = 0; copy < 2; copy++) {
        fake_hal_reset();
        DefaultLook look = chosen();
        CHECK(default_settings_save(&look));
        check_chosen(default_settings_load());
        fake_hal_defaults(copy)[8] ^= 1;
        check_chosen(default_settings_load());
        fake_hal_defaults(1 - copy)[8] ^= 1;
        CHECK_EQUAL(LANGUAGE_ENGLISH, default_settings_load().language);
    }
}

static void nothing_saved_gives_rippls_own_defaults(void)
{
    fake_hal_reset();
    DefaultLook look = default_settings_load();
    Settings settings = settings_defaults();
    CHECK_EQUAL(settings.brightness, look.brightness);
    CHECK_EQUAL(settings.orientation, look.orientation);
    CHECK_EQUAL(settings.options[OPTION_THEME], look.theme);
    CHECK(look.theme_name[0] == '\0');
}

static void the_default_is_used_only_without_the_cards_settings(void)
{
    static SettingsStore store;
    fake_hal_reset();
    DefaultLook look = chosen();
    CHECK(default_settings_save(&look));
    settings_store_load(&store);
    CHECK_EQUAL(LANGUAGE_GERMAN, store.settings.language);
    CHECK_EQUAL(3, store.settings.brightness);
    CHECK(strcmp("Night Owl", store.settings.theme_name) == 0);
    CHECK_EQUAL(settings_defaults().volume, store.settings.volume);
    store.settings.brightness = 9;
    CHECK(settings_store_save(&store));
    settings_store_load(&store);
    CHECK_EQUAL(9, store.settings.brightness);
}

static void a_failed_write_is_told(void)
{
    fake_hal_reset();
    fake_hal_fail_defaults();
    DefaultLook look = chosen();
    CHECK(!default_settings_save(&look));
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(either_copy_is_enough),
        TEST_CASE(nothing_saved_gives_rippls_own_defaults),
        TEST_CASE(the_default_is_used_only_without_the_cards_settings),
        TEST_CASE(a_failed_write_is_told),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
