#include <M5Cardputer.h>
#include <Preferences.h>
#include <limits.h>

// ============================================================================
// PATCHED VERSION - changes versus the original
//   1. Weights/biases are clamped to [-127, 127] after mutation (no int8 wrap).
//   2. Logits are int32_t (no int16 truncation), argmax starts at INT32_MIN.
//   3. A mutated genome gets fitness reset to 0 (fitness no longer inherited
//      by untested weights).
//   4. Fitness for a game is applied BEFORE the champion is chosen and saved.
//   5. Ties between equal logits are broken randomly (no top-left bias).
//   6. Built-in benchmark: the champion is played against a random player and
//      against a perfect minimax player at every checkpoint, results shown on
//      screen, so you can see whether the network is actually learning.
//   Small extras: fitness is saturating (no int16 overflow), the mutation label
//   uses ASCII instead of the unrenderable "Δ", and the NVS load is validated.
// ============================================================================

// ============================================================================
// 1. CONFIGURATION AND GEOMETRY
// ============================================================================
#define INPUT_SIZE      9        // Tic-Tac-Toe cells (0-8)
#define HIDDEN_SIZE     6        // 9-6-9 Model topology
#define OUTPUT_SIZE     9

#define POPULATION_SIZE 10
#define MUTATION_RATE   0.20f    // 20% chance probability per weight index
#define MUTATION_RANGE  6        // Max step offset delta change

#define WEIGHT_LIMIT    127      // int8 clamp for weights and biases
#define FITNESS_LIMIT   30000    // saturating fitness bound (int16 safe)

#define BENCH_RANDOM_GAMES_PER_SIDE   30   // games vs random as X, and as O
#define BENCH_MINIMAX_GAMES_PER_SIDE  10   // games vs perfect play as X, and as O

// Cardputer is 240x135 in landscape. The original used rotation 0 (portrait on
// most units); if the right-hand panel is cut off, set this to 1.
#define DISPLAY_ROTATION 0

// ============================================================================
// 2. DATA STRUCTURES & MEMORY CONSTANTS
// ============================================================================
typedef struct {
    int8_t board[INPUT_SIZE]; // 0 = Empty, 1 = NN_X, -1 = NN_O
    bool is_x_turn;
    bool game_over;
    int8_t status;            // 0 = Playing, 1 = X Wins, 2 = O Wins, 3 = Draw
} GameState;

typedef struct {
    int8_t w1[HIDDEN_SIZE][INPUT_SIZE];
    int8_t b1[HIDDEN_SIZE];
    int8_t w2[OUTPUT_SIZE][HIDDEN_SIZE];
    int8_t b2[OUTPUT_SIZE];
    int16_t fitness;
} Genome;

typedef struct {
    bool valid;
    int8_t genome_idx;
    uint16_t rnd_w, rnd_d, rnd_l;   // vs random player (from the network's view)
    uint16_t mm_w, mm_d, mm_l;      // vs perfect minimax player
} BenchResult;

GameState game;
Genome population[POPULATION_SIZE];
Preferences preferences;

// Local active working network parameter layers
int8_t W1_X[HIDDEN_SIZE][INPUT_SIZE], B1_X[HIDDEN_SIZE], W2_X[OUTPUT_SIZE][HIDDEN_SIZE], B2_X[OUTPUT_SIZE];
int8_t W1_O[HIDDEN_SIZE][INPUT_SIZE], B1_O[HIDDEN_SIZE], W2_O[OUTPUT_SIZE][HIDDEN_SIZE], B2_O[OUTPUT_SIZE];

// Tournament Index Tracking variables to maintain the round-robin selector
int current_idx_x = 0;
int current_idx_o = 1;

// Global telemetry analytics tracking
uint32_t total_generations = 0;
uint32_t total_games_played = 0;
uint32_t network_mutations_count = 0;

// Dynamic turn-alternating tracking variable
bool next_game_starts_as_x = true;

// Mutation tracking telemetry for the display (no String objects -> no heap churn)
int8_t last_mut_player = -1;    // -1 = none yet
int8_t last_mutated_layer = 0;  // 1 = W1, 2 = W2
int last_mut_count = 0;
uint16_t last_mutation_color = WHITE;

