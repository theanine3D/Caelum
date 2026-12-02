/* Batch80 readable ports: 2026-11-10 recordings audit, items, model terms, figure creatures, motion sets, stage props (pso_ep3_ports_batch80.md). */
#include "port.h"
static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }


/* ---- names for the offsets, stack slots, globals and constants used below ---- */

/* Object field offsets (self + X). Several unrelated classes live in this file, so each has its own prefix. */
enum {
    OBJ_VTABLE_AT_18       = 0x18,  /* vtable pointer of the item / figure motion / card server classes */
    OBJ_VTABLE_AT_8        = 0x08,  /* vtable pointer of the PlyMotionSet classes */
    TITEM_OWNER            = 0xF0,  /* TItemEquipBase: owner object */
    TITEM_OWNER_SUB        = 0x608, /* owner + 0x608: sub-object queried by TItem_GetF1C */
    SHIELD_BYTE_A          = 0x1A0, /* TItemProShield: first shield byte written to the item data */
    SHIELD_BYTE_B          = 0x1A1, /* TItemProShield: second shield byte */
    SCENE_FLAGS            = 0x20,  /* scene object flag word (bit 0 cleared outside sub-scene 0xF) */
    AREAREF_AREA           = 0x0C,  /* AreaRef: area id */
    AREAREF_STATE          = 0x18,  /* AreaRef: cached AreaState_Get0(area) */
    SKYSCENE_CHILD_A       = 0x10,  /* SkyScene: first child object */
    SKYSCENE_CHILD_B       = 0x14,  /* SkyScene: second child object */
    FIGURE_FRAME_ITEM      = 0x198, /* TCFigureCreatureBase: frame item (TCFrameItem) */
    FIGURE_TEXLIST         = 0xFC,  /* TCFigureCreatureBase: texlist set before drawing the motion */
    CHILDHOST_OVERLAY_A    = 0x66D8, /* stage child host: first overlay child list */
    CHILDHOST_OVERLAY_B    = 0x66E0, /* stage child host: second overlay child list */
    BATTLE_CARDREF_OBJ     = 0xDE0, /* battle object: card-ref resolver object */
    CARDENTRY_READY        = 0x14C, /* TCardEntryMenu: ready flag */
    EFFECTPOOL_SLOTS_A     = 0x24,  /* TCardEffectPool: first array of 10 effect slots */
    EFFECTPOOL_SLOTS_B     = 0x4C,  /* TCardEffectPool: second array of 10 effect slots */
    EFFECTPOOL_COUNT       = 0x20,  /* TCardEffectPool: word cleared last */
    SHOPSEQ_TABLE          = 0x20,  /* ShopSeq: table whose slot holds the pending items */
    PAGEDINFO_MODEL        = 0x104, /* TPagedInfoScreen: model (TBinModel) */
    VEC_Y                  = 4,     /* y component of a vec3 {x, y, z} */
    CARDSLOT_BONE_INDEX    = 8,     /* card slot sub object: s16 bone index */
    EVENTCMD_ARG           = 4,     /* event script command: s16 argument */
};

/* Stack slots (sp + X). */
enum {
    STK_POS_ROT_OUT = 8,    /* QueryOut14: output buffer handed to GetPosAndRot */
    STK_QUERY_OUT14 = 0xC,  /* QueryOut14: zero-initialised result word, copied to *out */
};

/* Small-data (r13-relative) globals, as offsets for SMALL_DATA(). */
#define SD_PRS_BUFFER          (-0x5AB4) /* PRS decompression buffer pointer */
#define SD_BINMODEL_GLOBAL     (-0x5AC8) /* global BinModel used by the Get*Thunk functions */
#define SD_FISH_MODEL          (-0x4E50) /* fish BinModel (or 0) */
#define SD_PLYMOTION_CHUNK     (-0x4E00) /* player motion chunk file */
#define SD_PLYMOTION_ARAM_ADDR (-0x4DF4) /* ARAM destination of the motion data */
#define SD_PLYMOTION_ARAM_SIZE (-0x4DF0) /* ARAM upload size of the motion data */
#define SD_PIGEON_MODEL        (-0x4D9C) /* pigeon BinModel (or 0) */
#define SD_RAINBOW_MODEL       (-0x49C8) /* rainbow BinModel (or 0) */
#define SD_BUTTERFLY_MODEL     (-0x49C0) /* butterfly BinModel (or 0) */
#define SD_PHOTONCHAIR_MODEL   (-0x4978) /* photon chair BinModel (or 0) */
#define SD_FOG_DISABLE_COUNT   (-0x44BC) /* nesting counter of fog-disable requests */
#define SD_OVERLAY_SKIP_FLAG   (-0x44B0) /* nonzero: skip the overlay lists */
#define SD_CARDMODE14_OBJ      (-0x4228) /* card mode 14 scenario object (or 0) */
#define SD_FIGUREMOTION_VT0    (-0x6DE0) /* word stored at +0 of a TCFigureMotion */
#define SD_CARDASSIST_VT0      (-0x6C10) /* word stored at +0 of a TCardAssistServer */
#define SD_CARDRULER_VT0       (-0x6BA0) /* word stored at +0 of a TCardRulerServer */

