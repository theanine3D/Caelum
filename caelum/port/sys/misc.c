/* misc.c - sys: 11 port(s), split out of hand_scra.c, hand_scrb.c, hand_scrc.c; the original headers are in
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

static const u32 K_scrb_strncpy        = SDK_strncpy;

static const u32 K_scrb_Heap_Alloc     = PSO3_Heap_Alloc_80134514;

  /* (p) */
static const u32 K_scrb_SysFreeIfNotNull = PSO3_SysFreeIfNotNull_8002C674;

/* (p) */
static const u32 K_scrb_SysAlloc2      = PSO3_SysAlloc2_8002C6BC;

  /* (p) */
static const u32 K_scrb_TObject_Ctor   = PSO3_TObject_Ctor_80134A60;

 /* (list head) */
static const u32 K_scrb_TmpBuf_Alloc   = PSO3_TmpBuf_Alloc;

  /* (key string) -> buffer or 0 */
static const u32 K_scrb_TmpBuf_ReleaseByKey = PSO3_TmpBuf_ReleaseByKey;

 /* (src, dst, size) -> bytes */
static const u32 K_scrb_Gvr_UploadToGX = PSO3_Gvr_UploadToGX_8038C7E0;

 /* () one frame */
static const u32 K_scrb_Frame_RunForever = PSO3_Frame_RunForever;

static const u32 K_scrb_Nop            = PSO3_Nop;

static const u32 K_scrb_File_GetSizeImpl = PSO3_File_GetSizeImpl;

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

static const u32 K_scrb_AePackage_Ctor     = PSO3_AePackage_Ctor;

  /* (this, parent, name, load flag) */
static const u32 K_scrb_Adx_StopAll        = PSO3_Adx_StopAll;

static const u32 K_scrb_BGM_PlayIfDifferent = PSO3_BGM_PlayIfDifferent;

   /* (size) */
static const u32 K_scrb_SysHeap_Free       = PSO3_SysHeap_Free_8038CFEC;

   /* 7 x 8-byte static init entries */
static const u32 K_scrb_Vtbl_TLogo         = VTABLE_TLogo;

static const u32 K_scrb_STR_LogoPackage    = G_STR_LOGO_PACKAGE;

   /* name of the logo ae package */
static const u32 K_scrb_STR_LogoBgm        = G_STR_LOGO_BGM;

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

/* ======================================================================================
 * Section 6: save slots, guild card / system file verification and closing
 * (0x80114350..0x80116B5C)
 * ====================================================================================== */

static const u32 K_scrb_MemCard_GetSerial = PSO3_MemCard_GetSerial;

static const u32 K_scrb_STR_PvmMissing     = G_STR_PVM_MISSING;

static const u32 K_scrb_KEY_PvmBuf         = G_KEY_PVM_BUF;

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

static const u32 K_scrc_AdxTable     = G_ADX_TABLE;

/* SE record flag bits (word at +0 of a 0x28-byte record) */
enum {
    SE_F_PLAYING_BIT = 0x00000200,    /* cleared at the start of each update */
    SE_F_KEYED       = 0x00000400,    /* the channel has been started */
    SE_F_RETRIGGER   = 0x00001000,    /* kick it again while the countdown runs */
    SE_COUNTDOWN     = 0x18,          /* s16 frames left */
    SE_HANDLE        = 0x08           /* the voice handle / pointer */
};

/* =====================================================================================
 *  Object layers, task update / render, object destructor
 * ===================================================================================== */

static const u32 K_scrc_ObjLayerList  = G_GAME_SPECIALCAM_OBJ;

/* TObject field offsets (the common object header) */
enum {
    TOBJ_FLAGS  = 0x04,   /* u16: 0x20 = being destroyed */
    TOBJ_PREV   = 0x08,   /* previous sibling; the first child's PREV is the LAST child (circular back link) */
    TOBJ_NEXT   = 0x0C,   /* next sibling, 0 at the end */
    TOBJ_PARENT = 0x10,
    TOBJ_CHILD  = 0x14,   /* first child */
    TOBJ_VTABLE = 0x18
};

static f64 sc_pl(CPUState* c, s32 off) { return (f64)g_f32(c, GUEST_R2 + (u32)off); }

/* a signed int through the magic double: words (0x43300000, v ^ 0x80000000) go to `at`; the result is the
 * int as a single (fsubs against 2^52 + 2^31) */
