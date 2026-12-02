/* gx_sdk.c - the Dolphin SDK's GX library (rendering ports; see port.h for the rules of a
 * port, layout.h for the addresses).
 *
 * The user's decision: the default renderer stays the ORIGINAL one, as close to the
 * GameCube's output as possible (accuracy, preservation) - so GX itself becomes readable code and
 * is proven with tools/gx_ab.py like everything else. A modern renderer may come later as an
 * option, never the default.
 *
 * GX keeps one state block, __GXData (the pointer at GX_DATA_PTR), holding a shadow copy of the
 * registers it writes, and talks to the GPU through the write-gather FIFO at 0xCC008000:
 *   - a BP register (pixel engine, TEV, setup): u8 0x61, then the u32 (8-bit address << 24 | value);
 *     afterwards bpSentNot = 0 (a BP write has been sent);
 *   - an XF register (transform unit): u8 0x10, u32 (count - 1) << 16 | address, then the words;
 *   - a CP register (command processor): u8 0x08, u8 address, u32 value;
 *   - draws: u8 (primitive | vertex format), u16 vertex count (GXBegin).
 * Setters that change derived state (gen mode, vertex descriptors, ...) only mark it in dirtyState;
 * GXBegin (and __GXSetDirtyState) send it before the next draw.
 *
 * The __GXData field names (GXD_*) and the unnamed internal functions' names (__GXSetVCD, ...) are
 * the SDK's as known from its public headers / decompilations, matched to this build's code -
 * FLAGGED: inferred, not from symbols. */
#include "port.h"
#include "layout.h"

static const u32 GX_FIFO = 0xCC008000u;
/* FIFO command bytes: load a BP register (0x61), load XF registers (0x10), invalidate the vertex cache (0x48) */
enum { GX_CMD_LOAD_BP = 0x61, GX_CMD_LOAD_XF = 0x10, GX_CMD_INVL_VTX_CACHE = 0x48 };
/* the value many GX setters leave in a register: 0xCC010000, the address just past the FIFO's 64 KB window */
#define GX_FIFO_PAST_END 0xCC010000u

static u32 gxd(CPUState* ctx) { return mem_read32(ctx, GX_DATA_PTR); }
static void bp_write(CPUState* ctx, u32 v) { mem_write8(ctx, GX_FIFO, GX_CMD_LOAD_BP); mem_write32(ctx, GX_FIFO, v); }
static void bp_sent(CPUState* ctx, u32 gx) { mem_write16(ctx, gx + GXD_BP_SENT_NOT, 0); }
static void xf_write1(CPUState* ctx, u32 addr, u32 v) {
    mem_write8(ctx, GX_FIFO, GX_CMD_LOAD_XF); mem_write32(ctx, GX_FIFO, addr); mem_write32(ctx, GX_FIFO, v);
}
static void dirty(CPUState* ctx, u32 gx, u32 bits) { mem_write32(ctx, gx + GXD_DIRTY_STATE, mem_read32(ctx, gx + GXD_DIRTY_STATE) | bits); }
/* a field of a shadow register: (old & ~mask) | v */
static u32 setf(u32 old, u32 mask, u32 v) { return (old & ~mask) | v; }

/* ---- the dirty-state flush ---- */

/* __GXSetDirtyState() (original: 0x80334854): sends what the setters marked: bit 0 the texture
 * size scaling (__GXSetSUTexSize), 1 the BP mask (__GXUpdateBPMask), 2 the gen mode
 * (__GXSetGenMode), 3 the vertex descriptor (__GXSetVCD), 4 the vertex attribute formats
 * (__GXSetVAT), 3 or 4 the vertex size (__GXCalculateVLim); then nothing is dirty. Each bit is
 * read again after the previous call (they may mark more). */
static void flush_dirty(CPUState* ctx) {
    static const struct { u32 bits, fn; } step[] = {
        { 1, PSO3___GXSetSUTexSize }, { 2, PSO3___GXUpdateBPMask }, { 4, PSO3___GXSetGenMode },
        { 8, PSO3___GXSetVCD }, { 0x10, PSO3___GXSetVAT }, { 0x18, PSO3___GXCalculateVLim },
    };
    for (u32 i = 0; i < 6; i++)
        if (mem_read32(ctx, gxd(ctx) + GXD_DIRTY_STATE) & step[i].bits) guest_call(ctx, step[i].fn);
    mem_write32(ctx, gxd(ctx) + GXD_DIRTY_STATE, 0);
}
void port___GXSetDirtyState(CPUState* ctx) {
    port_frame_enter(ctx, 8);
    flush_dirty(ctx);
    ctx->gpr[3] = gxd(ctx);
    port_frame_leave(ctx, 8);
}

/* GXBegin(type, vtxfmt, nverts) (original: 0x803348F4): the dirty state first; if no vertex and
 * no BP write has gone out since the last flush (the u32 at __GXData +0 is 0), a flush primitive
 * (__GXSendFlushPrim) first; then the draw header u8 (type | vtxfmt), u16 nverts. */
void port_GXBegin(CPUState* ctx) {
    const u32 type = ctx->gpr[3], fmt = ctx->gpr[4], n = ctx->gpr[5];
    const u32 f = port_frame_enter(ctx, 0x28);
    for (u32 r = 29; r <= 31; r++) mem_write32(ctx, f + 0x1C + (r - 29) * 4, ctx->gpr[r]);
    if (mem_read32(ctx, gxd(ctx) + GXD_DIRTY_STATE)) flush_dirty(ctx);
    if (mem_read32(ctx, gxd(ctx) + GXD_VNUM_NOT) == 0) guest_call(ctx, PSO3___GXSendFlushPrim);
    mem_write8(ctx, GX_FIFO, (u8)(type | fmt));
    mem_write16(ctx, GX_FIFO, (u16)n);
    ctx->gpr[3] = GX_FIFO_PAST_END;
    port_frame_leave(ctx, 0x28);
}

/* ---- pixel engine (BP) state ---- */

/* GXSetCullMode(mode) (original: 0x80334B58): the gen mode's cull field (bits 14-15) takes the
 * hardware order - GX_CULL_FRONT (1) and GX_CULL_BACK (2) swap; dirty bit 4 */
void port_GXSetCullMode(CPUState* ctx) {
    const u32 gx = gxd(ctx);
    u32 hw = ctx->gpr[3];
    if (hw == 2) hw = 1; else if ((s32)hw < 2 && (s32)hw >= 1) hw = 2;
    mem_write32(ctx, gx + GXD_GEN_MODE, setf(mem_read32(ctx, gx + GXD_GEN_MODE), 0xC000, hw << 14));
    dirty(ctx, gx, 4);
    ctx->gpr[3] = gx; ctx->gpr[4] = gx;
}

/* GXSetZMode(enable, func, update) (original: 0x80338104): zmode bits 0 / 1-3 / 4 */
void port_GXSetZMode(CPUState* ctx) {
    const u32 gx = gxd(ctx);
    u32 z = mem_read32(ctx, gx + GXD_ZMODE);
    z = setf(z, 1, ctx->gpr[3] & 1);
    z = setf(z, 0xE, (ctx->gpr[4] << 1) & 0xE);
    z = setf(z, 0x10, (ctx->gpr[5] << 4) & 0x10);
    bp_write(ctx, z);
    mem_write32(ctx, gx + GXD_ZMODE, z);
    bp_sent(ctx, gx);
    ctx->gpr[3] = GX_FIFO_PAST_END;
}

/* GXSetBlendMode(type, src, dst, op) (original: 0x80338058): cmode0 bit 0 = type & 1 (blend),
 * bit 1 = type == GX_BM_SUBTRACT (2)... as the hardware wants: bit 11 = type == 3 (logic op),
 * dst 5-7, src 8-10, logic op 12-15 */
void port_GXSetBlendMode(CPUState* ctx) {
    const u32 gx = gxd(ctx);
    const u32 type = ctx->gpr[3];
    u32 c = mem_read32(ctx, gx + GXD_CMODE0);
    c = setf(c, 0x800, type == 3 ? 0x800 : 0);
    c = setf(c, 1, type & 1);
    c = setf(c, 2, type == 2 ? 2 : 0);
    c = setf(c, 0xF000, (ctx->gpr[6] << 12) & 0xF000);
    c = setf(c, 0x700, (ctx->gpr[4] << 8) & 0x700);
    c = setf(c, 0xE0, (ctx->gpr[5] << 5) & 0xE0);
    bp_write(ctx, c);
    mem_write32(ctx, gx + GXD_CMODE0, c);
    bp_sent(ctx, gx);
    ctx->gpr[3] = GX_FIFO_PAST_END;
}

/* GXSetColorUpdate(enable) (original: 0x803380AC): cmode0 bit 3 */
void port_GXSetColorUpdate(CPUState* ctx) {
    const u32 gx = gxd(ctx);
    const u32 c = setf(mem_read32(ctx, gx + GXD_CMODE0), 8, (ctx->gpr[3] << 3) & 8);
    bp_write(ctx, c);
    mem_write32(ctx, gx + GXD_CMODE0, c);
    bp_sent(ctx, gx);
    ctx->gpr[3] = 0x61; ctx->gpr[4] = GX_FIFO_PAST_END;
}

/* GXSetZCompLoc(before_tex) (original: 0x80338138): the PE control's bit 6 (the original ORs
 * (before_tex << 6) & 0x3FC0 in) */
void port_GXSetZCompLoc(CPUState* ctx) {
    const u32 gx = gxd(ctx);
    const u32 pe = setf(mem_read32(ctx, gx + GXD_PE_CTRL), 0x40, 0) | ((ctx->gpr[3] << 6) & 0x3FC0);
    mem_write32(ctx, gx + GXD_PE_CTRL, pe);
    bp_write(ctx, pe);
    bp_sent(ctx, gx);
    ctx->gpr[3] = pe; ctx->gpr[4] = GX_FIFO_PAST_END;
}

/* GXPixModeSync() (original: 0x803344DC): the PE control again */
void port_GXPixModeSync(CPUState* ctx) {
    const u32 gx = gxd(ctx);
    bp_write(ctx, mem_read32(ctx, gx + GXD_PE_CTRL));
    bp_sent(ctx, gx);
    ctx->gpr[3] = mem_read32(ctx, gx + GXD_PE_CTRL);
}

/* GXSetAlphaCompare(comp0, ref0, op, comp1, ref1) (original: 0x80337894): BP 0xF3 - ref0 bits 0-7,
 * ref1 8-15, comp0 16-18, comp1 19-21, op 22-23 (the comparisons and op are ORed in unmasked) */
void port_GXSetAlphaCompare(CPUState* ctx) {
    const u32 gx = gxd(ctx);
    u32 v = 0xF3000000u | (ctx->gpr[4] & 0xFF);
    v = setf(v, 0xFF00, (ctx->gpr[7] << 8) & 0xFF00);
    v = setf(v, 0x70000, ctx->gpr[3] << 16);
    v = setf(v, 0x380000, ctx->gpr[6] << 19);
    v = setf(v, 0xC00000, ctx->gpr[5] << 22);
    bp_write(ctx, v);
    bp_sent(ctx, gx);
    ctx->gpr[3] = GX_FIFO_PAST_END;
}

/* GXSetLineWidth(width, texOffsets) (original: 0x80334A6C): lpSize bits 0-7 = width, 16-18 =
 * texOffsets (ORed in) */
void port_GXSetLineWidth(CPUState* ctx) {
    const u32 gx = gxd(ctx);
    u32 lp = setf(mem_read32(ctx, gx + GXD_LP_SIZE), 0xFF, ctx->gpr[3] & 0xFF);
    mem_write32(ctx, gx + GXD_LP_SIZE, lp);
    lp = setf(lp, 0x70000, ctx->gpr[4] << 16);
    mem_write32(ctx, gx + GXD_LP_SIZE, lp);
    bp_write(ctx, lp);
    bp_sent(ctx, gx);
    ctx->gpr[3] = lp; ctx->gpr[4] = GX_FIFO_PAST_END;
}

/* ---- gen mode counts (XF + dirty gen mode) ---- */

/* GXSetNumChans(n) (original: 0x80335E2C): gen mode bits 4-6 (ORed with (n << 4) & 0xFF0); XF
 * 0x1009 = n; dirty bit 4 */
void port_GXSetNumChans(CPUState* ctx) {
    const u32 gx = gxd(ctx), n = ctx->gpr[3];
    mem_write32(ctx, gx + GXD_GEN_MODE, setf(mem_read32(ctx, gx + GXD_GEN_MODE), 0x70, 0) | ((n << 4) & 0xFF0));
    xf_write1(ctx, 0x1009, n & 0xFF);
    dirty(ctx, gx, 4);
    ctx->gpr[3] = GX_FIFO_PAST_END;
}

/* GXSetNumTexGens(n) (original: 0x803341C0): gen mode bits 0-3 (ORed with n & 0xFF); XF 0x103F = n;
 * dirty bit 4 */
void port_GXSetNumTexGens(CPUState* ctx) {
    const u32 gx = gxd(ctx), n = ctx->gpr[3] & 0xFF;
    mem_write32(ctx, gx + GXD_GEN_MODE, setf(mem_read32(ctx, gx + GXD_GEN_MODE), 0xF, 0) | n);
    xf_write1(ctx, 0x103F, n);
    dirty(ctx, gx, 4);
    ctx->gpr[3] = GX_FIFO_PAST_END;
}

/* GXSetNumTevStages(n) (original: 0x80337B44): gen mode bits 10-13 = n - 1 (ORed in); dirty bit 4 */
void port_GXSetNumTevStages(CPUState* ctx) {
    const u32 gx = gxd(ctx);
    const u32 v = ((ctx->gpr[3] & 0xFF) - 1) << 10;
    mem_write32(ctx, gx + GXD_GEN_MODE, setf(mem_read32(ctx, gx + GXD_GEN_MODE), 0x3C00, 0) | v);
    dirty(ctx, gx, 4);
    ctx->gpr[3] = mem_read32(ctx, gx + GXD_GEN_MODE);
}

/* ---- TEV ---- */

/* GXSetTevColorIn(stage, a, b, c, d) (original: 0x803375B0): the stage's colour combiner register
 * (tevc[stage]): a bits 12-15, b 8-11, c 4-7, d 0-3 */
void port_GXSetTevColorIn(CPUState* ctx) {
    const u32 gx = gxd(ctx), at = gx + GXD_TEVC + ctx->gpr[3] * 4;
    u32 t = mem_read32(ctx, at);
    t = setf(t, 0xF000, (ctx->gpr[4] << 12) & 0xF000);
    t = setf(t, 0xF00, (ctx->gpr[5] << 8) & 0xF00);
    t = setf(t, 0xF0, (ctx->gpr[6] << 4) & 0xF0);
    t = setf(t, 0xF, ctx->gpr[7] & 0xF);
    bp_write(ctx, t);
    mem_write32(ctx, at, t);
    bp_sent(ctx, gx);
    ctx->gpr[3] = GX_FIFO_PAST_END; ctx->gpr[4] = t;
}

/* GXSetTevColorOp(stage, op, bias, scale, clamp, out) (original: 0x803375F4): tevc[stage] bit 18 =
 * op & 1 (subtract); for op <= 1 scale bits 20-21 and bias 16-17, for the compare ops (op > 1)
 * bits 20-21 = op >> 1 and bias = 3; clamp bit 19, out reg 22-23 */
void port_GXSetTevColorOp(CPUState* ctx) {
    const u32 gx = gxd(ctx), at = gx + GXD_TEVC + ctx->gpr[3] * 4;
    const u32 op = ctx->gpr[4];
    u32 t = setf(mem_read32(ctx, at), 0x40000, (op << 18) & 0x40000);
    if ((s32)op <= 1) {
        t = setf(t, 0x300000, (ctx->gpr[6] << 20) & 0x300000);
        t = setf(t, 0x30000, (ctx->gpr[5] << 16) & 0x30000);
    } else {
        t = setf(t, 0x300000, (op << 19) & 0x300000);
        t = setf(t, 0x30000, 0x30000);
    }
    t = setf(t, 0x80000, (ctx->gpr[7] << 19) & 0x80000);
    t = setf(t, 0xC00000, (ctx->gpr[8] << 22) & 0xC00000);
    bp_write(ctx, t);
    mem_write32(ctx, at, t);
    bp_sent(ctx, gx);
    ctx->gpr[3] = at; ctx->gpr[4] = gx; ctx->gpr[5] = GX_FIFO_PAST_END;
}

/* GXSetTevColor(id, color*) (original: 0x8033765C): two BP registers per TEV colour register:
 * 0xE0 + 2 id = (alpha << 12) | red, 0xE1 + 2 id = (green << 12) | blue - the second sent three
 * times (the hardware needs it to settle) */
void port_GXSetTevColor(CPUState* ctx) {
    const u32 id = ctx->gpr[3], c = ctx->gpr[4];
    const u32 r = mem_read8(ctx, c), g = mem_read8(ctx, c + 1), b = mem_read8(ctx, c + 2), a = mem_read8(ctx, c + 3);
    const u32 ra = ((0xE0 + 2 * id) << 24) | (((a << 12) | r) & 0xFFFFF);
    const u32 bg = ((0xE1 + 2 * id) << 24) | (((g << 12) | b) & 0xFFFFF);
    const u32 gx = gxd(ctx);
    bp_write(ctx, ra);
    for (u32 k = 0; k < 3; k++) bp_write(ctx, bg);
    bp_sent(ctx, gx);
    ctx->gpr[3] = gx; ctx->gpr[4] = GX_FIFO_PAST_END;
}

/* GXSetTevSwapMode(stage, ras_sel, tex_sel) (original: 0x803377A8): the stage's alpha combiner
 * register (teva[stage]) bits 0-1 / 2-3 (ORed in) */
void port_GXSetTevSwapMode(CPUState* ctx) {
    const u32 gx = gxd(ctx), at = gx + GXD_TEVA + ctx->gpr[3] * 4;
    u32 v = setf(mem_read32(ctx, at), 3, 0) | ctx->gpr[4];
    mem_write32(ctx, at, v);
    v = setf(v, 0xC, 0) | (ctx->gpr[5] << 2);
    mem_write32(ctx, at, v);
    bp_write(ctx, v);
    bp_sent(ctx, gx);
    ctx->gpr[3] = v; ctx->gpr[4] = GX_FIFO_PAST_END;
}

/* GXSetTevSwapModeTable(table, red, green, blue, alpha) (original: 0x803377FC): the two konstant
 * select registers of the table (tevKsel[2 table], [2 table + 1]) take the channels in bits 0-1 /
 * 2-3 (ORed in) */
void port_GXSetTevSwapModeTable(CPUState* ctx) {
    const u32 gx = gxd(ctx), t = ctx->gpr[3];
    const u32 a0 = gx + GXD_TEV_KSEL + t * 8, a1 = gx + GXD_TEV_KSEL + (2 * t + 1) * 4;
    u32 v = setf(mem_read32(ctx, a0), 3, 0) | ctx->gpr[4];
    mem_write32(ctx, a0, v);
    v = setf(v, 0xC, 0) | (ctx->gpr[5] << 2);
    mem_write32(ctx, a0, v);
    bp_write(ctx, v);
    u32 w = setf(mem_read32(ctx, a1), 3, 0) | ctx->gpr[6];
    mem_write32(ctx, a1, w);
    w = setf(w, 0xC, 0) | (ctx->gpr[7] << 2);
    mem_write32(ctx, a1, w);
    bp_write(ctx, w);
    bp_sent(ctx, gx);
    ctx->gpr[3] = w; ctx->gpr[4] = w; ctx->gpr[5] = GX_FIFO_PAST_END;
}

/* ---- transform (XF) ---- */

/* GXSetCurrentMtx(id) (original: 0x803387D0): matIdxA bits 0-5 = id (ORed in), then
 * __GXSetMatrixIndex(GX_VA_PNMTXIDX) */
void port_GXSetCurrentMtx(CPUState* ctx) {
    const u32 id = ctx->gpr[3];
    port_frame_enter(ctx, 8);
    const u32 at = gxd(ctx) + GXD_MAT_IDX_A;
    mem_write32(ctx, at, setf(mem_read32(ctx, at), 0x3F, 0) | id);
    guest_call(ctx, PSO3___GXSetMatrixIndex, 0);
    port_frame_leave(ctx, 8);
}

/* GXLoadPosMtxImm(mtx, id) (original: 0x80338730): XF 12 words at id * 4 - the 3 x 4 matrix as it
 * is (paired-single loads / stores move the bits unchanged) */
void port_GXLoadPosMtxImm(CPUState* ctx) {
    const u32 m = ctx->gpr[3];
    mem_write8(ctx, GX_FIFO, GX_CMD_LOAD_XF);
    mem_write32(ctx, GX_FIFO, (ctx->gpr[4] << 2) | 0xB0000u);
    for (u32 k = 0; k < 12; k++) mem_write32(ctx, GX_FIFO, mem_read32(ctx, m + 4 * k));
    ctx->gpr[4] = GX_FIFO;
}

/* GXLoadNrmMtxImm(mtx, id) (original: 0x80338780): XF 9 words at 0x400 + 3 id - the 3 x 3 part */
void port_GXLoadNrmMtxImm(CPUState* ctx) {
    const u32 m = ctx->gpr[3];
    mem_write8(ctx, GX_FIFO, GX_CMD_LOAD_XF);
    mem_write32(ctx, GX_FIFO, (ctx->gpr[4] * 3 + 0x400) | 0x80000u);
    for (u32 row = 0; row < 3; row++)
        for (u32 k = 0; k < 3; k++) mem_write32(ctx, GX_FIFO, mem_read32(ctx, m + 0x10 * row + 4 * k));
    ctx->gpr[4] = GX_FIFO;
}

/* ---- names of the hardware registers, command bytes and object fields used below ---- */

/* FIFO command bytes: load a CP register (u8 address, u32 value), call a display list (u32 address,
 * u32 size), and the flush primitive's draw header (GX_TRIANGLESTRIP 0x98 | vertex format 0) */
enum { GX_CMD_LOAD_CP = 0x08, GX_CMD_CALL_DL = 0x40, GX_CMD_FLUSH_PRIM = 0x98 };
/* a FIFO XF load header: (word count - 1) << 16 | register address */
#define XF_HDR(words, reg) ((((u32)(words)) - 1u) << 16 | (u32)(reg))
/* XF registers (the 0x1000 block: setup, colour channels, matrix indices, viewport, projection, texgen) */
enum {
    XF_CLIP_MODE = 0x1005, XF_PERF0 = 0x1006, XF_VTX_SPECS = 0x1008,
    XF_AMB_COLOR0 = 0x100A, XF_MAT_COLOR0 = 0x100C, XF_CHAN0_CTRL = 0x100E, XF_ALPHA0_CTRL = 0x1010, XF_ALPHA1_CTRL = 0x1011,
    XF_MATIDX_A = 0x1018, XF_MATIDX_B = 0x1019, XF_VIEWPORT = 0x101A, XF_PROJECTION = 0x1020,
    XF_TEXGEN0 = 0x1040, XF_POST_TEXGEN0 = 0x1050, XF_LIGHT_BASE = 0x600
};
/* CP registers (u8 address): matrix indices, vertex descriptor, vertex attribute tables, arrays, perf select */
enum {
    CP_PERF_SEL = 0x20, CP_MATIDX_A = 0x30, CP_MATIDX_B = 0x40, CP_VCD_LO = 0x50, CP_VCD_HI = 0x60,
    CP_VAT_A = 0x70, CP_VAT_B = 0x80, CP_VAT_C = 0x90, CP_ARRAY_BASE = 0xA0, CP_ARRAY_STRIDE = 0xB0
};
/* BP registers: the register address is the top byte of the 32-bit word that is sent */
#define BP_FOG_A              (0xEEu << 24)
#define BP_FOG_BM             (0xEFu << 24)
#define BP_FOG_BS             (0xF0u << 24)
#define BP_FOG_C              (0xF1u << 24)
#define BP_FOG_COLOR          (0xF2u << 24)
#define BP_FOG_RANGE_CENTER   (0xE8u << 24)
#define BP_SCISSOR_OFFSET     (0x59u << 24)
#define BP_ZTEX_BIAS          (0xF4u << 24)
#define BP_ZTEX_OP            (0xF5u << 24)
#define BP_IND_SCALE0         (0x25u << 24)
#define BP_IND_SCALE1         (0x26u << 24)
#define BP_COPY_SRC           (0x49u << 24)
#define BP_COPY_SIZE          (0x4Au << 24)
#define BP_COPY_DEST          (0x4Bu << 24)
#define BP_COPY_STRIDE        (0x4Du << 24)
#define BP_COPY_YSCALE        (0x4Eu << 24)
#define BP_COPY_CLEAR_AR      (0x4Fu << 24)
#define BP_COPY_CLEAR_GB      (0x50u << 24)
#define BP_COPY_CLEAR_Z       (0x51u << 24)
#define BP_COPY_CMD           (0x52u << 24)
#define BP_CMODE1             (0x42u << 24)
#define BP_FIELD_MASK         (0x44u << 24)
#define BP_DRAW_DONE          (0x45u << 24)
#define BP_FIELD_MODE         (0x68u << 24)
#define BP_TLUT_LOAD_SRC      (0x64u << 24)
#define BP_TLUT_LOAD_DST      (0x65u << 24)
#define BP_TEX_INVALIDATE0    0x66001000u
#define BP_TEX_INVALIDATE1    0x66001100u
#define BP_BBOX_CLEAR0        0x550003FFu
#define BP_BBOX_CLEAR1        0x560003FFu
#define BP_MASK_COPLANAR      0xFE080000u
#define BP_PERF_MASK0         (0x23u << 24)
#define BP_PERF_MASK1         (0x24u << 24)
#define BP_PERF_MASK2         (0x67u << 24)
/* BP 0xE9-0xED: the fog range adjust table, two entries each */
enum { BP_FOG_RANGE_TABLE0 = 0xE9 };
/* GX texture formats the code tests for */
enum { GX_TF_Z8 = 0x11, GX_TF_Z16 = 0x13 };
/* the high word of the double that converts an integer through a stored 0x4330xxxx.. pair */
#define DOUBLE_MAGIC_HI 0x43300000u

/* the hardware register blocks (physical 0xCC00xxxx): command processor, pixel engine, processor
 * interface, memory interface; the write-gather pipe's address (WPAR) and HID2's write-gather bit */
