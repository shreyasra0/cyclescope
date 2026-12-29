# flags: --perfect-icache --no-predictor
# expect: cycles=109 dcache=100
    .section .text.start
    .globl _start
_start:
    lw t0, 0(sp)
    lw t1, 4(sp)
    li a0, 0
    li a7, 93
    ecall
