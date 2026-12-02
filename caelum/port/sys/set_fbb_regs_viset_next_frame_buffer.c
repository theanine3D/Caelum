/* l3 - logic batch 3 (pso_ep3_hw_sdk_boundary.md step 3, 2026-11-22): the Dolphin VI driver's frame-buffer bookkeeping
 * as readable C. VISetNextFrameBuffer / VIFlush only update the driver's RAM state: the frame-buffer addresses go into a
 * shadow of the VI registers plus a 64-bit "changed" mask, and VIFlush moves the changed registers into the copy the
 * retrace interrupt would write to the hardware. On the PC the retrace interrupt never runs (Aurora presents), so this
 * is pure logic - kept exact because the game and the driver read that state back. Both run once per frame.
 *
 *   0x80324970 setFbbRegs   0x8032573C VISetNextFrameBuffer   0x8032560C VIFlush
 */
#include "port.h"

static const u32 VI = G_VI_SHDW;                 /* regs[] (u16) +0, shdwRegs[] +120, HorVer +240 */
enum { VI_SHDW = 120, VI_HORVER = 240 };
/* HorVer fields used here */
enum { HV_DISPPOSY = 10, HV_PANPOSY = 14, HV_PANPOSX = 22, HV_FBMODE = 32, HV_WPL = 44, HV_BUFADDR = 48, HV_XOF = 60,
       HV_THREED = 68, HV_RBUFADDR = 72, HV_TFBB = 52, HV_BFBB = 56, HV_RTFBB = 76, HV_RBFBB = 80 };
static const u32 G_CHANGED_HI = G_CHANGED_HI_8057E778, G_CHANGED_LO = G_VI_CHANGED_LO,   /* the 64-bit "changed" register mask */
                 G_CHANGEMODE = G_CHANGEMODE_8057E774, G_SHDW_CHANGEMODE = G_VI_SHDW_CHANGE_MODE,
                 G_SHDW_CHANGED_HI = G_SHDW_CHANGED_HI_8057E788, G_SHDW_CHANGED_LO = G_VI_SHDW_CHANGED_LO,
                 G_FLUSHFLAG = G_FLUSHFLAG_8057E758, G_NEXTBUFADDR = SMALL_DATA_BELOW(14216), G_FBSET = SMALL_DATA_BELOW(14208);

/* machine state register: external-interrupt-enable bit (bit 15 counted from the LSB) */
#define MSR_EE 0x8000u
#define MSR_EE_SHIFT 15
/* VI frame-buffer addresses below 16 MB fit the 24-bit register fields; any above need the 32-byte-unit "shifted" form */
#define FB_ADDR_LIMIT_16MB 0x01000000u
/* the top 2 bits of a frame-buffer address (cache / uncached mirror bits) are cleared */
#define FB_ADDR_MASK 0x3FFFFFFFu
/* stack frames (bytes) and saved-register slots of the ports below */
enum { SETFBB_FRAME = 72, SETFBB_SAVED_R31 = 68,
       VISNFB_FRAME = 24, VISNFB_SAVED_R31 = 20, VISNFB_SAVED_R30 = 16,
       VIFLUSH_FRAME = 32, VIFLUSH_SAVED_R31 = 28, VIFLUSH_SAVED_R30 = 24, VIFLUSH_SAVED_R29 = 20, VIFLUSH_SAVED_R28 = 16 };

static inline u32 rd(CPUState* ctx, u32 a) { return mem_read32(ctx, a); }
static inline void wr(CPUState* ctx, u32 a, u32 v) { mem_write32(ctx, a, v); }

/* OSDisableInterrupts: clear MSR[EE]; returns the previous EE bit (also left in r3, old MSR in r4 / new in r4) */
static u32 int_disable(CPUState* ctx) {
    const u32 msr = ctx->msr;
    ctx->gpr[4] = msr & ~MSR_EE;
    ctx->msr = ctx->gpr[4];
    return ctx->gpr[3] = (msr >> MSR_EE_SHIFT) & 1u;
}
/* OSRestoreInterrupts: set or clear MSR[EE] according to `level` (the value int_disable returned) */
static void int_restore(CPUState* ctx, u32 level) {
    const u32 msr = ctx->msr;
    ctx->gpr[4] = msr;
    ctx->gpr[5] = level ? (msr | MSR_EE) : (msr & ~MSR_EE);
    ctx->msr = ctx->gpr[5];
    ctx->gpr[3] = (msr >> MSR_EE_SHIFT) & 1u;
}
/* mark VI register `reg` changed (bit 63 - reg of the 64-bit mask; all of these registers are in the high word) */
static void mark_changed(CPUState* ctx, u32 reg) { wr(ctx, G_CHANGED_HI, rd(ctx, G_CHANGED_HI) | (1u << (31 - reg))); }

