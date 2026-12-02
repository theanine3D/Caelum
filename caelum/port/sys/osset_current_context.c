/* hw2c - boot-time hardware initialisation of the Dolphin SDK (OS context / interrupts / memory protection /
 * system call vector / DVD), ported exactly as the recompiled code behaves on the host (temp/hw2/HW_RULES.md).
 *
 * MMIO (0xCC00xxxx) is kept as mem_read / mem_write in the original's order and width; sync / isync are no-ops in
 * the chunks; BAT moves (mtdbatu / mtibatl ...) are "unsupported mtspr" in the chunks and do nothing here; rfi is
 * DolRecomp's ppc_rfi (MSR from SRR1, pc = SRR0).
 *
 *   0x80319700 OSSetCurrentContext      0x8031A434 OSEnableInterrupts      0x8031A49C __OSInterruptInit
 *   0x8031A510 SetInterruptMask         0x8031B930 Config24MB              0x8031BA48 __OSInitMemoryProtection
 *   0x8031C4CC OSGetResetCode           0x8031D340 __OSInitSystemCall      0x80320464 DVDLowInquiry
 *   0x80321124 DVDInit                  0x803223B4 stateBusy (dvd.c)
 * Not ported: 0x8031BA30 RealMode - it ends in an rfi to a computed PHYSICAL address (the function to run in real
 * mode), not a return to its caller; a port always returns to LR.
 */
#include "port.h"

static inline u32 rd(CPUState* ctx, u32 a) { return mem_read32(ctx, a); }
static inline void wr(CPUState* ctx, u32 a, u32 v) { mem_write32(ctx, a, v); }
static inline u32 cntlzw(u32 x) { return x ? (u32)__builtin_clz(x) : 32u; }   /* PPC cntlzw: 32 for 0 */
static inline u32 bit(u32 n) { return 0x80000000u >> n; }                    /* PPC bit n (0 = MSB) */

/* MSR bits (PPC bit 16 = 0x8000 ...) */
#define MSR_EE 0x8000u               /* external interrupt enable */
#define MSR_FP 0x2000u               /* floating point available */
#define MSR_RI 0x0002u               /* recoverable interrupt */
#define MSR_IR_DR 0x30u              /* instruction + data address translation */

/* stack slots: callee-saved registers in the frame, as the originals' stw r31, 0xC(sp) etc. */
enum {
    STK_SAVED_R31 = 0x0C,            /* 16-byte frames */
    STK_SAVED_R30_SMALL = 0x10,      /* 24-byte frame (DVDLowInquiry) */
    STK_SAVED_R31_SMALL = 0x14,
    STK_MP_SAVED_R27 = 0x3C,         /* 80-byte frame (__OSInitMemoryProtection) */
    STK_MP_SAVED_R28 = 0x40,
    STK_MP_SAVED_R29 = 0x44,
    STK_MP_SAVED_R30 = 0x48,
    STK_MP_SAVED_R31 = 0x4C,
};

/* OSRestoreInterrupts as the original (0x8031A448) leaves r3 / r4 / r5 */
static void int_restore(CPUState* ctx, u32 level) {
    const u32 msr = ctx->msr;
    ctx->gpr[4] = msr;
    ctx->gpr[5] = level ? (msr | MSR_EE) : (msr & ~MSR_EE);
    ctx->msr = ctx->gpr[5];
    ctx->gpr[3] = (msr >> 15) & 1u;
}
/* OSDisableInterrupts as the original (0x8031A420) */
static u32 int_disable(CPUState* ctx) {
    const u32 msr = ctx->msr;
    ctx->gpr[4] = msr & ~MSR_EE;
    ctx->msr = ctx->gpr[4];
    return ctx->gpr[3] = (msr >> 15) & 1u;
}

/* ---- lowmem / OS globals ---- */
static const u32 OS_CURRENT_CONTEXT_PHYS = 0x800000C0u;  /* physical address of the current OSContext */
static const u32 OS_INTR_MASK_A = 0x800000C4u, OS_INTR_MASK_B = 0x800000C8u; /* __OSLastInterruptMask / user mask */
static const u32 OS_CURRENT_CONTEXT = 0x800000D4u;       /* OSContext* current */
static const u32 OS_FPU_CONTEXT = 0x800000D8u;           /* OSContext* that owns the FPU */
static const u32 OS_SIM_MEM_SIZE = 0x800000F0u;          /* simulated memory size */
static const u32 OS_PHYS_MEM_SIZE = 0x80000028u;         /* physical memory size */
static const u32 OS_BUS_CLOCK = 0x800000F8u;
static const u32 OS_REBOOT_VALID = 0x800030E2u;          /* byte: reboot parameters valid */
static const u32 G_INTERRUPT_TABLE = SMALL_DATA_BELOW(0x3900);        /* __OSInterruptHandler* InterruptHandlerTable */
static const u32 INTERRUPT_TABLE = 0x80003040u;

/* ---- hardware registers ---- */
static const u32 PI_INTMR = 0xCC003004u;                 /* PI interrupt mask */
static const u32 PI_RESET = 0xCC003024u;                 /* PI reset / reset code */
static const u32 MI_REGS = 0xCC004000u;                  /* memory interface */
static const u32 DSP_CSR = 0xCC00500Au;                  /* DSP control/status (16-bit) */
static const u32 DI_REGS = 0xCC006000u;                  /* DVD interface: +0 status +4 cover +8..+10 cmd +14 DMA
                                                            addr +18 DMA len +1C control */
