/* Hot-function batch126 (2026-11-27 recordings audit): next 50 functions of the list (earlier-audit leftovers first, by calls) (pso_ep3_ports_batch126.md). */
#include "port.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* r13 small-data globals used by the memory-card code (SMALL_DATA offsets). */
enum {
    MEMCARD_CHANNEL_BUF   = -0x5400,  /* -> 0x12C-byte buffer for the character-file checksum */
    MEMCARD_SAVE_BUF      = -0x5414,  /* -> the save buffer (0x194B0 bytes) that gets decrypted */
    MEMCARD_FILE_BUF      = -0x53DC,  /* -> card file buffer for the character file */
    MEMCARD_SYSTEM_BUF    = -0x53D4,  /* -> card file buffer for the system file */
    MEMCARD_SLOT_INDEX    = -0x53F4,  /* s32: card slot the last character-file write used */
    MEMCARD_OP_STATE      = -0x53F8,  /* s32: state of the card operation (MEMCARD_OP_*) */
    MEMCARD_IO_PENDING    = -0x5ECC,  /* flag set to 1 right before a card read/write */
    MEMCARD_CLOSE_OK      = -0x53C8,  /* flag: 1 when CloseSystemFileAlt succeeded */
    MEMCARD_SAVE_BUF_ENC  = -0x5418,  /* -> the save buffer that gets encrypted on save */
    CHRSEL_PLATE_SLOT     = -0x4D70,  /* s32: current plate slot index of the character-select plate (0..3) */
};

/* Memory-card operation states (written to MEMCARD_OP_STATE). */
enum {
    MEMCARD_OP_CHAR_WRITE = 0x13,   /* character file written */
    MEMCARD_OP_CHAR_READ  = 0x14,   /* character slot read after closing */
    MEMCARD_OP_SYSTEM_READ_FAILED = 0x16,  /* system slot re-read failed / waiting for close */
};

/* Sizes, sentinels and constants. */
#define MEMCARD_NOT_DONE        0xFFFF0000u  /* result "nothing was done" (lis -1) */
#define MEMCARD_CHECKSUM_BYTES  0x12C        /* bytes covered by the character-file checksum */
#define MEMCARD_CHECKSUM_SRC    0x2048       /* offset of the checksummed block / save data in the file buffer */
#define MEMCARD_SAVE_BYTES      0x194B0u     /* size of the decrypted save data */
#define MEMCARD_CALENDAR_BUF    G_CHAR_TIME_RECORD  /* calendar time buffer filled after the character slot read */
#define WENTRY_FLOAT_C          0xC          /* window entry: float, initialised from r2-0x5E7C (f32 0.0) */
#define WENTRY_FLAGS            2            /* window entry: u16 flags */
#define WENTRY_ARG              0x1C         /* window entry: the argument handed to SetItemNameC */
#define WENTRY_FONT0            0x20         /* window entry: byte, set to 0x35 */
#define WENTRY_FONT1            0x21         /* window entry: byte, set to 0x35 */
#define WENTRY_OWNED_STR        0x24         /* window entry: owned string pointer */
#define WENTRY_COLOR            0x34         /* window entry: u32 color */
#define WENTRY_COLOR_GREY       0xFF909090u  /* ARGB: opaque grey (lis -0x6f; addi -0x6f70) */
#define WENTRY_ITEMNAME_FLAGS   0xC5         /* flag bits or-ed in by SetItemNameC */
#define TEXT_GROUP2_ITEM_NAME_C 0xF7         /* text group-2 entry used as the label */
#define TWINDOW_FILL_COUNT      0x76         /* window: s16, entries filled so far */
#define TWINDOW_CAPACITY        0x7A         /* window: s16, entry capacity */
#define TWINDOW_VTABLE          0x18         /* object: vtable pointer (2nd vtable word) */
#define TWINDOWSUBGAMEEND_UI    0x28         /* TWindowSubGameEnd: the UI object it owns */
#define CRYPT_SEEDS_STEP        4            /* second crypt seed word follows the first */

/* Pass 2 names: object fields, stack slots, globals and tables of the functions below. */
enum {
    OBJ_VTABLE            = 0x18,   /* object: vtable pointer */
    STK_POS_PAIR          = 8,      /* stack: the object's position pair (2 floats) */
    VEC2OWNER_DEST_PTR    = 0x24,   /* object: pointer to the vec2 copy; 0 until it was filled */
    PLYMOTION_VTABLE      = 8,      /* PlyMotionSet field object: vtable word */
    LABODESIGN_UI_OBJ     = 0xBC,   /* TObjLaboDesignBase: UI object */
    OWNERSYNC_CLEARED     = 0xDB8,  /* TOwnerStateSync: word cleared by the dtor */
    OWNERSYNC_BACKPTR     = 0xDCC,  /* TObjPlayer: pointer to the word that points back at the owner */
    CFIGURE_MODEL_0       = 0x540,  /* TCFigure: model index / slot (also checked as a flag in the dtors) */
    CFIGURE_MODEL_1       = 0x544,  /* TCFigure: second model word */
    CFIGURE_BUF554        = 0x554,  /* TCFigureHumor: buffer freed by the dtor */
    HUMOR_LINKED_OBJ      = 0x9A4,  /* TCFigureHumor: linked TObjPlayer */
    HUMOR_G_LINKED_PLAYER = -0x46D0, /* r13 global: the linked player (cleared when it is deleted) */
    HUMOR_G_SELF          = -0x46CC, /* r13 global: the current humor figure */
    HUMOR_G_TBINMODEL     = -0x3B28, /* r13 global: shared TBinModel */
    BOMA_G_SHARED_MODEL   = -0x48C0, /* r13 global: shared Boma TBinModel */
    CREATURE_OBJ_A        = 0x12C,  /* TCFigureCreatureBase: child object (virtual dtor at vtable+8) */
    CREATURE_OBJ_B        = 0x114,  /* child object (virtual dtor at vtable+8) */
    CREATURE_OWNER        = 0x198,  /* owner object */
    CREATURE_OWNER_LINK   = 0x140,  /* owner: back pointer to this creature */
    CREATURE_SUB_504      = 0x504,  /* embedded sub-object freed by the dtor */
    CREATURE_SUB_4F8      = 0x4F8,  /* embedded sub-object */
    CREATURE_SUB_434      = 0x434,  /* embedded sub-object (material buffer) */
    CREATURE_SUB_1AC      = 0x1AC,  /* embedded sub-object */
    CREATURE_G_CURRENT    = -0x4518, /* r13 global: the current creature figure */
    CREATURE_G_SHARED_REFS = -0x4524, /* r13 global: reference count of the shared buffers */
    CREATURE_G_SHARED_BUF3 = -0x4534, /* r13 global: third shared SysFree buffer */
    CREATURE_G_SHARED_NEW2 = -0x4520, /* r13 global: second shared operator-new block */
    BSWAP_ALT39_ARRAY     = 8,      /* record: four u16 */
    BSWAP_ALT15_PAIR      = 0xC,    /* record: two u16 */
    BSWAP_ALT17_A         = 0x10,   /* record: u16 */
    BSWAP_ALT17_B         = 0x12,   /* record: u16 */
    BATTLE_TURN_STATE     = 0x38,   /* battle object: byte turn state */
    BATTLE_FLAG_A         = 0x28,   /* battle object: word set to 1 */
    BATTLE_FLAG_B         = 0x2C,   /* battle object: word set to 1 */
    AIOBJ_STK_VEC_A       = 8,      /* stack: position vector copy (3 floats) */
    AIOBJ_STK_VEC_B       = 0x14,   /* stack: second vector copy (3 floats) */
    AIOBJ_STK_BLOCK       = 0x20,   /* stack: 0xCC-byte parameter block handed to the ctor */
    AIOBJ_STK_SAVE_F30    = 0x70,   /* stack: saved f30 */
    AIOBJ_STK_SAVE_F31    = 0x80,   /* stack: saved f31 */
    STATE_G_CURRENT       = -0x41A8, /* r13 global: current state object */
    MSGTEXT_BUFFER           = 0x8C,   /* buffer object: allocated buffer */
    MSGTEXT_SUB_A        = 0x90,   /* buffer object: 5-word struct */
    MSGTEXT_SUB_B      = 0xA4,   /* buffer object: pointer table (Table3) */
    TABLE3_STRIDE         = 4,      /* Table3: stride of one block */
    TABLE3_PTRS           = 8,      /* Table3: pointer table */
    TABLE3_SECOND         = 0xC,    /* Table3: second table, cleared */
    RATING_FIELD          = 0x1FCC, /* rating (non card battle) */
    RATING_FIELD_BATTLE   = 0x1FD0, /* rating (card battle) */
    TADENTER_OBJ          = 0x5C,   /* TAdEnter: object whose flag is set */
    TADENTER_STATE        = 0x20,   /* TAdEnter: state, set to 3 */
    LAYOUT_OWNER_MODE     = 0x34,   /* owner mode (1 or 2) */
    LAYOUT_ELEM_PARENT    = 0x6C,   /* owner: layout element parent */
    LAYOUT_AE_PARENT      = 0x70,   /* owner: AE layer parent */
    LAYOUT_G_A            = -0x416C, /* r13 global: selection a */
    LAYOUT_G_B            = -0x4168, /* r13 global: selection b */
    LAYOUT_G_IDX          = -0x4164, /* r13 global: slot index */
    LAYOUT_G_NEXT         = -0x4160, /* r13 global: next slot index (max 3) */
    REALLOC_G_OWNER       = -0x4120, /* r13 global: buffer owner */
    REALLOC_OWNER_BUF     = 0x1C,   /* owner: buffer */
    REALLOC_OWNER_DIRTY   = 0x54,   /* owner: flag set to 1 */
    CHRSEL_COLUMN         = 0x4EC,  /* TAdChrSelPlyPlateGC: selected column */
    CHRSEL_CELL_TABLE     = 0x4AC,  /* cell index table: 0xC bytes per plate slot, 4 per column */
    CHRSEL_CELL_USED      = 0x444,  /* used flags: 0xC bytes per cell, 4 per column */
    CHRSEL_CELL_F0       = 0x24,   /* cell float 0 (copied to the plate animation) */
    CHRSEL_CELL_F1       = 0x28,   /* cell float 1 */
    CHRSEL_CELL_F2       = 0x2C,   /* cell float 2 */
    CHRSEL_CELL_F3       = 0x30,   /* cell float 3 */
    CHRSEL_ANIM_F0        = 0x1A4,  /* plate animation block (0x60 per slot): float 0 */
    CHRSEL_ANIM_F1        = 0x1A8,
    CHRSEL_ANIM_F2        = 0x1AC,
    CHRSEL_ANIM_F3        = 0x1B0,
    CHRSEL_ANIM_F4        = 0x1B4,
    CHRSEL_ANIM_F5        = 0x1B8,
    CHRSEL_ANIM_F6        = 0x1BC,
    CHRSEL_ANIM_F7        = 0x1C0,
    CHRSEL_TAB_FLAGS      = 0x20,   /* table at 0x80466B38: flag cells (0x14 per cell, 4 per column) */
    CHRSEL_TAB_SLOT_USED  = 0x98,   /* table at 0x80466B38: one word per plate slot, set to 1 */
    CHRSEL_STK_BIAS_HI    = 0x10,   /* stack double 1: 0x43300000 */
    CHRSEL_STK_BIAS_LO    = 0x14,   /* stack double 1: slot ^ 0x80000000 */
    CHRSEL_STK_BIAS2_HI   = 0x18,   /* stack double 2: 0x43300000 */
    CHRSEL_STK_BIAS2_LO   = 0x1C,   /* stack double 2: slot ^ 0x80000000 */
    CHRSEL_STK_FREE_ROW   = 8,      /* stack: FindFirstFreeCell result, first word */
    CHRSEL_STK_FREE_COL   = 0xC,    /* stack: FindFirstFreeCell result, second word */
    POOL_F32_1_256        = 0x51B4, /* r2 pool f32 0.00390625 (1/256) */
    POOL_F32_0_0_51CC     = 0x51CC, /* r2 pool f32 0.0 */
    POOL_F32_7_0          = 0x4748, /* r2 pool f32 7.0 */
    POOL_F32_12_0         = 0x4750, /* r2 pool f32 12.0 */
    POOL_F32_1_0_4740     = 0x4740, /* r2 pool f32 1.0 */
    POOL_F32_1_32768      = 0x3D10, /* r2 pool f32 3.0517578125e-05 (1/32768) */
    POOL_F32_3_0          = 0x3D14, /* r2 pool f32 3.0 */
    POOL_F32_0_0_3D18     = 0x3D18, /* r2 pool f32 0.0 */
    POOL_F32_50_0         = 0x3D0C, /* r2 pool f32 50.0 */
    POOL_F32_M50_0        = 0x3D08, /* r2 pool f32 -50.0 */
};
#define PLYMOTION_FIELD_VTABLE  G_PLYMOTION_FIELD_VT  /* vtable of the PlyMotionSet field object */
#define CHRSEL_SE_DENY         0x52B06u     /* sound id: selection denied */
#define WAVEEMITTER_VTABLE      G_WAVEEMITTER_VTABLE  /* TWaveEmitter vtable */
#define ANONVT_46D36C_VTABLE    G_ANONVT_46D36C_VTABLE  /* TAnonVt0046d36c vtable */
#define CREATURE_BASE_VTABLE    G_CREATURE_BASE_VTABLE  /* TCFigureCreatureBase vtable */
#define AIOBJ_REC_TABLE         G_AIOBJ_REC_TABLE  /* table of 0x1C-byte AI object records (picked at random) */
#define AIOBJ_REC_STRIDE        0x1C         /* size of one record */
#define AIOBJ_REC_SPECIAL       G_AIOBJ_ALT_TABLE  /* the record used for kind 0x29E */
#define AIOBJ_KIND_SPECIAL      0x29E        /* kind that uses the special record */
#define AIOBJ_BLOCK_DEFAULTS    G_AIOBJ_BLOCK_DEFAULTS  /* 12 default words of the parameter block */
#define BUFFEROBJ_VTABLE        G_BUFFEROBJ_VTABLE  /* vtable of the buffer object */
#define RATING_MAX              0x1863B      /* rating upper bound */
#define LAYOUT_SEL_TABLE        G_MPCS_SLOT_TABLE  /* table: 8 bytes per slot (0, selection) */
#define LAYOUT_AE_ID_TABLE      G_FILESEL_SLOT_LAYERS  /* table: AE layer id per slot */
#define LAYOUT_KIND_TABLE       G_LAYOUT_ELEM_IDS  /* table: layout element kind per (mode, a, b) */
#define POSITIONALSE_VTABLE     G_POSITIONALSE_VTABLE  /* TPositionalSE vtable */

