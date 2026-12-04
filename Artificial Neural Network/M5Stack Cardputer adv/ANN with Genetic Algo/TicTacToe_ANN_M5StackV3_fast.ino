#include <M5Cardputer.h>
#include <Preferences.h>
#include <limits.h>
#include <stdarg.h>
#include <atomic>

// ============================================================================
// TicTacToe neuroevolution for M5Cardputer - version 3 ("it actually learns")
//
// What changed versus the first sketch (and why):
//   * Input encoding: 18 inputs = "my pieces" plane + "opponent pieces" plane,
//     seen from the player to move. One network plays both sides.
//   * Training signal: instead of networks only playing each other (which
//     measured as random-level play), fitness is computed EXACTLY against
//     fixed opponents:
//       - vs a perfect (minimax) player: every branch of every game is
//         enumerated, so the network's expected loss rate is exact, with no
//         sampling noise (~250 network evaluations per candidate);
//       - vs a random player: expected score by dynamic programming over
//         positions (~450 evaluations).
//   * Algorithm: (mu + lambda) evolution strategy, mu=8 parents, lambda=32
//     children, elitist. Ties prefer children, so search can drift across
//     flat regions. Mutation size and mutation count are both randomised per
//     child (few-weight tweaks to many-weight jumps).
//   * Two-phase curriculum:
//       phase 1 DEFENCE - fitness = exact score vs perfect play only;
//       phase 2 ATTACK  - fitness = defence score + exact score vs random,
//                         defence is weighted ~10x so it is not given away.
//     Phase 2 starts when defence reaches 95% or phase 1 stalls for 3000 gens.
//   * Int8 weights are clamped, all arithmetic is int32, ties are broken
//     randomly, the champion is saved to flash when it improves.
//
// SPEED (this file vs the first "learning" version) - none of these change the
// result of training, they only reach it sooner (verified identical on a PC):
//   1. Early rejection: a child that provably cannot make the top MU is dropped
//      as soon as its loss mass proves it (and in phase 2 its random-opponent
//      score is skipped when defence alone rules it out).
//   2. The perfect player's optimal-move sets are precomputed once at boot.
//   3. Children are evaluated on BOTH ESP32-S3 cores (USE_DUAL_CORE).
//
// Keys:  W = toggle TRAIN / WATCH   B = run sampled benchmark   S = save now
//        R = reset training (press twice to confirm; wipes the saved champion)
//
// Results (host simulation, NOT measured on a Cardputer): typically ~95-97%
// non-loss against a perfect player and ~94% expected score against a random
// player after some thousands of generations. It is strong, not perfect, and
// results vary by run. Progress persists across reboots.
// ============================================================================

// ============================================================================
// 1. CONFIGURATION
// ============================================================================
#define INPUT_SIZE        18       // 9 "mine" + 9 "opponent"
#define HIDDEN_SIZE       16
#define OUTPUT_SIZE       9

#define MU                8        // parents kept each generation
#define LAMBDA            32       // children produced each generation
#define WEIGHT_LIMIT      127

#define MM_SCALE          10000    // defence score: 10000 = never loses to perfect play
#define PHASE2_THRESHOLD  9500     // switch to phase 2 when defence >= 95%
#define PHASE2_STALL_GENS 3000     // ...or when phase 1 has not improved for this long

// Evaluate children on both cores. Set to 0 if you ever suspect the second core.
#ifndef USE_DUAL_CORE
#define USE_DUAL_CORE 1
#endif

#define BENCH_GAMES_PER_SIDE 100   // sampled benchmark games per opponent type, per side

#define SAVE_MIN_INTERVAL_MS 30000 // at most one automatic flash write per 30 s
#define PANEL_REFRESH_MS     500
#define WATCH_MOVE_MS        450
#define WATCH_END_MS         1400

// Cardputer is 240x135 in landscape. If the layout is clipped on your unit,
// switch this between 0 and 1.
#define DISPLAY_ROTATION 1

#define NVS_NAMESPACE "ttt_v3"
#define NVS_VERSION   3

// ============================================================================
// 2. DATA
// ============================================================================
typedef struct {
    int8_t w1[HIDDEN_SIZE][INPUT_SIZE];
    int8_t b1[HIDDEN_SIZE];
    int8_t w2[OUTPUT_SIZE][HIDDEN_SIZE];
    int8_t b2[OUTPUT_SIZE];
    int32_t fitness;
} Genome;

typedef struct {
    bool valid;
    uint16_t rnd_w, rnd_d, rnd_l;
    uint16_t heu_w, heu_d, heu_l;
    uint16_t mm_d, mm_l;
    uint16_t games;                 // games per opponent type
} BenchResult;

