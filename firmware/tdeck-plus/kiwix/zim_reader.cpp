#include "zim_reader.h"
#include "psram_alloc.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#define ZSTD_STATIC_LINKING_ONLY
#include <zstd.h>

#ifndef fseeko
#define fseeko fseek
#endif

namespace
{
constexpr uint32_t c_zimMagic = 0x044D495Au;
constexpr uint16_t c_direntRedirect = 0xFFFFu;
constexpr uint16_t c_direntLinkTarget = 0xFFFEu;
constexpr uint16_t c_direntDeleted = 0xFFFDu;
constexpr size_t c_maxMimes = 64;
constexpr size_t c_maxCString = 1024;
constexpr size_t c_maxClusterBytes = 16u * 1024u * 1024u;

uint16_t le16(const uint8_t *p) { return (uint16_t)p[0] | ((uint16_t)p[1] << 8); }
uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
uint64_t le64(const uint8_t *p)
{
    return (uint64_t)le32(p) | ((uint64_t)le32(p + 4) << 32);
}

void setError(char *err, size_t cap, const char *fmt, ...)
{
    if (!err || !cap) {
        return;
    }
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(err, cap, fmt, ap);
    va_end(ap);
}

char lower(char c) { return (char)tolower((unsigned char)c); }

void *zstdPsramAlloc(void *, size_t size) { return psramPreferAlloc(size); }
void zstdPsramFree(void *, void *ptr) { psramPreferFree(ptr); }

struct PsramGuard
{
    uint8_t *ptr = nullptr;
    ~PsramGuard() { psramPreferFree(ptr); }
    uint8_t *release()
    {
        uint8_t *p = ptr;
        ptr = nullptr;
        return p;
    }
};

} // namespace

ZimArchive::~ZimArchive() { close(); }

void ZimArchive::close(void)
{
    if (_fp) {
        fclose(_fp);
        _fp = nullptr;
    }
    _path.clear();
    _mimes.clear();
    _entryCount = _clusterCount = 0;
    _major = _minor = 0;
}

bool ZimArchive::readAt(uint64_t off, void *dst, size_t n)
{
    if (!_fp) {
        return false;
    }
    if (off > (uint64_t)INT64_MAX || (sizeof(off_t) == 4 && off > (uint64_t)INT32_MAX)) {
        return false;
    }
    if (fseeko(_fp, (off_t)off, SEEK_SET) != 0) {
        return false;
    }
    return fread(dst, 1, n, _fp) == n;
}

bool ZimArchive::readU16(uint64_t off, uint16_t &v)
{
    uint8_t b[2];
    if (!readAt(off, b, sizeof(b))) {
        return false;
    }
    v = le16(b);
    return true;
}

bool ZimArchive::readU32(uint64_t off, uint32_t &v)
{
    uint8_t b[4];
    if (!readAt(off, b, sizeof(b))) {
        return false;
    }
    v = le32(b);
    return true;
}

bool ZimArchive::readU64(uint64_t off, uint64_t &v)
{
    uint8_t b[8];
    if (!readAt(off, b, sizeof(b))) {
        return false;
    }
    v = le64(b);
    return true;
}

bool ZimArchive::readCString(uint64_t &off, std::string &out)
{
    out.clear();
    for (size_t i = 0; i < c_maxCString; i++) {
        char c = 0;
        if (!readAt(off, &c, 1)) {
            return false;
        }
        off++;
        if (c == '\0') {
            return true;
        }
        out.push_back(c);
    }
    return false;
}