/* calcFbbs: the top / bottom field addresses of a frame buffer (fields swapped on odd display lines), top 2 bits cleared */
static void calc_fbbs(CPUState* ctx, u32 hv, u32 buf, u32 tfbb_at, u32 bfbb_at) {
    const u32 line = (u32)mem_read8(ctx, hv + HV_WPL) << 5;                 /* bytes per line */
    u32 t = buf + ((mem_read16(ctx, hv + HV_PANPOSX) << 1) & ~31u) + line * mem_read16(ctx, hv + HV_PANPOSY);
    u32 b = rd(ctx, hv + HV_FBMODE) == 0 ? t : t + line;                    /* field mode: same buffer, else next line */
    wr(ctx, tfbb_at, t);
    wr(ctx, bfbb_at, b);
    const s32 dispy = (s32)mem_read16(ctx, hv + HV_DISPPOSY);
    if (dispy % 2 == 1) { wr(ctx, tfbb_at, b); wr(ctx, bfbb_at, t); }
    wr(ctx, tfbb_at, rd(ctx, tfbb_at) & FB_ADDR_MASK);
    wr(ctx, bfbb_at, rd(ctx, bfbb_at) & FB_ADDR_MASK);
}

/* setFbbRegs(HorVer*, tfbb*, bfbb*, rtfbb*, rbfbb*): the field addresses of the left (and in 3D the right) buffer, in
 * 32-byte units when any is beyond 16 MB ("shifted"), into VI registers 14/15 (top), 18/19 (bottom), 16/17 and 20/21
 * (right eye), each marked changed. */
static void set_fbb_regs(CPUState* ctx, u32 hv, u32 tp, u32 bp, u32 rtp, u32 rbp) {
    calc_fbbs(ctx, hv, rd(ctx, hv + HV_BUFADDR), tp, bp);
    const bool three_d = rd(ctx, hv + HV_THREED) != 0;
    if (three_d) calc_fbbs(ctx, hv, rd(ctx, hv + HV_RBUFADDR), rtp, rbp);
    const u32 shifted = (rd(ctx, tp) < FB_ADDR_LIMIT_16MB && rd(ctx, bp) < FB_ADDR_LIMIT_16MB && rd(ctx, rtp) < FB_ADDR_LIMIT_16MB &&
                         rd(ctx, rbp) < FB_ADDR_LIMIT_16MB) ? 0u : 1u;
    if (shifted) {
        wr(ctx, tp, rd(ctx, tp) >> 5); wr(ctx, bp, rd(ctx, bp) >> 5);
        wr(ctx, rtp, rd(ctx, rtp) >> 5); wr(ctx, rbp, rd(ctx, rbp) >> 5);
    }
    const u32 t = rd(ctx, tp), b = rd(ctx, bp);
    mem_write16(ctx, VI + 2 * 15, (u16)t);
    mark_changed(ctx, 15);
    mem_write16(ctx, VI + 2 * 14, (u16)((t >> 16) | ((u32)mem_read8(ctx, hv + HV_XOF) << 8) | (shifted << 12)));
    mark_changed(ctx, 14);
    mem_write16(ctx, VI + 2 * 19, (u16)b);
    mark_changed(ctx, 19);
    mem_write16(ctx, VI + 2 * 18, (u16)(b >> 16));
    mark_changed(ctx, 18);
    ctx->gpr[3] = hv;
    if (three_d) {
        const u32 rt = rd(ctx, rtp), rb = rd(ctx, rbp);
        mem_write16(ctx, VI + 2 * 17, (u16)rt);
        mark_changed(ctx, 17);
        mem_write16(ctx, VI + 2 * 16, (u16)(rt >> 16));
        mark_changed(ctx, 16);
        mem_write16(ctx, VI + 2 * 21, (u16)rb);
        mark_changed(ctx, 21);
        mem_write16(ctx, VI + 2 * 20, (u16)(rb >> 16));
        mark_changed(ctx, 20);
        ctx->gpr[3] = rd(ctx, G_CHANGED_LO);
    }
}

