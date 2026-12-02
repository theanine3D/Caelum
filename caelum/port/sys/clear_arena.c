/* l7a - logic batch 7a (SDK functions run once at boot, 2026-11-23): Dolphin OS start-up pieces as readable C - arena
 * clearing, the alarm queue (create / insert / set), the stack pointer, the FP-exception init, the module list reset,
 * the RTC SRAM read, the thread system init and the current-thread getter.
 *
 *   0x80317558 ClearArena          0x80317F40 OSCreateAlarm       0x80317F50 __OSInsertAlarm
 *   0x803181A0 OSSetAlarm          0x803198C0 OSGetStackPointer   0x80319CD4 __OSFPRInit
 *   0x8031B660 __OSModuleInit      0x8031CA00 __OSInitRTC         0x8031D3A4 DefaultSwitchThreadCallback
 *   0x8031D3A8 __OSThreadInit      0x8031D510 OSGetCurrentThread
 *
 * No function here touches a hardware register itself; OSGetResetCode (reads PI 0xCC003024) and the EXI calls of
 * __OSInitRTC stay guest calls.
 */
#include "port.h"

static const u32 G_SAVED_REGION_START = SMALL_DATA_BELOW(0x3934);   /* __OSSavedRegionStart (hot-reset preserved region) */
static const u32 G_SAVED_REGION_END = SMALL_DATA_BELOW(0x3938);     /* __OSSavedRegionEnd */
static const u32 G_ALARM_QUEUE = SMALL_DATA_BELOW(0x3920);          /* AlarmQueue { head +0, tail +4 } */
static const u32 G_RUN_QUEUE_BITS = SMALL_DATA_BELOW(0x38B0);       /* RunQueueBits */
static const u32 G_RUN_QUEUE_HINT = SMALL_DATA_BELOW(0x38AC);       /* RunQueueHint */
static const u32 G_RESCHEDULE = SMALL_DATA_BELOW(0x38A8);           /* Reschedule */
static const u32 G_SWITCH_THREAD_CB = SMALL_DATA_BELOW(0x6428);     /* SwitchThreadCallback (function pointer) */
static const u32 BOOT_SAVED_REGION_START = G_BOOT_SAVED_REGION_START;/* region bounds left by the previous run (hot reset) */
static const u32 BOOT_SAVED_REGION_END = G_BOOT_SAVED_REGION_END;
static const u32 OS_FPU_CONTEXT = 0x800000D8u;         /* low-memory __OSFPUContext */
static const u32 OS_ACTIVE_HEAD = 0x800000DCu;         /* low-memory __OSActiveThreadQueue.head */
static const u32 OS_ACTIVE_TAIL = 0x800000E0u;         /* low-memory __OSActiveThreadQueue.tail */
static const u32 OS_CURRENT_THREAD = 0x800000E4u;      /* low-memory __OSCurrentThread */
static const u32 OS_MODULE_HEAD = 0x800030C8u;         /* low-memory module list head / tail / string table */
static const u32 OS_MODULE_TAIL = 0x800030CCu;
static const u32 OS_MODULE_STRTAB = 0x800030D0u;
static const u32 RTC_SRAM_CB = G_RTC_SRAM_CB;            /* SramControlBlock: 64-byte SRAM copy, then +0x40 offset,
                                                          +0x44 enabled, +0x48 locked, +0x4C sync */