bool loaded_saved_elite = false;
BenchResult last_bench = {false, -1, 0, 0, 0, 0, 0, 0};

// ============================================================================
// 3. SMALL HELPERS
// ============================================================================
static inline int8_t clamp_i8(int v) {
    if (v > WEIGHT_LIMIT) return WEIGHT_LIMIT;
    if (v < -WEIGHT_LIMIT) return -WEIGHT_LIMIT;
    return (int8_t)v;
}

static inline void add_fitness(Genome &g, int delta) {
    int v = g.fitness + delta;
    if (v > FITNESS_LIMIT) v = FITNESS_LIMIT;
    if (v < -FITNESS_LIMIT) v = -FITNESS_LIMIT;
    g.fitness = (int16_t)v;
}

// ============================================================================
// 4. GAME LAWS EVALUATOR
// ============================================================================
int8_t check_game_status(const int8_t board[INPUT_SIZE]) {
    static const int8_t win_conditions[8][3] = {
        {0,1,2}, {3,4,5}, {6,7,8}, {0,3,6}, {1,4,7}, {2,5,8}, {0,4,8}, {2,4,6}
    };
    for (int i = 0; i < 8; i++) {
        int8_t sum = board[win_conditions[i][0]] + board[win_conditions[i][1]] + board[win_conditions[i][2]];
        if (sum == 3)  return 1; // NN X Win
        if (sum == -3) return 2; // NN O Win
    }
    for (int i = 0; i < 9; i++) { if (board[i] == 0) return 0; }
    return 3; // Draw
}

// ============================================================================
// 5. ON-DEVICE INFERENCE (int32 throughout: no truncation)
// ============================================================================
void infer(const int8_t w1[HIDDEN_SIZE][INPUT_SIZE], const int8_t b1[HIDDEN_SIZE],
           const int8_t w2[OUTPUT_SIZE][HIDDEN_SIZE], const int8_t b2[OUTPUT_SIZE],
           const int8_t input[INPUT_SIZE], int32_t output[OUTPUT_SIZE]) {
    int32_t hidden[HIDDEN_SIZE];

    for (int i = 0; i < HIDDEN_SIZE; i++) {
        int32_t sum = b1[i];
        for (int j = 0; j < INPUT_SIZE; j++) sum += (int32_t)input[j] * w1[i][j];
        hidden[i] = (sum > 0) ? sum : 0; // integer ReLU
    }
    for (int i = 0; i < OUTPUT_SIZE; i++) {
        int32_t sum = b2[i];
        for (int j = 0; j < HIDDEN_SIZE; j++) sum += hidden[j] * (int32_t)w2[i][j];
        output[i] = sum;
    }
}

// Highest-logit legal move; ties are broken uniformly at random (reservoir sampling).
int8_t pick_move(const int8_t w1[HIDDEN_SIZE][INPUT_SIZE], const int8_t b1[HIDDEN_SIZE],
                 const int8_t w2[OUTPUT_SIZE][HIDDEN_SIZE], const int8_t b2[OUTPUT_SIZE],
                 const int8_t board[INPUT_SIZE]) {
    int32_t logits[OUTPUT_SIZE];
    infer(w1, b1, w2, b2, board, logits);

    int8_t best_move = -1;
    int32_t max_logit = INT32_MIN;
    int ties = 0;

    for (int i = 0; i < OUTPUT_SIZE; i++) {
        if (board[i] != 0) continue;
        if (logits[i] > max_logit) {
            max_logit = logits[i];
            best_move = i;
            ties = 1;
        } else if (logits[i] == max_logit) {
            ties++;
            if (random(0, ties) == 0) best_move = i;
        }
    }
    return best_move; // -1 only if the board is full
}

int8_t calculate_nn_move(bool is_x, const int8_t board[INPUT_SIZE]) {
    if (is_x) return pick_move(W1_X, B1_X, W2_X, B2_X, board);
    return pick_move(W1_O, B1_O, W2_O, B2_O, board);
}

// ============================================================================
// 6. BENCHMARK: RANDOM AND PERFECT (MINIMAX) OPPONENTS
// ============================================================================
int8_t random_move(const int8_t board[INPUT_SIZE]) {
    int8_t empties[INPUT_SIZE];
    int n = 0;
    for (int i = 0; i < INPUT_SIZE; i++) if (board[i] == 0) empties[n++] = i;
    return n ? empties[random(0, n)] : -1;
}

