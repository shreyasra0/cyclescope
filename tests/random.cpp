// Random straight-line code with forward branches and few registers, so that hazards are
// dense. Each program runs on the reference and on the pipeline, compared instruction by
// instruction, under several hardware settings.
#include <array>
#include <cstdio>
#include <random>
#include <vector>
#include "../src/cpu.hpp"
#include "../src/ooo.hpp"
#include "../src/pipeline.hpp"

static std::vector<uint32_t> make(std::mt19937& g) {
    auto pick = [&](int n) { return (uint32_t)(g() % n); };
    auto reg = [&] { return 1 + pick(7); };
    auto R = [](std::array<uint32_t, 5> a) { return a[0] << 25 | a[1] << 20 | a[2] << 15 | a[3] << 12 | a[4] << 7 | 0x33; };
    auto I = [](std::array<uint32_t, 5> a) { return (a[0] & 0xFFF) << 20 | a[1] << 15 | a[2] << 12 | a[3] << 7 | a[4]; };
    std::vector<uint32_t> code;
    code.push_back(0x00040437);                        // lui s0, 0x40 : data base
    for (uint32_t r = 1; r <= 7; r++) code.push_back(I({(uint32_t)g(), 0, 0, r, 0x13}));
    code.push_back(I({0, 8, 0, 9, 0x13}));               // addi x9, s0, 0
    const int body = 200;
    for (int k = 0; k < body; k++) {
        switch (pick(10)) {
            case 0: code.push_back(R({0, reg(), reg(), pick(8), reg()})); break;
            case 1: code.push_back(R({1, reg(), reg(), pick(8), reg()})); break;          // mul, div
            case 2: code.push_back(I({(uint32_t)g(), reg(), 0, reg(), 0x13})); break;
            case 3: { static const uint32_t f3[5] = {0, 1, 2, 4, 5};
                      code.push_back(I({pick(256), 8, f3[pick(5)], reg(), 0x03})); break; }   // loads
            case 4: { const uint32_t o = pick(256);                                       // stores
                      const uint32_t src = reg(), width = pick(3);
                      code.push_back((o >> 5) << 25 | src << 20 | 8 << 15 | width << 12 | (o & 31) << 7 | 0x23); break; }
            case 5: { static const uint32_t f3[6] = {0, 1, 4, 5, 6, 7};                        // branch 8 ahead
                      const uint32_t x = reg(), y = reg(), kind = f3[pick(6)];
                      code.push_back(x << 20 | y << 15 | kind << 12 | 8 << 7 | 0x63); break; }
            case 6: code.push_back(0x0080006F | reg() << 7); break;                       // jal 8 ahead
            case 8: case 9: {
                // a load or store whose address is computed just before it, so that it is known late
                if (pick(2)) code.push_back(R({1, reg(), reg(), pick(2) ? 4u : 0u, 9})),      // x9 = slow result
                             code.push_back(I({0x0C, 9, 7, 9, 0x13}));                      // x9 &= 0x3C
                else code.push_back(I({0x0C, reg(), 7, 9, 0x13}));
                code.push_back(R({0, 8, 9, 0, 9}));                                        // x9 += s0
                const uint32_t o = pick(4);
                if (pick(2)) {
                    const uint32_t src = reg(), width = pick(3);
                    code.push_back((o >> 5) << 25 | src << 20 | 9 << 15 | width << 12 | (o & 31) << 7 | 0x23);
                    // often follow with a load whose address (from s0) is ready at once
                    if (pick(2)) { static const uint32_t f3[5] = {0, 1, 2, 4, 5}; code.push_back(I({pick(16), 8, f3[pick(5)], reg(), 0x03})); }
                }
                else { static const uint32_t f3[5] = {0, 1, 2, 4, 5}; code.push_back(I({o, 9, f3[pick(5)], reg(), 0x03})); }
                break;
            }
            case 7: code.push_back(pick(20) ? I({(uint32_t)g(), reg(), 0, reg(), 0x13}) : 0x0000000F); break;   // fence
        }
    }
    code.push_back(I({0, 0, 0, 0, 0x13}));               // landing pad for a final branch
    code.push_back(I({93, 0, 0, 17, 0x13}));             // li a7, 93
    code.push_back(0x73);                              // ecall
    return code;
}

