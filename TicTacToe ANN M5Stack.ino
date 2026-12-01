#include <M5Cardputer.h>
#include <Preferences.h>
#include <diwa.h>

// ============================================================================
// 1. CONFIGURATION & STATE LOGISTICS
// ============================================================================
#define INPUT_SIZE      9
#define HIDDEN_LAYERS   1
#define HIDDEN_SIZE     6
#define OUTPUT_SIZE     9
#define LEARNING_RATE   0.15   // Backpropagation step size

typedef struct {
    int8_t board[INPUT_SIZE]; // 0 = Empty, 1 = NN_X, -1 = NN_O
    bool is_x_turn;
    bool game_over;
    int8_t status;            // 0 = Playing, 1 = X Wins, 2 = O Wins, 3 = Draw
} GameState;

GameState game;

// Instantiate independent Diwa neural network objects
Diwa net_X;
Diwa net_O;

// Game move tracking cache for corrective training runs
int8_t move_history[INPUT_SIZE];
int8_t player_history[INPUT_SIZE];
int8_t history_count = 0;

// Analytics Telemetry Counters
uint32_t total_games_played = 0;
uint32_t training_passes_count = 0;
String status_log = "Initializing...";

// ============================================================================
// 2. TFT GRAPHICS RENDERING INTERFACE
// ============================================================================
void update_screen_telemetry() {
    M5Cardputer.Display.fillScreen(BLACK);
    M5Cardputer.Display.setTextSize(1);
    
    // Draw Top Header Telemetry Bar
    M5Cardputer.Display.setTextColor(ORANGE);
    M5Cardputer.Display.setCursor(5, 5);
    M5Cardputer.Display.printf("ENGINE: DIWA (64-bit)");
    M5Cardputer.Display.setCursor(145, 5);
    M5Cardputer.Display.printf("GAMES: %u", total_games_played);
    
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
    M5Cardputer.Display.setCursor(105, 30);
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

    // Draw Real-time Diwa Training Monitor Window
    M5Cardputer.Display.drawFastHLine(105, 55, 130, DARKGREY);
    M5Cardputer.Display.setTextColor(LIGHTGREY);
    M5Cardputer.Display.setCursor(105, 63);
    M5Cardputer.Display.print("TRAINING LOGS:");
    
    M5Cardputer.Display.setTextColor(ORANGE);
    M5Cardputer.Display.setCursor(105, 75);
    M5Cardputer.Display.print(status_log);

    M5Cardputer.Display.setCursor(105, 95);
    M5Cardputer.Display.setTextColor(DARKGREY);
    M5Cardputer.Display.printf("BP Passes: %u", training_passes_count);
}

// ============================================================================
// 3. DIWA WRAPPER INFERENCE CALLS
// ============================================================================
int8_t calculate_diwa_move(bool is_x, const int8_t current_board[INPUT_SIZE]) {
    double diwa_inputs[INPUT_SIZE];
    
    // Cast integer matrix states down to double inputs for Diwa
    for (int i = 0; i < INPUT_SIZE; i++) {
        diwa_inputs[i] = (double)current_board[i];
    }

    // Perform native model pointer forward inference pass
    double* logits = is_x ? net_X.inference(diwa_inputs) : net_O.inference(diwa_inputs);

    int8_t best_move = -1;
    double max_logit = -999999.0;

    for (int i = 0; i < OUTPUT_SIZE; i++) {
        if (current_board[i] == 0) { // Cell must be unselected
            if (logits[i] > max_logit) {
                max_logit = logits[i];
                best_move = i;
            }
        }
    }

    // Fallback protection filter loop
    if (best_move == -1) {
        for (int i = 0; i < OUTPUT_SIZE; i++) {
            if (current_board[i] == 0) return i;
        }
    }
    return best_move;
}

// ============================================================================
// 4. ON-CHIP BACKPROPAGATION ENGINE
// ============================================================================
void run_backpropagation_pass(bool train_x, int8_t target_move) {
    training_passes_count++;
    status_log = String(train_x ? "Train X -> #" : "Train O -> #") + String(target_move);
    update_screen_telemetry();

    // Reconstruct board state right before the mistake happened
    double diwa_inputs[INPUT_SIZE] = {0.0};
    for (int i = 0; i < history_count - 1; i++) {
        diwa_inputs[move_history[i]] = (double)player_history[i];
    }

    // Define supervised ideal choice array blueprint targets
    double ideal_outputs[OUTPUT_SIZE] = {0.0};
    ideal_outputs[target_move] = 1.0; // High probability mark output match anchor

    // Execute 50 epochs of local backpropagation gradient adjustments
    for (int epoch = 0; epoch < 50; epoch++) {
        if (train_x) {
            net_X.train(LEARNING_RATE, diwa_inputs, ideal_outputs);
        } else {
            net_O.train(LEARNING_RATE, diwa_inputs, ideal_outputs);
        }
    }
}

