# Pinned ESP-IDF v6.0.3 toolchain, Python environment, and managed components
# for hermetic Nix sandbox builds of the reTerminal E1002 (ESP32-S3) firmware.
{ pkgs }:
let
  lib = pkgs.lib;
  pyPkgs = pkgs.python3Packages;

  idfVersion = "v6.0.3";

  idfZip = pkgs.fetchurl {
    urls = [
      "https://dl.espressif.com/github_assets/espressif/esp-idf/releases/download/${idfVersion}/esp-idf-${idfVersion}.zip"
      "https://github.com/espressif/esp-idf/releases/download/${idfVersion}/esp-idf-${idfVersion}.zip"
    ];
    sha256 = "748b12484402d8a1cb58ba68b7545d2a1f96d36820ab0145e0332c8348ba5ab7";
  };

  idfSrc = pkgs.stdenvNoCC.mkDerivation {
    pname = "esp-idf-src";
    version = idfVersion;
    dontUnpack = true;
    dontConfigure = true;
    dontFixup = true;
    nativeBuildInputs = [ pkgs.unzip ];
    buildPhase = ''
      mkdir -p "$out"
      unzip -q ${idfZip} -x '*/.git' '*/.git/*' -d "$TMPDIR/idf"
      cp -a "$TMPDIR/idf/esp-idf-${idfVersion}/." "$out/"
    '';
    installPhase = "true";
  };

  xtensaEspElf = pkgs.stdenvNoCC.mkDerivation {
    pname = "xtensa-esp-elf";
    version = "esp-15.2.0_20251204";
    src = pkgs.fetchurl {
      url = "https://github.com/espressif/crosstool-NG/releases/download/esp-15.2.0_20251204/xtensa-esp-elf-15.2.0_20251204-x86_64-linux-gnu.tar.xz";
      sha256 = "3d50f5cd5f173acfd524e07c1cd69bc99585731a415ca2e5bce879997fe602b8";
    };
    nativeBuildInputs = [ pkgs.autoPatchelfHook ];
    buildInputs = [
      pkgs.stdenv.cc.cc.lib
      pkgs.zlib
      pkgs.ncurses5
      pkgs.expat
    ];
    dontConfigure = true;
    dontBuild = true;
    dontStrip = true;
    installPhase = ''
      mkdir -p "$out"
      cp -a . "$out/"
    '';
  };

  espRomElfs = pkgs.stdenvNoCC.mkDerivation {
    pname = "esp-rom-elfs";
    version = "20260528";
    src = pkgs.fetchurl {
      url = "https://github.com/espressif/esp-rom-elfs/releases/download/20260528/esp-rom-elfs-20260528.tar.gz";
      sha256 = "caa463d3cbef2430a5a35847c1d9f2f152403b17a802050927ff60c8da54fe46";
    };
    dontConfigure = true;
    dontBuild = true;
    dontFixup = true;
    sourceRoot = ".";
    installPhase = ''
      mkdir -p "$out"
      cp -a . "$out/"
    '';
  };

  espIdfKconfig = pyPkgs.buildPythonPackage {
    pname = "esp-idf-kconfig";
    version = "3.15.0";
    format = "wheel";
    src = pkgs.fetchurl {
      url = "https://files.pythonhosted.org/packages/7b/75/40cf816637e58e681384e373767bb9386db0a0a38efc009af8559b51fd1f/esp_idf_kconfig-3.15.0-py3-none-any.whl";
      sha256 = "3637b6f55861cfa6664696caf17945edbfdc5da1d8aa8839d49fd3aa26fa6c0d";
    };
    dependencies = [
      pyPkgs.esp-pylib
      pyPkgs.pyparsing
      pyPkgs.textual
    ];
    doCheck = false;
  };

  esptoolPy = pyPkgs.toPythonModule pkgs.esptool;

  idfPython = pkgs.python3.withPackages (ps: [
    espIdfKconfig
    esptoolPy
    ps.esp-idf-size
    ps.esp-pylib
    ps.textual
    ps.click
    ps.rich-click
    ps.pyserial
    ps.cryptography
    ps.pyparsing
    ps.pyelftools
    ps.pyyaml
    ps.construct
    ps.rich
    ps.psutil
    ps.packaging
    ps.setuptools
    ps.intelhex
    ps.bitstring
    ps.reedsolo
    ps.argcomplete
  ]);

  componentSpecs = [
    {
      name = "espressif__esp_jpeg";
      url = "https://components-file.espressif.com/components/espressif/esp_jpeg/1.3.2/espressif__esp_jpeg-v1.3.2.zip";
      sha256 = "a90782a04062b5803275443b6598c4475bca2f215482e8d401ea58c9ff1ede65";
    }
    {
      name = "espressif__mdns";
      url = "https://components-file.espressif.com/components/espressif/mdns/1.16.1/espressif__mdns-v1.16.1.zip";
      sha256 = "c81ae1498ef14b7dbd071e134702948f047dbfae9e38a38411de2721a16dcf4e";
    }
    {
      name = "espressif__cjson";
      url = "https://components-file.espressif.com/components/espressif/cjson/1.7.19~2/espressif__cjson-v1.7.19_2.zip";
      sha256 = "2e13f18fa612d85eeec4001dee87b246beac64cf019bc28d4c4e2e1910adc7f1";
    }
    {
      name = "espressif__libpng";
      url = "https://components-file.espressif.com/components/espressif/libpng/1.6.59~1/espressif__libpng-v1.6.59_1.zip";
      sha256 = "cc228d4d75e58d684f83217726115fba971995df8037605dd4836f7e8654eeec";
    }
    {
      name = "espressif__zlib";
      url = "https://components-file.espressif.com/components/espressif/zlib/1.4.0/espressif__zlib-v1.4.0.zip";
      sha256 = "918967228bbf4e3125a7cecd0f5ea8856ad285fd68ecb84963cae5d6e75ad072";
    }
    {
      name = "espressif__qrcode";
      url = "https://components-file.espressif.com/components/espressif/qrcode/0.1.0~2/espressif__qrcode-v0.1.0_2.zip";
      sha256 = "e2c63ba6be178c2c6929aaf356709fc4cdbaeb4a8677b14d2e3f14a6623d9079";
    }
    {
      name = "joltwallet__littlefs";
      url = "https://components-file.espressif.com/components/joltwallet/littlefs/1.23.4/joltwallet__littlefs-v1.23.4.zip";
      sha256 = "3b09a6915d6e4fb2618c3869516237a6f197fd8c0f0273906a6ff8752d0a69d0";
    }
    {
      name = "camm2325__microlink";
      url = "https://components-file.espressif.com/components/camm2325/microlink/2.3.0/camm2325__microlink-v2.3.0.zip";
      sha256 = "ef3d19f01fcf866f40038634afaac391b3a0564df2e3cc98b7a23189ba2adbba";
    }
  ];

  managedComponents = pkgs.stdenvNoCC.mkDerivation {
    pname = "e1002-idf-managed-components";
    version = "1";
    dontUnpack = true;
    dontConfigure = true;
    dontFixup = true;
    nativeBuildInputs = [ pkgs.unzip ];
    buildPhase = ''
      mkdir -p "$out"
      ${lib.concatMapStringsSep "\n" (
        c:
        let
          zip = pkgs.fetchurl {
            inherit (c) url sha256;
          };
        in
        ''
          mkdir -p "$out/${c.name}"
          unzip -q ${zip} -d "$out/${c.name}"
        ''
      ) componentSpecs}
    '';
    installPhase = "true";
  };
in
{
  inherit
    idfSrc
    xtensaEspElf
    espRomElfs
    idfPython
    managedComponents
    ;
}
