// SPDX-License-Identifier: GPL-3.0-only
//
// Host for SLOOP's DIGITAL engine (see sloop_engine.h).
//
// SLOOP is a firmware for the M-VAVE FM-1 (JieLi AC79). Its synth code is plain
// fixed-point C and expects a host to supply the hardware: preview.c does that
// for a browser and tests/hostsim.c for the host test suite. This is the same
// kind of host for the T-Deck Plus: it includes SLOOP's core types, its shared
// DSP (dsp.c: sine, interpolation, tables) and the FM engine (eng_digital.c),
// then runs its own envelope and voice handling.
//
// Mixed with SLOOP's own sources it must stay C, and it must not be built with
// exceptions or RTTI. The tables it needs are generated at build time by
// third_party/sloop-fm1/tools/gen_tables.py into build/sloop/felucca_tables.h.
#include "sloop_engine.h"

#include <string.h>

#include "felucca_tables.h"  // generated: SINE, ENV_LIN, ENV_EXP, pitch_inc, CTL, FS
#include "core.h"            // third_party/sloop-fm1/firmware/src: track_t, voice_t, vmod_t, params
#include "dsp.c"             // SLOOP's DSP helpers (mulq16, sine_i, amp_at, ...)
#include "eng_digital.c"     // SLOOP's DIGITAL engine (digital_note_on, digital_render, DIGITAL_PRESETS)

// SLOOP's parameter ids, mapped from the app's flat list.
static const int16_t k_param_id[SLOOP_P_COUNT] = {
    P_E0, P_E1, P_E2, P_E3, P_E4, P_E5, P_E6, P_ATK, P_DEC, P_SUS, P_REL,
};

// The engine takes its part from trk[0] (core.h holds the four SLOOP parts).
static track_t *part(void) { return &trk[0]; }

// ---------------------------------------------------------------- envelope ---
// SLOOP's ADSR, as voice.c env_tick: ATK is a linear step (ENV_LIN), DEC and REL
// are one-pole curves (ENV_EXP), all once per 32-frame block. ENV SYNC (times in
// note values of a tempo) is not here: the app has no sequencer and no tempo.
static int32_t env_tick(voice_t *v, const int16_t *p)
{
    const int32_t sus = (int32_t)p[P_SUS] << 17;  // Q24
    switch (v->stage) {
    case 1:
        v->env += (int32_t)ENV_LIN[p[P_ATK] & 127];
        if (v->env >= (1 << 24)) {
            v->env = 1 << 24;
            v->stage = 2;
        }
        break;
    case 2:
        v->env += mulq16(sus - v->env, ENV_EXP[p[P_DEC] & 127]);
        break;
    case 3:
        v->env -= mulq16(v->env, ENV_EXP[p[P_REL] & 127]);
        if (v->env < (1 << 12)) {
            v->env = 0;
            v->stage = 0;
            v->active = 0;
        }
        break;
    default:
        v->env = 0;
        break;
    }
    return v->env >> 9;  // Q15
}

// ------------------------------------------------------------------- setup ---
void sloop_engine_init(void)
{
    track_t *t = part();
    memset(t, 0, sizeof *t);
    t->p[P_VOICE] = V_POLY;
    t->p[P_LEVEL] = 90;
    sloop_engine_load_preset(0);
}

int sloop_engine_preset_count(void) { return (int)ENG_DIGITAL.npresets; }

const char *sloop_engine_preset_name(int index)
{
    const int n = sloop_engine_preset_count();
    if (n <= 0) return "";
    if (index < 0) index = 0;
    return ENG_DIGITAL.presets[index % n].name;
}

// As SLOOP's ui.c apply_preset_to: the engine's eight values, then the envelope,
// the filter amount and the voice mode. Sends, arpeggiator and the sequence are
// not used here, and a new sound releases what is sounding so nothing hangs
// with the old parameters.
void sloop_engine_load_preset(int index)
{
    const int n = sloop_engine_preset_count();
    track_t *t = part();
    const preset_t *pr;
    int i;
    if (n <= 0) return;
    if (index < 0) index = 0;
    pr = &ENG_DIGITAL.presets[index % n];

    sloop_engine_all_off();
    for (i = 0; i < 8; i++) t->p[P_E0 + i] = (int16_t)pr->e[i];
    t->p[P_ATK] = pr->env[0];
    t->p[P_DEC] = pr->env[1];
    t->p[P_SUS] = pr->env[2];
    t->p[P_REL] = pr->env[3];
    t->p[P_ED_FLT] = pr->fenv;
    t->p[P_VOICE] = V_POLY;  // mono presets still play poly here: no note stack
}

// -------------------------------------------------------------- parameters ---
// The engine's own eight edit descriptors go up to P_E6; the envelope is a
// track parameter on the FM-1 (EDIT 2), so its names live here.
static const char *const k_env_label[4] = {"ATK", "DEC", "SUS", "REL"};

