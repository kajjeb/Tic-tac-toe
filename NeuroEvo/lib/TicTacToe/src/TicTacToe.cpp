#include "TicTacToe.h"

#include <limits.h>
#include <string.h>

namespace ttt {

using neuroevo::Rng;

static const int8_t kWinLines[8][3] = {
    {0, 1, 2}, {3, 4, 5}, {6, 7, 8}, {0, 3, 6}, {1, 4, 7}, {2, 5, 8}, {0, 4, 8}, {2, 4, 6}};

Status status(const int8_t* b) {
    for (int i = 0; i < 8; i++) {
        int s = b[kWinLines[i][0]] + b[kWinLines[i][1]] + b[kWinLines[i][2]];
        if (s == 3) return kXWins;
        if (s == -3) return kOWins;
    }
    for (int i = 0; i < 9; i++)
        if (b[i] == 0) return kPlaying;
    return kDraw;
}

int boardCode(const int8_t* b) {
    int k = 0;
    for (int i = 0; i < 9; i++) k = k * 3 + (b[i] == 0 ? 0 : (b[i] == 1 ? 1 : 2));
    return k;
}

// ---------------------------------------------------------------------------
// Solver: memoised negamax over all 3^9 codes (unreachable ones stay unused).

static constexpr int8_t kUnsolved = 127;

static int8_t solve(Context& c, int8_t* b, int player) {
    int k = boardCode(b);
    if (c.solved[k] != kUnsolved) return c.solved[k];
    Status st = status(b);
    int8_t v;
    if (st == kDraw) v = 0;
    else if (st != kPlaying) v = -1;   // the previous mover just won
    else {
        v = -2;
        for (int i = 0; i < 9; i++) {
            if (b[i] != 0) continue;
            b[i] = player;
            int8_t r = -solve(c, b, -player);
            b[i] = 0;
            if (r > v) v = r;
        }
    }
    c.solved[k] = v;
    return v;
}

void setup(Context& c) {
    memset(c.solved, kUnsolved, sizeof(c.solved));
    int8_t b[9] = {0};
    solve(c, b, 1);
    c.phase = 1;
}

// All moves that keep the best achievable result for `player`.
static int perfectMoves(Context& c, int8_t* b, int player, int8_t* mv) {
    int vals[9];
    int best = -2;
    for (int i = 0; i < 9; i++) {
        vals[i] = -9;
        if (b[i] != 0) continue;
        b[i] = player;
        vals[i] = -solve(c, b, -player);
        b[i] = 0;
        if (vals[i] > best) best = vals[i];
    }
    int n = 0;
    for (int i = 0; i < 9; i++)
        if (b[i] == 0 && vals[i] == best) mv[n++] = i;
    return n;
}

// ---------------------------------------------------------------------------
// Move pickers

int netTiedMoves(const Genome& g, const int8_t* b, int player, int8_t* mv) {
    uint8_t active[9];   // inputs that are 1: j for my piece on j, 9 + j for the opponent's
    int na = 0;
    uint32_t empty = 0;
    for (int j = 0; j < 9; j++) {
        if (b[j] == player) active[na++] = j;
        else if (b[j] == -player) active[na++] = 9 + j;
        else empty |= 1u << j;
    }
    int32_t out[9];
    Net::forwardBinary(g, active, na, out, empty);   // occupied squares are not computed
    int32_t best = INT32_MIN;
    int n = 0;
    for (int o = 0; o < 9; o++) {
        if (!(empty & (1u << o))) continue;
        if (out[o] > best) { best = out[o]; n = 0; mv[n++] = o; }
        else if (out[o] == best) mv[n++] = o;
    }
    return n;
}

// Ties are broken at random; otherwise the lowest index would always win.
int8_t netPickMove(const Genome& g, const int8_t* b, int player, Rng& rng) {
    int8_t mv[9];
    int n = netTiedMoves(g, b, player, mv);
    return n ? mv[rng.range(0, n)] : -1;
}

int8_t randomPickMove(const int8_t* b, Rng& rng) {
    int8_t e[9];
    int n = 0;
    for (int i = 0; i < 9; i++)
        if (b[i] == 0) e[n++] = i;
    return n ? e[rng.range(0, n)] : -1;
}

int8_t heuristicPickMove(const int8_t* board, int player, Rng& rng) {
    int8_t b[9];
    memcpy(b, board, 9);
    for (int pass = 0; pass < 2; pass++) {
        int who = pass == 0 ? player : -player;   // first try to win, then to block
        for (int i = 0; i < 9; i++) {
            if (b[i] != 0) continue;
            b[i] = who;
            Status st = status(b);
            b[i] = 0;
            if ((who == 1 && st == kXWins) || (who == -1 && st == kOWins)) return i;
        }
    }
    return randomPickMove(board, rng);
}

int8_t perfectPickMove(Context& c, const int8_t* board, int player, Rng& rng) {
    int8_t b[9];
    memcpy(b, board, 9);
    int8_t mv[9];
    int n = perfectMoves(c, b, player, mv);
    return n ? mv[rng.range(0, n)] : -1;
}

// ---------------------------------------------------------------------------
// Exact fitness

static constexpr uint32_t kUnit = 1u << 24;

// Probability mass (out of w) of games the network loses to a perfect player
// that picks uniformly among its optimal moves; network ties branch uniformly too.
static uint32_t lossMass(const Genome& g, Context& c, int8_t* b, int player, bool netFirst, uint32_t w) {
    bool netTurn = (player == 1) == netFirst;
    int8_t mv[9];
    int n = netTurn ? netTiedMoves(g, b, player, mv) : perfectMoves(c, b, player, mv);
    uint32_t loss = 0;
    uint32_t wc = w / n;
    for (int k = 0; k < n; k++) {
        b[mv[k]] = player;
        Status st = status(b);
        if (st == kDraw) {
        } else if (st != kPlaying) {
            bool netWon = (st == kXWins) == netFirst;
            if (!netWon) loss += wc;
        } else {
            loss += lossMass(g, c, b, -player, netFirst, wc);
        }
        b[mv[k]] = 0;
    }
    return loss;
}

int defenceScore(const Genome& g, Context& c) {
    int8_t b[9] = {0};
    uint32_t l1 = lossMass(g, c, b, 1, true, kUnit);
    uint32_t l2 = lossMass(g, c, b, 1, false, kUnit);
    uint32_t lost = (uint32_t)(((uint64_t)(l1 + l2) * kDefenceScale) >> 25);   // / (2 * kUnit)
    return kDefenceScale - (int)lost;
}

// Expected score x1000 (win 1000, draw 500, loss 0), by dynamic programming over positions.
static int randomDp(const Genome& g, Context& c, int8_t* b, int player, bool netFirst) {
    int k = boardCode(b);
    if (c.dpMemo[k] >= 0) return c.dpMemo[k];
    bool netTurn = (player == 1) == netFirst;
    int8_t mv[9];
    int n = 0;
    if (netTurn) n = netTiedMoves(g, b, player, mv);
    else
        for (int i = 0; i < 9; i++)
            if (b[i] == 0) mv[n++] = i;
    long sum = 0;
    for (int m = 0; m < n; m++) {
        b[mv[m]] = player;
        Status st = status(b);
        int v;
        if (st == kDraw) v = 500;
        else if (st != kPlaying) v = ((st == kXWins) == netFirst) ? 1000 : 0;
        else v = randomDp(g, c, b, -player, netFirst);
        b[mv[m]] = 0;
        sum += v;
    }
    c.dpMemo[k] = (int16_t)(sum / n);
    return c.dpMemo[k];
}

int randomScore(const Genome& g, Context& c) {
    int8_t b[9] = {0};
    int total = 0;
    for (int side = 0; side < 2; side++) {
        memset(c.dpMemo, 0xff, sizeof(c.dpMemo));   // every entry = -1
        total += randomDp(g, c, b, 1, side == 0);
    }
    return total / 2;
}

// Phase 2 adds 0..1000 for attack on top of 0..10000 for defence, so defence
// stays weighted about 10x and is not traded away.
int32_t fitness(const Genome& g, void* ctx) {
    Context& c = *(Context*)ctx;
    int32_t f = defenceScore(g, c);
    if (c.phase == 2) f += randomScore(g, c);
    return f;
}

void randomInit(Genome& g, Rng& rng, void*) { Net::randomize(g, rng); }

bool maybeAdvancePhase(Evo& evo, Context& c) {
    if (c.phase != 1) return false;
    if (evo.champion().fitness < kPhase2Threshold && evo.generationsSinceImprovement() < kPhase2StallGens)
        return false;
    c.phase = 2;
    evo.reevaluate();
    return true;
}

int8_t playGame(const Genome& g, bool netFirst, Opponent opp, Context& c, Rng& rng) {
    int8_t b[9] = {0};
    int player = 1;
    for (;;) {
        bool netTurn = (player == 1) == netFirst;
        int8_t mv;
        if (netTurn) mv = netPickMove(g, b, player, rng);
        else if (opp == kRandom) mv = randomPickMove(b, rng);
        else if (opp == kHeuristic) mv = heuristicPickMove(b, player, rng);
        else mv = perfectPickMove(c, b, player, rng);
        if (mv < 0) return 0;
        b[mv] = player;
        Status st = status(b);
        if (st == kDraw) return 0;
        if (st == kXWins) return netFirst ? 1 : -1;
        if (st == kOWins) return netFirst ? -1 : 1;
        player = -player;
    }
}

}  // namespace ttt
