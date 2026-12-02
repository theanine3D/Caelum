/* heap.c - sys: 25 port(s), split out of hand_scra.c, hand_scrb.c, hand_scrc.c, hand_scrd.c; the original headers are in
 * caelum/port/_split_done/. See port.h for the rules of a port. */

#include "port.h"

#include "layout.h"

/* ---- callees (file-local constants) ---- */
static const u32 K_Nop              = PSO3_Nop;

  /* debug print stub (format, ...) */
static const u32 K_strcmp           = SDK_strcmp;

static const u32 K_strncpy          = SDK_strncpy;

static const u32 K_Heap_Alloc       = PSO3_Heap_Alloc_80134514;

  /* the matrix handed to Nj_PushMatrixFrom */
static const u32 K_TmpBufKey        = G_TMP_BUF_KEY_80496548;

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

static const u32 K_scrb_memset         = SDK_memset;

/* File server task record fields (the record at SMALL_DATA(-0x5C00)) */
enum {
    FST_FLAGS = 0x00,      /* FSF_* bits */
    FST_NAME = 0x08,       /* file name */
    FST_DEST = 0x28,       /* destination buffer */
    FST_BYTES = 0x2C,      /* size in bytes */
    FST_SECTORS = 0x30,    /* size in sectors */
    FST_TEXLIST = 0x3C,    /* gvr texture list */
    FST_BML = 0x64,
};

enum { FSF_STARTED = 0x100, FSF_CANCEL = 0x200, FSF_GVR = 0x02, FSF_BML = 0x04 };

/* ---- the "TGStream" reader: a small stream record (0x2C bytes) the loaders below build on the stack.
 *   +0x00 char[0x20] name   +0x20 ADXF handle   +0x24 flag (0 = stream buffer in use)
 *   +0x28 AFS entry (0x30-byte record in the archive table) or 0 for a plain file */
enum { TGS_HANDLE = 0x20, TGS_FLAG = 0x24, TGS_ENTRY = 0x28 };

enum { AFS_ENTRY_SIZE = 0x30, AFS_ENTRY_SECTOR = 0x20, AFS_ENTRY_BYTES = 0x24, AFS_ENTRY_RAWSIZE = 0x28 };

/* light state record at K_scrb_LightState */
enum {
    TLIGHT_DIR = 0x00,        /* normalised direction vector (3 floats) */
    TLIGHT_DIR2 = 0x0C,       /* direction vector used for the GX / Nj light (3 floats) */
    TLIGHT_B = 0x18,          /* 3 floats copied from source +0x18 */
    TLIGHT_COLOR = 0x28,      /* light colour r,g,b (3 floats) */
    TLIGHT_C = 0x38,          /* 3 floats copied from source +0x38 */
};

static const u32 K_scrb_ConstructArray18   = PSO3_ConstructArray_Thunk18;

static const u32 K_scrb_ConstructArray     = SDK___construct_array;

static const u32 K_scrb_SysHeap_Alloc      = PSO3_SysHeap_Alloc_8038CF94;

   /* (size) */
static const u32 K_scrb_SysHeap_Free       = PSO3_SysHeap_Free_8038CFEC;

   /* (p) */
static const u32 K_scrb_SysHeap_FreeThunk4 = PSO3_SysHeap_Free_Thunk4;

  /* 14 button masks, index = hold counter slot */

/* pad record fields (0x50-byte record) */
enum {
    PAD_HELD = 0x48,        /* buttons held this frame */
    PAD_PRESSED = 0x4C,     /* buttons newly pressed this frame */
    PAD_COUNTERS = 0x2C,    /* 14 s16 hold counters, one per entry of the repeat mask table */
};

/* CARD result codes used by the mount logic */
enum {
    CARD_READY = 0, CARD_BUSY = -1, CARD_WRONGDEVICE = -2, CARD_NOCARD = -3,
    CARD_BROKEN = -6, CARD_NOFILE = -4, CARD_IOERROR = -5,
};

     /* size of the decrypted character image */

/* class of a CARD result code, as the original's compare trees group them */
enum { CARDC_OTHER, CARDC_DONE, CARDC_BUSY, CARDC_BROKEN, CARDC_WRONG };

  /* radians -> 16-bit angle units */

