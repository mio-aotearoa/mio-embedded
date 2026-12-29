// SPDX-License-Identifier: GPL-3.0-only
//
// SLOOP's engines as a generator source on the ZT706S.
//
// SLOOP is the firmware for the M-VAVE FM-1 (flake input `sloop-fm1`, synced to
// third_party/sloop-fm1). Its pure-DSP engines are plain C. The host that plays
// them is firmware/tdeck-plus/sloop/sloop_engine.c: the same code this source
// calls. Here the engines are not played live: one preset is rendered once into
// a single cycle of its own pitch, and the generator plays that cycle as its
// Arbitrary waveform.
//
// The function names are C, so the C++ application can call them.
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// The presets the browser lists, flattened: every engine's factory presets in
// the engine order of sloop_engine.h (ANALOG, DIGITAL, PHASE, LOFI, VOICE,
// TRIO, NOISE).
unsigned sloop_source_count(void);
const char *sloop_source_engine(unsigned index);  // "" when out of range
const char *sloop_source_preset(unsigned index);

// Render preset `index` into `codes`: 20..`maxPoints` DAC codes (0..4095) of one
// cycle of a note (57), at the pitch the preset gives it. `points` and `rate`
// (S/s) are written on success, so the generator repeats the table at that
// pitch. 1: rendered, 0: bad index or size, or no sound.
int sloop_source_render(unsigned index, uint16_t *codes, unsigned maxPoints, unsigned *points, uint32_t *rate);

#ifdef __cplusplus
}
#endif
