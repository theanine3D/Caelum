/* hw2e - Dolphin SDK EXI and SI driver functions (batch hw2, 2026-11-23), ported exactly as the recompiled code
 * behaves on the host (temp/hw2/HW_RULES.md): every hardware register access (0xCC0064xx SI, 0xCC0068xx EXI,
 * 0xCC00206C VI) is kept as a mem_read* / mem_write* in the original's order and width; no register value is assumed.
 * The interrupt disable / restore calls are mirrored inline (they only flip MSR[EE]); every other callee is a
 * guest_call with the callee-saved registers holding what the original keeps in them, and LR mirrored.
 *
 *   0x803E15AC EXISync              0x803E18BC __EXIProbe          0x803E1D2C EXISelect
 *   0x803E1E58 EXIDeselect          0x803E2318 EXIInit
 *   0x803E3834 SIEnablePollingInterrupt                            0x803E3A8C SIInit
 *   0x803E3B40 __SITransfer         0x803E3DEC SISetXY             0x803E49F8 SISetSamplingRate
 */
#include "port.h"

static inline u32 rd(CPUState* ctx, u32 a) { return mem_read32(ctx, a); }
static inline void wr(CPUState* ctx, u32 a, u32 v) { mem_write32(ctx, a, v); }

/* PowerPC srw / slw: the shift amount is the low 6 bits; 32..63 shift everything out */
static inline u32 ppc_srw(u32 v, u32 n) { n &= 0x3Fu; return n > 31 ? 0u : v >> n; }
static inline u32 ppc_slw(u32 v, u32 n) { n &= 0x3Fu; return n > 31 ? 0u : v << n; }

/* OSDisableInterrupts / OSRestoreInterrupts as the originals (0x8031A420 / 0x8031A448) leave r3 / r4 / r5 */
static u32 int_disable(CPUState* ctx) {
    const u32 msr = ctx->msr;
    ctx->gpr[4] = msr & ~0x8000u;
    ctx->msr = ctx->gpr[4];
    return ctx->gpr[3] = (msr >> 15) & 1u;
}
static void int_restore(CPUState* ctx, u32 level) {
    const u32 msr = ctx->msr;
    ctx->gpr[4] = msr;
    ctx->gpr[5] = level ? (msr | 0x8000u) : (msr & ~0x8000u);
    ctx->msr = ctx->gpr[5];
    ctx->gpr[3] = (msr >> 15) & 1u;
}

/* stmw / stw run of the prologue: r<first>..r31 into the frame at `at`, remembered in keep[] for the epilogue */
static void spill(CPUState* ctx, u32 at, int first, u32* keep) {
    for (int r = first; r < 32; r++) { keep[r] = ctx->gpr[r]; wr(ctx, at + 4u * (u32)(r - first), ctx->gpr[r]); }
}
static void unspill(CPUState* ctx, int first, const u32* keep) {
    for (int r = first; r < 32; r++) ctx->gpr[r] = keep[r];
}

/* ---- callees ---- */
static const u32 FN_OSGETDICONFIG = SDK___OSGetDIConfig;
static const u32 FN_OSGETCONSOLETYPE = PSO3_OS_GetHeapBase;   /* OSGetConsoleType (game_symbols: PSO3_OS_GetHeapBase) */
static const u32 FN_OSGETTIME = SDK_OSGetTime;
static const u32 FN_DIV2I = SDK___div2i;              /* __div2i: signed 64-bit divide */
static const u32 FN_OSMASKINTERRUPTS = SDK___OSMaskInterrupts, FN_OSUNMASKINTERRUPTS = SDK___OSUnmaskInterrupts;
static const u32 FN_OSSETINTERRUPTHANDLER = SDK___OSSetInterruptHandler, FN_OSREGISTERVERSION = SDK_OSRegisterVersion;
static const u32 FN_OSREPORT = SDK_OSReport, FN_VIGETTVFORMAT = SDK_VIGetTvFormat;
static const u32 FN_EXIPROBE = 0x803E18BCu;           /* __EXIProbe */
static const u32 FN_EXIGETID = 0x803E26FCu;           /* EXIGetID(chan, dev, &id) */
static const u32 FN_803E2D50 = 0x803E2D50u;           /* called by EXIInit for a 0x07010000 device (args chan, dev) */
static const u32 FN_SISETSAMPLINGRATE = SDK_SISetSamplingRate, FN_SISETXY = SDK_SISetXY;
static const u32 FN_SI_CHAN_INIT = 0x803E4588u;       /* per-channel SI init called by SIInit (arg chan) */
static const u32 FN_EXI_INTR_HANDLER = 0x803E1F68u, FN_EXI_TC_HANDLER = 0x803E2030u,
                 FN_EXI_EXT_HANDLER = 0x803E2248u;    /* EXIIntrruptHandler / TCIntrruptHandler / EXTIntrruptHandler */
static const u32 FN_SI_INTR_HANDLER = SDK___SITransfer;    /* SIInterruptHandler (game_symbols calls it __SITransfer) */