/* Round 2 names (same spelling and value as the other port files use for the same class). */
enum {
    PAD_HELD              = 0x48,   /* pad record: buttons held this frame */
    MSG_POS_X             = 0x24,   /* TMessageText: s32 screen x */
    MSG_POS_Y             = 0x28,   /* TMessageText: s32 screen y */
    MSG_WIDTH             = 0x2C,   /* TMessageText: s32 box width */
    MSG_HEIGHT            = 0x30,   /* TMessageText: s32 box height */
    MSG_FLAGS             = 0x58,   /* TMessageText: flag bits */
    MSG_PAD_INDEX         = 0x64,   /* TMessageText: pad record index */
    MSG_ARROW             = 0x88,   /* TMessageText: prompt arrow object */
    AELAYER_EMBEDDED      = 0x1C,   /* TAeLayer: the embedded layout element (what the LayoutElem_* calls take) */
    LAYOUT_SEL_LAYERS     = 0x20,   /* table after the 4 {0, selection} slots: u32[] AE layer object per index */
    LAYOUT_TITLE_BUF      = 0x30,   /* text buffer the title string is formatted into */
    CHRSEL_TABLE4_LAST    = 0xC,    /* chrsel table 4: last word (the stored plate slot) */
    BOMA_TABLE_KEYTRACKS_A = 0x00,  /* 6-word tables at G_BOMA_KEYTRACKS_A: +0x00 key tracks of motion 3 */
    BOMA_TABLE_KEYTRACKS_B = 0x18,  /* ... +0x18 key tracks of motion 4 */
    BOMA_TABLE_MODELS     = 0x30,   /* ... +0x30 per-variant models */
    BOMA_MODEL_BONES      = 0x430,  /* model field: bone block */
    BOMA_BONES_NODES      = 8,      /* bone block field: node array */
    BOMA_SHARED_MOTIONS   = 0x434,  /* shared model field: 8-byte motion entries */
    BOMA_NAMES_MOTION_BASE = 0xDC,  /* offset of the motion index words in the 0x8046E3D0 table */
    BOMA_NAMES_MODEL_FILES = 0x1AC, /* offset of the per-variant model file name pointers in that table */
    AIOBJ_BLK_REC_C       = 4,      /* parameter block f32: record field +0xC */
    AIOBJ_BLK_POS_X       = 8,      /* parameter block f32: position x */
    AIOBJ_BLK_POS_Y       = 0xC,    /* parameter block f32: ground height + record field +0 */
    AIOBJ_BLK_POS_Z       = 0x10,   /* parameter block f32: position z */
    AIOBJ_BLK_ARG_F       = 0x14,   /* parameter block f32: the float argument (f1) */
    AIOBJ_BLK_REC_10      = 0x18,   /* parameter block f32: record field +0x10 */
    AIOBJ_BLK_POS2_X      = 0x24,   /* parameter block f32: position x (second copy) */
    AIOBJ_BLK_POS2_Y      = 0x28,   /* parameter block f32: ground height + record field +0x18 */
    AIOBJ_BLK_POS2_Z      = 0x2C,   /* parameter block f32: position z (second copy) */
    VEC_Y                 = 4       /* offset of the y component inside a vec3 */
};



/** 8002A334 PSO3_Object_Set834AndUpdate (12 instructions). Stores arg4 in the object's field 0x834, then calls the
 *  object's virtual method at vtable+0x10 with (object, arg4). Returns that method's r3. */
void port_Object_Set834AndUpdate(CPUState* ctx) {
    const u32 self = ctx->gpr[3], value = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* store the new value, then dispatch virtual slot 4 (vtable+0x10) with (self, value) */
    g_w32(ctx, self + 0x834, value);
    const u32 method = g_u32(ctx, g_u32(ctx, self) + 0x10);
    ctx->gpr[12] = method;
    ctx->ctr = method;
    guest_call(ctx, method, self, value);
    port_frame_leave(ctx, 0x10);
}

/** 800A3AFC PSO3_Exi_IsDeviceKind (24 instructions). Asks the EXI layer for a device id (callee fills a word on the
 *  stack) and returns 1 when it is 4 or 5, otherwise 0. */
void port_Exi_IsDeviceKind(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* the callee writes the EXI device id to the stack word */
    guest_call(ctx, 0x803E0B58u, sp + 8);
    const s32 kind = g_s32(ctx, sp + 8);
    ctx->gpr[0] = (u32)kind;
    /* device kinds 4 and 5 count as a match */
    ctx->gpr[3] = (kind == 4 || kind == 5) ? 1 : 0;
    port_frame_leave(ctx, 0x10);
}

/** 800CA6DC PSO3_Pad_IsHeldWithStickAlt (16 instructions). Asks PSO3_Pad_MaskWithStickAlt (0x800CA534) for the pad
 * mask of this pad record and returns 1 when any of those bits is set in the record's held-buttons word (+0x48), else 0. */
