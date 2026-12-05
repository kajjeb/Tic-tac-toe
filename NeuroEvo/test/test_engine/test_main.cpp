// Engine tests: no game knowledge, no hardware.
#include <MemoryStorage.h>
#include <NeuroEvo.h>
#include <unity.h>

using namespace neuroevo;

void setUp() {}
void tearDown() {}

// --- Rng ---------------------------------------------------------------------

static void test_rng_is_reproducible_and_in_range() {
    Rng a(42), b(42), c(43);
    bool differs = false;
    for (int i = 0; i < 1000; i++) {
        int32_t x = a.range(-5, 6);
        TEST_ASSERT_EQUAL_INT32(x, b.range(-5, 6));
        TEST_ASSERT_TRUE(x >= -5 && x <= 5);
        if (x != c.range(-5, 6)) differs = true;
    }
    TEST_ASSERT_TRUE(differs);
    TEST_ASSERT_EQUAL_INT32(7, a.range(7, 7));   // empty range returns lo, like Arduino
}

static void test_rng_covers_every_value() {
    Rng r(1);
    int hits[9] = {0};
    for (int i = 0; i < 9000; i++) hits[r.below(9)]++;
    for (int i = 0; i < 9; i++) TEST_ASSERT_INT_WITHIN(150, 1000, hits[i]);
}

// --- Genome and mutation -------------------------------------------------------

static void test_clamp_is_symmetric() {
    TEST_ASSERT_EQUAL_INT8(127, clampWeight(200));
    TEST_ASSERT_EQUAL_INT8(-127, clampWeight(-200));   // not -128, so negation never overflows
    TEST_ASSERT_EQUAL_INT8(-3, clampWeight(-3));
}

static void test_mutation_stays_clamped_and_changes_something() {
    Rng r(3);
    Genome<200> g;
    for (int i = 0; i < 200; i++) g.w[i] = (i % 2) ? 127 : -127;
    Genome<200> before = g;
    for (int k = 0; k < 50; k++) mutate(g, r);
    int changed = 0;
    for (int i = 0; i < 200; i++) {
        TEST_ASSERT_TRUE(g.w[i] >= -127 && g.w[i] <= 127);
        if (g.w[i] != before.w[i]) changed++;
    }
    TEST_ASSERT_TRUE(changed > 0);
}

// --- Mlp -------------------------------------------------------------------------

static void test_mlp_sizes() {
    TEST_ASSERT_EQUAL(457, (int)(Mlp<18, 16, 9>::kParams));   // Tic-Tac-Toe
    TEST_ASSERT_EQUAL(81, (int)(Mlp<9, 6, 3>::kParams));      // Bobiverse probe: fits one ESP-NOW packet
}

static void test_mlp_forward_by_hand() {
    using Net = Mlp<2, 2, 2>;
    Net::G g = {};
    // hidden0 = relu(1*a + 2*b + 1), hidden1 = relu(-1*a + 0*b - 5)
    Net::hiddenWeight(g, 0, 0) = 1; Net::hiddenWeight(g, 0, 1) = 2; Net::hiddenBias(g, 0) = 1;
    Net::hiddenWeight(g, 1, 0) = -1; Net::hiddenBias(g, 1) = -5;
    // out0 = 3*h0 - 1*h1 + 0, out1 = -2*h0 + 4
    Net::outWeight(g, 0, 0) = 3; Net::outWeight(g, 0, 1) = -1;
    Net::outWeight(g, 1, 0) = -2; Net::outBias(g, 1) = 4;
    int8_t in[2] = {3, -1};   // h0 = relu(3 - 2 + 1) = 2, h1 = relu(-3 - 5) = 0
    int32_t out[2] = {0, 0};
    Net::forward(g, in, out);
    TEST_ASSERT_EQUAL_INT32(6, out[0]);
    TEST_ASSERT_EQUAL_INT32(0, out[1]);

    out[0] = 999;
    Net::forward(g, in, out, 0x2);   // output 0 masked off: left untouched
    TEST_ASSERT_EQUAL_INT32(999, out[0]);
}

static void test_mlp_binary_forward_matches_dense() {
    using Net = Mlp<18, 16, 9>;
    Rng r(12);
    for (int k = 0; k < 100; k++) {
        Net::G g;
        randomize(g, r, 127);
        int8_t in[18] = {0};
        uint8_t active[18];
        int n = 0;
        for (int i = 0; i < 18; i++)
            if (r.below(3) == 0) { in[i] = 1; active[n++] = (uint8_t)i; }
        int32_t dense[9], sparse[9];
        Net::forward(g, in, dense);
        Net::forwardBinary(g, active, n, sparse);
        TEST_ASSERT_EQUAL_MEMORY(dense, sparse, sizeof dense);
    }
}

static void test_mlp_extremes_do_not_overflow() {
    using Net = Mlp<18, 16, 9>;
    Net::G g;
    for (size_t i = 0; i < Net::kParams; i++) g.w[i] = 127;
    int8_t in[18];
    for (int i = 0; i < 18; i++) in[i] = 127;
    int32_t out[9];
    Net::forward(g, in, out);
    int64_t h = 18LL * 127 * 127 + 127;
    TEST_ASSERT_EQUAL_INT32((int32_t)(h * 16 * 127 + 127), out[0]);
    TEST_ASSERT_TRUE(out[0] > 0);
}

