/* l6b - logic batch 6 (SDK functions, 2026-11-22): small Dolphin SDK pieces as readable C - the OS interrupt mask,
 * the reset-function queue, thread queues, the DVD file-system path lookup, the VI TV format, the ARAM stack allocator
 * and the memory-card control-block bookkeeping. All of them only read and write the SDK's RAM state (plus, for
 * __OSUnmaskInterrupts, the interrupt mask registers through SetInterruptMask, which is still called as the original
 * calls it).
 *
 *   0x8031A870 __OSUnmaskInterrupts      0x8031C108 OSRegisterResetFunction   0x8031D500 OSInitThreadQueue
 *   0x80320824 DVDConvertPathToEntrynum  0x80320E28 DVDChangeDir              0x803259D4 VIGetTvFormat
 *   0x80327F0C ARAlloc                   0x8032B6EC __CARDGetDiskID           0x8032B77C __CARDGetControlBlock
 *   0x80331174 __CARDGetStatusEx
 */
#include "port.h"

static const u32 OS_INTERRUPT_MASK = 0x800000C4u;      /* OSGlobals: the interrupts masked by software (__OSMaskInterrupts) */
static const u32 OS_USER_INTERRUPT_MASK = 0x800000C8u; /* OSGlobals: the interrupts masked by the user (OSSetInterruptMask) */
static const u32 G_RESET_QUEUE_HEAD = SMALL_DATA_BELOW(0x38D8), G_RESET_QUEUE_TAIL = SMALL_DATA_BELOW(0x38D4);
/* DVD file system */
static const u32 G_FST_START = SMALL_DATA_BELOW(0x384C);            /* FST entries, 12 bytes each */
static const u32 G_FST_STRINGS = SMALL_DATA_BELOW(0x3848);          /* the FST string table */
static const u32 G_CURRENT_DIR = SMALL_DATA_BELOW(0x3840);          /* entry number of the current directory */
static const u32 G_LONG_FILE_NAMES = SMALL_DATA_BELOW(0x383C);      /* __DVDLongFileNameFlag (0: names must be 8.3) */
static const u32 S_DVDFS_C = SMALL_DATA_BELOW(0x6410);              /* "dvdfs.c" (OSPanic file argument) */
static const u32 S_ILLEGAL_8_3 = G_S_ILLEGAL_8_3;          /* OSPanic format: the path is not 8.3 */
enum { FST_ENTRY = 12, FST_WORD0 = 0, FST_PARENT = 4, FST_NEXT = 8 };   /* word0: top byte = is-directory, low 24 = name */
/* VI */
static const u32 G_VI_TV_FORMAT = SMALL_DATA_BELOW(0x378C);
static const u32 VI_TV_FORMAT_CASES = G_VI_TV_FORMAT_CASES;     /* the switch's jump table (7 entries) */
/* ARAM */
static const u32 G_AR_STACK_POINTER = SMALL_DATA_BELOW(0x3700), G_AR_FREE_BLOCKS = SMALL_DATA_BELOW(0x36FC), G_AR_BLOCK_LENGTH = SMALL_DATA_BELOW(0x36F8);
/* CARD */
static const u32 CARD_BLOCKS = G_CARD_BLOCKS;            /* __CARDBlock[2], 0x110 bytes each */
enum { CARD_BLOCK_SIZE = 0x110, CB_ATTACHED = 0x00, CB_RESULT = 0x04, CB_XFER_CALLBACK = 0xD0, CB_DISK_ID = 0x10C };
enum { CARD_RESULT_READY = 0, CARD_RESULT_BUSY = -1, CARD_RESULT_NOCARD = -3, CARD_RESULT_NOPERM = -10,
       CARD_RESULT_FATAL_ERROR = -128, CARD_MAX_FILE = 127, CARD_DIR_ENTRY = 0x40 };

enum { FN_SET_INTERRUPT_MASK = 0x8031A510u, FN_OSPANIC = SDK_OSPanic, FN_TOLOWER = 0x803434D4u,
       FN_DVD_CONVERT_PATH = SDK_DVDConvertPathToEntrynum, FN_CARD_GET_CONTROL_BLOCK = SDK___CARDGetControlBlock, FN_CARD_GET_DIR_BLOCK = SDK___CARDGetDirBlock,
       FN_CARD_ACCESS = SDK___CARDAccess, FN_CARD_IS_PUBLIC = SDK___CARDIsPublic, FN_MEMMOVE = SDK_memmove,
       FN_CARD_PUT_CONTROL_BLOCK = SDK___CARDPutControlBlock };