void port_Pad_IsHeldWithStickAlt(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* the pad mask for this record, tested against the held-buttons word at +0x48 */
    const u32 mask = guest_call(ctx, PSO3_Pad_MaskWithStickAlt, self);
    ctx->gpr[3] = (g_u32(ctx, self + PAD_HELD) & mask) != 0;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800DC018 PSO3_Array4x4_Dtor (23 instructions). Destructor: destroys the 4x4 element array at self+8 (element destructor
 * 0x800DC074), frees the object when the delete flag arg4 (signed 16-bit) is positive. Returns self. */
void port_Array4x4_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    if (self) {
        /* destroy the 4 x 4 element array at +8, then free the object when asked to delete */
        guest_call(ctx, SDK___destroy_arr, self + 8, PSO3_SysFree_Thunk33 /* lis -0x7ff2; addi -0x3f8c */, 4, 4);
        if ((s16)flag > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800DC54C PSO3_TForceOperate_SetClassSkillLevelClamped (25 instructions). For skill slots 0..3: computes the class skill cap (0x800DC5B0) and sets the level (0x800DC7D8) on the object. */
void port_TForceOperate_SetClassSkillLevelClamped(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x20);
    ctx->gpr[28] = self;
    ctx->gpr[29] = arg4;
    ctx->gpr[30] = arg5;
    /* per skill slot: compute the class cap, then set the level to it */
    for (u32 slot = 0; slot < 4; slot++) {
        ctx->gpr[31] = slot;
        const u32 cap = guest_call(ctx, PSO3_TForceOperate_ComputeClassSkillCap, arg4, arg5, slot);
        guest_call(ctx, PSO3_TForceOperate_SetClassSkillLevel, self, cap, slot);
    }
    ctx->gpr[31] = 4;
    ctx->gpr[28] = old28; ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 80115A4C PSO3_MemCard_WriteCharacterFile (26 instructions). Reads the signed byte global (-0x5E38(r13)), stores it as the
 * card slot (-0x53F4(r13)); if slot < 2 writes the character file and returns that result, else returns -1. Sets the op
 * state (-0x53F8(r13)) to 0x13. */
void port_MemCard_WriteCharacterFile(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    /* the card slot comes from a signed-byte game global */
    u32 slot = (u32)(s32)(s8)guest_call(ctx, PSO3_GetGlobalByte5E38);          /* PSO3_GetGlobalByte5E38, extsb */
    u32 result = 0xFFFFFFFFu;
    g_w32(ctx, SMALL_DATA(MEMCARD_SLOT_INDEX), slot);
    /* only slots 0 and 1 exist; otherwise the result stays -1 */
    if ((s32)slot < 2) {
        ctx->gpr[3] = slot;
        guest_call(ctx, PSO3_Global_Set4aec, slot);                          /* PSO3_Global_Set4aec: stw r3,-0x4aec(r13) */
        g_w32(ctx, SMALL_DATA(MEMCARD_IO_PENDING), 1);
        result = guest_call(ctx, PSO3_MemCard_WriteFile, g_u32(ctx, SMALL_DATA(MEMCARD_SLOT_INDEX)), G_CF_FILE_REC /* lis -0x7fbb; addi 0x5290 */,
                            g_u32(ctx, SMALL_DATA(MEMCARD_FILE_BUF)), g_u32(ctx, G_SD_CARD_FILE_BLOCKS));   /* PSO3_MemCard_WriteFile */
    }
    /* the op state is set whether or not the write happened */
    g_w32(ctx, SMALL_DATA(MEMCARD_OP_STATE), MEMCARD_OP_CHAR_WRITE);
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x10);
}

/** 80115B68 PSO3_MemCard_ReadSystemSlot1 (21 instructions). Opens the system file on slot 1 (channel 1); if the open returns 0, sets the "read" flag and reads the file. */
void port_MemCard_ReadSystemSlot1(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    const u32 name = G_STR_CARD_SYSTEM; /* lis -0x7fbb; addi 0x52e4 */
    /* open the system file on channel 1; on success mark the I/O and read it into the system buffer */
    if (guest_call(ctx, PSO3_MemCard_OpenByName, 1, name, 1) == 0) {
        g_w32(ctx, SMALL_DATA(MEMCARD_IO_PENDING), 1);
        guest_call(ctx, PSO3_MemCard_ReadFile, 1, name, g_u32(ctx, SMALL_DATA(MEMCARD_SYSTEM_BUF)));
    }
    port_frame_leave(ctx, 0x10);
}

/** 80115BBC PSO3_MemCard_ReadCharacterSlot (21 instructions). Opens the character-slot file (name string at 0x80455290)
 * on card 1 and, if the open succeeded (returned 0), flags -0x5ECC(r13) = 1 and reads the file with the buffer taken
 * from -0x53DC(r13). Returns the result of the last call made. */
void port_MemCard_ReadCharacterSlot(CPUState* ctx) {
    const u32 name = G_CF_FILE_REC; /* lis -0x7fbb; addi 0x5290 */
    port_frame_enter(ctx, 0x10);
    /* open the character file on channel 1; on success mark the I/O and read it into the file buffer */
    if (guest_call(ctx, PSO3_MemCard_OpenByName, 1, name, 1) == 0) {
        g_w32(ctx, SMALL_DATA(MEMCARD_IO_PENDING), 1);
        const u32 buffer = g_u32(ctx, SMALL_DATA(MEMCARD_FILE_BUF));
        guest_call(ctx, PSO3_MemCard_ReadFile, 1, name, buffer);
    }
    port_frame_leave(ctx, 0x10);
}

/** 80116B60 PSO3_MemCard_CloseSystemFileAlt (34 instructions). If the system save exists and no card op is pending: finish
 * and close slot 1, reopen the system file by name and re-read system slot 1 (op state 0x16 if that read fails).
 * Returns 0xFFFF0000 when nothing was done, a failing step's code, else the read result. */
void port_MemCard_CloseSystemFileAlt(CPUState* ctx) {
    const u32 old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    u32 r31 = MEMCARD_NOT_DONE;                                           /* lis r31, -1 */
    ctx->gpr[31] = r31;
    u32 result = r31;
    /* only when the checksum buffer exists and no card op is pending */
    if (g_u32(ctx, SMALL_DATA(MEMCARD_CHANNEL_BUF)) != 0 && guest_call(ctx, PSO3_MemCard_GetOpState) == 0) {      /* GetOpState */
        r31 = guest_call(ctx, PSO3_MemCard_FinishAndClose, 1);                       /* FinishAndClose */
        ctx->gpr[31] = r31;
        result = r31;
        if (r31 == 0) {
            /* reopen the system file, then re-read system slot 1 */
            r31 = guest_call(ctx, PSO3_MemCard_OpenByName, 1, G_STR_CARD_SYSTEM /* lis -0x7fbb; addi 0x52e4 */, 1);   /* OpenByName */
            ctx->gpr[31] = r31;
            result = r31;
            if (r31 == 0) {
                result = guest_call(ctx, PSO3_MemCard_ReadSystemSlot1);               /* ReadSystemSlot1 */
                if (result == 0) g_w32(ctx, SMALL_DATA(MEMCARD_OP_STATE), MEMCARD_OP_SYSTEM_READ_FAILED);
            }
        }
    }
    ctx->gpr[3] = result;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80116D4C PSO3_MemCard_CloseSystemFileAlt_Thunk (14 instructions). Runs CloseSystemFileAlt and sets the flag
 * -0x53C8(r13) to 1 when it returned 0, else 0. Returns the callee's result. */
void port_MemCard_CloseSystemFileAlt_Thunk(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    const u32 r = guest_call(ctx, PSO3_MemCard_CloseSystemFileAlt);
    /* flag = 1 only when the call returned 0 (success) */
    g_w32(ctx, SMALL_DATA(MEMCARD_CLOSE_OK), 0);
    if (r == 0) g_w32(ctx, SMALL_DATA(MEMCARD_CLOSE_OK), 1);
    ctx->gpr[3] = r;
    port_frame_leave(ctx, 0x10);
}

/** 80116D84 PSO3_MemCard_ReadCharacterSlotAndClose (30 instructions). When the card-op flag -0x5414(r13) is set and the
 * op state is 0x16: closes the card (FinishAndClose), then reads the character slot; if both returned 0 sets
 * -0x53F8(r13) = 0x14 and reads the calendar time into 0x804A7D1C. Returns the first nonzero result (0xFFFF0000 when the
 * conditions were not met). */
void port_MemCard_ReadCharacterSlotAndClose(CPUState* ctx) {
    const u32 old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    u32 result = MEMCARD_NOT_DONE;                                /* lis r31, -1 */
    ctx->gpr[31] = result;
    if (g_u32(ctx, SMALL_DATA(MEMCARD_SAVE_BUF)) != 0) {
        /* op state 0x16: close the card, then read the character slot */
        if (guest_call(ctx, PSO3_MemCard_GetOpState) == MEMCARD_OP_SYSTEM_READ_FAILED) {
            result = guest_call(ctx, PSO3_MemCard_FinishAndClose, 1);
            ctx->gpr[31] = result;
            if (result == 0) {
                result = guest_call(ctx, PSO3_MemCard_ReadCharacterSlot, 1);
                ctx->gpr[31] = result;
                if (result == 0) {
                    g_w32(ctx, SMALL_DATA(MEMCARD_OP_STATE), MEMCARD_OP_CHAR_READ);
                    guest_call(ctx, PSO3_GetCalendarTime, MEMCARD_CALENDAR_BUF); /* PSO3_GetCalendarTime; lis -0x7fb6; addi 0x7d1c */
                }
            }
        }
    }
    ctx->gpr[3] = result;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80118128 PSO3_Checksum_CRC32ToBuffer (22 instructions). Copies 0x12C bytes from (DAT -0x53D4(r13) + 0x2048) into the
 *  buffer at -0x5400(r13), clears the buffer's first word (the stored checksum), computes PSO3_CRC32 over the 0x12C bytes
 *  and compares it with the stored word (the result only goes to cr0). Returns the CRC32. */
void port_Checksum_CRC32ToBuffer(CPUState* ctx) {
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* copy the checksummed block into the checksum buffer */
    const u32 src = g_u32(ctx, SMALL_DATA(MEMCARD_SYSTEM_BUF)) + MEMCARD_CHECKSUM_SRC;
    guest_call(ctx, SDK_memmove, g_u32(ctx, SMALL_DATA(MEMCARD_CHANNEL_BUF)), src, MEMCARD_CHECKSUM_BYTES);
    const u32 buffer = g_u32(ctx, SMALL_DATA(MEMCARD_CHANNEL_BUF));
    const u32 stored = g_u32(ctx, buffer);
    ctx->gpr[31] = stored;
    /* the stored checksum word is cleared before the CRC is taken */
    g_w32(ctx, buffer, 0);
    const u32 crc = guest_call(ctx, PSO3_CRC32, g_u32(ctx, SMALL_DATA(MEMCARD_CHANNEL_BUF)), MEMCARD_CHECKSUM_BYTES);
    /* cmplw r3, r31 -> cr0 (the caller does not read it; mirrored anyway) */
    ctx->cr = (ctx->cr & 0x0FFFFFFFu) | ((crc < stored ? 8u : crc > stored ? 4u : 2u) | ((ctx->xer >> 31) & 1u)) << 28;
    ctx->gpr[3] = crc;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80118684 PSO3_CardFile_DecryptAndVerify (22 instructions). Stores the field at +0x118 of the (-0x5400) global into
 * 0x804A7D28 / +4, copies 0x194B0 bytes from (-0x53DC)+0x2048 into the save buffer (-0x5414), decrypts it and verifies.
 * Returns the verify result. */
void port_CardFile_DecryptAndVerify(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    /* the crypt key is the +0x118 field of the checksum-buffer global */
    const u32 key = guest_call(ctx, PSO3_Global_Get118);
    const u32 tab = G_CRYPT_SEEDS;                                     /* lis -0x7fb6; addi 0x7d28 */
    const u32 src = g_u32(ctx, SMALL_DATA(MEMCARD_FILE_BUF)) + MEMCARD_CHECKSUM_SRC;
    g_w32(ctx, tab + CRYPT_SEEDS_STEP, key);
    g_w32(ctx, tab, key);
    /* copy the save data out of the file buffer, decrypt it and verify the card file */
    guest_call(ctx, SDK_memmove, g_u32(ctx, SMALL_DATA(MEMCARD_SAVE_BUF)), src, MEMCARD_SAVE_BYTES /* lis 2; addi -0x6b50 */);
    guest_call(ctx, PSO3_DecryptBlock, g_u32(ctx, SMALL_DATA(MEMCARD_SAVE_BUF)));
    guest_call(ctx, PSO3_Card1_VerifyAndRead);                                    /* PSO3_Card1_VerifyAndRead -> r3 */
    port_frame_leave(ctx, 0x10);
}

/** 80118788 PSO3_Save_EncryptAndCreateEntry (17 instructions). Stores the (-0x5404) global's +0x118 field into
 * 0x804A7D28 / +4, encrypts the save buffer (-0x5418) and creates the file entry 1. Returns 1. */
void port_Save_EncryptAndCreateEntry(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    const u32 key = guest_call(ctx, PSO3_GetGlobal5404_Field118);
    const u32 tab = G_CRYPT_SEEDS;                                     /* lis -0x7fb6; addi 0x7d28 */
    g_w32(ctx, tab + CRYPT_SEEDS_STEP, key);
    g_w32(ctx, tab, key);
    /* encrypt the save buffer, then create file entry 1 */
    guest_call(ctx, PSO3_EncryptBlock, g_u32(ctx, SMALL_DATA(MEMCARD_SAVE_BUF_ENC)));
    guest_call(ctx, PSO3_CreateFileEntry, 1);
    ctx->gpr[3] = 1;
    port_frame_leave(ctx, 0x10);
}

/** 801552C4 PSO3_Window_ApplyPreset_ThunkK (17 instructions). Copies the 12-byte preset at 0x8045AF30 to a local and
 * calls PSO3_Window_ApplyPreset(self, &local). Returns its result. */
void port_Window_ApplyPreset_ThunkK(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 src = 0x8045AF30u;                                     /* lis -0x7fba; addi -0x50d0 */
    const u32 w0 = g_u32(ctx, src), w1 = g_u32(ctx, src + 4), w2 = g_u32(ctx, src + 8);
    g_w32(ctx, sp + 8, w0);
    g_w32(ctx, sp + 0xC, w1);
    g_w32(ctx, sp + 0x10, w2);
    ctx->gpr[5] = w1; ctx->gpr[6] = w0; ctx->gpr[7] = src;
    guest_call(ctx, PSO3_Window_ApplyPreset, self, sp + 8);
    port_frame_leave(ctx, 0x20);
}

/** 8015FCF8 PSO3_WEntry_SetItemNameC (32 instructions). Initialises a window entry as an item-name label: float at +0xC,
 * bytes +0x20/+0x21 = 0x35, owned string +0x24 from text group-2 entry 0xF7, +0x34 = 0xFF909090, +0x1C = arg4,
 * flags (+2) |= 0xC5. Returns the owned string pointer. */
void port_WEntry_SetItemNameC(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg4;
    /* the float at +0xC comes from the constant pool (f32 0.0) */
    const u32 bits = g_u32(ctx, GUEST_R2 - 0x5E7C);
    set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x5E7C));
    g_w32(ctx, self + WENTRY_FLOAT_C, bits);
    g_w8(ctx, self + WENTRY_FONT0, 0x35);
    g_w8(ctx, self + WENTRY_FONT1, 0x35);
    /* the label text is replaced by group-2 text 0xF7; the entry owns the new string */
    const u32 text = guest_call(ctx, PSO3_Text_GetGroup2, TEXT_GROUP2_ITEM_NAME_C);
    const u32 owned = guest_call(ctx, PSO3_WEntry_SetOwnedStr, self, text, g_u32(ctx, self + WENTRY_OWNED_STR), 8, 1);   /* SetOwnedStr */
    g_w32(ctx, self + WENTRY_OWNED_STR, owned);
    g_w32(ctx, self + WENTRY_COLOR, WENTRY_COLOR_GREY);                            /* lis -0x6f; addi -0x6f70 */
    g_w32(ctx, self + WENTRY_ARG, arg4);
    g_w16(ctx, self + WENTRY_FLAGS, g_u16(ctx, self + WENTRY_FLAGS) | WENTRY_ITEMNAME_FLAGS);
    ctx->gpr[3] = owned;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8016D2A4 PSO3_TWindow_SetItemNameCFromEntry (21 instructions). If the window's fill counter (s16 at +0x76) is
 *  below its capacity (s16 at +0x7A), sets the item name on the entry at that index (arg4 = item) and bumps the
 *  counter. Returns r3 = old counter value on the fill path, otherwise self. */
void port_TWindow_SetItemNameCFromEntry(CPUState* ctx) {
    const u32 self = ctx->gpr[3], item = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = item;
    ctx->gpr[30] = self;
    const s32 count = g_s16(ctx, self + TWINDOW_FILL_COUNT);
    const s32 cap = g_s16(ctx, self + TWINDOW_CAPACITY);
    ctx->gpr[4] = (u32)count;
    ctx->gpr[0] = (u32)cap;
    /* room left: label the next entry with the item and bump the fill counter */
    if (count < cap) {
        const u32 entry = guest_call(ctx, PSO3_TWindowBase_GetEntry, self, (u32)count);
        guest_call(ctx, PSO3_WEntry_SetItemNameC, entry, item);
        const s32 now = g_s16(ctx, self + TWINDOW_FILL_COUNT);
        ctx->gpr[3] = (u32)now;
        ctx->gpr[0] = (u32)(now + 1);
        g_w16(ctx, self + TWINDOW_FILL_COUNT, (u32)(now + 1));
    }
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80179598 PSO3_TWindowSubGameEnd_Dtor (29 instructions). Destructor: sets the vtable (0x8045C310), deletes the UI
 *  object at +0x28, runs the TObject dtor and frees the block when the delete flag (arg4, s16) is positive. Returns self. */
void port_TWindowSubGameEnd_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    if (self != 0) {
        ctx->gpr[3] = G_SYSFREE_ARG_BLOCK - 0x3CF0u;   /* lis -0x7fba; addi -0x3cf0 = 0x8045C310 */
        g_w32(ctx, self + TWINDOW_VTABLE, VTABLE_TWindowSubGameEnd);
        const u32 ui = g_u32(ctx, self + TWINDOWSUBGAMEEND_UI);
        ctx->gpr[3] = ui;
        if (ui != 0) {
            guest_call(ctx, PSO3_UIObject_DeleteWrap, ui);
            g_w32(ctx, self + TWINDOWSUBGAMEEND_UI, 0);
        }
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801943A4 PSO3_Vec2_Copy_Thunk7_Thunk (20 instructions). If the object's field 0x24 is still 0: reads the object's
 *  position pair into a local (PSO3_Object_GetPosPair), copies it into arg4 (PSO3_Vec2_Copy_Thunk7) and stores arg4 in
 *  field 0x24. Otherwise does nothing (r3 stays the object). */
void port_Vec2_Copy_Thunk7_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3], dest = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[30] = self;
    ctx->gpr[31] = dest;
    /* only the first call copies the position pair */
    if (g_u32(ctx, self + VEC2OWNER_DEST_PTR) == 0) {
        guest_call(ctx, PSO3_Object_GetPosPair, self, sp + STK_POS_PAIR);
        guest_call(ctx, PSO3_Vec2_Copy_Thunk7, dest, sp + STK_POS_PAIR);
        g_w32(ctx, self + VEC2OWNER_DEST_PTR, dest);
    }
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 8019566C PSO3_PlyMotionSet_Field_Dtor (22 instructions). Destructor: sets the vtable word at +8 (0x80466288), runs
 *  the TPlyMotionSetIface dtor (arg 0) and frees the block to the game heap when the delete flag (arg4, s16) is
 *  positive. Returns self. */
void port_PlyMotionSet_Field_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    if (self != 0) {
        ctx->gpr[5] = G_SYSFREE_ARG_BLOCK;             /* lis -0x7fba */
        ctx->gpr[0] = PLYMOTION_FIELD_VTABLE;             /* lis -0x7fba; addi 0x6288 */
        g_w32(ctx, self + PLYMOTION_VTABLE, PLYMOTION_FIELD_VTABLE);
        guest_call(ctx, PSO3_TPlyMotionSetIface_Dtor, self, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_TPlyOnCountOver_FreeToGameHeap, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8019E688 PSO3_TAdChrSelPlyPlateGC_ConfirmSelection (197 instructions). Character-select plate: confirms the
 *  currently selected cell. Plays the "deny" sound when the cell's flag word is already -1, marks the plate/cell
 *  tables, copies the cell's 4 floats (+0x24..+0x30) into the plate's animation block, fills in the scale/position
 *  floats, then picks the next free plate slot and free cell (selection index -1 adjusted). When arg4 is non-zero
 *  and the old slot is valid, creates the layout element with text. */
void port_TAdChrSelPlyPlateGC_ConfirmSelection(CPUState* ctx) {
    const u32 self = ctx->gpr[3], create = ctx->gpr[4];
    const u32 old24 = ctx->gpr[24], old25 = ctx->gpr[25], old26 = ctx->gpr[26], old27 = ctx->gpr[27];
    const u32 old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    const u32 SLOT = SMALL_DATA(CHRSEL_PLATE_SLOT);           /* current plate slot index (r13-0x4d70) */
    const u32 tab = G_SYSFREE_ARG_BLOCK + 0x6B38u;     /* lis -0x7fba; addi 0x6b38 = 0x80466B38 */
    ctx->gpr[26] = self;
    ctx->gpr[27] = create;
    ctx->gpr[31] = tab;
    const u32 oldSlot = g_u32(ctx, SLOT);
    ctx->gpr[30] = oldSlot;
    const u32 col0 = guest_call(ctx, PSO3_Object_Get4ec, self);   /* Object_Get4ec: g_u32(self + 0x4ec) */
    ctx->gpr[29] = col0;
    ctx->gpr[3] = self;
    const u32 entry = guest_call(ctx, PSO3_TAdChrSel_GetSlotEntry, self);  /* GetSlotEntry */
    ctx->gpr[28] = entry;

    /* step 1: deny sound if the cell is taken, then mark the cell and the plate slot as used */
    /* flag cell: tab + CHRSEL_TAB_FLAGS + (cell + 1) * 0x14 + (col + 1) * 4 */
    const u32 flags = tab + CHRSEL_TAB_FLAGS;
    const u32 col1 = g_u32(ctx, self + CHRSEL_COLUMN);
    ctx->gpr[25] = flags;
    const u32 cell1 = g_u32(ctx, self + g_u32(ctx, SLOT) * 0xC + col1 * 4 + CHRSEL_CELL_TABLE);
    const u32 flagOff = (cell1 + 1) * 0x14 + (col1 + 1) * 4;
    ctx->gpr[24] = flagOff;
    if (g_u32(ctx, flags + flagOff) == 0xFFFFFFFFu)
        guest_call(ctx, PSO3_SE_Play_80130608, CHRSEL_SE_DENY, 0, 0, 0);   /* PSO3_SE_Play (lis 5; addi 0x2b06) */

    const u32 slot = g_u32(ctx, SLOT);
    g_w32(ctx, flags + flagOff, 0xFFFFFFFFu);
    g_w32(ctx, tab + CHRSEL_TAB_SLOT_USED + slot * 4, 1);
    const u32 cst = 0x80410000u + 0x2238u;     /* lis -0x7fbf; addi 0x2238 */
    const u32 cfl = 0x80410000u + 0x2218u;     /* lis -0x7fbf; addi 0x2218 */
    /* step 2: copy the cell floats into the plate animation block (int-to-float bias trick for the slot index) */
    set_fpr(ctx, 4, read_f64(ctx, cst));            /* f4 = 2^52 bias double */
    const u32 col2 = g_u32(ctx, self + CHRSEL_COLUMN);
    const u32 cellArr = self + slot * 0xC + CHRSEL_CELL_TABLE;
    set_fpr(ctx, 3, g_f32(ctx, cfl + 4));
    set_fpr(ctx, 0, g_f32(ctx, cfl));
    g_w32(ctx, tab + slot * 4, g_u32(ctx, cellArr + col2 * 4) + col2 * 4);
    set_fpr(ctx, 2, g_f32(ctx, GUEST_R2 - POOL_F32_1_256));
    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - POOL_F32_0_0_51CC));
    set_fpr(ctx, 0, (float)(ctx->fpr[0] * ctx->fpr[2]));
    g_w32(ctx, sp + CHRSEL_STK_BIAS_HI, 0x43300000u);
    {
        const u32 col = g_u32(ctx, self + CHRSEL_COLUMN);
        const u32 cell = g_u32(ctx, cellArr + col * 4);
        const u32 src = self + cell * 0x60 + col * 0x20;
        set_fpr(ctx, 5, g_f32(ctx, src + CHRSEL_CELL_F0));
        write_f32(ctx, self + slot * 0x60 + CHRSEL_ANIM_F0, ctx->fpr[5]);
    }
    {
        const u32 s2 = g_u32(ctx, SLOT), col = g_u32(ctx, self + CHRSEL_COLUMN);
        const u32 cell = g_u32(ctx, self + s2 * 0xC + col * 4 + CHRSEL_CELL_TABLE);
        set_fpr(ctx, 5, g_f32(ctx, self + cell * 0x60 + col * 0x20 + CHRSEL_CELL_F2));
        write_f32(ctx, self + s2 * 0x60 + CHRSEL_ANIM_F2, ctx->fpr[5]);
    }
    {
        const u32 s2 = g_u32(ctx, SLOT), col = g_u32(ctx, self + CHRSEL_COLUMN);
        const u32 cell = g_u32(ctx, self + s2 * 0xC + col * 4 + CHRSEL_CELL_TABLE);
        set_fpr(ctx, 5, g_f32(ctx, self + cell * 0x60 + col * 0x20 + CHRSEL_CELL_F1));
        write_f32(ctx, self + s2 * 0x60 + CHRSEL_ANIM_F1, ctx->fpr[5]);
    }
    {
        const u32 s2 = g_u32(ctx, SLOT), col = g_u32(ctx, self + CHRSEL_COLUMN);
        const u32 cell = g_u32(ctx, self + s2 * 0xC + col * 4 + CHRSEL_CELL_TABLE);
        set_fpr(ctx, 5, g_f32(ctx, self + cell * 0x60 + col * 0x20 + CHRSEL_CELL_F3));
        write_f32(ctx, self + s2 * 0x60 + CHRSEL_ANIM_F3, ctx->fpr[5]);
    }
    write_f32(ctx, self + g_u32(ctx, SLOT) * 0x60 + CHRSEL_ANIM_F4, ctx->fpr[1]);
    {
        const u32 s2 = g_u32(ctx, SLOT);
        g_w32(ctx, sp + CHRSEL_STK_BIAS_LO, s2 ^ 0x80000000u);
        set_fpr(ctx, 1, read_f64(ctx, sp + CHRSEL_STK_BIAS_HI));
        set_fpr(ctx, 1, (float)(ctx->fpr[1] - ctx->fpr[4]));
        set_fpr(ctx, 1, (float)(ctx->fpr[1] * ctx->fpr[3]));
        set_fpr(ctx, 1, (float)(ctx->fpr[1] * ctx->fpr[2]));
        write_f32(ctx, self + s2 * 0x60 + CHRSEL_ANIM_F5, ctx->fpr[1]);
    }
    write_f32(ctx, self + g_u32(ctx, SLOT) * 0x60 + CHRSEL_ANIM_F6, ctx->fpr[0]);
    {
        const u32 s2 = g_u32(ctx, SLOT);
        g_w32(ctx, sp + CHRSEL_STK_BIAS2_HI, 0x43300000u);
        g_w32(ctx, sp + CHRSEL_STK_BIAS2_LO, s2 ^ 0x80000000u);
        set_fpr(ctx, 0, read_f64(ctx, sp + CHRSEL_STK_BIAS2_HI));
        set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[4]));
        fmadds_to_fpr(ctx, 0, 0, 3, 3);               /* fmadds f0 = f0 * f3 + f3 */
        set_fpr(ctx, 0, (float)(ctx->fpr[0] * ctx->fpr[2]));
        write_f32(ctx, self + s2 * 0x60 + CHRSEL_ANIM_F7, ctx->fpr[0]);
    }
    {
        const u32 s2 = g_u32(ctx, SLOT), col = g_u32(ctx, self + CHRSEL_COLUMN);
        const u32 cell = g_u32(ctx, self + s2 * 0xC + col * 4 + CHRSEL_CELL_TABLE);
        g_w32(ctx, self + cell * 0xC + col * 4 + CHRSEL_CELL_USED, 0);
    }
    /* step 3: record the slot in the slot table, then move to the next free plate slot and cell */
    guest_call(ctx, PSO3_Table4_InsertValue);              /* Table4_InsertValue (reads the slot global itself) */
    const u32 newSlot = guest_call(ctx, PSO3_TAdChrSelPlyPlateGC_FindFirstFreePlateSlot, self);   /* FindFirstFreePlateSlot */
    g_w32(ctx, SLOT, newSlot);
    guest_call(ctx, PSO3_TAdChrSelPlyPlateGC_FindFirstFreeCell, self, sp + CHRSEL_STK_FREE_ROW); /* FindFirstFreeCell: writes (row, col) at sp+8 / sp+12 */
    g_w32(ctx, self + CHRSEL_COLUMN, g_u32(ctx, sp + CHRSEL_STK_FREE_COL) - 1);
    {
        const u32 s2 = g_u32(ctx, SLOT), col = g_u32(ctx, self + CHRSEL_COLUMN);
        const u32 at = self + s2 * 0xC + col * 4;
        g_w32(ctx, at + CHRSEL_CELL_TABLE, g_u32(ctx, sp + CHRSEL_STK_FREE_ROW) - 1);
        ctx->gpr[3] = at;
    }
    if (create != 0) {
        const u32 g = guest_call(ctx, PSO3_Global_Get4170);   /* Global_Get4170 */
        if ((s32)oldSlot >= 0 && g != 0)
            guest_call(ctx, PSO3_LayoutElem_CreateAeWithText, g, oldSlot, col0, entry);   /* LayoutElem_CreateAeWithText */
    }
    ctx->gpr[24] = old24; ctx->gpr[25] = old25; ctx->gpr[26] = old26; ctx->gpr[27] = old27;
    ctx->gpr[28] = old28; ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x40);
}

/** 8019F998 PSO3_Table4_InsertValue (25 instructions). Leaf. Takes the value at -0x4D70(r13) (forced to 0 when it is
 * not in 0..3), and stores it into the first free (-1) slot of the 4-word table at 0x80466B48. When the table is full
 * the value overwrites the last slot. r3 = byte offset of the slot written, or the table address when it was full. */
void port_Table4_InsertValue(CPUState* ctx) {
    const u32 table = G_CHRSEL_TABLE4; /* lis -0x7fba; addi 0x6b48 */
    s32 value = g_s32(ctx, SMALL_DATA(CHRSEL_PLATE_SLOT));
    if (value < 0 || (u32)value >= 4) {
        value = 0;
        g_w32(ctx, SMALL_DATA(CHRSEL_PLATE_SLOT), 0);
    }
    u32 offset = 0;
    /* first free (-1) slot gets the value */
    for (int i = 0; i < 4; i++, offset += 4) {
        if (g_u32(ctx, table + offset) == 0xFFFFFFFFu) {
            g_w32(ctx, table + offset, g_u32(ctx, SMALL_DATA(CHRSEL_PLATE_SLOT)));
            ctx->gpr[3] = offset;
            return;
        }
    }
    /* table full: overwrite the last slot */
    g_w32(ctx, table + CHRSEL_TABLE4_LAST, g_u32(ctx, SMALL_DATA(CHRSEL_PLATE_SLOT)));
    ctx->gpr[3] = table;
}

/** 801D8220 PSO3_TObjLaboDesignBase_Dtor (33 instructions). Destructor: resets the vtable, releases the UI object at +0xBC, unregisters/frees buffers, runs the base dtor and frees the object if the delete flag (s16 r4) is positive. Returns self. */
void port_TObjLaboDesignBase_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjLaboDesignBase); /* lis -0x7fb9; addi -0x3860: vtable */
        const u32 ui = g_u32(ctx, self + LABODESIGN_UI_OBJ);
        if (ui) {
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, ui);
            g_w32(ctx, self + LABODESIGN_UI_OBJ, 0);
        }
        guest_call(ctx, PSO3_TObjFieldBase_Unregister, self);
        guest_call(ctx, PSO3_TObj_FreeBuffers9C, self);
        guest_call(ctx, PSO3_TObjFieldBase_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801E1F30 PSO3_TWaveEmitter_Dtor (22 instructions). Destructor: sets the vtable (0x8046D394), runs the base
 *  destructor 0x801E2114 (arg 0), frees the object when arg4 (as s16) > 0. Returns the object. */
void port_TWaveEmitter_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self != 0) {
        g_w32(ctx, self, WAVEEMITTER_VTABLE);                               /* lis -0x7fb9; addi -0x2c6c */
        guest_call(ctx, PSO3_TAnonVt0046d36c_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801E2114 PSO3_TAnonVt0046d36c_Dtor (18 instructions). Destructor: when self is nonnull stores the vtable 0x8046D36C
 * at +0, and frees self (PSO3_SysFree) when the delete flag (r4, signed 16 bit) is > 0. Returns self. */
void port_TAnonVt0046d36c_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (self != 0) {
        ctx->gpr[5] = 0x80470000u;                           /* lis r5, -0x7fb9 */
        ctx->gpr[0] = ANONVT_46D36C_VTABLE;                           /* addi r0, r5, -0x2c94 */
        g_w32(ctx, self, ANONVT_46D36C_VTABLE);
        if ((s16)flags > 0) guest_call(ctx, PSO3_SysFree_8002C634, self, flags);
    }
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801F5078 PSO3_TOwnerStateSync_Dtor (32 instructions). Destructor: when self is nonnull sets the vtable 0x8046E058 at
 * +0x18, clears +0xDB8, clears the back pointer *(+0xDCC) if it still points to self, runs PSO3_TObjPlayer_Dtor(self, 0)
 * and frees self (PSO3_Heap_Free) when the delete flag (r4, signed 16 bit) is > 0. Returns self. */
void port_TOwnerStateSync_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, G_STORY_CHAR_PLAYER_VTABLE);                /* lis -0x7fb9; addi -0x1fa8 */
        g_w32(ctx, self + OWNERSYNC_CLEARED, 0);
        const u32 link = g_u32(ctx, self + OWNERSYNC_BACKPTR);
        if (link != 0 && g_u32(ctx, link) == self) g_w32(ctx, link, 0);
        guest_call(ctx, PSO3_TObjPlayer_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801F6090 PSO3_TCFigureBoma_LoadModels (150 instructions). Lazily loads the shared Boma model (global at -0x48C0(r13)) and the per-index model, then the two Vec3Grid objects bound to them. Returns 1 when both models have bit 10 set, else 0. */
void port_TCFigureBoma_LoadModels(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    const u32 T30 = G_BOMA_MOTION_TABLE; /* lis -0x7fb9; addi -0x1c30 */
    const u32 T31 = G_BOMA_KEYTRACKS_A; /* lis -0x7fb3; addi 0x6628 */
    ctx->gpr[29] = self; ctx->gpr[30] = T30; ctx->gpr[31] = T31;
    u32 model = g_u32(ctx, SMALL_DATA(BOMA_G_SHARED_MODEL));
    if (!model) {
        guest_call(ctx, PSO3_Struct10_CopyWordsShorts, sp + 8, G_PTR_STR_BM_ENE_RE8_B_BEAST_BML /* lis -0x7fbd; addi 0x6b44 */);
        g_w32(ctx, sp + 8, G_STR_BM_ENE_RE8_B_BEAST_A_BML); /* lis -0x7fbf; addi 0x54d0 */
        const u32 obj = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x444);
        if (obj) model = guest_call(ctx, PSO3_TBinModel_LoadByName_8001C990, obj, 2, T30 + 0xCC, 0, 0, 0, T30 + 0x20C);
        else model = 0;
        g_w32(ctx, SMALL_DATA(BOMA_G_SHARED_MODEL), model);
    }
    if (g_u32(ctx, T31 + BOMA_TABLE_MODELS + g_u32(ctx, self + CFIGURE_MODEL_0) * 4) == 0) {
        const u32 obj = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x444);
        u32 loaded = obj;
        if (obj) {
            const u32 name = g_u32(ctx, T30 + BOMA_NAMES_MODEL_FILES + g_u32(ctx, self + CFIGURE_MODEL_0) * 4);
            loaded = guest_call(ctx, PSO3_TBinModel_LoadByName_8001C990, obj, 2, name, 0, 0, 0, 0);
        }
        g_w32(ctx, T31 + BOMA_TABLE_MODELS + g_u32(ctx, self + CFIGURE_MODEL_0) * 4, loaded);
    }
    u32 result = 0;
    if (guest_call(ctx, PSO3_Word0_TestBit10_8001B67C, g_u32(ctx, SMALL_DATA(BOMA_G_SHARED_MODEL))) != 0 &&
        guest_call(ctx, PSO3_Word0_TestBit10_8001B67C, g_u32(ctx, T31 + BOMA_TABLE_MODELS + g_u32(ctx, self + CFIGURE_MODEL_0) * 4)) != 0) {
        /* two grids: table +0x00 (slot 0xDC+0x34, args 10, 13) and table +0x18 (slot 0xDC+0x44, args 5, 8) */
        static const u32 gridTable[2] = { BOMA_TABLE_KEYTRACKS_A, BOMA_TABLE_KEYTRACKS_B };
        static const u32 slotOff[2] = { 0x34, 0x44 };
        static const u32 argA[2] = { 0x0A, 5 };
        static const u32 argB[2] = { 0x0D, 8 };
        for (int i = 0; i < 2; i++) {
            if (g_u32(ctx, T31 + gridTable[i] + g_u32(ctx, self + CFIGURE_MODEL_0) * 4) == 0) {
                const u32 obj = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x18);
                u32 grid = obj;
                if (obj) {
                    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - POOL_F32_7_0));
                    set_fpr(ctx, 2, g_f32(ctx, GUEST_R2 - POOL_F32_12_0));
                    set_fpr(ctx, 3, g_f32(ctx, GUEST_R2 - POOL_F32_1_0_4740));
                    grid = guest_call(ctx, PSO3_Vec3Grid_Alloc, obj, 2, obj);
                }
                const u32 idx4 = g_u32(ctx, self + CFIGURE_MODEL_0) * 4;
                const u32 slot = g_u32(ctx, T30 + BOMA_NAMES_MOTION_BASE + slotOff[i]) << 3;
                g_w32(ctx, T31 + gridTable[i] + idx4, grid);
                const u32 modelDst = g_u32(ctx, SMALL_DATA(BOMA_G_SHARED_MODEL));
                const u32 idx4b = g_u32(ctx, self + CFIGURE_MODEL_0) * 4;
                const u32 pivot = g_u32(ctx, g_u32(ctx, T31 + BOMA_TABLE_MODELS + idx4b) + BOMA_MODEL_BONES);
                const u32 entry = g_u32(ctx, modelDst + BOMA_SHARED_MOTIONS) + slot;
                guest_call(ctx, PSO3_SetGlobal97834_Call3e5bc, g_u32(ctx, T31 + gridTable[i] + idx4b), g_u32(ctx, pivot + BOMA_BONES_NODES),
                           g_u32(ctx, entry + 4), argA[i], argB[i]);
            }
        }
        result = 1;
    }
    ctx->gpr[3] = result;
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x30);
}

