#include <string.h>

#include "check.h"
#include "device/usb_channel.h"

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

static UsbChannel channel_in(UsbChannelMode mode)
{
    UsbChannel channel;
    card = true;
    changed_setting = 0;
    usb_channel_start(&channel, (UsbChannelHost){.version = "1.2.3",
                                                 .mode = mode,
                                                 .app_free = mode == USB_CHANNEL_MODE_CONNECTED,
                                                 .card_ready = card_ready,
                                                 .set_clock = set_clock,
                                                 .change = change});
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
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
