# reTerminal E1002 firmware

Three firmwares share one entrypoint (`build.sh` / `build.py`):

| Variant | Stack | Behaviour |
| --- | --- | --- |
| `coex` (`main` alias) | IDF photoframe + Espressif APSTA + ESP32Drop | **Main firmware: concurrent Wi‑Fi + AirDrop on 2.4 GHz channel 6.** Boots normal photoframe Wi‑Fi (full web UI, uploads, rotation, Home Assistant, Tailscale, RuView CSI) and runs a persistent AirDrop receiver in the background whenever the router is on channel 6. |
| `switch` (`airdrop` alias) | IDF photoframe + ESP32Drop exclusive | Optional exclusive build for networks where the router cannot be placed on channel 6. Normal boot uses Wi‑Fi; hold green wake/select at power-on for a 180-second AirDrop-only window, then display and sleep. |
| `open` | FoA (`foa_sta` + `foa_awdl`) | **Faithful concurrent Wi‑Fi + AWDL** on an open MAC. Separate Rust image for **ESP32-S3** (in-tree FoA / esp-wifi-hal patches). See [`../reterminal-e1002-open/README.md`](../reterminal-e1002-open/README.md). |

### Concurrent Wi‑Fi + AirDrop notes (`main` / `coex`)

* **Router setup:** set your 2.4 GHz Wi‑Fi AP to **channel 6** (20 MHz
  recommended) — channel 6 is the only 2.4 GHz AWDL social channel.
* **Always-on background service:** after Wi‑Fi and the HTTP server start, the
  AirDrop service watches the station and automatically attaches AWDL via APSTA
  whenever the station is on channel 6. Unlimited JPEG/PNG photos can be
  AirDropped without rebooting while the full photoframe web UI (GET and
  POST/PUT/DELETE), buttons, Home Assistant, Tailscale, and RuView CSI stay up.
* **Security & isolation:** ESP32Drop's TLS listener (`:8770`) binds only to
  `awdl0`, and photoframe's HTTP server rejects requests arriving on `awdl0`'s
  link-local IPv6 address (403) so nearby Apple devices can AirDrop photos
  without reaching the web UI.
* **Channel changes & reconnects:** if Wi‑Fi connects on another channel, Wi‑Fi
  continues normally and AirDrop waits (and logs a hint); if Wi‑Fi drops or
  leaves channel 6, AWDL detaches cleanly and re-attaches automatically when the
  station returns to channel 6.
* **Status endpoint:** `GET /api/airdrop` over Wi‑Fi reports live concurrent
  status (`coex_enabled`, `service_running`, `active`, `awdl_locked`,
  `rx_active`, `sta_channel`, `required_channel`, `peers`, `files_ok`,
  `rx_bytes`, `device_name`).
* **Power management:** holds `ESP_PM_CPU_FREQ_MAX` and `WIFI_PS_NONE` while
  AWDL is attached so ECDSA P-256 TLS handshakes stay inside the ~52 ms ch6
  window. On USB power or with deep sleep disabled, Wi‑Fi + AirDrop stay up
  indefinitely; on battery with deep sleep enabled, active transfers extend the
  auto-sleep timer and `airdrop_bridge_stop()` detaches AWDL before deep sleep.

### Open notes

The open image targets **ESP32-S3** (E1002) via local patches on FoA /
`esp-wifi-hal` (`patches/FoA`, `patches/esp-wifi-hal`). It runs real FoA STA
(associate or scan) + AWDL (peer/service events) and transmits companion
READY/SESSION frames on UART1. Panel integration with photoframe is still
separate from `coex`/`switch`.

## Build