/* Float constants from the r2 constant pool. */
#define POOL_F32_1_0           (GUEST_R2 - 0x74A8) /* f32 1.0: returned when the item has no owner */
#define POOL_F32_10_0          (GUEST_R2 - 0x3F38) /* f32 10.0: height added to the figure position */

/* Constants and data addresses. */
#define ITEMTYPE0C_VTABLE      G_ITEMTYPE0C_VTABLE /* vtable of TItemType0C */
#define ITEMTYPE0D_VTABLE      G_ITEMTYPE0D_VTABLE /* vtable of TItemType0D */
#define SCENESYS_INIT_TABLE    G_SCENESYS_INIT_TABLE /* init table run in reverse by SceneSys_TermAllAndStop */
#define SCENESYS_INIT_COUNT    0x20        /* entries in that table */
#define PLYMOTION_FIELD_VT     G_PLYMOTION_FIELD_VT /* vtable of PlyMotionSet_Field */
#define PLYMOTION_BATTLE_VT    G_PLYMOTION_BATTLE_VT /* vtable of PlyMotionSet_Battle */
#define FIGURE_KEY_TABLE       G_FIGURE_KEY_TABLE /* 8-byte (key, value) entries, negative key ends the table */
#define FRAMEITEM_NAME_MAX     0x20        /* max characters in a TCFrameItem class name */
#define CARDRULER_HI           G_CARDRULER_HI /* lis -0x7fb8 left in r4 */
#define DECK_STATE_SIZE       0x5A18       /* bytes of deck edit state copied by DeckEdit_LoadState */
#define DECK_STATE_RULES_OFF  G_DECK_STATE_RULES_OFF  /* G_GAME_STATE + 0x1C68: battle rules inside the deck state */
#define BATTLE_RULES_DEST     G_CARDDEMO_RULES_SOURCE  /* battle rules destination */
#define CARDENTRY_STATE_READY 0x13         /* TCCMenuSeq state: ready */
#define CARDMODE14_INIT_TABLE G_CARDMODE14_INIT_TABLE  /* init table run in reverse at the end of card mode 14 */
#define CARDMODE14_INIT_COUNT 8            /* entries in that table */
#define EFFECTPOOL_SLOT_COUNT 10           /* effect slots per array */
#define CARDBATTLE_STRING_A   G_CARDBATTLE_STRING_A  /* returned in a card battle */
#define CARDBATTLE_STRING_B   G_CARDBATTLE_STRING_B  /* returned otherwise */
#define UNLOCK_CARD_COUNT     0x2A         /* number of unlock cards */
#define UNLOCK_CARD_FLAG_BASE 0x1770       /* global flag id of unlock card 0 (6000) */
#define SCENE_ID_0E   0xE          /* scene id 0xE: items act only for local player 0 */
#define SUBSCENE_ID_F         0xF          /* sub-scene id that keeps the scene flag */


