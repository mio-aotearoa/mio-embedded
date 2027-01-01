# Hermetic Nix build of the T-Deck Plus firmware (wadamesh + this repo's apps).
#
# Copies the pinned flake inputs and this repository's files into the build
# directory, applies the patch series, stages the pinned PlatformIO platform,
# packages and libraries (firmware/tdeck-plus/platformio-deps.nix), builds
# Duktape and the SLOOP tables from their pinned inputs, and runs PlatformIO
# with the patch series and lib_deps already present. No network access.
{
  pkgs,
  src,
  thirdParty,
  patches,
  duktape,
}:
let
  deps = import ./platformio-deps.nix { inherit pkgs; };
  envName = "LilyGo_TDeck_companion_radio_touch";
  lib = pkgs.lib;
  projects = [
    "wadamesh"
    "TactileBrowser"
    "TactileBrowserCore"
    "esp32-ai"
    "esp32s3-arcade-3d"
    "voxel-flight"
    "RuView"
    "sloop-fm1"
  ];
in
pkgs.stdenvNoCC.mkDerivation {
  pname = "tdeck-plus-firmware";
  version = "1";
  dontUnpack = true;
  dontConfigure = true;
  dontFixup = true;

  nativeBuildInputs = [
    pkgs.platformio
    pkgs.python3
    pkgs.patch
    pkgs.git
    pkgs.gnumake
    pkgs.which
    pkgs.coreutils
    pkgs.findutils
  ];

  buildPhase = ''
    runHook preBuild
    mkdir -p repo
    cp -a ${src}/firmware repo/firmware
    cp -a ${src}/scripts repo/scripts
    if [ -d ${src}/components ]; then cp -a ${src}/components repo/components; fi
    cp -a ${patches} repo/patches
    mkdir -p repo/third_party
    cp -a ${thirdParty}/. repo/third_party/
    chmod -R u+w repo
    cd repo

    # Same series order as firmware/tdeck-plus/build.sh.
    for proj in ${lib.concatStringsSep " " projects}; do
      rel="third_party/$proj"
      if [ -f "patches/$proj/dir" ]; then
        rel="third_party/$(cat "patches/$proj/dir")"
      fi
      while IFS= read -r p || [ -n "$p" ]; do
        [ -n "$p" ] || continue
        case "$p" in \#*) continue ;; esac
        patch -p1 --batch --no-backup-if-mismatch -d "$rel" < "patches/$proj/$p"
      done < "patches/$proj/series"
    done

    # Duktape: the pinned release tarball already has the amalgamation;
    # scripts/duktape.sh applies the Browser execution-timeout hook.
    duk_src="$(dirname "$(find ${duktape} -path '*/src/duktape.c' | head -n1)")"
    mkdir -p build/duktape
    cp "$duk_src/duktape.c" "$duk_src/duktape.h" "$duk_src/duk_config.h" build/duktape/
    chmod -R u+w build/duktape
    bash scripts/duktape.sh

    # SLOOP's generated DSP tables.
    mkdir -p build/sloop
    python3 third_party/sloop-fm1/tools/gen_tables.py build/sloop/felucca_tables.h

    # Pinned PlatformIO core: platform, tools and libraries with .piopm metadata.
    mkdir -p pio/platforms pio/packages
    cp -a ${deps.platform} pio/platforms/espressif32
    ${lib.concatMapStringsSep "\n" (p: ''
      cp -a ${p.drv} "pio/packages/${p.name}"
    '') deps.packages}
    chmod -R u+w pio

    libdir="third_party/wadamesh/.pio/libdeps/${envName}"
    mkdir -p "$libdir"
    ${lib.concatMapStringsSep "\n" (l: ''
      cp -a ${l.drv} "$libdir/${l.name}"
    '') deps.libraries}
    cp -a ${deps.meshcore} "$libdir/MeshCore"
    chmod -R u+w third_party/wadamesh/.pio

    export HOME="$NIX_BUILD_TOP/home"
    mkdir -p "$HOME"
    export PLATFORMIO_CORE_DIR="$PWD/pio"
    export PLATFORMIO_SETTING_ENABLE_TELEMETRY=false
    cd third_party/wadamesh
    pio run -e ${envName} -j "$NIX_BUILD_CORES"
    runHook postBuild
  '';

  installPhase = ''
    runHook preInstall
    install -Dm644 "$NIX_BUILD_TOP/repo/third_party/wadamesh/out/${envName}.bin" \
      "$out/${envName}.bin"
    runHook postInstall
  '';

  meta = with pkgs.lib; {
    description = "T-Deck Plus firmware (wadamesh + Kiwix and apps)";
    license = licenses.gpl3Plus;
    platforms = [ "x86_64-linux" ];
  };
}
