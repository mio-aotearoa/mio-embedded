// SPDX-License-Identifier: GPL-3.0-or-later
#include "kiwix_catalog.h"

#include "http_fetch.h"
#include "net_diag.h"
#include "psram_alloc.h"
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
struct Mirror
{
    const char* base;
    const char* host;
};
constexpr Mirror kMirrors[] = {
    {"https://mirrors.dotsrc.org/kiwix/zim/", "mirrors.dotsrc.org"},
    {"https://ftp.nluug.nl/pub/kiwix/zim/", "ftp.nluug.nl"},
    {"https://ftp.fau.de/kiwix/zim/", "ftp.fau.de"},
};
constexpr size_t kMirrorCount = sizeof kMirrors / sizeof kMirrors[0];
constexpr const char* kBase = kMirrors[0].base;
char s_base[128] = {};
constexpr size_t kMaxItems = 2500;
constexpr size_t kMaxStreamBytes = 1024 * 1024;  // wikipedia/ is ~600 KB

const char* findCi(const char* hay, size_t hayLen, const char* needle)
{
    const size_t n = strlen(needle);
    if (n == 0 || hayLen < n) return nullptr;
    for (size_t i = 0; i + n <= hayLen; ++i)
    {
        size_t k = 0;
        while (k < n && tolower((unsigned char)hay[i + k]) == needle[k]) ++k;
        if (k == n) return hay + i;
    }
    return nullptr;
}

bool parseSizeToken(const char* text, size_t len, char* sizeOut, size_t sizeCap, uint64_t& bytes)
{
    while (len > 0 && isspace((unsigned char)*text)) { ++text; --len; }
    while (len > 0 && isspace((unsigned char)text[len - 1])) --len;
    if (len == 0 || len >= sizeCap || !isdigit((unsigned char)text[0])) return false;

    // Parse leading number and optional unit ("2.0 MiB", "53.6M", "1024K", "48M").
    char buf[32];
    if (len >= sizeof buf) return false;
    memcpy(buf, text, len);
    buf[len] = 0;

    char* endNum = nullptr;
    const double val = strtod(buf, &endNum);
    if (endNum == buf || val < 0) return false;
    const char* unit = endNum;
    while (*unit && isspace((unsigned char)*unit)) ++unit;

    double scale = 1.0;
    if (*unit == '\0' || strcasecmp(unit, "B") == 0) scale = 1.0;
    else if (strcasecmp(unit, "K") == 0 || strcasecmp(unit, "KB") == 0 || strcasecmp(unit, "KiB") == 0)
        scale = 1024.0;
    else if (strcasecmp(unit, "M") == 0 || strcasecmp(unit, "MB") == 0 || strcasecmp(unit, "MiB") == 0)
        scale = 1024.0 * 1024.0;
    else if (strcasecmp(unit, "G") == 0 || strcasecmp(unit, "GB") == 0 || strcasecmp(unit, "GiB") == 0)
        scale = 1024.0 * 1024.0 * 1024.0;
    else if (strcasecmp(unit, "T") == 0 || strcasecmp(unit, "TB") == 0 || strcasecmp(unit, "TiB") == 0)
        scale = 1024.0 * 1024.0 * 1024.0 * 1024.0;
    else
        return false;

    snprintf(sizeOut, sizeCap, "%s", buf);
    bytes = (uint64_t)(val * scale);
    return true;
}

