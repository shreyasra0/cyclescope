#pragma once
// Replacement study on ChampSim instruction traces: the data accesses go through a 32 KiB L1
// and a 256 KiB L2 (both 8-way LRU), and each policy is tried on the last-level cache behind
// them. Instruction fetches are not modelled.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>
#include "replacement.hpp"

struct TraceConfig {
    int block = 64, l1_kib = 32, l1_ways = 8, l2_kib = 256, l2_ways = 8, llc_kib = 2048, llc_ways = 16;
    uint64_t warmup = 20'000'000, instructions = 80'000'000;   // warm up, then count
    std::vector<int> more_llc_kib;    // further LLC sizes, studied on the same pass over the trace
    std::string csv;                  // print comma-separated rows under this name, not a table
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
    Level l1(c.l1_kib, c.l1_ways, c.block, Policy::LRU), l2(c.l2_kib ? c.l2_kib : c.l1_kib, c.l2_ways, c.block, Policy::LRU);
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
                if (l1.access(line, write).hit || (c.l2_kib && l2.access(line, write).hit)) return;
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
inline uint64_t replay(const LlcStream& s, Level& llc, bool tell_pc = true) {
    uint64_t misses = 0;
    for (size_t i = 0; i < s.demand.size(); i++) {
        const bool hit = llc.access(s.demand[i], false, true, tell_pc ? s.pcs[i] : 0).hit;
        misses += !hit && i >= s.counted_from;
    }
    return misses;
}

// What a predictor could learn from the instruction address. Each access is labelled by
// whether Belady would still hold the line at its next use. pc_info is the share of the
// errors of always guessing the commoner label that disappear when the guess is made per
// instruction instead: 0 = the instruction says nothing, 1 = it says everything.
struct Features { size_t pcs = 0, pcs90 = 0; double reused = 0, pc_info = 0; };

inline Features features(const LlcStream& s, const std::vector<uint8_t>& opt_hits) {
    std::vector<uint8_t> label(s.demand.size(), 0);
    std::unordered_map<uint64_t, size_t> later;
    for (size_t i = s.demand.size(); i-- > 0;) {
        auto it = later.find(s.demand[i]);
        if (it != later.end()) label[i] = opt_hits[it->second];
        later[s.demand[i]] = i;
    }
    struct Count { uint64_t all = 0, reused = 0; };
    std::unordered_map<uint32_t, Count> by_pc;
    Count total;
    for (size_t i = s.counted_from; i < s.demand.size(); i++) {
        Count& c = by_pc[s.pcs[i]];
        c.all++; c.reused += label[i];
        total.all++; total.reused += label[i];
    }
    Features f;
    if (!total.all) return f;
    uint64_t wrong = 0;
    std::vector<uint64_t> sizes;
    for (const auto& [pc, c] : by_pc) {
        wrong += std::min(c.reused, c.all - c.reused);
        sizes.push_back(c.all);
    }
    std::sort(sizes.rbegin(), sizes.rend());
    for (uint64_t seen = 0; f.pcs90 < sizes.size() && seen * 10 < total.all * 9; f.pcs90++) seen += sizes[f.pcs90];
    f.pcs = by_pc.size();
    f.reused = (double)total.reused / total.all;
    const uint64_t blind = std::min(total.reused, total.all - total.reused);
    f.pc_info = blind ? 1.0 - (double)wrong / blind : 0.0;
    return f;
}

inline void study_one_llc(const LlcStream& s, const TraceConfig& c, int llc_kib) {
    Level shape(llc_kib, c.llc_ways, c.block, Policy::LRU);
    std::vector<uint8_t> opt_hits;
    const uint64_t best = belady_misses(s.demand, shape.sets(), shape.ways(), s.counted_from, &opt_hits);
    const size_t reach = s.demand.size() - s.counted_from;
    const Features f = features(s, opt_hits);
    if (c.csv.empty()) {
        std::printf("\nLLC %d KiB %d-way behind L1 %d KiB and L2 %d KiB, %d-byte lines, data accesses only\n",
                    llc_kib, c.llc_ways, c.l1_kib, c.l2_kib, c.block);
        std::printf("%llu instructions counted after warm-up, %llu data accesses, %zu reach the LLC\n",
                    (unsigned long long)s.instructions, (unsigned long long)s.accesses, reach);
        std::printf("%zu instructions reach it, %zu of them make 90%% of the accesses; they explain %.0f%% of reuse\n\n",
                    f.pcs, f.pcs90, 100 * f.pc_info);
        std::printf("  %-20s %10s %10s %8s %12s\n", "LLC policy", "misses", "miss rate", "MPKI", "above Belady");
    }
    auto row = [&](const char* key, const char* name, uint64_t m) {
        if (!c.csv.empty())
            std::printf("%s,%d,%s,%llu,%llu,%zu,%zu,%zu,%.4f,%.4f\n", c.csv.c_str(), llc_kib, key,
                        (unsigned long long)m, (unsigned long long)s.instructions, reach, f.pcs, f.pcs90, f.reused, f.pc_info);
        else
            std::printf("  %-20s %10llu %9.1f%% %8.2f %11.1f%%\n", name, (unsigned long long)m,
                        reach ? 100.0 * m / reach : 0.0, 1000.0 * m / s.instructions,
                        best ? 100.0 * ((double)m / best - 1) : 0.0);
    };
    const std::pair<const char*, Policy> policies[] = {{"lru", Policy::LRU}, {"plru", Policy::TreePLRU},
        {"srrip", Policy::SRRIP}, {"drrip", Policy::DRRIP}, {"duel3", Policy::Duel3}, {"ship", Policy::SHiP},
        {"shadow3", Policy::Shadow3}};
    for (const auto& [key, p] : policies) {
        if (p == Policy::TreePLRU && (shape.ways() & (shape.ways() - 1) || shape.ways() > 32)) continue;
        Level llc(llc_kib, c.llc_ways, c.block, p);
        row(key, policy_name(p), replay(s, llc));
    }
    // SHiP told that every access comes from the same instruction: what the address adds
    Level blind(llc_kib, c.llc_ways, c.block, Policy::SHiP);
    row("ship1", "SHiP, one signature", replay(s, blind, false));
    row("belady", "Belady (limit)", best);
}

inline void trace_study(const std::string& path, const TraceConfig& c) {
    std::FILE* f = path == "-" ? stdin : std::fopen(path.c_str(), "rb");
    if (!f) throw std::runtime_error("cannot open " + path);
    const LlcStream s = read_trace(f, c);
    if (f != stdin) std::fclose(f);
    study_one_llc(s, c, c.llc_kib);
    for (int kib : c.more_llc_kib) study_one_llc(s, c, kib);
}
