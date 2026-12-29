#pragma once
// One flat little-endian memory for instructions and data.
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

class Memory {
    std::vector<uint8_t> bytes_;
public:
    explicit Memory(uint32_t size = 16u << 20) : bytes_(size, 0) {}
    uint32_t size() const { return bytes_.size(); }
    // n = 1, 2 or 4. Misaligned accesses are allowed here; timing models can charge for them.
    uint32_t load(uint32_t addr, int n) const {
        check(addr, n);
        uint32_t v = 0;
        for (int k = 0; k < n; k++) v |= (uint32_t)bytes_[addr + k] << (8 * k);
        return v;
    }
    void store(uint32_t addr, int n, uint32_t v) {
        check(addr, n);
        for (int k = 0; k < n; k++) bytes_[addr + k] = v >> (8 * k);
    }
private:
    void check(uint32_t addr, int n) const {
        if (addr > bytes_.size() - n) throw std::runtime_error("memory access out of range: " + std::to_string(addr));
    }
};
