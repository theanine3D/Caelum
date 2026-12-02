/* Batch82 readable ports: 2026-11-10 recordings audit (Modkit-useful) (pso_ep3_ports_batch82.md). */
#include "port.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* Field offsets used by the functions below (guest object layouts). */
enum {
    OBJ_VTABLE = 0x18,            /* every TObject-derived object: -> its vtable */
    CARDSET_PRIMARY = 0x1C,       /* card-set holder: -> the primary card object */
    CARDSET_SLOTS = 0x20,         /* card-set holder: 8 pointers (stride 4) to the slot card objects */
    CARDSET_SLOT_COUNT = 8,
    CARDSPECIAL_PARENT = 0x1C,    /* TCardSpecial: -> the parent (card server) */
    CARDSPECIAL_PARENT_CACHE = 0x20, /* TCardSpecial: value cached from parent+0xDDC */
    CARDSPECIAL_PARENT_VALUE = 0xDDC, /* parent: the value TCardSpecial caches */
    FIGURE_OWNER = 0x14,          /* TCFigure: -> the owning player object */
    FIGURE_TEXLIST = 0xFC,        /* TCFigure: the texture list */
    FIGURE_OWNER_SLOT = 0x538,    /* TCFigure: seat slot of the owner player */
    FIGURE_Y_OFFSET = 0x53C,      /* TCFigure: f32 Y translation of the model */
    FIGURE_SCALE_INDEX = 0x540,   /* TCFigure: index into the 12-byte scale-vector table */
    FIGURE_SCALE_STRIDE = 0xC,
    DECK_ID_TABLE = 0x12B4,       /* current game data: u32[0x30] deck ids */
    DECK_ID_COUNT = 0x30,
    RULEMENU_ENTRY_STRIDE = 0x8C, /* TCCRuleSelectMenu entry record size */
    RULEMENU_ENTRY_FLAG = 0x66,   /* s8 flag in the entry */
    RULEMENU_ENTRY_VALUE = 0x58,  /* u32 value in the entry */
    TIMELIST_NODE_NEXT = 0xC,     /* list node: -> next node */
    ITEMLIST_FIRST = 0x14,        /* list head: -> first node */
    MOTION_TABLE_DC = 0x434,      /* table the TMenuCharModel motion DC setter reads */
    MOTION_CUR_B8 = 0xB8,         /* TObjMotion: s16 current motion id */
    ITEM_SHOOT_CHILD = 0x50,      /* TItemShoot: -> child UI object */
    ITEM_WEAPON_OWNER = 0xF0,     /* TItemWeaponBase: -> owner */
    ITEM_NODE_S16 = 0x1D4,        /* TItemEquipSub: half-word set to -1 */
    ITEM_CB_1F4 = 0x1F4,          /* TItemEquipSub: function pointer */
    EQUIP_DRAW_PARAM = 0x200,     /* TItemEquip: per-type draw parameter (here a float scale) */
    EQUIP_DRAW_PARAM_204 = 0x204, /* TItemEquip: second draw parameter word */
    HOST_BATTLE_PHASE = 0x5D94,   /* card-battle host: nonzero when a player is in a battle phase */
    SCENARIO_DAT_DESC = 0x84,     /* scenario: map-DAT descriptor (a list here) */
    FIG_NODE_A = 0x34,            /* figure: model node */
    BCAM_VEC_B8 = 0xB8,           /* TBattleCamera: vec3 (3 x f32) */
    SHOP_FIELD_8C = 0x8C,         /* TWindowShop: cleared word */
    WARP_FIELD_AC = 0xAC, WARP_FIELD_C4 = 0xC4, WARP_COUNTER_BC = 0xBC,
    MOJI_MODEL_ENTRY = 0x34, MOJI_MODEL_AUX = 0x24,
    CHARA_LAYOUT = 0x20, CHARA_TABLE_INDEX = 0x24,
    FRAMEITEM_VTABLE2 = 0x88,
    COLBASE_PLAYER_POS = 0x38  /* object position vector (x,y,z) */
};
/* Constant-pool floats (r2-relative), values read with tools/port_peek.py. */
#define CP_F32_1_0 (GUEST_R2 - 0x6F2C)      /* f32 1.0 */
#define CP_F32_23_0 (GUEST_R2 - 0x6B8C)     /* f32 23.0 */
#define CP_F32_0_A (GUEST_R2 - 0x6B88)      /* f32 0.0 */
#define CP_F32_400_0 (GUEST_R2 - 0x5AB0)    /* f32 400.0: shop window priority */
#define CP_F32_0_75 (GUEST_R2 - 0x5AAC)     /* f32 0.75: shop window scale */
#define CP_F32_0_B (GUEST_R2 - 0x4920)      /* f32 0.0: minimum for the +0x10 float */
#define CP_F32_0_C (GUEST_R2 - 0x474C)      /* f32 0.0: Boma model X/Z translate */
#define CP_F32_0_D (GUEST_R2 - 0x442C)      /* f32 0.0: Wolf model X/Z translate */
#define CP_F32_0_E (GUEST_R2 - 0x3D18)      /* f32 0.0: AiObjVec float init */
/* Fixed guest addresses spelled out by the ported code. */
#define ADDR_VOICE_IDS G_ADDR_VOICE_IDS          /* voice emitter table: u16 per emitter */
#define ADDR_VOICE_POS G_ADDR_VOICE_POS          /* voice emitter table: vec3 (12 bytes) per emitter */
#define ADDR_VOICE_F32 G_ADDR_VOICE_F32          /* voice emitter table: f32 per emitter */
#define ADDR_BOMA_SCALES G_BOMA_SCALES        /* Boma figure scale vectors */
#define ADDR_WOLF_SCALES G_ADDR_WOLF_SCALES        /* Wolf figure scale vectors */
#define ADDR_BONE_POINT G_ADDR_BONE_POINT         /* point transformed by CalcBonePoint */
#define ADDR_RULEMENU_ENTRIES G_RESULT_TABLE   /* TCCRuleSelectMenu entry array, 0x8C bytes each */

