// Gateway firmware, step 2a: draws the Tic-Tac-Toe board on the 2.8"
// ILI9341 and reads the XPT2046 touch. Until the ESP-NOW link (step 2b)
// brings in the player nodes, two stand-in players fill the board:
//   DEMO  : the built-in heuristic and random players play each other
//   TOUCH : tap a cell to play the side to move (both sides by hand)
// Buttons: NEW starts a new game, MODE switches DEMO / TOUCH.
// Touch calibration (three taps on crosshairs) runs on the first boot, or
// when the screen is held while the board starts; it is saved in flash.
// Serial (115200) prints every tap (raw and screen) and each result.
#include <Arduino.h>
#include <GatewayUi.h>
#include <NeuroEvo.h>
#include <Preferences.h>
#include <TicTacToe.h>
#if __has_include(<esp_random.h>)
#include <esp_random.h>
#endif

#include "Display.h"
#include "Xpt2046.h"

// Landscape, 320x240. GUESS: 1 or 3. androidcrypto's sketches run this board
// upright in portrait with rotation 2, so landscape is 1 or 3 depending on
// which way the board is turned. Touch needs no change: calibration follows.
#define DISPLAY_ROTATION 1

// Touch pins from the buyer comment and androidcrypto's sketches (own bus, bit-banged here).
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

static const char* kCalNamespace = "gw_touch";
// One calibration per rotation: turning the screen changes which raw axis is which.
#define CAL_KEY_FOR(r) "cal" #r
#define CAL_KEY_EXPAND(r) CAL_KEY_FOR(r)
static const char* kCalKey = CAL_KEY_EXPAND(DISPLAY_ROTATION);
static gwui::TouchCal touchCal;   // replaced by the saved or new calibration in setup()

// ---------------------------------------------------------------------------
// Touch calibration

static bool loadTouchCal() {
    Preferences p;
    if (!p.begin(kCalNamespace, true)) return false;
    gwui::TouchCal c;
    bool ok = p.getBytesLength(kCalKey) == sizeof c && p.getBytes(kCalKey, &c, sizeof c) == sizeof c;
    p.end();
    // a save from another rotation or an older layout does not fit: recalibrate
    if (!ok || !c.plausible() || c.width != lcd.width() || c.height != lcd.height()) return false;
    touchCal = c;
    return true;
}

static void saveTouchCal() {
    Preferences p;
    if (!p.begin(kCalNamespace, false)) return;
    p.putBytes(kCalKey, &touchCal, sizeof touchCal);
    p.end();
}

// Waits for one firm press and returns its averaged raw position. Samples
// from the first and last moments of a press are the noisiest, so the
// middle of the press is used.
static void waitPressRaw(int& rawX, int& rawY) {
    for (;;) {
        long sx = 0, sy = 0;
        int n = 0, rx, ry, z;
        while (!touch.read(rx, ry, z)) delay(10);
        delay(60);   // let the finger settle
        while (touch.read(rx, ry, z)) {
            if (n < 32) { sx += rx; sy += ry; n++; }
            delay(10);
        }
        delay(150);   // released: wait out the bounce
        if (n >= 4) {
            rawX = (int)(sx / n);
            rawY = (int)(sy / n);
            return;
        }
    }
}

static void drawCrosshair(int x, int y, uint16_t c) {
    lcd.drawFastHLine(x - 12, y, 25, c);
    lcd.drawFastVLine(x, y - 12, 25, c);
    lcd.drawCircle(x, y, 6, c);
}

static void runTouchCalibration() {
    gwui::CalTargets t = gwui::calTargets(lcd.width(), lcd.height());
    for (;;) {
        int rx[3], ry[3];
        lcd.fillScreen(TFT_BLACK);
        lcd.setTextSize(2);
        lcd.setTextColor(TFT_WHITE);
        lcd.setCursor(40, 100);
        lcd.print("Touch calibration");
        lcd.setTextSize(1);
        lcd.setCursor(40, 124);
        lcd.print("Tap the centre of each cross.");
        for (int i = 0; i < 3; i++) {
            drawCrosshair(t.x[i], t.y[i], TFT_YELLOW);
            waitPressRaw(rx[i], ry[i]);
            Serial.printf("cal point %d (%d,%d): raw %d,%d\n", i, t.x[i], t.y[i], rx[i], ry[i]);
            drawCrosshair(t.x[i], t.y[i], TFT_DARKGREY);
        }
        if (gwui::calibrateTouch(rx, ry, lcd.width(), lcd.height(), touchCal)) break;
        lcd.setTextColor(TFT_RED);
        lcd.setCursor(40, 140);
        lcd.print("Taps did not make sense, again...");
        Serial.println("cal: rejected, retrying");
        delay(1500);
    }
    saveTouchCal();
    Serial.printf("cal saved: swapXY %d  x %d..%d  y %d..%d\n", touchCal.swapXY, touchCal.xAt0, touchCal.xAtMax,
                  touchCal.yAt0, touchCal.yAtMax);
}

// ---------------------------------------------------------------------------
// Game screen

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

    int rx, ry, z;
    bool held = touch.read(rx, ry, z);   // finger on the screen at power-up: recalibrate
    if (held || !loadTouchCal()) {
        if (held) {
            lcd.fillScreen(TFT_BLACK);
            lcd.setCursor(40, 110);
            lcd.setTextColor(TFT_WHITE);
            lcd.print("Release to calibrate");
            while (touch.read(rx, ry, z)) delay(10);
            delay(300);
        }
        runTouchCalibration();
    }
    redrawAll();
    nextDemoMs = millis() + kDemoMoveMs;
    // The pio env is based on the 8 MB DevKitC board definition; these show the N16R8 settings took.
    Serial.printf("gateway: flash %u MB, PSRAM %u KB\n", (unsigned)(ESP.getFlashChipSize() >> 20),
                  (unsigned)(ESP.getPsramSize() >> 10));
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
