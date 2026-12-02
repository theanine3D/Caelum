/* Hot-function batch128 (2026-11-27 recordings audit): next 50 functions of the list (earlier-audit leftovers first, by calls) (pso_ep3_ports_batch128.md). */
#include "port.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* helper from draft 2 */

/* ---- Field offsets, stack slots and constants (names only; values unchanged) ---- */
/* TTecBarta / TTecFoie tech object */
enum {
    TEC_TARGET = 0x1C,         /* -> the owner / target field object, 0 = gone */
    TTEC_VTABLE = 0x18,        /* vtable pointer */
    TEC_TARGET_ID = 0xC8,      /* u16: field object id of the target */
    FOIE_FLAGS_114 = 0x114,    /* u32 flag word of the hit volume */
    TEC_POS = 0x20,            /* f32[3]: position; the effects are attached to this block */
    TTEC_POS_X = 0x54,         /* caster position x */
    TTEC_POS_Z = 0x5C,         /* caster position z */
    TTEC_PARAM_64 = 0x64,      /* f32 derived from +0xD0 plus 2*(level/5) */
    TTEC_PARAM_70 = 0x70,      /* f32 copy of +0xD4 */
    TTEC_TECH_LEVEL = 0xC4,    /* s16 tech level */
    TEC_KIND = 0xC6,           /* s16: effect ring type / level index into the effect table */
    TTEC_PARAMS = 0xCC,        /* f32 tech power, copied then scaled */
    TTEC_PARAM_D0 = 0xD0,
    TTEC_PARAM_D4 = 0xD4,
    TTEC_PER_LEVEL = 0xF0,     /* s16 per-level scaling */
    TEC_OBJECTS = 0x130,       /* -> u32[]: attached effect objects */
    TTEC_SLOTS = 0x134         /* 32 u16 slots, 0xFFFF = empty */
};
/* Stack slots of the effect spawners: two 12-byte position blocks, and the int-to-double conversion scratch */
enum {
    STK_START_POS_X = 0x14, STK_START_POS_Y = 0x18, STK_START_POS_Z = 0x1C,
    STK_RAISED_POS_X = 8, STK_RAISED_POS_Y = 0xC, STK_RAISED_POS_Z = 0x10,
    STK_CVT_HI = 8, STK_CVT_LO = 0xC
};
#define CVT_EXP_HI 0x43300000u        /* high word of the double 2^52 (int-to-double trick) */
#define CVT_SIGN_FLIP 0x80000000u     /* low word xor: signed int biased by 2^31 */
#define BARTA_EFFECT_TABLE G_BARTA_EFFECT_TABLE   /* per-level {records, count} of Barta effects */
#define FOIE_EFFECT_TABLE G_FOIE_EFFECT_TABLE    /* per-level {records, count} of Foie effects */
#define F64_CVT_BIAS_BARTA G_F64_CVT_BIAS_BARTA   /* f64 2^52 + 2^31 */
#define F64_CVT_BIAS_FOIE G_F64_CVT_BIAS_FOIE    /* f64 2^52 + 2^31 */
#define TECH_SCALE_CFG G_TECH_SCALE_CFG       /* s16 pairs: base / slope of the simple power scaling */
#define BATTLE_RULES_MUL_BASE G_BATTLE_RULES_MUL_BASE /* f32 0.8 at +0 (Foie) and +0x18 (Barta): power multiplier in challenge/battle rules */
#define SE_BARTA_CAST 0x40028804u
#define SE_FOIE_CAST 0x40028800u
#define POOL_BARTA_MOTION_SCALE (GUEST_R2 - 0x6500)  /* f32 1.0 */
#define POOL_FOIE_MOTION_SCALE (GUEST_R2 - 0x64A8)   /* f32 1.0 */
#define POOL_BARTA_CAST_RAISE (GUEST_R2 - 0x64F8)    /* f32 5.0: added to +0x24 */
/* TAdChrSelBSlotGC slot object */
enum {
    BSLOT_STATE = 0x1C,        /* state machine value */
    BSLOT_COUNTER = 0x24,      /* frame counter of the current state */
    BSLOT_VEC2_OBJ = 0x28,
    BSLOT_POS_HISTORY = 0x2C,  /* object receiving the slot positions */
    BSLOT_LABEL_FONT = 0x30,   /* font object the slot labels are drawn with */
    BSLOT_SLOT_ARRAY = 0x34,   /* array object the valid slot positions are pushed onto */
    BSLOT_BASE_WINDOW = 0x40,
    BSLOT_MSG3_WINDOW = 0x44,
    BSLOT_MSG5_WINDOW = 0x48,
    BSLOT_MSG7_WINDOW = 0x4C,
    BSLOT_FORMAT_WINDOW = 0x50,
    BSLOT_MSGB_WINDOW = 0x54,
    BSLOT_MSGD_WINDOW = 0x58,
    BSLOT_MSGF_WINDOW = 0x5C,
    BSLOT_MSG11_WINDOW = 0x60,
    BSLOT_MSG13_WINDOW = 0x64,
    BSLOT_YESNO_POPUP = 0x6C
};
#define BSLOT_SLOT_POS_TABLE G_BSLOT_SLOT_POS_TABLE  /* four 2-vectors, 8 bytes each */
#define BSLOT_LABEL_VEC2 G_BSLOT_LABEL_VEC2

/* Names added in phase 3 round 2 (same names and values as the other port files use for the same class) */
enum {
    OBJ_VTABLE = 0x18,              /* every game object (TObject): vtable pointer */
    CONSTMAT_VTABLE_SLOT = 0x14,    /* TConstantMaterialDraw: vtable word */
    CONSTMAT_VALUE = 0x10,          /* f32 set by the constructor */
    CONSTMAT_VALUE2 = 0x18,         /* f32 set by the derived constructor */
    CONSTMAT_VT_INIT = 0x10,        /* vtable slot of the init method called by the constructor */
    BUFFERS_BUF_A = 8,              /* Buffers8C: first buffer pointer */
    BUFFERS_BUF_B = 0xC,            /* Buffers8C: second buffer pointer */
    PLAYER_SUB34C = 0x34C,          /* TObjPlayer: embedded sub-object */
    /* TItem* (built on the TItemEquipSub constructor) */
    ITEM_PARAM_1EC = 0x1EC,         /* f32 */
    ITEM_CB_1F4 = 0x1F4,            /* function pointer */
    SUB_SHOOT_FN = 0x1F8,           /* function address: shoot gun creator */
    ITEM_FIELD_200 = 0x200, ITEM_FIELD_204 = 0x204, ITEM_FIELD_208 = 0x208, ITEM_FIELD_20C = 0x20C,
    ITEM_FIELD_210 = 0x210, ITEM_FIELD_214 = 0x214,
    ITEM_SLOT_218 = 0x218, ITEM_SLOT_21C = 0x21C, ITEM_SLOT_220 = 0x220, ITEM_SLOT_224 = 0x224,
    FIVESHOT_COUNTER = 0x228,       /* s32 counter */
    FIVESHOT_STEP = 0x22C,          /* f32 value stepped towards a target */
    /* save image / character file */
    SAVE_SLOT_STRIDE = 0x39B4,      /* bytes per save slot */
    SAVE_SLOT_COUNT = 7,
    SAVE_SLOT_IDENTITY = 0x04,      /* identity block of a slot */
    SAVE_SLOT_GAMEDATA = 0x420,     /* game data of a slot */
    SAVE_IDENTITY_SIZE = 0x41C,
    SAVE_GAMEDATA_SIZE = 0x358C,
    LOADTBL_GAMEDATA = 0x10,        /* table at 0x804A7BF0: identity buffer pointers, then the game-data pointers at +0x10 */
    LOADREC_BUFFER = 0x10,          /* file record: buffer index of each slot reference (the slot numbers are at +0) */
    /* TTecBarta / TTecFoie effect tables: per level {records, count}; record = {data, flags, scale} */
    EFFTAB_COUNT = 4,
    EFFREC_FLAGS = 4,
    EFFREC_SCALE = 8,
    TEC_POS_Y = 0x24,               /* y of TEC_POS */
    TECHCFG_SLOPE = 2,              /* TECH_SCALE_CFG: s16 slope of the Foie simple scaling */
    TECHCFG_BARTA_ADD = 0xC,        /* TECH_SCALE_CFG: s16 base of the Barta simple scaling */
    TECHCFG_BARTA_MUL = 0xE,        /* TECH_SCALE_CFG: s16 slope of the Barta simple scaling */
    BRULES_MUL_BARTA = 0x18,        /* BATTLE_RULES_MUL_BASE + this: the Barta multiplier */
    /* TAdEnterBaseGC */
    ENTER_UI_FIRST = 0x2C, ENTER_UI_LAST = 0x34,   /* three UI object pointers marked for delete by the destructor */
    /* TCCAdAeMultiPlyFileSelect */
    FILESEL_AE_PARENT = 0x60,       /* the object the AE layers are created under */
    FILESEL_LAYER_A = 0x64,         /* -> TAeLayer 0xA7 */
    FILESEL_LAYER_B = 0x68,         /* -> TAeLayer 0xA5 (draws the character model) */
    FILESEL_LAYER_C = 0x6C,         /* -> TAeLayer 0x23 (the texts and slot icons) */
    FILESEL_SLOT_PARENT = 0x70,     /* the object the four player-slot layers are created under */
    /* TCardMapDataDL */
    MDL_COUNT = 0x20,               /* s32 number of entries (max 0x60) */
    MDL_ENTRIES = 0x24,             /* 0x28-byte entries */
    MDL_ENTRY_SIZE = 0x28
};

