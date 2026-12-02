/* Batch89 readable ports: 2026-11-10 recordings audit (pso_ep3_ports_batch89.md). */
#include "port.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }


/* Field offsets (prefix = class), stack slots (STK_) and constants used below. */
enum {
    OBJ_VTABLE          = 0x18,     /* -> the object's vtable (most game objects) */
    OBJ_VTABLE_C        = 0xC,      /* -> the vtable of the stage-component / map-folder objects */
    EQUIP_CONTROLLER    = 0xF0,     /* TItemEquip: -> the owning player's controller */
    EQUIP_CHILD         = 0x17C,    /* TItemEquip: -> child object deleted on unequip */
    FIVESHOT_NODE_IDS   = 0x200,    /* TItemFiveShotSpreadB: 5 model-node ids, 4 bytes each */
    DOOR_FLOAT_B0       = 0xB0,     /* TObjCardCityDoor: f32 set from the motion table */
    DOOR_ARG_BC         = 0xBC,     /* TObjCardCityDoor: ctor arg 6 */
    QCOL_FLAGS          = 0x30,     /* TObjQuestColALock: flag word */
    QCOL_VOLUMES        = 0xA4,     /* TObjQuestColALock: -> collision volume allocated in the ctor */
    NET_CONNECTED       = 0x3910,   /* network object: s32, nonzero when the connection is up */
    ANIMB_RGBA      = 0x1810,   /* StageComp_AnimModel: RGBA copied from the scene table */
    ANIMB_FRAME         = 0x1820,   /* StageComp_AnimModel: frame counter */
    ANIMB_TIMER         = 0x1824,   /* StageComp_AnimModel: fade timer */
    VT_5C               = 0x5C,     /* TItemEquip vtable slot called with arg 1 on unequip */
    VT_GET_EQUIP_SLOT   = 0x84,     /* item vtable: slot the item sits in (s8) */
    SCENE_RGBA_STRIDE   = 0x14,     /* bytes per entry of the scene colour table (id, rgba, ...) */
    SCENE_RGBA_END_ID   = 0x13,     /* scene id that terminates the colour-table search */
    MAPFOLDER_CHILDREN  = 0x1C,     /* TCMapFolder: 32 child pointers, 4 bytes each */
    MAPFOLDER_CHILD_NUM = 0x20,     /* TCMapFolder: number of child slots */
    SCENE_PROP_OBJ_A    = 0x14,     /* StageComp_Scene: first TObject */
    SCENE_PROP_OBJ_B    = 0x10,     /* StageComp_Scene: second TObject */
    SCENE_PROP_OBJ_SIZE = 0x1C,     /* sizeof(TObject) */
    DECK_ID_SHIFTED     = 0x04,     /* Deck: id << 8 */
    DECK_RNG            = 0x08,     /* Deck: -> the random source */
    DECK_SHUFFLE_ON     = 0x0C,     /* Deck: s8, shuffle enabled */
    DECK_FLAG_D         = 0x0D,     /* Deck: byte set to 1 by the ctor */
    DECK_COUNTER        = 0x10,     /* Deck: shuffle count / ctor copy index */
    DECK_SLOTS          = 0x14,     /* Deck: 31 slots of 8 bytes (u16 card id, +4 state) */
    DECK_SLOT_STATE     = 0x18,     /* Deck: slot state word (2 = drawn) */
    DECK_ORDER          = 0x10C,    /* Deck: s16 card order list */
    DECK_NEXT_POS       = 0x14C,    /* Deck: index of the next card to draw */
    CARDSRV_READY_FLAGS = 0xCDC,    /* TCardServer: 4 ready bytes, one per player */
    CARDSRV_PLAYERS     = 0xE00,    /* TCardServer: 4 player pointers */
    CARDSRV_NUM_PLAYERS = 4,
    PLAYER_FLAGS        = 0x248,    /* player object: flag word */
    FADE_OBJECT         = 0xC8,     /* -> the object UiFade_Start fades */
    FADE_FRAMES         = 0xA,
    TEXCTRL_PORTRAIT    = 0x24,     /* TCCPlayerTexCtrl: portrait texture object */
    TEXCTRL_BODY        = 0x28,     /* TCCPlayerTexCtrl: body texture object */
    TEXCTRL_FACE        = 0x2C,     /* TCCPlayerTexCtrl: face texture object */
    DBOSS_YAW           = 0x188,    /* TCFigureDBoss: angle handed to Vec3_RotateYConst */
    DBOSS_STATE_MOTION  = 6,        /* motion state that plays the footstep sound */
    SCENE_TABLE_ENTRIES = 0x12,
    QOP_PREFIX_PAGE1    = 0xF8,     /* quest opcode prefix: opcodes 0x100.. */
    QOP_PREFIX_PAGE2    = 0xF9,     /* quest opcode prefix: opcodes 0x200.. */
    QOP_PAGE1_BASE      = 0x100,
    QOP_PAGE2_BASE      = 0x200,
    EFFECT_REMAP_FIRST_ID = 0xAA,   /* effect ids >= this go through the remap table */
    FIVE_SHOTS          = 5,
    STK_REMAP_TABLE     = 0x8,      /* LoadEffectAndModel: 15-byte copy of the remap table */
    STK_SHOT_POS        = 0x8,      /* FireFiveShots: model-node position */
    STK_PKT             = 0x8,      /* GuildCardSearch: the 0x10-byte packet */
    PKT_SIZE            = 0x10,
    PKT_CMD_GUILD_SEARCH = 0x40,
    /* small-data (r13-relative) globals of the shop state, see SysInit_ShopState_Init */
    SD_SHOP_CLEARED     = -0x5164,  /* s32, cleared on init */
    SD_SHOP_SETTING_A   = -0x5170,  /* s32, clamped to 0..9 */
    SD_SHOP_SETTING_B   = -0x5168,  /* s32, clamped to 0..3 */
    SD_SHOP_SETTING_B_SRC = -0x59F8, /* s32, unclamped source of SD_SHOP_SETTING_B */
    SHOP_SETTING_A_MAX  = 9,
    SHOP_SETTING_B_MAX  = 3,
    /* PlyMotionSet */
    MOTIONSET_VTABLE    = 0x8,      /* PlyMotionSet: -> vtable */
    MOTIONSET_VT_LOADED = 0x38,     /* vtable slot called after a successful load */
    /* event record built on the stack by TCFigureHumor_EquipItemAndClearAlt */
    STK_EVT_REC         = 0x8,      /* 0x10+-byte card-event record (cleared by ClearCardEventData) */
    STK_EVT_KIND        = 0x8,      /* byte: arg4 */
    STK_EVT_ARG_B       = 0x9,      /* byte: arg5 */
    STK_EVT_ARG_C       = 0xA,      /* byte: arg6 */
    STK_EVT_FLAGS       = 0x18,     /* word: flags, set for kind 2 */
    EVT_KIND_FLAGGED    = 2,
    /* misc object fields */
    COLORHOLDER_COLOR   = 0x14,     /* object whose -> Color_Modulate object is at +0x14 */
    OWNERSYNC_RENDER_ON = 0xDC8,    /* TOwnerStateSync: s32, nonzero -> render the owner player */
    MAPFOLDER_DISABLED  = 0xB0,     /* TCMapFolder: word, nonzero -> skip rendering the children */
    MAPFOLDER_VT_RENDER = 0xC,      /* vtable slot 3: render a child */
    PANEL_CALLBACK_SLOT = 0xF8,     /* layout panel: embedded draw-callback holder */
    /* story flow scene ids (named after what the handlers do) */
    SCENE_RULE_MENU     = 0x14,
    SCENE_DECK_DRAFT    = 0x15,
    CARDMODE_RULE_MENU  = 0x14      /* mode id passed to CardMode_Change */
};
#define EVT_FLAGS_KIND2     0x28000012u /* flags word stored when the event kind is 2 */
#define I2D_EXP_WORD        0x43300000u /* high word of the 2^52 int-to-double conversion trick */
#define EFFECT_REMAP_TABLE  G_EFFECT_REMAP_TABLE /* 15 bytes: AA AB .. B8 (bytes 0xAA..0xB8) */
#define FIVESHOT_ARG_TABLE  G_FIVESHOT_ARG_TABLE /* s32 table: 0, 0x888, -0x888, 0x11C7, -0x11C7 */
#define QOPC_TABLE          G_QOP_TABLE /* quest opcode table, 8-byte entries (handler at +0) */
#define SCENE_RGBA_TABLE    G_SCENE_RGBA_TABLE /* scene colour table: 0x14-byte entries */
#define R2_F32_1_0          (GUEST_R2 - 0x39E4) /* f32 1.0 */
#define R2_F32_0_0          (GUEST_R2 - 0x39E8) /* f32 0.0 */
#define R2_F32_43_0         (GUEST_R2 - 0x3288) /* f32 43.0 */
#define SE_DBOSS_STEP       0x40008A14u

