/* BML archive and model REL loaders: the readers the Caelum Modkit's BML / REL writers follow
 * (tools/caelum_modkit/bml_archive.py, chunk_writer.py). Read against the PAL instructions and
 * the Ghidra decompilation; compared with the original PPC code by tools/check_modkit_loaders.py.
 * Not registered yet: registration waits for the recorded ports-off/on A/B.
 * See pso_ep3_caelum_modkit_port_scope.md, step 1. */
#include "port.h"
#include "core/asset_memory.h"

/* Guest memory through the recompiler's accessors, as the original code reaches it: an unmapped
 * address (a null pointer after a failed allocation) is ignored / reads 0 there, where the g_*
 * helpers would wrap it onto RAM. */
#define g_u32(c, a) mem_read32((c), (a))
#define g_s32(c, a) ((s32)mem_read32((c), (a)))
#define g_s16(c, a) ((s32)(int16_t)mem_read16((c), (a)))
#define g_u8(c, a) ((u32)mem_read8((c), (a)))
#define g_s8(c, a) ((s32)(int8_t)mem_read8((c), (a)))
#define g_w32(c, a, v) mem_write32((c), (a), (u32)(v))
#define g_w8(c, a, v) mem_write8((c), (a), (u8)(v))


enum {
    /* globals (r13-relative) */
    BML_HEADER_BUF = -0x5DD8,   /* u32: the header read buffer */
    BML_HEADER = -0x5DD4,       /* u32: header of the archive being read (Bml_LoadExec) */
    BML_ENTRY = -0x5DD0,        /* u32: current 0x40-byte entry */
    BML_TEX_INDEX = -0x5DCC,    /* s32: texture being loaded (Bml_LoadExec) */
    BML_READ_BUF = -0x5DC8,     /* u32: the temporary read buffer (Bml_LoadExec) */
    BML_COMPRESSED = -0x5DE8,   /* s8: header +8 == 'P' */
    BML_LOADING = -0x5DE0,      /* u32: set while loading synchronously */
    TMP_BUF = -0x5DE4,          /* u32: the shared temporary buffer */
    DECODE_BUF = -0x5ED0,       /* u32: the 0x80000-byte decode buffer */
    LOAD_NAME = -0x5C28,        /* u32: name of the file being read (for error reports) */
    LOAD_NAME_DEFAULT = -0x7ED8,
    /* the model object */
    BM_FLAGS = 0, BM_MODELS_DONE = 4, BM_MOTIONS_DONE = 8, BM_TEXTURES_DONE = 0xC, BM_STATE = 0x10,
    BM_READER = 0x42C, BM_SLOTS = 0x430, BM_MOTION_SLOTS = 0x434, BM_MODELS = 0x438, BM_MOTIONS = 0x43C,
    BM_PENDING = 0x440,
    MAX_STORED = 0x37000,       /* the shared temporary buffer's size in bytes */
    BML_MAX_HEADER_SECTORS = 0x4000,
    BML_ENTRY_SIZE = 0x40,      /* header and entry records are 0x40 bytes; the header is entry 0 */
    BM_USER_A = 0x41C, BM_USER_B = 0x420, BM_USER_C = 0x424,   /* the three values the creator stores */
    BM_REQUESTS = 0x18,         /* 0x100 words, cleared at creation (async requests are appended at 0x18) */
    /* model flags (BM_FLAGS) */
    BMF_SYNC = 1, BMF_ASYNC = 2, BMF_QUIET = 4, BMF_REQUESTED = 0x100, BMF_CANCEL = 0x200,
    BMF_EMBEDDED_TEX = 0x800,   /* header +9: the textures are inside the archive */
    /* one 16-byte model slot (BM_SLOTS) */
    SLOT_FLAGS = 0, SLOT_MODEL = 8, SLOT_TEXLIST = 0xC,
    SLOT_LOADED = 1, SLOT_FAILED = 2,   /* SLOT_FLAGS bits */
    MOTION_SLOT_CHUNK = 4,      /* one 8-byte motion slot (BM_MOTION_SLOTS) */
    /* BML archive header (entry 0) and entries */
    BMLH_PACKED = 8, BMLH_EMBEDDED_TEX = 9,
    BMLE_STORED_SIZE = 0x20, BMLE_DECODED_SIZE = 0x28, BMLE_TEXTURE_SIZE = 0x2C,
    /* the model-load request handed to the BinModel callbacks */
    LREQ_NAME = 0, LREQ_MODEL_RESULT = 4, LREQ_TEXLIST_RESULT = 8, LREQ_MODEL = 0xC, LREQ_SLOT = 0x10, LREQ_SIZE = 0x14,
    /* asynchronous reader (Bml_OpenAsyncRead) */
    RD_VTABLE = 0x18, RD_HANDLE = 0x1C, RD_OPEN = 0x20, RD_ARAM_INDEX = 0x24, RD_ARAM_POS = 0x48,
    ARAM_REC_STRIDE = 0x48, ARAM_REC_ADDRESS = 0x40, ARAM_REC_SIZE = 0x44,
    /* the 0x68-byte file request (File_GetSizeByName) */
    FREQ_ACTIVE = 0, FREQ_NAME = 8, FREQ_BUFFER = 0x28, FREQ_BYTES = 0x2C, FREQ_SECTORS = 0x30,
    FREQ_CALLBACK = 0x40, FREQ_CALLBACK_ARG = 0x44,
    /* stack slots */
    STK_NAME_BUF = 8,           /* 0x20-byte file name buffer (LoadByName, LoadTextureSub, ReplaceExt) */
    BINMODEL_TEXKEY_COUNT = 0x418,  /* as rules/rules.c */
    PAGEDINFO_MODEL = 0x104,    /* TPagedInfoScreen: model (TBinModel), as sys/cfigure_creature_base.c */
    /* TFileEntry (as sys/obj_enemy_base.c); +0 points to the name */
    STK_FILE_ENTRY = 8, FILEENT_BUFFER = 0x1C, FILEENT_SIZE = 0x20, FILEENT_NAME = 0x28,   /* name: 0x11 bytes */
    STK_STREAM = 0x28           /* TGStream object of the synchronous archive read */
};

static const u32
    K_Object_ClearFields43 = PSO3_Object_ClearFields43, K_OperatorNew = PSO3_OperatorNew_800A5494, K_Frame_RunForever = PSO3_Frame_RunForever,
    K_TGStream_Open = PSO3_TGStream_Sub2, K_TGStream_Size = PSO3_Global_Get5b68, K_TGStream_Close = PSO3_TGStream_Sub1,
    K_ReadStream = PSO3_BinModel_ReadStream, K_AlignUp = PSO3_Global_AlignUp5b70, K_Nop = PSO3_Nop, K_VarArgs = PSO3_VarArgs_SaveRegisters,
    K_SysAlloc2 = PSO3_SysAlloc2_8002C6BC, K_SysFree = PSO3_SysFreeIfNotNull_8002C674, K_PRS_Decompress = PSO3_PRS_Decompress,
    K_Bml_RegisterModel = PSO3_Bml_RegisterModel, K_Bml_RegisterMotion = PSO3_Bml_RegisterMotion, K_Gvr_UploadToGX = PSO3_Gvr_UploadToGX_8038C7E0,
    K_strncpy = SDK_strncpy, K_strcat = SDK_strcat, K_strcmp = SDK_strcmp, K_memset = SDK_memset,
    K_SetFlag400 = PSO3_Object_SetFlag400AndNotify, K_Str_CopyN11 = PSO3_Str_CopyN11, K_TmpBuf_Alloc = PSO3_TmpBuf_Alloc,
    K_TmpBuf_Release = PSO3_TmpBuf_Release_8001B6E0, K_TmpBuf_ReleaseByKey = PSO3_TmpBuf_ReleaseByKey, K_MarkForDelete = PSO3_UIObject_MarkForDelete_80017B74,
    K_Heap_Alloc = PSO3_Heap_Alloc_80134514, K_Globals5C20_Clear = PSO3_Globals5C20_Clear, K_Get20B = PSO3_Object_Get20B,
    K_GetFsizeSct = PSO3_ADXF_GetFsizeSct_Thunk, K_LoadToBuffer = PSO3_TGStream_gsSctLoadFile, K_File_GetSizeImpl = PSO3_File_GetSizeImpl,
    K_gsSctLoadFile = PSO3_TGStream_gsSctLoadFile_Thunk, K_ParseChunkInArena = PSO3_TBinModel_ParseChunkInArena, K_AppendAt18 = PSO3_Object_AppendAt18,
    K_Adx_QueryFileSize = PSO3_Adx_QueryFileSize, K_ADXF_Open = SDK_ADXF_Open, K_ADXF_GetFsizeByte = SDK_ADXF_GetFsizeByte,
    K_ADXF_GetFsizeSct = SDK_ADXF_GetFsizeSct, K_ADXF_Close = SDK_ADXF_Close, K_ADXF_ReadNw = SDK_ADXF_ReadNw,
    K_ADXF_GetStat = SDK_ADXF_GetStat, K_Heap_Alloc68 = PSO3_Heap_AllocFromViaThunk, K_FileReq_Ctor = PSO3_List_PushFront,
    K_memcpy = 0x8038CF18u, K_Reader_BaseCtor = PSO3_TObject_Ctor_80134A60, K_Reader_Track = PSO3_Global_StoreTripleB,
    K_Aram_Read = PSO3_Aram_ReadSync, K_File_GetSize = PSO3_File_GetSize_8004D4B4, K_File_Load = PSO3_SetGlobal5C28_Call59138,
    K_Object_CtorThunk17 = PSO3_Object_CtorThunk17, K_RelFile_ApplyRelocations = PSO3_RelFile_ApplyRelocations, K_FileEntry_Ctor = PSO3_Object_CtorThunk26,
    K_FileEntry_Dtor = PSO3_TFileEntry_Dtor;

static const u32 GVR_EXT = GUEST_R2 - 0x7E90u;     /* the extension string Filename_ReplaceExt appends */
/* Set by the host around a synchronous load of an archive whose +9 promises embedded textures it does not hold
 * (Episode III creature BMLs, laid out in 0x800 steps): +9 is then read as 0 (runtime/caelum_scene.h). */
int port_bml_ignore_flag9;
static const u32 DOT = GUEST_R2 - 0x6EB8u;
static const u32 CB_MODEL = PSO3_BinModel_LoadBinModelCallBack, CB_MOTION = PSO3_BinModel_LoadBinMotionCallBack, CB_TEXTURE = PSO3_TBinModel_CheckAsyncDone_Thunk;
static const u32 ARAM_TABLE = G_ADXTBL, ARAM_COUNT = 0x80581F20u - 0x405Cu, READER_VTABLE = G_VT_TADXSTREAMHOLDER;

/* the frame and the callee-saved registers an stmw at `offset` writes */
static u32 frame(CPUState* ctx, u32 size, u32 first, u32 offset) {
    u32 sp = port_frame_enter(ctx, size);
    for (u32 r = first; r < 32; r++) g_w32(ctx, sp + offset + (r - first) * 4, ctx->gpr[r]);
    return sp;
}
static void no_float_args(CPUState* ctx) { ctx->cr &= ~(0x80000000u >> 6); }
static void report(CPUState* ctx, u32 fmt, u32 a, u32 b) { no_float_args(ctx); guest_call(ctx, K_Nop, fmt, a, b); }
/* srawi 11 + addze: signed division by 2048, rounding toward zero */
static s32 sectors(s32 bytes) { return bytes / 0x800; }

/** 8001B90C PSO3_BinModel_LoadTextureSub (53 instructions). r3 model, r4 member name, r5 index.
 * Loads <name>.gvr into the shared temporary buffer and uploads it to the index's texture slot:
 * slot flag 1 when it loaded, 2 (and a report unless flag 4) when it didn't; a file over the read
 * buffer (0x37000) is reported and skipped. */
