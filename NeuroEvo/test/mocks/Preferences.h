#pragma once
// In-memory Preferences (NVS) for PC builds. Namespaces persist for the
// life of the process, like flash across a reboot.
#include <map>
#include <string>
#include <vector>

#include "Arduino.h"

class Preferences {
public:
    bool begin(const char* ns, bool readOnly = false) { ns_ = ns; ro_ = readOnly; return true; }
    void end() { ns_.clear(); }
    bool clear() { if (ro_) return false; store()[ns_].clear(); return true; }
    bool isKey(const char* key) { return space().count(key) > 0; }

    size_t putBytes(const char* key, const void* v, size_t len) {
        if (ro_) return 0;
        const uint8_t* p = (const uint8_t*)v;
        space()[key].assign(p, p + len);
        return len;
    }
    size_t getBytesLength(const char* key) { return isKey(key) ? space()[key].size() : 0; }
    size_t getBytes(const char* key, void* buf, size_t maxLen) {
        if (!isKey(key)) return 0;
        auto& v = space()[key];
        if (v.size() > maxLen) return 0;   // matches the ESP32 library: too small a buffer reads nothing
        memcpy(buf, v.data(), v.size());
        return v.size();
    }
    size_t putUChar(const char* key, uint8_t v) { return putBytes(key, &v, 1); }
    uint8_t getUChar(const char* key, uint8_t def = 0) { uint8_t v = def; getBytes(key, &v, 1); return v; }
    size_t putUInt(const char* key, uint32_t v) { return putBytes(key, &v, 4); }
    uint32_t getUInt(const char* key, uint32_t def = 0) { uint32_t v = def; getBytes(key, &v, 4); return v; }

    static void wipeAll() { store().clear(); }

private:
    using Space = std::map<std::string, std::vector<uint8_t>>;
    static std::map<std::string, Space>& store() { static std::map<std::string, Space> s; return s; }
    Space& space() { return store()[ns_]; }
    std::string ns_;
    bool ro_ = false;
};
