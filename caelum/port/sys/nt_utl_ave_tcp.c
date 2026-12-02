/* l7e - logic batch L7 (vendor / SDK code, 2026-11-23): the AVE-TCP settings buffer size, the ntUtl ("SEGA" shared
 * settings block) initialiser and one of its byte setters, the EXI library's EXILock, and the SI library's sampling
 * rate refresh, as readable C.
 *
 * None of these touch a hardware register themselves (SISetSamplingRate, called by 0x803E4ADC, does - it is still
 * called as the original calls it). Interrupt critical sections are mirrored inline with the registers that
 * OSDisableInterrupts / OSRestoreInterrupts leave (they only flip MSR[EE]).
 *
 *   0x803A4498 AveTcp_SettingsSize   0x803E0920 ntUtl_Init         0x803E0EEC ntUtl_SetByte0
 *   0x803E24EC EXILock               0x803E4ADC SIRefreshSamplingRate
 */
#include "port.h"

static const u32 G_NTUTL_READY = SMALL_DATA_BELOW(0x2C40);       /* nonzero once ntUtl_Init has run */
static const u32 G_NTUTL_SHM = SMALL_DATA_BELOW(0x2C38);         /* the shared memory area (0x80003100, from 0x803E05A0) */
static const u32 G_NTUTL_PARAM = SMALL_DATA_BELOW(0x2C34);       /* copy of the sda2 word at r2-0x1CF0 */
static const u32 G_NTUTL_BLOCK = SMALL_DATA_BELOW(0x2C30);       /* block + 0x7820 (option bytes, +0 set by 0x803E0EEC) */
static const u32 G_NTUTL_AREA_6820 = SMALL_DATA_BELOW(0x2C2C);   /* block + 0x6820 */
static const u32 G_NTUTL_HEADER = SMALL_DATA_BELOW(0x2C28);      /* block: +0 "SEGA", +4 flags, +0x1C size word */
static const u32 G_NTUTL_CONNECT = SMALL_DATA_BELOW(0x2C24);     /* block + 0x7020: "Shared Memory Connect Parameter" area */
static const u32 SDA2_NTUTL_PARAM = G_QOPC_R2 - 0x1CF0u;
static const u32 NTUTL_STRINGS = G_NTUTL_STRINGS;       /* ntUtl string table (format at +0x30, messages at +0x1D0..) */
enum { SHM_BLOCK_OFS = 0x110, BLOCK_SIZE = 0x8000, CONNECT_OFS = 0x7020, CONNECT_SIZE = 0x800,
       AREA_6820_OFS = 0x6820, BYTES_OFS = 0x7820 };
enum { HDR_MAGIC = 0x00, HDR_FLAGS = 0x04, HDR_SIZE = 0x1C };
enum { NTUTL_MAGIC = 0x53454741u /* "SEGA" */, FLAGS_INIT = 0x40, FLAG_DIRTY = 0x800, CONNECT_SIZE_WORD = 0x674 };

/* EXIBios.c */
static const u32 ECB = G_EXI_CB;                 /* EXIControl Ecb[3], 0x40 bytes each */
enum { EXI_STATE = 0x0C, EXI_DEV = 0x18, EXI_ITEMS = 0x24, EXI_QUEUE = 0x28 /* {dev, callback} x 3 */,
       EXI_QUEUE_CALLBACK = 0x2C /* callback half of the first queue entry */ };
enum { EXI_STATE_LOCKED = 0x10 };

/* SIBios.c */
/* G_SI_SAMPLING_RATE (guest_data_names.h):  /* static u32 SamplingRate (last SISetSamplingRate argument) */

/* ntUtl string table offsets (NTUTL_STRINGS + x) */
enum { STR_CONNECT_TITLE = 0x30 /* "Shared Memory Connect Parameter" */, STR_MSG0 = 0x1D0, STR_MSG1 = 0x220, STR_MSG2 = 0x25C,
       STR_MSG3 = 0x2E0, STR_MSG4 = 0x324 };