static void h128_g2_ShowMsg(CPUState* ctx, u32 self, u32 winOff, s32 late, u32 state, u32 msg) {
    s32 step = (s32)guest_call(ctx, PSO3_TAdChrSelBSlotGC_GetTransitionStep, self);          /* GetTransitionStep */
    if (step > late) {
        const u32 win = g_u32(ctx, self + winOff);
        ctx->gpr[3] = win;
        if (win) { guest_call(ctx, PSO3_Window_Close, win); g_w32(ctx, self + winOff, 0); }
        ctx->gpr[0] = state;
        g_w32(ctx, self + BSLOT_STATE, state);
        return;
    }
    ctx->gpr[3] = self;
    step = (s32)guest_call(ctx, PSO3_TAdChrSelBSlotGC_GetTransitionStep, self);
    if (step < 0xC) {
        const u32 win = g_u32(ctx, self + BSLOT_BASE_WINDOW);
        ctx->gpr[3] = win;
        if (win) { guest_call(ctx, PSO3_Window_Close, win); g_w32(ctx, self + BSLOT_BASE_WINDOW, 0); }
        ctx->gpr[0] = 1;
        g_w32(ctx, self + BSLOT_STATE, 1);
        return;
    }
    if ((s32)g_u32(ctx, self + BSLOT_COUNTER) <= 0xA) return;
    if (g_u32(ctx, self + winOff) != 0) return;
    if (guest_call(ctx, PSO3_TAdChrSelBSlotGC_GetParentScene) == 0)                       /* GetParentScene */
        guest_call(ctx, PSO3_TAdChrSelASlot_GetOrCreateAndMark, 2);                         /* GetOrCreateAndMark */
    const u32 scene = guest_call(ctx, PSO3_TAdChrSelBSlotGC_GetParentScene);
    const u32 win = guest_call(ctx, PSO3_TAdChrSelASlotGC_CreateMessageWindow, scene, 1, msg); /* CreateMessageWindow */
    g_w32(ctx, self + winOff, win);
}

/* helper from draft 4 */
/** Closes the window handle stored at self+off (if any) and clears the field. The original leaves r3 = the handle
 * (or Window_Close's result), which the callers' exit r3 depends on. */
static void h128_g4_close_at(CPUState* ctx, u32 self, u32 off) {
    const u32 window = g_u32(ctx, self + off);
    ctx->gpr[3] = window;
    if (window) {
        guest_call(ctx, PSO3_Window_Close, window);
        g_w32(ctx, self + off, 0);
    }
}

/** 8002E7BC PSO3_DebugModules_TermAll (21 instructions). Walks the 15 debug-module records ending at 0x80435BF4 (12 bytes apart, backwards) and calls each non-null terminate function with r3 passed through. */
void port_DebugModules_TermAll(CPUState* ctx) {
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    (void)port_frame_enter(ctx, 0x10);
    ctx->gpr[3] = G_PTR_DBG_MOD_SET_EDITOR_INIT; /* lis -0x7fbd; addi 0x5b40 */
    ctx->gpr[30] = 0xF;
    ctx->gpr[31] = ctx->gpr[3] + 0xB4;
    do {
        const u32 method = g_u32(ctx, ctx->gpr[31] - 8);
        ctx->gpr[12] = method;
        ctx->gpr[31] -= 0xC;
        if (method) {
            ctx->ctr = method;
            guest_call(ctx, method, ctx->gpr[3]);
        }
        ctx->gpr[30]--;
    } while ((s32)ctx->gpr[30] > 0);
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8003C4D0 PSO3_Vt80436b80_Ctor (17 instructions). Runs the base constructor, installs vtable 0x80436B80 at +0x14 and a float constant at +0x18; returns self. */
void port_Vt80436b80_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    (void)port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Vt8046dcb0_Ctor, self);
    set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x79A0));
    g_w32(ctx, self + CONSTMAT_VTABLE_SLOT, G_VTABLE_TFADEINTERPOLATOR); /* lis -0x7fbd; addi 0x6b80 */
    write_f32(ctx, self + CONSTMAT_VALUE2, ctx->fpr[0]);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8003E340 PSO3_Vt8046dcb0_Ctor (20 instructions). Constructor: installs vtable 0x80436CB0 at +0x14, stores the float
 * constant r2-0x7904 at +0x10, then calls the vtable's method at +0x10 with self. Returns self. */
void port_Vt8046dcb0_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    ctx->gpr[4] = 0x80430000u + 0x6CB0u;                        /* lis -0x7fbd; addi 0x6cb0 = 0x80436CB0 */
    set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x7904));
    g_w32(ctx, self + CONSTMAT_VTABLE_SLOT, G_CONSTMAT_VTABLE_VALUE);                       /* vtable */
    write_f32(ctx, self + CONSTMAT_VALUE, ctx->fpr[0]);
    const u32 vtable = g_u32(ctx, self + CONSTMAT_VTABLE_SLOT);
    const u32 method = g_u32(ctx, vtable + CONSTMAT_VT_INIT);
    ctx->gpr[12] = method; ctx->ctr = method;
    guest_call(ctx, method, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80049804 PSO3_Buffers8C_Dtor (25 instructions). Deletes the two buffers at +0xC and +8 (clearing the pointers) and frees the object itself when the delete flag (s16 arg) is positive; returns self. */
void port_Buffers8C_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    (void)port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg4;
    if (self) {
        guest_call(ctx, PSO3_OperatorDelete_800A546C, g_u32(ctx, self + BUFFERS_BUF_B));
        g_w32(ctx, self + BUFFERS_BUF_B, 0);
        guest_call(ctx, PSO3_OperatorDelete_800A546C, g_u32(ctx, self + BUFFERS_BUF_A));
        ctx->gpr[3] = 0;
        g_w32(ctx, self + BUFFERS_BUF_A, 0);
        if ((s16)arg4 > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80056824 PSO3_DbgMod_EnemySetEditorTerm (11 instructions). Deletes the enemy-set editor object held in the small-data slot -0x5BA0(r13) and clears the slot. */
void port_DbgMod_EnemySetEditorTerm(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_OperatorDelete_800A546C, g_u32(ctx, G_ENEMY_SET_EDITOR_BUF));
    g_w32(ctx, G_ENEMY_SET_EDITOR_BUF, 0);
    port_frame_leave(ctx, 0x10);
}

/** 80059028 PSO3_DbgMod_SetEditorTerm (11 instructions). Deletes the editor object at small-data -0x5B90 and clears the pointer. */
void port_DbgMod_SetEditorTerm(CPUState* ctx) {
    (void)port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_OperatorDelete_800A546C, g_u32(ctx, G_DBGMOD_EDITOR_TABLE));
    g_w32(ctx, G_DBGMOD_EDITOR_TABLE, 0);
    port_frame_leave(ctx, 0x10);
}

/** 80081CDC PSO3_TItemType10_Dtor (22 instructions). Sets vtable 0x804428B0 at +0x18, runs the TItemEquipSub destructor (arg 0) and frees the object when the delete flag (s16 arg) is positive; returns self. */
void port_TItemType10_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    (void)port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg4;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, G_ITEM_TYPE10_VTABLE); /* lis -0x7fbc; addi 0x28b0 */
        guest_call(ctx, PSO3_TItemEquipSub_Dtor, self, 0);
        if ((s16)arg4 > 0) guest_call(ctx, PSO3_Heap58B0_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80088BF8 PSO3_TItemFiveShotSpreadB_Ctor (118 instructions). Builds a Five-Shot spread-B item object: equip-sub base constructor, vtable, effect callbacks and the per-type 7..10 entry table; returns self. */
void port_TItemFiveShotSpreadB_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg5;
    guest_call(ctx, PSO3_TItemEquipSub_Ctor, self, arg4, arg5);                 /* TItemEquipSub_Ctor */
    g_w32(ctx, self + OBJ_VTABLE, G_VTABLE_TITEMFIVESHOTSPREADB /* lis -0x7fbc; addi 0x5548 */);
    guest_call(ctx, PSO3_TItem_OrFlags1C0, self, 2);                          /* TItem_OrFlags1C0 */
    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - 0x6FC0));
    g_w32(ctx, self + SUB_SHOOT_FN, PSO3_TItemShootGun_CreateWithParticleB /* lis -0x7ff9; addi 0x6814 */);
    set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x6FD0));
    g_w32(ctx, self + ITEM_CB_1F4, PSO3_Particle_CreateViaThunkB /* lis -0x7ffa; addi 0x48b8 */);
    write_f32(ctx, self + ITEM_PARAM_1EC, ctx->fpr[1]);
    g_w32(ctx, self + FIVESHOT_COUNTER, 0x2000);
    write_f32(ctx, self + FIVESHOT_STEP, ctx->fpr[0]);
    g_w32(ctx, self + ITEM_SLOT_21C, 0xFFFFFFFFu);
    g_w32(ctx, self + ITEM_SLOT_220, 0xFFFFFFFFu);
    g_w32(ctx, self + FIVESHOT_COUNTER, 0xFFFFFFFFu);
    const u32 type = g_u8(ctx, arg5 + 2);
    if (type == 5) {
        g_w32(ctx, self + ITEM_FIELD_200, 9);
        g_w32(ctx, self + ITEM_FIELD_204, 4);
        g_w32(ctx, self + ITEM_FIELD_208, 8);
        g_w32(ctx, self + ITEM_FIELD_20C, 3);
        g_w32(ctx, self + ITEM_FIELD_210, 7);
        g_w32(ctx, self + ITEM_FIELD_214, 1);
        g_w32(ctx, self + ITEM_SLOT_218, 5);
    } else if (type == 6) {
        g_w32(ctx, self + ITEM_FIELD_200, 0xA);
        g_w32(ctx, self + ITEM_FIELD_204, 8);
        g_w32(ctx, self + ITEM_FIELD_208, 4);
        g_w32(ctx, self + ITEM_FIELD_20C, 7);
        g_w32(ctx, self + ITEM_FIELD_210, 3);
        g_w32(ctx, self + ITEM_FIELD_214, 5);
        g_w32(ctx, self + ITEM_SLOT_218, 1);
        g_w32(ctx, self + ITEM_SLOT_224, 9);
    } else if (type == 7) {
        g_w32(ctx, self + ITEM_FIELD_200, 0x13);
        g_w32(ctx, self + ITEM_FIELD_204, 0xE);
        g_w32(ctx, self + ITEM_FIELD_208, 0xA);
        g_w32(ctx, self + ITEM_FIELD_20C, 6);
        g_w32(ctx, self + ITEM_FIELD_210, 2);
        g_w32(ctx, self + ITEM_FIELD_214, 3);
        g_w32(ctx, self + ITEM_SLOT_218, 0xB);
        g_w32(ctx, self + ITEM_SLOT_21C, 7);
        g_w32(ctx, self + ITEM_SLOT_220, 0xF);
        g_w32(ctx, self + ITEM_SLOT_224, 1);
    } else {
        g_w32(ctx, self + ITEM_FIELD_200, 7);
        g_w32(ctx, self + ITEM_FIELD_204, 3);
        g_w32(ctx, self + ITEM_FIELD_208, 5);
        g_w32(ctx, self + ITEM_FIELD_20C, 2);
        g_w32(ctx, self + ITEM_FIELD_210, 6);
        g_w32(ctx, self + ITEM_FIELD_214, 1);
        g_w32(ctx, self + ITEM_SLOT_218, 4);
    }
    ctx->gpr[3] = self;
    if (g_u8(ctx, arg5 + 2) >= 5)
        guest_call(ctx, PSO3_Object_SetHalf1d4, self, 0xFFFFFFFFu);            /* Object_SetHalf1d4 */
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80088DD0 PSO3_TItemFiveShotSpreadB_New (22 instructions). Allocates (0x234 bytes) and constructs a spread-B item for the record in r3; returns the object or 0. */
void port_TItemFiveShotSpreadB_New(CPUState* ctx) {
    const u32 rec = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = rec;
    if (rec) {
        u32 obj = guest_call(ctx, PSO3_Heap58B0_Alloc, 0x234);              /* Heap58B0_Alloc */
        if (obj)
            obj = guest_call(ctx, PSO3_TItemFiveShotSpreadB_Ctor, obj, g_u32(ctx, G_WEIGHT_OWNER_PTR), rec);
        ctx->gpr[3] = obj;
    } else {
        ctx->gpr[3] = 0;
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800C66C0 PSO3_Global_Set7a98_Thunk (8 instructions). Calls PSO3_Global_Set7a98 with the same arguments. */
void port_Global_Set7a98_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    (void)port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Global_Set7a98, self, arg4);
    port_frame_leave(ctx, 0x10);
}

