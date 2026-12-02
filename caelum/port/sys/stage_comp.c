/* Batch86 readable ports: 2026-11-10 recordings audit (pso_ep3_ports_batch86.md). */
#include "port.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* Field offsets of the game objects touched below (objects are guest memory; self = guest pointer). */
enum {
    SCENE_PROJECTION_ANGLE = 0x19C,  /* camera object: projection angle, cached in small data */
    EQUIPSUB_CLEAR_BLOCK   = 0x194,  /* TItemEquipSub: 0x10-byte block cleared on release */
    PUSHOUT_ARG_FLAG       = 0x14,   /* arg 5 of ResolvePushOut: 0 = step toward floor, else toward target */
    PLAYER_INVENTORY       = 0xD00,  /* TObjPlayer: the inventory handed to Inventory_UseOrConsume */
    STAGECOMP_VTABLE       = 0xC,    /* StageComp objects: vtable pointer set by the ctors */
    FIGURE_OWNER_VTABLE    = 0x18,   /* TCFigureCreatureBase: pointer whose vtable holds the motion-end method */
    MODULE_REC_RESULT      = 0x14,   /* module table record: the value returned for a slot */
    CARDSLOT_SUB_MODULE_ID = 6,      /* card slot sub object: s16 module id */
    MAPLOADER_UI_OBJ       = 0x80,   /* TMapListLoader: UI object marked for deletion */
    MAPLOADER_DOWNLOADER   = 0x58,   /* TMapListLoader: downloader pointer, cleared on release */
    STAGETEX_CURSOR_OBJ    = 0xB8,   /* StageTex: object whose board cursor pulse is drawn */
    DICE_VALUE             = 0x58,   /* Dice: s8 rolled value */
    MOTIONDATA_VTABLE      = 0x3C,   /* motion data file object: vtable pointer */
    SEPROP_FLOAT           = 0x10,   /* SEProp: f32 value copied from the constant pool */
    MOTIONCTRL_VTABLE      = 8,      /* TPlayerMotionCtrlB: vtable pointer */
    DBOSS_REC_MODEL        = 0x430,  /* data record: pointer to model info (+8, +0xC are passed on) */
    DBOSS_REC_TEXLIST      = 0x434   /* data record: texlist argument */
};

/* Vtable method offsets. */
enum {
    VT_DESTROY             = 8,      /* destroy(obj, delete_flag) */
    VT_FIGURE_MOTION_END   = 0xF4,   /* TCFigureCreatureBase: returns the motion end frame - 1 */
    VT_MOTIONCTRL_APPLY    = 0x134   /* TPlayerMotionCtrlB: apply mode value */
};

/* Stack slots. */
enum {
    STK_ACTION_RECORD      = 8       /* sp + STK_ACTION_RECORD: action record built by Voice_QueueVoiceAction */
};

/* Small-data globals (offsets from r13). */
enum {
    SD_SCENE_FIELD_CACHE   = -0x5D80, /* cached SCENE_PROJECTION_ANGLE value */
    SD_SCENE_ARG_CACHE     = -0x5D7C, /* cached arg r4 */
    SD_FOG_CTRL            = -0x5BD0, /* TFogCtrl_EOR object */
    SD_ITEMLOAD_ITERATOR   = -0x5B04, /* iterator of the TItemLoad table */
    SD_ITEMLOAD_BITS       = -0x5B08, /* bit set cleared at init */
    SD_DISCONNECT_BUF_A    = -0x5AE0, /* 0x88-byte buffer */
    SD_DISCONNECT_BUF_B    = -0x5ADC, /* 0xD-byte buffer */
    SD_LOCKCOUNT_CTRL      = -0x5A40, /* TItemLockCountCtrl object */
    SD_FIELDOBJ_ZERO_0     = -0x56E0, /* four registry globals zeroed at init */
    SD_FIELDOBJ_ZERO_1     = -0x56DC,
    SD_FIELDOBJ_ZERO_2     = -0x56D8,
    SD_FIELDOBJ_ZERO_3     = -0x56D4,
    SD_PLY_MOTION_FILE     = -0x4E00, /* global motion file object */
    SD_ANIM_BASE_FIRST     = -0x4900, /* first AnimBase object (set once) */
    SD_DARKGUNNER_ZERO_0   = -0x47EC, /* six DarkGunner class globals zeroed at init */
    SD_DARKGUNNER_ZERO_1   = -0x47E8,
    SD_DARKGUNNER_ZERO_2   = -0x47E4,
    SD_DARKGUNNER_ZERO_3   = -0x47E0,
    SD_DARKGUNNER_ZERO_4   = -0x47D8,
    SD_DARKGUNNER_ZERO_5   = -0x47D4,
    SD_DARKGUNNER_TEXT     = -0x47F8, /* text slot 0x1E */
    SD_BOARD_TEXLIST       = -0x4110, /* texlist for the board cursor */
    SD_DBOSS_DATA_REC      = -0x3D4C  /* DBoss data record */
};

