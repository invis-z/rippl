#include <string.h>

#include "check.h"
#include "device/usb_channel.h"

enum {
    FILE_BLOCKS = 16
};

static bool card;
static uint32_t clock_time;
static int32_t clock_offset;
static bool clock_saved;
static uint32_t changed_setting;
static uint32_t changed_value;
static char changed_text[USB_CHANNEL_TEXT_BYTES];

static bool card_ready(void)
{
    return card;
}

static bool set_clock(uint32_t unix_time, int32_t offset_minutes, bool save)
{
    clock_time = unix_time;
    clock_offset = offset_minutes;
    clock_saved = save;
    return true;
}

static bool change(uint32_t setting, uint32_t value, const char *text)
{
    changed_setting = setting;
    changed_value = value;
    memcpy(changed_text, text, sizeof changed_text);
    return setting == 1;
}

static uint8_t files[FILE_BLOCKS * USB_CHANNEL_BLOCK_BYTES];
static bool files_fail;
static uint32_t trimmed_block;
static uint32_t trimmed_count;
static int reloads;

static bool read_files(void *context, uint32_t block, uint32_t count, void *buffer)
{
    (void)context;
    memcpy(buffer, files + block * USB_CHANNEL_BLOCK_BYTES, count * USB_CHANNEL_BLOCK_BYTES);
    return !files_fail;
}

static bool write_files(void *context, uint32_t block, uint32_t count, const void *buffer)
{
    (void)context;
    memcpy(files + block * USB_CHANNEL_BLOCK_BYTES, buffer, count * USB_CHANNEL_BLOCK_BYTES);
    return !files_fail;
}

static bool trim_files(uint32_t block, uint32_t count)
{
    trimmed_block = block;
    trimmed_count = count;
    return true;
}

static void reload_files(void)
{
    reloads++;
}

static char played[USB_CHANNEL_LONG_TEXT_BYTES + 1];
static uint32_t tried;

static bool play(const char *path)
{
    strcpy(played, path);
    return path[0] == '/';
}

static bool equalize(uint32_t trial, const char *name)
{
    tried = trial;
    return strcmp(name, played) == 0;
}

static void read_audio(char *reading)
{
    memset(reading, 0xA5, USB_CHANNEL_TEXT_BYTES);
}

static UsbChannel channel_in(UsbChannelMode mode)
{
    UsbChannel channel;
    card = true;
    changed_setting = 0;
    files_fail = false;
    reloads = 0;
    usb_channel_start(&channel, (UsbChannelHost){.version = "1.2.3",
                                                 .mode = mode,
                                                 .app_free = mode == USB_CHANNEL_MODE_CONNECTED,
                                                 .card_ready = card_ready,
                                                 .set_clock = set_clock,
                                                 .change = change,
                                                 .files = {FILE_BLOCKS, read_files, write_files,
                                                           trim_files, reload_files},
                                                 .load_test = {play, equalize, read_audio}});
    return channel;
}

static UsbChannelMessage message(UsbChannelCommand code, uint32_t a, uint32_t b)
{
    return (UsbChannelMessage){
        .magic = USB_CHANNEL_MAGIC, .id = 7, .code = (uint16_t)code, .a = a, .b = b};
}

static UsbChannelStatus tell(UsbChannel *channel, UsbChannelCommand code, uint32_t a, uint32_t b)
{
    UsbChannelMessage request = message(code, a, b);
    usb_channel_handle(channel, &request);
    return (UsbChannelStatus)channel->reply.code;
}

static void hello_says_who_the_player_is(void)
{
    UsbChannel channel = channel_in(USB_CHANNEL_MODE_DAC);
    CHECK_EQUAL(USB_CHANNEL_OK, tell(&channel, USB_CHANNEL_HELLO, 0, 0));
    CHECK_EQUAL(USB_CHANNEL_MAGIC, channel.reply.magic);
    CHECK_EQUAL(7, channel.reply.id);
    CHECK_EQUAL(USB_CHANNEL_VERSION | USB_CHANNEL_MODE_DAC << 16, channel.reply.a);
    CHECK(strcmp(channel.reply.text, "1.2.3") == 0);
}