/** 80020634 PSO3_TCameraCtrl_CopyCameraState (10 instructions). Copies 48 bytes (6 word pairs) from the source at r4 to r3. */
void port_TCameraCtrl_CopyCameraState(CPUState* ctx) {
    const u32 dst = ctx->gpr[3], src = ctx->gpr[4];
    for (u32 i = 0; i < 6; i++) {
        const u32 a = g_u32(ctx, src + i * 8);
        const u32 b = g_u32(ctx, src + i * 8 + 4);
        g_w32(ctx, dst + i * 8, a);
        g_w32(ctx, dst + i * 8 + 4, b);
    }
}

/* TItemEquipBase fields (named in readability round 3). */
enum {
    ITEM_VT_ON_UNEQUIP = 0xB4,   /* vtable slot (item): unequip handler (self) */
};

/** 800666C0 PSO3_TItemEquipBase_Unequip (35 instructions). Unequips an item: clears equip state/flags, runs two vtable hooks, deletes children. */
void port_TItemEquipBase_Unequip(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* Only when a controller is attached: reset equip state, then run the unequip hooks. */
    if (g_u32(ctx, self + EQUIP_CONTROLLER) != 0) {
        guest_call(ctx, PSO3_TItem_SetEquipState, self, 1);
        guest_call(ctx, PSO3_TItem_ClearFlagsDC, self, 0x28);
        u32 method = g_u32(ctx, g_u32(ctx, self + OBJ_VTABLE) + VT_5C);
        ctx->gpr[12] = method; ctx->ctr = method;
        guest_call(ctx, method, self, 1);
        guest_call(ctx, PSO3_TItemEquipBase_RemovePendingEffects, self);
        method = g_u32(ctx, g_u32(ctx, self + OBJ_VTABLE) + ITEM_VT_ON_UNEQUIP);
        ctx->gpr[12] = method; ctx->ctr = method;
        guest_call(ctx, method, self);
        const u32 child = g_u32(ctx, self + EQUIP_CHILD);
        ctx->gpr[3] = child;
        if (child != 0) guest_call(ctx, PSO3_TObject_DeleteChildren_801348F0, child);
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/* TItem item vtable fields (named in readability round 3). */
enum {
    ITEM_VT_AFTER_UNEQUIP = 0xE8,   /* after-unequip hook (self); base is a nop (Ghidra NopSlot58) */
};

/** 8007B2CC PSO3_TItemEquipSub_OnUnequip (35 instructions). Virtual unequip: sync controller value, notify, clear object flags. */
void port_TItemEquipSub_OnUnequip(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    u32 method = g_u32(ctx, g_u32(ctx, self + OBJ_VTABLE) + VT_GET_EQUIP_SLOT);
    ctx->gpr[12] = method; ctx->ctr = method;
    u32 r3 = guest_call(ctx, method, self);
    const u32 r4 = (u32)(s32)(s8)r3;
    ctx->gpr[4] = r4;
    const u32 ctrl = g_u32(ctx, self + EQUIP_CONTROLLER);
    method = g_u32(ctx, g_u32(ctx, ctrl + OBJ_VTABLE) + 0x108);
    ctx->gpr[12] = method; ctx->ctr = method;
    r3 = guest_call(ctx, method, ctrl, r4);
    if (r3 == 0) {
        guest_call(ctx, PSO3_TObjPlayer_Controller_SetValueAndSync, g_u32(ctx, self + EQUIP_CONTROLLER), 0);
    }
    method = g_u32(ctx, g_u32(ctx, self + OBJ_VTABLE) + ITEM_VT_AFTER_UNEQUIP);
    ctx->gpr[12] = method; ctx->ctr = method;
    guest_call(ctx, method, self);
    guest_call(ctx, PSO3_TItemEquipBase_StatMod_GetOwnerSlotAlt, self);
    guest_call(ctx, PSO3_Object_Clear1c0, self, 0x03000000u);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/* TItem item vtable fields (named in readability round 3). */
enum {
    ITEM_VT_GET_RECORD_INDEX = 0xAC,   /* returns the record index byte for subtypes >= 0xAA */
};

/** 8007BA10 PSO3_TItemEquipSub_LoadEffectAndModel (39 instructions). Looks up an effect id (remapped through a 15-byte table for ids >= 0xAA), then creates the weapon effect. */
void port_TItemEquipSub_LoadEffectAndModel(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    u32 id = guest_call(ctx, PSO3_TObjFieldBase_GetU8_ED, self, arg4);
    u32 r4 = id;
    /* Ids >= 0xAA: ask the vtable method for an index and remap through the stack copy of the table. */
    if ((id & 0xFF) >= EFFECT_REMAP_FIRST_ID) {
        const u32 vt = g_u32(ctx, self + OBJ_VTABLE);
        const u32 tbl = EFFECT_REMAP_TABLE; /* lis -0x7fc1; addi -0x5770 */
        const u32 w0 = g_u32(ctx, tbl), w4 = g_u32(ctx, tbl + 4), w8 = g_u32(ctx, tbl + 8);
        const u32 h = g_u16(ctx, tbl + 0xC);
        const u32 b = g_u8(ctx, tbl + 0xE);
        const u32 method = g_u32(ctx, vt + ITEM_VT_GET_RECORD_INDEX);
        g_w32(ctx, sp + STK_REMAP_TABLE, w0);
        g_w32(ctx, sp + STK_REMAP_TABLE + 4, w4);
        g_w32(ctx, sp + STK_REMAP_TABLE + 8, w8);
        g_w16(ctx, sp + STK_REMAP_TABLE + 0xC, h);
        g_w8(ctx, sp + STK_REMAP_TABLE + 0xE, b);
        ctx->gpr[12] = method; ctx->ctr = method;
        const u32 r = guest_call(ctx, method, self, h, w8, w4, w0, tbl);
        r4 = g_u8(ctx, sp + STK_REMAP_TABLE + (r & 0xFF));
    }
    guest_call(ctx, PSO3_TItemEquipBase_LookupEffectId, self, r4);
    guest_call(ctx, PSO3_TItemEffectWeapon_Create, self);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 80088ABC PSO3_TItemFiveShotSpreadB_FireFiveShots (37 instructions). Fires five shots through the vtable method, spawning a particle on the first. */
void port_TItemFiveShotSpreadB_FireFiveShots(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[28] = self;
    ctx->gpr[30] = FIVESHOT_ARG_TABLE; /* lis -0x7fc1; addi -0x55f8 */
    ctx->gpr[29] = 0;
    ctx->gpr[31] = 0;
    do {
        guest_call(ctx, PSO3_TObj_GetModelNodePos_8007B54C, self, g_u32(ctx, self + FIVESHOT_NODE_IDS + ctx->gpr[31]), sp + STK_SHOT_POS);
        const u32 method = g_u32(ctx, g_u32(ctx, self + OBJ_VTABLE) + 0xCC);
        const u32 r6 = g_u32(ctx, ctx->gpr[30] + ctx->gpr[31]);
        ctx->gpr[12] = method; ctx->ctr = method;
        guest_call(ctx, method, self, sp + STK_SHOT_POS, ctx->gpr[29], r6, 1);
        if (ctx->gpr[29] == 0) guest_call(ctx, PSO3_Particle_Create_800348C4, sp + STK_SHOT_POS, 9);
        ctx->gpr[29]++;
        ctx->gpr[31] += 4;
    } while (ctx->gpr[29] != FIVE_SHOTS);
    ctx->gpr[28] = old28; ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x30);
}

/** 8009AB4C PSO3_TMainCursor_SetColor (8 instructions). Tail-style wrapper around PSO3_TParticleCtrl_CopyRgba. */
void port_TMainCursor_SetColor(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5], a6 = ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_TParticleCtrl_CopyRgba_80035654, a3, a4, a5, a6);
    port_frame_leave(ctx, 0x10);
}

/** 800B90D4 PSO3_TObjCardCityDoor_Ctor (40 instructions). Base ctor, vtable and fields, then a float from the door's motion table. */
void port_TObjCardCityDoor_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = arg6;
    ctx->gpr[30] = self;
    guest_call(ctx, PSO3_TObjCardCityDoor_CtorBase, self, arg4, arg5, G_CARDCITYDOOR_PARAMS /* lis -0x7fc1; addi -0x394c */);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjCardCityDoor);
    g_w32(ctx, self, g_u32(ctx, G_PTR_CLASSNAME_TOBJCARDCITYDOOR));
    g_w32(ctx, self + DOOR_ARG_BC, arg6);
    const u32 idx = guest_call(ctx, PSO3_TObjCardCityDoor_GetMotionIndex, self);
    const u32 tbl = g_u32(ctx, g_u32(ctx, G_CARD_CITY_MODEL_TABLE) + 0x434) + (idx << 3);
    const u32 val = g_u32(ctx, g_u32(ctx, tbl + 4) + 4) - 1;
    g_w32(ctx, sp + 8, I2D_EXP_WORD);
    g_w32(ctx, sp + 0xC, val);
    const double bias = read_f64(ctx, G_CARDCITYDOOR_BIAS_U32_F64 /* lis -0x7fc1; addi -0x38c8 */);
    ctx->fpr[1] = bias;
    set_fpr(ctx, 0, (float)(read_f64(ctx, sp + 8) - bias));
    write_f32(ctx, self + DOOR_FLOAT_B0, ctx->fpr[0]);
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/* TObjQuestColALock fields (named in readability round 3). */
enum {
    QCOL_VOLUME_Y_OFFSET = 0x6C,   /* f32 added to the first collision volume's y */
};

