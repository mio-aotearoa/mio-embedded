# Patch series

Upstream revisions live only in `flake.lock` (flake inputs). `scripts/sync-third-party.sh`
materializes `third_party/` from those locked inputs. Changes live here as numbered
patches against the pinned revision.

```
patches/<project>/series
patches/<project>/NNNN-name.patch
patches/<project>/dir          # optional nested path
```

```bash
./scripts/patches.sh sync
./scripts/patches.sh apply
./scripts/patches.sh status
nix flake update <input>               # bump the rev in flake.lock
./scripts/patches.sh rebase <project>  # resync from flake.lock and re-apply the series
./scripts/patches.sh refresh <project> # after editing an applied worktree
```

Before `refresh` on wadamesh, restore generated `src/ui-touch/i18n_builtin.h`
(`git checkout -- …`) so the build-time i18n table does not enter the series.
Do not land pure formatting-only diffs in patches.

## wadamesh (`jade-on-mesh/wadamesh-tak`)

* `0001-apps-build-wiring.patch` — the T-Deck env: single-slot partition table,
  `CAP_OTA 0` (USB-only updates), `WADAMESH_*` guards, include paths and
  `build_src_filter` for every app (Kiwix, IME, ESP-AI, Elements, RuView,
  LocalSend, Download, Browser with Lexbor `multi_res.c` excluded, OutRun,
  Voxel, SLOOP).
* `0002-no-exceptions.patch` — fleet-wide `-fno-exceptions`: no file in this
  firmware or its apps has a `try`/`catch`, and the unwind tables alone filled
  239 KB of the app slot.
* `0003-app-pages-and-drawer.patch` — `AppPage.h` helpers (`appPageBarCover()`,
  `appPageBindTextField()` declaration, `appPageSetStatusBarVisible()`), status
  and alert helpers (`meshcomodMarkSdIo`, `wadameshShowAlert`, system-layer
  notification chip), Kiwix → Reader bridge (`wadameshOpenReaderUrl`), drawer
  tiles and `appLaunch` cases for all apps under `firmware/tdeck-plus/`, and
  fullscreen swipe/trackball/keyboard routing for OutRun, Voxel, and SLOOP.
* `0004-reader-fetch-and-progress.patch` — Reader fetch via shared `HttpFetch`
  (with redirect fallback on non-T-Deck envs), live fetch-stage labels, 512 KB
  raw buffer cap, and the shared `readerWebFont()` picker.
* `0005-share-public-tls-roots.patch` — Lua TLS worker uses shared
  `common/tls_roots.h` instead of duplicating `kLuaTlsRoots`.
* `0006-keyboard-ime-and-page-input.patch` — `appPageBindTextField()`
  implementation, physical-keyboard routing into bound page fields, and CJK IME
  hooks for Space / Enter / printable keys.
* `0007-keyboard-key-release.patch` — key-release ring in `TDeckKeyboard*` and
  `handleHwKeyUp()` for apps that hold notes while a key is down (SLOOP).
* `0008-statusbar-back-tap-gesture.patch` — status-bar back gesture fires on
  tap release (with drag slop and hold-time guard) instead of touch-down, so
  scrolls starting near the bar do not exit full-screen pages.
* `0009-sd-format-menu.patch` — FAT32 / exFAT chooser behind SD format and the
  deferred format applying the chosen option.
* `0010-boot-prefs-direct-open.patch` — opens preference snapshots directly in
  `SdNvsPrefs.cpp`, avoiding a redundant `fs->exists()` stat before `open()`.
* `0011-wifi-off-on-battery.patch` — Settings → Battery → “Wi‑Fi off on battery”
  (default on). Runtime hold gates `wifiConfigWantsWifi()`; USB clears it, and
  `test/test_touch_prefs_schema.cpp` covers the new trailing field. The field is
  appended without a `CURRENT_VERSION` bump: it defaults in `cfgSetDefaults`, so
  an older blob simply keeps the default.
* `0012-battery-saver-default.patch` — battery saver (idle light sleep) is ON by
  default, in `cfgSetDefaults` and in the Settings wording. Existing installs
  keep their stored value; there is no flip and no version bump.
* `0013-manual-time-sync.patch` — Settings → “Sync clock from internet (Wi‑Fi)”
  brings Wi‑Fi up, asks the time server, puts the radio back, gives up after
  45 s, and prints the SNTP request/answer/set lines on the serial console.
* `0014-time-ceiling-reproducible-build.patch` — `ClockFloorRTC::MAX_PLAUSIBLE_EPOCH`
  came from `__DATE__`, which is 1980-01-01 in a Nix build, so the ceiling was
  1983 and every clock set (NTP, GPS, companion) was rejected. Falls back to a
  fixed bound when the build date looks impossible.

## Game engines

* **esp32s3-arcade-3d** — `0001` namespaces colliding headers and globals
  (`config.h` → `arcade_config.h`, `utils.*` → `arcade_utils.*`, `timeOfDay` →
  `arcadeTimeOfDay`); `0002` tunes `ACCEL_RAMP` for responsive T-Deck
  auto-throttle and lowers `textures.cpp` to `-O1`; `0003` adds `ARCADE_TDECK_HOST`
  control hints; `0004` moves the player-car vertex and road-segment work arrays
  into PSRAM. Host: `firmware/tdeck-plus/arcade3d/`.