/* pad record fields (0x50 bytes, see PadState_ResetAll) */
enum {
    PADR_HELD_RAW = 0x00,    /* buttons from the raw pad, 0x04 pressed, 0x08 released, 0x0C repeat */
    PADR_TRIG_L = 0x10,      /* left / right analog trigger (u16) */
    PADR_TRIG_R = 0x12,
    PADR_STICK_X = 0x14,     /* main stick x, y; C-stick x, y (s16) */
    PADR_STICK_Y = 0x16,
    PADR_CSTICK_X = 0x18,
    PADR_CSTICK_Y = 0x1A,
    PADR_ANGLE_MAIN = 0x1C,  /* stick angle (16-bit units) */
    PADR_ANGLE_C = 0x20,
    PADR_MAG_MAIN = 0x24,    /* stick magnitude 0..max (float) */
    PADR_MAG_C = 0x28,
    PADR_PREV_HELD = 0x48,   /* masked held buttons */
    PADR_PREV_PRESSED = 0x4C
};

static const u32 K_scrc_SysAlloc     = PSO3_SysAlloc_8002C654;

  /* (size) -> block */
static const u32 K_scrc_SysFree      = PSO3_SysFree_8002C634;

  /* (p) */
static const u32 K_scrc_ConstructArray = SDK___construct_array;

/* SE record flag bits (word at +0 of a 0x28-byte record) */
enum {
    SE_F_PLAYING_BIT = 0x00000200,    /* cleared at the start of each update */
    SE_F_KEYED       = 0x00000400,    /* the channel has been started */
    SE_F_RETRIGGER   = 0x00001000,    /* kick it again while the countdown runs */
    SE_COUNTDOWN     = 0x18,          /* s16 frames left */
    SE_HANDLE        = 0x08           /* the voice handle / pointer */
};

   /* (list head) */
static const u32 K_scrc_Heap_Alloc    = PSO3_Heap_Alloc_80134514;

/* TObject field offsets (the common object header) */
enum {
    TOBJ_FLAGS  = 0x04,   /* u16: 0x20 = being destroyed */
    TOBJ_PREV   = 0x08,   /* previous sibling; the first child's PREV is the LAST child (circular back link) */
    TOBJ_NEXT   = 0x0C,   /* next sibling, 0 at the end */
    TOBJ_PARENT = 0x10,
    TOBJ_CHILD  = 0x14,   /* first child */
    TOBJ_VTABLE = 0x18
};

/* =====================================================================================
 *  Window system init / term, window parts, the menu window
 * ===================================================================================== */

static const u32 K_scrc_Heap_FreeTo  = PSO3_Heap_FreeTo;

   /* (heap, block) */
static const u32 K_scrc_WinSubHeapTable = G_WIN_SUB_HEAP_TABLE;

static const u32 K_Object_CreateWithVec2 = PSO3_Object_CreateWithVec2;

/* =====================================================================================
 *  Item trade state (r13-0x4D4D state byte, r13-0x4D50 flag halfword, r13-0x4D48 timer)
 * ===================================================================================== */
enum {
    TRADE_STATE = -0x4d4d,       /* s8 trade state */
    TRADE_FLAGS = -0x4d50,       /* u16 flag bits */
    TRADE_TIMER = -0x4d48,       /* frames waited for the other side */
    TRADE_PEER  = -0x4d4e,       /* s8 peer slot */
    TRADE_WIN   = -0x4d40        /* the trade window object */
};

enum { NAME_GUILDCARD = G_STR_CARD_GUILD_FALLBACK, NAME_CHARACTER = G_CF_FILE_REC, NAME_SYSTEM = G_STR_CARD_SYSTEM };

static const u32 K_SysFree             = PSO3_SysFree_8002C634;

enum { AE_LAYER_VTABLE = VTABLE_TAeLayer, AE_CLIP_VTABLE = 0x8047B8C4, AE_OBJ_VTABLE = VTABLE_TAeObject };

static const u32 K_SysFreeViaThunk3    = PSO3_SysFreeViaThunk3;