#define MSR_EE 0x8000u              /* PowerPC MSR bit: external interrupts enabled */
#define FST_DIR_FLAG 0xFF000000u    /* FST word0: top byte non-zero = the entry is a directory */
#define FST_NAME_MASK 0x00FFFFFFu   /* FST word0: low 24 bits = offset of the name in the string table */
/* stack slots (the frame size is in the name); callee-saved registers are stored at the top of the frame */
enum { STK20_R31 = 0x1C, STK20_R30 = 0x18, STK20_R29 = 0x14,
       STK18_R31 = 0x14, STK18_R30 = 0x10,
       STK10_R31 = 0x0C,
       STK28_R31 = 0x24, STK28_R30 = 0x20, STK28_R29 = 0x1C, STK28_CARD_PTR = 0x14,
       STK48_SAVED_GPRS = 0x18 };     /* r20..r31, 4 bytes each */

static inline u32 rd(CPUState* ctx, u32 a) { return mem_read32(ctx, a); }
static inline u32 read_u8(CPUState* ctx, u32 a) { return mem_read8(ctx, a); }
static inline void wr(CPUState* ctx, u32 a, u32 v) { mem_write32(ctx, a, v); }

/* OSDisableInterrupts / OSRestoreInterrupts inline, leaving r3/r4/r5 as the originals do */
static u32 int_disable(CPUState* ctx) {
    const u32 msr = ctx->msr;
    ctx->gpr[4] = msr & ~MSR_EE;
    ctx->msr = ctx->gpr[4];
    return ctx->gpr[3] = (msr >> 15) & 1u;
}
static void int_restore(CPUState* ctx, u32 level) {
    const u32 msr = ctx->msr;
    ctx->gpr[4] = msr;
    ctx->gpr[5] = level ? (msr | MSR_EE) : (msr & ~MSR_EE);
    ctx->msr = ctx->gpr[5];
    ctx->gpr[3] = (msr >> 15) & 1u;
}

/** __OSUnmaskInterrupts(mask) -> the previous software mask - remove `mask` from the OS interrupt mask and, for the
 * interrupts that were masked (by the OS or the user), let SetInterruptMask reprogram the hardware mask registers
 * group by group (it returns the bits still to handle). Original 0x8031A870 (34 instructions, 32-byte frame, r29-r31). */
void port_OSUnmaskInterrupts(CPUState* ctx)
{
    const u32 saved_lr = ctx->lr, saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    wr(ctx, sp + STK20_R31, saved_r31); wr(ctx, sp + STK20_R30, saved_r30); wr(ctx, sp + STK20_R29, saved_r29);
    const u32 mask = ctx->gpr[3];
    const u32 level = int_disable(ctx);
    const u32 prev = rd(ctx, OS_INTERRUPT_MASK);
    const u32 user = rd(ctx, OS_USER_INTERRUPT_MASK);
    u32 todo = mask & (prev | user);
    const u32 now = prev & ~mask;
    wr(ctx, OS_INTERRUPT_MASK, now);
    const u32 combined = now | user;
    ctx->gpr[29] = prev; ctx->gpr[30] = level; ctx->gpr[31] = combined;
    ctx->gpr[5] = user;                                     /* r5 as the original leaves it for the first call */
    while (todo != 0) {                                     /* SetInterruptMask returns the bits still to program */
        todo = guest_call(ctx, FN_SET_INTERRUPT_MASK, todo, combined);
        ctx->lr = SDK___OSUnmaskInterrupts + 0x58;
    }
    int_restore(ctx, level);
    ctx->gpr[3] = prev;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    ctx->gpr[0] = saved_lr; ctx->lr = saved_lr;
    port_frame_leave(ctx, 0x20);
}

/** OSRegisterResetFunction(info) - insert an OSResetFunctionInfo into the reset queue, which is kept sorted by
 * priority (+4; +8 next, +12 prev): it goes before the first entry with a higher priority, else at the tail.
 * r3 stays `info`. Original 0x8031C108 (33 instructions, leaf). */
