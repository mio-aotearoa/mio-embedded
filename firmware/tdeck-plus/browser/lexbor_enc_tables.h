// SPDX-License-Identifier: GPL-3.0-or-later
//
// Lexbor's legacy encoding tables (Big5, EUC-JP, EUC-KR, GBK, ISO-2022-JP,
// Shift_JIS, gb18030) are not in flash. multi_res.c is compiled out of the build
// and its const arrays become pointers, bound here to one blob read from the
// SD card. scripts/lexbor-tables.py writes both the blob and the offsets.
#pragma once

#include <stddef.h>

// Where the Download app and the Browser's first-use fetch put the blob.
#define LEXBOR_ENC_TABLES_PATH "/browser/lexbor-enc.bin"

// The Browser pulls this once when the blob is missing (or the user taps the
// Download app preset). scripts/assets-release.sh publishes it.
#define LEXBOR_ENC_TABLES_URL \
    "https://github.com/mio-aotearoa/mio-embedded/releases/latest/download/lexbor-enc.bin"

// True once the blob is bound; until then legacy encodings decode as U+FFFD.
bool lexborEncTablesLoaded(void);

// Read the blob from the card, keep it in PSRAM and bind the tables.
// Returns false with a short reason in err (may be null).
bool lexborEncTablesLoad(char *err, size_t errCap);

// Release the PSRAM copy and go back to the U+FFFD fallback.
void lexborEncTablesUnload(void);
