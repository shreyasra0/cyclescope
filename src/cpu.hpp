#pragma once
// Single-cycle RV32IM: one instruction per step. It is the reference the timing models are
// checked against. RF is the register file from the pipeline lab (MIPS_pipeline.cpp).
#include <bitset>
#include <cstdint>
#include <functional>
#include <stdexcept>
#include <string>
#include <vector>
#include "alu.hpp"
#include "isa.hpp"
#include "memory.hpp"

class RF
{
    public:
        std::bitset<32> Reg_data;
        RF()
        {
            Registers.resize(32);
            Registers[0] = std::bitset<32>(0);
        }

        std::bitset<32> readRF(std::bitset<5> Reg_addr)
        {
            Reg_data = Registers[Reg_addr.to_ulong()];
            return Reg_data;
        }

        void writeRF(std::bitset<5> Reg_addr, std::bitset<32> Wrt_reg_data)
        {
            if (Reg_addr.to_ulong() != 0)   // register 0 stays zero
                Registers[Reg_addr.to_ulong()] = Wrt_reg_data;
        }

    private:
        std::vector<std::bitset<32>> Registers;
};

class Cpu {
public:
    Memory mem;
    uint32_t pc = 0;
    bool exited = false;
    int exit_code = 0;
    uint64_t instructions = 0;
    std::string output;          // everything the program wrote
    std::function<void(uint32_t, int, bool)> on_access;   // data accesses: address, size, write
    uint32_t access_pc = 0;                               // the instruction making that access

    void reset(uint32_t entry) {
        pc = entry;
        set(2, mem.size() - 16); // stack pointer
    }
    uint32_t reg(unsigned r) { return rf_.readRF(r).to_ulong(); }

    void step() {
        if (pc % 4) fail("misaligned instruction address");
        const Inst i = decode(mem.load(pc, 4));
        const uint32_t a = reg(i.rs1), b = reg(i.rs2), imm = (uint32_t)i.imm;
        uint32_t next = pc + 4;
        switch (i.op) {
            case Op::ILLEGAL: fail("illegal instruction"); break;
            case Op::LUI:   set(i.rd, imm); break;
            case Op::AUIPC: set(i.rd, pc + imm); break;
            case Op::JAL:   set(i.rd, pc + 4); next = pc + imm; break;
            case Op::JALR:  set(i.rd, pc + 4); next = (a + imm) & ~1u; break;
            case Op::BEQ: case Op::BNE: case Op::BLT: case Op::BGE: case Op::BLTU: case Op::BGEU:
                if (branch_taken(i.op, a, b)) next = pc + imm;
                break;
            case Op::LB:  set(i.rd, (uint32_t)sext(read(a + imm, 1), 8)); break;
            case Op::LH:  set(i.rd, (uint32_t)sext(read(a + imm, 2), 16)); break;
            case Op::LW:  set(i.rd, read(a + imm, 4)); break;
            case Op::LBU: set(i.rd, read(a + imm, 1)); break;
            case Op::LHU: set(i.rd, read(a + imm, 2)); break;
            case Op::SB:  write(a + imm, 1, b); break;
            case Op::SH:  write(a + imm, 2, b); break;
            case Op::SW:  write(a + imm, 4, b); break;
            case Op::ADDI: case Op::SLTI: case Op::SLTIU: case Op::XORI: case Op::ORI:
            case Op::ANDI: case Op::SLLI: case Op::SRLI: case Op::SRAI:
                set(i.rd, alu(i.op, a, imm)); break;
            case Op::FENCE: break;
            case Op::ECALL: syscall(); break;
            default: set(i.rd, alu(i.op, a, b)); break;   // register-register
        }
        pc = next;
        ++instructions;
    }

    void run(uint64_t limit = 1'000'000'000) {
        while (!exited) {
            if (instructions >= limit) fail("instruction limit reached");
            step();
        }
    }

private:
    RF rf_;
    void set(unsigned r, uint32_t v) { rf_.writeRF(r, v); }
    uint32_t read(uint32_t addr, int n) {
        const uint32_t v = mem.load(addr, n);
        access_pc = pc;
        if (on_access) on_access(addr, n, false);
        return v;
    }
    void write(uint32_t addr, int n, uint32_t v) {
        mem.store(addr, n, v);
        access_pc = pc;
        if (on_access) on_access(addr, n, true);
    }
    // the two system calls a test program needs, with Linux RISC-V numbers
    void syscall() {
        const uint32_t n = reg(17);
        if (n == 93) { exited = true; exit_code = (int)reg(10); }
        else if (n == 64) {
            for (uint32_t k = 0; k < reg(12); k++) output += (char)mem.load(reg(11) + k, 1);
            set(10, reg(12));
        }
        else fail("unknown system call");
    }
    [[noreturn]] void fail(const char* what) const {
        throw std::runtime_error(std::string(what) + " at pc " + std::to_string(pc));
    }
};
