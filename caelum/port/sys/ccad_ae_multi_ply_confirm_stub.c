/* p6a - the trivial priority-1 functions (builder plan; pso_ep3_p1_region_diff.md: "port by reading"), 2026-11-22.
 * Eight were machine-translated leaf ports; Battle_CanLocalControl_Thunk3 is PAL-only (a bare blr on the USA / Japan
 * discs). No host-side effects.
 *
 *   0x8000E7DC PSO3_Stub_Nop_GC                       (1)    0x8009DE0C PSO3_Stub_Nop_EM                       (1)
 *   0x801BF4B8 PSO3_Object_Get44E                     (2)    0x802C2FC8 PSO3_Object_Get24                      (2)
 *   0x8027E090 PSO3_TCCAdAeMultiPlyConfirm_NopSlot8   (1)    0x8027E094 PSO3_TCCAdAeMultiPlyConfirm_NopSlot9   (1)
 *   0x8027E098 PSO3_TCCAdAeMultiPlyConfirm_NopSlot10  (1)    0x802F36DC PSO3_TCCAuctionRsltDisp_Render         (1)
 *   0x8023E5D4 PSO3_Battle_CanLocalControl_Thunk3     (15)
 */
#include "port.h"

/** PSO3_Stub_Nop_GC - an empty virtual slot (blr). Original 0x8000E7DC, 1 instruction. */
void port_Stub_Nop_GC(CPUState* ctx) { (void)ctx; }

/** PSO3_Stub_Nop_EM - an empty virtual slot (blr). Original 0x8009DE0C, 1 instruction. */
void port_Stub_Nop_EM(CPUState* ctx) { (void)ctx; }

/** PSO3_Object_Get44E - returns the word at r3 + 0x44 (TCheckMemoryCard: its prompt window, read by the format prompt).
 * Original 0x801BF4B8, 2 instructions. */
enum { CHECKMEMCARD_PROMPT_WINDOW = 0x44 };                  /* TCheckMemoryCard +0x44: its prompt window */

/* Getter: r3 = the object -> r3 = its word at +0x44. */
void port_Object_Get44E(CPUState* ctx) { ctx->gpr[3] = g_u32(ctx, ctx->gpr[3] + CHECKMEMCARD_PROMPT_WINDOW); }

/** PSO3_Object_Get24 - returns the word at r3 + 0x24. Original 0x802C2FC8, 2 instructions. */
void port_Object_Get24(CPUState* ctx) { ctx->gpr[3] = g_u32(ctx, ctx->gpr[3] + 0x24u); }

/** PSO3_TCCAdAeMultiPlyConfirm_NopSlot8 / 9 / 10 - three empty virtual slots of the file-copy confirm screen (three
 * consecutive blr). Originals 0x8027E090 / 0x8027E094 / 0x8027E098, 1 instruction each. */
void port_TCCAdAeMultiPlyConfirm_NopSlot8(CPUState* ctx) { (void)ctx; }
void port_TCCAdAeMultiPlyConfirm_NopSlot9(CPUState* ctx) { (void)ctx; }
void port_TCCAdAeMultiPlyConfirm_NopSlot10(CPUState* ctx) { (void)ctx; }

/** PSO3_TCCAuctionRsltDisp_Render - the auction result display draws nothing itself (blr). Original 0x802F36DC,
 * 1 instruction. */
void port_TCCAuctionRsltDisp_Render(CPUState* ctx) { (void)ctx; }

static const u32 K_Battle_CanLocalControl = PSO3_Battle_CanLocalControl;   /* (server) -> nonzero when this machine controls a seat */
enum { TCS_LOCAL_CONTROL = 0xDD8 };                          /* TCardServer +0xDD8: PAL-only flag, read by Battle_AdvanceTurn */

/** PSO3_Battle_CanLocalControl_Thunk3 - a TCardServer handler slot (PAL only; a bare blr on the USA / Japan discs):
 * when Battle_CanLocalControl(server) is nonzero it sets the PAL-only flag +0xDD8 to 1. r3 = the server; r3 on return
 * is Battle_CanLocalControl's result (the original does not change it). The original keeps the server in r31 across the
 * call (mirrored, restored). Original 0x8023E5D4, 15 instructions (frame 0x10). */
void port_Battle_CanLocalControl_Thunk3(CPUState* ctx)
{
    /* Save r31 (the original keeps the server in it across the call). */
    const u32 s31 = ctx->gpr[31];
    const u32 server = ctx->gpr[3];
    ctx->gpr[31] = server;
    /* Ask the game whether this machine controls a seat. */
    const u32 ok = guest_call(ctx, K_Battle_CanLocalControl, server);
    /* If so, set the PAL-only flag to 1 (r0 is left holding 1, as in the original). */
    if (ok) {
        ctx->gpr[0] = 1;
        g_w32(ctx, server + TCS_LOCAL_CONTROL, 1);
    }
    /* Return the result and restore r31. */
    ctx->gpr[3] = ok;
    ctx->gpr[31] = s31;
}
