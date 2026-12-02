/* l7d - logic batch 7, part d (2026-11-23): ASK IME library (Japanese text input) as readable C.
 *
 *   0x80395A30  dispatch an IME command block through the command table
 *   0x803976CC  ASK_Init: open the dictionary file, check its header, read its sizes
 *   0x80397AE8 / 0x80397B30 / 0x80397B7C  dictionary file close / open / set path
 *   0x8039A2A4 / 0x8039A310  reset a range of input contexts / initialise all 80 contexts
 *   0x8039C404  build the node pool's free list
 *   0x8039D704 / 0x8039E1B4  small state helpers
 *   0x8039FD04  open the dictionary and start the IME (result code)
 *   0x8039FDC4  IME boot: clear state and run the two start-up commands
 *   0x8039FE1C  dictionary file seek
 *   0x8039FED8  ASKDIC_DmaTimeout: read from the dictionary (in ARAM) through an ARQ DMA with a timeout
 *
 * Vendor code (PORT_BRIEF_SDK.md): guest memory goes through mem_readN / mem_writeN; r3 is left as the original
 * leaves it on every path; functions with a frame mirror its saved words, LR and the callee-saved registers they hold
 * across calls.  Several of these run once at boot (0x8039FDC4, 0x8039A310, 0x8039C404, ASK_Init and its helpers).
 */
#include "port.h"

static inline u32 read_u8(CPUState* c, u32 a) { return mem_read8(c, a); }
static inline u32 read_u32(CPUState* c, u32 a) { return mem_read32(c, a); }
static inline void write_u8(CPUState* c, u32 a, u32 v) { mem_write8(c, a, (u8)v); }
static inline void write_u32(CPUState* c, u32 a, u32 v) { mem_write32(c, a, v); }

/* Stack slots of the saved callee-saved registers (offsets from the new sp), shared by the functions below that
 * save r27..r31: slot of rN is STK_SAVED_R31 - 4 * (31 - N). */
enum { STK_SAVED_R27 = 0x1C, STK_SAVED_R29 = 0x1C, STK_SAVED_R30 = 0x20, STK_SAVED_R31 = 0x24 };

/* ---- dictionary file state (small data) ---- */
static const u32 G_DIC_HANDLE    = SMALL_DATA_BELOW(0x301C);   /* open dictionary file handle, -1 = closed */
static const u32 G_DIC_OPEN_ARG  = SMALL_DATA_BELOW(0x3028);   /* second argument of the open call (0x8000 = special result) */
static const u32 G_DIC_REMAIN    = SMALL_DATA_BELOW(0x300C);   /* bytes left from the read position to the end */
static const u32 G_DIC_POS       = SMALL_DATA_BELOW(0x3008);   /* read position (G_DIC_REMAIN + 4) */
static const u32 G_DIC_SIZE      = SMALL_DATA_BELOW(0x3010);   /* file size */
static const u32 G_DIC_PRIO      = SMALL_DATA_BELOW(0x3000);   /* ARQ priority */
static const u32 G_DIC_OWNER     = SMALL_DATA_BELOW(0x2FFC);   /* ARQ owner id */
static const u32 G_DIC_BUSY      = SMALL_DATA_BELOW(0x2FF8);   /* 1 while a DMA is pending; the ARQ callback clears it */
static const u32 G_DIC_ARAM_BASE = SMALL_DATA_BELOW(0x2FF4);   /* ARAM address of the dictionary file */
static const u32 G_DIC_TIMEOUT   = SMALL_DATA_BELOW(0x3004);   /* DMA timeout in ticks */

static const u32 K_DIC_PATH      = G_DIC_PATH;       /* the dictionary file path buffer */
static const u32 K_DIC_HEADER    = G_DIC_HEADER;       /* = K_DIC_PATH + 0x3CBC: the 0x400-byte header read by ASK_Init */
static const u32 K_DIC_MAGIC     = G_DIC_MAGIC;       /* the header's expected magic string */

/* the dictionary file calls (stubs on this build: open returns 1, close returns 0) */
static const u32 FN_DIC_OPEN     = 0x803A0000u;
static const u32 FN_DIC_CLOSE    = 0x8039FFF8u;
static const u32 FN_DIC_SEEK     = 0x8039FE1Cu;
static const u32 FN_DIC_READ     = SDK_ASKDIC_DmaTimeout;

