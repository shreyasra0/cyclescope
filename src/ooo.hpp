#pragma once
// Out-of-order core: Tomasulo's algorithm with a reorder buffer, in four steps per instruction
// (issue, execute, write result, commit). Registers are renamed to reorder buffer entries.
// Branches predict at fetch and recover as soon as they execute: younger instructions are
// discarded and older ones carry on. The loads and stores in the reorder buffer form the
// load-store queue: stores forward to younger loads and write memory only at commit, and a
// load may be allowed to run before older store addresses are known (LoadPolicy).
#include <algorithm>
#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>
#include "alu.hpp"
#include "cache.hpp"
#include "isa.hpp"
#include "memory.hpp"
#include "ring.hpp"
#include "pipeline.hpp"   // Config, Commit, and the lab register file through cpu.hpp
#include "predictor.hpp"

enum OooCause { oUseful, oBranch, oJump, oICache, oExecute, oMulDiv, oLoad, oDCache, oStoreBuf,
                oSystem, oStart, oViolation, oCauses };
inline const char* kOooName[oCauses] = {"useful work", "branch mispredict", "jump/return redirect",
    "instruction cache", "waiting on execution", "multiply/divide", "load latency (hit)",
    "data cache miss", "store buffer", "system call/fence", "start-up", "memory order redo"};

struct OooStats {
    uint64_t cycles = 0, instructions = 0;
    int width = 1;
    uint64_t branches = 0, branch_mispredicts = 0, jumps = 0, jump_mispredicts = 0;
    uint64_t loads = 0, load_misses = 0, forwarded_loads = 0, squashed = 0;
    uint64_t violations = 0;                         // speculative loads that had to be redone
    uint64_t rob_full = 0, rs_full = 0;              // cycles issue was blocked by each
    std::array<uint64_t, oCauses> slots{};           // cycles * width commit slots in total
    std::unordered_map<uint32_t, std::array<uint64_t, oCauses>> by_pc;
};

// when one instruction passed each step, for tests and tracing
struct Times { uint32_t pc; uint64_t issue, execute, write, commit; };

class OutOfOrder {
    static constexpr uint64_t kNone = ~0ull;
    struct Source { uint64_t tag = kNone; uint32_t value = 0; uint64_t ready_at = 0; };
    struct Entry {
        uint64_t seq = 0;
        uint32_t pc = 0, predicted = 0;
        Inst in;
        ReturnStack ras;
        Source a, b;
        bool fault = false, started = false, written = false, missed = false, address_known = false;
        uint64_t issued = 0, execute_at = 0, finish = 0, written_at = 0, address_at = 0;
        uint64_t source = kNone;            // load: the store in the queue it took its value from
        uint32_t value = 0, address = 0, store = 0;
        uint64_t store_ready = kNone;       // store without a buffer: when its access ends
        OooCause gap = oExecute;            // why the buffer was empty before this one
    };
    struct Fetched { uint32_t pc, word, predicted; bool fault; ReturnStack ras; uint64_t ready; };
    struct Pending { uint32_t addr; int size; bool missed; uint64_t done; };