/** 800DE264 PSO3_Object_ProcessSub34cF (9 instructions). Calls Object_Set10(self + 0x34C, value). */
void port_Object_ProcessSub34cF(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_Object_Set10, self + PLAYER_SUB34C, arg4);
    ctx->gpr[3] = self + PLAYER_SUB34C;
    port_frame_leave(ctx, 0x10);
}

/** 801166CC PSO3_LoadSlotsFromFile (70 instructions). If the file record (arg, +0x20 <= 4) is valid: copies it to 0x804A7C10, clears the four 0x41C / 0x358C slot buffers (tables at 0x804A7BF0 / +0x10), then copies each referenced slot (index < 7, buffer index != -1) from the save-data block (small-data -0x5418) into its buffer. */
void port_LoadSlotsFromFile(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    (void)port_frame_enter(ctx, 0x20);
    const u32 table = 0x804A7BF0u; /* lis -0x7fb6; addi 0x7bf0 */
    ctx->gpr[30] = self;
    if (g_u32(ctx, self + 0x20) <= 4) {
        guest_call(ctx, PSO3_Struct24_CopyWords, G_SAVE_SLOT_ARRAY /* lis -0x7fb6; addi 0x7c10 */, self);
        ctx->gpr[31] = table;
        ctx->gpr[27] = 0;
        ctx->gpr[29] = 0;
        do {
            ctx->gpr[28] = ctx->gpr[31] + ctx->gpr[29];
            guest_call(ctx, SDK_memset, g_u32(ctx, ctx->gpr[28]), 0, SAVE_IDENTITY_SIZE);
            guest_call(ctx, SDK_memset, g_u32(ctx, ctx->gpr[28] + LOADTBL_GAMEDATA), 0, SAVE_GAMEDATA_SIZE);
            ctx->gpr[27]++;
            ctx->gpr[29] += 4;
        } while ((s32)ctx->gpr[27] < 4);
        ctx->gpr[31] = 0;
        ctx->gpr[29] = 0;
        do {
            const u32 entry = self + ctx->gpr[29];
            ctx->gpr[28] = entry;
            ctx->gpr[3] = g_u32(ctx, entry);                /* slot number */
            const u32 buf = g_u32(ctx, entry + LOADREC_BUFFER);       /* buffer index */
            if ((s32)ctx->gpr[3] < SAVE_SLOT_COUNT && buf != 0xFFFFFFFFu) {
                const u32 slot = ctx->gpr[3];
                const u32 base = g_u32(ctx, G_SAVE_BLOCK_A_8057CB08);
                guest_call(ctx, SDK_memmove, g_u32(ctx, table + (buf << 2)), base + slot * SAVE_SLOT_STRIDE + SAVE_SLOT_IDENTITY, SAVE_IDENTITY_SIZE);
                const u32 slot2 = g_u32(ctx, entry);
                const u32 buf2 = g_u32(ctx, entry + LOADREC_BUFFER);
                const u32 base2 = g_u32(ctx, G_SAVE_BLOCK_A_8057CB08);
                guest_call(ctx, SDK_memmove, g_u32(ctx, table + (buf2 << 2) + LOADTBL_GAMEDATA), base2 + slot2 * SAVE_SLOT_STRIDE + SAVE_SLOT_GAMEDATA, SAVE_GAMEDATA_SIZE);
            }
            ctx->gpr[31]++;
            ctx->gpr[29] += 4;
        } while ((s32)ctx->gpr[31] < 4);
    }
    ctx->gpr[27] = saved_r27;
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80117458 PSO3_SaveImage_GetBase_Thunk (14 instructions). Increments the counter word at SaveImage base + 0x20000 - 0x6BD8 (if a base exists); returns the old counter value, or 0 with no base. */
void port_SaveImage_GetBase_Thunk(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    const u32 base = guest_call(ctx, PSO3_SaveImage_GetBase);
    ctx->gpr[3] = base;
    if (base != 0) {
        const u32 slot = base + 0x20000u;                   /* addis r4, r3, 2 */
        const u32 count = g_u32(ctx, slot - 0x6BD8u);
        ctx->gpr[4] = slot;
        ctx->gpr[3] = count;
        ctx->gpr[0] = count + 1;
        g_w32(ctx, slot - 0x6BD8u, count + 1);
    }
    port_frame_leave(ctx, 0x10);
}

/** 8013539C PSO3_TTecBarta_PlayCastSE (74 instructions). Plays the Barta cast sound effect 0x40028804 at self+0x20; the
 * pitch parameter set on the playing sound depends on the s16 level at +0xC6 (0: +0x100, 1: none, 2/3: -0x180,
 * 4: -0x250, 5: -0x100; other values play nothing). */
void port_TTecBarta_PlayCastSE(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    const s32 level = g_s16(ctx, self + TEC_KIND);
    s32 param = 0;
    int setParam = 1;
    switch (level) {
    case 0: param = 0x100; break;
    case 1: setParam = 0; break;
    case 2: case 3: param = -0x180; break;
    case 4: param = -0x250; break;
    case 5: param = -0x100; break;
    default: port_frame_leave(ctx, 0x10); return;                /* r3 stays self */
    }
    const u32 se = guest_call(ctx, PSO3_SE_Play_80130608, SE_BARTA_CAST /* lis 0x4003; addi -0x77fc */, self + TEC_POS, 0, 0);
    if (setParam && (s32)se >= 0)
        guest_call(ctx, PSO3_SE_SetParam, se, (u32)param, 0);
    port_frame_leave(ctx, 0x10);
}

/** 801354C4 PSO3_TTecBarta_SpawnEffects (111 instructions). Builds the start position block on the stack, allocates the particle pointer array (+0x130, 4 bytes per table entry), then creates one particle per entry of the Barta effect table (0x803F1380, 8 bytes per tech level: entries pointer + count, entries 12 bytes) by id / by flag / plain, and positions or motion-targets each created particle. */
void port_TTecBarta_SpawnEffects(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    const u32 table = BARTA_EFFECT_TABLE; /* lis -0x7fc1; addi 0x1380 */
    ctx->gpr[30] = self;
    g_w32(ctx, sp + STK_START_POS_X, g_u32(ctx, self + TTEC_POS_X));
    g_w32(ctx, sp + STK_START_POS_Y, 0);
    g_w32(ctx, sp + STK_START_POS_Z, g_u32(ctx, self + TTEC_POS_Z));
    ctx->gpr[3] = table + ((u32)g_s16(ctx, self + TEC_KIND) << 3);
    ctx->gpr[3] = guest_call(ctx, PSO3_OperatorNew_800A5494, g_u32(ctx, ctx->gpr[3] + EFFTAB_COUNT) << 2);
    g_w32(ctx, self + TEC_OBJECTS, ctx->gpr[3]);
    ctx->gpr[27] = table;
    ctx->gpr[31] = 0;
    ctx->gpr[29] = 0;
    ctx->gpr[28] = 0;
    for (;;) {
        ctx->gpr[3] = ctx->gpr[27] + ((u32)g_s16(ctx, self + TEC_KIND) << 3);
        if (!(ctx->gpr[31] < g_u32(ctx, ctx->gpr[3] + EFFTAB_COUNT))) break;
        const u32 entry = g_u32(ctx, ctx->gpr[3]) + ctx->gpr[28];
        const u32 flags = g_u32(ctx, entry + EFFREC_FLAGS);
        u32 particle;
        if (flags & 2) {
            particle = guest_call(ctx, PSO3_ParticleCtrl_NewById2, self + TEC_POS, sp + STK_START_POS_X, g_u32(ctx, entry));
        } else if (flags & 1) {
            g_w32(ctx, sp + STK_RAISED_POS_Y, 0);
            g_w32(ctx, sp + STK_RAISED_POS_X, g_u32(ctx, self + TTEC_POS_X) + 0x8000u); /* addis 1; addi -0x8000 */
            g_w32(ctx, sp + STK_RAISED_POS_Z, g_u32(ctx, self + TTEC_POS_Z));
            const u32 list = g_u32(ctx, table + ((u32)g_s16(ctx, self + TEC_KIND) << 3));
            particle = guest_call(ctx, PSO3_ParticleCtrl_NewById2, self + TEC_POS, sp + STK_RAISED_POS_X, g_u32(ctx, list + ctx->gpr[28]));
        } else {
            particle = guest_call(ctx, PSO3_Particle_CreateFlag0, self + TEC_POS, g_u32(ctx, entry));
        }
        g_w32(ctx, g_u32(ctx, self + TEC_OBJECTS) + ctx->gpr[29], particle);
        ctx->gpr[3] = g_u32(ctx, g_u32(ctx, self + TEC_OBJECTS) + ctx->gpr[29]);
        if (ctx->gpr[3]) {
            const u32 rec = g_u32(ctx, table + ((u32)g_s16(ctx, self + TEC_KIND) << 3)) + ctx->gpr[28];
            if (g_u32(ctx, rec + EFFREC_FLAGS) & 0x20) {
                ctx->gpr[26] = guest_call(ctx, PSO3_BinModel_GetMotion, g_u32(ctx, G_SD_TECHNIC_MODEL), 0);
                const u32 model = guest_call(ctx, PSO3_BinModel_GetEntry_8001B6B0, g_u32(ctx, G_SD_TECHNIC_MODEL), 0);
                const u32 target = g_u32(ctx, g_u32(ctx, self + TEC_OBJECTS) + ctx->gpr[29]);
                set_fpr(ctx, 1, g_f32(ctx, POOL_BARTA_MOTION_SCALE));
                guest_call(ctx, PSO3_TObjMotion_SetTargetFlag200, target, model, g_u32(ctx, G_SD_TECHNIC_TEXLIST), ctx->gpr[26], 0);
            } else {
                set_fpr(ctx, 1, g_f32(ctx, rec + EFFREC_SCALE));
                set_fpr(ctx, 2, ctx->fpr[1]);
                guest_call(ctx, PSO3_TObj_SetXY40, ctx->gpr[3]);
            }
        }
        ctx->gpr[31]++;
        ctx->gpr[29] += 4;
        ctx->gpr[28] += 0xC;
    }
    ctx->gpr[26] = saved_r26;
    ctx->gpr[27] = saved_r27;
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x40);
}