typedef struct {
    int8_t board[9];
    int player;                     // +1 = X (always moves first), -1 = O
    bool net_first;
    int opp;                        // 0 random, 1 heuristic, 2 perfect
    bool over;
    int8_t result;                  // +1 net won, 0 draw, -1 net lost
    uint16_t w, d, l;
    uint32_t game_no;
} WatchState;

Genome par[MU];
Genome kid[LAMBDA + MU];
int8_t mm_tbl[19683];               // value of a position for the player to move
uint16_t mm_opt_mask[19683];        // bit i set = cell i is an optimal move (0 = terminal/unknown)

// Everything an evaluation writes to lives here, so two cores never share scratch memory.
typedef struct {
    int16_t dp_memo[19683];         // random-opponent DP scratch
    uint32_t mm_acc;                // loss mass accumulated so far (for early rejection)
    uint64_t mm_abort_x;            // abort threshold (UINT64_MAX = never abort)
    bool mm_abort;
} EvalCtx;
EvalCtx ctx_main;
EvalCtx ctx_worker;
Preferences preferences;

int phase = 1;
uint32_t gens = 0;
uint32_t last_improve_gen = 0;
int32_t best_fitness_seen = 0;
bool unsaved_improvement = false;
bool saved_once = false;
uint32_t last_save_ms = 0;

bool watch_mode = false;
bool loaded_saved = false;
BenchResult last_bench = {false, 0, 0, 0, 0, 0, 0, 0, 0, 0};
WatchState watch;

// command flags set by the keyboard, executed at safe points
bool cmd_toggle = false, cmd_bench = false, cmd_save = false, cmd_reset = false;
uint32_t reset_armed_ms = 0;
char status_msg[40] = "";
uint32_t status_until = 0;

uint32_t last_panel_ms = 0;
uint32_t rate_mark_gens = 0;
uint32_t rate_mark_ms = 0;
uint32_t gens_rate10 = 0;           // generations per second x10

// ============================================================================
// 3. GAME RULES AND SOLVED TABLE
// ============================================================================
static const int8_t WIN_LINES[8][3] = {
    {0,1,2}, {3,4,5}, {6,7,8}, {0,3,6}, {1,4,7}, {2,5,8}, {0,4,8}, {2,4,6}
};

// 0 = playing, 1 = X wins, 2 = O wins, 3 = draw
int8_t check_game_status(const int8_t *b) {
    for (int i = 0; i < 8; i++) {
        int s = b[WIN_LINES[i][0]] + b[WIN_LINES[i][1]] + b[WIN_LINES[i][2]];
        if (s == 3) return 1;
        if (s == -3) return 2;
    }
    for (int i = 0; i < 9; i++) if (b[i] == 0) return 0;
    return 3;
}

int board_code(const int8_t *b) {
    int k = 0;
    for (int i = 0; i < 9; i++) k = k * 3 + (b[i] == 0 ? 0 : (b[i] == 1 ? 1 : 2));
    return k;
}

// Game value for the player to move: +1 win, 0 draw, -1 loss (perfect play).
// X always moves first, so the player to move follows from the piece counts.
int8_t solve(int8_t *b, int player) {
    int k = board_code(b);
    if (mm_tbl[k] != 127) return mm_tbl[k];
    int8_t st = check_game_status(b);
    int8_t v;
    if (st == 3) v = 0;
    else if (st != 0) v = -1;               // the previous mover just won
    else {
        v = -2;
        for (int i = 0; i < 9; i++) {
            if (b[i] != 0) continue;
            b[i] = player;
            int8_t c = -solve(b, -player);
            b[i] = 0;
            if (c > v) v = c;
        }
    }
    mm_tbl[k] = v;
    return v;
}

// Fills mm_opt_mask for every reachable, non-terminal position (X always moves first).
void fill_masks(int8_t *b, int player) {
    int k = board_code(b);
    if (mm_opt_mask[k] != 0) return;
    if (check_game_status(b) != 0) return;
    int vals[9];
    int best = -2;
    for (int i = 0; i < 9; i++) {
        vals[i] = -9;
        if (b[i] != 0) continue;
        b[i] = player;
        vals[i] = -solve(b, -player);
        b[i] = 0;
        if (vals[i] > best) best = vals[i];
    }
    uint16_t m = 0;
    for (int i = 0; i < 9; i++) if (b[i] == 0 && vals[i] == best) m |= (uint16_t)(1u << i);
    mm_opt_mask[k] = m;
    for (int i = 0; i < 9; i++) {
        if (b[i] != 0) continue;
        b[i] = player;
        fill_masks(b, -player);
        b[i] = 0;
    }
}

void build_minimax_table() {
    memset(mm_tbl, 127, sizeof(mm_tbl));
    memset(mm_opt_mask, 0, sizeof(mm_opt_mask));
    int8_t b[9] = {0};
    solve(b, 1);
    fill_masks(b, 1);
}

