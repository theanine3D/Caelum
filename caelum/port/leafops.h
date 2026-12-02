/* leafops.h - the helpers the generated leaf ports (leaves_gen.c, tools/leafgen.py) are written with.
 *
 * A leaf port is a straight translation of a call-free PowerPC function: `r` is the GPR file, `f`
 * the FPR file, and every statement is one instruction (its address in the comment), so the
 * registers, the condition register and XER carry exactly what the original leaves behind. The
 * memory helpers go through the CPU's own accessors (hardware registers and the locked cache work).
 * Generated code; the proof is `tools/port_fuzz.py` and the A/B gates, not review. */
#ifndef PSO_LEAFOPS_H
#define PSO_LEAFOPS_H

#include "port.h"

/* condition register field `fld` (0..7) = {LT GT EQ SO} */
static inline void lf_crset(CPUState* c, unsigned fld, unsigned lt, unsigned gt, unsigned eq) {
    const unsigned bits = (lt ? 8u : 0u) | (gt ? 4u : 0u) | (eq ? 2u : 0u) | ((c->xer >> 31) & 1u);
    const unsigned sh = 28u - 4u * fld;
    c->cr = (c->cr & ~(0xFu << sh)) | (bits << sh);
}
static inline void lf_cmp_s(CPUState* c, unsigned fld, s32 a, s32 b) { lf_crset(c, fld, a < b, a > b, a == b); }
static inline void lf_cmp_u(CPUState* c, unsigned fld, u32 a, u32 b) { lf_crset(c, fld, a < b, a > b, a == b); }
static inline void lf_rec(CPUState* c, u32 v) { lf_cmp_s(c, 0, (s32)v, 0); }          /* Rc = 1: cr0 from the result */
static inline int lf_bit(const CPUState* c, unsigned bi) { return (int)((c->cr >> (31u - bi)) & 1u); }
static inline u32 lf_rotl(u32 v, unsigned sh) { sh &= 31u; return sh ? (v << sh) | (v >> (32u - sh)) : v; }
static inline u32 lf_mask(unsigned mb, unsigned me) {         /* PowerPC bit numbering: bit 0 = MSB */
    const u32 a = 0xFFFFFFFFu >> mb, b = 0xFFFFFFFFu << (31u - me);
    return mb <= me ? (a & b) : (a | b);
}
static inline u32 lf_cntlzw(u32 v) { u32 n = 0; while (n < 32 && !(v & (0x80000000u >> n))) n++; return n; }
static inline void lf_sraw(CPUState* c, unsigned d, u32 value, u32 sh) {      /* sets XER[CA] like srawi */
    u32 res;
    int ca;
    if (sh == 0) { res = value; ca = 0; }
    else if (sh > 31) { res = (value & 0x80000000u) ? 0xFFFFFFFFu : 0u; ca = (value & 0x80000000u) != 0; }
    else { res = (u32)((s32)value >> sh); ca = (value & 0x80000000u) && ((value << (32u - sh)) != 0); }
    c->gpr[d] = res;
    c->xer = (c->xer & ~0x20000000u) | (ca ? 0x20000000u : 0u);
}
static inline f32 lf_f32(u32 b) { union { u32 u; f32 f; } x; x.u = b; return x.f; }
static inline u32 lf_f32bits(f32 v) { union { u32 u; f32 f; } x; x.f = v; return x.u; }
static inline f64 lf_f64(u64 b) { union { u64 u; f64 f; } x; x.u = b; return x.f; }
static inline u64 lf_f64bits(f64 v) { union { u64 u; f64 f; } x; x.f = v; return x.u; }

