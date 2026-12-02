/* rp2e - region-dependent vendor functions (PAL disc code), 2026-11-23.
 *
 * These seven functions differ between the PAL, USA and Japan discs, so the release builder cannot rebuild them from
 * the player's disc: they are readable ports of the PAL code (recompiled chunks in DolRecomp/pso_output/generated).
 *
 *   0x8033F444 TRK ValidMemory32 (MetroTRK memory-map check, recursive)
 *   0x803A25F8 mcFs_Init          (memory-card filesystem library "mcFsGc Ver 1.20.00")
 *   0x803A26C4 Ave_DetectModule   (selects the product code "G9AJ" / "G9AE" / "G9AP")
 *   0x803A3058 ntInf_Init         (network-settings library "ntInf Ver 1.30.02")
 *   0x803A3148 ntInf_SetRegion    (provider list + default names + product code for a region byte)
 *   0x803A36CC ntInf_ResetProviderNames
 *   0x803A4700 ntInf_Crc32        (CRC-32 of a buffer)
 *
 * Vendor rules (PORT_BRIEF_SDK.md): mem_read / mem_write, r3 traced on every path, callee-saved registers mirrored
 * while callees run, LR mirrored after every call.
 */
#include "port.h"

static inline u32  rd(CPUState* ctx, u32 a)         { return mem_read32(ctx, a); }
static inline u8   read_u8(CPUState* ctx, u32 a)        { return mem_read8(ctx, a); }
static inline void wr(CPUState* ctx, u32 a, u32 v)  { mem_write32(ctx, a, v); }
static inline void wr8(CPUState* ctx, u32 a, u8 v)  { mem_write8(ctx, a, v); }

enum {
    FN_MEMSET = SDK_memset, FN_STRCPY = SDK_strcpy, FN_OSALLOCFROMHEAP = SDK_OSAllocFromHeap, FN_CARDINIT = SDK_CARDInit,
    FN_VALIDMEMORY32 = 0x8033F444u,
    FN_MCFS_RESET_SLOT = 0x803A2704u,     /* clears one 0x68-byte slot record at 0x805527A0 */
    FN_AVE_BUILDPROVIDERLIST = SDK_Ave_BuildProviderList, FN_NTINF_RESETPROVIDERNAMES = 0x803A36CCu,
    FN_AVE_DETECTMODULE = SDK_Ave_DetectModule,
    FN_NTINF_GETSTATE = 0x803A43E4u,      /* returns ntInf_SetState(4) = the current state */
    FN_NTINF_SETSTATE = 0x803A4408u,      /* state = r3 if r3 < 4; returns the state */
    FN_NTINF_SETMODE = 0x803A4440u,       /* mode = r3 if r3 < 2; returns the mode */
    FN_NTINF_COMMIT = 0x803A445Cu,        /* if state >= 1: store r3, run 0x803A4240 */
    FN_NTINF_WORKSIZE = 0x803A4498u,      /* 0x19D4, doubled for mode 1 */
    FN_CRC32_UPDATE = 0x803A46C0u         /* crc32_update(crc, buf, len) with the table at 0x8049513C */
};

/* ------------------------------------------------------------------------------------------------------------------ */

/* MetroTRK memory map (gTRKMemMap): one entry of 16 bytes - start, end, readable, writeable. */
static const u32 TRK_MEMMAP = G_TRK_MEMMAP;
enum { MAP_START = 0x0, MAP_END = 0x4, MAP_READABLE = 0x8, MAP_WRITEABLE = 0xC };
enum { TRK_OK = 0, TRK_INVALID_ADDRESS = 0x700 };
/* ValidMemory32 stack frame: saved r31 / r30 / r29 */
enum { TRK_STK_R31 = 0x1C, TRK_STK_R30 = 0x18, TRK_STK_R29 = 0x14 };
/* access modes (low byte of the third argument) */
enum { TRK_ACCESS_READ = 0, TRK_ACCESS_WRITE = 1 };

