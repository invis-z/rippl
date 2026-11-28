#include "device/fat.h"

#include <stddef.h>
#include <string.h>

#include "diskio.h"

enum {
    FIRST_FAT_YEAR = 1980,
    SECONDS_PER_DAY = 86400,
    QUARTER_HOUR_HALF_SECONDS = 450,
    UTC_OFFSET_VALID = 0x80,
    UTC_OFFSET_MASK = 0x7F,
    UTC_OFFSET_SIGN = 0x40,
    DEFAULT_STAMP = (2026u - FIRST_FAT_YEAR) << 25 | 1u << 21 | 1u << 16,
    FAT16_EOC = 0xFFF8u,
    FAT32_MASK = 0x0FFFFFFFu,
    FAT32_EOC = 0x0FFFFFF8u,
    FAT_DIRECT_SECTORS = 64,
    PATH_CAPACITY = 1040,
    EXFAT_MOD_TIME = 12,
    EXFAT_MOD_TZ = 23,
    EXFAT_GEN_FLAGS = 33,
    EXFAT_VALID_SIZE = 40,
    EXFAT_FIRST_CLUSTER = 52,
    EXFAT_DATA_SIZE = 56
};

static const uint32_t EXFAT_EOC = UINT32_C(0xFFFFFFF8);

static const char FORBIDDEN[] = "\"*/:<>?\\|";
static FatVolume *mounted_volumes[FF_VOLUMES];
static uint8_t next_slot;
static uint32_t new_stamp;

static uint16_t le16(const uint8_t *bytes)
{
    return (uint16_t)((uint16_t)bytes[0] | (uint16_t)bytes[1] << 8);
}

static uint32_t le32(const uint8_t *bytes)
{
    return (uint32_t)le16(bytes) | (uint32_t)le16(bytes + 2) << 16;
}

static uint32_t days_from_civil(uint32_t year, uint32_t month, uint32_t day)
{
    int32_t y = (int32_t)year - (month <= 2 ? 1 : 0);
    int32_t era = (y >= 0 ? y : y - 399) / 400;
    uint32_t yoe = (uint32_t)(y - era * 400);
    uint32_t doy = (153u * (month + (month > 2 ? (uint32_t)-3 : 9u)) + 2u) / 5u + day - 1u;
    uint32_t doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
    int32_t days = era * 146097 + (int32_t)doe - 719468;
    return days > 0 ? (uint32_t)days : 0;
}

static int32_t utc_offset_half_seconds(uint8_t utc_offset)
{
    if ((utc_offset & UTC_OFFSET_VALID) == 0) {
        return 0;
    }
    int32_t quarters = (int32_t)(utc_offset & UTC_OFFSET_MASK);
    if ((quarters & UTC_OFFSET_SIGN) != 0) {
        quarters -= 128;
    }
    return quarters * (int32_t)QUARTER_HOUR_HALF_SECONDS;
}

uint32_t fat_exfat_utc_stamp(uint32_t timestamp, uint8_t utc_offset)
{
    uint32_t date = timestamp >> 16;
    uint32_t days = days_from_civil(FIRST_FAT_YEAR + (date >> 9), (date >> 5) & 15u, date & 31u);
    uint32_t clock =
        ((timestamp >> 11) & 31u) * 1800u + ((timestamp >> 5) & 63u) * 30u + (timestamp & 31u);
    uint32_t local = days * (SECONDS_PER_DAY / 2) + clock;
    return local - (uint32_t)utc_offset_half_seconds(utc_offset);
}

void fat_set_new_stamp(uint32_t dos_stamp)
{
    new_stamp = dos_stamp;
}

uint32_t fat_new_stamp(void)
{
    return new_stamp != 0 ? new_stamp : (uint32_t)DEFAULT_STAMP;
}

DWORD get_fattime(void)
{
    return fat_new_stamp();
}

static void invalidate_cache(FatVolume *volume, uint32_t sector, uint32_t count)
{
    uint32_t write_end = sector + count;
    if (volume->cache_count > 0) {
        uint32_t cache_end = volume->cache_lba + volume->cache_count;
        if (sector < cache_end && write_end > volume->cache_lba) {
            volume->cache_count = 0;
        }
    }
    if (volume->fat_sector_valid && volume->fat_sector_lba >= sector &&
        volume->fat_sector_lba < write_end) {
        volume->fat_sector_valid = false;
    }
}

static uint32_t read_ahead_count(const FatVolume *volume, uint32_t lba)
{
    if (!volume->mounted) {
        return 1;
    }
    uint32_t fat_end = volume->fat_start + volume->fat_sectors;
    if (lba >= volume->fat_start && lba < fat_end) {
        uint32_t left = fat_end - lba;
        return left < FAT_CACHE_SECTORS ? left : FAT_CACHE_SECTORS;
    }
    uint32_t data_end = volume->data_start + (volume->cluster_count << volume->cluster_shift);
    if (lba >= volume->data_start && lba < data_end) {
        uint32_t left = data_end - lba;
        return left < FAT_CACHE_SECTORS ? left : FAT_CACHE_SECTORS;
    }
    return 1;
}