// All moves that preserve the best achievable result for 'player' (read-only after boot).
int mm_optimal_moves(int8_t *b, int player, int8_t *mv) {
    uint16_t m = mm_opt_mask[board_code(b)];
    if (m == 0) {                       // safety net for positions outside normal play
        int vals[9];
        int best = -2;
        for (int i = 0; i < 9; i++) {
            vals[i] = -9;
            if (b[i] != 0) continue;
            b[i] = player;
            vals[i] = -solve(b, -player);
            b[i] = 0;
            if (vals[i] > best) best = vals[i];
        }
        for (int i = 0; i < 9; i++) if (b[i] == 0 && vals[i] == best) m |= (uint16_t)(1u << i);
    }
    int n = 0;
    for (int i = 0; i < 9; i++) if (m & (1u << i)) mv[n++] = i;
    return n;
}

int8_t mm_pick_move(const int8_t *board, int player) {
    int8_t b[9];
    memcpy(b, board, 9);
    int8_t mv[9];
    int n = mm_optimal_moves(b, player, mv);
    return n ? mv[random(0, n)] : -1;
}

int8_t random_pick_move(const int8_t *b) {
    int8_t e[9];
    int n = 0;
    for (int i = 0; i < 9; i++) if (b[i] == 0) e[n++] = i;
    return n ? e[random(0, n)] : -1;
}

// Win if possible, else block, else random.
int8_t heuristic_pick_move(const int8_t *board, int player) {
    int8_t b[9];
    memcpy(b, board, 9);
    for (int pass = 0; pass < 2; pass++) {
        int who = (pass == 0) ? player : -player;
        for (int i = 0; i < 9; i++) {
            if (b[i] != 0) continue;
            b[i] = who;
            int8_t st = check_game_status(b);
            b[i] = 0;
            if ((who == 1 && st == 1) || (who == -1 && st == 2)) return i;
        }
    }
    return random_pick_move(board);
}

// ============================================================================
// 4. THE NETWORK  (18 -> 16 -> 9, int8 weights, int32 math)
// ============================================================================
// Fills 'mv' with every legal move that ties for the highest logit; returns the count.
int net_tied_moves(const Genome &g, const int8_t *b, int player, int8_t *mv) {
    int32_t hidden[HIDDEN_SIZE];
    for (int i = 0; i < HIDDEN_SIZE; i++) {
        int32_t sum = g.b1[i];
        for (int j = 0; j < 9; j++) {
            if (b[j] == player) sum += g.w1[i][j];           // "mine" plane
            else if (b[j] == -player) sum += g.w1[i][9 + j]; // "opponent" plane
        }
        hidden[i] = (sum > 0) ? sum : 0;
    }
    int32_t best = INT32_MIN;
    int n = 0;
    for (int o = 0; o < OUTPUT_SIZE; o++) {
        if (b[o] != 0) continue;
        int32_t s = g.b2[o];
        for (int j = 0; j < HIDDEN_SIZE; j++) s += hidden[j] * (int32_t)g.w2[o][j];
        if (s > best) { best = s; n = 0; mv[n++] = o; }
        else if (s == best) mv[n++] = o;
    }
    return n;
}

int8_t net_pick_move(const Genome &g, const int8_t *b, int player) {
    int8_t mv[9];
    int n = net_tied_moves(g, b, player, mv);
    return n ? mv[random(0, n)] : -1;     // ties broken uniformly at random
}

// ============================================================================
// 5. EXACT FITNESS (with early rejection)
// ============================================================================
#define WUNIT (1u << 24)

// Probability mass (out of 'w') of games the network LOSES against a perfect player
// that picks uniformly among its optimal moves. Net ties branch uniformly too.
// If cx.mm_abort_x is finite the search stops as soon as the candidate is provably too weak.
uint32_t mm_loss(EvalCtx &cx, const Genome &g, int8_t *b, int player, bool net_first, uint32_t w) {
    bool net_turn = ((player == 1) == net_first);
    int8_t mv[9];
    int n;
    if (net_turn) n = net_tied_moves(g, b, player, mv);
    else          n = mm_optimal_moves(b, player, mv);
    uint32_t loss = 0;
    uint32_t wc = w / n;
    for (int k = 0; k < n; k++) {
        b[mv[k]] = player;
        int8_t st = check_game_status(b);
        if (st == 3) {
            // draw: no loss
        } else if (st != 0) {
            bool net_won = ((st == 1) == net_first);
            if (!net_won) {
                loss += wc;
                cx.mm_acc += wc;
                if ((uint64_t)cx.mm_acc * MM_SCALE >= cx.mm_abort_x) cx.mm_abort = true;
            }
        } else {
            loss += mm_loss(cx, g, b, -player, net_first, wc);
        }
        b[mv[k]] = 0;
        if (cx.mm_abort) return loss;
    }
    return loss;
}