/* ---- globals (r13-relative small data) and constants used by the heap ports ---- */
enum {
    HEAP_TMPBUF_FREE   = -0x5DDC,   /* s32: 1 = the temporary buffer is free, 0 = held under a key */
    HEAP_TMPBUF_PTR    = -0x5DE4,   /* the temporary buffer itself */
    HEAP_MAIN          = -0x58B0,   /* the main game heap object */
    HEAP_WINPARTS      = -0x4FA0,   /* the window-parts block (0x4C bytes), 0 until first use */
    HEAP_WIN_SUBHEAP   = -0x4F68,   /* the window sub-heap object */
    HEAP_WIN_EXTRA     = -0x4F64,   /* one extra block allocated from the window sub-heap */
    HEAP_VEC2_ARG      = -0x5034,   /* second constructor argument of the CreateWithVec2 object */
    HEAP_TMPBUF_KEYLEN = 0x20,      /* the key string is at most 0x20 bytes */
    HEAP_SUBHEAP_OBJ   = 0x14,      /* size of a sub-heap object */
    HEAP_WINSUB_COUNT  = 30,        /* entries of the window sub-heap block table */
    HEAP_WINSUB_SIZE   = 0x2000,    /* bytes of the window sub-heap */
    HEAP_WINPARTS_SIZE = 0x4C,      /* bytes of the window-parts block */
    SUBHEAP_TAG        = 0x08,      /* sub-heap object: the tag value given to the constructor */
    SUBHEAP_COUNTER_C  = 0x0C,      /* sub-heap object: word cleared by the constructor */
    SUBHEAP_COUNTER_10 = 0x10,      /* sub-heap object: word cleared by the constructor */
    SCRB_PAIR_SECOND   = 0x24,      /* ConstructArrayViaThunk18 object: second array (the first is at +0) */
    SCRB_ARR4_FIRST    = 0x04,      /* ConstructArray_Thunk18 object: first array of 4 words (word at +0 cleared) */
    SCRB_ARR4_SECOND   = 0x14,      /* ConstructArray_Thunk18 object: second array of 4 words */
    SCRB_ELEMS_C0      = 0xC0,      /* ConstructArray_Thunk23 object: the 0xD2 elements of 0x100 bytes */
    SUBHEAP_BLOCK_NEXT = 0x00,      /* free-block header: next free block */
    SUBHEAP_BLOCK_SIZE = 0x04       /* free-block header: size in bytes */
};
#define STR_TMPBUF_NOT_IN_USE G_STR_TMPBUF_NOT_IN_USE   /* "TmpBufRelease(%s) Bad Release" */
#define STR_TMPBUF_WRONG_KEY  G_STR_TMPBUF_WRONG_KEY   /* "TmpBufRelease(%s) keycode no-match(%s)" */
#define STR_TMPBUF_BUSY       G_STR_TMPBUF_BUSY   /* "TmpBufUseReq(%s) can't use" */

/* Allocate `size` bytes on the game heap and, when that worked, run the in-place constructor
 * `ctor` on the block (the common shape of the camera-shake Create* functions). Returns the object or 0. */
static void sc_alloc_and_construct(CPUState* ctx, u32 size, u32 ctor) {
    u32 p = guest_call(ctx, K_Heap_Alloc, size);
    if (p != 0) p = guest_call(ctx, ctor, p);
    ctx->gpr[3] = p;
}

/* 0x8001B734 PSO3_TmpBuf_ReleaseByKey (43 instructions): hand the temporary buffer back, checking the
 * key string. r3 = key (may be NULL). The buffer is free when r13-0x5DDC == 1. Returns 1 on success,
 * 0 on error (a "not in use" or "wrong key" debug print is made). */
