/* Hot-function batch138 (2026-11-28 recordings audit): next 50 functions of the list (earlier-audit leftovers first, by calls) (pso_ep3_ports_batch138.md). */
#include "port.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* helper from draft 3 */
/** Magic-double helper of the int-to-float idiom: the double whose bit pattern is 0x43300000:lo. */
static double h138_g3_magic(u32 lo) {
    union { u64 u; double d; } x = { ((u64)0x43300000u << 32) | lo };
    return x.d;
}

/** A callee-saved FPR restored the way `psq_l` + `lfd` leave it: ps0 = the saved double, ps1 = the saved
 *  paired-single lane as a single (a denormal reads back as 0). */
static void h138_g3_restore_fpr(CPUState* ctx, unsigned r, double saved_ps0, double saved_ps1) {
    union { float f; u32 u; } s = { (float)saved_ps1 };
    if ((s.u & 0x7F800000u) == 0 && (s.u & 0x007FFFFFu) != 0) s.u = 0;
    ctx->fpr[r] = saved_ps0;
    ctx->ps1[r] = (double)s.f;
}

/* Field offsets of the objects handled in this file (names by meaning; read off the functions below). */
enum {
    OBJ_VTABLE = 0x18,            /* every TObject: -> vtable (virtual destructor at vtable+8) */
    OBJ_SUB = 0x1C,               /* embedded sub-object (animation/flags part) of the layer objects */
    /* TCardMapDataDL: downloadable map file loader */
    CARDMAPDL_BUFFER = 0xF24,     /* -> 0x6000-byte download buffer */
    CARDMAPDL_STATE_F28 = 0xF28, CARDMAPDL_STATE_F30 = 0xF30, CARDMAPDL_STATE_F34 = 0xF34,
    CARDMAPDL_STATE_F40 = 0xF40, CARDMAPDL_STATE_F44 = 0xF44,
    CARDMAPDL_STATE_1C = 0x1C,
    CARDMAPDL_PAIR = 0xF48,       /* u32[2] */
    CARDMAPDL_STATE_F50 = 0xF50, CARDMAPDL_STATE_F54 = 0xF54, CARDMAPDL_STATE_F58 = 0xF58, CARDMAPDL_STATE_F5C = 0xF5C,
    /* card-pack screen / effect-loading object (CardPack_PlayWeightedPick, TCCAeEffLoading_CreateLayers) */
    PACK_PARTICLE_CTRL = 0x28,    /* particle control block passed to the layers */
    PACK_MAIN_LAYER = 0x48,       /* -> main layer (layout) */
    PACK_ALT_LAYERS = 0x4C,       /* u32[9]: alternative animation layers */
    PACK_SLOT_LAYERS = 0x70,      /* u32[12]: layers a slot can show */
    PACK_FINAL_LAYER = 0xA0,
    PACK_SELECTED = 0xA4,         /* index of the selected alternative layer */
    PACK_PICKED = 0xA8,           /* s32[3]: picked slot layers (-1 = free) */
    PACK_SOUND_COOLDOWN = 0xB4,
    PACK_STATUS = 0xB8,           /* 1 = ok, 2 = main layer allocation failed */
    /* TCCAdAeMultiPlyMoveFile (names as in sys/sys_init_133.c) */
    MOVEFILE_CARD_OBJ = 0x450,    /* Ae object that is positioned */
    MOVEFILE_FLAGS = 0x498,       /* bit 0 set once the Ae object is placed */
    /* TAdConnectAgreementGC */
    ADAGREE_STATE = 0x34,
    ADAGREE_WINDOW = 0x38,        /* -> scroll window */
    ADAGREE_WINDOW_ARG = 0x3C,
    /* TObjJukeBox */
    JUKEBOX_FLAGS = 0xB0,         /* bit 0: player already locked */
    /* TAdEp3Exist */
    ADEXIST_SCROLL_WIN = 0x1C, ADEXIST_MENU = 0x20, ADEXIST_UI_24 = 0x24,
    /* stack slots */
    STK_MAGIC_HI = 0x8, STK_MAGIC_LO = 0xC, STK_CONVERTED_HI = 0x10, STK_CONVERTED_LO = 0x14,
    STK_EXIST_RESULT = 0x8, STK_EXIST_FLAG = 0x18,
};
/* Guest tables and constants. */
#define PACK_ALT_WEIGHTS   G_PACK_ALT_WEIGHTS  /* 9 { ?, f32 weight } pairs */
#define PACK_SLOT_WEIGHTS  G_PACK_SLOT_WEIGHTS  /* 12 { ?, f32 weight } pairs */
#define TABLE_64B8         G_PLAYER_BATTLE_CTX_ARRAY  /* 12 heap pointers */
#define ADEXIST_BUTTON_RECT G_ADEXIST_BUTTON_RECT
#define ADEXIST_BUTTON_ARG G_ADEXIST_BUTTON_ARG
#define F32_2_POW_M15      (GUEST_R2 - 0x2F88)  /* f32 3.0517578125e-05 (1/32768): scale of rand() into [0,1) */
#define F32_6_0            (GUEST_R2 - 0x2F8C)  /* f32 6.0: number of sound ids */

/** 800C8D54 PSO3_Mem_MoveThunk (26 instructions). Appends a message (length = byte-swapped halfword at +2) to the global
 *  buffer: if buffer fill (r13-0x55DC) + length is at most 0x10000, memmove(buffer(r13-0x55E0) + fill, msg, length) and
 *  advance the fill. r3 = message pointer. */