// Negamax with alpha-beta. Returns the game value (-1/0/+1) for 'player', who is to move.
int negamax(int8_t b[INPUT_SIZE], int player, int alpha, int beta) {
    int8_t st = check_game_status(b);
    if (st == 3) return 0;
    if (st != 0) return -1;          // the previous mover just won
    int best = -2;
    for (int i = 0; i < INPUT_SIZE; i++) {
        if (b[i] != 0) continue;
        b[i] = player;
        int v = -negamax(b, -player, -beta, -alpha);
        b[i] = 0;
        if (v > best) best = v;
        if (best > alpha) alpha = best;
        if (alpha >= beta) break;
    }
    return best;
}

// Picks uniformly among all optimal moves (full window per root move -> exact values).
int8_t minimax_move(const int8_t board[INPUT_SIZE], int player) {
    int8_t b[INPUT_SIZE];
    int empties = 0;
    for (int i = 0; i < INPUT_SIZE; i++) { b[i] = board[i]; if (b[i] == 0) empties++; }
    if (empties == INPUT_SIZE) return random(0, INPUT_SIZE); // every opening draws

    int8_t best_move = -1;
    int best_score = -2;
    int ties = 0;
    for (int i = 0; i < INPUT_SIZE; i++) {
        if (b[i] != 0) continue;
        b[i] = player;
        int s = -negamax(b, -player, -2, 2);
        b[i] = 0;
        if (s > best_score) { best_score = s; best_move = i; ties = 1; }
        else if (s == best_score) { ties++; if (random(0, ties) == 0) best_move = i; }
    }
    return best_move;
}

// Plays one game of genome 'g' against an opponent. X always moves first.
// Returns +1 (network won), 0 (draw), -1 (network lost).
int8_t bench_game(const Genome &g, bool net_is_x, bool vs_minimax) {
    int8_t b[INPUT_SIZE] = {0};
    bool x_turn = true;
    while (true) {
        bool net_turn = (x_turn == net_is_x);
        int8_t mv;
        if (net_turn)         mv = pick_move(g.w1, g.b1, g.w2, g.b2, b);
        else if (vs_minimax)  mv = minimax_move(b, x_turn ? 1 : -1);
        else                  mv = random_move(b);
        if (mv < 0) return 0;
        b[mv] = x_turn ? 1 : -1;
        int8_t st = check_game_status(b);
        if (st == 3) return 0;
        if (st == 1) return net_is_x ? 1 : -1;
        if (st == 2) return net_is_x ? -1 : 1;
        x_turn = !x_turn;
    }
}

void run_benchmark(const Genome &g, int idx) {
    BenchResult r = {true, (int8_t)idx, 0, 0, 0, 0, 0, 0};
    for (int side = 0; side < 2; side++) {
        bool net_is_x = (side == 0);
        for (int k = 0; k < BENCH_RANDOM_GAMES_PER_SIDE; k++) {
            int8_t res = bench_game(g, net_is_x, false);
            if (res > 0) r.rnd_w++; else if (res == 0) r.rnd_d++; else r.rnd_l++;
        }
        for (int k = 0; k < BENCH_MINIMAX_GAMES_PER_SIDE; k++) {
            int8_t res = bench_game(g, net_is_x, true);
            if (res > 0) r.mm_w++; else if (res == 0) r.mm_d++; else r.mm_l++;
        }
    }
    last_bench = r;
}