#define QUEST_HANDLER_TABLE G_QOP_TABLE  /* table of 8-byte entries: entry + 4 = handler method */
#define FLOAT_1_0_OFFSET    0x3254       /* GUEST_R2 - this = f32 1.0 */


/** 800229D8 PSO3_Scene_GetCurrentSub_Thunk10 (14 instructions). Caches the current scene's field 0x19C and arg r4 in small data, then tail-continues into the thunk. */
void port_Scene_GetCurrentSub_Thunk10(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 scene = g_u32(ctx, G_GAME_CAMERA_OBJ);
    ctx->gpr[5] = scene;
    if (scene) {
        const u32 v = g_u32(ctx, scene + SCENE_PROJECTION_ANGLE);
        ctx->gpr[0] = v;
        g_w32(ctx, SMALL_DATA(SD_SCENE_FIELD_CACHE), v);
        g_w32(ctx, SMALL_DATA(SD_SCENE_ARG_CACHE), arg4);
    }
    /* continue into the thunk with the scene as third argument */
    guest_call(ctx, PSO3_Scene_GetCurrentSub_Thunk, self, arg4, scene);
    port_frame_leave(ctx, 0x10);
}

/** 8004E154 PSO3_TFogCtrl_EOR_Create (14 instructions). Allocates a 0x1C object, constructs it and stores it in the global at SD(-0x5BD0). */
void port_TFogCtrl_EOR_Create(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* allocate the 0x1C-byte object */
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x1C);
    if (obj) obj = guest_call(ctx, PSO3_TFogCtrl_EOR_Ctor, obj);
    g_w32(ctx, SMALL_DATA(SD_FOG_CTRL), obj);
    port_frame_leave(ctx, 0x10);
}

/** 8006101C PSO3_TItemLoad_InitIteratorAndClear (15 instructions). Constructs a TItemLoad, stores a new iterator of its table, clears a bit set. */
void port_TItemLoad_InitIteratorAndClear(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_OperatorNewViaThunk2);
    guest_call(ctx, PSO3_TItemLoad_Init);
    const u32 iter = guest_call(ctx, PSO3_PtrPairTable_NewIterator, G_PTR_TITEM_PMT_MANAGER_INIT_ITEM_PMTAND_DROP /* lis -0x7fbc; addi -0x1a50 */);
    g_w32(ctx, SMALL_DATA(SD_ITEMLOAD_ITERATOR), iter);
    guest_call(ctx, PSO3_Bits32_Clear_80019AAC, SMALL_DATA(SD_ITEMLOAD_BITS));
    port_frame_leave(ctx, 0x10);
}

/** 80061970 PSO3_TItemDisconnectCtrl_AllocCategoryBuffers (14 instructions). Allocates two buffers (0x88 and 0xD bytes) into small data, then counts categories. */
void port_TItemDisconnectCtrl_AllocCategoryBuffers(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    g_w32(ctx, SMALL_DATA(SD_DISCONNECT_BUF_A), guest_call(ctx, PSO3_OperatorNew_800A5494, 0x88));
    g_w32(ctx, SMALL_DATA(SD_DISCONNECT_BUF_B), guest_call(ctx, PSO3_OperatorNew_800A5494, 0xD));
    guest_call(ctx, PSO3_TItemDisconnectCtrl_CountCategories);
    port_frame_leave(ctx, 0x10);
}

/** 80078DA8 PSO3_TItemLockCountCtrl_CreateWithAlloc (20 instructions). Allocates and constructs the lock-count controller, stores it in a global. */
void port_TItemLockCountCtrl_CreateWithAlloc(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x2C);
    if (obj) {
        obj = guest_call(ctx, PSO3_TItemLockCountCtrl_Ctor, obj, 0, 0xC,
                         PSO3_TObjPlayer_SetFlag334ForSlot /* lis -0x7ff8; addi -0x7300 */,
                         PSO3_TObjPlayer_GetBySlot_Thunk11 /* lis -0x7ff8; addi -0x7370 */);
    }
    g_w32(ctx, SMALL_DATA(SD_LOCKCOUNT_CTRL), obj);
    port_frame_leave(ctx, 0x10);
}

