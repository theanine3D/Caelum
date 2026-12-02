/* Hot-function batch124 (2026-11-27 recordings audit): next 50 functions of the list (earlier-audit leftovers first, by calls) (pso_ep3_ports_batch124.md). */
#include "port.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* helper from draft 1 */
static void h124_g1_copy_loop(CPUState* ctx, u32 dst, u32 src, u32 start, u32 count) {
    u32 d = dst + start, s = src + start;
    for (u32 i = 0; i < count; i++) {
        const u32 a = g_u32(ctx, s + 4);
        s += 8;
        const u32 b = g_u32(ctx, s);
        g_w32(ctx, d + 4, a);
        d += 8;
        g_w32(ctx, d, b);
    }
}

/* ---- Names for object fields, stack slots and constant-pool entries used below (names only, values unchanged) ---- */

/* Every TObject-derived UI object: +0x00 class word, +0x18 vtable pointer. */
enum {
    UIOBJ_CLASS_WORD = 0x00,
    UIOBJ_VTABLE = 0x18,
};

/* Names shared with other port files (same value, same class). */
enum {
    OBJ_SUB = 0x1C,                 /* embedded sub-object / field block of the object (initialised by Object_InitFields54) */
    AENODE_BASE_OBJ = 0x14,         /* TCardAeNode: offset of the embedded base object (the sub-object destructor thunk subtracts it) */
    BOMA_TABLE_KEYTRACKS_B = 0x18,  /* 6-word tables at G_BOMA_KEYTRACKS_A: +0x18 key tracks of motion 4 (= G_BOMA_KEYTRACKS_B) */
    BOMA_TABLE_MODELS = 0x30        /* ... +0x30 per-variant models (= G_BOMA_MODEL_TABLE) */
};

/* Small-data globals (r13 + offset). */
#define MC_CARD_OBJ G_MC_CARD_OBJ   /* card/slot object (+0x11C channel s8, +0x128 cached system id) */
#define GLOBAL_THINKING_INSTANCE SMALL_DATA(-0x4460)
#define GLOBAL_OBJ305D10 SMALL_DATA(-0x3AD8)
#define NET_OBJECT G_NET_OBJECT   /* the network object (0 = offline) */
#define SESSION_MODE G_SESSION_MODE   /* current session sub-mode (screen id) */
#define SESSION_STATE G_SESSION_STATE

/* Vec3Grid object (port_Vec3Grid_Alloc). */
enum {
    GRID_CELLS = 0x00,         /* buffer of 12-byte cells (3 floats each) */
    GRID_ROW_STRIDE = 0x04,
    GRID_COUNT = 0x08,         /* integer cell count in one direction */
    GRID_MIN = 0x0C,           /* f32 lower bound, later scaled back by the cell size */
    GRID_MAX = 0x10,           /* f32 upper bound, later scaled back by the cell size */
    GRID_CELL_SIZE = 0x14,     /* f32 */
    GRID_STK_FCTIW_HI = 0x08,  /* sp slot: fctiw result, high word */
    GRID_STK_FCTIW_LO = 0x0C,  /* sp slot: fctiw result, low word (the integer) */
    GRID_CELL_BYTES = 12,
    GRID_POOL_BIAS = 0x78F8,   /* CONST_POOL_BELOW: f32 1.0, added to (max - min) before the integer conversion */
    GRID_POOL_FILL = 0x78FC    /* CONST_POOL_BELOW: f32 0.0, initial value of every cell float */
};

/* TItemLockCountCtrl / TAdAgreementBaseGC. */
enum {
    LOCKCTRL_BUFFER = 0x20,    /* buffer freed by the destructor */
    AGREEMENT_UI_A = 0x2C,     /* UI object, marked for delete by the destructor */
    AGREEMENT_UI_B = 0x30      /* UI object, marked for delete by the destructor */
};

/* Stack record (kind 0x2D) built by Sub6x2D_DoneTalking / TObj_GetU16_1C_Thunk3. */
enum {
    REC2D_STK_RECORD = 0x08,   /* sp slot: start of the record */
    REC2D_STK_VALUE16 = 0x0A   /* sp slot: 16-bit field at record +2 (player slot / value) */
};

/* Memory-card manager (port_MemCard_CheckAndOpen). */
enum {
    CARDMGR_FLAG_BYTE = 0x11C,
    CARDMGR_SYSTEM_WORD = 0x128,
    CARDCHK_STK_SYSTEM_WORD = 0x08   /* sp slot: word read from the system file */
};

/* Records at 0x804563B8 (TMedicalCenterMes_ClearSlotsB_Thunk): 14 records of 20 bytes. */
#define MEDCENTER_CALLBACK_RECORDS G_U16_VALIDATORS
#define MEDCENTER_CLEARED_WORDS G_MEDCENTER_CLEARED_WORDS
enum {
    MEDCENTER_RECORD_SIZE = 0x14,
    MEDCENTER_RECORD_CALLBACK = 0x04
};

/* 2 x 4 table at 0x80466B58 (TAdChrSelPlyPlateGC_FindFirstFreeCell). */
#define PLATE_CELL_TABLE G_PLATE_GRID_TABLE
enum {
    PLATE_ROW_STRIDE = 0x14,
    PLATE_COLUMN_STRIDE = 4
};

/* Sorted 16-record table at 0x804D5100 (SortedRecord16_*). Record: +0 s16 key (0 = empty), kind, f32 values... */
#define SORTED_RECORD_TABLE G_SORTED_RECORD_TABLE
enum {
    SREC_SIZE = 0x24,
    SREC_COUNT = 0x10,
    SREC_LAST_KEY = 0x21C,     /* offset of the key of the last record (0xF * 0x24) */
    SREC_KEY = 0x00,
    SREC_KIND = 0x02,
    SREC_F2 = 0x04,
    SREC_ARG4 = 0x08,
    SREC_ARG5 = 0x0C,
    SREC_F1 = 0x10,
    SREC_ZERO_A = 0x14,
    SREC_ZERO_B = 0x18,
    SREC_ZERO_C = 0x1C,
    SREC_ZERO_D = 0x1E,
    SREC_ZERO_E = 0x20,
    SREC_STK_F30 = 0x20,       /* sp slots: saved f30 / f31 */
    SREC_STK_F31 = 0x28
};

/* TInfoDspThinking. */
enum {
    INFODSP_FIELD_1C = 0x1C,   /* set to 1 by the constructor */
    INFODSP_FIELD_20 = 0x20,
    INFODSP_FIELD_24 = 0x24,
    INFODSP_FIELD_28 = 0x28,
    INFODSP_SIZE = 0x2C
};

/* Battle object (PublishAndBroadcastRules / StepAttackQueue). */
enum {
    BATTLE_RULES_STATE = 0x38,         /* byte: 1 = collecting, 2 = broadcast */
    BATTLE_PLAYER_SLOTS = 0xE00,       /* 4 player object pointers */
    BATTLE_ATTACK_COUNT = 0xE20,       /* length of the attack queue */
    BATTLE_ATTACK_QUEUE = 0xE24,       /* pointer table of queued attacks */
    BATTLE_ATTACK_INDEX = 0x1B24,      /* next attack to execute */
    BATTLE_PLAYER_FLAGS = 0x248,       /* in a player object; bit 8 = ready */
    BATTLE_PLAYER_READY = 8,
    BATTLE_ARG_SLOT = 0x10,            /* s8 in the argument record: player slot */
    BATTLE_RULES_COLLECTING = 1,
    BATTLE_RULES_BROADCAST = 2,
    BATTLE_CMD29_ID = 0x29,
    BATTLE_CMD29_HEADER = 0x1C,
    BATTLE_CMD_ACTION_CTX = 0x0C       /* action context of a command record */
};

/* Rectangle helper (port_fabsf_ThunkF). */
enum {
    RECT_FLAG_WORD = 0x0C,
    RECT_X0 = 0x78,
    RECT_Y0 = 0x7C,
    RECT_Y1 = 0x88,
    RECT_X1 = 0x90,
    RECT_POOL_HALF = 0x3E48,    /* CONST_POOL_BELOW: f32 0.5 */
    RECT_POOL_CENTRE_Z = 0x3E34, /* CONST_POOL_BELOW: f32 0.99 */
    RECT_POOL_HALF_Z = 0x3E44    /* CONST_POOL_BELOW: f32 0.0 */
};

/* List_TestSlots8. */
enum {
    LIST_REC_FIRST_ENTRY_CHECK = 4,  /* s16; -1 = no entries */
    LIST_REC_ENTRIES = 0x50,         /* up to 8 s16 entries, -1 ends them */
    LIST_VTABLE_METHOD = 0x18,       /* vtable slot: entry -> value */
    LIST_MAX_ENTRIES = 8
};

/* TCCEntryCounterSequence (a TShopSequence). Size 0x44. */
#define CCENTRY_CELL_TABLE G_CCENTRY_CELL_TABLE   /* 16 bytes per row (+0x34), 4 per NPC area: set while a sequence exists */
#define CCENTRY_WINDOW_ARGS_A G_CCENTRY_WINDOW_ARGS_A
#define CCENTRY_WINDOW_ARGS_B G_CCENTRY_WINDOW_ARGS_B
#define CCENTRY_CELL_ROW1 G_TABLE_804F2520
enum {
    CCENTRY_MODE = 0x20,        /* set through TShopWindowBase_Set_20: 1 = ready, 2 = started, 4 = rule text window */
    CCENTRY_PARAM = 0x24,       /* constructor arg3 */
    CCENTRY_FIELD_2C = 0x2C,
    CCENTRY_FRAMES = 0x30,      /* frames counted while waiting in state 2 */
    CCENTRY_ROW = 0x34,         /* constructor arg4: row of the cell table, nonzero = NPC area 0xC */
    CCENTRY_NPC_TALK = 0x38,    /* NPC talk child */
    CCENTRY_FIELD_3C = 0x3C,
    CCENTRY_WINDOW = 0x40,
    CCENTRY_SIZE = 0x44,
    CCENTRY_MODE_READY = 1,
    CCENTRY_MODE_STARTED = 2,
    CCENTRY_MODE_RULE_TEXT = 4,
    CCENTRY_VF_SET_WINDOW_TEXT = 0x1C,  /* vtable offset */
    CCENTRY_ROW_SHIFT = 4,      /* 16 bytes per row */
    CCENTRY_NPC_AREA = 0xB,
    CCENTRY_NPC_AREA_ROW1 = 0xC,
    CCENTRY_RULE_TEXT_NOT_LOCAL = 0x82,
    CCENTRY_RULE_TEXT_NOT_READY = 0x81,
    CCENTRY_SEAT_MASK_BIT = 0x20,       /* bit tested in the global before the frame counter runs / cleared by Ctor */
    CCENTRY_PAD_BUTTON = 2,
    CCENTRY_POOL_CANCEL_FRAMES = 0x3B60, /* CONST_POOL_BELOW: f32 900.0 (frames before pad button 2 cancels) */
    CCENTRY_POOL_RAND_SCALE = 0x3B58,    /* CONST_POOL_BELOW: f32 1/32768 */
    CCENTRY_POOL_TWO_POW_32 = 0x3B5C,    /* CONST_POOL_BELOW: f32 4294967296.0 */
    CCENTRY_STK_CVT_HI = 0x20,  /* State2: int-to-double conversion pair (0x43300000 / value ^ 0x80000000) */
    CCENTRY_STK_CVT_LO = 0x24,
    CCENTRY_STK_PACKET = 0x08,  /* State2: start packet */
    CCENTRY_STK_PKT_STATE = 0x10,
    CCENTRY_STK_PKT_PLAYER = 0x11,
    CCENTRY_STK_PKT_RANDOM = 0x14
};
#define CCENTRY_INT_BIAS_F64 G_CCENTRY_INT_BIAS_F64  /* f64 4503601774854144.0 (2^52 + 2^31): int-to-double magic */

/* Object_AllocAndCreate (TAeLayer owner): 10 slots of child pointers. */
enum {
    LAYERS_TABLE = 0x1C,
    LAYERS_ARG_20 = 0x20,
    LAYERS_CHILDREN = 0x24,     /* 10 child pointers */
    LAYERS_CLEARED = 0x4C,      /* 10 words cleared when a child is created */
    LAYERS_MAX = 10,
    LAYER_SIZE = 0xCC
};

