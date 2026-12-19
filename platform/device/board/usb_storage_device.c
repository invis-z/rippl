#include "usb_storage_device.h"

#include <stddef.h>
#include <string.h>

#include "board.h"
#include "registers.h"
#include "tusb.h"

enum {
    USB_VENDOR = 0x1209,
    USB_PRODUCT = 0x0001,
    USB_RELEASE = 0x0100,
    USB_VERSION = 0x0200,
    INTERFACE_STORAGE = 0,
    INTERFACE_COUNT = 1,
    ENDPOINT_OUT = 0x01,
    ENDPOINT_IN = 0x81,
    FULL_SPEED_PACKET = 64,
    HIGH_SPEED_PACKET = 512,
    MAX_POWER_MA = 100,
    CONFIGURATION_LENGTH = TUD_CONFIG_DESC_LEN + TUD_MSC_DESC_LEN,
    STRING_CAPACITY = 32,
    SERIAL_CAPACITY = 16,
    DEVICE_CONFIGURATION = 0x60080800,
    SPEED_FIELD = 0x3,
    FULL_SPEED_ON_HIGH_SPEED_PHY = 0x1,
    RECONNECT_GAP_MS = 100,
    SCSI_VERIFY_10 = 0x2F,
    SCSI_SYNCHRONIZE_CACHE = 0x35,
    SCSI_MODE_SENSE_10 = 0x5A,
    MODE_SENSE_10_LENGTH = 8,
    SENSE_INVALID_COMMAND = 0x20
};

static const tusb_desc_device_t DEVICE = {
    .bLength = sizeof(tusb_desc_device_t),
    .bDescriptorType = TUSB_DESC_DEVICE,
    .bcdUSB = USB_VERSION,
    .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor = USB_VENDOR,
    .idProduct = USB_PRODUCT,
    .bcdDevice = USB_RELEASE,
    .iManufacturer = 1,
    .iProduct = 2,
    .iSerialNumber = 3,
    .bNumConfigurations = 1,
};

static const tusb_desc_device_qualifier_t QUALIFIER = {
    .bLength = sizeof(tusb_desc_device_qualifier_t),
    .bDescriptorType = TUSB_DESC_DEVICE_QUALIFIER,
    .bcdUSB = USB_VERSION,
    .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
    .bNumConfigurations = 1,
};

static const uint8_t FULL_SPEED_CONFIGURATION[] = {
    TUD_CONFIG_DESCRIPTOR(1, INTERFACE_COUNT, 0, CONFIGURATION_LENGTH, 0, MAX_POWER_MA),
    TUD_MSC_DESCRIPTOR(INTERFACE_STORAGE, 0, ENDPOINT_OUT, ENDPOINT_IN, FULL_SPEED_PACKET),
};

static const uint8_t HIGH_SPEED_CONFIGURATION[] = {
    TUD_CONFIG_DESCRIPTOR(1, INTERFACE_COUNT, 0, CONFIGURATION_LENGTH, 0, MAX_POWER_MA),
    TUD_MSC_DESCRIPTOR(INTERFACE_STORAGE, 0, ENDPOINT_OUT, ENDPOINT_IN, HIGH_SPEED_PACKET),
};

static UsbStorage *active;
static char serial_text[SERIAL_CAPACITY + 1];
static uint16_t string_buffer[STRING_CAPACITY + 1];
static uint8_t other_speed[CONFIGURATION_LENGTH];
static uint32_t host_resets;
static bool stopping;

static void interrupt(void)
{
    tud_int_handler(0);
}

void usb_storage_device_start(UsbStorage *storage, const char *serial, bool high_speed)
{
    active = storage;
    host_resets = 0;
    stopping = false;
    size_t length = strlen(serial);
    length = length < SERIAL_CAPACITY ? length : SERIAL_CAPACITY;
    memcpy(serial_text, serial, length);
    serial_text[length] = '\0';
    board_usb_interrupt_attach(interrupt);
    const tusb_rhport_init_t init = {.role = TUSB_ROLE_DEVICE, .speed = TUSB_SPEED_AUTO};
    tusb_init(0, &init);
    if (!high_speed) {
        usb_storage_device_use_full_speed();
    }
}

void usb_storage_device_task(void)
{
    tud_task();
}

bool usb_storage_device_host_seen(void)
{
    return tud_connected();
}

bool usb_storage_device_mounted(void)
{
    return tud_mounted();
}

bool usb_storage_device_suspended(void)
{
    return tud_suspended();
}

bool usb_storage_device_high_speed(void)
{
    return tud_speed_get() == TUSB_SPEED_HIGH;
}

