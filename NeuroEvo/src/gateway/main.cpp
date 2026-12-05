// Gateway firmware, step 2a: draws the Tic-Tac-Toe board on the 2.8"
// ILI9341 and reads the XPT2046 touch. Until the ESP-NOW link (step 2b)
// brings in the player nodes, two stand-in players fill the board:
//   DEMO  : the built-in heuristic and random players play each other
//   TOUCH : tap a cell to play the side to move (both sides by hand)
// Buttons: NEW starts a new game, MODE switches DEMO / TOUCH.
// Serial (115200) prints raw touch values for calibration and each result.
#include <Arduino.h>
#include <GatewayUi.h>
#include <NeuroEvo.h>
#include <TicTacToe.h>
#if __has_include(<esp_random.h>)
#include <esp_random.h>
#endif

#include "Display.h"
#include "Xpt2046.h"

// Landscape, 320x240. GUESS: 1 or 3 depending on how the panel is mounted;
// pick the one where the text reads the right way up.
#define DISPLAY_ROTATION 1

// Touch pins from the buyer comment (separate bus, bit-banged).
namespace tpins {
constexpr int kClk = 42, kCs = 1, kDin = 2, kDout = 41;
}

static const uint32_t kTouchPollMs = 15;
static const uint32_t kDemoMoveMs = 700;
static const uint32_t kDemoEndMs = 2500;

static GatewayLcd lcd;
static LcdCanvas canvas(lcd);
static Xpt2046 touch(tpins::kClk, tpins::kCs, tpins::kDin, tpins::kDout);
static gwui::TapDetector taps;
static gwui::Match match("Vegeta", "Goku");
static neuroevo::Rng rng;

static gwui::TouchCal makeTouchCal() {
    gwui::TouchCal cal;   // raw range 200..3900 from the buyer comment
    // GUESS for DISPLAY_ROTATION 1: the panel's long side is the touch's Y
    // axis. If taps land in the wrong place, touch the four corners, read the
    // raw values on the serial monitor and adjust these.
    cal.swapXY = true;
    cal.invertX = false;
    cal.invertY = false;
    return cal;
}
static const gwui::TouchCal touchCal = makeTouchCal();

static bool demoMode = true;
static uint32_t nextDemoMs = 0, lastTouchMs = 0;

static gwui::PanelExtras extras() { return {demoMode ? "DEMO" : "TOUCH", "nodes: none"}; }

static void redrawAll() { gwui::BoardView::drawAll(canvas, match, extras()); }

static void startGame() {
    match.newGame();
    redrawAll();
    nextDemoMs = millis() + kDemoMoveMs;
}

static void logResult() {
    ttt::Status st = match.status();
    if (st == ttt::kPlaying) return;
    if (st == ttt::kDraw) Serial.printf("game %u: draw\n", match.gameId());
    else Serial.printf("game %u: %s wins\n", match.gameId(), match.name(match.playerOf(st == ttt::kXWins ? 1 : -1)));
    Serial.printf("score %s %u, %s %u, draws %u\n", match.name(0), match.wins(0), match.name(1), match.wins(1),
                  match.draws());
}

static void playCell(int cell) {
    int before = match.lastMove();
    if (match.play(cell) != gwui::Match::kOk) return;
    gwui::BoardView::drawMove(canvas, match, before, extras());
    logResult();
}

// Stand-ins for the nodes: player 0 plays the heuristic (win, block, else
// random), player 1 plays at random, so the score moves and the screen shows
// wins, losses and draws.
static void demoStep() {
    if (match.status() != ttt::kPlaying) {
        startGame();
        return;
    }
    int8_t side = match.toMove();
    int cell = match.playerOf(side) == 0 ? ttt::heuristicPickMove(match.board(), side, rng)
                                         : ttt::randomPickMove(match.board(), rng);
    playCell(cell);
    nextDemoMs = millis() + (match.status() == ttt::kPlaying ? kDemoMoveMs : kDemoEndMs);
}

static void handleTap(int x, int y) {
    switch (gwui::BoardView::buttonAt(x, y)) {
        case gwui::Button::kNew: startGame(); return;
        case gwui::Button::kMode:
            demoMode = !demoMode;
            redrawAll();
            nextDemoMs = millis() + kDemoMoveMs;
            return;
        default: break;
    }
    if (!demoMode) {
        int cell = gwui::BoardView::cellAt(x, y);
        if (cell >= 0) playCell(cell);
    }
}

static void pollTouch() {
    int rawX = 0, rawY = 0, z = 0;
    bool pressed = touch.read(rawX, rawY, z);
    if (!taps.feed(pressed)) return;
    int x, y;
    touchCal.map(rawX, rawY, x, y);
    Serial.printf("tap raw %d,%d z %d -> screen %d,%d\n", rawX, rawY, z, x, y);
    lcd.fillCircle(x, y, 2, TFT_MAGENTA);   // shows where the tap landed, until the next redraw
    handleTap(x, y);
}

void setup() {
    Serial.begin(115200);
    lcd.init();
    lcd.setRotation(DISPLAY_ROTATION);
    lcd.setBrightness(200);
    touch.begin();
    rng.reseed(esp_random());
    redrawAll();
    nextDemoMs = millis() + kDemoMoveMs;
    Serial.println("gateway: display up; DEMO mode. Tap MODE for TOUCH.");
}

void loop() {
    uint32_t now = millis();
    if (now - lastTouchMs >= kTouchPollMs) {
        lastTouchMs = now;
        pollTouch();
    }
    if (demoMode && (int32_t)(now - nextDemoMs) >= 0) demoStep();
    delay(1);
}
