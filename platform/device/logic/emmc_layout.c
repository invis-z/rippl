#include "device/emmc_layout.h"

#include <stddef.h>

#include "core/bytes.h"
#include "device/ieee_crc.h"

#define INFO_MAGIC 0x4E494252u

enum {
    SECTOR_SIZE = 512,
    INFO_VERSION = 1,
    MODEL_ECHO_8GB = 1,
    MAGIC_AT = 0,
    VERSION_AT = 4,
    MODEL_AT = 6,
    SEQUENCE_AT = 8,
    SECTOR_COUNT_AT = 12,
    REGION_COUNT_AT = 17,
    REGIONS_AT = 20,
    REGION_SIZE = 16,
    REGION_TYPE_AT = 0,
    REGION_START_AT = 8,
    REGION_SECTORS_AT = 12,
    CRC_AT = SECTOR_SIZE - 4,
    MIN_REGIONS = 2,
    MAX_REGIONS = 8,
    REGION_SLOT_A = 1,
    REGION_SLOT_B = 2,
    REGION_VOLUME = 3,
    REGION_TYPES = 4,
    RESERVED_END = 0x2000,
    ERASE_GROUP = 1024
};

typedef struct Region {
    uint32_t start;
    uint32_t sectors;
} Region;

typedef struct Regions {
    Region of_type[REGION_TYPES];
    uint32_t sequence;
} Regions;

static bool overlaps(Region a, Region b)
{
    return a.start < b.start + b.sectors && b.start < a.start + a.sectors;
}

static bool region_fits(Region region, uint32_t total_sectors)
{
    return region.sectors != 0 && region.start >= RESERVED_END && region.start % ERASE_GROUP == 0 &&
           region.sectors % ERASE_GROUP == 0 && region.start < total_sectors &&
           region.sectors <= total_sectors - region.start;
}

static bool header_valid(const uint8_t *record, uint32_t total_sectors)
{
    uint32_t count = record[REGION_COUNT_AT];
    return bytes_get32(record + MAGIC_AT) == INFO_MAGIC &&
           bytes_get16(record + VERSION_AT) == INFO_VERSION &&
           bytes_get16(record + MODEL_AT) == MODEL_ECHO_8GB &&
           bytes_get32(record + SECTOR_COUNT_AT) == total_sectors && count >= MIN_REGIONS &&
           count <= MAX_REGIONS && ieee_crc32(record, CRC_AT) == bytes_get32(record + CRC_AT);
}

static bool read_regions(const uint8_t *record, uint32_t total_sectors, Regions *regions)
{
    if (record == NULL || total_sectors <= RESERVED_END || !header_valid(record, total_sectors)) {
        return false;
    }
    *regions = (Regions){.sequence = bytes_get32(record + SEQUENCE_AT)};
    Region seen[MAX_REGIONS];
    uint32_t count = record[REGION_COUNT_AT];
    for (uint32_t index = 0; index < count; index++) {
        const uint8_t *entry = record + REGIONS_AT + index * REGION_SIZE;
        uint32_t type = bytes_get32(entry + REGION_TYPE_AT);
        Region region = {bytes_get32(entry + REGION_START_AT),
                         bytes_get32(entry + REGION_SECTORS_AT)};
        if (type < REGION_SLOT_A || type > REGION_VOLUME || !region_fits(region, total_sectors) ||
            regions->of_type[type].sectors != 0) {
            return false;
        }
        for (uint32_t before = 0; before < index; before++) {
            if (overlaps(region, seen[before])) {
                return false;
            }
        }
        seen[index] = region;
        regions->of_type[type] = region;
    }
    return regions->of_type[REGION_SLOT_A].sectors != 0 &&
           regions->of_type[REGION_SLOT_B].sectors != 0;
}

static bool choose(const uint8_t *copy_a, const uint8_t *copy_b, uint32_t total_sectors,
                   Regions *chosen)
{
    Regions a;
    Regions b;
    bool valid_a = read_regions(copy_a, total_sectors, &a);
    bool valid_b = read_regions(copy_b, total_sectors, &b);
    if (valid_b && (!valid_a || (int32_t)(b.sequence - a.sequence) > 0)) {
        *chosen = b;
        return true;
    }
    *chosen = a;
    return valid_a;
}

bool emmc_layout_from_records(EmmcLayout *layout, const uint8_t *copy_a, const uint8_t *copy_b,
                              uint32_t total_sectors, bool slot_b)
{
    Regions regions;
    if (!choose(copy_a, copy_b, total_sectors, &regions) ||
        regions.of_type[REGION_VOLUME].sectors == 0) {
        return false;
    }
    Region slot_a = regions.of_type[REGION_SLOT_A];
    Region other = regions.of_type[REGION_SLOT_B];
    uint32_t sectors = slot_a.sectors < other.sectors ? slot_a.sectors : other.sectors;
    *layout = (EmmcLayout){
        .booted_slot = slot_b ? other.start : slot_a.start,
        .other_slot = slot_b ? slot_a.start : other.start,
        .slot_sectors = sectors,
        .volume_start = regions.of_type[REGION_VOLUME].start,
        .volume_sectors = regions.of_type[REGION_VOLUME].sectors,
    };
    return true;
}

bool emmc_layout_allows_write(const EmmcLayout *layout, uint32_t lba, uint32_t count)
{
    return count > 0 && lba >= layout->volume_start &&
           lba - layout->volume_start < layout->volume_sectors &&
           count <= layout->volume_sectors - (lba - layout->volume_start);
}
