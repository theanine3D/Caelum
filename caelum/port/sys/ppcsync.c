/* l6a - logic batch 6 (SDK functions, 2026-11-22): small pieces of the Dolphin OS library as readable C - the sync
 * barrier, the exception / interrupt / error handler tables, the alarm init, the version banner, context clearing and
 * interrupt masking.
 *
 *   0x80317240 PPCSync                  0x8031739C PSO3_Bits_TestGlobalBit   0x803173B8 PSO3_EmptyStub_803173b8
 *   0x80317D3C __OSSetExceptionHandler  0x80317D58 __OSGetExceptionHandler   0x80317EC8 OSRegisterVersion
 *   0x80317EF4 __OSInitAlarm            0x803198C8 OSClearContext            0x80319EC8 OSSetErrorHandler
 *   0x8031A46C __OSSetInterruptHandler  0x8031A7E8 __OSMaskInterrupts
 */
#include "port.h"

static const u32 G_GLOBAL_BITS_PTR = SMALL_DATA_BELOW(0x3968);   /* pointer to a block whose word +4 is a bit set */
static const u32 G_EXC_TABLE_PTR = SMALL_DATA_BELOW(0x393C);     /* OSExceptionTable: pointer to the handler array (u8 index) */
static const u32 G_ALARM_QUEUE = SMALL_DATA_BELOW(0x3920);       /* AlarmQueue { head +0, tail +4 } */
static const u32 G_INT_TABLE_PTR = SMALL_DATA_BELOW(0x3900);     /* InterruptHandlerTable: pointer to the handler array */
static const u32 G_VERSION_FMT = SMALL_DATA_BELOW(0x644C);       /* the "%s" OSReport format of OSRegisterVersion */
static const u32 G_FPSCR_ENABLE = SMALL_DATA_BELOW(0x6438);      /* __OSFpscrEnableBits (only bits 0xF8 used) */
static const u32 OS_ERROR_TABLE = G_OS_ERROR_TABLE;      /* __OSErrorTable[] (one handler per OSError) */
static const u32 OS_FPU_CONTEXT = 0x800000D8u;      /* low-memory __OSFPUContext */
static const u32 OS_ACTIVE_THREADS = 0x800000DCu;   /* low-memory head of the active thread queue */
static const u32 OS_INT_PREV_MASK = 0x800000C4u;    /* low-memory __OSInterruptMask (OS-masked set) */
static const u32 OS_INT_USER_MASK = 0x800000C8u;    /* low-memory user interrupt mask */
static const u32 DECREMENTER_HANDLER = 0x803185D0u; /* the alarm module's DecrementerExceptionHandler */
enum { FN_MSR_READ = PSO3_Msr_Read, FN_MSR_WRITE = PSO3_Msr_Write, FN_GET_FPSCR = PSO3_PPC_GetFpscr, FN_SET_FPSCR = PSO3_PPC_SaveFpscr,
       FN_GET_EXC_HANDLER = SDK___OSGetExceptionHandler, FN_SET_EXC_HANDLER = SDK___OSSetExceptionHandler, FN_OSREPORT = SDK_OSReport,
       FN_SET_INTERRUPT_MASK = 0x8031A510u };
/* OSContext fields */
enum { CTX_FPR = 0x90, CTX_FPSCR = 0x194, CTX_SRR1 = 0x19C, CTX_MODE = 0x1A0, CTX_STATE = 0x1A2, CTX_PSF = 0x1C8,
       CTX_NEXT_ACTIVE = 0x2FC };
/* Small offsets / sizes: block at G_GLOBAL_BITS_PTR, AlarmQueue, varargs save area, stack slots of the framed functions */
enum { GLOBAL_BITS_WORD = 4, ALARM_QUEUE_HEAD = 0, ALARM_QUEUE_TAIL = 4, MSR_EE = 0x8000, MSR_EE_SHIFT = 15,
       VARARGS_FRAME = 0x70, VARARGS_FPR_AREA = 0x28, VARARGS_GPR_AREA = 8,
       STK_ERR_SAVED_R31 = 0x2C, STK_ERR_SAVED_R30 = 0x28, STK_ERR_SAVED_R29 = 0x24, STK_ERR_SAVED_R28 = 0x20,
       STK_MASK_SAVED_R31 = 0x1C, STK_MASK_SAVED_R30 = 0x18, STK_MASK_SAVED_R29 = 0x14 };
