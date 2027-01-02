# Nix flake for the T-Deck Plus firmware.
#
# The firmware is wadamesh plus this repository's Kiwix app, wired in by
# patches/wadamesh/. Upstream sources are pinned in flake.lock as flake inputs
# (flake = false); scripts/sync-third-party.sh copies them into third_party/ for
# the patch series and the PlatformIO build.
#
# PlatformIO normally downloads the espressif32 platform, the Xtensa toolchain
# and the libraries from the registry, which the Nix build sandbox blocks. The
# pinned PlatformIO packages and libraries live in
# firmware/tdeck-plus/platformio-deps.nix, so the flake exposes:
#
#   nix build                   hermetic host tests: ZIM parser, browser JS, AirDrop
#   nix build .#tdeck-firmware  hermetic T-Deck Plus firmware
#   nix build .#sloop-firmware hermetic FM-1 firmware (SLOOP + AMB-1)
#   nix run .#firmware          build in the checkout (network, uses PlatformIO)
#   nix develop                 same toolchain as `nix run .#firmware`, interactive
#
# The builder runs on the checkout it is invoked from, materializes third_party
# from the locked flake inputs, and applies the patch series; it never touches
# the Nix store copy.
{
  description = "T-Deck Plus firmware: wadamesh base + Kiwix ZIM app";

  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
    # Upstream source repositories. Revisions live only in flake.lock:
    #   nix flake update wadamesh
    #   ./scripts/patches.sh rebase wadamesh
    zstd = {
      url = "github:facebook/zstd";
      flake = false;
    };
    # Duktape's git repo ships raw sources only, and the amalgamation is what the
    # firmware builds against. This is the same 2.7.0 tarball scripts/duktape.sh
    # pins by SHA-256 for the device build, so the host test runs the same engine.
    duktape = {
      url = "https://duktape.org/duktape-2.7.0.tar.xz";
      flake = false;
    };
    wadamesh = {
      url = "github:jade-on-mesh/wadamesh-tak";
      flake = false;
    };
    esp32-photoframe = {
      url = "github:aitjcize/esp32-photoframe";
      flake = false;
    };
    esp32-drop = {
      url = "github:s-iwaki-d/ESP32Drop";
      flake = false;
    };
    foa = {
      url = "github:esp32-open-mac/FoA";
      flake = false;
    };
    esp-wifi-hal = {
      url = "github:esp32-open-mac/esp-wifi-hal";
      flake = false;
    };
    esp32-ai = {
      url = "github:slvDev/esp32-ai";
      flake = false;
    };
    esp32s3-arcade-3d = {
      url = "github:davidmonterocrespo24/esp32s3-arcade-3d";
      flake = false;
    };
    voxel-flight = {
      url = "github:lewtheegg/voxel-flight";
      flake = false;
    };
    neocalculator = {
      url = "github:El-EnderJ/NeoCalculator";
      flake = false;
    };
    lvgl-pinyin-ime = {
      url = "github:VanillaNahida/lvgl_pinyin_ime";
      flake = false;
    };
    tactile-browser = {
      url = "github:NellowTCS/TactileBrowser";
      flake = false;
    };
    # TactileBrowser's nested repositories, pinned as first-class inputs so its
    # full tree comes from flake.lock too.
    elk = {
      url = "github:cesanta/elk";
      flake = false;
    };
    lvgl = {
      url = "github:lvgl/lvgl";
      flake = false;
    };
    lexbor = {
      url = "github:NellowTCS/lexbor";
      flake = false;
    };
    openosc = {
      url = "github:bve/OpenOSC";
      flake = false;
    };
    ruview = {
      url = "github:ruvnet/RuView";
      flake = false;
    };
    # SLOOP: the M-VAVE FM-1 groovebox firmware (JieLi AC79, not ESP32).
    # `nix build .#sloop-firmware` builds it in the sandbox; the three AC79 SDK
    # files are pinned fixed-output fetches in firmware/sloop-fm1/ac79-sdk.nix.
    sloop-fm1 = {
      url = "github:isod89/sloop-fm1";
      flake = false;
    };
    # AMB-1: a generative ambient instrument for the same M-VAVE FM-1, built on
    # charlesvestal/fm1-base. Its whole instrument is app/dsp/amb.c plus amb.h;
    # this repository merges that into the SLOOP firmware as a second instrument.
    fm1-amb = {
      url = "github:charlesvestal/fm1-amb";
      flake = false;
    };
    # The FM-1 base AMB-1 builds on. Only include/fastmath.h is used here: amb.c
    # needs its float-only maths (the FM-1 links no libm).
    fm1-base = {
      url = "github:charlesvestal/fm1-base";
      flake = false;
    };
    # pi32v2-llvm: LLVM 23.1.8 with the pi32v2 target patches for the FM-1's
    # JieLi AC791N core (tidelands/pi32v2-llvm). Built by
    # firmware/sloop-fm1/pi32v2-toolchain.nix, so the FM-1 build needs no
    # download of JieLi's closed Linux toolchain.
    pi32v2-llvm = {
      url = "github:tidelands/pi32v2-llvm/pi32v2-23.1.8-6";
      flake = false;
    };
    # The pi32v2 runtime (atomics, sync) folded into compiler-rt's builtins.
    pi32v2-isa = {
      url = "github:tidelands/pi32v2-isa/184ce0f0b2ce47fc19c323f8b00c3ab10160411f";
      flake = false;
    };
    # CHOPPAH: the M-VAVE FM-1 break machine. The ZT706S drum source uses its
    # portable C99 engine/ADPCM SDK and its royalty-free Amen break bank.
    choppah-sdk = {
      url = "github:profikid/choppah-sdk/d238f8a55d40db3851b3f2190d3f106719668e5a";
      flake = false;
    };
    fm1-break-choppah = {
      url = "github:profikid/fm1-break-choppah/621645f7d6ed43a1ec2a048ad9c38f40a4493b1a";
      flake = false;
    };
    # m-bootloader: open-source bootloader for the M-VAVE FM-1 (JieLi AC791N).
    m-bootloader = {
      url = "github:tidelands/m-bootloader";
      flake = false;
    };
  };

  outputs =
    {
      self,
      nixpkgs,
      zstd,
      duktape,
      wadamesh,
      esp32-photoframe,
      esp32-drop,
      foa,
      esp-wifi-hal,
      esp32-ai,
      esp32s3-arcade-3d,
      voxel-flight,
      neocalculator,
      lvgl-pinyin-ime,
      tactile-browser,
      elk,
      lvgl,
      lexbor,
      openosc,
      ruview,
      sloop-fm1,
      fm1-amb,
      fm1-base,
      pi32v2-llvm,
      pi32v2-isa,
      choppah-sdk,
      fm1-break-choppah,
      m-bootloader,
      ...
    }:
    let
      systems = [
        "x86_64-linux"
        "aarch64-linux"
        "aarch64-darwin"
        "x86_64-darwin"
      ];
      forAllSystems =
        f:
        nixpkgs.lib.genAttrs systems (
          system:
          f {
            inherit system;
            pkgs = import nixpkgs { inherit system; };
          }
        );
    in
    {
      packages = forAllSystems (
        {
          system,
          pkgs,
        }:
        let
          # Prefer the C/C++ toolchain from stdenv so Darwin uses the clang
          # that Nix wires for the platform; fall back to gcc/g++ names below.
          cc = pkgs.stdenv.cc;

          # The third_party/ tree, materialized from the locked flake inputs.
          # Nested TactileBrowser repos (elk/lvgl/lexbor) are placed where
          # the browser build expects them.
          thirdParty = pkgs.stdenvNoCC.mkDerivation {
            pname = "tdeck-third-party-sources";
            version = "1";
            dontUnpack = true;
            dontFixup = true;
            buildPhase = ''
              runHook preBuild
              mkdir -p $out
              cp -r ${wadamesh} $out/wadamesh
              cp -r ${esp32-photoframe} $out/esp32-photoframe
              cp -r ${esp32-drop} $out/ESP32Drop
              cp -r ${foa} $out/FoA
              cp -r ${esp-wifi-hal} $out/esp-wifi-hal
              cp -r ${esp32-ai} $out/esp32-ai
              cp -r ${esp32s3-arcade-3d} $out/esp32s3-arcade-3d
              cp -r ${voxel-flight} $out/voxel-flight
              cp -r ${neocalculator} $out/neocalculator
              cp -r ${lvgl-pinyin-ime} $out/lvgl_pinyin_ime
              cp -r ${zstd} $out/zstd
              cp -r ${tactile-browser} $out/TactileBrowser
              cp -r ${openosc} $out/OpenOSC
              cp -r ${ruview} $out/RuView
              cp -r ${sloop-fm1} $out/sloop-fm1
              cp -r ${fm1-amb} $out/fm1-amb
              cp -r ${fm1-base} $out/fm1-base
              cp -r ${choppah-sdk} $out/choppah-sdk
              cp -r ${fm1-break-choppah} $out/fm1-break-choppah
              cp -r ${m-bootloader} $out/m-bootloader
              chmod -R u+w $out/TactileBrowser
              rm -rf $out/TactileBrowser/tactilebrowser_core/elk \
                $out/TactileBrowser/tactilebrowser_core/lvgl \
                $out/TactileBrowser/tactilebrowser_core/lexbor
              cp -r ${elk} $out/TactileBrowser/tactilebrowser_core/elk
              cp -r ${lvgl} $out/TactileBrowser/tactilebrowser_core/lvgl
              cp -r ${lexbor} $out/TactileBrowser/tactilebrowser_core/lexbor
              chmod -R u+w $out
              runHook postBuild
            '';
            installPhase = "true";
            meta = with pkgs.lib; {
              description = "Upstream T-Deck/E1002/ZT706S sources pinned in flake.lock";
              license = licenses.gpl3Plus;
              platforms = platforms.unix;
            };
          };

          hostTests = pkgs.stdenv.mkDerivation {
            pname = "tdeck-kiwix-host-tests";
            version = "0.1.0";
            src = ./.;
            nativeBuildInputs = [
              cc
              pkgs.gnumake
            ];
            dontConfigure = true;
            dontFixup = true;
            buildPhase = ''
              runHook preBuild
              mkdir -p build/obj
              for f in ${zstd}/lib/common/*.c ${zstd}/lib/decompress/*.c; do
                $CC -O1 -DZSTD_DISABLE_ASM=1 \
                  -I${zstd}/lib -I${zstd}/lib/common \
                  -c "$f" -o "build/obj/$(basename "$f" .c).o"
              done
              $CXX -std=gnu++17 -O1 -Wall -Wextra \
                -I firmware/tdeck-plus/kiwix -I firmware/tdeck-plus/common -I ${zstd}/lib \
                firmware/tdeck-plus/test/host/test_zim_archive.cpp \
                firmware/tdeck-plus/kiwix/zim_reader.cpp \
                build/obj/*.o -o build/test_zim_archive
              ./build/test_zim_archive
              $CC -std=c11 -O1 -Wall -Wextra \
                -I firmware/reterminal-e1002/companion \
                -c firmware/reterminal-e1002/companion/airdrop_companion.c \
                -o build/obj/airdrop_companion.o
              $CXX -std=gnu++17 -O1 -Wall -Wextra \
                -I firmware/reterminal-e1002/companion \
                firmware/reterminal-e1002/companion/test/test_airdrop_companion.cpp \
                build/obj/airdrop_companion.o -o build/test_airdrop_companion
              ./build/test_airdrop_companion
              DUK=$(find ${duktape} -name duktape.c -path '*/src/duktape.c' | head -1)
              if [ -z "$DUK" ]; then
                echo "error: duktape.c not found in the pinned Duktape input" >&2
                exit 1
              fi
              # js_engine.cpp allocates through common/psram_alloc.h, so the
              # host build needs that directory too (no ESP heap in the include).
              $CXX -std=gnu++17 -O1 -Wall -Wextra \
                -I firmware/tdeck-plus/browser -I firmware/tdeck-plus/common \
                -I "$(dirname "$DUK")" \
                firmware/tdeck-plus/test/host/test_browser_js.cpp \
                firmware/tdeck-plus/browser/js_engine.cpp \
                "$DUK" -o build/test_browser_js -lm
              ./build/test_browser_js
              $CXX -std=gnu++17 -O1 -Wall -Wextra \
                -I firmware/tdeck-plus -I firmware/tdeck-plus/ime \
                firmware/tdeck-plus/test/host/test_ime_logic.cpp \
                firmware/tdeck-plus/ime/romaji_kana.cpp \
                -o build/test_ime_logic
              ./build/test_ime_logic
              runHook postBuild
            '';
            installPhase = ''
              mkdir -p $out/bin
              cp build/test_zim_archive $out/bin/
              cp build/test_airdrop_companion $out/bin/
              cp build/test_browser_js $out/bin/
              cp build/test_ime_logic $out/bin/
            '';
            meta = with pkgs.lib; {
              description = "T-Deck host tests: ZIM, browser JS, AirDrop, IME logic (hermetic)";
              license = licenses.gpl3Plus;
              platforms = platforms.unix;
            };
          };

          tdeckBuilder = pkgs.writeShellApplication {
            name = "tdeck-build";
            runtimeInputs = [
              pkgs.platformio
              pkgs.git
              pkgs.python3
              pkgs.gnumake
              pkgs.cacert
              pkgs.curl
              pkgs.which
              pkgs.coreutils
              pkgs.findutils
            ];
            text = ''
              # Run from the repository checkout, not from the store copy: the
              # patch series writes into third_party/, and PlatformIO keeps its
              # downloads in .platformio/.
              root="$(pwd)"
              if [ ! -d "$root/firmware/tdeck-plus" ]; then
                echo "error: run this from the repository root (firmware/tdeck-plus not found)" >&2
                exit 1
              fi

              cd "$root"
              ./scripts/sync-third-party.sh --from "${thirdParty}"
              ./scripts/patches.sh apply wadamesh RuView TactileBrowser TactileBrowserCore \
                esp32-ai esp32s3-arcade-3d voxel-flight sloop-fm1
              ./scripts/duktape.sh
              # The SLOOP app compiles the FM-1's DSP from third_party/sloop-fm1;
              # its sine and envelope tables are a generated header.
              mkdir -p build/sloop
              python3 third_party/sloop-fm1/tools/gen_tables.py build/sloop/felucca_tables.h

              export PLATFORMIO_CORE_DIR="''${PLATFORMIO_CORE_DIR:-$root/.platformio}"
              export PLATFORMIO_SETTING_ENABLE_TELEMETRY=false
              export SSL_CERT_FILE="''${SSL_CERT_FILE:-${pkgs.cacert}/etc/ssl/certs/ca-bundle.crt}"
              mkdir -p "$PLATFORMIO_CORE_DIR"

              echo "==> wadamesh rev: $(python3 -c 'import json; print(json.load(open("flake.lock"))["nodes"]["wadamesh"]["locked"]["rev"])')"
              echo "==> PlatformIO core dir: $PLATFORMIO_CORE_DIR"
              cd third_party/wadamesh
              exec pio run -e "''${PIOENV:-LilyGo_TDeck_companion_radio_touch}" "$@"
            '';
            meta = with pkgs.lib; {
              description = "Build the T-Deck Plus firmware (wadamesh + Kiwix)";
              license = licenses.gpl3Plus;
              platforms = platforms.unix;
            };
          };

          # Hermetic T-Deck Plus firmware build: pinned sources, patches, the
          # PlatformIO packages and libraries, Duktape and SLOOP tables. No
          # network access in the sandbox.
          tdeckFirmware = import ./firmware/tdeck-plus/firmware.nix {
            inherit pkgs thirdParty duktape;
            src = ./.;
            patches = ./patches;
          };

          # SLOOP (M-VAVE FM-1). The pi32v2 LLVM toolchain is built by
          # firmware/sloop-fm1/pi32v2-toolchain.nix from the pinned flake inputs;
          # the AC79 SDK files stay in .toolchains/fm1/ (fetched by the wrapper).
          pi32v2 = import ./firmware/sloop-fm1/pi32v2-toolchain.nix {
            inherit pkgs;
            inherit pi32v2-llvm pi32v2-isa;
          };

          upkr = import ./firmware/sloop-fm1/upkr.nix { inherit pkgs; };

          # Hermetic FM-1 firmware build: pinned sources, patches, SDK files and
          # the Nix pi32v2 toolchain, so `nix build .#sloop-firmware` works in the
          # sandbox without network access.
          sloopFirmware = import ./firmware/sloop-fm1/firmware.nix {
            inherit pkgs upkr;
            inherit sloop-fm1 fm1-amb fm1-base;
            pi32v2-toolchain = pi32v2.pi32v2-toolchain;
            patches = ./patches;
            ac79Sdk = import ./firmware/sloop-fm1/ac79-sdk.nix { inherit pkgs; };
          };

          mBootloader = import ./firmware/sloop-fm1/m-bootloader.nix {
            inherit
              pkgs
              m-bootloader
              upkr
              system
              ;
            pi32v2-llvm = pi32v2.pi32v2-llvm;
          };

          zt706sFirmware = import ./firmware/zt706s/firmware.nix {
            inherit pkgs thirdParty;
            src = ./.;
            patches = ./patches;
          };

          e1002Firmware =
            variant:
            import ./firmware/reterminal-e1002/firmware.nix {
              inherit pkgs variant;
              src = ./.;
              patches = ./patches;
              sources = {
                inherit esp32-photoframe;
                ESP32Drop = esp32-drop;
                RuView = ruview;
              };
            };

          sloopBuilder = pkgs.writeShellApplication {
            name = "sloop-build";
            runtimeInputs = [
              (pkgs.python3.withPackages (ps: [ ps.pillow ]))
              pkgs.git
              pkgs.curl
              pkgs.xz
              pkgs.gnumake
              pkgs.gnutar
              pkgs.which
              pkgs.coreutils
              pkgs.findutils
              upkr
              pkgs.gcc
              pkgs.cacert
            ];
            text = ''
              root="$(pwd)"
              if [ ! -d "$root/firmware/sloop-fm1" ]; then
                echo "error: run this from the repository root (firmware/sloop-fm1 not found)" >&2
                exit 1
              fi

              export SSL_CERT_FILE="''${SSL_CERT_FILE:-${pkgs.cacert}/etc/ssl/certs/ca-bundle.crt}"
              # Use the Nix-built pi32v2 LLVM toolchain, not a downloaded one.
              export JIELI_TOOLCHAIN="${pi32v2.pi32v2-toolchain}"
              export JIELI_DOCKER=0
              exec "$root/firmware/sloop-fm1/build.sh" --from "${thirdParty}" "$@"
            '';
            meta = with pkgs.lib; {
              description = "Build the SLOOP firmware for the M-VAVE FM-1";
              license = licenses.gpl3Plus;
              platforms = platforms.unix;
            };
          };
        in
        {
          default = hostTests;
          host-tests = hostTests;
          third-party = thirdParty;
          tdeck-builder = tdeckBuilder;
          tdeck-firmware = tdeckFirmware;
          sloop-builder = sloopBuilder;
          pi32v2-llvm = pi32v2.pi32v2-llvm;
          pi32v2-toolchain = pi32v2.pi32v2-toolchain;
          sloop-firmware = sloopFirmware;
          m-bootloader = mBootloader;
          zt706s-firmware = zt706sFirmware;
          e1002-firmware = e1002Firmware "coex";
          e1002-switch-firmware = e1002Firmware "switch";
        }
      );

      apps = forAllSystems (
        {
          system,
          pkgs,
        }:
        {
          firmware = {
            type = "app";
            program = "${self.packages.${system}.tdeck-builder}/bin/tdeck-build";
          };
          sloop-fm1 = {
            type = "app";
            program = "${self.packages.${system}.sloop-builder}/bin/sloop-build";
          };
          default = self.apps.${system}.firmware;
        }
      );

      devShells = forAllSystems (
        {
          system,
          pkgs,
        }:
        {
          default = pkgs.mkShell {
            packages = [
              pkgs.platformio
              pkgs.git
              # python3 with Pillow: PlatformIO, and SLOOP's build (tools/build.py).
              (pkgs.python3.withPackages (ps: [ ps.pillow ]))
              pkgs.gnumake
              pkgs.cacert
              pkgs.coreutils
              pkgs.findutils
              pkgs.curl
              pkgs.which
              pkgs.xz
              pkgs.gnutar
              # E1002 asset generation / flashing helpers. ESP-IDF itself is
              # still installed outside Nix (see firmware/reterminal-e1002/README.md).
              pkgs.nodejs
              pkgs.esptool
              pkgs.cmake
              pkgs.ninja
              # wadamesh's scripts/run-host-tests.sh wants a real g++ (Apple's
              # /usr/bin/g++ is clang); CI runs that suite in this shell.
              pkgs.gcc
              # `nix develop -c nixfmt --check flake.nix`; CI gates on it.
              pkgs.nixfmt
            ];
            shellHook = ''
              export SSL_CERT_FILE="${pkgs.cacert}/etc/ssl/certs/ca-bundle.crt"
              # Expand at shell time — a Nix attr would leave a literal '$PWD/...'.
              export PLATFORMIO_CORE_DIR="''${PLATFORMIO_CORE_DIR:-$PWD/.platformio}"
              echo "T-Deck Plus: ./scripts/patches.sh sync; nix run .#firmware   or   firmware/tdeck-plus/build.sh"
              echo "E1002: source \$IDF_PATH/export.sh && firmware/reterminal-e1002/build.sh"
              echo "PlatformIO core dir: $PLATFORMIO_CORE_DIR"
            '';
          };
        }
      );

      checks = forAllSystems (
        { system, ... }:
        {
          host-tests = self.packages.${system}.host-tests;
        }
      );

      formatter = forAllSystems ({ pkgs, ... }: pkgs.nixfmt);
    };
}
