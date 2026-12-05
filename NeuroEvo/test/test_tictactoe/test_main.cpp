// Tic-Tac-Toe on the engine: rules, solver, opponents, exact fitness, curriculum.
#include <stdio.h>

#include <NeuroEvo.h>
#include <TicTacToe.h>
#include <unity.h>

using neuroevo::Rng;

static ttt::Context ctx;   // 59 KB: static, as on the device

void setUp() { ctx.phase = 1; }
void tearDown() {}

static void test_status() {
    int8_t row[9] = {1, 1, 1, -1, -1, 0, 0, 0, 0};
    int8_t diag[9] = {-1, 1, 1, 0, -1, 1, 0, 0, -1};
    int8_t draw[9] = {1, -1, 1, 1, -1, -1, -1, 1, 1};
    int8_t open[9] = {1, 0, 0, 0, -1, 0, 0, 0, 0};
    TEST_ASSERT_EQUAL(ttt::kXWins, ttt::status(row));
    TEST_ASSERT_EQUAL(ttt::kOWins, ttt::status(diag));
    TEST_ASSERT_EQUAL(ttt::kDraw, ttt::status(draw));
    TEST_ASSERT_EQUAL(ttt::kPlaying, ttt::status(open));
}

static void test_solver_values() {
    int8_t empty[9] = {0};
    TEST_ASSERT_EQUAL_INT8(0, ctx.solved[ttt::boardCode(empty)]);   // perfect play draws
    // X in a corner, O on an edge: X (to move) wins with perfect play.
    int8_t b[9] = {1, -1, 0, 0, 0, 0, 0, 0, 0};
    TEST_ASSERT_EQUAL_INT8(1, ctx.solved[ttt::boardCode(b)]);
    // O to move must block at 2 or lose.
    int8_t threat[9] = {1, 1, 0, 0, -1, 0, 0, 0, 0};
    Rng r(1);
    for (int i = 0; i < 20; i++) TEST_ASSERT_EQUAL_INT8(2, ttt::perfectPickMove(ctx, threat, -1, r));
}

static void test_heuristic_wins_then_blocks() {
    Rng r(2);
    int8_t canWin[9] = {-1, -1, 0, 1, 1, 0, 0, 0, 0};   // X to move: win at 5 beats blocking at 2
    TEST_ASSERT_EQUAL_INT8(5, ttt::heuristicPickMove(canWin, 1, r));
    int8_t mustBlock[9] = {-1, -1, 0, 1, 0, 0, 0, 0, 1};
    TEST_ASSERT_EQUAL_INT8(2, ttt::heuristicPickMove(mustBlock, 1, r));
}

static void test_net_never_picks_an_occupied_square() {
    Rng r(4);
    ttt::Genome g;
    ttt::Net::randomize(g, r);
    for (int game = 0; game < 200; game++) {
        int8_t b[9] = {0};
        int player = 1;
        while (ttt::status(b) == ttt::kPlaying) {
            int8_t mv = ttt::netPickMove(g, b, player, r);
            TEST_ASSERT_TRUE(mv >= 0 && mv < 9);
            TEST_ASSERT_EQUAL_INT8(0, b[mv]);
            b[mv] = player;
            player = -player;
        }
    }
}

static void test_scores_are_in_range() {
    Rng r(5);
    for (int k = 0; k < 20; k++) {
        ttt::Genome g;
        ttt::Net::randomize(g, r);
        int d = ttt::defenceScore(g, ctx), a = ttt::randomScore(g, ctx);
        TEST_ASSERT_TRUE(d >= 0 && d <= ttt::kDefenceScale);
        TEST_ASSERT_TRUE(a >= 0 && a <= 1000);
        TEST_ASSERT_EQUAL_INT32(d, ttt::fitness(g, &ctx));
        ctx.phase = 2;
        TEST_ASSERT_EQUAL_INT32(d + a, ttt::fitness(g, &ctx));
        ctx.phase = 1;
    }
}