/* ---- EXI ---- */
static const u32 EXI_ECB = G_EXI_CB;               /* Ecb[3], 64 bytes per channel (EXIControl) */
enum {
    ECB_STATE = 0x0C,     /* state bits below */
    ECB_IMMLEN = 0x10,    /* pending immediate transfer length (s32) */
    ECB_IMMBUF = 0x14,    /* its destination buffer */
    ECB_DEV = 0x18,       /* device locked by EXILock */
    ECB_IDTIME = 0x20,    /* time the device id was read (0 = re-read) */
};
enum { EXI_DMA = 0x1, EXI_IMM = 0x2, EXI_SELECTED = 0x4, EXI_ATTACHED = 0x8, EXI_LOCKED = 0x10 };
static const u32 EXI_REG = 0xCC006800u;               /* 20 bytes per channel */
enum { EXI_CPR = 0x00, EXI_CR = 0x0C, EXI_DATA = 0x10 };
static const u32 EXI_PROBE_TIME = 0x800030C0u;        /* lowmem: per-channel probe start time (s32, 1/100 s + 1) */
static const u32 BUS_CLOCK = 0x800000F8u;             /* OSBusClock */
static const u32 BOOT_DEV_ID = 0x800030E6u;           /* lowmem u16 (0x8200 = development boot) */
enum { ECB_SIZE = 0x40, EXI_REG_STRIDE = 0x14 };      /* bytes per channel: EXIControl block / hardware registers */
static const u32 EXI_ID_DEV2_BUF = G_EXI_ID_DEV2_BUF;       /* r13 - 0x2C18: where EXIInit stores device 2's id */
static const u32 EXI_PROBE_ONLY_FLAG = G_EXI_PROBE_ONLY_FLAG;   /* r13 - 0x3930: nonzero = EXIInit only probes channels 0 / 1 */
static const u32 EXI_VERSION_STR = G_EXI_VERSION_STR;       /* r13 - 0x5F00: EXI version string */
static const u32 SI_VERSION_STR = G_SI_VERSION_STR;        /* r13 - 0x5EF8: SI version string */
static const u32 VI_CLOCK_REG = 0xCC00206Cu;          /* VI clock select register (bit 0 = 54 MHz) */
enum { EXI_ID_MEMCARD_DEV = 0x07010000 };             /* id of the device EXIInit looks for on channels 0 / 1 */
enum { STK_EXI_ID = 8 };                              /* EXIInit: sp + 8, word receiving a device id */

static inline u32 exi_ecb(u32 chan) { return EXI_ECB + (chan << 6); }
static inline u32 exi_reg(u32 chan) { return EXI_REG + chan * 20u; }

/* forget a channel's device id time (idTime and the lowmem probe time), as __EXIProbe does on a detach */
static void exi_forget_probe(CPUState* ctx, u32 ecb, u32 chan) {
    wr(ctx, ecb + ECB_IDTIME, 0);
    wr(ctx, EXI_PROBE_TIME + (chan << 2), 0);
}

/** EXISync(chan) -> TRUE when the channel's transfer finished and was completed (FALSE if nothing was selected or
 * the special case below applies). Busy-waits on the EXI control register's TSTART bit while the channel stays
 * selected; then, interrupts off, completes the transfer (an immediate read copies the data register's bytes,
 * big-endian, into the buffer) and clears the DMA / IMM state. The result is TRUE unless DI config is 0xFF, the
 * console is not a development one (type & 0xF0000000 != 0x20000000), the transfer was a 4-byte imm read with no
 * clock bits, the data register held a known id (0x01010000 / 0x05070000 / 0x04220001) and lowmem 0x800030E6 is
 * not 0x8200. Original 0x803E15AC EXISync, 147 instructions (48-byte frame, r27-r31 saved). */
