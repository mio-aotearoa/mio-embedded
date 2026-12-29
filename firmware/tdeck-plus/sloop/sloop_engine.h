// SPDX-License-Identifier: GPL-3.0-only
//
// SLOOP's pure-DSP engines on the T-Deck Plus: a C door to the synthesis code
// that SLOOP (M-VAVE FM-1) runs, pinned in flake.lock and synced to
// third_party/sloop-fm1. The code is SLOOP's own: the engine files (analog,
// digital FM, phase distortion, lofi, formant voice, trio and noise), dsp.c (the
// fixed-point helpers), voice.c (voice allocation, envelope, LFO, the per-block
// render) and params.c (parameter names, ranges, defaults). sloop_engine.c only
// wires them up.
//
// Not here: the sample engines (SAMPLE, SLICE, GRAIN: they need the 283 KB
// sample ROM), the shared-arena engines (DRAWBAR, FM6, PHYS), the drums, the
// sequencer and the effect busses. The app plays live notes on one engine.
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Frames per render call. SLOOP's control rate: its envelope, LFO and voice
// amplitude step once per 32 frames at 44.1 kHz.
#define SLOOP_BLOCK 32
#define SLOOP_RATE 44100
#define SLOOP_VOICES 8

void sloop_engine_init(void);

// The engines the app can choose (SLOOP's engine numbers: ANALOG, DIGITAL,
// PHASE, LOFI, VOICE, TRIO, NOISE), in the order the page lists them.
int sloop_engine_count(void);
const char *sloop_engine_name(int index);  // "" when index is out of range
int sloop_engine_current(void);
// Switch the part to engine `index`: its parameter defaults, then its first
// preset, as SLOOP's ui.c set_engine_of does.
void sloop_engine_select(int index);

// Switch sound: load a preset of the engine the audio task plays.
void sloop_engine_load_preset(int index);

// A given engine's factory presets, straight from its engine file.
int sloop_engine_preset_count_at(int engine);
const char *sloop_engine_preset_name_at(int engine, int preset);
// The value a preset gives each displayed parameter of the engine (0 when the
// engine or the preset is out of range). Const: the UI can read it on any thread.
int sloop_engine_preset_value_at(int engine, int preset, int index);

// A given engine's parameters in the page's order: the engine's own edit
// descriptors (its "-" placeholder skipped), then the four envelope times.
// `index` is a position in that list, not SLOOP's P_E0.. id. Const helpers:
// the UI reads them on the engine it is showing.
int sloop_engine_param_count_at(int engine);
const char *sloop_engine_param_label_at(int engine, int index);
int sloop_engine_param_max_at(int engine, int index);

// The audio task applies these on the engine it plays (after its EV_ENGINE event).
int sloop_engine_param_count(void);
void sloop_engine_set_param(int index, int value);

// The pitch the sounding voices settle at, in Hz (0 when none): the lowest
// active voice's note with its transposition and the global TUNE. The LFO's
// vibrato and the pitch envelope are not included: they move within a cycle.
float sloop_engine_voice_hz(void);
// 1 while a voice still glides to its note.
int sloop_engine_gliding(void);

void sloop_engine_note_on(int note, int velocity);
void sloop_engine_note_off(int note);
void sloop_engine_all_off(void);
int sloop_engine_active_voices(void);

// Fill `frames` mono 16-bit samples. `frames` must be a multiple of SLOOP_BLOCK.
void sloop_engine_render(int16_t *out, int frames);

#ifdef __cplusplus
}
#endif
