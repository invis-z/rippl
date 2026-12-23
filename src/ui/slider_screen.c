#include "ui/slider_screen.h"

#include "core/deadline.h"
#include "ui/box.h"
#include "ui/header.h"
#include "ui/icons.h"
#include "ui/label.h"
#include "ui/navigation.h"

enum {
    ORIGIN_STOP_MS = 500,
    TRACK_HEIGHT = 5,
    TRACK_RADIUS = 2,
    KNOB_SIZE = 15,
    KNOB_RADIUS = 7,
    ORIGIN_MARK_HEIGHT = 19,
    TEXT_GAP = 14,
    MARK_WIDTH = 24,
    HINT_ROW_HEIGHT = 18,
    HINT_ICON_SIZE = 9,
    HINT_ICON_GAP = 5,
    HINT_GAP = 20,
    HINT_COUNT = 3
};

static const BoxStyle TRACK = {.fill_top = THEME_COLOR_SCROLLBAR_THUMB,
                               .fill_bottom = THEME_COLOR_SCROLLBAR_THUMB,
                               .radius = TRACK_RADIUS};
static const BoxStyle FILLED = {.fill_top = THEME_COLOR_SELECTION_BACKGROUND,
                                .fill_bottom = THEME_COLOR_SELECTION_BACKGROUND,
                                .radius = TRACK_RADIUS};
static const BoxStyle KNOB = {
    .fill_top = THEME_COLOR_TEXT, .fill_bottom = THEME_COLOR_TEXT, .radius = KNOB_RADIUS};

typedef struct Hint {
    void (*draw_icon)(Canvas *canvas, Rect area, Color color);
    const char *text;
    int width;
} Hint;

static bool upright(const Theme *theme)
{
    return theme->metrics.screen_height > theme->metrics.screen_width;
}

static void show(SliderScreen *slider, int value)
{
    slider->value = value;
    slider->config.describe(value, slider->text, sizeof slider->text);
}

static void move_to(SliderScreen *slider, int value)
{
    const SliderConfig *config = &slider->config;
    if (value == slider->value || value < config->least || value > config->most) {
        return;
    }
    show(slider, value);
    config->preview(config->context, value);
}

static void step(SliderScreen *slider, Navigation navigation, uint32_t now_ms)
{
    const SliderConfig *config = &slider->config;
    if (navigation.repeated && !deadline_reached(now_ms, slider->held_until_ms)) {
        return;
    }
    int direction = navigation.intent == NAVIGATION_NEXT ? 1 : -1;
    move_to(slider, slider->value + (upright(config->theme) ? -direction : direction));
    bool stops = navigation.repeated && config->resets && slider->value == config->origin;
    slider->held_until_ms = now_ms + (stops ? ORIGIN_STOP_MS : 0);
}

static void abandon(void *context)
{
    SliderScreen *slider = context;
    move_to(slider, slider->config.current(slider->config.context));
}

static ScreenAction handle_key(void *context, KeyEvent event, uint32_t now_ms)
{
    SliderScreen *slider = context;
    const SliderConfig *config = &slider->config;
    if (event.key == KEY_MENU) {
        if (event.gesture == KEY_GESTURE_PRESS && config->resets) {
            move_to(slider, config->origin);
        } else if (event.gesture == KEY_GESTURE_PRESS && config->menu != NULL) {
            config->menu(config->context, slider->value);
        }
        return screen_action_none();
    }
    Navigation navigation = navigation_from_key(event);
    switch (navigation.intent) {
    case NAVIGATION_NEXT:
    case NAVIGATION_PREVIOUS:
        step(slider, navigation, now_ms);
        return screen_action_none();
    case NAVIGATION_SELECT:
        config->choose(config->context, slider->value);
        return screen_action_pop();
    case NAVIGATION_BACK:
    case NAVIGATION_HOME:
        abandon(slider);
        return navigation_exit_action(event);
    case NAVIGATION_OPTIONS:
    case NAVIGATION_NONE:
        break;
    }
    return screen_action_none();
}

static void enter(void *context, uint32_t now_ms)
{
    SliderScreen *slider = context;
    slider->held_until_ms = now_ms;
    show(slider, slider->config.current(slider->config.context));
}

static int place_of(const SliderConfig *config, Rect track, int value)
{
    return track.x + (track.width - 1) * (value - config->least) / (config->most - config->least);
}

static void draw_text(Canvas *canvas, TextStyle style, Rect area, const char *text)
{
    label_draw(canvas, style,
               (Label){.area = label_centered_area(style.font, area, text), .text = text});
}

