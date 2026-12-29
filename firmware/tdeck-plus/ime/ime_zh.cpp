// SPDX-License-Identifier: GPL-3.0-or-later
#include "ime_zh.h"

#include "ime_cand.h"
#include "ime_paths.h"
#include "lvgl_pinyin_ime/ime_engine.h"

#include <Arduino.h>
#include <SD.h>
#include <ctype.h>
#include <stdio.h>
#include <string.h>

namespace
{
bool s_open = false;
lv_obj_t *s_ta = nullptr;
char s_pendingPinyin[IME_ENGINE_MAX_PINYIN_LEN + 1];

bool pinyinChar(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '\'';
}

size_t trailingPinyin(const char *text, char *out, size_t outCap)
{
    if (!text || !out || outCap == 0) return 0;
    size_t n = strlen(text);
    size_t start = n;
    while (start > 0 && pinyinChar(text[start - 1])) --start;
    size_t len = n - start;
    if (len == 0 || len >= outCap) return 0;
    for (size_t i = 0; i < len; ++i) out[i] = (char)tolower((unsigned char)text[start + i]);
    out[len] = 0;
    return len;
}

void deleteTrailing(lv_obj_t *ta, size_t runLen)
{
    for (size_t i = 0; i < runLen; ++i) lv_textarea_del_char(ta);
}

// The engine cuts a candidate at the buffer size, which can split a UTF-8
// character. Shrink to the last complete character so no broken glyph shows.
void shrinkToUtf8(char *s, size_t n)
{
    if (n == 0) return;
    size_t i = n;
    while (i > 0 && ((unsigned char)s[i - 1] & 0xC0) == 0x80) --i;
    if (i == 0) return;
    const unsigned char lead = (unsigned char)s[i - 1];
    size_t need = 1;
    if ((lead & 0x80) == 0) need = 1;
    else if ((lead & 0xE0) == 0xC0) need = 2;
    else if ((lead & 0xF0) == 0xE0) need = 3;
    else if ((lead & 0xF8) == 0xF0) need = 4;
    const size_t have = n - (i - 1);
    if (have >= need) return;  // the last character is whole
    s[i - 1] = 0;
}

// Full-width punctuation, as a Chinese IME normally types it.
const char *fullWidthPunct(int key)
{
    switch (key)
    {
        case ',': return "\xEF\xBC\x8C";  // ，
        case '.': return "\xE3\x80\x82";  // 。
        case '?': return "\xEF\xBC\x9F";  // ？
        case '!': return "\xEF\xBC\x81";  // ！
        case ':': return "\xEF\xBC\x9A";  // ：
        case ';': return "\xEF\xBC\x9B";  // ；
        default: return nullptr;
    }
}

// Copy candidate `index` into `out`, keeping whole characters only.
bool engineCandidate(size_t index, char *out, size_t outCap)
{
    if (outCap < 5) return false;
    const size_t n = ime_engine_candidate(index, out, outCap - 1);
    if (n == 0) return false;
    out[n] = 0;
    shrinkToUtf8(out, n);
    return out[0] != 0;
}

int fillCandidates(ImeCandList &list, size_t n)
{
    list.count = 0;
    list.selected = 0;
    list.spacePicks = true;
    for (size_t i = 0; i < n && list.count < kImeCandPool; ++i)
    {
        if (engineCandidate(i, list.items[list.count], sizeof list.items[0])) ++list.count;
    }
    return list.count;
}

void onPick(int index, void *user)
{
    (void)user;
    lv_obj_t *ta = s_ta;
    if (!ta || !lv_obj_is_valid(ta)) return;
    char text[kImeCandTextLen];
    if (!engineCandidate((size_t)index, text, sizeof text)) return;
    // Replace the pending pinyin run with the chosen Hanzi.
    const size_t run = strlen(s_pendingPinyin);
    if (run) deleteTrailing(ta, run);
    lv_textarea_add_text(ta, text);
    ime_engine_choose((size_t)index);
    // If syllables remain, keep composing.
    size_t remLen = 0;
    const char *rem = ime_engine_remaining_pinyin(&remLen);
    if (rem && remLen)
    {
        snprintf(s_pendingPinyin, sizeof s_pendingPinyin, "%s", rem);
        lv_textarea_add_text(ta, s_pendingPinyin);
        static ImeCandList list;  // 4.7 KB: keep it off the LVGL task stack
        const size_t n = ime_engine_search(s_pendingPinyin, strlen(s_pendingPinyin));
        if (fillCandidates(list, n) > 0) imeCandShow(&list, s_pendingPinyin, onPick, nullptr);
        else ime_engine_reset();
    }
    else
    {
        s_pendingPinyin[0] = 0;
        ime_engine_reset();
    }
}

bool openCandidates(lv_obj_t *ta, const char *pinyin)
{
    const size_t n = ime_engine_search(pinyin, strlen(pinyin));
    if (n == 0) return false;
    static ImeCandList list;  // 4.7 KB: keep it off the LVGL task stack
    if (fillCandidates(list, n) == 0) return false;
    snprintf(s_pendingPinyin, sizeof s_pendingPinyin, "%s", pinyin);
    s_ta = ta;
    imeCandShow(&list, pinyin, onPick, nullptr);
    return true;
}
}  // namespace

bool imeZhEnsure(void)
{
    if (s_open) return true;
    if (!SD.exists(IME_PINYIN_DICT)) return false;
    // Engine uses fopen — must use the VFS mount path, not SD.open's "/ime/...".
    if (!ime_engine_open(IME_PINYIN_DICT_VFS, nullptr)) return false;
    ime_engine_set_max_lens(IME_ENGINE_MAX_PINYIN_LEN, 32);
    s_open = true;
    return true;
}

bool imeZhDictReady(void) { return s_open || SD.exists(IME_PINYIN_DICT); }

bool imeZhHandleKey(lv_obj_t *ta, int key)
{
    if (!ta) return false;
    if (imeCandVisible() && imeCandHandleKey(key)) return true;

    // A lone punctuation key becomes its full-width form, as in any Chinese IME.
    // This needs no dictionary, so it runs before the engine is opened.
    if (const char *punct = fullWidthPunct(key))
    {
        lv_textarea_add_text(ta, punct);
        return true;
    }

    if (!imeZhEnsure()) return false;

    if (key == ' ' || key == 0x0D || key == 0x0A)
    {
        const char *text = lv_textarea_get_text(ta);
        if (!text) return false;
        if ((size_t)lv_textarea_get_cursor_pos(ta) != strlen(text)) return false;
        char py[IME_ENGINE_MAX_PINYIN_LEN + 1];
        const size_t len = trailingPinyin(text, py, sizeof py);
        if (len < 1) return false;
        ime_engine_reset();
        if (!openCandidates(ta, py)) return false;
        // Leave the pinyin visible until a candidate is picked.
        return true;
    }
    return false;
}
