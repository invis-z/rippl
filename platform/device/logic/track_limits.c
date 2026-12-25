#include "device/track_limits.h"

enum {
    NARROW_BITS = 24
};

#define ANY_RATE UINT32_MAX

typedef struct Limit {
    uint32_t rate;
    uint32_t wide_rate;
    uint32_t equalized_rate;
    uint32_t wide_equalized_rate;
} Limit;

static const Limit LIMITS[] = {
    [AUDIO_CODEC_FLAC] = {384000, 96000, 96000, 48000},
    [AUDIO_CODEC_WAV] = {ANY_RATE, ANY_RATE, 96000, 96000},
    [AUDIO_CODEC_MP3] = {ANY_RATE, ANY_RATE, 96000, 96000},
    [AUDIO_CODEC_ALAC] = {96000, 96000, 48000, 48000},
    [AUDIO_CODEC_AAC] = {ANY_RATE, ANY_RATE, 48000, 48000},
    [AUDIO_CODEC_OPUS] = {ANY_RATE, ANY_RATE, 96000, 96000},
    [AUDIO_CODEC_QOA] = {ANY_RATE, ANY_RATE, 96000, 96000},
};

static const Limit LONG_PREDICTION = {48000, 48000, 0, 0};

static Limit limit_of(TrackKind kind)
{
    return kind.long_prediction ? LONG_PREDICTION : LIMITS[kind.codec];
}

uint32_t track_highest_rate(TrackKind kind)
{
    Limit limit = limit_of(kind);
    return kind.bits > NARROW_BITS ? limit.wide_rate : limit.rate;
}

uint32_t track_highest_equalized_rate(TrackKind kind)
{
    Limit limit = limit_of(kind);
    return kind.bits > NARROW_BITS ? limit.wide_equalized_rate : limit.equalized_rate;
}
