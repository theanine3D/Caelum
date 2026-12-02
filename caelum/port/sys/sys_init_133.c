/* Hot-function batch133 (2026-11-28 recordings audit): next 50 functions of the list (earlier-audit leftovers first, by calls) (pso_ep3_ports_batch133.md). */
#include "port.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* helper from draft 1 */
static void h133_g1_split(u32 v, s32* rem, s32* quot) {
    *rem = (s32)v % 4;
    *quot = (s32)v / 4;
}

/* Address of the table entry for slot index v: 0x80423BF0 (lis -0x7fbe; addi 0x3bf0) + rem * 8 + quot * 4. */
static u32 h133_g1_slot_addr(u32 v) {
    s32 rem, quot;
    h133_g1_split(v, &rem, &quot);
    return G_HELD_PLATE_LAYOUTS + (u32)(rem * 8) + (u32)(quot * 4);
}

/* helper from draft 3 */
/* remainder of a signed value divided by 4, computed exactly as the original does (slwi/subf/rotlwi/add) */
static u32 h133_g3_rem4(u32 value) {
    const u32 sign = value >> 31;
    u32 m = (value << 30) - sign;
    m = (m << 2) | (m >> 30);
    return m + sign;
}

/* Fields of the virtual-object layout used by the destructor-style helpers below. */
enum {
    OBJ_VTABLE = 0x18,          /* TObject-derived objects: vtable pointer (slot 2 at +8 is the deleting destructor) */
    OBJ_VTABLE_SLOT_DTOR = 8,   /* byte offset of the deleting-destructor slot inside a vtable */
    OBJ_VTABLE_ALT = 0x14       /* resource objects (TResourceBase family) keep the vtable at +0x14 */
};

/* TCCAdAeMultiPlyMoveFile fields (names as in sys/window_meseta.c, sys/battle.c and sys/ccad_multi_ply_chr_select.c)
 * shared by the replace/update/build/place functions. */
enum {
    MOVEFILE_STATE = 0x34,      /* s32 screen state / page: 1 or 2 selects the layout variant */
    MOVEFILE_RUN_FLAG = 0x60,   /* also the scene handle passed to TAeLayer_Create for the three layers below */
    MOVEFILE_LAYER_A = 0x64,    /* AE layer created with id 0x5F */
    MOVEFILE_LAYER_B = 0x68,    /* AE layer created with id 0x5D (draws the character model) */
    MOVEFILE_LAYOUT = 0x6C,     /* AE layer object that receives the texts and slot layers */
    MOVEFILE_OWNER = 0x70,      /* resource handle used to create the slot AE layers */
    MOVEFILE_LAYER_74 = 0x74,   /* layer whose element is attached for the used save slots 4..7 */
    MOVEFILE_CURSOR_COL = 0x254,/* u32: cursor column (0..1) */
    MOVEFILE_CURSOR_ROW = 0x258,/* u32: cursor row (0..3) */
    MOVEFILE_NAME_A = 0x25C,    /* char[16] */
    MOVEFILE_NAME_B = 0x26C,    /* char[16] */
    MOVEFILE_NAME_C = 0x27C,    /* char[16] */
    MOVEFILE_SELECTED = 0x28C,  /* u8: -1 = nothing selected */
    MOVEFILE_BOX_TEXT_42 = 0x290,   /* text drawn into layout element 0x42 */
    MOVEFILE_BOX_TEXT_45 = 0x2A0,   /* text drawn into layout element 0x45 */
    MOVEFILE_BOX_TEXT_44 = 0x2B0,   /* text drawn into layout element 0x44 (only when set) */
    MOVEFILE_BOX_TEXT_43 = 0x2C0,   /* text drawn into layout element 0x43 (only when set) */
    MOVEFILE_P1_NAME_A = 0x4C, MOVEFILE_P1_NAME_B = 0x49, MOVEFILE_P1_NAME_C = 0x4A, MOVEFILE_P1_CLEAR = 0x54,   /* layout element ids, page 1 */
    MOVEFILE_P2_NAME_A = 0x8E, MOVEFILE_P2_NAME_B = 0x85, MOVEFILE_P2_NAME_C = 0x86, MOVEFILE_P2_CLEAR = 0x97,   /* layout element ids, page 2 */
    MOVEFILE_SLOT_POS = 0x2D0,  /* 2x4 grid of 0x30-byte transforms */
    MOVEFILE_SLOT_ROW_STRIDE = 0x60,
    MOVEFILE_SLOT_COL_STRIDE = 0x30,
    MOVEFILE_CARD_OBJ = 0x450,  /* Ae object that is positioned */
    MOVEFILE_COL = 0x454,       /* s16 column of cell A (index / 4) */
    MOVEFILE_ROW = 0x456,       /* s16 row of cell A (index % 4) */
    MOVEFILE_COL_B = 0x458,     /* s16 column of cell B */
    MOVEFILE_ROW_B = 0x45A,     /* s16 row of cell B */
    MOVEFILE_POS = 0x45C,       /* vec3 current Ae position (x at +0x45C, y at +0x460) */
    MOVEFILE_POS_Y = 0x460,
    MOVEFILE_VEL = 0x468,       /* f32 per-step x delta */
    MOVEFILE_VEL_Y = 0x46C,     /* f32 per-step y delta */
    MOVEFILE_ANIM_FRAME = 0x470,
    MOVEFILE_FLAGS = 0x498      /* bit 0 set once the Ae object is placed */
};

/* TAeLayer: the embedded layout element / card object (what the LayoutElem_* and CardObj_* calls take) starts here. */
enum { AELAYER_ELEM = 0x1C };

/* Scenario object: the used-chunk (choice) stack is embedded at +0x1C (names as in sys/sys_init_84.c, battle/live_card.c). */
enum {
    SCENARIO_USED_LIST = 0x1C,
    SCENARIO_CHUNKS = 0x84,     /* -> the list of chunks */
    TABLE_INDEX = 0x54,         /* used-list field (relative to the list) set to 1 / reset by InitFields54 */
    TABLE_ACTIVE = 0x58         /* used-list field: non-zero while a choice is active */
};

/* Character-info packet: stack slots (frame 0x470) and fields of the current game data (names as in sys/obj_cmmain_menu.c). */
enum {
    CINFO_STK_TRADE = 0x8,
    CINFO_STK_ROOM = 0x20,
    CINFO_STK_PROFILE = 0x9C,
    CINFO_STK_CARD_RECORD = 0x148,
    CINFO_STK_CARD_BODY = 0x14C,
    CINFO_STK_CARD_SHORTS = 0x24C,
    CINFO_STK_CARD_W1 = 0x25C,
    CINFO_STK_CARD_W2 = 0x260,
    CINFO_STK_AUTOREPLY = 0x264,
    CINFO_STK_AUTOREPLY_ON = 0x265,
    CINFO_STK_AUTOREPLY_TEXT = 0x268,
    CINFO_GD_CARD_SHORTS = 0x1148,
    CINFO_GD_CARD_W1 = 0x1158,
    CINFO_GD_CARD_W2 = 0x115C,
    CINFO_GD_CARD_BODY = 0x1164,
    CINFO_GD_TRADE_COUNTERS = 0x128C,
    CINFO_GD_EXTRA_BLOCK = 0x1390
};

/* helper from draft 5 */
/* 802DD9FC body: returns the r3 the original leaves. See the port below. */
static u32 h133_g5_ReplaceAe(CPUState* ctx, u32 elem, u32 idx, u32 kind, u32 sub) {
    ctx->gpr[24] = elem; ctx->gpr[28] = idx; ctx->gpr[29] = sub;
    if ((s32)kind < 0 || (s32)kind >= 2) return elem;
    if ((s32)sub < 0 || (s32)sub >= 4) return elem;
    const u32 kind4 = kind << 2;                                    /* r31 */
    const u32 slot = sub + kind4;                                   /* r30 */
    ctx->gpr[31] = kind4; ctx->gpr[30] = slot;
    if ((s32)slot < 0 || (s32)slot >= 7) return elem;
    const u32 state = g_u32(ctx, elem + MOVEFILE_STATE);
    if (state != 1 && state != 2) return elem;
    const u32 notFirst = (state != 1) ? 1u : 0u;                    /* r25: subfic/addic/subfe = (state != 1) */
    const u32 tab = G_MOVEFILE_HELD_WORDS /* lis -0x7fb1; addi 0x5f78 */;      /* r27: the four live AE layer objects */
    const u32 off = idx << 2;                                       /* r26 */
    ctx->gpr[25] = notFirst; ctx->gpr[26] = off; ctx->gpr[27] = tab;
    const u32 old = g_u32(ctx, tab + off);
    if (old != 0) {
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, old);
        g_w32(ctx, tab + off, 0);
    }
    const u32 layerData = g_u32(ctx, G_MOVEFILE_LAYER_RESOURCE_IDS /* lis -0x7fbe; addi 0x3c80 */ + off);
    const u32 layer = guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, elem + MOVEFILE_OWNER), layerData, 0x10);
    g_w32(ctx, tab + off, layer);
    ctx->gpr[3] = g_u32(ctx, tab + off);
    if (ctx->gpr[3] == 0) return 0;
    guest_call(ctx, PSO3_CardObjFlags_Set80, ctx->gpr[3] + AELAYER_ELEM);
    const u32 parent = g_u32(ctx, elem + MOVEFILE_LAYOUT);
    if (parent != 0) {
        u32 child = g_u32(ctx, tab + off);
        if (child != 0) child += AELAYER_ELEM;
        const u32 base = G_HELD_PLATE_LAYOUTS /* lis -0x7fbe; addi 0x3bf0 */ + (notFirst << 5);
        const u32 kindData = g_u32(ctx, base + (sub << 3) + kind4);
        guest_call(ctx, PSO3_LayoutElem_SetKind4, parent + AELAYER_ELEM, kindData, child, 0);
    }
    const u32 rec = G_MOVEFILE_HELD_PAIRS /* lis -0x7fb1; addi 0x5f58 */ + (idx << 3);
    g_w32(ctx, rec, 0);
    g_w32(ctx, rec + 4, slot);
    return rec;
}

/** 8001A99C PSO3_SysInit_1a990_Term (8 instructions). Tail helper: calls PSO3_Global_Clear5e18 (which zeroes the
 *  small-data word at -0x5E18(r13)); r3 passes through untouched. */
void port_SysInit_1a990_Term(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_Global_Clear5e18, arg3);
    port_frame_leave(ctx, 0x10);
}

/** 8001B2B8 PSO3_SysInit_BattleParamBuffers_Term (18 instructions). Frees the battle-parameter buffer at
 *  -0x5E10(r13) (if any, and clears the pointer), then zeroes the four words at -0x5E0C..-0x5E00(r13). */