/* Rule-select menu (TCCRuleSelectMenu_BuildOptionMenu). */
#define RULE_AVAILABLE_MASKS G_RULEMENU_BASE_COPY  /* per-kind mask of available options */
#define RULE_ALLOWED_MASKS G_RULEMENU_ITEM_FLAGS    /* per-kind mask of allowed options */
#define RULE_OPTION_TEXT_IDS G_RULE_OPTION_TEXT_IDS  /* 10 text ids (0x28 bytes) per rule */
#define RULE_MENU_TEMPLATE G_RULE_MENU_TEMPLATE
enum {
    RULEMENU_OPTION_TEXT_STRIDE = 0x28,
    RULEMENU_MAX_RULE = 0xD,
    RULEMENU_RULE_FIRST_LIMIT = 4,   /* rule 4: option index must not exceed rule 5's selection */
    RULEMENU_RULE_SECOND_LIMIT = 5,  /* rule 5: option index must not fall below rule 4's selection */
    RULEMENU_TEXT_UNAVAILABLE = 0x70,
    RULEMENU_ITEM_ARG_4 = 4,
    RULEMENU_MODE = 0x384,           /* 1 = card battle */
    RULEMENU_POOL_SCROLL_TOP = 0x3A88, /* CONST_POOL_BELOW: f32 50.0 */
    RULEMENU_POOL_PRIORITY = 0x3A84    /* CONST_POOL_BELOW: f32 30100.0 */
};

/* Table21 handlers. */
#define TABLE21_HANDLERS G_TABLE21_HANDLERS
enum { TABLE21_COUNT = 0x15 };

/* Object_NewZeroed. */
#define NEWZEROED_WORDS_A G_MENUSEQ_OWNER_TABLE   /* 21 words */
#define NEWZEROED_WORDS_B G_NEWZEROED_WORDS_B   /* 4 words */
enum { NEWZEROED_BLOCK_SIZE = 0xC4E0 };

/* TAdPlyStatusGC_UpdateLayoutA. */
#define PLYSTATUS_ICON_TEXTS G_FILESEL_TEXT_IDS  /* 10 text ids, one per icon index */
enum {
    PLYSTATUS_MODE = 0x34,
    PLYSTATUS_LAYOUT = 0x6C,
    PLYSTATUS_STRINGS = 0x260,   /* 3 strings of 0x10 bytes */
    PLYSTATUS_ICON_INDEX = 0x290,
    PLYSTATUS_ELEM_TREE = 0x1C   /* element tree inside the layout object */
};

/* TCardDemo_RecordBattleState. */
#define CARDDEMO_RECORD_SOURCE G_RULE_MENU_BLOCK
#define CARDDEMO_RULES_SOURCE G_CARDDEMO_RULES_SOURCE
#define CARDDEMO_RANDOM_INT_BIAS_F64 G_CARDDEMO_RANDOM_INT_BIAS_F64  /* f64 2^52 + 2^31 */
enum {
    CARDDEMO_STK_COUNT_A = 0x08,
    CARDDEMO_STK_COUNT_B = 0x0C,
    CARDDEMO_STK_MAPDATA = 0x10,
    CARDDEMO_STK_MAP_FIELD = 0x1A,
    CARDDEMO_STK_PACKET = 0x5A28,
    CARDDEMO_STK_RECORD = 0x5A38,
    CARDDEMO_STK_CVT_HI = 0x5CE8,
    CARDDEMO_STK_CVT_LO = 0x5CEC,
    CARDDEMO_STK_FCTIW_HI = 0x5CF0,
    CARDDEMO_STK_FCTIW_LO = 0x5CF4,
    CARDDEMO_STK_PKT_B48 = 0x5B48,
    CARDDEMO_STK_PKT_B49 = 0x5B49,
    CARDDEMO_STK_PKT_B4A = 0x5B4A,
    CARDDEMO_STK_PKT_B4C = 0x5B4C,
    CARDDEMO_STK_PKT_MAP_ID = 0x5B54,
    CARDDEMO_STK_PKT_RULES = 0x5B70,
    CARDDEMO_MAP_ID_BASE = 0x1F5,
    CARDDEMO_MAP_SKIP_A = 0x10,
    CARDDEMO_MAP_SKIP_B = 0x0A,
    CARDDEMO_POOL_RAND_SCALE = 0x3628, /* CONST_POOL_BELOW: f32 1/32768 */
    CARDDEMO_POOL_MAP_COUNT = 0x362C   /* CONST_POOL_BELOW: f32 19.0 */
};

/* Memory-card strings: see guest_data_names.h. */

/** 8003E588 PSO3_SetGlobal97834_Call3e5bc (13 instructions). Stores r6/r7 into the global pair at 0x80497834 and
 *  tail-style calls Nj_TransformPointWithMotionRotInterp(r3, r4, r5, &pair, 0). */
void port_SetGlobal97834_Call3e5bc(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5], a6 = ctx->gpr[6], a7 = ctx->gpr[7];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 pair = G_MOTION_ROT_WORD;                       /* lis -0x7fb7; stwu 0x7834 */
    ctx->gpr[8] = pair;
    g_w32(ctx, pair, a6);
    g_w32(ctx, pair + 4, a7);
    guest_call(ctx, PSO3_Nj_TransformPointWithMotionRotInterp, a3, a4, a5, pair, 0);
    (void)sp;
    port_frame_leave(ctx, 0x10);
}

/** 8003E6E4 PSO3_Vec3Grid_Alloc (64 instructions). Sets up a grid of 3-float cells: self+0x14 = cell size (f3), self+4 =
 *  row stride (r4), self+0xC / +0x10 = f1 / f2 divided by the cell size and rounded (Float_Round3 / Float_Floor),
 *  self+8 = the integer cell count in one direction (floor - round + bias, truncated), the two bounds scaled back by the
 *  cell size, then allocates self+8 * self+4 cells of 12 bytes at self+0 and fills every float with the constant
 *  at r2-0x78FC. Returns self. */
void port_Vec3Grid_Alloc(CPUState* ctx) {
    const u32 self = ctx->gpr[3], rowStride = ctx->gpr[4];
    const f64 arg1 = ctx->fpr[1], arg2 = ctx->fpr[2], arg3 = ctx->fpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const f64 saved_f31 = ctx->fpr[31], saved_f31_ps1 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    /* 1. Store cell size and row stride; scale the bounds down by the cell size (round / floor). */
    write_f32(ctx, self + GRID_CELL_SIZE, arg3);                                      /* cell size */
    ctx->fpr[31] = arg2;
    ctx->gpr[30] = self;
    g_w32(ctx, self + GRID_ROW_STRIDE, rowStride);
    float cell = g_f32(ctx, self + GRID_CELL_SIZE);
    set_fpr(ctx, 1, (float)(arg1 / cell));
    guest_call(ctx, PSO3_Float_Round3);
    write_f32(ctx, self + GRID_MIN, ctx->fpr[1]);
    cell = g_f32(ctx, self + GRID_CELL_SIZE);
    set_fpr(ctx, 1, (float)(ctx->fpr[31] / cell));
    guest_call(ctx, PSO3_Float_Floor);
    write_f32(ctx, self + GRID_MAX, ctx->fpr[1]);
    /* 2. Integer cell count = (max - min + 1.0) truncated; keep the fctiw result in the frame like the original. */
    const float bias = g_f32(ctx, GUEST_R2 - GRID_POOL_BIAS);
    const float hi = g_f32(ctx, self + GRID_MAX), lo = g_f32(ctx, self + GRID_MIN);
    const float diff = (float)(hi - lo);
    const float sum = (float)(bias + diff);
    u64 bits = 0;
    if (!ppc_fctiw(ctx, (f64)sum, true, &bits)) port_branch("Vec3Grid_Alloc: float conversion refused");
    g_w32(ctx, sp + GRID_STK_FCTIW_HI, (u32)(bits >> 32)); g_w32(ctx, sp + GRID_STK_FCTIW_LO, (u32)bits);
    g_w32(ctx, self + GRID_COUNT, (u32)bits);                                    /* cell count */
    /* 3. Scale both bounds back up by the cell size. */
    cell = g_f32(ctx, self + GRID_CELL_SIZE);
    set_fpr(ctx, 1, g_f32(ctx, self + GRID_MIN));
    write_f32(ctx, self + GRID_MIN, (float)(g_f32(ctx, self + GRID_MIN) * cell));
    set_fpr(ctx, 1, g_f32(ctx, self + GRID_MAX));
    write_f32(ctx, self + GRID_MAX, (float)(g_f32(ctx, self + GRID_MAX) * cell));
    /* 4. Allocate count * stride cells and fill every float with 0.0. */
    const u32 cells = g_u32(ctx, self + GRID_COUNT) * g_u32(ctx, self + GRID_ROW_STRIDE);      /* mullw */
    ctx->gpr[31] = cells;
    const u32 buffer = guest_call(ctx, PSO3_OperatorNew_800A5494, cells * GRID_CELL_BYTES);
    g_w32(ctx, self, buffer);
    const u32 fill = g_u32(ctx, GUEST_R2 - GRID_POOL_FILL);
    if ((s32)cells > 0) {
        u32 offset = 0;
        for (u32 k = 0; k < cells; k++) {
            g_w32(ctx, g_u32(ctx, self) + offset, fill);
            g_w32(ctx, g_u32(ctx, self) + offset + 4, fill);
            g_w32(ctx, g_u32(ctx, self) + offset + 8, fill);
            offset += GRID_CELL_BYTES;
        }
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    ctx->fpr[31] = saved_f31; ctx->ps1[31] = saved_f31_ps1;
    port_frame_leave(ctx, 0x30);
}

/** 8006BBD0 PSO3_TItemLockCountCtrl_Dtor (25 instructions). Destructor: resets the vtable, frees the buffer at +0x20,
 *  runs TObject_Dtor and frees the object itself when the delete flag (s16 arg2) is positive. Returns self. */
void port_TItemLockCountCtrl_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self != 0) {
        g_w32(ctx, self + UIOBJ_VTABLE, VTABLE_TItemLockCountCtrl);           /* lis -0x7fbc; addi -0x1450: vtable */
        guest_call(ctx, PSO3_OperatorDelete_800A546C, g_u32(ctx, self + LOCKCTRL_BUFFER));  /* OperatorDelete */
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);          /* TObject_Dtor */
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);  /* Heap_Free */
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800D1EF0 PSO3_Sub6x2D_DoneTalking (27 instructions). Builds a kind-0x2D record on the stack from the object's header,
 *  byte-swaps it and, when the field-object check passes, clears the flags (0x334 group) of the player in the slot
 *  the record names. */
void port_Sub6x2D_DoneTalking(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    const u32 rec = sp + REC2D_STK_RECORD;
    guest_call(ctx, PSO3_Record_InitKind2d, rec);
    guest_call(ctx, PSO3_TObjPlayer_CopySubHeaderRet_Thunk24, rec, self);
    guest_call(ctx, PSO3_TObjPlayer_ByteSwapSubHeader, rec);
    if (guest_call(ctx, PSO3_FieldObjTargetCheck_21, rec) != 0) {
        const u32 player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, g_u16(ctx, sp + REC2D_STK_VALUE16));
        if (player != 0) guest_call(ctx, PSO3_TObjPlayer_ClearFlags334, player, 1);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 800D1FA0 PSO3_TObj_GetU16_1C_Thunk3 (17 instructions). Builds a kind-2d record on the stack, stores the object's 16-bit field
 *  (+0x1C getter) into it at +2 and hands the record to the byte-swap-and-send routine. Returns that routine's r3. */
void port_TObj_GetU16_1C_Thunk3(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Record_InitKind2d, sp + REC2D_STK_RECORD);                  /* PSO3_Record_InitKind2d(record) */
    const u32 value = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, self);  /* PSO3_TObjFieldBase_GetU16_1C(self) */
    g_w16(ctx, sp + REC2D_STK_VALUE16, value);
    guest_call(ctx, PSO3_TObjPlayer_ByteSwapSubHeaderAndSendI, sp + REC2D_STK_RECORD);                  /* PSO3_TObjPlayer_ByteSwapSubHeaderAndSend...(record) */
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 800F59BC PSO3_ByteSwap16At2_Thunk14 (8 instructions). Thunk: byte-swaps the 16-bit value at offset 2 of the object in r3 by calling 800EFF00. */
void port_ByteSwap16At2_Thunk14(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_ByteSwap16AtPlus2_Dup, self);
    port_frame_leave(ctx, 0x10);
}

