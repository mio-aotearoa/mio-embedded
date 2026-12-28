// SPDX-License-Identifier: GPL-3.0-only
//
// Host for SLOOP's DIGITAL engine (see sloop_engine.h).
//
// SLOOP is a firmware for the M-VAVE FM-1 (JieLi AC79). Its synth code is plain
// fixed-point C and expects a host to supply the hardware: preview.c does that
// for a browser and tests/hostsim.c for the host test suite. This is the same
// kind of host for the T-Deck Plus, and it takes the same sources:
//
//   core.h      the synth's types (tracks, voices, engines, parameters)
//   engine.c    the engine table, and with FELUCCA_DIGITAL_ONLY the DIGITAL
//               engine alone (the other eleven stay out of the image)
//   params.c    the parameter table (names, ranges, defaults) and the presets'
//               extra values
//   voice.c     voice allocation, the ADSR, the LFO and track_render()
//   libc.c      SLOOP's memset / memcpy and its random generator
//
// So the notes play on SLOOP's own voice budget, envelope, glide, MONO / LEGATO
// / UNISON modes and per-block render, not on a copy of them. What is left here
// is the wiring: the part's start-up values, a preset load (as ui.c does it),
// and the output stage.
//
// Mixed with SLOOP's own sources it must stay C, and it must not be built with
// exceptions or RTTI. The tables it needs are generated at build time by
// third_party/sloop-fm1/tools/gen_tables.py into build/sloop/felucca_tables.h.
#include "sloop_engine.h"

#include <string.h>

// A small build: one engine, one part, no drums, no sequencer, no sample ROM.
#define FELUCCA_DIGITAL_ONLY 1

#include "felucca_tables.h"  // generated: SINE, ENV_LIN, ENV_EXP, pitch_inc, LEVEL_Q12, CTL, FS
#define memset felucca_memset
#define memcpy felucca_memcpy
#define memcmp felucca_memcmp
#include "libc.c"  // SLOOP's own memory and random helpers (rng: the LFO's noise)
#undef memset
#undef memcpy
#undef memcmp
#include "core.h"    // third_party/sloop-fm1/firmware/src: track_t, voice_t, vmod_t, parameters
#include "engines.c"  // dsp.c, eng_digital.c, ENGINES[], preset_trim()
#include "params.c"   // TP[], GP[], preset_extras()
#include "voice.c"    // trk_note_on, trk_note_off, trk_all_off, track_render

// The whole app plays one part: SLOOP's first.
static track_t *part(void) { return &trk[0]; }

// ------------------------------------------------------------------- setup ---
// As SLOOP's own hosts start a part: the parameter defaults, then the engine.
void sloop_engine_init(void)
{
    track_t *t = part();
    int i;
    memset(t, 0, sizeof *t);
    for (i = 0; i < P_COUNT; i++) t->p[i] = TP[i].def;
    for (i = 0; i < G_COUNT; i++) song.g[i] = GP[i].def;
    song.g[G_SYNC] = 0;  // no sequencer: the tempo is the FM-1's own, never a clock in
    song.master_q12 = 2048;  // SLOOP's start-up MASTER (main.c), so the level matches the FM-1's
    t->eng_req = t->engine = ENGI_DIGITAL;
    sloop_engine_load_preset(0);
}

int sloop_engine_preset_count(void) { return (int)ENGINES[ENGI_DIGITAL]->npresets; }

const char *sloop_engine_preset_name(int index)
{
    const int n = sloop_engine_preset_count();
    if (n <= 0) return "";
    if (index < 0) index = 0;
    return ENGINES[ENGI_DIGITAL]->presets[index % n].name;
}

// As SLOOP's ui.c apply_preset_to: the sound's values to their defaults, then
// the preset's eight engine values, its envelope, its level trim, its voice mode
// and its extra values (glide, pitch and LFO modulation). Sends, arpeggiator and
// the sequence are not used here: the app plays live notes only.
void sloop_engine_load_preset(int index)
{
    const engine_t *e = ENGINES[ENGI_DIGITAL];
    track_t *t = part();
    const preset_t *pr;
    int i;
    if (!e->npresets) return;
    if (index < 0) index = 0;
    index %= (int)e->npresets;
    pr = &e->presets[index];

    trk_all_off(t);
    for (i = 0; i < P_E0; i++) t->p[i] = TP[i].def;
    for (i = 0; i < 8; i++) t->p[P_E0 + i] = (int16_t)pr->e[i];
    t->p[P_ATK] = pr->env[0];
    t->p[P_DEC] = pr->env[1];
    t->p[P_SUS] = pr->env[2];
    t->p[P_REL] = pr->env[3];
    t->p[P_ED_FLT] = pr->fenv;
    t->p[P_ED_FX] = preset_trim(ENGI_DIGITAL, (uint32_t)index);  // the factory sounds' level match
    t->p[P_VOICE] = pr->mono ? V_LEGATO : V_POLY;                // a mono sound keeps the legato feel
    preset_extras(t->p, pr);                                     // glide, pitch / LFO modulation, voice mode
    t->preset = (uint8_t)index;
}

