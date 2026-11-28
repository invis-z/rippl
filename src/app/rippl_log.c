#include "app/rippl_log.h"

#include <stddef.h>

#include "clock_store.h"
#include "core/crc32.h"
#include "core/hash.h"
#include "core/string_builder.h"
#include "diagnostics_values.h"
#include "hal/clock.h"
#include "hal/storage.h"

const char RIPPL_LOG_PATH[] = "/.rippl/rippl.log";

enum {
    BANNER_LINES = 8,
    BANNER_LINE_CHARS = 63,
    BANNER_LINE_BYTES = 64,
    BANNER_FLAGS_AT = 4,
    BANNER_SESSION_AT = 13,
    BANNER_CRC_AT = 22,
    HEX_DIGITS = 8,
    MILLISECONDS_PER_SECOND = 1000,
    SECONDS_PER_MINUTE = 60,
    SECONDS_PER_HOUR = 3600
};

static const ClockStore *log_clock;
static bool debug_enabled;
static bool known;
static bool made;
static bool missing;
static bool busy;
static uint32_t size;
static uint32_t lines;
static uint32_t last_entry;
static uint32_t banner_flags;
static uint32_t banner_session;
static char card_full_time[20];
static char update_detail[RIPPL_LOG_UPDATE_DETAIL_MAX + 1];

static uint32_t banner_crc(uint32_t flags, uint32_t session)
{
    uint8_t data[8];
    for (int index = 0; index < 4; index++) {
        data[index] = (uint8_t)(flags >> (8 * index));
        data[4 + index] = (uint8_t)(session >> (8 * index));
    }
    return crc32_ieee(data, sizeof data);
}

static bool parse_hex_u32(const uint8_t *bytes, uint32_t *out)
{
    uint32_t value = 0;
    for (int index = 0; index < HEX_DIGITS; index++) {
        uint8_t c = bytes[index];
        uint32_t digit;
        if (c >= '0' && c <= '9') {
            digit = (uint32_t)(c - '0');
        } else if (c >= 'A' && c <= 'F') {
            digit = (uint32_t)(10 + c - 'A');
        } else {
            return false;
        }
        value = (value << 4) | digit;
    }
    *out = value;
    return true;
}

static void put_hex_u32(char *out, uint32_t value)
{
    static const char DIGITS[] = "0123456789ABCDEF";
    for (int index = 0; index < HEX_DIGITS; index++) {
        out[index] = DIGITS[(value >> (28 - 4 * index)) & 0xFu];
    }
}

bool rippl_log_parse_banner(const uint8_t *bytes, size_t length, RipplLogBanner *banner)
{
    if (bytes == NULL || length < RIPPL_LOG_BANNER_BYTES || banner == NULL) {
        return false;
    }
    if (bytes[0] != '#' || bytes[1] != '#' || bytes[2] != '#' || bytes[3] != ' ' ||
        bytes[12] != ' ' || bytes[21] != ' ' || bytes[30] != ' ' || bytes[31] != '#' ||
        bytes[BANNER_LINE_CHARS] != '\n' || bytes[RIPPL_LOG_BANNER_BYTES - 1] != '\n') {
        return false;
    }
    uint32_t flags = 0;
    uint32_t session = 0;
    uint32_t crc = 0;
    if (!parse_hex_u32(bytes + BANNER_FLAGS_AT, &flags) ||
        !parse_hex_u32(bytes + BANNER_SESSION_AT, &session) ||
        !parse_hex_u32(bytes + BANNER_CRC_AT, &crc)) {
        return false;
    }
    if (crc != banner_crc(flags, session)) {
        return false;
    }
    banner->flags = flags;
    banner->session = session;
    return true;
}

static void fill_line(uint8_t *banner, int row, const char *text)
{
    uint8_t *line = banner + (size_t)row * BANNER_LINE_BYTES;
    int col = 0;
    if (text != NULL) {
        while (col < BANNER_LINE_CHARS && text[col] != '\0') {
            char c = text[col];
            line[col++] = (uint8_t)(c == '\n' || c == '\r' ? ' ' : c);
        }
    }
    while (col < BANNER_LINE_CHARS) {
        line[col++] = ' ';
    }
    line[BANNER_LINE_CHARS] = '\n';
}

static void append_two(StringBuilder *builder, uint32_t value)
{
    string_builder_append_char(builder, (char)('0' + value / 10 % 10));
    string_builder_append_char(builder, (char)('0' + value % 10));
}