void port_Mem_MoveThunk(CPUState* ctx) {
    const u32 msg = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = msg;
    const u32 len = guest_call(ctx, PSO3_ByteSwap16, g_u16(ctx, msg + 2)) & 0xFFFFu;
    ctx->gpr[31] = len;
    const u32 fill = g_u32(ctx, G_MSG_LOG_FILL);
    const u32 total = fill + len;
    ctx->gpr[3] = total;
    if (!((s32)total > 0x10000)) {
        const u32 buffer = g_u32(ctx, G_MSG_LOG_BUFFER);
        guest_call(ctx, SDK_memmove, buffer + fill, msg, len);
        g_w32(ctx, G_MSG_LOG_FILL, g_u32(ctx, G_MSG_LOG_FILL) + len);
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802C9278 PSO3_Object_MarkForDelete_Thunk11 (13 instructions). If the UI object pointer at -0x4064(r13) is set,
 *  flags it for deletion and clears the pointer. */
void port_Object_MarkForDelete_Thunk11(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 object = g_u32(ctx, G_GAME_PSO_TEXT_CACHE);
    ctx->gpr[3] = object;
    if (object != 0) {
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, object);
        ctx->gpr[0] = 0;
        g_w32(ctx, G_GAME_PSO_TEXT_CACHE, 0);
    }
    port_frame_leave(ctx, 0x10);
}

/** 802C944C PSO3_Object_MarkForDeleteAndFree (14 instructions). Runs the Thunk11 above, then frees the buffer
 *  pointed to by -0x4068(r13) (if set) and clears the pointer. */
void port_Object_MarkForDeleteAndFree(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Object_MarkForDelete_Thunk11);
    const u32 buffer = g_u32(ctx, G_STATE_NAMES_BUFFER);
    ctx->gpr[3] = buffer;
    if (buffer != 0) {
        guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, buffer);
        ctx->gpr[0] = 0;
        g_w32(ctx, G_STATE_NAMES_BUFFER, 0);
    }
    port_frame_leave(ctx, 0x10);
}

/** 802CC048 PSO3_TStoryProgress_Dtor (29 instructions). Destructor: r3 = object (may be NULL), r4 = delete flag
 *  (signed 16-bit, > 0 frees the object). Returns the object. */
void port_TStoryProgress_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, 0x804811D8u);           /* lis -0x7fb8; addi 0x11d8: vtable */
        g_w32(ctx, self + 0x84, 0);
        if (g_u32(ctx, G_STORY_PROGRESS_OBJ) == self) g_w32(ctx, G_STORY_PROGRESS_OBJ, 0);   /* the global instance pointer */
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802CC108 PSO3_SysInit_StoryProgress_Term (25 instructions). Releases the story-progress UI object (marked for delete) and
 *  frees the two story-progress heap blocks, clearing each small-data pointer. */
void port_SysInit_StoryProgress_Term(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[3] = g_u32(ctx, G_STORY_PROGRESS_OBJ);
    if (ctx->gpr[3]) {
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, ctx->gpr[3]);
        g_w32(ctx, G_STORY_PROGRESS_OBJ, 0);
    }
    ctx->gpr[3] = g_u32(ctx, G_STORY_BUF_A);
    if (ctx->gpr[3]) {
        guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, ctx->gpr[3]);
        g_w32(ctx, G_STORY_BUF_A, 0);
    }
    ctx->gpr[3] = g_u32(ctx, G_STORY_BUF_B);
    if (ctx->gpr[3]) {
        guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, ctx->gpr[3]);
        g_w32(ctx, G_STORY_BUF_B, 0);
    }
    port_frame_leave(ctx, 0x10);
}

/** 802DB940 PSO3_TCFigureDeldepth_ReleaseAssets (27 instructions). Releases the three figure-deldepth bin models
 *  (small-data slots -0x3DD0, -0x3DCC) and clears the four slots -0x3DD0, -0x3DCC, -0x3DC8, -0x3DC4. */
