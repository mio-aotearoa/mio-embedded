/* SPDX-License-Identifier: GPL-3.0-only */
/* AMB-1's upstream app/project/UI as one SLOOP translation unit. The upstream files come from
 * third_party/fm1-amb/app (MPL-2.0); build.sh stages them beside this file and the plat.h shim
 * (firmware/sloop-fm1/amb_plat.h). Only the platform contract below is SLOOP's. */
#include "plat.h"
#include "app.h"
#include "app.c"

int amb_app_save(void) { return project_save(); }

/* entering AMB-1 holds ENV: mark the held panel as already seen, so its release does nothing */
void amb_app_seed_input(uint32_t buttons, uint32_t keys)
{
    uint32_t i;
    ui.btn = buttons & ((1u << NB) - 1u);
    ui.keys = keys & ((1u << NKEYS) - 1u);
    for (i = 0; i < NB; i++)
        if (ui.btn & (1u << i)) {
            ui.btn_used |= 1u << i;
            ui.down_t[i] = plat_ms();
        }
}

/* holding ENV in AMB-1 leaves for SLOOP: suppress the 0.9 s Pad help card and ENV release */
void amb_app_leave_hint(void)
{
    ui.btn_used |= 1u << B_ENV;
    ui.help = 0;
    say("LEAVING", "TO SLOOP...");
}

static int glow_on = 1;

uint32_t plat_ms(void) { return amb_host_ms(); }
uint32_t plat_buttons(void) { return amb_host_buttons(); }
uint32_t plat_keys(void) { return amb_host_keys(); }
int32_t plat_enc(int role) { return amb_host_enc(role); }
uint32_t plat_master(void) { return amb_host_master(); }
int plat_battery(void) { return amb_host_battery(); }
int32_t plat_cpu_pct(void) { return amb_host_cpu_pct(); }
void plat_glow(int on) { glow_on = on != 0; }
void plat_leds(uint32_t buttons, uint32_t keys) { amb_host_leds(buttons, keys, glow_on); }
int plat_midi_in(uint32_t *pkt, int *port) { return amb_host_midi_in(pkt, port); }
void plat_midi_out(uint32_t pkt) { amb_host_midi_out(pkt); }
int plat_store_load(uint32_t obj, void *dst, uint32_t max) { return amb_host_store_load(obj, dst, max); }
int plat_store_save(uint32_t obj, const void *src, uint32_t len) { return amb_host_store_save(obj, src, len); }
