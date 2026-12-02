/* Batch71 readable ports: destructors, constructors, heap tables, window controls, key shortcuts (temp/audit_1108/b71) (pso_ep3_ports_batch71.md). */
#include "port.h"
static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* Common game-object layout: every TObject-derived class keeps its vtable pointer at +0x18. */
enum { TOBJ_VTABLE = 0x18 };

/* Singleton / state globals in the small-data area (r13-relative), named by the object that owns them. */
#define G_TCINECTRL_INSTANCE        SMALL_DATA(-0x5D60) /* the live TCineCtrl, set by its ctor, cleared by its dtor */
#define G_TWINDOWCTRLCLIPOUT_INST   G_TWINDOWCTRLCLIPOUT_INST_8057CF78 /* the live TWindowCtrlClipOut */
#define G_TWINDOWCTRLSUB_INST       G_TWINDOWCTRLSUB_INST_8057CF74 /* the live TWindowCtrlSub */
#define G_TWINDOWCTRLSCREEN_INST    G_TWINDOWCTRLSCREEN_INST_8057CF70 /* the live TWindowCtrlScreen */
#define G_TADGUIDEBUTTON_INST       SMALL_DATA(-0x4B54) /* the live TAdGuideButtonGC */
#define G_TCCADAESINGLEPLY_INST     SMALL_DATA(-0x3DB0) /* the live TCCAdAeSinglePlyFileSelect */

/* Field offsets, per class (offsets that layout.h does not name). */
enum { CINECTRL_FLOAT_A = 0x1C, CINECTRL_FLOAT_B = 0x20, CINECTRL_WORD_24 = 0x24, CINECTRL_WORD_28 = 0x28 };
enum { PRIOLIST_HEAD = 0x2C, PRIONODE_NEXT = 0, PRIONODE_PREV = 4, PRIONODE_KEY = 8 };
enum { SLOT28_COUNT_HALFS = 0x20, SLOT28_ENTRIES = 0x28 };
enum { CLOCK_OBJ_KIND_BYTE = 1, CLOCK_KIND_DAYS = 0x94 };
enum { ARR200_FIRST = 0x1C, ARR200_COUNT = 0x200 };
enum { TOBJ_BUF_9C = 0x9C, TOBJ_BUF_A4 = 0xA4 };
enum { CHOICEMENU_STATE = 0x24, CHOICEMENU_COUNTER = 0x38, CHOICEMENU_CHILD = 0x40 };
enum { MEMPOOL_CUR = 0, MEMPOOL_COUNT = 4, MEMPOOL_MIN = 8, MEMPOOL_TABLE = 0xC };
/* Stack slots (sp-relative) used by the functions below. */
enum { STK_F64_HI = 8, STK_F64_LO = 0xC };                       /* int->double conversion scratch (hi word 0x43300000) */
enum { STK_CALTIME = 8 };                                        /* calendar time buffer: u16 year, then six u8 fields */
enum { STK_VEC_TEMP = 8, STK_VEC_TEMP_W = 0xC, STK_VEC_TEMP_3 = 0x14 };
enum { KEYSC_STK_TEMP = 8, KEYSC_STK_WORD_8 = 0x28, KEYSC_STK_HALF_9 = 0x2C };
/* Field and array layouts named by the other port files (same class, same spelling). */
enum { TLOC_OWNER_SLOT = 0x1C };                                    /* TLOCBase: embedded owner-slot sub-object */
enum { ARRAY11X8_ARRAY = 0x40, ARRAY11X8_SUB_9C = 0x9C };           /* TLockOnCursor candidate entry: its two sub-objects */
enum { VEC3_Y = 4, VEC3_Z = 8 };
enum { EFFTAG_INDEX = 0x1C, EFFTAG_VALUE = 0x20, EFFTAG_TARGET = 0x24, EFFTAG_CHILD = 0x28 };
enum { ADFADE_TICKS = 0x1C, ADFADE_VALUE = 0x20, ADFADE_STATE = 0x28 };
enum { TIMESET_CARD_STATUS = 0x44 };
enum { PROP_RECORD = 0x1C, PROP_STARTED = 0x20, PROP_ACTIVE = 0x24, PROP_ALPHA = 0x28 };
enum { AUTOMK_RECORD = 0x1C, AUTOMK_STATE = 0x20, AUTOMK_TARGET_PROP_A = 0x30, AUTOMK_ALPHA = 0x38, AUTOREC_PROP_A = 0x48 };
enum { TTASK_FUNC = 0x24 };                                         /* task function passed to the ctor */
enum { STRNODE_KIND = 0, STRNODE_TEXT = 8, STRNODE_OWNER = 0x64 };  /* 0x68-byte text node: kind, 0x20-char text, owner */
enum { CANDARR11_ARRAY = 4, CANDARR11_ELEM_SIZE = 0xC, CANDARR11_COUNT = 0xB };
enum { CANDLIST4_ARRAY = 8, CANDLIST4_ELEM_SIZE = 4, CANDLIST4_COUNT = 4 };
enum { ARRAYB_ARRAY = 0x10, ARRAYB_COUNT = 0x43C, ARRAYB_ELEM_SIZE = 0xC };
enum { FREE_TABLE_LAST_INDEX = 0x11, FREE_TABLE_LAST_OFFSET = 0x44 }; /* 18 pointers: index 0x11 down to 0 */
enum { KEYSC_TABLE_WORD_8 = 0x20, KEYSC_TABLE_HALF_9 = 0x24, KEYSC_BYTES = 0x26 };
enum { MEMPOOL_ENTRY_STRIDE = 0x14 };
/* Constants. */
#define F64_INT_BIAS_HI         0x43300000u /* high word of the 2^52 double used to convert int -> double */
#define F64_INT_BIAS_ADDR       G_F64_INT_BIAS_ADDR /* the 2^52 + 2^31 biased double (f64 4503601774854144.0) */
#define SOUND_EFFECT_CHOICE     0x51421u    /* SE id played by the choice menu */
#define CHOICEMENU_VTABLE       G_CHOICEMENU_VTABLE
#define LOCBASE_VTABLE          G_LOCBASE_VTABLE
#define TTASK_VTABLE_80438F98   G_TTASK_VTABLE_80438F98
#define TOBJPLAYER_ARR_VTABLE   G_TOBJPLAYER_ARR_VTABLE
#define KEYSHORTCUT_TABLE       G_KEYSHORTCUT_TABLE /* 19 u16 default key shortcuts */
#define FREE_TABLE_A            G_FREE_TABLE_A /* 18 pointers, freed by port_Heap_FreeTo_Thunk3 */
#define FREE_TABLE_B            G_FREE_TABLE_B /* 18 pointers, freed by port_Heap_FreeTo_Thunk2 */
#define CHCR_BUFFER_TABLE       G_CHCR_BUFFER_TABLE /* 8 words cleared by the ChCr buffer-B terminator */
#define PROPORTION_TABLE        G_PROPORTION_TABLE /* 7 x 0xC-byte entries */
#define PROPORTION_SRC          G_PROPORTION_SRC
#define OPDEL_ZERO_BLOCK        G_OPDEL_ZERO_BLOCK /* 4 words cleared by OperatorDelete_Thunk5 */
/* Small-data globals. */
#define G_STATS_TABLE_SCENE_F   G_STATS_TABLE_SCENE_F_8057C4C4 /* u32 counter table used while the scene sub-state is 0xF */
#define G_STATS_TABLE_DEFAULT   G_STATS_TABLE_DEFAULT_8057C4C0 /* u32 counter table used otherwise */
#define G_ALT_CACHED_OBJ        SMALL_DATA(-0x5BFC) /* cached object pointer, cleared when that object is freed */
#define G_ALT_OBJ_COUNT         SMALL_DATA(-0x5BF8) /* live-object counter */
#define G_ALT_LAST_FIELD        G_SCRB_FS_TASK /* copy of the last freed object's +0x38 field */
#define G_FREE_TABLE_A_HEAP     G_FREE_TABLE_A_HEAP_8057CAF8 /* heap the table-A pointers are freed to */
#define G_FREE_TABLE_B_HEAP     G_FREE_TABLE_B_HEAP_8057CC54 /* heap the table-B pointers are freed to */
#define G_CHCR_INIT_FLAG        G_CHCR_INIT_FLAG_8057D030
#define G_CHCR_BUFFER_B         G_CHCR_BUFFER_B_8057D034
#define G_CHCR_OBJECT_STATE     G_CHCR_OBJECT_STATE_8057D038
#define G_OPDEL_POINTER         G_OPDEL_POINTER_8057E4B8
#define G_CREATE_SINGLETON      G_CREATE_SINGLETON_8057DEAC