bool ZimArchive::open(const char *path, char *err, size_t errCap)
{
    close();
    _fp = fopen(path, "rb");
    if (!_fp) {
        setError(err, errCap, "cannot open %s", path);
        return false;
    }
    _path = path;

    uint8_t hdr[80];
    if (!readAt(0, hdr, sizeof(hdr))) {
        setError(err, errCap, "short header");
        close();
        return false;
    }
    if (le32(hdr) != c_zimMagic) {
        setError(err, errCap, "not a ZIM archive");
        close();
        return false;
    }
    _major = le16(hdr + 4);
    _minor = le16(hdr + 6);
    if (_major != 5 && _major != 6) {
        setError(err, errCap, "unsupported ZIM version %u", _major);
        close();
        return false;
    }
    _entryCount = le32(hdr + 24);
    _clusterCount = le32(hdr + 28);
    _pathPtrPos = le64(hdr + 32);
    _titlePtrPos = le64(hdr + 40);
    _clusterPtrPos = le64(hdr + 48);
    _mimeListPos = le64(hdr + 56);
    _mainPageIndex = le32(hdr + 64);
    _checksumPos = le64(hdr + 72);

    if (_entryCount == 0 || _clusterCount == 0 || _pathPtrPos == 0 || _clusterPtrPos == 0) {
        setError(err, errCap, "empty or truncated header");
        close();
        return false;
    }

    uint64_t off = _mimeListPos ? _mimeListPos : 80;
    _mimes.clear();
    for (size_t i = 0; i < c_maxMimes; i++) {
        std::string mime;
        if (!readCString(off, mime)) {
            setError(err, errCap, "bad MIME list");
            close();
            return false;
        }
        if (mime.empty()) {
            break;
        }
        _mimes.push_back(mime);
    }
    if (_mimes.empty()) {
        setError(err, errCap, "no MIME types");
        close();
        return false;
    }
    return true;
}

bool ZimArchive::readDirentAt(uint64_t off, ZimEntry &out)
{
    uint8_t fixed[16];
    if (!readAt(off, fixed, sizeof(fixed))) {
        return false;
    }
    out = ZimEntry{};
    out.mime = le16(fixed);
    const uint8_t paramLen = fixed[2];
    out.ns = (char)fixed[3];
    out.revision = le32(fixed + 4);

    uint64_t strOff = off + 16;
    if (out.mime == c_direntRedirect) {
        out.isRedirect = true;
        out.redirectIndex = le32(fixed + 8);
        strOff = off + 12;
    } else if (out.mime == c_direntLinkTarget || out.mime == c_direntDeleted) {
        return false; // deprecated dirents are skipped by the spec
    } else {
        out.cluster = le32(fixed + 8);
        out.blob = le32(fixed + 12);
        if (out.mime < _mimes.size()) {
            out.mimeType = _mimes[out.mime].c_str();
        }
    }

    if (!readCString(strOff, out.path)) {
        return false;
    }
    if (!readCString(strOff, out.title)) {
        return false;
    }
    if (out.title.empty()) {
        out.title = out.path;
    }
    (void)paramLen;
    return true;
}

bool ZimArchive::direntAt(uint32_t index, ZimEntry &out)
{
    if (index >= _entryCount) {
        return false;
    }
    uint64_t off = 0;
    if (!readU64(_pathPtrPos + (uint64_t)index * 8, off)) {
        return false;
    }
    return readDirentAt(off, out);
}

bool ZimArchive::resolve(const ZimEntry &entry, ZimEntry &out, int depth)
{
    if (!entry.isRedirect) {
        out = entry;
        return true;
    }
    if (depth >= 8) {
        return false;
    }
    ZimEntry next;
    if (!direntAt(entry.redirectIndex, next)) {
        return false;
    }
    return resolve(next, out, depth + 1);
}

bool ZimArchive::mainPage(ZimEntry &out)
{
    if (_mainPageIndex == 0xFFFFFFFFu || _mainPageIndex >= _entryCount) {
        return false;
    }
    ZimEntry entry;
    if (!direntAt(_mainPageIndex, entry)) {
        return false;
    }
    return resolve(entry, out);
}

bool ZimArchive::titlePointer(uint32_t titleIndex, uint32_t &entryIndex)
{
    return readU32(_titlePtrPos + (uint64_t)titleIndex * 4, entryIndex);
}

