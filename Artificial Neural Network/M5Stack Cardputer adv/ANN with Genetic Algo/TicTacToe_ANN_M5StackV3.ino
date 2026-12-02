#include <M5Cardputer.h>
#include <Preferences.h>

// ============================================================================
// 1. CONFIGURATION AND GEOMETRY
// ============================================================================
#define INPUT_SIZE      9        // Tic-Tac-Toe cells (0-8)
#define HIDDEN_SIZE     6        // 9-6-9 Model topology
#define OUTPUT_SIZE     9

#define POPULATION_SIZE 10
#define MUTATION_RATE   0.20f    // 20% chance probability per weight index
#define MUTATION_RANGE  6        // Max step offset delta change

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

// Mutation tracking telemetry for the display
String last_mutation_event = "None";
uint16_t last_mutation_color = WHITE;
int8_t last_mutated_layer = 0; // 1 = W1, 2 = W2

// ============================================================================
// 3. TFT GRAPHICS RENDERING INTERFACE
// ============================================================================
void update_screen_telemetry() {
    M5Cardputer.Display.fillScreen(BLACK);
    M5Cardputer.Display.setTextSize(1);
    
    // Draw Top Header Banner
    M5Cardputer.Display.setTextColor(ORANGE);
    M5Cardputer.Display.setCursor(5, 5);
    M5Cardputer.Display.printf("GEN: %u", total_generations);
    M5Cardputer.Display.setCursor(90, 5);
    M5Cardputer.Display.printf("GAMES: %u", total_games_played);
    M5Cardputer.Display.setCursor(180, 5);
    M5Cardputer.Display.printf("MUTs: %u", network_mutations_count);
    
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
    M5Cardputer.Display.print(last_mutation_event);

    // Draw Tiny Live Layer Mutation Visual Map
    M5Cardputer.Display.setCursor(105, 95);
    M5Cardputer.Display.setTextColor(DARKGREY);
    M5Cardputer.Display.print("Layers: ");
    
    M5Cardputer.Display.setTextColor(last_mutated_layer == 1 ? last_mutation_color : DARKGREY);
    M5Cardputer.Display.print("[W1] ");
    M5Cardputer.Display.setTextColor(last_mutated_layer == 2 ? last_mutation_color : DARKGREY);
    M5Cardputer.Display.print("[W2]");
}

// ============================================================================
// 4. ON-DEVICE LOCAL MATRICES INFERENCE
// ============================================================================
void run_dual_inference(bool is_x, const int8_t input[INPUT_SIZE], int16_t output[OUTPUT_SIZE]) {
    int16_t hidden[HIDDEN_SIZE];

    for (int i = 0; i < HIDDEN_SIZE; i++) {
        int32_t sum = is_x ? B1_X[i] : B1_O[i];
        for (int j = 0; j < INPUT_SIZE; j++) {
            sum += input[j] * (is_x ? W1_X[i][j] : W1_O[i][j]);
        }
        hidden[i] = (sum > 0) ? sum : 0; // Quantized ReLU activation
    }

    for (int i = 0; i < OUTPUT_SIZE; i++) {
        int32_t sum = is_x ? B2_X[i] : B2_O[i];
        for (int j = 0; j < HIDDEN_SIZE; j++) {
            sum += hidden[j] * (is_x ? W2_X[i][j] : W2_O[i][j]);
        }
        output[i] = sum;
    }
}

int8_t calculate_calculated_nn_move(bool is_x, const int8_t board[INPUT_SIZE]) {
    int16_t logits[OUTPUT_SIZE];
    run_dual_inference(is_x, board, logits);

    int8_t best_move = -1;
    int16_t max_logit = -32768;

    for (int i = 0; i < OUTPUT_SIZE; i++) {
        if (board[i] == 0) {
            if (logits[i] > max_logit) {
                max_logit = logits[i];
                best_move = i;
            }
        }
    }
    
    // Add randomized scan search to eliminate top-left execution layout bias
    if (best_move == -1) {
        int random_start = random(0, OUTPUT_SIZE);
        for (int i = 0; i < OUTPUT_SIZE; i++) {
            int check_idx = (random_start + i) % OUTPUT_SIZE;
            if (board[check_idx] == 0) return check_idx;
        }
    }
    return best_move;
}