#define GX_CP_REGS_ADDR   0xCC000000u
#define GX_PE_REGS_ADDR   0xCC001000u
#define GX_PI_REGS_ADDR   0xCC003000u
#define GX_MEM_REGS_ADDR  0xCC004000u
#define GX_PI_RESET_REG   0xCC003018u
#define GX_WGPIPE_ADDR    0x0C008000u
#define GX_HID2_WPE       0x40000000u
#define GX_OS_BUS_CLOCK   0x800000F8u
/* CP registers (u16, from the pointer GX_CP_REGS_PTR) */
enum { GXCP_STATUS = 0, GXCP_ENABLE = 2, GXCP_CLEAR = 4, GXCP_COUNTER_CTRL = 6 };
/* PE registers (u16, from GX_PE_REGS_PTR) */
enum {
    GXPE_Z_MODE = 0, GXPE_BLEND = 2, GXPE_DST_ALPHA = 4, GXPE_ALPHA_COMPARE = 6, GXPE_ALPHA_READ = 8,
    GXPE_INT_STATUS = 0xA, GXPE_TOKEN = 0xE
};
/* PI registers (u32, from GX_PI_REGS_PTR): the CPU FIFO's base, top and write pointer */
enum { GXPI_FIFO_BASE = 0xC, GXPI_FIFO_TOP = 0x10, GXPI_FIFO_WRITE = 0x14 };
/* CP registers holding the GP FIFO's pointers, as low 16 bits (the high bits at +2) */
enum {
    GXCP_FIFO_BASE = 0x20, GXCP_FIFO_TOP = 0x24, GXCP_FIFO_HI_WATER = 0x28, GXCP_FIFO_LO_WATER = 0x2C,
    GXCP_FIFO_COUNT = 0x30, GXCP_FIFO_WRITE = 0x34, GXCP_FIFO_READ = 0x38
};
/* OS interrupt numbers and masks GX installs handlers for */
enum { OS_INTR_PI_CP = 0x11, OS_INTR_PE_TOKEN = 0x12, OS_INTR_PE_FINISH = 0x13 };
enum { OS_INTRMASK_PI_CP = 0x4000, OS_INTRMASK_PE_TOKEN = 0x2000, OS_INTRMASK_PE_FINISH = 0x1000 };
/* the FIFO object GXInit keeps inside __GXData */
enum { GXD_FIFO_OBJ = 0x4F8 };
/* the memory interface counter halves (u16, from the MEM registers) and the scissor / box offset bias (342) */
enum { GXMEM_COUNTER_HI = 0x4E, GXMEM_COUNTER_LO = 0x50, GX_SCISSOR_BIAS = 0x156 };
/* the GXFifoObj fields */
enum {
    GXFIFO_BASE = 0, GXFIFO_TOP = 4, GXFIFO_SIZE = 8, GXFIFO_HI_WATER = 0xC, GXFIFO_LO_WATER = 0x10,
    GXFIFO_READ = 0x14, GXFIFO_WRITE = 0x18, GXFIFO_COUNT = 0x1C
};
/* the GXTexObj fields (32 bytes) and its flags */
enum {
    GXTEXOBJ_MODE0 = 0, GXTEXOBJ_MODE1 = 4, GXTEXOBJ_IMAGE0 = 8, GXTEXOBJ_IMAGE3 = 0xC, GXTEXOBJ_FORMAT = 0x14,
    GXTEXOBJ_TLUT_NAME = 0x18, GXTEXOBJ_TILE_COUNT = 0x1C, GXTEXOBJ_LOAD_FMT = 0x1E, GXTEXOBJ_FLAGS = 0x1F,
    GXTEXOBJ_FLAG_MIPMAP = 1, GXTEXOBJ_FLAG_NOT_CI = 2
};
/* the GXTexRegion fields (the image1 / image2 registers; the cache region's flags) */
enum { GXTEXRGN_IMAGE1 = 0, GXTEXRGN_IMAGE2 = 4, GXTEXRGN_IS_32B_MIPMAP = 0xC, GXTEXRGN_IS_CACHED = 0xD };
/* the GXTlutObj fields and the GXTlutRegion fields (the region keeps a copy of the loaded object) */
enum { GXTLUTOBJ_FMT = 0, GXTLUTOBJ_LOAD = 4, GXTLUTOBJ_COUNT = 8 };
enum { GXTLUTRGN_LOAD = 0, GXTLUTRGN_OBJ_FMT = 4, GXTLUTRGN_OBJ_LOAD = 8, GXTLUTRGN_OBJ_COUNT = 0xC };
/* the GXLightObj fields */
enum { GXLIGHT_COLOR = 0xC, GXLIGHT_ANGLE_ATTN = 0x10, GXLIGHT_DIST_ATTN = 0x1C, GXLIGHT_POS = 0x28, GXLIGHT_DIR = 0x34 };
/* the GXRenderModeObj fields (0x3C bytes) */
enum {
    RMODE_TV_MODE = 0, RMODE_FB_WIDTH = 4, RMODE_EFB_HEIGHT = 6, RMODE_XFB_HEIGHT = 8, RMODE_VI_X = 0xA,
    RMODE_VI_Y = 0xC, RMODE_VI_WIDTH = 0xE, RMODE_VI_HEIGHT = 0x10, RMODE_XFB_MODE = 0x14, RMODE_FIELD_RENDER = 0x18,
    RMODE_AA = 0x19, RMODE_SAMPLE_PATTERN = 0x1A, RMODE_VFILTER = 0x32, RMODE_SIZE = 0x3C
};
/* stack slots (offsets from the frame f / sp of the function that uses them) */
enum {
    STK_TEXOBJ_FCTIWZ = 0x30, STK_TEXOBJ_LOD_MAGIC = 0x38,        /* GXInitTexObj: the log2 conversion's double words */
    STK_TEXOBJ_CI_TLUT_ARG = 0x38,                                /* GXInitTexObjCI: the ninth argument (above the frame) */
    STK_TEXLOD_FCTIWZ = 0x30,                                     /* GXInitTexObjLOD: the fctiwz result double */
    STK_FOG_C = 0x28, STK_FOG_A = 0x2C, STK_FOG_MAGIC = 0x30,     /* GXSetFog: c, a as floats; the unsigned conversion's magic */
    STK_ARG9_UTC_LOD = 0x8, STK_ARG10_ALPHA_SEL = 0xC,            /* GXSetTevIndirect's two stack arguments */
    STK_PROJV_MAGIC = 0x10,                                       /* GXGetProjectionv: the type's conversion double */
    STK_TILES_PLANES = 0x18, STK_TILES_COL = 0x1C, STK_TILES_ROW = 0x20,    /* GXSetTexCopyDst: __GetImageTileCount's outputs */
    STK_GXINIT_FOG_COLOR = 0x8, STK_GXINIT_COPY_CLEAR = 0x1C, STK_GXINIT_MAT_COLOR = 0x20,
    STK_GXINIT_AMB_COLOR = 0x24, STK_GXINIT_CLEAR_COLOR = 0x28, STK_GXINIT_IDENT_MTX = 0x2C,
    STK_GXINIT_XFB_DOUBLE = 0x60, STK_GXINIT_FB_DOUBLE = 0x68
};
/* float constants in the r2 data (GUEST_R2 - offset), read with r2f(): value in the comment */
enum {
    R2_TEXLOD_SCALE = 0x2A08,        /* 16.0: LOD -> 1/16 units; the mipmap level count scale */
    R2_LODBIAS_MIN = 0x29F8,         /* -4.0 */
    R2_LODBIAS_MAX = 0x29F4,         /* 4.0 */
    R2_LODBIAS_TOP = 0x29F0,         /* 3.99: what a bias at or above the max becomes */
    R2_LODBIAS_SCALE = 0x29EC,       /* 32.0 */
    R2_LOD_MIN = 0x29E8,             /* 0.0 */
    R2_LOD_MAX = 0x29E4,             /* 10.0 */
    R2_INDMTX_SCALE = 0x29E0,        /* 1024.0: the indirect matrix's fixed-point scale */
    R2_FOG_ZERO = 0x29D8,            /* 0.0 */
    R2_FOG_ONE = 0x29D4,             /* 1.0 */
    R2_FOG_HALF = 0x29D0,            /* 0.5 */
    R2_FOG_TWO = 0x29C0,             /* 2.0 */
    R2_FOG_BM_SCALE = 0x29B0,        /* 8388638.0 = 2^23 + 30 */
    R2_VP_HALF = 0x2978,             /* 0.5 */
    R2_VP_ZSCALE = 0x2964,           /* 16777215.0 = 2^24 - 1 */
    R2_VP_OFFSET = 0x2968,           /* 342.0: the XF viewport's x / y bias */
    R2_YSCALE_ONE = 0x2A48,          /* 256.0: the copy's vertical scale of 1 */
    R2_GXINIT_ONE = 0x2A60,          /* 1.0 */
    R2_GXINIT_ZERO = 0x2A5C,         /* 0.0 */
    R2_GXINIT_FOG_NEAR = 0x2A58,     /* 0.1 */
    R2_GXINIT_CLEAR_COLOR = 0x2A6C,  /* the word 0x404040FF: GXColor (64, 64, 64, 255) */
    R2_GXINIT_AMB_COLOR = 0x2A68,    /* the word 0: black */
    R2_GXINIT_MAT_COLOR = 0x2A64,    /* the word 0xFFFFFFFF: white */
    R2_SPOT_ZERO = 0x2A38,           /* 0.0 */
    R2_SPOT_MAX_CUTOFF = 0x2A34,     /* 90.0 degrees */
    R2_SPOT_PI = 0x2A30,             /* 3.14159274 */
    R2_SPOT_180 = 0x2A2C,            /* 180.0 */
    R2_SPOT_FLAT_A0 = 0x2A28,        /* -1000.0 */
    R2_SPOT_FLAT_A1 = 0x2A24,        /* 1000.0 */
    R2_SPOT_ONE = 0x2A20,            /* 1.0 */
    R2_SPOT_TWO = 0x2A1C,            /* 2.0 */
    R2_SPOT_M4 = 0x2A18,             /* -4.0 */
    R2_SPOT_P4 = 0x2A14,             /* 4.0 */
    R2_SPOT_M2 = 0x2A10,             /* -2.0 */
    R2_DISTATTN_HALF = 0x2A0C,       /* 0.5 */
    R2_FOGADJ_SCALE = 0x2990,        /* 256.0 */
    R2_PROJECT_PERSPECTIVE = 0x2980, /* 0.0: GX_PERSPECTIVE's type value */
    R2_PROJECT_ONE = 0x297C          /* 1.0 */
};

/* ---- vertex arrays (CP) ---- */

/* GXInvalidateVtxCache() (original: 0x80333EE0): the command 0x48 */
void port_GXInvalidateVtxCache(CPUState* ctx) { mem_write8(ctx, GX_FIFO, GX_CMD_INVL_VTX_CACHE); ctx->gpr[3] = GX_FIFO_PAST_END; }

/* GXSetArray(attr, base, stride) (original: 0x80333E54): CP 0xA0 + (attr - 9) = the physical base,
 * 0xB0 + (attr - 9) = the stride (GX_VA_NBT counts as GX_VA_NRM); for the texture-coordinate
 * arrays 12-15 (attr 21-24) GX also keeps both in __GXData */
void port_GXSetArray(CPUState* ctx) {
    u32 attr = ctx->gpr[3];
    if (attr == 0x19) attr = 0xA;
    const u32 cp = attr - 9, base = ctx->gpr[4] & 0x3FFFFFFF, stride = ctx->gpr[5] & 0xFF;
    const s32 idx = (s32)cp - 12;
    mem_write8(ctx, GX_FIFO, GX_CMD_LOAD_CP); mem_write8(ctx, GX_FIFO, (u8)(cp | CP_ARRAY_BASE)); mem_write32(ctx, GX_FIFO, base);
    if (idx >= 0 && idx < 4) mem_write32(ctx, gxd(ctx) + GXD_INDEX_BASE + idx * 4, base);
    mem_write8(ctx, GX_FIFO, GX_CMD_LOAD_CP); mem_write8(ctx, GX_FIFO, (u8)(cp | CP_ARRAY_STRIDE)); mem_write32(ctx, GX_FIFO, stride);
    if (idx >= 0 && idx < 4) mem_write32(ctx, gxd(ctx) + GXD_INDEX_STRIDE + idx * 4, stride);
    ctx->gpr[4] = stride; ctx->gpr[6] = cp;
    if (idx >= 0 && idx < 4) ctx->gpr[3] = gxd(ctx) + idx * 4;
    else ctx->gpr[3] = GX_FIFO_PAST_END;
}

/* GXClearVtxDesc() (original: 0x803336B0): vcdLo = position direct only (0x200), vcdHi = 0, no
 * normals / binormals; dirty bit 8 */
void port_GXClearVtxDesc(CPUState* ctx) {
    const u32 gx = gxd(ctx);
    mem_write32(ctx, gx + GXD_VCD_LO, 0x200);
    mem_write32(ctx, gx + GXD_VCD_HI, 0);
    mem_write8(ctx, gx + GXD_HAS_NRMS, 0);
    mem_write8(ctx, gx + GXD_HAS_BINRMS, 0);
    dirty(ctx, gx, 8);
    ctx->gpr[3] = gx; ctx->gpr[4] = 0;
}

/* ---- GX internals: the senders of the dirty state ---- */

static void cp_write(CPUState* ctx, u32 addr, u32 v) { mem_write8(ctx, GX_FIFO, GX_CMD_LOAD_CP); mem_write8(ctx, GX_FIFO, (u8)addr); mem_write32(ctx, GX_FIFO, v); }
static void xf_sent(CPUState* ctx, u32 gx) { mem_write16(ctx, gx + GXD_BP_SENT_NOT, 1); }

/* __GXSetGenMode() (original: 0x80334BE0): BP genMode */
void port___GXSetGenMode(CPUState* ctx) {
    const u32 gx = gxd(ctx);
    bp_write(ctx, mem_read32(ctx, gx + GXD_GEN_MODE));
    bp_sent(ctx, gx);
    ctx->gpr[3] = mem_read32(ctx, gx + GXD_GEN_MODE); ctx->gpr[4] = gx;
}

/* __GXSendFlushPrim() (original: 0x803349E4): a dummy draw of vNum vertices (u8 0x98 = a strip
 * with format 0, u16 vNum) of vLim bytes each - the bytes as (vNum vLim + 3) / 4 zero words; then
 * bpSentNot = 1 */
void port___GXSendFlushPrim(CPUState* ctx) {
    const u32 gx = gxd(ctx);
    const u32 n = mem_read16(ctx, gx + GXD_VNUM), lim = mem_read16(ctx, gx + GXD_VLIM);
    const u32 bytes = n * lim;
    mem_write8(ctx, GX_FIFO, GX_CMD_FLUSH_PRIM);
    mem_write16(ctx, GX_FIFO, (u16)n);
    if (bytes) for (u32 k = 0, words = (bytes + 3) >> 2; k < words; k++) mem_write32(ctx, GX_FIFO, 0);
    xf_sent(ctx, gx);
    ctx->gpr[3] = gx;
}

/* __GXSetMatrixIndex(attr) (original: 0x80338B5C): attr < 5 (position / texture 0-3 indices):
 * CP 0x30 and XF 0x1018 = matIdxA; else CP 0x40 and XF 0x1019 = matIdxB; then bpSentNot = 1 */
void port___GXSetMatrixIndex(CPUState* ctx) {
    const u32 gx = gxd(ctx);
    const int a = (s32)ctx->gpr[3] < 5;
    const u32 v = mem_read32(ctx, gx + (a ? GXD_MAT_IDX_A : GXD_MAT_IDX_B));
    cp_write(ctx, a ? CP_MATIDX_A : CP_MATIDX_B, v);
    xf_write1(ctx, a ? XF_MATIDX_A : XF_MATIDX_B, v);
    xf_sent(ctx, gx);
    ctx->gpr[3] = gx;
}

/* __GXXfVtxSpecs() (original: 0x80333090): XF 0x1008 = the colour count (vcdLo colour 0 / 1 present)
 * | the normal count << 2 (2 with binormals, 1 with normals) | the texture-coordinate count << 4
 * (vcdHi's 2-bit fields present); bpSentNot = 1 */
void port___GXXfVtxSpecs(CPUState* ctx) {
    const u32 gx = gxd(ctx);
    const u32 lo = mem_read32(ctx, gx + GXD_VCD_LO), hi = mem_read32(ctx, gx + GXD_VCD_HI);
    const u32 cols = (((lo >> 13) & 3) != 0) + (((lo >> 15) & 3) != 0);
    const u32 nrms = mem_read8(ctx, gx + GXD_HAS_BINRMS) ? 2 : mem_read8(ctx, gx + GXD_HAS_NRMS) ? 1 : 0;
    u32 texs = 0;
    for (u32 s = 0; s < 16; s += 2) texs += ((hi >> s) & 3) != 0;
    mem_write8(ctx, GX_FIFO, GX_CMD_LOAD_XF);
    mem_write32(ctx, GX_FIFO, XF_VTX_SPECS);
    mem_write32(ctx, GX_FIFO, (texs << 4) | cols | (nrms << 2));
    xf_sent(ctx, gx);
    ctx->gpr[3] = gx;
}

/* __GXSetVCD() (original: 0x80333538): CP 0x50 = vcdLo, CP 0x60 = vcdHi, then __GXXfVtxSpecs */
void port___GXSetVCD(CPUState* ctx) {
    port_frame_enter(ctx, 8);
    const u32 gx = gxd(ctx);
    cp_write(ctx, CP_VCD_LO, mem_read32(ctx, gx + GXD_VCD_LO));
    cp_write(ctx, CP_VCD_HI, mem_read32(ctx, gx + GXD_VCD_HI));
    guest_call(ctx, PSO3___GXXfVtxSpecs);
    port_frame_leave(ctx, 8);
}

/* __GXSetVAT() (original: 0x80333DB8): for each vertex format i whose bit is set in dirtyVAT:
 * CP 0x70 + i = vatA[i], 0x80 + i = vatB[i], 0x90 + i = vatC[i]; then dirtyVAT = 0 */
void port___GXSetVAT(CPUState* ctx) {
    const u32 gx = gxd(ctx);
    const u32 d = mem_read8(ctx, gx + GXD_DIRTY_VAT);
    for (u32 i = 0; i < 8; i++) {
        if (!(d & (1u << i))) continue;
        cp_write(ctx, CP_VAT_A | i, mem_read32(ctx, gx + GXD_VAT_A + 4 * i));
        cp_write(ctx, CP_VAT_B | i, mem_read32(ctx, gx + GXD_VAT_B + 4 * i));
        cp_write(ctx, CP_VAT_C | i, mem_read32(ctx, gx + GXD_VAT_C + 4 * i));
    }
    mem_write8(ctx, gx + GXD_DIRTY_VAT, 0);
    ctx->gpr[3] = gx;
}

/* __GXCalculateVLim() (original: 0x8033358C): with vNum != 0, vLim = the bytes of one vertex: one
 * per matrix index present (vcdLo bits 0-8), the position and normal sizes by their index type
 * (GX_VLIM_POS_NRM, the normal x 3 when vatA[0] has the 3-normal bit 9), the two colours
 * (GX_VLIM_CLR) and the 8 texture coordinates (GX_VLIM_TEX) - three byte tables in r13 data */
void port___GXCalculateVLim(CPUState* ctx) {
    const u32 gx = gxd(ctx);
    if (mem_read16(ctx, gx + GXD_VNUM) == 0) { ctx->gpr[3] = gx; return; }
    const u32 lo = mem_read32(ctx, gx + GXD_VCD_LO), hi = mem_read32(ctx, gx + GXD_VCD_HI);
    u32 n = 0;
    for (u32 b = 0; b < 9; b++) n += (lo >> b) & 1;
    n += mem_read8(ctx, GX_VLIM_POS_NRM + ((lo >> 9) & 3));
    const u32 nrm3 = ((mem_read32(ctx, gx + GXD_VAT_A) >> 9) & 1) == 1 ? 3 : 1;
    n += mem_read8(ctx, GX_VLIM_POS_NRM + ((lo >> 11) & 3)) * nrm3;
    n += mem_read8(ctx, GX_VLIM_CLR + ((lo >> 13) & 3));
    n += mem_read8(ctx, GX_VLIM_CLR + ((lo >> 15) & 3));
    for (u32 s = 0; s < 16; s += 2) n += mem_read8(ctx, GX_VLIM_TEX + ((hi >> s) & 3));
    mem_write16(ctx, gx + GXD_VLIM, (u16)n);
    ctx->gpr[3] = gx;
}

/* the indirect stage i's (texture map, texture coordinate) from iref (3 bits each, stages 0-3);
 * stages 4-7 do not exist in hardware: the original keeps the previous values (its switch has no
 * case for them) */
static void iref_stage(u32 iref, u32 i, u32* map, u32* coord) {
    if (i < 4) { *map = (iref >> (6 * i)) & 7; *coord = (iref >> (6 * i + 3)) & 7; }
}

/* __GXUpdateBPMask() (original: 0x80337434): bpMask's low byte = the texture maps the indirect
 * stages use (one bit each); sent (BP) only when it changed */
void port___GXUpdateBPMask(CPUState* ctx) {
    const u32 gx = gxd(ctx);
    const u32 n = (mem_read32(ctx, gx + GXD_GEN_MODE) >> 16) & 7, iref = mem_read32(ctx, gx + GXD_IREF);
    u32 mask = 0, map = ctx->gpr[5], coord = 0;
    for (u32 i = 0; i < n; i++) { iref_stage(iref, i, &map, &coord); mask |= 1u << map; }
    const u32 bp = mem_read32(ctx, gx + GXD_BP_MASK);
    ctx->gpr[3] = bp; ctx->gpr[4] = gx + GXD_BP_MASK;
    if ((bp & 0xFF) == mask) return;
    mem_write32(ctx, gx + GXD_BP_MASK, (bp & ~0xFFu) | mask);
    bp_write(ctx, mem_read32(ctx, gx + GXD_BP_MASK));
    bp_sent(ctx, gx);
    ctx->gpr[3] = mem_read32(ctx, gx + GXD_BP_MASK); ctx->gpr[4] = gx;
}

/* __SetSURegs(texmap, texcoord) (original: 0x80336A60): the coordinate's scale registers suTs0 /
 * suTs1 take the map's width - 1 / height - 1 (tImage0 bits 0-9 / 10-19) and bit 16 = its S / T
 * wrap is GX_REPEAT (tMode0 bits 0-1 / 2-3 == 1); both sent (BP) */
void port___SetSURegs(CPUState* ctx) {
    const u32 gx = gxd(ctx), map = ctx->gpr[3], tc = ctx->gpr[4];
    const u32 img = mem_read32(ctx, gx + GXD_TIMAGE0 + 4 * map), mode = mem_read32(ctx, gx + GXD_TMODE0 + 4 * map);
    const u32 a0 = gx + GXD_SU_TS0 + 4 * tc, a1 = gx + GXD_SU_TS1 + 4 * tc;
    u32 s0 = (mem_read32(ctx, a0) & 0xFFFF0000u) | (img & 0x3FF);
    u32 s1 = (mem_read32(ctx, a1) & 0xFFFF0000u) | ((img >> 10) & 0x3FF);
    s0 = setf(s0, 0x10000, (mode & 3) == 1 ? 0x10000 : 0);
    s1 = setf(s1, 0x10000, ((mode >> 2) & 3) == 1 ? 0x10000 : 0);
    mem_write32(ctx, a0, s0);
    mem_write32(ctx, a1, s1);
    bp_write(ctx, s0);
    bp_write(ctx, s1);
    bp_sent(ctx, gx);
    ctx->gpr[3] = s1; ctx->gpr[4] = gx + 4 * tc;
}

/* __GXSetSUTexSize() (original: 0x80336B18): unless all coordinates are scaled by hand
 * (tcsManEnab == 0xFF): __SetSURegs for each indirect stage's (map, coordinate) and each TEV
 * stage's (texmapId without its 0x100 flag, its tref coordinate) whose map is set and whose
 * coordinate is not hand-scaled (and for TEV stages, uses a texture: tevTcEnab) */
void port___GXSetSUTexSize(CPUState* ctx) {
    const u32 f = port_frame_enter(ctx, 0x28);
    for (u32 r = 27; r <= 31; r++) mem_write32(ctx, f + 0x14 + (r - 27) * 4, ctx->gpr[r]);   /* stmw r27 */
    u32 gx = gxd(ctx);
    if (mem_read32(ctx, gx + GXD_TCS_MAN_ENAB) != 0xFF) {
        const u32 gm = mem_read32(ctx, gx + GXD_GEN_MODE);
        const u32 stages = ((gm >> 10) & 0xF) + 1, ind = (gm >> 16) & 7;
        u32 map = ctx->gpr[29], coord = ctx->gpr[28];                    /* stages >= 4: kept */
        for (u32 i = 0; i < ind; i++) {
            iref_stage(mem_read32(ctx, gxd(ctx) + GXD_IREF), i, &map, &coord);
            if (!(mem_read32(ctx, gxd(ctx) + GXD_TCS_MAN_ENAB) & (1u << coord))) guest_call(ctx, PSO3___SetSURegs, map, coord);
        }
        for (u32 i = 0; i < stages; i++) {
            gx = gxd(ctx);
            const u32 m = mem_read32(ctx, gx + GXD_TEXMAP_ID + 4 * i) & ~0x100u;
            const u32 tref = mem_read32(ctx, gx + GXD_TREF + 4 * (i >> 1));
            const u32 c = (i & 1) ? (tref >> 15) & 7 : (tref >> 3) & 7;
            if (m != 0xFF && !(mem_read32(ctx, gx + GXD_TCS_MAN_ENAB) & (1u << c)) && (mem_read32(ctx, gx + GXD_TEV_TC_ENAB) & (1u << i)))
                guest_call(ctx, PSO3___SetSURegs, m, c);
        }
    }
    port_frame_leave(ctx, 0x28);
}

/* ---- vertex formats, texture-coordinate generation, TEV order / op, colour channels ---- */

/* GXSetVtxDesc(attr, type) (original: 0x803331E8): the vertex descriptor - vcdLo: the 9 matrix
 * indices (attrs 0-8, one bit each), position bits 9-10, colour 0 / 1 bits 13-14 / 15-16; vcdHi:
 * the 8 texture coordinates (attrs 13-20, 2 bits each). The normal (10) and normal-binormal-
 * tangent (25) only record hasNrms / hasBiNrms and the type; afterwards vcdLo bits 11-12 = that
 * type if either is set, else 0. Each field is ORed in unmasked, as the original. Dirty bit 8. */
void port_GXSetVtxDesc(CPUState* ctx) {
    const u32 gx = gxd(ctx), attr = ctx->gpr[3], type = ctx->gpr[4];
    const u32 alo = gx + GXD_VCD_LO, ahi = gx + GXD_VCD_HI;
    if (attr <= 8) {
        mem_write32(ctx, alo, setf(mem_read32(ctx, alo), 1u << attr, 0) | (type << attr));
    } else if (attr == 9) {
        mem_write32(ctx, alo, setf(mem_read32(ctx, alo), 0x600, 0) | (type << 9));
    } else if (attr == 10 || attr == 25) {
        const u32 mine = attr == 10 ? GXD_HAS_NRMS : GXD_HAS_BINRMS, other = attr == 10 ? GXD_HAS_BINRMS : GXD_HAS_NRMS;
        if (type) {
            mem_write8(ctx, gx + mine, 1);
            mem_write8(ctx, gx + other, 0);
            mem_write32(ctx, gx + GXD_NRM_TYPE, type);
        } else {
            mem_write8(ctx, gx + mine, 0);
        }
    } else if (attr == 11) {
        mem_write32(ctx, alo, setf(mem_read32(ctx, alo), 0x6000, 0) | (type << 13));
    } else if (attr == 12) {
        mem_write32(ctx, alo, setf(mem_read32(ctx, alo), 0x18000, 0) | (type << 15));
    } else if (attr >= 13 && attr <= 20) {
        const u32 s = 2 * (attr - 13);
        mem_write32(ctx, ahi, setf(mem_read32(ctx, ahi), 3u << s, 0) | (type << s));
    }
    if (mem_read8(ctx, gx + GXD_HAS_NRMS) || mem_read8(ctx, gx + GXD_HAS_BINRMS))
        mem_write32(ctx, alo, setf(mem_read32(ctx, alo), 0x1800, 0) | (mem_read32(ctx, gx + GXD_NRM_TYPE) << 11));
    else
        mem_write32(ctx, alo, setf(mem_read32(ctx, alo), 0x1800, 0));
    dirty(ctx, gx, 8);
    ctx->gpr[3] = gx;
}

/* a texture coordinate's (count, type, fraction) fields in one VAT register: count bit c, type
 * bits t..t+2, fraction bits f..f+4 (the fraction ORed in with `fmask`, as the original's shifts) */
static u32 vat_tex(u32 v, u32 cnt, u32 type, u32 frac, u32 c, u32 t, u32 f, u32 fmask) {
    v = setf(v, 1u << c, 0) | (cnt << c);
    v = setf(v, 7u << t, 0) | (type << t);
    return setf(v, 0x1Fu << f, 0) | ((frac << f) & fmask);
}

/* one attribute's fields in vertex format `fmt`'s VAT registers (GXSetVtxAttrFmt's and
 * GXSetVtxAttrFmtv's switch) */
static void vat_set(CPUState* ctx, u32 gx, u32 fmt, u32 attr, u32 cnt, u32 type, u32 frac) {
    const u32 aa = gx + GXD_VAT_A + 4 * fmt, ab = gx + GXD_VAT_B + 4 * fmt, ac = gx + GXD_VAT_C + 4 * fmt;
    u32 A = mem_read32(ctx, aa), B = mem_read32(ctx, ab), C = mem_read32(ctx, ac);
    switch (attr) {
    case 9:  A = vat_tex(A, cnt, type, frac, 0, 1, 4, 0xFF0); break;
    case 10: case 25:
        A = setf(A, 0x1C00, 0) | (type << 10);
        if (cnt == 2) A = (setf(A, 0x200, 0) | 0x200) | 0x80000000u;
        else A = (setf(A, 0x200, 0) | (cnt << 9)) & 0x7FFFFFFFu;
        break;
    case 11: A = setf(A, 0x2000, 0) | (cnt << 13); A = setf(A, 0x1C000, 0) | (type << 14); break;
    case 12: A = setf(A, 0x20000, 0) | (cnt << 17); A = setf(A, 0x1C0000, 0) | (type << 18); break;
    case 13: A = vat_tex(A, cnt, type, frac, 21, 22, 25, ~0u); break;
    case 14: B = vat_tex(B, cnt, type, frac, 0, 1, 4, 0xFF0); break;
    case 15: B = vat_tex(B, cnt, type, frac, 9, 10, 13, 0x1FE000); break;
    case 16: B = vat_tex(B, cnt, type, frac, 18, 19, 22, 0x3FC00000); break;
    case 17:
        B = setf(B, 0x8000000, 0) | (cnt << 27);
        B = setf(B, 0x70000000, 0) | (type << 28);
        C = setf(C, 0x1F, 0) | (frac & 0xFF);
        break;
    case 18: C = vat_tex(C, cnt, type, frac, 5, 6, 9, 0x1FE00); break;
    case 19: C = vat_tex(C, cnt, type, frac, 14, 15, 18, 0x3FC0000); break;
    case 20:
        C = setf(C, 0x800000, 0) | (cnt << 23);
        C = setf(C, 0x7000000, 0) | (type << 24);
        C = (C & 0x07FFFFFFu) | (frac << 27);
        break;
    default: break;
    }
    mem_write32(ctx, aa, A); mem_write32(ctx, ab, B); mem_write32(ctx, ac, C);
}
/* dirtyState bit 0x10 and the format's bit in dirtyVAT (slw: a shift of 32 or more gives 0) */
static void vat_dirty(CPUState* ctx, u32 gx, u32 fmt) {
    const u32 s = (fmt & 0xFF) & 0x3F;
    dirty(ctx, gx, 0x10);
    mem_write8(ctx, gx + GXD_DIRTY_VAT, mem_read8(ctx, gx + GXD_DIRTY_VAT) | ((s >= 32 ? 0u : 1u << s) & 0xFF));
}

