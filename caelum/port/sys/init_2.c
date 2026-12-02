/* l7b - logic batch 7b (SDK boot functions, 2026-11-23): Dolphin SDK pieces that run once at boot, as readable C -
 * OSClearStack, the C++ static-constructor runner (__init_user / __init_cpp), the DVD work-around and file-system
 * init, the DVD command-queue helpers, DVDInquiry, DVDGetCurrentDiskID and the DVD driver's stateReady. None of them
 * touches a hardware register directly (the DVD hardware is reached through the callees, which stay guest calls).
 *
 *   0x8031E66C OSClearStack              0x8031EBE4 __init_user               0x8031EC04 __init_cpp
 *   0x8031F9AC __DVDInitWA               0x803207A8 __DVDLowSetWAType         0x803207EC __DVDFSInit
 *   0x80322184 stateReady                0x80323048 DVDInquiry                0x80323600 DVDGetCurrentDiskID
 *   0x8032381C __DVDClearWaitingQueue    0x80323854 __DVDPushWaitingQueue     0x803238BC __DVDPopWaitingQueue
 *   0x8032395C __DVDCheckWaitingQueue
 */
#include "port.h"

static const u32 OS_CURRENT_THREAD = 0x800000E4u;      /* OSGlobals: __OSCurrentThread (OSThread*) */
static const u32 OS_BUS_CLOCK = 0x800000F8u;           /* OSGlobals: the bus clock in Hz (timer ticks = bus / 4) */
enum { THREAD_STACK_END = 0x308 };                     /* OSThread: lowest word of the stack (holds the magic) */
static const u32 CTORS_TABLE = G_CTORS_TABLE;            /* _ctors: NULL-terminated table of static constructors */
/* DVD low level / work-around */
static const u32 G_NEXT_COMMAND_NUMBER = SMALL_DATA_BELOW(0x3854);  /* dvdlow.c NextCommandNumber */
/* G_COMMAND_LIST0_CMD (dvdlow.c CommandList[0].cmd) comes from guest_data_names.h */
static const u32 G_WA_TYPE = SMALL_DATA_BELOW(0x3874);              /* WorkAroundType */
static const u32 G_WA_SEEK_LOCATION = SMALL_DATA_BELOW(0x3870);     /* WorkAroundSeekLocation */
/* DVD file system */
static const u32 BOOT_INFO = 0x80000000u;              /* DVDDiskID / OSBootInfo at the start of RAM */
enum { BI_FST_LOCATION = 0x38 };
static const u32 G_BOOT_INFO = SMALL_DATA_BELOW(0x3850);            /* dvdfs.c BootInfo */
static const u32 G_FST_START = SMALL_DATA_BELOW(0x384C);            /* FstStart: FST entries, 12 bytes each */
static const u32 G_FST_STRINGS = SMALL_DATA_BELOW(0x3848);          /* FstStringStart */
static const u32 G_MAX_ENTRY_NUM = SMALL_DATA_BELOW(0x3844);        /* MaxEntryNum = FstStart[0].nextEntryOrLength */
enum { FST_ENTRY = 12, FST_NEXT = 8 };
/* DVD driver (dvd.c) */
static const u32 G_EXECUTING = SMALL_DATA_BELOW(0x3830);            /* executing: the command block being processed */
static const u32 G_PAUSE_FLAG = SMALL_DATA_BELOW(0x3824);           /* PauseFlag */
static const u32 G_PAUSING_FLAG = SMALL_DATA_BELOW(0x3820);         /* PausingFlag */
static const u32 G_FATAL_ERROR_FLAG = SMALL_DATA_BELOW(0x3818);     /* FatalErrorFlag */
static const u32 G_CURR_COMMAND = SMALL_DATA_BELOW(0x3814);         /* CurrCommand */
static const u32 G_RESUME_FROM_HERE = SMALL_DATA_BELOW(0x3808);     /* ResumeFromHere */
static const u32 G_CANCEL_LAST_ERROR = SMALL_DATA_BELOW(0x3804);    /* CancelLastError */
static const u32 G_AUTO_INVALIDATION = SMALL_DATA_BELOW(0x6404);    /* autoInvalidation (initialised TRUE) */
static const u32 DVD_STATIC_BASE = G_DVD_STATIC_BASE;        /* dvd.c statics (kept in r31 by stateReady) */
static const u32 DUMMY_COMMAND_BLOCK = G_DUMMY_COMMAND_BLOCK;    /* DummyCommandBlock (base + 0x40) */
static const u32 RESET_ALARM = G_RESET_ALARM;            /* ResetAlarm (base + 0x70) */
static const u32 WAITING_QUEUE = G_WAITING_QUEUE;          /* WaitingQueue[4]: {next, prev} list heads, 8 bytes each */
enum { WAITING_QUEUE_COUNT = 4 };
/* DVDCommandBlock */
enum { CB_NEXT = 0x00, CB_PREV = 0x04, CB_COMMAND = 0x08, CB_STATE = 0x0C, CB_LENGTH = 0x14, CB_ADDR = 0x18,
       CB_TRANSFERRED = 0x20, CB_CALLBACK = 0x28 };