/** 8007B9C4 PSO3_TItemEquipSub_ReleaseModelAndClear (19 instructions). Clears the 0x10 bytes at +0x194, clears the object and releases the model. */
void port_TItemEquipSub_ReleaseModelAndClear(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* clear the 0x10-byte block, then the object itself */
    guest_call(ctx, SDK_memset, self + EQUIPSUB_CLEAR_BLOCK, 0, 0x10);
    guest_call(ctx, PSO3_Object_Clear1c0, self, 0xC);
    /* release the model last */
    guest_call(ctx, PSO3_TItemEquipBase_ReleaseModel, self);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8008778C PSO3_TItemType01_ReapplyOwnerStats (16 instructions). Reapplies owner stats when the byte at EE is 5. */
void port_TItemType01_ReapplyOwnerStats(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const u32 owner_byte = guest_call(ctx, PSO3_TItemEquipBase_GetByteEE, self) & 0xFF;
    if (owner_byte == 5) guest_call(ctx, PSO3_TItemEquipBase_ReapplyOwnerStats, self);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80089F84 PSO3_TItemType02_ReapplyOwnerStats (16 instructions). Calls ReapplyOwnerStats when byte EE is 5. */
void port_TItemType02_ReapplyOwnerStats(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if ((guest_call(ctx, PSO3_TItemEquipBase_GetByteEE) & 0xFF) == 5) guest_call(ctx, PSO3_TItemEquipBase_ReapplyOwnerStats, self);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800B1834 PSO3_TObjEnemyBase_ResolvePushOut (20 instructions). Steps toward floor or target depending on field +0x14 of arg 5; 0 when an arg is null. */
void port_TObjEnemyBase_ResolvePushOut(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x10);
    if (arg4 == 0 || arg5 == 0) {
        ctx->gpr[3] = 0;
    } else if (g_u32(ctx, arg5 + PUSHOUT_ARG_FLAG) == 0) {
        guest_call(ctx, PSO3_Obj_StepTowardFloor, self, arg4, arg5);
    } else {
        guest_call(ctx, PSO3_TObjEnemyBase_TryStepToTarget, self, arg4, arg5);
    }
    port_frame_leave(ctx, 0x10);
}

/** 800B292C PSO3_SysInit_FieldObjRegistry_Init (14 instructions). Zeroes four globals, clears the field object registry and the 16 slots. */
void port_SysInit_FieldObjRegistry_Init(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[0] = 0;
    g_w32(ctx, SMALL_DATA(SD_FIELDOBJ_ZERO_0), 0);
    g_w32(ctx, SMALL_DATA(SD_FIELDOBJ_ZERO_1), 0);
    g_w32(ctx, SMALL_DATA(SD_FIELDOBJ_ZERO_2), 0);
    g_w32(ctx, SMALL_DATA(SD_FIELDOBJ_ZERO_3), 0);
    /* then clear the registry and its 16 slots */
    guest_call(ctx, PSO3_FieldObjRegistry_Clear);
    guest_call(ctx, PSO3_Slots_ClearAll16);
    port_frame_leave(ctx, 0x10);
}

/** 800B8BA0 PSO3_TObjCardCityDoor_Closed_CreateVariant3 (20 instructions). Allocates and constructs the variant-3 closed card-city door. */
void port_TObjCardCityDoor_Closed_CreateVariant3(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const u32 memory = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0xB4);
    if (memory) guest_call(ctx, PSO3_TObjCardCityDoor_Closed_Ctor, memory, g_u32(ctx, G_WEIGHT_OWNER_PTR), self, 3);
    else ctx->gpr[3] = 0;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800B8F44 PSO3_TObjCardCityDoor_CreateVariant4 (20 instructions). Allocates 0xC0 bytes and constructs a variant-4 card city door; returns null if allocation failed. */
void port_TObjCardCityDoor_CreateVariant4(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0xC0);
    ctx->gpr[0] = obj;
    if (obj) {
        obj = guest_call(ctx, PSO3_TObjCardCityDoor_Ctor, obj, g_u32(ctx, G_WEIGHT_OWNER_PTR), self, 4);
        ctx->gpr[0] = obj;
    }
    ctx->gpr[3] = obj;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800B8F94 PSO3_TObjCardCityDoor_CreateVariant3 (20 instructions). Allocates 0xC0 bytes and constructs a card city door (variant 3); returns the object or 0. */
void port_TObjCardCityDoor_CreateVariant3(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0xC0);
    if (obj) obj = guest_call(ctx, PSO3_TObjCardCityDoor_Ctor, obj, g_u32(ctx, G_WEIGHT_OWNER_PTR), self, 3);
    ctx->gpr[3] = obj;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800B9034 PSO3_TObjCardCityDoor_CreateVariant1 (20 instructions). Allocates and constructs a card-city door (variant 1); returns it or 0. */
void port_TObjCardCityDoor_CreateVariant1(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0xC0);
    if (obj) {
        obj = guest_call(ctx, PSO3_TObjCardCityDoor_Ctor, obj, g_u32(ctx, G_WEIGHT_OWNER_PTR), self, 1);
    }
    ctx->gpr[3] = obj;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800B9D64 PSO3_TObjCityAreaWarp_Create (19 instructions). Allocates and constructs a city area warp. */
void port_TObjCityAreaWarp_Create(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const u32 memory = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0xC8);
    if (memory) guest_call(ctx, PSO3_TObjCityAreaWarp_Ctor, memory, g_u32(ctx, G_WEIGHT_OWNER_PTR), self);
    else ctx->gpr[3] = 0;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800D62DC PSO3_TObjPlayer_UseOrConsumeItem (14 instructions). Forwards to Inventory_UseOrConsume with the inventory at self+0xD00. */
void port_TObjPlayer_UseOrConsumeItem(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Inventory_UseOrConsume, g_u32(ctx, self + PLAYER_INVENTORY), self, arg4, arg5);
    port_frame_leave(ctx, 0x10);
}

/** 80109CA0 PSO3_QuestReader_ReadU16ViaThunk (18 instructions). Reads a u16, then calls the handler at table[handler_index*8+4] (table 0x80453614). */
void port_QuestReader_ReadU16ViaThunk(CPUState* ctx) {
    const u32 handler_index = ctx->gpr[3];  /* index into the quest handler table */
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 entry = QUEST_HANDLER_TABLE /* lis -0x7fbb; addi 0x3614 */ + (handler_index << 3);
    ctx->gpr[31] = g_u32(ctx, entry + 4);
    guest_call(ctx, PSO3_QuestReader_ReadU16, entry);
    ctx->gpr[12] = ctx->gpr[31];
    ctx->ctr = ctx->gpr[31];
    guest_call(ctx, ctx->gpr[31]);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80109F6C PSO3_QuestReader_ReadU16ViaThunk2 (18 instructions). Same as ViaThunk: ReadU16 then the handler at table[handler_index*8+4]. */
void port_QuestReader_ReadU16ViaThunk2(CPUState* ctx) {
    const u32 handler_index = ctx->gpr[3];  /* index into the quest handler table */
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 entry = QUEST_HANDLER_TABLE /* lis -0x7fbb; addi 0x3614 */ + (handler_index << 3);
    ctx->gpr[31] = g_u32(ctx, entry + 4);
    guest_call(ctx, PSO3_QuestReader_ReadU16, entry);
    ctx->gpr[12] = ctx->gpr[31];
    ctx->ctr = ctx->gpr[31];
    guest_call(ctx, ctx->gpr[31]);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8010A0AC PSO3_QuestVM_FetchByte_Thunk (18 instructions). Fetches a byte, then calls the handler of table entry handler_index (0x80453614 + handler_index*8, method at +4) with the table entry. */
void port_QuestVM_FetchByte_Thunk(CPUState* ctx) {
    const u32 handler_index = ctx->gpr[3];  /* index into the quest handler table */
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 entry = QUEST_HANDLER_TABLE /* lis -0x7fbb; addi 0x3614 */ + (handler_index << 3);
    const u32 method = g_u32(ctx, entry + 4);
    ctx->gpr[31] = method;
    guest_call(ctx, PSO3_QuestVM_FetchByte, entry);
    ctx->gpr[12] = method;
    ctx->ctr = method;
    guest_call(ctx, method, ctx->gpr[3]);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8010A134 PSO3_QOp_CallHandler (14 instructions). Calls the handler of table entry handler_index (0x80453614 + handler_index*8, method at +4) with the table entry. */
void port_QOp_CallHandler(CPUState* ctx) {
    const u32 handler_index = ctx->gpr[3];  /* index into the quest handler table */
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 entry = QUEST_HANDLER_TABLE /* lis -0x7fbb; addi 0x3614 */ + (handler_index << 3);
    const u32 method = g_u32(ctx, entry + 4);
    ctx->gpr[3] = entry;
    ctx->gpr[12] = method;
    ctx->ctr = method;
    guest_call(ctx, method, entry);
    port_frame_leave(ctx, 0x10);
}

/** 8010A2E4 PSO3_QuestVars_RunWithSaveRestore (17 instructions). Restores quest vars, runs the VM, saves and clears the vars, returns the VM result. */
void port_QuestVars_RunWithSaveRestore(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_QuestVars_Restore, self);
    const u32 result = guest_call(ctx, PSO3_QuestVM_Run, ctx->gpr[3]);
    ctx->gpr[31] = result;
    guest_call(ctx, PSO3_QuestVars_SaveAndClear, self);
    ctx->gpr[3] = result;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8012DCBC PSO3_TShopGenerator_Create (18 instructions). Allocates and constructs a shop generator. */
void port_TShopGenerator_Create(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const u32 memory = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x98);
    if (memory) guest_call(ctx, PSO3_TShopGenerator_Ctor, memory, self);
    else ctx->gpr[3] = 0;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80195C78 PSO3_PlyMotionData_Close (19 instructions). Unloads the global motion file, destroys it through its vtable (method at +8, arg 1) and clears the global. */
void port_PlyMotionData_Close(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_RelChunkFile_Unload, g_u32(ctx, SMALL_DATA(SD_PLY_MOTION_FILE)));
    const u32 obj = g_u32(ctx, SMALL_DATA(SD_PLY_MOTION_FILE));
    ctx->gpr[3] = obj;
    if (obj) {
        const u32 vtable = g_u32(ctx, obj + MOTIONDATA_VTABLE);
        const u32 method = g_u32(ctx, vtable + VT_DESTROY);
        ctx->gpr[12] = method;
        ctx->ctr = method;
        guest_call(ctx, method, obj, 1);
    }
    ctx->gpr[0] = 0;
    g_w32(ctx, SMALL_DATA(SD_PLY_MOTION_FILE), 0);
    port_frame_leave(ctx, 0x10);
}

/** 801DD6E8 PSO3_StageComp_Prop_Ctor (15 instructions). Runs the root ctor, sets the vtable at +0xC, returns self. */
void port_StageComp_Prop_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_StageComp_Root_Ctor);
    g_w32(ctx, self + STAGECOMP_VTABLE, G_STAGECOMP_PROP_VTABLE /* lis -0x7fb9; addi -0x3410 */);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801DD768 PSO3_StageComp_Voice_QueueVoiceAction (19 instructions). Builds an action record on the stack with the given action id and pushes it on the object's queue. */
void port_StageComp_Voice_QueueVoiceAction(CPUState* ctx) {
    const u32 self = ctx->gpr[3], action = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x170);
    ctx->gpr[30] = self;
    ctx->gpr[31] = action;
    guest_call(ctx, PSO3_ActionRecord_Init, sp + STK_ACTION_RECORD);
    g_w32(ctx, sp + STK_ACTION_RECORD, action);
    u32 r = guest_call(ctx, PSO3_ObjRef_GetA8, self);
    r = guest_call(ctx, PSO3_Obj_GetSub20_801DEA0C, r);
    guest_call(ctx, PSO3_ActionRecordQueue_Push, r, sp + STK_ACTION_RECORD);
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x170);
}

