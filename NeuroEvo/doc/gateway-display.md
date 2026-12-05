# Gateway display, project 1 step a

Firmware: `src/gateway/` (env `gateway`). Screen logic: `lib/GatewayUi/` (tested on the PC in `test/test_gateway/`).

## What it does
- 320x240 landscape. Board on the left (3 x 72 px cells), panel on the right: game number, both player names in the colour of their mark (X green, O red), wins, draws, whose turn or the result, the mode, and a footer for the link state.
- Two touch buttons at the bottom right: **NEW** (new game) and **MODE** (DEMO / TOUCH).
- DEMO: stand-in players until the nodes exist. "Vegeta" plays the heuristic (win, else block, else random), "Goku" plays at random. One move every 0.7 s, 2.5 s pause after a game.
- TOUCH: tap a cell to play for the side to move.
- The players swap X and O every game, like the nodes will. The gateway's `Match` keeps the board and score; in step 2b it becomes the referee for the ESP-NOW nodes.
- Serial (115200, native USB port) prints every tap with raw and screen coordinates, and every result.

## Pins (from the buyer comment in `Artificial Neural Network/ESP32-S3/README.md`)
| Display (SPI2, LovyanGFX) | GPIO | Touch (bit-banged, own pins) | GPIO |
|---|---|---|---|
| SCLK | 3 | T_CLK | 42 |
| MOSI | 45 | T_CS | 1 |
| MISO | 46 | T_DIN | 2 |
| CS | 14 | T_DO | 41 |
| DC | 47 | T_IRQ | not connected (polled) |
| RST | 21 | | |
| Backlight | 9 (high = on) | | |

## Guesses to check on the board
1. **Rotation** (`DISPLAY_ROTATION` in `src/gateway/main.cpp`, now 1). If the text is upside down, try 3.
2. **Colours** (`Display.h`): if the background is white, set `cfg.invert = true`; if X is red instead of green, set `cfg.rgb_order = true`.
3. **Touch orientation** (`makeTouchCal()` in `main.cpp`, now swap X/Y, no inversion). Tap near the top-left and bottom-right corners and watch the serial monitor: the screen coordinates should be near 0,0 and 319,239. A magenta dot shows where each tap landed. Flip `invertX` / `invertY` or `swapXY` until they match; replace the 200..3900 raw range with the corner values you see.
4. **Touch pressure** threshold 400 (`Xpt2046::read`). Missed taps: lower it. Taps with no finger: raise it.
5. **Serial port**: `ARDUINO_USB_CDC_ON_BOOT=1` sends Serial to the port labelled USB. If you plug into the COM/UART port, set it to 0 in platformio.ini.
