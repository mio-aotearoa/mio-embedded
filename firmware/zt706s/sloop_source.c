// SPDX-License-Identifier: GPL-3.0-only
//
// SLOOP's engines as a ZT706S generator source (sloop_source.h).
//
// One preset is rendered at a fixed note. The note's own period in samples is
// known from its frequency, so one cycle is taken from the steady state (after
// the attack) and resampled to the generator's point count. The generator then
// repeats that cycle at the note's frequency: its Arbitrary waveform is SLOOP's
// sound.
//
// The engines are SLOOP's own code, through the T-Deck app's host. This file
// only picks a preset from the flat browser list and turns one cycle into DAC
// codes.
#include "sloop_source.h"

#include "sloop_engine.h"

#define NOTE 57             /* A3: 220 Hz */
#define FREQ 220
#define CYCLE (SLOOP_RATE / (float)FREQ) /* samples in one cycle: 200.45, not 200 */
#define WINDOW 200          /* whole samples of one cycle, for its span */
#define SKIP 17664          /* 0.4 s of blocks: the attack is over */
#define CAP 320             /* render room: one cycle and one block more */
#define ENGINES 7           /* sloop_engine_count() */
#define MAX_POINTS 255      /* the ZT706S module's Arbitrary limit */

static unsigned g_offset[ENGINES + 1];
static unsigned g_count;

static void index_build(void) {
    int e;
    if (g_count)
        return;
    for (e = 0; e < ENGINES; ++e) {
        g_offset[e] = g_count;
        g_count += (unsigned)sloop_engine_preset_count_at(e);
    }
    g_offset[ENGINES] = g_count;
}

static int locate(unsigned index, int *engine, int *preset) {
    int e = 0;
    index_build();
    if (index >= g_count)
        return 0;
    while (index >= g_offset[e + 1])
        ++e;
    *engine = e;
    *preset = (int)(index - g_offset[e]);
    return 1;
}

unsigned sloop_source_count(void) {
    index_build();
    return g_count;
}

const char *sloop_source_engine(unsigned index) {
    int engine, preset;
    return locate(index, &engine, &preset) ? sloop_engine_name(engine) : "";
}

const char *sloop_source_preset(unsigned index) {
    int engine, preset;
    return locate(index, &engine, &preset) ? sloop_engine_preset_name_at(engine, preset) : "";
}

int sloop_source_render(unsigned index, uint16_t *codes, unsigned maxPoints, unsigned *points, uint32_t *rate) {
    int engine, preset, i;
    int16_t buf[CAP];

    if (!codes || !points || !rate || maxPoints > MAX_POINTS || maxPoints < 20)
        return 0;
    if (!locate(index, &engine, &preset))
        return 0;

    /* A fresh part, the engine, the preset, then one note. */
    sloop_engine_init();
    sloop_engine_select(engine);
    sloop_engine_load_preset(preset);
    sloop_engine_note_on(NOTE, 100);

    /* Let the envelope settle, then keep one cycle. */
    for (i = 0; i < SKIP; i += SLOOP_BLOCK)
        sloop_engine_render(buf, SLOOP_BLOCK);
    sloop_engine_render(buf, CAP);

    /* The cycle's span (the resampled points stay inside it). */
    int16_t low = 32767, high = -32768;
    for (i = 0; i < WINDOW; ++i) {
        if (buf[i] < low) low = buf[i];
        if (buf[i] > high) high = buf[i];
    }
    /* Resample the cycle to the module's points, at full scale: a preset's part
     * level and trim leave a cycle well inside the codes; keep the shape, scale
     * the span (the module's own shapes use the full scale). */
    {
        const int32_t span = high > low ? (int32_t)high - (int32_t)low : 1;
        for (i = 0; (unsigned)i < maxPoints; ++i) {
            const float pos = (float)i * CYCLE / (float)maxPoints;
            const unsigned i0 = (unsigned)pos;
            const float fr = pos - (float)i0;
            const float s = (float)buf[i0] * (1.0f - fr) + (float)buf[i0 + 1] * fr;
            int32_t v = (int32_t)s - (int32_t)low;
            if (v < 0) v = 0;
            if (v > span) v = span;
            codes[i] = (uint16_t)(v * 4095 / span);
        }
    }

    sloop_engine_note_off(NOTE);
    sloop_engine_all_off();

    *points = maxPoints;
    *rate = (uint32_t)FREQ * maxPoints;
    return 1;
}