// ============================================================================
// 5. GAME IMPLEMENTATION MECHANICS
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
// 6. SETUP AND LOOP ENGINE EXECUTION
// ============================================================================
void setup() {
    auto cfg = M5.config();
    M5Cardputer.begin(cfg, true);
    M5Cardputer.Display.setRotation(1);

    // Initialize 9 Input, 1 Hidden Layer with 6 Nodes, and 9 Output Neurons
    if (net_X.initialize(INPUT_SIZE, HIDDEN_LAYERS, HIDDEN_SIZE, OUTPUT_SIZE) != NO_ERROR ||
        net_O.initialize(INPUT_SIZE, HIDDEN_LAYERS, HIDDEN_SIZE, OUTPUT_SIZE) != NO_ERROR) {
        M5Cardputer.Display.fillScreen(RED);
        M5Cardputer.Display.setCursor(10, 10);
        M5Cardputer.Display.print("Diwa Initialization Failed!");
        while (true) delay(10);
    }

    status_log = "Networks Ready";
    memset(&game, 0, sizeof(game));
    game.is_x_turn = true;
    update_screen_telemetry();
}

void loop() {
    M5Cardputer.update();

    if (!game.game_over) {
        delay(600); // Step delay for screen sync clarity

        int8_t active_move = calculate_diwa_move(game.is_x_turn, game.board);
        
        // Cache data sequence index elements to game logs context
        if (history_count < INPUT_SIZE) {
            move_history[history_count] = active_move;
            player_history[history_count] = game.is_x_turn ? 1 : -1;
            history_count++;
        }

        game.board[active_move] = game.is_x_turn ? 1 : -1;
        game.status = check_game_status(game.board);
        
        if (game.status != 0) {
            game.game_over = true;
            total_games_played++;
        }

        game.is_x_turn = !game.is_x_turn;
        update_screen_telemetry();
    } else {
        // Game Over Event: Evaluate mistakes and trigger backpropagation
        delay(3000); 

        if (game.status == 1) { 
            // NN_X won. Find O's last move and backpropagate to correct its choices
            if (history_count >= 2) {
                int8_t x_winning_move = move_history[history_count - 1];
                run_backpropagation_pass(false, x_winning_move); // Train O to block that spot
            }
        } 
        else if (game.status == 2) { 
            // NN_O won. Find X's last move and backpropagate to correct its choices
            if (history_count >= 2) {
                int8_t o_winning_move = move_history[history_count - 1];
                run_backpropagation_pass(true, o_winning_move); // Train X to block that spot
            }
        } 
        else if (game.status == 3) {
            status_log = "Pattern Balanced";
        }

        // Clean slate tracking states variable reset
        memset(&game, 0, sizeof(game));
        history_count = 0;
        game.is_x_turn = true;
        update_screen_telemetry();
    }
}
#include <M5Cardputer.h>
#include <Preferences.h>

// ============================================================================
// 1. CONFIGURATION AND GEOMETRY
// ============================================================================
#define INPUT_SIZE      9        // Tic-Tac-Toe cells (0-8)
#define HIDDEN_SIZE     6        // 9-6-3 Model topology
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

// Global telemetry analytics tracking
uint32_t total_generations = 0;
uint32_t total_games_played = 0;
uint32_t network_mutations_count = 0;

// Mutation tracking telemetry for the display [1, 2]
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
    M5Cardputer.Display.setCursor(105, 30);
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

    // Draw Real-time Mutation Event Monitor Window [1, 2]
    M5Cardputer.Display.drawFastHLine(105, 55, 130, DARKGREY);
    M5Cardputer.Display.setTextColor(LIGHTGREY);
    M5Cardputer.Display.setCursor(105, 63);
    M5Cardputer.Display.print("LAST MUTATION:");
    
    M5Cardputer.Display.setTextColor(last_mutation_color);
    M5Cardputer.Display.setCursor(105, 75);
    M5Cardputer.Display.print(last_mutation_event);

    // Draw Tiny Live Layer Mutation Visual Map [1, 2]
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
    if (best_move == -1) {
        for (int i = 0; i < OUTPUT_SIZE; i++) {
            if (board[i] == 0) return i;
        }
    }
    return best_move;
}

