/* Batch79 readable ports: 2026-11-10 recordings audit, Modkit-useful thunks, items, figures, motions, fog (pso_ep3_ports_batch79.md). */
#include "port.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }
/* Object field offsets used below. */
enum {
    ITEM_SLOTS = 0xD04,              /* item slot container embedded in the item object */
    CARDTEXTASK_FLAGS = 0x1C,        /* TCardTexLoadTask flag word */
    ITEMEQUIP_ATTACH_NODE = 0x1D6,   /* s16 model node index used as attach point */
    HUMOR_POSITION = 0x5C,           /* TCFigureHumor 3-float position */
    EQUIPVISUAL_SECOND_ARRAY = 0x14, /* second 5-word array follows the first */
    BIGCARD_THIS_ADJUST = 0xD8,      /* secondary-vtable this -> TCAeFrmBigCard this */
    RULERSERVER_CARD_ID = 0x10,      /* card id used for the record lookup */
    ENTRYMENU_FIELD20_OBJ = 0xC8,    /* object whose Field20 is tested */
    EFFECTPOOL_EMITTER_SLOTS = 0x74  /* five emitter words, 0x74..0x84 */
};

/* r13-relative (small data) globals. */
enum {
    SD_LENSFLARE_PVM = -0x5CEC,       /* LensFlare PVM handle */
    SD_ITEM_MODEL_CACHE = -0x5AB4,    /* TItemLoad model cache block */
    SD_ITEM_MODEL_CACHE_COUNT = -0x5AB0, /* model cache counter */
    SD_NPC_TOWN_MOTION = -0x57B8,     /* NpcTownMotion decrypted file */
    SD_BIN_MODEL = -0x5660,           /* global BinModel */
    SD_QUESTCOL2_INSTANCE = -0x5488,  /* TObjQuestCol2 global instance */
    SD_FOOTSTAMP_PVM = -0x4DB0,       /* player footstamp PVM handle */
    SD_DARKGUNNER_SPEED = -0x47F4,    /* cached float speed param */
    SD_FOG_DISABLE_COUNT = -0x44BC,   /* fog-disable nesting counter */
    SD_STAGE_TABLE = -0x4458,         /* stage table, 0x20 bytes per scene */
    SD_CARDTRADE_STATE = -0x4208,     /* CardTrade state word */
    SD_MOTIONCTRL_BITS = -0x3BD4      /* TPlayerMotionCtrlB global bit word */
};

/** 80012184 PSO3_Item_GetSlotKind6 (10 instructions). Returns PSO3_ItemSlots_Get(self + ITEM_SLOTS, 6). */
void port_Item_GetSlotKind6(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_ItemSlots_Get, self + ITEM_SLOTS, 6);
    port_frame_leave(ctx, 0x10);
}

/** 800253EC PSO3_Scene_SendChatMessageFromEntry (9 instructions). Fetches entry 54 of the game data and sends it as chat message. */
void port_Scene_SendChatMessageFromEntry(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 entry = guest_call(ctx, PSO3_GameData_GetEntry54, self);
    guest_call(ctx, PSO3_Scene_SendChatMessage_Thunk2, entry);
    port_frame_leave(ctx, 0x10);
}

/** 8002FC38 PSO3_CardModule_LensFlare_Start (11 instructions). Loads the PVM file and stores the result in r13-0x5CEC. */
void port_CardModule_LensFlare_Start(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 res = guest_call(ctx, PSO3_LoadPvmFileTls, G_STR_LENS_FLARE_GVM /* lis -0x7fc2; addi 0x7790 */);
    g_w32(ctx, SMALL_DATA(SD_LENSFLARE_PVM), res);
    port_frame_leave(ctx, 0x10);
}

/** 8005C6B4 PSO3_TItem_OwnerTestFlag20000 (9 instructions). Tests flag 0x20000 on the object via PSO3_TObj_TestFlags334. */
void port_TItem_OwnerTestFlag20000(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_TObj_TestFlags334, self, 0x20000);
    port_frame_leave(ctx, 0x10);
}

/** 8005C6D8 PSO3_TItem_Call318a4 (9 instructions). Calls the shadow light-matrix builder with its second argument. */
void port_TItem_Call318a4(CPUState* ctx) {
    const u32 arg4 = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Shadow_BuildLightMatrixFromCamera_800318A4, arg4);
    port_frame_leave(ctx, 0x10);
}