void port_TmpBuf_ReleaseByKey(CPUState* ctx) {
    const u32 key = ctx->gpr[3];
    /* a key was given: it must match the one that claimed the buffer */
    if (key != 0) {
        if (g_s32(ctx, SMALL_DATA(HEAP_TMPBUF_FREE)) == 1) {             /* already free */
            guest_call(ctx, K_Nop, STR_TMPBUF_NOT_IN_USE, key);
            ctx->gpr[3] = 0;
            return;
        }
        if (guest_call(ctx, K_strcmp, K_TmpBufKey, key) != 0) {   /* a different key holds it */
            guest_call(ctx, K_Nop, STR_TMPBUF_WRONG_KEY, key, K_TmpBufKey);
            ctx->gpr[3] = 0;
            return;
        }
    }
    /* mark the buffer free again and wipe the stored key string */
    g_w32(ctx, SMALL_DATA(HEAP_TMPBUF_FREE), 1);
    g_w8(ctx, K_TmpBufKey, 0);
    ctx->gpr[3] = 1;
}

/* 0x8001B7E8 PSO3_TmpBuf_Alloc (24 instructions): claim the temporary buffer under a key string.
 * r3 = key. Returns the buffer (word at r13-0x5DE4) or 0 when it is already in use. */
void port_TmpBuf_Alloc(CPUState* ctx) {
    const u32 key = ctx->gpr[3];
    if (g_u32(ctx, SMALL_DATA(HEAP_TMPBUF_FREE)) != 0) {
        /* claim it: mark in use and remember the key string */
        g_w32(ctx, SMALL_DATA(HEAP_TMPBUF_FREE), 0);
        guest_call(ctx, K_strncpy, K_TmpBufKey, key, HEAP_TMPBUF_KEYLEN);
        ctx->gpr[3] = g_u32(ctx, SMALL_DATA(HEAP_TMPBUF_PTR));
    } else {
        guest_call(ctx, K_Nop, STR_TMPBUF_BUSY, key);
        ctx->gpr[3] = 0;
    }
}

/* 0x80024980 PSO3_Heap_AllocThunk21 (14 instructions): Heap_Alloc(0x110) + TCameraShake_CreateWithPlayerSlot. */
void port_Heap_AllocThunk21(CPUState* ctx) { sc_alloc_and_construct(ctx, 0x110, PSO3_TCameraShake_CreateWithPlayerSlot); }

/* 0x8002C654 PSO3_SysAlloc (8 instructions): SysHeap_Alloc(size). Returns the block or 0. */
void port_SysAlloc(CPUState* ctx) { guest_call(ctx, PSO3_SysHeap_Alloc_8038CF94, ctx->gpr[3]); }

/* 0x8002C674 PSO3_SysFreeIfNotNull (10 instructions): SysHeap_Free(p) when p != 0. */
void port_SysFreeIfNotNull(CPUState* ctx) {
    const u32 p = ctx->gpr[3];
    if (p != 0) guest_call(ctx, PSO3_SysHeap_Free_8038CFEC, p);
}

/* 0x8002C6BC PSO3_SysAlloc2 (8 instructions): same as SysAlloc, SysHeap_Alloc(size). */
void port_SysAlloc2(CPUState* ctx) { guest_call(ctx, PSO3_SysHeap_Alloc_8038CF94, ctx->gpr[3]); }

/* 0x80033F78 PSO3_SubHeap_Dtor_Thunk (14 instructions): destroy the sub-heap object held at
 * r13-0x5CC0 (SubHeap_Dtor(obj, delete = 1)) and clear the pointer. */
void port_SubHeap_Dtor_Thunk(CPUState* ctx) {
    const u32 obj = g_u32(ctx, G_GAME_PARTICLE_HEAP_ALT);
    ctx->gpr[3] = obj;
    if (obj != 0) {
        guest_call(ctx, PSO3_SubHeap_Dtor, obj, 1);
        g_w32(ctx, G_GAME_PARTICLE_HEAP_ALT, 0);
    }
}

/* 0x80033FB0 PSO3_SubHeap_Create (22 instructions): r3 = arg. When no sub-heap exists yet
 * (r13-0x5CC0 == 0) allocate a 0x14-byte object (SubHeap_NewThunk) and construct it
 * (SubHeap_Ctor(obj, arg, 0x10)); the result (or 0) is stored at r13-0x5CC0. */
void port_SubHeap_Create(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    if (g_u32(ctx, G_GAME_PARTICLE_HEAP_ALT) == 0) {
        u32 obj = guest_call(ctx, PSO3_SubHeap_NewThunk, HEAP_SUBHEAP_OBJ);
        if (obj != 0) obj = guest_call(ctx, PSO3_SubHeap_Ctor, obj, arg, 0x10);
        g_w32(ctx, G_GAME_PARTICLE_HEAP_ALT, obj);
    }
}