/** 8005C494 PSO3_TItem_CanActLocally (18 instructions). Returns 1 unless the scene is 0xE and the local player index is nonzero. */
void port_TItem_CanActLocally(CPUState* ctx) {
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 result = 0;
    ctx->gpr[31] = 0;
    /* Not in card battle scene: always allowed. In it: only the local player index 0. */
    if (guest_call(ctx, PSO3_Scene_GetCurrent_8000E9C8) != SCENE_ID_0E) result = 1;
    else if (guest_call(ctx, PSO3_Battle_GetLocalPlayerIndexEx_800C66E0) == 0) result = 1;
    ctx->gpr[31] = result;
    ctx->gpr[3] = result & 0xFF;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8005C5D8 PSO3_TItemEquipBase_GetOwnerF608 (14 instructions). Returns GetF1C of the owner's +0x608 sub-object, or a pool constant when there is no owner. */
void port_TItemEquipBase_GetOwnerF608(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 owner = g_u32(ctx, self + TITEM_OWNER);
    ctx->gpr[3] = owner;
    if (owner) {
        guest_call(ctx, PSO3_TItem_GetF1C_8005C610, owner + TITEM_OWNER_SUB);
    } else {
        set_fpr(ctx, 1, g_f32(ctx, POOL_F32_1_0));
    }
    port_frame_leave(ctx, 0x10);
}

/** 8005C86C PSO3_TItem_BeginNoFog (16 instructions). If bit 2 of the flag word at r13-0x5B5C is clear, disable fog and set the bit. */
void port_TItem_BeginNoFog(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 flags = G_GAME_ITEM_BITS;
    /* Bit 2 clear: fog is not yet disabled by an item; disable it and remember. */
    if (guest_call(ctx, PSO3_Bits32_Test_8001968C, flags, 2) == 0) {
        guest_call(ctx, PSO3_Fog_Disable_800FB938);
        guest_call(ctx, PSO3_Bits32_Set, flags, 2);
    }
    port_frame_leave(ctx, 0x10);
}

/** 8005CCDC PSO3_TItem_Destroy (15 instructions). Removes the item from the id list, flags it and marks it for delete. */
void port_TItem_Destroy(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* Unlink from the id list, flag as dying, then queue the delete. */
    guest_call(ctx, PSO3_TItem_RemoveFromIdList, self);
    guest_call(ctx, PSO3_UIObject_SetFlag0x10_80018538, self);
    guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8006B09C PSO3_PRS_Decompress_Thunk (17 instructions). Decompresses arg with the global buffer in -0x5AB4(r13); 0 if either is null. */
void port_PRS_Decompress_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 buf = g_u32(ctx, SMALL_DATA(SD_PRS_BUFFER));
    ctx->gpr[4] = self;
    ctx->gpr[0] = buf;
    if (buf != 0 && self != 0) guest_call(ctx, PSO3_PRS_Decompress, buf, self);
    else ctx->gpr[3] = 0;
    port_frame_leave(ctx, 0x10);
}

/** 8006B478 PSO3_BinModel_GetEntryAux0C_Thunk (15 instructions). If out != 0, stores GetEntryAux0C(model, 0) to *out. */
void port_BinModel_GetEntryAux0C_Thunk(CPUState* ctx) {
    const u32 out = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = out;
    if (out) {
        ctx->gpr[3] = g_u32(ctx, SMALL_DATA(SD_BINMODEL_GLOBAL));
        guest_call(ctx, PSO3_BinModel_GetEntryAux0C_8001B69C, ctx->gpr[3], 0);
        g_w32(ctx, out, ctx->gpr[3]);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8006B4B4 PSO3_BinModel_GetEntry_Thunk2 (15 instructions). If out (r4) is non-null, stores BinModel_GetEntry(global at r13-0x5AC8, r3) there. */
void port_BinModel_GetEntry_Thunk2(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3], out = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = out;
    ctx->gpr[4] = arg3;
    if (out != 0) {
        const u32 entry = guest_call(ctx, PSO3_BinModel_GetEntry_8001B6B0, g_u32(ctx, SMALL_DATA(SD_BINMODEL_GLOBAL)), arg3);
        g_w32(ctx, out, entry);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800735B0 PSO3_TItemProShield_WriteItemData (17 instructions). Writes the two shield bytes at +0x1A0/+0x1A1 into the output buffer through two helpers. */
void port_TItemProShield_WriteItemData(CPUState* ctx) {
    const u32 self = ctx->gpr[3], out = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = out;
    ctx->gpr[30] = self;
    guest_call(ctx, PSO3_ByteSwap16InPlace_Thunk16, out, g_u8(ctx, self + SHIELD_BYTE_A));
    guest_call(ctx, PSO3_ByteSwap16InPlace_Thunk26, out, g_u8(ctx, self + SHIELD_BYTE_B));
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8007D940 PSO3_TItemType0C_Ctor (15 instructions). Base ctor, then sets the vtable at +0x18. */
void port_TItemType0C_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TItemEquipSub_Ctor, self);
    /* Registers r4/r0 keep the lis/addi leftovers of the original. */
    ctx->gpr[4] = 0x80440000u; /* lis -0x7fbc */
    ctx->gpr[3] = self;
    ctx->gpr[0] = ITEMTYPE0C_VTABLE;
    g_w32(ctx, self + OBJ_VTABLE_AT_18, ITEMTYPE0C_VTABLE);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8007E624 PSO3_TItemType0D_Ctor (18 instructions). Base ctor, vtable at +0x18, ORs flag 1 via 0x80078EB8, returns self. */
void port_TItemType0D_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TItemEquipSub_Ctor, self);
    ctx->gpr[0] = ITEMTYPE0D_VTABLE;
    g_w32(ctx, self + OBJ_VTABLE_AT_18, ITEMTYPE0D_VTABLE);
    guest_call(ctx, PSO3_TItem_OrFlags1C0, self, 1);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8009E48C PSO3_SceneSys_TermAllAndStop (18 instructions). Terminates quest download, scene sub, runs the init table in reverse, stops audio/movie and the scene system. */
void port_SceneSys_TermAllAndStop(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_SysInit_QuestDownload_Term);
    guest_call(ctx, PSO3_Scene_CurrentSub_Call4adbc);
    guest_call(ctx, PSO3_Scene_GetCurrentSub_Thunk12);
    guest_call(ctx, PSO3_InitTable_RunReverse, SCENESYS_INIT_TABLE, SCENESYS_INIT_COUNT);
    guest_call(ctx, PSO3_Adx_StopAll);
    guest_call(ctx, PSO3_Movie_StopAndEndFrame);
    guest_call(ctx, PSO3_Adx_StopAll);
    guest_call(ctx, PSO3_SceneSys_TermAll);
    port_frame_leave(ctx, 0x10);
}

/** 801323CC PSO3_Scene_GetCurrentSubAlt3 (16 instructions). Unless the current sub-scene is 0xF, clears bit 0 of self+0x20. */
void port_Scene_GetCurrentSubAlt3(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0, self) != SUBSCENE_ID_F) {
        g_w32(ctx, self + SCENE_FLAGS, g_u32(ctx, self + SCENE_FLAGS) & 0xFFFFFFFEu);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8013240C PSO3_AreaRef_SetArea (14 instructions). Stores the area id at +0x0C and caches AreaState_Get0(area) at +0x18. */
void port_AreaRef_SetArea(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    g_w32(ctx, self + AREAREF_AREA, arg4);
    ctx->gpr[3] = g_u32(ctx, self + AREAREF_AREA);
    const u32 state = guest_call(ctx, PSO3_AreaState_Get0, ctx->gpr[3]);
    g_w32(ctx, self + AREAREF_STATE, state);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80191AA8 PSO3_SysInit_FishModel_Term (14 instructions). Releases the fish model at -0x4E50(r13) and clears the pointer. */
void port_SysInit_FishModel_Term(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 model = g_u32(ctx, SMALL_DATA(SD_FISH_MODEL));
    ctx->gpr[3] = model;
    if (model) {
        guest_call(ctx, PSO3_TBinModel_Release, model, 1);
        ctx->gpr[0] = 0;
        g_w32(ctx, SMALL_DATA(SD_FISH_MODEL), 0);
    }
    port_frame_leave(ctx, 0x10);
}

/** 801956C4 PSO3_PlyMotionSet_Field_Ctor (15 instructions). Runs the base constructor, then installs the vtable at +8. Returns self. */
void port_PlyMotionSet_Field_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Vt804863c0_Ctor, self);
    g_w32(ctx, self + OBJ_VTABLE_AT_8, PLYMOTION_FIELD_VT);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80195BF4 PSO3_PlyMotionData_UploadAram (14 instructions). Gets the chunk file buffer and writes it synchronously to ARAM. */
void port_PlyMotionData_UploadAram(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[3] = g_u32(ctx, SMALL_DATA(SD_PLYMOTION_CHUNK));
    const u32 buffer = guest_call(ctx, PSO3_RelChunkFile_GetBuffer, ctx->gpr[3]);
    ctx->gpr[5] = g_u32(ctx, SMALL_DATA(SD_PLYMOTION_ARAM_ADDR));
    ctx->gpr[4] = buffer;
    ctx->gpr[6] = g_u32(ctx, SMALL_DATA(SD_PLYMOTION_ARAM_SIZE));
    guest_call(ctx, PSO3_Aram_WriteSync, 1, buffer, ctx->gpr[5], ctx->gpr[6]);
    port_frame_leave(ctx, 0x10);
}

/** 8019B2EC PSO3_SysInit_PigeonModel_Term (14 instructions). Releases the pigeon model and clears the global. */
void port_SysInit_PigeonModel_Term(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 model = g_u32(ctx, SMALL_DATA(SD_PIGEON_MODEL));
    ctx->gpr[3] = model;
    if (model) {
        guest_call(ctx, PSO3_TBinModel_Release, model, 1);
        ctx->gpr[0] = 0;
        g_w32(ctx, SMALL_DATA(SD_PIGEON_MODEL), 0);
    }
    port_frame_leave(ctx, 0x10);
}

/** 801CF6D4 PSO3_SysInit_RainbowModel_Term (14 instructions). Releases the rainbow BinModel at r13-0x49C8 (if any) and clears the pointer. */
void port_SysInit_RainbowModel_Term(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 model = g_u32(ctx, SMALL_DATA(SD_RAINBOW_MODEL));
    ctx->gpr[3] = model;
    if (model != 0) {
        guest_call(ctx, PSO3_TBinModel_Release, model, 1);
        g_w32(ctx, SMALL_DATA(SD_RAINBOW_MODEL), 0);
    }
    port_frame_leave(ctx, 0x10);
}

/** 801D05C8 PSO3_SysInit_ButterflyModel_Term (14 instructions). Releases the model in -0x49C0(r13) and clears the slot. */
void port_SysInit_ButterflyModel_Term(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 model = g_u32(ctx, SMALL_DATA(SD_BUTTERFLY_MODEL));
    ctx->gpr[3] = model;
    if (model != 0) {
        guest_call(ctx, PSO3_TBinModel_Release, model, 1);
        ctx->gpr[0] = 0;
        g_w32(ctx, SMALL_DATA(SD_BUTTERFLY_MODEL), 0);
    }
    port_frame_leave(ctx, 0x10);
}

/** 801D4E8C PSO3_TPlyPhotonChair_ReleaseModel (14 instructions). Releases the model at -0x4978(r13) and clears the pointer. */
void port_TPlyPhotonChair_ReleaseModel(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 model = g_u32(ctx, SMALL_DATA(SD_PHOTONCHAIR_MODEL));
    ctx->gpr[3] = model;
    if (model) {
        guest_call(ctx, PSO3_TBinModel_Release, model, 1);
        ctx->gpr[0] = 0;
        g_w32(ctx, SMALL_DATA(SD_PHOTONCHAIR_MODEL), 0);
    }
    port_frame_leave(ctx, 0x10);
}

/** 801F4264 PSO3_StageComp_SkyScene_RenderPass2 (14 instructions). Renders the children at +0x10 and +0x14 in pass 2. */
void port_StageComp_SkyScene_RenderPass2(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    ctx->gpr[3] = g_u32(ctx, self + SKYSCENE_CHILD_A);
    guest_call(ctx, PSO3_TObject_RenderChildrenPass2_801346F0, ctx->gpr[3]);
    ctx->gpr[3] = g_u32(ctx, self + SKYSCENE_CHILD_B);
    guest_call(ctx, PSO3_TObject_RenderChildrenPass2_801346F0, ctx->gpr[3]);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801F429C PSO3_StageComp_SkyScene_Update (14 instructions). Updates the children at +0x10 and +0x14. */
void port_StageComp_SkyScene_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObject_UpdateChildren_801347B0, g_u32(ctx, self + SKYSCENE_CHILD_A));
    guest_call(ctx, PSO3_TObject_UpdateChildren_801347B0, g_u32(ctx, self + SKYSCENE_CHILD_B));
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801F460C PSO3_StageSub_LoadMapGvmAndSetScene (14 instructions). Scene_SetCurrent(r3), Global_Set5398(r4), then StageSub_LoadMapGvm. */
void port_StageSub_LoadMapGvmAndSetScene(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = arg4;
    guest_call(ctx, PSO3_Scene_SetCurrent, arg3);
    guest_call(ctx, PSO3_Global_Set5398, arg4);
    guest_call(ctx, PSO3_StageSub_LoadMapGvm);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802099C8 PSO3_TCFigureCreatureBase_Sub_DtorFree (15 instructions). Frees self when non-null and the delete flag (s16) is positive; returns self. */
void port_TCFigureCreatureBase_Sub_DtorFree(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* Free only when the caller asked for deletion (positive flag in r4). */
    if (self && (s16)arg4 > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80209B3C PSO3_TCFigureCreatureBase_FogEnable_Pop (17 instructions). Decrements the fog-disable counter (r13-0x44BC); enables fog at <= 0; clamps the counter at 0. */
void port_TCFigureCreatureBase_FogEnable_Pop(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 count = g_u32(ctx, SMALL_DATA(SD_FOG_DISABLE_COUNT));
    ctx->gpr[3] = count;
    const u32 dec = count - 1;
    ctx->gpr[0] = dec;
    g_w32(ctx, SMALL_DATA(SD_FOG_DISABLE_COUNT), dec);
    /* Last disable request popped: fog may be turned back on. */
    if (!((s32)dec > 0)) guest_call(ctx, PSO3_Fog_Enable_800FB95C);
    /* Unbalanced pops must not leave the counter negative. */
    ctx->gpr[0] = g_u32(ctx, SMALL_DATA(SD_FOG_DISABLE_COUNT));
    if (!((s32)ctx->gpr[0] >= 0)) {
        ctx->gpr[0] = 0;
        g_w32(ctx, SMALL_DATA(SD_FOG_DISABLE_COUNT), 0);
    }
    port_frame_leave(ctx, 0x10);
}

/** 80209D98 PSO3_TCFigureBoss_UpdateSub20 (16 instructions). Gets the owner card data's Sub20 object and calls Set20 with arg4. */
void port_TCFigureBoss_UpdateSub20(CPUState* ctx) {
    const u32 arg4 = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = arg4;
    guest_call(ctx, PSO3_TCFigureCreatureBase_GetOwnerCardData_80210960);
    const u32 sub = guest_call(ctx, PSO3_Obj_GetSub20_801DEA0C);
    if (sub != 0) guest_call(ctx, PSO3_Object_Set20, sub, arg4);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8020BBF4 PSO3_TCFigureCreatureBase_BeginOverlayDraw (18 instructions). Begins bone capture for the card slot's sub object, then CardFigure_BeginOverlayDraw. */
void port_TCFigureCreatureBase_BeginOverlayDraw(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    ctx->gpr[4] = 0xFFFFFFFFu;
    guest_call(ctx, PSO3_TCFigureCreatureBase_GetCardSlotObj_802109FC, self, 0xFFFFFFFFu);
    /* Find the bone of this figure's card slot, capture its bones, then begin the overlay draw. */
    const u32 sub = guest_call(ctx, PSO3_CardSlot_GetSubD8_80144FA0, ctx->gpr[3], 0xFFFFFFFFu);
    const u32 bone = (u32)(s32)g_s16(ctx, sub + CARDSLOT_BONE_INDEX);
    ctx->gpr[4] = bone;
    ctx->gpr[3] = self;
    const u32 ret = guest_call(ctx, PSO3_TCFigure_BeginBoneCapture_80211AA8, self, bone);
    guest_call(ctx, PSO3_CardFigure_BeginOverlayDraw_80211570, ret, bone); /* CHECK: BeginOverlayDraw gets r3/r4 left over from BeginBoneCapture (passed as-is) */
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8020E724 PSO3_TCFigureCreatureBase_LookupTable80474338 (18 instructions). Searches the 8-byte entries at 0x80474338 (key, value) until a negative key; returns the value or -1. */
void port_TCFigureCreatureBase_LookupTable80474338(CPUState* ctx) {
    const u32 table = FIGURE_KEY_TABLE;
    const s32 key = (s32)(s16)ctx->gpr[4];
    u32 off = 0;
    ctx->gpr[0] = (u32)key;
    ctx->gpr[4] = table;
    for (;;) {
        const u32 entry = g_u32(ctx, table + off);
        ctx->gpr[5] = entry;
        if ((s32)entry < 0) { ctx->gpr[3] = 0xFFFFFFFFu; return; }
        if (key == (s32)entry) {
            ctx->gpr[3] = g_u32(ctx, table + off + 4);
            return;
        }
        off += 8;
    }
}

/** 80210764 PSO3_TCFigureCreature_QueryOut14 (18 instructions). Calls GetPosAndRot(r3, r4, sp+8) with a zeroed local at sp+0xC; if out (r5) is non-null stores that local there. */
void port_TCFigureCreature_QueryOut14(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3], arg4 = ctx->gpr[4], out = ctx->gpr[5];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = out;
    g_w32(ctx, sp + STK_QUERY_OUT14, 0);
    guest_call(ctx, PSO3_TCFigureCreatureBase_GetPosAndRot_802107AC, arg3, arg4, sp + STK_POS_ROT_OUT);
    if (out != 0) g_w32(ctx, out, g_u32(ctx, sp + STK_QUERY_OUT14));
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80210918 PSO3_Obj_GetSub20ForFrameItem (18 instructions). Returns Sub20 of the frame item at +0x198, or 0 at any null. */
void port_Obj_GetSub20ForFrameItem(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 r = g_u32(ctx, self + FIGURE_FRAME_ITEM);
    ctx->gpr[3] = r;
    if (r != 0) {
        r = guest_call(ctx, PSO3_TCFrameItem_Get_20_80201DA0, r);
        if (r != 0) {
            r = guest_call(ctx, PSO3_Obj_GetSub20_801DEA0C, r);
            if (r != 0) { port_frame_leave(ctx, 0x10); return; }
        }
    }
    ctx->gpr[3] = 0;
    port_frame_leave(ctx, 0x10);
}

/** 80212840 PSO3_TCFigureCreatureBase_DrawMotionWithTexlist (14 instructions). Sets the texlist from +0xFC then draws the motion env map. */
void port_TCFigureCreatureBase_DrawMotionWithTexlist(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Nj_SetTexList_80388E20, g_u32(ctx, self + FIGURE_TEXLIST));
    guest_call(ctx, PSO3_TCFigureCreatureBase_DrawMotionEnvMap, self);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802128D0 PSO3_TCFigureMotion_Ctor (17 instructions). Base ctor, then sets +0x18 = 0x804746C0 and the vtable at +0 from r13-0x6DE0. */
void port_TCFigureMotion_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObjMotion_Ctor, self);
    g_w32(ctx, self + OBJ_VTABLE_AT_18, VTABLE_TCFigureMotion); /* lis -0x7fb9; addi 0x46c0 */
    g_w32(ctx, self, g_u32(ctx, SMALL_DATA(SD_FIGUREMOTION_VT0)));
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80212A40 PSO3_TCFrameItem_SetClassName (15 instructions). Copies a C string (max 0x20 chars) from src (r5) to dest (r4) and terminates it. */
void port_TCFrameItem_SetClassName(CPUState* ctx) {
    const u32 dest = ctx->gpr[4];
    u32 src = ctx->gpr[5];
    u32 p = dest;
    s32 n = 0;
    u32 ch;
    for (;;) {
        ch = g_u8(ctx, src);
        if ((s8)ch == 0) break;
        if (n >= FRAMEITEM_NAME_MAX) break;
        g_w8(ctx, p, (u8)ch);
        n++; src++; p++;
    }
    g_w8(ctx, dest + (u32)n, 0);
    ctx->gpr[0] = 0;
    ctx->gpr[3] = p;
    ctx->gpr[5] = src;
    ctx->gpr[6] = ch;
    ctx->gpr[7] = (u32)n;
}

/** 8021ABAC PSO3_StageComp_ChildHost_RenderOverlayLists (17 instructions). If -0x44B0(r13) is 0, renders children at +0x66D8 and +0x66E0. */
void port_StageComp_ChildHost_RenderOverlayLists(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const u32 flag = g_u32(ctx, SMALL_DATA(SD_OVERLAY_SKIP_FLAG));
    ctx->gpr[0] = flag;
    if ((s32)flag == 0) {
        guest_call(ctx, PSO3_TObject_RenderChildren_80134750, g_u32(ctx, self + CHILDHOST_OVERLAY_A));
        guest_call(ctx, PSO3_TObject_RenderChildren_80134750, g_u32(ctx, self + CHILDHOST_OVERLAY_B));
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8022A2B8 PSO3_StageComp_Prop80317104_Create (18 instructions). Allocates 0x10 bytes and constructs the prop in it; returns the object or NULL. */
void port_StageComp_Prop80317104_Create(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = arg;
    u32 mem = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x10);
    if (mem) {
        mem = guest_call(ctx, PSO3_StageComp_Prop_80317104_Ctor, mem, arg);
    }
    ctx->gpr[3] = mem;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8023F6B0 PSO3_Battle_ResolveCardRefOrReport_Thunk (14 instructions). If the +0xDE0 object exists, resolves the card ref with the negated third argument; otherwise returns arg4. */
void port_Battle_ResolveCardRefOrReport_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 obj = g_u32(ctx, self + BATTLE_CARDREF_OBJ);
    if (obj) {
        ctx->gpr[5] = (u32)(0 - arg5);
        guest_call(ctx, PSO3_Battle_ResolveCardRefOrReport_802436D4, obj, arg4, (u32)(0 - arg5));
    } else {
        ctx->gpr[3] = arg4;
    }
    port_frame_leave(ctx, 0x10);
}

/** 802559FC PSO3_TCFigureCreatureBase_GetPosAndRot_Thunk (16 instructions). Calls GetPosAndRot (flag 0) and adds a pool constant to the output Y (+4). */
void port_TCFigureCreatureBase_GetPosAndRot_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3], out = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[5] = 0;
    ctx->gpr[31] = out;
    guest_call(ctx, PSO3_TCFigureCreatureBase_GetPosAndRot_802107AC, self, out, 0);
    set_fpr(ctx, 1, g_f32(ctx, out + VEC_Y));
    set_fpr(ctx, 0, (float)(ctx->fpr[1] + g_f32(ctx, POOL_F32_10_0)));
    write_f32(ctx, out + VEC_Y, ctx->fpr[0]);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8026B920 PSO3_TCardAssistServer_Ctor (17 instructions). Runs the base constructor, sets the vtable at +0x18 and the -0x6C10(r13) value at +0. Returns self. */
void port_TCardAssistServer_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TCardAssistBase_Ctor, self);
    g_w32(ctx, self + OBJ_VTABLE_AT_18, VTABLE_TCardAssistServer);
    g_w32(ctx, self, g_u32(ctx, SMALL_DATA(SD_CARDASSIST_VT0)));
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80272A1C PSO3_TCardRulerServer_Ctor (17 instructions). Runs TCardRuler_Ctor, sets the vtable (0x8047E7D0) at +0x18 and the r13-0x6BA0 word at +0; returns self. */
void port_TCardRulerServer_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TCardRuler_Ctor, self);
    ctx->gpr[4] = CARDRULER_HI;
    ctx->gpr[3] = self;
    ctx->gpr[0] = VTABLE_TCardRulerServer; /* lis -0x7fb8; addi -0x1830 */
    g_w32(ctx, self + OBJ_VTABLE_AT_18, VTABLE_TCardRulerServer);
    ctx->gpr[0] = g_u32(ctx, SMALL_DATA(SD_CARDRULER_VT0));
    g_w32(ctx, self, ctx->gpr[0]);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80285C9C PSO3_DeckEdit_LoadState (18 instructions). Copies 0x5A18 bytes from the argument into the deck state at 0x804EBF68, then BattleRules_Copy(0x804D72B4, state + 0x1C68). */
void port_DeckEdit_LoadState(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[5] = 0x804F0000u; /* lis -0x7fb1 */
    ctx->gpr[4] = self;
    ctx->gpr[3] = G_GAME_STATE; /* lis -0x7fb1; addi -0x4098 */
    ctx->gpr[5] = DECK_STATE_SIZE;
    guest_call(ctx, PSO3_Nj_MemCopy_8038CED4, G_GAME_STATE, self, DECK_STATE_SIZE);
    ctx->gpr[4] = DECK_STATE_RULES_OFF;
    ctx->gpr[3] = BATTLE_RULES_DEST;
    guest_call(ctx, PSO3_BattleRules_Copy, BATTLE_RULES_DEST, DECK_STATE_RULES_OFF);
    port_frame_leave(ctx, 0x10);
}

/** 8028DDD8 PSO3_TCardEntryMenu_EnterReadyState (16 instructions). Builds the slot table, sets +0x14C = 1 and switches the menu sequence to state 0x13. */
void port_TCardEntryMenu_EnterReadyState(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_BattleEntry_BuildSlotTable_Thunk, self);
    ctx->gpr[0] = 1;
    ctx->gpr[3] = self;
    g_w32(ctx, self + CARDENTRY_READY, 1);
    ctx->gpr[4] = CARDENTRY_STATE_READY;
    guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, CARDENTRY_STATE_READY);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80291488 PSO3_CardMode14_Scenario_End (18 instructions). Stops audio, frees the object at r13-0x4228 and runs the init table 0x8047F100 in reverse. */
void port_CardMode14_Scenario_End(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Adx_StopAll);
    const u32 obj = g_u32(ctx, SMALL_DATA(SD_CARDMODE14_OBJ));
    ctx->gpr[3] = obj;
    if (obj) {
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, obj);
        ctx->gpr[0] = 0;
        g_w32(ctx, SMALL_DATA(SD_CARDMODE14_OBJ), 0);
    }
    guest_call(ctx, PSO3_InitTable_RunReverse, CARDMODE14_INIT_TABLE, CARDMODE14_INIT_COUNT);
    port_frame_leave(ctx, 0x10);
}

/** 80291CA4 PSO3_TCardEffectPool_ClearEffectSlots (13 instructions). Zeroes 10 words at +0x24 and 10 at +0x4C, then the word at +0x20. */
void port_TCardEffectPool_ClearEffectSlots(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 off = 0;
    for (int i = 0; i < EFFECTPOOL_SLOT_COUNT; i++) {
        g_w32(ctx, self + off + EFFECTPOOL_SLOTS_A, 0);
        g_w32(ctx, self + off + EFFECTPOOL_SLOTS_B, 0);
        off += 4;
    }
    ctx->gpr[4] = off;
    ctx->gpr[5] = 0;
    ctx->gpr[6] = 0;
    ctx->gpr[7] = self + off - 4;
    ctx->ctr = 0;
    ctx->gpr[0] = 0;
    g_w32(ctx, self + EFFECTPOOL_COUNT, 0);
}

/** 80293288 PSO3_ShopSeq_HasPendingItemsIfEventCmd (18 instructions). Looks up the table slot of the current event command's halfword at +4 and returns whether HasPendingItems is nonzero. */
void port_ShopSeq_HasPendingItemsIfEventCmd(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const u32 cmd = guest_call(ctx, PSO3_EventScript_CurCmd, self);
    const u32 slot = guest_call(ctx, PSO3_Table_GetSlot74, g_u32(ctx, self + SHOPSEQ_TABLE), (u32)g_s16(ctx, cmd + EVENTCMD_ARG));
    const u32 pending = guest_call(ctx, PSO3_ShopSeq_HasPendingItems, slot);
    ctx->gpr[3] = pending != 0 ? 1 : 0;   /* addic/subfe */
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802BA478 PSO3_TPagedInfoScreen_ReleaseModel (17 instructions). Releases the model at +0x104 and clears it. */
void port_TPagedInfoScreen_ReleaseModel(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const u32 model = g_u32(ctx, self + PAGEDINFO_MODEL);
    ctx->gpr[3] = model;
    if (model) {
        guest_call(ctx, PSO3_TBinModel_Release, model, 1);
        ctx->gpr[0] = 0;
        g_w32(ctx, self + PAGEDINFO_MODEL, 0);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802C51D4 PSO3_Scene_IsCardBattle_Thunk3 (14 instructions). Returns 0x8042180C when Scene_IsCardBattle is non-zero, else 0x80421840. */
void port_Scene_IsCardBattle_Thunk3(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 card = guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C);
    ctx->gpr[4] = 0x80420000u; /* lis -0x7fbe */
    ctx->gpr[3] = CARDBATTLE_STRING_B; /* lis -0x7fbe; addi 0x1840 */
    if (card != 0) ctx->gpr[3] = CARDBATTLE_STRING_A; /* lis -0x7fbe; addi 0x180c */
    port_frame_leave(ctx, 0x10);
}

/** 802CB460 PSO3_HasUnlockCard6000 (15 instructions). For 0 <= r3 < 0x2A returns GlobalFlag_TestBool(r3 + 0x1770), else 0. */
void port_HasUnlockCard6000(CPUState* ctx) {
    const s32 index = (s32)ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    if (index < 0 || index >= UNLOCK_CARD_COUNT) ctx->gpr[3] = 0;
    else guest_call(ctx, PSO3_GlobalFlag_TestBool, (u32)index + UNLOCK_CARD_FLAG_BASE);
    port_frame_leave(ctx, 0x10);
}

/** 802D2958 PSO3_TCardCameraDirector_SetMode_Thunk2 (14 instructions). Looks up the camera director in table 0x804E9B08 by index (r3) and, if set, calls SetCameraMode(director, r4...). */
void port_TCardCameraDirector_SetMode_Thunk2(CPUState* ctx) {
    const u32 idx = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 table = G_AI_PLAYER_TABLE; /* lis -0x7fb1; addi -0x64f8 */
    const u32 director = g_u32(ctx, table + (idx << 2));
    ctx->gpr[5] = 0x804F0000u;   /* lis r5 stays live into the call */
    ctx->gpr[3] = director;
    if (director) guest_call(ctx, PSO3_TCardCameraDirector_SetCameraMode, director, arg4);
    port_frame_leave(ctx, 0x10);
}

/** 802ED534 PSO3_PlyMotionSet_InitBattle (14 instructions). SetMode(2); if the battle motion pool allocation returns 0, SetMode(1). */
void port_PlyMotionSet_InitBattle(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_PlyMotionSet_SetMode, 2);
    if (guest_call(ctx, PSO3_PlyMotionPool_Battle_Alloc) == 0) guest_call(ctx, PSO3_PlyMotionSet_SetMode, 1);
    port_frame_leave(ctx, 0x10);
}

/** 802ED5C4 PSO3_PlyMotionSet_Battle_Ctor (15 instructions). Base ctor 0x80195A18, then vtable at +8; returns self. */
void port_PlyMotionSet_Battle_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Vt804863c0_Ctor, self);
    ctx->gpr[4] = G_CARDRULER_HI; /* lis -0x7fb8 */
    ctx->gpr[3] = self;
    ctx->gpr[0] = PLYMOTION_BATTLE_VT;
    g_w32(ctx, self + OBJ_VTABLE_AT_8, PLYMOTION_BATTLE_VT);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}
