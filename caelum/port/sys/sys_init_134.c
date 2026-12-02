/* Hot-function batch134 (2026-11-28 recordings audit): next 50 functions of the list (earlier-audit leftovers first, by calls) (pso_ep3_ports_batch134.md). */
#include "port.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* helper from draft 3 */
#include "enhance_ar.h"   /* enhance_ar_info_text: LR-hook helper used by 800F0600 */

/* Field offsets of the objects this file touches (class prefix = the object's role). */
enum {
    TOBJ_VTABLE = 0x18,          /* every TObject: -> its vtable */
    QUESTCOL_ID = 6,             /* TObjQuestCol: u16 object id */
    RAINCTRL_MODE = 0x1C,        /* TObjRainCtrl: mode word (set to 2) */
    NET_CONNECTED = 0x3910, /* network connection: non-zero when packets may be sent */
    SND98_CONN_ROSTER = 0x3988, /* network connection: copy of the player roster entry */
    VT_NET_SEND = 0x28,          /* connection vtable slot: send(self, packet, size) */
    ITEM_VT_GET_COUNT = 0x90,    /* item vtable slot: stack count */
    ITEM_VT_REDUCE = 0x94,       /* item vtable slot: reduce the stack by `amount` */
    ITEM_VT_DESTROY = 0x74,      /* item vtable slot: called when the stack is used up */
    INV_ITEM_COUNT = 0x1C,       /* inventory: s16 number of items */
    SAVE_SLOT_IDENTITY = 4,         /* save block: the first slot record starts here */
    SAVE_SLOT_STRIDE = 0x39B4,     /* save block: size of one player slot record */
    SAVE_SLOT_GAMEDATA = 0x420,  /* slot: game data of the player */
    SAVE_IDENTITY_SIZE = 0x41C,  /* size of the identity block of a slot */
    SAVE_GAMEDATA_SIZE = 0x358C, /* size of the game data of a slot */
    IDENT_NAME = 0x370,          /* identity record: the character name / appearance */
    SPAWN_POS = 0xC,             /* spawn record: position xyz */
    SPAWN_PARAMS = 0x24,         /* spawn record: parameters (QOp_8C stores the radius first) */
    SPAWN_FLAGS = 0x30,          /* spawn record: raw flags word */
    STK_SPAWN_RECORD = 8,        /* QOp_8C: spawn record on the stack */
    STK_I2F_PAIRS = 0x48,        /* QOp_8C: int-to-float scratch pairs (8 bytes each) */
    SND98_FRAME = 0x2AA0,        /* Snd98 packet: stack frame size */
    SND98_PKT_SIZE = 0x2A78,     /* Snd98 packet: size in bytes */
    SND98_STK_PKT = 8,           /* Snd98 packet start: +0 command, +1 flag, +2 u16 size */
    SND98_STK_SIZE = 0xA,
    SND98_STK_BODY = 0xC,        /* copy of the roster entry */
    SND98_STK_CARD_BLOCK = 0x428,
    SND98_STK_TRADE = 0x544,
    SND98_STK_PROFILE = 0x55C,
    SND98_LIST_WORDS = 0x600,    /* packet-relative: item list words */
    SND98_STK_AUTOREPLY_FLAG = 0x680,
    SND98_STK_AUTOREPLY_TEXT = 0x684,
    SND98_STK_EXTRA = 0x884,     /* 0x21FC bytes */
    ZONDE_SIZE = 0x13C,          /* TCCTecZonde object size */
    ZONDE_EFF_SIZE = 0x260,      /* TTecZondeEff object size */
    ZONDE_GI_SIZE = 0x40,        /* TTecGiZondeEff object size */
    SAVE_SLOT_CREATED = 0x39B0,  /* slot: creation time, seconds since 2000 */
    SAVE_SLOT_IN_USE = 0x39AC,   /* slot: 1 once the slot holds a character */
    ZONDE_LEVEL = 0xC4,          /* TCCTecZonde: s16 technique level */
    ZONDE_VARIANT = 0xC6,        /* TCCTecZonde: s16 spell variant 0..5 */
    ZONDE_FIELDOBJ_ID = 0xC8,    /* TCCTecZonde: u16 id of the field object */
    ZONDE_PARAMS = 0xCC,         /* TCCTecZonde: tech parameter block, first f32 = power */
    ZONDE_LEVEL_BONUS = 0xF0,    /* TCCTecZonde: s16 bonus added per level */
    ZONDE_ORIGIN = 0x130,        /* TCCTecZonde: origin xyz */
    ZONDE_FIELDOBJ = 0x1C        /* TCCTecZonde: looked-up field object */
};
/* Small-data (r13-relative) globals. */
enum {
    SD_ITEMREC_FILE_A = -0x5418,  /* -> save file buffer, written by the char-slot code */
    SD_ITEMREC_FILE_B = -0x5414,  /* -> second save file buffer (source side of a transfer) */
    SD_CARD_READING = -0x5ECC,    /* 1 while the memory card is being read */
    RECV_BUFFER = -0x55E0,        /* network receive buffer pointer */
    SD_SHOP_CLEARED = -0x5164     /* s32, cleared on shutdown */
};
/* int-to-float trick: high word 0x43300000 + (value ^ 0x80000000) read as f64, minus the f64 bias (2^52 + 2^31). */
#define INT2FLT_HI 0x43300000u
#define INT2FLT_FLIP 0x80000000u
/* Float constant pool entries used by TCCTecZonde_Update (values read with port_peek). */
#define ZONDE_F32_100     (GUEST_R2 - 0x6338)   /* f32 100.0: start height offset */
#define ZONDE_F32_500     (GUEST_R2 - 0x6334)   /* f32 500.0: start height of the first variant 5 point */
#define ZONDE_F32_13      (GUEST_R2 - 0x6330)   /* f32 13.0: random spread scale */
#define ZONDE_F32_RANDSCL (GUEST_R2 - 0x632C)   /* f32 3.0517578125e-05 (2^-15): rand() to 0..1 scale */
#define ZONDE_F32_0       (GUEST_R2 - 0x6328)   /* f32 0.0: compared against the vector length */
#define ZONDE_F32_0_5     (GUEST_R2 - 0x6324)   /* f32 0.5: default effect scale */
#define ZONDE_F32_1_2     (GUEST_R2 - 0x6320)   /* f32 1.2: variant 1 scale factor */
#define ZONDE_F32_1_4     (GUEST_R2 - 0x631C)   /* f32 1.4: variant 2 / 4 scale factor */
#define ZONDE_F32_5       (GUEST_R2 - 0x6318)   /* f32 5.0: scale of the first variant 5 effect */

/** 800BF604 PSO3_TObjQuestCol_Create (27 instructions). Allocates and constructs a quest-collision object (0xBC bytes) for the owner `arg3`, stores its id (halfword at +6, or -1 when allocation failed) through `out` and returns the object (0 on failure). Arguments: r3 = owner, r4 = out pointer. */
void port_TObjQuestCol_Create(CPUState* ctx) {
    const u32 owner = ctx->gpr[3], out = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = owner;
    ctx->gpr[31] = out;
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0xBC);                 /* PSO3_Heap_Alloc(0xBC) */
    if (obj) {
        const u32 ctor_arg = g_u32(ctx, G_SD_QUESTCOL_CTRL);
        obj = guest_call(ctx, PSO3_TObjQuestCol_Ctor, obj, ctor_arg, owner); /* PSO3_TObjQuestCol_Ctor(obj, r13-0x5630, owner) */
    }
    ctx->gpr[4] = obj;
    if (obj) g_w32(ctx, out, g_u16(ctx, obj + QUESTCOL_ID));
    else g_w32(ctx, out, 0xFFFFFFFFu);
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    ctx->gpr[3] = obj;
    port_frame_leave(ctx, 0x10);
}

/** 800BF720 PSO3_TObjQuestCol_Ctor (17 instructions). Constructor: runs the base constructor, installs the vtable
 *  (0x8044F24C) at +0x18 and copies the small-data word at -0x7B0C(r13) into the first field. Returns self. */
void port_TObjQuestCol_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObjQuestColBase_Ctor, self);
    g_w32(ctx, self + TOBJ_VTABLE, VTABLE_TObjQuestCol);               /* lis -0x7fbb; addi -0xdb4 */
    g_w32(ctx, self, g_u32(ctx, G_PTR_CLASSNAME_TOBJQUESTCOL));
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800C03F4 PSO3_TObjRainCtrl_Spawn (16 instructions). Unless the stubbed-mode flag is set, allocates a 0x20-byte rain controller and constructs it with the global at r13-0x5040. r3 = the constructed object, 0 if the allocation failed, or the (non-zero) stub flag. */
void port_TObjRainCtrl_Spawn(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    if (guest_call(ctx, PSO3_Mode_StubbedModeFlag) == 0) {
        guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x20);                       /* PSO3_Heap_Alloc(0x20) */
        if (ctx->gpr[3]) {
            const u32 ctor_arg = g_u32(ctx, G_GAME_OBJ_ROOT_D);
            guest_call(ctx, PSO3_TObjRainCtrl_Ctor, ctx->gpr[3], ctor_arg);  /* PSO3_TObjRainCtrl_Ctor(obj, global) */
        }
    }
    port_frame_leave(ctx, 0x10);
}

