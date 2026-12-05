// Tic-Tac-Toe trainer for the M5Stack Cardputer, on the NeuroEvo library.
// Same behaviour as reference/TicTacToe_ANN_M5StackV3_learning.ino: the
// training itself lives in lib/TicTacToe; this file is only screen, keys and flash.
//
// Keys:  W = toggle TRAIN / WATCH   B = run sampled benchmark   S = save now
//        R = reset training (press twice to confirm; wipes the saved champion)
#include <M5Cardputer.h>
#include <NeuroEvo.h>
#include <Preferences.h>
#include <PreferencesStorage.h>
#include <TicTacToe.h>
#if __has_include(<esp_random.h>)
#include <esp_random.h>   // ESP-IDF 5 (Arduino core 3); core 2 declares esp_random() via Arduino.h
#endif
#include <stdarg.h>

// Cardputer is 240x135 in landscape. 0 is right on this unit (checked on the device).
#define DISPLAY_ROTATION 0

static const char* kNamespace = "ttt_v4";   // v4: library record format (v3 was the sketch)
static const uint16_t kDataVersion = 4;
static const char* kKey = "champ";

static const uint32_t kSaveMinIntervalMs = 30000;   // at most one automatic flash write per 30 s
static const uint32_t kPanelRefreshMs = 500;
static const uint32_t kWatchMoveMs = 450;
static const uint32_t kWatchEndMs = 1400;
static const int kBenchGamesPerSide = 100;

static ttt::Context ctx;   // solved table and DP scratch, about 59 KB
static neuroevo::Rng rng;
static neuroevo::PreferencesStorage storage(kNamespace);
static void pollInput(void*);
static ttt::Evo evo(ttt::fitness, &ctx, rng, ttt::randomInit);

struct BenchResult {
    bool valid;
    uint16_t rndW, rndD, rndL, heuW, heuD, heuL, mmD, mmL, games;
};

struct WatchState {
    int8_t board[9];
    int player;   // +1 = X (moves first), -1 = O
    bool netFirst;
    ttt::Opponent opp;
    bool over;
    int8_t result;   // +1 net won, 0 draw, -1 net lost
    uint16_t w, d, l;
    uint32_t gameNo;
};

static bool unsavedImprovement = false, savedOnce = false;
static uint32_t lastSaveMs = 0;
static bool watchMode = false;
static BenchResult lastBench = {};
static WatchState watch;

// Keyboard sets flags; they run at safe points between generations.
static bool cmdToggle = false, cmdBench = false, cmdSave = false, cmdReset = false;
static uint32_t resetArmedMs = 0;
static char statusMsg[40] = "";
static uint32_t statusUntil = 0;

static uint32_t lastPanelMs = 0, rateMarkGens = 0, rateMarkMs = 0, gensRate10 = 0;

// ---------------------------------------------------------------------------
// Persistence

static void saveChampion() {
    neuroevo::ChampionMeta meta = {evo.generations(), (uint8_t)ctx.phase, {0, 0, 0}};
    neuroevo::saveChampion(storage, kKey, kDataVersion, evo.champion(), meta);
    lastSaveMs = millis();
    unsavedImprovement = false;
    savedOnce = true;
}

// Weights trained by the v3 sketch: separate keys, layout w1[16][18], b1, w2[9][16], b2.
static bool loadLegacyV3(ttt::Genome& g, neuroevo::ChampionMeta& meta) {
    Preferences p;
    if (!p.begin("ttt_v3", true)) return false;
    int8_t w1[16][18], b1[16], w2[9][16], b2[9];
    bool ok = p.isKey("w1") && p.getUChar("ver", 0) == 3 && p.getBytes("w1", w1, sizeof w1) == sizeof w1 &&
              p.getBytes("b1", b1, sizeof b1) == sizeof b1 && p.getBytes("w2", w2, sizeof w2) == sizeof w2 &&
              p.getBytes("b2", b2, sizeof b2) == sizeof b2;
    if (ok) {
        for (int h = 0; h < 16; h++) {
            for (int i = 0; i < 18; i++) ttt::Net::hiddenWeight(g, h, i) = w1[h][i];
            ttt::Net::hiddenBias(g, h) = b1[h];
        }
        for (int o = 0; o < 9; o++) {
            for (int h = 0; h < 16; h++) ttt::Net::outWeight(g, o, h) = w2[o][h];
            ttt::Net::outBias(g, o) = b2[o];
        }
        meta.phase = p.getUChar("phase", 1) == 2 ? 2 : 1;
        meta.generations = p.getUInt("gens", 0);
    }
    p.end();
    return ok;
}

