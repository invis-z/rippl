#pragma once

#include <stdbool.h>

#include "library/music_fingerprint.h"
#include "library/music_folders.h"
#include "library/segment_store.h"

MusicFingerprint music_check_fingerprint(const FolderRoles *roles);
bool music_check_unchanged(const SegmentStore *segments, const FolderRoles *roles);
uint32_t music_check_firmware_id(void);
bool music_check_firmware_is_new(const SegmentStore *segments);
void music_check_note_firmware(SegmentStore *segments);