/** 80200E3C PSO3_TCFigureHumor_Dtor (70 instructions). Destructor of the figure humor object: sets its vtable
 *  (0x80470CBC), deletes the linked object at +0x9A4 (clearing the global -0x46D0(r13) if it points to it), clears the global
 *  -0x46CC(r13) if it is this object, releases the shared TBinModel (-0x3B28(r13)) when +0x540/+0x544 are set, frees the
 *  buffer at +0x554, runs the creature base destructor and frees the object when arg4 (s16) > 0. Returns the object. */
void port_TCFigureHumor_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    ctx->gpr[30] = flags;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TCFigureHumor);                        /* lis -0x7fb9; addi 0xcbc */
        u32 linked = g_u32(ctx, self + HUMOR_LINKED_OBJ);
        if (linked != 0) {
            if (g_u32(ctx, SMALL_DATA(HUMOR_G_LINKED_PLAYER)) == linked) g_w32(ctx, SMALL_DATA(HUMOR_G_LINKED_PLAYER), 0);
            linked = g_u32(ctx, self + HUMOR_LINKED_OBJ);
            g_w32(ctx, linked + OWNERSYNC_BACKPTR, 0);
            linked = g_u32(ctx, self + HUMOR_LINKED_OBJ);
            if (linked != 0) {
                const u32 method = g_u32(ctx, g_u32(ctx, linked + OBJ_VTABLE) + 8);   /* virtual deleting destructor */
                ctx->gpr[12] = method;
                ctx->ctr = method;
                guest_call(ctx, method, linked, 1);
            }
            g_w32(ctx, self + HUMOR_LINKED_OBJ, 0);
        }
        if (g_u32(ctx, SMALL_DATA(HUMOR_G_SELF)) == self) g_w32(ctx, SMALL_DATA(HUMOR_G_SELF), 0);
        if (g_s32(ctx, self + CFIGURE_MODEL_0) != 0 || g_s32(ctx, self + CFIGURE_MODEL_1) != 0) {
            if (g_u32(ctx, SMALL_DATA(HUMOR_G_TBINMODEL)) != 0) {
                guest_call(ctx, PSO3_InitTable_RunReverse_Thunk);
                guest_call(ctx, PSO3_TBinModel_Release, g_u32(ctx, SMALL_DATA(HUMOR_G_TBINMODEL)), 1);
                g_w32(ctx, SMALL_DATA(HUMOR_G_TBINMODEL), 0);
            }
            g_w32(ctx, self + CFIGURE_MODEL_0, 0);
            g_w32(ctx, self + CFIGURE_MODEL_1, 0);
        }
        guest_call(ctx, PSO3_SysFree_Thunk10, self + CFIGURE_BUF554, 0xFFFFFFFFu);
        guest_call(ctx, PSO3_TCFigureCreatureBase_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80202564 FUN_80202564 (15 instructions). Clears two globals (-0x4678/-0x4674 off r13) and two 4-word tables at 0x804D6A48 and 0x804D6A58. */
void port_h126_80202564(CPUState* ctx) {
    g_w32(ctx, G_GLOBAL_MOJA_MODEL, 0);
    g_w32(ctx, G_GLOBAL_MOJA_4674, 0);
    for (u32 i = 0; i < 4; i++) {
        g_w32(ctx, G_MOJA_MODEL_TABLE + i * 4, 0); /* lis -0x7fb3; addi 0x6a48 */
        g_w32(ctx, G_MOJA_CLEAR_TABLE + i * 4, 0); /* lis -0x7fb3; addi 0x6a58 */
    }
    ctx->gpr[0] = 4;
    ctx->gpr[3] = 16;
    ctx->gpr[4] = G_MOJA_CLEAR_TABLE;
    ctx->gpr[5] = G_MOJA_MODEL_TABLE;
    ctx->gpr[6] = 0;
}

/** 80209494 FUN_80209494 (15 instructions). Leaf: clears two words in small data (r13-0x4558, r13-0x4554) and two
 *  4-word tables at 0x804D6BD8 and 0x804D6BE8. */
void port_h126_80209494(CPUState* ctx) {
    const u32 t1 = 0x804D0000u + 0x6BD8u;      /* lis -0x7fb3; addi 0x6bd8 */
    const u32 t2 = 0x804D0000u + 0x6BE8u;      /* lis -0x7fb3; addi 0x6be8 */
    g_w32(ctx, G_SD_WOLF_FIGDATA, 0);
    g_w32(ctx, G_WOLF_INSTANCE_COUNT, 0);
    for (u32 i = 0; i < 16; i += 4) {
        g_w32(ctx, t1 + i, 0);
        g_w32(ctx, t2 + i, 0);
    }
    ctx->gpr[3] = 16;
    ctx->gpr[4] = t2;
    ctx->gpr[5] = t1;
    ctx->gpr[6] = 0;
    ctx->gpr[0] = 4;
    ctx->ctr = 0;
}

/** 80210AD4 PSO3_TCFigureCreatureBase_Dtor (73 instructions). Destructor of the creature base: sets its vtable
 *  (0x804744D0), deletes the objects at +0x12C and +0x114 through their virtual destructor (slot +8), clears the global
 *  -0x4518(r13) if it is this object, unregisters it, releases particles and shared buffers, clears the owner's +0x140
 *  back-pointer (owner at +0x198), frees/destroys the sub-objects at +0x504, +0x4F8, +0x434, +0x1AC, runs
 *  PSO3_TCFigureMotion_Dtor and frees the object when arg4 (s16) > 0. Returns the object. */
void port_TCFigureCreatureBase_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, CREATURE_BASE_VTABLE);                        /* lis -0x7fb9; addi 0x44d0 */
        u32 child = g_u32(ctx, self + CREATURE_OBJ_A);
        if (child != 0) {
            const u32 method = g_u32(ctx, g_u32(ctx, child + OBJ_VTABLE) + 8);
            ctx->gpr[12] = method;
            ctx->ctr = method;
            guest_call(ctx, method, child, 1);
        }
        if (g_u32(ctx, SMALL_DATA(CREATURE_G_CURRENT)) == self) g_w32(ctx, SMALL_DATA(CREATURE_G_CURRENT), 0);
        guest_call(ctx, PSO3_TObjFieldBase_Unregister, self);
        guest_call(ctx, PSO3_Object_Clear9cA4, self);
        guest_call(ctx, PSO3_TCFigureCreatureBase_StopParticleSlot, self, 0xFFFFFFFFu);
        guest_call(ctx, PSO3_TCFigureCreatureBase_SharedBuffers_Release, self);
        child = g_u32(ctx, self + CREATURE_OBJ_B);
        if (child != 0) {
            const u32 method = g_u32(ctx, g_u32(ctx, child) + 8);
            ctx->gpr[12] = method;
            ctx->ctr = method;
            guest_call(ctx, method, child, 1);
        }
        const u32 owner = g_u32(ctx, self + CREATURE_OWNER);
        ctx->gpr[3] = owner;
        if (g_u32(ctx, owner + CREATURE_OWNER_LINK) == self) g_w32(ctx, owner + CREATURE_OWNER_LINK, 0);
        guest_call(ctx, PSO3_SysFree_Thunk6, self + CREATURE_SUB_504, 0xFFFFFFFFu);
        guest_call(ctx, PSO3_TObjPlayer_Sub_DtorWrap, self + CREATURE_SUB_4F8, 0xFFFFFFFFu);
        guest_call(ctx, PSO3_Nj_SetupConstantMaterialAndFree, self + CREATURE_SUB_434, 0xFFFFFFFFu);
        guest_call(ctx, PSO3_TCFigureCreatureBase_Sub_DtorFree, self + CREATURE_SUB_1AC, 0xFFFFFFFFu);
        guest_call(ctx, PSO3_TCFigureMotion_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80210F50 PSO3_TCFigureCreatureBase_SharedBuffers_Release (41 instructions). Drops one reference of the shared figure
 * buffers (counter -0x4524(r13)); when the count was 1 it frees the three SysFree buffers (-0x453C, -0x4538, -0x4534)
 * and the two operator-new blocks (-0x4528, -0x4520), zeroes those pointers and sets the s16 at -0x6DE8 to -1. Then, if
 * the owner pointer -0x452C(r13) is this object, clears it (and -0x4530) and sets -0x6DE8 to -1. r3 = 0 when anything
 * was cleared, else self. */
void port_TCFigureCreatureBase_SharedBuffers_Release(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const s32 count = g_s32(ctx, SMALL_DATA(CREATURE_G_SHARED_REFS));
    g_w32(ctx, SMALL_DATA(CREATURE_G_SHARED_REFS), (u32)count - 1);
    /* last reference: free all shared buffers and reset the pointers */
    if (count == 1) {
        guest_call(ctx, PSO3_SysFree_8002C634, g_u32(ctx, G_GAME_OVERLAY_VIEW_MTX));
        guest_call(ctx, PSO3_SysFree_8002C634, g_u32(ctx, G_GAME_OVERLAY_TRAIL_MTX));
        guest_call(ctx, PSO3_SysFree_8002C634, g_u32(ctx, SMALL_DATA(CREATURE_G_SHARED_BUF3)));
        guest_call(ctx, PSO3_OperatorDelete_800A546C, g_u32(ctx, G_FIGURE_SKIN_OVERLAY_AT));
        guest_call(ctx, PSO3_OperatorDelete_800A546C, g_u32(ctx, SMALL_DATA(CREATURE_G_SHARED_NEW2)));
        ctx->gpr[3] = 0;
        g_w32(ctx, SMALL_DATA(CREATURE_G_SHARED_BUF3), 0);
        g_w32(ctx, G_GAME_OVERLAY_TRAIL_MTX, 0);
        g_w32(ctx, G_GAME_OVERLAY_VIEW_MTX, 0);
        g_w32(ctx, G_FIGURE_SKIN_OVERLAY_AT, 0);
        g_w32(ctx, SMALL_DATA(CREATURE_G_SHARED_NEW2), 0);
        g_w16(ctx, G_GAME_OVERLAY_SLOT, 0xFFFF);
    }
    /* this figure owns the overlay: release it */
    if (g_u32(ctx, G_GAME_OVERLAY_FIG) == self) {
        ctx->gpr[3] = 0;
        g_w32(ctx, G_GAME_OVERLAY_FIG, 0);
        g_w16(ctx, G_GAME_OVERLAY_SLOT, 0xFFFF);
        g_w32(ctx, G_GAME_OVERLAY_SCALED, 0);
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8022DC58 PSO3_ByteSwap16At2And16Alt39 (13 instructions). Byte-swaps the u16 at self+2, then four u16 at self+8. */
void port_ByteSwap16At2And16Alt39(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16AtPlus2, self);
    guest_call(ctx, PSO3_ByteSwap16InPlace_Thunk19, self + BSWAP_ALT39_ARRAY);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8022DFA8 PSO3_ByteSwap16And32_Alt15 (13 instructions). Byte-swaps the record: base part via 0x8009325C, then the
 *  16-bit value at +0xC via 0x8022F3FC. Returns the last callee's r3. */
void port_ByteSwap16And32_Alt15(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16And32_Alt10, self);
    guest_call(ctx, PSO3_ByteSwap16InPlace_Thunk23, self + BSWAP_ALT15_PAIR);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8022EA84 PSO3_ByteSwap16At2And16Alt17 (15 instructions). Byte-swaps the 16-bit value at +2 (0x8000FEBC) and the
 *  16-bit values at +0x10 and +0x12 (0x800FC900). Returns the last callee's r3. */
void port_ByteSwap16At2And16Alt17(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16AtPlus2, self);
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + BSWAP_ALT17_A);
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + BSWAP_ALT17_B);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8022F37C PSO3_ByteSwap16InPlace_Thunk19 (17 instructions). Byte-swaps the four consecutive u16 at self..self+6. */
void port_ByteSwap16InPlace_Thunk19(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16InPlace, self);
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + 2);
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + 4);
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + 6);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8022F3FC PSO3_ByteSwap16InPlace_Thunk23 (13 instructions). Byte-swaps the two u16 at self and self+2. Returns self+2. */
void port_ByteSwap16InPlace_Thunk23(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16InPlace, self);
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + 2);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80240224 PSO3_Battle_AdvanceTurnAndBroadcast (24 instructions). Sets turn state (byte +0x38 = 3, words +0x28/+0x2C = 1), advances the player turn, broadcasts rules, publishes all players and sends demo command 05. */
void port_Battle_AdvanceTurnAndBroadcast(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    g_w8(ctx, self + BATTLE_TURN_STATE, 3);
    g_w32(ctx, self + BATTLE_FLAG_A, 1);
    g_w32(ctx, self + BATTLE_FLAG_B, 1);
    /* advance the turn, then broadcast rules, publish all players and send demo command 05 */
    guest_call(ctx, PSO3_Battle_AdvancePlayerTurnAndPublish, self);
    guest_call(ctx, PSO3_TCardServer_BroadcastRulesIfChanged_80241D94, self, 0);
    guest_call(ctx, PSO3_Battle_PublishAllPlayers, self, 0);
    guest_call(ctx, PSO3_Battle_SendDemoCmd05, self);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8026E570 PSO3_AiObj_CreateWithRandomVec (112 instructions). Creates an AI object at a position: picks a record of the
 * 0x1C-byte table at 0x8041C954 by a random number (kind r6 == 0x29E uses the record at 0x8047E1D0 instead),
 * looks up a height with PSO3_csnVector, builds a 0xCC-byte parameter block on the stack and constructs the object
 * (PSO3_Heap_Alloc + PSO3_AiObjVec_Ctor(mem, r3, r4, block)), then calls PSO3_AiObj_SetVecB8 on it.
 * Args: r3, r4 passed to the ctor, r5 = position vector (3 floats), f1 = a float stored into the block, r6 = kind.
 * Returns the object (0 if the allocation failed). */
void port_AiObj_CreateWithRandomVec(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3], arg4 = ctx->gpr[4], posVec = ctx->gpr[5], kind = ctx->gpr[6];
    const u32 old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const f64 save30_ps0 = ctx->fpr[30], save30_ps1 = ctx->ps1[30];
    const f64 save31_ps0 = ctx->fpr[31], save31_ps1 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x90);
    port_save_fpr(ctx, sp + AIOBJ_STK_SAVE_F31, 31);
    port_save_fpr(ctx, sp + AIOBJ_STK_SAVE_F30, 30);
    ctx->fpr[30] = ctx->fpr[1];                                /* fmr f30, f1 */
    ctx->gpr[29] = arg3;
    ctx->gpr[30] = arg4;
    ctx->gpr[31] = posVec;
    ctx->gpr[28] = kind;

    /* random number -> int-to-float through the magic double 0x43300000_xxxxxxxx - bias */
    const u32 rnd = guest_call(ctx, SDK_rand);
    g_w32(ctx, sp + 0x54, rnd ^ 0x80000000u);
    g_w32(ctx, sp + 0x50, 0x43300000u);
    const double bias = read_f64(ctx, 0x80420000u - 0x34C0u);     /* lis -0x7fbe; lfd -0x34c0 */
    set_fpr(ctx, 2, bias);
    const s32 kindS16 = (s16)kind;
    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - POOL_F32_1_32768));
    set_fpr(ctx, 0, read_f64(ctx, sp + 0x50));
    set_fpr(ctx, 2, (float)(ctx->fpr[0] - ctx->fpr[2]));         /* fsubs */
    set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - POOL_F32_3_0));
    set_fpr(ctx, 1, (float)(ctx->fpr[1] * ctx->fpr[2]));         /* fmuls f1, f1, f2 */
    set_fpr(ctx, 0, (float)(ctx->fpr[0] * ctx->fpr[1]));         /* fmuls f0, f0, f1 */
    u64 conv;
    union { f64 d; u64 u; } bits;
    bits.d = ctx->fpr[0];
    if (ppc_fctiw(ctx, ctx->fpr[0], true, &conv)) {           /* fctiwz f0, f0 */
        bits.u = conv;
        ctx->fpr[0] = bits.d;
    }
    g_w32(ctx, sp + 0x58, (u32)(bits.u >> 32));
    g_w32(ctx, sp + 0x5C, (u32)bits.u);
    const u32 index = g_u32(ctx, sp + 0x5C);
    u32 rec = AIOBJ_REC_TABLE + index * AIOBJ_REC_STRIDE;                      /* lis -0x7fbe; addi -0x36ac */
    ctx->gpr[28] = rec;
    if (kindS16 == AIOBJ_KIND_SPECIAL) {
        rec = AIOBJ_REC_SPECIAL;                                     /* lis -0x7fb8; addi -0x1e30 */
        ctx->gpr[28] = rec;
    }

    /* step 2: look up the ground height below the position (f31, 0 when nothing is found) */
    set_fpr(ctx, 31, g_f32(ctx, GUEST_R2 - POOL_F32_0_0_3D18));
    u32 r3 = guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + AIOBJ_STK_VEC_A, posVec);
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + AIOBJ_STK_VEC_B, r3);
    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - POOL_F32_50_0));
    set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - POOL_F32_M50_0));
    write_f32(ctx, sp + AIOBJ_STK_VEC_B + VEC_Y, ctx->fpr[1]);
    write_f32(ctx, sp + AIOBJ_STK_VEC_A + VEC_Y, ctx->fpr[0]);
    r3 = guest_call(ctx, PSO3_csnVector, sp + AIOBJ_STK_VEC_B, sp + AIOBJ_STK_VEC_A, 0xFFFFFFFFu);
    if (r3 != 0) {
        const u32 inner = g_u32(ctx, r3 + 4);
        set_fpr(ctx, 31, g_f32(ctx, inner + 4));
    }

    /* copy 12 words of defaults from 0x8041CAB0 to the block at sp + AIOBJ_STK_BLOCK */
    for (u32 i = 0; i < 12; i++)
        g_w32(ctx, sp + AIOBJ_STK_BLOCK + 4 * i, g_u32(ctx, AIOBJ_BLOCK_DEFAULTS + 4 * i));   /* lis -0x7fbe; addi -0x3550 */

    set_fpr(ctx, 0, g_f32(ctx, rec + 4));
    set_fpr(ctx, 2, g_f32(ctx, posVec + 0));
    write_f32(ctx, sp + AIOBJ_STK_BLOCK, ctx->fpr[0]);
    set_fpr(ctx, 1, g_f32(ctx, posVec + 8));
    set_fpr(ctx, 0, g_f32(ctx, rec + 0xC));
    write_f32(ctx, sp + AIOBJ_STK_BLOCK + AIOBJ_BLK_REC_C, ctx->fpr[0]);
    write_f32(ctx, sp + AIOBJ_STK_BLOCK + AIOBJ_BLK_POS_X, ctx->fpr[2]);
    set_fpr(ctx, 0, g_f32(ctx, rec + 0));
    set_fpr(ctx, 0, (float)(ctx->fpr[0] + ctx->fpr[31]));        /* fadds f0, f0, f31 */
    write_f32(ctx, sp + AIOBJ_STK_BLOCK + AIOBJ_BLK_POS_Z, ctx->fpr[1]);
    write_f32(ctx, sp + AIOBJ_STK_BLOCK + AIOBJ_BLK_ARG_F, ctx->fpr[30]);
    write_f32(ctx, sp + AIOBJ_STK_BLOCK + AIOBJ_BLK_POS_Y, ctx->fpr[0]);
    set_fpr(ctx, 0, g_f32(ctx, rec + 0x10));
    write_f32(ctx, sp + AIOBJ_STK_BLOCK + AIOBJ_BLK_REC_10, ctx->fpr[0]);
    write_f32(ctx, sp + AIOBJ_STK_BLOCK + AIOBJ_BLK_POS2_X, ctx->fpr[2]);
    set_fpr(ctx, 0, g_f32(ctx, rec + 0x18));
    set_fpr(ctx, 0, (float)(ctx->fpr[0] + ctx->fpr[31]));
    write_f32(ctx, sp + AIOBJ_STK_BLOCK + AIOBJ_BLK_POS2_Z, ctx->fpr[1]);
    write_f32(ctx, sp + AIOBJ_STK_BLOCK + AIOBJ_BLK_POS2_Y, ctx->fpr[0]);

    /* step 4: allocate and construct the object, then set its vector */
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0xCC);
    ctx->gpr[31] = obj;
    if (obj != 0) {
        obj = guest_call(ctx, PSO3_AiObjVec_Ctor, obj, arg3, arg4, sp + AIOBJ_STK_BLOCK);
        ctx->gpr[31] = obj;
    }
    set_fpr(ctx, 1, g_f32(ctx, rec + 0x10));
    set_fpr(ctx, 2, g_f32(ctx, rec + 0x14));
    set_fpr(ctx, 3, g_f32(ctx, rec + 8));
    guest_call(ctx, PSO3_AiObj_SetVecB8, obj);
    ctx->gpr[3] = obj;

    ctx->fpr[31] = save31_ps0;
    ctx->ps1[31] = (f64)(f32)save31_ps1;
    ctx->fpr[30] = save30_ps0;
    ctx->ps1[30] = (f64)(f32)save30_ps1;
    ctx->gpr[28] = old28;
    ctx->gpr[29] = old29;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x90);
}