/** 80119D38 PSO3_MemCard_CheckAndOpen (61 instructions). Probes slot A, mounts it, opens the two save files and reads
 *  the system file; on success records the result in the card manager (+0x11C byte 0, +0x128 word). Returns 1 / 0. */
void port_MemCard_CheckAndOpen(CPUState* ctx) {
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    u32 result;
    if (g_u32(ctx, MC_CARD_OBJ) == 0) {
        result = 0;
    } else {
        ctx->gpr[31] = 0;
        const u32 buf = guest_call(ctx, PSO3_SysAlloc2_8002C6BC, g_u32(ctx, G_MEMCARD_SYSTEM_FILE_BLOCKS) << 13);   /* SysAlloc2 */
        ctx->gpr[30] = buf;
        if (buf == 0) {
            result = 0;
        } else {
            ctx->gpr[29] = 0;
            result = 0;
            if (guest_call(ctx, PSO3_MemCard_Probe, 0) != 0                                       /* MemCard_Probe */
                && guest_call(ctx, PSO3_MemCard_Mount, 0) != 0                                    /* MemCard_Mount */
                && guest_call(ctx, PSO3_MemCard_FinishAndClose, 0) == 0                                    /* FinishAndClose */
                && guest_call(ctx, PSO3_MemCard_OpenByName, 0, G_STR_CARD_NAME1 /* lis -0x7fbb; addi 0x5370 */, 1) == 0
                && guest_call(ctx, PSO3_MemCard_OpenByName, 0, G_STR_CARD_GUILD /* lis -0x7fbb; addi 0x5390 */, 1) == 0
                && guest_call(ctx, PSO3_MemCard_ReadSystemFile, 0, sp + CARDCHK_STK_SYSTEM_WORD) == 1) {                         /* ReadSystemFile */
                const u32 mgr = g_u32(ctx, MC_CARD_OBJ);
                result = 1;
                ctx->gpr[31] = 1;
                g_w8(ctx, mgr + CARDMGR_FLAG_BYTE, 0);
                const u32 value = g_u32(ctx, sp + CARDCHK_STK_SYSTEM_WORD);
                g_w32(ctx, g_u32(ctx, MC_CARD_OBJ) + CARDMGR_SYSTEM_WORD, value);
            }
            guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, buf);                                             /* SysFreeIfNotNull */
        }
    }
    ctx->gpr[3] = result;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8012DD80 PSO3_TMedicalCenterMes_ClearSlotsB_Thunk (31 instructions). Calls the callback (field +4) of each of the 14
 *  20-byte records at 804563B8, then ClearSlotsB, then zeroes the 4 words at 804A8298. Returns 16. */
void port_TMedicalCenterMes_ClearSlotsB_Thunk(CPUState* ctx) {
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    u32 rec = MEDCENTER_CALLBACK_RECORDS;                       /* lis -0x7fbb; addi 0x63b8 */
    s32 left = 0xE;
    ctx->gpr[3] = 0x80450000u;                   /* lis r3,-0x7fbb: the first callback sees this in r3 */
    ctx->gpr[30] = (u32)left;
    ctx->gpr[31] = rec;
    do {
        const u32 fn = g_u32(ctx, rec + MEDCENTER_RECORD_CALLBACK);
        ctx->gpr[12] = fn;
        if (fn) {
            ctx->ctr = fn;
            guest_call(ctx, fn, ctx->gpr[3]);
        }
        left -= 1;
        rec += MEDCENTER_RECORD_SIZE;
        ctx->gpr[30] = (u32)left;
        ctx->gpr[31] = rec;
    } while (left > 0);
    guest_call(ctx, PSO3_TMedicalCenterMes_ClearSlotsB);                /* ClearSlotsB */
    u32 off = 0;
    for (int i = 0; i < 4; i++) {
        g_w32(ctx, MEDCENTER_CLEARED_WORDS /* lis -0x7fb5; addi -0x7d68 */ + off, 0);
        off += 4;
    }
    ctx->gpr[3] = off;                           /* 16 */
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8014A6FC PSO3_Copy77E0To77DC_C (12 instructions). Runs the copy helper, then sets the small-data word at r13-0x77E0 to 9
 *  and the word at r13-0x4FF0 to 1. Returns r3 = 9. */
void port_Copy77E0To77DC_C(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_Copy77E0To77DC);
    g_w32(ctx, SESSION_MODE, 9);
    g_w32(ctx, SESSION_STATE, 1);
    ctx->gpr[3] = 9;
    port_frame_leave(ctx, 0x10);
}

/** 8019ECB0 PSO3_TAdChrSelPlyPlateGC_FindFirstFreeCell (23 instructions). Searches the 2 x 4 table at 0x80466B58 (word
 *  at +4*a + 0x14*b, a = 1..2, b = 1..4, a outer) for the first cell holding 1 and writes (b, a) to the two words
 *  at r4. Leaves r3 = 4*a (12 when nothing was found). */
void port_TAdChrSelPlyPlateGC_FindFirstFreeCell(CPUState* ctx) {
    const u32 out = ctx->gpr[4];
    const u32 table = PLATE_CELL_TABLE;                                      /* lis -0x7fba; addi 0x6b58 */
    u32 a = 1;
    for (; a < 3; a++) {
        for (u32 b = 1; b <= 4; b++) {
            if (g_u32(ctx, table + PLATE_COLUMN_STRIDE * a + PLATE_ROW_STRIDE * b) == 1) {
                g_w32(ctx, out, b);
                g_w32(ctx, out + 4, a);
                ctx->gpr[3] = 4 * a;
                return;
            }
        }
    }
    ctx->gpr[3] = 4 * a;
}

/** 8019FA78 PSO3_TAdChrSelPlyPlateGC_FindFirstFreePlateSlot (20 instructions). Returns the first plate slot 0..3 for which
 *  Table80466b38_IsNotMinusOne is false, or 3 if all four are taken. */
void port_TAdChrSelPlyPlateGC_FindFirstFreePlateSlot(CPUState* ctx) {
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    s32 slot = 0;
    ctx->gpr[31] = 0;
    for (;;) {
        ctx->gpr[3] = (u32)slot;
        if (guest_call(ctx, PSO3_Table80466b38_IsNotMinusOne, (u32)slot) == 0) { ctx->gpr[3] = (u32)slot; break; }
        slot += 1;
        ctx->gpr[31] = (u32)slot;
        if (!(slot < 4)) { ctx->gpr[3] = 3; break; }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801A4ED0 PSO3_SortedRecord16_InsertSlot_Thunk (34 instructions). Inserts a slot (InsertSlot r3,r4,r5,f1,f2) and,
 *  when one was returned, fills it: id (u16) = r3, kind 2, f2, r4, r5, f1, zeros. Returns the slot or 0. */
void port_SortedRecord16_InsertSlot_Thunk(CPUState* ctx) {
    const u32 id = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5];
    const f64 f1 = ctx->fpr[1], f2 = ctx->fpr[2];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const f64 saved_f30 = ctx->fpr[30], saved_f31 = ctx->fpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    {   /* stfd f31 / f30 into the frame */
        union { f64 d; u64 u; } v;
        v.d = saved_f31; g_w32(ctx, sp + SREC_STK_F31, (u32)(v.u >> 32)); g_w32(ctx, sp + SREC_STK_F31 + 4, (u32)v.u);
        v.d = saved_f30; g_w32(ctx, sp + SREC_STK_F30, (u32)(v.u >> 32)); g_w32(ctx, sp + SREC_STK_F30 + 4, (u32)v.u);
    }
    ctx->fpr[31] = f2;
    ctx->fpr[30] = f1;
    ctx->gpr[29] = id;
    ctx->gpr[30] = a4;
    ctx->gpr[31] = a5;
    const u32 slot = guest_call(ctx, PSO3_SortedRecord16_InsertSlot, id, a4, a5);      /* SortedRecord16_InsertSlot (f1, f2 still set) */
    if (slot != 0) {
        g_w16(ctx, slot + SREC_KEY, id);
        g_w16(ctx, slot + SREC_KIND, 2);
        write_f32(ctx, slot + SREC_F2, f2);
        g_w32(ctx, slot + SREC_ARG4, a4);
        g_w32(ctx, slot + SREC_ARG5, a5);
        write_f32(ctx, slot + SREC_F1, f1);
        g_w32(ctx, slot + SREC_ZERO_A, 0);
        g_w32(ctx, slot + SREC_ZERO_B, 0);
        g_w16(ctx, slot + SREC_ZERO_C, 0);
        g_w16(ctx, slot + SREC_ZERO_D, 0);
        g_w16(ctx, slot + SREC_ZERO_E, 0);
    }
    ctx->fpr[31] = read_f64(ctx, sp + SREC_STK_F31);
    ctx->fpr[30] = read_f64(ctx, sp + SREC_STK_F30);
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    ctx->gpr[3] = slot;
    port_frame_leave(ctx, 0x30);
}

/** 801A4FA0 PSO3_SortedRecord16_InsertSlot (51 instructions). The table at 804D5100 holds 16 records of 0x24 bytes, sorted
 *  by the s16 key in the first field (0 = empty). Returns the empty record found, or opens a hole at the sorted position
 *  (shifting the rest up and re-initialising the record) and returns it; returns 0 if the key exists, the table is full,
 *  or the last record is in use. */
void port_SortedRecord16_InsertSlot(CPUState* ctx) {
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    const s32 key = (s16)ctx->gpr[3];
    const u32 table = SORTED_RECORD_TABLE;               /* lis -0x7fb3; addi 0x5100 */
    s32 index = 0;
    u32 rec = 0;
    for (u32 off = 0, n = SREC_COUNT; n != 0; n--, off += SREC_SIZE) {
        rec = table + off;
        ctx->gpr[31] = rec;
        const s32 k = g_s16(ctx, rec);
        if (k == 0) { ctx->gpr[3] = rec; goto done; }
        if (k < key) { index += 1; continue; }
        if (k == key) { ctx->gpr[3] = 0; goto done; }
        break;                                   /* k > key: insert before this record */
    }
    if (index >= SREC_COUNT) { ctx->gpr[3] = 0; goto done; }
    if (g_s16(ctx, table + SREC_LAST_KEY) != 0) { ctx->gpr[3] = 0; goto done; }    /* last record in use: no room */
    if (index < SREC_COUNT - 1) guest_call(ctx, SDK_memcpy, rec + SREC_SIZE, rec, (u32)(SREC_COUNT - 1 - index) * SREC_SIZE);   /* memcpy (overlapping, as the original) */
    guest_call(ctx, PSO3_Struct24_Init, rec);           /* Struct24_Init */
    ctx->gpr[3] = rec;
done:
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801AA524 PSO3_SysInit_MultiRestore_Init (17 instructions). If the split screen is active and the global at r13-0x4D00
 *  is 1, sets the global at r13-0x55C4 to 1. */
void port_SysInit_MultiRestore_Init(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    if (guest_call(ctx, PSO3_SplitScreen_IsActive_800C64F0) != 0) {
        if ((s32)g_u32(ctx, G_MULTI_SEL_GAME_MODE) == 1) guest_call(ctx, PSO3_Global_Set55c4, 1);
    }
    port_frame_leave(ctx, 0x10);
}

/** 801B5960 PSO3_TAdAgreementBaseGC_Dtor (35 instructions). Destructor: when self is non-null, restores the vtable (+0x18),
 *  marks the UI objects at +0x2C and +0x30 for deletion (clearing the fields), runs the base destructor and frees the
 *  object if the (signed 16-bit) flag in r4 is > 0. Returns r3 = self. */
void port_TAdAgreementBaseGC_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    if (self) {
        g_w32(ctx, self + UIOBJ_VTABLE, VTABLE_TAdAgreementBaseGC);
        const u32 obj1 = g_u32(ctx, self + AGREEMENT_UI_A);
        if (obj1) {
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, obj1);
            g_w32(ctx, self + AGREEMENT_UI_A, 0);
        }
        const u32 obj2 = g_u32(ctx, self + AGREEMENT_UI_B);
        if (obj2) {
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, obj2);
            g_w32(ctx, self + AGREEMENT_UI_B, 0);
        }
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);             /* PSO3_TObject_Dtor(self, 0) */
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, self); /* PSO3_Heap_Free(self) */
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801BB018 PSO3_Copy77E0To77DC_G (16 instructions). Sets the flag at r13-0x4B4C; when the mode word at r13-0x440C is 2
 *  runs Copy77E0To77DC_C, otherwise sets the flag at r13-0x4D80 and runs Copy77E0To77DC_B. Both are called with r3 = 1. */
