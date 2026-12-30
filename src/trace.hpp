#pragma once
// Replacement study on ChampSim instruction traces: the data accesses go through a 32 KiB L1
// and a 256 KiB L2 (both 8-way LRU), and each policy is tried on the last-level cache behind
// them. Instruction fetches are not modelled.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>
#include "replacement.hpp"

struct TraceConfig {
    int block = 64, l1_kib = 32, l1_ways = 8, l2_kib = 256, l2_ways = 8, llc_kib = 2048, llc_ways = 16;
    uint64_t warmup = 20'000'000, instructions = 80'000'000;   // warm up, then count
};

struct LlcStream {
    std::vector<uint64_t> demand;
    std::vector<uint32_t> pcs;
    size_t counted_from = 0;          // accesses before this one only warm the cache
    uint64_t instructions = 0;        // after the warm-up
    uint64_t accesses = 0;            // data accesses after the warm-up
};

// One record of ChampSim's trace format (inc/trace_instruction.h), 64 bytes, little-endian:
// ip, two branch bytes, six register numbers, two addresses written, four addresses read.
inline constexpr size_t kRecord = 64;

inline LlcStream read_trace(std::FILE* f, const TraceConfig& c) {
    Level l1(c.l1_kib, c.l1_ways, c.block, Policy::LRU), l2(c.l2_kib, c.l2_ways, c.block, Policy::LRU);
    LlcStream s;
    std::vector<unsigned char> buffer(kRecord * 4096);
    uint64_t n = 0;
    const uint64_t total = c.warmup + c.instructions;
    bool warm = c.warmup == 0;
    for (size_t got; n < total && (got = std::fread(buffer.data(), 1, buffer.size(), f)) > 0;) {
        if (got % kRecord) throw std::runtime_error("trace ends in the middle of a record (is it still compressed?)");
        for (size_t at = 0; at < got && n < total; at += kRecord, n++) {
            if (!warm && n == c.warmup) { warm = true; s.counted_from = s.demand.size(); }
            uint64_t ip, written[2], read[4];
            std::memcpy(&ip, &buffer[at], 8);
            std::memcpy(written, &buffer[at + 16], 16);
            std::memcpy(read, &buffer[at + 32], 32);
            const uint32_t pc = (uint32_t)((ip ^ ip >> 14 ^ ip >> 28) << 2);
            auto touch = [&](uint64_t address, bool write) {
                if (!address) return;
                const uint64_t line = address / c.block;
                s.accesses += warm;
                if (l1.access(line, write).hit || l2.access(line, write).hit) return;
                s.demand.push_back(line);
                s.pcs.push_back(pc);
            };
            for (uint64_t a : read) touch(a, false);
            for (uint64_t a : written) touch(a, true);
        }
    }
    if (n <= c.warmup) throw std::runtime_error("the trace is shorter than the warm-up");
    s.instructions = n - c.warmup;
    return s;
}

// misses after the warm-up
inline uint64_t replay(const LlcStream& s, Level& llc) {
    uint64_t misses = 0;
    for (size_t i = 0; i < s.demand.size(); i++) {
        const bool hit = llc.access(s.demand[i], false, true, s.pcs[i]).hit;
        misses += !hit && i >= s.counted_from;
    }
    return misses;
}

inline void trace_study(const std::string& path, const TraceConfig& c) {
    std::FILE* f = path == "-" ? stdin : std::fopen(path.c_str(), "rb");
    if (!f) throw std::runtime_error("cannot open " + path);
    const LlcStream s = read_trace(f, c);
    if (f != stdin) std::fclose(f);
    Level shape(c.llc_kib, c.llc_ways, c.block, Policy::LRU);
    const uint64_t best = belady_misses(s.demand, shape.sets(), shape.ways(), s.counted_from);
    const size_t reach = s.demand.size() - s.counted_from;
    std::printf("\nLLC %d KiB %d-way behind L1 %d KiB and L2 %d KiB, %d-byte lines, data accesses only\n",
                c.llc_kib, c.llc_ways, c.l1_kib, c.l2_kib, c.block);
    std::printf("%llu instructions counted after warm-up, %llu data accesses, %zu reach the LLC\n\n",
                (unsigned long long)s.instructions, (unsigned long long)s.accesses, reach);
    std::printf("  %-18s %10s %10s %8s %12s\n", "LLC policy", "misses", "miss rate", "MPKI", "above Belady");
    auto row = [&](const char* name, uint64_t m) {
        std::printf("  %-18s %10llu %9.1f%% %8.2f %11.1f%%\n", name, (unsigned long long)m,
                    reach ? 100.0 * m / reach : 0.0, 1000.0 * m / s.instructions,
                    best ? 100.0 * ((double)m / best - 1) : 0.0);
    };
    for (Policy p : {Policy::LRU, Policy::TreePLRU, Policy::SRRIP, Policy::DRRIP, Policy::Duel3, Policy::SHiP, Policy::Shadow3}) {
        if (p == Policy::TreePLRU && (shape.ways() & (shape.ways() - 1) || shape.ways() > 32)) continue;
        Level llc(c.llc_kib, c.llc_ways, c.block, p);
        row(policy_name(p), replay(s, llc));
    }
    row("Belady (limit)", best);
}