static const uint8_t *read_cached_sector(FatVolume *volume, uint32_t lba)
{
    if (volume->cache_count > 0 && lba >= volume->cache_lba &&
        lba - volume->cache_lba < volume->cache_count) {
        return (const uint8_t *)volume->cache + (lba - volume->cache_lba) * FAT_SECTOR_SIZE;
    }
    uint32_t count = read_ahead_count(volume, lba);
    volume->cache_lba = lba;
    volume->cache_count = 0;
    if (!volume->device.read(volume->device.context, lba, count, volume->cache)) {
        return NULL;
    }
    volume->cache_count = count;
    return (const uint8_t *)volume->cache;
}

static const uint8_t *read_fat_sector(FatVolume *volume, uint32_t lba)
{
    if (volume->fat_sector_valid && volume->fat_sector_lba == lba) {
        return (const uint8_t *)volume->fat_sector;
    }
    if (volume->cache_count > 0 && lba >= volume->cache_lba &&
        lba - volume->cache_lba < volume->cache_count) {
        memcpy(volume->fat_sector,
               (const uint8_t *)volume->cache + (lba - volume->cache_lba) * FAT_SECTOR_SIZE,
               FAT_SECTOR_SIZE);
        volume->fat_sector_lba = lba;
        volume->fat_sector_valid = true;
        return (const uint8_t *)volume->fat_sector;
    }
    if (!volume->device.read(volume->device.context, lba, 1, volume->fat_sector)) {
        volume->fat_sector_valid = false;
        return NULL;
    }
    volume->fat_sector_lba = lba;
    volume->fat_sector_valid = true;
    return (const uint8_t *)volume->fat_sector;
}

DSTATUS disk_status(BYTE pdrv)
{
    if (pdrv >= FF_VOLUMES || mounted_volumes[pdrv] == NULL) {
        return STA_NOINIT;
    }
    return mounted_volumes[pdrv]->device.write == NULL ? STA_PROTECT : 0;
}

DSTATUS disk_initialize(BYTE pdrv)
{
    return disk_status(pdrv);
}

DRESULT disk_read(BYTE pdrv, BYTE *buff, LBA_t sector, UINT count)
{
    if (pdrv >= FF_VOLUMES || mounted_volumes[pdrv] == NULL) {
        return RES_NOTRDY;
    }
    FatVolume *volume = mounted_volumes[pdrv];
    if (count == 1) {
        const uint8_t *cached = read_cached_sector(volume, (uint32_t)sector);
        if (cached == NULL) {
            return RES_ERROR;
        }
        memcpy(buff, cached, FAT_SECTOR_SIZE);
        return RES_OK;
    }
    if (!volume->device.read(volume->device.context, (uint32_t)sector, (uint32_t)count, buff)) {
        return RES_ERROR;
    }
    return RES_OK;
}

static void update_cache(FatVolume *volume, uint32_t sector, uint32_t count, const uint8_t *buff)
{
    uint32_t write_end = sector + count;
    if (volume->cache_count > 0) {
        uint32_t cache_end = volume->cache_lba + volume->cache_count;
        uint32_t overlap_start = sector > volume->cache_lba ? sector : volume->cache_lba;
        uint32_t overlap_end = write_end < cache_end ? write_end : cache_end;
        if (overlap_start < overlap_end) {
            memcpy((uint8_t *)volume->cache + (overlap_start - volume->cache_lba) * FAT_SECTOR_SIZE,
                   buff + (overlap_start - sector) * FAT_SECTOR_SIZE,
                   (overlap_end - overlap_start) * FAT_SECTOR_SIZE);
        }
    }
    if (volume->fat_sector_valid && volume->fat_sector_lba >= sector &&
        volume->fat_sector_lba < write_end) {
        memcpy(volume->fat_sector, buff + (volume->fat_sector_lba - sector) * FAT_SECTOR_SIZE,
               FAT_SECTOR_SIZE);
    }
}

DRESULT disk_write(BYTE pdrv, const BYTE *buff, LBA_t sector, UINT count)
{
    if (pdrv >= FF_VOLUMES || mounted_volumes[pdrv] == NULL) {
        return RES_NOTRDY;
    }
    FatVolume *volume = mounted_volumes[pdrv];
    if (volume->device.write == NULL) {
        return RES_WRPRT;
    }
    if (!volume->device.write(volume->device.context, (uint32_t)sector, (uint32_t)count, buff)) {
        invalidate_cache(volume, (uint32_t)sector, (uint32_t)count);
        return RES_ERROR;
    }
    update_cache(volume, (uint32_t)sector, (uint32_t)count, buff);
    return RES_OK;
}

