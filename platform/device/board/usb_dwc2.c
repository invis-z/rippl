#ifndef DWC2_PORT_HEADER
#error "Define DWC2_PORT_HEADER to the SoC DWC2 port header"
#endif

#include "common/tusb_common.h"
#include "device/dcd.h"
#include "portable/synopsys/dwc2/dwc2_type.h"
#include DWC2_PORT_HEADER
#include "portable/synopsys/dwc2/dwc2_common.c"
#include "usb_dwc2.h"

void tusb_dwc2_dcd_set_address(uint8_t rhport, uint8_t dev_addr);
bool tusb_dwc2_dcd_edpt_open(uint8_t rhport, tusb_desc_endpoint_t const *desc_edpt);
void tusb_dwc2_dcd_edpt_close_all(uint8_t rhport);
bool tusb_dwc2_dcd_edpt_xfer(uint8_t rhport, uint8_t ep_addr, uint8_t *buffer, uint16_t total_bytes,
                             bool is_isr);
bool tusb_dwc2_dcd_edpt_xfer_fifo(uint8_t rhport, uint8_t ep_addr, tu_fifo_t *ff,
                                  uint16_t total_bytes, bool is_isr);
void tusb_dwc2_dcd_edpt_stall(uint8_t rhport, uint8_t ep_addr);
void tusb_dwc2_dcd_edpt_clear_stall(uint8_t rhport, uint8_t ep_addr);
void tusb_dwc2_dcd_int_handler(uint8_t rhport);
bool tusb_dwc2_dcd_edpt_iso_alloc(uint8_t rhport, uint8_t ep_addr, uint16_t largest_packet_size);
bool tusb_dwc2_dcd_edpt_iso_activate(uint8_t rhport, tusb_desc_endpoint_t const *desc_edpt);
static void usb_dwc2_transfer_done(uint8_t rhport, uint8_t ep_addr, uint32_t bytes, uint8_t result,
                                   bool in_isr);

#define dcd_set_address tusb_dwc2_dcd_set_address
#define dcd_edpt_open tusb_dwc2_dcd_edpt_open
#define dcd_edpt_close_all tusb_dwc2_dcd_edpt_close_all
#define dcd_edpt_xfer tusb_dwc2_dcd_edpt_xfer
#define dcd_edpt_xfer_fifo tusb_dwc2_dcd_edpt_xfer_fifo
#define dcd_edpt_stall tusb_dwc2_dcd_edpt_stall
#define dcd_edpt_clear_stall tusb_dwc2_dcd_edpt_clear_stall
#define dcd_int_handler tusb_dwc2_dcd_int_handler
#define dcd_edpt_iso_alloc tusb_dwc2_dcd_edpt_iso_alloc
#define dcd_edpt_iso_activate tusb_dwc2_dcd_edpt_iso_activate
#define dcd_event_xfer_complete usb_dwc2_transfer_done
#include "portable/synopsys/dwc2/dcd_dwc2.c"
#undef dcd_set_address
#undef dcd_edpt_open
#undef dcd_edpt_close_all
#undef dcd_edpt_xfer
#undef dcd_edpt_xfer_fifo
#undef dcd_edpt_stall
#undef dcd_edpt_clear_stall
#undef dcd_int_handler
#undef dcd_edpt_iso_alloc
#undef dcd_edpt_iso_activate
#undef dcd_event_xfer_complete

typedef struct Dwc2InEpState {
    bool active;
    uint8_t rhport;
    uint8_t ep_addr;
    uint8_t *buffer;
    tu_fifo_t *ff;
    uint16_t ff_rd_idx;
    uint16_t remaining;
    uint16_t unpushed;
    uint16_t total_len;
    uint16_t max_size;
    uint16_t armed_pkts;
    uint16_t chunk;
} Dwc2InEpState;

typedef struct Dwc2OutEpState {
    bool active;
    uint8_t *buffer;
    tu_fifo_t *ff;
    uint16_t remaining;
    uint16_t chunk;
    uint16_t done;
} Dwc2OutEpState;

typedef struct Dwc2IsoInState {
    bool armed;
    bool odd;
    uint8_t epnum;
    uint8_t *buffer;
    uint16_t length;
    uint16_t armed_frame;
} Dwc2IsoInState;

enum {
    DWC2_GRSTCTL_INTKNQFLSH = 1u << 3,
    DWC2_PREEMPT_POLL_LIMIT = 100000u,
    DWC2_PERIODIC_FIFO = 1u,
    DWC2_ISO_IN_ONE_TRANSACTION = 1u << 29,
    DWC2_ONE_PACKET = 1u << 19,
    DWC2_HIGH_SPEED_FRAME_MASK = 0x3FFFu,
    DWC2_FULL_SPEED_FRAME_MASK = 0x7FFu,
    DWC2_HIGH_SPEED_STUCK_FRAMES = 2000u,
    DWC2_FULL_SPEED_STUCK_FRAMES = 250u,
    DWC2_ODD_FRAME = 1u << 8,
    DWC2_EP_INT_ALL = 0xFFFFu
};

static Dwc2InEpState ep_in_state[DWC2_EP_MAX];
static Dwc2OutEpState ep_out_state[DWC2_EP_MAX];
static int8_t shared_tx_owner = -1;
static uint16_t cancelled_in_eps = 0u;
static uint8_t shared_rr_next = 1u;
static uint16_t iso_out_received = 0u;
static Dwc2IsoInState iso_in;
static UsbDwc2Counters counters;

void usb_dwc2_clear_counters(void)
{
    counters = (UsbDwc2Counters){0};
}

UsbDwc2Counters usb_dwc2_counters(void)
{
    return counters;
}

static uint16_t dwc2_frame(dwc2_regs_t *dwc2)
{
    return (uint16_t)((dwc2->dsts & DSTS_FNSOF) >> DSTS_FNSOF_Pos);
}

uint16_t usb_dwc2_frame(void)
{
    return dwc2_frame(DWC2_REG(0));
}

static bool dwc2_wait_set(volatile uint32_t *reg, uint32_t bits)
{
    for (uint32_t i = 0u; i < DWC2_PREEMPT_POLL_LIMIT; i++) {
        if ((*reg & bits) != 0u) {
            return true;
        }
    }
    return false;
}

