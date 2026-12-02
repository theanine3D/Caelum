/* l8d - logic batch L8, part d (vendor / SDK code, 2026-11-23) as readable C:
 *
 *   ASK IME dictionary file stubs and ARAM set-up (0x8039FFF8 .. 0x803A0024), the JoyBus link library's init and its
 *   polling switch (0x803A0070, 0x803A0C84), the ntUtl shared-memory address and its nine option setters
 *   (0x803E05A0, 0x803E0F10 .. 0x803E109C, called by ntUtl_Init 0x803E0920), EXIUnlock (0x803E25E0),
 *   SIRegisterPollingHandler (0x803E38CC) and GBAInit (0x803E4B54).
 *
 * Vendor code (PORT_BRIEF_SDK.md): guest memory goes through mem_readN / mem_writeN; r3 is left as the original leaves
 * it on every path; functions with a frame write their saved words, keep the callee-saved registers the original holds
 * across calls, and mirror LR. Interrupt critical sections are inlined with the registers OSDisableInterrupts /
 * OSRestoreInterrupts leave. None of these touch a hardware register directly (SIEnablePollingInterrupt, called by
 * SIRegisterPollingHandler, does - it is still called as the original calls it).
 */
#include "port.h"

static inline u32 read_u32(CPUState* c, u32 a) { return mem_read32(c, a); }
static inline void write_u8(CPUState* c, u32 a, u32 v) { mem_write8(c, a, (u8)v); }
static inline void write_u16(CPUState* c, u32 a, u32 v) { mem_write16(c, a, (u16)v); }
static inline void write_u32(CPUState* c, u32 a, u32 v) { mem_write32(c, a, v); }

/* OSDisableInterrupts / OSRestoreInterrupts as the originals (0x8031A420 / 0x8031A448) leave r3 / r4 / r5 */
/* MSR bit 0x8000: external interrupts enabled (MSR[EE]) */
#define MSR_EE 0x8000u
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
/* a call from the original: its r3, with LR left at the original's return address `ret` */
#define CALL(ret, ...) ({ const u32 r_ = guest_call(ctx, __VA_ARGS__); ctx->lr = (ret); r_; })

static const u32 K_OS_BUS_CLOCK = 0x800000F8u;   /* OSBootInfo bus clock (Hz); the timer runs at a quarter of it */

/* saved callee-saved registers in the frames below (offset from sp) */
enum { STK18_R31 = 0x14, STK18_R30 = 0x10, STK18_R29 = 0x0C,
       STK20_R31 = 0x1C, STK20_R30 = 0x18, STK20_R29 = 0x14, STK20_R28 = 0x10,
       STK20_GBA_SAVE = 0x0C /* r27..r31 stored with stmw */ };

enum { FN_MEMSET = SDK_memset, FN_MEMCPY = SDK_memcpy, FN_OSINITTHREADQUEUE = SDK_OSInitThreadQueue,
       FN_OSREGISTERRESETFUNCTION = SDK_OSRegisterResetFunction, FN_OSINITALARM = SDK___OSInitAlarm, FN_DSPINIT = SDK_DSPInit,
       FN_SIREFRESHSAMPLINGRATE = 0x803E4ADCu, FN_SETEXIINTERRUPTMASK = 0x803E10D0u,
       FN_SIENABLEPOLLINGINTERRUPT = 0x803E3834u, FN_SIREGISTERPOLLINGHANDLER = 0x803E38CCu,
       FN_SIUNREGISTERPOLLINGHANDLER = 0x803E3998u };

/* ======================================================================================================
 * ASK IME dictionary (ARAM-resident file)
 * ====================================================================================================== */

static const u32 G_DIC_REMAIN    = SMALL_DATA_BELOW(0x300C);   /* bytes left from the read position to the end */
static const u32 G_DIC_POS       = SMALL_DATA_BELOW(0x3008);   /* read position */
static const u32 G_DIC_SIZE      = SMALL_DATA_BELOW(0x3010);   /* file size */
static const u32 G_DIC_PRIO      = SMALL_DATA_BELOW(0x3000);   /* ARQ priority */
static const u32 G_DIC_TIMEOUT   = SMALL_DATA_BELOW(0x3004);   /* DMA timeout in ticks */
static const u32 G_DIC_OWNER     = SMALL_DATA_BELOW(0x2FFC);   /* ARQ owner id */
static const u32 G_DIC_BUSY      = SMALL_DATA_BELOW(0x2FF8);   /* 1 while a DMA is pending */
static const u32 G_DIC_ARAM_BASE = SMALL_DATA_BELOW(0x2FF4);   /* ARAM address of the dictionary file */