/** 8001A570 PSO3_PrioList_InsertSorted (23 instructions). Walks the list from list->0x2c, inserts arg4 before the first node with a larger key (+8), then coalesces. */
void port_PrioList_InsertSorted(CPUState* ctx) {
    const u32 self = ctx->gpr[3], node = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* prev starts at the list head slot; each node is {next, prev, key} */
    u32 prev = g_u32(ctx, self + PRIOLIST_HEAD);
    u32 next;
    while ((next = g_u32(ctx, prev)) != 0) {
        const u32 key = g_u32(ctx, node + PRIONODE_KEY);
        const u32 nextKey = g_u32(ctx, next + PRIONODE_KEY);
        if (key < nextKey) { /* cmplw, bge skips */
            g_w32(ctx, prev, node);
            g_w32(ctx, node, next);
            g_w32(ctx, node + PRIONODE_PREV, prev);
            g_w32(ctx, next + PRIONODE_PREV, node);
            ctx->gpr[5] = key; ctx->gpr[6] = prev; ctx->gpr[7] = next;
            guest_call(ctx, PSO3_MemPool_Coalesce, self, node, key, prev, next);
            break;
        }
        prev = next;
        ctx->gpr[5] = key; ctx->gpr[6] = prev; ctx->gpr[7] = next;
    }
    if (next == 0) { ctx->gpr[6] = prev; ctx->gpr[7] = 0; }
    port_frame_leave(ctx, 0x10);
}

/** 80025CD0 PSO3_Slot_Init28 (24 instructions). Clears header fields, sets four u16 slots to 0xFF and twelve 4-byte entries to {0xFF,0,0,0}. */
void port_Slot_Init28(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    g_w32(ctx, self, 0);
    g_w8(ctx, self + 4, 0);
    g_w32(ctx, self + 0x1C, 0);
    for (u32 i = 0; i < 4; i++) g_w16(ctx, self + SLOT28_COUNT_HALFS + i * 2, 0xFF);
    for (u32 i = 0; i < 12; i++) {
        const u32 entry = self + i * 4;
        g_w8(ctx, entry + SLOT28_ENTRIES, 0xFF);
        g_w8(ctx, entry + SLOT28_ENTRIES + 1, 0);
        g_w8(ctx, entry + SLOT28_ENTRIES + 2, 0);
        g_w8(ctx, entry + SLOT28_ENTRIES + 3, 0);
    }
}

/** 800266C0 PSO3_TCineCtrl_Dtor (24 instructions). Sets vtable, clears a global, runs base dtor, frees when flag > 0; returns self. */
void port_TCineCtrl_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], delete_flag = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = delete_flag;
    /* destructor body only runs for a non-null object */
    if (self) {
        g_w32(ctx, self + TOBJ_VTABLE, VTABLE_TCineCtrl);
        g_w32(ctx, G_TCINECTRL_INSTANCE, 0);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s32)(s16)delete_flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    /* return self, restore the callee-saved registers */
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80026720 PSO3_TCineCtrl_Ctor (25 instructions). Calls TObject ctor, sets vtable/fields and stores itself in the global. */
void port_TCineCtrl_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, g_u32(ctx, G_GAME_OBJ_ROOT_E));
    set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x7D08));
    g_w32(ctx, self + TOBJ_VTABLE, VTABLE_TCineCtrl);
    g_w32(ctx, self, g_u32(ctx, G_VTBL_PTR_TCINECTRL));
    write_f32(ctx, self + CINECTRL_FLOAT_A, ctx->fpr[0]);
    write_f32(ctx, self + CINECTRL_FLOAT_B, ctx->fpr[0]);
    g_w32(ctx, self + CINECTRL_WORD_24, 0);
    g_w32(ctx, self + CINECTRL_WORD_28, 0);
    g_w32(ctx, G_TCINECTRL_INSTANCE, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80031DE4 PSO3_DistXZSq_Thunk (26 instructions). Tests (XZ distance squared to a fixed point + f1^2) <= limit; returns 1/0. */
void port_DistXZSq_Thunk(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3];
    const double arg1 = ctx->fpr[1];
    const double saved_f31 = ctx->fpr[31], saved_ps1_f31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    port_save_fpr(ctx, sp + 0x10, 31);
    ctx->fpr[31] = arg1;
    if (g_u32(ctx, G_GAME_CAMERA_OBJ) != 0) {
        guest_call(ctx, PSO3_Vec3_DistXZSq_8009F360, arg3, G_GAME_SHADOW_LIGHT_ORIGIN /* lis -0x7fbd; addi 0x6168 */);
        fmadds_to_fpr(ctx, 1, 31, 31, 1);
        set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x7AD8));
        ctx->gpr[3] = (ctx->fpr[1] <= ctx->fpr[0]) ? 1 : 0;   /* fcmpo; cror eq=lt|eq; bne -> 0 */
    } else {
        ctx->gpr[3] = 0;
    }
    ctx->fpr[31] = saved_f31;
    ctx->ps1[31] = (float)saved_ps1_f31;
    port_frame_leave(ctx, 0x20);
}