static void dwc2_wait_clear(volatile uint32_t *reg, uint32_t bits)
{
    for (uint32_t i = 0u; i < DWC2_PREEMPT_POLL_LIMIT && (*reg & bits) != 0u; i++) {
    }
}

static bool dwc2_is_iso(uint32_t ctl)
{
    return CFG_TUD_AUDIO &&
           ((ctl & DIEPCTL_EPTYP_Msk) >> DIEPCTL_EPTYP_Pos) == DEPCTL_EPTYPE_ISOCHRONOUS;
}

static void dwc2_iso_in_arm(dwc2_regs_t *dwc2)
{
    dwc2_dep_t *epin = &dwc2->epin[iso_in.epnum];
    uint32_t ctl = epin->diepctl & ~(DIEPCTL_SD0PID_SEVNFRM | DIEPCTL_SODDFRM);
    uint32_t parity = iso_in.odd ? DIEPCTL_SODDFRM : DIEPCTL_SD0PID_SEVNFRM;
    epin->dieptsiz = DWC2_ISO_IN_ONE_TRANSACTION | DWC2_ONE_PACKET | iso_in.length;
    epin->diepctl = ctl | parity | DIEPCTL_EPENA | DIEPCTL_CNAK;
    tu_hwfifo_write(dwc2->fifo[iso_in.epnum], iso_in.buffer, iso_in.length, NULL);
    iso_in.armed = true;
    iso_in.armed_frame = dwc2_frame(dwc2);
}

static void dwc2_iso_in_withdraw(dwc2_regs_t *dwc2, uint8_t epnum)
{
    dwc2_dep_t *epin = &dwc2->epin[epnum];
    if ((epin->diepctl & DIEPCTL_EPENA) != 0u) {
        epin->diepint = DIEPINT_INEPNE;
        epin->diepctl |= DIEPCTL_SNAK;
        (void)dwc2_wait_set(&epin->diepint, DIEPINT_INEPNE);
        epin->diepint = DIEPINT_EPDISD;
        epin->diepctl |= DIEPCTL_EPDIS | DIEPCTL_SNAK;
        (void)dwc2_wait_set(&epin->diepint, DIEPINT_EPDISD);
    }
    dwc2->grstctl = GRSTCTL_TXFFLSH | (DWC2_PERIODIC_FIFO << GRSTCTL_TXFNUM_Pos);
    dwc2_wait_clear(&dwc2->grstctl, GRSTCTL_TXFFLSH);
    epin->diepint = DWC2_EP_INT_ALL;
    iso_in.armed = false;
}

static bool dwc2_iso_in_queue(uint8_t rhport, uint8_t epnum, uint8_t *buffer, uint16_t total_bytes,
                              bool is_isr)
{
    dwc2_regs_t *dwc2 = DWC2_REG(rhport);
    xfer_ctl_t *xfer = XFER_CTL_BASE(epnum, TUSB_DIR_IN);
    if (xfer->max_size == 0u || total_bytes > xfer->max_size) {
        return false;
    }
    usbd_spin_lock(is_isr);
    xfer->buffer = buffer;
    xfer->ff = NULL;
    xfer->total_len = total_bytes;
    if ((dwc2->epin[epnum].diepctl & DIEPCTL_EPENA) != 0u) {
        dwc2_iso_in_withdraw(dwc2, epnum);
    }
    iso_in.epnum = epnum;
    iso_in.buffer = buffer;
    iso_in.length = total_bytes;
    dwc2_iso_in_arm(dwc2);
    usbd_spin_unlock(is_isr);
    return true;
}

static void dwc2_iso_in_check(dwc2_regs_t *dwc2)
{
    if (!iso_in.armed || (dwc2->epin[iso_in.epnum].diepctl & DIEPCTL_EPENA) == 0u) {
        return;
    }
    bool high_speed = ((dwc2->dsts & DSTS_ENUMSPD_Msk) >> DSTS_ENUMSPD_Pos) == DCFG_SPEED_HIGH;
    uint16_t mask = high_speed ? DWC2_HIGH_SPEED_FRAME_MASK : DWC2_FULL_SPEED_FRAME_MASK;
    uint16_t stuck = high_speed ? DWC2_HIGH_SPEED_STUCK_FRAMES : DWC2_FULL_SPEED_STUCK_FRAMES;
    if (((uint16_t)(dwc2_frame(dwc2) - iso_in.armed_frame) & mask) < stuck) {
        return;
    }
    dwc2_iso_in_withdraw(dwc2, iso_in.epnum);
    iso_in.odd = !iso_in.odd;
    counters.feedback_retries++;
    dwc2_iso_in_arm(dwc2);
}

static void dwc2_iso_out_slip(dwc2_regs_t *dwc2)
{
    bool odd_now = (dwc2->dsts & DWC2_ODD_FRAME) != 0u;
    uint32_t next = odd_now ? DOEPCTL_SD0PID_SEVNFRM : DOEPCTL_SODDFRM;
    for (uint8_t ep = 1u; ep < DWC2_EP_MAX; ep++) {
        dwc2_dep_t *epout = &dwc2->epout[ep];
        uint32_t ctl = epout->doepctl;
        bool armed_for_now = ((ctl & DIEPCTL_EONUM_DPID) != 0u) == odd_now;
        if ((ctl & DOEPCTL_EPENA) != 0u && dwc2_is_iso(ctl) && armed_for_now) {
            epout->doepctl = ctl | next;
        }
    }
    dwc2->gintsts = GINTSTS_PXFR_INCOMPISOOUT;
    counters.wrong_slots++;
}

static void dwc2_disable_out(uint8_t rhport, dwc2_dep_t *epout)
{
    dwc2_regs_t *dwc2 = DWC2_REG(rhport);
    dwc2->dctl |= DCTL_SGONAK;
    for (uint32_t i = 0u; i < DWC2_PREEMPT_POLL_LIMIT && (dwc2->gintsts & GINTSTS_BOUTNAKEFF) == 0u;
         i++) {
        if ((dwc2->gintsts & GINTSTS_RXFLVL) != 0u) {
            handle_rxflvl_irq(rhport);
        }
    }
    epout->doepint = DOEPINT_EPDISD;
    epout->doepctl |= DOEPCTL_EPDIS | DOEPCTL_SNAK;
    (void)dwc2_wait_set(&epout->doepint, DOEPINT_EPDISD);
    dwc2->dctl |= DCTL_CGONAK;
}

