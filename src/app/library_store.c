#include "library_store.h"

#include <stddef.h>

#include "hal/storage.h"
#include "hal/system.h"
#include "library/library_rebuild.h"

enum {
    HANDLE_CACHE_SIZE = 4
};

typedef struct CardHandle {
    HalFile file;
    bool open;
    uint32_t age;
    char path[SEGMENT_PATH_CAPACITY];
} CardHandle;

static CardHandle handles[HANDLE_CACHE_SIZE];
static uint32_t handle_clock;

static bool same_path(const char *left, const char *right)
{
    size_t index = 0;
    while (left[index] != '\0' && left[index] == right[index]) {
        index++;
    }
    return left[index] == right[index];
}

static void forget_slot(int slot)
{
    if (handles[slot].open) {
        hal_file_close(&handles[slot].file);
    }
    handles[slot].open = false;
    handles[slot].age = 0;
}

static void forget_all(void)
{
    for (int slot = 0; slot < HANDLE_CACHE_SIZE; slot++) {
        forget_slot(slot);
    }
    handle_clock = 0;
}

static void forget_path(const char *path)
{
    for (int slot = 0; slot < HANDLE_CACHE_SIZE; slot++) {
        if (handles[slot].open && same_path(handles[slot].path, path)) {
            forget_slot(slot);
        }
    }
}

static int find_or_open(const char *path)
{
    int victim = 0;
    for (int slot = 0; slot < HANDLE_CACHE_SIZE; slot++) {
        if (handles[slot].open && same_path(handles[slot].path, path)) {
            handles[slot].age = ++handle_clock;
            return slot;
        }
        if (!handles[slot].open) {
            victim = slot;
        } else if (handles[victim].open && handles[slot].age < handles[victim].age) {
            victim = slot;
        }
    }
    forget_slot(victim);
    size_t index = 0;
    for (; path[index] != '\0' && index + 1 < sizeof handles[victim].path; index++) {
        handles[victim].path[index] = path[index];
    }
    handles[victim].path[index] = '\0';
    handles[victim].open = hal_file_open(&handles[victim].file, path);
    handles[victim].age = handles[victim].open ? ++handle_clock : 0;
    return handles[victim].open ? victim : -1;
}

static SegmentFileResult reserve(void *context, const char *path, uint32_t size)
{
    (void)context;
    hal_system_keep_alive();
    forget_all();
    HalReserveResult result = hal_file_reserve(path, size);
    if (result == HAL_RESERVE_EXISTS || result == HAL_RESERVE_CREATED) {
        return SEGMENT_FILE_OK;
    }
    return result == HAL_RESERVE_NO_SPACE ? SEGMENT_FILE_NO_SPACE : SEGMENT_FILE_FAILED;
}

static bool read(void *context, const char *path, uint32_t offset, void *buffer, uint32_t length)
{
    (void)context;
    hal_system_keep_alive();
    if (same_path(path, SEGMENT_MANIFEST_PATH)) {
        HalFile file;
        if (!hal_file_open(&file, path)) {
            return false;
        }
        bool ok = hal_file_read(file, offset, buffer, length);
        hal_file_close(&file);
        return ok;
    }
    int slot = find_or_open(path);
    return slot >= 0 && hal_file_read(handles[slot].file, offset, buffer, length);
}

static bool write(void *context, const char *path, uint32_t offset, const void *bytes,
                  uint32_t length)
{
    (void)context;
    hal_system_keep_alive();
    forget_path(path);
    return hal_file_write_at(path, offset, bytes, length);
}

SegmentFiles library_store_files(void)
{
    return (SegmentFiles){.reserve = reserve, .read = read, .write = write, .context = NULL};
}

void library_store_close(LibraryStore *store)
{
    store->available = false;
    forget_all();
}

bool library_store_open(LibraryStore *store)
{
    library_store_close(store);
    store->library = (Library){.source = {.read = NULL, .context = NULL}};
    segment_store_open(&store->segments, library_store_files());
    SegmentRegion region = segment_store_region(&store->segments, LIBRARY_REGION_INDEX);
    if (!segment_store_found(&store->segments) || region.stream != LIBRARY_STREAM_INDEX ||
        region.offset != 0) {
        return false;
    }
    store->io = (SegmentStreamIo){.store = &store->segments, .stream = region.stream};
    block_cache_init(&store->cache, segment_stream_source(&store->io), region.length);
    LibraryStatus status =
        library_open(&store->library, block_cache_source(&store->cache), region.length);
    store->available = status == LIBRARY_OK;
    store->library.generation = segment_store_sequence(&store->segments);
    return store->available;
}