static const u32 RUN_QUEUE = G_RUN_QUEUE;              /* RunQueue[32] (8 bytes each) */
static const u32 DEFAULT_THREAD = G_DEFAULT_THREAD;         /* DefaultThread (RunQueue + 0x418) */
static const u32 IDLE_CONTEXT = G_IDLE_CONTEXT;           /* IdleContext (RunQueue + 0x730) */
static const u32 STACK_ADDR = G_STACK_ADDR;             /* _stack_addr (top of the boot stack) */
static const u32 STACK_END = G_STACK_END;              /* _stack_end */
static const u32 FPR_EXC_HANDLER = 0x80319C50u;        /* the FP-unavailable exception handler */
static const u32 FPR_INIT_MSG = G_FPR_INIT_MSG;           /* the debug message string printed by __OSFPRInit */
enum { FN_GET_RESET_CODE = 0x8031C4CCu, FN_ARENA_HI = SDK_OSGetArenaHi, FN_ARENA_LO = SDK_OSGetArenaLo, FN_MEMSET = SDK_memset,
       FN_SYSTEM_TIME = SDK___OSGetSystemTime, FN_DIV2I = SDK___div2i, FN_MTDEC = SDK_PPCMtdec, FN_INSERT_ALARM = SDK___OSInsertAlarm,
       FN_SET_EXC_HANDLER = SDK___OSSetExceptionHandler, FN_DEBUG_PRINT = PSO3_EmptyStub_803173b8, FN_DC_INVALIDATE = SDK_DCInvalidateRange,
       FN_EXI_LOCK = 0x803E24ECu, FN_EXI_SELECT = 0x803E1D2Cu, FN_EXI_UNLOCK = 0x803E25E0u, FN_EXI_IMM = 0x803E11C4u,
       FN_EXI_SYNC = 0x803E15ACu, FN_EXI_DMA = 0x803E14C0u, FN_EXI_DESELECT = 0x803E1E58u,
       FN_INIT_THREAD_QUEUE = SDK_OSInitThreadQueue, FN_CLEAR_CONTEXT = SDK_OSClearContext, FN_SET_CURRENT_CONTEXT = SDK_OSSetCurrentContext,
       FN_FILL_STACK = 0x8031E66Cu };
/* OSAlarm fields */
enum { AL_HANDLER = 0x00, AL_TAG = 0x04, AL_FIRE_HI = 0x08, AL_FIRE_LO = 0x0C, AL_PREV = 0x10, AL_NEXT = 0x14,
       AL_PERIOD_HI = 0x18, AL_PERIOD_LO = 0x1C, AL_START_HI = 0x20, AL_START_LO = 0x24 };
/* OSThread fields (the OSContext is at +0) */
enum { TH_STATE = 0x2C8, TH_ATTR = 0x2CA, TH_SUSPEND = 0x2CC, TH_PRIORITY = 0x2D0, TH_BASE = 0x2D4, TH_VAL = 0x2D8,
       TH_QUEUE_JOIN = 0x2E8, TH_MUTEX = 0x2F0, TH_MUTEX_HEAD = 0x2F4, TH_MUTEX_TAIL = 0x2F8, TH_ACTIVE_NEXT = 0x2FC,
       TH_ACTIVE_PREV = 0x300, TH_STACK_BASE = 0x304, TH_STACK_END = 0x308 };
enum { RTC_OFFSET = 0x40, RTC_ENABLED = 0x44, RTC_LOCKED = 0x48, RTC_SYNC = 0x4C, RTC_SRAM_SIZE = 0x40 };
/* stack slots of the saved-register area (the frame's r1 is `sp`; the link register word is above these) */
enum { STK_CLEAR_SAVED_R31 = 0x0C,                       /* ClearArena: the caller's r31 */
       STK_SAVED_R28 = 0x08, STK_SAVED_R29 = 0x0C, STK_SAVED_R30 = 0x10, STK_SAVED_R31 = 0x14,  /* single-register saves */
       STK_RTC_COMMAND = 0x08,                           /* __OSInitRTC: the 4-byte EXI command word */
       STK_STMW_BASE = 0x24 };                           /* stmw rN, 0x24(r1): saved r25-r31 / r27-r31 start here */
enum { RTC_CMD_READ_SRAM = 0x20000100u,                  /* EXI RTC command: read SRAM from address 0 */
       DEC_MAX = 0x7FFFFFFF,                             /* largest decrementer value (31 bits) */
       THREAD_INIT_QUEUE_COUNT = 32,                     /* OS run queues, one per priority 0..31 */
       RUN_QUEUE_STRIDE = 8 };                           /* OSThreadQueue { head, tail } */
enum { THREAD_STATE_RUNNING = 2, THREAD_ATTR_DETACH = 1, THREAD_DEFAULT_PRIO = 16, THREAD_STACK_MAGIC = 0xDEADBABEu,
       EXC_FP_UNAVAILABLE = 7, CR1_EQ = 0x02000000u, RESET_CODE_HOT = 0x80000000u };