void port_BinModel_LoadTextureSub(CPUState* ctx) {
    const u32 self = ctx->gpr[3], name = ctx->gpr[4], index = ctx->gpr[5];
    const u32 sp = frame(ctx, 0x30, 30, 0x28);
    /* <name>.gvr into the stack name buffer, then read it into the shared temporary buffer */
    guest_call(ctx, PSO3_Filename_ReplaceExt, sp + STK_NAME_BUF, name, GVR_EXT);
    const s32 size = (s32)guest_call(ctx, K_LoadToBuffer, sp + STK_NAME_BUF, g_u32(ctx, SMALL_DATA(TMP_BUF)));
    /* too big for the buffer: report only */
    if (size > MAX_STORED) {
        report(ctx, G_STR_LOAD_TEXTURE_SUB_PCT_S_TOO_LARGE, sp + STK_NAME_BUF, 0);
    } else if (size > 0) {
        /* loaded: upload to the slot's texture list, mark the slot loaded */
        const u32 slot = g_u32(ctx, self + BM_SLOTS) + (index << 4);
        guest_call(ctx, K_Gvr_UploadToGX, g_u32(ctx, SMALL_DATA(TMP_BUF)), g_u32(ctx, slot + SLOT_TEXLIST));
        const u32 again = g_u32(ctx, self + BM_SLOTS) + (index << 4);
        g_w32(ctx, again, g_u32(ctx, again) | SLOT_LOADED);
    } else {
        /* missing: mark the slot failed (report unless quiet) */
        const u32 slot = g_u32(ctx, self + BM_SLOTS) + (index << 4);
        g_w32(ctx, slot, g_u32(ctx, slot) | SLOT_FAILED);
        if (!(g_u32(ctx, self + BM_FLAGS) & BMF_QUIET)) report(ctx, G_STR_LOAD_TEXTURE_SUB_PCT_S_LOAD_FAILED, sp + STK_NAME_BUF, 0);
    }
    port_frame_leave(ctx, 0x30);
}

/* the cancel check every Bml_LoadExec state starts with: flag 0x200 aborts to state 9 */
static int cancelled(CPUState* ctx, u32 self) {
    if (!(g_u32(ctx, self + BM_FLAGS) & BMF_CANCEL)) return 0;
    guest_call(ctx, K_Globals5C20_Clear);
    if (g_u32(ctx, self + BM_READER)) {
        guest_call(ctx, K_MarkForDelete, g_u32(ctx, self + BM_READER));
        g_w32(ctx, self + BM_READER, 0);
    }
    g_w32(ctx, self + BM_STATE, 9);
    return 1;
}
static void drop_reader(CPUState* ctx, u32 self) {
    if (g_u32(ctx, self + BM_READER)) {
        guest_call(ctx, K_MarkForDelete, g_u32(ctx, self + BM_READER));
        g_w32(ctx, self + BM_READER, 0);
    }
}
static u32 new_reader(CPUState* ctx, u32 name) {
    u32 reader = guest_call(ctx, K_Heap_Alloc, 0x4C);
    if (reader) reader = guest_call(ctx, PSO3_Bml_OpenAsyncRead, reader, name);
    return reader;
}

/** 8001BA20 PSO3_Bml_LoadExec (480 instructions): the asynchronous BML reader, one step per call.
 * r3 model, r4 archive name; returns 0 while working, 1 when done, -1 on failure (state 11).
 * State (+0x10): 0 open and read the header sectors; 1 wait; 2 read the next model (whole
 * 0x800-byte sectors of its stored size); 3 wait, decode ('P') and register it; 4 / 5 the same for
 * motions; 6 open the next texture file (<entry>.gvr) of a slot that wants one; 7 wait and upload it;
 * 9 / 10 release the temporary buffer and finish; 11 fail. Flag 0x200 cancels (state 9). */
void port_Bml_LoadExec(CPUState* ctx) {
    const u32 self = ctx->gpr[3], name = ctx->gpr[4];
    frame(ctx, 0x20, 28, 0x10);
    /* result 0 = still working; states that need no more work this call `continue` to the next one */
    s32 result = 0;
    for (;;) {
        const u32 state = g_u32(ctx, self + BM_STATE);
        if (state > 11) break;
        if (state == 0) {
            /* state 0: take a temporary buffer, open the archive and start reading its header sectors */
            g_w32(ctx, SMALL_DATA(BML_HEADER), 0);
            if (g_u32(ctx, self + BM_FLAGS) & BMF_CANCEL) { g_w32(ctx, self + BM_STATE, 9); break; }
            g_w32(ctx, SMALL_DATA(BML_TEX_INDEX), 0);
            g_w32(ctx, SMALL_DATA(BML_READ_BUF), guest_call(ctx, K_TmpBuf_Alloc, G_BINMODEL_TEMPBUF_A));
            drop_reader(ctx, self);
            g_w32(ctx, self + BM_READER, new_reader(ctx, name));
            const s32 count = sectors((s32)(((g_u32(ctx, self + BM_MODELS) + g_u32(ctx, self + BM_MOTIONS) + 1) << 6) + 0x7FF));
            if (count > BML_MAX_HEADER_SECTORS) { no_float_args(ctx); guest_call(ctx, K_VarArgs, G_STR_TOO_LARGE_BMLHEAD_SIZE_PCT_08X, (u32)count); }
            const u32 header = g_u32(ctx, SMALL_DATA(BML_HEADER_BUF));
            g_w32(ctx, SMALL_DATA(BML_HEADER), header);
            g_w32(ctx, SMALL_DATA(BML_ENTRY), header + BML_ENTRY_SIZE);
            guest_call(ctx, PSO3_Bml_StartRead, g_u32(ctx, self + BM_READER), (u32)count, header);
            g_w32(ctx, self + BM_STATE, 1);
            /* falls into state 1 */
        }
        if (state == 0 || state == 1) {
            /* state 1: wait for the header, note whether members are PRS-packed ('P') */
            if (cancelled(ctx, self)) break;
            if (!guest_call(ctx, PSO3_Bml_CheckReadDone, g_u32(ctx, self + BM_READER))) break;
            guest_call(ctx, K_Globals5C20_Clear);
            g_w8(ctx, SMALL_DATA(BML_COMPRESSED), g_u8(ctx, g_u32(ctx, SMALL_DATA(BML_HEADER)) + BMLH_PACKED) == 'P' ? 1 : 0);
            g_w32(ctx, self + BM_STATE, 2);
            continue;
        }
        if (state == 2 || state == 4) {
            /* states 2 / 4: start reading the next model / motion member, or move on when all are read */
            if (cancelled(ctx, self)) break;
            const int models = state == 2;
            const u32 done = g_u32(ctx, self + (models ? BM_MODELS_DONE : BM_MOTIONS_DONE));
            if ((s32)done >= (s32)g_u32(ctx, self + (models ? BM_MODELS : BM_MOTIONS))) {
                if (models) { g_w32(ctx, self + BM_STATE, 4); continue; }
                guest_call(ctx, K_Globals5C20_Clear);
                drop_reader(ctx, self);
                g_w32(ctx, SMALL_DATA(BML_ENTRY), g_u32(ctx, SMALL_DATA(BML_HEADER)) + BML_ENTRY_SIZE);
                g_w32(ctx, self + BM_STATE, 6);
                break;
            }
            const s32 compressed = g_s8(ctx, SMALL_DATA(BML_COMPRESSED));
            const s32 count = sectors((s32)g_u32(ctx, g_u32(ctx, SMALL_DATA(BML_ENTRY)) + BMLE_STORED_SIZE) + 0x7FF);
            if (compressed < 2 && compressed >= 0)
                guest_call(ctx, PSO3_Bml_StartRead, g_u32(ctx, self + BM_READER), (u32)count, g_u32(ctx, SMALL_DATA(BML_READ_BUF)));
            else
                report(ctx, G_STR_TBIN_MODEL_ILLEGAL_FILE_FORMAT, (u32)count, 0);
            g_w32(ctx, self + BM_STATE, models ? 3 : 5);
            continue;
        }
        if (state == 3 || state == 5) {
            /* states 3 / 5: the member arrived; decode if packed, register it, step to the next entry */
            if (cancelled(ctx, self)) break;
            if (!guest_call(ctx, PSO3_Bml_CheckReadDone, g_u32(ctx, self + BM_READER))) break;
            guest_call(ctx, K_Globals5C20_Clear);
            const int models = state == 3;
            const u32 counter = self + (models ? BM_MODELS_DONE : BM_MOTIONS_DONE);
            const s32 compressed = g_s8(ctx, SMALL_DATA(BML_COMPRESSED));
            if (compressed == 1) {
                const u32 block = guest_call(ctx, K_SysAlloc2, g_u32(ctx, g_u32(ctx, SMALL_DATA(BML_ENTRY)) + BMLE_DECODED_SIZE));
                if (block) {
                    guest_call(ctx, K_PRS_Decompress, g_u32(ctx, SMALL_DATA(BML_READ_BUF)), block);
                    const u32 n = g_u32(ctx, counter);
                    g_w32(ctx, counter, n + 1);
                    if (models)
                        guest_call(ctx, K_Bml_RegisterModel, self, g_u32(ctx, g_u32(ctx, SMALL_DATA(BML_ENTRY)) + BMLE_DECODED_SIZE), n, block);
                    else
                        guest_call(ctx, K_Bml_RegisterMotion, self, n, block);
                    guest_call(ctx, K_SysFree, block);
                } else {
                    report(ctx, models ? G_STR_TBIN_MODEL_CAN_T_MALLOC_LOADMODEL : G_STR_TBIN_MODEL_CAN_T_MALLOC_LOADMOTION, 0, 0);
                }
            } else if (compressed == 0) {
                const u32 n = g_u32(ctx, counter);
                g_w32(ctx, counter, n + 1);
                if (models)
                    guest_call(ctx, K_Bml_RegisterModel, self, g_u32(ctx, g_u32(ctx, SMALL_DATA(BML_ENTRY)) + BMLE_STORED_SIZE), n,
                               g_u32(ctx, SMALL_DATA(BML_READ_BUF)));
                else
                    guest_call(ctx, K_Bml_RegisterMotion, self, n, g_u32(ctx, SMALL_DATA(BML_READ_BUF)));
            }
            g_w32(ctx, SMALL_DATA(BML_ENTRY), g_u32(ctx, SMALL_DATA(BML_ENTRY)) + BML_ENTRY_SIZE);
            g_w32(ctx, self + BM_STATE, models ? 2 : 4);
            continue;
        }
        if (state == 6) {
            /* skip slots without a texture list */
            while (!g_u32(ctx, g_u32(ctx, self + BM_SLOTS) + (g_u32(ctx, SMALL_DATA(BML_TEX_INDEX)) << 4) + SLOT_TEXLIST)) {
                const s32 next = (s32)g_u32(ctx, SMALL_DATA(BML_TEX_INDEX)) + 1;
                g_w32(ctx, SMALL_DATA(BML_TEX_INDEX), (u32)next);
                g_w32(ctx, SMALL_DATA(BML_ENTRY), g_u32(ctx, SMALL_DATA(BML_ENTRY)) + BML_ENTRY_SIZE);
                if (next >= (s32)g_u32(ctx, self + BM_MODELS)) break;
            }
            if ((s32)g_u32(ctx, SMALL_DATA(BML_TEX_INDEX)) >= (s32)g_u32(ctx, self + BM_MODELS)) {
                guest_call(ctx, K_SetFlag400, self);
                g_w32(ctx, self + BM_STATE, 10);
                break;
            }
            guest_call(ctx, PSO3_Filename_ReplaceExt, 0, g_u32(ctx, SMALL_DATA(BML_ENTRY)), GVR_EXT);
            drop_reader(ctx, self);
            g_w32(ctx, self + BM_READER, new_reader(ctx, g_u32(ctx, SMALL_DATA(BML_ENTRY))));
            if (guest_call(ctx, K_Get20B, g_u32(ctx, self + BM_READER))) {
                const s32 count = (s32)guest_call(ctx, K_GetFsizeSct, g_u32(ctx, self + BM_READER));
                if (count > 0x6E && (!asset_memory_available(ctx) || count < 0 ||
                    (u64)(u32)count*2048 > asset_memory_capacity(ctx,g_u32(ctx,SMALL_DATA(BML_READ_BUF))))) {
                    report(ctx, G_STR_LOAD_BML_EXEC_PCT_S_TOO_LARGE_PCT_08, g_u32(ctx, SMALL_DATA(BML_ENTRY)), (u32)count << 11);
                    g_w32(ctx, SMALL_DATA(BML_TEX_INDEX), g_u32(ctx, SMALL_DATA(BML_TEX_INDEX)) + 1);
                    g_w32(ctx, SMALL_DATA(BML_ENTRY), g_u32(ctx, SMALL_DATA(BML_ENTRY)) + BML_ENTRY_SIZE);
                } else {
                    guest_call(ctx, PSO3_Bml_StartRead, g_u32(ctx, self + BM_READER), (u32)count, g_u32(ctx, SMALL_DATA(BML_READ_BUF)));
                }
                g_w32(ctx, self + BM_STATE, 7);
                continue;
            }
            const u32 slot = g_u32(ctx, self + BM_SLOTS) + (g_u32(ctx, SMALL_DATA(BML_TEX_INDEX)) << 4);
            g_w32(ctx, slot, g_u32(ctx, slot) | SLOT_FAILED);
            if (!(g_u32(ctx, self + BM_FLAGS) & BMF_QUIET)) report(ctx, G_STR_LOAD_BML_EXEC_PCT_S_LOAD_FAILED, g_u32(ctx, SMALL_DATA(BML_ENTRY)), 0);
            g_w32(ctx, SMALL_DATA(BML_TEX_INDEX), g_u32(ctx, SMALL_DATA(BML_TEX_INDEX)) + 1);
            g_w32(ctx, SMALL_DATA(BML_ENTRY), g_u32(ctx, SMALL_DATA(BML_ENTRY)) + BML_ENTRY_SIZE);
            break;
        }
        if (state == 7) {
            /* state 7: the texture file arrived; upload it, mark the slot loaded, go back to state 6 */
            if (cancelled(ctx, self)) break;
            if (!guest_call(ctx, PSO3_Bml_CheckReadDone, g_u32(ctx, self + BM_READER))) break;
            guest_call(ctx, K_Globals5C20_Clear);
            guest_call(ctx, K_Gvr_UploadToGX, g_u32(ctx, SMALL_DATA(BML_READ_BUF)),
                       g_u32(ctx, g_u32(ctx, self + BM_SLOTS) + (g_u32(ctx, SMALL_DATA(BML_TEX_INDEX)) << 4) + SLOT_TEXLIST));
            const u32 slot = g_u32(ctx, self + BM_SLOTS) + (g_u32(ctx, SMALL_DATA(BML_TEX_INDEX)) << 4);
            g_w32(ctx, slot, g_u32(ctx, slot) | SLOT_LOADED);
            g_w32(ctx, SMALL_DATA(BML_TEX_INDEX), g_u32(ctx, SMALL_DATA(BML_TEX_INDEX)) + 1);
            g_w32(ctx, SMALL_DATA(BML_ENTRY), g_u32(ctx, SMALL_DATA(BML_ENTRY)) + BML_ENTRY_SIZE);
            g_w32(ctx, self + BM_TEXTURES_DONE, g_u32(ctx, self + BM_TEXTURES_DONE) + 1);
            g_w32(ctx, self + BM_STATE, 6);
            drop_reader(ctx, self);
            continue;
        }
        if (state == 8) break;
        if (state == 9) g_w32(ctx, self + BM_STATE, 10);
        /* 9, 10: done; 11: failed */
        guest_call(ctx, K_TmpBuf_Release, G_BINMODEL_TEMPBUF_A);
        g_w32(ctx, SMALL_DATA(BML_HEADER), 0);
        result = state == 11 ? -1 : 1;
        break;
    }
    ctx->gpr[3] = (u32)result;
    port_frame_leave(ctx, 0x20);
}

