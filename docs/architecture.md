# Architecture

## Layout

```
third_party/          upstream sources materialized from flake.lock inputs
                      (wadamesh-tak, zstd, photoframe, Drop, FoA, TactileBrowser,
                      esp32-ai, arcade-3d, voxel-flight, OpenOSC, …)
components/           ESP-IDF bits for E1002 (esp32drop_compat, airdrop_bridge)
patches/<project>/    quilt-style series; dirty tree = series applied
firmware/tdeck-plus/  T-Deck apps + build.sh
firmware/reterminal-e1002{,-open}/
firmware/zt706s/      OpenOSC build wrapper (ZT706S)
firmware/sloop-fm1/   SLOOP build wrapper (M-VAVE FM-1, JieLi AC79)
scripts/patches.sh
```

## T-Deck Plus

Base firmware is wadamesh-tak. This repo adds drawer apps and shared helpers;
integration is `patches/wadamesh/` only (no fork of UI/radio logic).

| App | Role |
|---|---|
| Kiwix | ZIM v5/v6 on `/sd` → HTML to Reader; catalogue + `http_download` |
| ESP-AI | SD TinyStories via `third_party/esp32-ai` + `LLM_DEQ_ROW` |
| Browser | TactileBrowser core (Lexbor) + LVGL 8.3 glue + Duktape inline JS |
| Web | Upstream Reader (`htmlToText`) |
| LocalSend | Protocol v2 on `:53317`; ArduinoJson + WiFi/HTTPClient (no ESP32 LS lib) |
| Download | Same downloader worker, arbitrary URL |
| Elements | NeoCalculator `ChemDatabase.h` grid |
| RuView | ESP32-S3 CSI edge sensing via `components/ruview_sense` + RuView flake input; T-Deck app and E1002 `/api/ruview` |
| OutRun / Voxel | Pinned engines (flake.lock) + AppPage hosts; 1:1 RGB565, no stretch |
| SLOOP | `sloop-fm1` pure-DSP engines (flake.lock) + AppPage host; `speaker_i2s` to the MAX98357A |

Shared under `firmware/tdeck-plus/common/`: `http_fetch` (HTTPS+redirects),
`http_download` + `sd_atomic` (`.part` then rename), `task_spawn` (static
worker ladder), `psram_alloc`, `game_steer` (OutRun/Voxel L/R hold),
`game_canvas`, `app_toast` → `wadameshShowAlert`.

Wi‑Fi: Settings → Battery → “Wi‑Fi off on battery” (default on) holds
`wifiConfigWantsWifi()` while unplugged without rewriting the radio toggle.

### Deliberate limits

* Kiwix: title-index search; no ZIM-internal links; no article images/CSS in
  Reader; LZMA2/XZ rejected.
* Browser: no DOM/events; no external scripts/CSS/images; CJK glyphs need font
  work ([`cjk-rendering.md`](cjk-rendering.md)).
* Mesh image codec needs ~GB RAM — store/forward only
  ([`mesh-image-raw-plan.md`](mesh-image-raw-plan.md)).

Partition: single ~7.75 MB factory app (USB update, no OTA twin) so Lexbor
fits; tiles/spiffs kept.

## reTerminal E1002

* **coex (`main`)** — main firmware: concurrent Wi‑Fi STA + always-on AirDrop
  background service on 2.4 GHz channel 6 via APSTA (full web UI on Wi‑Fi,
  refused on `awdl0`; `/api/airdrop` status; clean detach/re-attach on channel
  or link changes).
* **switch (`airdrop`)** — optional exclusive fallback: Wi‑Fi XOR AirDrop
  (hold wake at power-on for a 180 s AirDrop-only window).
* **open** — FoA `foa_sta` + `foa_awdl` on ESP32-S3 (patched FoA / esp-wifi-hal).

Bridge: `components/airdrop_bridge` → photoframe display. See
[`firmware/reterminal-e1002/README.md`](../firmware/reterminal-e1002/README.md).

## ZT706S

Base firmware is upstream `bve/OpenOSC` (flake input `openosc`, synced to
`third_party/OpenOSC`). Upstream supplies the `zt706s_recovery` and
`zt706s_firmware` PlatformIO environments; `firmware/zt706s/build.sh` is the
thin wrapper. Local changes, if any, go in `patches/OpenOSC/`.

