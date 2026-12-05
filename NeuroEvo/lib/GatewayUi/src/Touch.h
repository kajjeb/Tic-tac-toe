#pragma once
// Touch logic that does not need the chip: raw-to-screen calibration and
// turning noisy press samples into single taps.
#include <stdint.h>

namespace gwui {

// Raw XPT2046 readings (12 bit) to screen pixels. The commenter measured a
// raw range of about 200..3900; orientation flags depend on how the panel is
// mounted, so they are set in the firmware and checked on the board.
struct TouchCal {
    int16_t rawXMin = 200, rawXMax = 3900;
    int16_t rawYMin = 200, rawYMax = 3900;
    bool swapXY = false;   // applied first: raw X then drives screen Y
    bool invertX = false;  // applied after the swap, on screen axes
    bool invertY = false;
    int16_t width = 320, height = 240;

    void map(int rawX, int rawY, int& x, int& y) const {
        if (swapXY) { int t = rawX; rawX = rawY; rawY = t; }
        // After a swap the X calibration range follows the raw axis it came from.
        int xMin = swapXY ? rawYMin : rawXMin, xMax = swapXY ? rawYMax : rawXMax;
        int yMin = swapXY ? rawXMin : rawYMin, yMax = swapXY ? rawXMax : rawYMax;
        x = scale(rawX, xMin, xMax, width);
        y = scale(rawY, yMin, yMax, height);
        if (invertX) x = width - 1 - x;
        if (invertY) y = height - 1 - y;
    }

private:
    static int scale(int v, int lo, int hi, int size) {
        if (hi == lo) return 0;
        int s = (int)((int32_t)(v - lo) * (size - 1) / (hi - lo));
        return s < 0 ? 0 : (s >= size ? size - 1 : s);
    }
};

// The touch has no IRQ line here, so it is polled. A tap fires once, after
// kPressSamples pressed samples in a row; it re-arms only after
// kReleaseSamples released samples, so a held finger or a bounce is one tap.
class TapDetector {
public:
    static constexpr uint8_t kPressSamples = 2;
    static constexpr uint8_t kReleaseSamples = 3;

    // Returns true on the sample that completes a tap; x, y are that sample's.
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