void port_TCFigureDeldepth_ReleaseAssets(CPUState* ctx) {
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[3] = g_u32(ctx, G_FIGURE_DELDEPTH_MODEL_A);
    if (ctx->gpr[3]) {
        guest_call(ctx, PSO3_TBinModel_Release, ctx->gpr[3], 1);               /* PSO3_TBinModel_Release(model, 1) */
        g_w32(ctx, G_FIGURE_DELDEPTH_MODEL_A, 0);
    }
    ctx->gpr[29] = G_FIGURE_DELDEPTH_MODEL_B;
    ctx->gpr[30] = 0;
    ctx->gpr[3] = g_u32(ctx, G_FIGURE_DELDEPTH_MODEL_B);
    ctx->gpr[31] = SMALL_DATA(-0x3DC4);
    g_w32(ctx, SMALL_DATA(-0x3DC8), 0);
    if (ctx->gpr[3]) {
        guest_call(ctx, PSO3_TBinModel_Release, ctx->gpr[3], 1);
        g_w32(ctx, ctx->gpr[29], 0);
    }
    g_w32(ctx, ctx->gpr[31], 0);
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 802DD614 PSO3_CardObjFlags_Set80_Thunk (18 instructions). If the object at +0x450 exists, set its flag 0x80 (callee
 *  on obj+0x1C) and clear bit 0 of the word at +0x498. */
void port_CardObjFlags_Set80_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    const u32 obj = g_u32(ctx, self + MOVEFILE_CARD_OBJ);
    ctx->gpr[3] = obj;
    if (obj) {
        guest_call(ctx, PSO3_CardObjFlags_Set80, obj + OBJ_SUB);
        g_w32(ctx, self + MOVEFILE_FLAGS, g_u32(ctx, self + MOVEFILE_FLAGS) & ~1u);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802EA4B8 PSO3_SysInit_Table64b8_Term (24 instructions). Frees the 12 pointers of the table at 0x804F64B8
 *  (PSO3_SysFree_Thunk20(ptr, 1)) and zeroes each freed slot. */
void port_SysInit_Table64b8_Term(CPUState* ctx) {
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 table = TABLE_64B8;                     /* lis -0x7fb1; addi 0x64b8 */
    u32 value = 0;
    ctx->gpr[3] = 0x804F0000u;
    ctx->gpr[30] = 0;
    ctx->gpr[29] = table;
    for (u32 i = 0; i < 12; i++) {
        ctx->gpr[31] = i * 4;
        ctx->gpr[28] = i;
        value = g_u32(ctx, table + i * 4);
        ctx->gpr[3] = value;
        if (value != 0) {
            guest_call(ctx, PSO3_SysFree_Thunk20, value, 1);
            g_w32(ctx, table + i * 4, 0);
        }
    }
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 802ED508 PSO3_PlyMotionSet_ShutdownBattle (11 instructions). Frees the battle motion pool, sets motion-set mode 0,
 *  clears the 32-bit word at r13-0x3BD4. */
void port_PlyMotionSet_ShutdownBattle(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_PlyMotionPool_Battle_Free);
    guest_call(ctx, PSO3_PlyMotionSet_SetMode, 0);
    guest_call(ctx, PSO3_Bits32_ClearViaThunk2);
    port_frame_leave(ctx, 0x10);
}

/** 802ED77C PSO3_Bits32_ClearViaThunk2 (9 instructions). Clears the 32-bit word at r13-0x3BD4 (via PSO3_Bits32_Clear). */
void port_Bits32_ClearViaThunk2(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_Bits32_Clear_80019AAC, SMALL_DATA(-0x3BD4));
    ctx->gpr[3] = SMALL_DATA(-0x3BD4);
    port_frame_leave(ctx, 0x10);
}

/** 802EFB9C PSO3_TCardMapDataDL_LoadFromMemCard (52 instructions). Loads a downloaded map file from the memory card:
 *  arg r4 = card slot byte + file name (slot at +0, name at +1), r5 = result-record pointer (word 0 = status).
 *  Returns 1 when the decoded record's first word is 0x100, else 0. Host effects: memory card open/read/close
 *  (FinishAndClose is polled until it reports done). */
void port_TCardMapDataDL_LoadFromMemCard(CPUState* ctx) {
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 self = ctx->gpr[3], name = ctx->gpr[4], rec = ctx->gpr[5];
    ctx->gpr[30] = name;
    ctx->gpr[29] = self;
    ctx->gpr[31] = rec;
    if (!name) { ctx->gpr[3] = 0; goto done; }
    ctx->gpr[3] = guest_call(ctx, PSO3_MemCard_OpenByName, (u32)g_s8(ctx, name), name + 1, 1);
    if (ctx->gpr[3]) { ctx->gpr[3] = 0; goto done; }
    ctx->gpr[3] = guest_call(ctx, PSO3_MemCard_FinishAndClose, (u32)g_s8(ctx, name));
    if (ctx->gpr[3]) { ctx->gpr[3] = 0; goto done; }
    ctx->gpr[3] = guest_call(ctx, PSO3_MemCard_ReadFile, (u32)g_s8(ctx, name), name + 1, g_u32(ctx, self + CARDMAPDL_BUFFER));
    if (ctx->gpr[3]) { ctx->gpr[3] = 0; goto done; }
    do {
        ctx->gpr[3] = guest_call(ctx, PSO3_MemCard_FinishAndClose, (u32)g_s8(ctx, name));
    } while (ctx->gpr[3]);
    guest_call(ctx, PSO3_TCardMapDataDL_DecodeMapFile, self, rec);
    ctx->gpr[3] = g_u32(ctx, rec) == 0x100 ? 1 : 0;
done:
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 802F00EC PSO3_TCardMapDataDL_Dtor (29 instructions). Destructor: r3 = object (may be NULL), r4 = delete flag (signed
 *  halfword; > 0 frees the object). Sets the vtable (0x80486048), frees the buffer at +0xF24, runs the TObject dtor.
 *  Returns the object. */
void port_TCardMapDataDL_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TCardMapDataDL);
        const u32 buffer = g_u32(ctx, self + CARDMAPDL_BUFFER);
        if (buffer) {
            guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, buffer);
            g_w32(ctx, self + CARDMAPDL_BUFFER, 0);
        }
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802F0160 PSO3_TCardMapDataDL_Ctor (41 instructions). Constructor: sets the vtable, allocates the 0x6000-byte
 *  download buffer (stored at +0xF24), clears the state fields and calls PSO3_TCardMapDataDL_Reset. Returns the object. */