// 0..10000, 10000 = never loses to perfect play. Returns -1 if the score is provably
// below 'min_score' (only possible when min_score > 0).
int mm_score_bounded(EvalCtx &cx, const Genome &g, int min_score) {
    cx.mm_acc = 0;
    cx.mm_abort = false;
    if (min_score > MM_SCALE) return -1;
    cx.mm_abort_x = (min_score <= 0) ? UINT64_MAX : ((uint64_t)(MM_SCALE - min_score + 1) << 25);
    int8_t b[9] = {0};
    uint32_t l1 = mm_loss(cx, g, b, 1, true, WUNIT);
    if (cx.mm_abort) return -1;
    uint32_t l2 = mm_loss(cx, g, b, 1, false, WUNIT);
    if (cx.mm_abort) return -1;
    uint32_t lost = (uint32_t)(((uint64_t)(l1 + l2) * MM_SCALE) >> 25);   // /(2*WUNIT)
    return MM_SCALE - (int)lost;
}

int mm_score(const Genome &g) { return mm_score_bounded(ctx_main, g, 0); }

// Expected score*1000 (win 1000, draw 500, loss 0) against a uniformly random opponent.
int rand_dp(EvalCtx &cx, const Genome &g, int8_t *b, int player, bool net_first) {
    int k = board_code(b);
    if (cx.dp_memo[k] >= 0) return cx.dp_memo[k];
    bool net_turn = ((player == 1) == net_first);
    int8_t mv[9];
    int n = 0;
    if (net_turn) n = net_tied_moves(g, b, player, mv);
    else for (int i = 0; i < 9; i++) if (b[i] == 0) mv[n++] = i;
    long sum = 0;
    for (int c = 0; c < n; c++) {
        b[mv[c]] = player;
        int8_t st = check_game_status(b);
        int v;
        if (st == 3) v = 500;
        else if (st != 0) v = (((st == 1) == net_first) ? 1000 : 0);
        else v = rand_dp(cx, g, b, -player, net_first);
        b[mv[c]] = 0;
        sum += v;
    }
    cx.dp_memo[k] = (int16_t)(sum / n);
    return cx.dp_memo[k];
}

int rand_score_ctx(EvalCtx &cx, const Genome &g) {
    int8_t b[9] = {0};
    int total = 0;
    for (int side = 0; side < 2; side++) {
        memset(cx.dp_memo, 0xff, sizeof(cx.dp_memo));     // all entries = -1
        total += rand_dp(cx, g, b, 1, side == 0);
    }
    return total / 2;
}

int rand_score(const Genome &g) { return rand_score_ctx(ctx_main, g); }

// Full fitness, or INT32_MIN if the candidate provably scores below 'threshold'.
// (Phase 2 adds at most 1000 from the random-opponent score, so defence alone can rule it out.)
int32_t compute_fitness_bounded(EvalCtx &cx, const Genome &g, int32_t threshold) {
    long long need = (long long)threshold - (phase == 2 ? 1000 : 0);
    int mm = mm_score_bounded(cx, g, need < 0 ? 0 : (int)need);
    if (mm < 0) return INT32_MIN;
    int32_t f = mm;
    if (phase == 2) f += rand_score_ctx(cx, g);
    return f;
}

int32_t compute_fitness(const Genome &g) { return compute_fitness_bounded(ctx_main, g, INT32_MIN); }

// ============================================================================
// 6. EVOLUTION
// ============================================================================
static inline int8_t clamp_i8(int v) {
    if (v > WEIGHT_LIMIT) return WEIGHT_LIMIT;
    if (v < -WEIGHT_LIMIT) return -WEIGHT_LIMIT;
    return (int8_t)v;
}

void mutate(Genome &c) {
    static const int STEP_SET[4] = {2, 4, 8, 16};
    static const int PERMILLE_SET[5] = {5, 10, 20, 50, 100};
    int r = STEP_SET[random(0, 4)];            // how far a changed weight moves
    int pm = PERMILLE_SET[random(0, 5)];       // how many weights change
    for (int i = 0; i < HIDDEN_SIZE; i++) {
        for (int j = 0; j < INPUT_SIZE; j++)
            if (random(0, 1000) < pm) c.w1[i][j] = clamp_i8(c.w1[i][j] + random(-r, r + 1));
        if (random(0, 1000) < pm) c.b1[i] = clamp_i8(c.b1[i] + random(-r, r + 1));
    }
    for (int i = 0; i < OUTPUT_SIZE; i++) {
        for (int j = 0; j < HIDDEN_SIZE; j++)
            if (random(0, 1000) < pm) c.w2[i][j] = clamp_i8(c.w2[i][j] + random(-r, r + 1));
        if (random(0, 1000) < pm) c.b2[i] = clamp_i8(c.b2[i] + random(-r, r + 1));
    }
}