/** 800BF360 PSO3_TObjQuestColALock_Ctor (38 instructions). Constructs the quest-collision lock object and registers it. */
void port_TObjQuestColALock_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObjQuestColBase_Ctor, self);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjQuestColALock);
    g_w32(ctx, self, g_u32(ctx, G_PTR_CLASSNAME_TOBJQUESTCOLALOCK));
    guest_call(ctx, PSO3_TObjFieldBase_AllocVolumes, self, G_QUESTCOLALOCK_VOLUMES /* lis -0x7fc1; addi -0x30c4 */, 1);
    guest_call(ctx, PSO3_TObjFieldBase_SetVolumeFlags, self, 0, 0xF0);
    const u32 vol = g_u32(ctx, self + QCOL_VOLUMES);
    set_fpr(ctx, 0, g_f32(ctx, self + QCOL_VOLUME_Y_OFFSET));
    set_fpr(ctx, 1, g_f32(ctx, vol + 4));
    set_fpr(ctx, 0, (float)(ctx->fpr[1] + ctx->fpr[0]));
    write_f32(ctx, vol + 4, ctx->fpr[0]);
    guest_call(ctx, PSO3_TObjFieldBase_UpdateVolumeWorldPos, self);
    g_w32(ctx, self + QCOL_FLAGS, g_u32(ctx, self + QCOL_FLAGS) | 0x40000000u);
    guest_call(ctx, PSO3_TObjFieldBase_AssignIdAndRegister, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/* Net fields (named in readability round 3). */
enum {
    NET_VT_SEND = 0x28,   /* vtable slot: send(self, buf, len) */
};

/** 800F54D8 PSO3_Net_Snd40_GuildCardSearch (38 instructions). Builds and sends a 0x10-byte guild card search packet (cmd 0x40) when the connection flag is set. */
void port_Net_Snd40_GuildCardSearch_a89(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 old29 = ctx->gpr[29];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[29] = self; ctx->gpr[30] = arg4; ctx->gpr[31] = arg5;
    if (g_s32(ctx, self + NET_CONNECTED) != 0) {
        guest_call(ctx, PSO3_Nop_Thunk7, sp + STK_PKT);
        guest_call(ctx, SDK_memset, sp + STK_PKT, 0, PKT_SIZE);
        g_w8(ctx, sp + STK_PKT, PKT_CMD_GUILD_SEARCH);
        g_w16(ctx, sp + STK_PKT + 2, PKT_SIZE);
        guest_call(ctx, PSO3_Copy8Bytes, sp + STK_PKT + 4, arg4);
        g_w32(ctx, sp + STK_PKT + 0xC, arg5);
        guest_call(ctx, PSO3_ByteSwap16At2And32Alt15, sp + STK_PKT);
        const u32 method = g_u32(ctx, g_u32(ctx, self + OBJ_VTABLE) + NET_VT_SEND);
        ctx->gpr[12] = method; ctx->ctr = method;
        guest_call(ctx, method, self, sp + STK_PKT, PKT_SIZE);
    }
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x30);
}

