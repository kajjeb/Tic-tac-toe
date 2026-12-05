# Ideas from related repos

Survey of Karl's GitHub repos and forks (December 2026), grouped by project step.
These are ideas to borrow, not decisions: each one still gets decided when its step starts.
Read the other repos at `raw.githubusercontent.com/kajjeb/<repo>/HEAD/<file>`.

## Closest model: microcontroland
Forks of branbriere's [microcontroland](https://github.com/kajjeb/microcontroland) (site) and
[microcontroland-data](https://github.com/kajjeb/microcontroland-data) (raw data and docs, see `documentation/architecture.en.md`).
It already runs much of our plan:
- An ESP32-S3 N16R8 gateway and 6 ESP32-S3 nodes over ESP-NOW. Each node runs 20 small neural networks (81 connections each).
- The gateway keeps the clock: every hour it sends a TICK, and each node answers with its state.
- The core logic is in a hardware-free `lib/mcl_core`, tested on the PC (multi-year simulation). The same split as our `lib/`.
- Every evening the gateway writes a newspaper (French and English) and publishes it to GitHub Pages in one commit through the GitHub Git Data API. There is no backend server.
- Its firmware is not published. Only the docs and data are.
- Deeper notes from its data (9-6-3 int8 citizens, measured radio and failure rates, daily file format): `doc/microcontroland-notes.md`.

## Step 2a: gateway display
- [ESP32_S3_Development_Board_Ultimate_Guide](https://github.com/kajjeb/ESP32_S3_Development_Board_Ultimate_Guide) (androidcrypto): same pins as `doc/gateway-display.md`.
  Caution: GPIO 1 (T_CS) and 2 (T_DIN) are shared with the board's potentiometer and DHT11 jumpers. Leave those jumpers off.
  Its sketch `Esp32_S3_DevBoard_Tft_Ili9341_TouchCalibration_v02` gives raw touch min/max to compare with our calibration.
- [XPT2046_Touchscreen](https://github.com/kajjeb/XPT2046_Touchscreen): library option if the bit-banged touch driver gives trouble. `ts.begin(SPI1)` runs it on a second SPI bus.
- [TFT_eSPI](https://github.com/kajjeb/TFT_eSPI): has `Setup70b_ESP32_S3_ILI9341.h`, but needs its setup files edited. We stay with LovyanGFX unless it misbehaves.
- [ESP32_S3_ST7789_Starter](https://github.com/kajjeb/ESP32_S3_ST7789_Starter): wiring for a 2" ST7789 screen on a SuperMini (HSPI, pins 9-14), if the nodes ever get a screen.

## Steps 2b and 2d: ESP-NOW
From M5PORKCHOP's "PigSync" (a Cardputer project; take the sync design only, the rest is a WiFi attack tool):
- Encrypted unicast (ESP-NOW PMK/LMK keys), so no other device can spoof a move or a result.
- Chunked transfer for larger messages: 238-byte pieces, each with a sequence number, a CRC32 check and an ACK, 5 retries. This fits the planned post-tournament log report (protocol v2).
- Idle "beacon" packets with status (battery, mood, uptime). Similar to our timed status reports.
- A HELLO handshake that hands out a session token, so a node that reboots mid-tournament is noticed.

From microcontroland:
- The gateway sets the tempo with a TICK, which matches our plan.
- It saves each hour to flash so a restart loses nothing, and uses a watchdog plus a weekly reboot.
- Missing data is stored as `null`, never as 0. A lost packet stays visible.

## Steps 2c and 2e: node learning
- [diwa](https://github.com/kajjeb/diwa): float networks trained by backpropagation. It does not fit our int8 evolution, but could serve as a supervised baseline (for example, trained on solver moves).
- [esp32-ai](https://github.com/kajjeb/esp32-ai): puts each part of a model in SRAM, PSRAM or flash, depending on how often it is read. Idea: keep big tables, such as the phase-2 random-score tables, in the N16R8 gateway's PSRAM.

## Step 2f: retro display and journal with bravado
- microcontroland: all sentences are written in advance, and the day's results pick which ones get printed. Four "journalist" citizens sign articles in a style that follows their mood that day. That gives emotional bravado on the device itself, with no LLM.
- M5PORKCHOP mood system: a mood score from -100 to +100 and a short-term momentum that fades within about 30 s. It drives 7 avatar states (neutral, happy, excited, hunting, sleepy, sad, angry) and on-screen weather. Model for a node's swagger: win streaks raise it, losses lower it. It sets the journal's tone and the retro display.

## Step 2g: "intranet café" results site
microcontroland's site is a possible pattern:
- A static GitHub Pages site: daily issue, archives, RSS feed, plain-text `journal.txt`, French and English.
- The gateway commits straight to the site repo (GitHub Git Data API, one commit per issue). This may replace the Render/Railway/Supabase backend. The catch: a GitHub token has to live on the gateway.
- A separate data repo holds the raw daily files, with a manifest of SHA-256 checksums.
- Facts (raw data) and the story told about them (the journal) are always kept apart.
- [skills-github-pages](https://github.com/kajjeb/skills-github-pages): Karl's GitHub Pages exercise.

## Project 2: Bobiverse probes
- [Von-Neumann-probe-Bobiverse-](https://github.com/kajjeb/Von-Neumann-probe-Bobiverse-) (Karl's own): the full roadmap. A 2D space sim, a fleet over ESP-NOW, a genetic algorithm, Preferences saves, BobNet's hourly web map with flight trails on GitHub Pages, the 9-6-3 explore/travel/replicate network, then guppies, planets and trade.
- [bobiverse-map](https://github.com/kajjeb/bobiverse-map): a single HTML file with a canvas star map on real coordinates, a timeline slider, Bobs moving between stars and colours by lineage. A ready-made base for the BobNet site. Its licence is CC BY-SA 4.0, so anything built on it must use the same licence.
- microcontroland's citizens report fear, anger and satisfaction. Similar to the Bob personality inputs.
- Still open, not decided: the two missing inputs, and which personality inputs are fixed at birth.

## Project 3: NDT
- [ESP32-RT-ANN-ndt-evaluation](https://github.com/kajjeb/ESP32-RT-ANN-ndt-evaluation) (Karl's own): only two idea links so far.
- [yolov5](https://github.com/kajjeb/yolov5): training on the PC, with export to int8 TFLite. A small classifier fits the ESP32-S3 better than YOLO detection.
- esp32-ai (above): the memory split for models larger than SRAM.

## Not used
PycoClaw and pycoclaw-Jetpax (LLM agents that need a cloud model), hello-world, skills-communicate-using-markdown.

## Direction
A "living world on cheap boards": many small networks on S3 nodes, a gateway that keeps the clock and turns raw results into stories with personality, and a static website that tells those stories.
