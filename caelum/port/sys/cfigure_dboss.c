/* Batch88 readable ports: 2026-11-10 recordings audit (pso_ep3_ports_batch88.md). */
#include "port.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* Field offsets and constants named in this file (prefix = the object they belong to). */
enum {
    /* TObjEnemyBase */
    ENEMY_LFG_STATE       = 0x160,  /* the object's lagged-Fibonacci random generator state */
    /* stack slots of the int -> float conversion trick (xoris + 0x4330 magic) */
    STK_CVT_HI            = 0x8,    /* high word: 0x43300000 */
    STK_CVT_LO            = 0xC,    /* low word: the integer with its sign bit flipped */
    /* common object header */
    OBJ_VTABLE            = 0x18,   /* -> the class vtable */
    /* TObjQuestColALock / TObjQuestColBase */
    QCOL_ID               = 0x6,    /* u16: the object's id */
    QCOL_OUTSIDE          = 0xB4,   /* u32: 1 while the local player was last seen outside */
    QCOL_LINKED           = 0xB8,   /* -> the linked object (0 = none) */
    QCOL_VT_NEEDS_LINK    = 0x3C,   /* vtable slot: should a linked object be created? */
    QCOL_VT_CREATE_LINK   = 0x40,   /* vtable slot: creates the linked object */
    /* sub-packet 0x24 built on the stack by SendSub24_WarpPos */
    STK_PKT               = 0x8,    /* packet start */
    STK_PKT_SLOT          = 0xA,    /* u16: player slot */
    STK_PKT_EXTRA         = 0xC,    /* u32: extra argument */
    STK_PKT_POS           = 0x10,   /* Vec3: warp position */
    /* TQuestThread / quest reader */
    QSTK_ARGS             = 0x8,    /* u16[]: the arguments read from the quest script */
    /* area event file triple on the stack */
    STK_TRIPLE            = 0x8,    /* u32[3]: the three values of the table entry */
    /* TWindowShop */
    WINDOW_SHOP_VTABLE    = OBJ_VTABLE,
    /* battle server (card game); see also layout.h */
    CARDSRV_PLAYER_SETS   = 0xE00,  /* u32[4] + i*4: the players' sessions (0 = empty seat) */
    CARDSRV_STAGE_FLAG    = 0x1DA0, /* u8[4]: per-player byte flags */
    CARDSRV_NEXT_PLAYER   = 0x44,   /* u32: the turn player, copied from +0x34 */
    CARDSRV_TURN_PLAYER   = 0x34,
    CARDSRV_RESET_WORD    = 0xDC8,  /* u32, cleared on reset */
    /* TCFigureDBoss */
    DBOSS_POSE_STATE      = 0xBA,   /* s16: the figure's state (4 = spawning effects) */
    DBOSS_FIELD_1F8       = 0x1F8,  /* f32 (same value as +0x20C) */
    DBOSS_FIELD_206       = 0x206,  /* u16 */
    DBOSS_FIELD_20A       = 0x20A,  /* u16 */
    DBOSS_FIELD_20C       = 0x20C,  /* f32 (same value as +0x1F8) */
    DBOSS_FIELD_210       = 0x210,  /* u16 */
    DBOSS_FIELD_214       = 0x214,  /* u16 */
    /* item system: identity object (the current game-session identity) */
    IDENT_ITEM_SLOT       = 0x3A0,  /* s8: the item-drop slot, valid 0..9 */
    /* stat-mod object built on the stack by TItemEquipBase_StatMod_GetOwnerSlotAlt */
    STK_STATMOD           = 0x8,
    /* player motion set */
    PLYMOTION_VTABLE      = 0x8,    /* -> the motion-set vtable */
    PLYMOTION_VT_AFTER_LOAD = 0x38, /* vtable slot: called after the motions loaded */
    /* card handle table: 8-byte slot entries */
    CARDHANDLE_SLOT_STATE = 0x18,   /* u32: slot state word (2 -> 3 when claimed) */
    /* battle player (card game) */
    PLAYER_HAND_LIST      = 0x62,   /* s16[]: hand card ids, -1 = empty slot */
    PLAYER_CARD_HANDLE    = 0x84,   /* -> card handle table of the player */
    /* card server (battle) */
    CARDSRV_RECREATE_FLAG = 0x1B90, /* u32: non-zero = the server must be recreated */
    CARDSRV_RECREATE_OBJ  = 0xDDC,  /* -> the server object that gets recreated */
    CARDSRV_NEW_SERVER    = 0x3F0,  /* -> the server created by RecreateServer */
    /* TCardMapData */
    MAPDATA_LOADED        = 0x5A44, /* u32: set to 1 once the data is decompressed */
    MAPDATA_DECK_EDIT_FLAG = 0x5A48, /* u32: non-zero = load the deck-edit state */
    STK_FILENAME          = 0x8,    /* char[0x20]: the map file name */
    /* scenario */
    SCENARIO_DAT_OBJ      = 0x84,   /* -> object the DAT path is built from */
    /* MoveEffectTask_New */
    STK_STACK_ARG         = 0x8,    /* the 8th ctor argument (passed on the stack) */
    /* StageComp Voice (stage camera director; names as in sys/stage_comp_107.c) */
    STAGECOMP_VTABLE      = 0xC,    /* StageComp objects: vtable pointer set by the ctors */
    STVOICE_FRAME         = 0x10,   /* frame counter */
    STVOICE_HOLD          = 0x14,   /* frames the current camera is held */
    STVOICE_CHOICE        = 0x18,   /* idle camera choice (action list kind) */
    STVOICE_SUB_CHOICE    = 0x1C,   /* idle camera sub choice */
    STVOICE_MODE          = 0x20,   /* camera mode */
    STVOICE_PLAYER        = 0x24,   /* player id the camera is for */
    STVOICE_TURN          = 0x28,   /* turn number the camera was set in */
    STVOICE_STARTED       = 0x2C,   /* set after the first update */
    STVOICE_CHANGED       = 0x30,   /* set when the camera changed */
    STVOICE_LAST_SLOT     = 0x3C,   /* s16 last slot the camera looked at */
    /* StageComp Prop (80256AE8) */
    PROP3_ATTACHED        = 0x10,   /* u32[3]: the three attached Vec3 objects */
    /* figure (TCFigureCreatureBase and subclasses; names as in battle/cfigure.c) */
    FIG_HEAD_POS          = 0x174,  /* f32[3] head / effect anchor position */
    FIG_VT_PROGRESS       = 0xC0,   /* vtable slot: motion progress (self, which) -> f1 */
    /* battle player session (names as in sys/cfigure_claw.c) */
    SESSION_SERVER        = 0x1ED4, /* -> the battle server */
    SESSION_PLAYER_ID     = 0x40,   /* s16: card id handed to the live-card constructor */
    /* card server / battle setup record (name as in sys/item_pmt.c) */
    SRV_RULES             = 0xDDC,  /* -> the rules / setup record (same field as CARDSRV_RECREATE_OBJ) */
    /* card manager vtable and card records (names as in sys/battle_115.c, sys/cdeck_edit.c) */
    VSLOT_GET_RECORD      = 0x1C,   /* vtable slot: the card record for a card id */
    RECORD_KIND           = 0x93,   /* card record: s8 kind (0xC / 0xD: not allowed in a deck) */
    /* TObjCityWarpOff (a TObjFieldBase; model and texture list as in net/duel.c) */
    VT_INIT               = 0x1C,   /* vtable slot: virtual init (called from the ctor) */
    TBL_MODEL             = 0x34,   /* -> the NJ model entry */
    TBL_TEXLIST           = 0x24,   /* -> the texture list entry */
    /* TItemPmtManager: the 50 table entries */
    PMT_ENTRY_SIZE        = 0x2C,   /* bytes per table entry */
    PMT_ENTRY_WORD_8      = 0x20,   /* u32 swapped after the first 8 words */
    PMT_ENTRY_WORD_9      = 0x24,   /* u32 */
    PMT_ENTRY_WORD_10     = 0x28,   /* u32 */
};