void port_TCardMapDataDL_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TCardMapDataDL);               /* lis -0x7fb8; addi 0x6048: vtable */
    g_w32(ctx, self, g_u32(ctx, G_TCARD_MAP_DATA_DL_VTABLE_PTR));
    const u32 buffer = guest_call(ctx, PSO3_SysAlloc2_8002C6BC, 0x6000);
    g_w32(ctx, self + CARDMAPDL_BUFFER, buffer);
    g_w32(ctx, self + CARDMAPDL_STATE_F28, 0);
    g_w32(ctx, self + CARDMAPDL_STATE_F30, 0);
    g_w32(ctx, self + CARDMAPDL_STATE_F34, 0);
    g_w32(ctx, self + CARDMAPDL_STATE_F40, 0);
    g_w32(ctx, self + CARDMAPDL_STATE_F44, 0);
    g_w32(ctx, self + CARDMAPDL_STATE_1C, 0);
    for (u32 i = 0; i < 2; i++) g_w32(ctx, self + CARDMAPDL_PAIR + i * 4, 0);
    g_w32(ctx, self + CARDMAPDL_STATE_F54, 0);
    g_w32(ctx, self + CARDMAPDL_STATE_F50, 0);
    g_w32(ctx, self + CARDMAPDL_STATE_F58, 0);
    g_w32(ctx, self + CARDMAPDL_STATE_F5C, 0);
    guest_call(ctx, PSO3_TCardMapDataDL_Reset, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802FA558 PSO3_CardPack_PlayWeightedPick (183 instructions). Card-pack opening screen update. self = pack object:
 *  +0x48 layout, +0x4C[i] animation objects (selected index in +0xA4), +0x70[i] animation objects, +0xA8[3] picked
 *  slots (-1 = free), +0xB4 sound cooldown. Step 1: on first run clear r13-0x3B4C; if that flag is 0 and the selected
 *  object is missing or its flag 0x80 is clear, skip, else re-pick the selected index with a weighted random
 *  (table 0x8042C774, 9 entries) and restart its animation. Step 2: release slots whose object has flag 0x80 set.
 *  Step 3: if pad button 4 is pressed: play a random sound (when the cooldown is <= 0, then cooldown = 5) and fill the
 *  first free slot with a weighted random (table 0x8042C7BC, 12 entries) not yet picked. Host effects: pad read (guest
 *  pad state), sound (SE_Play), rand(). */
void port_CardPack_PlayWeightedPick(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    const u32 kWeights1 = PACK_ALT_WEIGHTS;   /* lis -0x7fbd; addi -0x388c */
    const u32 kElemIds = 0x8042C81Cu;    /* lis -0x7fbd; addi -0x37e4: layout element id per slot */
    const u32 kBias = G_F64_MAGIC_SIGNED_C850;       /* lis -0x7fbd; lfd -0x37b0: 2^52 + 2^31 magic double */
    const u32 kSeTable = 0x8042C708u;    /* lis -0x7fbd; addi -0x38f8: sound id table */
    const u32 kPad = G_PAD_MAIN;        /* lis -0x7fb6; addi 0x2ac8; addi 0x20 */
    const u32 kWeights2 = PACK_SLOT_WEIGHTS;   /* lis -0x7fbd; addi -0x3844 */
    u32 r3;

    ctx->gpr[31] = self;
    if (g_s8(ctx, G_CARDPACK_INIT_DONE) == 0) {
        g_w32(ctx, G_CARDPACK_PICK_FLAG, 0);
        g_w8(ctx, G_CARDPACK_INIT_DONE, 1);
    }

    /* step 1: re-pick the selected animation */
    int repick = 1;
    if (g_s32(ctx, G_CARDPACK_PICK_FLAG) == 0) {
        const u32 obj = g_u32(ctx, self + (g_u32(ctx, self + PACK_SELECTED) << 2) + PACK_ALT_LAYERS);
        repick = 0;
        if (obj && guest_call(ctx, PSO3_CardObjFlags_Test80, obj + OBJ_SUB) != 0) repick = 1;
    }
    if (repick) {
        const u32 pick = guest_call(ctx, PSO3_Rand_WeightedRetry, self, kWeights1, 9);
        g_w32(ctx, self + PACK_SELECTED, pick);
        u32 obj = g_u32(ctx, self + (g_u32(ctx, self + PACK_SELECTED) << 2) + PACK_ALT_LAYERS);
        if (obj) {
            guest_call(ctx, PSO3_AeAnim_SetMode_8024F1E4, obj + OBJ_SUB, 0);
            obj = g_u32(ctx, self + (g_u32(ctx, self + PACK_SELECTED) << 2) + PACK_ALT_LAYERS);
            guest_call(ctx, PSO3_AeFlags4_Clear161, obj + OBJ_SUB);
            u32 anim = g_u32(ctx, self + (g_u32(ctx, self + PACK_SELECTED) << 2) + PACK_ALT_LAYERS);
            if (anim) anim += OBJ_SUB;
            guest_call(ctx, PSO3_LayoutElem_SetKind4, g_u32(ctx, self + PACK_MAIN_LAYER) + OBJ_SUB, 0, anim, 0);
        }
    }

    /* step 2: release finished slots */
    for (u32 i = 0; i < 3; i++) {
        ctx->gpr[26] = i; ctx->gpr[29] = i * 4; ctx->gpr[30] = i * 4 + 0xA8;
        const s32 slot = g_s32(ctx, self + i * 4 + PACK_PICKED);
        if (slot < 0) continue;
        const u32 obj = g_u32(ctx, self + ((u32)slot << 2) + PACK_SLOT_LAYERS);
        if (!obj) continue;
        if (guest_call(ctx, PSO3_CardObjFlags_Test80, obj + OBJ_SUB) == 0) continue;
        guest_call(ctx, PSO3_LayoutElem_Clear_8024EEE4, g_u32(ctx, self + PACK_MAIN_LAYER) + OBJ_SUB, g_u32(ctx, kElemIds + i * 4));
        g_w32(ctx, self + i * 4 + PACK_PICKED, 0xFFFFFFFFu);
    }

    /* step 3: pad button pressed -> sound and a new pick */
    r3 = guest_call(ctx, PSO3_Pad_IsPressed, kPad, 4);
    if (r3 != 0) {
        if (g_s32(ctx, self + PACK_SOUND_COOLDOWN) <= 0) {
            const u32 rnd = guest_call(ctx, SDK_rand);
            g_w32(ctx, sp + STK_MAGIC_LO, rnd ^ 0x80000000u);
            g_w32(ctx, sp + STK_MAGIC_HI, 0x43300000u);
            double f2 = (float)(read_f64(ctx, sp + STK_MAGIC_HI) - read_f64(ctx, kBias));
            set_fpr(ctx, 2, f2);
            set_fpr(ctx, 1, g_f32(ctx, F32_2_POW_M15));
            set_fpr(ctx, 0, g_f32(ctx, F32_6_0));
            set_fpr(ctx, 1, (float)(ctx->fpr[1] * ctx->fpr[2]));
            set_fpr(ctx, 0, (float)(ctx->fpr[0] * ctx->fpr[1]));
            u64 bits = 0;
            if (ppc_fctiw(ctx, ctx->fpr[0], true, &bits)) {
                union { u64 u; double d; } v = { bits }; ctx->fpr[0] = v.d;
            }
            union { double d; u64 u; } raw = { ctx->fpr[0] };
            g_w32(ctx, sp + STK_CONVERTED_HI, (u32)(raw.u >> 32));
            g_w32(ctx, sp + STK_CONVERTED_LO, (u32)raw.u);
            const u32 index = g_u32(ctx, sp + STK_CONVERTED_LO);
            r3 = guest_call(ctx, PSO3_SE_Play_80130608, g_u32(ctx, kSeTable + (index << 2)), 0, 0, 0);  /* PSO3_SE_Play (f1 = scaled random) */
            g_w32(ctx, self + PACK_SOUND_COOLDOWN, 5);
        }
        for (u32 i = 0; i < 3; i++) {
            ctx->gpr[26] = i; ctx->gpr[29] = i * 4;
            if (g_s32(ctx, self + i * 4 + PACK_PICKED) >= 0) continue;
            u32 choice;
            int taken;
            do {
                choice = guest_call(ctx, PSO3_Rand_WeightedRetry, self, kWeights2, 12);
                ctx->gpr[28] = choice;
                taken = 0;
                for (u32 j = 0; j < 3; j++)
                    if ((s32)choice == g_s32(ctx, self + j * 4 + PACK_PICKED)) taken = 1;
            } while (taken);
            r3 = choice << 2;
            if (g_u32(ctx, self + r3 + PACK_SLOT_LAYERS) == 0) continue;
            const u32 base = self + r3;
            guest_call(ctx, PSO3_AeAnim_SetMode_8024F1E4, g_u32(ctx, base + PACK_SLOT_LAYERS) + OBJ_SUB, 0);
            guest_call(ctx, PSO3_AeFlags4_Clear161, g_u32(ctx, base + PACK_SLOT_LAYERS) + OBJ_SUB);
            u32 anim = g_u32(ctx, base + PACK_SLOT_LAYERS);
            if (anim) anim += OBJ_SUB;
            guest_call(ctx, PSO3_LayoutElem_SetKind4, g_u32(ctx, self + PACK_MAIN_LAYER) + OBJ_SUB, g_u32(ctx, kElemIds + i * 4), anim, 0);
            r3 = self + i * 4;
            g_w32(ctx, r3 + PACK_PICKED, choice);
            break;
        }
    }
    ctx->gpr[3] = r3;
    ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/** 802FA834 PSO3_Rand_WeightedRetry (57 instructions). r4 = table of {?, float weight} pairs (weight at +4 + 8*i),
 *  r5 = number of entries. Up to 50 tries: pick index i = (int)(count * (rand * scale)) with scale = the float at
 *  R2-0x2f88, draw a second rand and accept i when second * scale < weight[i]. Returns i, or 0 when all 50 tries fail. */
void port_Rand_WeightedRetry(CPUState* ctx) {
    const u32 table = ctx->gpr[4], count = ctx->gpr[5];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const double saved_f30 = ctx->fpr[30], saved_f30_ps1 = ctx->ps1[30], saved_f31 = ctx->fpr[31], saved_f31_ps1 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x60);
    const double bias = read_f64(ctx, G_F64_MAGIC_SIGNED_C850);        /* lis -0x7fbd; lfd -0x37b0: the 0x43300000:80000000 magic double */
    const double scale = (double)g_f32(ctx, F32_2_POW_M15);
    ctx->gpr[27] = table;
    ctx->gpr[31] = count ^ 0x80000000u;
    ctx->gpr[29] = 0;
    ctx->gpr[30] = 0x43300000u;
    ctx->fpr[31] = scale; ctx->ps1[31] = scale;
    ctx->fpr[30] = bias;
    u32 result = 0;
    for (u32 tries = 0; tries < 0x32; tries++) {
        ctx->gpr[29] = tries;
        const u32 r1 = guest_call(ctx, SDK_rand);
        g_w32(ctx, sp + 8, 0x43300000u);
        g_w32(ctx, sp + 0x0C, r1 ^ 0x80000000u);
        g_w32(ctx, sp + 0x14, count ^ 0x80000000u);
        g_w32(ctx, sp + 0x10, 0x43300000u);
        float f1 = (float)(h138_g3_magic(r1 ^ 0x80000000u) - bias);
        f1 = (float)(scale * (double)f1);
        float f0 = (float)(h138_g3_magic(count ^ 0x80000000u) - bias);
        f0 = (float)((double)f0 * (double)f1);
        u64 bits;
        if (!ppc_fctiw(ctx, (double)f0, true, &bits)) port_branch("Rand_WeightedRetry: float conversion refused");
        g_w32(ctx, sp + 0x18, (u32)(bits >> 32));
        g_w32(ctx, sp + 0x1C, (u32)bits);
        const u32 index = (u32)bits;
        ctx->gpr[28] = index;
        const u32 r2 = guest_call(ctx, SDK_rand);
        g_w32(ctx, sp + 0x24, r2 ^ 0x80000000u);
        g_w32(ctx, sp + 0x20, 0x43300000u);
        const float weight = g_f32(ctx, table + index * 8 + 4);
        float second = (float)(h138_g3_magic(r2 ^ 0x80000000u) - bias);
        second = (float)(scale * (double)second);
        set_fpr(ctx, 1, second);
        ctx->fpr[0] = weight; ctx->ps1[0] = weight;
        if ((double)second < (double)weight) { result = index; break; }   /* fcmpo cr0, f1, f0; bge = not less */
        ctx->gpr[29] = tries + 1;
    }
    ctx->gpr[3] = result;
    ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    h138_g3_restore_fpr(ctx, 31, saved_f31, saved_f31_ps1);
    h138_g3_restore_fpr(ctx, 30, saved_f30, saved_f30_ps1);
    port_frame_leave(ctx, 0x60);
}

/** 802FA960 PSO3_TCCAeEffLoading_CreateLayers (136 instructions). Creates the effect-loading layers of the object in r3:
 *  the main layer (+0x48), nine alternative layers (+0x4C..+0x6C, table at 0x8042C774), twelve more (+0x70..+0x9C,
 *  table at 0x8042C7BC) and a final one (+0xA0); a random alternative is picked (+0xA4) and linked into the main
 *  layer's element list. +0xB8 becomes 1 (ok) or 2 (main layer allocation failed). */
void port_TCCAeEffLoading_CreateLayers(CPUState* ctx) {
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 self = ctx->gpr[3];
    ctx->gpr[31] = self;
    u32 layer = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0xA4);
    if (layer)
        layer = guest_call(ctx, PSO3_TAeLayer_Ctor, layer, self, g_u32(ctx, G_AE_EFF_LOADING_ON_8057E3C8), 0, 1);
    g_w32(ctx, self + PACK_MAIN_LAYER, layer);
    if (!g_u32(ctx, self + PACK_MAIN_LAYER)) {
        g_w32(ctx, self + PACK_STATUS, 2);
        goto done;
    }
    /* nine alternative layers */
    ctx->gpr[27] = 0; ctx->gpr[29] = 0; ctx->gpr[30] = 0;
    do {
        layer = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0xA4);
        if (layer)
            layer = guest_call(ctx, PSO3_TAeLayer_Ctor, layer, self, g_u32(ctx, G_AE_EFF_LOADING_ON_8057E3C8),
                               g_u32(ctx, PACK_ALT_WEIGHTS + ctx->gpr[30]), 0x10);
        ctx->gpr[28] = ctx->gpr[29] + PACK_ALT_LAYERS;
        g_w32(ctx, self + ctx->gpr[28], layer);
        ctx->gpr[3] = g_u32(ctx, self + ctx->gpr[28]);
        if (ctx->gpr[3]) {
            guest_call(ctx, PSO3_AeObj_UpdateParticleCtrl34_8024F2A0, ctx->gpr[3] + OBJ_SUB, self + PACK_PARTICLE_CTRL);
            ctx->gpr[3] = g_u32(ctx, self + ctx->gpr[28]);
            guest_call(ctx, PSO3_CardObjFlags_Set80, ctx->gpr[3] + OBJ_SUB);
        }
        ctx->gpr[27]++; ctx->gpr[30] += 8; ctx->gpr[29] += 4;
    } while ((s32)ctx->gpr[27] < 9);
    /* pick the random alternative */
    ctx->gpr[3] = guest_call(ctx, PSO3_Rand_WeightedRetry, self, PACK_ALT_WEIGHTS, 9);
    g_w32(ctx, self + PACK_SELECTED, ctx->gpr[3]);
    ctx->gpr[0] = g_u32(ctx, self + PACK_SELECTED) << 2;
    ctx->gpr[3] = self + ctx->gpr[0];
    ctx->gpr[5] = g_u32(ctx, ctx->gpr[3] + PACK_ALT_LAYERS);
    if (ctx->gpr[5]) {
        ctx->gpr[5] += OBJ_SUB;
        guest_call(ctx, PSO3_LayoutElem_SetKind4, g_u32(ctx, self + PACK_MAIN_LAYER) + OBJ_SUB, 0, ctx->gpr[5], 0);
    }
    /* twelve more layers */
    ctx->gpr[27] = 0; ctx->gpr[30] = 0; ctx->gpr[29] = 0;
    do {
        layer = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0xA4);
        if (layer)
            layer = guest_call(ctx, PSO3_TAeLayer_Ctor, layer, self, g_u32(ctx, G_AE_EFF_LOADING_ON_8057E3C8),
                               g_u32(ctx, PACK_SLOT_WEIGHTS + ctx->gpr[29]), 0x10);
        ctx->gpr[28] = ctx->gpr[30] + PACK_SLOT_LAYERS;
        g_w32(ctx, self + ctx->gpr[28], layer);
        ctx->gpr[3] = g_u32(ctx, self + ctx->gpr[28]);
        if (ctx->gpr[3]) {
            guest_call(ctx, PSO3_AeObj_UpdateParticleCtrl34_8024F2A0, ctx->gpr[3] + OBJ_SUB, self + PACK_PARTICLE_CTRL);
            ctx->gpr[3] = g_u32(ctx, self + ctx->gpr[28]);
            guest_call(ctx, PSO3_CardObjFlags_Set80, ctx->gpr[3] + OBJ_SUB);
        }
        ctx->gpr[27]++; ctx->gpr[29] += 8; ctx->gpr[30] += 4;
    } while ((s32)ctx->gpr[27] < 12);
    /* the final layer */
    layer = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0xA4);
    if (layer)
        layer = guest_call(ctx, PSO3_TAeLayer_Ctor, layer, self, g_u32(ctx, G_AE_EFF_LOADING_ON_8057E3C8), 0xA7, 1);
    g_w32(ctx, self + PACK_FINAL_LAYER, layer);
    ctx->gpr[3] = g_u32(ctx, self + PACK_FINAL_LAYER);
    if (ctx->gpr[3]) {
        guest_call(ctx, PSO3_AeObj_UpdateParticleCtrl34_8024F2A0, ctx->gpr[3] + OBJ_SUB, self + PACK_PARTICLE_CTRL);
        ctx->gpr[5] = g_u32(ctx, self + PACK_FINAL_LAYER);
        if (ctx->gpr[5]) ctx->gpr[5] += OBJ_SUB;
        guest_call(ctx, PSO3_LayoutElem_SetKind4, g_u32(ctx, self + PACK_MAIN_LAYER) + OBJ_SUB, 4, ctx->gpr[5], 0);
    }
    g_w32(ctx, self + PACK_STATUS, 1);
