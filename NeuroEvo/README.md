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
  Handoff.md            full background and decisions (export of the handoff doc)
  platformio.ini
  lib/NeuroEvo/src/     engine: Rng.h, Genome.h, Mlp.h, Evolution.h, Persistence.h/.cpp
  lib/TicTacToe/src/    rules, solver, exact fitness, curriculum (hardware-free)
  lib/TttLink/src/      ESP-NOW messages for project 1 and retry helpers (hardware-free)
  lib/GatewayUi/src/    gateway screen: referee state, board layout and drawing, touch mapping (hardware-free)
  doc/                  specs (espnow-protocol.md, gateway-display.md), ideas-from-related-repos.md, microcontroland-notes.md, steam-deck-setup.md (building on the Steam Deck)
  src/cardputer_ttt/    Cardputer trainer firmware on the library
  src/gateway/          N16R8 gateway firmware (one firmware per board type; src/node/ comes in step 2c)
  src/native/           placeholder program, so `pio run` on the PC builds without ESP32 headers
  test/                 native (PC) tests: test_engine, test_tictactoe, test_reference_match, test_link, test_gateway
  test/mocks/           PC stand-ins for Arduino (incl. ESP, Serial), M5Cardputer and Preferences
  reference/
    TicTacToe_ANN_M5StackV3_learning.ino    the working Cardputer sketch
```

## Status

### Step 0: engine (done)
- [x] Cardputer sketch trains to about 4-10 percent loss against a perfect player and about 87-93 percent expected score against random (simulated; about 1.4 generations/s on the device).
- [x] Engine extracted into `lib/NeuroEvo/` (Tic-Tac-Toe rules and fitness in `lib/TicTacToe/`).
- [x] Native tests pass on the PC: 45 in all (engine 12, Tic-Tac-Toe 9, sketch comparison 3, ESP-NOW link 10, gateway screen 11).
- [x] `src/cardputer_ttt/` is bit-identical to the sketch for a given seed.
- [x] Runs on the Cardputer at about 7.4 generations/s in phase 1 (defence) and about 2.5 in phase 2 (the sketch did about 1.4). Screen layout correct with `DISPLAY_ROTATION` 0. Keys: W train/watch, B benchmark, S save, R R reset.
- [x] Champion saved to NVS (namespace `ttt_v4`) at most every 30 s after an improvement and at once on the phase change; a v3 sketch champion is imported on first boot.
- [x] Free RAM at run time (training, before any benchmark): heap 302 KB total, 257 KB free, lowest 251 KB, largest block 208 KB; loop task stack 4.0 KB of 8 KB never used. Logged as `[mem]` on USB serial every 10 s (needs `-DARDUINO_USB_CDC_ON_BOOT=1`, set in platformio.ini).

### Project 1: Tic-Tac-Toe nodes and gateway
Steps follow `Artificial Neural Network/ESP32-S3/README.md`.
- [x] ESP-NOW message spec: `doc/espnow-protocol.md`, code in `lib/TttLink/` (5 message types, sequence numbers and retries, tested over a simulated lossy link). Decided with Karl: nodes found by broadcast at boot; an illegal or missing move loses the game; status reports on a timer; end-of-game notices and the tournament summary on by default (a gateway setting can turn them off). Still to check on the boards: retry timing, channel scan, ESP-NOW after the hourly WiFi upload.
- [ ] a. Gateway display: board and stats on the 2.8" ILI9341 screen with XPT2046 touch (display and touch on separate SPI buses). Written (`src/gateway/`, `lib/GatewayUi/`, `doc/gateway-display.md`) with DEMO and TOUCH stand-in players; not yet checked on the board (rotation and touch pressure still to check; touch is calibrated on the device).
- [ ] b. Gateway ESP-NOW: receive moves, reply with next turn and result.
- [ ] c. Two SuperMini player nodes running the NeuroEvo library.
- [ ] d. Node ESP-NOW: send moves to the gateway (sequence numbers and retries).
- [ ] e. Nodes keep learning between games.
- [ ] f. Retro-style gateway display and hourly journal-style reports (planned: each node sends a post-tournament report; the winner's becomes a BobNet journal entry). Ideas: prewritten sentences picked by the results (as in microcontroland) and a mood score that rises with win streaks (as in M5PORKCHOP).
- [ ] g. "Intranet café" results site: free backend (Render, Railway or Supabase) plus a GitHub Pages front end. Idea: the gateway commits each issue straight to GitHub Pages (as microcontroland does), which may make the backend unnecessary.

### Project 2: Bobiverse probes
- [ ] 9-6-3 probe network and simulator (two inputs still to be chosen). Roadmap in the Von-Neumann-probe-Bobiverse- repo; the bobiverse-map fork is a possible BobNet site base.

### Project 3: NDT
- [ ] Feasibility study (image format, defect classes, labelled data, required accuracy).

## Ideas and references
`doc/ideas-from-related-repos.md` maps Karl's related GitHub repos and forks to each step, with what to borrow. Highlights:
- **microcontroland** is the closest existing model: an N16R8 gateway and S3 nodes over ESP-NOW, an hourly TICK, small networks on each node, and a nightly newspaper the gateway publishes to GitHub Pages.
- **ESP-NOW** (steps b, d): encrypted unicast and chunked transfers with CRC32 and ACK, from M5PORKCHOP's PigSync.
- **Gateway display** (step a): androidcrypto's dev board guide uses the same pins; keep its potentiometer and DHT11 jumpers off GPIO 1 and 2.
- These are ideas only. Each is decided when its step starts.

## Build and test
```
pio test -e native                  # PC tests (VS Code: the flask "Test" button)
pio test -e native -f test_link     # one test folder only
pio run -e cardputer_ttt -t upload  # build and flash the Cardputer
pio run -e gateway -t upload        # build and flash the N16R8 gateway
pio device monitor                  # USB serial log
```
`native` is the default environment. A plain `pio run` (the VS Code Build button) only builds the placeholder in `src/native/`; it does not run the tests. Pick `env:cardputer_ttt` in the status bar to build or flash the Cardputer.

## Next step
Project 1: check step a on the gateway board (doc/gateway-display.md has the checklist), then step b (gateway ESP-NOW on `lib/TttLink`), which replaces the stand-in players with the nodes.
