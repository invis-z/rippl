#include "library/library_rebuild.h"

#include <stddef.h>

#include "library/bookmarks.h"
#include "library/segment_scratch.h"
#include "library/segment_stream.h"

enum {
    ALIGNMENT = 8
};

static uint8_t scan_cache_stream(const SegmentStore *store)
{
    uint32_t value = segment_store_value(store, LIBRARY_VALUE_SCAN_CACHE);
    return value == LIBRARY_STREAM_SCAN_CACHE_B ? LIBRARY_STREAM_SCAN_CACHE_B
                                                : LIBRARY_STREAM_SCAN_CACHE_A;
}

static bool out_of_room(SegmentResult result)
{
    return result == SEGMENT_NO_SPACE || result == SEGMENT_FULL;
}

static ScanResult store_result(ScanResult result, const SegmentResult *results, uint32_t count)
{
    for (uint32_t index = 0; index < count; index++) {
        if (out_of_room(results[index])) {
            return SCAN_NO_ROOM;
        }
    }
    return result;
}

static bool read_working(void *context, uint32_t offset, void *buffer, uint32_t length)
{
    return segment_store_read_working(context, LIBRARY_STREAM_INDEX, offset, buffer, length);
}

static void record_identity(SegmentStore *store, const RebuildJob *job)
{
    if (job->fingerprint.complete) {
        segment_store_set_value(store, LIBRARY_VALUE_FINGERPRINT_A, job->fingerprint.first);
        segment_store_set_value(store, LIBRARY_VALUE_FINGERPRINT_B, job->fingerprint.second);
        segment_store_set_value(store, LIBRARY_VALUE_FINGERPRINT_ENTRIES, job->fingerprint.entries);
    }
    if (job->firmware_id != 0) {
        segment_store_set_value(store, LIBRARY_VALUE_FIRMWARE, job->firmware_id);
    }
}

static ScanResult build_tables(const RebuildJob *job, RebuildStats *stats)
{
    Library library;
    SegmentStore *store = job->store;
    ByteSource source = {read_working, store};
    if (library_open(&library, source, stats->scan.length) != LIBRARY_OK) {
        return SCAN_WRITE_FAILED;
    }
    CoverJob covers = {.files = job->scan.files,
                       .library = &library,
                       .store = store,
                       .memory = job->scan.memory,
                       .size = job->scan.size,
                       .progress = job->covers,
                       .cancel = job->scan.cancel};
    ScanResult cover_result = cover_build(&covers, &stats->covers);
    (void)bookmark_table_rebuild(store, &library, job->scan.memory, job->scan.size);
    return cover_result;
}

ScanResult library_rebuild(const RebuildJob *job, RebuildStats *rebuild)
{
    ScanStats *stats = &rebuild->scan;
    rebuild->cover_result = SCAN_OK;
    rebuild->covers = (CoverStats){.albums = 0};
    SegmentStore *store = job->store;
    uintptr_t start = (uintptr_t)job->scan.memory;
    uint32_t skip = (uint32_t)((ALIGNMENT - start % ALIGNMENT) % ALIGNMENT);
    uint32_t taken =
        skip + (uint32_t)((sizeof(SegmentScratch) + ALIGNMENT - 1) & ~(size_t)(ALIGNMENT - 1));
    *stats = (ScanStats){.files = 0};
    if (job->scan.memory == NULL || job->scan.size < taken) {
        return SCAN_OUT_OF_MEMORY;
    }
    SegmentScratch *scratch = (SegmentScratch *)((uint8_t *)job->scan.memory + skip);
    uint8_t previous = scan_cache_stream(store);
    uint8_t next = previous == LIBRARY_STREAM_SCAN_CACHE_A ? LIBRARY_STREAM_SCAN_CACHE_B
                                                           : LIBRARY_STREAM_SCAN_CACHE_A;
    segment_store_begin(store);
    segment_store_start(store, next, SEGMENT_POOL_LIBRARY);
    segment_store_start(store, LIBRARY_STREAM_INDEX, SEGMENT_POOL_LIBRARY);
    segment_scratch_start(scratch, store, LIBRARY_STREAM_SCRATCH);
    SegmentStreamIo previous_io = {.store = store, .stream = previous};
    SegmentStreamIo next_io = {.store = store, .stream = next};
    SegmentStreamIo index_io = {.store = store, .stream = LIBRARY_STREAM_INDEX};
    ScanCache cache = {.previous = segment_stream_source(&previous_io),
                       .previous_length = segment_store_length(store, previous),
                       .next = segment_stream_sink(&next_io)};
    ScanJob scan = job->scan;
    scan.memory = (uint8_t *)job->scan.memory + taken;
    scan.size = job->scan.size - taken;
    scan.scratch = segment_scratch_io(scratch);
    scan.sink = segment_stream_sink(&index_io);
    scan.capacity = 0;
    scan.cache = &cache;
    ScanResult result = library_scan(&scan, stats);
    segment_scratch_finish(scratch);
    SegmentResult results[4] = {scratch->result, next_io.result, index_io.result, SEGMENT_OK};
    if (result == SCAN_CANCELLED) {
        segment_store_cancel(store);
        segment_store_begin(store);
        uint32_t flags = segment_store_value(store, LIBRARY_VALUE_FLAGS);
        segment_store_set_value(store, LIBRARY_VALUE_FLAGS, flags | LIBRARY_FLAG_SCAN_INCOMPLETE);
        record_identity(store, job);
        if (segment_store_commit(store) != SEGMENT_OK) {
            segment_store_cancel(store);
        }
        return SCAN_CANCELLED;
    }
    if (result == SCAN_OK) {
        segment_store_set_region(
            store, LIBRARY_REGION_INDEX,
            (SegmentRegion){.stream = LIBRARY_STREAM_INDEX, .offset = 0, .length = stats->length});
        segment_store_set_value(store, LIBRARY_VALUE_SCAN_CACHE, next);
        segment_store_drop(store, previous);
        rebuild->cover_result = build_tables(job, rebuild);
        uint32_t flags =
            rebuild->cover_result == SCAN_CANCELLED ? LIBRARY_FLAG_COVERS_INCOMPLETE : 0u;
        segment_store_set_value(store, LIBRARY_VALUE_FLAGS, flags);
        record_identity(store, job);
        results[3] = segment_store_commit(store);
        result = results[3] == SEGMENT_OK ? SCAN_OK : SCAN_WRITE_FAILED;
    }
    result = store_result(result, results, 4);
    if (result != SCAN_OK) {
        segment_store_cancel(store);
    }
    return result;
}