void port_Copy77E0To77DC_G(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    g_w32(ctx, G_TITLE_LAYOUT_SLOT_SELECTOR, 1);
    if (g_u32(ctx, G_STORY_MODE_WORD_EZ) == 2) {
        guest_call(ctx, PSO3_Copy77E0To77DC_C, 1);
    } else {
        g_w32(ctx, SMALL_DATA(-0x4D80), 1);
        guest_call(ctx, PSO3_Copy77E0To77DC_B, 1);
    }
    port_frame_leave(ctx, 0x10);
}

/** 801EFFEC PSO3_TCardPlayerSub_SubDtorThunk (2 instructions). Adjusts this by -0x14 (sub-object to owner) and tail-calls
 *  TCardAeNode_Dtor. */
void port_TCardPlayerSub_SubDtorThunk(CPUState* ctx) {
    ctx->gpr[3] = ctx->gpr[3] - AENODE_BASE_OBJ;
    guest_call(ctx, PSO3_TCardAeNode_Dtor, ctx->gpr[3], ctx->gpr[4]);             /* PSO3_TCardAeNode_Dtor (tail call) */
}

/** 801F5CA4 FUN_801f5ca4 (19 instructions). Clears two small-data words and four 6-word tables at 0x804D6628 (+0x00, +0x18,
 *  +0x30, +0x48). Leaves r3 = 0x18. */
void port_h124_801F5CA4(CPUState* ctx) {
    const u32 base = G_BOMA_KEYTRACKS_A;                             /* lis -0x7fb3; addi 0x6628 */
    g_w32(ctx, G_TCFIGURE_BOMA_COUNT, 0);
    g_w32(ctx, G_GLOBAL_BOMA_MODEL, 0);
    u32 off = 0;
    for (int i = 0; i < 6; i++) {
        g_w32(ctx, base + BOMA_TABLE_MODELS + off, 0);
        g_w32(ctx, base + 0x48 + off, 0);
        g_w32(ctx, base + off, 0);
        g_w32(ctx, base + BOMA_TABLE_KEYTRACKS_B + off, 0);
        off += 4;
    }
    ctx->gpr[3] = off;
}

/** 80228C94 PSO3_TInfoDspThinking_Ctor (23 instructions). Constructs the TObject base, installs the vtable (0x80478510) and
 *  the class word from r13-0x6D78, sets field 0x1C to 1 and clears 0x20/0x24/0x28. Returns self. */
void port_TInfoDspThinking_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self);          /* TObject_Ctor (r4 as the caller left it) */
    g_w32(ctx, self + UIOBJ_VTABLE, VTABLE_TInfoDspThinking);        /* lis -0x7fb8; addi -0x7af0 */
    g_w32(ctx, self + UIOBJ_CLASS_WORD, g_u32(ctx, G_VTABLE_PTR_TINFODSPTHINKING));
    g_w32(ctx, self + INFODSP_FIELD_1C, 1);
    g_w32(ctx, self + INFODSP_FIELD_20, 0);
    g_w32(ctx, self + INFODSP_FIELD_24, 0);
    g_w32(ctx, self + INFODSP_FIELD_28, 0);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80228D24 PSO3_TInfoDspThinking_Create (19 instructions). Creates the singleton (0x2C bytes) once and stores it in
 *  the small-data global -0x4460(r13). Returns 0. */
void port_TInfoDspThinking_Create(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    u32 inst = g_u32(ctx, GLOBAL_THINKING_INSTANCE);
    if (inst == 0) {
        const u32 mem = guest_call(ctx, PSO3_Heap_Alloc_80134514, INFODSP_SIZE);                 /* Heap_Alloc */
        inst = mem;
        if (mem != 0) {
            inst = guest_call(ctx, PSO3_TInfoDspThinking_Ctor, mem, g_u32(ctx, G_OBJ_LAYER_INFO_RADAR));   /* TInfoDspThinking_Ctor */
        }
        g_w32(ctx, GLOBAL_THINKING_INSTANCE, inst);
    }
    ctx->gpr[3] = 0;
    port_frame_leave(ctx, 0x10);
}

/** 8022A5F0 PSO3_Mem_MoveThunk7 (16 instructions). Byte-swaps the 16-bit field of the object (ByteSwap16At2_Thunk32), then
 *  moves its 12 bytes at +8 to 804E09C8. */
void port_Mem_MoveThunk7(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16At2_Thunk32, self);
    guest_call(ctx, SDK_memmove, G_MAP_SPOT_COORDS /* lis -0x7fb2; addi 0x9c8 */, self + 8, 0xC);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8023E714 PSO3_Battle_PublishAndBroadcastRules (56 instructions). If the local player may control the battle: flags the
 *  player object of slot self+0xE00[arg+0x10] (bit 8 of +0x248), publishes its state, and when the rules state byte (+0x38)
 *  is 1 and every player object that exists has bit 8 set, sets the state to 2 and broadcasts the rules. */