done:
    ctx->gpr[27] = saved_r27;
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 802FB4B8 PSO3_Object_ReleaseGlobal3b58 (18 instructions). If the global object pointer at r13-0x3B58 is set, call its
 *  virtual destructor (vtable at +0x18, slot at +8) with flag 1 and clear the pointer. */
void port_Object_ReleaseGlobal3b58(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 obj = g_u32(ctx, G_AE_EFF_LOADING_ON_8057E3C8);
    ctx->gpr[3] = obj;
    if (obj) {
        const u32 vtable = g_u32(ctx, obj + OBJ_VTABLE);
        const u32 method = g_u32(ctx, vtable + 8);
        ctx->gpr[12] = method;
        ctx->ctr = method;
        guest_call(ctx, method, obj, 1);
        g_w32(ctx, G_AE_EFF_LOADING_ON_8057E3C8, 0);
    }
    port_frame_leave(ctx, 0x10);
}

/** 802FBD58 PSO3_TAdConnectAgreementGC_OnAccept (9 instructions). Requests scene 0xF. */
void port_TAdConnectAgreementGC_OnAccept(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Scene_Request_8000EA98, 0x0F);
    port_frame_leave(ctx, 0x10);
}

/** 802FBDE8 PSO3_TAdConnectAgreementGC_Dtor (22 instructions). Destructor: r3 = object (may be NULL), r4 = delete
 *  flag (signed 16-bit, > 0 frees the object). Returns the object. */