/** 800C0658 PSO3_TObjRainCtrl_Dtor (22 instructions). Rain controller destructor: sets the vtable (0x8044F358) at +0x18, runs the TObject destructor and frees the object when the delete flag (r4, signed halfword) is positive. Returns the object. */
void port_TObjRainCtrl_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + TOBJ_VTABLE, VTABLE_TObjRainCtrl);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);                    /* PSO3_TObject_Dtor(self, 0) */
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);   /* PSO3_Heap_Free(self) */
    }
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    ctx->gpr[3] = self;
    port_frame_leave(ctx, 0x10);
}

/** 800C06B0 PSO3_TObjRainCtrl_Ctor (19 instructions). Constructs the TObject base (self, parent = r4 passed through),
 * then sets the vtable at +0x18, the class word at +0 (small data -0x7AD8) and the mode word +0x1C = 2. Returns self. */
void port_TObjRainCtrl_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], parent = ctx->gpr[4];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, parent);
    g_w32(ctx, self + TOBJ_VTABLE, VTABLE_TObjRainCtrl);
    g_w32(ctx, self, g_u32(ctx, G_PTR_CLASSNAME_TOBJRAINCTRL));
    g_w32(ctx, self + RAINCTRL_MODE, 2);
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800C662C PSO3_SysTeardown_ResetTablesAndNpcs (25 instructions). Runs the teardown/reset calls in order; frees the
 * UI object stored at small data -0x5490 when set. No arguments are set up by the original (r3 is passed through). */
void port_SysTeardown_ResetTablesAndNpcs(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_Heap_FreeTo_Thunk3);
    guest_call(ctx, PSO3_SysInit_Table4aa048_Term);
    guest_call(ctx, PSO3_TObjPlayer_GetBySlot_Thunk15);
    guest_call(ctx, PSO3_Array5a60_Init12Strided);
    guest_call(ctx, PSO3_TItemPmtManager_ResetDropTables);
    guest_call(ctx, PSO3_Npc_DeleteAllQuestNpcs);
    const u32 obj = g_u32(ctx, G_QUEST_FILE_MODE_RUN);
    ctx->gpr[3] = obj;
    if (obj) guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, obj);
    guest_call(ctx, PSO3_Global_Clear5678);
    guest_call(ctx, PSO3_SysInit_Table81d0_Init);
    guest_call(ctx, PSO3_Global_Clear54a8);
    guest_call(ctx, PSO3_Global_Clear56b8);
    guest_call(ctx, PSO3_Global_Clear5648);
    guest_call(ctx, PSO3_Global_Set7ac0One);
    guest_call(ctx, PSO3_Global_Clear5618);
    guest_call(ctx, PSO3_Global_Clear5384);
    port_frame_leave(ctx, 0x10);
}

/** 800C8DFC PSO3_SysInit_Buffer55e0_Term (11 instructions). Frees the buffer pointed to by the small-data word -0x55e0(r13) and clears the pointer. */
void port_SysInit_Buffer55e0_Term(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10); (void)sp;
    guest_call(ctx, PSO3_OperatorDelete_800A546C, g_u32(ctx, SMALL_DATA(RECV_BUFFER)));   /* PSO3_OperatorDelete(buffer) */
    g_w32(ctx, SMALL_DATA(RECV_BUFFER), 0);
    port_frame_leave(ctx, 0x10);
}

/** 800CFFE8 PSO3_TObj_IsBattleOrSubOutsideListIfFlag (23 instructions). Returns 1 when the object does not have flag 0x100, passes its bit test, and the scene is a battle stage or a sub-scene outside the list; else 0. */
void port_TObj_IsBattleOrSubOutsideListIfFlag(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10); (void)sp;
    ctx->gpr[31] = self;
    u32 result = 0;
    if (guest_call(ctx, PSO3_TObj_HasFlag334_100, self) == 0) {
        if (guest_call(ctx, PSO3_Bits32_Test_Thunk17, self) != 0) {
            if (guest_call(ctx, PSO3_Scene_IsBattleOrSubOutsideList) != 0) result = 1;  /* PSO3_Scene_IsBattleOrSubOutsideList (no args; r3 = previous result) */
        }
    }
    ctx->gpr[3] = result;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800DBF58 PSO3_OperatorDelete_Thunk2 (26 instructions). Frees three globals: the array at -0x55C8(r13)
 *  (Array_DestroyAndFree2 with delete flag 1), then the plain blocks at -0x55AC and -0x55B0; each pointer is cleared. */
void port_OperatorDelete_Thunk2(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    ctx->gpr[3] = g_u32(ctx, G_SLOT_OBJ_ARRAY_4X18);
    if (ctx->gpr[3]) {
        guest_call(ctx, PSO3_Array_DestroyAndFree2, ctx->gpr[3], 1);
        g_w32(ctx, G_SLOT_OBJ_ARRAY_4X18, 0);
    }
    ctx->gpr[3] = g_u32(ctx, G_PLAYER_SAVE_TABLE);
    if (ctx->gpr[3]) {
        guest_call(ctx, PSO3_OperatorDelete_800A546C, ctx->gpr[3]);
        g_w32(ctx, G_PLAYER_SAVE_TABLE, 0);
    }
    ctx->gpr[3] = g_u32(ctx, G_CTRL_BLOCKS);
    if (ctx->gpr[3]) {
        guest_call(ctx, PSO3_OperatorDelete_800A546C, ctx->gpr[3]);
        g_w32(ctx, G_CTRL_BLOCKS, 0);
    }
    port_frame_leave(ctx, 0x10);
}

/** 800DBFC0 PSO3_Array_DestroyAndFree2 (22 instructions). Array delete: if self is non-null runs __destroy_arr
 *  (element size 0x18, destructor 0x800DC018, flags 4), then frees the block when (s16)arg4 > 0. Returns self. */
void port_Array_DestroyAndFree2(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        guest_call(ctx, SDK___destroy_arr, self, PSO3_Array4x4_Dtor /* lis -0x7ff2; addi -0x3fe8 */, 0x18, 4);
        if ((s16)flags > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800DC214 PSO3_PlayerSystem_Term (24 instructions). Shuts the player system down: clears three globals through
 *  their setters, clears -0x55B4 and -0x55A8, resets the PK defaults record (0x804A2DA8), frees the lock-on cursor
 *  model, the player motion data directory and a texture, then frees the globals via 0x800DBF58. */
void port_PlayerSystem_Term(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Global_Set55c4, 0);
    guest_call(ctx, PSO3_Global_Set55c0, 0);
    guest_call(ctx, PSO3_Global_Set55bc, 0);
    g_w32(ctx, SMALL_DATA(-0x55B4), 0);
    guest_call(ctx, PSO3_TPlyPK_SetDefaults, G_PLY_PK_INSTANCE);          /* lis -0x7fb6; addi 0x2da8 */
    g_w32(ctx, G_PLAYER_ITEM_ID_FLAGS, 0);
    guest_call(ctx, PSO3_LockOnCursor_FreeModel);
    guest_call(ctx, PSO3_PlyMotionData_FreeDir);
    guest_call(ctx, PSO3_Texture_ReleaseAndFree6);
    guest_call(ctx, PSO3_OperatorDelete_Thunk2);
    port_frame_leave(ctx, 0x10);
}

/** 800DE13C PSO3_TAngleAdvancer_Dtor (22 instructions). Destructor: sets the vtable (0x80450BB0) at +0x18, runs the base TObject destructor (without freeing) and frees the object when flag (r4, signed 16-bit) > 0. Returns this. */
void port_TAngleAdvancer_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10); (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    if (self != 0) {
        g_w32(ctx, self + TOBJ_VTABLE, G_MARKER_VTABLE);                   /* lis -0x7fbb; addi 0xbb0 */
        ctx->gpr[5] = 0x80450000u;
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);                  /* PSO3_TObject_Dtor(self, 0) */
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800EB0AC PSO3_Inventory_ConsumeStack (49 instructions). Takes `amount` (r6) from the item referenced by r5: if the item's count (vtable +0x90) exceeds the amount it calls vtable +0x94(amount); otherwise unequips it from player r4 when flagged, decrements the count halfword at r3+0x1c, calls vtable +0x74 and marks the UI object r5 for delete. */
void port_Inventory_ConsumeStack(CPUState* ctx) {
    const u32 inv = ctx->gpr[3], player = ctx->gpr[4], ref = ctx->gpr[5], amount = ctx->gpr[6];
    const u32 old27 = ctx->gpr[27], old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20); (void)sp;
    ctx->gpr[29] = ref; ctx->gpr[27] = inv; ctx->gpr[28] = player; ctx->gpr[30] = amount;
    const u32 item = guest_call(ctx, PSO3_ObjRef1C_GetIfAlive, ref);
    ctx->gpr[31] = item;
    if (item != 0 && (s32)amount >= 0) {
        u32 method = g_u32(ctx, g_u32(ctx, item + TOBJ_VTABLE) + ITEM_VT_GET_COUNT);
        ctx->gpr[12] = method; ctx->ctr = method;
        const u32 count = guest_call(ctx, method, item);
        if ((s32)(count - amount) > 0) {
            method = g_u32(ctx, g_u32(ctx, item + TOBJ_VTABLE) + ITEM_VT_REDUCE);
            ctx->gpr[12] = method; ctx->ctr = method;
            guest_call(ctx, method, item, amount);
        } else {
            if (guest_call(ctx, PSO3_TItem_TestFlagsDC_Thunk, item) != 0)
                guest_call(ctx, PSO3_TObjPlayer_UnequipItem, player, item);
            const u32 n = (u32)g_s16(ctx, inv + INV_ITEM_COUNT);
            ctx->gpr[4] = n;
            g_w16(ctx, inv + INV_ITEM_COUNT, n - 1);
            method = g_u32(ctx, g_u32(ctx, item + TOBJ_VTABLE) + ITEM_VT_DESTROY);
            ctx->gpr[12] = method; ctx->ctr = method;
            guest_call(ctx, method, item);
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, ref);
        }
    } else {
        ctx->gpr[3] = item;
    }
    ctx->gpr[27] = old27; ctx->gpr[28] = old28; ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 800EB170 PSO3_Inventory_UseOrConsume (30 instructions). r5 == -1: subtracts r6 from the player's stat (+0x20 of the record at r4+0x2b0); else looks up the item (r5) and consumes r6 from the stack. Returns 1 on success, 0 when the item is gone. */