/** 8028F804 PSO3_State_CompareCurrent (20 instructions). Returns 1 if the current object (global -0x41A8(r13)) exists and its value (0x8028F854) equals arg, else 0. */
void port_State_CompareCurrent(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = arg;
    u32 equal = 0;
    const u32 cur = g_u32(ctx, SMALL_DATA(STATE_G_CURRENT));
    ctx->gpr[0] = cur;
    if (cur) {
        if (arg == guest_call(ctx, PSO3_Object_Get1c, cur)) equal = 1;
    }
    ctx->gpr[31] = equal;
    ctx->gpr[3] = equal & 0xFF;
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80294814 PSO3_Buffer_FreeAndAlloc (37 instructions). Frees the object's buffer (+0x8C), then allocates a new one of
 *  arg4 + ScaleByArgs(arg5, arg6) bytes, initialises the pointer table at +0xA4 (start of the buffer) and the 5-word
 *  struct at +0x90 (buffer + scaled size, arg4). Returns the last callee's r3. */
void port_Buffer_FreeAndAlloc(CPUState* ctx) {
    const u32 self = ctx->gpr[3], size = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6];
    const u32 old27 = ctx->gpr[27], old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[27] = self; ctx->gpr[28] = size; ctx->gpr[29] = arg5; ctx->gpr[30] = arg6;
    const u32 old_buf = g_u32(ctx, self + MSGTEXT_BUFFER);
    if (old_buf != 0) {
        guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, old_buf);
        g_w32(ctx, self + MSGTEXT_BUFFER, 0);
    }
    /* step 2: allocate the new buffer (size + scaled size) and set up its tables */
    const u32 scaled = guest_call(ctx, PSO3_Math_ScaleByArgs, arg5, arg6);
    ctx->gpr[31] = scaled;
    const u32 buf = guest_call(ctx, PSO3_SysAlloc2_8002C6BC, size + scaled);
    g_w32(ctx, self + MSGTEXT_BUFFER, buf);
    const u32 base = g_u32(ctx, self + MSGTEXT_BUFFER);
    ctx->gpr[30] = base;
    guest_call(ctx, PSO3_Table3_InitPointers, self + MSGTEXT_SUB_B, base, arg5, arg6);
    ctx->gpr[30] = base + scaled;
    guest_call(ctx, PSO3_Struct_Init5WordsA, self + MSGTEXT_SUB_A, base + scaled, size);
    ctx->gpr[27] = old27; ctx->gpr[28] = old28; ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 80294918 PSO3_Buffer_FreeAndAlloc_Thunk (8 instructions). Thunk: calls PSO3_Buffer_FreeAndAlloc (0x80294814) with the
 * same arguments and returns its result. */