/** 8001C244 PSO3_TBinModel_CheckAsyncDone (28 instructions). r3 model. When every requested model,
 * motion and texture has arrived (+0x438 <= +4, +0x43C <= +8, +0x440 <= +0xC): mark the model
 * loaded, clear +0x418 and release the "TBinModel_REQ" temporary buffer. */
void port_TBinModel_CheckAsyncDone(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    frame(ctx, 0x10, 31, 0xC);
    if ((s32)g_u32(ctx, self + BM_MODELS) <= (s32)g_u32(ctx, self + BM_MODELS_DONE) &&
        (s32)g_u32(ctx, self + BM_MOTIONS) <= (s32)g_u32(ctx, self + BM_MOTIONS_DONE) &&
        (s32)g_u32(ctx, self + BM_PENDING) <= (s32)g_u32(ctx, self + BM_TEXTURES_DONE)) {
        guest_call(ctx, K_SetFlag400, self);
        g_w32(ctx, self + BINMODEL_TEXKEY_COUNT, 0);
        guest_call(ctx, K_TmpBuf_ReleaseByKey, G_BINMODEL_TEMPBUF_B);
    }
    port_frame_leave(ctx, 0x10);
}

/** 8001C2B4 PSO3_TBinModel_CheckAsyncDone_Thunk (20 instructions): a texture request finished.
 * r3 {model, slot}: count it, check the model, set the slot's loaded flag. */
void port_TBinModel_CheckAsyncDone_Thunk(CPUState* ctx) {
    const u32 request = ctx->gpr[3];
    frame(ctx, 0x10, 31, 0xC);
    const u32 model = g_u32(ctx, request);
    g_w32(ctx, model + BM_TEXTURES_DONE, g_u32(ctx, model + BM_TEXTURES_DONE) + 1);
    guest_call(ctx, PSO3_TBinModel_CheckAsyncDone, g_u32(ctx, request));
    const u32 slot = g_u32(ctx, request + 4);
    g_w32(ctx, slot, g_u32(ctx, slot) | SLOT_LOADED);
    port_frame_leave(ctx, 0x10);
}

/** 8001C304 PSO3_BinModel_LoadBinMotionCallBack (33 instructions). r3 {result pointer, model}: parse
 * the motion chunk the request read (into the shared temporary buffer), store it, count it. */
void port_BinModel_LoadBinMotionCallBack(CPUState* ctx) {
    const u32 request = ctx->gpr[3];
    const u32 sp = frame(ctx, 0x20, 30, 0x18);
    g_w32(ctx, g_u32(ctx, request), 0);
    g_w32(ctx, sp + 0xC, 0);
    const u32 motion = guest_call(ctx, K_ParseChunkInArena, g_u32(ctx, request + 4), g_u32(ctx, SMALL_DATA(TMP_BUF)), sp + 0xC, sp + 8);
    if (!motion) report(ctx, G_STR_LOAD_BIN_MOTION_CALL_BACK_ILLEGAL_FO, 0, 0);
    g_w32(ctx, g_u32(ctx, request), motion);
    const u32 model = g_u32(ctx, request + 4);
    g_w32(ctx, model + BM_MOTIONS_DONE, g_u32(ctx, model + BM_MOTIONS_DONE) + 1);
    guest_call(ctx, PSO3_TBinModel_CheckAsyncDone, g_u32(ctx, request + 4));
    port_frame_leave(ctx, 0x20);
}

/** 8001C388 PSO3_BinModel_LoadBinModelCallBack (84 instructions). r3 request {name, model result,
 * texture list result, model, slot, size}: walk the chunks the request read while the offset is
 * below its size. NJTL: store it and request <name>.gvr (Adx_QueryFileSize with the texture
 * callback), counting it as pending; NJCM: store it and count the model; anything else is reported. */
void port_BinModel_LoadBinModelCallBack(CPUState* ctx) {
    const u32 request = ctx->gpr[3];
    const u32 sp = frame(ctx, 0x50, 29, 0x44);
    g_w32(ctx, sp + 0x10, 0);
    while (g_u32(ctx, sp + 0x10) < g_u32(ctx, request + LREQ_SIZE)) {
        const u32 chunk = guest_call(ctx, K_ParseChunkInArena, g_u32(ctx, request + LREQ_MODEL), g_u32(ctx, SMALL_DATA(TMP_BUF)), sp + 0x10, sp + 0xC);
        const s32 tag = (s32)g_u32(ctx, sp + 0xC);
        if (tag == 0x4E4A544C) {                                  /* NJTL */
            const u32 texlist = g_u32(ctx, request + LREQ_TEXLIST_RESULT);
            g_w32(ctx, texlist, chunk);
            g_w32(ctx, sp + 0x14, g_u32(ctx, request + LREQ_MODEL));
            g_w32(ctx, sp + 0x18, g_u32(ctx, request + LREQ_SLOT));
            guest_call(ctx, PSO3_Filename_ReplaceExt, sp + 0x1C, g_u32(ctx, request), GVR_EXT);
            const s32 r = (s32)guest_call(ctx, K_Adx_QueryFileSize, sp + 0x1C, g_u32(ctx, texlist), CB_TEXTURE, sp + 0x14, sp + 8);
            if (r >= 0) {
                guest_call(ctx, K_AppendAt18, g_u32(ctx, request + LREQ_MODEL), g_u32(ctx, sp + 8));
                const u32 model = g_u32(ctx, request + LREQ_MODEL);
                g_w32(ctx, model + BM_PENDING, g_u32(ctx, model + BM_PENDING) + 1);
            } else if (!(g_u32(ctx, g_u32(ctx, request + LREQ_MODEL) + BM_FLAGS) & BMF_QUIET)) {
                report(ctx, G_STR_LOAD_BIN_MODEL_CALL_BACK_PCT_S_ERROR, sp + 0x1C, (u32)r);
            }
        } else if (tag < 0x4E4A544C && tag == 0x4E4A434D) {       /* NJCM */
            g_w32(ctx, g_u32(ctx, request + LREQ_MODEL_RESULT), chunk);
            const u32 model = g_u32(ctx, request + LREQ_MODEL);
            g_w32(ctx, model + BM_MODELS_DONE, g_u32(ctx, model + BM_MODELS_DONE) + 1);
        } else {
            report(ctx, G_STR_LOAD_BIN_MODEL_CALL_BACK_ILLEGAL_MOD, 0, 0);
        }
    }
    guest_call(ctx, PSO3_TBinModel_CheckAsyncDone, g_u32(ctx, request + LREQ_MODEL));
    port_frame_leave(ctx, 0x50);
}

/** 8001C630 PSO3_BinModel_LoadBinMotion (55 instructions). r3 model, r4 file, r5 index: read the
 * motion file into the temporary buffer and register its chunk in motion slot r5. Returns 0 when the
 * file is missing, else 1. */
void port_BinModel_LoadBinMotion(CPUState* ctx) {
    const u32 self = ctx->gpr[3], name = ctx->gpr[4], index = ctx->gpr[5];
    const u32 sp = frame(ctx, 0x20, 29, 0x14);
    const u32 slot = index << 3;
    g_w32(ctx, g_u32(ctx, self + BM_MOTION_SLOTS) + slot + MOTION_SLOT_CHUNK, 0);
    const s32 size = (s32)guest_call(ctx, K_gsSctLoadFile, name, g_u32(ctx, SMALL_DATA(TMP_BUF)));
    u32 result = 0;
    if (size == 0) {
        report(ctx, G_STR_LOAD_BIN_MOTION_PCT_S_LOAD_FAILED, name, 0);
    } else {
        if (size > MAX_STORED) report(ctx, G_STR_LOAD_BIN_MOTION_TMPBUF_OVERFLOW_PCT, (u32)(size - MAX_STORED), 0);
        g_w32(ctx, sp + 0xC, 0);
        const u32 motion = guest_call(ctx, K_ParseChunkInArena, self, g_u32(ctx, SMALL_DATA(TMP_BUF)), sp + 0xC, sp + 8);
        if (!motion) report(ctx, G_STR_LOAD_BIN_MOTION_ILLEGAL_FORMAT, 0, 0);
        g_w32(ctx, g_u32(ctx, self + BM_MOTION_SLOTS) + slot + MOTION_SLOT_CHUNK, motion);
        result = 1;
    }
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x20);
}

