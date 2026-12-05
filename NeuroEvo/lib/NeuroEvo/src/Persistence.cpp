#include "Persistence.h"

#include <stdlib.h>

namespace neuroevo {
namespace detail {

// FNV-1a: tiny and good enough to catch truncated or half-written records.
uint32_t checksum(const void* a, size_t na, const void* b, size_t nb) {
    uint32_t h = 2166136261u;
    const uint8_t* p = (const uint8_t*)a;
    for (size_t i = 0; i < na; i++) h = (h ^ p[i]) * 16777619u;
    p = (const uint8_t*)b;
    for (size_t i = 0; i < nb; i++) h = (h ^ p[i]) * 16777619u;
    return h;
}

bool writeRecord(Storage& s, const char* key, uint16_t version, const ChampionMeta& meta,
                 const int8_t* w, size_t n) {
    size_t total = sizeof(RecordHeader) + n;
    uint8_t* buf = (uint8_t*)malloc(total);
    if (!buf) return false;
    RecordHeader h;
    memset(&h, 0, sizeof(h));
    h.magic = kMagic;
    h.version = version;
    h.genomeSize = (uint16_t)n;
    h.meta = meta;
    h.checksum = checksum(&h.meta, sizeof(h.meta), w, n);
    memcpy(buf, &h, sizeof(h));
    memcpy(buf + sizeof(h), w, n);
    bool ok = s.write(key, buf, total);
    free(buf);
    return ok;
}

bool readRecord(Storage& s, const char* key, uint16_t version, ChampionMeta& meta, int8_t* w, size_t n) {
    size_t total = sizeof(RecordHeader) + n;
    uint8_t* buf = (uint8_t*)malloc(total);
    if (!buf) return false;
    bool ok = false;
    // Read into a scratch buffer so a bad record never overwrites the caller's genome.
    if (s.read(key, buf, total) == total) {
        RecordHeader h;
        memcpy(&h, buf, sizeof(h));
        const int8_t* rw = (const int8_t*)(buf + sizeof(h));
        if (h.magic == kMagic && h.version == version && h.genomeSize == n &&
            h.checksum == checksum(&h.meta, sizeof(h.meta), rw, n)) {
            meta = h.meta;
            memcpy(w, rw, n);
            ok = true;
        }
    }
    free(buf);
    return ok;
}

}  // namespace detail
}  // namespace neuroevo