static f64 sc_bias_s(CPUState* c, u32 at, u32 v) {
    g_w32(c, at, 0x43300000u); g_w32(c, at + 4, v ^ 0x80000000u);
    return (f64)(f32)(f64)(s32)v;
}

/* ---- names added by the Phase 3 readability pass (values are the original offsets / constants) ---- */

/* TLogo object fields (after the TObject header) */
enum {
    TLOGO_CLEAR_BEGIN = 0x20,    /* fields +0x20..+0x34 are cleared by the ctor */
    TLOGO_CLEAR_END   = 0x34,
    TLOGO_PACKAGE     = 0x38,    /* the AePackage child */
};
enum { AEPACKAGE_SIZE = 0x5C };  /* size of an AePackage object */

/* small-data (r13 relative) globals used below */
enum {
    SD_LOGO_STATE      = -0x7CF8,    /* word stored at TLogo +0x00 */
    SD_CARD_DISKID_TAG = -0x541C,    /* 4 bytes copied over the card disk id */
    SD_SAVE_IMAGE      = -0x5418,    /* loaded save image, 0 = none */
    SD_SAVE_HEADER     = -0x5404,    /* saved header record holding the card serial */
    SD_PVM_TEX_COUNTER = -0x5528,    /* running counter advanced per PVM entry */
    SD_JINGLE_ACTIVE   = -0x5088,    /* nonzero while a jingle plays */
    SD_LAYER_MASK      = -0x5028,    /* update layer mask (bit n = layer n) */
    SD_LAYER_MASK_OLD  = -0x5024,    /* mask applied last frame */
    SD_RENDER_MASK     = -0x5018,    /* render layer mask */
    SD_RENDER_MASK_OLD = -0x5014,    /* render mask applied last frame */
    SD_TEC_FLAG        = -0x5010,    /* byte cleared by TTecCtrl_Update */
};

/* Card0_VerifyAndRead: stack slot and results */
enum { STK_CARD_SERIAL = 8, CARD_SERIAL_LEN = 8, SAVE_HDR_SERIAL = 0x110 };
enum { CARD0_NO_IMAGE = 0, CARD0_MISMATCH = 1, CARD0_SLOTS_IN_USE = 5, CARD0_ALL_EMPTY = 7 };

/* LoadPvmFileTls: stack slot, PVM header and texture list layout */
enum {
    STK_PVM_HEADER = 8,        /* parsed PVM header on the stack */
    PVMH_FLAGS     = 8,        /* u16 flag bits of the header */
    PVMF_NAME      = 1,        /* entries carry a 0x1C-byte name */
    PVMF_OPT_2     = 2, /* optional fields skipped by the counter (+2 each) */
    PVMF_OPT_4      = 4,
    PVMF_OPT_8 = 8,        /* counter +4 */
    PVM_TMPBUF_MAX = 0x37000,  /* larger files use a heap block instead of the tmp buffer pool */
    PVM_NAME_LEN   = 0x1C,
    TLS_COUNT      = 4,        /* texture list: entry count */
    TLS_FIRST      = 8,        /* first pointer record */
    TLS_PTR_REC    = 0xC,      /* size of a pointer record */
    TLS_ENTRY      = 0x20,     /* size of an entry */
    TLS_PER_TEX    = 0x2C,     /* pointer record + entry */
};

/* Task fields */
enum { TASK_FLAGS = 0x1C };
enum { TASKF_UPDATING = 0x01, TASKF_UPDATED = 0x80 };

/* Window / window part fields */
enum {
    WINDOW_STATE = 0x30,       /* state word */
    WINDOW_ALPHA = 0x60,       /* s32, alpha-like value */
};
enum { WINDOW_STATE_ALWAYS_DRAW = 0x2000 };
enum { PART_VTABLE = 8, VTBL_DRAW = 0xC /* slot 3 */ };
enum { PARTLIST_COUNT = 0, PARTLIST_ARRAY = 4 };

/* 0x8004CB20 PSO3_TFileEntry_Dtor (22 instructions): r3 = object (may be 0), r4 = flags. With an
 * object: set the vtable (0x8043BC38), run TObject_Dtor(obj, 0) and free it (Heap_Free) when the
 * low half of the flags is positive. Returns the object. */
void port_TFileEntry_Dtor(CPUState* ctx) {
    const u32 obj = ctx->gpr[3], flags = ctx->gpr[4];
    if (obj != 0) {
        /* switch to the base vtable, then destroy the base object */
        g_w32(ctx, obj + TOBJ_VTABLE, G_VTBL_REL_FILE);
        guest_call(ctx, PSO3_TObject_Dtor, obj, 0);
        /* the delete flag (low half of r4, signed) asks for the block to be freed */
        if ((s16)(flags & 0xFFFFu) > 0) guest_call(ctx, PSO3_Heap_Free, obj);
    }
    ctx->gpr[3] = obj;
}