/** 8010A404 PSO3_QuestVM_Run (36 instructions). Fetches opcodes (with 0xF8/0xF9 prefixes) and dispatches through the 8-byte-entry table until the stop flag is set. */
void port_QuestVM_Run(CPUState* ctx) {
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 table = QOPC_TABLE; /* lis -0x7fbb; addi 0x3614 */
    ctx->gpr[31] = table;
    g_w32(ctx, G_QOPC_VM_STATE, 0);
    while (g_u32(ctx, G_QOPC_VM_STATE) == 0) {
        /* Fetch the opcode byte; 0xF8/0xF9 select the second byte as an opcode on page 1 / 2. */
        u32 op = guest_call(ctx, PSO3_QuestVM_FetchByte) & 0xFF;
        if (op == QOP_PREFIX_PAGE2) op = (guest_call(ctx, PSO3_QuestVM_FetchByte) & 0xFF) + QOP_PAGE2_BASE;
        else if (op == QOP_PREFIX_PAGE1) op = (guest_call(ctx, PSO3_QuestVM_FetchByte) & 0xFF) + QOP_PAGE1_BASE;
        /* Dispatch through the 8-byte-entry handler table. */
        const u32 method = g_u32(ctx, table + (op << 3));
        ctx->gpr[3] = op;
        ctx->gpr[12] = method; ctx->ctr = method;
        guest_call(ctx, method, op);
    }
    ctx->gpr[3] = g_u32(ctx, G_QOPC_VM_STATE);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801235DC PSO3_SceneInit_CheckAbortedOrFindEntry (38 instructions). For 18 table entries finds the object entry unless aborted; returns 0 if aborted, else 1. */
void port_SceneInit_CheckAbortedOrFindEntry(CPUState* ctx) {
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = 0;
    do {
        if (guest_call(ctx, PSO3_TableA7d38_GetTriple, ctx->gpr[31], sp + 8) == 1 && (s32)g_u32(ctx, sp + 8) >= 0) {
            if (guest_call(ctx, PSO3_SceneInit_IsAborted) != 0) {
                ctx->gpr[3] = 0;
                ctx->gpr[31] = old31;
                port_frame_leave(ctx, 0x20);
                return;
            }
            guest_call(ctx, PSO3_Set_FindObjectEntry, ctx->gpr[31], g_u32(ctx, sp + 8), g_u32(ctx, sp + 0xC), g_u32(ctx, sp + 0x10));
        }
        ctx->gpr[31]++;
    } while ((s32)ctx->gpr[31] < SCENE_TABLE_ENTRIES);
    guest_call(ctx, PSO3_Global_OffsetViewportB, g_u32(ctx, G_SETDAT_OBJ_COUNTER) & 0xFFFF);
    g_w32(ctx, G_BATTLE_DEBUG_NAME_INDEX_B, g_u32(ctx, G_SETDAT_SET_COUNTER));
    guest_call(ctx, PSO3_Table_Sum18);
    ctx->gpr[3] = 1;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 8012DFC4 PSO3_SysInit_ShopState_Init (36 instructions). Clears shop globals and loads two clamped shop settings (0..9 and 0..3). */
void port_SysInit_ShopState_Init(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* Clear the shop-related globals. */
    guest_call(ctx, PSO3_TCardServerBase_ClearGlobal82c8);
    guest_call(ctx, PSO3_Mem_ZeroThunkI);
    guest_call(ctx, PSO3_Mem_ZeroThunkH);
    g_w32(ctx, SMALL_DATA(SD_SHOP_CLEARED), 0);
    /* Setting A: read it from the field object and clamp to 0..9. */
    const u32 setting_a = guest_call(ctx, PSO3_Object_Get4L, G_FIELD_POS_P3 /* lis -0x7fb7; addi 0x7980 */);
    g_w32(ctx, SMALL_DATA(SD_SHOP_SETTING_A), setting_a);
    if ((s32)setting_a < 0) g_w32(ctx, SMALL_DATA(SD_SHOP_SETTING_A), 0);
    if ((s32)g_u32(ctx, SMALL_DATA(SD_SHOP_SETTING_A)) > SHOP_SETTING_A_MAX) g_w32(ctx, SMALL_DATA(SD_SHOP_SETTING_A), SHOP_SETTING_A_MAX);
    /* Setting B: copy from its source global and clamp to 0..3; r0 keeps the clamped value like the original. */
    const u32 setting_b = g_u32(ctx, SMALL_DATA(SD_SHOP_SETTING_B_SRC));
    g_w32(ctx, SMALL_DATA(SD_SHOP_SETTING_B), setting_b);
    if ((s32)setting_b < 0) g_w32(ctx, SMALL_DATA(SD_SHOP_SETTING_B), 0);
    if ((s32)g_u32(ctx, SMALL_DATA(SD_SHOP_SETTING_B)) > SHOP_SETTING_B_MAX) g_w32(ctx, SMALL_DATA(SD_SHOP_SETTING_B), SHOP_SETTING_B_MAX);
    ctx->gpr[0] = g_u32(ctx, SMALL_DATA(SD_SHOP_SETTING_B)) > SHOP_SETTING_B_MAX ? SHOP_SETTING_B_MAX : g_u32(ctx, SMALL_DATA(SD_SHOP_SETTING_B));
    port_frame_leave(ctx, 0x10);
}

/** 8019545C PSO3_PlyMotionSet_Field_LoadPair (39 instructions). Loads a motion pair unless already equal; runs vtable hook on success. */
void port_PlyMotionSet_Field_LoadPair(CPUState* ctx) {
    const u32 self = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5], a6 = ctx->gpr[6];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    /* The original keeps its arguments in callee-saved registers. */
    ctx->gpr[30] = a5; ctx->gpr[31] = a6; ctx->gpr[29] = a4; ctx->gpr[28] = self;
    /* Already holding this pair: report success without reloading. */
    if (guest_call(ctx, PSO3_TMotionGetterTable_EqualsPair, self, a5, a6) != 0) {
        ctx->gpr[3] = 1;
    } else {
        /* Remember the pair, load the motions, and notify through the vtable when loading worked. */
        guest_call(ctx, PSO3_Field_Store_Thunk, self, a5);
        guest_call(ctx, PSO3_TMotionGetterTable_SetField4, self, a6);
        const u32 res = guest_call(ctx, PSO3_PlyMotionSet_LoadMotions, self, a4, a5, a6);
        ctx->gpr[31] = res;
        if (res != 0) {
            const u32 method = g_u32(ctx, g_u32(ctx, self + MOTIONSET_VTABLE) + MOTIONSET_VT_LOADED);
            ctx->gpr[12] = method; ctx->ctr = method;
            guest_call(ctx, method, self);
        }
        ctx->gpr[3] = res;
    }
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 801B4C64 PSO3_SysInit_AdTitleTex_TermPair (11 instructions). Terminates the GC and plain ad-title textures and clears the global at -0x4bd0(r13). */
void port_SysInit_AdTitleTex_TermPair(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_SysInit_AdTitleTexGC_Term);
    guest_call(ctx, PSO3_SysInit_AdTitleTex_Term);
    g_w32(ctx, G_DIAL_INSTANCE, 0);
    port_frame_leave(ctx, 0x10);
}

/** 801B4C90 PSO3_SysInit_AdTitleTex_InitPair (11 instructions). Clears a small-data flag and runs the two AdTitleTex inits. */
void port_SysInit_AdTitleTex_InitPair(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    g_w32(ctx, G_DIAL_INSTANCE, 0);
    guest_call(ctx, PSO3_SysInit_AdTitleTex_Init);
    guest_call(ctx, PSO3_SysInit_AdTitleTexGC_Init);
    port_frame_leave(ctx, 0x10);
}

/** 801B54A4 PSO3_TAdAgreementBaseGC_GetDrawLineCtrl (9 instructions). Returns the TAdDrawLineCtrl singleton. */
void port_TAdAgreementBaseGC_GetDrawLineCtrl(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_TAdDrawLineCtrl_GetInstance);
    port_frame_leave(ctx, 0x10);
}