/** ValidMemory32(addr, length, access) -> 0 if [addr, addr+length-1] lies in memory the TRK map allows for `access`
 * (low byte: 0 read, 1 write), else 0x700. Parts below / above the map entry are checked recursively (the upper part
 * from the entry's end address, as the original). Only entry 0 is consulted (the loop index stays 0).
 * Original 0x8033F444 (MetroTRK targimpl ValidMemory32, 75 instructions, 32-byte frame, r29-r31 saved). */
void port_TRK_ValidMemory32(CPUState* ctx)
{
    const u32 lr0 = ctx->lr, s29 = ctx->gpr[29], s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    /* save r29-r31 in the 32-byte frame, take the arguments (address, length, access), end = addr + length - 1 */
    const u32 sp = port_frame_enter(ctx, 0x20);
    wr(ctx, sp + TRK_STK_R31, s31); wr(ctx, sp + TRK_STK_R30, s30); wr(ctx, sp + TRK_STK_R29, s29);
    const u32 addr = ctx->gpr[3], access = ctx->gpr[5];
    const u32 end = ctx->gpr[4] + addr - 1u;
    ctx->gpr[31] = end; ctx->gpr[30] = access;
    u32 result;
    if (end < addr) {
        result = TRK_INVALID_ADDRESS;                       /* range wraps around the address space */
    } else {
        result = TRK_INVALID_ADDRESS;
        const u32 e = TRK_MEMMAP;                           /* entry 0 */
        if (addr <= rd(ctx, e + MAP_END) && end >= rd(ctx, e + MAP_START)) {
            /* range overlaps entry 0: the entry must permit this access, else invalid */
            const u8 mode = (u8)access;
            if ((mode == TRK_ACCESS_READ && rd(ctx, e + MAP_READABLE) == 0) || (mode == TRK_ACCESS_WRITE && rd(ctx, e + MAP_WRITEABLE) == 0)) {
                result = TRK_INVALID_ADDRESS;
            } else {
                ctx->gpr[29] = 0;                           /* entry index * 16 */
                result = TRK_OK;
                const u32 start = rd(ctx, e + MAP_START);
                /* part below the entry: check recursively */
                if (addr < start) {
                    result = guest_call(ctx, FN_VALIDMEMORY32, addr, start - addr, access);
                    ctx->lr = 0x8033F514u;
                }
                if (result == 0) {
                    /* part above the entry: check recursively from the entry's end */
                    const u32 top = rd(ctx, e + MAP_END);
                    if (end > top) {
                        result = guest_call(ctx, FN_VALIDMEMORY32, top, end - top, access);
                        ctx->lr = 0x8033F544u;
                    }
                }
            }
        }
    }
    ctx->gpr[3] = result;
    ctx->gpr[29] = s29; ctx->gpr[30] = s30; ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0x20);
}

/* ------------------------------------------------------------------------------------------------------------------ */

static const u32 MCFS_INITIALIZED = SMALL_DATA_BELOW(0x2FE0),   /* > 0 once initialised */
                 MCFS_VERSION_PTR = SMALL_DATA_BELOW(0x2FCC),   /* -> "mcFsGc Ver 1.20.00 ..." */
                 MCFS_WORK        = SMALL_DATA_BELOW(0x2FC0),   /* caller's work area */
                 MCFS_VAR_48      = SMALL_DATA_BELOW(0x2FD8),
                 MCFS_VAR_4C      = SMALL_DATA_BELOW(0x2FD4);
static const u32 MCFS_VERSION_CONST = CONST_POOL_BELOW(0x1E10); /* sdata2 word holding the version string pointer */
static const u32 MCFS_CHAN_TABLE = G_MCFS_CHAN_TABLE;     /* 2 x 12 bytes: status (-3 = none), 0, 0 */
static const u32 MCFS_BUFFER = G_MCFS_BUFFER;         /* 0x3520-byte state block */
enum { MCFS_STK_SAVED_R25 = 0x14,       /* stmw r25: 7 saved registers, 4 bytes each */
       MCFS_CHAN_STRIDE = 12, MCFS_CHAN_COUNT = 2, MCFS_NO_CARD = -3, MCFS_BUFFER_SIZE = 0x3520,
       MCFS_ERR_INITED = -1, MCFS_ERR_NO_WORK = -2 };