/* ntUtl option setters (each stores its argument into the connect area and sets the dirty flag) */
enum { FN_SET_OPT_13C = 0x803E109Cu, FN_SET_OPT_13D = 0x803E1068u, FN_SET_OPT_1C0 = 0x803E1034u,
       FN_SET_OPT_1C2 = 0x803E1014u, FN_SET_OPT_0F4 = 0x803E0FE0u, FN_SET_OPT_23C = 0x803E0FACu,
       FN_SET_OPT_23D = 0x803E0F78u, FN_SET_OPT_23E = 0x803E0F44u, FN_SET_OPT_360 = 0x803E0F10u };
/* stack slots (offsets from the frame pointer) */
enum { STK_SAVED_R31 = 0xC, STK_R27 = 0x1C, STK_R28 = 0x20, STK_R29 = 0x24, STK_R30 = 0x28, STK_R31 = 0x2C };

enum { FN_MEMSET = SDK_memset, FN_SPRINTF = SDK_sprintf, FN_NTUTL_SHM = 0x803E05A0u,
       FN_NTUTL_SETSTRING = 0x803E0AA4u, FN_SETEXIINTERRUPTMASK = 0x803E10D0u, FN_SISETSAMPLINGRATE = SDK_SISetSamplingRate };

static inline u32 rd(CPUState* ctx, u32 a) { return mem_read32(ctx, a); }
static inline void wr(CPUState* ctx, u32 a, u32 v) { mem_write32(ctx, a, v); }

/* OSDisableInterrupts / OSRestoreInterrupts as the originals (0x8031A420 / 0x8031A448) leave r3 / r4 / r5 */
/* MSR[EE]: external interrupt enable (bit 0x8000) */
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

/* ------------------------------------------------------------------------------------------------------------------ */

/** AveTcp_SettingsSize(mode) -> the size of the AVE-TCP settings buffer: 0x33A8 bytes for mode 1, 0x19D4 otherwise
 * (the network setup allocates it with mode 0). Leaf, no frame. Original 0x803A4498 (6 instructions); name is
 * descriptive. */
void port_AveTcp_SettingsSize(CPUState* ctx)
{
    const u32 size = 0x19D4u;
    ctx->gpr[0] = ctx->gpr[3] == 1 ? size << 1 : size;
    ctx->gpr[3] = ctx->gpr[0];
}

/** ntUtl_Init() - set up the ntUtl settings block (once): remember the shared memory area (0x803E05A0) and the block
 * at +0x110 with its sub-areas; if the block is not yet signed "SEGA", clear it (0x8000 bytes), sign it, clear the
 * 0x800-byte connect area, write its size word and title, store the default options through the nine option setters
 * and clear the block's dirty flag (0x800). Then (also when signed already) store the five default message strings
 * with ntUtl_SetString. Leaves r3 = the sda2 word (already initialised), the block address (block already signed),
 * or the last ntUtl_SetString result. Original 0x803E0920 (97 instructions, 16-byte frame, r31 saved). */
