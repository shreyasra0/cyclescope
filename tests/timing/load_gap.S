# flags: --perfect-icache --perfect-dcache --no-predictor
# expect: cycles=10 loaduse=0
    .section .text.start
    .globl _start
_start:
    lw t0, 0(sp)
    addi t2, x0, 1
    add t1, t0, t0
    li a0, 0
    li a7, 93
    ecall
