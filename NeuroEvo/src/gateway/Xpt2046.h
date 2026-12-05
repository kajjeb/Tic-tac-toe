#pragma once
// XPT2046 touch controller on its own four pins, read by bit-banging. The
// buyer comment says the touch is not on the display's SPI bus and that
// bit-bang worked, so no second SPI peripheral is used. T_IRQ is not
// connected: the chip is polled and pressure (Z) decides "pressed".
#include <Arduino.h>

class Xpt2046 {
public:
    Xpt2046(int clk, int cs, int din, int dout) : clk_(clk), cs_(cs), din_(din), dout_(dout) {}

    void begin() {
        pinMode(clk_, OUTPUT);
        pinMode(cs_, OUTPUT);
        pinMode(din_, OUTPUT);
        pinMode(dout_, INPUT);
        digitalWrite(cs_, HIGH);
        digitalWrite(clk_, LOW);
    }

    // Raw 12-bit X, Y and a pressure value; returns true if pressed.
    // Threshold 300 is the XPT2046_Touchscreen library's; on this board a
    // finger reads about 400..2500 (androidcrypto's calibration log), and the
    // serial log prints z with every tap if this needs tuning.
    bool read(int& rawX, int& rawY, int& z, int threshold = 300) {
        digitalWrite(cs_, LOW);
        int z1 = transfer(0xB0), z2 = transfer(0xC0);
        z = z1 + 4095 - z2;
        if (z < threshold) {
            digitalWrite(cs_, HIGH);
            return false;
        }
        // Average a few samples; the first X after the Z reads is often off, so drop it.
        transfer(0xD0);
        long sx = 0, sy = 0;
        const int n = 4;
        for (int i = 0; i < n; i++) {
            sx += transfer(0xD0);
            sy += transfer(0x90);
        }
        digitalWrite(cs_, HIGH);
        rawX = (int)(sx / n);
        rawY = (int)(sy / n);
        return true;
    }

private:
    // Command byte out MSB first, then 12 result bits. The chip shifts on
    // the falling clock edge; delays keep DCLK near 250 kHz, well under its 2.5 MHz limit,
    // and give the sample-and-hold about 12 us to settle.
    int transfer(uint8_t cmd) {
        for (int i = 7; i >= 0; i--) {
            digitalWrite(din_, (cmd >> i) & 1);
            digitalWrite(clk_, HIGH);
            delayMicroseconds(2);
            digitalWrite(clk_, LOW);
            delayMicroseconds(2);
        }
        digitalWrite(din_, LOW);
        int v = 0;
        for (int i = 11; i >= 0; i--) {
            digitalWrite(clk_, HIGH);
            delayMicroseconds(2);
            digitalWrite(clk_, LOW);
            delayMicroseconds(2);
            v |= digitalRead(dout_) << i;
        }
        // The remaining 3 clocks of the 24-clock frame.
        for (int i = 0; i < 3; i++) {
            digitalWrite(clk_, HIGH);
            delayMicroseconds(2);
            digitalWrite(clk_, LOW);
            delayMicroseconds(2);
        }
        return v;
    }

    int clk_, cs_, din_, dout_;
};
