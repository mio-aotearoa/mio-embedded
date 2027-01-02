# Hermetic Nix build of the ZT706S firmware (OpenOSC + SLOOP + CHOPPAH).
#
# Copies the pinned flake inputs and this repository's files into the build
# directory, applies patches/OpenOSC and patches/sloop-fm1, generates the SLOOP
# DSP tables and CHOPPAH break bank, stages the pinned PlatformIO platform and
# packages (ststm32, toolchain-gccarmnoneeabi, tool-scons), and runs PlatformIO
# for zt706s_recovery and zt706s_firmware with no network access.
{
  pkgs,
  src,
  thirdParty,
  patches,
}:
let
  lib = pkgs.lib;

  fetchPI =
    url: sha256:
    pkgs.stdenvNoCC.mkDerivation {
      name = "pio-download";
      dontUnpack = true;
      dontFixup = true;
      outputHashMode = "flat";
      outputHashAlgo = "sha256";
      outputHash = sha256;
      nativeBuildInputs = [
        pkgs.curl
        pkgs.cacert
        pkgs.coreutils
      ];
      buildCommand = ''
        export SSL_CERT_FILE="${pkgs.cacert}/etc/ssl/certs/ca-bundle.crt"
        export CURL_CA_BUNDLE="$SSL_CERT_FILE"
        target=${lib.escapeShellArg url}
        loc="$(curl -fsSI -A 'PlatformIO/6.2.0' "$target" | tr -d '\r' | sed -n 's/^[Ll]ocation: //p' | head -n1 || true)"
        if [ -n "$loc" ]; then
          target="$loc"
        fi
        curl -fsSL --retry 3 -A 'PlatformIO/6.2.0' -o "$out" "$target"
      '';
    };

  unpack =
    {
      name,
      url,
      sha256,
      piopm,
      patchElf ? false,
    }:
    pkgs.stdenvNoCC.mkDerivation {
      pname = "pio-${name}";
      version = "1";
      dontUnpack = true;
      dontStrip = true;
      nativeBuildInputs = lib.optionals patchElf [ pkgs.autoPatchelfHook ];
      buildInputs = lib.optionals patchElf [
        pkgs.stdenv.cc.cc.lib
        pkgs.zlib
      ];
      buildPhase = ''
        runHook preBuild
        mkdir -p "$out"
        tar -xzf ${fetchPI url sha256} -C "$out"
        printf '%s' ${lib.escapeShellArg piopm} > "$out/.piopm"
        runHook postBuild
      '';
      installPhase = "true";
    };

  platform = unpack {
    name = "ststm32";
    url = "https://dl.registry.piolabs.com/download/platformio/platform/ststm32/19.6.0/ststm32-19.6.0.tar.gz";
    sha256 = "fd0d207bc76e8478630037ed2bc53725586015f7f18631537d3bb05252a7f213";
    piopm = ''{"type": "platform", "name": "ststm32", "version": "19.6.0", "spec": {"owner": "platformio", "id": 8020, "name": "ststm32", "requirements": null, "uri": null}}'';
  };

  packages = [
    {
      name = "toolchain-gccarmnoneeabi";
      drv = unpack {
        name = "toolchain-gccarmnoneeabi";
        url = "https://dl.registry.piolabs.com/download/platformio/tool/toolchain-gccarmnoneeabi/1.120301.0/toolchain-gccarmnoneeabi-linux_x86_64-1.120301.0.tar.gz";
        sha256 = "d61c40c097032ea32c2fd1622e0fab72d2a6dc6ec9b69fa451a629eeb17448ed";
        piopm = ''{"type": "tool", "name": "toolchain-gccarmnoneeabi", "version": "1.120301.0", "spec": {"owner": "platformio", "id": 8207, "name": "toolchain-gccarmnoneeabi", "requirements": null, "uri": null}}'';
        patchElf = true;
      };
    }
    {
      name = "tool-scons";
      drv = unpack {
        name = "tool-scons";
        url = "https://dl.registry.piolabs.com/download/platformio/tool/tool-scons/4.41101.0/tool-scons-4.41101.0.tar.gz";
        sha256 = "e405de1fcd3307fa80d624f0290c7cd30fbb47f67e135a9f56d7e46b6b895311";
        piopm = ''{"type": "tool", "name": "tool-scons", "version": "4.41101.0", "spec": {"owner": "platformio", "id": 8192, "name": "tool-scons", "requirements": null, "uri": null}}'';
      };
    }
  ];

  unity = unpack {
    name = "Unity";
    url = "https://dl.registry.piolabs.com/download/throwtheswitch/library/Unity/2.6.1/Unity-2.6.1.tar.gz";
    sha256 = "d74dc46682a2a9d6fd7295905e6511dce1777141636f3b3b422e5e3958d2d610";
    piopm = ''{"type": "library", "name": "Unity", "version": "2.6.1", "spec": {"owner": "throwtheswitch", "id": 13894, "name": "Unity", "requirements": "^2.6.1", "uri": null}}'';
  };

  wamrArchive = pkgs.fetchurl {
    url = "https://codeload.github.com/wasm-micro-runtime/wasm-micro-runtime/tar.gz/0fa421193212b3fb45c7f59ec53662cc2851fcc7";
    sha256 = "b88e781ec4b27fc568de0f758a87dd1be13e8b275efaa32bcf9d5046493dc9e7";
  };

  projects = [
    "OpenOSC"
    "sloop-fm1"
  ];
