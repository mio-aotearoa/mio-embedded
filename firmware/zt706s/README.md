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
(ANALOG, DIGITAL, PHASE, LOFI, VOICE, TRIO, NOISE). MENU on a preset takes one
cycle of a note from that preset and loads it as the generator's Arbitrary
waveform; the generator repeats it at the preset's own pitch.

* The sound is SLOOP's own C (`third_party/sloop-fm1`), through the same host the
  T-Deck app uses (`firmware/tdeck-plus/sloop/`). `firmware/zt706s/sloop_source.c`
  finds the loudest part of the note, waits for a glide to end, asks the engine
  for the pitch, takes one cycle there and scales it to the full code range.
* `patches/OpenOSC/0003` adds the page and the load; `patches/sloop-fm1` builds
  the pure-DSP engines only (no sample ROM, no arena, no drums).
* `firmware/zt706s/build.sh` generates SLOOP's tables into
  `build/zt706s/sloop/felucca_tables.h` before PlatformIO runs.

Limits: the waveform lives in RAM only, like a SCPI-loaded waveform. A power-on
starts with the saved setting, which is usually a built-in shape: choose a SLOOP
preset again after a reset. One cycle is taken from the loudest part of a held
note, so a slow attack and a glide are followed, and the pitch comes from the
engine: a transposed preset plays at its own pitch. A glide longer than about
0.5 s is not followed. The LFO's vibrato, the detuned voices of a pad and the
noise engines do not fit one cycle: such a sound loops with a small step. Not
tried on hardware: see Status.

## CHOPPAH drum source

The generator editor's Wave page also has a **DRUM** row (F1 WAVEFORM). It
opens the DRUM page: the 16 slices of one royalty-free Amen break from
[CHOPPAH](https://github.com/profikid/fm1-break-choppah), the M-VAVE FM-1
break machine. MENU on a slice renders it with CHOPPAH's own C99 playback
engine and loads the result as the generator's Arbitrary waveform. Because the
ZT706S generator repeats its table, the selected slice repeats as a one-voice
drum loop at the break's tempo.

* The engine and ADPCM decoder come from the pinned `choppah-sdk` flake input
  (`third_party/choppah-sdk`); the break and `tools/prep_breaks.py` come from
  `fm1-break-choppah` (`third_party/fm1-break-choppah`).
  `firmware/zt706s/build.sh` generates the 16-slice bank header into
  `build/zt706s/drum/drum_bank.h` before PlatformIO runs.
* `firmware/zt706s/drum_source.c` parses the bank, decodes only the chosen
  slice, renders it through CHOPPAH's playback context at its own tempo and
  resamples it into the module's 255-point Arbitrary table. Its working memory
  is in the `.drum` AXI section because DTCM is full.
* `patches/OpenOSC/0004` adds the DRUM page and the load into the Arbitrary
  waveform.

Limits: the generator module is an external module on USART3 at 9600 baud and
has no speaker, DAC or sequencer of its own; an Arbitrary table is one looping
waveform of at most 255 points. This is therefore a one-voice repeating drum
slice, not a multi-step drum machine or the CHOPPAH pad/FX interface. Only the
selected slice plays; the bank's one bar is 16 slices. As with the SLOOP
source, the loaded waveform is in RAM only: choose a slice again after a
power cycle. Not tried on ZT706S hardware: see Status.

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
sound, the page and the module output are not tried on a ZT706S. The CHOPPAH
drum source builds and its 16 slices pass a host render test; its sound, page
and module output are not tried on a ZT706S.

## Verify

```bash
./scripts/patches.sh status
```