/* PSO3_TLogo_Ctor (original: 0x8009DC54, 39 instructions).
 * Builds the logo screen object: TObject ctor (parent r4), vtable, clears +0x20..+0x34, creates the
 * AePackage (0x5C bytes, child of this, loading the logo package) into +0x38, stops all ADX voices
 * and starts the logo BGM. Args: r3 = this, r4 = parent. Result r3 = this.
 * Host effect: stops / starts sound. */
void port_TLogo_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    /* base object constructor, then the TLogo vtable and state word */
    guest_call(ctx, K_scrb_TObject_Ctor, self, ctx->gpr[4]);
    g_w32(ctx, self + TOBJ_VTABLE, K_scrb_Vtbl_TLogo);
    g_w32(ctx, self, g_u32(ctx, SMALL_DATA(SD_LOGO_STATE)));
    for (u32 off = TLOGO_CLEAR_BEGIN; off <= TLOGO_CLEAR_END; off += 4) g_w32(ctx, self + off, 0);
    /* the logo's AePackage (only constructed when the allocation worked) */
    u32 pkg = guest_call(ctx, K_scrb_Heap_Alloc, AEPACKAGE_SIZE);
    if (pkg != 0) pkg = guest_call(ctx, K_scrb_AePackage_Ctor, pkg, self, K_scrb_STR_LogoPackage, 1);
    g_w32(ctx, self + TLOGO_PACKAGE, pkg);
    /* silence everything and start the logo music */
    guest_call(ctx, K_scrb_Adx_StopAll);
    guest_call(ctx, K_scrb_BGM_PlayIfDifferent, K_scrb_STR_LogoBgm);
    ctx->gpr[3] = self;
}

/* PSO3_SysHeap_Free_Thunk4 (original: 0x8009EA04, 8 instructions). Args: r3 = block.
 * Thin wrapper: frees the block through SysHeap_Free and returns its result. */
void port_SysHeap_Free_Thunk4(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_scrb_SysHeap_Free, ctx->gpr[3]);
}

/* PSO3_Card_GetDiskIDAndCopy (original: 0x8011448C, 15 instructions).
 * For a channel r3 >= 0: gets the card's disk id buffer and, when it exists, overwrites its first 4
 * bytes with the 4 bytes at SMALL_DATA(-0x541C). Result r3 = the disk id / strncpy result, or r3 unchanged
 * for a negative channel, 0 without a disk id. */
void port_Card_GetDiskIDAndCopy(CPUState* ctx) {
    const s32 chan = (s32)ctx->gpr[3];
    if (chan >= 0) {
        /* the disk id buffer of the channel (0 when no card) */
        const u32 id = guest_call(ctx, SDK___CARDGetDiskID, (u32)chan);
        ctx->gpr[3] = id;
        /* stamp the game's 4-byte tag over its first bytes */
        if (id != 0) ctx->gpr[3] = guest_call(ctx, K_scrb_strncpy, id, SMALL_DATA(SD_CARD_DISKID_TAG), 4);
    }
}

/* PSO3_Card0_VerifyAndRead (original: 0x801156D0, 41 instructions, frame 0x10).
 * Classifies card 0 against the loaded save image: 0 no image, 1 bad checksum or different card
 * serial, 5 some slot in use, 7 all slots empty. Host effect: asks the CARD API for the serial. */
void port_Card0_VerifyAndRead(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 result;
    const u32 image = g_u32(ctx, SMALL_DATA(SD_SAVE_IMAGE));
    if (image == 0) {
        result = CARD0_NO_IMAGE;
    } else if (guest_call(ctx, PSO3_SaveImage_VerifyCRC, image) == 0) {          /* SaveImage_VerifyCRC */
        /* checksum of the image is bad */
        result = CARD0_MISMATCH;
    } else {
        /* compare the card's serial with the one stored in the save header */
        guest_call(ctx, K_scrb_MemCard_GetSerial, 0, sp + STK_CARD_SERIAL);
        result = CARD0_ALL_EMPTY;
        const u32 saved = g_u32(ctx, SMALL_DATA(SD_SAVE_HEADER));
        for (u32 i = 0; i < CARD_SERIAL_LEN; i++) {
            if (g_u8(ctx, saved + SAVE_HDR_SERIAL + i) != g_u8(ctx, sp + STK_CARD_SERIAL + i)) { result = CARD0_MISMATCH; goto done; }
        }
        /* same card: 7 when every slot is empty, 5 when one is used */
        guest_call(ctx, PSO3_SlotValidity_Check, g_u32(ctx, SMALL_DATA(SD_SAVE_IMAGE)));
        result = ctx->gpr[3] == 0 ? CARD0_ALL_EMPTY : CARD0_SLOTS_IN_USE;
    }
done:
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x10);
}