    static bool is_load(Op o) { return o >= Op::LB && o <= Op::LHU; }
    static bool is_store(Op o) { return o >= Op::SB && o <= Op::SW; }
    static bool is_branch(Op o) { return o >= Op::BEQ && o <= Op::BGEU; }
    static bool is_muldiv(Op o) { return o >= Op::MUL && o <= Op::REMU; }
    static bool serializes(Op o) { return o == Op::ECALL || o == Op::FENCE; }
    static int size_of(Op o) {
        return (o == Op::LB || o == Op::LBU || o == Op::SB) ? 1 : (o == Op::LH || o == Op::LHU || o == Op::SH) ? 2 : 4;
    }
    static Control kind_of(const Inst& i) {
        auto link = [](unsigned r) { return r == 1 || r == 5; };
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
    OooStats st;
    std::function<void(const Commit&)> on_commit;
    std::function<void(const Times&)> on_times;

    explicit OutOfOrder(const Config& c = {})
        : cfg_(c), icache_(c.icache), dcache_(c.dcache, c.write_allocate, c.shared_l2 ? &icache_ : nullptr),
          front_(c.predictor), rob_(std::max(c.rob_size, 1)) {
        if (c.shared_l2) {   // the shared L2 takes the data cache's L2 size
            CacheConfig i = c.icache;
            i.l2_ways = c.dcache.l2_ways; i.l2_kib = c.dcache.l2_kib; i.l2_policy = c.dcache.l2_policy;
            icache_ = Cache(i);
            dcache_.share_l2(icache_);
        }
        st.width = c.width;
    }
    uint32_t reg(unsigned r) { return rf_.readRF(r).to_ulong(); }
    void set_reg(unsigned r, uint32_t v) { rf_.writeRF(r, v); }

    void run(uint32_t entry, uint64_t limit = 2'000'000'000) {
        pc_ = entry;
        last_pc_ = entry;
        rf_.writeRF(2, mem.size() - 16);
        map_.fill(kNone);
        while (!exited) {
            if (st.cycles >= limit) throw std::runtime_error("cycle limit reached");
            now_ = ++st.cycles;
            retire_stores();
            commit();
            if (exited) break;
            write_results();
            execute();
            issue();
            fetch();
        }
    }

private:
    Config cfg_;
    Cache icache_, dcache_;
    Frontend front_;
    RF rf_;
    Ring<Entry> rob_;                             // oldest at the front; seq numbers are consecutive
    std::array<uint64_t, 32> map_{};              // register -> seq of its newest writer
    // Work lists, so that a cycle does not have to search the whole buffer. All hold seq
    // numbers, oldest first.
    std::vector<uint64_t> pending_;               // issued, not yet started (cleared out lazily)
    std::vector<uint64_t> executing_;             // started, result not yet written
    std::deque<uint64_t> stores_, barriers_;      // stores and ecall/fence now in the buffer
    int waiting_ = 0;                             // entries holding a reservation station
    std::deque<Fetched> queue_;                   // fetched, not yet issued
    std::deque<Pending> buffer_;                  // committed stores on their way to memory
    std::unordered_map<uint32_t, uint64_t> filling_;   // line -> when its load miss completes
    std::deque<uint64_t> misses_;                 // finish times of outstanding load misses
    uint64_t now_ = 0, next_seq_ = 0, divider_free_ = 0, divider_seq_ = 0, redirected_at_ = 0, stored_at_ = 0;
    uint32_t pc_ = 0, last_pc_ = 0;
    int fetch_wait_ = 0;
    bool fetch_paid_ = false;
    OooCause front_why_ = oStart;                 // why the front end has nothing ready

    Entry* find(uint64_t seq) {
        if (rob_.empty() || seq < rob_.front().seq || seq > rob_.back().seq) return nullptr;
        return &rob_[seq - rob_.front().seq];
    }
    int penalty(Served s) const {
        return s == Served::L1 ? 0 : s == Served::L2 ? cfg_.l2_penalty : cfg_.memory_penalty;
    }
    int access(uint32_t addr, int size, bool write, uint32_t pc) {
        dcache_.pc = pc;
        const uint32_t block = cfg_.dcache.block;
        int cost = 0;
        for (uint32_t line = addr / block; line <= (addr + size - 1) / block; line++) {
            const uint32_t a = line == addr / block ? addr : line * block;
            cost += penalty(write ? dcache_.write(a) : dcache_.read(a));
        }
        return cfg_.perfect_dcache ? 0 : cost;
    }
    void retire_stores() {
        while (!buffer_.empty() && buffer_.front().done <= now_) buffer_.pop_front();
        std::erase_if(misses_, [&](uint64_t t) { return t <= now_; });
    }

    /* ------------------------------ commit ------------------------------ */
    // Why the oldest instruction cannot commit this cycle.
    OooCause why_waiting(const Entry& h) const {
        if (is_load(h.in.op)) return h.missed ? oDCache : oLoad;
        if (is_muldiv(h.in.op)) return oMulDiv;
        if (serializes(h.in.op)) return buffer_.empty() ? oSystem : oStoreBuf;
        if (is_store(h.in.op) && h.written) return cfg_.write_buffer ? oStoreBuf : oDCache;
        return h.gap;
    }
    void count(OooCause c, uint32_t pc, int n) {
        st.slots[c] += n;
        st.by_pc[pc][c] += n;
    }
    void commit() {
        int used = 0;
        while (used < cfg_.width && !rob_.empty()) {
            Entry& h = rob_.front();
            if (!h.written || h.written_at >= now_) break;
            if (h.fault || h.in.op == Op::ILLEGAL)
                throw std::runtime_error("illegal instruction, bad address or bad fetch at pc " + std::to_string(h.pc));
            const Op op = h.in.op;
            if (serializes(op) && !buffer_.empty()) break;      // earlier stores finish first
            if (is_store(op)) {
                const int n = size_of(op);
                if (cfg_.write_buffer && !cfg_.perfect_dcache) {
                    if ((int)buffer_.size() >= cfg_.write_buffer) break;
                    const int cost = access(h.address, n, true, h.pc);
                    const uint64_t start = buffer_.empty() ? now_ : buffer_.back().done;
                    buffer_.push_back({h.address, n, cost > 0, start + 1 + cost});
                } else {
                    if (h.store_ready == kNone) h.store_ready = now_ + access(h.address, n, true, h.pc);
                    if (now_ < h.store_ready) break;
                }
                mem.store(h.address, n, h.store);
                stored_at_ = now_;
            }
            unsigned rd = h.in.rd;
            if (rd) rf_.writeRF(rd, h.value);
            if (rd && map_[rd] == h.seq) map_[rd] = kNone;
            if (op == Op::ECALL) { syscall(); rd = 10; }
            ++st.instructions;
            ++used;
            count(oUseful, h.pc, 1);
            last_pc_ = h.pc;
            if (on_times) on_times({h.pc, h.issued, h.execute_at, h.written_at, now_});
            if (on_commit) on_commit({h.pc, rd, reg(rd)});
            if (serializes(op)) {
                const uint32_t next = h.pc + 4;
                st.squashed += rob_.size() - 1;
                rob_.clear();
                map_.fill(kNone);
                pending_.clear(); executing_.clear(); stores_.clear(); barriers_.clear();
                waiting_ = 0;
                redirect(next, oSystem);
                break;
            }
            if (is_store(op)) stores_.pop_front();
            rob_.pop_front();
            if (exited) return;
        }
        if (used == cfg_.width) return;
        // unused commit slots are charged to whatever is holding up the oldest instruction
        const int lost = cfg_.width - used;
        if (rob_.empty()) count(front_why_, last_pc_, lost);
        else {
            const Entry& h = rob_.front();
            count(why_waiting(h), h.pc, lost);
        }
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

    /* --------------------------- write result --------------------------- */
    // Finished results go out on the common data bus, oldest first, `width` per cycle.
    void write_results() {
        int bus = cfg_.width;
        size_t kept = 0;
        for (size_t i = 0; i < executing_.size(); i++) {
            const uint64_t seq = executing_[i];
            Entry& e = *find(seq);
            if (bus == 0 || e.finish >= now_) { executing_[kept++] = seq; continue; }
            e.written = true;
            e.written_at = now_;
            --bus;
            --waiting_;
            // only instructions that have not started can still be waiting for a value
            for (uint64_t other : pending_) {
                Entry& w = *find(other);
                for (Source* s : {&w.a, &w.b})
                    if (s->tag == seq) { s->tag = kNone; s->value = e.value; s->ready_at = now_ + 1; }
            }
        }
        executing_.resize(kept);
    }
    void start(Entry& e, uint64_t finish) {
        e.started = true;
        e.execute_at = now_;
        e.finish = finish;
        executing_.insert(std::upper_bound(executing_.begin(), executing_.end(), e.seq), e.seq);
    }

    /* ------------------------------ execute ----------------------------- */
    bool ready(const Source& s) const { return s.tag == kNone && s.ready_at <= now_; }
    void execute() {
        int alus = cfg_.width, ports = cfg_.mem_ports;
        std::erase_if(pending_, [&](uint64_t seq) { return find(seq)->started; });
        // a squash in the middle of the loop removes younger seqs from the end of the list
        for (size_t i = 0; i < pending_.size(); i++) {
            const size_t k = pending_[i] - rob_.front().seq;
            Entry& e = rob_[k];
            const Op op = e.in.op;
            const bool had_store = !stores_.empty() && stores_.front() < e.seq;
            const bool had_barrier = !barriers_.empty() && barriers_.front() < e.seq;
            if (e.issued >= now_) continue;
            if (is_store(op)) {
                // the address and the data are separate: the address is often known first
                if (!e.address_known) {
                    if (!ready(e.a) || alus == 0) continue;
                    --alus;
                    e.address = e.a.value + (uint32_t)e.in.imm;
                    e.address_known = true;
                    e.address_at = now_;
                    e.fault = e.fault || e.address > mem.size() - size_of(op);
                    squash_wrong_loads(k);   // removes only younger entries
                }
                if (!ready(e.b)) continue;
                e.store = e.b.value;
                start(e, now_);
                continue;
            }
            if (!ready(e.a) || !ready(e.b)) continue;
            const uint32_t a = e.a.value, b = e.b.value, imm = (uint32_t)e.in.imm;
            uint32_t target = e.pc + 4;
            int latency = 1;
            if (is_load(op)) {
                if (had_barrier || ports == 0) continue;
                if (cfg_.loads == LoadPolicy::Strict && (had_store || stored_at_ == now_)) continue;
                if (!start_load(e, a + imm, latency)) continue;
                --ports;
            } else if (is_muldiv(op)) {
                const bool divide = op >= Op::DIV;
                if (alus == 0 || (divide && divider_free_ > now_)) continue;
                --alus;
                latency = divide ? cfg_.div_latency : cfg_.mul_latency;
                if (divide) { divider_free_ = now_ + latency; divider_seq_ = e.seq; }   // not pipelined
                e.value = alu(op, a, b);
            } else {
                if (alus == 0) continue;
                --alus;
                switch (op) {
                    case Op::LUI:   e.value = imm; break;
                    case Op::AUIPC: e.value = e.pc + imm; break;
                    case Op::JAL:   e.value = e.pc + 4; target = e.pc + imm; break;
                    case Op::JALR:  e.value = e.pc + 4; target = (a + imm) & ~1u; break;
                    case Op::BEQ: case Op::BNE: case Op::BLT: case Op::BGE: case Op::BLTU: case Op::BGEU:
                        if (branch_taken(op, a, b)) target = e.pc + imm;
                        break;
                    case Op::ADDI: case Op::SLTI: case Op::SLTIU: case Op::XORI: case Op::ORI:
                    case Op::ANDI: case Op::SLLI: case Op::SRLI: case Op::SRAI:
                        e.value = alu(op, a, imm); break;
                    default: e.value = alu(op, a, b); break;
                }
            }
            start(e, now_ + latency - 1);
            if (is_branch(op) || op == Op::JAL || op == Op::JALR) {
                if (resolve(e, target)) return;     // younger entries are gone
            } else if (target != e.predicted && !serializes(op) && !e.fault) {
                recover(e.seq, target, oBranch);    // a stale target buffer entry on a non-branch
                return;
            }
        }
    }
    // Returns false if the load cannot start yet.
    bool start_load(Entry& e, uint32_t addr, int& latency) {
        const int n = size_of(e.in.op);
        e.address = addr;
        if (addr > mem.size() - n) { e.fault = true; return true; }   // only an error if it commits

        // 1. the older stores still in the queue, youngest first
        for (size_t j = stores_.size(); j-- > 0;) {
            if (stores_[j] >= e.seq) continue;
            const Entry& s = *find(stores_[j]);
            // An address computed this cycle is not visible to the Wait policy yet. A speculating
            // load must still look at it, because the store has already checked for wrong loads.
            if (!s.address_known || (cfg_.loads != LoadPolicy::Speculate && s.address_at >= now_)) {
                if (cfg_.loads == LoadPolicy::Speculate) continue;     // guess that it is elsewhere
                return false;
            }
            const int m = size_of(s.in.op);
            if (addr >= s.address + m || s.address >= addr + n) continue;
            if (s.address > addr || addr + n > s.address + m) return false;   // partial: wait for commit
            if (!s.started || s.execute_at >= now_) return false;             // data not there yet
            e.source = s.seq;
            ++st.loads;
            ++st.forwarded_loads;
            latency = cfg_.load_cycles;
            e.value = extend(e.in.op, s.store >> (8 * (addr - s.address)));
            return true;
        }

        // 2. committed stores still on their way, then the cache
        uint64_t wait = 0;
        bool forwarded = false;
        for (auto p = buffer_.rbegin(); p != buffer_.rend(); ++p)
            if (addr < p->addr + p->size && p->addr < addr + n) {
                if (p->addr <= addr && addr + n <= p->addr + p->size) forwarded = true;
                else return false;                       // partial overlap: wait for the store
                break;
            }
        if (!forwarded) {
            const uint32_t line = addr / cfg_.dcache.block;
            if ((int)misses_.size() >= cfg_.mshrs) return false;   // no miss register free
            if (cfg_.write_allocate)
                for (const Pending& p : buffer_)
                    if (p.missed && p.addr / cfg_.dcache.block == line) wait = std::max(wait, p.done - now_);
            auto f = filling_.find(line);
            if (f != filling_.end() && f->second > now_) wait = std::max(wait, f->second - now_);
            const int cost = access(addr, n, false, e.pc);
            if (cost > 0) {
                filling_[line] = now_ + cost;
                misses_.push_back(now_ + cost);
                ++st.load_misses;
            }
            wait = std::max<uint64_t>(wait, cost);
        } else ++st.forwarded_loads;
        ++st.loads;
        e.missed = wait > 0;
        latency = cfg_.load_cycles + (int)wait;
        e.value = extend(e.in.op, mem.load(addr, n));
        return true;
    }
    // the loaded bytes, widened to a register
    static uint32_t extend(Op op, uint32_t v) {
        switch (op) {
            case Op::LB:  return (uint32_t)sext(v, 8);
            case Op::LH:  return (uint32_t)sext(v, 16);
            case Op::LBU: return v & 0xFF;
            case Op::LHU: return v & 0xFFFF;
            default:      return v;
        }
    }
    // A store's address is now known. A younger load of the same bytes that already ran, and did
    // not get them from this store or a later one, has the wrong value: redo from that load.
    void squash_wrong_loads(size_t k) {
        const Entry& s = rob_[k];
        for (size_t j = k + 1; j < rob_.size(); j++) {
            const Entry& l = rob_[j];
            if (!is_load(l.in.op) || !l.started) continue;
            if (l.address >= s.address + size_of(s.in.op) || s.address >= l.address + size_of(l.in.op)) continue;
            if (l.source != kNone && l.source > s.seq) continue;
            ++st.violations;
            front_.ras = l.ras;
            recover(l.seq - 1, l.pc, oViolation);
            return;
        }
    }
    // A branch or jump has its answer. Returns true if the guess was wrong.
    bool resolve(Entry& e, uint32_t target) {
        const Control kind = kind_of(e.in);
        const bool taken = !is_branch(e.in.op) || target != e.pc + 4;
        front_.resolve(e.pc, kind, taken, target);
        const bool wrong = target != e.predicted;
        if (is_branch(e.in.op)) { ++st.branches; st.branch_mispredicts += wrong; }
        else { ++st.jumps; st.jump_mispredicts += wrong; }
        if (!wrong) return false;
        front_.repair(e.ras, e.pc, kind);
        recover(e.seq, target, is_branch(e.in.op) ? oBranch : oJump);
        return true;
    }
    // Discard everything younger than entry `keep` and restart fetch at target.
    void recover(uint64_t keep, uint32_t target, OooCause why) {
        while (rob_.back().seq > keep) {
            if (!rob_.back().written) --waiting_;
            rob_.pop_back();
            ++st.squashed;
        }
        while (!pending_.empty() && pending_.back() > keep) pending_.pop_back();
        while (!executing_.empty() && executing_.back() > keep) executing_.pop_back();
        while (!stores_.empty() && stores_.back() > keep) stores_.pop_back();
        while (!barriers_.empty() && barriers_.back() > keep) barriers_.pop_back();
        next_seq_ = keep + 1;
        map_.fill(kNone);
        for (size_t k = 0; k < rob_.size(); k++)
            if (rob_[k].in.rd) map_[rob_[k].in.rd] = rob_[k].seq;
        if (divider_seq_ > keep) divider_free_ = 0;     // the divide in progress was squashed
        redirect(target, why);
    }
    void redirect(uint32_t target, OooCause why) {
        queue_.clear();
        pc_ = target;
        fetch_wait_ = 0;
        fetch_paid_ = false;
        front_why_ = why;
        redirected_at_ = now_;                          // fetch restarts next cycle
    }

    /* ------------------------------- issue ------------------------------ */
    Source read(unsigned r) {
        if (r == 0) return {};
        if (map_[r] == kNone) return {kNone, reg(r)};
        const Entry* p = find(map_[r]);
        if (p->written) return {kNone, p->value};
        return {p->seq, 0};
    }
    void issue() {
        for (int k = 0; k < cfg_.width && !queue_.empty() && queue_.front().ready <= now_; k++) {
            if ((int)rob_.size() >= cfg_.rob_size) { ++st.rob_full; break; }
            if (waiting_ >= cfg_.rs_size) { ++st.rs_full; break; }
            const Fetched f = queue_.front();
            queue_.pop_front();
            Entry e;
            e.seq = rob_.empty() ? next_seq_ : rob_.back().seq + 1;
            next_seq_ = e.seq + 1;
            e.pc = f.pc; e.predicted = f.predicted; e.ras = f.ras; e.fault = f.fault;
            e.in = f.fault ? Inst{} : decode(f.word);
            e.a = read(e.in.rs1);
            e.b = read(e.in.rs2);
            e.issued = now_;
            if (rob_.empty()) e.gap = front_why_;
            if (e.in.rd) map_[e.in.rd] = e.seq;
            rob_.push_back(e);
            pending_.push_back(e.seq);
            if (is_store(e.in.op)) stores_.push_back(e.seq);
            if (serializes(e.in.op)) barriers_.push_back(e.seq);
            ++waiting_;
        }
    }

    /* ------------------------------- fetch ------------------------------ */
    void fetch() {
        if (redirected_at_ == now_) return;
        if (fetch_wait_ > 0) { --fetch_wait_; return; }
        // fetch up to `width` instructions from one line, stopping after a predicted jump
        for (int k = 0; k < cfg_.width && (int)queue_.size() < 2 * cfg_.width; k++) {
            const bool fault = pc_ % 4 != 0 || pc_ > mem.size() - 4;
            if (k == 0 && !fetch_paid_ && !fault) {
                icache_.pc = pc_;
                const int cost = cfg_.perfect_icache ? 0 : penalty(icache_.read(pc_));
                if (cost > 0) {
                    fetch_wait_ = cost - 1;
                    fetch_paid_ = true;
                    if (front_why_ != oStart) front_why_ = oICache;
                    return;
                }
            }
            fetch_paid_ = false;
            const ReturnStack before = front_.ras;
            const uint32_t here = pc_, guess = front_.next(pc_);
            queue_.push_back({here, fault ? 0 : mem.load(here, 4), guess, fault, before, now_ + 2});
            pc_ = guess;
            if (guess != here + 4 || pc_ % cfg_.icache.block == 0) break;
        }
    }
};
