#include "usb.h"

#include <stddef.h>

#include "board.h"
#include "cru.h"
#include "gpio.h"
#include "hal/clock.h"
#include "hal/system.h"
#include "registers.h"
#include "usb_registers.h"

typedef struct GrfWrite {
    uint32_t offset;
    uint32_t value;
} GrfWrite;

static const GrfWrite PHY_ON_FIRST[] = {
    {0xB8, 0x00010000}, {0xB4, 0x000E0002}, {0x98, 0x00040004}, {0xB4, 0x00010000}};
static const GrfWrite PHY_ON_SECOND[] = {
    {0x88, 0x0C000C00}, {0x84, 0x1FE00003}, {0x8C, 0x001C0014}, {0x80, 0x00070004}};
static const GrfWrite PHY_OFF[] = {
    {0xB4, 0x00010001}, {0xB4, 0x000E0004}, {0xB8, 0x00010001}, {0x98, 0x00040000}};

static const GpioPin AMP_ENABLE = {1, 4};
static const GpioPin AUDIO_MUTE = {2, 0};
static const GpioPin DAC_POWER = {2, 2};

static void write_grf(const GrfWrite *writes, size_t count)
{
    for (size_t index = 0; index < count; index++) {
        register_write(GRF_BASE + writes[index].offset, writes[index].value);
    }
}

bool usb_vbus_present(void)
{
    return (register_read(GRF_BASE + GRF_VBUS) & GRF_VBUS_PRESENT) != 0;
}

void usb_silence_audio(void)
{
    cru_gate(GATE_GPIO1, true);
    gpio_mux(AMP_ENABLE, GPIO_FUNCTION_GPIO);
    gpio_mux(AUDIO_MUTE, GPIO_FUNCTION_GPIO);
    gpio_mux(DAC_POWER, GPIO_FUNCTION_GPIO);
    gpio_output(AMP_ENABLE, false);
    gpio_output(AUDIO_MUTE, true);
    gpio_output(DAC_POWER, false);
}

static bool usb_core_running(void)
{
    return cru_clock_on(GATE_USB_A) && cru_clock_on(GATE_USB_B) && !cru_reset_held(RESET_USB_A) &&
           !cru_reset_held(RESET_USB_B) && !cru_reset_held(RESET_USB_C);
}

void usb_power_up(void)
{
    if (usb_core_running()) {
        usb_power_down();
    }
    cru_gate(GATE_USB_A, true);
    cru_gate(GATE_USB_B, true);
    cru_reset(RESET_USB_B, false);
    cru_reset(RESET_USB_C, false);
    cru_reset(RESET_USB_A, false);
    board_delay_us(PHY_SETTLE_US);
    write_grf(PHY_ON_FIRST, sizeof PHY_ON_FIRST / sizeof PHY_ON_FIRST[0]);
    board_delay_ms(PHY_READY_MS);
    write_grf(PHY_ON_SECOND, sizeof PHY_ON_SECOND / sizeof PHY_ON_SECOND[0]);
}

void usb_power_down(void)
{
    set_bits(DCTL, DCTL_SOFT_DISCONNECT);
    if (usb_vbus_present()) {
        board_delay_ms(DISCONNECT_HOLD_MS);
    }
    write_grf(PHY_OFF, sizeof PHY_OFF / sizeof PHY_OFF[0]);
    cru_reset(RESET_USB_B, true);
    cru_reset(RESET_USB_C, true);
    cru_reset(RESET_USB_A, true);
    cru_gate(GATE_USB_A, false);
    cru_gate(GATE_USB_B, false);
}
