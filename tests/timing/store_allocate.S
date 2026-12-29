# flags: --perfect-icache --no-predictor --write-allocate
# expect: cycles=109 dcache=100
    .section .text.start
    .globl _start
_start:
    sw x0, 0(sp)
    sw x0, 4(sp)
    li a0, 0
    li a7, 93
    ecall