void port_SysInit_BattleParamBuffers_Term(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 buffer = g_u32(ctx, G_BATTLE_PARAM_BUFFER);
    ctx->gpr[3] = buffer;
    if (buffer != 0) {
        guest_call(ctx, PSO3_OperatorDelete_800A546C, buffer);
        g_w32(ctx, G_BATTLE_PARAM_BUFFER, 0);
    }
    g_w32(ctx, G_BATTLE_PARAM_SECTION0_PTR, 0);
    g_w32(ctx, G_BATTLE_PARAM_SECTION1_PTR, 0);
    g_w32(ctx, G_BATTLE_PARAM_SECTION2_PTR, 0);
    g_w32(ctx, G_BATTLE_PARAM_SECTION3_PTR, 0);
    port_frame_leave(ctx, 0x10);
}

/* Stack frame of port_TCameraCtrl_ApplyLookAt (three vec3 of f32), camera object field and constant-pool offsets. */
enum {
    STK_DIR = 0x08,             /* eye - target (vec3), used for the degeneracy test */
    STK_TARGET = 0x14,          /* look-at target (vec3) */
    STK_EYE = 0x20,             /* eye position (vec3) */
    CAMCTRL_FOV = 0x19C,  /* camera object: projection angle passed to the projection setup */
    CPOOL_ZERO = 0x7E40,        /* GUEST_R2 - x: f32 0.0 */
    CPOOL_ONE = 0x7E3C,         /* f32 1.0: nudge amount / projection aspect */
    CPOOL_FOV = 0x7E14,         /* f32 1.1333334: projection near/fov parameter */
    CPOOL_FAR = 0x7E10          /* f32 21000.0: far plane */
};

/** 80020684 PSO3_TCameraCtrl_ApplyLookAt (78 instructions). Builds eye (base + optional offset) and look-at target in a
 * local frame, nudges degenerate (zero-length / vertical) directions, sets the projection from the camera's angle and
 * calls the MTXLookAt wrapper. r3 = camera object, r4 = optional eye offset vec3 (or 0). */
void port_TCameraCtrl_ApplyLookAt(CPUState* ctx) {
    const u32 self = ctx->gpr[3], offset = ctx->gpr[4];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    const u32 base = G_CAM_LOOK_BLOCK;               /* lis -0x7fb7; addi 0x6568 */
    ctx->gpr[31] = self;
    float eye_x = g_f32(ctx, base), eye_y = g_f32(ctx, base + 4), eye_z = g_f32(ctx, base + 8);
    write_f32(ctx, sp + STK_EYE, eye_x);
    write_f32(ctx, sp + STK_EYE + 4, eye_y);
    write_f32(ctx, sp + STK_EYE + 8, eye_z);
    if (offset != 0) {
        write_f32(ctx, sp + STK_EYE, (float)(eye_x + g_f32(ctx, offset)));
        write_f32(ctx, sp + STK_EYE + 4, (float)(eye_y + g_f32(ctx, offset + 4)));
        write_f32(ctx, sp + STK_EYE + 8, (float)(eye_z + g_f32(ctx, offset + 8)));
    }
    const float ex = g_f32(ctx, sp + STK_EYE), ey = g_f32(ctx, sp + STK_EYE + 4), ez = g_f32(ctx, sp + STK_EYE + 8);
    const float tx = (float)(g_f32(ctx, base + 0x0C) + ex);   /* look-at target = eye + offset stored in the table */
    const float ty = (float)(g_f32(ctx, base + 0x10) + ey);
    const float tz = (float)(g_f32(ctx, base + 0x14) + ez);
    write_f32(ctx, sp + STK_TARGET, tx);
    write_f32(ctx, sp + STK_TARGET + 4, ty);
    write_f32(ctx, sp + STK_TARGET + 8, tz);
    write_f32(ctx, sp + STK_DIR, (float)(ex - tx));    /* direction eye - target */
    write_f32(ctx, sp + STK_DIR + 4, (float)(ey - ty));
    write_f32(ctx, sp + STK_DIR + 8, (float)(ez - tz));
    guest_call(ctx, PSO3_Nj_Vec3_LengthSq_80387384, sp + STK_DIR);       /* Nj_Vec3_LengthSq -> f1 */
    const float zero = g_f32(ctx, GUEST_R2 - CPOOL_ZERO);
    const float nudge = g_f32(ctx, GUEST_R2 - CPOOL_ONE);
    if (zero == (float)ctx->fpr[1]) {
        write_f32(ctx, sp + STK_TARGET + 8, (float)(g_f32(ctx, sp + STK_TARGET + 8) + nudge));
    }
    if (zero == g_f32(ctx, sp + STK_DIR) && zero == g_f32(ctx, sp + STK_DIR + 8)) {
        write_f32(ctx, sp + STK_TARGET + 8, (float)(g_f32(ctx, sp + STK_TARGET + 8) + nudge));
    }
    const u32 angle = g_u32(ctx, self + CAMCTRL_FOV);
    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - CPOOL_FOV));
    set_fpr(ctx, 2, g_f32(ctx, GUEST_R2 - CPOOL_ONE));
    set_fpr(ctx, 3, g_f32(ctx, GUEST_R2 - CPOOL_FAR));
    guest_call(ctx, 0x80384BB4u, angle);
    guest_call(ctx, 0x8038499Cu, sp + STK_EYE, sp + STK_TARGET, G_CAM_UP_VEC /* lis -0x7fb7; addi 0x6644 */);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x40);
}

/* Camera-object table entry fields written by port_Vec3_Copy_ThunkU. */
enum {
    CAMTAB_OBJECT = 0x14,       /* G_CAM_OBJ_TABLE + 0x14: pointer to the camera-shot object */
    CAMOBJ_VEC_A = 0x6C,        /* vec3 copied from the first argument */
    CAMOBJ_VEC_B = 0x78,        /* vec3 copied from the second argument */
    CAMOBJ_RECORD_WORD = 0x88   /* word copied from record + 4 */
};

/** 800228AC PSO3_Vec3_Copy_ThunkU (24 instructions). (r3 = vec A, r4 = vec B, r5 = record): when the object
 *  pointer at 0x80434AD8+0x14 is set, copies vec A to obj+0x6C, vec B to obj+0x78 and the word at record+4 to
 *  obj+0x88. r3 ends as obj+0x78 (or unchanged when there is no object). */
void port_Vec3_Copy_ThunkU(CPUState* ctx) {
    const u32 vecA = ctx->gpr[3], vecB = ctx->gpr[4], record = ctx->gpr[5];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    const u32 table = G_CAM_OBJ_TABLE;                                  /* lis -0x7fbd; addi 0x4ad8 */
    ctx->gpr[6] = table;
    ctx->gpr[29] = vecB;
    ctx->gpr[30] = record;
    const u32 object = g_u32(ctx, table + CAMTAB_OBJECT);
    ctx->gpr[31] = object;
    if (object != 0) {
        guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, object + CAMOBJ_VEC_A, vecA);
        guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, object + CAMOBJ_VEC_B, vecB);
        g_w32(ctx, object + CAMOBJ_RECORD_WORD, g_u32(ctx, record + 4));
    }
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 80026284 PSO3_SysInit_RankingBuffers_Term (19 instructions). Frees the two ranking buffers (small data -0x5D64 and -0x5D68) when set and clears the pointers. */
void port_SysInit_RankingBuffers_Term(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[3] = g_u32(ctx, G_RANKING_DATA_PTR);
    if (ctx->gpr[3] != 0) {
        guest_call(ctx, PSO3_SysFree_8002C634, ctx->gpr[3]);
        g_w32(ctx, G_RANKING_DATA_PTR, 0);
    }
    ctx->gpr[3] = g_u32(ctx, G_RANKING_SUMMARY_PTR);
    if (ctx->gpr[3] != 0) {
        guest_call(ctx, PSO3_SysFree_8002C634, ctx->gpr[3]);
        g_w32(ctx, G_RANKING_SUMMARY_PTR, 0);
    }
    port_frame_leave(ctx, 0x10);
}

/** 800303E8 PSO3_SysInit_IceEffModel_Term (14 instructions). Releases (with delete) the ice-effect model held in the small-data
 *  slot -0x5CE0(r13) and clears the slot; r3 is 0 when the slot was already empty. */
void port_SysInit_IceEffModel_Term(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 model = g_u32(ctx, G_ICE_EFF_MODEL);
    ctx->gpr[3] = model;
    if (model != 0) {
        guest_call(ctx, PSO3_TBinModel_Release, model, 1);    /* PSO3_TBinModel_Release(model, delete=1) */
        g_w32(ctx, G_ICE_EFF_MODEL, 0);
    }
    port_frame_leave(ctx, 0x10);
}

/* Constant-pool offsets (GUEST_R2 - x) used by port_Fog_TermSystem. */
enum {
    CPOOL_FOG_NEAR = 0x7614,    /* f32 1000.0: default fog range start */
    CPOOL_FOG_FAR = 0x7610      /* f32 10000.0: default fog range end */
};

/** 8004E07C PSO3_TFogCtrl_EOR_Dtor (22 instructions). Destructor: sets the vtable, runs TObject_Dtor, frees the object
 * when the delete flag (r4 > 0 as s16) is set. Returns self. */
void port_TFogCtrl_EOR_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TFogCtrl_EOR);   /* lis -0x7fbc; addi -0x4320 */
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);  /* TObject_Dtor(self, 0) */
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);   /* Heap_Free */
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8004E120 PSO3_Object_MarkForDelete_Thunk20 (13 instructions). Marks the global UI object (r13-0x5BD0) for deletion
 * if set and clears the global. */
void port_Object_MarkForDelete_Thunk20(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 obj = g_u32(ctx, G_GLOBAL_UI_OBJECT);
    ctx->gpr[3] = obj;
    if (obj != 0) guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, obj);   /* UIObject_MarkForDelete */
    g_w32(ctx, G_GLOBAL_UI_OBJECT, 0);
    port_frame_leave(ctx, 0x10);
}

/** 8004F778 PSO3_Fog_TermSystem (22 instructions). Shuts the fog system down: releases the fog UI object and the heap block in
 * r13-0x5bd8, resets the fog colour to white (-1) and range, runs the fog default setup (0x803912D8) and disables fog. */