/* GXSetVtxAttrFmt(vtxfmt, attr, cnt, type, frac) (original: 0x803336E8): the format's three VAT
 * registers (vatA/B/C[vtxfmt]): A = position (count bit 0, type 1-3, fraction 4-8), normal (count
 * bit 9 - GX_NRM_NBT3 sets it and the "3 normals" bit 31 -, type 10-12), colour 0 (13, 14-16),
 * colour 1 (17, 18-20), texture 0 (21, 22-24, 25-29); B = textures 1-3 and texture 4's count /
 * type; C = texture 4's fraction and textures 5-7. dirtyState bit 0x10 and the format's bit in
 * dirtyVAT. */
void port_GXSetVtxAttrFmt(CPUState* ctx) {
    const u32 gx = gxd(ctx), fmt = ctx->gpr[3];
    vat_set(ctx, gx, fmt, ctx->gpr[4], ctx->gpr[5], ctx->gpr[6], ctx->gpr[7]);
    vat_dirty(ctx, gx, fmt);
}

/* GXSetVtxAttrFmtv(vtxfmt, list) (original: 0x80333A40): the same for each entry of a list of
 * {u32 attr, u32 cnt, u32 type, u8 frac} (16 bytes) up to GX_VA_NULL (0xFF) */
void port_GXSetVtxAttrFmtv(CPUState* ctx) {
    const u32 gx = gxd(ctx), fmt = ctx->gpr[3];
    for (u32 e = ctx->gpr[4]; mem_read32(ctx, e) != 0xFF; e += 0x10)
        vat_set(ctx, gx, fmt, mem_read32(ctx, e), mem_read32(ctx, e + 4), mem_read32(ctx, e + 8), mem_read8(ctx, e + 0xC));
    vat_dirty(ctx, gx, fmt);
}

/* GXSetTexCoordGen2(dst, func, src, mtx, normalize, pt_texmtx) (original: 0x80333EF0, named
 * GXSetTexCoordGen here). The source row: position 0, normal 1, binormal 3, tangent 4 (these four
 * with the 3-component form bit), texture coordinates 0-7 rows 5-12, colours 0 / 1 row 2, others 5.
 * XF 0x1040 + dst = the generation: GX_TG_MTX3x4 (0) / MTX2x4 (1) = (form << 2 | projection 2 for
 * 3x4) | row << 7; the bump maps (2-9) = type 1 | row << 7 | (src - 12) << 12 (the light) |
 * (func - 2) << 15; GX_TG_SRTG (10) = colour type 2 (colour 0) / 3 (colour 1) | 0x100; others 0.
 * XF 0x1050 + dst = the post-transform matrix - 0x40 | normalize << 8. The matrix index goes into
 * matIdxA (coordinates 0-3) / matIdxB (4-7), then __GXSetMatrixIndex(dst + 1). */
void port_GXSetTexCoordGen(CPUState* ctx) {
    const u32 dst = ctx->gpr[3], src = ctx->gpr[5], mtx = ctx->gpr[6];
    const s32 func = (s32)ctx->gpr[4];
    port_frame_enter(ctx, 8);
    u32 row = 5, form = 0, reg = 0;
    static const u8 tex_row[8] = { 5, 6, 7, 8, 9, 10, 11, 12 };
    if (src == 0) { row = 0; form = 1; }
    else if (src == 1) { row = 1; form = 1; }
    else if (src == 2) { row = 3; form = 1; }
    else if (src == 3) { row = 4; form = 1; }
    else if (src >= 4 && src <= 11) row = tex_row[src - 4];
    else if (src == 19 || src == 20) row = 2;
    if (func == 1) reg = ((form << 2) & ~0xFF0u) | (row << 7);
    else if (func == 0) reg = (((form << 2) | 2) & ~0xFF0u) | (row << 7);
    else if (func >= 2 && func <= 9) {
        u32 v = (((form << 2) & ~0x70u) | 0x10);
        v = (v & ~0xF80u) | (row << 7);
        v = (v & ~0x7000u) | ((src - 12) << 12);
        reg = (v & ~0x38000u) | ((u32)(func - 2) << 15);
    } else if (func == 10) {
        u32 v = ((form << 2) & ~0x70u) | (src == 19 ? 0x20 : 0x30);
        reg = (v & ~0xF80u) | 0x100;
    }
    xf_write1(ctx, XF_TEXGEN0 + dst, reg);
    xf_write1(ctx, XF_POST_TEXGEN0 + dst, ((ctx->gpr[8] - 0x40) & ~0x100u) | ((ctx->gpr[7] << 8) & 0xFF00));
    const u32 gx = gxd(ctx);
    if (dst <= 3) {
        const u32 s = 6 + 6 * dst;
        mem_write32(ctx, gx + GXD_MAT_IDX_A, setf(mem_read32(ctx, gx + GXD_MAT_IDX_A), 0x3Fu << s, 0) | (mtx << s));
    } else {
        const u32 s = dst <= 6 ? 6 * (dst - 4) : 18;
        mem_write32(ctx, gx + GXD_MAT_IDX_B, setf(mem_read32(ctx, gx + GXD_MAT_IDX_B), 0x3Fu << s, 0) | (mtx << s));
    }
    guest_call(ctx, PSO3___GXSetMatrixIndex, dst + 1);
    port_frame_leave(ctx, 8);
}

/* GXSetTevOrder(stage, coord, map, color) (original: 0x8033796C): texmapId[stage] = map; the
 * stage's half of tref[stage / 2] (even stages bits 0-9, odd 12-21): the map (map & ~0x100 if
 * below 8, else 0), the coordinate (coord < 8, else 0 - and the stage loses its tevTcEnab bit), the
 * rasterised colour channel (GX_TEV_CHAN_TABLE[color], 7 for GX_COLOR_NULL 0xFF) and the
 * texture-enable bit (map != GX_TEXMAP_NULL and without the 0x100 "disable" flag). BP; dirty bit 1. */
void port_GXSetTevOrder(CPUState* ctx) {
    const u32 gx = gxd(ctx), stage = ctx->gpr[3], map = ctx->gpr[5], color = ctx->gpr[6];
    s32 coord = (s32)ctx->gpr[4];
    const u32 at = gx + GXD_TREF + 4 * (u32)((s32)stage / 2);
    mem_write32(ctx, gx + GXD_TEXMAP_ID + 4 * stage, map);
    const u32 m = (map & ~0x100u) < 8 ? (map & ~0x100u) : 0;
    if (coord >= 8) {
        mem_write32(ctx, gx + GXD_TEV_TC_ENAB, mem_read32(ctx, gx + GXD_TEV_TC_ENAB) & ~(1u << stage));
        coord = 0;
    } else {
        mem_write32(ctx, gx + GXD_TEV_TC_ENAB, mem_read32(ctx, gx + GXD_TEV_TC_ENAB) | (1u << stage));
    }
    const u32 ch = (s32)color == 0xFF ? 7 : mem_read32(ctx, GX_TEV_CHAN_TABLE + 4 * color);
    const u32 en = ((s32)map != 0xFF && !(map & 0x100)) ? 1 : 0;
    const u32 s = (stage & 1) ? 12 : 0;
    u32 t = mem_read32(ctx, at);
    t = setf(t, 7u << s, 0) | (m << s);
    t = setf(t, 0x38u << s, 0) | ((u32)coord << (s + 3));
    t = setf(t, 0x380u << s, 0) | (ch << (s + 7));
    t = setf(t, 0x40u << s, 0) | (en << (s + 6));
    mem_write32(ctx, at, t);
    bp_write(ctx, t);
    bp_sent(ctx, gxd(ctx));
    dirty(ctx, gxd(ctx), 1);
    ctx->gpr[3] = gxd(ctx);
}

/* GXSetTevOp(stage, mode) (original: 0x80337524): the stage's colour and alpha combiners take the
 * preset of the mode from GX_TEV_OP_TABLE (stage 0: entries 0-4 colour, 10-14 alpha; others 5-9 /
 * 15-19 - stage 0 has no previous stage to pass through): tevc low 24 bits, teva bits 4-23 */
void port_GXSetTevOp(CPUState* ctx) {
    const u32 stage = ctx->gpr[3], mode = ctx->gpr[4];
    const u32 ce = GX_TEV_OP_TABLE + 4 * mode + (stage == 0 ? 0 : 0x14);
    const u32 ae = GX_TEV_OP_TABLE + 4 * mode + (stage == 0 ? 0x28 : 0x3C);
    const u32 gx = gxd(ctx), ac = gx + GXD_TEVC + 4 * stage, aa = gx + GXD_TEVA + 4 * stage;
    const u32 c = (mem_read32(ctx, ac) & 0xFF000000u) | (mem_read32(ctx, ce) & 0x00FFFFFFu);
    bp_write(ctx, c);
    mem_write32(ctx, ac, c);
    const u32 a = (mem_read32(ctx, aa) & 0xFF00000Fu) | (mem_read32(ctx, ae) & 0x00FFFFF0u);
    bp_write(ctx, a);
    mem_write32(ctx, aa, a);
    bp_sent(ctx, gx);
    ctx->gpr[3] = mem_read32(ctx, ae);
}

/* GXSetChanCtrl(chan, enable, amb_src, mat_src, light_mask, diff_fn, attn_fn) (original:
 * 0x80335E70): XF 0x100E + (chan & 3) = mat_src bit 0 | enable bits 1-8 | amb_src bit 6 |
 * diff_fn bits 7-8 (0 without attenuation) | attn_fn != GX_AF_SPEC bit 9 | attn_fn != GX_AF_NONE
 * bit 10 | lights 0-3 bits 2-5, 4-7 bits 11-14; for GX_COLOR0A0 / COLOR1A1 (4 / 5) the alpha
 * channel 0x1010 / 0x1011 too. bpSentNot = 1. */
void port_GXSetChanCtrl(CPUState* ctx) {
    const u32 chan = ctx->gpr[3], amb = ctx->gpr[5], mat = ctx->gpr[6], lights = ctx->gpr[7], attn = ctx->gpr[9];
    const u32 diff = attn == 0 ? 0 : ctx->gpr[8];
    u32 r = ((ctx->gpr[4] << 1) & 0x1FE) | mat;
    r = setf(r, 0x40, 0) | (amb << 6);
    r = setf(r, 0x180, 0) | (diff << 7);
    r = setf(r, 0x200, 0) | ((attn != 2) << 9);
    r = setf(r, 0x400, 0) | ((attn != 0) << 10);
    r = setf(r, 0x3C, (lights << 2) & 0x3C);
    r = setf(r, 0x7800, (lights << 7) & 0x7800);
    xf_write1(ctx, XF_CHAN0_CTRL + (chan & 3), r);
    if ((s32)chan == 4) xf_write1(ctx, XF_ALPHA0_CTRL, r);
    else if ((s32)chan == 5) xf_write1(ctx, XF_ALPHA1_CTRL, r);
    mem_write16(ctx, gxd(ctx) + GXD_BP_SENT_NOT, 1);
    ctx->gpr[3] = gxd(ctx);
}

/* GXSetChanMatColor / GXSetChanAmbColor(chan, color*) (originals: 0x80335D38, 0x80335C44): the
 * register of channel 0 / 1 (XF 0x100C / 0x100A + n, shadowed in matColor / ambColor[n]): for
 * GX_COLOR0 / COLOR1 (0 / 1) the colour with the kept alpha, for GX_ALPHA0 / ALPHA1 (2 / 3) the
 * alpha with the kept colour, for COLOR0A0 / COLOR1A1 (4 / 5) both; other channels: nothing */
static void chan_color(CPUState* ctx, u32 shadow, u32 xf) {
    const s32 chan = (s32)ctx->gpr[3];
    const u32 c = ctx->gpr[4];
    if (chan < 0 || chan > 5) return;
    const u32 n = chan & 1;
    const u32 gx = gxd(ctx), keep = mem_read32(ctx, gx + shadow + 4 * n);
    u32 v;
    if (chan <= 1) v = (mem_read32(ctx, c) & 0xFFFFFF00u) | (keep & 0xFF);
    else if (chan <= 3) v = (keep & 0xFFFFFF00u) | mem_read8(ctx, c + 3);
    else v = mem_read32(ctx, c);
    xf_write1(ctx, xf + n, v);
    mem_write16(ctx, gx + GXD_BP_SENT_NOT, 1);
    mem_write32(ctx, gx + shadow + 4 * n, v);
    ctx->gpr[3] = gx + 4 * n; ctx->gpr[4] = gx;
}
void port_GXSetChanMatColor(CPUState* ctx) { chan_color(ctx, GXD_MAT_COLOR, XF_MAT_COLOR0); }
void port_GXSetChanAmbColor(CPUState* ctx) { chan_color(ctx, GXD_AMB_COLOR, XF_AMB_COLOR0); }

/* GXLoadTexMtxImm(mtx, id, type) (original: 0x80338808): the matrix memory address id * 4 (ids
 * from 0x40 are the post-transform matrices at 0x500 + (id - 0x40) * 4); GX_MTX2x4 (1) sends 8
 * words, others 12 in the header - but only GX_MTX3x4 (0) sends 12 words, any other type 8, as the
 * original */
void port_GXLoadTexMtxImm(CPUState* ctx) {
    const u32 m = ctx->gpr[3], id = ctx->gpr[4], type = ctx->gpr[5];
    const u32 addr = id >= 0x40 ? (id - 0x40) * 4 + 0x500 : id * 4;
    const u32 n = (s32)type == 1 ? 8 : 12;
    mem_write8(ctx, GX_FIFO, GX_CMD_LOAD_XF);
    mem_write32(ctx, GX_FIFO, addr | ((n - 1) << 16));
    const u32 words = type == 0 ? 12 : 8;
    for (u32 k = 0; k < words; k++) mem_write32(ctx, GX_FIFO, mem_read32(ctx, m + 4 * k));
    ctx->gpr[4] = GX_FIFO;
}

/* ---- texture objects and TLUTs ---- */

/* a stwu-only frame (a leaf that saves nothing): the back chain, no return address */
static u32 leaf_frame_enter(CPUState* ctx, u32 size) {
    const u32 sp = ctx->gpr[1] - size;
    mem_write32(ctx, sp, ctx->gpr[1]);
    ctx->gpr[1] = sp;
    return sp;
}
/* fctiwz, the conversion's double word left at `at` (stfd), as the original leaves it */
static u32 fctiwz_at(CPUState* ctx, f64 x, u32 at) {
    u64 r = 0;
    if (!ppc_fctiw(ctx, x, true, &r)) port_branch("GX: float conversion refused");
    mem_write32(ctx, at, (u32)(r >> 32));
    mem_write32(ctx, at + 4, (u32)r);
    return (u32)r;
}
/* an unsigned int as a single, through the 0x4330 magic double left at `at` */
static f64 u32_single_at(CPUState* ctx, u32 at, u32 v) {
    mem_write32(ctx, at, DOUBLE_MAGIC_HI); mem_write32(ctx, at + 4, v);
    return (f64)(f32)(f64)v;
}
static f32 r2f(CPUState* ctx, u32 off) { return g_f32(ctx, GUEST_R2 - off); }

/* __GXFlushTextureState() (original: 0x80337500): BP bpMask (the texture state is committed) */
void port___GXFlushTextureState(CPUState* ctx) {
    const u32 gx = gxd(ctx);
    bp_write(ctx, mem_read32(ctx, gx + GXD_BP_MASK));
    bp_sent(ctx, gx);
    ctx->gpr[3] = mem_read32(ctx, gx + GXD_BP_MASK); ctx->gpr[4] = gx;
}

/* GXInitTexObj(obj, image, width, height, format, wrapS, wrapT, mipmap) (original: 0x80336160).
 * The 32-byte GXTexObj, zeroed first: mode0 (+0) wrap S bits 0-1, T 2-3, mag filter linear bit 4,
 * min filter bits 5-7 (linear-mip-linear 6, or 5 for the colour-indexed formats 8-10, when
 * mipmapped - then mode1 (+4) bits 8-15 = max LOD 16 log2(the larger side) - else linear 4);
 * image0 (+8) width - 1, height - 1 << 10, format << 20; image3 (+0xC) the physical address >> 5;
 * +0x14 the format; +0x1C the TMEM load count (tiles of the format's size, GX_TEX_FMT_TILES);
 * +0x1E the load format; +0x1F flags: 1 mipmapped, 2 not colour-indexed. */
void port_GXInitTexObj(CPUState* ctx) {
    const u32 o = ctx->gpr[3], img = ctx->gpr[4], fmt = ctx->gpr[7];
    const u32 w = ctx->gpr[5] & 0xFFFF, h = ctx->gpr[6] & 0xFFFF;
    const u32 ws = ctx->gpr[8], wt = ctx->gpr[9], mip = ctx->gpr[10] & 0xFF;
    const u32 f = port_frame_enter(ctx, 0x60);
    for (u32 r = 24; r <= 31; r++) mem_write32(ctx, f + 0x40 + (r - 24) * 4, ctx->gpr[r]);   /* stmw r24 */
    guest_call(ctx, PSO3_memset, o, 0, 0x20);
    u32 m0 = setf(mem_read32(ctx, o), 3, 0) | ws;
    m0 = setf(m0, 0xC, 0) | (wt << 2);
    m0 = setf(m0, 0x10, 0x10);
    if (mip) {
        mem_write8(ctx, o + GXTEXOBJ_FLAGS, mem_read8(ctx, o + GXTEXOBJ_FLAGS) | GXTEXOBJ_FLAG_MIPMAP);
        m0 = setf(m0, 0xE0, (fmt - 8) <= 2 ? 0xA0 : 0xC0);
        mem_write32(ctx, o, m0);
        const u32 side = w > h ? w : h;
        u32 lz = 0; while (lz < 32 && !(side & (0x80000000u >> lz))) lz++;   /* cntlzw */
        const f64 lg = u32_single_at(ctx, f + STK_TEXOBJ_LOD_MAGIC, 31 - lz);
        const u32 lod = fctiwz_at(ctx, (f64)(f32)((f64)r2f(ctx, R2_TEXLOD_SCALE) * lg), f + STK_TEXOBJ_FCTIWZ);
        mem_write32(ctx, o + GXTEXOBJ_MODE1, setf(mem_read32(ctx, o + GXTEXOBJ_MODE1), 0xFF00, (lod << 8) & 0xFF00));
    } else {
        m0 = setf(m0, 0xE0, 0x80);
        mem_write32(ctx, o, m0);
    }
    mem_write32(ctx, o + GXTEXOBJ_FORMAT, fmt);
    u32 i0 = setf(mem_read32(ctx, o + GXTEXOBJ_IMAGE0), 0x3FF, 0) | (w - 1);
    i0 = setf(i0, 0xFFC00, 0) | ((h - 1) << 10);
    i0 = setf(i0, 0xF00000, (fmt << 20) & 0xF00000);
    mem_write32(ctx, o + GXTEXOBJ_IMAGE0, i0);
    mem_write32(ctx, o + GXTEXOBJ_IMAGE3, (mem_read32(ctx, o + GXTEXOBJ_IMAGE3) & 0xFFE00000u) | ((img >> 5) & 0x1FFFFFF));
    /* the load format and the tile size (log2 width, log2 height) by format */
    u32 load = 2, tw = 2, th = 2;
    switch (fmt & 0xF) {
    case 0: case 8: load = 1; tw = 3; th = 3; break;
    case 1: case 2: case 9: load = 2; tw = 3; th = 2; break;
    case 3: case 4: case 5: case 10: load = 2; tw = 2; th = 2; break;
    case 6: load = 3; tw = 2; th = 2; break;
    case 14: load = 0; tw = 3; th = 3; break;
    default: break;
    }
    mem_write8(ctx, o + GXTEXOBJ_LOAD_FMT, load);
    const s32 tiles_x = (s32)(w + ((1u << tw) - 1)) >> tw, tiles_y = (s32)(h + ((1u << th) - 1)) >> th;
    mem_write16(ctx, o + GXTEXOBJ_TILE_COUNT, (u16)((u32)(tiles_x * tiles_y) & 0x7FFF));
    mem_write8(ctx, o + GXTEXOBJ_FLAGS, mem_read8(ctx, o + GXTEXOBJ_FLAGS) | GXTEXOBJ_FLAG_NOT_CI);
    port_frame_leave(ctx, 0x60);
}

/* GXInitTexObjCI(obj, image, width, height, format, wrapS, wrapT, mipmap, tlut) (original:
 * 0x803363D4): GXInitTexObj, then "not colour-indexed" cleared and the TLUT name at +0x18 (the
 * ninth argument, on the stack) */
void port_GXInitTexObjCI(CPUState* ctx) {
    const u32 o = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x30);
    mem_write32(ctx, f + 0x2C, ctx->gpr[31]);
    mem_write32(ctx, f + 0x28, ctx->gpr[30]);
    const u32 tlut = mem_read32(ctx, f + STK_TEXOBJ_CI_TLUT_ARG);
    guest_call(ctx, PSO3_GXInitTexObj, o, ctx->gpr[4], ctx->gpr[5], ctx->gpr[6], ctx->gpr[7], ctx->gpr[8], ctx->gpr[9], ctx->gpr[10]);
    mem_write8(ctx, o + GXTEXOBJ_FLAGS, mem_read8(ctx, o + GXTEXOBJ_FLAGS) & ~GXTEXOBJ_FLAG_NOT_CI);
    mem_write32(ctx, o + GXTEXOBJ_TLUT_NAME, tlut);
    port_frame_leave(ctx, 0x30);
}

/* the LOD clamp of GXInitTexObjLOD: below lo (or NaN) -> lo, above hi -> hi */
static f64 lod_clamp(f64 x, f64 lo, f64 hi) { if (!(x >= lo)) return lo; if (!(x <= hi)) return hi; return x; }

/* GXInitTexObjLOD(obj, min_filt, mag_filt, f1 min_lod, f2 max_lod, f3 lod_bias, bias_clamp,
 * do_edge_lod, max_aniso) (original: 0x8033641C): mode0 - the LOD bias (clamped to r2-0x29F8 ..
 * r2-0x29F4: at or above the top it becomes r2-0x29F0) x r2-0x29EC in bits 9-16, mag filter bit 4,
 * min filter (GX_TEX_MIN_FILTER_HW) bits 5-7, edge LOD (inverted) bit 8, max anisotropy bits 19-20,
 * bias clamp bits 21-28 (the original ORs it over bit 21); bits 17-18 cleared; mode1 - the LODs
 * (clamped to r2-0x29E8 .. r2-0x29E4) x r2-0x2A08 in bits 0-7 / 8-15. */
void port_GXInitTexObjLOD(CPUState* ctx) {
    const u32 o = ctx->gpr[3], minf = ctx->gpr[4], magf = ctx->gpr[5], bclamp = ctx->gpr[6], edge = ctx->gpr[7] & 0xFF, aniso = ctx->gpr[8];
    const u32 f = leaf_frame_enter(ctx, 0x38);
    f64 bias = ctx->fpr[3];
    if (!(bias >= (f64)r2f(ctx, R2_LODBIAS_MIN))) bias = (f64)r2f(ctx, R2_LODBIAS_MIN);
    else if (bias >= (f64)r2f(ctx, R2_LODBIAS_MAX)) bias = (f64)r2f(ctx, R2_LODBIAS_TOP);
    const u32 b = fctiwz_at(ctx, (f64)(f32)((f64)r2f(ctx, R2_LODBIAS_SCALE) * bias), f + STK_TEXLOD_FCTIWZ);
    u32 m = setf(mem_read32(ctx, o), 0x1FE00, (b << 9) & 0x1FE00);
    m = setf(m, 0x10, ((s32)magf == 1 ? 1u : 0u) << 4);
    m = setf(m, 0xE0, 0) | ((u32)mem_read8(ctx, GX_TEX_MIN_FILTER_HW + minf) << 5);
    m = setf(m, 0x100, (edge ? 0u : 1u) << 8);
    m = setf(m, 0x20000, 0);
    m = setf(m, 0x40000, 0);
    m = setf(m, 0x180000, 0) | (aniso << 19);
    m = setf(m, 0x200000, 0) | ((bclamp << 21) & 0x1FE00000);
    mem_write32(ctx, o, m);
    const f64 lo = (f64)r2f(ctx, R2_LOD_MIN), hi = (f64)r2f(ctx, R2_LOD_MAX), k = (f64)r2f(ctx, R2_TEXLOD_SCALE);
    const f64 minl = lod_clamp(ctx->fpr[1], lo, hi), maxl = lod_clamp(ctx->fpr[2], lo, hi);
    const u32 l0 = fctiwz_at(ctx, (f64)(f32)(k * minl), f + STK_TEXLOD_FCTIWZ);
    u32 m1 = setf(mem_read32(ctx, o + GXTEXOBJ_MODE1), 0xFF, l0 & 0xFF);
    const u32 l1 = fctiwz_at(ctx, (f64)(f32)(k * maxl), f + STK_TEXLOD_FCTIWZ);
    m1 = setf(m1, 0xFF00, (l1 << 8) & 0xFF00);
    mem_write32(ctx, o + GXTEXOBJ_MODE1, m1);
    ctx->gpr[1] += 0x38;
}

/* GXGetTexObjFmt(obj) (original: 0x803365B0) */
void port_GXGetTexObjFmt(CPUState* ctx) { ctx->gpr[3] = mem_read32(ctx, ctx->gpr[3] + GXTEXOBJ_FORMAT); }

/* a register's top byte = the BP address of texture map `id` (GX_TEXMAP_REG_* tables in r13 data) */
static void reg_id(CPUState* ctx, u32 at, u32 table, u32 id) {
    mem_write32(ctx, at, ((u32)mem_read8(ctx, table + id) << 24) | (mem_read32(ctx, at) & 0xFFFFFF));
}

/* GXLoadTexObjPreLoaded(obj, region, id) (original: 0x803365B8): the object's mode0 / mode1 /
 * image0 / image3 and the region's image1 / image2 take the BP addresses of map `id` and are sent;
 * a colour-indexed object also loads its TLUT region's register (the region from the TLUT callback,
 * __GXData +0x414); the map's image0 / mode0 are kept for __SetSURegs; dirty bit 1 */
void port_GXLoadTexObjPreLoaded(CPUState* ctx) {
    const u32 o = ctx->gpr[3], rg = ctx->gpr[4], id = ctx->gpr[5];
    const u32 f = port_frame_enter(ctx, 0x28);
    for (u32 r = 28; r <= 31; r++) mem_write32(ctx, f + 0x18 + (r - 28) * 4, ctx->gpr[r]);
    reg_id(ctx, o, GX_TEXMAP_REG_MODE0, id);
    reg_id(ctx, o + GXTEXOBJ_MODE1, GX_TEXMAP_REG_MODE1, id);
    reg_id(ctx, o + GXTEXOBJ_IMAGE0, GX_TEXMAP_REG_IMAGE0, id);
    reg_id(ctx, rg, GX_TEXMAP_REG_IMAGE1, id);
    reg_id(ctx, rg + GXTEXRGN_IMAGE2, GX_TEXMAP_REG_IMAGE2, id);
    reg_id(ctx, o + GXTEXOBJ_IMAGE3, GX_TEXMAP_REG_IMAGE3, id);
    bp_write(ctx, mem_read32(ctx, o));
    bp_write(ctx, mem_read32(ctx, o + GXTEXOBJ_MODE1));
    bp_write(ctx, mem_read32(ctx, o + GXTEXOBJ_IMAGE0));
    bp_write(ctx, mem_read32(ctx, rg));
    bp_write(ctx, mem_read32(ctx, rg + GXTEXRGN_IMAGE2));
    bp_write(ctx, mem_read32(ctx, o + GXTEXOBJ_IMAGE3));
    if (!(mem_read8(ctx, o + GXTEXOBJ_FLAGS) & GXTEXOBJ_FLAG_NOT_CI)) {
        guest_call(ctx, mem_read32(ctx, gxd(ctx) + GXD_TLUT_REGION_CB), mem_read32(ctx, o + GXTEXOBJ_TLUT_NAME), gxd(ctx));
        const u32 t = ctx->gpr[3];
        reg_id(ctx, t + GXTLUTRGN_OBJ_FMT, GX_TEXMAP_REG_TLUT, id);
        bp_write(ctx, mem_read32(ctx, t + GXTLUTRGN_OBJ_FMT));
    }
    const u32 gx = gxd(ctx);
    mem_write32(ctx, gx + GXD_TIMAGE0 + 4 * id, mem_read32(ctx, o + GXTEXOBJ_IMAGE0));
    mem_write32(ctx, gx + GXD_TMODE0 + 4 * id, mem_read32(ctx, o));
    dirty(ctx, gx, 1);
    bp_sent(ctx, gx);
    port_frame_leave(ctx, 0x28);
}

/* GXLoadTexObj(obj, id) (original: 0x80336750): the TMEM region from the texture region callback
 * (__GXData +0x410), then GXLoadTexObjPreLoaded */