static inline u32 rd(CPUState* ctx, u32 a) { return mem_read32(ctx, a); }
static inline void wr(CPUState* ctx, u32 a, u32 v) { mem_write32(ctx, a, v); }
static inline u64 rd64(CPUState* ctx, u32 a) { return ((u64)rd(ctx, a) << 32) | rd(ctx, a + 4); }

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

/* a call without arguments (or with the registers already set), LR mirrored to the original's return address */
static u32 call0(CPUState* ctx, u32 fn, u32 ret) { const u32 r = guest_call(ctx, fn); ctx->lr = ret; return r; }
/* a callee's 64-bit result (r3 = high, r4 = low) */
static u64 result64(CPUState* ctx) { return ((u64)ctx->gpr[3] << 32) | ctx->gpr[4]; }

/* ----------------------------------------------------------------------------------------------------------------- */

/* ClearArena's "memset(ArenaLo, 0, ArenaHi - ArenaLo)" - the call sequence Hi, Lo, Lo, memset (r31 = the size) */
static void clear_whole_arena(CPUState* ctx, u32 ret_hi, u32 ret_lo1, u32 ret_lo2, u32 ret_memset)
{
    const u32 hi = call0(ctx, FN_ARENA_HI, ret_hi);
    ctx->gpr[31] = hi;
    const u32 lo = call0(ctx, FN_ARENA_LO, ret_lo1);
    ctx->gpr[31] = hi - lo;
    const u32 dst = call0(ctx, FN_ARENA_LO, ret_lo2);
    guest_call(ctx, FN_MEMSET, dst, 0, hi - lo);
    ctx->lr = ret_memset;
}

/* ClearArena after a hot reset with a saved region: clear the arena below the region start and above the region
 * end. The saved bounds are re-read from memory after each call, as the original does. */
static void clear_around_saved_region(CPUState* ctx)
{
    const u32 lo0 = call0(ctx, FN_ARENA_LO, 0x803175ECu);      /* the saved start is re-read after each call */
    if (lo0 < rd(ctx, G_SAVED_REGION_START)) {
        const u32 hi0 = call0(ctx, FN_ARENA_HI, 0x803175FCu);
        if (hi0 <= rd(ctx, G_SAVED_REGION_START)) {
            /* the arena ends below the region: clear all of it */
            clear_whole_arena(ctx, 0x8031760Cu, 0x80317614u, 0x8031761Cu, 0x80317628u);
        } else {
            /* clear [ArenaLo, start), then (end, ArenaHi) if the arena reaches past the region */
            const u32 lo = call0(ctx, FN_ARENA_LO, 0x80317630u);
            const u32 size = rd(ctx, G_SAVED_REGION_START) - lo;
            ctx->gpr[31] = size;
            const u32 dst = call0(ctx, FN_ARENA_LO, 0x8031763Cu);
            guest_call(ctx, FN_MEMSET, dst, 0, size);
            ctx->lr = SDK_ClearArena + 0xF0;
            const u32 hi = call0(ctx, FN_ARENA_HI, 0x8031764Cu);
            const u32 rend = rd(ctx, G_SAVED_REGION_END);
            ctx->gpr[31] = rend;
            if (hi > rend) {
                const u32 hi2 = call0(ctx, FN_ARENA_HI, 0x8031765Cu);
                guest_call(ctx, FN_MEMSET, rend, 0, hi2 - rend);
                ctx->lr = SDK_ClearArena + 0x114;
            }
        }
    }
}

/** ClearArena() - clear the free arena at boot. After a cold start (reset code != hot reset) the saved-region bounds
 * are zeroed and the whole arena [ArenaLo, ArenaHi) is cleared. After a hot reset the bounds left at 0x812FDFF0 /
 * 0x812FDFEC are kept: with no saved region the whole arena is cleared, otherwise only the parts of the arena below
 * the region start and above the region end. r3 = memset's result, or the last ArenaLo / ArenaHi read when nothing
 * more is cleared. Original 0x80317558 (16-byte frame, r31 saved), 74 instr. */