/* ======================================================================================================
 * command dispatch
 * ====================================================================================================== */

static const u32 K_IME_CMD_TABLE = G_IME_CMD_TABLE;   /* function pointers; command n (1..63) uses entry n - 1 */
enum { IME_CMD_COUNT = 0x3F };

/** Ime_Dispatch(block) - block word 0 is a command number n: 1..63 calls command_table[n - 1](block + 4,
 * &command_table[n]) and returns its result; anything else returns -1.  Original 0x80395A30 (22 instr, 8-byte frame). */
void port_AskIme_Dispatch(CPUState* ctx)
{
    const u32 lr0 = ctx->lr;
    const u32 block = ctx->gpr[3];
    port_frame_enter(ctx, 8);
    const u32 n = read_u32(ctx, block);
    /* command numbers outside 1..63 are rejected with -1 */
    if ((s32)n <= 0 || n > IME_CMD_COUNT) {
        ctx->gpr[0] = n;
        ctx->gpr[3] = 0xFFFFFFFFu;
    } else {
        /* entry n - 1 of the table is the command's handler; the handler also gets the address of the next entry */
        const u32 slot = K_IME_CMD_TABLE + (n << 2);
        const u32 fn = read_u32(ctx, slot - 4);
        ctx->gpr[0] = n << 2;
        ctx->gpr[12] = fn;
        guest_call(ctx, fn, block + 4, slot);        /* blrl: an indirect call */
        ctx->lr = 0x80395A78u;
    }
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 8);
}

/* ======================================================================================================
 * dictionary file
 * ====================================================================================================== */

static const u32 FN_STRLEN  = SDK_strlen;
static const u32 FN_STRNCMP = SDK_strncmp;
static const u32 FN_STRCPY  = SDK_strcpy;

/* the dictionary sizes ASK_Init reads from the header (little-endian u16s) */
static const u32 G_ASK_HDR_2E   = SMALL_DATA_BELOW(0x30C0);
static const u32 G_ASK_HDR_30_A = SMALL_DATA_BELOW(0x30AC);
static const u32 G_ASK_HDR_30_B = SMALL_DATA_BELOW(0x30D0);
static const u32 G_ASK_HDR_34_A = SMALL_DATA_BELOW(0x3024);
static const u32 G_ASK_HDR_34_B = SMALL_DATA_BELOW(0x30CC);
static const u32 G_ASK_ZERO_A   = SMALL_DATA_BELOW(0x30C4);
static const u32 G_ASK_ZERO_B   = SMALL_DATA_BELOW(0x3100);

/* header layout: u16 fields stored little-endian, one byte at a time */
enum { DIC_HEADER_SIZE = 0x400, DIC_HDR_SIZE_2E = 0x2E, DIC_HDR_SIZE_30 = 0x30, DIC_HDR_SIZE_34 = 0x34 };

/** ASK_Init() -> 0 or -1.  Rewinds the dictionary file (seek 0, SET); if that fails, opens it (K_DIC_PATH) and seeks
 * again.  Reads the 0x400-byte header to K_DIC_HEADER, checks it starts with the magic string, then stores the header's
 * little-endian u16s at +0x2E, +0x30 (twice) and +0x34 (twice) and clears two words.  Original 0x803976CC (88 instr,
 * 0x28-byte frame, r30/r31 saved). */
