#include <stddef.h>
#include <string.h>

#include "core/wall_clock.h"
#include "hal/system.h"
#include "library/covers.h"
#include "library/library_scan.h"
#include "themes/builtin_themes.h"
#include "ui/cover_flow.h"
#include "ui/rippl_logo.h"

enum {
    BOOT_CLOCK_MHZ = 24,
    SIM_THEME_MEMORY_WORDS = HAL_THEME_MEMORY_BYTES / sizeof(uint32_t),
    SIM_SCENE_MEMORY_WORDS = HAL_SCENE_MEMORY_BYTES / sizeof(uint32_t),
    BUILD_YEAR_DIVISOR = 10000,
    BUILD_MONTH_DIVISOR = 100
};

static uint32_t clock_mhz = BOOT_CLOCK_MHZ;
static uint32_t savings = HAL_SAVINGS_DEFAULT;

void hal_system_set_power_savings(uint32_t wanted)
{
    savings = wanted;
}

uint32_t hal_system_power_savings(void)
{
    return savings;
}

HalPowerInfo hal_system_power_info(void)
{
    return (HalPowerInfo){.clock_mhz = clock_mhz, .panel_on = true};
}

const char *hal_system_version(void)
{
    return "simulator";
}

uint32_t hal_system_build_day(void)
{
    uint32_t date = RIPPL_SIM_BUILD_DATE;
    return wall_clock_days_from_civil(date / BUILD_YEAR_DIVISOR,
                                      date / BUILD_MONTH_DIVISOR % BUILD_MONTH_DIVISOR,
                                      date % BUILD_MONTH_DIVISOR);
}

HalBootClocks hal_system_boot_clocks(void)
{
    return (HalBootClocks){0};
}

HalUsbCore hal_system_usb_core(void)
{
    return (HalUsbCore){.captured = false};
}

HalUsbLast hal_system_usb_last(void)
{
    return (HalUsbLast){.end = HAL_USB_END_NONE};
}

void hal_system_set_dac_volume(uint8_t level)
{
    (void)level;
}

void hal_system_set_usb_mode(HalUsbMode mode)
{
    (void)mode;
}

void hal_system_set_usb_prompt(bool ask)
{
    (void)ask;
}

uint32_t hal_system_clock_mhz(void)
{
    return clock_mhz;
}

bool hal_system_set_clock_mhz(uint32_t mhz)
{
    clock_mhz = mhz;
    return true;
}

bool hal_system_restart_pending(void)
{
    return false;
}

const void *hal_system_load_rescan_code(void)
{
    return &LIBRARY_SCAN_ENTRY;
}

struct EqualizerFitsEntry;
extern const struct EqualizerFitsEntry EQUALIZER_FITS_ENTRY;

const void *hal_system_load_fit_code(void)
{
    return &EQUALIZER_FITS_ENTRY;
}

bool hal_system_fit_start(const EqualizerCurve *curve, uint32_t rate, const EqualizerFit *seed,
                          uint32_t part, uint32_t parts)
{
    (void)curve;
    (void)rate;
    (void)seed;
    (void)part;
    (void)parts;
    return false;
}

HalFitState hal_system_fit_poll(EqualizerFit *candidate, bool *found)
{
    (void)candidate;
    *found = false;
    return HAL_FIT_FAILED;
}

HalHighRamTest hal_system_high_ram_test(void)
{
    return (HalHighRamTest){.status = HAL_HIGH_RAM_UNAVAILABLE};
}

void *hal_system_borrow_scratch(uint32_t *size)
{
    static uint8_t scratch[384 * 1024];
    *size = sizeof scratch;
    return scratch;
}

void *hal_system_theme_memory(uint32_t *size)
{
    static uint32_t memory[SIM_THEME_MEMORY_WORDS];
    *size = sizeof memory;
    return memory;
}

uint32_t hal_system_builtin_theme_size(uint32_t theme)
{
    return theme < BUILTIN_THEME_COUNT ? BUILTIN_THEMES[theme].size : 0;
}

bool hal_system_builtin_theme_read(uint32_t theme, uint32_t offset, void *target, uint32_t length)
{
    uint32_t size = hal_system_builtin_theme_size(theme);
    if (offset > size || length > size - offset) {
        return false;
    }
    memcpy(target, BUILTIN_THEMES[theme].bytes + offset, length);
    return true;
}

void *hal_system_theme_file(uint32_t *size)
{
    static uint32_t file[HAL_THEME_FILE_BYTES / sizeof(uint32_t)];
    *size = sizeof file;
    return file;
}

void *hal_system_theme_assets(uint32_t *size)
{
    static uint32_t memory[HAL_THEME_ASSET_BYTES / sizeof(uint32_t)];
    *size = sizeof memory;
    return memory;
}

uint32_t hal_system_theme_asset_wipes(void)
{
    return 0;
}

void *hal_system_scene_memory(uint32_t *size)
{
    static uint32_t memory[SIM_SCENE_MEMORY_WORDS];
    *size = sizeof memory;
    return memory;
}

uint32_t hal_system_scene_wipes(void)
{
    return 0;
}

void *hal_system_borrow_listing(uint32_t *size)
{
    static uint8_t listing[96 * 1024];
    *size = sizeof listing;
    return listing;
}

void hal_system_return_scratch(void)
{
}

void hal_system_stall_test(void)
{
}

void hal_system_keep_alive(void)
{
}

HalLoopCycles hal_system_loop_cycles(void)
{
    return (HalLoopCycles){0};
}

HalCore1Test hal_system_core1_test(void)
{
    return (HalCore1Test){.status = HAL_CORE1_UNAVAILABLE};
}

HalCore1Accel hal_system_core1_accel_test(void)
{
    return (HalCore1Accel){.status = HAL_CORE1_UNAVAILABLE};
}

HalStartInfo hal_system_start_info(void)
{
    return (HalStartInfo){.warm = false, .starts = 1};
}

HalStackUsage hal_system_stack_usage(void)
{
    return (HalStackUsage){.used = 0, .capacity = 0};
}

void hal_system_watchdog_test(void)
{
}

enum {
    SIM_COVER_CACHE_BYTES = (COVER_FLOW_MAX_VISIBLE * COVER_HALF_PIXELS + COVER_FULL_PIXELS) * 2
};

static uint32_t cover_scratch[HAL_COVER_SCRATCH_BYTES / 4];
static uint32_t cover_cache[(SIM_COVER_CACHE_BYTES + 3) / 4];

void *hal_system_cover_scratch(uint32_t *size)
{
    *size = (uint32_t)sizeof cover_scratch;
    return cover_scratch;
}

void *hal_system_cover_cache(uint32_t *size)
{
    *size = (uint32_t)sizeof cover_cache;
    return cover_cache;
}

uint32_t hal_system_scratch_wipes(void)
{
    return 0;
}

const uint8_t *hal_system_asset(HalAsset asset)
{
    if (asset == HAL_ASSET_SPLASH_LOGO) {
        return RIPPL_LOGO_SPLASH.coverage;
    }
    if (asset == HAL_ASSET_LABEL_LOGO) {
        return RIPPL_LOGO_LABEL.coverage;
    }
    return NULL;
}