static void dwc2_iso_out_stop(uint8_t rhport, uint8_t epnum)
{
    dwc2_dep_t *epout = &DWC2_REG(rhport)->epout[epnum];
    if ((epout->doepctl & DOEPCTL_EPENA) != 0u) {
        dwc2_disable_out(rhport, epout);
        epout->doepint = DWC2_EP_INT_ALL;
    }
}

void usb_dwc2_stop_iso(void)
{
    dwc2_regs_t *dwc2 = DWC2_REG(0);
    usbd_spin_lock(false);
    if (iso_in.epnum != 0u) {
        dwc2_iso_in_withdraw(dwc2, iso_in.epnum);
    }
    for (uint8_t ep = 1u; ep < DWC2_EP_MAX; ep++) {
        if (dwc2_is_iso(dwc2->epout[ep].doepctl)) {
            dwc2_iso_out_stop(0, ep);
            ep_out_state[ep].active = false;
            iso_out_received &= (uint16_t)~(1u << ep);
        }
    }
    usbd_spin_unlock(false);
}

static bool dwc2_has_dedicated_fifos(dwc2_regs_t *dwc2)
{
    return (dwc2->ghwcfg4 & (1u << 25)) != 0u;
}

static uint16_t dwc2_transfer_limit(dwc2_regs_t *dwc2, uint16_t packet)
{
    uint32_t config = dwc2->ghwcfg3;
    uint32_t bytes = (1u << (11u + (config & 0xFu))) - 1u;
    uint32_t packets = (1u << (4u + ((config >> 4) & 0x7u))) - 1u;
    if (bytes > 0xFFFFu) {
        bytes = 0xFFFFu;
    }
    uint32_t fit = bytes / packet;
    if (fit > packets) {
        fit = packets;
    }
    return (uint16_t)(fit * packet);
}

static bool dwc2_has_nptx_space(dwc2_regs_t *dwc2, uint16_t words)
{
    for (uint32_t i = 0u; i < 64u; i++) {
        uint32_t st = dwc2->gnptxsts;
        if (((st & 0x00FF0000u) != 0u) && ((st & 0xFFFFu) >= words)) {
            return true;
        }
        __asm__ volatile("nop");
    }
    return false;
}

static void dwc2_push_tx_fifo(dwc2_regs_t *dwc2, uint8_t epnum)
{
    if (epnum >= DWC2_EP_MAX || ep_in_state[epnum].unpushed == 0u) {
        return;
    }
    dwc2_dep_t *epin = &dwc2->epin[epnum];
    Dwc2InEpState *ep_st = &ep_in_state[epnum];
    if ((epin->diepctl & DIEPCTL_EPENA) == 0u) {
        ep_st->unpushed = 0u;
        return;
    }
    xfer_ctl_t *xfer = XFER_CTL_BASE(epnum, TUSB_DIR_IN);
    if (xfer->buffer == NULL && ep_st->ff == NULL) {
        ep_st->unpushed = 0u;
        return;
    }
    if (dwc2_has_dedicated_fifos(dwc2)) {
        ep_st->unpushed = 0u;
        return;
    }

    while (ep_st->unpushed > 0u) {
        uint16_t xact_bytes = tu_min16(ep_st->unpushed, xfer->max_size);
        uint16_t words = (uint16_t)((xact_bytes + 3u) / 4u);
        if (!dwc2_has_nptx_space(dwc2, words)) {
            break;
        }
        volatile uint32_t *tx_fifo = dwc2->fifo[epnum];
        if (ep_st->ff != NULL) {
            const tu_hwfifo_access_t access = {.data_stride = CFG_TUSB_FIFO_HWFIFO_DATA_STRIDE,
                                               .param = 0u};
            uint16_t pushed =
                tu_fifo_peek_n_access_mode(ep_st->ff, (void *)(uintptr_t)tx_fifo, xact_bytes,
                                           ep_st->ff->wr_idx, ep_st->ff_rd_idx, &access);
            if (pushed == 0u) {
                ep_st->unpushed = 0u;
                break;
            }
            uint32_t span = 2u * (uint32_t)ep_st->ff->depth;
            uint32_t next_idx = (uint32_t)ep_st->ff_rd_idx + pushed;
            if (next_idx >= span) {
                next_idx -= span;
            }
            ep_st->ff_rd_idx = (uint16_t)next_idx;
            ep_st->unpushed = (uint16_t)(ep_st->unpushed - pushed);
        } else {
            tu_hwfifo_write(tx_fifo, xfer->buffer, xact_bytes, NULL);
            xfer->buffer += xact_bytes;
            ep_st->unpushed = (uint16_t)(ep_st->unpushed - xact_bytes);
        }
    }
    dwc2->diepempmsk &= ~(1u << epnum);
    if (ep_st->unpushed == 0u) {
        dwc2->gintmsk &= ~GINTMSK_NPTXFEM;
    } else {
        dwc2->gintmsk |= GINTMSK_NPTXFEM;
    }
}

static void dwc2_arm_ep0_setup(dwc2_regs_t *dwc2)
{
    dwc2_dep_t *epout0 = &dwc2->epout[0];
    if ((epout0->doepctl & DOEPCTL_EPENA) == 0u) {
        epout0->doeptsiz =
            (3u << DOEPTSIZ_STUPCNT_Pos) | (1u << DOEPTSIZ_PKTCNT_Pos) | CFG_TUD_ENDPOINT0_SIZE;
        epout0->doepctl |= DOEPCTL_EPENA | DOEPCTL_SNAK;
    }
}

static void dwc2_shared_configure_fifo(dwc2_regs_t *dwc2, bool flush_rx)
{
    dwc2->gahbcfg |= GAHBCFG_TX_FIFO_EPMTY_LVL;
    dfifo_flush_tx(dwc2, 0x10u);
    if (flush_rx) {
        dfifo_flush_rx(dwc2);
    }
    dwc2->grstctl = DWC2_GRSTCTL_INTKNQFLSH;
    dwc2->gintmsk &= ~GINTMSK_NPTXFEM;
    dwc2->dctl |= DCTL_CGINAK | DCTL_CGONAK;
    dwc2->diepmsk |= DIEPMSK_INEPNMM;
}