namespace
{
// Byte-order comparison of a title-list entry against a search key, which is
// the order the list itself uses: namespace first, then the title bytes.
int cmpTitleKey(char entryNs, const std::string &entryTitle, char ns, const std::string &key)
{
    if (entryNs != ns) {
        return (unsigned char)entryNs < (unsigned char)ns ? -1 : 1;
    }
    return entryTitle.compare(key);
}

bool startsWithCi(const std::string &title, const std::string &prefix)
{
    if (title.size() < prefix.size()) {
        return false;
    }
    for (size_t i = 0; i < prefix.size(); i++) {
        if (lower(title[i]) != lower(prefix[i])) {
            return false;
        }
    }
    return true;
}

void addVariant(std::vector<std::string> &keys, const std::string &key)
{
    if (key.empty()) {
        return;
    }
    for (const std::string &k : keys) {
        if (k == key) {
            return;
        }
    }
    keys.push_back(key);
}

// The user types on a T-Deck keyboard, so the case they type is not the case
// the archive stored. Each variant is searched with a byte-order lower bound,
// which is the only comparison the title list is actually sorted by.
std::vector<std::string> titleKeys(const char *prefix)
{
    const std::string typed(prefix);
    std::vector<std::string> keys;
    addVariant(keys, typed);

    std::string lowerKey = typed;
    for (char &c : lowerKey) c = lower(c);
    addVariant(keys, lowerKey);

    std::string upperKey = typed;
    for (char &c : upperKey) c = (char)toupper((unsigned char)c);
    addVariant(keys, upperKey);

    std::string capKey = lowerKey;
    if (!capKey.empty()) {
        capKey[0] = (char)toupper((unsigned char)capKey[0]);
    }
    addVariant(keys, capKey);
    return keys;
}
} // namespace

bool ZimArchive::titleEntryAt(uint32_t titleIndex, char &ns, std::string &title, uint32_t &entryIndex)
{
    if (!titlePointer(titleIndex, entryIndex)) {
        return false;
    }
    ZimEntry e;
    if (!direntAt(entryIndex, e)) {
        return false;
    }
    ns = e.ns;
    title = e.title;
    return true;
}

// [lo, hi) is the sub-range of the title list that holds namespace `ns`.
bool ZimArchive::titleNsBounds(char ns, uint32_t &lo, uint32_t &hi)
{
    const unsigned char want = (unsigned char)ns;
    uint32_t a = 0, b = _entryCount;
    while (a < b) {
        const uint32_t mid = a + (b - a) / 2;
        char mns;
        std::string title;
        uint32_t entryIndex = 0;
        if (!titleEntryAt(mid, mns, title, entryIndex)) {
            return false;
        }
        if ((unsigned char)mns < want) {
            a = mid + 1;
        } else {
            b = mid;
        }
    }
    lo = a;
    b = _entryCount;
    while (a < b) {
        const uint32_t mid = a + (b - a) / 2;
        char mns;
        std::string title;
        uint32_t entryIndex = 0;
        if (!titleEntryAt(mid, mns, title, entryIndex)) {
            return false;
        }
        if ((unsigned char)mns <= want) {
            a = mid + 1;
        } else {
            b = mid;
        }
    }
    hi = a;
    return lo < hi;
}