enum { RF_PRIORITY = 4, RF_NEXT = 8, RF_PREV = 12 };
void port_OSRegisterResetFunction(CPUState* ctx)
{
    const u32 info = ctx->gpr[3];
    u32 at = rd(ctx, G_RESET_QUEUE_HEAD);
    while (at != 0 && rd(ctx, at + RF_PRIORITY) <= rd(ctx, info + RF_PRIORITY))   /* unsigned, as the original */
        at = rd(ctx, at + RF_NEXT);
    if (at == 0) {                                          /* append at the tail */
        const u32 tail = rd(ctx, G_RESET_QUEUE_TAIL);
        if (tail == 0) wr(ctx, G_RESET_QUEUE_HEAD, info);
        else wr(ctx, tail + RF_NEXT, info);
        wr(ctx, info + RF_PREV, tail);
        wr(ctx, info + RF_NEXT, 0);
        wr(ctx, G_RESET_QUEUE_TAIL, info);
    } else {                                                /* insert before `at` */
        wr(ctx, info + RF_NEXT, at);
        const u32 prev = rd(ctx, at + RF_PREV);
        wr(ctx, at + RF_PREV, info);
        wr(ctx, info + RF_PREV, prev);
        if (prev == 0) wr(ctx, G_RESET_QUEUE_HEAD, info);
        else wr(ctx, prev + RF_NEXT, info);
    }
}

/** OSInitThreadQueue(queue) - empty a thread queue (head +0, tail +4 = NULL). r3 stays `queue`.
 * Original 0x8031D500 (4 instructions). */
void port_OSInitThreadQueue(CPUState* ctx)
{
    const u32 queue = ctx->gpr[3];
    wr(ctx, queue + 4, 0);
    wr(ctx, queue + 0, 0);
}

/* the callee-saved registers DVDConvertPathToEntrynum keeps its state in (r20..r31); they are put in ctx before each
 * call so a callee sees them as under the original */
typedef struct {
    u32 str;        /* r20: position in the FST name being compared */
    u32 name;       /* r21: position in the path component being compared */
    u32 lower;      /* r22: tolower of the FST name character */
    u32 path;       /* r23: the path component being looked up */
    u32 ext;        /* r24: start of the 8.3 extension */
    u32 orig;       /* r25: the whole path (for OSPanic) */
    u32 entry;      /* r26: the directory looked in, then the entry being compared */
    u32 len;        /* r27: length of the path component */
    u32 r28;        /* r28: end of the component while scanning, then entry * 12 */
    u32 dir_ofs;    /* r29: directory * 12 */
    u32 is_dir;     /* r30: the component is followed by '/' (must be a directory) */
    u32 panic_fmt;  /* r31 */
} DvdRegs;
static void dvd_sync(CPUState* ctx, const DvdRegs* r) {
    ctx->gpr[20] = r->str; ctx->gpr[21] = r->name; ctx->gpr[22] = r->lower; ctx->gpr[23] = r->path;
    ctx->gpr[24] = r->ext; ctx->gpr[25] = r->orig; ctx->gpr[26] = r->entry; ctx->gpr[27] = r->len;
    ctx->gpr[28] = r->r28; ctx->gpr[29] = r->dir_ofs; ctx->gpr[30] = r->is_dir; ctx->gpr[31] = r->panic_fmt;
}
static inline u32 sext8(u32 c) { return (u32)(s32)(s8)c; }

/** DVDConvertPathToEntrynum(path) -> FST entry number, or -1 - walk `path` from the current directory ("/" restarts
 * at the root, "." and ".." as usual), comparing each component case-insensitively (tolower) with the names of the
 * directory's entries; a component followed by '/' only matches directories. Without long file names an illegal
 * 8.3 component calls OSPanic (and the lookup goes on if it returns). Original 0x80320824 (189 instructions,
 * 72-byte frame, r20-r31 saved by stmw). */