/** 8005D9CC PSO3_TItem_DropInfo_Ctor (12 instructions). Runs DropInfo_Init and returns self. */
void port_TItem_DropInfo_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TItem_DropInfo_Init, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80065CE8 PSO3_TItemEquipBase_StatMod_CtorThunk (12 instructions). Calls StatMod_Init and returns self. */
void port_TItemEquipBase_StatMod_CtorThunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TItemEquipBase_StatMod_Init, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8006A660 PSO3_TCardTexLoadTask_TestFlag2 (10 instructions). Tests bit 2 of the flag word at self+0x1C. */
void port_TCardTexLoadTask_TestFlag2(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Bits32_Test_8001968C, self + CARDTEXTASK_FLAGS, 2);
    port_frame_leave(ctx, 0x10);
}

/** 8006B10C PSO3_TItemLoad_AllocModelCache (12 instructions). Allocates a 0x6000-byte model cache and resets its counter. */
void port_TItemLoad_AllocModelCache(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 block = guest_call(ctx, PSO3_OperatorNew_800A5494, 0x6000);
    g_w32(ctx, SMALL_DATA(SD_ITEM_MODEL_CACHE), block);
    g_w32(ctx, SMALL_DATA(SD_ITEM_MODEL_CACHE_COUNT), 0);
    port_frame_leave(ctx, 0x10);
}

/** 8007ADE0 PSO3_TItemDualTrail_TestFlag100000 (9 instructions). Tests flag 0x100000 via PSO3_TestFlagsAt30. */
void port_TItemDualTrail_TestFlag100000(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[4] = 0x100000u; /* lis r4, 0x10 */
    guest_call(ctx, PSO3_TestFlagsAt30_8000EFEC, self, 0x100000u);
    port_frame_leave(ctx, 0x10);
}

/** 8007AE78 PSO3_TItemWeaponBase_SetFlag1C0_4 (9 instructions). Calls PSO3_TItem_OrFlags1C0(self, 4). */
void port_TItemWeaponBase_SetFlag1C0_4(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_TItem_OrFlags1C0, self, 4);
    port_frame_leave(ctx, 0x10);
}

/** 8007B654 PSO3_TItemEquip_GetAttachNodePos (10 instructions). Forwards to GetModelNodePos with the node index at +0x1D6. */
void port_TItemEquip_GetAttachNodePos(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 node = (u32)(s32)g_s16(ctx, self + ITEMEQUIP_ATTACH_NODE);
    guest_call(ctx, PSO3_TObj_GetModelNodePos_8007B54C, self, node, arg4);
    port_frame_leave(ctx, 0x10);
}

/** 800A6C28 PSO3_NpcTownMotion_Load (11 instructions). Loads the cached decrypted file and stores the pointer in -0x57B8(r13). */
void port_NpcTownMotion_Load(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 res = guest_call(ctx, PSO3_File_LoadDecryptCached, G_STR_PLY_MOTION_NPC_TOWN_CPT /* lis -0x7fc1; addi -0x4880 */);
    g_w32(ctx, SMALL_DATA(SD_NPC_TOWN_MOTION), res);
    port_frame_leave(ctx, 0x10);
}

/** 800BBB40 PSO3_TObjContainerBase_GetModelEntryB (10 instructions). Returns PSO3_BinModel_GetEntry(global model, index). */
void port_TObjContainerBase_GetModelEntryB(CPUState* ctx) {
    const u32 index = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[4] = index;
    const u32 model = g_u32(ctx, SMALL_DATA(SD_BIN_MODEL));
    guest_call(ctx, PSO3_BinModel_GetEntry_8001B6B0, model, index);
    port_frame_leave(ctx, 0x10);
}

/** 800BE420 PSO3_TObjQuestCol2_DeleteGlobalInstance (11 instructions). Marks the global instance for deletion if it exists. */
void port_TObjQuestCol2_DeleteGlobalInstance(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 inst = g_u32(ctx, SMALL_DATA(SD_QUESTCOL2_INSTANCE));
    ctx->gpr[3] = inst;
    if (inst != 0) guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, inst);
    port_frame_leave(ctx, 0x10);
}

/** 8010C328 PSO3_CardColl_SaveIfMulti (12 instructions). If the battle scene check is non-zero, saves the card collection from GD. */
void port_CardColl_SaveIfMulti(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    if (guest_call(ctx, PSO3_Battle_IsScene0EAnd440CIs1) != 0) {
        ctx->gpr[3] = 0;
        guest_call(ctx, PSO3_CardColl_SaveFromGD, 0);
    }
    port_frame_leave(ctx, 0x10);
}

