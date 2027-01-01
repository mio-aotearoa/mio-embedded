# Agent notes

README.md can only be touched by human

## Prefer existing / public code over homemade

When adding or changing firmware apps:

1. **Reuse first.** Prefer a pinned upstream source (flake input in `flake.lock`,
   synced to `third_party/`), an already-linked
   wadamesh `lib_deps` library, or a well-known open-source piece (protocol
   spec + established parser) over a new naive implementation.
2. **Share common code inside this firmware.** Do not copy the same helper into
   multiple apps. Put shared behaviour under `firmware/tdeck-plus/common/` and
   call it from the apps. Current shared pieces: `http_fetch`, `http_download`,
   `sd_atomic`, `task_spawn`, `psram_alloc`, `game_steer`, `game_canvas`,
   `url_util`, `app_toast`, `cpu_boost`, and under `ime/`: `ime_mode`,
   `ime_cand`, `ime_font`, `ime_zh` (libgooglepinyin), `skk_dict`. If you are
   about to paste a second copy of a TLS/redirect/URL/JSON/task-spawn/steer
   loop, extract it instead.
3. **Do not invent stubs.** Drawer apps must be real: launch, UI, and the
   underlying work (parse / transfer / render / game tick). Caps and
   documented limits are fine; empty handlers and fake success are not.
4. **Host + patch, do not vendor engines.** Games and large runtimes stay as
   flake inputs in `flake.lock` (synced to `third_party/`) with a thin AppPage
   host here and a small series under `patches/`. Do not copy engine trees into
   `firmware/`.
5. **Use libs already in the T-Deck env** when they fit, e.g. **ArduinoJson**
   for JSON (LocalSend), **HTTPClient** via `common/http_fetch` /
   `http_download`, **Lexbor** (TactileBrowser) for HTML, **zstd** for ZIM
   clusters, **esp32-ai** `llm.h` for TinyStories, NeoCalculator
   `ChemDatabase.h` for Elements. Do not hand-roll JSON or a second downloader.
6. **Only write glue when nothing linkable exists.** Example: there is no ESP32
   LocalSend library (official is Flutter; other ports are Rust/TS) — implement
   the [localsend/protocol](https://github.com/localsend/protocol) with
   ArduinoJson + the firmware HTTP stack, not a from-scratch JSON scanner.
7. **Heavy desktop stacks stay out** (full libzim, librime, ONNX mesh-image
   codec). Document the limit; ship a subset or store-and-forward instead of a
   fake port.
8. **Patches / nixfmt:** patch series must not include purely formatting-only
   diffs. Rebase with `scripts/patches.sh`; keep series slim. When editing
   `.nix` files, run **nixfmt** in general — that rule can relax when a more
   important goal conflicts (e.g. keeping a patch free of format-only noise).
9. **Do not bump a stored config version unless the user authorizes it.** Leave
   `TouchPrefsSchema::CURRENT_VERSION` and similar upstream version numbers at
   the value the pinned upstream revision uses. A fork that writes a higher
   number blocks the upstream migrations that come after it. Append a field and
   set its default in `cfgSetDefaults` instead. If you must cross that line, ask
   first and add a temporary migration that folds the higher stored value back
   to the upstream number, in its own small patch, so it is easy to drop once the
   board has saved the upstream number again.

## App map (expected reuse)

| App | Reuse |
|---|---|
| Kiwix | ZIM subset + zstd; Reader; `http_fetch` / `http_download`; `psram_alloc`; IME |
| ESP-AI | `esp32-ai` + `LLM_DEQ_ROW`; `http_download`; `task_spawn` |
| Browser | Lexbor + Duktape; `http_fetch`; `psram_alloc`; IME |
| LocalSend | Protocol v2 + ArduinoJson; `sd_atomic` |
| Download | `http_download` + `url_util`; IME asset presets → `/ime/` |
| IME (JA/ZH) | `ime_engine` + libgooglepinyin + SKK SD dict + `cjk14.bin` font |
| Elements | NeoCalculator `ChemDatabase.h` |
| RuView | ESP32-S3 CSI edge sensing (`components/ruview_sense`, RuView flake input); T-Deck drawer app + E1002 `/api/ruview` |
| OutRun / Voxel | Pinned engine flake inputs; `game_canvas` + `game_steer` |
| SLOOP app (T-Deck) | FM-1 pure-DSP engines (ANALOG, DIGITAL, PHASE, LOFI, VOICE, TRIO, NOISE), `voice.c` and `params.c` compiled from the `sloop-fm1` flake input (`FELUCCA_SUBSET`, `patches/sloop-fm1/`); `common/speaker_i2s` |
| ZT706S | OpenOSC flake input (`third_party/OpenOSC`); thin wrapper in `firmware/zt706s/`; SLOOP's engine presets (`sloop_source.c`, `patches/OpenOSC/0003`) and CHOPPAH drum slices (`drum_source.c`, `patches/OpenOSC/0004`, `choppah-sdk` + `fm1-break-choppah`) as its generator source |
| SLOOP (FM-1) | `sloop-fm1` + `fm1-amb` / `fm1-base` flake inputs (`third_party/sloop-fm1`); thin wrapper in `firmware/sloop-fm1/`; AMB-1 host in `amb_mode.c`; `-Oz` and the pool overlay in `patches/sloop-fm1-amb/`; JieLi toolchain + 3 AC79 SDK files fetched to `.toolchains/fm1/` |

## Docs

Keep README / `docs/` aligned with the tree; drop survey fluff. See
`patches/README.md` for series layout.
