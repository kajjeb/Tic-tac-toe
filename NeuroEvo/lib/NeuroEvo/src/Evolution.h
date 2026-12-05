#pragma once
#include <stddef.h>
#include <stdint.h>

#include "Genome.h"
#include "Rng.h"

namespace neuroevo {

// Elitist (MU + LAMBDA) evolution strategy: each generation mutates random
// parents into LAMBDA children, scores them, and keeps the best MU of
// parents and children together. On equal fitness a child beats a parent,
// so the search can drift across flat regions instead of freezing.
//
// The engine knows nothing about the task. Fitness is a callback; anything it
// needs (solved tables, scenarios, curriculum phase) travels in `ctx`.
template <size_t N, int MU = 8, int LAMBDA = 32>
class Evolution {
public:
    using G = Genome<N>;
    using FitnessFn = int32_t (*)(const G&, void* ctx);
    using InitFn = void (*)(G&, Rng&, void* ctx);   // random start for one genome
    using TickFn = void (*)(void* ctx);              // called between evaluations (keyboard, watchdog)

    Evolution(FitnessFn fitness, void* ctx, Rng& rng, InitFn init = nullptr)
        : fitness_(fitness), ctx_(ctx), rng_(rng), init_(init) {}

    void setMutation(const MutationConfig& cfg) { mutation_ = &cfg; }
    void setTick(TickFn tick) { tick_ = tick; }

    // seed == nullptr: random start. Otherwise parent 0 is the seed and the
    // other parents are mutated copies of it (resume from a saved champion).
    void init(const G* seed = nullptr) {
        for (int i = 0; i < MU; i++) {
            if (seed) {
                parents_[i] = *seed;
                if (i > 0) mutate(parents_[i], rng_, *mutation_);
            } else if (init_) {
                init_(parents_[i], rng_, ctx_);
            } else {
                randomize(parents_[i], rng_);
            }
        }
        reevaluate();
    }

    // Re-score the parents, e.g. after the fitness function changed (curriculum phase).
    // Resets the improvement tracking, since old and new scores are not comparable.
    void reevaluate() {
        for (int i = 0; i < MU; i++) parents_[i].fitness = fitness_(parents_[i], ctx_);
        sortParents();
        bestEver_ = parents_[0].fitness;
        lastImproveGen_ = gens_;
    }

    // One generation. Returns true when the champion improved on the best seen so far.
    bool step() {
        for (int i = 0; i < LAMBDA; i++) {
            pool_[i] = parents_[rng_.range(0, MU)];
            mutate(pool_[i], rng_, *mutation_);
            pool_[i].fitness = fitness_(pool_[i], ctx_);
            if (tick_) tick_(ctx_);
        }
        for (int i = 0; i < MU; i++) pool_[LAMBDA + i] = parents_[i];

        // Stable sort of indices; children come first so they win ties.
        int idx[LAMBDA + MU];
        for (int i = 0; i < LAMBDA + MU; i++) idx[i] = i;
        for (int i = 1; i < LAMBDA + MU; i++) {
            int x = idx[i], j = i - 1;
            while (j >= 0 && pool_[idx[j]].fitness < pool_[x].fitness) { idx[j + 1] = idx[j]; j--; }
            idx[j + 1] = x;
        }
        for (int i = 0; i < MU; i++) parents_[i] = pool_[idx[i]];
        gens_++;

        if (parents_[0].fitness > bestEver_) {
            bestEver_ = parents_[0].fitness;
            lastImproveGen_ = gens_;
            return true;
        }
        return false;
    }

    const G& champion() const { return parents_[0]; }
    const G& parent(int i) const { return parents_[i]; }
    uint32_t generations() const { return gens_; }
    void setGenerations(uint32_t g) { gens_ = g; lastImproveGen_ = g; }   // when resuming from flash
    uint32_t generationsSinceImprovement() const { return gens_ - lastImproveGen_; }
    int32_t bestFitness() const { return bestEver_; }

private:
    void sortParents() {   // descending, stable
        for (int i = 1; i < MU; i++) {
            G x = parents_[i];
            int j = i - 1;
            while (j >= 0 && parents_[j].fitness < x.fitness) { parents_[j + 1] = parents_[j]; j--; }
            parents_[j + 1] = x;
        }
    }

    FitnessFn fitness_;
    void* ctx_;
    Rng& rng_;
    InitFn init_;
    TickFn tick_ = nullptr;
    const MutationConfig* mutation_ = &defaultMutation();

    G parents_[MU];
    G pool_[LAMBDA + MU];
    uint32_t gens_ = 0;
    uint32_t lastImproveGen_ = 0;
    int32_t bestEver_ = 0;
};

}  // namespace neuroevo
