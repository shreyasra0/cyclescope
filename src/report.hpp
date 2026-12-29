#pragma once
#include <algorithm>
#include <cstdio>
#include <iterator>
#include <map>
#include <string>
#include <utility>
#include <vector>
#include "ooo.hpp"
#include "pipeline.hpp"

inline double percent(uint64_t part, uint64_t whole) { return whole ? 100.0 * part / whole : 0.0; }

// Shares of cycles (or commit slots) by function, with the largest cause other than useful work.
template <class Map, int N>
inline void print_functions(const Map& by_pc, uint64_t total,
                            const std::vector<std::pair<uint32_t, std::string>>& functions, const char* const (&names)[N]) {
    // group the per-address counts by function
    std::map<std::string, std::array<uint64_t, N>> totals;
    for (const auto& [pc, counts] : by_pc) {
        auto it = std::upper_bound(functions.begin(), functions.end(), pc,
                                   [](uint32_t a, const auto& f) { return a < f.first; });
        const std::string name = it == functions.begin() ? "?" : std::prev(it)->second;
        for (int c = 0; c < N; c++) totals[name][c] += counts[c];
    }
    std::vector<std::pair<uint64_t, std::string>> order;
    for (const auto& [name, counts] : totals) {
        uint64_t sum = 0;
        for (uint64_t v : counts) sum += v;
        order.push_back({sum, name});
    }
    std::sort(order.rbegin(), order.rend());
    std::printf("\nCostliest functions (share of cycles, and the largest cause other than useful work)\n");
    for (size_t i = 0; i < order.size() && i < 8; i++) {
        const auto& counts = totals[order[i].second];
        const int worst = (int)(std::max_element(counts.begin() + 1, counts.end()) - counts.begin());
        std::printf("  %-22s %5.1f%%   %s\n", order[i].second.c_str(), percent(order[i].first, total),
                    counts[worst] ? names[worst] : "-");
    }
}

inline void print_report(const Stats& s, const std::vector<std::pair<uint32_t, std::string>>& functions) {
    auto n = [](uint64_t v) { return (unsigned long long)v; };
    std::printf("\n%llu cycles, %llu instructions, CPI %.2f\n\nWhere the cycles went\n",
                n(s.cycles), n(s.instructions), s.instructions ? (double)s.cycles / s.instructions : 0.0);
    for (int c = 0; c < kCauses; c++)
        if (s.breakdown[c])
            std::printf("  %-22s %12llu  %5.1f%%\n", kCauseName[c], n(s.breakdown[c]), percent(s.breakdown[c], s.cycles));
    std::printf("\n  branches mispredicted  %llu of %llu (%.1f%%)\n", n(s.branch_mispredicts), n(s.branches), percent(s.branch_mispredicts, s.branches));
    std::printf("  jumps redirected       %llu of %llu (%.1f%%)\n", n(s.jump_mispredicts), n(s.jumps), percent(s.jump_mispredicts, s.jumps));
    std::printf("  data L1 miss rate      %.1f%%  (L2 also missed: %.1f%% of accesses)\n", percent(s.d_l1_misses, s.data_accesses), percent(s.d_l2_misses, s.data_accesses));
    if (s.forwarded_loads) std::printf("  loads forwarded from the write buffer  %llu\n", n(s.forwarded_loads));
    std::printf("  instruction L1 misses  %.2f%%\n", percent(s.i_l1_misses, s.fetches));

    print_functions(s.by_pc, s.cycles, functions, kCauseName);
}

inline void print_report(const OooStats& s, const std::vector<std::pair<uint32_t, std::string>>& functions) {
    auto n = [](uint64_t v) { return (unsigned long long)v; };
    const uint64_t slots = s.cycles * s.width;
    std::printf("\n%llu cycles, %llu instructions, CPI %.2f, IPC %.2f (out-of-order, width %d)\n",
                n(s.cycles), n(s.instructions), (double)s.cycles / s.instructions,
                (double)s.instructions / s.cycles, s.width);
    std::printf("\nWhere the commit slots went\n");
    for (int c = 0; c < oCauses; c++)
        if (s.slots[c]) std::printf("  %-22s %5.1f%%\n", kOooName[c], percent(s.slots[c], slots));
    std::printf("\n  branches mispredicted  %llu of %llu (%.1f%%)\n", n(s.branch_mispredicts), n(s.branches), percent(s.branch_mispredicts, s.branches));
    std::printf("  loads that missed L1   %llu of %llu (%.1f%%), including wrong-path loads\n", n(s.load_misses), n(s.loads), percent(s.load_misses, s.loads));
    std::printf("  loads forwarded        %llu\n", n(s.forwarded_loads));
    std::printf("  memory order redos     %llu\n", n(s.violations));
    std::printf("  instructions squashed  %llu\n", n(s.squashed));
    std::printf("  issue blocked: reorder buffer full %llu cycles, reservation stations full %llu\n", n(s.rob_full), n(s.rs_full));
    print_functions(s.by_pc, slots, functions, kOooName);
}
