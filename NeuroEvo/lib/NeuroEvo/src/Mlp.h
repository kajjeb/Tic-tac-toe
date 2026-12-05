#pragma once
#include <stddef.h>
#include <stdint.h>

#include "Genome.h"
#include "Rng.h"

namespace neuroevo {

// IN -> HIDDEN (ReLU) -> OUT network over int8 parameters with int32 sums.
//
// Parameter layout is neuron by neuron: each hidden neuron's IN weights then
// its bias, then each output neuron's HIDDEN weights then its bias. Mutation
// walks the genome in that order, which keeps the random-draw sequence of the
// original Tic-Tac-Toe sketch (and so its results for a given seed).
template <int IN, int HIDDEN, int OUT>
struct Mlp {
    static constexpr int kIn = IN, kHidden = HIDDEN, kOut = OUT;
    static constexpr size_t kHiddenStride = IN + 1;
    static constexpr size_t kOutStride = HIDDEN + 1;
    static constexpr size_t kOutBase = (size_t)HIDDEN * kHiddenStride;
    static constexpr size_t kParams = kOutBase + (size_t)OUT * kOutStride;
    using G = Genome<kParams>;

    // Worst case with int8 inputs and weights must fit in int32; int16 overflowed in the original sketch.
    static constexpr int64_t kMaxHidden = (int64_t)IN * 127 * 127 + 127;
    static_assert(kMaxHidden * HIDDEN * 127 + 127 < INT32_MAX,
                  "network too wide for int32 sums: scale the hidden layer down");
    static_assert(OUT <= 32, "outMask is 32 bits");

    static int8_t& hiddenWeight(G& g, int h, int i) { return g.w[h * kHiddenStride + i]; }
    static int8_t& hiddenBias(G& g, int h) { return g.w[h * kHiddenStride + IN]; }
    static int8_t& outWeight(G& g, int o, int h) { return g.w[kOutBase + o * kOutStride + h]; }
    static int8_t& outBias(G& g, int o) { return g.w[kOutBase + o * kOutStride + HIDDEN]; }

    // Fills out[OUT]. Outputs whose bit is clear in outMask are skipped (left
    // untouched), e.g. occupied squares, which saves work on small chips.
    static void forward(const G& g, const int8_t* in, int32_t* out, uint32_t outMask = 0xFFFFFFFFu) {
        int32_t hidden[HIDDEN];
        const int8_t* p = g.w;
        for (int h = 0; h < HIDDEN; h++, p += kHiddenStride) {
            int32_t s = p[IN];
            for (int i = 0; i < IN; i++)
                if (in[i]) s += (int32_t)p[i] * in[i];   // inputs are often sparse 0/1
            hidden[h] = s > 0 ? s : 0;
        }
        for (int o = 0; o < OUT; o++, p += kOutStride) {
            if (!(outMask & (1u << o))) continue;
            int32_t s = p[HIDDEN];
            for (int h = 0; h < HIDDEN; h++) s += hidden[h] * (int32_t)p[h];
            out[o] = s;
        }
    }

    // Same result as forward() when every input is 0 or 1, given only the
    // indices of the inputs that are 1. Board games have few pieces on the
    // board, so this skips most of the first layer: the evaluation is the
    // inner loop of training.
    static void forwardBinary(const G& g, const uint8_t* active, int numActive, int32_t* out,
                              uint32_t outMask = 0xFFFFFFFFu) {
        int32_t hidden[HIDDEN];
        const int8_t* p = g.w;
        for (int h = 0; h < HIDDEN; h++, p += kHiddenStride) {
            int32_t s = p[IN];
            for (int k = 0; k < numActive; k++) s += p[active[k]];
            hidden[h] = s > 0 ? s : 0;
        }
        for (int o = 0; o < OUT; o++, p += kOutStride) {
            if (!(outMask & (1u << o))) continue;
            int32_t s = p[HIDDEN];
            for (int h = 0; h < HIDDEN; h++) s += hidden[h] * (int32_t)p[h];
            out[o] = s;
        }
    }

    // Weights in +-weightLimit, biases in +-biasLimit, drawn in layout order.
    static void randomize(G& g, Rng& rng, int weightLimit = 16, int biasLimit = 8) {
        for (int h = 0; h < HIDDEN; h++) {
            for (int i = 0; i < IN; i++) hiddenWeight(g, h, i) = (int8_t)rng.range(-weightLimit, weightLimit + 1);
            hiddenBias(g, h) = (int8_t)rng.range(-biasLimit, biasLimit + 1);
        }
        for (int o = 0; o < OUT; o++) {
            for (int h = 0; h < HIDDEN; h++) outWeight(g, o, h) = (int8_t)rng.range(-weightLimit, weightLimit + 1);
            outBias(g, o) = (int8_t)rng.range(-biasLimit, biasLimit + 1);
        }
        g.fitness = 0;
    }
};

}  // namespace neuroevo
