#include <stdbool.h>
#include <stdint.h>

#include "emmc.h"
#include "hal/system.h"
#include "usb_session.h"

static UsbShared shared;

UsbShared *usb_session_shared(void)
{
    shared.internal_ready = emmc_start(&shared.internal);
    return &shared;
}

HalUsbLast hal_system_usb_last(void)
{
    return shared.last_session;
}

void hal_system_set_dac_volume(uint8_t level)
{
    shared.dac_volume = level;
    shared.dac_volume_known = true;
}

void hal_system_set_usb_always_uac1(bool always)
{
    shared.always_uac1 = always;
}