void port_Buffer_FreeAndAlloc_Thunk(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5], a6 = ctx->gpr[6];
    const u32 a7 = ctx->gpr[7], a8 = ctx->gpr[8], a9 = ctx->gpr[9], a10 = ctx->gpr[10];
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Buffer_FreeAndAlloc, a3, a4, a5, a6, a7, a8, a9, a10);
    port_frame_leave(ctx, 0x10);
}

/** 80294A5C PSO3_Object_CtorThunk21 (28 instructions). Constructor: runs PSO3_TObject_Ctor, sets the vtable
 *  (0x8047F200), zeroes fields +0x8C, +0x24, +0x28, +0x2C, +0x30, +0x64, +0x58, +0x88, then runs
 *  PSO3_Object_SetFlagAndClear and PSO3_TMessageText_GetLinePtrViaThunk3. Returns the object. */
void port_Object_CtorThunk21(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self);
    const u32 vtable = BUFFEROBJ_VTABLE;                                  /* lis -0x7fb8; addi -0xe00 */
    g_w32(ctx, self + OBJ_VTABLE, vtable);
    g_w32(ctx, self + MSGTEXT_BUFFER, 0);
    g_w32(ctx, self + MSG_POS_X, 0);
    g_w32(ctx, self + MSG_POS_Y, 0);
    g_w32(ctx, self + MSG_WIDTH, 0);
    g_w32(ctx, self + MSG_HEIGHT, 0);
    g_w32(ctx, self + MSG_PAD_INDEX, 0);
    g_w32(ctx, self + MSG_FLAGS, 0);
    g_w32(ctx, self + MSG_ARROW, 0);
    ctx->gpr[0] = 0;
    guest_call(ctx, PSO3_Object_SetFlagAndClear, self, vtable);                      /* PSO3_Object_SetFlagAndClear (r4 = the vtable value left in r4) */
    guest_call(ctx, PSO3_TMessageText_GetLinePtrViaThunk3, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80294D54 PSO3_Table3_InitPointers (30 instructions). Sets up a record array: [0]=count, [4]=stride, [8]=pointer table, [0xC]=second table; fills pointer table with consecutive stride-sized blocks (first byte zeroed) and clears the second table. Args: r3 object, r4 pointer-table base, r5 stride, r6 count. */
void port_Table3_InitPointers(CPUState* ctx) {
    const u32 obj = ctx->gpr[3], base = ctx->gpr[4], stride = ctx->gpr[5], count = ctx->gpr[6];
    g_w32(ctx, obj, count);
    g_w32(ctx, obj + TABLE3_STRIDE, stride);
    g_w32(ctx, obj + TABLE3_PTRS, base);
    u32 block = base + (g_u32(ctx, obj) << 2);
    g_w32(ctx, obj + TABLE3_SECOND, block);
    block += g_u32(ctx, obj) << 2;
    u32 off = 0;
    for (s32 i = 0; i < g_s32(ctx, obj); i++) {
        g_w32(ctx, g_u32(ctx, obj + TABLE3_PTRS) + off, block);
        g_w8(ctx, g_u32(ctx, g_u32(ctx, obj + TABLE3_PTRS) + off), 0);
        g_w32(ctx, g_u32(ctx, obj + TABLE3_SECOND) + off, 0);
        off += 4;
        block += g_u32(ctx, obj + TABLE3_STRIDE);
    }
    ctx->gpr[5] = 0; ctx->gpr[6] = off; ctx->gpr[7] = 0;
}

/** 802A1058 PSO3_Rating_Update (45 instructions). Adds delta (arg4) to the rating at self+0x1FD0 (card battle) or
 * self+0x1FCC (otherwise) and clamps it to 0..0x1863B. */
void port_Rating_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3], delta = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = delta;
    const u32 battle = guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C);
    const u32 field = self + (battle ? RATING_FIELD_BATTLE : RATING_FIELD);
    g_w32(ctx, field, g_u32(ctx, field) + delta);
    s32 v = g_s32(ctx, field);
    s32 out;
    if (v < 0) out = 0;                                              /* r3 keeps the callee's result */
    else {
        ctx->gpr[3] = 0x20000;                                       /* lis r3, 2 */
        out = v > RATING_MAX ? RATING_MAX : v;                             /* addi -0x79c5 */
    }
    g_w32(ctx, field, (u32)out);
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802ADB34 PSO3_TAdEnter_SetFlag4FC_Thunk (14 instructions). Calls PSO3_TAdEnter_SetFlag4FC (0x801A56F4) on the object
 * at self+0x5C, then sets self+0x20 = 3. Returns the callee's result. */