DRESULT disk_ioctl(BYTE pdrv, BYTE cmd, void *buff)
{
    if (pdrv >= FF_VOLUMES || mounted_volumes[pdrv] == NULL) {
        return RES_NOTRDY;
    }
    if (cmd == CTRL_SYNC) {
        return RES_OK;
    }
    if (cmd == GET_SECTOR_SIZE) {
        *(WORD *)buff = FAT_SECTOR_SIZE;
        return RES_OK;
    }
    if (cmd == GET_BLOCK_SIZE) {
        *(DWORD *)buff = 1;
        return RES_OK;
    }
    return RES_PARERR;
}

static uint8_t pick_slot(FatVolume *volume)
{
    for (uint8_t index = 0; index < FF_VOLUMES; index++) {
        if (mounted_volumes[index] == volume) {
            return index;
        }
    }
    for (uint8_t index = 0; index < FF_VOLUMES; index++) {
        if (mounted_volumes[index] == NULL) {
            return index;
        }
    }
    uint8_t slot = next_slot;
    next_slot = (uint8_t)((next_slot + 1u) % FF_VOLUMES);
    return slot;
}

static uint32_t log2_u32(uint32_t value)
{
    uint32_t shift = 0;
    while (value > 1) {
        value >>= 1;
        shift++;
    }
    return shift;
}

bool fat_mount(FatVolume *volume, BlockDevice device)
{
    if (device.read == NULL) {
        return false;
    }
    uint8_t slot = pick_slot(volume);
    memset(volume, 0, sizeof *volume);
    volume->device = device;
    volume->slot = slot;
    mounted_volumes[slot] = volume;
    char prefix[3] = {(char)('0' + slot), ':', '\0'};
    if (f_mount(&volume->fs, prefix, 1) != FR_OK) {
        return false;
    }
    if (volume->fs.fs_type == FS_FAT16) {
        volume->type = FAT_TYPE_16;
    } else if (volume->fs.fs_type == FS_FAT32) {
        volume->type = FAT_TYPE_32;
    } else if (volume->fs.fs_type == FS_EXFAT) {
        volume->type = FAT_TYPE_EXFAT;
    } else {
        return false;
    }
    volume->volume_start = (uint32_t)volume->fs.volbase;
    volume->fat_start = (uint32_t)volume->fs.fatbase;
    volume->fat_sectors = volume->fs.fsize;
    volume->fat_count = volume->fs.n_fats;
    volume->info_sector = volume->type == FAT_TYPE_32 ? volume->volume_start + 1u : 0u;
    volume->root_start = (uint32_t)volume->fs.dirbase;
    volume->root_sectors =
        ((uint32_t)volume->fs.n_rootdir * 32u + FAT_SECTOR_SIZE - 1u) / FAT_SECTOR_SIZE;
    volume->root_cluster = (uint32_t)volume->fs.dirbase;
    volume->data_start = (uint32_t)volume->fs.database;
    volume->cluster_count = volume->fs.n_fatent - 2u;
    volume->cluster_shift = log2_u32(volume->fs.csize);
    volume->mounted = true;
    return true;
}

static bool format_path(const FatVolume *volume, const char *path, char *out, size_t capacity)
{
    if (path == NULL || path[0] != '/') {
        return false;
    }
    size_t length = strlen(path);
    while (length > 1 && path[length - 1] == '/') {
        length--;
    }
    if (length + 3 > capacity) {
        return false;
    }
    out[0] = (char)('0' + volume->slot);
    out[1] = ':';
    memcpy(out + 2, path, length);
    out[length + 2] = '\0';
    return true;
}

static uint32_t cluster_lba(const FatVolume *volume, uint32_t cluster)
{
    return volume->data_start + ((cluster - 2u) << volume->cluster_shift);
}

static bool fat_entry_value(FatVolume *volume, uint32_t cluster, uint32_t *out)
{
    uint32_t width = volume->type == FAT_TYPE_16 ? 2u : 4u;
    uint32_t byte_offset = cluster * width;
    uint32_t lba = volume->fat_start + byte_offset / FAT_SECTOR_SIZE;
    const uint8_t *sector = read_fat_sector(volume, lba);
    if (sector == NULL) {
        return false;
    }
    uint32_t value = width == 2u ? le16(sector + byte_offset % FAT_SECTOR_SIZE)
                                 : le32(sector + byte_offset % FAT_SECTOR_SIZE);
    if (volume->type == FAT_TYPE_32) {
        value &= FAT32_MASK;
    }
    *out = value;
    return true;
}

static bool next_cluster(FatVolume *volume, uint32_t cluster, uint32_t *next)
{
    uint32_t value = 0;
    if (!fat_entry_value(volume, cluster, &value)) {
        return false;
    }
    uint32_t eoc = volume->type == FAT_TYPE_16   ? FAT16_EOC
                   : volume->type == FAT_TYPE_32 ? FAT32_EOC
                                                 : EXFAT_EOC;
    if (value < 2u || value >= eoc || value - 2u >= volume->cluster_count) {
        return false;
    }
    *next = value;
    return true;
}

static uint32_t clusters_for_size(const FatVolume *volume, uint32_t size)
{
    if (size == 0) {
        return 0;
    }
    uint32_t cluster_bytes = (uint32_t)FAT_SECTOR_SIZE << volume->cluster_shift;
    return (size - 1u) / cluster_bytes + 1u;
}

