// SPDX-License-Identifier: GPL-3.0-or-later
//
// SLOOP as a T-Deck Plus app.
//
// The sound is SLOOP's: seven of the FM-1 firmware's pure-DSP engines pinned in
// flake.lock (analog subtractive, digital four-operator FM, phase distortion,
// lofi, formant voice, trio and noise), each with its own factory presets, run
// by firmware/tdeck-plus/sloop/sloop_engine.c and sent to the MAX98357A speaker
// through common/speaker_i2s. What this app adds is a play surface: the chosen
// engine's parameters on the page, an engine and preset picker, the physical
// keyboard as a two-octave note map, and an on-screen piano that holds a note
// for as long as a finger stays on it.
//
// The engine lives in the audio task alone; the UI posts events to it, so no
// parameter write ever lands in the middle of a block.
#include "sloop_app.h"

#include "AppPage.h"
#include "app_toast.h"
#include "sloop_engine.h"
#include "speaker_i2s.h"

#include <lvgl.h>

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <stdio.h>
#include <string.h>

namespace
{
constexpr uint32_t kBg = 0x101418;
constexpr uint32_t kCell = 0x1B2430;
constexpr uint32_t kCellSel = 0x2E6B9E;
constexpr uint32_t kText = 0xC8D2DC;
constexpr uint32_t kDim = 0x708090;

// Without key-up reports an older keyboard controller sends only the press, so a
// note from the physical keyboard sounds for this long. A raw controller reports
// the release and the note ends then.
constexpr uint32_t kKeyGateMs = 700;

// The piano shows C4 to E6: the whole range of the physical keyboard, so every
// key press has a key of its own to light.
constexpr int kPianoBase = 60;    // C4, the lowest note of the keyboard map
constexpr int kPianoSemis = 29;   // C4 to E6
constexpr int kPianoWhites = 17;  // white keys in that range (see semiOfWhite)

// The page shows at most twelve parameters: eight engine descriptors plus the
// four envelope times.
constexpr int kMaxParams = 12;
constexpr int kParamCols = 4;

// Colours of a lit key: a finger on the piano is blue, the keyboard is amber.
constexpr uint32_t kWhiteIdle = 0xE8EDF2, kWhiteTouch = 0x54B4E8, kWhiteKbd = 0xF0B040;
constexpr uint32_t kBlackIdle = 0x14191F, kBlackTouch = 0x2E6B9E, kBlackKbd = 0xA05A10;

// Event ring from the UI to the audio task.
enum : uint8_t { EV_NOTE_ON, EV_NOTE_OFF, EV_ALL_OFF, EV_PRESET, EV_PARAM, EV_ENGINE };
struct Event
{
    uint8_t type;
    uint8_t a;
    int16_t b;
};
constexpr int kRing = 32;
Event s_ring[kRing];  // the indices below publish the writes, never the other way round
volatile uint8_t s_head = 0;
volatile uint8_t s_tail = 0;
volatile bool s_stop = false;
volatile uint8_t s_voices = 0;
TaskHandle_t s_task = nullptr;

bool post(uint8_t type, int a, int b)
{
    const uint8_t h = s_head;
    const uint8_t next = (uint8_t)((h + 1) % kRing);
    if (next == s_tail) return false;  // full: drop it rather than block the UI
    Event e = {type, (uint8_t)a, (int16_t)b};
    s_ring[h] = e;
    __sync_synchronize();  // the slot is written before the reader can see the index
    s_head = next;
    return true;
}

bool take(Event *out)
{
    const uint8_t t = s_tail;
    if (t == s_head) return false;
    *out = s_ring[t];
    __sync_synchronize();
    s_tail = (uint8_t)((t + 1) % kRing);
    return true;
}

// The physical keyboard: two rows, like a tracker. Each entry is a note above
// C4 for the lower row and C5 for the upper one.
struct KeyNote
{
    char key;
    int semitone;
};
constexpr KeyNote kKeys[] = {
    {'z', 0},  {'s', 1},  {'x', 2},  {'d', 3},  {'c', 4},  {'v', 5},  {'g', 6},  {'b', 7},
    {'h', 8},  {'n', 9},  {'j', 10}, {'m', 11}, {'$', 12}, {',', 12}, {'l', 13}, {'.', 14},
    {';', 15}, {'/', 16}, {'\r', 13}, {'\b', 14}, {'q', 12}, {'2', 13}, {'w', 14},
    {'3', 15}, {'e', 16}, {'r', 17}, {'5', 18},
    {'t', 19}, {'6', 20}, {'y', 21}, {'7', 22}, {'u', 23}, {'i', 24}, {'9', 25}, {'o', 26},
    {'0', 27}, {'p', 28},
};

// Piano geometry: white keys in a semitone offset from C, and whether a
// semitone is a black key.
int semiOfWhite(int w)
{
    static const uint8_t t[7] = {0, 2, 4, 5, 7, 9, 11};
    return (w / 7) * 12 + t[w % 7];
}

int whiteOfSemitone(int semi)
{
    static const uint8_t t[12] = {0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6};
    return t[semi % 12] + (semi / 12) * 7;
}

bool isBlackSemitone(int semi)
{
    static const uint8_t t[12] = {0, 1, 0, 1, 0, 0, 1, 0, 1, 0, 1, 0};
    return t[semi % 12] != 0;
}

// A key of the map, one semitone higher with Shift held: the driver sends an
// upper-case letter while Shift is down (and a symbol for a shifted digit, which
// the map does not take).
int noteForKey(uint32_t key)
{
    if (key == '\n') key = '\r';  // Enter arrives as either code
    char c = (char)(key & 0x7F);
    const int sharp = (c >= 'A' && c <= 'Z') ? 1 : 0;
    if (sharp) c = (char)(c - 'A' + 'a');
    for (const KeyNote &k : kKeys)
        if (k.key == c) return 60 + k.semitone + sharp;
    return -1;
}

// A small square button with a one-character label, at x, y.
lv_obj_t *smallButton(lv_obj_t *parent, const char *text, lv_coord_t x, lv_coord_t y, lv_coord_t w, lv_coord_t h,
                      lv_event_cb_t cb, void *user)
{
    lv_obj_t *btn = lv_btn_create(parent);
    lv_obj_set_size(btn, w, h);
    lv_obj_set_pos(btn, x, y);
    lv_obj_set_style_bg_color(btn, lv_color_hex(kCell), LV_PART_MAIN);
    lv_obj_set_style_radius(btn, 3, LV_PART_MAIN);
    lv_obj_set_style_pad_all(btn, 0, LV_PART_MAIN);
    lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, user);
    lv_obj_t *l = lv_label_create(btn);
    lv_label_set_text(l, text);
    lv_obj_set_style_text_font(l, &lv_font_montserrat_14, LV_PART_MAIN);
    lv_obj_center(l);
    return btn;
}
}  // namespace

