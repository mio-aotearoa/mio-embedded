// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <lvgl.h>

// SLOOP (M-VAVE FM-1) as a T-Deck Plus app: seven of its pure-DSP engines
// (ANALOG, DIGITAL FM, PHASE, LOFI, VOICE, TRIO, NOISE), each with its factory
// sounds, played live from the keyboard or the on-screen piano. See
// firmware/tdeck-plus/sloop/README.md.
class SloopApp
{
  public:
    static void launch(void);
    static bool isOpen(void);
    static void dismiss(void);

    // Physical keyboard while the page is up. A note plays while its key is held
    // down (a key-up is reported by the raw keyboard protocol).
    static void key(uint32_t key);
    static void keyUp(uint32_t key);
    // Trackball: left/right pick a parameter, up/down change its value.
    static void steer(int dx, int dy);

  private:
    ~SloopApp();
    bool open(void);
    void close(void);

    void selectParam(int id);
    void stepParam(int delta);
    void stepPreset(int delta);
    void stepEngine(int delta);
    void playNote(int note, int velocity);
    void releaseNote(int note);
    void loadViewValues(void);
    void refresh(void);

    static void audioTask(void *arg);
    static void tickCb(lv_timer_t *t);
    static void pianoDrawCb(lv_event_t *e);
    static void pianoTouchCb(lv_event_t *e);
    static void destroyAsync(void *p);

    static SloopApp *s_active;

    lv_obj_t *root_ = nullptr;
    lv_obj_t *engineLabel_ = nullptr;
    lv_obj_t *presetLabel_ = nullptr;
    lv_obj_t *voicesLabel_ = nullptr;
    lv_obj_t *paramLabel_[16] = {};
    lv_obj_t *paramCell_[16] = {};
    lv_obj_t *valueLabel_ = nullptr;
    lv_obj_t *piano_ = nullptr;
    lv_timer_t *timer_ = nullptr;

    int engine_ = 1;       // the page's copy of the engine list index (DIGITAL)
    int preset_ = 0;
    int selected_ = 0;     // index into the page's parameter list
    int values_[16] = {};  // the UI's copy of the engine's parameters
    int heldKey_ = -1;       // note under a finger on the on-screen piano
    bool noteOn_[128] = {};  // lit by a finger on the piano
    bool kbdOn_[128] = {};   // lit by the physical keyboard (a different colour)
    // Notes from the physical keyboard, one slot per key held down. Without
    // key-up reports (an older keyboard controller) a note ends by itself after
    // kKeyGateMs instead.
    uint8_t kbdNote_[8] = {};
    uint32_t kbdOff_[8] = {};
    bool kbdReleases_ = false;  // the keyboard reports key-up: hold, do not time out
};
