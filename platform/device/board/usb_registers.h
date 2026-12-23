#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "registers.h"

#define USB_BASE 0x60080000u
#define DCTL 0x804u

#define DCTL_SOFT_DISCONNECT (1u << 1)
#define GRF_VBUS 0xE8u
#define GRF_VBUS_PRESENT (1u << 1)

enum {
    GATE_USB_A = 0x07,
    GATE_USB_B = 0x6A,
    GATE_GPIO1 = 0x95,
    RESET_USB_A = 0x00,
    RESET_USB_B = 0x01,
    RESET_USB_C = 0x02,
    PHY_SETTLE_US = 5,
    PHY_READY_MS = 10,
    DISCONNECT_HOLD_MS = 150
};

static inline uint32_t read_register(uint32_t offset)
{
    return register_read(USB_BASE + offset);
}

static inline void write_register(uint32_t offset, uint32_t value)
{
    register_write(USB_BASE + offset, value);
}

static inline void set_bits(uint32_t offset, uint32_t bits)
{
    write_register(offset, read_register(offset) | bits);
}