static void dwc2_shared_reset_state(void)
{
    shared_tx_owner = -1;
    shared_rr_next = 1u;
    cancelled_in_eps = 0u;
    iso_in = (Dwc2IsoInState){.armed = false};
    iso_out_received = 0u;
    for (uint8_t i = 0u; i < DWC2_EP_MAX; i++) {
        ep_in_state[i].active = false;
        ep_in_state[i].ff = NULL;
        ep_in_state[i].remaining = 0u;
        ep_in_state[i].unpushed = 0u;
        ep_out_state[i].active = false;
    }
}

static bool dwc2_next_in_chunk(dwc2_regs_t *dwc2, uint8_t epnum)
{
    Dwc2InEpState *ep_st = &ep_in_state[epnum];
    if (!ep_st->active || ep_st->remaining <= ep_st->chunk) {
        return false;
    }
    if (ep_st->ff != NULL) {
        (void)tu_fifo_discard_n(ep_st->ff, ep_st->chunk);
    } else {
        ep_st->buffer += ep_st->chunk;
    }
    ep_st->remaining = (uint16_t)(ep_st->remaining - ep_st->chunk);
    ep_st->unpushed = 0u;
    if (shared_tx_owner == (int8_t)epnum) {
        shared_tx_owner = -1;
        dwc2->gintmsk &= ~GINTMSK_NPTXFEM;
    }
    return true;
}

static bool dwc2_finish_chunk(dwc2_regs_t *dwc2, uint8_t epnum)
{
    if (!dwc2_next_in_chunk(dwc2, epnum)) {
        return false;
    }
    dwc2->epin[epnum].diepint = DIEPINT_XFRC;
    return true;
}

static void dwc2_shared_preempt_owner(dwc2_regs_t *dwc2, bool keep_active)
{
    if (shared_tx_owner < 0 || shared_tx_owner >= (int8_t)DWC2_EP_MAX) {
        shared_tx_owner = -1;
        dwc2->gintmsk &= ~GINTMSK_NPTXFEM;
        return;
    }
    uint8_t owner = (uint8_t)shared_tx_owner;
    dwc2_dep_t *epin = &dwc2->epin[owner];
    Dwc2InEpState *ep_st = &ep_in_state[owner];

    dwc2->dctl |= DCTL_SGINAK;
    for (uint32_t i = 0u; i < DWC2_PREEMPT_POLL_LIMIT; i++) {
        if ((dwc2->gintsts & GINTSTS_GINAKEFF) != 0u) {
            break;
        }
        __asm__ volatile("nop");
    }

    if ((epin->diepctl & DIEPCTL_EPENA) != 0u) {
        epin->diepint = DIEPINT_INEPNE;
        epin->diepctl |= DIEPCTL_SNAK;
        for (uint32_t i = 0u; i < DWC2_PREEMPT_POLL_LIMIT; i++) {
            if ((epin->diepint & DIEPINT_INEPNE) != 0u || (epin->diepctl & DIEPCTL_EPENA) == 0u) {
                break;
            }
            __asm__ volatile("nop");
        }
    }

    if ((epin->diepctl & DIEPCTL_EPENA) != 0u) {
        epin->diepint = DIEPINT_EPDISD;
        epin->diepctl |= DIEPCTL_SNAK | DIEPCTL_EPDIS;
        for (uint32_t i = 0u; i < DWC2_PREEMPT_POLL_LIMIT; i++) {
            if ((epin->diepint & DIEPINT_EPDISD) != 0u || (epin->diepctl & DIEPCTL_EPENA) == 0u) {
                break;
            }
            __asm__ volatile("nop");
        }

        dwc2_ep_tsize_t tsiz = {.value = epin->tsiz};
        uint16_t rem_pkts = (uint16_t)tsiz.packet_count;
        if (keep_active && ep_st->active && rem_pkts > 0u) {
            uint16_t acked_pkts =
                (rem_pkts < ep_st->armed_pkts) ? (uint16_t)(ep_st->armed_pkts - rem_pkts) : 0u;
            uint32_t acked_bytes = (uint32_t)acked_pkts * (uint32_t)ep_st->max_size;
            if (acked_bytes > ep_st->remaining) {
                acked_bytes = ep_st->remaining;
            }
            if (ep_st->ff != NULL && acked_bytes > 0u) {
                (void)tu_fifo_discard_n(ep_st->ff, (uint16_t)acked_bytes);
            } else if (ep_st->buffer != NULL) {
                ep_st->buffer += acked_bytes;
            }
            ep_st->remaining = (uint16_t)(ep_st->remaining - acked_bytes);
        } else if (!keep_active || !dwc2_finish_chunk(dwc2, owner)) {
            if (rem_pkts == 0u && ep_st->ff != NULL && ep_st->remaining > 0u) {
                (void)tu_fifo_discard_n(ep_st->ff, ep_st->remaining);
            }
            ep_st->active = false;
            ep_st->ff = NULL;
            ep_st->remaining = 0u;
        }
    } else if (!keep_active || !dwc2_finish_chunk(dwc2, owner)) {
        if (ep_st->ff != NULL && ep_st->remaining > 0u) {
            (void)tu_fifo_discard_n(ep_st->ff, ep_st->remaining);
        }
        ep_st->active = false;
        ep_st->ff = NULL;
        ep_st->remaining = 0u;
    }
    epin->diepint = DIEPINT_EPDISD | DIEPINT_INEPNE;

    dfifo_flush_tx(dwc2, 0x10u);
    dwc2->grstctl = DWC2_GRSTCTL_INTKNQFLSH;
    dwc2->dctl |= DCTL_CGINAK;
    dwc2->diepempmsk &= ~(1u << owner);
    dwc2->gintmsk &= ~GINTMSK_NPTXFEM;
    ep_st->unpushed = 0u;
    shared_tx_owner = -1;
}

