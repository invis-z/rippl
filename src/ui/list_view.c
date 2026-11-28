#include "ui/list_view.h"

#include <stddef.h>

#include "core/deadline.h"
#include "gfx/text.h"
#include "ui/backdrop.h"
#include "ui/box.h"
#include "ui/icons.h"
#include "ui/label.h"

enum {
    SLIDE_ONE = 256,
    MIN_THUMB_HEIGHT = 6,
    SHINE_HEIGHT = 1,
    OUTLINE_SIDE_INSET = 6,
    OUTLINE_EDGE_INSET = 1,
    OUTLINE_THICKNESS = 1,
    NARROW_DETAIL_SHARE = 30,
    PERCENT = 100,
    SECTION_HEIGHT_SHARE = 2,
    SECTION_SHARE_PARTS_HIGH = 3,
    SECTION_WIDTH_SHARE = 4,
    SECTION_SHARE_PARTS_WIDE = 7
};

static const char CHEVRON[] = "\xE2\x80\xBA";
static const char SECTION_LABELS[][2] = {"#", "A", "B", "C", "D", "E", "F", "G", "H", "I",
                                         "J", "K", "L", "M", "N", "O", "P", "Q", "R", "S",
                                         "T", "U", "V", "W", "X", "Y", "Z", "#"};

typedef struct Row {
    int index;
    Rect area;
    Rect text;
    bool selected;
} Row;

static int item_count(const ListView *view)
{
    return view->model->count(view->model->context);
}

static int max_of(int first, int second)
{
    return first > second ? first : second;
}

int list_view_rows(const ListView *view)
{
    int rows = view->visible_rows > 0 ? view->visible_rows : theme_visible_rows(view->theme);
    return max_of(1, rows);
}

static int top_showing_selection(const ListView *view)
{
    int rows = list_view_rows(view);
    if (view->selected < view->top) {
        return view->selected;
    }
    if (view->selected >= view->top + rows) {
        return view->selected - rows + 1;
    }
    return view->top;
}

int list_view_top(const ListView *view)
{
    return top_showing_selection(view);
}

static void keep_selection_visible(ListView *view)
{
    view->top = top_showing_selection(view);
}

static int wrapped_target(int target, int count, bool wrap)
{
    if (target < 0) {
        return wrap ? count - 1 : 0;
    }
    if (target >= count) {
        return wrap ? 0 : count - 1;
    }
    return target;
}

void list_view_init(ListView *view, const ListModel *model, const Theme *theme, uint32_t now_ms)
{
    *view = (ListView){
        .model = model,
        .theme = theme,
        .selection_changed_ms = now_ms,
        .section_row = -1,
    };
}

static int section_at(const ListView *view, int index)
{
    return view->model->section(view->model->context, index);
}

static bool section_showing(const ListView *view, uint32_t now_ms)
{
    return view->model->section != NULL && (int32_t)(now_ms - view->section_shown_until_ms) < 0;
}

static void note_section(ListView *view, uint32_t now_ms)
{
    if (!section_showing(view, now_ms)) {
        view->section_row = -1;
        return;
    }
    if (view->section_row == view->selected) {
        return;
    }
    view->section = section_at(view, view->selected);
    view->section_row = view->selected;
}

static bool frame_sliding;

void list_view_frame_start(void)
{
    frame_sliding = false;
}

bool list_view_frame_sliding(void)
{
    return frame_sliding;
}

static int selection_offset(const ListView *view)
{
    return (view->selected - top_showing_selection(view)) * view->theme->metrics.row_height;
}

static uint32_t slide_elapsed(const ListView *view, uint32_t now_ms)
{
    return deadline_reached(now_ms, view->slide_started_ms) ? now_ms - view->slide_started_ms : 0;
}

static bool slide_active(const ListView *view, uint32_t now_ms)
{
    int duration = view->theme->metrics.selection_slide_ms;
    return duration > 0 && slide_elapsed(view, now_ms) < (uint32_t)duration &&
           view->slide_from != selection_offset(view);
}

static int ease_slide(int from, int target, int duration, uint32_t elapsed)
{
    if (duration <= 0 || elapsed >= (uint32_t)duration) {
        return target;
    }
    int left = SLIDE_ONE - (int)(elapsed * SLIDE_ONE / (uint32_t)duration);
    int eased = SLIDE_ONE - left * left / SLIDE_ONE;
    return from + (target - from) * eased / SLIDE_ONE;
}

