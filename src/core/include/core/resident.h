#pragma once

#ifdef RIPPL_RESIDENT_TABLES
#define RIPPL_RESIDENT __attribute__((section(".resident")))
#else
#define RIPPL_RESIDENT
#endif

#ifdef RIPPL_DEVICE_SECTIONS
#define RIPPL_BUFFER __attribute__((section(".buffer_ram")))
#define RIPPL_OVERLAY_DATA __attribute__((section(".overlay_ram")))
#else
#define RIPPL_BUFFER
#define RIPPL_OVERLAY_DATA
#endif
