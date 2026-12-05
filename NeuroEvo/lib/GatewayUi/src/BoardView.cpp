#include "BoardView.h"

#include <stdio.h>
#include <string.h>

namespace gwui {

using namespace layout;

static uint16_t markColor(int8_t mark) { return mark > 0 ? color::kGreen : color::kRed; }

Rect BoardView::cellRect(int cell) {
    return {(int16_t)(kBoardX + (cell % 3) * kCell), (int16_t)(kBoardY + (cell / 3) * kCell), kCell, kCell};
}

int BoardView::cellAt(int x, int y) {
    for (int i = 0; i < 9; i++) {
        Rect r = cellRect(i);
        Rect inner = {(int16_t)(r.x + 2), (int16_t)(r.y + 2), (int16_t)(r.w - 4), (int16_t)(r.h - 4)};
        if (inner.contains(x, y)) return i;
    }
    return -1;
}

Button BoardView::buttonAt(int x, int y) {
    if (kNewButton.contains(x, y)) return Button::kNew;
    if (kModeButton.contains(x, y)) return Button::kMode;
    return Button::kNone;
}

void BoardView::drawGrid(Canvas& c) {
    const int size = 3 * kCell;
    for (int k = 1; k < 3; k++) {
        // two pixels wide, so the lines stay visible at arm's length
        int x = kBoardX + k * kCell, y = kBoardY + k * kCell;
        c.fillRect(x - 1, kBoardY, 2, size, color::kWhite);
        c.fillRect(kBoardX, y - 1, size, 2, color::kWhite);
    }
}

void BoardView::drawCell(Canvas& c, const Match& m, int cell) {
    Rect r = cellRect(cell);
    // Clear inside the grid lines only, so the grid is never redrawn.
    c.fillRect(r.x + 2, r.y + 2, r.w - 4, r.h - 4, color::kBlack);
    int8_t v = m.board()[cell];
    const int pad = 16;
    if (v > 0) {
        int x0 = r.x + pad, y0 = r.y + pad, x1 = r.x + r.w - 1 - pad, y1 = r.y + r.h - 1 - pad;
        for (int t = -1; t <= 1; t++) {   // three 1-px lines make a 3-px stroke
            c.drawLine(x0 + t, y0, x1 + t, y1, color::kGreen);
            c.drawLine(x0 + t, y1, x1 + t, y0, color::kGreen);
        }
    } else if (v < 0) {
        int cx = r.x + r.w / 2, cy = r.y + r.h / 2, rad = r.w / 2 - pad;
        for (int t = 0; t < 3; t++) c.drawCircle(cx, cy, rad - t, color::kRed);
    }
    if (cell == m.lastMove()) c.drawRect(r.x + 4, r.y + 4, r.w - 8, r.h - 8, color::kCyan);
}

void BoardView::drawWinLine(Canvas& c, const Match& m) {
    int line = m.winLine();
    if (line < 0) return;
    Rect a = cellRect(Match::kLines[line][0]), b = cellRect(Match::kLines[line][2]);
    int x0 = a.x + a.w / 2, y0 = a.y + a.h / 2, x1 = b.x + b.w / 2, y1 = b.y + b.h / 2;
    for (int t = -2; t <= 2; t++) {
        // thicken across the line's direction: vertical lines shift in x, others in y
        if (x0 == x1) c.drawLine(x0 + t, y0, x1 + t, y1, color::kYellow);
        else c.drawLine(x0, y0 + t, x1, y1 + t, color::kYellow);
    }
}

void BoardView::drawButtons(Canvas& c) {
    const Rect* bs[2] = {&kNewButton, &kModeButton};
    const char* labels[2] = {"NEW", "MODE"};
    for (int i = 0; i < 2; i++) {
        const Rect& r = *bs[i];
        c.fillRect(r.x, r.y, r.w, r.h, color::kDarkGrey);
        c.drawRect(r.x, r.y, r.w, r.h, color::kWhite);
        int tw = (int)strlen(labels[i]) * 6;
        c.drawText(r.x + (r.w - tw) / 2, r.y + (r.h - 8) / 2, 1, color::kWhite, labels[i]);
    }
}

void BoardView::drawPanel(Canvas& c, const Match& m, const PanelExtras& e) {
    const int x = kPanelX;
    char buf[24];
    c.fillRect(x, 0, kPanelW, kNewButton.y - 2, color::kBlack);

    snprintf(buf, sizeof buf, "GAME %u", (unsigned)(m.finished() + (m.status() == ttt::kPlaying ? 1 : 0)));
    c.drawText(x, 6, 1, color::kOrange, buf);

    // Each player's name in the colour of the mark it has this game.
    for (int p = 0; p < 2; p++) {
        int y = 22 + p * 38;
        int8_t mark = m.markOf(p);
        char name[7];   // size-2 text: 6 characters fill the panel
        snprintf(name, sizeof name, "%s", m.name(p));
        c.drawText(x, y, 2, markColor(mark), name);
        snprintf(buf, sizeof buf, "%c  wins %u", mark > 0 ? 'X' : 'O', (unsigned)m.wins(p));
        c.drawText(x, y + 19, 1, color::kGrey, buf);
    }
    snprintf(buf, sizeof buf, "draws %u", (unsigned)m.draws());
    c.drawText(x, 98, 1, color::kGrey, buf);

    switch (m.status()) {
        case ttt::kPlaying:
            snprintf(buf, sizeof buf, "%c TURN", m.toMove() > 0 ? 'X' : 'O');
            c.drawText(x, 116, 2, markColor(m.toMove()), buf);
            break;
        case ttt::kXWins: c.drawText(x, 116, 2, color::kYellow, "X WINS"); break;
        case ttt::kOWins: c.drawText(x, 116, 2, color::kYellow, "O WINS"); break;
        default: c.drawText(x, 116, 2, color::kYellow, "DRAW"); break;
    }

    snprintf(buf, sizeof buf, "mode %s", e.mode ? e.mode : "");
    c.drawText(x, 148, 1, color::kCyan, buf);
    if (e.footer) c.drawText(x, 162, 1, color::kDarkGrey, e.footer);
}

void BoardView::drawAll(Canvas& c, const Match& m, const PanelExtras& e) {
    c.fillRect(0, 0, kWidth, kHeight, color::kBlack);
    drawGrid(c);
    for (int i = 0; i < 9; i++) drawCell(c, m, i);
    drawWinLine(c, m);
    drawPanel(c, m, e);
    drawButtons(c);
}

void BoardView::drawMove(Canvas& c, const Match& m, int previousLastMove, const PanelExtras& e) {
    if (previousLastMove >= 0) drawCell(c, m, previousLastMove);   // drops its cyan marker
    if (m.lastMove() >= 0) drawCell(c, m, m.lastMove());
    drawWinLine(c, m);
    drawPanel(c, m, e);
}

}  // namespace gwui
