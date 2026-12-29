// SPDX-License-Identifier: GPL-3.0-only
//
// Host for SLOOP's pure-DSP engines (see sloop_engine.h).
//
// SLOOP is a firmware for the M-VAVE FM-1 (JieLi AC79). Its synth code is plain
// fixed-point C and expects a host to supply the hardware: preview.c does that
// for a browser and tests/hostsim.c for the host test suite. This is the same
// kind of host for the T-Deck Plus, and it takes the same sources:
//
//   core.h      the synth's types (tracks, voices, engines, parameters)
//   engines.c   the engine table, and with FELUCCA_SUBSET the pure-DSP engines
//               alone (analog, digital FM, phase distortion, lofi, formant voice,
//               trio, noise; the sample and arena engines stay out of the image)
//   params.c    the parameter table (names, ranges, defaults) and the presets'
//               extra values
//   voice.c     voice allocation, the ADSR, the LFO and track_render()
//   libc.c      SLOOP's memset / memcpy and its random generator
//
// So the notes play on SLOOP's own voice budget, envelope, glide, MONO / LEGATO
// / UNISON modes and per-block render, not on a copy of them. What is left here
// is the wiring: the part's start-up values, an engine switch, a preset load (as
// ui.c does it), and the output stage.
//
// Mixed with SLOOP's own sources it must stay C, and it must not be built with
// exceptions or RTTI. The tables it needs are generated at build time by
// third_party/sloop-fm1/tools/gen_tables.py into build/sloop/felucca_tables.h.
#include "sloop_engine.h"

#include <string.h>

// A small build: the pure-DSP engines, one part (SLOOP's track array holds that
// one, not four), no drums, no sequencer, no sample ROM and no shared arena.
#define FELUCCA_SUBSET 1

#include "felucca_tables.h"  // generated: SINE, ENV_LIN, ENV_EXP, pitch_inc, LEVEL_Q12, CTL, FS
#define memset felucca_memset
#define memcpy felucca_memcpy
#define memcmp felucca_memcmp
#include "libc.c"  // SLOOP's own memory and random helpers (rng: the LFO's noise)
#undef memset
#undef memcpy
#undef memcmp
#include "core.h"    // third_party/sloop-fm1/firmware/src: track_t, voice_t, vmod_t, parameters
#include "engines.c"  // dsp.c and the subset engine files, ENGINES[], preset_trim()
#include "params.c"   // TP[], GP[], preset_extras()
#include "voice.c"    // trk_note_on, trk_note_off, trk_all_off, track_render

// The whole app plays one part: SLOOP's first.
static track_t *part(void) { return &trk[0]; }

// The engines the page lists, by SLOOP's own numbers (engines.c ENGINES[]):
// ANALOG 0, DIGITAL 1, PHASE 2, LOFI 3, VOICE (formant) 5, TRIO 6, NOISE 11. The
// sample engines (SAMPLE 4, GRAIN 8, SLICE 12) and the arena engines (DRAWBAR 7,
// FM6 9, PHYS 10) are not in this build, so their slots stay empty.
static const uint8_t kEngineSlots[] = {0, 1, 2, 3, 5, 6, 11};
static const int kEngineCount = (int)(sizeof kEngineSlots / sizeof kEngineSlots[0]);
static int s_engine = 1;  // index into kEngineSlots: DIGITAL, the app's start-up sound
static uint8_t s_param[16];  // the current engine's displayed parameters, as P_ ids
static int s_paramCount;

static int slot(void) { return kEngineSlots[s_engine]; }
static const engine_t *engine_at(int engine)
{
    if (engine < 0 || engine >= kEngineCount) return 0;
    return ENGINES[kEngineSlots[engine]];
}

// Whether the engine's edit descriptor k is shown (its "-" slot is a placeholder).
static int edit_shows(const engine_t *e, int k) { return e->edit[k].label && e->edit[k].label[0] != '-'; }

// How many of the engine's own edit descriptors the page shows.
static int edit_count(const engine_t *e)
{
    int k, n = 0;
    for (k = 0; k < 8; k++)
        if (edit_shows(e, k)) n++;
    return n;
}

// The edit index of the page's `index`-th engine parameter, or -1.
static int edit_index(const engine_t *e, int index)
{
    int k, n = 0;
    for (k = 0; k < 8; k++)
        if (edit_shows(e, k) && n++ == index) return k;
    return -1;
}

// Build the audio task's P_ id list for the current engine: the engine's edit
// descriptors (its "-" slot is skipped), then the four envelope times.
static void rebuild_params(void)
{
    const engine_t *e = ENGINES[slot()];
    int k;
    s_paramCount = 0;
    for (k = 0; k < 8; k++)
        if (edit_shows(e, k)) s_param[s_paramCount++] = (uint8_t)(P_E0 + k);
    for (k = 0; k < 4; k++) s_param[s_paramCount++] = (uint8_t)(P_ATK + k);  // ATK DEC SUS REL are consecutive
}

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