static void a_strange_message_is_not_carried_out(void)
{
    UsbChannel channel = channel_in(USB_CHANNEL_MODE_CONNECTED);
    UsbChannelMessage request = message(USB_CHANNEL_UPDATE, 0, 0);
    request.magic = 0;
    usb_channel_handle(&channel, &request);
    CHECK_EQUAL(USB_CHANNEL_UNKNOWN, channel.reply.code);
    CHECK_EQUAL(USB_CHANNEL_UNKNOWN, tell(&channel, (UsbChannelCommand)99, 0, 0));
    usb_channel_reply_sent(&channel);
    CHECK_EQUAL(USB_CHANNEL_ASK_NOTHING, usb_channel_take_ask(&channel));
}

static void an_ask_waits_until_the_computer_has_its_reply(void)
{
    UsbChannel channel = channel_in(USB_CHANNEL_MODE_CONNECTED);
    CHECK_EQUAL(USB_CHANNEL_OK, tell(&channel, USB_CHANNEL_UPDATE, 0, 0));
    CHECK_EQUAL(USB_CHANNEL_ASK_NOTHING, usb_channel_take_ask(&channel));
    usb_channel_reply_sent(&channel);
    CHECK_EQUAL(USB_CHANNEL_ASK_UPDATE, usb_channel_take_ask(&channel));
    CHECK_EQUAL(USB_CHANNEL_ASK_NOTHING, usb_channel_take_ask(&channel));
}

static void storage_needs_a_card(void)
{
    UsbChannel channel = channel_in(USB_CHANNEL_MODE_CONNECTED);
    card = false;
    CHECK_EQUAL(USB_CHANNEL_REFUSED, tell(&channel, USB_CHANNEL_MODE, USB_CHANNEL_MODE_STORAGE, 0));
    CHECK_EQUAL(USB_CHANNEL_OK, tell(&channel, USB_CHANNEL_MODE, USB_CHANNEL_MODE_DAC, 0));
    usb_channel_reply_sent(&channel);
    CHECK_EQUAL(USB_CHANNEL_ASK_DAC, usb_channel_take_ask(&channel));
    card = true;
    CHECK_EQUAL(USB_CHANNEL_OK, tell(&channel, USB_CHANNEL_MODE, USB_CHANNEL_MODE_STORAGE, 0));
    usb_channel_reply_sent(&channel);
    CHECK_EQUAL(USB_CHANNEL_ASK_STORAGE, usb_channel_take_ask(&channel));
    CHECK_EQUAL(USB_CHANNEL_REFUSED, tell(&channel, USB_CHANNEL_MODE, USB_CHANNEL_MODE_COUNT, 0));
}

static void asking_for_the_mode_it_is_in_changes_nothing(void)
{
    UsbChannel channel = channel_in(USB_CHANNEL_MODE_DAC);
    CHECK_EQUAL(USB_CHANNEL_OK, tell(&channel, USB_CHANNEL_MODE, USB_CHANNEL_MODE_DAC, 0));
    usb_channel_reply_sent(&channel);
    CHECK_EQUAL(USB_CHANNEL_ASK_NOTHING, usb_channel_take_ask(&channel));
    CHECK_EQUAL(USB_CHANNEL_OK, tell(&channel, USB_CHANNEL_MODE, USB_CHANNEL_MODE_CONNECTED, 0));
    usb_channel_reply_sent(&channel);
    CHECK_EQUAL(USB_CHANNEL_ASK_CONNECTED, usb_channel_take_ask(&channel));
}