bool fat_file_sector(FatVolume *volume, FatFile *file, uint32_t sector_index, uint32_t *lba)
{
    if (file->directory && file->first_cluster == 0) {
        if (sector_index >= volume->root_sectors) {
            return false;
        }
        *lba = volume->root_start + sector_index;
        return true;
    }
    if (file->first_cluster < 2u) {
        return false;
    }
    uint32_t cluster_index = sector_index >> volume->cluster_shift;
    uint32_t within = sector_index & ((1u << volume->cluster_shift) - 1u);
    if (file->contiguous || cluster_index < file->straight) {
        uint32_t cluster = file->first_cluster + cluster_index;
        if (cluster - 2u >= volume->cluster_count) {
            return false;
        }
        *lba = cluster_lba(volume, cluster) + within;
        return true;
    }
    uint32_t current = file->first_cluster;
    uint32_t position = 0;
    if (file->cursor_cluster >= 2u && cluster_index >= file->cursor_index) {
        current = file->cursor_cluster;
        position = file->cursor_index;
    } else if (file->straight > 1u && cluster_index >= file->straight - 1u) {
        position = file->straight - 1u;
        current = file->first_cluster + position;
    }
    while (position < cluster_index) {
        uint32_t following = 0;
        if (!next_cluster(volume, current, &following)) {
            return false;
        }
        if (position + 1u == file->straight && following == current + 1u) {
            file->straight++;
        }
        current = following;
        position++;
    }
    file->cursor_index = position;
    file->cursor_cluster = current;
    if (!file->directory && file->size > 0 &&
        file->straight >= clusters_for_size(volume, file->size)) {
        file->contiguous = true;
    }
    *lba = cluster_lba(volume, current) + within;
    return true;
}

static uint32_t run_length(FatVolume *volume, FatFile *file, uint32_t sector_index, uint32_t limit)
{
    uint32_t first = 0;
    if (!fat_file_sector(volume, file, sector_index, &first)) {
        return 0;
    }
    uint32_t run = 1;
    while (run < limit) {
        uint32_t next = 0;
        if (!fat_file_sector(volume, file, sector_index + run, &next) || next != first + run) {
            break;
        }
        run++;
    }
    return run;
}

static void init_file(FatFile *file, uint32_t first_cluster, uint32_t size, bool directory,
                      bool contiguous)
{
    *file = (FatFile){
        .first_cluster = first_cluster,
        .size = size,
        .cursor_index = 0,
        .cursor_cluster = first_cluster,
        .straight = first_cluster >= 2u ? 1u : 0u,
        .directory = directory,
        .contiguous = contiguous,
    };
}

static const char *last_slash(const char *path, size_t length)
{
    for (size_t index = length; index > 0; index--) {
        if (path[index - 1] == '/') {
            return path + index - 1;
        }
    }
    return NULL;
}

static bool open_with_parent_cache(FatVolume *volume, const char *full, FIL *fp)
{
    const char *relative = full + 2;
    size_t length = strlen(relative);
    const char *slash = last_slash(relative, length);
    if (slash != NULL && slash > relative) {
        size_t parent_len = (size_t)(slash - relative);
        const char *leaf = slash + 1;
        size_t leaf_len = strlen(leaf);
        if (volume->parent_valid && strlen(volume->parent_path) == parent_len &&
            memcmp(volume->parent_path, relative, parent_len) == 0 &&
            leaf_len + 3 <= PATH_CAPACITY) {
            char quick[PATH_CAPACITY];
            quick[0] = full[0];
            quick[1] = ':';
            memcpy(quick + 2, leaf, leaf_len + 1);
            if (f_open(fp, quick, FA_READ) == FR_OK) {
                return true;
            }
            volume->parent_valid = false;
        }
        if (parent_len < sizeof volume->parent_path && leaf_len + 3 <= PATH_CAPACITY) {
            char dir_full[PATH_CAPACITY];
            dir_full[0] = full[0];
            dir_full[1] = ':';
            memcpy(dir_full + 2, relative, parent_len);
            dir_full[parent_len + 2] = '\0';
            if (f_chdir(dir_full) == FR_OK) {
                memcpy(volume->parent_path, relative, parent_len);
                volume->parent_path[parent_len] = '\0';
                volume->parent_valid = true;
                char quick[PATH_CAPACITY];
                quick[0] = full[0];
                quick[1] = ':';
                memcpy(quick + 2, leaf, leaf_len + 1);
                return f_open(fp, quick, FA_READ) == FR_OK;
            }
            volume->parent_valid = false;
            return false;
        }
    }
    return f_open(fp, full, FA_READ) == FR_OK;
}

