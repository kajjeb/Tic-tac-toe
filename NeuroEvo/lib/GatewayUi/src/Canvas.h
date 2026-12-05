#pragma once
// The few drawing calls the gateway screen needs. The firmware forwards them
// to LovyanGFX; the PC tests record them. Colours are RGB565.
#include <stdint.h>

namespace gwui {

namespace color {
constexpr uint16_t kBlack = 0x0000;
constexpr uint16_t kWhite = 0xFFFF;
constexpr uint16_t kGrey = 0x7BEF;
constexpr uint16_t kDarkGrey = 0x39E7;
constexpr uint16_t kGreen = 0x07E0;
constexpr uint16_t kRed = 0xF800;
constexpr uint16_t kYellow = 0xFFE0;
constexpr uint16_t kCyan = 0x07FF;
constexpr uint16_t kOrange = 0xFD20;
}  // namespace color

class Canvas {
public:
    virtual ~Canvas() = default;
    virtual void fillRect(int x, int y, int w, int h, uint16_t c) = 0;
    virtual void drawRect(int x, int y, int w, int h, uint16_t c) = 0;
    virtual void drawLine(int x0, int y0, int x1, int y1, uint16_t c) = 0;
    virtual void drawCircle(int cx, int cy, int r, uint16_t c) = 0;
    // size 1 = 6x8 pixels per character, size 2 = 12x16.
    virtual void drawText(int x, int y, int size, uint16_t c, const char* s) = 0;
};

}  // namespace gwui
