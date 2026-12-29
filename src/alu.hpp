#pragma once
// What instructions compute, kept apart from when they compute it, so that every timing
// model gets the same answers.
#include <cstdint>
#include "isa.hpp"

inline uint32_t alu(Op op, uint32_t a, uint32_t b) {
    const int32_t sa = (int32_t)a, sb = (int32_t)b;
    switch (op) {
        case Op::ADD: case Op::ADDI:   return a + b;
        case Op::SUB:                  return a - b;
        case Op::SLL: case Op::SLLI:   return a << (b & 31);
        case Op::SRL: case Op::SRLI:   return a >> (b & 31);
        case Op::SRA: case Op::SRAI:   return (uint32_t)(sa >> (b & 31));
        case Op::SLT: case Op::SLTI:   return sa < sb;
        case Op::SLTU: case Op::SLTIU: return a < b;
        case Op::XOR: case Op::XORI:   return a ^ b;
        case Op::OR:  case Op::ORI:    return a | b;
        case Op::AND: case Op::ANDI:   return a & b;
        case Op::MUL:    return a * b;
        case Op::MULH:   return (uint32_t)(((int64_t)sa * (int64_t)sb) >> 32);
        case Op::MULHSU: return (uint32_t)(((int64_t)sa * (int64_t)(uint64_t)b) >> 32);
        case Op::MULHU:  return (uint32_t)(((uint64_t)a * (uint64_t)b) >> 32);
        // RISC-V does not trap on divide by zero or overflow; it defines the results
        case Op::DIV:  return b == 0 ? ~0u : (a == 0x80000000u && b == ~0u) ? a : (uint32_t)(sa / sb);
        case Op::DIVU: return b == 0 ? ~0u : a / b;
        case Op::REM:  return b == 0 ? a : (a == 0x80000000u && b == ~0u) ? 0 : (uint32_t)(sa % sb);
        case Op::REMU: return b == 0 ? a : a % b;
        default: return 0;
    }
}

inline bool branch_taken(Op op, uint32_t a, uint32_t b) {
    switch (op) {
        case Op::BEQ:  return a == b;
        case Op::BNE:  return a != b;
        case Op::BLT:  return (int32_t)a < (int32_t)b;
        case Op::BGE:  return (int32_t)a >= (int32_t)b;
        case Op::BLTU: return a < b;
        case Op::BGEU: return a >= b;
        default: return false;
    }
}
