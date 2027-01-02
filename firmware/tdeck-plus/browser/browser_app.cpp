// SPDX-License-Identifier: GPL-3.0-or-later
//
// Web browser page for the T-Deck Plus (Apps → Browser).
//
// HTML/CSS come from the pinned TactileBrowser core (third_party/TactileBrowser,
// Lexbor inside). That core talks to the platform only through RenderInterface
// function pointers, so it needs no LVGL 9 port: this file supplies an LVGL 8.3
// renderer, an HTTP(S) fetcher and the page chrome. Inline scripts run on Duktape
// (js_engine.cpp) before layout. wadamesh's Web/Reader tile stays on the upstream
// text-extraction path; Lexbor lives only behind this drawer app.
#include "browser_app.h"

#include "AppPage.h"
#include "app_toast.h"
#include "cpu_boost.h"
#include "http_download.h"
#include "http_fetch.h"
#include "lexbor_enc_tables.h"
#include "i18n.h"
#include "psram_alloc.h"
#include "task_spawn.h"
#include "url_util.h"   // bare host -> https://
#include "ime_mode.h"
#include "tactilebrowser_core.h"
#include "web_enhance.h"
#include "js_engine.h"

#include <Arduino.h>
#include <SD.h>
#include <WiFi.h>
#include <lvgl.h>

