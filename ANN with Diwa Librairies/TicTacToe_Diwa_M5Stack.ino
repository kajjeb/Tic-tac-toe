#include <M5Cardputer.h>
#include <Preferences.h>
#include <diwa.h> // Include the Diwa AI/ML Library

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

// Raw weights buffer for saving/loading from NVS flash
typedef struct {
    float w1[HIDDEN_SIZE][INPUT_SIZE];
    float b1[HIDDEN_SIZE];
    float w2[OUTPUT_SIZE][HIDDEN_SIZE];
    float b2[OUTPUT_SIZE];
    int16_t fitness;
} GenomeBuffer;

GameState game;
Preferences preferences;

// Declare the Diwa neural network instances for X and O
Diwa nn_x(INPUT_SIZE, HIDDEN_SIZE, OUTPUT_SIZE);
Diwa nn_o(INPUT_SIZE, HIDDEN_SIZE, OUTPUT_SIZE);

// Keep an explicit array configuration tracking the fitness of each slot
int16_t population_fitness[POPULATION_SIZE];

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
int8_t last_mutated_layer = 0; // 1 = Hidden, 2 = Output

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
    M5Cardputer.Display.print("[HIDDEN] ");
    M5Cardputer.Display.setTextColor(last_mutated_layer == 2 ? last_mutation_color : DARKGREY);
    M5Cardputer.Display.print("[OUTPUT]");
}

