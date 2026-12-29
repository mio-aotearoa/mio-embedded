# SLOOP (M-VAVE FM-1)

Live groovebox firmware for the M-VAVE FM-1. The upstream project is
[`isod89/sloop-fm1`](https://github.com/isod89/sloop-fm1) (GPL-3.0, based on
Felucca), pinned as the `sloop-fm1` flake input and materialized at
`third_party/sloop-fm1`.

This directory is a thin build wrapper: nothing from upstream is copied here.
Local changes, if any, belong in `patches/sloop-fm1/`.

The FM-1 does not use an ESP32. It has a JieLi AC79 SoC (pi32v2 core), so this
build shares nothing with the T-Deck firmware.

## Why a wrapper

SLOOP needs two things that are not in its tree:

* the JieLi Linux toolchain (clang 4.0.1 for pi32v2), Linux x86-64 only;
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

Off Linux x86-64, upstream runs each tool in a `linux/amd64` container, so
Docker must be running.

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

* **Flash.** SLOOP is compiled with `-Oz` instead of `-Os`: 13.3 KB less. AMB-1
  is compiled separately with the AC79 float unit (`-mfprev1`, 16.7 KB of
  code). The image is 575,888 B, inside the 581 KB XIP region.
* **RAM.** AMB-1's 26 KB of statics add to SLOOP's: 86,308 B of 98,304 B.
* **Pool.** AMB-1's 262 KB of working buffers (`.ambpool`) sit on SLOOP's
  `.pool` address (0x01C20000). Only one instrument plays at a time. SLOOP's
  project is saved to flash when ENV hands the machine over, before AMB-1
  touches that memory. Giving the machine back restarts the chip (about one
  second): SLOOP then boots clean, as after a power-on.

### Panel, AMB-1 mode

Hold **ENV** for 1.2 s while stopped: the machine goes to AMB-1. The screen
shows the piece, the chord, the root and mode, and the four layer levels.

| Control | Action |
|---|---|
| KNOB 1..4 | PAD, BELLS, BASS, PULSE level |
| PLAY | play / rest |
| SCALE | next piece (8 pieces) |
| SAVE | new garden for the same piece |
| OCT- | freeze the chord |
| OCT+ | next chord now |
| ARP | new seed |
| ALGORITHM (turn) | next chord now |
| REC, or ENV held 1.2 s | back to SLOOP |

The MASTER knob is the output level. AMB-1's MIDI out goes to the USB MIDI
port.

Patch series: `patches/fm1-amb/0001` (pool section name can be set at compile
time) and `patches/sloop-fm1-amb/` (`0001` `-Oz` + AMB build and link, `0002`
the instrument's screen, keys and audio path). The build wrapper applies both
and stages the sources in `build/amb`.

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
