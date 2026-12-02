/* crypto.c - sys: 6 port(s), split out of hand_scra.c, hand_scrc.c; the original headers are in
 * caelum/port/_split_done/. See port.h for the rules of a port. */

#include "port.h"

#include "layout.h"

/* ---- END OF PORTS (skipped functions are listed below) ---- */
/* SKIPPED (not ported):
 *   0x8000EE20 PSO3_GameMain             the forever game loop (scene state-table driver, per-state
 *                                        callbacks through ctr); a port would run the whole game inside one
 *                                        host guest call (dispatch budget, thread switches).
 *   0x8001C990 PSO3_TBinModel_LoadByName 385 instructions: reads whole model files through TGStream with
 *                                        Frame_RunForever / blocking sector reads, PRS decompress, GVR
 *                                        upload; reads callee-saved r21..r31 across blocking calls.
 *   0x8002B534 PSO3_Snapshot_CaptureAndSave  434 instructions: runs its own Frame_End render loop, memory
 *                                        card writes with blocking error screens and sends a network packet.
 *   0x8004C404 PSO3_Loader_WaitIdleFrames   loops Disc_DrawStatusScreen + Frame_End until the disc screen
 *                                        is done: a blocking per-frame wait that cannot run nested. */

/* SE record flag bits (word at +0 of a 0x28-byte record) */
enum {
    SE_F_PLAYING_BIT = 0x00000200,    /* cleared at the start of each update */
    SE_F_KEYED       = 0x00000400,    /* the channel has been started */
    SE_F_RETRIGGER   = 0x00001000,    /* kick it again while the countdown runs */
    SE_COUNTDOWN     = 0x18,          /* s16 frames left */
    SE_HANDLE        = 0x08           /* the voice handle / pointer */
};

/* TObject field offsets (the common object header) */
enum {
    TOBJ_FLAGS  = 0x04,   /* u16: 0x20 = being destroyed */
    TOBJ_PREV   = 0x08,   /* previous sibling; the first child's PREV is the LAST child (circular back link) */
    TOBJ_NEXT   = 0x0C,   /* next sibling, 0 at the end */
    TOBJ_PARENT = 0x10,
    TOBJ_CHILD  = 0x14,   /* first child */
    TOBJ_VTABLE = 0x18
};

/* LFG block-permutation tables (two 256-byte tables in guest memory, built by port_LFG_Init) */
#define LFG_PERM_TABLE  G_LFG_PERM_TABLE   /* perm[i]: shuffled bytes 0..255 (key-dependent) */
#define LFG_INV_TABLE   G_LFG_INV_TABLE   /* inv[perm[i]] = i: the inverse permutation */
#define LFG_BLOCK_SIZE  0x100u        /* bytes per permuted block */

/* CRC-32 constants */
#define CRC32_POLY_REFLECTED 0xEDB88320u   /* reflected IEEE 802.3 polynomial */
#define CRC32_INIT_XOROUT    0xFFFFFFFFu   /* initial value and final xor */

/* 0x8002A3EC PSO3_LFG_DecryptInPlace (26 instructions): r3 = crypt state, r4 = buffer, r5 = bytes.
 * For each of ceil(bytes / 4) words: word = next_key(state) - word (the PSO "LFG" stream cipher
 * subtracts the key stream). */
void port_LFG_DecryptInPlace(CPUState* ctx) {
    const u32 state = ctx->gpr[3], buf = ctx->gpr[4];
    const s32 t = (s32)(ctx->gpr[5] + 3u);             /* bytes + 3: rounds the word count up */
    s32 n = t >> 2;                                    /* word count */
    if (t < 0 && (t & 3) != 0) n += 1;                  /* srawi + addze */
    /* each word: key stream value minus the cipher word */
    for (s32 i = 0; i < n; i++) {
        const u32 key = guest_call(ctx, PSO3_V2Crypt_Next_8002A73C, state);        /* V2Crypt_Next */
        g_w32(ctx, buf + 4u * (u32)i, key - g_u32(ctx, buf + 4u * (u32)i));
    }
}

/* 0x8002A454 PSO3_LFG_DecryptBuffer (38 instructions): r4 = src, r5 = dst, r6 = size. memmove(dst, src,
 * size), then for every full 256-byte block: dst[block + table[j]] = src[block + j] with the
 * 256-entry permutation table at 0x804972B0. */