enum { DVD_STATE_FATAL_ERROR = -1, DVD_STATE_BUSY = 1, DVD_STATE_WAITING = 2, DVD_STATE_COVER_CLOSED = 3,
       DVD_STATE_NO_DISK = 4, DVD_STATE_COVER_OPEN = 5, DVD_STATE_WRONG_DISK = 11 };
enum { DVD_RESULT_FATAL_ERROR = -1, DVD_RESULT_COVER_CLOSED = -4 };
enum { DVD_COMMAND_INQUIRY = 14, DVD_INQUIRY_LENGTH = 0x20 /* bytes returned into the caller buffer */ };
/* Stack slots where the prologues save r30 / r31, per frame size (sp + offset) */
enum { STK_R31_F10 = 0xC, STK_R31_F18 = 0x14, STK_R30_F18 = 0x10, STK_R31_F28 = 0x24, STK_R30_F28 = 0x20 };
enum { RESET_RETRY_MS = 1150, MS_PER_SECOND = 1000 };

enum { FN_OS_GET_STACK_POINTER = 0x803198C0u, FN_INIT_CPP = 0x8031EC04u, FN_DVD_LOW_SET_WA_TYPE = 0x803207A8u,
       FN_OS_INIT_ALARM = SDK___OSInitAlarm, FN_DC_INVALIDATE_RANGE = SDK_DCInvalidateRange,
       FN_DVD_PUSH_WAITING_QUEUE = SDK___DVDPushWaitingQueue, FN_DVD_POP_WAITING_QUEUE = 0x803238BCu,
       FN_DVD_CHECK_WAITING_QUEUE = 0x8032395Cu, FN_DVD_CLEAR_WAITING_QUEUE = 0x8032381Cu,
       FN_STATE_READY = 0x80322184u, FN_STATE_BUSY = 0x803223B4u, FN_DVD_LOW_WAIT_COVER_CLOSE = 0x8032027Cu,
       FN_CB_FOR_STATE_MOTOR_STOPPED = 0x803220A0u, FN_DVD_RESET = SDK_DVDReset, FN_OS_CREATE_ALARM = 0x80317F40u,
       FN_OS_SET_ALARM = SDK_OSSetAlarm, FN_RESET_ALARM_HANDLER = 0x80321EC8u, FN_DVD_STORE_ERROR_CODE = 0x80323B30u,
       FN_DVD_LOW_STOP_MOTOR = 0x8032034Cu, FN_CB_FOR_STATE_ERROR = 0x80321310u };

static inline u32 rd(CPUState* ctx, u32 a) { return mem_read32(ctx, a); }
static inline void wr(CPUState* ctx, u32 a, u32 v) { mem_write32(ctx, a, v); }

/* OSDisableInterrupts / OSRestoreInterrupts inline, leaving r3/r4/r5 as the originals do */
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

/** OSClearStack(val) - fill the current thread's unused stack, from the word after stackEnd up to the stack pointer,
 * with `val` repeated in all four bytes. r3 = the stack pointer (OSGetStackPointer's result).
 * Original 0x8031E66C (43 instructions, 24-byte frame, r31 saved). */