void port_Inventory_UseOrConsume(CPUState* ctx) {
    const u32 inv = ctx->gpr[3], player = ctx->gpr[4], idx = ctx->gpr[5], amount = ctx->gpr[6];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20); (void)sp;
    ctx->gpr[29] = inv; ctx->gpr[30] = player; ctx->gpr[31] = amount;
    if ((s32)idx == -1) {
        guest_call(ctx, PSO3_Player_SubFromStat20, player, amount);
        ctx->gpr[3] = 1;
    } else {
        const u32 found = guest_call(ctx, PSO3_Item_GetFieldD8IfAlive_Thunk, inv, idx);
        ctx->gpr[5] = found;
        if (found == 0) {
            ctx->gpr[3] = 0;
        } else {
            guest_call(ctx, PSO3_Inventory_ConsumeStack, inv, player, found, amount);
            ctx->gpr[3] = 1;
        }
    }
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 800F0600 PSO3_SendCharDataPacket (90 instructions). If the connection (r3) has its flag at +0x3910, builds the 0x2A78-byte character-data packet (type 0x61, flags 4) from the character record r4, the blocks r5/r6, the item list r7, the name block r8, the info text r9 and the 0x21FC-byte block r10, byte-swaps it and sends it through the connection's vtable method 0x28 (network send), then frees it. r3 = the original r3 when the flag is clear. */
void port_SendCharDataPacket(CPUState* ctx) {
    const u32 self = ctx->gpr[3], charRec = ctx->gpr[4], block11c = ctx->gpr[5], struct1c = ctx->gpr[6], itemList = ctx->gpr[7];
    const u32 nameBlock = ctx->gpr[8], infoText = ctx->gpr[9], bigBlock = ctx->gpr[10];
    u32 old[8];
    for (unsigned i = 0; i < 8; i++) old[i] = ctx->gpr[24 + i];
    const u32 sp = port_frame_enter(ctx, 0x2AA0);
    ctx->gpr[31] = self; ctx->gpr[30] = charRec; ctx->gpr[24] = block11c; ctx->gpr[25] = struct1c;
    ctx->gpr[26] = itemList; ctx->gpr[27] = nameBlock; ctx->gpr[28] = infoText; ctx->gpr[29] = bigBlock;
    if (g_u32(ctx, self + NET_CONNECTED) != 0) {
        /* sanitise the appearance, copy the roster entry, build the packet */
        guest_call(ctx, PSO3_CharAppearance_ValidateAndFix, charRec + IDENT_NAME);
        guest_call(ctx, PSO3_PlayerRoster_CopyEntry_Tail, self + SND98_CONN_ROSTER, charRec);
        guest_call(ctx, PSO3_SlotData_Init_Thunk2, sp + SND98_STK_PKT);
        guest_call(ctx, SDK_memset, sp + SND98_STK_PKT, 0, SND98_PKT_SIZE);          /* memset(packet, 0, SND98_PKT_SIZE) */
        ctx->gpr[30] = sp + SND98_STK_BODY;
        g_w8(ctx, sp + SND98_STK_PKT, 0x61);                                  /* packet command */
        g_w8(ctx, sp + 9, 4);                                     /* flags */
        g_w16(ctx, sp + SND98_STK_SIZE, SND98_PKT_SIZE);                             /* length */
        guest_call(ctx, PSO3_PlayerRoster_CopyEntry_Tail, sp + SND98_STK_BODY, self + SND98_CONN_ROSTER);
        guest_call(ctx, PSO3_Net_CopyBlock11c, sp + SND98_STK_CARD_BLOCK, block11c);
        guest_call(ctx, PSO3_Struct1c_CopyWords2, sp + SND98_STK_TRADE, struct1c);
        guest_call(ctx, SDK_strncpy, sp + SND98_STK_PROFILE, infoText, 0xAC);       /* strncpy(info text) */
        /* CHECK: LR hook at 800F06B8 - enhance_ar_hooks.h post-processes this strncpy ('$' -> 9) when the caller LR is 800F06B8;
         * guest_call's sentinel LR bypasses it, so the host helper is called as port_Net_Snd98_LeaveGameCharData_q77 does (needs #include "enhance_ar.h") */
        enhance_ar_info_text(ctx, sp + SND98_STK_PROFILE, 0xAC);
        for (u32 i = 0; i < g_u8(ctx, itemList + 1); i++) {             /* cmpw r6, lbz 1(r26): count re-read each pass */
            g_w32(ctx, sp + SND98_STK_PKT + SND98_LIST_WORDS + 4 * i, g_u32(ctx, itemList + 4 + 4 * i));
        }
        g_w32(ctx, sp + SND98_STK_AUTOREPLY_FLAG, g_u8(ctx, nameBlock + 1));
        guest_call(ctx, SDK_strncpy, sp + SND98_STK_AUTOREPLY_TEXT, nameBlock + 4, 0x1FF);  /* strncpy(name, r8 + 4, 0x1FF) */
        g_w16(ctx, sp + SND98_STK_SIZE, SND98_PKT_SIZE);
        guest_call(ctx, PSO3_TItem_Nop_d, sp + SND98_STK_BODY);
        guest_call(ctx, SDK_memmove, sp + SND98_STK_EXTRA, bigBlock, 0x21FC);    /* memmove(packet + 0x87C, r10, 0x21FC) */
        guest_call(ctx, PSO3_ByteSwap32And16Alt2, sp + SND98_STK_PKT);
        /* send through the connection vtable, then free the packet */
        const u32 vt = g_u32(ctx, self + TOBJ_VTABLE);
        const u32 method = g_u32(ctx, vt + VT_NET_SEND);
        ctx->gpr[12] = method; ctx->ctr = method;
        guest_call(ctx, method, self, sp + SND98_STK_PKT, SND98_PKT_SIZE);            /* connection->Send(packet, SND98_PKT_SIZE) */
        guest_call(ctx, PSO3_SysFreeAndFree6, sp + SND98_STK_PKT, 0xFFFFFFFFu);
    }
    for (unsigned i = 0; i < 8; i++) ctx->gpr[24 + i] = old[i];
    port_frame_leave(ctx, 0x2AA0);
}

/** 800F224C PSO3_ByteSwapU16At2U32At4Alt10 (13 instructions). Byte-swaps the u16 at self+2, then the u32 at +4 /
 * u16 at +6 block (PSO3_ByteSwap_U16At2_U32At4 on self+4). Returns the last callee's r3. */
void port_ByteSwapU16At2U32At4Alt10(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16AtPlus2_Dup, self);
    guest_call(ctx, PSO3_ByteSwap_U16At2_U32At4, self + 4);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800F2280 PSO3_Nop_Thunk9 (13 instructions). Calls the empty function 0x80026208 on the sub-object at +4 and returns self. */
void port_Nop_Thunk9(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Nop_80026208, self + 4);
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800F3850 PSO3_ByteSwapMultiAlt2 (19 instructions). Byte-swaps a network structure in place: the halfword at +2, the header at +4, and the sub-blocks at +0xC, +0x14 and +0xEC. r3 = whatever the last swap returns. */
void port_ByteSwapMultiAlt2(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16AtPlus2_Dup, self);
    guest_call(ctx, PSO3_ByteSwap_U16At2_U32At4, self + 4);
    guest_call(ctx, PSO3_ByteSwap32InPlace_ThunkN, self + 0xC);
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + 0x14);
    guest_call(ctx, PSO3_ByteSwapU16At2U32At4And32, self + 0xEC);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800F38EC PSO3_ByteSwap32InPlace_ThunkN (13 instructions). Byte-swaps the two words at self and self+4. */
void port_ByteSwap32InPlace_ThunkN(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10); (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap32InPlace, self);
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + 4);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800F3934 PSO3_NopAndConstructArray (17 instructions). Two empty constructor stubs (self+4, self+0xC), then
 * constructs the array at self+0xEC. Returns self. */
void port_NopAndConstructArray(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Nop_80026208, self + 4);
    guest_call(ctx, PSO3_Stub_Nop_CF, self + 0xC);
    guest_call(ctx, PSO3_ConstructArray_Thunk9, self + 0xEC);
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800F3C44 PSO3_ByteSwap16At2And32Alt20 (15 instructions). Byte-swaps the halfword at +2 and the words at +0x44 and +0x48. */
void port_ByteSwap16At2And32Alt20(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10); (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16AtPlus2_Dup, self);
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + 0x44);
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + 0x48);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800F48B4 PSO3_ByteSwap16At2_Thunk17 (8 instructions). Thunk: byte-swaps the u16 at r3+2 (r3 passed through). */
void port_ByteSwap16At2_Thunk17(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_ByteSwap16AtPlus2_Dup, self);
    port_frame_leave(ctx, 0x10);
}

