#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "board.h"
#include "device/fat.h"
#include "emmc.h"
#include "hal/storage.h"
#include "hal/time.h"
#include "sd.h"
#include "storage_reset.h"

enum {
    DOS_FIRST_YEAR = 1980
};

enum {
    OPEN_FILE_CAPACITY = 8,
    OPEN_DIR_CAPACITY = 16,
    INTERNAL_SECTOR = 512
};

typedef enum MountState {
    MOUNT_NOT_TRIED,
    MOUNT_READY,
    MOUNT_FAILED
} MountState;

_Static_assert((int)HAL_NAME_CAPACITY == (int)FAT_NAME_CAPACITY, "listed names fit the HAL entry");

static MountState mount_state;
static FatVolume card;
static FatFile files[OPEN_FILE_CAPACITY];
static bool in_use[OPEN_FILE_CAPACITY];
static FatDirCursor dirs[OPEN_DIR_CAPACITY];
static bool dir_in_use[OPEN_DIR_CAPACITY];

static FatVolume *mounted(void)
{
    if (mount_state == MOUNT_NOT_TRIED) {
        BlockDevice device;
        bool ready = sd_start(&device) && fat_mount(&card, device);
        mount_state = ready ? MOUNT_READY : MOUNT_FAILED;
    }
    return mount_state == MOUNT_READY ? &card : NULL;
}

static int free_slot(void)
{
    for (int slot = 0; slot < OPEN_FILE_CAPACITY; slot++) {
        if (!in_use[slot]) {
            return slot;
        }
    }
    return -1;
}

static FatFile *file_of(HalFile file)
{
    if (file.handle < 0 || file.handle >= OPEN_FILE_CAPACITY || !in_use[file.handle]) {
        return NULL;
    }
    return &files[file.handle];
}

bool hal_file_open(HalFile *file, const char *path)
{
    *file = (HalFile){.handle = -1, .size = 0};
    int slot = free_slot();
    FatVolume *volume = slot < 0 ? NULL : mounted();
    if (volume == NULL || !fat_open(volume, path, &files[slot])) {
        return false;
    }
    in_use[slot] = true;
    *file = (HalFile){.handle = slot, .size = files[slot].size};
    return true;
}

bool hal_file_read(HalFile file, uint32_t offset, void *buffer, uint32_t length)
{
    FatFile *open = file_of(file);
    return open != NULL && fat_read(&card, open, offset, buffer, length);
}

uint32_t hal_file_read_start(HalFile file, uint32_t offset, void *buffer, uint32_t length)
{
    FatFile *open = file_of(file);
    if (open == NULL || ((uintptr_t)buffer & (sizeof(uint32_t) - 1)) != 0) {
        return 0;
    }
    uint32_t lba = 0;
    uint32_t sectors = fat_read_plan(&card, open, offset, length, MMC_ASYNC_MAX_BLOCKS, &lba);
    return sectors == 0 ? 0 : sd_read_start(lba, sectors, buffer) * FAT_SECTOR_SIZE;
}

HalReadState hal_file_read_poll(void)
{
    switch (sd_read_poll()) {
    case MMC_ASYNC_PENDING:
        return HAL_READ_PENDING;
    case MMC_ASYNC_DONE:
        return HAL_READ_DONE;
    case MMC_ASYNC_FAILED:
        return HAL_READ_FAILED;
    case MMC_ASYNC_IDLE:
        break;
    }
    return HAL_READ_IDLE;
}

HalCardSpeed hal_storage_card_speed(void)
{
    return (HalCardSpeed)sd_speed();
}

uint32_t hal_storage_card_dma_failures(void)
{
    return sd_health().dma_failures;
}

void hal_file_close(HalFile *file)
{
    if (file_of(*file) != NULL) {
        in_use[file->handle] = false;
    }
    file->handle = -1;
}

bool hal_file_write(const char *path, const void *bytes, uint32_t length)
{
    FatFile file;
    FatVolume *volume = mounted();
    if (volume == NULL || !fat_open(volume, path, &file)) {
        return false;
    }
    board_start_record_step(HAL_START_STEP_CARD_WRITE);
    bool written = fat_write(volume, &file, 0, bytes, length);
    board_start_record_step_done();
    return written;
}

bool hal_file_write_at(const char *path, uint32_t offset, const void *bytes, uint32_t length)
{
    FatFile file;
    FatVolume *volume = mounted();
    if (volume == NULL || !fat_open(volume, path, &file)) {
        return false;
    }
    board_start_record_step(HAL_START_STEP_CARD_WRITE);
    bool written = fat_write(volume, &file, offset, bytes, length);
    board_start_record_step_done();
    return written;
}

static BlockDevice card_device;

static bool read_and_beat(void *context, uint32_t lba, uint32_t count, void *buffer)
{
    board_stall_beat();
    return card_device.read(context, lba, count, buffer);
}

