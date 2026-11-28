#include "core/crc32.h"

uint32_t crc32_update(uint32_t crc, const void *bytes, size_t length)
{
    const uint8_t *data = bytes;
    uint32_t state = ~crc;
    for (size_t index = 0; index < length; index++) {
        state ^= data[index];
        for (int bit = 0; bit < 8; bit++) {
            state = (state >> 1) ^ (UINT32_C(0xEDB88320) & -(state & 1u));
        }
    }
    return ~state;
}

uint32_t crc32_ieee(const void *bytes, size_t length)
{
    return crc32_update(0, bytes, length);
}
