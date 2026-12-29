# flags: --perfect-icache --perfect-dcache --no-predictor
# expect: cycles=10 useful=6 start=4
    .section .text.start
    .globl _start
_start:
    addi t0, x0, 1
    addi t1, t0, 1
    add t2, t1, t0
    li a0, 0
    li a7, 93
    ecall