// --- Evolution -------------------------------------------------------------------

// Toy task: get every weight to 50. Fitness = minus the total distance.
static int32_t toyFitness(const Genome<32>& g, void* ctx) {
    (*(int*)ctx)++;
    int32_t d = 0;
    for (int i = 0; i < 32; i++) d += g.w[i] > 50 ? g.w[i] - 50 : 50 - g.w[i];
    return -d;
}

static void test_evolution_improves_and_is_elitist() {
    Rng r(7);
    int evals = 0;
    Evolution<32, 8, 32> evo(toyFitness, &evals, r);
    evo.init();
    TEST_ASSERT_EQUAL(8, evals);
    int32_t start = evo.champion().fitness, last = start;
    for (int gen = 0; gen < 300; gen++) {
        evo.step();
        TEST_ASSERT_TRUE(evo.champion().fitness >= last);   // the best is never lost
        last = evo.champion().fitness;
        for (int i = 1; i < 8; i++) TEST_ASSERT_TRUE(evo.parent(i - 1).fitness >= evo.parent(i).fitness);
    }
    TEST_ASSERT_EQUAL(8 + 300 * 32, evals);
    TEST_ASSERT_EQUAL_UINT32(300, evo.generations());
    TEST_ASSERT_TRUE(last > start);
    TEST_ASSERT_TRUE(last > -200);   // from about -1600 at random start
}

static int32_t flatFitness(const Genome<16>&, void*) { return 5; }

static void test_children_win_ties() {
    Rng r(9);
    Evolution<16, 4, 8> evo(flatFitness, nullptr, r);
    static const int kStep[] = {4}, kRate[] = {500};
    static const MutationConfig heavy = {kStep, 1, kRate, 1};   // so every child surely differs
    evo.setMutation(heavy);
    evo.init();
    Genome<16> before = evo.champion();
    evo.step();
    // All fitnesses tie, so every survivor is a child: the champion moved.
    TEST_ASSERT_FALSE(memcmp(before.w, evo.champion().w, 16) == 0);
    TEST_ASSERT_EQUAL_UINT32(1, evo.generationsSinceImprovement());
}

static void test_seeded_init_keeps_the_seed_as_a_parent() {
    Rng r(11);
    int evals = 0;
    Evolution<32, 8, 32> evo(toyFitness, &evals, r);
    Genome<32> seed;
    for (int i = 0; i < 32; i++) seed.w[i] = 50;   // already perfect
    evo.init(&seed);
    TEST_ASSERT_EQUAL_INT32(0, evo.champion().fitness);
    TEST_ASSERT_EQUAL_MEMORY(seed.w, evo.champion().w, 32);
}

// --- Persistence ----------------------------------------------------------------

static void test_persistence_round_trip_and_rejections() {
    MemoryStorage s;
    Rng r(5);
    Genome<81> g, back;
    randomize(g, r);
    ChampionMeta meta = {1234, 2, {0, 0, 0}}, metaBack = {};
    TEST_ASSERT_FALSE(loadChampion(s, "champ", 1, back, metaBack));   // nothing saved yet
    TEST_ASSERT_TRUE(saveChampion(s, "champ", 1, g, meta));
    TEST_ASSERT_TRUE(loadChampion(s, "champ", 1, back, metaBack));
    TEST_ASSERT_EQUAL_MEMORY(g.w, back.w, 81);
    TEST_ASSERT_EQUAL_UINT32(1234, metaBack.generations);
    TEST_ASSERT_EQUAL_UINT8(2, metaBack.phase);

    TEST_ASSERT_FALSE(loadChampion(s, "champ", 2, back, metaBack));   // other version

    Genome<80> smaller;
    TEST_ASSERT_FALSE(loadChampion(s, "champ", 1, smaller, metaBack));   // other network size

    Genome<81> untouched;
    memset(untouched.w, 9, 81);
    (*s.raw("champ"))[40] ^= 0x01;   // flip one bit in the weights
    TEST_ASSERT_FALSE(loadChampion(s, "champ", 1, untouched, metaBack));
    for (int i = 0; i < 81; i++) TEST_ASSERT_EQUAL_INT8(9, untouched.w[i]);   // failed load leaves it alone
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_rng_is_reproducible_and_in_range);
    RUN_TEST(test_rng_covers_every_value);
    RUN_TEST(test_clamp_is_symmetric);
    RUN_TEST(test_mutation_stays_clamped_and_changes_something);
    RUN_TEST(test_mlp_sizes);
    RUN_TEST(test_mlp_forward_by_hand);
    RUN_TEST(test_mlp_binary_forward_matches_dense);
    RUN_TEST(test_mlp_extremes_do_not_overflow);
    RUN_TEST(test_evolution_improves_and_is_elitist);
    RUN_TEST(test_children_win_ties);
    RUN_TEST(test_seeded_init_keeps_the_seed_as_a_parent);
    RUN_TEST(test_persistence_round_trip_and_rejections);
    return UNITY_END();
}