// ------------------------------------------------------------------- setup ---
// As SLOOP's own hosts start a part: the parameter defaults, then the engine.
void sloop_engine_init(void)
{
    track_t *t = part();
    int i;
    s_dc = s_dce = 0;  // a fresh output stage, as after a power-on
    memset(t, 0, sizeof *t);
    for (i = 0; i < P_COUNT; i++) t->p[i] = TP[i].def;
    for (i = 0; i < G_COUNT; i++) song.g[i] = GP[i].def;
    song.g[G_SYNC] = 0;  // no sequencer: the tempo is the FM-1's own, never a clock in
    song.master_q12 = 2048;  // SLOOP's start-up MASTER (main.c), so the level matches the FM-1's
    t->eng_req = t->engine = (uint8_t)slot();
    rebuild_params();
    sloop_engine_load_preset(0);
}

// ---------------------------------------------------------------- engines ---
int sloop_engine_count(void) { return kEngineCount; }

const char *sloop_engine_name(int index)
{
    if (index < 0 || index >= kEngineCount) return "";
    return ENGINES[kEngineSlots[index]]->name;
}

int sloop_engine_current(void) { return s_engine; }

void sloop_engine_select(int index)
{
    track_t *t = part();
    const engine_t *e;
    int k;
    if (index < 0 || index >= kEngineCount) return;
    s_engine = index;
    e = ENGINES[slot()];
    sound_change(t);  // the sound as it is fades out with its own values (voice.c engine_block)
    t->eng_req = (uint8_t)kEngineSlots[index];  // engine_block switches after the fade
    for (k = 0; k < 8; k++) t->p[P_E0 + k] = e->edit[k].def;
    rebuild_params();
    sloop_engine_load_preset(0);
}

int sloop_engine_preset_count_at(int engine)
{
    const engine_t *e = engine_at(engine);
    return e ? (int)e->npresets : 0;
}

const char *sloop_engine_preset_name_at(int engine, int preset)
{
    const engine_t *e = engine_at(engine);
    if (!e || !e->npresets) return "";
    if (preset < 0) preset = 0;
    return e->presets[preset % e->npresets].name;
}

int sloop_engine_preset_value_at(int engine, int preset, int index)
{
    const engine_t *e = engine_at(engine);
    int n, k;
    if (!e || !e->npresets) return 0;
    if (preset < 0) preset = 0;
    preset %= e->npresets;
    n = edit_count(e);
    if (index < 0) return 0;
    if (index < n) {
        k = edit_index(e, index);
        return k < 0 ? 0 : e->presets[preset].e[k];
    }
    if (index < n + 4) return e->presets[preset].env[index - n];
    return 0;
}

// As SLOOP's ui.c apply_preset_to: the sound's values to their defaults, then
// the preset's eight engine values, its envelope, its level trim, its voice mode
// and its extra values (glide, pitch and LFO modulation). Sends, arpeggiator and
// the sequence are not used here: the app plays live notes only.
void sloop_engine_load_preset(int index)
{
    const engine_t *e = ENGINES[slot()];
    track_t *t = part();
    const preset_t *pr;
    int i;
    if (!e->npresets) return;
    if (index < 0) index = 0;
    index %= (int)e->npresets;
    pr = &e->presets[index];

    // As apply_preset_to: what sounds now keeps its values for the fade, so no
    // note is cut in the middle (the voices fade out, then the new sound runs).
    sound_change(t);
    for (i = 0; i < P_E0; i++) t->p[i] = TP[i].def;
    for (i = 0; i < 8; i++) t->p[P_E0 + i] = (int16_t)pr->e[i];
    t->p[P_ATK] = pr->env[0];
    t->p[P_DEC] = pr->env[1];
    t->p[P_SUS] = pr->env[2];
    t->p[P_REL] = pr->env[3];
    t->p[P_ED_FLT] = pr->fenv;
    t->p[P_ED_FX] = preset_trim((uint32_t)slot(), (uint32_t)index);  // the factory sounds' level match
    t->p[P_VOICE] = pr->mono ? V_LEGATO : V_POLY;                    // a mono sound keeps the legato feel
    preset_extras(t->p, pr);                                         // glide, pitch / LFO modulation, voice mode
    t->preset = (uint8_t)index;
}

// -------------------------------------------------------------- parameters ---
int sloop_engine_param_count_at(int engine)
{
    const engine_t *e = engine_at(engine);
    return e ? edit_count(e) + 4 : 0;
}

// The old TP[] descriptor of the page's `index`-th parameter when it is one of
// the four envelope times, else 0.
static const param_desc_t *env_desc(const engine_t *e, int index)
{
    const int n = edit_count(e);
    if (index < n || index >= n + 4) return 0;
    return &TP[P_ATK + (index - n)];
}