void port_EXISync(CPUState* ctx)
{
    const u32 chan = ctx->gpr[3], lr0 = ctx->lr;
    u32 keep[32];
    const u32 sp = port_frame_enter(ctx, 0x30);
    spill(ctx, sp + 0x1C, 27, keep);
    const u32 ecb = exi_ecb(chan), regs = exi_reg(chan);
    u32 rc = 0;
    ctx->gpr[31] = ecb; ctx->gpr[28] = rc; ctx->gpr[30] = chan * 20u; ctx->gpr[29] = regs;
    while (rd(ctx, ecb + ECB_STATE) & EXI_SELECTED) {
        if (rd(ctx, regs + EXI_CR) & 1u) continue;               /* TSTART: still transferring */
        const u32 level = int_disable(ctx);
        ctx->gpr[27] = level;
        if (rd(ctx, ecb + ECB_STATE) & EXI_SELECTED) {
            /* CompleteTransfer (inlined) */
            if (rd(ctx, ecb + ECB_STATE) & (EXI_DMA | EXI_IMM)) {
                if (rd(ctx, ecb + ECB_STATE) & EXI_IMM) {
                    const s32 len = (s32)rd(ctx, ecb + ECB_IMMLEN);
                    if (len != 0) {
                        u32 buf = rd(ctx, ecb + ECB_IMMBUF);
                        const u32 data = rd(ctx, regs + EXI_DATA);
                        if (len > 0) {
                            for (s32 i = 0; i < len; i++)    /* byte i = data >> (3 - i) * 8, srw semantics */
                                mem_write8(ctx, buf++, (u8)ppc_srw(data, (u32)(3 - i) << 3));
                            ctx->ctr = 0;                    /* the bdnz loops ran out */
                        }
                    }
                }
                wr(ctx, ecb + ECB_STATE, rd(ctx, ecb + ECB_STATE) & ~(u32)(EXI_DMA | EXI_IMM));
            }
            const u32 di = guest_call(ctx, FN_OSGETDICONFIG);
            ctx->lr = 0x803E1744u;
            if (di != 0xFFu) {
                rc = 1;
            } else {
                const u32 type = guest_call(ctx, FN_OSGETCONSOLETYPE);
                ctx->lr = 0x803E1750u;
                if ((type & 0xF0000000u) == 0x20000000u
                    || rd(ctx, ecb + ECB_IMMLEN) != 4u
                    || (rd(ctx, regs + EXI_CPR) & 0x70u)) {
                    rc = 1;
                } else {
                    /* each comparison re-reads the data register, as the original */
                    if (rd(ctx, regs + EXI_DATA) == 0x01010000u || rd(ctx, regs + EXI_DATA) == 0x05070000u
                        || rd(ctx, regs + EXI_DATA) == 0x04220001u) {
                        if (mem_read16(ctx, BOOT_DEV_ID) == 0x8200u) rc = 1;
                    } else {
                        rc = 1;
                    }
                }
            }
            ctx->gpr[28] = rc;
        }
        int_restore(ctx, level);
        break;
    }
    ctx->gpr[3] = rc;
    unspill(ctx, 27, keep);
    ctx->lr = ctx->gpr[0] = lr0;
    port_frame_leave(ctx, 0x30);
}

/** __EXIProbe(chan) -> TRUE while a device is (still) attached to the channel. Channel 2 always answers TRUE.
 * Reads the channel's parameter register: on an unattached channel an EXT interrupt is acknowledged (and the probe
 * time cleared); a present device (EXT bit) counts as attached only 3/100 s after it was first seen (the start time
 * kept in lowmem 0x800030C0 + chan * 4, OSGetTime / (bus clock / 4000) / 100 + 1); an absent one clears the probe
 * time. On an attached channel a missing device or a pending EXT interrupt clears the probe time and answers FALSE.
 * Original 0x803E18BC, 93 instructions (40-byte frame, r27-r31 saved). */
void port_EXIProbe(CPUState* ctx)
{
    const u32 chan = ctx->gpr[3], lr0 = ctx->lr;
    u32 keep[32];
    const u32 sp = port_frame_enter(ctx, 0x28);
    spill(ctx, sp + 0x14, 27, keep);
    u32 ecb = exi_ecb(chan);
    ctx->gpr[28] = chan; ctx->gpr[31] = ecb;
    if ((s32)chan == 2) {
        ctx->gpr[3] = 1;
    } else {
        u32 rc = 1;
        ctx->gpr[29] = rc;
        const u32 level = int_disable(ctx);
        ctx->gpr[30] = level;
        const u32 regs = exi_reg(chan);
        const u32 cpr = rd(ctx, regs + EXI_CPR);
        if (!(rd(ctx, ecb + ECB_STATE) & EXI_ATTACHED)) {
            if (cpr & 0x800u) {                                  /* EXT interrupt: acknowledge it */
                wr(ctx, regs + EXI_CPR, (rd(ctx, regs + EXI_CPR) & 0x7F5u) | 0x800u);
                exi_forget_probe(ctx, ecb, chan);
            }
            if (cpr & 0x1000u) {                                 /* a device is present */
                ctx->gpr[31] = 0x80000000u;                      /* the original reuses r31 for lowmem */
                const u32 per_ms = (u32)(((u64)(rd(ctx, BUS_CLOCK) >> 2) * 0x10624DD3u) >> 32) >> 6;
                ctx->gpr[27] = per_ms;
                guest_call(ctx, FN_OSGETTIME);
                ctx->lr = 0x803E1974u;
                guest_call(ctx, FN_DIV2I, ctx->gpr[3], ctx->gpr[4], 0u, per_ms);
                ctx->lr = 0x803E1980u;
                guest_call(ctx, FN_DIV2I, ctx->gpr[3], ctx->gpr[4], 0u, 100u);
                ctx->lr = 0x803E198Cu;
                const u32 now = ctx->gpr[4] + 1u;
                const u32 seen = EXI_PROBE_TIME + (chan << 2);
                if (rd(ctx, seen) == 0) wr(ctx, seen, now);
                if ((s32)(now - rd(ctx, seen)) < 3) rc = 0;     /* not long enough yet */
            } else {
                exi_forget_probe(ctx, ecb, chan);
                rc = 0;
            }
        } else if (!(cpr & 0x1000u) || (cpr & 0x800u)) {         /* attached, but gone or re-inserted */
            exi_forget_probe(ctx, ecb, chan);
            rc = 0;
        }
        int_restore(ctx, level);
        ctx->gpr[3] = rc;
    }
    unspill(ctx, 27, keep);
    ctx->lr = ctx->gpr[0] = lr0;
    port_frame_leave(ctx, 0x28);
}