bool fat_open(FatVolume *volume, const char *path, FatFile *file)
{
    char full[PATH_CAPACITY];
    if (!volume->mounted || !format_path(volume, path, full, sizeof full)) {
        return false;
    }
    FIL fp;
    if (!open_with_parent_cache(volume, full, &fp)) {
        return false;
    }
    uint64_t size = fp.obj.objsize;
    bool contiguous = false;
    if (volume->type == FAT_TYPE_EXFAT) {
        uint32_t valid_low = le32(volume->fs.dirbuf + EXFAT_VALID_SIZE);
        uint32_t valid_high = le32(volume->fs.dirbuf + EXFAT_VALID_SIZE + 4);
        uint32_t data_high = le32(volume->fs.dirbuf + EXFAT_DATA_SIZE + 4);
        if ((valid_high | data_high) != 0) {
            f_close(&fp);
            return false;
        }
        size = valid_low;
        contiguous = (fp.obj.stat & 2u) != 0;
    } else if (size > UINT32_MAX) {
        f_close(&fp);
        return false;
    }
    init_file(file, fp.obj.sclust, (uint32_t)size, false, contiguous);
    f_close(&fp);
    return true;
}

bool fat_open_directory(FatVolume *volume, const char *path, FatDirCursor *cursor)
{
    char full[PATH_CAPACITY];
    cursor->open = false;
    if (!volume->mounted || !format_path(volume, path, full, sizeof full)) {
        return false;
    }
    if (f_opendir(&cursor->dir, full) != FR_OK) {
        return false;
    }
    bool contiguous = volume->type == FAT_TYPE_EXFAT && (cursor->dir.obj.stat & 2u) != 0;
    init_file(&cursor->directory, cursor->dir.obj.sclust, 0, true, contiguous);
    cursor->open = true;
    return true;
}

bool fat_next_entry(FatVolume *volume, FatDirCursor *cursor, FatDirEntry *entry)
{
    if (!volume->mounted || !cursor->open) {
        return false;
    }
    FILINFO info;
    if (f_readdir(&cursor->dir, &info) != FR_OK || info.fname[0] == '\0') {
        f_closedir(&cursor->dir);
        cursor->open = false;
        return false;
    }
    bool directory = (info.fattrib & AM_DIR) != 0;
    entry->hidden = (info.fattrib & AM_HID) != 0;
    size_t length = strlen(info.fname);
    if (length >= sizeof entry->name) {
        length = sizeof entry->name - 1u;
    }
    memcpy(entry->name, info.fname, length);
    entry->name[length] = '\0';
    if (volume->type == FAT_TYPE_EXFAT) {
        const uint8_t *buf = volume->fs.dirbuf;
        uint32_t first_cluster = le32(buf + EXFAT_FIRST_CLUSTER);
        bool contiguous = (buf[EXFAT_GEN_FLAGS] & 2u) != 0;
        uint32_t valid_low = le32(buf + EXFAT_VALID_SIZE);
        uint32_t data_low = le32(buf + EXFAT_DATA_SIZE);
        entry->modified = fat_exfat_utc_stamp(le32(buf + EXFAT_MOD_TIME), buf[EXFAT_MOD_TZ]);
        entry->listed_size = data_low;
        init_file(&entry->file, first_cluster, directory ? 0u : valid_low, directory, contiguous);
    } else {
        const uint8_t *raw = cursor->dir.dir;
        uint32_t first_cluster = le16(raw + 26);
        if (volume->type == FAT_TYPE_32) {
            first_cluster |= (uint32_t)le16(raw + 20) << 16;
        }
        entry->modified = ((uint32_t)info.fdate << 16) | info.ftime;
        entry->listed_size = (uint32_t)info.fsize;
        init_file(&entry->file, first_cluster, directory ? 0u : (uint32_t)info.fsize, directory,
                  false);
    }
    return true;
}

static bool read_whole_sectors(FatVolume *volume, FatFile *file, uint32_t offset, uint8_t *out,
                               uint32_t length, uint32_t *taken)
{
    uint32_t sectors = length / FAT_SECTOR_SIZE;
    if (offset % FAT_SECTOR_SIZE != 0 || sectors == 0 || (uintptr_t)out % sizeof(uint32_t) != 0) {
        return true;
    }
    uint32_t sector_index = offset / FAT_SECTOR_SIZE;
    uint32_t lba = 0;
    if (!fat_file_sector(volume, file, sector_index, &lba)) {
        return false;
    }
    if (volume->cache_count > 0 && lba >= volume->cache_lba &&
        lba - volume->cache_lba < volume->cache_count) {
        return true;
    }
    uint32_t limit = sectors < FAT_DIRECT_SECTORS ? sectors : FAT_DIRECT_SECTORS;
    uint32_t run = run_length(volume, file, sector_index, limit);
    if (run == 0 || !volume->device.read(volume->device.context, lba, run, out)) {
        return false;
    }
    *taken = run * FAT_SECTOR_SIZE;
    return true;
}

