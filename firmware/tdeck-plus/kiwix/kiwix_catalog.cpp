// SPDX-License-Identifier: GPL-3.0-or-later
#include "kiwix_catalog.h"

#include "http_fetch.h"
#include "net_diag.h"
#include "task_spawn.h"

#include <Arduino.h>
#include <WiFi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <algorithm>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

namespace
{
// Official download.kiwix.org/zim/ now 301s the root index to hub.kiwix.org
// (WordPress), so Apache-style folder browsing there is gone. These mirrors
// still serve the classic directory listing the parser expects. One can refuse
// this board's connection while another answers, so they are tried in order and
// the download of a listed file uses the mirror that listed it.
struct Mirror
{
    const char* base;
    const char* host;
};
constexpr Mirror kMirrors[] = {
    // mirrors.dotsrc.org answers this board. ftp.fau.de is last: it refuses the
    // connection here (HTTP -1) every time, so it only wastes a try up front.
    {"https://mirrors.dotsrc.org/kiwix/zim/", "mirrors.dotsrc.org"},
    {"https://ftp.nluug.nl/pub/kiwix/zim/", "ftp.nluug.nl"},
    {"https://ftp.fau.de/kiwix/zim/", "ftp.fau.de"},
};
constexpr size_t kMirrorCount = sizeof kMirrors / sizeof kMirrors[0];
constexpr const char* kBase = kMirrors[0].base;
char s_base[128] = {};  // the mirror that served the listing that is up now
constexpr size_t kMaxListing = 64 * 1024;  // the biggest folder index is far below this
constexpr size_t kMaxItems = 80;

// GET `url` into `body` via shared HttpFetch (manual redirects + TLS-in-PSRAM).
bool readPageOnce(const char* url, std::string& body, char* err, size_t errLen)
{
    char current[1536];
    snprintf(current, sizeof current, "%s", url);
    HttpFetch fetch;
    if (!fetch.openGet(current, current, sizeof current, err, errLen,
                       /*connectTimeoutMs=*/20000, /*readTimeoutMs=*/20000, /*maxHops=*/4))
    {
        return false;
    }

    WiFiClient* stream = fetch.stream();
    body.clear();
    uint32_t last = millis();
    while (body.size() < kMaxListing)
    {
        const size_t avail = stream ? (size_t)stream->available() : 0;
        if (!avail)
        {
            if (!fetch.client().connected() || millis() - last > 20000) break;
            delay(2);
            continue;
        }
        last = millis();
        char buf[512];
        const size_t want = avail > sizeof buf ? sizeof buf : avail;
        const int got = stream->readBytes(buf, want);
        if (got <= 0) break;
        body.append(buf, (size_t)got);
    }
    fetch.close();
    if (body.empty())
    {
        snprintf(err, errLen, "the catalogue is empty");
        return false;
    }
    return true;
}

// One retry on top of readPageOnce. The page is opened right after Wi-Fi comes
// up, when the first TLS handshake can lose its socket; a bare HTTPClient -1
// then made the catalogue look broken when a second attempt succeeds.
bool readPage(const char* url, std::string& body, char* err, size_t errLen)
{
    for (int attempt = 0; attempt < 2; ++attempt)
    {
        if (readPageOnce(url, body, err, errLen)) return true;
        if (attempt == 0) delay(300);
    }
    return false;
}

// Pulls names (and, for files, the size the listing prints after the date) out
// of an Apache-style index. Everything else in the page is ignored on purpose:
// no HTML parser for a page this regular.
void parseListing(const std::string& html, std::vector<KiwixCatalogItem>& out)
{
    size_t pos = 0;
    while (out.size() < kMaxItems)
    {
        pos = html.find("href=\"", pos);
        if (pos == std::string::npos) break;
        pos += 6;
        const size_t end = html.find('"', pos);
        if (end == std::string::npos) break;
        const std::string href = html.substr(pos, end - pos);
        pos = end + 1;

        if (href.empty() || href.size() > 200) continue;
        if (href[0] == '?' || href[0] == '/' || href[0] == '#') continue;
        if (href == "../" || href.compare(0, 2, "./") == 0) continue;

        const bool dir = href.back() == '/';
        const std::string name = dir ? href.substr(0, href.size() - 1) : href;
        if (name.empty() || name.find('/') != std::string::npos) continue;
        if (!dir)
        {
            std::string lower = name;
            for (char& c : lower) c = (char)tolower((unsigned char)c);
            if (lower.size() < 4 || lower.compare(lower.size() - 4, 4, ".zim") != 0) continue;
        }

        KiwixCatalogItem item{};
        snprintf(item.name, sizeof item.name, "%s", name.c_str());
        item.isDir = dir;

        // The listing line ends with the size ("... 2024-07-15 21:35 2.0M").
        const size_t lineEnd = html.find('\n', end);
        std::string tail = html.substr(end, lineEnd == std::string::npos ? 80 : lineEnd - end);
        const size_t tag = tail.find('>');
        if (tag != std::string::npos) tail.erase(0, tag + 1);
        size_t t2 = tail.size();
        while (t2 > 0 && isspace((unsigned char)tail[t2 - 1])) --t2;
        size_t t1 = t2;
        while (t1 > 0 && !isspace((unsigned char)tail[t1 - 1])) --t1;
        const std::string size = tail.substr(t1, t2 - t1);

        bool numeric = !size.empty() && isdigit((unsigned char)size[0]);
        for (char c : size)
        {
            if (!isdigit((unsigned char)c) && c != '.' && c != 'K' && c != 'M' && c != 'G' &&
                c != 'T' && c != 'B' && c != 'k' && c != 'm' && c != 'g')
            {
                numeric = false;
            }
        }
        if (numeric && !dir)
        {
            snprintf(item.size, sizeof item.size, "%s", size.c_str());
            double scale = 1.0;
            switch (toupper((unsigned char)size.back()))
            {
                case 'K': scale = 1024.0; break;
                case 'M': scale = 1024.0 * 1024.0; break;
                case 'G': scale = 1024.0 * 1024.0 * 1024.0; break;
                case 'T': scale = 1024.0 * 1024.0 * 1024.0 * 1024.0; break;
                default: break;
            }
            item.bytes = (uint64_t)(atof(size.c_str()) * scale);
        }
        out.push_back(item);
    }

    std::sort(out.begin(), out.end(), [](const KiwixCatalogItem& a, const KiwixCatalogItem& b) {
        if (a.isDir != b.isDir) return a.isDir;   // folders first
        return strcasecmp(a.name, b.name) < 0;
    });
}
}  // namespace

