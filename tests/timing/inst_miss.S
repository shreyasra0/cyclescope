# flags: --perfect-dcache --no-predictor
# expect: cycles=107 icache=100
    .section .text.start
    .globl _start
_start:
    li a0, 0
    li a7, 93
    ecall