/** 80056850 PSO3_DbgMod_EnemySetEditorInit (25 instructions). Allocates the 0x2400-byte enemy-set editor table, clears it, and sets 0x80 halfwords (stride 0x48) to -1. */
void port_DbgMod_EnemySetEditorInit(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    g_w32(ctx, G_ENEMY_SET_EDITOR_BUF, 0);
    const u32 mem = guest_call(ctx, PSO3_OperatorNew_800A5494, 0x2400);
    g_w32(ctx, G_ENEMY_SET_EDITOR_BUF, mem);
    if (mem) {
        guest_call(ctx, SDK_memset, mem, 0, 0x2400);
        u32 off = 0;
        for (int i = 0; i < 0x80; i++) {
            g_w16(ctx, g_u32(ctx, G_ENEMY_SET_EDITOR_BUF) + off, 0xFFFF);
            off += 0x48;
        }
        ctx->gpr[3] = off;
    }
    port_frame_leave(ctx, 0x10);
}

/** 8006B6CC PSO3_Item_FindNodeById (26 instructions). Walks the list at (-0x5AC0(r13))+0x14 for a node whose id equals the argument; returns GetAt2c(node) or 0. */
void port_Item_FindNodeById(CPUState* ctx) {
    const u32 id = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = id;
    const u32 head = g_u32(ctx, G_ITEM_LIST_A);
    u32 result = 0;
    if (head) {
        u32 node = g_u32(ctx, head + ITEMLIST_FIRST);
        ctx->gpr[31] = node;
        while (node) {
            const u32 node_id = guest_call(ctx, PSO3_Object_Get1cE, node);
            if ((s32)id == (s32)node_id) {
                result = guest_call(ctx, PSO3_Object_GetAt2c, node);
                ctx->gpr[3] = result;
                goto done;
            }
            node = g_u32(ctx, node + TIMELIST_NODE_NEXT);
            ctx->gpr[31] = node;
        }
    }
    ctx->gpr[3] = 0;
done:
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80076DD4 PSO3_TItemShoot_Dtor (27 instructions). Destructor: sets vtable, marks child object for delete, base dtor, optional free. */
void port_TItemShoot_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TItemShoot);
        const u32 child = g_u32(ctx, self + ITEM_SHOOT_CHILD);
        if (child != 0) guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, child);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80077F5C PSO3_ItemKT_Afs_Open (23 instructions). Allocates two buffers and opens the ADX partition file. */
void port_ItemKT_Afs_Open(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 name = 0x803EA858u; /* lis -0x7fc1; addi -0x57a8 */
    g_w32(ctx, G_ITEMKT_ADX_HANDLE, guest_call(ctx, PSO3_OperatorNew_800A5494, 0x40C));
    const u32 buf = guest_call(ctx, PSO3_OperatorNew_800A5494, 0x1C);
    g_w32(ctx, G_ITEMKT_NAME_BUF, buf);
    guest_call(ctx, SDK_strncpy, buf, name, 0x1C);
    guest_call(ctx, PSO3_ADXF_OpenPartitionBlocking, 0xB8, name, g_u32(ctx, G_ITEMKT_ADX_HANDLE), 0);
    port_frame_leave(ctx, 0x10);
}

/** 8007B264 PSO3_TItemWeaponBase_ClearOwnerWeaponStats (26 instructions). Zeroes two halfword fields on the owner (+0xF0) and the first two bytes of its three table entries. */
void port_TItemWeaponBase_ClearOwnerWeaponStats(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    guest_call(ctx, PSO3_Object_SetHalf116, g_u32(ctx, self + ITEM_WEAPON_OWNER), 0);
    guest_call(ctx, PSO3_Object_SetHalf118, g_u32(ctx, self + ITEM_WEAPON_OWNER), 0);
    ctx->gpr[31] = 0;
    for (u32 i = 0; i != 3; i++) {
        ctx->gpr[30] = i;
        const u32 entry = guest_call(ctx, PSO3_Table_GetEntry110, g_u32(ctx, self + ITEM_WEAPON_OWNER), i);
        g_w8(ctx, entry, 0);
        g_w8(ctx, entry + 1, 0);
    }
    ctx->gpr[30] = 3;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80081824 PSO3_TItemType06_Ctor (25 instructions). Base ctor, sets vtables, sets half-word at 0x1D4 when type byte >= 5. */
void port_TItemType06_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg5;
    guest_call(ctx, PSO3_TItemEquipSub_Ctor, self, arg4, arg5);
    g_w32(ctx, self + OBJ_VTABLE, G_VTABLE_TITEM_TYPE06 /* lis -0x7fbc; addi 0x24b8 */);
    g_w32(ctx, self + ITEM_CB_1F4, PSO3_Particle_CreateViaThunkB /* lis -0x7ffa; addi 0x48b8 */);
    if (g_u8(ctx, arg5 + 2) >= 5) guest_call(ctx, PSO3_Object_SetHalf1d4, self, 0xFFFFFFFFu);
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8008AE10 PSO3_TItemType0A_Ctor (26 instructions). Base ctor, sets vtable and float/int fields, sets half-word at 0x1D4 when type byte >= 4. */
void port_TItemType0A_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg5;
    guest_call(ctx, PSO3_TItemEquipSub_Ctor, self, arg4, arg5);
    set_fpr(ctx, 0, g_f32(ctx, CP_F32_1_0));
    g_w32(ctx, self + OBJ_VTABLE, G_VTABLE_TITEM_TYPE0_A /* lis -0x7fbc; addi 0x6260 */);
    write_f32(ctx, self + EQUIP_DRAW_PARAM, ctx->fpr[0]);
    g_w32(ctx, self + EQUIP_DRAW_PARAM_204, 0);
    if (g_u8(ctx, arg5 + 2) >= 4) guest_call(ctx, PSO3_Object_SetHalf1d4, self, 0xFFFFFFFFu);
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8008EA9C PSO3_LightEntry_Load (23 instructions). Loads a light data file into a freshly allocated buffer. */
void port_LightEntry_Load(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 path = 0x803EADB8u; /* lis -0x7fc1; addi -0x5248 */
    g_w32(ctx, G_LIGHT_ENTRY_DATA, 0);
    const u32 size = guest_call(ctx, PSO3_File_GetSize_8004D4B4, path);
    g_w32(ctx, G_LIGHT_ENTRY_DATA_SIZE, size);
    if ((s32)size > 0) {
        const u32 buf = guest_call(ctx, PSO3_SysAlloc2_8002C6BC, size);
        g_w32(ctx, G_LIGHT_ENTRY_DATA, buf);
        if (buf != 0) {
            guest_call(ctx, PSO3_File_Read_8004D528, path, buf);
        }
    } else {
        ctx->gpr[3] = size;
    }
    port_frame_leave(ctx, 0x10);
}

/** 800B9E08 PSO3_TObjCityAreaWarp_Ctor (23 instructions). Runs the TObjAreaWarp ctor, then sets vtable, two floats and a counter. */
void port_TObjCityAreaWarp_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObjAreaWarp_Ctor, self);
    const double f1 = g_f32(ctx, CP_F32_23_0);
    const double f0 = g_f32(ctx, CP_F32_0_A);
    set_fpr(ctx, 1, f1);
    set_fpr(ctx, 0, f0);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjCityAreaWarp);
    g_w32(ctx, self, g_u32(ctx, G_PTR_CLASSNAME_TOBJCITYAREAWARP));
    write_f32(ctx, self + WARP_FIELD_AC, f1);
    write_f32(ctx, self + WARP_FIELD_C4, f0);
    g_w32(ctx, self + WARP_COUNTER_BC, 0xF);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800BF7E0 PSO3_TObjQuestColBase_IsLocalPlayerWithin (25 instructions). True when the local player's squared distance is below f1. */
