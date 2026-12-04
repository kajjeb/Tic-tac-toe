# Project instructions: NeuroEvo on ESP32

## Goal
Build a reusable neuroevolution engine in C++ and apply it to three projects on ESP32-S3 hardware. The Tic-Tac-Toe sketch in `reference/` is the proven starting point.

## Order of work
1. Engine library, hardware-free, with tests that run on the PC.
2. Project 1: Tic-Tac-Toe on ESP32 nodes with a gateway, over ESP-NOW.
3. Project 2: Bobiverse probes (9-6-3 network) with the BobNet gateway.
4. Project 3: offline NDT radiograph evaluation, on a separate track.

## Tooling
- PlatformIO in VS Code.
- Layout: `lib/NeuroEvo/` (Genome.h, Mlp.h, Evolution.h, Persistence.h), `src/` for each firmware, `test/` for native tests.
- The core has no Arduino or M5 includes. Hardware goes behind small interfaces.
- `Mlp<IN, HIDDEN, OUT>` is a template. Fitness is a callback: `int32_t fitness(const Genome&, void*)`.
- A `native` PlatformIO environment runs the tests on the PC.

## What the Tic-Tac-Toe work taught (keep these)
- Elitist (8 + 32) evolution. Children win ties. int8 weights clamped to +-127, int32 arithmetic.
- Mutation: random step size {2,4,8,16}, random share of weights changed {0.5,1,2,5,10 percent}. Step size 1 hurt.
- Self-play fitness stayed at random-level play. Exact fitness against fixed opponents made the network learn.
- Two-phase curriculum: defence first, then add the random-opponent score.
- Relative input encoding (my pieces, opponent pieces). 16 hidden units were enough.
- Persist the champion in NVS, size-checked and versioned.
- Do not trust PC speed. The dual-core "fast" version was 3x faster on the PC and about 14x slower on the device, cause unknown. Measure on the device.

## Fixed decisions
- Weights are trained on each node and never sent over ESP-NOW. Only small messages go over the air (board about 10 bytes, move 1 byte).
- Message types: move request, move reply, status report, mode command, acknowledgement. Use sequence numbers and retries, because ESP-NOW is lossy. Payload limit is 250 bytes.
- Nodes run in training mode or play mode, switched by gateway command.
- The gateway sets the tempo (the TICK), for example an hourly tournament with training in between. A tournament ends after a set number of games or a time limit such as 15 minutes. The best win percentage wins. The gateway referees and can count wins itself.
- Hardware: nodes are ESP32-S3 SuperMini (S3FH4R2). Gateways are ESP32-S3 N16R8.
- Project 3 runs fully offline. Offline is not the same as secure: plan flash encryption, secure boot and disabled debug ports. The tool aids a qualified interpreter and does not replace one. Neuroevolution is probably the wrong main tool there. Evaluate a small CNN trained on the PC, int8-quantised, run with TFLite Micro or ESP-DL.

## Open questions (do not decide silently)
- Bobiverse: the two missing inputs (seven are named: ambition, ego, fear, curiosity, probe brotherhood, space anomaly, extra-terrestrial encounter) and which personality inputs are fixed at birth versus changing over time.
- Whether the gateway only needs to send nodes an end-of-tournament message.
- NDT: image format and size, defect classes, amount of labelled data, required accuracy.

## How to work
- Make the call on small choices and say what you chose. Ask before anything expensive to redo.
- Test logic on the PC first, then confirm speed and memory on the real board.
- Keep files small and readable. Comment the why, not the what.
- Read `HANDOFF.md` for the full background.