/** 801E07B8 PSO3_StageComp_AnimBase_Ctor (19 instructions). Root ctor, sets vtable 0x8046D308 at +0xC, registers self in the global at -0x4900(r13) if empty. */
void port_StageComp_AnimBase_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_StageComp_Root_Ctor, self);
    ctx->gpr[3] = 0x80470000u /* lis -0x7fb9 */;
    g_w32(ctx, self + STAGECOMP_VTABLE, G_STAGECOMP_ANIMBASE_VTABLE /* lis -0x7fb9; addi -0x2cf8 */);
    if (g_u32(ctx, SMALL_DATA(SD_ANIM_BASE_FIRST)) == 0) g_w32(ctx, SMALL_DATA(SD_ANIM_BASE_FIRST), self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801F45D0 PSO3_SetData_RunInitAndTermTables (15 instructions). Runs the SetData terminators, resets area and viewports, then runs the initialisers. */
void port_SetData_RunInitAndTermTables(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* terminators first, then reset area and viewports, then initialisers in reverse order */
    guest_call(ctx, PSO3_SysInit_SetDataLoad_Term);
    guest_call(ctx, PSO3_SysInit_SetDataBuffers_Term);
    guest_call(ctx, PSO3_SysInit_SetDataTable_Term);
    guest_call(ctx, PSO3_Area_ResetToDefault_ThunkA);
    guest_call(ctx, PSO3_Global_InitViewports);
    guest_call(ctx, PSO3_SysInit_SetDataTable_Init);
    guest_call(ctx, PSO3_SysInit_SetDataBuffers_Init);
    guest_call(ctx, PSO3_SysInit_SetDataLoad_Init);
    port_frame_leave(ctx, 0x10);
}

/** 801F9DB8 PSO3_TCFigureDarkGunner_ClassInit (18 instructions). Zeroes six small-data globals, initialises Nj globals and stores text slot 0x1E. */
void port_TCFigureDarkGunner_ClassInit(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[0] = 0;
    g_w32(ctx, SMALL_DATA(SD_DARKGUNNER_ZERO_0), 0);
    g_w32(ctx, SMALL_DATA(SD_DARKGUNNER_ZERO_1), 0);
    g_w32(ctx, SMALL_DATA(SD_DARKGUNNER_ZERO_2), 0);
    g_w32(ctx, SMALL_DATA(SD_DARKGUNNER_ZERO_3), 0);
    g_w32(ctx, SMALL_DATA(SD_DARKGUNNER_ZERO_4), 0);
    g_w32(ctx, SMALL_DATA(SD_DARKGUNNER_ZERO_5), 0);
    /* initialise Nj globals and remember text slot 0x1E */
    guest_call(ctx, PSO3_Nj_InitGlobals);
    const u32 slot = guest_call(ctx, PSO3_TextSlot_Get3, 0x1E);
    g_w32(ctx, SMALL_DATA(SD_DARKGUNNER_TEXT), slot);
    port_frame_leave(ctx, 0x10);
}

/** 80209ABC PSO3_TCFigureCreatureBase_GetModuleForSlot (19 instructions). Looks up the module record for the slot's card and returns its field 0x14 (0 if none). */
void port_TCFigureCreatureBase_GetModuleForSlot(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_TCFigureCreatureBase_GetCardSlotObj_802109FC, ctx->gpr[3], 0xFFFFFFFFu);
    const u32 sub = guest_call(ctx, PSO3_CardSlot_GetSubD8_80144FA0);
    const u32 id = (u32)(s32)g_s16(ctx, sub + CARDSLOT_SUB_MODULE_ID);
    const u32 rec = guest_call(ctx, PSO3_ModuleTable_FindById, G_MODULE_TABLE /* lis -0x7fb9; addi 0x3134 */, id);
    ctx->gpr[3] = rec ? g_u32(ctx, rec + MODULE_REC_RESULT) : 0;
    port_frame_leave(ctx, 0x10);
}

