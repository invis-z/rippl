#pragma once

#ifdef RIPPL_DEVICE_SECTIONS
#define RIPPL_BUFFER __attribute__((section(".buffer_ram")))
#else
#define RIPPL_BUFFER
#endif