enum { OS_ERROR_FPE = 16, CTX_STATE_FPSAVED = 1, MSR_FP = 0x2000, MSR_FE0_FE1 = 0x900, EXC_DECREMENTER = 8,
       FPSCR_ENABLE_MASK = 0xF8, FPSCR_KEEP = 0x6005F8FF, CR1_EQ = 0x02000000u };

static inline u32 rd(CPUState* ctx, u32 a) { return mem_read32(ctx, a); }
static inline void wr(CPUState* ctx, u32 a, u32 v) { mem_write32(ctx, a, v); }
static inline void wr_f64(CPUState* ctx, u32 a, f64 v) { union { f64 d; u64 u; } b = { v }; mem_write64(ctx, a, b.u); }

/* OSDisableInterrupts: clear MSR[EE]; returns the previous EE bit (the "level") in r3. */
static u32 int_disable(CPUState* ctx) {
    const u32 msr = ctx->msr;
    ctx->gpr[4] = msr & ~(u32)MSR_EE;
    ctx->msr = ctx->gpr[4];
    return ctx->gpr[3] = (msr >> MSR_EE_SHIFT) & 1u;
}
/* OSRestoreInterrupts(level): set or clear MSR[EE] to `level`; r3 = the EE bit it had before. */
static void int_restore(CPUState* ctx, u32 level) {
    const u32 msr = ctx->msr;
    ctx->gpr[4] = msr;
    ctx->gpr[5] = level ? (msr | (u32)MSR_EE) : (msr & ~(u32)MSR_EE);
    ctx->msr = ctx->gpr[5];
    ctx->gpr[3] = (msr >> MSR_EE_SHIFT) & 1u;
}

/** PPCSync() - the `sc` barrier. The host takes the system-call exception exactly as the recompiled `sc` does (srr0 =
 * the next instruction, srr1, MSR with EE/FP/IR/DR... cleared) and the dispatch loops then simply resume after it, so
 * the port raises it and clears the pending flag the loop would clear. r3 unchanged. Original 0x80317240, 2 instr. */
void port_PPCSync(CPUState* ctx)
{
    ppc_system_call_exception(ctx, SDK_PPCSync);
    ctx->exception &= ~PPC_EXC_SYSTEM_CALL;
}

/** TestGlobalBit(bit) -> word +4 of the block at r13-0x3968, masked with 1 << (bit & 0xFF) (0 for shifts of 32..63,
 * slw semantics: only the low 6 bits of the shift count). Original 0x8031739C, 7 instr. */
void port_Bits_TestGlobalBit(CPUState* ctx)
{
    /* bit number is a u8; the bit set is word +4 of the block the small-data pointer points at */
    const u32 n = ctx->gpr[3] & 0xFFu;
    const u32 bits = rd(ctx, rd(ctx, G_GLOBAL_BITS_PTR) + GLOBAL_BITS_WORD);
    const u32 sh = n & 0x3Fu;                                  /* slw: only the low 6 bits count */
    ctx->gpr[3] = bits & (sh < 32 ? 1u << sh : 0u);
}

/** Empty varargs stub: builds the varargs save area (a 0x70-byte frame below r1 that it drops again) and returns:
 * f1..f8 as doubles at +0x28 when the caller set CR1[EQ] (floats passed), then r3..r10 at +8. No call, r3 unchanged.
 * Original 0x803173B8, 20 instr. */
void port_EmptyStub_803173b8(CPUState* ctx)
{
    const u32 sp = ctx->gpr[1] - VARARGS_FRAME;
    wr(ctx, sp, ctx->gpr[1]);                                  /* back chain (stwu) */
    /* floats were passed: spill f1..f8 as doubles */
    if (ctx->cr & CR1_EQ)
        for (u32 i = 0; i < 8; i++) wr_f64(ctx, sp + VARARGS_FPR_AREA + 8 * i, ctx->fpr[1 + i]);
    /* spill the integer argument registers r3..r10 */
    for (u32 i = 0; i < 8; i++) wr(ctx, sp + VARARGS_GPR_AREA + 4 * i, ctx->gpr[3 + i]);
}