uint32_t fat_read_plan(FatVolume *volume, FatFile *file, uint32_t offset, uint32_t length,
                       uint32_t max_sectors, uint32_t *lba)
{
    if (!volume->mounted || file->directory || offset > file->size ||
        length > file->size - offset || offset % FAT_SECTOR_SIZE != 0) {
        return 0;
    }
    uint32_t sectors = length / FAT_SECTOR_SIZE;
    sectors = sectors < max_sectors ? sectors : max_sectors;
    uint32_t sector_index = offset / FAT_SECTOR_SIZE;
    if (sectors == 0 || !fat_file_sector(volume, file, sector_index, lba)) {
        return 0;
    }
    if (volume->cache_count > 0 && *lba >= volume->cache_lba &&
        *lba - volume->cache_lba < volume->cache_count) {
        return 0;
    }
    return run_length(volume, file, sector_index, sectors);
}

bool fat_read(FatVolume *volume, FatFile *file, uint32_t offset, void *buffer, uint32_t length)
{
    if (!volume->mounted || file->directory || offset > file->size ||
        length > file->size - offset) {
        return false;
    }
    uint8_t *out = buffer;
    while (length > 0) {
        uint32_t taken = 0;
        if (!read_whole_sectors(volume, file, offset, out, length, &taken)) {
            return false;
        }
        if (taken > 0) {
            offset += taken;
            out += taken;
            length -= taken;
            continue;
        }
        uint32_t lba = 0;
        if (!fat_file_sector(volume, file, offset / FAT_SECTOR_SIZE, &lba)) {
            return false;
        }
        const uint8_t *sector = read_cached_sector(volume, lba);
        if (sector == NULL) {
            return false;
        }
        uint32_t within = offset % FAT_SECTOR_SIZE;
        uint32_t chunk = FAT_SECTOR_SIZE - within;
        if (chunk > length) {
            chunk = length;
        }
        memcpy(out, sector + within, chunk);
        offset += chunk;
        out += chunk;
        length -= chunk;
    }
    return true;
}

bool fat_write(FatVolume *volume, FatFile *file, uint32_t offset, const void *bytes,
               uint32_t length)
{
    if (!volume->mounted || volume->device.write == NULL || file->directory ||
        offset > file->size || length > file->size - offset) {
        return false;
    }
    const uint8_t *in = bytes;
    while (length > 0) {
        uint32_t sector_index = offset / FAT_SECTOR_SIZE;
        uint32_t within = offset % FAT_SECTOR_SIZE;
        uint32_t sectors = length / FAT_SECTOR_SIZE;
        if (within == 0 && sectors > 0 && (uintptr_t)in % sizeof(uint32_t) == 0) {
            uint32_t lba = 0;
            uint32_t limit = sectors < FAT_DIRECT_SECTORS ? sectors : FAT_DIRECT_SECTORS;
            uint32_t run = run_length(volume, file, sector_index, limit);
            if (run == 0 || !fat_file_sector(volume, file, sector_index, &lba)) {
                return false;
            }
            invalidate_cache(volume, lba, run);
            if (!volume->device.write(volume->device.context, lba, run, in)) {
                return false;
            }
            uint32_t taken = run * FAT_SECTOR_SIZE;
            offset += taken;
            in += taken;
            length -= taken;
            continue;
        }
        uint32_t lba = 0;
        if (!fat_file_sector(volume, file, sector_index, &lba)) {
            return false;
        }
        uint32_t chunk = FAT_SECTOR_SIZE - within;
        if (chunk > length) {
            chunk = length;
        }
        uint32_t sector_buf[FAT_SECTOR_SIZE / 4];
        uint8_t *sector_bytes = (uint8_t *)sector_buf;
        if (chunk < FAT_SECTOR_SIZE) {
            const uint8_t *existing = read_cached_sector(volume, lba);
            if (existing == NULL) {
                return false;
            }
            memcpy(sector_bytes, existing, FAT_SECTOR_SIZE);
        }
        memcpy(sector_bytes + within, in, chunk);
        invalidate_cache(volume, lba, 1);
        if (!volume->device.write(volume->device.context, lba, 1, sector_bytes)) {
            return false;
        }
        offset += chunk;
        in += chunk;
        length -= chunk;
    }
    return true;
}

static bool allowed_character(char character)
{
    if (character < 0x20 || character > 0x7E) {
        return false;
    }
    for (const char *forbidden = FORBIDDEN; *forbidden != '\0'; forbidden++) {
        if (character == *forbidden) {
            return false;
        }
    }
    return true;
}

static bool name_valid(const char *name, size_t length)
{
    if (length == 0 || length > FAT_RESERVE_NAME_LIMIT || name[length - 1] == '.' ||
        name[length - 1] == ' ') {
        return false;
    }
    for (size_t index = 0; index < length; index++) {
        if (!allowed_character(name[index])) {
            return false;
        }
    }
    return true;
}

static uint8_t upper_ascii(char character)
{
    return (uint8_t)(character >= 'a' && character <= 'z' ? character - 'a' + 'A' : character);
}

static bool names_equal_ci(const char *left, const char *right, size_t right_length)
{
    size_t index = 0;
    while (index < right_length && left[index] != '\0') {
        if (upper_ascii(left[index]) != upper_ascii(right[index])) {
            return false;
        }
        index++;
    }
    return index == right_length && left[index] == '\0';
}

