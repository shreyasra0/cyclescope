# flags: --perfect-icache --no-predictor
# expect: cycles=209 dcache=200
    .section .text.start
    .globl _start
_start:
    sw x0, 0(sp)
    sw x0, 4(sp)
    li a0, 0
    li a7, 93
    ecall
