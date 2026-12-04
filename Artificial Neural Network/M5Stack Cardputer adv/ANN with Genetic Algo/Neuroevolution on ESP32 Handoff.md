# Neuroevolution on ESP32: Handoff

Dec 4, 2026 · @Karl Jauvin

## Summary

`TicTacToe_ANN_M5StackV3_learning.ino` is the sketch to keep. It evolves an 18-16-9 int8 network on an M5Stack Cardputer (ESP32-S3), scoring each candidate exactly against a perfect player and a random player. In PC simulation it loses roughly 4 to 10 percent of games to perfect play and scores roughly 87 to 93 percent against random play. The only measurement on the device is about 1.4 generations per second.

The next step is to extract the reusable evolution engine into a small C++ library (header and source files, PlatformIO in VS Code) and apply it to three projects, in this order: Tic-Tac-Toe nodes and gateway over ESP-NOW, Bobiverse probes, radiograph NDT evaluation. The Roadmap section has the detail.

## Files from the first chat

Keep one file, `TicTacToe_ANN_M5StackV3_learning.ino`; the others are earlier steps that explain how it got there.

| File | Status | What it is |
| --- | --- | --- |
| `TicTacToe_ANN_M5StackV3_learning.ino` | Keep | Version 3: 18-16-9 network, exact fitness, (8+32) evolution strategy, training and watch modes, flash persistence |
| `TicTacToe_ANN_M5StackV3_fast.ino` | Discard | Early rejection, cached moves and dual-core evaluation: about 3x faster on a PC with identical results, but about 14x slower on the device (0.1 vs 1.4 generations per second) |
| `TicTacToe_ANN_M5StackV3_headless.ino` | Discard | Original self-play sketch with six bug fixes and a headless mode; it trains but stays at random-level play |
| `TicTacToe_ANN_M5StackV3_patched.ino` | Discard | Original with the same six fixes and a built-in benchmark; same limitation |
| `TicTacToe_ANN_M5StackV3.ino` | Reference | The uploaded original: self-play, 9-6-9 network, int8 and int16 overflow bugs |

The PC test harness (mock M5Cardputer and Preferences headers) was never delivered as a file. Rebuild it in the project; it caught real bugs and is cheap to recreate.

## Architecture of the learning sketch

&#91;embedded content: learning sketch architecture · 6 components\]

Each generation the loop mutates 8 parents into 32 children, scores every child exactly against fixed opponents, and keeps the best 8 of the 40.

Phase 1 scores defence only (0 to 10,000). Phase 2 adds the random-opponent score (0 to 1,000), so defence stays weighted about 10 times higher. Phase 2 starts at 95 percent defence or after 3,000 generations without improvement.

A network is 457 int8 values (18x16 + 16 + 16x9 + 9). The champion is saved to flash under the namespace `ttt_v3` when it improves, at most every 30 seconds, and is reloaded at boot to seed the population.

## Results and limits

In PC simulation the learning sketch loses 4 to 10 percent of games to a perfect player, and results vary a lot by random seed. Nothing but speed has been measured on the device.

| Run | Generations | Loses to perfect play | Versus random play |
| --- | --- | --- | --- |
| Original sketch with six fixes (self-play) | about 4.7 million games | about 88 percent (sampled) | wins about 46 percent; a random player scores about 43 percent |
| Learning sketch, seed 4 | 9,000 | 9.5 percent (200 games) | 78 / 17 / 5 percent win / draw / loss |
| Learning sketch, seed 7 | 9,000 | 6 percent (200 games) | 76 / 22 / 2 percent win / draw / loss |
| Learning sketch, seed 3 | 14,000 | 4.4 percent (exact) | 93 percent expected score (exact) |

Limits to carry forward:

- It is strong, not perfect. Against a heuristic player that wins if it can and otherwise blocks, it mostly draws and loses 6 to 11 percent of games.
- Exact and sampled numbers agreed in a spot check at 600 generations (25.4 vs 27.5 percent loss), which cross-checks the exact-evaluation code.
- Device speed is about 1.4 generations per second, so 9,000 generations takes roughly 1.8 hours.
- Memory is estimated at about 80 KB of RAM, mostly the solved game tables. Not measured.
- `DISPLAY_ROTATION` is set to 1 for the 240x135 landscape layout; the screen layout was never checked on the device.

## Lessons that transfer

Fitness design mattered more than any other choice: the same evolution loop went from random-level play to near-perfect defence once the fitness signal was fixed.