static const u32 EXI_CSR0 = 0xCC006800u, EXI_CSR1 = 0xCC006814u, EXI_CSR2 = 0xCC006828u;
static const u32 AI_CR = 0xCC006C00u;

/* ---- callees ---- */
static const u32 FN_MEMSET = SDK_memset, FN_MEMMOVE = SDK_memmove;
static const u32 FN_OS_SET_EXCEPTION_HANDLER = SDK___OSSetExceptionHandler, FN_OS_REGISTER_VERSION = SDK_OSRegisterVersion;
static const u32 FN_OS_CREATE_ALARM = 0x80317F40u, FN_OS_SET_ALARM = SDK_OSSetAlarm;
static const u32 FN_DC_INVALIDATE_RANGE = SDK_DCInvalidateRange, FN_DC_FLUSH_RANGE_NOSYNC = SDK_DCFlushRangeNoSync;
static const u32 FN_IC_INVALIDATE_RANGE = SDK_ICInvalidateRange, FN_OS_REPORT = SDK_OSReport;
static const u32 FN_OS_SET_INTERRUPT_HANDLER = SDK___OSSetInterruptHandler, FN_OS_MASK_INTERRUPTS = SDK___OSMaskInterrupts;
static const u32 FN_OS_UNMASK_INTERRUPTS = SDK___OSUnmaskInterrupts, FN_OS_REGISTER_RESET_FUNCTION = SDK_OSRegisterResetFunction;
static const u32 FN_OS_INIT_THREAD_QUEUE = SDK_OSInitThreadQueue;
static const u32 FN_DVD_INIT_WA = 0x8031F9ACu, FN_DVD_LOW_READ = SDK_DVDLowRead, FN_DVD_LOW_SEEK = SDK_DVDLowSeek;
static const u32 FN_DVD_LOW_READ_ID = SDK_DVDLowReadID, FN_DVD_LOW_STOP_MOTOR = 0x8032034Cu;
static const u32 FN_DVD_LOW_INQUIRY = 0x80320464u, FN_DVD_LOW_AUDIO_STREAM = 0x80320500u;
static const u32 FN_DVD_LOW_REQUEST_AUDIO_STATUS = 0x80320598u, FN_DVD_LOW_AUDIO_BUFFER_CONFIG = 0x80320624u;
static const u32 FN_DVD_FS_INIT = 0x803207ECu, FN_DVD_STATE_READY = 0x80322184u;
static const u32 FN_DVD_CLEAR_WAITING_QUEUE = 0x8032381Cu, FN_DVD_PRINT_ID = SDK___DVDPrintID;

/* =============================================================================================================== */

/** OSSetCurrentContext(context) - makes `context` the current OS context (virtual and physical pointer in lowmem);
 * if it is also the FPU owner its saved SRR1 gets MSR[FP] (0x2000) and the MSR keeps FP, otherwise FP is cleared in
 * both. MSR[RI] (2) is set either way. r3 = context on return. Original 0x80319700 (23 instructions, leaf). */
void port_OSSetCurrentContext(CPUState* ctx)
{
    enum { CTX_SRR1 = 0x19C };                 /* OSContext.srr1 */
    const u32 c = ctx->gpr[3];
    /* publish the virtual and physical (c & 0x3FFFFFFF) pointers in lowmem */
    ctx->gpr[4] = 0x80000000u;
    wr(ctx, OS_CURRENT_CONTEXT, c);
    ctx->gpr[5] = c & 0x3FFFFFFFu;
    wr(ctx, OS_CURRENT_CONTEXT_PHYS, ctx->gpr[5]);
    ctx->gpr[5] = rd(ctx, OS_FPU_CONTEXT);
    /* FPU owner keeps MSR[FP], any other context loses it (lazy FPU switching) */
    if (ctx->gpr[5] == c) {
        ctx->gpr[6] = rd(ctx, c + CTX_SRR1) | MSR_FP;
        wr(ctx, c + CTX_SRR1, ctx->gpr[6]);
        ctx->gpr[6] = ctx->msr | MSR_RI;
        ctx->msr = ctx->gpr[6];
    } else {
        ctx->gpr[6] = rd(ctx, c + CTX_SRR1) & ~MSR_FP;
        wr(ctx, c + CTX_SRR1, ctx->gpr[6]);
        ctx->gpr[6] = (ctx->msr & ~MSR_FP) | MSR_RI;
        ctx->msr = ctx->gpr[6];
        /* isync: no-op */
    }
}

/** OSEnableInterrupts() -> the previous MSR[EE] (0/1); sets MSR[EE]. Original 0x8031A434 (5 instructions). */
void port_OSEnableInterrupts(CPUState* ctx)
{
    const u32 msr = ctx->msr;
    ctx->gpr[4] = msr | MSR_EE;
    ctx->msr = ctx->gpr[4];
    ctx->gpr[3] = (msr >> 15) & 1u;
}

/** __OSInterruptInit() - clears the interrupt handler table (0x80003040, 32 entries), zeroes the two lowmem
 * interrupt masks, writes 0xF0 to the PI interrupt mask, masks every OS interrupt (__OSMaskInterrupts(0xFFFFFFE0))
 * and installs the external-interrupt exception handler (exception 4 -> 0x8031AC3C). r3 = __OSSetExceptionHandler's
 * result. Original 0x8031A49C (29 instructions, 16-byte frame, r31 saved). */