/** AskDic_Close(handle) -> 0. Stub of the dictionary file close on this build (the file lives in ARAM). Leaf.
 * Original 0x8039FFF8 (2 instructions); name is descriptive. */
void port_AskDic_Close_8039FFF8(CPUState* ctx)
{
    ctx->gpr[3] = 0;
}

/** AskDic_Open(path, mode) -> 1. Stub of the dictionary file open (always "handle 1"). Leaf.
 * Original 0x803A0000 (2 instructions); name is descriptive. */
void port_AskDic_Open_803A0000(CPUState* ctx)
{
    ctx->gpr[3] = 1;
}

/** AskDic_ArqDone(request) - ARQ completion callback of the dictionary DMA: if the request's owner (request + 4)
 * is the dictionary's ARQ owner, clear the busy flag. Leaves r3 = the request's owner word. Leaf.
 * Original 0x803A0008 (7 instructions); name is descriptive. */
void port_AskDic_ArqDone(CPUState* ctx)
{
    const u32 owner = read_u32(ctx, ctx->gpr[3] + 4);
    ctx->gpr[3] = owner;
    ctx->gpr[0] = read_u32(ctx, G_DIC_OWNER);
    if (owner == ctx->gpr[0]) {
        ctx->gpr[0] = 0;
        write_u32(ctx, G_DIC_BUSY, 0);
    }
}

/** AskDic_SetAram(aram_base, size, owner, priority, timeout_ms) - describe the dictionary file in ARAM: its base
 * address, size (also the remaining byte count; read position 0), the ARQ owner id and priority, and the DMA timeout
 * converted from milliseconds to timer ticks (timeout_ms * (bus_clock / 4 / 1000)). Leaves r3 = 0x10624DD3 (the
 * divide-by-1000 magic). Leaf. Original 0x803A0024 (19 instructions); name is descriptive. */
void port_AskDic_SetAram(CPUState* ctx)
{
    const u32 base = ctx->gpr[3], size = ctx->gpr[4], owner = ctx->gpr[5], prio = ctx->gpr[6];
    const u32 ms = ctx->gpr[7];
    write_u32(ctx, G_DIC_ARAM_BASE, base);
    write_u32(ctx, G_DIC_REMAIN, size);
    write_u32(ctx, G_DIC_POS, 0);
    const u32 ticks_per_sec = read_u32(ctx, K_OS_BUS_CLOCK) >> 2;
    const u32 remain = read_u32(ctx, G_DIC_REMAIN);
    write_u32(ctx, G_DIC_OWNER, owner);
    const u32 ticks_per_ms = (u32)(((u64)0x10624DD3u * ticks_per_sec) >> 32) >> 6;   /* / 1000 */
    write_u32(ctx, G_DIC_SIZE, remain);
    write_u32(ctx, G_DIC_PRIO, prio);
    ctx->gpr[0] = ms * ticks_per_ms;
    write_u32(ctx, G_DIC_TIMEOUT, ctx->gpr[0]);
    ctx->gpr[3] = 0x10624DD3u;
    ctx->gpr[4] = remain;
    ctx->gpr[8] = G_DIC_REMAIN;
}

/* ======================================================================================================
 * JoyBus link library (see port/sys/..._l5_link.c)
 * ====================================================================================================== */

static const u32 LINK = G_LINK;              /* per channel, 104 bytes, 4 channels */
enum { LK_STATE = 0x00, LK_BYTE1 = 0x01, LK_STATUS = 0x1C, LK_THREADQ = 0x20, LK_W28 = 0x28, LK_W2C = 0x2C,
       LK_PREV_KEYS = 0x34, LK_KEYS = 0x38, LK_BYTES = 0x68 };
static const u32 G_LINK_RESETTING = SMALL_DATA_BELOW(0x2FF0);  /* cleared by Link_Init */
static const u32 G_LINK_POLLING   = SMALL_DATA_BELOW(0x2FE8);  /* nonzero while the link polling handler is registered */
static const u32 K_LINK_RESET_INFO = G_LINK_RESET_INFO;     /* the library's OSResetFunctionInfo */
static const u32 K_LINK_POLL_HANDLER = 0x803A0C24u;   /* the SI polling handler of the link library */

