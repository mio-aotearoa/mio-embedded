# Nix build of the pi32v2 LLVM toolchain for the M-VAVE FM-1 (JieLi AC791N).
#
# The source is tidelands/pi32v2-llvm, a fork of llvm-project at 23.1.8 with the
# pi32v2 target patches (clang, ld.lld, the PI32V2 backend). The builtins archive
# folds in the pi32v2-isa runtime. pi32v2-toolchain lays the tools out like
# JieLi's toolchain (pi32v2/bin, common/bin) so tools/build.py uses it through
# JIELI_TOOLCHAIN with no downloaded JieLi toolchain.
{
  pkgs,
  pi32v2-llvm,
  pi32v2-isa,
}:
let
  version = "23.1.8-6";
  lib = pkgs.lib;

  tools = [
    "llvm-ar"
    "llvm-ranlib"
    "llvm-nm"
    "llvm-objdump"
    "llvm-objcopy"
    "llvm-readobj"
    "llvm-readelf"
    "llvm-size"
    "llvm-strip"
    "llvm-mc"
    "llvm-addr2line"
    "llvm-symbolizer"
    "llvm-strings"
    "llvm-dwarfdump"
  ];

  llvm = pkgs.stdenv.mkDerivation {
    pname = "pi32v2-llvm";
    inherit version;
    src = pi32v2-llvm;

    nativeBuildInputs = [
      pkgs.cmake
      pkgs.ninja
      pkgs.python3
    ];

    configurePhase = ''
      runHook preConfigure
      cmake -G Ninja -S llvm -B build \
        -DCMAKE_BUILD_TYPE=Release \
        -DLLVM_ENABLE_ASSERTIONS=OFF \
        -DCMAKE_C_COMPILER="$CC" \
        -DCMAKE_CXX_COMPILER="$CXX" \
        -DLLVM_PARALLEL_LINK_JOBS=1 \
        -DLLVM_TARGETS_TO_BUILD= \
        -DLLVM_EXPERIMENTAL_TARGETS_TO_BUILD=PI32V2 \
        -DLLVM_ENABLE_PROJECTS="clang;lld" \
        -DLLVM_DEFAULT_TARGET_TRIPLE=pi32v2 \
        -DLLVM_ENABLE_PLUGINS=OFF \
        -DLLVM_ENABLE_ZLIB=OFF \
        -DLLVM_ENABLE_ZSTD=OFF \
        -DLLVM_ENABLE_LIBXML2=OFF \
        -DLLVM_ENABLE_LIBEDIT=OFF \
        -DLLVM_ENABLE_LIBPFM=OFF \
        -DLLVM_ENABLE_HTTPLIB=OFF \
        -DLLVM_ENABLE_CURL=OFF \
        -DLLVM_INCLUDE_TESTS=OFF \
        -DLLVM_INCLUDE_EXAMPLES=OFF \
        -DLLVM_INCLUDE_BENCHMARKS=OFF \
        -DLLVM_INCLUDE_DOCS=OFF \
        -DCLANG_ENABLE_ARCMT=OFF \
        -DCLANG_ENABLE_STATIC_ANALYZER=OFF \
        -DCLANG_PLUGIN_SUPPORT=OFF \
        -DLLVM_INSTALL_TOOLCHAIN_ONLY=ON \
        -DLLVM_TOOLCHAIN_TOOLS="${lib.concatStringsSep ";" tools}" \
        -DLLVM_DISTRIBUTION_COMPONENTS="clang;lld;clang-resource-headers;${lib.concatStringsSep ";" tools}" \
        -DCMAKE_INSTALL_PREFIX=$out
      runHook postConfigure
    '';

    buildPhase = ''
      runHook preBuild
      ninja -C build -j"''${NIX_BUILD_CORES:-2}" install-distribution-stripped
      runHook postBuild
    '';

    installPhase = ''
      runHook preInstall
      python3 ${./pi32v2-builtins.py} \
        --llvm "$out" --src "$src" --isa ${pi32v2-isa} --work build/pi32v2-runtime

      # The drivers for other object formats; the FM-1 needs clang and lld only.
      rm -f "$out"/bin/clang-cl "$out"/bin/clang-cpp "$out"/bin/lld-link \
        "$out"/bin/ld64.lld "$out"/bin/wasm-ld

      # pi32v2- names, as in the upstream release.
      for t in clang clang++ ld.lld; do
        ln -s "$t" "$out/bin/pi32v2-$t"
      done
      ln -s ld.lld "$out/bin/pi32v2-ld"
      for t in ${lib.concatStringsSep " " tools}; do
        ln -s "$t" "$out/bin/pi32v2-''${t#llvm-}"
      done
      runHook postInstall
    '';

    meta = {
      description = "LLVM 23.1.8 pi32v2 toolchain (clang, ld.lld) for the JieLi AC791N";
      license = pkgs.llvmPackages_23.llvm.meta.license;
      platforms = lib.platforms.unix;
    };
  };
in
{
  pi32v2-llvm = llvm;

  # JieLi-layout drop-in for tools/build.py: pi32v2/bin/{clang,ld} and
  # common/bin/{objcopy,objdump}. -mfprev1 (clang 4 FPU flag) maps to
  # -target-feature +fprev1; ld.lld needs the runtime builtins and
  # --no-check-sections (SLOOP overlays .ambpool on .pool by design).
  pi32v2-toolchain = pkgs.stdenvNoCC.mkDerivation {
    pname = "pi32v2-toolchain";
    inherit version;
    dontUnpack = true;
    dontFixup = true;

    installPhase = ''
      runHook preInstall
      mkdir -p $out/pi32v2/bin $out/common/bin

      cat > $out/pi32v2/bin/clang <<'EOF'
      #!${pkgs.bash}/bin/bash
      args=()
      for a in "$@"; do
        if [ "$a" = "-mfprev1" ]; then args+=(-Xclang -target-feature -Xclang +fprev1); else args+=("$a"); fi
      done
      exec ${llvm}/bin/clang "''${args[@]}"
      EOF

      cat > $out/pi32v2/bin/ld <<'EOF'
      #!${pkgs.bash}/bin/bash
      shopt -s nullglob
      rt=( ${llvm}/lib/clang/*/lib/pi32v2/libclang_rt.builtins.a )
      exec ${llvm}/bin/ld.lld --no-check-sections "$@" "''${rt[0]}"
      EOF

      chmod +x $out/pi32v2/bin/clang $out/pi32v2/bin/ld
      ln -s ${llvm}/bin/llvm-objcopy $out/common/bin/objcopy
      ln -s ${llvm}/bin/llvm-objdump $out/common/bin/objdump
      runHook postInstall
    '';

    meta = {
      description = "JieLi-layout pi32v2 toolchain for the FM-1 build";
      license = lib.licenses.asl20;
      platforms = lib.platforms.unix;
    };
  };
}