void port_ASK_Init(CPUState* ctx)
{
    const u32 lr0 = ctx->lr, s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x28);
    write_u32(ctx, sp + STK_SAVED_R31, s31);
    write_u32(ctx, sp + STK_SAVED_R30, s30);
    ctx->gpr[30] = K_DIC_PATH;

    int failed = 0;
    /* step 1: rewind the file; when that fails, open it by path and rewind again */
    u32 r = guest_call(ctx, FN_DIC_SEEK, read_u32(ctx, G_DIC_HANDLE), 0, 0);
    ctx->lr = SDK_ASK_Init + 0x2C;
    if (r == 0xFFFFFFFFu) {
        r = guest_call(ctx, FN_DIC_OPEN, K_DIC_PATH, read_u32(ctx, G_DIC_OPEN_ARG));
        ctx->lr = SDK_ASK_Init + 0x40;
        if (r == 0xFFFFFFFFu) {
            write_u32(ctx, G_DIC_HANDLE, 0xFFFFFFFFu);
            failed = 1;
        } else {
            write_u32(ctx, G_DIC_HANDLE, r);
            r = guest_call(ctx, FN_DIC_SEEK, read_u32(ctx, G_DIC_HANDLE), 0, 0);
            ctx->lr = SDK_ASK_Init + 0x7C;
            if (r == 0xFFFFFFFFu) failed = 1;
        }
    }

    /* step 2: read the header and check that it starts with the magic string */
    if (!failed) {
        r = guest_call(ctx, FN_DIC_READ, read_u32(ctx, G_DIC_HANDLE), K_DIC_HEADER, DIC_HEADER_SIZE);
        ctx->lr = SDK_ASK_Init + 0xB0;
        if (r != DIC_HEADER_SIZE) {
            failed = 1;
        } else {
            ctx->gpr[31] = K_DIC_MAGIC;
            ctx->gpr[30] = K_DIC_HEADER;
            const u32 len = guest_call(ctx, FN_STRLEN, K_DIC_MAGIC);
            ctx->lr = SDK_ASK_Init + 0xD4;
            r = guest_call(ctx, FN_STRNCMP, K_DIC_HEADER, K_DIC_MAGIC, len);
            ctx->lr = SDK_ASK_Init + 0xE4;
            if (r != 0) failed = 1;
        }
    }

    /* step 3: on success publish the header's size fields to small-data globals */
    if (failed) {
        ctx->gpr[3] = 0xFFFFFFFFu;
    } else {
        const u32 h = K_DIC_HEADER;
        write_u32(ctx, G_ASK_ZERO_A, 0);
        write_u32(ctx, G_ASK_HDR_2E, read_u8(ctx, h + DIC_HDR_SIZE_2E) + (read_u8(ctx, h + DIC_HDR_SIZE_2E + 1) << 8));
        const u32 v30 = read_u8(ctx, h + DIC_HDR_SIZE_30) + (read_u8(ctx, h + DIC_HDR_SIZE_30 + 1) << 8);
        write_u32(ctx, G_ASK_HDR_30_A, v30);
        write_u32(ctx, G_ASK_HDR_30_B, v30);
        const u32 v34 = read_u8(ctx, h + DIC_HDR_SIZE_34) + (read_u8(ctx, h + DIC_HDR_SIZE_34 + 1) << 8);
        write_u32(ctx, G_ASK_ZERO_B, 0);
        write_u32(ctx, G_ASK_HDR_34_A, v34);
        write_u32(ctx, G_ASK_HDR_34_B, v34);
        ctx->gpr[4] = read_u8(ctx, h + DIC_HDR_SIZE_34);
        ctx->gpr[5] = 0;
        ctx->gpr[3] = 0;
    }

    ctx->gpr[30] = s30; ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0x28);
}

/** Dic_Close() -> 0, or -1 when the close call fails; the handle becomes -1 either way.
 * Original 0x80397AE8 (18 instr, 8-byte frame). */
void port_AskDic_Close_80397AE8(CPUState* ctx)
{
    const u32 lr0 = ctx->lr;
    port_frame_enter(ctx, 8);
    const u32 r = guest_call(ctx, FN_DIC_CLOSE, read_u32(ctx, G_DIC_HANDLE));
    ctx->lr = 0x80397AFCu;
    write_u32(ctx, G_DIC_HANDLE, 0xFFFFFFFFu);
    ctx->gpr[3] = r == 0xFFFFFFFFu ? 0xFFFFFFFFu : 0;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 8);
}

/** Dic_Open() -> 0 (handle stored) or -1 (handle = -1).  Opens K_DIC_PATH with the stored open argument.
 * Original 0x80397B30 (19 instr, 8-byte frame). */