/** mcFs_Init(work) -> 0, -1 if already initialised, -2 if work is NULL. Publishes the version string pointer (always),
 * initialises the card library (CARDInit), marks both channel records "no card" (-3) and clears their slot records,
 * stores the work pointer, clears two state words, sets the initialised flag and zeroes the 0x3520-byte state block.
 * Original 0x803A25F8 (51 instructions, 48-byte frame, stmw r25). */
void port_mcFs_Init(CPUState* ctx)
{
    const u32 lr0 = ctx->lr;
    u32 saved[7];
    for (int i = 0; i < 7; i++) saved[i] = ctx->gpr[25 + i];
    const u32 sp = port_frame_enter(ctx, 0x30);
    for (int i = 0; i < 7; i++) wr(ctx, sp + MCFS_STK_SAVED_R25 + 4u * i, saved[i]);
    /* r25 keeps the work pointer; the version string pointer is published on every call */
    const u32 work = ctx->gpr[3];
    ctx->gpr[25] = work;
    const s32 inited = (s32)rd(ctx, MCFS_INITIALIZED);
    wr(ctx, MCFS_VERSION_PTR, rd(ctx, MCFS_VERSION_CONST));
    u32 result;
    if (inited > 0) {
        result = (u32)MCFS_ERR_INITED;
    } else if (work == 0) {
        result = (u32)MCFS_ERR_NO_WORK;
    } else {
        guest_call(ctx, FN_CARDINIT);
        ctx->lr = 0x803A263Cu;
        ctx->gpr[28] = MCFS_CHAN_TABLE; ctx->gpr[27] = (u32)MCFS_NO_CARD; ctx->gpr[29] = 0; ctx->gpr[30] = 0;
        /* each channel: status = no card, two zero words, then clear its slot record */
        for (u32 chan = 0; chan < MCFS_CHAN_COUNT; chan++) {
            const u32 rec = MCFS_CHAN_TABLE + chan * MCFS_CHAN_STRIDE;
            wr(ctx, rec + 0, (u32)MCFS_NO_CARD);
            wr(ctx, rec + 4, 0);
            wr(ctx, rec + 8, 0);
            ctx->gpr[26] = chan; ctx->gpr[31] = chan * MCFS_CHAN_STRIDE;
            guest_call(ctx, FN_MCFS_RESET_SLOT, chan);
            ctx->lr = 0x803A2670u;
        }
        /* loop-exit register values (2 channels, 24 bytes), then publish the work pointer and flags */
        ctx->gpr[26] = 2; ctx->gpr[31] = 24;
        wr(ctx, MCFS_WORK, work);
        wr(ctx, MCFS_VAR_48, 0);
        wr(ctx, MCFS_VAR_4C, 0);
        wr(ctx, MCFS_INITIALIZED, 1);
        guest_call(ctx, FN_MEMSET, MCFS_BUFFER, 0, MCFS_BUFFER_SIZE);
        ctx->lr = 0x803A26ACu;
        result = 0;
    }
    ctx->gpr[3] = result;
    for (int i = 0; i < 7; i++) ctx->gpr[25 + i] = saved[i];
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0x30);
}

/* ------------------------------------------------------------------------------------------------------------------ */

static const u32 AVE_PRODUCT_CODE_PTR = SMALL_DATA_BELOW(0x6200);   /* -> 4-char product code */
static const u32 CODE_G9AJ = CONST_POOL_BELOW(0x1E0C), CODE_G9AE = CONST_POOL_BELOW(0x1E00), CODE_G9AP = CONST_POOL_BELOW(0x1DF8);