void port_ClearArena(CPUState* ctx)
{
    const u32 lr0 = ctx->lr, s31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    wr(ctx, sp + STK_CLEAR_SAVED_R31, s31);
    /* reset code decides cold vs hot start */
    const u32 code = call0(ctx, FN_GET_RESET_CODE, 0x8031756Cu);
    if (code != RESET_CODE_HOT) {                                  /* cold start: forget any saved region */
        wr(ctx, G_SAVED_REGION_START, 0);
        wr(ctx, G_SAVED_REGION_END, 0);
        clear_whole_arena(ctx, 0x80317588u, 0x80317590u, 0x80317598u, 0x803175A4u);
    } else {
        const u32 start = rd(ctx, BOOT_SAVED_REGION_START);
        const u32 end = rd(ctx, BOOT_SAVED_REGION_END);
        wr(ctx, G_SAVED_REGION_START, start);
        wr(ctx, G_SAVED_REGION_END, end);
        if (start == 0) {
            clear_whole_arena(ctx, 0x803175C8u, 0x803175D0u, 0x803175D8u, 0x803175E4u);
        } else {
            clear_around_saved_region(ctx);
        }
    }
    ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0x10);
}

/** OSCreateAlarm(alarm) - clear its handler and tag. r3 unchanged. Original 0x80317F40, 4 instr. */
void port_OSCreateAlarm(CPUState* ctx)
{
    const u32 alarm = ctx->gpr[3];
    ctx->gpr[0] = 0;
    wr(ctx, alarm + AL_HANDLER, 0);
    wr(ctx, alarm + AL_TAG, 0);
}

/* __OSInsertAlarm's SetTimer: program the decrementer for the alarm now at the queue head - 0 if it is already due,
 * the remaining ticks if they fit in 31 bits, else 0x7FFFFFFF. The two copies of the original differ only in their
 * return addresses. */
static void set_timer(CPUState* ctx, u32 alarm, u32 ret_time, u32 ret_due, u32 ret_fits, u32 ret_max)
{
    call0(ctx, FN_SYSTEM_TIME, ret_time);
    const s64 delta = (s64)(rd64(ctx, alarm + AL_FIRE_HI) - result64(ctx));
    if (delta < 0) {
        guest_call(ctx, FN_MTDEC, 0);
        ctx->lr = ret_due;
    } else if (delta < 0x80000000ll) {
        guest_call(ctx, FN_MTDEC, (u32)delta);
        ctx->lr = ret_fits;
    } else {
        guest_call(ctx, FN_MTDEC, DEC_MAX);
        ctx->lr = ret_max;
    }
}

/** __OSInsertAlarm(alarm, -, fire (r5:r6), handler) - queue an alarm by fire time. A periodic alarm (period > 0) whose
 * start lies in the past fires at the first start + k * period after now instead. Sets the handler and fire time,
 * links the alarm before the first queued alarm that fires later (or at the tail), and if it became the head
 * reprograms the decrementer. r3 = PPCMtdec's result when the decrementer was set, else the alarm's predecessor
 * (inserted in the middle) or &AlarmQueue.tail (appended behind an old tail).
 * Original 0x80317F50 (64-byte frame, r25-r31 saved by stmw), 148 instr. */