/** Link_Init() - clear the four link channel blocks (state bytes, status, words +0x28/+0x2C, the 4-byte key buffers
 * at +0x34 / +0x38 via memset), initialise each channel's thread queue, refresh the SI sampling rate
 * (0x803E4ADC), clear the resetting flag and register the library's reset function. r3 = OSRegisterResetFunction's.
 * Original 0x803A0070 (41 instructions, 0x18-byte frame, r29-r31 saved); name is descriptive. */
void port_Link_Init(CPUState* ctx)
{
    /* prologue: save LR and r29-r31 in a 0x18-byte frame */
    const u32 lr0 = ctx->lr, s29 = ctx->gpr[29], s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x18);
    write_u32(ctx, sp + STK18_R31, s31);
    write_u32(ctx, sp + STK18_R30, s30);
    write_u32(ctx, sp + STK18_R29, s29);
    ctx->gpr[31] = 0;
    /* reset each of the four channel blocks */
    for (u32 i = 0; i < 4; i++) {
        const u32 ch = LINK + i * LK_BYTES;
        ctx->gpr[29] = i;
        ctx->gpr[30] = ch;
        write_u32(ctx, ch + LK_W2C, 0);
        write_u32(ctx, ch + LK_W28, 0);
        write_u8(ctx, ch + LK_STATE, 0);
        write_u8(ctx, ch + LK_BYTE1, 0);
        write_u32(ctx, ch + LK_STATUS, 0);
        CALL(0x803A00BCu, FN_MEMSET, ch + LK_KEYS, 0, 4);
        CALL(0x803A00CCu, FN_MEMSET, ch + LK_PREV_KEYS, 0, 4);
        CALL(0x803A00D4u, FN_OSINITTHREADQUEUE, ch + LK_THREADQ);
    }
    ctx->gpr[29] = 4;
    ctx->gpr[30] = LINK + 4 * LK_BYTES;
    CALL(0x803A00E8u, FN_SIREFRESHSAMPLINGRATE, ctx->gpr[3]);   /* takes no argument */
    /* not resetting; hook into the OS reset chain */
    write_u32(ctx, G_LINK_RESETTING, 0);
    CALL(0x803A00F8u, FN_OSREGISTERRESETFUNCTION, K_LINK_RESET_INFO);   /* its r3 is ours */
    ctx->gpr[29] = s29; ctx->gpr[30] = s30; ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0x18);
}

/** Link_SetPolling(on) -> the previous setting: store `on`, then register (on != 0) or unregister the link
 * library's SI polling handler (0x803A0C24). Original 0x803A0C84 (21 instructions, 0x18-byte frame, r31 saved);
 * name is descriptive. */
void port_Link_SetPolling(CPUState* ctx)
{
    const u32 lr0 = ctx->lr, s31 = ctx->gpr[31];
    const u32 on = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x18);
    write_u32(ctx, sp + STK18_R31, s31);
    /* remember the old setting, store the new one */
    const u32 old = read_u32(ctx, G_LINK_POLLING);
    ctx->gpr[31] = old;
    write_u32(ctx, G_LINK_POLLING, on);
    /* (un)register the SI polling handler to match */
    if (on != 0)
        CALL(0x803A0CB0u, FN_SIREGISTERPOLLINGHANDLER, K_LINK_POLL_HANDLER);
    else
        CALL(0x803A0CC0u, FN_SIUNREGISTERPOLLINGHANDLER, K_LINK_POLL_HANDLER);
    ctx->gpr[3] = old;
    ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0x18);
}

/* ======================================================================================================
 * ntUtl (see port/sys/..._l7e_sdk.c)
 * ====================================================================================================== */

static const u32 G_NTUTL_READY   = SMALL_DATA_BELOW(0x2C40);   /* nonzero once ntUtl_Init has run */
static const u32 G_NTUTL_HEADER  = SMALL_DATA_BELOW(0x2C28);   /* block: +0 "SEGA", +4 flags */
static const u32 G_NTUTL_CONNECT = SMALL_DATA_BELOW(0x2C24);   /* block + 0x7020: "Shared Memory Connect Parameter" area */
static const u32 K_NTUTL_SHM     = 0x80003100u;       /* shared memory area in low memory */
enum { HDR_FLAGS = 0x04, FLAG_DIRTY = 0x800 };