/** __OSSetExceptionHandler(exception, handler) -> previous handler of `exception` (u8) in OSExceptionTable.
 * Original 0x80317D3C, 7 instr. */
void port_OSSetExceptionHandler(CPUState* ctx)
{
    /* table entry = table base + 4 * exception number (a u8); r5 keeps the entry address */
    const u32 slot = rd(ctx, G_EXC_TABLE_PTR) + ((ctx->gpr[3] & 0xFFu) << 2);
    ctx->gpr[5] = slot;
    /* return the old handler, store the new one */
    const u32 old = rd(ctx, slot);
    wr(ctx, slot, ctx->gpr[4]);
    ctx->gpr[3] = old;
}

/** __OSGetExceptionHandler(exception) -> the handler of `exception` (u8) in OSExceptionTable.
 * Original 0x80317D58, 5 instr. */
void port_OSGetExceptionHandler(CPUState* ctx)
{
    ctx->gpr[3] = rd(ctx, rd(ctx, G_EXC_TABLE_PTR) + ((ctx->gpr[3] & 0xFFu) << 2));
}

/** OSRegisterVersion(id) - prints the library version string with OSReport("%s\n"-style format at r13-0x644C).
 * Returns OSReport's r3. HOST EFFECT: console output. Original 0x80317EC8 (8-byte frame), 11 instr. */
void port_OSRegisterVersion(CPUState* ctx)
{
    const u32 lr0 = ctx->lr;
    const u32 id = ctx->gpr[3];
    port_frame_enter(ctx, 8);
    /* OSReport(format, id): print the version string */
    ctx->cr &= ~CR1_EQ;                                        /* crclr cr1eq: no float varargs */
    guest_call(ctx, FN_OSREPORT, G_VERSION_FMT, id);
    ctx->lr = SDK_OSRegisterVersion + 0x1C;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 8);
}

/** __OSInitAlarm() - unless the decrementer exception already points at the alarm handler, empty the alarm queue
 * (tail then head) and install DecrementerExceptionHandler. Returns the last callee's r3 (the handler found, or the
 * previous handler replaced). Original 0x80317EF4 (8-byte frame), 19 instr. */
void port_OSInitAlarm(CPUState* ctx)
{
    const u32 lr0 = ctx->lr;
    port_frame_enter(ctx, 8);
    /* is the decrementer exception (8) already handled by the alarm module? */
    const u32 cur = guest_call(ctx, FN_GET_EXC_HANDLER, EXC_DECREMENTER);
    ctx->lr = SDK___OSInitAlarm + 0x14;
    ctx->gpr[4] = DECREMENTER_HANDLER;
    if (cur != DECREMENTER_HANDLER) {
        /* no: empty the alarm queue, then install the alarm handler for the decrementer */
        wr(ctx, G_ALARM_QUEUE + ALARM_QUEUE_TAIL, 0);
        wr(ctx, G_ALARM_QUEUE + ALARM_QUEUE_HEAD, 0);
        guest_call(ctx, FN_SET_EXC_HANDLER, EXC_DECREMENTER, DECREMENTER_HANDLER);
        ctx->lr = SDK___OSInitAlarm + 0x3C;
    }
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 8);
}

/** OSClearContext(context) - clear its mode and state halfwords; if it is the context owning the FPU, the FPU has no
 * owner any more. r3 unchanged (the context). Original 0x803198C8, 9 instr. */
void port_OSClearContext(CPUState* ctx)
{
    /* clear mode and state; give up FPU ownership if this context held it */
    const u32 c = ctx->gpr[3];
    mem_write16(ctx, c + CTX_MODE, 0);
    mem_write16(ctx, c + CTX_STATE, 0);
    if (c == rd(ctx, OS_FPU_CONTEXT)) wr(ctx, OS_FPU_CONTEXT, 0);
}

