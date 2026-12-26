#include "device/audio_math.h"

enum {
    HZ_PER_KHZ = 1000,
    I2C_CYCLES_PER_BIT = 8,
    I2C_DIVIDER_OFFSET = 2,
    HIGH_HALF_SHIFT = 16,
    BIT_CLOCKS_PER_FRAME = 64,
    I2S_DIVIDER_SHIFT = 16,
    I2S_FRAME_BITS = 0x3F3F
};

uint32_t i2c_clock_divider(uint32_t pclk_hz, uint32_t bus_khz)
{
    uint32_t pclk_khz = pclk_hz / HZ_PER_KHZ;
    uint32_t per_bit = I2C_CYCLES_PER_BIT * bus_khz;
    uint32_t divider = (pclk_khz + per_bit - 1) / per_bit - I2C_DIVIDER_OFFSET;
    return divider / 2 + ((divider + 1) / 2 << HIGH_HALF_SHIFT);
}

uint32_t i2s_divider_rounded(uint32_t mclk_hz, uint32_t rate_hz)
{
    uint32_t frame_clocks = BIT_CLOCKS_PER_FRAME * rate_hz;
    return (mclk_hz + frame_clocks / 2) / frame_clocks - 1;
}

uint32_t i2s_clock_register(uint32_t divider)
{
    return divider << I2S_DIVIDER_SHIFT | I2S_FRAME_BITS;
}

bool audio_same_folder(const char *path, const char *other)
{
    while (*path != '\0' && *path == *other) {
        path++;
        other++;
    }
    while (*path != '\0' && *path != '/') {
        path++;
    }
    while (*other != '\0' && *other != '/') {
        other++;
    }
    return *path == '\0' && *other == '\0';
}