/** EXISelect(chan, dev, freq) -> TRUE when the channel is now selected for device `dev` at clock `freq`. Fails if
 * the channel is already selected, or (channels 0 / 1) if device 0 is not attached and does not probe present, or
 * the channel is not locked for `dev`. Sets the SELECTED state, writes the chip select (1 << dev) << 7 and clock
 * freq << 4 into the parameter register (keeping its interrupt mask bits 0x405) and, for an attached channel, masks
 * its EXT interrupt (0x00100000 channel 0, 0x00020000 channel 1). Original 0x803E1D2C, 75 instructions (48-byte
 * frame, r27-r31 saved). */
void port_EXISelect(CPUState* ctx)
{
    const u32 chan = ctx->gpr[3], dev = ctx->gpr[4], freq = ctx->gpr[5], lr0 = ctx->lr;
    u32 keep[32];
    const u32 sp = port_frame_enter(ctx, 0x30);
    spill(ctx, sp + 0x1C, 27, keep);
    const u32 ecb = exi_ecb(chan);
    ctx->gpr[27] = chan; ctx->gpr[28] = dev; ctx->gpr[29] = freq; ctx->gpr[31] = ecb;
    const u32 level = int_disable(ctx);
    ctx->gpr[30] = level;
    int ok = 1;
    if (rd(ctx, ecb + ECB_STATE) & EXI_SELECTED) {
        ok = 0;
    } else if ((s32)chan != 2) {
        if (dev == 0 && !(rd(ctx, ecb + ECB_STATE) & EXI_ATTACHED)) {
            const u32 present = guest_call(ctx, FN_EXIPROBE, chan);
            ctx->lr = 0x803E1D90u;
            if (present == 0) ok = 0;
        }
        if (ok && (!(rd(ctx, ecb + ECB_STATE) & EXI_LOCKED) || rd(ctx, ecb + ECB_DEV) != dev)) ok = 0;
    }
    if (!ok) {
        int_restore(ctx, level);
        ctx->gpr[3] = 0;
    } else {
        wr(ctx, ecb + ECB_STATE, rd(ctx, ecb + ECB_STATE) | EXI_SELECTED);
        const u32 regs = exi_reg(chan);
        const u32 cpr = rd(ctx, regs + EXI_CPR) & 0x405u;
        wr(ctx, regs + EXI_CPR, cpr | ppc_slw(1u, dev) << 7 | freq << 4);
        if (rd(ctx, ecb + ECB_STATE) & EXI_ATTACHED) {
            if ((s32)chan == 0) {
                guest_call(ctx, FN_OSMASKINTERRUPTS, 0x00100000u);
                ctx->lr = 0x803E1E2Cu;
            } else if ((s32)chan == 1) {
                guest_call(ctx, FN_OSMASKINTERRUPTS, 0x00020000u);
                ctx->lr = 0x803E1E34u;
            }
        }
        int_restore(ctx, level);
        ctx->gpr[3] = 1;
    }
    unspill(ctx, 27, keep);
    ctx->lr = ctx->gpr[0] = lr0;
    port_frame_leave(ctx, 0x30);
}

/** EXIDeselect(chan) -> TRUE when deselected (and, for channels 0 / 1 that had device 0 selected, it still probes
 * present); FALSE if the channel was not selected. Clears SELECTED, drops the chip select and clock bits of the
 * parameter register (keeps 0x405) and unmasks the EXT interrupt of an attached channel 0 / 1. Original 0x803E1E58,
 * 68 instructions (32-byte frame, r28-r31 saved). */