/** OSSetErrorHandler(error, handler) -> previous handler. Stores `handler` in __OSErrorTable[error & 0xFFFF] with
 * interrupts off. For the floating-point error (16) it also switches FP exceptions on or off in every active thread's
 * saved context (SRR1 FE0/FE1, FPSCR enable bits from __OSFpscrEnableBits; a thread whose FP state was never saved
 * gets its FPRs and paired singles filled with -1 and FPSCR 4) and in the running MSR / FPSCR.
 * Original 0x80319EC8 (48-byte frame, r28-r31 saved), 134 instr. */
void port_OSSetErrorHandler(CPUState* ctx)
{
    const u32 lr0 = ctx->lr;
    const u32 s28 = ctx->gpr[28], s29 = ctx->gpr[29], s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    wr(ctx, sp + STK_ERR_SAVED_R31, s31); wr(ctx, sp + STK_ERR_SAVED_R30, s30);
    wr(ctx, sp + STK_ERR_SAVED_R29, s29); wr(ctx, sp + STK_ERR_SAVED_R28, s28);
    /* store the handler in the error table with interrupts disabled */
    const u32 error = ctx->gpr[3] & 0xFFFFu;
    const u32 handler = ctx->gpr[4];
    ctx->gpr[28] = handler;
    const u32 level = int_disable(ctx);
    const u32 slot = OS_ERROR_TABLE + (error << 2);
    const u32 old = rd(ctx, slot);
    ctx->gpr[30] = old;
    ctx->gpr[29] = level;
    wr(ctx, slot, handler);
    if (error == OS_ERROR_FPE) {
        /* floating-point error: enable the FPU, read MSR / FPSCR */
        u32 msr = guest_call(ctx, FN_MSR_READ);
        ctx->lr = SDK_OSSetErrorHandler + 0x54;
        ctx->gpr[31] = msr;
        guest_call(ctx, FN_MSR_WRITE, msr | MSR_FP);
        ctx->lr = SDK_OSSetErrorHandler + 0x60;
        u32 fpscr = guest_call(ctx, FN_GET_FPSCR);
        ctx->lr = SDK_OSSetErrorHandler + 0x64;
        if (handler != 0) {
            /* handler set: turn FP exceptions on in every active thread's saved context */
            for (u32 t = rd(ctx, OS_ACTIVE_THREADS); t != 0; t = rd(ctx, t + CTX_NEXT_ACTIVE)) {
                wr(ctx, t + CTX_SRR1, rd(ctx, t + CTX_SRR1) | MSR_FE0_FE1);
                const u16 state = mem_read16(ctx, t + CTX_STATE);
                if (!(state & CTX_STATE_FPSAVED)) {        /* never saved: mark saved, FPRs / PSFs = -1 */
                    mem_write16(ctx, t + CTX_STATE, (u16)(state | CTX_STATE_FPSAVED));
                    for (u32 i = 0; i < 32; i++) {
                        wr(ctx, t + CTX_FPR + 8 * i + 4, 0xFFFFFFFFu);
                        wr(ctx, t + CTX_FPR + 8 * i, 0xFFFFFFFFu);
                        wr(ctx, t + CTX_PSF + 8 * i + 4, 0xFFFFFFFFu);
                        wr(ctx, t + CTX_PSF + 8 * i, 0xFFFFFFFFu);
                    }
                    ctx->ctr = 0;                           /* the bdnz loop ran out */
                    wr(ctx, t + CTX_FPSCR, 4);
                }
                const u32 enable = rd(ctx, G_FPSCR_ENABLE);
                wr(ctx, t + CTX_FPSCR, rd(ctx, t + CTX_FPSCR) | (enable & FPSCR_ENABLE_MASK));
                wr(ctx, t + CTX_FPSCR, rd(ctx, t + CTX_FPSCR) & FPSCR_KEEP);
            }
            msr |= MSR_FE0_FE1;
            fpscr |= rd(ctx, G_FPSCR_ENABLE) & FPSCR_ENABLE_MASK;
        } else {
            /* handler cleared: turn FP exceptions off in every active thread's saved context */
            for (u32 t = rd(ctx, OS_ACTIVE_THREADS); t != 0; t = rd(ctx, t + CTX_NEXT_ACTIVE)) {
                wr(ctx, t + CTX_SRR1, rd(ctx, t + CTX_SRR1) & ~(u32)MSR_FE0_FE1);
                wr(ctx, t + CTX_FPSCR, rd(ctx, t + CTX_FPSCR) & ~(u32)FPSCR_ENABLE_MASK);
                wr(ctx, t + CTX_FPSCR, rd(ctx, t + CTX_FPSCR) & FPSCR_KEEP);
            }
            fpscr &= ~(u32)FPSCR_ENABLE_MASK;
            msr &= ~(u32)MSR_FE0_FE1;
        }
        /* apply the new MSR / FPSCR to the running context */
        ctx->gpr[31] = msr;
        guest_call(ctx, FN_SET_FPSCR, fpscr & FPSCR_KEEP);
        ctx->lr = SDK_OSSetErrorHandler + 0x1E4;
        guest_call(ctx, FN_MSR_WRITE, msr);
        ctx->lr = SDK_OSSetErrorHandler + 0x1EC;
    }
    /* restore interrupts, return the previous handler, restore the callee-saved registers */
    int_restore(ctx, level);
    ctx->gpr[3] = old;
    ctx->gpr[28] = s28; ctx->gpr[29] = s29; ctx->gpr[30] = s30; ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0x30);
}