void port_Battle_PublishAndBroadcastRules(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    ctx->gpr[30] = arg;
    u32 r3 = guest_call(ctx, PSO3_Battle_CanLocalControl);
    if (r3 != 0) {
        r3 = g_u32(ctx, self + ((u32)g_s8(ctx, arg + BATTLE_ARG_SLOT) << 2) + BATTLE_PLAYER_SLOTS);
        if (r3 != 0) {
            g_w32(ctx, r3 + BATTLE_PLAYER_FLAGS, g_u32(ctx, r3 + BATTLE_PLAYER_FLAGS) | BATTLE_PLAYER_READY);
            r3 = g_u32(ctx, self + ((u32)g_s8(ctx, arg + BATTLE_ARG_SLOT) << 2) + BATTLE_PLAYER_SLOTS);
            r3 = guest_call(ctx, PSO3_Player_PublishState_8023BD98, r3, 0);
        }
        if (g_u8(ctx, self + BATTLE_RULES_STATE) == BATTLE_RULES_COLLECTING) {
            u32 all_flagged = 1, off = 0;
            for (int i = 0; i < 4; i++) {
                const u32 player = g_u32(ctx, self + off + BATTLE_PLAYER_SLOTS);
                if (player != 0 && (g_u32(ctx, player + BATTLE_PLAYER_FLAGS) & BATTLE_PLAYER_READY) == 0) { all_flagged = 0; break; }
                off += 4;
            }
            r3 = off;                                         /* r3 = byte offset of the last slot visited */
            if (all_flagged) {
                g_w8(ctx, self + BATTLE_RULES_STATE, BATTLE_RULES_BROADCAST);
                r3 = guest_call(ctx, PSO3_TCardServer_BroadcastRulesIfChanged_80241D94, self, 0);
            }
        }
    }
    ctx->gpr[3] = r3;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8023F6F4 PSO3_Battle_ComputePowerAndPublish (14 instructions). Computes the story-character power for the battle object,
 *  then publishes all players. Returns the publish call's r3. */
void port_Battle_ComputePowerAndPublish(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Battle_ComputeStoryCharacterPower, self);
    guest_call(ctx, PSO3_Battle_PublishAllPlayers, self, 0);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8023F72C PSO3_Battle_StepAttackQueue (29 instructions). If the attack index (+0x1B24) is below the queue length
 *  (+0xE20), executes queued attack #index (pointer table at +0xE24) and advances the index; then checks match over, and
 *  processes the action queue wrapped in a replication batch. Returns the last callee's r3. */
void port_Battle_StepAttackQueue(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    const s32 index = g_s32(ctx, self + BATTLE_ATTACK_INDEX);
    if (index < g_s32(ctx, self + BATTLE_ATTACK_COUNT)) {
        guest_call(ctx, PSO3_Attack_Execute, g_u32(ctx, self + ((u32)index << 2) + BATTLE_ATTACK_QUEUE));
        g_w32(ctx, self + BATTLE_ATTACK_INDEX, g_u32(ctx, self + BATTLE_ATTACK_INDEX) + 1);
    }
    guest_call(ctx, PSO3_Battle_CheckMatchOver, self);
    guest_call(ctx, PSO3_Battle_BeginReplicationBatch, self);
    guest_call(ctx, PSO3_Battle_ProcessActionQueue, self);
    guest_call(ctx, PSO3_Battle_FlushReplicationBatch, self);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80243000 PSO3_BattleCmdHandler_29 (18 instructions). Command 0x29 of the battle command table: refreshes a global byte,
 *  prepares the action context at self+0xC and stamps the command header (+4 = 0x29, +1 = 0x1C). Returns self. */
void port_BattleCmdHandler_29(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_GetGlobalByte6CCC_8023D9C8, self);
    guest_call(ctx, PSO3_ActionCtx_PrepareExec_801E50A4, self + BATTLE_CMD_ACTION_CTX);
    g_w8(ctx, self + 4, BATTLE_CMD29_ID);
    g_w8(ctx, self + 1, BATTLE_CMD29_HEADER);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8026520C PSO3_fabsf_ThunkF (51 instructions). Rectangle helper: self = rect object, r4 = out centre (3 floats),
 *  r5 = out half-size (3 floats). Returns 0 when [self+0xC] < 0, [self] == 0 or the x edges (+0x78, +0x90) are equal;
 *  otherwise writes centre x/y (average of the +0x78/+0x90 and +0x7C/+0x88 pairs) and a constant z to r4, the absolute
 *  edge differences and a constant z to r5, and returns 1. */
void port_fabsf_ThunkF(CPUState* ctx) {
    const u32 self = ctx->gpr[3], out4 = ctx->gpr[4], out5 = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = out5;
    if ((s32)g_u32(ctx, self + RECT_FLAG_WORD) < 0 || g_u32(ctx, self) == 0) {
        ctx->gpr[3] = 0;
    } else {
        const float x0 = g_f32(ctx, self + RECT_X0), x1 = g_f32(ctx, self + RECT_X1);
        set_fpr(ctx, 1, x0);                                 /* lfs f1 */
        set_fpr(ctx, 0, x1);                                 /* lfs f0 */
        if (x0 == x1) {                                    /* fcmpu + bne: NaN is "not equal" */
            ctx->gpr[3] = 0;
        } else {
            const float half = g_f32(ctx, GUEST_R2 - RECT_POOL_HALF);   /* f3 */
            const float zc = g_f32(ctx, GUEST_R2 - RECT_POOL_CENTRE_Z);     /* f0 */
            write_f32(ctx, out4, (float)((double)half * (float)((double)x0 + x1)));
            const float y0 = g_f32(ctx, self + RECT_Y0), y1 = g_f32(ctx, self + RECT_Y1);
            write_f32(ctx, out4 + 4, (float)((double)half * (float)((double)y0 + y1)));
            write_f32(ctx, out4 + 8, zc);
            const float dx = (float)((double)g_f32(ctx, self + RECT_X0) - g_f32(ctx, self + RECT_X1));
            set_fpr(ctx, 1, dx);
            guest_call(ctx, PSO3_fabsf_80013FE8);                  /* PSO3_fabsf(f1) */
            write_f32(ctx, out5, ctx->fpr[1]);
            const float dy = (float)((double)g_f32(ctx, self + RECT_Y0) - g_f32(ctx, self + RECT_Y1));
            set_fpr(ctx, 1, dy);
            guest_call(ctx, PSO3_fabsf_80013FE8);
            write_f32(ctx, out5 + 4, ctx->fpr[1]);
            ctx->gpr[3] = 1;
            write_f32(ctx, out5 + 8, g_f32(ctx, GUEST_R2 - RECT_POOL_HALF_Z));
        }
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8026C43C PSO3_StaticInit_Set4xMinus1 (10 instructions). Sets the four words at 0x804EBD98 to -1. */
void port_StaticInit_Set4xMinus1(CPUState* ctx) {
    const u32 base = G_DEFAULT_TABLE_IDS;                                           /* lis -0x7fb1; addi -0x4268 */
    for (u32 i = 0; i < 4; i++) g_w32(ctx, base + 4 * i, 0xFFFFFFFFu);
    ctx->gpr[0] = 4;
    ctx->gpr[4] = base;
    ctx->gpr[5] = 0xFFFFFFFFu;
    ctx->gpr[3] = 16;
    ctx->ctr = 0;
}

/** 80271C80 PSO3_StaticInit_TwoArrays (21 instructions). Zeroes two 4-word static arrays (0x804EBE38 and 0x804EBE48),
 *  then calls the nop stub with r3 = 16. */
void port_StaticInit_TwoArrays(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 arrayA = G_SHOP_NPC_SLOTS; /* lis -0x7fb1; addi -0x41c8 */
    const u32 arrayB = G_SHOPDECK_DECK_IDS; /* lis -0x7fb1; addi -0x41b8 */
    u32 off = 0;
    for (int i = 0; i < 4; i++) {
        g_w32(ctx, arrayA + off, 0);
        g_w32(ctx, arrayB + off, 0);
        off += 4;
    }
    ctx->gpr[3] = off;
    ctx->gpr[4] = arrayB;
    ctx->gpr[5] = 0;
    ctx->gpr[6] = arrayA;
    ctx->gpr[7] = 0;
    guest_call(ctx, PSO3_Stub_Nop_K);
    port_frame_leave(ctx, 0x10);
}

/** 802778E0 PSO3_List_TestSlots8 (41 instructions). self = list object, arg4 = record with s16 entries at +0x50 (up to 8,
 *  -1 ends them; the s16 at +4 being -1 means "no entries"). For each entry calls the virtual method at vtable+0x18
 *  (self, entry) and returns 1 as soon as the list contains the returned value (List_ContainsShort4). Returns 0 otherwise. */
void port_List_TestSlots8(CPUState* ctx) {
    const u32 self = ctx->gpr[3], rec = ctx->gpr[4];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = rec;
    ctx->gpr[28] = self;
    if (g_s16(ctx, rec + LIST_REC_FIRST_ENTRY_CHECK) == -1) { ctx->gpr[3] = 0; goto done; }
    s32 i = 0;
    u32 off = 0;
    ctx->gpr[30] = 0;
    ctx->gpr[31] = 0;
    while (i < LIST_MAX_ENTRIES) {
        const u32 entry = (u32)g_s16(ctx, rec + off + LIST_REC_ENTRIES);
        ctx->gpr[4] = entry;
        if ((s32)entry == -1) break;
        const u32 vtable = g_u32(ctx, self + UIOBJ_VTABLE);
        const u32 method = g_u32(ctx, vtable + LIST_VTABLE_METHOD);
        ctx->gpr[12] = method;
        ctx->ctr = method;
        const u32 value = guest_call(ctx, method, self, entry);
        if (guest_call(ctx, PSO3_List_ContainsShort4, self, value) != 0) { ctx->gpr[3] = 1; goto done; }   /* List_ContainsShort4 */
        i += 1;
        off += 2;
        ctx->gpr[30] = (u32)i;
        ctx->gpr[31] = off;
    }
    ctx->gpr[3] = 0;
done:
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80286368 PSO3_Object_ProcessK (8 instructions). Runs Global_SetMinus1_6530 (stores -1 at r13-0x6530); r3 is unchanged. */
void port_Object_ProcessK(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_Global_SetMinus1_6530);
    port_frame_leave(ctx, 0x10);
}

/** 80290004 PSO3_TCCEntryCounterSequence_State2_StartOrCancel (91 instructions). In a card battle (flag 4404 clear, bits 0x20
 *  of the global clear) it counts the frame in field +0x30 and, once the counter exceeds the threshold, when no shortcut is
 *  active and the pad button 2 is pressed, deletes the child (+0x38) and itself. Otherwise (not in a card battle or the
 *  checks fail) it starts the entry: sends the start packet (state 2 or 1 by field +0x34, local player index, random
 *  value) in a card battle, or calls the table-21 handler; then sets self+0x20 = 2. */
void port_TCCEntryCounterSequence_State2_StartOrCancel(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[31] = self;
    if (guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C) != 0 && guest_call(ctx, PSO3_Battle_IsFlag4404Set) == 0 && guest_call(ctx, PSO3_Global_TestBits2, CCENTRY_SEAT_MASK_BIT) == 0) {
        /* Waiting branch: convert the frame counter to float, count this frame, and cancel once it passes 900 frames. */
        const u32 count = g_u32(ctx, self + CCENTRY_FRAMES);
        g_w32(ctx, sp + CCENTRY_STK_CVT_HI, 0x43300000u);
        g_w32(ctx, sp + CCENTRY_STK_CVT_LO, count ^ 0x80000000u);
        const double bias = read_f64(ctx, CCENTRY_INT_BIAS_F64);      /* lis -0x7fbe; lfd -0x1d38 */
        set_fpr(ctx, 2, bias);
        set_fpr(ctx, 1, read_f64(ctx, sp + CCENTRY_STK_CVT_HI));
        set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - CCENTRY_POOL_CANCEL_FRAMES));
        set_fpr(ctx, 1, (float)(ctx->fpr[1] - ctx->fpr[2]));
        g_w32(ctx, self + CCENTRY_FRAMES, count + 1);
        if (ctx->fpr[1] > ctx->fpr[0]) {                  /* fcmpo + ble: NaN skips */
            if (guest_call(ctx, PSO3_ShortCut_IsActive_Thunk) == 0) {
                if (guest_call(ctx, PSO3_Pad_IsPressed, G_PAD_MAIN /* lis -0x7fb6; addi 0x2ac8; addi 0x20 */, CCENTRY_PAD_BUTTON) != 0) {
                    const u32 child = g_u32(ctx, self + CCENTRY_NPC_TALK);
                    if (child) {
                        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, child);
                        g_w32(ctx, self + CCENTRY_NPC_TALK, 0);
                    }
                    guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
                }
            }
        }
    } else {
        /* Start branch: packet state is 2 when the row field is nonzero, else 1. */
        const u32 state = g_u32(ctx, self + CCENTRY_ROW) != 0 ? 2u : 1u;
        ctx->gpr[30] = state;
        if (guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C) != 0 && guest_call(ctx, PSO3_Battle_IsFlag4404Set) == 0) {
            /* Card battle: build and send the start packet with a random 32-bit value (rand / 32768 * 2^32 as unsigned). */
            guest_call(ctx, PSO3_TCCEntryCounterSequence_InitStartPacket, sp + CCENTRY_STK_PACKET);         /* InitStartPacket */
            g_w8(ctx, sp + CCENTRY_STK_PKT_STATE, state);
            g_w8(ctx, sp + CCENTRY_STK_PKT_PLAYER, guest_call(ctx, PSO3_Battle_GetLocalPlayerIndex));   /* local player index */
            const u32 r = guest_call(ctx, SDK_rand);
            g_w32(ctx, sp + CCENTRY_STK_CVT_LO, r ^ 0x80000000u);
            const double bias = read_f64(ctx, CCENTRY_INT_BIAS_F64);
            set_fpr(ctx, 3, bias);
            g_w32(ctx, sp + CCENTRY_STK_CVT_HI, 0x43300000u);
            set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - CCENTRY_POOL_RAND_SCALE));
            set_fpr(ctx, 2, read_f64(ctx, sp + CCENTRY_STK_CVT_HI));
            set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - CCENTRY_POOL_TWO_POW_32));
            set_fpr(ctx, 2, (float)(ctx->fpr[2] - ctx->fpr[3]));
            set_fpr(ctx, 1, (float)(ctx->fpr[1] * ctx->fpr[2]));
            set_fpr(ctx, 1, (float)(ctx->fpr[0] * ctx->fpr[1]));
            g_w32(ctx, sp + CCENTRY_STK_PKT_RANDOM, guest_call(ctx, SDK___cvt_fp2unsigned));   /* __cvt_fp2unsigned(f1) */
            guest_call(ctx, PSO3_TCCEntryCounterSequence_SendStartPacket, sp + CCENTRY_STK_PACKET);         /* SendStartPacket (host: network send) */
        } else {
            guest_call(ctx, PSO3_Table21_CallHandler, state);          /* Table21_CallHandler */
        }
        guest_call(ctx, PSO3_TShopWindowBase_Set_20, self, CCENTRY_MODE_STARTED);
    }
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/** 80290170 PSO3_TCCEntryCounterSequence_OnOpen (126 instructions). Opens the card-battle entry counter. Outside battle
 *  mode 2 it plays a sound and marks itself for deletion. Otherwise it opens the shop sequence, creates the NPC talk
 *  (area 0xB, or 0xC when +0x34 is nonzero) and, for a card battle that is not yet started, shows the rule text 0x82 (not
 *  the local seat) / 0x81 (seats not ready / party cannot start) in a window and sets mode 4; else sends the ready flag
 *  when applicable and sets mode 1. Returns self. */
void port_TCCEntryCounterSequence_OnOpen(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 win_a = CCENTRY_WINDOW_ARGS_A;                            /* lis -0x7fb8; addi -0xf60 */
    const u32 win_b = CCENTRY_WINDOW_ARGS_B;                            /* lis -0x7fb8; addi -0xf68 */
    ctx->gpr[31] = self;
    ctx->gpr[30] = 0;
    if (guest_call(ctx, PSO3_GlobalFlag_TestIfBattleMode2) == 0) ctx->gpr[30] = 1;
    if (ctx->gpr[30] != 0) {
        guest_call(ctx, PSO3_SE_Play_80130608, 0x51435u /* lis 5; addi 0x1435 */, 0, 0, 0);
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
        ctx->gpr[3] = self;
    } else {
        /* Open the shop sequence, then create the NPC talk child for this row's area. */
        guest_call(ctx, PSO3_TShopSequence_OnOpen, self);
        if (g_u32(ctx, self + CCENTRY_ROW) == 0)
            g_w32(ctx, self + CCENTRY_NPC_TALK, guest_call(ctx, PSO3_NpcTalk_NewForArea, CCENTRY_NPC_AREA));
        else
            g_w32(ctx, self + CCENTRY_NPC_TALK, guest_call(ctx, PSO3_NpcTalk_NewForArea, CCENTRY_NPC_AREA_ROW1));
        /* Pick the rule text to show (0 = none): not the local seat -> 0x82; seats not ready or party cannot start -> 0x81. */
        u32 rule_text = 0;                                    /* 0 = no window path */
        if (guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C) != 0 &&
            guest_call(ctx, PSO3_Battle_IsFlag4404Set) == 0) {
            if (guest_call(ctx, PSO3_Battle_IsLocalIdxEq5BAC) == 0) {
                rule_text = CCENTRY_RULE_TEXT_NOT_LOCAL;
            } else if (guest_call(ctx, PSO3_TCCEntryCounterSequence_AllSeatsReady) == 0) {
                rule_text = CCENTRY_RULE_TEXT_NOT_READY;
            } else if (guest_call(ctx, PSO3_Party_CanStartQuest) != 1) {
                rule_text = CCENTRY_RULE_TEXT_NOT_READY;
            }
        }
        if (rule_text != 0) {
            g_w32(ctx, self + CCENTRY_WINDOW, guest_call(ctx, PSO3_TShopSequence_CreateNpcOrPlainWindow, self, win_a, win_b));
            const u32 text = guest_call(ctx, PSO3_RuleText_Get, rule_text);
            const u32 method = g_u32(ctx, g_u32(ctx, self + UIOBJ_VTABLE) + CCENTRY_VF_SET_WINDOW_TEXT);
            ctx->gpr[12] = method;
            ctx->ctr = method;
            guest_call(ctx, method, self, text, 1);           /* virtual method +0x1C (set window text) */
            guest_call(ctx, PSO3_TShopWindowBase_Set_20, self, CCENTRY_MODE_RULE_TEXT);
        } else {
            if (guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C) != 0 &&
                guest_call(ctx, PSO3_Battle_IsLocalIdxEq5BAC) != 0) {
                const u32 net = g_u32(ctx, NET_OBJECT);
                if (net != 0) guest_call(ctx, PSO3_Net_SendReadyFlagOn, net);
            }
            guest_call(ctx, PSO3_TShopWindowBase_Set_20, self, CCENTRY_MODE_READY);
        }
        ctx->gpr[3] = self;
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802903F8 PSO3_TCCEntryCounterSequence_Dtor (46 instructions). Destructor (r3 = this, r4 = delete flag): resets the
 *  vtable, marks the UI object at +0x38 for delete, closes the window, clears +0x40, clears this sequence's cell
 *  in the 0x804F2510 table (16 bytes per +0x34 row, 4 per NPC area), runs TShopSequence_OnClose, clears r13-0x4230,
 *  runs the TShopSequence destructor and frees the memory when r4 > 0. A null this does nothing. Returns this. */
