// Counting events by key, as in per-symbol statistics: a few keys get most of the traffic.
#include "rt.h"
#define SLOTS 4096
static uint32_t keys[SLOTS], counts[SLOTS];
int main(void) {
    uint32_t seed = 7;
    for (int e = 0; e < 40000; e++) {
        seed = seed * 1103515245u + 12345u;
        const uint32_t r = seed >> 8;
        const uint32_t key = 1 + ((r & 7) ? (r >> 3) % 128 : (r >> 3) % 2048);   // 7 in 8 are hot
        uint32_t at = (key * 2654435761u) >> 20;
        while (keys[at] && keys[at] != key) at = (at + 1) % SLOTS;
        keys[at] = key;
        counts[at]++;
    }
    uint32_t sum = 0;
    for (int i = 0; i < SLOTS; i++) sum += counts[i] * keys[i];
    print_line("hash checksum", sum);
    return 0;
}