uint32_t usb_storage_device_host_resets(void)
{
    return host_resets;
}

void usb_storage_device_use_full_speed(void)
{
    tud_disconnect();
    uint32_t configuration = register_read(DEVICE_CONFIGURATION) & ~(uint32_t)SPEED_FIELD;
    register_write(DEVICE_CONFIGURATION, configuration | FULL_SPEED_ON_HIGH_SPEED_PHY);
    board_delay_ms(RECONNECT_GAP_MS);
    tud_connect();
}

void usb_storage_device_stop(void)
{
    stopping = true;
    tud_deinit(0);
    board_usb_interrupt_attach(NULL);
    active = NULL;
}

void tud_umount_cb(void)
{
    if (!stopping) {
        host_resets++;
    }
}

const uint8_t *tud_descriptor_device_cb(void)
{
    return (const uint8_t *)&DEVICE;
}

const uint8_t *tud_descriptor_device_qualifier_cb(void)
{
    return (const uint8_t *)&QUALIFIER;
}

const uint8_t *tud_descriptor_configuration_cb(uint8_t index)
{
    (void)index;
    return usb_storage_device_high_speed() ? HIGH_SPEED_CONFIGURATION : FULL_SPEED_CONFIGURATION;
}

const uint8_t *tud_descriptor_other_speed_configuration_cb(uint8_t index)
{
    (void)index;
    const uint8_t *other =
        usb_storage_device_high_speed() ? FULL_SPEED_CONFIGURATION : HIGH_SPEED_CONFIGURATION;
    memcpy(other_speed, other, sizeof other_speed);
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

static void copy_padded(uint8_t *field, size_t width, const char *text)
{
    memset(field, ' ', width);
    size_t length = strlen(text);
    memcpy(field, text, length < width ? length : width);
}

uint8_t tud_msc_get_maxlun_cb(void)
{
    return active != NULL ? usb_storage_lun_count(active) : 1;
}

void tud_msc_inquiry_cb(uint8_t lun, uint8_t vendor[8], uint8_t product[16], uint8_t revision[4])
{
    usb_storage_count_command(active);
    copy_padded(vendor, 8, "RIPPL");
    copy_padded(product, 16, usb_storage_product(active, lun));
    copy_padded(revision, 4, "0.1");
}

bool tud_msc_test_unit_ready_cb(uint8_t lun)
{
    usb_storage_count_command(active);
    return usb_storage_ready(active, lun);
}

void tud_msc_capacity_cb(uint8_t lun, uint32_t *block_count, uint16_t *block_size)
{
    usb_storage_count_command(active);
    *block_count = usb_storage_sector_count(active, lun);
    *block_size = USB_STORAGE_SECTOR_SIZE;
}

bool tud_msc_start_stop_cb(uint8_t lun, uint8_t power_condition, bool start, bool load_eject)
{
    (void)power_condition;
    usb_storage_count_command(active);
    usb_storage_start_stop(active, lun, start, load_eject);
    return true;
}

bool tud_msc_is_writable_cb(uint8_t lun)
{
    (void)lun;
    return true;
}

int32_t tud_msc_read10_cb(uint8_t lun, uint32_t lba, uint32_t offset, void *buffer, uint32_t size)
{
    return usb_storage_read(active, lun, lba, offset, buffer, size);
}

int32_t tud_msc_write10_cb(uint8_t lun, uint32_t lba, uint32_t offset, uint8_t *buffer,
                           uint32_t size)
{
    return usb_storage_write(active, lun, lba, offset, buffer, size);
}

void tud_msc_read10_complete_cb(uint8_t lun)
{
    (void)lun;
    usb_storage_count_command(active);
}

void tud_msc_write10_complete_cb(uint8_t lun)
{
    (void)lun;
    usb_storage_count_command(active);
}

int32_t tud_msc_scsi_cb(uint8_t lun, const uint8_t command[16], void *buffer, uint16_t size)
{
    usb_storage_count_command(active);
    switch (command[0]) {
    case SCSI_VERIFY_10:
    case SCSI_SYNCHRONIZE_CACHE:
        return 0;
    case SCSI_MODE_SENSE_10: {
        uint8_t header[MODE_SENSE_10_LENGTH] = {0, MODE_SENSE_10_LENGTH - 2};
        uint16_t length = size < MODE_SENSE_10_LENGTH ? size : MODE_SENSE_10_LENGTH;
        memcpy(buffer, header, length);
        return length;
    }
    default:
        tud_msc_set_sense(lun, SCSI_SENSE_ILLEGAL_REQUEST, SENSE_INVALID_COMMAND, 0);
        return -1;
    }
}
