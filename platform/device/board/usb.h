#pragma once

#include <stdbool.h>
#include <stdint.h>

bool usb_vbus_present(void);
void usb_power_up(void);
void usb_power_down(void);
void usb_silence_audio(void);
