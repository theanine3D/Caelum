/* file.c - sys: 42 port(s), split out of hand_scra.c, hand_scrb.c, hand_scrc.c, hand_scrd.c, render_draw.c; the original headers are in
 * caelum/port/_split_done/. See port.h for the rules of a port. */

#include "port.h"

#include "layout.h"

/* small-data globals: the character card file and the screen.bin buffers */
#define CARD_CHAR_SLOT    G_CARD_CHAR_SLOT   /* selected character slot 0..7 */
#define CARD_CHAR_STATE   SMALL_DATA(-0x53F8)   /* character read state (8 = read started) */
#define CARD_PUMPING      SMALL_DATA(-0x53C8)   /* 1 while the card op state machine is pumped */
#define CARD_CHAR_IMAGE   G_CARD_CHAR_IMAGE   /* decrypted character image */
#define CARD_FILE_BUF     G_CARD_FILE_BUF   /* raw card file buffer */
enum { CARDFILE_HEADER_SIZE = 0x2048, CRYPT_SEEDS_STEP = 0x4 };   /* card file header before the system data; second crypt seed word */
#define CARD_READ_SIZE    G_CARD_READ_SIZE   /* bytes of the card read */
#define SCREENBIN_LOADED  SMALL_DATA(-0x5D28)   /* nonzero once screen.bin is decoded */
#define SCREENBIN_BUF     SMALL_DATA(-0x5D34)   /* decoded screen.bin buffer */
#define SCREENBIN_PIXELS  SMALL_DATA(-0x5D30)   /* pixel buffer */
#define SCREENBIN_HALF    SMALL_DATA(-0x5D36)   /* s16 cleared on load */
#define SCREENBIN_FILE    SMALL_DATA(-0x7FA4)   /* file handle / name of screen.bin */
#define SCREENBIN_BYTES        0x1818Cu         /* size of the screen.bin buffer */
#define SCREENBIN_PIXEL_BYTES  0x1E000u         /* size of the pixel buffer */
#define CHAR_TIME_RECORD  G_CHAR_TIME_RECORD           /* calendar time stamp of the character read */
#define KEY_FILE_TMP      G_KEY_FILE_TMP           /* tmp-buffer key of the small-file read buffer */
#define FILE_SMALL_MAX    0x37000               /* files up to this size are read whole */
#define GVR_UNPACK_BYTES  0x200000u             /* buffer a gvr is decompressed into */
#define KEY_FRAMECOPY_TMP G_KEY_FRAMECOPY_TMP           /* tmp-buffer key of the frame-copy buffer */
#define GVR_FRAMECOPY_NAME G_GVR_FRAMECOPY_NAME          /* base name of the frame-copy gvr */
#define FRAMECOPY_TEXLIST G_FRAMECOPY_TEXLIST           /* texture list of that gvr */


  /* fixed buffer a partial sector is read into */

/* small-data globals */
#define SCRB_FS_TASK      G_SCRB_FS_TASK   /* current task record or 0 */

#define SCRB_FS_STATE     G_SCRB_FS_STATE   /* file server state 0..5 */

#define SCRB_FS_HANDLE    G_SCRB_FS_HANDLE   /* open ADXF handle */

#define SCRB_FS_SECTORBUF SMALL_DATA(-0x5BF0)   /* one-sector read buffer */

#define SCRB_FS_GVRBUF    SMALL_DATA(-0x5BE0)   /* tmp buffer a gvr is read into */

#define SCRB_ST_NAME      SMALL_DATA(-0x5C28)   /* name of the file being read */

#define SCRB_AFS_COUNT    SMALL_DATA(-0x5B80)

#define SCRB_AFS_HANDLE   SMALL_DATA(-0x5B84)   /* handle of the AFS archive, 0 = none */

#define SCRB_STREAM_BUF   SMALL_DATA(-0x5B88)

#define SCRB_STREAM_SIZE  SMALL_DATA(-0x5B68)   /* size of the file being streamed */

#define SCRB_STREAM_POS   SMALL_DATA(-0x5B70)   /* read position inside the stream buffer */

#include <stdlib.h>

#include <stdio.h>

/* register-level float ops, lanes as the recompiler sets them (single ops: both; fmr / fneg: ps0) */
#define R_LFS(d, a)        set_both(ctx, d, (f64)g_f32(ctx, a))

#define R_STFS(s, a)       st_f32(ctx, a, (f32)ctx->fpr[s])

/* ---- callees (file-local constants) ---- */
static const u32 K_Nop              = PSO3_Nop;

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

/* ---- libc / heap / generic game functions ---- */
static const u32 K_scrb_sprintf        = SDK_sprintf;

static const u32 K_scrb_memset         = SDK_memset;

static const u32 K_scrb_strncpy        = SDK_strncpy;

static const u32 K_scrb_strcmp         = SDK_strcmp;

static const u32 K_scrb_strcat         = SDK_strcat;

static const u32 K_scrb_Heap_Alloc     = PSO3_Heap_Alloc_80134514;

  /* (size) -> block or 0 */
static const u32 K_scrb_SysFree        = PSO3_SysFree_8002C634;

  /* (p) */
static const u32 K_scrb_SysFreeIfNotNull = PSO3_SysFreeIfNotNull_8002C674;

/* (p) */
static const u32 K_scrb_SysAlloc2      = PSO3_SysAlloc2_8002C6BC;

  /* (size) -> block */
static const u32 K_scrb_OperatorNew    = PSO3_OperatorNew_800A5494;

  /* (size) */
static const u32 K_scrb_OperatorDelete = PSO3_OperatorDelete_800A546C;

  /* (this, parent) */
static const u32 K_scrb_TObject_DeleteChildren = PSO3_TObject_DeleteChildren_801348F0;

 /* (list head) */
static const u32 K_scrb_TmpBuf_Alloc   = PSO3_TmpBuf_Alloc;

  /* (key string) -> buffer or 0 */
static const u32 K_scrb_TmpBuf_ReleaseByKey = PSO3_TmpBuf_ReleaseByKey;

 /* (key string) */
static const u32 K_scrb_Nj_MemCopy     = PSO3_Nj_MemCopy_8038CED4;

  /* (dst, src, bytes) */
static const u32 K_scrb_Nj_MemCopy4    = 0x8038CF18u;

  /* (dst, src, words) */
static const u32 K_scrb_Nj_MemCopy2    = 0x8038CEF4u;

  /* (dst, src, halfwords) */

/* ---- file / ADX functions ---- */
static const u32 K_scrb_ADXF_Open      = SDK_ADXF_Open;

  /* (name, 0) -> handle or 0 */
static const u32 K_scrb_ADXF_Close     = SDK_ADXF_Close;

  /* (handle) */
static const u32 K_scrb_ADXF_ReadNw    = SDK_ADXF_ReadNw;

  /* (handle, sectors, dest) */
static const u32 K_scrb_ADXF_StopNw    = SDK_ADXF_StopNw;

  /* (handle) */
static const u32 K_scrb_ADXF_GetStat   = SDK_ADXF_GetStat;

  /* (handle) -> 3 = read finished, 1 = idle */
static const u32 K_scrb_ADXF_Seek      = SDK_ADXF_Seek;

  /* (handle, sector, 0) */
static const u32 K_scrb_ADXF_GetFsizeByte = SDK_ADXF_GetFsizeByte;

 /* (handle) -> bytes */
static const u32 K_scrb_File_LoadDecrypt = PSO3_File_LoadDecrypt;

/* (name, &size_out) -> buffer */
static const u32 K_scrb_PRS_Decompress = PSO3_PRS_Decompress;

  /* (src, dst) */
static const u32 K_scrb_PRS_DecompressBounded = PSO3_PRS_DecompressBounded;

 /* (src, dst, size) -> bytes */
static const u32 K_scrb_Gvr_UploadToGX = PSO3_Gvr_UploadToGX_8038C7E0;

  /* (gvr data, texture list) */
static const u32 K_scrb_Bml_LoadExec   = PSO3_Bml_LoadExec;

 /* () one frame */
static const u32 K_scrb_Frame_RunForever = PSO3_Frame_RunForever;

static const u32 K_scrb_TaskList_PopFront = PSO3_TaskList_PopFront;

static const u32 K_scrb_TaskList_PopFront_Thunk = PSO3_TaskList_PopFront_Thunk;

static const u32 K_scrb_ADXF_Close_Thunk = PSO3_ADXF_Close_Thunk;

/* () close handle at SMALL_DATA(-0x5BEC) */
static const u32 K_scrb_Stub_Nop       = PSO3_Stub_Nop_FF;

static const u32 K_scrb_Nop            = PSO3_Nop;

  /* debug print stub (format) */
static const u32 K_scrb_Loader_WaitIdleFrames = PSO3_Loader_WaitIdleFrames;

static const u32 K_scrb_SceneInit_IsAborted = PSO3_SceneInit_IsAborted;

static const u32 K_scrb_GetGlobal5DDC  = PSO3_GetGlobal5DDC_8001B7E0;

static const u32 K_scrb_MaxDiffZero    = PSO3_MaxDiffZero;

static const u32 K_scrb_Frame_UpdateAndRender_Thunk = PSO3_Frame_UpdateAndRender_Thunk;

static const u32 K_scrb_Str_CompareThunk = PSO3_Str_CompareThunk;

static const u32 K_scrb_File_GetSizeByName2 = PSO3_File_GetSizeByName2;

static const u32 K_scrb_File_GetSizeImpl = PSO3_File_GetSizeImpl;

static const u32 K_scrb_File_ReadImpl  = PSO3_File_ReadImpl;

static const u32 K_scrb_TGStream_Sub1  = PSO3_TGStream_Sub1;

static const u32 K_scrb_TGStream_Sub2  = PSO3_TGStream_Sub2;

static const u32 K_scrb_ADXF_ReadSectorsBlocking = PSO3_ADXF_ReadSectorsBlocking;

static const u32 K_scrb_Object_ResetGlobal = PSO3_Object_ResetGlobal;

static const u32 K_scrb_Record_ApplyPointerRelocs = PSO3_Record_ApplyPointerRelocs;

static const u32 K_scrb_Object_CtorThunk17 = PSO3_Object_CtorThunk17;

static const u32 K_scrb_Object_CtorThunk26 = PSO3_Object_CtorThunk26;

static const u32 K_scrb_RelFile_ApplyRelocations = PSO3_RelFile_ApplyRelocations;

