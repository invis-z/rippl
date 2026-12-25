#include "usb_channel_device.h"

#include <string.h>

#include "app/app.h"
#include "board.h"
#include "emmc.h"
#include "hal/system.h"
#include "tusb.h"

enum {
    REQUEST_MICROSOFT = 0x20,
    REQUEST_MESSAGE = 0x21,
    MS_OS_20_DESCRIPTORS = 7,
    WINDOWS_8_1 = 0x06030000,
    SET_HEADER_BYTES = 10,
    SUBSET_HEADER_BYTES = 8,
    WINUSB_BYTES = 20,
    GUID_NAME_BYTES = 42,
    GUID_TEXT_BYTES = 80,
    GUID_BYTES = 10 + GUID_NAME_BYTES + GUID_TEXT_BYTES,
    MICROSOFT_CAPACITY = SET_HEADER_BYTES + 2 * SUBSET_HEADER_BYTES + WINUSB_BYTES + GUID_BYTES,
    REG_MULTI_SZ = 7,
    BOS_BYTES = TUD_BOS_DESC_LEN + TUD_BOS_MICROSOFT_OS_DESC_LEN,
    BOS_SET_LENGTH_AT = TUD_BOS_DESC_LEN + 24
};

static const char GUID_NAME[] = "DeviceInterfaceGUIDs";
static const char GUID_TEXT[] = "{6E1A5A5C-7E0E-4B0B-9C55-5F8E2A4C1D37}";

_Static_assert(2 * sizeof GUID_NAME == GUID_NAME_BYTES, "the property name is counted in UTF-16");
_Static_assert(2 * (sizeof GUID_TEXT + 1) == GUID_TEXT_BYTES,
               "the GUID list ends with an empty string");

static const uint8_t BOS[BOS_BYTES] = {
    TUD_BOS_DESCRIPTOR(BOS_BYTES, 1),
    TUD_BOS_MS_OS_20_DESCRIPTOR(MICROSOFT_CAPACITY, REQUEST_MICROSOFT),
};

static UsbChannel channel;
static UsbChannelMessage incoming;
static uint8_t microsoft[MICROSOFT_CAPACITY];
static uint32_t microsoft_length;
static uint8_t bos[BOS_BYTES];

static void put16(uint32_t value)
{
    microsoft[microsoft_length++] = (uint8_t)value;
    microsoft[microsoft_length++] = (uint8_t)(value >> 8);
}

static void put_wide(const char *text, uint32_t bytes)
{
    size_t length = strlen(text);
    for (uint32_t index = 0; index < bytes / 2; index++) {
        put16(index < length ? (uint8_t)text[index] : 0);
    }
}

static void put_winusb(void)
{
    put16(WINUSB_BYTES);
    put16(MS_OS_20_FEATURE_COMPATBLE_ID);
    memcpy(microsoft + microsoft_length, "WINUSB\0\0\0\0\0\0\0\0\0\0", WINUSB_BYTES - 4);
    microsoft_length += WINUSB_BYTES - 4;
}

static void put_guid(void)
{
    put16(GUID_BYTES);
    put16(MS_OS_20_FEATURE_REG_PROPERTY);
    put16(REG_MULTI_SZ);
    put16(GUID_NAME_BYTES);
    put_wide(GUID_NAME, GUID_NAME_BYTES);
    put16(GUID_TEXT_BYTES);
    put_wide(GUID_TEXT, GUID_TEXT_BYTES);
}

static void build_microsoft(uint8_t interface, bool only_interface)
{
    uint32_t features = WINUSB_BYTES + GUID_BYTES;
    uint32_t function = only_interface ? features : features + SUBSET_HEADER_BYTES;
    uint32_t total =
        SET_HEADER_BYTES + (only_interface ? function : function + SUBSET_HEADER_BYTES);
    microsoft_length = 0;
    put16(SET_HEADER_BYTES);
    put16(MS_OS_20_SET_HEADER_DESCRIPTOR);
    put16(WINDOWS_8_1 & 0xFFFFu);
    put16(WINDOWS_8_1 >> 16);
    put16(total);
    if (!only_interface) {
        put16(SUBSET_HEADER_BYTES);
        put16(MS_OS_20_SUBSET_HEADER_CONFIGURATION);
        put16(0);
        put16(function + SUBSET_HEADER_BYTES);
        put16(SUBSET_HEADER_BYTES);
        put16(MS_OS_20_SUBSET_HEADER_FUNCTION);
        put16(interface);
        put16(function);
    }
    put_winusb();
    put_guid();
    memcpy(bos, BOS, sizeof bos);
    bos[BOS_SET_LENGTH_AT] = (uint8_t)total;
    bos[BOS_SET_LENGTH_AT + 1] = (uint8_t)(total >> 8);
}

