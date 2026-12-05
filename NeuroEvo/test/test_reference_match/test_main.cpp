// The library port must reproduce the original Cardputer sketch exactly.
//
// The sketch itself is compiled here against the mock Arduino, M5Cardputer
// and Preferences headers in test/mocks. Both sides draw from mock::rng, so
// with the same seed they must make the same random draws in the same order
// and end with byte-identical populations.
#include <NeuroEvo.h>
#include <TicTacToe.h>
#include <unity.h>

#include <chrono>

#include "../../reference/TicTacToe_ANN_M5StackV3_learning.ino"

static ttt::Context ctx;

void setUp() {}
void tearDown() {}

// Sketch layout (w1[16][18], b1[16], w2[9][16], b2[9]) to the library's
// neuron-by-neuron layout.
static ttt::Genome toLibrary(const ::Genome& s) {
    ttt::Genome g;
    for (int h = 0; h < HIDDEN_SIZE; h++) {
        for (int i = 0; i < INPUT_SIZE; i++) ttt::Net::hiddenWeight(g, h, i) = s.w1[h][i];
        ttt::Net::hiddenBias(g, h) = s.b1[h];
    }
    for (int o = 0; o < OUTPUT_SIZE; o++) {
        for (int h = 0; h < HIDDEN_SIZE; h++) ttt::Net::outWeight(g, o, h) = s.w2[o][h];
        ttt::Net::outBias(g, o) = s.b2[o];
    }
    g.fitness = s.fitness;
    return g;
}

static void assertSamePopulation(const ttt::Evo& evo, const char* where) {
    char msg[96];
    for (int i = 0; i < MU; i++) {
        ttt::Genome ref = toLibrary(par[i]);
        snprintf(msg, sizeof msg, "%s, parent %d: fitness", where, i);
        TEST_ASSERT_EQUAL_INT32_MESSAGE(ref.fitness, evo.parent(i).fitness, msg);
        snprintf(msg, sizeof msg, "%s, parent %d: weights", where, i);
        TEST_ASSERT_EQUAL_MEMORY_MESSAGE(ref.w, evo.parent(i).w, ttt::Net::kParams, msg);
    }
}

static double secondsSince(std::chrono::steady_clock::time_point t0) {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
}

// Same scores and same move choices for many random networks.
static void test_scores_and_moves_match() {
    for (int k = 0; k < 200; k++) {
        ::Genome s;
        random_genome(s);
        ttt::Genome g = toLibrary(s);
        TEST_ASSERT_EQUAL_INT(mm_score(s), ttt::defenceScore(g, ctx));
        TEST_ASSERT_EQUAL_INT(rand_score(s), ttt::randomScore(g, ctx));
        int8_t b[9] = {1, 0, -1, 0, 0, 0, 0, 0, 0};
        int8_t a[9], c[9];
        int na = net_tied_moves(s, b, 1, a), nc = ttt::netTiedMoves(g, b, 1, c);
        TEST_ASSERT_EQUAL_INT(na, nc);
        TEST_ASSERT_EQUAL_INT8_ARRAY(a, c, na);
    }
}

static void runBoth(uint32_t seed, int generations, const ::Genome* refSeed, int startPhase) {
    char where[48];

    // --- reference sketch
    mock::rng.reseed(seed);
    phase = startPhase;
    gens = 0;
    auto t0 = std::chrono::steady_clock::now();
    init_population(refSeed);
    for (int i = 0; i < generations; i++) run_generation();
    double tRef = secondsSince(t0);
    int refPhase = phase;

    // --- library
    mock::rng.reseed(seed);
    ctx.phase = startPhase;
    ttt::Evo evo(ttt::fitness, &ctx, mock::rng, ttt::randomInit);
    t0 = std::chrono::steady_clock::now();
    if (refSeed) {
        ttt::Genome libSeed = toLibrary(*refSeed);
        evo.init(&libSeed);
    } else {
        evo.init();
    }
    for (int i = 0; i < generations; i++) {
        evo.step();
        ttt::maybeAdvancePhase(evo, ctx);
    }
    double tLib = secondsSince(t0);

    snprintf(where, sizeof where, "seed %u, %d gens", (unsigned)seed, generations);
    char msg[160];
    snprintf(msg, sizeof msg, "%s: champion %ld vs %ld, phase %d vs %d; PC speed %.0f vs %.0f gens/s (sketch vs library)",
             where, (long)par[0].fitness, (long)evo.champion().fitness, refPhase, ctx.phase, generations / tRef,
             generations / tLib);
    TEST_MESSAGE(msg);
    TEST_ASSERT_EQUAL_INT(refPhase, ctx.phase);
    TEST_ASSERT_EQUAL_UINT32(gens, evo.generations());
    TEST_ASSERT_EQUAL_UINT32(gens - last_improve_gen, evo.generationsSinceImprovement());
    assertSamePopulation(evo, where);
}

static void test_training_from_scratch_matches() {
    runBoth(1, 150, nullptr, 1);
    runBoth(4, 150, nullptr, 1);
}

// Resume from a champion, already in phase 2: covers seeded init and the attack score.
static void test_resume_in_phase_two_matches() {
    ::Genome champion = par[0];   // left over from the previous test
    runBoth(7, 60, &champion, 2);
}

int main() {
    build_minimax_table();
    ttt::setup(ctx);
    UNITY_BEGIN();
    RUN_TEST(test_scores_and_moves_match);
    RUN_TEST(test_training_from_scratch_matches);
    RUN_TEST(test_resume_in_phase_two_matches);
    return UNITY_END();
}
