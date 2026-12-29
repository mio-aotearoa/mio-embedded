// SPDX-License-Identifier: GPL-3.0-or-later
//
// RuView on-device CSI sensing for the T-Deck Plus.
//
// Reuses RuView's edge DSP (pinned in flake.lock) through the shared
// ruview_sense bridge. WiFi must be connected; sensing stops when the page
// closes.
#include "ruview_app.h"

#include "AppPage.h"
#include "app_toast.h"
#include "ruview_sense.h"

#include <WiFi.h>

#include <lvgl.h>

#include <stdio.h>
#include <string.h>

namespace
{
constexpr uint32_t kBg = 0x101418;
}

RuViewApp *RuViewApp::s_active = nullptr;

void RuViewApp::launch(void)
{
    if (s_active) return;
    RuViewApp *app = new RuViewApp();
    s_active = app;
    if (!app->open())
    {
        s_active = nullptr;
        delete app;
    }
}

bool RuViewApp::isOpen(void) { return s_active != nullptr && s_active->root_ != nullptr; }

void RuViewApp::dismiss(void)
{
    if (!s_active) return;
    RuViewApp *app = s_active;
    s_active = nullptr;
    app->close();
    lv_async_call(destroyAsync, app);
}

void RuViewApp::destroyAsync(void *p) { delete static_cast<RuViewApp *>(p); }

RuViewApp::~RuViewApp() {}

bool RuViewApp::open(void)
{
    root_ = appPageCreateRoot(kBg);
    if (!root_) return false;

    static char title[] = "RuView CSI";
    appPageBeginSlim(title, &RuViewApp::dismiss);  // as the SLOOP page: one row, "< RuView CSI"

    const lv_coord_t w = lv_disp_get_hor_res(nullptr);
    lv_coord_t y = appPageBarCover() + 8;

    statusLabel_ = lv_label_create(root_);
    lv_obj_set_width(statusLabel_, w - 16);
    lv_obj_set_pos(statusLabel_, 8, y);
    lv_obj_set_style_text_font(statusLabel_, &lv_font_montserrat_14, LV_PART_MAIN);
    lv_obj_set_style_text_color(statusLabel_, lv_color_hex(0xC8D2DC), LV_PART_MAIN);
    lv_label_set_long_mode(statusLabel_, LV_LABEL_LONG_WRAP);

    y += 48;
    dataLabel_ = lv_label_create(root_);
    lv_obj_set_width(dataLabel_, w - 16);
    lv_obj_set_pos(dataLabel_, 8, y);
    lv_obj_set_style_text_font(dataLabel_, &lv_font_montserrat_12, LV_PART_MAIN);
    lv_obj_set_style_text_color(dataLabel_, lv_color_hex(0xC8D2DC), LV_PART_MAIN);
    lv_label_set_long_mode(dataLabel_, LV_LABEL_LONG_WRAP);

    toggleBtn_ = lv_btn_create(root_);
    lv_obj_set_size(toggleBtn_, 120, 36);
    lv_obj_set_pos(toggleBtn_, 8, y + 120);
    lv_obj_add_event_cb(toggleBtn_, [](lv_event_t *e) {
        if (s_active) s_active->toggle();
    }, LV_EVENT_CLICKED, nullptr);
    lv_obj_t *btnLabel = lv_label_create(toggleBtn_);
    lv_label_set_text(btnLabel, "Start");
    lv_obj_center(btnLabel);

    if (WiFi.status() != WL_CONNECTED)
    {
        lv_label_set_text(statusLabel_, "WiFi is not connected.\nConnect WiFi first.");
        lv_obj_add_state(toggleBtn_, LV_STATE_DISABLED);
    }
    else
    {
        lv_label_set_text(statusLabel_, "WiFi connected. Ready.");
    }

    updateStatus();

    timer_ = lv_timer_create(tickCb, 1000, nullptr);
    return true;
}

void RuViewApp::close(void)
{
    if (timer_)
    {
        lv_timer_del(timer_);
        timer_ = nullptr;
    }
    ruview_sense_stop();
    appPageEnd(&RuViewApp::dismiss);
    appPageDeleteRootAsync(root_);
    root_ = nullptr;
    statusLabel_ = nullptr;
    dataLabel_ = nullptr;
    toggleBtn_ = nullptr;
}

void RuViewApp::toggle(void)
{
    if (ruview_sense_is_running())
    {
        ruview_sense_stop();
        if (toggleBtn_)
        {
            lv_obj_t *l = lv_obj_get_child(toggleBtn_, 0);
            if (l) lv_label_set_text(l, "Start");
        }
        appToast("RuView sensing stopped", 1500);
    }
    else
    {
        if (WiFi.status() != WL_CONNECTED)
        {
            appToast("Connect WiFi first", 2000);
            return;
        }
        esp_err_t err = ruview_sense_start(1);
        if (err != ESP_OK)
        {
            char msg[64];
            snprintf(msg, sizeof msg, "Start failed: %d", (int)err);
            appToast(msg, 2000);
            return;
        }
        if (toggleBtn_)
        {
            lv_obj_t *l = lv_obj_get_child(toggleBtn_, 0);
            if (l) lv_label_set_text(l, "Stop");
        }
        appToast("RuView sensing started", 1500);
    }
    updateStatus();
}

void RuViewApp::updateStatus(void)
{
    if (!statusLabel_ || !dataLabel_) return;

    ruview_sense_status_t st;
    ruview_sense_get_status(&st);

    if (!st.running)
    {
        lv_label_set_text(dataLabel_, "Sensing is stopped.\nPress Start after WiFi connects.");
        return;
    }

    char buf[384];
    snprintf(buf, sizeof buf,
             "Running: %s\n"
             "Presence: %s\n"
             "Fall: %s\n"
             "Motion: %s\n"
             "Persons: %u\n"
             "Breathing: %.1f bpm\n"
             "Heart rate: %.1f bpm\n"
             "Motion energy: %.2f\n"
             "Presence score: %.2f\n"
             "Sample rate: %.1f Hz\n"
             "RSSI: %d dBm\n"
             "Node: %u",
             st.has_data ? "yes" : "waiting",
             st.presence ? "yes" : "no",
             st.fall ? "YES" : "no",
             st.motion ? "yes" : "no",
             (unsigned)st.persons,
             (double)st.breathing_bpm,
             (double)st.heart_rate_bpm,
             (double)st.motion_energy,
             (double)st.presence_score,
             (double)st.sample_rate_hz,
             (int)st.rssi,
             (unsigned)st.node_id);
    lv_label_set_text(dataLabel_, buf);
}

void RuViewApp::tickCb(lv_timer_t *t)
{
    (void)t;
    if (s_active) s_active->updateStatus();
}
