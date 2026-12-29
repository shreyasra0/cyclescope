    .section .text.start
    .globl _start
_start:
    call main          # sp is already set by the simulator
    li a7, 93          # exit(main's return value)
    ecall
