// Minimal output for test programs. The same source also builds natively, so the output
// under the simulator can be compared with the output on a real machine.
#pragma once
#include <stddef.h>
#include <stdint.h>
#ifdef __riscv
static inline void rt_write(const char* s, size_t n) {
    register long a0 __asm__("a0") = 1;
    register const char* a1 __asm__("a1") = s;
    register size_t a2 __asm__("a2") = n;
    register long a7 __asm__("a7") = 64;
    __asm__ volatile("ecall" : "+r"(a0) : "r"(a1), "r"(a2), "r"(a7) : "memory");
}
#else
#include <stdio.h>
static inline void rt_write(const char* s, size_t n) { fwrite(s, 1, n, stdout); }
#endif
static inline void print_line(const char* label, uint32_t v) {
    char buf[64];
    int n = 0, d = 0;
    char digits[10];
    while (label[n] && n < 48) { buf[n] = label[n]; n++; }
    buf[n++] = ' ';
    do { digits[d++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (d) buf[n++] = digits[--d];
    buf[n++] = '\n';
    rt_write(buf, (size_t)n);
}