void port_Fog_TermSystem(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Stub_Nop_ED);
    /* release the fog UI object (global -0x5BD0) */
    guest_call(ctx, PSO3_Object_MarkForDelete_Thunk20);
    /* delete the fog heap block and clear its slot */
    const u32 block = g_u32(ctx, G_FOG_ENTRIES);
    ctx->gpr[3] = block;
    if (block != 0) guest_call(ctx, PSO3_OperatorDelete_800A546C, block);
    ctx->gpr[0] = 0;
    g_w32(ctx, G_FOG_ENTRIES, 0);
    /* fog colour back to white, range back to 1000..10000 */
    guest_call(ctx, PSO3_Nj_FogSetColor_80391230, 0xFFFFFFFFu);         /* PSO3_Nj_FogSetColor(-1) */
    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - CPOOL_FOG_NEAR));
    set_fpr(ctx, 2, g_f32(ctx, GUEST_R2 - CPOOL_FOG_FAR));
    guest_call(ctx, PSO3_Nj_FogSetRange_80391264);                      /* PSO3_Nj_FogSetRange(f1, f2) */
    guest_call(ctx, 0x803912D8u);                                         /* fog default setup */
    /* finally switch fog off */
    guest_call(ctx, PSO3_Fog_Disable_800FB938);
    port_frame_leave(ctx, 0x10);
}

/** 8005E7F8 PSO3_SysInit_ItemSystem_Term (25 instructions). Shuts the item system down: item load, two SysFree thunks, the object at -0x5B48 (deleted and freed), the buffer at -0x5B54 (operator delete), and clears the flag at -0x5B58. */
void port_SysInit_ItemSystem_Term(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* shut down the item loader and release its buffers */
    guest_call(ctx, PSO3_TItemLoad_ShutdownAndClear);
    guest_call(ctx, PSO3_SysFree_ThunkAF);
    guest_call(ctx, PSO3_SysFree_ThunkAE);
    /* delete and free the object at -0x5B48 */
    ctx->gpr[3] = g_u32(ctx, G_ITEM_SYSTEM_OBJ);
    if (ctx->gpr[3] != 0) {
        guest_call(ctx, PSO3_Object_DeleteAndFree, ctx->gpr[3], 1);
        g_w32(ctx, G_ITEM_SYSTEM_OBJ, 0);
    }
    /* operator-delete the buffer at -0x5B54 */
    ctx->gpr[3] = g_u32(ctx, G_ITEM_TABLE_PTR);
    if (ctx->gpr[3] != 0) {
        guest_call(ctx, PSO3_OperatorDelete_800A546C, ctx->gpr[3]);
        g_w32(ctx, G_ITEM_TABLE_PTR, 0);
    }
    g_w32(ctx, G_ITEM_TABLE_COUNT, 0);
    port_frame_leave(ctx, 0x10);
}

/** 8005ED3C PSO3_ItemBuff_ReleaseAndDelete (22 instructions). Releases the item buffer, then deletes the two buffers of the table at
 *  0x8049A9C0 and zeroes both slots. */
void port_ItemBuff_ReleaseAndDelete(CPUState* ctx) {
    const u32 old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    guest_call(ctx, PSO3_ItemBuff_Release);                  /* PSO3_ItemBuff_Release (takes no argument) */
    const u32 table = G_BUFFER_TABLE_A9C0;                 /* lis -0x7fb6; addi -0x5640 */
    ctx->gpr[29] = table;
    ctx->gpr[30] = 0;
    for (u32 i = 0; i != 2; i++) {
        ctx->gpr[28] = i;
        ctx->gpr[31] = i * 4;
        guest_call(ctx, PSO3_OperatorDelete_800A546C, g_u32(ctx, table + i * 4));
        g_w32(ctx, table + i * 4, 0);
    }
    ctx->gpr[28] = old28; ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 8005F85C PSO3_TItemPmtManager_FreeDropTables (33 instructions). Deletes the five drop-table buffers held in
 *  small-data words -0x5B1C, -0x5B24, -0x5B28, -0x5B2C and -0x5B30-0x10 (zeroing each pointer, and -0x5B20),
 *  then clears the bit set at -0x5B18(r13). r3 ends as that address. */
void port_TItemPmtManager_FreeDropTables(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* delete the drop-table buffers one by one, clearing each slot (the next pointer is read before the previous slot is cleared, as the original does) */
    guest_call(ctx, PSO3_OperatorDelete_800A546C, g_u32(ctx, G_DROP_TABLE_U16_ARRAY));
    u32 p = g_u32(ctx, G_DROP_TABLE_BUF_40);
    g_w32(ctx, G_DROP_TABLE_U16_ARRAY, 0);
    guest_call(ctx, PSO3_OperatorDelete_800A546C, p);
    p = g_u32(ctx, G_DROP_TABLE_AUX_PTRS);
    g_w32(ctx, G_DROP_TABLE_BUF_40, 0);
    g_w32(ctx, SMALL_DATA(-0x5B20), 0);
    guest_call(ctx, PSO3_OperatorDelete_800A546C, p);
    p = g_u32(ctx, G_DROP_TABLE_PTRS);
    g_w32(ctx, G_DROP_TABLE_AUX_PTRS, 0);
    guest_call(ctx, PSO3_OperatorDelete_800A546C, p);
    p = g_u32(ctx, G_SD_DROP_TABLE_5B30);
    g_w32(ctx, G_DROP_TABLE_PTRS, 0);
    if (p != 0) guest_call(ctx, PSO3_OperatorDelete_800A546C, p - 0x10);            /* the block starts 0x10 before the pointer */
    g_w32(ctx, G_SD_DROP_TABLE_5B30, 0);
    /* finally clear the bit set at -0x5B18 */
    guest_call(ctx, PSO3_Bits32_Clear_80019AAC, G_DROP_TABLE_BITS);
    ctx->gpr[3] = G_DROP_TABLE_BITS;
    port_frame_leave(ctx, 0x10);
}

/** 80060FE4 PSO3_TItemLoad_ShutdownAndClear (14 instructions). Destroys the bit-set object at -0x5B04(r13)
 *  (ClearAndDelete with r4 = 1), zeroes the pointer, then shuts the item loader down and releases the item
 *  buffers. */
void port_TItemLoad_ShutdownAndClear(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* destroy the bit set and clear its pointer */
    guest_call(ctx, PSO3_Bits32_ClearAndDelete, g_u32(ctx, G_TITEMLOAD_BITS_OBJ), 1);
    g_w32(ctx, G_TITEMLOAD_BITS_OBJ, 0);
    /* shut the loader down, then release the item buffers */
    guest_call(ctx, PSO3_TItemLoad_Shutdown);
    guest_call(ctx, PSO3_ItemBuff_ReleaseAndDelete);
    port_frame_leave(ctx, 0x10);
}

/** 80061934 PSO3_TItemDisconnectCtrl_FreeCategoryBuffers (15 instructions). Deletes the two category buffers
 * (r13-0x5ADC, r13-0x5AE0) and clears the globals. */
void port_TItemDisconnectCtrl_FreeCategoryBuffers(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_OperatorDelete_800A546C, g_u32(ctx, G_ITEM_STAR_CATEGORY_COUNTS));       /* OperatorDelete */
    const u32 second = g_u32(ctx, G_ITEM_STAR_TABLE);
    g_w32(ctx, G_ITEM_STAR_CATEGORY_COUNTS, 0);
    guest_call(ctx, PSO3_OperatorDelete_800A546C, second);
    g_w32(ctx, G_ITEM_STAR_TABLE, 0);
    port_frame_leave(ctx, 0x10);
}

/* TItemDrop fields. */
enum {
    ITEMDROP_BITSET = 0x1C,     /* bit-set object, destroyed with ClearAndDelete */
    ITEMDROP_BUFFERS = 0x20,    /* pointer to an array of 17 heap buffers */
    ITEMDROP_BUFFER_COUNT = 0x11
};

/** 80062D44 PSO3_TItemDrop_Dtor (48 instructions). Destructor of the item-drop object (r3 = self, r4 = delete flag): resets the
 *  vtable, frees the bit set, two global buffers and the 17 entries of the pointer array at +0x20, calls the TObject destructor and
 *  frees the object when the flag (low 16 bits, signed) is positive. Returns self. */
void port_TItemDrop_Dtor(CPUState* ctx) {
    const u32 old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    ctx->gpr[28] = self;
    ctx->gpr[29] = flags;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TItemDrop);                       /* lis -0x7fbc; addi -0x1928: the class vtable */
        guest_call(ctx, PSO3_Bits32_ClearAndDelete, g_u32(ctx, self + ITEMDROP_BITSET), 1);
        g_w32(ctx, self + ITEMDROP_BITSET, 0);
        guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, g_u32(ctx, G_ITEM_PT_ARG));
        const u32 second = g_u32(ctx, G_ITEM_RT_ARG);
        g_w32(ctx, G_ITEM_PT_ARG, 0);
        guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, second);
        ctx->gpr[31] = 0;
        ctx->gpr[30] = 0;
        g_w32(ctx, G_ITEM_RT_ARG, 0);
        for (u32 i = 0; i != ITEMDROP_BUFFER_COUNT; i++) {
            ctx->gpr[30] = i;
            ctx->gpr[31] = i * 4;
            guest_call(ctx, PSO3_SysFree_8002C634, g_u32(ctx, g_u32(ctx, self + ITEMDROP_BUFFERS) + i * 4));
        }
        guest_call(ctx, PSO3_OperatorDelete_800A546C, g_u32(ctx, self + ITEMDROP_BUFFERS));
        g_w32(ctx, self + ITEMDROP_BUFFERS, 0);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);                       /* PSO3_TObject_Dtor(self, 0) */
        if ((s16)flags > 0)
            guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[28] = old28; ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 8006A818 PSO3_TItemLoad_FreeTexCaches (29 instructions). Operator-deletes the buffer at -0x5AA4, then destroys (virtual slot 2 of the vtable at +0x14, flag 1) the objects at -0x5AA8 and -0x5AAC when set, and clears all three pointers. */
void port_TItemLoad_FreeTexCaches(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_OperatorDelete_800A546C, g_u32(ctx, G_TITEMLOAD_TEX_BUFFER));       /* PSO3_OperatorDelete (also for null) */
    ctx->gpr[3] = g_u32(ctx, G_TITEMLOAD_TEX_CACHE_B);
    if (ctx->gpr[3] != 0) {
        const u32 obj = ctx->gpr[3];
        const u32 method = g_u32(ctx, g_u32(ctx, obj + OBJ_VTABLE_ALT) + OBJ_VTABLE_SLOT_DTOR);
        ctx->gpr[12] = method; ctx->ctr = method;
        guest_call(ctx, method, obj, 1);
    }
    ctx->gpr[3] = g_u32(ctx, G_TITEMLOAD_TEX_CACHE_A);
    if (ctx->gpr[3] != 0) {
        const u32 obj = ctx->gpr[3];
        const u32 method = g_u32(ctx, g_u32(ctx, obj + OBJ_VTABLE_ALT) + OBJ_VTABLE_SLOT_DTOR);
        ctx->gpr[12] = method; ctx->ctr = method;
        guest_call(ctx, method, obj, 1);
    }
    g_w32(ctx, G_TITEMLOAD_TEX_CACHE_A, 0);
    g_w32(ctx, G_TITEMLOAD_TEX_CACHE_B, 0);
    g_w32(ctx, G_TITEMLOAD_TEX_BUFFER, 0);
    port_frame_leave(ctx, 0x10);
}