/** 800F59DC PSO3_Net_SndPsoData2 (44 instructions). Builds a debug string (sprintf of the first data byte and the
 * type into a local buffer), and when the connection at self+0x3910 is non-zero builds packet
 * { 0x62, type, size = len+4 (u16) , data[len] } at sp+0x88, byte-swaps its header and sends it through vtable slot 0x28
 * of the object at self+0x18: method(self, packet, size). Args: r3 self, r4 type, r5 data, r6 length. */
void port_Net_SndPsoData2_h134(CPUState* ctx) {
    const u32 self = ctx->gpr[3], type = ctx->gpr[4], data = ctx->gpr[5], len = ctx->gpr[6];
    const u32 old27 = ctx->gpr[27], old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x4B0);
    ctx->gpr[27] = self; ctx->gpr[28] = type; ctx->gpr[29] = data; ctx->gpr[30] = len;
    const u32 first = (u32)(s32)(s8)g_u8(ctx, data);
    ctx->cr &= ~0x02000000u;                                        /* crclr 6 (variadic call) */
    guest_call(ctx, SDK_sprintf, sp + 8, G_FMT_PSO_DATA2 /* lis -0x7fc1; addi -0x690 */, first, len, type);
    if (g_u32(ctx, self + NET_CONNECTED) != 0) {
        const u32 size = len + 4;
        ctx->gpr[31] = size & 0xFFFF;
        g_w8(ctx, sp + 0x88, 0x62);
        g_w8(ctx, sp + 0x89, type);
        g_w16(ctx, sp + 0x8A, size);
        guest_call(ctx, SDK_memmove, sp + 0x8C, data, len);
        guest_call(ctx, PSO3_ByteSwap16At2_Thunk26, sp + 0x88);
        const u32 method = g_u32(ctx, g_u32(ctx, self + TOBJ_VTABLE) + VT_NET_SEND);
        ctx->gpr[12] = method; ctx->ctr = method;
        guest_call(ctx, method, self, sp + 0x88, size & 0xFFFF);
    }
    ctx->gpr[27] = old27; ctx->gpr[28] = old28; ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x4B0);
}

/** 800F6DC4 PSO3_ByteSwap16At2_Thunk7 (20 instructions). Byte-swaps the halfword at +2, then runs PSO3_ByteSwapU16At2U32At4Alt2 on the 21 twelve-byte records starting at +4. */
void port_ByteSwap16At2_Thunk7(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20); (void)sp;
    ctx->gpr[29] = self;
    guest_call(ctx, PSO3_ByteSwap16AtPlus2_Dup, self);
    u32 offset = 0;
    for (u32 i = 0; i < 0x15; i++) {
        ctx->gpr[30] = i; ctx->gpr[31] = offset;
        guest_call(ctx, PSO3_ByteSwapU16At2U32At4Alt2, self + (offset + 4));
        offset += 0xC;
    }
    ctx->gpr[30] = 0x15; ctx->gpr[31] = offset;
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 800F6E48 PSO3_Rec8_Copy_b_Thunk12 (23 instructions). Copies a record: word at +0, then 21 sub-records of 12 bytes
 * (offsets +4 .. +0xFF) with PSO3_Rec8_Copy_b_Thunk5(dst, src). Returns dst. */
void port_Rec8_Copy_b_Thunk12(CPUState* ctx) {
    const u32 dst = ctx->gpr[3], src = ctx->gpr[4];
    const u32 old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    u32 d = dst + 4, s = src + 4;
    const u32 end = dst + 0x100;
    ctx->gpr[28] = dst; ctx->gpr[30] = d; ctx->gpr[29] = s; ctx->gpr[31] = end;
    g_w32(ctx, dst, g_u32(ctx, src));
    do {
        guest_call(ctx, PSO3_Rec8_Copy_b_Thunk5, d, s);
        d += 0xC; s += 0xC;
        ctx->gpr[30] = d; ctx->gpr[29] = s;
    } while (d < end);
    ctx->gpr[3] = dst;
    ctx->gpr[28] = old28; ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 800F7E90 PSO3_ByteSwapU16At2U32At4Alt (13 instructions). Same as 800F224C: swap u16 at self+2, then the
 * U16At2/U32At4 block at self+4. */
void port_ByteSwapU16At2U32At4Alt(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16AtPlus2_Dup, self);
    guest_call(ctx, PSO3_ByteSwap_U16At2_U32At4, self + 4);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800F7EC4 PSO3_Rec8_Copy_bViaThunk2 (22 instructions). Copies a record: first part via PSO3_Rec8_Copy_bViaThunk
 * (dst, src), then 8 words at offsets +0xC .. +0x2C (pairs at +4 / +8 of each 8-byte step from +8). Returns dst. */
void port_Rec8_Copy_bViaThunk2(CPUState* ctx) {
    const u32 dst = ctx->gpr[3], src = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = dst; ctx->gpr[31] = src;
    guest_call(ctx, PSO3_Rec8_Copy_bViaThunk, dst, src);
    u32 s = src + 8, d = dst + 8;
    for (int i = 0; i < 4; i++) {
        const u32 w4 = g_u32(ctx, s + 4);
        s += 8;
        const u32 w8 = g_u32(ctx, s);
        g_w32(ctx, d + 4, w4);
        d += 8;
        g_w32(ctx, d, w8);
    }
    ctx->gpr[3] = dst;
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800F7F1C PSO3_Rec8_Copy_bViaThunk (16 instructions). Copies the first word of the source record, then the rest
 *  through Rec8_Copy_b(self+4, src+4). Returns self. */
void port_Rec8_Copy_bViaThunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3], src = ctx->gpr[4];
    const u32 old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    g_w32(ctx, self, g_u32(ctx, src));
    guest_call(ctx, PSO3_Rec8_Copy_b, self + 4, src + 4);
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8010727C PSO3_QOp_8C_at_coords_call (58 instructions). Quest opcode: reads 5 consecutive script registers
 * (index masked to 0..255, register file pointer at small data -0x5508) starting at index r3: the first four are
 * converted int->float into a spawn record (x +0x14, y +0x18, z +0x1C, radius +0x2C), the fifth is stored raw at +0x38;
 * then PSO3_TObjQuestCol_Create(record, &register[first]). */
void port_QOp_8C_at_coords_call(CPUState* ctx) {
    const u32 index = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x70);
    ctx->gpr[31] = index;
    guest_call(ctx, PSO3_SpawnRecord_Init, sp + STK_SPAWN_RECORD);
    const u32 regs = g_u32(ctx, G_QOPC_REGS_PTR);
    const double bias = read_f64(ctx, G_I2F_BIAS_SIGNED /* lis -0x7fc1; lfd -0x88 */);
    static const u32 outOff[4] = { STK_SPAWN_RECORD + SPAWN_POS, STK_SPAWN_RECORD + SPAWN_POS + 4, STK_SPAWN_RECORD + SPAWN_POS + 8, STK_SPAWN_RECORD + SPAWN_PARAMS };
    static const u32 tmpOff[4] = { STK_I2F_PAIRS, STK_I2F_PAIRS + 8, STK_I2F_PAIRS + 0x10, STK_I2F_PAIRS + 0x18 };
    u32 firstOff = 0;
    for (int i = 0; i < 4; i++) {
        const u32 off = ((index + i) << 2) & 0x3FC;
        if (i == 0) firstOff = off;
        const u32 v = g_u32(ctx, regs + off);
        g_w32(ctx, sp + tmpOff[i], INT2FLT_HI);
        g_w32(ctx, sp + tmpOff[i] + 4, v ^ INT2FLT_FLIP);
        const double f0 = (float)(read_f64(ctx, sp + tmpOff[i]) - bias);
        set_fpr(ctx, 0, f0);
        write_f32(ctx, sp + outOff[i], f0);
    }
    set_fpr(ctx, 1, bias);
    g_w32(ctx, sp + STK_SPAWN_RECORD + SPAWN_FLAGS, g_u32(ctx, regs + (((index + 4) << 2) & 0x3FC)));
    ctx->gpr[31] = index + 4;
    guest_call(ctx, PSO3_TObjQuestCol_Create, sp + STK_SPAWN_RECORD, regs + firstOff);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x70);
}

/** 8010D37C PSO3_SysInit_Table6ee8_Term (8 instructions). Calls PSO3_SysInit_Table6ee8_Init (fills the 18-word table with -1). */
void port_SysInit_Table6ee8_Term(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_SysInit_Table6ee8_Init);
    port_frame_leave(ctx, 0x10);
}

/** 80111414 PSO3_SysInit_SubHeap5428_Term (12 instructions). Destroys the sub-heap object at -0x5428(r13)
 *  (SubHeap_Dtor with delete flag 1) and clears the pointer. */
void port_SysInit_SubHeap5428_Term(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_SubHeap_Dtor, g_u32(ctx, G_FREE_TABLE_A_HEAP_8057CAF8), 1);
    g_w32(ctx, G_FREE_TABLE_A_HEAP_8057CAF8, 0);
    port_frame_leave(ctx, 0x10);
}

/** 80114508 PSO3_MemCard_ReadCharFile (99 instructions). Reads the character save file from the memory card into a
 *  temporary 0x1596C-byte buffer, reads the system file, decrypts the 0x1156C-byte character block found at +0x2048 and
 *  checks its CRC32 (stored in its first word). The two 16-byte names at +0x1152C / +0x1153C of the block are copied
 *  to arg3 / arg4. Returns 1 when the CRC matches, 0 on any failure. -0x5ECC(r13) is 1 while the card is being read. */
