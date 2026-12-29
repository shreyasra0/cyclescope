#include "rt.h"
#define N 4096
struct node { struct node* next; uint32_t value; };
static struct node nodes[N];
int main(void) {
    // link the nodes in a scattered order (1021 is odd, so every node is visited once)
    uint32_t at = 0;
    for (int i = 0; i < N; i++) {
        uint32_t to = (at + 1021) % N;
        nodes[at].next = i == N - 1 ? 0 : &nodes[to];
        nodes[at].value = (uint32_t)i;
        at = to;
    }
    uint32_t sum = 0;
    for (int pass = 0; pass < 20; pass++)
        for (struct node* p = &nodes[0]; p; p = p->next) sum = sum * 3 + p->value;
    print_line("list checksum", sum);
    return 0;
}
