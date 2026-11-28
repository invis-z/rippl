#pragma once

#include <stddef.h>
#include <stdint.h>

uint32_t crc32_update(uint32_t crc, const void *bytes, size_t length);
uint32_t crc32_ieee(const void *bytes, size_t length);