/** 80120170 PSO3_Area_ResetToDefault_ThunkA (8 instructions). Forwards all arguments to PSO3_Area_ResetToDefault. */
void port_Area_ResetToDefault_ThunkA(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5], a6 = ctx->gpr[6];
    const u32 a7 = ctx->gpr[7], a8 = ctx->gpr[8], a9 = ctx->gpr[9], a10 = ctx->gpr[10];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Area_ResetToDefault, a3, a4, a5, a6, a7, a8, a9, a10);
    port_frame_leave(ctx, 0x10);
}

/** 801575C4 PSO3_Fog_DisableAndResetView (12 instructions). Resets blend, disables fog, resets the full-screen view, sets global 4. */
void port_Fog_DisableAndResetView(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Nj_SetBlendSrcAlpha_8009F584, a3, a4, a5);
    guest_call(ctx, PSO3_Fog_Disable_800FB938);
    guest_call(ctx, PSO3_Gx_ResetFullScreenView_8001E7A8);
    guest_call(ctx, PSO3_Global_Set4fbc, 4);
    port_frame_leave(ctx, 0x10);
}

/** 80171438 PSO3_TWindowMessageQuest_CreateAtWidgetPos (12 instructions). Gets widget 0xB5 position and creates the quest message window. */
void port_TWindowMessageQuest_CreateAtWidgetPos(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 pos = guest_call(ctx, PSO3_UiLayout_GetWidgetPos, 0xB5);
    guest_call(ctx, PSO3_TWindowMessageQuest_New, pos, G_MESSAGE_QUEST_WIN_PARAMS /* lis -0x7fc1; addi 0x3424 */);
    port_frame_leave(ctx, 0x10);
}

/** 80195520 PSO3_TMotionGetterTable_EqualsPair (8 instructions). Forwards all arguments to PSO3_Object_ComparePair. */
void port_TMotionGetterTable_EqualsPair(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5], a6 = ctx->gpr[6];
    const u32 a7 = ctx->gpr[7], a8 = ctx->gpr[8], a9 = ctx->gpr[9], a10 = ctx->gpr[10];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Object_ComparePair, a3, a4, a5, a6, a7, a8, a9, a10);
    port_frame_leave(ctx, 0x10);
}

/** 80195614 PSO3_PlyMotionSet_ShutdownField (10 instructions). Frees the motion pool field, then sets mode 0. */
void port_PlyMotionSet_ShutdownField(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5], a6 = ctx->gpr[6];
    const u32 a7 = ctx->gpr[7], a8 = ctx->gpr[8], a9 = ctx->gpr[9], a10 = ctx->gpr[10];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_PlyMotionPool_Field_Free, a3, a4, a5, a6, a7, a8, a9, a10);
    guest_call(ctx, PSO3_PlyMotionSet_SetMode, 0);
    port_frame_leave(ctx, 0x10);
}

/** 80195644 PSO3_PlyMotionSet_InitField (10 instructions). Sets motion mode 1 and allocates the field motion pool. */
void port_PlyMotionSet_InitField(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_PlyMotionSet_SetMode, 1);
    guest_call(ctx, PSO3_PlyMotionPool_Field_Alloc);
    port_frame_leave(ctx, 0x10);
}

/** 8019A8B4 PSO3_LoadPlayerFootstampGvm (11 instructions). Loads the footstamp PVM and stores the handle in r13-0x4DB0. */
void port_LoadPlayerFootstampGvm(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 handle = guest_call(ctx, PSO3_LoadPvmFileTls, G_STR_PLAYER_FOOTSTAMP_GVM /* lis -0x7fbf; addi 0x1be0 */);
    g_w32(ctx, SMALL_DATA(SD_FOOTSTAMP_PVM), handle);
    port_frame_leave(ctx, 0x10);
}

/** 801D9E64 PSO3_FieldObjTargetCheck_04 (10 instructions). Returns whether SubCmd_ValidateFieldObjTarget returned nonzero. */
void port_FieldObjTargetCheck_04(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 r = guest_call(ctx, PSO3_SubCmd_ValidateFieldObjTarget);
    ctx->gpr[3] = r != 0;
    port_frame_leave(ctx, 0x10);
}

