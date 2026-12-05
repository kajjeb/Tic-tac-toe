#pragma once
#include <stddef.h>
#include <stdint.h>

#include "Rng.h"

namespace neuroevo {

// int8 is enough for these networks; the limit is symmetric so negation never overflows.
constexpr int kWeightLimit = 127;

inline int8_t clampWeight(int v) {
    if (v > kWeightLimit) return kWeightLimit;
    if (v < -kWeightLimit) return -kWeightLimit;
    return (int8_t)v;
}

// A flat array of int8 parameters plus its fitness. The engine never looks
// inside: the meaning of each byte belongs to whoever decodes it (e.g. Mlp).
template <size_t N>
struct Genome {
    static constexpr size_t kSize = N;
    int8_t w[N];
    int32_t fitness;
};

// Each child picks one step size and one mutation rate, so the population
// mixes small tweaks with large jumps. Step size 1 made results worse in the
// Tic-Tac-Toe runs, so it is not in the default set.
struct MutationConfig {
    const int* steps;          // how far a changed weight moves, +-step
    int numSteps;
    const int* permille;       // share of weights changed, in 1/1000
    int numPermille;
};

inline const MutationConfig& defaultMutation() {
    static const int kSteps[] = {2, 4, 8, 16};
    static const int kPermille[] = {5, 10, 20, 50, 100};
    static const MutationConfig cfg = {kSteps, 4, kPermille, 5};
    return cfg;
}

// Walks the genome in order. The random draws are made in a fixed sequence,
// so a run is reproducible from its seed.
template <size_t N>
void mutate(Genome<N>& g, Rng& rng, const MutationConfig& cfg = defaultMutation()) {
    int r = cfg.steps[rng.range(0, cfg.numSteps)];
    int pm = cfg.permille[rng.range(0, cfg.numPermille)];
    for (size_t i = 0; i < N; i++)
        if (rng.range(0, 1000) < pm) g.w[i] = clampWeight(g.w[i] + rng.range(-r, r + 1));
    g.fitness = 0;   // stale once the weights change
}

template <size_t N>
void randomize(Genome<N>& g, Rng& rng, int limit = 16) {
    for (size_t i = 0; i < N; i++) g.w[i] = (int8_t)rng.range(-limit, limit + 1);
    g.fitness = 0;
}

}  // namespace neuroevo