void port_LFG_DecryptBuffer(CPUState* ctx) {
    const u32 src = ctx->gpr[4], dst = ctx->gpr[5], size = ctx->gpr[6];
    /* copy first so a trailing partial block stays as plain data */
    guest_call(ctx, SDK_memmove, dst, src, size);
    /* scatter each full block through the inverse table */
    const u32 blocks = size >> 8;
    for (u32 blk = 0; blk < blocks; blk++) {
        const u32 off = blk * LFG_BLOCK_SIZE;
        for (u32 j = 0; j < LFG_BLOCK_SIZE; j++)
            g_w8(ctx, dst + off + g_u8(ctx, LFG_INV_TABLE + j), g_u8(ctx, src + off + j));
    }
    ctx->gpr[3] = blocks << 8;   /* bytes covered by full blocks */
}

/* 0x8002A584 PSO3_LFG_Init (38 instructions): r3 = crypt state. Builds the permutation 0x804971B0 as
 * the identity, then for n = 255 .. 0 swaps entry n with entry key(n + 1) and records the inverse in
 * the table 0x804972B0 (inv[perm] = n). */
void port_LFG_Init(CPUState* ctx) {
    const u32 state = ctx->gpr[3];
    const u32 perm = LFG_PERM_TABLE, inv = LFG_INV_TABLE;
    /* start from the identity permutation */
    for (u32 i = 0; i < 0x100; i++) g_w8(ctx, perm + i, i);
    /* walk n from 255 down; pos = &perm[n]; swap with a key-chosen slot k <= n and record the inverse */
    u32 pos = perm + 0xFF;
    for (s32 n = 0xFF; n >= 0; n--) {
        const u32 k = guest_call(ctx, PSO3_V2Crypt_Next_Thunk, state, ((u32)n + 1u) & 0xFFFFu) & 0xFFFFu;   /* Next_Thunk */
        const u32 cur = g_u8(ctx, pos);
        const u32 other = g_u8(ctx, perm + k);
        g_w8(ctx, perm + k, cur);
        g_w8(ctx, inv + other, (u32)n);
        g_w8(ctx, pos, other);
        pos--;
    }
}

/* 0x8002A61C PSO3_V2Crypt_Next_Thunk (15 instructions): r3 = crypt state, r4 = range. Returns
 * ((range & 0xFFFF) * (next_key(state) >> 16)) >> 16: a key scaled into [0, range). */
void port_V2Crypt_Next_Thunk(CPUState* ctx) {
    const u32 range = ctx->gpr[4];
    const u32 key = guest_call(ctx, PSO3_V2Crypt_Next_8002A73C, ctx->gpr[3]);      /* V2Crypt_Next */
    ctx->gpr[3] = (((range & 0xFFFFu) * (key >> 16)) >> 16);
}

/* 0x8002A8AC PSO3_V2Crypt_InitZero (13 instructions): V2Crypt_Init(state, 0); returns the state. */
void port_V2Crypt_InitZero(CPUState* ctx) {
    const u32 state = ctx->gpr[3];
    guest_call(ctx, PSO3_V2Crypt_Init, state, 0);
    ctx->gpr[3] = state;
}

/* PSO3_CRC32 (original: 0x80119BD4, 20 ins, leaf).
 * Standard reflected CRC-32 (polynomial 0xEDB88320, init 0xFFFFFFFF, final xor) of `len` bytes.
 * Args: r3 = data, r4 = length. Returns r3 = CRC. */
void port_CRC32(CPUState* ctx) {
    const u32 data = ctx->gpr[3], len = ctx->gpr[4];
    u32 crc = CRC32_INIT_XOROUT;
    /* bitwise, LSB first: fold in each byte, then 8 shift/xor steps */
    for (u32 i = 0; i < len; i++) {
        crc ^= g_u8(ctx, data + i);
        for (int bit = 0; bit < 8; bit++) {
            const u32 low = crc & 1u;
            crc >>= 1;
            if (low) crc ^= CRC32_POLY_REFLECTED;
        }
    }
    ctx->gpr[3] = crc ^ CRC32_INIT_XOROUT;
}
