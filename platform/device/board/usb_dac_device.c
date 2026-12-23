#include "usb_dac_device.h"

#include <stddef.h>

#include "tusb.h"
#include "usb_channel_device.h"
#include "usb_dwc2.h"
#include "usb_stack.h"

enum {
    USB_VENDOR = 0x1209,
    UAC1_PRODUCT = 0x0006,
    UAC1_RELEASE = 0x0101,
    UAC1_VERSION = 0x0210,
    UAC2_PRODUCT = 0x0007,
    UAC2_RELEASE = 0x0100,
    UAC2_VERSION = 0x0210,
    CONTROL_INTERFACE = 0,
    STREAMING_INTERFACE = 1,
    HID_INTERFACE = 2,
    CHANNEL_INTERFACE = 3,
    INTERFACE_COUNT = 4,
    DATA_ENDPOINT = 0x01,
    FEEDBACK_ENDPOINT = 0x81,
    HID_ENDPOINT = 0x82,
    HID_PACKET = 8,
    FULL_SPEED_HID_INTERVAL = 10,
    HIGH_SPEED_HID_INTERVAL = 7,
    FEEDBACK_INTERVAL = 4,
    FEEDBACK_BYTES = 4,
    MAX_POWER_MA = 100,
    CLOCK_ID = 0x10,
    INPUT_TERMINAL_ID = 1,
    FEATURE_UNIT_ID = 2,
    OUTPUT_TERMINAL_ID = 3,
    STEREO = 2,
    STEREO_LAYOUT = 0x0003,
    MASTER_MUTE_VOLUME_UAC1 = 0x0003,
    MASTER_MUTE_VOLUME_UAC2 = 0x0000000F,
    CLOCK_CONTROLS = 0x07,
    UAC1_FRAMES_16 = 96000 / 1000 + 1,
    UAC1_FRAMES_24 = 48000 / 1000 + 1,
    UAC2_FRAMES = 384000 / 8000 + 1,
    UAC1_PACKET_16 = UAC1_FRAMES_16 * STEREO * 2,
    UAC1_PACKET_24 = UAC1_FRAMES_24 * STEREO * 3,
    UAC2_PACKET_16 = UAC2_FRAMES * STEREO * 2,
    UAC2_PACKET_32 = UAC2_FRAMES * STEREO * 4,
    UAC1_LAST_ALT = 2,
    UAC1_HIGHEST_WIDE_RATE = 48000,
    UAC2_LAST_ALT = 3,
    VOLUME_MIN = -16384,
    VOLUME_MAX = 0,
    VOLUME_RESOLUTION = 128,
    RANGE_ENTRY_BYTES = 12,
    REPLY_CAPACITY = 2 + 8 * RANGE_ENTRY_BYTES,
    REPORT_LENGTH = 1,
    UAC1_UNITS_LENGTH = TUD_AUDIO10_DESC_INPUT_TERM_LEN + TUD_AUDIO10_DESC_FEATURE_UNIT_LEN(2) +
                        TUD_AUDIO10_DESC_OUTPUT_TERM_LEN,
    UAC1_SETTING_LENGTH = TUD_AUDIO10_DESC_STD_AS_LEN + TUD_AUDIO10_DESC_CS_AS_INT_LEN +
                          TUD_AUDIO10_DESC_STD_AS_ISO_EP_LEN + TUD_AUDIO10_DESC_CS_AS_ISO_EP_LEN,
    UAC1_LENGTH = TUD_CONFIG_DESC_LEN + TUD_AUDIO10_DESC_STD_AC_LEN +
                  TUD_AUDIO10_DESC_CS_AC_LEN(1) + UAC1_UNITS_LENGTH + TUD_AUDIO10_DESC_STD_AS_LEN +
                  UAC1_LAST_ALT * UAC1_SETTING_LENGTH + TUD_AUDIO10_DESC_TYPE_I_FORMAT_LEN(4) +
                  TUD_AUDIO10_DESC_TYPE_I_FORMAT_LEN(2) + TUD_HID_DESC_LEN +
                  USB_CHANNEL_INTERFACE_LENGTH,
    UAC2_UNITS_LENGTH = TUD_AUDIO20_DESC_CLK_SRC_LEN + TUD_AUDIO20_DESC_INPUT_TERM_LEN +
                        TUD_AUDIO20_DESC_FEATURE_UNIT_LEN(2) + TUD_AUDIO20_DESC_OUTPUT_TERM_LEN,
    UAC2_SETTING_LENGTH = TUD_AUDIO20_DESC_STD_AS_LEN + TUD_AUDIO20_DESC_CS_AS_INT_LEN +
                          TUD_AUDIO20_DESC_TYPE_I_FORMAT_LEN + TUD_AUDIO20_DESC_STD_AS_ISO_EP_LEN +
                          TUD_AUDIO20_DESC_CS_AS_ISO_EP_LEN + TUD_AUDIO20_DESC_STD_AS_ISO_FB_EP_LEN,
    UAC2_LENGTH = TUD_CONFIG_DESC_LEN + TUD_AUDIO20_DESC_IAD_LEN + TUD_AUDIO20_DESC_STD_AC_LEN +
                  TUD_AUDIO20_DESC_CS_AC_LEN + UAC2_UNITS_LENGTH + TUD_AUDIO20_DESC_STD_AS_LEN +
                  UAC2_LAST_ALT * UAC2_SETTING_LENGTH + TUD_HID_DESC_LEN +
                  USB_CHANNEL_INTERFACE_LENGTH
};

