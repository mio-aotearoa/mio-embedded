// SPDX-License-Identifier: GPL-3.0-only
//
// SLOOP's engines as a ZT706S generator source (sloop_source.h).
//
// One preset is rendered at note 57 (A3, 220 Hz). A preset can transpose the
// note, glide to it or start slowly, so the source does not assume the pitch:
// it plays the note, takes the loudest part of it, waits for a glide or a pitch
// envelope to end, and reads the pitch from the engine itself. From there it
// takes one cycle of the sound and resamples it to the generator's point count.
// The generator repeats that cycle at the pitch the preset plays: its
// Arbitrary waveform is SLOOP's sound at SLOOP's own pitch.
//
// A waveform can repeat at half its note's period (an even-harmonic sound): a
// cycle that does not close cleanly is taken at twice its length, and so on.
//
// The LFO's vibrato and the noise engine's broadband sound do not fit a single
// cycle; the cycle is taken at the pitch without them.
//
// The engines are SLOOP's own code, through the T-Deck app's host. This file
// only picks a preset from the flat browser list and turns one cycle into DAC
// codes.
#include "sloop_source.h"

#include "sloop_engine.h"

#define NOTE 57             /* A3: 220 Hz */
#define FREQ 220
#define NOMINAL (SLOOP_RATE / (float)FREQ) /* samples in the note's cycle: 200.45 */
#define MIN_HZ 55.0f        /* the cycle is at most 800 samples here */
#define MAX_HZ 865.0f       /* and at least 51 */
#define SCAN 1378           /* blocks scanned for the loudest part: about 1 s */
#define WAIT 690            /* blocks waited for a glide to end: about 0.5 s */
#define TAKES 4             /* cycle lengths tried: one, two, four, eight */
#define ENGINES 7           /* sloop_engine_count() */
#define MAX_POINTS 255      /* the ZT706S module's Arbitrary limit */

static unsigned g_offset[ENGINES + 1];
static unsigned g_count;
static int16_t g_block[SLOOP_BLOCK];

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

// The note again from silence: the loudest part is found in one pass, then
// rendered again to be taken.
static void start(int engine, int preset) {
    sloop_engine_init();
    sloop_engine_select(engine);
    sloop_engine_load_preset(preset);
    sloop_engine_note_on(NOTE, 100);
}

// The block's level: its largest magnitude.
static int block_peak(void) {
    int i, peak = 0;
    for (i = 0; i < SLOOP_BLOCK; ++i) {
        const int a = g_block[i] < 0 ? -g_block[i] : g_block[i];
        if (a > peak)
            peak = a;
    }
    return peak;
}

// One cycle of `period` samples, resampled into `codes`: every point sits
// between two rendered samples, so nothing is held in memory. The codes keep
// their offset until the caller knows the span; `low` and `high` are the cycle's
// own. 0 when the cycle has no level.
static int take_cycle(float period, unsigned maxPoints, uint16_t *codes, int *low, int *high) {
    const unsigned window = (unsigned)period; /* whole samples of the cycle */
    const unsigned last = window + 1;         /* the sample after it */
    unsigned k = 0, idx = 0;
    int16_t prev = 0;

    *low = 32767;
    *high = -32768;
    while (idx <= last) {
        int b;
        sloop_engine_render(g_block, SLOOP_BLOCK);
        for (b = 0; b < SLOOP_BLOCK && idx <= last; ++b) {
            const int16_t s = g_block[b];
            if (idx > 0) { /* the points that fall between the two samples */
                while (k < maxPoints) {
                    const float pos = (float)k * period / (float)maxPoints;
                    float v;
                    if ((unsigned)pos != idx - 1)
                        break;
                    v = (float)prev + ((float)s - (float)prev) * (pos - (float)(idx - 1));
                    codes[k++] = (uint16_t)((int32_t)(v + (v >= 0.0f ? 0.5f : -0.5f)) + 32768);
                }
            }
            prev = s;
            if (idx <= window) {
                if (s < *low) *low = s;
                if (s > *high) *high = s;
            }
            ++idx;
        }
    }
    return k == maxPoints && *high > *low;
}