void port_TCCEntryCounterSequence_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const s32 freeFlag = (s16)ctx->gpr[4];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[29] = self;
    ctx->gpr[30] = ctx->gpr[4];
    if (self != 0) {
        g_w32(ctx, self + UIOBJ_VTABLE, VTABLE_TCCEntryCounterSequence);                           /* lis -0x7fb8; addi -0xf58: vtable */
        const u32 uiObject = g_u32(ctx, self + CCENTRY_NPC_TALK);
        if (uiObject != 0) {
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, uiObject);
            g_w32(ctx, self + CCENTRY_NPC_TALK, 0);
        }
        guest_call(ctx, PSO3_Window_CloseViaThunk7Alt, self);
        ctx->gpr[31] = 0;
        g_w32(ctx, self + CCENTRY_WINDOW, 0);
        const u32 area = guest_call(ctx, PSO3_TShopSequence_GetNpcAreaId, self);
        const u32 rowOffset = g_u32(ctx, self + CCENTRY_ROW) << CCENTRY_ROW_SHIFT;
        const u32 cell = CCENTRY_CELL_TABLE + rowOffset;                       /* lis -0x7fb1; addi 0x2510 */
        g_w32(ctx, cell + (area << 2), 0);
        guest_call(ctx, PSO3_TShopSequence_OnClose, self, cell, rowOffset, area << 2);
        g_w32(ctx, G_CCENTRY_COUNTER_SEQUENCE_INSTANCE, 0);
        guest_call(ctx, PSO3_TShopSequence_Dtor, self, 0);
        if (freeFlag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 802904B0 PSO3_TCCEntryCounterSequence_Ctor (40 instructions). Constructs the entry counter: base shop sequence, vtable,
 *  fields (+0x24 = arg3, +0x34 = arg4), marks the NPC area slot in the table at 0x804F2510 and clears bit 0x20 of the
 *  global at r13-0x4080. Returns self. */
void port_TCCEntryCounterSequence_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[28] = self;
    ctx->gpr[29] = arg5;
    ctx->gpr[30] = arg6;
    guest_call(ctx, PSO3_TShopSequence_Ctor, self, arg4, arg5, arg6);
    g_w32(ctx, self + UIOBJ_VTABLE, VTABLE_TCCEntryCounterSequence);
    ctx->gpr[31] = 1;
    g_w32(ctx, self + UIOBJ_CLASS_WORD, g_u32(ctx, G_TCCENTRYCOUNTERSEQUENCE_CLASS_PTR));
    g_w32(ctx, self + CCENTRY_MODE, 0);
    g_w32(ctx, self + CCENTRY_FIELD_2C, 0);
    g_w32(ctx, self + CCENTRY_PARAM, arg5);
    g_w32(ctx, self + CCENTRY_FIELD_3C, 0);
    g_w32(ctx, self + CCENTRY_WINDOW, 0);
    g_w32(ctx, self + CCENTRY_NPC_TALK, 0);
    g_w32(ctx, self + CCENTRY_ROW, arg6);
    g_w32(ctx, self + CCENTRY_FRAMES, 0);
    const u32 area = guest_call(ctx, PSO3_TShopSequence_GetNpcAreaId, self);
    const u32 row = g_u32(ctx, self + CCENTRY_ROW) << CCENTRY_ROW_SHIFT;
    g_w32(ctx, CCENTRY_CELL_TABLE /* lis -0x7fb1; addi 0x2510 */ + row + (area << 2), 1);
    guest_call(ctx, PSO3_Global_Clear4080Bits, CCENTRY_SEAT_MASK_BIT);
    ctx->gpr[3] = self;
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 802905E8 FUN_802905E8 (11 instructions). Clears the four words at 0x804F2520..0x804F252C (row 1 of the 0x804F2510
 *  per-NPC-area table that the EntryCounterSequence destructor clears). Leaves r3 = 16. */
void port_h124_802905E8(CPUState* ctx) {
    const u32 table = CCENTRY_CELL_TABLE;                                      /* lis -0x7fb1; addi 0x2510 */
    u32 offset = 0;
    for (int i = 0; i < 4; i++) {
        g_w32(ctx, table + offset + (CCENTRY_CELL_ROW1 - CCENTRY_CELL_TABLE), 0);
        offset += 4;
    }
    ctx->gpr[3] = offset;
}

/** 802906B0 PSO3_TCCEntryCounterSequence_Create (29 instructions). Replaces the singleton at r13-0x4230: marks the old one
 *  for deletion, allocates 0x44 bytes and constructs the new counter (arg = param). Returns the new object (0 if the
 *  allocation failed). */
void port_TCCEntryCounterSequence_Create(CPUState* ctx) {
    const u32 param = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = param;
    u32 obj = g_u32(ctx, G_CCENTRY_COUNTER_SEQUENCE_INSTANCE);
    if (obj != 0) {
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, obj);
        obj = 0;
        g_w32(ctx, G_CCENTRY_COUNTER_SEQUENCE_INSTANCE, 0);
    }
    obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, CCENTRY_SIZE);
    if (obj != 0)
        obj = guest_call(ctx, PSO3_TCCEntryCounterSequence_Ctor, obj, g_u32(ctx, G_WEIGHT_OWNER_PTR), param, 0);
    g_w32(ctx, G_CCENTRY_COUNTER_SEQUENCE_INSTANCE, obj);
    ctx->gpr[3] = obj;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80291BFC PSO3_Object_AllocAndCreate (42 instructions). (self, index 0..9, a5, a6, a7): marks the old child in slot
 *  `index` (self+0x24+4*index) for deletion, allocates 0xCC bytes, builds a TAeLayer in it, stores it in the slot and
 *  clears the word at self+0x4C+4*index. Out-of-range index: nothing. Returns self + 4*index (self when out of range). */
void port_Object_AllocAndCreate(CPUState* ctx) {
    const u32 self = ctx->gpr[3], a5 = ctx->gpr[5], a6 = ctx->gpr[6], a7 = ctx->gpr[7];
    const s32 index = (s32)ctx->gpr[4];
    const u32 saved_r25 = ctx->gpr[25], saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x30);
    ctx->gpr[25] = self;
    ctx->gpr[26] = a5;
    ctx->gpr[27] = a6;
    ctx->gpr[28] = a7;
    if (index >= 0 && index < LAYERS_MAX) {
        const u32 off = (u32)index << 2;
        const u32 slot = self + off + LAYERS_CHILDREN;
        ctx->gpr[29] = off;
        ctx->gpr[30] = self + off;
        const u32 old = g_u32(ctx, slot);
        if (old != 0) guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, old);                    /* UIObject_MarkForDelete */
        u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, LAYER_SIZE);                       /* Heap_Alloc */
        ctx->gpr[31] = obj;
        if (obj != 0) {
            const u32 entry = guest_call(ctx, PSO3_Table_GetSlot1c, g_u32(ctx, self + LAYERS_TABLE), a5);   /* Table_GetSlot1c */
            obj = guest_call(ctx, PSO3_TAeLayer_CreateThunk, obj, entry, g_u32(ctx, self + LAYERS_ARG_20), a6, a7);   /* TAeLayer_CreateThunk */
            ctx->gpr[31] = obj;
        }
        g_w32(ctx, slot, obj);
        ctx->gpr[3] = self + off;
        g_w32(ctx, self + off + LAYERS_CLEARED, 0);
    }
    ctx->gpr[25] = saved_r25;
    ctx->gpr[26] = saved_r26;
    ctx->gpr[27] = saved_r27;
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/** 80299914 PSO3_StaticInit_Set4x2Default (8 instructions). Tail-style wrapper: calls PSO3_StaticInit_Set4x2 and returns its r3. */
void port_StaticInit_Set4x2Default(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_StaticInit_Set4x2);
    port_frame_leave(ctx, 0x10);
}

/* Copy loop of 802C5FE0: `count` rounds, each loads the words at +4 and +8 of the running source pointer, stores them at
 * the running destination pointer, then both pointers advance by 8. `start` is the offset of the pointers before round 1;
 * the word at `start` itself was copied before the loop (or by the previous loop). */

/** 8029BDB0 PSO3_TCCRuleSelectMenu_BuildOptionMenu (171 instructions). Fills the option list of the rule-select menu for
 *  rule `kind` (r4, clamped by ClampRuleIndex; 0..13): r3 = menu, r4 = rule index, r5 = cursor row, r6 = an existing
 *  window to refill (0 creates a new TWindowMenu), r7 = nonzero also clears the confirm flag of the existing window.
 *  One entry per option (ClampOption order): disabled when the option is not available (mask at 0x804F3548[kind]),
 *  disabled when it is not allowed (mask at 0x804F357C[kind], or for rules 4 / 5 an index beyond / below the other
 *  rule's selected option), otherwise selectable when CheckDecksAgainstRule accepts it, else added with item flag
 *  0xFFFF8080. Then scroll / fit, layout, cursor, priority; the remote side of a card battle also gets flag 0x40.
 *  Returns the window, or 0. */