Requires ESP-IDF 6.0, Node.js/npm and upstream splash dependencies for
`coex`/`switch`. The `open` variant needs the Rust esp toolchain instead.
Both IDF variants were compiled and linked with **ESP-IDF 6.0.3**
(`c6c28ec49071929fe0a48a258ce16f67b70863b8`), GCC 15.3.0. On macOS (including
Apple Silicon), install ESP-IDF with the [Espressif macOS
instructions](https://docs.espressif.com/projects/esp-idf/en/v6.0/esp32s3/get-started/linux-macos-setup.html);
`nix develop` supplies Node.js, CMake, Ninja and esptool.

```bash
./scripts/patches.sh sync
export IDF_TOOLS_PATH="$PWD/.toolchains/espressif"
. ./.toolchains/esp-idf/export.sh
nix shell nixpkgs#cmake nixpkgs#ninja -c \
  ./firmware/reterminal-e1002/build.sh main    # concurrent Wi-Fi + AirDrop (coex)
nix shell nixpkgs#cmake nixpkgs#ninja -c \
  ./firmware/reterminal-e1002/build.sh switch  # exclusive boot-window fallback
nix shell nixpkgs#cmake nixpkgs#ninja -c \
  ./firmware/reterminal-e1002/build.sh         # switch + coex + open
./firmware/reterminal-e1002/build.sh open      # FoA; no IDF required
```

The IDF builder applies the photoframe, ESP32Drop, and RuView patches, then
generates web/splash assets. Use the minimal Nix shell rather than
`nix develop`: the devShell's Python packages can shadow the project-local
ESP-IDF virtualenv.

### Project-local toolchain

`.toolchains/` is gitignored; nothing is installed system-wide.

```bash
git clone --depth 1 --shallow-submodules -b v6.0.3 --recursive \
  https://github.com/espressif/esp-idf.git .toolchains/esp-idf
export IDF_TOOLS_PATH="$PWD/.toolchains/espressif"
.toolchains/esp-idf/install.sh esp32s3
. .toolchains/esp-idf/export.sh        # now idf.py is on PATH
```

`idf.py` also needs `cmake` and `ninja` on PATH (`nix develop -c` supplies
them, or prepend `nix build nixpkgs#cmake --print-out-paths`). Asset generation
wants `npm` plus `qrcode`, `pillow` and `rsvg-convert`:

```bash
python3 -m venv .toolchains/py
.toolchains/py/bin/pip install qrcode pillow
nix shell nixpkgs#librsvg -c bash -c 'cd third_party/esp32-photoframe && \
  ../../.toolchains/py/bin/python build.py --board seeedstudio_reterminal_e1002 \
  --step webapp --step splash'
```
`--skip-assets` reuses existing assets; `--build-dir PATH` changes the output
parent. If native splash generation fails, use
[`scripts/pack_splash.py`](../../scripts/pack_splash.py) with ImageMagick and
rebuild with `--skip-assets`. Each IDF variant has its own `sdkconfig`.

## Outputs, OTA and flashing

Each `build/e1002-{coex,switch}/` contains:

* `firmware.bin`: merged bootloader, partition table, initial OTA data and app;
  flash at **0x0**.
* `esp32-photoframe.bin`: application only, for OTA.
* `firmware-manifest.json`: image sizes and SHA-256 checksums.

### GitHub Actions auto-release & OTA updates

[`.github/workflows/e1002-release.yml`](../../.github/workflows/e1002-release.yml)
builds the `main` (`coex`) firmware on pushes to `main` touching E1002 files,
on `e1002-v*` tags, or via manual `workflow_dispatch`, and publishes a GitHub
Release tagged `e1002-vYYYY.MMDD.HHMM` (UTC date/time, with `--latest=false`
so the repository's `latest` release stays reserved for T-Deck card assets). Photoframe's OTA
updater points at `mio-aotearoa/mio-embedded` (`0005-ota-mio-embedded-releases.patch`)
and installs `esp32-photoframe-seeedstudio_reterminal_e1002.bin` from the newest
`e1002-v*` release automatically.

`build/e1002-open/` contains `e1002-open.elf` (and `firmware.bin` when
`espflash` is installed). Flash with `espflash flash …`.

```bash
# Main firmware (concurrent Wi-Fi + AirDrop on 2.4 GHz ch6):
python -m esptool --chip esp32s3 -p /dev/ttyACM0 write-flash 0x0 build/e1002-coex/firmware.bin
# Exclusive fallback: build/e1002-switch/firmware.bin
# open: espflash flash build/e1002-open/e1002-open.elf
```

## Validation

```bash
python3 -m unittest discover -s firmware/reterminal-e1002/test -v
scripts/patches.sh status esp32-photoframe ESP32Drop RuView esp-wifi-hal FoA
```

Host tests cover IDF build isolation, default concurrent main config, radio
ownership/channel guards, driver errors, listener shutdown & archive cleanup,
AWDL web-UI isolation, `/api/airdrop` registration, RuView promiscuous sharing,
and the open cargo command shape. On hardware, set your 2.4 GHz router to
**channel 6**, open `http://<frame>.local/api/airdrop` to confirm `active: true`
and `sta_channel: 6`, and send JPEG/PNG photos over AirDrop while using the web
UI.