static const u32 K_scrb_TFileEntry_Dtor = PSO3_TFileEntry_Dtor;

static const u32 K_scrb_ItemBuff_Create = PSO3_ItemBuff_Create;

static const u32 K_scrb_ItemBuff_Release = PSO3_ItemBuff_Release;

static const u32 K_scrb_File_Read      = PSO3_File_Read_8004D528;

static const u32 K_scrb_AllocZeroCopy  = PSO3_AllocZeroCopy;

/* ---- addresses ---- */
static const u32 K_scrb_STR_Pr2Fmt     = G_STR_PR2_FMT;

  /* sprintf format of the first archive file */
static const u32 K_scrb_STR_Pr3Fmt     = G_STR_PR3_FMT;

  /* sprintf format of the second archive file */
static const u32 K_scrb_KEY_GvrBuf     = G_KEY_GVR_BUF;

  /* tmp-buffer key of the gvr upload buffer */
static const u32 K_scrb_KEY_StreamBuf  = G_KEY_STREAM_BUF;

  /* tmp-buffer key of the stream buffer */
static const u32 K_scrb_STR_DbgNoMem   = G_STR_DBG_NO_MEM;

  /* tmp-buffer key of the item buffer */
static const u32 K_scrb_RelFileList    = G_REL_FILE_LIST;

  /* 3 x {char* letters, s32 length, void(*fn)()} */
static const u32 K_scrb_AfsEntries     = G_AFS_ENTRIES;

  /* 0x30-byte AFS entry records */
static const u32 K_scrb_TailBuf        = 0x80001800u;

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

static const u32 K_scrb_FileCache_ReleaseByOwner = PSO3_FileCache_ReleaseByOwner;

/* light state record at K_scrb_LightState */
enum {
    TLIGHT_DIR = 0x00,        /* normalised direction vector (3 floats) */
    TLIGHT_DIR2 = 0x0C,       /* direction vector used for the GX / Nj light (3 floats) */
    TLIGHT_B = 0x18,          /* 3 floats copied from source +0x18 */
    TLIGHT_COLOR = 0x28,      /* light colour r,g,b (3 floats) */
    TLIGHT_C = 0x38,          /* 3 floats copied from source +0x38 */
};

/* ======================================================================================
 * Section 4: vectors, movie object, battle / game-data helpers, keyboard text, pad state
 * (0x8009F624..0x800C9FE0)
 * ====================================================================================== */

static const u32 K_scrb_SysAlloc           = PSO3_SysAlloc_8002C654;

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

static const u32 K_scrb_MemCard_FinishAndClose = PSO3_MemCard_FinishAndClose;

static const u32 K_scrb_MemCard_OpenByName = PSO3_MemCard_OpenByName;

  /* (channel, name, flag) -> 0 on success */
static const u32 K_scrb_MemCard_ReadFile   = PSO3_MemCard_ReadFile;

  /* (channel, name, size) */
static const u32 K_scrb_MemCard_GetOpState = PSO3_MemCard_GetOpState;

static const u32 K_scrb_GetGlobalByte5E38  = PSO3_GetGlobalByte5E38;

static const u32 K_scrb_Global_Set4AEC     = PSO3_Global_Set4aec;

static const u32 K_scrb_Global_Set53C4     = PSO3_Global_Set53c4;

static const u32 K_scrb_STR_CardChar       = G_CF_FILE_REC;

  /* cipher state used for save files */
static const u32 K_scrb_CryptSeeds         = G_CRYPT_SEEDS;

  /* two seed words (+0, +4) */
static const u32 K_scrb_CRC32              = PSO3_CRC32;

  /* (buffer, bytes) */
static const u32 K_scrb_GetGlobal5404_Field118 = PSO3_GetGlobal5404_Field118;

static const u32 K_scrb_CharFile_BytesGC   = 0xE28Cu;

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

/* SE record flag bits (word at +0 of a 0x28-byte record) */
enum {
    SE_F_PLAYING_BIT = 0x00000200,    /* cleared at the start of each update */
    SE_F_KEYED       = 0x00000400,    /* the channel has been started */
    SE_F_RETRIGGER   = 0x00001000,    /* kick it again while the countdown runs */
    SE_COUNTDOWN     = 0x18,          /* s16 frames left */
    SE_HANDLE        = 0x08           /* the voice handle / pointer */
};

   /* (size) -> block or 0 */
static const u32 K_scrc_SysHeap_Free  = PSO3_SysHeap_Free_8038CFEC;

   /* (p) */
static const u32 K_scrc_SysHeap_Alloc = PSO3_SysHeap_Alloc_8038CF94;

   /* (size) -> block */
static const u32 K_scrc_sprintf       = SDK_sprintf;

static const u32 K_scrc_PRS_Decompress = PSO3_PRS_Decompress;

  /* (src, dst) */
static const u32 K_scrc_Gvr_UploadToGX = PSO3_Gvr_UploadToGX_8038C7E0;

   /* () */
static const u32 K_scrc_STR_PvmPath   = G_STR_PVM_PATH;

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

enum { AE_LAYER_VTABLE = VTABLE_TAeLayer, AE_CLIP_VTABLE = 0x8047B8C4, AE_OBJ_VTABLE = VTABLE_TAeObject };

static const u32 K_Struct24_ClearFloats = PSO3_Struct24_ClearFloats;

static const u32 K_Random_StepLfsr     = PSO3_Random_StepLfsr;

   /* the PRS control-bit reader */
static const u32 K_Mem_CopyThunk2      = PSO3_Mem_CopyThunk2;

   /* -> address of the next output byte */
static const u32 K_Stream_ReadByteAdvance = PSO3_Stream_ReadByteAdvance_80316AE8;

static const u32 K_Buffer_ReadByte     = PSO3_Buffer_ReadByte;

   /* (this, absolute position) */
static const u32 K_Object_Clear10      = PSO3_Object_Clear10;

static const u32 K_memcpy              = SDK_memcpy;

/* shared tail of ReadAndCloseA / B: the selected character slot (signed byte global 5E38) goes to
 * CARD_CHAR_SLOT; when the three save objects exist, the card op state equals `want_state`, and the
 * slot is 0..7: finish the card op, start the async character read, and on success set state 8 and
 * stamp the time record at 0x804A7D1C. Result = 0xFFFF0000 when skipped, else the failing value. */
static u32 scrb_char_read_and_close(CPUState* ctx, u32 want_state) {
    const s32 slot = (s8)guest_call(ctx, K_scrb_GetGlobalByte5E38);
    g_w32(ctx, CARD_CHAR_SLOT, (u32)slot);
    u32 result = 0xFFFF0000u;
    if (g_u32(ctx, G_SAVE_IDENTITY_COPY_8057CB10) != 0 && g_u32(ctx, G_SAVE_GAMEDATA_COPY_8057CB14) != 0 && g_u32(ctx, G_SAVE_BLOCK_A_8057CB08) != 0 &&
        guest_call(ctx, K_scrb_MemCard_GetOpState) == want_state) {
        const s32 s = g_s32(ctx, CARD_CHAR_SLOT);
        if (s >= 0 && s <= 7) {
            result = guest_call(ctx, K_scrb_MemCard_FinishAndClose, (u32)s);
            if (result == 0) {
                result = guest_call(ctx, PSO3_CharFile_AsyncRead);                 /* CharFile_AsyncRead */
                if (result == 0) {
                    g_w32(ctx, CARD_CHAR_STATE, 8);
                    guest_call(ctx, PSO3_GetCalendarTime, CHAR_TIME_RECORD);        /* GetCalendarTime */
                }
            }
        }
    }
    return result;
}

/* run the card operation state machine until it is idle (CARD_PUMPING marks "pumping") */
static void scrb_pump_card_ops(CPUState* ctx) {
    for (;;) {
        const u32 state = guest_call(ctx, K_scrb_MemCard_GetOpState);
        if (state == 0) break;
        guest_call(ctx, PSO3_MemCard_OpStateMachine_8011A13C, state);                           /* MemCard_OpStateMachine */
    }
}

static u32 rd(CPUState* ctx, u32 a) { return mem_read32(ctx, a); }

static void set_both(CPUState* ctx, u32 r, f64 v) { ctx->fpr[r] = v; ctx->ps1[r] = v; }

static void st_f32(CPUState* ctx, u32 a, f32 v) { union { f32 f; u32 u; } x = { v }; mem_write32(ctx, a, x.u); }

/* TBinModel / BML model fields */
enum { BINMODEL_ARENA = 0x424, BINMODEL_ARENA_USED = 0x428, BINMODEL_MOTIONS = 0x434 };
/* stack slots */
enum { STK_CHUNK_SIZE = 8, STK_MOTION_SLOT = 0xC };
enum { STK_DEC_SIZE = 8, STK_DEC_STREAM = 0xC, STK_DEC_CRYPT = 0x38 };
/* first sector of an encrypted, PRS-packed data file: unpacked size, V2 crypt key, then the data at +8 */
enum { ENCHDR_UNPACKED_SIZE = 0, ENCHDR_CRYPT_KEY = 4 };
enum { STK_STREAM = 8 };
enum { STK_PATH = 0x0C, STK_PATH_SIZE = 8 };
enum { STK_RELFILE = 8, STK_RELFILE_DATA = 0x24, STK_RELFILE_SIZE = 0x28 };
/* file record built by AllocZeroCopy (0x3C bytes) */
enum { RELREC_DATA = 0x1C, RELREC_SIZE = 0x20, RELREC_NAME = 0x28 };
/* RelPrsFile object */
enum { RELPRS_DATA = 0x00, RELPRS_ROOT = 0x04 };
/* StructD2C8 sub-arrays */
enum { D2C8_ARRAY_A = 4, D2C8_ARRAY_B = 0xD2C4 };
/* PRS decoder object (0x30 bytes) */
enum { PRSOBJ_SRC_START = 0x00, PRSOBJ_SRC_CUR = 0x04, PRSOBJ_DST2 = 0x0C, PRSOBJ_TAIL_BUF = 0x10,
       PRSOBJ_DST = 0x14, PRSOBJ_SRC = 0x18, PRSOBJ_TAIL_LEN = 0x1C, PRSOBJ_ARG_B = 0x28, PRSOBJ_END = 0x2C };