void port_GXLoadTexObj(CPUState* ctx) {
    const u32 o = ctx->gpr[3], id = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x18);
    mem_write32(ctx, f + 0x14, ctx->gpr[31]);
    mem_write32(ctx, f + 0x10, ctx->gpr[30]);
    guest_call(ctx, mem_read32(ctx, gxd(ctx) + GXD_TEX_REGION_CB), o, id, gxd(ctx));
    guest_call(ctx, PSO3_GXLoadTexObjPreLoaded, o, ctx->gpr[3], id);
    port_frame_leave(ctx, 0x18);
}

/* GXInitTlutObj(obj, lut, fmt, n) (original: 0x803367A4): +0 = fmt << 10; +4 = BP 0x64 | the
 * physical address >> 5; +8 = n (u16) */
void port_GXInitTlutObj(CPUState* ctx) {
    const u32 o = ctx->gpr[3];
    mem_write32(ctx, o, 0);
    mem_write32(ctx, o, setf(0, 0xC00, 0) | (ctx->gpr[5] << 10));
    u32 w = (mem_read32(ctx, o + GXTLUTOBJ_LOAD) & 0xFFE00000u) | ((ctx->gpr[4] >> 5) & 0x1FFFFFF);
    mem_write32(ctx, o + GXTLUTOBJ_LOAD, (w & 0x00FFFFFFu) | BP_TLUT_LOAD_SRC);
    mem_write16(ctx, o + GXTLUTOBJ_COUNT, (u16)ctx->gpr[6]);
}

/* GXLoadTlut(obj, name) (original: 0x803367EC): the region from the TLUT callback; the load
 * (BP obj +4, region +0) between two texture-state flushes; then obj +0 takes the region's TMEM
 * offset (bits 0-9) and the region keeps a copy of the object (+4 / +8 / +0xC) */
void port_GXLoadTlut(CPUState* ctx) {
    const u32 o = ctx->gpr[3], name = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x20);
    mem_write32(ctx, f + 0x1C, ctx->gpr[31]);
    mem_write32(ctx, f + 0x18, ctx->gpr[30]);
    guest_call(ctx, mem_read32(ctx, gxd(ctx) + GXD_TLUT_REGION_CB), name, name, gxd(ctx));
    const u32 rg = ctx->gpr[3];
    guest_call(ctx, PSO3___GXFlushTextureState);
    bp_write(ctx, mem_read32(ctx, o + GXTLUTOBJ_LOAD));
    bp_write(ctx, mem_read32(ctx, rg));
    guest_call(ctx, PSO3___GXFlushTextureState);
    mem_write32(ctx, o, (mem_read32(ctx, o) & ~0x3FFu) | (mem_read32(ctx, rg) & 0x3FF));
    mem_write32(ctx, rg + GXTLUTRGN_OBJ_FMT, mem_read32(ctx, o));
    mem_write32(ctx, rg + GXTLUTRGN_OBJ_LOAD, mem_read32(ctx, o + GXTLUTOBJ_LOAD));
    mem_write32(ctx, rg + GXTLUTRGN_OBJ_COUNT, mem_read32(ctx, o + GXTLUTOBJ_COUNT));
    port_frame_leave(ctx, 0x20);
}

/* GXInitTlutRegion(region, tmem, size) (original: 0x803369A8): BP 0x65 | (tmem - 0x80000) >> 9
 * | size << 10 */
void port_GXInitTlutRegion(CPUState* ctx) {
    const u32 rg = ctx->gpr[3];
    mem_write32(ctx, rg, 0);
    u32 w = setf(0, 0x3FF, 0) | ((ctx->gpr[4] - 0x80000) >> 9);
    w = setf(w, 0x1FFC00, 0) | (ctx->gpr[5] << 10);
    mem_write32(ctx, rg, (w & 0x00FFFFFFu) | BP_TLUT_LOAD_DST);
}

/* GXInvalidateTexAll() (original: 0x803369F0): BP 0x66001000 and 0x66001100 (invalidate both TMEM
 * halves) between two texture-state flushes */
void port_GXInvalidateTexAll(CPUState* ctx) {
    port_frame_enter(ctx, 8);
    guest_call(ctx, PSO3___GXFlushTextureState);
    bp_write(ctx, BP_TEX_INVALIDATE0);
    bp_write(ctx, BP_TEX_INVALIDATE1);
    guest_call(ctx, PSO3___GXFlushTextureState);
    port_frame_leave(ctx, 8);
}

/* GXSetTlutRegionCallback(cb) (original: 0x80336A4C): returns the previous one */
void port_GXSetTlutRegionCallback(CPUState* ctx) {
    const u32 at = gxd(ctx) + GXD_TLUT_REGION_CB, old = mem_read32(ctx, at);
    mem_write32(ctx, at, ctx->gpr[3]);
    ctx->gpr[3] = old; ctx->gpr[4] = at;
}

/* ---- fog, scissor, viewport, projection, display lists, lights ---- */

static u32 fbits(f32 v) { union { f32 f; u32 u; } x = { v }; return x.u; }
static f32 bitsf(u32 v) { union { u32 u; f32 f; } x = { v }; return x.f; }
static void put_f32_at(CPUState* ctx, u32 at, f32 v) { mem_write32(ctx, at, fbits(v)); }
static f64 fs(f64 a) { return (f64)(f32)a; }                              /* a single-precision result */
/* slw: a shift of 32-63 gives 0 */
static u32 slw(u32 v, u32 s) { s &= 0x3F; return s >= 32 ? 0 : v << s; }
/* a fog parameter float as the hardware's 20-bit form: sign, exponent, 11 mantissa bits */
static u32 fog_float(u32 bits) { return (bits >> 12) & 0xFFFFF; }

/* GXSetFog(type, f1 startz, f2 endz, f3 nearz, f4 farz, color*) (original: 0x80337B74). The
 * ortho types (type bit 3): a = (far - near) / (end - start), c = (start - near) / (end - start),
 * b_m = b_s = 0 (sent as the BP word 0). The perspective ones: A = far near / ((far - near)(end -
 * start)), B = far / (far - near), C = start / (end - start); B is normalised into 0.5 .. 1 by an
 * exponent n (halved while > 1, doubled while 0 < B < 0.5), b_s = n + 1, b_m = 8388638 B as an
 * unsigned, a = A / 2^(n + 1). A degenerate range (far == near or end == start) gives a = c = 0
 * (and B = 0.5, A = C = 0 for perspective). BP 0xEE = a, 0xEF = b_m, 0xF0 = b_s, 0xF1 = c | ortho
 * bit 20 | the function (type & 7) bits 21-23, 0xF2 = the colour RGB. */
void port_GXSetFog(CPUState* ctx) {
    const u32 type = ctx->gpr[3], col = ctx->gpr[4];
    const f64 startz = ctx->fpr[1], endz = ctx->fpr[2], nearz = ctx->fpr[3], farz = ctx->fpr[4];
    const u32 f = port_frame_enter(ctx, 0x48);
    for (u32 r = 28; r <= 31; r++) mem_write32(ctx, f + 0x38 + (r - 28) * 4, ctx->gpr[r]);
    const u32 ortho = (type >> 3) & 1, fsel = type & 7;
    u32 bm = 0, bs = 0;
    f32 a, c;
    if (ortho) {
        if (farz == nearz || endz == startz) a = c = r2f(ctx, R2_FOG_ZERO);
        else {
            const f64 k = fs((f64)r2f(ctx, R2_FOG_ONE) / fs(endz - startz));
            a = (f32)(k * fs(farz - nearz));
            c = (f32)(k * fs(startz - nearz));
        }
    } else {
        f64 A, B, C;
        if (farz == nearz || endz == startz) { A = (f64)r2f(ctx, R2_FOG_ZERO); B = (f64)r2f(ctx, R2_FOG_HALF); C = A; }
        else {
            const f64 fn = fs(farz - nearz), se = fs(endz - startz);
            B = fs(farz / fn);
            C = fs(startz / se);
            A = fs(fs(farz * nearz) / fs(fn * se));
        }
        s32 n = 0;
        const f64 half = (f64)r2f(ctx, R2_FOG_HALF);
        while (B > 1.0) { B = fs(B * half); n++; }                  /* lfd 1.0 (r2-0x29C8) */
        const f64 two = (f64)r2f(ctx, R2_FOG_TWO), zero = (f64)r2f(ctx, R2_FOG_ZERO);
        while (B > zero && B < 0.5) { B = fs(B * two); n--; }       /* lfd 0.5 (r2-0x29B8) */
        const u32 e = (u32)(n + 1);
        const u32 p = slw(1, e);
        mem_write32(ctx, f + STK_FOG_MAGIC, DOUBLE_MAGIC_HI); mem_write32(ctx, f + STK_FOG_MAGIC + 4, p ^ 0x80000000u);
        a = (f32)(A / fs((f64)(s32)p));
        c = (f32)C;
        ctx->fpr[1] = fs((f64)r2f(ctx, R2_FOG_BM_SCALE) * B); ctx->ps1[1] = ctx->fpr[1];
        put_f32_at(ctx, f + STK_FOG_C, c);
        put_f32_at(ctx, f + STK_FOG_A, a);
        guest_call(ctx, PSO3_cvt_fp2unsigned);
        bm = (ctx->gpr[3] & 0xFFFFFF) | BP_FOG_BM;
        bs = (e & 0xFFFFFF) | BP_FOG_BS;
    }
    put_f32_at(ctx, f + STK_FOG_C, c);
    put_f32_at(ctx, f + STK_FOG_A, a);
    bp_write(ctx, BP_FOG_A | fog_float(fbits(a)));
    bp_write(ctx, bm);
    bp_write(ctx, bs);
    bp_write(ctx, BP_FOG_C | (setf((ortho << 20) | fog_float(fbits(c)), 0xE00000, 0) | (fsel << 21)) & 0xFFFFFF);
    const u32 rgb = (mem_read8(ctx, col) << 16) | (mem_read8(ctx, col + 1) << 8) | mem_read8(ctx, col + 2);
    bp_write(ctx, BP_FOG_COLOR | rgb);
    bp_sent(ctx, gxd(ctx));
    port_frame_leave(ctx, 0x48);
}

/* GXSetFogRangeAdj(enable, center, table*) (original: 0x80337F58): with enable, BP 0xE9-0xED =
 * the ten u16 range factors in pairs (second << 12 | first); always BP 0xE8 = center + 342 |
 * enable bit 10 */
void port_GXSetFogRangeAdj(CPUState* ctx) {
    const u32 en = ctx->gpr[3], center = ctx->gpr[4] & 0xFFFF, t = ctx->gpr[5];
    if (en & 0xFF)
        for (u32 k = 0; k < 5; k++) {
            const u32 v = ((u32)mem_read16(ctx, t + 4 * k + 2) << 12) | (mem_read16(ctx, t + 4 * k) & 0xFFF);
            bp_write(ctx, ((BP_FOG_RANGE_TABLE0 + k) << 24) | (v & 0xFFFFFF));
        }
    const u32 v = setf(center + GX_SCISSOR_BIAS, 0x400, 0) | ((en << 10) & 0x3FC00);
    bp_write(ctx, BP_FOG_RANGE_CENTER | (v & 0xFFFFFF));
    bp_sent(ctx, gxd(ctx));
}

/* GXSetScissor(left, top, wd, ht) (original: 0x80338A1C): suScis0 = top + 342 | (left + 342) << 12,
 * suScis1 = the bottom-right corner (top + ht - 1, left + wd - 1, both + 342); BP both */
void port_GXSetScissor(CPUState* ctx) {
    const u32 gx = gxd(ctx), lf = ctx->gpr[3] + GX_SCISSOR_BIAS, tp = ctx->gpr[4] + GX_SCISSOR_BIAS;
    u32 s0 = setf(mem_read32(ctx, gx + GXD_SU_SCIS0), 0x7FF, 0) | tp;
    s0 = setf(s0, 0x7FF000, 0) | (lf << 12);
    u32 s1 = setf(mem_read32(ctx, gx + GXD_SU_SCIS1), 0x7FF, 0) | (tp + ctx->gpr[6] - 1);
    s1 = setf(s1, 0x7FF000, 0) | ((lf + ctx->gpr[5] - 1) << 12);
    mem_write32(ctx, gx + GXD_SU_SCIS0, s0);
    mem_write32(ctx, gx + GXD_SU_SCIS1, s1);
    bp_write(ctx, s0);
    bp_write(ctx, s1);
    bp_sent(ctx, gx);
}

/* GXGetScissor(*left, *top, *wd, *ht) (original: 0x80338AAC) */
void port_GXGetScissor(CPUState* ctx) {
    const u32 gx = gxd(ctx);
    const u32 s0 = mem_read32(ctx, gx + GXD_SU_SCIS0), s1 = mem_read32(ctx, gx + GXD_SU_SCIS1);
    const u32 l = (s0 >> 12) & 0x7FF, t = s0 & 0x7FF;
    mem_write32(ctx, ctx->gpr[3], l - GX_SCISSOR_BIAS);
    mem_write32(ctx, ctx->gpr[4], t - GX_SCISSOR_BIAS);
    mem_write32(ctx, ctx->gpr[5], ((s1 >> 12) & 0x7FF) - l + 1);
    mem_write32(ctx, ctx->gpr[6], (s1 & 0x7FF) - t + 1);
}

/* GXSetScissorBoxOffset(x, y) (original: 0x80338AF4): BP 0x59 = (x + 342) / 2 | (y + 342) / 2 << 10
 * (the halves as the original's shifts give them) */
void port_GXSetScissorBoxOffset(CPUState* ctx) {
    const u32 x = ctx->gpr[3] + GX_SCISSOR_BIAS, y = ctx->gpr[4] + GX_SCISSOR_BIAS;
    const u32 v = setf(x >> 1, 0xFFC00, 0) | ((y << 9) & 0xFFFFFC00u);
    bp_write(ctx, BP_SCISSOR_OFFSET | (v & 0xFFFFFF));
    bp_sent(ctx, gxd(ctx));
}

/* GXSetViewportJitter(f1 left, f2 top, f3 wd, f4 ht, f5 nearz, f6 farz, field) (original:
 * 0x803388BC): field 0 moves the viewport up half a line; the six values are kept in __GXData;
 * XF 0x101A (6 floats) = the scale (wd / 2, -ht / 2, (far - near) 16777215) and the offset
 * (left + wd / 2 + 342, top + ht / 2 + 342, far 16777215). The hook at 0x80338374 (an empty
 * function in this build) is called when __GXData +0x454 is set. f26-f31 are saved as the original. */
void port_GXSetViewportJitter(CPUState* ctx) {
    const f64 left = ctx->fpr[1], wd = ctx->fpr[3], ht = ctx->fpr[4], nearz = ctx->fpr[5], farz = ctx->fpr[6];
    f64 top = ctx->fpr[2];
    const u32 lr = ctx->lr, field = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x60);
    for (u32 r = 31, at = 0x58; r >= 26; r--, at -= 8) {
        union { f64 d; u64 u; } x = { ctx->fpr[r] };
        mem_write32(ctx, f + at, (u32)(x.u >> 32)); mem_write32(ctx, f + at + 4, (u32)x.u);
    }
    const f64 half = (f64)r2f(ctx, R2_VP_HALF);
    if (field == 0) top = fs(top - half);
    const f64 zmax = (f64)r2f(ctx, R2_VP_ZSCALE), off = (f64)r2f(ctx, R2_VP_OFFSET);
    const u32 gx = gxd(ctx);
    const f64 sx = fs(wd * half), hy = fs(ht * half);
    const f64 vals[6] = { left, top, wd, ht, nearz, farz };
    for (u32 i = 0; i < 6; i++) put_f32_at(ctx, gx + GXD_VP_LEFT + 4 * i, (f32)vals[i]);
    const f64 ox = fs(off + fs(left + sx)), oy = fs(off + fs(top + hy));
    const f64 sz_far = fs(zmax * farz), sy = fs(-ht * half);
    const f64 sz = fs(sz_far - fs(zmax * nearz));
    if (mem_read8(ctx, gx + GXD_VP_HOOK_ON)) {
        /* fadds f1 then fmr f1, f5 (ps0 only); lfs f2 (both halves) */
        ctx->fpr[1] = nearz; ctx->ps1[1] = fs(top + hy);
        ctx->fpr[2] = ctx->ps1[2] = (f64)bitsf(mem_read32(ctx, gx + GXD_VP_HOOK_ARG));
        guest_call(ctx, PSO3_GX_ViewportHook);
    }
    mem_write8(ctx, GX_FIFO, GX_CMD_LOAD_XF);
    mem_write32(ctx, GX_FIFO, XF_HDR(6, XF_VIEWPORT));
    const f64 out[6] = { sx, sy, sz, ox, oy, sz_far };
    for (u32 i = 0; i < 6; i++) mem_write32(ctx, GX_FIFO, fbits((f32)out[i]));
    mem_write16(ctx, gxd(ctx) + GXD_BP_SENT_NOT, 1);
    /* the scratch registers as the original leaves them (2026-11-19: card test, ports ON/OFF GX difference bisected
     * here; callers read leftovers): r0 = LR, r3 = __GXData, r4 = 0x50000, r5 = the FIFO page; f0 = zmax * near,
     * f7 = ht / 2, f8 = left + wd / 2, f9 = 342, f10 = -ht, f11 = 0.5; f1 / f2 = top + ht / 2 / top, or what the
     * viewport hook (an empty function) got */
    ctx->gpr[0] = lr;
    ctx->gpr[3] = gx;
    ctx->gpr[4] = 0x50000u;
    ctx->gpr[5] = GX_FIFO_PAST_END;
    /* single-precision ops and lfs write both paired-single halves, fneg / lfd only ps0: f26-f31 come back (lfd) with
     * their old ps0 but ps1 = the values computed into them here */
    ctx->fpr[0] = ctx->ps1[0] = fs(zmax * nearz);
    ctx->fpr[7] = ctx->ps1[7] = hy;
    ctx->fpr[8] = ctx->ps1[8] = fs(left + sx);
    ctx->fpr[9] = ctx->ps1[9] = off;
    ctx->fpr[10] = -ht;
    ctx->fpr[11] = ctx->ps1[11] = half;
    ctx->ps1[31] = sx; ctx->ps1[30] = sz_far; ctx->ps1[29] = sy;
    ctx->ps1[28] = sz; ctx->ps1[27] = ox; ctx->ps1[26] = oy;
    if (!mem_read8(ctx, gx + GXD_VP_HOOK_ON)) {
        ctx->fpr[1] = ctx->ps1[1] = fs(top + hy);
        ctx->fpr[2] = top;
        if (field == 0) ctx->ps1[2] = top;           /* fsubs only for field 0 */
    }
    port_frame_leave(ctx, 0x60);
}

/* GXSetViewport(...) (original: 0x803389C0): GXSetViewportJitter with field 1 */
void port_GXSetViewport(CPUState* ctx) {
    port_frame_enter(ctx, 8);
    ctx->gpr[3] = 1;
    guest_call(ctx, PSO3_GXSetViewportJitter, 1);
    port_frame_leave(ctx, 8);
}

/* GXGetViewportv(float[6]) (original: 0x803389E4) */
void port_GXGetViewportv(CPUState* ctx) {
    const u32 gx = gxd(ctx);
    for (u32 i = 0; i < 6; i++) mem_write32(ctx, ctx->gpr[3] + 4 * i, mem_read32(ctx, gx + GXD_VP_LEFT + 4 * i));
}

/* GXSetProjection(mtx, type) (original: 0x8033855C): the 6 values the hardware needs (m00, m02 or
 * for GX_ORTHOGRAPHIC (1) m03, m11, m12 or m13, m22, m23) and the type, kept in __GXData and sent
 * as XF 0x1020 (7 words) */
void port_GXSetProjection(CPUState* ctx) {
    const u32 m = ctx->gpr[3], type = ctx->gpr[4], gx = gxd(ctx);
    const int ortho = (s32)type == 1;
    const u32 src[6] = { 0, ortho ? 0xC : 8, 0x14, ortho ? 0x1C : 0x18, 0x28, 0x2C };
    mem_write32(ctx, gx + GXD_PROJ_TYPE, type);
    for (u32 i = 0; i < 6; i++) mem_write32(ctx, gx + GXD_PROJ_MTX + 4 * i, mem_read32(ctx, m + src[i]));
    mem_write8(ctx, GX_FIFO, GX_CMD_LOAD_XF);
    mem_write32(ctx, GX_FIFO, XF_HDR(7, XF_PROJECTION));
    for (u32 i = 0; i < 6; i++) mem_write32(ctx, GX_FIFO, mem_read32(ctx, gx + GXD_PROJ_MTX + 4 * i));
    mem_write32(ctx, GX_FIFO, mem_read32(ctx, gx + GXD_PROJ_TYPE));
    mem_write16(ctx, gx + GXD_BP_SENT_NOT, 1);
}

/* GXGetProjectionv(float[7]) (original: 0x803386D0): the type as a float, then the 6 values */
void port_GXGetProjectionv(CPUState* ctx) {
    const u32 p = ctx->gpr[3];
    const u32 f = leaf_frame_enter(ctx, 0x18);
    const u32 gx = gxd(ctx);
    put_f32_at(ctx, p, (f32)u32_single_at(ctx, f + STK_PROJV_MAGIC, mem_read32(ctx, gx + GXD_PROJ_TYPE)));
    for (u32 i = 0; i < 6; i++) mem_write32(ctx, p + 4 + 4 * i, mem_read32(ctx, gx + GXD_PROJ_MTX + 4 * i));
    ctx->gpr[1] += 0x18;
}

/* GXCallDisplayList(list, nbytes) (original: 0x80338378): the dirty state and, if nothing was sent,
 * a flush primitive first (as GXBegin); then the command 0x40 with the list's address and size */
void port_GXCallDisplayList(CPUState* ctx) {
    const u32 list = ctx->gpr[3], n = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x18);
    const u32 lr = ctx->lr, s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    mem_write32(ctx, f + 0x14, s31);
    mem_write32(ctx, f + 0x10, s30);
    /* registers as the original (2026-11-19, card test ON/OFF bisect): r31 = nbytes and r30 = list while the
     * callees run (they save them into their frames), r5 = __GXData, after it r0 = LR, r3 = the FIFO page */
    ctx->gpr[31] = n; ctx->gpr[30] = list;
    ctx->gpr[5] = gxd(ctx);
    if (mem_read32(ctx, gxd(ctx) + GXD_DIRTY_STATE)) guest_call(ctx, PSO3___GXSetDirtyState);
    if (mem_read32(ctx, gxd(ctx) + GXD_VNUM_NOT) == 0) guest_call(ctx, PSO3___GXSendFlushPrim);
    mem_write8(ctx, GX_FIFO, GX_CMD_CALL_DL);
    mem_write32(ctx, GX_FIFO, list);
    mem_write32(ctx, GX_FIFO, n);
    ctx->gpr[0] = lr; ctx->gpr[3] = GX_FIFO_PAST_END;
    ctx->gpr[30] = s30; ctx->gpr[31] = s31;
    port_frame_leave(ctx, 0x18);
}

/* GXLoadLightObjImm(light, id) (original: 0x80335BC8): XF 16 words at 0x600 + 16 log2(id) (the
 * light's slot): three reserved zeros, the colour (+0xC), then the 12 words from +0x10 (the
 * attenuation k0-k2, a0-a2, position, direction) as they are; bpSentNot = 1 */
void port_GXLoadLightObjImm(CPUState* ctx) {
    const u32 lt = ctx->gpr[3], id = ctx->gpr[4];
    u32 lz = 0; while (lz < 32 && !(id & (0x80000000u >> lz))) lz++;        /* cntlzw */
    const u32 slot = (((31 - lz) << 4) & 0x70) + XF_LIGHT_BASE;
    mem_write8(ctx, GX_FIFO, GX_CMD_LOAD_XF);
    mem_write32(ctx, GX_FIFO, slot | 0xF0000u);
    for (u32 k = 0; k < 3; k++) mem_write32(ctx, GX_FIFO, 0);
    mem_write32(ctx, GX_FIFO, mem_read32(ctx, lt + GXLIGHT_COLOR));
    for (u32 k = 0; k < 12; k++) mem_write32(ctx, GX_FIFO, mem_read32(ctx, lt + GXLIGHT_ANGLE_ATTN + 4 * k));
    mem_write16(ctx, gxd(ctx) + GXD_BP_SENT_NOT, 1);
    ctx->gpr[4] = GX_FIFO; ctx->gpr[6] = 0;
}

/* GXInitLightAttnK / GXInitLightPos / GXInitLightDir (the direction negated) / GXInitLightColor
 * (originals: 0x80335920, 0x80335B90, 0x80335BA0, 0x80335BBC) */
void port_GXInitLightAttnK(CPUState* ctx) { for (u32 i = 0; i < 3; i++) put_f32_at(ctx, ctx->gpr[3] + GXLIGHT_DIST_ATTN + 4 * i, (f32)ctx->fpr[1 + i]); }
void port_GXInitLightPos(CPUState* ctx) { for (u32 i = 0; i < 3; i++) put_f32_at(ctx, ctx->gpr[3] + GXLIGHT_POS + 4 * i, (f32)ctx->fpr[1 + i]); }
void port_GXInitLightDir(CPUState* ctx) { for (u32 i = 0; i < 3; i++) put_f32_at(ctx, ctx->gpr[3] + GXLIGHT_DIR + 4 * i, (f32)-ctx->fpr[1 + i]); }
void port_GXInitLightColor(CPUState* ctx) { mem_write32(ctx, ctx->gpr[3] + GXLIGHT_COLOR, mem_read32(ctx, ctx->gpr[4])); }

/* ---- indirect texturing, Z textures, the pixel format ---- */

/* GXSetTevIndirect(tev_stage, ind_stage, format, bias_sel, matrix_sel, wrap_s, wrap_t, add_prev,
 * utc_lod, alpha_sel) (original: 0x80336ED4; the last two on the stack): BP 0x10 + tev_stage =
 * ind_stage bits 0-1 | format 2-3 | bias 4-6 | alpha 7-8 | matrix 9-12 | wrap S 13-15 | T 16-18 |
 * utc_lod 19 | add_prev 20 (each ORed in unmasked, as the original) */
void port_GXSetTevIndirect(CPUState* ctx) {
    const u32 sp = ctx->gpr[1];
    const u32 utc = mem_read8(ctx, sp + STK_ARG9_UTC_LOD + 3), alpha = mem_read32(ctx, sp + STK_ARG10_ALPHA_SEL);
    leaf_frame_enter(ctx, 0x28);
    u32 v = setf(ctx->gpr[4], 0xC, 0) | (ctx->gpr[5] << 2);
    v = setf(v, 0x70, 0) | (ctx->gpr[6] << 4);
    v = setf(v, 0x180, 0) | (alpha << 7);
    v = setf(v, 0x1E00, 0) | (ctx->gpr[7] << 9);
    v = setf(v, 0xE000, 0) | (ctx->gpr[8] << 13);
    v = setf(v, 0x70000, 0) | (ctx->gpr[9] << 16);
    v = setf(v, 0x80000, 0) | (utc << 19);
    v = setf(v, 0x100000, 0) | ((ctx->gpr[10] << 20) & 0xFF00000);
    bp_write(ctx, ((ctx->gpr[3] + 0x10) << 24) | (v & 0xFFFFFF));
    bp_sent(ctx, gxd(ctx));
    ctx->gpr[1] = sp;
}

/* a TEV stage's indirect setup through GXSetTevIndirect, with utc_lod and alpha_sel 0 (the two
 * stack arguments in this frame) */
static void tev_indirect(CPUState* ctx, u32 size, u32 stage, u32 ind, u32 fmt, u32 bias, u32 mtx, u32 ws, u32 wt) {
    const u32 f = port_frame_enter(ctx, size);
    mem_write32(ctx, f + STK_ARG9_UTC_LOD, 0);
    mem_write32(ctx, f + STK_ARG10_ALPHA_SEL, 0);
    guest_call(ctx, PSO3_GXSetTevIndirect, stage, ind, fmt, bias, mtx, ws, wt, 0);
    port_frame_leave(ctx, size);
}
/* GXSetTevDirect(stage) (original: 0x80337388): no indirect texturing on the stage */
void port_GXSetTevDirect(CPUState* ctx) { tev_indirect(ctx, 0x18, ctx->gpr[3], 0, 0, 0, 0, 0, 0); }
/* GXSetTevIndWarp(stage, ind_stage, signed_offsets, replace_mode, matrix_sel) (original:
 * 0x803373D0): format 8 bits, bias GX_ITB_STU (7) for signed offsets, wrap GX_ITW_0 (6) on both
 * axes for replace mode */
void port_GXSetTevIndWarp(CPUState* ctx) {
    const u32 wrap = (ctx->gpr[6] & 0xFF) ? 6 : 0, bias = (ctx->gpr[5] & 0xFF) ? 7 : 0;
    tev_indirect(ctx, 0x20, ctx->gpr[3], ctx->gpr[4], 0, bias, ctx->gpr[7], wrap, wrap);
}

