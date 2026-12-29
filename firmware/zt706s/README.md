# ZT706S

OpenOSC firmware for the ZT706S handheld oscilloscope multimeter (STM32H7B0).
The upstream project is [`bve/OpenOSC`](https://github.com/bve/OpenOSC), pinned
as the `openosc` flake input and materialized at `third_party/OpenOSC`.

This directory is a thin build wrapper: nothing from upstream is copied here.
Upstream already ships the ZT706S PlatformIO environments (`zt706s_recovery`,
`zt706s_firmware`); local changes, if any, belong in `patches/OpenOSC/`.

## Build

```bash
./scripts/patches.sh sync
nix develop -c firmware/zt706s/build.sh             # both images
nix develop -c firmware/zt706s/build.sh recovery    # recovery only
nix develop -c firmware/zt706s/build.sh firmware    # application only
```

PlatformIO downloads the STM32 platform and ARM toolchain on the first build
into `.platformio/` (git-ignored). OpenOSC's vendored libraries stay in the
upstream tree under `third_party/OpenOSC/vendor/`.

## SLOOP generator source

The generator editor's Wave page has a **SLOOP** row (F1 WAVEFORM). It opens the
SLOOP page: the FM-1 SLOOP's seven pure-DSP engines and their 92 factory presets
(ANALOG, DIGITAL, PHASE, LOFI, VOICE, TRIO, NOISE). MENU on a preset renders one
cycle of a 220 Hz note from that preset and loads it as the generator's
Arbitrary waveform; the generator then repeats it at 220 Hz.

* The sound is SLOOP's own C (`third_party/sloop-fm1`), through the same host the
  T-Deck app uses (`firmware/tdeck-plus/sloop/`). `firmware/zt706s/sloop_source.c`
  renders the cycle and scales it to the full code range.
* `patches/OpenOSC/0003` adds the page and the load; `patches/sloop-fm1` builds
  the pure-DSP engines only (no sample ROM, no arena, no drums).
* `firmware/zt706s/build.sh` generates SLOOP's tables into
  `build/zt706s/sloop/felucca_tables.h` before PlatformIO runs.

Limits: the waveform lives in RAM only, like a SCPI-loaded waveform. A power-on
starts with the saved setting, which is usually a built-in shape: choose a SLOOP
preset again after a reset. One cycle at 220 Hz is taken from the steady state
of a held note, so a preset with a slow attack or a long glide may show a
shorter part of its tone. Not tried on hardware: see Status.

## Outputs

* `third_party/OpenOSC/.pio/build/zt706s_recovery/OpenOSC-Recovery-ZT706S.ZTK`
  — recovery image for the first install.
* `third_party/OpenOSC/.pio/build/zt706s_firmware/OpenOSC-Firmware-ZT706S.OSC`
  — application image for recovery updates.

Install steps and safe USB wiring are in the
[OpenOSC installation guide](https://github.com/bve/OpenOSC/wiki/Installation).
The USB port shares ground with the measurement inputs; read the
[USB precautions](https://github.com/bve/OpenOSC/wiki/USB-and-Remote-Mode)
before connecting a computer.

## Status

Upstream marks the ZT706S target as not yet run on hardware. This repository
only wraps the upstream build; flashing and on-device behavior are unverified
here. The SLOOP generator source builds, and its render passes a host test; the
sound, the page and the module output are not tried on a ZT706S.

## Verify

```bash
./scripts/patches.sh status
```