void port_OSClearStack(CPUState* ctx)
{
    const u32 lr0 = ctx->lr, s31 = ctx->gpr[31];
    const u32 b = ctx->gpr[3] & 0xFFu;
    const u32 pattern = (b << 24) | (b << 16) | (b << 8) | b;
    const u32 sp = port_frame_enter(ctx, 0x18);
    wr(ctx, sp + STK_R31_F18, s31);
    ctx->gpr[0] = pattern & 0xFFFFFF00u;                    /* r0 as the original has it at the call */
    ctx->gpr[31] = pattern;
    const u32 stack = guest_call(ctx, FN_OS_GET_STACK_POINTER);
    ctx->lr = 0x8031E694u;
    const u32 start = rd(ctx, rd(ctx, OS_CURRENT_THREAD) + THREAD_STACK_END) + 4;
    const u32 count = (stack + 3 - start) >> 2;             /* words up to the stack pointer (unsigned) */
    if (start < stack) {
        for (u32 i = 0; i < count; i++) wr(ctx, start + 4 * i, pattern);   /* ascending, as both bdnz loops */
        ctx->ctr = 0;
    }
    ctx->gpr[3] = stack;
    ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0x18);
}

/** __init_user() - run the user initialisation: just __init_cpp (the static constructors). r3 = its result.
 * Original 0x8031EBE4 (8 instructions, 8-byte frame). */
void port_init_user(CPUState* ctx)
{
    const u32 lr0 = ctx->lr;
    port_frame_enter(ctx, 8);
    guest_call(ctx, FN_INIT_CPP);
    ctx->lr = 0x8031EBF4u;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 8);
}

/** __init_cpp() - call every static constructor in the NULL-terminated _ctors table (0x803E63A0), in order; each is
 * called with the registers as they are (blrl through r12, r31 = the table position). r3 = the last constructor's
 * result, or 0x803E0000 (the table's high half) when the table is empty.
 * Original 0x8031EC04 (21 instructions, 16-byte frame, r31 saved). */
void port_init_cpp(CPUState* ctx)
{
    const u32 lr0 = ctx->lr, s31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    wr(ctx, sp + STK_R31_F10, s31);
    ctx->gpr[3] = CTORS_TABLE & 0xFFFF0000u;                /* lis r3 */
    ctx->gpr[0] = CTORS_TABLE;
    u32 at = CTORS_TABLE;
    for (;;) {
        const u32 ctor = rd(ctx, at);
        ctx->gpr[12] = ctor;
        if (ctor == 0) break;
        ctx->gpr[31] = at;
        ctx->lr = 0x8031EC34u;
        guest_call(ctx, ctor);
        ctx->lr = 0x8031EC34u;
        at += 4;
    }
    ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0x10);
}

/** __DVDInitWA() - reset the DVD low-level layer's work-around state: NextCommandNumber = 0, CommandList[0].cmd = -1,
 * __DVDLowSetWAType(0, 0), then OSInitAlarm. r3 = OSInitAlarm's result.
 * Original 0x8031F9AC (16 instructions, 8-byte frame). */
void port_DVDInitWA(CPUState* ctx)
{
    const u32 lr0 = ctx->lr;
    port_frame_enter(ctx, 8);
    wr(ctx, G_NEXT_COMMAND_NUMBER, 0);
    wr(ctx, G_COMMAND_LIST0_CMD, 0xFFFFFFFFu);
    ctx->gpr[0] = 0xFFFFFFFFu;
    guest_call(ctx, FN_DVD_LOW_SET_WA_TYPE, 0, 0);
    ctx->lr = 0x8031F9D8u;
    guest_call(ctx, FN_OS_INIT_ALARM);
    ctx->lr = 0x8031F9DCu;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 8);
}

/** __DVDLowSetWAType(type, seekLoc) - store the DVD work-around type and seek location with interrupts disabled.
 * r3 = OSRestoreInterrupts' result. Original 0x803207A8 (17 instructions, 24-byte frame, r30 / r31 saved). */
