### Initial project
Implement the Tic Tac Toe game on a ESP-32 with only one player per node/board These players will be on ESP32-S3 Supermini Development Board WiFi Bluetooth 5.0 Ultra-Small Size ESP32 S3 S3FH4R2. Implement a Gateway board on a ESP32-S3 Wifi BT Module Development Board for Arduino IDE ESP32-S3 N16R8 who will create the board, display it and show the player's moves from the information obtained from the player nodes through ESP-NOW. This will be a proof of concept of communication of nodes thru a gateway, while maintaining an ANN

### Update 1 Gateway, Display
From the M5Stack code, create the gateway to draw the Tic Tac Toe game/board with all the addition info added (MUTs, Games, etc...). This will be done on the 2.8 Inch LCD screen from Aliexpress : https://www.aliexpress.com/item/1005008556130457.html?spm=a2g0o.order_list.order_list_main.11.587b1802lzytFS

#### Info from the site :

##### First Comment :
  Board works correctly. Esp32-s3 n16r8 detected, 16mb flash and 8mb psram ok. 2.8 inch tft display works with ili9341 driver. Touch also works with xpt2046 controller. No demo firmware was preloaded, but after setting the correct pins everything works. Good product. 

// tft ili9341
//# Define tft_cs 14
//# Define tft_rst 21
//# Define tft_dc 47
//# Define tft_mosi 45
//# Define tft_sclk 3
//# Define tft_miso 46
// touch xpt2046
//# Define touch_clk 42
//# Define touch_cs 1
//# Define touch_mosi 2
//# Define touch_miso 41
//# Define touch_irq 255

##### Second Comment :
Works great! Here are the pin connections i figured out: 

Esp32-s3-n16r8 (uicpal devkit) + 2.8" tft ili9341 with xpt2046 touch Display and touch use seperate spi buses! The touch controller does not share spi with the display. 

Display pins (spi2): 
Function Gpio 
Lcd_clk Gpio3 
Lcd_mosi Gpio45 
Lcd_miso Gpio46 
Lcd_cs Gpio14 
Lcd_dc Gpio47 
Lcd_rst Gpio21 
Lcd_bl Gpio9 (high=on) 

Touch pins (bit-bang spi - separate bus! ): 
Function Gpio 
T_clk Gpio42 
T_cs Gpio1 
T_din (mosi) Gpio2 
T_do (miso) Gpio41 
T_irq Not connected 

Tips: Use esp-idf with esp_lcd_ili9341 component 
For touch: use bit-bang spi (not hardware spi) Xpt2046 commands: x=0xd0, y=0x90, z=0xb0 Touch raw range: ~200-3900 Display spi clock: 40mhz works fine 
Rgb led on board: gpio48 (ws2812) Works perfectly with esp-idf v5.5. Display is bright and touch is responsive after calibration. Hope this saves someone else the debugging time!

### Update 2 GateWay, Communication (ESP-NOW)
Add ESP-Now Capabilities to Gateway code. The goal is to received the move from the ESP32 Player nodes.

### Update 3 ESP32 Supermini nodes, ANN
Implement the TicTacToe_ANN_M5Stack code to ESP32 Supermini Nodes. 1 Player per node. 2 nodes needed. Start with Genetic Algo. Give them names! Vegeta vs Goku! Bob vs Riker!

### Update 4 ESP32 Supermini nodes, Communication (ESP-NOW)
Add ESP-Now Capabilities to Nodes. The goal is to send the move to the Gateway. The gate way will then transmit, next turn, game over and/or results.

### Update 4 ESP32 Supermini nodes, Learning with Diwa Librairies
Implement the TicTacToe_Diwa_M5Stack code to ESP32 Supermini Nodes. Use the Retropropagation learning technique to learn from mistakes and evolve.

### Update 5 GateWay, Display
Refine display capacities. 8 bit pokemon stadium style ?

### Update 5 GateWay, Data
Add Hourly reports, journal style!

### Update 5 GateWay, Output
Prepare to host Results. I want to host a BobNet Style intranet café where the Hourly reports are showed and we get Blog entries (interviews) with the Leaders from the board. 

#### Inspiration : https://www.microcontroland.org/index.html
#### Fork of site : https://github.com/kajjeb/microcontroland

Here is the general idea from Gemini.

GitHub Pages can only host static files (HTML, CSS, JavaScript) running entirely in the visitor's web browser. It does not have a server backend to listen for incoming network requests, run active processing loops, or handle HTTP POST data payloads fired from microcontrollers like your ESP32.
However, you can use GitHub Pages as the Frontend Visualizer by splitting the layout into a two-part architecture:

The Workaround Architecture

1. The Server (Free Backend Hosting): You deploy a lightweight backend handler script to a free cloud hosting service like Render.com, Railway.app, or Supabase. This server continuously listens for your ESP32's hourly POST payload data and saves it (either to memory or a simple database).
2. The Frontend (GitHub Pages Hosting): You host an interactive HTML5 Canvas dashboard on GitHub Pages. When someone loads your GitHub Pages URL, the page runs browser JavaScript that fetches the latest saved coordinate state from your backend server and plots your ships dynamically on a 2D star map.
Would you like to build a quick Python Flask or Node.js server snippet that captures the incoming ESP32 data packet, or should we create the interactive HTML5 canvas page that you can upload directly to GitHub Pages?

### Update 6 Final update
Get Ready to work on the main project, https://github.com/kajjeb/Von-Neumann-probe-Bobiverse-
