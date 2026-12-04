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