/** 8006AACC PSO3_TNjModelLoader_Dtor (22 instructions). Destructor: sets the vtable at +0x14, runs the base destructor, frees the object when the delete flag (arg4, signed 16 bit) is positive. Returns self. */
void port_TNjModelLoader_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE_ALT, G_ADXF_VTABLE_A /* lis -0x7fbc; addi -0x14a4 */);
        guest_call(ctx, PSO3_TResourceBase_Dtor, self, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8006AC3C PSO3_TGvrTextureLoader_Dtor (22 instructions). (r3 = this, r4 = delete flag): for a non-null
 *  object sets the vtable pointer to 0x8043EB6C, runs the base-class destructor (flag 0) and frees the object
 *  when the (signed 16-bit) flag is positive. Returns this. */
void port_TGvrTextureLoader_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE_ALT, G_ADXF_VTABLE_B);                       /* lis -0x7fbc; addi -0x1494 */
        guest_call(ctx, PSO3_TResourceBase_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8006B0E0 PSO3_TItemLoad_FreeModelCache (11 instructions). Deletes the model cache buffer in slot -0x5AB4(r13) and clears it. */
void port_TItemLoad_FreeModelCache(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_OperatorDelete_800A546C, g_u32(ctx, G_TITEMLOAD_MODEL_CACHE));
    g_w32(ctx, G_TITEMLOAD_MODEL_CACHE, 0);
    port_frame_leave(ctx, 0x10);
}

/** 8006B904 PSO3_TItemLoad_Shutdown (36 instructions). Shuts the item loader down: deletes one buffer, destroys the two objects
 *  (virtual destructor, slot 2 of the vtable at +0x18, delete flag 1), releases the bin model, zeroes the five globals and frees the
 *  texture and model caches. */
void port_TItemLoad_Shutdown(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_OperatorDelete_800A546C, g_u32(ctx, G_PMT_FX_SLOT_USED));
    const u32 slots[2] = { G_PMT_FX_OWNER, G_ITEM_LIST_A };
    for (int i = 0; i < 2; i++) {
        const u32 obj = g_u32(ctx, slots[i]);
        ctx->gpr[3] = obj;
        if (obj != 0) {
            const u32 vtable = g_u32(ctx, obj + OBJ_VTABLE);
            const u32 method = g_u32(ctx, vtable + OBJ_VTABLE_SLOT_DTOR);
            ctx->gpr[12] = method;
            ctx->ctr = method;
            guest_call(ctx, method, obj, 1);                       /* virtual destructor(self, 1) */
        }
    }
    guest_call(ctx, PSO3_TBinModel_Release, g_u32(ctx, G_ITEM_MODEL), 1);   /* PSO3_TBinModel_Release(model, 1) */
    g_w32(ctx, G_ITEM_ID_TABLE_AUX, 0);
    g_w32(ctx, G_ITEM_MODEL, 0);
    g_w32(ctx, G_PMT_FX_OWNER, 0);
    g_w32(ctx, G_ITEM_LIST_A, 0);
    g_w32(ctx, G_PMT_FX_SLOT_USED, 0);
    guest_call(ctx, PSO3_TItemLoad_FreeTexCaches);                                  /* PSO3_TItemLoad_FreeTexCaches (ignores its arguments) */
    guest_call(ctx, PSO3_TItemLoad_FreeModelCache);
    port_frame_leave(ctx, 0x10);
}

/** 8006F020 PSO3_TItemPmtManager_UnloadMagMotionAndEditor (16 instructions). Destroys the RelPrs file object at
 *  -0x5AA0(r13) (flag 1), frees the buffer at -0x5A98(r13) if set, then zeroes the three words -0x5AA0, -0x5A9C
 *  and -0x5A98. */
void port_TItemPmtManager_UnloadMagMotionAndEditor(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_RelPrsFile_Dtor, g_u32(ctx, G_MAG_EDIT_OBJ), 1);
    guest_call(ctx, PSO3_SysFreeIfNotNull_Thunk4, g_u32(ctx, G_MAG_MOTION_TABLE));
    g_w32(ctx, G_MAG_EDIT_OBJ, 0);
    g_w32(ctx, G_MAG_EDIT_FIRST_WORD, 0);
    g_w32(ctx, G_MAG_MOTION_TABLE, 0);
    port_frame_leave(ctx, 0x10);
}

/** 80073A14 PSO3_TItemPmtManager_UnloadTable50x2C (11 instructions). Frees the 50x0x2C table pointer (r13-0x5A80)
 * if not null and clears it. */
void port_TItemPmtManager_UnloadTable50x2C(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_SysFreeIfNotNull_Thunk4, g_u32(ctx, G_ITEM_PMT_ENTRY_BASE));       /* SysFreeIfNotNull_Thunk4 */
    g_w32(ctx, G_ITEM_PMT_ENTRY_BASE, 0);
    port_frame_leave(ctx, 0x10);
}

/** 8007456C PSO3_List_ReleaseSeven (27 instructions). For the seven object pointers at 0x8049A9E8: calls the
 *  object's virtual destructor (vtable at +0x18, slot at +8, argument 1) when the pointer is set, then clears the
 *  slot. */
void port_List_ReleaseSeven(CPUState* ctx) {
    const u32 old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    const u32 table = G_LOCKCOUNT_CTRL_TABLE;                                  /* lis -0x7fb6; addi -0x5618 */
    ctx->gpr[29] = table;
    ctx->gpr[30] = 0;
    for (u32 i = 0; i < 7; i++) {
        ctx->gpr[28] = i;
        ctx->gpr[31] = i * 4;
        const u32 object = g_u32(ctx, table + i * 4);
        ctx->gpr[3] = object;
        if (object != 0) {
            const u32 method = g_u32(ctx, g_u32(ctx, object + OBJ_VTABLE) + OBJ_VTABLE_SLOT_DTOR);
            ctx->gpr[12] = method;
            ctx->ctr = method;
            guest_call(ctx, method, object, 1);
        }
        g_w32(ctx, table + i * 4, 0);
    }
    ctx->gpr[28] = old28; ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 8007633C PSO3_Object_DeleteAndFree (25 instructions). Deletes the two global buffers (r13-0x5A60, r13-0x5A5C),
 * clears them and frees the object itself when the flag (r4 as s16) is positive. Returns self. */
void port_Object_DeleteAndFree(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self != 0) {
        guest_call(ctx, PSO3_OperatorDelete_800A546C, g_u32(ctx, G_STATS_TABLE_DEFAULT_8057C4C0));   /* OperatorDelete */
        const u32 second = g_u32(ctx, G_STATS_TABLE_SCENE_F_8057C4C4);
        g_w32(ctx, G_STATS_TABLE_DEFAULT_8057C4C0, 0);
        guest_call(ctx, PSO3_OperatorDelete_800A546C, second);
        ctx->gpr[3] = 0;
        g_w32(ctx, G_STATS_TABLE_SCENE_F_8057C4C4, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);     /* SysFree */
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80077E08 PSO3_ItemPMT_Unload (13 instructions). Destroys the PMT file object at -0x5A58 (dtor with flag 1) and clears the pointer and the neighbouring word -0x5A54. */
void port_ItemPMT_Unload(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_RelPrsFile_Dtor, g_u32(ctx, G_ITEMPMT_FILE_OBJ), 1);
    g_w32(ctx, G_ITEMPMT_FILE_OBJ, 0);
    g_w32(ctx, G_GAME_ITEM_PMT, 0);
    port_frame_leave(ctx, 0x10);
}

/** 80077E3C PSO3_TItemPmtManager_TermItemPMTAndDrop (18 instructions). Calls virtual method +8 (delete, arg 1) of the
 * object at r13-0x5A50 if set, clears the pointer, then unloads the ItemPMT. */
void port_TItemPmtManager_TermItemPMTAndDrop(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 obj = g_u32(ctx, G_ITEM_DROP_OBJ);
    ctx->gpr[3] = obj;
    if (obj != 0) {
        const u32 vtable = g_u32(ctx, obj + OBJ_VTABLE);
        const u32 method = g_u32(ctx, vtable + OBJ_VTABLE_SLOT_DTOR);
        ctx->gpr[12] = method;
        ctx->ctr = method;
        guest_call(ctx, method, obj, 1);
    }
    g_w32(ctx, G_ITEM_DROP_OBJ, 0);
    guest_call(ctx, PSO3_ItemPMT_Unload);               /* ItemPMT_Unload */
    port_frame_leave(ctx, 0x10);
}

/** 80077F20 PSO3_OperatorDelete_Thunk6 (15 instructions). Deletes the two heap blocks in r13-0x5A44 and r13-0x5A48 and clears
 * both globals (the first is cleared before the second block is read). */
void port_OperatorDelete_Thunk6(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_OperatorDelete_800A546C, g_u32(ctx, G_ITEMKT_NAME_BUF));
    ctx->gpr[0] = 0;
    const u32 second = g_u32(ctx, G_ITEMKT_ADX_HANDLE);
    ctx->gpr[3] = second;
    g_w32(ctx, G_ITEMKT_NAME_BUF, 0);
    guest_call(ctx, PSO3_OperatorDelete_800A546C, second);
    ctx->gpr[0] = 0;
    g_w32(ctx, G_ITEMKT_ADX_HANDLE, 0);
    port_frame_leave(ctx, 0x10);
}

/** 80078D64 PSO3_Object_ReleaseGlobal5a40 (17 instructions). If the object in r13-0x5A40 exists, calls its virtual destructor-like
 * method (vtable at +0x18, slot at +8) with r4 = 1; then clears the global. */
void port_Object_ReleaseGlobal5a40(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 obj = g_u32(ctx, SMALL_DATA(-0x5A40));
    ctx->gpr[3] = obj;
    if (obj != 0) {
        const u32 vtable = g_u32(ctx, obj + OBJ_VTABLE);
        const u32 method = g_u32(ctx, vtable + OBJ_VTABLE_SLOT_DTOR);
        ctx->gpr[12] = method;
        ctx->ctr = method;
        guest_call(ctx, method, obj, 1);
    }
    ctx->gpr[0] = 0;
    g_w32(ctx, SMALL_DATA(-0x5A40), 0);
    port_frame_leave(ctx, 0x10);
}