void random_genome(Genome &g) {
    for (int i = 0; i < HIDDEN_SIZE; i++) {
        for (int j = 0; j < INPUT_SIZE; j++) g.w1[i][j] = random(-16, 17);
        g.b1[i] = random(-8, 9);
    }
    for (int i = 0; i < OUTPUT_SIZE; i++) {
        for (int j = 0; j < HIDDEN_SIZE; j++) g.w2[i][j] = random(-16, 17);
        g.b2[i] = random(-8, 9);
    }
    g.fitness = 0;
}

void sort_parents() {                           // descending fitness, insertion sort
    for (int i = 1; i < MU; i++) {
        Genome x = par[i];
        int j = i - 1;
        while (j >= 0 && par[j].fitness < x.fitness) { par[j + 1] = par[j]; j--; }
        par[j + 1] = x;
    }
}

// seed == nullptr -> random start; otherwise champion + mutated copies of it
void init_population(const Genome *seed) {
    for (int i = 0; i < MU; i++) {
        if (seed) { par[i] = *seed; if (i > 0) mutate(par[i]); }
        else random_genome(par[i]);
    }
    for (int i = 0; i < MU; i++) par[i].fitness = compute_fitness(par[i]);
    sort_parents();
    best_fitness_seen = par[0].fitness;
    last_improve_gen = gens;
}

void poll_input();   // defined in section 9; called between evaluations so key taps are not missed

// ---- children are evaluated by whichever core is free (shared atomic counter) ----
std::atomic<int> job_next(0);
volatile int32_t job_threshold = INT32_MIN;
SemaphoreHandle_t sem_start = NULL;
SemaphoreHandle_t sem_done = NULL;

void eval_children(EvalCtx *cx, bool is_main_core) {
    for (;;) {
        int i = job_next.fetch_add(1);
        if (i >= LAMBDA) break;
        kid[i].fitness = compute_fitness_bounded(*cx, kid[i], job_threshold);
        if (is_main_core) poll_input();      // keyboard is only touched from the main core
    }
}

void worker_task(void *) {
    for (;;) {
        xSemaphoreTake(sem_start, portMAX_DELAY);
        eval_children(&ctx_worker, false);
        xSemaphoreGive(sem_done);
    }
}

void start_worker() {
#if USE_DUAL_CORE
    sem_start = xSemaphoreCreateBinary();
    sem_done = xSemaphoreCreateBinary();
    xTaskCreatePinnedToCore(worker_task, "eval", 8192, NULL, 1, NULL, 0);
#endif
}

void run_generation() {
    // mutation uses the RNG, so it stays on the main core (same random stream as before)
    for (int i = 0; i < LAMBDA; i++) {
        kid[i] = par[random(0, MU)];
        mutate(kid[i]);
    }
    // A child below the worst parent can never be selected, so it may be rejected early.
    job_threshold = par[MU - 1].fitness;
    job_next.store(0);
#if USE_DUAL_CORE
    xSemaphoreGive(sem_start);
    eval_children(&ctx_main, true);
    xSemaphoreTake(sem_done, portMAX_DELAY);
#else
    eval_children(&ctx_main, true);
#endif
    for (int i = 0; i < MU; i++) kid[LAMBDA + i] = par[i];

    // stable selection: children come first, so on equal fitness a child wins (neutral drift)
    Genome *pool[LAMBDA + MU];
    for (int i = 0; i < LAMBDA + MU; i++) pool[i] = &kid[i];
    for (int i = 1; i < LAMBDA + MU; i++) {
        Genome *x = pool[i];
        int j = i - 1;
        while (j >= 0 && pool[j]->fitness < x->fitness) { pool[j + 1] = pool[j]; j--; }
        pool[j + 1] = x;
    }
    for (int i = 0; i < MU; i++) par[i] = *pool[i];
    gens++;

    if (par[0].fitness > best_fitness_seen) {
        best_fitness_seen = par[0].fitness;
        last_improve_gen = gens;
        unsaved_improvement = true;
    }

    if (phase == 1 && (par[0].fitness >= PHASE2_THRESHOLD || (gens - last_improve_gen) >= PHASE2_STALL_GENS)) {
        phase = 2;                                // add the attack objective
        for (int i = 0; i < MU; i++) par[i].fitness = compute_fitness(par[i]);
        sort_parents();
        best_fitness_seen = par[0].fitness;
        last_improve_gen = gens;
        unsaved_improvement = true;
    }
}

