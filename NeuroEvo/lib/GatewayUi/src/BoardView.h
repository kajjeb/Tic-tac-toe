#pragma once
// Layout and drawing of the gateway screen, 320x240 landscape: the board on
// the left, the score panel and two touch buttons on the right. Draws only
// through Canvas, so the whole screen can be checked on the PC.
#include <stdint.h>

#include "Canvas.h"
#include "Match.h"

namespace gwui {

struct Rect {
    int16_t x, y, w, h;
    bool contains(int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; }
};

namespace layout {
constexpr int kWidth = 320, kHeight = 240;
constexpr int kCell = 72;                     // 3 x 72 = 216 px board
constexpr int kBoardX = 6, kBoardY = 12;
constexpr int kPanelX = 232, kPanelW = kWidth - kPanelX - 4;
constexpr Rect kNewButton = {kPanelX, 196, 40, 38};
constexpr Rect kModeButton = {kPanelX + 44, 196, 40, 38};
}  // namespace layout

enum class Button : int8_t { kNone = -1, kNew = 0, kMode = 1 };

// What the panel shows besides the match itself. The firmware fills it.
struct PanelExtras {
    const char* mode;    // e.g. "DEMO" or "TOUCH"
    const char* footer;  // e.g. "nodes: none"
};

class BoardView {
public:
    static Rect cellRect(int cell);
    // Cell under a screen point, or -1 (the grid lines count as outside, so a
    // tap right on a line is ignored rather than guessed).
    static int cellAt(int x, int y);
    static Button buttonAt(int x, int y);

    // Whole screen. Use after a mode change or a new game.
    static void drawAll(Canvas& c, const Match& m, const PanelExtras& e);
    // Only what a move changes: that cell, the previous last-move marker,
    // the win line and the panel.
    static void drawMove(Canvas& c, const Match& m, int previousLastMove, const PanelExtras& e);
    static void drawPanel(Canvas& c, const Match& m, const PanelExtras& e);

private:
    static void drawGrid(Canvas& c);
    static void drawCell(Canvas& c, const Match& m, int cell);
    static void drawWinLine(Canvas& c, const Match& m);
    static void drawButtons(Canvas& c);
};

}  // namespace gwui