void port_DVDLowSetWAType(CPUState* ctx)
{
    const u32 lr0 = ctx->lr;
    const u32 type = ctx->gpr[3], loc = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x18);
    wr(ctx, sp + STK_R31_F18, ctx->gpr[31]);
    wr(ctx, sp + STK_R30_F18, ctx->gpr[30]);
    const u32 level = int_disable(ctx);
    wr(ctx, G_WA_TYPE, type);
    wr(ctx, G_WA_SEEK_LOCATION, loc);
    int_restore(ctx, level);
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0x18);
}

/** __DVDFSInit() - point the DVD file system at the FST the apploader left: BootInfo = 0x80000000, FstStart =
 * BootInfo->FSTLocation, and when there is one MaxEntryNum = the root entry's length and FstStringStart = the end of
 * the entries. r3 = FstStart. Original 0x803207EC (14 instructions, leaf). */
void port_DVDFSInit(CPUState* ctx)
{
    wr(ctx, G_BOOT_INFO, BOOT_INFO);
    wr(ctx, G_FST_START, rd(ctx, BOOT_INFO + BI_FST_LOCATION));
    const u32 fst = rd(ctx, G_FST_START);
    ctx->gpr[3] = fst;
    if (fst == 0) { ctx->gpr[0] = 0; return; }
    wr(ctx, G_MAX_ENTRY_NUM, rd(ctx, fst + FST_NEXT));
    const u32 strings = fst + rd(ctx, G_MAX_ENTRY_NUM) * FST_ENTRY;
    wr(ctx, G_FST_STRINGS, strings);
    ctx->gpr[0] = strings;
}

/* stateReady's "finish the executing block and start the next" step: executing becomes the dummy block, the finished
 * block's callback (if any) gets (result, block), then stateReady runs again. `ret` is the return address of the
 * callback's blrl, `ret2` of the recursive bl. */
static void finish_and_restart(CPUState* ctx, s32 result, u32 ret, u32 ret2)
{
    const u32 finished = rd(ctx, G_EXECUTING);
    ctx->gpr[4] = finished;
    ctx->gpr[0] = DUMMY_COMMAND_BLOCK;
    wr(ctx, G_EXECUTING, DUMMY_COMMAND_BLOCK);
    const u32 callback = rd(ctx, finished + CB_CALLBACK);
    ctx->gpr[12] = callback;
    if (callback != 0) {
        guest_call(ctx, callback, (u32)result, finished);
        ctx->lr = ret;
    }
    guest_call(ctx, FN_STATE_READY);
    ctx->lr = ret2;
}

/** stateReady() - the DVD driver's idle state: when a command block is waiting, pop it as `executing` and run it -
 * fail it at once on a fatal error, resume an interrupted cover / error sequence (ResumeFromHere: wrong disk / no disk /
 * cover open wait for the cover, cover closed restarts or resets the drive, 5 = fatal error), or else mark it busy and
 * go to stateBusy. Nothing waiting: executing = NULL; paused: PausingFlag = TRUE, executing = NULL.
 * r3 = the last callee's result (0 / 1 on the idle / paused exits, the popped block when a resume value is unknown).
 * Original 0x80322184 (140 instructions, 16-byte frame, r31 = the dvd.c statics). */