static bool dwc2_shared_arm_ep(dwc2_regs_t *dwc2, uint8_t epnum)
{
    if (epnum >= DWC2_EP_MAX || !ep_in_state[epnum].active) {
        return false;
    }
    Dwc2InEpState *ep_st = &ep_in_state[epnum];
    uint16_t length = ep_st->remaining;
    uint16_t pkts = 1u;
    if (epnum > 0u && ep_st->remaining > 0u && ep_st->max_size > 0u) {
        length = tu_min16(length, dwc2_transfer_limit(dwc2, ep_st->max_size));
        pkts = (uint16_t)((length + ep_st->max_size - 1u) / ep_st->max_size);
    }
    ep_st->chunk = length;
    ep_st->armed_pkts = pkts;
    ep_st->unpushed = (epnum == 0u) ? tu_min16(ep_st->remaining, CFG_TUD_ENDPOINT0_SIZE) : length;
    ep_st->ff_rd_idx = (ep_st->ff != NULL) ? ep_st->ff->rd_idx : 0u;

    bool armed;
    if (ep_st->ff != NULL) {
        armed =
            tusb_dwc2_dcd_edpt_xfer_fifo(ep_st->rhport, ep_st->ep_addr, ep_st->ff, length, true);
    } else {
        armed = tusb_dwc2_dcd_edpt_xfer(ep_st->rhport, ep_st->ep_addr, ep_st->buffer, length, true);
    }
    if (!armed) {
        ep_st->active = false;
        ep_st->ff = NULL;
        ep_st->remaining = 0u;
        ep_st->unpushed = 0u;
        return false;
    }
    XFER_CTL_BASE(epnum, TUSB_DIR_IN)->total_len = ep_st->total_len;
    dwc2->diepempmsk &= ~(1u << epnum);
    shared_tx_owner = (int8_t)epnum;
    if (ep_st->unpushed > 0u) {
        dwc2_push_tx_fifo(dwc2, epnum);
    }
    return true;
}

static void dwc2_shared_schedule_next(dwc2_regs_t *dwc2)
{
    if (shared_tx_owner >= 0) {
        return;
    }
    if (ep_in_state[0].active) {
        (void)dwc2_shared_arm_ep(dwc2, 0u);
        return;
    }
    for (uint8_t n = 0u; n < (DWC2_EP_MAX - 1u); n++) {
        uint8_t ep = (uint8_t)(1u + ((shared_rr_next - 1u + n) % (DWC2_EP_MAX - 1u)));
        if (ep_in_state[ep].active) {
            shared_rr_next = (uint8_t)(1u + (ep % (DWC2_EP_MAX - 1u)));
            (void)dwc2_shared_arm_ep(dwc2, ep);
            return;
        }
    }
}

static bool dwc2_shared_queue_in(uint8_t rhport, uint8_t ep_addr, uint8_t *buffer, tu_fifo_t *ff,
                                 uint16_t total_bytes, bool is_isr)
{
    dwc2_regs_t *dwc2 = DWC2_REG(rhport);
    uint8_t epnum = tu_edpt_number(ep_addr);
    usbd_spin_lock(is_isr);
    xfer_ctl_t *xfer = XFER_CTL_BASE(epnum, TUSB_DIR_IN);
    if (xfer->max_size == 0u) {
        usbd_spin_unlock(is_isr);
        return false;
    }
    if (shared_tx_owner == (int8_t)epnum) {
        dwc2_shared_preempt_owner(dwc2, false);
    }
    ep_in_state[epnum] = (Dwc2InEpState){.active = true,
                                         .rhport = rhport,
                                         .ep_addr = ep_addr,
                                         .buffer = buffer,
                                         .ff = ff,
                                         .ff_rd_idx = (ff != NULL) ? ff->rd_idx : 0u,
                                         .remaining = total_bytes,
                                         .unpushed = 0u,
                                         .total_len = total_bytes,
                                         .max_size = xfer->max_size,
                                         .armed_pkts = 0u,
                                         .chunk = 0u};
    bool ret = true;
    if (shared_tx_owner < 0) {
        ret = dwc2_shared_arm_ep(dwc2, epnum);
    } else if (epnum == 0u) {
        dwc2_shared_preempt_owner(dwc2, true);
        ret = dwc2_shared_arm_ep(dwc2, 0u);
    }
    usbd_spin_unlock(is_isr);
    return ret;
}

void dcd_set_address(uint8_t rhport, uint8_t dev_addr)
{
    dwc2_regs_t *dwc2 = DWC2_REG(rhport);
    dwc2->dcfg = (dwc2->dcfg & ~DCFG_DAD_Msk) | ((uint32_t)dev_addr << DCFG_DAD_Pos);
    (void)dcd_edpt_xfer(rhport, tu_edpt_addr(0u, TUSB_DIR_IN), NULL, 0u, false);
}

bool dcd_edpt_open(uint8_t rhport, tusb_desc_endpoint_t const *desc_edpt)
{
    dwc2_regs_t *dwc2 = DWC2_REG(rhport);
    uint8_t epnum = tu_edpt_number(desc_edpt->bEndpointAddress);
    uint8_t dir = tu_edpt_dir(desc_edpt->bEndpointAddress);

    if (!dwc2_has_dedicated_fifos(dwc2)) {
        usbd_spin_lock(false);
        if (shared_tx_owner >= 0) {
            bool keep = !(dir == TUSB_DIR_IN && shared_tx_owner == (int8_t)epnum);
            dwc2_shared_preempt_owner(dwc2, keep);
        }
        if (epnum != 0u && epnum < DWC2_EP_MAX) {
            dwc2->ep[dir == TUSB_DIR_IN ? 0 : 1][epnum].intr = DWC2_EP_INT_ALL;
        }
        bool ret = tusb_dwc2_dcd_edpt_open(rhport, desc_edpt);
        if (ret) {
            if (dir == TUSB_DIR_IN && epnum < DWC2_EP_MAX) {
                dwc2->epin[epnum].diepctl &= ~DIEPCTL_TXFNUM_Msk;
                ep_in_state[epnum].active = false;
                ep_in_state[epnum].ff = NULL;
                ep_in_state[epnum].remaining = 0u;
                ep_in_state[epnum].unpushed = 0u;
                cancelled_in_eps &= (uint16_t)(~(1u << epnum));
            }
            if (dir == TUSB_DIR_OUT && epnum < DWC2_EP_MAX) {
                ep_out_state[epnum].active = false;
            }
            dwc2_shared_configure_fifo(dwc2, dir == TUSB_DIR_OUT);
        }
        dwc2_shared_schedule_next(dwc2);
        usbd_spin_unlock(false);
        return ret;
    }

    if (!tusb_dwc2_dcd_edpt_open(rhport, desc_edpt)) {
        return false;
    }
    if (dir == TUSB_DIR_IN) {
        dfifo_flush_tx(dwc2, epnum);
    } else {
        dfifo_flush_rx(dwc2);
    }
    dwc2->dctl |= DCTL_CGINAK | DCTL_CGONAK;
    return true;
}