/** 8001C70C PSO3_BinModel_LoadBinModel (59 instructions). r3 model, r4 file, r5 index: read the model
 * file into the temporary buffer, register its chunks (NJTL / NJCM) in slot r5 and load its texture
 * file when it has a texture list. Returns 0 when the file is missing, else 1. */
void port_BinModel_LoadBinModel(CPUState* ctx) {
    const u32 self = ctx->gpr[3], name = ctx->gpr[4], index = ctx->gpr[5];
    frame(ctx, 0x20, 27, 0xC);
    const u32 slot = index << 4;
    g_w32(ctx, g_u32(ctx, self + BM_SLOTS) + slot + SLOT_MODEL, 0);
    g_w32(ctx, g_u32(ctx, self + BM_SLOTS) + slot + SLOT_TEXLIST, 0);
    const s32 size = (s32)guest_call(ctx, K_File_GetSizeImpl, name);
    u32 result = 0;
    if (size <= 0) {
        report(ctx, G_STR_LOAD_BIN_MODEL_PCT_S_LOAD_FAILED, name, 0);
    } else {
        if (size > MAX_STORED) report(ctx, G_STR_LOAD_BIN_MODEL_TMPBUF_OVERFLOW_PCT_X, (u32)(size - MAX_STORED), 0);
        guest_call(ctx, K_gsSctLoadFile, name, g_u32(ctx, SMALL_DATA(TMP_BUF)));
        guest_call(ctx, K_Bml_RegisterModel, self, (u32)size, index, g_u32(ctx, SMALL_DATA(TMP_BUF)));
        if (g_u32(ctx, g_u32(ctx, self + BM_SLOTS) + slot + SLOT_TEXLIST)) guest_call(ctx, PSO3_BinModel_LoadTextureSub, self, name, index);
        result = 1;
    }
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x20);
}

/* the slot table: +0, +8, +0xC cleared per slot (16 bytes); +4 is left as allocated */
static void make_slots(CPUState* ctx, u32 self) {
    if ((s32)g_u32(ctx, self + BM_MODELS) > 0) {
        g_w32(ctx, self + BM_SLOTS, guest_call(ctx, K_OperatorNew, g_u32(ctx, self + BM_MODELS) << 4));
        for (s32 i = 0; i < (s32)g_u32(ctx, self + BM_MODELS); i++) {
            const u32 at = (u32)i << 4;
            g_w32(ctx, g_u32(ctx, self + BM_SLOTS) + at, 0);
            g_w32(ctx, g_u32(ctx, self + BM_SLOTS) + at + SLOT_MODEL, 0);
            g_w32(ctx, g_u32(ctx, self + BM_SLOTS) + at + SLOT_TEXLIST, 0);
        }
    }
    if ((s32)g_u32(ctx, self + BM_MOTIONS) > 0) {
        g_w32(ctx, self + BM_MOTION_SLOTS, guest_call(ctx, K_OperatorNew, g_u32(ctx, self + BM_MOTIONS) << 3));
        for (s32 i = 0; i < (s32)g_u32(ctx, self + BM_MOTIONS); i++)
            g_w32(ctx, g_u32(ctx, self + BM_MOTION_SLOTS) + ((u32)i << 3) + MOTION_SLOT_CHUNK, 0);
    }
}

/* one member read from the open stream: allocate, read `size`, align, decode, free (the original's
 * order of calls); returns 0 when the allocation failed */
static u32 read_packed(CPUState* ctx, u32 stream, s32 size, u32 align) {
    const u32 block = guest_call(ctx, K_SysAlloc2, (u32)size + 0x800);
    guest_call(ctx, K_ReadStream, stream, block, (u32)size);
    guest_call(ctx, K_AlignUp, stream, align);
    guest_call(ctx, K_PRS_Decompress, block, g_u32(ctx, SMALL_DATA(DECODE_BUF)));
    guest_call(ctx, K_SysFree, block);
    return block;
}

/* TBinModel fields (named in readability round 3). */
enum {
    BMDESC_MODEL_COUNT = 0xC,   /* s16 number of models in the archive (descriptor) */
    BMDESC_MOTION_COUNT = 0xE,   /* s16 number of motions in the archive (descriptor) */
};

/** 8001C990 PSO3_TBinModel_LoadByName (385 instructions): the synchronous BML reader every NPC
 * loader uses. r3 model, r4 flags, r5 descriptor {name, .., s16 models at +0xC, s16 motions at
 * +0xE}, r6-r8 stored at +0x41C..+0x424, r9 per-motion skip list (or 0). Returns the model.
 * Flag 1: read now. The header is (models + motions + 1) * 0x40 bytes in whole 0x800-byte sectors
 * (at most 0x4000); header +8 'P' = PRS members; header +9 non-zero = embedded textures, every
 * read aligned to 0x20 (else 0x800 and textures load by name afterwards). Then, per model entry,
 * the stored size at +0x20 is read (decoded into the 0x80000-byte buffer when 'P'), its chunks
 * registered, and - when embedded and the model registered a texture list - the texture (+0x2C,
 * always PRS) read and uploaded; then each motion entry the same way, unless the skip list says
 * so. Flag 2 (asynchronous): only record the name for Bml_LoadExec. */
void port_TBinModel_LoadByName(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4], desc = ctx->gpr[5];
    const u32 a = ctx->gpr[6], b = ctx->gpr[7], c = ctx->gpr[8], skip = ctx->gpr[9];
    const u32 sp = frame(ctx, 0x90, 21, 0x64);
    const u32 stream = sp + STK_STREAM;
    guest_call(ctx, K_Object_ClearFields43, self);
    g_w32(ctx, self + BM_FLAGS, flags | BMF_REQUESTED);
    g_w32(ctx, self + BM_USER_A, a);
    g_w32(ctx, self + BM_USER_B, b);
    g_w32(ctx, self + BM_USER_C, c);
    g_w32(ctx, self + BM_MODELS, (u32)(s32)g_s16(ctx, desc + BMDESC_MODEL_COUNT));
    g_w32(ctx, self + BM_MOTIONS, (u32)(s32)g_s16(ctx, desc + BMDESC_MOTION_COUNT));
    make_slots(ctx, self);
    const u32 mode = g_u32(ctx, self + BM_FLAGS);
    if (mode & BMF_SYNC) {
        guest_call(ctx, K_Frame_RunForever);
        g_w32(ctx, SMALL_DATA(BML_LOADING), 1);
        guest_call(ctx, K_TGStream_Open, stream, g_u32(ctx, desc), 0);
        if ((s32)guest_call(ctx, K_TGStream_Size, stream) <= 0) {
            report(ctx, G_STR_TBIN_MODEL_PCT_S_NOT_FOUND, g_u32(ctx, desc), 0);
            g_w32(ctx, self + BM_MOTIONS, 0);
            g_w32(ctx, self + BM_MODELS, 0);
            guest_call(ctx, K_TGStream_Close, stream, 0xFFFFFFFFu);
            ctx->gpr[3] = self;
            port_frame_leave(ctx, 0x90);
            return;
        }
        const s32 count = sectors((s32)(((g_u32(ctx, self + BM_MODELS) + g_u32(ctx, self + BM_MOTIONS) + 1) << 6) + 0x7FF));
        if (count > BML_MAX_HEADER_SECTORS) { no_float_args(ctx); guest_call(ctx, K_VarArgs, G_STR_TOO_LARGE_BMLHEAD_SIZE_PCT_08X, (u32)count); }
        const u32 header = g_u32(ctx, SMALL_DATA(BML_HEADER_BUF));
        guest_call(ctx, K_ReadStream, stream, header, (u32)count << 11);
        g_w8(ctx, SMALL_DATA(BML_COMPRESSED), g_u8(ctx, header + BMLH_PACKED) == 'P' ? 1 : 0);
        u32 align = 0x800;
        if (g_s8(ctx, header + BMLH_EMBEDDED_TEX) && !port_bml_ignore_flag9) {
            align = 0x20;
            g_w32(ctx, self + BM_FLAGS, g_u32(ctx, self + BM_FLAGS) | BMF_EMBEDDED_TEX);
        }
        u32 entry = header + BML_ENTRY_SIZE;
        for (s32 i = 0; i < (s32)g_u32(ctx, self + BM_MODELS); i++, entry += BML_ENTRY_SIZE) {
            const u32 slot_at = (u32)i << 4;
            const s32 size = (s32)g_u32(ctx, entry + BMLE_STORED_SIZE);
            if (size > MAX_STORED) report(ctx, G_STR_TBIN_MODEL_TMPBUF_OVERFLOW_PCT_X, (u32)(size - MAX_STORED), 0);
            if (g_u8(ctx, SMALL_DATA(BML_COMPRESSED)) == 1) {
                const u32 block = guest_call(ctx, K_SysAlloc2, (u32)size + 0x800);
                if (block) {
                    g_w32(ctx, SMALL_DATA(LOAD_NAME), g_u32(ctx, desc));
                    guest_call(ctx, K_ReadStream, stream, block, (u32)size);
                    guest_call(ctx, K_AlignUp, stream, align);
                    g_w32(ctx, SMALL_DATA(LOAD_NAME), g_u32(ctx, SMALL_DATA(LOAD_NAME_DEFAULT)));
                    guest_call(ctx, K_PRS_Decompress, block, g_u32(ctx, SMALL_DATA(DECODE_BUF)));
                    guest_call(ctx, K_SysFree, block);
                    guest_call(ctx, K_Bml_RegisterModel, self, (u32)size, (u32)i, g_u32(ctx, SMALL_DATA(DECODE_BUF)));
                } else {
                    report(ctx, G_STR_TBIN_MODEL_PCT_S_MALLOC_FAILED, g_u32(ctx, desc), 0);
                }
            } else {
                guest_call(ctx, K_ReadStream, stream, g_u32(ctx, SMALL_DATA(DECODE_BUF)), (u32)size);
                guest_call(ctx, K_AlignUp, stream, align);
                g_w32(ctx, SMALL_DATA(LOAD_NAME), g_u32(ctx, SMALL_DATA(LOAD_NAME_DEFAULT)));
                guest_call(ctx, K_Bml_RegisterModel, self, (u32)size, (u32)i, g_u32(ctx, SMALL_DATA(DECODE_BUF)));
            }
            if (!(g_u32(ctx, self + BM_FLAGS) & BMF_EMBEDDED_TEX)) continue;
            const u32 slot = g_u32(ctx, self + BM_SLOTS) + slot_at;
            if (!g_u32(ctx, slot + SLOT_TEXLIST)) continue;
            const s32 texture = (s32)g_u32(ctx, entry + BMLE_TEXTURE_SIZE);
            if (!texture) {
                g_w32(ctx, slot, g_u32(ctx, slot) | SLOT_FAILED);
                if (!(g_u32(ctx, self + BM_FLAGS) & BMF_QUIET)) report(ctx, G_STR_TBIN_MODEL_TEXTURE_NOT_EXIST, 0, 0);
                continue;
            }
            read_packed(ctx, stream, texture, align);
            const s32 uploaded = (s32)guest_call(ctx, K_Gvr_UploadToGX, g_u32(ctx, SMALL_DATA(DECODE_BUF)),
                                                 g_u32(ctx, g_u32(ctx, self + BM_SLOTS) + slot_at + SLOT_TEXLIST));
            const u32 again = g_u32(ctx, self + BM_SLOTS) + slot_at;
            if (uploaded > 0) {
                g_w32(ctx, again, g_u32(ctx, again) | SLOT_LOADED);
            } else {
                g_w32(ctx, again, g_u32(ctx, again) | SLOT_FAILED);
                report(ctx, G_STR_TBIN_MODEL_ILLEGAL_TEXTURE, 0, 0);
            }
        }
        u32 skipped = skip;
        for (s32 i = 0; i < (s32)g_u32(ctx, self + BM_MOTIONS); i++, entry += BML_ENTRY_SIZE, skipped++) {
            const s32 size = (s32)g_u32(ctx, entry + BMLE_STORED_SIZE);
            if (size > MAX_STORED) report(ctx, G_STR_TBIN_MODEL_TMPBUF_OVERFLOW_PCT_X, (u32)(size - MAX_STORED), 0);
            if (skip && g_s8(ctx, skipped)) {
                g_w32(ctx, g_u32(ctx, self + BM_MOTION_SLOTS) + ((u32)i << 3) + MOTION_SLOT_CHUNK, 0);
                const u32 block = guest_call(ctx, K_SysAlloc2, (u32)size + 0x800);
                guest_call(ctx, K_ReadStream, stream, block, (u32)size);
                guest_call(ctx, K_AlignUp, stream, align);
                guest_call(ctx, K_SysFree, block);
            } else if (g_u8(ctx, SMALL_DATA(BML_COMPRESSED)) == 1) {
                read_packed(ctx, stream, size, align);
                guest_call(ctx, K_Bml_RegisterMotion, self, (u32)i, g_u32(ctx, SMALL_DATA(DECODE_BUF)));
            } else {
                guest_call(ctx, K_ReadStream, stream, g_u32(ctx, SMALL_DATA(DECODE_BUF)), (u32)size);
                guest_call(ctx, K_AlignUp, stream, align);
                guest_call(ctx, K_Bml_RegisterMotion, self, (u32)i, g_u32(ctx, SMALL_DATA(DECODE_BUF)));
            }
        }
        guest_call(ctx, K_TGStream_Close, stream, 0xFFFFFFFFu);
        if (!(g_u32(ctx, self + BM_FLAGS) & BMF_EMBEDDED_TEX)) {
            u32 names = header + BML_ENTRY_SIZE;
            for (s32 i = 0; i < (s32)g_u32(ctx, self + BM_MODELS); i++, names += BML_ENTRY_SIZE) {
                if (!g_u32(ctx, g_u32(ctx, self + BM_SLOTS) + ((u32)i << 4) + SLOT_TEXLIST)) continue;
                guest_call(ctx, K_strncpy, sp + STK_NAME_BUF, names, 0x20);
                guest_call(ctx, PSO3_BinModel_LoadTextureSub, self, sp + STK_NAME_BUF, (u32)i);
            }
        }
        guest_call(ctx, K_SetFlag400, self);
    } else if (mode & BMF_ASYNC) {
        g_w32(ctx, self + BM_TEXTURES_DONE, 0);
        g_w32(ctx, self + BM_MOTIONS_DONE, 0);
        g_w32(ctx, self + BM_MODELS_DONE, 0);
        g_w32(ctx, self + BM_STATE, 0);
        g_w32(ctx, self + 0x14, 0);
        guest_call(ctx, K_Str_CopyN11, self, g_u32(ctx, desc));
    }
    ctx->gpr[3] = self;
    port_frame_leave(ctx, 0x90);
}

