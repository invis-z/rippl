#include <stdio.h>
#include <string.h>

#include "app/rippl_log.h"
#include "check.h"
#include "clock_store.h"
#include "fake_hal.h"

static ClockStore clock_store;

static void start(bool can_make_file)
{
    fake_hal_reset();
    fake_hal_set_reserve_result(can_make_file ? HAL_RESERVE_CREATED : HAL_RESERVE_FAILED);
    rippl_log_forget();
    rippl_log_use_clock(NULL);
    rippl_log_set_debug(false);
}

static const uint8_t *file_bytes(uint32_t *size)
{
    return fake_hal_file_bytes(RIPPL_LOG_PATH, size);
}

static const char *body_text(void)
{
    static char copy[16384];
    uint32_t size = 0;
    const uint8_t *bytes = file_bytes(&size);
    if (bytes == NULL || size <= RIPPL_LOG_BANNER_BYTES) {
        return "";
    }
    uint32_t length = size - RIPPL_LOG_BANNER_BYTES;
    if (length >= sizeof copy) {
        length = sizeof copy - 1;
    }
    memcpy(copy, bytes + RIPPL_LOG_BANNER_BYTES, length);
    copy[length] = '\0';
    return copy;
}

static void prepare_creates_a_valid_512_byte_banner_and_normal_boot_writes_nothing(void)
{
    start(true);
    bool created = false;
    bool full = false;
    CHECK(rippl_log_prepare(&created, &full));
    CHECK(created);
    CHECK(!full);
    uint32_t size = 0;
    const uint8_t *bytes = file_bytes(&size);
    CHECK(bytes != NULL);
    CHECK_EQUAL(RIPPL_LOG_BANNER_BYTES, size);
    RipplLogBanner banner = {0};
    CHECK(rippl_log_parse_banner(bytes, size, &banner));
    CHECK_EQUAL(0u, banner.flags);
    CHECK_EQUAL(0u, banner.session);
    for (int row = 0; row < 8; row++) {
        CHECK_EQUAL('\n', bytes[row * 64 + 63]);
    }

    int writes_before = fake_hal_write_at_count();
    rippl_log_forget();
    fake_hal_set_reserve_result(HAL_RESERVE_EXISTS);
    CHECK(rippl_log_prepare(&created, &full));
    CHECK(!created);
    CHECK_EQUAL(writes_before, fake_hal_write_at_count());
}

static void banner_crc_catches_corruption(void)
{
    start(true);
    CHECK(rippl_log_prepare(NULL, NULL));
    uint32_t size = 0;
    const uint8_t *bytes = file_bytes(&size);
    uint8_t damaged[RIPPL_LOG_BANNER_BYTES];
    memcpy(damaged, bytes, sizeof damaged);
    damaged[11] = damaged[11] == '0' ? '1' : '0';
    RipplLogBanner parsed = {0};
    CHECK(!rippl_log_parse_banner(damaged, sizeof damaged, &parsed));
}

static void timestamps_use_clock_or_zero_date_uptime(void)
{
    start(true);
    fake_hal_set_milliseconds((2u * 3600u + 5u * 60u + 9u) * 1000u);
    rippl_log_add("can't open", "/Music/a.flac");
    CHECK(strcmp("[0000-00-00 02:05:09] can't open: /Music/a.flac\n", body_text()) == 0);

    Settings settings = settings_defaults();
    fake_hal_set_time((HalTime){.present = true,
                                .valid = true,
                                .year = 2026,
                                .month = 11,
                                .day = 27,
                                .hour = 21,
                                .minute = 14,
                                .second = 3});
    clock_store_start(&clock_store, &settings, 5000);
    fake_hal_set_milliseconds(5000);
    rippl_log_use_clock(&clock_store);
    rippl_log_add("bad format", "/Music/b.ogg");
    CHECK(strstr(body_text(), "[2026-11-27 21:14:03] bad format: /Music/b.ogg\n") != NULL);
}

static void multiline_messages_are_split_into_stamped_lines(void)
{
    start(true);
    fake_hal_set_milliseconds(1000);
    rippl_log_add("first line\nsecond line\r\nthird line", "");
    CHECK(strcmp("[0000-00-00 00:00:01] first line\n"
                 "[0000-00-00 00:00:01] second line\n"
                 "[0000-00-00 00:00:01] third line\n",
                 body_text()) == 0);
}