static void maybeAutosave() {
    if (unsavedImprovement && millis() - lastSaveMs >= kSaveMinIntervalMs) saveChampion();
}

// ---------------------------------------------------------------------------
// Benchmark: sampled games, an independent check of the exact scores

static void runBenchmark() {
    BenchResult r = {};
    r.valid = true;
    const ttt::Genome& g = evo.champion();
    for (int side = 0; side < 2; side++) {
        for (int k = 0; k < kBenchGamesPerSide; k++) {
            int8_t x = ttt::playGame(g, side == 0, ttt::kRandom, ctx, rng);
            if (x > 0) r.rndW++; else if (x == 0) r.rndD++; else r.rndL++;
            x = ttt::playGame(g, side == 0, ttt::kHeuristic, ctx, rng);
            if (x > 0) r.heuW++; else if (x == 0) r.heuD++; else r.heuL++;
            x = ttt::playGame(g, side == 0, ttt::kPerfect, ctx, rng);
            if (x < 0) r.mmL++; else r.mmD++;
            pollInput(nullptr);
        }
    }
    r.games = 2 * kBenchGamesPerSide;
    lastBench = r;
}

// ---------------------------------------------------------------------------
// Display

static void setStatus(const char* msg) {
    strncpy(statusMsg, msg, sizeof(statusMsg) - 1);
    statusMsg[sizeof(statusMsg) - 1] = 0;
    statusUntil = millis() + 3000;
}

// Overwrites a line in place (black background, padded) so there is no flicker.
static void drawLine(int x, int y, uint16_t color, const char* fmt, ...) {
    char buf[48];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    M5Cardputer.Display.setTextColor(color, BLACK);
    M5Cardputer.Display.setCursor(x, y);
    M5Cardputer.Display.print(buf);
    int padTo = (240 - x) / 6 - 1;
    for (int n = (int)strlen(buf); n < padTo; n++) M5Cardputer.Display.print(' ');
}

static void drawTrainPanel() {
    M5Cardputer.Display.setTextSize(1);
    const ttt::Genome& champ = evo.champion();
    int mm = ttt::defenceScore(champ, ctx);
    int rs = ttt::randomScore(champ, ctx);
    int loss = ttt::kDefenceScale - mm;

    drawLine(5, 5, ORANGE, ctx.phase == 1 ? "TRAIN  PHASE 1: DEFENCE" : "TRAIN  PHASE 2: ATTACK");
    M5Cardputer.Display.drawFastHLine(0, 17, 240, DARKGREY);
    drawLine(5, 22, CYAN, "GEN   : %lu", (unsigned long)evo.generations());
    drawLine(5, 33, CYAN, "SPEED : %lu.%lu gens/s", (unsigned long)(gensRate10 / 10), (unsigned long)(gensRate10 % 10));
    // Heap now and its low-water mark since boot: the build report only counts static RAM.
    drawLine(5, 44, CYAN, "STALL : %lu  RAM %luK min %luK", (unsigned long)evo.generationsSinceImprovement(),
             (unsigned long)(ESP.getFreeHeap() / 1024), (unsigned long)(ESP.getMinFreeHeap() / 1024));
    drawLine(5, 58, GREEN, "vs PERFECT : lose %d.%02d%%", loss / 100, loss % 100);
    drawLine(5, 69, GREEN, "vs RANDOM  : score %d.%d%%", rs / 10, rs % 10);

    if (savedOnce && !unsavedImprovement) drawLine(5, 80, DARKGREY, "SAVED (flash is up to date)");
    else if (savedOnce) drawLine(5, 80, YELLOW, "improved since last save");
    else drawLine(5, 80, YELLOW, "NOT SAVED yet");

    if (lastBench.valid) {
        int g = lastBench.games ? lastBench.games : 1;
        drawLine(5, 91, LIGHTGREY, "BENCH %d games each (W/D/L %%)", lastBench.games);
        drawLine(5, 102, GREEN, "RND %d/%d/%d  HEU %d/%d/%d", lastBench.rndW * 100 / g, lastBench.rndD * 100 / g,
                 lastBench.rndL * 100 / g, lastBench.heuW * 100 / g, lastBench.heuD * 100 / g,
                 lastBench.heuL * 100 / g);
        drawLine(5, 113, YELLOW, "PERFECT: lose %d%% draw %d%%", lastBench.mmL * 100 / g, lastBench.mmD * 100 / g);
    } else {
        drawLine(5, 91, DARKGREY, "BENCH: press B to run");
        drawLine(5, 102, DARKGREY, "");
        drawLine(5, 113, DARKGREY, "");
    }

    if ((int32_t)(statusUntil - millis()) > 0) drawLine(5, 124, WHITE, "%s", statusMsg);
    else drawLine(5, 124, DARKGREY, "[W]atch [B]ench [S]ave [R]eset");
}

