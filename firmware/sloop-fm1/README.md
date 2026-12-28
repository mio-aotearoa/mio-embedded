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