void port_OSInsertAlarm(CPUState* ctx)
{
    const u32 lr0 = ctx->lr;
    u32 saved[7];
    for (int i = 0; i < 7; i++) saved[i] = ctx->gpr[25 + i];
    const u32 sp = port_frame_enter(ctx, 0x40);
    for (int i = 0; i < 7; i++) wr(ctx, sp + STK_STMW_BASE + 4 * i, saved[i]);   /* stmw r25, 0x24(r1) */
    const u32 alarm = ctx->gpr[3], handler = ctx->gpr[7];
    u64 fire = ((u64)ctx->gpr[5] << 32) | ctx->gpr[6];
    ctx->gpr[28] = 0; ctx->gpr[29] = alarm; ctx->gpr[31] = handler;
    ctx->gpr[25] = (u32)(fire >> 32); ctx->gpr[30] = (u32)fire;

    if ((s64)rd64(ctx, alarm + AL_PERIOD_HI) > 0) {                /* periodic: fire relative to its start */
        call0(ctx, FN_SYSTEM_TIME, 0x80317F9Cu);
        const u64 now = result64(ctx);
        const u64 start = rd64(ctx, alarm + AL_START_HI);
        fire = start;
        ctx->gpr[25] = (u32)(fire >> 32); ctx->gpr[30] = (u32)fire;
        if ((s64)start < (s64)now) {
            const u64 period = rd64(ctx, alarm + AL_PERIOD_HI);
            ctx->gpr[27] = (u32)(period >> 32); ctx->gpr[26] = (u32)period;
            const u64 elapsed = now - start;
            guest_call(ctx, FN_DIV2I, (u32)(elapsed >> 32), (u32)elapsed, (u32)(period >> 32), (u32)period);
            ctx->lr = SDK___OSInsertAlarm + 0x94;
            const u64 periods = result64(ctx) + 1;                 /* __div2i: signed 64-bit quotient */
            fire += period * periods;
            ctx->gpr[25] = (u32)(fire >> 32); ctx->gpr[30] = (u32)fire;
        }
    }
    wr(ctx, alarm + AL_HANDLER, handler);
    wr(ctx, alarm + AL_FIRE_LO, (u32)fire);
    wr(ctx, alarm + AL_FIRE_HI, (u32)(fire >> 32));

    int done = 0;
    for (u32 next = rd(ctx, G_ALARM_QUEUE); next != 0; next = rd(ctx, next + AL_NEXT)) {
        if ((s64)fire < (s64)rd64(ctx, next + AL_FIRE_HI)) {      /* insert before `next` */
            wr(ctx, alarm + AL_PREV, rd(ctx, next + AL_PREV));
            wr(ctx, next + AL_PREV, alarm);
            wr(ctx, alarm + AL_NEXT, next);
            const u32 prev = rd(ctx, alarm + AL_PREV);
            if (prev != 0) {
                wr(ctx, prev + AL_NEXT, alarm);
                ctx->gpr[3] = prev;
            } else {                                               /* new head */
                wr(ctx, G_ALARM_QUEUE, alarm);
                set_timer(ctx, alarm, 0x80318074u, 0x803180ACu, 0x803180D4u, 0x803180E0u);
            }
            done = 1;
            break;
        }
    }
    if (!done) {                                                   /* append at the tail */
        ctx->gpr[30] = 0;
        wr(ctx, alarm + AL_NEXT, 0);
        const u32 tail = rd(ctx, G_ALARM_QUEUE + 4);
        wr(ctx, G_ALARM_QUEUE + 4, alarm);
        wr(ctx, alarm + AL_PREV, tail);
        if (tail != 0) {
            wr(ctx, tail + AL_NEXT, alarm);
            ctx->gpr[3] = G_ALARM_QUEUE + 4;
        } else {                                                   /* the queue was empty */
            wr(ctx, G_ALARM_QUEUE + 4, alarm);
            wr(ctx, G_ALARM_QUEUE, alarm);
            set_timer(ctx, alarm, 0x80318124u, 0x80318158u, 0x80318180u, 0x8031818Cu);
        }
    }
    for (int i = 0; i < 7; i++) ctx->gpr[25 + i] = saved[i];
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0x40);
}

/** OSSetAlarm(alarm, -, tick (r5:r6), handler) - one-shot alarm `tick` time-base ticks from now: with interrupts off,
 * clear its period and insert it at now + tick. r3 = OSRestoreInterrupts' result.
 * Original 0x803181A0 (56-byte frame, r27-r31 saved by stmw), 26 instr. */
