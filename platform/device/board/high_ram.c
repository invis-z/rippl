#include <stdint.h>

#include "gfx/pool.h"
#include "hal/system.h"

extern uint8_t device_pool_start[];
extern uint8_t device_pool_end[];

void *hal_system_pool(uint32_t *size)
{
    *size = (uint32_t)(device_pool_end - device_pool_start);
    return device_pool_start;
}

static uint32_t cover_scratch[HAL_COVER_SCRATCH_BYTES / 4] __attribute__((section(".buffer_ram")));

void *hal_system_cover_scratch(uint32_t *size)
{
    *size = (uint32_t)sizeof cover_scratch;
    return cover_scratch;
}