/* Item-record / TItemType0B fields. */
enum {
    ITEMREC_TYPE = 2,           /* record byte: item sub-type (4 = one slot layout, 5..6 = another) */
    ITEM_FIELD_D4 = 0x1D4   /* half-word set to -1 for types >= 4 */
};

/** 80087680 PSO3_TItemType0B_Ctor (45 instructions). (r3 = this, r5 = item record): builds the equip-sub base,
 *  sets the vtable to 0x80444D48 and picks the slot bytes by record type (+2): 4 -> (2,1), 5..6 -> (3,2),
 *  otherwise (2,3); types >= 4 also set the half-word at +0x1D4 to -1. Returns this. */
void port_TItemType0B_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], record = ctx->gpr[5];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = record;
    guest_call(ctx, PSO3_TItemEquipSub_Ctor, self, arg4, record);
    g_w32(ctx, self + OBJ_VTABLE, G_VTABLE_TITEMTYPE0B);                           /* lis -0x7fbc; addi 0x4d48 */
    const u32 type = g_u8(ctx, record + ITEMREC_TYPE);
    if (type == 4) guest_call(ctx, PSO3_TItemEquip_SetSlotBytes, self, 0, 2, 1);
    else if (type > 4 && type < 7) guest_call(ctx, PSO3_TItemEquip_SetSlotBytes, self, 0, 3, 2);
    else guest_call(ctx, PSO3_TItemEquip_SetSlotBytes, self, 0, 2, 3);
    if (g_u8(ctx, record + ITEMREC_TYPE) >= 4) guest_call(ctx, PSO3_Object_SetHalf1d4, self, 0xFFFFFFFFu);
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80087734 PSO3_TItemType0B_New (22 instructions). Allocates a 0x200-byte item object and constructs it from the
 * template record r3 (using the class at r13-0x5054). Returns the object or 0. */
void port_TItemType0B_New(CPUState* ctx) {
    const u32 record = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = record;
    if (record != 0) {
        const u32 mem = guest_call(ctx, PSO3_Heap58B0_Alloc, 0x200);        /* Heap58B0_Alloc */
        if (mem != 0) {
            const u32 kind = g_u32(ctx, G_WEIGHT_OWNER_PTR);
            guest_call(ctx, PSO3_TItemType0B_Ctor, mem, kind, record);        /* TItemType0B_Ctor */
        } else {
            ctx->gpr[3] = 0;
        }
    } else {
        ctx->gpr[3] = 0;
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8008C30C PSO3_Tree_ResetAndDestroy (17 instructions). r3 = tree root, r4 = target count. With a root: stores r4 and zero in the
 *  walk-state globals, runs the recursive destroy and returns the node recorded in -0x5A20(r13); null root returns 0. */
void port_Tree_ResetAndDestroy(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 root = ctx->gpr[3], target = ctx->gpr[4];
    if (root == 0) {
        ctx->gpr[3] = 0;
    } else {
        g_w32(ctx, G_TREE_DESTROY_TARGET, target);
        g_w32(ctx, SMALL_DATA(-0x5A28), 0);
        g_w32(ctx, SMALL_DATA(-0x5A20), 0);
        guest_call(ctx, PSO3_Tree_DestroyRecursive, root);                        /* PSO3_Tree_DestroyRecursive (loads the globals itself) */
        ctx->gpr[3] = g_u32(ctx, SMALL_DATA(-0x5A20));
    }
    port_frame_leave(ctx, 0x10);
}

/** 8008EA68 PSO3_LightEntry_Free (13 instructions). Frees the block in r13-0x59DC (if any) and clears the global. */
void port_LightEntry_Free(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 block = g_u32(ctx, G_LIGHT_ENTRY_DATA);
    ctx->gpr[3] = block;
    if (block != 0) {
        guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, block);
        ctx->gpr[0] = 0;
        g_w32(ctx, G_LIGHT_ENTRY_DATA, 0);
    }
    port_frame_leave(ctx, 0x10);
}

/* Fields of the time-stamped object built by port_Object_CreateWithTime. */
enum {
    TIMEOBJ_CREATED = 0x1C,     /* creation time, seconds since 2000 */
    TIMEOBJ_CREATED_COPY = 0x20,/* copy of the creation time */
    TIMEOBJ_GAMEDATA = 0x24,    /* current game data pointer */
    TIMEOBJ_BYTE = 0x28         /* byte cleared at creation */
};

/** 800926D8 PSO3_Object_CreateWithTime (28 instructions). Constructs a TObject at r3 (parent r4), sets its vtable,
 * stamps the creation time (seconds since 2000) at +0x1C/+0x20 and the current game data at +0x24, clears +0x28 and the
 * global r13-0x5914. Returns self. */
void port_Object_CreateWithTime(CPUState* ctx) {
    const u32 self = ctx->gpr[3], parent = ctx->gpr[4];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, parent);                   /* TObject_Ctor(self, parent) */
    g_w32(ctx, self + OBJ_VTABLE, G_VTABLE_TCALENDARCOUNTDOWNTIMER);                         /* lis -0x7fbc; addi 0x69f0 */
    guest_call(ctx, PSO3_GetCalendarTime, sp + 8);                         /* GetCalendarTime */
    guest_call(ctx, PSO3_Time_ToSecondsSince2000, sp + 8, self + TIMEOBJ_CREATED);            /* Time_ToSecondsSince2000 */
    g_w32(ctx, self + TIMEOBJ_CREATED_COPY, g_u32(ctx, self + TIMEOBJ_CREATED));
    const u32 data = guest_call(ctx, PSO3_GetCurrentGameData_Thunk4, g_u32(ctx, G_GAME_HUD_SEAT));   /* GetCurrentGameData_Thunk4 */
    g_w32(ctx, self + TIMEOBJ_GAMEDATA, data);
    ctx->gpr[3] = self;
    g_w8(ctx, self + TIMEOBJ_BYTE, 0);
    g_w32(ctx, G_CALTIMER_WINDOW, 0);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 800953F0 PSO3_SendCharInfoPacket2 (91 instructions). Builds the character-info blocks (trade counters, profile text, lobby room, auto-reply text, card record, 7 halfwords + 2 words of guest card data) on the stack and sends them with PSO3_SendCharDataPacket (network send). */
void port_SendCharInfoPacket2(CPUState* ctx) {
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x470);
    const u32 gd = guest_call(ctx, PSO3_GetCurrentGameData, 0xFFFF);
    ctx->gpr[31] = gd;
    guest_call(ctx, SDK_memset, sp + CINFO_STK_TRADE, 0, 0x18);
    const u32 flagsObj = g_u32(ctx, G_GAME_HUD_SEAT);
    const u32 tf = guest_call(ctx, PSO3_GameData_TestFlags10_ThunkL, flagsObj);
    g_w32(ctx, sp + CINFO_STK_TRADE, tf != 0 ? 1u : 0u);
    guest_call(ctx, PSO3_PackTradeCounters, gd + CINFO_GD_TRADE_COUNTERS, sp + CINFO_STK_TRADE);
    guest_call(ctx, SDK_memset, sp + CINFO_STK_PROFILE, 0, 0xAC);
    const u32 prof = guest_call(ctx, PSO3_GetProfilePtr);
    guest_call(ctx, SDK_strncpy, sp + CINFO_STK_PROFILE, prof, 0xAC);
    guest_call(ctx, SDK_memset, sp + CINFO_STK_ROOM, 0, 0x7C);
    guest_call(ctx, PSO3_Lobby_FindValidRoomByGuildCard, sp + CINFO_STK_ROOM);
    guest_call(ctx, SDK_memset, sp + CINFO_STK_AUTOREPLY, 0, 0x204);
    if ((s32)guest_call(ctx, PSO3_AutoReply_IsEnabled) != 0) {
        g_w8(ctx, sp + CINFO_STK_AUTOREPLY_ON, 1);
        const u32 text = guest_call(ctx, PSO3_AutoReply_GetText);
        guest_call(ctx, SDK_strncpy, sp + CINFO_STK_AUTOREPLY_TEXT, text, 0x200);
    }
    guest_call(ctx, SDK_memset, sp + CINFO_STK_CARD_RECORD, 0, 0x11C);
    guest_call(ctx, PSO3_CopyCardRecord, sp + CINFO_STK_CARD_BODY, gd + CINFO_GD_CARD_BODY);
    for (u32 i = 0; i < 7; i++)                                     /* halfwords gd+0x1148.. -> sp+0x24C.. */
        g_w16(ctx, sp + CINFO_STK_CARD_SHORTS + 2 * i, g_u16(ctx, gd + CINFO_GD_CARD_SHORTS + 2 * i));
    g_w32(ctx, sp + CINFO_STK_CARD_W1, g_u32(ctx, gd + CINFO_GD_CARD_W1));
    g_w32(ctx, sp + CINFO_STK_CARD_W2, g_u32(ctx, gd + CINFO_GD_CARD_W2));
    const u32 ident = guest_call(ctx, PSO3_GetCurrentIdentity_8011B56C);
    guest_call(ctx, PSO3_SendCharDataPacket, g_u32(ctx, G_NET_OBJECT), ident, sp + CINFO_STK_CARD_RECORD, sp + CINFO_STK_TRADE, sp + CINFO_STK_ROOM,
               sp + CINFO_STK_AUTOREPLY, sp + CINFO_STK_PROFILE, gd + CINFO_GD_EXTRA_BLOCK);                 /* PSO3_SendCharDataPacket */
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x470);
}

/** 80099368 PSO3_Heap_AllocFromViaThunk2 (10 instructions). Allocates arg3 bytes from the heap object stored at -0x58B0 (PSO3_Heap_AllocFrom(heap, size)); returns its result. */
void port_Heap_AllocFromViaThunk2(CPUState* ctx) {
    const u32 size = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_Heap_AllocFrom_8009E8B4, g_u32(ctx, G_HEAP_DEFAULT), size);
    port_frame_leave(ctx, 0x10);
}

/** 8009D1EC PSO3_LockOnCursor_FreeModel (17 instructions). Releases the model at -0x58C8 (flag 1) when set, clears it, and clears the neighbouring words -0x58C4 and -0x58C0. */
void port_LockOnCursor_FreeModel(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[3] = g_u32(ctx, G_SD_LOCKON_MODEL);
    if (ctx->gpr[3] != 0) {
        guest_call(ctx, PSO3_TBinModel_Release, ctx->gpr[3], 1);
        g_w32(ctx, G_SD_LOCKON_MODEL, 0);
    }
    g_w32(ctx, G_SD_LOCKON_ENTRY_A, 0);
    g_w32(ctx, G_SD_LOCKON_ENTRY_B, 0);
    port_frame_leave(ctx, 0x10);
}