/* PSO3_ConstructArrayViaThunk18 (original: 0x800995E4, 14 instructions).
 * Constructs the two arrays at +0 and +0x24. Args: r3 = this. Result r3 = this. */
void port_ConstructArrayViaThunk18(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_scrb_ConstructArray18, self);
    guest_call(ctx, K_scrb_ConstructArray18, self + SCRB_PAIR_SECOND);
    ctx->gpr[3] = self;
}

/* PSO3_ConstructArray_Thunk18 (original: 0x8009961C, 29 instructions).
 * Constructs two arrays of 4 elements of 4 bytes (+4 and +0x14) with the Struct_Clear4Bytes
 * constructor (0x80099690) / destructor 0x80093BE8, and clears the word at +0.
 * Args: r3 = this. Result r3 = this. */
void port_ConstructArray_Thunk18(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_scrb_ConstructArray, self + SCRB_ARR4_FIRST, PSO3_Object_ProcessD, PSO3_SysFree_ThunkAC, 4, 4);
    guest_call(ctx, K_scrb_ConstructArray, self + SCRB_ARR4_SECOND, PSO3_Object_ProcessD, PSO3_SysFree_ThunkAC, 4, 4);
    g_w32(ctx, self, 0);
    ctx->gpr[3] = self;
}

/* PSO3_SubHeap_Dtor (original: 0x8009E930, 19 instructions).
 * Frees the sub-heap block (+0) and, when the s16 flag r4 is positive, the object itself.
 * Args: r3 = this (may be 0), r4 = delete flag. Result r3 = this. */
void port_SubHeap_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const s32 flag = (s16)ctx->gpr[4];
    if (self != 0) {
        guest_call(ctx, K_scrb_SysHeap_Free, g_u32(ctx, self));
        if (flag > 0) guest_call(ctx, K_scrb_SysHeap_FreeThunk4, self);
    }
    ctx->gpr[3] = self;
}

/* PSO3_SubHeap_Ctor (original: 0x8009E97C, 34 instructions).
 * Creates a sub-heap of r4 bytes: stores the third argument (+8), clears +0xC / +0x10, allocates
 * the block (+0), zero-fills it and writes the single free-block header at +8 (next 0, size-8).
 * Args: r3 = this, r4 = size, r5 = value for +8. Result r3 = this. */
void port_SubHeap_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], size = ctx->gpr[4], tag = ctx->gpr[5];
    g_w32(ctx, self + SUBHEAP_COUNTER_C, 0);
    g_w32(ctx, self + SUBHEAP_COUNTER_10, 0);
    g_w32(ctx, self + SUBHEAP_TAG, tag);
    /* allocate the backing block, zero it and write one free-block header covering all of it */
    g_w32(ctx, self, guest_call(ctx, K_scrb_SysHeap_Alloc, size));
    u32 blk = g_u32(ctx, self);
    if (blk != 0) {
        guest_call(ctx, K_scrb_memset, blk, 0, size);
        blk = g_u32(ctx, self);
        const u32 hdr = blk + 8;
        g_w32(ctx, blk, hdr);
        g_w32(ctx, g_u32(ctx, self) + 4, 0);
        g_w32(ctx, hdr + SUBHEAP_BLOCK_NEXT, 0);
        g_w32(ctx, hdr + SUBHEAP_BLOCK_SIZE, size - 8);
    }
    ctx->gpr[3] = self;
}

/* PSO3_SubHeap_NewThunk (original: 0x8009EA24, 8 instructions). Args: r3 = size. Result r3 = block. */
void port_SubHeap_NewThunk(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_scrb_SysHeap_Alloc, ctx->gpr[3]);
}

/* PSO3_ConstructArray_Thunk7 (original: 0x80113A88, 17 instructions).
 * Constructs 0x90 elements of 0x1C bytes at r3 with constructor 0x80028E6C (no destructor).
 * Result r3 = the array. */