// -------------------------------------------------------------- parameters ---
// The engine's own edit descriptors name P_E0..P_E7; the envelope is a parameter
// of the part on the FM-1 (EDIT 2), and params.c names it too.
const char *sloop_engine_param_label(int id)
{
    if (id < 0 || id >= SLOOP_P_COUNT) return "?";
    if (id >= SLOOP_P_ATK) return TP[P_ATK + (id - SLOOP_P_ATK)].label;
    return ENGINES[ENGI_DIGITAL]->edit[id].label;
}

int sloop_engine_param_max(int id)
{
    if (id < 0 || id >= SLOOP_P_COUNT) return 0;
    if (id >= SLOOP_P_ATK) return TP[P_ATK + (id - SLOOP_P_ATK)].max;
    return ENGINES[ENGI_DIGITAL]->edit[id].max;
}

static int param_id(int id)
{
    return id >= SLOOP_P_ATK ? P_ATK + (id - SLOOP_P_ATK) : P_E0 + id;
}

int sloop_engine_param(int id)
{
    if (id < 0 || id >= SLOOP_P_COUNT) return 0;
    return part()->p[param_id(id)];
}

void sloop_engine_set_param(int id, int value)
{
    if (id < 0 || id >= SLOOP_P_COUNT) return;
    if (value < 0) value = 0;
    if (value > sloop_engine_param_max(id)) value = sloop_engine_param_max(id);
    part()->p[param_id(id)] = (int16_t)value;
}

// ------------------------------------------------------------------ voices ---
int sloop_engine_active_voices(void)
{
    const track_t *t = part();
    int i, n = 0;
    for (i = 0; i < NVOICE; i++)
        if (t->v[i].active) n++;
    return n;
}

void sloop_engine_note_on(int note, int velocity)
{
    if (note < 0 || note > 127) return;
    if (velocity <= 0) {
        sloop_engine_note_off(note);
        return;
    }
    if (velocity > 127) velocity = 127;
    trk_note_on(part(), (uint32_t)note, (uint32_t)velocity);
}

void sloop_engine_note_off(int note)
{
    if (note < 0 || note > 127) return;
    trk_note_off(part(), (uint32_t)note);
}

void sloop_engine_all_off(void) { trk_all_off(part()); }

// -------------------------------------------------------------- DC blocker ---
// SLOOP's output stage (fx.c dc_block, ~2 Hz) always has one: feedback FM and a
// hard-shaped operator make an asymmetric wave, so the mix carries DC. Same
// leaky integrator, with its rounding error fed back.
static int32_t s_dc, s_dce;

static inline int32_t dc_block(int32_t x)
{
    const int32_t e = (x << 6) - s_dc + s_dce;
    const int32_t d = e >> 12;
    s_dce = e - (d << 12);
    s_dc += d;
    return x - ((s_dc + 32) >> 6);
}

// ------------------------------------------------------------------ render ---
// One block: SLOOP's track_render (voices, envelopes, LFO, its own engine) into
// a 32-bit block, then SLOOP's gain law: fx.c mix_part's part LEVEL (plus the
// sound's trim) in Q12, then the MASTER, its DC blocker and its soft clipper.
// SLOOP's limiter (lim_block) stays out: it needs the stereo mix.
void sloop_engine_render(int16_t *out, int frames)
{
    track_t *t = part();
    int32_t block[SLOOP_BLOCK];
    const int32_t master = (int32_t)song.master_q12;
    int done = 0;

    while (done < frames) {
        const int32_t lvl = LEVEL_Q12[t->p[P_LEVEL] ? clamp(t->p[P_LEVEL] + t->p[P_ED_FX], 1, 127) : 0];
        int i;
        track_render(t, block, SLOOP_BLOCK);
        for (i = 0; i < SLOOP_BLOCK; i++) {
            int32_t s = softclip(dc_block(MULQ12R(MULQ12R(block[i], lvl, 2), master, 2)));
            if (s > 32767) s = 32767;
            if (s < -32768) s = -32768;
            out[done + i] = (int16_t)s;
        }
        done += SLOOP_BLOCK;
    }
}
