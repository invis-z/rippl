#include "image/inflate.h"

#include <stddef.h>

#ifndef MINIZ_NO_STDIO
#define MINIZ_NO_STDIO
#endif
#ifndef MINIZ_NO_TIME
#define MINIZ_NO_TIME
#endif
#ifndef MINIZ_NO_ARCHIVE_APIS
#define MINIZ_NO_ARCHIVE_APIS
#endif
#ifndef MINIZ_NO_ARCHIVE_WRITING_APIS
#define MINIZ_NO_ARCHIVE_WRITING_APIS
#endif
#ifndef MINIZ_NO_DEFLATE_APIS
#define MINIZ_NO_DEFLATE_APIS
#endif
#ifndef MINIZ_NO_ZLIB_APIS
#define MINIZ_NO_ZLIB_APIS
#endif
#ifndef MINIZ_NO_ZLIB_COMPATIBLE_NAMES
#define MINIZ_NO_ZLIB_COMPATIBLE_NAMES
#endif
#ifndef MINIZ_NO_MALLOC
#define MINIZ_NO_MALLOC
#endif

#include "miniz.h"

enum {
    INFLATE_CHUNK = 256
};

bool inflate_init(Inflate *inflate, InflateInput input, InflateOutput output, ImageArena *arena)
{
    *inflate = (Inflate){.input = input,
                         .output = output,
                         .decompressor = image_arena_take(arena, sizeof(tinfl_decompressor)),
                         .window = image_arena_take(arena, INFLATE_WINDOW),
                         .chunk = image_arena_take(arena, INFLATE_CHUNK)};
    if (inflate->decompressor == NULL || inflate->window == NULL || inflate->chunk == NULL) {
        return false;
    }
    tinfl_init((tinfl_decompressor *)inflate->decompressor);
    return true;
}

static size_t refill(Inflate *inflate, bool *eof)
{
    size_t count = 0;
    while (count < INFLATE_CHUNK) {
        uint8_t byte = 0;
        if (!inflate->input.next(inflate->input.context, &byte)) {
            *eof = true;
            break;
        }
        inflate->chunk[count++] = byte;
    }
    return count;
}

InflateResult inflate_run(Inflate *inflate)
{
    tinfl_decompressor *decompressor = inflate->decompressor;
    size_t in_pos = 0;
    size_t in_count = 0;
    uint32_t out_pos = 0;
    bool eof = false;
    for (;;) {
        if (in_pos == in_count && !eof) {
            in_pos = 0;
            in_count = refill(inflate, &eof);
        }
        size_t in_bytes = in_count - in_pos;
        size_t out_bytes = INFLATE_WINDOW - out_pos;
        mz_uint32 flags = eof ? 0u : TINFL_FLAG_HAS_MORE_INPUT;
        tinfl_status status =
            tinfl_decompress(decompressor, inflate->chunk + in_pos, &in_bytes, inflate->window,
                             inflate->window + out_pos, &out_bytes, flags);
        in_pos += in_bytes;
        if (out_bytes > 0) {
            if (!inflate->output.write(inflate->output.context, inflate->window + out_pos,
                                       (uint32_t)out_bytes)) {
                return INFLATE_STOPPED;
            }
            out_pos = (out_pos + (uint32_t)out_bytes) & (INFLATE_WINDOW - 1u);
        }
        if (status == TINFL_STATUS_DONE) {
            return INFLATE_DONE;
        }
        if (status < 0) {
            return INFLATE_ERROR;
        }
        if (status == TINFL_STATUS_NEEDS_MORE_INPUT && eof && in_pos == in_count) {
            return INFLATE_ERROR;
        }
    }
}
