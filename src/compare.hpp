#pragma once
// Run several designs on several programs and rank them by simulated cycles.
#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>
#include "elf.hpp"
#include "ooo.hpp"
#include "pipeline.hpp"
#include "report.hpp"

struct Design {
    std::string name;   // the options that make it
    Config cfg;
    bool ooo = false;
};

struct Outcome {
    uint64_t cycles = 0, instructions = 0;
    std::string output;
    int exit_code = 0;
    const char* lost_to = "-";   // the largest cause other than useful work
    double lost_share = 0;
};

template <class Core, class Counts, int N>
inline Outcome measure(Core& core, const std::string& path, const Counts& (*counts)(const Core&),
                       const char* const (&names)[N]) {
    core.run(load_elf(path, core.mem));
    Outcome r;
    r.cycles = core.st.cycles;
    r.instructions = core.st.instructions;
    r.output = core.output;
    r.exit_code = core.exit_code;
    const Counts& c = counts(core);
    int worst = 1;
    uint64_t total = 0;
    for (int k = 0; k < N; k++) {
        total += c[k];
        if (k > 1 && c[k] > c[worst]) worst = k;
    }
    r.lost_to = names[worst];
    r.lost_share = percent(c[worst], total);
    return r;
}

inline Outcome run_design(const Design& d, const std::string& path) {
    if (d.ooo) {
        OutOfOrder core(d.cfg);
        using Counts = decltype(core.st.slots);
        return measure<OutOfOrder, Counts>(core, path,
            +[](const OutOfOrder& c) -> const Counts& { return c.st.slots; }, kOooName);
    }
    Pipeline core(d.cfg);
    using Counts = decltype(core.st.breakdown);
    return measure<Pipeline, Counts>(core, path,
        +[](const Pipeline& c) -> const Counts& { return c.st.breakdown; }, kCauseName);
}

// The first design is the baseline. Returns false if a design changed what a program did.
inline bool compare_designs(const std::vector<Design>& designs, const std::vector<std::string>& programs) {
    bool same = true;
    std::vector<std::vector<double>> change(designs.size());   // per design, % against the baseline
    for (const std::string& path : programs) {
        std::vector<Outcome> r;
        for (const Design& d : designs) r.push_back(run_design(d, path));
        std::vector<size_t> order(designs.size());
        for (size_t i = 0; i < order.size(); i++) order[i] = i;
        std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return r[a].cycles < r[b].cycles; });
        std::printf("\n%s  (%llu instructions)\n", path.c_str(), (unsigned long long)r[0].instructions);
        std::printf("  %-4s %-48s %12s %6s %9s   %s\n", "rank", "design", "cycles", "CPI", "vs first", "most cycles lost to");
        for (size_t k = 0; k < order.size(); k++) {
            const Outcome& o = r[order[k]];
            const double delta = 100.0 * ((double)o.cycles / r[0].cycles - 1);
            std::printf("  %-4zu %-48s %12llu %6.2f %+8.1f%%   %s (%.0f%%)\n", k + 1, designs[order[k]].name.c_str(),
                        (unsigned long long)o.cycles, (double)o.cycles / o.instructions, delta, o.lost_to, o.lost_share);
        }
        for (size_t i = 0; i < designs.size(); i++) {
            change[i].push_back(100.0 * ((double)r[i].cycles / r[0].cycles - 1));
            if (r[i].output != r[0].output || r[i].exit_code != r[0].exit_code) {
                std::printf("  WARNING: design %s changed the program's result\n", designs[i].name.c_str());
                same = false;
            }
        }
    }
    if (programs.size() > 1) {
        std::printf("\nOver %zu programs, against %s\n  %-48s %9s %9s %9s\n", programs.size(),
                    designs[0].name.c_str(), "design", "average", "best", "worst");
        for (size_t i = 0; i < designs.size(); i++) {
            double sum = 0, lo = change[i][0], hi = change[i][0];
            for (double v : change[i]) { sum += v; lo = std::min(lo, v); hi = std::max(hi, v); }
            std::printf("  %-48s %+8.1f%% %+8.1f%% %+8.1f%%\n", designs[i].name.c_str(), sum / change[i].size(), lo, hi);
        }
    }
    return same;
}
