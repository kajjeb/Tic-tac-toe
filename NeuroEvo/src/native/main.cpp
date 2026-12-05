// The native environment exists for the PC tests (`pio test -e native`).
// This stub only gives `pio run -e native` (and the VS Code Build button,
// since native is the default environment) something that compiles, instead
// of trying to build ESP32 firmware against the test mocks.
#include <stdio.h>

int main() {
    puts("Nothing to run on the PC: use `pio test -e native`, or build a board env such as cardputer_ttt.");
    return 0;
}