/** 801D4D5C PSO3_TPlyPhotonChair_ParticleDrawCallback (11 instructions). Calls PSO3_TParticleCtrl_CopyRgba with the first two arguments swapped. */
void port_TPlyPhotonChair_ParticleDrawCallback(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[0] = a3;
    guest_call(ctx, PSO3_TParticleCtrl_CopyRgba_80035654, a4, a3, a5);
    port_frame_leave(ctx, 0x10);
}

/** 801DD10C PSO3_StageComp_AnimModel_Ctor (40 instructions). Constructs the base, sets vtable, builds height grid, copies the scene's RGBA from the table. */
void port_StageComp_AnimModel_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    guest_call(ctx, PSO3_StageComp_AnimBase_Ctor, self);
    g_w32(ctx, self + OBJ_VTABLE_C, G_STAGECOMP_ANIMMODEL_VTABLE /* lis -0x7fb9; addi -0x3448 */);
    g_w32(ctx, self + ANIMB_FRAME, 0);
    g_w32(ctx, self + ANIMB_TIMER, 0);
    guest_call(ctx, PSO3_BoardMesh_BuildHeightGrid, self);
    g_w32(ctx, self + 0x1828, 0);
    u32 entry = SCENE_RGBA_TABLE /* lis -0x7fb9; addi -0x3508 */;
    ctx->gpr[31] = entry;
    for (;;) {
        /* Search the scene colour table for the current scene id (stops at the end marker). */
        const u32 key = g_u32(ctx, entry);
        ctx->gpr[0] = key;
        if ((s32)key == SCENE_RGBA_END_ID) break;
        const u32 id = guest_call(ctx, PSO3_Scene_GetCurrentId_802304C4);
        if ((s32)g_u32(ctx, entry) == (s32)id) break;
        entry += SCENE_RGBA_STRIDE;
        ctx->gpr[31] = entry;
    }
    guest_call(ctx, PSO3_TParticleCtrl_CopyRgba_80035654, self + ANIMB_RGBA, entry + 4);
    g_w32(ctx, self + 8, g_u32(ctx, self + 8) | 1);
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801DF878 PSO3_TCMapFolder_RenderFlaggedChildren (38 instructions). Calls vtable slot 3 on each of the 32 flagged children when the folder is selectable. */
void port_TCMapFolder_RenderFlaggedChildren(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[28] = self;
    if (g_u32(ctx, self + MAPFOLDER_DISABLED) == 0) {
        guest_call(ctx, PSO3_Stub_NoOp);
        /* Selectable folder: render every non-null child whose flag bit 0 is set. */
        if (guest_call(ctx, PSO3_TCMapFolder_IsSelectable_801DF6F4, self)) {
            for (u32 i = 0; (s32)i < MAPFOLDER_CHILD_NUM; i++) {
                const u32 off = i * 4 + MAPFOLDER_CHILDREN;
                ctx->gpr[29] = i;
                ctx->gpr[31] = i * 4;
                ctx->gpr[30] = off;
                const u32 child = g_u32(ctx, self + off);
                if (child == 0) continue;
                if ((guest_call(ctx, PSO3_Object_Get8B, child) & 1) == 0) continue;
                const u32 obj = g_u32(ctx, self + off);
                const u32 vt = g_u32(ctx, obj + OBJ_VTABLE_C);
                const u32 method = g_u32(ctx, vt + MAPFOLDER_VT_RENDER);
                ctx->gpr[12] = method;
                ctx->ctr = method;
                guest_call(ctx, method, obj);
                guest_call(ctx, PSO3_Stub_NoOp);
            }
        }
        guest_call(ctx, PSO3_Stub_NoOp);
    }
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 801E538C PSO3_Color_Modulate_Thunk2 (9 instructions). Calls PSO3_Color_Modulate with the object at self+0x14. */
void port_Color_Modulate_Thunk2(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Color_Modulate_80228548, g_u32(ctx, self + COLORHOLDER_COLOR));
    port_frame_leave(ctx, 0x10);
}

/** 801F4410 PSO3_StageComp_Scene_Ctor (39 instructions). Constructs the base prop, sets the vtable, allocates two TObjects, runs the vtable init and bumps a counter. */
void port_StageComp_Scene_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_StageComp_Prop_Ctor, self);
    g_w32(ctx, self + OBJ_VTABLE_C, G_VTABLE_SCENEBASE /* lis -0x7fb9; addi -0x1fd8 */);
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, SCENE_PROP_OBJ_SIZE);
    if (obj != 0) obj = guest_call(ctx, PSO3_TObject_Ctor_80134A60, obj, 0);
    g_w32(ctx, self + SCENE_PROP_OBJ_A, obj);
    obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, SCENE_PROP_OBJ_SIZE);
    if (obj != 0) obj = guest_call(ctx, PSO3_TObject_Ctor_80134A60, obj, 0);
    g_w32(ctx, self + SCENE_PROP_OBJ_B, obj);
    const u32 method = g_u32(ctx, g_u32(ctx, self + OBJ_VTABLE_C) + 0x28);
    ctx->gpr[12] = method; ctx->ctr = method;
    guest_call(ctx, method, self);
    const u32 count = g_u32(ctx, G_SCENEBASE_INSTANCE_COUNT);
    ctx->gpr[4] = count;
    ctx->gpr[0] = count + 1;
    g_w32(ctx, G_SCENEBASE_INSTANCE_COUNT, count + 1);
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801F4A6C PSO3_TCFigureHumor_EquipItemAndClearAlt (37 instructions). Equips an item from a card-event record, or uses an item slot when a slot index is negative. */
void port_TCFigureHumor_EquipItemAndClearAlt(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6], arg7 = ctx->gpr[7];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    ctx->gpr[27] = self;
    ctx->gpr[28] = arg4;
    ctx->gpr[29] = arg5;
    ctx->gpr[30] = arg6;
    ctx->gpr[31] = arg7;
    if ((s16)arg5 >= 0 && (s16)arg6 >= 0) {
        /* Both indices valid: build a card-event record on the stack and equip from it. */
        guest_call(ctx, PSO3_ClearCardEventData, sp + STK_EVT_REC);
        g_w8(ctx, sp + STK_EVT_KIND, arg4);
        g_w8(ctx, sp + STK_EVT_ARG_B, arg5);
        g_w8(ctx, sp + STK_EVT_ARG_C, arg6);
        if ((s16)arg4 == EVT_KIND_FLAGGED) g_w32(ctx, sp + STK_EVT_FLAGS, EVT_FLAGS_KIND2 /* lis 0x2800; addi 0x12 */);
        guest_call(ctx, PSO3_TCFigureHumor_EquipItem, self, sp + STK_EVT_REC, arg7);
    } else {
        /* A negative index means: use the item slot given in arg4 instead. */
        guest_call(ctx, PSO3_TObjPlayer_UseItemFromSlot, self, arg4);
    }
    ctx->gpr[27] = saved_r27;
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x40);
}

/** 801F4B78 PSO3_TOwnerStateSync_Render2 (11 instructions). Calls TObjPlayer_Render2 when the flag at +0xDC8 is set. */
void port_TOwnerStateSync_Render2(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* Only render the owner player while the sync flag is set. */
    if (g_s32(ctx, self + OWNERSYNC_RENDER_ON) != 0) guest_call(ctx, PSO3_TObjPlayer_Render2, self);
    port_frame_leave(ctx, 0x10);
}

/** 8021547C PSO3_TCAeFrmOneLine_Render (8 instructions). Forwards to TCAeFrm_Render. */
void port_TCAeFrmOneLine_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* Shared TCAeFrm render: this frame type adds nothing of its own. */
    guest_call(ctx, PSO3_TCAeFrm_Render_8021DEB0, self);
    port_frame_leave(ctx, 0x10);
}