/* GXSetIndTexMtx(mtx_id, offset[2][3], scale_exp) (original: 0x80336F70): the matrix slot (ids
 * 1-3, 5-7, 9-11 -> 0-2; others 0) gets three BP registers 6 + 3 slot + column: the column's two
 * entries x 1024 as 11-bit integers (row 0 bits 0-10, row 1 bits 11-21) and 2 bits of scale_exp +
 * 17 (bits 22-23: bits 0-1, 2-3, 4-5 for the three columns) */
void port_GXSetIndTexMtx(CPUState* ctx) {
    const s32 id = (s32)ctx->gpr[3];
    const u32 m = ctx->gpr[4];
    const u32 f = leaf_frame_enter(ctx, 0x78);
    u32 slot = 0;
    if (id >= 1 && id <= 3) slot = id - 1;
    else if (id >= 5 && id <= 7) slot = id - 5;
    else if (id >= 9 && id <= 11) slot = id - 9;
    const u32 s = (u32)(s32)(s8)(ctx->gpr[5] + 0x11);
    const f64 k = (f64)r2f(ctx, R2_INDMTX_SCALE);
    for (u32 c = 0; c < 3; c++) {
        const u32 a = fctiwz_at(ctx, fs(k * (f64)bitsf(mem_read32(ctx, m + 4 * c))), f + 0x70 - 0x10 * c);
        const u32 b = fctiwz_at(ctx, fs(k * (f64)bitsf(mem_read32(ctx, m + 0xC + 4 * c))), f + 0x68 - 0x10 * c);
        u32 v = ((b << 11) & 0x3FF800) | (a & 0x7FF);
        v = setf(v, 0xC00000, ((s >> (2 * c)) << 22) & 0xC00000);
        bp_write(ctx, ((3 * slot + 6 + c) << 24) | (v & 0xFFFFFF));
    }
    bp_sent(ctx, gxd(ctx));
    ctx->gpr[1] += 0x78;
}

/* GXSetIndTexCoordScale(ind_stage, scale_s, scale_t) (original: 0x803370D0): stages 0 / 1 in
 * IndTexScale0 (BP 0x25), 2 / 3 in IndTexScale1 (BP 0x26): 4 bits each, the even stage bits 0-7,
 * the odd 8-15 */
void port_GXSetIndTexCoordScale(CPUState* ctx) {
    const s32 st = (s32)ctx->gpr[3];
    const u32 ss = ctx->gpr[4], tt = ctx->gpr[5], gx = gxd(ctx);
    if (st >= 0 && st < 4) {
        const u32 at = gx + (st < 2 ? GXD_IND_TEX_SCALE0 : GXD_IND_TEX_SCALE1), sh = (st & 1) ? 8 : 0;
        u32 v = setf(mem_read32(ctx, at), 0xFu << sh, 0) | (ss << sh);
        v = setf(v, 0xF0u << sh, 0) | (tt << (sh + 4));
        v = (v & 0xFFFFFF) | (st < 2 ? BP_IND_SCALE0 : BP_IND_SCALE1);
        mem_write32(ctx, at, v);
        bp_write(ctx, v);
    }
    bp_sent(ctx, gx);
}

/* GXSetIndTexOrder(ind_stage, coord, map) (original: 0x8033724C): iref - 3 bits map, 3 bits coord
 * per stage (stage 0 bits 0-5, 1 6-11, 2 12-17, 3 18-23); BP iref always; dirty bits 1 and 2 */
void port_GXSetIndTexOrder(CPUState* ctx) {
    const s32 st = (s32)ctx->gpr[3];
    const u32 gx = gxd(ctx), at = gx + GXD_IREF;
    if (st >= 0 && st < 4) {
        const u32 sh = 6 * (u32)st;
        u32 v = setf(mem_read32(ctx, at), 7u << sh, 0) | (ctx->gpr[5] << sh);
        v = setf(v, 0x38u << sh, 0) | (ctx->gpr[4] << (sh + 3));
        mem_write32(ctx, at, v);
    }
    bp_write(ctx, mem_read32(ctx, at));
    dirty(ctx, gx, 3);
    bp_sent(ctx, gx);
}

/* GXSetNumIndStages(n) (original: 0x80337360): gen mode bits 16-18 (ORed with (n << 16) &
 * 0xFF0000); dirty bits 2 and 4 */
void port_GXSetNumIndStages(CPUState* ctx) {
    const u32 gx = gxd(ctx);
    mem_write32(ctx, gx + GXD_GEN_MODE, setf(mem_read32(ctx, gx + GXD_GEN_MODE), 0x70000, 0) | ((ctx->gpr[3] << 16) & 0xFF0000));
    dirty(ctx, gx, 6);
}

/* GXSetZTexture(op, fmt, bias) (original: 0x803378E8): BP 0xF4 = bias; BP 0xF5 = the Z format
 * (GX_TF_Z8 0, Z16 1, Z24X8 and others 2) | op << 2 */
void port_GXSetZTexture(CPUState* ctx) {
    const s32 fmt = (s32)ctx->gpr[4];
    const u32 z = fmt == GX_TF_Z8 ? 0 : fmt == GX_TF_Z16 ? 1 : 2;
    bp_write(ctx, BP_ZTEX_BIAS | (ctx->gpr[5] & 0xFFFFFF));
    bp_write(ctx, BP_ZTEX_OP | ((setf(z, 0xC, 0) | (ctx->gpr[3] << 2)) & 0xFFFFFF));
    bp_sent(ctx, gxd(ctx));
}

/* GXSetPixelFmt(pix_fmt, z_fmt) (original: 0x80338170): the PE control's pixel format (the
 * hardware value from GX_PIXEL_FMT_HW) bits 0-2 and Z format 3-5; sent, with the gen mode's
 * multisample bit 9 (GX_PF_RGB565_Z16 = 2) marked dirty, only when it changed; for the YUV
 * formats (hardware 4) cmode1 bits 9-10 = pix_fmt - 4 (BP 0x42) */
void port_GXSetPixelFmt(CPUState* ctx) {
    const u32 pix = ctx->gpr[3], gx = gxd(ctx);
    const u32 hw = mem_read32(ctx, GX_PIXEL_FMT_HW + 4 * pix);
    const u32 old = mem_read32(ctx, gx + GXD_PE_CTRL);
    u32 pe = setf(old, 7, 0) | hw;
    pe = setf(pe, 0x38, 0) | (ctx->gpr[4] << 3);
    mem_write32(ctx, gx + GXD_PE_CTRL, pe);
    if (old != pe) {
        bp_write(ctx, pe);
        const u32 ms = (s32)pix == 2 ? 1 : 0;
        mem_write32(ctx, gx + GXD_GEN_MODE, setf(mem_read32(ctx, gx + GXD_GEN_MODE), 0x200, 0) | ((ms << 9) & 0x1FE00));
        dirty(ctx, gx, 4);
    }
    if (hw == 4) {
        u32 c1 = setf(mem_read32(ctx, gx + GXD_CMODE1), 0x600, ((pix - 4) << 9) & 0x600);
        c1 = (c1 & 0xFFFFFF) | BP_CMODE1;
        mem_write32(ctx, gx + GXD_CMODE1, c1);
        bp_write(ctx, c1);
    }
    bp_sent(ctx, gx);
}

/* ---- the EFB copies: display (to the XFB) and texture ---- */

/* a copy source: +0 = BP `src_reg` | left | top << 10, +4 = BP `size_reg` | wd - 1 | (ht - 1) << 10
 * (both words built from 0, the fields ORed in as the original) */
static void copy_src(CPUState* ctx, u32 at) {
    const u32 left = ctx->gpr[3] & 0xFFFF, top = ctx->gpr[4], wd = ctx->gpr[5] & 0xFFFF, ht = ctx->gpr[6] & 0xFFFF;
    u32 s = left;
    s = setf(s, 0xFFC00, 0) | ((top << 10) & 0x3FFFC00);
    mem_write32(ctx, at, (s & 0xFFFFFF) | BP_COPY_SRC);
    u32 z = wd - 1;
    z = setf(z, 0xFFC00, 0) | ((ht - 1) << 10);
    mem_write32(ctx, at + 4, (z & 0xFFFFFF) | BP_COPY_SIZE);
}
/* GXSetDispCopySrc / GXSetTexCopySrc(left, top, wd, ht) (originals: 0x80334D24, 0x80334DB4): kept
 * in cpDispSrc / cpDispSize (cpTexSrc / cpTexSize) for the next copy */
void port_GXSetDispCopySrc(CPUState* ctx) { copy_src(ctx, gxd(ctx) + GXD_CP_DISP_SRC); }
void port_GXSetTexCopySrc(CPUState* ctx) { copy_src(ctx, gxd(ctx) + GXD_CP_TEX_SRC); }

/* GXSetDispCopyDst(wd, ht) (original: 0x80334E44): cpDispStride = BP 0x4D | the stride in 32-byte
 * units (wd * 2 / 32) */
void port_GXSetDispCopyDst(CPUState* ctx) {
    const u32 v = (u32)((s32)((ctx->gpr[3] << 1) & 0xFFFE) >> 5);
    mem_write32(ctx, gxd(ctx) + GXD_CP_DISP_STRIDE, (v & 0xFFFFFF) | BP_COPY_STRIDE);
}

/* the tile shifts (log2 width, log2 height) of the texture formats 0-0x3C (__GetImageTileCount's
 * jump table) */
static const u8 COPY_TILES[0x3D][2] = {
    {3,3},{3,2},{3,2},{2,2},{2,2},{2,2},{2,2},{0,0},{3,3},{3,2},{2,2},{0,0},{0,0},{0,0},{3,3},{0,0},
    {0,0},{3,2},{0,0},{2,2},{0,0},{0,0},{2,2},{0,0},{0,0},{0,0},{0,0},{0,0},{0,0},{0,0},{0,0},{0,0},
    {3,3},{0,0},{3,2},{2,2},{0,0},{0,0},{0,0},{3,2},{3,2},{3,2},{3,2},{2,2},{2,2},{0,0},{0,0},{0,0},
    {3,3},{0,0},{0,0},{0,0},{0,0},{0,0},{0,0},{0,0},{0,0},{3,2},{3,2},{0,0},{2,2},
};
/* __GetImageTileCount(fmt, wd, ht, *rowTiles, *colTiles, *cmpTiles) (original: 0x80336098): the
 * tiles across and down (a 0 size counts as 1), and 2 planes for GX_TF_RGBA8 / GX_TF_Z24X8 */
void port___GetImageTileCount(CPUState* ctx) {
    const u32 fmt = ctx->gpr[3];
    u32 w = ctx->gpr[4], h = ctx->gpr[5];
    const u32 tx = fmt <= 0x3C ? COPY_TILES[fmt][0] : 0, ty = fmt <= 0x3C ? COPY_TILES[fmt][1] : 0;
    if (!(w & 0xFFFF)) w = 1;
    if (!(h & 0xFFFF)) h = 1;
    mem_write32(ctx, ctx->gpr[6], (u32)((s32)((w & 0xFFFF) + (1u << tx) - 1) >> tx));
    mem_write32(ctx, ctx->gpr[7], (u32)((s32)((h & 0xFFFF) + (1u << ty) - 1) >> ty));
    mem_write32(ctx, ctx->gpr[8], ((s32)fmt == 6 || (s32)fmt == 0x16) ? 2 : 1);
}

/* GXSetTexCopyDst(wd, ht, fmt, mipmap) (original: 0x80334E80): cpTex - the texture format (bit 3 of
 * fmt & 0xF, GX_TF_Z16 as 0xB; bits 4-6 the low 3 bits), the "intensity" bits 15-16 (both for
 * GX_CTF_R4 0x26 and formats 0-3, else bit 16), the mipmap box filter bit 9; cpTexZ = a Z format
 * (fmt bit 4); cpTexStride = BP 0x4D | the row tiles x planes */
void port_GXSetTexCopyDst(CPUState* ctx) {
    const u32 wd = ctx->gpr[3], ht = ctx->gpr[4], fmt = ctx->gpr[5], mip = ctx->gpr[6];
    const u32 f = port_frame_enter(ctx, 0x30);
    mem_write32(ctx, f + 0x2C, ctx->gpr[31]);
    mem_write32(ctx, f + 0x28, ctx->gpr[30]);
    u32 pf = (s32)fmt == GX_TF_Z16 ? 0xB : fmt & 0xF;
    u32 gx = gxd(ctx);
    mem_write8(ctx, gx + GXD_CP_TEX_Z, 0);
    const s32 sf = (s32)fmt;
    const int intensity = sf == 0x26 || (sf >= 0 && sf < 4);
    mem_write32(ctx, gx + GXD_CP_TEX, setf(mem_read32(ctx, gx + GXD_CP_TEX), 0x18000, intensity ? 0x18000 : 0x10000));
    mem_write8(ctx, gx + GXD_CP_TEX_Z, (fmt & 0x10) ? 1 : 0);
    mem_write32(ctx, gx + GXD_CP_TEX, setf(mem_read32(ctx, gx + GXD_CP_TEX), 8, pf & 8));
    guest_call(ctx, PSO3___GetImageTileCount, fmt, wd, ht, f + STK_TILES_ROW, f + STK_TILES_COL, f + STK_TILES_PLANES);
    pf &= 7;
    gx = gxd(ctx);
    const u32 stride = mem_read32(ctx, f + STK_TILES_ROW) * mem_read32(ctx, f + STK_TILES_PLANES);
    mem_write32(ctx, gx + GXD_CP_TEX_STRIDE, (stride & 0xFFFFFF) | BP_COPY_STRIDE);
    u32 c = setf(mem_read32(ctx, gx + GXD_CP_TEX), 0x200, (mip << 9) & 0x1FE00);
    c = setf(c, 0x70, 0) | (pf << 4);
    mem_write32(ctx, gx + GXD_CP_TEX, c);
    port_frame_leave(ctx, 0x30);
}

/* GXSetDispCopyYScale(f1 vscale) (original: 0x8033529C): BP 0x4E = 256 / vscale (9 bits); cpDisp
 * bit 10 = scaling on (not 256); returns the XFB height the copy will give: (EFB height * 256 /
 * the scale) + 1, plus one more for some fractional scales above 128 (when the height divides by
 * the scale's odd part), at most 1024 */
void port_GXSetDispCopyYScale(CPUState* ctx) {
    port_frame_enter(ctx, 8);
    ctx->fpr[1] = fs((f64)r2f(ctx, R2_YSCALE_ONE) / ctx->fpr[1]); ctx->ps1[1] = ctx->fpr[1];
    guest_call(ctx, PSO3_cvt_fp2unsigned);
    const u32 sc = ctx->gpr[3] & 0x1FF, gx = gxd(ctx);
    bp_write(ctx, BP_COPY_YSCALE | sc);
    bp_sent(ctx, gx);
    mem_write32(ctx, gx + GXD_CP_DISP, setf(mem_read32(ctx, gx + GXD_CP_DISP), 0x400, ((u32)(sc != 0x100) << 10) & 0x3FC00));
    const u32 size = mem_read32(ctx, gx + GXD_CP_DISP_SRC + 4);
    const u32 ht = ((size >> 10) & 0x3FF) + 1;
    u32 out = (sc ? ((size >> 2) & 0x3FF00) / sc : 0) + 1;
    if (sc > 0x80 && sc < 0x100) {
        u32 odd = sc;
        while (!(odd & 1)) odd >>= 1;
        if (ht % odd == 0) out++;
    }
    ctx->gpr[3] = out > 0x400 ? 0x400 : out;
    port_frame_leave(ctx, 8);
}

/* GXSetCopyClear(color*, z) (original: 0x80335364): BP 0x4F = alpha << 8 | red, 0x50 = green << 8 |
 * blue, 0x51 = z */
void port_GXSetCopyClear(CPUState* ctx) {
    const u32 c = ctx->gpr[3];
    bp_write(ctx, BP_COPY_CLEAR_AR | (((mem_read8(ctx, c + 3) << 8) | mem_read8(ctx, c)) & 0xFFFFFF));
    bp_write(ctx, BP_COPY_CLEAR_GB | (((mem_read8(ctx, c + 1) << 8) | mem_read8(ctx, c + 2)) & 0xFFFFFF));
    bp_write(ctx, BP_COPY_CLEAR_Z | (ctx->gpr[4] & 0xFFFFFF));
    bp_sent(ctx, gxd(ctx));
}

/* GXSetCopyFilter(aa, sample_pattern[12][2], vf, vfilter[7]) (original: 0x803353CC): BP 0x01-0x04
 * = the 12 sample points' 4-bit offsets, six per register (or 0x666666 each without antialiasing);
 * BP 0x53 / 0x54 = the 7 vertical filter taps, 6 bits each (or 0x595000 / 0x000015, the default
 * filter, without vf) */
void port_GXSetCopyFilter(CPUState* ctx) {
    const u32 aa = ctx->gpr[3] & 0xFF, sp = ctx->gpr[4], vf = ctx->gpr[5] & 0xFF, vt = ctx->gpr[6];
    const u32 f = leaf_frame_enter(ctx, 0x50);
    for (u32 r = 23; r <= 31; r++) mem_write32(ctx, f + 0x2C + (r - 23) * 4, ctx->gpr[r]);   /* stmw r23 */
    for (u32 k = 0; k < 4; k++) {
        u32 v = 0x666666;
        if (aa) { v = 0; for (u32 i = 0; i < 6; i++) v |= (mem_read8(ctx, sp + 6 * k + i) & 0xFu) << (4 * i); }
        bp_write(ctx, ((k + 1) << 24) | v);
    }
    u32 r53 = 0x53595000u, r54 = 0x54000015u;
    if (vf) {
        u32 a = setf(0x53000000u | mem_read8(ctx, vt), 0xFC0, 0) | (mem_read8(ctx, vt + 1) << 6);
        a = setf(a, 0x3F000, 0) | (mem_read8(ctx, vt + 2) << 12);
        r53 = setf(a, 0xFC0000, 0) | (mem_read8(ctx, vt + 3) << 18);
        u32 b = setf(0x54000000u | mem_read8(ctx, vt + 4), 0xFC0, 0) | (mem_read8(ctx, vt + 5) << 6);
        r54 = setf(b, 0x3F000, 0) | (mem_read8(ctx, vt + 6) << 12);
    }
    bp_write(ctx, r53);
    bp_write(ctx, r54);
    bp_sent(ctx, gxd(ctx));
    ctx->gpr[1] += 0x50;
}

/* the copy's clear pass: Z test always / write on (zmode | 0xF) and colour / alpha blending off
 * (cmode0 & ~3) while the EFB is cleared; the shadows restore them afterwards */
static void copy_clear_state(CPUState* ctx, u32 gx) {
    bp_write(ctx, mem_read32(ctx, gx + GXD_ZMODE) | 0xF);
    bp_write(ctx, mem_read32(ctx, gx + GXD_CMODE0) & ~3u);
}
/* the copy command itself: the source, size and stride, the destination (BP 0x4B, address >> 5),
 * then the copy register (cpDisp / cpTex: clear bit 11, bit 14 = to the XFB) BP 0x52 */
static void copy_execute(CPUState* ctx, u32 gx, u32 src, u32 cpreg, u32 dest, u32 clear, int to_xfb) {
    bp_write(ctx, mem_read32(ctx, gx + src));
    bp_write(ctx, mem_read32(ctx, gx + src + 4));
    bp_write(ctx, mem_read32(ctx, gx + src + 8));
    bp_write(ctx, BP_COPY_DEST | ((dest >> 5) & 0xFFFFFF));
    u32 c = setf(mem_read32(ctx, gx + cpreg), 0x800, (clear << 11) & 0x7F800);
    c = setf(c, 0x4000, to_xfb ? 0x4000 : 0);
    c = (c & 0xFFFFFF) | BP_COPY_CMD;
    mem_write32(ctx, gx + cpreg, c);
    bp_write(ctx, c);
    if (clear & 0xFF) {
        bp_write(ctx, mem_read32(ctx, gx + GXD_ZMODE));
        bp_write(ctx, mem_read32(ctx, gx + GXD_CMODE0));
    }
}

/* GXCopyDisp(dest, clear) (original: 0x80335610): the EFB to the XFB at dest; with clear (or the
 * Z24 pixel format, hardware 3) and the PE control's Z-before-texture bit 6 set, that bit is
 * dropped for the copy and restored after */
void port_GXCopyDisp(CPUState* ctx) {
    const u32 dest = ctx->gpr[3], clear = ctx->gpr[4];
    const u32 gx = gxd(ctx);
    if (clear & 0xFF) copy_clear_state(ctx, gx);
    int pe_changed = 0;
    const u32 pe = mem_read32(ctx, gx + GXD_PE_CTRL);
    if (((clear & 0xFF) || (pe & 7) == 3) && ((pe >> 6) & 1) == 1) { bp_write(ctx, pe & ~0x40u); pe_changed = 1; }
    copy_execute(ctx, gx, GXD_CP_DISP_SRC, GXD_CP_DISP, dest, clear, 1);
    if (pe_changed) bp_write(ctx, mem_read32(ctx, gx + GXD_PE_CTRL));
    bp_sent(ctx, gx);
}

/* GXCopyTex(dest, clear) (original: 0x8033576C): the EFB to a texture at dest; a Z texture copy
 * (cpTexZ) switches the PE to the Z format 3 for the copy, and the Z-before-texture bit is dropped
 * as for GXCopyDisp; the shadow PE control is sent again afterwards */
void port_GXCopyTex(CPUState* ctx) {
    const u32 dest = ctx->gpr[3], clear = ctx->gpr[4];
    const u32 gx = gxd(ctx);
    if (clear & 0xFF) copy_clear_state(ctx, gx);
    int pe_changed = 0;
    u32 pe = mem_read32(ctx, gx + GXD_PE_CTRL);
    if (mem_read8(ctx, gx + GXD_CP_TEX_Z) && (pe & 7) != 3) { pe = (pe & ~7u) | 3; pe_changed = 1; }
    if (((clear & 0xFF) || (pe & 7) == 3) && ((pe >> 6) & 1) == 1) { pe_changed = 1; pe &= ~0x40u; }
    if (pe_changed) bp_write(ctx, pe);
    copy_execute(ctx, gx, GXD_CP_TEX_SRC, GXD_CP_TEX, dest, clear, 0);
    if (pe_changed) bp_write(ctx, mem_read32(ctx, gx + GXD_PE_CTRL));
    bp_sent(ctx, gx);
}

/* ---- the remaining state setters. Ghidra has most of these unnamed: their names are the
 * SDK's, matched by what they write (FLAGGED: inferred) ---- */

/* GXSetPointSize(size, texOffsets) (original: 0x80334AB4): lpSize bits 8-15 / 19-21 (ORed in) */
void port_GXSetPointSize(CPUState* ctx) {
    const u32 gx = gxd(ctx);
    u32 lp = setf(mem_read32(ctx, gx + GXD_LP_SIZE), 0xFF00, (ctx->gpr[3] << 8) & 0xFF00);
    mem_write32(ctx, gx + GXD_LP_SIZE, lp);
    lp = setf(lp, 0x380000, 0) | (ctx->gpr[4] << 19);
    mem_write32(ctx, gx + GXD_LP_SIZE, lp);
    bp_write(ctx, lp);
    bp_sent(ctx, gx);
}

/* GXEnableTexOffsets(coord, line_enable, point_enable) (original: 0x80334AFC): suTs0[coord] bit 18
 * = line, bit 19 = point (as (x << n) & 0xFF << n, as the original) */
void port_GXEnableTexOffsets(CPUState* ctx) {
    const u32 gx = gxd(ctx), at = gx + GXD_SU_TS0 + 4 * ctx->gpr[3];
    u32 v = setf(mem_read32(ctx, at), 0x40000, 0) | ((ctx->gpr[4] << 18) & 0x3FC0000);
    v = setf(v, 0x80000, 0) | ((ctx->gpr[5] << 19) & 0x7F80000);
    mem_write32(ctx, at, v);
    bp_write(ctx, v);
    bp_sent(ctx, gx);
}

/* GXSetCoPlanar(enable) (original: 0x80334BA4): gen mode bit 19; BP 0xFE080000 (the mask: only
 * that bit) then the gen mode. bpSentNot is not touched. */
void port_GXSetCoPlanar(CPUState* ctx) {
    const u32 gx = gxd(ctx);
    mem_write32(ctx, gx + GXD_GEN_MODE, setf(mem_read32(ctx, gx + GXD_GEN_MODE), 0x80000, 0) | ((ctx->gpr[3] << 19) & 0x7F80000));
    bp_write(ctx, BP_MASK_COPLANAR);
    bp_write(ctx, mem_read32(ctx, gx + GXD_GEN_MODE));
}

/* GXSetDispCopyFrame2Field(mode) (original: 0x80334FD4): cpDisp bits 12-13 = mode; cpTex's cleared */
void port_GXSetDispCopyFrame2Field(CPUState* ctx) {
    const u32 gx = gxd(ctx);
    mem_write32(ctx, gx + GXD_CP_DISP, setf(mem_read32(ctx, gx + GXD_CP_DISP), 0x3000, 0) | (ctx->gpr[3] << 12));
    mem_write32(ctx, gx + GXD_CP_TEX, setf(mem_read32(ctx, gx + GXD_CP_TEX), 0x3000, 0));
}

/* GXSetCopyClamp(clamp) (original: 0x80334FFC): cpDisp and cpTex bit 0 = clamp top (bit 0 of
 * clamp), bit 1 = clamp bottom (bit 1) */
void port_GXSetCopyClamp(CPUState* ctx) {
    const u32 gx = gxd(ctx), c = ctx->gpr[3];
    const u32 top = (c & 1) == 1 ? 1 : 0, bottom = (c & 2) == 2 ? 2 : 0;
    for (u32 k = 0; k < 2; k++) {
        const u32 at = gx + (k ? GXD_CP_TEX : GXD_CP_DISP);
        mem_write32(ctx, at, setf(setf(mem_read32(ctx, at), 1, top), 2, bottom));
    }
}

/* GXSetDispCopyGamma(gamma) (original: 0x803355F4): cpDisp bits 7-8 */
void port_GXSetDispCopyGamma(CPUState* ctx) {
    const u32 at = gxd(ctx) + GXD_CP_DISP;
    mem_write32(ctx, at, setf(mem_read32(ctx, at), 0x180, 0) | (ctx->gpr[3] << 7));
}

/* GXClearBoundingBox() (original: 0x803358E8): BP 0x550003FF, 0x560003FF */
void port_GXClearBoundingBox(CPUState* ctx) {
    bp_write(ctx, BP_BBOX_CLEAR0);
    bp_write(ctx, BP_BBOX_CLEAR1);
    bp_sent(ctx, gxd(ctx));
}

/* GXSetTexRegionCallback(cb) (original: 0x80336A38): returns the previous one */
void port_GXSetTexRegionCallback(CPUState* ctx) {
    const u32 at = gxd(ctx) + GXD_TEX_REGION_CB, old = mem_read32(ctx, at);
    mem_write32(ctx, at, ctx->gpr[3]);
    ctx->gpr[3] = old;
}

/* a cmode0 bit: BP, then the shadow */
static void cmode0_bit(CPUState* ctx, u32 bit) {
    const u32 gx = gxd(ctx);
    const u32 c = setf(mem_read32(ctx, gx + GXD_CMODE0), 1u << bit, (ctx->gpr[3] << bit) & (1u << bit));
    bp_write(ctx, c);
    mem_write32(ctx, gx + GXD_CMODE0, c);
    bp_sent(ctx, gx);
}
/* GXSetAlphaUpdate(enable) / GXSetDither(enable) (originals: 0x803380D8, 0x80338258): cmode0 bit 4 / 2 */
void port_GXSetAlphaUpdate(CPUState* ctx) { cmode0_bit(ctx, 4); }
void port_GXSetDither(CPUState* ctx) { cmode0_bit(ctx, 2); }

/* GXSetDstAlpha(enable, alpha) (original: 0x80338284): cmode1 bits 0-7 = alpha, bit 8 = enable */
void port_GXSetDstAlpha(CPUState* ctx) {
    const u32 gx = gxd(ctx);
    u32 c = setf(mem_read32(ctx, gx + GXD_CMODE1), 0xFF, ctx->gpr[4] & 0xFF);
    c = setf(c, 0x100, ((ctx->gpr[3] & 0xFF) << 8) & 0x100);
    bp_write(ctx, c);
    mem_write32(ctx, gx + GXD_CMODE1, c);
    bp_sent(ctx, gx);
}

/* GXSetFieldMask(odd, even) (original: 0x803382C0): BP 0x44 = even bit 0 | odd bit 1 */
void port_GXSetFieldMask(CPUState* ctx) {
    const u32 v = setf(ctx->gpr[4] & 0xFF, 2, 0) | ((ctx->gpr[3] << 1) & 0x1FE);
    bp_write(ctx, BP_FIELD_MASK | (v & 0xFFFFFF));
    bp_sent(ctx, gxd(ctx));
}

/* GXSetFieldMode(field_mode, half_aspect_ratio) (original: 0x803382F8): lpSize bit 22 = half aspect
 * (BP), then BP 0x68 = field mode, between two texture-state flushes */