/** 800B2908 PSO3_SysInit_FieldObjRegistry_Term (9 instructions). Clears the field object registry, then all 16 slots. */
void port_SysInit_FieldObjRegistry_Term(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_FieldObjRegistry_Clear);
    guest_call(ctx, PSO3_Slots_ClearAll16);
    port_frame_leave(ctx, 0x10);
}

/* Splits the table index v of the layout-slot tables into (v % 4, v / 4) with C (truncating) semantics, as the original's
 * slwi/srwi/rotlwi/srawi/addze sequence does. */

/** 802D322C PSO3_DeckCard_AddFromDraft (149 instructions). Applies the result of a card draft to the story/battle state: depending
 *  on the battle mode (-0x440C(r13)) and the scene id it removes/returns cards, bumps deck counters and applies story events. */
void port_DeckCard_AddFromDraft(CPUState* ctx) {
    const u32 old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 scenario = guest_call(ctx, PSO3_Scenario_GetCurrent);
    const u32 story = scenario + SCENARIO_USED_LIST;                              /* r29 */
    ctx->gpr[29] = story;
    const u32 battle = guest_call(ctx, PSO3_BattleState_Get11C);
    ctx->gpr[31] = battle;
    const s32 scene = (s32)guest_call(ctx, PSO3_Scene_GetCurrentId_802304C4);
    ctx->gpr[30] = (u32)scene;
    const int early = scene >= 0 && scene < 0x13;                  /* r28 */
    ctx->gpr[28] = early;
    if (early) {
        g_w32(ctx, story + 0x60, 0);
        g_w32(ctx, story + 0x64, 0xFFFFFFFFu);
    }
    if (guest_call(ctx, PSO3_Battle_Is440cEq2) == 0) {                       /* PSO3_Battle_Is440cEq2 == 0 */
        const u32 bs = guest_call(ctx, PSO3_BattleState_Get11C);
        ctx->gpr[30] = bs;
        guest_call(ctx, PSO3_Card_RemoveOrReturnByKind, bs, 1, 1);                    /* PSO3_Card_RemoveOrReturnByKind(bs, 1, 1) */
        if (guest_call(ctx, PSO3_Battle_PlayerHasFlagIfMode2) != 0)
            guest_call(ctx, PSO3_Card_RemoveOrReturnByKind, bs, 2, 1);
        guest_call(ctx, PSO3_Card_RemoveByKindIfOwned);                              /* PSO3_Card_RemoveByKindIfOwned (no arguments) */
    } else if (early) {
        if (guest_call(ctx, PSO3_Battle_PlayerHasFlagIfMode2) != 0 && g_u32(ctx, story + TABLE_ACTIVE) != 0) {
            if (guest_call(ctx, PSO3_ChoiceStack_PeekTop, story, sp + 8, 0, 0, 0) != 0) {
                const u32 cur = guest_call(ctx, PSO3_Scenario_GetCurrent);
                const u32 chunk = guest_call(ctx, PSO3_ChunkList_GetNth, g_u32(ctx, cur + SCENARIO_CHUNKS), g_u32(ctx, sp + 8));   /* ChunkList_GetNth */
                if (g_u32(ctx, chunk + 8) == 2)
                    guest_call(ctx, PSO3_StoryEvent_ApplyResult);                  /* PSO3_StoryEvent_ApplyResult (no arguments) */
            }
        }
    } else if (scene == 0x16 || scene == 0x14 || scene == 0x15) {
        if (guest_call(ctx, PSO3_Battle_PlayerHasFlagIfMode2) == 0) {
            guest_call(ctx, PSO3_Object_InitFields54, story);
        } else {
            g_w32(ctx, story + TABLE_INDEX, 1);
            if ((s32)guest_call(ctx, PSO3_Object_Get0Word, story) <= 0) {
                guest_call(ctx, PSO3_Card_RemoveOrReturnByKind, battle, 1, 1);
                guest_call(ctx, PSO3_Card_RemoveOrReturnByKind, battle, 2, 1);
                u32 id = g_u32(ctx, G_STORY_SIDE_WORD) != 0 ? 0x2D : 0x2C;
                ctx->gpr[30] = id;
                guest_call(ctx, PSO3_DeckID_Set, id, guest_call(ctx, PSO3_DeckID_Get, id) + 1);    /* DeckID_Set(id, DeckID_Get(id) + 1) */
                id = g_u32(ctx, G_STORY_SIDE_WORD) != 0 ? 0x2B : 0x2A;
                ctx->gpr[30] = id;
                guest_call(ctx, PSO3_DeckID_Set, id, guest_call(ctx, PSO3_DeckID_Get, id) + 1);
                const u32 enabled = guest_call(ctx, PSO3_TCCRuleSelectMenu_IsDeckCheckEnabled_Thunk, 0);               /* IsDeckCheckEnabled_Thunk(0) */
                const s32 index = (s32)guest_call(ctx, PSO3_Table80422788_FindIndex, (u32)(s32)(s16)enabled);   /* Table80422788_FindIndex */
                if (index < 0x18) {
                    ctx->gpr[30] = (u32)index;
                    guest_call(ctx, PSO3_DeckID_Set, (u32)index, guest_call(ctx, PSO3_DeckID_Get, (u32)index) + 1);
                }
                const u32 kind = (u32)g_s8(ctx, G_GAME_STATE + 0xA);       /* lis -0x7fb1; addi -0x4098, +0xa (extsb) */
                guest_call(ctx, PSO3_Card_RemoveOrReturnByKind_Thunk2, g_u32(ctx, G_STORY_SIDE_WORD), kind);
                guest_call(ctx, PSO3_GlobalFlag_Assign_Thunk5_Thunk, battle);
            } else {
                if (g_u32(ctx, story + TABLE_ACTIVE) != 0)
                    guest_call(ctx, PSO3_StoryEvent_ApplyResult);
                if (g_u32(ctx, story + 0x60) == 0) {
                    guest_call(ctx, PSO3_DeckCard_AddBatch);                  /* PSO3_DeckCard_AddBatch (no arguments) */
                    guest_call(ctx, PSO3_Object_InitFields54, story);
                }
            }
        }
    }
    ctx->gpr[28] = old28; ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/* Constant-pool offsets of port_CardObj_PlaceAeWithParticles (the object fields are the MOVEFILE_* ones above). */
enum {
    CPOOL_PLACE_STEPS = 0x32C4, /* f32 30.0: number of steps the move takes */
    CPOOL_PLACE_SCALE = 0x32C8  /* f32 0.999: Ae scale */
};

/** 802DD65C PSO3_CardObj_PlaceAeWithParticles (109 instructions). (r3 = card object, r4 = cell index A, r5 = cell
 *  index B): when the Ae object at +0x450 exists, splits the two indices into grid column/row (index / 4 and
 *  index % 4, stored as half-words at +0x454/+0x456 and +0x458/+0x45A), and if all four are in range
 *  (column 0..1, row 0..3) copies the start position from the grid, stores the per-step delta (+0x468/+0x46C),
 *  positions the Ae object, resets its particle control from the 16-byte block at 0x80423CB8, zeroes +0x470 and
 *  sets bit 0 of +0x498. */
void port_CardObj_PlaceAeWithParticles(CPUState* ctx) {
    const u32 self = ctx->gpr[3], indexA = ctx->gpr[4], indexB = ctx->gpr[5];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    if (g_u32(ctx, self + MOVEFILE_CARD_OBJ) != 0) {
        const u32 signB = indexB >> 31;
        g_w16(ctx, self + MOVEFILE_COL, (u32)((s32)indexA / 4));
        g_w16(ctx, self + MOVEFILE_ROW, h133_g3_rem4(indexA));
        g_w16(ctx, self + MOVEFILE_COL_B, (u32)((s32)indexB / 4));
        g_w16(ctx, self + MOVEFILE_ROW_B, h133_g3_rem4(indexB));
        ctx->gpr[3] = signB;                                        /* r3 left by the sign-bit extraction */
        const s32 a = g_s16(ctx, self + MOVEFILE_COL);
        const s32 b = g_s16(ctx, self + MOVEFILE_COL_B);
        if (a >= 0 && a < 2 && b >= 0 && b < 2) {
            const s32 c = g_s16(ctx, self + MOVEFILE_ROW);
            ctx->gpr[3] = (u32)c;
            if (c >= 0 && c < 4) {
                const s32 d = g_s16(ctx, self + MOVEFILE_ROW_B);
                if (d >= 0 && d < 4) {
                    const u32 from = self + (u32)(c * MOVEFILE_SLOT_ROW_STRIDE + a * MOVEFILE_SLOT_COL_STRIDE + MOVEFILE_SLOT_POS);
                    const u32 to = self + (u32)(d * MOVEFILE_SLOT_ROW_STRIDE + b * MOVEFILE_SLOT_COL_STRIDE + MOVEFILE_SLOT_POS);
                    const float step = g_f32(ctx, GUEST_R2 - CPOOL_PLACE_STEPS);
                    float delta = g_f32(ctx, to) - g_f32(ctx, from);
                    delta = delta / step;
                    write_f32(ctx, self + MOVEFILE_VEL, delta);
                    delta = g_f32(ctx, to + 4) - g_f32(ctx, from + 4);
                    delta = delta / step;
                    set_fpr(ctx, 0, delta);
                    set_fpr(ctx, 1, g_f32(ctx, to + 4));
                    set_fpr(ctx, 2, step);
                    write_f32(ctx, self + MOVEFILE_VEL_Y, delta);
                    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + MOVEFILE_POS, from);
                    u32 ae = g_u32(ctx, self + MOVEFILE_CARD_OBJ);
                    guest_call(ctx, PSO3_Object_Clear4Bits678, ae + AELAYER_ELEM);
                    ae = g_u32(ctx, self + MOVEFILE_CARD_OBJ);
                    set_fpr(ctx, 1, g_f32(ctx, self + MOVEFILE_POS));
                    set_fpr(ctx, 2, g_f32(ctx, self + MOVEFILE_POS_Y));
                    guest_call(ctx, PSO3_CardObj_SetXY18_8024F2E0, ae + AELAYER_ELEM);
                    ae = g_u32(ctx, self + MOVEFILE_CARD_OBJ);
                    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - CPOOL_PLACE_SCALE));
                    guest_call(ctx, PSO3_Ae_SetF20_8024F264, ae + AELAYER_ELEM);
                    const u32 block = 0x80423CB8u;                                      /* lis -0x7fbe; addi 0x3cb8 */
                    g_w32(ctx, sp + 8, g_u32(ctx, block));
                    g_w32(ctx, sp + 0xC, g_u32(ctx, block + 4));
                    g_w32(ctx, sp + 0x10, g_u32(ctx, block + 8));
                    g_w32(ctx, sp + 0x14, g_u32(ctx, block + 12));
                    ae = g_u32(ctx, self + MOVEFILE_CARD_OBJ);
                    guest_call(ctx, PSO3_AeObj_UpdateParticleCtrl34_8024F2A0, ae + AELAYER_ELEM, sp + 8);
                    g_w32(ctx, self + MOVEFILE_ANIM_FRAME, 0);
                    g_w32(ctx, self + MOVEFILE_FLAGS, g_u32(ctx, self + MOVEFILE_FLAGS) | 1);
                }
            }
        }
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 802DD9FC PSO3_LayoutElem_ReplaceAeLayer (82 instructions). Replaces AE layer object number arg4 of the layout element arg3 (state at +0x34 must be 1 or 2) with a new layer for kind arg5 (0..1) / sub arg6 (0..3): marks the old one for deletion, creates the new one, sets flag 0x80, attaches it to the parent at +0x6C, and records the slot pair in the table at 0x804F5F58. */
void port_LayoutElem_ReplaceAeLayer(CPUState* ctx) {
    const u32 elem = ctx->gpr[3], idx = ctx->gpr[4], kind = ctx->gpr[5], sub = ctx->gpr[6];
    u32 old[8];
    for (int i = 0; i < 8; i++) old[i] = ctx->gpr[24 + i];
    const u32 sp = port_frame_enter(ctx, 0x30);
    (void)sp;
    const u32 r3 = h133_g5_ReplaceAe(ctx, elem, idx, kind, sub);
    ctx->gpr[3] = r3;
    for (int i = 0; i < 8; i++) ctx->gpr[24 + i] = old[i];
    port_frame_leave(ctx, 0x30);
}

