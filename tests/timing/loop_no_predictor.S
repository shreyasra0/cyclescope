# flags: --perfect-icache --perfect-dcache --no-predictor
# expect: branch=198
    .section .text.start
    .globl _start
_start:
    li t0, 100
1:
    addi t0, t0, -1
    bnez t0, 1b
    li a0, 0
    li a7, 93
    ecall