/** 801DAD40 PSO3_FieldObjTargetCheck_21 (10 instructions). Returns whether the target validation returned nonzero. */
void port_FieldObjTargetCheck_21(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 r = guest_call(ctx, PSO3_SubCmd_ValidateFieldObjTarget);
    ctx->gpr[3] = (r != 0) ? 1 : 0;
    port_frame_leave(ctx, 0x10);
}

/** 801DD2E4 PSO3_Figure_QueryFlagByIndex (12 instructions). Looks up a state pointer by index and queries its flag. */
void port_Figure_QueryFlagByIndex(CPUState* ctx) {
    const u32 index = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 table = G_AI_PLAYER_TABLE; /* lis -0x7fb1; addi -0x64f8 */
    const u32 state = g_u32(ctx, table + (index << 2));
    guest_call(ctx, PSO3_Figure_QueryFlagByState, state);
    port_frame_leave(ctx, 0x10);
}

/** 801F4B58 PSO3_TObjMotion_SetMotionImmediate_Thunk (8 instructions). Forwards its arguments to TObjMotion_SetMotionImmediate. */
void port_TObjMotion_SetMotionImmediate_Thunk(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5], a6 = ctx->gpr[6], a7 = ctx->gpr[7], a8 = ctx->gpr[8];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_TObjMotion_SetMotionImmediate, a3, a4, a5, a6, a7, a8);
    port_frame_leave(ctx, 0x10);
}

/** 801F8218 PSO3_TCFigureClaw_MotionTick (8 instructions). Forwards to AnimateUvScroll. */
void port_TCFigureClaw_MotionTick(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_TCFigureClaw_AnimateUvScroll, self);
    port_frame_leave(ctx, 0x10);
}

/** 801FA380 PSO3_TCFigureDarkGunner_CacheSpeedParam (10 instructions). Caches float param 3 at r13-0x47F4. */
void port_TCFigureDarkGunner_CacheSpeedParam(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_TCFigureDarkGunner_GetParamFloat, 3);
    write_f32(ctx, SMALL_DATA(SD_DARKGUNNER_SPEED), ctx->fpr[1]);
    port_frame_leave(ctx, 0x10);
}

/** 80201264 PSO3_TCFigureHumor_CopyPositionTo (9 instructions). Copy12Bytes(self + HUMOR_POSITION, dest). */
void port_TCFigureHumor_CopyPositionTo(CPUState* ctx) {
    const u32 self = ctx->gpr[3], dest = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Copy12Bytes, self + HUMOR_POSITION, dest);
    port_frame_leave(ctx, 0x10);
}

/** 80209A04 PSO3_TCFigureCreatureBase_EquipVisual_Init (10 instructions). Fills two 5-word arrays (self+0, self+0x14) with -1. */
void port_TCFigureCreatureBase_EquipVisual_Init(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 off = 0;
    for (int i = 0; i < 5; i++) {
        const u32 p = self + off;
        off += 4;
        g_w32(ctx, p, 0xFFFFFFFFu);
        g_w32(ctx, p + EQUIPVISUAL_SECOND_ARRAY, 0xFFFFFFFFu);
    }
    ctx->gpr[0] = 5;
    ctx->gpr[4] = off;
    ctx->gpr[5] = 0xFFFFFFFFu;
    ctx->gpr[6] = self + off - 4;
    ctx->ctr = 0;
}

/** 80209B08 PSO3_TCFigureCreatureBase_FogDisable_Push (13 instructions). Increments the fog-disable counter; disables fog on the 0->1 transition. */
void port_TCFigureCreatureBase_FogDisable_Push(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 old = g_u32(ctx, SMALL_DATA(SD_FOG_DISABLE_COUNT));
    const u32 now = old + 1;
    ctx->gpr[3] = old;
    ctx->gpr[0] = now;
    g_w32(ctx, SMALL_DATA(SD_FOG_DISABLE_COUNT), now);
    if (now == 1) guest_call(ctx, PSO3_Fog_Disable_800FB938);
    port_frame_leave(ctx, 0x10);
}

/** 8020BE64 PSO3_TCFigureCreatureBase_SetTevSwapAlphaFromRed (8 instructions). Thunk to the GX TEV swap setter. */
void port_TCFigureCreatureBase_SetTevSwapAlphaFromRed(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Gx_SetTevSwapAlphaFromRed_8009EA70, ctx->gpr[3]);
    port_frame_leave(ctx, 0x10);
}