void port_EXIDeselect(CPUState* ctx)
{
    const u32 chan = ctx->gpr[3], lr0 = ctx->lr;
    u32 keep[32];
    const u32 sp = port_frame_enter(ctx, 0x20);
    spill(ctx, sp + 0x10, 28, keep);
    const u32 ecb = exi_ecb(chan);
    ctx->gpr[31] = chan; ctx->gpr[30] = ecb;
    const u32 level = int_disable(ctx);
    ctx->gpr[28] = level;
    if (!(rd(ctx, ecb + ECB_STATE) & EXI_SELECTED)) {
        int_restore(ctx, level);
        ctx->gpr[3] = 0;
    } else {
        wr(ctx, ecb + ECB_STATE, rd(ctx, ecb + ECB_STATE) & ~(u32)EXI_SELECTED);
        const u32 regs = exi_reg(chan);
        const u32 cpr = rd(ctx, regs + EXI_CPR);
        ctx->gpr[29] = cpr;
        wr(ctx, regs + EXI_CPR, cpr & 0x405u);
        if (rd(ctx, ecb + ECB_STATE) & EXI_ATTACHED) {
            if ((s32)chan == 0) {
                guest_call(ctx, FN_OSUNMASKINTERRUPTS, 0x00100000u);
                ctx->lr = 0x803E1F00u;
            } else if ((s32)chan == 1) {
                guest_call(ctx, FN_OSUNMASKINTERRUPTS, 0x00020000u);
                ctx->lr = 0x803E1F0Cu;
            }
        }
        int_restore(ctx, level);
        if ((s32)chan != 2 && (cpr & 0x80u)) {                   /* device 0 was selected: is it still there? */
            const u32 present = guest_call(ctx, FN_EXIPROBE, chan);
            ctx->lr = 0x803E1F2Cu;
            ctx->gpr[3] = present != 0 ? 1u : 0u;
        } else {
            ctx->gpr[3] = 1;
        }
    }
    unspill(ctx, 28, keep);
    ctx->lr = ctx->gpr[0] = lr0;
    port_frame_leave(ctx, 0x20);
}

/** EXIInit() - waits until no EXI channel is transferring (TSTART of channels 0-2), masks all EXI interrupts
 * (0x007F8000), clears the three parameter registers (then 0x2000 into channel 0's), installs the EXI / TC / EXT
 * interrupt handlers for interrupts 9-16, reads device 2 of channel 0's id into 0x8057F308, then either (flag at
 * 0x8057E5F0 set) clears the probe times and probes channels 0 and 1, or looks for a 0x07010000 device on channel 0
 * device 0 (-> 0x803E2D50(1, 0)) or else channel 1 device 0 (-> 0x803E2D50(0, 2)). Finally registers the EXI version
 * string. r3 = OSRegisterVersion's. Original 0x803E2318 EXIInit, 117 instructions (32-byte frame, r28-r31 saved). */
void port_EXIInit(CPUState* ctx)
{
    const u32 lr0 = ctx->lr;
    u32 keep[32];
    const u32 sp = port_frame_enter(ctx, 0x20);
    spill(ctx, sp + 0x10, 28, keep);
    for (;;) {                                                   /* wait for all three channels' TSTART to clear */
        if ((rd(ctx, EXI_REG + EXI_CR) & 1u) == 1u) continue;
        if ((rd(ctx, EXI_REG + EXI_REG_STRIDE + EXI_CR) & 1u) == 1u) continue;
        if ((rd(ctx, EXI_REG + 2 * EXI_REG_STRIDE + EXI_CR) & 1u) == 1u) continue;
        break;
    }
    guest_call(ctx, FN_OSMASKINTERRUPTS, 0x007F8000u);
    ctx->lr = SDK_EXIInit + 0x60;
    ctx->gpr[31] = 0;
    wr(ctx, EXI_REG + EXI_CPR, 0);
    wr(ctx, EXI_REG + EXI_REG_STRIDE + EXI_CPR, 0);
    wr(ctx, EXI_REG + 2 * EXI_REG_STRIDE + EXI_CPR, 0);
    wr(ctx, EXI_REG + EXI_CPR, 0x2000u);
    ctx->gpr[28] = FN_EXI_INTR_HANDLER;
    guest_call(ctx, FN_OSSETINTERRUPTHANDLER, 9u, FN_EXI_INTR_HANDLER);
    ctx->lr = SDK_EXIInit + 0x90;
    ctx->gpr[29] = FN_EXI_TC_HANDLER;
    guest_call(ctx, FN_OSSETINTERRUPTHANDLER, 10u, FN_EXI_TC_HANDLER);
    ctx->lr = SDK_EXIInit + 0xA4;
    ctx->gpr[30] = FN_EXI_EXT_HANDLER;
    guest_call(ctx, FN_OSSETINTERRUPTHANDLER, 11u, FN_EXI_EXT_HANDLER);
    ctx->lr = SDK_EXIInit + 0xB8;
    guest_call(ctx, FN_OSSETINTERRUPTHANDLER, 12u, FN_EXI_INTR_HANDLER);
    ctx->lr = SDK_EXIInit + 0xC4;
    guest_call(ctx, FN_OSSETINTERRUPTHANDLER, 13u, FN_EXI_TC_HANDLER);
    ctx->lr = SDK_EXIInit + 0xD0;
    guest_call(ctx, FN_OSSETINTERRUPTHANDLER, 14u, FN_EXI_EXT_HANDLER);
    ctx->lr = SDK_EXIInit + 0xDC;
    guest_call(ctx, FN_OSSETINTERRUPTHANDLER, 15u, FN_EXI_INTR_HANDLER);
    ctx->lr = SDK_EXIInit + 0xE8;
    guest_call(ctx, FN_OSSETINTERRUPTHANDLER, 16u, FN_EXI_TC_HANDLER);
    ctx->lr = SDK_EXIInit + 0xF4;
    guest_call(ctx, FN_EXIGETID, 0u, 2u, EXI_ID_DEV2_BUF);
    ctx->lr = SDK_EXIInit + 0x104;
    const u32 id_buf = sp + STK_EXI_ID;
    if (rd(ctx, EXI_PROBE_ONLY_FLAG) != 0) {                   /* probe-only mode */
        wr(ctx, EXI_PROBE_TIME + 4, 0);
        wr(ctx, EXI_PROBE_TIME + 0, 0);
        wr(ctx, EXI_ECB + ECB_SIZE + ECB_IDTIME, 0);
        wr(ctx, EXI_ECB + ECB_IDTIME, 0);
        guest_call(ctx, FN_EXIPROBE, 0u);
        ctx->lr = SDK_EXIInit + 0x134;
        guest_call(ctx, FN_EXIPROBE, 1u);
        ctx->lr = SDK_EXIInit + 0x13C;
    } else {
        const u32 got0 = guest_call(ctx, FN_EXIGETID, 0u, 0u, id_buf);
        ctx->lr = SDK_EXIInit + 0x150;
        if (got0 != 0 && rd(ctx, id_buf) == EXI_ID_MEMCARD_DEV) {
            guest_call(ctx, FN_803E2D50, 1u, 0u);
            ctx->lr = SDK_EXIInit + 0x174;
        } else {
            const u32 got1 = guest_call(ctx, FN_EXIGETID, 1u, 0u, id_buf);
            ctx->lr = SDK_EXIInit + 0x188;
            if (got1 != 0 && rd(ctx, id_buf) == EXI_ID_MEMCARD_DEV) {
                guest_call(ctx, FN_803E2D50, 0u, 2u);
                ctx->lr = SDK_EXIInit + 0x1AC;
            }
        }
    }
    guest_call(ctx, FN_OSREGISTERVERSION, rd(ctx, EXI_VERSION_STR)); /* the EXI version string */
    ctx->lr = SDK_EXIInit + 0x1B4;
    unspill(ctx, 28, keep);
    ctx->lr = ctx->gpr[0] = lr0;
    port_frame_leave(ctx, 0x20);
}

