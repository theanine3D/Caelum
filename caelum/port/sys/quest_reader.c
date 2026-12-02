/* Batch87 readable ports: 2026-11-10 recordings audit (pso_ep3_ports_batch87.md). */
#include "port.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* Object layout and tables used by the functions below. */
enum {
    OBJ_VTABLE = 0x18,            /* every game object: u32 -> its vtable */
    VT_SLOT_28 = 0x28,            /* vtable slot called by the SkyScene ctor */
    VT_SLOT_54 = 0x54,            /* vtable slot called when an equipped item is destroyed */
    VT_SLOT_CC = 0xCC,            /* vtable slot called every tick of the ProShield */
    VT_SLOT_12C = 0x12C,          /* vtable slot returning the motion count per set */
    EQUIP_MODEL_ID = 0x17A,       /* TItemEquipBase: s16 model id (-1 = none) */
    PROSHIELD_FLAGS = 0x1A4,      /* TItemProShield: flags (bit 4 = reapply owner stats) */
    QVM_ENTRY_METHOD = 4,         /* quest-VM handler table entry: u32 handler address (entry = 8 bytes) */
    SCENE_SUBPAIR_METHOD = 0xC,   /* current sub-scene pair on the stack: method pointer */
    CARDSRV_SLOTS = 0xE00,        /* card-menu object: 4 pointers, 0 = empty slot */
    CARDSRV_STATE_BYTE = 0x13E8,  /* TCardServerBase: byte cleared by the ctor */
    CARDSRV_WORD_3F0 = 0x3F0,     /* TCardServerBase: word cleared by the ctor */
    CARDSRV_WORD_1C = 0x1C,       /* TCardServerBase: word cleared by the ctor */
    GACHA_WEIGHTS_A = 0x2C4,      /* gacha data: weight table for the first daily-bonus pick */
    GACHA_WEIGHTS_B = 0x318,      /* gacha data: weight table for the second daily-bonus pick */
    GACHA_BONUS_VALUES = 0x344,   /* gacha data: u32 bonus values indexed by the second pick */
    GACHA_POOL_STRIDE = 0x20,     /* bytes per gacha pool; 4 pools = 0x80 */
    EQUIP_MODEL = 0xF4,           /* TItemEquip: model-tree root currently drawn */
    ITEM_TEXLIST = 0x24,          /* TItem: texture list set while drawing */
    EQUIP_MODEL_190 = 0x190,      /* TItemEquip: model field cleared on release */
    ITEM_MOTION = 0x184,          /* TItem: motion data; 0 = static tree */
    EQUIP_MODEL_188 = 0x188,      /* TItemEquip: extra model-tree root */
    EQUIP_MODEL_18C = 0x18C,      /* TItemEquip: extra model-tree root */
    SCENE_VTABLE = 0xC            /* scene object: vtable pointer */
};
#define QVM_HANDLER_TABLE G_QOP_TABLE      /* quest-VM handler table: 8-byte entries, index in r3 */
#define SKYSCENE_VTABLE G_SKYSCENE_VTABLE        /* vtable of the StageComp SkyScene */
#define CARDENTRYMENU_VTABLE G_CARDENTRYMENU_VTABLE   /* vtable of TCardEntryMenu */
#define GACHA_DATA G_GACHA_DATA             /* TCShopGachaSequence static data (weight tables, bonus values) */
#define GACHA_STATE_WORDS G_OPDEL_ZERO_BLOCK      /* 4 words cleared before the pools are built */
#define MAPSETMODTEX_LOG_FILELINE G_MAPSETMODTEX_LOG_FILELINE /* file/line string for the debug log */
#define MAPSETMODTEX_LIST_A G_MAPSET_MODTEX_LIST    /* MapSetModTex PVM list (first argument) */
#define MAPSETMODTEX_LIST_B G_MAPSET_MODTEX_ALLOC    /* MapSetModTex PVM list (second argument) */
#define AICHAIN_FILE_NAME G_AICHAIN_FILE_NAME      /* name of the AI chain file loaded by AIChain_Load */

/** 80061874 PSO3_TItemDisconnectCtrl_CountCategories (25 instructions). Zeroes a 13-byte category table, then counts 0x88 source bytes (< 13) into it. */
void port_TItemDisconnectCtrl_CountCategories(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* Clear the 13-byte category table. */
    guest_call(ctx, SDK_memset, g_u32(ctx, G_ITEM_STAR_CATEGORY_COUNTS), 0, 0xD);
    guest_call(ctx, PSO3_ItemPMT_GetStarValue_Thunk);
    u32 r3 = ctx->gpr[3];
    /* Count how many of the 0x88 source entries fall into each category. */
    for (u32 i = 0; i < 0x88; i++) {
        r3 = g_u32(ctx, G_ITEM_STAR_TABLE);
        const u32 cat = g_u8(ctx, r3 + i);
        if (cat < 0xD) {
            const u32 table = g_u32(ctx, G_ITEM_STAR_CATEGORY_COUNTS);
            r3 = g_u8(ctx, table + cat);
            g_w8(ctx, table + cat, r3 + 1);
        }
    }
    ctx->gpr[3] = r3;
    port_frame_leave(ctx, 0x10);
}