/** 80135680 PSO3_TTecBarta_ComputeParams (82 instructions). Computes the Barta tech parameters: copies level params into +0xCC, adds the per-level scaling (battle rules use a different base and a final multiplier), then derives the float at +0x64 from +0xD0 plus 2*(level/5) and copies +0xD4 to +0x70. */
void port_TTecBarta_ComputeParams(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 biasAddr = F64_CVT_BIAS_BARTA; /* lis -0x7fc1; lfd 0x13c0 */
    ctx->gpr[31] = self;
    ctx->gpr[3] = guest_call(ctx, PSO3_Tech_ComputeLevelParams, 3, (u32)g_s16(ctx, self + TTEC_TECH_LEVEL), 0xFFFF);
    guest_call(ctx, PSO3_TTecAnti_CopyTechParams, self + TTEC_PARAMS, ctx->gpr[3]);
    int simple = 0;
    if (g_s16(ctx, self + TTEC_TECH_LEVEL) >= 0xF) {
        if (guest_call(ctx, PSO3_TObjPlayer_IsChallengeOrBattleRules) == 0) simple = 1;
    }
    if (simple) {
        const u32 cfg = TECH_SCALE_CFG; /* lis -0x7fba; addi -0x6c60 */
        const s32 mul = g_s16(ctx, cfg + TECHCFG_BARTA_MUL);
        const s32 add = g_s16(ctx, cfg + TECHCFG_BARTA_ADD);
        const u32 level = (u32)g_s16(ctx, self + TTEC_TECH_LEVEL);
        g_w32(ctx, sp + STK_CVT_HI, CVT_EXP_HI);
        ctx->fpr[1] = read_f64(ctx, biasAddr);
        g_w32(ctx, sp + STK_CVT_LO, ((u32)add + (u32)mul * level) ^ CVT_SIGN_FLIP);
        set_fpr(ctx, 0, (float)(read_f64(ctx, sp + STK_CVT_HI) - ctx->fpr[1]));
        write_f32(ctx, self + TTEC_PARAMS, ctx->fpr[0]);
    } else {
        const u32 prod = (u32)g_s16(ctx, self + TTEC_PER_LEVEL) * (u32)g_s16(ctx, self + TTEC_TECH_LEVEL);
        g_w32(ctx, sp + STK_CVT_HI, CVT_EXP_HI);
        ctx->fpr[1] = read_f64(ctx, biasAddr);
        set_fpr(ctx, 2, g_f32(ctx, self + TTEC_PARAMS));
        g_w32(ctx, sp + STK_CVT_LO, prod ^ CVT_SIGN_FLIP);
        set_fpr(ctx, 0, (float)(read_f64(ctx, sp + STK_CVT_HI) - ctx->fpr[1]));
        set_fpr(ctx, 0, (float)(ctx->fpr[2] + ctx->fpr[0]));
        write_f32(ctx, self + TTEC_PARAMS, ctx->fpr[0]);
        if (guest_call(ctx, PSO3_TObjPlayer_IsChallengeOrBattleRules) != 0) {
            set_fpr(ctx, 1, g_f32(ctx, self + TTEC_PARAMS));
            set_fpr(ctx, 0, g_f32(ctx, BATTLE_RULES_MUL_BASE + BRULES_MUL_BARTA)); /* lis -0x7fba; addi -0x6c14 */
            set_fpr(ctx, 0, (float)(ctx->fpr[1] * ctx->fpr[0]));
            write_f32(ctx, self + TTEC_PARAMS, ctx->fpr[0]);
        }
    }
    {
        const s32 level = g_s16(ctx, self + TTEC_TECH_LEVEL);
        const u32 half = (u32)port_div(level, 5) << 1;
        g_w32(ctx, sp + STK_CVT_HI, CVT_EXP_HI);
        ctx->fpr[1] = read_f64(ctx, biasAddr);
        set_fpr(ctx, 2, g_f32(ctx, self + TTEC_PARAM_D0));
        g_w32(ctx, sp + STK_CVT_LO, half ^ CVT_SIGN_FLIP);
        set_fpr(ctx, 0, (float)(read_f64(ctx, sp + STK_CVT_HI) - ctx->fpr[1]));
        set_fpr(ctx, 0, (float)(ctx->fpr[2] + ctx->fpr[0]));
        write_f32(ctx, self + TTEC_PARAM_64, ctx->fpr[0]);
        set_fpr(ctx, 0, g_f32(ctx, self + TTEC_PARAM_D4));
        write_f32(ctx, self + TTEC_PARAM_70, ctx->fpr[0]);
    }
    ctx->gpr[3] = 0x803F0000u; /* lis -0x7fc1 */
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80135820 PSO3_TTecBarta_Create2 (22 instructions). Allocates a 0x178-byte Barta tech object and constructs it
 * with the four arguments passed through; returns the object (0 when the allocation failed). */
void port_TTecBarta_Create2(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5], a6 = ctx->gpr[6];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x20);
    ctx->gpr[28] = a3; ctx->gpr[29] = a4; ctx->gpr[30] = a5; ctx->gpr[31] = a6;
    const u32 object = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x178);
    if (object) guest_call(ctx, PSO3_TTecBarta_Ctor2, object, a3, a4, a5, a6);
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80135964 PSO3_TTecBarta_Dtor (46 instructions). Destructor: sets the vtable 0x80458FB0, marks every effect object in
 * the array at +0x130 for deletion (count from the table at 0x803F1380, entry (s16 level at +0xC6) * 8 + 4), frees the
 * array, runs the Zonde base destructor, and frees self when the delete flag (s16 arg) is > 0. Returns self. */
void port_TTecBarta_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x20);
    ctx->gpr[26] = self; ctx->gpr[27] = flag;
    if (self) {
        g_w32(ctx, self + TTEC_VTABLE, VTABLE_TTecBarta);                    /* lis -0x7fba; addi -0x7050 */
        ctx->gpr[31] = 0; ctx->gpr[29] = 0; ctx->gpr[30] = BARTA_EFFECT_TABLE; ctx->gpr[28] = 0;   /* lis -0x7fc1; addi 0x1380 */
        for (;;) {
            const u32 count = g_u32(ctx, ctx->gpr[30] + ((u32)g_s16(ctx, self + TEC_KIND) << 3) + 4);
            if (!(ctx->gpr[28] < count)) break;
            const u32 obj = g_u32(ctx, g_u32(ctx, self + TEC_OBJECTS) + ctx->gpr[31]);
            ctx->gpr[3] = obj;
            if (obj) {
                guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, obj);               /* MarkForDelete */
                g_w32(ctx, g_u32(ctx, self + TEC_OBJECTS) + ctx->gpr[31], 0);
            }
            ctx->gpr[28]++; ctx->gpr[31] += 4;
        }
        guest_call(ctx, PSO3_OperatorDelete_800A546C, g_u32(ctx, self + TEC_OBJECTS));  /* operator delete[] */
        guest_call(ctx, PSO3_TTecFoieZondeBase_Dtor, self, 0);                   /* TTecFoieZondeBase_Dtor */
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, self);   /* Heap_Free */
    }
    ctx->gpr[3] = self;
    ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80135C3C PSO3_TTecBarta_Ctor2 (46 instructions). Constructs a Barta tech object: base constructor (arguments
 * passed through r3-r7), vtable pointers, 32 u16 slots at +0x134 set to 0xFFFF, flags, +0x24 raised by a pool
 * constant, effects and cast sound; copies the u16 at +0x1C of the owner (+0x1C) to +0xC8. Returns self. */
void port_TTecBarta_Ctor2(CPUState* ctx) {
    const u32 self = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5], a6 = ctx->gpr[6], a7 = ctx->gpr[7];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TTecFoieZondeBase_Ctor, self, a4, a5, a6, a7);
    g_w32(ctx, self + TTEC_VTABLE, VTABLE_TTecBarta);
    g_w32(ctx, self, g_u32(ctx, G_TTECBARTA_CLASS_PTR));
    guest_call(ctx, PSO3_TTecBarta_ComputeParams, self);
    for (u32 i = 0; i < 32; i++) g_w16(ctx, self + TTEC_SLOTS + 2 * i, 0xFFFF);
    ctx->gpr[3] = 64;
    g_w32(ctx, self + 0x174, 0);
    set_fpr(ctx, 0, g_f32(ctx, POOL_BARTA_CAST_RAISE));
    g_w32(ctx, self + FOIE_FLAGS_114, 0x40003);
    set_fpr(ctx, 1, g_f32(ctx, self + TEC_POS_Y));
    set_fpr(ctx, 0, (float)(ctx->fpr[1] + ctx->fpr[0]));
    write_f32(ctx, self + TEC_POS_Y, ctx->fpr[0]);
    guest_call(ctx, PSO3_TTecBarta_SpawnEffects, self);
    guest_call(ctx, PSO3_TTecBarta_PlayCastSE, self);
    const u32 owner = g_u32(ctx, self + TEC_TARGET);
    ctx->gpr[3] = owner;
    if (owner) {
        const u32 value = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, owner);
        g_w16(ctx, self + TEC_TARGET_ID, value);
    }
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80136600 PSO3_Table_ProcessEntry4 (17 instructions). If (a4 & 0xFFFF) < 4, passes the 0x30-byte table entry
 * at 0x804AA33C + 0x30*index, a5 and a3 on to PSO3_Table_Process6. Otherwise does nothing. */