void port_GXSetFieldMode(CPUState* ctx) {
    const u32 mode = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x20);
    for (u32 r = 29; r <= 31; r++) mem_write32(ctx, f + 0x14 + (r - 29) * 4, ctx->gpr[r]);
    const u32 gx = gxd(ctx);
    mem_write32(ctx, gx + GXD_LP_SIZE, setf(mem_read32(ctx, gx + GXD_LP_SIZE), 0x400000, 0) | ((ctx->gpr[4] << 22) & 0x3FC00000));
    bp_write(ctx, mem_read32(ctx, gx + GXD_LP_SIZE));
    guest_call(ctx, PSO3___GXFlushTextureState);
    bp_write(ctx, BP_FIELD_MODE | (mode & 0xFF));
    guest_call(ctx, PSO3___GXFlushTextureState);
    port_frame_leave(ctx, 0x20);
}

/* GXSetClipMode(mode) (original: 0x80338B34): XF 0x1005; bpSentNot = 1 */
void port_GXSetClipMode(CPUState* ctx) {
    xf_write1(ctx, XF_CLIP_MODE, ctx->gpr[3]);
    mem_write16(ctx, gxd(ctx) + GXD_BP_SENT_NOT, 1);
}

/* the TEV konstant selects of a stage: ksel[stage / 2], odd stages in the upper field */
static void tev_ksel(CPUState* ctx, u32 even_shift, u32 odd_shift) {
    const s32 stage = (s32)ctx->gpr[3];
    const u32 gx = gxd(ctx), at = gx + GXD_TEV_KSEL + 4 * (u32)(stage >> 1);
    const u32 s = (stage & 1) ? odd_shift : even_shift;
    mem_write32(ctx, at, setf(mem_read32(ctx, at), 0x1Fu << s, 0) | (ctx->gpr[4] << s));
    bp_write(ctx, mem_read32(ctx, at));
    bp_sent(ctx, gx);
}
/* GXSetTevKColorSel / GXSetTevKAlphaSel(stage, sel) (originals: 0x803376D0, 0x8033773C): the
 * stage's 5-bit colour / alpha konstant select (bits 4-8 / 9-13 for even stages, 14-18 / 19-23 odd) */
void port_GXSetTevKColorSel(CPUState* ctx) { tev_ksel(ctx, 4, 14); }
void port_GXSetTevKAlphaSel(CPUState* ctx) { tev_ksel(ctx, 9, 19); }

/* GXSetProjectionv(float[7]) (original: 0x80338610): the type (p[0] as an unsigned) and the 6 values,
 * as GXSetProjection keeps and sends them */
void port_GXSetProjectionv(CPUState* ctx) {
    const u32 p = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x18);
    mem_write32(ctx, f + 0x14, ctx->gpr[31]);
    ctx->fpr[1] = (f64)bitsf(mem_read32(ctx, p)); ctx->ps1[1] = ctx->fpr[1];
    guest_call(ctx, PSO3_cvt_fp2unsigned);
    const u32 gx = gxd(ctx);
    mem_write32(ctx, gx + GXD_PROJ_TYPE, ctx->gpr[3]);
    for (u32 i = 0; i < 6; i++) mem_write32(ctx, gx + GXD_PROJ_MTX + 4 * i, mem_read32(ctx, p + 4 + 4 * i));
    mem_write8(ctx, GX_FIFO, GX_CMD_LOAD_XF);
    mem_write32(ctx, GX_FIFO, XF_HDR(7, XF_PROJECTION));
    for (u32 i = 0; i < 6; i++) mem_write32(ctx, GX_FIFO, mem_read32(ctx, gx + GXD_PROJ_MTX + 4 * i));
    mem_write32(ctx, GX_FIFO, mem_read32(ctx, gx + GXD_PROJ_TYPE));
    mem_write16(ctx, gx + GXD_BP_SENT_NOT, 1);
    port_frame_leave(ctx, 0x18);
}

/* GXFlush() (original: 0x80334294): the dirty state, 32 zero bytes (pushes the write-gather pipe
 * out), PPCSync */
void port_GXFlush(CPUState* ctx) {
    port_frame_enter(ctx, 8);
    if (mem_read32(ctx, gxd(ctx) + GXD_DIRTY_STATE)) guest_call(ctx, PSO3___GXSetDirtyState);
    for (u32 k = 0; k < 8; k++) mem_write32(ctx, GX_FIFO, 0);
    guest_call(ctx, PSO3_PPCSync);
    port_frame_leave(ctx, 8);
}

/* ---- GX initialisation and the pixel-engine pokes ---- */

/* the pixel engine's control registers (u16, through the pointer GX_PE_REGS_PTR: +0 Z config,
 * +2 blend / colour config, +4 destination alpha, +6 alpha compare, +8 alpha read). The GXPoke*
 * functions write them directly (for CPU access to the EFB), bypassing the FIFO. Names FLAGGED:
 * Ghidra has them unnamed; matched to the SDK by the register each writes. */
static u32 pe_reg(CPUState* ctx, u32 off) { return mem_read32(ctx, GX_PE_REGS_PTR) + off; }

/* GXPokeAlphaMode(func, threshold) (original: 0x80334500) */
void port_GXPokeAlphaMode(CPUState* ctx) {
    mem_write16(ctx, pe_reg(ctx, GXPE_ALPHA_COMPARE), (u16)(((ctx->gpr[3] << 8) & 0xFFFFFF00u) | (ctx->gpr[4] & 0xFF)));
}
/* GXPokeAlphaRead(mode) (original: 0x80334514): bit 2 always set */
void port_GXPokeAlphaRead(CPUState* ctx) { mem_write16(ctx, pe_reg(ctx, GXPE_ALPHA_READ), (u16)(setf(ctx->gpr[3], 4, 4))); }
/* a bit of the blend register (+2): (x << bit) & (0xFF << bit) ORed into the cleared bit */
static void pe_blend_bit(CPUState* ctx, u32 bit) {
    const u32 at = pe_reg(ctx, GXPE_BLEND);
    mem_write16(ctx, at, (u16)(setf(mem_read16(ctx, at), 1u << bit, 0) | ((ctx->gpr[3] << bit) & (0xFFu << bit))));
}
/* GXPokeAlphaUpdate / GXPokeColorUpdate / GXPokeDither(enable) (originals: 0x80334528, 0x803345CC,
 * 0x803345FC): bits 4 / 3 / 2 */
void port_GXPokeAlphaUpdate(CPUState* ctx) { pe_blend_bit(ctx, 4); }
void port_GXPokeColorUpdate(CPUState* ctx) { pe_blend_bit(ctx, 3); }
void port_GXPokeDither(CPUState* ctx) { pe_blend_bit(ctx, 2); }

/* GXPokeBlendMode(type, src, dst, op) (original: 0x80334544): as GXSetBlendMode's cmode0 (blend
 * bit 0 for GX_BM_BLEND / GX_BM_SUBTRACT... types 1 and 3, logic op bit 11 for type 3, subtract
 * bit 1 for type 2, op 12-15, src 8-10, dst 5-7), stored as a u16 */
void port_GXPokeBlendMode(CPUState* ctx) {
    const u32 type = ctx->gpr[3], at = pe_reg(ctx, GXPE_BLEND);
    u32 v = setf(mem_read16(ctx, at), 1, ((s32)type == 1 || (s32)type == 3) ? 1 : 0);
    v = setf(v, 0x800, type == 3 ? 0x800 : 0);
    v = setf(v, 2, type == 2 ? 2 : 0);
    v = setf(v, 0xF000, 0) | (ctx->gpr[6] << 12);
    v = setf(v, 0x700, 0) | (ctx->gpr[4] << 8);
    v = setf(v, 0xE0, 0) | (ctx->gpr[5] << 5);
    mem_write16(ctx, at, (u16)((v & 0xFFFFFF) | 0x41000000u));
}

/* GXPokeDstAlpha(enable, alpha) (original: 0x803345E8) */
void port_GXPokeDstAlpha(CPUState* ctx) {
    mem_write16(ctx, pe_reg(ctx, GXPE_DST_ALPHA), (u16)(((ctx->gpr[3] << 8) & 0xFF00) | (ctx->gpr[4] & 0xFF)));
}

/* GXPokeZMode(compare, func, update) (original: 0x80334618): bit 0 compare, 1-3 func, 4 update */
void port_GXPokeZMode(CPUState* ctx) {
    u32 v = setf(ctx->gpr[3] & 0xFF, 0xE, 0) | (ctx->gpr[4] << 1);
    v = setf(v, 0x10, 0) | ((ctx->gpr[5] << 4) & 0xFF0);
    mem_write16(ctx, pe_reg(ctx, GXPE_Z_MODE), (u16)v);
}

/* GXClearGPMetric() (original: 0x80339428): CP register +4 = 4 (clears the performance counters;
 * name FLAGGED, inferred) */
void port_GXClearGPMetric(CPUState* ctx) { mem_write16(ctx, mem_read32(ctx, GX_CP_REGS_PTR) + 4, 4); }

/* the copy height GXSetDispCopyYScale would give for `scale` (its integer part, as there): (efb - 1)
 * 256 / (256 / scale) + 1, one more for some fractional scales, at most 1024 */
static u32 yscale_height(CPUState* ctx, f64 scale, u32 efb) {
    ctx->fpr[1] = fs((f64)r2f(ctx, R2_YSCALE_ONE) / scale); ctx->ps1[1] = ctx->fpr[1];
    guest_call(ctx, PSO3_cvt_fp2unsigned);
    const u32 sc = ctx->gpr[3] & 0x1FF;
    u32 h = (sc ? ((efb - 1) << 8) / sc : 0) + 1;
    if (sc > 0x80 && sc < 0x100) {
        u32 odd = sc;
        while (!(odd & 1)) odd >>= 1;
        if (efb % odd == 0) h++;
    }
    return h > 0x400 ? 0x400 : h;
}
/* GXGetYScaleFactor(efbHeight, xfbHeight) (original: 0x80335064): the vertical scale whose copy
 * height comes closest to xfbHeight from below: start at xfb / efb, step the target down while the
 * copy is too tall, then up while it is too short (returning the last scale before it reached).
 * NOTE: host.c intercepts this address only to guard against zero heights (an endless loop) or
 * when PSO_GX_YSCALE_STUB=1; otherwise this port runs (before, a 1.0 stub). */
void port_GXGetYScaleFactor(CPUState* ctx) {
    const u32 efb = ctx->gpr[3] & 0xFFFF, xfb = ctx->gpr[4] & 0xFFFF;
    const u32 f = port_frame_enter(ctx, 0x78);
    for (u32 r = 31, at = 0x70; r >= 28; r--, at -= 8) {
        union { f64 d; u64 u; } x = { ctx->fpr[r] };
        mem_write32(ctx, f + at, (u32)(x.u >> 32)); mem_write32(ctx, f + at + 4, (u32)x.u);
    }
    for (u32 r = 25; r <= 31; r++) mem_write32(ctx, f + 0x3C + (r - 25) * 4, ctx->gpr[r]);
    u32 tgt = xfb;
    const f64 fe = u32_single_at(ctx, f + 0x28, efb);
    f64 scale = fs(u32_single_at(ctx, f + 0x30, tgt) / fe);
    u32 h = yscale_height(ctx, scale, efb);
    while (h > xfb) { tgt--; scale = fs(u32_single_at(ctx, f + 0x28, tgt) / u32_single_at(ctx, f + 0x30, efb)); h = yscale_height(ctx, scale, efb); }
    f64 best = scale;
    while (h < xfb) { tgt++; best = scale; scale = fs(u32_single_at(ctx, f + 0x28, tgt) / u32_single_at(ctx, f + 0x30, efb)); h = yscale_height(ctx, scale, efb); }
    ctx->fpr[1] = best;
    port_frame_leave(ctx, 0x78);
}

/* __GXInitGX() (original: 0x80332198): the whole default state, for the render mode of the TV
 * format (VIGetTvFormat: NTSC 0, PAL 1, MPAL 2, EURGB60 5; others NTSC). Copy clear black / Z max,
 * texture coordinates 0-7 = texture 0-7 identity, one tex gen, an empty vertex descriptor, null
 * arrays, the default vertex formats (GX_DEFAULT_VAT_LIST), line / point width 6, no texture
 * offsets, identity position / normal / texture matrices, the viewport and scissor of the render
 * mode, the default projection, no coplanar, back-face culling, clipping on, the colour channels,
 * the TMEM region callbacks, TEV stages 0-7 = texture n with colour 0, 8-15 null, one stage of
 * GX_PASSCLR, alpha always, no Z texture, the konstant selects and swap tables, no indirect stages,
 * fog off, blending off (src alpha / inv src alpha), colour / alpha update, Z LEQUAL with update,
 * dither, no destination alpha, the pixel format RGB8_Z24, the field mask / mode and the display
 * copy of the render mode (Y scale, clamp, AA pattern and vertical filter, gamma, frame-to-field),
 * the bounding box, the PE pokes, the performance counters. */
void port___GXInitGX(CPUState* ctx) {
    const u32 f = port_frame_enter(ctx, 0x80);
    for (u32 r = 29; r <= 31; r++) mem_write32(ctx, f + 0x74 + (r - 29) * 4, ctx->gpr[r]);
    mem_write32(ctx, f + STK_GXINIT_CLEAR_COLOR, mem_read32(ctx, GUEST_R2 - R2_GXINIT_CLEAR_COLOR));      /* GXColor (64, 64, 64, 255): the clear colour */
    mem_write32(ctx, f + STK_GXINIT_AMB_COLOR, mem_read32(ctx, GUEST_R2 - R2_GXINIT_AMB_COLOR));      /* black: the ambient and fog colour */
    mem_write32(ctx, f + STK_GXINIT_MAT_COLOR, mem_read32(ctx, GUEST_R2 - R2_GXINIT_MAT_COLOR));      /* white: the material colour */
    guest_call(ctx, PSO3_VIGetTvFormat);
    const s32 tv = (s32)ctx->gpr[3];
    const u32 rm = tv == 1 ? GX_RMODE_PAL : tv == 2 ? GX_RMODE_MPAL : tv == 5 ? GX_RMODE_EURGB60 : GX_RMODE_NTSC;
    const u32 fbw = mem_read16(ctx, rm + RMODE_FB_WIDTH), efbh = mem_read16(ctx, rm + RMODE_EFB_HEIGHT), xfbh = mem_read16(ctx, rm + RMODE_XFB_HEIGHT);
    mem_write32(ctx, f + STK_GXINIT_COPY_CLEAR, mem_read32(ctx, f + STK_GXINIT_CLEAR_COLOR));
    /* copy clear = the clear colour (gray), Z max; texture coordinates 0-7 = texture 0-7 with the identity matrix */
    guest_call(ctx, PSO3_GXSetCopyClear, f + STK_GXINIT_COPY_CLEAR, 0xFFFFFF);
    for (u32 i = 0; i < 8; i++) guest_call(ctx, PSO3_GXSetTexCoordGen, i, 1, 4 + i, 0x3C, 0, 0x7D);
    guest_call(ctx, PSO3_GXSetNumTexGens, 1);
    guest_call(ctx, PSO3_GXClearVtxDesc);
    guest_call(ctx, PSO3_GXInvalidateVtxCache);
    /* no vertex arrays, the default vertex formats, thin lines and points */
    for (u32 a = 9; a <= 0x18; a++) guest_call(ctx, PSO3_GXSetArray, a, gxd(ctx), 0);
    for (u32 v = 0; v < 8; v++) guest_call(ctx, PSO3_GXSetVtxAttrFmtv, v, GX_DEFAULT_VAT_LIST);
    guest_call(ctx, PSO3_GXSetLineWidth, 6, 0);
    guest_call(ctx, PSO3_GXSetPointSize, 6, 0);
    for (u32 i = 0; i < 8; i++) guest_call(ctx, PSO3_GXEnableTexOffsets, i, 0, 0);
    /* identity position / normal / texture matrices (a 3 x 4 with ones on the diagonal), the viewport and projection */
    const f32 one = r2f(ctx, R2_GXINIT_ONE), zero = r2f(ctx, R2_GXINIT_ZERO);
    for (u32 i = 0; i < 12; i++) put_f32_at(ctx, f + STK_GXINIT_IDENT_MTX + 4 * i, (i % 5 == 0) ? one : zero);
    guest_call(ctx, PSO3_GXLoadPosMtxImm, f + STK_GXINIT_IDENT_MTX, 0);
    guest_call(ctx, PSO3_GXLoadNrmMtxImm, f + STK_GXINIT_IDENT_MTX, 0);
    guest_call(ctx, PSO3_GXSetCurrentMtx, 0);
    guest_call(ctx, PSO3_GXLoadTexMtxImm, f + STK_GXINIT_IDENT_MTX, 0x3C, 0);
    guest_call(ctx, PSO3_GXLoadTexMtxImm, f + STK_GXINIT_IDENT_MTX, 0x7D, 0);
    ctx->fpr[1] = zero; ctx->fpr[2] = zero;
    ctx->fpr[3] = (f64)(f32)u32_single_at(ctx, f + STK_GXINIT_FB_DOUBLE, fbw);
    ctx->fpr[4] = (f64)(f32)u32_single_at(ctx, f + STK_GXINIT_XFB_DOUBLE, xfbh);
    ctx->fpr[5] = zero; ctx->fpr[6] = one;
    guest_call(ctx, PSO3_GXSetViewport);
    guest_call(ctx, PSO3_GXSetProjectionv, GX_DEFAULT_PROJECTION);
    guest_call(ctx, PSO3_GXSetCoPlanar, 0);
    guest_call(ctx, PSO3_GXSetCullMode, 2);
    guest_call(ctx, PSO3_GXSetClipMode, 0);
    guest_call(ctx, PSO3_GXSetScissor, 0, 0, fbw, efbh);
    guest_call(ctx, PSO3_GXSetScissorBoxOffset, 0, 0);
    /* colour channels: none, then channels 4 / 5 (COLOR0A0 / COLOR1A1) with the default ambient and material colours */
    guest_call(ctx, PSO3_GXSetNumChans, 0);
    for (u32 ch = 4, at = 0x18; ch <= 5; ch++, at -= 8) {
        guest_call(ctx, PSO3_GXSetChanCtrl, ch, 0, 0, 1, 0, 0, 2);
        mem_write32(ctx, f + at, mem_read32(ctx, f + STK_GXINIT_AMB_COLOR));
        guest_call(ctx, PSO3_GXSetChanAmbColor, ch, f + at);
        mem_write32(ctx, f + at - 4, mem_read32(ctx, f + STK_GXINIT_MAT_COLOR));
        guest_call(ctx, PSO3_GXSetChanMatColor, ch, f + at - 4);
    }
    /* texture memory: the default region callbacks start at region 0 */
    guest_call(ctx, PSO3_GXInvalidateTexAll);
    mem_write32(ctx, gxd(ctx) + GXD_NEXT_TEX_RGN, 0);
    mem_write32(ctx, gxd(ctx) + GXD_NEXT_TEX_RGN_CI, 0);
    guest_call(ctx, PSO3_GXSetTexRegionCallback, GX_DEFAULT_TEX_REGION_CB, gxd(ctx));
    guest_call(ctx, PSO3_GXSetTlutRegionCallback, GX_DEFAULT_TLUT_REGION_CB);
    /* TEV: stages 0-7 sample texture n with colour 0, 8-15 are null; one stage that passes the colour */
    for (u32 s = 0; s < 8; s++) guest_call(ctx, PSO3_GXSetTevOrder, s, s, s, 4);
    for (u32 s = 8; s < 16; s++) guest_call(ctx, PSO3_GXSetTevOrder, s, 0xFF, 0xFF, 0xFF);
    guest_call(ctx, PSO3_GXSetNumTevStages, 1);
    guest_call(ctx, PSO3_GXSetTevOp, 0, 3);
    guest_call(ctx, PSO3_GXSetAlphaCompare, 7, 0, 0, 7, 0);
    guest_call(ctx, PSO3_GXSetZTexture, 0, GX_TF_Z8, 0);
    for (u32 s = 0; s < 16; s++) {
        guest_call(ctx, PSO3_GXSetTevKColorSel, s, 6);
        guest_call(ctx, PSO3_GXSetTevKAlphaSel, s, 0);
        guest_call(ctx, PSO3_GXSetTevSwapMode, s, 0, 0);
    }
    /* the four colour swap tables: identity, red, green, blue replicated */
    guest_call(ctx, PSO3_GXSetTevSwapModeTable, 0, 0, 1, 2, 3);
    guest_call(ctx, PSO3_GXSetTevSwapModeTable, 1, 0, 0, 0, 3);
    guest_call(ctx, PSO3_GXSetTevSwapModeTable, 2, 1, 1, 1, 3);
    guest_call(ctx, PSO3_GXSetTevSwapModeTable, 3, 2, 2, 2, 3);
    for (u32 s = 0; s < 16; s++) guest_call(ctx, PSO3_GXSetTevDirect, s);
    guest_call(ctx, PSO3_GXSetNumIndStages, 0);
    for (u32 i = 0; i < 4; i++) guest_call(ctx, PSO3_GXSetIndTexCoordScale, i, 0, 0);
    mem_write32(ctx, f + STK_GXINIT_FOG_COLOR, mem_read32(ctx, f + STK_GXINIT_AMB_COLOR));
    ctx->fpr[1] = zero; ctx->fpr[2] = one; ctx->fpr[3] = (f64)r2f(ctx, R2_GXINIT_FOG_NEAR); ctx->fpr[4] = one;
    guest_call(ctx, PSO3_GXSetFog, 0, f + STK_GXINIT_FOG_COLOR);
    guest_call(ctx, PSO3_GXSetFogRangeAdj, 0, 0, 0);
    /* pixel engine: no blending (src alpha / inverse src alpha), colour and alpha update, Z less-or-equal with update, dither */
    guest_call(ctx, PSO3_GXSetBlendMode, 0, 4, 5, 0);
    guest_call(ctx, PSO3_GXSetColorUpdate, 1);
    guest_call(ctx, PSO3_GXSetAlphaUpdate, 1);
    guest_call(ctx, PSO3_GXSetZMode, 1, 3, 1);
    guest_call(ctx, PSO3_GXSetZCompLoc, 1);
    guest_call(ctx, PSO3_GXSetDither, 1);
    guest_call(ctx, PSO3_GXSetDstAlpha, 0, 0);
    guest_call(ctx, PSO3_GXSetPixelFmt, 0, 0);
    /* the video side: field mask / mode and the display copy of the render mode (source, stride, Y scale, clamp, filter, gamma) */
    guest_call(ctx, PSO3_GXSetFieldMask, 1, 1);
    const u32 half = mem_read16(ctx, rm + RMODE_VI_HEIGHT) == (u32)(xfbh << 1) ? 1 : 0;   /* viHeight == 2 xfbHeight */
    guest_call(ctx, PSO3_GXSetFieldMode, mem_read8(ctx, rm + RMODE_FIELD_RENDER), half);
    guest_call(ctx, PSO3_GXSetDispCopySrc, 0, 0, fbw, efbh);
    guest_call(ctx, PSO3_GXSetDispCopyDst, fbw, efbh);
    const f64 fx = u32_single_at(ctx, f + STK_GXINIT_XFB_DOUBLE, xfbh), fe = u32_single_at(ctx, f + STK_GXINIT_FB_DOUBLE, efbh);
    ctx->fpr[1] = fs(fx / fe);
    guest_call(ctx, PSO3_GXSetDispCopyYScale);
    guest_call(ctx, PSO3_GXSetCopyClamp, 3);
    guest_call(ctx, PSO3_GXSetCopyFilter, mem_read8(ctx, rm + RMODE_AA), rm + RMODE_SAMPLE_PATTERN, 1, rm + RMODE_VFILTER);
    guest_call(ctx, PSO3_GXSetDispCopyGamma, 0);
    guest_call(ctx, PSO3_GXSetDispCopyFrame2Field, 0);
    /* the bounding box, then the pixel engine's direct pokes in their default state, the performance counters */
    guest_call(ctx, PSO3_GXClearBoundingBox);
    guest_call(ctx, PSO3_GXPokeColorUpdate, 1);
    guest_call(ctx, PSO3_GXPokeAlphaUpdate, 1);
    guest_call(ctx, PSO3_GXPokeDither, 0);
    guest_call(ctx, PSO3_GXPokeBlendMode, 0, 0, 1, 0xF);
    guest_call(ctx, PSO3_GXPokeAlphaMode, 7, 0);
    guest_call(ctx, PSO3_GXPokeAlphaRead, 1);
    guest_call(ctx, PSO3_GXPokeDstAlpha, 0, 0);
    guest_call(ctx, PSO3_GXPokeZMode, 1, 7, 1);
    guest_call(ctx, PSO3_GXSetGPMetric, 0x23, 0x16);
    guest_call(ctx, PSO3_GXClearGPMetric);
    port_frame_leave(ctx, 0x80);
}

/* ---- GXInit, the FIFOs, the TMEM layout. The CP / PI / PE registers are reached
 * through the pointers GXInit stores in r13 data (GX_CP_REGS_PTR, ...); the FIFO object is
 * {base +0, top +4, size +8, hi watermark +0xC, lo watermark +0x10, read +0x14, write +0x18,
 * count +0x1C}. Unnamed functions carry the SDK's names (FLAGGED: inferred). ---- */

static u32 cp_reg(CPUState* ctx, u32 off) { return mem_read32(ctx, GX_CP_REGS_PTR) + off; }
static u32 pi_reg(CPUState* ctx, u32 off) { return mem_read32(ctx, GX_PI_REGS_PTR) + off; }
static u32 mulhwu(u32 a, u32 b) { return (u32)(((u64)a * b) >> 32); }

/* __GXFifoReadEnable / __GXFifoReadDisable() (originals: 0x80332F90, 0x80332FB4): cpEnable bit 0,
 * written to CP +2 */
static void cp_enable_write(CPUState* ctx, u32 v) {
    mem_write32(ctx, gxd(ctx) + GXD_CP_ENABLE, v);
    mem_write16(ctx, cp_reg(ctx, GXCP_ENABLE), (u16)mem_read32(ctx, gxd(ctx) + GXD_CP_ENABLE));
}
void port___GXFifoReadEnable(CPUState* ctx) { cp_enable_write(ctx, setf(mem_read32(ctx, gxd(ctx) + GXD_CP_ENABLE), 1, 1)); }
void port___GXFifoReadDisable(CPUState* ctx) { cp_enable_write(ctx, setf(mem_read32(ctx, gxd(ctx) + GXD_CP_ENABLE), 1, 0)); }
/* __GXFifoLink(enable) (original: 0x80332FD4): cpEnable bit 4 */
void port___GXFifoLink(CPUState* ctx) {
    cp_enable_write(ctx, setf(mem_read32(ctx, gxd(ctx) + GXD_CP_ENABLE), 0x10, (ctx->gpr[3] & 0xFF) ? 0x10 : 0));
}
/* __GXWriteFifoIntEnable(hiWatermark, loWatermark) (original: 0x80333010): cpEnable bits 2 / 3 */
void port___GXWriteFifoIntEnable(CPUState* ctx) {
    u32 v = setf(mem_read32(ctx, gxd(ctx) + GXD_CP_ENABLE), 4, 0) | ((ctx->gpr[3] << 2) & 0x3FC);
    v = setf(v, 8, 0) | ((ctx->gpr[4] << 3) & 0x7F8);
    cp_enable_write(ctx, v);
}
/* __GXWriteFifoIntReset(hiWatermark, loWatermark) (original: 0x8033304C): cpClr bits 0 / 1,
 * written to CP +4 */
void port___GXWriteFifoIntReset(CPUState* ctx) {
    const u32 at = gxd(ctx) + GXD_CP_CLR;
    u32 v = setf(mem_read32(ctx, at), 1, 0) | (ctx->gpr[3] & 0xFF);
    v = setf(v, 2, 0) | ((ctx->gpr[4] << 1) & 0x1FE);
    mem_write32(ctx, at, v);
    mem_write16(ctx, cp_reg(ctx, GXCP_CLEAR), (u16)mem_read32(ctx, at));
}
/* GXGetGPFifo() (original: 0x80333088) */
void port_GXGetGPFifo(CPUState* ctx) { ctx->gpr[3] = mem_read32(ctx, GX_GP_FIFO); }

/* __GXFifoInit() (original: 0x80332F44): the CP interrupt handler (GXCPInterruptHandler, interrupt
 * 0x11, mask 0x4000), the current thread, no overflow suspension, no CPU / GP FIFO yet */
void port___GXFifoInit(CPUState* ctx) {
    port_frame_enter(ctx, 8);
    guest_call(ctx, PSO3___OSSetInterruptHandler, OS_INTR_PI_CP, PSO3_GXCPInterruptHandler);
    guest_call(ctx, PSO3___OSUnmaskInterrupts, OS_INTRMASK_PI_CP);
    guest_call(ctx, PSO3_OSGetCurrentThread);
    mem_write32(ctx, GX_CURRENT_THREAD, ctx->gpr[3]);
    mem_write32(ctx, GX_OVERFLOW_SUSPEND, 0);
    mem_write32(ctx, GX_CPU_FIFO, 0);
    mem_write32(ctx, GX_GP_FIFO, 0);
    port_frame_leave(ctx, 8);
}

