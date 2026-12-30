#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>
#include "compare.hpp"
#include "cpu.hpp"
#include "elf.hpp"
#include "ooo.hpp"
#include "pipeline.hpp"
#include "report.hpp"
#include "study.hpp"
#include "trace.hpp"

static const char* kUsage =
    "usage: rvsim [options] program.elf\n"
    "  --check            run the single-cycle reference alongside and compare every instruction\n"
    "  --functional       reference only, no timing\n"
    "  --stats            print plain cycle counts (for scripts)\n"
    "  --no-predictor     always fetch the next address\n"
    "  --l1 KIB --l2 KIB  data and instruction cache sizes (default 1 and 8)\n"
    "  --block BYTES      line size (default 16)\n"
    "  --l2-penalty N --mem-penalty N   extra cycles (default 10 and 100)\n"
    "  --mul N --div N    cycles in EX (default 3 and 20)\n"
    "  --perfect-icache --perfect-dcache\n"
    "beyond the lab design (off by default):\n"
    "  --write-buffer N   N-entry store buffer\n"
    "  --write-allocate   a write miss loads the line\n"
    "  --shared-l2        one L2 for instructions and data\n"
    "  --l2-ways N        L2 associativity (default 4)\n"
    "  --l2-policy rr|lru|plru|srrip|drrip|duel3|shadow3|ship   non-exclusive L2 with this replacement\n"
    "  --cache-study      compare every replacement policy, and Belady's optimum\n"
    "comparing designs (several programs allowed):\n"
    "  --vs \"OPTIONS\"     another design: these options on top of the others. Repeatable.\n"
    "replacement study on a ChampSim trace (no program needed):\n"
    "  --trace FILE|-     uncompressed trace; - reads it from a pipe\n"
    "  --warmup M --instructions M      millions (default 20 and 80)\n"
    "  --llc KIB[,KIB...] --llc-ways N  last-level cache sizes (default 2048 and 16)\n"
    "  --trace-l1 KIB --trace-l2 KIB    levels in front of it (default 32 and 256; 0: no L2)\n"
    "  --csv NAME                       comma-separated rows instead of a table\n"
    "  --dump-trace FILE  write a program's data accesses as such a trace\n"
    "out-of-order core:\n"
    "  --ooo              use it instead of the five-stage pipeline\n"
    "  --width N          instructions per cycle (default 1)\n"
    "  --rob N --rs N     reorder buffer and reservation station sizes (default 64 and 16)\n"
    "  --mem-ports N --mshrs N   loads per cycle and outstanding misses (default 1 and 8)\n"
    "  --loads strict|wait|speculate   may a load pass an older store? (default strict)\n";

static void print_stats(const Stats& s) {
    std::printf("cycles %llu\n", (unsigned long long)s.cycles);
    for (int c = 0; c < kCauses; c++) std::printf("cause%d %llu\n", c, (unsigned long long)s.breakdown[c]);
    std::printf("l2misses %llu\n", (unsigned long long)s.d_l2_misses);
}
static void print_stats(const OooStats& s) {
    std::printf("cycles %llu\n", (unsigned long long)s.cycles);
    for (int c = 0; c < oCauses; c++) std::printf("slots%d %llu\n", c, (unsigned long long)s.slots[c]);
}

// Run a timing model, optionally comparing it with the reference after every instruction.
template <class Core>
static int simulate(Core& core, const std::string& path, bool check, bool stats) {
    const uint32_t entry = load_elf(path, core.mem);
    Cpu ref;
    if (check) {
        ref.reset(load_elf(path, ref.mem));
        core.on_commit = [&](const Commit& c) {
            const uint32_t expected_pc = ref.pc;
            ref.step();
            if (c.pc != expected_pc || (c.rd && c.value != ref.reg(c.rd)))
                throw std::runtime_error("differs from the reference at pc " + std::to_string(expected_pc));
        };
    }
    core.run(entry);
    if (check) {
        bool same = ref.exited && ref.output == core.output && ref.exit_code == core.exit_code;
        for (unsigned r = 0; r < 32; r++) same = same && ref.reg(r) == core.reg(r);
        for (uint32_t a = 0; a < ref.mem.size(); a += 4) same = same && ref.mem.load(a, 4) == core.mem.load(a, 4);
        if (!same) throw std::runtime_error("final state differs from the reference");
    }
    std::fwrite(core.output.data(), 1, core.output.size(), stdout);
    if (stats) print_stats(core.st);
    else print_report(core.st, load_functions(path));
    return core.exit_code;
}