/* 0x8001B880 PSO3_TBinModel_ParseChunkInArena (35 instructions): parse one Nj chunk of a model.
 * r3 = model, r4/r5/r6 = chunk arguments. When the model has an arena (model+0x424) the chunk is
 * relocated into it at model+0x428 and the cursor advances by the chunk size rounded up to 32 (size
 * written back by the callee into a local). Otherwise Nj_ParseChunk is used. Returns the parsed object. */
void port_TBinModel_ParseChunkInArena(CPUState* ctx) {
    const u32 model = ctx->gpr[3], a = ctx->gpr[4], b = ctx->gpr[5], c = ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0x20);
    /* a model with an arena: relocate the chunk into it and advance the cursor, else plain parse */
    const u32 arena = g_u32(ctx, model + BINMODEL_ARENA);
    if (arena != 0) {
        const u32 dst = arena + g_u32(ctx, model + BINMODEL_ARENA_USED);
        guest_call(ctx, PSO3_NjChunk_LoadAndRelocate, a, b, c, dst, sp + STK_CHUNK_SIZE);       /* NjChunk_LoadAndRelocate(..., &size) */
        const u32 size = (((g_u32(ctx, sp + STK_CHUNK_SIZE) >> 5) + 1) << 5);
        g_w32(ctx, sp + STK_CHUNK_SIZE, size);
        g_w32(ctx, model + BINMODEL_ARENA_USED, g_u32(ctx, model + BINMODEL_ARENA_USED) + size);
        ctx->gpr[3] = dst;
    } else {
        guest_call(ctx, PSO3_Nj_ParseChunk_8038CA84, a, b, c);                     /* Nj_ParseChunk */
    }
    port_frame_leave(ctx, 0x20);
}

/* 0x8001C4D8 PSO3_Bml_RegisterMotion (32 instructions): parse a motion chunk into slot `idx` of the
 * model's 8-byte-entry table (model+0x434). r3 = model, r4 = slot, r5 = chunk. Returns 1 on success;
 * on failure the slot's second word stays 0, a debug print is made and 0 is returned. */
void port_Bml_RegisterMotion(CPUState* ctx) {
    const u32 model = ctx->gpr[3], idx = ctx->gpr[4], chunk = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x20);
    /* clear the slot's second word, then parse the chunk; store the result there on success */
    const u32 off = idx << 3;
    g_w32(ctx, g_u32(ctx, model + BINMODEL_MOTIONS) + off + 4, 0);
    g_w32(ctx, sp + STK_MOTION_SLOT, 0);
    const u32 r = guest_call(ctx, PSO3_TBinModel_ParseChunkInArena, model, chunk, sp + STK_MOTION_SLOT, sp + STK_CHUNK_SIZE);   /* ParseChunkInArena */
    if (r == 0) {
        guest_call(ctx, K_Nop, G_STR_LOAD_BIN_MOTION_SUB_ILLEGAL_FORMAT);
        ctx->gpr[3] = 0;
    } else {
        g_w32(ctx, g_u32(ctx, model + BINMODEL_MOTIONS) + off + 4, r);
        ctx->gpr[3] = 1;
    }
    port_frame_leave(ctx, 0x20);
}

/* 0x8002546C PSO3_Struct50_CopyRows (22 instructions): r3 = dst, r4 = src. Calls Struct_CopyWordD(dst,
 * src), then copies the words at +4 .. +0x50 (20 words, read in pairs). Returns dst. */
void port_Struct50_CopyRows(CPUState* ctx) {
    const u32 dst = ctx->gpr[3], src = ctx->gpr[4];
    guest_call(ctx, PSO3_Struct_CopyWordD, dst, src);
    for (u32 k = 0; k < 10; k++) {
        const u32 a = g_u32(ctx, src + 8 * k + 4);
        const u32 b = g_u32(ctx, src + 8 * k + 8);
        g_w32(ctx, dst + 8 * k + 4, a);
        g_w32(ctx, dst + 8 * k + 8, b);
    }
    ctx->gpr[3] = dst;
}

/* 0x8002B214 PSO3_ScreenBin_Free (22 instructions): clear the "loaded" word (r13-0x5D28), free the
 * decoded buffer (r13-0x5D34), release the screen texture, free the pixel buffer (r13-0x5D30). */
void port_ScreenBin_Free(CPUState* ctx) {
    u32 p = g_u32(ctx, SCREENBIN_BUF);
    g_w32(ctx, SCREENBIN_LOADED, 0);
    ctx->gpr[3] = p;
    if (p != 0) {
        guest_call(ctx, PSO3_SysHeap_Free_8038CFEC, p);                /* SysHeap_Free */
        g_w32(ctx, SCREENBIN_BUF, 0);
    }
    guest_call(ctx, PSO3_Nj_ReleaseTexture_Thunk7);                       /* Nj_ReleaseTexture_Thunk7 */
    p = g_u32(ctx, SCREENBIN_PIXELS);
    ctx->gpr[3] = p;
    if (p != 0) {
        guest_call(ctx, PSO3_SysHeap_Free_8038CFEC, p);
        g_w32(ctx, SCREENBIN_PIXELS, 0);
    }
}

/* 0x8002B26C PSO3_ScreenBin_Load (48 instructions): allocate the 0x1E000-byte pixel buffer
 * (r13-0x5D30), clear the half at r13-0x5D36, create the frame-copy texture, allocate and clear
 * the 0x1818C-byte screen.bin buffer (r13-0x5D34) and, when the file (handle r13-0x7FA4) fits,
 * read it through the file reader and copy it into that buffer. */
void port_ScreenBin_Load(CPUState* ctx) {
    g_w32(ctx, SCREENBIN_LOADED, 0);
    const u32 pix = guest_call(ctx, PSO3_SysHeap_Alloc_8038CF94, SCREENBIN_PIXEL_BYTES);          /* SysHeap_Alloc */
    g_w32(ctx, SCREENBIN_PIXELS, pix);
    g_w16(ctx, SCREENBIN_HALF, 0);
    guest_call(ctx, PSO3_Gfx_CreateFrameCopyTex, 0);                                /* Gfx_CreateFrameCopyTex(0) */
    const u32 buf = guest_call(ctx, PSO3_SysHeap_Alloc_8038CF94, SCREENBIN_BYTES);
    g_w32(ctx, SCREENBIN_BUF, buf);
    if (buf != 0) guest_call(ctx, SDK_memset, buf, 0, SCREENBIN_BYTES);
    const s32 size = (s32)guest_call(ctx, PSO3_File_GetSize_8004D4B4, g_u32(ctx, SCREENBIN_FILE));   /* File_GetSize */
    if (size <= (s32)SCREENBIN_BYTES) {
        const u32 data = guest_call(ctx, PSO3_SetGlobal5C28_Call59138, g_u32(ctx, SCREENBIN_FILE));     /* read the file */
        if (data != 0) {
            const u32 dst = g_u32(ctx, SCREENBIN_BUF);
            if (dst != 0) guest_call(ctx, SDK_memcpy, dst, data, (u32)size);
            guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, data);                                     /* SysFreeIfNotNull */
        }
    }
}

/* 0x8004B060 PSO3_PRS_DecompressBounded (91 instructions): decompress a PRS stream. r3 = source,
 * r4 = destination, r5 = destination capacity. PRS: control bytes are read LSB first; bit 1 =
 * literal byte; 0,1 = long match (16-bit LE word: low 3 bits count - 2, or an extra byte count - 1
 * when they are 0; upper 13 bits = distance, minus 0x2000); 0,0 = short match (2 bits count - 2, one
 * byte distance, minus 0x100). A zero word ends the stream. Returns the number of bytes written,
 * or 0 when the output would exceed the capacity. */
void port_PRS_DecompressBounded(CPUState* ctx) {
    u32 src = ctx->gpr[3], dst = ctx->gpr[4];
    const u32 cap = ctx->gpr[5], start = dst;
    u32 ctrl = g_u8(ctx, src); src++;
    u32 bits = 9;
#define SC_NEXT_BIT(var) do { if (--bits == 0) { ctrl = g_u8(ctx, src); bits = 8; src++; } \
                              (var) = ctrl & 1u; ctrl >>= 1; } while (0)
    for (;;) {
        u32 flag;
        SC_NEXT_BIT(flag);
        if (flag == 1) {                                   /* literal */
            if (dst - start >= cap) { ctx->gpr[3] = 0; return; }
            g_w8(ctx, dst, g_u8(ctx, src));
            src++; dst++;
            continue;
        }
        SC_NEXT_BIT(flag);
        u32 from, count;
        if (flag == 1) {                                   /* long match */
            const u32 lo = g_u8(ctx, src), hi = g_u8(ctx, src + 1);
            src += 2;
            const u32 word = lo | (hi << 8);
            if (word == 0) { ctx->gpr[3] = dst - start; return; }
            from = (word >> 3) | 0xFFFFE000u;
            if ((lo & 7u) != 0) {
                count = (lo & 7u) + 2;
            } else {
                count = g_u8(ctx, src) + 1;
                src++;
            }
            from += dst;
        } else {                                           /* short match */
            u32 n = 0;
            for (int i = 0; i < 2; i++) {
                u32 b;
                SC_NEXT_BIT(b);
                n = (n << 1) | b;
            }
            count = n + 2;
            from = (0xFFFFFF00u | g_u8(ctx, src)) + dst;
            src++;
        }
        for (u32 i = 0; i < count; i++) {
            if (dst - start >= cap) { ctx->gpr[3] = 0; return; }
            g_w8(ctx, dst, g_u8(ctx, from));
            dst++; from++;
        }
    }
#undef SC_NEXT_BIT
}

/* 0x8004B1CC PSO3_PRS_Decompress (31 instructions): r3 = source, r4 = destination. Allocates a
 * 0x30-byte decoder object (SysAlloc + Object_InitAndClear), runs PRS_DecompressCore(obj, dst, src,
 * 0), frees the object and returns the core's result. When the allocation fails the result is the
 * caller's own r30 (never assigned in the original). */
void port_PRS_Decompress(CPUState* ctx) {
    const u32 src = ctx->gpr[3], dst = ctx->gpr[4];
    u32 result = ctx->gpr[30];
    u32 obj = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x30);
    if (obj != 0) obj = guest_call(ctx, PSO3_Object_InitAndClear, obj);
    if (obj != 0) result = guest_call(ctx, PSO3_PRS_DecompressCore, obj, dst, src, 0);
    if (obj != 0) guest_call(ctx, PSO3_SysFreeViaThunk, obj, 1);
    ctx->gpr[3] = result;
}

