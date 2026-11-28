#include "playback/spoken.h"

bool spoken_near_end(uint32_t position_ms, uint32_t duration_ms)
{
    if (duration_ms == 0) {
        return false;
    }
    uint32_t margin = duration_ms / SPOKEN_FINISH_DIVISOR;
    margin = margin < SPOKEN_FINISH_MARGIN_MS ? margin : SPOKEN_FINISH_MARGIN_MS;
    return position_ms + margin >= duration_ms;
}

bool spoken_is_spoken_type(uint8_t media_type)
{
    return media_type == MEDIA_AUDIOBOOK || media_type == MEDIA_PODCAST;
}

SpokenKind spoken_kind_from_media(uint8_t media_type)
{
    if (media_type == MEDIA_AUDIOBOOK) {
        return SPOKEN_AUDIOBOOK;
    }
    if (media_type == MEDIA_PODCAST) {
        return SPOKEN_PODCAST;
    }
    return SPOKEN_NONE;
}

bool spoken_chapter_track(const Library *library, uint32_t album_index, uint32_t chapter,
                          uint32_t *track)
{
    LibraryAlbum album;
    if (!library_read_album(library, album_index, &album) || chapter >= album.track_count) {
        return false;
    }
    *track = album.first_track + chapter;
    return true;
}

bool spoken_chapter_of(const Library *library, uint32_t track, uint32_t *chapter)
{
    LibraryTrack record;
    LibraryAlbum album;
    if (!library_read_track(library, track, &record) ||
        !library_read_album(library, record.album, &album) || track < album.first_track ||
        track >= album.first_track + album.track_count) {
        return false;
    }
    *chapter = track - album.first_track;
    return true;
}