#include <lexbor/core/lexbor.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace
{
// Lexbor default malloc is internal-only; DOM needs PSRAM (see psram_alloc).
void lexborUsePsram()
{
    static bool done = false;
    if (!done)
    {
        done = lexbor_memory_setup(psramPreferAlloc, psramPreferRealloc, psramPreferCalloc,
                                   psramPreferFree) == LXB_STATUS_OK;
    }
}

constexpr uint32_t kBg = 0x101418;
// Stream HTML directly into PSRAM: real pages routinely have >16 KB of <head>
// markup before <body> starts.
constexpr size_t kMaxHtml = 128 * 1024;

struct FetchState
{
    volatile bool running;
    volatile bool done;
    volatile bool ok;
    volatile uint32_t gen;  // bumped on close/new fetch so stale results are dropped
    char reqUrl[1536];
    char url[1536];  // final URL after redirects (same budget as http_download)
    char *body;
    size_t len;
    char *scripted;
    size_t scriptedLen;
    char err[96];
};

FetchState s_fetch = {};
TaskHandle_t s_fetchTask = nullptr;
StaticTaskMem s_fetchMem{};
char s_currentUrl[1536] = {};  // last rendered URL, for resolving relative links

void clearFetchResult()
{
    psramPreferFree(s_fetch.scripted);
    psramPreferFree(s_fetch.body);
    s_fetch.scripted = nullptr;
    s_fetch.scriptedLen = 0;
    s_fetch.body = nullptr;
    s_fetch.len = 0;
    s_fetch.ok = false;
}

// Optional embed path (browserRenderInto): when a host page owns the chrome,
// link taps go there instead of to BrowserApp.
void (*s_into_link_cb)(const char*) = nullptr;

// Why the last browserRenderInto() call fell back ("ok" on success).
const char* s_render_error = "ok";

// ---- renderer -------------------------------------------------------------

bool rInit(Renderer *) { return true; }
void rCleanup(Renderer *) {}

// Web pages assume a light canvas. Near-black ink on our dark chrome looked like
// a blank black screen when CSS set color without a background.
constexpr uint32_t kWebInk = 0x1A1A1A;
constexpr uint32_t kWebPaper = 0xFFFFFF;

static uint32_t colorLuma(uint32_t c)
{
    const uint32_t r = (c >> 16) & 0xff, g = (c >> 8) & 0xff, b = c & 0xff;
    return (r * 30 + g * 59 + b * 11) / 100;
}

void *rCreateLabel(Renderer *r, const char *text, int x, int y)
{
    if (!r || !r->platform_data) return nullptr;
    lv_obj_t *parent = (lv_obj_t *)r->platform_data;
    lv_obj_t *label = lv_label_create(parent);
    lv_label_set_text(label, text ? text : "");
    lv_obj_set_pos(label, x, y);
    const lv_coord_t pw = lv_obj_get_content_width(parent);
    const lv_coord_t avail = pw > x ? (pw - x) : (lv_disp_get_hor_res(nullptr) - 12);
    lv_obj_set_width(label, avail > 24 ? avail : 24);
    lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_color(label, lv_color_hex(kWebInk), LV_PART_MAIN);
    lv_obj_clear_flag(label, LV_OBJ_FLAG_SCROLLABLE);
    return label;
}

void *rCreateButton(Renderer *r, const char *text, int x, int y)
{
    if (!r || !r->platform_data) return nullptr;
    lv_obj_t *btn = lv_btn_create((lv_obj_t *)r->platform_data);
    lv_obj_set_pos(btn, x, y);
    lv_obj_set_size(btn, 90, 32);
    lv_obj_t *label = lv_label_create(btn);
    lv_label_set_text(label, text ? text : "");
    lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(label, lv_pct(100));
    lv_obj_center(label);
    return btn;
}

void *textWidget(Renderer *r, const char *value, const char *placeholder, int x,
                 int y, int width, int height, bool multiline)
{
    if (!r || !r->platform_data) return nullptr;
    lv_obj_t *ta = lv_textarea_create((lv_obj_t *)r->platform_data);
    lv_obj_set_pos(ta, x, y);
    lv_obj_set_size(ta, width > 0 ? width : 240, height > 0 ? height : (multiline ? 90 : 34));
    lv_textarea_set_one_line(ta, !multiline);
    lv_textarea_set_text(ta, value ? value : "");
    if (placeholder && placeholder[0]) lv_textarea_set_placeholder_text(ta, placeholder);
    return ta;
}

void *rCreateTextInput(Renderer *r, const char *value, const char *placeholder,
                       int x, int y, int width, int height)
{
    return textWidget(r, value, placeholder, x, y, width, height, false);
}

void *rCreateTextArea(Renderer *r, const char *value, int x, int y, int width, int height)
{
    return textWidget(r, value, nullptr, x, y, width, height, true);
}

void *rCreateContainer(Renderer *r, int x, int y, int width, int height)
{
    if (!r || !r->platform_data) return nullptr;
    lv_obj_t *box = lv_obj_create((lv_obj_t *)r->platform_data);
    lv_obj_set_pos(box, x, y);
    lv_obj_set_size(box, width > 0 ? width : lv_pct(100), height > 0 ? height : LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(box, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_border_width(box, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(box, 0, LV_PART_MAIN);
    lv_obj_clear_flag(box, LV_OBJ_FLAG_SCROLLABLE);
    return box;
}

void rSetTextColor(Renderer *, void *widget, uint32_t color)
{
    if (!widget) return;
    // Engine default is white; treat that as "unset" and use readable ink on paper.
    if (color == 0xFFFFFFu || color == 0xFFFFFEu) color = kWebInk;
    lv_obj_set_style_text_color((lv_obj_t *)widget, lv_color_hex(color), LV_PART_MAIN);
}

void rSetBgColor(Renderer *, void *widget, uint32_t color)
{
    if (!widget) return;
    // Pure black full-bleed fills hide the page on a dark device; keep paper.
    if (colorLuma(color) < 8) color = kWebPaper;
    lv_obj_set_style_bg_color((lv_obj_t *)widget, lv_color_hex(color), LV_PART_MAIN);
    lv_obj_set_style_bg_opa((lv_obj_t *)widget, LV_OPA_COVER, LV_PART_MAIN);
}

void rSetBgGradient(Renderer *, void *widget, const LinearGradientFill *g)
{
    if (!widget || !g || g->stop_count == 0) return;
    lv_obj_t *obj = (lv_obj_t *)widget;
    lv_obj_set_style_bg_color(obj, lv_color_hex(g->stops[0].color), LV_PART_MAIN);
    lv_obj_set_style_bg_grad_color(obj, lv_color_hex(g->stops[g->stop_count - 1].color),
                                   LV_PART_MAIN);
    lv_obj_set_style_bg_grad_dir(obj, LV_GRAD_DIR_VER, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, LV_PART_MAIN);
}

void rSetTextAlign(Renderer *, void *widget, int align)
{
    if (!widget) return;
    lv_text_align_t a = LV_TEXT_ALIGN_LEFT;
    if (align == 1) a = LV_TEXT_ALIGN_CENTER;
    else if (align == 2) a = LV_TEXT_ALIGN_RIGHT;
    lv_obj_set_style_text_align((lv_obj_t *)widget, a, LV_PART_MAIN);
}

void rClearContainer(Renderer *, void *container)
{
    if (container) lv_obj_clean((lv_obj_t *)container);
}

int rGetHeight(Renderer *, void *widget)
{
    if (!widget) return 0;
    lv_obj_update_layout((lv_obj_t *)widget);
    return (int)lv_obj_get_height((lv_obj_t *)widget);
}

void rSetTextStyle(Renderer *, void *widget, int font_size, bool bold)
{
    if (!widget) return;
    lv_obj_set_style_text_font((lv_obj_t *)widget, readerWebFont(font_size, bold),
                               LV_PART_MAIN);
}

void rRegisterLink(Renderer *, void *widget, const char *url)
{
    if (!widget || !url) return;
    char *copy = (char *)psramPreferAlloc(strlen(url) + 1);
    if (!copy) return;
    strcpy(copy, url);
    lv_obj_set_style_text_decor((lv_obj_t *)widget, LV_TEXT_DECOR_UNDERLINE, LV_PART_MAIN);
    lv_obj_add_flag((lv_obj_t *)widget, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb((lv_obj_t *)widget, BrowserApp::linkCb, LV_EVENT_CLICKED, copy);
    lv_obj_add_event_cb((lv_obj_t *)widget, BrowserApp::linkDelCb, LV_EVENT_DELETE, copy);
}

RenderInterface s_iface = {
    rInit, rCleanup, rCreateLabel, rCreateButton, rCreateTextInput, rCreateTextArea,
    rRegisterLink, rCreateContainer, rSetTextColor, rSetBgColor, rSetBgGradient,
    rSetTextAlign, rClearContainer, rGetHeight, nullptr, rSetTextStyle,
};
}  // namespace

const char* browserLastRenderError() { return s_render_error; }

BrowserApp *BrowserApp::s_active = nullptr;
char BrowserApp::barTitle_[32];

void BrowserApp::launch(void)
{
    if (s_active) return;
    BrowserApp *app = new BrowserApp();
    s_active = app;
    if (!app->open())
    {
        s_active = nullptr;
        delete app;
    }
}

bool BrowserApp::isOpen(void) { return s_active != nullptr && s_active->root_ != nullptr; }

void BrowserApp::destroyAsync(void *p) { delete static_cast<BrowserApp *>(p); }

void BrowserApp::dismiss(void)
{
    if (!s_active) return;
    BrowserApp *app = s_active;
    s_active = nullptr;
    app->close();
    lv_async_call(destroyAsync, app);
}

BrowserApp::~BrowserApp() {}

bool BrowserApp::open(void)
{
    cpuBoostAcquire();  // Lexbor layout; restore on close/dismiss

    const lv_coord_t w = lv_disp_get_hor_res(nullptr);
    const lv_coord_t h = appPageContentH();

    root_ = appPageCreateRoot(kBg);
    if (!root_)
    {
        cpuBoostRelease();
        return false;
    }

    snprintf(barTitle_, sizeof barTitle_, "%s", TR("Browser"));
    appPageBeginSlim(barTitle_, &BrowserApp::dismiss);  // as the SLOOP page: one row, "< Browser"

    lexborUsePsram();
    if (!tactilebrowser_core_init())
    {
        appPageEnd(&BrowserApp::dismiss);
        appPageDeleteRootAsync(root_);
        root_ = nullptr;
        cpuBoostRelease();
        return false;
    }
    tactilebrowser_set_renderer(&s_iface);

    // Lexbor's legacy tables live on the card. Bind them now when they are
    // there; otherwise the tick pulls the blob from the release once.
    char encErr[96];
    if (!lexborEncTablesLoad(encErr, sizeof encErr)) encWanted_ = true;

    // The one-row "< Browser" bar sits above the root: lay out below it.
    const lv_coord_t top = appPageBarCover() + 2;

    ta_ = lv_textarea_create(root_);
    lv_obj_set_size(ta_, w - 66, 30);
    lv_obj_set_pos(ta_, 4, top);
    lv_textarea_set_one_line(ta_, true);
    lv_textarea_set_max_length(ta_, 255);
    lv_textarea_set_placeholder_text(ta_, "example.com");
    lv_obj_add_event_cb(ta_, taCb, LV_EVENT_ALL, nullptr);

    lv_obj_t *go = lv_btn_create(root_);
    lv_obj_set_size(go, 56, 30);
    lv_obj_set_pos(go, w - 58, top);
    lv_obj_add_event_cb(go, goCb, LV_EVENT_CLICKED, nullptr);
    lv_obj_t *goLabel = lv_label_create(go);
    lv_label_set_text(goLabel, TR("Go"));
    lv_obj_center(goLabel);

    view_ = lv_obj_create(root_);
    lv_obj_set_pos(view_, 0, top + 34);
    lv_obj_set_size(view_, w, h - top - 34 - 26);
    lv_obj_set_style_bg_opa(view_, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_color(view_, lv_color_hex(0xFFFFFF), LV_PART_MAIN);
    lv_obj_set_style_text_color(view_, lv_color_hex(0x101418), LV_PART_MAIN);
    lv_obj_set_style_pad_all(view_, 6, LV_PART_MAIN);
    lv_obj_set_style_border_width(view_, 0, LV_PART_MAIN);
    lv_obj_set_scroll_dir(view_, LV_DIR_VER);
    lv_obj_add_event_cb(view_, viewCb, LV_EVENT_CLICKED, nullptr);

    status_ = lv_label_create(root_);
    lv_obj_set_width(status_, w - 8);
    lv_obj_set_pos(status_, 4, h - 24);
    lv_obj_set_style_text_color(status_, lv_color_hex(0x9AA4AE), LV_PART_MAIN);
    lv_label_set_long_mode(status_, LV_LABEL_LONG_WRAP);

    // No on-screen keyboard: the T-Deck has a physical one. Binding the field
    // makes wadamesh's key handler type straight into it.
    appPageBindTextField(ta_);

    // Reserve the fetch worker stack now while internal heap still has a
    // contiguous block (same pattern as Kiwix catalogue / http_download).
    static const uint32_t kStackSizes[] = {12 * 1024, 10 * 1024, 8 * 1024};
    (void)staticTaskSpawn(&s_fetchTask, &s_fetchMem, fetchTask, "browser-fetch", nullptr, 3, 0,
                          kStackSizes, sizeof kStackSizes / sizeof kStackSizes[0], "browser");

    setStatus(TR("Enter a URL"));
    timer_ = lv_timer_create(tickCb, 200, nullptr);
    return true;
}

void BrowserApp::close(void)
{
    if (encStarted_) httpDownloadCancel();
    encStarted_ = false;
    __atomic_add_fetch(&s_fetch.gen, 1, __ATOMIC_ACQ_REL);
    if (__atomic_exchange_n(&s_fetch.done, false, __ATOMIC_ACQ_REL))
    {
        clearFetchResult();
    }
    if (!__atomic_load_n(&s_fetch.running, __ATOMIC_ACQUIRE))
    {
        staticTaskRelease(&s_fetchTask, &s_fetchMem);
    }
    if (timer_)
    {
        lv_timer_del(timer_);
        timer_ = nullptr;
    }
    tactilebrowser_core_cleanup();
    appPageBindTextField(nullptr);      // the field is about to be deleted
    appPageEnd(&BrowserApp::dismiss);
    appPageDeleteRootAsync(root_);
    root_ = nullptr;
    ta_ = nullptr;
    view_ = nullptr;
    status_ = nullptr;
    cpuBoostRelease();
}

void BrowserApp::setStatus(const char *msg)
{
    if (status_) lv_label_set_text(status_, msg ? msg : "");
}

void BrowserApp::notify(const char *msg, int ms)
{
    setStatus(msg);
    appToast(msg, ms);
}

void BrowserApp::navigate(const char *url)
{
    // Typing a bare host ("example.com") means https: that is what the firmware
    // can fetch, and it is what an address bar is expected to assume.
    char full[1536];
    if (!urlComplete(url, full, sizeof full))
    {
        notify(TR("That URL is too long"));
        return;
    }
    if (!full[0]) return;
    if (strncmp(full, "http://", 7) != 0 && strncmp(full, "https://", 8) != 0)
    {
        notify(TR("Only http:// and https:// URLs are supported"));
        return;
    }
    if (__atomic_load_n(&s_fetch.running, __ATOMIC_ACQUIRE))
    {
        notify(TR("A page is already loading"), 1600);
        return;
    }
    if (WiFi.status() != WL_CONNECTED)
    {
        notify(TR("Connect to Wi-Fi first"));
        return;
    }

    static const uint32_t kStackSizes[] = {12 * 1024, 10 * 1024, 8 * 1024};
    if (!staticTaskSpawn(&s_fetchTask, &s_fetchMem, fetchTask, "browser-fetch", nullptr, 3, 0,
                         kStackSizes, sizeof kStackSizes / sizeof kStackSizes[0], "browser"))
    {
        notify(TR("Cannot start the fetch"));
        return;
    }

    if (__atomic_exchange_n(&s_fetch.done, false, __ATOMIC_ACQ_REL))
    {
        clearFetchResult();
    }
    s_fetch.err[0] = 0;
    snprintf(s_fetch.reqUrl, sizeof s_fetch.reqUrl, "%s", full);
    snprintf(s_fetch.url, sizeof s_fetch.url, "%s", full);
    if (ta_ && strlen(full) <= 255 && strcmp(lv_textarea_get_text(ta_), full) != 0)
    {
        // Show what is actually fetched ("example.com" gains its https://), but
        // never fight the user's own text when it already matches.
        lv_textarea_set_text(ta_, full);
        lv_textarea_set_cursor_pos(ta_, LV_TEXTAREA_CURSOR_LAST);
    }
    __atomic_add_fetch(&s_fetch.gen, 1, __ATOMIC_ACQ_REL);
    __atomic_store_n(&s_fetch.running, true, __ATOMIC_RELEASE);
    setStatus(TR("Connecting\xE2\x80\xA6"));
    xTaskNotifyGive(s_fetchTask);
}

void BrowserApp::fetchTask(void *)
{
    httpTlsUsePsram();
    for (;;)
    {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

        FetchState &f = s_fetch;
        const uint32_t myGen = __atomic_load_n(&f.gen, __ATOMIC_ACQUIRE);

        char current[1536];
        snprintf(current, sizeof current, "%s", f.reqUrl);
        HttpFetch fetch;
        if (!fetch.openGet(current, current, sizeof current, f.err, sizeof f.err,
                           /*connectTimeoutMs=*/12000, /*readTimeoutMs=*/15000, /*maxHops=*/4))
        {
            if (__atomic_load_n(&f.gen, __ATOMIC_ACQUIRE) == myGen)
            {
                f.ok = false;
                __atomic_store_n(&f.done, true, __ATOMIC_RELEASE);
            }
            __atomic_store_n(&f.running, false, __ATOMIC_RELEASE);
            continue;
        }

        // Stream directly into a PSRAM buffer instead of HTTPClient::getString(),
        // which allocates the whole response in scarce internal DRAM.
        char *buf = (char *)psramPreferAlloc(kMaxHtml + 1);
        if (!buf)
        {
            fetch.close();
            if (__atomic_load_n(&f.gen, __ATOMIC_ACQUIRE) == myGen)
            {
                snprintf(f.err, sizeof f.err, "%s", "Out of memory for the page");
                f.ok = false;
                __atomic_store_n(&f.done, true, __ATOMIC_RELEASE);
            }
            __atomic_store_n(&f.running, false, __ATOMIC_RELEASE);
            continue;
        }

        WiFiClient *stream = fetch.stream();
        size_t len = 0;
        const uint64_t expected = fetch.contentLength64();
        uint32_t lastData = millis();
        while (len < kMaxHtml)
        {
            if (__atomic_load_n(&f.gen, __ATOMIC_ACQUIRE) != myGen) break;
            if (expected && len >= expected) break;
            const size_t avail = stream ? (size_t)stream->available() : 0;
            if (!avail)
            {
                if (!fetch.client().connected() || millis() - lastData > 15000) break;
                delay(2);
                continue;
            }
            size_t want = kMaxHtml - len;
            if (avail < want) want = avail;
            if (want > 1024) want = 1024;
            const int got = stream->readBytes(buf + len, want);
            if (got <= 0) break;
            len += (size_t)got;
            lastData = millis();
        }
        fetch.close();
        buf[len] = 0;

        if (__atomic_load_n(&f.gen, __ATOMIC_ACQUIRE) != myGen)
        {
            psramPreferFree(buf);
            __atomic_store_n(&f.running, false, __ATOMIC_RELEASE);
            continue;
        }

        // Keep the final URL after redirects for link resolution / status.
        snprintf(f.url, sizeof f.url, "%s", current);

        size_t scriptedLen = 0;
        char *scripted = browserJsApplyScripts(buf, len, &scriptedLen);

        if (__atomic_load_n(&f.gen, __ATOMIC_ACQUIRE) != myGen)
        {
            psramPreferFree(scripted);
            psramPreferFree(buf);
            __atomic_store_n(&f.running, false, __ATOMIC_RELEASE);
            continue;
        }

        f.body = buf;
        f.len = len;
        f.scripted = scripted;
        f.scriptedLen = scriptedLen;
        f.ok = true;
        __atomic_store_n(&f.done, true, __ATOMIC_RELEASE);
        __atomic_store_n(&f.running, false, __ATOMIC_RELEASE);
    }
}

void BrowserApp::renderPage(void)
{
    if (!view_ || !s_fetch.ok || !s_fetch.body) return;

    snprintf(s_currentUrl, sizeof s_currentUrl, "%s", s_fetch.url);
    if (ta_ && strlen(s_fetch.url) <= 255)
    {
        lv_textarea_set_text(ta_, s_fetch.url);
        lv_textarea_set_cursor_pos(ta_, LV_TEXTAREA_CURSOR_LAST);
    }

    lv_obj_clean(view_);
    const lv_coord_t w = lv_obj_get_content_width(view_);

    // Inline scripts were executed on the fetch worker, keeping Duktape off the
    // LVGL timer task. document.write() output replaces each script block.
    const char *html = s_fetch.scripted ? s_fetch.scripted : s_fetch.body;
    const size_t htmlLen = s_fetch.scripted ? s_fetch.scriptedLen : s_fetch.len;

    const RenderResult result = tactilebrowser_render_html_string(
        s_fetch.url, html, htmlLen, view_, w > 0 ? w : lv_obj_get_width(view_), 4000);

    if (result != RENDER_SUCCESS)
    {
        setStatus(TR("This page could not be rendered"));
        return;
    }
    // A script error or console.log() line says more than the URL does.
    const char *jsError = browserJsLastError();
    const char *jsLog = browserJsLastLog();
    if (jsError[0]) setStatus(jsError);
    else if (jsLog[0]) setStatus(jsLog);
    else setStatus(s_fetch.url);
}

void BrowserApp::goCb(lv_event_t *)
{
    if (!s_active || !s_active->ta_) return;
    s_active->navigate(lv_textarea_get_text(s_active->ta_));
}

void BrowserApp::taCb(lv_event_t *e)
{
    if (!s_active) return;
    BrowserApp *app = s_active;
    const lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_LONG_PRESSED)
    {
        imeModeCycle();
        appPageBindTextField(app->ta_);  // reattach after the SD font loads
        app->setStatus(imeMode() == IME_OFF ? TR("Enter a URL") : imeModeStatus());
        return;
    }
    if (code == LV_EVENT_FOCUSED || code == LV_EVENT_CLICKED)
    {
        appPageBindTextField(app->ta_);   // physical keys type here
        return;
    }
    if (code == LV_EVENT_READY)           // Enter = Go
    {
        app->navigate(lv_textarea_get_text(app->ta_));
        return;
    }
    if (code == LV_EVENT_CANCEL)
    {
        appPageBindTextField(nullptr);
    }
}

void BrowserApp::viewCb(lv_event_t *)
{
    // Tap on the page itself: the keyboard goes back to wadamesh's nav handling.
    appPageBindTextField(nullptr);
}

void BrowserApp::linkDelCb(lv_event_t *e)
{
    psramPreferFree(lv_event_get_user_data(e));
}

void BrowserApp::linkCb(lv_event_t *e)
{
    const char *url = (const char *)lv_event_get_user_data(e);
    if (!url || !url[0]) return;
    // Copy and resolve relative links against the current page URL before
    // navigation (which cleans the widget tree and frees `url`).
    char resolved[1536];
    if (strncmp(url, "http://", 7) == 0 || strncmp(url, "https://", 8) == 0)
    {
        snprintf(resolved, sizeof resolved, "%s", url);
    }
    else if (!s_currentUrl[0] || !httpResolveRedirect(s_currentUrl, url, resolved, sizeof resolved))
    {
        snprintf(resolved, sizeof resolved, "%s", url);
    }
    // The handler fires from inside the renderer's own widget tree; replacing
    // the tree here would delete the widget that is still dispatching.
    appPageBindTextField(nullptr);   // following a link is not typing
    if (s_active) s_active->navigate(resolved);
    else if (s_into_link_cb) s_into_link_cb(resolved);   // embed host owns navigation
}

void BrowserApp::pullEncTables(void)
{
    if (lexborEncTablesLoaded())
    {
        encWanted_ = false;
        return;
    }

    const HttpDownloadState &st = httpDownloadState();
    if (!encStarted_)
    {
        // Avoid spawning a second TLS worker while a page fetch is running.
        if (__atomic_load_n(&s_fetch.running, __ATOMIC_ACQUIRE)) return;
        if (WiFi.status() != WL_CONNECTED || httpDownloadBusy()) return;
        if (!httpDownloadWarmup()) return;
        if (!httpDownloadStart(LEXBOR_ENC_TABLES_URL, LEXBOR_ENC_TABLES_PATH, 0))
        {
            // Do not retry every tick: one attempt per session.
            encWanted_ = false;
            notify(TR("Cannot fetch the encoding tables"), 3000);
            return;
        }
        setStatus(TR("Downloading the encoding tables\xE2\x80\xA6"));
        encStarted_ = true;
        return;
    }

    if (st.running || !st.done) return;

    const bool ok = st.ok;
    char err[96];
    snprintf(err, sizeof err, "%s", st.err);
    httpDownloadClearDone();
    httpDownloadRelease();
    encStarted_ = false;
    encWanted_ = false;  // one attempt per session

    if (ok && lexborEncTablesLoad(err, sizeof err))
    {
        notify(TR("Encoding tables ready"), 2000);
        return;
    }
    SD.remove(LEXBOR_ENC_TABLES_PATH);  // keep a bad blob off the card
    notify(err[0] ? err : TR("Encoding tables not installed"), 3000);
}

void BrowserApp::tickCb(lv_timer_t *)
{
    BrowserApp *app = s_active;
    if (!app) return;

    if (app->encWanted_) app->pullEncTables();

    if (__atomic_exchange_n(&s_fetch.done, false, __ATOMIC_ACQ_REL))
    {
        if (s_fetch.ok)
        {
            app->renderPage();
        }
        else
        {
            app->notify(s_fetch.err[0] ? s_fetch.err : TR("The page could not be loaded"), 3200);
        }
        clearFetchResult();
        return;
    }
}

bool browserRenderInto(lv_obj_t* parent, const char* url, const char* html, size_t len,
                       void (*on_link)(const char*))
{
    s_render_error = "no markup";
    if (!parent || !html || len == 0) return false;
    lexborUsePsram();
    if (!tactilebrowser_core_init()) { s_render_error = "core init"; return false; }
    tactilebrowser_set_renderer(&s_iface);

    // Inline scripts first, exactly as this app does: document.write() output is
    // what gets laid out.
    size_t scriptedLen = 0;
    char* scripted = browserJsApplyScripts(html, len, &scriptedLen);
    const char* doc = scripted ? scripted : html;
    const size_t docLen = scripted ? scriptedLen : len;

    s_into_link_cb = on_link;
    const bool had_scripts = scripted != nullptr;
    const RenderResult result = tactilebrowser_render_html_string(
        url ? url : "", doc, docLen, parent, lv_obj_get_width(parent), 4000);
    psramPreferFree(scripted);
    switch (result)
    {
        case RENDER_SUCCESS:      s_render_error = "ok"; break;
        case RENDER_ERROR_PARSE:  s_render_error = "parse"; break;
        case RENDER_ERROR_MEMORY: s_render_error = "memory"; break;
        case RENDER_ERROR_NETWORK:s_render_error = "network"; break;
        default:                  s_render_error = "no body"; break;
    }
    Serial.printf("[browser] render %s url='%s' bytes=%u scripts=%s -> %s\n",
                  result == RENDER_SUCCESS ? "html" : "fail",
                  url ? url : "", (unsigned)docLen,
                  had_scripts ? "yes" : "no", s_render_error);
    return result == RENDER_SUCCESS;
}