static HalReserveResult reserve_result(FatReserveResult result)
{
    switch (result) {
    case FAT_RESERVE_EXISTS:
        return HAL_RESERVE_EXISTS;
    case FAT_RESERVE_CREATED:
        return HAL_RESERVE_CREATED;
    case FAT_RESERVE_NO_SPACE:
        return HAL_RESERVE_NO_SPACE;
    case FAT_RESERVE_FAILED:
        return HAL_RESERVE_FAILED;
    }
    return HAL_RESERVE_FAILED;
}

static void stamp_from_clock(void)
{
    static bool stamped;
    HalTime time;
    if (stamped) {
        return;
    }
    stamped = true;
    if (hal_time_read(&time) && time.valid && time.year >= DOS_FIRST_YEAR) {
        fat_set_new_stamp((uint32_t)(time.year - DOS_FIRST_YEAR) << 25 |
                          (uint32_t)time.month << 21 | (uint32_t)time.day << 16 |
                          (uint32_t)time.hour << 11 | (uint32_t)time.minute << 5 |
                          time.second / 2u);
    }
}

static HalReserveResult change_card(FatReserveResult (*change)(FatVolume *, const char *, uint32_t),
                                    const char *path, uint32_t size)
{
    FatVolume *volume = mounted();
    if (volume == NULL) {
        return HAL_RESERVE_FAILED;
    }
    stamp_from_clock();
    card_device = volume->device;
    volume->device.read = read_and_beat;
    board_start_record_step(HAL_START_STEP_CARD_WRITE);
    FatReserveResult result = change(volume, path, size);
    board_start_record_step_done();
    volume->device = card_device;
    return reserve_result(result);
}

HalReserveResult hal_file_reserve(const char *path, uint32_t size)
{
    return change_card(fat_reserve, path, size);
}

HalReserveResult hal_file_grow(const char *path, uint32_t size)
{
    return change_card(fat_grow, path, size);
}

void storage_reset(void)
{
    mount_state = MOUNT_NOT_TRIED;
    for (int slot = 0; slot < OPEN_FILE_CAPACITY; slot++) {
        in_use[slot] = false;
    }
    for (int slot = 0; slot < OPEN_DIR_CAPACITY; slot++) {
        dir_in_use[slot] = false;
    }
}

static int free_dir_slot(void)
{
    for (int slot = 0; slot < OPEN_DIR_CAPACITY; slot++) {
        if (!dir_in_use[slot]) {
            return slot;
        }
    }
    return -1;
}

bool hal_internal_read(uint32_t offset, void *buffer, uint32_t length)
{
    uint32_t sector[INTERNAL_SECTOR / 4];
    uint8_t *target = buffer;
    while (length > 0) {
        uint32_t skip = offset % INTERNAL_SECTOR;
        uint32_t part = INTERNAL_SECTOR - skip < length ? INTERNAL_SECTOR - skip : length;
        if (!emmc_volume_read(NULL, offset / INTERNAL_SECTOR, 1, sector)) {
            return false;
        }
        memcpy(target, (const uint8_t *)sector + skip, part);
        target += part;
        offset += part;
        length -= part;
    }
    return true;
}

bool hal_defaults_read(int copy, void *record)
{
    return emmc_read_defaults(copy != 0, record);
}

bool hal_defaults_write(int copy, const void *record)
{
    return emmc_write_defaults(copy != 0, record);
}

bool hal_storage_card_ready(void)
{
    return mounted() != NULL;
}

bool board_card_present(void)
{
    BlockDevice device;
    return mounted() != NULL || sd_prepare(&device);
}

bool hal_dir_open(HalDir *dir, const char *path)
{
    dir->handle = -1;
    int slot = free_dir_slot();
    FatVolume *volume = slot < 0 ? NULL : mounted();
    if (volume == NULL || !fat_open_directory(volume, path, &dirs[slot])) {
        return false;
    }
    dir_in_use[slot] = true;
    dir->handle = slot;
    return true;
}

bool hal_dir_next(HalDir *dir, HalDirEntry *entry)
{
    int slot = dir->handle;
    FatDirEntry listed;
    if (slot < 0 || slot >= OPEN_DIR_CAPACITY || !dir_in_use[slot] ||
        !fat_next_entry(&card, &dirs[slot], &listed)) {
        return false;
    }
    entry->directory = listed.file.directory;
    entry->hidden = listed.hidden;
    entry->size = listed.file.directory ? 0 : listed.listed_size;
    entry->modified = listed.modified;
    for (size_t index = 0; index < sizeof entry->name; index++) {
        entry->name[index] = listed.name[index];
    }
    return true;
}

void hal_dir_close(HalDir *dir)
{
    if (dir->handle >= 0 && dir->handle < OPEN_DIR_CAPACITY) {
        dir_in_use[dir->handle] = false;
    }
    dir->handle = -1;
}