/** 80215CCC PSO3_TCAeFrmPlayer_Render (8 instructions). Forwards to TCAeFrm_Render. */
void port_TCAeFrmPlayer_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* Shared TCAeFrm render: this frame type adds nothing of its own. */
    guest_call(ctx, PSO3_TCAeFrm_Render_8021DEB0, self, arg4, arg5, arg6);
    port_frame_leave(ctx, 0x10);
}

/** 80216450 PSO3_TCAeLayWinLose_Render (8 instructions). Tail-calls PSO3_TCAeFrm_Render. */
void port_TCAeLayWinLose_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* Shared TCAeFrm render: this frame type adds nothing of its own. */
    guest_call(ctx, PSO3_TCAeFrm_Render_8021DEB0, self, arg4, arg5);
    port_frame_leave(ctx, 0x10);
}

/** 80224D04 PSO3_LayoutElem_SetDrawCallback_Thunk12 (13 instructions). Packs two bytes into r6 and tail-calls SetDrawCallback with callback 0x802233BC. */
void port_LayoutElem_SetDrawCallback_Thunk12(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* Pack the two low bytes of arg5/arg6 into one parameter word. */
    const u32 packed = (arg6 & 0xFFu) | ((arg5 << 8) & 0xFF00u);
    ctx->gpr[7] = 0x80220000u; /* lis -0x7fde, left in r7 by the original */
    ctx->gpr[0] = arg5;
    guest_call(ctx, PSO3_LayoutElem_SetDrawCallback_8024EF14, arg3, arg4, PSO3_LayoutElem_DrawTextCountRatio /* lis -0x7fde; addi 0x33bc */, packed);
    port_frame_leave(ctx, 0x10);
}

/** 80224DE8 PSO3_LayoutElem_SetDrawCallback_Thunk6 (11 instructions). Calls SetDrawCallback with callback 0x80223D80 and the old r5 moved to r6. */
void port_LayoutElem_SetDrawCallback_Thunk6(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* Register the card-draw callback; arg5 becomes its parameter. */
    guest_call(ctx, PSO3_LayoutElem_SetDrawCallback_8024EF14, self, arg4, PSO3_CardDraw_DrawCardWithGlyphAlt /* lis -0x7fde; addi 0x3d80 */, arg5, 0x80220000u /* r7 = lis -0x7fde */);
    port_frame_leave(ctx, 0x10);
}

/** 80224E14 PSO3_LayoutElem_SetDrawCallback_Thunk5 (11 instructions). Calls SetDrawCallback with a fixed callback 0x80224044 and the old arg5 moved to arg6. */
void port_LayoutElem_SetDrawCallback_Thunk5(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[7] = 0x80220000u /* lis -0x7fde, left in r7 by the original */;
    /* Register the alt card-draw callback; arg5 becomes its parameter. */
    guest_call(ctx, PSO3_LayoutElem_SetDrawCallback_8024EF14, self, arg4, PSO3_CardDraw_DrawCardWithGlyphAlt2 /* lis -0x7fde; addi 0x4044 */, arg5);
    port_frame_leave(ctx, 0x10);
}

/** 80224EA8 PSO3_LayoutElem_SetDrawCallback_Thunk11 (13 instructions). Calls SetDrawCallback with callback 0x802253F4 and r6 = arg5 | (arg6 << 28). */
void port_LayoutElem_SetDrawCallback_Thunk11(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* Register the timeline draw callback; its parameter packs arg6 into the top 4 bits above arg5. */
    guest_call(ctx, PSO3_LayoutElem_SetDrawCallback_8024EF14, self, arg4, PSO3_AeTimeline_DrawNodeWithParticle /* lis -0x7fde; addi 0x53f4 */, arg5 | (arg6 << 28), 0x80220000u /* r7 = lis -0x7fde */, arg5);
    port_frame_leave(ctx, 0x10);
}