/** setFbbRegs(hv, tfbb*, bfbb*, rtfbb*, rbfbb*). Original 0x80324970 (leaf, 72-byte frame: r31 saved). */
void port_setFbbRegs(CPUState* ctx) {
    const u32 sp = ctx->gpr[1] - SETFBB_FRAME;
    wr(ctx, sp, ctx->gpr[1]);
    wr(ctx, sp + SETFBB_SAVED_R31, ctx->gpr[31]);
    set_fbb_regs(ctx, ctx->gpr[3], ctx->gpr[4], ctx->gpr[5], ctx->gpr[6], ctx->gpr[7]);
}

/** VISetNextFrameBuffer(fb) - the frame buffer to show from the next retrace: stored in HorVer, "frame buffer set",
 * and the field registers recomputed (setFbbRegs into HorVer's tfbb / bfbb / rtfbb / rbfbb). Original 0x8032573C
 * (24-byte frame, r30 / r31 saved). */
void port_VISetNextFrameBuffer(CPUState* ctx) {
    const u32 fb = ctx->gpr[3], lr0 = ctx->lr, s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, VISNFB_FRAME);
    wr(ctx, sp + VISNFB_SAVED_R31, s31);
    wr(ctx, sp + VISNFB_SAVED_R30, s30);
    /* no retrace interrupt while the driver state is half updated */
    const u32 level = int_disable(ctx);
    /* remember the buffer and flag that one was set */
    const u32 hv = VI + VI_HORVER;
    wr(ctx, hv + HV_BUFADDR, fb);
    wr(ctx, G_FBSET, 1);
    wr(ctx, sp - SETFBB_FRAME, sp);                                    /* setFbbRegs' frame (its back chain and saved r31 = VI) */
    wr(ctx, sp - SETFBB_FRAME + SETFBB_SAVED_R31, VI);
    set_fbb_regs(ctx, hv, hv + HV_TFBB, hv + HV_BFBB, hv + HV_RTFBB, hv + HV_RBFBB);
    int_restore(ctx, level);
    ctx->gpr[30] = s30; ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, VISNFB_FRAME);
}

/** VIFlush() - hand the changed registers to the retrace: the change-mode and changed masks are merged into their
 * shadow copies, each changed register (highest first) is copied into shdwRegs and its bit cleared, then the flush
 * flag is set and the next buffer address recorded. Original 0x8032560C (32-byte frame, r28-r31 saved). */
void port_VIFlush(CPUState* ctx) {
    const u32 lr0 = ctx->lr, s28 = ctx->gpr[28], s29 = ctx->gpr[29], s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, VIFLUSH_FRAME);
    wr(ctx, sp + VIFLUSH_SAVED_R31, s31); wr(ctx, sp + VIFLUSH_SAVED_R30, s30);
    wr(ctx, sp + VIFLUSH_SAVED_R29, s29); wr(ctx, sp + VIFLUSH_SAVED_R28, s28);
    const u32 level = int_disable(ctx);
    ctx->gpr[30] = level;
    /* merge the change-mode and changed masks into the shadow (retrace-side) masks */
    wr(ctx, G_SHDW_CHANGEMODE, rd(ctx, G_SHDW_CHANGEMODE) | rd(ctx, G_CHANGEMODE));
    wr(ctx, G_CHANGEMODE, 0);
    wr(ctx, G_SHDW_CHANGED_LO, rd(ctx, G_SHDW_CHANGED_LO) | rd(ctx, G_CHANGED_LO));
    wr(ctx, G_SHDW_CHANGED_HI, rd(ctx, G_SHDW_CHANGED_HI) | rd(ctx, G_CHANGED_HI));
    /* copy every changed register into shdwRegs, highest first, clearing its bit */
    for (;;) {
        const u64 changed = ((u64)rd(ctx, G_CHANGED_HI) << 32) | rd(ctx, G_CHANGED_LO);
        if (changed == 0) break;
        const u32 idx = (u32)__builtin_clzll(changed);      /* the highest changed register first */
        mem_write16(ctx, VI + VI_SHDW + 2 * idx, mem_read16(ctx, VI + 2 * idx));
        const u64 left = changed & ~(1ull << (63 - idx));
        wr(ctx, G_CHANGED_LO, (u32)left);
        wr(ctx, G_CHANGED_HI, (u32)(left >> 32));
    }
    /* tell the retrace there is a flush pending, and which buffer it shows */
    wr(ctx, G_FLUSHFLAG, 1);
    wr(ctx, G_NEXTBUFADDR, rd(ctx, VI + VI_HORVER + HV_BUFADDR));
    int_restore(ctx, level);
    ctx->gpr[28] = s28; ctx->gpr[29] = s29; ctx->gpr[30] = s30; ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, VIFLUSH_FRAME);
}
