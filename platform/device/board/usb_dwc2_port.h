#ifndef TUSB_DWC2_BCM_H_
#define TUSB_DWC2_BCM_H_

#include <stdint.h>

#define RIPPL_DWC2_USB_BASE 0x60080000u
#define RIPPL_DWC2_USB_IRQ 5u
#define RIPPL_DWC2_NVIC_ISER0 0xE000E100u
#define RIPPL_DWC2_NVIC_ICER0 0xE000E180u

#define DWC2_EP_MAX 4u

static const dwc2_controller_t _dwc2_controller[] = {
    {.reg_base = RIPPL_DWC2_USB_BASE,
     .irqnum = RIPPL_DWC2_USB_IRQ,
     .ep_count = DWC2_EP_MAX,
     .otg_dfifo_depth = 576u},
};

static inline void rippl_dwc2_write(uint32_t address, uint32_t value)
{
    *(volatile uint32_t *)address = value;
}

static inline void rippl_dwc2_delay_loops(uint32_t count)
{
    for (volatile uint32_t i = 0u; i < count; i++) {
        __asm__ volatile("nop");
    }
}

TU_ATTR_ALWAYS_INLINE static inline void dwc2_clock_init(uint8_t rhport, tusb_role_t role)
{
    (void)rhport;
    (void)role;
}

TU_ATTR_ALWAYS_INLINE static inline void dwc2_dcd_int_enable(uint8_t rhport)
{
    (void)rhport;
    rippl_dwc2_write(RIPPL_DWC2_NVIC_ISER0, 1u << RIPPL_DWC2_USB_IRQ);
}

TU_ATTR_ALWAYS_INLINE static inline void dwc2_dcd_int_disable(uint8_t rhport)
{
    (void)rhport;
    rippl_dwc2_write(RIPPL_DWC2_NVIC_ICER0, 1u << RIPPL_DWC2_USB_IRQ);
    __asm__ volatile("dsb\n\tisb" ::: "memory");
}

static inline void dwc2_remote_wakeup_delay(void)
{
    rippl_dwc2_delay_loops(24000u);
}

static inline void dwc2_phy_init(dwc2_regs_t *dwc2, uint8_t hs_phy_type)
{
    (void)hs_phy_type;
    dwc2->pcgcctl = 0u;
}

static inline void dwc2_phy_deinit(dwc2_regs_t *dwc2, uint8_t hs_phy_type)
{
    (void)dwc2;
    (void)hs_phy_type;
}

static inline void dwc2_phy_update(dwc2_regs_t *dwc2, uint8_t hs_phy_type)
{
    (void)hs_phy_type;
    dwc2->dctl |= DCTL_SDIS;
    rippl_dwc2_delay_loops(300000u);
}

#endif
