// Hand-worked schedules for the out-of-order core: the cycle in which each instruction is
// issued, starts executing, writes its result and commits. Caches are perfect.
#include <cstdio>
#include <initializer_list>
#include <vector>
#include "../src/ooo.hpp"

static uint32_t R(uint32_t f7, uint32_t rs2, uint32_t rs1, uint32_t f3, uint32_t rd) { return f7 << 25 | rs2 << 20 | rs1 << 15 | f3 << 12 | rd << 7 | 0x33; }
static uint32_t I(uint32_t imm, uint32_t rs1, uint32_t f3, uint32_t rd, uint32_t op) { return (imm & 0xFFF) << 20 | rs1 << 15 | f3 << 12 | rd << 7 | op; }

static std::vector<Times> run(std::vector<uint32_t> code, Config cfg = {}) {
    cfg.perfect_icache = cfg.perfect_dcache = true;
    cfg.predictor.enabled = false;
    code.push_back(I(93, 0, 0, 17, 0x13));
    code.push_back(0x73);
    OutOfOrder core(cfg);
    for (size_t k = 0; k < code.size(); k++) core.mem.store(0x10000 + 4 * k, 4, code[k]);
    std::vector<Times> out;
    core.on_times = [&](const Times& t) { out.push_back(t); };
    core.run(0x10000, 10'000);
    return out;
}
static int fails = 0;
struct Want { int issue, execute, write, commit; };
static void expect(const char* name, const std::vector<Times>& got, std::initializer_list<Want> want) {
    size_t k = 0;
    for (const Want& w : want) {
        const Times& t = got.at(k++);
        if ((int)t.issue != w.issue || (int)t.execute != w.execute || (int)t.write != w.write || (int)t.commit != w.commit) {
            std::printf("FAIL out-of-order timing %s, instruction %zu: got %d %d %d %d, expected %d %d %d %d\n", name, k,
                        (int)t.issue, (int)t.execute, (int)t.write, (int)t.commit, w.issue, w.execute, w.write, w.commit);
            ++fails;
        }
    }
}

int main() {
    const uint32_t t0 = 5, t1 = 6, t2 = 7, sp = 2;
    // fetched in cycle 1, decoded in 2, issued from 3, one per cycle
    expect("independent", run({I(1, 0, 0, t0, 0x13), I(2, 0, 0, t1, 0x13)}),
           {{3, 4, 5, 6}, {4, 5, 6, 7}});
    // the second waits for the first's broadcast and starts the cycle after it
    expect("dependent", run({I(1, 0, 0, t0, 0x13), I(1, t0, 0, t1, 0x13)}),
           {{3, 4, 5, 6}, {4, 6, 7, 8}});
    // a 20-cycle divide: the later add finishes first but commits after it
    expect("divide then add", run({R(1, sp, sp, 4, t0), I(1, 0, 0, t1, 0x13)}),
           {{3, 4, 24, 25}, {4, 5, 6, 26}});
    // renaming: the second write of t0 does not wait for the divide or the first reader
    expect("renaming", run({R(1, sp, sp, 4, t0), I(1, t0, 0, t1, 0x13), I(7, 0, 0, t0, 0x13), I(1, t0, 0, t2, 0x13)}),
           {{3, 4, 24, 25}, {4, 25, 26, 27}, {5, 6, 7, 28}, {6, 8, 9, 29}});
    // strict ordering: the load starts only after the older store has committed
    expect("load after store", run({sp << 15 | 2 << 12 | 0x23, I(0, sp, 2, t0, 0x03)}),
           {{3, 4, 5, 6}, {4, 7, 9, 10}});
    // beq taken but predicted not taken: the target is fetched the cycle after it executes
    expect("mispredicted branch", run({0x00000463 /* beq x0, x0, +8 */, I(1, 0, 0, t0, 0x13), I(2, 0, 0, t1, 0x13)}),
           {{3, 4, 5, 6}, {7, 8, 9, 10}});
    // The load-store queue. A divide gives 1, so "15(t0)" is address 16, known late.
    const uint32_t divide = R(1, sp, sp, 4, t0), store16 = sp << 20 | t0 << 15 | 2 << 12 | 15 << 7 | 0x23;
    Config wait, speculate;
    wait.loads = LoadPolicy::Wait;
    speculate.loads = LoadPolicy::Speculate;
    const auto other = std::vector<uint32_t>{divide, store16, I(0, sp, 2, t1, 0x03)};   // a different address
    expect("strict, other address", run(other), {{3, 4, 24, 25}, {4, 25, 26, 27}, {5, 28, 30, 31}});
    expect("wait, other address", run(other, wait), {{3, 4, 24, 25}, {4, 25, 26, 27}, {5, 26, 28, 29}});
    expect("speculate, other address", run(other, speculate), {{3, 4, 24, 25}, {4, 25, 26, 27}, {5, 6, 8, 28}});
    // same address: the speculative load was wrong, is squashed and issued again
    expect("speculate, same address", run({divide, store16, I(16, 0, 2, t1, 0x03)}, speculate),
           {{3, 4, 24, 25}, {4, 25, 26, 27}, {28, 29, 31, 32}});
    // address known early, data late: the load waits for the data and takes it from the queue
    expect("forward", run({divide, t0 << 20 | sp << 15 | 2 << 12 | 0x23, I(0, sp, 2, t1, 0x03)}, wait),
           {{3, 4, 24, 25}, {4, 25, 26, 27}, {5, 26, 28, 29}});
    if (!fails) std::printf("out-of-order timing: passed\n");
    return fails != 0;
}
