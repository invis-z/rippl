#include "default_settings.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "core/crc32.h"
#include "hal/storage.h"

enum {
    RECORD_VERSION = 1,
    COPIES = 2
};

typedef struct DefaultRecord {
    char magic[4];
    uint8_t version;
    uint8_t flags;
    uint16_t extra;
    DefaultLook look;
    uint32_t checksum;
} DefaultRecord;

typedef union DefaultSector {
    DefaultRecord record;
    uint32_t words[HAL_DEFAULTS_BYTES / 4];
} DefaultSector;

static const char MAGIC[4] = {'R', 'P', 'D', 'F'};

static uint32_t checksum_of(const DefaultRecord *record)
{
    return crc32_ieee(record, offsetof(DefaultRecord, checksum));
}

static bool valid(const DefaultRecord *record)
{
    const DefaultLook *look = &record->look;
    return memcmp(record->magic, MAGIC, sizeof MAGIC) == 0 && record->version == RECORD_VERSION &&
           record->checksum == checksum_of(record) && look->language < LANGUAGE_COUNT &&
           look->orientation < ORIENTATION_COUNT && look->theme < THEME_COUNT &&
           look->brightness >= SETTINGS_BRIGHTNESS_MIN &&
           look->brightness <= SETTINGS_BRIGHTNESS_MAX;
}

DefaultLook default_settings_load(void)
{
    DefaultSector sector;
    for (int copy = 0; copy < COPIES; copy++) {
        if (hal_defaults_read(copy, sector.words) && valid(&sector.record)) {
            return sector.record.look;
        }
    }
    Settings settings = settings_defaults();
    return (DefaultLook){.language = (uint8_t)settings.language,
                         .orientation = (uint8_t)settings.orientation,
                         .brightness = settings.brightness,
                         .theme = settings.options[OPTION_THEME]};
}

void default_settings_wear(const DefaultLook *look, Settings *settings)
{
    settings->language = (Language)look->language;
    settings->orientation = (Orientation)look->orientation;
    settings->brightness = look->brightness;
    settings->options[OPTION_THEME] = look->theme;
    memcpy(settings->theme_name, look->theme_name, sizeof settings->theme_name - 1);
}

bool default_settings_save(const DefaultLook *look)
{
    DefaultSector sector = {.record = {.version = RECORD_VERSION, .look = *look}};
    memcpy(sector.record.magic, MAGIC, sizeof MAGIC);
    sector.record.checksum = checksum_of(&sector.record);
    bool saved = true;
    for (int copy = 0; copy < COPIES; copy++) {
        saved = hal_defaults_write(copy, sector.words) && saved;
    }
    return saved;
}
