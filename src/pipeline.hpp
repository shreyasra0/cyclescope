#pragma once
// Five-stage pipeline for RV32IM. The stage structs, the state/newState update, forwarding and
// the load-use stall follow the pipeline lab (MIPS_pipeline.cpp). Branches resolve in EX.
// Every cycle is charged to exactly one cause and to one instruction address.
#include <array>
#include <deque>
#include <cstdint>
#include <functional>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include "alu.hpp"
#include "cache.hpp"
#include "cpu.hpp"
#include "isa.hpp"
#include "memory.hpp"
#include "predictor.hpp"

enum Cause { kUseful, kLoadUse, kBranch, kJump, kMulDiv, kICache, kDCache, kSystem, kFill, kStoreBuffer, kCauses };
inline const char* kCauseName[kCauses] = {"useful work", "load-use hazard", "branch mispredict",
    "jump/return redirect", "multiply/divide", "instruction cache", "data cache",
    "system call/fence", "start-up", "store buffer"};

// when may a load go ahead of an older store that has not committed?
enum class LoadPolicy { Strict,      // never
                        Wait,        // once every older store address is known
                        Speculate }; // at once, and redo it if it turns out to have been wrong

struct Config {
    CacheConfig icache, dcache;
    PredictorConfig predictor;
    int l2_penalty = 10, memory_penalty = 100;   // extra cycles beyond an L1 hit
    int mul_latency = 3, div_latency = 20;       // cycles spent in EX
    bool perfect_icache = false, perfect_dcache = false;
    // beyond the lab design; all off by default
    int write_buffer = 0;          // entries; 0 = every store waits for its own miss
    bool write_allocate = false;   // a write miss loads the line
    bool shared_l2 = false;        // instructions and data use one L2 (its size from dcache)
    // out-of-order core only
    int width = 1;                 // instructions fetched, issued, written back and committed per cycle
    int rob_size = 64, rs_size = 16;
    int mem_ports = 1, mshrs = 8;  // loads started per cycle, outstanding load misses
    int load_cycles = 2;           // a load that hits: address, then L1
    LoadPolicy loads = LoadPolicy::Strict;
};

struct Stats {
    uint64_t cycles = 0, instructions = 0;
    uint64_t branches = 0, branch_mispredicts = 0, jumps = 0, jump_mispredicts = 0;
    uint64_t data_accesses = 0, d_l1_misses = 0, d_l2_misses = 0;
    uint64_t fetches = 0, i_l1_misses = 0;
    uint64_t forwarded_loads = 0;   // loads served from the write buffer
    std::array<uint64_t, kCauses> breakdown{};
    std::unordered_map<uint32_t, std::array<uint64_t, kCauses>> by_pc;
};

// what an instruction did, reported as it retires
struct Commit { uint32_t pc; unsigned rd; uint32_t value; };

class Pipeline {
    struct Bubble { Cause why = kFill; uint32_t pc = 0; };   // why a stage is empty, and who to blame
    struct IDStruct  { bool nop = true; Bubble bubble; uint32_t pc = 0, word = 0, predicted = 0; bool fault = false; ReturnStack ras; };
    struct EXStruct  { bool nop = true; Bubble bubble; uint32_t pc = 0, predicted = 0; Inst in; uint32_t a = 0, b = 0; bool fault = false; ReturnStack ras; };
    struct MEMStruct { bool nop = true; Bubble bubble; uint32_t pc = 0; Inst in; uint32_t result = 0, store = 0; bool fault = false; };
    struct WBStruct  { bool nop = true; Bubble bubble; uint32_t pc = 0; Inst in; uint32_t value = 0; bool fault = false; };
    struct State { uint32_t pc = 0; IDStruct ID; EXStruct EX; MEMStruct MEM; WBStruct WB; };

    static bool is_load(Op o) { return o >= Op::LB && o <= Op::LHU; }
    static bool is_store(Op o) { return o >= Op::SB && o <= Op::SW; }
    static bool is_branch(Op o) { return o >= Op::BEQ && o <= Op::BGEU; }
    static int size_of(Op o) {
        return (o == Op::LB || o == Op::LBU || o == Op::SB) ? 1 : (o == Op::LH || o == Op::LHU || o == Op::SH) ? 2 : 4;
    }
    static Control kind_of(const Inst& i) {
        auto link = [](unsigned r) { return r == 1 || r == 5; };   // ra and t0, the ABI's link registers
        if (is_branch(i.op)) return Control::Branch;
        if (link(i.rd)) return Control::Call;
        if (i.op == Op::JALR && i.rd == 0 && link(i.rs1)) return Control::Return;
        return Control::Jump;
    }

public:
    Memory mem;
    bool exited = false;
    int exit_code = 0;
    std::string output;
    Stats st;
    std::function<void(const Commit&)> on_commit;   // used to compare with the reference