const char *sloop_engine_param_label_at(int engine, int index)
{
    const engine_t *e = engine_at(engine);
    const param_desc_t *d;
    int k;
    if (!e) return "?";
    d = env_desc(e, index);
    if (d) return d->label;
    k = edit_index(e, index);
    return k < 0 ? "?" : e->edit[k].label;
}

int sloop_engine_param_max_at(int engine, int index)
{
    const engine_t *e = engine_at(engine);
    const param_desc_t *d;
    int k;
    if (!e) return 0;
    d = env_desc(e, index);
    if (d) return d->max;
    k = edit_index(e, index);
    return k < 0 ? 0 : e->edit[k].max;
}

int sloop_engine_param_count(void) { return s_paramCount; }

void sloop_engine_set_param(int index, int value)
{
    const int max = index >= 0 && index < s_paramCount ? sloop_engine_param_max_at(s_engine, index) : 0;
    if (index < 0 || index >= s_paramCount) return;
    if (value < 0) value = 0;
    if (value > max) value = max;
    part()->p[s_param[index]] = (int16_t)value;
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

// The pitch the sounding voices settle at, in Hz (0 when none): the lowest
// active voice's note, with its transposition and the global TUNE. The LFO's
// vibrato and the pitch envelope are not included: they move within a cycle.
float sloop_engine_voice_hz(void)
{
    const track_t *t = part();
    int i, low = -1;
    for (i = 0; i < NVOICE; i++) {
        const voice_t *v = &t->v[i];
        if (!v->active || v->stage == 4) continue;
        if (low < 0 || v->pitch16 < t->v[low].pitch16) low = i;
    }
    if (low < 0) return 0.0f;
    {
        // TUNE is cents: 16/100 of a 1/16 semitone each. pitch_inc is SLOOP's own
        // table (1/16 semitone to phase increment), so no note-to-Hz maths here.
        int32_t p = t->v[low].pitch16 + song.g[G_TUNE] * 16 / 100;
        uint32_t inc;
        if (p < 0) p = 0;
        if (p > 2047) p = 2047;
        inc = pitch_inc((uint32_t)p);
        return (float)inc * (float)SLOOP_RATE / 4294967296.0f;
    }
}

// The pitch still moves: a voice has not reached its note, or the preset's
// pitch envelope (ENV > PIT) is still more than a hair above zero.
int sloop_engine_gliding(void)
{
    const track_t *t = part();
    const int pit = t->p[P_ED_PIT];
    int i;
    for (i = 0; i < NVOICE; i++) {
        const voice_t *v = &t->v[i];
        if (!v->active) continue;
        if (v->pitch_cur != v->pitch16 || v->pitch_frac) return 1;
        if (pit > 1 || pit < -1) {
            if (v->penv > 64 || v->penv < -64) return 1;
        }
    }
    return 0;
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

// ------------------------------------------------------------------ render ---
// One block: SLOOP's track_render (voices, envelopes, LFO, the engine) into a
// 32-bit block, then SLOOP's gain law: fx.c mix_part's part LEVEL (plus the
// sound's trim) in Q12, then the MASTER, its DC blocker and its soft clipper.
// SLOOP's limiter (lim_block) stays out: it needs the stereo mix.
// The sound set aside while the old one fades (fx.c mix_part keeps its own copy
// for the same reason: the fade renders the part with the values it had).
static int16_t s_saved[P_COUNT];

void sloop_engine_render(int16_t *out, int frames)
{
    track_t *t = part();
    int32_t block[SLOOP_BLOCK];
    const int32_t master = (int32_t)song.master_q12;
    int done = 0;

    if (frames < SLOOP_BLOCK) return;
    frames -= frames % SLOOP_BLOCK;  // whole control blocks only
    while (done < frames) {
        int lvl, i;
        int fade;
        engine_block(t);  // an engine or preset change: fade, then switch (seq.c calls it once a block too)
        fade = t->pold && t->xf_on && t->xf;
        if (fade) {
            memcpy(s_saved, t->p, sizeof s_saved);
            memcpy(t->p, t->p_old, sizeof s_saved);
        }
        lvl = LEVEL_Q12[t->p[P_LEVEL] ? clamp(t->p[P_LEVEL] + t->p[P_ED_FX], 1, 127) : 0];
        track_render(t, block, SLOOP_BLOCK);
        if (fade) memcpy(t->p, s_saved, sizeof s_saved);
        for (i = 0; i < SLOOP_BLOCK; i++) {
            int32_t s = softclip(dc_block(MULQ12R(MULQ12R(block[i], lvl, 2), master, 2)));
            if (s > 32767) s = 32767;
            if (s < -32768) s = -32768;
            out[done + i] = (int16_t)s;
        }
        done += SLOOP_BLOCK;
    }
}
