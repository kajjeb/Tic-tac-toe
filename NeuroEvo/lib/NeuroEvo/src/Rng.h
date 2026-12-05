#pragma once
#include <stdint.h>

namespace neuroevo {

// Small seedable generator (xoshiro128**). Seedable so that runs can be
// replayed on the PC and compared across seeds; the firmware seeds it from
// the hardware RNG.
class Rng {
public:
    explicit Rng(uint32_t seed = 1) { reseed(seed); }

    void reseed(uint32_t seed) {
        // splitmix32 spreads a small seed over the whole state, which must not be all zero
        for (int i = 0; i < 4; i++) {
            seed += 0x9E3779B9u;
            uint32_t z = seed;
            z = (z ^ (z >> 16)) * 0x85EBCA6Bu;
            z = (z ^ (z >> 13)) * 0xC2B2AE35u;
            s_[i] = z ^ (z >> 16);
        }
    }

    uint32_t next() {
        uint32_t result = rotl(s_[1] * 5, 7) * 9;
        uint32_t t = s_[1] << 9;
        s_[2] ^= s_[0];
        s_[3] ^= s_[1];
        s_[1] ^= s_[2];
        s_[0] ^= s_[3];
        s_[2] ^= t;
        s_[3] = rotl(s_[3], 11);
        return result;
    }

    // Uniform in [0, n). Multiply-shift instead of modulo: no division, negligible bias.
    uint32_t below(uint32_t n) { return (uint32_t)(((uint64_t)next() * n) >> 32); }

    // Uniform in [lo, hi), the same convention as Arduino's random(lo, hi).
    int32_t range(int32_t lo, int32_t hi) {
        return hi > lo ? lo + (int32_t)below((uint32_t)(hi - lo)) : lo;
    }

private:
    static uint32_t rotl(uint32_t x, int k) { return (x << k) | (x >> (32 - k)); }
    uint32_t s_[4];
};

}  // namespace neuroevo