    explicit Pipeline(const Config& c = {})
        : cfg_(c), icache_(c.shared_l2 ? shared_config(c) : c.icache),
          dcache_(c.dcache, c.write_allocate, c.shared_l2 ? &icache_ : nullptr), front_(c.predictor) {}
    uint32_t reg(unsigned r) { return rf_.readRF(r).to_ulong(); }

    void run(uint32_t entry, uint64_t limit = 2'000'000'000) {
        state_ = State{};
        state_.pc = entry;
        state_.ID.bubble = state_.EX.bubble = state_.MEM.bubble = state_.WB.bubble = {kFill, entry};
        rf_.writeRF(2, mem.size() - 16);   // stack pointer
        while (!exited) {
            if (st.cycles >= limit) throw std::runtime_error("cycle limit reached");
            cycle();
        }
    }

private:
    // a store that has left the pipeline but not yet finished
    struct Pending { uint32_t addr; int size; bool missed; uint64_t done; };
    std::deque<Pending> buffer_;

    static CacheConfig shared_config(const Config& c) {
        CacheConfig i = c.icache;
        i.l2_ways = c.dcache.l2_ways;
        i.l2_kib = c.dcache.l2_kib;
        i.l2_policy = c.dcache.l2_policy;
        return i;
    }
    Config cfg_;
    Cache icache_, dcache_;
    Frontend front_;
    RF rf_;
    State state_;
    int fetch_wait_ = 0;
    bool fetch_paid_ = false;   // the miss for the current pc has been waited out

    void charge(Cause c, uint32_t pc, uint64_t n = 1) {
        st.breakdown[c] += n;
        st.by_pc[pc][c] += n;
    }
    // the whole pipeline waits n cycles; an instruction fetch already under way keeps going
    void freeze(Cause c, uint32_t pc, int n) {
        if (n <= 0) return;
        st.cycles += n;
        charge(c, pc, n);
        fetch_wait_ = fetch_wait_ > n ? fetch_wait_ - n : 0;
    }
    int penalty(Served s) const {
        return s == Served::L1 ? 0 : s == Served::L2 ? cfg_.l2_penalty : cfg_.memory_penalty;
    }
    int data_access(uint32_t addr, int size, bool write, uint32_t pc) {
        dcache_.pc = pc;
        const uint32_t block = cfg_.dcache.block;
        int cost = 0;
        // an access that crosses a line boundary touches both lines
        for (uint32_t line = addr / block; line <= (addr + size - 1) / block; line++) {
            const uint32_t a = line == addr / block ? addr : line * block;
            const Served s = write ? dcache_.write(a) : dcache_.read(a);
            ++st.data_accesses;
            if (s != Served::L1) ++st.d_l1_misses;
            if (s == Served::Memory) ++st.d_l2_misses;
            cost += penalty(s);
        }
        return cfg_.perfect_dcache ? 0 : cost;
    }
    void retire_stores() {
        while (!buffer_.empty() && buffer_.front().done <= st.cycles) buffer_.pop_front();
    }
    void wait_until(uint64_t when, Cause c, uint32_t pc) {
        if (when > st.cycles) freeze(c, pc, (int)(when - st.cycles));
        retire_stores();
    }
    // Stores drain one at a time, in order. The cache is updated when the store enters the
    // buffer; loads that depend on the line wait until the store is done.
    void store_access(uint32_t addr, int size, uint32_t pc) {
        if (cfg_.write_buffer == 0 || cfg_.perfect_dcache) {
            freeze(kDCache, pc, data_access(addr, size, true, pc));
            return;
        }
        retire_stores();
        if ((int)buffer_.size() >= cfg_.write_buffer) wait_until(buffer_.front().done, kStoreBuffer, pc);
        const int cost = data_access(addr, size, true, pc);
        const uint64_t start = buffer_.empty() ? st.cycles : buffer_.back().done;
        buffer_.push_back({addr, size, cost > 0, start + 1 + cost});
    }
    void load_access(uint32_t addr, int size, uint32_t pc) {
        retire_stores();
        const uint32_t block = cfg_.dcache.block;
        uint64_t overlap = 0, filling = 0;
        for (auto p = buffer_.rbegin(); p != buffer_.rend(); ++p) {
            if (addr < p->addr + p->size && p->addr < addr + size) {
                // the newest store to these bytes holds all of them: forward, no cache access
                if (p->addr <= addr && addr + size <= p->addr + p->size) { ++st.forwarded_loads; return; }
                overlap = p->done;
                break;
            }
        }
        if (cfg_.write_allocate)
            for (const Pending& p : buffer_)
                if (p.missed && p.addr / block == addr / block) filling = p.done;   // line still on its way
        if (overlap) wait_until(overlap, kStoreBuffer, pc);
        if (filling) wait_until(filling, kDCache, pc);
        freeze(kDCache, pc, data_access(addr, size, false, pc));
    }
    void drain(uint32_t pc) {
        if (!buffer_.empty()) wait_until(buffer_.back().done, kStoreBuffer, pc);
    }
    void syscall() {
        const uint32_t n = reg(17);
        if (n == 93) { exited = true; exit_code = (int)reg(10); }
        else if (n == 64) {
            for (uint32_t k = 0; k < reg(12); k++) output += (char)mem.load(reg(11) + k, 1);
            rf_.writeRF(10, reg(12));
        }
        else throw std::runtime_error("unknown system call");
    }

