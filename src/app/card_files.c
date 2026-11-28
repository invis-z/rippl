#include "card_files.h"

#include <stddef.h>
#include <stdint.h>

#include "app/rippl_log.h"
#include "hal/storage.h"
#include "playback/resume_state.h"
#include "playback/up_next.h"
#include "player.h"
#include "settings/settings.h"
#include "settings_store.h"

typedef struct CardFile {
    const char *path;
    uint32_t size;
} CardFile;

static const CardFile CARD_FILES[] = {
    {SETTINGS_STORE_PATH, SETTINGS_FILE_SIZE},
    {PLAYER_RESUME_PATH, RESUME_FILE_SIZE},
    {PLAYER_UP_NEXT_PATH, UP_NEXT_FILE_SIZE},
};

CardFilesReport card_files_prepare(void (*creating)(void))
{
    CardFilesReport report = {.created = false, .card_full = false};
    bool log_created = false;
    bool log_full = false;
    (void)rippl_log_prepare(&log_created, &log_full);
    if (log_created && creating != NULL) {
        creating();
        creating = NULL;
    }
    report.created |= log_created;
    report.card_full |= log_full;
    for (size_t index = 0; index < sizeof CARD_FILES / sizeof CARD_FILES[0]; index++) {
        HalReserveResult result = hal_file_reserve(CARD_FILES[index].path, CARD_FILES[index].size);
        if (result == HAL_RESERVE_CREATED && creating != NULL) {
            creating();
            creating = NULL;
        }
        report.card_full |= result == HAL_RESERVE_NO_SPACE;
        report.created |= result == HAL_RESERVE_CREATED;
    }
    if (report.card_full) {
        rippl_log_set_card_full(true);
    }
    return report;
}