void port_DVDConvertPathToEntrynum(CPUState* ctx)
{
    const u32 saved_lr = ctx->lr;
    u32 saved[12];
    for (int i = 0; i < 12; i++) saved[i] = ctx->gpr[20 + i];
    const u32 sp = port_frame_enter(ctx, 0x48);
    for (int i = 0; i < 12; i++) wr(ctx, sp + STK48_SAVED_GPRS + 4 * (u32)i, saved[i]);

    DvdRegs r = { saved[0], saved[1], saved[2], ctx->gpr[3], saved[4], ctx->gpr[3], 0, saved[7], saved[8], saved[9],
                  saved[10], S_ILLEGAL_8_3 };
    r.entry = rd(ctx, G_CURRENT_DIR);
    u32 result;
    for (;;) {
        /* "/", "./", "../" prefixes; the path ending here names the directory reached */
        const u32 c = read_u8(ctx, r.path);
        if (c == 0) { result = r.entry; break; }
        if (c == '/') { r.entry = 0; r.path += 1; continue; }
        if (c == '.') {
            const u32 c1 = read_u8(ctx, r.path + 1);
            if (c1 == '.') {
                const u32 c2 = read_u8(ctx, r.path + 2);
                if (c2 == '/') { r.entry = rd(ctx, rd(ctx, G_FST_START) + r.entry * FST_ENTRY + FST_PARENT); r.path += 3; continue; }
                if (c2 == 0) { result = rd(ctx, rd(ctx, G_FST_START) + r.entry * FST_ENTRY + FST_PARENT); break; }
            } else if (c1 == '/') { r.path += 2; continue; }
            else if (c1 == 0) { result = r.entry; break; }
        }

        /* find the end of the component (8.3-checked without long file names) */
        if (rd(ctx, G_LONG_FILE_NAMES) == 0) {
            u32 has_ext = 0, illegal = 0;
            for (r.r28 = r.path;; r.r28++) {
                const u32 ch = read_u8(ctx, r.r28);
                if (ch == 0 || ch == '/') break;
                if (ch == '.') {
                    if ((s32)(r.r28 - r.path) > 8 || has_ext == 1) { illegal = 1; break; }
                    r.ext = r.r28 + 1;
                    has_ext = 1;
                } else if (ch == ' ') illegal = 1;
            }
            if (has_ext == 1 && (s32)(r.r28 - r.ext) > 3) illegal = 1;
            if (illegal) {
                dvd_sync(ctx, &r);
                guest_call(ctx, FN_OSPANIC, S_DVDFS_C, 0x17B /* source line in dvdfs.c */, r.panic_fmt, r.orig);
                ctx->lr = SDK_DVDConvertPathToEntrynum + 0x178;
            }
        } else {
            r.r28 = r.path;
            while (read_u8(ctx, r.r28) != 0 && read_u8(ctx, r.r28) != '/') r.r28++;
        }
        r.is_dir = read_u8(ctx, r.r28) != 0;
        r.dir_ofs = r.entry * FST_ENTRY;
        r.len = r.r28 - r.path;

        /* look through the directory's entries (a subdirectory is skipped as a whole via its "next" index) */
        int found = 0;
        for (r.entry = r.entry + 1; r.entry < rd(ctx, r.dir_ofs + (rd(ctx, G_FST_START) + FST_NEXT)); ) {
            r.r28 = r.entry * FST_ENTRY;
            const u32 word0 = rd(ctx, rd(ctx, G_FST_START) + r.r28);
            if ((word0 & FST_DIR_FLAG) != 0 || r.is_dir != 1) {
                r.name = r.path;
                r.str = rd(ctx, G_FST_STRINGS) + (word0 & FST_NAME_MASK);
                int same;
                for (;;) {
                    const u32 a = read_u8(ctx, r.str);
                    if (a == 0) {                       /* the FST name ended: the component must end too */
                        const u32 b = read_u8(ctx, r.name);
                        same = (b == '/' || b == 0);
                        break;
                    }
                    r.str += 1;
                    dvd_sync(ctx, &r);
                    const u32 la = guest_call(ctx, FN_TOLOWER, sext8(a));
                    ctx->lr = SDK_DVDConvertPathToEntrynum + 0x218;
                    const u32 b = read_u8(ctx, r.name);
                    r.lower = la;
                    r.name += 1;
                    dvd_sync(ctx, &r);
                    const u32 lb = guest_call(ctx, FN_TOLOWER, sext8(b));
                    ctx->lr = SDK_DVDConvertPathToEntrynum + 0x22C;
                    if (lb != r.lower) { same = 0; break; }
                }
                if (same == 1) { found = 1; break; }
            }
            const u32 e = rd(ctx, G_FST_START) + r.r28;
            r.entry = (rd(ctx, e + FST_WORD0) & FST_DIR_FLAG) ? rd(ctx, e + FST_NEXT) : r.entry + 1;
        }
        if (!found) { result = 0xFFFFFFFFu; break; }
        if (r.is_dir == 0) { result = r.entry; break; }
        r.path = r.len + r.path + 1;                    /* descend into the matched directory */
    }

    ctx->gpr[3] = result;
    for (int i = 0; i < 12; i++) ctx->gpr[20 + i] = saved[i];
    ctx->gpr[0] = saved_lr; ctx->lr = saved_lr;
    port_frame_leave(ctx, 0x48);
}