/** 8020D568 PSO3_TCFigureCreatureBase_IsMotionEndFrame (18 instructions). Calls vtable method 0xF4 and returns 1 if its result + 1 equals the argument, else 0. */
void port_TCFigureCreatureBase_IsMotionEndFrame(CPUState* ctx) {
    const u32 self = ctx->gpr[3], frame = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = frame;
    const u32 method = g_u32(ctx, g_u32(ctx, self + FIGURE_OWNER_VTABLE) + VT_FIGURE_MOTION_END);
    ctx->gpr[12] = method;
    ctx->ctr = method;
    const u32 r = guest_call(ctx, method, self, frame);
    ctx->gpr[3] = ((r + 1 - frame) == 0) ? 1 : 0;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8022A020 PSO3_StageComp_CreateUnguisLapisProp (18 instructions). Allocates 0x100 bytes and constructs the prop with self as arg; returns it or 0. */
void port_StageComp_CreateUnguisLapisProp(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    u32 obj = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x100);
    if (obj) {
        obj = guest_call(ctx, PSO3_StageComp_UnguisLapisProp_Ctor, obj, self);
    }
    ctx->gpr[3] = obj;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8022A078 PSO3_StageComp_CreateProp_80256ae8 (18 instructions). Allocates 0x1C bytes and constructs the prop in it; null when the allocation fails. */
void port_StageComp_CreateProp_80256ae8(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    u32 obj = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x1C);
    if (obj) obj = guest_call(ctx, PSO3_StageComp_Prop_80256ae8_Ctor, obj, self);
    ctx->gpr[3] = obj;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8022A198 PSO3_StageComp_CreateAnimModel (18 instructions). Allocates and constructs a stage anim model. */
void port_StageComp_CreateAnimModel(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const u32 memory = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x182C);
    if (memory) guest_call(ctx, PSO3_StageComp_AnimModel_Ctor, memory, self);
    else ctx->gpr[3] = 0;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8022A228 PSO3_StageComp_CreateTowerProp (18 instructions). Allocates 0x20 bytes and constructs a tower prop; returns null if allocation failed. */
void port_StageComp_CreateTowerProp(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    u32 obj = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x20);
    ctx->gpr[0] = obj;
    if (obj) {
        obj = guest_call(ctx, PSO3_StageComp_TowerProp_Ctor, obj, self);
        ctx->gpr[0] = obj;
    }
    ctx->gpr[3] = obj;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8022A300 PSO3_StageComp_StageTex_Create (18 instructions). Allocates 0xC0 bytes with SysAlloc and constructs a StageTex; returns the object or 0. */
void port_StageComp_StageTex_Create(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    u32 obj = guest_call(ctx, PSO3_SysAlloc_8002C654, 0xC0);
    if (obj) obj = guest_call(ctx, PSO3_StageComp_StageTex_Ctor, obj, self);
    ctx->gpr[3] = obj;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8022A3D8 PSO3_StageComp_CreateScene (18 instructions). Allocates 0x18 bytes and constructs the scene with self as arg; returns it or 0. */
void port_StageComp_CreateScene(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    u32 obj = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x18);
    if (obj) {
        obj = guest_call(ctx, PSO3_StageComp_Scene_Ctor, obj, self);
    }
    ctx->gpr[3] = obj;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8022A420 PSO3_StageComp_CreateSkyScene (18 instructions). Allocates 0x18 bytes and constructs the sky scene in it; null when the allocation fails. */
void port_StageComp_CreateSkyScene(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    u32 obj = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x18);
    if (obj) obj = guest_call(ctx, PSO3_StageComp_SkyScene_Ctor, obj, self);
    ctx->gpr[3] = obj;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8022A468 PSO3_StageComp_SEProp_Create (18 instructions). Allocates and constructs a stage SE prop. */
void port_StageComp_SEProp_Create(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const u32 memory = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x14);
    if (memory) guest_call(ctx, PSO3_StageComp_SEProp_Ctor, memory, self);
    else ctx->gpr[3] = 0;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8022A500 PSO3_StageComp_CreateVoice (20 instructions). Allocates 0x40 bytes and constructs a voice component; returns null if allocation failed. */
void port_StageComp_CreateVoice(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    u32 obj = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x40);
    ctx->gpr[0] = obj;
    if (obj) {
        obj = guest_call(ctx, PSO3_StageComp_Voice_Ctor, obj, self);
        ctx->gpr[0] = obj;
    }
    ctx->gpr[3] = obj;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8022A550 PSO3_StageComp_CreateChildHost (18 instructions). Allocates 0x6938 bytes with SysAlloc and constructs a ChildHost; returns the object or 0. */
void port_StageComp_CreateChildHost(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    u32 obj = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x6938);
    if (obj) obj = guest_call(ctx, PSO3_StageComp_ChildHost_Ctor, obj, self);
    ctx->gpr[3] = obj;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8023A2EC PSO3_Dice_GetValue (15 instructions). Rolls, applies modifiers and returns the signed byte at +0x58. */
void port_Dice_GetValue(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Dice_Roll);
    guest_call(ctx, PSO3_Dice_ApplyModifiers, self);
    ctx->gpr[3] = (u32)(s32)g_s8(ctx, self + DICE_VALUE);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8023DB78 PSO3_Card_ResolveEffectiveCardId_Thunk (17 instructions). Returns 1 if the id is -1 or resolves to a valid id (not -1), else 0. */
void port_Card_ResolveEffectiveCardId_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x10);
    if ((s16)arg4 == -1) {
        ctx->gpr[3] = 1;
    } else {
        const s16 id = (s16)guest_call(ctx, PSO3_Card_ResolveEffectiveCardId_8023FB7C, self, arg4);
        ctx->gpr[3] = (id != -1) ? 1 : 0;   /* subfic r3,id,-1; addic/subfe: (-1 - id) != 0 */
    }
    port_frame_leave(ctx, 0x10);
}