void port_TAdConnectAgreementGC_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TAdConnectAgreementGC);           /* lis -0x7fb8; addi 0x66f8: vtable */
        guest_call(ctx, PSO3_TAdAgreementBaseGC_Dtor, self, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802FBE40 PSO3_TAdConnectAgreementGC_Ctor (38 instructions). Constructor: base ctor, vtable 0x804866F8, copies the
 *  word at r13-0x6618 into +0, state 3 at +0x34, sets the global at r13-0x4BC0 to 1, builds the message, then creates a
 *  scroll window object (0x54 bytes) stored at +0x38 and flags it 0x10. Returns the object. */
void port_TAdConnectAgreementGC_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TAdAgreementBaseGC_Ctor, self, arg4, 1);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TAdConnectAgreementGC);
    const u32 vt = g_u32(ctx, G_TAD_CONNECT_AGREEMENT_GC_VTABLE_PTR);
    g_w32(ctx, self, vt);
    g_w32(ctx, self + ADAGREE_STATE, 3);
    g_w32(ctx, self + ADAGREE_WINDOW, 0);
    g_w32(ctx, SMALL_DATA(-0x4BC0), 1);
    guest_call(ctx, PSO3_TAdConnectAgreementGC_BuildMessage, self, 0, 3, vt);
    u32 window = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x54);
    if (window) window = guest_call(ctx, PSO3_TAdScrollWinGC_Ctor, window, self, 3, self + ADAGREE_WINDOW_ARG);
    g_w32(ctx, self + ADAGREE_WINDOW, window);
    guest_call(ctx, PSO3_UIObject_SetFlag0x10_80018538, g_u32(ctx, self + ADAGREE_WINDOW));
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8030D0A0 PSO3_OperatorNew_Thunk4 (21 instructions). Allocates ten 0xBC0-byte blocks and stores each pointer in the
 *  second word of the 8-byte entries of the table at 0x804F7018. */