void port_ConstructArray_Thunk7(CPUState* ctx) {
    const u32 arr = ctx->gpr[3];
    guest_call(ctx, K_scrb_ConstructArray, arr, PSO3_Nop_Thunk15, 0, 0x90, 0x1C);
    ctx->gpr[3] = arr;
}

/* PSO3_ConstructArray_Thunk23 (original: 0x8011B6F4, 18 ins).
 * Constructs the 0xD2 elements (0x100 bytes each) at this+0xC0 with the element constructor 0x80028E0C.
 * Arg r3 = this. Returns this. */
void port_ConstructArray_Thunk23(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_scrc_ConstructArray, self + SCRB_ELEMS_C0, PSO3_Nop_Thunk15ViaThunk2, 0, 0x100, 0xD2);
    ctx->gpr[3] = self;
}

/* PSO3_Heap_Free (original: 0x801344EC, 10 ins). Frees block r3 in the main heap (r13-0x58B0). */
void port_Heap_Free(CPUState* ctx) {
    const u32 block = ctx->gpr[3];
    guest_call(ctx, PSO3_Heap_FreeTo, g_u32(ctx, SMALL_DATA(HEAP_MAIN)), block);   /* PSO3_Heap_FreeTo(heap, block) */
}

/* PSO3_SysAlloc_ThunkI (original: 0x80158DDC, 19 ins).
 * Returns the window-parts block at r13-0x4FA0, allocating (0x4C bytes) and initialising its floats
 * (PSO3_Struct54_InitFloats) on first use. */
void port_SysAlloc_ThunkI(CPUState* ctx) {
    u32 block = g_u32(ctx, SMALL_DATA(HEAP_WINPARTS));
    if (block == 0) {
        block = guest_call(ctx, K_scrc_SysAlloc, HEAP_WINPARTS_SIZE);
        if (block != 0) block = guest_call(ctx, PSO3_Struct54_InitFloats, block);
        g_w32(ctx, SMALL_DATA(HEAP_WINPARTS), block);
    }
    ctx->gpr[3] = block;
}

/* PSO3_SysFree_Thunk5 (original: 0x80158E28, 21 ins).
 * Args: r3 = block (0 allowed), r4 = free flag (s16 > 0). Forgets the block when it is the window-parts
 * block (r13-0x4FA0) and frees it when asked. Returns r3 = block. */
void port_SysFree_Thunk5(CPUState* ctx) {
    const u32 block = ctx->gpr[3];
    const s32 flag = (s32)(s16)ctx->gpr[4];
    if (block != 0) {
        if (g_u32(ctx, SMALL_DATA(HEAP_WINPARTS)) == block)
            g_w32(ctx, SMALL_DATA(HEAP_WINPARTS), 0);
        if (flag > 0)
            guest_call(ctx, K_scrc_SysFree, block);
    }
    ctx->gpr[3] = block;
}

/* PSO3_SysFree_Thunk35 (original: 0x80158EDC, 14 ins). Frees the window-parts block (r13-0x4FA0) when
 * present and clears the pointer. */
void port_SysFree_Thunk35(CPUState* ctx) {
    const u32 block = g_u32(ctx, SMALL_DATA(HEAP_WINPARTS));
    if (block != 0) {
        guest_call(ctx, PSO3_SysFree_Thunk5, block, 1);                 /* PSO3_SysFree_Thunk5(block, 1) */
        g_w32(ctx, SMALL_DATA(HEAP_WINPARTS), 0);
    }
}

/* PSO3_SysInit_WinSubHeap_Term (original: 0x80170F58, 35 ins, frame 0x20).
 * Frees the 30 blocks of the window sub-heap table (0x804ACA78, last first) and the block at
 * r13-0x4F64 from the sub-heap (r13-0x4F68), then destroys the sub-heap object and clears the pointer. */