/** 80265594 PSO3_AiPlan_ResetAndFree (18 instructions). If plan non-null: reset it, and free it when flags (s16) > 0; returns the plan. */
void port_AiPlan_ResetAndFree(CPUState* ctx) {
    const u32 plan = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = plan;
    ctx->gpr[31] = flags;
    if (plan) {
        guest_call(ctx, PSO3_AiPlan_Reset_80265454);
        if ((s16)flags > 0) guest_call(ctx, PSO3_SysFree_8002C634, plan);
    }
    ctx->gpr[3] = plan;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802BC770 PSO3_TMapListLoader_ReleaseDownloader (19 instructions). Frees the downloader, marks its UI object (+0x80) for deletion, clears +0x58. */
void port_TMapListLoader_ReleaseDownloader(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_SysFreeIfNotNullViaThunk, self);
    const u32 ui = g_u32(ctx, self + MAPLOADER_UI_OBJ);
    ctx->gpr[3] = ui;
    if (ui) {
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, ui);
        ctx->gpr[0] = 0;
        g_w32(ctx, self + MAPLOADER_UI_OBJ, 0);
    }
    ctx->gpr[0] = 0;
    g_w32(ctx, self + MAPLOADER_DOWNLOADER, 0);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802BDD78 PSO3_StageComp_StageTex_Render (16 instructions). Sets the global texlist, texture number 0, then draws the board cursor pulse for the object at +0xB8. */