void port_OSInterruptInit(CPUState* ctx)
{
    const u32 lr0 = ctx->lr, s31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    wr(ctx, sp + STK_SAVED_R31, s31);
    /* clear the 32-entry handler table (128 bytes) */
    ctx->gpr[31] = 0x80000000u;
    wr(ctx, G_INTERRUPT_TABLE, INTERRUPT_TABLE);
    guest_call(ctx, FN_MEMSET, rd(ctx, G_INTERRUPT_TABLE), 0, 0x80);
    ctx->lr = SDK___OSInterruptInit + 0x2C;
    wr(ctx, OS_INTR_MASK_A, 0);
    wr(ctx, OS_INTR_MASK_B, 0);
    wr(ctx, PI_INTMR, 0xF0);
    guest_call(ctx, FN_OS_MASK_INTERRUPTS, 0xFFFFFFE0u, 0xCC003000u);
    ctx->lr = SDK___OSInterruptInit + 0x50;
    guest_call(ctx, FN_OS_SET_EXCEPTION_HANDLER, 4, 0x8031AC3Cu);
    ctx->lr = SDK___OSInterruptInit + 0x60;
    ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0x10);
}

/** SetInterruptMask(mask, current) -> mask without the bits handled (static in OSInterrupt.c). The first set bit of
 * `mask` picks the device group; its hardware mask register is programmed from `current` (a device interrupt is
 * ENABLED when its bit in `current` is CLEAR), and the group's bits are removed from the returned mask.
 *   cntlzw 0-4 MEM (MI 0x1C), 5-7 DSP (DSPCSR), 8 AI (AICR), 9-11 EXI0, 12-14 EXI1, 15-16 EXI2 (EXI CSRs),
 *   17-26 PI (INTMR); 27-32: unchanged. Original 0x8031A510 (182 instructions, leaf). */
void port_SetInterruptMask(CPUState* ctx)
{
    const u32 mask = ctx->gpr[3], cur = ctx->gpr[4];
    const u32 n = cntlzw(mask);
    ctx->gpr[0] = n;
    if (n <= 4) {                                          /* memory interface (MEM 0-3, MEM address) */
        u32 v = 0;
        if (!(cur & bit(0))) v |= 0x01;
        if (!(cur & bit(1))) v |= 0x02;
        if (!(cur & bit(2))) v |= 0x04;
        if (!(cur & bit(3))) v |= 0x08;
        if (!(cur & bit(4))) v |= 0x10;
        mem_write16(ctx, MI_REGS + 0x1C, (u16)v);
        ctx->gpr[3] = mask & 0x07FFFFFFu;
    } else if (n <= 7) {                                   /* DSP: AI DMA / ARAM DMA / DSP */
        u32 v = mem_read16(ctx, DSP_CSR) & ~0x1F8u;
        if (!(cur & bit(5))) v |= 0x010;
        if (!(cur & bit(6))) v |= 0x040;
        if (!(cur & bit(7))) v |= 0x100;
        mem_write16(ctx, DSP_CSR, (u16)v);
        ctx->gpr[3] = mask & 0xF8FFFFFFu;
    } else if (n == 8) {                                   /* AI streaming */
        u32 v = rd(ctx, AI_CR) & 0xFFFFFFD3u;
        if (!(cur & bit(8))) v |= 4;
        wr(ctx, AI_CR, v);
        ctx->gpr[3] = mask & ~0x00800000u;
    } else if (n <= 11) {                                  /* EXI channel 0: EXI / TC / EXT */
        u32 v = rd(ctx, EXI_CSR0) & 0xFFFFD3F0u;
        if (!(cur & bit(9))) v |= 0x001;
        if (!(cur & bit(10))) v |= 0x004;
        if (!(cur & bit(11))) v |= 0x400;
        wr(ctx, EXI_CSR0, v);
        ctx->gpr[3] = mask & ~0x00700000u;
    } else if (n <= 14) {                                  /* EXI channel 1: EXI / TC / EXT */
        u32 v = rd(ctx, EXI_CSR1) & 0xFFFFF3F0u;
        if (!(cur & bit(12))) v |= 0x001;
        if (!(cur & bit(13))) v |= 0x004;
        if (!(cur & bit(14))) v |= 0x400;
        wr(ctx, EXI_CSR1, v);
        ctx->gpr[3] = mask & ~0x000E0000u;
    } else if (n <= 16) {                                  /* EXI channel 2: EXI / TC */
        u32 v = rd(ctx, EXI_CSR2) & 0xFFFFFFF0u;
        if (!(cur & bit(15))) v |= 0x001;
        if (!(cur & bit(16))) v |= 0x004;
        wr(ctx, EXI_CSR2, v);
        ctx->gpr[3] = mask & ~0x00018000u;
    } else if (n <= 26) {                                  /* processor interface devices */
        u32 v = 0xF0;
        if (!(cur & bit(17))) v |= 0x0800;                 /* CP */
        if (!(cur & bit(20))) v |= 0x0008;                 /* SI */
        if (!(cur & bit(21))) v |= 0x0004;                 /* DI */
        if (!(cur & bit(22))) v |= 0x0002;                 /* RSW */
        if (!(cur & bit(23))) v |= 0x0001;                 /* ERROR */
        if (!(cur & bit(24))) v |= 0x0100;                 /* VI */
        if (!(cur & bit(25))) v |= 0x1000;                 /* DEBUG */
        if (!(cur & bit(18))) v |= 0x0200;                 /* PE token */
        if (!(cur & bit(19))) v |= 0x0400;                 /* PE finish */
        if (!(cur & bit(26))) v |= 0x2000;                 /* HSP */
        wr(ctx, PI_INTMR, v);
        ctx->gpr[3] = mask & ~0x00007FE0u;
    }
    /* n 27-32: nothing to program, mask returned unchanged */
}