/** 8001CF94 PSO3_TBinModel_CtorLoadLists (171 instructions): a model from separate files. r3 model,
 * r4 flags, r5 / r6 zero-terminated lists of model / motion file names, r7-r9 stored at +0x41C..
 * Flag 1 loads every file now (LoadBinModel / LoadBinMotion); flag 2 requests them asynchronously
 * (File_GetSizeByName with the model / motion callbacks, 0x18-byte / 8-byte request records on the
 * stack). Returns the model. */
void port_TBinModel_CtorLoadLists(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4], models = ctx->gpr[5], motions = ctx->gpr[6];
    const u32 a = ctx->gpr[7], b = ctx->gpr[8], c = ctx->gpr[9];
    const u32 sp = frame(ctx, 0x50, 25, 0x34);
    guest_call(ctx, K_Object_ClearFields43, self);
    g_w32(ctx, self + BM_FLAGS, flags);
    for (u32 i = 0; i < 0x100; i++) g_w32(ctx, self + BM_REQUESTS + i * 4, 0);
    g_w32(ctx, self + BM_USER_A, a);
    g_w32(ctx, self + BM_USER_B, b);
    g_w32(ctx, self + BM_USER_C, c);
    for (u32 p = models; g_u32(ctx, p); p += 4) g_w32(ctx, self + BM_MODELS, g_u32(ctx, self + BM_MODELS) + 1);
    if ((s32)g_u32(ctx, self + BM_MODELS) > 0) {
        g_w32(ctx, self + BM_SLOTS, guest_call(ctx, K_OperatorNew, g_u32(ctx, self + BM_MODELS) << 4));
        for (s32 i = 0; i < (s32)g_u32(ctx, self + BM_MODELS); i++) {
            const u32 at = (u32)i << 4;
            g_w32(ctx, g_u32(ctx, self + BM_SLOTS) + at, 0);
            g_w32(ctx, g_u32(ctx, self + BM_SLOTS) + at + SLOT_MODEL, 0);
            g_w32(ctx, g_u32(ctx, self + BM_SLOTS) + at + SLOT_TEXLIST, 0);
        }
    }
    for (u32 p = motions; g_u32(ctx, p); p += 4) g_w32(ctx, self + BM_MOTIONS, g_u32(ctx, self + BM_MOTIONS) + 1);
    if ((s32)g_u32(ctx, self + BM_MOTIONS) > 0) {
        g_w32(ctx, self + BM_MOTION_SLOTS, guest_call(ctx, K_OperatorNew, g_u32(ctx, self + BM_MOTIONS) << 3));
        for (s32 i = 0; i < (s32)g_u32(ctx, self + BM_MOTIONS); i++)
            g_w32(ctx, g_u32(ctx, self + BM_MOTION_SLOTS) + ((u32)i << 3) + MOTION_SLOT_CHUNK, 0);
    }
    const u32 mode = g_u32(ctx, self + BM_FLAGS);
    if (mode & BMF_SYNC) {
        guest_call(ctx, K_TmpBuf_Alloc, G_STR_TBIN_MODEL_NORMAL);
        u32 i = 0;
        for (u32 p = models; g_u32(ctx, p); p += 4, i++) guest_call(ctx, PSO3_BinModel_LoadBinModel, self, g_u32(ctx, p), i);
        i = 0;
        for (u32 p = motions; g_u32(ctx, p); p += 4, i++) guest_call(ctx, PSO3_BinModel_LoadBinMotion, self, g_u32(ctx, p), i);
        guest_call(ctx, K_TmpBuf_ReleaseByKey, G_STR_TBIN_MODEL_NORMAL);
        guest_call(ctx, K_SetFlag400, self);
    } else if (mode & BMF_ASYNC) {
        guest_call(ctx, K_TmpBuf_Alloc, G_BINMODEL_TEMPBUF_B);
        if ((s32)(g_u32(ctx, self + BM_MODELS) * 2 + g_u32(ctx, self + BM_MOTIONS)) >= 0x100) report(ctx, G_STR_TBIN_MODEL_TOO_MANY_FILES, 0, 0);
        u32 at = 0;
        for (u32 p = models; g_u32(ctx, p); p += 4, at += 0x10) {
            const u32 slots = g_u32(ctx, self + BM_SLOTS);
            g_w32(ctx, sp + 0x18, g_u32(ctx, p));
            g_w32(ctx, sp + 0x1C, slots + at + 8);
            g_w32(ctx, sp + 0x20, slots + at + SLOT_TEXLIST);
            g_w32(ctx, sp + 0x24, self);
            g_w32(ctx, sp + 0x28, slots + at);
            g_w32(ctx, sp + 0x2C, guest_call(ctx, K_File_GetSizeImpl, g_u32(ctx, p)));
            guest_call(ctx, PSO3_File_GetSizeByName, g_u32(ctx, p), g_u32(ctx, SMALL_DATA(TMP_BUF)), CB_MODEL, sp + 0x18, sp + 0xC);
            guest_call(ctx, K_AppendAt18, self, g_u32(ctx, sp + 0xC));
        }
        at = 0;
        for (u32 p = motions; g_u32(ctx, p); p += 4, at += 8) {
            g_w32(ctx, sp + 0x14, self);
            g_w32(ctx, sp + 0x10, g_u32(ctx, self + BM_MOTION_SLOTS) + at + MOTION_SLOT_CHUNK);
            guest_call(ctx, PSO3_File_GetSizeByName, g_u32(ctx, p), g_u32(ctx, SMALL_DATA(TMP_BUF)), CB_MOTION, sp + 0x10, sp + 8);
            guest_call(ctx, K_AppendAt18, self, g_u32(ctx, sp + 8));
        }
    }
    ctx->gpr[3] = self;
    port_frame_leave(ctx, 0x50);
}

/** 8008C4C4 PSO3_Filename_ReplaceExt (44 instructions). r3 output (0: write back to r4), r4 name,
 * r5 extension: copy the name up to its '.' (at most 32 characters, in a stack buffer), then the
 * dot string and the extension, and copy 0x20 bytes out. Returns -1 when the stem is longer than
 * 27 characters, else 0. */
void port_Filename_ReplaceExt(CPUState* ctx) {
    u32 out = ctx->gpr[3];
    const u32 name = ctx->gpr[4], ext = ctx->gpr[5];
    const u32 sp = frame(ctx, 0x30, 30, 0x28);
    if (!out) out = name;
    u32 p = sp + STK_NAME_BUF, q = name;
    for (u32 n = 0; n < 0x20; n++, p++, q++) {
        const u32 ch = g_u8(ctx, q);
        g_w8(ctx, p, ch);
        if (ch == '.' || ch == 0) break;
    }
    s32 result = -1;
    if (p <= sp + 0x23) {
        g_w8(ctx, p, 0);
        guest_call(ctx, K_strcat, sp + STK_NAME_BUF, DOT);
        guest_call(ctx, K_strcat, sp + STK_NAME_BUF, ext);
        guest_call(ctx, K_strncpy, out, sp + STK_NAME_BUF, 0x20);
        result = 0;
    }
    ctx->gpr[3] = (u32)result;
    port_frame_leave(ctx, 0x30);
}

/** 8004D9EC PSO3_File_GetSizeByName (58 instructions). r3 name, r4 buffer, r5 callback, r6 callback
 * argument (8 bytes, copied), r7 request out (or 0). Opens the file through CRI, records a 0x68-byte
 * file request (name, buffer, byte and sector size, callback) and returns its byte size; -2 when the
 * file can't be opened. */
void port_File_GetSizeByName(CPUState* ctx) {
    const u32 name = ctx->gpr[3], buffer = ctx->gpr[4], callback = ctx->gpr[5], argument = ctx->gpr[6], out = ctx->gpr[7];
    frame(ctx, 0x30, 25, 0x14);
    if (out) g_w32(ctx, out, 0);
    const u32 handle = guest_call(ctx, K_ADXF_Open, name, 0);
    s32 result = -2;
    if (handle) {
        u32 request = guest_call(ctx, K_Heap_Alloc68, 0x68);
        if (request) request = guest_call(ctx, K_FileReq_Ctor, request);
        guest_call(ctx, K_strncpy, request + FREQ_NAME, name, 0x20);
        g_w32(ctx, request + FREQ_ACTIVE, 1);
        g_w32(ctx, request + FREQ_BUFFER, buffer);
        g_w32(ctx, request + FREQ_BYTES, guest_call(ctx, K_ADXF_GetFsizeByte, handle));
        g_w32(ctx, request + FREQ_SECTORS, guest_call(ctx, K_ADXF_GetFsizeSct, handle));
        guest_call(ctx, K_ADXF_Close, handle);
        g_w32(ctx, request + 0x34, 0);
        g_w32(ctx, request + FREQ_CALLBACK, callback);
        if (callback) guest_call(ctx, K_memcpy, request + FREQ_CALLBACK_ARG, argument, 8);
        if (out) g_w32(ctx, out, request);
        result = (s32)g_u32(ctx, request + FREQ_BYTES);
    }
    ctx->gpr[3] = (u32)result;
    port_frame_leave(ctx, 0x30);
}