/** Ave_DetectModule(region) - point the product-code pointer at "G9AE" for region 1 (USA), "G9AP" for region 2 (PAL)
 * and "G9AJ" (Japan) for anything else. r3 is left unchanged. Original 0x803A26C4 (16 instructions, leaf). */
void port_Ave_DetectModule(CPUState* ctx)
{
    /* pick the product-code string by region: 1 USA, 2 PAL, else Japan; r0 holds the pointer afterwards */
    const s32 region = (s32)ctx->gpr[3];
    u32 code;
    if (region == 1)      code = CODE_G9AE;
    else if (region == 2) code = CODE_G9AP;
    else                  code = CODE_G9AJ;
    ctx->gpr[0] = code;
    wr(ctx, AVE_PRODUCT_CODE_PTR, code);
}

/* ------------------------------------------------------------------------------------------------------------------ */

static const u32 NTINF_VERSION_PTR = SMALL_DATA_BELOW(0x2F74),   /* -> "ntInf Ver 1.30.02 ..." */
                 NTINF_PARAM_A     = SMALL_DATA_BELOW(0x2FA0),   /* third argument, stored twice */
                 NTINF_PARAM_B     = SMALL_DATA_BELOW(0x2F9C),
                 NTINF_OWNS_WORK   = SMALL_DATA_BELOW(0x2F70),   /* 1 if the work area came from OSAllocFromHeap */
                 NTINF_WORK        = SMALL_DATA_BELOW(0x2F60),   /* work area (provider records etc.) */
                 NTINF_WORK2       = SMALL_DATA_BELOW(0x2F40),   /* second half of the work area (mode 1 only) */
                 NTINF_NAME_BYTE   = SMALL_DATA_BELOW(0x2F98),   /* byte copied into each provider record */
                 OS_CURR_HEAP      = SMALL_DATA_BELOW(0x6448);   /* __OSCurrHeap */
static const u32 NTINF_VERSION_CONST = CONST_POOL_BELOW(0x1DF0);
/* ntInf_Init stack frame: saved r31 / r30 / r29; result codes; mode-1 second half offset */
enum { NTINF_STK_R31 = 0x24, NTINF_STK_R30 = 0x20, NTINF_STK_R29 = 0x1C,
       NTINF_ERR_STATE = -1, NTINF_ERR_MODE = -2, NTINF_ERR_ALLOC = -4, NTINF_WORK2_OFFSET = 0x19D4 };

/** ntInf_Init(mode, work, param) -> 0; -1 if the library state is not 0, -2 if mode != 0, -4 if the allocation fails.
 * Publishes the version string pointer, stores `param` twice, sets state 1 and the mode, takes `work` as the work area
 * or (work == NULL) allocates ntInf_WorkSize(mode) bytes from the current heap, sets the second half pointer for mode 1
 * (unreachable: mode is 0 here) and commits state 2.
 * Original 0x803A3058 (60 instructions, 40-byte frame, r29-r31 saved). */