static void append_four(StringBuilder *builder, uint32_t value)
{
    string_builder_append_char(builder, (char)('0' + value / 1000 % 10));
    string_builder_append_char(builder, (char)('0' + value / 100 % 10));
    string_builder_append_char(builder, (char)('0' + value / 10 % 10));
    string_builder_append_char(builder, (char)('0' + value % 10));
}

static void format_timestamp(StringBuilder *builder, bool include_seconds)
{
    WallCivil civil;
    if (log_clock != NULL && clock_store_now(log_clock, hal_clock_milliseconds(), &civil)) {
        append_four(builder, civil.year);
        string_builder_append_char(builder, '-');
        append_two(builder, civil.month);
        string_builder_append_char(builder, '-');
        append_two(builder, civil.day);
        string_builder_append_char(builder, ' ');
        append_two(builder, civil.hour);
        string_builder_append_char(builder, ':');
        append_two(builder, civil.minute);
        if (include_seconds) {
            string_builder_append_char(builder, ':');
            append_two(builder, civil.second);
        }
        return;
    }
    uint32_t seconds = hal_clock_milliseconds() / MILLISECONDS_PER_SECOND;
    uint32_t hours = seconds / SECONDS_PER_HOUR;
    string_builder_append(builder, "0000-00-00 ");
    if (hours < 100) {
        append_two(builder, hours);
    } else {
        string_builder_append_unsigned(builder, hours);
    }
    string_builder_append_char(builder, ':');
    append_two(builder, seconds % SECONDS_PER_HOUR / SECONDS_PER_MINUTE);
    if (include_seconds) {
        string_builder_append_char(builder, ':');
        append_two(builder, seconds % SECONDS_PER_MINUTE);
    }
}

static void encode_banner(uint8_t *banner)
{
    char top[BANNER_LINE_BYTES];
    for (int col = 0; col < BANNER_LINE_CHARS; col++) {
        top[col] = '#';
    }
    top[3] = ' ';
    put_hex_u32(top + BANNER_FLAGS_AT, banner_flags);
    top[12] = ' ';
    put_hex_u32(top + BANNER_SESSION_AT, banner_session);
    top[21] = ' ';
    put_hex_u32(top + BANNER_CRC_AT, banner_crc(banner_flags, banner_session));
    top[30] = ' ';
    top[BANNER_LINE_CHARS] = '\0';
    fill_line(banner, 0, top);
    fill_line(banner, 1, " Rippl log");

    char line[BANNER_LINE_BYTES];
    if ((banner_flags & RIPPL_LOG_FLAG_CARD_FULL) != 0) {
        StringBuilder builder = string_builder_make(line, sizeof line);
        string_builder_append(&builder, " CARD FULL  ");
        if (card_full_time[0] != '\0') {
            string_builder_append(&builder, card_full_time);
        } else {
            format_timestamp(&builder, false);
        }
        fill_line(banner, 2, line);
    } else {
        fill_line(banner, 2, NULL);
    }

    if ((banner_flags & RIPPL_LOG_SAVE_MASK) != 0) {
        static const struct {
            uint32_t bit;
            const char *name;
        } NAMES[] = {
            {RIPPL_LOG_FLAG_SAVE_BOOKMARK, "bookmark"},
            {RIPPL_LOG_FLAG_SAVE_SETTINGS, "settings"},
            {RIPPL_LOG_FLAG_SAVE_LIBRARY, "library"},
            {RIPPL_LOG_FLAG_SAVE_LOG, "log"},
        };
        StringBuilder builder = string_builder_make(line, sizeof line);
        string_builder_append(&builder, " Couldn't save: ");
        bool first = true;
        for (size_t index = 0; index < sizeof NAMES / sizeof NAMES[0]; index++) {
            if ((banner_flags & NAMES[index].bit) != 0) {
                if (!first) {
                    string_builder_append(&builder, ", ");
                }
                string_builder_append(&builder, NAMES[index].name);
                first = false;
            }
        }
        fill_line(banner, 3, line);
    } else {
        fill_line(banner, 3, NULL);
    }

    if ((banner_flags & RIPPL_LOG_FLAG_UPDATE_FAILED) != 0) {
        StringBuilder builder = string_builder_make(line, sizeof line);
        string_builder_append(&builder, " Update failed: ");
        string_builder_append(&builder, update_detail);
        fill_line(banner, 4, line);
    } else {
        fill_line(banner, 4, NULL);
    }

    fill_line(banner, 5, NULL);
    fill_line(banner, 6, NULL);
    char bottom[BANNER_LINE_BYTES];
    for (int col = 0; col < BANNER_LINE_CHARS; col++) {
        bottom[col] = '#';
    }
    bottom[BANNER_LINE_CHARS] = '\0';
    fill_line(banner, 7, bottom);
}