namespace
{
std::vector<KiwixCatalogItem> s_items;
KiwixCatalogState s_state;
char s_dir[192];
char s_pending[192];
volatile bool s_have_pending = false;
TaskHandle_t s_task = nullptr;
StaticTaskMem s_mem{};

void fetchOne(const char* leaf, std::vector<KiwixCatalogItem>& items, char* err, size_t errLen,
              bool& ok)
{
    ok = false;
    err[0] = '\0';
    items.clear();
    if (WiFi.status() != WL_CONNECTED)
    {
        snprintf(err, errLen, "Connect to Wi-Fi first");
        return;
    }

    while (*leaf == '/') ++leaf;
    char url[256];
    char why[96] = {};
    for (size_t m = 0; m < kMirrorCount; ++m)
    {
        snprintf(s_state.trying, sizeof s_state.trying, "%s", kMirrors[m].host);
        // The first mirror gets the extra try: it is the one whose TLS handshake
        // can lose the socket right after Wi-Fi comes up.
        const bool quick = m > 0;
        Serial.printf("[kiwix] listing %s (free_int=%u max=%u)\n", kMirrors[m].host,
                      (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMaxAllocHeap());
        if (*leaf) snprintf(url, sizeof url, "%s%s/", kMirrors[m].base, leaf);
        else       snprintf(url, sizeof url, "%s", kMirrors[m].base);

        std::string html;
        char e[96] = {};
        const bool got = quick ? readPageOnce(url, html, e, sizeof e)
                               : readPage(url, html, e, sizeof e);
        if (!got)
        {
            snprintf(why, sizeof why, "%s", e[0] ? e : "no answer");
            Serial.printf("[kiwix] listing %s failed: %s\n", kMirrors[m].host, why);
            if (m + 1 < kMirrorCount)
            {
                snprintf(err, errLen, "%s: %s", kMirrors[m].host, why);
                delay(100);
            }
            continue;
        }

        parseListing(html, items);
        if (items.empty())
        {
            snprintf(why, sizeof why, "no archives in this folder");
            continue;
        }

        snprintf(s_base, sizeof s_base, "%s", kMirrors[m].base);
        s_state.trying[0] = 0;
        ok = true;
        return;
    }

    s_state.trying[0] = 0;
    // Every mirror failed. Probe the network one step at a time so the message
    // says which step broke (name lookup or TCP), not just "connection refused".
    if (!why[0]) snprintf(why, sizeof why, "no answer");
    char diag[96] = {};
    if (!netDiag(kMirrors[kMirrorCount - 1].host, 443, diag, sizeof diag)) snprintf(err, errLen, "%s", diag);
    else snprintf(err, errLen, "%s: %s", kMirrors[kMirrorCount - 1].host, why);
}

// Long-lived worker. Stack is reserved with xTaskCreateStatic (see
// kiwixCatalogWarmup): a plain xTaskCreate(16 KB) fails once LVGL has
// fragmented internal heap ("out of memory for catalogue task").
void catalogTask(void*)
{
    httpTlsUsePsram();
    for (;;)
    {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

        for (;;)
        {
            char leaf[192];
            snprintf(leaf, sizeof leaf, "%s", s_dir);

            std::vector<KiwixCatalogItem> items;
            char err[96] = {};
            bool ok = false;
            fetchOne(leaf, items, err, sizeof err, ok);

            // Folder tap while this hop was in flight: drop the stale result.
            if (s_have_pending)
            {
                snprintf(s_dir, sizeof s_dir, "%s", s_pending);
                s_have_pending = false;
                continue;
            }

            if (ok) s_items.swap(items);
            else    s_items.clear();
            snprintf(s_state.err, sizeof s_state.err, "%s", ok ? "" : err);
            s_state.items = &s_items;
            s_state.ok = ok;
            s_state.running = false;
            s_state.done = true;
            break;
        }
    }
}

bool spawnCatalogTask(void)
{
    static const uint32_t kSizes[] = {12 * 1024, 10 * 1024, 8 * 1024, 6 * 1024};
    return staticTaskSpawn(&s_task, &s_mem, catalogTask, "kicat", nullptr, 4, 0, kSizes,
                           sizeof kSizes / sizeof kSizes[0], "kicat") != nullptr;
}
}  // namespace

bool kiwixCatalogWarmup(void) { return spawnCatalogTask(); }

void kiwixCatalogRelease(void)
{
    if (s_state.running) return;
    staticTaskRelease(&s_task, &s_mem);
}

bool kiwixCatalogStart(const char* dir)
{
    const char* leaf = dir ? dir : "";
    if (strlen(leaf) >= sizeof s_dir) return false;

    // Supersede an in-flight listing instead of failing the UI.
    if (s_state.running)
    {
        snprintf(s_pending, sizeof s_pending, "%s", leaf);
        s_have_pending = true;
        return true;
    }

    snprintf(s_dir, sizeof s_dir, "%s", leaf);
    s_have_pending = false;
    s_state.running = true;
    s_state.done = false;
    s_state.ok = false;
    s_state.trying[0] = '\0';
    s_state.err[0] = '\0';

    if (!spawnCatalogTask())
    {
        s_state.running = false;
        snprintf(s_state.err, sizeof s_state.err, "out of memory for catalogue task");
        s_state.done = true;
        s_state.ok = false;
        return false;
    }

    xTaskNotifyGive(s_task);
    return true;
}

const KiwixCatalogState& kiwixCatalogState(void) { return s_state; }

// The mirror base that served the listing on screen, so its files download from
// the same host (a path on one mirror need not exist on another).
const char* kiwixCatalogMirror(void) { return s_base[0] ? s_base : kBase; }

void kiwixCatalogClearDone(void)
{
    if (s_state.running) return;
    s_state.done = false;
    s_state.ok = false;
    s_state.err[0] = '\0';
}