void port_DVD_stateReady(CPUState* ctx)
{
    const u32 lr0 = ctx->lr, s31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    wr(ctx, sp + STK_R31_F10, s31);
    ctx->gpr[31] = DVD_STATIC_BASE;
    ctx->gpr[3] = 0x804F0000u;                              /* lis r3 (not an argument of the callee) */

    const u32 waiting = guest_call(ctx, FN_DVD_CHECK_WAITING_QUEUE);
    ctx->lr = 0x803221A0u;
    if (waiting == 0) {                                     /* nothing to do: r3 stays 0 */
        ctx->gpr[0] = 0;
        wr(ctx, G_EXECUTING, 0);
    } else if ((s32)rd(ctx, G_PAUSE_FLAG) != 0) {
        ctx->gpr[3] = 1;
        ctx->gpr[0] = 0;
        wr(ctx, G_PAUSING_FLAG, 1);
        wr(ctx, G_EXECUTING, 0);
    } else {
        const u32 popped = guest_call(ctx, FN_DVD_POP_WAITING_QUEUE);
        ctx->lr = 0x803221D8u;
        const u32 fatal = rd(ctx, G_FATAL_ERROR_FLAG);
        wr(ctx, G_EXECUTING, popped);
        if ((s32)fatal != 0) {
            ctx->gpr[3] = rd(ctx, G_EXECUTING);
            wr(ctx, ctx->gpr[3] + CB_STATE, (u32)DVD_STATE_FATAL_ERROR);
            finish_and_restart(ctx, DVD_RESULT_FATAL_ERROR, 0x80322218u, 0x8032221Cu);
        } else {
            const u32 exec = rd(ctx, G_EXECUTING);
            ctx->gpr[4] = exec;
            wr(ctx, G_CURR_COMMAND, rd(ctx, exec + CB_COMMAND));
            if (rd(ctx, G_RESUME_FROM_HERE) == 0) {
                ctx->gpr[0] = DVD_STATE_BUSY;
                wr(ctx, exec + CB_STATE, DVD_STATE_BUSY);
                guest_call(ctx, FN_STATE_BUSY, rd(ctx, G_EXECUTING), exec);
                ctx->lr = 0x803223A0u;
            } else {
                const s32 resume = (s32)rd(ctx, G_RESUME_FROM_HERE);
                switch (resume) {
                case 2: case 3: case 4: {                   /* stateMotorStopped: wait for the cover to close */
                    const u32 state = resume == 2 ? DVD_STATE_WRONG_DISK
                                    : resume == 3 ? DVD_STATE_NO_DISK : DVD_STATE_COVER_OPEN;
                    ctx->gpr[0] = state;
                    wr(ctx, exec + CB_STATE, state);
                    guest_call(ctx, FN_DVD_LOW_WAIT_COVER_CLOSE, FN_CB_FOR_STATE_MOTOR_STOPPED);
                    ctx->lr = resume == 2 ? 0x80322288u : resume == 3 ? 0x803222A0u : 0x803222B8u;
                    break;
                }
                case 1: case 6: case 7: {                   /* stateCoverClosed */
                    ctx->gpr[0] = DVD_STATE_COVER_CLOSED;
                    wr(ctx, exec + CB_STATE, DVD_STATE_COVER_CLOSED);
                    const s32 cmd = (s32)rd(ctx, G_CURR_COMMAND);
                    ctx->gpr[0] = (u32)cmd;
                    if (cmd == 4 || cmd == 5 || cmd == 13 || cmd == 15) {
                        guest_call(ctx, FN_DVD_CLEAR_WAITING_QUEUE);
                        ctx->lr = 0x803222F8u;
                        finish_and_restart(ctx, DVD_RESULT_COVER_CLOSED, 0x8032231Cu, 0x80322320u);
                    } else {                                /* reset the drive, check again in 1150 ms */
                        guest_call(ctx, FN_DVD_RESET);
                        ctx->lr = 0x80322328u;
                        guest_call(ctx, FN_OS_CREATE_ALARM, RESET_ALARM);
                        ctx->lr = 0x80322330u;
                        const u32 ticks_per_ms = (rd(ctx, OS_BUS_CLOCK) >> 2) / MS_PER_SECOND;
                        const u32 ticks = ticks_per_ms * RESET_RETRY_MS;
                        ctx->gpr[0] = ticks_per_ms;
                        guest_call(ctx, FN_OS_SET_ALARM, RESET_ALARM, 0x10624DD3u, 0, ticks, FN_RESET_ALARM_HANDLER);
                        ctx->lr = 0x80322364u;
                    }
                    break;
                }
                case 5:                                     /* stateError(CancelLastError) */
                    ctx->gpr[0] = (u32)DVD_STATE_FATAL_ERROR;
                    wr(ctx, exec + CB_STATE, (u32)DVD_STATE_FATAL_ERROR);
                    guest_call(ctx, FN_DVD_STORE_ERROR_CODE, rd(ctx, G_CANCEL_LAST_ERROR));
                    ctx->lr = 0x80322378u;
                    guest_call(ctx, FN_DVD_LOW_STOP_MOTOR, FN_CB_FOR_STATE_ERROR);
                    ctx->lr = 0x80322384u;
                    break;
                default:                                    /* unknown resume point: r3 stays the popped block */
                    ctx->gpr[3] = popped;
                    break;
                }
                ctx->gpr[0] = 0;
                wr(ctx, G_RESUME_FROM_HERE, 0);
            }
        }
    }
    ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0x10);
}

