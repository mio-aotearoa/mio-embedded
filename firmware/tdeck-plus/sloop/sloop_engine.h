// SPDX-License-Identifier: GPL-3.0-only
//
// SLOOP's DIGITAL engine on the T-Deck Plus: a C door to the FM synthesis code
// that SLOOP (M-VAVE FM-1) runs, pinned in flake.lock and synced to
// third_party/sloop-fm1. The code is SLOOP's own: eng_digital.c and dsp.c (the
// four operators, eight algorithms, the fixed-point helpers), voice.c (voice
// allocation, envelope, LFO, the per-block render) and params.c (parameter
// names, ranges, defaults). sloop_engine.c only wires them up.
//
// Not here: the sequencer, drums, the effect busses and the other engines. The
// app plays live notes only.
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

// The parameters the app exposes, in the engine's own order.
enum {
    SLOOP_P_ALG = 0,  // P_E0 algorithm 0..7
    SLOOP_P_R2,       // P_E1 operator 2 ratio (index into SLOOP's table)
    SLOOP_P_R3,       // P_E2
    SLOOP_P_R4,       // P_E3
    SLOOP_P_IDX,      // P_E4 modulation index 0..127
    SLOOP_P_MDEC,     // P_E5 modulator decay 0..127
    SLOOP_P_FB,       // P_E6 operator 4 feedback 0..127
    SLOOP_P_ATK,      // P_ATK 0..127
    SLOOP_P_DEC,      // P_DEC
    SLOOP_P_SUS,      // P_SUS
    SLOOP_P_REL,      // P_REL
    SLOOP_P_COUNT
};

void sloop_engine_init(void);

// SLOOP's DIGITAL factory presets, straight from eng_digital.c.
int sloop_engine_preset_count(void);
const char *sloop_engine_preset_name(int index);
void sloop_engine_load_preset(int index);

int sloop_engine_param(int id);          // current value, 0 when id is out of range
void sloop_engine_set_param(int id, int value);
int sloop_engine_param_max(int id);      // highest value the engine takes
// SLOOP's own short name for the parameter ("ALG", "IDX", ...), as the FM-1
// shows it on its pages.
const char *sloop_engine_param_label(int id);

void sloop_engine_note_on(int note, int velocity);
void sloop_engine_note_off(int note);
void sloop_engine_all_off(void);
int sloop_engine_active_voices(void);

// Fill `frames` mono 16-bit samples. `frames` must be a multiple of SLOOP_BLOCK.
void sloop_engine_render(int16_t *out, int frames);

#ifdef __cplusplus
}
#endif