#define CONST_F32_RAND_SCALE   (GUEST_R2 - 0x7FC0)   /* f32 3.0517578125e-05 = 1/32768: scale of a 15-bit rand() */
#define CONST_F64_CVT_MAGIC    G_CONST_F64_CVT_MAGIC           /* f64 2^52 + 2^31 (0x43300000 80000000): int -> double bias */
#define CONST_F32_0_5          (GUEST_R2 - 0x4428)   /* f32 0.5 */
#define CONST_F32_0_0          (GUEST_R2 - 0x328C)   /* f32 0.0: initial value of the DBoss float fields */
#define TABLE_ENEMY_SET_COUNTS G_TABLE_ENEMY_SET_COUNTS           /* u32[slot]: enemy-set entry count per slot (-1 = failed) */
#define TABLE_QUEST_OPS        G_QOP_TABLE           /* { u32 id; u32 handler } x n: quest VM opcode handlers, 8 bytes each */
#define TABLE_SCENE_HANDLERS   G_TABLE_SCENE_HANDLERS           /* u32[scene] -> per-scene handler table (16 bytes per entry) */
#define VTABLE_TWindowShop_OBJ G_VTABLE_TWINDOW_SHOP_OBJ           /* the TWindowShop vtable */
#define VTABLE_StageComp_Voice G_VTABLE_STAGE_COMP_VOICE           /* the StageComp Voice vtable */
#define VTABLE_StageComp_Prop2 G_VTABLE_STAGE_COMP_PROP2           /* the StageComp Prop (80256AE8) vtable */
#define VTABLE_TCardEffectPool G_VTABLE_TCARD_EFFECT_POOL           /* the TCardEffectPool vtable */
#define DBOSS_EFFECT_ARG_A     G_DBOSS_EFFECT_ARG_A           /* guest data handed to the DBoss move-effect tasks */
#define DBOSS_EFFECT_ARG_B     G_DBOSS_EFFECT_ARG_B           /* guest data handed to the DBoss move-effect tasks */
#define DBOSS_CARD_HAND_POSE_A 0x2A9                 /* card id: switches the DBoss to pose 5 while in hand */
#define DBOSS_CARD_HAND_POSE_B 0x2BA                 /* card id: switches the DBoss to pose 5 while in hand */
#define DBOSS_POSE_RESET       0xFFFFFFFEu           /* pose -2: reset */
#define DBOSS_POSE_HAND_CARD   5                     /* pose used when a special card is in hand */
#define DECK_SIZE_SHORTS       0x1F                  /* a deck list holds 31 card ids (s16) */
#define CARD_KIND_RESTRICTED_A 0xC                   /* card kind 12 */
#define CARD_KIND_RESTRICTED_B 0xD                   /* card kind 13 */
#define CARD_ID_SUBSTITUTE     0x8A                  /* card id that replaces the restricted ones */
#define STR_BATTLE_MAP_OFF     G_STR_BATTLE_MAP_OFF           /* "scenario/battle_off/map_city_off_battle_e.dat" */
#define STR_BATTLE_MAP_ON      G_STR_BATTLE_MAP_ON           /* "scenario/battle_on/map_city_on_battle_e.dat" */