void port_TCCRuleSelectMenu_BuildOptionMenu(CPUState* ctx) {
    const u32 self = ctx->gpr[3], kindArg = ctx->gpr[4], cursorArg = ctx->gpr[5], existing = ctx->gpr[6], clearFlag = ctx->gpr[7];
    u32 saved[14];
    for (int i = 0; i < 14; i++) saved[i] = ctx->gpr[18 + i];           /* r18..r31 (stmw r18) */
    const u32 sp = port_frame_enter(ctx, 0x40);
    (void)sp;
    ctx->gpr[29] = self; ctx->gpr[30] = kindArg; ctx->gpr[31] = cursorArg; ctx->gpr[19] = existing; ctx->gpr[18] = clearFlag;
    const s32 rule = (s32)guest_call(ctx, PSO3_TCCRuleSelectMenu_ClampRuleIndex, self, kindArg, cursorArg, existing, clearFlag);   /* ClampRuleIndex */
    ctx->gpr[24] = (u32)rule;
    const s32 count = (s32)guest_call(ctx, PSO3_TCCRuleSelectMenu_GetOptionCount, self, kindArg, cursorArg, existing, clearFlag);  /* GetOptionCount */
    ctx->gpr[23] = (u32)count;
    u32 window = 0;
    s32 cursor = (s32)cursorArg;
    if (rule < 0 || rule > RULEMENU_MAX_RULE) goto done;
    if (cursor >= count) cursor = count;
    ctx->gpr[31] = (u32)cursor;
    ctx->gpr[22] = existing;
    if (existing == 0) {
        window = guest_call(ctx, PSO3_TWindowMenu_Create4, RULE_MENU_TEMPLATE, (u32)count);  /* PSO3_TWindowMenu_Create4; lis -0x7fbe; addi -0x1504 */
        ctx->gpr[22] = window;
        if (window == 0) goto done;
    } else {
        window = existing;
        guest_call(ctx, PSO3_TWindowMenu_ClearItems, window);
        if (clearFlag != 0) guest_call(ctx, PSO3_TCameraEditor_ClearConfirmFlagAndRefresh, window);
    }
    {
        const u32 optionText = RULE_OPTION_TEXT_IDS + (u32)rule * RULEMENU_OPTION_TEXT_STRIDE;          /* lis -0x7fbe; addi -0x1750: text ids of this rule */
        const u32 kindOffset = kindArg << 2;
        const u32 availableMask = RULE_AVAILABLE_MASKS, allowedMask = RULE_ALLOWED_MASKS;   /* lis -0x7fb1; addi 0x3548 / 0x357C */
        u32 item = 0;
        for (s32 i = 0; i < count; i++) {
            ctx->gpr[20] = (u32)i; ctx->gpr[21] = item;
            const u32 option = guest_call(ctx, PSO3_TCCRuleSelectMenu_ClampOption, self, kindArg, (u32)i);   /* ClampOption */
            ctx->gpr[19] = option;
            const u32 shift = option & 0x3F;
            const u32 bit = shift >= 32 ? 0u : (1u << shift);           /* slw */
            if ((bit & g_u32(ctx, availableMask + kindOffset)) == 0) {
                const u32 text = guest_call(ctx, PSO3_RuleText_Get, RULEMENU_TEXT_UNAVAILABLE);
                guest_call(ctx, PSO3_TWindow_AddItemDisabled, window, text, RULEMENU_ITEM_ARG_4, item);
                item++;
                continue;
            }
            u32 allowed = (bit & g_u32(ctx, allowedMask + kindOffset)) != 0;
            if (allowed) {
                if (rule == RULEMENU_RULE_FIRST_LIMIT) {
                    const s32 other = (s32)guest_call(ctx, PSO3_TCCRuleSelectMenu_GetSelectedForRule, self, RULEMENU_RULE_SECOND_LIMIT);   /* GetSelectedForRule */
                    if ((s32)i > other) allowed = 0;
                } else if (rule == RULEMENU_RULE_SECOND_LIMIT) {
                    const s32 other = (s32)guest_call(ctx, PSO3_TCCRuleSelectMenu_GetSelectedForRule, self, RULEMENU_RULE_FIRST_LIMIT);
                    if ((s32)i < other) allowed = 0;
                }
            }
            ctx->gpr[18] = allowed;
            if (!allowed) {
                const u32 text = guest_call(ctx, PSO3_RuleText_Get, g_u32(ctx, optionText + option * 4));
                guest_call(ctx, PSO3_TWindow_AddItemDisabled, window, text, RULEMENU_ITEM_ARG_4, item);    /* AddItemDisabled */
                item++;
                continue;
            }
            const u32 slots = guest_call(ctx, PSO3_TCCRuleSelectMenu_GetEntrySlots);
            if (guest_call(ctx, PSO3_TCCRuleSelectMenu_CheckDecksAgainstRule, self, slots, (u32)rule, option) != 0) {   /* CheckDecksAgainstRule */
                const u32 text = guest_call(ctx, PSO3_RuleText_Get, g_u32(ctx, optionText + option * 4));
                guest_call(ctx, PSO3_TWindow_AddItem, window, text, RULEMENU_ITEM_ARG_4, item);
                item++;
            } else {
                const u32 text = guest_call(ctx, PSO3_RuleText_Get, g_u32(ctx, optionText + option * 4));
                guest_call(ctx, PSO3_TWindow_AddItemImpl, window, text, RULEMENU_ITEM_ARG_4, item, 0xFFFF8080u);
                item++;
            }
        }
    }
    if (rule == RULEMENU_RULE_FIRST_LIMIT || rule == RULEMENU_RULE_SECOND_LIMIT) {
        set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - RULEMENU_POOL_SCROLL_TOP));
        guest_call(ctx, PSO3_TWindow_SetScrollTop, window);
    } else {
        guest_call(ctx, PSO3_TWindowMenu_FitToEntries, window);
    }
    guest_call(ctx, PSO3_TWindow_LayoutEntriesScroll, window);
    guest_call(ctx, PSO3_TWindowMenu_SetCursorClamped, window, (u32)(s32)(s16)cursor);
    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - RULEMENU_POOL_PRIORITY));
    guest_call(ctx, PSO3_TWindowBase_SetPriorityAndReinsert, window);
    if (g_u32(ctx, self + RULEMENU_MODE) == 1) {
        if (guest_call(ctx, PSO3_Battle_IsCardBattleRemoteSide) != 0)
            guest_call(ctx, PSO3_TWindowBase_SetFlag40, window);
    }
    ctx->gpr[3] = window;
    goto leave;
done:
    ctx->gpr[3] = 0;
leave:
    for (int i = 0; i < 14; i++) ctx->gpr[18 + i] = saved[i];
    port_frame_leave(ctx, 0x40);
}

/** 802A90EC PSO3_Table21_CallHandler (23 instructions). Calls the handler stored in entry `index` (0..0x14) of the table at
 *  0x80480078; the handler receives the ADDRESS of its table entry in r3. Returns the handler's r3 (0 for a bad index). */
void port_Table21_CallHandler(CPUState* ctx) {
    const s32 index = (s32)ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    if (index < 0 || index >= TABLE21_COUNT) {
        ctx->gpr[3] = 0;
    } else {
        const u32 entry = TABLE21_HANDLERS /* lis -0x7fb8; addi 0x78 */ + ((u32)index << 2);
        if (entry != 0) {
            const u32 method = g_u32(ctx, entry);
            ctx->gpr[3] = entry;
            ctx->gpr[12] = method;
            ctx->ctr = method;
            guest_call(ctx, method, entry);
        } else {
            ctx->gpr[3] = 0;
        }
    }
    port_frame_leave(ctx, 0x10);
}

/** 802AAD98 PSO3_Object_NewZeroed (38 instructions). Allocates a 0xC4E0-byte block (OperatorNew), stores it at r13-0x41A4
 *  and zero-fills it with memset, clears the 21 words at 0x804F25D0, the words r13-0x41A8 / -0x41A0 / -0x419C / -0x418C and
 *  the 4 words at 0x804F2624, then runs Mem_ZeroThunkCViaThunk2 (its result is the return value). */
void port_Object_NewZeroed(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 block = guest_call(ctx, PSO3_OperatorNew_800A5494, NEWZEROED_BLOCK_SIZE);             /* PSO3_OperatorNew; lis 1; addi -0x3b20 */
    g_w32(ctx, G_NEWZEROED_BLOCK, block);
    guest_call(ctx, SDK_memset, block, 0, NEWZEROED_BLOCK_SIZE);
    for (u32 offset = 0; offset < 0x15 * 4; offset += 4) g_w32(ctx, NEWZEROED_WORDS_A + offset, 0);   /* lis -0x7fb1; addi 0x25d0 */
    g_w32(ctx, G_MENUSEQ_LIST_HEAD, 0);
    g_w32(ctx, G_MENUSEQ_SHARED_FLAGS, 0);
    g_w32(ctx, G_MENUSEQ_COUNT, 0);
    g_w32(ctx, G_PLAYERSEL_WINDOW, 0);
    for (u32 offset = 0; offset < 4 * 4; offset += 4) g_w32(ctx, NEWZEROED_WORDS_B + offset, 0);      /* lis -0x7fb1; addi 0x2624 */
    guest_call(ctx, PSO3_Mem_ZeroThunkCViaThunk2, 0x10, NEWZEROED_WORDS_B, 0);
    port_frame_leave(ctx, 0x10);
}

/** 802B1AD0 PSO3_TAdPlyStatusGC_UpdateLayoutA (94 instructions). Formats the status strings of player `arg2` into
 *  self+0x260/+0x270/+0x280 (+0x290 = icon index), then, by the mode word at +0x34 (1 or 2), writes them into the
 *  layout element tree at self+0x6C (+0x1C) and sets the icon text from the table at 0x8041F6E0. */