/* 0x8004CECC PSO3_File_LoadDecrypt (86 instructions): r3 = file name, r4 = pointer receiving the
 * decompressed size (may be 0). Loads an encrypted + PRS-compressed file and returns the
 * decompressed buffer (0 for an empty file). Small files (<= 0x37000 bytes, temporary buffer
 * enabled) are read whole into the temporary buffer and unpacked by Blob_DecryptDecompressAlt;
 * others are streamed: read the 8-byte header sector (size, key) through a TGStream, allocate the
 * output, read the file, decrypt (V2 cipher) and PRS-decompress. */
void port_File_LoadDecrypt(CPUState* ctx) {
    const u32 name = ctx->gpr[3], out_size = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x140);
    u32 result;
    const s32 fsize = (s32)guest_call(ctx, PSO3_File_GetSize_8004D4B4, name);          /* File_GetSize */
    if (fsize <= 0) {
        ctx->gpr[3] = 0;
        port_frame_leave(ctx, 0x140);
        return;
    }
    /* small file: read whole into the tmp buffer and unpack; big file: stream header, decrypt, PRS */
    if (fsize <= FILE_SMALL_MAX && guest_call(ctx, PSO3_GetGlobal5DDC_8001B7E0) != 0) {        /* GetGlobal5DDC */
        const u32 tmp = guest_call(ctx, PSO3_TmpBuf_Alloc, KEY_FILE_TMP);      /* TmpBuf_Alloc */
        guest_call(ctx, PSO3_File_Read_8004D528, name, tmp);                        /* File_Read */
        result = guest_call(ctx, PSO3_Blob_DecryptDecompressAlt, tmp, (u32)fsize, sp + STK_DEC_SIZE); /* Blob_DecryptDecompressAlt */
        guest_call(ctx, PSO3_TmpBuf_ReleaseByKey, KEY_FILE_TMP);                      /* TmpBuf_ReleaseByKey */
    } else {
        guest_call(ctx, PSO3_TGStream_Sub2, sp + STK_DEC_STREAM, name, 1);                /* TGStream_Sub2 (open) */
        u32 hdr = guest_call(ctx, PSO3_SysAlloc2_8002C6BC, 0x800);                  /* SysAlloc2 */
        guest_call(ctx, PSO3_ADXF_ReadSectorsBlocking, sp + STK_DEC_STREAM, 1, hdr);                 /* ADXF_ReadSectorsBlocking */
        g_w32(ctx, sp + STK_DEC_SIZE, g_u32(ctx, hdr + ENCHDR_UNPACKED_SIZE));
        const u32 key = g_u32(ctx, hdr + ENCHDR_CRYPT_KEY);
        guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, hdr);                              /* SysFreeIfNotNull */
        result = guest_call(ctx, PSO3_SysAlloc2_8002C6BC, g_u32(ctx, sp + STK_DEC_SIZE));
        const u32 data = guest_call(ctx, PSO3_SetGlobal5C28_Call59138, name);            /* SetGlobal5C28_Call59138 */
        guest_call(ctx, PSO3_V2Crypt_InitZero, sp + STK_DEC_CRYPT);
        guest_call(ctx, PSO3_V2Crypt_Init, sp + STK_DEC_CRYPT, key);
        guest_call(ctx, PSO3_V2Crypt_Crypt, sp + STK_DEC_CRYPT, data + 8, (u32)fsize - 8);
        guest_call(ctx, PSO3_PRS_Decompress, data + 8, result);
        guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, data);
        guest_call(ctx, PSO3_TGStream_Sub1, sp + STK_DEC_STREAM, 0xFFFFFFFFu);            /* TGStream_Sub1 (close) */
    }
    if (out_size != 0) g_w32(ctx, out_size, g_u32(ctx, sp + STK_DEC_SIZE));
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x140);
}

/* PSO3_LoadPr2Pr3Archive (original: 0x8004D024, 40 instructions, frame 0x60).
 * Loads the pr2 file and the pr3 file of <name> (names built with sprintf), builds the archive
 * record from both and frees the second buffer. Args: r3 = base name. Result r3 = archive. */
void port_LoadPr2Pr3Archive(CPUState* ctx) {
    const u32 name = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x60);
    const u32 path = sp + STK_PATH, size = sp + STK_PATH_SIZE;
    guest_call(ctx, K_scrb_sprintf, path, K_scrb_STR_Pr2Fmt, name);
    const u32 first = guest_call(ctx, K_scrb_File_LoadDecrypt, path, size);
    guest_call(ctx, K_scrb_sprintf, path, K_scrb_STR_Pr3Fmt, name);
    const u32 second = guest_call(ctx, K_scrb_File_LoadDecrypt, path, size);
    const u32 result = guest_call(ctx, K_scrb_AllocZeroCopy, name, first, g_u32(ctx, size), second);
    guest_call(ctx, K_scrb_SysFreeIfNotNull, second);
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x60);
}

/* PSO3_AllocZeroCopy (original: 0x8004D104, 36 instructions, frame 0x20).
 * Allocates a 0x3C-byte file record, names it (16 chars at +0x28), stores the data pointer and size
 * (+0x1C, +0x20) and applies the pointer relocations of the data header.
 * Args: r3 = name, r4 = data, r5 = size, r6 = relocation header. Result r3 = root object. */
void port_AllocZeroCopy(CPUState* ctx) {
    const u32 name = ctx->gpr[3], data = ctx->gpr[4], size = ctx->gpr[5], reloc = ctx->gpr[6];
    u32 rec = guest_call(ctx, K_scrb_Heap_Alloc, 0x3C);
    if (rec != 0) rec = guest_call(ctx, K_scrb_Object_CtorThunk17, rec, K_scrb_RelFileList);
    guest_call(ctx, K_scrb_memset, rec + RELREC_NAME, 0, 0x11);
    guest_call(ctx, K_scrb_strncpy, rec + RELREC_NAME, name, 0x10);
    g_w32(ctx, rec, rec + RELREC_NAME);
    g_w32(ctx, rec + RELREC_DATA, data);
    g_w32(ctx, rec + RELREC_SIZE, size);
    ctx->gpr[3] = guest_call(ctx, K_scrb_Record_ApplyPointerRelocs, rec, reloc);
}

/* PSO3_RelFileList_DeleteAll (original: 0x8004D2B8, 10 instructions).
 * Deletes every object on the rel file list. No arguments. */
void port_RelFileList_DeleteAll(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_scrb_TObject_DeleteChildren, K_scrb_RelFileList);
}

/* PSO3_Loader_WaitIdleThenIsReady (original: 0x8004D418, 21 instructions).
 * Runs the disc-status wait loop, then returns 1 when no scene change / reset is pending and the
 * loader flag at SMALL_DATA(-0x5C0C) is set. Result r3 = 0 or 1. */
void port_Loader_WaitIdleThenIsReady(CPUState* ctx) {
    guest_call(ctx, K_scrb_Loader_WaitIdleFrames);
    u32 result;
    if (g_s32(ctx, G_QVM_G_WRITING) != 0) result = 0;
    else if (g_s32(ctx, G_QVM_G_RETRY_PENDING) != 0) result = 0;
    else result = g_u32(ctx, G_LOADER_READY_FLAG) != 0;
    ctx->gpr[3] = result;
}

/* PSO3_File_GetSize (original: 0x8004D4B4, 8 instructions). Args: r3 = name. Result r3 = size. */
void port_File_GetSize(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_scrb_File_GetSizeImpl, ctx->gpr[3]);
}

/* PSO3_File_GetSizeByName2 (original: 0x8004D4D4, 21 instructions).
 * Opens the ADX file, asks its size in bytes, closes it. Args: r3 = name.
 * Result r3 = size, or -1 when the file cannot be opened. */
void port_File_GetSizeByName2(CPUState* ctx) {
    const u32 handle = guest_call(ctx, K_scrb_ADXF_Open, ctx->gpr[3], 0);
    if (handle == 0) { ctx->gpr[3] = 0xFFFFFFFFu; return; }
    const u32 size = guest_call(ctx, K_scrb_ADXF_GetFsizeByte, handle);
    guest_call(ctx, K_scrb_ADXF_Close, handle);
    ctx->gpr[3] = size;
}

/* PSO3_File_Read (original: 0x8004D528, 9 instructions).
 * Remembers the name and reads the file into a buffer. Args: r3 = name, r4 = dest.
 * Result r3 = bytes read, or -1. */
void port_File_Read(CPUState* ctx) {
    const u32 name = ctx->gpr[3], dest = ctx->gpr[4];
    g_w32(ctx, SCRB_ST_NAME, name);
    ctx->gpr[3] = guest_call(ctx, K_scrb_File_ReadImpl, name, dest);
}

/* PSO3_FileServer_AsyncReadUpdate (original: 0x8004DBB0, 193 instructions, frame 0x10).
 * One step of the asynchronous file server, run every frame. State (SMALL_DATA(-0x5BF4)):
 *   0 idle: start the head task (open the file, begin a read), 1 reading all but the last sector,
 *   2 reading the last sector into the sector buffer, 3 reading a gvr, 4 bml load, 5 aborting.
 * A cancelled task (flag 0x200) is stopped and dropped. No arguments, no result. */
