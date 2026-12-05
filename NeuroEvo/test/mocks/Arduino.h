#pragma once
// Minimal Arduino core for compiling sketches on the PC (test harness only).
// random() draws from mock::rng, the engine's own generator, so a sketch and
// the library can be replayed from the same seed and compared.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <chrono>

#include <Rng.h>

namespace mock {
inline neuroevo::Rng rng(1);
inline uint32_t fakeMillisOffset = 0;   // tests can advance time
}  // namespace mock

inline long random(long hi) { return mock::rng.range(0, (int32_t)hi); }
inline long random(long lo, long hi) { return mock::rng.range((int32_t)lo, (int32_t)hi); }

inline uint32_t millis() {
    using namespace std::chrono;
    static const auto t0 = steady_clock::now();
    return (uint32_t)duration_cast<milliseconds>(steady_clock::now() - t0).count() + mock::fakeMillisOffset;
}
inline uint32_t esp_random() { return mock::rng.next(); }
inline void delay(uint32_t) {}
inline void yield() {}