#define UAC1_SETTING(alt, bytes, packet, ...)                                                      \
    TUD_AUDIO10_DESC_STD_AS_INT(STREAMING_INTERFACE, alt, 1, 0),                                   \
        TUD_AUDIO10_DESC_CS_AS_INT(INPUT_TERMINAL_ID, 1, AUDIO10_DATA_FORMAT_TYPE_I_PCM),          \
        TUD_AUDIO10_DESC_TYPE_I_FORMAT(STEREO, bytes, 8 * (bytes), __VA_ARGS__),                   \
        TUD_AUDIO10_DESC_STD_AS_ISO_EP(                                                            \
            DATA_ENDPOINT, TUSB_XFER_ISOCHRONOUS | TUSB_ISO_EP_ATT_ADAPTIVE, packet, 1, 0),        \
        TUD_AUDIO10_DESC_CS_AS_ISO_EP(AUDIO10_CS_AS_ISO_DATA_EP_ATT_SAMPLING_FRQ, 0, 0)

#define UAC2_SETTING(alt, bytes, bits, packet)                                                     \
    TUD_AUDIO20_DESC_STD_AS_INT(STREAMING_INTERFACE, alt, 2, 0),                                   \
        TUD_AUDIO20_DESC_CS_AS_INT(INPUT_TERMINAL_ID, 0, AUDIO20_FORMAT_TYPE_I,                    \
                                   AUDIO20_DATA_FORMAT_TYPE_I_PCM, STEREO, STEREO_LAYOUT, 0),      \
        TUD_AUDIO20_DESC_TYPE_I_FORMAT(bytes, bits),                                               \
        TUD_AUDIO20_DESC_STD_AS_ISO_EP(                                                            \
            DATA_ENDPOINT, TUSB_XFER_ISOCHRONOUS | TUSB_ISO_EP_ATT_ASYNCHRONOUS, packet, 1),       \
        TUD_AUDIO20_DESC_CS_AS_ISO_EP(0, 0, 0, 0),                                                 \
        TUD_AUDIO20_DESC_STD_AS_ISO_FB_EP(FEEDBACK_ENDPOINT, FEEDBACK_BYTES, FEEDBACK_INTERVAL)

static const uint32_t UAC1_RATES[] = {44100, 48000, 88200, 96000};
static const uint32_t UAC2_RATES[] = {44100, 48000, 88200, 96000, 176400, 192000, 352800, 384000};

