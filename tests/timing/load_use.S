# flags: --perfect-icache --perfect-dcache --no-predictor
# expect: cycles=10 loaduse=1
    .section .text.start
    .globl _start
_start:
    lw t0, 0(sp)
    add t1, t0, t0
    li a0, 0
    li a7, 93
    ecall
