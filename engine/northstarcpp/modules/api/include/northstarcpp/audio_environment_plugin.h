// NorthStarCpp optional audio environment DSP extension.
// ABI 1 playback and ABI 2 voices stay binary-compatible.
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define NORTHSTARCPP_AUDIO_ENVIRONMENT_ABI 3u
typedef struct NorthStarAudioEnvironmentApi {
    uint32_t abi_version;
    uint32_t struct_size;
    // Wet amount [0..1]. Per-sample smoothing and filtering are provider-owned.
    // Applies to the entire mixer, including gameplay voices and ambience.
    int (*set_underwater)(void* audio, float wet);
} NorthStarAudioEnvironmentApi;
#ifdef __cplusplus
}
#endif
