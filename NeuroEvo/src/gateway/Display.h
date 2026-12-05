#pragma once
// ILI9341 2.8" panel on the N16R8 gateway, driven by LovyanGFX on the SPI2
// bus. Pins come from the AliExpress buyer comment quoted in
// "Artificial Neural Network/ESP32-S3/README.md" and match androidcrypto's
// TFT_eSPI setup for this board (Setup802 in kajjeb/ESP32_S3_Development_Board_Ultimate_Guide).
#define LGFX_USE_V1
#include <LovyanGFX.hpp>

#include <Canvas.h>

namespace pins {
constexpr int kLcdSclk = 3, kLcdMosi = 45, kLcdMiso = 46;
constexpr int kLcdCs = 14, kLcdDc = 47, kLcdRst = 21, kLcdBacklight = 9;   // backlight: high = on
}  // namespace pins

class GatewayLcd : public lgfx::LGFX_Device {
public:
    GatewayLcd() {
        {
            auto cfg = bus_.config();
            cfg.spi_host = SPI2_HOST;
            cfg.spi_mode = 0;
            cfg.freq_write = 40000000;   // the commenter ran 40 MHz
            cfg.freq_read = 16000000;
            cfg.spi_3wire = false;
            cfg.use_lock = true;
            cfg.dma_channel = SPI_DMA_CH_AUTO;
            cfg.pin_sclk = pins::kLcdSclk;
            cfg.pin_mosi = pins::kLcdMosi;
            cfg.pin_miso = pins::kLcdMiso;
            cfg.pin_dc = pins::kLcdDc;
            bus_.config(cfg);
            panel_.setBus(&bus_);
        }
        {
            auto cfg = panel_.config();
            cfg.pin_cs = pins::kLcdCs;
            cfg.pin_rst = pins::kLcdRst;
            cfg.pin_busy = -1;
            cfg.panel_width = 240;
            cfg.panel_height = 320;
            cfg.offset_rotation = 0;
            cfg.readable = true;
            // Setup802 sets neither inversion nor colour order, so this panel
            // runs with the ILI9341 defaults: no inversion, BGR (rgb_order false).
            cfg.invert = false;
            cfg.rgb_order = false;
            cfg.bus_shared = false;  // touch is on its own pins, not this bus
            panel_.config(cfg);
        }
        {
            auto cfg = light_.config();
            cfg.pin_bl = pins::kLcdBacklight;
            cfg.invert = false;
            cfg.freq = 44100;
            cfg.pwm_channel = 7;
            light_.config(cfg);
            panel_.setLight(&light_);
        }
        setPanel(&panel_);
    }

private:
    lgfx::Panel_ILI9341 panel_;
    lgfx::Bus_SPI bus_;
    lgfx::Light_PWM light_;
};

// Forwards the library's drawing calls to the panel.
class LcdCanvas : public gwui::Canvas {
public:
    explicit LcdCanvas(GatewayLcd& lcd) : lcd_(lcd) {}
    void fillRect(int x, int y, int w, int h, uint16_t c) override { lcd_.fillRect(x, y, w, h, c); }
    void drawRect(int x, int y, int w, int h, uint16_t c) override { lcd_.drawRect(x, y, w, h, c); }
    void drawLine(int x0, int y0, int x1, int y1, uint16_t c) override { lcd_.drawLine(x0, y0, x1, y1, c); }
    void drawCircle(int cx, int cy, int r, uint16_t c) override { lcd_.drawCircle(cx, cy, r, c); }
    void drawText(int x, int y, int size, uint16_t c, const char* s) override {
        lcd_.setTextSize(size);
        lcd_.setTextColor(c);
        lcd_.setCursor(x, y);
        lcd_.print(s);
    }

private:
    GatewayLcd& lcd_;
};