void dcd_edpt_close_all(uint8_t rhport)
{
    dwc2_regs_t *dwc2 = DWC2_REG(rhport);
    if (dwc2_has_dedicated_fifos(dwc2)) {
        tusb_dwc2_dcd_edpt_close_all(rhport);
        return;
    }

    const uint8_t ep_count = _dwc2_controller[rhport].ep_count;
    usbd_spin_lock(false);
    if (shared_tx_owner >= 0) {
        dwc2_shared_preempt_owner(dwc2, shared_tx_owner == 0);
    }
    for (uint8_t ep = 1u; ep < DWC2_EP_MAX; ep++) {
        ep_in_state[ep].active = false;
        ep_in_state[ep].ff = NULL;
        ep_in_state[ep].remaining = 0u;
        ep_in_state[ep].unpushed = 0u;
        ep_out_state[ep].active = false;
    }
    cancelled_in_eps = 0u;
    iso_in.armed = false;
    iso_out_received = 0u;
    _dcd_data.allocated_epin_count = 0u;
    _dcd_data.dfifo_top = (uint16_t)(_dwc2_controller[rhport].otg_dfifo_depth -
                                     tu_div_ceil(CFG_TUD_ENDPOINT0_SIZE, 4u));
    dwc2->daintmsk = (1u << DAINTMSK_OEPM_Pos) | (1u << DAINTMSK_IEPM_Pos);
    for (uint8_t n = 1u; n < ep_count; n++) {
        for (uint8_t d = 0u; d < 2u; d++) {
            dwc2_dep_t *dep = &dwc2->ep[d][n];
            if (edpt_is_enabled(dep) && d == 1u) {
                dwc2_disable_out(rhport, dep);
            } else if (edpt_is_enabled(dep)) {
                dep->ctl |= EPCTL_SNAK | EPCTL_EPDIS;
            }
            if (!edpt_is_enabled(dep)) {
                dep->ctl &= ~EPCTL_USBAEP;
            }
            dep->intr = DWC2_EP_INT_ALL;
            xfer_status[n][1u - d].max_size = 0u;
        }
    }
    dwc2_shared_configure_fifo(dwc2, true);
    dwc2_shared_schedule_next(dwc2);
    usbd_spin_unlock(false);
}

static void dwc2_shared_cancel_in_ep(dwc2_regs_t *dwc2, uint8_t epnum)
{
    bool was_active = epnum != 0u && ep_in_state[epnum].active;
    if (shared_tx_owner == (int8_t)epnum) {
        dwc2_shared_preempt_owner(dwc2, false);
    } else {
        ep_in_state[epnum].active = false;
        ep_in_state[epnum].ff = NULL;
        ep_in_state[epnum].remaining = 0u;
        ep_in_state[epnum].unpushed = 0u;
    }
    if (was_active && (dwc2->epin[epnum].diepint & DIEPINT_XFRC) == 0u) {
        cancelled_in_eps |= (uint16_t)(1u << epnum);
    }
}

void dcd_edpt_stall(uint8_t rhport, uint8_t ep_addr)
{
    dwc2_regs_t *dwc2 = DWC2_REG(rhport);
    if (!dwc2_has_dedicated_fifos(dwc2) && tu_edpt_dir(ep_addr) == TUSB_DIR_IN) {
        uint8_t epnum = tu_edpt_number(ep_addr);
        if (epnum >= DWC2_EP_MAX) {
            return;
        }
        dwc2_dep_t *dep = &dwc2->epin[epnum];
        usbd_spin_lock(false);
        dwc2_shared_cancel_in_ep(dwc2, epnum);
        dep->diepctl |= DIEPCTL_SNAK | DIEPCTL_STALL;
        dwc2_shared_schedule_next(dwc2);
        usbd_spin_unlock(false);
        return;
    }
    tusb_dwc2_dcd_edpt_stall(rhport, ep_addr);
}

#ifdef RIPPL_USB_CHANNEL_ONLY
static bool dwc2_cancel_out(uint8_t rhport, uint8_t epnum)
{
    if (epnum == 0u || epnum >= DWC2_EP_MAX) {
        return false;
    }
    usbd_spin_lock(false);
    bool waiting = ep_out_state[epnum].active;
    if (waiting) {
        dwc2_dep_t *epout = &DWC2_REG(rhport)->epout[epnum];
        dwc2_disable_out(rhport, epout);
        epout->doepint = DWC2_EP_INT_ALL;
        ep_out_state[epnum].active = false;
    }
    usbd_spin_unlock(false);
    return waiting;
}
#endif

void dcd_edpt_clear_stall(uint8_t rhport, uint8_t ep_addr)
{
    dwc2_regs_t *dwc2 = DWC2_REG(rhport);
    if (!dwc2_has_dedicated_fifos(dwc2) && tu_edpt_dir(ep_addr) == TUSB_DIR_IN) {
        uint8_t epnum = tu_edpt_number(ep_addr);
        if (epnum >= DWC2_EP_MAX) {
            return;
        }
        usbd_spin_lock(false);
        dwc2_shared_cancel_in_ep(dwc2, epnum);
        tusb_dwc2_dcd_edpt_clear_stall(rhport, ep_addr);
        dwc2_shared_schedule_next(dwc2);
        uint16_t bit = (uint16_t)(1u << epnum);
        bool report = (cancelled_in_eps & bit) != 0u;
        cancelled_in_eps &= (uint16_t)~bit;
        usbd_spin_unlock(false);
        if (report) {
            dcd_event_xfer_complete(rhport, ep_addr, 0u, XFER_RESULT_FAILED, false);
        }
        return;
    }
#ifdef RIPPL_USB_CHANNEL_ONLY
    if (dwc2_cancel_out(rhport, tu_edpt_number(ep_addr))) {
        dcd_event_xfer_complete(rhport, ep_addr, 0u, XFER_RESULT_FAILED, false);
    }
#endif
    tusb_dwc2_dcd_edpt_clear_stall(rhport, ep_addr);
}

