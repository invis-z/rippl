#include "device/image_crc.h"

static const uint32_t NIBBLE_TABLE[16] = {0x00000000u, 0x04C10DB7u, 0x09821B6Eu, 0x0D4316D9u,
                                          0x130436DCu, 0x17C53B6Bu, 0x1A862DB2u, 0x1E472005u,
                                          0x26086DB8u, 0x22C9600Fu, 0x2F8A76D6u, 0x2B4B7B61u,
                                          0x350C5B64u, 0x31CD56D3u, 0x3C8E400Au, 0x384F4DBDu};

uint32_t image_crc_update(uint32_t crc, const uint8_t *bytes, uint32_t length)
{
    for (uint32_t index = 0; index < length; index++) {
        crc ^= (uint32_t)bytes[index] << 24;
        crc = (crc << 4) ^ NIBBLE_TABLE[crc >> 28];
        crc = (crc << 4) ^ NIBBLE_TABLE[crc >> 28];
    }
    return crc;
}
