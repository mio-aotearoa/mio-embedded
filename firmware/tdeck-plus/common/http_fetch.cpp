// SPDX-License-Identifier: GPL-3.0-or-later
#include "http_fetch.h"
#include "psram_alloc.h"
#include "tls_roots.h"

#include <WiFi.h>
#include <mbedtls/platform.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void httpTlsUsePsram(void)
{
    static bool done = false;
    if (done) return;
    mbedtls_platform_set_calloc_free(psramPreferCalloc, psramPreferFree);
    done = true;
}

bool httpResolveRedirect(const char *baseUrl, const char *loc, char *out, size_t outCap)
{
    if (!baseUrl || !loc || !out || outCap == 0) return false;
    while (*loc == ' ' || *loc == '\t') ++loc;
    if (!loc[0]) return false;
    if (strncmp(loc, "http://", 7) == 0 || strncmp(loc, "https://", 8) == 0)
    {
        if (strlen(loc) >= outCap) return false;
        snprintf(out, outCap, "%s", loc);
        return true;
    }
    const char *scheme = strstr(baseUrl, "://");
    if (!scheme) return false;
    // Protocol-relative redirect ("//cdn.example.com/path") keeps the scheme.
    if (loc[0] == '/' && loc[1] == '/')
    {
        const size_t schemeLen = (size_t)(scheme - baseUrl) + 1;  // includes ':'
        if (schemeLen + strlen(loc) >= outCap) return false;
        snprintf(out, outCap, "%.*s%s", (int)schemeLen, baseUrl, loc);
        return true;
    }
    const char *pathStart = strchr(scheme + 3, '/');
    const size_t originLen = pathStart ? (size_t)(pathStart - baseUrl) : strlen(baseUrl);
    if (loc[0] == '/')
    {
        if (originLen + strlen(loc) >= outCap) return false;
        snprintf(out, outCap, "%.*s%s", (int)originLen, baseUrl, loc);
        return true;
    }
    // Relative path against the directory of baseUrl (strip query/fragment first).
    if (!pathStart)
    {
        if (originLen + 1 + strlen(loc) >= outCap) return false;
        snprintf(out, outCap, "%.*s/%s", (int)originLen, baseUrl, loc);
        return true;
    }
    const char *end = pathStart;
    while (*end && *end != '?' && *end != '#') ++end;
    const char *lastSlash = end;
    while (lastSlash > pathStart && *(lastSlash - 1) != '/') --lastSlash;
    const size_t dirLen = (size_t)(lastSlash - baseUrl);
    if (dirLen + strlen(loc) >= outCap) return false;
    snprintf(out, outCap, "%.*s%s", (int)dirLen, baseUrl, loc);
    return true;
}

void HttpFetch::close()
{
    http_.end();
    delete tls_;
    tls_ = nullptr;
    delete plain_;
    plain_ = nullptr;
    code_ = 0;
    length_ = -1;
}

bool HttpFetch::openGet(const char *url, char *urlBuf, size_t urlCap, char *err, size_t errLen,
                        int connectTimeoutMs, int readTimeoutMs, int maxHops)
{
    if (err && errLen) err[0] = 0;
    if (!url || !urlBuf || urlCap < 8)
    {
        if (err && errLen) snprintf(err, errLen, "bad URL buffer");
        return false;
    }
    if (url != urlBuf) snprintf(urlBuf, urlCap, "%s", url);
    if (!urlBuf[0])
    {
        if (err && errLen) snprintf(err, errLen, "empty URL");
        return false;
    }

    httpTlsUsePsram();

    for (int hop = 0;; ++hop)
    {
        close();

        http_.setReuse(false);
        http_.setConnectTimeout(connectTimeoutMs);
        http_.setTimeout(readTimeoutMs);
        http_.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
        http_.setUserAgent("Mozilla/5.0 (compatible; wadamesh-tdeck)");

        const bool https = strncmp(urlBuf, "https://", 8) == 0;
        bool began = false;
        if (https)
        {
            tls_ = new WiFiClientSecure();
            if (!tls_)
            {
                if (err && errLen) snprintf(err, errLen, "out of memory for TLS");
                return false;
            }
            tls_->setCACert(kPublicTlsRoots);
            tls_->setHandshakeTimeout(45);
            began = http_.begin(*tls_, urlBuf);
        }
        else if (strncmp(urlBuf, "http://", 7) == 0)
        {
            plain_ = new WiFiClient();
            if (!plain_)
            {
                if (err && errLen) snprintf(err, errLen, "out of memory for TCP");
                return false;
            }
            began = http_.begin(*plain_, urlBuf);
        }
        else
        {
            if (err && errLen) snprintf(err, errLen, "http and https only");
            return false;
        }
        if (!began)
        {
            close();
            if (err && errLen) snprintf(err, errLen, "cannot parse the URL");
            return false;
        }

        // Collect Content-Length explicitly: HTTPClient::header() returns empty
        // unless the key was requested before GET(). Needed for >2 GB ZIM files
        // where getSize() (32-bit int) saturates.
        static const char *kHeaders[] = {"Content-Length"};
        http_.collectHeaders(kHeaders, 1);
        http_.addHeader("Accept-Encoding", "identity");
        code_ = http_.GET();
        if (code_ == 301 || code_ == 302 || code_ == 303 || code_ == 307 || code_ == 308)
        {
            const String loc = http_.getLocation();
            http_.end();
            delete tls_;
            tls_ = nullptr;
            delete plain_;
            plain_ = nullptr;
            if (!loc.length() || hop >= maxHops)
            {
                if (err && errLen)
                {
                    snprintf(err, errLen, "%s",
                             loc.length() ? "too many redirects" : "redirect without a Location");
                }
                return false;
            }
            char next[1536];
            if (!httpResolveRedirect(urlBuf, loc.c_str(), next, sizeof next) ||
                strlen(next) >= urlCap)
            {
                if (err && errLen) snprintf(err, errLen, "redirect URL too long");
                return false;
            }
            snprintf(urlBuf, urlCap, "%s", next);
            continue;
        }
        if (code_ != HTTP_CODE_OK)
        {
            if (err && errLen)
            {
                snprintf(err, errLen, "HTTP %d (%s)", code_,
                         HTTPClient::errorToString(code_).c_str());
            }
            const int failed = code_;
            close();
            code_ = failed;  // keep for callers that inspect httpCode() after failure
            return false;
        }
        length_ = http_.getSize();
        // getSize() is an int and saturates at 2 GB, so read the header text for
        // the true size of a big file.
        const String cl = http_.header("Content-Length");
        length64_ = 0;
        if (cl.length())
        {
            length64_ = strtoull(cl.c_str(), nullptr, 10);
        }
        if (!length64_ && length_ > 0) length64_ = (uint64_t)length_;
        return true;
    }
}
