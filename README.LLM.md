# meshcore-tdeck-and-photoframe

Four firmwares built from upstream sources pinned in `flake.lock` plus local
patch series (`patches/`, `scripts/patches.sh`). Nothing upstream is copied
into the tree.

| Firmware | Hardware | What runs |
|---|---|---|
| [`firmware/tdeck-plus`](firmware/tdeck-plus) | LilyGO T-Deck Plus | wadamesh-tak + drawer apps (Kiwix, ESP-AI, Browser, LocalSend, Download, Elements, RuView, OutRun, Voxel Flight, SLOOP) |
| [`firmware/reterminal-e1002`](firmware/reterminal-e1002) | Seeed reTerminal E1002 | photoframe + AirDrop (`switch` / `coex`) and FoA open concurrent radio |
| [`firmware/zt706s`](firmware/zt706s) | ZT706S scopemeter (STM32H7B0) | OpenOSC oscilloscope, multimeter and signal generator |
| [`firmware/sloop-fm1`](firmware/sloop-fm1) | M-VAVE FM-1 groovebox (JieLi AC79) | SLOOP groovebox firmware |

```bash
git clone <this-repo> && cd <this-repo>
./scripts/patches.sh sync    # materialize third_party/ from flake.lock
./scripts/patches.sh apply
./scripts/patches.sh status
nix flake update wadamesh    # bump the upstream rev in flake.lock only
./scripts/patches.sh rebase wadamesh
```

Details: [`docs/architecture.md`](docs/architecture.md),
[`patches/README.md`](patches/README.md).

## T-Deck Plus

Base: `jade-on-mesh/wadamesh-tak` (flake input `wadamesh`, synced to
`third_party/wadamesh`). Apps live under
`firmware/tdeck-plus/` and are wired in by `patches/wadamesh/` (build filter,
drawer tiles, Reader bridge, Wi‑Fi-off-on-battery). Game engines are flake
inputs (`esp32s3-arcade-3d`, `voxel-flight`) with small host patches; hosts stay
in this repo.

**Web** = wadamesh Reader (text). **Browser** = Lexbor via pinned
TactileBrowser core (`firmware/tdeck-plus/browser/`). LocalSend send+receive is
ours (protocol v2). Shared HTTP(S)→SD downloads: `common/http_download.cpp`.

```bash
./scripts/patches.sh sync
nix run .#firmware
nix run .#firmware -- -t upload
# or
nix develop -c firmware/tdeck-plus/build.sh
```

Nix systems: `x86_64-linux`, `aarch64-linux`, `aarch64-darwin`, `x86_64-darwin`.
Images land in `third_party/out/`. Hermetic host tests: `nix build` →
`result/bin/test_zim_archive`.

## reTerminal E1002

```bash
export IDF_TOOLS_PATH="$PWD/.toolchains/espressif"
. .toolchains/esp-idf/export.sh
nix shell nixpkgs#cmake nixpkgs#ninja -c \
  ./firmware/reterminal-e1002/build.sh main    # concurrent Wi-Fi + AirDrop (ch6)
```

See [`firmware/reterminal-e1002/README.md`](firmware/reterminal-e1002/README.md).

## ZT706S

Upstream: [`bve/OpenOSC`](https://github.com/bve/OpenOSC) (flake input `openosc`,
synced to `third_party/OpenOSC`). The wrapper builds OpenOSC's ZT706S recovery
(ZTK) and application (OSC) images; upstream vendors its own libraries.

```bash
./scripts/patches.sh sync
nix develop -c firmware/zt706s/build.sh
```

See [`firmware/zt706s/README.md`](firmware/zt706s/README.md) for outputs and
install notes.

## SLOOP (M-VAVE FM-1)

Upstream: [`isod89/sloop-fm1`](https://github.com/isod89/sloop-fm1) (flake input
`sloop-fm1`, synced to `third_party/sloop-fm1`). The FM-1 uses a JieLi AC79
SoC, not an ESP32. The build needs the JieLi Linux toolchain and three AC79 SDK
files; the wrapper downloads both into `.toolchains/fm1/` and checks their
hashes.

```bash
nix run .#sloop-fm1                    # package identity FM-1_900
nix run .#sloop-fm1 -- --release 2.8   # release package
```

See [`firmware/sloop-fm1/README.md`](firmware/sloop-fm1/README.md) for outputs
and install notes.

```bash
nix build .#host-tests \
  && ./result/bin/test_zim_archive \
  && ./result/bin/test_airdrop_companion
```

## Licensing

wadamesh / MeshCore fork / esp32-photoframe / OpenOSC / this repo’s own code — GPL-3.0.
ESP32Drop — 0BSD. FoA — MIT OR Apache-2.0. zstd — BSD-3 / GPL-2. See each
synced `third_party/*/LICENSE`.