/** DVDChangeDir(path) -> TRUE if `path` names a directory, which becomes the current directory; FALSE otherwise.
 * Original 0x80320E28 (24 instructions, 8-byte frame). */
void port_DVDChangeDir(CPUState* ctx)
{
    const u32 saved_lr = ctx->lr;
    port_frame_enter(ctx, 8);
    const s32 entry = (s32)guest_call(ctx, FN_DVD_CONVERT_PATH, ctx->gpr[3]);
    ctx->lr = SDK_DVDChangeDir + 0x10;
    u32 ok = 0;
    if (entry >= 0 && (rd(ctx, rd(ctx, G_FST_START) + (u32)entry * FST_ENTRY) & FST_DIR_FLAG) != 0) {
        wr(ctx, G_CURRENT_DIR, (u32)entry);
        ok = 1;
    }
    ctx->gpr[3] = ok;
    ctx->gpr[0] = saved_lr; ctx->lr = saved_lr;
    port_frame_leave(ctx, 8);
}

/** VIGetTvFormat() -> the TV format: 0 (NTSC) for modes 0/3/6, 1 (PAL) for 1/4, the mode itself for 2/5 (MPAL,
 * EURGB60); for any other mode the original returns its r31 unchanged (the caller's r31). Read with interrupts off.
 * Original 0x803259D4 (26 instructions, 16-byte frame, r31 saved; a jump-table switch, ctr = the case address). */
void port_VIGetTvFormat(CPUState* ctx)
{
    const u32 saved_lr = ctx->lr, saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    wr(ctx, sp + STK10_R31, saved_r31);
    const u32 level = int_disable(ctx);
    const u32 mode = rd(ctx, G_VI_TV_FORMAT);
    u32 format = saved_r31;
    if (mode <= 6) {
        ctx->ctr = rd(ctx, VI_TV_FORMAT_CASES + mode * 4);
        switch (mode) {
        case 0: case 3: case 6: format = 0; break;
        case 1: case 4: format = 1; break;
        default: format = mode; break;              /* 2, 5 */
        }
    }
    int_restore(ctx, level);
    ctx->gpr[3] = format;
    ctx->gpr[31] = saved_r31;
    ctx->gpr[0] = saved_lr; ctx->lr = saved_lr;
    port_frame_leave(ctx, 0x10);
}

/** ARAlloc(length) -> the ARAM address of the new block - take `length` bytes off the ARAM stack, record the length
 * in the block list and count one free block slot less, with interrupts off.
 * Original 0x80327F0C (26 instructions, 24-byte frame, r30/r31 saved). */
void port_ARAlloc(CPUState* ctx)
{
    const u32 saved_lr = ctx->lr, saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x18);
    wr(ctx, sp + STK18_R31, saved_r31); wr(ctx, sp + STK18_R30, saved_r30);
    const u32 length = ctx->gpr[3];
    const u32 level = int_disable(ctx);
    const u32 addr = rd(ctx, G_AR_STACK_POINTER);
    const u32 block = rd(ctx, G_AR_BLOCK_LENGTH);
    wr(ctx, G_AR_STACK_POINTER, addr + length);
    wr(ctx, block, length);
    const u32 next = rd(ctx, G_AR_BLOCK_LENGTH) + 4;
    const u32 free_blocks = rd(ctx, G_AR_FREE_BLOCKS);
    wr(ctx, G_AR_BLOCK_LENGTH, next);
    wr(ctx, G_AR_FREE_BLOCKS, free_blocks - 1);
    int_restore(ctx, level);
    ctx->gpr[3] = addr;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    ctx->gpr[0] = saved_lr; ctx->lr = saved_lr;
    port_frame_leave(ctx, 0x18);
}

/** __CARDGetDiskID(chan) -> the disk ID pointer of the channel's control block (no range check).
 * Original 0x8032B6EC (6 instructions). */
void port_CARDGetDiskID(CPUState* ctx)
{
    const u32 chan = ctx->gpr[3];
    ctx->gpr[3] = rd(ctx, CARD_BLOCKS + chan * CARD_BLOCK_SIZE + CB_DISK_ID);
}

/** __CARDGetControlBlock(chan, &card) -> CARD result - claim the channel's control block: FATAL_ERROR for a bad
 * channel or one without a disk ID, NOCARD when no card is attached, BUSY when a request is running; otherwise the
 * block's result becomes BUSY, its transfer callback is cleared, *card = the block and READY is returned.
 * Original 0x8032B77C (46 instructions, 32-byte frame, r29-r31 saved). */