void port_MemCard_ReadCharFile(CPUState* ctx) {
    const u32 name1 = ctx->gpr[3], name2 = ctx->gpr[4];
    const u32 old26 = ctx->gpr[26], old27 = ctx->gpr[27], old28 = ctx->gpr[28], old29 = ctx->gpr[29];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    const u32 kFileName = 0x80455458u;                  /* lis -0x7fbb; addi 0x5458 */
    ctx->gpr[29] = name1;
    ctx->gpr[30] = name2;
    const u32 buf = guest_call(ctx, PSO3_SysAlloc2_8002C6BC, 0x1596C);   /* lis 2; addi -0x6a94 */
    ctx->gpr[31] = buf;
    u32 err = guest_call(ctx, PSO3_MemCard_OpenByName, 0, kFileName, 1);
    ctx->gpr[28] = err;
    if (err == 0) {
        g_w32(ctx, SMALL_DATA(SD_CARD_READING), 1);
        guest_call(ctx, PSO3_MemCard_SetDiskGameCode, 0);
        err = guest_call(ctx, PSO3_MemCard_ReadFile, 0, kFileName, buf);
        ctx->gpr[28] = err;
        guest_call(ctx, PSO3_MemCard_ProbeDrawAndClose, 0);
        guest_call(ctx, PSO3_Card_GetDiskIDAndCopy, 0);
    }
    if (err != 0) {
        g_w32(ctx, SMALL_DATA(SD_CARD_READING), 0);
        guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, buf);
        ctx->gpr[3] = 0;
    } else if (guest_call(ctx, PSO3_MemCard_ReadSystemFile, 0, sp + 8) == 0) {
        g_w32(ctx, SMALL_DATA(SD_CARD_READING), 0);
        guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, buf);
        ctx->gpr[3] = 0;
    } else {
        const u32 sysword = g_u32(ctx, sp + 8);
        g_w32(ctx, SMALL_DATA(SD_CARD_READING), 0);
        g_w32(ctx, G_CRYPT_SEEDS + 4, sysword);           /* lis -0x7fb6; addi 0x7d28 */
        g_w32(ctx, G_CRYPT_SEEDS, sysword);
        const u32 block = guest_call(ctx, PSO3_SysAlloc2_8002C6BC, 0x1156C);   /* lis 1; addi 0x156c */
        ctx->gpr[27] = block;
        guest_call(ctx, SDK_memmove, block, buf + 0x2048, 0x1156C);
        guest_call(ctx, PSO3_MemCard_DecryptCharData, block);
        const u32 storedCrc = g_u32(ctx, block);
        ctx->gpr[26] = storedCrc;
        g_w32(ctx, block, 0);
        const u32 crc = guest_call(ctx, PSO3_CRC32, block, 0x1156C);
        ctx->gpr[28] = crc;
        guest_call(ctx, SDK_strncpy, name1, block + 0x1152C, 0x10);
        guest_call(ctx, SDK_strncpy, name2, block + 0x1153C, 0x10);
        guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, block);
        guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, buf);
        ctx->gpr[3] = storedCrc == crc ? 1 : 0;
    }
    ctx->gpr[26] = old26;
    ctx->gpr[27] = old27;
    ctx->gpr[28] = old28;
    ctx->gpr[29] = old29;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x30);
}

/** 80115C10 PSO3_ItemRec_TransferIfSlotsValid (37 instructions). With both slot numbers (r3, r4) below 7 and both item-record blocks present (small data -0x5418 / -0x5414), checks them with CompareBlocksDispatch and then copies everything over; returns 1 when the transfer happened, else 0. */
void port_ItemRec_TransferIfSlotsValid(CPUState* ctx) {
    const u32 slotA = ctx->gpr[3], slotB = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10); (void)sp;
    ctx->gpr[30] = slotA; ctx->gpr[31] = slotB;
    u32 result = 0;
    if ((s32)slotA < 7 && (s32)slotB < 7) {
        const u32 blockB = g_u32(ctx, SMALL_DATA(SD_ITEMREC_FILE_A));
        ctx->gpr[5] = blockB;
        if (blockB != 0) {
            const u32 blockA = g_u32(ctx, SMALL_DATA(SD_ITEMREC_FILE_B));
            ctx->gpr[3] = blockA;
            if (blockA != 0) {
                if (guest_call(ctx, PSO3_PlayerData_CompareBlocksDispatch, blockA, slotA, blockB, slotB) != 0) {
                    guest_call(ctx, PSO3_ItemRec_TouchCounters);
                    guest_call(ctx, PSO3_ItemRec_CopyAllAndZero, g_u32(ctx, SMALL_DATA(SD_ITEMREC_FILE_B)), slotA, g_u32(ctx, SMALL_DATA(SD_ITEMREC_FILE_A)), slotB);
                    result = 1;
                }
            }
        }
    }
    ctx->gpr[3] = result;
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80115CA4 PSO3_SaveSystem_InitNewGameData_Thunk (45 instructions). Validates the two slot indices (arg3 in 4..6,
 *  arg4 in 0..3, both signed), and when the two global save blocks (-0x5418 / -0x5414) exist and
 *  CompareBlocksDispatch accepts them, touches the item counters and runs InitNewGameData. Returns 1 if it ran, else 0. */
void port_SaveSystem_InitNewGameData_Thunk(CPUState* ctx) {
    const s32 a = (s32)ctx->gpr[3], b = (s32)ctx->gpr[4];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = (u32)a;
    ctx->gpr[31] = (u32)b;
    if (a >= 7 || b >= 7) ctx->gpr[3] = 0;
    else if (b > 3) ctx->gpr[3] = 0;
    else if (a <= 3) ctx->gpr[3] = 0;
    else {
        const u32 blockA = g_u32(ctx, SMALL_DATA(SD_ITEMREC_FILE_A));
        const u32 blockB = g_u32(ctx, SMALL_DATA(SD_ITEMREC_FILE_B));
        ctx->gpr[3] = blockA;
        if (blockA == 0 || blockB == 0) ctx->gpr[3] = 0;
        else {
            ctx->gpr[5] = blockB;
            if (guest_call(ctx, PSO3_PlayerData_CompareBlocksDispatch, blockA, (u32)a, blockB, (u32)b) == 0) ctx->gpr[3] = 0;
            else {
                /* r3 (compare result, non-zero), r4, r5, r6 are still live in the original at this call */
                guest_call(ctx, PSO3_ItemRec_TouchCounters, ctx->gpr[3], (u32)a, blockB, (u32)b);
                guest_call(ctx, PSO3_SaveSystem_InitNewGameData, g_u32(ctx, SMALL_DATA(SD_ITEMREC_FILE_A)), (u32)a, g_u32(ctx, SMALL_DATA(SD_ITEMREC_FILE_B)), (u32)b);
                ctx->gpr[3] = 1;
            }
        }
    }
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80115E90 PSO3_SaveSystem_InitNewGameData (55 instructions). Initialises player slot r6 of save block r5 (slot size
 * 0x39B4): stamps the creation time (seconds since 2000) at +0x39B0, copies slot r4 of source block r3 into it, clears
 * the 30 hand slots, zeroes +0x370/+0x868/+0x86C, inits the 4 deck reference slots (0x18 each from +0x870), runs the
 * battle stats init at +0x17B0 and sets +0x39AC = 1. Returns 1. */
void port_SaveSystem_InitNewGameData(CPUState* ctx) {
    const u32 srcBlock = ctx->gpr[3], srcSlot = ctx->gpr[4], dstBlock = ctx->gpr[5], dstSlot = ctx->gpr[6];
    const u32 old26 = ctx->gpr[26], old27 = ctx->gpr[27], old28 = ctx->gpr[28], old29 = ctx->gpr[29];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[26] = srcBlock; ctx->gpr[31] = srcSlot; ctx->gpr[27] = dstBlock; ctx->gpr[28] = dstSlot;
    guest_call(ctx, PSO3_GetCalendarTime, sp + 0xC);
    guest_call(ctx, PSO3_Time_ToSecondsSince2000, sp + 0xC, sp + 8);
    const u32 slotOff = dstSlot * SAVE_SLOT_STRIDE;
    const u32 slot = dstBlock + slotOff;                            /* r30 */
    ctx->gpr[29] = slotOff; ctx->gpr[30] = slot;
    g_w32(ctx, slot + SAVE_SLOT_CREATED, g_u32(ctx, sp + 8));
    const u32 rec = slot + SAVE_SLOT_IDENTITY;                                       /* r31 */
    ctx->gpr[31] = rec;
    guest_call(ctx, PSO3_ItemRec_CopyAllFromRoster, srcBlock + srcSlot * SAVE_SLOT_STRIDE + SAVE_SLOT_IDENTITY, rec);
    for (u32 i = 0; i < 0x1E; i++) {
        ctx->gpr[28] = i;
        const u32 hand = guest_call(ctx, PSO3_Object_GetAt1c4, rec, i);
        guest_call(ctx, PSO3_ClearHandSlot, hand);
    }
    g_w32(ctx, dstBlock + slotOff + IDENT_NAME, 0);
    g_w32(ctx, dstBlock + slotOff + 0x868, 0);
    g_w32(ctx, dstBlock + slotOff + 0x86C, 0);
    for (u32 i = 0; i < 4; i++) {
        ctx->gpr[28] = i; ctx->gpr[31] = i * 0x18;
        guest_call(ctx, PSO3_InitDeckRefSlot, slot + i * 0x18 + 0x870);
    }
    ctx->gpr[28] = 4; ctx->gpr[31] = 0x60;
    guest_call(ctx, PSO3_BattleStats_FullInit, slot + 0x17B0);
    g_w32(ctx, dstBlock + slotOff + SAVE_SLOT_IN_USE, 1);
    ctx->gpr[3] = 1;
    ctx->gpr[26] = old26; ctx->gpr[27] = old27; ctx->gpr[28] = old28; ctx->gpr[29] = old29;
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    (void)sp;
    port_frame_leave(ctx, 0x30);
}

/** 80116364 PSO3_Mem_ZeroThunkV (18 instructions). For slot r3 >= 4 and a present block (small data -0x5418) zeroes the 0x39b4-byte record at block + 4 + slot * 0x39b4. */
void port_Mem_ZeroThunkV(CPUState* ctx) {
    const u32 slot = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10); (void)sp;
    const u32 block = g_u32(ctx, SMALL_DATA(SD_ITEMREC_FILE_A));
    ctx->gpr[0] = block;
    if (block != 0 && (s32)slot >= 4) {
        const u32 off = slot * SAVE_SLOT_STRIDE + SAVE_SLOT_IDENTITY;
        ctx->gpr[3] = off;
        guest_call(ctx, SDK_memset, block + off, 0, SAVE_SLOT_STRIDE);
    }
    port_frame_leave(ctx, 0x10);
}