struct Options {
    Design design;                        // cfg and ooo
    bool check = false, functional = false, stats = false, study = false;
    std::vector<std::string> programs, versus;
    std::string trace;                    // a ChampSim trace to study, "-" for standard input
    std::string dump;                     // where to write a program's accesses
    TraceConfig tc;
};

// Apply command-line words to the options. Returns false on anything not understood.
static bool parse(const std::vector<std::string>& args, Options& o) {
    Config& cfg = o.design.cfg;
    const size_t argc = args.size();
    for (size_t i = 0; i < argc; i++) {
        const std::string& a = args[i];
        bool bad = false;
        auto value = [&](int min) {
            const int v = i + 1 < argc ? std::atoi(args[++i].c_str()) : -1;
            if (v < min) { std::fprintf(stderr, "rvsim: bad value for %s\n", a.c_str()); bad = true; return min; }
            return v;
        };
        auto word = [&]() { return i + 1 < argc ? args[++i] : std::string(); };
        if (a == "--check") o.check = true;
        else if (a == "--functional") o.functional = true;
        else if (a == "--stats") o.stats = true;
        else if (a == "--no-predictor") cfg.predictor.enabled = false;
        else if (a == "--perfect-icache") cfg.perfect_icache = true;
        else if (a == "--perfect-dcache") cfg.perfect_dcache = true;
        else if (a == "--write-buffer") cfg.write_buffer = value(0);
        else if (a == "--write-allocate") cfg.write_allocate = true;
        else if (a == "--shared-l2") cfg.shared_l2 = true;
        else if (a == "--ooo") o.design.ooo = true;
        else if (a == "--width") cfg.width = value(1);
        else if (a == "--rob") cfg.rob_size = value(1);
        else if (a == "--rs") cfg.rs_size = value(1);
        else if (a == "--mem-ports") cfg.mem_ports = value(1);
        else if (a == "--mshrs") cfg.mshrs = value(1);
        else if (a == "--loads") {
            const std::string v = word();
            if (v == "strict") cfg.loads = LoadPolicy::Strict;
            else if (v == "wait") cfg.loads = LoadPolicy::Wait;
            else if (v == "speculate") cfg.loads = LoadPolicy::Speculate;
            else return false;
        }
        else if (a == "--cache-study") o.study = true;
        else if (a == "--l2-ways") cfg.icache.l2_ways = cfg.dcache.l2_ways = value(1);
        else if (a == "--l2-policy") {
            const std::string v = word();
            const std::pair<const char*, Policy> names[] = {{"rr", Policy::RoundRobin}, {"lru", Policy::LRU},
                {"plru", Policy::TreePLRU}, {"srrip", Policy::SRRIP}, {"drrip", Policy::DRRIP},
                {"duel3", Policy::Duel3}, {"ship", Policy::SHiP}, {"shadow3", Policy::Shadow3}};
            Policy p = Policy::Lab;
            for (const auto& [name, q] : names) if (v == name) p = q;
            if (p == Policy::Lab) return false;
            cfg.icache.l2_policy = cfg.dcache.l2_policy = p;
        }
        else if (a == "--l1") cfg.icache.l1_kib = cfg.dcache.l1_kib = value(1);
        else if (a == "--l2") cfg.icache.l2_kib = cfg.dcache.l2_kib = value(1);
        else if (a == "--block") cfg.icache.block = cfg.dcache.block = value(4);
        else if (a == "--l2-penalty") cfg.l2_penalty = value(0);
        else if (a == "--mem-penalty") cfg.memory_penalty = value(0);
        else if (a == "--mul") cfg.mul_latency = value(1);
        else if (a == "--div") cfg.div_latency = value(1);
        else if (a == "--trace") o.trace = word();
        else if (a == "--warmup") o.tc.warmup = 1'000'000ull * value(0);
        else if (a == "--instructions") o.tc.instructions = 1'000'000ull * value(1);
        else if (a == "--llc") {
            std::istringstream sizes(word());
            std::vector<int> kib;
            for (std::string one; std::getline(sizes, one, ',');) kib.push_back(std::atoi(one.c_str()));
            if (kib.empty() || *std::min_element(kib.begin(), kib.end()) < 1) return false;
            o.tc.llc_kib = kib[0];
            o.tc.more_llc_kib.assign(kib.begin() + 1, kib.end());
        }
        else if (a == "--trace-l1") o.tc.l1_kib = value(1);
        else if (a == "--trace-l2") o.tc.l2_kib = value(0);
        else if (a == "--csv") o.tc.csv = word();
        else if (a == "--dump-trace") o.dump = word();
        else if (a == "--llc-ways") o.tc.llc_ways = value(1);
        else if (a == "--vs") o.versus.push_back(word());
        else if (!a.empty() && a[0] != '-') o.programs.push_back(a);
        else return false;
        if (bad) return false;
    }
    return true;
}

