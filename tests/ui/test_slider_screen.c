#include <string.h>

#include "check.h"
#include "ui/slider_screen.h"
#include "ui_test_canvas.h"
#include "ui_test_theme.h"

enum {
    LEAST = 0,
    MOST = 24,
    ORIGIN = 12,
    NOTHING = -1
};

static SliderScreen slider;
static Theme theme;
static int saved;
static int heard;
static int chosen;

static void describe(int value, char *text, size_t capacity)
{
    StringBuilder builder = string_builder_make(text, capacity);
    string_builder_append_unsigned(&builder, (uint32_t)value);
}

static int current(const void *context)
{
    (void)context;
    return saved;
}

static void preview(void *context, int value)
{
    (void)context;
    heard = value;
}

static void choose(void *context, int value)
{
    (void)context;
    chosen = value;
}

static Screen *open_slider(int value, bool resets)
{
    theme = TEST_THEME;
    saved = value;
    heard = NOTHING;
    chosen = NOTHING;
    SliderConfig config = {
        .title = "Slide",
        .least = LEAST,
        .most = MOST,
        .origin = ORIGIN,
        .resets = resets,
        .reset_label = STR_SETTINGS_BALANCE_CENTER,
        .least_mark = "L",
        .most_mark = "R",
        .describe = describe,
        .current = current,
        .preview = preview,
        .choose = choose,
        .theme = &theme,
    };
    Screen *screen = slider_screen_init(&slider, config);
    screen->enter(screen->context, 0);
    return screen;
}

static ScreenActionType send(Screen *screen, Key key, KeyGesture gesture, uint32_t now_ms)
{
    return screen->handle_key(screen->context, (KeyEvent){key, gesture}, now_ms).type;
}

static ScreenActionType press(Screen *screen, Key key)
{
    return send(screen, key, KEY_GESTURE_PRESS, 0);
}

static void it_opens_on_the_saved_value(void)
{
    open_slider(9, true);
    CHECK_EQUAL(9, slider.value);
    CHECK(strcmp("9", slider.text) == 0);
    CHECK_EQUAL(NOTHING, heard);
}

static void the_rocker_moves_it_and_each_step_is_heard(void)
{
    Screen *screen = open_slider(ORIGIN, true);
    CHECK_EQUAL(SCREEN_ACTION_NONE, press(screen, KEY_VOLUME_UP));
    CHECK_EQUAL(ORIGIN + 1, heard);
    press(screen, KEY_VOLUME_DOWN);
    press(screen, KEY_VOLUME_DOWN);
    CHECK_EQUAL(ORIGIN - 1, heard);
    CHECK_EQUAL(NOTHING, chosen);
}

static void upright_the_top_of_the_rocker_goes_right(void)
{
    Screen *screen = open_slider(ORIGIN, true);
    theme.metrics.screen_width = TEST_THEME.metrics.screen_height;
    theme.metrics.screen_height = TEST_THEME.metrics.screen_width;
    press(screen, KEY_VOLUME_DOWN);
    CHECK_EQUAL(ORIGIN + 1, slider.value);
}

static void it_stops_at_both_ends(void)
{
    Screen *screen = open_slider(MOST, true);
    press(screen, KEY_VOLUME_UP);
    CHECK_EQUAL(MOST, slider.value);
    screen = open_slider(LEAST, true);
    press(screen, KEY_VOLUME_DOWN);
    CHECK_EQUAL(LEAST, slider.value);
    CHECK_EQUAL(NOTHING, heard);
}

static void holding_rests_at_the_centre(void)
{
    Screen *screen = open_slider(ORIGIN - 2, true);
    send(screen, KEY_VOLUME_UP, KEY_GESTURE_REPEAT, 100);
    send(screen, KEY_VOLUME_UP, KEY_GESTURE_REPEAT, 200);
    send(screen, KEY_VOLUME_UP, KEY_GESTURE_REPEAT, 300);
    CHECK_EQUAL(ORIGIN, slider.value);
    send(screen, KEY_VOLUME_UP, KEY_GESTURE_REPEAT, 800);
    CHECK_EQUAL(ORIGIN + 1, slider.value);
}

static void menu_returns_to_the_centre_and_stays(void)
{
    Screen *screen = open_slider(3, true);
    CHECK(screen->owns_menu_key);
    CHECK_EQUAL(SCREEN_ACTION_NONE, press(screen, KEY_MENU));
    CHECK_EQUAL(ORIGIN, heard);
    CHECK_EQUAL(NOTHING, chosen);
    send(screen, KEY_VOLUME_UP, KEY_GESTURE_PRESS, 0);
    send(screen, KEY_MENU, KEY_GESTURE_LONG_PRESS, 0);
    CHECK_EQUAL(ORIGIN + 1, slider.value);
}

static void menu_does_nothing_without_a_reset(void)
{
    Screen *screen = open_slider(3, false);
    CHECK_EQUAL(SCREEN_ACTION_NONE, press(screen, KEY_MENU));
    CHECK_EQUAL(3, slider.value);
}

static void play_chooses_the_value_and_leaves(void)
{
    Screen *screen = open_slider(3, true);
    press(screen, KEY_VOLUME_UP);
    CHECK_EQUAL(SCREEN_ACTION_POP, press(screen, KEY_PLAY));
    CHECK_EQUAL(4, chosen);
}

static void back_and_abandoning_put_the_old_value_back(void)
{
    Screen *screen = open_slider(3, true);
    press(screen, KEY_VOLUME_UP);
    CHECK_EQUAL(SCREEN_ACTION_POP, press(screen, KEY_BACK));
    CHECK_EQUAL(3, heard);
    press(screen, KEY_VOLUME_UP);
    CHECK_EQUAL(SCREEN_ACTION_POP_TO_ROOT, send(screen, KEY_BACK, KEY_GESTURE_LONG_PRESS, 0));
    CHECK_EQUAL(3, heard);
    press(screen, KEY_VOLUME_UP);
    screen->abandon(screen->context);
    CHECK_EQUAL(3, heard);
    CHECK_EQUAL(NOTHING, chosen);
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(it_opens_on_the_saved_value),
        TEST_CASE(the_rocker_moves_it_and_each_step_is_heard),
        TEST_CASE(upright_the_top_of_the_rocker_goes_right),
        TEST_CASE(it_stops_at_both_ends),
        TEST_CASE(holding_rests_at_the_centre),
        TEST_CASE(menu_returns_to_the_centre_and_stays),
        TEST_CASE(menu_does_nothing_without_a_reset),
        TEST_CASE(play_chooses_the_value_and_leaves),
        TEST_CASE(back_and_abandoning_put_the_old_value_back),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