static int shown_offset(const ListView *view, uint32_t now_ms)
{
    return ease_slide(view->slide_from, selection_offset(view),
                      view->theme->metrics.selection_slide_ms, slide_elapsed(view, now_ms));
}

static int shown_row(const ListView *view, uint32_t now_ms)
{
    return ease_slide(view->slide_from_row, view->selected * SLIDE_ONE,
                      view->theme->metrics.selection_slide_ms, slide_elapsed(view, now_ms));
}

int list_view_slide_offset(const ListView *view, uint32_t now_ms)
{
    int target = view->selected * SLIDE_ONE;
    int duration = view->theme->metrics.selection_slide_ms;
    if (duration <= 0 || slide_elapsed(view, now_ms) >= (uint32_t)duration ||
        view->slide_from_row == target) {
        return 0;
    }
    frame_sliding = true;
    return shown_row(view, now_ms) - target;
}

static void stop_slide(ListView *view, uint32_t now_ms)
{
    view->slide_from = selection_offset(view);
    view->slide_from_row = view->selected * SLIDE_ONE;
    view->slide_started_ms = now_ms;
}

static void move(ListView *view, int delta, bool wrap, bool slide, uint32_t now_ms)
{
    int count = item_count(view);
    if (count == 0) {
        return;
    }
    int target = wrapped_target(view->selected + delta, count, wrap);
    if (target == view->selected) {
        return;
    }
    int from = shown_offset(view, now_ms);
    int from_row = shown_row(view, now_ms);
    view->selected = target;
    view->selection_changed_ms = now_ms;
    keep_selection_visible(view);
    note_section(view, now_ms);
    stop_slide(view, now_ms);
    if (slide) {
        view->slide_from = from;
        view->slide_from_row = from_row;
    }
}

void list_view_move(ListView *view, int delta, bool wrap, uint32_t now_ms)
{
    move(view, delta, wrap, false, now_ms);
}

void list_view_start_scroll(ListView *view, int direction, uint32_t now_ms)
{
    view->scroll_started_ms = now_ms;
    move(view, direction, true, true, now_ms);
}

static int first_of_section_at_least(const ListView *view, int section, int low, int high)
{
    while (low < high) {
        int middle = low + (high - low) / 2;
        if (section_at(view, middle) >= section) {
            high = middle;
        } else {
            low = middle + 1;
        }
    }
    return low;
}

static int section_jump_target(const ListView *view, int direction)
{
    int count = item_count(view);
    int current = view->selected;
    int section = section_at(view, current);
    if (direction > 0) {
        return first_of_section_at_least(view, section + 1, current + 1, count);
    }
    int start = first_of_section_at_least(view, section, 0, current);
    if (start < current || current == 0) {
        return start;
    }
    return first_of_section_at_least(view, section_at(view, current - 1), 0, current - 1);
}

void list_view_keep_scrolling(ListView *view, int direction, uint32_t now_ms)
{
    uint32_t held_ms = now_ms - view->scroll_started_ms;
    if (held_ms < LIST_FAST_SCROLL_AFTER_MS) {
        list_view_move(view, direction, false, now_ms);
        return;
    }
    bool sectioned = view->model->section != NULL;
    if (sectioned) {
        view->section_shown_until_ms = now_ms + LIST_SECTION_SHOWN_MS;
    }
    if (held_ms < LIST_SECTION_JUMP_AFTER_MS) {
        list_view_move(view, direction * LIST_FAST_SCROLL_ROWS, false, now_ms);
    } else if (sectioned) {
        if (now_ms - view->section_jumped_ms >= LIST_SECTION_JUMP_EVERY_MS) {
            view->section_jumped_ms = now_ms;
            list_view_select(view, section_jump_target(view, direction), now_ms);
        }
    } else {
        list_view_move(view, direction * LIST_FASTEST_SCROLL_ROWS, false, now_ms);
    }
    note_section(view, now_ms);
}

int list_section_of_key(const char *key)
{
    unsigned char first = (unsigned char)key[0];
    if (first < 'a') {
        return LIST_SECTION_BEFORE_LETTERS;
    }
    if (first > 'z') {
        return LIST_SECTION_AFTER_LETTERS;
    }
    return LIST_SECTION_FIRST_LETTER + (first - 'a');
}