/** 80214554 PSO3_TCAeFrmBigCard_SubThunkS8 (2 instructions). Adjusts this by -0xD8 and tail-calls PSO3_TCAeFrmBigCard_IsNoCardShown. */
void port_TCAeFrmBigCard_SubThunkS8(CPUState* ctx) {
    const u32 self = ctx->gpr[3] - BIGCARD_THIS_ADJUST;
    ctx->gpr[3] = self;
    guest_call(ctx, PSO3_TCAeFrmBigCard_IsNoCardShown, self, ctx->gpr[4], ctx->gpr[5], ctx->gpr[6], ctx->gpr[7], ctx->gpr[8], ctx->gpr[9], ctx->gpr[10]);
}

/** 80214564 PSO3_TCAeFrmBigCard_Thunk_TCAeFrmBigCard_GetU32_188Slot12Slot6 (2 instructions). Adjusts this by -0xD8 and tail-jumps to GetU32_188Slot12 (reads the word at +0x188). */
void port_TCAeFrmBigCard_Thunk_TCAeFrmBigCard_GetU32_188Slot12Slot6(CPUState* ctx) {
    ctx->gpr[3] = ctx->gpr[3] - BIGCARD_THIS_ADJUST;
    guest_call(ctx, PSO3_TCAeFrmBigCard_GetU32_188Slot12, ctx->gpr[3]);   /* b PSO3_TCAeFrmBigCard_GetU32_188Slot12 */
}

/** 8021456C PSO3_TCAeFrmBigCard_SubThunkS5 (2 instructions). Adjusts this by -0xD8 and tail-calls CreateClipPlayerFromBattleRes. */
void port_TCAeFrmBigCard_SubThunkS5(CPUState* ctx) {
    const u32 self = ctx->gpr[3] - BIGCARD_THIS_ADJUST;
    const u32 a4 = ctx->gpr[4], a5 = ctx->gpr[5], a6 = ctx->gpr[6];
    ctx->gpr[3] = self;
    guest_call(ctx, PSO3_Effect_CreateClipPlayerFromBattleRes, self, a4, a5, a6); /* CHECK: tail call passes unknown extra args r4-r6 through unchanged */
}

/** 80214574 PSO3_TCAeFrmBigCard_SubThunkS4 (2 instructions). Adjusts this by -0xD8 and tail-calls FindAndInvokeByKind. */
void port_TCAeFrmBigCard_SubThunkS4(CPUState* ctx) {
    const u32 self = ctx->gpr[3] - BIGCARD_THIS_ADJUST;
    ctx->gpr[3] = self;
    guest_call(ctx, PSO3_TCFrameItem_FindAndInvokeByKind, self, ctx->gpr[4], ctx->gpr[5], ctx->gpr[6], ctx->gpr[7], ctx->gpr[8], ctx->gpr[9], ctx->gpr[10]);
}

/** 8021457C PSO3_TCAeFrmBigCard_vf15_thunkd8 (2 instructions). Adjusts this by -0xD8 and tail-calls GetShownCardFlag. */
void port_TCAeFrmBigCard_vf15_thunkd8(CPUState* ctx) {
    ctx->gpr[3] = ctx->gpr[3] - BIGCARD_THIS_ADJUST;
    ctx->gpr[3] = guest_call(ctx, PSO3_TCAeFrmBigCard_GetShownCardFlag, ctx->gpr[3]);
}

/** 80228314 PSO3_Tex_LoadCardWindow (12 instructions). Loads the card window PVM into the texture list. */
void port_Tex_LoadCardWindow(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* Pass the PVM and texture-list addresses in r3/r4 (left in the registers like the original). */
    ctx->gpr[3] = G_STR_CARD_WINDOW_PVM; /* lis -0x7fbe; addi -0x6810 */
    ctx->gpr[4] = G_CARD_WINDOW_TEX; /* lis -0x7fb8; addi -0x7c7c */
    guest_call(ctx, PSO3_TexList_LoadPvmInto, G_STR_CARD_WINDOW_PVM, G_CARD_WINDOW_TEX);
    port_frame_leave(ctx, 0x10);
}

/** 80229438 PSO3_StageTable_GetFogId (12 instructions). Returns the word at +4 of the current scene's 0x20-byte stage table entry. */
void port_StageTable_GetFogId(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 scene = guest_call(ctx, PSO3_Scene_GetCurrentId_802304C4);
    const u32 table = g_u32(ctx, SMALL_DATA(SD_STAGE_TABLE));
    ctx->gpr[0] = table;
    ctx->gpr[3] = g_u32(ctx, table + (scene << 5) + 4);
    port_frame_leave(ctx, 0x10);
}

