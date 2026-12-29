# flags: --perfect-icache --perfect-dcache --no-predictor
# expect: cycles=27 muldiv=19
    .section .text.start
    .globl _start
_start:
    div t0, sp, sp
    li a0, 0
    li a7, 93
    ecall