in
pkgs.stdenvNoCC.mkDerivation {
  pname = "zt706s-firmware";
  version = "1";
  dontUnpack = true;
  dontConfigure = true;
  dontFixup = true;

  nativeBuildInputs = [
    pkgs.platformio
    pkgs.python3
    pkgs.patch
    pkgs.coreutils
    pkgs.findutils
  ];

  buildPhase = ''
    runHook preBuild
    mkdir -p repo
    cp -a ${src}/firmware repo/firmware
    cp -a ${patches} repo/patches
    mkdir -p repo/third_party
    cp -a ${thirdParty}/. repo/third_party/
    chmod -R u+w repo
    cd repo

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

    mkdir -p build/zt706s/sloop
    python3 third_party/sloop-fm1/tools/gen_tables.py build/zt706s/sloop/felucca_tables.h

    mkdir -p build/zt706s/drum
    python3 third_party/fm1-break-choppah/tools/prep_breaks.py \
      third_party/fm1-break-choppah/breaks/cw/cw_amen10_135.wav:135:1:AMEN \
      --break-slices 16 --rate 11025 --transients \
      --header build/zt706s/drum/drum_bank.h \
      -o build/zt706s/drum/drum_bank.bin

    mkdir -p pio/platforms pio/packages
    cp -a ${platform} pio/platforms/ststm32
    ${lib.concatMapStringsSep "\n" (p: ''
      cp -a ${p.drv} "pio/packages/${p.name}"
    '') packages}
    chmod -R u+w pio

    for env in zt706s_recovery zt706s_firmware; do
      mkdir -p "third_party/OpenOSC/.pio/libdeps/$env"
      cp -a ${unity} "third_party/OpenOSC/.pio/libdeps/$env/Unity"
    done
    mkdir -p third_party/OpenOSC/.pio/plugin_runtime
    cp ${wamrArchive} third_party/OpenOSC/.pio/plugin_runtime/wamr-2.4.6.tar.gz
    chmod -R u+w third_party/OpenOSC/.pio

    export HOME="$NIX_BUILD_TOP/home"
    mkdir -p "$HOME"
    export PLATFORMIO_CORE_DIR="$PWD/pio"
    export PLATFORMIO_SETTING_ENABLE_TELEMETRY=false
    cd third_party/OpenOSC
    pio run -e zt706s_recovery -e zt706s_firmware -j "$NIX_BUILD_CORES"
    runHook postBuild
  '';

  installPhase = ''
    runHook preInstall
    install -Dm644 "$NIX_BUILD_TOP/repo/third_party/OpenOSC/.pio/build/zt706s_recovery/OpenOSC-Recovery-ZT706S.ZTK" \
      "$out/OpenOSC-Recovery-ZT706S.ZTK"
    install -Dm644 "$NIX_BUILD_TOP/repo/third_party/OpenOSC/.pio/build/zt706s_firmware/OpenOSC-Firmware-ZT706S.OSC" \
      "$out/OpenOSC-Firmware-ZT706S.OSC"
    install -Dm644 "$NIX_BUILD_TOP/repo/third_party/OpenOSC/.pio/build/zt706s_firmware/firmware.bin" \
      "$out/firmware.bin"
    runHook postInstall
  '';

  meta = with pkgs.lib; {
    description = "ZT706S firmware (OpenOSC + SLOOP + CHOPPAH)";
    license = licenses.gpl3Plus;
    platforms = [ "x86_64-linux" ];
  };
}
