/* pso_build.c - build identification (see pso_build.h). */
#include "pso_build.h"

#include <string.h>

const char* pso_build_name(int build) {
    switch (build) {
        case PSO_BUILD_PAL: return "PAL (Europe)";
        case PSO_BUILD_NTSC: return "NTSC-U (USA)";
        case PSO_BUILD_JPN: return "NTSC-J (Japan)";
        default: return "unknown";
    }
}

const char* pso_build_exe(int build) {
    switch (build) {
        case PSO_BUILD_NTSC: return "pso_recomp_ntsc.exe";
        case PSO_BUILD_JPN: return "pso_recomp_jpn.exe";
        default: return "Caelum.exe";
    }
}

int pso_build_from_disc_id(const char* id) {
    if (!id || strlen(id) < 6 || strncmp(id, "GPS", 3) != 0 || strncmp(id + 4, "8P", 2) != 0) return PSO_BUILD_NONE;
    switch (id[3]) {
        case 'P': return PSO_BUILD_PAL;
        case 'E': return PSO_BUILD_NTSC;
        case 'J': return PSO_BUILD_JPN;
        default: return PSO_BUILD_NONE;
    }
}

static unsigned long long fnv1a64(const unsigned char* p, size_t n) {
    unsigned long long h = 0xcbf29ce484222325ULL;
    while (n--) h = (h ^ *p++) * 0x100000001b3ULL;
    return h;
}

unsigned long long pso_build_dol_hash(const unsigned char* dol, size_t size) { return fnv1a64(dol, size); }

int pso_build_from_dol(const unsigned char* dol, size_t size) {
    static const struct { size_t size; unsigned long long hash; int build; } known[] = {
        { 4794720u, 0x98C3BBD2A277D52FULL, PSO_BUILD_PAL },     /* md5 63ba68f03f201666cde8d1619a0bfe11 */
        { 4785536u, 0x00D8180F4CDED86FULL, PSO_BUILD_NTSC },    /* md5 7a50316cd3dabdb917f48582a940d1b2 */
        { 4781856u, 0xF9AD48DC1BF75CA9ULL, PSO_BUILD_JPN },     /* md5 3395d9bc81c3422c82cd71ffce9282cd */
    };
    size_t i;
    unsigned long long h = 0;
    int have = 0;
    for (i = 0; i < sizeof known / sizeof known[0]; i++) {
        if (known[i].size != size) continue;
        if (!have) { h = fnv1a64(dol, size); have = 1; }
        if (known[i].hash == h) return known[i].build;
    }
    return PSO_BUILD_NONE;
}