// ============================================================================
// 7. PERSISTENCE
// ============================================================================
void save_champion() {
    preferences.begin(NVS_NAMESPACE, false);
    preferences.putBytes("w1", par[0].w1, sizeof(par[0].w1));
    preferences.putBytes("b1", par[0].b1, sizeof(par[0].b1));
    preferences.putBytes("w2", par[0].w2, sizeof(par[0].w2));
    preferences.putBytes("b2", par[0].b2, sizeof(par[0].b2));
    preferences.putUChar("phase", (uint8_t)phase);
    preferences.putUInt("gens", gens);
    preferences.putUChar("ver", NVS_VERSION);
    preferences.end();
    last_save_ms = millis();
    unsaved_improvement = false;
    saved_once = true;
}

bool load_champion(Genome &g) {
    bool ns_ok = preferences.begin(NVS_NAMESPACE, true);
    bool ok = false;
    if (ns_ok && preferences.isKey("w1") && preferences.getUChar("ver", 0) == NVS_VERSION) {
        ok = preferences.getBytes("w1", g.w1, sizeof(g.w1)) == sizeof(g.w1) &&
             preferences.getBytes("b1", g.b1, sizeof(g.b1)) == sizeof(g.b1) &&
             preferences.getBytes("w2", g.w2, sizeof(g.w2)) == sizeof(g.w2) &&
             preferences.getBytes("b2", g.b2, sizeof(g.b2)) == sizeof(g.b2);
        if (ok) {
            phase = preferences.getUChar("phase", 1) == 2 ? 2 : 1;
            gens = preferences.getUInt("gens", 0);
        }
    }
    preferences.end();
    return ok;
}

void maybe_autosave() {
    if (unsaved_improvement && (millis() - last_save_ms) >= SAVE_MIN_INTERVAL_MS) save_champion();
}

// ============================================================================
// 8. SAMPLED BENCHMARK (independent check of the exact numbers)
// ============================================================================
// +1 net won, 0 draw, -1 net lost. opp: 0 random, 1 heuristic, 2 perfect.
int8_t play_game(const Genome &g, bool net_first, int opp) {
    int8_t b[9] = {0};
    int player = 1;
    for (;;) {
        bool net_turn = ((player == 1) == net_first);
        int8_t mv;
        if (net_turn)       mv = net_pick_move(g, b, player);
        else if (opp == 0)  mv = random_pick_move(b);
        else if (opp == 1)  mv = heuristic_pick_move(b, player);
        else                mv = mm_pick_move(b, player);
        if (mv < 0) return 0;
        b[mv] = player;
        int8_t st = check_game_status(b);
        if (st == 3) return 0;
        if (st == 1) return net_first ? 1 : -1;
        if (st == 2) return net_first ? -1 : 1;
        player = -player;
    }
}