/** Config24MB - runs in real mode (entered by RealMode through the physical alias 0x0031B930): would program
 * DBAT/IBAT 0 and 2 for 24 MB (the BAT moves are unsupported mtspr in the recompiled code: no effect), then returns
 * to LR with MSR[IR|DR] set through SRR0 / SRR1 + rfi. Leaves r3 = LR, r4 = 2, r5 = 0x810000FF, r6 = 0x01000002,
 * r7 = 0. Original 0x8031B930 (32 instructions; the inventory's 64 include Config48MB at 0x8031B9B0, not ported). */
void port_Config24MB(CPUState* ctx)
{
    ctx->gpr[7] = 0;                       /* BAT upper "invalid" */
    ctx->gpr[4] = 0x00000002u;             /* BAT0 lower */
    ctx->gpr[3] = 0x800001FFu;             /* BAT0 upper: 0x80000000, 16 MB */
    ctx->gpr[6] = 0x01000002u;             /* BAT2 lower */
    ctx->gpr[5] = 0x810000FFu;             /* BAT2 upper: 0x81000000, 8 MB */
    /* isync; mtdbatu/mtdbatl/mtibatu/mtibatl 0 and 2: unsupported mtspr in the chunk - no effect */
    ctx->gpr[3] = ctx->msr | MSR_IR_DR;
    ctx->srr1 = ctx->gpr[3];
    ctx->gpr[3] = ctx->lr;
    ctx->srr0 = ctx->gpr[3];
    ppc_rfi(ctx, 0x8031B9ACu);             /* pc = LR (the port wrapper sets the same pc) */
}

/* RealMode(cfg) followed by the Config function it enters, as the recompiled code runs them: RealMode drops
 * MSR[IR|DR] via rfi to the physical alias of cfg, the Config function (BAT moves without effect) rfi's back to LR
 * with IR|DR set. `ret` is the LR the `bl RealMode` left. */
static void real_mode_config(CPUState* ctx, u32 cfg, u32 ret, u32 bat0u, u32 bat2l, u32 bat2u, u32 rfi_at)
{
    const u32 pc = ctx->pc;
    ctx->lr = ret;
    /* RealMode 0x8031BA30 */
    ctx->gpr[3] = cfg & 0x3FFFFFFFu;
    ctx->srr0 = ctx->gpr[3];
    ctx->gpr[3] = ctx->msr & ~MSR_IR_DR;
    ctx->srr1 = ctx->gpr[3];
    ppc_rfi(ctx, 0x8031BA44u);
    /* Config24MB / Config48MB */
    ctx->gpr[7] = 0;
    ctx->gpr[4] = 0x00000002u;
    ctx->gpr[3] = bat0u;
    ctx->gpr[6] = bat2l;
    ctx->gpr[5] = bat2u;
    ctx->gpr[3] = ctx->msr | MSR_IR_DR;
    ctx->srr1 = ctx->gpr[3];
    ctx->gpr[3] = ctx->lr;
    ctx->srr0 = ctx->gpr[3];
    ppc_rfi(ctx, rfi_at);
    ctx->pc = pc;
}

/** __OSInitMemoryProtection() - memory interface setup: clears the MI interrupt registers, masks the MEM
 * interrupts, installs the memory-protection handler (0x8031B8C4) for interrupts 0-4, registers its reset
 * function; if the simulated memory is 24 MB on a bigger console it invalidates the upper 24 MB of the data cache
 * and sets MI 0x28 = 2; then configures the BATs for 24 MB or 48 MB of simulated memory (RealMode + Config24MB /
 * Config48MB) and unmasks the MEM address interrupt. r3 = OSRestoreInterrupts' result.
 * Original 0x8031BA48 (70 instructions, 80-byte frame, r27-r31 saved). */
