#include "usb_stack.h"

#include <stddef.h>
#include <string.h>

#include "board.h"
#include "registers.h"
#include "tusb.h"

enum {
    STRING_CAPACITY = 32,
    SERIAL_DIGITS = 8,
    OTHER_SPEED_CAPACITY = 320,
    DEVICE_CONFIGURATION = 0x60080800,
    SPEED_FIELD = 0x3,
    FULL_SPEED_ON_HIGH_SPEED_PHY = 0x1,
    RECONNECT_GAP_MS = 100
};

static const UsbDescriptors *(*chosen)(void);
static char serial_text[SERIAL_DIGITS + 1];
static uint16_t string_buffer[STRING_CAPACITY + 1];
static uint8_t other_speed[OTHER_SPEED_CAPACITY];

static void interrupt(void)
{
    tud_int_handler(0);
}

static void write_serial(uint32_t serial)
{
    static const char DIGITS[] = "0123456789ABCDEF";
    for (int index = 0; index < SERIAL_DIGITS; index++) {
        serial_text[index] = DIGITS[(serial >> (28 - 4 * index)) & 0xFu];
    }
}

void usb_stack_start(const UsbDescriptors *(*choose)(void), uint32_t serial, bool high_speed)
{
    chosen = choose;
    write_serial(serial);
    board_usb_interrupt_attach(interrupt);
    const tusb_rhport_init_t init = {.role = TUSB_ROLE_DEVICE, .speed = TUSB_SPEED_AUTO};
    tusb_init(0, &init);
    if (!high_speed) {
        usb_stack_use_full_speed();
    }
}

bool usb_stack_high_speed(void)
{
    return tud_speed_get() == TUSB_SPEED_HIGH;
}

void usb_stack_use_full_speed(void)
{
    tud_disconnect();
    uint32_t configuration = register_read(DEVICE_CONFIGURATION) & ~(uint32_t)SPEED_FIELD;
    register_write(DEVICE_CONFIGURATION, configuration | FULL_SPEED_ON_HIGH_SPEED_PHY);
    board_delay_ms(RECONNECT_GAP_MS);
    tud_connect();
}

void usb_stack_stop(void)
{
    tud_deinit(0);
    board_usb_interrupt_attach(NULL);
}

const uint8_t *tud_descriptor_device_cb(void)
{
    return chosen()->device;
}

const uint8_t *tud_descriptor_device_qualifier_cb(void)
{
    return chosen()->qualifier;
}

const uint8_t *tud_descriptor_configuration_cb(uint8_t index)
{
    (void)index;
    return chosen()->configuration;
}

const uint8_t *tud_descriptor_other_speed_configuration_cb(uint8_t index)
{
    (void)index;
    const uint8_t *other = chosen()->other_speed;
    if (other == NULL) {
        return NULL;
    }
    size_t length = (size_t)(other[2] | other[3] << 8);
    if (length > sizeof other_speed) {
        return NULL;
    }
    memcpy(other_speed, other, length);
    other_speed[1] = TUSB_DESC_OTHER_SPEED_CONFIG;
    return other_speed;
}

static const char *string_text(uint8_t index)
{
    switch (index) {
    case 1:
    case 2:
        return "Rippl";
    case 3:
        return serial_text;
    default:
        return NULL;
    }
}

const uint16_t *tud_descriptor_string_cb(uint8_t index, uint16_t language)
{
    (void)language;
    size_t count = 1;
    if (index == 0) {
        string_buffer[1] = 0x0409;
    } else {
        const char *text = string_text(index);
        if (text == NULL) {
            return NULL;
        }
        count = strlen(text);
        count = count < STRING_CAPACITY ? count : STRING_CAPACITY;
        for (size_t position = 0; position < count; position++) {
            string_buffer[1 + position] = (uint8_t)text[position];
        }
    }
    string_buffer[0] = (uint16_t)((TUSB_DESC_STRING << 8) | (2 * count + 2));
    return string_buffer;
}