int main() {
    std::mt19937 g(1);
    Config def, plain, tiny;
    plain.predictor.enabled = false;
    tiny.dcache = tiny.icache = {4, 1, 1, 2, 1};
    tiny.predictor = {true, 4, 2, 2};
    Config buffered = tiny, modern;
    buffered.write_buffer = 1;
    modern.write_buffer = 8;
    modern.write_allocate = modern.shared_l2 = true;
    const Config configs[] = {def, plain, tiny, buffered, modern};
    const int programs = 1000;
    for (int n = 0; n < programs; n++) {
        const auto code = make(g);
        for (const Config& cfg : configs) {
            Cpu ref;
            Pipeline pipe(cfg);
            for (size_t k = 0; k < code.size(); k++) {
                ref.mem.store(0x10000 + 4 * k, 4, code[k]);
                pipe.mem.store(0x10000 + 4 * k, 4, code[k]);
            }
            ref.reset(0x10000);
            bool ok = true;
            pipe.on_commit = [&](const Commit& c) {
                if (c.pc != ref.pc) ok = false;
                ref.step();
                if (c.rd && c.value != ref.reg(c.rd)) ok = false;
            };
            pipe.run(0x10000);
            for (uint32_t a = 0x40000; a < 0x40200; a += 4) ok = ok && ref.mem.load(a, 4) == pipe.mem.load(a, 4);
            uint64_t sum = 0;
            for (uint64_t v : pipe.st.breakdown) sum += v;
            if (!ok || !ref.exited || sum != pipe.st.cycles || pipe.st.instructions != ref.instructions) {
                std::printf("FAIL random program %d\n", n);
                return 1;
            }
        }
    }
    std::printf("random programs: %d passed on the pipeline in 5 configurations\n", programs);

    Config narrow, wide, cramped = tiny;
    wide.width = 4; wide.mem_ports = 2; wide.write_buffer = 8; wide.write_allocate = true;
    cramped.width = 2; cramped.rob_size = 4; cramped.rs_size = 2; cramped.mshrs = 1; cramped.write_buffer = 1;
    Config waits = wide, spec = wide, spec_narrow = cramped;
    waits.loads = LoadPolicy::Wait;
    spec.loads = spec_narrow.loads = LoadPolicy::Speculate;
    const Config cores[] = {narrow, wide, cramped, waits, spec, spec_narrow};
    uint64_t forwarded = 0, redone = 0;
    std::mt19937 h(2);
    for (int n = 0; n < programs; n++) {
        const auto code = make(h);
        for (const Config& cfg : cores) {
            Cpu ref;
            OutOfOrder core(cfg);
            for (size_t k = 0; k < code.size(); k++) {
                ref.mem.store(0x10000 + 4 * k, 4, code[k]);
                core.mem.store(0x10000 + 4 * k, 4, code[k]);
            }
            ref.reset(0x10000);
            bool ok = true;
            core.on_commit = [&](const Commit& c) {
                if (c.pc != ref.pc) ok = false;
                ref.step();
                if (c.rd && c.value != ref.reg(c.rd)) ok = false;
            };
            core.run(0x10000, 1'000'000);
            forwarded += core.st.forwarded_loads;
            redone += core.st.violations;
            for (uint32_t a = 0x40000; a < 0x40200; a += 4) ok = ok && ref.mem.load(a, 4) == core.mem.load(a, 4);
            uint64_t sum = 0;
            for (uint64_t v : core.st.slots) sum += v;
            // the last cycle stops counting at the exit instruction
            const uint64_t all = core.st.cycles * cfg.width;
            if (!ok || !ref.exited || sum > all || sum + cfg.width <= all || core.st.instructions != ref.instructions) {
                std::printf("FAIL random program %d on the out-of-order core\n", n);
                return 1;
            }
        }
    }
    std::printf("random programs: %d passed on the out-of-order core in 6 configurations (%llu loads forwarded, %llu redone)\n",
                programs, (unsigned long long)forwarded, (unsigned long long)redone);
}
