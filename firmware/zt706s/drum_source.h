// SPDX-License-Identifier: GPL-3.0-only
//
// CHOPPAH's drum break as a generator source on the ZT706S.
//
// CHOPPAH is the M-VAVE FM-1 break machine (flake input fm1-break-choppah,
// synced to third_party/fm1-break-choppah). This source uses the pinned
// choppah-sdk: its IMA ADPCM decoder reads the generated break bank
// (build/zt706s/drum/drum_bank.h), and its playback engine renders one of the
// break's 16 slices at the break's own tempo. The ZT706S module repeats the
// loaded Arbitrary table, so the slice repeats every 16th of a bar.
//
// The function names are C, so the C++ application can call them.
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// The break slices the generator page lists (16 for the generated bank).
unsigned drum_source_count(void);
// "AMEN S01" .. "AMEN S16": the break's name and the slice number. Stable
// pointer until the next call with the same index.
const char *drum_source_name(unsigned index);

// Render slice `index` into `codes`: 20..`maxPoints` DAC codes (0..4095) of
// the slice, at the break's own pitch, with `points` and `rate` (S/s) written
// on success. The table repeats the slice over its own 16th-note length.
// 1: rendered, 0: bad index/size, or no sound.
int drum_source_render(unsigned index, uint16_t *codes, unsigned maxPoints, unsigned *points, uint32_t *rate);

#ifdef __cplusplus
}
#endif
