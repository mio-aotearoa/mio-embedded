# UPKR 0.2.3 compressor (exoticorn/upkr), shared by m-bootloader and the FM-1
# firmware boot-packer (boot_upkr.h).
{ pkgs }:
let
  upkrSrc = pkgs.fetchFromGitHub {
    owner = "exoticorn";
    repo = "upkr";
    rev = "a9e56d9d50d1f64cab7590f2c584a12b173e7715";
    hash = "sha256-BUo2KkeIVvERMUh2vKB1K8q+J4xwuQBO5Yp0ER7Dli8=";
  };
in
pkgs.rustPlatform.buildRustPackage {
  pname = "upkr";
  version = "0.2.3";
  src = upkrSrc;
  cargoLock.lockFile = "${upkrSrc}/Cargo.lock";
}