static const uint8_t REPORT_DESCRIPTOR[] = {
    0x05, 0x0C, 0x09, 0x01, 0xA1, 0x01, 0x15, 0x00, 0x25, 0x01, 0x09, 0xCD, 0x09, 0xB5, 0x09,
    0xB6, 0x75, 0x01, 0x95, 0x03, 0x81, 0x02, 0x75, 0x05, 0x95, 0x01, 0x81, 0x03, 0xC0};

static const tusb_desc_device_t UAC1_DEVICE = {
    .bLength = sizeof(tusb_desc_device_t),
    .bDescriptorType = TUSB_DESC_DEVICE,
    .bcdUSB = UAC1_VERSION,
    .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor = USB_VENDOR,
    .idProduct = UAC1_PRODUCT,
    .bcdDevice = UAC1_RELEASE,
    .iManufacturer = 1,
    .iProduct = 2,
    .iSerialNumber = 3,
    .bNumConfigurations = 1,
};

static const tusb_desc_device_t UAC2_DEVICE = {
    .bLength = sizeof(tusb_desc_device_t),
    .bDescriptorType = TUSB_DESC_DEVICE,
    .bcdUSB = UAC2_VERSION,
    .bDeviceClass = TUSB_CLASS_MISC,
    .bDeviceSubClass = MISC_SUBCLASS_COMMON,
    .bDeviceProtocol = MISC_PROTOCOL_IAD,
    .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor = USB_VENDOR,
    .idProduct = UAC2_PRODUCT,
    .bcdDevice = UAC2_RELEASE,
    .iManufacturer = 1,
    .iProduct = 2,
    .iSerialNumber = 3,
    .bNumConfigurations = 1,
};

static const tusb_desc_device_qualifier_t UAC2_QUALIFIER = {
    .bLength = sizeof(tusb_desc_device_qualifier_t),
    .bDescriptorType = TUSB_DESC_DEVICE_QUALIFIER,
    .bcdUSB = UAC2_VERSION,
    .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
    .bNumConfigurations = 1,
};

static const uint8_t UAC1_CONFIGURATION[] = {
    TUD_CONFIG_DESCRIPTOR(1, INTERFACE_COUNT, 0, UAC1_LENGTH, 0, MAX_POWER_MA),
    TUD_AUDIO10_DESC_STD_AC(CONTROL_INTERFACE, 0, 0),
    TUD_AUDIO10_DESC_CS_AC(0x0100, UAC1_UNITS_LENGTH, STREAMING_INTERFACE),
    TUD_AUDIO10_DESC_INPUT_TERM(INPUT_TERMINAL_ID, AUDIO_TERM_TYPE_USB_STREAMING, 0, STEREO,
                                STEREO_LAYOUT, 0, 0),
    TUD_AUDIO10_DESC_FEATURE_UNIT(FEATURE_UNIT_ID, INPUT_TERMINAL_ID, 0, MASTER_MUTE_VOLUME_UAC1, 0,
                                  0),
    TUD_AUDIO10_DESC_OUTPUT_TERM(OUTPUT_TERMINAL_ID, AUDIO_TERM_TYPE_OUT_HEADPHONES, 0,
                                 FEATURE_UNIT_ID, 0),
    TUD_AUDIO10_DESC_STD_AS_INT(STREAMING_INTERFACE, 0, 0, 0),
    UAC1_SETTING(1, 2, UAC1_PACKET_16, 44100, 48000, 88200, 96000),
    UAC1_SETTING(2, 3, UAC1_PACKET_24, 44100, 48000),
    TUD_HID_DESCRIPTOR(HID_INTERFACE, 0, HID_ITF_PROTOCOL_NONE, sizeof REPORT_DESCRIPTOR,
                       HID_ENDPOINT, HID_PACKET, FULL_SPEED_HID_INTERVAL),
    USB_CHANNEL_INTERFACE(CHANNEL_INTERFACE),
};