/* GXInitFifoLimits(fifo, hi, lo) (original: 0x80332C6C) */
void port_GXInitFifoLimits(CPUState* ctx) { mem_write32(ctx, ctx->gpr[3] + GXFIFO_HI_WATER, ctx->gpr[4]); mem_write32(ctx, ctx->gpr[3] + GXFIFO_LO_WATER, ctx->gpr[5]); }

/* GXInitFifoPtrs(fifo, read, write) (original: 0x80332BFC): with interrupts off; count = write -
 * read, wrapped by the size when negative */
void port_GXInitFifoPtrs(CPUState* ctx) {
    const u32 fifo = ctx->gpr[3], rd = ctx->gpr[4], wr = ctx->gpr[5];
    const u32 f = port_frame_enter(ctx, 0x28);
    for (u32 r = 29; r <= 31; r++) mem_write32(ctx, f + 0x1C + (r - 29) * 4, ctx->gpr[r]);
    guest_call(ctx, PSO3_OSDisableInterrupts);
    const u32 level = ctx->gpr[3];
    mem_write32(ctx, fifo + GXFIFO_READ, rd);
    mem_write32(ctx, fifo + GXFIFO_WRITE, wr);
    mem_write32(ctx, fifo + GXFIFO_COUNT, wr - rd);
    if ((s32)mem_read32(ctx, fifo + GXFIFO_COUNT) < 0) mem_write32(ctx, fifo + GXFIFO_COUNT, mem_read32(ctx, fifo + GXFIFO_COUNT) + mem_read32(ctx, fifo + GXFIFO_SIZE));
    guest_call(ctx, PSO3_OSRestoreInterrupts, level);
    port_frame_leave(ctx, 0x28);
}

/* GXInitFifoBase(fifo, base, size) (original: 0x80332B90): top = base + size - 4, the watermarks
 * size - 16 KB and size / 2 (32-byte aligned), both pointers at the base */
void port_GXInitFifoBase(CPUState* ctx) {
    const u32 fifo = ctx->gpr[3], base = ctx->gpr[4], size = ctx->gpr[5];
    const u32 f = port_frame_enter(ctx, 0x20);
    mem_write32(ctx, f + 0x1C, ctx->gpr[31]);
    mem_write32(ctx, f + 0x18, ctx->gpr[30]);
    mem_write32(ctx, fifo + GXFIFO_BASE, base);
    mem_write32(ctx, fifo + GXFIFO_TOP, base + size - 4);
    mem_write32(ctx, fifo + GXFIFO_SIZE, size);
    mem_write32(ctx, fifo + GXFIFO_COUNT, 0);
    guest_call(ctx, PSO3_GXInitFifoLimits, fifo, size - 0x4000, (size >> 1) & 0x7FFFFFE0u);
    guest_call(ctx, PSO3_GXInitFifoPtrs, fifo, base, base);
    port_frame_leave(ctx, 0x20);
}

/* the PI FIFO registers (+0xC base, +0x10 top, +0x14 write pointer) from a FIFO object */
static void pi_fifo_regs(CPUState* ctx, u32 fifo) {
    mem_write32(ctx, pi_reg(ctx, GXPI_FIFO_BASE), mem_read32(ctx, fifo + GXFIFO_BASE) & 0x3FFFFFFF);
    mem_write32(ctx, pi_reg(ctx, GXPI_FIFO_TOP), mem_read32(ctx, fifo + GXFIFO_TOP) & 0x3FFFFFFF);
    mem_write32(ctx, pi_reg(ctx, GXPI_FIFO_WRITE), mem_read32(ctx, fifo + GXFIFO_WRITE) & 0x3FFFFFE0u & ~0x04000000u);
}
/* GXSetCPUFifo(fifo) (original: 0x80332C78): the CPU writes into `fifo` (PI registers); when it is
 * also the GP FIFO they are linked (watermark interrupts, CP link bit) */
void port_GXSetCPUFifo(CPUState* ctx) {
    const u32 fifo = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x18);
    mem_write32(ctx, f + 0x14, ctx->gpr[31]);
    mem_write32(ctx, f + 0x10, ctx->gpr[30]);
    guest_call(ctx, PSO3_OSDisableInterrupts);
    const u32 level = ctx->gpr[3];
    mem_write32(ctx, GX_CPU_FIFO, fifo);
    if (fifo == mem_read32(ctx, GX_GP_FIFO)) {
        pi_fifo_regs(ctx, fifo);
        mem_write8(ctx, GX_CPGP_LINKED, 1);
        guest_call(ctx, PSO3___GXWriteFifoIntReset, 1, 1);
        guest_call(ctx, PSO3___GXWriteFifoIntEnable, 1, 0);
        guest_call(ctx, PSO3___GXFifoLink, 1);
    } else {
        if (mem_read8(ctx, GX_CPGP_LINKED)) {
            guest_call(ctx, PSO3___GXFifoLink, 0);
            mem_write8(ctx, GX_CPGP_LINKED, 0);
        }
        guest_call(ctx, PSO3___GXWriteFifoIntEnable, 0, 0);
        pi_fifo_regs(ctx, fifo);
    }
    guest_call(ctx, PSO3_PPCSync);
    guest_call(ctx, PSO3_OSRestoreInterrupts, level);
    port_frame_leave(ctx, 0x18);
}

/* GXSetGPFifo(fifo) (original: 0x80332D88): the GP reads from `fifo` - its pointers and watermarks
 * into the CP registers as 16-bit halves (+0x20 base, +0x24 top, +0x28 / 0x2C watermarks, +0x30
 * count, +0x34 write, +0x38 read; the high halves at +2), read disabled meanwhile; linked to the
 * CPU FIFO if they are the same */
void port_GXSetGPFifo(CPUState* ctx) {
    const u32 fifo = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x18);
    mem_write32(ctx, f + 0x14, ctx->gpr[31]);
    mem_write32(ctx, f + 0x10, ctx->gpr[30]);
    guest_call(ctx, PSO3_OSDisableInterrupts);
    const u32 level = ctx->gpr[3];
    guest_call(ctx, PSO3___GXFifoReadDisable);
    guest_call(ctx, PSO3___GXWriteFifoIntEnable, 0, 0);
    mem_write32(ctx, GX_GP_FIFO, fifo);
    static const struct { u32 reg, field; } lo16[] = { {GXCP_FIFO_BASE, GXFIFO_BASE}, {GXCP_FIFO_TOP, GXFIFO_TOP}, {GXCP_FIFO_COUNT, GXFIFO_COUNT}, {GXCP_FIFO_WRITE, GXFIFO_WRITE}, {GXCP_FIFO_READ, GXFIFO_READ}, {GXCP_FIFO_HI_WATER, GXFIFO_HI_WATER}, {GXCP_FIFO_LO_WATER, GXFIFO_LO_WATER} };
    for (u32 i = 0; i < 7; i++) mem_write16(ctx, cp_reg(ctx, lo16[i].reg), (u16)mem_read32(ctx, fifo + lo16[i].field));
    mem_write16(ctx, cp_reg(ctx, GXCP_FIFO_BASE + 2), (u16)((mem_read32(ctx, fifo + GXFIFO_BASE) >> 16) & 0x3FFF));
    mem_write16(ctx, cp_reg(ctx, GXCP_FIFO_TOP + 2), (u16)((mem_read32(ctx, fifo + GXFIFO_TOP) >> 16) & 0x3FFF));
    mem_write16(ctx, cp_reg(ctx, GXCP_FIFO_COUNT + 2), (u16)((s32)mem_read32(ctx, fifo + GXFIFO_COUNT) >> 16));
    mem_write16(ctx, cp_reg(ctx, GXCP_FIFO_WRITE + 2), (u16)((mem_read32(ctx, fifo + GXFIFO_WRITE) >> 16) & 0x3FFF));
    mem_write16(ctx, cp_reg(ctx, GXCP_FIFO_READ + 2), (u16)((mem_read32(ctx, fifo + GXFIFO_READ) >> 16) & 0x3FFF));
    mem_write16(ctx, cp_reg(ctx, GXCP_FIFO_HI_WATER + 2), (u16)(mem_read32(ctx, fifo + GXFIFO_HI_WATER) >> 16));
    mem_write16(ctx, cp_reg(ctx, GXCP_FIFO_LO_WATER + 2), (u16)(mem_read32(ctx, fifo + GXFIFO_LO_WATER) >> 16));
    guest_call(ctx, PSO3_PPCSync);
    const int linked = mem_read32(ctx, GX_CPU_FIFO) == mem_read32(ctx, GX_GP_FIFO);
    mem_write8(ctx, GX_CPGP_LINKED, linked ? 1 : 0);
    guest_call(ctx, PSO3___GXWriteFifoIntEnable, linked ? 1 : 0, 0);
    guest_call(ctx, PSO3___GXFifoLink, linked ? 1 : 0);
    guest_call(ctx, PSO3___GXWriteFifoIntReset, 1, 1);
    guest_call(ctx, PSO3___GXFifoReadEnable);
    guest_call(ctx, PSO3_OSRestoreInterrupts, level);
    port_frame_leave(ctx, 0x18);
}

/* GXSetMisc(token, value) (original: 0x80334200): GX_MT_XF_FLUSH (1) sets the flush primitive's
 * vertex count (vNum; vNumNot = vNum == 0, bpSentNot = 1, the VCD dirty when non-zero);
 * GX_MT_DL_SAVE_CONTEXT (2) / GX_MT_ABORT_WAIT_COPYOUT (3) set their flags */
void port_GXSetMisc(CPUState* ctx) {
    const s32 token = (s32)ctx->gpr[3];
    const u32 v = ctx->gpr[4], gx = gxd(ctx);
    if (token == 1) {
        mem_write16(ctx, gx + GXD_VNUM, (u16)v);
        mem_write16(ctx, gx + GXD_VNUM_NOT, mem_read16(ctx, gx + GXD_VNUM) == 0 ? 1 : 0);
        mem_write16(ctx, gx + GXD_BP_SENT_NOT, 1);
        if (mem_read16(ctx, gx + GXD_VNUM)) dirty(ctx, gx, 8);
    } else if (token == 2) {
        mem_write8(ctx, gx + GXD_DL_SAVE_CONTEXT, v != 0);
    } else if (token == 3) {
        mem_write8(ctx, gx + GXD_ABORT_WAIT_COPYOUT, v != 0);
    }
}

/* __GXPEInit() (original: 0x803347D4): the token / finish interrupt handlers (0x12 / 0x13), the
 * draw-done thread queue, their interrupts unmasked, and the PE interrupt status register (+0xA)
 * with both enabled and both pending flags cleared (bits 0-3 set) */
void port___GXPEInit(CPUState* ctx) {
    port_frame_enter(ctx, 8);
    guest_call(ctx, PSO3___OSSetInterruptHandler, OS_INTR_PE_TOKEN, PSO3_GXTokenInterruptHandler);
    guest_call(ctx, PSO3___OSSetInterruptHandler, OS_INTR_PE_FINISH, PSO3_GXFinishInterruptHandler);
    guest_call(ctx, PSO3_OSInitThreadQueue, GX_FINISH_QUEUE);
    guest_call(ctx, PSO3___OSUnmaskInterrupts, OS_INTRMASK_PE_TOKEN);
    guest_call(ctx, PSO3___OSUnmaskInterrupts, OS_INTRMASK_PE_FINISH);
    const u32 at = pe_reg(ctx, GXPE_INT_STATUS);
    mem_write16(ctx, at, (u16)(mem_read16(ctx, at) | 0xF));
    port_frame_leave(ctx, 8);
}

/* a TMEM cache bank size (GX_TEXCACHE_32K / 128K / 512K = 0 / 1 / 2) as the hardware's width
 * exponent; `none` for GX_TEXCACHE_NONE (3); other values leave `keep` (the original's register) */
static u32 cache_exp(s32 size, u32 none, u32 keep) {
    return size == 0 ? 3 : size == 1 ? 4 : size == 2 ? 5 : size == 3 ? none : keep;
}
/* GXInitTexCacheRegion(region, is32bMipmap, tmemEven, sizeEven, tmemOdd, sizeOdd) (original:
 * 0x80336888): two image registers (+0 even, +4 odd): the TMEM address / 32 bits 0-14, the size
 * exponent in both 15-17 and 18-20; +0xC the 32-bit flag, +0xD = 1 */
void port_GXInitTexCacheRegion(CPUState* ctx) {
    const u32 rg = ctx->gpr[3];
    const u32 we = cache_exp((s32)ctx->gpr[6], ctx->gpr[10], ctx->gpr[10]);   /* GX_TEXCACHE_NONE keeps it too */
    const u32 wo = cache_exp((s32)ctx->gpr[8], 0, we);
    u32 a = setf(0, 0x7FFF, 0) | (ctx->gpr[5] >> 5);
    a = setf(a, 0x38000, 0) | (we << 15);
    a = setf(a, 0x1C0000, 0) | (we << 18);
    mem_write32(ctx, rg, setf(a, 0x200000, 0));
    u32 b = setf(0, 0x7FFF, 0) | (ctx->gpr[7] >> 5);
    b = setf(b, 0x38000, 0) | (wo << 15);
    mem_write32(ctx, rg + 4, setf(b, 0x1C0000, 0) | (wo << 18));
    mem_write8(ctx, rg + GXTEXRGN_IS_32B_MIPMAP, (u8)ctx->gpr[4]);
    mem_write8(ctx, rg + GXTEXRGN_IS_CACHED, 1);
}

/* __GXSetTmemConfig(config) (original: 0x80336C94): the TMEM banks of the 8 texture maps - BP
 * 0x8C-0x8F / 0xAC-0xAF (even) and 0x90-0x93 / 0xB0-0xB3 (odd) = 0x0D8000 / 0x0DC000 plus the map's
 * offset (0x800 per map for config 1, 0x400 otherwise) */
void port___GXSetTmemConfig(CPUState* ctx) {
    const u32 f = leaf_frame_enter(ctx, 0x18);
    mem_write32(ctx, f + 0x14, ctx->gpr[31]);
    mem_write32(ctx, f + 0x10, ctx->gpr[30]);
    const u32 step = (s32)ctx->gpr[3] == 1 ? 0x800 : 0x400;
    for (u32 m = 0; m < 8; m++) {
        const u32 even = m < 4 ? 0x8C + m : 0xAC + (m - 4), odd = m < 4 ? 0x90 + m : 0xB0 + (m - 4);
        bp_write(ctx, (even << 24) | (0x0D8000 + m * step));
        bp_write(ctx, (odd << 24) | (0x0DC000 + m * step));
    }
    ctx->gpr[1] += 0x18;
}

/* GXInit(base, size) (original: 0x80331908): the GX version string registered; the flags, the
 * register pointers (CP 0xCC000000, PI 0xCC003000, PE 0xCC001000, MEM 0xCC004000); the FIFO
 * (__GXFifoInit, GXInitFifoBase / GXSetCPUFifo / GXSetGPFifo on the FIFO object inside __GXData);
 * the reset function (once); __GXPEInit; HID2's write-gather pipe on at 0x0C008000; every shadow
 * register's BP / CP address byte; the pixel engine's token / refresh timing from the bus clock
 * (BP 0x69 and 0x46); the vertex formats' "dequant" / "normal index 3" bits (CP 0x80 + n); XF
 * 0x1000 / 0x1012; BP 0x58; the TMEM cache regions (8 + 4) and TLUT regions (16 small, 4 large);
 * the performance counters off; __GXSetTmemConfig(0); __GXInitGX. Returns the FIFO object. */
void port_GXInit(CPUState* ctx) {
    const u32 base = ctx->gpr[3], size = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x50);
    for (u32 r = 25; r <= 31; r++) mem_write32(ctx, f + 0x34 + (r - 25) * 4, ctx->gpr[r]);
    const u32 fifo = GX_DATA + GXD_FIFO_OBJ;
    /* the SDK version, the GX flags, the register pointers, the FIFO */
    guest_call(ctx, PSO3_OSRegisterVersion, mem_read32(ctx, GX_VERSION_STR_PTR));
    u32 gx = gxd(ctx);
    mem_write8(ctx, gx + GXD_IN_DISP_LIST, 0);
    mem_write8(ctx, gx + GXD_DL_SAVE_CONTEXT, 1);
    mem_write8(ctx, gx + GXD_ABORT_WAIT_COPYOUT, 1);
    mem_write32(ctx, gx + GXD_TCS_MAN_ENAB, 0);
    mem_write32(ctx, gx + GXD_TEV_TC_ENAB, 0);
    guest_call(ctx, PSO3_GXSetMisc, 1, 0);
    mem_write32(ctx, GX_CP_REGS_PTR, GX_CP_REGS_ADDR);
    mem_write32(ctx, GX_PI_REGS_PTR, GX_PI_REGS_ADDR);
    mem_write32(ctx, GX_PE_REGS_PTR, GX_PE_REGS_ADDR);
    mem_write32(ctx, GX_MEM_REGS_PTR, GX_MEM_REGS_ADDR);
    guest_call(ctx, PSO3___GXFifoInit);
    guest_call(ctx, PSO3_GXInitFifoBase, fifo, base, size);
    guest_call(ctx, PSO3_GXSetCPUFifo, fifo);
    guest_call(ctx, PSO3_GXSetGPFifo, fifo);
    if (!mem_read32(ctx, GX_RESET_REGISTERED)) {
        guest_call(ctx, PSO3_OSRegisterResetFunction, GX_RESET_FUNC_INFO);
        mem_write32(ctx, GX_RESET_REGISTERED, 1);
    }
    /* the reset function (once), the pixel engine's interrupts, then HID2 = write-gather pipe on at 0x0C008000 */
    guest_call(ctx, PSO3___GXPEInit);
    guest_call(ctx, PSO3_PPCMfhid2);
    const u32 hid2 = ctx->gpr[3];
    guest_call(ctx, PSO3_PPCMtwpar, GX_WGPIPE_ADDR);
    guest_call(ctx, PSO3_PPCMthid2, hid2 | GX_HID2_WPE);
    /* each shadow register's top byte = its hardware address */
    gx = gxd(ctx);
    #define GX_ADDR(field, a) mem_write32(ctx, gx + (field), (mem_read32(ctx, gx + (field)) & 0xFFFFFF) | ((u32)(a) << 24))
    mem_write32(ctx, gx + GXD_GEN_MODE, 0);
    GX_ADDR(GXD_GEN_MODE, 0x00);
    mem_write32(ctx, gx + GXD_BP_MASK, 0xFF);
    GX_ADDR(GXD_BP_MASK, 0x0F);
    mem_write32(ctx, gx + GXD_LP_SIZE, 0);
    GX_ADDR(GXD_LP_SIZE, 0x22);
    for (u32 i = 0; i < 16; i++) {
        mem_write32(ctx, gx + GXD_TEVC + 4 * i, 0);
        mem_write32(ctx, gx + GXD_TEVA + 4 * i, 0);
        mem_write32(ctx, gx + GXD_TREF + 4 * (i / 2), 0);
        mem_write32(ctx, gx + GXD_TEXMAP_ID + 4 * i, 0xFF);
        GX_ADDR(GXD_TEVC + 4 * i, 0xC0 + 2 * i);
        GX_ADDR(GXD_TEVA + 4 * i, 0xC1 + 2 * i);
        GX_ADDR(GXD_TEV_KSEL + 4 * (i / 2), 0xF6 + i / 2);
        GX_ADDR(GXD_TREF + 4 * (i / 2), 0x28 + i / 2);
    }
    mem_write32(ctx, gx + GXD_IREF, 0);
    GX_ADDR(GXD_IREF, 0x27);
    for (u32 i = 0; i < 8; i++) {
        mem_write32(ctx, gx + GXD_SU_TS0 + 4 * i, 0);
        mem_write32(ctx, gx + GXD_SU_TS1 + 4 * i, 0);
        GX_ADDR(GXD_SU_TS0 + 4 * i, 0x30 + 2 * i);
        GX_ADDR(GXD_SU_TS1 + 4 * i, 0x31 + 2 * i);
    }
    GX_ADDR(GXD_SU_SCIS0, 0x20);
    GX_ADDR(GXD_SU_SCIS1, 0x21);
    GX_ADDR(GXD_CMODE0, 0x41);
    GX_ADDR(GXD_CMODE1, 0x42);
    GX_ADDR(GXD_ZMODE, 0x40);
    GX_ADDR(GXD_PE_CTRL, 0x43);
    mem_write32(ctx, gx + GXD_CP_TEX, setf(mem_read32(ctx, gx + GXD_CP_TEX), 0x180, 0));
    mem_write32(ctx, gx + GXD_DIRTY_STATE, 0);
    mem_write8(ctx, gx + GXD_DIRTY_VAT, 0);
    #undef GX_ADDR
    /* the pixel engine's timing from the bus clock (0x800000F8): clock / 500 per tick */
    const u32 ticks = mulhwu(0x10624DD3u, mem_read32(ctx, GX_OS_BUS_CLOCK)) >> 5;
    guest_call(ctx, PSO3___GXFlushTextureState);
    bp_write(ctx, ((ticks >> 11) | 0x69000000u) | 0x400);
    guest_call(ctx, PSO3___GXFlushTextureState);
    bp_write(ctx, ((mulhwu(0x3E0F83E1u, ticks) >> 10) | 0x46000000u) | 0x200);
    gx = gxd(ctx);
    /* every vertex format: the "dequantize" bit in VAT A, the "normal index 3" bit in VAT B (sent as CP 0x80 + n) */
    for (u32 i = 0; i < 8; i++) {
        mem_write32(ctx, gx + GXD_VAT_A + 4 * i, setf(mem_read32(ctx, gx + GXD_VAT_A + 4 * i), 0x40000000u, 0x40000000u));
        mem_write32(ctx, gx + GXD_VAT_B + 4 * i, (mem_read32(ctx, gx + GXD_VAT_B + 4 * i) & 0x7FFFFFFFu) | 0x80000000u);
        cp_write(ctx, CP_VAT_B | i, mem_read32(ctx, gx + GXD_VAT_B + 4 * i));
    }
    /* XF setup registers, a BP mask write, then the TMEM cache regions (8 + 4 colour-index) and TLUT regions (16 small + 4 large) */
    xf_write1(ctx, 0x1000, 0x3F);
    xf_write1(ctx, 0x1012, 1);
    bp_write(ctx, 0x5800000Fu);
    for (u32 i = 0; i < 8; i++)
        guest_call(ctx, PSO3_GXInitTexCacheRegion, gxd(ctx) + GXD_TEX_CACHE_RGN + 0x10 * i, 0, i << 15, 0, 0x80000 + (i << 15), 0);
    for (u32 i = 0; i < 4; i++)
        guest_call(ctx, PSO3_GXInitTexCacheRegion, gxd(ctx) + GXD_TEX_CACHE_RGN_CI + 0x10 * i, 0, (8 + 2 * i) << 15, 0, (9 + 2 * i) << 15, 0);
    for (u32 i = 0; i < 16; i++)
        guest_call(ctx, PSO3_GXInitTlutRegion, gxd(ctx) + GXD_TLUT_RGN + 0x10 * i, 0xC0000 + (i << 13), 0x10);
    for (u32 i = 0; i < 4; i++)
        guest_call(ctx, PSO3_GXInitTlutRegion, gxd(ctx) + GXD_TLUT_RGN + 0x10 * (16 + i), 0xE0000 + (i << 15), 0x40);
    /* the performance counters off, the TMEM layout, the rest of the default state */
    mem_write16(ctx, cp_reg(ctx, GXCP_COUNTER_CTRL), 0);
    gx = gxd(ctx);
    mem_write32(ctx, gx + GXD_PERF_SEL, setf(mem_read32(ctx, gx + GXD_PERF_SEL), 0xF0, 0));
    cp_write(ctx, CP_PERF_SEL, mem_read32(ctx, gx + GXD_PERF_SEL));
    xf_write1(ctx, XF_PERF0, 0);
    bp_write(ctx, BP_PERF_MASK0);
    bp_write(ctx, BP_PERF_MASK1);
    bp_write(ctx, BP_PERF_MASK2);
    guest_call(ctx, PSO3___GXSetTmemConfig, 0);
    guest_call(ctx, PSO3___GXInitGX);
    ctx->gpr[3] = fifo;
    port_frame_leave(ctx, 0x50);
}

/* ---- performance counters, callbacks, interrupts, draw-done, abort / shutdown, the default TMEM
 * region callbacks ---- */

/* __GXDefaultTexRegionCallback(obj, mapId) (original: 0x803316D8): the next of the 8 cache regions
 * (the 4 colour-index ones for formats 8-10), round robin */
void port___GXDefaultTexRegionCallback(CPUState* ctx) {
    port_frame_enter(ctx, 8);
    guest_call(ctx, PSO3_GXGetTexObjFmt, ctx->gpr[3]);
    const s32 fmt = (s32)ctx->gpr[3];
    const u32 gx = gxd(ctx);
    const int ci = fmt == 8 || fmt == 9 || fmt == 10;
    const u32 at = gx + (ci ? GXD_NEXT_TEX_RGN_CI : GXD_NEXT_TEX_RGN), n = mem_read32(ctx, at);
    mem_write32(ctx, at, n + 1);
    ctx->gpr[3] = gx + (ci ? GXD_TEX_CACHE_RGN_CI + 0x10 * (n & 3) : GXD_TEX_CACHE_RGN + 0x10 * (n & 7));
    ctx->gpr[4] = n + 1; ctx->gpr[5] = gx;
    port_frame_leave(ctx, 8);
}
/* __GXDefaultTlutRegionCallback(name) (original: 0x80331754): TLUT region `name` (0-19), else NULL */
void port___GXDefaultTlutRegionCallback(CPUState* ctx) {
    const u32 name = ctx->gpr[3];
    ctx->gpr[3] = name >= 0x14 ? 0 : gxd(ctx) + GXD_TLUT_RGN + 0x10 * name;
}

/* the XF / BP value that selects performance counter 0's metric 0-0x22 (0x23 = none) */
static const u32 GPM0_XF[0xB] = { 0x273, 0x14A, 0x16B, 0x84, 0xC6, 0x210, 0x252, 0x231, 0x1AD, 0x1CE, 0x153 };
static const u32 GPM0_BP[0x17] = {
    0x2300AE7F, 0x23008E7F, 0x23009E7F, 0x23001E7F, 0x2300AC3F, 0x2300AC7F, 0x2300ACBF, 0x2300ACFF,
    0x2300AD3F, 0x2300AD7F, 0x2300ADBF, 0x2300ADFF, 0x2300AE3F, 0x2300A27F, 0x2300A67F, 0x2300AA7F,
    0x2402C0C6, 0x2402C16B, 0x2402C0E7, 0x2402C108, 0x2402C129, 0x2402C14A, 0x2402C1AD,
};
/* counter 1's metrics 0-8 and 0x15 (BP 0x67), 9-0x10 (the CP perfSel bits 4-7), 0x11-0x14 (CP +6) */
static const u32 GPM1_BP[9] = { 0x67000042, 0x67000084, 0x67000063, 0x67000129, 0x6700014B, 0x6700018D, 0x670001CF, 0x67000211, 0x67000252 };
static const u32 GPM1_SEL[8] = { 0x20, 0x30, 0x40, 0x50, 0x60, 0x70, 0x90, 0x80 };
static void perf_sel(CPUState* ctx, u32 gx, u32 v) {
    mem_write32(ctx, gx + GXD_PERF_SEL, setf(mem_read32(ctx, gx + GXD_PERF_SEL), 0xF0, 0) | v);
    cp_write(ctx, CP_PERF_SEL, mem_read32(ctx, gx + GXD_PERF_SEL));
}
/* GXSetGPMetric(perf0, perf1) (original: 0x80338BE0): the previous metrics are switched off (XF
 * 0x1006 = 0, BP 0x23 / 0x24 / 0x67 = 0, the CP perfSel / +6 counters cleared - by the range the old
 * metric is in), then the new ones selected (the value tables above, taken from the original's two
 * jump tables). Kept in __GXData +0x4E4 / +0x4E8. */
void port_GXSetGPMetric(CPUState* ctx) {
    const u32 p0 = ctx->gpr[3], p1 = ctx->gpr[4];
    u32 gx = gxd(ctx);
    const s32 o0 = (s32)mem_read32(ctx, gx + GXD_PERF0);
    if ((o0 >= 0 && o0 <= 0xA) || o0 == 0x22) xf_write1(ctx, XF_PERF0, 0);
    else if (o0 >= 0xB && o0 <= 0x1A) bp_write(ctx, BP_PERF_MASK0);
    else if (o0 >= 0x1B && o0 <= 0x21) bp_write(ctx, BP_PERF_MASK1);
    gx = gxd(ctx);
    const s32 o1 = (s32)mem_read32(ctx, gx + GXD_PERF1);
    if ((o1 >= 0 && o1 <= 8) || o1 == 0x15) bp_write(ctx, BP_PERF_MASK2);
    else if (o1 >= 9 && o1 <= 0x10) perf_sel(ctx, gx, 0);
    else if (o1 >= 0x11 && o1 <= 0x14) mem_write16(ctx, cp_reg(ctx, GXCP_COUNTER_CTRL), 0);
    gx = gxd(ctx);
    mem_write32(ctx, gx + GXD_PERF0, p0);
    if (p0 <= 0xA) xf_write1(ctx, XF_PERF0, GPM0_XF[p0]);
    else if (p0 <= 0x21) bp_write(ctx, GPM0_BP[p0 - 0xB]);
    else if (p0 == 0x22) xf_write1(ctx, XF_PERF0, 0x21);
    gx = gxd(ctx);
    mem_write32(ctx, gx + GXD_PERF1, p1);
    if (p1 <= 8) bp_write(ctx, GPM1_BP[p1]);
    else if (p1 <= 0x10) perf_sel(ctx, gx, GPM1_SEL[p1 - 9]);
    else if (p1 <= 0x14) mem_write16(ctx, cp_reg(ctx, GXCP_COUNTER_CTRL), (u16)(p1 - 0x11 + 2));
    else if (p1 == 0x15) bp_write(ctx, 0x67000021u);
    bp_sent(ctx, gxd(ctx));
}