static bool write_banner(void)
{
    uint8_t banner[RIPPL_LOG_BANNER_BYTES];
    encode_banner(banner);
    if (!hal_file_write_at(RIPPL_LOG_PATH, 0, banner, sizeof banner)) {
        missing = true;
        banner_flags |= RIPPL_LOG_FLAG_SAVE_LOG;
        return false;
    }
    made = true;
    if (size < RIPPL_LOG_BANNER_BYTES) {
        size = RIPPL_LOG_BANNER_BYTES;
    }
    return true;
}

static bool ensure_banner(void)
{
    if (missing) {
        return false;
    }
    if (known) {
        return true;
    }
    HalFile file;
    bool opened = hal_file_open(&file, RIPPL_LOG_PATH);
    if (opened && file.size >= RIPPL_LOG_BANNER_BYTES) {
        uint8_t existing[RIPPL_LOG_BANNER_BYTES];
        bool read = hal_file_read(file, 0, existing, sizeof existing);
        uint32_t file_size = file.size;
        hal_file_close(&file);
        known = true;
        made = true;
        size = file_size;
        RipplLogBanner parsed;
        if (read && rippl_log_parse_banner(existing, sizeof existing, &parsed)) {
            banner_flags = parsed.flags;
            banner_session = parsed.session;
            return true;
        }
        return write_banner();
    }
    if (opened) {
        hal_file_close(&file);
    }
    HalReserveResult result = opened ? hal_file_grow(RIPPL_LOG_PATH, RIPPL_LOG_BANNER_BYTES)
                                     : hal_file_reserve(RIPPL_LOG_PATH, RIPPL_LOG_BANNER_BYTES);
    if (result != HAL_RESERVE_CREATED && result != HAL_RESERVE_EXISTS) {
        missing = true;
        return false;
    }
    known = true;
    made = true;
    size = RIPPL_LOG_BANNER_BYTES;
    return write_banner();
}

bool rippl_log_prepare(bool *created, bool *card_full)
{
    if (created != NULL) {
        *created = false;
    }
    if (card_full != NULL) {
        *card_full = false;
    }
    HalReserveResult result = hal_file_reserve(RIPPL_LOG_PATH, RIPPL_LOG_BANNER_BYTES);
    if (result == HAL_RESERVE_NO_SPACE) {
        if (card_full != NULL) {
            *card_full = true;
        }
        missing = true;
        return false;
    }
    if (result != HAL_RESERVE_CREATED && result != HAL_RESERVE_EXISTS) {
        missing = true;
        return false;
    }
    if (result == HAL_RESERVE_CREATED) {
        if (created != NULL) {
            *created = true;
        }
        known = true;
        made = true;
        size = RIPPL_LOG_BANNER_BYTES;
        banner_flags = 0;
        banner_session = 0;
        card_full_time[0] = '\0';
        update_detail[0] = '\0';
        return write_banner();
    }
    HalFile file;
    if (!hal_file_open(&file, RIPPL_LOG_PATH)) {
        known = false;
        return false;
    }
    uint32_t file_size = file.size;
    if (file_size >= RIPPL_LOG_BANNER_BYTES) {
        uint8_t existing[RIPPL_LOG_BANNER_BYTES];
        bool read = hal_file_read(file, 0, existing, sizeof existing);
        hal_file_close(&file);
        known = true;
        made = true;
        size = file_size;
        RipplLogBanner parsed;
        if (read && rippl_log_parse_banner(existing, sizeof existing, &parsed)) {
            banner_flags = parsed.flags;
            banner_session = parsed.session;
            return true;
        }
        return write_banner();
    }
    hal_file_close(&file);
    HalReserveResult grown = hal_file_grow(RIPPL_LOG_PATH, RIPPL_LOG_BANNER_BYTES);
    if (grown != HAL_RESERVE_CREATED && grown != HAL_RESERVE_EXISTS) {
        missing = true;
        return false;
    }
    known = true;
    made = true;
    size = RIPPL_LOG_BANNER_BYTES;
    return write_banner();
}

void rippl_log_use_clock(const ClockStore *clock)
{
    log_clock = clock;
}

void rippl_log_set_debug(bool enabled)
{
    debug_enabled = enabled;
}