static bool dwc2_arm_out(uint8_t rhport, uint8_t ep_addr, bool is_isr)
{
    uint8_t epnum = tu_edpt_number(ep_addr);
    Dwc2OutEpState *st = &ep_out_state[epnum];
    uint16_t packet = XFER_CTL_BASE(epnum, TUSB_DIR_OUT)->max_size;
    uint16_t length = st->remaining;
    if (packet > 0u && length > 0u) {
        length = tu_min16(length, dwc2_transfer_limit(DWC2_REG(rhport), packet));
    }
    st->chunk = length;
    if (st->ff != NULL) {
        return tusb_dwc2_dcd_edpt_xfer_fifo(rhport, ep_addr, st->ff, length, is_isr);
    }
    return tusb_dwc2_dcd_edpt_xfer(rhport, ep_addr, st->buffer, length, is_isr);
}

static bool dwc2_queue_out(uint8_t rhport, uint8_t ep_addr, uint8_t *buffer, tu_fifo_t *ff,
                           uint16_t total_bytes, bool is_isr)
{
    uint8_t epnum = tu_edpt_number(ep_addr);
    dwc2_dep_t *epout = &DWC2_REG(rhport)->epout[epnum];
    uint16_t bit = (uint16_t)(1u << epnum);
    bool follow = (iso_out_received & bit) != 0u && dwc2_is_iso(epout->doepctl);
    bool last_odd = (epout->doepctl & DIEPCTL_EONUM_DPID) != 0u;
    iso_out_received &= (uint16_t)~bit;
    ep_out_state[epnum] = (Dwc2OutEpState){
        .active = true, .buffer = buffer, .ff = ff, .remaining = total_bytes, .done = 0u};
    bool armed = dwc2_arm_out(rhport, ep_addr, is_isr);
    if (!armed) {
        ep_out_state[epnum].active = false;
    } else if (follow) {
        epout->doepctl |= last_odd ? DOEPCTL_SD0PID_SEVNFRM : DOEPCTL_SODDFRM;
    }
    return armed;
}

static bool dwc2_next_out_chunk(uint8_t rhport, uint8_t epnum, uint32_t *bytes)
{
    Dwc2OutEpState *st = &ep_out_state[epnum];
    if (!st->active) {
        return false;
    }
    st->done = (uint16_t)(st->done + *bytes);
    if (*bytes == st->chunk && st->remaining > st->chunk) {
        st->remaining = (uint16_t)(st->remaining - st->chunk);
        if (st->buffer != NULL) {
            st->buffer += st->chunk;
        }
        if (dwc2_arm_out(rhport, epnum, true)) {
            return true;
        }
    }
    st->active = false;
    *bytes = st->done;
    return false;
}

static void usb_dwc2_transfer_done(uint8_t rhport, uint8_t ep_addr, uint32_t bytes, uint8_t result,
                                   bool in_isr)
{
    uint8_t epnum = tu_edpt_number(ep_addr);
    if (result == XFER_RESULT_SUCCESS && epnum > 0u && epnum < DWC2_EP_MAX) {
        if (tu_edpt_dir(ep_addr) == TUSB_DIR_IN) {
            if (!dwc2_has_dedicated_fifos(DWC2_REG(rhport)) &&
                dwc2_next_in_chunk(DWC2_REG(rhport), epnum)) {
                return;
            }
        } else if (dwc2_next_out_chunk(rhport, epnum, &bytes)) {
            return;
        } else if (dwc2_is_iso(DWC2_REG(rhport)->epout[epnum].doepctl)) {
            iso_out_received |= (uint16_t)(1u << epnum);
        }
    }
    dcd_event_xfer_complete(rhport, ep_addr, bytes, result, in_isr);
}

bool dcd_edpt_xfer(uint8_t rhport, uint8_t ep_addr, uint8_t *buffer, uint16_t total_bytes,
                   bool is_isr)
{
    dwc2_regs_t *dwc2 = DWC2_REG(rhport);
    uint8_t epnum = tu_edpt_number(ep_addr);
    bool is_in = tu_edpt_dir(ep_addr) == TUSB_DIR_IN;

    if (is_in && epnum > 0u && epnum < DWC2_EP_MAX && !dwc2_has_dedicated_fifos(dwc2) &&
        dwc2_is_iso(dwc2->epin[epnum].diepctl)) {
        return dwc2_iso_in_queue(rhport, epnum, buffer, total_bytes, is_isr);
    }
    if (is_in && epnum < DWC2_EP_MAX && !dwc2_has_dedicated_fifos(dwc2)) {
        return dwc2_shared_queue_in(rhport, ep_addr, buffer, NULL, total_bytes, is_isr);
    }
    if (!is_in && epnum > 0u && epnum < DWC2_EP_MAX) {
        return dwc2_queue_out(rhport, ep_addr, buffer, NULL, total_bytes, is_isr);
    }

    return tusb_dwc2_dcd_edpt_xfer(rhport, ep_addr, buffer, total_bytes, is_isr);
}

bool dcd_edpt_xfer_fifo(uint8_t rhport, uint8_t ep_addr, tu_fifo_t *ff, uint16_t total_bytes,
                        bool is_isr)
{
    dwc2_regs_t *dwc2 = DWC2_REG(rhport);
    uint8_t epnum = tu_edpt_number(ep_addr);
    bool is_in = tu_edpt_dir(ep_addr) == TUSB_DIR_IN;

    if (is_in && epnum < DWC2_EP_MAX && !dwc2_has_dedicated_fifos(dwc2)) {
        return dwc2_shared_queue_in(rhport, ep_addr, NULL, ff, total_bytes, is_isr);
    }
    if (!is_in && epnum > 0u && epnum < DWC2_EP_MAX) {
        return dwc2_queue_out(rhport, ep_addr, NULL, ff, total_bytes, is_isr);
    }

    return tusb_dwc2_dcd_edpt_xfer_fifo(rhport, ep_addr, ff, total_bytes, is_isr);
}

bool dcd_edpt_iso_alloc(uint8_t rhport, uint8_t ep_addr, uint16_t largest_packet_size)
{
    if (dwc2_has_dedicated_fifos(DWC2_REG(rhport))) {
        return tusb_dwc2_dcd_edpt_iso_alloc(rhport, ep_addr, largest_packet_size);
    }
    return tu_edpt_number(ep_addr) < DWC2_EP_MAX;
}