void port_FileServer_AsyncReadUpdate(CPUState* ctx) {
    const s32 state = g_s32(ctx, SCRB_FS_STATE);
    u32 task;
    switch (state) {
    case 0:
        task = g_u32(ctx, SCRB_FS_TASK);
        if (task == 0) break;
        if (g_u32(ctx, task + FST_FLAGS) & FSF_CANCEL) {
            guest_call(ctx, K_scrb_TaskList_PopFront);
            break;
        }
        g_w32(ctx, task + FST_FLAGS, g_u32(ctx, task + FST_FLAGS) | FSF_STARTED);
        task = g_u32(ctx, SCRB_FS_TASK);
        if (g_u32(ctx, task + FST_FLAGS) & FSF_GVR) {
            const u32 buf = guest_call(ctx, K_scrb_TmpBuf_Alloc, K_scrb_KEY_GvrBuf);
            g_w32(ctx, SCRB_FS_GVRBUF, buf);
            if (buf == 0) break;
            task = g_u32(ctx, SCRB_FS_TASK);
            const u32 h = guest_call(ctx, K_scrb_ADXF_Open, task + FST_NAME, 0);
            g_w32(ctx, SCRB_FS_HANDLE, h);
            task = g_u32(ctx, SCRB_FS_TASK);
            guest_call(ctx, K_scrb_ADXF_ReadNw, h, g_u32(ctx, task + FST_SECTORS), g_u32(ctx, SCRB_FS_GVRBUF));
            g_w32(ctx, SCRB_FS_STATE, 3);
        } else if (g_u32(ctx, task + FST_FLAGS) & FSF_BML) {
            g_w32(ctx, SCRB_FS_STATE, 4);
        } else {
            const u32 h = guest_call(ctx, K_scrb_ADXF_Open, task + FST_NAME, 0);
            g_w32(ctx, SCRB_FS_HANDLE, h);
            if (h == 0) break;
            task = g_u32(ctx, SCRB_FS_TASK);
            const s32 sectors = g_s32(ctx, task + FST_SECTORS);
            if (sectors > 1) {
                /* all sectors but the last go straight to the destination */
                guest_call(ctx, K_scrb_ADXF_ReadNw, h, (u32)(sectors - 1), g_u32(ctx, task + FST_DEST));
                g_w32(ctx, SCRB_FS_STATE, 1);
            } else {
                guest_call(ctx, K_scrb_ADXF_ReadNw, h, 1, g_u32(ctx, SCRB_FS_SECTORBUF));
                g_w32(ctx, SCRB_FS_STATE, 2);
            }
        }
        break;
    case 1:
        task = g_u32(ctx, SCRB_FS_TASK);
        if (g_u32(ctx, task + FST_FLAGS) & FSF_CANCEL) {
            guest_call(ctx, K_scrb_ADXF_StopNw, g_u32(ctx, SCRB_FS_HANDLE));
            g_w32(ctx, SCRB_FS_STATE, 5);
        } else if (guest_call(ctx, K_scrb_ADXF_GetStat, g_u32(ctx, SCRB_FS_HANDLE)) == 3) {
            const u32 h = g_u32(ctx, SCRB_FS_HANDLE);
            guest_call(ctx, K_scrb_ADXF_ReadNw, h, 1, g_u32(ctx, SCRB_FS_SECTORBUF));
            g_w32(ctx, SCRB_FS_STATE, 2);
        }
        break;
    case 2:
        task = g_u32(ctx, SCRB_FS_TASK);
        if (g_u32(ctx, task + FST_FLAGS) & FSF_CANCEL) {
            guest_call(ctx, K_scrb_ADXF_StopNw, g_u32(ctx, SCRB_FS_HANDLE));
            g_w32(ctx, SCRB_FS_STATE, 5);
        } else if (guest_call(ctx, K_scrb_ADXF_GetStat, g_u32(ctx, SCRB_FS_HANDLE)) == 3) {
            /* the last sector is in the sector buffer: copy only the real tail of the file */
            task = g_u32(ctx, SCRB_FS_TASK);
            s32 tail = g_s32(ctx, task + FST_BYTES) % 2048;
            const u32 dst = g_u32(ctx, task + FST_DEST) + ((u32)(g_s32(ctx, task + FST_SECTORS) - 1) << 11);
            if (tail == 0) tail = 0x800;
            const u32 src = g_u32(ctx, SCRB_FS_SECTORBUF);
            switch (tail & 3) {
            case 0: guest_call(ctx, K_scrb_Nj_MemCopy4, dst, src, (u32)(tail / 4)); break;
            case 2: guest_call(ctx, K_scrb_Nj_MemCopy2, dst, src, (u32)(tail / 2)); break;
            default: guest_call(ctx, K_scrb_Nj_MemCopy, dst, src, (u32)tail); break;
            }
            guest_call(ctx, K_scrb_ADXF_Close_Thunk);
            guest_call(ctx, K_scrb_TaskList_PopFront_Thunk);
        }
        break;
    case 3:
        task = g_u32(ctx, SCRB_FS_TASK);
        if (g_u32(ctx, task + FST_FLAGS) & FSF_CANCEL) {
            guest_call(ctx, K_scrb_ADXF_Close_Thunk);
            guest_call(ctx, K_scrb_TaskList_PopFront);
            g_w32(ctx, SCRB_FS_STATE, 0);
        } else if (guest_call(ctx, K_scrb_ADXF_GetStat, g_u32(ctx, SCRB_FS_HANDLE)) == 3) {
            task = g_u32(ctx, SCRB_FS_TASK);
            guest_call(ctx, K_scrb_Gvr_UploadToGX, g_u32(ctx, SCRB_FS_GVRBUF), g_u32(ctx, task + FST_TEXLIST));
            guest_call(ctx, K_scrb_TmpBuf_ReleaseByKey, K_scrb_KEY_GvrBuf);
            guest_call(ctx, K_scrb_TaskList_PopFront_Thunk);
        }
        break;
    case 4:
        task = g_u32(ctx, SCRB_FS_TASK);
        if (guest_call(ctx, K_scrb_Bml_LoadExec, g_u32(ctx, task + FST_BML), task + FST_NAME) != 0) {
            guest_call(ctx, K_scrb_TaskList_PopFront);
            g_w32(ctx, SCRB_FS_STATE, 0);
        }
        break;
    case 5:
        if (guest_call(ctx, K_scrb_ADXF_GetStat, g_u32(ctx, SCRB_FS_HANDLE)) == 1) {
            guest_call(ctx, K_scrb_ADXF_Close_Thunk);
            guest_call(ctx, K_scrb_TaskList_PopFront);
            g_w32(ctx, SCRB_FS_STATE, 0);
        }
        break;
    default:
        break;
    }
    guest_call(ctx, K_scrb_Stub_Nop);
}

/* PSO3_InitTable_RunReverse (original: 0x80053BF0, 22 instructions).
 * Runs a table of 8-byte entries backwards (static destructors): the function word is the second
 * word of each entry; a null one is skipped. Args: r3 = table, r4 = table size in bytes. */
void port_InitTable_RunReverse(CPUState* ctx) {
    const u32 table = ctx->gpr[3], bytes = ctx->gpr[4];
    u32 p = table + (bytes & ~7u);
    for (s32 n = (s32)(bytes >> 3); n > 0; n--) {
        const u32 fn = g_u32(ctx, p - 4);
        p -= 8;
        if (fn != 0) guest_call(ctx, fn);
    }
}

/* PSO3_InitTable_RunForward (original: 0x80053C48, 27 instructions).
 * Runs a table of 8-byte entries in order (static constructors; function = first word), stopping
 * when scene init is aborted. Args: r3 = table, r4 = size in bytes. Result r3 = 1 done, 0 aborted. */
void port_InitTable_RunForward(CPUState* ctx) {
    u32 p = ctx->gpr[3];
    for (s32 n = (s32)(ctx->gpr[4] >> 3); n > 0; n--) {
        if (guest_call(ctx, K_scrb_SceneInit_IsAborted) != 0) { ctx->gpr[3] = 0; return; }
        const u32 fn = g_u32(ctx, p);
        if (fn != 0) guest_call(ctx, fn);
        p += 8;
    }
    ctx->gpr[3] = 1;
}

/* PSO3_File_GetSizeImpl (original: 0x800590EC, 18 instructions).
 * Size of a file: from the AFS entry table when the name is in it, else by opening the ADX file.
 * Args: r3 = name. Result r3 = size in bytes (-1 not found). */
void port_File_GetSizeImpl(CPUState* ctx) {
    const u32 name = ctx->gpr[3];
    const u32 entry = guest_call(ctx, K_scrb_Str_CompareThunk, name, 0);
    if (entry != 0) ctx->gpr[3] = g_u32(ctx, entry + AFS_ENTRY_BYTES);
    else ctx->gpr[3] = guest_call(ctx, K_scrb_File_GetSizeByName2, name);
}

/* PSO3_TGStream_LoadAt (original: 0x80059138, 42 instructions, frame 0x40).
 * Loads a whole file into a fresh buffer rounded up to sectors.
 * Args: r3 = name. Result r3 = buffer, 0 when empty / out of memory.
 * Host effect: ReadSectorsBlocking renders frames until the read completes. */
void port_TGStream_LoadAt(CPUState* ctx) {
    const u32 name = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x40);
    const u32 st = sp + STK_STREAM;
    guest_call(ctx, K_scrb_TGStream_Sub2, st, name, 1);
    const s32 size = (s32)guest_call(ctx, PSO3_Global_Get5b68);
    u32 result = 0;
    if (size <= 0) {
        guest_call(ctx, K_scrb_TGStream_Sub1, st, 0xFFFFFFFFu);
    } else {
        const u32 sectors = (u32)((size + 0x7FF) / 2048);
        const u32 buf = guest_call(ctx, K_scrb_SysAlloc2, sectors << 11);
        if (buf == 0) {
            guest_call(ctx, K_scrb_TGStream_Sub1, st, 0xFFFFFFFFu);
        } else {
            guest_call(ctx, K_scrb_ADXF_ReadSectorsBlocking, st, sectors, buf);
            guest_call(ctx, K_scrb_TGStream_Sub1, st, 0xFFFFFFFFu);
            result = buf;
        }
    }
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x40);
}

/* PSO3_File_ReadImpl (original: 0x800591E0, 55 instructions, frame 0x50).
 * Reads a file into the caller's buffer: whole sectors directly, the partial last sector through
 * the fixed buffer at 0x80001800 and copied.
 * Args: r3 = name, r4 = dest. Result r3 = file size, -1 if empty.
 * Host effect: renders frames until each read completes. */
void port_File_ReadImpl(CPUState* ctx) {
    const u32 name = ctx->gpr[3], dest = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x50);
    const u32 st = sp + STK_STREAM;
    guest_call(ctx, K_scrb_TGStream_Sub2, st, name, 1);
    const s32 size = (s32)guest_call(ctx, PSO3_Global_Get5b68);
    if (size <= 0) {
        guest_call(ctx, K_scrb_TGStream_Sub1, st, 0xFFFFFFFFu);
        ctx->gpr[3] = 0xFFFFFFFFu;
        port_frame_leave(ctx, 0x50);
        return;
    }
    const s32 whole = size >> 11;
    if (whole > 0) guest_call(ctx, K_scrb_ADXF_ReadSectorsBlocking, st, (u32)whole, dest);
    const s32 rest = size % 2048;
    if (rest > 0) {
        guest_call(ctx, K_scrb_ADXF_ReadSectorsBlocking, st, 1, K_scrb_TailBuf);
        guest_call(ctx, K_scrb_Nj_MemCopy, dest + ((u32)whole << 11), K_scrb_TailBuf, (u32)rest);
    }
    guest_call(ctx, K_scrb_TGStream_Sub1, st, 0xFFFFFFFFu);
    ctx->gpr[3] = (u32)size;
    port_frame_leave(ctx, 0x50);
}

