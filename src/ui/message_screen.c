#include "ui/message_screen.h"

#include <stddef.h>

#include "text_wrap.h"
#include "ui/backdrop.h"
#include "ui/header.h"
#include "ui/label.h"
#include "ui/navigation.h"

enum {
    LINE_CAPACITY = 128,
    LINE_GAP = 2,
    BAR_HEIGHT = 3,
    BAR_GAP = 8
};

static ScreenAction handle_key(void *context, KeyEvent event, uint32_t now_ms)
{
    (void)context;
    (void)now_ms;
    return navigation_exit_action(event);
}

static void update(void *context, uint32_t now_ms)
{
    (void)context;
    (void)now_ms;
}

static void copy_span(char *line, const char *text, size_t count)
{
    size_t length = count < LINE_CAPACITY - 1 ? count : LINE_CAPACITY - 1;
    for (size_t index = 0; index < length; index++) {
        line[index] = text[index];
    }
    while (length > 0 && line[length - 1] == ' ') {
        length--;
    }
    line[length] = '\0';
}

static size_t segment_length(const char *text)
{
    size_t length = 0;
    while (text[length] != '\0' && text[length] != '\n') {
        length++;
    }
    return length;
}

static size_t trimmed_length(const char *text, size_t length)
{
    while (length > 0 && text[length - 1] == ' ') {
        length--;
    }
    return length;
}

static void add_line(MessageLayout *layout, const char *message, const char *start, size_t length)
{
    if (length >= LINE_CAPACITY) {
        length = LINE_CAPACITY - 1;
    }
    layout->start[layout->count] = (uint16_t)(start - message);
    layout->length[layout->count] = (uint16_t)length;
    layout->count++;
}

static void lay_out(MessageLayout *layout, const char *message, const Font *font, int width)
{
    if (layout->font == font && layout->width == width) {
        return;
    }
    *layout = (MessageLayout){.font = font, .width = width};
    const char *rest = message;
    while (*rest != '\0' && layout->count < MESSAGE_SCREEN_LINES) {
        size_t seg = segment_length(rest);
        bool has_newline = rest[seg] == '\n';
        size_t trimmed = trimmed_length(rest, seg);
        if (layout->count == MESSAGE_SCREEN_LINES - 1) {
            add_line(layout, message, rest, trimmed);
            break;
        }
        TextWrapResult step;
        if (!text_wrap_line(font, rest, trimmed, width, false, &step)) {
            add_line(layout, message, rest, trimmed);
            rest += seg + (has_newline ? 1u : 0u);
            continue;
        }
        if (!has_newline && layout->count <= MESSAGE_SCREEN_LINES - 2 &&
            text_wrap_line(font, rest, trimmed, width, true, &step)) {
            add_line(layout, message, rest, step.length);
            add_line(layout, message, rest + step.advance, trimmed - step.advance);
            break;
        }
        add_line(layout, message, rest, step.length);
        rest += step.advance;
        if (step.advance == seg && has_newline) {
            rest++;
        }
    }
}

static void draw(void *context, Canvas *canvas)
{
    MessageScreen *message = context;
    const Theme *theme = message->config.theme;
    Rect content = theme_content_area(theme);
    TextStyle style = {.font = theme->fonts.body, .color = theme->colors->text_secondary};
    backdrop_paint(canvas, theme, content);
    header_draw(canvas, theme, message->config.title);
    int padding = theme->metrics.padding;
    int width = content.width - 2 * padding;
    MessageLayout *layout = &message->layout;
    lay_out(layout, message->config.message, style.font, width);
    int line_height = font_line_height(style.font) + LINE_GAP;
    int top = content.y + (content.height - layout->count * line_height) / 2;
    for (int index = 0; index < layout->count; index++) {
        Rect row = {content.x + padding, top + index * line_height, width, line_height};
        if (rect_is_empty(rect_intersection(row, canvas->clip))) {
            continue;
        }
        char line[LINE_CAPACITY];
        copy_span(line, message->config.message + layout->start[index], layout->length[index]);
        Rect area = label_centered_area(style.font, row, line);
        label_draw(canvas, style, (Label){.area = area, .text = line});
    }
    if (message->config.progress_total > 0) {
        uint32_t done = message->config.progress < message->config.progress_total
                            ? message->config.progress
                            : message->config.progress_total;
        int bar_top = top + layout->count * line_height + BAR_GAP;
        int lowest = content.y + content.height - BAR_HEIGHT;
        Rect bar = {content.x + padding, bar_top < lowest ? bar_top : lowest, width, BAR_HEIGHT};
        canvas_fill_rect(canvas, bar, theme->colors->divider);
        canvas_fill_rect(canvas,
                         (Rect){bar.x, bar.y,
                                (int)((uint32_t)width * done / message->config.progress_total),
                                bar.height},
                         theme->colors->selection_background);
    }
}

Screen *message_screen_init(MessageScreen *message, MessageConfig config)
{
    *message = (MessageScreen){.config = config};
    message->screen = (Screen){
        .title = config.title,
        .context = message,
        .enter = NULL,
        .handle_key = handle_key,
        .update = update,
        .draw = draw,
    };
    return &message->screen;
}
