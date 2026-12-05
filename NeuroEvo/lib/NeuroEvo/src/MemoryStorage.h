#pragma once
#include <map>
#include <string>
#include <vector>

#include "Persistence.h"

namespace neuroevo {

// In-memory Storage for PC tests. Uses the standard library, so keep it off the device.
class MemoryStorage : public Storage {
public:
    bool write(const char* key, const void* data, size_t len) override {
        const uint8_t* p = (const uint8_t*)data;
        data_[key].assign(p, p + len);
        return true;
    }
    size_t read(const char* key, void* data, size_t cap) override {
        auto it = data_.find(key);
        if (it == data_.end()) return 0;
        size_t n = it->second.size() < cap ? it->second.size() : cap;
        memcpy(data, it->second.data(), n);
        return it->second.size();
    }
    void clear() override { data_.clear(); }

    // Lets tests corrupt a stored record.
    std::vector<uint8_t>* raw(const char* key) {
        auto it = data_.find(key);
        return it == data_.end() ? nullptr : &it->second;
    }

private:
    std::map<std::string, std::vector<uint8_t>> data_;
};

}  // namespace neuroevo