void port_TObjQuestColBase_IsLocalPlayerWithin(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const double radiusSq = ctx->fpr[1];
    const u32 saved_r31 = ctx->gpr[31];
    const double oldF31 = ctx->fpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->fpr[31] = radiusSq;
    ctx->gpr[31] = self;
    const u32 player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, g_u32(ctx, G_GAME_HUD_SEAT));
    if (player != 0) {
        guest_call(ctx, PSO3_Vec3_DistSq, player + COLBASE_PLAYER_POS, self + COLBASE_PLAYER_POS);
        ctx->gpr[3] = (ctx->fpr[1] < ctx->fpr[31]) ? 1 : 0;
    } else {
        ctx->gpr[3] = 0;
    }
    ctx->fpr[31] = oldF31;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 800BF944 PSO3_TObjQuestColBase_Dtor (25 instructions). Resets vtable, decrements instance count, runs base dtor, optionally frees. */
void port_TObjQuestColBase_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjQuestColBase); /* lis -0x7fbb; addi -0xd70 */
        g_w32(ctx, G_QCOL_INSTANCE_COUNT, g_u32(ctx, G_QCOL_INSTANCE_COUNT) - 1);
        guest_call(ctx, PSO3_TObjFieldBase_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80173820 PSO3_TWindowShop_Ctor (27 instructions). Sets the vtable, builds the window base, positions it and clears +0x8C. */
void port_TWindowShop_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    g_w32(ctx, self, g_u32(ctx, G_TWINDOWSHOP_CLASS_NAME_PTR));
    guest_call(ctx, PSO3_TWindow_CreateHelper84, self);
    guest_call(ctx, PSO3_SysAlloc_ThunkA, self);
    set_fpr(ctx, 1, g_f32(ctx, CP_F32_400_0));
    guest_call(ctx, PSO3_TWindowBase_SetPriorityAndReinsert, self);
    if ((s32)guest_call(ctx, PSO3_GetGlobal5DA4_8001E1CC) > 2) {
        set_fpr(ctx, 1, g_f32(ctx, CP_F32_0_75));
        ctx->fpr[2] = ctx->fpr[1]; ctx->ps1[2] = ctx->ps1[1];
        guest_call(ctx, PSO3_TWindow_SetXY64, self);
    }
    g_w32(ctx, self + SHOP_FIELD_8C, 0);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80195AE0 PSO3_PlyMotionData_AllocDir (24 instructions). Lazily allocates the motion directory buffer (size = max*Return8 + Return20) into r13-0x4DFC and its size into -0x4DF8. */
void port_PlyMotionData_AllocDir(CPUState* ctx) {
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    if (g_u32(ctx, G_PLYMOTIONDATA_DIR_BUF) == 0) {
        ctx->gpr[31] = guest_call(ctx, PSO3_PlyMotionData_MaxChunks);
        const u32 a = guest_call(ctx, PSO3_Global_Return8);
        ctx->gpr[31] = a * ctx->gpr[31];
        const u32 b = guest_call(ctx, PSO3_Global_Return20);
        ctx->gpr[31] = b + ctx->gpr[31];
        const u32 size = ctx->gpr[31];
        const u32 mem = guest_call(ctx, PSO3_OperatorNew_800A5494, size);
        g_w32(ctx, G_PLYMOTIONDATA_DIR_BUF, mem);
        if (mem != 0) g_w32(ctx, G_PLYMOTIONDATA_DIR_SIZE, size);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8019CFF0 PSO3_TItem_CopyItemRecord_ThunkA (28 instructions). Copies count 0x1C-byte item entries, calling CopyItemRecord on each tail at +8. */
void port_TItem_CopyItemRecord_ThunkA(CPUState* ctx) {
    const s32 count = (s32)ctx->gpr[3];
    u32 src = ctx->gpr[4], dst = ctx->gpr[5];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    s32 i = 0;
    ctx->gpr[28] = (u32)count;
    ctx->gpr[29] = src;
    ctx->gpr[30] = dst;
    ctx->gpr[31] = 0;
    while (i < count) {
        ctx->gpr[0] = g_u8(ctx, src);
        g_w8(ctx, dst, (u8)ctx->gpr[0]);
        ctx->gpr[0] = g_u8(ctx, src + 1);
        g_w8(ctx, dst + 1, (u8)ctx->gpr[0]);
        ctx->gpr[0] = g_u32(ctx, src + 4);
        g_w32(ctx, dst + 4, ctx->gpr[0]);
        guest_call(ctx, PSO3_TItem_CopyItemRecord, dst + 8, src + 8);
        dst += 0x1C;
        src += 0x1C;
        i++;
        ctx->gpr[29] = src;
        ctx->gpr[30] = dst;
        ctx->gpr[31] = (u32)i;
    }
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 801DAD68 PSO3_SubCmd_ValidateFieldObjTargetAndCamera (28 instructions). 1 when the target validates, no camera angle is active and the float at +0x10 is not below the constant. */
void port_SubCmd_ValidateFieldObjTargetAndCamera(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (guest_call(ctx, PSO3_SubCmd_ValidateFieldObjTarget, self) == 0) {
        ctx->gpr[3] = 0;
    } else if (guest_call(ctx, PSO3_Camera_IsEitherAngleActive, self + 8) != 0) {
        ctx->gpr[3] = 0;
    } else {
        const double f1 = g_f32(ctx, self + 0x10);
        const double f0 = g_f32(ctx, CP_F32_0_B);
        set_fpr(ctx, 1, f1);
        set_fpr(ctx, 0, f0);
        ctx->gpr[3] = !(f1 < f0) ? 1 : 0;   /* fcmpo + LT bit, cntlzw */
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801DEB98 PSO3_StageComp_Voice_SetVoiceEmitter (27 instructions). Stores a voice id, position vector and float for emitter index r3. */
void port_StageComp_Voice_SetVoiceEmitter(CPUState* ctx) {
    const u32 idx = ctx->gpr[3], voice = ctx->gpr[4], vec = ctx->gpr[5];
    const double f1in = ctx->fpr[1];
    const double saved_f31 = ctx->fpr[31], saved_ps31 = ctx->ps1[31];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->fpr[31] = ctx->ps1[31] = f1in;
    ctx->gpr[31] = idx;
    g_w16(ctx, ADDR_VOICE_IDS + idx * 2, voice);
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, ADDR_VOICE_POS + idx * 12, vec);
    write_f32(ctx, ADDR_VOICE_F32 + idx * 4, f1in);
    ctx->gpr[3] = ADDR_VOICE_F32;
    ctx->fpr[31] = saved_f31; ctx->ps1[31] = saved_ps31;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 801F5CF0 PSO3_TCFigureBoma_DrawModel (27 instructions). Sets texlist, pushes matrix, translates by Y at 0x53C, scales by table[0x540], draws motion/envmap, pops matrix. */
void port_TCFigureBoma_DrawModel(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Nj_SetTexList_80388E20, g_u32(ctx, self + FIGURE_TEXLIST));
    guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
    set_fpr(ctx, 1, g_f32(ctx, CP_F32_0_C));
    set_fpr(ctx, 2, g_f32(ctx, self + FIGURE_Y_OFFSET));
    set_fpr(ctx, 3, ctx->fpr[1]);
    guest_call(ctx, PSO3_Nj_TranslateM_80387CA8, 0);
    const u32 idx = g_u32(ctx, self + FIGURE_SCALE_INDEX);
    guest_call(ctx, PSO3_Nj_ScaleV_80388228, ADDR_BOMA_SCALES + idx * FIGURE_SCALE_STRIDE);
    guest_call(ctx, PSO3_TCFigureCreatureBase_DrawMotionEnvMap, self);
    guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80200104 PSO3_TCFigureHumor_LoadModels (27 instructions). Resets the local player's motion when it is the figure's owner and CFC is null. */
void port_TCFigureHumor_LoadModels(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    const u32 player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, g_u32(ctx, self + FIGURE_OWNER_SLOT));
    ctx->gpr[31] = player;
    if (player != 0 && g_u32(ctx, self + FIGURE_OWNER) == player) {
        if (guest_call(ctx, PSO3_TObjPlayer_IsCFCNull_80032164, player) != 0) {
            guest_call(ctx, PSO3_TObj_ClearMotionAndSetVolume, player);
            ctx->gpr[3] = 1;
        } else {
            ctx->gpr[3] = 0;
        }
    } else {
        ctx->gpr[3] = 1;
    }
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802094D0 PSO3_TCFigureWolf_DrawModel (27 instructions). Draws the figure model translated in Y and scaled by its table entry. */
void port_TCFigureWolf_DrawModel(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Nj_SetTexList_80388E20, g_u32(ctx, self + FIGURE_TEXLIST));
    guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
    set_fpr(ctx, 1, g_f32(ctx, CP_F32_0_D));
    set_fpr(ctx, 2, g_f32(ctx, self + FIGURE_Y_OFFSET));
    ctx->fpr[3] = ctx->ps1[3] = ctx->fpr[1];
    guest_call(ctx, PSO3_Nj_TranslateM_80387CA8, 0);
    const u32 scaleIdx = g_u32(ctx, self + FIGURE_SCALE_INDEX);
    guest_call(ctx, PSO3_Nj_ScaleV_80388228, ADDR_WOLF_SCALES + scaleIdx * FIGURE_SCALE_STRIDE);
    guest_call(ctx, PSO3_TCFigureCreatureBase_DrawMotionEnvMap, self);
    guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80210688 PSO3_TCFigure_CalcBonePoint (27 instructions). Pushes bone matrix r4, transforms point r5 and optionally vector r6, pops. */
void port_TCFigure_CalcBonePoint(CPUState* ctx) {
    const u32 bone = ctx->gpr[4], point = ctx->gpr[5], vec = ctx->gpr[6];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = point;
    ctx->gpr[31] = vec;
    guest_call(ctx, PSO3_Nj_PushMatrixFrom_80387E78, g_u32(ctx, G_GAME_MOTION_MTX_BUF) + bone * 0x30u);
    guest_call(ctx, PSO3_Nj_CalcPoint_80386F90, 0, ADDR_BONE_POINT, point);
    if (vec != 0) guest_call(ctx, PSO3_Nj_CalcVector_80387438, 0, vec, vec);
    guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80212780 PSO3_TCFigureCreatureBase_SetMotionAndTexlist (26 instructions). Sets motion fields via setters and stores two values. */
void port_TCFigureCreatureBase_SetMotionAndTexlist(CPUState* ctx) {
    const u32 self = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5], a6 = ctx->gpr[6], a7 = ctx->gpr[7], a8 = ctx->gpr[8];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[27] = self; ctx->gpr[28] = a5; ctx->gpr[29] = a6; ctx->gpr[30] = a7; ctx->gpr[31] = a8;
    guest_call(ctx, PSO3_TObjMotion_Set_D8, self, a4, a5, a6, a7, a8);
    guest_call(ctx, PSO3_TObjMotion_Set_DC, self, a5);
    guest_call(ctx, PSO3_TObjMotion_SetMotionImmediate, self, (u32)(s32)(s16)a6);
    guest_call(ctx, PSO3_TObjMotion_Set16_B8, self, (u32)(s32)(s16)a6);
    g_w32(ctx, self + FIG_NODE_A, a7);
    g_w32(ctx, self + FIGURE_TEXLIST, a8);
    ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8021317C PSO3_TCFrameItem_Dtor (23 instructions). Sets the vtable, clears the table entries, frees self when the delete flag is positive; returns self. */
void port_TCFrameItem_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    if (self) {
        g_w32(ctx, self + FRAMEITEM_VTABLE2, G_TCFRAME_VTABLE_WORD /* lis -0x7fb9; addi 0x4708 */);
        const u32 t = guest_call(ctx, PSO3_TCFrameItem_Get_20_80201DA0, self);
        guest_call(ctx, PSO3_Table_ClearValueAll, t, self);
        if ((s16)flag > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80218AE4 PSO3_TCFigure_IsAnimPlaying_Thunk (23 instructions). 1 when the global figure exists, its +0x5D94 is set and IsAnimPlaying returns 0. */
void port_TCFigure_IsAnimPlaying_Thunk(CPUState* ctx) {
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 fig = g_u32(ctx, G_HOST_OWNER);
    if (fig == 0) {
        ctx->gpr[3] = 0;
    } else {
        u32 result = 0;
        ctx->gpr[31] = 0;
        if (g_s32(ctx, fig + HOST_BATTLE_PHASE) != 0) {
            if (guest_call(ctx, PSO3_TCFigure_IsAnimPlaying_8021CB48, fig) == 0) result = 1;
        }
        ctx->gpr[31] = result;
        ctx->gpr[3] = result & 0xFF;
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80239CD4 PSO3_Card_ResetAttackState_Thunk (25 instructions). Resets attack state of the pointer at +0x1C and the 8 pointers at +0x20. */
void port_Card_ResetAttackState_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    ctx->gpr[3] = g_u32(ctx, self + CARDSET_PRIMARY);
    if (ctx->gpr[3] != 0) guest_call(ctx, PSO3_Card_ResetAttackState, ctx->gpr[3]);
    ctx->gpr[30] = 0;
    ctx->gpr[31] = 0;
    do {
        ctx->gpr[3] = g_u32(ctx, self + ctx->gpr[31] + CARDSET_SLOTS);
        if (ctx->gpr[3] != 0) guest_call(ctx, PSO3_Card_ResetAttackState, ctx->gpr[3]);
        ctx->gpr[30]++;
        ctx->gpr[31] += 4;
    } while ((s32)ctx->gpr[30] < CARDSET_SLOT_COUNT);
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80239D38 PSO3_CardAbility_ExecuteForTurnPlayer_Thunk2 (25 instructions). Runs the ability thunk on the pointer at +0x1C and on the 8 pointers at +0x20.. when non-null. */
void port_CardAbility_ExecuteForTurnPlayer_Thunk2(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    u32 r3 = g_u32(ctx, self + CARDSET_PRIMARY);
    ctx->gpr[3] = r3;
    if (r3) guest_call(ctx, PSO3_CardAbility_ExecuteForTurnPlayer_Thunk, r3);
    u32 off = 0;
    for (u32 i = 0; i < CARDSET_SLOT_COUNT; i++) {
        ctx->gpr[30] = i;
        ctx->gpr[31] = off;
        r3 = g_u32(ctx, self + off + CARDSET_SLOTS);
        ctx->gpr[3] = r3;
        if (r3) guest_call(ctx, PSO3_CardAbility_ExecuteForTurnPlayer_Thunk, r3);
        off += 4;
    }
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80239D9C PSO3_CardAbility_ApplyToOwnerAndSlots (25 instructions). Applies PrepareAndApply to the object at +0x1C and to each non-null slot of the 8 at +0x20. */
void port_CardAbility_ApplyToOwnerAndSlots(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    ctx->gpr[3] = g_u32(ctx, self + CARDSET_PRIMARY);
    if (ctx->gpr[3] != 0) guest_call(ctx, PSO3_CardAbility_PrepareAndApply_Thunk, ctx->gpr[3]);
    ctx->gpr[30] = 0;
    ctx->gpr[31] = 0;
    do {
        ctx->gpr[3] = g_u32(ctx, self + (ctx->gpr[31] + CARDSET_SLOTS));
        if (ctx->gpr[3] != 0) guest_call(ctx, PSO3_CardAbility_PrepareAndApply_Thunk, ctx->gpr[3]);
        ctx->gpr[30] += 1;
        ctx->gpr[31] += 4;
    } while ((s32)ctx->gpr[30] < CARDSET_SLOT_COUNT);
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8023C984 PSO3_CardState_ClearGuardFlags_Thunk (25 instructions). Calls ClearGuardFlags on the +0x1C entry and the 8 entries at +0x20. */
void port_CardState_ClearGuardFlags_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    u32 entry = g_u32(ctx, self + CARDSET_PRIMARY);
    ctx->gpr[3] = entry;
    if (entry != 0) guest_call(ctx, PSO3_CardState_ClearGuardFlags_80238904, entry);
    for (u32 i = 0; (s32)i < CARDSET_SLOT_COUNT; i++) {
        ctx->gpr[30] = i; ctx->gpr[31] = i * 4;
        entry = g_u32(ctx, self + (i * 4 + CARDSET_SLOTS));
        ctx->gpr[3] = entry;
        if (entry != 0) guest_call(ctx, PSO3_CardState_ClearGuardFlags_80238904, entry);
    }
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10 + 0x10);
}

/* TCardSpecial fields (named in readability round 3). */
enum {
    CARDSPECIAL_ACTION_CTX_A = 0x24,   /* embedded ActionCtx, prepared in the ctor */
    CARDSPECIAL_ACTION_CTX_B = 0x88,   /* second embedded ActionCtx, prepared in the ctor */
};

/** 8024E4F0 PSO3_TCardSpecial_Ctor (26 instructions). Constructs the card special object and caches a value from its parent. */
void port_TCardSpecial_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], parent = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = parent;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, parent);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TCardSpecial); /* lis -0x7fb8; addi -0x4cbc */
    guest_call(ctx, PSO3_ActionCtx_PrepareExec_801E50A4, self + CARDSPECIAL_ACTION_CTX_A);
    guest_call(ctx, PSO3_ActionCtx_PrepareExec_801E50A4, self + CARDSPECIAL_ACTION_CTX_B);
    g_w32(ctx, self, g_u32(ctx, G_VTABLE_PTR_TCARDSPECIAL));
    g_w32(ctx, self + CARDSPECIAL_PARENT, parent);
    const u32 p = g_u32(ctx, self + CARDSPECIAL_PARENT);
    g_w32(ctx, self + CARDSPECIAL_PARENT_CACHE, g_u32(ctx, p + CARDSPECIAL_PARENT_VALUE));
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802584AC PSO3_TCardServerBase_Dtor (22 instructions). Sets vtable, runs TObject_Dtor and frees when the delete flag is positive. */
void port_TCardServerBase_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self; ctx->gpr[31] = flags;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TCardServerBase);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80268AAC PSO3_PlayerEffModel_LoadAssets (25 instructions). Allocates and loads the effect model, then loads its PVM texture list. */
void port_PlayerEffModel_LoadAssets(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 model = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x444);
    if (model != 0) {
        model = guest_call(ctx, PSO3_TBinModel_LoadByName_8001C990, model, 1, G_PTR_STR_BM_PLAYER_EFF_BML /* lis -0x7fb8; addi -0x22f0 */, 0, 0, 0, 0);
    }
    g_w32(ctx, G_SD_SHARED_EFFECT_MODEL, model);
    const u32 tls = guest_call(ctx, PSO3_LoadPvmFileTls, G_STR_BM_PLAYER_EFF_GVM /* lis -0x7fbe; addi -0x4ab0 */);
    g_w32(ctx, G_GAME_FADE_TEXLIST, tls);
    port_frame_leave(ctx, 0x10);
}

/** 8026B8C8 PSO3_TCardAssistServer_Dtor (22 instructions). Resets vtable, runs base dtor, optionally frees. */
void port_TCardAssistServer_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TCardAssistServer); /* lis -0x7fb8; addi -0x1f70 */
        guest_call(ctx, PSO3_TCardAssistBase_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8026EA44 PSO3_AiObjVec_Ctor (22 instructions). Runs TBattleCamera_Create, sets vtable, three floats and two zero words. */
void port_AiObjVec_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TBattleCamera_Create, self);
    const double f0 = g_f32(ctx, CP_F32_0_E);
    set_fpr(ctx, 0, f0);
    g_w32(ctx, self + OBJ_VTABLE, G_TPOSITIONADVANCER_VTABLE /* lis -0x7fb8; addi -0x1da4 */);
    write_f32(ctx, self + BCAM_VEC_B8, f0);
    write_f32(ctx, self + BCAM_VEC_B8 + 4, f0);
    write_f32(ctx, self + BCAM_VEC_B8 + 8, f0);
    g_w32(ctx, self + 0xC4, 0);
    g_w32(ctx, self + 0xC8, 0);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80271244 PSO3_TObj_FloatingCardMaterial_Dark_Dtor (22 instructions). Sets the vtable, runs the base dtor, frees self when the delete flag is positive; returns self. */
void port_TObj_FloatingCardMaterial_Dark_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObj_FloatingCardMaterial_Dark);
        guest_call(ctx, PSO3_TObj_FloatingCardMaterial_Dtor, self, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802729C4 PSO3_TCardRulerServer_Dtor (22 instructions). Destructor: sets vtable, base dtor, optional free. */
void port_TCardRulerServer_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TCardRulerServer);
        guest_call(ctx, PSO3_TCardRuler_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80296C3C PSO3_DeckID_Get (23 instructions). Returns deck id slot (0..0x2F) from current game data, or -1. */
void port_DeckID_Get(CPUState* ctx) {
    const u32 slot = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = slot;
    ctx->gpr[31] = 0xFFFFFFFFu;
    const u32 data = guest_call(ctx, PSO3_GetCurrentGameData, 0);
    if (data != 0 && (s32)slot >= 0 && (s32)slot < DECK_ID_COUNT) {
        ctx->gpr[31] = g_u32(ctx, data + slot * 4 + DECK_ID_TABLE);
    }
    ctx->gpr[3] = ctx->gpr[31];
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80296C98 PSO3_DeckID_Set (22 instructions). Stores a deck ID at game data +0x12B4 + idx*4 for idx in [0,0x30). */
void port_DeckID_Set(CPUState* ctx) {
    const u32 idx = ctx->gpr[3], value = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = idx; ctx->gpr[31] = value;
    const u32 data = guest_call(ctx, PSO3_GetCurrentGameData, 0);
    if (data != 0 && (s32)idx >= 0 && (s32)idx < DECK_ID_COUNT) {
        const u32 p = data + (idx << 2);
        ctx->gpr[3] = p;
        g_w32(ctx, p + DECK_ID_TABLE, value);
    }
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802A5BE4 PSO3_TMenuCharModel_InitMotion (23 instructions). Sets motion tables D8/DC, selects idle motion, applies it immediately. */
void port_TMenuCharModel_InitMotion(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObjMotion_Set_D8, self, G_MENUCHARMODEL_MOTION_DATA /* lis -0x7fba; addi 0x7bb0 */);
    const u32 tbl = g_u32(ctx, G_MENUCHARMODEL_MOTION_TABLE);
    guest_call(ctx, PSO3_TObjMotion_Set_DC, self, g_u32(ctx, tbl + MOTION_TABLE_DC));
    guest_call(ctx, PSO3_TMenuCharModel_SelectIdleMotion, self, 0);
    guest_call(ctx, PSO3_TObjMotion_SetMotionImmediate, self, (u32)(s32)g_s16(ctx, self + MOTION_CUR_B8));
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802B961C PSO3_AePackage_CreateForModel (23 instructions). Allocates and constructs an AePackage (0x5C bytes) for the model, stores it at +0x68, then calls the model load thunk. */
void port_AePackage_CreateForModel(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    u32 pkg = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x5C);
    if (pkg) pkg = guest_call(ctx, PSO3_AePackage_Ctor, pkg, self, G_STR_CBMAPDSP /* lis -0x7fbe; addi 0xbe4 */, 0);
    g_w32(ctx, self + 0x68, pkg);
    guest_call(ctx, PSO3_TBinModel_LoadByName_Thunk4, self);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802BAEF4 PSO3_TMapListLoader_DestroyEntryArray (22 instructions). Destroys an 8-byte-element array of 5, optionally frees. */
void port_TMapListLoader_DestroyEntryArray(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self != 0) {
        guest_call(ctx, SDK___destroy_arr, self, PSO3_SysFree_Thunk14 /* lis -0x7fd4; addi -0x4fb4 */, 8, 5);
        if ((s16)flags > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802C531C PSO3_TCDeckEdit_Get5A44AndGlobal (25 instructions). r3 != 0 checks a fixed object; otherwise checks the global object if Get5A44 is nonzero. */
void port_TCDeckEdit_Get5A44AndGlobal(CPUState* ctx) {
    const s32 mode = (s32)ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    if (mode != 0) {
        guest_call(ctx, PSO3_Object_CheckState59dc, G_GAME_STATE /* lis -0x7fb1; addi -0x4098 */);
    } else {
        const u32 g = guest_call(ctx, PSO3_GetGlobal4150, 0);
        ctx->gpr[31] = g;
        if (g != 0) {
            if ((s32)guest_call(ctx, PSO3_TCDeckEdit_Get5A44, g) != 0) guest_call(ctx, PSO3_Object_CheckState59dc, g);
            else ctx->gpr[3] = 0;
        } else {
            ctx->gpr[3] = 0;
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802C5904 PSO3_TCCRuleSelectMenu_IsDeckCheckEnabled_Thunk (24 instructions). Returns the signed half from GetSignedHalf14 when the check is enabled and the slot flag is set. */
void port_TCCRuleSelectMenu_IsDeckCheckEnabled_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (guest_call(ctx, PSO3_TCCRuleSelectMenu_IsDeckCheckEnabled, self) != 0) {
        const u32 slot = ADDR_RULEMENU_ENTRIES + self * RULEMENU_ENTRY_STRIDE;
        ctx->gpr[3] = slot;
        if ((s8)g_u8(ctx, slot + RULEMENU_ENTRY_FLAG) != 0) {
            ctx->gpr[3] = (u32)(s32)(s16)guest_call(ctx, PSO3_Object_GetSignedHalf14, slot);
        } else {
            ctx->gpr[3] = 0;
        }
    } else {
        ctx->gpr[3] = 0;
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802C5A64 PSO3_TCCRuleSelectMenu_IsDeckCheckEnabledViaThunk (25 instructions). -1 unless the deck check is enabled and entry [idx] (stride 0x8C) has its byte +0x66 nonzero, then returns its word +0x58. */
void port_TCCRuleSelectMenu_IsDeckCheckEnabledViaThunk(CPUState* ctx) {
    const u32 idx = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = idx;
    if (guest_call(ctx, PSO3_TCCRuleSelectMenu_IsDeckCheckEnabled, idx) == 0) {
        ctx->gpr[3] = 0xFFFFFFFFu;
    } else {
        const u32 entry = ADDR_RULEMENU_ENTRIES + (u32)((s32)idx * RULEMENU_ENTRY_STRIDE);
        ctx->gpr[0] = (u32)(s32)g_s8(ctx, entry + RULEMENU_ENTRY_FLAG);
        ctx->gpr[4] = (u32)((s32)idx * RULEMENU_ENTRY_STRIDE);
        if ((s8)g_u8(ctx, entry + RULEMENU_ENTRY_FLAG) == 0) ctx->gpr[3] = 0xFFFFFFFFu;
        else ctx->gpr[3] = g_u32(ctx, entry + RULEMENU_ENTRY_VALUE);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802CB698 PSO3_Scenario_GetCurrentIfBattleMode2Alt (23 instructions). If battle flag set and a current scenario exists, returns TestNodeBit of its list at +0x84, else 0. */
void port_Scenario_GetCurrentIfBattleMode2Alt(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    if ((s32)guest_call(ctx, PSO3_Battle_Is440cEq2) == 0) {
        ctx->gpr[3] = 0;
    } else {
        const u32 scen = guest_call(ctx, PSO3_Scenario_GetCurrent);
        if (scen == 0) {
            ctx->gpr[3] = 0;
        } else {
            const u32 list = g_u32(ctx, scen + SCENARIO_DAT_DESC);
            ctx->gpr[3] = list;
            if (list != 0) guest_call(ctx, PSO3_List_TestNodeBit, list);
            else ctx->gpr[3] = 0;
        }
    }
    port_frame_leave(ctx, 0x10);
}

/** 802CDE74 PSO3_TCardFigureFx_Dtor (22 instructions). Sets vtable, runs TObject_Dtor, frees self when flags > 0; returns self. */
void port_TCardFigureFx_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, 0x80481380u /* lis -0x7fb8; addi 0x1380 */);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802E0644 PSO3_TOFlyMekaDark_LoadModel (24 instructions). Allocates and loads the model, stores it and clears two globals. */
void port_TOFlyMekaDark_LoadModel(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 model = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x444);
    if (model != 0) {
        model = guest_call(ctx, PSO3_TBinModel_LoadByName_8001C990, model, 1, G_PTR_STR_BM_OBJ_NPC_MEKA_FLY_DARK_BML /* lis -0x7fb8; addi 0x39d8 */, 0, 0, 0, 0);
    }
    g_w32(ctx, G_FLYMEKA_DARK_MODEL, model);
    g_w32(ctx, SMALL_DATA(-0x3D60), 0);
    g_w32(ctx, SMALL_DATA(-0x3D5C), 0);
    port_frame_leave(ctx, 0x10);
}

/** 802E08B0 PSO3_TOFlyMekaHero_LoadModel (24 instructions). Allocates 0x444 bytes, loads the bin model by name, stores it to a global and clears two more. */
void port_TOFlyMekaHero_LoadModel(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 obj = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x444);
    if (obj != 0) {
        obj = guest_call(ctx, PSO3_TBinModel_LoadByName_8001C990, obj, 1, G_PTR_STR_BM_OBJ_NPC_MEKA_FLY_HERO_BML /* lis -0x7fb8; addi 0x39b8 */, 0, 0, 0, 0);
    }
    ctx->gpr[4] = obj;
    ctx->gpr[0] = 0;
    g_w32(ctx, G_FLYMEKA_HERO_MODEL, obj);
    g_w32(ctx, SMALL_DATA(-0x3D6C), 0);
    g_w32(ctx, SMALL_DATA(-0x3D68), 0);
    ctx->gpr[3] = obj;
    port_frame_leave(ctx, 0x10);
}

/** 802EA9A8 PSO3_TCCAeObjDeckCharaImage_Dtor (22 instructions). Sets the vtable, runs the TObject dtor, frees self when the delete flag is positive; returns self. */
void port_TCCAeObjDeckCharaImage_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TCCAeObjDeckCharaImage);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802EAA00 PSO3_TCCAeObjDeckCharaImage_Render (26 instructions). If the layout at +0x20 exists and the table value is >= 0, sets its packed draw callback. */
void port_TCCAeObjDeckCharaImage_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (g_u32(ctx, self + CHARA_LAYOUT) != 0) {
        const u32 val = guest_call(ctx, PSO3_Table26_GetValue, (u32)(s32)g_s16(ctx, self + CHARA_TABLE_INDEX));
        if ((s32)val >= 0) {
            u32 elem = g_u32(ctx, self + CHARA_LAYOUT);
            if (elem != 0) elem += 0x1C;
            guest_call(ctx, PSO3_LayoutElem_SetPackedDrawCallback, elem, 2, 4, val + 1, 0);
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8030E6D4 PSO3_TObjCityWarpOff_Dtor (22 instructions). Destructor: sets vtable, base dtor, optional free. */
void port_TObjCityWarpOff_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjCityWarpOff);
        guest_call(ctx, PSO3_TObjFieldBase_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8030E924 PSO3_TObjCityMoji_SelectModel (24 instructions). Clamps model index to 0 or 1 and stores BinModel entry (+0x34) and aux (+0x24). */
void port_TObjCityMoji_SelectModel(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 idx = ctx->gpr[4];
    ctx->gpr[31] = idx;
    ctx->gpr[30] = self;
    if ((s32)idx < 0) idx = 0;
    if ((s32)idx >= 2) idx = 0;
    ctx->gpr[31] = idx;
    g_w32(ctx, self + MOJI_MODEL_ENTRY, guest_call(ctx, PSO3_BinModel_GetEntry_8001B6B0, g_u32(ctx, G_MOR_MOJI_BINMODEL), idx));
    g_w32(ctx, self + MOJI_MODEL_AUX, guest_call(ctx, PSO3_BinModel_GetEntryAux0C_8001B69C, g_u32(ctx, G_MOR_MOJI_BINMODEL), idx));
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}