void port_SysInit_WinSubHeap_Term(CPUState* ctx) {
    /* free the table blocks, last first */
    for (s32 i = HEAP_WINSUB_COUNT - 1; i >= 0; i--) {
        const u32 slot = K_scrc_WinSubHeapTable + (u32)i * 4;
        const u32 block = g_u32(ctx, slot);
        if (block != 0) {
            guest_call(ctx, K_scrc_Heap_FreeTo, g_u32(ctx, SMALL_DATA(HEAP_WIN_SUBHEAP)), block);
            g_w32(ctx, slot, 0);
        }
    }
    /* free the extra block */
    const u32 extra = g_u32(ctx, SMALL_DATA(HEAP_WIN_EXTRA));
    if (extra != 0) {
        guest_call(ctx, K_scrc_Heap_FreeTo, g_u32(ctx, SMALL_DATA(HEAP_WIN_SUBHEAP)), extra);
        g_w32(ctx, SMALL_DATA(HEAP_WIN_EXTRA), 0);
    }
    guest_call(ctx, PSO3_SubHeap_Dtor, g_u32(ctx, SMALL_DATA(HEAP_WIN_SUBHEAP)), 1);  /* PSO3_SubHeap_Dtor(heap, free) */
    g_w32(ctx, SMALL_DATA(HEAP_WIN_SUBHEAP), 0);
}

/* PSO3_SysInit_WinSubHeap_Init (original: 0x80170FE4, 26 ins).
 * Creates the window sub-heap object (0x14 bytes, PSO3_SubHeap_Ctor(obj, 0x2000, 8)) into
 * r13-0x4F68, clears r13-0x4F64 and the 30-block table at 0x804ACA78. */
void port_SysInit_WinSubHeap_Init(CPUState* ctx) {
    u32 heap = guest_call(ctx, PSO3_SubHeap_NewThunk, HEAP_SUBHEAP_OBJ);
    if (heap != 0)
        heap = guest_call(ctx, PSO3_SubHeap_Ctor, heap, HEAP_WINSUB_SIZE, 8);
    g_w32(ctx, SMALL_DATA(HEAP_WIN_SUBHEAP), heap);
    g_w32(ctx, SMALL_DATA(HEAP_WIN_EXTRA), 0);
    for (u32 i = 0; i < HEAP_WINSUB_COUNT; i++)
        g_w32(ctx, K_scrc_WinSubHeapTable + i * 4, 0);
}

/* PSO3_Heap_AllocThunk20 (original: 0x8018A35C, 14 ins).
 * Allocates a 0x90-byte camera-shake object and constructs it (PSO3_TCameraShake_Ctor_Thunk).
 * Returns r3 = the object (0 on allocation failure). */
void port_Heap_AllocThunk20(CPUState* ctx) {
    u32 obj = guest_call(ctx, K_scrc_Heap_Alloc, 0x90);
    if (obj != 0) obj = guest_call(ctx, PSO3_TCameraShake_Ctor_Thunk, obj);
    ctx->gpr[3] = obj;
}

/* PSO3_Heap_AllocThunk16() (original: 0x801A5E24, 15 ins): allocate 0x28 bytes and construct a
 * CreateWithVec2 object in them with r13-0x5034 as its second argument; returns it (0 on failure). */
void port_Heap_AllocThunk16(CPUState* ctx) {
    u32 p = guest_call(ctx, K_Heap_Alloc, 0x28);
    if (p != 0) p = guest_call(ctx, K_Object_CreateWithVec2, p, g_u32(ctx, SMALL_DATA(HEAP_VEC2_ARG)));
    ctx->gpr[3] = p;
}

/* PSO3_SysFreeViaThunk(this, flags) (original: 0x80316A48, 19 ins): for a non-null object:
 * SysFreeViaThunk3(this, 0) and SysFree(this) when (s16)flags > 0.  Returns `this`. */
void port_SysFreeViaThunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    if (self != 0) {
        guest_call(ctx, K_SysFreeViaThunk3, self, 0);
        if ((s16)flags > 0) guest_call(ctx, K_SysFree, self);
    }
    ctx->gpr[3] = self;
}

/* PSO3_SysFreeViaThunk3(this, flags) (original: 0x80316B58, 15 ins): SysFree(this) when this is
 * non-null and (s16)flags > 0.  Returns `this`. */
void port_SysFreeViaThunk3(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    if (self != 0 && (s16)flags > 0) guest_call(ctx, K_SysFree, self);
    ctx->gpr[3] = self;
}