void port_OperatorNew_Thunk4(CPUState* ctx) {
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = 0;
    ctx->gpr[30] = G_REWARD_TIERS;                                     /* lis -0x7fb1; addi 0x7018 */
    ctx->gpr[31] = 0;
    do {
        ctx->gpr[3] = guest_call(ctx, PSO3_OperatorNew_800A5494, 0xBC0);
        ctx->gpr[29]++;
        ctx->gpr[4] = ctx->gpr[30] + ctx->gpr[31];
        g_w32(ctx, ctx->gpr[4] + 4, ctx->gpr[3]);
        ctx->gpr[31] += 8;
    } while ((s32)ctx->gpr[29] < 10);
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8030DF28 PSO3_TObjJukeBox_LockPlayer (29 instructions). r3 = jukebox object. The first time (flag bit 0 of +0xB0
 *  clear) sets the bit, looks up the player in slot -0x5BB8(r13) and, when it exists and its 0x334 flag bit 1 is clear,
 *  closes the shortcut menu, applies the two window presets and calls PSO3_TObjPlayer_GetPosAndU16(player, -1). */
void port_TObjJukeBox_LockPlayer(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 flags = g_u32(ctx, self + JUKEBOX_FLAGS);
    ctx->gpr[4] = flags;
    if ((flags & 1) == 0) {
        g_w32(ctx, self + JUKEBOX_FLAGS, flags | 1);
        const u32 player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, g_u32(ctx, G_GAME_HUD_SEAT));
        ctx->gpr[31] = player;
        if (player != 0) {
            if (guest_call(ctx, PSO3_TObj_TestFlag334Bit1, player) == 0) {
                guest_call(ctx, PSO3_ShortCut_Call1547d4IfActive);
                guest_call(ctx, PSO3_Window_ApplyPreset8045af18_8015536C, g_u32(ctx, G_GAME_HUD_SEAT));
                guest_call(ctx, PSO3_Window_ApplyPreset_ThunkB, g_u32(ctx, G_GAME_HUD_SEAT));
                guest_call(ctx, PSO3_TObjPlayer_GetPosAndU16, player, 0xFFFFFFFFu);
            }
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80315830 PSO3_TAdEp3Exist_Dtor (35 instructions). Destructor: sets the vtable (0x8048B0A0), marks the UI objects at
 *  +0x24 and +0x20 for delete (clearing both), runs the base destructor and frees the object when r4 > 0. Returns self. */
void port_TAdEp3Exist_Dtor(CPUState* ctx) {
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TAdEp3Exist);                       /* lis -0x7fb7; addi -0x4f60 */
        ctx->gpr[3] = g_u32(ctx, self + ADEXIST_UI_24);
        if (ctx->gpr[3]) {
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, ctx->gpr[3]);
            g_w32(ctx, self + ADEXIST_UI_24, 0);
        }
        ctx->gpr[3] = g_u32(ctx, self + ADEXIST_MENU);
        if (ctx->gpr[3]) {
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, ctx->gpr[3]);
            g_w32(ctx, self + ADEXIST_MENU, 0);
        }
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 803158BC PSO3_TAdEp3Exist_Ctor (94 instructions). Constructor of the "Ep3 save data exists" ad screen: r3 = object.
 *  Reads the character file; when it is readable (and the save image byte at base+0x20000-0x6C10 is 0) builds the
 *  scroll window (+0x1C) and the select menu (+0x20), otherwise flags the object for deletion. Returns the object. */
void port_TAdEp3Exist_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TAdEp3Exist);               /* lis -0x7fb7; addi -0x4f60: vtable */
    g_w32(ctx, self, g_u32(ctx, G_CLASSNAME_PTR_TADEP3EXIST));
    g_w32(ctx, self + ADEXIST_SCROLL_WIN, 0);
    g_w32(ctx, self + ADEXIST_MENU, 0);
    g_w32(ctx, self + ADEXIST_UI_24, 0);
    g_w32(ctx, self + 0x34, 0);
    g_w32(ctx, self + 0x28, 0);
    g_w32(ctx, self + 0x30, 0);
    g_w8(ctx, sp + STK_EXIST_FLAG, 0);
    u32 readable = 0;
    if (guest_call(ctx, PSO3_MemCard_ReadCharFile, sp + STK_EXIST_FLAG, sp + STK_EXIST_RESULT) != 0 && g_s8(ctx, sp + STK_EXIST_FLAG) != 0)
        readable = 1;
    ctx->gpr[3] = readable;
    u32 proceed = 0;
    ctx->gpr[30] = 0;
    if (readable) {
        const u32 base = guest_call(ctx, PSO3_SaveImage_GetBase);
        const u32 image = base + 0x20000u;
        ctx->gpr[3] = image;
        if (g_s8(ctx, image - 0x6C10u) == 0) proceed = 1;
    }
    ctx->gpr[30] = proceed;
    if (!proceed) {
        guest_call(ctx, PSO3_Window_CopyLayoutSlotM);
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
        ctx->gpr[3] = self;
    } else {
        u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x34);
        if (obj != 0) guest_call(ctx, PSO3_CardTrade_SaveResult, obj, self, 0, 5);
        u32 window = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x54);
        ctx->gpr[30] = window;
        if (window != 0) {
            const u32 title = guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0x1F, 1);
            window = guest_call(ctx, PSO3_TAdScrollWinGC_Ctor, window, self, 5, title);
            ctx->gpr[30] = window;
        }
        g_w32(ctx, self + ADEXIST_SCROLL_WIN, window);
        u32 menu = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x708);
        if (menu != 0) {
            /* lis -0x7fbd; addi -0x1998 = 0x8042E668 ; addi -0x1990 = 0x8042E670 */
            menu = guest_call(ctx, PSO3_TAdSelectCurGC_Ctor, menu, g_u32(ctx, G_PARTICLE_PARENT_ALT), ADEXIST_BUTTON_RECT, ADEXIST_BUTTON_ARG);
        }
        g_w32(ctx, self + ADEXIST_MENU, menu);
        guest_call(ctx, PSO3_AdSelectMenu_AddButtonRect, g_u32(ctx, self + ADEXIST_MENU), ADEXIST_BUTTON_RECT);
        guest_call(ctx, PSO3_Object_SetB8One, g_u32(ctx, self + ADEXIST_MENU));
        guest_call(ctx, PSO3_Object_SetA4B, g_u32(ctx, self + ADEXIST_MENU), 0);
        ctx->gpr[3] = self;
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/** 8031639C PSO3_SysInit_TurnParams_Init (17 instructions). Zeroes the turn-parameter globals, sets the one at -0x6470 to 4
 *  and calls PSO3_Global_Clear3980. */
void port_SysInit_TurnParams_Init(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[3] = 0;
    g_w32(ctx, G_BATTLE_TURN_PARAM_A, 0);
    g_w32(ctx, G_BATTLE_TURN_PARAM_B, 0);
    g_w32(ctx, SMALL_DATA(-0x6470), 4);
    g_w32(ctx, G_SEED_REQUEST_REPLY_A, 0);
    g_w32(ctx, G_SEED_REQUEST_REPLY_B, 0);
    g_w32(ctx, G_SEED_VALUE, 0);
    g_w32(ctx, G_SEED_SEQUENCE, 0);
    guest_call(ctx, PSO3_Global_Clear3980, 0);
    port_frame_leave(ctx, 0x10);
}
