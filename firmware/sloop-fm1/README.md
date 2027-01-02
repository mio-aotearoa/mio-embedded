# SLOOP (M-VAVE FM-1)

Live groovebox firmware for the M-VAVE FM-1. The upstream project is
[`isod89/sloop-fm1`](https://github.com/isod89/sloop-fm1) (GPL-3.0, based on
Felucca), pinned as the `sloop-fm1` flake input and materialized at
`third_party/sloop-fm1`.

This directory is a thin build wrapper: no upstream source is copied here. The
host glue for AMB-1 (`amb_plat.h`, `amb_app.c`) lives here. Changes to upstream
code live in `patches/`.

The FM-1 does not use an ESP32. It has a JieLi AC79 SoC (pi32v2 core), so this
build shares nothing with the T-Deck firmware.

## Why a wrapper

SLOOP needs two things that are not in its tree:

* the JieLi Linux toolchain (clang 4.0.1 for pi32v2), Linux x86-64 only, or
  the native macOS pi32v2-llvm release;
* three files of the JieLi AC79 SDK (Apache-2.0), which are not redistributed
  with SLOOP.

The wrapper downloads both into `.toolchains/fm1/` (git-ignored) and checks
their SHA-256. It fetches only the three SDK files, not the 538 MB SDK
checkout. Set `JIELI_TOOLCHAIN` or `AC79_SDK` to use your own copies.

## Build

```bash
nix run .#sloop-fm1                      # dev package: identity FM-1_900
nix run .#sloop-fm1 -- --release 2.8     # package identity FM-1_928
firmware/sloop-fm1/build.sh              # same, from the dev shell
```

On macOS the wrapper uses the native pi32v2-llvm toolchain. On Linux x86-64 it
uses the JieLi Linux toolchain.

## Outputs

In `third_party/sloop-fm1/build/`:

* `felucca.bin` — the firmware app;
* `loader/ota.bin` — the update loader;
* `felucca.fwsc` — the installable package (app + loader), named
  `felucca-X.Y.fwsc` for a release build.

## AMB-1 as the second instrument

The FM-1 image also carries **AMB-1** (`charlesvestal/fm1-amb` v1.3.3, flake
input `fm1-amb`, MPL-2.0; source in `third_party/fm1-amb`). It is a generative
ambient instrument: four pad voices, four bell tape loops, a bass, a pulse,
a plate reverb and a tape echo. SLOOP keeps every function; nothing is cut.

How the two fit in one image (numbers from the build):

* **Upstream reuse.** AMB-1's `app.c`, `project.c` and `ui.c` compile as
  `amb_app.o` against a small SLOOP platform shim. Only its pixel blend helper
  is bridged to SLOOP's canvas (`patches/fm1-amb/0002`).
* **Flash.** SLOOP is compiled with `-Oz` instead of `-Os` (plus `-flto`,
  `--gc-sections`, `--icf=safe`, merge-functions, and the machine outliner when
  linking with `ld.lld`), with zero-loss table reductions in `0003` (pooled drum
  kit recipes, unpadded ASCII+`Ü` BDF fonts, long-run splash RLE, parallel icon
  maps, `uint16_t` `LFO_HZ_X100`) and UPKR boot-packing in `0004` (`.ram_text` +
  `.c1_text` + `.data` 6,204 B → 1,528 B and boot splash 2,936 B RLE → 1,267 B,
  decompressed at boot via `fm1-base`'s `boot_upkr.h` using `.pool` as scratch).
  AMB-1 is compiled separately with the AC79 float unit (`-mfprev1`, `amb.o` at
  `-Os`). The image is 558,044 B, inside the 581,564 B XIP region (23.0 KB
  free).
* **RAM.** AMB-1's statics add to SLOOP's (with its 3 KB render mix buffers
  moved to `.ambpool`): 93,764 B of 98,304 B.
* **Pool.** AMB-1's 266 KB of working buffers (`.ambpool`) sit on SLOOP's
  `.pool` address (0x01C20000). Only one instrument plays at a time. SLOOP's
  project is saved to flash when ENV hands the machine over, before AMB-1
  touches that memory. Giving the machine back restarts the chip (about one
  second): SLOOP then boots clean, as after a power-on. The 240 x 144 canvas
  sits in `.canvas` just past `.ambpool` (so drawing and audio never share
  bytes), and moved SLOOP buffers bring the pool budget to 335,016 B of
  344,064 B.

### Panel, AMB-1 mode

Hold **ENV** for 1.2 s while stopped: the machine goes to AMB-1. The screen
shows the garden with its pages, knobs, header and help cards from the
upstream AMB-1 UI.

| Control | Action |
|---|---|
| HOME, ENV, ARP, LFO, SEQ, FX, GLO | Garden, Pad, Bells, Bass, Pulse, Space, Setup pages |
| KNOB 1..4 | the four values of the current page |
| SELECT (turn) | change page; hold HOME and turn for tempo |
| ALGORITHM (turn) | change mode |
| PRESETS (turn) | change piece |
| Keys | add or remove a note from the scale |
| PLAY | grow / rest |
| EDIT | next chord on the next bar |
| REC | freeze / thaw the chord |
| OCT- / OCT+ | lower / raise the bell octave |
| SAVE | save all eight pieces; hold 1.5 s: reset the piece |
| Hold a button 0.9 s | show its help card |
| ENV held 1.2 s | back to SLOOP |

The MASTER knob is the output level. AMB-1 uses USB MIDI in/out and TRS MIDI in.
The AMB-1 screen reader output (`fm1-base` `announce.c`) is not included in
the merged firmware.

Patch series: `patches/fm1-amb/0001` (pool section name), `patches/fm1-amb/0002`
(UI pixel blend bridge), and `patches/sloop-fm1-amb/` (`0001` `-Oz`, AMB build
and memory/canvas layout, `0002` the AMB-1 instrument host and hooks, `0003`
zero-loss flash reductions, `0004` UPKR boot-pack of `.ram_text`/`.c1_text`/`.data`
and boot splash). The build wrapper applies both series and stages the upstream
files, platform shim, and `fm1-base` UPKR decoder in `build/amb`.

## Install

Put the `.fwsc` on the FM-1 with the Python installer, or with the web
installer:

```bash
cd third_party/sloop-fm1
python3 tools/fm1_install.py build/felucca.fwsc    # pip install mido python-rtmidi
python3 web/make_site.py build/felucca.fwsc dev /tmp/felucca-site
cd /tmp/felucca-site && python3 -m http.server 8000
# open http://localhost:8000/webapp/installer/ in Chrome or Edge
```

Installing firmware is at your own risk. To go back to the stock firmware, use
M-VAVE's own M-UPGRADE with the official `FM-1.fwsc`.

## Tests

Upstream ships a host test suite (flash storage, MIDI, DSP render, sequencer,
web pages). Run it after a build:

```bash
cd third_party/sloop-fm1 && AC79_SDK="$PWD/../../.toolchains/fm1/ac79" sh tests/run_tests.sh
```

## Status

The wrapper builds and packages the firmware here. Flashing an FM-1 and the
on-device behaviour are not verified in this repository.

## Verify

```bash
./scripts/patches.sh status
```
