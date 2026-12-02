/* lfg_cli.c - cross-check CLI for pso_lfg.h (the LFG save cipher).
 * Encrypts a fixed 0x194B0-byte buffer, checksums it, decrypts it back and
 * checksums the S-box. tools/lfgcross.py reproduces the numbers with
 * tools/lfg.py and compares. Not part of the game runtime.
 */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "pso_lfg.h"

static uint32_t fnv(const uint8_t* p, size_t n) {
    uint32_t h = 2166136261u;
    size_t i;
    for (i = 0; i < n; i++) { h ^= p[i]; h *= 16777619u; }
    return h;
}

#define N 0x194B0u
static uint8_t orig[N], buf[N];

int main(void) {
    uint8_t S[256], INV[256];
    PsoV2 v;
    uint32_t i;
    for (i = 0; i < N; i++) orig[i] = (uint8_t)(i * 7 + 3);
    /* the block's last u32 holds the tail key (PSO3_EncryptBlock stores it) */
    orig[N - 4] = 0x0F; orig[N - 3] = 0x1E; orig[N - 2] = 0x2D; orig[N - 1] = 0x3C;
    memcpy(buf, orig, N);
    pso_save_encrypt(buf, N, 0x12345678u, 0x9ABCDEF0u, 0x0F1E2D3Cu);
    printf("enc %u %u %u %u %u\n", (unsigned)fnv(buf, N),
           (unsigned)buf[0], (unsigned)buf[1], (unsigned)buf[2], (unsigned)buf[3]);
    pso_save_decrypt(buf, N, 0x12345678u, 0x9ABCDEF0u, 0x0F1E2D3Cu);
    printf("dec %u roundtrip %d\n", (unsigned)fnv(buf, N), memcmp(buf, orig, N) == 0 ? 1 : 0);
    pso_v2_init(&v, 0x9ABCDEF0u);
    pso_lfg_init(&v, S, INV);
    printf("sbox %u %u\n", (unsigned)fnv(S, 256), (unsigned)fnv(INV, 256));
    return 0;
}
