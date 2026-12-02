/* v2_cli.c - cross-check CLI for pso_v2.h (the V2 stream + battle seed).
 * Prints a deterministic dump; tools/v2cross.py reproduces it with
 * tools/psocrypt.py + tools/lfg.py and compares.
 * Not part of the game runtime.
 */
#include <stdio.h>
#include <stdint.h>
#include "pso_v2.h"

int main(void) {
    PsoV2 v;
    uint8_t buf[32];
    int i;
    pso_v2_init(&v, 0x12345678u);
    printf("next");
    for (i = 0; i < 16; i++) printf(" %u", (unsigned)pso_v2_next(&v));
    printf("\n");
    printf("seed %u %u\n",
           (unsigned)pso_v2_seed_from_time(0x0000000100000000ull),
           (unsigned)pso_v2_seed_from_time(0x40ull));
    pso_v2_init(&v, 0xDEADBEEFu);
    for (i = 0; i < 32; i++) buf[i] = (uint8_t)(i * 7 + 3);
    pso_v2_crypt_inplace(&v, buf, 32);
    printf("crypt");
    for (i = 0; i < 32; i++) printf(" %u", (unsigned)buf[i]);
    printf("\n");
    pso_v2_init(&v, 12345u);
    printf("rand01");
    for (i = 0; i < 8; i++) printf(" %.6f", pso_v2_rand01(&v));
    printf("\n");
    return 0;
}