/** 802CA5B4 PSO3_Bml_OpenAsyncRead (61 instructions). r3 reader (0x4C bytes), r4 file name: a file
 * kept in ARAM (the table at 0x804F3978, 0x48-byte records, the name first and the size at +0x44)
 * is read from there; any other file is opened through CRI (ADXF_Open). +0x20 = 1 when readable.
 * Returns the reader. */
void port_Bml_OpenAsyncRead(CPUState* ctx) {
    const u32 self = ctx->gpr[3], name = ctx->gpr[4];
    frame(ctx, 0x20, 27, 0xC);
    guest_call(ctx, K_Reader_BaseCtor, self, g_u32(ctx, G_TOBJECT_PARENT));
    g_w32(ctx, self + RD_VTABLE, READER_VTABLE);
    g_w32(ctx, self + RD_HANDLE, 0);
    g_w32(ctx, self + RD_OPEN, 0);
    g_w32(ctx, self + RD_ARAM_POS, 0);
    g_w32(ctx, self + RD_ARAM_INDEX, 0xFFFFFFFFu);
    for (s32 i = 0; i < (s32)g_u32(ctx, ARAM_COUNT); i++) {
        if (guest_call(ctx, K_strcmp, name, ARAM_TABLE + (u32)i * ARAM_REC_STRIDE) == 0) { g_w32(ctx, self + RD_ARAM_INDEX, (u32)i); break; }
    }
    const s32 index = (s32)g_u32(ctx, self + RD_ARAM_INDEX);
    if (index >= 0 && (s32)g_u32(ctx, ARAM_TABLE + (u32)index * ARAM_REC_STRIDE + ARAM_REC_SIZE) > 0) {
        g_w32(ctx, self + RD_OPEN, 1);
    } else {
        g_w32(ctx, self + RD_HANDLE, guest_call(ctx, K_ADXF_Open, name, 0));
        if (g_u32(ctx, self + RD_HANDLE)) g_w32(ctx, self + RD_OPEN, 1);
    }
    ctx->gpr[3] = self;
    port_frame_leave(ctx, 0x20);
}

/** 802CA490 PSO3_Bml_StartRead (44 instructions). r3 reader, r4 sectors, r5 buffer: start reading
 * the next r4 0x800-byte sectors. A CRI file reads through ADXF_ReadNw (returning its result); an
 * ARAM file copies through the ARAM queue (request 5) from the file's ARAM address plus the bytes
 * read so far, and returns r4. 0 when the reader is not open. */
void port_Bml_StartRead(CPUState* ctx) {
    const u32 self = ctx->gpr[3], count = ctx->gpr[4], buffer = ctx->gpr[5];
    frame(ctx, 0x20, 28, 0x10);
    u32 result = 0;
    if (g_u32(ctx, self + RD_OPEN)) {
        const u32 handle = g_u32(ctx, self + RD_HANDLE);
        if (handle) {
            result = guest_call(ctx, K_ADXF_ReadNw, handle, count, buffer);
            guest_call(ctx, K_Reader_Track, self + RD_HANDLE, count, buffer);
        } else {
            const u32 bytes = count << 11;
            const u32 source = g_u32(ctx, ARAM_TABLE + g_u32(ctx, self + RD_ARAM_INDEX) * ARAM_REC_STRIDE + ARAM_REC_ADDRESS) + g_u32(ctx, self + RD_ARAM_POS);
            guest_call(ctx, K_Aram_Read, 5, source, buffer, bytes);
            g_w32(ctx, self + RD_ARAM_POS, g_u32(ctx, self + RD_ARAM_POS) + bytes);
            result = count;
        }
    }
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x20);
}

/** 802CA450 PSO3_Bml_CheckReadDone (16 instructions). r3 reader: 1 when its CRI read has finished
 * (ADXF_GetStat == 3) or it reads from ARAM, else 0. */
void port_Bml_CheckReadDone(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    const u32 handle = g_u32(ctx, self + RD_HANDLE);
    ctx->gpr[3] = handle ? (guest_call(ctx, K_ADXF_GetStat, handle) == 3 ? 1u : 0u) : 1u;
    port_frame_leave(ctx, 0x10);
}

/** 8004C900 PSO3_File_LoadAndDecompress (27 instructions). r3 name, r4 destination: load the file
 * whole (File_Load), PRS-decode it into r4 and free the loaded copy. Returns the decoded size, 0
 * when the file is missing or empty. */
void port_File_LoadAndDecompress(CPUState* ctx) {
    const u32 name = ctx->gpr[3], dest = ctx->gpr[4];
    frame(ctx, 0x20, 29, 0x14);
    u32 result = 0;
    if ((s32)guest_call(ctx, K_File_GetSize, name) > 0) {
        const u32 loaded = guest_call(ctx, K_File_Load, name);
        if (loaded) result = guest_call(ctx, K_PRS_Decompress, loaded, dest);
        guest_call(ctx, K_SysFree, loaded);
    }
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x20);
}

/** 8004CAA0 PSO3_RelFile_ApplyRelocationsAndDtor (32 instructions). r3 name, r4 destination: decode
 * the PRS file into r4, then relocate it through a stack file entry (size +0x28, base +0x24) and
 * destroy the entry. Returns the REL's root, 0 when nothing was decoded. */
void port_RelFile_ApplyRelocationsAndDtor(CPUState* ctx) {
    const u32 name = ctx->gpr[3], dest = ctx->gpr[4];
    const u32 sp = frame(ctx, 0x50, 30, 0x48);
    const u32 entry = sp + STK_FILE_ENTRY;
    guest_call(ctx, K_FileEntry_Ctor, entry);
    const s32 size = (s32)guest_call(ctx, PSO3_File_LoadAndDecompress, name, dest);
    u32 result = 0;
    if (size > 0) {
        g_w32(ctx, sp + STK_FILE_ENTRY + FILEENT_SIZE, (u32)size);
        g_w32(ctx, sp + STK_FILE_ENTRY + FILEENT_BUFFER, dest);
        result = guest_call(ctx, K_RelFile_ApplyRelocations, entry);
    }
    guest_call(ctx, K_FileEntry_Dtor, entry, 0xFFFFFFFFu);
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x50);
}

/** 8004D21C PSO3_FileEntry_Create (39 instructions). r3 file name: load a REL whole (its buffer sized
 * from the file, so the file may grow) into a new 0x3C-byte file entry and relocate it. Returns the
 * REL's root, 0 when the file is missing or empty. */
void port_FileEntry_Create(CPUState* ctx) {
    const u32 name = ctx->gpr[3];
    frame(ctx, 0x20, 29, 0x14);
    const s32 size = (s32)guest_call(ctx, K_File_GetSize, name);
    u32 result = 0;
    if (size > 0) {
        u32 entry = guest_call(ctx, K_Heap_Alloc, 0x3C);
        if (entry) entry = guest_call(ctx, K_Object_CtorThunk17, entry, G_REL_FILE_LIST);
        guest_call(ctx, K_memset, entry + FILEENT_NAME, 0, 0x11);
        guest_call(ctx, K_strncpy, entry + FILEENT_NAME, name, 0x10);
        g_w32(ctx, entry, entry + FILEENT_NAME);
        g_w32(ctx, entry + FILEENT_BUFFER, guest_call(ctx, K_File_Load, name));
        g_w32(ctx, entry + FILEENT_SIZE, (u32)size);
        result = guest_call(ctx, K_RelFile_ApplyRelocations, entry);
    }
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x20);
}


/* ---- per-class load / release wrappers ----
 * Each loads one archive into a new 0x444-byte TBinModel (TBinModel_LoadByName) and keeps it in a
 * global, or releases it again; some also load a separate texture archive (psoLoadTexturePvmFile
 * 800FD360) and free it (Nj_ReleaseTexture 803887F4 + SysFree). The descriptor is
 * {name, .., s16 models, s16 motions}. */
static const u32 K_New444 = PSO3_SysAlloc_8002C654, K_LoadByName = PSO3_TBinModel_LoadByName_8001C990, K_Release = PSO3_TBinModel_Release,
    K_LoadTextures = PSO3_LoadPvmFileTls, K_ReleaseTextures = PSO3_Nj_ReleaseTexture_803887F4;

static u32 bml_new(CPUState* ctx, u32 flags, u32 desc) {
    u32 model = guest_call(ctx, K_New444, 0x444);
    if (model) model = guest_call(ctx, K_LoadByName, model, flags, desc, 0, 0, 0, 0);
    return model;
}
static void bml_release(CPUState* ctx, s32 global) {
    const u32 model = g_u32(ctx, SMALL_DATA(global));
    if (model) {
        guest_call(ctx, K_Release, model, 1);
        g_w32(ctx, SMALL_DATA(global), 0);
    }
}
static void textures_free(CPUState* ctx, s32 global) {
    if (g_u32(ctx, SMALL_DATA(global))) {
        guest_call(ctx, K_ReleaseTextures, g_u32(ctx, SMALL_DATA(global)));
        guest_call(ctx, K_SysFree, g_u32(ctx, SMALL_DATA(global)));
        g_w32(ctx, SMALL_DATA(global), 0);
    }
}
/* the common shapes: a 0x10-byte frame, then load into / release a global */
static void load_into(CPUState* ctx, s32 global, u32 flags, u32 desc) {
    port_frame_enter(ctx, 0x10);
    g_w32(ctx, SMALL_DATA(global), bml_new(ctx, flags, desc));
    port_frame_leave(ctx, 0x10);
}
static void release_global(CPUState* ctx, s32 global) {
    port_frame_enter(ctx, 0x10);
    bml_release(ctx, global);
    port_frame_leave(ctx, 0x10);
}

/** Load wrappers, one archive each (address: global, descriptor):
 * Thunk26 80019B38 (-0x5E98, 80434838); Create3-9 800A6FC4 .. 800A7AEC (the female citizens,
 * -0x57A8 .. -0x5778); Thunk19-13 800A8268 .. 800A8D90 (the male citizens, -0x5750 .. -0x5720);
 * Thunk12 / 11 800A96BC / 800A9898 (soldiers, -0x56F8 / -0x56F0); Thunk9 802F2DB4, Thunk8 802F529C,
 * Thunk7 802FCD34, Thunk24 803074F8, Thunk23 8030E58C, Thunk22 8030E830. Flags 1 (synchronous). */
