#ifndef PSO_SNAPSHOT_PROFILE_H
#define PSO_SNAPSHOT_PROFILE_H

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "pso_build.h"

/* PSOSNAP2 keeps the RAM/host layout and adds a mandatory footer. Changing
 * canonical data recipes or serialized asset state requires a version bump.
 * Only revision zero is currently accepted by the DOL loader. */
#define PSO_SNAPSHOT_DATA_VERSION 4u
#define PSO_SNAPSHOT_MAGIC "PSOSNAP2"

static inline int pso_snapshot_profile_write(FILE* f, unsigned source) {
    uint32_t words[4] = {PSO_SNAPSHOT_DATA_VERSION, PSO_BUILD_PAL, source, 0};
    return fwrite("PSOPRF01", 1, 8, f) == 8 && fwrite(words, sizeof words, 1, f) == 1;
}

/* Preflight precedes all CPU/RAM/host mutation and restores the file position.
 * Legacy states remain available for PAL regression tests only. */
static inline int pso_snapshot_profile_check(FILE* f, unsigned source) {
    char magic[8], footer[8];
    uint32_t words[4];
    long pos = ftell(f);
    int ok = 0;
    if (pos < 0 || fseek(f, 0, SEEK_SET) != 0 || fread(magic, 1, 8, f) != 8)
        goto done;
    if (memcmp(magic, "PSOSNAP1", 8) == 0) {
        ok = source == PSO_BUILD_PAL;
        goto done;
    }
    if (memcmp(magic, PSO_SNAPSHOT_MAGIC, 8) != 0 || fseek(f, -24L, SEEK_END) != 0 ||
        fread(footer, 1, 8, f) != 8 || memcmp(footer, "PSOPRF01", 8) != 0 ||
        fread(words, sizeof words, 1, f) != 1) goto done;
    ok = words[0] == PSO_SNAPSHOT_DATA_VERSION && words[1] == PSO_BUILD_PAL &&
         words[2] == source && words[3] == 0;
done:
    if (pos >= 0 && fseek(f, pos, SEEK_SET) != 0) return 0;
    return ok;
}
#endif