static void draw_track(const SliderScreen *slider, Canvas *canvas, Rect track)
{
    const SliderConfig *config = &slider->config;
    const ThemeColors *colors = config->theme->colors;
    int middle = track.y + track.height / 2;
    int origin = place_of(config, track, config->origin);
    int knob = place_of(config, track, slider->value);
    int left = knob < origin ? knob : origin;
    int right = knob < origin ? origin : knob;
    box_draw(canvas, colors, &TRACK, track);
    box_draw(canvas, colors, &FILLED, (Rect){left, track.y, right - left + 1, track.height});
    if (config->resets) {
        canvas_fill_rect(canvas,
                         (Rect){origin, middle - ORIGIN_MARK_HEIGHT / 2, 1, ORIGIN_MARK_HEIGHT},
                         colors->text_secondary);
    }
    box_draw(canvas, colors, &KNOB,
             (Rect){knob - KNOB_SIZE / 2, middle - KNOB_SIZE / 2, KNOB_SIZE, KNOB_SIZE});
}

static void draw_slider(const SliderScreen *slider, Canvas *canvas, Rect area)
{
    const SliderConfig *config = &slider->config;
    const Theme *theme = config->theme;
    TextStyle value = {.font = theme->fonts.title, .color = theme->colors->text};
    TextStyle mark = {.font = theme->fonts.body, .color = theme->colors->text_secondary};
    int text_height = font_line_height(value.font);
    int top = area.y + (area.height - text_height - TEXT_GAP - ORIGIN_MARK_HEIGHT) / 2;
    draw_text(canvas, value, (Rect){area.x, top, area.width, text_height}, slider->text);
    int middle = top + text_height + TEXT_GAP + ORIGIN_MARK_HEIGHT / 2;
    int margin = theme->metrics.padding + MARK_WIDTH;
    Rect track = {area.x + margin, middle - TRACK_HEIGHT / 2, area.width - 2 * margin,
                  TRACK_HEIGHT};
    int mark_top = middle - font_line_height(mark.font) / 2;
    Rect low = {track.x - MARK_WIDTH, mark_top, MARK_WIDTH - KNOB_SIZE / 2,
                font_line_height(mark.font)};
    Rect high = {track.x + track.width + KNOB_SIZE / 2, mark_top, low.width, low.height};
    if (config->least_mark != NULL) {
        draw_text(canvas, mark, low, config->least_mark);
        draw_text(canvas, mark, high, config->most_mark);
    }
    draw_track(slider, canvas, track);
}

static int list_hints(const SliderConfig *config, const Font *font, Hint *hints)
{
    int count = 0;
    if (config->resets || config->menu != NULL) {
        hints[count++] = (Hint){.draw_icon = icon_draw_menu, .text = i18n_text(config->menu_label)};
    }
    hints[count++] = (Hint){.draw_icon = icon_draw_play, .text = i18n_text(STR_SLIDER_SAVE)};
    hints[count++] = (Hint){.draw_icon = icon_draw_back, .text = i18n_text(STR_SLIDER_CANCEL)};
    for (int index = 0; index < count; index++) {
        hints[index].width = HINT_ICON_SIZE + HINT_ICON_GAP + text_width(font, hints[index].text);
    }
    return count;
}

static int draw_hints(const SliderConfig *config, Canvas *canvas, Rect content)
{
    const Theme *theme = config->theme;
    TextStyle style = {.font = theme->fonts.small, .color = theme->colors->text_secondary};
    Hint hints[HINT_COUNT];
    int count = list_hints(config, style.font, hints);
    int total = HINT_GAP * (count - 1);
    for (int index = 0; index < count; index++) {
        total += hints[index].width;
    }
    bool stacked = total > content.width - 2 * theme->metrics.padding;
    int height = HINT_ROW_HEIGHT * (stacked ? count : 1) + theme->metrics.padding;
    int x = content.x + (stacked ? theme->metrics.padding : (content.width - total) / 2);
    int y = content.y + content.height - height;
    for (int index = 0; index < count; index++) {
        const Hint *hint = &hints[index];
        Rect icon = {x, y + (HINT_ROW_HEIGHT - HINT_ICON_SIZE) / 2, HINT_ICON_SIZE, HINT_ICON_SIZE};
        hint->draw_icon(canvas, icon, theme->colors->text);
        int text_x = x + HINT_ICON_SIZE + HINT_ICON_GAP;
        label_draw(canvas, style,
                   (Label){.area = {text_x, y, content.x + content.width - text_x, HINT_ROW_HEIGHT},
                           .text = hint->text});
        x += stacked ? 0 : hint->width + HINT_GAP;
        y += stacked ? HINT_ROW_HEIGHT : 0;
    }
    return height;
}

static void draw(void *context, Canvas *canvas)
{
    const SliderScreen *slider = context;
    const SliderConfig *config = &slider->config;
    Rect content = theme_content_area(config->theme);
    header_draw(canvas, config->theme, config->title);
    content.height -= draw_hints(config, canvas, content);
    draw_slider(slider, canvas, content);
}

Screen *slider_screen_init(SliderScreen *slider, SliderConfig config)
{
    *slider = (SliderScreen){.config = config};
    slider->screen = (Screen){
        .title = config.title,
        .context = slider,
        .stays_on_wake = true,
        .select_on_press = true,
        .owns_menu_key = true,
        .enter = enter,
        .handle_key = handle_key,
        .abandon = abandon,
        .draw = draw,
    };
    return &slider->screen;
}