const char *list_section_label(int section)
{
    if (section < LIST_SECTION_BEFORE_LETTERS || section > LIST_SECTION_AFTER_LETTERS) {
        return SECTION_LABELS[LIST_SECTION_BEFORE_LETTERS];
    }
    return SECTION_LABELS[section];
}

void list_view_select(ListView *view, int index, uint32_t now_ms)
{
    int count = item_count(view);
    if (count == 0) {
        return;
    }
    int target = index < 0 ? 0 : index >= count ? count - 1 : index;
    view->selected = target;
    view->selection_changed_ms = now_ms;
    keep_selection_visible(view);
    note_section(view, now_ms);
    stop_slide(view, now_ms);
}

void list_view_restart_marquee(ListView *view, uint32_t now_ms)
{
    view->selection_changed_ms = now_ms;
}

static TextStyle row_style(const ListView *view, bool selected, Color normal)
{
    Color color = selected ? theme_selected_text(view->theme) : normal;
    return (TextStyle){.font = view->theme->fonts.body, .color = color};
}

static Row draw_chevron(const ListView *view, Canvas *canvas, Row row)
{
    const ListModel *model = view->model;
    if (model->opens == NULL || !model->opens(model->context, row.index)) {
        return row;
    }
    Color color = row.selected ? theme_selected_text(view->theme) : view->theme->colors->chevron;
    TextStyle style = {.font = view->theme->fonts.title, .color = color};
    const IconMask *mask = theme_icon(view->theme, THEME_ICON_CHEVRON);
    int width = mask != NULL ? mask->width : text_width(style.font, CHEVRON);
    Rect area = {row.text.x + row.text.width - width, row.text.y, width, row.text.height};
    if (mask != NULL) {
        icon_draw(canvas, view->theme, (Icon){THEME_ICON_CHEVRON, area, color});
    } else {
        label_draw(canvas, style, (Label){.area = area, .text = CHEVRON});
    }
    row.text.width -= width + view->theme->metrics.detail_gap;
    return row;
}

static Row draw_detail(const ListView *view, Canvas *canvas, Row row)
{
    const ListModel *model = view->model;
    const char *detail = model->detail != NULL ? model->detail(model->context, row.index) : NULL;
    if (detail == NULL) {
        return row;
    }
    TextStyle style = row_style(view, row.selected, view->theme->colors->text_secondary);
    bool narrow = theme_is_portrait(view->theme);
    if (narrow) {
        style.font = view->theme->fonts.small;
    }
    int width = text_width(style.font, detail);
    if (model->detail_max_width > 0 && width > model->detail_max_width) {
        width = model->detail_max_width;
    }
    if (narrow) {
        const char *label = model->label(model->context, row.index);
        int label_width = text_width(view->theme->fonts.body, label);
        int room = row.text.width - label_width - view->theme->metrics.detail_gap;
        int smallest = row.text.width * NARROW_DETAIL_SHARE / PERCENT;
        int widest = room > smallest ? room : smallest;
        width = width < widest ? width : widest;
    }
    Rect area = {row.text.x + row.text.width - width, row.text.y, width, row.text.height};
    label_draw(canvas, style, (Label){.area = area, .text = detail});
    row.text.width -= width + view->theme->metrics.detail_gap;
    return row;
}

static void draw_label(const ListView *view, Canvas *canvas, Row row, uint32_t now_ms)
{
    const char *text = view->model->label(view->model->context, row.index);
    TextStyle style = row_style(view, row.selected, view->theme->colors->text);
    Label label = {.area = row.text, .text = text};
    int width = text_width(style.font, text);
    if (!row.selected || width <= row.text.width) {
        label_draw(canvas, style, label);
        return;
    }
    MarqueeTiming timing = view->theme->marquee;
    int offset = marquee_offset(timing, width, row.text.width, now_ms - view->selection_changed_ms);
    label_draw_scrolling(canvas, style, label, (Marquee){.offset = offset, .gap = timing.gap_px});
}