/** 802DE034 PSO3_TAdPlyStatusGC_UpdateLayoutC (94 instructions). Formats the player's status strings into
 * self+0x25C/0x26C/0x27C/0x28C (r4 = player) and, for layout mode 1 or 2 (self+0x34), writes them into the layout
 * element texts (ids 0x4C/0x49/0x4A resp. 0x8E/0x85/0x86) plus a table text (id 0x54 / 0x97) chosen by the byte at
 * self+0x28C when it is 0..9. */
void port_TAdPlyStatusGC_UpdateLayoutC(CPUState* ctx) {
    const u32 self = ctx->gpr[3], player = ctx->gpr[4];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TAdPlyStatusGC_FormatStatusStringsFor, player, self + MOVEFILE_NAME_A, self + MOVEFILE_SELECTED);   /* FormatStatusStringsFor */
    const s32 mode = g_s32(ctx, self + MOVEFILE_STATE);
    if (mode == 1 || mode == 2) {
        const u32 id0 = mode == 1 ? MOVEFILE_P1_NAME_A : MOVEFILE_P2_NAME_A;
        const u32 id1 = mode == 1 ? MOVEFILE_P1_NAME_B : MOVEFILE_P2_NAME_B;
        const u32 id2 = mode == 1 ? MOVEFILE_P1_NAME_C : MOVEFILE_P2_NAME_C;
        const u32 id3 = mode == 1 ? MOVEFILE_P1_CLEAR : MOVEFILE_P2_CLEAR;
        const u32 offs[3] = { MOVEFILE_NAME_A, MOVEFILE_NAME_B, MOVEFILE_NAME_C };
        const u32 ids[3] = { id0, id1, id2 };
        for (int i = 0; i < 3; i++) {
            const u32 layout = g_u32(ctx, self + MOVEFILE_LAYOUT);
            ctx->gpr[3] = layout ? layout + AELAYER_ELEM : 0;
            guest_call(ctx, PSO3_LayoutElem_SetTextWrapped, ctx->gpr[3], ids[i], self + offs[i]);   /* LayoutElem_SetTextWrapped */
        }
        const u32 layout = g_u32(ctx, self + MOVEFILE_LAYOUT);
        if (layout != 0) {
            const u32 raw = g_u8(ctx, self + MOVEFILE_SELECTED);
            ctx->gpr[3] = raw;
            const s32 index = (s32)(s8)raw;
            if (index >= 0 && index < 10) {
                const u32 text = g_u32(ctx, G_AD_PLY_STATUS_TEXT_IDS + ((u32)index << 2));   /* lis -0x7fbe; addi 0x3b58 */
                guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, layout + AELAYER_ELEM, id3, text);        /* LayoutElem_SetTextByIndex */
            }
        }
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802DE764 PSO3_TCCAdAeMultiPlyMoveFile_BuildLayout_Internal (272 instructions). When the screen state (+0x34) is 1, rebuilds the
 * multiplayer move-file layout: recreates the three AE layers (+0x64, +0x68, +0x6C), fills the texts, cursor, slot layers
 * (0x804F5F78 table) and slot images. self = r3. */
void port_TCCAdAeMultiPlyMoveFile_BuildLayout_Internal(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[31] = self;
    if (g_s32(ctx, self + MOVEFILE_STATE) != 1) { ctx->gpr[3] = self; goto done; }

    /* drop the old layers */
    for (u32 off = MOVEFILE_LAYER_A; off <= MOVEFILE_LAYOUT; off += 4) {
        const u32 layer = g_u32(ctx, self + off);
        ctx->gpr[3] = layer;
        if (layer != 0) {
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, layer);
            g_w32(ctx, self + off, 0);
        }
    }
    /* create the new ones */
    g_w32(ctx, self + MOVEFILE_LAYER_A, guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + MOVEFILE_RUN_FLAG), 0x5F, 1));
    g_w32(ctx, self + MOVEFILE_LAYER_B, guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + MOVEFILE_RUN_FLAG), 0x5D, 1));
    g_w32(ctx, self + MOVEFILE_LAYOUT, guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + MOVEFILE_RUN_FLAG), 0x1D, 0x10));
    const u32 missing = guest_call(ctx, PSO3_TCCAdAeMultiPlyMoveFile_AreLayersMissing, self);
    if (missing != 0) goto done;                       /* r3 = missing */

    /* right-aligned texts: (string group 0x26, index) into elements 0x46, 0x47, 0x48 */
    {
        static const u32 text_idx[3] = { 3, 7, 2 };
        static const u32 elem_id[3] = { 0x46, 0x47, 0x48 };
        for (int i = 0; i < 3; i++) {
            u32 elem = g_u32(ctx, self + MOVEFILE_LAYOUT);
            if (elem != 0) elem += AELAYER_ELEM;
            const u32 str = guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0x26, text_idx[i]);
            guest_call(ctx, PSO3_LayoutElem_SetTextRightAligned, elem, elem_id[i], str);
        }
    }
    /* boxed texts */
    {
        u32 elem = g_u32(ctx, self + MOVEFILE_LAYOUT);
        if (elem != 0) elem += AELAYER_ELEM;
        guest_call(ctx, PSO3_LayoutElem_SetTextBoxed_80224D64, elem, 0x45, self + MOVEFILE_BOX_TEXT_45);
        elem = g_u32(ctx, self + MOVEFILE_LAYOUT);
        if (elem != 0) elem += AELAYER_ELEM;
        guest_call(ctx, PSO3_LayoutElem_SetTextBoxed_80224D64, elem, 0x42, self + MOVEFILE_BOX_TEXT_42);
    }
    if (g_u32(ctx, self + MOVEFILE_BOX_TEXT_44) != 0) {
        u32 elem = g_u32(ctx, self + MOVEFILE_LAYOUT);
        if (elem != 0) elem += AELAYER_ELEM;
        guest_call(ctx, PSO3_LayoutElem_SetTextBoxed_80224D64, elem, 0x44, self + MOVEFILE_BOX_TEXT_44);
    }
    if (g_u32(ctx, self + MOVEFILE_BOX_TEXT_43) != 0) {
        u32 elem = g_u32(ctx, self + MOVEFILE_LAYOUT);
        if (elem != 0) elem += AELAYER_ELEM;
        guest_call(ctx, PSO3_LayoutElem_SetTextBoxed_80224D64, elem, 0x43, self + MOVEFILE_BOX_TEXT_43);
    }
    guest_call(ctx, PSO3_TCCAdAeMultiPlyMoveFile_RefreshSlotTexts, self, 0);

    /* the selected-slot text (signed byte at +0x28C, 0..9) */
    {
        const s32 sel = (s8)g_u8(ctx, self + MOVEFILE_SELECTED);
        if (sel >= 0 && sel < 10) {
            const u32 text = g_u32(ctx, G_AD_PLY_STATUS_TEXT_IDS + (u32)(sel * 4));   /* lis -0x7fbe; addi 0x3b58 */
            const u32 layer = g_u32(ctx, self + MOVEFILE_LAYOUT);
            guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, layer + AELAYER_ELEM, 0x54, text);
        }
    }
    {
        const u32 layer = g_u32(ctx, self + MOVEFILE_LAYER_B);
        guest_call(ctx, PSO3_LayoutElem_SetDrawCallback_8024EF14, layer + AELAYER_ELEM, 0x5D, PSO3_TMenuCharModel_DrawAtCopiedPos /* lis -0x7fd6; addi 0x5920 */, 0);
    }
    guest_call(ctx, PSO3_TCCAdAeMultiPlyMoveFile_MoveCursorTo, self, g_u32(ctx, self + MOVEFILE_CURSOR_COL), g_u32(ctx, self + MOVEFILE_CURSOR_ROW));   /* ..._MoveCursorTo */

    /* replace the AE layers of the three slots */
    for (u32 slot = 0; slot < 3; slot++) {
        const u32 mapped = guest_call(ctx, PSO3_Table_MapIndex2x4, 1, slot);
        ctx->gpr[4] = mapped;
        if ((s32)mapped >= 0) guest_call(ctx, PSO3_LayoutElem_ReplaceAeLayer, self, mapped, 0, slot);
    }

    /* the four slot layer records (8 bytes each at 0x804F5F58, layer pointers at 0x804F5F78) */
    for (u32 i = 0; i < 4; i++) {
        const u32 rec = G_MOVEFILE_HELD_PAIRS /* lis -0x7fb1; addi 0x5f58 */ + i * 8;
        const u32 layer_ptr = G_MOVEFILE_HELD_WORDS /* lis -0x7fb1; addi 0x5f78 */ + i * 4;
        if (g_s32(ctx, rec) == -1) continue;
        if (g_u32(ctx, layer_ptr) == 0) {
            const u32 resource = g_u32(ctx, G_MOVEFILE_LAYER_RESOURCE_IDS /* lis -0x7fbe; addi 0x3c80 */ + i * 4);
            g_w32(ctx, layer_ptr, guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + MOVEFILE_OWNER), resource, 0x10));
            const u32 created = g_u32(ctx, layer_ptr);
            if (created == 0) {
                g_w32(ctx, rec, 0xFFFFFFFFu);
                continue;
            }
            guest_call(ctx, PSO3_CardObjFlags_Set80, created + AELAYER_ELEM);
            g_w32(ctx, rec, 0);
        }
        u32 elem = g_u32(ctx, layer_ptr);
        const u32 v = g_u32(ctx, rec + 4);
        if (elem != 0) elem += AELAYER_ELEM;
        const u32 kind = g_u32(ctx, h133_g1_slot_addr(v));
        const u32 layer = g_u32(ctx, self + MOVEFILE_LAYOUT);
        guest_call(ctx, PSO3_LayoutElem_SetKind4, layer + AELAYER_ELEM, kind, elem, 0);
    }

    /* slots 4..7 that are in use */
    for (u32 v = 4; v < 8; v++) {
        if (guest_call(ctx, PSO3_SaveSlot_IsUsed_Thunk2, v - 4) == 0) continue;
        u32 elem = g_u32(ctx, self + MOVEFILE_LAYER_74);
        if (elem != 0) elem += AELAYER_ELEM;
        const u32 layer = g_u32(ctx, self + MOVEFILE_LAYOUT);
        const u32 kind = g_u32(ctx, h133_g1_slot_addr(v));
        guest_call(ctx, PSO3_LayoutElem_SetKind4, layer + AELAYER_ELEM, kind, elem, 0);
    }

    /* draw every slot of the 2x4 table that has an image index */
    for (u32 v = 0; v < 8; v++) {
        s32 rem, quot;
        h133_g1_split(v, &rem, &quot);
        const u32 entry = h133_g1_slot_addr(v);
        const u32 image = g_u32(ctx, entry);
        ctx->gpr[3] = G_HELD_PLATE_LAYOUTS + (u32)(rem * 8);    /* the r3 the original leaves when the entry is negative */
        if ((s32)image < 0) continue;
        const u32 transform = self + (u32)(rem * MOVEFILE_SLOT_ROW_STRIDE + quot * MOVEFILE_SLOT_COL_STRIDE + MOVEFILE_SLOT_POS);
        const u32 layer = g_u32(ctx, self + MOVEFILE_LAYOUT);
        guest_call(ctx, PSO3_TAeLayer_DrawTransformed_8024ED4C, layer + AELAYER_ELEM, image, transform);
    }