/* PSO3_LoadPvmFileTls (original: 0x800FD360, 117 instructions, frame 0x40).
 * Loads a .pvm texture archive by name: waits for the file server, reads the whole file into a
 * temporary buffer (heap block when larger than 0x37000 bytes, else the tmp buffer pool), parses
 * the header (count n at +4, flags at +8), allocates the texture list object (n * 0x2C + 8 bytes),
 * fills its n entries (0x20 bytes each, name 0x1C bytes when flag bit 0) skipping the optional
 * fields the flags say, and uploads the textures to GX.
 * Args: r3 = file name. Result r3 = texture list or 0 when the file is empty / has no textures.
 * Host effect: file reads, GX upload; waits in Frame_RunForever. */
void port_LoadPvmFileTls(CPUState* ctx) {
    const u32 name = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x40);
    const u32 hdr = sp + STK_PVM_HEADER;
    u32 heap = 0, buf, result = 0;
    /* let the file server finish what it is doing */
    guest_call(ctx, K_scrb_Frame_RunForever);
    const s32 size = (s32)guest_call(ctx, K_scrb_File_GetSizeImpl, name);
    if (size <= 0) {
        /* missing / empty file: log it and return 0 */
        guest_call(ctx, K_scrb_Nop, K_scrb_STR_PvmMissing, name);
        ctx->gpr[3] = 0;
        port_frame_leave(ctx, 0x40);
        return;
    }
    /* round the size up to whole 2048-byte sectors, pick a heap block or the tmp buffer pool */
    const s32 bytes = (s32)((u32)((size + 0x7FF) >> 11) << 11);
    if (bytes > PVM_TMPBUF_MAX) {
        heap = guest_call(ctx, K_scrb_SysAlloc2, (u32)bytes);
        buf = heap;
    } else {
        buf = guest_call(ctx, K_scrb_TmpBuf_Alloc, K_scrb_KEY_PvmBuf);
    }
    /* read the file, then byte-swap and parse the header (returns the texture count) */
    guest_call(ctx, PSO3_TGStream_gsSctLoadFile, name, buf);
    const s32 count = (s32)guest_call(ctx, PSO3_ByteSwap32And16Alt10, buf, hdr);
    if (count != 0) {
        /* texture list: count, pointer table at +8, then the 0x20-byte entries */
        const u32 list = guest_call(ctx, PSO3_Global_InvokeSlot2_Thunk, 1, (u32)count * TLS_PER_TEX + TLS_FIRST);
        g_w32(ctx, list + TLS_COUNT, (u32)count);
        g_w32(ctx, list, list + TLS_FIRST);
        u32 slot = list + TLS_FIRST;                       /* count 12-byte pointer records */
        u32 entry = slot + (u32)count * TLS_PTR_REC;      /* then the 0x20-byte entries */
        for (s32 i = 0; i < count; i++, slot += TLS_PTR_REC, entry += TLS_ENTRY) {
            g_w32(ctx, slot, entry);
            const u32 flags = g_u16(ctx, hdr + PVMH_FLAGS);
            g_w32(ctx, SMALL_DATA(SD_PVM_TEX_COUNTER), g_u32(ctx, SMALL_DATA(SD_PVM_TEX_COUNTER)) + 2);
            if (flags & PVMF_NAME) {
                guest_call(ctx, PSO3_Nj_MemCopyViaThunk, entry, PVM_NAME_LEN);
                g_w8(ctx, entry + PVM_NAME_LEN, 0);
            }
            /* the other optional fields only advance the counter */
            if (g_u16(ctx, hdr + PVMH_FLAGS) & PVMF_OPT_2) g_w32(ctx, SMALL_DATA(SD_PVM_TEX_COUNTER), g_u32(ctx, SMALL_DATA(SD_PVM_TEX_COUNTER)) + 2);
            if (g_u16(ctx, hdr + PVMH_FLAGS) & PVMF_OPT_4) g_w32(ctx, SMALL_DATA(SD_PVM_TEX_COUNTER), g_u32(ctx, SMALL_DATA(SD_PVM_TEX_COUNTER)) + 2);
            if (g_u16(ctx, hdr + PVMH_FLAGS) & PVMF_OPT_8) g_w32(ctx, SMALL_DATA(SD_PVM_TEX_COUNTER), g_u32(ctx, SMALL_DATA(SD_PVM_TEX_COUNTER)) + 4);
        }
        /* upload the textures to GX */
        guest_call(ctx, K_scrb_Gvr_UploadToGX, buf, list);
        result = list;
    }
    /* release the file buffer (heap block or pool buffer) */
    if (heap != 0) guest_call(ctx, K_scrb_SysFreeIfNotNull, heap);
    else guest_call(ctx, K_scrb_TmpBuf_ReleaseByKey, K_scrb_KEY_PvmBuf);
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x40);
}

