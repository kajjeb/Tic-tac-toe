#pragma once
// Do-nothing M5Cardputer for PC builds: the display swallows output and the
// keyboard never reports a key.
#include <vector>

#include "Arduino.h"

enum : uint16_t {
    BLACK = 0x0000, WHITE = 0xFFFF, RED = 0xF800, GREEN = 0x07E0, CYAN = 0x07FF, YELLOW = 0xFFE0,
    ORANGE = 0xFD20, DARKGREY = 0x7BEF, LIGHTGREY = 0xC618
};

struct MockDisplay {
    void setRotation(int) {}
    void fillScreen(uint16_t) {}
    void setTextSize(int) {}
    void setTextColor(uint16_t) {}
    void setTextColor(uint16_t, uint16_t) {}
    void setCursor(int, int) {}
    size_t print(const char* s) { return strlen(s); }
    size_t print(char) { return 1; }
    void drawFastHLine(int, int, int, uint16_t) {}
    void drawRect(int, int, int, int, uint16_t) {}
    int width() const { return 240; }
    int height() const { return 135; }
};

struct Keyboard_Class {
    struct KeysState { std::vector<char> word; };
    bool isChange() { return false; }
    bool isPressed() { return false; }
    KeysState keysState() { return KeysState(); }
};

struct MockConfig {};
struct MockM5 { MockConfig config() { return MockConfig(); } };

struct MockCardputer {
    MockDisplay Display;
    Keyboard_Class Keyboard;
    void begin(MockConfig, bool) {}
    void update() {}
};

inline MockM5 M5;
inline MockCardputer M5Cardputer;