void port_StageComp_StageTex_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Nj_SetTexList_80388E20, g_u32(ctx, SMALL_DATA(SD_BOARD_TEXLIST)));
    guest_call(ctx, PSO3_Nj_SetTextureNum_80388E3C, 0);
    guest_call(ctx, PSO3_BoardCursor_DrawPulse, g_u32(ctx, self + STAGETEX_CURSOR_OBJ));
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802C92AC PSO3_TCardPsoText2_Create (13 instructions). Allocates 0x34 bytes and constructs a card PSO text object. */
void port_TCardPsoText2_Create(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 memory = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x34);
    if (memory) guest_call(ctx, PSO3_TCardPsoText2_Ctor, memory, g_u32(ctx, G_GAME_OBJ_ROOT_A));
    port_frame_leave(ctx, 0x10);
}

/** 802E15E0 PSO3_TCFigureDBoss_InitModel (16 instructions). Sets the DBoss model/texlist through SetMotionAndTexlist using the data record at SD(-0x3D4C). */
void port_TCFigureDBoss_InitModel(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 name = 0x80483C50u /* lis -0x7fb8; addi 0x3c50 */;
    const u32 rec = g_u32(ctx, SMALL_DATA(SD_DBOSS_DATA_REC));
    const u32 a = g_u32(ctx, rec + DBOSS_REC_MODEL);
    const u32 arg5 = g_u32(ctx, rec + DBOSS_REC_TEXLIST);
    const u32 arg7 = g_u32(ctx, a + 8);
    const u32 arg8 = g_u32(ctx, a + 0xC);
    guest_call(ctx, PSO3_TCFigureCreatureBase_SetMotionAndTexlist, self, name, arg5, 0, arg7, arg8);
    port_frame_leave(ctx, 0x10);
}