// The exact numbers must agree with plain sampled games (the cross-check from the handoff).
static void test_exact_scores_match_sampled_games() {
    Rng r(6);
    ttt::Evo evo(ttt::fitness, &ctx, r, ttt::randomInit);
    evo.init();
    for (int i = 0; i < 40; i++) evo.step();   // a partly trained net is a better check than a random one
    const ttt::Genome& g = evo.champion();
    int defence = ttt::defenceScore(g, ctx), attack = ttt::randomScore(g, ctx);

    const int games = 20000;   // per side
    long lost = 0, points = 0;
    for (int side = 0; side < 2; side++) {
        for (int i = 0; i < games; i++) {
            if (ttt::playGame(g, side == 0, ttt::kPerfect, ctx, r) < 0) lost++;
            points += 500 + 500 * ttt::playGame(g, side == 0, ttt::kRandom, ctx, r);
        }
    }
    int sampledDefence = ttt::kDefenceScale - (int)(lost * ttt::kDefenceScale / (2 * games));
    int sampledAttack = (int)(points / (2 * games));
    char msg[96];
    snprintf(msg, sizeof msg, "defence exact %d sampled %d, attack exact %d sampled %d", defence, sampledDefence,
             attack, sampledAttack);
    TEST_MESSAGE(msg);
    TEST_ASSERT_INT_WITHIN_MESSAGE(150, defence, sampledDefence, msg);   // about 4 standard errors
    TEST_ASSERT_INT_WITHIN_MESSAGE(15, attack, sampledAttack, msg);
}

struct FakeFitness {
    static int32_t low(const ttt::Genome&, void*) { return 100; }
    static int32_t high(const ttt::Genome&, void*) { return ttt::kPhase2Threshold; }
};

static void test_phase_two_starts_after_a_stall() {
    Rng r(8);
    ttt::Evo evo(FakeFitness::low, &ctx, r, ttt::randomInit);   // flat and low: never improves
    evo.init();
    for (uint32_t i = 0; i + 1 < ttt::kPhase2StallGens; i++) evo.step();
    TEST_ASSERT_FALSE(ttt::maybeAdvancePhase(evo, ctx));
    evo.step();
    TEST_ASSERT_TRUE(ttt::maybeAdvancePhase(evo, ctx));
    TEST_ASSERT_EQUAL(2, ctx.phase);
    TEST_ASSERT_EQUAL_UINT32(0, evo.generationsSinceImprovement());   // tracking restarts in phase 2
    TEST_ASSERT_FALSE(ttt::maybeAdvancePhase(evo, ctx));              // only once
}

static void test_phase_two_starts_at_the_threshold() {
    Rng r(9);
    ttt::Evo evo(FakeFitness::high, &ctx, r, ttt::randomInit);
    evo.init();
    TEST_ASSERT_TRUE(ttt::maybeAdvancePhase(evo, ctx));
    TEST_ASSERT_EQUAL(2, ctx.phase);
}

static void test_short_training_run_learns_defence() {
    Rng r(3);
    ttt::Evo evo(ttt::fitness, &ctx, r, ttt::randomInit);
    evo.init();
    int start = evo.champion().fitness;
    for (int i = 0; i < 300; i++) {
        evo.step();
        ttt::maybeAdvancePhase(evo, ctx);
    }
    char msg[64];
    snprintf(msg, sizeof msg, "defence %d -> %d after 300 generations", start, evo.champion().fitness);
    TEST_MESSAGE(msg);
    TEST_ASSERT_TRUE_MESSAGE(evo.champion().fitness > start + 1000, msg);
}

int main() {
    ttt::setup(ctx);
    UNITY_BEGIN();
    RUN_TEST(test_status);
    RUN_TEST(test_solver_values);
    RUN_TEST(test_heuristic_wins_then_blocks);
    RUN_TEST(test_net_never_picks_an_occupied_square);
    RUN_TEST(test_scores_are_in_range);
    RUN_TEST(test_exact_scores_match_sampled_games);
    RUN_TEST(test_phase_two_starts_after_a_stall);
    RUN_TEST(test_phase_two_starts_at_the_threshold);
    RUN_TEST(test_short_training_run_learns_defence);
    return UNITY_END();
}