// ============================================================================
// 4. ON-DEVICE INFERENCE ENGINE VIA DIWA
// ============================================================================
int8_t calculate_calculated_nn_move(bool is_x, const int8_t board[INPUT_SIZE]) {
    float input_signals[INPUT_SIZE];
    
    // Normalize board signals to floating numbers for Diwa layout processing
    for (int i = 0; i < INPUT_SIZE; i++) {
        input_signals[i] = (float)board[i];
    }

    // Execute the Feedforward task through the specific Diwa context instance
    if (is_x) {
        nn_x.inference(input_signals);
    } else {
        nn_o.inference(input_signals);
    }

    int8_t best_move = -1;
    float max_logit = -100000.0f;

    for (int i = 0; i < OUTPUT_SIZE; i++) {
        if (board[i] == 0) {
            float logit = is_x ? nn_x.get_output(i) : nn_o.get_output(i);
            if (logit > max_logit) {
                max_logit = logit;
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
// 5. GENETIC ENGINE & LAYER MUTATION MODIFIERS
// ============================================================================
void mutate_diwa_network(Diwa &net, bool is_x) {
    network_mutations_count++;
    int hidden_muts = 0;
    int output_muts = 0;

    // Mutate Hidden Layer Nodes (Weights & Biases)
    for (int i = 0; i < HIDDEN_SIZE; i++) {
        for (int j = 0; j < INPUT_SIZE; j++) {
            if ((random(0, 100) / 100.0f) < MUTATION_RATE) {
                float delta = (random(-MUTATION_RANGE, MUTATION_RANGE + 1)) * 0.1f;
                net.set_hidden_weight(i, j, net.get_hidden_weight(i, j) + delta);
                hidden_muts++;
            }
        }
        if ((random(0, 100) / 100.0f) < MUTATION_RATE) {
            float delta = (random(-2, 3)) * 0.1f;
            net.set_hidden_bias(i, net.get_hidden_bias(i) + delta);
        }
    }

    // Mutate Output Layer Nodes (Weights & Biases)
    for (int i = 0; i < OUTPUT_SIZE; i++) {
        for (int j = 0; j < HIDDEN_SIZE; j++) {
            if ((random(0, 100) / 100.0f) < MUTATION_RATE) {
                float delta = (random(-MUTATION_RANGE, MUTATION_RANGE + 1)) * 0.1f;
                net.set_output_weight(i, j, net.get_output_weight(i, j) + delta);
                output_muts++;
            }
        }
        if ((random(0, 100) / 100.0f) < MUTATION_RATE) {
            float delta = (random(-2, 3)) * 0.1f;
            net.set_output_bias(i, net.get_output_bias(i) + delta);
        }
    }

    last_mutation_color = is_x ? GREEN : RED;
    last_mutated_layer = (hidden_muts >= output_muts) ? 1 : 2;
    last_mutation_event = String(is_x ? "P" + String(current_idx_x) : "P" + String(current_idx_o)) + 
                          (last_mutated_layer == 1 ? " Hid" : " Out") + 
                          " (Δ" + String(max(hidden_muts, output_muts)) + ")";
}

// Helper to bundle and extract weights into a structured block
void extract_to_buffer(Diwa &net, GenomeBuffer &buf) {
    for (int i = 0; i < HIDDEN_SIZE; i++) {
        for (int j = 0; j < INPUT_SIZE; j++) buf.w1[i][j] = net.get_hidden_weight(i, j);
        buf.b1[i] = net.get_hidden_bias(i);
    }
    for (int i = 0; i < OUTPUT_SIZE; i++) {
        for (int j = 0; j < HIDDEN_SIZE; j++) buf.w2[i][j] = net.get_output_weight(i, j);
        buf.b2[i] = net.get_output_bias(i);
    }
}

// Helper to inject a structural block back into a active runtime network
void inject_from_buffer(Diwa &net, const GenomeBuffer &buf) {
    for (int i = 0; i < HIDDEN_SIZE; i++) {
        for (int j = 0; j < INPUT_SIZE; j++) net.set_hidden_weight(i, j, buf.w1[i][j]);
        net.set_hidden_bias(i, buf.b1[i]);
    }
    for (int i = 0; i < OUTPUT_SIZE; i++) {
        for (int j = 0; j < HIDDEN_SIZE; j++) net.set_output_weight(i, j, buf.w2[i][j]);
        net.set_output_bias(i, buf.b2[i]);
    }
}

// Saves a specific active layout straight down into NVS storage slots
void save_individual_to_flash(int pop_idx, Diwa &net, int16_t fitness) {
    preferences.begin("diwa_tictactoe", false);
    String key_prefix = "p" + String(pop_idx);
    
    GenomeBuffer buf;
    extract_to_buffer(net, buf);
    
    preferences.putBytes((key_prefix + "_w1").c_str(), buf.w1, sizeof(buf.w1));
    preferences.putBytes((key_prefix + "_b1").c_str(), buf.b1, sizeof(buf.b1));
    preferences.putBytes((key_prefix + "_w2").c_str(), buf.w2, sizeof(buf.w2));
    preferences.putBytes((key_prefix + "_b2").c_str(), buf.b2, sizeof(buf.b2));
    preferences.putShort((key_prefix + "_fit").c_str(), fitness);
    preferences.end();
}

// Fetches a specific index slot from NVS and populates the given network
void load_individual_from_flash(int pop_idx, Diwa &net) {
    preferences.begin("diwa_tictactoe", true);
    String key_prefix = "p" + String(pop_idx);
    
    if (preferences.isKey((key_prefix + "_w1").c_str())) {
        GenomeBuffer buf;
        preferences.getBytes((key_prefix + "_w1").c_str(), buf.w1, sizeof(buf.w1));
        preferences.getBytes((key_prefix + "_b1").c_str(), buf.b1, sizeof(buf.b1));
        preferences.getBytes((key_prefix + "_w2").c_str(), buf.w2, sizeof(buf.w2));
        preferences.getBytes((key_prefix + "_b2").c_str(), buf.b2, sizeof(buf.b2));
        inject_from_buffer(net, buf);
        population_fitness[pop_idx] = preferences.getShort((key_prefix + "_fit").c_str(), 0);
    } else {
        // Random Initialization if empty
        net.initialize();
        population_fitness[pop_idx] = 0;
    }
    preferences.end();
}

void save_elite_to_flash() {
    int best_idx = 0;
    int16_t max_fitness = -32768;
    
    for (int p = 0; p < POPULATION_SIZE; p++) {
        if (population_fitness[p] > max_fitness) {
            max_fitness = population_fitness[p];
            best_idx = p;
        }
    }
    
    // Save elite specifically under a unique standalone namespace alias
    preferences.begin("diwa_elite", false);
    GenomeBuffer buf;
    if (best_idx == current_idx_x) extract_to_buffer(nn_x, buf);
    else if (best_idx == current_idx_o) extract_to_buffer(nn_o, buf);
    else {
        // If the current elite isn't cached, transient load its structure to extract it safely
        Diwa temp_net(INPUT_SIZE, HIDDEN_SIZE, OUTPUT_SIZE);
        load_individual_from_flash(best_idx, temp_net);
        extract_to_buffer(temp_net, buf);
    }
    
    preferences.putBytes("elite_w1", buf.w1, sizeof(buf.w1));
    preferences.putBytes("elite_b1", buf.b1, sizeof(buf.b1));
    preferences.putBytes("elite_w2", buf.w2, sizeof(buf.w2));
    preferences.putBytes("elite_b2", buf.b2, sizeof(buf.b2));
    preferences.putShort("elite_fit", max_fitness);
    preferences.end();
}

void trigger_loss_mutation(bool mutate_x) {
    if (mutate_x) {
        mutate_diwa_network(nn_x, true);
        save_individual_to_flash(current_idx_x, nn_x, population_fitness[current_idx_x]);
    } else {
        mutate_diwa_network(nn_o, false);
        save_individual_to_flash(current_idx_o, nn_o, population_fitness[current_idx_o]);
    }
}

void train_on_chip_population() {
    // Check if population exists, otherwise populate slots dynamically
    preferences.begin("diwa_tictactoe", true);
    bool populated = preferences.isKey("p0_w1");
    preferences.end();

    if (!populated) {
        for (int p = 0; p < POPULATION_SIZE; p++) {
            Diwa temp_net(INPUT_SIZE, HIDDEN_SIZE, OUTPUT_SIZE);
            temp_net.initialize(); // Uses Diwa's internal random weight generator
            population_fitness[p] = 0;
            save_individual_to_flash(p, temp_net, 0);
        }
        
        // Overwrite slot 0 if a structural elite baseline survives in the system namespace
        preferences.begin("diwa_elite", true);
        if (preferences.isKey("elite_w1")) {
            GenomeBuffer buf;
            preferences.getBytes("elite_w1", buf.w1, sizeof(buf.w1));
            preferences.getBytes("elite_b1", buf.b1, sizeof(buf.b1));
            preferences.getBytes("elite_w2", buf.w2, sizeof(buf.w2));
            preferences.getBytes("elite_b2", buf.b2, sizeof(buf.b2));
            int16_t elite_fit = preferences.getShort("elite_fit", 0);
            
            Diwa temp_net(INPUT_SIZE, HIDDEN_SIZE, OUTPUT_SIZE);
            inject_from_buffer(temp_net, buf);
            save_individual_to_flash(0, temp_net, elite_fit);
        }
        preferences.end();
    }

    current_idx_x = 0;
    current_idx_o = 1;
    load_individual_from_flash(current_idx_x, nn_x);
    load_individual_from_flash(current_idx_o, nn_o);
}

void advance_tournament_selection(bool x_won, bool o_won) {
    if (x_won) {
        population_fitness[current_idx_x] += 3;
        population_fitness[current_idx_o] -= 1;
        save_individual_to_flash(current_idx_x, nn_x, population_fitness[current_idx_x]);
        save_individual_to_flash(current_idx_o, nn_o, population_fitness[current_idx_o]);

        current_idx_o = (current_idx_o + 1) % POPULATION_SIZE;
        if (current_idx_o == current_idx_x) current_idx_o = (current_idx_o + 1) % POPULATION_SIZE;
        load_individual_from_flash(current_idx_o, nn_o);
    } 
    else if (o_won) {
        population_fitness[current_idx_o] += 3;
        population_fitness[current_idx_x] -= 1;
        save_individual_to_flash(current_idx_x, nn_x, population_fitness[current_idx_x]);
        save_individual_to_flash(current_idx_o, nn_o, population_fitness[current_idx_o]);

        current_idx_x = (current_idx_x + 1) % POPULATION_SIZE;
        if (current_idx_x == current_idx_o) current_idx_x = (current_idx_x + 1) % POPULATION_SIZE;
        load_individual_from_flash(current_idx_x, nn_x);
    } 
    else { // Draw state
        save_individual_to_flash(current_idx_x, nn_x, population_fitness[current_idx_x]);
        save_individual_to_flash(current_idx_o, nn_o, population_fitness[current_idx_o]);

        current_idx_x = (current_idx_x + 1) % POPULATION_SIZE;
        current_idx_o = (current_idx_x + 1) % POPULATION_SIZE;
        if (current_idx_o == current_idx_x) current_idx_o = (current_idx_o + 1) % POPULATION_SIZE;
        
        load_individual_from_flash(current_idx_x, nn_x);
        load_individual_from_flash(current_idx_o, nn_o);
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
    M5Cardputer.Display.setRotation(1);

    train_on_chip_population();

    memset(&game, 0, sizeof(game));
    next_game_starts_as_x = true;
    game.is_x_turn = next_game_starts_as_x;
    next_game_starts_as_x = !next_game_starts_as_x;
    
    update_screen_telemetry();
}

void loop() {
    M5Cardputer.update();
    if (!game.game_over) {
        delay(30);

        int8_t active_move = calculate_calculated_nn_move(game.is_x_turn, game.board);
        game.board[active_move] = game.is_x_turn ? 1 : -1;

        game.status = check_game_status(game.board);
        if (game.status != 0) {
            game.game_over = true;
            total_games_played++;
            if (total_games_played % POPULATION_SIZE == 0) {
                total_generations++;
                save_elite_to_flash();
            }
        }

        game.is_x_turn = !game.is_x_turn;
        update_screen_telemetry();
    } else {
        delay(400);
        
        bool x_won = (game.status == 1);
        bool o_won = (game.status == 2);

        if (x_won) { 
            trigger_loss_mutation(false); // Mutate O
        } else if (o_won) { 
            trigger_loss_mutation(true);  // Mutate X
        } else if (game.status == 3) {
            if (random(0, 2) == 0) trigger_loss_mutation(true);
            else trigger_loss_mutation(false);
        }

        advance_tournament_selection(x_won, o_won);

        memset(&game, 0, sizeof(game));
        game.is_x_turn = next_game_starts_as_x;
        next_game_starts_as_x = !next_game_starts_as_x;
        
        update_screen_telemetry();
    }
}