// ============================================================================
// 7. TFT GRAPHICS RENDERING INTERFACE
// ============================================================================
void update_screen_telemetry() {
    M5Cardputer.Display.fillScreen(BLACK);
    M5Cardputer.Display.setTextSize(1);

    // Draw Top Header Banner
    M5Cardputer.Display.setTextColor(ORANGE);
    M5Cardputer.Display.setCursor(5, 5);
    M5Cardputer.Display.printf("GEN: %lu", (unsigned long)total_generations);
    M5Cardputer.Display.setCursor(90, 5);
    M5Cardputer.Display.printf("GAMES: %lu", (unsigned long)total_games_played);
    M5Cardputer.Display.setCursor(180, 5);
    M5Cardputer.Display.printf("MUTs: %lu", (unsigned long)network_mutations_count);

    M5Cardputer.Display.drawFastHLine(0, 18, 240, DARKGREY);

    // Draw Visual Tic-Tac-Toe Grid Configuration
    int offset_x = 15;
    int offset_y = 30;
    int cell_sz = 22;

    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) {
            int idx = i * 3 + j;
            int x = offset_x + (j * cell_sz);
            int y = offset_y + (i * cell_sz);

            M5Cardputer.Display.drawRect(x, y, cell_sz, cell_sz, WHITE);
            M5Cardputer.Display.setCursor(x + 7, y + 5);

            if (game.board[idx] == 1) {
                M5Cardputer.Display.setTextColor(GREEN);
                M5Cardputer.Display.print("X");
            } else if (game.board[idx] == -1) {
                M5Cardputer.Display.setTextColor(RED);
                M5Cardputer.Display.print("O");
            }
        }
    }

    // Draw Live Right Sidebar Logs Status Banner
    M5Cardputer.Display.setCursor(105, 23);
    M5Cardputer.Display.setTextColor(CYAN);
    M5Cardputer.Display.printf("MATCH: P%d vs P%d", current_idx_x, current_idx_o);

    // Dynamic Opener Telemetry Tracking
    M5Cardputer.Display.setCursor(105, 33);
    M5Cardputer.Display.setTextColor(DARKGREY);
    M5Cardputer.Display.print("NEXT OPENER: ");
    if (next_game_starts_as_x) {
        M5Cardputer.Display.setTextColor(GREEN);
        M5Cardputer.Display.print("NN_X");
    } else {
        M5Cardputer.Display.setTextColor(RED);
        M5Cardputer.Display.print("NN_O");
    }

    M5Cardputer.Display.setCursor(105, 45);
    if (!game.game_over) {
        M5Cardputer.Display.setTextColor(CYAN);
        M5Cardputer.Display.printf("TURN: %s", game.is_x_turn ? "NN_X" : "NN_O");
    } else {
        if (game.status == 1) {
            M5Cardputer.Display.setTextColor(GREEN);
            M5Cardputer.Display.print("WINNER: NN_X!");
        } else if (game.status == 2) {
            M5Cardputer.Display.setTextColor(RED);
            M5Cardputer.Display.print("WINNER: NN_O!");
        } else {
            M5Cardputer.Display.setTextColor(YELLOW);
            M5Cardputer.Display.print("STALEMATE DRAW");
        }
    }

    // Draw Real-time Mutation Event Monitor Window
    M5Cardputer.Display.drawFastHLine(105, 58, 130, DARKGREY);
    M5Cardputer.Display.setTextColor(LIGHTGREY);
    M5Cardputer.Display.setCursor(105, 65);
    M5Cardputer.Display.print("LAST MUTATION:");

    M5Cardputer.Display.setTextColor(last_mutation_color);
    M5Cardputer.Display.setCursor(105, 77);
    if (last_mut_player < 0) M5Cardputer.Display.print("None");
    else M5Cardputer.Display.printf("P%d W%d (d%d)", last_mut_player, last_mutated_layer, last_mut_count);

    // Draw Tiny Live Layer Mutation Visual Map
    M5Cardputer.Display.setCursor(105, 95);
    M5Cardputer.Display.setTextColor(DARKGREY);
    M5Cardputer.Display.print("Layers: ");

    M5Cardputer.Display.setTextColor(last_mutated_layer == 1 ? last_mutation_color : DARKGREY);
    M5Cardputer.Display.print("[W1] ");
    M5Cardputer.Display.setTextColor(last_mutated_layer == 2 ? last_mutation_color : DARKGREY);
    M5Cardputer.Display.print("[W2]");

    // Benchmark panel (champion at last checkpoint)
    M5Cardputer.Display.setTextColor(LIGHTGREY);
    M5Cardputer.Display.setCursor(105, 105);
    if (last_bench.valid) {
        int nr = last_bench.rnd_w + last_bench.rnd_d + last_bench.rnd_l;
        int nm = last_bench.mm_w + last_bench.mm_d + last_bench.mm_l;
        if (nr < 1) nr = 1;
        if (nm < 1) nm = 1;
        M5Cardputer.Display.printf("BENCH (best P%d)", last_bench.genome_idx);
        M5Cardputer.Display.setTextColor(GREEN);
        M5Cardputer.Display.setCursor(105, 115);
        M5Cardputer.Display.printf("RND W%d%% D%d%% L%d%%", last_bench.rnd_w * 100 / nr,
                                   last_bench.rnd_d * 100 / nr, last_bench.rnd_l * 100 / nr);
        M5Cardputer.Display.setTextColor(YELLOW);
        M5Cardputer.Display.setCursor(105, 125);
        M5Cardputer.Display.printf("MM  L%d D%d W%d", last_bench.mm_l, last_bench.mm_d, last_bench.mm_w);
    } else {
        M5Cardputer.Display.print("BENCH: pending");
    }
}