- **Fitness signal.** Networks that only played each other never improved. Measuring against fixed opponents made them learn. Where the problem is small enough, enumerate every branch: exact evaluation removed the sampling noise that stalled the sampled versions. Where it is not, use the same test cases for every candidate and re-evaluate the survivors.
- **Selection.** An elitist strategy with 8 parents and 32 children worked. Children win ties against parents, so the search can drift across flat regions.
- **Mutation.** Each child gets a random step size (2, 4, 8 or 16) and a random share of weights changed (0.5 to 10 percent). Across four seeds this lifted the average defence score from about 8,630 to about 9,060 out of 10,000. Adding a step size of 1 made results worse.
- **Curriculum.** Train defence first, then add the attack objective with defence weighted about 10 times higher so it is not traded away. Phase 2 starts at 95 percent defence or after 3,000 generations without improvement.
- **Network width.** Wider was not clearly better. In the sampled-game scheme 24 hidden neurons did worse than 16; in the exact scheme 32 was about equal to 16. This is specific to Tic-Tac-Toe.
- **Implementation.** Clamp int8 weights (they wrapped around in the original), use int32 for logits (int16 overflowed), break ties randomly (otherwise the lowest index always wins), reset fitness when weights change, and put a version tag and size checks on saved data.
- **Testing.** Results vary by seed, so compare several seeds before trusting a setting. A PC harness with mock libraries catches logic bugs, but it does not predict ESP32 speed.

## What did not work

Six approaches were tried and dropped; check this list before retrying any of them.

| Approach | What happened |
| --- | --- |
| Self-play only (original sketch, with and without fixes) | Stayed at random-level play over millions of games; changing the mutation rate did not help |
| Sampled games against random, heuristic and perfect opponents | Better than self-play (about 4 to 9 percent losses to random, 8 to 12 percent to perfect play), but noisy and unreliable across seeds |
| Agreement with optimal moves over sampled positions | About 84 percent agreement still lost about 80 percent of games to perfect play, because one blunder in a critical position is enough |
| Mutation step of 1 | Worse results than steps of 2, 4, 8 and 16 |
| Defence and random-opponent scores combined from the start | Stalled in seed-dependent local optima; with equal weights the network gave up defence (about 6,700 of 10,000) |
| Dual-core evaluation with early rejection (`fast.ino`) | Identical results and about 3x faster on a PC, but about 14x slower on the device; cause not found |

For the last row, the likely suspects are the second task on core 0 and the larger memory footprint (a 39 KB scratch table per core). Neither is confirmed. Setting `USE_DUAL_CORE` to 0 in that file would isolate it.

## The three projects

Evolution applies directly to project 1, to project 2 once a simulator exists, and to project 3 only in a minor role.

### 1. Tic-Tac-Toe nodes and gateway over ESP-NOW

One player per node (ESP32-S3 Super Mini, S3FH4R2). A gateway board (ESP32-S3 N16R8) creates and displays the board and shows each player's moves, received from the nodes over ESP-NOW. It is a proof of concept of node communication through a gateway while keeping an ANN.

- The relative 18-input encoding (my pieces, opponent pieces) lets one network play either side, so a node's champion can play either side.
- Each node trains its own network on board with the learning sketch, so weights are never sent over ESP-NOW. The Super Minis have no screen or keyboard, so training runs headless.&#32;
- An ESP-NOW payload holds at most 250 bytes, which is enough: nodes train on board and only small messages are sent (the board is about 10 bytes, a move one byte).
- ESP-NOW is connectionless and lossy, so the move protocol needs retries. The gateway acts as referee and rejects illegal moves.
- Training and play are separate modes on each node, switched by a gateway command. Nodes report progress (generation and defence score) to the gateway in a few bytes.
- The gateway sets the tempo: for example a tournament every hour, with the nodes free to train between sessions.
- A tournament ends after a set number of games or a time limit (for example 15 minutes). The winner is the node with the best percentage of wins.
- Each node ends with its own champion, so strength varies by seed (roughly 4 to 10 percent losses to perfect play in simulation) and games are not reproducible.

### 2. Bobiverse probes

Trying to build an artificial neural network for travelling space probes, based on the Bobiverse books. One ESP32-S3 N16R8 acts as the fleet gateway, BobNet. Several Super Minis are probes. Each probe runs a 9-6-3 network choosing between exploring the system, travelling or replicating; some inputs come from the gateway. The result is uploaded to a website that shows the travel in space.