/** 800100E4 PSO3_TObjEnemyBase_RandFloat01 (27 instructions). Random float in [0,1): in scene 0xE uses rand() scaled, else the object's LFG generator at +0x160. */
void port_TObjEnemyBase_RandFloat01(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    /* scene 0xE: plain rand() scaled by 1/32768 (int -> float via the 0x4330 magic double) */
    if (guest_call(ctx, PSO3_Scene_GetCurrent_8000E9C8) == 0xE) {
        const u32 r = guest_call(ctx, SDK_rand);
        ctx->gpr[3] = r ^ 0x80000000u;                                  /* xoris r3, r3, 0x8000 */
        ctx->gpr[0] = 0x43300000u;                                      /* lis r0, 0x4330 */
        g_w32(ctx, sp + STK_CVT_LO, ctx->gpr[3]);
        ctx->gpr[4] = 0x803E0000u;                                      /* lis r4, -0x7fc2 */
        ctx->fpr[2] = read_f64(ctx, CONST_F64_CVT_MAGIC);                           /* lfd f2, 0x6540(r4) */
        g_w32(ctx, sp + STK_CVT_HI, ctx->gpr[0]);
        set_fpr(ctx, 0, g_f32(ctx, CONST_F32_RAND_SCALE));
        ctx->fpr[1] = read_f64(ctx, sp + STK_CVT_HI);
        set_fpr(ctx, 1, (float)(ctx->fpr[1] - ctx->fpr[2]));               /* fsubs */
        set_fpr(ctx, 1, (float)(ctx->fpr[0] * ctx->fpr[1]));               /* fmuls */
    } else {
        guest_call(ctx, PSO3_RandFloat01_LFG, self + ENEMY_LFG_STATE);
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 8005E85C PSO3_SysInit_ItemSystem_Init (26 instructions). Clears the item globals, allocates the 0x1000 table and the item system object, then runs the init thunks. */
void port_SysInit_ItemSystem_Init(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* clear the item global at r13-0x5B58 */
    g_w32(ctx, G_ITEM_TABLE_COUNT, 0);
    /* allocate and zero the 0x1000-byte item table (global at r13-0x5B54) */
    const u32 table = guest_call(ctx, PSO3_OperatorNew_800A5494, 0x1000);
    g_w32(ctx, G_ITEM_TABLE_PTR, table);
    guest_call(ctx, SDK_memset, table, 0, 0x1000);
    /* allocate and construct the item system object (global at r13-0x5B48) */
    u32 obj = guest_call(ctx, PSO3_SysAlloc_8002C654, 1);
    if (obj) obj = guest_call(ctx, PSO3_OperatorNew_Thunk6, obj);
    g_w32(ctx, G_ITEM_SYSTEM_OBJ, obj);
    /* run the remaining init thunks */
    guest_call(ctx, PSO3_SysAlloc_ThunkG);
    guest_call(ctx, PSO3_SysAlloc_ThunkH);
    guest_call(ctx, PSO3_TItemLoad_InitIteratorAndClear);
    guest_call(ctx, PSO3_Global_Inc5b40);
    port_frame_leave(ctx, 0x10);
}

/** 80062F6C PSO3_TItemDrop_Create (30 instructions). Allocates and constructs an item drop for the current identity slot (0..9). */
void port_TItemDrop_Create(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    /* get the current identity; no identity -> return 0 */
    u32 ident = guest_call(ctx, PSO3_GetCurrentIdentity_8011B56C, 0);
    if (ident == 0) {
        ctx->gpr[3] = 0;
    } else {
        /* the drop slot must be 0..9 */
        const s32 slot = (s8)g_u8(ctx, ident + IDENT_ITEM_SLOT);
        ctx->gpr[31] = (u32)slot;
        if (slot < 0 || slot >= 10) {
            ctx->gpr[3] = 0;
        } else {
            /* allocate 0x24 bytes and construct the drop */
            u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x24);
            if (obj != 0) obj = guest_call(ctx, PSO3_TItemDrop_Ctor, obj, self, (u32)slot);
            ctx->gpr[3] = obj;
        }
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80065C78 PSO3_TItemEquipBase_StatMod_GetOwnerSlotAlt (28 instructions). Builds a stat-mod on the stack and processes three table entries for the owner slot. */
void port_TItemEquipBase_StatMod_GetOwnerSlotAlt(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    /* item kind != 0 selects the table base 3, else 0 */
    const u32 kind = guest_call(ctx, PSO3_TItem_GetKind, self) & 0xFF;
    ctx->gpr[31] = kind ? 3 : 0;
    /* build the stat-mod object on the stack */
    guest_call(ctx, PSO3_TItemEquipBase_StatMod_CtorThunk, sp + STK_STATMOD);
    /* process three table entries (base + 0..2) for the owner slot */
    for (u32 i = 0; i != 3; i++) {
        ctx->gpr[30] = i;
        const u32 owner = guest_call(ctx, PSO3_TItem_GetOwnerSlot, self);
        guest_call(ctx, PSO3_Table_ProcessEntry4, sp + STK_STATMOD, owner, ctx->gpr[31] + i);
    }
    ctx->gpr[30] = 3;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8006A88C PSO3_TItemLoad_AllocTexCaches (31 instructions). Allocates and initialises the two texture cache objects (0x28 and 0x40 bytes) and a 0x21000-byte buffer, stored in small data. */
void port_TItemLoad_AllocTexCaches(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* first texture cache object (0x28 bytes), stored at r13-0x5AAC */
    u32 obj = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x28);
    ctx->gpr[0] = obj;
    if (obj) ctx->gpr[0] = guest_call(ctx, PSO3_TAdxFileHandle_OpenPartitionAndInitBits_Thunk, obj, g_u32(ctx, SMALL_DATA(-0x7DD8)), 0xB5, 0x144);
    g_w32(ctx, G_TITEMLOAD_TEX_CACHE_A, ctx->gpr[0]);
    /* second texture cache object (0x40 bytes), stored at r13-0x5AA8 */
    obj = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x40);
    ctx->gpr[0] = obj;
    if (obj) ctx->gpr[0] = guest_call(ctx, PSO3_TAdxFileHandle_OpenPartitionAndInitBits_Thunk2, obj, g_u32(ctx, SMALL_DATA(-0x7DD4)), 0xB4, 0x12F);
    g_w32(ctx, G_TITEMLOAD_TEX_CACHE_B, ctx->gpr[0]);
    /* shared 0x21000-byte buffer, stored at r13-0x5AA4 */
    ctx->gpr[3] = 0x21000u;                                             /* lis r3, 2; addi r3, r3, 0x1000 */
    const u32 buf = guest_call(ctx, PSO3_OperatorNew_800A5494, 0x21000u);
    g_w32(ctx, G_TITEMLOAD_TEX_BUFFER, buf);
    port_frame_leave(ctx, 0x10);
}

/** 80070DEC PSO3_TEffStarLight2D_Create (27 instructions). Allocates and constructs a 2D star light effect unless split screen is active. */
void port_TEffStarLight2D_Create(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = a3;
    ctx->gpr[30] = a4;
    ctx->gpr[31] = a5;
    /* no star light effect in split screen */
    if (guest_call(ctx, PSO3_SplitScreen_IsActive_800C64F0) != 0) {
        ctx->gpr[3] = 0;
    } else {
        /* allocate 0x4C bytes and construct with the three arguments */
        u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x4C);
        if (obj != 0) obj = guest_call(ctx, PSO3_TEffStarLight2D_Ctor, obj, a3, a4, a5);
        ctx->gpr[3] = obj;
    }
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80073A40 PSO3_TItemPmtManager_LoadTable50x2C (32 instructions). Loads the PMT table and byte-swaps its 50 entries of 0x2C bytes. */
void port_TItemPmtManager_LoadTable50x2C(CPUState* ctx) {
    const u32 saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    /* load the PMT table and remember it at r13-0x5A80 */
    u32 table = guest_call(ctx, PSO3_SetGlobal5C28_Thunk, g_u32(ctx, G_STRPTR_ITEMSHIELDENTRY_DAT));
    g_w32(ctx, G_ITEM_PMT_ENTRY_BASE, table);
    u32 entry = table;
    u32 i = 0;
    ctx->gpr[28] = entry;
    /* for each of the 50 entries (0x2C bytes): byte-swap the first 8 words, then words at +0x20/+0x24/+0x28 */
    do {
        u32 p = entry;
        u32 j = 0;
        do {
            guest_call(ctx, PSO3_ByteSwap32InPlace, p);
            j++;
            p += 4;
        } while ((s32)j < 8);
        guest_call(ctx, PSO3_ByteSwap32InPlace, entry + PMT_ENTRY_WORD_8);
        guest_call(ctx, PSO3_ByteSwap32InPlace, entry + PMT_ENTRY_WORD_9);
        guest_call(ctx, PSO3_ByteSwap32InPlace, entry + PMT_ENTRY_WORD_10);
        i++;
        entry += PMT_ENTRY_SIZE;
    } while (i != 0x32);
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 800BF0EC PSO3_TObjQuestColALock_Create (27 instructions). Allocates and constructs the quest-collision lock object, stores its id (or -1) at *out. */
void port_TObjQuestColALock_Create(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = arg3;
    ctx->gpr[31] = arg4;
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0xBC);
    if (obj) {
        obj = guest_call(ctx, PSO3_TObjQuestColALock_Ctor, obj, g_u32(ctx, G_SD_QUESTCOL_CTRL), arg3);
    }
    ctx->gpr[4] = obj;
    if (obj) g_w32(ctx, arg4, g_u16(ctx, obj + QCOL_ID));
    else g_w32(ctx, arg4, 0xFFFFFFFFu);
    ctx->gpr[3] = obj;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800BF2F8 PSO3_TObjQuestColALock_Dtor (26 instructions). Destructor: sets vtable, unregisters, frees buffers, base dtor, optional heap free. */
void port_TObjQuestColALock_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self != 0) {
        ctx->gpr[4] = 0x80450000u; /* lis -0x7fbb */
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjQuestColALock);
        guest_call(ctx, PSO3_TObjFieldBase_Unregister, self, 0x80450000u);
        guest_call(ctx, PSO3_TObj_FreeBuffers9C, self);
        guest_call(ctx, PSO3_TObjQuestColBase_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800BF764 PSO3_TObjQuestColBase_GetEdgeState (31 instructions). Returns 1/0 when the local player is inside (edge enter/stay), 2/3 when outside (edge leave/stay), tracking the state in +0xB4. */
void port_TObjQuestColBase_GetEdgeState(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    set_fpr(ctx, 1, (float)(ctx->fpr[1] * ctx->fpr[1]));
    ctx->gpr[31] = self;
    if (guest_call(ctx, PSO3_TObjQuestColBase_IsLocalPlayerWithin, self)) {
        if (g_u32(ctx, self + QCOL_OUTSIDE)) {
            g_w32(ctx, self + QCOL_OUTSIDE, 0);
            ctx->gpr[3] = 1;
        } else {
            ctx->gpr[3] = 0;
        }
    } else {
        if (g_u32(ctx, self + QCOL_OUTSIDE)) {
            ctx->gpr[3] = 2;
        } else {
            g_w32(ctx, self + QCOL_OUTSIDE, 1);
            ctx->gpr[3] = 3;
        }
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800BF8AC PSO3_TObjQuestColBase_Update (34 instructions). Drops a dead linked object, and when none is linked asks the vtable for one and stores it at +0xB8. */
void port_TObjQuestColBase_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const u32 linked = g_u32(ctx, self + QCOL_LINKED);
    ctx->gpr[3] = linked;
    if (linked) {
        if (!guest_call(ctx, PSO3_TObject_IsAliveChain_8013453C, linked)) g_w32(ctx, self + QCOL_LINKED, 0);
    }
    if (g_u32(ctx, self + QCOL_LINKED) == 0) {
        u32 method = g_u32(ctx, g_u32(ctx, self + OBJ_VTABLE) + QCOL_VT_NEEDS_LINK);
        ctx->gpr[12] = method; ctx->ctr = method;
        if (guest_call(ctx, method, self)) {
            method = g_u32(ctx, g_u32(ctx, self + OBJ_VTABLE) + QCOL_VT_CREATE_LINK);
            ctx->gpr[12] = method; ctx->ctr = method;
            g_w32(ctx, self + QCOL_LINKED, guest_call(ctx, method, self));
        }
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800CE4F8 PSO3_TObjPlayer_SendSub24_WarpPos (28 instructions). Builds a 0x24-byte sub-packet with slot and warp position and sends it if the player exists and is not in state 2. */
void port_TObjPlayer_SendSub24_WarpPos(CPUState* ctx) {
    const u32 slot = ctx->gpr[3], pos = ctx->gpr[4], extra = ctx->gpr[5];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[29] = slot; ctx->gpr[30] = pos; ctx->gpr[31] = extra;
    guest_call(ctx, PSO3_TObjPlayer_InitSub24, sp + STK_PKT);
    const u32 player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, slot & 0xFFFF);
    if (player) {
        if (guest_call(ctx, PSO3_TObjPlayer_IsState324Eq2, player) == 0) {
            g_w16(ctx, sp + STK_PKT_SLOT, (u16)slot);
            g_w32(ctx, sp + STK_PKT_EXTRA, extra);
            guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + STK_PKT_POS, pos);
            guest_call(ctx, PSO3_TObjPlayer_SendSub24_Inner, sp + STK_PKT);
        }
    }
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x30);
}

/** 80108D2C PSO3_QOp_5B_add_msg (30 instructions). Adds the pending message line to the active window, or stores it and falls back to QOp_50_message. */
void port_QOp_5B_add_msg(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 slot = G_ARG_SLOTS /* lis -0x7fb6; addi 0x6438 */;
    /* a message window is open: append the line there (VM state 4) */
    u32 r3 = g_u32(ctx, G_QOPC_MSG_WINDOW);
    const u32 r4 = g_u32(ctx, slot);
    ctx->gpr[5] = slot;
    if (r3) {
        guest_call(ctx, PSO3_TWindow_AddLineToEntry, r3, r4, 3);
        g_w32(ctx, G_QOPC_VM_STATE, 4);
    } else {
        /* else a quest-board window is open: append there (VM state 5) */
        r3 = g_u32(ctx, G_QOPC_QB_WINDOW);
        if (r3) {
            guest_call(ctx, PSO3_TWindow_AddLine, r3, r4, 3);
            g_w32(ctx, G_QOPC_VM_STATE, 5);
        } else {
            /* else store the line and message id in the argument slots and run QOp_50_message */
            const u32 r0 = g_u32(ctx, G_QOPC_MSG_ID);
            g_w32(ctx, slot + 4, r4);
            g_w32(ctx, slot, r0);
            ctx->gpr[0] = r0;
            guest_call(ctx, PSO3_QOp_50_message, r3, r4, slot);
        }
    }
    port_frame_leave(ctx, 0x10);
}

/** 80109D40 PSO3_QuestReader_ReadU16FromVM (34 instructions). Fetches a handler index and arg count, reads that many u16 into a stack buffer, calls the table handler. */
void port_QuestReader_ReadU16FromVM(CPUState* ctx) {
    const u32 index = ctx->gpr[3];
    const u32 old26 = ctx->gpr[26], old27 = ctx->gpr[27], old28 = ctx->gpr[28];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    const u32 entry = TABLE_QUEST_OPS + (index << 3);
    const u32 method = g_u32(ctx, entry + 4);
    ctx->gpr[29] = method;
    ctx->gpr[3] = entry;
    const u32 id = guest_call(ctx, PSO3_QuestVM_FetchByte, entry);
    ctx->gpr[28] = id;
    const u32 cnt = guest_call(ctx, PSO3_QuestVM_FetchByte, id) & 0xFF;
    ctx->gpr[27] = cnt;
    ctx->gpr[30] = sp + QSTK_ARGS;
    u32 last = ctx->gpr[3];
    for (u32 i = 0; (s32)i < (s32)cnt; i++) {
        ctx->gpr[26] = i;
        ctx->gpr[31] = i * 2;
        last = guest_call(ctx, PSO3_QuestReader_ReadU16, last);
        g_w16(ctx, sp + QSTK_ARGS + i * 2, last);
    }
    ctx->gpr[12] = method;
    ctx->ctr = method;
    guest_call(ctx, method, id, cnt, sp + QSTK_ARGS);
    ctx->gpr[26] = old26; ctx->gpr[27] = old27; ctx->gpr[28] = old28;
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x40);
}

/** 8010D1C8 PSO3_QuestThread_SpawnForTrigger (31 instructions). Allocates and constructs a quest thread when a quest is loaded, parents it, returns it (or 0). */
void port_QuestThread_SpawnForTrigger(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    /* the current quest (r13-0x548C); none -> return 0 */
    const u32 quest = g_u32(ctx, G_QUEST_FILE_MODE_LOAD);
    if (quest != 0) {
        /* allocate 0x194 bytes and construct the quest thread */
        u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x194);
        ctx->gpr[31] = obj;
        if (obj != 0) {
            obj = guest_call(ctx, PSO3_TQuestThread_Ctor, obj, quest, self);
            ctx->gpr[31] = obj;
        }
        if (obj != 0) {
            /* attach the thread to its parent object (r13-0x5074) */
            guest_call(ctx, PSO3_TObject_SetParent, obj, g_u32(ctx, G_WINDOWCTRL_OWNER));
            ctx->gpr[3] = obj;
        } else {
            ctx->gpr[3] = 0;
        }
    } else {
        ctx->gpr[3] = 0;
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801210F0 PSO3_AreaEvt_LoadFileIfNotAborted (32 instructions). Loads the 18 area-event files unless scene init is aborted (returns 0 then, else 1). */
void port_AreaEvt_LoadFileIfNotAborted(CPUState* ctx) {
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    u32 result = 1;
    for (u32 i = 0; i < 0x12; i++) {
        ctx->gpr[31] = i;
        const u32 r3 = guest_call(ctx, PSO3_TableA7d38_GetTriple, i, sp + STK_TRIPLE);
        if (r3 == 1 && (s32)g_u32(ctx, sp + STK_TRIPLE) >= 0) {
            if (guest_call(ctx, PSO3_SceneInit_IsAborted) != 0) { result = 0; break; }
            guest_call(ctx, PSO3_AreaEvt_LoadFile, i, g_u32(ctx, sp + STK_TRIPLE), g_u32(ctx, sp + STK_TRIPLE + 4), g_u32(ctx, sp + STK_TRIPLE + 8));
        }
        ctx->gpr[31] = i + 1;
    }
    ctx->gpr[3] = result;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 80123750 PSO3_SysInit_SetDataLoad_Init (27 instructions). Clears the data-load globals, allocates the 0x8000 buffer and, if it worked, runs the scene-init checks and sets bit 0 of the flag halfword. */
void port_SysInit_SetDataLoad_Init(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* clear the data-load globals */
    ctx->gpr[0] = 0;
    g_w32(ctx, G_SD_SETDAT_CLEARED_A, 0);
    g_w32(ctx, G_SD_SETDAT_CLEARED_B, 0);
    g_w32(ctx, G_SETDAT_SET_COUNTER, 0);
    g_w32(ctx, G_SD_SET_SLOT_COUNTER, 0);
    g_w32(ctx, G_SETDAT_OBJ_COUNTER, 0);
    g_w32(ctx, G_SD_SET_ID_COUNTER, 0);
    g_w32(ctx, G_SETDAT_FILE_BUF_CAP, 0);
    g_w16(ctx, G_LEVEL_LOAD_DONE_8057CCF4, 0);
    /* allocate the 0x8000-byte buffer; on success run the scene-init checks and set bit 0 of the flag halfword (r13-0x522C) */
    u32 r3 = guest_call(ctx, PSO3_GlobalBuf5270_Alloc, 0x8000u);                     /* lis r3, 1; addi r3, r3, -0x8000 */
    if (r3 != 0) {
        r3 = guest_call(ctx, PSO3_SceneInit_CheckAbortedOrFindEntry, r3);
        r3 = guest_call(ctx, PSO3_SceneInit_IsAborted_Thunk, r3);
        guest_call(ctx, PSO3_SysFreeIfNotNull_Thunk3, r3);
        ctx->gpr[0] = (u32)g_s16(ctx, G_LEVEL_LOAD_DONE_8057CCF4) | 1;
        g_w16(ctx, G_LEVEL_LOAD_DONE_8057CCF4, ctx->gpr[0]);
    }
    port_frame_leave(ctx, 0x10);
}

/** 8012395C PSO3_SetData_LoadEnemySetsChunk (28 instructions). Inserts into the priority list; stores size/0x48 (or -1) in a per-slot table; returns success. */
void port_SetData_LoadEnemySetsChunk(CPUState* ctx) {
    const u32 slot = ctx->gpr[3], arg4 = ctx->gpr[4], size = ctx->gpr[5];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = slot;
    ctx->gpr[31] = size;
    const u32 table = TABLE_ENEMY_SET_COUNTS;
    if (guest_call(ctx, PSO3_PrioList_InsertAllocated, slot, arg4, size) == 1) {
        g_w32(ctx, table + (slot << 2), size / 0x48);
        ctx->gpr[3] = 1;
    } else {
        g_w32(ctx, table + (slot << 2), 0xFFFFFFFFu);
        ctx->gpr[3] = 0;
    }
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80125064 PSO3_Scene_GetCurrentSub_Thunk9 (26 instructions). Looks up a per-scene handler table entry (16 bytes each) and calls its function at +4 with arg+4, else returns 0. */
void port_Scene_GetCurrentSub_Thunk9(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg = ctx->gpr[4];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = arg;
    const u32 scene = guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0, self);
    const u32 index = (u32)((s32)g_s16(ctx, arg) << 4);
    const u32 base = g_u32(ctx, TABLE_SCENE_HANDLERS + scene * 4);
    const u32 fn = g_u32(ctx, base + index + 4);
    ctx->gpr[12] = fn;
    if (fn) {
        ctx->ctr = fn;
        guest_call(ctx, fn, arg + 4);
    } else {
        ctx->gpr[3] = 0;
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80173AF4 PSO3_TWindowShop_CreateWithLayout (27 instructions). Constructs the addition-list base, sets the shop vtable and runs the shop constructor. */
void port_TWindowShop_CreateWithLayout(CPUState* ctx) {
    const u32 self = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5], a6 = ctx->gpr[6];
    const u32 old28 = ctx->gpr[28];
    const u32 old29 = ctx->gpr[29];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[28] = self;
    ctx->gpr[29] = a4;
    ctx->gpr[30] = a5;
    ctx->gpr[31] = a6;
    const u32 pos = guest_call(ctx, PSO3_UiLayout_GetWidgetPos, 0x26);
    guest_call(ctx, PSO3_TWindowAdditionList_Ctor, self, pos, a5, (u32)(s32)(s16)a6);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TWindowShop_OBJ);
    guest_call(ctx, PSO3_TWindowShop_Ctor, self, a4);
    ctx->gpr[3] = self;
    ctx->gpr[28] = old28;
    ctx->gpr[29] = old29;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 80195540 PSO3_PlyMotionSet_Field_LoadForPlayer (30 instructions). Loads the player's motions; on success calls vtable slot 0x38 and returns the load result. */
void port_PlyMotionSet_Field_LoadForPlayer(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self; ctx->gpr[30] = arg4;
    /* fetch the two controller values and load the motions */
    const u32 a = guest_call(ctx, PSO3_TObjPlayer_Controller_Call19513c, self);
    ctx->gpr[31] = a;
    const u32 b = guest_call(ctx, PSO3_TObjPlayer_Controller_Call1950f8, self);
    const u32 result = guest_call(ctx, PSO3_PlyMotionSet_LoadMotions, self, arg4, a, b);
    ctx->gpr[31] = result;
    /* on success call the vtable hook */
    if (result) {
        const u32 method = g_u32(ctx, g_u32(ctx, self + PLYMOTION_VTABLE) + PLYMOTION_VT_AFTER_LOAD);
        ctx->gpr[12] = method; ctx->ctr = method;
        guest_call(ctx, method, self);
    }
    ctx->gpr[3] = result;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80195CC4 PSO3_PlyMotionData_Open (27 instructions). Creates the global motion-data chunk file once and loads it; returns 1 on success, 0 if already open or alloc failed. */
void port_PlyMotionData_Open(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* already open (global at r13-0x4E00) -> return 0 */
    if (g_u32(ctx, G_PLYMOTIONDATA_CHUNKFILE) != 0) {
        ctx->gpr[3] = 0;
        port_frame_leave(ctx, 0x10);
        return;
    }
    /* allocate and construct the 0x40-byte chunk file object */
    u32 obj = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x40);
    ctx->gpr[0] = obj;
    if (obj) {
        obj = guest_call(ctx, PSO3_RelChunkFile_Ctor, obj);
        ctx->gpr[0] = obj;
    }
    g_w32(ctx, G_PLYMOTIONDATA_CHUNKFILE, obj);
    if (obj == 0) {
        ctx->gpr[3] = 0;
        port_frame_leave(ctx, 0x10);
        return;
    }
    /* load the chunk file and report success */
    guest_call(ctx, PSO3_RelChunkFile_Load, obj, g_u32(ctx, G_PLYMOTIONDATA_FILENAME));
    ctx->gpr[3] = 1;
    port_frame_leave(ctx, 0x10);
}

/* StageComp_Voice fields (named in readability round 3). */
enum {
    STVOICE_CREATURE_TRIED = 0x34,   /* set once the creature spawn was attempted */
    STVOICE_CREATURE_MADE = 0x38,   /* set when the creature was created */
};

/** 801DE990 PSO3_StageComp_Voice_Ctor (29 instructions). Runs the root ctor, sets the vtable and clears/initialises the voice fields. */
void port_StageComp_Voice_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_StageComp_Root_Ctor, self);
    g_w32(ctx, self + STAGECOMP_VTABLE, VTABLE_StageComp_Voice);
    g_w32(ctx, self + STVOICE_FRAME, 0);
    g_w32(ctx, self + STVOICE_CHOICE, 0xFFFFFFFFu);
    g_w32(ctx, self + STVOICE_SUB_CHOICE, 0xFFFFFFFFu);
    g_w32(ctx, self + STVOICE_MODE, 0xFFFFFFFFu);
    g_w32(ctx, self + STVOICE_PLAYER, 0xFFFFFFFFu);
    g_w32(ctx, self + STVOICE_TURN, 0);
    g_w32(ctx, self + STVOICE_HOLD, 0);
    g_w32(ctx, self + STVOICE_STARTED, 0);
    g_w16(ctx, self + STVOICE_LAST_SLOT, 0xFFFF);
    g_w32(ctx, self + STVOICE_CHANGED, 0);
    g_w32(ctx, self + STVOICE_CREATURE_TRIED, 0);
    g_w32(ctx, self + STVOICE_CREATURE_MADE, 0);
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8020953C PSO3_TCFigureWolf_MotionTick (34 instructions). Queries the motion value through vtable slot 0xC0 (arg 0, and if it is <= the constant, arg 1); plays a sound effect when the second value is above the constant. */
void port_TCFigureWolf_MotionTick(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    u32 method = g_u32(ctx, g_u32(ctx, self + OBJ_VTABLE) + FIG_VT_PROGRESS);
    ctx->gpr[12] = method; ctx->ctr = method;
    guest_call(ctx, method, self, 0);
    set_fpr(ctx, 0, g_f32(ctx, CONST_F32_0_5));
    if (ctx->fpr[1] < ctx->fpr[0] || ctx->fpr[1] == ctx->fpr[0]) {      /* fcmpo; cror eq,lt,eq; bne */
        method = g_u32(ctx, g_u32(ctx, self + OBJ_VTABLE) + FIG_VT_PROGRESS);
        ctx->gpr[12] = method; ctx->ctr = method;
        guest_call(ctx, method, self, 1);
        set_fpr(ctx, 0, g_f32(ctx, CONST_F32_0_5));
        if (ctx->fpr[1] > ctx->fpr[0]) {                                /* fcmpo; ble */
            guest_call(ctx, PSO3_SE_Play_80130608, 0x40038F34u /* lis 0x4004; addi -0x70cc */, self + FIG_HEAD_POS, 0, 0);
        }
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80235B58 PSO3_CardHandle_GetSlotIndex_Thunk2 (29 instructions). If the handle check passes and the slot's state word (+0x18 + index*8) is 2, sets it to 3 and returns 1; else 0. */
void port_CardHandle_GetSlotIndex_Thunk2(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg4;
    /* handle check failed -> return 0 */
    if (guest_call(ctx, PSO3_CardHandle_GetSlotIndex_Thunk3, self, arg4) == 0) {
        ctx->gpr[3] = 0;
    } else {
        /* find the slot entry (8 bytes each); only state 2 can move on to 3 */
        const u32 idx = guest_call(ctx, PSO3_CardHandle_GetSlotIndex, self, arg4);
        const u32 slot = self + (idx << 3);
        ctx->gpr[4] = slot;
        if (g_u32(ctx, slot + CARDHANDLE_SLOT_STATE) != 2) {
            ctx->gpr[3] = 0;
        } else {
            ctx->gpr[0] = 3;
            ctx->gpr[3] = 1;
            g_w32(ctx, slot + CARDHANDLE_SLOT_STATE, 3);
        }
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8023BF2C PSO3_LiveCard_CreateResolved (26 instructions). Resolves the effective card id, allocates a live card and constructs it. */
void port_LiveCard_CreateResolved(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    ctx->gpr[30] = arg4;
    /* resolve the effective card id */
    const u32 resolved = guest_call(ctx, PSO3_Card_ResolveEffectiveCardId_8023FB7C, g_u32(ctx, self + SESSION_SERVER), arg4);
    ctx->gpr[31] = resolved;
    /* allocate 0x200 bytes and construct the live card */
    u32 result = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x200);
    if (result != 0) {
        result = guest_call(ctx, PSO3_LiveCard_Construct, result, resolved, arg4,
                            (u32)(s32)g_s16(ctx, self + SESSION_PLAYER_ID), g_u32(ctx, self + SESSION_SERVER));
    }
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x20);
}

/** 8023C4F0 PSO3_Player_ReturnHandCardToDeck (33 instructions). Finds the card in the hand list, clears its slot (-1), compacts the list, pushes the history and publishes the state; returns 1, or 0 if the card is not in the hand. */
void port_Player_ReturnHandCardToDeck(CPUState* ctx) {
    const u32 self = ctx->gpr[3], card = ctx->gpr[4];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    ctx->gpr[30] = card;
    /* find the card in the hand list; not found -> return 0 */
    const u32 found = guest_call(ctx, PSO3_List_FindShort6, self, card);
    ctx->gpr[31] = found;
    if ((s32)found < 0) {
        ctx->gpr[3] = 0;
    } else {
        /* release the hand slot, compact the list, push the history and publish the player state */
        guest_call(ctx, PSO3_CardHandle_GetSlotIndex_ThunkB, g_u32(ctx, self + PLAYER_CARD_HANDLE), card);
        const u32 slot = self + (found << 1);
        g_w16(ctx, slot + PLAYER_HAND_LIST, 0xFFFF);
        guest_call(ctx, PSO3_CardList6_Compact, self, slot, 0xFFFFFFFFu);
        guest_call(ctx, PSO3_History_Shift15AndPush, self, card, 0);
        guest_call(ctx, PSO3_Player_PublishState_8023BD98, self, 0);
        ctx->gpr[3] = 1;
    }
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8023DA48 PSO3_TCardServerBase_RecreateAndApply (27 instructions). Applies a packet to the current battle and, when flagged, recreates the server and restarts the battle sequence. */
void port_TCardServerBase_RecreateAndApply(CPUState* ctx) {
    const u32 packet = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* the current battle object (r13-0x4154) */
    u32 obj = g_u32(ctx, G_CURRENT_CARD_SERVER);
    ctx->gpr[31] = obj;
    if (obj) {
        /* apply the packet; if the recreate flag is set, rebuild the server and restart the sequence */
        guest_call(ctx, PSO3_Battle_ApplyPacket, obj, packet);
        if (g_u32(ctx, obj + CARDSRV_RECREATE_FLAG) != 0) {
            obj = g_u32(ctx, obj + CARDSRV_RECREATE_OBJ);
            ctx->gpr[31] = obj;
            if (obj) {
                guest_call(ctx, PSO3_TCardServerBase_RecreateServer, obj);
                g_w32(ctx, G_CURRENT_CARD_SERVER, g_u32(ctx, obj + CARDSRV_NEW_SERVER));
                guest_call(ctx, PSO3_TCardServer_StartBattleSequence, g_u32(ctx, obj + CARDSRV_NEW_SERVER));
            }
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8023E134 PSO3_CardSet_RemoveDestroyedAndSend (26 instructions). Runs RemoveDestroyedAndReturn on each of the four card sets at +0xE00, then sends the demo command and publishes the player state. */
void port_CardSet_RemoveDestroyedAndSend(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old29 = ctx->gpr[29];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    for (u32 i = 0; i < 4; i++) {
        ctx->gpr[30] = i;
        ctx->gpr[31] = i * 4;
        const u32 set = g_u32(ctx, self + CARDSRV_PLAYER_SETS + i * 4);
        ctx->gpr[3] = set;
        if (set) guest_call(ctx, PSO3_CardSet_RemoveDestroyedAndReturn, set);
    }
    ctx->gpr[30] = 4;
    ctx->gpr[31] = 16;
    guest_call(ctx, PSO3_Battle_SendDemoCmd05, self);
    guest_call(ctx, PSO3_Player_PublishState_Thunk, self, 0);
    ctx->gpr[29] = old29;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 8023FB7C PSO3_Card_ResolveEffectiveCardId (30 instructions). Looks up the handle's player, its deck, and the card id for the handle (-1 if any step fails). */
void port_Card_ResolveEffectiveCardId(CPUState* ctx) {
    const u32 self = ctx->gpr[3], handle = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = handle;
    ctx->gpr[30] = self;
    const s32 idx = (s16)guest_call(ctx, PSO3_CardHandle_GetPlayerIndex_80230910, handle);
    u32 result = 0xFFFFFFFFu;
    if (idx != -1) {
        const u32 player = g_u32(ctx, self + ((u32)idx << 2) + CARDSRV_PLAYER_SETS);
        ctx->gpr[3] = player;
        if (player != 0) {
            const u32 deck = guest_call(ctx, PSO3_Player_GetDeck, player);
            if (deck != 0) result = guest_call(ctx, PSO3_Player_GetCardIdByHandle, deck, handle);
        }
    }
    ctx->gpr[3] = result;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/* CardRules fields (named in readability round 3). */
enum {
    RULES_CELL_FLAGS = 0x20,   /* board cell flag grid (16x16), arg of CardStatus_ClearFlagBits */
};

/** 802411B4 PSO3_Card_ResetStatusLinks (34 instructions). Clears the 16x16 status flag bits, then processes status pairs of the four sub-objects. */
void port_Card_ResetStatusLinks(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old29 = ctx->gpr[29];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    u32 outer = 0, inner = 0;
    ctx->gpr[30] = 0;
    do {
        inner = 0;
        ctx->gpr[31] = 0;
        do {
            const u32 base = g_u32(ctx, self + SRV_RULES);
            guest_call(ctx, PSO3_CardStatus_ClearFlagBits, base + RULES_CELL_FLAGS, inner, outer);
            inner++;
            ctx->gpr[31] = inner;
        } while ((s32)inner < 0x10);
        outer++;
        ctx->gpr[30] = outer;
    } while ((s32)outer < 0x10);
    outer = 0;
    inner = 0;
    do {
        const u32 sub = g_u32(ctx, self + inner + CARDSRV_PLAYER_SETS);
        ctx->gpr[3] = sub;
        if (sub != 0) guest_call(ctx, PSO3_Card_ProcessStatusPairs, sub);
        outer++;
        inner += 4;
        ctx->gpr[30] = outer;
        ctx->gpr[31] = inner;
    } while ((s32)outer < 4);
    ctx->gpr[29] = old29;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 802420AC PSO3_CardAbility_ExecuteForTurnPlayerViaThunk2 (27 instructions). Clears state, then runs the turn-player ability thunk for each of 4 players and clears their byte flags. */
void port_CardAbility_ExecuteForTurnPlayerViaThunk2(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[28] = self;
    ctx->gpr[30] = 0;
    for (u32 i = 0; i < 4; i++) {
        if (i == 0) {
            g_w32(ctx, self + CARDSRV_RESET_WORD, 0);
            g_w32(ctx, self + CARDSRV_NEXT_PLAYER, g_u32(ctx, self + CARDSRV_TURN_PLAYER));
        }
        const u32 player = g_u32(ctx, self + (i << 2) + CARDSRV_PLAYER_SETS);
        ctx->gpr[3] = player;
        if (player != 0) guest_call(ctx, PSO3_CardAbility_ExecuteForTurnPlayer_Thunk2, player);
        g_w8(ctx, self + i + CARDSRV_STAGE_FLAG, 0);
    }
    ctx->gpr[28] = old28; ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 80256AE8 PSO3_StageComp_Prop_80256ae8_Ctor (29 instructions). Runs the Prop ctor, sets the vtable and allocates three Vec3 objects into slots 0x10..0x18. */
void port_StageComp_Prop_80256ae8_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    guest_call(ctx, PSO3_StageComp_Prop_Ctor, self);
    g_w32(ctx, self + STAGECOMP_VTABLE, VTABLE_StageComp_Prop2);
    for (u32 i = 0; i < 3; i++) {
        ctx->gpr[30] = i;
        ctx->gpr[31] = i * 4;
        u32 obj = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x28);
        if (obj != 0) obj = guest_call(ctx, PSO3_Vec3_Copy_ThunkC, obj, obj);
        ctx->gpr[30] = i + 1;
        g_w32(ctx, self + PROP3_ATTACHED + i * 4, obj);
        ctx->gpr[4] = obj;
    }
    ctx->gpr[3] = self;
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 80272D98 PSO3_Deck_SubstituteRestrictedCards (34 instructions). Replaces every card id (31 shorts) whose card kind is 12 or 13 with 0x8A. */
void port_Deck_SubstituteRestrictedCards(CPUState* ctx) {
    const u32 self = ctx->gpr[3], list = ctx->gpr[4];
    const u32 old27 = ctx->gpr[27], old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[28] = list;
    ctx->gpr[27] = self;
    if (list) {
        ctx->gpr[30] = CARD_ID_SUBSTITUTE;
        for (u32 i = 0; i < DECK_SIZE_SHORTS; i++) {
            const u32 off = i * 2;
            ctx->gpr[29] = i;
            ctx->gpr[31] = off;
            const u32 vt = g_u32(ctx, self + OBJ_VTABLE);
            const u32 method = g_u32(ctx, vt + VSLOT_GET_RECORD);
            ctx->gpr[12] = method; ctx->ctr = method;
            const u32 card = guest_call(ctx, method, self, (u32)(s32)g_s16(ctx, list + off));
            if (card) {
                const s32 kind = g_s8(ctx, card + RECORD_KIND);
                if (kind == CARD_KIND_RESTRICTED_A || kind == CARD_KIND_RESTRICTED_B) g_w16(ctx, list + off, CARD_ID_SUBSTITUTE);
            }
        }
    }
    ctx->gpr[27] = old27; ctx->gpr[28] = old28; ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 80285708 PSO3_TCardMapData_LoadAndValidate (27 instructions). Decompresses the PRS data into the map-data object from small data, validates the stage id and loads the deck-edit state when its flag at +0x5A48 is set. */
void port_TCardMapData_LoadAndValidate(CPUState* ctx) {
    const u32 data = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = data;
    /* the map-data object (r13-0x4280) */
    const u32 obj = g_u32(ctx, G_CARDMAPDATA_OBJ);
    ctx->gpr[31] = obj;
    if (obj != 0) {
        /* free old buffers, decompress the PRS data into the object and validate the stage id */
        guest_call(ctx, PSO3_TCardMapData_ReleaseBuffers, obj);
        guest_call(ctx, PSO3_PRS_Decompress, data, obj);
        ctx->gpr[0] = 1;
        g_w32(ctx, obj + MAPDATA_LOADED, 1);
        guest_call(ctx, PSO3_MapData_ValidateStageId, obj);
        if (g_u32(ctx, obj + MAPDATA_DECK_EDIT_FLAG) != 0) guest_call(ctx, PSO3_DeckEdit_LoadState, obj);
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80286044 PSO3_MapData_LoadCompressed (32 instructions). Reads a compressed map file into a 0x1000 buffer and, on success, decompresses and validates it into the target. */
void port_MapData_LoadCompressed(CPUState* ctx) {
    const u32 target = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[30] = target;
    /* build the map file name (0x20 bytes) on the stack */
    guest_call(ctx, PSO3_MapData_BuildFilename, target, sp + STK_FILENAME, 0x20, arg4);
    /* read the file into a temporary 0x1000-byte buffer */
    const u32 buf = guest_call(ctx, PSO3_OperatorNew_800A5494, 0x1000);
    ctx->gpr[31] = buf;
    if ((s32)guest_call(ctx, PSO3_File_Read_8004D528, sp + STK_FILENAME, buf) > 0) {
        guest_call(ctx, PSO3_PRS_Decompress, buf, target);
        guest_call(ctx, PSO3_MapData_ValidateStageId, target);
        guest_call(ctx, PSO3_DeckEdit_LoadState, target);
    }
    /* free the temporary buffer */
    guest_call(ctx, PSO3_OperatorDelete_800A546C, buf);
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/** 80291E34 PSO3_TCardEffectPool_Dtor (30 instructions). Destructor: clears emitter and effect slots, releases the global, runs the base dtor, frees when flagged. */
void port_TCardEffectPool_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TCardEffectPool);
        guest_call(ctx, PSO3_TCardEffectPool_ClearEmitterSlots, self);
        u32 r3 = guest_call(ctx, PSO3_TCardEffectPool_ClearEffectSlots, self);
        g_w32(ctx, self + 0xC8, 0);
        g_w32(ctx, self + 0x1C, 0);
        guest_call(ctx, PSO3_Object_ReleaseGlobal4220, r3);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802CB56C PSO3_DeckID_SetIfBattleMode2 (25 instructions). If battle flag 2 is set and 0 <= id < 10, sets the deck id (0x29 or 0x28 by a global). */
void port_DeckID_SetIfBattleMode2(CPUState* ctx) {
    const u32 id = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = id;
    /* only in battle mode 2 and for ids 0..9 */
    const u32 mode = guest_call(ctx, PSO3_Battle_Is440cEq2);
    if (mode != 0 && (s32)id >= 0 && id < 0xA) {
        /* deck kind 0x29 if the story-side word is set, else 0x28 */
        const u32 kind = g_u32(ctx, G_STORY_SIDE_WORD) != 0 ? 0x29 : 0x28;
        ctx->gpr[4] = id;
        guest_call(ctx, PSO3_DeckID_Set, kind, id);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802CB9C8 PSO3_MapData_BuildBinFilenameForScene (27 instructions). Builds the map bin filename for scene 0x14 (index 0) or 0x15 (index 1); other scenes return 0. */
void port_MapData_BuildBinFilenameForScene(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* scene 0x14 -> index 0, scene 0x15 -> index 1, any other scene -> 0 */
    const s32 scene = (s32)guest_call(ctx, PSO3_Scene_GetCurrentId_802304C4);
    if (scene != 0x14 && scene != 0x15) {
        ctx->gpr[3] = 0;
    } else if (scene == 0x14) {
        guest_call(ctx, PSO3_MapData_BuildBinFilename, 0);
    } else {
        guest_call(ctx, PSO3_MapData_BuildBinFilename, 1);
    }
    port_frame_leave(ctx, 0x10);
}

/** 802CBA34 PSO3_Scenario_LoadBattleMapTexture (29 instructions). Returns a path/name pointer: a fixed string (card battle or not) when the battle flag is clear, else the current scenario's built DAT path (0 if none). */
void port_Scenario_LoadBattleMapTexture(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* battle flag clear: return the fixed map texture name (card battle or not) */
    if (guest_call(ctx, PSO3_Battle_Is440cEq2) == 0) {
        const u32 card = guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C);
        ctx->gpr[4] = 0x80420000u;                                      /* lis r4, -0x7fbe */
        if (card == 0) {
            ctx->gpr[3] = STR_BATTLE_MAP_OFF;                                  /* lis -0x7fbe; addi 0x2394 */
        } else {
            ctx->gpr[3] = STR_BATTLE_MAP_ON;                                  /* lis -0x7fbe; addi 0x2368 */
        }
    } else {
        /* else build the DAT path of the current scenario (0 if none) */
        const u32 scenario = guest_call(ctx, PSO3_Scenario_GetCurrent);
        if (scenario == 0) {
            ctx->gpr[3] = 0;
        } else {
            const u32 obj = g_u32(ctx, scenario + SCENARIO_DAT_OBJ);
            if (obj == 0) ctx->gpr[3] = 0;
            else guest_call(ctx, PSO3_Scenario_BuildDatPath18, obj);
        }
    }
    port_frame_leave(ctx, 0x10);
}

/** 802CCFC0 PSO3_TCFigureCamFocus_Create (31 instructions). Creates a 0x58-byte cam-focus figure with the five arguments unless the F0 flag or the global test is set; returns the constructed object (or the failing check's value). */
void port_TCFigureCamFocus_Create(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5], a6 = ctx->gpr[6], a7 = ctx->gpr[7];
    const u32 saved_r27 = ctx->gpr[27];
    const u32 saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[27] = a3; ctx->gpr[28] = a4; ctx->gpr[29] = a5; ctx->gpr[30] = a6; ctx->gpr[31] = a7;
    /* only when neither the F0 flag nor the global test blocks it: allocate 0x58 bytes and construct */
    if (guest_call(ctx, PSO3_Object_SetFlagF0, 0) == 0 && guest_call(ctx, PSO3_Global_Test3fbc) == 0) {
        const u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x58);
        if (obj != 0) guest_call(ctx, PSO3_TCFigureCamFocus_Ctor, obj, a3, a4, a5, a6, a7);
    }
    ctx->gpr[27] = saved_r27;
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 802CDF98 PSO3_TCFigureCreatureBase_MoveEffectTask_New (30 instructions). Allocates 0x54 bytes and constructs a MoveEffectTask (8th arg on the stack); returns 0 if alloc fails. */
void port_TCFigureCreatureBase_MoveEffectTask_New(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5], a6 = ctx->gpr[6];
    const u32 a7 = ctx->gpr[7], a8 = ctx->gpr[8], a9 = ctx->gpr[9], a10 = ctx->gpr[10];
    const u32 saved_r24 = ctx->gpr[24], saved_r25 = ctx->gpr[25], saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[24] = a3; ctx->gpr[25] = a4; ctx->gpr[26] = a5; ctx->gpr[27] = a6;
    ctx->gpr[28] = a7; ctx->gpr[29] = a8; ctx->gpr[30] = a9; ctx->gpr[31] = a10;
    /* allocate 0x54 bytes */
    const u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x54);
    ctx->gpr[3] = obj;
    /* the 8th ctor argument goes on the stack */
    if (obj) {
        g_w32(ctx, sp + STK_STACK_ARG, a10);
        guest_call(ctx, PSO3_TCFigureCreatureBase_MoveEffectTask_Ctor, obj, a3, a4, a5, a6, a7, a8, a9);
    }
    ctx->gpr[24] = saved_r24; ctx->gpr[25] = saved_r25; ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27;
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/** 802CE010 PSO3_TCFigureEffectRBoss_Create (26 instructions). Allocates 0x44 bytes and constructs a figure effect (RBoss) with the five arguments. */
void port_TCFigureEffectRBoss_Create(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5], a6 = ctx->gpr[6], a7 = ctx->gpr[7];
    const u32 saved_r27 = ctx->gpr[27];
    const u32 saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[27] = a3;
    ctx->gpr[28] = a4;
    ctx->gpr[29] = a5;
    ctx->gpr[30] = a6;
    ctx->gpr[31] = a7;
    /* allocate 0x44 bytes and construct with the five arguments */
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x44);
    if (obj != 0) obj = guest_call(ctx, PSO3_TCFigureEffectRBoss_Ctor, obj, a3, a4, a5, a6, a7);
    ctx->gpr[27] = saved_r27;
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    ctx->gpr[3] = obj;
    port_frame_leave(ctx, 0x20);
}

/** 802CF930 PSO3_TCFigureCreature_CreateForPlayerSub8C (29 instructions). Creates a figure creature for the card id of a player sub-object; returns 1 on success, else 0. */
void port_TCFigureCreature_CreateForPlayerSub8C(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    u32 result = 0;
    /* needs the creature global (r13-0x4034) and the F0 flag clear */
    if (g_u32(ctx, G_GLOBAL_BUFFERS8C_MODEL2) != 0 && guest_call(ctx, PSO3_Object_SetFlagF0, 0) == 0) {
        /* card id of the player sub-object; 0 = nothing to create */
        const u32 card = guest_call(ctx, PSO3_Battle_GetCardIdFromPlayerSub8C, self);
        if (card != 0) {
            const u32 r3 = guest_call(ctx, PSO3_TCFigureCreature_CreateWithMotionAndAlloc, g_u32(ctx, G_OBJ_LAYER_UI_MAIN), card);
            result = r3 != 0;
        }
    }
    ctx->gpr[3] = result;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802D13B8 PSO3_CFigureEvent_Spawn (27 instructions). Allocates 0x34 bytes and constructs the figure event with position args and f1; returns 0 if alloc fails. */
void port_CFigureEvent_Spawn(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5];
    const double f1 = ctx->fpr[1];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const double saved_f31 = ctx->fpr[31], saved_ps31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    /* keep f1 (the float argument) in f31 across the calls */
    ctx->fpr[31] = f1;
    ctx->gpr[28] = a3; ctx->gpr[29] = a4; ctx->gpr[30] = a5;
    /* allocate 0x34 bytes */
    const u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x34);
    ctx->gpr[31] = obj;
    ctx->gpr[3] = obj;
    if (obj) {
        /* construct with the global and the three position arguments, f1 restored from f31 */
        const u32 g = guest_call(ctx, PSO3_Global_GetEither);
        ctx->fpr[1] = ctx->fpr[31];
        guest_call(ctx, PSO3_TObject_CtorWithPositionA, obj, g, a3, a4, a5);
    }
    ctx->fpr[31] = saved_f31; ctx->ps1[31] = saved_ps31;
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 802E12AC PSO3_TCFigureDBoss_UpdatePoseForHandCards (31 instructions). Resets the pose to -2; unless arg6 is set, switches to pose 5 when the owner holds card 0x2A9 or 0x2BA. */
void port_TCFigureDBoss_UpdatePoseForHandCards(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg6 = ctx->gpr[6];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (arg6 != 0) {
        guest_call(ctx, PSO3_TCFigureBoss_UpdateSub20, self, DBOSS_POSE_RESET);
    } else {
        guest_call(ctx, PSO3_TCFigureBoss_UpdateSub20, self, DBOSS_POSE_RESET);
        if (guest_call(ctx, PSO3_TCFigureCreatureBase_OwnerHasCardInHand, self, DBOSS_CARD_HAND_POSE_A) != 0 ||
            guest_call(ctx, PSO3_TCFigureCreatureBase_OwnerHasCardInHand, self, DBOSS_CARD_HAND_POSE_B) != 0)
            guest_call(ctx, PSO3_TCFigureBoss_UpdateSub20, self, DBOSS_POSE_HAND_CARD);
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802E1328 PSO3_TCFigureDBoss_SpawnState4Effects (34 instructions). In state 4 spawns two move-effect tasks (ids 0xF0 and 0x109). */
void port_TCFigureDBoss_SpawnState4Effects(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (g_s16(ctx, self + DBOSS_POSE_STATE) == 4) {
        const u32 a = DBOSS_EFFECT_ARG_A;
        const u32 b = DBOSS_EFFECT_ARG_B;
        guest_call(ctx, PSO3_TCFigureCreatureBase_MoveEffectTask_New, self, 0xF0, 0, 0x1D, a, 0xFFFFFFFFu, b, 1);
        guest_call(ctx, PSO3_TCFigureCreatureBase_MoveEffectTask_New, self, 0x109, 0, 0x1D, a, 0xFFFFFFFFu, b, 1);
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802E169C PSO3_TCFigureDBoss_Ctor (34 instructions). Runs the creature-base ctor, sets vtable/state and the DBoss stat fields, bumps a global counter. */
void port_TCFigureDBoss_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TCFigureCreatureBase_Ctor, self);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TCFigureDBoss);
    g_w32(ctx, self, g_u32(ctx, G_TCFIGURE_DBOSS_VTABLE_PTR));
    guest_call(ctx, PSO3_TCFigureCreatureBase_Set_1EC, self, 0);
    g_w16(ctx, self + DBOSS_FIELD_206, 0x1C);
    set_fpr(ctx, 0, g_f32(ctx, CONST_F32_0_0));
    g_w16(ctx, self + DBOSS_FIELD_20A, 0x55);
    g_w16(ctx, self + DBOSS_FIELD_210, 0x19);
    write_f32(ctx, self + DBOSS_FIELD_1F8, ctx->fpr[0]);
    write_f32(ctx, self + DBOSS_FIELD_20C, ctx->fpr[0]);
    g_w16(ctx, self + DBOSS_FIELD_214, 0xFA);
    g_w32(ctx, G_TCFIGURE_DBOSS_CTOR_COUNT, g_u32(ctx, G_TCFIGURE_DBOSS_CTOR_COUNT) + 1);
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802ED438 PSO3_PlyMotionSet_Battle_LoadForPlayer (29 instructions). Loads motion sets 0 and 1 once each (guarded by global bits); returns 1. */
void port_PlyMotionSet_Battle_LoadForPlayer(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* motion set 0, once (global bit 1) */
    if (guest_call(ctx, PSO3_TPlayerMotionCtrlB_TestGlobalBit1) == 0) {
        guest_call(ctx, PSO3_TPlayerMotionCtrlB_SetGlobalBit1);
        guest_call(ctx, PSO3_PlyMotionSet_LoadMotions, self, 0, 0, 0);
    }
    /* motion set 1, once (global bit 2) */
    if (guest_call(ctx, PSO3_TPlayerMotionCtrlB_TestGlobalBit2) == 0) {
        guest_call(ctx, PSO3_TPlayerMotionCtrlB_SetGlobalBit2);
        guest_call(ctx, PSO3_PlyMotionSet_LoadMotions, self, 1, 1, 0);
    }
    ctx->gpr[3] = 1;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8030E72C PSO3_TObjCityWarpOff_Ctor (32 instructions). Runs the field-base ctor, installs the vtable, calls vtable slot 0x1C(self, arg5), then fetches two BinModel entries; returns self. */
void port_TObjCityWarpOff_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg5;
    guest_call(ctx, PSO3_TObjFieldBase_Ctor, self, arg4, arg5);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjCityWarpOff);
    g_w32(ctx, self, g_u32(ctx, G_CLASSNAME_PTR_TOBJCITYWARPOFF));
    const u32 method = g_u32(ctx, g_u32(ctx, self + OBJ_VTABLE) + VT_INIT);
    ctx->gpr[12] = method; ctx->ctr = method;
    guest_call(ctx, method, self, arg5);
    u32 r3 = guest_call(ctx, PSO3_BinModel_GetEntry_8001B6B0, g_u32(ctx, G_LWAPE_OFF_BINMODEL), 0);
    g_w32(ctx, self + TBL_MODEL, r3);
    r3 = guest_call(ctx, PSO3_BinModel_GetEntryAux0C_8001B69C, g_u32(ctx, G_LWAPE_OFF_BINMODEL), 0);
    g_w32(ctx, self + TBL_TEXLIST, r3);
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}