void port_CARDGetControlBlock(CPUState* ctx)
{
    const u32 saved_lr = ctx->lr, saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const s32 chan = (s32)ctx->gpr[3];
    const u32 out = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x20);
    wr(ctx, sp + STK20_R31, saved_r31); wr(ctx, sp + STK20_R30, saved_r30); wr(ctx, sp + STK20_R29, saved_r29);
    const u32 card = CARD_BLOCKS + (u32)chan * CARD_BLOCK_SIZE;
    if (chan < 0 || chan >= 2 || rd(ctx, card + CB_DISK_ID) == 0) {
        ctx->gpr[3] = (u32)CARD_RESULT_FATAL_ERROR;
    } else {
        const u32 level = int_disable(ctx);
        s32 result;
        if (rd(ctx, card + CB_ATTACHED) == 0) result = CARD_RESULT_NOCARD;
        else if ((s32)rd(ctx, card + CB_RESULT) == CARD_RESULT_BUSY) result = CARD_RESULT_BUSY;
        else {
            wr(ctx, card + CB_RESULT, (u32)CARD_RESULT_BUSY);
            result = CARD_RESULT_READY;
            wr(ctx, card + CB_XFER_CALLBACK, 0);
            wr(ctx, out, card);
        }
        int_restore(ctx, level);
        ctx->gpr[3] = (u32)result;
    }
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    ctx->gpr[0] = saved_lr; ctx->lr = saved_lr;
    port_frame_leave(ctx, 0x20);
}

/** __CARDGetStatusEx(chan, fileNo, dirent) -> CARD result - copy the 64-byte directory entry of file `fileNo`
 * into `dirent` when the caller may access it (or the file is public), then release the control block with that
 * result (returned through __CARDPutControlBlock). Original 0x80331174 (47 instructions, 40-byte frame, r29-r31 saved,
 * the control block pointer at sp+0x14). */
void port_CARDGetStatusEx(CPUState* ctx)
{
    const u32 saved_lr = ctx->lr, saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const s32 file_no = (s32)ctx->gpr[4];
    const u32 dirent = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x28);
    wr(ctx, sp + STK28_R31, saved_r31); wr(ctx, sp + STK28_R30, saved_r30); wr(ctx, sp + STK28_R29, saved_r29);
    ctx->gpr[30] = (u32)file_no;
    ctx->gpr[29] = dirent;
    if (file_no < 0 || file_no >= CARD_MAX_FILE) {
        ctx->gpr[3] = (u32)CARD_RESULT_FATAL_ERROR;
    } else {
        const u32 card_at = sp + STK28_CARD_PTR;
        const s32 got = (s32)guest_call(ctx, FN_CARD_GET_CONTROL_BLOCK, ctx->gpr[3], card_at);
        ctx->lr = SDK___CARDGetStatusEx + 0x3C;
        if (got >= 0) {
            const u32 dir = guest_call(ctx, FN_CARD_GET_DIR_BLOCK, rd(ctx, card_at));
            ctx->lr = SDK___CARDGetStatusEx + 0x50;
            const u32 ent = dir + ((u32)file_no << 6);
            ctx->gpr[30] = ent;
            u32 result = guest_call(ctx, FN_CARD_ACCESS, rd(ctx, card_at), ent);
            ctx->lr = SDK___CARDGetStatusEx + 0x64;
            ctx->gpr[31] = result;
            if ((s32)result == CARD_RESULT_NOPERM) {
                result = guest_call(ctx, FN_CARD_IS_PUBLIC, ent);
                ctx->lr = SDK___CARDGetStatusEx + 0x78;
                ctx->gpr[31] = result;
            }
            if ((s32)result >= 0) {
                guest_call(ctx, FN_MEMMOVE, dirent, ent, CARD_DIR_ENTRY);
                ctx->lr = SDK___CARDGetStatusEx + 0x94;
            }
            guest_call(ctx, FN_CARD_PUT_CONTROL_BLOCK, rd(ctx, card_at), result);   /* its r3 is the result */
            ctx->lr = SDK___CARDGetStatusEx + 0xA0;
        }
    }
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    ctx->gpr[0] = saved_lr; ctx->lr = saved_lr;
    port_frame_leave(ctx, 0x28);
}
