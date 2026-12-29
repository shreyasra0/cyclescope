#pragma once
// RV32IM decoder. Every model (single-cycle now, pipeline and out-of-order later) shares it.
#include <cstdint>

enum class Op {
    ILLEGAL,
    LUI, AUIPC, JAL, JALR,
    BEQ, BNE, BLT, BGE, BLTU, BGEU,
    LB, LH, LW, LBU, LHU, SB, SH, SW,
    ADDI, SLTI, SLTIU, XORI, ORI, ANDI, SLLI, SRLI, SRAI,
    ADD, SUB, SLL, SLT, SLTU, XOR, SRL, SRA, OR, AND,
    MUL, MULH, MULHSU, MULHU, DIV, DIVU, REM, REMU,
    FENCE, ECALL
};

struct Inst {
    Op op = Op::ILLEGAL;
    unsigned rd = 0, rs1 = 0, rs2 = 0;
    int32_t imm = 0;
};

// bits hi..lo of x
inline uint32_t field(uint32_t x, int hi, int lo) { return (x >> lo) & ((1u << (hi - lo + 1)) - 1); }
// treat the low `bits` bits of x as a signed number
inline int32_t sext(uint32_t x, int bits) { return (int32_t)(x << (32 - bits)) >> (32 - bits); }

inline Inst decode(uint32_t w) {
    Inst i;
    i.rd = field(w, 11, 7);
    i.rs1 = field(w, 19, 15);
    i.rs2 = field(w, 24, 20);
    const uint32_t f3 = field(w, 14, 12), f7 = field(w, 31, 25);
    // the five immediate layouts
    const int32_t imm_i = sext(field(w, 31, 20), 12);
    const int32_t imm_s = sext(field(w, 31, 25) << 5 | field(w, 11, 7), 12);
    const int32_t imm_b = sext(field(w, 31, 31) << 12 | field(w, 7, 7) << 11 |
                               field(w, 30, 25) << 5 | field(w, 11, 8) << 1, 13);
    const int32_t imm_u = (int32_t)(w & 0xFFFFF000);
    const int32_t imm_j = sext(field(w, 31, 31) << 20 | field(w, 19, 12) << 12 |
                               field(w, 20, 20) << 11 | field(w, 30, 21) << 1, 21);
    bool writes = true, reads1 = true, reads2 = false;
    switch (field(w, 6, 0)) {
        case 0x37: i.op = Op::LUI;   i.imm = imm_u; reads1 = false; break;
        case 0x17: i.op = Op::AUIPC; i.imm = imm_u; reads1 = false; break;
        case 0x6F: i.op = Op::JAL;   i.imm = imm_j; reads1 = false; break;
        case 0x67: if (f3 == 0) i.op = Op::JALR; i.imm = imm_i; break;
        case 0x63: {
            static const Op b[8] = {Op::BEQ, Op::BNE, Op::ILLEGAL, Op::ILLEGAL, Op::BLT, Op::BGE, Op::BLTU, Op::BGEU};
            i.op = b[f3]; i.imm = imm_b; writes = false; reads2 = true; break;
        }
        case 0x03: {
            static const Op l[8] = {Op::LB, Op::LH, Op::LW, Op::ILLEGAL, Op::LBU, Op::LHU, Op::ILLEGAL, Op::ILLEGAL};
            i.op = l[f3]; i.imm = imm_i; break;
        }
        case 0x23: {
            static const Op s[8] = {Op::SB, Op::SH, Op::SW, Op::ILLEGAL, Op::ILLEGAL, Op::ILLEGAL, Op::ILLEGAL, Op::ILLEGAL};
            i.op = s[f3]; i.imm = imm_s; writes = false; reads2 = true; break;
        }
        case 0x13: {
            static const Op a[8] = {Op::ADDI, Op::SLLI, Op::SLTI, Op::SLTIU, Op::XORI, Op::SRLI, Op::ORI, Op::ANDI};
            i.op = a[f3]; i.imm = imm_i;
            if (f3 == 1 || f3 == 5) {                  // shifts: the upper bits pick the kind
                i.imm = (int32_t)i.rs2;
                if (f3 == 5 && f7 == 0x20) i.op = Op::SRAI;
                else if (f7 != 0) i.op = Op::ILLEGAL;
            }
            break;
        }
        case 0x33: {
            static const Op base[8] = {Op::ADD, Op::SLL, Op::SLT, Op::SLTU, Op::XOR, Op::SRL, Op::OR, Op::AND};
            static const Op mext[8] = {Op::MUL, Op::MULH, Op::MULHSU, Op::MULHU, Op::DIV, Op::DIVU, Op::REM, Op::REMU};
            reads2 = true;
            if (f7 == 0) i.op = base[f3];
            else if (f7 == 1) i.op = mext[f3];
            else if (f7 == 0x20 && f3 == 0) i.op = Op::SUB;
            else if (f7 == 0x20 && f3 == 5) i.op = Op::SRA;
            break;
        }
        case 0x0F: i.op = Op::FENCE; writes = reads1 = false; break;   // includes fence.i
        case 0x73: if (w == 0x73) i.op = Op::ECALL; writes = reads1 = false; break;
    }
    // unused register fields read as x0, so later hazard checks need no special cases
    if (!writes) i.rd = 0;
    if (!reads1) i.rs1 = 0;
    if (!reads2) i.rs2 = 0;
    return i;
}