/* ---- SI ---- */
static const u32 SI_REG = 0xCC006400u;
enum { STK_SI_CSR = 0x24 };                         /* SITransfer: sp + 0x24, communication register staging word */
enum { SI_POLL = 0x30, SI_COMCSR = 0x34, SI_SR = 0x38, SI_BUF = 0x80 };
static const u32 SI_PACKET = G_SI_PACKET;             /* Packet[4] (32 bytes each, +0 chan) */
enum { SI_PACKET_SIZE = 0x20, SI_VCOUNT = 0x1E0 };                           /* InputBufferVcount[4], after the packets */
static const u32 SI_STATE = G_SI_STATE;              /* +0x44 Si { chan, poll, inputBytes, input, callback } */
enum { SI_CHAN = 0x44, SI_POLLMASK = 0x48, SI_INBYTES = 0x4C, SI_INPUT = 0x50, SI_CALLBACK = 0x54 };
static const u32 SI_XY_TABLE = G_SI_XY_TABLE;           /* XYNTSC[12] {u16 line; u8 count}, XYPAL[12] at +0x30 */
enum { SI_XY_PAL = 0x30, SI_XY_MSG = 0x60 };            /* XYPAL[12] and the unknown-TV-format message, after XYNTSC */
static const u32 SI_SAMPLING_RATE = G_SI_SAMPLING_RATE;      /* r13 - 0x2BF0 */

/** SIEnablePollingInterrupt(enable) -> TRUE if the polling (RDST) interrupt was enabled. Sets or clears RDSTINTMSK
 * (0x08000000) in the SI communication control register - enabling also zeroes the four input-buffer vcounts - and
 * writes it back with TCINT and TSTART cleared. Original 0x803E3834, 38 instructions (48-byte frame, r29-r31 saved). */
void port_SIEnablePollingInterrupt(CPUState* ctx)
{
    const u32 enable = ctx->gpr[3], lr0 = ctx->lr;
    u32 keep[32];
    const u32 sp = port_frame_enter(ctx, 0x30);
    spill(ctx, sp + 0x24, 29, keep);
    const u32 level = int_disable(ctx);
    u32 csr = rd(ctx, SI_REG + SI_COMCSR);
    const u32 was = (csr & 0x08000000u) ? 1u : 0u;
    if (enable != 0) {
        wr(ctx, SI_PACKET + SI_VCOUNT + 0x0, 0);
        csr |= 0x08000000u;
        wr(ctx, SI_PACKET + SI_VCOUNT + 0x4, 0);
        wr(ctx, SI_PACKET + SI_VCOUNT + 0x8, 0);
        wr(ctx, SI_PACKET + SI_VCOUNT + 0xC, 0);
    } else {
        csr &= ~0x08000000u;
    }
    csr &= ~0x80000001u;                                         /* never write TCINT / TSTART back */
    wr(ctx, SI_REG + SI_COMCSR, csr);
    int_restore(ctx, level);
    ctx->gpr[3] = was;
    unspill(ctx, 29, keep);
    ctx->lr = ctx->gpr[0] = lr0;
    port_frame_leave(ctx, 0x30);
}

