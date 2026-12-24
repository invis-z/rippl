#include "np_faces/scene_trace.h"

#include <emscripten/emscripten.h>
#include <string.h>

#include "np_faces/scene.h"
#include "preview.h"

enum {
    MOST_DRAWS = 4096,
    HEAD_FIELDS = 3,
    DRAW_FIELDS = HEAD_FIELDS + SCENE_MOST_OPERANDS
};

static int32_t draws[MOST_DRAWS][DRAW_FIELDS];
static int32_t ends[SCENE_REGISTERS];
static int count;

void scene_trace_begin(void)
{
    count = 0;
}

void scene_trace_draw(uint32_t at, uint32_t op, uint32_t turn, const int32_t *values,
                      uint32_t operands)
{
    if (count < MOST_DRAWS && operands <= SCENE_MOST_OPERANDS) {
        int32_t *draw = draws[count++];
        draw[0] = (int32_t)at;
        draw[1] = (int32_t)op;
        draw[2] = (int32_t)turn;
        memset(draw + HEAD_FIELDS, 0, SCENE_MOST_OPERANDS * sizeof draw[0]);
        memcpy(draw + HEAD_FIELDS, values, operands * sizeof draw[0]);
    }
}

void scene_trace_end(const int32_t *registers)
{
    memcpy(ends, registers, sizeof ends);
}

EMSCRIPTEN_KEEPALIVE int preview_trace_count(void)
{
    return count;
}

EMSCRIPTEN_KEEPALIVE int preview_trace_fields(void)
{
    return DRAW_FIELDS;
}

EMSCRIPTEN_KEEPALIVE const int32_t *preview_trace_draws(void)
{
    return draws[0];
}

EMSCRIPTEN_KEEPALIVE const int32_t *preview_trace_registers(void)
{
    return ends;
}
