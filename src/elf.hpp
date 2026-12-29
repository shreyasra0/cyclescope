#pragma once
// Load a 32-bit RISC-V executable into memory and return its entry address.
#include <cstdint>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>
#include "memory.hpp"

inline uint32_t load_elf(const std::string& path, Memory& mem) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("cannot open " + path);
    const std::vector<uint8_t> f{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    auto get = [&](size_t off, int n) {
        if (off + n > f.size()) throw std::runtime_error("truncated ELF file");
        uint32_t v = 0;
        for (int k = 0; k < n; k++) v |= (uint32_t)f[off + k] << (8 * k);
        return v;
    };
    if (f.size() < 52 || get(0, 4) != 0x464C457F || f[4] != 1 || f[5] != 1 || get(18, 2) != 243)
        throw std::runtime_error(path + " is not a little-endian 32-bit RISC-V ELF file");
    const uint32_t phoff = get(28, 4), phentsize = get(42, 2), phnum = get(44, 2);
    for (uint32_t i = 0; i < phnum; i++) {
        const size_t p = phoff + (size_t)i * phentsize;
        if (get(p, 4) != 1) continue;                       // only loadable segments
        const uint32_t offset = get(p + 4, 4), vaddr = get(p + 8, 4), filesz = get(p + 16, 4);
        for (uint32_t k = 0; k < filesz; k++) mem.store(vaddr + k, 1, get(offset + k, 1));
        // memory past filesz (.bss) is already zero
    }
    return get(24, 4);
}
