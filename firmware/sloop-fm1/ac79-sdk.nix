# The three JieLi AC79 SDK files SLOOP uses (Apache-2.0), pinned by SHA-256
# like firmware/sloop-fm1/build.sh does for standalone builds. Fixed-output
# derivations, so the Nix sandbox can fetch them.
{ pkgs }:
let
  tag = "AC79NN_SDK_V1.2.1_2023-12-13";
  base = "https://gitee.com/Jieli-Tech/fw-AC79_AIoT_SDK/raw/${tag}/cpu/wl82/tools";
  fetch =
    rel: hash:
    pkgs.fetchurl {
      url = "${base}/${rel}";
      inherit hash;
    };
in
pkgs.runCommand "ac79-sdk-files-1.2.1" { } ''
  mkdir -p $out/cpu/wl82/tools/cfg
  cp ${fetch "uboot.boot" "sha256-TjtMIg3JZkHLWnI/QeaM5B1SYa6UNLsz+9fyxZl23tQ="} \
    $out/cpu/wl82/tools/uboot.boot
  cp ${fetch "cfg_tool.bin" "sha256-J2V5lU8HaIamp2lPZdxxwDSmOiwgS3Z0kGXArHsBDRs="} \
    $out/cpu/wl82/tools/cfg_tool.bin
  cp ${fetch "cfg/eq_cfg_hw.bin" "sha256-QRZ0kb/+1GUXUHGclz0nWK3rkCGlZw0C1qU8he2A6n0="} \
    $out/cpu/wl82/tools/cfg/eq_cfg_hw.bin
''