void port_OSInitMemoryProtection(CPUState* ctx)
{
    const u32 lr0 = ctx->lr;
    const u32 s27 = ctx->gpr[27], s28 = ctx->gpr[28], s29 = ctx->gpr[29], s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x50);
    wr(ctx, sp + STK_MP_SAVED_R27, s27); wr(ctx, sp + STK_MP_SAVED_R28, s28); wr(ctx, sp + STK_MP_SAVED_R29, s29);
    wr(ctx, sp + STK_MP_SAVED_R30, s30); wr(ctx, sp + STK_MP_SAVED_R31, s31);

    /* disable interrupts, clear MI interrupt state, mask MEM interrupts */
    ctx->gpr[27] = 0x80000000u;
    const u32 sim = rd(ctx, OS_SIM_MEM_SIZE);
    ctx->gpr[31] = sim;
    const u32 level = int_disable(ctx);
    ctx->gpr[28] = MI_REGS;
    mem_write16(ctx, MI_REGS + 0x20, 0);
    ctx->gpr[30] = level;
    mem_write16(ctx, MI_REGS + 0x10, 0xFF);
    guest_call(ctx, FN_OS_MASK_INTERRUPTS, 0xF0000000u);
    ctx->lr = 0x8031BA88u;
    const u32 handler = 0x8031B8C4u;                      /* MEMIntrruptHandler */
    ctx->gpr[29] = handler;
    /* one handler for MEM interrupts 0-4 */
    for (u32 i = 0; i < 5; i++) {
        guest_call(ctx, FN_OS_SET_INTERRUPT_HANDLER, i, handler);
        ctx->lr = 0x8031BA9Cu + 12u * i;
    }
    guest_call(ctx, FN_OS_REGISTER_RESET_FUNCTION, G_PTR_FUN);
    ctx->lr = 0x8031BAD8u;
    {
        const u32 s = rd(ctx, OS_SIM_MEM_SIZE);
        const u32 phys = rd(ctx, OS_PHYS_MEM_SIZE);
        ctx->gpr[3] = s; ctx->gpr[0] = phys;
        if (s < phys) {
            ctx->gpr[0] = s - 0x01800000u;
            if (s == 0x01800000u) {
                guest_call(ctx, FN_DC_INVALIDATE_RANGE, G_GUEST_RAM_HI, 0x01800000u);
                ctx->lr = 0x8031BB00u;
                mem_write16(ctx, MI_REGS + 0x28, 2);
            }
        }
    }
    /* BAT setup for 24 MB or 48 MB of simulated memory */
    if (sim <= 0x01800000u)
        real_mode_config(ctx, 0x8031B930u, 0x8031BB20u, 0x800001FFu, 0x01000002u, 0x810000FFu, 0x8031B9ACu);
    else if (sim <= 0x03000000u)
        real_mode_config(ctx, 0x8031B9B0u, 0x8031BB3Cu, 0x800003FFu, 0x02000002u, 0x820001FFu, 0x8031BA2Cu);
    /* unmask the MEM address interrupt, restore the interrupt level */
    guest_call(ctx, FN_OS_UNMASK_INTERRUPTS, 0x08000000u);
    ctx->lr = 0x8031BB44u;
    int_restore(ctx, level);

    ctx->gpr[27] = s27; ctx->gpr[28] = s28; ctx->gpr[29] = s29; ctx->gpr[30] = s30; ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0x50);
}

/** OSGetResetCode() -> 0x80000000 when the reboot parameters are valid (lowmem byte 0x800030E2), else the PI reset
 * register's code ((PI 0x24 & ~7) >> 3). Original 0x8031C4CC (12 instructions, leaf). */
void port_OSGetResetCode(CPUState* ctx)
{
    const u32 valid = mem_read8(ctx, OS_REBOOT_VALID);
    ctx->gpr[0] = valid;
    if (valid != 0) {
        ctx->gpr[3] = 0x80000000u;
    } else {
        ctx->gpr[0] = rd(ctx, PI_RESET) & 0xFFFFFFF8u;
        ctx->gpr[3] = ctx->gpr[0] >> 3;
    }
}

/** __OSInitSystemCall() - copies the system call exception stub (0x8031D320 .. 0x8031D33C) to the system call
 * vector 0x80000C00, flushes the data cache and invalidates the instruction cache over 0x100 bytes there.
 * r3 = ICInvalidateRange's result. Original 0x8031D340 (25 instructions, 16-byte frame, r31 saved). */
void port_OSInitSystemCall(CPUState* ctx)
{
    const u32 lr0 = ctx->lr, s31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    wr(ctx, sp + STK_SAVED_R31, s31);
    const u32 vec = 0x80000C00u, stub = 0x8031D320u, stub_end = 0x8031D33Cu;
    ctx->gpr[31] = vec;
    ctx->gpr[0] = stub_end;
    guest_call(ctx, FN_MEMMOVE, vec, stub, stub_end - stub);
    ctx->lr = 0x8031D374u;
    guest_call(ctx, FN_DC_FLUSH_RANGE_NOSYNC, vec, 0x100);
    ctx->lr = 0x8031D380u;
    /* sync: no-op */
    guest_call(ctx, FN_IC_INVALIDATE_RANGE, vec, 0x100);
    ctx->lr = 0x8031D390u;
    ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0x10);
}

/* dvd low-level state (dvdlow.c) */
static const u32 G_DVD_CALLBACK = SMALL_DATA_BELOW(0x3890);           /* DVDLowCallback Callback */
static const u32 G_DVD_STOP_AT_NEXT_INT = SMALL_DATA_BELOW(0x3898);   /* StopAtNextInt */
static const u32 DVD_TIMEOUT_ALARM = G_DVD_TIMEOUT_ALARM;        /* OSAlarm AlarmForTimeout */
static const u32 FN_DVD_TIMEOUT_HANDLER = 0x8031FD50u;   /* AlarmHandlerForTimeout */

/** DVDLowInquiry(info, callback) -> TRUE - starts the drive INQUIRY command (0x12): the callback is stored, the
 * 32-byte reply is DMA'd to `info`, and a 10-second timeout alarm is armed (OSCreateAlarm + OSSetAlarm).
 * Writes the DI registers. Original 0x80320464 (39 instructions, 24-byte frame, r30/r31 saved). */