/* PSO3_TGStream_gsSctLoadFile (original: 0x800592BC, 67 instructions, frame 0x50).
 * Loads a file; when its AFS entry has a raw (compressed) size the sectors go to a scratch buffer
 * and are PRS-decompressed into dest, otherwise they are read straight into dest.
 * Args: r3 = name, r4 = dest. Result r3 = unpacked size (or file size), -1 if empty.
 * Host effect: renders frames until each read completes. */
void port_TGStream_gsSctLoadFile(CPUState* ctx) {
    const u32 name = ctx->gpr[3], dest = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x50);
    const u32 st = sp + STK_STREAM;
    guest_call(ctx, K_scrb_TGStream_Sub2, st, name, 1);
    const s32 size = (s32)guest_call(ctx, PSO3_Global_Get5b68);
    if (size <= 0) {
        guest_call(ctx, K_scrb_TGStream_Sub1, st, 0xFFFFFFFFu);
        ctx->gpr[3] = 0xFFFFFFFFu;
        port_frame_leave(ctx, 0x50);
        return;
    }
    const u32 sectors = (u32)((size + 0x7FF) / 2048);
    u32 entry = g_u32(ctx, st + TGS_ENTRY);
    s32 raw = entry != 0 ? g_s32(ctx, entry + AFS_ENTRY_RAWSIZE) : 0;
    if (entry != 0 && raw != 0) {
        u32 tmp = guest_call(ctx, K_scrb_SysAlloc2, (u32)((raw + 0x7FF) / 2048) << 11);
        if (tmp == 0) guest_call(ctx, K_scrb_Nop, K_scrb_STR_DbgNoMem);
        guest_call(ctx, K_scrb_ADXF_ReadSectorsBlocking, st, sectors, tmp);
        guest_call(ctx, K_scrb_PRS_Decompress, tmp, dest);
        guest_call(ctx, K_scrb_SysFreeIfNotNull, tmp);
        entry = g_u32(ctx, st + TGS_ENTRY);
        const u32 unpacked = g_u32(ctx, entry + AFS_ENTRY_RAWSIZE);
        guest_call(ctx, K_scrb_TGStream_Sub1, st, 0xFFFFFFFFu);
        ctx->gpr[3] = unpacked;
    } else {
        guest_call(ctx, K_scrb_ADXF_ReadSectorsBlocking, st, sectors, dest);
        guest_call(ctx, K_scrb_TGStream_Sub1, st, 0xFFFFFFFFu);
        ctx->gpr[3] = (u32)size;
    }
    port_frame_leave(ctx, 0x50);
}

/* PSO3_Str_CompareThunk (original: 0x80059488, 33 instructions, frame 0x20).
 * Finds a file name in the AFS entry table (0x30-byte records at 0x804979A0, count at
 * SMALL_DATA(-0x5B80)); 0 when no archive is open or the name is absent.
 * Args: r3 = name. Result r3 = entry address or 0. */
void port_Str_CompareThunk(CPUState* ctx) {
    const u32 name = ctx->gpr[3];
    if (g_u32(ctx, SCRB_AFS_HANDLE) == 0) { ctx->gpr[3] = 0; return; }
    u32 entry = K_scrb_AfsEntries;
    for (s32 i = 0; i < g_s32(ctx, SCRB_AFS_COUNT); i++, entry += AFS_ENTRY_SIZE) {
        if (guest_call(ctx, K_scrb_strcmp, entry, name) == 0) { ctx->gpr[3] = entry; return; }
    }
    ctx->gpr[3] = 0;
}

/* PSO3_BinModel_ReadStream (original: 0x80059720, 40 instructions, frame 0x20).
 * Copies up to `n` bytes of the streamed file to dest, refilling the stream buffer through
 * 0x800597E0 whenever it is empty.
 * Args: r3 = stream record, r4 = dest, r5 = byte count. Result r3 = bytes copied. */
void port_BinModel_ReadStream(CPUState* ctx) {
    const u32 st = ctx->gpr[3];
    u32 dst = ctx->gpr[4];
    s32 left = (s32)ctx->gpr[5];
    s32 total = 0;
    port_frame_enter(ctx, 0x20);
    while (left > 0) {
        const s32 got = (s32)guest_call(ctx, K_scrb_Frame_UpdateAndRender_Thunk, g_u32(ctx, st + TGS_HANDLE));
        if (got <= 0) break;
        s32 take = (s32)guest_call(ctx, K_scrb_MaxDiffZero);
        if (left < take) take = left;
        else take = (s32)guest_call(ctx, K_scrb_MaxDiffZero);
        guest_call(ctx, K_scrb_Nj_MemCopy, dst, g_u32(ctx, SCRB_STREAM_BUF) + g_u32(ctx, SCRB_STREAM_POS), (u32)take);
        g_w32(ctx, SCRB_STREAM_POS, g_u32(ctx, SCRB_STREAM_POS) + (u32)take);
        dst += (u32)take;
        left -= take;
        total += take;
    }
    ctx->gpr[3] = (u32)total;
    port_frame_leave(ctx, 0x20);
}

/* PSO3_TGStream_Sub1 (original: 0x80059870, 28 instructions).
 * Closes a stream record: closes the handle of a plain file, releases the stream buffer when it
 * was in use (flag == 0) and frees the record itself when the s16 flag is positive.
 * Args: r3 = record (may be 0), r4 = free flag. Result r3 = record. */
void port_TGStream_Sub1(CPUState* ctx) {
    const u32 st = ctx->gpr[3];
    const s32 flag = (s16)ctx->gpr[4];
    if (st != 0) {
        if (g_u32(ctx, st + TGS_ENTRY) == 0) guest_call(ctx, K_scrb_ADXF_Close, g_u32(ctx, st + TGS_HANDLE));
        if (g_s32(ctx, st + TGS_FLAG) == 0) guest_call(ctx, K_scrb_TmpBuf_ReleaseByKey, K_scrb_KEY_StreamBuf);
        if (flag > 0) guest_call(ctx, K_scrb_SysFree, st);
    }
    ctx->gpr[3] = st;
}

/* PSO3_TGStream_Sub2 (original: 0x800598E0, 69 instructions, frame 0x20).
 * Opens a file for streaming into the record r3: looks the name up in the AFS table (then seeks
 * the archive handle to its sector and takes the entry's size), or else opens the plain ADX file
 * (size 0 / empty name when missing). Stores the flag at +0x24; when the flag is 0 it waits for
 * the file server to go idle and allocates the stream buffer.
 * Args: r3 = record, r4 = name, r5 = flag. Result r3 = record.
 * May not terminate: waits in Frame_RunForever until the global at SMALL_DATA(-0x5DDC) becomes non-zero. */
void port_TGStream_Sub2(CPUState* ctx) {
    const u32 st = ctx->gpr[3], name = ctx->gpr[4], flag = ctx->gpr[5];
    port_frame_enter(ctx, 0x20);
    g_w32(ctx, st + TGS_HANDLE, 0);
    g_w32(ctx, st + TGS_ENTRY, 0);
    guest_call(ctx, K_scrb_Object_ResetGlobal);
    const u32 entry = guest_call(ctx, K_scrb_Str_CompareThunk, name, 1);
    g_w32(ctx, st + TGS_ENTRY, entry);
    if (g_u32(ctx, st + TGS_ENTRY) != 0) {
        g_w32(ctx, st + TGS_HANDLE, g_u32(ctx, SCRB_AFS_HANDLE));
        guest_call(ctx, K_scrb_ADXF_Seek, g_u32(ctx, st + TGS_HANDLE), g_u32(ctx, entry + AFS_ENTRY_SECTOR), 0);
        g_w32(ctx, SCRB_STREAM_SIZE, g_u32(ctx, g_u32(ctx, st + TGS_ENTRY) + AFS_ENTRY_BYTES));
        guest_call(ctx, K_scrb_strncpy, st, g_u32(ctx, st + TGS_ENTRY), 0x20);
    } else {
        const s32 size = (s32)guest_call(ctx, K_scrb_File_GetSizeByName2, name);
        g_w32(ctx, SCRB_STREAM_SIZE, (u32)size);
        if (size > 0) {
            g_w32(ctx, st + TGS_HANDLE, guest_call(ctx, K_scrb_ADXF_Open, name, 0));
            guest_call(ctx, K_scrb_strncpy, st, name, 0x20);
        } else {
            g_w32(ctx, SCRB_STREAM_SIZE, 0);
            g_w8(ctx, st, 0);
        }
    }
    g_w32(ctx, st + TGS_FLAG, flag);
    if (g_s32(ctx, st + TGS_FLAG) == 0) {
        while (guest_call(ctx, K_scrb_GetGlobal5DDC) == 0) guest_call(ctx, K_scrb_Frame_RunForever);
        g_w32(ctx, SCRB_STREAM_BUF, guest_call(ctx, K_scrb_TmpBuf_Alloc, K_scrb_KEY_StreamBuf));
    }
    ctx->gpr[3] = st;
    port_frame_leave(ctx, 0x20);
}

/* PSO3_RelPrsFile_Dtor (original: 0x8006B13C, 19 instructions).
 * Frees the loaded buffer (+0) and, when the s16 flag is positive, the object. Args: r3 = this,
 * r4 = delete flag. Result r3 = this. */
void port_RelPrsFile_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const s32 flag = (s16)ctx->gpr[4];
    if (self != 0) {
        guest_call(ctx, K_scrb_OperatorDelete, g_u32(ctx, self));
        if (flag > 0) guest_call(ctx, K_scrb_SysFree, self);
    }
    ctx->gpr[3] = self;
}

/* PSO3_RelPrsFile_Load (original: 0x8006B188, 51 instructions, frame 0x60).
 * Loads a .prs file of `size` unpacked bytes: reads the packed file through the scratch buffer,
 * PRS-decompresses it into a new block (this[0]) and applies the relocations of the result
 * (this[4] = root object). Both fields are 0 on any failure.
 * Args: r3 = this, r4 = file name, r5 = unpacked size. Result r3 = this. */
