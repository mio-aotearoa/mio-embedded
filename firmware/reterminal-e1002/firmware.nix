# Build the patched Photoframe web app, splash screens and ESP32-S3 firmware
# in the Nix sandbox with the pinned ESP-IDF toolchain and components.
{
  pkgs,
  src,
  sources,
  patches,
  variant ? "coex",
  firmwareVersion ? null,
}:
let
  lib = pkgs.lib;
  idf = import ./esp-idf.nix { inherit pkgs; };
  board = "seeedstudio_reterminal_e1002";
  variantSdkconfig =
    if variant == "coex" then
      "sdkconfig.coex"
    else if variant == "switch" then
      "sdkconfig.switch"
    else
      throw "unknown E1002 IDF variant: ${variant}";
  fwVersion = if firmwareVersion != null then firmwareVersion else "airdrop-${variant}";

  patchedSources = lib.mapAttrs (
    project: source:
    let
      seriesDir = patches + "/${project}";
      series = lib.splitString "\n" (builtins.readFile (seriesDir + "/series"));
      files = builtins.filter (name: name != "" && !(lib.hasPrefix "#" name)) series;
    in
    pkgs.applyPatches {
      name = "${project}-patched";
      src = source;
      patches = map (name: seriesDir + "/${name}") files;
    }
  ) sources;

  webappAssets = pkgs.buildNpmPackage {
    pname = "esp32-photoframe-webapp";
    version = "1";
    nodejs = pkgs.nodejs_22;
    src = patchedSources.esp32-photoframe;
    npmRoot = "webapp";
    # The cache fetcher reads the lockfile from its source directory.
    npmDeps = pkgs.fetchNpmDeps {
      name = "esp32-photoframe-webapp-npm-deps";
      src = "${patchedSources.esp32-photoframe}/webapp";
      hash = "sha256-iMu7QnE9V6+P8LjyICZv+YIc/bi7viomgBQL6WfHn+E=";
    };
    npmFlags = [ "--ignore-scripts" ];
    buildPhase = ''
      runHook preBuild
      mkdir -p main/webapp
      npm --prefix webapp run build
      runHook postBuild
    '';
    installPhase = ''
      runHook preInstall
      mkdir -p "$out"
      cp -a main/webapp/. "$out/"
      runHook postInstall
    '';
  };

  fontconfigConf = pkgs.makeFontsConf {
    fontDirectories = [ pkgs.dejavu_fonts ];
  };

  splashAssets = pkgs.buildNpmPackage {
    pname = "esp32-photoframe-splash";
    version = "1";
    nodejs = pkgs.nodejs_22;
    src = patchedSources.esp32-photoframe;
    npmRoot = "process-cli";
    npmDeps = pkgs.fetchNpmDeps {
      name = "esp32-photoframe-process-cli-npm-deps";
      src = "${patchedSources.esp32-photoframe}/process-cli";
      hash = "sha256-FqnFy2QTPiLPf+NrhLWBv9DEVDVvHM4/0ePpvrmVVm8=";
    };
    npmInstallFlags = [ "--omit=dev" ];
    npm_config_build_from_source = "true";
    nativeBuildInputs = [
      (pkgs.python3.withPackages (ps: [
        ps.qrcode
        ps.pillow
      ]))
      pkgs.pkg-config
      pkgs.librsvg
    ];
    buildInputs = [
      pkgs.cairo
      pkgs.pango
      pkgs.libpng
      pkgs.libjpeg
      pkgs.giflib
      pkgs.librsvg
    ];
    buildPhase = ''
      runHook preBuild
      export FONTCONFIG_FILE="${fontconfigConf}"
      export XDG_CACHE_HOME="$NIX_BUILD_TOP/cache"
      python3 scripts/generate_splash.py --board ${board}
      runHook postBuild
    '';
    installPhase = ''
      runHook preInstall
      mkdir -p "$out"
      cp main/splash_data/*.epdgz main/splash_data/splash_meta.h "$out/"
      runHook postInstall
    '';
  };
in
pkgs.stdenvNoCC.mkDerivation {
  pname = "e1002-${variant}-firmware";
  version = fwVersion;
  dontUnpack = true;
  dontConfigure = true;
  dontFixup = true;

  nativeBuildInputs = [
    idf.idfPython
    idf.xtensaEspElf
    pkgs.cmake
    pkgs.ninja
    pkgs.git
    pkgs.gnumake
    pkgs.which
    pkgs.coreutils
    pkgs.findutils
  ];

  buildPhase = ''
        runHook preBuild
        mkdir -p repo/firmware repo/third_party
        cp -a ${src}/firmware/reterminal-e1002 repo/firmware/
        cp -a ${src}/components repo/components
        ${lib.concatStringsSep "\n" (
          lib.mapAttrsToList (project: source: ''
            cp -a ${source} repo/third_party/${project}
          '') patchedSources
        )}
        chmod -R u+w repo
        cd repo

        pf="$PWD/third_party/esp32-photoframe"
        out_build="$PWD/build/e1002-${variant}"
        mkdir -p "$out_build"
        cp -a ${webappAssets}/. "$pf/main/webapp"
        cp -a ${splashAssets}/. "$pf/main/splash_data"
        cp -a ${idf.managedComponents}/. "$pf/managed_components"
        chmod -R u+w "$pf/managed_components"

        export IDF_PATH="${idf.idfSrc}"
        export IDF_TOOLS_PATH="$NIX_BUILD_TOP/idf-tools"
        export ESP_ROM_ELF_DIR="${idf.espRomElfs}"
        export IDF_PYTHON_ENV_PATH="${idf.idfPython}"
        export IDF_COMPONENT_MANAGER=0
        export IDF_SKIP_CHECK_SUBMODULES=1
        export IDF_TARGET=esp32s3

        # The disabled component manager would otherwise supply these two
        # dependencies from main/idf_component.yml.
        substituteInPlace "$pf/main/CMakeLists.txt" \
          --replace-fail 'set(PRIV_REQUIRES' 'set(PRIV_REQUIRES
      joltwallet__littlefs
      camm2325__microlink'

        defaults="$pf/sdkconfig.defaults;$pf/boards/sdkconfig.defaults.${board};$PWD/firmware/reterminal-e1002/sdkconfig.airdrop;$PWD/firmware/reterminal-e1002/${variantSdkconfig}"

        cmake -G Ninja \
          -S "$pf" \
          -B "$out_build" \
          -DPYTHON="${idf.idfPython}/bin/python3" \
          -DPYTHON_DEPS_CHECKED=1 \
          -DIDF_TARGET=esp32s3 \
          -DEXTRA_COMPONENT_DIRS="$pf/managed_components" \
          -DSDKCONFIG_DEFAULTS="$defaults" \
          -DSDKCONFIG="$out_build/sdkconfig" \
          -DFIRMWARE_VERSION="${fwVersion}" \
          -DPROJECT_VER="${fwVersion}"

        cmake --build "$out_build" -j "$NIX_BUILD_CORES"

        # Merge bootloader, partition table, ota_data_initial and app at 0x0.
        (cd "$out_build" && python3 -m esptool --chip esp32s3 merge-bin \
          -o firmware.bin @flash_args)

        PYTHONPATH="$PWD/firmware/reterminal-e1002" python3 - "$out_build" "${variant}" <<'PY'
    import sys
    from pathlib import Path

    from build import BOARD, write_manifest

    out = Path(sys.argv[1])
    paths = (out / "esp32-photoframe.bin", out / "firmware.bin")
    write_manifest(sys.argv[2], BOARD, "0x0", out, paths, chip="esp32s3")
    PY
        runHook postBuild
  '';

  installPhase = ''
    runHook preInstall
    out_build="$NIX_BUILD_TOP/repo/build/e1002-${variant}"
    install -Dm644 "$out_build/esp32-photoframe.bin" \
      "$out/esp32-photoframe-${board}.bin"
    install -Dm644 "$out_build/esp32-photoframe.bin" \
      "$out/esp32-photoframe.bin"
    install -Dm644 "$out_build/firmware.bin" \
      "$out/firmware.bin"
    install -Dm644 "$out_build/esp32-photoframe.elf" \
      "$out/esp32-photoframe.elf"
    install -Dm644 "$out_build/firmware-manifest.json" \
      "$out/firmware-manifest.json"
    runHook postInstall
  '';

  meta = with pkgs.lib; {
    description = "reTerminal E1002 Photoframe firmware with AirDrop and RuView (${variant} variant)";
    license = licenses.gpl3Plus;
    platforms = [ "x86_64-linux" ];
  };
}