// ============================================================================
// 8. GENETIC ENGINE & POPULATION MANAGEMENT
// ============================================================================
void mutate_genome(Genome &child, bool is_x) {
    network_mutations_count++;
    int w1_muts = 0;
    int w2_muts = 0;

    for (int i = 0; i < HIDDEN_SIZE; i++) {
        for (int j = 0; j < INPUT_SIZE; j++) {
            if ((random(0, 100) / 100.0f) < MUTATION_RATE) {
                child.w1[i][j] = clamp_i8(child.w1[i][j] + random(-MUTATION_RANGE, MUTATION_RANGE + 1));
                w1_muts++;
            }
        }
        if ((random(0, 100) / 100.0f) < MUTATION_RATE) child.b1[i] = clamp_i8(child.b1[i] + random(-2, 3));
    }
    for (int i = 0; i < OUTPUT_SIZE; i++) {
        for (int j = 0; j < HIDDEN_SIZE; j++) {
            if ((random(0, 100) / 100.0f) < MUTATION_RATE) {
                child.w2[i][j] = clamp_i8(child.w2[i][j] + random(-MUTATION_RANGE, MUTATION_RANGE + 1));
                w2_muts++;
            }
        }
        if ((random(0, 100) / 100.0f) < MUTATION_RATE) child.b2[i] = clamp_i8(child.b2[i] + random(-2, 3));
    }

    last_mutation_color = is_x ? GREEN : RED;
    last_mutated_layer = (w1_muts >= w2_muts) ? 1 : 2;
    last_mut_player = is_x ? current_idx_x : current_idx_o;
    last_mut_count = (w1_muts > w2_muts) ? w1_muts : w2_muts;
}

// Copies dynamic weights back into target slot index within global array configuration
void sync_cache_to_population(int pop_idx, bool is_x) {
    if (pop_idx < 0 || pop_idx >= POPULATION_SIZE) return;

    if (is_x) {
        memcpy(population[pop_idx].w1, W1_X, sizeof(W1_X)); memcpy(population[pop_idx].b1, B1_X, sizeof(B1_X));
        memcpy(population[pop_idx].w2, W2_X, sizeof(W2_X)); memcpy(population[pop_idx].b2, B2_X, sizeof(B2_X));
    } else {
        memcpy(population[pop_idx].w1, W1_O, sizeof(W1_O)); memcpy(population[pop_idx].b1, B1_O, sizeof(B1_O));
        memcpy(population[pop_idx].w2, W2_O, sizeof(W2_O)); memcpy(population[pop_idx].b2, B2_O, sizeof(B2_O));
    }
}

// Loads specified population index genome parameters straight into cache registers
void load_population_to_cache(int pop_idx, bool to_x) {
    if (pop_idx < 0 || pop_idx >= POPULATION_SIZE) return;

    if (to_x) {
        memcpy(W1_X, population[pop_idx].w1, sizeof(W1_X)); memcpy(B1_X, population[pop_idx].b1, sizeof(B1_X));
        memcpy(W2_X, population[pop_idx].w2, sizeof(W2_X)); memcpy(B2_X, population[pop_idx].b2, sizeof(B2_X));
    } else {
        memcpy(W1_O, population[pop_idx].w1, sizeof(W1_O)); memcpy(B1_O, population[pop_idx].b1, sizeof(B1_O));
        memcpy(W2_O, population[pop_idx].w2, sizeof(W2_O)); memcpy(B2_O, population[pop_idx].b2, sizeof(B2_O));
    }
}