static bool validate_reserve_path(const char *path)
{
    if (path == NULL || path[0] != '/') {
        return false;
    }
    const char *cursor = path;
    while (*cursor == '/') {
        cursor++;
    }
    if (*cursor == '\0') {
        return false;
    }
    while (*cursor != '\0') {
        size_t length = 0;
        while (cursor[length] != '\0' && cursor[length] != '/') {
            length++;
        }
        if (!name_valid(cursor, length)) {
            return false;
        }
        cursor += length;
        while (*cursor == '/') {
            cursor++;
        }
    }
    return true;
}

static bool dir_has_exact_name(const char *parent_full, const char *leaf, size_t leaf_len)
{
    DIR dir;
    if (f_opendir(&dir, parent_full) != FR_OK) {
        return false;
    }
    FILINFO info;
    bool found = false;
    while (f_readdir(&dir, &info) == FR_OK && info.fname[0] != '\0') {
        if (names_equal_ci(info.fname, leaf, leaf_len)) {
            found = true;
            break;
        }
    }
    f_closedir(&dir);
    return found;
}

static bool scan_fat_free(FatVolume *volume, uint32_t needed)
{
    uint32_t start = volume->fs.last_clst;
    if (start < 2u || start - 2u >= volume->cluster_count) {
        start = 2u;
    }
    uint32_t width = volume->type == FAT_TYPE_16 ? 2u : 4u;
    uint32_t found = 0;
    uint32_t first_free = 0;
    uint32_t cluster = start;
    for (uint32_t checked = 0; checked < volume->cluster_count; checked++) {
        uint32_t byte_offset = cluster * width;
        uint32_t lba = volume->fat_start + byte_offset / FAT_SECTOR_SIZE;
        const uint8_t *sector = read_cached_sector(volume, lba);
        if (sector == NULL) {
            return false;
        }
        uint32_t value = width == 2u ? le16(sector + byte_offset % FAT_SECTOR_SIZE)
                                     : le32(sector + byte_offset % FAT_SECTOR_SIZE);
        if (volume->type == FAT_TYPE_32) {
            value &= FAT32_MASK;
        }
        if (value == 0) {
            if (first_free == 0) {
                first_free = cluster;
            }
            found++;
            if (found >= needed) {
                volume->fs.last_clst = first_free;
                return true;
            }
        }
        cluster++;
        if (cluster - 2u >= volume->cluster_count) {
            cluster = 2u;
        }
    }
    return false;
}

static bool has_free_clusters(FatVolume *volume, uint32_t needed)
{
    if (needed == 0) {
        return true;
    }
    if (needed > volume->cluster_count) {
        return false;
    }
    if (volume->type == FAT_TYPE_32 && volume->info_sector == 0) {
        volume->fs.free_clst = 0xFFFFFFFFu;
        if (volume->fs.last_clst >= volume->fs.n_fatent) {
            volume->fs.last_clst = 2u;
        }
    }
    if (volume->type != FAT_TYPE_EXFAT) {
        if (volume->fs.free_clst <= volume->cluster_count && volume->fs.free_clst >= needed) {
            return true;
        }
        if (scan_fat_free(volume, needed)) {
            volume->fs.free_clst = 0xFFFFFFFFu;
            return true;
        }
        return false;
    }
    char drive[3] = {(char)('0' + volume->slot), ':', '\0'};
    DWORD count = 0;
    FATFS *fs = NULL;
    if (volume->fs.free_clst <= volume->cluster_count && volume->fs.free_clst >= needed) {
        return true;
    }
    volume->fs.free_clst = 0xFFFFFFFFu;
    if (f_getfree(drive, &count, &fs) != FR_OK) {
        return false;
    }
    return count >= needed;
}

static bool clear_start(FatVolume *volume, FatFile *created, uint32_t size)
{
    uint32_t cleared = size < FAT_RESERVE_CLEARED_BYTES ? size : FAT_RESERVE_CLEARED_BYTES;
    volume->cache_count = 0;
    memset(volume->cache, 0, cleared);
    return fat_write(volume, created, 0, volume->cache, cleared);
}