void port_Table_ProcessEntry4(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5];
    port_frame_enter(ctx, 0x10);
    const u32 index = a4 & 0xFFFF;
    if (index < 4)
        guest_call(ctx, PSO3_Table_Process6, G_TTECCTRL_ARRAY /* lis -0x7fb5; addi -0x5cc4 */ + index * 0x30, a5, a3);
    port_frame_leave(ctx, 0x10);
}

/** 80136644 PSO3_Table_Process6 (13 instructions). If the signed index a4 < 6, calls
 * PSO3_Struct_Copy6BytesFloat(a3 + 8*index, a5). Otherwise does nothing. */
void port_Table_Process6(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5];
    port_frame_enter(ctx, 0x10);
    if ((s32)a4 < 6)
        guest_call(ctx, PSO3_Struct_Copy6BytesFloat, a3 + (a4 << 3), a5);
    port_frame_leave(ctx, 0x10);
}

/** 80139B18 PSO3_TTecFoie_PlayCastSE (73 instructions). Plays the Foie cast sound at self+0x20 for the level in (s16)[self+0xC6]; levels 0,3,4,5 also set a pitch parameter. */
void port_TTecFoie_PlayCastSE(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const s32 level = g_s16(ctx, self + TEC_KIND);
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    s32 pitch = 0;
    int has_pitch = 0, play = 1;
    switch (level) {
    case 0: pitch = 0x100; has_pitch = 1; break;
    case 1:
    case 2: break;
    case 3: pitch = -0x180; has_pitch = 1; break;
    case 4: pitch = -0x250; has_pitch = 1; break;
    case 5: pitch = -0x100; has_pitch = 1; break;
    default: play = 0; break;
    }
    if (play) {
        guest_call(ctx, PSO3_SE_Play_80130608, SE_FOIE_CAST /* lis 0x4003; addi -0x7800 */, self + TEC_POS, 0, 0);   /* SE_Play */
        if (has_pitch && (s32)ctx->gpr[3] >= 0)
            guest_call(ctx, PSO3_SE_SetParam, ctx->gpr[3], (u32)pitch, 0);                                  /* SE_SetParam */
    } else {
        ctx->gpr[3] = self;
    }
    port_frame_leave(ctx, 0x10);
}

/** 80139C3C PSO3_TTecFoie_SpawnEffects (124 instructions). Builds the Foie spell effects: creates the particle-position
 * object at self+0x20, allocates the effect array at +0x130, then for every record (12 bytes: data, flags, scale) of the
 * table entry for the s16 level at +0xC6 (table 0x803F1724, entries of {records, count}) creates a particle object
 * (flags bit0: ParticleCtrl at position +0x8000 with bit12 giving flag 0x2000, bit1: ParticleCtrl at the base position,
 * else CreateWithArgFlag0), stores it in the array, and for a non-null object applies bin-model flag 0x20 and the scale
 * x/y at +0x40/+0x44. Returns the address of the last table entry examined. */
void port_TTecFoie_SpawnEffects(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 TBL = FOIE_EFFECT_TABLE;                                 /* lis -0x7fc1; addi 0x1724 */
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    ctx->gpr[30] = self;
    g_w32(ctx, sp + STK_START_POS_X, g_u32(ctx, self + TTEC_POS_X));
    g_w32(ctx, sp + STK_START_POS_Y, 0);
    g_w32(ctx, sp + STK_START_POS_Z, g_u32(ctx, self + TTEC_POS_Z));
    guest_call(ctx, PSO3_ParticleCtrlPos_NewFromTables, self + TEC_POS, sp + STK_START_POS_X, 0x18);
    u32 entry = TBL + ((u32)g_s16(ctx, self + TEC_KIND) << 3);
    const u32 arr = guest_call(ctx, PSO3_OperatorNew_800A5494, g_u32(ctx, entry + EFFTAB_COUNT) << 2);   /* operator new */
    g_w32(ctx, self + TEC_OBJECTS, arr);
    ctx->gpr[27] = TBL;
    ctx->gpr[31] = 0; ctx->gpr[29] = 0; ctx->gpr[28] = 0;        /* r31 = index, r29 = index*4, r28 = index*12 */
    for (;;) {
        entry = TBL + ((u32)g_s16(ctx, self + TEC_KIND) << 3);
        ctx->gpr[3] = entry;
        if (!(ctx->gpr[31] < g_u32(ctx, entry + EFFTAB_COUNT))) break;
        const u32 rec = g_u32(ctx, entry) + ctx->gpr[28];
        const u32 flags = g_u32(ctx, rec + EFFREC_FLAGS);
        const u32 flag16 = ((flags >> 12) & 1) ? 0x2000u : 0;
        if (flags & 1) {
            g_w32(ctx, sp + STK_RAISED_POS_Y, 0);
            g_w32(ctx, sp + STK_RAISED_POS_X, g_u32(ctx, self + TTEC_POS_X) + 0x8000u);
            g_w32(ctx, sp + STK_RAISED_POS_Z, g_u32(ctx, self + TTEC_POS_Z));
            const u32 data = g_u32(ctx, g_u32(ctx, TBL + ((u32)g_s16(ctx, self + TEC_KIND) << 3)) + ctx->gpr[28]);
            const u32 obj = guest_call(ctx, PSO3_ParticleCtrl_Create, self + TEC_POS, sp + STK_RAISED_POS_X, data, flag16);
            g_w32(ctx, g_u32(ctx, self + TEC_OBJECTS) + ctx->gpr[29], obj);
        } else if (flags & 2) {
            const u32 obj = guest_call(ctx, PSO3_ParticleCtrl_Create, self + TEC_POS, sp + STK_START_POS_X, g_u32(ctx, rec), flag16);
            g_w32(ctx, g_u32(ctx, self + TEC_OBJECTS) + ctx->gpr[29], obj);
        } else {
            const u32 obj = guest_call(ctx, PSO3_Particle_CreateWithArgFlag0, self + TEC_POS, g_u32(ctx, rec), flag16);
            g_w32(ctx, g_u32(ctx, self + TEC_OBJECTS) + ctx->gpr[29], obj);
        }
        if (g_u32(ctx, g_u32(ctx, self + TEC_OBJECTS) + ctx->gpr[29]) != 0) {
            const u32 recs = g_u32(ctx, TBL + ((u32)g_s16(ctx, self + TEC_KIND) << 3));
            if (g_u32(ctx, recs + ctx->gpr[28] + EFFREC_FLAGS) & 0x20) {
                const u32 model = guest_call(ctx, PSO3_BinModel_GetEntry_Thunk, 0);
                const u32 obj = g_u32(ctx, g_u32(ctx, self + TEC_OBJECTS) + ctx->gpr[29]);
                set_fpr(ctx, 1, g_f32(ctx, POOL_FOIE_MOTION_SCALE));
                guest_call(ctx, PSO3_TObjMotion_SetTargetFlag200, obj, model, g_u32(ctx, G_SD_TECHNIC_TEXLIST), 0, 1);
            }
            const u32 recs2 = g_u32(ctx, TBL + ((u32)g_s16(ctx, self + TEC_KIND) << 3));
            const u32 obj = g_u32(ctx, g_u32(ctx, self + TEC_OBJECTS) + ctx->gpr[29]);
            set_fpr(ctx, 1, g_f32(ctx, recs2 + ctx->gpr[28] + EFFREC_SCALE));
            set_fpr(ctx, 2, ctx->fpr[1]);
            guest_call(ctx, PSO3_TObj_SetXY40, obj);
        }
        ctx->gpr[31]++; ctx->gpr[29] += 4; ctx->gpr[28] += 0xC;
    }
    ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x40);
}

/** 80139E2C PSO3_TTecFoie_ComputeParams (80 instructions). Fills the Foie tech parameters at +0xCC from the level
 * (s16 at +0xC4), scales +0xCC by the level / rules tables, and sets +0x64 and +0x70. Returns the clamped level
 * word as the original leaves it in r3 (xoris 0x8000). */
