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
here.

## Verify

```bash
./scripts/patches.sh status
```
