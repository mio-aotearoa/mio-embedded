// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <lvgl.h>

// RuView on-device CSI sensing app for the T-Deck Plus.
class RuViewApp
{
  public:
    static void launch(void);
    static bool isOpen(void);
    static void dismiss(void);

  private:
    ~RuViewApp();
    bool open(void);
    void close(void);
    void updateStatus(void);
    void toggle(void);

    static void tickCb(lv_timer_t *t);
    static void destroyAsync(void *p);

    static RuViewApp *s_active;

    lv_obj_t *root_ = nullptr;
    lv_obj_t *statusLabel_ = nullptr;
    lv_obj_t *dataLabel_ = nullptr;
    lv_obj_t *toggleBtn_ = nullptr;
    lv_timer_t *timer_ = nullptr;
};