/** 8027297C PSO3_TCardRulerServer_GetCardRecord (9 instructions). Looks up the card record for the id at self+0x10. */
void port_TCardRulerServer_GetCardRecord(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_CardTable_GetRecordById_b_8023FB34, g_u32(ctx, self + RULERSERVER_CARD_ID));
    port_frame_leave(ctx, 0x10);
}

/** 8028C97C PSO3_TCardEntryMenu_UpdateAux (11 instructions). If PSO3_Global_Get4268 is non-null, calls PSO3_BattlePrep_CheckStartableThunk. */
void port_TCardEntryMenu_UpdateAux(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 g = guest_call(ctx, PSO3_Global_Get4268);
    if (g != 0) guest_call(ctx, PSO3_BattlePrep_CheckStartableThunk, g);
    port_frame_leave(ctx, 0x10);
}

/** 80291588 PSO3_Field20_IsZeroViaThunk (9 instructions). Calls Field20_IsZero on the object at +0xC8. */
void port_Field20_IsZeroViaThunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Field20_IsZero, g_u32(ctx, self + ENTRYMENU_FIELD20_OBJ));
    port_frame_leave(ctx, 0x10);
}

/** 802919C8 PSO3_TCardEffectPool_ClearEmitterSlots (9 instructions). Zeroes the five words at this+0x74..0x84. */
void port_TCardEffectPool_ClearEmitterSlots(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 off = 0;
    for (int i = 0; i < 5; i++) {
        g_w32(ctx, self + off + EFFECTPOOL_EMITTER_SLOTS, 0);
        off += 4;
    }
    ctx->gpr[4] = off;      /* 0x14 */
    ctx->gpr[5] = 0;
    ctx->gpr[0] = 0x84;     /* last addi r0, r4, 0x74 */
}

/** 8029AFD4 PSO3_SysInit_CardTrade_Init (10 instructions). Clears r13-0x4208 and calls the no-op stub. */
void port_SysInit_CardTrade_Init(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    g_w32(ctx, SMALL_DATA(SD_CARDTRADE_STATE), 0);
    guest_call(ctx, PSO3_Stub_Nop_I, a3);
    port_frame_leave(ctx, 0x10);
}

/** 802DD248 PSO3_TMenuCharModel_DrawAtCopiedPosAlt_Thunk (8 instructions). Forwards to DrawAtCopiedPosAlt with unchanged args. */
void port_TMenuCharModel_DrawAtCopiedPosAlt_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_TMenuCharModel_DrawAtCopiedPosAlt, self);
    port_frame_leave(ctx, 0x10);
}

/** 802ED6DC PSO3_TPlayerMotionCtrlB_SetGlobalBit2 (10 instructions). Sets bit 2 in the global bit word at -0x3BD4(r13). */
void port_TPlayerMotionCtrlB_SetGlobalBit2(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Bits32_Set, SMALL_DATA(SD_MOTIONCTRL_BITS), 2);
    port_frame_leave(ctx, 0x10);
}

/** 802ED704 PSO3_TPlayerMotionCtrlB_TestGlobalBit2 (10 instructions). Tests bit 2 of a global 32-bit flag word. */
void port_TPlayerMotionCtrlB_TestGlobalBit2(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Bits32_Test_8001968C, SMALL_DATA(SD_MOTIONCTRL_BITS), 2);
    port_frame_leave(ctx, 0x10);
}

/** 802ED72C PSO3_TPlayerMotionCtrlB_SetGlobalBit1 (10 instructions). Sets bit 1 in the 32-bit bitset at r13-0x3BD4. */
void port_TPlayerMotionCtrlB_SetGlobalBit1(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[3] = SMALL_DATA(SD_MOTIONCTRL_BITS);
    ctx->gpr[4] = 1;
    guest_call(ctx, PSO3_Bits32_Set, SMALL_DATA(SD_MOTIONCTRL_BITS), 1);
    port_frame_leave(ctx, 0x10);
}

/** 802ED754 PSO3_TPlayerMotionCtrlB_TestGlobalBit1 (10 instructions). Returns PSO3_Bits32_Test(&global at r13-0x3BD4, 1). */
void port_TPlayerMotionCtrlB_TestGlobalBit1(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Bits32_Test_8001968C, SMALL_DATA(SD_MOTIONCTRL_BITS), 1);
    port_frame_leave(ctx, 0x10);
}
