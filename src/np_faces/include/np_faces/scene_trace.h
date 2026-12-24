#pragma once

#include <stdint.h>

void scene_trace_begin(void);
void scene_trace_draw(uint32_t at, uint32_t op, uint32_t turn, const int32_t *values,
                      uint32_t count);
void scene_trace_end(const int32_t *registers);
