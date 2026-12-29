# flags: --perfect-icache --no-predictor --write-buffer 1
# expect: cycles=206 dcache=0 storebuf=197
    .section .text.start
    .globl _start
_start:
    sw x0, 0(sp)
    sw x0, -16(sp)
    li a0, 0
    li a7, 93
    ecall