/** DVDInquiry(block, id, callback) -> TRUE - queue a drive-inquiry command (32 bytes into `id`) at priority 2 and
 * start the driver if it is idle and not paused. With autoInvalidation the destination is invalidated from the data
 * cache first. Original 0x80323048 (52 instructions, 40-byte frame, r30 / r31 saved). */
void port_DVDInquiry(CPUState* ctx)
{
    const u32 lr0 = ctx->lr, s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    const u32 block = ctx->gpr[3], addr = ctx->gpr[4], callback = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x28);
    wr(ctx, sp + STK_R31_F28, s31);
    wr(ctx, sp + STK_R30_F28, s30);
    ctx->gpr[31] = block;
    wr(ctx, block + CB_COMMAND, DVD_COMMAND_INQUIRY);
    wr(ctx, block + CB_ADDR, addr);
    wr(ctx, block + CB_LENGTH, DVD_INQUIRY_LENGTH);
    wr(ctx, block + CB_TRANSFERRED, 0);
    wr(ctx, block + CB_CALLBACK, callback);
    ctx->gpr[3] = DVD_INQUIRY_LENGTH;
    ctx->gpr[0] = rd(ctx, G_AUTO_INVALIDATION);
    if ((s32)ctx->gpr[0] != 0) {
        const u32 cmd = rd(ctx, block + CB_COMMAND);
        ctx->gpr[3] = cmd;
        ctx->gpr[0] = cmd - 4;
        if (cmd == 1 || cmd - 4 <= 1 || cmd == DVD_COMMAND_INQUIRY) {   /* read / inquiry commands */
            guest_call(ctx, FN_DC_INVALIDATE_RANGE, rd(ctx, block + CB_ADDR), rd(ctx, block + CB_LENGTH));
            ctx->lr = SDK_DVDInquiry + 0x70;
        }
    }
    const u32 level = int_disable(ctx);
    ctx->gpr[0] = DVD_STATE_WAITING;
    wr(ctx, block + CB_STATE, DVD_STATE_WAITING);
    ctx->gpr[30] = level;
    const u32 result = guest_call(ctx, FN_DVD_PUSH_WAITING_QUEUE, 2, block);
    ctx->lr = SDK_DVDInquiry + 0x8C;
    ctx->gpr[31] = result;
    ctx->gpr[0] = rd(ctx, G_EXECUTING);
    if (ctx->gpr[0] == 0) {
        ctx->gpr[0] = rd(ctx, G_PAUSE_FLAG);
        if ((s32)ctx->gpr[0] == 0) {
            guest_call(ctx, FN_STATE_READY);
            ctx->lr = SDK_DVDInquiry + 0xAC;
        }
    }
    int_restore(ctx, level);
    ctx->gpr[3] = result;
    ctx->gpr[30] = s30; ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0x28);
}

/** DVDGetCurrentDiskID() -> the DVDDiskID of the inserted disc, which the IPL leaves at 0x80000000.
 * Original 0x80323600 (2 instructions, leaf). */
void port_DVDGetCurrentDiskID(CPUState* ctx)
{
    ctx->gpr[3] = BOOT_INFO;
}

/** __DVDClearWaitingQueue() - empty the four priority queues (each list head points at itself both ways).
 * r3 = the last head. Original 0x8032381C (14 instructions, leaf). */
void port_DVDClearWaitingQueue(CPUState* ctx)
{
    for (u32 i = 0; i < WAITING_QUEUE_COUNT; i++) {
        const u32 q = WAITING_QUEUE + 8 * i;
        wr(ctx, q + CB_NEXT, q);
        wr(ctx, q + CB_PREV, q);
    }
    ctx->gpr[5] = WAITING_QUEUE + 8;
    ctx->gpr[4] = WAITING_QUEUE + 16;
    ctx->gpr[3] = WAITING_QUEUE + 24;
}

