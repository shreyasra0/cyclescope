#include "rt.h"
#define N 20000
static uint32_t v[N];
static void quicksort(int lo, int hi) {
    if (lo >= hi) return;
    uint32_t p = v[(lo + hi) / 2];
    int i = lo, j = hi;
    while (i <= j) {
        while (v[i] < p) i++;
        while (v[j] > p) j--;
        if (i <= j) { uint32_t t = v[i]; v[i] = v[j]; v[j] = t; i++; j--; }
    }
    quicksort(lo, j);
    quicksort(i, hi);
}
int main(void) {
    uint32_t x = 12345;
    for (int i = 0; i < N; i++) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; v[i] = x % 1000000; }
    quicksort(0, N - 1);
    uint32_t h = 0;
    for (int i = 0; i < N; i++) {
        if (i && v[i - 1] > v[i]) return 1;
        h = h * 31 + v[i];
    }
    print_line("sort checksum", h);
    return 0;
}