/** ntUtl_SharedMemory() -> 0x80003100, the low-memory area holding the ntUtl block. Leaf.
 * Original 0x803E05A0 (3 instructions); name is descriptive. */
void port_ntUtl_SharedMemory(CPUState* ctx)
{
    ctx->gpr[3] = K_NTUTL_SHM;
}

/* Shared body of the option setters: store `value` (1, 2 or 4 bytes) at connect + `ofs`, set the block's dirty flag,
 * r3 = 0. With `check`, first return -1 when ntUtl is not initialised. Leaves r0 / r4 as the originals. */
static void ntutl_set(CPUState* ctx, int check, int width, u32 ofs)
{
    const u32 value = ctx->gpr[3];
    if (check) {
        ctx->gpr[0] = read_u32(ctx, G_NTUTL_READY);
        if (ctx->gpr[0] == 0) {
            ctx->gpr[3] = 0xFFFFFFFFu;
            return;
        }
    }
    const u32 connect = read_u32(ctx, G_NTUTL_CONNECT);
    if (width == 1) write_u8(ctx, connect + ofs, value);
    else if (width == 2) write_u16(ctx, connect + ofs, value);
    else write_u32(ctx, connect + ofs, value);
    ctx->gpr[3] = 0;
    const u32 hdr = read_u32(ctx, G_NTUTL_HEADER);
    ctx->gpr[4] = hdr;
    ctx->gpr[0] = read_u32(ctx, hdr + HDR_FLAGS) | FLAG_DIRTY;
    write_u32(ctx, hdr + HDR_FLAGS, ctx->gpr[0]);
}

/** ntUtl_SetConnect360(value) -> 0 / -1: byte at connect + 0x360. Original 0x803E0F10 (13 instructions). */
void port_ntUtl_SetConnect360(CPUState* ctx) { ntutl_set(ctx, 1, 1, 0x360); }

/** ntUtl_SetConnect23E(value) -> 0 / -1: halfword at connect + 0x23E. Original 0x803E0F44 (13 instructions). */
void port_ntUtl_SetConnect23E(CPUState* ctx) { ntutl_set(ctx, 1, 2, 0x23E); }

/** ntUtl_SetConnect23D(value) -> 0 / -1: byte at connect + 0x23D. Original 0x803E0F78 (13 instructions). */
void port_ntUtl_SetConnect23D(CPUState* ctx) { ntutl_set(ctx, 1, 1, 0x23D); }

/** ntUtl_SetConnect23C(value) -> 0 / -1: byte at connect + 0x23C. Original 0x803E0FAC (13 instructions). */
void port_ntUtl_SetConnect23C(CPUState* ctx) { ntutl_set(ctx, 1, 1, 0x23C); }

/** ntUtl_SetConnectF4(value) -> 0 / -1: word at connect + 0xF4. Original 0x803E0FE0 (13 instructions). */
void port_ntUtl_SetConnectF4(CPUState* ctx) { ntutl_set(ctx, 1, 4, 0xF4); }

/** ntUtl_SetConnect1C2(value) -> 0: halfword at connect + 0x1C2. Unlike its siblings it does NOT check that ntUtl
 * is initialised. Original 0x803E1014 (8 instructions). */
void port_ntUtl_SetConnect1C2(CPUState* ctx) { ntutl_set(ctx, 0, 2, 0x1C2); }

/** ntUtl_SetConnect1C0(value) -> 0 / -1: halfword at connect + 0x1C0. Original 0x803E1034 (13 instructions). */
void port_ntUtl_SetConnect1C0(CPUState* ctx) { ntutl_set(ctx, 1, 2, 0x1C0); }

/** ntUtl_SetConnect13D(value) -> 0 / -1: byte at connect + 0x13D. Original 0x803E1068 (13 instructions). */
void port_ntUtl_SetConnect13D(CPUState* ctx) { ntutl_set(ctx, 1, 1, 0x13D); }

/** ntUtl_SetConnect13C(value) -> 0 / -1: byte at connect + 0x13C. Original 0x803E109C (13 instructions). */
void port_ntUtl_SetConnect13C(CPUState* ctx) { ntutl_set(ctx, 1, 1, 0x13C); }

/* ======================================================================================================
 * EXIBios.c
 * ====================================================================================================== */