SloopApp *SloopApp::s_active = nullptr;

void SloopApp::launch(void)
{
    if (s_active) return;
    SloopApp *app = new SloopApp();
    s_active = app;
    if (!app->open())
    {
        s_active = nullptr;
        delete app;
    }
}

bool SloopApp::isOpen(void) { return s_active != nullptr && s_active->root_ != nullptr; }

void SloopApp::dismiss(void)
{
    if (!s_active) return;
    SloopApp *app = s_active;
    s_active = nullptr;
    app->close();
    lv_async_call(destroyAsync, app);
}

void SloopApp::destroyAsync(void *p) { delete static_cast<SloopApp *>(p); }

SloopApp::~SloopApp() {}

// ------------------------------------------------------------------- engine ---
void SloopApp::audioTask(void *arg)
{
    (void)arg;
    int16_t block[SLOOP_BLOCK];
    Event e;
    for (;;)
    {
        if (s_stop) break;
        while (take(&e))
        {
            switch (e.type)
            {
            case EV_NOTE_ON: sloop_engine_note_on(e.a, e.b); break;
            case EV_NOTE_OFF: sloop_engine_note_off(e.a); break;
            case EV_ALL_OFF: sloop_engine_all_off(); break;
            case EV_PRESET: sloop_engine_load_preset(e.a); break;
            case EV_PARAM: sloop_engine_set_param(e.a, e.b); break;
            case EV_ENGINE: sloop_engine_select(e.a); break;
            default: break;
            }
        }
        sloop_engine_render(block, SLOOP_BLOCK);
        speaker::write(block, SLOOP_BLOCK);  // blocks while the DMA has room: the pace of the task
        s_voices = (uint8_t)sloop_engine_active_voices();
    }
    sloop_engine_all_off();
    speaker::end();
    s_task = nullptr;
    vTaskDelete(nullptr);
}

