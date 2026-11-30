#include <stdint.h>

#include "hal/system.h"
#include "library/covers.h"
#include "overlay.h"
#include "ui/cover_flow.h"

enum {
    COVER_CACHE_BYTES = (COVER_FLOW_MAX_VISIBLE * COVER_HALF_PIXELS + COVER_FULL_PIXELS) * 2
};

static uint32_t cover_scratch[HAL_COVER_SCRATCH_BYTES / 4] __attribute__((section(".buffer_ram")));
static uint32_t cover_cache[(COVER_CACHE_BYTES + 3) / 4] __attribute__((section(".overlay_ram")));
static uint32_t scene_memory[HAL_SCENE_MEMORY_BYTES / 4] __attribute__((section(".overlay_ram")));

void *hal_system_cover_scratch(uint32_t *size)
{
    *size = (uint32_t)sizeof cover_scratch;
    return cover_scratch;
}

void *hal_system_cover_cache(uint32_t *size)
{
    *size = (uint32_t)sizeof cover_cache;
    return cover_cache;
}

void *hal_system_scene_memory(uint32_t *size)
{
    *size = (uint32_t)sizeof scene_memory;
    return scene_memory;
}