/* PSO3_Jingle_StopAndRestoreBgm (original: 0x80130C08, 17 ins).
 * While a jingle plays (r13-0x5088 != 0): stops voice B (ADXT_Stop), clears the flag and resets the
 * volumes. */
void port_Jingle_StopAndRestoreBgm(CPUState* ctx) {
    if (g_u32(ctx, SMALL_DATA(SD_JINGLE_ACTIVE)) != 0) {
        /* second entry of the ADX voice table = the jingle voice */
        guest_call(ctx, SDK_ADXT_Stop, g_u32(ctx, K_scrc_AdxTable + 4));
        g_w32(ctx, SMALL_DATA(SD_JINGLE_ACTIVE), 0);
        guest_call(ctx, PSO3_Sound_ResetVolumes);
    }
}

/* PSO3_Task_UpdateWithLayerMask (original: 0x80133E70, 46 ins, frame 0x20).
 * Arg r3 = the task. When the layer mask (r13-0x5028) changed since last frame (r13-0x5024), walks the
 * layer objects of the root list in order: bit n of the mask set -> object n gets flag 8 set, else
 * cleared; stores the mask as the new one. Then clears r13-0x78F8, marks the task as updating
 * (flags +0x1C |= 1), updates its children, clears the bit again and sets flag 0x80. */
void port_Task_UpdateWithLayerMask(CPUState* ctx) {
    const u32 task = ctx->gpr[3];
    /* apply the layer mask to the layer objects when it changed */
    if (g_u32(ctx, SMALL_DATA(SD_LAYER_MASK)) != g_u32(ctx, SMALL_DATA(SD_LAYER_MASK_OLD))) {
        u32 bit = 1;
        for (u32 layer = g_u32(ctx, K_scrc_ObjLayerList + TOBJ_CHILD); layer != 0; layer = g_u32(ctx, layer + TOBJ_NEXT)) {
            if ((g_u32(ctx, SMALL_DATA(SD_LAYER_MASK)) & bit) != 0)
                guest_call(ctx, PSO3_TObjControl_SetFlag8, layer);
            else
                guest_call(ctx, PSO3_TObjControl_ClearFlag8, layer);
            bit <<= 1;
        }
        g_w32(ctx, SMALL_DATA(SD_LAYER_MASK_OLD), g_u32(ctx, SMALL_DATA(SD_LAYER_MASK)));
    }
    g_w32(ctx, G_GAME_DRAW_LINE_CTRL, 0);
    /* update the children while the task is flagged as updating, then mark it as updated */
    g_w32(ctx, task + TASK_FLAGS, g_u32(ctx, task + TASK_FLAGS) | TASKF_UPDATING);
    guest_call(ctx, PSO3_TObject_UpdateChildren_801347B0, task);
    g_w32(ctx, task + TASK_FLAGS, g_u32(ctx, task + TASK_FLAGS) & ~(u32)TASKF_UPDATING);
    g_w32(ctx, task + TASK_FLAGS, g_u32(ctx, task + TASK_FLAGS) | TASKF_UPDATED);
}

/* PSO3_TMainTask_Render2 (original: 0x80133F28, 48 ins, frame 0x20).
 * Arg r3 = the task. Second render pass: marks the shadow layer object (r13-0x503C) bit 0x100, sets
 * up the shadow projection and light, refreshes the per-layer bit 0x100 from the render mask
 * (r13-0x5018 / -0x5014, bit set -> cleared flag, else set), then draws the children with the opaque
 * Z state, renders the shadow texture, clears the flag on the shadow layer and draws its children.
 * HOST EFFECTS: draws (GX). */