static const u32 ECB = G_EXI_CB;                 /* EXIControl Ecb[3], 0x40 bytes each */
enum { EXI_STATE = 0x0C, EXI_ITEMS = 0x24, EXI_QUEUE = 0x28 /* {dev, callback} x 3 */ };
enum { EXI_STATE_LOCKED = 0x10 };

/** EXIUnlock(chan) -> TRUE, or FALSE when the channel was not locked. With interrupts off: clear the locked bit,
 * update the EXI interrupt mask (0x803E10D0), and if lock requests are queued pop the first one (moving the rest
 * down with memcpy) and call its unlock callback(chan, 0). Original 0x803E25E0 (55 instructions, 0x20-byte frame,
 * r28-r31 saved). */
void port_EXIUnlock(CPUState* ctx)
{
    const u32 lr0 = ctx->lr;
    const u32 s28 = ctx->gpr[28], s29 = ctx->gpr[29], s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    const u32 chan = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    write_u32(ctx, sp + STK20_R31, s31);
    write_u32(ctx, sp + STK20_R30, s30);
    write_u32(ctx, sp + STK20_R29, s29);
    write_u32(ctx, sp + STK20_R28, s28);
    /* this channel's EXIControl block; run the rest with interrupts off */
    const u32 exi = ECB + (chan << 6);
    ctx->gpr[28] = chan;
    ctx->gpr[31] = exi;
    const u32 level = int_disable(ctx);
    ctx->gpr[30] = level;
    if ((read_u32(ctx, exi + EXI_STATE) & EXI_STATE_LOCKED) == 0) {
        int_restore(ctx, level);
        ctx->gpr[3] = 0;
    } else {
        write_u32(ctx, exi + EXI_STATE, read_u32(ctx, exi + EXI_STATE) & ~(u32)EXI_STATE_LOCKED);
        CALL(0x803E264Cu, FN_SETEXIINTERRUPTMASK, chan, exi);
        const s32 items = (s32)read_u32(ctx, exi + EXI_ITEMS);
        if (items > 0) {
            const u32 callback = read_u32(ctx, exi + EXI_QUEUE + 4);
            ctx->gpr[29] = callback;
            write_u32(ctx, exi + EXI_ITEMS, (u32)(items - 1));
            if (items - 1 > 0)
                CALL(0x803E267Cu, FN_MEMCPY, exi + EXI_QUEUE, exi + EXI_QUEUE + 8, read_u32(ctx, exi + EXI_ITEMS) << 3);
            ctx->gpr[12] = callback;
            CALL(0x803E2690u, callback, chan, 0);   /* blrl: an indirect call */
        }
        int_restore(ctx, level);
        ctx->gpr[3] = 1;
    }
    ctx->gpr[28] = s28; ctx->gpr[29] = s29; ctx->gpr[30] = s30; ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0x20);
}

/* ======================================================================================================
 * SIBios.c
 * ====================================================================================================== */

static const u32 SI_RDST_HANDLERS = G_SI_RDST_HANDLERS;    /* static SIPollingHandler RDSTHandler[4] */

/** SIRegisterPollingHandler(handler) -> TRUE / FALSE. With interrupts off: TRUE if the handler is already one of
 * the four; else put it in the first free slot, enable the polling interrupt (SIEnablePollingInterrupt(TRUE)) and
 * return TRUE; FALSE when all four slots are taken. Leaves ctr as the original's bdnz loops do.
 * Original 0x803E38CC (51 instructions, 0x18-byte frame, r30/r31 saved). */
void port_SIRegisterPollingHandler(CPUState* ctx)
{
    const u32 lr0 = ctx->lr, s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    const u32 handler = ctx->gpr[3];
    /* prologue: 0x18-byte frame with r30/r31 saved */
    const u32 sp = port_frame_enter(ctx, 0x18);
    write_u32(ctx, sp + STK18_R31, s31);
    write_u32(ctx, sp + STK18_R30, s30);
    ctx->gpr[30] = handler;
    const u32 level = int_disable(ctx);
    ctx->gpr[31] = level;
    u32 result = 0;
    int done = 0;
    /* pass 1: is the handler already registered? */
    for (u32 i = 0; i < 4; i++) {
        ctx->ctr = 4 - i;
        if (read_u32(ctx, SI_RDST_HANDLERS + i * 4) == handler) {
            result = 1;
            done = 1;
            break;
        }
    }
    /* pass 2: take the first free slot and enable the polling interrupt */
    if (!done) {
        ctx->ctr = 0;
        for (u32 i = 0; i < 4; i++) {
            ctx->ctr = 4 - i;
            if (read_u32(ctx, SI_RDST_HANDLERS + i * 4) == 0) {
                write_u32(ctx, SI_RDST_HANDLERS + i * 4, handler);
                CALL(0x803E3958u, FN_SIENABLEPOLLINGINTERRUPT, 1);
                result = 1;
                done = 1;
                break;
            }
        }
        if (!done) ctx->ctr = 0;
    }
    int_restore(ctx, level);
    ctx->gpr[3] = result;
    ctx->gpr[30] = s30; ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0x18);
}