void port_DVDLowInquiry(CPUState* ctx)
{
    const u32 lr0 = ctx->lr, s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    const u32 info = ctx->gpr[3], cb = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x18);
    wr(ctx, sp + STK_SAVED_R31_SMALL, s31);
    wr(ctx, sp + STK_SAVED_R30_SMALL, s30);
    wr(ctx, G_DVD_CALLBACK, cb);
    wr(ctx, G_DVD_STOP_AT_NEXT_INT, 0);
    wr(ctx, DI_REGS + 0x08, 0x12000000u);                 /* command: inquiry */
    wr(ctx, DI_REGS + 0x10, 0x20);
    wr(ctx, DI_REGS + 0x14, info);                        /* DMA address */
    wr(ctx, DI_REGS + 0x18, 0x20);                        /* DMA length */
    wr(ctx, DI_REGS + 0x1C, 3);                           /* start, DMA */
    const u32 timeout = (rd(ctx, OS_BUS_CLOCK) >> 2) * 10u;   /* 10 s in timebase ticks */
    ctx->gpr[31] = DVD_TIMEOUT_ALARM;
    ctx->gpr[30] = timeout;
    ctx->gpr[4] = 0x804F0000u; ctx->gpr[5] = 0x80000000u; ctx->gpr[6] = 0x20; ctx->gpr[7] = DI_REGS;
    guest_call(ctx, FN_OS_CREATE_ALARM, DVD_TIMEOUT_ALARM);
    ctx->lr = 0x803204CCu;
    guest_call(ctx, FN_OS_SET_ALARM, DVD_TIMEOUT_ALARM, ctx->gpr[4], 0, timeout, FN_DVD_TIMEOUT_HANDLER);
    ctx->lr = 0x803204E4u;
    ctx->gpr[3] = 1;
    ctx->gpr[30] = s30; ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0x18);
}

/* dvd.c state */
static const u32 G_DVD_INITIALIZED = SMALL_DATA_BELOW(0x37F0);
static const u32 G_DVD_VERSION = SMALL_DATA_BELOW(0x6408);            /* char* __DVDVersion */
static const u32 G_DVD_BOOT_INFO = SMALL_DATA_BELOW(0x3828);          /* DVDBB2* / boot info (0x80000000) */
static const u32 G_DVD_CURR_ID = SMALL_DATA_BELOW(0x382C);            /* DVDDiskID* currID (0x80000000) */
static const u32 G_DVD_WAIT_QUEUE = SMALL_DATA_BELOW(0x3838);         /* OSThreadQueue __DVDThreadQueue */
static const u32 G_DVD_FATAL_ERROR = SMALL_DATA_BELOW(0x37F4);        /* set for a disc that is neither dev nor retail magic */

/** DVDInit() - once: registers the DVD library version, initialises the file system, the waiting queue and the
 * work-around state, points the boot info and current disc ID at 0x80000000, installs __DVDInterruptHandler for
 * interrupt 21 and unmasks it, initialises the DVD thread queue, clears the DI status / cover registers, then checks
 * the boot info's magic word (+0x20): 0xE5207C22 -> OSReport + __DVDPrintID; anything but 0x0D15EA5E -> sets the flag
 * at SMALL_DATA_BELOW-0x37F4. r3: unchanged when already initialised, else the last callee's result / the magic word.
 * Original 0x80321124 (51 instructions, 16-byte frame, r31 saved). */
void port_DVDInit(CPUState* ctx)
{
    const u32 lr0 = ctx->lr, s31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    wr(ctx, sp + STK_SAVED_R31, s31);
    ctx->gpr[0] = rd(ctx, G_DVD_INITIALIZED);
    if (ctx->gpr[0] == 0) {
        guest_call(ctx, FN_OS_REGISTER_VERSION, rd(ctx, G_DVD_VERSION));
        ctx->lr = SDK_DVDInit + 0x24;
        ctx->gpr[31] = 1;
        wr(ctx, G_DVD_INITIALIZED, 1);
        guest_call(ctx, FN_DVD_FS_INIT);                   /* r3 passes through, as the original */
        ctx->lr = SDK_DVDInit + 0x30;
        guest_call(ctx, FN_DVD_CLEAR_WAITING_QUEUE);
        ctx->lr = SDK_DVDInit + 0x34;
        guest_call(ctx, FN_DVD_INIT_WA);
        ctx->lr = SDK_DVDInit + 0x38;
        wr(ctx, G_DVD_BOOT_INFO, 0x80000000u);
        wr(ctx, G_DVD_CURR_ID, 0x80000000u);
        guest_call(ctx, FN_OS_SET_INTERRUPT_HANDLER, 0x15, SDK___DVDInterruptHandler);
        ctx->lr = SDK_DVDInit + 0x54;
        guest_call(ctx, FN_OS_UNMASK_INTERRUPTS, 0x400);
        ctx->lr = SDK_DVDInit + 0x5C;
        guest_call(ctx, FN_OS_INIT_THREAD_QUEUE, G_DVD_WAIT_QUEUE);
        ctx->lr = SDK_DVDInit + 0x64;
        wr(ctx, DI_REGS + 0x0, 0x2A);                      /* clear DI status interrupts */
        wr(ctx, DI_REGS + 0x4, 0);
        const u32 magic = rd(ctx, rd(ctx, G_DVD_BOOT_INFO) + 0x20);
        ctx->gpr[3] = magic;
        if (magic == 0xE5207C22u) {
            ctx->gpr[0] = magic + 0x1AE00000u;
            guest_call(ctx, FN_OS_REPORT, G_STR_LOAD_FST);
            ctx->lr = SDK_DVDInit + 0xA0;
            guest_call(ctx, FN_DVD_PRINT_ID);
            ctx->lr = SDK_DVDInit + 0xA4;
        } else {
            ctx->gpr[0] = magic - 0x0D150000u;
            if (magic != 0x0D15EA5Eu) wr(ctx, G_DVD_FATAL_ERROR, 1);
        }
    }
    ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0x10);
}