void port_TMainTask_Render2(CPUState* ctx) {
    const u32 task = ctx->gpr[3];
    /* shadow layer object: flag 0x100, shadow projection and light */
    guest_call(ctx, PSO3_Object_Set4Bit100, g_u32(ctx, G_GAME_OBJ_ROOT_F));
    guest_call(ctx, PSO3_Shadow_SetupProjectionAndLight);
    /* refresh flag 0x100 on every layer from the render mask when it changed */
    if (g_u32(ctx, SMALL_DATA(SD_RENDER_MASK)) != g_u32(ctx, SMALL_DATA(SD_RENDER_MASK_OLD))) {
        u32 bit = 1;
        for (u32 layer = g_u32(ctx, K_scrc_ObjLayerList + TOBJ_CHILD); layer != 0; layer = g_u32(ctx, layer + TOBJ_NEXT)) {
            if ((g_u32(ctx, SMALL_DATA(SD_RENDER_MASK)) & bit) != 0)
                guest_call(ctx, PSO3_TMainTask_ClearFlag100, layer);
            else
                guest_call(ctx, PSO3_Object_Set4Bit100, layer);
            bit <<= 1;
        }
        g_w32(ctx, SMALL_DATA(SD_RENDER_MASK_OLD), g_u32(ctx, SMALL_DATA(SD_RENDER_MASK)));
    }
    /* draw the task's children with the opaque Z state, then render the shadow texture */
    guest_call(ctx, PSO3_Gfx_SetOpaqueZState);
    guest_call(ctx, PSO3_Nj_SetModel_8009EDC8, 1);                            /* PSO3_Nj_SetModel(1) */
    guest_call(ctx, PSO3_RenderState_Save);
    guest_call(ctx, PSO3_TObject_RenderChildrenPass2_801346F0, task);
    guest_call(ctx, PSO3_Shadow_RenderToTexture);
    /* finally draw the shadow layer's own children with its flag cleared */
    guest_call(ctx, PSO3_TMainTask_ClearFlag100, g_u32(ctx, G_GAME_OBJ_ROOT_F));
    guest_call(ctx, PSO3_TObject_RenderChildrenPass2_801346F0, g_u32(ctx, G_GAME_OBJ_ROOT_F));
    guest_call(ctx, PSO3_RenderState_Restore);
}

/* PSO3_TTecCtrl_Update (original: 0x80138FB4, 10 ins). Clears the byte at r13-0x5010 and the 4-byte
 * record at r13-0x7848 (PSO3_Record_Clear4B). */
void port_TTecCtrl_Update(CPUState* ctx) {
    g_w8(ctx, SMALL_DATA(SD_TEC_FLAG), 0);
    guest_call(ctx, PSO3_Record_Clear4B);
}

/* PSO3_WinParts_DrawAll (original: 0x8015EDF4, 36 ins, frame 0x20).
 * Args: r3 = window, r4 = parts list {count, array of part objects}. Draws every part (virtual call:
 * (*(part + 8))[slot 3](part)) unless the window's alpha-like value (s32 at +0x60) is below the
 * r2-0x5EA0 limit (f32 7.5) while bit 0x2000 of the state word +0x30 is clear. HOST EFFECT: draws. */
void port_WinParts_DrawAll(CPUState* ctx) {
    const u32 win = ctx->gpr[3], list = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x20);
    bool draw = true;
    /* too faint (alpha below 7.5) and not forced: skip the whole list */
    if ((g_u32(ctx, win + WINDOW_STATE) & WINDOW_STATE_ALWAYS_DRAW) == 0) {
        const f64 alpha = sc_bias_s(ctx, sp + 8, g_u32(ctx, win + WINDOW_ALPHA));
        if (alpha < sc_pl(ctx, -0x5EA0)) draw = false;
    }
    if (draw) {
        u32 count = g_u32(ctx, list + PARTLIST_COUNT);
        u32 part_ptr = g_u32(ctx, list + PARTLIST_ARRAY);
        while (count != 0) {
            /* call the part's draw method (vtable slot 3) */
            const u32 part = g_u32(ctx, part_ptr);
            const u32 table = g_u32(ctx, part + PART_VTABLE);
            guest_call(ctx, g_u32(ctx, table + VTBL_DRAW), part);
            part_ptr += 4;
            count--;
        }
    }
    port_frame_leave(ctx, 0x20);
}