The ZT706S generator can also play SLOOP's engines as its Arbitrary waveform.
`patches/OpenOSC/0002` adds a SLOOP page to the generator editor: the seven
pure-DSP engines and their 92 factory presets. `firmware/zt706s/sloop_source.c`
takes one cycle of the chosen preset at its own pitch, and the generator repeats
it.
The engines and the host are the T-Deck app's (`firmware/tdeck-plus/sloop/`),
from the pinned `sloop-fm1` input; `patches/sloop-fm1` builds the pure-DSP
engines only. The build wrapper generates SLOOP's tables before PlatformIO runs.

The generator can also play CHOPPAH's drum break as its Arbitrary waveform.
`patches/OpenOSC/0003` adds a DRUM page with the 16 slices of a royalty-free
Amen break from the pinned `fm1-break-choppah` input. `firmware/zt706s/build.sh`
generates the bank with CHOPPAH's `tools/prep_breaks.py`, and
`firmware/zt706s/drum_source.c` decodes the chosen slice with the pinned
`choppah-sdk` ADPCM decoder and renders it through CHOPPAH's playback engine.
The external ZT706S module repeats the table, so the result is a one-voice
repeating slice, not a multi-step drum machine or pad/FX interface.

## SLOOP (M-VAVE FM-1)

Base firmware is upstream `isod89/sloop-fm1` (flake input `sloop-fm1`, synced to
`third_party/sloop-fm1`). The FM-1 has a JieLi AC79 SoC, so this build shares
nothing with the ESP32 targets. `firmware/sloop-fm1/build.sh` is the thin
wrapper, and the device patches live in `patches/sloop-fm1-amb/`.

The standard FM-1 build restores the icon atlas with the existing UPKR boot
data. USB serial builds keep the atlas in flash to leave RAM for serial
buffers. After the splash releases the shared pool, SLOOP expands its sine
table into low RAM and its FM6 exponent table into the instrument pool.
Switching to AMB-1 reuses that pool. Returning to SLOOP reboots and restores
the table.

SLOOP's pure-DSP engines also run on the T-Deck Plus as a Drawer app: the app
there is a host (`firmware/tdeck-plus/sloop/`) that compiles SLOOP's own C from
`third_party/sloop-fm1/firmware/src` — `engines.c` (the engine table and the
seven engines), `params.c` (parameter names, ranges, defaults, preset values)
and `voice.c` (voice allocation, envelope, LFO, `track_render`) — and plays it
through `common/speaker_i2s`. No SLOOP code is copied; the tables are generated
from SLOOP's `tools/gen_tables.py` at build time. `patches/sloop-fm1/` adds a
`FELUCCA_SUBSET` build: ANALOG, DIGITAL, PHASE, LOFI, VOICE, TRIO and NOISE on
one track, while the sample engines, the shared-arena engines, the drums and
the 283 KB sample ROM stay out of the image.

## Build

* `nix build` / `.#host-tests` — hermetic ZIM (and companion) host tests.
* `nix build .#tdeck-firmware` — hermetic T-Deck Plus firmware in the Nix sandbox
  (pinned PlatformIO packages/libraries in `firmware/tdeck-plus/platformio-deps.nix`,
  plus pinned sources, patches, Duktape and the SLOOP tables).
* `nix run .#firmware` — sync `third_party/` from `flake.lock`, apply patches,
  `pio run` in the checkout (needs network for the PlatformIO cache in `.platformio/`).
* On `x86_64-linux`, `nix build .#e1002-firmware` builds the E1002 image for
  concurrent Wi-Fi and AirDrop in the Nix sandbox. Use
  `nix build .#e1002-switch-firmware` for the dedicated AirDrop boot window.
  The output contains `firmware.bin` for flashing at `0x0`,
  `esp32-photoframe.bin` for OTA, and
  `firmware-manifest.json` with sizes and checksums. The checkout build uses
  ESP-IDF and `firmware/reterminal-e1002/build.sh`.
* ZT706S: `nix develop -c firmware/zt706s/build.sh` (PlatformIO cache in
  `.platformio/`).
* FM-1: `nix build .#sloop-firmware` builds the firmware in the Nix sandbox
  from the pinned flake inputs, the patch series, the three pinned AC79 SDK
  files (`firmware/sloop-fm1/ac79-sdk.nix`) and the Nix-built pi32v2 LLVM
  toolchain (`firmware/sloop-fm1/pi32v2-toolchain.nix`, from the `pi32v2-llvm`
  and `pi32v2-isa` inputs: LLVM 23.1.8 + the pi32v2 target patches).
  `nix run .#sloop-fm1` builds in the checkout instead and downloads the AC79
  SDK files into `.toolchains/fm1/`.