void port_RelPrsFile_Load(CPUState* ctx) {
    const u32 self = ctx->gpr[3], name = ctx->gpr[4], size = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x60);
    g_w32(ctx, self, 0);
    g_w32(ctx, self + RELPRS_ROOT, 0);
    if (size != 0 && name != 0) {
        g_w32(ctx, self, guest_call(ctx, K_scrb_OperatorNew, size));
        const u32 buf = guest_call(ctx, K_scrb_ItemBuff_Create, size);
        if (buf != 0 && g_u32(ctx, self) != 0) {
            if ((s32)guest_call(ctx, K_scrb_File_Read, name, buf) > 0) {
                const u32 bytes = guest_call(ctx, K_scrb_PRS_DecompressBounded, buf, g_u32(ctx, self), size);
                guest_call(ctx, K_scrb_Object_CtorThunk26, sp + STK_RELFILE);
                g_w32(ctx, sp + STK_RELFILE_DATA, g_u32(ctx, self));
                g_w32(ctx, sp + STK_RELFILE_SIZE, bytes);
                g_w32(ctx, self + RELPRS_ROOT, guest_call(ctx, K_scrb_RelFile_ApplyRelocations, sp + STK_RELFILE));
                guest_call(ctx, K_scrb_TFileEntry_Dtor, sp + STK_RELFILE, 0xFFFFFFFFu);
            }
        }
        guest_call(ctx, K_scrb_ItemBuff_Release);
    }
    ctx->gpr[3] = self;
    port_frame_leave(ctx, 0x60);
}

/* PSO3_BuildAssetFileName (original: 0x8008C3F0, 53 instructions, frame 0x40).
 * Builds "<base><ext>": copies the characters of `src` up to the first '.' (or NUL, at most 0x20),
 * appends `ext` and stores the 0x20-byte result in `out` (in `src` itself when out is 0).
 * Args: r3 = out (or 0), r4 = src, r5 = ext. Result r3 = 0 ok, -1 on a null src / name too long. */
void port_BuildAssetFileName(CPUState* ctx) {
    u32 out = ctx->gpr[3], src = ctx->gpr[4];
    const u32 ext = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x40);
    const u32 buf = sp + 8;
    if (src == 0) {
        if (out != 0) g_w8(ctx, out, 0);
        ctx->gpr[3] = 0xFFFFFFFFu;
        port_frame_leave(ctx, 0x40);
        return;
    }
    guest_call(ctx, K_scrb_memset, buf, 0, 0x20);
    if (out == 0) out = src;
    u32 w = buf;
    for (u32 n = 0; n < 0x20; n++) {
        const u32 c = g_u8(ctx, src);
        if (c == 0x2E || (s8)c == 0) break;
        g_w8(ctx, w, c);
        w++;
        src++;
    }
    if (w > buf + 0x23) {
        ctx->gpr[3] = 0xFFFFFFFFu;
        port_frame_leave(ctx, 0x40);
        return;
    }
    g_w8(ctx, w + 1, 0);
    guest_call(ctx, K_scrb_strcat, buf, ext);
    guest_call(ctx, K_scrb_strncpy, out, buf, 0x20);
    ctx->gpr[3] = 0;
    port_frame_leave(ctx, 0x40);
}

/* PSO3_FileCache_ReleaseByOwner_Thunk2 (original: 0x8008D764, 13 instructions).
 * Releases the language text archive (SMALL_DATA(-0x5A10)) and clears the three text globals. */
void port_FileCache_ReleaseByOwner_Thunk2(CPUState* ctx) {
    guest_call(ctx, K_scrb_FileCache_ReleaseByOwner, g_u32(ctx, SMALL_DATA(-0x5A10)));
    g_w32(ctx, G_LANG_TEXT_ARCHIVE, 0);
    g_w32(ctx, G_LANG_TEXT_ARCHIVE_WORD1, 0);
    g_w32(ctx, SMALL_DATA(-0x5A10), 0);
}

/* PSO3_Struct50_Copy (original: 0x800C9FE0, 44 instructions, leaf).
 * Copies a 0x50-byte pad record (words, halves and floats; the whole record is covered).
 * Args: r3 = dst, r4 = src. */
void port_Struct50_Copy(CPUState* ctx) {
    const u32 dst = ctx->gpr[3], src = ctx->gpr[4];
    for (u32 off = 0; off < 0x50; off += 4) g_w32(ctx, dst + off, g_u32(ctx, src + off));
}

/* PSO3_StructD2C8_Ctor (original: 0x80113A48, 16 instructions).
 * Constructs the two sub-arrays (+4 and +0xD2C4). Args: r3 = this. Result r3 = this. */
void port_StructD2C8_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, PSO3_ConstructArray_Thunk23, self + D2C8_ARRAY_A);
    guest_call(ctx, PSO3_ConstructArray_Thunk7, self + D2C8_ARRAY_B);
    ctx->gpr[3] = self;
}

/* PSO3_CharFile_AsyncRead (original: 0x80116830, 31 instructions).
 * Takes the selected character slot (signed byte global 5E38, kept in CARD_CHAR_SLOT); when 0..7 and
 * the character file opens, starts the read of that file. Result r3 = read result, -1 on failure. */
void port_CharFile_AsyncRead(CPUState* ctx) {
    const s32 v = (s8)guest_call(ctx, K_scrb_GetGlobalByte5E38);
    g_w32(ctx, CARD_CHAR_SLOT, (u32)v);
    u32 result = 0xFFFFFFFFu;
    if (v >= 0 && v <= 7) {
        if (guest_call(ctx, K_scrb_MemCard_OpenByName, (u32)v, K_scrb_STR_CardChar, 1) == 0) {
            guest_call(ctx, K_scrb_Global_Set4AEC, g_u32(ctx, CARD_CHAR_SLOT));
            g_w32(ctx, G_QVM_G_WRITING, 1);
            result = guest_call(ctx, K_scrb_MemCard_ReadFile, g_u32(ctx, CARD_CHAR_SLOT), K_scrb_STR_CardChar,
                                g_u32(ctx, CARD_READ_SIZE));
        }
    }
    ctx->gpr[3] = result;
}

/* PSO3_CharFile_ReadAndCloseB (original: 0x80116DFC, 42 instructions). Requires card op state 0x10.
 * Result r3 = 0 ok, else the failing value (0xFFFF0000 when nothing was attempted). */
void port_CharFile_ReadAndCloseB(CPUState* ctx) {
    ctx->gpr[3] = scrb_char_read_and_close(ctx, 0x10);
}

/* PSO3_CharFile_ReadAndCloseA (original: 0x80116EA4, 42 instructions). Requires card op state 0. */
void port_CharFile_ReadAndCloseA(CPUState* ctx) {
    ctx->gpr[3] = scrb_char_read_and_close(ctx, 0);
}

/* PSO3_CharFile_VerifyAndCloseGuildCard (original: 0x801175EC, 33 instructions, frame 0x10).
 * Closes the guild card file; the special result 0xFFFFFF41 returns 1 at once. Otherwise pumps the
 * card state machine and verifies the decrypted character file. Result r3 = 1 ok, 0 failure. */
void port_CharFile_VerifyAndCloseGuildCard(CPUState* ctx) {
    const u32 r = guest_call(ctx, PSO3_MemCard_CloseGuildCardFile);
    if (r == 0xFFFFFF41u) { ctx->gpr[3] = 1; return; }
    g_w32(ctx, CARD_PUMPING, 0);
    if (r != 0) { ctx->gpr[3] = 0; return; }
    g_w32(ctx, CARD_PUMPING, 1);
    scrb_pump_card_ops(ctx);
    g_w32(ctx, CARD_PUMPING, 0);
    ctx->gpr[3] = guest_call(ctx, PSO3_CharFile_DecryptAndVerify, 1) == 0;
}

/* PSO3_CharFile_DecryptAndVerify (original: 0x80117FA0, 68 instructions, frame 0x20).
 * Decrypts the guild-card character file in CARD_CHAR_IMAGE and verifies its CRC: the seed words at
 * 0x804A7D28 are set from the card id, the data is copied from the file buffer (+0x2048), decrypted,
 * copied into a fresh StructD2C8 and checksummed. On a CRC mismatch with r3 = 0 the file is reset
 * to empty. Args: r3 = keep flag. Result r3 = 1 ok / reset done, 0 mismatch (r3 != 0). */
void port_CharFile_DecryptAndVerify(CPUState* ctx) {
    const u32 keep = ctx->gpr[3];
    port_frame_enter(ctx, 0x20);
    guest_call(ctx, K_scrb_Global_Set53C4, 0);
    u32 seed = guest_call(ctx, PSO3_GetGlobal5404_Field118_Thunk);
    g_w32(ctx, K_scrb_CryptSeeds + CRYPT_SEEDS_STEP, seed);
    g_w32(ctx, K_scrb_CryptSeeds, seed);
    guest_call(ctx, SDK_memmove, g_u32(ctx, CARD_CHAR_IMAGE), g_u32(ctx, CARD_FILE_BUF) + CARDFILE_HEADER_SIZE, K_scrb_CharFile_BytesGC);
    guest_call(ctx, PSO3_MemCard_DecryptGuildCard, g_u32(ctx, CARD_CHAR_IMAGE));          /* DecryptGuildCard */
    u32 copy = guest_call(ctx, K_scrb_SysAlloc, K_scrb_CharFile_BytesGC);
    if (copy != 0) copy = guest_call(ctx, PSO3_StructD2C8_Ctor, copy);        /* StructD2C8_Ctor */
    guest_call(ctx, PSO3_SaveSlot_Copy, copy, g_u32(ctx, CARD_CHAR_IMAGE));    /* SaveSlot_Copy */
    const u32 stored = g_u32(ctx, copy);
    g_w32(ctx, copy, 0);
    const u32 crc = guest_call(ctx, K_scrb_CRC32, copy, K_scrb_CharFile_BytesGC);
    seed = guest_call(ctx, K_scrb_GetGlobal5404_Field118);
    g_w32(ctx, K_scrb_CryptSeeds + CRYPT_SEEDS_STEP, seed);
    g_w32(ctx, K_scrb_CryptSeeds, seed);
    u32 result;
    if (stored == crc) {
        if (keep != 0) { guest_call(ctx, K_scrb_SysFree, copy); result = 1; }
        else { guest_call(ctx, K_scrb_Global_Set53C4, 1); guest_call(ctx, K_scrb_SysFree, copy); result = 1; }
    } else if (keep != 0) {
        guest_call(ctx, K_scrb_SysFree, copy);
        result = 0;
    } else {
        guest_call(ctx, PSO3_CharFile_ResetEmpty);                                 /* CharFile_ResetEmpty */
        guest_call(ctx, K_scrb_SysFree, copy);
        result = 1;
    }
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x20);
}

