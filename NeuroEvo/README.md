# NeuroEvo

Neuroevolution of small integer neural networks on ESP32, starting from a Tic-Tac-Toe player that learns on the device.

## Projects
1. **Tic-Tac-Toe nodes**: one player per ESP32-S3 SuperMini, a gateway (ESP32-S3 N16R8) that referees and displays the board, talking over ESP-NOW. Weights stay on each node; only small messages go over the air.
2. **Bobiverse probes**: a 9-6-3 network per probe (explore, travel, replicate), with a BobNet gateway feeding some inputs and a website showing the travel.
3. **NDT radiograph evaluation**: offline, portable, on an ESP32-S3 N16R8. Separate track; likely a small int8 CNN trained on the PC rather than neuroevolution.

## Folder layout
```
NeuroEvo/
  README.md
  HANDOFF.md            full background and decisions (export of the handoff doc)
  platformio.ini
  lib/NeuroEvo/src/     engine: Rng.h, Genome.h, Mlp.h, Evolution.h, Persistence.h/.cpp
  lib/TicTacToe/src/    rules, solver, exact fitness, curriculum (hardware-free)
  lib/TttLink/src/      ESP-NOW messages for project 1 and retry helpers (hardware-free)
  doc/                  specs (espnow-protocol.md)
  src/cardputer_ttt/    Cardputer trainer firmware on the library
  test/                 native (PC) tests; test/mocks has the Arduino, M5Cardputer and Preferences stand-ins
  reference/
    TicTacToe_ANN_M5StackV3_learning.ino    the working Cardputer sketch
```

## Status

### Step 0: engine (done)
- [x] Cardputer sketch trains to about 4-10 percent loss against a perfect player and about 87-93 percent expected score against random (simulated; about 1.4 generations/s on the device).
- [x] Engine extracted into `lib/NeuroEvo/` (Tic-Tac-Toe rules and fitness in `lib/TicTacToe/`).
- [x] 24 native tests pass on the PC (`pio test -e native`).
- [x] `src/cardputer_ttt/` is bit-identical to the sketch for a given seed.
- [x] Runs on the Cardputer at about 7.4 generations/s in phase 1 (defence) and about 2.5 in phase 2 (the sketch did about 1.4). Screen layout correct with `DISPLAY_ROTATION` 0.
- [x] Free RAM at run time (training, before any benchmark): heap 302 KB total, 257 KB free, lowest 251 KB, largest block 208 KB; loop task stack 4.0 KB of 8 KB never used. Logged as `[mem]` on USB serial every 10 s.

### Project 1: Tic-Tac-Toe nodes and gateway
Steps follow `Artificial Neural Network/ESP32-S3/README.md`.
- [x] ESP-NOW message spec: `doc/espnow-protocol.md`, code in `lib/TttLink/` (10 native tests). Open questions listed there.
- [ ] a. Gateway display: board and stats on the 2.8" ILI9341 screen with XPT2046 touch (display and touch on separate SPI buses).
- [ ] b. Gateway ESP-NOW: receive moves, reply with next turn and result.
- [ ] c. Two SuperMini player nodes running the NeuroEvo library.
- [ ] d. Node ESP-NOW: send moves to the gateway (sequence numbers and retries).
- [ ] e. Nodes keep learning between games.
- [ ] f. Retro-style gateway display and hourly journal-style reports.
- [ ] g. "Intranet café" results site: free backend (Render, Railway or Supabase) plus a GitHub Pages front end.

### Project 2: Bobiverse probes
- [ ] 9-6-3 probe network and simulator (two inputs still to be chosen).

### Project 3: NDT
- [ ] Feasibility study (image format, defect classes, labelled data, required accuracy).

## Build and test
```
pio test -e native        # PC tests: engine, Tic-Tac-Toe, and the sketch-vs-library comparison
pio run -e cardputer_ttt -t upload
```

## Next step
Project 1, step a/b: write the ESP-NOW message spec (move request, move reply, status report, mode command, acknowledgement; sequence numbers and retries; 250-byte payload limit) and bring up the gateway display.