/* DVDCommandBlock fields */
enum {
    BLK_COMMAND = 0x08,       /* u32 command */
    BLK_STATE = 0x0C,         /* s32 state */
    BLK_OFFSET = 0x10,        /* u32 disc offset */
    BLK_LENGTH = 0x14,        /* u32 length */
    BLK_ADDR = 0x18,          /* void* addr */
    BLK_CURR_SIZE = 0x1C,     /* u32 currTransferSize */
    BLK_TRANSFERRED = 0x20,   /* u32 transferredSize */
    BLK_CALLBACK = 0x28,      /* DVDCBCallback callback */
};
static const u32 G_DVD_LAST_STATE = SMALL_DATA_BELOW(0x37EC);         /* void (*LastState)(DVDCommandBlock*) */
static const u32 G_DVD_EXECUTING = SMALL_DATA_BELOW(0x3830);          /* DVDCommandBlock* executing */
static const u32 G_DVD_AUTO_FINISHING = SMALL_DATA_BELOW(0x381C);     /* stream auto-finishing flag */
static const u32 G_DVD_UNKNOWN_CMD_FN = SMALL_DATA_BELOW(0x6400);     /* function pointer called for an unknown command */
static const u32 DVD_DUMMY_BLOCK = G_DUMMY_COMMAND_BLOCK;          /* DummyCommandBlock */
static const u32 DVD_STATE_BUSY_TABLE = G_DVD_STATE_BUSY_TABLE;     /* switch jump table, 16 entries */
static const u32 FN_DVD_STATE_BUSY = 0x803223B4u;
static const u32 FN_CB_FOR_STATE_BUSY = 0x803226D4u;     /* cbForStateBusy */

/* the case labels of stateBusy's jump table */
static int state_busy_known(u32 target)
{
    static const u32 known[] = { 0x803223F4u, 0x80322420u, 0x803224C0u, 0x803224E4u, 0x803224F4u, 0x80322504u,
                                 0x80322568u, 0x80322594u, 0x803225C8u, 0x803225ECu, 0x80322610u, 0x80322634u,
                                 0x80322658u, 0x80322680u, 0x803226ACu };
    for (unsigned i = 0; i < sizeof known / sizeof known[0]; i++)
        if (known[i] == target) return 1;
    return 0;
}

/* __DIRegs[1] = __DIRegs[1]: the cover register written back as read (acknowledges a cover interrupt) */
static void di_cover_ack(CPUState* ctx, int base_reg)
{
    ctx->gpr[base_reg] = DI_REGS;
    ctx->gpr[0] = rd(ctx, DI_REGS + 4);
    wr(ctx, DI_REGS + 4, ctx->gpr[0]);
}

/** stateBusy(block) - dvd.c: issues the low-level drive command for the command block now executing (LastState =
 * stateBusy), with cbForStateBusy as the completion callback. Commands (through the switch table at 0x8048C240):
 * 1/4 read (a zero-length read finishes at once: the block's callback (0, block) then stateReady), 2 seek,
 * 3/15 stop motor, 5 read disc ID, 6-12 audio streaming / status, 13 audio buffer config, 14 inquiry; anything else
 * (0, > 15) calls the function pointer at SMALL_DATA_BELOW-0x6400 with (block, cbForStateBusy). r3 = the callee's result; ctr =
 * the table entry when the table is used. Original 0x803223B4 (200 instructions, 8-byte frame). */
