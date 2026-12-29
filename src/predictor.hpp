#pragma once
// TwoLevel is the local-history predictor from the branch lab (branchsimulator.cpp), split
// into predict and update. The branch target buffer and return address stack are new.
#include <array>
#include <cstdint>
#include <vector>

struct PredictorConfig { bool enabled = true; int m = 10, h = 6, w = 4; };

class TwoLevel {
    unsigned int w_size;
    std::vector<unsigned int> bht;
    std::vector<unsigned int> pht;
    unsigned int bht_index = 0;
    unsigned int pht_index = 0;
    void locate(unsigned int pc) {
        pc = pc / 4;
        bht_index = pc % bht.size();
        pht_index = pc % (pht.size() / w_size);
        pht_index = pht_index * w_size;
        pht_index = pht_index + bht[bht_index];
    }
public:
    TwoLevel(int m, int h, int w, unsigned int start = 2)
        : w_size(1u << w), bht(1u << h, 0), pht(1u << m, start) {}
    bool predict(unsigned int pc) {
        locate(pc);
        return pht[pht_index] >= 2;
    }
    void update(unsigned int pc, bool taken) {
        locate(pc);
        if (taken) {
            if (pht[pht_index] < 3) pht[pht_index] = pht[pht_index] + 1;
        } else {
            if (pht[pht_index] > 0) pht[pht_index] = pht[pht_index] - 1;
        }
        bht[bht_index] = (bht[bht_index] * 2 + taken) % w_size;
    }
};

enum class Control { Branch, Jump, Call, Return };

// Eight return addresses. Small enough to copy with each instruction, so that a wrong guess
// can be undone exactly.
struct ReturnStack {
    std::array<uint32_t, 8> entry{};
    unsigned top = 0, count = 0;
    void push(uint32_t a) { top = (top + 1) % 8; entry[top] = a; if (count < 8) ++count; }
    uint32_t pop() { const uint32_t a = entry[top]; top = (top + 7) % 8; --count; return a; }
};

class Frontend {
    struct Entry { bool valid = false; Control kind = Control::Branch; uint32_t pc = 0, target = 0; };
    PredictorConfig cfg_;
    TwoLevel dir_;
    std::vector<Entry> btb_ = std::vector<Entry>(64);
public:
    ReturnStack ras;
    explicit Frontend(const PredictorConfig& c) : cfg_(c), dir_(c.m, c.h, c.w) {}
    // where fetch goes after pc
    uint32_t next(uint32_t pc) {
        const Entry& e = btb_[(pc / 4) % btb_.size()];
        if (!cfg_.enabled || !e.valid || e.pc != pc) return pc + 4;
        switch (e.kind) {
            case Control::Branch: return dir_.predict(pc) ? e.target : pc + 4;
            case Control::Jump:   return e.target;
            case Control::Call:   ras.push(pc + 4); return e.target;
            case Control::Return: return ras.count ? ras.pop() : e.target;
        }
        return pc + 4;
    }
    void resolve(uint32_t pc, Control kind, bool taken, uint32_t target) {
        if (kind == Control::Branch) dir_.update(pc, taken);
        if (taken) btb_[(pc / 4) % btb_.size()] = {true, kind, pc, target};
    }
    // after a wrong guess: forget what wrong-path fetches did to the return stack
    void repair(const ReturnStack& before, uint32_t pc, Control kind) {
        ras = before;
        if (kind == Control::Call) ras.push(pc + 4);
        if (kind == Control::Return && ras.count) ras.pop();
    }
};