void port_TBinModel_LoadByName_Thunk26(CPUState* ctx) { load_into(ctx, -0x5E98, 1, G_PTR_STR_RICO_RING_BML); }
void port_TBinModel_Create3(CPUState* ctx) { load_into(ctx, -0x57A8, 1, G_PTR_STR_BM_N_EBW_I_BODY_BML); }
void port_TBinModel_Create4(CPUState* ctx) { load_into(ctx, -0x57A0, 1, G_PTR_STR_BM_N_ECW_I_BODY_BML); }
void port_TBinModel_Create5(CPUState* ctx) { load_into(ctx, -0x5798, 1, G_PTR_STR_BM_N_EFSW_I_BODY_BML); }
void port_TBinModel_Create6(CPUState* ctx) { load_into(ctx, -0x5790, 1, G_PTR_STR_BM_N_EFW_I_BODY_BML); }
void port_TBinModel_Create7(CPUState* ctx) { load_into(ctx, -0x5788, 1, G_PTR_STR_BM_N_EMW_I_BODY_BML); }
void port_TBinModel_Create8(CPUState* ctx) { load_into(ctx, -0x5780, 1, G_PTR_STR_BM_N_EOW_I_BODY_BML); }
void port_TBinModel_Create9(CPUState* ctx) { load_into(ctx, -0x5778, 1, G_PTR_STR_BM_N_ETW_I_BODY_BML); }
void port_TBinModel_LoadByName_Thunk19(CPUState* ctx) { load_into(ctx, -0x5750, 1, G_PTR_STR_BM_N_EBM_I_BODY_BML); }
void port_TBinModel_LoadByName_Thunk18(CPUState* ctx) { load_into(ctx, -0x5748, 1, G_PTR_STR_BM_N_ECM_I_BODY_BML); }
void port_TBinModel_LoadByName_Thunk17(CPUState* ctx) { load_into(ctx, -0x5740, 1, G_PTR_STR_BM_N_EFSM_I_BODY_3_BML); }
void port_TBinModel_LoadByName_Thunk16(CPUState* ctx) { load_into(ctx, -0x5738, 1, G_PTR_STR_BM_N_EFM_I_BODY_BML); }
void port_TBinModel_LoadByName_Thunk15(CPUState* ctx) { load_into(ctx, -0x5730, 1, G_PTR_STR_BM_N_EMM_I_BODY_BML); }
void port_TBinModel_LoadByName_Thunk14(CPUState* ctx) { load_into(ctx, -0x5728, 1, G_PTR_STR_BM_N_EOM_I_BODY_BML); }
void port_TBinModel_LoadByName_Thunk13(CPUState* ctx) { load_into(ctx, -0x5720, 1, G_PTR_STR_BM_N_ETM_I_BODY_BML); }
void port_TBinModel_LoadByName_Thunk12(CPUState* ctx) { load_into(ctx, -0x56F8, 1, G_PTR_STR_BM_N_GUNB2_I_BODY_BML); }
void port_TBinModel_LoadByName_Thunk11(CPUState* ctx) { load_into(ctx, -0x56F0, 1, G_PTR_STR_BM_N_GUNM_I_BODY_BML); }
void port_TBinModel_LoadByName_Thunk10(CPUState* ctx) { load_into(ctx, -0x5668, 5, G_PTR_STR_BM_OBJ_GBA_BML); }
void port_TBinModel_LoadByName_Thunk9(CPUState* ctx) { load_into(ctx, -0x3B90, 1, G_PTR_STR_BM_N_MAP_08_SETOBJ_BML); }
void port_TBinModel_LoadByName_Thunk8(CPUState* ctx) { load_into(ctx, -0x3B80, 1, G_PTR_STR_BM_N_MAP_09_SETOBJ_BML); }
void port_TBinModel_LoadByName_Thunk7(CPUState* ctx) { load_into(ctx, -0x3B38, 1, G_PTR_STR_BM_N_HISYO_I_BODY_BML); }
void port_TBinModel_LoadByName_Thunk24(CPUState* ctx) { load_into(ctx, -0x3AD0, 1, G_PTR_STR_BM_N_SOUTOKU_I_BODY_BML); }
void port_TBinModel_LoadByName_Thunk23(CPUState* ctx) { load_into(ctx, -0x3A88, 1, G_PTR_STR_BM_OBJ_JUKE_BML); }
void port_TBinModel_LoadByName_Thunk22(CPUState* ctx) { load_into(ctx, -0x3A80, 1, G_PTR_STR_BM_OBJ_LWAPE_OFF_BML); }

/** Release wrappers: TBinModel_Release(model, 1) and clear the global, when it holds one. */
void port_TBinModel_Release_Thunk6(CPUState* ctx) { release_global(ctx, -0x5E98); }
void port_TBinModel_ReleaseOnly_A(CPUState* ctx) { release_global(ctx, -0x5668); }
void port_TBinModel_Release_Thunk5(CPUState* ctx) { release_global(ctx, -0x4D94); }
void port_TBinModel_Release_Thunk4(CPUState* ctx) { release_global(ctx, -0x4928); }
void port_TBinModel_ReleaseOnly_B(CPUState* ctx) { release_global(ctx, -0x42A8); }
void port_TBinModel_ReleaseOnly_C(CPUState* ctx) { release_global(ctx, -0x3C10); }
void port_TBinModel_ReleaseOnly_D(CPUState* ctx) { release_global(ctx, -0x3B90); }
void port_TBinModel_ReleaseOnly_E(CPUState* ctx) { release_global(ctx, -0x3B80); }
void port_TBinModel_ReleaseOnly_F(CPUState* ctx) { release_global(ctx, -0x3B38); }
void port_TBinModel_ReleaseOnly_G(CPUState* ctx) { release_global(ctx, -0x3AD0); }
void port_TBinModel_ReleaseOnly_H(CPUState* ctx) { release_global(ctx, -0x3A88); }
void port_TBinModel_ReleaseOnly_I(CPUState* ctx) { release_global(ctx, -0x3A80); }
void port_TBinModel_ReleaseOnly_J(CPUState* ctx) { release_global(ctx, -0x3A58); }

/** 800C4C34 PSO3_TBinModel_Release_Thunk7: release the model at -0x5610 without a null check. */
void port_TBinModel_Release_Thunk7(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, K_Release, g_u32(ctx, G_SD_WARP_MODELS), 1);
    g_w32(ctx, G_SD_WARP_MODELS, 0);
    port_frame_leave(ctx, 0x10);
}

/** 800C4C64 PSO3_TBinModel_LoadByName_Thunk6: load into -0x5610 and keep its first slot's texture
 * list (+0x430 -> +0xC) at -0x560C (read through a null model too, as the original does). */
void port_TBinModel_LoadByName_Thunk6(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    const u32 model = bml_new(ctx, 1, G_PTR_STR_BM_OBJ_LOBBY_WARP_BML);
    g_w32(ctx, G_SD_WARP_MODELS, model);
    g_w32(ctx, G_SD_WARP_TEXLIST, g_u32(ctx, g_u32(ctx, model + BM_SLOTS) + SLOT_TEXLIST));
    port_frame_leave(ctx, 0x10);
}

/** 8019AC44 PSO3_TBinModel_LoadByName_Thunk5: load into -0x4D94; -0x4D90 = 0x80411EA8. */
void port_TBinModel_LoadByName_Thunk5(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    g_w32(ctx, G_SDA_PATH_BINMODEL, bml_new(ctx, 1, G_PTR_STR_BM_OBJ_CITY_SHIP_BML));
    g_w32(ctx, G_PATH_PROJECTILE_PARAM_REC, G_BINMODEL_PARAM_TABLE_THUNK5);
    port_frame_leave(ctx, 0x10);
}

/** 801DD1E4 PSO3_TBinModel_LoadByName_Thunk21: load into -0x4928, clear the halfword at -0x4924. */
void port_TBinModel_LoadByName_Thunk21(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    g_w32(ctx, G_GAME_BOARD_RES, bml_new(ctx, 1, G_PTR_STR_GRID_NORM_BML));
    mem_write16(ctx, G_GAME_BOARD_SCROLL_POS, 0);
    port_frame_leave(ctx, 0x10);
}

/** 8027212C PSO3_TBinModel_LoadByName_Thunk20 (walking meka, dark): load into -0x42A8, clear -0x42A4. */
void port_TBinModel_LoadByName_Thunk20(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    g_w32(ctx, G_NPC_WALKING_MEKA_DARK_BML, bml_new(ctx, 1, G_PTR_STR_BM_OBJ_NPC_MEKA_WALK_DARK_BML));
    g_w32(ctx, SMALL_DATA(-0x42A4), 0);
    port_frame_leave(ctx, 0x10);
}

/** 802BA418 PSO3_TBinModel_LoadByName_Thunk4: r3 object; request the archive asynchronously
 * (flags 2) into object +0x104. */
void port_TBinModel_LoadByName_Thunk4(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    frame(ctx, 0x10, 31, 0xC);
    g_w32(ctx, self + PAGEDINFO_MODEL, bml_new(ctx, 2, G_PTR_STR_CBMAPBML_BML));
    port_frame_leave(ctx, 0x10);
}

/** 802C12EC PSO3_TBinModel_Release_Thunk3: clear -0x40D8, release -0x40DC. */
void port_TBinModel_Release_Thunk3(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    const u32 model = g_u32(ctx, G_LOBBY_TABLE_BML_OBJ);
    g_w32(ctx, SMALL_DATA(-0x40D8), 0);
    if (model) {
        guest_call(ctx, K_Release, model, 1);
        g_w32(ctx, G_LOBBY_TABLE_BML_OBJ, 0);
    }
    port_frame_leave(ctx, 0x10);
}

/** 802C132C PSO3_TBinModel_Create2: clear -0x40E0, load into -0x40DC, clear -0x40D8. */
void port_TBinModel_Create2(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    g_w32(ctx, SMALL_DATA(-0x40E0), 0);
    g_w32(ctx, G_LOBBY_TABLE_BML_OBJ, bml_new(ctx, 1, G_PTR_STR_BM_LOBBY_TABLE_BML));
    g_w32(ctx, SMALL_DATA(-0x40D8), 0);
    port_frame_leave(ctx, 0x10);
}

/** 802E79A0 PSO3_TBinModel_LoadByName_Thunk (Governor, hero side): the side flag at -0x4408 picks
 * the hero (0) or dark descriptor; the model goes to -0x3C10. */
void port_TBinModel_LoadByName_Thunk(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    g_w32(ctx, G_NPC_HERO_BODY_BML, bml_new(ctx, 1, g_u32(ctx, G_STORY_SIDE_WORD) == 0 ? G_PTR_STR_BM_N_SOUTOKU_HERO_BODY_BML : G_PTR_STR_BM_N_SOUTOKU_DARK_BODY_BML));
    port_frame_leave(ctx, 0x10);
}

/** 803118D0 PSO3_TBinModel_CreateAlt: the side flag picks the descriptor; model to -0x3A58,
 * then -0x3A54 = 0. */
void port_TBinModel_CreateAlt(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    g_w32(ctx, G_FLYCOM_BINMODEL, bml_new(ctx, 1, g_u32(ctx, G_STORY_SIDE_WORD) == 0 ? G_PTR_STR_BM_OBJ_HERO_COM_BML : G_PTR_STR_BM_OBJ_DARK_COM_BML));
    g_w32(ctx, G_FLYCOM_LAST_FIGURE_TICK, 0);
    port_frame_leave(ctx, 0x10);
}

/** 802E2D30 PSO3_TBinModel_LoadByName_Thunk3: two archives, -0x3CB0 (flags 1) and -0x3CAC (flags 5);
 * 802E2CDC PSO3_TBinModel_Release_Thunk2 releases both. */
void port_TBinModel_LoadByName_Thunk3(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    g_w32(ctx, G_GAME_STAGE_COMP, bml_new(ctx, 1, G_PTR_STR_BM_MAP_METRO_LINE_BML));
    g_w32(ctx, G_METRO_TRANS_PARTS_BML, bml_new(ctx, 5, G_PTR_STR_MAP_METRO_TRANS_PARTS_BML));
    port_frame_leave(ctx, 0x10);
}
void port_TBinModel_Release_Thunk2(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    bml_release(ctx, -0x3CB0);
    bml_release(ctx, -0x3CAC);
    port_frame_leave(ctx, 0x10);
}

/** 800B8A68 PSO3_TBinModel_LoadCardCityGvm: archive to -0x5680 (flags 5), texture archive
 * 803EC66C to -0x567C; 800B8A10 PSO3_TBinModel_ReleaseAndFree frees both. */
void port_TBinModel_LoadCardCityGvm(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    g_w32(ctx, G_CARD_CITY_MODEL_TABLE, bml_new(ctx, 5, G_PTR_STR_BM_OBJ_CARD_CITY_BML));
    g_w32(ctx, G_CARD_CITY_TEXLIST, guest_call(ctx, K_LoadTextures, G_STR_BM_OBJ_CARD_CITY_GVM));
    port_frame_leave(ctx, 0x10);
}
void port_TBinModel_ReleaseAndFree(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    textures_free(ctx, -0x567C);
    bml_release(ctx, -0x5680);
    port_frame_leave(ctx, 0x10);
}

/** 80233C54 PSO3_TBinModel_LoadMapNsAndBone: archive to -0x43C0, texture archives 8041A230 /
 * 8041A23C to -0x43BC / -0x43B8; 80233BDC PSO3_TBinModel_ReleaseAndFreeTextures2 frees them. */