/** 80235DF8 PSO3_Deck_DrawCard (35 instructions). Draws the next card of the deck (rebuilding the order if empty); returns its id or -1. */
void port_Deck_DrawCard(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    if (guest_call(ctx, PSO3_Deck_CountRemaining, self) == 0) guest_call(ctx, PSO3_Deck_RebuildOrder, self);
    if (guest_call(ctx, PSO3_Deck_CountRemaining, self) == 0) {
        ctx->gpr[3] = 0xFFFFFFFFu;
    } else {
        /* Take the card at the next position, advance it and mark its slot as drawn (state 2). */
        const u32 pos = g_u32(ctx, self + DECK_NEXT_POS);
        g_w32(ctx, self + DECK_NEXT_POS, pos + 1);
        const u32 card = (u32)(s32)g_s16(ctx, self + pos * 2 + DECK_ORDER);
        ctx->gpr[31] = card;
        const u32 slot = guest_call(ctx, PSO3_CardHandle_GetSlotIndex, self, card);
        g_w32(ctx, self + (slot << 3) + DECK_SLOT_STATE, 2);
        ctx->gpr[3] = card;
    }
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80235E84 PSO3_Deck_ShuffleOrder (39 instructions). Swaps random pairs of the remaining cards, repeated by the shuffle count at +0x10 (only when the byte at +0xC is nonzero). */
void port_Deck_ShuffleOrder(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[28] = self;
    if (g_s8(ctx, self + DECK_SHUFFLE_ON) != 0) {
        const u32 remaining = guest_call(ctx, PSO3_Deck_CountRemaining, self);
        ctx->gpr[31] = remaining;
        u32 i = 0;
        ctx->gpr[30] = i;
        while ((s32)i < (s32)g_u32(ctx, self + DECK_COUNTER)) {
            u32 r = guest_call(ctx, PSO3_RandBelow_80240B18, g_u32(ctx, self + DECK_RNG), remaining);
            const u32 idxA = g_u32(ctx, self + DECK_NEXT_POS) + r;
            ctx->gpr[29] = idxA;
            r = guest_call(ctx, PSO3_RandBelow_80240B18, g_u32(ctx, self + DECK_RNG), remaining);
            const u32 offA = idxA * 2 + DECK_ORDER;
            i++;
            ctx->gpr[30] = i;
            const u32 idxB = g_u32(ctx, self + DECK_NEXT_POS) + r;
            const u32 valA = (u32)(s32)g_s16(ctx, self + offA);
            const u32 offB = idxB * 2 + DECK_ORDER;
            const u32 valB = (u32)(s32)g_s16(ctx, self + offB);
            g_w16(ctx, self + offA, valB);
            g_w16(ctx, self + offB, valA);
            ctx->gpr[3] = offB;
            ctx->gpr[0] = valB;
            ctx->gpr[5] = valA;
            ctx->gpr[4] = offA;
        }
    }
    ctx->gpr[28] = old28; ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 802360F8 PSO3_Deck_Ctor (36 instructions). Initialises the deck header, copies 31 halfwords from the table at r5 into 8-byte slots, then makes the card handles. */
void port_Deck_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], table = ctx->gpr[5], arg6 = ctx->gpr[6];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    g_w16(ctx, self, (u16)arg4);
    g_w32(ctx, self + DECK_ID_SHIFTED, (u32)((s32)(s16)arg4 << 8));
    g_w32(ctx, self + DECK_RNG, arg6);
    g_w32(ctx, self + DECK_COUNTER, 0);
    while ((s32)g_u32(ctx, self + DECK_COUNTER) < 0x1F /* 31 slots */) {
        const u32 i = g_u32(ctx, self + DECK_COUNTER);
        const s16 v = g_s16(ctx, table + i * 2);
        g_w16(ctx, self + i * 8 + DECK_SLOTS, (u16)v);
        g_w32(ctx, self + DECK_COUNTER, g_u32(ctx, self + DECK_COUNTER) + 1);
    }
    g_w8(ctx, self + DECK_SHUFFLE_ON, 1);
    g_w8(ctx, self + DECK_FLAG_D, 1);
    guest_call(ctx, PSO3_Deck_MakeCardHandle_Thunk, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80240C58 PSO3_TCardServer_ClearPlayerReadyFlags (38 instructions). Zeroes the 4 ready bytes at +0xCDC and clears flag bits of each player, publishing state. */
void port_TCardServer_ClearPlayerReadyFlags(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    for (u32 i = 0; i < CARDSRV_NUM_PLAYERS; i++) g_w8(ctx, self + CARDSRV_READY_FLAGS + i, 0);
    ctx->gpr[3] = 0;
    ctx->gpr[4] = 4;
    for (u32 i = 0; i < CARDSRV_NUM_PLAYERS; i++) {
        ctx->gpr[30] = i; ctx->gpr[31] = i * 4;
        u32 p = g_u32(ctx, self + CARDSRV_PLAYERS + i * 4);
        ctx->gpr[3] = p;
        if (p != 0) {
            g_w32(ctx, p + PLAYER_FLAGS, g_u32(ctx, p + PLAYER_FLAGS) & 0xFFFFFFFEu);
            p = g_u32(ctx, self + CARDSRV_PLAYERS + i * 4);
            g_w32(ctx, p + PLAYER_FLAGS, g_u32(ctx, p + PLAYER_FLAGS) & ~0x2000u);
            p = g_u32(ctx, self + CARDSRV_PLAYERS + i * 4);
            guest_call(ctx, PSO3_Player_PublishState_8023BD98, p, 0);
        }
    }
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 802566EC PSO3_TCAeFrmTaisenShikou_Render (8 instructions). Forwards to PSO3_TCAeFrm_Render with unchanged arguments. */
void port_TCAeFrmTaisenShikou_Render(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* Shared TCAeFrm render: this frame type adds nothing of its own. */
    guest_call(ctx, PSO3_TCAeFrm_Render_8021DEB0, arg3, arg4, arg5, arg6);
    port_frame_leave(ctx, 0x10);
}

/** 80263674 PSO3_TCAeLayEPanel_Render (8 instructions). Wrapper around PSO3_TCAeFrm_Render. */
void port_TCAeLayEPanel_Render(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5], a6 = ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* Shared TCAeFrm render: this frame type adds nothing of its own. */
    guest_call(ctx, PSO3_TCAeFrm_Render_8021DEB0, a3, a4, a5, a6);
    port_frame_leave(ctx, 0x10);
}

/** 802679A0 PSO3_LayoutElem_SetDrawCallbackViaThunk13 (13 instructions). Calls Thunk13(arg4, arg5, self + 0xF8). */
void port_LayoutElem_SetDrawCallbackViaThunk13(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* Hand the embedded callback holder to Thunk13 (r7/r0 mirror the original's leftovers). */
    ctx->gpr[7] = self;
    ctx->gpr[0] = arg5;
    guest_call(ctx, PSO3_LayoutElem_SetDrawCallback_Thunk13_802F98C8, arg4, arg5, self + PANEL_CALLBACK_SLOT);
    port_frame_leave(ctx, 0x10);
}

/** 8027993C PSO3_TCAeLayModeTimer_Render (8 instructions). Forwards to TCAeFrm_Render. */
void port_TCAeLayModeTimer_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* Shared TCAeFrm render: this frame type adds nothing of its own. */
    guest_call(ctx, PSO3_TCAeFrm_Render_8021DEB0, self);
    port_frame_leave(ctx, 0x10);
}

/** 802913F0 PSO3_Story_RunChapterFlow (38 instructions). Dispatches on the current scene id (0x14 / 0x15) to start a battle, advance the story map or save and exit card mode. */
void port_Story_RunChapterFlow(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const s32 scene = (s32)guest_call(ctx, PSO3_Scene_GetCurrentId_802304C4);
    if (scene == SCENE_RULE_MENU) {
        /* Rule menu: start the battle in battle mode, otherwise record the battle state. */
        if (guest_call(ctx, PSO3_Scenario_GetCurrentIfBattleMode2Alt3, ctx->gpr[3]) != 0) {
            guest_call(ctx, PSO3_RuleMenu_StartBattle, ctx->gpr[3]);
        } else {
            guest_call(ctx, PSO3_TCardDemo_RecordBattleStateThunk, ctx->gpr[3]);
        }
    } else if (scene == SCENE_DECK_DRAFT) {
        /* Deck draft: add the drafted card, then either continue the story or save and leave card mode. */
        guest_call(ctx, PSO3_DeckCard_AddFromDraft, ctx->gpr[3]);
        if (guest_call(ctx, PSO3_Scenario_GetCurrentIfBattleMode2Alt3, ctx->gpr[3]) != 0) {
            guest_call(ctx, PSO3_Scenario_GetCurrentIfBattleMode2, ctx->gpr[3]);
            guest_call(ctx, PSO3_Global_StoreObject2eb0, ctx->gpr[3]);
            guest_call(ctx, PSO3_Story_TryAdvanceMap, ctx->gpr[3]);
            if (guest_call(ctx, PSO3_Scenario_HasMapBinForScene, ctx->gpr[3]) != 0) {
                guest_call(ctx, PSO3_CardMode_Change, CARDMODE_RULE_MENU);
            } else {
                guest_call(ctx, PSO3_TLobby_CreateLocalCardServer, ctx->gpr[3]);
                guest_call(ctx, PSO3_RuleMenu_StartBattle, ctx->gpr[3]);
            }
        } else {
            guest_call(ctx, PSO3_Save_WriteAll, ctx->gpr[3]);
            guest_call(ctx, PSO3_CharSave_RunBlocking, ctx->gpr[3]);
            guest_call(ctx, PSO3_CardMode_ExitCardGame, ctx->gpr[3]);
        }
    }
    port_frame_leave(ctx, 0x10);
}

/** 802915AC PSO3_UiFade_Start_ThunkB (11 instructions). Starts a fade (0, 10) on the object at self+0xC8. */
void port_UiFade_Start_ThunkB(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_UiFade_Start, g_u32(ctx, self + FADE_OBJECT), 0, FADE_FRAMES);
    port_frame_leave(ctx, 0x10);
}

/** 802915D8 PSO3_UiFade_Start_ThunkA (11 instructions). Starts the fade of the object stored at +0xC8 with parameters 1 and 10. */
void port_UiFade_Start_ThunkA(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[4] = 1; ctx->gpr[5] = 0xA;
    guest_call(ctx, PSO3_UiFade_Start, g_u32(ctx, self + FADE_OBJECT), 1, FADE_FRAMES);
    port_frame_leave(ctx, 0x10);
}

/** 8029716C PSO3_TCAeFrmNext_Render (8 instructions). Forwards to TCAeFrm_Render. */
void port_TCAeFrmNext_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* Shared TCAeFrm render: this frame type adds nothing of its own. */
    guest_call(ctx, PSO3_TCAeFrm_Render_8021DEB0, self, arg4, arg5, arg6);
    port_frame_leave(ctx, 0x10);
}