// ============================================================================
// 5. GENETIC REINFORCEMENT ENGINE & PERSISTENCE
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

    // Capture mutation details for live telemetry display [1, 2]
    last_mutation_color = is_x ? GREEN : RED;
    last_mutated_layer = (w1_muts >= w2_muts) ? 1 : 2;
    last_mutation_event = String(is_x ? "NN_X " : "NN_O ") + "W" + String(last_mutated_layer) + " (Δ" + String(max(w1_muts, w2_muts)) + ")";
}

void trigger_loss_mutation(bool mutate_x) {
    Genome current;
    if (mutate_x) {
        memcpy(current.w1, W1_X, sizeof(W1_X)); memcpy(current.b1, B1_X, sizeof(B1_X));
        memcpy(current.w2, W2_X, sizeof(W2_X)); memcpy(current.b2, B2_X, sizeof(B2_X));
        mutate_genome(current, true);
        memcpy(W1_X, current.w1, sizeof(W1_X)); memcpy(B1_X, current.b1, sizeof(B1_X));
        memcpy(W2_X, current.w2, sizeof(W2_X)); memcpy(B2_X, current.b2, sizeof(B2_X));
    } else {
        memcpy(current.w1, W1_O, sizeof(W1_O)); memcpy(current.b1, B1_O, sizeof(B1_O));
        memcpy(current.w2, W2_O, sizeof(W2_O)); memcpy(current.b2, B2_O, sizeof(B2_O));
        mutate_genome(current, false);
        memcpy(W1_O, current.w1, sizeof(W1_O)); memcpy(B1_O, current.b1, sizeof(B1_O));
        memcpy(W2_O, current.w2, sizeof(W2_O)); memcpy(B2_O, current.b2, sizeof(B2_O));
    }
}

void train_on_chip_population() {
    total_generations++;
    for (int p = 0; p < POPULATION_SIZE; p++) {
        for (int i = 0; i < HIDDEN_SIZE; i++) {
            for (int j = 0; j < INPUT_SIZE; j++) population[p].w1[i][j] = random(-20, 20);
            population[p].b1[i] = random(-5, 5);
        }
        for (int i = 0; i < OUTPUT_SIZE; i++) {
            for (int j = 0; j < HIDDEN_SIZE; j++) population[p].w2[i][j] = random(-20, 20);
            population[p].b2[i] = random(-5, 5);
        }
    }
    // Seed initial operational profiles with array zero elements
    memcpy(W1_X, population[0].w1, sizeof(W1_X)); memcpy(B1_X, population[0].b1, sizeof(B1_X));
    memcpy(W2_X, population[0].w2, sizeof(W2_X)); memcpy(B2_X, population[0].b2, sizeof(B2_X));
    memcpy(W1_O, population[1].w1, sizeof(W1_O)); memcpy(B1_O, population[1].b1, sizeof(B1_O));
    memcpy(W2_O, population[1].w2, sizeof(W2_O)); memcpy(B2_O, population[1].b2, sizeof(B2_O));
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
    M5Cardputer.Display.setRotation(1);

    train_on_chip_population();

    memset(&game, 0, sizeof(game));
    game.is_x_turn = true;
    update_screen_telemetry();
}

void loop() {
    M5Cardputer.update();
    if (!game.game_over) {
        delay(50); // Speed up slightly to observe mutations faster

        int8_t active_move = calculate_calculated_nn_move(game.is_x_turn, game.board);
        game.board[active_move] = game.is_x_turn ? 1 : -1;

        game.status = check_game_status(game.board);
        if (game.status != 0) {
            game.game_over = true;
            total_games_played++;
        }

        game.is_x_turn = !game.is_x_turn;
    update_screen_telemetry();
    } else {
            // Evaluate terminal execution game over event logic states
        delay(500);
        if (game.status == 1) { // X won, mutate O
            trigger_loss_mutation(false);
        } else if (game.status == 2) { // O won, mutate X
            trigger_loss_mutation(true);
        } else if (game.status == 3) { // Draw: slight mutation injection to   break patterns
        if (random(0,2) == 0) trigger_loss_mutation(true);
        else trigger_loss_mutation(false);
        }
        if (total_games_played % 15 == 0) {
            total_generations++; // Step up generation count over runtime windows
        }
// Clean slate reset
        memset(&game, 0, sizeof(game));
        game.is_x_turn = true;
        update_screen_telemetry();
    }
}