void port_AskDic_Open_80397B30(CPUState* ctx)
{
    const u32 lr0 = ctx->lr;
    port_frame_enter(ctx, 8);
    const u32 r = guest_call(ctx, FN_DIC_OPEN, K_DIC_PATH, read_u32(ctx, G_DIC_OPEN_ARG));
    ctx->lr = 0x80397B4Cu;
    if (r == 0xFFFFFFFFu) {
        write_u32(ctx, G_DIC_HANDLE, 0xFFFFFFFFu);
        ctx->gpr[3] = 0xFFFFFFFFu;
    } else {
        write_u32(ctx, G_DIC_HANDLE, r);
        ctx->gpr[3] = 0;
    }
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 8);
}

/** Dic_SetPath(path) -> strcpy(K_DIC_PATH, path).  Original 0x80397B7C (11 instr, 8-byte frame). */
void port_AskDic_SetPath(CPUState* ctx)
{
    const u32 lr0 = ctx->lr;
    const u32 path = ctx->gpr[3];
    port_frame_enter(ctx, 8);
    ctx->gpr[3] = guest_call(ctx, FN_STRCPY, K_DIC_PATH, path);
    ctx->lr = 0x80397B98u;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 8);
}

/* ======================================================================================================
 * input contexts
 * ====================================================================================================== */

static const u32 K_IME_CONTEXTS = G_IME_CONTEXTS;   /* 80 input contexts of 0x1C bytes */
enum { IC_SIZE = 0x1C, IC_COUNT = 80 };
/* fields of one input context */
enum {
    IC_STATE = 0x00,    /* state word, -1 = idle */
    IC_WORD_04 = 0x04, IC_WORD_08 = 0x08, IC_WORD_0C = 0x0C, IC_WORD_10 = 0x10,
    IC_BYTE_14 = 0x14, IC_BYTE_15 = 0x15, IC_BYTE_16 = 0x16,
    IC_BYTE_17 = 0x17, IC_BYTE_18 = 0x18, IC_BYTE_19 = 0x19   /* idle value 0xFF */
};
static const u32 FN_IME_RESET_CONTEXT = 0x8039A1F4u;

/** Ime_ResetContexts(first, end, keep) - Ime_ResetContext(&contexts[i], keep) for i = first .. end - 1 (an unsigned
 * address compare).  r3 is left as the last call's result, or the table base when no context was reset.
 * Original 0x8039A2A4 (27 instr, 0x28-byte frame, r29-r31 saved). */
void port_AskIme_ResetContexts(CPUState* ctx)
{
    const u32 lr0 = ctx->lr, s29 = ctx->gpr[29], s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    const u32 first = ctx->gpr[3], last = ctx->gpr[4], keep = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x28);
    write_u32(ctx, sp + STK_SAVED_R31, s31);
    write_u32(ctx, sp + STK_SAVED_R30, s30);
    write_u32(ctx, sp + STK_SAVED_R29, s29);

    /* reset each context in [first, last) through the per-context reset function */
    u32 ic = K_IME_CONTEXTS + first * IC_SIZE;
    const u32 end = K_IME_CONTEXTS + last * IC_SIZE;
    u32 r3 = K_IME_CONTEXTS;
    ctx->gpr[29] = keep; ctx->gpr[30] = end;
    while (ic < end) {
        ctx->gpr[31] = ic;
        r3 = guest_call(ctx, FN_IME_RESET_CONTEXT, ic, keep);
        ctx->lr = 0x8039A2E8u;
        ic += IC_SIZE;
    }

    ctx->gpr[3] = r3;
    ctx->gpr[29] = s29; ctx->gpr[30] = s30; ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0x28);
}

/** Ime_InitContexts() - set all 80 input contexts to idle: state word -1, words +4..+0x10 zero, bytes +0x14..+0x16
 * zero, bytes +0x17..+0x19 0xFF (bytes +0x1A/+0x1B untouched).  Returns 0 (the remainder count of the unrolled loop);
 * ctr ends at 0.  Original 0x8039A310 (122 instr, leaf). */