void port_stateBusy(CPUState* ctx)
{
    const u32 lr0 = ctx->lr;
    const u32 blk = ctx->gpr[3];
    /* a jump table entry this port does not know (never, the table is constant data): run the original body */
    if (rd(ctx, blk + BLK_COMMAND) <= 15 && !state_busy_known(rd(ctx, DVD_STATE_BUSY_TABLE + rd(ctx, blk + BLK_COMMAND) * 4u))) {
        guest_call_original(ctx, FN_DVD_STATE_BUSY, blk);
        return;
    }
    port_frame_enter(ctx, 8);
    ctx->gpr[7] = blk;
    wr(ctx, G_DVD_LAST_STATE, FN_DVD_STATE_BUSY);
    const u32 cmd = rd(ctx, blk + BLK_COMMAND);
    ctx->gpr[0] = cmd;
    u32 target = 0x803226ACu;                              /* default: unknown command */
    if (cmd <= 15) {
        target = rd(ctx, DVD_STATE_BUSY_TABLE + cmd * 4u);
        ctx->ctr = target;
        ctx->gpr[0] = target;
        ctx->gpr[3] = DVD_STATE_BUSY_TABLE;
    }
    const u32 cb = FN_CB_FOR_STATE_BUSY;
    switch (target) {
    case 0x803223F4u:                                      /* 5 READ DISC ID */
        di_cover_ack(ctx, 5);
        wr(ctx, blk + BLK_CURR_SIZE, 0x20);
        guest_call(ctx, FN_DVD_LOW_READ_ID, rd(ctx, blk + BLK_ADDR), cb);
        ctx->lr = 0x8032241Cu;
        break;
    case 0x80322420u:                                      /* 1 READ / 4 BSREAD */
        ctx->gpr[0] = rd(ctx, blk + BLK_LENGTH);
        if (ctx->gpr[0] == 0) {                            /* nothing to read: finish now */
            const u32 fin = rd(ctx, G_DVD_EXECUTING);
            ctx->gpr[4] = fin;
            wr(ctx, G_DVD_EXECUTING, DVD_DUMMY_BLOCK);
            wr(ctx, fin + BLK_STATE, 0);
            ctx->gpr[0] = 0;
            const u32 fcb = rd(ctx, fin + BLK_CALLBACK);
            ctx->gpr[12] = fcb;
            if (fcb != 0) {
                guest_call(ctx, fcb, 0, fin);
                ctx->lr = 0x8032245Cu;
            }
            guest_call(ctx, FN_DVD_STATE_READY);           /* r3 passes through, as the original */
            ctx->lr = 0x80322460u;
        } else {
            di_cover_ack(ctx, 3);
            const u32 left = rd(ctx, blk + BLK_LENGTH) - rd(ctx, blk + BLK_TRANSFERRED);
            const u32 size = left <= 0x80000u ? left : 0x80000u;
            wr(ctx, blk + BLK_CURR_SIZE, size);
            const u32 done = rd(ctx, blk + BLK_TRANSFERRED);
            const u32 addr = rd(ctx, blk + BLK_ADDR) + done;
            const u32 off = rd(ctx, blk + BLK_OFFSET);
            ctx->gpr[0] = off;
            const u32 len = rd(ctx, blk + BLK_CURR_SIZE);
            guest_call(ctx, FN_DVD_LOW_READ, addr, len, off + done, cb);
            ctx->lr = 0x803224BCu;
        }
        break;
    case 0x803224C0u:                                      /* 2 SEEK */
        di_cover_ack(ctx, 5);
        guest_call(ctx, FN_DVD_LOW_SEEK, rd(ctx, blk + BLK_OFFSET), cb);
        ctx->lr = 0x803224E0u;
        break;
    case 0x803224E4u:                                      /* 3 CHANGE DISK */
        guest_call(ctx, FN_DVD_LOW_STOP_MOTOR, cb);
        ctx->lr = 0x803224F0u;
        break;
    case 0x803224F4u:                                      /* 15 BS CHANGE DISK */
        guest_call(ctx, FN_DVD_LOW_STOP_MOTOR, cb);
        ctx->lr = 0x80322500u;
        break;
    case 0x80322504u:                                      /* 6 INIT STREAM */
        di_cover_ack(ctx, 3);
        if (rd(ctx, G_DVD_AUTO_FINISHING) != 0) {
            const u32 ex = rd(ctx, G_DVD_EXECUTING);
            ctx->gpr[5] = ex;
            wr(ctx, ex + BLK_CURR_SIZE, 0);
            guest_call(ctx, FN_DVD_LOW_REQUEST_AUDIO_STATUS, 0, cb);
            ctx->lr = 0x8032253Cu;
        } else {
            const u32 ex = rd(ctx, G_DVD_EXECUTING);
            wr(ctx, ex + BLK_CURR_SIZE, 1);
            guest_call(ctx, FN_DVD_LOW_AUDIO_STREAM, 0, rd(ctx, blk + BLK_LENGTH), rd(ctx, blk + BLK_OFFSET), cb);
            ctx->lr = 0x80322564u;
        }
        break;
    case 0x80322568u:                                      /* 7 CANCEL STREAM */
        di_cover_ack(ctx, 4);
        guest_call(ctx, FN_DVD_LOW_AUDIO_STREAM, 0x10000u, 0, 0, cb);
        ctx->lr = 0x80322590u;
        break;
    case 0x80322594u:                                      /* 8 STOP STREAM AT END */
        di_cover_ack(ctx, 4);
        wr(ctx, G_DVD_AUTO_FINISHING, 1);
        guest_call(ctx, FN_DVD_LOW_AUDIO_STREAM, 0, 0, 0, cb);
        ctx->lr = 0x803225C4u;
        break;
    case 0x803225C8u:                                      /* 9 REQUEST AUDIO ERROR */
        di_cover_ack(ctx, 5);
        guest_call(ctx, FN_DVD_LOW_REQUEST_AUDIO_STATUS, 0, cb);
        ctx->lr = 0x803225E8u;
        break;
    case 0x803225ECu:                                      /* 10 REQUEST PLAY ADDR */
        di_cover_ack(ctx, 5);
        guest_call(ctx, FN_DVD_LOW_REQUEST_AUDIO_STATUS, 0x10000u, cb);
        ctx->lr = 0x8032260Cu;
        break;
    case 0x80322610u:                                      /* 11 REQUEST START ADDR */
        di_cover_ack(ctx, 5);
        guest_call(ctx, FN_DVD_LOW_REQUEST_AUDIO_STATUS, 0x20000u, cb);
        ctx->lr = 0x80322630u;
        break;
    case 0x80322634u:                                      /* 12 REQUEST LENGTH */
        di_cover_ack(ctx, 5);
        guest_call(ctx, FN_DVD_LOW_REQUEST_AUDIO_STATUS, 0x30000u, cb);
        ctx->lr = 0x80322654u;
        break;
    case 0x80322658u:                                      /* 13 AUDIO BUFFER CONFIG */
        di_cover_ack(ctx, 4);
        guest_call(ctx, FN_DVD_LOW_AUDIO_BUFFER_CONFIG, rd(ctx, blk + BLK_OFFSET), rd(ctx, blk + BLK_LENGTH), cb);
        ctx->lr = 0x8032267Cu;
        break;
    case 0x80322680u:                                      /* 14 INQUIRY */
        di_cover_ack(ctx, 5);
        wr(ctx, blk + BLK_CURR_SIZE, 0x20);
        guest_call(ctx, FN_DVD_LOW_INQUIRY, rd(ctx, blk + BLK_ADDR), cb);
        ctx->lr = 0x803226A8u;
        break;
    case 0x803226ACu: {                                    /* 0 / unknown command */
        const u32 fn = rd(ctx, G_DVD_UNKNOWN_CMD_FN);
        ctx->gpr[12] = fn;
        guest_call(ctx, fn, blk, cb);
        ctx->lr = 0x803226C4u;
        break;
    }
    default:                                               /* excluded above */
        break;
    }
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 8);
}