/* TCCAdObjChrPlayer fields (named in readability round 3). */
enum {
    P97_CHR_PARAM = 0x108,   /* s32 seat/player index of the panel (picks the pose slot) */
    CHRPLAYER_CARD_ID = 0x12C,   /* s32 card id the panel shows (mode 7; 0 otherwise) */
};

/** 802A6698 PSO3_TCCAdObjChrPlayer_InitMotionAndCtor (36 instructions). Runs TObjMotion ctor, sets vtable/fields/scale floats, then TCCAdObjChrPlayer_Ctor; returns self. */
void port_TCCAdObjChrPlayer_InitMotionAndCtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6];
    const u32 arg7 = ctx->gpr[7], arg8 = ctx->gpr[8], arg9 = ctx->gpr[9];
    const u32 old26 = ctx->gpr[26], old27 = ctx->gpr[27], old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[26] = self;
    ctx->gpr[27] = arg5;
    ctx->gpr[28] = arg6;
    ctx->gpr[29] = arg7;
    ctx->gpr[30] = arg8;
    ctx->gpr[31] = arg9;
    guest_call(ctx, PSO3_TObjMotion_Ctor, self, arg4, arg5, arg6, arg7, arg8, arg9);
    float f0 = g_f32(ctx, R2_F32_1_0);
    set_fpr(ctx, 0, f0);
    g_w32(ctx, self + OBJ_VTABLE, 0x8047FF74u /* lis -0x7fb8; addi -0x8c */);
    g_w32(ctx, self + 0x10C, arg8);
    g_w32(ctx, self + P97_CHR_PARAM, arg7);
    g_w32(ctx, self + 0x128, 0);
    write_f32(ctx, self + 0x124, f0);
    write_f32(ctx, self + 0x120, f0);
    write_f32(ctx, self + 0x11C, f0);
    if (arg6 == 0) {
        f0 = g_f32(ctx, R2_F32_0_0);
        set_fpr(ctx, 0, f0);
    }
    write_f32(ctx, self + 0x118, f0);
    g_w32(ctx, self + CHRPLAYER_CARD_ID, arg9);
    guest_call(ctx, PSO3_TCCAdObjChrPlayer_Ctor, self, arg5);
    ctx->gpr[3] = self;
    ctx->gpr[26] = old26;
    ctx->gpr[27] = old27;
    ctx->gpr[28] = old28;
    ctx->gpr[29] = old29;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 802C9A1C PSO3_TCCPlayerTexCtrl_IsFaceTexReady (13 instructions). Returns 0 without a sub object at self+0x2C, else the sub-object mode check. */
void port_TCCPlayerTexCtrl_IsFaceTexReady(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 sub = g_u32(ctx, self + TEXCTRL_FACE);
    if (sub == 0) ctx->gpr[3] = 0;
    else guest_call(ctx, PSO3_Object_GetSub2cIfMode2_802C8A24, sub);
    port_frame_leave(ctx, 0x10);
}

/** 802C9A50 PSO3_TCCPlayerTexCtrl_IsBodyTexReady (13 instructions). Returns 0 when the object at +0x28 is null, else its GetSub2cIfMode2 result. */
void port_TCCPlayerTexCtrl_IsBodyTexReady(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 obj = g_u32(ctx, self + TEXCTRL_BODY);
    if (obj == 0) ctx->gpr[3] = 0;
    else guest_call(ctx, PSO3_Object_GetSub2cIfMode2_802C8A24, obj);
    port_frame_leave(ctx, 0x10);
}

/** 802C9A84 PSO3_TCCPlayerTexCtrl_IsPortraitTexReady (13 instructions). Returns GetSub2cIfMode2 of the object at +0x24, or 0 if none. */
void port_TCCPlayerTexCtrl_IsPortraitTexReady(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 obj = g_u32(ctx, self + TEXCTRL_PORTRAIT);
    ctx->gpr[3] = obj;
    if (obj == 0) ctx->gpr[3] = 0;
    else guest_call(ctx, PSO3_Object_GetSub2cIfMode2_802C8A24, obj);
    port_frame_leave(ctx, 0x10);
}

/** 802D04A0 PSO3_TDrawCallbackHolder_SetDrawCallback (11 instructions). Forwards to LayoutElem_SetDrawCallback with a fixed callback and shifted args. */
void port_TDrawCallbackHolder_SetDrawCallback(CPUState* ctx) {
    const u32 self = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[7] = 0x802D0000u /* lis -0x7fd3, left in r7 by the original */;
    ctx->gpr[6] = a5;
    guest_call(ctx, PSO3_LayoutElem_SetDrawCallback_8024EF14, self, a4, PSO3_DeckEdit_DrawCardCallback /* lis -0x7fd3; addi 0x1a4 */, a5);
    port_frame_leave(ctx, 0x10);
}

/** 802E14C4 PSO3_TCFigureDBoss_MotionTick (35 instructions). Rotates, and when motion state is 6 and the frame is crossed plays a sound effect. */
void port_TCFigureDBoss_MotionTick(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Vec3_RotateYConst, g_u32(ctx, self + DBOSS_YAW));
    const u32 st = guest_call(ctx, PSO3_Object_GetSignedHalfB8_80079598, self);
    if ((s16)st == DBOSS_STATE_MOTION) {
        if ((s8)g_u8(ctx, G_DBOSS_STEP_FRAME_INIT_FLAG) == 0) {
            set_fpr(ctx, 0, g_f32(ctx, R2_F32_43_0));
            g_w8(ctx, G_DBOSS_STEP_FRAME_INIT_FLAG, 1);
            write_f32(ctx, G_DBOSS_STEP_FRAME_F32, ctx->fpr[0]);
        }
        set_fpr(ctx, 1, g_f32(ctx, G_DBOSS_STEP_FRAME_F32));
        if (guest_call(ctx, PSO3_TObjMotion_FrameCrossed, self) != 0)
            guest_call(ctx, PSO3_TCFigureCreatureBase_PlaySeAtPos, self, SE_DBOSS_STEP /* lis 0x4001; addi -0x75ec */, 0);
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802F9894 PSO3_LayoutElem_SetDrawCallback_Thunk3 (13 instructions). Packs (s16)r5 and r6<<16 into r6 and tail-calls SetDrawCallback with callback 0x802F9724. */
void port_LayoutElem_SetDrawCallback_Thunk3(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* Pack s16 arg5 (low half) and arg6 (high half) into one parameter word. */
    const u32 packed = ((u32)(s32)(s16)arg5 & 0xFFFFu) | (arg6 << 16);
    ctx->gpr[7] = 0x80300000u; /* lis -0x7fd0, left in r7 by the original */
    ctx->gpr[0] = arg6;
    guest_call(ctx, PSO3_LayoutElem_SetDrawCallback_8024EF14, arg3, arg4, PSO3_AeCardIcon_DrawInRect /* lis -0x7fd0; addi -0x68dc */, packed);
    port_frame_leave(ctx, 0x10);
}

/** 802FA22C PSO3_TCAeLayKirikaeZ_Render (8 instructions). Tail-calls PSO3_TCAeFrm_Render. */
void port_TCAeLayKirikaeZ_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* Shared TCAeFrm render: this frame type adds nothing of its own. */
    guest_call(ctx, PSO3_TCAeFrm_Render_8021DEB0, self, arg4, arg5);
    port_frame_leave(ctx, 0x10);
}