* **voxel-flight** — `0001` `.ino` → `voxel_flight_game.cpp`, OLED → host RGB565
  at panel size, hold-to-bank; `0002` moves the supersampling and terrain/sky
  work buffers into PSRAM. Host + `font5x7.h`: `firmware/tdeck-plus/voxel_flight/`.

## Other series

* **esp32-photoframe** — `0001` `EXTRA_COMPONENT_DIRS` for this repo’s
  `components/`, absolute `SDKCONFIG_DEFAULTS`, and caller-supplied
  `FIRMWARE_VERSION`/`PROJECT_VER`; `0002` the AirDrop boot
  window for the exclusive `switch` build; `0003` always-on concurrent Wi‑Fi +
  AirDrop service on ch6 (`airdrop_bridge_start_coex`, `/api/airdrop` status,
  403 for web UI over `awdl0`, ch6 20 MHz note and scan channel in the setup
  hotspot UI, transfer-aware sleep/rotation, clean stop before deep sleep);
  `0004` `ruview_sense` component and `/api/ruview` endpoint; `0005` points
  OTA updates and manual-upload release links to `mio-aotearoa/mio-embedded`
  (`e1002-v*` releases, preserving `latest` for T-Deck card assets).
* **ESP32Drop** — `0001` borrow live STA driver on ch6 for concurrent coex,
  interface-scoped `:8770` bind, clean shutdown/re-attach.
* **esp-wifi-hal** / **FoA** — `0001` ESP32-S3 support.
* **RuView** — `0001` embedded start/stop lifecycle for CSI sensing (preserving
  an existing promiscuous RX owner such as AWDL); `0002`
  moves the working arrays and SPSC ring buffer in `edge_processing.c` to PSRAM.
* **TactileBrowser** (Lexbor via `dir`) — `0001` `LXB_UNICODE_NO_NFC`: the URL
  host converter skips the Unicode NFC pass, dropping the ~690 KB normalization
  table (~116 KB less flash); `0002` turns the 27 legacy encoding tables into
  pointers bound from one SD blob (`/browser/lexbor-enc.bin`) and gates the
  decoder on `lxb_encoding_multi_assets_loaded`.
* **TactileBrowserCore** — `0001` Lexbor CSS inline-parse API compatibility;
  `0002` `set_text_style` render hook; `0003` default dark-ink-on-paper colours;
  `0004` preserve clickable links inside paragraphs, pass resolved full URLs to
  link handlers, wrap inline runs, and use container-relative child coordinates.
* **esp32-ai** — `0001` `LLM_DEQ_ROW` hook for SD-backed weights; `0002`
  `LLM_Q8_ACT_BUF` hook so the port supplies a shared quantised activation
  buffer (4 KB internal RAM instead of 8 KB).
* **sloop-fm1** — `0001` `FELUCCA_SUBSET`: a build with the pure-DSP engines
  (ANALOG, DIGITAL, PHASE, LOFI, VOICE, TRIO, NOISE) and one track for the
  T-Deck app and ZT706S generator source, omitting sample engines, arena
  engines, drums, sequencer, and the 283 KB sample ROM.
* **fm1-amb** — `0001` `EN_POOL_SECTION` in `app/dsp/amb.c` (and moving
  `mixl`/`mixr`/`rsend` onto `EN_POOL`) so the FM-1 merge overlays AMB-1’s pool
  on SLOOP’s `.pool`; `0002` bridges `px_blend` in `app/ui.c` to SLOOP’s canvas.
* **sloop-fm1-amb** (`dir` = `sloop-fm1`) — `0001` `-Oz` (13 KB less flash;
  `amb.o` at `-Os`; LTO/ICF/outliner with `ld.lld`), AMB-1/font build wiring
  (`build.py`, `gen_font.py`), `.ambpool`/`.canvas` linker layout (`app.ld`),
  `FL_AMB` flash sector (`fm1_flash.h`), and buffer relocations off `.pool`;
  `0002` the AMB-1 instrument host (`amb_mode.c/.h`) and its hooks in
  `felucca.c`, `audio.c`, `gfx.c`, `main.c`, `ui_draw.c`, and `ui_input.c`
  (FM-1 build only); `0003` zero-loss flash reductions (−12.5 KB: deduplicated
  `DS_KITS` sound pool, unpadded ASCII+`Ü` BDF fonts, long-run splash RLE,
  parallel icon maps, `uint16_t` `LFO_HZ_X100`, outliner reruns + merge-functions);
  `0004` UPKR boot-pack (−5.9 KB: packs `.ram_text`/`.c1_text`/`.data` and the
  boot splash with `upkr` and `fm1-base`'s `boot_upkr.h`/`boot_pack.py`,
  decompressing at boot via `.pool` scratch with RLE/raw fallback when `UPKR`
  is unset).
* **OpenOSC** — `0001` soft rose/plum stock dark palette and matching Daylight
  blush light palette; `0002` SLOOP’s engine presets as a generator source
  (`OPENOSC_SLOOP`, `zt706s_firmware` only); `0003` CHOPPAH’s 16-slice drum
  source (`OPENOSC_DRUM`) with `.drum` AXI section in `ld/application.ld`.