static const uint8_t UAC2_CONFIGURATION[] = {
    TUD_CONFIG_DESCRIPTOR(1, INTERFACE_COUNT, 0, UAC2_LENGTH, 0, MAX_POWER_MA),
    TUD_AUDIO20_DESC_IAD(CONTROL_INTERFACE, 2, 0),
    TUD_AUDIO20_DESC_STD_AC(CONTROL_INTERFACE, 0, 0),
    TUD_AUDIO20_DESC_CS_AC(0x0200, AUDIO20_FUNC_DESKTOP_SPEAKER, UAC2_UNITS_LENGTH, 0),
    TUD_AUDIO20_DESC_CLK_SRC(CLOCK_ID, AUDIO20_CLOCK_SOURCE_ATT_INT_PRO_CLK, CLOCK_CONTROLS, 0, 0),
    TUD_AUDIO20_DESC_INPUT_TERM(INPUT_TERMINAL_ID, AUDIO_TERM_TYPE_USB_STREAMING, 0, CLOCK_ID,
                                STEREO, STEREO_LAYOUT, 0, 0, 0),
    TUD_AUDIO20_DESC_FEATURE_UNIT(FEATURE_UNIT_ID, INPUT_TERMINAL_ID, 0, MASTER_MUTE_VOLUME_UAC2, 0,
                                  0),
    TUD_AUDIO20_DESC_OUTPUT_TERM(OUTPUT_TERMINAL_ID, AUDIO_TERM_TYPE_OUT_HEADPHONES, 0,
                                 FEATURE_UNIT_ID, CLOCK_ID, 0, 0),
    TUD_AUDIO20_DESC_STD_AS_INT(STREAMING_INTERFACE, 0, 0, 0),
    UAC2_SETTING(1, 2, 16, UAC2_PACKET_16),
    UAC2_SETTING(2, 4, 24, UAC2_PACKET_32),
    UAC2_SETTING(3, 4, 32, UAC2_PACKET_32),
    TUD_HID_DESCRIPTOR(HID_INTERFACE, 0, HID_ITF_PROTOCOL_NONE, sizeof REPORT_DESCRIPTOR,
                       HID_ENDPOINT, HID_PACKET, HIGH_SPEED_HID_INTERVAL),
    USB_CHANNEL_INTERFACE(CHANNEL_INTERFACE),
};

_Static_assert(sizeof UAC1_CONFIGURATION == UAC1_LENGTH, "the UAC1 length matches its parts");
_Static_assert(sizeof UAC2_CONFIGURATION == UAC2_LENGTH, "the UAC2 length matches its parts");
_Static_assert(UAC1_PACKET_24 <= CFG_TUD_AUDIO_FUNC_1_EP_OUT_SZ_MAX, "the UAC1 packet fits");
_Static_assert(UAC2_PACKET_32 <= CFG_TUD_AUDIO_FUNC_1_EP_OUT_SZ_MAX, "the UAC2 packet fits");

static const UsbDescriptors UAC1 = {(const uint8_t *)&UAC1_DEVICE, NULL, UAC1_CONFIGURATION, NULL};

static const UsbDescriptors UAC2 = {(const uint8_t *)&UAC2_DEVICE, (const uint8_t *)&UAC2_QUALIFIER,
                                    UAC2_CONFIGURATION, UAC1_CONFIGURATION};

static bool only_uac1;
static UsbDacReceive receiver;
static uint8_t alt;
static uint32_t rate;
static bool muted;
static int16_t volume;
static uint8_t changes;
static uint8_t report;
static uint32_t requests;
static uint8_t reply[REPLY_CAPACITY];
static uint8_t packet[CFG_TUD_AUDIO_FUNC_1_EP_OUT_SZ_MAX];

static const UsbDescriptors *choose(void)
{
    return usb_dac_device_uac2() ? &UAC2 : &UAC1;
}

void usb_dac_device_start(bool always_uac1, uint32_t serial, UsbDacReceive receive)
{
    only_uac1 = always_uac1;
    receiver = receive;
    alt = 0;
    rate = USB_DAC_DEFAULT_RATE;
    muted = false;
    volume = 0;
    changes = 0;
    report = 0;
    requests = 0;
    usb_dwc2_clear_counters();
    usb_channel_device_start(USB_CHANNEL_MODE_DAC, CHANNEL_INTERFACE, false);
    usb_stack_start(choose, serial, !always_uac1);
}

