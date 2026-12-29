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
  include paths and `build_src_filter` for every app plus the arcade/voxel
  engines, `WADAMESH_*` guards, and `CAP_OTA 0` (USB-only updates).
* `0002-app-pages-and-drawer.patch` — `appPageBarCover()` /
  the `appPageBindTextField()` declaration) and the firmware's status helper, the drawer tiles and
  `appLaunch` cases for the apps under `firmware/tdeck-plus/`, trackball/swipe
  steering for the games, the Kiwix → Reader bridge, `wadameshShowAlert`, and
  the system-layer notification chip.
* `0003-reader-fetch-and-progress.patch` — the Reader's own redirect loop (up to
  4 hops, absolute and relative), live fetch-stage labels, the bigger raw
  buffer, and the shared Web font picker.
* `0004-keyboard-ime-and-back.patch` — the page text-field binding
  (`appPageBindTextField()`) and the physical-keyboard routing into it, CJK IME
  hooks for Space / Enter / printable keys, and the
  status-bar back gesture (tap, not touch-down) for every full-screen page.
* `0005-sd-format-menu.patch` — the FAT32 / exFAT chooser behind SD format and
  the deferred format applying the chosen option.
* `0006-wifi-off-on-battery.patch` — Settings → Battery → “Wi‑Fi off on battery”
  (default on). Runtime hold gates `wifiConfigWantsWifi()`; USB clears it, and
  `test/test_touch_prefs_schema.cpp` covers the new trailing field. The field is
  appended without a `CURRENT_VERSION` bump: it defaults in `cfgSetDefaults`, so
  an older blob simply keeps the default.

* **0007-boot-prefs** opens preference snapshots directly, avoiding a second file open and close during startup.
* `0011-manual-time-sync.patch` — Settings → “Sync clock from internet (Wi‑Fi)”
  brings Wi‑Fi up, asks the time server, puts the radio back, gives up after
  45 s, and prints the SNTP request/answer/set lines on the serial console.
* `0015-no-exceptions.patch` — fleet-wide `-fno-exceptions`: no file in this
  firmware or its apps has a `try`/`catch`, and the unwind tables alone filled
  239 KB of the app slot.
* `0016-lexbor-tables-from-sd.patch` — `encoding/multi.c` out of the browser
  `build_src_filter`, since those tables now come from the card.
* `0012-battery-saver-default.patch` — battery saver (idle light sleep) is ON by
  default, in `cfgSetDefaults` and in the Settings wording. One-time flip of
  older installs comes from 0018, not from a version bump.
* `0017-time-ceiling.patch` — `ClockFloorRTC::MAX_PLAUSIBLE_EPOCH` came from
  `__DATE__`, which is 1980-01-01 in a Nix build, so the ceiling was 1983 and
  every clock set (NTP, GPS, companion) was rejected. Falls back to a fixed
  bound when the build date looks impossible.
* `0018-config-version-upstream.patch` (**temporary**) — the config version stays
  at upstream's 74. Earlier builds of this fork saved 75 and 76; when a loaded
  blob has a higher number, the missed battery-saver flip is applied once, the
  blob is rewritten with 74, and a `[PREFS] config ver …` line goes to the
  console. A blob that is already 74 but shorter than today's `Config` came from
  before the fork appended its byte, so it gets the same one-time battery-saver
  flip. Drop the patch once upstream's version passes 76.

## Game engines

* **esp32s3-arcade-3d** `0001` — adapt the upstream `main` engine names, manual
  lateral steering and hill throttle behavior. The firmware host supplies the
  T-Deck display, input, persistence, and PSRAM allocation shims. Trackball
  movement, swipe steering, and center/tap confirmation are wired through
  Wadamesh. Host: `firmware/tdeck-plus/arcade3d/`.
* **voxel-flight** `0001` — `.ino` → `voxel_flight_game.cpp`, OLED → host RGB565
  at panel size, hold-to-bank. `0002` moves the supersampling color/depth
  buffers into PSRAM. Host + `font5x7.h`: `firmware/tdeck-plus/voxel_flight/`.

## Other series

* **esp32-photoframe** — `0001` `EXTRA_COMPONENT_DIRS` for this repo’s
  `components/` and absolute `SDKCONFIG_DEFAULTS`; `0002` the AirDrop boot
  window (hold wake at power-on → receive → display pipeline); `0003` coex
  guards: HTTP mutations blocked while AWDL is active, sleep/rotate deferred.
* **ESP32Drop** — borrow STA for coex.
* **esp-wifi-hal** / **FoA** — ESP32-S3 support.
* **TactileBrowser** (Lexbor via `dir`) — `0001` encoding tables `const`
  (DRAM → flash); `0002` `LXB_UNICODE_NO_NFC`: the URL host converter skips the
  Unicode NFC pass, so the ~690 KB normalization table is no longer linked
  (~116 KB less flash). An ASCII host name is already NFC. `0003` turns the 27
  legacy encoding tables into pointers bound from one SD blob
  (`/browser/lexbor-enc.bin`) and gates the decoder on
  `lxb_encoding_multi_assets_loaded`, so a missing file costs only those
  charsets, never a NULL read.
* **TactileBrowserCore** — text style hook; default ink-on-paper colours.
* **sloop-fm1** — `0001` `FELUCCA_SUBSET`: a build with the pure-DSP engines
  (ANALOG, DIGITAL, PHASE, LOFI, VOICE, TRIO, NOISE) and one track for the
  T-Deck app, so the sample engines, the shared-arena engines, the drums, the
  sequencer and the 283 KB sample ROM are not compiled in (the track array
  drops from four tracks to one: 6.4 KB less RAM).
* **esp32-ai** — `0001` `LLM_DEQ_ROW` for SD-backed weights; `0002`
  `LLM_Q8_ACT_BUF`, so the port supplies the quantised activation buffer: one
  4 KB buffer serves `matvec_q8` and the port's dual-core matvec, not two
  (4 KB less RAM).
* **fm1-amb** — `0001` `EN_POOL_SECTION` in `app/dsp/amb.c`: the working-memory
  section name can be set at compile time, so the FM-1 merge overlays it on
  SLOOP's pool.
* **sloop-fm1-amb** (`dir` = `sloop-fm1`) — `0001` `-Oz` (13 KB less flash) and
  AMB-1 compiled (`-mfprev1`) and linked when `build/amb/amb.c` is staged, with
  `.ambpool` on `.pool`'s address in `app.ld`; `0002` the AMB-1 instrument:
  `amb_mode.c/.h` (screen, panel keys, USB MIDI out), audio ISR branch, panel
  input branch. SLOOP keeps all its functions (the FM-1 build only; the T-Deck
  app still uses `sloop-fm1` `0001` alone).
* **OpenOSC** — `0001` soft rose/plum stock palette (`theme.hpp`, `theme_colors.hpp`,
  `theme_defaults.cpp`); the ZT706S default UI colours. `0002` the Daylight blush
  palette. `0003` SLOOP's engine presets as a generator source: a page in the
  generator editor and the load into the Arbitrary waveform (`OPENOSC_SLOOP`,
  zt706s_firmware only). The host and engines are `firmware/zt706s/sloop_source.c`
  and the T-Deck app's, from `patches/sloop-fm1`.
