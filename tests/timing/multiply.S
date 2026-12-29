# flags: --perfect-icache --perfect-dcache --no-predictor
# expect: cycles=11 muldiv=2
    .section .text.start
    .globl _start
_start:
    mul t0, sp, sp
    add t1, t0, t0
    li a0, 0
    li a7, 93
    ecall