void port_TAdEnter_SetFlag4FC_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TAdEnter_SetFlag4FC, g_u32(ctx, self + TADENTER_OBJ));
    g_w32(ctx, self + TADENTER_STATE, 3);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802B152C PSO3_LayoutElem_CreateAeWithText (101 instructions). Validates (kind a 0..1, b 0..3, a*4+b < 7, owner mode
 * self+0x34 is 1 or 2), replaces the AE layer object in slot idx (table 0x804F26E8), sets its kind-4 layout element,
 * records the selection in the table at 0x804F26C8 and the globals -0x416C..-0x4160(r13), and formats the title text
 * with sprintf for idx 0..2. Returns the last r3 as the original leaves it. */
void port_LayoutElem_CreateAeWithText(CPUState* ctx) {
    const u32 self = ctx->gpr[3], idx = ctx->gpr[4], a = ctx->gpr[5], b = ctx->gpr[6];
    u32 saved[10];
    for (int i = 0; i < 10; i++) saved[i] = ctx->gpr[22 + i];
    port_frame_enter(ctx, 0x30);
    const u32 base = LAYOUT_SEL_TABLE;                                    /* lis -0x7fb1; addi 0x26c8 */
    ctx->gpr[25] = self; ctx->gpr[26] = idx; ctx->gpr[27] = a; ctx->gpr[28] = b; ctx->gpr[31] = base;
    /* validate the selection (a 0..1, b 0..3, a*4+b < 7) and the owner mode */
    if ((s32)a < 0 || (s32)a >= 2 || (s32)b < 0 || (s32)b >= 4) goto done;
    const u32 a4 = a << 2;
    const u32 sel = b + a4;                                          /* r29 */
    ctx->gpr[30] = a4; ctx->gpr[29] = sel;
    if ((s32)sel < 0 || (s32)sel >= 7) goto done;
    const u32 mode = g_u32(ctx, self + LAYOUT_OWNER_MODE);
    if (mode != 1 && mode != 2) goto done;
    const u32 off = idx << 2;                                        /* r23 */
    const u32 slot = base + LAYOUT_SEL_LAYERS;                                    /* r24: layer object table */
    const u32 isMode2 = (mode == 2);                                 /* r22 (subfic/addic/subfe) */
    ctx->gpr[23] = off; ctx->gpr[24] = slot; ctx->gpr[22] = isMode2;
    u32 obj = g_u32(ctx, slot + off);
    ctx->gpr[3] = obj;
    if (obj != 0) {
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, obj);
        g_w32(ctx, slot + off, 0);
    }
    obj = guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + LAYOUT_AE_PARENT), g_u32(ctx, LAYOUT_AE_ID_TABLE /* lis -0x7fbe; addi -0x8f8 */ + off), 0x10);
    g_w32(ctx, slot + off, obj);
    obj = g_u32(ctx, slot + off);
    ctx->gpr[3] = obj;
    if (obj == 0) goto done;
    guest_call(ctx, PSO3_CardObjFlags_Set80, obj + AELAYER_EMBEDDED);
    u32 layer = g_u32(ctx, slot + off);
    if (layer) layer += AELAYER_EMBEDDED;
    const u32 kind = g_u32(ctx, LAYOUT_KIND_TABLE /* lis -0x7fbe; addi -0x9f0 */ + (isMode2 << 5) + (b << 3) + a4);
    guest_call(ctx, PSO3_LayoutElem_SetKind4, g_u32(ctx, self + LAYOUT_ELEM_PARENT) + AELAYER_EMBEDDED, kind, layer, 0);
    const u32 rec = base + (idx << 3);
    g_w32(ctx, rec, 0);
    g_w32(ctx, rec + 4, sel);
    ctx->gpr[3] = rec;
    if ((s32)idx >= 0 && (s32)idx < 3) {
        const u32 fmt = guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0x26, 9);
        ctx->cr &= ~0x02000000u;                                     /* crclr 6 */
        guest_call(ctx, SDK_sprintf, base + LAYOUT_TITLE_BUF, fmt, idx + 2);
    }
    {
        const u32 next = idx + 1;
        g_w32(ctx, SMALL_DATA(LAYOUT_G_A), a);
        g_w32(ctx, SMALL_DATA(LAYOUT_G_B), b);
        g_w32(ctx, SMALL_DATA(LAYOUT_G_IDX), idx);
        g_w32(ctx, SMALL_DATA(LAYOUT_G_NEXT), next);
        if ((s32)next >= 4) g_w32(ctx, SMALL_DATA(LAYOUT_G_NEXT), 3);
    }
