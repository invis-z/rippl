#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef struct EmmcLayout {
    uint32_t booted_slot;
    uint32_t other_slot;
    uint32_t slot_sectors;
    uint32_t volume_start;
    uint32_t volume_sectors;
} EmmcLayout;

bool emmc_layout_from_records(EmmcLayout *layout, const uint8_t *copy_a, const uint8_t *copy_b,
                              uint32_t total_sectors, bool slot_b);
bool emmc_layout_allows_write(const EmmcLayout *layout, uint32_t lba, uint32_t count);