FatReserveResult fat_reserve(FatVolume *volume, const char *path, uint32_t size)
{
    volume->parent_valid = false;
    if (!volume->mounted || size == 0 || volume->device.write == NULL ||
        !validate_reserve_path(path)) {
        return FAT_RESERVE_FAILED;
    }
    char full[PATH_CAPACITY];
    if (!format_path(volume, path, full, sizeof full)) {
        return FAT_RESERVE_FAILED;
    }
    uint32_t missing_dirs = 0;
    const char *cursor = full + 3;
    while (*cursor != '\0') {
        const char *slash = cursor;
        while (*slash != '\0' && *slash != '/') {
            slash++;
        }
        bool last = *slash == '\0';
        size_t part_len = (size_t)(slash - cursor);
        char prefix[PATH_CAPACITY];
        size_t prefix_len = (size_t)(slash - full);
        memcpy(prefix, full, prefix_len);
        prefix[prefix_len] = '\0';
        FILINFO info;
        FRESULT stat = f_stat(prefix, &info);
        if (stat == FR_OK) {
            char parent[PATH_CAPACITY];
            size_t parent_len = (size_t)(cursor - full);
            if (parent_len > 3) {
                parent_len--;
            }
            memcpy(parent, full, parent_len);
            parent[parent_len] = '\0';
            if (!dir_has_exact_name(parent, cursor, part_len)) {
                return FAT_RESERVE_FAILED;
            }
            if (last) {
                return FAT_RESERVE_EXISTS;
            }
            if ((info.fattrib & AM_DIR) == 0) {
                return FAT_RESERVE_FAILED;
            }
        } else if (stat == FR_NO_FILE || stat == FR_NO_PATH) {
            if (!last) {
                missing_dirs++;
            }
        } else {
            return FAT_RESERVE_FAILED;
        }
        cursor = *slash == '/' ? slash + 1 : slash;
    }
    uint32_t needed = clusters_for_size(volume, size) + missing_dirs;
    if (!has_free_clusters(volume, needed)) {
        return FAT_RESERVE_NO_SPACE;
    }
    cursor = full + 3;
    while (*cursor != '\0') {
        const char *slash = cursor;
        while (*slash != '\0' && *slash != '/') {
            slash++;
        }
        if (*slash == '\0') {
            break;
        }
        char dir_path[PATH_CAPACITY];
        size_t dir_len = (size_t)(slash - full);
        memcpy(dir_path, full, dir_len);
        dir_path[dir_len] = '\0';
        FRESULT mk = f_mkdir(dir_path);
        if (mk != FR_OK && mk != FR_EXIST) {
            return mk == FR_DENIED ? FAT_RESERVE_NO_SPACE : FAT_RESERVE_FAILED;
        }
        cursor = slash + 1;
    }
    FIL fp;
    FRESULT opened = f_open(&fp, full, FA_CREATE_NEW | FA_WRITE);
    if (opened != FR_OK) {
        return opened == FR_DENIED ? FAT_RESERVE_NO_SPACE : FAT_RESERVE_FAILED;
    }
    FRESULT alloc = f_expand(&fp, size, 1);
    bool contiguous = alloc == FR_OK;
    if (alloc == FR_DENIED) {
        alloc = f_lseek(&fp, size);
        if (alloc == FR_OK && fp.fptr != size) {
            alloc = FR_DENIED;
        }
    }
    if (alloc != FR_OK) {
        f_close(&fp);
        return alloc == FR_DENIED ? FAT_RESERVE_NO_SPACE : FAT_RESERVE_FAILED;
    }
    uint32_t first_cluster = fp.obj.sclust;
    if (volume->type == FAT_TYPE_32 && volume->info_sector != 0) {
        volume->fs.fsi_flag |= 1;
    }
    FRESULT synced = f_sync(&fp);
    f_close(&fp);
    if (synced != FR_OK) {
        return FAT_RESERVE_FAILED;
    }
    FatFile created;
    init_file(&created, first_cluster, size, false, contiguous);
    return clear_start(volume, &created, size) ? FAT_RESERVE_CREATED : FAT_RESERVE_FAILED;
}

FatReserveResult fat_grow(FatVolume *volume, const char *path, uint32_t size)
{
    volume->parent_valid = false;
    if (!volume->mounted || size == 0 || volume->device.write == NULL) {
        return FAT_RESERVE_FAILED;
    }
    char full[PATH_CAPACITY];
    if (!format_path(volume, path, full, sizeof full)) {
        return FAT_RESERVE_FAILED;
    }
    FILINFO info;
    if (f_stat(full, &info) != FR_OK || (info.fattrib & AM_DIR) != 0) {
        return FAT_RESERVE_FAILED;
    }
    if (info.fsize >= size) {
        return FAT_RESERVE_EXISTS;
    }
    uint32_t old_clusters = clusters_for_size(volume, (uint32_t)info.fsize);
    uint32_t new_clusters = clusters_for_size(volume, size);
    uint32_t extra = new_clusters > old_clusters ? new_clusters - old_clusters : 0u;
    if (extra > 0 && !has_free_clusters(volume, extra)) {
        return FAT_RESERVE_NO_SPACE;
    }
    FIL fp;
    if (f_open(&fp, full, FA_READ | FA_WRITE) != FR_OK) {
        return FAT_RESERVE_FAILED;
    }
    FRESULT seeked = f_lseek(&fp, size);
    if (seeked != FR_OK || fp.fptr != size) {
        f_close(&fp);
        return seeked == FR_DENIED || fp.fptr != size ? FAT_RESERVE_NO_SPACE : FAT_RESERVE_FAILED;
    }
    FRESULT synced = f_sync(&fp);
    f_close(&fp);
    return synced == FR_OK ? FAT_RESERVE_CREATED : FAT_RESERVE_FAILED;
}
