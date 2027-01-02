# Hermetic Nix build of the SLOOP + AMB-1 firmware for the M-VAVE FM-1.
#
# Applies patches/sloop-fm1-amb and patches/fm1-amb to the pinned flake inputs,
# stages AMB-1 the same way firmware/sloop-fm1/build.sh does, and runs upstream
# tools/build.py with the Nix-built pi32v2 toolchain and the pinned AC79 SDK
# files. No network access inside the build.
{
  pkgs,
  pi32v2-toolchain,
  upkr,
  sloop-fm1,
  fm1-amb,
  fm1-base,
  patches,
  ac79Sdk,
}:
pkgs.stdenvNoCC.mkDerivation {
  pname = "sloop-fm1-firmware";
  version = "2.8.5";
  dontUnpack = true;
  dontConfigure = true;
  dontFixup = true;

  nativeBuildInputs = [
    (pkgs.python3.withPackages (ps: [ ps.pillow ]))
    pkgs.patch
  ];

  buildPhase = ''
    runHook preBuild
    cp -r ${sloop-fm1} work
    cp -r ${fm1-amb} fm1-amb
    chmod -R u+w work fm1-amb

    for p in ${patches}/sloop-fm1-amb/*.patch; do
      patch -p1 --batch --no-backup-if-mismatch -d work < "$p"
    done
    for p in ${patches}/fm1-amb/*.patch; do
      patch -p1 --batch --no-backup-if-mismatch -d fm1-amb < "$p"
    done

    mkdir -p work/build/amb
    cp fm1-amb/app/dsp/amb.c fm1-amb/app/dsp/amb.h work/build/amb/
    cp ${fm1-base}/include/fastmath.h work/build/amb/
    cp ${fm1-base}/device/boot_upkr.h ${fm1-base}/tools/boot_pack.py work/build/amb/
    cp fm1-amb/app/app.c fm1-amb/app/app.h fm1-amb/app/project.c \
      fm1-amb/app/ui.c work/build/amb/
    cp ${./amb_plat.h} work/build/amb/plat.h
    cp ${./amb_app.c} work/build/amb/amb_app.c

    cd work
    export SLOOP_EXTRA_FONTS="${fm1-base}/assets/fonts"
    export UPKR="${upkr}/bin/upkr"
    export JIELI_TOOLCHAIN="${pi32v2-toolchain}"
    export JIELI_DOCKER=0
    export AC79_SDK="${ac79Sdk}"
    python3 tools/build.py
    runHook postBuild
  '';

  installPhase = ''
    runHook preInstall
    install -Dm644 build/felucca.fwsc $out/felucca.fwsc
    install -Dm644 build/felucca.bin $out/felucca.bin
    install -Dm644 build/loader/ota.bin $out/ota.bin
    if [ -f build/ATTRIBUTION.txt ]; then
      install -Dm644 build/ATTRIBUTION.txt $out/ATTRIBUTION.txt
    fi
    runHook postInstall
  '';

  meta = with pkgs.lib; {
    description = "SLOOP + AMB-1 firmware for the M-VAVE FM-1 (JieLi AC791N)";
    license = licenses.gpl3Plus;
    platforms = platforms.unix;
  };
}
