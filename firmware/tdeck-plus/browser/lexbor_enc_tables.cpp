// SPDX-License-Identifier: GPL-3.0-or-later
//
// Defines the 27 legacy encoding tables Lexbor used to keep in flash, plus the
// loader that points them into the SD-card blob. The TactileBrowser series
// (patches/TactileBrowser) turns the arrays into pointers and gates the
// decoder on lxb_encoding_multi_assets_loaded, so a missing blob only costs
// the legacy charsets, never a NULL read.
#include "lexbor_enc_tables.h"

#include "psram_alloc.h"

#include <SD.h>
#include <lexbor/encoding/multi.h>

#include <stdio.h>
#include <string.h>

extern "C" {
const lxb_codepoint_t *lxb_encoding_multi_big5_map;
const lxb_codepoint_t *lxb_encoding_multi_euc_kr_map;
const lxb_codepoint_t *lxb_encoding_multi_gb18030_map;
const lxb_codepoint_t *lxb_encoding_multi_iso_2022_jp_katakana_map;
const lxb_codepoint_t *lxb_encoding_multi_jis0212_map;
const lxb_codepoint_t *lxb_encoding_multi_jis0208_map;

const uint16_t *lxb_encoding_multi_big5_167_1106_map;
const uint16_t *lxb_encoding_multi_big5_8211_40882_map;
const uint16_t *lxb_encoding_multi_big5_64012_65518_map;
const uint16_t *lxb_encoding_multi_big5_131210_172369_map;
const uint16_t *lxb_encoding_multi_big5_194708_194727_map;

const uint16_t *lxb_encoding_multi_euc_kr_161_1106_map;
const uint16_t *lxb_encoding_multi_euc_kr_8213_13278_map;
const uint16_t *lxb_encoding_multi_euc_kr_19968_55204_map;
const uint16_t *lxb_encoding_multi_euc_kr_63744_65511_map;

const uint16_t *lxb_encoding_multi_gb18030_164_1106_map;
const uint16_t *lxb_encoding_multi_gb18030_7743_40892_map;
const uint16_t *lxb_encoding_multi_gb18030_57344_65510_map;

const uint16_t *lxb_encoding_multi_iso_2022_jp_katakana_12289_12541_map;

const uint16_t *lxb_encoding_multi_jis0212_161_1120_map;
const uint16_t *lxb_encoding_multi_jis0212_8470_8483_map;
const uint16_t *lxb_encoding_multi_jis0212_19970_40870_map;
const uint16_t *lxb_encoding_multi_jis0212_65374_65375_map;

const uint16_t *lxb_encoding_multi_jis0208_167_1106_map;
const uint16_t *lxb_encoding_multi_jis0208_8208_13262_map;
const uint16_t *lxb_encoding_multi_jis0208_19968_40865_map;
const uint16_t *lxb_encoding_multi_jis0208_63785_65510_map;

bool lxb_encoding_multi_assets_loaded = false;
}

#include "lexbor_tables_gen.h"

namespace
{
unsigned char *s_blob = nullptr;
size_t s_blobBytes = 0;

void setErr(char *err, size_t errCap, const char *msg)
{
    if (err && errCap) snprintf(err, errCap, "%s", msg);
}
}  // namespace

bool lexborEncTablesLoaded(void) { return lxb_encoding_multi_assets_loaded; }

void lexborEncTablesUnload(void)
{
    lxb_encoding_multi_assets_loaded = false;
    if (s_blob)
    {
        psramPreferFree(s_blob);
        s_blob = nullptr;
    }
    s_blobBytes = 0;
}

bool lexborEncTablesLoad(char *err, size_t errCap)
{
    if (lxb_encoding_multi_assets_loaded) return true;

    File f = SD.open(LEXBOR_ENC_TABLES_PATH, FILE_READ);
    if (!f || f.isDirectory())
    {
        if (f) f.close();
        setErr(err, errCap, "encoding tables not on the card");
        return false;
    }
    const size_t size = (size_t)f.size();
    if (size != LEXBOR_TABLES_BLOB_BYTES)
    {
        f.close();
        snprintf(err, errCap, "encoding tables are %u bytes, expected %u",
                 (unsigned)size, (unsigned)LEXBOR_TABLES_BLOB_BYTES);
        return false;
    }

    // The tables are 4-byte aligned inside the blob; PSRAM heap hands back
    // 4-byte aligned blocks, so one buffer serves every pointer.
    unsigned char *buf = (unsigned char *)psramPreferAlloc(size);
    if (!buf)
    {
        f.close();
        setErr(err, errCap, "no memory for the encoding tables");
        return false;
    }
    const size_t got = f.read(buf, size);
    f.close();
    if (got != size)
    {
        psramPreferFree(buf);
        setErr(err, errCap, "short read of the encoding tables");
        return false;
    }

    if (s_blob) psramPreferFree(s_blob);
    s_blob = buf;
    s_blobBytes = size;
    lexborTablesBind(s_blob);
    lxb_encoding_multi_assets_loaded = true;
    printf("[browser] encoding tables bound: %u bytes\n", (unsigned)s_blobBytes);
    return true;
}
