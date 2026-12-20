#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "hal/clock.h"
#include "registers.h"

#define USB_BASE 0x60080000u
#define GOTGCTL 0x000u
#define GOTGINT 0x004u
#define GAHBCFG 0x008u
#define GRSTCTL 0x010u
#define GINTSTS 0x014u
#define GINTMSK 0x018u
#define GRXFSIZ 0x024u
#define GNPTXFSIZ 0x028u
#define GSNPSID 0x040u
#define GHWCFG3 0x04Cu
#define GHWCFG4 0x050u
#define DIEPTXF1 0x104u
#define DCFG 0x800u
#define DCTL 0x804u
#define DIEPMSK 0x810u
#define DOEPMSK 0x814u
#define DAINT 0x818u
#define DAINTMSK 0x81Cu
#define PCGCCTL 0xE00u

#define GRSTCTL_SOFT_RESET (1u << 0)
#define GRSTCTL_RX_FLUSH (1u << 4)
#define GRSTCTL_TX_FLUSH (1u << 5)
#define GRSTCTL_FLUSH_ALL_TX 0x420u
#define GRSTCTL_AHB_IDLE (1u << 31)
#define GRSTCTL_AFTER_FLUSH 0x8u
#define GAHBCFG_TX_EMPTY_LEVEL (1u << 7)
#define GINT_USB_RESET (1u << 12)
#define GINTMSK_VALUE 0xC00C3C10u
#define DCFG_CLEARED_BITS 0x7F3u
#define DCFG_FULL_SPEED 0x1u
#define DCFG_HIGH_SPEED 0x0u
#define DCTL_SOFT_DISCONNECT (1u << 1)
#define EP_IDLE_CONTROL 0x48000000u
#define EP_INT_ALL 0xFFFFu
#define DIEPMSK_VALUE 0x2Fu
#define DOEPMSK_VALUE 0x0Fu
#define DAINT_EP0 0x00010001u
#define HWCFG3_DEPTH_SHIFT 16
#define HWCFG4_DEDICATED_FIFOS (1u << 25)
#define SHARED_RX_SIZE 0x120u
#define SHARED_TX_SIZE 0x01000120u
#define DEDICATED_TX0_SIZE 0x00200120u
#define DEDICATED_TX1_SIZE 0x01000140u
#define SHARED_MINIMUM_DEPTH 0x220u
#define DEDICATED_MINIMUM_DEPTH 0x240u
#define GRF_VBUS 0xE8u
#define GRF_VBUS_PRESENT (1u << 1)
#define INT_ALL 0xFFFFFFFFu

enum {
    GATE_USB_A = 0x07,
    GATE_USB_B = 0x6A,
    GATE_GPIO1 = 0x95,
    RESET_USB_A = 0x00,
    RESET_USB_B = 0x01,
    RESET_USB_C = 0x02,
    RESET_TIMEOUT_MS = 100,
    PHY_SETTLE_US = 5,
    PHY_READY_MS = 10,
    CLOCK_GATE_MS = 10,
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

static inline uint32_t in_control(uint32_t endpoint)
{
    return 0x900u + 0x20u * endpoint;
}

static inline uint32_t out_control(uint32_t endpoint)
{
    return 0xB00u + 0x20u * endpoint;
}

static inline bool wait_clear(uint32_t offset, uint32_t bits, uint32_t timeout_ms)
{
    uint32_t start = hal_clock_milliseconds();
    while ((read_register(offset) & bits) != 0) {
        if (hal_clock_milliseconds() - start > timeout_ms) {
            return false;
        }
    }
    return true;
}