void port_ntInf_Init(CPUState* ctx)
{
    const u32 lr0 = ctx->lr, s29 = ctx->gpr[29], s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x28);
    wr(ctx, sp + NTINF_STK_R31, s31); wr(ctx, sp + NTINF_STK_R30, s30); wr(ctx, sp + NTINF_STK_R29, s29);
    /* publish the version pointer; the library must still be in state 0 */
    const u32 mode = ctx->gpr[3], work = ctx->gpr[4], param = ctx->gpr[5];
    ctx->gpr[29] = mode; ctx->gpr[30] = work; ctx->gpr[31] = param;
    wr(ctx, NTINF_VERSION_PTR, rd(ctx, NTINF_VERSION_CONST));
    u32 result;
    const u32 state = guest_call(ctx, FN_NTINF_GETSTATE);
    ctx->lr = 0x803A3088u;
    if (state != 0) {
        result = (u32)NTINF_ERR_STATE;                      /* already initialised */
    } else {
        wr(ctx, NTINF_PARAM_A, param);
        wr(ctx, NTINF_PARAM_B, param);
        if (mode != 0) {
            result = (u32)NTINF_ERR_MODE;                   /* only mode 0 is supported */
        } else {
            /* state 1 (initialising), set the mode */
            guest_call(ctx, FN_NTINF_SETSTATE, 1);
            ctx->lr = 0x803A30B8u;
            guest_call(ctx, FN_NTINF_SETMODE, mode);
            ctx->lr = 0x803A30C0u;
            /* work area: allocate from the current heap when the caller gave none */
            wr(ctx, NTINF_OWNS_WORK, 0);
            result = 0;
            if (work == 0) {
                const u32 size = guest_call(ctx, FN_NTINF_WORKSIZE, mode);
                ctx->lr = 0x803A30D8u;
                const u32 p = guest_call(ctx, FN_OSALLOCFROMHEAP, rd(ctx, OS_CURR_HEAP), size);
                ctx->lr = 0x803A30E4u;
                wr(ctx, NTINF_WORK, p);
                if (rd(ctx, NTINF_WORK) == 0) result = (u32)NTINF_ERR_ALLOC;
                else wr(ctx, NTINF_OWNS_WORK, 1);
            } else {
                wr(ctx, NTINF_WORK, work);
            }
            if (result == 0) {
                if (mode == 1) wr(ctx, NTINF_WORK2, rd(ctx, NTINF_WORK) + NTINF_WORK2_OFFSET);
                /* commit state 2 (ready) */
                guest_call(ctx, FN_NTINF_COMMIT, 2);
                ctx->lr = 0x803A3128u;
                result = 0;
            }
        }
    }
    ctx->gpr[3] = result;
    ctx->gpr[29] = s29; ctx->gpr[30] = s30; ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0x28);
}

/* ------------------------------------------------------------------------------------------------------------------ */

/* ntInf_SetRegion stack slot and region byte values */
enum { NTINF_SETREGION_STK_R31 = 0x14, NTINF_REGION_USA_BYTE = 0x80, NTINF_REGION_PAL_LIMIT = 6 };

/** ntInf_SetRegion(region) -> r3 of Ave_DetectModule (its argument). Builds the provider list for `region`, resets the
 * default provider names, then picks the product code from the region byte: 0..5 -> 2 (PAL), 0x80 -> 1 (USA),
 * anything else -> 0 (Japan). Original 0x803A3148 (31 instructions, 24-byte frame, r31 saved). */
void port_ntInf_SetRegion(CPUState* ctx)
{
    const u32 lr0 = ctx->lr, s31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x18);
    wr(ctx, sp + NTINF_SETREGION_STK_R31, s31);
    /* rebuild provider list and default names for the region, then select the product code */
    const u32 region = ctx->gpr[3];
    ctx->gpr[31] = region;
    guest_call(ctx, FN_AVE_BUILDPROVIDERLIST, region);
    ctx->lr = 0x803A3164u;
    guest_call(ctx, FN_NTINF_RESETPROVIDERNAMES);
    ctx->lr = 0x803A3168u;
    const u32 b = region & 0xFFu;
    u32 module;
    if (b == NTINF_REGION_USA_BYTE)       module = 1;
    else if (b < NTINF_REGION_PAL_LIMIT)  module = 2;
    else              module = 0;
    ctx->gpr[0] = b;
    guest_call(ctx, FN_AVE_DETECTMODULE, module);   /* r3 stays `module` */
    ctx->lr = 0x803A31B0u;
    ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0x18);
}

/* ------------------------------------------------------------------------------------------------------------------ */

static const u32 NTINF_DEFAULT_NAMES = G_NTINF_DEFAULT_NAMES;   /* 6 x 32-byte default provider names */
static const u32 NTINF_DEFAULT_HOST = G_NTINF_DEFAULT_HOST;    /* "isao.net..." */
enum { NTINF_NAME_STRIDE = 0x28, NTINF_NAME_OFF = 0x08,       /* name table in the work area */
       NTINF_PROV_STRIDE = 0x210, NTINF_PROV_NAME = 0xF8, NTINF_PROV_BYTE = 0x20A,   /* provider records */
       NTINF_HOST_OFF = 0xE5C,
       NTINF_PROV_COUNT = 6, NTINF_DEFAULT_NAME_STRIDE = 32, NTINF_NAME_SLOT_SIZE = 0x20,
       NTINF_RESET_STK_R31 = 0x14, NTINF_RESET_STK_R30 = 0x10, NTINF_RESET_STK_R29 = 0x0C };

