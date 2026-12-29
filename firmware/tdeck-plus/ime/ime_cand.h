// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <lvgl.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Digits 1-9 reach the nine candidates of the page around the highlight.
constexpr int kImeCandPage = 9;
// Candidates held for one search; the bar pages through them with Left/Right.
// 27 × kImeCandTextLen is the RAM cost of the shared list (imeCandScratch()).
constexpr int kImeCandPool = 27;   // three pages of nine
// Bytes per candidate. A full-sentence candidate is 32 Hanzi at most (96 B).
constexpr int kImeCandTextLen = 104;

struct ImeCandList
{
    char items[kImeCandPool][kImeCandTextLen];
    int count;        // held candidates (0..kImeCandPool)
    int selected;     // 0-based highlight over the pool
    bool spacePicks;  // ZH: Space takes the highlight; JA: Space cycles
};

// The one list every IME fills: a search writes it, imeCandShow() copies it.
// A single instance keeps 4.7 KB out of each caller's stack and out of BSS.
ImeCandList *imeCandScratch(void);

void imeCandHide(void);
bool imeCandVisible(void);

// Show the candidates above the bottom of the screen. `title` is a short hint
// (pinyin / kana). Selecting calls `onPick(index, user)` with the pool index.
typedef void (*ImeCandPickFn)(int index, void *user);

void imeCandShow(const ImeCandList *list, const char *title, ImeCandPickFn onPick,
                 void *user);

// Space / digit / Left / Right / Enter / Esc while the bar is up.
// Returns true if consumed.
bool imeCandHandleKey(int key);

int imeCandCount(void);
int imeCandSelected(void);
const char *imeCandItem(int index);