void run_benchmark() {
    BenchResult r = {true, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    for (int side = 0; side < 2; side++) {
        for (int k = 0; k < BENCH_GAMES_PER_SIDE; k++) {
            int8_t x = play_game(par[0], side == 0, 0);
            if (x > 0) r.rnd_w++; else if (x == 0) r.rnd_d++; else r.rnd_l++;
            x = play_game(par[0], side == 0, 1);
            if (x > 0) r.heu_w++; else if (x == 0) r.heu_d++; else r.heu_l++;
            x = play_game(par[0], side == 0, 2);
            if (x < 0) r.mm_l++; else r.mm_d++;
            poll_input();
        }
    }
    r.games = 2 * BENCH_GAMES_PER_SIDE;
    last_bench = r;
}

// ============================================================================
// 9. DISPLAY
// ============================================================================
void set_status(const char *msg) {
    strncpy(status_msg, msg, sizeof(status_msg) - 1);
    status_msg[sizeof(status_msg) - 1] = 0;
    status_until = millis() + 3000;
}

// Overwrites a line in place (background = black, padded) so there is no flicker.
void draw_line(int x, int y, uint16_t color, const char *fmt, ...) {
    char buf[48];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    M5Cardputer.Display.setTextColor(color, BLACK);
    M5Cardputer.Display.setCursor(x, y);
    M5Cardputer.Display.print(buf);
    int pad_to = (240 - x) / 6 - 1;
    for (int n = (int)strlen(buf); n < pad_to; n++) M5Cardputer.Display.print(' ');
}

void draw_train_panel() {
    M5Cardputer.Display.setTextSize(1);
    int mm = mm_score(par[0]);
    int rs = rand_score(par[0]);
    int loss = MM_SCALE - mm;
    uint32_t since = gens - last_improve_gen;

    draw_line(5, 5, ORANGE, phase == 1 ? "TRAIN  PHASE 1: DEFENCE" : "TRAIN  PHASE 2: ATTACK");
    M5Cardputer.Display.drawFastHLine(0, 17, 240, DARKGREY);
    draw_line(5, 22, CYAN, "GEN   : %lu", (unsigned long)gens);
    draw_line(5, 33, CYAN, "SPEED : %lu.%lu gens/s", (unsigned long)(gens_rate10 / 10), (unsigned long)(gens_rate10 % 10));
    draw_line(5, 44, CYAN, "STALL : %lu gens", (unsigned long)since);
    draw_line(5, 58, GREEN,  "vs PERFECT : lose %d.%02d%%", loss / 100, loss % 100);
    draw_line(5, 69, GREEN,  "vs RANDOM  : score %d.%d%%", rs / 10, rs % 10);

    if (saved_once && !unsaved_improvement) draw_line(5, 80, DARKGREY, "SAVED (flash is up to date)");
    else if (saved_once)                    draw_line(5, 80, YELLOW,   "improved since last save");
    else                                    draw_line(5, 80, YELLOW,   "NOT SAVED yet");

    if (last_bench.valid) {
        int g = last_bench.games ? last_bench.games : 1;
        draw_line(5, 91, LIGHTGREY, "BENCH %d games each (W/D/L %%)", last_bench.games);
        draw_line(5, 102, GREEN, "RND %d/%d/%d  HEU %d/%d/%d",
                  last_bench.rnd_w * 100 / g, last_bench.rnd_d * 100 / g, last_bench.rnd_l * 100 / g,
                  last_bench.heu_w * 100 / g, last_bench.heu_d * 100 / g, last_bench.heu_l * 100 / g);
        draw_line(5, 113, YELLOW, "PERFECT: lose %d%% draw %d%%", last_bench.mm_l * 100 / g, last_bench.mm_d * 100 / g);
    } else {
        draw_line(5, 91, DARKGREY, "BENCH: press B to run");
        draw_line(5, 102, DARKGREY, "");
        draw_line(5, 113, DARKGREY, "");
    }

    if ((int32_t)(status_until - millis()) > 0) draw_line(5, 124, WHITE, "%s", status_msg);
    else draw_line(5, 124, DARKGREY, "[W]atch [B]ench [S]ave [R]eset");
}

void watch_new_game() {
    memset(watch.board, 0, sizeof(watch.board));
    watch.player = 1;
    watch.over = false;
    watch.result = 0;
    // cycle opponents: random, heuristic, perfect; swap who moves first every 3 games
    watch.opp = watch.game_no % 3;
    watch.net_first = ((watch.game_no / 3) % 2) == 0;
    watch.game_no++;
}

void watch_step() {
    bool net_turn = ((watch.player == 1) == watch.net_first);
    int8_t mv;
    if (net_turn)            mv = net_pick_move(par[0], watch.board, watch.player);
    else if (watch.opp == 0) mv = random_pick_move(watch.board);
    else if (watch.opp == 1) mv = heuristic_pick_move(watch.board, watch.player);
    else                     mv = mm_pick_move(watch.board, watch.player);
    if (mv < 0) { watch.over = true; watch.result = 0; watch.d++; return; }
    watch.board[mv] = watch.player;
    int8_t st = check_game_status(watch.board);
    if (st != 0) {
        watch.over = true;
        if (st == 3) { watch.result = 0; watch.d++; }
        else {
            bool net_won = ((st == 1) == watch.net_first);
            watch.result = net_won ? 1 : -1;
            if (net_won) watch.w++; else watch.l++;
        }
    }
    watch.player = -watch.player;
}

void draw_watch() {
    M5Cardputer.Display.fillScreen(BLACK);
    M5Cardputer.Display.setTextSize(1);
    draw_line(5, 5, ORANGE, "WATCH  champion plays");
    M5Cardputer.Display.drawFastHLine(0, 17, 240, DARKGREY);

    int ox = 15, oy = 28, cs = 28;
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) {
            int idx = i * 3 + j;
            int x = ox + j * cs, y = oy + i * cs;
            M5Cardputer.Display.drawRect(x, y, cs, cs, WHITE);
            M5Cardputer.Display.setCursor(x + 11, y + 10);
            if (watch.board[idx] == 1) { M5Cardputer.Display.setTextColor(GREEN); M5Cardputer.Display.print("X"); }
            else if (watch.board[idx] == -1) { M5Cardputer.Display.setTextColor(RED); M5Cardputer.Display.print("O"); }
        }
    }
    static const char *opp_name[3] = {"RANDOM", "HEURISTIC", "PERFECT"};
    draw_line(110, 28, CYAN, "OPP: %s", opp_name[watch.opp]);
    draw_line(110, 40, watch.net_first ? GREEN : RED, "NET plays %s", watch.net_first ? "X (1st)" : "O (2nd)");
    if (!watch.over) draw_line(110, 56, WHITE, "thinking...");
    else if (watch.result > 0) draw_line(110, 56, GREEN, "NET WINS");
    else if (watch.result < 0) draw_line(110, 56, RED, "NET LOSES");
    else draw_line(110, 56, YELLOW, "DRAW");
    draw_line(110, 76, LIGHTGREY, "W %u  D %u  L %u", (unsigned)watch.w, (unsigned)watch.d, (unsigned)watch.l);
    draw_line(110, 88, DARKGREY, "gen %lu  ph %d", (unsigned long)gens, phase);
    draw_line(5, 124, DARKGREY, "[W] back to training");
}