static void banner_flags_update_short_names_card_full_and_update_status(void)
{
    start(true);
    fake_hal_set_milliseconds(65000);
    rippl_log_set_card_full(true);
    rippl_log_mark_save_failed(RIPPL_LOG_FLAG_SAVE_BOOKMARK);
    rippl_log_mark_save_failed(RIPPL_LOG_FLAG_SAVE_SETTINGS);
    rippl_log_update((HalUpdateRecord){.result = HAL_UPDATE_REFUSED, .detail = 3});
    uint32_t size = 0;
    const uint8_t *bytes = file_bytes(&size);
    RipplLogBanner banner = {0};
    CHECK(rippl_log_parse_banner(bytes, size, &banner));
    CHECK_EQUAL(RIPPL_LOG_FLAG_CARD_FULL | RIPPL_LOG_FLAG_SAVE_BOOKMARK |
                    RIPPL_LOG_FLAG_SAVE_SETTINGS | RIPPL_LOG_FLAG_UPDATE_FAILED,
                banner.flags);
    char banner_text[RIPPL_LOG_BANNER_BYTES + 1];
    memcpy(banner_text, bytes, RIPPL_LOG_BANNER_BYTES);
    banner_text[RIPPL_LOG_BANNER_BYTES] = '\0';
    CHECK(strstr(banner_text, " CARD FULL  0000-00-00 00:01") != NULL);
    CHECK(strstr(banner_text, " Couldn't save: bookmark, settings") != NULL);
    CHECK(strstr(banner_text, " Update failed: Refused E3") != NULL);
    CHECK(strstr(body_text(), "update: Refused E3\n") != NULL);

    rippl_log_clear_save_failed(RIPPL_LOG_FLAG_SAVE_SETTINGS);
    rippl_log_update((HalUpdateRecord){.result = HAL_UPDATE_INSTALLED, .emmc_replied = false});
    bytes = file_bytes(&size);
    CHECK(rippl_log_parse_banner(bytes, size, &banner));
    CHECK_EQUAL(RIPPL_LOG_FLAG_CARD_FULL | RIPPL_LOG_FLAG_SAVE_BOOKMARK, banner.flags);
}

static void recovery_block_caps_at_64_lines_and_counts_as_one_entry(void)
{
    start(true);
    fake_hal_set_milliseconds(2000);
    char big[2048];
    size_t used = 0;
    for (int index = 1; index <= 70; index++) {
        used += (size_t)snprintf(big + used, sizeof big - used, "line %d\n", index);
    }
    rippl_log_append_block(7, big, "E: slot B CRC mismatch");
    uint32_t size = 0;
    const uint8_t *bytes = file_bytes(&size);
    RipplLogBanner banner = {0};
    CHECK(rippl_log_parse_banner(bytes, size, &banner));
    CHECK_EQUAL(7u, banner.session);
    CHECK((banner.flags & RIPPL_LOG_FLAG_UPDATE_FAILED) != 0);
    const char *body = body_text();
    CHECK(strstr(body, "[0000-00-00 00:00:02] -----BEGIN UPDATE LOG-----\n") != NULL);
    CHECK(strstr(body, "[0000-00-00 00:00:02] line 6\n") == NULL);
    CHECK(strstr(body, "[0000-00-00 00:00:02] line 7\n") != NULL);
    CHECK(strstr(body, "[0000-00-00 00:00:02] line 70\n") != NULL);
    CHECK(strstr(body, "[0000-00-00 00:00:02] ------END UPDATE LOG------\n") != NULL);

    for (int index = 0; index < RIPPL_LOG_SESSION_LINES; index++) {
        char path[32];
        snprintf(path, sizeof path, "/Music/%d.flac", index);
        rippl_log_add("bad", path);
    }
    CHECK(strstr(body_text(), "too many errors") != NULL);
}

static void debug_log_is_gated_by_toggle_and_write_failure_stops_retrying(void)
{
    start(true);
    fake_hal_set_milliseconds(3000);
    rippl_log_debug("rescan: hidden");
    CHECK(body_text()[0] == '\0');
    rippl_log_set_debug(true);
    rippl_log_debug("rescan: 10 tracks, 42 ms");
    CHECK(strstr(body_text(), "[0000-00-00 00:00:03] rescan: 10 tracks, 42 ms\n") != NULL);

    fake_hal_fail_file_writes(true);
    int before = fake_hal_write_at_count();
    rippl_log_add("fail1", "/a");
    int after_first = fake_hal_write_at_count();
    CHECK(after_first > before);
    rippl_log_add("fail2", "/b");
    CHECK_EQUAL(after_first, fake_hal_write_at_count());
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(prepare_creates_a_valid_512_byte_banner_and_normal_boot_writes_nothing),
        TEST_CASE(banner_crc_catches_corruption),
        TEST_CASE(timestamps_use_clock_or_zero_date_uptime),
        TEST_CASE(multiline_messages_are_split_into_stamped_lines),
        TEST_CASE(banner_flags_update_short_names_card_full_and_update_status),
        TEST_CASE(recovery_block_caps_at_64_lines_and_counts_as_one_entry),
        TEST_CASE(debug_log_is_gated_by_toggle_and_write_failure_stops_retrying),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
