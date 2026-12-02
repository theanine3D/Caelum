#ifndef PSO_RECOMP_HOST_H
#define PSO_RECOMP_HOST_H

#include "core/cpu.h"

/* ppc_host_call hook: return true to satisfy the call in C (vendor band),
 * false to fall through to the recompiled body. */
bool recomp_host_call(CPUState* ctx, u32 address);
bool recomp_host_call_fast(CPUState* ctx, u32 address);   /* fast_call only: skips the hook chain for port-only addresses */

/* MMIO hooks for ctx->external_read / external_write. */
u64 recomp_external_read(CPUState* ctx, u32 ea, u8 size);
void recomp_external_write(CPUState* ctx, u32 ea, u64 value, u8 size);

void recomp_host_stats(void);
/* File-mod mode transitions require a fresh guest address space. */
int host_mods_restart_requested(void);
int host_mods_online_connect(void);
/* Mod Testing mode (PSO_MOD_TESTING=1, launcher Mods > Testing...): 1 = no network, all cards in the story city */
int host_mod_testing(void);

/* Save states (session 27): main.c writes the CPU + RAM, these add the host
 * state (locked cache, ARAM, pad clock, scene-entry frames, CRI file handles).
 * A pad-file event "<scene> + SNAP" requests a snapshot at that point. */
#include <stdio.h>
bool host_snapshot_write(FILE* f);
bool host_snapshot_read(FILE* f, CPUState* ctx);
int host_snapshot_requested(const char** tag);  /* returns and clears the SNAP request;
                                                   *tag = its tag ("" = none) */

/* PSO_TB_PER_PAD=N: the headless guest clock advances N frames of ticks per PADRead
 * instead of one frame per dispatch batch. The batch clock depends on how many dispatches the
 * guest's work takes, which ported functions change - so A/B proofs (tools/gx_ab.py) use this.
 * 0 = the batch clock (the default). */
unsigned long long host_tb_per_pad(void);

#endif
