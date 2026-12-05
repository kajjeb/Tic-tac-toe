#pragma once
// Touch logic that does not need the chip: raw-to-screen calibration, a
// three-tap calibration solver, and turning noisy press samples into taps.
#include <stdint.h>
#include <stdlib.h>

namespace gwui {

// Raw XPT2046 readings (12 bit) to screen pixels. Which raw axis drives
// screen X, and in which direction, depends on how the panel is mounted and
// on the display rotation, so the firmware calibrates it with three taps
// (calibrateTouch below) and keeps the result in flash.
struct TouchCal {
    static constexpr uint8_t kVersion = 1;   // bump if the fields change; old saves are then ignored
    uint8_t version = kVersion;
    bool swapXY = true;   // true: the chip's Y reading drives screen X
    // Raw value (after the swap) at screen x = 0 and x = width-1; at y = 0 and
    // y = height-1. A "max" below its "at0" means that axis runs backwards.
    // Defaults: the raw range androidcrypto measured on this board
    // (408..3741 and 365..3860, ESP32_S3_Development_Board_Ultimate_Guide);
    // the orientation is a guess until calibrated.
    int16_t xAt0 = 365, xAtMax = 3860;
    int16_t yAt0 = 408, yAtMax = 3741;
    int16_t width = 320, height = 240;

    void map(int rawX, int rawY, int& x, int& y) const {
        if (swapXY) { int t = rawX; rawX = rawY; rawY = t; }
        x = scale(rawX, xAt0, xAtMax, width);
        y = scale(rawY, yAt0, yAtMax, height);
    }

    bool plausible() const {
        // Both axes must span a good part of the 12-bit range, or the taps were bad.
        return version == kVersion && abs(xAtMax - xAt0) > 1000 && abs(yAtMax - yAt0) > 1000 &&
               width > 0 && height > 0;
    }

private:
    static int scale(int v, int at0, int atMax, int size) {
        if (atMax == at0) return 0;
        int s = (int)((int32_t)(v - at0) * (size - 1) / (atMax - at0));
        return s < 0 ? 0 : (s >= size ? size - 1 : s);
    }
};

// Screen targets for the three calibration taps: top-left, top-right,
// bottom-left, inset so a finger can reach them.
struct CalTargets {
    int16_t x[3], y[3];
};
inline CalTargets calTargets(int width, int height, int inset = 20) {
    return {{(int16_t)inset, (int16_t)(width - 1 - inset), (int16_t)inset},
            {(int16_t)inset, (int16_t)inset, (int16_t)(height - 1 - inset)}};
}

// Solves the calibration from the raw readings at the three targets.
// Top-left to top-right moves only along screen X, so the raw axis that
// changed more there is the one driving X; top-left to bottom-left gives Y.
// The edges are extrapolated from the inset targets. Returns false (and
// leaves cal alone) when the taps cannot be right, e.g. the same spot twice.
inline bool calibrateTouch(const int rawX[3], const int rawY[3], int width, int height, TouchCal& cal,
                           int inset = 20) {
    CalTargets t = calTargets(width, height, inset);
    int dxAcross = abs(rawX[1] - rawX[0]), dyAcross = abs(rawY[1] - rawY[0]);
    int dxDown = abs(rawX[2] - rawX[0]), dyDown = abs(rawY[2] - rawY[0]);
    bool swap = dyAcross > dxAcross;
    // the other tap pair must agree, or the taps were sloppy
    if (swap != (dxDown > dyDown)) return false;
    auto a = [&](int i) { return swap ? rawY[i] : rawX[i]; };   // raw axis driving screen X
    auto b = [&](int i) { return swap ? rawX[i] : rawY[i]; };   // raw axis driving screen Y
    int spanX = t.x[1] - t.x[0], spanY = t.y[2] - t.y[0];
    // raw per pixel times the pixel distance to each edge, in 32 bits
    int32_t dA = a(1) - a(0), dB = b(2) - b(0);
    TouchCal c;
    c.swapXY = swap;
    c.width = width;
    c.height = height;
    c.xAt0 = (int16_t)(a(0) - dA * t.x[0] / spanX);
    c.xAtMax = (int16_t)(a(0) + dA * (width - 1 - t.x[0]) / spanX);
    c.yAt0 = (int16_t)(b(0) - dB * t.y[0] / spanY);
    c.yAtMax = (int16_t)(b(0) + dB * (height - 1 - t.y[0]) / spanY);
    if (!c.plausible()) return false;
    cal = c;
    return true;
}

// The touch has no IRQ line here, so it is polled. A tap fires once, after
// kPressSamples pressed samples in a row; it re-arms only after
// kReleaseSamples released samples, so a held finger or a bounce is one tap.
class TapDetector {
public:
    static constexpr uint8_t kPressSamples = 2;
    static constexpr uint8_t kReleaseSamples = 3;

    // Returns true on the sample that completes a tap.
    bool feed(bool pressed) {
        if (pressed) {
            released_ = 0;
            if (armed_ && ++pressedRun_ >= kPressSamples) {
                armed_ = false;
                return true;
            }
        } else {
            pressedRun_ = 0;
            if (!armed_ && ++released_ >= kReleaseSamples) armed_ = true;
        }
        return false;
    }

private:
    bool armed_ = true;
    uint8_t pressedRun_ = 0, released_ = 0;
};

}  // namespace gwui
