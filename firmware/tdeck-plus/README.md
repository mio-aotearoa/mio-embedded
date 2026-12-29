# T-Deck Plus

wadamesh-tak as published, plus apps in this directory compiled into its T-Deck
PlatformIO env by `patches/wadamesh/`.

## Apps

| Drawer | Code | Notes |
|---|---|---|
| Kiwix | `kiwix/` | ZIM on SD → Reader; catalogue + download over Wi‑Fi |
| ESP-AI | `esp32ai/` | TinyStories from SD (`third_party/esp32-ai`) |
| Browser | `browser/` | Lexbor (TactileBrowser core) + Duktape inline JS |
| Web | upstream | wadamesh Reader (text extract) |
| LocalSend | `localsend/` | protocol v2 send + receive; ArduinoJson + HTTP |
| Download | `downloader/` | any HTTP(S) URL → SD |
| Elements | `periodic/` | NeoCalculator `ChemDatabase.h` |
| RuView | `ruview/` | on-device CSI sensing (presence, breathing, heart rate, fall) via `components/ruview_sense` |
| OutRun | `arcade3d/` | fullscreen host + TFT shim; Enter selects, Q exits; engine from flake.lock |
| Voxel Flight | `voxel_flight/` | host; engine from flake.lock |
| SLOOP | `sloop/` | the FM-1's pure-DSP engines (sloop-fm1) as a playable synth; engine from flake.lock |

Shared under `common/`: `http_fetch`, `http_download`, `sd_atomic`,
`task_spawn`, `psram_alloc`, `game_steer`, `game_canvas`, `url_util`,
`tls_roots`, `app_toast`, `cpu_boost`, `speaker_i2s`. IME under `ime/`: Japanese (romaji→kana→SKK) and
Chinese (libgooglepinyin); dictionaries + `cjk14.bin` on `/ime/` (see
`docs/cjk-rendering.md`, `scripts/ime-assets.sh`).

## Card assets (first use)

The image no longer carries the big data tables; the apps fetch them from this
repository's **latest** release and keep them on the card:

| File | On card | Who fetches it |
|---|---|---|
| `dict_pinyin.dat`, `skk_mdic.bin`, `cjk14.bin` | `/ime/` | Download presets |
| `esp32ai-vocab.bin`, `esp32ai-tokenizer.bin` | `/esp32ai/tinystories/vocab.bin`, `tokenizer.bin` | ESP-AI download rows |
| `lexbor-enc.bin` | `/browser/` | Browser, on its first open |

`scripts/assets-release.sh` builds the files; `.github/workflows/assets.yml`
publishes them as the `assets` release (`--latest`). The ESP-AI tables come from
`scripts/esp32ai-tables.py`, the Lexbor ones from `scripts/lexbor-tables.py`.

## Layout

```
firmware/tdeck-plus/   apps + build.sh
patches/wadamesh/      app wiring, drawer, trackball/swipe controls, and settings
patches/esp32-ai/      LLM_DEQ_ROW hook for SD-backed TinyStories weights
patches/esp32s3-arcade-3d/   upstream main compatibility and game behavior
patches/voxel-flight/        RGB565 host framebuffer and PSRAM plane buffers
third_party/            synced from flake.lock (wadamesh, arcade-3d, voxel-flight, …)
```

Engines are not vendored: pin + patch only.

## Build

```bash
./scripts/patches.sh sync               # materialize third_party/ from flake.lock
firmware/tdeck-plus/build.sh            # LilyGo_TDeck_companion_radio_touch
firmware/tdeck-plus/build.sh -t upload
nix run .#firmware
```

`build.sh` applies the wadamesh, browser, esp32-ai and game series, refuses a
non-wadamesh-tak checkout, then `pio run`. Status: `./scripts/patches.sh status wadamesh`.

## Kiwix

1. Put `.zim` files on the SD card (or download from the catalogue).
2. **Apps → Kiwix** → pick archive → title search → article opens in Reader.

Limits: title-index search only; no ZIM-internal link follow; LZMA2/XZ clusters
rejected (use zstd); large articles capped. See `docs/architecture.md`.