// ---------------------------------------------------------------------- page ---
bool SloopApp::open(void)
{
    sloop_engine_init();
    sloop_engine_load_preset(preset_);
    engine_ = sloop_engine_current();
    loadViewValues();

    s_head = s_tail = 0;
    s_stop = false;
    s_voices = 0;
    if (!speaker::begin(SLOOP_RATE))
    {
        appToast("Speaker did not start", 2000);
    }
    if (xTaskCreatePinnedToCore(audioTask, "sloop_fm", 4096, nullptr, 3, &s_task, 1) != pdPASS)
    {
        speaker::end();
        appToast("No task for the synth", 2000);
        return false;
    }

    root_ = appPageCreateRoot(kBg);
    if (!root_)
    {
        s_stop = true;
        return false;
    }
    // A one-row bar ("‹ SLOOP FM" beside the clock): the page has no second title
    // row over it, so the whole page height belongs to the sound and the piano.
    static char title[] = "SLOOP FM";
    appPageBeginSlim(title, &SloopApp::dismiss);

    const lv_coord_t w = lv_disp_get_hor_res(nullptr);
    lv_coord_t y = appPageBarCover() + 2;

    // Engine and preset pickers on one 18-px row, then the voices in use:
    // [<] ENGINE [>]  [<] PRESET [>]  n voices.
    smallButton(root_, "<", 4, y, 18, 16,
                [](lv_event_t *) { if (s_active) s_active->stepEngine(-1); }, nullptr);
    engineLabel_ = lv_label_create(root_);
    lv_obj_set_pos(engineLabel_, 26, y + 2);
    lv_obj_set_width(engineLabel_, 60);
    lv_label_set_long_mode(engineLabel_, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_font(engineLabel_, &lv_font_montserrat_12, LV_PART_MAIN);
    lv_obj_set_style_text_color(engineLabel_, lv_color_hex(kText), LV_PART_MAIN);
    smallButton(root_, ">", 90, y, 18, 16,
                [](lv_event_t *) { if (s_active) s_active->stepEngine(1); }, nullptr);

    smallButton(root_, "<", 112, y, 18, 16,
                [](lv_event_t *) { if (s_active) s_active->stepPreset(-1); }, nullptr);
    presetLabel_ = lv_label_create(root_);
    lv_obj_set_pos(presetLabel_, 134, y + 2);
    lv_obj_set_width(presetLabel_, 96);
    lv_label_set_long_mode(presetLabel_, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_font(presetLabel_, &lv_font_montserrat_12, LV_PART_MAIN);
    lv_obj_set_style_text_color(presetLabel_, lv_color_hex(kDim), LV_PART_MAIN);
    smallButton(root_, ">", w - 22, y, 18, 16,
                [](lv_event_t *) { if (s_active) s_active->stepPreset(1); }, nullptr);

    voicesLabel_ = lv_label_create(root_);
    lv_obj_set_pos(voicesLabel_, 236, y + 2);
    lv_obj_set_width(voicesLabel_, 58);
    lv_label_set_long_mode(voicesLabel_, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_font(voicesLabel_, &lv_font_montserrat_12, LV_PART_MAIN);
    lv_obj_set_style_text_color(voicesLabel_, lv_color_hex(kDim), LV_PART_MAIN);

    y += 22;
    // Up to twelve parameters: three rows of four cells.
    const lv_coord_t cellW = (w - 12) / kParamCols;
    const lv_coord_t cellH = 19;
    for (int i = 0; i < kMaxParams; i++)
    {
        const int col = i % kParamCols;
        const int row = i / kParamCols;
        lv_obj_t *cell = lv_obj_create(root_);
        lv_obj_remove_style_all(cell);
        lv_obj_set_size(cell, cellW - 3, cellH);
        lv_obj_set_pos(cell, 6 + col * cellW, y + row * (cellH + 2));
        lv_obj_set_style_bg_color(cell, lv_color_hex(kCell), LV_PART_MAIN);
        lv_obj_set_style_bg_opa(cell, LV_OPA_COVER, LV_PART_MAIN);
        lv_obj_set_style_radius(cell, 3, LV_PART_MAIN);
        lv_obj_add_flag(cell, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(cell,
                            [](lv_event_t *e) {
                                if (!s_active) return;
                                const int id = (int)(intptr_t)lv_event_get_user_data(e);
                                s_active->selectParam(id);
                            },
                            LV_EVENT_CLICKED, (void *)(intptr_t)i);
        lv_obj_t *l = lv_label_create(cell);
        lv_label_set_text(l, "");
        lv_obj_set_style_text_font(l, &lv_font_montserrat_12, LV_PART_MAIN);
        lv_obj_set_style_text_color(l, lv_color_hex(kText), LV_PART_MAIN);
        lv_obj_center(l);
        paramCell_[i] = cell;
        paramLabel_[i] = l;
    }

    y += 3 * (cellH + 2) + 2;
    // The selected value, with large step buttons either side.
    valueLabel_ = lv_label_create(root_);
    lv_obj_set_style_text_font(valueLabel_, &lv_font_montserrat_28, LV_PART_MAIN);
    lv_obj_set_style_text_color(valueLabel_, lv_color_hex(kText), LV_PART_MAIN);
    lv_obj_align(valueLabel_, LV_ALIGN_TOP_MID, 0, y);

    smallButton(root_, "-", 6, y, 46, 24,
                [](lv_event_t *) { if (s_active) s_active->stepParam(-1); }, nullptr);
    smallButton(root_, "+", w - 52, y, 46, 24,
                [](lv_event_t *) { if (s_active) s_active->stepParam(1); }, nullptr);

    y += 30;
    // The on-screen piano: C4 to E6, the range of the keyboard map. y is in the
    // root's own coordinates, and appPageContentH() is the root's height, so what
    // is left below the piano is that height minus y.
    piano_ = lv_obj_create(root_);
    lv_obj_remove_style_all(piano_);
    const lv_coord_t pianoH = appPageContentH() - y - 4;
    lv_obj_set_size(piano_, w - 8, pianoH > 40 ? pianoH : 40);
    lv_obj_set_pos(piano_, 4, y);
    lv_obj_add_flag(piano_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(piano_, pianoDrawCb, LV_EVENT_DRAW_MAIN, nullptr);
    lv_obj_add_event_cb(piano_, pianoTouchCb, LV_EVENT_PRESSED, nullptr);
    lv_obj_add_event_cb(piano_, pianoTouchCb, LV_EVENT_RELEASED, nullptr);
    lv_obj_add_event_cb(piano_, pianoTouchCb, LV_EVENT_PRESS_LOST, nullptr);

    refresh();
    timer_ = lv_timer_create(tickCb, 120, nullptr);
    return true;
}

void SloopApp::close(void)
{
    if (timer_)
    {
        lv_timer_del(timer_);
        timer_ = nullptr;
    }
    s_stop = true;
    for (int i = 0; i < 100 && s_task; i++) vTaskDelay(pdMS_TO_TICKS(10));  // let the task stop the speaker
    speaker::end();                                                        // in case it never got there
    appPageEnd(&SloopApp::dismiss);
    appPageDeleteRootAsync(root_);
    root_ = nullptr;
    engineLabel_ = presetLabel_ = voicesLabel_ = valueLabel_ = piano_ = nullptr;
    memset(paramCell_, 0, sizeof paramCell_);
    memset(paramLabel_, 0, sizeof paramLabel_);
}

void SloopApp::loadViewValues(void)
{
    const int n = sloop_engine_param_count_at(engine_);
    for (int i = 0; i < n && i < kMaxParams; i++) values_[i] = sloop_engine_preset_value_at(engine_, preset_, i);
    for (int i = n; i < kMaxParams; i++) values_[i] = 0;
    selected_ = 0;
}

void SloopApp::selectParam(int id)
{
    if (id < 0 || id >= sloop_engine_param_count_at(engine_)) return;
    selected_ = id;
    refresh();
}

void SloopApp::stepParam(int delta)
{
    const int count = sloop_engine_param_count_at(engine_);
    if (selected_ < 0 || selected_ >= count) return;
    int v = values_[selected_] + delta;
    const int max = sloop_engine_param_max_at(engine_, selected_);
    if (v > max) v = max;
    if (v < 0) v = 0;
    if (v == values_[selected_]) return;
    values_[selected_] = v;
    post(EV_PARAM, selected_, v);
    refresh();
}

void SloopApp::stepPreset(int delta)
{
    const int n = sloop_engine_preset_count_at(engine_);
    if (n <= 0) return;
    preset_ = (preset_ + delta) % n;
    if (preset_ < 0) preset_ += n;
    post(EV_ALL_OFF, 0, 0);
    post(EV_PRESET, preset_, 0);
    loadViewValues();
    refresh();
}

void SloopApp::stepEngine(int delta)
{
    const int n = sloop_engine_count();
    if (n <= 0) return;
    engine_ = (engine_ + delta) % n;
    if (engine_ < 0) engine_ += n;
    preset_ = 0;
    post(EV_ENGINE, engine_, 0);  // the audio task switches the part, then the UI shows it
    loadViewValues();
    refresh();
}

void SloopApp::playNote(int note, int velocity)
{
    if (note < 0 || note > 127) return;
    post(EV_NOTE_ON, note, velocity);
}

void SloopApp::releaseNote(int note)
{
    if (note < 0 || note > 127) return;
    post(EV_NOTE_OFF, note, 0);
}

void SloopApp::refresh(void)
{
    if (!root_) return;
    const int count = sloop_engine_param_count_at(engine_);
    if (selected_ >= count) selected_ = count > 0 ? count - 1 : 0;
    char buf[48];

    lv_label_set_text(engineLabel_, sloop_engine_name(engine_));
    lv_label_set_text(presetLabel_, sloop_engine_preset_name_at(engine_, preset_));

    for (int i = 0; i < kMaxParams; i++)
    {
        if (i < count)
        {
            snprintf(buf, sizeof buf, "%s %d", sloop_engine_param_label_at(engine_, i), values_[i]);
            lv_label_set_text(paramLabel_[i], buf);
            lv_obj_set_style_bg_color(paramCell_[i], lv_color_hex(i == selected_ ? kCellSel : kCell), LV_PART_MAIN);
            lv_obj_set_style_bg_opa(paramCell_[i], LV_OPA_COVER, LV_PART_MAIN);
        }
        else
        {
            lv_label_set_text(paramLabel_[i], "");
            lv_obj_set_style_bg_opa(paramCell_[i], LV_OPA_TRANSP, LV_PART_MAIN);
        }
    }

    if (count > 0)
    {
        snprintf(buf, sizeof buf, "%s  %d", sloop_engine_param_label_at(engine_, selected_), values_[selected_]);
        // The label keeps the TOP_MID alignment it was given in open(): LVGL moves
        // it to the same y again when the text changes its width. Do not re-align
        // from lv_obj_get_y(): before the first layout pass that reads 0, and the
        // value would jump up over the preset name.
        lv_label_set_text(valueLabel_, buf);
    }
    lv_obj_invalidate(piano_);
}

void SloopApp::tickCb(lv_timer_t *t)
{
    (void)t;
    if (!s_active) return;
    SloopApp *app = s_active;
    const uint32_t now = lv_tick_get();
    // Keyboard notes end by themselves: one press, one note.
    for (int i = 0; i < 8; i++)
    {
        if (!app->kbdNote_[i]) continue;
        if ((int32_t)(now - app->kbdOff_[i]) < 0) continue;
        const uint8_t note = app->kbdNote_[i];
        app->releaseNote(note);
        app->kbdNote_[i] = 0;
        // The key stays lit while another press of the same note is still on.
        bool still = false;
        for (int j = 0; j < 8; j++)
            if (app->kbdNote_[j] == note) still = true;
        if (!still) app->kbdOn_[note] = false;
    }
    if (app->voicesLabel_)
    {
        char buf[16];
        snprintf(buf, sizeof buf, "%d voice%s", (int)s_voices, s_voices == 1 ? "" : "s");
        lv_label_set_text(app->voicesLabel_, buf);
    }
    lv_obj_invalidate(app->piano_);
}

// ------------------------------------------------------------- page input ---
void SloopApp::key(uint32_t k)
{
    if (!s_active) return;
    SloopApp *app = s_active;
    // Backspace is a piano key now (it sits at the end of the lower row); Esc
    // and the status bar close the page.
    if (k == 27 || k == LV_KEY_ESC)
    {
        dismiss();
        return;
    }
    if (k == ' ')
    {
        for (int i = 0; i < 8; i++)
        {
            if (app->kbdNote_[i]) app->releaseNote(app->kbdNote_[i]);
            app->kbdNote_[i] = 0;
        }
        memset(app->kbdOn_, 0, sizeof app->kbdOn_);
        post(EV_ALL_OFF, 0, 0);
        return;
    }
    if (k == LV_KEY_NEXT || k == ']')
    {
        app->stepPreset(1);
        return;
    }
    if (k == LV_KEY_PREV || k == '[')
    {
        app->stepPreset(-1);
        return;
    }
    const int note = noteForKey(k);
    if (note < 0) return;
    app->playNote(note, 100);
    app->kbdOn_[note] = true;  // light the piano key in the keyboard colour
    // A key going up is reported while the keyboard speaks the raw protocol; then
    // the note holds until it. Until the first release arrives (and always on an
    // older controller, which sends only characters) a press is one note of
    // kKeyGateMs.
    // Enter (right of $) and Backspace (right of L) are the keyboard's action
    // keys: on some controllers they do not report their release, so a note
    // would hold for ever. They always take the fixed gate.
    const bool gateOnly = k == '\r' || k == '\n' || k == '\b';
    const uint32_t until = (app->kbdReleases_ && !gateOnly) ? 0x7FFFFFFFu : lv_tick_get() + kKeyGateMs;
    for (int i = 0; i < 8; i++)
    {
        if (app->kbdNote_[i] != note) continue;
        app->kbdOff_[i] = until;
        return;
    }
    for (int i = 0; i < 8; i++)
    {
        if (app->kbdNote_[i]) continue;
        app->kbdNote_[i] = note;
        app->kbdOff_[i] = until;
        return;
    }
    // Nine keys held at once: end the first press, so no note of it is left on.
    app->releaseNote(app->kbdNote_[0]);
    app->kbdOn_[app->kbdNote_[0]] = false;
    app->kbdNote_[0] = note;
    app->kbdOff_[0] = until;
}

// The key came up: end its note now, instead of at the end of its gate.
void SloopApp::keyUp(uint32_t k)
{
    if (!s_active) return;
    SloopApp *app = s_active;
    const int note = noteForKey(k);
    if (note < 0) return;
    app->kbdReleases_ = true;
    int slot = -1;  // one press of this note ends; two keys may map to one note
    for (int i = 0; i < 8; i++)
        if (app->kbdNote_[i] == note) slot = i;
    if (slot < 0) return;  // its gate already ended it
    app->kbdNote_[slot] = 0;
    for (int i = 0; i < 8; i++)
        if (app->kbdNote_[i] == note) return;  // another key still holds it
    app->releaseNote(note);
    app->kbdOn_[note] = false;
}

void SloopApp::steer(int dx, int dy)
{
    if (!s_active) return;
    const int count = sloop_engine_param_count_at(s_active->engine_);
    if (dx && count > 0)
        s_active->selectParam((s_active->selected_ + (dx > 0 ? 1 : -1) + count) % count);
    if (dy) s_active->stepParam(dy > 0 ? 1 : -1);
}

// The on-screen piano: every white key of the range, with the black keys drawn
// on top of the upper part.
namespace
{
int noteAt(const lv_area_t &a, const lv_point_t &p)
{
    if (p.x < a.x1 || p.x > a.x2 || p.y < a.y1 || p.y > a.y2) return -1;
    const int kw = (a.x2 - a.x1 + 1) / kPianoWhites;
    const int h = a.y2 - a.y1 + 1;
    if (p.y - a.y1 < (h * 3) / 5)  // black keys cover the upper part only
    {
        for (int semi = 1; semi < kPianoSemis; semi++)
        {
            if (!isBlackSemitone(semi)) continue;
            const int x = a.x1 + whiteOfSemitone(semi + 1) * kw - kw / 3;
            if (p.x >= x && p.x < x + (2 * kw) / 3) return kPianoBase + semi;
        }
    }
    const int wi = (p.x - a.x1) / kw;
    if (wi < 0 || wi >= kPianoWhites) return -1;
    return kPianoBase + semiOfWhite(wi);
}
}  // namespace

void SloopApp::pianoDrawCb(lv_event_t *e)
{
    lv_obj_t *obj = lv_event_get_target(e);
    lv_draw_ctx_t *ctx = lv_event_get_draw_ctx(e);
    lv_area_t a;
    lv_obj_get_coords(obj, &a);

    SloopApp *app = s_active;
    const int kw = (a.x2 - a.x1 + 1) / kPianoWhites;
    const int h = a.y2 - a.y1 + 1;

    lv_draw_rect_dsc_t dsc;
    lv_draw_rect_dsc_init(&dsc);
    dsc.bg_opa = LV_OPA_COVER;
    dsc.border_width = 1;
    dsc.border_color = lv_color_hex(0x1A2028);
    dsc.border_opa = LV_OPA_COVER;

    // White keys: blue under a finger, amber from the keyboard.
    dsc.radius = 2;
    for (int i = 0; i < kPianoWhites; i++)
    {
        const int note = kPianoBase + semiOfWhite(i);
        uint32_t col = kWhiteIdle;
        if (app && app->noteOn_[note])
            col = kWhiteTouch;
        else if (app && app->kbdOn_[note])
            col = kWhiteKbd;
        lv_draw_rect_dsc_t d = dsc;
        d.bg_color = lv_color_hex(col);
        lv_area_t k;
        k.x1 = a.x1 + i * kw;
        k.y1 = a.y1;
        k.x2 = (i == kPianoWhites - 1 ? a.x2 : a.x1 + (i + 1) * kw - 1);
        k.y2 = a.y2;
        lv_draw_rect(ctx, &d, &k);
    }
    // Black keys.
    dsc.radius = 1;
    for (int semi = 1; semi < kPianoSemis; semi++)
    {
        if (!isBlackSemitone(semi)) continue;
        const int note = kPianoBase + semi;
        uint32_t col = kBlackIdle;
        if (app && app->noteOn_[note])
            col = kBlackTouch;
        else if (app && app->kbdOn_[note])
            col = kBlackKbd;
        lv_draw_rect_dsc_t d = dsc;
        d.bg_color = lv_color_hex(col);
        lv_area_t b;
        b.x1 = a.x1 + whiteOfSemitone(semi + 1) * kw - kw / 3;
        b.y1 = a.y1;
        b.x2 = b.x1 + (2 * kw) / 3 - 1;
        b.y2 = a.y1 + (h * 3) / 5 - 1;
        lv_draw_rect(ctx, &d, &b);
    }
}

void SloopApp::pianoTouchCb(lv_event_t *e)
{
    SloopApp *app = s_active;
    if (!app) return;
    lv_obj_t *obj = lv_event_get_target(e);
    const lv_event_code_t code = lv_event_get_code(e);
    lv_area_t a;
    lv_obj_get_coords(obj, &a);

    if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST)
    {
        if (app->heldKey_ >= 0)
        {
            app->releaseNote(app->heldKey_);
            app->noteOn_[app->heldKey_] = false;
            app->heldKey_ = -1;
            lv_obj_invalidate(obj);
        }
        return;
    }

    lv_point_t p;
    lv_indev_t *indev = lv_indev_get_act();
    if (!indev) return;
    lv_indev_get_point(indev, &p);
    const int note = noteAt(a, p);
    if (note < 0) return;
    if (app->heldKey_ == note) return;
    if (app->heldKey_ >= 0)
    {
        app->releaseNote(app->heldKey_);
        app->noteOn_[app->heldKey_] = false;
    }
    app->heldKey_ = note;
    app->noteOn_[note] = true;
    app->playNote(note, 100);
    lv_obj_invalidate(obj);
}