static void a_drive_is_left_only_by_ejecting_it(void)
{
    UsbChannel channel = channel_in(USB_CHANNEL_MODE_STORAGE);
    CHECK_EQUAL(USB_CHANNEL_BUSY, tell(&channel, USB_CHANNEL_MODE, USB_CHANNEL_MODE_DAC, 0));
    CHECK_EQUAL(USB_CHANNEL_BUSY, tell(&channel, USB_CHANNEL_MODE, USB_CHANNEL_MODE_CONNECTED, 0));
    CHECK_EQUAL(USB_CHANNEL_BUSY, tell(&channel, USB_CHANNEL_UPDATE, 0, 0));
    CHECK_EQUAL(USB_CHANNEL_OK, tell(&channel, USB_CHANNEL_MODE, USB_CHANNEL_MODE_STORAGE, 0));
    usb_channel_reply_sent(&channel);
    CHECK_EQUAL(USB_CHANNEL_ASK_NOTHING, usb_channel_take_ask(&channel));
}

static void the_clock_is_saved_only_while_the_app_is_free(void)
{
    UsbChannel channel = channel_in(USB_CHANNEL_MODE_CONNECTED);
    CHECK_EQUAL(USB_CHANNEL_OK, tell(&channel, USB_CHANNEL_CLOCK, 1800000000u, (uint32_t)-300));
    CHECK_EQUAL(1800000000u, clock_time);
    CHECK_EQUAL(-300, clock_offset);
    CHECK(clock_saved);
    channel = channel_in(USB_CHANNEL_MODE_STORAGE);
    CHECK_EQUAL(USB_CHANNEL_OK, tell(&channel, USB_CHANNEL_CLOCK, 1800000000u, 60));
    CHECK(!clock_saved);
}

static void settings_and_rescans_wait_for_the_app(void)
{
    UsbChannel channel = channel_in(USB_CHANNEL_MODE_DAC);
    CHECK_EQUAL(USB_CHANNEL_BUSY, tell(&channel, USB_CHANNEL_SETTING, 1, 2));
    CHECK_EQUAL(0, changed_setting);
    CHECK_EQUAL(USB_CHANNEL_BUSY, tell(&channel, USB_CHANNEL_RESCAN, 0, 0));
    channel = channel_in(USB_CHANNEL_MODE_CONNECTED);
    CHECK_EQUAL(USB_CHANNEL_OK, tell(&channel, USB_CHANNEL_SETTING, 1, 2));
    CHECK_EQUAL(2, changed_value);
    CHECK_EQUAL(USB_CHANNEL_REFUSED, tell(&channel, USB_CHANNEL_SETTING, 9, 2));
    CHECK_EQUAL(USB_CHANNEL_OK, tell(&channel, USB_CHANNEL_RESCAN, 0, 0));
    usb_channel_reply_sent(&channel);
    CHECK_EQUAL(USB_CHANNEL_ASK_RESCAN, usb_channel_take_ask(&channel));
}

static void a_text_always_ends(void)
{
    UsbChannel channel = channel_in(USB_CHANNEL_MODE_CONNECTED);
    UsbChannelMessage request = message(USB_CHANNEL_SETTING, 1, 0);
    memset(request.text, 'x', sizeof request.text);
    usb_channel_handle(&channel, &request);
    CHECK_EQUAL(USB_CHANNEL_TEXT_BYTES - 1, strlen(changed_text));
}

static void blocks_are_written_and_read_back(void)
{
    static uint8_t data[4 * USB_CHANNEL_BLOCK_BYTES];
    uint8_t block[USB_CHANNEL_BLOCK_BYTES];
    UsbChannel channel = channel_in(USB_CHANNEL_MODE_CONNECTED);
    memset(data, 0x5A, sizeof data);
    data[3 * USB_CHANNEL_BLOCK_BYTES] = 7;
    CHECK_EQUAL(USB_CHANNEL_OK, tell(&channel, USB_CHANNEL_WRITE, 8, 8));
    usb_channel_write(&channel, data, sizeof data);
    CHECK(usb_channel_moving(&channel));
    usb_channel_write(&channel, data, sizeof data);
    CHECK(!usb_channel_moving(&channel));
    CHECK_EQUAL(USB_CHANNEL_OK, channel.reply.code);
    CHECK_EQUAL(USB_CHANNEL_OK, tell(&channel, USB_CHANNEL_READ, 12, 4));
    for (int index = 0; index < 4; index++) {
        CHECK(usb_channel_moving(&channel));
        CHECK(usb_channel_read(&channel, block));
    }
    CHECK_EQUAL(7, block[0]);
    CHECK(!usb_channel_moving(&channel));
}