/* PSO3_GvrPrs_LoadAndUpload (original: 0x80149FC0, 55 ins, frame 0xA0).
 * Args: r3 = file base name, r4 = texture list. Builds the path; when the file exists, opens it only
 * to learn its size in sectors (ADXF), reads the whole file into a sector-rounded heap buffer,
 * decompresses it into a fresh 0x200000-byte buffer (when the read succeeded), uploads the gvr and
 * frees the buffers. Returns r3 = 1, or 0 when the file does not exist. */
void port_GvrPrs_LoadAndUpload(CPUState* ctx) {
    const u32 name = ctx->gpr[3], texlist = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0xA0);
    guest_call(ctx, K_scrc_sprintf, sp + 8, K_scrc_STR_PvmPath, name);
    if ((s32)guest_call(ctx, PSO3_File_GetSize_8004D4B4, sp + 8) == -1) {
        ctx->gpr[3] = 0;
    } else {
        const u32 handle = guest_call(ctx, SDK_ADXF_Open, sp + 8, 0);
        const u32 sectors = guest_call(ctx, SDK_ADXF_GetFsizeSct, handle);
        guest_call(ctx, SDK_ADXF_Close, handle);
        const u32 buf = guest_call(ctx, K_scrc_SysHeap_Alloc, sectors << 11);
        if ((s32)guest_call(ctx, PSO3_File_Read_8004D528, sp + 8, buf) != -1) {
            const u32 out = guest_call(ctx, K_scrc_SysHeap_Alloc, GVR_UNPACK_BYTES);
            guest_call(ctx, K_scrc_PRS_Decompress, buf, out);
            guest_call(ctx, K_scrc_Gvr_UploadToGX, out, texlist);
            guest_call(ctx, K_scrc_SysHeap_Free, out);
        }
        guest_call(ctx, K_scrc_SysHeap_Free, buf);
        ctx->gpr[3] = 1;
    }
    port_frame_leave(ctx, 0xA0);
}

/* PSO3_GvrPrs_LoadAndUploadByName (original: 0x801511D8, 74 ins, frame 0x20).
 * Loads the five frame-copy textures into a temporary buffer (0x803F2828 key) with
 * PSO3_Gfx_CopyFrameAndWait (ids 0x40, 0x41, 0x42, 1, 0x43), releases the buffer, loads and uploads
 * the gvr 0x803F28C0 into the texture list at 0x8045CF60, makes it current (r13-0x4FD0), selects it
 * and binds eight texture slots (0..3 -> ids 0x40..0x43, 4..7 -> 1), zeroes r13-0x4FCC (s16).
 * HOST EFFECTS: GX copies, file reads. */
void port_GvrPrs_LoadAndUploadByName(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x20);
    static const u32 kCopyKeys[5] = { G_STR_F256_HYOUJI_A_GVP, G_STR_F256_HYOUJI_B_GVP, G_STR_F256_HYOUJI_C_GVP, G_STR_R256_SYMPARTS_GVP, G_STR_O256_STATUS_GVP };
    static const u32 kCopyIds[5]  = { 0x40, 0x41, 0x42, 1, 0x43 };
    const u32 buf = guest_call(ctx, PSO3_TmpBuf_Alloc, KEY_FRAMECOPY_TMP);  /* PSO3_TmpBuf_Alloc(key) */
    g_w32(ctx, sp + 8, buf);
    for (int i = 0; i < 5; i++)
        guest_call(ctx, PSO3_Gfx_CopyFrameAndWait, kCopyKeys[i], sp + 8, kCopyIds[i]);
    guest_call(ctx, PSO3_TmpBuf_ReleaseByKey, KEY_FRAMECOPY_TMP);
    guest_call(ctx, PSO3_GvrPrs_LoadAndUpload, GVR_FRAMECOPY_NAME, FRAMECOPY_TEXLIST);
    g_w32(ctx, G_GAME_WINICON_TEXLIST, FRAMECOPY_TEXLIST);
    guest_call(ctx, PSO3_Nj_SetTexList_80388E20, FRAMECOPY_TEXLIST);
    static const u32 kSlotIds[8] = { 0x40, 0x41, 0x42, 0x43, 1, 1, 1, 1 };
    for (u32 slot = 0; slot < 8; slot++)
        guest_call(ctx, 0x80389650u, slot, kSlotIds[slot]);
    g_w16(ctx, G_WINDOW_IDLE_ANIM_STATE, 0);
    port_frame_leave(ctx, 0x20);
}

/* PSO3_Struct24_Reset(this) (original: 0x8029375C, 12 ins): Struct24_ClearFloats(this); returns `this`. */
void port_Struct24_Reset(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_Struct24_ClearFloats, self);
    ctx->gpr[3] = self;
}

/* PSO3_PRS_DecompressCore(this, src, a, b) (original: 0x803167DC, 109 ins): the PRS (LZ77) decoder
 * driving an object whose helper methods read control bits (Random_StepLfsr) and bytes
 * (Stream_ReadByteAdvance), give the next output address (Mem_CopyThunk2) and read already written
 * output (Buffer_ReadByte).  Sets up the stream fields (+0x14 / +0xC = a, +0x18 / +0 / +4 = src,
 * +0x28 = b, +0x10 = 0x80001800), then loops until the object's end flag (+0x2C) or a zero long-copy
 * token: literal runs; long copies (offset = (b1 << 5) + (b0 >> 3) - 0x2000, length b0 & 7 + 2 or a
 * further byte + 1); short copies (length = 2 + 2 control bits + 2, offset = next byte - 0x100).
 * Flushes the tail window (+0x1C) to the destination and returns the output size (-1 when the end flag
 * was set).  Runs until the stream's end flag - does not terminate on a stream with no end. */
void port_PRS_DecompressCore(CPUState* ctx) {
    const u32 self = ctx->gpr[3], src = ctx->gpr[4], a5 = ctx->gpr[5], a6 = ctx->gpr[6];
    u32 pos = 0;
    g_w32(ctx, self + PRSOBJ_DST, a5);
    g_w32(ctx, self + PRSOBJ_DST2, a5);
    g_w32(ctx, self + PRSOBJ_SRC, src);
    g_w32(ctx, self + PRSOBJ_SRC_START, src);
    g_w32(ctx, self + PRSOBJ_SRC_CUR, src);
    g_w32(ctx, self + PRSOBJ_ARG_B, a6);
    g_w32(ctx, self + PRSOBJ_TAIL_BUF, K_scrb_TailBuf);
    while (g_u32(ctx, self + PRSOBJ_END) == 0) {
        while ((guest_call(ctx, K_Random_StepLfsr, self) & 0xFF) != 0) {      /* a literal byte */
            const u32 dst = guest_call(ctx, K_Mem_CopyThunk2, self);
            const u32 b = guest_call(ctx, K_Stream_ReadByteAdvance, self);
            g_w8(ctx, dst, b);
            pos++;
        }
        u32 len, from;
        if ((guest_call(ctx, K_Random_StepLfsr, self) & 0xFF) != 0) {          /* long copy */
            const u32 b0 = guest_call(ctx, K_Stream_ReadByteAdvance, self) & 0xFF;
            const u32 b1 = guest_call(ctx, K_Stream_ReadByteAdvance, self) & 0xFF;
            if ((b1 | b0) == 0) break;                                          /* end of data */
            from = (b1 << 5) + ((b0 >> 3) - 0x2000u);
            len = b0 & 7;
            if (len != 0) len += 2;
            else len = (guest_call(ctx, K_Stream_ReadByteAdvance, self) & 0xFF) + 1;
        } else {                                                                /* short copy */
            const u32 hi = guest_call(ctx, K_Random_StepLfsr, self);
            const u32 lo = guest_call(ctx, K_Random_StepLfsr, self) & 0xFF;
            len = ((hi << 1) & 0x1FE) + (lo + 2);
            from = (guest_call(ctx, K_Stream_ReadByteAdvance, self) & 0xFF) - 0x100u;
        }
        from += pos;
        for (; len != 0; len--) {
            const u32 dst = guest_call(ctx, K_Mem_CopyThunk2, self);
            const u32 b = guest_call(ctx, K_Buffer_ReadByte, self, from);
            g_w8(ctx, dst, b);
            pos++;
            from++;
        }
    }
    if (g_u32(ctx, self + PRSOBJ_END) != 0) {
        guest_call(ctx, K_Object_Clear10, self);
        ctx->gpr[3] = 0xFFFFFFFFu;
        return;
    }
    const u32 tail = g_u32(ctx, self + PRSOBJ_TAIL_LEN);
    if (tail != 0) {
        guest_call(ctx, K_memcpy, g_u32(ctx, self + PRSOBJ_SRC) + (pos - tail), g_u32(ctx, self + PRSOBJ_TAIL_BUF), tail);
        g_w32(ctx, self + PRSOBJ_TAIL_LEN, 0);
    }
    guest_call(ctx, K_Object_Clear10, self);
    ctx->gpr[3] = pos;
}

/* PSO3_Struct3c_CopyU16Floats(dst, src) (original: 0x8024FBD8): four halves, three floats, ten words */
void port_Struct3c_CopyU16Floats(CPUState* ctx) {
    const u32 d = ctx->gpr[3], s = ctx->gpr[4];
    for (u32 i = 0; i < 8; i += 2) { ctx->gpr[0] = mem_read16(ctx, s + i); mem_write16(ctx, d + i, (u16)ctx->gpr[0]); }
    for (u32 i = 8; i < 0x14; i += 4) { R_LFS(0, s + i); R_STFS(0, d + i); }
    ctx->gpr[5] = rd(ctx, s + 0x14);
    for (u32 i = 0x14; i < 0x3C; i += 4) { ctx->gpr[0] = rd(ctx, s + i); mem_write32(ctx, d + i, ctx->gpr[0]); }
}