/** 801163AC PSO3_ItemRec_CopyAllAndZero (25 instructions). Copies one 0x39B4-byte item record slot from the source table (arg5, slot arg6) into the destination table (self, slot arg4), clears the copied words +0x39AC/+0x39B0 of the source slot and calls PSO3_Mem_ZeroThunkV(arg6). Arguments: r3 = destination base, r4 = destination slot, r5 = source base, r6 = source slot. Returns 1. */
void port_ItemRec_CopyAllAndZero(CPUState* ctx) {
    const u32 self = ctx->gpr[3], dstSlot = ctx->gpr[4], srcBase = ctx->gpr[5], srcSlot = ctx->gpr[6];
    const u32 old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = srcSlot;
    const u32 srcOff = srcSlot * SAVE_SLOT_STRIDE;
    const u32 srcRec = srcBase + srcOff;                          /* r6 */
    const u32 dst = self + (dstSlot * SAVE_SLOT_STRIDE + SAVE_SLOT_IDENTITY);
    g_w32(ctx, srcRec + SAVE_SLOT_IN_USE, 0);
    g_w32(ctx, srcRec + SAVE_SLOT_CREATED, 0);
    const u32 src = srcBase + (srcOff + SAVE_SLOT_IDENTITY);
    ctx->gpr[5] = srcBase; ctx->gpr[6] = srcRec; ctx->gpr[7] = srcOff; ctx->gpr[8] = self;
    guest_call(ctx, PSO3_ItemRec_CopyAllFromRoster, dst, src);                       /* PSO3_ItemRec_CopyAllFromRoster(dst, src) */
    guest_call(ctx, PSO3_Mem_ZeroThunkV, srcSlot);                        /* PSO3_Mem_ZeroThunkV(slot) */
    ctx->gpr[3] = 1;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8011660C PSO3_FlushSlotsToFile (48 instructions). For each of the 4 entries of the slot table at 0x804A7C10 (word 0 = destination slot, valid 0..6; word 4 = source index) copies two blocks of the source record (table 0x804A7BF0, indexed by the source index) into the destination slot of the item-record file buffer (r13-0x5418): 0x41C bytes to slot + 4 and 0x358C bytes to slot + 0x420 (slot size 0x39B4). r3 = the last memmove's return, or 0x804A0000 if none ran. */
void port_FlushSlotsToFile(CPUState* ctx) {
    u32 old[5];
    for (unsigned i = 0; i < 5; i++) old[i] = ctx->gpr[27 + i];
    port_frame_enter(ctx, 0x20);
    const u32 srcTable = 0x804A7BF0u;   /* lis -0x7fb6; addi 0x7bf0 */
    const u32 slotTable = G_SAVE_SLOT_ARRAY;  /* lis -0x7fb6; addi 0x7c10 */
    u32 ret = G_TEXT_MARKUP_BUFFER_HI;              /* r3 from the entry lis */
    ctx->gpr[29] = slotTable;
    for (u32 i = 0; i < 4; i++) {
        const u32 entry = slotTable + 4 * i;                          /* r28 */
        ctx->gpr[31] = i; ctx->gpr[30] = 4 * i; ctx->gpr[28] = entry;
        const s32 slot = g_s32(ctx, entry);
        if (slot >= 7 || slot < 0) continue;
        ctx->gpr[27] = entry + 0x10;
        const u32 fileBuf = g_u32(ctx, SMALL_DATA(SD_ITEMREC_FILE_A));
        const u32 src1 = g_u32(ctx, srcTable + g_u32(ctx, entry + 0x10) * 4u);
        ret = guest_call(ctx, SDK_memmove, fileBuf + (u32)slot * SAVE_SLOT_STRIDE + SAVE_SLOT_IDENTITY, src1, SAVE_IDENTITY_SIZE);
        const u32 slot2 = g_u32(ctx, entry);                      /* re-read as the original does */
        const u32 idx2 = g_u32(ctx, entry + 0x10);
        const u32 fileBuf2 = g_u32(ctx, SMALL_DATA(SD_ITEMREC_FILE_A));
        const u32 src2 = g_u32(ctx, srcTable + idx2 * 4u + 0x10);
        ret = guest_call(ctx, SDK_memmove, fileBuf2 + slot2 * SAVE_SLOT_STRIDE + SAVE_SLOT_GAMEDATA, src2, SAVE_GAMEDATA_SIZE);
    }
    ctx->gpr[3] = ret;
    for (unsigned i = 0; i < 5; i++) ctx->gpr[27 + i] = old[i];
    port_frame_leave(ctx, 0x20);
}

/** 801211E4 PSO3_SysInit_SubHeap52cc_Term (12 instructions). Destroys the sub-heap object at -0x52CC(r13)
 *  (SubHeap_Dtor with delete flag 1) and clears the pointer. */
void port_SysInit_SubHeap52cc_Term(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_SubHeap_Dtor, g_u32(ctx, G_FREE_TABLE_B_HEAP_8057CC54), 1);
    g_w32(ctx, G_FREE_TABLE_B_HEAP_8057CC54, 0);
    port_frame_leave(ctx, 0x10);
}

/** 801281AC PSO3_SysInit_Table81d0_Term (8 instructions). Runs the table's init routine (fills four words with -1). */
void port_SysInit_Table81d0_Term(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10); (void)sp;
    guest_call(ctx, PSO3_SysInit_Table81d0_Init);                               /* PSO3_SysInit_Table81d0_Init (no args) */
    port_frame_leave(ctx, 0x10);
}

/** 8012DF94 PSO3_SysInit_ShopState_Term (12 instructions). Shop-state shutdown: three clear callbacks, then r13-0x5164 = 0. */
void port_SysInit_ShopState_Term(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_TCardServerBase_ClearGlobal82c8);
    guest_call(ctx, PSO3_Mem_ZeroThunkI);
    guest_call(ctx, PSO3_Mem_ZeroThunkH);
    g_w32(ctx, SMALL_DATA(SD_SHOP_CLEARED), 0);
    port_frame_leave(ctx, 0x10);
}

/** 8012FB5C PSO3_SysInit_Slots8x0d0_Term (8 instructions). Tail wrapper: calls List_ResetAll with its own argument. */
void port_SysInit_Slots8x0d0_Term(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_List_ResetAll, self);
    port_frame_leave(ctx, 0x10);
}

/** 80147994 PSO3_TCCTecZonde_Create (22 instructions). Allocates a 0x13C-byte object and constructs it with (r3, r4, r5, r6) as ctor arguments r4..r7. Returns the constructed object, or 0 when the allocation failed. */
void port_TCCTecZonde_Create(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5], a6 = ctx->gpr[6];
    u32 old[4];
    for (unsigned i = 0; i < 4; i++) old[i] = ctx->gpr[28 + i];
    port_frame_enter(ctx, 0x20);
    ctx->gpr[28] = a3; ctx->gpr[29] = a4; ctx->gpr[30] = a5; ctx->gpr[31] = a6;
    const u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, ZONDE_SIZE);          /* PSO3_Heap_Alloc(0x13C) */
    if (obj) guest_call(ctx, PSO3_TCCTecZonde_Ctor, obj, a3, a4, a5, a6);   /* PSO3_TCCTecZonde_Ctor(obj, a3, a4, a5, a6) */
    for (unsigned i = 0; i < 4; i++) ctx->gpr[28 + i] = old[i];
    port_frame_leave(ctx, 0x20);
}

/* TCCTecZonde fields (named in readability round 3). */
enum {
    TECHCFG_ZONDE_MUL = 0x1A,   /* s16 slope of the Zonde simple scaling (per level) */
    TECHCFG_ZONDE_ADD = 0x18,   /* s16 base of the Zonde simple scaling */
    BRULES_MUL_ZONDE = 0x30,   /* f32 Zonde power multiplier in challenge/battle rules */
};