static void set_alt(uint8_t setting)
{
    if (alt != setting) {
        alt = setting;
        changes |= USB_DAC_CHANGED_FORMAT;
    }
}

void usb_dac_device_task(void)
{
    tud_task();
    if (!tud_mounted()) {
        set_alt(0);
    }
}

bool usb_dac_device_host_seen(void)
{
    return tud_connected();
}

bool usb_dac_device_uac2(void)
{
    return !only_uac1 && usb_stack_high_speed();
}

uint8_t usb_dac_device_take_changes(void)
{
    uint8_t taken = changes;
    changes = 0;
    return taken;
}

uint32_t usb_dac_device_rate(void)
{
    return rate;
}

uint8_t usb_dac_device_sample_bytes(void)
{
    if (alt == 0) {
        return 0;
    }
    if (usb_dac_device_uac2()) {
        return alt == 1 ? 2 : 4;
    }
    return (uint8_t)(alt + 1);
}

uint8_t usb_dac_device_bits(void)
{
    if (usb_dac_device_uac2()) {
        return (uint8_t)(alt == 0 ? 0 : 8 + 8 * alt);
    }
    return (uint8_t)(8 * usb_dac_device_sample_bytes());
}

uint8_t usb_dac_device_attenuation(void)
{
    return muted ? USB_DAC_MUTED : (uint8_t)(-volume / VOLUME_RESOLUTION);
}

uint32_t usb_dac_device_requests(void)
{
    return requests;
}

void usb_dac_device_set_feedback(uint32_t value)
{
    (void)tud_audio_n_fb_set(0, value);
}

bool usb_dac_device_send_key(uint8_t key)
{
    if (!tud_hid_ready()) {
        return false;
    }
    report = key;
    return tud_hid_report(0, &report, REPORT_LENGTH);
}

void usb_dac_device_stop(void)
{
    usb_stack_stop();
    receiver = NULL;
}

static bool rate_offered(uint32_t value)
{
    if (!usb_dac_device_uac2() && alt == UAC1_LAST_ALT && value > UAC1_HIGHEST_WIDE_RATE) {
        return false;
    }
    const uint32_t *rates = usb_dac_device_uac2() ? UAC2_RATES : UAC1_RATES;
    size_t count = usb_dac_device_uac2() ? sizeof UAC2_RATES / sizeof UAC2_RATES[0]
                                         : sizeof UAC1_RATES / sizeof UAC1_RATES[0];
    for (size_t index = 0; index < count; index++) {
        if (rates[index] == value) {
            return true;
        }
    }
    return false;
}

static bool take_rate(uint32_t value)
{
    if (!rate_offered(value)) {
        return false;
    }
    if (rate != value) {
        rate = value;
        changes |= USB_DAC_CHANGED_FORMAT;
    }
    return true;
}

static void put_le(uint8_t *at, uint32_t value, uint16_t length)
{
    for (uint16_t index = 0; index < length; index++) {
        at[index] = (uint8_t)(value >> (8 * index));
    }
}

static uint32_t get_le(const uint8_t *at, uint16_t length)
{
    uint32_t value = 0;
    for (uint16_t index = 0; index < length; index++) {
        value |= (uint32_t)at[index] << (8 * index);
    }
    return value;
}

static bool answer(uint8_t rhport, const tusb_control_request_t *request, uint32_t value,
                   uint16_t length)
{
    put_le(reply, value, length);
    return tud_audio_buffer_and_schedule_control_xfer(rhport, request, reply, length);
}

static bool answer_rates(uint8_t rhport, const tusb_control_request_t *request)
{
    uint16_t count = sizeof UAC2_RATES / sizeof UAC2_RATES[0];
    put_le(reply, count, 2);
    for (uint16_t index = 0; index < count; index++) {
        uint8_t *entry = reply + 2 + index * RANGE_ENTRY_BYTES;
        put_le(entry, UAC2_RATES[index], 4);
        put_le(entry + 4, UAC2_RATES[index], 4);
        put_le(entry + 8, 0, 4);
    }
    return tud_audio_buffer_and_schedule_control_xfer(rhport, request, reply,
                                                      (uint16_t)(2 + count * RANGE_ENTRY_BYTES));
}