/** __DVDPushWaitingQueue(prio, block) -> TRUE - append a command block to the tail of priority queue `prio` with
 * interrupts disabled. Original 0x80323854 (26 instructions, 24-byte frame, r30 / r31 saved). */
void port_DVDPushWaitingQueue(CPUState* ctx)
{
    const u32 lr0 = ctx->lr;
    const u32 prio = ctx->gpr[3], block = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x18);
    wr(ctx, sp + STK_R31_F18, ctx->gpr[31]);
    wr(ctx, sp + STK_R30_F18, ctx->gpr[30]);
    const u32 level = int_disable(ctx);
    const u32 q = WAITING_QUEUE + (prio << 3);
    wr(ctx, rd(ctx, q + CB_PREV) + CB_NEXT, block);         /* old tail -> block */
    wr(ctx, block + CB_PREV, rd(ctx, q + CB_PREV));
    wr(ctx, block + CB_NEXT, q);
    wr(ctx, q + CB_PREV, block);
    int_restore(ctx, level);
    ctx->gpr[3] = 1;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0x18);
}

/** __DVDPopWaitingQueue() -> the first block of the highest-priority (lowest-numbered) non-empty queue, unlinked
 * (its next / prev cleared), or NULL. The interrupts are restored and disabled again around the unlink, exactly as
 * the original. ctr is left at 4 - queue index (0 when every queue is empty).
 * Original 0x803238BC (40 instructions, 16-byte frame, r31 saved). */
void port_DVDPopWaitingQueue(CPUState* ctx)
{
    const u32 lr0 = ctx->lr;
    const u32 sp = port_frame_enter(ctx, 0x10);
    wr(ctx, sp + STK_R31_F10, ctx->gpr[31]);
    const u32 level = int_disable(ctx);
    for (u32 i = 0; i < WAITING_QUEUE_COUNT; i++) {
        const u32 head = WAITING_QUEUE + 8 * i;
        if (rd(ctx, head + CB_NEXT) == head) continue;
        ctx->ctr = WAITING_QUEUE_COUNT - i;
        int_restore(ctx, level);
        const u32 level2 = int_disable(ctx);
        const u32 q = WAITING_QUEUE + (i << 3);
        const u32 block = rd(ctx, q + CB_NEXT);
        wr(ctx, q + CB_NEXT, rd(ctx, block + CB_NEXT));
        wr(ctx, rd(ctx, block + CB_NEXT) + CB_PREV, q);
        int_restore(ctx, level2);
        ctx->gpr[0] = 0;
        wr(ctx, block + CB_NEXT, 0);
        wr(ctx, block + CB_PREV, 0);
        ctx->gpr[3] = block;
        ctx->gpr[0] = lr0; ctx->lr = lr0;
        port_frame_leave(ctx, 0x10);
        return;
    }
    ctx->ctr = 0;
    int_restore(ctx, level);
    ctx->gpr[3] = 0;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0x10);
}

/** __DVDCheckWaitingQueue() -> TRUE when any of the four priority queues holds a block (checked with interrupts
 * disabled). ctr is left at 4 - the first non-empty queue's index (0 when all are empty).
 * Original 0x8032395C (22 instructions, 8-byte frame). */
void port_DVDCheckWaitingQueue(CPUState* ctx)
{
    const u32 lr0 = ctx->lr;
    port_frame_enter(ctx, 8);
    const u32 level = int_disable(ctx);
    u32 found = 0;
    ctx->ctr = 0;
    for (u32 i = 0; i < WAITING_QUEUE_COUNT; i++) {
        const u32 head = WAITING_QUEUE + 8 * i;
        if (rd(ctx, head + CB_NEXT) != head) { found = 1; ctx->ctr = WAITING_QUEUE_COUNT - i; break; }
    }
    int_restore(ctx, level);
    ctx->gpr[3] = found;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 8);
}
