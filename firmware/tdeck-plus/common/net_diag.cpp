// SPDX-License-Identifier: GPL-3.0-or-later
#include "net_diag.h"

#include <Arduino.h>
#include <WiFi.h>
#include <esp_heap_caps.h>

#include <errno.h>
#include <stdio.h>
#include <string.h>

namespace
{
String ipText(const IPAddress& ip) { return ip.toString(); }
}  // namespace

bool netDiag(const char* host, uint16_t port, char* err, size_t errLen)
{
    if (err && errLen) err[0] = 0;
    if (!host || !host[0])
    {
        if (err && errLen) snprintf(err, errLen, "no host to look up");
        return false;
    }

    if (WiFi.status() != WL_CONNECTED)
    {
        if (err && errLen) snprintf(err, errLen, "Wi-Fi is not connected");
        Serial.printf("[net] diag %s: Wi-Fi status %d (not connected)\n", host, (int)WiFi.status());
        return false;
    }

    const String ip = ipText(WiFi.localIP());
    const String gw = ipText(WiFi.gatewayIP());
    const String dns = ipText(WiFi.dnsIP(0));
    Serial.printf("[net] diag %s:%u ip=%s gw=%s dns=%s rssi=%d chan=%d heap=%u block=%u\n", host, port,
                  ip.c_str(), gw.c_str(), dns.c_str(), (int)WiFi.RSSI(), (int)WiFi.channel(),
                  (unsigned)ESP.getFreeHeap(),
                  (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));

    // 1. Name lookup. A failed lookup is the most common reason the HTTP layer
    // reports "connection refused" with no socket ever opened.
    IPAddress addr;
    const uint32_t t0 = millis();
    if (!WiFi.hostByName(host, addr))
    {
        // Is the DNS dead for everything, or only for this name?
        IPAddress probe;
        const bool dnsWorks = WiFi.hostByName("example.com", probe);
        if (err && errLen)
        {
            snprintf(err, errLen, "no DNS answer for %s (dns %s)%s", host, dns.c_str(),
                     dnsWorks ? ", that name only" : ", DNS is down");
        }
        Serial.printf("[net] diag lookup %s FAILED in %u ms; example.com %s\n", host,
                      (unsigned)(millis() - t0), dnsWorks ? "ok" : "FAILED");
        return false;
    }
    Serial.printf("[net] diag lookup %s -> %s in %u ms\n", host, ipText(addr).c_str(),
                  (unsigned)(millis() - t0));

    // 2. TCP. A refused or filtered port shows up here, before any TLS work.
    WiFiClient client;
    client.setTimeout(8);
    const uint32_t t1 = millis();
    errno = 0;
    if (!client.connect(addr, port, 8000))
    {
        const int e = errno;
        if (err && errLen)
        {
            snprintf(err, errLen, "TCP %s:%u fails (errno %d %s)", host, port, e,
                     e ? strerror(e) : "no socket");
        }
        Serial.printf("[net] diag connect %s:%u FAILED after %u ms errno=%d (%s)\n", host, port,
                      (unsigned)(millis() - t1), e, e ? strerror(e) : "no socket");
        return false;
    }
    Serial.printf("[net] diag connect %s:%u ok in %u ms\n", host, port,
                  (unsigned)(millis() - t1));
    client.stop();
    return true;
}