static void blocks_outside_the_files_are_refused(void)
{
    UsbChannel channel = channel_in(USB_CHANNEL_MODE_CONNECTED);
    trimmed_count = 0;
    CHECK_EQUAL(USB_CHANNEL_REFUSED, tell(&channel, USB_CHANNEL_WRITE, FILE_BLOCKS, 4));
    CHECK_EQUAL(USB_CHANNEL_REFUSED, tell(&channel, USB_CHANNEL_WRITE, FILE_BLOCKS - 4, 8));
    CHECK_EQUAL(USB_CHANNEL_REFUSED, tell(&channel, USB_CHANNEL_WRITE, 4, UINT32_MAX - 3));
    CHECK_EQUAL(USB_CHANNEL_REFUSED, tell(&channel, USB_CHANNEL_WRITE, 0, 3));
    CHECK_EQUAL(USB_CHANNEL_REFUSED, tell(&channel, USB_CHANNEL_READ, 0, 0));
    CHECK_EQUAL(USB_CHANNEL_REFUSED, tell(&channel, USB_CHANNEL_TRIM, 1, FILE_BLOCKS));
    CHECK_EQUAL(0, trimmed_count);
    CHECK(!usb_channel_moving(&channel));
}

static void a_failed_move_is_told_and_stops(void)
{
    static const uint8_t DATA[4 * USB_CHANNEL_BLOCK_BYTES];
    uint8_t block[USB_CHANNEL_BLOCK_BYTES];
    UsbChannel channel = channel_in(USB_CHANNEL_MODE_CONNECTED);
    files_fail = true;
    CHECK_EQUAL(USB_CHANNEL_OK, tell(&channel, USB_CHANNEL_WRITE, 0, 8));
    usb_channel_write(&channel, DATA, sizeof DATA);
    CHECK_EQUAL(USB_CHANNEL_FAILED, channel.reply.code);
    CHECK(!usb_channel_moving(&channel));
    CHECK_EQUAL(USB_CHANNEL_OK, tell(&channel, USB_CHANNEL_READ, 0, 8));
    CHECK(!usb_channel_read(&channel, block));
    CHECK_EQUAL(USB_CHANNEL_FAILED, channel.reply.code);
    CHECK(!usb_channel_moving(&channel));
}

static void an_empty_packet_changes_nothing(void)
{
    static const uint8_t DATA[4 * USB_CHANNEL_BLOCK_BYTES];
    UsbChannel channel = channel_in(USB_CHANNEL_MODE_CONNECTED);
    CHECK_EQUAL(USB_CHANNEL_OK, tell(&channel, USB_CHANNEL_WRITE, 0, 4));
    files_fail = true;
    usb_channel_write(&channel, DATA, 0);
    CHECK_EQUAL(USB_CHANNEL_OK, channel.reply.code);
    files_fail = false;
    usb_channel_write(&channel, DATA, sizeof DATA);
    CHECK_EQUAL(USB_CHANNEL_OK, channel.reply.code);
    CHECK(!usb_channel_moving(&channel));
}

static void the_rest_can_be_trimmed_and_the_files_reloaded(void)
{
    UsbChannel channel = channel_in(USB_CHANNEL_MODE_CONNECTED);
    CHECK_EQUAL(USB_CHANNEL_OK, tell(&channel, USB_CHANNEL_TRIM, 5, FILE_BLOCKS - 5));
    CHECK_EQUAL(5, trimmed_block);
    CHECK_EQUAL(FILE_BLOCKS - 5, trimmed_count);
    CHECK_EQUAL(USB_CHANNEL_OK, tell(&channel, USB_CHANNEL_RELOAD, 0, 0));
    CHECK_EQUAL(1, reloads);
    channel = channel_in(USB_CHANNEL_MODE_STORAGE);
    CHECK_EQUAL(USB_CHANNEL_BUSY, tell(&channel, USB_CHANNEL_RELOAD, 0, 0));
    CHECK_EQUAL(USB_CHANNEL_BUSY, tell(&channel, USB_CHANNEL_WRITE, 0, 4));
}