void port_AskIme_InitContexts(CPUState* ctx)
{
    /* idle every context: state -1, counters zero, the three id bytes 0xFF */
    u32 ic = K_IME_CONTEXTS;
    for (u32 i = 0; i < IC_COUNT; i++, ic += IC_SIZE) {
        write_u32(ctx, ic + IC_STATE, 0xFFFFFFFFu);
        write_u32(ctx, ic + IC_WORD_04, 0);
        write_u32(ctx, ic + IC_WORD_08, 0);
        write_u32(ctx, ic + IC_WORD_0C, 0);
        write_u32(ctx, ic + IC_WORD_10, 0);
        write_u8(ctx, ic + IC_BYTE_14, 0);
        write_u8(ctx, ic + IC_BYTE_15, 0);
        write_u8(ctx, ic + IC_BYTE_16, 0);
        write_u8(ctx, ic + IC_BYTE_17, 0xFF);
        write_u8(ctx, ic + IC_BYTE_18, 0xFF);
        write_u8(ctx, ic + IC_BYTE_19, 0xFF);
    }
    /* leave the registers as the original's unrolled (8 per pass) loop does */
    ctx->gpr[0] = IC_COUNT >> 3;
    ctx->gpr[4] = 0;
    ctx->gpr[5] = 0xFFFFFFFFu;
    ctx->gpr[6] = ic;
    ctx->ctr = 0;
    ctx->gpr[3] = IC_COUNT & 7;
}

/* ======================================================================================================
 * node pool
 * ====================================================================================================== */

static const u32 K_IME_NODE_POOL   = G_IME_NODE_POOL;   /* 2000 nodes of 0x14 bytes, linked through word 0 */
static const u32 G_IME_FREE_HEAD   = SMALL_DATA_BELOW(0x3070);
static const u32 G_IME_FREE_COUNT  = SMALL_DATA_BELOW(0x3074);
static const u32 G_IME_POOL_DIRTY  = SMALL_DATA_BELOW(0x3078);   /* nonzero: the pool must be rebuilt */
enum { NODE_SIZE = 0x14, NODE_COUNT = 2000 };

/** Ime_InitNodePool() - unless the pool is clean (dirty flag 0 and all 2000 nodes free), link all nodes into the
 * free list in address order (last link 0), set the free count to 2000 and clear the dirty flag.  r3 is 0 after a
 * rebuild, the pool address when nothing was done.  Original 0x8039C404 (52 instr, leaf). */
void port_AskIme_InitNodePool(CPUState* ctx)
{
    ctx->gpr[3] = K_IME_NODE_POOL;
    /* already clean: nothing to rebuild */
    if (read_u32(ctx, G_IME_POOL_DIRTY) == 0 && read_u32(ctx, G_IME_FREE_COUNT) == NODE_COUNT) {
        ctx->gpr[0] = NODE_COUNT;
        return;
    }
    /* rebuild: node i's word 0 points at node i + 1 */
    write_u32(ctx, G_IME_FREE_HEAD, K_IME_NODE_POOL);
    u32 node = K_IME_NODE_POOL;
    for (u32 i = 0; i < NODE_COUNT - 1; i++, node += NODE_SIZE)
        write_u32(ctx, node, node + NODE_SIZE);
    write_u32(ctx, node, 0);
    write_u32(ctx, G_IME_FREE_COUNT, NODE_COUNT);
    write_u32(ctx, G_IME_POOL_DIRTY, 0);
    ctx->gpr[4] = K_IME_NODE_POOL + (NODE_COUNT - 1) * NODE_SIZE;
    ctx->gpr[5] = node;
    ctx->gpr[0] = NODE_COUNT;
    ctx->ctr = 0;
    ctx->gpr[3] = 0;
}

/* ======================================================================================================
 * small helpers
 * ====================================================================================================== */

/* G_IME_FLAG_B58 (0x8053DB58, a byte flag) comes from generated/guest_data_names.h */
static const u32 G_IME_WORD_3020 = SMALL_DATA_BELOW(0x3020);

/** Ime_ClearFlag() - byte 0x8053DB58 = 0; r3 is left as 0x80540000.  Original 0x8039D704 (4 instr). */
void port_AskIme_ClearFlag(CPUState* ctx)
{
    ctx->gpr[3] = 0x80540000u;
    ctx->gpr[0] = 0;
    write_u8(ctx, G_IME_FLAG_B58, 0);
}

