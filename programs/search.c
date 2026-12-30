// Binary searches in a sorted 32 KiB array: the first few probes are shared by every search,
// the last ones are not.
#include "rt.h"
#define N 8192
static uint32_t v[N];
int main(void) {
    for (uint32_t i = 0; i < N; i++) v[i] = i * 3;
    uint32_t seed = 1, found = 0;
    for (int q = 0; q < 6000; q++) {
        seed = seed * 1103515245u + 12345u;
        const uint32_t key = (seed >> 8) % (3 * N);
        uint32_t lo = 0, hi = N;
        while (lo < hi) {
            const uint32_t mid = (lo + hi) / 2;
            if (v[mid] < key) lo = mid + 1; else hi = mid;
        }
        found += lo < N && v[lo] == key;
    }
    print_line("search found", found);
    return 0;
}
