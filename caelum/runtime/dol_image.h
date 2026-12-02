#ifndef PSO_RECOMP_DOL_IMAGE_H
#define PSO_RECOMP_DOL_IMAGE_H

#include "core/cpu.h"

/* Load a GameCube DOL's text/data/bss into ctx->ram at their GC addresses.
 * Returns the entry point (read from header +0xE0, the field DolRecomp uses;
 * for PsoV3.dol this is 0x8000C054), or 0 on failure. */
u32 dol_load(CPUState* ctx, const char* path);
/* The same from a DOL already in memory (the player build reads boot.dol off the disc image). */
u32 dol_load_mem(CPUState* ctx, const u8* file, size_t fsize);

#endif