/** SIInit() - registers the SI version string, marks the four packets idle (chan -1), clears the poll mask, sets
 * sampling rate 0, waits for TSTART of the communication register to clear, writes TCINT (0x80000000) to it,
 * installs SIInterruptHandler for interrupt 20, unmasks 0x800 and runs the per-channel init 0x803E4588 for channels
 * 0-3. r3 = the last call's. Original 0x803E3A8C SIInit, 45 instructions (16-byte frame, r31 saved). */
void port_SIInit(CPUState* ctx)
{
    const u32 lr0 = ctx->lr;
    u32 keep[32];
    const u32 sp = port_frame_enter(ctx, 0x10);
    spill(ctx, sp + 0x0C, 31, keep);
    ctx->gpr[31] = SI_PACKET;
    guest_call(ctx, FN_OSREGISTERVERSION, rd(ctx, SI_VERSION_STR));  /* the SI version string */
    ctx->lr = SDK_SIInit + 0x20;
    wr(ctx, SI_PACKET + 3 * SI_PACKET_SIZE, 0xFFFFFFFFu);
    wr(ctx, SI_PACKET + 2 * SI_PACKET_SIZE, 0xFFFFFFFFu);
    wr(ctx, SI_PACKET + SI_PACKET_SIZE, 0xFFFFFFFFu);
    wr(ctx, SI_PACKET + 0 * SI_PACKET_SIZE, 0xFFFFFFFFu);
    wr(ctx, SI_STATE + SI_POLLMASK, 0);
    guest_call(ctx, FN_SISETSAMPLINGRATE, 0u);
    ctx->lr = SDK_SIInit + 0x4C;
    while (rd(ctx, SI_REG + SI_COMCSR) & 1u) { }                 /* TSTART */
    wr(ctx, SI_REG + SI_COMCSR, 0x80000000u);
    guest_call(ctx, FN_OSSETINTERRUPTHANDLER, 0x14u, FN_SI_INTR_HANDLER);
    ctx->lr = SDK_SIInit + 0x78;
    guest_call(ctx, FN_OSUNMASKINTERRUPTS, 0x800u);
    ctx->lr = SDK_SIInit + 0x80;
    for (u32 chan = 0; chan < 4; chan++) {
        guest_call(ctx, FN_SI_CHAN_INIT, chan);
        ctx->lr = SDK_SIInit + 0x88 + chan * 8u;
    }
    unspill(ctx, 31, keep);
    ctx->lr = ctx->gpr[0] = lr0;
    port_frame_leave(ctx, 0x10);
}

/** __SITransfer(chan, output, outputBytes, input, inputBytes, callback) -> TRUE when the transfer was started,
 * FALSE if one is already in progress (Si.chan != -1). Clears the channel's bits in the SI status register (keeps
 * 0x0F000000 >> chan * 8), records chan / input / inputBytes / callback in Si, copies (outputBytes + 3) / 4 words
 * of output into the SI I/O buffer (0xCC006480), then writes the communication register: TCINT, TCINTMSK = callback
 * != 0, out / in lengths (128 -> 0, 7 bits), channel, TSTART (built in a frame word at sp + 0x24 first, as the
 * original). Original 0x803E3B40 (game_symbols "SITransfer"), 131 instructions (72-byte frame, r25-r31 saved). */
void port_SITransfer(CPUState* ctx)
{
    const u32 chan = ctx->gpr[3], output = ctx->gpr[4], out_bytes = ctx->gpr[5], input = ctx->gpr[6];
    const u32 in_bytes = ctx->gpr[7], callback = ctx->gpr[8], lr0 = ctx->lr;
    u32 keep[32];
    const u32 sp = port_frame_enter(ctx, 0x48);
    spill(ctx, sp + 0x2C, 25, keep);
    const u32 level = int_disable(ctx);
    if ((s32)rd(ctx, SI_STATE + SI_CHAN) != -1) {
        int_restore(ctx, level);
        ctx->gpr[3] = 0;
    } else {
        /* sraw of a positive value: 0 once the shift reaches 32 */
        wr(ctx, SI_REG + SI_SR, rd(ctx, SI_REG + SI_SR) & ppc_srw(0x0F000000u, chan << 3));
        const u32 words = (out_bytes + 3u) >> 2;
        wr(ctx, SI_STATE + SI_CHAN, chan);
        wr(ctx, SI_STATE + SI_CALLBACK, callback);
        wr(ctx, SI_STATE + SI_INBYTES, in_bytes);
        wr(ctx, SI_STATE + SI_INPUT, input);
        if (words != 0) {
            for (u32 i = 0; i < words; i++)
                wr(ctx, SI_REG + SI_BUF + 4u * i, rd(ctx, output + 4u * i));
            ctx->ctr = 0;                                        /* the bdnz loops ran out */
        }
        u32 csr = rd(ctx, SI_REG + SI_COMCSR);
        csr |= 0x80000000u;                                      /* TCINT (write 1 to clear) */
        csr = (csr & ~0x40000000u) | (callback != 0 ? 0x40000000u : 0u);           /* TCINTMSK */
        csr = (csr & ~0x007F0000u) | (((out_bytes == 0x80u ? 0u : out_bytes) & 0x7Fu) << 16);
        csr = (csr & ~0x00007F00u) | (((in_bytes == 0x80u ? 0u : in_bytes) & 0x7Fu) << 8);
        csr = (csr & ~0x6u) | ((chan << 1) & 0x6u);              /* CHANNEL */
        csr |= 1u;                                               /* TSTART */
        wr(ctx, sp + STK_SI_CSR, csr);
        wr(ctx, SI_REG + SI_COMCSR, rd(ctx, sp + STK_SI_CSR));
        int_restore(ctx, level);
        ctx->gpr[3] = 1;
    }
    unspill(ctx, 25, keep);
    ctx->lr = ctx->gpr[0] = lr0;
    port_frame_leave(ctx, 0x48);
}

