// SPDX-License-Identifier: GPL-3.0-or-later
//
// Prefer PSRAM, fall back to internal. Shared by Lexbor, JPEG buffers, sprites,
// task helpers, etc. — one ladder instead of copy-pasted heap_caps calls.
#pragma once

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#if defined(ESP_PLATFORM) || defined(ARDUINO_ARCH_ESP32)
#include <esp_heap_caps.h>
#else
// Host build (nix build .#host-tests): there is no PSRAM and no heap_caps, so
// every allocation is a plain malloc and the capability argument is ignored.
#define MALLOC_CAP_SPIRAM 0
#define MALLOC_CAP_INTERNAL 0
#define MALLOC_CAP_8BIT 0

static inline void *heap_caps_malloc(size_t n, int caps)
{
    (void)caps;
    return malloc(n);
}

static inline void *heap_caps_calloc(size_t count, size_t size, int caps)
{
    (void)caps;
    return calloc(count, size);
}

static inline void heap_caps_free(void *p) { free(p); }

static inline size_t heap_caps_get_allocated_size(void *p)
{
    (void)p;
    return 0;  // the host cannot ask malloc for a block size
}
#endif

inline void *psramPreferAlloc(size_t n)
{
    if (n == 0) n = 1;
    void *p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return p ? p : heap_caps_malloc(n, MALLOC_CAP_8BIT);
}

inline void *psramPreferCalloc(size_t count, size_t size)
{
    if (size && count > (size_t)-1 / size) return nullptr;
    void *p = heap_caps_calloc(count, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!p) p = heap_caps_calloc(count, size, MALLOC_CAP_8BIT);
    return p;
}

inline void *psramPreferRealloc(void *p, size_t n)
{
    if (!p) return psramPreferAlloc(n);
    if (n == 0)
    {
        heap_caps_free(p);
        return nullptr;
    }
#if defined(ESP_PLATFORM) || defined(ARDUINO_ARCH_ESP32)
    void *q = psramPreferAlloc(n);
    if (!q) return nullptr;
    const size_t old = heap_caps_get_allocated_size(p);
    memcpy(q, p, old < n ? old : n);
    heap_caps_free(p);
    return q;
#else
    return realloc(p, n);
#endif
}

inline void psramPreferFree(void *p) { heap_caps_free(p); }