static void watchNewGame() {
    memset(watch.board, 0, sizeof(watch.board));
    watch.player = 1;
    watch.over = false;
    watch.result = 0;
    // cycle opponents random, heuristic, perfect; swap who moves first every 3 games
    watch.opp = (ttt::Opponent)(watch.gameNo % 3);
    watch.netFirst = ((watch.gameNo / 3) % 2) == 0;
    watch.gameNo++;
}

static void watchStep() {
    bool netTurn = (watch.player == 1) == watch.netFirst;
    int8_t mv;
    if (netTurn) mv = ttt::netPickMove(evo.champion(), watch.board, watch.player, rng);
    else if (watch.opp == ttt::kRandom) mv = ttt::randomPickMove(watch.board, rng);
    else if (watch.opp == ttt::kHeuristic) mv = ttt::heuristicPickMove(watch.board, watch.player, rng);
    else mv = ttt::perfectPickMove(ctx, watch.board, watch.player, rng);
    if (mv < 0) { watch.over = true; watch.result = 0; watch.d++; return; }
    watch.board[mv] = watch.player;
    ttt::Status st = ttt::status(watch.board);
    if (st != ttt::kPlaying) {
        watch.over = true;
        if (st == ttt::kDraw) { watch.result = 0; watch.d++; }
        else {
            bool netWon = (st == ttt::kXWins) == watch.netFirst;
            watch.result = netWon ? 1 : -1;
            if (netWon) watch.w++; else watch.l++;
        }
    }
    watch.player = -watch.player;
}

static void drawWatch() {
    M5Cardputer.Display.fillScreen(BLACK);
    M5Cardputer.Display.setTextSize(1);
    drawLine(5, 5, ORANGE, "WATCH  champion plays");
    M5Cardputer.Display.drawFastHLine(0, 17, 240, DARKGREY);

    const int ox = 15, oy = 28, cs = 28;
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) {
            int idx = i * 3 + j, x = ox + j * cs, y = oy + i * cs;
            M5Cardputer.Display.drawRect(x, y, cs, cs, WHITE);
            M5Cardputer.Display.setCursor(x + 11, y + 10);
            if (watch.board[idx] == 1) { M5Cardputer.Display.setTextColor(GREEN); M5Cardputer.Display.print("X"); }
            else if (watch.board[idx] == -1) { M5Cardputer.Display.setTextColor(RED); M5Cardputer.Display.print("O"); }
        }
    }
    static const char* oppName[3] = {"RANDOM", "HEURISTIC", "PERFECT"};
    drawLine(110, 28, CYAN, "OPP: %s", oppName[watch.opp]);
    drawLine(110, 40, watch.netFirst ? GREEN : RED, "NET plays %s", watch.netFirst ? "X (1st)" : "O (2nd)");
    if (!watch.over) drawLine(110, 56, WHITE, "thinking...");
    else if (watch.result > 0) drawLine(110, 56, GREEN, "NET WINS");
    else if (watch.result < 0) drawLine(110, 56, RED, "NET LOSES");
    else drawLine(110, 56, YELLOW, "DRAW");
    drawLine(110, 76, LIGHTGREY, "W %u  D %u  L %u", (unsigned)watch.w, (unsigned)watch.d, (unsigned)watch.l);
    drawLine(110, 88, DARKGREY, "gen %lu  ph %d", (unsigned long)evo.generations(), ctx.phase);
    drawLine(5, 124, DARKGREY, "[W] back to training");
}

// ---------------------------------------------------------------------------
// Input

static void handleKeyboard() {
    if (!(M5Cardputer.Keyboard.isChange() && M5Cardputer.Keyboard.isPressed())) return;
    Keyboard_Class::KeysState ks = M5Cardputer.Keyboard.keysState();
    for (char c : ks.word) {
        if (c == 'w' || c == 'W') cmdToggle = true;
        else if (c == 'b' || c == 'B') cmdBench = true;
        else if (c == 's' || c == 'S') cmdSave = true;
        else if (c == 'r' || c == 'R') {
            if (resetArmedMs != 0 && millis() - resetArmedMs < 3000) { cmdReset = true; resetArmedMs = 0; }
            else { resetArmedMs = millis(); setStatus("R again = wipe & restart"); }
        }
    }
}

// Also the engine's tick: runs between child evaluations so key taps are not missed.
static void pollInput(void*) {
    M5Cardputer.update();
    handleKeyboard();
    yield();
}

static void waitMs(uint32_t ms) {
    uint32_t t0 = millis();
    do { pollInput(nullptr); delay(10); } while (millis() - t0 < ms);
}

