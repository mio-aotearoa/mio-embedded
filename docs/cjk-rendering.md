# CJK on the T-Deck

Physical-keyboard IME with dictionaries and a bitmap font on the SD card
(`/ime/`). No librime; no flash-embedded CJK font (factory slot is tight).

## Assets (download to `/ime/`)

| File | Role | Build |
|---|---|---|
| `dict_pinyin.dat` | libgooglepinyin system dict (~1.0 MB) | `scripts/pinyin-dict.sh` |
| `skk_mdic.bin` | Japanese kanji (SKK middle, ~210 KB) | `scripts/skk-dict.sh` |
| `cjk14.bin` | LVGL 8 bin font, 14px/1bpp (~0.5 MB), including Japanese punctuation | `scripts/cjk-font.sh` |

One-shot: `scripts/assets-release.sh` → `out/assets/`. The GitHub workflow
`.github/workflows/assets.yml` builds these on every push to `main` and
republishes them as the **latest** release, so the Download presets and the
first-use fetches resolve:

```
https://github.com/mio-aotearoa/mio-embedded/releases/latest/download/dict_pinyin.dat
```

The `ime-assets` branch is gone. To publish by hand:

```bash
scripts/assets-release.sh
gh release create assets out/assets/* --latest
```

Or copy the three files onto the card under `/ime/` over USB.

## Usage

Long-press a text field (Kiwix / Browser / Download) to cycle **Off → Japanese →
Chinese → Off**.

* **Japanese:** type romaji, Space → kana; with `skk_mdic.bin`, Space then offers
  kanji (1–9 / Enter / Space to cycle; Esc dismisses).
* **Chinese:** type pinyin, then Space → candidate bar. Needs `dict_pinyin.dat`.
  * Space picks the highlighted candidate (the first one on opening).
  * Digits 1–9 pick from the page on screen.
  * Left/Right walk the list and turn the page; the `[page/total]` prefix shows
    where you are. Up to 27 candidates are kept (three pages).
  * Enter picks the highlight; Esc closes the bar and keeps the pinyin.
  * After a pick, any pinyin left over keeps composing.
  * A lone `,` `.` `?` `!` `:` `;` becomes ，。？！：； .
* Glyphs need `cjk14.bin` (otherwise tofu boxes).

Engine: LVGL-free `ime_engine` + libgooglepinyin from
`third_party/lvgl_pinyin_ime` (not the LVGL 9 on-screen keyboard widget).
