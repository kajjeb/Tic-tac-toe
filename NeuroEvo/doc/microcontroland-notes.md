# Microcontrôland: what its data shows, and what to borrow

Notes on [microcontroland-data](https://github.com/kajjeb/microcontroland-data), era 1 (`donnees/ere-001/`).
Sources: `documentation/dictionnaire-donnees.en.md`, `documentation/architecture.en.md` and the 46 daily files (15 October to 29 November 2026), read in December 2026.
Its firmware is not published. Everything below comes from the docs and the data.

## The system in numbers
- 7 ESP32-S3 boards: an N16R8 gateway and 6 region boards, with 20 citizens per region (120 in all), over ESP-NOW.
- One country hour = one real hour. The gateway sends a TICK, and each region runs its 20 brains and replies with averages.
- Each citizen is a **9-6-3 network with int8 weights** (81 weights, real value = int8 × 5 / 127). This is the same shape as our Bobiverse probe.
  - Inputs: president's performance, satisfaction, fear, anger, ego, charisma, ambition, president's charisma, threat.
  - Outputs: support the president, stand as a candidate, rebel.
  - Weight order: hidden layer neuron by neuron (9 inputs then the bias), then the outputs (6 hidden then the bias). This is the same neuron-major layout as our `Mlp`.
- The president also gets an 8-5-5 "governing brain" that only exists during the term and learns during it.
- Random numbers: xoshiro128** seeded by splitmix32, the same generator as our `Rng.h`. Each board mixes hardware radio noise into its seed at boot, so the real country cannot be replayed. A PC simulator with fixed seeds handles reproducibility.

## Measured on the boards (era 1, 46 days)
- **Radio round** (TICK out, 6 replies in): about 0.9 to 1.5 s per hour.
- **Region compute** for 20 brains: about 1 ms. Reply delay about 0.9 s (mostly each region's waiting slot).
- **Silent region-hours: 155 of 6,624 (2.3 %).** No hour was lost at the gateway.
- **Restarts and failures:** 51 restart notes, 16 WiFi notes and 6 failed uploads. Expect restarts and design for them.
- **Free memory:** gateway heap down to about 130 KB, with nearly all of its 8 MB PSRAM free. Regions about 197 KB free heap.
- **Temperature:** region chips read up to about 80 °C (internal sensor, accurate to a few degrees).
- **Power:** the whole country draws about 6.6 W, measured hourly through a Shelly smart plug.
- **Daily file size:** 42 to 115 KB of JSON. It grew as the format added weights, lexicons and biographies.
- All 46 files match their SHA-256 checksums in `manifeste.json`.

## Design patterns worth copying

### Gateway as clock and referee (step 2b)
- One TICK per period and one reply per node. Missing replies are recorded as `null` and never filled.
- The gateway saves its state to flash every hour, so a restart loses at most an hour. It also has a 3-minute watchdog and a weekly reboot around 4 AM.
- `paquetsPerdus` counts packets dropped because the gateway's receive queue was full. Worth logging in our gateway too.
- Each node announces its seed and its last tick at boot, so the gateway can tell a reboot from a new population.

### Sending large data over ESP-NOW (step 2d, the post-tournament log report)
- Each region freezes its 81 × 20 weights and its 48-word lexicon at the first hour of the day.
- It then sends them in **9 pieces, one per hour**, after its normal reply. Lost pieces are re-sent in the following hours. Nothing in the game depends on this record.
- Our planned log report could follow the same pattern: low priority, sent after the normal reply, with lost pieces re-sent later.
- Note: this record goes against our rule that weights are never sent over the air. It works only as an archive, never as an input to training.

### The daily file (steps 2f and 2g)
- **One JSON file per day, never modified.** A manifest lists each file with its size, firmware version and SHA-256.
- A `format` number goes up whenever fields are added. Old files keep their format, and the data dictionary documents every version.
- **Events** are a letter code with raw parameters (`a`-`d`) plus a sentence in French and English. Examples: `e` election, `c` revolt, `W` new shared word, `R` record, `n` nature.
- A **`systeme.notes`** list records restarts (with the reset cause), WiFi loss and failed uploads. These explain gaps; they never fill them.
- **Biographies:** at most 16 life steps per citizen, as compact arrays `[day, hour, type, times, context, sat, anger, fear, a]`. The least notable step is dropped first.
- **Context bits** record what was happening at the same time (storm, censorship, polling day). The newspaper writes "while", never "because": the gateway does not claim causes.

### The newspaper (step 2f)
- Sentences are written in advance, and the facts choose which ones are printed. There is no LLM.
- Four citizens run the sections and sign their pieces, in a style based on their mood that day.
- New features opened one per evening (abstention, polls, fame, arts), each announced as an event. That is a nice way to roll out new rules to a live system.

## Mapping to our projects

**Project 1 (Tic-Tac-Toe)**
- The tournament tick and gateway refereeing match our plan. Their about 1 s radio round suggests our 100 ms × 5 retry guess is reasonable.
- A daily tournament file could copy the same layout: `format`, `firmware`, `parametres`, a per-game list, `evenements` with `fr`/`en` text, `systeme.notes`, `null` for missing data, and a SHA-256 manifest.
- A "fame" or mood score per node, decaying about 3 % per day, could drive the journal's bravado.

**Project 2 (Bobiverse)**
- It is the closest existing system: 9-6-3 int8 brains with personality inputs, running on S3 nodes, reporting to a gateway.
- Their inputs suggest candidates for our two missing Bobiverse inputs (for example charisma or threat) and a split between fixed traits (ego, charisma, ambition) and changing state (fear, anger, satisfaction).
- These are candidates only. The choice is still open and is Karl's to make.
- Biographies with life steps fit Bob lineages (born, cloned, met aliens, and so on).

**Engine**
- Same RNG and the same weight layout, so their weight dumps could be loaded into our `Mlp<9,6,3>` for experiments. The scale differs: theirs is × 5 / 127, ours is raw int8.

## Open points
- The firmware is closed, so the ESP-NOW message format, retry timing and learning rule are not known.
- The citizens' learning rule is not documented. The docs only say the brains "learn". Their study plan (`etudes/programme.en.md`, study 10) puts heredity, mutation and lineages in a later update ("update 5, generations"), so they have not yet done what our engine already does: evolve brains.
