The six fixes (TicTacToe_ANN_M5StackV3_patched.ino)
Weight clamping: weights and biases are clamped to ±127 after every mutation.
int32 logits: inference now runs in int32 throughout, with the argmax starting at INT32_MIN.
Fitness reset: a mutated genome gets fitness 0, so untested weights no longer inherit a champion's score.
Fitness before save: a game's fitness is applied at the moment it ends, before the champion is chosen and saved.
Random tie-breaking: equal logits are resolved uniformly at random, so there is no top-left bias.
Benchmark: at every checkpoint the champion plays 60 games against a random player and 20 against a perfect minimax player. The results show in the bottom-right of the screen.
