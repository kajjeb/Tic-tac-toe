#pragma once
// ESP32 only: Storage on top of the Arduino Preferences (NVS) library.
// The engine itself never includes this file.
#include <Preferences.h>

#include "Persistence.h"

namespace neuroevo {

class PreferencesStorage : public Storage {
public:
    // Each project gets its own namespace (max 15 characters), e.g. "ttt_v4".
    explicit PreferencesStorage(const char* ns) : ns_(ns) {}

    bool write(const char* key, const void* data, size_t len) override {
        if (!prefs_.begin(ns_, false)) return false;
        bool ok = prefs_.putBytes(key, data, len) == len;
        prefs_.end();
        return ok;
    }
    size_t read(const char* key, void* data, size_t cap) override {
        if (!prefs_.begin(ns_, true)) return 0;
        size_t n = prefs_.isKey(key) ? prefs_.getBytesLength(key) : 0;
        if (n > 0 && n <= cap) prefs_.getBytes(key, data, n);
        prefs_.end();
        return n;
    }
    void clear() override {
        if (!prefs_.begin(ns_, false)) return;
        prefs_.clear();
        prefs_.end();
    }

private:
    const char* ns_;
    Preferences prefs_;
};

}  // namespace neuroevo