void port_OSSetAlarm(CPUState* ctx)
{
    const u32 lr0 = ctx->lr;
    u32 saved[5];
    for (int i = 0; i < 5; i++) saved[i] = ctx->gpr[27 + i];
    const u32 sp = port_frame_enter(ctx, 0x38);
    for (int i = 0; i < 5; i++) wr(ctx, sp + STK_STMW_BASE + 4 * i, saved[i]);   /* stmw r27, 0x24(r1) */
    const u32 alarm = ctx->gpr[3], tick_hi = ctx->gpr[5], tick_lo = ctx->gpr[6], handler = ctx->gpr[7];
    ctx->gpr[27] = alarm; ctx->gpr[29] = tick_hi; ctx->gpr[28] = tick_lo; ctx->gpr[30] = handler;
    const u32 level = int_disable(ctx);
    wr(ctx, alarm + AL_PERIOD_LO, 0);
    ctx->gpr[31] = level;
    wr(ctx, alarm + AL_PERIOD_HI, 0);
    call0(ctx, FN_SYSTEM_TIME, 0x803181D8u);
    const u64 fire = result64(ctx) + (((u64)tick_hi << 32) | tick_lo);
    /* r4 still holds the time's low word (unused by __OSInsertAlarm) */
    guest_call(ctx, FN_INSERT_ALARM, alarm, ctx->gpr[4], (u32)(fire >> 32), (u32)fire, handler);
    ctx->lr = SDK_OSSetAlarm + 0x4C;
    int_restore(ctx, level);
    for (int i = 0; i < 5; i++) ctx->gpr[27 + i] = saved[i];
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0x38);
}

/** OSGetStackPointer() -> r1. Original 0x803198C0, 2 instr. */
void port_OSGetStackPointer(CPUState* ctx)
{
    ctx->gpr[3] = ctx->gpr[1];
}

/** __OSFPRInit() - install the FP-unavailable exception handler (exception 7), clear __OSFPUContext and print the
 * init message through the (empty) debug print stub. r3 = the stub's r3 (the message address).
 * Original 0x80319CD4 (8-byte frame), 18 instr. */
void port_OSFPRInit(CPUState* ctx)
{
    const u32 lr0 = ctx->lr;
    port_frame_enter(ctx, 8);
    guest_call(ctx, FN_SET_EXC_HANDLER, EXC_FP_UNAVAILABLE, FPR_EXC_HANDLER);
    ctx->lr = SDK___OSFPRInit + 0x1C;
    ctx->gpr[0] = 0;
    ctx->cr &= ~CR1_EQ;                                            /* crclr cr1eq: no float varargs */
    wr(ctx, OS_FPU_CONTEXT, 0);
    guest_call(ctx, FN_DEBUG_PRINT, FPR_INIT_MSG, 0x80000000u);    /* r4 = lis r4,-0x8000 left by the store */
    ctx->lr = SDK___OSFPRInit + 0x38;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 8);
}

/** __OSModuleInit() - empty the low-memory module list (tail, head) and its string table pointer. r3 unchanged.
 * Original 0x8031B660, 6 instr. */
void port_OSModuleInit(CPUState* ctx)
{
    ctx->gpr[4] = 0x80000000u;
    ctx->gpr[0] = 0;
    wr(ctx, OS_MODULE_TAIL, 0);
    wr(ctx, OS_MODULE_HEAD, 0);
    wr(ctx, OS_MODULE_STRTAB, 0);
}

/** __OSInitRTC() - read the 64-byte SRAM from the RTC into the SRAM control block: clear its enabled / locked
 * words, invalidate the copy's cache lines, then over EXI channel 0 device 1 (lock, select at 8 MHz, immediate write
 * of the read command 0x20000100, sync, DMA read of 64 bytes, sync, deselect, unlock). The sync word = every step
 * succeeded (0 if the lock or select failed); offset = 64. r3 = the last EXI call's result.
 * HOST EFFECT: EXI (RTC/SRAM) access. Original 0x8031CA00 (24-byte frame, r30 / r31 saved), 77 instr. */