// ============================================================================
// 10. INPUT
// ============================================================================
void handle_keyboard() {
    if (!(M5Cardputer.Keyboard.isChange() && M5Cardputer.Keyboard.isPressed())) return;
    Keyboard_Class::KeysState ks = M5Cardputer.Keyboard.keysState();
    for (char c : ks.word) {
        if (c == 'w' || c == 'W') cmd_toggle = true;
        else if (c == 'b' || c == 'B') cmd_bench = true;
        else if (c == 's' || c == 'S') cmd_save = true;
        else if (c == 'r' || c == 'R') {
            if ((millis() - reset_armed_ms) < 3000 && reset_armed_ms != 0) { cmd_reset = true; reset_armed_ms = 0; }
            else { reset_armed_ms = millis(); set_status("R again = wipe & restart"); }
        }
    }
}

void poll_input() {
    M5Cardputer.update();
    handle_keyboard();
    yield();
}

void wait_ms(uint32_t ms) {
    uint32_t t0 = millis();
    do { poll_input(); delay(10); } while (millis() - t0 < ms);
}

void reset_training() {
    preferences.begin(NVS_NAMESPACE, false);
    preferences.clear();
    preferences.end();
    phase = 1;
    gens = 0;
    saved_once = false;
    unsaved_improvement = false;
    last_bench.valid = false;
    init_population(nullptr);
    rate_mark_gens = 0;
    rate_mark_ms = millis();
    gens_rate10 = 0;
    set_status("training reset");
}

void process_commands() {
    if (cmd_toggle) {
        cmd_toggle = false;
        watch_mode = !watch_mode;
        if (watch_mode) {
            memset(&watch, 0, sizeof(watch));
            watch_new_game();
            draw_watch();
        } else {
            M5Cardputer.Display.fillScreen(BLACK);
            draw_train_panel();
        }
    }
    if (cmd_bench) {
        cmd_bench = false;
        set_status("benchmarking...");
        if (!watch_mode) draw_train_panel();
        run_benchmark();
        set_status("benchmark done");
        if (!watch_mode) draw_train_panel();
    }
    if (cmd_save) {
        cmd_save = false;
        save_champion();
        set_status("champion saved");
        if (!watch_mode) draw_train_panel();
    }
    if (cmd_reset) {
        cmd_reset = false;
        reset_training();
        if (!watch_mode) draw_train_panel();
    }
}

// ============================================================================
// 11. ARDUINO ENTRY POINTS
// ============================================================================
void setup() {
    auto cfg = M5.config();
    M5Cardputer.begin(cfg, true);
    M5Cardputer.Display.setRotation(DISPLAY_ROTATION);
    M5Cardputer.Display.fillScreen(BLACK);
    M5Cardputer.Display.setTextSize(1);
    draw_line(5, 5, ORANGE, "Solving minimax table...");

    build_minimax_table();
    start_worker();

    Genome saved;
    loaded_saved = load_champion(saved);
    init_population(loaded_saved ? &saved : nullptr);
    if (loaded_saved) { saved_once = true; unsaved_improvement = false; }

    rate_mark_gens = gens;
    rate_mark_ms = millis();
    last_panel_ms = 0;
    M5Cardputer.Display.fillScreen(BLACK);
    draw_train_panel();
}

void loop() {
    process_commands();

    if (watch_mode) {
        if (!watch.over) {
            wait_ms(WATCH_MOVE_MS);
            if (cmd_toggle || cmd_bench || cmd_save || cmd_reset) return;   // handled next loop
            watch_step();
            draw_watch();
        } else {
            wait_ms(WATCH_END_MS);
            if (cmd_toggle || cmd_bench || cmd_save || cmd_reset) return;
            watch_new_game();
            draw_watch();
        }
        return;
    }

    run_generation();
    maybe_autosave();

    uint32_t now = millis();
    if (now - last_panel_ms >= PANEL_REFRESH_MS) {
        uint32_t dt = now - rate_mark_ms;
        if (dt > 0) gens_rate10 = (uint32_t)(((uint64_t)(gens - rate_mark_gens) * 10000ULL) / dt);
        rate_mark_gens = gens;
        rate_mark_ms = now;
        last_panel_ms = now;
        draw_train_panel();
    }
}
