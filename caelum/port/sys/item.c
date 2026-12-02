/* Batch81 readable ports: 2026-11-10 recordings audit, item and effect destructors, card handles, sky scene, quest reader (pso_ep3_ports_batch81.md). */
#include "port.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* Field offsets of the game objects used below (also see layout.h). */
enum {
    OBJ_VTABLE = 0x18,            /* every TObject: the vtable pointer */
    ENEMY_POS = 0x38,             /* vec3: current position */
    ENEMY_PREV_POS = 0x44,        /* vec3: previous position */
    ENEMY_POS_SAVE_B = 0x290,     /* vec3: second saved position */
    ENEMY_POS_SAVE_A = 0x29C,     /* vec3: first saved position */
    ITEM_OWNER = 0xF0,            /* the owner object (0 = none) */
    ITEM_MODEL = 0xF4,            /* the model pointer */
    SHOOTMODEL_ITEM = 0x54,       /* the item object the shoot model belongs to */
    FIVESHOT_COUNTER = 0x228,     /* s32 counter, decays by 0x2000 per tick */
    FIVESHOT_STEP = 0x22C,        /* f32 value stepped towards a target */
    STAGEROOT_PARENT = 0,         /* the parent component */
    STAGEROOT_VTABLE = 0xC,       /* StageComp root vtable (the root has no +0x18 vtable) */
    SKY_FIRST_CHILD = 0x10,       /* sky scene: child rendered under the render-state toggle */
    SKY_SECOND_CHILD = 0x14,      /* sky scene: child always rendered */
    FIG_OVERLAY_ALPHA_F = 0x46C,  /* f32 overlay value */
    FIG_OVERLAY_ALPHA_H = 0x210,  /* s16: the same value, truncated */
    FIG_PATH_COUNT = 0x41C,       /* number of move-path entries */
    FIG_PATH_TYPES = 0x21C,       /* move path: entries of 16 bytes, +0 = u16 type */
    FIG_PATH_STRIDE = 0x10,
    CHILDHOST_CLEAR_A = 0x5D94,   /* cleared before the player set objects spawn */
    CHILDHOST_CLEAR_B = 0x6934,   /* cleared before the player set objects spawn */
    CARDH_COUNT = 0x10,           /* number of slots */
    CARDH_SLOT_CARD_ID = 0x14,    /* slot (8 bytes each, from CARDH_SLOTS): s16 card id */
    CARDH_SLOTS = 0x18,           /* slot table: +0 = u32 state (4 = set by ThunkB, 5 = invalid) */
    GRIDOBJ_FLAGS = 0x58,         /* flags word */
    GRIDOBJ_FLAG_INIT = 0x10,     /* flag set by the grid init */
    MOTIONCLIP_VALID = 0x28,      /* non-zero when the motion clip is usable */
    STK_TMP = 8,                  /* stack scratch (u16 / double high word) */
    STK_TMP_LO = 0xC              /* stack scratch (double low word) */
};
/* Vtables and tables (lis/addi literals). */
#define VTABLE_TItemType03 G_VTABLE_TITEM_TYPE03        /* TItemType03 vtable */
#define VTABLE_TItemType0C G_ITEMTYPE0C_VTABLE        /* TItemType0C vtable */
#define VTABLE_TItemType1B G_VTABLE_TITEM_TYPE1_B        /* TItemType1B vtable */
#define VTABLE_TItemType0D G_ITEMTYPE0D_VTABLE        /* TItemType0D vtable */
#define VTABLE_TItemType06 G_VTABLE_TITEM_TYPE06        /* TItemType06 vtable */
#define VTABLE_TItemTwinRecoilA G_VTABLE_TITEM_TWIN_RECOIL_A   /* TItemTwinRecoilA vtable */
#define VTABLE_TItemDeployWeaponB G_VTABLE_TITEM_DEPLOY_WEAPON_B /* TItemDeployWeaponB vtable */
#define VTABLE_TItemType0A G_VTABLE_TITEM_TYPE0_A        /* TItemType0A vtable */
#define VTABLE_StageComp_Root G_VTABLE_STAGE_COMP_ROOT     /* StageComp root vtable */
#define MODEL_NAME_ICE_EFF G_MODEL_NAME_ICE_EFF        /* the ice effect model name string */
#define TOBJECT_NAME_FOG G_TOBJECT_NAME_FOG          /* name passed to the TObject ctor by the fog controller */
#define NJ_DRAW_MODE_SET 0x8038AF88u          /* sets the draw mode (arg = mode) */
#define PLAYER_MODE_BLOCK_1 G_PLAYER_MODE_BLOCK_1       /* data block for interactive mode 1 */
#define PLAYER_MODE_BLOCK_0 G_PLAYER_MODE_BLOCK_0       /* data block for interactive mode 0 */
#define PLYMOTION_TABLES G_PLYMOTION_TABLES          /* u32 table of pointers, indexed by mode */

