# flags: --perfect-icache --no-predictor --write-buffer 4
# expect: cycles=105 dcache=0 storebuf=96
    .section .text.start
    .globl _start
_start:
    sw x0, 0(sp)
    lw t0, 0(sp)
    li a0, 0
    li a7, 93
    ecall