/* ======================================================================================================
 * GBA.c
 * ====================================================================================================== */

static const u32 GBA_CTRL  = G_GBA_CTRL;           /* GBAControl __GBA[4], 0x100 bytes each */
static const u32 GBA_PARAM = G_GBA_PARAM;           /* GBASecParam __GBAParam[4], 0x40 bytes each */
enum { GBA_THREADQ = 0x24, GBA_RET = 0x30, GBA_DELAY = 0x34, GBA_PARAMP = 0xF8, GBA_BYTES = 0x100, GBAP_BYTES = 0x40 };
static const u32 G_GBA_RESET = SMALL_DATA_BELOW(0x2BE8);     /* static BOOL __GBAReset */
static const u32 K_GBA_RESET_INFO = G_GBA_RESET_INFO;    /* the library's OSResetFunctionInfo */

/** GBAInit() - for each of the four GBA channels set the poll delay to OSMicrosecondsToTicks(60), clear the result
 * word, initialise its thread queue and point it at its GBASecParam; then __OSInitAlarm, DSPInit, clear __GBAReset and
 * register the library's reset function. r3 = OSRegisterResetFunction's. Original 0x803E4B54 (41 instructions,
 * 0x20-byte frame, r27-r31 saved with stmw). */
void port_GBAInit(CPUState* ctx)
{
    const u32 lr0 = ctx->lr;
    u32 save[5];
    for (u32 r = 27; r <= 31; r++) save[r - 27] = ctx->gpr[r];
    /* prologue: 0x20-byte frame, r27-r31 saved (stmw) */
    const u32 sp = port_frame_enter(ctx, 0x20);
    for (u32 r = 27; r <= 31; r++) write_u32(ctx, sp + STK20_GBA_SAVE + 4 * (r - 27), save[r - 27]);

    /* OSMicrosecondsToTicks(60) = (60 * (timer_clock / 125000)) / 8 */
    const u32 timer_clock = read_u32(ctx, K_OS_BUS_CLOCK) >> 2;
    const u32 per_125000 = (u32)(((u64)0x431BDE83u * timer_clock) >> 32) >> 15;
    const u32 delay = (per_125000 * 0x3Cu) >> 3;
    ctx->gpr[30] = delay;
    ctx->gpr[31] = 0;
    /* set up each of the four GBA channels */
    for (u32 i = 0; i < 4; i++) {
        const u32 gba = GBA_CTRL + i * GBA_BYTES;
        ctx->gpr[27] = i;
        ctx->gpr[29] = gba;
        ctx->gpr[28] = GBA_PARAM + i * GBAP_BYTES;
        write_u32(ctx, gba + GBA_DELAY, delay);
        write_u32(ctx, gba + GBA_RET, 0);
        CALL(0x803E4BB0u, FN_OSINITTHREADQUEUE, gba + GBA_THREADQ);
        write_u32(ctx, gba + GBA_PARAMP, GBA_PARAM + i * GBAP_BYTES);
    }
    ctx->gpr[27] = 4;
    ctx->gpr[29] = GBA_CTRL + 4 * GBA_BYTES;
    ctx->gpr[28] = GBA_PARAM + 4 * GBAP_BYTES;
    CALL(0x803E4BCCu, FN_OSINITALARM, ctx->gpr[3]);   /* take no arguments */
    CALL(0x803E4BD0u, FN_DSPINIT, ctx->gpr[3]);
    /* not resetting; hook into the OS reset chain */
    write_u32(ctx, G_GBA_RESET, 0);
    CALL(0x803E4BE4u, FN_OSREGISTERRESETFUNCTION, K_GBA_RESET_INFO);   /* its r3 is ours */
    for (u32 r = 27; r <= 31; r++) ctx->gpr[r] = save[r - 27];
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0x20);
}