int main(int argc, char** argv) {
    Options o;
    if (!parse({argv + 1, argv + argc}, o) || (o.programs.empty() && o.trace.empty()) || (o.versus.empty() && o.programs.size() > 1)) {
        std::fputs(kUsage, stderr);
        return 2;
    }
    if (!o.trace.empty()) {
        try { trace_study(o.trace, o.tc); return 0; }
        catch (const std::exception& e) { std::fprintf(stderr, "rvsim: %s\n", e.what()); return 1; }
    }
    const std::string path = o.programs[0];
    Config& cfg = o.design.cfg;
    try {
        if (!o.versus.empty()) {
            // the options given directly are the baseline; each --vs adds to them
            std::vector<Design> designs{o.design};
            std::string base;
            for (int i = 1; i < argc; i++) {
                const std::string w = argv[i];
                if (w == "--vs") ++i;
                else if (std::find(o.programs.begin(), o.programs.end(), w) == o.programs.end())
                    base += (base.empty() ? "" : " ") + w;
            }
            designs[0].name = base.empty() ? "(defaults)" : base;
            for (const std::string& text : o.versus) {
                std::istringstream in(text);
                std::vector<std::string> words{std::istream_iterator<std::string>(in), {}};
                Options extra;
                extra.design = o.design;
                if (!parse(words, extra) || !extra.programs.empty() || !extra.versus.empty()) {
                    std::fprintf(stderr, "rvsim: cannot read the design \"%s\"\n", text.c_str());
                    return 2;
                }
                extra.design.name = text;
                designs.push_back(extra.design);
            }
            return compare_designs(designs, o.programs) ? 0 : 1;
        }
        if (!o.dump.empty()) { dump_trace(path, o.dump); return 0; }
        if (o.study) { replacement_study(path, cfg.dcache); return 0; }
        if (o.functional) {
            Cpu cpu;
            cpu.reset(load_elf(path, cpu.mem));
            cpu.run();
            std::fwrite(cpu.output.data(), 1, cpu.output.size(), stdout);
            std::fprintf(stderr, "[%llu instructions, exit code %d]\n", (unsigned long long)cpu.instructions, cpu.exit_code);
            return cpu.exit_code;
        }
        if (o.design.ooo) {
            OutOfOrder core(cfg);
            return simulate(core, path, o.check, o.stats);
        }
        Pipeline pipe(cfg);
        return simulate(pipe, path, o.check, o.stats);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "rvsim: %s\n", e.what());
        return 1;
    }
}
