// Synthetic: sweeps a 12 KiB array again and again. It is larger than an 8 KiB cache, so
// least-recently-used evicts each line just before it is needed again.
#include "rt.h"
#define N 3072
static uint32_t v[N];
int main(void) {
    for (int i = 0; i < N; i++) v[i] = (uint32_t)i;
    uint32_t sum = 0;
    for (int pass = 0; pass < 100; pass++)
        for (int i = 0; i < N; i++) sum = sum * 3 + v[i];
    print_line("thrash checksum", sum);
    return 0;
}
