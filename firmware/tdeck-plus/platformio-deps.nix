# PlatformIO packages and libraries for the T-Deck Plus firmware.
# Generated from the pinned install; versions and SHA-256 are fixed.
{ pkgs }:
let
  lib = pkgs.lib;

  # The PlatformIO registry serves its tarballs by HEAD redirect (it rejects a
  # direct GET from anything other than PlatformIO Core), so fetch them the
  # same way PlatformIO does, with the download pinned by SHA-256.
  fetchPI =
    url: hash:
    pkgs.stdenvNoCC.mkDerivation {
      name = "pio-download";
      dontUnpack = true;
      dontFixup = true;
      outputHashMode = "flat";
      outputHash = hash;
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
      hash,
      piopm,
      piopmRel ? ".piopm",
      stripRoot ? false,
      patchElf ? false,
      ignoreMissing ? [ ],
    }:
    pkgs.stdenvNoCC.mkDerivation {
      pname = "pio-${name}";
      version = "1";
      dontUnpack = true;
      dontStrip = true;
      autoPatchelfIgnoreMissingDeps = ignoreMissing;
      nativeBuildInputs = lib.optionals patchElf [ pkgs.autoPatchelfHook ];
      buildInputs = lib.optionals patchElf [
        pkgs.stdenv.cc.cc.lib
        pkgs.zlib
      ];
      buildPhase = ''
        runHook preBuild
        mkdir -p "$out"
        tar -xzf ${fetchPI url hash} -C "$out" ${lib.optionalString stripRoot "--strip-components=1"}
        mkdir -p "$out/$(dirname ${lib.escapeShellArg piopmRel})"
        printf '%s' ${lib.escapeShellArg piopm} > "$out/${piopmRel}"
        runHook postBuild
      '';
      installPhase = "true";
    };
