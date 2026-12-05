#pragma once
// Tic-Tac-Toe on top of the NeuroEvo engine: rules, solver, opponents,
// exact fitness and the two-phase curriculum. Hardware-free, shared by the
// Cardputer trainer, the ESP-NOW nodes and the PC tests.
#include <stdint.h>

#include <NeuroEvo.h>

namespace ttt {

// 18 inputs: 9 "my pieces" + 9 "opponent pieces", seen from the player to
// move, so one network plays either side.
using Net = neuroevo::Mlp<18, 16, 9>;
using Genome = Net::G;
constexpr int kMu = 8;
constexpr int kLambda = 32;
using Evo = neuroevo::Evolution<Net::kParams, kMu, kLambda>;

// Board: 9 cells, +1 = X (always moves first), -1 = O, 0 = empty.
enum Status : int8_t { kPlaying = 0, kXWins = 1, kOWins = 2, kDraw = 3 };
enum Opponent : uint8_t { kRandom = 0, kHeuristic = 1, kPerfect = 2 };

constexpr int kPositions = 19683;           // 3^9
constexpr int kDefenceScale = 10000;        // 10000 = never loses to perfect play
constexpr int kPhase2Threshold = 9500;      // start phase 2 at 95% defence...
constexpr uint32_t kPhase2StallGens = 3000; // ...or when phase 1 has stalled this long

// About 59 KB. Allocate one statically; it is the bulk of the RAM use.
struct Context {
    int8_t solved[kPositions];   // value for the player to move: +1 win, 0 draw, -1 loss
    int16_t dpMemo[kPositions];  // scratch for the random-opponent score
    int phase;                   // 1 = defence only, 2 = defence + random-opponent score
};

Status status(const int8_t* b);
int boardCode(const int8_t* b);
// Solves the game and sets phase 1. Run once before anything below that takes a Context.
void setup(Context& c);

// Every legal move tied for the highest logit; returns the count.
int netTiedMoves(const Genome& g, const int8_t* b, int player, int8_t* mv);
int8_t netPickMove(const Genome& g, const int8_t* b, int player, neuroevo::Rng& rng);
int8_t randomPickMove(const int8_t* b, neuroevo::Rng& rng);
int8_t heuristicPickMove(const int8_t* b, int player, neuroevo::Rng& rng);  // win, else block, else random
int8_t perfectPickMove(Context& c, const int8_t* b, int player, neuroevo::Rng& rng);

// Exact scores, no sampling: every branch is enumerated.
int defenceScore(const Genome& g, Context& c);  // 0..10000 vs a perfect player, both sides averaged
int randomScore(const Genome& g, Context& c);   // 0..1000 expected score vs a random player

// Engine callbacks. ctx is a Context*.
int32_t fitness(const Genome& g, void* ctx);
void randomInit(Genome& g, neuroevo::Rng& rng, void* ctx);

// Moves to phase 2 when the phase-1 conditions are met; re-scores the
// parents. Returns true if the phase changed.
bool maybeAdvancePhase(Evo& evo, Context& c);

// +1 network won, 0 draw, -1 network lost.
int8_t playGame(const Genome& g, bool netFirst, Opponent opp, Context& c, neuroevo::Rng& rng);

}  // namespace ttt
