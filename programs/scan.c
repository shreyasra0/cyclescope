// Synthetic: a 4 KiB table that is used constantly, interrupted by long one-off reads of
// other data. A good policy keeps the table through each interruption.
#include "rt.h"
#define HOT 1024
#define COLD 65536
#ifndef BURST
#define BURST 4096   // words read once between uses of the table
#endif
static uint32_t hot[HOT], cold[COLD];
int main(void) {
    for (int i = 0; i < HOT; i++) hot[i] = (uint32_t)i;
    for (int i = 0; i < COLD; i++) cold[i] = (uint32_t)i * 7;
    uint32_t sum = 0, at = 0;
    for (int round = 0; round < 64; round++) {
        for (int pass = 0; pass < 4; pass++)
            for (int i = 0; i < HOT; i++) sum += hot[i];
        for (int i = 0; i < BURST; i++) { sum ^= cold[at]; at = (at + 1) % COLD; }
    }
    print_line("scan checksum", sum);
    return 0;
}
