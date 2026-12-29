// Stand-in for the official test environment. The official one needs privileged
// instructions; this one reports the result with an exit system call instead.
#ifndef RVSIM_RISCV_TEST_H
#define RVSIM_RISCV_TEST_H
#define TESTNUM gp
#define RVTEST_RV32U
#define RVTEST_RV64U
#define RVTEST_CODE_BEGIN .section .text.start; .globl _start; _start:
#define RVTEST_CODE_END
#define RVTEST_PASS li a0, 0; li a7, 93; ecall
#define RVTEST_FAIL mv a0, TESTNUM; li a7, 93; ecall
#define RVTEST_DATA_BEGIN .align 4;
#define RVTEST_DATA_END
#endif