/** Ime_GetWord3020() -> the word at 0x8057EF00.  Original 0x8039E1B4 (2 instr). */
void port_AskIme_GetWord3020(CPUState* ctx)
{
    ctx->gpr[3] = read_u32(ctx, G_IME_WORD_3020);
}

/* ======================================================================================================
 * start-up
 * ====================================================================================================== */

static const u32 FN_ASK_INIT    = SDK_ASK_Init;
static const u32 FN_ASK_INIT2   = 0x803974A4u;
static const u32 FN_ASK_INIT3   = 0x8039782Cu;
static const u32 FN_ASK_INIT4   = 0x80398BD0u;
static const u32 FN_DIC_SETPATH = 0x80397B7Cu;
static const u32 FN_DIC_OPENF   = 0x80397B30u;
static const u32 FN_DIC_CLOSEF  = 0x80397AE8u;

/** Ime_Start(path) -> 3 on success, -6 when the open argument is 0x8000, else an error: -4 already open, -1 empty
 * path, -7 / -8 open failed, -2 ASK_Init or 0x803974A4 failed (the file is closed again).  Copies the path, opens
 * the dictionary, runs ASK_Init, 0x803974A4, 0x8039782C and 0x80398BD0 (the later calls take the registers as the
 * previous call left them).  Original 0x8039FD04 (48 instr, 8-byte frame). */
void port_AskIme_Start(CPUState* ctx)
{
    const u32 lr0 = ctx->lr;
    const u32 path = ctx->gpr[3];
    port_frame_enter(ctx, 8);
    u32 r;
    /* refuse when a dictionary is already open or the path is empty */
    if (read_u32(ctx, G_DIC_HANDLE) != 0xFFFFFFFFu) {
        r = (u32)-4;
    } else if ((s8)read_u8(ctx, path) == 0) {
        r = (u32)-1;
    } else {
        guest_call(ctx, FN_DIC_SETPATH, path);
        ctx->lr = 0x8039FD3Cu;
        r = guest_call(ctx, FN_DIC_OPENF);
        ctx->lr = 0x8039FD40u;
        if (r != 0) {
            r = r == 0xFFFFFFFFu ? (u32)-7 : (u32)-8;
        } else {
            r = guest_call(ctx, FN_ASK_INIT);
            ctx->lr = 0x8039FD64u;
            if (r == 0xFFFFFFFFu) {
                guest_call(ctx, FN_DIC_CLOSEF);
                ctx->lr = 0x8039FD70u;
                r = (u32)-2;
            } else {
                r = guest_call(ctx, FN_ASK_INIT2);
                ctx->lr = 0x8039FD7Cu;
                if (r == 0xFFFFFFFFu) {
                    guest_call(ctx, FN_DIC_CLOSEF);
                    ctx->lr = 0x8039FD88u;
                    r = (u32)-2;
                } else {
                    guest_call(ctx, FN_ASK_INIT3);
                    ctx->lr = 0x8039FD94u;
                    guest_call(ctx, FN_ASK_INIT4);
                    ctx->lr = 0x8039FD98u;
                    r = read_u32(ctx, G_DIC_OPEN_ARG) == 0x8000 ? (u32)-6 : 3;
                }
            }
        }
    }
    ctx->gpr[3] = r;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 8);
}

static const u32 FN_IME_CMD2 = 0x80395C28u;   /* Ime_Dispatch of command 0x20 with two arguments */
static const u32 FN_IME_CMD0 = 0x80395C5Cu;   /* Ime_Dispatch of command 0x1C */

/** Ime_Boot() -> 0, or -1 when the start-up command returns a positive value (a negative one is returned as is).
 * Clears three state words and sets one to 1, then runs command 0x20 with the two r2 constants at 0x80585520 /
 * 0x80585528; when that returns 0, also runs command 0x1C.  Original 0x8039FDC4 (22 instr, 8-byte frame). */
