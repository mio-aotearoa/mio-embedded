/* SPDX-License-Identifier: GPL-3.0-only */
/* Platform contract for AMB-1's upstream app/project/UI (third_party/fm1-amb, MPL-2.0) on SLOOP.
 * The upstream files are compiled as one unit (amb_app.c) with this header as "plat.h"; the
 * functions at the bottom are SLOOP's bridge in amb_mode.c. */
#pragma once
#include <stdint.h>

enum { B_FX, B_SEL, B_ENV, B_LFO, B_EDIT, B_GLO, B_HOME, B_SAVE, B_ARP, B_SEQ, B_PLAY, B_REC,
       B_OCTDN, B_OCTUP, NB };
enum { EN_SELECT, EN_ALGO, EN_PRESET, EN_K1, EN_K2, EN_K3, EN_K4, NE };
#define NKEYS 27

#define PLAT_POOL
#define PLAT_SPARE
#define PLAT_RAM_CODE
#define PLAT_FAR(fn) (&(fn))
static inline int32_t clamp(int32_t v, int32_t lo, int32_t hi) { return v < lo ? lo : v > hi ? hi : v; }

#define RGB(r, g, b) ((uint16_t)((((r) >> 3) << 11) | (((g) >> 2) << 5) | ((b) >> 3)))

/* SLOOP's gfx.c font layout (including bits: 1 = one bit a pixel) */
typedef struct {
    uint8_t h, pad, first, last, sh;
    const uint8_t *adv, *bw;
    const uint16_t *off;
    const uint8_t *data;
    uint8_t bits;
} felucca_font_t;
const felucca_font_t *amb_font_xs(void);
const felucca_font_t *amb_font_s(void);
const felucca_font_t *amb_font_b(void);
#define FONT_XS (*amb_font_xs())
#define FONT_S (*amb_font_s())
#define FONT_B (*amb_font_b())

void amb_gfx_begin(uint32_t w, uint32_t h, uint16_t bg);
void amb_gfx_blit(uint32_t x, uint32_t y);
void amb_gfx_rect(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t c);
int32_t amb_gfx_text(int32_t x, int32_t y, const felucca_font_t *f, const char *s, uint16_t c);
int32_t amb_gfx_text_w(const felucca_font_t *f, const char *s);
void amb_gfx_px_blend(int32_t x, int32_t y, uint16_t c, uint32_t a);
void amb_gfx_fill(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t c);
#define cv_begin amb_gfx_begin
#define cv_blit amb_gfx_blit
#define cv_rect amb_gfx_rect
#define cv_text amb_gfx_text
#define text_w amb_gfx_text_w
#define lcd_fill amb_gfx_fill

/* the screen reader (fm1-base announce.c) is not built into the merged firmware */
#define ANN_MAX 240u
#define ANN_NOW 1u
#define ANN_KEEP 2u
static inline int ann_on(void) { return 0; }
static inline void ann_say(const char *a, const char *b, uint32_t flags) { (void)a; (void)b; (void)flags; }
static inline void ann_later(const char *s, uint32_t flags, uint32_t quiet_ms, uint32_t now) { (void)s; (void)flags; (void)quiet_ms; (void)now; }
static inline int ann_where(void) { return 0; }
static inline void ann_tick(uint32_t now) { (void)now; }

void *memset(void *d, int c, unsigned n);

/* SLOOP's side (amb_mode.c) */
uint32_t amb_host_ms(void);
uint32_t amb_host_buttons(void);
uint32_t amb_host_keys(void);
int32_t amb_host_enc(int role);
uint32_t amb_host_master(void);
int amb_host_battery(void);
int32_t amb_host_cpu_pct(void);
void amb_host_leds(uint32_t buttons, uint32_t keys, int glow);
int amb_host_midi_in(uint32_t *pkt, int *port);
void amb_host_midi_out(uint32_t pkt);
int amb_host_store_load(uint32_t obj, void *dst, uint32_t max);
int amb_host_store_save(uint32_t obj, const void *src, uint32_t len);

uint32_t plat_ms(void);
uint32_t plat_buttons(void);
uint32_t plat_keys(void);
int32_t plat_enc(int role);
uint32_t plat_master(void);
int plat_battery(void);
int32_t plat_cpu_pct(void);
void plat_glow(int on);
void plat_leds(uint32_t buttons, uint32_t keys);
int plat_midi_in(uint32_t *pkt, int *port);
void plat_midi_out(uint32_t pkt);
int plat_store_load(uint32_t obj, void *dst, uint32_t max);
int plat_store_save(uint32_t obj, const void *src, uint32_t len);
