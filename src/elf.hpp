#pragma once
// Load a 32-bit RISC-V executable into memory and return its entry address.
#include <algorithm>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <utility>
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

// Function names and start addresses, sorted by address, for the profile.
inline std::vector<std::pair<uint32_t, std::string>> load_functions(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    const std::vector<uint8_t> f{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    auto get = [&](size_t off, int n) {
        if (off + n > f.size()) throw std::runtime_error("truncated ELF file");
        uint32_t v = 0;
        for (int k = 0; k < n; k++) v |= (uint32_t)f[off + k] << (8 * k);
        return v;
    };
    std::vector<std::pair<uint32_t, std::string>> out;
    const size_t shoff = get(32, 4), shentsize = get(46, 2), shnum = get(48, 2);
    for (size_t i = 0; i < shnum; i++) {
        const size_t h = shoff + i * shentsize;
        if (get(h + 4, 4) != 2) continue;                          // the symbol table
        const size_t off = get(h + 16, 4), size = get(h + 20, 4);
        const size_t strings = get(shoff + get(h + 24, 4) * shentsize + 16, 4);
        for (size_t s = off; s + 16 <= off + size; s += 16) {
            std::string name;
            for (size_t k = strings + get(s, 4); k < f.size() && f[k]; k++) name += (char)f[k];
            if ((get(s + 12, 1) & 0xF) == 2 || name == "_start") out.push_back({get(s + 4, 4), name});
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}