// ============================================================================
// 5. GENETIC REINFORCEMENT ENGINE & POPULATION MANAGEMENT
// ============================================================================
void mutate_genome(Genome &child, bool is_x) {
    network_mutations_count++;
    int w1_muts = 0;
    int w2_muts = 0;

    for (int i = 0; i < HIDDEN_SIZE; i++) {
        for (int j = 0; j < INPUT_SIZE; j++) {
            if ((random(0, 100) / 100.0f) < MUTATION_RATE) {
                child.w1[i][j] += random(-MUTATION_RANGE, MUTATION_RANGE + 1);
                w1_muts++;
            }
        }
        if ((random(0, 100) / 100.0f) < MUTATION_RATE) child.b1[i] += random(-2, 3);
    }
    for (int i = 0; i < OUTPUT_SIZE; i++) {
        for (int j = 0; j < HIDDEN_SIZE; j++) {
            if ((random(0, 100) / 100.0f) < MUTATION_RATE) {
                child.w2[i][j] += random(-MUTATION_RANGE, MUTATION_RANGE + 1);
                w2_muts++;
            }
        }
        if ((random(0, 100) / 100.0f) < MUTATION_RATE) child.b2[i] += random(-2, 3);
    }

    last_mutation_color = is_x ? GREEN : RED;
    last_mutated_layer = (w1_muts >= w2_muts) ? 1 : 2;
    last_mutation_event = String(is_x ? "P" + String(current_idx_x) : "P" + String(current_idx_o)) + " W" + String(last_mutated_layer) + " (Δ" + String(max(w1_muts, w2_muts)) + ")";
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

// Persists the top performing genome layout to NVS Flash memory
void save_elite_to_flash() {
    int best_idx = 0;
    int16_t max_fitness = -32768;
    
    for (int p = 0; p < POPULATION_SIZE; p++) {
        if (population[p].fitness > max_fitness) {
            max_fitness = population[p].fitness;
            best_idx = p;
        }
    }
    
    preferences.begin("nn_tictactoe", false);
    preferences.putBytes("w1", population[best_idx].w1, sizeof(W1_X));
    preferences.putBytes("b1", population[best_idx].b1, sizeof(B1_X));
    preferences.putBytes("w2", population[best_idx].w2, sizeof(W2_X));
    preferences.putBytes("b2", population[best_idx].b2, sizeof(B2_X));
    preferences.putShort("fit", population[best_idx].fitness);
    preferences.end();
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
    } else {
        memcpy(current.w1, W1_O, sizeof(W1_O)); memcpy(current.b1, B1_O, sizeof(B1_O));
        memcpy(current.w2, W2_O, sizeof(W2_O)); memcpy(current.b2, B2_O, sizeof(B2_O));
        mutate_genome(current, false);
        memcpy(W1_O, current.w1, sizeof(W1_O)); memcpy(B1_O, current.b1, sizeof(B1_O));
        memcpy(W2_O, current.w2, sizeof(W2_O)); memcpy(B2_O, current.b2, sizeof(B2_O));
        
        sync_cache_to_population(current_idx_o, false);
    }
}

void train_on_chip_population() {
    preferences.begin("nn_tictactoe", true);
    bool has_saved_elite = preferences.isKey("w1");
    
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
    
    if (has_saved_elite) {
        preferences.getBytes("w1", population[0].w1, sizeof(W1_X));
        preferences.getBytes("b1", population[0].b1, sizeof(B1_X));
        preferences.getBytes("w2", population[0].w2, sizeof(W2_X));
        preferences.getBytes("b2", population[0].b2, sizeof(B2_X));
        population[0].fitness = preferences.getShort("fit", 0);
    }
    preferences.end();
    
    current_idx_x = 0;
    current_idx_o = 1;
    load_population_to_cache(current_idx_x, true);
    load_population_to_cache(current_idx_o, false);
}

// Rotates tournament assignments across generations
void advance_tournament_selection(bool x_won, bool o_won) {
    if (x_won) {
        population[current_idx_x].fitness += 3;   // Reward winner
        population[current_idx_o].fitness -= 1;   // Penalize loser
        // Retain X, cycle O to tournament pool index
        current_idx_o = (current_idx_o + 1) % POPULATION_SIZE;
        if (current_idx_o == current_idx_x) {
            current_idx_o = (current_idx_o + 1) % POPULATION_SIZE;
        }
        load_population_to_cache(current_idx_o, false);
    } 
    else if (o_won) {
        population[current_idx_o].fitness += 3;
        population[current_idx_x].fitness -= 1;
        // Retain O, cycle X to tournament pool index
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
// 6. GAME LAWS EVALUATOR
// ============================================================================
int8_t check_game_status(const int8_t board[INPUT_SIZE]) {
    const int8_t win_conditions[8][3] = {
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
// 7. ARDUINO RUNTIME SETUP & ENGINE LOOP
// ============================================================================
void setup() {
    auto cfg = M5.config();
    M5Cardputer.begin(cfg, true);
    M5Cardputer.Display.setRotation(0);

    train_on_chip_population();

    memset(&game, 0, sizeof(game));
    next_game_starts_as_x = true;  // Initialize first game starter tracker
    game.is_x_turn = next_game_starts_as_x;
    next_game_starts_as_x = !next_game_starts_as_x; // Flip for next game state
    
    update_screen_telemetry();
}

void loop() {
    M5Cardputer.update();
    if (!game.game_over) {
        delay(30); // Dynamic execution speed tweak

        int8_t active_move = calculate_calculated_nn_move(game.is_x_turn, game.board);
        game.board[active_move] = game.is_x_turn ? 1 : -1;

        game.status = check_game_status(game.board);
        if (game.status != 0) {
            game.game_over = true;
            total_games_played++;
            if (total_games_played % POPULATION_SIZE == 0) {
                total_generations++; // Increments safely only once upon full match reset window completion
                save_elite_to_flash(); // Persist the generation champion
            }
        }

        game.is_x_turn = !game.is_x_turn;
        update_screen_telemetry();
    } else {
        delay(400);
        
        bool x_won = (game.status == 1);
        bool o_won = (game.status == 2);

        // 1. Process Punishment Mutations Over Runtime Chonky Layers
        if (x_won) { 
            trigger_loss_mutation(false); // Mutate O
        } else if (o_won) { 
            trigger_loss_mutation(true);  // Mutate X
        } else if (game.status == 3) {   // Draw
            if (random(0, 2) == 0) trigger_loss_mutation(true);
            else trigger_loss_mutation(false);
        }

        // 2. Advance Tournament Round-Robin Index Array Assignments
        advance_tournament_selection(x_won, o_won);

        // 3. Clear slate loop transition
        memset(&game, 0, sizeof(game));
        game.is_x_turn = next_game_starts_as_x;         // Apply alternating opener state
        next_game_starts_as_x = !next_game_starts_as_x; // Flip the variable for the next round
        
        update_screen_telemetry();
    }
}
