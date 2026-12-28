// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <lvgl.h>

// SLOOP (M-VAVE FM-1) as a T-Deck Plus app: the DIGITAL engine — four
// operators, eight algorithms, SLOOP's factory sounds — played live from the
// keyboard or the on-screen piano. See firmware/tdeck-plus/sloop/README.md.
class SloopApp
{
  public:
    static void launch(void);
    static bool isOpen(void);
    static void dismiss(void);

    // Physical keyboard while the page is up (a key press, not a hold).
    static void key(uint32_t key);
    // Trackball: left/right pick a parameter, up/down change its value.
    static void steer(int dx, int dy);

  private:
    ~SloopApp();
    bool open(void);
    void close(void);

    void selectParam(int id);
    void stepParam(int delta);
    void stepPreset(int delta);
    void playNote(int note, int velocity);
    void releaseNote(int note);
    void refresh(void);

    static void audioTask(void *arg);
    static void tickCb(lv_timer_t *t);
    static void pianoDrawCb(lv_event_t *e);
    static void pianoTouchCb(lv_event_t *e);
    static void destroyAsync(void *p);

    static SloopApp *s_active;

    lv_obj_t *root_ = nullptr;
    lv_obj_t *presetLabel_ = nullptr;
    lv_obj_t *voicesLabel_ = nullptr;
    lv_obj_t *paramLabel_[11] = {};
    lv_obj_t *paramCell_[11] = {};
    lv_obj_t *valueLabel_ = nullptr;
    lv_obj_t *piano_ = nullptr;
    lv_timer_t *timer_ = nullptr;

    int preset_ = 0;
    int selected_ = 0;     // index into the page's parameter list
    int values_[11] = {};  // the UI's copy of the engine's parameters
    int heldKey_ = -1;       // note under a finger on the on-screen piano
    bool noteOn_[128] = {};  // lit by a finger on the piano
    bool kbdOn_[128] = {};   // lit by the physical keyboard (a different colour)
    // Notes from the physical keyboard: one press is one note of kKeyGateMs.
    uint8_t kbdNote_[8] = {};
    uint32_t kbdOff_[8] = {};
};