void port_OSInitRTC(CPUState* ctx)
{
    const u32 lr0 = ctx->lr, s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x18);
    wr(ctx, sp + STK_SAVED_R31, s31);
    wr(ctx, sp + STK_SAVED_R30, s30);
    const u32 scb = RTC_SRAM_CB;
    u32 ok = 0;
    ctx->gpr[31] = ok; ctx->gpr[30] = scb;
    wr(ctx, scb + RTC_ENABLED, 0);
    wr(ctx, scb + RTC_LOCKED, 0);
    guest_call(ctx, FN_DC_INVALIDATE, scb, RTC_SRAM_SIZE);
    ctx->lr = SDK___OSInitRTC + 0x34;
    const u32 locked = guest_call(ctx, FN_EXI_LOCK, 0, 1, 0);
    ctx->lr = SDK___OSInitRTC + 0x44;
    if (locked != 0) {
        const u32 selected = guest_call(ctx, FN_EXI_SELECT, 0, 1, 3);
        ctx->lr = SDK___OSInitRTC + 0x60;
        if (selected == 0) {
            guest_call(ctx, FN_EXI_UNLOCK, 0);
            ctx->lr = SDK___OSInitRTC + 0x70;
        } else {
            u32 fail;
            wr(ctx, sp + STK_RTC_COMMAND, RTC_CMD_READ_SRAM);                          /* the "read SRAM" command word */
            fail = (guest_call(ctx, FN_EXI_IMM, 0, sp + STK_RTC_COMMAND, 4, 1, 0) == 0);
            ctx->lr = SDK___OSInitRTC + 0x98;
            ctx->gpr[31] = fail;
            fail |= (guest_call(ctx, FN_EXI_SYNC, 0) == 0);
            ctx->lr = SDK___OSInitRTC + 0xA8;
            ctx->gpr[31] = fail;
            fail |= (guest_call(ctx, FN_EXI_DMA, 0, scb, RTC_SRAM_SIZE, 0, 0) == 0);
            ctx->lr = SDK___OSInitRTC + 0xCC;
            ctx->gpr[31] = fail;
            fail |= (guest_call(ctx, FN_EXI_SYNC, 0) == 0);
            ctx->lr = SDK___OSInitRTC + 0xDC;
            ctx->gpr[31] = fail;
            fail |= (guest_call(ctx, FN_EXI_DESELECT, 0) == 0);
            ctx->lr = SDK___OSInitRTC + 0xF4;
            ctx->gpr[31] = fail;
            guest_call(ctx, FN_EXI_UNLOCK, 0);
            ctx->lr = SDK___OSInitRTC + 0x108;
            ok = (fail == 0);
        }
    }
    wr(ctx, scb + RTC_SYNC, ok);
    wr(ctx, scb + RTC_OFFSET, RTC_SRAM_SIZE);
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    ctx->gpr[30] = s30; ctx->gpr[31] = s31;
    port_frame_leave(ctx, 0x18);
}

/** DefaultSwitchThreadCallback(from, to) - does nothing. Original 0x8031D3A4, 1 instr. */
void port_DefaultSwitchThreadCallback(CPUState* ctx)
{
    (void)ctx;
}

/** __OSThreadInit() - make the boot code the default thread: DefaultThread runs, detached, at priority 16, with
 * empty join / mutex queues and its context as the FPU owner and current context; its stack is the boot stack
 * (_stack_addr .. _stack_end, magic word at the end). The switch-thread callback is told (old current, DefaultThread),
 * DefaultThread becomes current, the free stack below r1 is filled, the 32 run queues and the active-thread queue are
 * emptied, DefaultThread is appended to the active queue and the idle context is cleared. r3 = OSClearContext's r3.
 * Original 0x8031D3A8 (24-byte frame, r28-r31 saved), 86 instr. */