static void start(UsbChannelMode mode, UsbChannelFiles files, UsbChannelLoadTest load_test)
{
    usb_channel_start(&channel, (UsbChannelHost){.version = hal_system_version(),
                                                 .mode = mode,
                                                 .app_free = mode == USB_CHANNEL_MODE_CONNECTED,
                                                 .card_ready = board_card_present,
                                                 .set_clock = app_set_clock,
                                                 .change = app_change_setting,
                                                 .files = files,
                                                 .load_test = load_test});
}

void usb_channel_device_start(UsbChannelMode mode, uint8_t interface)
{
    start(mode, (UsbChannelFiles){0}, (UsbChannelLoadTest){0});
    build_microsoft(interface, false);
}

#ifdef RIPPL_USB_CHANNEL_ONLY
_Static_assert(sizeof(AppAudioReading) == USB_CHANNEL_TEXT_BYTES, "a reading fills the text");

static bool try_equalizer(uint32_t trial, const char *name)
{
    return trial <= APP_EQUALIZER_PRESET && app_try_equalizer((AppEqualizerTrial)trial, name);
}

static void read_audio(char *reading)
{
    AppAudioReading audio;
    app_read_audio(&audio);
    memcpy(reading, &audio, sizeof audio);
}

void usb_channel_device_start_with_files(uint32_t blocks)
{
    start(USB_CHANNEL_MODE_CONNECTED,
          (UsbChannelFiles){blocks, emmc_volume_read, emmc_volume_write, emmc_volume_trim,
                            app_reload_internal_files},
          (UsbChannelLoadTest){app_play_file, try_equalizer, read_audio});
    build_microsoft(0, true);
}

void usb_channel_device_move(void)
{
    if (channel.reading > 0 && tud_vendor_write_available() > 0) {
        uint32_t block[USB_CHANNEL_BLOCK_BYTES / 4];
        bool read = usb_channel_read(&channel, block);
        tud_vendor_write(block, read ? sizeof block : 0);
    }
}

bool usb_channel_device_moving(void)
{
    return usb_channel_moving(&channel);
}

void tud_vendor_rx_cb(uint8_t index, const uint8_t *buffer, uint32_t size)
{
    (void)index;
    usb_channel_write(&channel, buffer, size);
}
#endif

UsbChannelAsk usb_channel_device_ask(void)
{
    return usb_channel_take_ask(&channel);
}

const uint8_t *tud_descriptor_bos_cb(void)
{
    return bos;
}

static bool take_message(uint8_t port, uint8_t stage, const tusb_control_request_t *request)
{
    if (stage == CONTROL_STAGE_SETUP) {
        return request->wLength == sizeof incoming &&
               tud_control_xfer(port, request, &incoming, sizeof incoming);
    }
    if (stage == CONTROL_STAGE_ACK) {
        usb_channel_handle(&channel, &incoming);
    }
    return true;
}

static bool send_reply(uint8_t port, uint8_t stage, const tusb_control_request_t *request)
{
    if (stage == CONTROL_STAGE_SETUP) {
        return tud_control_xfer(port, request, &channel.reply, sizeof channel.reply);
    }
    if (stage == CONTROL_STAGE_ACK) {
        usb_channel_reply_sent(&channel);
    }
    return true;
}

bool tud_vendor_control_xfer_cb(uint8_t port, uint8_t stage, const tusb_control_request_t *request)
{
    bool in = request->bmRequestType_bit.direction == TUSB_DIR_IN;
    if (request->bRequest == REQUEST_MICROSOFT && request->wIndex == MS_OS_20_DESCRIPTORS && in) {
        return stage != CONTROL_STAGE_SETUP ||
               tud_control_xfer(port, request, microsoft, (uint16_t)microsoft_length);
    }
    if (request->bRequest != REQUEST_MESSAGE) {
        return false;
    }
    return in ? send_reply(port, stage, request) : take_message(port, stage, request);
}