void port_TAdPlyStatusGC_UpdateLayoutA(CPUState* ctx) {
    const u32 self = ctx->gpr[3], player = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TAdPlyStatusGC_FormatStatusStringsFor, player, self + PLYSTATUS_STRINGS, self + PLYSTATUS_ICON_INDEX);       /* FormatStatusStringsFor */
    const u32 mode = g_u32(ctx, self + PLYSTATUS_MODE);
    if (mode == 1 || mode == 2) {
        static const u16 ids[2][3] = { { 0x83, 0x84, 0x85 }, { 0xD3, 0xD2, 0xD1 } };
        const u16* row = ids[mode - 1];
        const u32 icon_elem = mode == 1 ? 0x8B : 0xE0;
        for (u32 k = 0; k < 3; k++) {
            const u32 root = g_u32(ctx, self + PLYSTATUS_LAYOUT);
            guest_call(ctx, PSO3_LayoutElem_SetTextWrapped, root ? root + PLYSTATUS_ELEM_TREE : root, row[k], self + PLYSTATUS_STRINGS + 0x10 * k);   /* SetTextWrapped */
        }
        const u32 root = g_u32(ctx, self + PLYSTATUS_LAYOUT);
        if (root != 0) {
            const u32 raw = g_u8(ctx, self + PLYSTATUS_ICON_INDEX);
            const s32 icon = (s8)raw;
            ctx->gpr[3] = raw;
            if (icon >= 0 && icon < 10) {
                guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, root + PLYSTATUS_ELEM_TREE, icon_elem, g_u32(ctx, PLYSTATUS_ICON_TEXTS + (u32)icon * 4));   /* SetTextByIndex; lis -0x7fbe; addi -0x920 */
            }
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802C5E30 PSO3_TCardDemo_RecordBattleState (108 instructions). Builds the card-demo battle record (packet struct at
 *  sp+0x5A28): counts, copies the battle record, picks or loads the map data (random map not 0x10/0xA when none is
 *  set), extracts the header, copies the rules, and sends the record. */
void port_TCardDemo_RecordBattleState(CPUState* ctx) {
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const f64 s0_29 = ctx->fpr[29], s1_29 = ctx->ps1[29];
    const f64 s0_30 = ctx->fpr[30], s1_30 = ctx->ps1[30];
    const f64 s0_31 = ctx->fpr[31], s1_31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x5D40);
    port_save_fpr(ctx, sp + 0x5D30, 31);
    port_save_fpr(ctx, sp + 0x5D20, 30);
    port_save_fpr(ctx, sp + 0x5D10, 29);
    g_w32(ctx, sp + CARDDEMO_STK_COUNT_B, 0);
    g_w32(ctx, sp + CARDDEMO_STK_COUNT_A, 0);
    guest_call(ctx, PSO3_Table_CountByFlag, sp + CARDDEMO_STK_COUNT_B, sp + CARDDEMO_STK_COUNT_A);                        /* Table_CountByFlag */
    guest_call(ctx, PSO3_TCardDemo_RecordPacketCtor, sp + CARDDEMO_STK_PACKET);                              /* TCardDemo_RecordPacketCtor */
    const u32 rec = sp + CARDDEMO_STK_RECORD;
    ctx->gpr[30] = rec;
    guest_call(ctx, PSO3_TCardDemo_CopyRecord, rec, CARDDEMO_RECORD_SOURCE /* lis -0x7fb1; addi 0x2eb0 */);   /* TCardDemo_CopyRecord */
    if (guest_call(ctx, PSO3_Battle_IsFlag4404Set) != 0) {                                /* Battle_IsFlag4404Set */
        guest_call(ctx, PSO3_BattleStateBlock_Copy, sp + CARDDEMO_STK_MAPDATA, G_GAME_STATE /* lis -0x7fb1; addi -0x4098 */);   /* BattleStateBlock_Copy */
    } else if ((s32)guest_call(ctx, PSO3_BattleState_Get11C) > 0) {                     /* BattleState_Get11C */
        const u32 block = guest_call(ctx, PSO3_GetGlobal4150);                     /* GetGlobal4150 */
        if (block != 0) {
            guest_call(ctx, PSO3_BattleStateBlock_Copy, sp + CARDDEMO_STK_MAPDATA, block);
        } else {
            const u32 id = guest_call(ctx, PSO3_BattleState_Get11C);
            guest_call(ctx, PSO3_MapData_LoadCompressed, sp + CARDDEMO_STK_MAPDATA, id);                    /* MapData_LoadCompressed */
        }
    } else {
        /* no map chosen yet: random map index (neither 0x10 nor 0xA), stored in the global and loaded as 0x1F5 + index */
        set_fpr(ctx, 30, g_f32(ctx, GUEST_R2 - CARDDEMO_POOL_RAND_SCALE));
        set_fpr(ctx, 31, g_f32(ctx, GUEST_R2 - CARDDEMO_POOL_MAP_COUNT));
        ctx->gpr[31] = 0x43300000u;
        set_fpr(ctx, 29, read_f64(ctx, CARDDEMO_RANDOM_INT_BIAS_F64 /* lis -0x7fbe; lfd 0x18a0 */));
        u32 pick;
        do {
            const u32 r = guest_call(ctx, SDK_rand);
            ctx->gpr[0] = r ^ 0x80000000u;
            g_w32(ctx, sp + CARDDEMO_STK_CVT_HI, 0x43300000u);
            g_w32(ctx, sp + CARDDEMO_STK_CVT_LO, r ^ 0x80000000u);
            double f0 = (float)(read_f64(ctx, sp + CARDDEMO_STK_CVT_HI) - ctx->fpr[29]);   /* fsubs */
            f0 = (float)(ctx->fpr[30] * f0);                                /* fmuls */
            f0 = (float)(ctx->fpr[31] * f0);                                /* fmuls */
            ctx->fpr[0] = f0;
            u64 bits;
            if (ppc_fctiw(ctx, f0, true, &bits)) {                          /* fctiwz */
                union { u64 u; f64 d; } cv = { bits };
                ctx->fpr[0] = cv.d;
            } else {
                union { f64 d; u64 u; } cv = { ctx->fpr[0] };
                bits = cv.u;
            }
            g_w32(ctx, sp + CARDDEMO_STK_FCTIW_HI, (u32)(bits >> 32));
            g_w32(ctx, sp + CARDDEMO_STK_FCTIW_LO, (u32)bits);
            pick = g_u32(ctx, sp + CARDDEMO_STK_FCTIW_LO);
            ctx->gpr[29] = pick;
        } while ((s32)pick == CARDDEMO_MAP_SKIP_A || (s32)pick == CARDDEMO_MAP_SKIP_B);
        guest_call(ctx, PSO3_Global_Set407c, pick);                                 /* Global_Set407c */
        guest_call(ctx, PSO3_MapData_LoadCompressed, sp + CARDDEMO_STK_MAPDATA, pick + CARDDEMO_MAP_ID_BASE);              /* MapData_LoadCompressed */
        g_w32(ctx, sp + CARDDEMO_STK_PKT_MAP_ID, pick + CARDDEMO_MAP_ID_BASE);
    }
    guest_call(ctx, PSO3_MapData_ExtractHeader, sp + CARDDEMO_STK_MAPDATA, rec);                           /* MapData_ExtractHeader */
    g_w8(ctx, sp + CARDDEMO_STK_PKT_B4A, g_u8(ctx, sp + CARDDEMO_STK_MAP_FIELD));
    guest_call(ctx, PSO3_BattleRules_Copy, sp + CARDDEMO_STK_PKT_RULES, CARDDEMO_RULES_SOURCE /* lis -0x7fb3; addi 0x72b4 */);   /* BattleRules_Copy */
    const u32 r5 = g_u32(ctx, sp + CARDDEMO_STK_COUNT_B), r4 = g_u32(ctx, sp + CARDDEMO_STK_COUNT_A);
    g_w8(ctx, sp + CARDDEMO_STK_PKT_B49, 0);
    g_w8(ctx, sp + CARDDEMO_STK_PKT_B48, r5 + r4);
    g_w8(ctx, sp + CARDDEMO_STK_PKT_B4C, r5);
    guest_call(ctx, PSO3_TCardDemo_SendRecord, sp + CARDDEMO_STK_PACKET);                              /* TCardDemo_SendRecord */
    ctx->fpr[31] = s0_31; ctx->ps1[31] = (f64)(f32)s1_31;
    ctx->fpr[30] = s0_30; ctx->ps1[30] = (f64)(f32)s1_30;
    ctx->fpr[29] = s0_29; ctx->ps1[29] = (f64)(f32)s1_29;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x5D40);
}

/* BattleStateBlock fields (named in readability round 3). */
enum {
    GS_GROUP_TABLE = 0x2434,   /* s32 per CPU group: weight-table id (array start) */
    GAME_STATE_TEXTURE_SET = 0x59DD,   /* s8 index 0..9 into the model texture archive name table */
    DECKEDIT_SEAT_KINDS = 0x5A10,   /* s8 per seat (stride 2): seat kind, -1 = empty (first word) */
};

/** 802C5FE0 PSO3_BattleStateBlock_Copy (232 instructions). Copies the 0x5A18-byte battle state block from r4 (source) to
 *  r3 (destination), field run by field run, in ascending order (words, a few byte/halfword fields). Leaf, no frame. */
void port_BattleStateBlock_Copy(CPUState* ctx) {
    const u32 dst = ctx->gpr[3], src = ctx->gpr[4];
    g_w32(ctx, dst + 0, g_u32(ctx, src + 0));
    g_w32(ctx, dst + 4, g_u32(ctx, src + 4));
    for (u32 i = 8; i < 12; i++) g_w8(ctx, dst + i, g_u8(ctx, src + i));
    h124_g1_copy_loop(ctx, dst, src, 8, 0x20);             /* 0x0C..0x10B */
    g_w32(ctx, dst + 0x10C, g_u32(ctx, src + 0x10C));
    g_w32(ctx, dst + 0x110, g_u32(ctx, src + 0x110));
    g_w32(ctx, dst + 0x114, g_u32(ctx, src + 0x114));
    h124_g1_copy_loop(ctx, dst, src, 0x114, 0x280);        /* ..0x1517 */
    h124_g1_copy_loop(ctx, dst, src, 0x1514, 0xB4);
    h124_g1_copy_loop(ctx, dst, src, 0x1AB4, 0x12);
    h124_g1_copy_loop(ctx, dst, src, 0x1B44, 0x12);
    h124_g1_copy_loop(ctx, dst, src, 0x1BD4, 0x12);
    h124_g1_copy_loop(ctx, dst, src, 0x1C64, 0x2E);
    g_w32(ctx, dst + 0x1DD8, g_u32(ctx, src + 0x1DD8));
    h124_g1_copy_loop(ctx, dst, src, 0x1DD8, 2);
    g_w32(ctx, dst + 0x1DEC, g_u32(ctx, src + 0x1DEC));
    h124_g1_copy_loop(ctx, dst, src, 0x1DEC, 2);
    g_w32(ctx, dst + 0x1E00, g_u32(ctx, src + 0x1E00));
    h124_g1_copy_loop(ctx, dst, src, 0x1E00, 2);
    g_w32(ctx, dst + 0x1E14, g_u32(ctx, src + 0x1E14));
    h124_g1_copy_loop(ctx, dst, src, 0x1E14, 7);
    g_w32(ctx, dst + 0x1E50, g_u32(ctx, src + 0x1E50));
    h124_g1_copy_loop(ctx, dst, src, 0x1E50, 0x32);
    g_w32(ctx, dst + 0x1FE4, g_u32(ctx, src + 0x1FE4));
    h124_g1_copy_loop(ctx, dst, src, 0x1FE4, 0x21);
    g_w32(ctx, dst + 0x20F0, g_u32(ctx, src + 0x20F0));
    g_w16(ctx, dst + 0x20F4, g_u16(ctx, src + 0x20F4));
    g_w16(ctx, dst + 0x20F6, g_u16(ctx, src + 0x20F6));
    h124_g1_copy_loop(ctx, dst, src, 0x20F4, 0x67);
    g_w32(ctx, dst + 0x2430, g_u32(ctx, src + 0x2430));
    g_w32(ctx, dst + GS_GROUP_TABLE, g_u32(ctx, src + GS_GROUP_TABLE));
    g_w32(ctx, dst + 0x2438, g_u32(ctx, src + 0x2438));
    g_w32(ctx, dst + 0x243C, g_u32(ctx, src + 0x243C));
    h124_g1_copy_loop(ctx, dst, src, 0x243C, 0x64);
    h124_g1_copy_loop(ctx, dst, src, 0x275C, 0x32);
    h124_g1_copy_loop(ctx, dst, src, 0x28EC, 0x618);
    h124_g1_copy_loop(ctx, dst, src, 0x59AC, 4);
    g_w32(ctx, dst + 0x59D0, g_u32(ctx, src + 0x59D0));
    g_w32(ctx, dst + 0x59D4, g_u32(ctx, src + 0x59D4));
    g_w32(ctx, dst + 0x59D8, g_u32(ctx, src + 0x59D8));
    g_w8(ctx, dst + 0x59DC, g_u8(ctx, src + 0x59DC));
    g_w8(ctx, dst + GAME_STATE_TEXTURE_SET, g_u8(ctx, src + GAME_STATE_TEXTURE_SET));
    g_w16(ctx, dst + 0x59DE, g_u16(ctx, src + 0x59DE));
    h124_g1_copy_loop(ctx, dst, src, 0x59DC, 6);
    g_w32(ctx, dst + DECKEDIT_SEAT_KINDS, g_u32(ctx, src + DECKEDIT_SEAT_KINDS));
    g_w32(ctx, dst + 0x5A14, g_u32(ctx, src + 0x5A14));
}

/** 802CC0BC PSO3_Object_CtorThunk6 (19 instructions). Constructor: runs PSO3_TObject_Ctor, sets the vtable (+0x18),
 *  initialises the field block at +0x1C, clears +0x84. Returns r3 = self. */
void port_Object_CtorThunk6(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self);
    g_w32(ctx, self + UIOBJ_VTABLE, 0x804811D8u /* lis -0x7fb8; addi 0x11d8 */);
    guest_call(ctx, PSO3_Object_InitFields54, self + OBJ_SUB);
    g_w32(ctx, self + 0x84, 0);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802F6CC4 FUN_802f6cc4 (10 instructions). Clears four words at 0x804F6AE8. Leaves r3 = 16. */
void port_h124_802F6CC4(CPUState* ctx) {
    u32 off = 0;
    for (int i = 0; i < 4; i++) {
        g_w32(ctx, G_WORDS_F6AE8 /* lis -0x7fb1; addi 0x6ae8 */ + off, 0);
        off += 4;
    }
    ctx->gpr[3] = off;
}

/** 80305D10 PSO3_Table_Init128x6 (19 instructions). Initialises 128 six-byte records starting at r3 with
 *  Struct_Init4_0_Minus1 (halfwords 4, 0, -1). Returns the table. */
void port_Table_Init128x6(CPUState* ctx) {
    const u32 table = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[29] = table;
    for (s32 i = 0, offset = 0; i < 0x80; i++, offset += 6) {
        ctx->gpr[30] = (u32)i; ctx->gpr[31] = (u32)offset;
        guest_call(ctx, PSO3_Struct_Init4_0_Minus1, table + (u32)offset);
    }
    ctx->gpr[3] = table;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80305D94 PSO3_SysInit_Obj305d10_Init (17 instructions). Creates the 0x300-byte table once (SysAlloc + Table_Init128x6)
 *  and stores it in the small-data global -0x3AD8(r13). */
void port_SysInit_Obj305d10_Init(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    u32 table = g_u32(ctx, GLOBAL_OBJ305D10);
    if (table == 0) {
        table = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x300);                        /* SysAlloc */
        if (table != 0) table = guest_call(ctx, PSO3_Table_Init128x6, table);        /* Table_Init128x6 */
        g_w32(ctx, GLOBAL_OBJ305D10, table);
    }
    port_frame_leave(ctx, 0x10);
}