void port_ntUtl_Init(CPUState* ctx)
{
    const u32 lr0 = ctx->lr, s31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    wr(ctx, sp + STK_SAVED_R31, s31);
    ctx->gpr[31] = NTUTL_STRINGS;
    const u32 param = rd(ctx, SDA2_NTUTL_PARAM);
    const u32 ready = rd(ctx, G_NTUTL_READY);
    wr(ctx, G_NTUTL_PARAM, param);
    ctx->gpr[3] = param;
    if (ready == 0) {
        const u32 shm = CALL(0x803E0950u, FN_NTUTL_SHM);
        wr(ctx, G_NTUTL_SHM, shm);
        wr(ctx, G_NTUTL_READY, 1);
        const u32 block = rd(ctx, G_NTUTL_SHM) + SHM_BLOCK_OFS;
        wr(ctx, G_NTUTL_HEADER, block);
        wr(ctx, G_NTUTL_CONNECT, block + CONNECT_OFS);
        wr(ctx, G_NTUTL_AREA_6820, block + AREA_6820_OFS);
        wr(ctx, G_NTUTL_BLOCK, block + BYTES_OFS);
        ctx->gpr[3] = block;
        if (rd(ctx, block + HDR_MAGIC) != NTUTL_MAGIC) {
            CALL(0x803E09A0u, FN_MEMSET, block, 0, BLOCK_SIZE);
            wr(ctx, rd(ctx, G_NTUTL_HEADER) + HDR_MAGIC, NTUTL_MAGIC);
            wr(ctx, rd(ctx, G_NTUTL_HEADER) + HDR_FLAGS, FLAGS_INIT);
            if (rd(ctx, G_NTUTL_READY) != 0) {
                CALL(0x803E09DCu, FN_MEMSET, rd(ctx, G_NTUTL_HEADER) + CONNECT_OFS, 0, CONNECT_SIZE);
                wr(ctx, rd(ctx, G_NTUTL_HEADER) + HDR_SIZE, CONNECT_SIZE_WORD);
                /* "Shared Memory Connect Parameter" (no conversions; cr1eq cleared by the original) */
                CALL(0x803E09FCu, FN_SPRINTF, rd(ctx, G_NTUTL_CONNECT) + 4, NTUTL_STRINGS + STR_CONNECT_TITLE);
                /* default options (each setter stores into the block and sets the dirty flag) */
                CALL(0x803E0A04u, FN_SET_OPT_13C, 0);   /* connect +0x13C byte */
                CALL(0x803E0A0Cu, FN_SET_OPT_13D, 3);   /* connect +0x13D byte */
                CALL(0x803E0A14u, FN_SET_OPT_1C0, 1);   /* connect +0x1C0 half */
                CALL(0x803E0A1Cu, FN_SET_OPT_1C2, 3);   /* connect +0x1C2 half */
                CALL(0x803E0A24u, FN_SET_OPT_0F4, 3);   /* connect +0x0F4 word */
                CALL(0x803E0A2Cu, FN_SET_OPT_23C, 1);   /* connect +0x23C byte */
                CALL(0x803E0A34u, FN_SET_OPT_23D, 1);   /* connect +0x23D byte */
                CALL(0x803E0A3Cu, FN_SET_OPT_23E, 5);   /* connect +0x23E half */
                CALL(0x803E0A44u, FN_SET_OPT_360, 0);   /* connect +0x360 byte */
                const u32 hdr = rd(ctx, G_NTUTL_HEADER);
                wr(ctx, hdr + HDR_FLAGS, rd(ctx, hdr + HDR_FLAGS) & ~(u32)FLAG_DIRTY);
            }
            CALL(0x803E0A60u, FN_NTUTL_SETSTRING, 0, NTUTL_STRINGS + STR_MSG0);
            CALL(0x803E0A6Cu, FN_NTUTL_SETSTRING, 1, NTUTL_STRINGS + STR_MSG1);
            CALL(0x803E0A78u, FN_NTUTL_SETSTRING, 2, NTUTL_STRINGS + STR_MSG2);
            CALL(0x803E0A84u, FN_NTUTL_SETSTRING, 3, NTUTL_STRINGS + STR_MSG3);
            CALL(0x803E0A90u, FN_NTUTL_SETSTRING, 4, NTUTL_STRINGS + STR_MSG4);  /* its r3 is ours */
        }
    }
    ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0x10);
}

/** ntUtl_SetByte0(value) -> 0, or -1 when ntUtl is not initialised: stores the low byte of `value` at the first
 * option byte of the ntUtl block (block + 0x7820). Leaf. Original 0x803E0EEC (9 instructions); name is descriptive. */