void port_AskIme_Boot(CPUState* ctx)
{
    const u32 lr0 = ctx->lr;
    port_frame_enter(ctx, 8);
    /* reset the state words, then run the two start-up commands */
    write_u32(ctx, G_IME_OPENED, 0);
    write_u32(ctx, G_IME_READY, 1);
    write_u32(ctx, SMALL_DATA_BELOW(0x3018), 0);
    write_u32(ctx, SMALL_DATA_BELOW(0x3014), 0);
    ctx->gpr[0] = 1;
    u32 r = guest_call(ctx, FN_IME_CMD2, G_STR_DUMMY, G_U32_00000000_5528, 0);
    ctx->lr = 0x8039FDF4u;
    if (r == 0) {
        r = guest_call(ctx, FN_IME_CMD0);
        ctx->lr = 0x8039FE00u;
    }
    if ((s32)r > 0) r = 0xFFFFFFFFu;
    ctx->gpr[3] = r;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 8);
}

/* ======================================================================================================
 * dictionary read
 * ====================================================================================================== */

/** Dic_Seek(handle, offset, whence) -> the new position, or -1.  whence 0: pos = offset (offset < 0 fails),
 * remaining = size - offset.  1: remaining -= offset (fails when the result is negative or above the size), pos +=
 * offset.  2: offset must be <= 0; remaining = -offset, pos = size + offset - 1.  Any other whence only returns the
 * position.  The handle is not used.  Original 0x8039FE1C (47 instr, leaf). */
void port_AskDic_Seek(CPUState* ctx)
{
    const s32 off = (s32)ctx->gpr[4], whence = (s32)ctx->gpr[5];
    /* SEEK_SET */
    if (whence == 0) {
        if (off < 0) { ctx->gpr[3] = 0xFFFFFFFFu; return; }
        write_u32(ctx, G_DIC_REMAIN, read_u32(ctx, G_DIC_SIZE) - (u32)off);
        write_u32(ctx, G_DIC_POS, (u32)off);
    } else if (whence == 1) {   /* SEEK_CUR */
        const u32 rem = read_u32(ctx, G_DIC_REMAIN) - (u32)off;
        if ((s32)rem < 0 || rem > read_u32(ctx, G_DIC_SIZE)) { ctx->gpr[3] = 0xFFFFFFFFu; return; }
        write_u32(ctx, G_DIC_REMAIN, rem);
        write_u32(ctx, G_DIC_POS, read_u32(ctx, G_DIC_POS) + (u32)off);
    } else if (whence == 2) {   /* SEEK_END */
        if (off > 0) { ctx->gpr[3] = 0xFFFFFFFFu; return; }
        const u32 size = read_u32(ctx, G_DIC_SIZE);
        write_u32(ctx, G_DIC_REMAIN, (u32)-off);
        write_u32(ctx, G_DIC_POS, size + (u32)off - 1);
    }
    ctx->gpr[3] = read_u32(ctx, G_DIC_POS);
}

static const u32 K_DIC_DMA_AREA   = G_DIC_DMA_AREA;   /* +0x40: 0x2000-byte bounce buffer, +0x2040: the ARQ request */
enum { DMA_BUF_OFFSET = 0x40, DMA_BUF_SIZE = 0x2000, DMA_REQ_OFFSET = 0x2040 };
static const u32 K_DIC_ARQ_DONE   = 0x803A0008u;   /* ARQ callback: clears G_DIC_BUSY for our owner */
static const u32 K_DIC_TIMEOUT_MSG = G_DIC_TIMEOUT_MSG;  /* OSReport format of the timeout message */
static const u32 FN_DC_INVALIDATE = SDK_DCInvalidateRange;
static const u32 FN_ARQ_POST      = SDK_ARQPostRequest;   /* ARQPostRequest (host hook: ARAM backed by host memory) */
static const u32 FN_ARQ_REMOVE    = 0x80329C50u;   /* drop the pending request */
static const u32 FN_OS_GET_TICK   = SDK_OSGetTick;
static const u32 FN_MEMMOVE       = SDK_memmove;
static const u32 FN_OS_REPORT     = SDK_OSReport;

/** ASKDIC_DmaTimeout(handle, dst, size) -> bytes read, or -1 on timeout.  Reads n = min(size, remaining) bytes
 * from the dictionary's read position: invalidates the 0x2000-byte bounce buffer, posts an ARAM-to-RAM ARQ request
 * of n rounded up to 4 bytes (ARAM base + pos), then polls the busy flag; done: memmove n bytes to dst, remaining
 * -= n, pos += n.  When OSGetTick - start exceeds the timeout first, the request is removed and a message printed
 * (OSReport, host-side).  The handle is not used.  Original 0x8039FED8 (72 instr, 0x30-byte frame, r27-r31 saved). */