done:
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x30);
}

/** 802DED54 PSO3_TCCAdAeMultiPlyMoveFile_Dtor (39 instructions). Destructor: sets the vtable at +0x18, marks the four AE layer objects at 0x804F5F78 for deletion (clearing each slot), clears -0x3DA8, runs the base destructor, frees the object when the delete flag (arg4, signed 16 bit) is positive. Returns self. */
void port_TCCAdAeMultiPlyMoveFile_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    u32 old[6];
    for (int i = 0; i < 6; i++) old[i] = ctx->gpr[26 + i];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[26] = self;
    ctx->gpr[27] = flag;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TCCAdAeMultiPlyMoveFile);
        const u32 tab = G_MOVEFILE_HELD_WORDS /* lis -0x7fb1; addi 0x5f78 */;
        ctx->gpr[29] = tab;
        for (u32 i = 0; i < 4; i++) {
            ctx->gpr[28] = i; ctx->gpr[31] = i * 4; ctx->gpr[30] = 0;
            const u32 obj = g_u32(ctx, tab + i * 4);
            ctx->gpr[3] = obj;
            if (obj != 0) {
                guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, obj);
                g_w32(ctx, tab + i * 4, 0);
            }
        }
        g_w32(ctx, G_AE_MULTI_MOVE_FILE_INSTANCE, 0);
        guest_call(ctx, PSO3_TCCMenuSeqBase_Dtor, self, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    for (int i = 0; i < 6; i++) ctx->gpr[26 + i] = old[i];
    port_frame_leave(ctx, 0x20);
}

/** 802DF08C PSO3_TCCAdAeMultiPlyMoveFile_Create (24 instructions). Singleton creator (slot -0x3DA8(r13)): when no instance exists it
 *  allocates 0x49C bytes and constructs the object with r3; returns the instance (0 if the slot was already set or the allocation
 *  failed). */
void port_TCCAdAeMultiPlyMoveFile_Create(CPUState* ctx) {
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 arg = ctx->gpr[3];
    ctx->gpr[31] = arg;
    if (g_u32(ctx, G_AE_MULTI_MOVE_FILE_INSTANCE) != 0) {
        ctx->gpr[3] = 0;
    } else {
        u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x49C);
        if (obj != 0)
            obj = guest_call(ctx, PSO3_TCCAdAeMultiPlyMoveFile_Ctor, obj, arg);          /* PSO3_TCCAdAeMultiPlyMoveFile_Ctor(obj, arg) */
        g_w32(ctx, G_AE_MULTI_MOVE_FILE_INSTANCE, obj);
        ctx->gpr[3] = obj;
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802E06A4 PSO3_TOFlyMekaDark_Dtor (22 instructions). Destructor: sets the vtable at +0x18, runs the base destructor, frees the object when the delete flag (arg4, signed 16 bit) is positive. Returns self. */
void port_TOFlyMekaDark_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TOFlyMekaDark);
        guest_call(ctx, PSO3_TODragonflyMachine01_Dtor, self, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/* TCardMapDataDL fields. */
enum {
    CARDMAPDL_BUFFER = 0xF24,       /* -> the download buffer (its CRC is verified by DecodeMapFile) */
    CARDMAPDL_CLEAR_WORDS = 0xF38,  /* two words zeroed by Reset */
    CARDMAPDL_SLOT_WORDS = 0xF48    /* two per-slot words (slot 0..1) */
};

/** 802EF9F0 PSO3_Table_GetSlotOrAny (21 instructions). r3 = table, r4 = slot. For slot 0 or 1 returns the word at table + 0xF48 +
 * slot * 4; for any other slot returns 1 if either of the two words is non-zero, else 0. */
void port_Table_GetSlotOrAny(CPUState* ctx) {
    const u32 table = ctx->gpr[3];
    const s32 slot = (s32)ctx->gpr[4];
    if (slot >= 0 && slot < 2) {
        ctx->gpr[0] = (u32)slot << 2;
        ctx->gpr[3] = g_u32(ctx, table + ((u32)slot << 2) + CARDMAPDL_SLOT_WORDS);
        return;
    }
    ctx->gpr[0] = 2;
    for (u32 i = 0; i < 2; i++) {
        ctx->gpr[4] = i * 4;
        ctx->gpr[0] = g_u32(ctx, table + i * 4 + CARDMAPDL_SLOT_WORDS);
        if (ctx->gpr[0] != 0) { ctx->gpr[3] = 1; return; }
    }
    ctx->gpr[4] = 8;
    ctx->gpr[3] = 0;
}

/** 802EFA44 PSO3_TCardMapDataDL_Reset (27 instructions). Clears the entries (callee), then zeroes the two words at +0xF38 and the
 *  two words at +0xF48 of the object in r3. */
void port_TCardMapDataDL_Reset(CPUState* ctx) {
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 self = ctx->gpr[3];
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TCardMapDataDL_ClearEntries, self);
    for (u32 i = 0; i < 2; i++) g_w32(ctx, self + CARDMAPDL_CLEAR_WORDS + i * 4, 0);
    for (u32 i = 0; i < 2; i++) g_w32(ctx, self + CARDMAPDL_SLOT_WORDS + i * 4, 0);
    ctx->gpr[3] = 8;                                               /* the loop counter register is left at 8 */
    ctx->gpr[4] = 0;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/* TCardMapDataDL fields (named in readability round 3). */
enum {
    CARDMAPDL_PAYLOAD_SIGNATURE = 0x10,   /* 16-byte signature string checked with strncmp */
    CARDMAPDL_PAYLOAD_DATA = 0x28,   /* start of the XOR-masked, PRS-compressed map data */
};

/** 802EFAB8 PSO3_TCardMapDataDL_DecodeMapFile (52 instructions). (r3 = download object, r4 = output map buffer):
 *  verifies the CRC of the downloaded block (+0xF24), checks the 16-byte signature at payload+0x10 against the
 *  string at 0x80486038, de-obfuscates the payload (+0x28, 0x100 bytes) and PRS-decompresses it into the buffer
 *  (limit 0x5A18); returns 1 when the buffer passes the 0x100 check, the size is exactly 0x5A18 and the stage id
 *  is validated, otherwise 0. */
void port_TCardMapDataDL_DecodeMapFile(CPUState* ctx) {
    const u32 self = ctx->gpr[3], buffer = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x70);
    ctx->gpr[30] = buffer;
    u32 result = 0;
    if (guest_call(ctx, PSO3_DownloadData_VerifyCRC, sp + 8, g_u32(ctx, self + CARDMAPDL_BUFFER)) == 0) {
        const u32 payload = g_u32(ctx, sp + 0x60);
        if (guest_call(ctx, SDK_strncmp, payload + CARDMAPDL_PAYLOAD_SIGNATURE, G_STR_SONICTEAM_SEGA, 0x10) == 0) {     /* strncmp; lis -0x7fb8; addi 0x6038 */
            const u32 data = g_u32(ctx, sp + 0x60) + CARDMAPDL_PAYLOAD_DATA;
            ctx->gpr[31] = data;
            guest_call(ctx, PSO3_Xor_Lcg5Mask, data, 0x100, 0);
            const u32 size = guest_call(ctx, PSO3_PRS_DecompressBounded, data, buffer, 0x5A18);
            ctx->gpr[31] = size;
            const u32 check = guest_call(ctx, PSO3_Object_Check0Is100, buffer);
            if (check != 0 && size == 0x5A18) {
                guest_call(ctx, PSO3_MapData_ValidateStageId, buffer);
                result = 1;
            }
        }
    }
    ctx->gpr[3] = result;
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x70);
}

/** 803068FC PSO3_Card_IsBaseCharId29b_Thunk (20 instructions). Returns 1 when the card id in r3 passes IsBaseCharId29b or
 *  IsCardId2beOr2bf, else 0. */
void port_Card_IsBaseCharId29b_Thunk(CPUState* ctx) {
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 id = ctx->gpr[3];
    ctx->gpr[30] = id;
    u32 result = 0;
    ctx->gpr[31] = 0;
    if (guest_call(ctx, PSO3_Card_IsBaseCharId29b, id) != 0) {
        result = 1;
    } else if (guest_call(ctx, PSO3_IsCardId2beOr2bf, id) != 0) {
        result = 1;
    }
    ctx->gpr[3] = result;
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}