bool rippl_log_debug_enabled(void)
{
    return debug_enabled;
}

void rippl_log_forget(void)
{
    known = false;
    made = false;
    missing = false;
    size = 0;
    lines = 0;
    last_entry = 0;
    banner_flags = 0;
    banner_session = 0;
    card_full_time[0] = '\0';
    update_detail[0] = '\0';
}

static uint32_t entry_of(const char *what, const char *path)
{
    uint32_t hash = HASH_START;
    for (uint32_t index = 0; what[index] != '\0'; index++) {
        hash = hash_update(hash, &what[index], 1);
    }
    hash = hash_update(hash, ":", 1);
    for (uint32_t index = 0; path[index] != '\0'; index++) {
        hash = hash_update(hash, &path[index], 1);
    }
    return hash | 1u;
}

static bool write_stamped_slice(const char *text, size_t slice_length)
{
    char line[RIPPL_LOG_LINE_CAPACITY];
    StringBuilder builder = string_builder_make(line, sizeof line - 1);
    string_builder_append_char(&builder, '[');
    format_timestamp(&builder, true);
    string_builder_append(&builder, "] ");
    for (size_t index = 0; index < slice_length; index++) {
        char c = text[index];
        if (c != '\r' && c != '\n') {
            string_builder_append_char(&builder, c);
        }
    }
    uint32_t length = 0;
    while (line[length] != '\0') {
        length++;
    }
    line[length++] = '\n';
    HalReserveResult result = hal_file_grow(RIPPL_LOG_PATH, size + length);
    if (result != HAL_RESERVE_CREATED) {
        missing = true;
        banner_flags |= RIPPL_LOG_FLAG_SAVE_LOG;
        return false;
    }
    if (!hal_file_write_at(RIPPL_LOG_PATH, size, line, length)) {
        missing = true;
        banner_flags |= RIPPL_LOG_FLAG_SAVE_LOG;
        return false;
    }
    size += length;
    return true;
}

static bool write_stamped_text(const char *text)
{
    if (text == NULL) {
        return true;
    }
    const char *cursor = text;
    while (true) {
        const char *end = cursor;
        while (*end != '\0' && *end != '\n') {
            end++;
        }
        if (!write_stamped_slice(cursor, (size_t)(end - cursor))) {
            return false;
        }
        if (*end == '\0') {
            return true;
        }
        cursor = end + 1;
        if (*cursor == '\0') {
            return true;
        }
    }
}

static bool write_error_line(const char *what, const char *path)
{
    char combined[RIPPL_LOG_LINE_CAPACITY];
    StringBuilder builder = string_builder_make(combined, sizeof combined);
    string_builder_append(&builder, what);
    if (path != NULL && path[0] != '\0') {
        string_builder_append(&builder, ": ");
        string_builder_append(&builder, path);
    }
    return write_stamped_text(combined);
}

void rippl_log_add(const char *what, const char *path)
{
    if (what == NULL) {
        return;
    }
    const char *safe_path = path != NULL ? path : "";
    if (busy || lines > RIPPL_LOG_SESSION_LINES) {
        return;
    }
    uint32_t entry = entry_of(what, safe_path);
    if (entry == last_entry) {
        return;
    }
    busy = true;
    if (ensure_banner()) {
        last_entry = entry;
        if (lines == RIPPL_LOG_SESSION_LINES) {
            if (write_stamped_text("too many errors, the rest of this session isn't logged")) {
                lines++;
            }
        } else if (write_error_line(what, safe_path)) {
            lines++;
        }
    }
    busy = false;
}

void rippl_log_debug(const char *text)
{
    if (!debug_enabled || text == NULL || text[0] == '\0' || busy) {
        return;
    }
    busy = true;
    if (ensure_banner()) {
        (void)write_stamped_text(text);
    }
    busy = false;
}

static void copy_detail(char *destination, size_t capacity, const char *source)
{
    size_t index = 0;
    if (source != NULL) {
        while (index + 1 < capacity && source[index] != '\0') {
            char c = source[index];
            destination[index] = c == '\n' || c == '\r' ? ' ' : c;
            index++;
        }
    }
    destination[index] = '\0';
}

static bool same_text(const char *left, const char *right)
{
    size_t index = 0;
    while (left[index] != '\0' && left[index] == right[index]) {
        index++;
    }
    return left[index] == right[index];
}