// Parse one line from either an HTML table index (mirrors.dotsrc.org /
// ftp.nluug.nl: <td class="size">2.0 MiB</td>) or an Apache <pre> listing
// (ftp.fau.de: "... 2024-07-15 21:35 2.0M").
void parseLine(const char* line, size_t lineLen, KiwixCatalogItem* out, size_t& count)
{
    if (count >= kMaxItems) return;

    const char* p = line;
    const char* end = line + lineLen;
    while (p < end && count < kMaxItems)
    {
        const char* href = findCi(p, (size_t)(end - p), "href=");
        if (!href) break;
        const char* v = href + 5;
        if (v >= end) break;
        const char q = (*v == '"' || *v == '\'') ? *v++ : 0;
        const char* vEnd = v;
        while (vEnd < end && (q ? *vEnd != q : (!isspace((unsigned char)*vEnd) && *vEnd != '>')))
            ++vEnd;
        p = (vEnd < end) ? vEnd + 1 : end;

        const size_t hlen = (size_t)(vEnd - v);
        if (hlen == 0 || hlen > 200) continue;
        if (v[0] == '?' || v[0] == '/' || v[0] == '#') continue;
        if ((hlen == 2 && memcmp(v, "./", 2) == 0) || (hlen == 3 && memcmp(v, "../", 3) == 0))
            continue;
        if (findCi(v, hlen, "://") != nullptr) continue;

        const bool dir = v[hlen - 1] == '/';
        const size_t nlen = dir ? hlen - 1 : hlen;
        if (nlen == 0 || nlen >= sizeof(out[0].name)) continue;
        if (memchr(v, '/', nlen) != nullptr) continue;

        if (!dir)
        {
            if (nlen < 5 || strncasecmp(v + nlen - 4, ".zim", 4) != 0) continue;
        }

        KiwixCatalogItem& item = out[count];
        memset(&item, 0, sizeof item);
        memcpy(item.name, v, nlen);
        item.name[nlen] = 0;
        item.isDir = dir;

        if (!dir)
        {
            // Table format (dotsrc / nluug): <td class="size">53.6 MiB</td>
            const char* tail = p;
            const size_t tailLen = (size_t)(end - tail);
            const char* szTd = findCi(tail, tailLen, "class=\"size\"");
            if (szTd)
            {
                const char* gt = (const char*)memchr(szTd, '>', (size_t)(end - szTd));
                const char* lt = gt ? (const char*)memchr(gt + 1, '<', (size_t)(end - (gt + 1))) : nullptr;
                if (gt && lt && lt > gt + 1)
                {
                    parseSizeToken(gt + 1, (size_t)(lt - (gt + 1)), item.size, sizeof item.size,
                                   item.bytes);
                }
            }
            else
            {
                // Apache <pre> format (ftp.fau.de): trailing whitespace token
                const char* t2 = end;
                while (t2 > tail && isspace((unsigned char)*(t2 - 1))) --t2;
                const char* t1 = t2;
                while (t1 > tail && !isspace((unsigned char)*(t1 - 1))) --t1;
                if (t2 > t1)
                {
                    parseSizeToken(t1, (size_t)(t2 - t1), item.size, sizeof item.size, item.bytes);
                }
            }
        }
        ++count;
    }
}

// Stream GET `url` line-by-line into PSRAM item array `out` (zero big HTML buffer).
bool streamListingOnce(const char* url, KiwixCatalogItem* out, size_t& count, char* err,
                       size_t errLen)
{
    count = 0;
    char current[1536];
    snprintf(current, sizeof current, "%s", url);
    HttpFetch fetch;
    if (!fetch.openGet(current, current, sizeof current, err, errLen,
                       /*connectTimeoutMs=*/20000, /*readTimeoutMs=*/20000, /*maxHops=*/4))
    {
        return false;
    }

    WiFiClient* stream = fetch.stream();
    char line[1024];
    size_t lineLen = 0;
    size_t totalRead = 0;
    uint32_t last = millis();
    char chunk[512];

    while (totalRead < kMaxStreamBytes)
    {
        const size_t avail = stream ? (size_t)stream->available() : 0;
        if (!avail)
        {
            if (!fetch.client().connected() || millis() - last > 20000) break;
            delay(2);
            continue;
        }
        last = millis();
        const size_t want = avail > sizeof chunk ? sizeof chunk : avail;
        const int got = stream->readBytes(chunk, want);
        if (got <= 0) break;
        totalRead += (size_t)got;

        for (int i = 0; i < got; ++i)
        {
            const char c = chunk[i];
            if (c == '\n')
            {
                if (lineLen > 0)
                {
                    line[lineLen] = 0;
                    parseLine(line, lineLen, out, count);
                    lineLen = 0;
                }
            }
            else if (c != '\r')
            {
                if (lineLen + 1 < sizeof line) line[lineLen++] = c;
            }
        }
    }
    if (lineLen > 0)
    {
        line[lineLen] = 0;
        parseLine(line, lineLen, out, count);
    }
    fetch.close();

    if (totalRead == 0)
    {
        snprintf(err, errLen, "the catalogue is empty");
        return false;
    }
    std::sort(out, out + count, [](const KiwixCatalogItem& a, const KiwixCatalogItem& b) {
        if (a.isDir != b.isDir) return a.isDir;
        return strcasecmp(a.name, b.name) < 0;
    });
    return true;
}

