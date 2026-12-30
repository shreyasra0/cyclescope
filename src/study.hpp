#pragma once
// Replacement study: run the program once on the reference simulator, record its data
// accesses, and replay them through an L1 and then through an L2 under each policy.
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>
#include "cache.hpp"
#include "cpu.hpp"
#include "elf.hpp"
#include "replacement.hpp"

// the lines that miss in an L1 (round-robin, write-back, write-allocate), in program order
struct L2Stream {
    uint64_t accesses = 0;
    std::vector<uint64_t> demand;                  // L1 misses
    std::vector<uint32_t> pcs;                     // and the instruction behind each
    struct Back { size_t after; uint64_t line; };  // dirty L1 victims
    std::vector<Back> backs;
};

inline L2Stream record(const std::string& path, const CacheConfig& c) {
    Cpu cpu;
    cpu.reset(load_elf(path, cpu.mem));
    Level l1(c.l1_kib, c.l1_ways, c.block, Policy::RoundRobin);
    L2Stream s;
    cpu.on_access = [&](uint32_t addr, int size, bool write) {
        for (uint32_t line = addr / c.block; line <= (addr + size - 1) / c.block; line++) {
            ++s.accesses;
            const Level::Result r = l1.access(line, write);
            if (!r.hit) { s.demand.push_back(line); s.pcs.push_back(cpu.access_pc); }
            if (r.wrote_back) s.backs.push_back({s.demand.size(), r.victim});
        }
    };
    cpu.run();
    return s;
}

inline uint64_t replay(const L2Stream& s, Level& l2) {
    uint64_t misses = 0;
    size_t b = 0;
    for (size_t i = 0; i < s.demand.size(); i++) {
        misses += !l2.access(s.demand[i], false, true, s.pcs[i]).hit;
        for (; b < s.backs.size() && s.backs[b].after == i + 1; b++) l2.write_back(s.backs[b].line);
    }
    return misses;
}

inline void replacement_study(const std::string& path, const CacheConfig& c) {
    const L2Stream s = record(path, c);
    Level shape(c.l2_kib, c.l2_ways, c.block, Policy::LRU);
    const uint64_t best = belady_misses(s.demand, shape.sets(), shape.ways());
    std::printf("\nL1 %d KiB %d-way, L2 %d KiB %d-way (%u sets), %d-byte lines, data accesses only\n",
                c.l1_kib, c.l1_ways, c.l2_kib, c.l2_ways, shape.sets(), c.block);
    std::printf("%llu accesses, %zu reach the L2\n\n  %-18s %10s %10s %12s\n",
                (unsigned long long)s.accesses, s.demand.size(), "L2 policy", "misses", "miss rate", "above Belady");
    auto row = [&](const char* name, uint64_t m) {
        std::printf("  %-18s %10llu %9.1f%% %11.1f%%\n", name, (unsigned long long)m,
                    s.demand.empty() ? 0.0 : 100.0 * m / s.demand.size(), best ? 100.0 * ((double)m / best - 1) : 0.0);
    };
    for (Policy p : {Policy::RoundRobin, Policy::LRU, Policy::TreePLRU, Policy::SRRIP, Policy::DRRIP, Policy::Duel3, Policy::SHiP, Policy::Shadow3}) {
        if (p == Policy::TreePLRU && (shape.ways() & (shape.ways() - 1) || shape.ways() > 32)) continue;
        Level l2(c.l2_kib, c.l2_ways, c.block, p);
        row(policy_name(p), replay(s, l2));
    }
    row("Belady (limit)", best);
}

// Write the program's data accesses in ChampSim's trace format, one record per access, so
// the trace study can be run on it. Records that are not accesses are left out.
inline void dump_trace(const std::string& path, const std::string& out) {
    Cpu cpu;
    cpu.reset(load_elf(path, cpu.mem));
    std::FILE* f = std::fopen(out.c_str(), "wb");
    if (!f) throw std::runtime_error("cannot write " + out);
    uint64_t n = 0;
    cpu.on_access = [&](uint32_t addr, int, bool write) {
        unsigned char r[64] = {};
        const uint64_t ip = cpu.access_pc, address = addr;
        std::memcpy(r, &ip, 8);
        std::memcpy(r + (write ? 16 : 32), &address, 8);
        std::fwrite(r, 1, sizeof r, f);
        ++n;
    };
    cpu.run();
    std::fclose(f);
    std::fprintf(stderr, "%llu data accesses written to %s\n", (unsigned long long)n, out.c_str());
}