/** __OSSetInterruptHandler(interrupt, handler) -> previous handler of `interrupt` (s16 index) in the interrupt
 * handler table. Original 0x8031A46C, 7 instr. */
void port_OSSetInterruptHandler(CPUState* ctx)
{
    /* table entry = table base + 4 * interrupt number (s16); r5 keeps the entry address; swap in the new handler */
    const u32 slot = rd(ctx, G_INT_TABLE_PTR) + ((u32)(s32)(s16)ctx->gpr[3] << 2);
    ctx->gpr[5] = slot;
    const u32 old = rd(ctx, slot);
    wr(ctx, slot, ctx->gpr[4]);
    ctx->gpr[3] = old;
}

/** __OSMaskInterrupts(mask) -> the previous OS interrupt mask. Adds `mask` to the OS mask (0x800000C4) and pushes
 * the newly masked bits to the hardware with SetInterruptMask (0x8031A510), which handles the leading group of bits
 * and returns the rest, until none are left (like the original it never ends if only bits 27..31 remain).
 * Original 0x8031A7E8 (32-byte frame, r29-r31 saved), 34 instr. */
void port_OSMaskInterrupts(CPUState* ctx)
{
    const u32 lr0 = ctx->lr, s29 = ctx->gpr[29], s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    wr(ctx, sp + STK_MASK_SAVED_R31, s31); wr(ctx, sp + STK_MASK_SAVED_R30, s30); wr(ctx, sp + STK_MASK_SAVED_R29, s29);
    /* bits to mask; interrupts off while the masks change */
    const u32 mask = ctx->gpr[3];
    ctx->gpr[31] = mask;
    const u32 level = int_disable(ctx);
    const u32 prev = rd(ctx, OS_INT_PREV_MASK);
    ctx->gpr[29] = prev;
    ctx->gpr[30] = level;
    const u32 user = rd(ctx, OS_INT_USER_MASK);
    /* bits not yet masked by the OS or the user: these must be pushed to the hardware */
    u32 todo = mask & ~(prev | user);
    wr(ctx, OS_INT_PREV_MASK, mask | prev);
    const u32 all = mask | prev | user;
    ctx->gpr[31] = all;
    /* SetInterruptMask handles a group of bits per call and returns the bits still left */
    while (todo != 0) {
        todo = guest_call(ctx, FN_SET_INTERRUPT_MASK, todo, all);
        ctx->lr = SDK___OSMaskInterrupts + 0x58;
    }
    int_restore(ctx, level);
    ctx->gpr[3] = prev;
    ctx->gpr[29] = s29; ctx->gpr[30] = s30; ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0x20);
}