int find_best_genome() {
    int best_idx = 0;
    int16_t max_fitness = -32768;
    for (int p = 0; p < POPULATION_SIZE; p++) {
        if (population[p].fitness > max_fitness) {
            max_fitness = population[p].fitness;
            best_idx = p;
        }
    }
    return best_idx;
}

// Persists a genome to NVS Flash memory
void save_genome_to_flash(int idx) {
    preferences.begin("nn_tictactoe", false);
    preferences.putBytes("w1", population[idx].w1, sizeof(population[idx].w1));
    preferences.putBytes("b1", population[idx].b1, sizeof(population[idx].b1));
    preferences.putBytes("w2", population[idx].w2, sizeof(population[idx].w2));
    preferences.putBytes("b2", population[idx].b2, sizeof(population[idx].b2));
    preferences.putShort("fit", population[idx].fitness);
    preferences.end();
}

// Called once per generation, AFTER the finished game's fitness has been applied.
void checkpoint_champion() {
    int best = find_best_genome();
    run_benchmark(population[best], best);
    save_genome_to_flash(best);
}

void trigger_loss_mutation(bool mutate_x) {
    Genome current;
    if (mutate_x) {
        memcpy(current.w1, W1_X, sizeof(W1_X)); memcpy(current.b1, B1_X, sizeof(B1_X));
        memcpy(current.w2, W2_X, sizeof(W2_X)); memcpy(current.b2, B2_X, sizeof(B2_X));
        mutate_genome(current, true);
        memcpy(W1_X, current.w1, sizeof(W1_X)); memcpy(B1_X, current.b1, sizeof(B1_X));
        memcpy(W2_X, current.w2, sizeof(W2_X)); memcpy(B2_X, current.b2, sizeof(B2_X));

        sync_cache_to_population(current_idx_x, true);
        population[current_idx_x].fitness = 0;   // new, untested weights start fresh
    } else {
        memcpy(current.w1, W1_O, sizeof(W1_O)); memcpy(current.b1, B1_O, sizeof(B1_O));
        memcpy(current.w2, W2_O, sizeof(W2_O)); memcpy(current.b2, B2_O, sizeof(B2_O));
        mutate_genome(current, false);
        memcpy(W1_O, current.w1, sizeof(W1_O)); memcpy(B1_O, current.b1, sizeof(B1_O));
        memcpy(W2_O, current.w2, sizeof(W2_O)); memcpy(B2_O, current.b2, sizeof(B2_O));

        sync_cache_to_population(current_idx_o, false);
        population[current_idx_o].fitness = 0;
    }
}

void train_on_chip_population() {
    for (int p = 0; p < POPULATION_SIZE; p++) {
        for (int i = 0; i < HIDDEN_SIZE; i++) {
            for (int j = 0; j < INPUT_SIZE; j++) population[p].w1[i][j] = random(-20, 20);
            population[p].b1[i] = random(-5, 5);
        }
        for (int i = 0; i < OUTPUT_SIZE; i++) {
            for (int j = 0; j < HIDDEN_SIZE; j++) population[p].w2[i][j] = random(-20, 20);
            population[p].b2[i] = random(-5, 5);
        }
        population[p].fitness = 0;
    }

    // Restore the saved champion into slot 0 - only if every blob has the expected size.
    bool ns_ok = preferences.begin("nn_tictactoe", true);
    if (ns_ok && preferences.isKey("w1")) {
        Genome saved;
        bool ok =
            preferences.getBytes("w1", saved.w1, sizeof(saved.w1)) == sizeof(saved.w1) &&
            preferences.getBytes("b1", saved.b1, sizeof(saved.b1)) == sizeof(saved.b1) &&
            preferences.getBytes("w2", saved.w2, sizeof(saved.w2)) == sizeof(saved.w2) &&
            preferences.getBytes("b2", saved.b2, sizeof(saved.b2)) == sizeof(saved.b2);
        if (ok) {
            saved.fitness = preferences.getShort("fit", 0);
            population[0] = saved;
            loaded_saved_elite = true;
        }
    }
    preferences.end();

    current_idx_x = 0;
    current_idx_o = 1;
    load_population_to_cache(current_idx_x, true);
    load_population_to_cache(current_idx_o, false);
}