void port_TBinModel_LoadMapNsAndBone(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    g_w32(ctx, G_MAP_NS2_BML, bml_new(ctx, 1, G_PTR_STR_MAP_NS2_BML));
    g_w32(ctx, G_MAP_NS2_TEXLIST, guest_call(ctx, K_LoadTextures, G_STR_MAP_NS2_GVM));
    g_w32(ctx, G_EF_BONE_TEXLIST, guest_call(ctx, K_LoadTextures, G_STR_EF_BONE_GVM));
    port_frame_leave(ctx, 0x10);
}
void port_TBinModel_ReleaseAndFreeTextures2(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    textures_free(ctx, -0x43B8);
    textures_free(ctx, -0x43BC);
    bml_release(ctx, -0x43C0);
    port_frame_leave(ctx, 0x10);
}

/** 80235164 PSO3_TBinModel_ReleaseAndFreeTextures: the -0x43AC texture set first goes through
 * 802E7258, then is freed; then -0x43B0 and the model at -0x438C. */
void port_TBinModel_ReleaseAndFreeTextures(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    if (g_u32(ctx, SMALL_DATA(-0x43AC))) {
        guest_call(ctx, PSO3_Global_ClearIfMatch, g_u32(ctx, SMALL_DATA(-0x43AC)));
        guest_call(ctx, K_ReleaseTextures, g_u32(ctx, SMALL_DATA(-0x43AC)));
        guest_call(ctx, K_SysFree, g_u32(ctx, SMALL_DATA(-0x43AC)));
        g_w32(ctx, SMALL_DATA(-0x43AC), 0);
    }
    textures_free(ctx, -0x43B0);
    bml_release(ctx, -0x438C);
    port_frame_leave(ctx, 0x10);
}

/** 80268A54 PSO3_TBinModel_ReleaseAndFreeTextures4: model -0x42F0, textures -0x42EC. */
void port_TBinModel_ReleaseAndFreeTextures4(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    bml_release(ctx, -0x42F0);
    textures_free(ctx, -0x42EC);
    port_frame_leave(ctx, 0x10);
}

/** 80297A0C PSO3_TBinModel_LoadWithTlsPvm: archive to -0x4218; the texture archive is the entry
 * (the s8 at 0x804F1945, 0 when outside 0..9) of the name table at 0x8047F308, to -0x4214;
 * 802979B4 PSO3_TBinModel_ReleaseAndFreeTextures3 frees both. */
void port_TBinModel_LoadWithTlsPvm(CPUState* ctx) {
    frame(ctx, 0x10, 31, 0xC);
    s32 index = g_s8(ctx, G_GAME_STATE + 0x59DD);
    g_w32(ctx, G_MAP_CYBER_BML_OBJ, bml_new(ctx, 1, G_PTR_STR_BM_MAP_CYBER_BML));
    if (index < 0) index = 0;
    if (index >= 10) index = 0;
    g_w32(ctx, G_CYBER_TEXLIST, guest_call(ctx, K_LoadTextures, g_u32(ctx, G_PTR_STR_MAP_CYBER_GVM + (u32)index * 4)));
    port_frame_leave(ctx, 0x10);
}
void port_TBinModel_ReleaseAndFreeTextures3(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    textures_free(ctx, -0x4214);
    bml_release(ctx, -0x4218);
    port_frame_leave(ctx, 0x10);
}

/** 80316088 / 803165D0 PSO3_TBinModel_LoadWithTlsPvm3 / 2: archive (flags 5) to -0x39A8, two texture
 * archives to -0x39A4 / -0x39A0; 80316010 / 80316558 ReleaseAndFreeTextures6 / 5 free them. */
static void load_tls_pair(CPUState* ctx, u32 desc, u32 first, u32 second) {
    port_frame_enter(ctx, 0x10);
    g_w32(ctx, G_MORGUE_TRANS_PARTS_BML, bml_new(ctx, 5, desc));
    g_w32(ctx, G_MORGUE_DODAI_TEXLIST, guest_call(ctx, K_LoadTextures, first));
    g_w32(ctx, G_NJ_TEXLIST_D, guest_call(ctx, K_LoadTextures, second));
    port_frame_leave(ctx, 0x10);
}
static void release_tls_pair(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    bml_release(ctx, -0x39A8);
    textures_free(ctx, -0x39A4);
    textures_free(ctx, -0x39A0);
    port_frame_leave(ctx, 0x10);
}
void port_TBinModel_LoadWithTlsPvm3(CPUState* ctx) { load_tls_pair(ctx, G_PTR_STR_MAP_N_MORGUE_TRANS_PARTS_BML, G_STR_OBJ_06_DODAI_GVM, G_STR_OBJ_06_DODAI_KASAN_GVM); }
void port_TBinModel_LoadWithTlsPvm2(CPUState* ctx) { load_tls_pair(ctx, G_PTR_STR_MAP_B_MORGUE_TRANS_PARTS_BML, G_STR_OBJ_05_DATADAI_GVM, G_STR_OBJ_05_DATADAI_KASAN_GVM); }
void port_TBinModel_ReleaseAndFreeTextures6(CPUState* ctx) { release_tls_pair(ctx); }
void port_TBinModel_ReleaseAndFreeTextures5(CPUState* ctx) { release_tls_pair(ctx); }

/** 803171A4 PSO3_TBinModel_LoadWithTlsPvm4: archive (flags 5) to -0x3970, textures 8042E8A8 to
 * -0x396C; 8031714C PSO3_TBinModel_ReleaseAndFreeTextures7 frees both. */
void port_TBinModel_LoadWithTlsPvm4(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    g_w32(ctx, G_BOSS_TRANS_PARTS_BML, bml_new(ctx, 5, G_PTR_STR_MAP_BOSS_TRANS_PARTS_BML));
    g_w32(ctx, G_BOSS_TRANS_PARTS_TEXLIST, guest_call(ctx, K_LoadTextures, G_STR_MAP_BOSS_TRANS_PARTS_GVM));
    port_frame_leave(ctx, 0x10);
}
void port_TBinModel_ReleaseAndFreeTextures7(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    bml_release(ctx, -0x3970);
    textures_free(ctx, -0x396C);
    port_frame_leave(ctx, 0x10);
}

/** 802D20B0 PSO3_TBinModel_LoadAndGetEntry: two archives to -0x4038 / -0x4034; when the first loaded,
 * its motion 3 (8001B6B0) becomes a 0x14-byte motion object (80049868) at -0x4030. */
void port_TBinModel_LoadAndGetEntry(CPUState* ctx) {
    frame(ctx, 0x10, 31, 0xC);
    g_w32(ctx, G_GAME_ENVMAP_BIN, bml_new(ctx, 1, G_PTR_STR_FIGUREEFF_BML));
    const u32 second = bml_new(ctx, 1, G_PTR_STR_FIGUREBOSSEFF_BML);
    const u32 first = g_u32(ctx, G_GAME_ENVMAP_BIN);
    g_w32(ctx, G_GLOBAL_BUFFERS8C_MODEL2, second);
    if (first) {
        const u32 motion = guest_call(ctx, PSO3_BinModel_GetEntry_8001B6B0, first, 3);
        if (motion) {
            u32 object = guest_call(ctx, K_New444, 0x14);
            if (object) object = guest_call(ctx, PSO3_NjChunkUvList_Ctor, object, motion, 0);
            g_w32(ctx, G_GLOBAL_BUFFERS8C_OBJ, object);
        }
    }
    port_frame_leave(ctx, 0x10);
}

/** 801D8438 PSO3_TBinModel_Create: clear the six-model table at 0x804D5D70, then load each archive
 * of the {slot, descriptor} list at 0x8046C5A0 (ending with slot -1) with flags 5 into its slot.
 * 801D83DC PSO3_TBinModel_Release_Thunk8 releases the table from slot 5 down to 0. */
void port_TBinModel_Create(CPUState* ctx) {
    frame(ctx, 0x10, 30, 8);
    for (u32 i = 0; i < 6; i++) g_w32(ctx, G_TBINMODEL_SLOTS + i * 4, 0);
    for (u32 record = G_TBINMODEL_RECORD_TABLE; g_s32(ctx, record) != -1; ) {
        u32 model = guest_call(ctx, K_New444, 0x444);
        if (model) model = guest_call(ctx, K_LoadByName, model, 5, g_u32(ctx, record + 4), 0, 0, 0, 0);
        const u32 slot = g_u32(ctx, record);
        record += 8;
        g_w32(ctx, G_TBINMODEL_SLOTS + (slot << 2), model);
    }
    port_frame_leave(ctx, 0x10);
}
void port_TBinModel_Release_Thunk8(CPUState* ctx) {
    frame(ctx, 0x20, 28, 0x10);
    for (s32 slot = 5; slot >= 0; slot--) {
        const u32 at = G_TBINMODEL_SLOTS + (u32)slot * 4;
        if (g_u32(ctx, at)) {
            guest_call(ctx, K_Release, g_u32(ctx, at), 1);
            g_w32(ctx, at, 0);
        }
    }
    port_frame_leave(ctx, 0x20);
}

/** 8030EBB4 PSO3_TBinModel_CreateForIndexedMesh: archive to -0x3A78, then for its first two model
 * slots an indexed mesh (0x14 bytes, 801B3944) of the slot's model, kept at 0x8048A1EC. */
void port_TBinModel_CreateForIndexedMesh(CPUState* ctx) {
    frame(ctx, 0x20, 28, 0x10);
    g_w32(ctx, G_MOR_MOJI_BINMODEL, bml_new(ctx, 1, G_PTR_STR_BM_OBJ_MOR_MOJI_BML));
    for (u32 k = 0; k < 2; k++) {
        u32 mesh = guest_call(ctx, K_New444, 0x14);
        if (mesh) mesh = guest_call(ctx, PSO3_IndexedMesh_Ctor, mesh, g_u32(ctx, g_u32(ctx, g_u32(ctx, G_MOR_MOJI_BINMODEL) + BM_SLOTS) + k * 16 + 8), 0);
        g_w32(ctx, G_CITYMOJI_MESH_TABLE + k * 4, mesh);
    }
    port_frame_leave(ctx, 0x20);
}

/** 8022A110 / 8022A130: call Thunk21 (801DD1E4) / Release_Thunk4 (801DD1AC). */
void port_TBinModel_LoadByNameViaThunk21(CPUState* ctx) { port_frame_enter(ctx, 0x10); guest_call(ctx, PSO3_TBinModel_LoadByName_Thunk21); port_frame_leave(ctx, 0x10); }
void port_TBinModel_ReleaseViaThunk4(CPUState* ctx) { port_frame_enter(ctx, 0x10); guest_call(ctx, PSO3_TBinModel_Release_Thunk4); port_frame_leave(ctx, 0x10); }

/** 800FD328 PSO3_Texture_ReleaseAndFree7: r3 texture set: release and free it (when not null). */
void port_Texture_ReleaseAndFree7(CPUState* ctx) {
    const u32 textures = ctx->gpr[3];
    frame(ctx, 0x10, 31, 0xC);
    if (textures) {
        guest_call(ctx, K_ReleaseTextures, textures);
        guest_call(ctx, K_SysFree, textures);
    }
    port_frame_leave(ctx, 0x10);
}

/* TaskList fields (named in readability round 3). */
enum {
    TASK_NEXT = 0x38,   /* u32: next task in the task list */
};

/** 8004D720 PSO3_List_MarkByKey (leaf): r3 key record; find the pending file request (list at -0x5C00,
 * linked through +0x38) with the same id (+4) and set its cancel flag 0x200. 1 when found. */
void port_List_MarkByKey(CPUState* ctx) {
    const u32 key = ctx->gpr[3];
    u32 found = 0;
    if (key) {
        for (u32 p = g_u32(ctx, G_SCRB_FS_TASK); p; p = g_u32(ctx, p + TASK_NEXT)) {
            if (g_s32(ctx, p + 4) == g_s32(ctx, key + 4)) {
                g_w32(ctx, p, g_u32(ctx, p) | 0x200);
                found = 1;
                break;
            }
        }
    }
    ctx->gpr[3] = found;
}