- The network has 81 weights, so it fits in one ESP-NOW packet.
- Replication maps naturally onto the evolution loop: a replicating probe produces a mutated copy of its network.
- There is no solved opponent here. Fitness must come from a simulation of the environment (fuel, resources, hazards), run over seeded scenarios so candidates are compared fairly.
- Weights evolve in the simulation. Some inputs, such as extra-terrestrial encounters and space anomalies, may come from the gateway. Two of the nine inputs are still to be named.
- Seven of the nine inputs so far: ambition, ego, fear, curiosity, probe brotherhood, space anomaly and extra-terrestrial encounter. Together they give each probe a distinct personality that affects its outputs.
- Some personality inputs are fixed at birth and some change over time; which is which will be investigated in the project.
- The gateway sets the tempo (a tick), which could also pace the probes, as in project 1.
- If the gateway uses WiFi for the website, ESP-NOW must use the same channel as the access point.

### 3. Radiograph film evaluation (NDT)

An ESP32-S3 N16R8 that evaluates raw radiograph film data files with an ANN. Such models exist on PC; the goal is a portable microcontroller version cut off from the internet to protect the files (security and confidentiality).

- Neuroevolution is probably the wrong main tool. Radiographs are large images that a small fully connected network cannot handle.
- The likelier route is a small convolutional model trained by gradient descent on a PC, quantised to int8, and run on the S3 with TFLite Micro or ESP-DL (8 MB PSRAM on the N16R8). Evolution might tune a small classifier on extracted features.
- Offline is not the same as secure. Plan for flash encryption, secure boot, disabled debug ports and encrypted storage.
- Missed defects are the costly error, so frame it as an aid to a qualified interpreter, not a replacement.
- Needed before any feasibility call: image format and size, defect classes, amount of labelled data, and required accuracy.

## Roadmap

The agreed order is the engine library first, then Tic-Tac-Toe over ESP-NOW, then the Bobiverse probes, with the radiograph work on its own track.

1. **Engine library.** Extract the flat int8 genome, a templated network (`Mlp<IN, HIDDEN, OUT>`), the evolution loop and flash persistence into a hardware-free C++ library: header and source files, built with PlatformIO in VS Code (with a `native` test environment). The loop takes a fitness callback, `int32_t fitness(const Genome&, void*)`. Port the Tic-Tac-Toe sketch onto it as the reference, and rebuild the PC test harness.
2. **Project 1: Tic-Tac-Toe over ESP-NOW.** Define the message types (move request carrying the board, move reply, status report, mode command, acknowledgement) with sequence numbers and retries. Train each node headless, then switch it to play mode by gateway command; the gateway referees and displays.
3. **Project 2: Bobiverse probes.** Build the environment simulator on the gateway or a PC, settle the nine inputs, evolve the 9-6-3 network, then connect the gateway to the website.
4. **Project 3: radiograph evaluation (separate track).** Answer the feasibility questions first (image format and size, defect classes, labelled data, required accuracy). The likely route is a gradient-trained model quantised for the S3, not evolution.

## Hardware, gotchas and open questions

Three board types are in play, and the main risks are on-device speed that a PC cannot predict.

| Board | Role | Memory (from the module name; confirm on the boards) |
| --- | --- | --- |
| M5Stack Cardputer (ESP32-S3) | Training and development device; has a 240x135 screen and keyboard | Not checked |
| ESP32-S3 Super Mini (S3FH4R2) | Tic-Tac-Toe nodes and Bobiverse probes; no screen or keyboard | 4 MB flash, 2 MB PSRAM |
| ESP32-S3 N16R8 | Gateway (projects 1 and 2) and radiograph device (project 3) | 16 MB flash, 8 MB PSRAM |

Gotchas:

- ESP-NOW payloads are limited to 250 bytes; Tic-Tac-Toe nodes train on board and send only small messages, and the Bobiverse network (81 bytes) fits in one packet.
- With WiFi on the gateway, ESP-NOW must stay on the access point's channel.
- The learning sketch saves to flash under the namespace `ttt_v3` with version tag 3. Give each project its own namespace and version.
- Keys in the sketch: W toggles train and watch, B runs a benchmark, S saves, R resets (press twice).
- Do not assume PC speed predicts ESP32 speed; measure each optimisation on the device.

Open questions:

- Bobiverse: what are the two remaining inputs, and which personality inputs are fixed at birth and which change over time (to be investigated in the project)?
- NDT: what are the image format and size, the defect classes, the amount of labelled data and the required accuracy? To be gathered at a later stage, in project 3.
- Tic-Tac-Toe nodes: training runs on each node (decided); the gateway sets the tempo (decided), for example an hourly tournament with training in between. Tournaments end after a set number of games or a time limit such as 15 minutes, and the best win percentage wins (decided). Since the gateway referees every game and can count the wins itself, does it only need to send nodes an end message?
- Tooling: PlatformIO in VS Code for the shared library (decided); a local-folder Claude project hosts the work (decided).