static void draw_row(const ListView *view, Canvas *canvas, Row row, uint32_t now_ms)
{
    draw_label(view, canvas, draw_detail(view, canvas, draw_chevron(view, canvas, row)), now_ms);
    if (view->model->divider != NULL && view->model->divider(view->model->context, row.index)) {
        Rect line = {row.area.x, row.area.y + row.area.height - 1, row.area.width, 1};
        canvas_fill_rect(canvas, line, view->theme->colors->divider);
    }
}

static void draw_scrollbar(const ListView *view, Canvas *canvas, Rect area, int top)
{
    const Theme *theme = view->theme;
    int rows = list_view_rows(view);
    int hidden = item_count(view) - rows;
    int inset = theme->metrics.scrollbar_inset;
    Rect track = {area.x + area.width - inset - theme->metrics.scrollbar_width, area.y + inset,
                  theme->metrics.scrollbar_width, area.height - 2 * inset};
    int thumb_height = max_of(MIN_THUMB_HEIGHT, track.height * rows / item_count(view));
    int shown = top < hidden ? top : hidden;
    int thumb_top = track.y + (track.height - thumb_height) * shown / hidden;
    Rect thumb = {track.x, thumb_top, track.width, thumb_height};
    box_draw(canvas, theme->colors, &theme->boxes->scrollbar_thumb, thumb);
}

static Row make_row(const ListView *view, Rect rows, int top, int position, int box_offset)
{
    const ThemeMetrics *metrics = &view->theme->metrics;
    int index = top + position;
    int offset = position * metrics->row_height;
    Rect area = {rows.x, rows.y + offset, rows.width, metrics->row_height};
    int padding = metrics->row_padding > 0 ? metrics->row_padding : metrics->padding;
    Rect text = {area.x + padding, area.y, area.width - 2 * padding, area.height};
    int apart = offset > box_offset ? offset - box_offset : box_offset - offset;
    return (Row){
        .index = index, .area = area, .text = text, .selected = 2 * apart < metrics->row_height};
}

static void draw_selection(const ListView *view, Canvas *canvas, Rect rows, int box_offset)
{
    Rect box = {rows.x, rows.y + box_offset, rows.width, view->theme->metrics.row_height};
    Canvas inside = canvas_clipped(canvas, rows);
    box_draw(&inside, view->theme->colors, theme_selection_box(view->theme), box);
}

static void draw_section(const ListView *view, Canvas *canvas, Rect area, uint32_t now_ms)
{
    if (!section_showing(view, now_ms) || item_count(view) == 0 ||
        view->section_row != view->selected) {
        return;
    }
    const Theme *theme = view->theme;
    int tall = area.height * SECTION_HEIGHT_SHARE / SECTION_SHARE_PARTS_HIGH;
    int wide = area.width * SECTION_WIDTH_SHARE / SECTION_SHARE_PARTS_WIDE;
    int side = tall < wide ? tall : wide;
    Rect box = {area.x + (area.width - side) / 2, area.y + (area.height - side) / 2, side, side};
    Rect inner = {box.x + 1, box.y + 1, side - 2, side - 2};
    box_draw(canvas, theme->colors, &theme->boxes->section, box);
    TextStyle style = {.font = theme->fonts.letter, .color = theme->colors->header_text};
    const char *label = list_section_label(view->section);
    text_draw_glyph_centered(canvas, style, inner, (uint32_t)(unsigned char)label[0]);
}

void list_view_draw(const ListView *view, Canvas *canvas, Rect area, uint32_t now_ms)
{
    backdrop_paint(canvas, view->theme, area);
    Rect rows = area;
    int visible = list_view_rows(view);
    int top = top_showing_selection(view);
    if (item_count(view) > visible) {
        rows.width -= view->theme->metrics.scrollbar_width + view->theme->metrics.scrollbar_inset;
        draw_scrollbar(view, canvas, area, top);
    }
    int box_offset = shown_offset(view, now_ms);
    if (item_count(view) > 0) {
        if (slide_active(view, now_ms)) {
            frame_sliding = true;
        }
        draw_selection(view, canvas, rows, box_offset);
    }
    for (int position = 0; position < visible; position++) {
        Row row = make_row(view, rows, top, position, box_offset);
        if (row.index >= item_count(view)) {
            break;
        }
        if (!rect_is_empty(rect_intersection(row.area, canvas->clip))) {
            draw_row(view, canvas, row, now_ms);
        }
    }
    draw_section(view, canvas, area, now_ms);
}