static bool answer_volume_range(uint8_t rhport, const tusb_control_request_t *request)
{
    put_le(reply, 1, 2);
    put_le(reply + 2, (uint16_t)VOLUME_MIN, 2);
    put_le(reply + 4, VOLUME_MAX, 2);
    put_le(reply + 6, VOLUME_RESOLUTION, 2);
    return tud_audio_buffer_and_schedule_control_xfer(rhport, request, reply, 8);
}

static bool uac1_feature(uint8_t rhport, const tusb_control_request_t *request, uint8_t selector)
{
    if (selector == AUDIO10_FU_CTRL_MUTE) {
        return request->bRequest == AUDIO10_CS_REQ_GET_CUR && answer(rhport, request, muted, 1);
    }
    if (selector != AUDIO10_FU_CTRL_VOLUME) {
        return false;
    }
    switch (request->bRequest) {
    case AUDIO10_CS_REQ_GET_CUR:
        return answer(rhport, request, (uint16_t)volume, 2);
    case AUDIO10_CS_REQ_GET_MIN:
        return answer(rhport, request, (uint16_t)VOLUME_MIN, 2);
    case AUDIO10_CS_REQ_GET_MAX:
        return answer(rhport, request, VOLUME_MAX, 2);
    case AUDIO10_CS_REQ_GET_RES:
        return answer(rhport, request, VOLUME_RESOLUTION, 2);
    default:
        return false;
    }
}

static bool uac2_feature(uint8_t rhport, const tusb_control_request_t *request, uint8_t selector)
{
    if (selector == AUDIO20_FU_CTRL_MUTE) {
        return request->bRequest == AUDIO20_CS_REQ_CUR && answer(rhport, request, muted, 1);
    }
    if (selector != AUDIO20_FU_CTRL_VOLUME) {
        return false;
    }
    if (request->bRequest == AUDIO20_CS_REQ_RANGE) {
        return answer_volume_range(rhport, request);
    }
    return request->bRequest == AUDIO20_CS_REQ_CUR && answer(rhport, request, (uint16_t)volume, 2);
}

static bool uac2_clock(uint8_t rhport, const tusb_control_request_t *request, uint8_t selector)
{
    if (selector == AUDIO20_CS_CTRL_CLK_VALID) {
        return request->bRequest == AUDIO20_CS_REQ_CUR && answer(rhport, request, 1, 1);
    }
    if (selector != AUDIO20_CS_CTRL_SAM_FREQ) {
        return false;
    }
    if (request->bRequest == AUDIO20_CS_REQ_RANGE) {
        return answer_rates(rhport, request);
    }
    return request->bRequest == AUDIO20_CS_REQ_CUR && answer(rhport, request, rate, 4);
}

bool tud_audio_get_req_entity_cb(uint8_t rhport, const tusb_control_request_t *request)
{
    requests++;
    uint8_t entity = TU_U16_HIGH(request->wIndex);
    uint8_t selector = TU_U16_HIGH(request->wValue);
    if (TU_U16_LOW(request->wValue) != 0) {
        return false;
    }
    if (entity == FEATURE_UNIT_ID) {
        return usb_dac_device_uac2() ? uac2_feature(rhport, request, selector)
                                     : uac1_feature(rhport, request, selector);
    }
    return entity == CLOCK_ID && usb_dac_device_uac2() && uac2_clock(rhport, request, selector);
}