void port_ASKDIC_DmaTimeout(CPUState* ctx)
{
    const u32 lr0 = ctx->lr;
    u32 save[5];
    for (u32 r = 27; r <= 31; r++) save[r - 27] = ctx->gpr[r];
    const u32 sp = port_frame_enter(ctx, 0x30);
    for (u32 r = 27; r <= 31; r++) write_u32(ctx, sp + STK_SAVED_R27 + 4 * (r - 27), ctx->gpr[r]);

    /* step 1: clamp the request to the bytes left and round the DMA length up to a multiple of 4 */

    const u32 dst = ctx->gpr[4];
    const u32 remain = read_u32(ctx, G_DIC_REMAIN);
    const u32 n = remain < ctx->gpr[5] ? remain : ctx->gpr[5];
    const u32 dma_len = (n & 3) ? (n | 3) + 1 : n;
    const u32 buf = K_DIC_DMA_AREA + DMA_BUF_OFFSET, req = K_DIC_DMA_AREA + DMA_REQ_OFFSET;
    ctx->gpr[28] = K_DIC_DMA_AREA; ctx->gpr[29] = dma_len; ctx->gpr[30] = dst; ctx->gpr[31] = n;

    /* step 2: post the ARAM -> RAM request for [ARAM base + pos, +dma_len) into the bounce buffer */
    guest_call(ctx, FN_DC_INVALIDATE, buf, DMA_BUF_SIZE);
    ctx->lr = SDK_ASKDIC_DmaTimeout + 0x50;

    const u32 aram = read_u32(ctx, G_DIC_ARAM_BASE);
    write_u32(ctx, G_DIC_BUSY, 1);
    const u32 owner = read_u32(ctx, G_DIC_OWNER);
    const u32 pos = read_u32(ctx, G_DIC_POS);
    const u32 prio = read_u32(ctx, G_DIC_PRIO);
    ctx->gpr[27] = G_DIC_POS;
    ctx->gpr[0] = pos;
    guest_call(ctx, FN_ARQ_POST, req, owner, 1, prio, aram + pos, buf, dma_len, K_DIC_ARQ_DONE);
    ctx->lr = SDK_ASKDIC_DmaTimeout + 0x8C;

    const u32 start = guest_call(ctx, FN_OS_GET_TICK);
    ctx->lr = SDK_ASKDIC_DmaTimeout + 0x90;
    ctx->gpr[29] = start;

    /* step 3: poll until the callback clears the busy flag (copy out), or give up after the timeout */
    for (;;) {
        if (read_u32(ctx, G_DIC_BUSY) == 0) {
            guest_call(ctx, FN_MEMMOVE, dst, buf, n);
            ctx->lr = SDK_ASKDIC_DmaTimeout + 0xB0;
            write_u32(ctx, G_DIC_REMAIN, read_u32(ctx, G_DIC_REMAIN) - n);
            write_u32(ctx, G_DIC_POS, read_u32(ctx, G_DIC_POS) + n);
            ctx->gpr[3] = n;
            break;
        }
        const u32 now = guest_call(ctx, FN_OS_GET_TICK);
        ctx->lr = SDK_ASKDIC_DmaTimeout + 0xB8;
        if (now - start > read_u32(ctx, G_DIC_TIMEOUT)) {
            write_u32(ctx, G_DIC_BUSY, 0);
            guest_call(ctx, FN_ARQ_REMOVE, req);
            ctx->lr = SDK_ASKDIC_DmaTimeout + 0xD8;
            guest_call(ctx, FN_OS_REPORT, K_DIC_TIMEOUT_MSG);
            ctx->lr = SDK_ASKDIC_DmaTimeout + 0xE8;
            ctx->gpr[3] = 0xFFFFFFFFu;
            break;
        }
    }

    for (u32 r = 27; r <= 31; r++) ctx->gpr[r] = save[r - 27];
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0x30);
}