/* GXSetBreakPtCallback / GXSetDrawSyncCallback / GXSetDrawDoneCallback(cb) (originals: 0x80332F00,
 * 0x80334640, 0x8033470C): swapped in with interrupts off; the previous one returned */
static void set_callback(CPUState* ctx, u32 global) {
    const u32 cb = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x18);
    mem_write32(ctx, f + 0x14, ctx->gpr[31]);
    mem_write32(ctx, f + 0x10, ctx->gpr[30]);
    const u32 old = mem_read32(ctx, global);
    guest_call(ctx, PSO3_OSDisableInterrupts);
    mem_write32(ctx, global, cb);
    guest_call(ctx, PSO3_OSRestoreInterrupts, ctx->gpr[3]);
    ctx->gpr[3] = old;
    port_frame_leave(ctx, 0x18);
}
void port_GXSetBreakPtCallback(CPUState* ctx) { set_callback(ctx, GX_BREAKPT_CB); }
void port_GXSetDrawSyncCallback(CPUState* ctx) { set_callback(ctx, GX_DRAW_SYNC_CB); }
void port_GXSetDrawDoneCallback(CPUState* ctx) { set_callback(ctx, GX_DRAW_DONE_CB); }

/* a user callback from an interrupt handler: run in a cleared OSContext (in the handler's frame at
 * +0x10), then the interrupted context restored */
static void callback_in_context(CPUState* ctx, u32 f, u32 cb, int has_arg, u32 arg, u32 interrupted) {
    guest_call(ctx, PSO3_OSClearContext, f + 0x10);
    guest_call(ctx, PSO3_OSSetCurrentContext, f + 0x10);
    if (has_arg) guest_call(ctx, cb, arg);
    else guest_call(ctx, cb);                                            /* r3 as OSSetCurrentContext left it */
    guest_call(ctx, PSO3_OSClearContext, f + 0x10);
    guest_call(ctx, PSO3_OSSetCurrentContext, interrupted);
}

/* GXTokenInterruptHandler(irq, context) (original: 0x80334684): the draw-sync callback with the
 * token (PE +0xE), then the token interrupt acknowledged (PE +0xA bit 2) */
void port_GXTokenInterruptHandler(CPUState* ctx) {
    const u32 ictx = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x2E0);
    mem_write32(ctx, f + 0x2DC, ctx->gpr[31]);
    mem_write32(ctx, f + 0x2D8, ctx->gpr[30]);
    const u32 token = mem_read16(ctx, pe_reg(ctx, GXPE_TOKEN));
    if (mem_read32(ctx, GX_DRAW_SYNC_CB)) callback_in_context(ctx, f, mem_read32(ctx, GX_DRAW_SYNC_CB), 1, token, ictx);
    const u32 at = pe_reg(ctx, GXPE_INT_STATUS);
    mem_write16(ctx, at, (u16)setf(mem_read16(ctx, at), 4, 4));
    port_frame_leave(ctx, 0x2E0);
}

/* GXFinishInterruptHandler(irq, context) (original: 0x80334750): the finish interrupt acknowledged
 * (PE +0xA bit 3), the draw-done flag set, the draw-done callback, and GXDrawDone's waiters woken */
void port_GXFinishInterruptHandler(CPUState* ctx) {
    const u32 ictx = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x2E0);
    mem_write32(ctx, f + 0x2DC, ctx->gpr[31]);
    const u32 at = pe_reg(ctx, GXPE_INT_STATUS);
    mem_write16(ctx, at, (u16)setf(mem_read16(ctx, at), 8, 8));
    mem_write8(ctx, GX_FINISH_FLAG, 1);
    if (mem_read32(ctx, GX_DRAW_DONE_CB)) callback_in_context(ctx, f, mem_read32(ctx, GX_DRAW_DONE_CB), 0, 0, ictx);
    guest_call(ctx, PSO3_OSWakeupThread, GX_FINISH_QUEUE);
    port_frame_leave(ctx, 0x2E0);
}

/* GXCPInterruptHandler(irq, context) (original: 0x80332A5C): the CP status kept (+0xC); a FIFO
 * underflow (enabled bit 3, status bit 1) resumes the thread an overflow suspended and re-arms the
 * high watermark; an overflow (enabled bit 2, status bit 0) counts, arms the low watermark and
 * suspends the writing thread; a breakpoint (enabled bit 5, status bit 4) is disarmed and the
 * breakpoint callback runs */
void port_GXCPInterruptHandler(CPUState* ctx) {
    const u32 ictx = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x2E0);
    mem_write32(ctx, f + 0x2DC, ctx->gpr[31]);
    u32 gx = gxd(ctx);
    mem_write32(ctx, gx + GXD_CP_STATUS, mem_read16(ctx, cp_reg(ctx, GXCP_STATUS)));
    if (((mem_read32(ctx, gx + GXD_CP_ENABLE) >> 3) & 1) && ((mem_read32(ctx, gx + GXD_CP_STATUS) >> 1) & 1)) {
        guest_call(ctx, PSO3_OSResumeThread, mem_read32(ctx, GX_CURRENT_THREAD));
        mem_write32(ctx, GX_OVERFLOW_SUSPEND, 0);
        guest_call(ctx, PSO3___GXWriteFifoIntReset, 1, 1);
        guest_call(ctx, PSO3___GXWriteFifoIntEnable, 1, 0);
    }
    gx = gxd(ctx);
    if (((mem_read32(ctx, gx + GXD_CP_ENABLE) >> 2) & 1) && (mem_read32(ctx, gx + GXD_CP_STATUS) & 1)) {
        mem_write32(ctx, GX_OVERFLOW_COUNT, mem_read32(ctx, GX_OVERFLOW_COUNT) + 1);
        guest_call(ctx, PSO3___GXWriteFifoIntEnable, 0, 1);
        guest_call(ctx, PSO3___GXWriteFifoIntReset, 1, 0);
        mem_write32(ctx, GX_OVERFLOW_SUSPEND, 1);
        guest_call(ctx, PSO3_OSSuspendThread, mem_read32(ctx, GX_CURRENT_THREAD));
    }
    gx = gxd(ctx);
    const u32 en = mem_read32(ctx, gx + GXD_CP_ENABLE);
    if (((en >> 5) & 1) && ((mem_read32(ctx, gx + GXD_CP_STATUS) >> 4) & 1)) {
        mem_write32(ctx, gx + GXD_CP_ENABLE, setf(en, 0x20, 0));
        mem_write16(ctx, cp_reg(ctx, GXCP_ENABLE), (u16)mem_read32(ctx, gx + GXD_CP_ENABLE));
        if (mem_read32(ctx, GX_BREAKPT_CB)) callback_in_context(ctx, f, mem_read32(ctx, GX_BREAKPT_CB), 0, 0, ictx);
    }
    port_frame_leave(ctx, 0x2E0);
}

/* GXDrawDone() (original: 0x8033445C): BP 0x45000002 (draw done), GXFlush, then sleep on the
 * draw-done queue until the finish interrupt sets the flag. NOTE: host.c intercepts this address
 * (the discarded FIFO never raises that interrupt) and returns at once; this port only runs if
 * that hook is removed. */
void port_GXDrawDone(CPUState* ctx) {
    const u32 f = port_frame_enter(ctx, 0x18);
    mem_write32(ctx, f + 0x14, ctx->gpr[31]);
    guest_call(ctx, PSO3_OSDisableInterrupts);
    u32 level = ctx->gpr[3];
    bp_write(ctx, BP_DRAW_DONE | 2);
    guest_call(ctx, PSO3_GXFlush);
    mem_write8(ctx, GX_FINISH_FLAG, 0);
    guest_call(ctx, PSO3_OSRestoreInterrupts, level);
    guest_call(ctx, PSO3_OSDisableInterrupts);
    level = ctx->gpr[3];
    while (!mem_read8(ctx, GX_FINISH_FLAG)) guest_call(ctx, PSO3_OSSleepThread, GX_FINISH_QUEUE);
    guest_call(ctx, PSO3_OSRestoreInterrupts, level);
    port_frame_leave(ctx, 0x18);
}

/* the memory interface's 32-bit counter (MEM +0x4E high, +0x50 low), read until the high half is
 * stable */
static u32 mem_counter(CPUState* ctx) {
    const u32 m = mem_read32(ctx, GX_MEM_REGS_PTR);
    u32 hi = mem_read16(ctx, m + GXMEM_COUNTER_HI), prev, lo;
    do { prev = hi; hi = mem_read16(ctx, m + GXMEM_COUNTER_HI); lo = mem_read16(ctx, m + GXMEM_COUNTER_LO); } while (hi != prev);
    return (hi << 16) | lo;
}
/* OSGetTime as a signed 64-bit value */
static s64 os_time(CPUState* ctx) { guest_call(ctx, PSO3_OSGetTime); return (s64)(((u64)ctx->gpr[3] << 32) | ctx->gpr[4]); }
/* busy-wait until more than `ticks` time-base ticks have passed */
static void wait_ticks(CPUState* ctx, s64 ticks) { const s64 t0 = os_time(ctx); while (!(os_time(ctx) - t0 > ticks)) {} }

/* __GXAbort() (original: 0x803342F0): if copy-outs are to be waited for and a GP FIFO is set, wait
 * until the memory counter stops moving (8 ticks between reads); then reset the GP through PI
 * +0x18 (1, 50 ticks, 0, 5 ticks) */
void port___GXAbort(CPUState* ctx) {
    const u32 f = port_frame_enter(ctx, 0x28);
    for (u32 r = 27; r <= 31; r++) mem_write32(ctx, f + 0x14 + (r - 27) * 4, ctx->gpr[r]);
    if (mem_read8(ctx, gxd(ctx) + GXD_ABORT_WAIT_COPYOUT)) {
        guest_call(ctx, PSO3_GXGetGPFifo);
        if (ctx->gpr[3]) {
            u32 c = mem_counter(ctx), n;
            for (;;) { wait_ticks(ctx, 8); n = mem_counter(ctx); if (n == c) break; c = n; }
        }
    }
    mem_write32(ctx, GX_PI_RESET_REG, 1);
    wait_ticks(ctx, 0x32);
    mem_write32(ctx, GX_PI_RESET_REG, 0);
    wait_ticks(ctx, 5);
    port_frame_leave(ctx, 0x28);
}

/* __GXShutdown(final) (original: 0x80331778, the OS reset function): first pass (final 0) -
 * returns 1 once the memory counter has not moved for more than 10 ticks (0 until then, keeping
 * the last counter / time); final pass - callbacks cleared, the FIFO pushed out, the CP's FIFO
 * reads and interrupts off, __GXAbort; returns 1 */
void port___GXShutdown(CPUState* ctx) {
    const u32 final = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x20);
    mem_write32(ctx, f + 0x1C, ctx->gpr[31]);
    u32 ret = 1;
    if (final == 0) {
        if (!mem_read32(ctx, GX_SHUTDOWN_STARTED)) {
            mem_write32(ctx, GX_SHUTDOWN_COUNTER, mem_counter(ctx));
            const s64 t = os_time(ctx);
            mem_write32(ctx, GX_SHUTDOWN_TIME + 4, (u32)t);
            mem_write32(ctx, GX_SHUTDOWN_TIME, (u32)((u64)t >> 32));
            mem_write32(ctx, GX_SHUTDOWN_STARTED, 1);
            ret = 0;
        } else {
            const s64 t = os_time(ctx);
            const u32 c = mem_counter(ctx);
            const s64 t0 = (s64)(((u64)mem_read32(ctx, GX_SHUTDOWN_TIME) << 32) | mem_read32(ctx, GX_SHUTDOWN_TIME + 4));
            if (t - t0 < 10) ret = 0;
            else if (c != mem_read32(ctx, GX_SHUTDOWN_COUNTER)) {
                mem_write32(ctx, GX_SHUTDOWN_TIME + 4, (u32)t);
                mem_write32(ctx, GX_SHUTDOWN_TIME, (u32)((u64)t >> 32));
                mem_write32(ctx, GX_SHUTDOWN_COUNTER, c);
                ret = 0;
            }
        }
    } else {
        guest_call(ctx, PSO3_GXSetBreakPtCallback, 0);
        guest_call(ctx, PSO3_GXSetDrawSyncCallback, 0);
        guest_call(ctx, PSO3_GXSetDrawDoneCallback, 0);
        for (u32 k = 0; k < 8; k++) mem_write32(ctx, GX_FIFO, 0);
        guest_call(ctx, PSO3_PPCSync);
        mem_write16(ctx, cp_reg(ctx, GXCP_ENABLE), 0);
        mem_write16(ctx, cp_reg(ctx, GXCP_CLEAR), 3);
        mem_write8(ctx, gxd(ctx) + GXD_ABORT_WAIT_COPYOUT, 1);
        guest_call(ctx, PSO3___GXAbort);
    }
    ctx->gpr[3] = ret;
    port_frame_leave(ctx, 0x20);
}

/* ---- the calculators: lights, texture buffer size, overscan, fog range table, projection
 * ---- */

/* the viewport hook GXSetViewportJitter calls (original: 0x80338374): empty in this build */
void port_GX_ViewportHook(CPUState* ctx) { (void)ctx; }

/* GXInitLightSpot(light, f1 cutoff, spot_fn) (original: 0x80335930): the angle attenuation a0-a2
 * (light +0x10..0x18) for the spot function at cos(cutoff); a cutoff outside 0 < c <= 90 degrees
 * is GX_SP_OFF (a = 1, 0, 0). The cosine is the library's cosf (0x8034CB20). */
void port_GXInitLightSpot(CPUState* ctx) {
    const u32 lt = ctx->gpr[3];
    s32 fn = (s32)ctx->gpr[4];
    const f64 cutoff = ctx->fpr[1];
    const u32 f = port_frame_enter(ctx, 0x20);
    mem_write32(ctx, f + 0x1C, ctx->gpr[31]);
    mem_write32(ctx, f + 0x18, ctx->gpr[30]);
    if (cutoff <= (f64)r2f(ctx, R2_SPOT_ZERO) || cutoff > (f64)r2f(ctx, R2_SPOT_MAX_CUTOFF)) fn = 0;
    ctx->fpr[1] = fs(fs((f64)r2f(ctx, R2_SPOT_PI) * cutoff) / (f64)r2f(ctx, R2_SPOT_180));
    guest_call(ctx, PSO3_cosf);
    const f64 cr = ctx->fpr[1], one = (f64)r2f(ctx, R2_SPOT_ONE), zero = (f64)r2f(ctx, R2_SPOT_ZERO);
    const f64 two = (f64)r2f(ctx, R2_SPOT_TWO), m4 = (f64)r2f(ctx, R2_SPOT_M4), p4 = (f64)r2f(ctx, R2_SPOT_P4), m2 = (f64)r2f(ctx, R2_SPOT_M2);
    f64 a0 = one, a1 = zero, a2 = zero, d;
    switch ((u32)fn) {
    case 1: a0 = fs((f64)r2f(ctx, R2_SPOT_FLAT_A0) * cr); a1 = (f64)r2f(ctx, R2_SPOT_FLAT_A1); a2 = zero; break;   /* GX_SP_FLAT */
    case 2: d = fs(one / fs(one - cr)); a0 = fs(-cr * d); a1 = d; a2 = zero; break;            /* GX_SP_COS */
    case 3: d = fs(one / fs(one - cr)); a0 = zero; a1 = fs(-cr * d); a2 = d; break;            /* GX_SP_COS2 */
    case 4: {                                                                                   /* GX_SP_SHARP */
        const f64 sq = fs(fs(one - cr) * fs(one - cr));
        d = fs(one / sq);
        a0 = fs(d * fs(cr * fs(cr - two))); a1 = fs(two * d); a2 = -d; break;
    }
    case 5: {                                                                                   /* GX_SP_RING1 */
        d = fs(one / fs(fs(one - cr) * fs(one - cr)));
        a2 = fs(m4 * d); a1 = fs(fs(p4 * fs(one + cr)) * d); a0 = fs(a2 * cr); break;
    }
    case 6: {                                                                                   /* GX_SP_RING2 */
        d = fs(one / fs(fs(one - cr) * fs(one - cr)));
        a0 = fs(one - fs(d * fs(fs(two * cr) * cr))); a1 = fs(fs(p4 * cr) * d); a2 = fs(m2 * d); break;
    }
    default: a0 = one; a1 = zero; a2 = zero; break;                                             /* GX_SP_OFF */
    }
    put_f32_at(ctx, lt + GXLIGHT_ANGLE_ATTN, (f32)a0);
    put_f32_at(ctx, lt + GXLIGHT_ANGLE_ATTN + 4, (f32)a1);
    put_f32_at(ctx, lt + GXLIGHT_ANGLE_ATTN + 8, (f32)a2);
    port_frame_leave(ctx, 0x20);
}

/* GXInitLightDistAttn(light, f1 ref_dist, f2 ref_brightness, dist_fn) (original: 0x80335AC0): the
 * distance attenuation k0-k2 (light +0x1C..0x24): brightness ref_br at ref_dist for GX_DA_GENTLE
 * (1 / linear), MEDIUM (2 / half linear half quadratic), STEEP (3 / quadratic); off (k = 1, 0, 0)
 * for 0, a negative distance or a brightness outside 0 < br < 1 */
void port_GXInitLightDistAttn(CPUState* ctx) {
    const u32 lt = ctx->gpr[3];
    s32 fn = (s32)ctx->gpr[4];
    const f64 dist = ctx->fpr[1], br = ctx->fpr[2];
    const f64 zero = (f64)r2f(ctx, R2_SPOT_ZERO), one = (f64)r2f(ctx, R2_SPOT_ONE);
    if (!(dist >= zero)) fn = 0;
    if (br <= zero || br >= one) fn = 0;
    f64 k0 = one, k1 = zero, k2 = zero;
    if (fn == 1) {
        k1 = fs(fs(one - br) / fs(br * dist));
    } else if (fn == 2) {
        const f64 bd = fs(br * dist), h = fs((f64)r2f(ctx, R2_DISTATTN_HALF) * fs(one - br));
        k1 = fs(h / bd); k2 = fs(h / fs(dist * bd));
    } else if (fn == 3) {
        k2 = fs(fs(one - br) / fs(dist * fs(br * dist)));
    }
    put_f32_at(ctx, lt + GXLIGHT_DIST_ATTN, (f32)k0);
    put_f32_at(ctx, lt + GXLIGHT_DIST_ATTN + 4, (f32)k1);
    put_f32_at(ctx, lt + GXLIGHT_DIST_ATTN + 8, (f32)k2);
}

/* GXGetTexBufferSize(width, height, format, mipmap, max_lod) (original: 0x80335F3C): the bytes a
 * texture takes in memory: tiles across x tiles down x 32 (64 for RGBA8 / Z24X8), summed over
 * max_lod levels (halving each side, down to 1 x 1) when mipmapped */
void port_GXGetTexBufferSize(CPUState* ctx) {
    const u32 fmt = ctx->gpr[5];
    u32 w = ctx->gpr[3], h = ctx->gpr[4];
    const u32 f = leaf_frame_enter(ctx, 0x28);
    mem_write32(ctx, f + 0x24, ctx->gpr[31]);
    const u32 tx = fmt <= 0x3C ? COPY_TILES[fmt][0] : 0, ty = fmt <= 0x3C ? COPY_TILES[fmt][1] : 0;
    const u32 bpt = (fmt == 6 || fmt == 0x16) ? 0x40 : 0x20;
    const u32 mx = (1u << tx) - 1, my = (1u << ty) - 1;
    u32 size = 0;
    if ((ctx->gpr[6] & 0xFF) == 1) {
        for (u32 n = ctx->gpr[7] & 0xFF; n > 0; n--) {
            const u32 w16 = w & 0xFFFF, h16 = h & 0xFFFF;
            size += bpt * (u32)(((s32)(w16 + mx) >> tx) * ((s32)(h16 + my) >> ty));
            if (w16 == 1 && h16 == 1) break;
            w = w16 > 1 ? (u32)((s32)w16 >> 1) : 1;
            h = h16 > 1 ? (u32)((s32)h16 >> 1) : 1;
            w &= 0xFFFF; h &= 0xFFFF;
        }
    } else {
        size = bpt * (u32)(((s32)((w & 0xFFFF) + mx) >> tx) * ((s32)((h & 0xFFFF) + my) >> ty));
    }
    ctx->gpr[3] = size;
    ctx->gpr[1] += 0x28;
}

/* GXAdjustForOverscan(rmin, rmout, hor, ver) (original: 0x80334C04): a copy of the render mode
 * shrunk by hor / ver pixels on each side - the frame buffer and VI sizes by twice that, the EFB
 * height in proportion, the XFB height by ver (single-field non-progressive) or twice ver, the VI
 * origin moved by hor / ver */
void port_GXAdjustForOverscan(CPUState* ctx) {
    const u32 in = ctx->gpr[3], out = ctx->gpr[4];
    const u32 hor = ctx->gpr[5] & 0xFFFF, ver = ctx->gpr[6] & 0xFFFF;
    const u32 hor2 = (ctx->gpr[5] << 1) & 0xFFFE, ver2 = (ctx->gpr[6] << 1) & 0xFFFE;
    if (in != out) for (u32 k = 0; k < RMODE_SIZE; k += 4) mem_write32(ctx, out + k, mem_read32(ctx, in + k));
    mem_write16(ctx, out + RMODE_FB_WIDTH, (u16)(mem_read16(ctx, in + RMODE_FB_WIDTH) - hor2));
    const u32 efb = mem_read16(ctx, in + RMODE_EFB_HEIGHT), xfb = mem_read16(ctx, in + RMODE_XFB_HEIGHT);
    mem_write16(ctx, out + RMODE_EFB_HEIGHT, (u16)(efb - (xfb ? (ver2 * efb) / xfb : 0)));
    const int sf = mem_read32(ctx, in + RMODE_XFB_MODE) == 0 && (mem_read32(ctx, in + RMODE_TV_MODE) & 2) != 2;
    mem_write16(ctx, out + RMODE_XFB_HEIGHT, (u16)(mem_read16(ctx, in + RMODE_XFB_HEIGHT) - (sf ? ver : ver2)));
    mem_write16(ctx, out + RMODE_VI_WIDTH, (u16)(mem_read16(ctx, in + RMODE_VI_WIDTH) - hor2));
    mem_write16(ctx, out + RMODE_VI_HEIGHT, (u16)(mem_read16(ctx, in + RMODE_VI_HEIGHT) - ver2));
    mem_write16(ctx, out + RMODE_VI_X, (u16)(mem_read16(ctx, in + RMODE_VI_X) + hor));
    mem_write16(ctx, out + RMODE_VI_Y, (u16)(mem_read16(ctx, in + RMODE_VI_Y) + ver));
}

/* sqrt as the SDK's inline: frsqrte, three Newton steps in double, the product rounded to single
 * (frsp); only for x > 0 */
static f64 gx_sqrtf(CPUState* ctx, f64 x) {
    f64 y = 0;
    if (!ppc_frsqrte(ctx, x, &y)) port_branch("GX: frsqrte refused");
    for (u32 k = 0; k < 3; k++) y = (0.5 * y) * (3.0 - x * (y * y));
    return (f64)(f32)(x * y);
}
/* GXInitFogAdjTable(table, width, projmtx[4][4]) (original: 0x80337D90): the 10 range-adjust
 * factors (u16, 12 bits): for the screen columns 32, 64, ... 320 of a `width`-wide screen, 256 x
 * sqrt(1 + (x / near-plane distance)^2), from the projection (m[3][3] == 0: perspective). f23-f31
 * are saved as the original. */
void port_GXInitFogAdjTable(CPUState* ctx) {
    u32 tbl = ctx->gpr[3];
    const u32 width = ctx->gpr[4] & 0xFFFF, pm = ctx->gpr[5];
    const u32 f = port_frame_enter(ctx, 0x80);
    for (u32 r = 31, at = 0x78; r >= 23; r--, at -= 8) {
        union { f64 d; u64 u; } x = { ctx->fpr[r] };
        mem_write32(ctx, f + at, (u32)(x.u >> 32)); mem_write32(ctx, f + at + 4, (u32)x.u);
    }
    for (u32 r = 29; r <= 31; r++) mem_write32(ctx, f + 0x2C + (r - 29) * 4, ctx->gpr[r]);
    const f64 one = (f64)r2f(ctx, R2_FOG_ONE);
    #define PM(i) ((f64)bitsf(mem_read32(ctx, pm + 4 * (i))))
    f64 nz, xi;
    if (PM(15) == 0.0) {
        nz = fs(PM(11) / fs(PM(10) - one));
        xi = fs(fs(nz * fs(one + PM(2))) / PM(0));
    } else {
        nz = fs(fs(one + PM(11)) / PM(10));
        xi = fs(-fs(PM(3) - one) / PM(0));
    }
    #undef PM
    const f64 nz2 = fs(nz * nz);
    const f64 step = fs((f64)r2f(ctx, R2_FOG_TWO) / u32_single_at(ctx, f + 0x20, width));
    const f64 zero = (f64)r2f(ctx, R2_FOG_ZERO), k = (f64)r2f(ctx, R2_FOGADJ_SCALE);
    for (u32 i = 0; i < 10; i++) {
        const f64 x = fs(fs(fs(u32_single_at(ctx, f + 0x20, (i + 1) << 5) * step) * xi));
        f64 r = fs(one + fs(fs(x * x) / nz2));
        if (r > zero) { r = gx_sqrtf(ctx, r); put_f32_at(ctx, f + 0x14, (f32)r); }
        ctx->fpr[1] = fs(k * r); ctx->ps1[1] = ctx->fpr[1];
        guest_call(ctx, PSO3_cvt_fp2unsigned);
        mem_write16(ctx, tbl, (u16)(ctx->gpr[3] & 0xFFF));
        tbl += 2;
    }
    port_frame_leave(ctx, 0x80);
}

/* GXProject(f1 x, f2 y, f3 z, mtx, proj[7], viewport[6], *sx, *sy, *sz) (original: 0x803383E8): a
 * model-space point through the position matrix and the projection (proj[0] 0: perspective, w =
 * 1 / -z) to window coordinates */
void port_GXProject(CPUState* ctx) {
    const u32 m = ctx->gpr[3], p = ctx->gpr[4], vp = ctx->gpr[5];
    const f64 x = ctx->fpr[1], y = ctx->fpr[2], z = ctx->fpr[3];
    #define M(i) ((f64)bitsf(mem_read32(ctx, m + 4 * (i))))
    #define P(i) ((f64)bitsf(mem_read32(ctx, p + 4 * (i))))
    #define V(i) ((f64)bitsf(mem_read32(ctx, vp + 4 * (i))))
    const f64 ex = fs(M(3) + fs(fs(M(2) * z) + fs(fs(M(0) * x) + fs(M(1) * y))));
    const f64 ey = fs(M(7) + fs(fs(M(6) * z) + fs(fs(M(4) * x) + fs(M(5) * y))));
    const f64 ez = fs(M(11) + fs(fs(M(10) * z) + fs(fs(M(8) * x) + fs(M(9) * y))));
    f64 xc, yc, zc, w;
    if ((f64)r2f(ctx, R2_PROJECT_PERSPECTIVE) == P(0)) {
        w = fs((f64)r2f(ctx, R2_PROJECT_ONE) / -ez);
        xc = fs(fs(ex * P(1)) + fs(ez * P(2)));
        yc = fs(fs(ey * P(3)) + fs(ez * P(4)));
        zc = fs(P(6) + fs(ez * P(5)));
    } else {
        xc = fs(P(2) + fs(ex * P(1)));
        yc = fs(P(4) + fs(ey * P(3)));
        zc = fs(P(6) + fs(ez * P(5)));
        w = (f64)r2f(ctx, R2_PROJECT_ONE);
    }
    const f64 h = (f64)r2f(ctx, R2_VP_HALF);
    put_f32_at(ctx, ctx->gpr[6], (f32)fs(fs(V(2) * h) + fs(V(0) + fs(w * fs(fs(xc * V(2)) * h)))));
    put_f32_at(ctx, ctx->gpr[7], (f32)fs(fs(V(3) * h) + fs(V(1) + fs(w * fs(fs(-yc * V(3)) * h)))));
    put_f32_at(ctx, ctx->gpr[8], (f32)fs(V(5) + fs(w * fs(zc * fs(V(5) - V(4))))));
    #undef M
    #undef P
    #undef V
}
