#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "Genome.h"

namespace neuroevo {

// Key-value storage, so the engine does not depend on NVS. On the ESP32 use
// PreferencesStorage.h; on the PC use MemoryStorage.h.
class Storage {
public:
    virtual ~Storage() {}
    virtual bool write(const char* key, const void* data, size_t len) = 0;
    // Returns the stored length (0 if missing); copies at most `cap` bytes.
    virtual size_t read(const char* key, void* data, size_t cap) = 0;
    virtual void clear() = 0;
};

// Everything a champion record needs besides the weights. `meta` is free for
// the application (curriculum phase, generation count...).
struct ChampionMeta {
    uint32_t generations;
    uint8_t phase;
    uint8_t reserved[3];
};

namespace detail {
constexpr uint32_t kMagic = 0x4F56454Eu;   // "NEVO"

struct RecordHeader {
    uint32_t magic;
    uint16_t version;     // application's data version: bump it when the network shape or meaning changes
    uint16_t genomeSize;
    uint32_t checksum;    // over meta + weights
    ChampionMeta meta;
};

uint32_t checksum(const void* a, size_t na, const void* b, size_t nb);
bool writeRecord(Storage& s, const char* key, uint16_t version, const ChampionMeta& meta,
                 const int8_t* w, size_t n);
bool readRecord(Storage& s, const char* key, uint16_t version, ChampionMeta& meta, int8_t* w, size_t n);
}  // namespace detail

// One record per key: header, then the weights. A record is rejected on load
// if its magic, version, size or checksum does not match, so a firmware with
// a different network never loads stale weights.
template <size_t N>
bool saveChampion(Storage& s, const char* key, uint16_t version, const Genome<N>& g, const ChampionMeta& meta) {
    static_assert(N <= 0xFFFF, "genome too large for the record header");
    return detail::writeRecord(s, key, version, meta, g.w, N);
}

template <size_t N>
bool loadChampion(Storage& s, const char* key, uint16_t version, Genome<N>& g, ChampionMeta& meta) {
    if (!detail::readRecord(s, key, version, meta, g.w, N)) return false;
    g.fitness = 0;
    return true;
}

}  // namespace neuroevo
