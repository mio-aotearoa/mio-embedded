# Hermetic Nix build of tidelands/m-bootloader for the M-VAVE FM-1.
#
# Uses the Nix-built pi32v2 LLVM toolchain (pi32v2-23.1.8-6), the matching
# pi32v2-rust compiler release, and upkr built from source.
{
  pkgs,
  m-bootloader,
  pi32v2-llvm,
  system,
}:
let
  lib = pkgs.lib;

  upkrSrc = pkgs.fetchFromGitHub {
    owner = "exoticorn";
    repo = "upkr";
    rev = "a9e56d9d50d1f64cab7590f2c584a12b173e7715";
    hash = "sha256-BUo2KkeIVvERMUh2vKB1K8q+J4xwuQBO5Yp0ER7Dli8=";
  };

  upkr = pkgs.rustPlatform.buildRustPackage {
    pname = "upkr";
    version = "0.2.3";
    src = upkrSrc;
    cargoLock.lockFile = "${upkrSrc}/Cargo.lock";
  };

  pi32v2RustVersion = "1.101.0-1";
  pi32v2RustInfo =
    {
      x86_64-linux = {
        arch = "linux-x64";
        sha256 = "eca2aaec782b4efa91ec91145af8bae16474741a8cfbb8fca02f20ac08cde7f1";
      };
      aarch64-linux = {
        arch = "linux-arm64";
        sha256 = "91f15691170c61cc33358b8e514ae28da2c6613f737facc276c5e344220c57df";
      };
      x86_64-darwin = {
        arch = "macos-x64";
        sha256 = "170946dbb4139aba3146b90c0b2efa8e689864fe1cdb87899e19807efc5070c0";
      };
      aarch64-darwin = {
        arch = "macos-arm64";
        sha256 = "a3517bed086bb056a7d9eca7aa80acfddafff94c7f15ddcd36f1e748e851d8f3";
      };
    }
    .${system};

  pi32v2Rust = pkgs.stdenv.mkDerivation {
    pname = "pi32v2-rust";
    version = pi32v2RustVersion;
    src = pkgs.fetchurl {
      url = "https://github.com/tidelands/pi32v2-rust/releases/download/pi32v2-${pi32v2RustVersion}/pi32v2-rust-${pi32v2RustVersion}-${pi32v2RustInfo.arch}.tar.xz";
      inherit (pi32v2RustInfo) sha256;
    };

    nativeBuildInputs = lib.optionals pkgs.stdenv.hostPlatform.isLinux [ pkgs.autoPatchelfHook ];
    buildInputs = lib.optionals pkgs.stdenv.hostPlatform.isLinux [
      pkgs.stdenv.cc.cc.lib
      pkgs.zlib
    ];

    dontConfigure = true;
    dontBuild = true;
    dontStrip = true;

    installPhase = ''
      runHook preInstall
      mkdir -p $out
      cp -r ./* $out/
      runHook postInstall
    '';
  };
in
pkgs.stdenv.mkDerivation {
  pname = "m-bootloader-fm1";
  version = lib.strings.trim (builtins.readFile "${m-bootloader}/VERSION");
  src = m-bootloader;

  nativeBuildInputs = [
    pkgs.gnumake
    pkgs.python3
    pkgs.rustc
    pkgs.cargo
  ];

  dontConfigure = true;
  dontFixup = true;

  buildPhase = ''
        runHook preBuild
        export HOME="$TMPDIR"
        export CARGO_HOME="$TMPDIR/cargo"
        export CARGO_NET_OFFLINE=true
        mkdir -p "$CARGO_HOME"
        cat > "$CARGO_HOME/config.toml" <<EOF
    [source.crates-io]
    replace-with = "vendored-sources"

    [source.vendored-sources]
    directory = "${pi32v2Rust}/lib/rustlib/src/rust/library/vendor"
    EOF
        make -j"''${NIX_BUILD_CORES:-2}" \
          SHELL="${pkgs.bash}/bin/bash" \
          TOOLCHAIN="${pi32v2-llvm}" \
          PI32V2_RUST="${pi32v2Rust}" \
          UPKR="${upkr}/bin/upkr" \
          HOST_RUSTC="${pkgs.rustc}/bin/rustc" \
          CARGO="${pkgs.cargo}/bin/cargo" \
          build/fm1/uboot.boot \
          build/fm1/uboot.fwsc \
          build/fm1/stage-ram.bin \
          build/fm1/stage.fwsc \
          build/fm1/stage-listed.fwsc \
          build/loader/mflr-loader-a.bin \
          build/loader/mflr-loader-b.bin
        runHook postBuild
  '';

  installPhase = ''
    runHook preInstall
    install -Dm644 build/fm1/uboot.boot $out/fm1-uboot.boot
    install -Dm644 build/fm1/uboot.fwsc $out/fm1-uboot.fwsc
    install -Dm644 build/fm1/stage-ram.bin $out/fm1-stage-ram.bin
    install -Dm644 build/fm1/stage.fwsc $out/fm1-stage.fwsc
    install -Dm644 build/fm1/stage-listed.fwsc $out/fm1-stage-listed.fwsc
    install -Dm644 build/loader/mflr-loader-a.bin $out/mflr-loader-a.bin
    install -Dm644 build/loader/mflr-loader-b.bin $out/mflr-loader-b.bin
    runHook postInstall
  '';

  meta = with lib; {
    description = "Open-source bootloader for the M-VAVE FM-1 (tidelands/m-bootloader)";
    license = licenses.mit;
    platforms = platforms.unix;
  };
}