void port_TTecFoie_ComputeParams(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    const u32 params = guest_call(ctx, PSO3_Tech_ComputeLevelParams, 0, (u32)g_s16(ctx, self + TTEC_TECH_LEVEL), 0xFFFF);
    guest_call(ctx, PSO3_TTecAnti_CopyTechParams, self + TTEC_PARAMS, params);
    if (g_s16(ctx, self + TTEC_TECH_LEVEL) >= 0xF && !guest_call(ctx, PSO3_TObjPlayer_IsChallengeOrBattleRules)) {   /* IsChallengeOrBattleRules */
        const u32 table = TECH_SCALE_CFG;                          /* lis -0x7fba; addi -0x6c60 */
        const u32 level = (u32)g_s16(ctx, self + TTEC_TECH_LEVEL);
        const u32 slope = (u32)g_s16(ctx, table + TECHCFG_SLOPE);
        const u32 base = (u32)g_s16(ctx, table);
        const u32 product = slope * level;
        g_w32(ctx, sp + STK_CVT_HI, CVT_EXP_HI);
        set_fpr(ctx, 1, read_f64(ctx, F64_CVT_BIAS_FOIE));                 /* lis -0x7fc1; lfd 0x1760: 2^52 + 2^31 bias */
        g_w32(ctx, sp + STK_CVT_LO, (base + product) ^ CVT_SIGN_FLIP);
        set_fpr(ctx, 0, read_f64(ctx, sp + STK_CVT_HI));
        set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[1]));
        write_f32(ctx, self + TTEC_PARAMS, ctx->fpr[0]);
    } else {
        const u32 per_level = (u32)g_s16(ctx, self + TTEC_PER_LEVEL);
        const u32 level = (u32)g_s16(ctx, self + TTEC_TECH_LEVEL);
        g_w32(ctx, sp + STK_CVT_HI, CVT_EXP_HI);
        const u32 product = per_level * level;
        set_fpr(ctx, 1, read_f64(ctx, F64_CVT_BIAS_FOIE));
        set_fpr(ctx, 2, g_f32(ctx, self + TTEC_PARAMS));
        g_w32(ctx, sp + STK_CVT_LO, product ^ CVT_SIGN_FLIP);
        set_fpr(ctx, 0, read_f64(ctx, sp + STK_CVT_HI));
        set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[1]));
        set_fpr(ctx, 0, (float)(ctx->fpr[2] + ctx->fpr[0]));
        write_f32(ctx, self + TTEC_PARAMS, ctx->fpr[0]);
        if (guest_call(ctx, PSO3_TObjPlayer_IsChallengeOrBattleRules)) {                     /* IsChallengeOrBattleRules */
            set_fpr(ctx, 1, g_f32(ctx, self + TTEC_PARAMS));
            set_fpr(ctx, 0, g_f32(ctx, BATTLE_RULES_MUL_BASE /* lis -0x7fba; lfs -0x6c14 */));
            set_fpr(ctx, 0, (float)(ctx->fpr[1] * ctx->fpr[0]));
            write_f32(ctx, self + TTEC_PARAMS, ctx->fpr[0]);
        }
    }
    const u32 clamped = guest_call(ctx, PSO3_TTecCtrl_ClampNonNegative, (u32)(g_s16(ctx, self + TTEC_TECH_LEVEL) - 4));
    ctx->gpr[3] = clamped ^ CVT_SIGN_FLIP;
    g_w32(ctx, sp + STK_CVT_LO, ctx->gpr[3]);
    set_fpr(ctx, 2, read_f64(ctx, F64_CVT_BIAS_FOIE));
    g_w32(ctx, sp + STK_CVT_HI, CVT_EXP_HI);
    set_fpr(ctx, 0, g_f32(ctx, self + TTEC_PARAM_D0));
    set_fpr(ctx, 1, read_f64(ctx, sp + STK_CVT_HI));
    set_fpr(ctx, 1, (float)(ctx->fpr[1] - ctx->fpr[2]));
    set_fpr(ctx, 0, (float)(ctx->fpr[0] + ctx->fpr[1]));
    write_f32(ctx, self + TTEC_PARAM_64, ctx->fpr[0]);
    set_fpr(ctx, 0, g_f32(ctx, self + TTEC_PARAM_D4));
    write_f32(ctx, self + TTEC_PARAM_70, ctx->fpr[0]);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8013A094 PSO3_TTecFoie_Create2 (22 instructions). Allocates 0x134 bytes and, if that succeeded, constructs a TTecFoie
 * in it with the four arguments (r3..r6). Returns the new object, or 0 when the allocation failed. */
void port_TTecFoie_Create2(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5], a6 = ctx->gpr[6];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x20);
    ctx->gpr[28] = a3; ctx->gpr[29] = a4; ctx->gpr[30] = a5; ctx->gpr[31] = a6;
    const u32 mem = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x134);         /* Heap_Alloc */
    if (mem) guest_call(ctx, PSO3_TTecFoie_Ctor, mem, a3, a4, a5, a6);  /* TTecFoie_Ctor */
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8013A0EC PSO3_TTecFoie_Dtor (41 instructions). Marks the child UI objects for deletion, frees the child array, runs the Zonde base dtor and frees self when (s16)flags > 0; returns self. */
void port_TTecFoie_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[27] = self;
    ctx->gpr[28] = arg4;
    if (self) {
        g_w32(ctx, self + TTEC_VTABLE, VTABLE_TTecFoie);
        ctx->gpr[29] = 0;
        ctx->gpr[30] = FOIE_EFFECT_TABLE /* lis -0x7fc1; addi 0x1724 */;
        ctx->gpr[31] = 0;
        for (;;) {
            const u32 level8 = (u32)g_s16(ctx, self + TEC_KIND) << 3;
            const u32 count = g_u32(ctx, ctx->gpr[30] + level8 + EFFTAB_COUNT);
            if (!(ctx->gpr[29] < count)) break;
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, g_u32(ctx, g_u32(ctx, self + TEC_OBJECTS) + ctx->gpr[31]));   /* UIObject_MarkForDelete */
            ctx->gpr[29]++;
            ctx->gpr[31] += 4;
        }
        guest_call(ctx, PSO3_OperatorDelete_800A546C, g_u32(ctx, self + TEC_OBJECTS));                                   /* OperatorDelete */
        guest_call(ctx, PSO3_TTecFoieZondeBase_Dtor, self, 0);                                                    /* TTecFoieZondeBase_Dtor */
        if ((s16)arg4 > 0)
            guest_call(ctx, PSO3_Heap_Free, self);                                                   /* Heap_Free */
    }
    ctx->gpr[3] = self;
    ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 801AEAAC PSO3_TAdChrSelBSlotGC_WaitTransitionOut (17 instructions). When the transition step is <= 13, clears [self+0x24] and sets the state [self+0x1C] to 1. */