/** 802E2C98 PSO3_StageComp_SEProp_Ctor (17 instructions). Runs the base prop ctor, then sets vtable 0x80484080 and float field +0x10; returns self. */
void port_StageComp_SEProp_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_StageComp_Prop_Ctor, self);
    ctx->gpr[3] = G_CARDRULER_HI + 0x4080u; /* lis -0x7fb8; addi 0x4080 */
    set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - FLOAT_1_0_OFFSET));
    ctx->gpr[0] = G_VT_STAGECOMP_SEPROP; /* lis -0x7fb8; addi 0x4080 */
    ctx->gpr[3] = self;
    g_w32(ctx, self + STAGECOMP_VTABLE, G_VT_STAGECOMP_SEPROP); /* lis -0x7fb8; addi 0x4080 */
    write_f32(ctx, self + SEPROP_FLOAT, ctx->fpr[0]);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802ED2AC PSO3_TPlayerMotionCtrlB_ApplyModeViaSlot77 (17 instructions). Fetches the controller value and passes it to vtable method 0x134 of self. */
void port_TPlayerMotionCtrlB_ApplyModeViaSlot77(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const u32 value = guest_call(ctx, PSO3_TObjPlayer_Controller_Call19513c, self);
    const u32 method = g_u32(ctx, g_u32(ctx, self + MOTIONCTRL_VTABLE) + VT_MOTIONCTRL_APPLY);
    ctx->gpr[12] = method;
    ctx->ctr = method;
    guest_call(ctx, method, self, value);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8030E7AC PSO3_TObjCityWarpOff_Create (19 instructions). Allocates 0xAC bytes and constructs a city warp-off object; returns the object or 0. */
void port_TObjCityWarpOff_Create(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0xAC);
    if (obj) obj = guest_call(ctx, PSO3_TObjCityWarpOff_Ctor, obj, g_u32(ctx, G_WEIGHT_OWNER_PTR), self);
    ctx->gpr[3] = obj;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}