/** ntInf_ResetProviderNames() -> r3 of the last strcpy (its destination). For each of the 6 providers: clear the
 * 32-byte name slot, copy the default name into it and into the provider record, and store the name byte from small
 * data in the record; finally copy the default host string. The work pointer is re-read before every access.
 * Original 0x803A36CC (51 instructions, 24-byte frame, r29-r31 saved). */
void port_ntInf_ResetProviderNames(CPUState* ctx)
{
    const u32 lr0 = ctx->lr, s29 = ctx->gpr[29], s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x18);
    wr(ctx, sp + NTINF_RESET_STK_R31, s31); wr(ctx, sp + NTINF_RESET_STK_R30, s30); wr(ctx, sp + NTINF_RESET_STK_R29, s29);
    for (u32 i = 0; i < NTINF_PROV_COUNT; i++) {
        ctx->gpr[29] = i;
        const u32 slot = i * NTINF_NAME_STRIDE + NTINF_NAME_OFF;
        ctx->gpr[31] = i; ctx->gpr[30] = i * NTINF_NAME_STRIDE;
        /* 1. clear the name slot in the work area */
        guest_call(ctx, FN_MEMSET, rd(ctx, NTINF_WORK) + slot, 0, NTINF_NAME_SLOT_SIZE);
        ctx->lr = 0x803A370Cu;
        /* 2. copy the default name into the slot, then into the provider record */
        const u32 src = NTINF_DEFAULT_NAMES + i * NTINF_DEFAULT_NAME_STRIDE;
        ctx->gpr[30] = src;
        guest_call(ctx, FN_STRCPY, rd(ctx, NTINF_WORK) + slot, src);
        ctx->lr = 0x803A3730u;
        const u32 rec = i * NTINF_PROV_STRIDE;
        ctx->gpr[31] = rec;
        guest_call(ctx, FN_STRCPY, rd(ctx, NTINF_WORK) + rec + NTINF_PROV_NAME, src);
        ctx->lr = 0x803A3748u;
        /* 3. store the name byte from small data in the record */
        const u8 b = read_u8(ctx, NTINF_NAME_BYTE);
        wr8(ctx, rd(ctx, NTINF_WORK) + rec + NTINF_PROV_BYTE, b);
    }
    /* finally the default host string (loop-exit r29 = 6) */
    ctx->gpr[29] = 6;
    guest_call(ctx, FN_STRCPY, rd(ctx, NTINF_WORK) + NTINF_HOST_OFF, NTINF_DEFAULT_HOST);   /* r3 = its result */
    ctx->lr = 0x803A377Cu;
    ctx->gpr[29] = s29; ctx->gpr[30] = s30; ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0x18);
}

/* ------------------------------------------------------------------------------------------------------------------ */

#define CRC32_INIT 0xFFFFFFFFu

/** ntInf_Crc32(buf, len) -> CRC-32 of the buffer: ~crc32_update(0xFFFFFFFF, buf, len).
 * Original 0x803A4700 (14 instructions, 8-byte frame). */
void port_ntInf_Crc32(CPUState* ctx)
{
    const u32 lr0 = ctx->lr;
    port_frame_enter(ctx, 8);
    const u32 buf = ctx->gpr[3], len = ctx->gpr[4];
    /* standard CRC-32: start from all ones, invert the result */
    const u32 crc = guest_call(ctx, FN_CRC32_UPDATE, CRC32_INIT, buf, len);
    ctx->lr = 0x803A4720u;
    ctx->gpr[3] = ~crc;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 8);
}