/** 800618D8 PSO3_TItemDisconnectCtrl_LoadAndGetFlags (23 instructions). Reloads item tables when the mode index or flags changed. */
void port_TItemDisconnectCtrl_LoadAndGetFlags(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 table = G_FIELD_POS_P3; /* lis -0x7fb7; addi 0x7980 */
    ctx->gpr[3] = table;
    /* Reload only when the mode index or the mode flags differ from the cached ones. */
    guest_call(ctx, PSO3_Object_Get4L, table);
    u32 r = guest_call(ctx, PSO3_TItemDisconnectCtrl_OffsetIndexForMode);
    int reload = 1;
    if (g_u32(ctx, G_ITEM_MODE_INDEX) == r) {
        r = guest_call(ctx, PSO3_TItemDisconnectCtrl_GetModeFlags);
        if (g_u32(ctx, G_ITEM_MODE_FLAGS) == r) reload = 0;
    }
    if (reload) {
        ctx->gpr[3] = table;
        r = guest_call(ctx, PSO3_Object_Get4L, table);
        g_w32(ctx, G_ITEM_MODE, r);
        guest_call(ctx, PSO3_TItemDisconnectCtrl_LoadItemPTandRT);
    }
    port_frame_leave(ctx, 0x10);
}

/** 80064B44 PSO3_TItemShootModel_Dtor (22 instructions). Destroys the shoot model; frees it when flag > 0. */
void port_TItemShootModel_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        const u32 vtable = VTABLE_TItemShootModel; /* lis -0x7fbc; addi -0x3d4 */
        ctx->gpr[5] = 0x80440000u;
        g_w32(ctx, self + OBJ_VTABLE, vtable);
        guest_call(ctx, PSO3_TItemShoot_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8006656C PSO3_TItemEquipBase_Destroy (21 instructions). Calls vtable slot 0x54 when equip state is 2, then base destroy. */
void port_TItemEquipBase_Destroy(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if ((s8)guest_call(ctx, PSO3_TItem_GetEquipState_8005BC60, self) == 2) {
        const u32 vt = g_u32(ctx, self + OBJ_VTABLE);
        const u32 method = g_u32(ctx, vt + VT_SLOT_54);
        ctx->gpr[12] = method; ctx->ctr = method;
        guest_call(ctx, method, self);
    }
    guest_call(ctx, PSO3_TItem_Destroy, self);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80066A94 PSO3_TItemEquipBase_ReleaseModel (23 instructions). Releases the model id at +0x17A and clears the related fields. */
void port_TItemEquipBase_ReleaseModel(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const s32 id = g_s16(ctx, self + EQUIP_MODEL_ID);
    ctx->gpr[3] = (u32)id;
    if (id != -1) {
        guest_call(ctx, PSO3_Item_ReleaseById, (u32)id);
        ctx->gpr[3] = 0xFFFFFFFFu;
        g_w16(ctx, self + EQUIP_MODEL_ID, 0xFFFF);
        g_w32(ctx, self + EQUIP_MODEL, 0);
        g_w32(ctx, self + ITEM_TEXLIST, 0);
        g_w32(ctx, self + EQUIP_MODEL_190, 0);
        g_w32(ctx, self + ITEM_MOTION, 0);
        g_w32(ctx, self + EQUIP_MODEL_188, 0);
        g_w32(ctx, self + EQUIP_MODEL_18C, 0);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* TItemProShield fields (named in readability round 3). */
enum {
    SHIELD_TECH_BOOST = 0x19C,   /* tech boost record from the PMT */
};

/** 80073550 PSO3_TItemProShield_TickEquipped (24 instructions). Calls vtable slot 0xCC, owner slot lookup, optional stat reapply (flag 4), then ApplyDefFromId. */
void port_TItemProShield_TickEquipped(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    u32 method = g_u32(ctx, g_u32(ctx, self + OBJ_VTABLE) + VT_SLOT_CC);
    ctx->gpr[12] = method; ctx->ctr = method;
    guest_call(ctx, method, self);
    guest_call(ctx, PSO3_TItemEquipBase_StatMod_GetOwnerSlot, self, g_u32(ctx, self + SHIELD_TECH_BOOST));
    ctx->gpr[0] = g_u32(ctx, self + PROSHIELD_FLAGS) & 4;
    if (ctx->gpr[0] != 0) guest_call(ctx, PSO3_TItemEquipBase_ReapplyOwnerStats, self);
    guest_call(ctx, PSO3_Item_ApplyDefFromId, self);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800739BC PSO3_TItemProShield_Create (22 instructions). Allocates 0x1A8 bytes and runs the constructor; returns 0 when self is null or allocation fails. */
void port_TItemProShield_Create(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (self != 0) {
        u32 mem = guest_call(ctx, PSO3_Heap58B0_Alloc, 0x1A8);
        ctx->gpr[0] = mem;
        if (mem != 0) {
            ctx->gpr[0] = guest_call(ctx, PSO3_TItemProShield_Ctor, mem, g_u32(ctx, G_WEIGHT_OWNER_PTR), self);
        }
        ctx->gpr[3] = ctx->gpr[0];
    } else {
        ctx->gpr[3] = 0;
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8007713C PSO3_TItemShootGun_Dtor (22 instructions). Sets the vtable, runs the base dtor and frees the object when the delete flag is positive. */
void port_TItemShootGun_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TItemShootGun);
        guest_call(ctx, PSO3_TItemShootModel_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8007D97C PSO3_TItemType0C_New (22 instructions). Allocates 0x200 bytes and constructs a TItemType0C. */
void port_TItemType0C_New(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (self == 0) {
        ctx->gpr[3] = 0;
    } else {
        u32 obj = guest_call(ctx, PSO3_Heap58B0_Alloc, 0x200);
        if (obj != 0) obj = guest_call(ctx, PSO3_TItemType0C_Ctor, obj, g_u32(ctx, G_WEIGHT_OWNER_PTR), self);
        ctx->gpr[0] = obj;
        ctx->gpr[3] = obj;
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8007E66C PSO3_TItemType0D_New (22 instructions). Allocates 0x200 bytes and constructs a TItemType0D; 0 when arg is 0. */
void port_TItemType0D_New(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = arg;
    if (arg) {
        u32 obj = guest_call(ctx, PSO3_Heap58B0_Alloc, 0x200);
        if (obj) obj = guest_call(ctx, PSO3_TItemType0D_Ctor, obj, g_u32(ctx, G_WEIGHT_OWNER_PTR), arg);
        ctx->gpr[0] = obj;
        ctx->gpr[3] = obj;
    } else {
        ctx->gpr[3] = 0;
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80081888 PSO3_TItemType06_New (22 instructions). Allocates 0x200 bytes and runs the constructor; returns 0 when self is null or allocation fails. */
void port_TItemType06_New(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (self != 0) {
        u32 mem = guest_call(ctx, PSO3_Heap58B0_Alloc, 0x200);
        ctx->gpr[0] = mem;
        if (mem != 0) {
            ctx->gpr[0] = guest_call(ctx, PSO3_TItemType06_Ctor, mem, g_u32(ctx, G_WEIGHT_OWNER_PTR), self);
        }
        ctx->gpr[3] = ctx->gpr[0];
    } else {
        ctx->gpr[3] = 0;
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80081DAC PSO3_TItemType10_New (22 instructions). Allocates 0x200 bytes and constructs a TItemType10 (null when arg is null or alloc fails). */
void port_TItemType10_New(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = arg;
    if (arg) {
        u32 obj = guest_call(ctx, PSO3_Heap58B0_Alloc, 0x200);
        if (obj) obj = guest_call(ctx, PSO3_TItemType10_Ctor, obj, g_u32(ctx, G_WEIGHT_OWNER_PTR), arg);
        ctx->gpr[3] = obj;
    } else {
        ctx->gpr[3] = 0;
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80082244 PSO3_TItemTwinRecoilA_New (22 instructions). Allocates 0x228 bytes and constructs a TItemTwinRecoilA. */
void port_TItemTwinRecoilA_New(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (self == 0) {
        ctx->gpr[3] = 0;
    } else {
        u32 obj = guest_call(ctx, PSO3_Heap58B0_Alloc, 0x228);
        if (obj != 0) obj = guest_call(ctx, PSO3_TItemTwinRecoilA_Ctor, obj, g_u32(ctx, G_WEIGHT_OWNER_PTR), self);
        ctx->gpr[0] = obj;
        ctx->gpr[3] = obj;
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800893C0 PSO3_TItemDeployWeaponB_New (22 instructions). Allocates 0x208 bytes and constructs the object when arg is non-null. */
void port_TItemDeployWeaponB_New(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = arg;
    if (arg != 0) {
        u32 obj = guest_call(ctx, PSO3_Heap58B0_Alloc, 0x208);
        if (obj != 0) obj = guest_call(ctx, PSO3_TItemDeployWeaponB_Ctor, obj, g_u32(ctx, G_WEIGHT_OWNER_PTR), arg);
        ctx->gpr[3] = obj;
    } else {
        ctx->gpr[3] = 0;
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8008A0B8 PSO3_TItemType02_New (22 instructions). Allocates 0x204 bytes and constructs a TItemType02; 0 when arg is 0. */
void port_TItemType02_New(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = arg;
    if (arg) {
        u32 obj = guest_call(ctx, PSO3_Heap58B0_Alloc, 0x204);
        if (obj) obj = guest_call(ctx, PSO3_TItemType02_Ctor, obj, g_u32(ctx, G_WEIGHT_OWNER_PTR), arg);
        ctx->gpr[0] = obj;
        ctx->gpr[3] = obj;
    } else {
        ctx->gpr[3] = 0;
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8008AE78 PSO3_TItemType0A_New (22 instructions). Allocates 0x208 bytes and runs the constructor; returns 0 when self is null or allocation fails. */
void port_TItemType0A_New(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (self != 0) {
        u32 mem = guest_call(ctx, PSO3_Heap58B0_Alloc, 0x208);
        ctx->gpr[0] = mem;
        if (mem != 0) {
            ctx->gpr[0] = guest_call(ctx, PSO3_TItemType0A_Ctor, mem, g_u32(ctx, G_WEIGHT_OWNER_PTR), self);
        }
        ctx->gpr[3] = ctx->gpr[0];
    } else {
        ctx->gpr[3] = 0;
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800B9084 PSO3_TObjCardCityDoor_CreateVariant0 (20 instructions). Allocates 0xC0 bytes and constructs a card-city door with variant 0. */
void port_TObjCardCityDoor_CreateVariant0(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = arg;
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0xC0);
    if (obj) obj = guest_call(ctx, PSO3_TObjCardCityDoor_Ctor, obj, g_u32(ctx, G_WEIGHT_OWNER_PTR), arg, 0);
    ctx->gpr[0] = obj;
    ctx->gpr[3] = obj;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800F6B78 PSO3_NetRcv_41_GuildCardSearchResult (21 instructions). Copies and byte-swaps the packet, then calls the handler stored at self+0x10000-0x2388. */
void port_NetRcv_41_GuildCardSearchResult_a87(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0xE0);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Rec8_Copy_b_Thunk2, sp + 8);
    guest_call(ctx, PSO3_ByteSwapMultiAlt, sp + 8);
    const u32 base = self + 0x10000u; /* addis r3, r31, 1 */
    ctx->gpr[3] = base;
    const u32 method = g_u32(ctx, base - 0x2388u);
    ctx->gpr[12] = method;
    if (method != 0) {
        ctx->ctr = method;
        guest_call(ctx, method, sp + 8);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0xE0);
}

/** 80109C48 PSO3_QuestReader_ReadU16Alt2 (22 instructions). Looks up a handler in a table at 0x80453614 (8-byte entries), reads a u16 and a fetched byte, calls the handler. */
void port_QuestReader_ReadU16Alt2(CPUState* ctx) {
    const u32 index = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 entry = QVM_HANDLER_TABLE + index * 8;
    const u32 method = g_u32(ctx, entry + QVM_ENTRY_METHOD);
    ctx->gpr[31] = method;
    const u32 value = guest_call(ctx, PSO3_QuestReader_ReadU16, entry);
    ctx->gpr[30] = value;
    const u32 byte = guest_call(ctx, PSO3_QuestVM_FetchByte, value);
    ctx->gpr[12] = method;
    ctx->ctr = method;
    guest_call(ctx, method, value, byte);
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80109E4C PSO3_QuestReader_ReadU16Swapped (25 instructions). Fetches a byte, a swapped u32 and a u16, then calls the handler stored in the table entry selected by r3. */
void port_QuestReader_ReadU16Swapped(CPUState* ctx) {
    const u32 index = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 entry = QVM_HANDLER_TABLE + (index << 3);
    const u32 method = g_u32(ctx, entry + QVM_ENTRY_METHOD);
    ctx->gpr[31] = method;
    ctx->gpr[3] = entry;
    const u32 fetched_byte = guest_call(ctx, PSO3_QuestVM_FetchByte, entry);
    ctx->gpr[30] = fetched_byte;
    const u32 swapped = guest_call(ctx, PSO3_MoveAndByteSwap32_2, fetched_byte);
    ctx->gpr[29] = swapped;
    const u32 half = guest_call(ctx, PSO3_QuestReader_ReadU16, swapped);
    ctx->gpr[12] = method;
    ctx->ctr = method;
    guest_call(ctx, method, fetched_byte, swapped, half);
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80109EB0 PSO3_QuestReader_ReadU16Alt (25 instructions). Fetches two bytes and a u16, then calls the table handler at +4. */
void port_QuestReader_ReadU16Alt(CPUState* ctx) {
    const u32 index = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 entry = QVM_HANDLER_TABLE + (index << 3);
    ctx->gpr[4] = 0x80450000u; /* lis -0x7fbb */
    ctx->gpr[31] = g_u32(ctx, entry + QVM_ENTRY_METHOD);
    ctx->gpr[30] = guest_call(ctx, PSO3_QuestVM_FetchByte, entry, 0x80450000u);
    ctx->gpr[29] = guest_call(ctx, PSO3_QuestVM_FetchByte, ctx->gpr[30]);
    const u32 v16 = guest_call(ctx, PSO3_QuestReader_ReadU16, ctx->gpr[29]);
    const u32 method = ctx->gpr[31];
    ctx->gpr[12] = method; ctx->ctr = method;
    guest_call(ctx, method, ctx->gpr[30], ctx->gpr[29], v16);
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80109FFC PSO3_QuestReader_ReadSwap32 (22 instructions). Fetches a byte and a swapped u32, then calls the handler stored in the table entry selected by r3. */
void port_QuestReader_ReadSwap32(CPUState* ctx) {
    const u32 index = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 entry = QVM_HANDLER_TABLE + (index << 3);
    const u32 method = g_u32(ctx, entry + QVM_ENTRY_METHOD);
    ctx->gpr[31] = method;
    ctx->gpr[3] = entry;
    const u32 fetched_byte = guest_call(ctx, PSO3_QuestVM_FetchByte, entry);
    ctx->gpr[30] = fetched_byte;
    const u32 swapped = guest_call(ctx, PSO3_MoveAndByteSwap32_2, fetched_byte);
    ctx->gpr[12] = method;
    ctx->ctr = method;
    guest_call(ctx, method, fetched_byte, swapped);
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8010A054 PSO3_QuestReader_FetchByte_Thunk (22 instructions). Fetches two bytes, then calls the table handler at +4. */
void port_QuestReader_FetchByte_Thunk(CPUState* ctx) {
    const u32 index = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 entry = QVM_HANDLER_TABLE + (index << 3);
    ctx->gpr[4] = 0x80450000u; /* lis -0x7fbb */
    ctx->gpr[31] = g_u32(ctx, entry + QVM_ENTRY_METHOD);
    ctx->gpr[30] = guest_call(ctx, PSO3_QuestVM_FetchByte, entry, 0x80450000u);
    const u32 second = guest_call(ctx, PSO3_QuestVM_FetchByte, ctx->gpr[30]);
    const u32 method = ctx->gpr[31];
    ctx->gpr[12] = method; ctx->ctr = method;
    guest_call(ctx, method, ctx->gpr[30], second);
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8010D548 PSO3_TQuestFile_CreateAndLoad (20 instructions). Gets the map bin path, allocates 0x1A4 bytes and runs the load constructor; r3 is the last callee result. */
void port_TQuestFile_CreateAndLoad(CPUState* ctx) {
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 path = guest_call(ctx, PSO3_Scenario_GetMapBinPath);
    ctx->gpr[31] = path;
    if (path != 0) {
        u32 mem = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x1A4);
        if (mem != 0) {
            guest_call(ctx, PSO3_TQuestFile_CtorLoad, mem, g_u32(ctx, G_ADLINE_TREE_B), path, 1);
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80124E74 PSO3_Scene_GetCurrentSubAlt4 (20 instructions). Gets the current sub-scene into a stack pair; when valid calls the method stored at +4 of the pair on self+4. */
void port_Scene_GetCurrentSubAlt4(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    const s32 res = (s32)guest_call(ctx, PSO3_Scene_GetCurrentSubAlt, self, sp + 8);
    if (res >= 0) {
        const u32 method = g_u32(ctx, sp + SCENE_SUBPAIR_METHOD);
        ctx->gpr[12] = method;
        ctx->ctr = method;
        guest_call(ctx, method, self + 4);
    } else {
        ctx->gpr[3] = 0;
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80195258 PSO3_PlyMotionSet_Field_GetMotionBuf (20 instructions). Returns table base + ((arg5 + arg4 * virtual(+0x12C)) << 14). */
void port_PlyMotionSet_Field_GetMotionBuf(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = arg4;
    ctx->gpr[31] = arg5;
    u32 method = g_u32(ctx, g_u32(ctx, self + 8) + VT_SLOT_12C);
    ctx->gpr[12] = method;
    ctx->ctr = method;
    const u32 count = guest_call(ctx, method, self);
    const u32 prod = arg4 * count;
    const u32 base = g_u32(ctx, G_PLYMOTIONSET_BUF_BASE);
    ctx->gpr[0] = base;
    ctx->gpr[3] = base + ((arg5 + prod) << 14);
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80195A88 PSO3_PlyMotionData_CopyDir (20 instructions). Copies the chunk-file header into the directory buffer; 0 if the chunk count is >= 0x258. */
void port_PlyMotionData_CopyDir(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 count = guest_call(ctx, PSO3_RelChunkFile_GetChunkCount, g_u32(ctx, G_PLYMOTIONDATA_CHUNKFILE));
    /* Refuse a chunk file with 0x258 chunks or more; else copy its header into the directory buffer. */
    if ((s32)count >= 0x258) {
        ctx->gpr[3] = 0;
    } else {
        const u32 header = guest_call(ctx, PSO3_RelChunkFile_GetHeader, g_u32(ctx, G_PLYMOTIONDATA_CHUNKFILE));
        guest_call(ctx, SDK_memmove, g_u32(ctx, G_PLYMOTIONDATA_DIR_BUF), header, g_u32(ctx, G_PLYMOTIONDATA_DIR_SIZE));
        ctx->gpr[3] = 1;
    }
    port_frame_leave(ctx, 0x10);
}

/** 801F4144 PSO3_StageComp_SkyScene_Ctor (21 instructions). Runs the scene base ctor, sets the SkyScene vtable and calls vtable slot 0x28. */
void port_StageComp_SkyScene_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[5] = 0;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_StageComp_SceneBase_Ctor, self, ctx->gpr[4], 0);
    ctx->gpr[4] = 0x80470000u;
    const u32 vtable = SKYSCENE_VTABLE;
    g_w32(ctx, self + SCENE_VTABLE, vtable);
    const u32 method = g_u32(ctx, vtable + VT_SLOT_28);
    ctx->gpr[12] = method;
    ctx->ctr = method;
    guest_call(ctx, method, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801F5A20 PSO3_TCFigureBoma_Create (20 instructions). Allocates 0x54C bytes and constructs a Boma figure with (arg3, arg4); returns 0 on allocation failure. */
void port_TCFigureBoma_Create(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = a; ctx->gpr[31] = b;
    u32 mem = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x54C);
    ctx->gpr[0] = mem;
    if (mem != 0) ctx->gpr[0] = guest_call(ctx, PSO3_TCFigureBoma_Ctor, mem, a, b);
    ctx->gpr[3] = ctx->gpr[0];
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801F9BE4 PSO3_TCFigureDarkGunner_Create (20 instructions). Allocates 0x5C8 bytes and constructs a TCFigureDarkGunner (null if alloc fails). */
void port_TCFigureDarkGunner_Create(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = arg3;
    ctx->gpr[31] = arg4;
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x5C8);
    if (obj) obj = guest_call(ctx, PSO3_TCFigureDarkGunner_Ctor, obj, arg3, arg4);
    ctx->gpr[3] = obj;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802000B4 PSO3_TCFigureHumor_Create (20 instructions). Allocates 0x9A8 bytes and constructs a TCFigureHumor. */
void port_TCFigureHumor_Create(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = arg3;
    ctx->gpr[31] = arg4;
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x9A8);
    if (obj != 0) obj = guest_call(ctx, PSO3_TCFigureHumor_Ctor, obj, arg3, arg4);
    ctx->gpr[0] = obj;
    ctx->gpr[3] = obj;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80200F54 PSO3_TCFigureHumor_InitModel (21 instructions). Creates 10 PlayerEffModel objects (0x3C bytes each) for indices 0..9 with owner self. */
void port_TCFigureHumor_InitModel(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    for (u32 i = 0; i < 10; i++) {
        ctx->gpr[31] = i;
        u32 mem = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x3C);
        if (mem != 0) guest_call(ctx, PSO3_TPlayerEffModel_Ctor, mem, self, i);
    }
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80209244 PSO3_TCFigureWolf_Create (20 instructions). Allocates 0x544 bytes and runs the constructor. */
void port_TCFigureWolf_Create(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = arg3;
    ctx->gpr[31] = arg4;
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x544);
    if (obj != 0) obj = guest_call(ctx, PSO3_TCFigureWolf_Ctor, obj, arg3, arg4);
    ctx->gpr[3] = obj;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802270FC PSO3_SysInit_MapSetModTex_Init (20 instructions). Logs the file line, then loads the MapSetModTex PVM and walks the list. */
void port_SysInit_MapSetModTex_Init(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_DebugLog_FileLine, MAPSETMODTEX_LOG_FILELINE);
    guest_call(ctx, PSO3_psoLoadTexturePvmFile_Thunk, MAPSETMODTEX_LIST_A, MAPSETMODTEX_LIST_B);
    guest_call(ctx, PSO3_List_WalkNested, MAPSETMODTEX_LIST_A, MAPSETMODTEX_LIST_B);
    port_frame_leave(ctx, 0x10);
}

/* TCardMapData fields (named in readability round 3). */
enum {
    MAPPKT_COMPRESSED_MAP = 0x14,   /* start of the PRS-compressed map data in the received packet */
};

/** 8022ACDC PSO3_TCardMapData_LoadForBattle (22 instructions). Byte-swaps, validates the map data and reloads the state when not in a battle stage. */
void port_TCardMapData_LoadForBattle(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x5A30);
    ctx->gpr[31] = self;
    /* Byte-swap the map data, then validate it. */
    guest_call(ctx, PSO3_ByteSwap16And32_Alt16, self);
    guest_call(ctx, PSO3_TCardMapData_LoadAndValidate, self + MAPPKT_COMPRESSED_MAP);
    if (guest_call(ctx, PSO3_IsSlotIndexInvalid, ctx->gpr[3]) != 0) {
        if (guest_call(ctx, PSO3_Scene_IsInBattleStage_8022CDD4, ctx->gpr[3]) == 0)
            guest_call(ctx, PSO3_TCardMapData_LoadStateAndValidate, sp + 8, self + MAPPKT_COMPRESSED_MAP);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x5A30);
}

/** 80242058 PSO3_Card_ResetAttackStateViaThunk (21 instructions). Calls the reset thunk for each non-null entry of the 4-pointer array at self+0xE00. */
void port_Card_ResetAttackStateViaThunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[29] = self;
    for (u32 i = 0; i < 4; i++) {
        ctx->gpr[30] = i;
        ctx->gpr[31] = i * 4;
        const u32 entry = g_u32(ctx, self + i * 4 + CARDSRV_SLOTS);
        ctx->gpr[3] = entry;
        if (entry) guest_call(ctx, PSO3_Card_ResetAttackState_Thunk, entry);
    }
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80242118 PSO3_CardAbility_ApplyToAllSlots (21 instructions). Applies the owner/slot ability for each of the 4 non-null entries at self+0xE00. */
void port_CardAbility_ApplyToAllSlots(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    for (u32 i = 0; i < 4; i++) {
        ctx->gpr[30] = i;
        ctx->gpr[31] = i * 4;
        const u32 slot = g_u32(ctx, self + i * 4 + CARDSRV_SLOTS);
        ctx->gpr[0] = i * 4 + CARDSRV_SLOTS;
        ctx->gpr[3] = slot;
        if (slot != 0) guest_call(ctx, PSO3_CardAbility_ApplyToOwnerAndSlots, slot);
    }
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80255FF4 PSO3_StageComp_CreateFlashLight (24 instructions). Allocates a 0x4C flash light, constructs it, appends it to the global list and stores the list result via Set48; returns the object. */
void port_StageComp_CreateFlashLight(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    u32 obj = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x4C);
    ctx->gpr[31] = obj;
    if (obj != 0) {
        obj = guest_call(ctx, PSO3_StageComp_FlashLight_Ctor, obj, self);
        ctx->gpr[31] = obj;
    }
    const u32 node = guest_call(ctx, PSO3_List_AppendGlobal, obj);
    ctx->gpr[0] = node;
    guest_call(ctx, PSO3_Object_Set48, obj, node);
    ctx->gpr[3] = obj;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80258504 PSO3_TCardServerBase_Ctor (23 instructions). Base ctor, sets vtable and fields, resets and creates the server; returns self. */
void port_TCardServerBase_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TCardServerBase);
    g_w8(ctx, self + CARDSRV_STATE_BYTE, 0);
    g_w32(ctx, self, g_u32(ctx, G_CLASSNAME_TCARDSERVERBASE));
    g_w32(ctx, self + CARDSRV_WORD_3F0, 0);
    g_w32(ctx, self + CARDSRV_WORD_1C, 0);
    ctx->gpr[4] = 0;
    guest_call(ctx, PSO3_TCardServerBase_ResetAndCreateServer, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8028F608 PSO3_TCardEntryMenu_Dtor (25 instructions). Closes windows, clears select flags, runs the base dtor and frees when flag > 0. */
void port_TCardEntryMenu_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        const u32 vtable = CARDENTRYMENU_VTABLE;
        ctx->gpr[4] = G_CARDRULER_HI;
        g_w32(ctx, self + OBJ_VTABLE, vtable);
        guest_call(ctx, PSO3_TCardEntryMenu_CloseAllWindows, self, G_CARDRULER_HI);
        guest_call(ctx, PSO3_TCardEntryMenu_ClearAllPlayerSelectFlags, ctx->gpr[3], ctx->gpr[4]);
        guest_call(ctx, PSO3_TCCMenuSeqBase_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802AA12C PSO3_TCardEntryMenu_ClearAllPlayerSelectFlags (24 instructions). Clears slot flags 4, 8 and 0x10 for players 0..3, then builds the player select window. */
void port_TCardEntryMenu_ClearAllPlayerSelectFlags(CPUState* ctx) {
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    for (u32 i = 0; i < 4; i++) {
        ctx->gpr[31] = i;
        guest_call(ctx, PSO3_TCCMenuSeqBase_ClearPlayerSlotFlags, i, 4);
        guest_call(ctx, PSO3_TCCMenuSeqBase_ClearPlayerSlotFlags, i, 8);
        guest_call(ctx, PSO3_TCCMenuSeqBase_ClearPlayerSlotFlags, i, 0x10);
    }
    ctx->gpr[31] = 4;
    guest_call(ctx, PSO3_PlayerSelectWindow_Build, 0);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802C52C4 PSO3_Scene_IsCardBattle_Thunk2 (22 instructions). Returns 1 if DeckEdit lookup is non-null, or the mode at r13-0x440C is 2, or IsCardBattle is non-zero; else 0. */
void port_Scene_IsCardBattle_Thunk2(CPUState* ctx) {
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 result = 0;
    ctx->gpr[3] = 0;
    ctx->gpr[31] = 0;
    if (guest_call(ctx, PSO3_TCDeckEdit_Get5A44AndGlobal, 0) != 0) {
        result = 1;
    } else {
        ctx->gpr[0] = g_u32(ctx, G_STORY_MODE_WORD_EZ);
        if ((s32)ctx->gpr[0] == 2) result = 1;
        else if ((s32)guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C) != 0) result = 1;
    }
    ctx->gpr[31] = result;
    ctx->gpr[3] = result & 0xFF;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802CF8E0 PSO3_TCFigureCreature_CreateWithMotionAndAlloc (20 instructions). Allocates 0xF8 bytes and runs CreateWithMotion(mem, arg3, arg4); returns 0 on allocation failure. */
void port_TCFigureCreature_CreateWithMotionAndAlloc(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = a; ctx->gpr[31] = b;
    u32 mem = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0xF8);
    ctx->gpr[0] = mem;
    if (mem != 0) ctx->gpr[0] = guest_call(ctx, PSO3_TCFigureCreature_CreateWithMotion, mem, a, b);
    ctx->gpr[3] = ctx->gpr[0];
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802D2A88 PSO3_DeckID_GetIfBattleMode2 (22 instructions). In battle mode (and mode word not 2) returns DeckID_Get(0x2E or 0x2F), else 0. */
void port_DeckID_GetIfBattleMode2(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    if (guest_call(ctx, PSO3_Battle_Is440cEq2) == 0) {
        ctx->gpr[3] = 0;
    } else {
        const s32 mode = g_s32(ctx, G_STORY_SIDE_WORD);
        if (mode == 2) {
            ctx->gpr[3] = 0;
        } else {
            guest_call(ctx, PSO3_DeckID_Get, mode == 0 ? 0x2Eu : 0x2Fu);
        }
    }
    port_frame_leave(ctx, 0x10);
}

/** 802E0E50 PSO3_TCFigureDBoss_Create (20 instructions). Allocates 0x538 bytes and constructs a TCFigureDBoss (null if alloc fails). */
void port_TCFigureDBoss_Create(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = arg3;
    ctx->gpr[31] = arg4;
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x538);
    if (obj) obj = guest_call(ctx, PSO3_TCFigureDBoss_Ctor, obj, arg3, arg4);
    ctx->gpr[3] = obj;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802ED1E4 PSO3_PlyMotionSet_Battle_GetMotionBuf (20 instructions). Returns table base + ((arg5 + arg4 * virtual(+0x12C)) << 14). */
void port_PlyMotionSet_Battle_GetMotionBuf(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = arg4;
    ctx->gpr[31] = arg5;
    u32 method = g_u32(ctx, g_u32(ctx, self + 8) + VT_SLOT_12C);
    ctx->gpr[12] = method;
    ctx->ctr = method;
    const u32 count = guest_call(ctx, method, self);
    const u32 prod = arg4 * count;
    const u32 base = g_u32(ctx, SMALL_DATA(-0x3BD8));
    ctx->gpr[0] = base;
    ctx->gpr[3] = base + ((arg5 + prod) << 14);
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8030EDFC PSO3_AIChain_Load (21 instructions). Marks the old chain for delete, allocates 0x20 bytes, builds the new one and stores it in the global. */
void port_AIChain_Load(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 old = g_u32(ctx, G_COMBO_TABLE_OWNER);
    if (old != 0) guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, old);
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x20);
    if (obj != 0) obj = guest_call(ctx, PSO3_TAIChainFile_CtorLoad, obj, g_u32(ctx, G_WEIGHT_OWNER_PTR), AICHAIN_FILE_NAME);
    ctx->gpr[3] = obj;
    ctx->gpr[0] = obj;
    g_w32(ctx, G_COMBO_TABLE_OWNER, obj);
    port_frame_leave(ctx, 0x10);
}

/** 8030FA20 PSO3_TCShopGachaSequence_RollDailyBonus (20 instructions). Weighted-picks two daily-bonus values into globals. */
void port_TCShopGachaSequence_RollDailyBonus(CPUState* ctx) {
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 base = GACHA_DATA;
    ctx->gpr[31] = base;
    u32 r = guest_call(ctx, PSO3_TCShopGachaSequence_WeightedPick, base + GACHA_WEIGHTS_A);
    g_w32(ctx, G_GACHA_DAILY_BONUS_PICK, r);
    r = guest_call(ctx, PSO3_TCShopGachaSequence_WeightedPick, base + GACHA_WEIGHTS_B);
    const u32 table = base + GACHA_BONUS_VALUES;
    const u32 value = g_u32(ctx, table + (r << 2));
    ctx->gpr[3] = table;
    ctx->gpr[0] = value;
    g_w32(ctx, G_GACHA_DAILY_BONUS_VALUE, value);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8030FC18 PSO3_TCShopGachaSequence_BuildAllGachaPools (24 instructions). Allocates and clears the 0x80-byte pool array, then builds the 4 pools. */
void port_TCShopGachaSequence_BuildAllGachaPools(CPUState* ctx) {
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 mem = guest_call(ctx, PSO3_OperatorNew_800A5494, 0x80);
    g_w32(ctx, G_OPDEL_POINTER_8057E4B8, mem);
    guest_call(ctx, SDK_memset, mem, 0, 0x80);
    u32 pool = g_u32(ctx, G_OPDEL_POINTER_8057E4B8);
    ctx->gpr[30] = pool;
    for (u32 i = 0; i < 4; i++) {
        ctx->gpr[31] = i;
        guest_call(ctx, PSO3_TCShopGachaSequence_BuildGachaPool, pool, i);
        pool += GACHA_POOL_STRIDE;
        ctx->gpr[30] = pool;
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80311458 PSO3_TCShopGachaSequence_BuildPoolsAndRollBonus (22 instructions). Clears 4 words at 0x804F7150 and 3 globals, builds the gacha pools, rolls the daily bonus. */
void port_TCShopGachaSequence_BuildPoolsAndRollBonus(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* Clear the pool state, build the pools, then roll the daily bonus. */
    for (u32 i = 0; i < 4; i++) g_w32(ctx, GACHA_STATE_WORDS + i * 4, 0);
    ctx->gpr[0] = 0;
    g_w32(ctx, G_OPDEL_POINTER_8057E4B8, 0);
    g_w32(ctx, G_GACHA_DAILY_BONUS_PICK, 0);
    g_w32(ctx, G_GACHA_DAILY_BONUS_VALUE, 0);
    guest_call(ctx, PSO3_TCShopGachaSequence_BuildAllGachaPools);
    guest_call(ctx, PSO3_TCShopGachaSequence_RollDailyBonus);
    port_frame_leave(ctx, 0x10);
}