in
{
  platform = unpack {
    name = "espressif32";
    url = "https://dl.registry.piolabs.com/download/platformio/platform/espressif32/6.11.0/espressif32-6.11.0.tar.gz";
    hash = "sha256-HD6oZggtbnUvkf0qn3bUy2dBfjIIqDm4irOH9aYSp70=";
    piopm = ''{"type": "platform", "name": "espressif32", "version": "6.11.0", "spec": {"owner": "platformio", "id": 8026, "name": "espressif32", "requirements": null, "uri": null}}'';
  };
  packages = [
    {
      name = "framework-arduinoespressif32";
      drv = unpack {
        name = "framework-arduinoespressif32";
        url = "https://dl.registry.piolabs.com/download/platformio/tool/framework-arduinoespressif32/3.20017.241212+sha.dcc1105b/framework-arduinoespressif32-3.20017.241212+sha.dcc1105b.tar.gz";
        hash = "sha256-fbz7hvnf1ez2yIHtgiYjnZ72Pyfh4aLd2HqHdi4v+8k=";
        piopm = ''{"type": "tool", "name": "framework-arduinoespressif32", "version": "3.20017.241212+sha.dcc1105b", "spec": {"owner": "platformio", "id": 8070, "name": "framework-arduinoespressif32", "requirements": null, "uri": null}}'';
      };
    }
    {
      name = "tool-esptoolpy";
      drv = unpack {
        name = "tool-esptoolpy";
        url = "https://dl.registry.piolabs.com/download/platformio/tool/tool-esptoolpy/1.40501.0/tool-esptoolpy-1.40501.0.tar.gz";
        hash = "sha256-aR11DGhFUFY0j6/f8Tc1QjPpybGyHa5IOeDF5hUbCnY=";
        piopm = ''{"type": "tool", "name": "tool-esptoolpy", "version": "1.40501.0", "spec": {"owner": "platformio", "id": 8161, "name": "tool-esptoolpy", "requirements": null, "uri": null}}'';
      };
    }
    {
      name = "tool-scons";
      drv = unpack {
        name = "tool-scons";
        url = "https://dl.registry.piolabs.com/download/platformio/tool/tool-scons/4.41101.0/tool-scons-4.41101.0.tar.gz";
        hash = "sha256-5AXeH80zB/qA1iTwKQx80w+7R/Z+E1qfVtfka2uJUxE=";
        piopm = ''{"type": "tool", "name": "tool-scons", "version": "4.41101.0", "spec": {"owner": "platformio", "id": 8192, "name": "tool-scons", "requirements": null, "uri": null}}'';
      };
    }
    {
      name = "toolchain-riscv32-esp";
      drv = unpack {
        name = "toolchain-riscv32-esp";
        url = "https://dl.registry.piolabs.com/download/espressif/tool/toolchain-riscv32-esp/8.4.0+2021r2-patch5/toolchain-riscv32-esp-linux_x86_64-8.4.0+2021r2-patch5.tar.gz";
        hash = "sha256-UlIFrju2mTeGPU14eBjdTzw3PI0kLaSqIrIgsSx+1Mk=";
        piopm = ''{"type": "tool", "name": "toolchain-riscv32-esp", "version": "8.4.0+2021r2-patch5", "spec": {"owner": "espressif", "id": 15395, "name": "toolchain-riscv32-esp", "requirements": null, "uri": null}}'';
        patchElf = true;
        ignoreMissing = [ "libpython2.7.so.1.0" ];
      };
    }
    {
      name = "toolchain-xtensa-esp32s3";
      drv = unpack {
        name = "toolchain-xtensa-esp32s3";
        url = "https://dl.registry.piolabs.com/download/espressif/tool/toolchain-xtensa-esp32s3/8.4.0+2021r2-patch5/toolchain-xtensa-esp32s3-linux_x86_64-8.4.0+2021r2-patch5.tar.gz";
        hash = "sha256-ZhjoqR/KR9oJyECmG/AIsfBmmFUzicAch4jlldjoTak=";
        piopm = ''{"type": "tool", "name": "toolchain-xtensa-esp32s3", "version": "8.4.0+2021r2-patch5", "spec": {"owner": "espressif", "id": 12550, "name": "toolchain-xtensa-esp32s3", "requirements": null, "uri": null}}'';
        patchElf = true;
        ignoreMissing = [ "libpython2.7.so.1.0" ];
      };
    }
  ];
  libraries = [
    {
      name = "Adafruit AHTX0";
      drv = unpack {
        name = "Adafruit AHTX0";
        url = "https://dl.registry.piolabs.com/download/adafruit/library/Adafruit%20AHTX0/2.0.6/AdafruitAHTX0-2.0.6.tar.gz";
        hash = "sha256-AHPLITxb2vsCXikQGuJ5AQnk/h8LiHgH4mbPh9FTgvU=";
        piopm = ''{"type": "library", "name": "Adafruit AHTX0", "version": "2.0.6", "spec": {"owner": "adafruit", "id": 7142, "name": "Adafruit AHTX0", "requirements": null, "uri": null}}'';
      };
    }
    {
      name = "Adafruit BME280 Library";
      drv = unpack {
        name = "Adafruit BME280 Library";
        url = "https://dl.registry.piolabs.com/download/adafruit/library/Adafruit%20BME280%20Library/2.3.0/AdafruitBME280Library-2.3.0.tar.gz";
        hash = "sha256-y67IxgQBHo15Udz5kTKJ9ssgmu/WVCmW2I4BkK7wreE=";
        piopm = ''{"type": "library", "name": "Adafruit BME280 Library", "version": "2.3.0", "spec": {"owner": "adafruit", "id": 166, "name": "Adafruit BME280 Library", "requirements": null, "uri": null}}'';
      };
    }
    {
      name = "Adafruit BME680 Library";
      drv = unpack {
        name = "Adafruit BME680 Library";
        url = "https://dl.registry.piolabs.com/download/adafruit/library/Adafruit%20BME680%20Library/2.0.6/AdafruitBME680Library-2.0.6.tar.gz";
        hash = "sha256-yw0+FhH9X3Sk6YooksqiFhl1nqYGnqVdEV1HgR1Jid4=";
        piopm = ''{"type": "library", "name": "Adafruit BME680 Library", "version": "2.0.6", "spec": {"owner": "adafruit", "id": 1922, "name": "Adafruit BME680 Library", "requirements": null, "uri": null}}'';
      };
    }
    {
      name = "Adafruit BMP085 Library";
      drv = unpack {
        name = "Adafruit BMP085 Library";
        url = "https://dl.registry.piolabs.com/download/adafruit/library/Adafruit%20BMP085%20Library/1.2.4/AdafruitBMP085Library-1.2.4.tar.gz";
        hash = "sha256-kxOQSyNFCWYxZ6FKbbvarZfTqJZcDpnf01BIwggMp4Y=";
        piopm = ''{"type": "library", "name": "Adafruit BMP085 Library", "version": "1.2.4", "spec": {"owner": "adafruit", "id": 525, "name": "Adafruit BMP085 Library", "requirements": null, "uri": null}}'';
      };
    }
    {
      name = "Adafruit BMP280 Library";
      drv = unpack {
        name = "Adafruit BMP280 Library";
        url = "https://dl.registry.piolabs.com/download/adafruit/library/Adafruit%20BMP280%20Library/2.6.8/AdafruitBMP280Library-2.6.8.tar.gz";
        hash = "sha256-fMttfFStPN9p3BFam2DHNhnhp2zr3Nbv24uw+U0qcyQ=";
        piopm = ''{"type": "library", "name": "Adafruit BMP280 Library", "version": "2.6.8", "spec": {"owner": "adafruit", "id": 528, "name": "Adafruit BMP280 Library", "requirements": null, "uri": null}}'';
      };
    }
    {
      name = "Adafruit BusIO";
      drv = unpack {
        name = "Adafruit BusIO";
        url = "https://dl.registry.piolabs.com/download/adafruit/library/Adafruit%20BusIO/1.17.4/AdafruitBusIO-1.17.4.tar.gz";
        hash = "sha256-QGFGCBylhP+jAmQjXycFIbEzXWnXt2CAfGUOUCwyOGI=";
        piopm = ''{"type": "library", "name": "Adafruit BusIO", "version": "1.17.4", "spec": {"owner": "adafruit", "id": 6214, "name": "Adafruit BusIO", "requirements": null, "uri": null}}'';
      };
    }
    {
      name = "Adafruit GFX Library";
      drv = unpack {
        name = "Adafruit GFX Library";
        url = "https://dl.registry.piolabs.com/download/adafruit/library/Adafruit%20GFX%20Library/2.0.1/AdafruitGFXLibrary-2.0.1.tar.gz";
        hash = "sha256-diesIhZjIXs95DqR/uqmr7g7QRofeF4utXnIamqi16U=";
        piopm = ''{"type": "library", "name": "Adafruit GFX Library", "version": "2.0.1", "spec": {"owner": "adafruit", "id": 13, "name": "Adafruit GFX Library", "requirements": null, "uri": null}}'';
      };
    }
    {
      name = "Adafruit INA219";
      drv = unpack {
        name = "Adafruit INA219";
        url = "https://dl.registry.piolabs.com/download/adafruit/library/Adafruit%20INA219/1.2.3/AdafruitINA219-1.2.3.tar.gz";
        hash = "sha256-Nn7Of80jHOIVC8URpiZz/K7ZhVgQZQ5fuI7YHleI3wk=";
        piopm = ''{"type": "library", "name": "Adafruit INA219", "version": "1.2.3", "spec": {"owner": "adafruit", "id": 160, "name": "Adafruit INA219", "requirements": null, "uri": null}}'';
      };
    }
    {
      name = "Adafruit INA260 Library";
      drv = unpack {
        name = "Adafruit INA260 Library";
        url = "https://dl.registry.piolabs.com/download/adafruit/library/Adafruit%20INA260%20Library/1.5.4/AdafruitINA260Library-1.5.4.tar.gz";
        hash = "sha256-Vbz2txMYYPfYpBdY+gkpa1o6QdlJCYmvrW9FucSFRlM=";
        piopm = ''{"type": "library", "name": "Adafruit INA260 Library", "version": "1.5.4", "spec": {"owner": "adafruit", "id": 6239, "name": "Adafruit INA260 Library", "requirements": null, "uri": null}}'';
      };
    }
    {
      name = "Adafruit INA3221 Library";
      drv = unpack {
        name = "Adafruit INA3221 Library";
        url = "https://dl.registry.piolabs.com/download/adafruit/library/Adafruit%20INA3221%20Library/1.0.3/AdafruitINA3221Library-1.0.3.tar.gz";
        hash = "sha256-35cHd9BKKtoI0L23sXr4kbN8+EAH5A0PSmq91YoWrO4=";
        piopm = ''{"type": "library", "name": "Adafruit INA3221 Library", "version": "1.0.3", "spec": {"owner": "adafruit", "id": 17880, "name": "Adafruit INA3221 Library", "requirements": null, "uri": null}}'';
      };
    }
    {
      name = "Adafruit MLX90614 Library";
      drv = unpack {
        name = "Adafruit MLX90614 Library";
        url = "https://dl.registry.piolabs.com/download/adafruit/library/Adafruit%20MLX90614%20Library/2.1.7/AdafruitMLX90614Library-2.1.7.tar.gz";
        hash = "sha256-UfXYIvTLe53kNEX4IxDKmMtyY4vmZ1C1nCadubscjb4=";
        piopm = ''{"type": "library", "name": "Adafruit MLX90614 Library", "version": "2.1.7", "spec": {"owner": "adafruit", "id": 782, "name": "Adafruit MLX90614 Library", "requirements": null, "uri": null}}'';
      };
    }
    {
      name = "Adafruit NeoPixel";
      drv = unpack {
        name = "Adafruit NeoPixel";
        url = "https://dl.registry.piolabs.com/download/adafruit/library/Adafruit%20NeoPixel/1.16.0/AdafruitNeoPixel-1.16.0.tar.gz";
        hash = "sha256-xtaXtzaw6c0PSFl7cn1vau7N3h17GC0V6Mycj/qGNts=";
        piopm = ''{"type": "library", "name": "Adafruit NeoPixel", "version": "1.16.0", "spec": {"owner": "adafruit", "id": 28, "name": "Adafruit NeoPixel", "requirements": null, "uri": null}}'';
      };
    }
    {
      name = "Adafruit SH110X";
      drv = unpack {
        name = "Adafruit SH110X";
        url = "https://dl.registry.piolabs.com/download/adafruit/library/Adafruit%20SH110X/2.1.15/AdafruitSH110X-2.1.15.tar.gz";
        hash = "sha256-8cSnsh0h0t6tP1iAIEFPUjvXppbXMOjog1LPxYS1RGk=";
        piopm = ''{"type": "library", "name": "Adafruit SH110X", "version": "2.1.15", "spec": {"owner": "adafruit", "id": 7444, "name": "Adafruit SH110X", "requirements": null, "uri": null}}'';
      };
    }
    {
      name = "Adafruit SHTC3 Library";
      drv = unpack {
        name = "Adafruit SHTC3 Library";
        url = "https://dl.registry.piolabs.com/download/adafruit/library/Adafruit%20SHTC3%20Library/1.0.2/AdafruitSHTC3Library-1.0.2.tar.gz";
        hash = "sha256-TPybKnKjs/1URzkrKmHfnnt3bJFx0AjnRTlYkPNV7pU=";
        piopm = ''{"type": "library", "name": "Adafruit SHTC3 Library", "version": "1.0.2", "spec": {"owner": "adafruit", "id": 7407, "name": "Adafruit SHTC3 Library", "requirements": null, "uri": null}}'';
      };
    }
    {
      name = "Adafruit SSD1306";
      drv = unpack {
        name = "Adafruit SSD1306";
        url = "https://dl.registry.piolabs.com/download/adafruit/library/Adafruit%20SSD1306/2.5.18/AdafruitSSD1306-2.5.18.tar.gz";
        hash = "sha256-DJRzkB5fOwY2nLc6oWTToG28zrbjEzVcDyIoUUsixq8=";
        piopm = ''{"type": "library", "name": "Adafruit SSD1306", "version": "2.5.18", "spec": {"owner": "adafruit", "id": 135, "name": "Adafruit SSD1306", "requirements": null, "uri": null}}'';
      };
    }
    {
      name = "Adafruit ST7735 and ST7789 Library";
      drv = unpack {
        name = "Adafruit ST7735 and ST7789 Library";
        url = "https://dl.registry.piolabs.com/download/adafruit/library/Adafruit%20ST7735%20and%20ST7789%20Library/1.12.0/AdafruitST7735andST7789Library-1.12.0.tar.gz";
        hash = "sha256-4oRrhT9v2QCiRg1gjzRrl/4KSc77XB67swm+GIylp5g=";
        piopm = ''{"type": "library", "name": "Adafruit ST7735 and ST7789 Library", "version": "1.12.0", "spec": {"owner": "adafruit", "id": 12, "name": "Adafruit ST7735 and ST7789 Library", "requirements": null, "uri": null}}'';
      };
    }
    {
      name = "Adafruit Unified Sensor";
      drv = unpack {
        name = "Adafruit Unified Sensor";
        url = "https://dl.registry.piolabs.com/download/adafruit/library/Adafruit%20Unified%20Sensor/1.2.0/AdafruitUnifiedSensor-1.2.0.tar.gz";
        hash = "sha256-d7e2lZIyHALG9Ol4G7XWlzIxCqHCkn7wtVvmM5vyg8s=";
        piopm = ''{"type": "library", "name": "Adafruit Unified Sensor", "version": "1.2.0", "spec": {"owner": "adafruit", "id": 31, "name": "Adafruit Unified Sensor", "requirements": null, "uri": null}}'';
      };
    }
    {
      name = "Adafruit seesaw Library";
      drv = unpack {
        name = "Adafruit seesaw Library";
        url = "https://dl.registry.piolabs.com/download/adafruit/library/Adafruit%20seesaw%20Library/1.8.0/AdafruitseesawLibrary-1.8.0.tar.gz";
        hash = "sha256-Bs6IptxRCCZrgYKH6AjaMZCa+KpQLnBiRS1FZgyCI1c=";
        piopm = ''{"type": "library", "name": "Adafruit seesaw Library", "version": "1.8.0", "spec": {"owner": "adafruit", "id": 1890, "name": "Adafruit seesaw Library", "requirements": null, "uri": null}}'';
      };
    }
    {
      name = "Adafruit_VL53L0X";
      drv = unpack {
        name = "Adafruit_VL53L0X";
        url = "https://dl.registry.piolabs.com/download/adafruit/library/Adafruit_VL53L0X/1.2.5/Adafruit_VL53L0X-1.2.5.tar.gz";
        hash = "sha256-/PCjaW2lHySkuocRwNxjt8QHfRZ2Qw8ZuPPhux0te+4=";
        piopm = ''{"type": "library", "name": "Adafruit_VL53L0X", "version": "1.2.5", "spec": {"owner": "adafruit", "id": 1494, "name": "Adafruit_VL53L0X", "requirements": null, "uri": null}}'';
      };
    }
    {
      name = "ArduinoJson";
      drv = unpack {
        name = "ArduinoJson";
        url = "https://dl.registry.piolabs.com/download/bblanchon/library/ArduinoJson/7.4.3/ArduinoJson-7.4.3.tar.gz";
        hash = "sha256-WmphKSczo2XpOEzmo9Ydvt9xJagUsUJKNBfjE13CUZA=";
        piopm = ''{"type": "library", "name": "ArduinoJson", "version": "7.4.3", "spec": {"owner": "bblanchon", "id": 64, "name": "ArduinoJson", "requirements": null, "uri": null}}'';
      };
    }
    {
      name = "Arduino_LPS22HB";
      drv = unpack {
        name = "Arduino_LPS22HB";
        url = "https://dl.registry.piolabs.com/download/arduino-libraries/library/Arduino_LPS22HB/1.0.3/Arduino_LPS22HB-1.0.3.tar.gz";
        hash = "sha256-c9Fzf7gGahw1DLirc7Xv6H+3Q6YyH/cZuzuu9W/1/Oo=";
        piopm = ''{"type": "library", "name": "Arduino_LPS22HB", "version": "1.0.3", "spec": {"owner": "arduino-libraries", "id": 6591, "name": "Arduino_LPS22HB", "requirements": null, "uri": null}}'';
      };
    }
    {
      name = "AsyncTCP";
      drv = unpack {
        name = "AsyncTCP";
        url = "https://dl.registry.piolabs.com/download/esp32async/library/AsyncTCP/3.6.1/AsyncTCP-3.6.1.tar.gz";
        hash = "sha256-sDhvTlTVWiIffCTxuqY1E0Gvv6kjHQTNjV3RuRPgjA0=";
        piopm = ''{"type": "library", "name": "AsyncTCP", "version": "3.6.1", "spec": {"owner": "esp32async", "id": 18273, "name": "AsyncTCP", "requirements": null, "uri": null}}'';
      };
    }
    {
      name = "CayenneLPP";
      drv = unpack {
        name = "CayenneLPP";
        url = "https://dl.registry.piolabs.com/download/electroniccats/library/CayenneLPP/1.6.1/CayenneLPP-1.6.1.tar.gz";
        hash = "sha256-43F6xfbBfuYXzBKVBpiZc6zdQK2ockx80frYwh54RCM=";
        piopm = ''{"type": "library", "name": "CayenneLPP", "version": "1.6.1", "spec": {"owner": "electroniccats", "id": 1767, "name": "CayenneLPP", "requirements": null, "uri": null}}'';
      };
    }
    {
      name = "Crypto";
      drv = unpack {
        name = "Crypto";
        url = "https://dl.registry.piolabs.com/download/rweather/library/Crypto/0.4.0/Crypto-0.4.0.tar.gz";
        hash = "sha256-GGd0Cq0NYb3LrCX228ju/m7tnns39I2dC52AUArUMeA=";
        piopm = ''{"type": "library", "name": "Crypto", "version": "0.4.0", "spec": {"owner": "rweather", "id": 1168, "name": "Crypto", "requirements": null, "uri": null}}'';
      };
    }
    {
      name = "ESPAsyncWebServer";
      drv = unpack {
        name = "ESPAsyncWebServer";
        url = "https://dl.registry.piolabs.com/download/esp32async/library/ESPAsyncWebServer/3.10.3/ESPAsyncWebServer-3.10.3.tar.gz";
        hash = "sha256-fVMYWQ9ctSQn5ixGTinzF2R5/4t3oXVHppxlpnVe/oA=";
        piopm = ''{"type": "library", "name": "ESPAsyncWebServer", "version": "3.10.3", "spec": {"owner": "esp32async", "id": 18274, "name": "ESPAsyncWebServer", "requirements": null, "uri": null}}'';
      };
    }
    {
      name = "INA226";
      drv = unpack {
        name = "INA226";
        url = "https://dl.registry.piolabs.com/download/robtillaart/library/INA226/0.6.6/INA226-0.6.6.tar.gz";
        hash = "sha256-HUa1a0EjrE19rjDSWlmZVwfpp8r43mE07xRdvuIUaN8=";
        piopm = ''{"type": "library", "name": "INA226", "version": "0.6.6", "spec": {"owner": "robtillaart", "id": 12232, "name": "INA226", "requirements": null, "uri": null}}'';
      };
    }
    {
      name = "Melopero RV3028";
      drv = unpack {
        name = "Melopero RV3028";
        url = "https://dl.registry.piolabs.com/download/melopero/library/Melopero%20RV3028/1.2.0/MeloperoRV3028-1.2.0.tar.gz";
        hash = "sha256-yneEAW/ujUUSdIkMRx82Utc+hSwq+JlCz2AYPhLX99g=";
        piopm = ''{"type": "library", "name": "Melopero RV3028", "version": "1.2.0", "spec": {"owner": "melopero", "id": 11317, "name": "Melopero RV3028", "requirements": null, "uri": null}}'';
      };
    }
    {
      name = "MicroNMEA";
      drv = unpack {
        name = "MicroNMEA";
        url = "https://dl.registry.piolabs.com/download/stevemarple/library/MicroNMEA/2.0.6/MicroNMEA-2.0.6.tar.gz";
        hash = "sha256-Ob6eu3MwCy4a28pfR425lkpuIcGjKtsKMcCp/+ZLplo=";
        piopm = ''{"type": "library", "name": "MicroNMEA", "version": "2.0.6", "spec": {"owner": "stevemarple", "id": 625, "name": "MicroNMEA", "requirements": null, "uri": null}}'';
      };
    }
    {
      name = "NimBLE-Arduino";
      drv = unpack {
        name = "NimBLE-Arduino";
        url = "https://dl.registry.piolabs.com/download/h2zero/library/NimBLE-Arduino/1.4.3/NimBLE-Arduino-1.4.3.tar.gz";
        hash = "sha256-m25Mq/jJATPuHXvJwQ7f8U8iYy74P+GGAVw9FyExDv0=";
        piopm = ''{"type": "library", "name": "NimBLE-Arduino", "version": "1.4.3", "spec": {"owner": "h2zero", "id": 11070, "name": "NimBLE-Arduino", "requirements": null, "uri": null}}'';
      };
    }
    {
      name = "PubSubClient";
      drv = unpack {
        name = "PubSubClient";
        url = "https://dl.registry.piolabs.com/download/knolleary/library/PubSubClient/2.8/PubSubClient-2.8.tar.gz";
        hash = "sha256-L/2pw1bRCSJCGNoZL97qtvAk7oslvtYaJtxW44YQKIo=";
        piopm = ''{"type": "library", "name": "PubSubClient", "version": "2.8.0", "spec": {"owner": "knolleary", "id": 89, "name": "PubSubClient", "requirements": null, "uri": null}}'';
      };
    }
    {
      name = "RTClib";
      drv = unpack {
        name = "RTClib";
        url = "https://dl.registry.piolabs.com/download/adafruit/library/RTClib/2.1.4/RTClib-2.1.4.tar.gz";
        hash = "sha256-mTnofGloedezR1Gra9hdER5KlPWWmCkcTHl5AF7VMHA=";
        piopm = ''{"type": "library", "name": "RTClib", "version": "2.1.4", "spec": {"owner": "adafruit", "id": 83, "name": "RTClib", "requirements": null, "uri": null}}'';
      };
    }
    {
      name = "RadioLib";
      drv = unpack {
        name = "RadioLib";
        url = "https://dl.registry.piolabs.com/download/jgromes/library/RadioLib/7.8.1/RadioLib-7.8.1.tar.gz";
        hash = "sha256-watg05sGfqJoEXZaV39RQMILHXOifU9cp4vZ9PIYEPA=";
        piopm = ''{"type": "library", "name": "RadioLib", "version": "7.8.1", "spec": {"owner": "jgromes", "id": 5795, "name": "RadioLib", "requirements": null, "uri": null}}'';
      };
    }
    {
      name = "Sensirion Core";
      drv = unpack {
        name = "Sensirion Core";
        url = "https://dl.registry.piolabs.com/download/sensirion/library/Sensirion%20Core/0.7.3/SensirionCore-0.7.3.tar.gz";
        hash = "sha256-dIV7mXE07fkmaZU+CCYcW0oqPAeqzYpNJz4XsXbWO4Y=";
        piopm = ''{"type": "library", "name": "Sensirion Core", "version": "0.7.3", "spec": {"owner": "sensirion", "id": 11744, "name": "Sensirion Core", "requirements": null, "uri": null}}'';
      };
    }
    {
      name = "Sensirion I2C SHT4x";
      drv = unpack {
        name = "Sensirion I2C SHT4x";
        url = "https://dl.registry.piolabs.com/download/sensirion/library/Sensirion%20I2C%20SHT4x/1.1.2/SensirionI2CSHT4x-1.1.2.tar.gz";
        hash = "sha256-CdcjO5B6Ew9NOzSVc9Wqmnq664yrWd0OROgRNPA3GHE=";
        piopm = ''{"type": "library", "name": "Sensirion I2C SHT4x", "version": "1.1.2", "spec": {"owner": "sensirion", "id": 12994, "name": "Sensirion I2C SHT4x", "requirements": null, "uri": null}}'';
      };
    }
    {
      name = "base64";
      drv = unpack {
        name = "base64";
        url = "https://dl.registry.piolabs.com/download/densaugeo/library/base64/1.4.0/base64-1.4.0.tar.gz";
        hash = "sha256-z7BiVJ0ZZH4DAMjwGwtUKnSC/NuF1DJVKQDTkJv3Xlw=";
        piopm = ''{"type": "library", "name": "base64", "version": "1.4.0", "spec": {"owner": "densaugeo", "id": 758, "name": "base64", "requirements": null, "uri": null}}'';
      };
    }
    {
      name = "lvgl";
      drv = unpack {
        name = "lvgl";
        url = "https://dl.registry.piolabs.com/download/lvgl/library/lvgl/8.4.0/lvgl-8.4.0.tar.gz";
        hash = "sha256-q0m4ElRWlCtjTsVflSzAxlSGs7yq6azWgwvb7NZSXns=";
        piopm = ''{"type": "library", "name": "lvgl", "version": "8.4.0", "spec": {"owner": "lvgl", "id": 6598, "name": "lvgl", "requirements": null, "uri": null}}'';
      };
    }
  ];
  meshcore = unpack {
    name = "MeshCore";
    url = "https://github.com/ALLFATHER-BV/meshcomod/archive/9666d86d40ba8af8fa0cb0149a3a231784ad432a.tar.gz";
    hash = "sha256-nmYRec/O8/UFiajMankCzHmxJ27M7CvZ01ckxdHOB4g=";
    stripRoot = true;
    piopmRel = ".git/.piopm";
    piopm = ''{"type": "library", "name": "MeshCore", "version": "1.10.0+sha.9666d86", "spec": {"owner": null, "id": null, "name": "meshcomod", "requirements": null, "uri": "git+https://github.com/ALLFATHER-BV/meshcomod.git#core-v1.19.0"}}'';
  };
}