/* ---- carry / overflow forms and the multiply-add family: each mirrors DolRecomp's emitter exactly ---- */
static inline void lf_ca(CPUState* c, u64 wide) { c->xer = (c->xer & ~0x20000000u) | (((u32)(wide >> 32) & 1u) << 29); }
static inline u32 lf_xca(const CPUState* c) { return (c->xer >> 29) & 1u; }
static inline void lf_ov(CPUState* c, int oe, u32 a, u32 b, u32 res) { if (oe) ppc_set_xer_ov(c, ppc_add_overflowed(a, b, res)); }
static inline void lf_subfic(CPUState* c, unsigned d, unsigned a, int simm) {
    const u64 res = (u64)(u32)(s32)simm + (u64)(~c->gpr[a]) + 1u;
    c->gpr[d] = (u32)res;
    lf_ca(c, res);
}
static inline void lf_addic(CPUState* c, unsigned d, unsigned a, int simm) {
    const u64 res = (u64)c->gpr[a] + (u64)(u32)(s32)simm;
    c->gpr[d] = (u32)res;
    lf_ca(c, res);
}
static inline void lf_add(CPUState* c, unsigned d, unsigned a, unsigned b, int oe) {
    const u32 x = c->gpr[a], y = c->gpr[b], res = x + y;
    c->gpr[d] = res; lf_ov(c, oe, x, y, res);
}
static inline void lf_subf(CPUState* c, unsigned d, unsigned a, unsigned b, int oe) {
    const u32 x = ~c->gpr[a], y = c->gpr[b], res = x + y + 1u;
    c->gpr[d] = res; lf_ov(c, oe, x, y, res);
}
static inline void lf_addc(CPUState* c, unsigned d, unsigned a, unsigned b, int oe) {
    const u32 x = c->gpr[a], y = c->gpr[b]; const u64 w = (u64)x + y;
    c->gpr[d] = (u32)w; lf_ca(c, w); lf_ov(c, oe, x, y, (u32)w);
}
static inline void lf_adde(CPUState* c, unsigned d, unsigned a, unsigned b, int oe) {
    const u32 x = c->gpr[a], y = c->gpr[b]; const u64 w = (u64)x + y + lf_xca(c);
    c->gpr[d] = (u32)w; lf_ca(c, w); lf_ov(c, oe, x, y, (u32)w);
}
static inline void lf_addme(CPUState* c, unsigned d, unsigned a, unsigned b, int oe) {
    const u32 x = c->gpr[a]; const u64 w = (u64)x + 0xFFFFFFFFull + lf_xca(c); (void)b;
    c->gpr[d] = (u32)w; c->xer = (c->xer & ~0x20000000u) | ((w >> 32) ? 0x20000000u : 0u); lf_ov(c, oe, x, 0xFFFFFFFFu, (u32)w);
}
static inline void lf_addze(CPUState* c, unsigned d, unsigned a, unsigned b, int oe) {
    const u32 x = c->gpr[a]; const u64 w = (u64)x + lf_xca(c); (void)b;
    c->gpr[d] = (u32)w; lf_ca(c, w); lf_ov(c, oe, x, 0u, (u32)w);
}
static inline void lf_subfc(CPUState* c, unsigned d, unsigned a, unsigned b, int oe) {
    const u32 x = ~c->gpr[a], y = c->gpr[b]; const u64 w = (u64)y + x + 1u;
    c->gpr[d] = (u32)w; lf_ca(c, w); lf_ov(c, oe, x, y, (u32)w);
}
static inline void lf_subfe(CPUState* c, unsigned d, unsigned a, unsigned b, int oe) {
    const u32 x = ~c->gpr[a], y = c->gpr[b]; const u64 w = (u64)x + y + lf_xca(c);
    c->gpr[d] = (u32)w; lf_ca(c, w); lf_ov(c, oe, x, y, (u32)w);
}
static inline void lf_subfme(CPUState* c, unsigned d, unsigned a, unsigned b, int oe) {
    const u32 x = ~c->gpr[a]; const u64 w = (u64)x + 0xFFFFFFFFull + lf_xca(c); (void)b;
    c->gpr[d] = (u32)w; c->xer = (c->xer & ~0x20000000u) | ((w >> 32) ? 0x20000000u : 0u); lf_ov(c, oe, x, 0xFFFFFFFFu, (u32)w);
}
static inline void lf_subfze(CPUState* c, unsigned d, unsigned a, unsigned b, int oe) {
    const u32 x = ~c->gpr[a]; const u64 w = (u64)x + lf_xca(c); (void)b;
    c->gpr[d] = (u32)w; lf_ca(c, w); lf_ov(c, oe, x, 0u, (u32)w);
}
static inline void lf_neg(CPUState* c, unsigned d, unsigned a, unsigned b, int oe) {
    const u32 x = c->gpr[a]; (void)b;
    c->gpr[d] = ~x + 1u;
    if (oe) ppc_set_xer_ov(c, x == 0x80000000u);
}
static inline void lf_mullw(CPUState* c, unsigned d, unsigned a, unsigned b, int oe) {
    const s64 p = (s64)(s32)c->gpr[a] * (s64)(s32)c->gpr[b];
    c->gpr[d] = (u32)p;
    if (oe) ppc_set_xer_ov(c, p < -0x80000000ll || p > 0x7fffffffll);
}
static inline void lf_mulhw(CPUState* c, unsigned d, unsigned a, unsigned b, int oe) {
    (void)oe; c->gpr[d] = (u32)(((s64)(s32)c->gpr[a] * (s64)(s32)c->gpr[b]) >> 32);
}
static inline void lf_mulhwu(CPUState* c, unsigned d, unsigned a, unsigned b, int oe) {
    (void)oe; c->gpr[d] = (u32)(((u64)c->gpr[a] * (u64)c->gpr[b]) >> 32);
}
static inline void lf_divw(CPUState* c, unsigned d, unsigned a, unsigned b, int oe) {
    const s32 n = (s32)c->gpr[a], m = (s32)c->gpr[b];
    const int ov = m == 0 || ((u32)n == 0x80000000u && m == -1);
    c->gpr[d] = ov ? ((n < 0) ? 0xFFFFFFFFu : 0u) : (u32)(n / m);
    if (oe) ppc_set_xer_ov(c, ov);
}
static inline void lf_divwu(CPUState* c, unsigned d, unsigned a, unsigned b, int oe) {
    const u32 m = c->gpr[b];
    c->gpr[d] = m == 0 ? 0u : c->gpr[a] / m;
    if (oe) ppc_set_xer_ov(c, m == 0);
}
static inline void lf_fcmp(CPUState* c, unsigned fld, f64 a, f64 b) {      /* fcmpu / fcmpo as the recompiler does it */
    const unsigned bits = a < b ? 8u : a > b ? 4u : a == b ? 2u : 1u;
    const unsigned sh = 28u - 4u * fld;
    c->cr = (c->cr & ~(0xFu << sh)) | (bits << sh);
}
static inline void lf_fma(CPUState* c, unsigned d, unsigned a, unsigned cc, unsigned b, int single, int sub, int neg) {
    f64 res;
    if (ppc_fma(c, c->fpr[a], c->fpr[cc], c->fpr[b], single != 0, sub != 0, neg != 0, &res)) {
        c->fpr[d] = res;
        if (single) c->ps1[d] = res;
    }
}
static inline void lf_fres(CPUState* c, unsigned d, unsigned b) {
    f64 res;
    if (ppc_fres(c, c->fpr[b], &res)) { c->fpr[d] = res; c->ps1[d] = res; }
}
static inline void lf_frsqrte(CPUState* c, unsigned d, unsigned b) {
    f64 res;
    if (ppc_frsqrte(c, c->fpr[b], &res)) c->fpr[d] = res;
}
static inline void lf_fctiw(CPUState* c, unsigned d, unsigned b, int toward_zero) {
    u64 res;
    if (ppc_fctiw(c, c->fpr[b], toward_zero != 0, &res)) c->fpr[d] = lf_f64(res);
}

#endif