bool dcd_edpt_iso_activate(uint8_t rhport, tusb_desc_endpoint_t const *desc_edpt)
{
    dwc2_regs_t *dwc2 = DWC2_REG(rhport);
    if (dwc2_has_dedicated_fifos(dwc2)) {
        return tusb_dwc2_dcd_edpt_iso_activate(rhport, desc_edpt);
    }
    uint8_t epnum = tu_edpt_number(desc_edpt->bEndpointAddress);
    bool is_in = tu_edpt_dir(desc_edpt->bEndpointAddress) == TUSB_DIR_IN;
    if (epnum == 0u || epnum >= DWC2_EP_MAX) {
        return false;
    }
    usbd_spin_lock(false);
    if (is_in) {
        dwc2_iso_in_withdraw(dwc2, epnum);
    } else {
        dwc2_iso_out_stop(rhport, epnum);
        ep_out_state[epnum].active = false;
        iso_out_received &= (uint16_t)~(1u << epnum);
    }
    edpt_activate(rhport, desc_edpt);
    if (is_in) {
        dwc2->epin[epnum].diepctl = (dwc2->epin[epnum].diepctl & ~DIEPCTL_TXFNUM_Msk) |
                                    (DWC2_PERIODIC_FIFO << DIEPCTL_TXFNUM_Pos);
    } else {
        dwc2->gintsts = GINTSTS_PXFR_INCOMPISOOUT;
        dwc2->gintmsk |= GINTMSK_PXFRM_IISOOXFRM;
    }
    usbd_spin_unlock(false);
    return true;
}

void dcd_int_handler(uint8_t rhport)
{
    dwc2_regs_t *dwc2 = DWC2_REG(rhport);
    bool dedicated = dwc2_has_dedicated_fifos(dwc2);
    uint32_t gintsts = dwc2->gintsts & dwc2->gintmsk;
    bool was_reset = (gintsts & GINTSTS_USBRST) != 0u;
    uint16_t prev_ep0_pending = _dcd_data.ep0_pending[TUSB_DIR_IN];
    int8_t mismatch_ep = -1;

    if (!dedicated && (gintsts & GINTSTS_PXFR_INCOMPISOOUT) != 0u) {
        dwc2_iso_out_slip(dwc2);
    }
    if (!dedicated && (gintsts & GINTSTS_IISOIXFR) != 0u) {
        dwc2->gintsts = GINTSTS_IISOIXFR;
        dwc2_iso_in_check(dwc2);
    }
    if (was_reset) {
        dwc2_shared_reset_state();
    } else if (!dedicated && (gintsts & GINTSTS_IEPINT) != 0u) {
        uint32_t daint = dwc2->daint;
        for (uint8_t ep = 0u; ep < DWC2_EP_MAX; ep++) {
            if ((daint & (1u << ep)) == 0u) {
                continue;
            }
            uint32_t diepint = dwc2->epin[ep].diepint;
            if ((diepint & DIEPINT_XFRC) != 0u) {
                ep_in_state[ep].unpushed = 0u;
                if (iso_in.armed && ep == iso_in.epnum) {
                    iso_in.armed = false;
                }
            }
            if ((diepint & DIEPINT_INEPNM) != 0u && ep_in_state[ep].active &&
                shared_tx_owner != (int8_t)ep && mismatch_ep < 0) {
                mismatch_ep = (int8_t)ep;
            }
        }
    }

    uint32_t missed_iso = dedicated ? 0u : dwc2->gintmsk & GINTMSK_IISOIXFRM;
    dwc2->gintmsk &= ~missed_iso;
    tusb_dwc2_dcd_int_handler(rhport);
    dwc2->gintmsk |= missed_iso;

    if (!dedicated) {
        bool reset_seen = was_reset || (dwc2->diepmsk & DIEPMSK_INEPNMM) == 0u;
        if (reset_seen) {
            if (!was_reset) {
                dwc2_shared_reset_state();
            }
            dwc2_shared_configure_fifo(dwc2, true);
        } else {
            if (_dcd_data.ep0_pending[TUSB_DIR_IN] < prev_ep0_pending &&
                (dwc2->epin[0].diepctl & DIEPCTL_EPENA) != 0u) {
                dwc2_ep_tsize_t tsiz = {.value = dwc2->epin[0].tsiz};
                ep_in_state[0].buffer = XFER_CTL_BASE(0u, TUSB_DIR_IN)->buffer;
                ep_in_state[0].remaining =
                    (uint16_t)(_dcd_data.ep0_pending[TUSB_DIR_IN] + (uint16_t)tsiz.xfer_size);
                ep_in_state[0].unpushed = (uint16_t)tsiz.xfer_size;
            }

            if (shared_tx_owner >= 0) {
                uint8_t owner = (uint8_t)shared_tx_owner;
                if ((dwc2->epin[owner].diepctl & DIEPCTL_EPENA) == 0u &&
                    (dwc2->epin[owner].diepint & DIEPINT_XFRC) == 0u) {
                    if (ep_in_state[owner].ff != NULL && ep_in_state[owner].remaining > 0u) {
                        (void)tu_fifo_discard_n(ep_in_state[owner].ff,
                                                ep_in_state[owner].remaining);
                    }
                    ep_in_state[owner].active = false;
                    ep_in_state[owner].ff = NULL;
                    ep_in_state[owner].remaining = 0u;
                    ep_in_state[owner].unpushed = 0u;
                    shared_tx_owner = -1;
                    dwc2->gintmsk &= ~GINTMSK_NPTXFEM;
                    if (owner == 0u) {
                        dwc2->grstctl = DWC2_GRSTCTL_INTKNQFLSH;
                    }
                }
            }

            if (mismatch_ep >= 0 && shared_tx_owner != 0 && ep_in_state[mismatch_ep].active &&
                shared_tx_owner != mismatch_ep) {
                dwc2_shared_preempt_owner(dwc2, true);
                (void)dwc2_shared_arm_ep(dwc2, (uint8_t)mismatch_ep);
            } else if (shared_tx_owner < 0) {
                dwc2_shared_schedule_next(dwc2);
            }

            if (shared_tx_owner >= 0) {
                dwc2_push_tx_fifo(dwc2, (uint8_t)shared_tx_owner);
            }
        }
    }

    dwc2_arm_ep0_setup(dwc2);
}