/** 801479EC PSO3_TCCTecZonde_ComputeParams (65 instructions). Fills the tech parameter block at self+0xcc from tech 6 at the object's level (+0xc4), then adjusts the first float: a per-level formula for level >= 15 outside challenge/battle rules, otherwise adds the +0xf0 bonus per level (and scales it in challenge/battle rules). */
void port_TCCTecZonde_ComputeParams(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20); (void)sp;
    ctx->gpr[31] = self;
    const u32 level = (u32)g_s16(ctx, self + ZONDE_LEVEL);
    ctx->gpr[5] = 0x10000u - 1;
    const u32 params = guest_call(ctx, PSO3_Tech_ComputeLevelParams, 6, level, 0xFFFF);
    guest_call(ctx, PSO3_TTecAnti_CopyTechParams, self + ZONDE_PARAMS, params);
    const u32 level2 = (u32)g_s16(ctx, self + ZONDE_LEVEL);
    if ((s32)level2 >= 0xF && guest_call(ctx, PSO3_TObjPlayer_IsChallengeOrBattleRules) == 0) {
        const u32 tab = G_TECH_SCALE_CFG;                                            /* lis -0x7fba; addi -0x6c60 */
        const u32 a = (u32)g_s16(ctx, tab + TECHCFG_ZONDE_MUL), b = (u32)g_s16(ctx, tab + TECHCFG_ZONDE_ADD);
        const u32 lv = (u32)g_s16(ctx, self + ZONDE_LEVEL);
        const u32 sum = b + a * lv;
        g_w32(ctx, sp + 8, INT2FLT_HI);
        const double bias = read_f64(ctx, G_F64_I2D_BIAS_22F0);                            /* lis -0x7fc1; +0x22f0 */
        set_fpr(ctx, 1, bias);
        g_w32(ctx, sp + 0xC, sum ^ INT2FLT_FLIP);
        const double v = read_f64(ctx, sp + 8);
        set_fpr(ctx, 0, (float)(v - bias));
        write_f32(ctx, self + ZONDE_PARAMS, ctx->fpr[0]);
        ctx->gpr[3] = 0x803F0000u;
    } else {
        const u32 bonus = (u32)g_s16(ctx, self + ZONDE_LEVEL_BONUS);
        const u32 lv = (u32)g_s16(ctx, self + ZONDE_LEVEL);
        g_w32(ctx, sp + 8, INT2FLT_HI);
        const u32 prod = bonus * lv;
        const double bias = read_f64(ctx, G_F64_I2D_BIAS_22F0);
        set_fpr(ctx, 1, bias);
        set_fpr(ctx, 2, g_f32(ctx, self + ZONDE_PARAMS));
        g_w32(ctx, sp + 0xC, prod ^ INT2FLT_FLIP);
        const double v = read_f64(ctx, sp + 8);
        set_fpr(ctx, 0, (float)(v - bias));
        set_fpr(ctx, 0, (float)(ctx->fpr[2] + ctx->fpr[0]));
        write_f32(ctx, self + ZONDE_PARAMS, ctx->fpr[0]);
        if (guest_call(ctx, PSO3_TObjPlayer_IsChallengeOrBattleRules) != 0) {
            const u32 base = G_BATTLE_RULES_MUL_BASE;                                       /* lis -0x7fba; addi -0x6c14 */
            set_fpr(ctx, 1, g_f32(ctx, self + ZONDE_PARAMS));
            set_fpr(ctx, 0, (float)(ctx->fpr[1] * (double)g_f32(ctx, base + BRULES_MUL_ZONDE)));
            write_f32(ctx, self + ZONDE_PARAMS, ctx->fpr[0]);
            ctx->gpr[3] = base;
        }
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 80147AF0 PSO3_TCCTecZonde_Update (335 instructions). Per-frame update of the "Tec Zonde" (lightning/probe spell) card
 * effect object. It looks up its field object (self+0xC8 id, stored at self+0x1C); if the object is gone it deletes itself.
 * Otherwise it builds 14 random line points around self+0x130 (one 0x1C-byte record each at sp+8: start xyz, direction
 * xyz, length), spawns the TTecZondeEff effect objects for the variant in self+0xC6 (0..5), spawns one TTecGiZondeEff
 * (except for variant 5), plays the sound effect for the variant and finally marks itself for deletion.
 * Argument: r3 = self. Host effects: rand() calls (RNG state), heap allocations, sound effect start (SE_Play / SE_SetParam).
 * No LR-keyed host hook sits at any of its call sites. */
void port_TCCTecZonde_Update(CPUState* ctx) {
    enum {
        FRAME = 0x220,
        REC = 8,                /* sp + 8: array of 14 line-point records */
        REC_SIZE = 0x1C,
        REC_COUNT = 14,
        R_START = 0x00,         /* start point xyz */
        R_DIR = 0x0C,           /* start-to-origin vector (normalised), xyz */
        R_LEN = 0x18,           /* length of that vector before normalising */
        VEC_Y = 4,              /* origin y / z follow x */
        VEC_Z = 8,
        I2F_RAND_X = 0x190,     /* int-to-float scratch pairs (hi word, lo word) */
        I2F_IDX_X = 0x198,
        I2F_RAND_Z = 0x1A0,
        I2F_IDX_Z = 0x1A8
    };
    const u32 self = ctx->gpr[3];
    const u32 old26 = ctx->gpr[26], old27 = ctx->gpr[27], old28 = ctx->gpr[28];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const f64 sf[5] = { ctx->fpr[27], ctx->fpr[28], ctx->fpr[29], ctx->fpr[30], ctx->fpr[31] };
    const f64 sp1[5] = { ctx->ps1[27], ctx->ps1[28], ctx->ps1[29], ctx->ps1[30], ctx->ps1[31] };
    const u32 sp = port_frame_enter(ctx, FRAME);
    ctx->gpr[31] = self;

    const u32 obj = guest_call(ctx, PSO3_FieldObj_FindById_800B0D30, g_u16(ctx, self + ZONDE_FIELDOBJ_ID));
    g_w32(ctx, self + ZONDE_FIELDOBJ, obj);
    if (g_u32(ctx, self + ZONDE_FIELDOBJ) == 0) {
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
    } else {
        set_fpr(ctx, 28, g_f32(ctx, ZONDE_F32_100));        /* 0x80581008 */
        set_fpr(ctx, 30, g_f32(ctx, ZONDE_F32_RANDSCL));        /* 0x80581014 */
        ctx->gpr[26] = 0;
        set_fpr(ctx, 29, read_f64(ctx, 0x803F0000u + 0x22F0u));    /* lis -0x7fc1; lfd 0x22f0: magic-double bias */
        ctx->gpr[30] = 0;
        set_fpr(ctx, 31, g_f32(ctx, ZONDE_F32_13));        /* 0x80581010 */
        ctx->gpr[29] = INT2FLT_HI;
        set_fpr(ctx, 27, g_f32(ctx, ZONDE_F32_0));        /* 0x80581018 */

        /* 14 random line points */
        for (u32 i = 0; i < REC_COUNT; i++) {
            const u32 rec = sp + REC + i * REC_SIZE;
            ctx->gpr[26] = i;
            ctx->gpr[30] = i * REC_SIZE;
            ctx->gpr[28] = rec;
            set_fpr(ctx, 0, (float)(ctx->fpr[28] + g_f32(ctx, self + ZONDE_ORIGIN + VEC_Y)));
            write_f32(ctx, rec + R_START + VEC_Y, ctx->fpr[0]);
            if (g_s16(ctx, self + ZONDE_VARIANT) == 5 && i == 0) {
                set_fpr(ctx, 1, g_f32(ctx, ZONDE_F32_500));
                set_fpr(ctx, 0, (float)(ctx->fpr[1] + g_f32(ctx, self + ZONDE_ORIGIN + VEC_Y)));
                write_f32(ctx, rec + R_START + VEC_Y, ctx->fpr[0]);
            }
            /* x = origin.x + f31 * (int)rand() ... (two magic-double int-to-float conversions) */
            u32 r = guest_call(ctx, SDK_rand);
            g_w32(ctx, sp + I2F_RAND_X + 4, r ^ INT2FLT_FLIP);
            set_fpr(ctx, 0, g_f32(ctx, self + ZONDE_ORIGIN));
            g_w32(ctx, sp + I2F_RAND_X, ctx->gpr[29]);
            set_fpr(ctx, 1, read_f64(ctx, sp + I2F_RAND_X));
            g_w32(ctx, sp + I2F_IDX_X + 4, i ^ INT2FLT_FLIP);
            set_fpr(ctx, 2, (float)(ctx->fpr[1] - ctx->fpr[29]));
            g_w32(ctx, sp + I2F_IDX_X, ctx->gpr[29]);
            set_fpr(ctx, 1, read_f64(ctx, sp + I2F_IDX_X));
            set_fpr(ctx, 2, (float)(ctx->fpr[30] * ctx->fpr[2]));
            set_fpr(ctx, 1, (float)(ctx->fpr[1] - ctx->fpr[29]));
            set_fpr(ctx, 1, (float)(ctx->fpr[1] * ctx->fpr[2]));
            fmadds_to_fpr(ctx, 0, 31, 1, 0);
            write_f32(ctx, rec, ctx->fpr[0]);

            r = guest_call(ctx, SDK_rand);
            g_w32(ctx, sp + I2F_RAND_Z + 4, r ^ INT2FLT_FLIP);
            ctx->gpr[27] = rec + R_DIR;
            set_fpr(ctx, 0, g_f32(ctx, self + ZONDE_ORIGIN + VEC_Z));
            g_w32(ctx, sp + I2F_RAND_Z, ctx->gpr[29]);
            set_fpr(ctx, 1, read_f64(ctx, sp + I2F_RAND_Z));
            g_w32(ctx, sp + I2F_IDX_Z + 4, i ^ INT2FLT_FLIP);
            set_fpr(ctx, 2, (float)(ctx->fpr[1] - ctx->fpr[29]));
            g_w32(ctx, sp + I2F_IDX_Z, ctx->gpr[29]);
            set_fpr(ctx, 1, read_f64(ctx, sp + I2F_IDX_Z));
            set_fpr(ctx, 2, (float)(ctx->fpr[30] * ctx->fpr[2]));
            set_fpr(ctx, 1, (float)(ctx->fpr[1] - ctx->fpr[29]));
            set_fpr(ctx, 1, (float)(ctx->fpr[1] * ctx->fpr[2]));
            fmadds_to_fpr(ctx, 0, 31, 1, 0);
            write_f32(ctx, rec + R_START + VEC_Z, ctx->fpr[0]);

            /* direction = origin - start, then its length and normalisation */
            write_f32(ctx, rec + R_DIR, (float)(g_f32(ctx, self + ZONDE_ORIGIN) - g_f32(ctx, rec)));
            write_f32(ctx, rec + R_DIR + VEC_Y, (float)(g_f32(ctx, self + ZONDE_ORIGIN + VEC_Y) - g_f32(ctx, rec + R_START + VEC_Y)));
            write_f32(ctx, rec + R_DIR + VEC_Z, (float)(g_f32(ctx, self + ZONDE_ORIGIN + VEC_Z) - g_f32(ctx, rec + R_START + VEC_Z)));
            guest_call(ctx, PSO3_Nj_Vec3_Length_8038725C, rec + R_DIR);          /* PSO3_Nj_Vec3_Length -> f1 */
            write_f32(ctx, rec + R_LEN, ctx->fpr[1]);
            set_fpr(ctx, 0, g_f32(ctx, rec + R_LEN));
            if (!(ctx->fpr[27] == ctx->fpr[0]))               /* fcmpu eq (NaN: not equal) */
                guest_call(ctx, PSO3_Nj_Vec3_Normalize, rec + R_DIR);
        }
        ctx->gpr[26] = REC_COUNT;
        ctx->gpr[30] = REC_COUNT * REC_SIZE;

        const s32 variant = g_s16(ctx, self + ZONDE_VARIANT);
        set_fpr(ctx, 27, g_f32(ctx, ZONDE_F32_0_5));
        const u32 flags = 0x14000000u, kind = 0x14;
        switch (variant) {
        case 0:
        case 1:
        case 2: {
            if (variant == 1) set_fpr(ctx, 27, (float)(ctx->fpr[27] * g_f32(ctx, ZONDE_F32_1_2)));
            else if (variant == 2) set_fpr(ctx, 27, (float)(ctx->fpr[27] * g_f32(ctx, ZONDE_F32_1_4)));
            const u32 eff = guest_call(ctx, PSO3_Heap_Alloc_80134514, ZONDE_EFF_SIZE);
            if (eff) {
                ctx->gpr[3] = eff;
                if (variant == 0) set_fpr(ctx, 2, g_f32(ctx, ZONDE_F32_0_5));
                else set_fpr(ctx, 2, ctx->fpr[27]);
                const u32 r4 = g_u32(ctx, G_GAME_OBJ_ROOT_C);
                set_fpr(ctx, 1, g_f32(ctx, sp + REC + R_LEN));
                guest_call(ctx, PSO3_TTecZondeEff_Ctor, eff, r4, sp + REC, sp + REC + R_DIR, flags, kind);
            }
            break;
        }
        case 3:
        case 4:
            if (variant == 4) set_fpr(ctx, 27, (float)(ctx->fpr[27] * g_f32(ctx, ZONDE_F32_1_4)));
            for (u32 i = 0; i < 3; i++) {
                ctx->gpr[26] = i;
                ctx->gpr[30] = i * REC_SIZE;
                const u32 eff = guest_call(ctx, PSO3_Heap_Alloc_80134514, ZONDE_EFF_SIZE);
                if (eff) {
                    const u32 rec = sp + REC + i * REC_SIZE;
                    if (variant == 4) set_fpr(ctx, 2, ctx->fpr[27]);
                    else set_fpr(ctx, 2, g_f32(ctx, ZONDE_F32_0_5));
                    const u32 r4 = g_u32(ctx, G_GAME_OBJ_ROOT_C);
                    set_fpr(ctx, 1, g_f32(ctx, rec + R_LEN));
                    guest_call(ctx, PSO3_TTecZondeEff_Ctor, eff, r4, rec, rec + R_DIR, flags, kind);
                }
            }
            break;
        case 5:
            for (u32 i = 0; i < REC_COUNT; i++) {
                ctx->gpr[26] = i;
                ctx->gpr[30] = i * REC_SIZE;
                const u32 eff = guest_call(ctx, PSO3_Heap_Alloc_80134514, ZONDE_EFF_SIZE);
                if (eff) {
                    const u32 rec = sp + REC + i * REC_SIZE;
                    set_fpr(ctx, 2, g_f32(ctx, i == 0 ? ZONDE_F32_5 : ZONDE_F32_0_5));
                    const u32 r4 = g_u32(ctx, G_GAME_OBJ_ROOT_C);
                    set_fpr(ctx, 1, g_f32(ctx, rec + R_LEN));
                    guest_call(ctx, PSO3_TTecZondeEff_Ctor, eff, r4, rec, rec + R_DIR, flags, kind);
                }
            }
            break;
        default:
            break;                                            /* variant < 0 or > 5: no TTecZondeEff */
        }

        if (g_s16(ctx, self + ZONDE_VARIANT) != 5) {
            const u32 gi = guest_call(ctx, PSO3_Heap_Alloc_80134514, ZONDE_GI_SIZE);
            if (gi) {
                const u32 r6 = g_u32(ctx, G_GAME_OBJ_ROOT_C);
                guest_call(ctx, PSO3_TTecGiZondeEff_Ctor, gi, sp + REC, self + ZONDE_ORIGIN, r6, 0x19F);
            }
        }

        /* sound effect per variant: SE 0x4002 8608 at the origin; some variants then set a pitch parameter */
        const s32 v2 = g_s16(ctx, self + ZONDE_VARIANT);
        if (v2 >= 0 && v2 < 6) {
            const u32 se = 0x40030000u - 0x79F8u;             /* lis 0x4003; addi -0x79f8 */
            const u32 h = guest_call(ctx, PSO3_SE_Play_80130608, se, self + ZONDE_ORIGIN, 0, 0);
            s32 param = 0; int setparam = 0;
            if (v2 == 0) { param = 0x100; setparam = 1; }
            else if (v2 == 2 || v2 == 3) { param = -0x180; setparam = 1; }
            else if (v2 == 4) { param = -0x250; setparam = 1; }
            else if (v2 == 5) { param = -0x100; setparam = 1; }
            if (setparam && (s32)h >= 0)
                guest_call(ctx, PSO3_SE_SetParam, h, (u32)param, 0);
        }
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
    }

    for (int k = 0; k < 5; k++) { ctx->fpr[27 + k] = sf[k]; ctx->ps1[27 + k] = sp1[k]; }
    ctx->gpr[26] = old26; ctx->gpr[27] = old27; ctx->gpr[28] = old28;
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, FRAME);
}

