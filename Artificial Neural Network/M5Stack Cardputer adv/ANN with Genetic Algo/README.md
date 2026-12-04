/ ============================================================================
// PATCHED VERSION - changes versus the original
//   1. Weights/biases are clamped to [-127, 127] after mutation (no int8 wrap).
//   2. Logits are int32_t (no int16 truncation), argmax starts at INT32_MIN.
//   3. A mutated genome gets fitness reset to 0 (fitness no longer inherited
//      by untested weights).
//   4. Fitness for a game is applied BEFORE the champion is chosen and saved.
//   5. Ties between equal logits are broken randomly (no top-left bias).
//   6. Built-in benchmark: the champion is played against a random player and
//      against a perfect minimax player at every checkpoint, results shown on
//      screen, so you can see whether the network is actually learning.
//   Small extras: fitness is saturating (no int16 overflow), the mutation label
//   uses ASCII instead of the unrenderable "Δ", and the NVS load is validated.
//
// HEADLESS FAST-TRAINING MODE (this version)
//   Press H on the Cardputer keyboard to toggle. In headless mode the sketch
//   plays games back-to-back with no delays and no per-move redraw, working in
//   short time slices so the keyboard stays responsive; the screen shows a
//   compact stats panel refreshed twice a second. Benchmark + flash save then
//   happen every HEADLESS_CHECKPOINT_GAMES games instead of every generation.
//   Keys:  H = toggle headless/visual   B = benchmark champion now
//          S = save champion to flash now
// ============================================================================

// ============================================================================
// TicTacToe neuroevolution for M5Cardputer - version 3 ("it actually learns")
//
// What changed versus the first sketch (and why):
//   * Input encoding: 18 inputs = "my pieces" plane + "opponent pieces" plane,
//     seen from the player to move. One network plays both sides.
//   * Training signal: instead of networks only playing each other (which
//     measured as random-level play), fitness is computed EXACTLY against
//     fixed opponents:
//       - vs a perfect (minimax) player: every branch of every game is
//         enumerated, so the network's expected loss rate is exact, with no
//         sampling noise (~250 network evaluations per candidate);
//       - vs a random player: expected score by dynamic programming over
//         positions (~450 evaluations).
//   * Algorithm: (mu + lambda) evolution strategy, mu=8 parents, lambda=32
//     children, elitist. Ties prefer children, so search can drift across
//     flat regions. Mutation size and mutation count are both randomised per
//     child (few-weight tweaks to many-weight jumps).
//   * Two-phase curriculum:
//       phase 1 DEFENCE - fitness = exact score vs perfect play only;
//       phase 2 ATTACK  - fitness = defence score + exact score vs random,
//                         defence is weighted ~10x so it is not given away.
//     Phase 2 starts when defence reaches 95% or phase 1 stalls for 3000 gens.
//   * Int8 weights are clamped, all arithmetic is int32, ties are broken
//     randomly, the champion is saved to flash when it improves.
//
// SPEED (this file vs the first "learning" version) - none of these change the
// result of training, they only reach it sooner (verified identical on a PC):
//   1. Early rejection: a child that provably cannot make the top MU is dropped
//      as soon as its loss mass proves it (and in phase 2 its random-opponent
//      score is skipped when defence alone rules it out).
//   2. The perfect player's optimal-move sets are precomputed once at boot.
//   3. Children are evaluated on BOTH ESP32-S3 cores (USE_DUAL_CORE).
//
// Keys:  W = toggle TRAIN / WATCH   B = run sampled benchmark   S = save now
//        R = reset training (press twice to confirm; wipes the saved champion)
//
// Results (host simulation, NOT measured on a Cardputer): typically ~95-97%
// non-loss against a perfect player and ~94% expected score against a random
// player after some thousands of generations. It is strong, not perfect, and
// results vary by run. Progress persists across reboots.
// ============================================================================