bool tud_audio_set_req_entity_cb(uint8_t rhport, const tusb_control_request_t *request,
                                 uint8_t *data)
{
    (void)rhport;
    requests++;
    uint8_t entity = TU_U16_HIGH(request->wIndex);
    uint8_t selector = TU_U16_HIGH(request->wValue);
    bool current = request->bRequest == AUDIO10_CS_REQ_SET_CUR;
    if (!current || TU_U16_LOW(request->wValue) != 0) {
        return false;
    }
    if (entity == CLOCK_ID && selector == AUDIO20_CS_CTRL_SAM_FREQ && request->wLength >= 4) {
        return usb_dac_device_uac2() && take_rate(get_le(data, 4));
    }
    if (entity != FEATURE_UNIT_ID) {
        return false;
    }
    if (selector == AUDIO10_FU_CTRL_MUTE && request->wLength >= 1) {
        muted = data[0] != 0;
    } else if (selector == AUDIO10_FU_CTRL_VOLUME && request->wLength >= 2) {
        int32_t asked = (int16_t)get_le(data, 2);
        volume = (int16_t)(asked < VOLUME_MIN   ? VOLUME_MIN
                           : asked > VOLUME_MAX ? VOLUME_MAX
                                                : asked);
    } else {
        return false;
    }
    changes |= USB_DAC_CHANGED_VOLUME;
    return true;
}

static bool sampling_frequency(const tusb_control_request_t *request)
{
    return TU_U16_LOW(request->wIndex) == DATA_ENDPOINT &&
           TU_U16_HIGH(request->wValue) == AUDIO10_EP_CTRL_SAMPLING_FREQ;
}

bool tud_audio_get_req_ep_cb(uint8_t rhport, const tusb_control_request_t *request)
{
    requests++;
    return sampling_frequency(request) && request->bRequest == AUDIO10_CS_REQ_GET_CUR &&
           answer(rhport, request, rate, 3);
}

bool tud_audio_set_req_ep_cb(uint8_t rhport, const tusb_control_request_t *request, uint8_t *data)
{
    (void)rhport;
    requests++;
    return sampling_frequency(request) && request->bRequest == AUDIO10_CS_REQ_SET_CUR &&
           request->wLength >= 3 && take_rate(get_le(data, 3));
}

bool tud_audio_set_itf_cb(uint8_t rhport, const tusb_control_request_t *request)
{
    (void)rhport;
    uint8_t setting = TU_U16_LOW(request->wValue);
    uint8_t last = usb_dac_device_uac2() ? UAC2_LAST_ALT : UAC1_LAST_ALT;
    if (TU_U16_LOW(request->wIndex) == STREAMING_INTERFACE && setting <= last) {
        set_alt(setting);
    }
    return true;
}

bool tud_audio_set_itf_close_ep_cb(uint8_t rhport, const tusb_control_request_t *request)
{
    (void)rhport;
    if (TU_U16_LOW(request->wIndex) == STREAMING_INTERFACE) {
        usb_dwc2_stop_iso();
        set_alt(0);
    }
    return true;
}

bool tud_audio_rx_done_isr(uint8_t rhport, uint16_t received, uint8_t function, uint8_t endpoint,
                           uint8_t setting)
{
    (void)rhport;
    (void)received;
    (void)function;
    (void)endpoint;
    (void)setting;
    uint16_t count = tud_audio_read(packet, sizeof packet);
    if (count > 0 && receiver != NULL) {
        receiver(packet, count);
    }
    return true;
}

const uint8_t *tud_hid_descriptor_report_cb(uint8_t instance)
{
    (void)instance;
    return REPORT_DESCRIPTOR;
}

uint16_t tud_hid_get_report_cb(uint8_t instance, uint8_t report_id, hid_report_type_t report_type,
                               uint8_t *buffer, uint16_t length)
{
    (void)instance;
    (void)report_id;
    (void)report_type;
    requests++;
    if (length < REPORT_LENGTH) {
        return 0;
    }
    buffer[0] = report;
    return REPORT_LENGTH;
}

void tud_hid_set_report_cb(uint8_t instance, uint8_t report_id, hid_report_type_t report_type,
                           const uint8_t *buffer, uint16_t length)
{
    (void)instance;
    (void)report_id;
    (void)report_type;
    (void)buffer;
    (void)length;
    requests++;
}
