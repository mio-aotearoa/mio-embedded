#!/usr/bin/env bash
# Build every card asset this firmware downloads on first use, into out/assets/.
#
#   IME (out/ime/):        dict_pinyin.dat, skk_mdic.bin, cjk14.bin
#   ESP-AI (/esp32ai/):    esp32ai-vocab.bin, esp32ai-tokenizer.bin
#   Browser (/browser/):   lexbor-enc.bin
#
# .github/workflows/assets.yml runs this and republishes the result as the
# "latest" release, so the Download presets and first-use fetches resolve.
#
# Usage: scripts/assets-release.sh
# Publish by hand: gh release create assets out/assets/* --latest
set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
out="$root/out/assets"
mkdir -p "$out"

echo "==> IME dictionaries and font"
"$root/scripts/ime-assets.sh"

echo "==> ESP-AI token tables"
"$root/scripts/esp32ai-tables.py" --out "$out"

echo "==> Lexbor legacy encoding tables"
"$root/scripts/lexbor-tables.py" \
    --bin "$out/lexbor-enc.bin" \
    --header "$root/firmware/tdeck-plus/browser/lexbor_tables_gen.h"

cp "$root/out/ime/dict_pinyin.dat" "$root/out/ime/skk_mdic.bin" "$root/out/ime/cjk14.bin" "$out/"

echo "==> ready in ${out#$root/}"
ls -la "$out"