void rippl_log_set_card_full(bool full)
{
    if (busy) {
        return;
    }
    busy = true;
    if (ensure_banner()) {
        uint32_t wanted = full ? (banner_flags | (uint32_t)RIPPL_LOG_FLAG_CARD_FULL)
                               : (banner_flags & ~(uint32_t)RIPPL_LOG_FLAG_CARD_FULL);
        if (wanted != banner_flags) {
            banner_flags = wanted;
            if (full) {
                StringBuilder builder = string_builder_make(card_full_time, sizeof card_full_time);
                format_timestamp(&builder, false);
                (void)write_banner();
                (void)write_stamped_text("card full");
            } else {
                card_full_time[0] = '\0';
                (void)write_banner();
            }
        }
    }
    busy = false;
}

void rippl_log_mark_save_failed(uint32_t flag)
{
    flag &= RIPPL_LOG_SAVE_MASK;
    if (flag == 0 || busy) {
        return;
    }
    busy = true;
    if (ensure_banner() && (banner_flags & flag) == 0) {
        banner_flags |= flag;
        (void)write_banner();
    }
    busy = false;
}

void rippl_log_clear_save_failed(uint32_t flag)
{
    flag &= RIPPL_LOG_SAVE_MASK;
    if (flag == 0 || busy) {
        return;
    }
    busy = true;
    if (ensure_banner() && (banner_flags & flag) != 0) {
        banner_flags &= ~flag;
        (void)write_banner();
    }
    busy = false;
}

void rippl_log_update(HalUpdateRecord record)
{
    if (record.result == HAL_UPDATE_NONE || busy) {
        return;
    }
    char detail[DIAGNOSTICS_VALUE_CAPACITY];
    diagnostics_update_text(record, detail, sizeof detail);
    busy = true;
    if (ensure_banner()) {
        bool failed = record.result == HAL_UPDATE_FAILED || record.result == HAL_UPDATE_REFUSED;
        uint32_t wanted = failed ? (banner_flags | RIPPL_LOG_FLAG_UPDATE_FAILED)
                                 : (banner_flags & ~(uint32_t)RIPPL_LOG_FLAG_UPDATE_FAILED);
        char clipped[RIPPL_LOG_UPDATE_DETAIL_MAX + 1];
        copy_detail(clipped, sizeof clipped, failed ? detail : "");
        if (wanted != banner_flags || !same_text(update_detail, clipped)) {
            banner_flags = wanted;
            copy_detail(update_detail, sizeof update_detail, clipped);
            (void)write_banner();
        }
        (void)write_error_line("update", detail);
    }
    busy = false;
}

void rippl_log_append_block(uint32_t session, const char *block_text, const char *last_error)
{
    if (busy || lines > RIPPL_LOG_SESSION_LINES) {
        return;
    }
    busy = true;
    if (ensure_banner()) {
        bool has_error = last_error != NULL && last_error[0] != '\0';
        uint32_t wanted = has_error ? (banner_flags | RIPPL_LOG_FLAG_UPDATE_FAILED)
                                    : (banner_flags & ~(uint32_t)RIPPL_LOG_FLAG_UPDATE_FAILED);
        char clipped[RIPPL_LOG_UPDATE_DETAIL_MAX + 1];
        copy_detail(clipped, sizeof clipped, has_error ? last_error : "");
        if (wanted != banner_flags || session != banner_session ||
            !same_text(update_detail, clipped)) {
            banner_flags = wanted;
            banner_session = session;
            copy_detail(update_detail, sizeof update_detail, clipped);
            (void)write_banner();
        }
        bool ok = write_stamped_text("-----BEGIN UPDATE LOG-----");
        if (ok && block_text != NULL && block_text[0] != '\0') {
            uint32_t total = 0;
            const char *scan = block_text;
            while (*scan != '\0') {
                total++;
                while (*scan != '\0' && *scan != '\n') {
                    scan++;
                }
                if (*scan == '\n') {
                    scan++;
                }
            }
            uint32_t skip =
                total > RIPPL_LOG_BLOCK_MAX_LINES ? total - RIPPL_LOG_BLOCK_MAX_LINES : 0;
            const char *cursor = block_text;
            uint32_t seen = 0;
            while (ok && *cursor != '\0') {
                const char *end = cursor;
                while (*end != '\0' && *end != '\n') {
                    end++;
                }
                if (seen >= skip) {
                    ok = write_stamped_slice(cursor, (size_t)(end - cursor));
                }
                seen++;
                cursor = *end == '\n' ? end + 1 : end;
            }
        }
        if (ok && write_stamped_text("------END UPDATE LOG------")) {
            lines++;
        }
    }
    busy = false;
}