/** SISetXY(x, y) -> the new poll register value: the poll mask's X (lines, bits 16-25) and Y (count, bits 8-15)
 * fields are replaced by x << 16 | y << 8 in Si.poll, which is then written to SIPOLL. Original 0x803E3DEC SISetXY,
 * 27 instructions (24-byte frame, r31 saved). */
void port_SISetXY(CPUState* ctx)
{
    const u32 x = ctx->gpr[3], y = ctx->gpr[4], lr0 = ctx->lr;
    u32 keep[32];
    const u32 sp = port_frame_enter(ctx, 0x18);
    spill(ctx, sp + 0x14, 31, keep);
    const u32 xy = (x << 16) | (y << 8);
    const u32 level = int_disable(ctx);
    const u32 poll = SI_STATE + SI_POLLMASK;
    wr(ctx, poll, rd(ctx, poll) & 0xFC0000FFu);
    wr(ctx, poll, rd(ctx, poll) | xy);
    const u32 v = rd(ctx, poll);
    wr(ctx, SI_REG + SI_POLL, v);
    int_restore(ctx, level);
    ctx->gpr[3] = v;
    unspill(ctx, 31, keep);
    ctx->lr = ctx->gpr[0] = lr0;
    port_frame_leave(ctx, 0x18);
}

/** SISetSamplingRate(msec) - clamps the rate to 11, stores it, picks the XY table of the TV format (NTSC / MPAL /
 * format 5 -> NTSC table, PAL -> PAL table, anything else -> OSReport and rate 0 of the NTSC table) and programs
 * SISetXY(line * (2 if the VI clock register 0xCC00206C selects 54 MHz else 1), count). r3 = OSRestoreInterrupts'.
 * Original 0x803E49F8 SISetSamplingRate, 57 instructions (32-byte frame, r29-r31 saved). */
void port_SISetSamplingRate(CPUState* ctx)
{
    u32 rate = ctx->gpr[3];
    const u32 lr0 = ctx->lr;
    u32 keep[32];
    const u32 sp = port_frame_enter(ctx, 0x20);
    spill(ctx, sp + 0x14, 29, keep);
    if (rate > 11u) rate = 11u;
    ctx->gpr[29] = rate;
    ctx->gpr[31] = SI_XY_TABLE;
    const u32 level = int_disable(ctx);
    wr(ctx, SI_SAMPLING_RATE, rate);
    ctx->gpr[30] = level;
    const s32 fmt = (s32)guest_call(ctx, FN_VIGETTVFORMAT);      /* r3 still holds the level, as the original */
    ctx->lr = SDK_SISetSamplingRate + 0x40;
    u32 table;
    if (fmt == 0 || fmt == 2 || fmt == 5) {
        table = SI_XY_TABLE;
    } else if (fmt == 1) {
        table = SI_XY_TABLE + SI_XY_PAL;
    } else {
        ctx->cr &= ~(0x80000000u >> 6);                          /* crclr cr1eq: no float varargs */
        guest_call(ctx, FN_OSREPORT, SI_XY_TABLE + SI_XY_MSG);        /* "SISetSamplingRate: unknown TV format. ..." */
        ctx->lr = SDK_SISetSamplingRate + 0x84;
        rate = 0;
        ctx->gpr[29] = rate;
        table = SI_XY_TABLE;
    }
    const u32 factor = (mem_read16(ctx, VI_CLOCK_REG) & 1u) ? 2u : 1u;   /* VI clock select */
    const u32 line = mem_read16(ctx, table + (rate << 2));
    const u32 count = mem_read8(ctx, table + (rate << 2) + 2);
    guest_call(ctx, FN_SISETXY, factor * line, count);
    ctx->lr = SDK_SISetSamplingRate + 0xC0;
    int_restore(ctx, level);
    unspill(ctx, 29, keep);
    ctx->lr = ctx->gpr[0] = lr0;
    port_frame_leave(ctx, 0x20);
}
