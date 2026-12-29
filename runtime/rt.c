// The compiler may emit calls to these even without a C library.
#include <stddef.h>
void* memset(void* d, int c, size_t n) { char* p = d; while (n--) *p++ = (char)c; return d; }
void* memcpy(void* d, const void* s, size_t n) { char* p = d; const char* q = s; while (n--) *p++ = *q++; return d; }
void* memmove(void* d, const void* s, size_t n) {
    char* p = d; const char* q = s;
    if (p < q) while (n--) *p++ = *q++;
    else while (n--) p[n] = q[n];
    return d;
}