void port_ntUtl_SetByte0(CPUState* ctx)
{
    if (rd(ctx, G_NTUTL_READY) == 0) {
        ctx->gpr[3] = (u32)-1;
        return;
    }
    const u32 bytes = rd(ctx, G_NTUTL_BLOCK);
    ctx->gpr[4] = bytes;
    mem_write8(ctx, bytes, (u8)ctx->gpr[3]);
    ctx->gpr[3] = 0;
}

/** EXILock(chan, dev, unlockedCallback) -> TRUE when the channel was free and is now locked for `dev` (the EXI
 * interrupt mask updated), FALSE when it is locked already: then a non-null callback is queued for `dev` (unless
 * `dev` is queued already) to run when the channel unlocks. Original 0x803E24EC (61 instructions, 48-byte frame,
 * r27-r31 saved). */
void port_EXILock(CPUState* ctx)
{
    const u32 lr0 = ctx->lr;
    const u32 s27 = ctx->gpr[27], s28 = ctx->gpr[28], s29 = ctx->gpr[29], s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    const u32 chan = ctx->gpr[3], dev = ctx->gpr[4], callback = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x30);
    wr(ctx, sp + STK_R27, s27); wr(ctx, sp + STK_R28, s28); wr(ctx, sp + STK_R29, s29);
    wr(ctx, sp + STK_R30, s30); wr(ctx, sp + STK_R31, s31);
    const u32 exi = ECB + (chan << 6);
    ctx->gpr[27] = chan; ctx->gpr[31] = dev; ctx->gpr[28] = callback; ctx->gpr[30] = exi;
    const u32 level = int_disable(ctx);
    ctx->lr = 0x803E251Cu;
    ctx->gpr[29] = level;
    u32 ret;
    if (rd(ctx, exi + EXI_STATE) & EXI_STATE_LOCKED) {
        bool queued = false;
        if (callback != 0) {
            const u32 n = rd(ctx, exi + EXI_ITEMS);
            ctx->ctr = n;
            if ((s32)n > 0) {
                u32 item = exi;
                for (;;) {
                    if (rd(ctx, item + EXI_QUEUE) == dev) { queued = true; break; }
                    item += 8;
                    if (--ctx->ctr == 0) break;
                }
            }
            if (!queued) {
                wr(ctx, exi + (n << 3) + EXI_QUEUE_CALLBACK, callback);
                wr(ctx, exi + (rd(ctx, exi + EXI_ITEMS) << 3) + EXI_QUEUE, dev);
                wr(ctx, exi + EXI_ITEMS, rd(ctx, exi + EXI_ITEMS) + 1);
            }
        }
        int_restore(ctx, level);
        ctx->lr = queued ? 0x803E255Cu : 0x803E259Cu;
        ret = 0;
    } else {
        wr(ctx, exi + EXI_STATE, rd(ctx, exi + EXI_STATE) | EXI_STATE_LOCKED);
        wr(ctx, exi + EXI_DEV, dev);
        CALL(0x803E25C0u, FN_SETEXIINTERRUPTMASK, chan, exi);
        int_restore(ctx, level);
        ctx->lr = 0x803E25C8u;
        ret = 1;
    }
    ctx->gpr[3] = ret;
    ctx->gpr[27] = s27; ctx->gpr[28] = s28; ctx->gpr[29] = s29; ctx->gpr[30] = s30; ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0x30);
}

/** SIRefreshSamplingRate() - re-apply the last SI sampling rate: SISetSamplingRate(SamplingRate) (that callee writes
 * the SI poll / VI registers). Leaves its r3. Original 0x803E4ADC (9 instructions, 8-byte frame); name is
 * descriptive (the SDK's SIRefreshSamplingRate). */
void port_SIRefreshSamplingRate(CPUState* ctx)
{
    const u32 lr0 = ctx->lr;
    port_frame_enter(ctx, 8);
    CALL(0x803E4AF0u, FN_SISETSAMPLINGRATE, rd(ctx, G_SI_SAMPLING_RATE));
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 8);
}