const char *sloop_engine_param_label(int id)
{
    if (id < 0 || id >= SLOOP_P_COUNT) return "?";
    if (id >= SLOOP_P_ATK) return k_env_label[id - SLOOP_P_ATK];
    return ENG_DIGITAL.edit[id].label;
}

int sloop_engine_param_max(int id)
{
    if (id < 0 || id >= SLOOP_P_COUNT) return 0;
    if (id >= SLOOP_P_ATK) return 127;  // every envelope time is 0..127 on the FM-1
    return ENG_DIGITAL.edit[id].max;
}

int sloop_engine_param(int id)
{
    if (id < 0 || id >= SLOOP_P_COUNT) return 0;
    return part()->p[k_param_id[id]];
}

void sloop_engine_set_param(int id, int value)
{
    if (id < 0 || id >= SLOOP_P_COUNT) return;
    if (value < 0) value = 0;
    if (value > sloop_engine_param_max(id)) value = sloop_engine_param_max(id);
    part()->p[k_param_id[id]] = (int16_t)value;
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

// A free voice, else the quietest one (SLOOP's own choice of a victim, without
// its shared budget across parts: this host has one part).
static voice_t *voice_take(int note)
{
    track_t *t = part();
    int i;
    voice_t *best = &t->v[0];
    for (i = 0; i < NVOICE; i++) {
        if (!t->v[i].active) return &t->v[i];
        if (t->v[i].note == note) return &t->v[i];  // the same key again: retrigger
        if (t->v[i].env < best->env) best = &t->v[i];
    }
    return best;
}

void sloop_engine_note_on(int note, int velocity)
{
    track_t *t = part();
    voice_t *v;
    if (note < 0 || note > 127) return;
    if (velocity <= 0) {
        sloop_engine_note_off(note);
        return;
    }
    if (velocity > 127) velocity = 127;
    v = voice_take(note);
    v->note = (uint8_t)note;
    v->vel = (uint8_t)velocity;
    v->gate = 1;
    v->active = 1;
    v->stage = 1;
    v->env = 0;
    v->env_out = 0;
    v->pitch16 = v->pitch_cur = note * 16;  // 1/16 semitone, as SLOOP stores it
    v->pitch_frac = 0;
    v->fine = 0;
    v->penv = 0;
    v->gstep = 0;
    digital_note_on(t, v);
}

void sloop_engine_note_off(int note)
{
    track_t *t = part();
    int i;
    for (i = 0; i < NVOICE; i++) {
        voice_t *v = &t->v[i];
        if (!v->active || !v->gate || v->note != note) continue;
        v->gate = 0;
        v->stage = 3;
    }
}

void sloop_engine_all_off(void)
{
    track_t *t = part();
    int i;
    for (i = 0; i < NVOICE; i++) {
        t->v[i].gate = 0;
        t->v[i].stage = 3;
        t->v[i].env = 0;
        t->v[i].env_out = 0;
        t->v[i].active = 0;
    }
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

// ------------------------------------------------------------------ render ---
// One block: SLOOP's per-voice control step (envelope, pitch, amplitude ramp)
// then the engine's DSP.
void sloop_engine_render(int16_t *out, int frames)
{
    track_t *t = part();
    const int16_t *p = t->p;
    int32_t block[SLOOP_BLOCK];
    int done = 0;

    while (done < frames) {
        int i;
        memset(block, 0, sizeof block);
        for (i = 0; i < NVOICE; i++) {
            voice_t *v = &t->v[i];
            vmod_t m;
            int32_t env;
            if (!v->active) continue;
            env = env_tick(v, p);
            if (!v->active) continue;
            memset(&m, 0, sizeof m);
            m.pitch16 = clamp(v->pitch16, 0, 2047);
            m.inc = pitch_inc((uint32_t)m.pitch16);
            m.envq15 = env;
            m.shape = 64 << 8;                       // SLOOP's default SHAPE: nothing to tilt
            m.amp1 = mulq15(env, v->vel * 258);      // as voice.c: velocity scales the envelope
            m.amp0 = v->env_out;
            v->env_out = m.amp1;
            digital_render(t, v, block, SLOOP_BLOCK, &m);
        }
        for (i = 0; i < SLOOP_BLOCK; i++) {
            // Headroom for the voices, then SLOOP's own soft clipper (fx.c uses
            // it on the master the same way) instead of a hard clamp, which
            // would add DC when many notes sound at once.
            int32_t s = softclip(dc_block(block[i]) >> 1);
            if (s > 32767) s = 32767;
            if (s < -32768) s = -32768;
            out[done + i] = (int16_t)s;
        }
        done += SLOOP_BLOCK;
    }
}