void port_TAdChrSelBSlotGC_WaitTransitionOut(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    if ((s32)guest_call(ctx, PSO3_TAdChrSelBSlotGC_GetTransitionStep, self) <= 0xD) {           /* GetTransitionStep */
        ctx->gpr[3] = 0;
        g_w32(ctx, self + BSLOT_COUNTER, 0);
        g_w32(ctx, self + BSLOT_STATE, 1);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801AEBCC PSO3_TAdChrSelBSlotGC_PopulateSlots (50 instructions). Fills the four character slots: draws each slot label and pushes valid slots onto the array object, then sets the state [self+0x1C] to 0x14. */
void port_TAdChrSelBSlotGC_PopulateSlots(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[29] = self;
    ctx->gpr[3] = g_u32(ctx, self + BSLOT_VEC2_OBJ);
    if (ctx->gpr[3])
        guest_call(ctx, PSO3_Vec2_Copy_Thunk11, ctx->gpr[3], 2, BSLOT_LABEL_VEC2 /* lis -0x7fbf; addi 0x2760 */);   /* Vec2_Copy_Thunk11 */
    ctx->gpr[30] = 0;
    ctx->gpr[31] = 0;
    do {
        const u32 slot = ctx->gpr[30];
        const u32 entry = BSLOT_SLOT_POS_TABLE /* lis -0x7fbf; addi 0x2740 */ + ctx->gpr[31];
        if (g_u32(ctx, self + BSLOT_LABEL_FONT)) {
            const u32 label = guest_call(ctx, PSO3_TAdChrSelBSlotGC_BuildSlotLabel, self, slot, slot, entry);        /* BuildSlotLabel */
            guest_call(ctx, PSO3_Font_MeasureAndDrawText, g_u32(ctx, self + BSLOT_LABEL_FONT), label);                   /* Font_MeasureAndDrawText */
        }
        const u32 valid = guest_call(ctx, PSO3_TAdChrSelBSlotGC_IsSlotCharValid, self, slot);                         /* IsSlotCharValid */
        if (valid) {
            ctx->gpr[3] = g_u32(ctx, self + BSLOT_SLOT_ARRAY);
            if (ctx->gpr[3])
                guest_call(ctx, PSO3_Array_Push2F, ctx->gpr[3], entry);                           /* Array_Push2F */
        }
        ctx->gpr[30]++;
        ctx->gpr[31] += 8;
    } while (ctx->gpr[30] < 4);
    g_w32(ctx, self + BSLOT_STATE, 0x14);
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 801AEC94 PSO3_TAdChrSelBSlotGC_PushSlotPositions (36 instructions). When the transition step is 0x19: pushes the four
 * 2-vectors at 0x80412740 (+0, +8, +0x10, +0x18) onto the position history of the object at self+0x2C (when it exists)
 * and sets the slot state at +0x1C to 0x13. */
void port_TAdChrSelBSlotGC_PushSlotPositions(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if ((s32)guest_call(ctx, PSO3_TAdChrSelBSlotGC_GetTransitionStep, self) == 0x19) {       /* GetTransitionStep */
        const u32 history = g_u32(ctx, self + BSLOT_POS_HISTORY);
        ctx->gpr[3] = history;
        if (history) {
            guest_call(ctx, PSO3_TAdChrSel_PushVec2History, history, BSLOT_SLOT_POS_TABLE);                       /* lis -0x7fbf; addi 0x2740 */
            guest_call(ctx, PSO3_TAdChrSel_PushVec2History, g_u32(ctx, self + BSLOT_POS_HISTORY), BSLOT_SLOT_POS_TABLE + 8);
            guest_call(ctx, PSO3_TAdChrSel_PushVec2History, g_u32(ctx, self + BSLOT_POS_HISTORY), BSLOT_SLOT_POS_TABLE + 0x10);
            guest_call(ctx, PSO3_TAdChrSel_PushVec2History, g_u32(ctx, self + BSLOT_POS_HISTORY), BSLOT_SLOT_POS_TABLE + 0x18);
        }
        ctx->gpr[0] = 0x13;
        g_w32(ctx, self + BSLOT_STATE, 0x13);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* Shared body of the three TAdChrSelBSlotGC_ShowMsgN functions: `winOff` is the message-window slot, `late` the
 * transition step above which the window is closed again and the slot goes to state `state`; otherwise below step 12 the
 * base window at +0x40 is closed (state 1), else the message window `msg` is created once the slot counter at +0x24 is
 * above 10. */

/** 801AED24 PSO3_TAdChrSelBSlotGC_ShowMsg13 (51 instructions). Message window 0x13 in slot +0x64 (see h128_g2_ShowMsg). */
void port_TAdChrSelBSlotGC_ShowMsg13(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    h128_g2_ShowMsg(ctx, self, BSLOT_MSG13_WINDOW, 0x18, 0x12, 0x13);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801AEEC4 PSO3_TAdChrSelBSlotGC_ShowMsg11 (51 instructions). Message window 0x11 in slot +0x60 (see h128_g2_ShowMsg). */
void port_TAdChrSelBSlotGC_ShowMsg11(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    h128_g2_ShowMsg(ctx, self, BSLOT_MSG11_WINDOW, 0x15, 0x10, 0x11);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801AEF90 PSO3_TAdChrSelBSlotGC_ShowMsgF (51 instructions). Per-frame step of the message "F" state of the
 * character-select B slot: past transition step 0x14 closes the window at +0x5C and sets state (+0x1C) = 0xF;
 * before step 0xC closes the window at +0x40 and sets state 0xF; otherwise, once +0x24 > 10 and no window exists,
 * creates the message window (kind 1, text 0xF) on the parent scene and stores it at +0x5C. */
void port_TAdChrSelBSlotGC_ShowMsgF(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if ((s32)guest_call(ctx, PSO3_TAdChrSelBSlotGC_GetTransitionStep, self) > 0x14) {       /* GetTransitionStep */
        h128_g4_close_at(ctx, self, BSLOT_MSGF_WINDOW);
        g_w32(ctx, self + BSLOT_STATE, 0xF);
    } else if ((s32)guest_call(ctx, PSO3_TAdChrSelBSlotGC_GetTransitionStep, self) < 0xC) {
        h128_g4_close_at(ctx, self, BSLOT_BASE_WINDOW);
        g_w32(ctx, self + BSLOT_STATE, 0xF);
    } else if ((s32)g_u32(ctx, self + BSLOT_COUNTER) > 0xA && g_u32(ctx, self + BSLOT_MSGF_WINDOW) == 0) {
        if (!guest_call(ctx, PSO3_TAdChrSelBSlotGC_GetParentScene, ctx->gpr[3]))         /* GetParentScene */
            guest_call(ctx, PSO3_TAdChrSelASlot_GetOrCreateAndMark, 2);
        const u32 parent = guest_call(ctx, PSO3_TAdChrSelBSlotGC_GetParentScene, ctx->gpr[3]);
        const u32 window = guest_call(ctx, PSO3_TAdChrSelASlotGC_CreateMessageWindow, parent, 1, 0xF);    /* CreateMessageWindow */
        g_w32(ctx, self + BSLOT_MSGF_WINDOW, window);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801AF05C PSO3_TAdChrSelBSlotGC_ShowMsgD (51 instructions). Per transition step: > 0x13 closes the window at +0x58 and sets state +0x1C = 0xE; < 0xC closes the window at +0x40 and sets state 0xF; otherwise, once +0x24 > 0xA and no window at +0x58, creates message window 0xD (modal 1) on the parent scene (creating the A-slot scene first if needed). */
void port_TAdChrSelBSlotGC_ShowMsgD(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    (void)port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if ((s32)guest_call(ctx, PSO3_TAdChrSelBSlotGC_GetTransitionStep, self) > 0x13) {
        ctx->gpr[3] = g_u32(ctx, self + BSLOT_MSGD_WINDOW);
        if (ctx->gpr[3]) {
            guest_call(ctx, PSO3_Window_Close, ctx->gpr[3]);
            g_w32(ctx, self + BSLOT_MSGD_WINDOW, 0);
        }
        g_w32(ctx, self + BSLOT_STATE, 0xE);
    } else {
        ctx->gpr[3] = self;
        if ((s32)guest_call(ctx, PSO3_TAdChrSelBSlotGC_GetTransitionStep, self) < 0xC) {
            ctx->gpr[3] = g_u32(ctx, self + BSLOT_BASE_WINDOW);
            if (ctx->gpr[3]) {
                guest_call(ctx, PSO3_Window_Close, ctx->gpr[3]);
                g_w32(ctx, self + BSLOT_BASE_WINDOW, 0);
            }
            g_w32(ctx, self + BSLOT_STATE, 0xF);
        } else if ((s32)g_u32(ctx, self + BSLOT_COUNTER) > 0xA && g_u32(ctx, self + BSLOT_MSGD_WINDOW) == 0) {
            if (guest_call(ctx, PSO3_TAdChrSelBSlotGC_GetParentScene, ctx->gpr[3]) == 0)
                guest_call(ctx, PSO3_TAdChrSelASlot_GetOrCreateAndMark, 2);
            guest_call(ctx, PSO3_TAdChrSelBSlotGC_GetParentScene, ctx->gpr[3]);
            g_w32(ctx, self + BSLOT_MSGD_WINDOW, guest_call(ctx, PSO3_TAdChrSelASlotGC_CreateMessageWindow, ctx->gpr[3], 1, 0xD));
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801AF128 PSO3_TAdChrSelBSlotGC_ShowMsgB (51 instructions). By transition step: closes the message window at +0x54 (step > 18, state 13) or +0x40 (step < 12, state 15), otherwise creates the message window at +0x54 once [self+0x24] > 10. */
void port_TAdChrSelBSlotGC_ShowMsgB(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    if ((s32)guest_call(ctx, PSO3_TAdChrSelBSlotGC_GetTransitionStep, self) > 0x12) {
        const u32 win = g_u32(ctx, self + BSLOT_MSGB_WINDOW);
        ctx->gpr[3] = win;
        if (win) {
            guest_call(ctx, PSO3_Window_Close, win);                      /* Window_Close */
            g_w32(ctx, self + BSLOT_MSGB_WINDOW, 0);
        }
        g_w32(ctx, self + BSLOT_STATE, 0xD);
    } else {
        const s32 step = (s32)guest_call(ctx, PSO3_TAdChrSelBSlotGC_GetTransitionStep, self);
        if (step < 0xC) {
            const u32 win = g_u32(ctx, self + BSLOT_BASE_WINDOW);
            ctx->gpr[3] = win;
            if (win) {
                guest_call(ctx, PSO3_Window_Close, win);                  /* Window_Close */
                g_w32(ctx, self + BSLOT_BASE_WINDOW, 0);
            }
            g_w32(ctx, self + BSLOT_STATE, 0xF);
        } else if ((s32)g_u32(ctx, self + BSLOT_COUNTER) > 0xA && g_u32(ctx, self + BSLOT_MSGB_WINDOW) == 0) {
            if (guest_call(ctx, PSO3_TAdChrSelBSlotGC_GetParentScene) == 0)                  /* GetParentScene */
                guest_call(ctx, PSO3_TAdChrSelASlot_GetOrCreateAndMark, 2);                    /* TAdChrSelASlot_GetOrCreateAndMark */
            const u32 parent = guest_call(ctx, PSO3_TAdChrSelBSlotGC_GetParentScene);
            const u32 win = guest_call(ctx, PSO3_TAdChrSelASlotGC_CreateMessageWindow, parent, 1, 0xB);   /* CreateMessageWindow */
            g_w32(ctx, self + BSLOT_MSGB_WINDOW, win);
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801AF760 PSO3_TAdChrSelBSlotGC_ShowFormatPrompt (59 instructions). Per-frame step of the format-prompt state:
 * past transition step 0x11 closes the window at +0x50 and sets state (+0x1C) = 0xC; before step 0xC closes the
 * window at +0x40 and sets state 1; otherwise, once +0x24 > 10, no popup exists at +0x6C and a parent scene
 * exists, opens a Yes/No popup (kind 1, argument from the global at -0x4178(r13) through
 * PSO3_TObjCMName_ReturnZeroB_Thunk, or 0) and sets state 6. */
void port_TAdChrSelBSlotGC_ShowFormatPrompt(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    if ((s32)guest_call(ctx, PSO3_TAdChrSelBSlotGC_GetTransitionStep, self) > 0x11) {       /* GetTransitionStep */
        h128_g4_close_at(ctx, self, BSLOT_FORMAT_WINDOW);
        g_w32(ctx, self + BSLOT_STATE, 0xC);
    } else if ((s32)guest_call(ctx, PSO3_TAdChrSelBSlotGC_GetTransitionStep, self) < 0xC) {
        h128_g4_close_at(ctx, self, BSLOT_BASE_WINDOW);
        g_w32(ctx, self + BSLOT_STATE, 1);
    } else if ((s32)g_u32(ctx, self + BSLOT_COUNTER) > 0xA && g_u32(ctx, self + BSLOT_YESNO_POPUP) == 0) {
        if (guest_call(ctx, PSO3_TAdChrSelBSlotGC_GetParentScene, ctx->gpr[3])) {        /* GetParentScene */
            if (guest_call(ctx, PSO3_Global_Get4178))                   /* Global_Get4178 */
                ctx->gpr[31] = guest_call(ctx, PSO3_TObjCMName_ReturnZeroB_Thunk, guest_call(ctx, PSO3_Global_Get4178));
            else
                ctx->gpr[31] = 0;
            const u32 parent = guest_call(ctx, PSO3_TAdChrSelBSlotGC_GetParentScene, ctx->gpr[3]);
            const u32 popup = guest_call(ctx, PSO3_Window_ShowYesNoPopupB, parent, 1, ctx->gpr[31]);   /* ShowYesNoPopupB */
            g_w32(ctx, self + BSLOT_YESNO_POPUP, popup);
            g_w32(ctx, self + BSLOT_STATE, 6);
        }
    }
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801AF84C PSO3_TAdChrSelBSlotGC_ShowMsg7 (51 instructions). Message window 7 in slot +0x4C (see h128_g2_ShowMsg). */
void port_TAdChrSelBSlotGC_ShowMsg7(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    h128_g2_ShowMsg(ctx, self, BSLOT_MSG7_WINDOW, 0x10, 5, 7);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801AF918 PSO3_TAdChrSelBSlotGC_ShowMsg5 (51 instructions). Same as ShowMsgF for message 5: past transition step
 * 0xF closes the window at +0x48 and sets state (+0x1C) = 4; before step 0xC closes the window at +0x40 and sets
 * state 1; otherwise creates the message window (kind 1, text 5) and stores it at +0x48. */
void port_TAdChrSelBSlotGC_ShowMsg5(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if ((s32)guest_call(ctx, PSO3_TAdChrSelBSlotGC_GetTransitionStep, self) > 0xF) {        /* GetTransitionStep */
        h128_g4_close_at(ctx, self, BSLOT_MSG5_WINDOW);
        g_w32(ctx, self + BSLOT_STATE, 4);
    } else if ((s32)guest_call(ctx, PSO3_TAdChrSelBSlotGC_GetTransitionStep, self) < 0xC) {
        h128_g4_close_at(ctx, self, BSLOT_BASE_WINDOW);
        g_w32(ctx, self + BSLOT_STATE, 1);
    } else if ((s32)g_u32(ctx, self + BSLOT_COUNTER) > 0xA && g_u32(ctx, self + BSLOT_MSG5_WINDOW) == 0) {
        if (!guest_call(ctx, PSO3_TAdChrSelBSlotGC_GetParentScene, ctx->gpr[3]))         /* GetParentScene */
            guest_call(ctx, PSO3_TAdChrSelASlot_GetOrCreateAndMark, 2);
        const u32 parent = guest_call(ctx, PSO3_TAdChrSelBSlotGC_GetParentScene, ctx->gpr[3]);
        const u32 window = guest_call(ctx, PSO3_TAdChrSelASlotGC_CreateMessageWindow, parent, 1, 5);      /* CreateMessageWindow */
        g_w32(ctx, self + BSLOT_MSG5_WINDOW, window);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801AF9E4 PSO3_TAdChrSelBSlotGC_ShowMsg3 (51 instructions). Same as ShowMsgD with step threshold 0xE, window at +0x44, states 3 / 1 and message window 3. */
void port_TAdChrSelBSlotGC_ShowMsg3(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    (void)port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if ((s32)guest_call(ctx, PSO3_TAdChrSelBSlotGC_GetTransitionStep, self) > 0xE) {
        ctx->gpr[3] = g_u32(ctx, self + BSLOT_MSG3_WINDOW);
        if (ctx->gpr[3]) {
            guest_call(ctx, PSO3_Window_Close, ctx->gpr[3]);
            g_w32(ctx, self + BSLOT_MSG3_WINDOW, 0);
        }
        g_w32(ctx, self + BSLOT_STATE, 3);
    } else {
        ctx->gpr[3] = self;
        if ((s32)guest_call(ctx, PSO3_TAdChrSelBSlotGC_GetTransitionStep, self) < 0xC) {
            ctx->gpr[3] = g_u32(ctx, self + BSLOT_BASE_WINDOW);
            if (ctx->gpr[3]) {
                guest_call(ctx, PSO3_Window_Close, ctx->gpr[3]);
                g_w32(ctx, self + BSLOT_BASE_WINDOW, 0);
            }
            g_w32(ctx, self + BSLOT_STATE, 1);
        } else if ((s32)g_u32(ctx, self + BSLOT_COUNTER) > 0xA && g_u32(ctx, self + BSLOT_MSG3_WINDOW) == 0) {
            if (guest_call(ctx, PSO3_TAdChrSelBSlotGC_GetParentScene, ctx->gpr[3]) == 0)
                guest_call(ctx, PSO3_TAdChrSelASlot_GetOrCreateAndMark, 2);
            guest_call(ctx, PSO3_TAdChrSelBSlotGC_GetParentScene, ctx->gpr[3]);
            g_w32(ctx, self + BSLOT_MSG3_WINDOW, guest_call(ctx, PSO3_TAdChrSelASlotGC_CreateMessageWindow, ctx->gpr[3], 1, 3));
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801B6724 PSO3_TAdEnterBaseGC_Dtor (41 instructions). Sets vtable 0x804697F8 at +0x18, marks the UI objects at +0x2C/+0x30/+0x34 for deletion (clearing each), runs the TObject destructor (arg 0) and frees the object when the delete flag (s16 arg) is positive; returns self. */
void port_TAdEnterBaseGC_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    (void)port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg4;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TAdEnterBaseGC); /* lis -0x7fb9; addi -0x6808 */
        for (u32 off = ENTER_UI_FIRST; off <= ENTER_UI_LAST; off += 4) {
            ctx->gpr[3] = g_u32(ctx, self + off);
            if (ctx->gpr[3]) {
                guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, ctx->gpr[3]);
                g_w32(ctx, self + off, 0);
            }
        }
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)arg4 > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801B67C8 PSO3_TAdEnterBaseGC_Ctor (20 instructions). TObject ctor, vtable 0x804697F8, copies the id from -0x72D8(r13) to +0, InitMembers(self, 0); returns self. */
void port_TAdEnterBaseGC_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, arg4);                       /* TObject_Ctor */
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TAdEnterBaseGC);
    g_w32(ctx, self, g_u32(ctx, G_CLASSDESC_TADENTERBASEGC));
    guest_call(ctx, PSO3_TAdEnterBaseGC_InitMembers, self, 0);                          /* InitMembers */
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801DEEFC PSO3_Vec3_Copy_ThunkC (25 instructions). Initialises an object: +0x24 = table+0x40, +0..+8 and
 * +0xC..+0x14 copied from the vectors at table+0x18 / +0x24 (table 0x8046D238), +0x18 and +0x1C = a pool float,
 * +0x20 = 1. Returns self. */
void port_Vec3_Copy_ThunkC(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    const u32 table = 0x8046D238u;                              /* lis -0x7fb9; addi -0x2dc8 */
    ctx->gpr[31] = table;
    ctx->gpr[30] = self;
    g_w32(ctx, self + 0x24, table + 0x40);
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self, table + 0x18);
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + 0xC, table + 0x24);
    set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x4880));
    write_f32(ctx, self + 0x18, ctx->fpr[0]);
    write_f32(ctx, self + 0x1C, ctx->fpr[0]);
    g_w32(ctx, self + 0x20, 1);
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8022DF74 PSO3_ByteSwap16And32_Alt16 (13 instructions). Byte-swaps the record at self: the Alt10 part, then the
 * Alt4 part at self+0xC. */
void port_ByteSwap16And32_Alt16(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16And32_Alt10, self);
    guest_call(ctx, PSO3_ByteSwap32And16Alt4, self + 0xC);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8022F3C0 PSO3_ByteSwap32And16Alt4 (15 instructions). Byte-swaps a u32 at self and two u16 at self+4, self+6. */
void port_ByteSwap32And16Alt4(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap32InPlace, self);
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + 4);
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + 6);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80286108 PSO3_ByteSwap16At2_Thunk36 (13 instructions). Byte-swaps the halfword at self+2, then the word at self+0x10. */
void port_ByteSwap16At2_Thunk36(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16AtPlus2, self);
    guest_call(ctx, PSO3_ByteSwap32InPlaceViaThunk2, self + 0x10);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8028617C PSO3_ByteSwap32InPlaceViaThunk2 (8 instructions). Thunk: byte-swaps the u32 at a3 in place
 * (PSO3_ByteSwap32InPlace). */
void port_ByteSwap32InPlaceViaThunk2(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_ByteSwap32InPlace, a3);
    port_frame_leave(ctx, 0x10);
}

/** 802B26A4 PSO3_TCCAdAeMultiPlyFileSelect_Dtor (75 instructions). Marks the child UI objects (+0x64,+0x68,+0x6C,+0x60,+0x74,+0x70 and the 4-entry global list at 0x804F26E8) for deletion and clears them, clears the singleton -0x4170(r13), runs the menu-seq base dtor, frees self if (s16)arg > 0; returns self. */
void port_TCCAdAeMultiPlyFileSelect_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg4;
    if (self) {
        static const u32 offs[6] = { FILESEL_LAYER_A, FILESEL_LAYER_B, FILESEL_LAYER_C, FILESEL_AE_PARENT, 0x74, FILESEL_SLOT_PARENT };
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TCCAdAeMultiPlyFileSelect);
        for (int i = 0; i < 6; i++) {
            const u32 obj = g_u32(ctx, self + offs[i]);
            ctx->gpr[3] = obj;
            if (obj) {
                guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, obj);                  /* UIObject_MarkForDelete */
                g_w32(ctx, self + offs[i], 0);
            }
        }
        ctx->gpr[29] = 0;
        ctx->gpr[28] = 0;
        ctx->gpr[26] = 0;
        ctx->gpr[27] = G_FILESEL_SLOT_LAYER_PTRS /* lis -0x7fb1; addi 0x26e8 */;
        do {
            const u32 obj = g_u32(ctx, ctx->gpr[27] + ctx->gpr[29]);
            ctx->gpr[3] = obj;
            if (obj) {
                guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, obj);
                g_w32(ctx, ctx->gpr[27] + ctx->gpr[29], ctx->gpr[28]);
            }
            ctx->gpr[26]++;
            ctx->gpr[29] += 4;
        } while ((s32)ctx->gpr[26] < 4);
        g_w32(ctx, G_MULTIPLY_FILE_SELECT_INSTANCE, 0);
        guest_call(ctx, PSO3_TCCMenuSeqBase_Dtor, self, 0);                      /* TCCMenuSeqBase_Dtor */
        if ((s16)arg4 > 0)
            guest_call(ctx, PSO3_Heap_Free, self);                     /* Heap_Free */
    }
    ctx->gpr[3] = self;
    ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 802B29E8 PSO3_TCCAdAeMultiPlyFileSelect_Create (24 instructions). Singleton creator: returns 0 if -0x4170(r13) is already set, otherwise allocates 0x478 bytes, runs the ctor (parent = r3), stores and returns the object. */
void port_TCCAdAeMultiPlyFileSelect_Create(CPUState* ctx) {
    const u32 parent = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = parent;
    if (g_u32(ctx, G_MULTIPLY_FILE_SELECT_INSTANCE) != 0) {
        ctx->gpr[3] = 0;
    } else {
        u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x478);              /* Heap_Alloc */
        if (obj)
            obj = guest_call(ctx, PSO3_TCCAdAeMultiPlyFileSelect_Ctor, obj, parent);        /* TCCAdAeMultiPlyFileSelect_Ctor */
        g_w32(ctx, G_MULTIPLY_FILE_SELECT_INSTANCE, obj);
        ctx->gpr[3] = obj;
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802EFCA4 PSO3_TCardMapDataDL_ClearEntries (21 instructions). Resets the 0x60 entries (0x28 bytes each, from
 * +0x24) with PSO3_Struct_InitFF and clears the count at +0x20. */
void port_TCardMapDataDL_ClearEntries(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    ctx->gpr[30] = 0;
    ctx->gpr[31] = 0;
    do {
        guest_call(ctx, PSO3_Struct_InitFF, self + ctx->gpr[31] + MDL_ENTRIES);
        ctx->gpr[30]++;
        ctx->gpr[31] += MDL_ENTRY_SIZE;
    } while ((s32)ctx->gpr[30] < 0x60);
    g_w32(ctx, self + MDL_COUNT, 0);
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}