// Full scale: a preset's part level and trim leave a cycle well inside the
// codes; keep the shape, scale the span (the module's own shapes use the full
// scale).
static void full_scale(uint16_t *codes, unsigned maxPoints, int low, int high) {
    const int32_t span = high - low;
    unsigned i;
    for (i = 0; i < maxPoints; ++i) {
        int32_t v = (int32_t)codes[i] - (low + 32768);
        if (v < 0) v = 0;
        if (v > span) v = span;
        codes[i] = (uint16_t)(v * 4095 / span);
    }
}

int sloop_source_render(unsigned index, uint16_t *codes, unsigned maxPoints, unsigned *points, uint32_t *rate) {
    int engine, preset;
    float hz, period = NOMINAL;
    int loud_peak = 0;
    unsigned n, loud = 0, take;

    if (!codes || !points || !rate || maxPoints > MAX_POINTS || maxPoints < 20)
        return 0;
    if (!locate(index, &engine, &preset))
        return 0;

    /* The note, and the loudest block of it: a one-shot is loud at its attack,
     * a slow attack later, a steady sound anywhere. A quiet part is no use: its
     * shape is mostly quantization and its level still moves. */
    start(engine, preset);
    for (n = 0; n < SCAN; ++n) {
        int peak;
        sloop_engine_render(g_block, SLOOP_BLOCK);
        peak = block_peak();
        if (peak > loud_peak) {
            loud_peak = peak;
            loud = n;
        }
    }
    if (loud_peak <= 0) /* nothing came out: not a waveform */
        return 0;

    start(engine, preset);
    for (n = 0; n < loud; ++n)
        sloop_engine_render(g_block, SLOOP_BLOCK);
    /* A glide or a pitch envelope can still run there: its pitch would move
     * through the cycle. Wait for it to end. */
    for (n = 0; n < WAIT && sloop_engine_gliding(); ++n)
        sloop_engine_render(g_block, SLOOP_BLOCK);

    /* The pitch the engine settles at: the note, the preset's transposition and
     * the global TUNE. */
    hz = sloop_engine_voice_hz();
    if (hz >= MIN_HZ && hz <= MAX_HZ)
        period = (float)SLOOP_RATE / hz;

    /* The cycle, at that length: a waveform that repeats at half its note's
     * period does not close there, so a longer one is tried until it does (the
     * pitch is the same either way, the generator's rate follows the length).
     * A sound that never closes (noise, a one-shot) keeps the note's own cycle:
     * its points stay the most useful. */
    {
        int low = 0, high = 0, closed = 0, tried = 0, first_wrap = 0;
        float chosen = period;
        for (take = 0; take < TAKES; ++take) {
            int wrap;
            const float p = period * (float)(1u << take);
            if (p > (float)SLOOP_RATE / MIN_HZ)
                break;
            if (!take_cycle(p, maxPoints, codes, &low, &high))
                return 0;
            wrap = codes[0] > codes[maxPoints - 1] ? codes[0] - codes[maxPoints - 1]
                                                   : codes[maxPoints - 1] - codes[0];
            ++tried;
            if (!take) {
                chosen = p;
                first_wrap = wrap;
                closed = wrap * 4 <= high - low;
            } else if (!closed && wrap * 4 <= high - low && wrap * 2 <= first_wrap) {
                chosen = p; /* clearly better: the sound repeats every other cycle */
                closed = 1;
            }
            if (closed)
                break;
        }
        if (tried > 1 && !closed) /* no length closed better: the shortest one again */
            if (!take_cycle(period, maxPoints, codes, &low, &high))
                return 0;
        full_scale(codes, maxPoints, low, high);
        period = chosen;
    }

    sloop_engine_note_off(NOTE);
    sloop_engine_all_off();

    *points = maxPoints;
    /* One cycle in `maxPoints` steps: this rate plays it at the engine's pitch. */
    {
        const float r = (float)SLOOP_RATE * (float)maxPoints / period + 0.5f;
        *rate = r > 1.0f ? (uint32_t)r : 1u;
    }
    return 1;
}