static UsbChannelStatus send_text(UsbChannel *channel, uint32_t at, const char *text)
{
    UsbChannelMessage request = message(USB_CHANNEL_TEXT, at, 0);
    size_t length = strlen(text);
    memcpy(request.text, text, length < sizeof request.text ? length : sizeof request.text);
    usb_channel_handle(channel, &request);
    return (UsbChannelStatus)channel->reply.code;
}

static void a_load_test_plays_a_long_path_and_reads_the_audio(void)
{
    static const char PATH[] = "/Rippl worst case tests/Worst/FLAC 24 small 352800.flac";
    UsbChannel channel = channel_in(USB_CHANNEL_MODE_CONNECTED);
    CHECK_EQUAL(USB_CHANNEL_OK, send_text(&channel, 0, PATH));
    CHECK_EQUAL(USB_CHANNEL_OK, send_text(&channel, 32, PATH + 32));
    CHECK_EQUAL(USB_CHANNEL_OK, tell(&channel, USB_CHANNEL_PLAY, 0, 0));
    CHECK(strcmp(played, PATH) == 0);
    CHECK_EQUAL(USB_CHANNEL_OK, tell(&channel, USB_CHANNEL_EQUALIZER, 2, 0));
    CHECK_EQUAL(2, tried);
    CHECK_EQUAL(USB_CHANNEL_OK, tell(&channel, USB_CHANNEL_AUDIO, 0, 0));
    CHECK_EQUAL(0xA5, (uint8_t)channel.reply.text[31]);
    CHECK_EQUAL(USB_CHANNEL_OK, send_text(&channel, 0, "none"));
    CHECK_EQUAL(USB_CHANNEL_REFUSED, tell(&channel, USB_CHANNEL_PLAY, 0, 0));
    CHECK_EQUAL(USB_CHANNEL_REFUSED, send_text(&channel, 128, "x"));
    CHECK_EQUAL(USB_CHANNEL_REFUSED, send_text(&channel, 5, "x"));
    CHECK_EQUAL(USB_CHANNEL_REFUSED, send_text(&channel, UINT32_MAX - 31, "x"));
    channel = channel_in(USB_CHANNEL_MODE_DAC);
    CHECK_EQUAL(USB_CHANNEL_BUSY, tell(&channel, USB_CHANNEL_AUDIO, 0, 0));
    CHECK_EQUAL(USB_CHANNEL_BUSY, tell(&channel, USB_CHANNEL_PLAY, 0, 0));
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(hello_says_who_the_player_is),
        TEST_CASE(a_strange_message_is_not_carried_out),
        TEST_CASE(an_ask_waits_until_the_computer_has_its_reply),
        TEST_CASE(storage_needs_a_card),
        TEST_CASE(asking_for_the_mode_it_is_in_changes_nothing),
        TEST_CASE(a_drive_is_left_only_by_ejecting_it),
        TEST_CASE(the_clock_is_saved_only_while_the_app_is_free),
        TEST_CASE(settings_and_rescans_wait_for_the_app),
        TEST_CASE(a_text_always_ends),
        TEST_CASE(blocks_are_written_and_read_back),
        TEST_CASE(blocks_outside_the_files_are_refused),
        TEST_CASE(a_failed_move_is_told_and_stops),
        TEST_CASE(an_empty_packet_changes_nothing),
        TEST_CASE(the_rest_can_be_trimmed_and_the_files_reloaded),
        TEST_CASE(a_load_test_plays_a_long_path_and_reads_the_audio),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
