/* Hot-function batch120 (2026-11-25 recordings audit): next 50 most-called unported functions (pso_ep3_ports_batch120.md). */
#include "port.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }


/** 800DC074 PSO3_SysFree_Thunk33 (15 instructions). Deleting-destructor tail: if the object (r3) is non-null and the
 *  delete flags (r4, as s16) are positive, frees it with SysFree(r3, r4). Returns the object. */
void port_SysFree_Thunk33(CPUState* ctx) {
    /* r3 = object being deleted, r4 = delete flags (low 16 bits, signed) */
    const u32 self = ctx->gpr[3];
    const u32 flags = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* Free the object only when it exists and the delete flag asks for it (flags > 0). */
    if (self != 0 && (s16)flags > 0) guest_call(ctx, PSO3_SysFree_8002C634, self, flags);
    /* Return the object pointer; restore the caller's r31. */
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}
