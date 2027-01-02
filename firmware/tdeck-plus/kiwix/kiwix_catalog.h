// SPDX-License-Identifier: GPL-3.0-or-later
//
// Catalogue browsing for the Kiwix mirrors: streams directory listings from
// mirrors.dotsrc.org, ftp.nluug.nl, and ftp.fau.de (handling both HTML table
// indexes with <td class="size"> and Apache <pre> indexes), storing entries in
// PSRAM so large folders like wikipedia/ (~2000 archives) fit completely.
#pragma once

#include <stddef.h>
#include <stdint.h>

struct KiwixCatalogItem
{
    char name[128];  // file or folder name, no trailing slash
    char size[16];   // "48M" or "53.6 MiB" as the mirror prints it (empty for folders)
    uint64_t bytes;  // size parsed from `size`, 0 when the mirror gave none
    bool isDir;
};

struct KiwixCatalogState
{
    volatile bool running;   // a listing is being fetched
    volatile bool done;      // cleared by kiwixCatalogClearDone()
    volatile bool ok;        // with done: `items[0..itemCount)` holds the listing
    char trying[64];         // with running: host being tried ("" between hops)
    char err[96];            // readable reason when !ok
    const KiwixCatalogItem* items;  // PSRAM-backed array owned by this module
    size_t itemCount;
};

bool kiwixCatalogWarmup(void);
void kiwixCatalogRelease(void);
bool kiwixCatalogStart(const char* dir);
const KiwixCatalogState& kiwixCatalogState(void);
const char* kiwixCatalogMirror(void);
void kiwixCatalogClearDone(void);