// First index in [lo, hi) whose (namespace, title) is not < (ns, key).
uint32_t ZimArchive::titleLowerBound(char ns, const std::string &key, uint32_t lo, uint32_t hi)
{
    while (lo < hi) {
        const uint32_t mid = lo + (hi - lo) / 2;
        char mns;
        std::string title;
        uint32_t entryIndex = 0;
        if (!titleEntryAt(mid, mns, title, entryIndex)) {
            return hi;
        }
        if (cmpTitleKey(mns, title, ns, key) < 0) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return lo;
}

std::vector<ZimEntry> ZimArchive::searchTitles(const char *prefix, size_t limit)
{
    std::vector<ZimEntry> results;
    if (!isOpen() || !prefix || !*prefix || _titlePtrPos == 0) {
        return results;
    }

    // Titles are grouped by namespace, and articles all live in one of them.
    // Take it from the main page when there is one, and always try the classic
    // article namespaces so archives without a main page still search.
    std::vector<char> namespaces;
    ZimEntry main;
    if (mainPage(main)) {
        namespaces.push_back(main.ns);
    }
    for (char ns : {'A', 'C'}) {
        bool known = false;
        for (char n : namespaces) {
            if (n == ns) {
                known = true;
            }
        }
        if (!known) {
            namespaces.push_back(ns);
        }
    }

    const std::vector<std::string> keys = titleKeys(prefix);
    std::vector<uint32_t> seen;
    for (char ns : namespaces) {
        uint32_t lo = 0, hi = 0;
        if (!titleNsBounds(ns, lo, hi)) {
            continue;
        }
        for (const std::string &key : keys) {
            for (uint32_t i = titleLowerBound(ns, key, lo, hi); i < hi; i++) {
                char mns;
                std::string title;
                uint32_t entryIndex = 0;
                if (!titleEntryAt(i, mns, title, entryIndex)) {
                    break;
                }
                // Entries are byte-sorted, so the first title that no longer
                // matches the key ends this run of matches.
                if (mns != ns || !startsWithCi(title, key)) {
                    break;
                }
                bool dup = false;
                for (uint32_t s : seen) {
                    if (s == entryIndex) {
                        dup = true;
                        break;
                    }
                }
                if (dup) {
                    continue;
                }
                seen.push_back(entryIndex);

                ZimEntry e;
                if (direntAt(entryIndex, e)) {
                    ZimEntry resolved;
                    if (resolve(e, resolved) && !resolved.isRedirect) {
                        results.push_back(resolved);
                    }
                }
                if (results.size() >= limit) {
                    return results;
                }
            }
        }
    }
    return results;
}

bool ZimArchive::findByTitle(const char *prefix, ZimEntry &out)
{
    auto results = searchTitles(prefix, 1);
    if (results.empty()) {
        return false;
    }
    return resolve(results[0], out);
}

bool ZimArchive::findByPath(const char *fullPath, ZimEntry &out)
{
    if (!fullPath || fullPath[0] == '\0' || fullPath[1] != '/')
    {
        return false;
    }
    const char ns = fullPath[0];
    const char *path = fullPath + 2;

    // The path pointer list is sorted by (namespace, path).
    uint32_t lo = 0, hi = _entryCount;
    while (lo < hi)
    {
        const uint32_t mid = lo + (hi - lo) / 2;
        ZimEntry e;
        if (!direntAt(mid, e))
        {
            return false;
        }
        int cmp;
        if (e.ns != ns)
        {
            cmp = (unsigned char)e.ns < (unsigned char)ns ? -1 : 1;
        }
        else
        {
            cmp = strcmp(e.path.c_str(), path);
        }
        if (cmp == 0)
        {
            out = e;
            return true;
        }
        if (cmp < 0)
        {
            lo = mid + 1;
        }
        else
        {
            hi = mid;
        }
    }
    return false;
}

bool ZimArchive::readClusterPsram(uint32_t cluster, uint8_t **outData, size_t *outLen,
                                  bool &extended, char *err, size_t errCap)
{
    *outData = nullptr;
    *outLen = 0;
    extended = false;

    if (cluster >= _clusterCount) {
        setError(err, errCap, "cluster %u out of range", cluster);
        return false;
    }
    uint64_t start = 0, next = 0;
    if (!readU64(_clusterPtrPos + (uint64_t)cluster * 8, start)) {
        setError(err, errCap, "cluster pointer unreadable");
        return false;
    }
    if (cluster + 1 < _clusterCount) {
        if (!readU64(_clusterPtrPos + (uint64_t)(cluster + 1) * 8, next)) {
            setError(err, errCap, "cluster pointer unreadable");
            return false;
        }
    } else {
        next = _checksumPos;
    }
    if (next <= start + 1) {
        setError(err, errCap, "empty cluster");
        return false;
    }
    size_t compressedLen = (size_t)(next - start - 1);
    if (compressedLen > c_maxClusterBytes) {
        setError(err, errCap, "cluster too large (%u bytes)", (unsigned)compressedLen);
        return false;
    }

    uint8_t info = 0;
    if (!readAt(start, &info, 1)) {
        setError(err, errCap, "cluster header unreadable");
        return false;
    }
    const uint8_t compression = info & 0x0F;
    extended = (info & 0x10) != 0;

    if (compression == 0 || compression == 1) {
        PsramGuard raw;
        raw.ptr = (uint8_t *)psramPreferAlloc(compressedLen);
        if (!raw.ptr) {
            setError(err, errCap, "out of memory for cluster");
            return false;
        }
        if (!readAt(start + 1, raw.ptr, compressedLen)) {
            setError(err, errCap, "cluster read failed");
            return false;
        }
        *outData = raw.release();
        *outLen = compressedLen;
        return true;
    }

    if (compression != 5) {
        setError(err, errCap,
                 compression == 4 ? "cluster is LZMA2/XZ (re-export the ZIM with zstd)"
                                  : "unknown cluster compression %u",
                 compression);
        return false;
    }

    PsramGuard compressed;
    compressed.ptr = (uint8_t *)psramPreferAlloc(compressedLen);
    if (!compressed.ptr) {
        setError(err, errCap, "out of memory for compressed cluster");
        return false;
    }
    if (!readAt(start + 1, compressed.ptr, compressedLen)) {
        setError(err, errCap, "cluster read failed");
        return false;
    }

    // Keep ZSTD_DCtx (~128 KB) in PSRAM rather than internal DRAM.
    const ZSTD_customMem customMem = {zstdPsramAlloc, zstdPsramFree, nullptr};
    ZSTD_DCtx *dctx = ZSTD_createDCtx_advanced(customMem);
    if (!dctx) {
        setError(err, errCap, "out of memory for zstd decoder");
        return false;
    }

    unsigned long long frameSize = ZSTD_getFrameContentSize(compressed.ptr, compressedLen);
    if (frameSize == ZSTD_CONTENTSIZE_ERROR) {
        ZSTD_freeDCtx(dctx);
        setError(err, errCap, "invalid zstd frame");
        return false;
    }

    if (frameSize != ZSTD_CONTENTSIZE_UNKNOWN) {
        if (frameSize > c_maxClusterBytes) {
            ZSTD_freeDCtx(dctx);
            setError(err, errCap, "decompressed cluster too large");
            return false;
        }
        PsramGuard decoded;
        decoded.ptr = (uint8_t *)psramPreferAlloc((size_t)frameSize);
        if (!decoded.ptr) {
            ZSTD_freeDCtx(dctx);
            setError(err, errCap, "out of memory for cluster");
            return false;
        }
        size_t rc = ZSTD_decompressDCtx(dctx, decoded.ptr, (size_t)frameSize, compressed.ptr,
                                        compressedLen);
        ZSTD_freeDCtx(dctx);
        if (ZSTD_isError(rc)) {
            setError(err, errCap, "zstd: %s", ZSTD_getErrorName(rc));
            return false;
        }
        *outData = decoded.release();
        *outLen = rc;
        return true;
    }

    // Streaming decompression for libzim archives whose zstd frame omits the
    // content size header (ZSTD_CONTENTSIZE_UNKNOWN).
    size_t cap = compressedLen * 4;
    if (cap < 64 * 1024) cap = 64 * 1024;
    if (cap > c_maxClusterBytes) cap = c_maxClusterBytes;
    PsramGuard decoded;
    decoded.ptr = (uint8_t *)psramPreferAlloc(cap);
    if (!decoded.ptr) {
        ZSTD_freeDCtx(dctx);
        setError(err, errCap, "out of memory for cluster");
        return false;
    }
    ZSTD_inBuffer in = {compressed.ptr, compressedLen, 0};
    size_t total = 0;
    while (in.pos < in.size) {
        if (total == cap) {
            if (cap >= c_maxClusterBytes) {
                ZSTD_freeDCtx(dctx);
                setError(err, errCap, "decompressed cluster too large");
                return false;
            }
            size_t nextCap = cap * 2;
            if (nextCap > c_maxClusterBytes) nextCap = c_maxClusterBytes;
            uint8_t *grown = (uint8_t *)psramPreferRealloc(decoded.ptr, nextCap);
            if (!grown) {
                ZSTD_freeDCtx(dctx);
                setError(err, errCap, "out of memory for cluster");
                return false;
            }
            decoded.ptr = grown;
            cap = nextCap;
        }
        ZSTD_outBuffer outBuf = {decoded.ptr + total, cap - total, 0};
        size_t rc = ZSTD_decompressStream(dctx, &outBuf, &in);
        if (ZSTD_isError(rc)) {
            ZSTD_freeDCtx(dctx);
            setError(err, errCap, "zstd: %s", ZSTD_getErrorName(rc));
            return false;
        }
        total += outBuf.pos;
        if (rc == 0) break;
    }
    ZSTD_freeDCtx(dctx);
    *outData = decoded.release();
    *outLen = total;
    return true;
}

bool ZimArchive::readBlobPsram(const ZimEntry &entry, uint8_t **outData, size_t *outLen,
                               size_t maxBytes, char *err, size_t errCap)
{
    *outData = nullptr;
    *outLen = 0;
    if (entry.isRedirect) {
        setError(err, errCap, "redirect entry has no blob");
        return false;
    }

    PsramGuard cluster;
    size_t clusterLen = 0;
    bool ext = false;
    if (!readClusterPsram(entry.cluster, &cluster.ptr, &clusterLen, ext, err, errCap)) {
        return false;
    }
    if (ext && _major != 6) {
        setError(err, errCap, "extended cluster in a v5 archive");
        return false;
    }

    // Blob offsets are the first bytes of the decompressed cluster.
    const size_t offsetSize = ext ? 8 : 4;
    auto readOffset = [&](size_t index, uint64_t &value) -> bool {
        size_t pos = index * offsetSize;
        if (pos + offsetSize > clusterLen) {
            return false;
        }
        value = ext ? le64(cluster.ptr + pos) : le32(cluster.ptr + pos);
        return true;
    };

    uint64_t first = 0;
    if (!readOffset(0, first) || first < offsetSize) {
        setError(err, errCap, "bad blob offset table");
        return false;
    }
    // offset_0 = (blobCount + 1) * offsetSize, so the last entry is the
    // sentinel end-of-data offset.
    const uint64_t offsetCount = first / offsetSize;
    const uint64_t blobCount = offsetCount ? offsetCount - 1 : 0;
    if (blobCount == 0 || entry.blob >= blobCount) {
        setError(err, errCap, "blob %u/%u out of range", entry.blob, (unsigned)blobCount);
        return false;
    }
    uint64_t begin = 0, end = 0;
    if (!readOffset(entry.blob, begin) || !readOffset((size_t)entry.blob + 1, end)) {
        setError(err, errCap, "blob offset unreadable");
        return false;
    }
    if (end < begin || end > clusterLen) {
        setError(err, errCap, "blob bounds invalid");
        return false;
    }
    const size_t blobLen = (size_t)(end - begin);
    if (maxBytes && blobLen > maxBytes) {
        setError(err, errCap, "article too large (%u KB)", (unsigned)(blobLen / 1024));
        return false;
    }
    uint8_t *copy = (uint8_t *)psramPreferAlloc(blobLen ? blobLen : 1);
    if (!copy) {
        setError(err, errCap, "out of memory for article");
        return false;
    }
    if (blobLen) {
        memcpy(copy, cluster.ptr + begin, blobLen);
    }
    *outData = copy;
    *outLen = blobLen;
    return true;
}

bool ZimArchive::readBlob(const ZimEntry &entry, std::vector<uint8_t> &out, char *err, size_t errCap)
{
    out.clear();
    uint8_t *buf = nullptr;
    size_t len = 0;
    if (!readBlobPsram(entry, &buf, &len, 0, err, errCap)) {
        return false;
    }
    out.assign(buf, buf + len);
    psramPreferFree(buf);
    return true;
}
