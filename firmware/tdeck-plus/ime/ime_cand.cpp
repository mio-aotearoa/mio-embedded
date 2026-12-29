// SPDX-License-Identifier: GPL-3.0-or-later
#include "ime_cand.h"

#include "ime_font.h"

#include <stdio.h>
#include <string.h>

namespace
{
lv_obj_t *s_bar = nullptr;
lv_obj_t *s_label = nullptr;
ImeCandList s_list{};
ImeCandList s_scratch{};
ImeCandPickFn s_onPick = nullptr;
void *s_user = nullptr;

int pageStart(void) { return (s_list.selected / kImeCandPage) * kImeCandPage; }

void pickSelected(void)
{
    if (!s_onPick) return;
    ImeCandPickFn fn = s_onPick;
    void *u = s_user;
    const int sel = s_list.selected;
    imeCandHide();
    fn(sel, u);
}

void refreshLabel(void)
{
    if (!s_label) return;
    // One full page of long candidates does not fit a small stack buffer, and
    // the LVGL task stack has no room to spare, so the buffer is static.
    static char buf[kImeCandPage * (kImeCandTextLen + 12) + 24];
    size_t o = 0;
    const int first = pageStart();
    const int pages = (s_list.count + kImeCandPage - 1) / kImeCandPage;
    if (pages > 1)
    {
        o += (size_t)snprintf(buf, sizeof buf, "[%d/%d] ", first / kImeCandPage + 1, pages);
    }
    for (int i = first; i < s_list.count && i < first + kImeCandPage; ++i)
    {
        const char *mark = (i == s_list.selected) ? ">" : " ";
        // Skip a candidate that does not fit whole, so no glyph is cut in half.
        const size_t need = strlen(s_list.items[i]) + 8;  // mark, number, dot, space
        if (o + need >= sizeof buf) break;
        const int n = snprintf(buf + o, sizeof buf - o, "%s%d.%s ", mark, i - first + 1,
                               s_list.items[i]);
        if (n < 0) break;
        o += (size_t)n;
    }
    lv_label_set_text(s_label, buf);
}

void ensureBar(void)
{
    if (s_bar) return;
    // lv_layer_sys so AppPages on lv_layer_top do not cover the strip.
    s_bar = lv_obj_create(lv_layer_sys());
    lv_obj_remove_style_all(s_bar);
    lv_obj_set_size(s_bar, lv_disp_get_hor_res(nullptr) - 8, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(s_bar, lv_color_hex(0x1A222A), 0);
    lv_obj_set_style_bg_opa(s_bar, LV_OPA_90, 0);
    lv_obj_set_style_pad_all(s_bar, 4, 0);
    lv_obj_set_style_radius(s_bar, 4, 0);
    lv_obj_align(s_bar, LV_ALIGN_BOTTOM_MID, 0, -4);
    lv_obj_add_flag(s_bar, LV_OBJ_FLAG_HIDDEN);

    s_label = lv_label_create(s_bar);
    lv_label_set_long_mode(s_label, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(s_label, lv_disp_get_hor_res(nullptr) - 16);
    if (imeFont()) lv_obj_set_style_text_font(s_label, imeFont(), 0);
    lv_obj_set_style_text_color(s_label, lv_color_hex(0xE8EEF4), 0);
    lv_label_set_text(s_label, "");
}

void moveSelection(int delta)
{
    if (s_list.count <= 0) return;
    s_list.selected = (s_list.selected + delta + s_list.count) % s_list.count;
    refreshLabel();
}
}  // namespace

ImeCandList *imeCandScratch(void) { return &s_scratch; }

void imeCandHide(void)
{
    s_onPick = nullptr;
    s_user = nullptr;
    // The items stay: a pick callback runs after the hide and reads its entry
    // back with imeCandItem(). The hidden flag is what makes the bar invisible,
    // and imeCandShow() overwrites the pool on the next search.
    if (s_bar) lv_obj_add_flag(s_bar, LV_OBJ_FLAG_HIDDEN);
}

bool imeCandVisible(void)
{
    return s_bar && !lv_obj_has_flag(s_bar, LV_OBJ_FLAG_HIDDEN) && s_list.count > 0;
}

void imeCandShow(const ImeCandList *list, const char *title, ImeCandPickFn onPick, void *user)
{
    (void)title;
    if (!list || list->count <= 0)
    {
        imeCandHide();
        return;
    }
    ensureBar();
    s_list = *list;
    if (s_list.count > kImeCandPool) s_list.count = kImeCandPool;
    if (s_list.selected < 0 || s_list.selected >= s_list.count) s_list.selected = 0;
    s_onPick = onPick;
    s_user = user;
    if (imeFont() && s_label) lv_obj_set_style_text_font(s_label, imeFont(), 0);
    refreshLabel();
    lv_obj_clear_flag(s_bar, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(s_bar);
}

bool imeCandHandleKey(int key)
{
    if (!imeCandVisible()) return false;

    if (key >= '1' && key <= '9')
    {
        // Digits always mean the page on screen, not the pool index.
        const int idx = pageStart() + (key - '1');
        if (idx < s_list.count && s_onPick)
        {
            ImeCandPickFn fn = s_onPick;
            void *u = s_user;
            imeCandHide();
            fn(idx, u);
        }
        return true;
    }
    if (key == ' ')
    {
        if (s_list.spacePicks) pickSelected();
        else moveSelection(1);
        return true;
    }
    if (key == LV_KEY_RIGHT || key == LV_KEY_NEXT)
    {
        moveSelection(1);
        return true;
    }
    if (key == LV_KEY_LEFT || key == LV_KEY_PREV)
    {
        moveSelection(-1);
        return true;
    }
    if (key == 0x0D || key == 0x0A)  // Enter: pick highlighted
    {
        pickSelected();
        return true;
    }
    if (key == 27)  // Esc: dismiss, keep composition
    {
        imeCandHide();
        return true;
    }
    return false;
}

int imeCandCount(void) { return s_list.count; }
int imeCandSelected(void) { return s_list.selected; }
const char *imeCandItem(int index)
{
    if (index < 0 || index >= s_list.count) return "";
    return s_list.items[index];
}