/** 80030420 PSO3_SysInit_IceEffModel_Init (21 instructions). Allocates 0x444 bytes, loads the model by name into it and stores the result in the global at -0x5CE0(r13). */
void port_SysInit_IceEffModel_Init(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 obj = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x444);
    if (obj) {
        obj = guest_call(ctx, PSO3_TBinModel_LoadByName_8001C990, obj, 5, MODEL_NAME_ICE_EFF /* lis -0x7fbd; addi 0x5d2c */, 0, 0, 0, 0);
    }
    g_w32(ctx, G_ICE_EFF_MODEL, obj);
    port_frame_leave(ctx, 0x10);
}

/** 80033054 PSO3_TEffStarLight2D_Dtor (22 instructions). Sets the vtable, runs the base destructor and frees the object when the delete flag is positive. */
void port_TEffStarLight2D_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TEffStarLight2D); /* lis -0x7fbd; addi 0x61c0 */
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800332E8 PSO3_TEffStarLightChild_Dtor (22 instructions). Sets the vtable, runs the base dtor, frees when the delete flag (s16 > 0) is set; returns self. */
void port_TEffStarLightChild_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TEffStarLightChild);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8003B8E0 PSO3_TObjEnemyBase_ResetPrevPositions (19 instructions). Copies pos(+0x38) -> +0x29C -> +0x290 -> +0x44 via Vec3_Copy chain. */
void port_TObjEnemyBase_ResetPrevPositions(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    u32 r = guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + ENEMY_POS_SAVE_A, self + ENEMY_POS);
    r = guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + ENEMY_POS_SAVE_B, r);
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + ENEMY_PREV_POS, r);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8004E0D4 PSO3_TFogCtrl_EOR_Ctor (19 instructions). Base TObject ctor, sets vtable (+0x18) and a small-data word at +0. */
void port_TFogCtrl_EOR_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, TOBJECT_NAME_FOG /* lis -0x7fb5; addi -0x5d38 */);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TFogCtrl_EOR);
    g_w32(ctx, self, g_u32(ctx, G_VTBL_PTR_TFOGCTRL_EOR));
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8005C4E8 PSO3_TItem_HasModelAndNotPending (19 instructions). Returns 1 when flag 0x40 is clear and the model pointer at +0xF4 is set. */
void port_TItem_HasModelAndNotPending(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (guest_call(ctx, PSO3_TItem_TestFlag40_8005C534, self) == 0 && g_u32(ctx, self + ITEM_MODEL) != 0) ctx->gpr[3] = 1;
    else ctx->gpr[3] = 0;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8005C8AC PSO3_TItem_EndConstMaterial (22 instructions). If bit 1 of the flags word is set, copies an RGBA colour, latches a small-data word and clears the bit. */
void port_TItem_EndConstMaterial(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    if (guest_call(ctx, PSO3_Bits32_Test_8001968C, G_GAME_ITEM_BITS, 1) != 0) {
        guest_call(ctx, PSO3_TParticleCtrl_CopyRgba_80035654, G_NJ_ENV_VALUE /* lis -0x7fac; addi -0x2c90 */, G_GAME_RSTATE_BASE /* lis -0x7fb6; addi 0x660 */);
        ctx->gpr[0] = g_u32(ctx, G_GAME_SAVED_RENDER_MODE);
        g_w32(ctx, G_NJ_RENDER_MODE, ctx->gpr[0]);
        guest_call(ctx, PSO3_Flags_AndNot_8001967C, G_GAME_ITEM_BITS, 1);
    }
    port_frame_leave(ctx, 0x10);
}

/** 800611D0 PSO3_TItemDisconnectCtrl_GetModeFlags (20 instructions). Bit 0 = variant kind is 1, bit 1 = current area is 1. */
void port_TItemDisconnectCtrl_GetModeFlags(CPUState* ctx) {
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 flags;
    ctx->gpr[30] = 0;
    flags = guest_call(ctx, PSO3_Mode_GetVariantKind) == 1 ? 1u : 0u;
    ctx->gpr[31] = flags;
    flags = guest_call(ctx, PSO3_Area_GetCurrent) == 1 ? (flags | 2u) : (flags & ~2u);
    ctx->gpr[3] = flags;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800612BC PSO3_TItemDisconnectCtrl_OffsetIndexForMode (22 instructions). Returns self + mode*10 plus a variant/area offset. */
void port_TItemDisconnectCtrl_OffsetIndexForMode(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    u32 value = self + (u32)((s32)g_u32(ctx, G_NPC_DIFFICULTY) * 10);
    ctx->gpr[31] = value;
    if ((s32)guest_call(ctx, PSO3_Mode_GetVariantKind) == 1) {
        value += 0x50;
    } else if ((s32)guest_call(ctx, PSO3_Area_GetCurrent) == 1) {
        value += 0x28;
    }
    ctx->gpr[31] = value;
    ctx->gpr[3] = value;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80072FE8 PSO3_TItemProShield_Dtor (22 instructions). If self: set vtable, call base dtor, free when flags > 0; returns self. */
void port_TItemProShield_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TItemProShield);
        guest_call(ctx, PSO3_TItemEquipBase_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap58B0_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80076CD0 PSO3_TItemShootModel_IsValid (20 instructions). Valid when the item at +0x54 is kind 2 and the object chain is alive. */
void port_TItemShootModel_IsValid(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (guest_call(ctx, PSO3_TItem_GetIfKind2, g_u32(ctx, self + SHOOTMODEL_ITEM)) == 0) ctx->gpr[3] = 0;
    else ctx->gpr[3] = guest_call(ctx, PSO3_TObject_IsAliveChain_8013453C, self) != 0 ? 1 : 0;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80077E84 PSO3_ItemPMT_Load (21 instructions). Allocates an 8-byte holder, loads the PMT file into it and stores the file and its 4M object. */
void port_ItemPMT_Load(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 obj = guest_call(ctx, PSO3_SysAlloc_8002C654, 8);
    if (obj) obj = guest_call(ctx, PSO3_RelPrsFile_Load, obj, g_u32(ctx, G_STRPTR_ITEMPMT_PRS), 0x00010000u);
    ctx->gpr[0] = obj;
    g_w32(ctx, G_ITEMPMT_FILE_OBJ, obj);
    if (obj) {
        const u32 r = guest_call(ctx, PSO3_Object_Get4M, obj);
        g_w32(ctx, G_GAME_ITEM_PMT, r);
    }
    port_frame_leave(ctx, 0x10);
}

/** 8007A424 PSO3_TItem_OwnerHasKind2 (19 instructions). Returns 1 when the owner at +0xF0 is set and the equip state is 2, else 0. */
void port_TItem_OwnerHasKind2(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 result = 0;
    ctx->gpr[31] = 0;
    if (g_u32(ctx, self + ITEM_OWNER) != 0) {
        if ((s8)guest_call(ctx, PSO3_TItem_GetEquipState_8005BC60, self) == 2) result = 1;
    }
    ctx->gpr[3] = result & 0xFF;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8007BD88 PSO3_TItemEquipSub_New (19 instructions). Allocates 0x200 bytes and constructs a TItemEquipSub with the given parameter; returns it (or 0). */
void port_TItemEquipSub_New(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = arg;
    u32 obj = guest_call(ctx, PSO3_Heap58B0_Alloc, 0x200);
    if (obj) obj = guest_call(ctx, PSO3_TItemEquipSub_Ctor, obj, g_u32(ctx, G_WEIGHT_OWNER_PTR), arg);
    ctx->gpr[0] = obj;
    ctx->gpr[3] = obj;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8007CF90 PSO3_TItemType03_Dtor (22 instructions). Sets the vtable, runs the base destructor and frees the object when the delete flag is positive. */
void port_TItemType03_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TItemType03); /* lis -0x7fbc; addi 0x6f8 */
        guest_call(ctx, PSO3_TItemEquipSub_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap58B0_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8007D88C PSO3_TItemType0C_Dtor (22 instructions). Sets the vtable, runs the equip-sub dtor, frees when the delete flag (s16 > 0) is set; returns self. */
void port_TItemType0C_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TItemType0C /* lis -0x7fbc; addi 0xbf8 */);
        guest_call(ctx, PSO3_TItemEquipSub_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap58B0_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8007DBF4 PSO3_TItemType1B_Dtor (22 instructions). Sets the vtable, runs the base destructor and frees the object when the delete flag is positive. */
void port_TItemType1B_Dtor(CPUState* ctx) {
    const u32 obj = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = obj;
    ctx->gpr[31] = flag;
    if (obj) {
        g_w32(ctx, obj + OBJ_VTABLE, VTABLE_TItemType1B /* lis -0x7fbc; addi 0xdf8 */);
        guest_call(ctx, PSO3_TItemEquipSub_Dtor, obj, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap58B0_Free, obj);
    }
    ctx->gpr[3] = obj;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8007E584 PSO3_TItemType0D_Dtor (22 instructions). Sets the vtable, runs the base dtor, frees when the delete flag is positive. */
void port_TItemType0D_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TItemType0D /* lis -0x7fbc; addi 0x13f8 */);
        guest_call(ctx, PSO3_TItemEquipSub_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap58B0_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800816EC PSO3_TItemType06_Dtor (22 instructions). If self: set vtable, call base dtor, free when flags > 0; returns self. */
void port_TItemType06_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TItemType06 /* lis -0x7fbc; addi 0x24b8 */);
        guest_call(ctx, PSO3_TItemEquipSub_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap58B0_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80081F74 PSO3_TItemTwinRecoilA_Dtor (22 instructions). Sets the vtable, runs the base destructor and frees the object when the delete flag is positive. */
void port_TItemTwinRecoilA_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TItemTwinRecoilA); /* lis -0x7fbc; addi 0x2ab0 */
        guest_call(ctx, PSO3_TItemEquipSub_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap58B0_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80088BA4 PSO3_TItemFiveShotSpreadB_Tick53_Close (21 instructions). Decays the counter at +0x228 and steps the float at +0x22C. */
void port_TItemFiveShotSpreadB_Tick53_Close(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    if ((s32)g_u32(ctx, self + FIVESHOT_COUNTER) > 0) {
        guest_call(ctx, PSO3_Int_AddClamp, self + FIVESHOT_COUNTER, (u32)-0x2000, 0);
    }
    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - 0x6FC4 /* f32 0.6: step target */));
    set_fpr(ctx, 2, g_f32(ctx, GUEST_R2 - 0x6FD0 /* f32 0.0: step size */));
    guest_call(ctx, PSO3_Math_StepTowardClamp, self + FIVESHOT_STEP);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80089418 PSO3_TItemDeployWeaponB_Dtor (22 instructions). Sets the vtable, runs the equip-sub dtor, frees when the delete flag (s16 > 0) is set; returns self. */
void port_TItemDeployWeaponB_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TItemDeployWeaponB /* lis -0x7fbc; addi 0x5660 */);
        guest_call(ctx, PSO3_TItemEquipSub_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap58B0_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8008ADB8 PSO3_TItemType0A_Dtor (22 instructions). Sets the vtable, runs the base destructor and frees the object when the delete flag is positive. */
void port_TItemType0A_Dtor(CPUState* ctx) {
    const u32 obj = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = obj;
    ctx->gpr[31] = flag;
    if (obj) {
        g_w32(ctx, obj + OBJ_VTABLE, VTABLE_TItemType0A /* lis -0x7fbc; addi 0x6260 */);
        guest_call(ctx, PSO3_TItemEquipSub_Dtor, obj, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap58B0_Free, obj);
    }
    ctx->gpr[3] = obj;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800D40A4 PSO3_TItem_TestFlagsDC_Thunk (22 instructions). Returns 1 when both flag tests (4 and 8) pass. */
void port_TItem_TestFlagsDC_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    u32 result = 0;
    ctx->gpr[31] = result;
    if (guest_call(ctx, PSO3_TItem_TestFlagsDC, self, 4) != 0) {
        if (guest_call(ctx, PSO3_TItem_TestFlagsDC, self, 8) != 0) {
            result = 1;
            ctx->gpr[31] = result;
        }
    }
    ctx->gpr[3] = result & 0xFF;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800FEFC0 PSO3_TQuestBgmCtrl_Ctor (22 instructions). TObject ctor, sets vtable, clears three small-data words and stores self in a fourth. */
void port_TQuestBgmCtrl_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, arg4);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TQuestBgmCtrl);
    g_w32(ctx, self, g_u32(ctx, G_PTR_CLASSNAME_TQUESTBGMCTRL));
    g_w32(ctx, G_SD_BGM_STARTED, 0);
    g_w32(ctx, G_SD_BGM_FORCE, 0);
    g_w32(ctx, G_SD_BGM_DECK, 0);
    g_w32(ctx, G_SD_BGM_CTRL_INSTANCE, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8010A280 PSO3_QuestReader_ReadU16 (19 instructions). Copies 2 bytes from the quest stream, advances the cursor, byte-swaps, returns the u16. */
void port_QuestReader_ReadU16(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 base = g_u32(ctx, G_TEXT_MARKUP_BASE_8057CA10);
    const u32 pos = g_u32(ctx, G_QOPC_SCRIPT_POS);
    guest_call(ctx, SDK_memmove, sp + STK_TMP, base + pos, 2);
    const u32 pos2 = g_u32(ctx, G_QOPC_SCRIPT_POS);
    g_w32(ctx, G_QOPC_SCRIPT_POS, pos2 + 2);
    guest_call(ctx, PSO3_ByteSwap16InPlace, sp + STK_TMP);
    ctx->gpr[3] = g_u16(ctx, sp + STK_TMP);
    port_frame_leave(ctx, 0x10);
}

/** 8010D0F8 PSO3_TQuestThread_Dtor (22 instructions). Sets the vtable, runs the base destructor and frees the object when the delete flag is positive. */
void port_TQuestThread_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TQuestThread); /* lis -0x7fbb; addi 0x4ffc */
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8011FD18 PSO3_SysInit_AreaRingBuffer_Init (19 instructions). Resets area; if pending index != -1, RingBuffer_Init(buf, index, AreaState_Get0()) and sets index to -1. */
void port_SysInit_AreaRingBuffer_Init(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Area_ResetToDefault);
    u32 idx = g_u32(ctx, G_AREA_RINGBUFFER_PENDING_INDEX);
    ctx->gpr[3] = idx;
    if ((s32)idx != -1) {
        const u32 state = guest_call(ctx, PSO3_AreaState_Get0);
        idx = g_u32(ctx, G_AREA_RINGBUFFER_PENDING_INDEX);
        guest_call(ctx, PSO3_RingBuffer_Init, G_AREA_REF /* lis -0x7fb5; addi -0x60e0 */, idx, state);
        g_w32(ctx, G_AREA_RINGBUFFER_PENDING_INDEX, 0xFFFFFFFFu);
    }
    port_frame_leave(ctx, 0x10);
}

/** 80120440 PSO3_Scene_GetCurrentSceneObjZeroed (20 instructions). Zeroes 0x3C bytes at self, then writes 0xFFFF (+0), the current scene object (+2) and 0xFFFF (+4) as halfwords. */
void port_Scene_GetCurrentSceneObjZeroed(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, SDK_memset, self, 0, 0x3C);
    g_w16(ctx, self, 0xFFFF);
    const u32 scene = guest_call(ctx, PSO3_Scene_GetCurrentSceneObj);
    g_w16(ctx, self + 2, scene & 0xFFFF);
    g_w16(ctx, self + 4, 0xFFFF);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801236FC PSO3_SysInit_SetDataLoad_Term (21 instructions). Clears five small-data words; if global string starts with r2-0x65F8 (16 chars) sets current dir to r2-0x65F4. */
void port_SysInit_SetDataLoad_Term(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    g_w32(ctx, G_SETDAT_SET_COUNTER, 0);
    g_w32(ctx, G_SD_SET_SLOT_COUNTER, 0);
    g_w32(ctx, G_SETDAT_OBJ_COUNTER, 0);
    g_w32(ctx, G_SD_SET_ID_COUNTER, 0);
    g_w32(ctx, G_SETDAT_FILE_BUF_CAP, 0);
    const u32 str = guest_call(ctx, PSO3_Global_GetAddr4678d8);
    const u32 cmp = guest_call(ctx, SDK_strncmp, str, GUEST_R2 - 0x65F8u, 0x10);
    if ((s32)cmp == 0) guest_call(ctx, PSO3_File_SetCurrentDir, GUEST_R2 - 0x65F4u);
    port_frame_leave(ctx, 0x10);
}

/** 801DB008 PSO3_SubCmd_ValidateFieldObjTargetVec3Alt2 (19 instructions). Target valid and its vec3 at +8 has no bad component. */
void port_SubCmd_ValidateFieldObjTargetVec3Alt2(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (guest_call(ctx, PSO3_SubCmd_ValidateFieldObjTarget, self) == 0) ctx->gpr[3] = 0;
    else ctx->gpr[3] = guest_call(ctx, PSO3_Vec3_AnyComponentBad, self + 8) == 0 ? 1 : 0;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801DEC78 PSO3_StageComp_Root_Ctor (21 instructions). Stores vtable (+0xC) and parent (+0), registers self in the parent's array, clears +4/+8; returns self. */
void port_StageComp_Root_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], parent = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    g_w32(ctx, self + STAGEROOT_VTABLE, VTABLE_StageComp_Root /* lis -0x7fb9; addi -0x2df0 */);
    g_w32(ctx, self, parent);
    guest_call(ctx, PSO3_Array20_AddUnique, g_u32(ctx, self), self);
    g_w32(ctx, self + 4, 0);
    g_w32(ctx, self + 8, 0);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801F42D4 PSO3_StageComp_SkyScene_Render (21 instructions). Renders the first child under a render-state toggle when bit 0 of the global is set, then renders the second child. */
void port_StageComp_SkyScene_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 state = g_u32(ctx, G_NJ_DRAW_MODE);
    ctx->gpr[30] = self;
    ctx->gpr[31] = state;
    if (state & 1) {
        guest_call(ctx, NJ_DRAW_MODE_SET, 3);
        guest_call(ctx, PSO3_TObject_RenderChildren_80134750, g_u32(ctx, self + SKY_FIRST_CHILD));
        guest_call(ctx, NJ_DRAW_MODE_SET, state);
    }
    guest_call(ctx, PSO3_TObject_RenderChildren_80134750, g_u32(ctx, self + SKY_SECOND_CHILD));
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8020BBA8 PSO3_TCFigureCreatureBase_EndOverlayDraw (19 instructions). Ends the overlay draw; when the float at +0x46C differs from the pool constant, stores it truncated as a halfword at +0x210. */
void port_TCFigureCreatureBase_EndOverlayDraw(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_CardFigure_EndOverlayDraw_802110C4, self);
    const double f0 = g_f32(ctx, GUEST_R2 - 0x43F4 /* f32 500.0: compared against the overlay float */);
    const double f1 = g_f32(ctx, self + FIG_OVERLAY_ALPHA_F);
    set_fpr(ctx, 0, f0);
    set_fpr(ctx, 1, f1);
    if (!(f0 == f1)) {
        u64 bits = 0;
        if (!ppc_fctiw(ctx, f1, true, &bits)) port_branch("EndOverlayDraw: float conversion refused");
        { union { u64 u; double d; } x = { bits }; ctx->fpr[0] = x.d; }
        g_w32(ctx, sp + STK_TMP, (u32)(bits >> 32));
        g_w32(ctx, sp + STK_TMP_LO, (u32)bits);
        g_w16(ctx, self + FIG_OVERLAY_ALPHA_H, g_u32(ctx, sp + STK_TMP_LO) & 0xFFFF);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 802103A4 PSO3_TCFigureCreatureBase_MovePath_CountWalkSteps (20 instructions). Counts leading path entries (16-byte stride) whose type is 1 or 2; returns the count of leading steps, or the total when all match. */
void port_TCFigureCreatureBase_MovePath_CountWalkSteps(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 count = g_u32(ctx, self + FIG_PATH_COUNT);
    u32 steps = 0, off = 0;
    ctx->gpr[5] = count;
    if ((s32)count > 0) {
        for (u32 i = 0; i < count; i++) {
            const u32 type = g_u32(ctx, self + off + FIG_PATH_TYPES) & 0xFFFFu;
            if (type != 1 && type != 2) { ctx->gpr[6] = steps; ctx->gpr[4] = off; ctx->gpr[3] = steps; return; }
            steps++;
            off += FIG_PATH_STRIDE;
        }
        ctx->gpr[4] = off;
    } else {
        ctx->gpr[4] = 0;
    }
    ctx->gpr[6] = steps;
    ctx->gpr[3] = count;
}

/** 80212878 PSO3_TCFigureMotion_Dtor (22 instructions). Sets the vtable, runs the TObjMotion dtor, frees when the delete flag (s16 > 0) is set; returns self. */
void port_TCFigureMotion_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TCFigureMotion);
        guest_call(ctx, PSO3_TObjMotion_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80216794 PSO3_StageComp_ChildHost_IsStageInteractive (22 instructions). True when neither all players are idle nor settings changed (queried through the object's first word). */
void port_StageComp_ChildHost_IsStageInteractive(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 result = 0;
    ctx->gpr[30] = self;
    ctx->gpr[31] = 0;
    guest_call(ctx, PSO3_Obj_GetWord0_801DEA04, self);
    if (guest_call(ctx, PSO3_TCMapFolder_AreAllPlayersIdleViaThunk_801DF48C) == 0) {
        guest_call(ctx, PSO3_Obj_GetWord0_801DEA04, self);
        if (guest_call(ctx, PSO3_TCMapFolder_HasSettingsChanged) == 0) result = 1;
    }
    ctx->gpr[31] = result;
    ctx->gpr[3] = result & 0xFFu;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8021CEB0 PSO3_StageComp_ChildHost_SpawnPlayerSetObjects_Thunk (20 instructions). Clears two fields, then spawns player set objects for indices 0..4. */
void port_StageComp_ChildHost_SpawnPlayerSetObjects_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = 0;
    g_w32(ctx, self + CHILDHOST_CLEAR_A, 0);
    g_w32(ctx, self + CHILDHOST_CLEAR_B, 0);
    u32 i = 0;
    do {
        ctx->gpr[31] = i;
        guest_call(ctx, PSO3_StageComp_ChildHost_SpawnPlayerSetObjects, self, i);
        i++;
        ctx->gpr[31] = i;
    } while ((s32)i <= 4);
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80235B0C PSO3_CardHandle_GetSlotIndex_Thunk3 (19 instructions). Returns 1 when the slot index is within [0, count at +0x10), else 0. */
void port_CardHandle_GetSlotIndex_Thunk3(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const s32 index = (s32)guest_call(ctx, PSO3_CardHandle_GetSlotIndex, self);
    u32 ok = 0;
    if (index >= 0) {
        ctx->gpr[0] = g_u32(ctx, self + CARDH_COUNT);
        if (index < (s32)ctx->gpr[0]) ok = 1;
    }
    ctx->gpr[3] = ok;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80235D00 PSO3_CardHandle_GetSlotIndex_ThunkB (20 instructions). If slot index in [0,0x1F): store 4 at self + idx*8 + 0x18. */
void port_CardHandle_GetSlotIndex_ThunkB(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const s32 idx = (s32)guest_call(ctx, PSO3_CardHandle_GetSlotIndex, self);
    if (idx >= 0 && idx < 0x1F) {
        const u32 slot = self + ((u32)idx << 3);
        g_w32(ctx, slot + CARDH_SLOTS, 4);
        ctx->gpr[3] = slot;
    } else {
        ctx->gpr[3] = (u32)idx;
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80235D50 PSO3_CardHandle_GetSlotIndex_ThunkA (20 instructions). Returns the word at +0x18 + index*8 for slot index 0..0x1E, else 5. */
void port_CardHandle_GetSlotIndex_ThunkA(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    s32 index;
    ctx->gpr[31] = self;
    index = (s32)guest_call(ctx, PSO3_CardHandle_GetSlotIndex, self);
    if (index < 0 || index >= 0x1F) ctx->gpr[3] = 5;
    else {
        ctx->gpr[0] = (u32)index << 3;
        ctx->gpr[3] = g_u32(ctx, self + ctx->gpr[0] + CARDH_SLOTS);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80235DA0 PSO3_Player_GetCardIdByHandle (22 instructions). Maps a handle to its slot and returns the s16 card id, or -1. */
void port_Player_GetCardIdByHandle(CPUState* ctx) {
    const u32 self = ctx->gpr[3], handle = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    if ((s16)handle < 0) {
        ctx->gpr[3] = 0xFFFFFFFFu;
    } else {
        const u32 slot = guest_call(ctx, PSO3_CardHandle_GetSlotIndex, self, handle);
        if ((s32)slot >= 0x1F) {
            ctx->gpr[3] = 0xFFFFFFFFu;
        } else {
            ctx->gpr[3] = (u32)(s32)g_s16(ctx, self + (slot << 3) + CARDH_SLOT_CARD_ID);
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80238DA8 PSO3_TCardObject_Dtor (22 instructions). If self: set vtable, TObject dtor, free when flags > 0; returns self. */
void port_TCardObject_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TCardObject);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8024E498 PSO3_TCardSpecial_Dtor (22 instructions). Sets the vtable, runs the base destructor and frees the object when the delete flag is positive. */
void port_TCardSpecial_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TCardSpecial); /* lis -0x7fb8; addi -0x4cbc */
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80268D2C PSO3_TCFrameItem_CreateAtPosFromSysAlloc (20 instructions). Allocates 0xF4 bytes and, if that worked, constructs a TCFrameItem in it from (arg3, arg4); returns the object or 0. */
void port_TCFrameItem_CreateAtPosFromSysAlloc(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3], a4 = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = a3;
    ctx->gpr[31] = a4;
    u32 obj = guest_call(ctx, PSO3_SysAlloc_8002C654, 0xF4);
    if (obj) obj = guest_call(ctx, PSO3_TCFrameItem_CreateAtPos, obj, a3, a4);
    ctx->gpr[3] = obj;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80293850 PSO3_Object_InitGridField (20 instructions). Sets bit 0x10 of the flags at +0x58, sets the int pair from a constant float, then recomputes derived grid indices (0x40, 3). */
void port_Object_InitGridField(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - 0x3B20 /* f32 0.0 */));
    ctx->fpr[2] = ctx->fpr[1];
    ctx->gpr[31] = self;
    ctx->gpr[0] = g_u32(ctx, self + GRIDOBJ_FLAGS) | GRIDOBJ_FLAG_INIT;
    g_w32(ctx, self + GRIDOBJ_FLAGS, ctx->gpr[0]);
    guest_call(ctx, PSO3_Object_SetIntPairFromFloats, self);
    guest_call(ctx, PSO3_Grid_ComputeDerivedIndices, self, 0x40, 3);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802CF5C4 PSO3_Motion_IsFrameInClip_Thunk (19 instructions). Returns 1 when the global motion object is valid and IsFrameInClip succeeds. */
void port_Motion_IsFrameInClip_Thunk(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 motion = g_u32(ctx, G_GAME_MOTION_CLIP);
    ctx->gpr[4] = motion;
    if (motion != 0 && g_u32(ctx, motion + MOTIONCLIP_VALID) != 0) {
        ctx->gpr[0] = 0;
        if ((s32)guest_call(ctx, PSO3_Motion_IsFrameInClip_802CF610, arg3, motion) != 0) ctx->gpr[3] = 1;
        else ctx->gpr[3] = 0;
    } else {
        ctx->gpr[3] = 0;
    }
    port_frame_leave(ctx, 0x10);
}

/** 802D3138 PSO3_Story_HasProgressCard (20 instructions). Tests the story-progress global flag for card index 0..24. */
void port_Story_HasProgressCard(CPUState* ctx) {
    const s32 index = (s32)ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    if (index < 0 || index >= 0x19) {
        ctx->gpr[3] = 0;
    } else {
        u32 base = 0x1F61;
        if (g_u32(ctx, G_STORY_SIDE_WORD) == 0) base = 0x1F48;
        ctx->gpr[4] = base;
        guest_call(ctx, PSO3_GlobalFlag_TestBool, base + (u32)index);
    }
    port_frame_leave(ctx, 0x10);
}

/** 802ED2F0 PSO3_TPlayerMotionCtrlB_GetModeDataBlock (21 instructions). Returns a data block pointer by interactive mode (0 or 1), else 0. */
void port_TPlayerMotionCtrlB_GetModeDataBlock(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const s32 mode = (s32)guest_call(ctx, PSO3_TPlayerMotionCtrlB_IsModeInteractive);
    if (mode == 1) ctx->gpr[3] = PLAYER_MODE_BLOCK_1; /* lis -0x7fb1; addi 0x6538 */
    else if (mode == 0) ctx->gpr[3] = PLAYER_MODE_BLOCK_0; /* lis -0x7fb1; addi 0x6508 */
    else ctx->gpr[3] = 0;
    port_frame_leave(ctx, 0x10);
}

/** 802ED3DC PSO3_TPlayerMotionCtrlB_GetMotionTableForMode (21 instructions). Returns *table[mode] when the class group is valid, else 0. */
void port_TPlayerMotionCtrlB_GetMotionTableForMode(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 mode = guest_call(ctx, PSO3_TPlayerMotionCtrlB_IsModeInteractive, self, arg4);
    ctx->gpr[31] = mode;
    if (guest_call(ctx, PSO3_PlyMotion_IsClassGroupValid, mode)) {
        const u32 entry = g_u32(ctx, PLYMOTION_TABLES /* lis -0x7fb8; addi 0x5d88 */ + (mode << 2));
        ctx->gpr[3] = g_u32(ctx, entry);
    } else {
        ctx->gpr[3] = 0;
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}