void port_OSThreadInit(CPUState* ctx)
{
    const u32 lr0 = ctx->lr, s28 = ctx->gpr[28], s29 = ctx->gpr[29], s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x18);
    wr(ctx, sp + STK_SAVED_R31, s31);
    wr(ctx, sp + STK_SAVED_R30, s30);
    wr(ctx, sp + STK_SAVED_R29, s29);
    wr(ctx, sp + STK_SAVED_R28, s28);
    /* step 1: fill in DefaultThread (the boot code) */
    const u32 th = DEFAULT_THREAD;
    ctx->gpr[28] = RUN_QUEUE; ctx->gpr[29] = 0; ctx->gpr[31] = th;

    mem_write16(ctx, th + TH_STATE, THREAD_STATE_RUNNING);
    mem_write16(ctx, th + TH_ATTR, THREAD_ATTR_DETACH);
    wr(ctx, th + TH_BASE, THREAD_DEFAULT_PRIO);
    wr(ctx, th + TH_PRIORITY, THREAD_DEFAULT_PRIO);
    wr(ctx, th + TH_SUSPEND, 0);
    wr(ctx, th + TH_VAL, 0xFFFFFFFFu);
    wr(ctx, th + TH_MUTEX, 0);
    guest_call(ctx, FN_INIT_THREAD_QUEUE, th + TH_QUEUE_JOIN, 0x10);   /* r4 = 0x10 left from li r4,0x10 */
    ctx->lr = SDK___OSThreadInit + 0x60;
    wr(ctx, th + TH_MUTEX_TAIL, 0);
    wr(ctx, th + TH_MUTEX_HEAD, 0);
    ctx->gpr[30] = 0x80000000u;
    wr(ctx, OS_FPU_CONTEXT, th);
    guest_call(ctx, FN_CLEAR_CONTEXT, th);
    ctx->lr = SDK___OSThreadInit + 0x78;
    guest_call(ctx, FN_SET_CURRENT_CONTEXT, th);
    ctx->lr = SDK___OSThreadInit + 0x80;
    wr(ctx, th + TH_STACK_BASE, STACK_ADDR);
    wr(ctx, th + TH_STACK_END, STACK_END);
    wr(ctx, rd(ctx, th + TH_STACK_END), THREAD_STACK_MAGIC);

    /* step 2: tell the switch callback, make th current, fill the stack */
    const u32 cb = rd(ctx, G_SWITCH_THREAD_CB);                    /* SwitchThreadCallback(__OSCurrentThread, th) */
    const u32 cur = rd(ctx, OS_CURRENT_THREAD);
    ctx->gpr[12] = cb;
    guest_call(ctx, cb, cur, th);
    ctx->lr = SDK___OSThreadInit + 0xBC;
    wr(ctx, OS_CURRENT_THREAD, th);
    guest_call(ctx, FN_FILL_STACK, 0);
    ctx->lr = SDK___OSThreadInit + 0xC8;

    /* step 3: empty the run queues and the active-thread queue */
    wr(ctx, G_RUN_QUEUE_BITS, 0);
    wr(ctx, G_RUN_QUEUE_HINT, 0);
    for (u32 prio = 0; prio < THREAD_INIT_QUEUE_COUNT; prio++) {
        const u32 q = RUN_QUEUE + prio * RUN_QUEUE_STRIDE;
        ctx->gpr[29] = q; ctx->gpr[30] = prio;
        guest_call(ctx, FN_INIT_THREAD_QUEUE, q);
        ctx->lr = SDK___OSThreadInit + 0xE4;
    }
    ctx->gpr[29] = RUN_QUEUE + THREAD_INIT_QUEUE_COUNT * RUN_QUEUE_STRIDE;
    ctx->gpr[30] = 0x80000000u;
    guest_call(ctx, FN_INIT_THREAD_QUEUE, OS_ACTIVE_HEAD);
    ctx->lr = SDK___OSThreadInit + 0x100;

    const u32 tail = rd(ctx, OS_ACTIVE_TAIL);                       /* append th to the active queue */
    if (tail == 0) wr(ctx, OS_ACTIVE_HEAD, th);
    else wr(ctx, tail + TH_ACTIVE_NEXT, th);
    wr(ctx, th + TH_ACTIVE_PREV, tail);
    ctx->gpr[30] = 0;
    wr(ctx, th + TH_ACTIVE_NEXT, 0);
    wr(ctx, OS_ACTIVE_TAIL, th);
    guest_call(ctx, FN_CLEAR_CONTEXT, IDLE_CONTEXT);
    ctx->lr = SDK___OSThreadInit + 0x134;
    wr(ctx, G_RESCHEDULE, 0);

    ctx->gpr[28] = s28; ctx->gpr[29] = s29; ctx->gpr[30] = s30; ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0x18);
}

/** OSGetCurrentThread() -> __OSCurrentThread (low memory 0x800000E4). Original 0x8031D510, 3 instr. */
void port_OSGetCurrentThread(CPUState* ctx)
{
    ctx->gpr[3] = rd(ctx, OS_CURRENT_THREAD);
}