/** 8014802C PSO3_TCCTecZonde_Dtor (22 instructions). Destructor: if self is non-null, installs the base vtable
 *  (0x80459C58) at +0x18, runs TTecFoieZondeBase_Dtor(self, 0) and frees the object when (s16)arg4 > 0. Returns self. */
void port_TCCTecZonde_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + TOBJ_VTABLE, VTABLE_TCCTecZonde);           /* lis -0x7fba; addi -0x63a8 */
        guest_call(ctx, PSO3_TTecFoieZondeBase_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80148084 PSO3_TCCTecZonde_Ctor (29 instructions). Constructs the Foie/Zonde technique base (self, r4, r5, level
 * r7 passed through, r6 = 0), sets vtable +0x18 and class word +0 (small data -0x77EC), computes the parameters,
 * copies the Vec3 r6 to self+0x130 and, if the owner at +0x1C is set, stores its u16 at +0x1C into self+0xC8.
 * Returns self. */
void port_TCCTecZonde_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5], vec = ctx->gpr[6], arg7 = ctx->gpr[7];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = vec; ctx->gpr[30] = self;
    /* base ctor, vtable, class word, parameters, origin, field object id */
    guest_call(ctx, PSO3_TTecFoieZondeBase_Ctor, self, arg4, arg5, 0, arg7);
    g_w32(ctx, self + TOBJ_VTABLE, VTABLE_TCCTecZonde);
    g_w32(ctx, self, g_u32(ctx, G_TCCTECZONDE_CLASS_NAME_PTR));
    guest_call(ctx, PSO3_TCCTecZonde_ComputeParams, self);
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + ZONDE_ORIGIN, vec);
    const u32 owner = g_u32(ctx, self + ZONDE_FIELDOBJ);
    ctx->gpr[3] = owner;
    if (owner) {
        const u32 v = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, owner);
        g_w16(ctx, self + ZONDE_FIELDOBJ_ID, v);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}
