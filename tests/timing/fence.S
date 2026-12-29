# flags: --perfect-icache --perfect-dcache --no-predictor
# expect: cycles=12 system=4
    .section .text.start
    .globl _start
_start:
    fence
    li a0, 0
    li a7, 93
    ecall