bool streamListing(const char* url, KiwixCatalogItem* out, size_t& count, char* err, size_t errLen)
{
    for (int attempt = 0; attempt < 2; ++attempt)
    {
        if (streamListingOnce(url, out, count, err, errLen)) return true;
        if (attempt == 0) delay(300);
    }
    return false;
}

KiwixCatalogItem* s_items = nullptr;
size_t s_itemCount = 0;
KiwixCatalogState s_state = {};
char s_dir[192];
char s_pending[192];
volatile bool s_have_pending = false;
TaskHandle_t s_task = nullptr;
StaticTaskMem s_mem{};

void fetchOne(const char* leaf, KiwixCatalogItem* items, size_t& count, char* err, size_t errLen,
              bool& ok)
{
    ok = false;
    err[0] = '\0';
    count = 0;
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
        const bool quick = m > 0;
        Serial.printf("[kiwix] listing %s (free_int=%u max=%u)\n", kMirrors[m].host,
                      (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMaxAllocHeap());
        if (*leaf) snprintf(url, sizeof url, "%s%s/", kMirrors[m].base, leaf);
        else       snprintf(url, sizeof url, "%s", kMirrors[m].base);

        char e[96] = {};
        const bool got = quick ? streamListingOnce(url, items, count, e, sizeof e)
                               : streamListing(url, items, count, e, sizeof e);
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

        if (count == 0)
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
    if (!why[0]) snprintf(why, sizeof why, "no answer");
    char diag[96] = {};
    if (!netDiag(kMirrors[kMirrorCount - 1].host, 443, diag, sizeof diag))
        snprintf(err, errLen, "%s", diag);
    else
        snprintf(err, errLen, "%s: %s", kMirrors[kMirrorCount - 1].host, why);
}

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

            KiwixCatalogItem* scratch =
                (KiwixCatalogItem*)psramPreferAlloc(kMaxItems * sizeof(KiwixCatalogItem));
            size_t count = 0;
            char err[96] = {};
            bool ok = false;
            if (!scratch)
            {
                snprintf(err, sizeof err, "out of memory for catalogue");
            }
            else
            {
                fetchOne(leaf, scratch, count, err, sizeof err, ok);
            }

            if (s_have_pending)
            {
                psramPreferFree(scratch);
                snprintf(s_dir, sizeof s_dir, "%s", s_pending);
                s_have_pending = false;
                continue;
            }

            psramPreferFree(s_items);
            if (ok)
            {
                s_items = scratch;
                s_itemCount = count;
            }
            else
            {
                psramPreferFree(scratch);
                s_items = nullptr;
                s_itemCount = 0;
            }
            snprintf(s_state.err, sizeof s_state.err, "%s", ok ? "" : err);
            s_state.items = s_items;
            s_state.itemCount = s_itemCount;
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
    psramPreferFree(s_items);
    s_items = nullptr;
    s_itemCount = 0;
    s_state.items = nullptr;
    s_state.itemCount = 0;
}

bool kiwixCatalogStart(const char* dir)
{
    const char* leaf = dir ? dir : "";
    if (strlen(leaf) >= sizeof s_dir) return false;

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

const char* kiwixCatalogMirror(void) { return s_base[0] ? s_base : kBase; }

void kiwixCatalogClearDone(void)
{
    if (s_state.running) return;
    s_state.done = false;
    s_state.ok = false;
    s_state.err[0] = '\0';
}