done:
    for (int i = 0; i < 10; i++) ctx->gpr[22 + i] = saved[i];
    port_frame_leave(ctx, 0x30);
}

/** 802BB348 PSO3_Buffer_ReallocCopy (30 instructions). If the global buffer owner (-0x4120(r13)) exists: frees its
 *  buffer at +0x1C, allocates arg4 bytes (PSO3_SysAlloc2), copies arg3 (arg4 bytes) into it and sets the owner's +0x54
 *  to 1. Returns the owner (or arg3 unchanged when there is none). */
void port_Buffer_ReallocCopy(CPUState* ctx) {
    const u32 src = ctx->gpr[3], size = ctx->gpr[4];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[29] = src;
    ctx->gpr[30] = size;
    const u32 owner = g_u32(ctx, SMALL_DATA(REALLOC_G_OWNER));
    ctx->gpr[31] = owner;
    if (owner != 0) {
        const u32 old_buf = g_u32(ctx, owner + REALLOC_OWNER_BUF);
        if (old_buf != 0) {
            guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, old_buf);
            g_w32(ctx, owner + REALLOC_OWNER_BUF, 0);
        }
        const u32 buf = guest_call(ctx, PSO3_SysAlloc2_8002C6BC, size);
        g_w32(ctx, owner + REALLOC_OWNER_BUF, buf);
        guest_call(ctx, SDK_memmove, g_u32(ctx, owner + REALLOC_OWNER_BUF), src, size);
        const u32 owner2 = g_u32(ctx, SMALL_DATA(REALLOC_G_OWNER));
        g_w32(ctx, owner2 + REALLOC_OWNER_DIRTY, 1);
        ctx->gpr[3] = owner2;
    } else {
        ctx->gpr[3] = src;
    }
    ctx->gpr[29] = old29;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 802BC9EC PSO3_ByteSwap16At2_Thunk51 (8 instructions). Tail wrapper: byte-swaps the u16 at self+2 (0x8000FEBC). */
void port_ByteSwap16At2_Thunk51(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_ByteSwap16AtPlus2, self);
    port_frame_leave(ctx, 0x10);
}

/** 802D12D0 PSO3_TPositionalSE_Dtor (22 instructions). Destructor: when self is nonnull sets the vtable 0x80481458 at
 * +0x18, runs PSO3_TObject_Dtor(self, 0) and frees self (PSO3_Heap_Free) when the delete flag (r4, signed 16 bit) is
 * > 0. Returns self. */
void port_TPositionalSE_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, POSITIONALSE_VTABLE);                /* lis -0x7fb8; addi 0x1458 */
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}
