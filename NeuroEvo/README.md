# NeuroEvo

Neuroevolution of small integer neural networks on ESP32, starting from a Tic-Tac-Toe player that learns on the device.

## Projects
1. **Tic-Tac-Toe nodes**: one player per ESP32-S3 SuperMini, a gateway (ESP32-S3 N16R8) that referees and displays the board, talking over ESP-NOW.
2. **Bobiverse probes**: a 9-6-3 network per probe (explore, travel, replicate), with a BobNet gateway feeding some inputs and a website showing the travel.
3. **NDT radiograph evaluation**: offline, portable, on an ESP32-S3 N16R8.

## Folder layout
```
NeuroEvo/
  README.md
  HANDOFF.md            full background and decisions (export of the handoff doc)
  platformio.ini
  lib/NeuroEvo/src/     engine: Rng.h, Genome.h, Mlp.h, Evolution.h, Persistence.h/.cpp
  lib/TicTacToe/src/    rules, solver, exact fitness, curriculum (hardware-free)
  src/cardputer_ttt/    Cardputer trainer firmware on the library
  test/                 native (PC) tests; test/mocks has the Arduino, M5Cardputer and Preferences stand-ins
  reference/
    TicTacToe_ANN_M5StackV3_learning.ino    the working Cardputer sketch
```

## Status
- [x] Cardputer sketch trains to about 4-10 percent loss against a perfect player and about 87-93 percent expected score against random (simulated; measured speed about 1.4 generations/s on the device).
- [x] Engine extracted into `lib/NeuroEvo/` with native tests (Tic-Tac-Toe in `lib/TicTacToe/`)
- [x] Tic-Tac-Toe port onto the library: `src/cardputer_ttt/`, bit-identical to the sketch for a given seed
- [x] `cardputer_ttt` on the device: about 2.5 generations/s (the sketch did about 1.4), screen layout correct with `DISPLAY_ROTATION` 0. Free RAM at run time not measured yet (build report: 110 KB static of 320 KB)
- [ ] ESP-NOW protocol between nodes and gateway
- [ ] Bobiverse simulator
- [ ] NDT feasibility study

## Build and test
```
pio test -e native        # PC tests: engine, Tic-Tac-Toe, and the sketch-vs-library comparison
pio run -e cardputer_ttt -t upload
```

## Next step
Write the ESP-NOW message spec for project 1 (move request, move reply, status report, mode command, acknowledgement; sequence numbers and retries).
