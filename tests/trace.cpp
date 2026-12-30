// The trace reader and three-level study, on traces built here whose miss counts are known.
#include <cstdio>
#include <cstring>
#include "../src/trace.hpp"

static int fails = 0;
static void check(bool ok, const char* what) { if (!ok) { std::printf("FAIL trace: %s\n", what); ++fails; } }

// `passes` loads of `lines` consecutive lines, one load per instruction
static std::FILE* loop(uint64_t lines, int passes) {
    std::FILE* f = std::tmpfile();
    for (int p = 0; p < passes; p++)
        for (uint64_t i = 0; i < lines; i++) {
            unsigned char r[kRecord] = {};
            const uint64_t ip = 0x400000, address = 0x7ffd00000000ull + 64 * i;   // above 4 GiB
            std::memcpy(r, &ip, 8);
            std::memcpy(r + 32, &address, 8);
            std::fwrite(r, 1, kRecord, f);
        }
    std::rewind(f);
    return f;
}

int main() {
    TraceConfig c;
    c.warmup = 0;
    {
        std::FILE* f = loop(256, 10);                    // fits in the L1
        const LlcStream s = read_trace(f, c);
        check(s.instructions == 2560 && s.accesses == 2560, "every record is read");
        check(s.demand.size() == 256, "only the first pass leaves the L1");
        std::fclose(f);
    }
    {
        std::FILE* f = loop(8192, 3);                    // too big for the L2, fits in the LLC
        const LlcStream s = read_trace(f, c);
        check(s.demand.size() == 3 * 8192, "every pass reaches the LLC");
        Level llc(c.llc_kib, c.llc_ways, c.block, Policy::LRU);
        check(replay(s, llc) == 8192, "only the first pass misses there");
        std::fclose(f);
    }
    {
        c.warmup = 8192;
        std::FILE* f = loop(8192, 3);
        const LlcStream s = read_trace(f, c);
        check(s.instructions == 2 * 8192, "warm-up instructions are not counted");
        Level llc(c.llc_kib, c.llc_ways, c.block, Policy::LRU);
        check(replay(s, llc) == 0, "warm-up misses are not counted");
        check(belady_misses(s.demand, 2048, 16, s.counted_from) == 0, "nor by Belady");
        std::fclose(f);
    }
    if (!fails) std::printf("trace study: passed\n");
    return fails != 0;
}