    void cycle() {
        ++st.cycles;
        const State& s = state_;
        State next = s;
        bool stall = false, redirect = false;
        uint32_t correct_pc = 0;
        Cause redirect_cause = kBranch;

        /* --------------------- WB stage --------------------- */
        if (!s.WB.nop) {
            if (s.WB.fault || s.WB.in.op == Op::ILLEGAL)
                throw std::runtime_error("illegal instruction or bad fetch address at pc " + std::to_string(s.WB.pc));
            const Op op = s.WB.in.op;
            unsigned rd = s.WB.in.rd;
            if (rd) rf_.writeRF(rd, s.WB.value);
            ++st.instructions;
            charge(kUseful, s.WB.pc);
            if (op == Op::ECALL || op == Op::FENCE) drain(s.WB.pc);   // earlier stores finish first
            if (op == Op::ECALL) { syscall(); rd = 10; }
            if (on_commit) on_commit({s.WB.pc, rd, reg(rd)});
            // ECALL and FENCE are serializing: throw away younger instructions and refetch
            if (op == Op::ECALL || op == Op::FENCE) {
                const Bubble b{kSystem, s.WB.pc};
                next = State{};
                next.pc = s.WB.pc + 4;
                next.ID.bubble = next.EX.bubble = next.MEM.bubble = next.WB.bubble = b;
                fetch_wait_ = 0;
                fetch_paid_ = false;
                state_ = next;
                return;
            }
        } else {
            charge(s.WB.bubble.why, s.WB.bubble.pc);
        }

        /* --------------------- MEM stage --------------------- */
        next.WB.nop = s.MEM.nop;
        next.WB.bubble = s.MEM.bubble;
        if (!s.MEM.nop) {
            uint32_t value = s.MEM.result;
            const Op op = s.MEM.in.op;
            if (!s.MEM.fault && (is_load(op) || is_store(op))) {
                const uint32_t addr = s.MEM.result;
                const int n = size_of(op);
                if (is_store(op)) mem.store(addr, n, s.MEM.store);
                else {
                    value = mem.load(addr, n);
                    if (op == Op::LB) value = (uint32_t)sext(value, 8);
                    if (op == Op::LH) value = (uint32_t)sext(value, 16);
                }
                if (is_store(op)) store_access(addr, n, s.MEM.pc);
                else load_access(addr, n, s.MEM.pc);
            }
            next.WB.pc = s.MEM.pc;
            next.WB.in = s.MEM.in;
            next.WB.value = value;
            next.WB.fault = s.MEM.fault;
        }

        /* --------------------- EX stage --------------------- */
        next.MEM.nop = s.EX.nop;
        next.MEM.bubble = s.EX.bubble;
        if (!s.EX.nop) {
            const Inst& in = s.EX.in;
            // forwarding: the younger result (in MEM) wins over the older one (in WB)
            auto forward = [&](unsigned r, uint32_t v) {
                if (r == 0) return v;
                if (!s.MEM.nop && s.MEM.in.rd == r && !is_load(s.MEM.in.op)) return s.MEM.result;
                if (!s.WB.nop && s.WB.in.rd == r) return s.WB.value;
                return v;
            };
            const uint32_t a = forward(in.rs1, s.EX.a), b = forward(in.rs2, s.EX.b), imm = (uint32_t)in.imm;
            uint32_t result = 0, target = s.EX.pc + 4;
            switch (in.op) {
                case Op::LUI:   result = imm; break;
                case Op::AUIPC: result = s.EX.pc + imm; break;
                case Op::JAL:   result = s.EX.pc + 4; target = s.EX.pc + imm; break;
                case Op::JALR:  result = s.EX.pc + 4; target = (a + imm) & ~1u; break;
                case Op::BEQ: case Op::BNE: case Op::BLT: case Op::BGE: case Op::BLTU: case Op::BGEU:
                    if (branch_taken(in.op, a, b)) target = s.EX.pc + imm;
                    break;
                case Op::LB: case Op::LH: case Op::LW: case Op::LBU: case Op::LHU:
                case Op::SB: case Op::SH: case Op::SW:
                    result = a + imm; break;
                case Op::ADDI: case Op::SLTI: case Op::SLTIU: case Op::XORI: case Op::ORI:
                case Op::ANDI: case Op::SLLI: case Op::SRLI: case Op::SRAI:
                    result = alu(in.op, a, imm); break;
                default: result = alu(in.op, a, b); break;
            }
            if (in.op >= Op::MUL && in.op <= Op::REMU)
                freeze(kMulDiv, s.EX.pc, (in.op <= Op::MULHU ? cfg_.mul_latency : cfg_.div_latency) - 1);

            const bool control = is_branch(in.op) || in.op == Op::JAL || in.op == Op::JALR;
            if (control) {
                const Control kind = kind_of(in);
                const bool taken = !is_branch(in.op) || target != s.EX.pc + 4;
                front_.resolve(s.EX.pc, kind, taken, target);
                const bool wrong = target != s.EX.predicted;
                if (is_branch(in.op)) { ++st.branches; st.branch_mispredicts += wrong; }
                else { ++st.jumps; st.jump_mispredicts += wrong; }
                if (wrong) {
                    redirect_cause = is_branch(in.op) ? kBranch : kJump;
                    front_.repair(s.EX.ras, s.EX.pc, kind);
                }
            }
            if (target != s.EX.predicted && !s.EX.fault) { redirect = true; correct_pc = target; }

            next.MEM.pc = s.EX.pc;
            next.MEM.in = in;
            next.MEM.result = result;
            next.MEM.store = b;
            next.MEM.fault = s.EX.fault;
        }

        /* --------------------- ID stage --------------------- */
        next.EX.nop = true;
        next.EX.bubble = redirect ? Bubble{redirect_cause, s.EX.pc} : s.ID.bubble;
        if (!s.ID.nop && !redirect) {
            const Inst in = s.ID.fault ? Inst{} : decode(s.ID.word);
            // a loaded value is not available to the very next instruction
            if (!s.EX.nop && is_load(s.EX.in.op) && s.EX.in.rd != 0 && (s.EX.in.rd == in.rs1 || s.EX.in.rd == in.rs2)) {
                stall = true;
                next.EX.bubble = {kLoadUse, s.ID.pc};
            } else {
                next.EX.nop = false;
                next.EX.pc = s.ID.pc;
                next.EX.predicted = s.ID.predicted;
                next.EX.in = in;
                next.EX.a = reg(in.rs1);
                next.EX.b = reg(in.rs2);
                next.EX.fault = s.ID.fault;
                next.EX.ras = s.ID.ras;
            }
        }

        /* --------------------- IF stage --------------------- */
        if (redirect) {
            next.pc = correct_pc;
            next.ID.nop = true;
            next.ID.bubble = {redirect_cause, s.EX.pc};
            fetch_wait_ = 0;
            fetch_paid_ = false;
        } else if (stall) {
            if (fetch_wait_ > 0) --fetch_wait_;
        } else {
            next.ID.nop = true;
            if (fetch_wait_ > 0) {
                --fetch_wait_;
                next.ID.bubble = {kICache, s.pc};
            } else {
                // wrong-path fetches may go anywhere, so a bad address is only an error if it retires
                const bool fault = s.pc % 4 != 0 || s.pc > mem.size() - 4;
                int cost = 0;
                if (!fetch_paid_ && !fault) {
                    icache_.pc = s.pc;
                    const Served served = icache_.read(s.pc);
                    ++st.fetches;
                    if (served != Served::L1) ++st.i_l1_misses;
                    cost = cfg_.perfect_icache ? 0 : penalty(served);
                }
                if (cost > 0) {
                    fetch_wait_ = cost - 1;
                    fetch_paid_ = true;
                    next.ID.bubble = {kICache, s.pc};
                } else {
                    fetch_paid_ = false;
                    next.ID.nop = false;
                    next.ID.pc = s.pc;
                    next.ID.fault = fault;
                    next.ID.word = fault ? 0 : mem.load(s.pc, 4);
                    next.ID.ras = front_.ras;
                    next.ID.predicted = front_.next(s.pc);
                    next.pc = next.ID.predicted;
                }
            }
        }

        state_ = next;   // end of the cycle
    }
};