/* TTask80438f98 fields (named in readability round 3). */
enum {
    TTASK_PROGRESS = 0x1C,   /* f32 fade progress, 0 at ctor, ramps up to a limit then runs TTASK_FUNC */
    TTASK_COLOR_R = 0x20,   /* u8 red of the strip colour (word at +0x20 is RGBA) */
    TTASK_COLOR_G = 0x21,   /* u8 green of the strip colour */
    TTASK_COLOR_B = 0x22,   /* u8 blue of the strip colour */
};

/** 8004BD2C PSO3_TTask80438f98_Ctor (24 instructions). Calls the object ctor thunk, sets vtable, float and byte flags, stores arg5 at +0x24. */
void port_TTask80438f98_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], owner_arg = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self; ctx->gpr[31] = owner_arg;
    guest_call(ctx, PSO3_Object_CtorThunk18, self, g_u32(ctx, G_GAME_OBJ_ROOT_E));
    set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x7690));
    g_w32(ctx, self + TOBJ_VTABLE, TTASK_VTABLE_80438F98 /* lis -0x7fbc; addi -0x7068 */);
    g_w32(ctx, self + TTASK_FUNC, owner_arg);
    write_f32(ctx, self + TTASK_PROGRESS, ctx->fpr[0]);
    g_w8(ctx, self + TTASK_COLOR_R, 0);
    g_w8(ctx, self + TTASK_COLOR_G, 0);
    g_w8(ctx, self + TTASK_COLOR_B, 0);
    /* return self, restore the callee-saved registers */
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8004D770 PSO3_Str_CopyN11 (24 instructions). Allocates a node (0x68 bytes), copies up to 0x20 chars of a string into it, sets kind 4 and owner. */
void port_Str_CopyN11(CPUState* ctx) {
    const u32 owner = ctx->gpr[3], text = ctx->gpr[4];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = owner;
    ctx->gpr[30] = text;
    u32 node = guest_call(ctx, PSO3_Heap_AllocFromViaThunk, 0x68);
    ctx->gpr[31] = node;
    if (node) {
        node = guest_call(ctx, PSO3_List_PushFront, node);
        ctx->gpr[31] = node;
    }
    guest_call(ctx, SDK_strncpy, node + STRNODE_TEXT, text, 0x20);
    g_w32(ctx, node + STRNODE_KIND, 4);
    g_w32(ctx, node + STRNODE_OWNER, owner);
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8004DF58 PSO3_Heap_FreeToViaThunk4Alt (26 instructions). Clears cached ptr if equal, updates counters from obj+0x38, optionally calls Heap_FreeToViaThunk4; returns self. */
void port_Heap_FreeToViaThunk4Alt(CPUState* ctx) {
    const u32 self = ctx->gpr[3], delete_flag = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (self != 0) {
        if (g_u32(ctx, G_ALT_CACHED_OBJ) == self) g_w32(ctx, G_ALT_CACHED_OBJ, 0);
        const u32 count = g_u32(ctx, G_ALT_OBJ_COUNT);
        const u32 field = g_u32(ctx, self + 0x38);
        g_w32(ctx, G_ALT_LAST_FIELD, field);
        g_w32(ctx, G_ALT_OBJ_COUNT, count - 1);
        if ((s16)delete_flag > 0) guest_call(ctx, PSO3_Heap_FreeToViaThunk4, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80067B1C PSO3_Clock_GetDayIndex_Thunk (23 instructions). If byte 1 of the object is 0x94, returns (float)(GetDayIndex()/4) else the default constant. */
void port_Clock_GetDayIndex_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - 0x73CC));
    if (g_u8(ctx, self + CLOCK_OBJ_KIND_BYTE) == CLOCK_KIND_DAYS) {
        const s32 day = (s32)guest_call(ctx, PSO3_Clock_GetDayIndex, self);
        const s32 quarter = day / 4;   /* srawi 2 + addze = divide toward zero */
        const u32 biased = (u32)quarter ^ 0x80000000u;
        ctx->gpr[3] = biased;
        g_w32(ctx, sp + STK_F64_HI, F64_INT_BIAS_HI);
        g_w32(ctx, sp + STK_F64_LO, biased);
        const double base = read_f64(ctx, F64_INT_BIAS_ADDR /* lis -0x7fc1; lfd -0x5c38 */);
        const double f0 = read_f64(ctx, sp + STK_F64_HI);
        ctx->fpr[0] = f0;
        set_fpr(ctx, 1, (float)(f0 - base));
    }
    port_frame_leave(ctx, 0x10);
}

/** 80076284 PSO3_Stats_IncrementCounter (24 instructions). Increments entry [idx] of one of two u32 counter tables, chosen by the current scene sub-state (0xF = first table). */
void port_Stats_IncrementCounter(CPUState* ctx) {
    const u32 idx = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = idx;
    const u32 sub = guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0);
    const u32 off = (idx << 2) & 0x0003FFFCu;   /* rlwinm 2, 14, 29 */
    u32 base, old;
    if ((s32)sub == 0xF) base = g_u32(ctx, G_STATS_TABLE_SCENE_F);
    else base = g_u32(ctx, G_STATS_TABLE_DEFAULT);
    old = g_u32(ctx, base + off);
    g_w32(ctx, base + off, old + 1);
    ctx->gpr[3] = old;
    ctx->gpr[4] = off;
    ctx->gpr[5] = base;
    ctx->gpr[0] = old + 1;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80093B18 PSO3_SysFree_Thunk3 (23 instructions). Destructor: destroys the arrays at +0x24 and +0, frees the object when flag > 0; returns self. */
void port_SysFree_Thunk3(CPUState* ctx) {
    const u32 self = ctx->gpr[3], delete_flag = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = delete_flag;
    if (self != 0) {
        guest_call(ctx, PSO3_Array_DestroyAndFree, self + 0x24, 0xFFFFFFFFu);
        guest_call(ctx, PSO3_Array_DestroyAndFree, self, 0xFFFFFFFFu);
        if ((s16)delete_flag > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    }
    /* return self, restore the callee-saved registers */
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800998F4 PSO3_TLOCBase_Ctor (23 instructions). Base ctor, sets vtable, inits sub-struct at +0x1c, sets UI flag, stores arg5 half; returns self. */
void port_TLOCBase_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg5;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, arg4, arg5);
    g_w32(ctx, self + TOBJ_VTABLE, LOCBASE_VTABLE /* lis -0x7fbc; addi 0x6ca8 */);
    guest_call(ctx, PSO3_Struct_InitFFFF2, self + TLOC_OWNER_SLOT);
    guest_call(ctx, PSO3_UIObject_SetFlag0x10_80018538, self);
    guest_call(ctx, PSO3_Object_SetHalf0J, self + TLOC_OWNER_SLOT, arg5);
    /* return self, restore the callee-saved registers */
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80099F64 PSO3_Struct_InitZeroed (28 instructions). Stores a float constant into several fields, zeroes two words, then runs three sub-initialisers. */
void port_Struct_InitZeroed(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const double f0 = g_f32(ctx, GUEST_R2 - 0x6E50);
    set_fpr(ctx, 0, f0);
    ctx->gpr[31] = self;
    write_f32(ctx, self + 0x24, f0);
    write_f32(ctx, self + 0x20, f0);
    write_f32(ctx, self + 0x1C, f0);
    write_f32(ctx, self + 0x28, f0);
    write_f32(ctx, self + 0x2C, f0);
    write_f32(ctx, self + 0x30, f0);
    g_w32(ctx, self + 0x34, 0);
    g_w32(ctx, self + 0x38, 0);
    write_f32(ctx, self + 0x3C, f0);
    write_f32(ctx, self + 0x18, f0);
    guest_call(ctx, PSO3_Object_Set4H, self, 0);
    guest_call(ctx, PSO3_Object_Clear0F, self + ARRAY11X8_ARRAY);
    guest_call(ctx, PSO3_Object_Clear0E, self + ARRAY11X8_SUB_9C);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8009D50C PSO3_TLockOnCursor_CandidateArray11_Dtor (23 instructions). If non-null destroys the 11 x 0xC array at +4, frees when arg4 > 0; returns self. */
void port_TLockOnCursor_CandidateArray11_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], delete_flag = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self; ctx->gpr[31] = delete_flag;
    if (self != 0) {
        guest_call(ctx, SDK___destroy_arr, self + CANDARR11_ARRAY, PSO3_TLockOnCursor_CandidateSub_Dtor /* lis -0x7ff6; addi -0x2a98 */, CANDARR11_ELEM_SIZE, CANDARR11_COUNT);
        if ((s16)delete_flag > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    }
    /* return self, restore the callee-saved registers */
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8009D900 PSO3_TLockOnCursor_CandidateList4_Ctor (25 instructions). Constructs the candidate list: array of 4 elements of size 4 at +8, then sets fields via helpers; returns self. */
void port_TLockOnCursor_CandidateList4_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Struct_Clear2WordsH, self);
    guest_call(ctx, SDK___construct_array, self + CANDLIST4_ARRAY, PSO3_Struct_Clear2Halfs /* lis -0x7ff6; addi -0x60ac */, 0, CANDLIST4_ELEM_SIZE, CANDLIST4_COUNT);
    guest_call(ctx, PSO3_Object_Set0G, self, 4);
    guest_call(ctx, PSO3_Object_Set4G, self, self + CANDLIST4_ARRAY);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8009E5B4 PSO3_Array200_RemoveByValue (28 instructions). Finds value in the 0x200-word array at +0x1C, shifts the tail down until a zero entry; returns the index (0x200 if absent). */
void port_Array200_RemoveByValue(CPUState* ctx) {
    const u32 base = ctx->gpr[3], value = ctx->gpr[4];
    u32 p = base + ARR200_FIRST;
    u32 idx = 0;
    for (u32 n = 0; n < ARR200_COUNT; n++) {
        if (g_u32(ctx, p) == value) {
            u32 dst = p;
            const u32 slot = p + 4;     /* r5, never advanced in the shift loop */
            u32 src = slot;
            const u32 count = ARR200_COUNT - idx;
            for (u32 k = 0; k < count; k++) {
                const u32 v = g_u32(ctx, src);
                src += 4;
                g_w32(ctx, dst, v);
                dst += 4;
                if (g_u32(ctx, dst) == 0) { ctx->gpr[3] = idx; return; }   /* lwzu; beqlr */
            }
            g_w32(ctx, slot, 0);
            ctx->gpr[3] = idx;
            return;
        }
        p += 4;
        idx++;
    }
    ctx->gpr[3] = ARR200_COUNT;   /* not found */
}

/** 8009F770 PSO3_DateTime_Get (26 instructions). Fetches the calendar time into a stack buffer and copies year (u16) and six bytes to dest. */
void port_DateTime_Get(CPUState* ctx) {
    const u32 dest = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = dest;
    guest_call(ctx, PSO3_GetCalendarTime, sp + STK_CALTIME);
    g_w16(ctx, dest, g_u16(ctx, sp + STK_CALTIME));
    g_w8(ctx, dest + 2, g_u8(ctx, sp + STK_CALTIME + 2));
    g_w8(ctx, dest + 3, g_u8(ctx, sp + STK_CALTIME + 3));
    g_w8(ctx, dest + 4, g_u8(ctx, sp + STK_CALTIME + 4));
    g_w8(ctx, dest + 5, g_u8(ctx, sp + STK_CALTIME + 5));
    g_w8(ctx, dest + 6, g_u8(ctx, sp + STK_CALTIME + 6));
    g_w8(ctx, dest + 7, g_u8(ctx, sp + STK_CALTIME + 7));
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8009FAE0 PSO3_Vec3_AnyComponentBad (25 instructions). Returns 1 if any of the three floats at arg3 is Inf/NaN (checked in order x,y,z), else 0. */
void port_Vec3_AnyComponentBad(CPUState* ctx) {
    const u32 vec = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 bad = 0;
    ctx->gpr[30] = vec; ctx->gpr[31] = 0;
    set_fpr(ctx, 1, g_f32(ctx, vec));
    if (guest_call(ctx, PSO3_TCameraCtrl_IsInfOrNan, vec) != 0) bad = 1;
    else {
        set_fpr(ctx, 1, g_f32(ctx, vec + VEC3_Y));
        if (guest_call(ctx, PSO3_TCameraCtrl_IsInfOrNan, vec) != 0) bad = 1;
        else {
            set_fpr(ctx, 1, g_f32(ctx, vec + VEC3_Z));
            if (guest_call(ctx, PSO3_TCameraCtrl_IsInfOrNan, vec) != 0) bad = 1;
        }
    }
    ctx->gpr[3] = bad & 0xFF;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800B00B8 PSO3_Bits32_Test_Thunk (24 instructions). If Mask_TestSubset passes, tests bit (arg5&0xffff) in word arg4 of the array at +0x9c; else 0. */
void port_Bits32_Test_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    ctx->gpr[30] = arg4;
    ctx->gpr[31] = arg5;
    if (guest_call(ctx, PSO3_Mask_TestSubset, self, arg4, arg5) != 0) {
        const u32 base = g_u32(ctx, self + TOBJ_BUF_9C);
        const u32 sh = arg5 & 0xFFFFu;
        const u32 mask = (sh & 0x20) ? 0u : (1u << (sh & 0x1F)); /* slw */
        guest_call(ctx, PSO3_Bits32_Test_8001968C, base + (arg4 << 2), mask, base);
    } else {
        ctx->gpr[3] = 0;
    }
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 800B10C8 PSO3_Vec3_Copy_ThunkD (26 instructions). Copies vec at arg4+0x1c into a local 4-float temp (w=const, [3]=arg4[3]); if arg5 non-null passes temp to Struct10_CopyWordsFloat and returns 1, else 0. */
void port_Vec3_Copy_ThunkD(CPUState* ctx) {
    const u32 src = ctx->gpr[4], dst = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[30] = src; ctx->gpr[31] = dst;
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + STK_VEC_TEMP, src + 0x1C);
    set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x6CF0));
    write_f32(ctx, sp + STK_VEC_TEMP_W, ctx->fpr[0]);
    set_fpr(ctx, 0, g_f32(ctx, src + 0xC));
    write_f32(ctx, sp + STK_VEC_TEMP_3, ctx->fpr[0]);
    if (dst != 0) {
        guest_call(ctx, PSO3_Struct10_CopyWordsFloat, dst, sp + STK_VEC_TEMP);
        ctx->gpr[3] = 1;
    } else {
        ctx->gpr[3] = 0;
    }
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 800B26F4 PSO3_TObj_FreeBuffers9C (24 instructions). Deletes buffer at +0x9C (pointer - 0x10) and buffer at +0xA4, clearing both slots. */
void port_TObj_FreeBuffers9C(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    ctx->gpr[3] = g_u32(ctx, self + TOBJ_BUF_9C);
    if (ctx->gpr[3]) {
        guest_call(ctx, PSO3_OperatorDelete_800A546C, ctx->gpr[3] - 0x10 /* pointer is 0x10 past the allocation start */);
        g_w32(ctx, self + TOBJ_BUF_9C, 0);
    }
    ctx->gpr[3] = g_u32(ctx, self + TOBJ_BUF_A4);
    if (ctx->gpr[3]) {
        guest_call(ctx, PSO3_OperatorDelete_800A546C, ctx->gpr[3]);
        g_w32(ctx, self + TOBJ_BUF_A4, 0);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* ConstructArray fields (named in readability round 3). */
enum {
    ARRAYOBJ_VTABLE = 0x24,   /* u32 vtable-like pointer set by the base ctor */
};

/** 800EB744 PSO3_ConstructArray_Thunk (23 instructions). Stores a vtable-like pointer at +0x24, constructs an array of 8-byte elements at +4, clears +0; returns self. */
void port_ConstructArray_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    g_w32(ctx, self + ARRAYOBJ_VTABLE, TOBJPLAYER_ARR_VTABLE /* lis -0x7fbb; addi 0xfec */);
    guest_call(ctx, SDK___construct_array, self + 4, PSO3_TObjPlayer_SetZero /* lis -0x7ff3; addi 0x5c38 */, 0, 4, 8);
    g_w32(ctx, self, 0);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800EF918 PSO3_U8_IsNotFF_ThunkC (23 instructions). Returns a if a is not 0xFF, else the smaller (low byte, unsigned) of a and b. */
void port_U8_IsNotFF_ThunkC(CPUState* ctx) {
    const u32 a = ctx->gpr[4], b = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = a;
    ctx->gpr[31] = b;
    if ((s32)guest_call(ctx, PSO3_U8_IsNotFF, a) != 0) {
        ctx->gpr[3] = a;
    } else {
        ctx->gpr[3] = a;
        if ((a & 0xFF) > (b & 0xFF)) ctx->gpr[3] = b;
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800F52C0 PSO3_Array_DestroyAndFreeB (23 instructions). If self: destroys array at +0x10 (count 0x43c, elem size 0xc), frees self when arg4>0; returns self. */
void port_Array_DestroyAndFreeB(CPUState* ctx) {
    const u32 self = ctx->gpr[3], delete_flag = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = delete_flag;
    if (self != 0) {
        guest_call(ctx, SDK___destroy_arr, self + ARRAYB_ARRAY, PSO3_SysFree_Thunk11 /* lis -0x7ff7; addi 0x3a78 */, ARRAYB_COUNT, ARRAYB_ELEM_SIZE);
        if ((s16)delete_flag > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    }
    /* return self, restore the callee-saved registers */
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801113B8 PSO3_Heap_FreeTo_Thunk3 (23 instructions). Walks an 18-entry pointer table backwards, freeing and zeroing each non-null entry. */
void port_Heap_FreeTo_Thunk3(CPUState* ctx) {
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 table = FREE_TABLE_A; /* lis -0x7fb6; addi 0x7b98 */
    u32 result = G_TEXT_MARKUP_BUFFER_HI; /* lis r3, -0x7fb6 (r3 at exit if no call happens) */
    s32 count = FREE_TABLE_LAST_INDEX;
    u32 off = FREE_TABLE_LAST_OFFSET;
    ctx->gpr[29] = table;
    ctx->gpr[30] = 0;
    for (;;) {
        ctx->gpr[28] = (u32)count;
        ctx->gpr[31] = off;
        const u32 item = g_u32(ctx, table + off);
        if (item) {
            const u32 heap = g_u32(ctx, G_FREE_TABLE_A_HEAP);
            result = guest_call(ctx, PSO3_Heap_FreeTo, heap, item);
            g_w32(ctx, table + off, 0);
        }
        count--;
        off -= 4;
        if (count < 0) break;
    }
    ctx->gpr[3] = result;
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80120FA4 PSO3_Heap_FreeTo_Thunk2 (23 instructions). Walks the 18 pointers at 0x804A7E10 (offset 0x44 down to 0), frees each non-null via Heap_FreeTo and zeroes the slot. */
void port_Heap_FreeTo_Thunk2(CPUState* ctx) {
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 table = FREE_TABLE_B; /* lis -0x7fb6; addi 0x7e10 */
    s32 count = FREE_TABLE_LAST_INDEX;
    u32 off = FREE_TABLE_LAST_OFFSET;
    ctx->gpr[3] = G_TEXT_MARKUP_BUFFER_HI; /* lis -0x7fb6 */
    ctx->gpr[28] = count; ctx->gpr[29] = table; ctx->gpr[30] = 0; ctx->gpr[31] = off;
    do {
        const u32 ptr = g_u32(ctx, table + off);
        ctx->gpr[4] = ptr;
        if (ptr != 0) {
            ctx->gpr[3] = g_u32(ctx, G_FREE_TABLE_B_HEAP);
            guest_call(ctx, PSO3_Heap_FreeTo, ctx->gpr[3], ptr);
            g_w32(ctx, table + off, 0);
        }
        count -= 1;
        off -= 4;
    } while (count >= 0);
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80151638 PSO3_TWindowBreakIn_Ctor (24 instructions). Gets widget pos 0xB2, calls TWindowEntryBase ctor, sets vtable and a global-derived word; returns self. */
void port_TWindowBreakIn_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const u32 pos = guest_call(ctx, PSO3_UiLayout_GetWidgetPos, 0xB2);
    guest_call(ctx, PSO3_TWindowEntryBase_Ctor, self, G_TWINDOWBREAKIN_ENTRY_DESC /* lis -0x7fba; addi -0x57f0 */, 4, pos);
    g_w32(ctx, self + TOBJ_VTABLE, VTABLE_TWindowBreakIn);
    g_w32(ctx, self, g_u32(ctx, G_TWINDOWBREAKIN_CLASS_NAME_PTR));
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801570F8 PSO3_TWindowCtrlClipOut_Dtor (24 instructions). Resets the vtable, clears a global, runs the base dtor and frees the object when the delete flag is positive; returns self. */
void port_TWindowCtrlClipOut_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], delete_flag = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = delete_flag;
    /* destructor body only runs for a non-null object */
    if (self) {
        g_w32(ctx, self + TOBJ_VTABLE, VTABLE_TWindowCtrlClipOut);
        g_w32(ctx, G_TWINDOWCTRLCLIPOUT_INST, 0);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        /* delete flag > 0 (low halfword): also free the object memory */
        if ((s16)delete_flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    /* return self, restore the callee-saved registers */
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801571C8 PSO3_TWindowCtrlSub_Dtor (24 instructions). Sets vtable, clears a global, runs base dtor, frees when flag > 0; returns self. */
void port_TWindowCtrlSub_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], delete_flag = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = delete_flag;
    if (self != 0) {
        g_w32(ctx, self + TOBJ_VTABLE, VTABLE_TWindowCtrlSub);
        g_w32(ctx, G_TWINDOWCTRLSUB_INST, 0);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        /* delete flag > 0 (low halfword): also free the object memory */
        if ((s16)delete_flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    /* return self, restore the callee-saved registers */
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8015730C PSO3_TWindowCtrlScreen_Dtor (24 instructions). If self: sets vtable, clears singleton ptr, base dtor, frees when arg4>0; returns self. */
void port_TWindowCtrlScreen_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], delete_flag = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = delete_flag;
    if (self != 0) {
        g_w32(ctx, self + TOBJ_VTABLE, VTABLE_TWindowCtrlScreen);
        g_w32(ctx, G_TWINDOWCTRLSCREEN_INST, 0);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        /* delete flag > 0 (low halfword): also free the object memory */
        if ((s16)delete_flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    /* return self, restore the callee-saved registers */
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801741E4 PSO3_InitKeyShortcuts (26 instructions). Copies 19 halfwords from the table at 0x803F34E8 to the object at r3, via a stack temp at sp+8. */
void port_InitKeyShortcuts(CPUState* ctx) {
    const u32 dest = ctx->gpr[3];
    /* the original has a frame but never stores LR (no mflr), so port_frame_enter (which writes LR) is not used */
    const u32 caller_sp = ctx->gpr[1], sp = caller_sp - 0x30;
    g_w32(ctx, sp, caller_sp);
    ctx->gpr[1] = sp;
    const u32 table = KEYSHORTCUT_TABLE;   /* lis -0x7fc1; addi 0x34e8 */
    for (u32 j = 0; j < 8; j++) g_w32(ctx, sp + KEYSC_STK_TEMP + 4 * j, g_u32(ctx, table + 4 * j));
    g_w32(ctx, sp + KEYSC_STK_WORD_8, g_u32(ctx, table + KEYSC_TABLE_WORD_8));
    g_w16(ctx, sp + KEYSC_STK_HALF_9, g_u16(ctx, table + KEYSC_TABLE_HALF_9));
    for (u32 off = 0; off < KEYSC_BYTES; off += 2) g_w16(ctx, dest + off, (u16)g_s16(ctx, sp + KEYSC_STK_TEMP + off));
    ctx->gpr[1] = caller_sp;
    /* CHECK: no LR word written to the caller frame, matching the original; r0/r4-r7 temporaries not mirrored */
}

/** 8018602C PSO3_SysInit_ChrCrBufferB_Term (25 instructions). If the init flag is set, frees the buffer pointer and clears eight words of a table. */
void port_SysInit_ChrCrBufferB_Term(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    if (g_u32(ctx, G_CHCR_INIT_FLAG) != 0) {
        u32 buf = g_u32(ctx, G_CHCR_BUFFER_B);
        ctx->gpr[3] = buf;
        if (buf != 0) {
            guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, buf);
            g_w32(ctx, G_CHCR_BUFFER_B, 0);
        }
        const u32 table = CHCR_BUFFER_TABLE; /* lis -0x7fb5; addi -0x3500 */
        u32 off = 0;
        for (int i = 0; i < 8; i++) {
            g_w32(ctx, table + off, 0);
            off += 4;
        }
        ctx->gpr[3] = off;
        ctx->gpr[4] = table;
        ctx->gpr[5] = 0;
    }
    port_frame_leave(ctx, 0x10);
}

/** 8018B8CC PSO3_TObjCMProportion_Ctor (27 instructions). Runs the TObject ctor, sets vtable, copies two globals, flags and a float, calls SetGlobal745C(9); returns self. */
void port_TObjCMProportion_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self);
    g_w32(ctx, self + TOBJ_VTABLE, VTABLE_TObjCMProportion);
    const double f0 = g_f32(ctx, GUEST_R2 - 0x56B4);
    set_fpr(ctx, 0, f0);
    g_w32(ctx, self, g_u32(ctx, G_CLASSNAME_TOBJCMPROPORTION));
    g_w32(ctx, self + PROP_RECORD, g_u32(ctx, G_CHCR_OBJECT_STATE));
    g_w32(ctx, self + PROP_STARTED, 0);
    g_w32(ctx, self + PROP_ACTIVE, 1);
    write_f32(ctx, self + PROP_ALPHA, f0);
    ctx->gpr[4] = 0;
    guest_call(ctx, PSO3_ChCr_SetGlobal745C, 9, 0);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8018C028 PSO3_TObjCMAutoMkData_Ctor (29 instructions). Base ctor, sets vtable and globals, copies a Vec2, stores a float, calls SetGlobal745C(0xB); returns self. */
void port_TObjCMAutoMkData_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self);
    g_w32(ctx, self + TOBJ_VTABLE, VTABLE_TObjCMAutoMkData);
    g_w32(ctx, self, g_u32(ctx, G_CLASSNAME_TOBJCMAUTOMKDATA));
    g_w32(ctx, self + AUTOMK_RECORD, g_u32(ctx, G_CHCR_OBJECT_STATE));
    guest_call(ctx, PSO3_Vec2_Copy_8002AE98, self + AUTOMK_TARGET_PROP_A, g_u32(ctx, self + AUTOMK_RECORD) + AUTOREC_PROP_A);
    write_f32(ctx, self + AUTOMK_ALPHA, g_f32(ctx, GUEST_R2 - 0x56B4));
    g_w32(ctx, self + AUTOMK_STATE, 0);
    guest_call(ctx, PSO3_ChCr_SetGlobal745C, 0xB);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8018F98C PSO3_Table_ApplySeven (24 instructions). Calls CopyWordTwoFloats for 7 consecutive 0xC-byte entries with a fixed source, then stores a float global. */
void port_Table_ApplySeven(CPUState* ctx) {
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    u32 dst = PROPORTION_TABLE; /* lis -0x7fb3; addi 0x4c50 */
    const u32 src = PROPORTION_SRC; /* lis -0x7fc0; addi 0x7e5c */
    ctx->gpr[31] = src;
    for (s32 i = 0; i < 7; i++) {
        ctx->gpr[29] = (u32)i;
        ctx->gpr[30] = dst;
        guest_call(ctx, PSO3_Struct_CopyWordTwoFloats, dst, src);
        dst += 0xC;
    }
    write_f32(ctx, G_ICON_ACCUM, g_f32(ctx, GUEST_R2 - 0x5510));
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80190324 PSO3_TChCrEffTag_Ctor (25 instructions). Runs TObject ctor, sets vtable, copies a global into +0, initialises fields; returns self. */
void port_TChCrEffTag_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self);
    ctx->gpr[3] = VTABLE_TChCrEffTag;   /* lis -0x7fba; addi 0x5880 */
    ctx->gpr[4] = 0xFFFFFFFFu;
    set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x54CC));
    g_w32(ctx, self + TOBJ_VTABLE, VTABLE_TChCrEffTag);
    ctx->gpr[5] = g_u32(ctx, G_CLASSNAME_TCHCREFFTAG);
    g_w32(ctx, self, ctx->gpr[5]);
    g_w32(ctx, self + EFFTAG_INDEX, 0xFFFFFFFFu);
    g_w32(ctx, G_CHCR_SELECTION_8057AAC4, 0xFFFFFFFFu);
    g_w32(ctx, self + EFFTAG_CHILD, 0);
    write_f32(ctx, self + EFFTAG_TARGET, ctx->fpr[0]);
    write_f32(ctx, self + EFFTAG_VALUE, ctx->fpr[0]);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8019CCE8 PSO3_Record_Fill14AndMaybeZero (23 instructions). Fills 0x14 bytes at buf with Global_ReturnFF() results; if flags & 0x80, zeroes the first byte. */
void port_Record_Fill14AndMaybeZero(CPUState* ctx) {
    const u32 flags = ctx->gpr[3], buf = ctx->gpr[4];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = buf;
    ctx->gpr[28] = flags;
    ctx->gpr[31] = 0;
    ctx->gpr[30] = buf;
    do {
        guest_call(ctx, PSO3_Global_ReturnFF, ctx->gpr[3], ctx->gpr[4]);
        ctx->gpr[31]++;
        g_w8(ctx, ctx->gpr[30], (u8)ctx->gpr[3]);
        ctx->gpr[30]++;
    } while ((s32)ctx->gpr[31] < 0x14);
    if (flags & 0x80) {
        ctx->gpr[0] = 0;
        g_w8(ctx, buf, 0);
    }
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 801A0668 PSO3_TAdFadeGC_Ctor (26 instructions). Base ctor, sets vtable and fields, then SetMode(self, mode); returns self. */
void port_TAdFadeGC_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg5;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, arg4, arg5);
    set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x5180));
    g_w32(ctx, self + TOBJ_VTABLE, VTABLE_TAdFadeGC);
    g_w32(ctx, self + 0x00, g_u32(ctx, G_CLASSNAME_TADFADEGC));
    g_w32(ctx, self + ADFADE_TICKS, 0xFFFFFFFFu);
    g_w32(ctx, self + ADFADE_VALUE, g_u32(ctx, GUEST_R2 - 0x5180));
    g_w32(ctx, self + ADFADE_STATE, arg5);
    guest_call(ctx, PSO3_TAdFadeGC_SetMode, self, g_u32(ctx, self + ADFADE_STATE));
    /* return self, restore the callee-saved registers */
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* TAdTimeSetGC fields (named in readability round 3). */
enum {
    TIMESET_CARD_CHECKED = 0x20,   /* s32 1 once the memory card operation finished (0 at Init) */
};

/** 801A7A4C PSO3_TAdTimeSetGC_UpdateC (25 instructions). If memcard op state is 0: sets +0x20=1 and SetState(self, +0x44 ? 0 : 3). */
void port_TAdTimeSetGC_UpdateC(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const u32 state = guest_call(ctx, PSO3_MemCard_GetOpState);
    if (state != 0) {
        ctx->gpr[3] = state;
    } else {
        g_w32(ctx, self + TIMESET_CARD_CHECKED, 1);
        if (g_u32(ctx, self + TIMESET_CARD_STATUS) == 0) guest_call(ctx, PSO3_TAdTimeSetGC_SetState, self, 3);
        else guest_call(ctx, PSO3_TAdTimeSetGC_SetState, self, 0);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801ACFD4 PSO3_Popup_CreateYesNoWithMenuCursor (26 instructions). Creates a yes/no window, sets its text (string 0xE/0x1D), sets menu cursor 1; returns the window. */
void port_Popup_CreateYesNoWithMenuCursor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = arg4;
    const u32 win = guest_call(ctx, PSO3_TWindowMessageYesNo_Create, self, arg5);
    ctx->gpr[31] = win;
    const u32 text = guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0xE, 0x1D);
    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - 0x507C));
    guest_call(ctx, PSO3_Popup_CreateYesNo0, win, text, arg4);
    guest_call(ctx, PSO3_TWindowSub_SetMenuCursor, win, 1);
    ctx->gpr[3] = win;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801B89FC PSO3_TAdGuideButtonGC_Dtor (28 instructions). If self: sets vtable, clears singleton if set, base dtor, frees when arg4>0; returns self. */
void port_TAdGuideButtonGC_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], delete_flag = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = delete_flag;
    if (self != 0) {
        g_w32(ctx, self + TOBJ_VTABLE, VTABLE_TAdGuideButtonGC);
        if (g_u32(ctx, G_TADGUIDEBUTTON_INST) != 0) g_w32(ctx, G_TADGUIDEBUTTON_INST, 0);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        /* delete flag > 0 (low halfword): also free the object memory */
        if ((s16)delete_flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    /* return self, restore the callee-saved registers */
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* SELOBJ fields (named in readability round 3). */
enum {
    SELOBJ_STATE = 0x24,   /* u32 selection state; 2 = SELOBJ_VALUE valid, set to 1 when skipped */
};

/** 801B9FC0 PSO3_SE_Play_Thunk2 (24 instructions). If +0x24 and +0x3c are both 0, plays SE 0x51421 and sets +0x24 = 1. */
void port_SE_Play_Thunk2(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (g_s32(ctx, self + SELOBJ_STATE) == 0 && g_s32(ctx, self + 0x3C) == 0) {
        guest_call(ctx, PSO3_SE_Play_80130608, SOUND_EFFECT_CHOICE /* lis 5; addi 0x1421 */, 0, 0, 0);
        g_w32(ctx, self + SELOBJ_STATE, 1);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801BA14C PSO3_TChoiceMenu_Update (24 instructions). Dispatches on state at +0x24 (0 = EmptyStub, 1 = UpdateChoice), then increments the counter at +0x38; returns the old counter. */
void port_TChoiceMenu_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const s32 state = (s32)g_u32(ctx, self + CHOICEMENU_STATE);
    if (state == 1) guest_call(ctx, PSO3_TChoiceMenu_UpdateChoice, self);
    else if (state == 0) guest_call(ctx, PSO3_TChoiceMenu_EmptyStub, self);
    const u32 counter = g_u32(ctx, self + CHOICEMENU_COUNTER);
    ctx->gpr[3] = counter;
    g_w32(ctx, self + CHOICEMENU_COUNTER, counter + 1);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801BA1AC PSO3_TChoiceMenu_Dtor (29 instructions). If non-null: set vtable, mark child at +0x40 for delete and clear it, call TObject dtor, free when arg4 > 0; returns self. */
void port_TChoiceMenu_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], delete_flag = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self; ctx->gpr[31] = delete_flag;
    if (self != 0) {
        g_w32(ctx, self + TOBJ_VTABLE, CHOICEMENU_VTABLE /* lis -0x7fb9; addi -0x6440 */);
        const u32 child = g_u32(ctx, self + CHOICEMENU_CHILD);
        if (child != 0) {
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, child);
            g_w32(ctx, self + CHOICEMENU_CHILD, 0);
        }
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        /* delete flag > 0 (low halfword): also free the object memory */
        if ((s16)delete_flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    /* return self, restore the callee-saved registers */
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802C7420 PSO3_Object_CreateWithCtorBig (24 instructions). Singleton create: if the global slot is empty, allocates 0x1C bytes, runs TObject ctor(arg) and stores it; returns the object (0 if the slot was already set). */
void port_Object_CreateWithCtorBig(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = arg;
    if (g_u32(ctx, G_CREATE_SINGLETON) != 0) {
        ctx->gpr[3] = 0;
    } else {
        const u32 mem = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x1C);
        u32 obj = mem;
        if (mem != 0) obj = guest_call(ctx, PSO3_TObject_Ctor_80134A60, mem, arg);
        g_w32(ctx, G_CREATE_SINGLETON, obj);
        ctx->gpr[3] = obj;
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802DCFB8 PSO3_TCCAdAeSinglePlyFileSelect_Dtor (24 instructions). If self: sets vtable, clears singleton ptr, base dtor, frees when arg4>0; returns self. */
void port_TCCAdAeSinglePlyFileSelect_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], delete_flag = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = delete_flag;
    if (self != 0) {
        g_w32(ctx, self + TOBJ_VTABLE, VTABLE_TCCAdAeSinglePlyFileSelect);
        g_w32(ctx, G_TCCADAESINGLEPLY_INST, 0);
        guest_call(ctx, PSO3_TCCMenuSeqBase_Dtor, self, 0);
        /* delete flag > 0 (low halfword): also free the object memory */
        if ((s16)delete_flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    /* return self, restore the callee-saved registers */
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802E4FB0 PSO3_MemPool_FreeAligned (24 instructions). Pops entries (count at +4) off a pool while the aligned entry size still fits above the minimum at +8. */
void port_MemPool_FreeAligned(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (g_u32(ctx, self + MEMPOOL_TABLE) == 0) return;
    while ((s32)g_u32(ctx, self + MEMPOOL_COUNT) > 0) {
        const u32 count = g_u32(ctx, self + MEMPOOL_COUNT);
        const u32 table = g_u32(ctx, self + MEMPOOL_TABLE);
        const u32 cur = g_u32(ctx, self + MEMPOOL_CUR);
        const u32 minimum = g_u32(ctx, self + MEMPOOL_MIN);
        u32 size = g_u32(ctx, table + count * MEMPOOL_ENTRY_STRIDE - 8);
        size = (size + 0x1F) & 0xFFFFFFE0u;
        const u32 next = cur - size;
        if (next < minimum) return;
        g_w32(ctx, self + MEMPOOL_CUR, next);
        g_w32(ctx, self + MEMPOOL_COUNT, g_u32(ctx, self + MEMPOOL_COUNT) - 1);
    }
}

/** 802F857C PSO3_TCCAeOptionBack_Dtor (22 instructions). Sets vtable, runs base dtor, frees when flag > 0; returns self. */
void port_TCCAeOptionBack_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], delete_flag = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = delete_flag;
    if (self != 0) {
        g_w32(ctx, self + TOBJ_VTABLE, VTABLE_TCCAeOptionBack);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        /* delete flag > 0 (low halfword): also free the object memory */
        if ((s16)delete_flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    /* return self, restore the callee-saved registers */
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8030EA20 PSO3_TObjCityMoji_Dtor (22 instructions). If self: sets vtable, field-base dtor, frees when arg4>0; returns self. */
void port_TObjCityMoji_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], delete_flag = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = delete_flag;
    if (self != 0) {
        g_w32(ctx, self + TOBJ_VTABLE, VTABLE_TObjCityMoji);
        guest_call(ctx, PSO3_TObjFieldBase_Dtor, self, 0);
        /* delete flag > 0 (low halfword): also free the object memory */
        if ((s16)delete_flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    /* return self, restore the callee-saved registers */
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80311400 PSO3_OperatorDelete_Thunk5 (22 instructions). Zeroes four words at 0x804F7150, then deletes and clears the pointer at r13-0x3A68 if set. */
void port_OperatorDelete_Thunk5(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 base = OPDEL_ZERO_BLOCK; /* lis -0x7fb1; addi 0x7150 */
    for (u32 i = 0; i < 4; i++) g_w32(ctx, base + i * 4, 0);
    ctx->gpr[3] = g_u32(ctx, G_OPDEL_POINTER);
    if (ctx->gpr[3]) {
        guest_call(ctx, PSO3_OperatorDelete_800A546C, ctx->gpr[3]);
        g_w32(ctx, G_OPDEL_POINTER, 0);
    }
    port_frame_leave(ctx, 0x10);
}
