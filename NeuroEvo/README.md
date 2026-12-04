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
  lib/NeuroEvo/         engine: Genome.h, Mlp.h, Evolution.h, Persistence.h
  src/                  one firmware per project
  test/                 native (PC) tests
  reference/
    TicTacToe_ANN_M5StackV3_learning.ino    the working Cardputer sketch
```

## Status
- [x] Cardputer sketch trains to about 4-10 percent loss against a perfect player and about 87-93 percent expected score against random (simulated; measured speed about 1.4 generations/s on the device).
- [ ] Engine extracted into `lib/NeuroEvo/` with native tests
- [ ] Tic-Tac-Toe port onto the library
- [ ] ESP-NOW protocol between nodes and gateway
- [ ] Bobiverse simulator
- [ ] NDT feasibility study

## Next step
Extract the engine from the reference sketch into a hardware-free library and set up the `native` test environment.