// Fitness: applied the moment a game ends (before any checkpoint).
void apply_fitness(bool x_won, bool o_won) {
    if (x_won) {
        add_fitness(population[current_idx_x], 3);    // Reward winner
        add_fitness(population[current_idx_o], -1);   // Penalize loser
    } else if (o_won) {
        add_fitness(population[current_idx_o], 3);
        add_fitness(population[current_idx_x], -1);
    }
}

// Rotates tournament assignments (fitness is handled in apply_fitness)
void advance_tournament_selection(bool x_won, bool o_won) {
    if (x_won) {
        // Retain X, cycle O to next tournament pool index
        current_idx_o = (current_idx_o + 1) % POPULATION_SIZE;
        if (current_idx_o == current_idx_x) {
            current_idx_o = (current_idx_o + 1) % POPULATION_SIZE;
        }
        load_population_to_cache(current_idx_o, false);
    }
    else if (o_won) {
        // Retain O, cycle X to next tournament pool index
        current_idx_x = (current_idx_x + 1) % POPULATION_SIZE;
        if (current_idx_x == current_idx_o) {
            current_idx_x = (current_idx_x + 1) % POPULATION_SIZE;
        }
        load_population_to_cache(current_idx_x, true);
    }
    else { // Draw state: Cycle both elements to optimize diversity
        current_idx_x = (current_idx_x + 1) % POPULATION_SIZE;
        current_idx_o = (current_idx_x + 1) % POPULATION_SIZE; // Ensure they don't face themselves
        if (current_idx_o == current_idx_x) {
            current_idx_o = (current_idx_o + 1) % POPULATION_SIZE;
        }
        load_population_to_cache(current_idx_x, true);
        load_population_to_cache(current_idx_o, false);
    }
}

// ============================================================================
// 9. GAME FLOW
// ============================================================================
// Runs once when a game finishes: score it first, THEN checkpoint.
void on_game_end() {
    apply_fitness(game.status == 1, game.status == 2);
    total_games_played++;
    if (total_games_played % POPULATION_SIZE == 0) {
        total_generations++;
        checkpoint_champion();   // benchmark + persist the generation champion
    }
}

void step_game() {
    int8_t mv = calculate_nn_move(game.is_x_turn, game.board);
    if (mv < 0) {                      // defensive: cannot happen unless board is full
        game.status = 3;
        game.game_over = true;
        on_game_end();
        return;
    }
    game.board[mv] = game.is_x_turn ? 1 : -1;
    game.status = check_game_status(game.board);
    if (game.status != 0) {
        game.game_over = true;
        on_game_end();
    }
    game.is_x_turn = !game.is_x_turn;
}

// Mutation of the loser, tournament rotation, fresh board.
void apply_post_game() {
    bool x_won = (game.status == 1);
    bool o_won = (game.status == 2);

    if (x_won) {
        trigger_loss_mutation(false);            // Mutate O
    } else if (o_won) {
        trigger_loss_mutation(true);             // Mutate X
    } else if (game.status == 3) {               // Draw
        if (random(0, 2) == 0) trigger_loss_mutation(true);
        else trigger_loss_mutation(false);
    }

    advance_tournament_selection(x_won, o_won);

    memset(&game, 0, sizeof(game));
    game.is_x_turn = next_game_starts_as_x;          // Apply alternating opener state
    next_game_starts_as_x = !next_game_starts_as_x;  // Flip for the next round
}

// ============================================================================
// 10. ARDUINO RUNTIME SETUP & ENGINE LOOP
// ============================================================================
void setup() {
    auto cfg = M5.config();
    M5Cardputer.begin(cfg, true);
    M5Cardputer.Display.setRotation(DISPLAY_ROTATION);

    train_on_chip_population();

    // Baseline: how good is the champion restored from flash?
    if (loaded_saved_elite) run_benchmark(population[0], 0);

    memset(&game, 0, sizeof(game));
    game.is_x_turn = next_game_starts_as_x;
    next_game_starts_as_x = !next_game_starts_as_x;

    update_screen_telemetry();
}

void loop() {
    M5Cardputer.update();
    if (!game.game_over) {
        delay(30); // Dynamic execution speed tweak
        step_game();
        update_screen_telemetry();
    } else {
        delay(400);
        apply_post_game();
        update_screen_telemetry();
    }
}
