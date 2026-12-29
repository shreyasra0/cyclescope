# flags: --perfect-icache --perfect-dcache --no-predictor
# expect: cycles=10 jump=2
    .section .text.start
    .globl _start
_start:
    jal x0, 1f
    addi t0, x0, 1
1:
    li a0, 0
    li a7, 93
    ecall
