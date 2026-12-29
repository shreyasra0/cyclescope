#include "rt.h"
#define N 64
static uint32_t a[N][N], b[N][N], c[N][N];
int main(void) {
    for (int i = 0; i < N; i++)
        for (int j = 0; j < N; j++) { a[i][j] = i + j; b[i][j] = i * 3 + j; }
    for (int i = 0; i < N; i++)
        for (int j = 0; j < N; j++) {
            uint32_t s = 0;
            for (int k = 0; k < N; k++) s += a[i][k] * b[k][j];
            c[i][j] = s;
        }
    uint32_t h = 0;
    for (int i = 0; i < N; i++) for (int j = 0; j < N; j++) h = h * 31 + c[i][j];
    print_line("matmul checksum", h);
    return 0;
}