static void resetTraining() {
    storage.clear();
    ctx.phase = 1;
    evo.setGenerations(0);
    savedOnce = false;
    unsavedImprovement = false;
    lastBench.valid = false;
    evo.init();
    rateMarkGens = 0;
    rateMarkMs = millis();
    gensRate10 = 0;
    setStatus("training reset");
}

static void processCommands() {
    if (cmdToggle) {
        cmdToggle = false;
        watchMode = !watchMode;
        if (watchMode) {
            memset(&watch, 0, sizeof(watch));
            watchNewGame();
            drawWatch();
        } else {
            M5Cardputer.Display.fillScreen(BLACK);
            drawTrainPanel();
        }
    }
    if (cmdBench) {
        cmdBench = false;
        setStatus("benchmarking...");
        if (!watchMode) drawTrainPanel();
        runBenchmark();
        setStatus("benchmark done");
        if (!watchMode) drawTrainPanel();
    }
    if (cmdSave) {
        cmdSave = false;
        saveChampion();
        setStatus("champion saved");
        if (!watchMode) drawTrainPanel();
    }
    if (cmdReset) {
        cmdReset = false;
        resetTraining();
        if (!watchMode) drawTrainPanel();
    }
}

// ---------------------------------------------------------------------------
// Memory report on the serial monitor, so the run-time numbers can be logged.
// Largest block matters for later allocations (ESP-NOW buffers); stack left is the
// loop task's 8 KB minus the deepest use so far.

static void logMemory() {
    static uint32_t lastLogMs = 0;
    uint32_t now = millis();
    if (lastLogMs != 0 && now - lastLogMs < 10000) return;
    lastLogMs = now;
    Serial.printf("[mem] gen %lu  heap free %lu  min free %lu  largest block %lu  of %lu  loop stack left %lu\n",
                  (unsigned long)evo.generations(), (unsigned long)ESP.getFreeHeap(),
                  (unsigned long)ESP.getMinFreeHeap(), (unsigned long)ESP.getMaxAllocHeap(),
                  (unsigned long)ESP.getHeapSize(), (unsigned long)uxTaskGetStackHighWaterMark(NULL));
}

void setup() {
    auto cfg = M5.config();
    M5Cardputer.begin(cfg, true);
    Serial.begin(115200);   // USB serial (CDC on boot); not left to M5Unified
    Serial.println("[boot] cardputer_ttt");
    M5Cardputer.Display.setRotation(DISPLAY_ROTATION);
    M5Cardputer.Display.fillScreen(BLACK);
    M5Cardputer.Display.setTextSize(1);
    drawLine(5, 5, ORANGE, "Solving minimax table...");

    rng.reseed(esp_random());
    ttt::setup(ctx);
    evo.setTick(pollInput);

    ttt::Genome saved;
    neuroevo::ChampionMeta meta = {};
    bool loaded = neuroevo::loadChampion(storage, kKey, kDataVersion, saved, meta);
    bool legacy = !loaded && loadLegacyV3(saved, meta);
    if (loaded || legacy) {
        ctx.phase = meta.phase == 2 ? 2 : 1;
        evo.setGenerations(meta.generations);
        evo.init(&saved);
        savedOnce = loaded;
        if (legacy) {
            saveChampion();   // carry the v3 champion into the new format; the old keys are left alone
            setStatus("imported v3 champion");
        }
    } else {
        evo.init();
    }

    rateMarkGens = evo.generations();
    rateMarkMs = millis();
    lastPanelMs = 0;
    logMemory();   // baseline after the tables and population are set up
    M5Cardputer.Display.fillScreen(BLACK);
    drawTrainPanel();
}

void loop() {
    processCommands();

    if (watchMode) {
        waitMs(watch.over ? kWatchEndMs : kWatchMoveMs);
        if (cmdToggle || cmdBench || cmdSave || cmdReset) return;   // handled next loop
        if (watch.over) watchNewGame();
        else watchStep();
        drawWatch();
        return;
    }

    if (evo.step()) unsavedImprovement = true;
    // Save a phase change at once: waiting for the 30 s autosave let a quick reset lose it.
    if (ttt::maybeAdvancePhase(evo, ctx)) saveChampion();
    maybeAutosave();

    uint32_t now = millis();
    if (now - lastPanelMs >= kPanelRefreshMs) {
        uint32_t dt = now - rateMarkMs;
        if (dt > 0) gensRate10 = (uint32_t)(((uint64_t)(evo.generations() - rateMarkGens) * 10000ULL) / dt);
        rateMarkGens = evo.generations();
        rateMarkMs = now;
        lastPanelMs = now;
        drawTrainPanel();
    }
    logMemory();
}
