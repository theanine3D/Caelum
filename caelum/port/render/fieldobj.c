/* fieldobj.c - render: 76 port(s), split out of hand_drwa.c, hand_drwb.c, hand_drwc.c, render_draw.c; the original headers are in
 * caelum/port/_split_done/. See port.h for the rules of a port. */

#include "port.h"

#include "layout.h"

/* `lis rX, hi` followed by `addi rY, rX, lo` (both as the disassembly prints them: signed) */
#define LISADDI(hi, lo) ((((u32)(hi) & 0xFFFFu) << 16) + (u32)(s32)(lo))

   /* (0, f1 x, f2 y, f3 z) */

/* ---- shared item-draw state (small data, r13-relative) ---- */
#define ITEM_COLOR_FLAGS  G_NJ_RENDER_MODE   /* current Nj color flags word (bit 0x10 = constant material) */

#include <stdlib.h>

#include <stdio.h>

/* register-level float ops, lanes as the recompiler sets them (single ops: both; fmr / fneg: ps0) */
#define R_LFS(d, a)        set_both(ctx, d, (f64)g_f32(ctx, a))

#define R_STFS(s, a)       st_f32(ctx, a, (f32)ctx->fpr[s])

#define R_FADDS(d, a, b)   set_both(ctx, d, (f64)fa(ctx->fpr[a], ctx->fpr[b]))

#define R_FSUBS(d, a, b)   set_both(ctx, d, (f64)fs(ctx->fpr[a], ctx->fpr[b]))

#define R_FDIVS(d, a, b)   set_both(ctx, d, (f64)fd(ctx->fpr[a], ctx->fpr[b]))

#define R_FMADDS(d, a, c, b) set_both(ctx, d, fmadds_x(ctx, ctx->fpr[a], ctx->fpr[c], ctx->fpr[b]))

static const u32 K_Scene_IsInBattleStage = PSO3_Scene_IsInBattleStage_8022CDD4;

static const u32 K_TestFlagsAt30       = PSO3_TestFlagsAt30_8000EFEC;

static const u32 K_IsState324Eq1       = PSO3_TObjPlayer_IsState324Eq1;

static const u32 K_GetU16_1C           = PSO3_TObjFieldBase_GetU16_1C_8000F0E0;

static const u32 K_Global_Get55c4      = PSO3_Global_Get55c4;

static const u32 K_FontSmall_NewLabelInt = PSO3_TFontSmallTask_NewLabelInt;

static const u32 K_FontSmall_CreateWithNumber = PSO3_TFontSmallTask_CreateWithNumber;

static const u32 K_FontSmall_CreateText = PSO3_TFontSmallTask_CreateText;

/* ---- skipped functions ----
 * 0x8002ABD0 PSO3_MemCardError_ShowBlocking (152 ins): a blocking per-frame loop (Pad_Update, ObjList_Draw,
 *            Disc_PollError, Frame_End until a frame count / disc error) - not portable as a one-shot.
 * Items worth a second look when proving: 0x80018288 (TAdDrawLineTask_Ctor: bias doubles assumed to be
 * 2^52+2^31 only through ints in -255..255), 0x80018618 / 0x80018A6C (end-text: per-glyph tables), 0x8003C8B4
 * (lightning bolt: reads f24/f25 left over from the caller when the point count is 0), 0x800334F8, 0x80032C04.
 * The brief's frame replay (generated/ports_frames.inc) is needed for every port that calls port_frame_enter here. */

 /* (desc, 4, 0x16, f1) */
static const u32 K_Nj_SetTexList        = PSO3_Nj_SetTexList_80388E20;

   /* (dst, src) */
static const u32 K_Nj_PushMatrixFrom    = PSO3_Nj_PushMatrixFrom_80387E78;

static const u32 K_Nj_PushMatrix        = PSO3_Nj_PushMatrix_803881B4;

static const u32 K_Nj_PopMatrix         = PSO3_Nj_PopMatrix_80388200;

   /* (0, angle) */
static const u32 K_Nj_RotateY           = PSO3_Nj_RotateY_80387898;

static const u32 K_Nj_Translate         = PSO3_Nj_Translate_80388288;

          /* (obj, mask) */
static const u32 K_Nj_DrawMotion = PSO3_Nj_DrawMotion_8038AFF0;

        /* (0, x, y, z) integer triple */
static const u32 K_Nj_SetMotionCallback = PSO3_Nj_SetMotionCallback_80394100;

static const u32 K_Nj_MotionRotAltInterpOn = PSO3_Nj_MotionRotAltInterpOn_80393FE4;

static const u32 K_Nj_MotionRotAltInterpOff = PSO3_Nj_MotionRotAltInterpOff_80393FF0;

static const u32 K_Nj_DrawMotionEnvMap = PSO3_Nj_DrawMotionEnvMap_80393F14;

   /* (matrix*) */
static const u32 K_Nj_TranslateM      = PSO3_Nj_TranslateM_80387CA8;

static const u32 K_Nj_DrawObjectEnvMap = PSO3_Nj_DrawObjectEnvMap_80393ADC;

     /* (in*, out*, f1) */
static const u32 K_Nj_TranslateV = PSO3_Nj_TranslateV_80387300;

static const u32 K_TObjEnemyBase_ApplyObjectLighting = PSO3_TObjEnemyBase_ApplyObjectLighting_8008EDA0;

static const u32 K_TObjMotion_DrawSkinned = PSO3_TObjMotion_DrawSkinned;

static const u32 K_Light_ApplySceneLight = PSO3_Light_ApplySceneLight_8008ECB8;

static const u32 K_Screen_DrawTransformedBorderQuads = PSO3_Screen_DrawTransformedBorderQuads;

static const u32 K_TObjFogCollision_ReturnZeroB = PSO3_TObjFogCollision_ReturnZeroB;

static const u32 K_TObjFogCollision_ReturnZeroA = PSO3_TObjFogCollision_ReturnZeroA;

static const u32 K_Nj_CalcPoint_Thunk = PSO3_Nj_CalcPoint_Thunk;

static const u32 K_Battle_GetLocalPlayerIndexEx = PSO3_Battle_GetLocalPlayerIndexEx_800C66E0;

static const u32 K_BinModel_GetEntry = PSO3_BinModel_GetEntry_8001B6B0;

static const u32 K_EffSlot_DispatchViaThunk = PSO3_EffSlot_DispatchViaThunk;

static const u32 K_Flags4_ClearBit1 = PSO3_Flags4_ClearBit1;

static const u32 K_Fog_Disable = PSO3_Fog_Disable_800FB938;

static const u32 K_Fog_Enable = PSO3_Fog_Enable_800FB95C;

static const u32 K_Font_DrawStringDefaultScale = PSO3_Font_DrawStringDefaultScale;

static const u32 K_Font_MeasureWidth = PSO3_Font_MeasureWidth_800A239C;

static const u32 K_GetGlobal5DA4 = PSO3_GetGlobal5DA4_8001E1CC;

static const u32 K_GetPtrOrDoubleDeref = PSO3_GetPtrOrDoubleDeref_8011B92C;

static const u32 K_Gfx_DrawColoredStrip2D = PSO3_Gfx_DrawColoredStrip2D_800FC024;

static const u32 K_Gfx_DrawLines3D = PSO3_Gfx_DrawLines3D;

static const u32 K_Gfx_DrawTriStrip = PSO3_Gfx_DrawTriStrip;

static const u32 K_Global5CF4_ActiveAndModeNot2or4 = PSO3_Global5CF4_ActiveAndModeNot2or4;

static const u32 K_Global_Get5db0 = PSO3_Global_Get5db0;

static const u32 K_Global_GetSignedHalf5da0 = PSO3_Global_GetSignedHalf5da0;

static const u32 K_Global_Set7a58 = PSO3_Global_Set7a58;

static const u32 K_Global_Set7a58_C = PSO3_Global_Set7a58_C;

static const u32 K_Global_SetHalf5da0 = PSO3_Global_SetHalf5da0_800C732C;

static const u32 K_Global_TestBit10 = PSO3_Global_TestBit10;

static const u32 K_Gx_ApplyScreenShift = PSO3_Gx_ApplyScreenShift_8001E674;

static const u32 K_Gx_DisableIndirect_b = PSO3_Gx_DisableIndirect_b;

static const u32 K_Gx_ResetFullScreenView = PSO3_Gx_ResetFullScreenView_8001E7A8;

static const u32 K_Gx_SetFullViewportScissor = PSO3_Gx_SetFullViewportScissor;

static const u32 K_Gx_SetSplitViewport = PSO3_Gx_SetSplitViewport;

static const u32 K_Heap_Alloc = PSO3_Heap_Alloc_80134514;

static const u32 K_Heap_Free = PSO3_Heap_Free;

static const u32 K_Lobby_GetNthPlayerSlot = PSO3_Lobby_GetNthPlayerSlot;

static const u32 K_Lobby_GetNthPlayerSlotFog_Thunk = PSO3_Lobby_GetNthPlayerSlotFog_Thunk;

static const u32 K_Lobby_GetNthPlayerSlotPos = PSO3_Lobby_GetNthPlayerSlotPos;

static const u32 K_LockOn_FindTargetForPlayer_Thunk = PSO3_LockOn_FindTargetForPlayer_Thunk;

static const u32 K_Mode_DistXZSq = PSO3_Mode_DistXZSq;

static const u32 K_Mode_StubbedModeFlag = PSO3_Mode_StubbedModeFlag;

static const u32 K_Mode_StubbedModeFlag_Thunk = PSO3_Mode_StubbedModeFlag_Thunk;

static const u32 K_ModelDrawQueue_Push = PSO3_ModelDrawQueue_Push;

static const u32 K_NjObjectTree_DrawRecursive = PSO3_NjObjectTree_DrawRecursive;

static const u32 K_Nj_DrawModel = PSO3_Nj_DrawModel_80389BF0;

static const u32 K_Nj_DrawObject = PSO3_Nj_DrawObject_80389B50;

static const u32 K_Nj_RotateX = PSO3_Nj_RotateX_80387D2C;

static const u32 K_Nj_RotateZ = PSO3_Nj_RotateZ_80387920;

static const u32 K_Nj_Scale = PSO3_Nj_Scale_803871E0;

static const u32 K_Nj_SetAlphaBlendDefault = PSO3_Nj_SetAlphaBlendDefault_8009F5B8;

static const u32 K_Nj_SetBlendSrcAlpha = PSO3_Nj_SetBlendSrcAlpha_8009F584;

static const u32 K_Nj_SetConstantAttr = PSO3_Nj_SetConstantAttr_8038D51C;

static const u32 K_Nj_SetConstantMaterial = PSO3_Nj_SetConstantMaterial_8038D528;

static const u32 K_Nj_SetTexList_Thunk = PSO3_Nj_SetTexList_Thunk;

static const u32 K_Nj_SetTextureNum = PSO3_Nj_SetTextureNum_80388E3C;

static const u32 K_Nj_Vec3_Add = PSO3_Nj_Vec3_Add_80386F6C;

static const u32 K_Nj_Vec3_Normalize = PSO3_Nj_Vec3_Normalize;

static const u32 K_Nj_Vec3_Sub = PSO3_Nj_Vec3_Sub_803879F4;

static const u32 K_ObjList_Draw = PSO3_ObjList_Draw_80133834;

static const u32 K_ObjList_PreUpdate_Stub = PSO3_ObjList_PreUpdate_Stub_80133498;

static const u32 K_ObjList_Present = PSO3_ObjList_Present_80133440;

static const u32 K_Obj_GetIdForScene = PSO3_Obj_GetIdForScene;

static const u32 K_Object_GetAt334 = PSO3_Object_GetAt334;

static const u32 K_Object_GetIndirect = PSO3_Object_GetIndirect_8011B90C;

static const u32 K_SE_Play = PSO3_SE_Play_80130608;

static const u32 K_Scene_GetCurrentSub = PSO3_Scene_GetCurrentSub_8011BAB0;

static const u32 K_Shadow_Disable = PSO3_Shadow_Disable;

static const u32 K_Shadow_SetupSpotProjection = PSO3_Shadow_SetupSpotProjection;

static const u32 K_SplitScreen_IsActive = PSO3_SplitScreen_IsActive_800C64F0;

static const u32 K_Stub_Nop_EH = PSO3_Stub_Nop_EH;

static const u32 K_Sub_8019208C = PSO3_TEffectDispatcher_ResetTevIndirect_Thunk;

static const u32 K_Sub_803870F0 = 0x803870F0u;

static const u32 K_Sub_80387168 = 0x80387168u;

static const u32 K_Sub_8038AFC8 = 0x8038AFC8u;

static const u32 K_Sub_8038B504 = 0x8038B504u;

static const u32 K_TAdDrawLineCtrl_GetInstance = PSO3_TAdDrawLineCtrl_GetInstance;

static const u32 K_TAdDrawLineTask_ClearFlag10 = PSO3_TAdDrawLineTask_ClearFlag10_80018220;

static const u32 K_TCameraCtrl_GetCurrentMode = PSO3_TCameraCtrl_GetCurrentMode;

static const u32 K_TEffectDispatcher_Dispatch_Thunk = PSO3_TEffectDispatcher_Dispatch_Thunk;

static const u32 K_TOMineDisp_Ctor = PSO3_TOMineDisp_Ctor;

static const u32 K_TOMineDisp_Dtor = PSO3_TOMineDisp_Dtor;

static const u32 K_TOMineTrapDisp_Ctor = PSO3_TOMineTrapDisp_Ctor;

static const u32 K_TOMineTrapDisp_GetGlobal7BC4 = PSO3_TOMineTrapDisp_GetGlobal7BC4;

static const u32 K_TOMineTrapDisp_TestFlag10000 = PSO3_TOMineTrapDisp_TestFlag10000;

static const u32 K_TOMineTrap_GetOwnerSlot = PSO3_TOMineTrap_GetOwnerSlot;

static const u32 K_TOMine_DrawExtraModel = PSO3_TOMine_DrawExtraModel;

static const u32 K_TOMine_DrawMainModel = PSO3_TOMine_DrawMainModel;

static const u32 K_TObjCardCityDoor_Closed_GetModelIndex = PSO3_TObjCardCityDoor_Closed_GetModelIndex;

static const u32 K_TObjCardCityDoor_GetModelIndex = PSO3_TObjCardCityDoor_GetModelIndex;

static const u32 K_TObjCardCityDoor_GetMotionIndex = PSO3_TObjCardCityDoor_GetMotionIndex;

static const u32 K_TObjCardCityMapWarp_GetVariantField0 = PSO3_TObjCardCityMapWarp_GetVariantField0;

static const u32 K_TObjCardCityMapWarp_GetVariantField1 = PSO3_TObjCardCityMapWarp_GetVariantField1;

static const u32 K_TObjCityAreaWarp_IsSceneCity = PSO3_TObjCityAreaWarp_IsSceneCity;

static const u32 K_TObjContainerBase_GetModelEntryA = PSO3_TObjContainerBase_GetModelEntryA;

static const u32 K_TObjFieldBase_GetU16_1C = PSO3_TObjFieldBase_GetU16_1C_8000F0E0;

static const u32 K_TObjPlayer_GetBySlot = PSO3_TObjPlayer_GetBySlot_800D7910;

static const u32 K_TObjPlayer_IsChallengeOrBattleRules = PSO3_TObjPlayer_IsChallengeOrBattleRules;

static const u32 K_TObjPlayer_IsFlag30_2000000 = PSO3_TObjPlayer_IsFlag30_2000000;

static const u32 K_TObjPlayer_IsState324Eq1 = PSO3_TObjPlayer_IsState324Eq1;

static const u32 K_TObjRain_DrawDrops = PSO3_TObjRain_DrawDrops;

static const u32 K_TObjRootBase_Ctor = PSO3_TObjRootBase_Ctor;

static const u32 K_TObjRootBase_Dtor = PSO3_TObjRootBase_Dtor;

static const u32 K_TObjWarpString_GetLocalizedEntry = PSO3_TObjWarpString_GetLocalizedEntry;

static const u32 K_TObj_HasFlag334_100 = PSO3_TObj_HasFlag334_100;

static const u32 K_TObj_TestFlags334 = PSO3_TObj_TestFlags334;

static const u32 K_TObject_IsAliveChain = PSO3_TObject_IsAliveChain_8013453C;

static const u32 K_TParticleCtrl_CopyRgba = PSO3_TParticleCtrl_CopyRgba_80035654;

static const u32 K_TRaderMapCore_BeginMapView = PSO3_TRaderMapCore_BeginMapView;

static const u32 K_TRaderMapCore_DrawBackdrop = PSO3_TRaderMapCore_DrawBackdrop;

static const u32 K_TRaderMapCore_DrawCompass = PSO3_TRaderMapCore_DrawCompass;

static const u32 K_TRaderMapCore_DrawMapIcons = PSO3_TRaderMapCore_DrawMapIcons;

static const u32 K_TRaderMapCore_DrawPlayerArrows = PSO3_TRaderMapCore_DrawPlayerArrows;

static const u32 K_TRaderMapCore_DrawRevealedAreas = PSO3_TRaderMapCore_DrawRevealedAreas;

static const u32 K_TRaderMapCore_IsHudHidden = PSO3_TRaderMapCore_IsHudHidden;

static const u32 K_TRaderMapCore_RestoreMainView = PSO3_TRaderMapCore_RestoreMainView;

static const u32 K_TRaderMapCore_SetMaterialRGBA = PSO3_TRaderMapCore_SetMaterialRGBA;

static const u32 K_TRaderMapCore_ShouldDraw = PSO3_TRaderMapCore_ShouldDraw;

static const u32 K_TRaderMapCore_ShouldDraw_Thunk = PSO3_TRaderMapCore_ShouldDraw_Thunk;

static const u32 K_TTileAnimator_ApplyTileShuffle = PSO3_TTileAnimator_ApplyTileShuffle;

static const u32 K_Task_UpdateWithLayerMask = PSO3_Task_UpdateWithLayerMask_80133E70;

static const u32 K_Text_GetString = PSO3_Text_GetString_8008DBDC;

static const u32 K_UiLayout_ClearFlag0 = PSO3_UiLayout_ClearFlag0;

static const u32 K_UiLayout_SetFlag0 = PSO3_UiLayout_SetFlag0;

static const u32 K_Ui_DrawRotatingSprite2D = PSO3_Ui_DrawRotatingSprite2D;

static const u32 K_Vec3_Copy = PSO3_Vec3_Copy_8000EF4C;

static const u32 K_Vec3_DistXZSq = PSO3_Vec3_DistXZSq_8009F360;

static const u32 K_Vec3_DistXZSq_b = PSO3_Vec3_DistXZSq_b;

static const u32 K_Window_CloseIfAlive_Thunk = PSO3_Window_CloseIfAlive_Thunk;

static const u32 K_sqrtf = PSO3_sqrtf_80015100;

/* Field-object (TObj*) layout shared by the render functions below.  Every object keeps its draw state in the
 * same base fields; the vtable pointer sits at +0x18 and the draw / visibility hooks are called through it. */
enum {
    FOBJ_VTABLE = 0x18,         /* u32: vtable pointer */
    FOBJ_TEXLIST = 0x24,        /* u32: texture list handed to Nj_SetTexList */
    FOBJ_MODEL = 0x34,          /* u32: the object tree / model drawn */
    FOBJ_POS = 0x38,            /* f32[3]: world position (translated to before drawing) */
    FOBJ_YAW = 0x60,            /* s32: rotation about Y (angle units: 0x10000 = full turn) */
    FOBJ_STATE_HALF = 0x326     /* s16: object state halfword */
};

/* vtable slots called by the render functions */
enum { VSLOT_VISIBLE = 0x28 };   /* (this; f1, f2 = distance-cull floats) -> non-zero when the object is to be drawn */


/* mine-display state (+0xA4): 0 = waiting for the owner to come near, 2 = following the owner's target */
enum { MINEDISP_STATE = 0xA4, MINEDISP_OWNER = 0x10, MINEDISP_SLOT = 0xA8, MINETRAP_SLOT = 0xAC };

/* vtables of the two display classes */
enum { VT_TOMINETRAPDISP = VTABLE_TOMineTrapDisp, VT_TOMINEDISP = VTABLE_TOMineDisp };

/* The chip objects draw `count` (+0x54) chips from the array at +0x70 (0x38 bytes each: position at
 * +0, rotation ints at +0x18..+0x20, alpha float at +0x30), model +0x64, uniform scale +0x60.
 * Flag +0x6C bit 4 = fade (per-chip constant-material colour from a 4-word table, alpha from +0x30
 * of the chip), bit 8 = environment-mapped. */
enum { CHIP_FLAGS = 0x6C, CHIP_COUNT = 0x54, CHIP_ARRAY = 0x70, CHIP_STRIDE = 0x38 };

/* the packet-handler table: 8-byte entries {u16 command, u16 scene mask, u32 handler}, ends at command 0;
 * the scene mask byte for the current scene is read from 0x80452008 + Scene_GetCurrentSub() */
enum { NET_CMD_TABLE = 0x8045202C, NET_SCENE_MASKS = G_NET_SCENE_MASKS };

/* ---- names for the raw offsets of the helpers and renders below ---- */
/* TObjFieldBase: the first word is the name word set by the constructors, +0x1C the u16 object id */
enum { OBJ_NAME_WORD = 0x00, OBJ_ID = 0x1C };
/* NJS_OBJECT node: position floats at +8, angles at +0x14 */
enum { NJ_OBJ_POS = 0x08, NJ_OBJ_POS_Y = 0x0C, NJ_OBJ_POS_Z = 0x10, NJ_OBJ_ANGLE = 0x14, NJ_OBJ_ANGLE_Y = 0x18, NJ_OBJ_ANGLE_Z = 0x1C };
/* the radar object: word ORed into the render flags */
enum { RADAR_RENDER_FLAGS = 0x194 };
/* chip entry (CHIP_STRIDE bytes): rotation ints and the alpha float */
enum { CHIPENT_ROT_X = 0x18, CHIPENT_ROT_Y = 0x1C, CHIPENT_ROT_Z = 0x20, CHIPENT_ALPHA = 0x30 };
enum { CHIP_SCALE = 0x60, CHIP_MODEL = 0x64, CHIP_TEXLIST = 0x68 };
enum { SCENE_STATIC_NODES = 0x20, SCENE_ANIM_NODES = 0x24, SCENE_STATIC_COUNT = 0x28, SCENE_ANIM_COUNT = 0x2C,
       SCENE_POS_OFFSET = 0x04, SCENE_ANGLE_OFFSET = 0x10, SCENE_ANGLE_OFFSET_Y = 0x14, SCENE_ANGLE_OFFSET_Z = 0x18 };
enum { BATTLEPLAYER_VTABLE = 0x08, BP_VSLOT_STATE = 0x14, BP_VSLOT_HAS_STATE = 0x4C, BP_VSLOT_BUTTON = 0x50 };
/* render-state words saved around the radar / chip passes, and the scene-node walker's globals */
#define SD_SAVED_CONST_ATTR_A  G_ITEM_SAVE_B
#define SD_SAVED_CONST_ATTR_B  G_ITEM_SAVE_C
#define SD_RADAR_MODE          SMALL_DATA(-0x543c)   /* s32 view mode: 0 corner, 1 full screen, 2 map only */
#define SD_SCENE_NODE_CB    G_SD_SCENE_NODE_CB   /* optional per-node end callback (called with the node's flag word) */
#define SD_SCENE_NODE_MODE  G_SD_SCENE_NODE_MODE   /* node filter mode: 1 only nodes with bit 0x100, 0 only without */
/* NPC / enemy base (shared names with zz_modkit_fieldnpc.c) */
enum { NPC_DRAW_MODE = 0x390, NPC_IN_SCENE_F = 0x394 /* also the env-map flag in Render */, NPC_VIS_ARG1 = 0x398, NPC_VIS_ARG2 = 0x39C };
/* flying objects (TObjFlyerBase, TODragonfly, TOFlyMeka): frame float, motion data, cull distance / radius */
enum { FLYER_FRAME = 0xB0, FLYER_MOTION = 0xBC, FLYER_CULL_DIST = 0xC0, FLYER_CULL_RADIUS = 0xC4,
       DFLY_BOB_OFFSET = 0xF0, FLYMEKA_PHASE = 0x100, FLYMEKA_ROLL = 0x104 };
/* mines: TOMine (colour at +0x360, yaw, second model + texture list), mine display colour floats */
enum { MINE_COLOR = 0x360, MINE_YAW = 0x370, MINE_EXTRA_MODEL = 0x374, MINE_EXTRA_TEXLIST = 0x378, MINEDISP_COLOR = 0x94 };
/* TObjFieldBase hit volumes: the volume table at +0xA4, VOLUME_SIZE bytes each */
enum { FIELDOBJ_VOLUMES = 0xA4, VOLUME_SIZE = 0x2C };
/* TObjContainerBase and the symbol-chat collider */
enum { CONT_VIS_ARG1 = 0x334, CONT_VIS_ARG2 = 0x338, CONT_MODE_SUB = 0x340, CONT_MODE_SUB_VTABLE = 0x354, CONT_ACTIVE = 0x364,
       CONT_VSLOT_DRAW = 0x144, MODESUB_VSLOT_BEGIN = 0x20, MODESUB_VSLOT_END = 0x24, SYMCHAT_SYMBOLS = 0x36C };
/* card-city door / warp objects: frame floats, and the models / motions tables (r13-0x5680, -0x5688) */
enum { CITYDOOR_FRAME = 0xB4, WARP_AUX = 0xB0 /* the motion frame int in Render */, AREAWARP_FRAME = 0xC4,
       MODELTAB_MODELS = 0x430, MODELTAB_MOTIONS = 0x434 };

/* ---- TObjMotion fields ---- */
enum {
    MOTION_TREE = 0x34,           /* the object tree the motion drives */
    MOTION_FLAGS = 0xB0,          /* MOTION_FLAG_* */
    MOTION_PLAYING_FLAGS = 0xB4,  /* copy of the flags of the entry being played (MOTION_ENTRY_NOW ...) */
    MOTION_PENDING = 0xB8,        /* s16: requested entry (started by AdvanceMotion) */
    MOTION_CURRENT = 0xBA,        /* s16: entry being played */
    MOTION_PREVIOUS = 0xBC,       /* s16: entry played before a blend */
    MOTION_FRAME = 0xC0,          /* f32 */
    MOTION_LENGTH = 0xC4,         /* f32: frames of the current data */
    MOTION_RATE = 0xC8,           /* f32: frames per update */
    MOTION_BLEND_RATE = 0xCC,     /* f32: rate of the new motion in a blend */
    MOTION_RATE_NEXT = 0xD0,      /* f32: rate taken once after MOTION_FLAG_RATE_ONCE */
    MOTION_BLEND_RATE_NEXT = 0xD4,/* f32: blend rate taken once after MOTION_FLAG_BLEND_RATE_ONCE */
    MOTION_ENTRIES = 0xD8,        /* table of 0x10-byte entries */
    MOTION_DATA_LIST = 0xDC,
    MOTION_MTX_BUF = 0xE0,        /* matrix buffer filled while drawing with the callback */
    MOTION_BLEND_OLD = 0xE4,      /* blend: old motion data (+0xE8 new, with frames at +0xEC / +0xF0) */
    MOTION_BLEND_NEW = 0xE8,
    MOTION_BLEND_OLD_FRAME = 0xEC,
    MOTION_BLEND_NEW_FRAME = 0xF0,
    MOTION_MODE = 0xF4,           /* s16: MOTION_MODE_* */
    MOTION_BLEND_MODE = 0xF6,     /* s16: mode to return to after a blend */
    MOTION_DATA = 0xF8            /* the current motion data */
};
enum { MOTION_MODE_LOOP = 1, MOTION_MODE_ONCE = 2, MOTION_MODE_HOLD = 3, MOTION_MODE_BLEND = 4, MOTION_MODE_REVERSE = 5 };
#define MOTION_FLAG_BLENDING          0x004u   /* a blend is playing */
#define MOTION_FLAG_FROZEN            0x040u   /* AdvanceMotion does nothing */
#define MOTION_FLAG_RESUME            0x080u   /* the next motion continues at the old frame */
#define MOTION_FLAG_RATE_ONCE         0x100u   /* take MOTION_RATE_NEXT once */
#define MOTION_FLAG_BLEND_RATE_ONCE   0x200u   /* take MOTION_BLEND_RATE_NEXT once */
#define MOTION_FLAG_NO_BLEND_DRAW     0x400u   /* DrawWithCallback skips the blended pair */
#define MOTION_FLAGS_PER_UPDATE       0x82Au   /* cleared on every AdvanceMotion */
/* entry flags: 0x80000000 start immediately, 0x40000000 the next entry starts immediately, 0x20000000 mark the data */
#define MOTION_ENTRY_NOW              0x80000000u
#define MOTION_ENTRY_NEXT_NOW         0x40000000u
#define MOTION_ENTRY_MARK_DATA        0x20000000u
/* entry record: s16 mode, s16 next entry, data index, f32 rate, flags */
enum { MOTION_ENTRY_MODE = 0x00, MOTION_ENTRY_NEXT = 0x02, MOTION_ENTRY_DATA_INDEX = 0x04, MOTION_ENTRY_RATE = 0x08, MOTION_ENTRY_FLAGS = 0x0C };
/* data list entries (8 bytes): +4 the motion data; a motion data starts with its length at +4 */
enum { MOTION_DATA_LIST_PTR = 0x04, MOTION_DATA_LENGTH = 0x04 };
/* motion data: u16 flags at +0xA */
enum { MOTIONDATA_FLAGS = 0x0A };
/* pool floats */
enum { POOL_MOTION_1_0 = 0x6E04, POOL_MOTION_0_0 = 0x6E08 };


/* ---- the quad-sprite classes: Base is the shared list owner; Col / Normal / Scl differ only in how the
 * sprites are projected and when they are drawn (see quad_sprite_render) ---- */
enum { QS_VT_COL = VTABLE_TQuadSpriteCol, QS_VT_NORMAL = VTABLE_TQuadSpriteNormal, QS_VT_SCL = VTABLE_TQuadSpriteScl,
       QS_VT_SCLCOL = VTABLE_TQuadSpriteSclCol, QS_VT_SCLCOLROT = VTABLE_TQuadSpriteSclColRot };

enum { QS_COL = 0, QS_NORMAL = 1, QS_SCL = 2 };

/* shared by the two scene model walkers: one node's start (fog / flag bits) and end */
enum { SCN_FOG = 1, SCN_FLAG2 = 2, SCN_SHADOW = 0x10 };

/* The common gate of the floating numbers: not in a battle stage, the object (this) has no flag
 * 0x2000000 at +0x30 and is not in state 1 (+0x324). */
static int drwa_number_allowed(CPUState* ctx, u32 self) {
    if (guest_call(ctx, K_Scene_IsInBattleStage, self) != 0) return 0;
    if (guest_call(ctx, K_TestFlagsAt30, self, 0x02000000u) != 0) return 0;
    if (guest_call(ctx, K_IsState324Eq1, self) != 0) return 0;
    return 1;
}

/* ---- float helpers: the recompiler's own semantics, on register values (doubles) ---- */
static f64 pl(CPUState* c, u32 off) { return (f64)g_f32(c, GUEST_R2 - off); }

       /* lfs fD, -off(r2) */
static f64 lfs(CPUState* c, u32 a) { return (f64)g_f32(c, a); }

static void stfs(CPUState* c, u32 a, f64 v) { union { f32 f; u32 u; } x; x.f = (f32)v; g_w32(c, a, x.u); }

static void setf(CPUState* c, u32 r, f64 v) { c->fpr[r] = v; c->ps1[r] = v; }

static f64 fmuls(f64 a, f64 b) { return (f64)(f32)(a * b); }

/* a virtual call `lwz r12,0x18(this); lwz r12,off(r12); mtctr; bctrl` on the object's vtable (+0x18) */
static u32 vcall18(CPUState* ctx, u32 obj, u32 off) {
    const u32 fn = g_u32(ctx, g_u32(ctx, obj + FOBJ_VTABLE) + off);
    ctx->gpr[12] = fn;
    return guest_call(ctx, fn, obj);
}

       /* a single result / argument */
static f64 fadds(f64 a, f64 b) { return (f64)(f32)(a + b); }

static f64 fsubs(f64 a, f64 b) { return (f64)(f32)(a - b); }

/* a signed int through the magic double 0x4330000080000000: words (0x43300000, v ^ 0x80000000) go to
 * `at`, the result is the int as a single */
static f64 bias_s(CPUState* c, u32 at, u32 v) {
    g_w32(c, at, 0x43300000u); g_w32(c, at + 4, v ^ 0x80000000u);
    return (f64)(f32)(f64)(s32)v;
}

/* fctiwz f, v then stfd f, at(r1): the 64-bit result goes to `at`; returns its low word */
static u32 ctiwz(CPUState* c, f64 v, u32 at) {
    u64 r = 0;
    if (!ppc_fctiw(c, v, true, &r)) port_branch("drwc: float conversion refused");
    g_w32(c, at, (u32)(r >> 32)); g_w32(c, at + 4, (u32)r);
    return (u32)r;
}

/* lfd: a double from guest memory (two big-endian words) */
static f64 lfd(CPUState* c, u32 a) {
    union { u64 u; f64 d; } x;
    x.u = ((u64)g_u32(c, a) << 32) | g_u32(c, a + 4);
    return x.d;
}

/* an int through the magic double whose constant sits in guest memory at `bias`: words (0x43300000,
 * v ^ 0x80000000) go to `at`; fsubs(lfd(at), lfd(bias)) */
static f64 bias_mem(CPUState* c, u32 at, u32 v, u32 bias) {
    g_w32(c, at, 0x43300000u); g_w32(c, at + 4, v ^ 0x80000000u);
    return fsubs(lfd(c, at), lfd(c, bias));
}

/* the function pointer at vtable offset `off` of the object (its vtable pointer sits at +0x18) */
static u32 vfn(CPUState* c, u32 obj, u32 off) { return g_u32(c, g_u32(c, obj + FOBJ_VTABLE) + off); }

/* K-END */

/* common shapes of the draw functions ---------------------------------------------------------- */

/* Nj_PushMatrix, translate to the object's position (+0x38), rotate about Y by the angle at +0x60 */
static void nj_push_place(CPUState* ctx, u32 obj) {
    guest_call(ctx, K_Nj_PushMatrix);
    guest_call(ctx, K_Nj_Translate, obj + FOBJ_POS);
    guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, obj + FOBJ_YAW));
}

/* "the object display" ctor shared by the mine / mine-trap spawners: (+0x50 and +0x38 vectors copied) */
static void copy_pose(CPUState* ctx, u32 dst, u32 src) {
    guest_call(ctx, K_Vec3_Copy, dst + 0x50, src + 0x50);
    guest_call(ctx, K_Vec3_Copy, dst + FOBJ_POS, src + FOBJ_POS);
}

/* shared tail of the mine render functions: the model drawn plain, then again with fog off and the
 * constant-material colour of `mat` (the object's +0x94 colour in the display, +0x360 in the mine) */
static void mine_draw_models(CPUState* ctx, u32 model_owner, u32 mat) {
    guest_call(ctx, K_TOMine_DrawMainModel, model_owner);
    guest_call(ctx, K_Fog_Disable);
    const u32 old = g_u32(ctx, G_NJ_RENDER_MODE);
    g_w32(ctx, G_GAME_SAVED_RENDER_MODE, old);
    g_w32(ctx, G_NJ_RENDER_MODE, old | 0x20);
    guest_call(ctx, K_Nj_SetConstantMaterial, mat);
    guest_call(ctx, K_TOMine_DrawExtraModel, model_owner);
    guest_call(ctx, K_Nj_SetConstantMaterial, G_GAME_FIGURE_BASE_MATERIAL);
    g_w32(ctx, G_NJ_RENDER_MODE, g_u32(ctx, G_GAME_SAVED_RENDER_MODE));
    guest_call(ctx, K_Fog_Enable);
}

/* one chip: [material colour] push, translate, rotate, scale, draw, pop [restore material] */
static void chip_draw_one(CPUState* ctx, u32 self, u32 chip, u32 draw_fn, u32 mat_frame, u32 table) {
    if (mat_frame != 0) {
        for (u32 k = 0; k < 4; k++) g_w32(ctx, mat_frame + 4 * k, g_u32(ctx, table + 4 * k));
        stfs(ctx, mat_frame, lfs(ctx, chip + CHIPENT_ALPHA));
        guest_call(ctx, K_Nj_SetConstantMaterial, mat_frame);
    }
    guest_call(ctx, K_Nj_PushMatrix);
    guest_call(ctx, K_Nj_Translate, chip);
    guest_call(ctx, K_Sub_80387168, 0, g_u32(ctx, chip + CHIPENT_ROT_X), g_u32(ctx, chip + CHIPENT_ROT_Y), g_u32(ctx, chip + CHIPENT_ROT_Z));
    const f64 s = lfs(ctx, self + CHIP_SCALE);
    setf(ctx, 1, s); setf(ctx, 2, s); setf(ctx, 3, s);
    guest_call(ctx, K_Nj_Scale, 0);
    guest_call(ctx, draw_fn, g_u32(ctx, self + CHIP_MODEL));
    guest_call(ctx, K_Nj_PopMatrix);
    if (mat_frame != 0) guest_call(ctx, K_Nj_SetConstantMaterial, G_GAME_FIGURE_BASE_MATERIAL);
}

/* the closed-container draws: the object's state halfword (+0x326, signed) must be 0 and the gate
 * pointer non-zero; then texture list, place, [scale], draw the object tree */
static bool container_closed_ok(CPUState* ctx, u32 self, u32 gate_sd) {
    if (g_u32(ctx, gate_sd) == 0) return false;
    return g_s16(ctx, self + FOBJ_STATE_HALF) == 0;
}

/* the container variants that draw the object tree at +0x34 with a uniform scale (pool -0x6B74) */
static void container_scaled_draw(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (!container_closed_ok(ctx, self, G_CONTAINER_MODEL)) return;
    guest_call(ctx, K_Nj_SetTexList, g_u32(ctx, G_CONTAINER_TEXLIST));
    nj_push_place(ctx, self);
    const f64 s = pl(ctx, 0x6b74);
    setf(ctx, 1, s); setf(ctx, 2, s); setf(ctx, 3, s);
    guest_call(ctx, K_Nj_Scale, 0);
    guest_call(ctx, K_NjObjectTree_DrawRecursive, g_u32(ctx, self + FOBJ_MODEL));
    guest_call(ctx, K_Nj_PopMatrix);
}

/* ---- the radar (minimap) ---- */

/* the render-state bracket every radar layer uses: save r13-0x3194 (to -0x58A8), the colour pair is
 * copied (CopyRgba 0x804A0660 <- 0x8053D370), -0x319C / -0x31A0 saved, flags |= radar word +0x194 and
 * SetConstantAttr(0xFFFF00FF, attr) */
static void radar_begin(CPUState* ctx, u32 self, u32 attr) {
    g_w32(ctx, G_GAME_SAVED_RENDER_MODE, g_u32(ctx, G_NJ_RENDER_MODE));
    guest_call(ctx, K_TParticleCtrl_CopyRgba, G_GAME_RSTATE_BASE, G_NJ_ENV_VALUE);
    const u32 b = g_u32(ctx, G_NJ_CONST_ATTR_A), c = g_u32(ctx, G_NJ_CONST_ATTR_B);
    g_w32(ctx, SD_SAVED_CONST_ATTR_A, b);
    const u32 a = g_u32(ctx, G_NJ_RENDER_MODE);
    g_w32(ctx, SD_SAVED_CONST_ATTR_B, c);
    g_w32(ctx, G_NJ_RENDER_MODE, a | g_u32(ctx, self + RADAR_RENDER_FLAGS));
    guest_call(ctx, K_Nj_SetConstantAttr, 0xFFFF00FFu, attr);
}

/* restores what radar_begin saved */
static void radar_end(CPUState* ctx) {
    g_w32(ctx, G_NJ_CONST_ATTR_A, g_u32(ctx, SD_SAVED_CONST_ATTR_A));
    g_w32(ctx, G_NJ_CONST_ATTR_B, g_u32(ctx, SD_SAVED_CONST_ATTR_B));
    guest_call(ctx, K_TParticleCtrl_CopyRgba, G_NJ_ENV_VALUE, G_GAME_RSTATE_BASE);
    g_w32(ctx, G_NJ_RENDER_MODE, g_u32(ctx, G_GAME_SAVED_RENDER_MODE));
}

/* the radar layers shared by the three view modes: BeginMapView, revealed areas, icons, arrows,
 * RestoreMainView (each mode adds backdrop / compass / screen shifts around them) */
static void radar_map_layers(CPUState* ctx, u32 self) {
    guest_call(ctx, K_TRaderMapCore_BeginMapView, self, g_u32(ctx, SD_RADAR_MODE));
    guest_call(ctx, K_TRaderMapCore_DrawRevealedAreas, self, g_u32(ctx, SD_RADAR_MODE));
    guest_call(ctx, K_TRaderMapCore_DrawMapIcons, self);
    guest_call(ctx, K_TRaderMapCore_DrawPlayerArrows, self);
    guest_call(ctx, K_TRaderMapCore_RestoreMainView, self, g_u32(ctx, SD_RADAR_MODE));
}

/* `sp`-relative: float vector (a node's object + 8) plus the scene offset +4 (Vec3_Add) at `v`, and the
 * three words (object +0x14.. + scene +0x10..) at `w`; used for the shadow spot and the callback */
static void scene_object_pose(CPUState* ctx, u32 obj, u32 scene, u32 v, u32 w) {
    stfs(ctx, v, lfs(ctx, obj + NJ_OBJ_POS));
    stfs(ctx, v + 4, lfs(ctx, obj + NJ_OBJ_POS_Y));
    stfs(ctx, v + 8, lfs(ctx, obj + NJ_OBJ_POS_Z));
    guest_call(ctx, K_Nj_Vec3_Add, v, scene + SCENE_POS_OFFSET);
    g_w32(ctx, w, g_u32(ctx, obj + NJ_OBJ_ANGLE) + g_u32(ctx, scene + SCENE_ANGLE_OFFSET));
    g_w32(ctx, w + 4, g_u32(ctx, obj + NJ_OBJ_ANGLE_Y) + g_u32(ctx, scene + SCENE_ANGLE_OFFSET_Y));
    g_w32(ctx, w + 8, g_u32(ctx, obj + NJ_OBJ_ANGLE_Z) + g_u32(ctx, scene + SCENE_ANGLE_OFFSET_Z));
}

/* the end of a node: shadow off, flag 1 cleared from the render flags, fog on, and the per-node callback
 * (r13-0x5370) with the node's flag word */
static void scene_node_end(CPUState* ctx, u32 flagaddr) {
    if (g_u32(ctx, flagaddr) & SCN_SHADOW) guest_call(ctx, K_Shadow_Disable);
    if (g_u32(ctx, flagaddr) & SCN_FLAG2) g_w32(ctx, G_NJ_RENDER_MODE, g_u32(ctx, G_NJ_RENDER_MODE) & 0xFFFFFFFEu);
    if (g_u32(ctx, flagaddr) & SCN_FOG) guest_call(ctx, K_Fog_Enable);
    const u32 cb = g_u32(ctx, SD_SCENE_NODE_CB);
    if (cb != 0) guest_call(ctx, cb, g_u32(ctx, flagaddr));
}

/* does the node pass the pre-checks (flag-only filter, mode / bit 0x100 filter)? `fl` = address of its
 * flag word */
static bool scene_node_passes(CPUState* ctx, u32 flagaddr, s32 only_flagged) {
    if (only_flagged != 0 && (g_u32(ctx, flagaddr) & 0x10000) == 0) return false;
    return true;
}

static bool scene_node_mode_ok(CPUState* ctx, u32 flagaddr) {
    const s32 mode = g_s32(ctx, SD_SCENE_NODE_MODE);
    if (mode == 1 && (g_u32(ctx, flagaddr) & 0x100) == 0) return false;
    if (mode == 0 && (g_u32(ctx, flagaddr) & 0x100) != 0) return false;
    return true;
}

static u32 rd(CPUState* ctx, u32 a) { return mem_read32(ctx, a); }

static void lfs1(CPUState* ctx, u32 a) { const f64 v = (f64)g_f32(ctx, a); ctx->fpr[1] = v; ctx->ps1[1] = v; }

/* open a 0x10 frame saving r31 at +0xC; r31 = v while the callees run */
static u32 frame31(CPUState* ctx, u32 v) {
    const u32 f = port_frame_enter(ctx, 0x10);
    mem_write32(ctx, f + 0xC, ctx->gpr[31]);
    const u32 s31 = ctx->gpr[31];
    ctx->gpr[31] = v;
    return s31;
}

static void leave31(CPUState* ctx, u32 s31) { ctx->gpr[31] = s31; port_frame_leave(ctx, 0x10); }

/* the object's motion drawn with the env-map node callback: flag 4 = the blended pair
 * (Nj_DrawMotionBlendEnvMap(tree, obj + 0xE4, frame)), else Nj_DrawMotionEnvMap(tree, motion, frame)
 * between Nj_SetMotionCallback(cb) and (0) */
static void draw_motion_envmap(CPUState* ctx, u32 obj, u32 cb, bool blend_has_cb) {
    if ((rd(ctx, obj + MOTION_FLAGS) & MOTION_FLAG_BLENDING) && blend_has_cb) {
        lfs1(ctx, obj + MOTION_FRAME);
        guest_call(ctx, NJ_FN_DRAW_MOTION_BLEND_ENVMAP, rd(ctx, obj + MOTION_TREE), obj + MOTION_BLEND_OLD);
        return;
    }
    guest_call(ctx, PSO3_Nj_SetMotionCallback, cb);
    lfs1(ctx, obj + MOTION_FRAME);
    guest_call(ctx, PSO3_Nj_DrawMotionEnvMap, rd(ctx, obj + MOTION_TREE), rd(ctx, obj + MOTION_DATA));
    guest_call(ctx, PSO3_Nj_SetMotionCallback, 0);
}

static void set_both(CPUState* ctx, u32 r, f64 v) { ctx->fpr[r] = v; ctx->ps1[r] = v; }

static void st_f32(CPUState* ctx, u32 a, f32 v) { union { f32 f; u32 u; } x = { v }; mem_write32(ctx, a, x.u); }

/* stmw rN..r31 at `at` - the saves, and the values the callees see set by the caller */
static void stmw(CPUState* ctx, u32 at, u32 lo, u32* s) { for (u32 r = lo; r <= 31; r++) { mem_write32(ctx, at + (r - lo) * 4, ctx->gpr[r]); s[r - lo] = ctx->gpr[r]; } }

static void lmw(CPUState* ctx, u32 lo, const u32* s) { for (u32 r = lo; r <= 31; r++) ctx->gpr[r] = s[r - lo]; }

/* the fsubs / fmuls / fadds of the recompiler: the double result rounded to single */
static f32 fs(f64 a, f64 b) { return (f32)(a - b); }

static f32 fa(f64 a, f64 b) { return (f32)(a + b); }

/* ---- the equipped item's model draw, the 2D animation timeline ---- */

static f32 fd(f64 a, f64 b) { return (f32)(a / b); }

/* ---- the animation-element tracks and transform, element lookups, the colour lerp ---- */

/* fmadds through the recompiler's own fused multiply-add (single rounding, as the original) */
static f64 fmadds_x(CPUState* ctx, f64 a, f64 c, f64 b) {
    f64 r = 0;
    if (!ppc_fma(ctx, a, c, b, true, false, false, &r)) r = (f64)(f32)(a * c + b);
    return r;
}

/* ---- the projected-shadow setup ---- */

static f64 lfd_at(CPUState* ctx, u32 a) {
    union { u64 u; f64 d; } m = { ((u64)rd(ctx, a) << 32) | rd(ctx, a + 4) };
    return m.d;
}

/* motion entry i of the table (+0xD8, 0x10 bytes each: s16 +0 mode, s16 +2 next, +4 data index, f32 +8
 * rate, +0xC flags) */
static u32 motion_entry(CPUState* ctx, u32 m, u32 i) { return rd(ctx, m + MOTION_ENTRIES) + ((i << 4) & ~0xFu); }

/* entry i's motion data: the data list (+0xDC, 8 bytes each) at the entry's index, +4 */
static u32 motion_data(CPUState* ctx, u32 m, u32 i) {
    return rd(ctx, rd(ctx, m + MOTION_DATA_LIST) + ((rd(ctx, motion_entry(ctx, m, i) + MOTION_ENTRY_DATA_INDEX) << 3) & ~7u) + MOTION_DATA_LIST_PTR);
}

/* the current motion's length (+0xF8 -> +4, unsigned) as a float into +0xC4 */
static void motion_length(CPUState* ctx, u32 m, u32 f) {
    mem_write32(ctx, f + 8, 0x43300000u);
    mem_write32(ctx, f + 0xC, rd(ctx, rd(ctx, m + MOTION_DATA) + MOTION_DATA_LENGTH));
    ctx->fpr[1] = lfd_at(ctx, GAME_MAGIC_U32_H);
    ctx->fpr[0] = lfd_at(ctx, f + 8);
    R_FSUBS(0, 0, 1); R_STFS(0, m + MOTION_LENGTH);
}

/* ---- the battle HUD icon list ---- */

/* an icon kind shown (TIconList_AddIcon) or hidden (TIconList_ReleaseIconSlot) to match the global
 * flag getter `get` (called after the slot lookup) */
static void icon_show(CPUState* ctx, u32 il, u32 kind, u32 get) {
    const s32 slot = (s32)guest_call(ctx, PSO3_TIconList_FindIconSlot, il, kind);
    ctx->gpr[25] = (u32)slot;
    const int on = guest_call(ctx, get) != 0;
    if (on) { if (slot < 0) guest_call(ctx, PSO3_TIconList_AddIcon, il, kind); }
    else if (slot >= 0) guest_call(ctx, PSO3_TIconList_ReleaseIconSlot, il, (u32)slot);
}

/* a view button (virtual +0x50 of the player, `bit`) toggles whether the player sees player `who`
 * (BattlePlayer_SetVisibility to "not seen now"), with the 0x5144F sound; with no layout count (`n` < 0)
 * the ruler mask first drops to 0 */
static void icon_view_toggle(CPUState* ctx, u32 pl, u32 bit, s32 n, u32 who) {
    ctx->gpr[12] = rd(ctx, rd(ctx, pl + BATTLEPLAYER_VTABLE) + BP_VSLOT_BUTTON);
    if (guest_call(ctx, ctx->gpr[12], pl, bit) == 0) return;
    if (n < 0) guest_call(ctx, PSO3_TCardRuler_SetVisibilityMask, pl, 0);
    const u32 seen = guest_call(ctx, PSO3_BattlePlayer_CanSeePlayer, pl, who);
    guest_call(ctx, PSO3_BattlePlayer_SetVisibility, pl, who, seen == 0 ? 1 : 0);
    guest_call(ctx, PSO3_SE_Play, 0x5144F, 0, 0, 0);
}

/* PSO3_TNpcGroupA_ShowDamageNumber(this, owner, value, shown) (original: 0x80015174, 38 ins): for a
 * non-null owner object outside battle, creates the small damage label task (colour 0xFFFF00FF,
 * lifetime 0x14, text from the pool, (s16)shown, with the object's u16 at +0x1c). */
void port_TNpcGroupA_ShowDamageNumber(CPUState* ctx) {
    const u32 self = ctx->gpr[3], owner = ctx->gpr[4], val = ctx->gpr[5], shown = ctx->gpr[6];
    if (!drwa_number_allowed(ctx, self)) return;
    if (owner == 0) return;
    {
        const u32 tag = guest_call(ctx, K_GetU16_1C, self);
        guest_call(ctx, K_FontSmall_NewLabelInt, owner, 0xFFFF00FFu, 0x14, val, G_STR_EXP,
                   (u32)(s32)(s16)shown, tag);
    }
}

/* PSO3_TNpcGroupA_ShowHealNumber(this, owner, value, shown) (original: 0x800152AC, 35 ins): same
 * gate as ShowDamageNumber; creates the heal number (colour 0xFF00B2FF, lifetime 0x14). */
void port_TNpcGroupA_ShowHealNumber(CPUState* ctx) {
    const u32 self = ctx->gpr[3], owner = ctx->gpr[4], val = ctx->gpr[5], shown = ctx->gpr[6];
    if (!drwa_number_allowed(ctx, self)) return;
    if (owner == 0) return;
    guest_call(ctx, K_FontSmall_CreateWithNumber, owner, 0xFF00B2FFu, 0x14, val, G_U32_54500000,
               (u32)(s32)(s16)shown);
}

/* PSO3_TNpcGroupA_ShowTPNumber(this, owner, value, shown) (original: 0x80015338, 35 ins): as the heal
 * number with colour 0xFF00FF00 and the pool string at -0x7f4c. */
void port_TNpcGroupA_ShowTPNumber(CPUState* ctx) {
    const u32 self = ctx->gpr[3], owner = ctx->gpr[4], val = ctx->gpr[5], shown = ctx->gpr[6];
    if (!drwa_number_allowed(ctx, self)) return;
    if (owner == 0) return;
    guest_call(ctx, K_FontSmall_CreateWithNumber, owner, 0xFF00FF00u, 0x14, val, G_U32_48500000,
               (u32)(s32)(s16)shown);
}

/* PSO3_TNpcGroupA_ShowMissLabel(this, owner) (original: 0x80015460, 37 ins): same gate and the
 * Global_Get55c4 / +0x1c rule; creates the text label (colour 0xFFFF0000, lifetime 0x14, text at
 * 0x803E6570). */
void port_TNpcGroupA_ShowMissLabel(CPUState* ctx) {
    const u32 self = ctx->gpr[3], owner = ctx->gpr[4];
    if (!drwa_number_allowed(ctx, self)) return;
    if (owner == 0) return;
    if (guest_call(ctx, K_Global_Get55c4) != 0 && g_u16(ctx, self + OBJ_ID) < 0x1000) return;
    guest_call(ctx, K_FontSmall_CreateText, owner, 0xFFFF0000u, 0x14, G_STR_MISS);
}

/* PSO3_TNpcGroupA_ShowMissLabel_Thunk(this, index) (original: 0x800154F4, 12 ins): ShowMissLabel for
 * the entry `index` (0x2c bytes each, starting at +0x1c) of the table pointer at this+0xa4. */
void port_TNpcGroupA_ShowMissLabel_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3], index = ctx->gpr[4];
    const u32 entry = g_u32(ctx, self + FIELDOBJ_VOLUMES) + (index * VOLUME_SIZE + 0x1cu);
    guest_call(ctx, PSO3_TNpcGroupA_ShowMissLabel, self, entry);
}

  /* (this, 0, 0) */

/* PSO3_TObjNpcBase_Render(this) (original: 0x800A6960, 55 ins): when the virtual +0x28 (visible; f1 /
 * f2 = floats +0x398 / +0x39C) says yes and the draw mode (+0x390) is 1: object lighting, colour
 * flag 1, texture list +0x24, base matrix, translate +0x38, yaw +0x60, alt-interp on, then the env-map
 * model (+0x34, when +0x394 != 0) or the skinned motion draw, interp off, pop, flag 1 cleared,
 * scene light and the border quads.  Draws. */
void port_TObjNpcBase_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    setf(ctx, 1, lfs(ctx, self + NPC_VIS_ARG1));
    setf(ctx, 2, lfs(ctx, self + NPC_VIS_ARG2));
    if (vcall18(ctx, self, VSLOT_VISIBLE) == 0) return;
    if ((s32)g_u32(ctx, self + NPC_DRAW_MODE) != 1) return;
    guest_call(ctx, K_TObjEnemyBase_ApplyObjectLighting, self);
    g_w32(ctx, ITEM_COLOR_FLAGS, g_u32(ctx, ITEM_COLOR_FLAGS) | 1);
    guest_call(ctx, K_Nj_SetTexList, g_u32(ctx, self + FOBJ_TEXLIST));
    guest_call(ctx, K_Nj_PushMatrixFrom, 0);
    guest_call(ctx, K_Nj_TranslateV, 0, self + FOBJ_POS);
    guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, self + FOBJ_YAW));
    guest_call(ctx, K_Nj_MotionRotAltInterpOn);
    if ((s32)g_u32(ctx, self + NPC_IN_SCENE_F) != 0)
        guest_call(ctx, K_Nj_DrawObjectEnvMap, g_u32(ctx, self + FOBJ_MODEL));
    else
        guest_call(ctx, K_TObjMotion_DrawSkinned, self);
    guest_call(ctx, K_Nj_MotionRotAltInterpOff);
    guest_call(ctx, K_Nj_PopMatrix);
    g_w32(ctx, ITEM_COLOR_FLAGS, g_u32(ctx, ITEM_COLOR_FLAGS) & ~1u);
    guest_call(ctx, K_Light_ApplySceneLight);
    guest_call(ctx, K_Screen_DrawTransformedBorderQuads, self, 0, 0);
}

/* PSO3_TObjFogCollision_Render(this) (original: 0x800AFD4C, 27 ins): when ReturnZeroB(this) is non-zero
 * calls virtual +0x38; then when ReturnZeroA(this) is non-zero virtual +0x3C. */
void port_TObjFogCollision_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (guest_call(ctx, K_TObjFogCollision_ReturnZeroB, self) != 0) vcall18(ctx, self, 0x38);
    if (guest_call(ctx, K_TObjFogCollision_ReturnZeroA, self) != 0) vcall18(ctx, self, 0x3c);
}

   /* (obj, f1) */

/* PSO3_TObjFlyerBase_Render(this) (original: 0x800B2EEC, 54 ins): virtual +0x2C(this; f1 = const *
 * float +0xC0, f2 = +0xC0, f3 = +0xC4) returns a draw mode (0 = none); then Nj_CalcPoint_Thunk(this,
 * f1 const) must be non-zero.  Matrix, translate +0x38, yaw +0x60, texture list +0x24, then the
 * motion env-map draw (+0x34, motion +0xBC, f1 = +0xB0) or, without a motion, the env-mapped object.
 * Draws. */
void port_TObjFlyerBase_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const f64 k = pl(ctx, 0x6ca8);
    const f64 f2 = lfs(ctx, self + FLYER_CULL_DIST);
    setf(ctx, 1, fmuls(k, f2));
    setf(ctx, 2, f2);
    setf(ctx, 3, lfs(ctx, self + FLYER_CULL_RADIUS));
    if (vcall18(ctx, self, 0x2c) == 0) return;
    setf(ctx, 1, pl(ctx, 0x6ca4));
    if (guest_call(ctx, K_Nj_CalcPoint_Thunk, self) == 0) return;
    guest_call(ctx, K_Nj_PushMatrix);
    guest_call(ctx, K_Nj_Translate, self + FOBJ_POS);
    guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, self + FOBJ_YAW));
    guest_call(ctx, K_Nj_SetTexList, g_u32(ctx, self + FOBJ_TEXLIST));
    const u32 motion = g_u32(ctx, self + FLYER_MOTION);
    if (motion != 0) {
        setf(ctx, 1, lfs(ctx, self + FLYER_FRAME));
        guest_call(ctx, K_Nj_DrawMotionEnvMap, g_u32(ctx, self + FOBJ_MODEL), motion);
    } else {
        guest_call(ctx, K_Nj_DrawObjectEnvMap, g_u32(ctx, self + FOBJ_MODEL));
    }
    guest_call(ctx, K_Nj_PopMatrix);
}

/* PSO3_TOChatSensor_Render(this) (original: 0x800B3750, 24 ins): when the global 5CF4 test returns 1:
 * builds four floats in the frame (two constants twice), sqrtf(float +0x9C) and calls the
 * no-op stub (this+0x38, frame+8). */
void port_TOChatSensor_Render(CPUState* ctx) {
    enum { FRAME = 0x20, V = 8 };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    if (guest_call(ctx, PSO3_Global5CF4_ActiveAndModeNot2or4) == 1) {
        const f64 a = pl(ctx, 0x6c90), b = pl(ctx, 0x6c8c);
        stfs(ctx, sp + V, a); stfs(ctx, sp + V + 4, a);
        stfs(ctx, sp + V + 8, b); stfs(ctx, sp + V + 12, b);
        setf(ctx, 1, lfs(ctx, self + 0x9c));
        guest_call(ctx, PSO3_sqrtf_80015100);
        guest_call(ctx, PSO3_Stub_Nop_EH, self + FOBJ_POS, sp + V);
    }
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TODragonfly_Render(this) (original: 0x800B40A0, 36 ins): when virtual +0x28 (f1 / f2 = floats
 * +0xC0 / +0xC4) says yes: matrix, TranslateM(0, c, float +0xF0, c), translate +0x38, yaw +0x60,
 * texture list +0x24 and Nj_DrawMotion(+0x34, +0xBC, f1 = +0xB0).  Draws. */
void port_TODragonfly_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    setf(ctx, 1, lfs(ctx, self + FLYER_CULL_DIST));
    setf(ctx, 2, lfs(ctx, self + FLYER_CULL_RADIUS));
    if (vcall18(ctx, self, VSLOT_VISIBLE) == 0) return;
    guest_call(ctx, K_Nj_PushMatrix);
    const f64 c = pl(ctx, 0x6c68);
    setf(ctx, 1, c); setf(ctx, 2, lfs(ctx, self + DFLY_BOB_OFFSET)); setf(ctx, 3, c);
    guest_call(ctx, K_Nj_TranslateM, 0);
    guest_call(ctx, K_Nj_Translate, self + FOBJ_POS);
    guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, self + FOBJ_YAW));
    guest_call(ctx, K_Nj_SetTexList, g_u32(ctx, self + FOBJ_TEXLIST));
    setf(ctx, 1, lfs(ctx, self + FLYER_FRAME));
    guest_call(ctx, K_Nj_DrawMotion, g_u32(ctx, self + FOBJ_MODEL), g_u32(ctx, self + FLYER_MOTION));
    guest_call(ctx, K_Nj_PopMatrix);
}

/* PSO3_TODragonflyMachine01_Render(this) (original: 0x800B465C, 57 ins): as Dragonfly but the yaw is
 * +0x60 - (+0x104) while the halfword +0x100 is 3 or 4; the words r13-0x56B0 = 0 and r13-0x56AC =
 * +0x104 are set and the motion callback LISADDI(-0x7ff5,0x461c) is active around the motion draw.
 * Draws. */
void port_TODragonflyMachine01_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    setf(ctx, 1, lfs(ctx, self + FLYER_CULL_DIST));
    setf(ctx, 2, lfs(ctx, self + FLYER_CULL_RADIUS));
    if (vcall18(ctx, self, VSLOT_VISIBLE) == 0) return;
    guest_call(ctx, K_Nj_PushMatrix);
    const f64 c = pl(ctx, 0x6c3c);
    setf(ctx, 1, c); setf(ctx, 2, lfs(ctx, self + DFLY_BOB_OFFSET)); setf(ctx, 3, c);
    guest_call(ctx, K_Nj_TranslateM, 0);
    guest_call(ctx, K_Nj_Translate, self + FOBJ_POS);
    const s32 h = g_s16(ctx, self + FLYMEKA_PHASE);
    if (h < 5 && h >= 3)
        guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, self + FOBJ_YAW) - g_u32(ctx, self + FLYMEKA_ROLL));
    else
        guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, self + FOBJ_YAW));
    guest_call(ctx, K_Nj_SetTexList, g_u32(ctx, self + FOBJ_TEXLIST));
    g_w32(ctx, G_NJ_ROTY_CALL_COUNTER, 0);
    g_w32(ctx, G_NJ_ROTY_ANGLE, g_u32(ctx, self + FLYMEKA_ROLL));
    guest_call(ctx, K_Nj_SetMotionCallback, LISADDI(-0x7ff5, 0x461c));
    setf(ctx, 1, lfs(ctx, self + FLYER_FRAME));
    guest_call(ctx, K_Nj_DrawMotion, g_u32(ctx, self + FOBJ_MODEL), g_u32(ctx, self + FLYER_MOTION));
    guest_call(ctx, K_Nj_SetMotionCallback, 0);
    guest_call(ctx, K_Nj_PopMatrix);
}

/* PSO3_TOMineTrapDisp_Update(this) (original: 0x800B4C00, 82 ins): state 0 scans the four player
 * slots; when a slot's player is alive in state 1, is in range (or the same scene object) and is the
 * display's target slot (+0xA8) the state becomes 2.  State 2 keeps the display at the owner's anchor
 * position (+0x38 = owner's +0x334 vector after a lock-on lookup). */
void port_TOMineTrapDisp_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 state = g_u32(ctx, self + MINEDISP_STATE);
    const u32 owner = g_u32(ctx, self + MINEDISP_OWNER);
    if (state == 2) {
        guest_call(ctx, K_LockOn_FindTargetForPlayer_Thunk, owner, g_u16(ctx, self + MINEDISP_SLOT));
        const u32 at = guest_call(ctx, K_Object_GetAt334, owner);
        guest_call(ctx, K_Vec3_Copy, self + FOBJ_POS, at);
        return;
    }
    if (state != 0) return;
    u32 found = 0;
    if (guest_call(ctx, K_TOMineTrapDisp_GetGlobal7BC4) == 1) {
        for (u32 slot = 0; slot < 4; slot++) {
            const u32 p = guest_call(ctx, K_TObjPlayer_GetBySlot, slot);
            if (p == 0) continue;
            if (guest_call(ctx, K_TObjPlayer_IsState324Eq1, p) == 0) continue;
            bool near_check = true;
            if (guest_call(ctx, K_TOMineTrapDisp_TestFlag10000, p) == 0) {
                if (guest_call(ctx, K_TObjPlayer_IsChallengeOrBattleRules) == 0) continue;
                const u32 h = guest_call(ctx, K_TObjFieldBase_GetU16_1C, p);
                if (g_u16(ctx, self + MINETRAP_SLOT) != (h & 0xFFFF)) near_check = false;
            }
            if (!near_check) continue;
            guest_call(ctx, K_Vec3_DistXZSq, self + FOBJ_POS, p + FOBJ_POS);
            if (!(ctx->fpr[1] <= pl(ctx, 0x6c20))) {            /* too far: only the same scene object counts */
                const s32 a = (s16)guest_call(ctx, K_Obj_GetIdForScene, self);
                const s32 b = (s16)guest_call(ctx, K_Obj_GetIdForScene, p);
                if (b != a) continue;
            }
            const u32 h = guest_call(ctx, K_TObjFieldBase_GetU16_1C, p);
            if (g_u16(ctx, self + MINEDISP_SLOT) == (h & 0xFFFF)) found = 1;
        }
    }
    if (found) g_w32(ctx, self + MINEDISP_STATE, 2);
}

/* PSO3_TOMineTrapDisp_TestFlag10000(obj) (original: 0x800B4D48, 9 ins): TObj_TestFlags334(obj, 0x10000). */
void port_TOMineTrapDisp_TestFlag10000(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_TObj_TestFlags334, ctx->gpr[3], 0x10000);
}

/* PSO3_TOMineTrapDisp_Dtor(this, flags) (original: 0x800B4D74, 22 ins): for a non-null object sets the
 * vtable back to the trap display's, runs TOMineDisp_Dtor(this, 0) and frees the memory when
 * (s16)flags > 0.  Returns `this`. */
void port_TOMineTrapDisp_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    if (self != 0) {
        g_w32(ctx, self + FOBJ_VTABLE, VT_TOMINETRAPDISP);
        guest_call(ctx, K_TOMineDisp_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, K_Heap_Free, self);
    }
    ctx->gpr[3] = self;
}

/* PSO3_TOMineTrapDisp_Ctor(this, trap, slot, owner) (original: 0x800B4DCC, 19 ins): TOMineDisp_Ctor,
 * then the trap display's vtable, +0 = r13-0x7BB4 and the trap's owner slot halfword at +0xAC.
 * Returns `this`. */
void port_TOMineTrapDisp_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], owner = ctx->gpr[6];
    guest_call(ctx, K_TOMineDisp_Ctor, self);
    g_w32(ctx, self + FOBJ_VTABLE, VT_TOMINETRAPDISP);
    g_w32(ctx, self + OBJ_NAME_WORD, g_u32(ctx, G_PTR_CLASSNAME_TOMINETRAPDISP));
    g_w16(ctx, self + MINETRAP_SLOT, owner);
    ctx->gpr[3] = self;
}

/* PSO3_TOMineDisp_Render(this) (original: 0x800B4E18, 53 ins): draws the display's mine model (owner
 * object at +0x10) when this machine's player slot matches the display's slot (+0xA8), the state is 2
 * and the visibility virtual (vtable +0x28, f1/f2 = two pool floats) says yes. */
void port_TOMineDisp_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 slot = guest_call(ctx, K_Lobby_GetNthPlayerSlot, guest_call(ctx, K_Global_GetSignedHalf5da0));
    if ((slot & 0xFFFF) != g_u16(ctx, self + MINEDISP_SLOT)) return;
    if (g_u32(ctx, self + MINEDISP_STATE) != 2) return;
    setf(ctx, 1, pl(ctx, 0x6c1c));
    setf(ctx, 2, pl(ctx, 0x6c18));
    if (guest_call(ctx, vfn(ctx, self, VSLOT_VISIBLE), self) == 0) return;
    guest_call(ctx, K_Nj_PushMatrix);
    const u32 owner = g_u32(ctx, self + MINEDISP_OWNER);
    guest_call(ctx, K_Nj_Translate, self + FOBJ_POS);
    guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, self + FOBJ_YAW));
    mine_draw_models(ctx, owner, self + MINEDISP_COLOR);
    guest_call(ctx, K_Nj_PopMatrix);
}

/* PSO3_TOMineDisp_Update(this) (original: 0x800B4EEC, 56 ins): like the trap display's update, but
 * state 0 only looks at the display's own slot (+0xA8): when that player is alive in state 1, has flag
 * 0x10000 and is near (or the same scene object) the state becomes 2.  State 2 as in the trap display. */
void port_TOMineDisp_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 state = g_u32(ctx, self + MINEDISP_STATE);
    const u32 owner = g_u32(ctx, self + MINEDISP_OWNER);
    if (state == 2) {
        guest_call(ctx, K_LockOn_FindTargetForPlayer_Thunk, owner, g_u16(ctx, self + MINEDISP_SLOT));
        const u32 at = guest_call(ctx, K_Object_GetAt334, owner);
        guest_call(ctx, K_Vec3_Copy, self + FOBJ_POS, at);
        return;
    }
    if (state != 0) return;
    const u32 p = guest_call(ctx, K_TObjPlayer_GetBySlot, g_u16(ctx, self + MINEDISP_SLOT));
    if (p == 0) return;
    if (guest_call(ctx, K_TObjPlayer_IsState324Eq1, p) == 0) return;
    if (guest_call(ctx, K_TOMineTrapDisp_TestFlag10000, p) == 0) return;
    guest_call(ctx, K_Vec3_DistXZSq, self + FOBJ_POS, p + FOBJ_POS);
    if (!(ctx->fpr[1] <= pl(ctx, 0x6c20))) {
        const s32 a = (s16)guest_call(ctx, K_Obj_GetIdForScene, self);
        const s32 b = (s16)guest_call(ctx, K_Obj_GetIdForScene, p);
        if (b != a) return;
    }
    g_w32(ctx, self + MINEDISP_STATE, 2);
}

/* PSO3_TOMineDisp_Dtor(this, flags) (original: 0x800B4FCC, 22 ins): vtable, TObjRootBase_Dtor(this, 0),
 * free when (s16)flags > 0.  Returns `this`. */
void port_TOMineDisp_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    if (self != 0) {
        g_w32(ctx, self + FOBJ_VTABLE, VT_TOMINEDISP);
        guest_call(ctx, K_TObjRootBase_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, K_Heap_Free, self);
    }
    ctx->gpr[3] = self;
}

/* PSO3_TOMineDisp_Ctor(this, _, slot) (original: 0x800B5024, 27 ins): TObjRootBase_Ctor, the display
 * vtable, +0 = r13-0x7BB8, slot halfword at +0xA8, colour floats +0x94..+0xA0 = one pool value, state
 * +0xA4 = 0 and +0x90 = 0.  Returns `this`. */
void port_TOMineDisp_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], slot = ctx->gpr[5];
    guest_call(ctx, K_TObjRootBase_Ctor, self);
    const f64 f0 = pl(ctx, 0x6c14);
    g_w32(ctx, self + FOBJ_VTABLE, VT_TOMINEDISP);
    g_w32(ctx, self + OBJ_NAME_WORD, g_u32(ctx, G_CLASSNAME_TOMINEDISP));
    g_w16(ctx, self + MINEDISP_SLOT, slot);
    stfs(ctx, self + MINEDISP_COLOR, f0);
    stfs(ctx, self + MINEDISP_COLOR + 4, f0);
    stfs(ctx, self + MINEDISP_COLOR + 8, f0);
    stfs(ctx, self + MINEDISP_COLOR + 12, f0);
    g_w32(ctx, self + MINEDISP_STATE, 0);
    g_w32(ctx, self + 0x90, 0);
    ctx->gpr[3] = self;
}

/* PSO3_TOMineTrap_SpawnMineDisplay(this) (original: 0x800B5090, 61 ins): creates the 0xB0-byte trap
 * display(s) for the mine trap: one (slot = r13-0x5BB8 halfword) normally, or one per split-screen
 * slot 0..3; each gets the trap's +0x50 and +0x38 vectors copied in. */
void port_TOMineTrap_SpawnMineDisplay(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (guest_call(ctx, K_SplitScreen_IsActive) == 0) {
        u32 d = guest_call(ctx, K_Heap_Alloc, 0xb0);
        if (d != 0) {
            const u32 owner = guest_call(ctx, K_TOMineTrap_GetOwnerSlot, self);
            d = guest_call(ctx, K_TOMineTrapDisp_Ctor, d, self, g_u32(ctx, G_GAME_HUD_SEAT) & 0xFFFF, owner);
        }
        if (d != 0) copy_pose(ctx, d, self);
        return;
    }
    for (u32 i = 0; (i & 0xFFFF) != 4; i++) {
        u32 d = guest_call(ctx, K_Heap_Alloc, 0xb0);
        if (d != 0) {
            const u32 owner = guest_call(ctx, K_TOMineTrap_GetOwnerSlot, self);
            d = guest_call(ctx, K_TOMineTrapDisp_Ctor, d, self, i, owner);
        }
        if (d != 0) copy_pose(ctx, d, self);
    }
}

/* PSO3_TOMineTrap_GetDisplayName(this) (original: 0x800B5230, 21 ins): the name of the trap owner's
 * player object (vtable +0x30 of the TObjPlayer found by the owner slot), 0 when there is none. */
void port_TOMineTrap_GetDisplayName(CPUState* ctx) {
    u32 name = 0;
    const u32 slot = guest_call(ctx, K_TOMineTrap_GetOwnerSlot, ctx->gpr[3]);
    const u32 p = guest_call(ctx, K_TObjPlayer_GetBySlot, slot & 0xFFFF);
    if (p != 0) name = guest_call(ctx, vfn(ctx, p, 0x30), p);
    ctx->gpr[3] = name;
}

/* PSO3_TOMine_SpawnMineDisplay(this) (original: 0x800B61C4, 53 ins): as the trap's spawner, with the
 * plain 0xAC-byte TOMineDisp (slot = r13-0x5BB8 halfword, or the loop index in split screen). */
void port_TOMine_SpawnMineDisplay(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (guest_call(ctx, K_SplitScreen_IsActive) == 0) {
        u32 d = guest_call(ctx, K_Heap_Alloc, 0xac);
        if (d != 0) d = guest_call(ctx, K_TOMineDisp_Ctor, d, self, g_u32(ctx, G_GAME_HUD_SEAT) & 0xFFFF);
        if (d != 0) copy_pose(ctx, d, self);
        return;
    }
    for (u32 i = 0; (i & 0xFFFF) != 4; i++) {
        u32 d = guest_call(ctx, K_Heap_Alloc, 0xac);
        if (d != 0) d = guest_call(ctx, K_TOMineDisp_Ctor, d, self, i);
        if (d != 0) copy_pose(ctx, d, self);
    }
}

/* PSO3_TOMine_GetDisplayName() (original: 0x800B62EC, 10 ins): Text_GetString(8, 0x10). */
void port_TOMine_GetDisplayName(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_Text_GetString, 8, 0x10);
}

/* PSO3_TOMine_DrawExtraModel(this) (original: 0x800B6C7C, 14 ins): texture list +0x378, object +0x374. */
void port_TOMine_DrawExtraModel(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_Nj_SetTexList, g_u32(ctx, self + MINE_EXTRA_TEXLIST));
    ctx->gpr[3] = guest_call(ctx, K_Nj_DrawObject, g_u32(ctx, self + MINE_EXTRA_MODEL));
}

/* PSO3_TOMine_DrawMainModel(this) (original: 0x800B6CB4, 14 ins): texture list +0x24, object +0x34. */
void port_TOMine_DrawMainModel(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_Nj_SetTexList, g_u32(ctx, self + FOBJ_TEXLIST));
    ctx->gpr[3] = guest_call(ctx, K_Nj_DrawObject, g_u32(ctx, self + FOBJ_MODEL));
}

/* PSO3_TOMine_Render(this) (original: 0x800B6CEC, 45 ins): the mine object itself - only when its
 * state halfword (+0x326) is 3 and the visibility virtual (vtable +0x28, f1/f2 = pool floats) says
 * yes: translate, rotate by +0x370, main model, then the fog-off extra model with colour +0x360. */
void port_TOMine_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (g_s16(ctx, self + FOBJ_STATE_HALF) != 3) return;
    setf(ctx, 1, pl(ctx, 0x6c1c));
    setf(ctx, 2, pl(ctx, 0x6c18));
    if (guest_call(ctx, vfn(ctx, self, VSLOT_VISIBLE), self) == 0) return;
    guest_call(ctx, K_Nj_PushMatrix);
    guest_call(ctx, K_Nj_Translate, self + FOBJ_POS);
    guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, self + MINE_YAW));
    mine_draw_models(ctx, self, self + MINE_COLOR);
    guest_call(ctx, K_Nj_PopMatrix);
}

/* PSO3_TOSymbolchatColli_ShowSymbolForStage(this, stage, id) (original: 0x800B6EF4, 22 ins): for a
 * stage < 3 (signed) whose symbol object (this + 0x36C + stage * 4) exists, hands it to
 * Window_CloseIfAlive_Thunk(GetU16_1C(this), obj, 10, id & 0xFFFF). */
void port_TOSymbolchatColli_ShowSymbolForStage(CPUState* ctx) {
    const u32 self = ctx->gpr[3], stage = ctx->gpr[4], id = ctx->gpr[5];
    if ((s32)stage >= 3) return;
    const u32 obj = g_u32(ctx, self + stage * 4 + SYMCHAT_SYMBOLS);
    if (obj == 0) return;
    const u32 h = guest_call(ctx, K_TObjFieldBase_GetU16_1C, self);
    guest_call(ctx, K_Window_CloseIfAlive_Thunk, h, obj, 0xa, id & 0xFFFF);
}

/* PSO3_TOSymbolchatColli_Render(this) (original: 0x800B70B8, 24 ins): when Global5CF4 is active and
 * the mode is not 2 or 4, builds the 4-float block {pool -0x6BDC, -0x6BD8, -0x6BDC, -0x6BDC} in the
 * frame, takes sqrtf of the float at +0x334 (result unused) and calls the (nop) stub with
 * (this + 0x38, block). */
void port_TOSymbolchatColli_Render(CPUState* ctx) {
    enum { FRAME = 0x20 };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    if (guest_call(ctx, K_Global5CF4_ActiveAndModeNot2or4) == 1) {
        const f64 f1 = pl(ctx, 0x6bdc), f0 = pl(ctx, 0x6bd8);
        stfs(ctx, sp + 8, f1);
        stfs(ctx, sp + 0xc, f0);
        stfs(ctx, sp + 0x10, f1);
        stfs(ctx, sp + 0x14, f1);
        setf(ctx, 1, lfs(ctx, self + 0x334));
        guest_call(ctx, K_sqrtf);
        guest_call(ctx, K_Stub_Nop_EH, self + FOBJ_POS, sp + 8);
    }
    port_frame_leave(ctx, FRAME);
}

/* TObjChip: more fields (see CHIP_FLAGS), flag bits, draw virtuals and colour tables */
enum { CHIP_FLAG_FADE = 0x04, CHIP_FLAG_ENVMAP = 0x08, CHIP_FLAG_VARIANT = 0x10 };
/* vtable slots: Render calls the chip draw, which calls one of the two variants */
enum { CHIP_VSLOT_DRAW = 0x2C, CHIP_VSLOT_DRAW_VARIANT = 0x30, CHIP_VSLOT_DRAW_DEFAULT = 0x34 };
/* per-chip material colour tables (f32 quads) and the frame slots they are copied to */
#define CHIP_COLORS_PLAIN   G_CHIP_COLORS_PLAIN
#define CHIP_COLORS_ENV_A   G_CHIP_COLORS_ENV_A   /* envmap chips with flag 8 */
#define CHIP_COLORS_ENV_B   G_CHIP_COLORS_ENV_B   /* envmap chips without flag 8 */
enum { CHIP_STK_MATERIAL = 0x08, CHIP_STK_MATERIAL_ENV = 0x18 };
/* render-state words saved around the fade passes (the second and third in the two slots after the first) */

/* PSO3_TObjChip_DrawChipsPlain(this) (original: 0x800B7B10, 98 ins): with flag 4 the global render
 * flags (r13-0x3194 |= 0x8011, plus the two neighbours r13-0x319C/-0x31A0, saved at r13-0x58A8/-0x58A4/
 * -0x58A0) are changed, Sub_8038AFC8(1, 4, 5, 0) is called and each chip is drawn with its own
 * material colour (table 0x803EC2F4); then the globals are restored.  Without flag 4 the chips are drawn
 * plain. */
void port_TObjChip_DrawChipsPlain(CPUState* ctx) {
    enum { FRAME = 0x30 };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    u32 chip = self + CHIP_ARRAY;
    /* fade: change the render-state globals, draw each chip with its own material colour, then restore them */
    if (g_u32(ctx, self + CHIP_FLAGS) & CHIP_FLAG_FADE) {
        const u32 a = g_u32(ctx, G_NJ_RENDER_MODE), b = g_u32(ctx, G_NJ_CONST_ATTR_A), c = g_u32(ctx, G_NJ_CONST_ATTR_B);
        g_w32(ctx, G_GAME_SAVED_RENDER_MODE, a);
        g_w32(ctx, SD_SAVED_CONST_ATTR_A, b);
        g_w32(ctx, SD_SAVED_CONST_ATTR_B, c);
        g_w32(ctx, G_NJ_RENDER_MODE, a | 0x8011);
        guest_call(ctx, K_Sub_8038AFC8, 1, 4, 5, 0);
        for (s32 i = 0; i < g_s32(ctx, self + CHIP_COUNT); i++, chip += CHIP_STRIDE)
            chip_draw_one(ctx, self, chip, K_Nj_DrawObject, sp + CHIP_STK_MATERIAL, CHIP_COLORS_PLAIN);
        g_w32(ctx, G_NJ_RENDER_MODE, g_u32(ctx, G_GAME_SAVED_RENDER_MODE));
        g_w32(ctx, G_NJ_CONST_ATTR_A, g_u32(ctx, SD_SAVED_CONST_ATTR_A));
        g_w32(ctx, G_NJ_CONST_ATTR_B, g_u32(ctx, SD_SAVED_CONST_ATTR_B));
    /* no fade: plain draw */
    } else {
        for (s32 i = 0; i < g_s32(ctx, self + CHIP_COUNT); i++, chip += CHIP_STRIDE)
            chip_draw_one(ctx, self, chip, K_Nj_DrawObject, 0, 0);
    }
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TObjChip_DrawChipsEnvMap(this) (original: 0x800B7C98, 183 ins): the environment-mapped chips.
 * Flag 8 and flag 4 pick the colour table / frame slot: (8 and 4) table 0x803EC2D4 in the frame at
 * +0x18, (4 only) table 0x803EC2E4 at +8; with flag 4 the globals are saved and r13-0x3194 |= 0x810,
 * Nj_SetConstantAttr(-1, 0x800) is called, the chips are drawn with material colours and the globals
 * restored.  Without flag 4 the chips are drawn with DrawObjectEnvMap alone.  (Flag 8 does not change
 * the plain path: both plain loops are identical.) */
void port_TObjChip_DrawChipsEnvMap(CPUState* ctx) {
    enum { FRAME = 0x40 };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    const u32 flags = g_u32(ctx, self + CHIP_FLAGS);
    u32 chip = self + CHIP_ARRAY;
    /* fade: change the render-state globals, draw each chip env-mapped with its material colour, then restore them */
    if (flags & CHIP_FLAG_FADE) {
        const u32 a = g_u32(ctx, G_NJ_RENDER_MODE), b = g_u32(ctx, G_NJ_CONST_ATTR_A), c = g_u32(ctx, G_NJ_CONST_ATTR_B);
        g_w32(ctx, G_GAME_SAVED_RENDER_MODE, a);
        g_w32(ctx, SD_SAVED_CONST_ATTR_A, b);
        g_w32(ctx, SD_SAVED_CONST_ATTR_B, c);
        g_w32(ctx, G_NJ_RENDER_MODE, a | 0x810);
        guest_call(ctx, K_Nj_SetConstantAttr, 0xFFFFFFFFu, 0x800);
        /* flag 8 picks the colour table and frame slot */
        const u32 frame = (flags & CHIP_FLAG_ENVMAP) ? sp + CHIP_STK_MATERIAL_ENV : sp + CHIP_STK_MATERIAL;
        const u32 table = (flags & CHIP_FLAG_ENVMAP) ? CHIP_COLORS_ENV_A : CHIP_COLORS_ENV_B;
        for (s32 i = 0; i < g_s32(ctx, self + CHIP_COUNT); i++, chip += CHIP_STRIDE)
            chip_draw_one(ctx, self, chip, K_Nj_DrawObjectEnvMap, frame, table);
        g_w32(ctx, G_NJ_RENDER_MODE, g_u32(ctx, G_GAME_SAVED_RENDER_MODE));
        g_w32(ctx, G_NJ_CONST_ATTR_A, g_u32(ctx, SD_SAVED_CONST_ATTR_A));
        g_w32(ctx, G_NJ_CONST_ATTR_B, g_u32(ctx, SD_SAVED_CONST_ATTR_B));
    /* no fade: env-mapped draw alone */
    } else {
        for (s32 i = 0; i < g_s32(ctx, self + CHIP_COUNT); i++, chip += CHIP_STRIDE)
            chip_draw_one(ctx, self, chip, K_Nj_DrawObjectEnvMap, 0, 0);
    }
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TObjChip_DrawChips(this) (original: 0x800B7F74, 26 ins): texture list +0x68, then vtable +0x30
 * (flag 0x10 set) or +0x34 (clear) of the object. */
void port_TObjChip_DrawChips(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    /* the chip texture list, then the draw variant chosen by flag 0x10 */
    guest_call(ctx, K_Nj_SetTexList, g_u32(ctx, self + CHIP_TEXLIST));
    const u32 off = (g_u32(ctx, self + CHIP_FLAGS) & CHIP_FLAG_VARIANT) ? CHIP_VSLOT_DRAW_VARIANT : CHIP_VSLOT_DRAW_DEFAULT;
    ctx->gpr[3] = guest_call(ctx, vfn(ctx, self, off), self);
}

/* PSO3_TObjChip_Render(this) (original: 0x800B8804, 11 ins): vtable +0x2C (the chip draw). */
void port_TObjChip_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    ctx->gpr[3] = guest_call(ctx, vfn(ctx, self, CHIP_VSLOT_DRAW), self);
}

/* PSO3_TObjCardCityDoor_Closed_Render(this) (original: 0x800B8AE4, 27 ins): the closed door, a static
 * object: models table (r13-0x5680)->+0x430, entry (GetModelIndex * 16) + 8. */
void port_TObjCardCityDoor_Closed_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_Nj_SetTexList, g_u32(ctx, G_CARD_CITY_TEXLIST));
    nj_push_place(ctx, self);
    const u32 idx = guest_call(ctx, K_TObjCardCityDoor_Closed_GetModelIndex, self);
    const u32 tab = g_u32(ctx, G_CARD_CITY_MODEL_TABLE);
    const u32 obj = g_u32(ctx, g_u32(ctx, tab + MODELTAB_MODELS) + (idx << 4) + 8);
    guest_call(ctx, K_Nj_DrawObject, obj);
    guest_call(ctx, K_Nj_PopMatrix);
}

/* PSO3_TObjCardCityDoor_Render(this) (original: 0x800B8E74, 41 ins): the animated door; drawn only when
 * the vtable +0x58 predicate is non-zero: model (index * 16 + 8 of table +0x430) with the motion
 * (index * 8 of table +0x434, +4) at the frame float +0xB4. */
void port_TObjCardCityDoor_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (guest_call(ctx, vfn(ctx, self, 0x58), self) == 0) return;
    guest_call(ctx, K_Nj_SetTexList, g_u32(ctx, G_CARD_CITY_TEXLIST));
    nj_push_place(ctx, self);
    const u32 mi = guest_call(ctx, K_TObjCardCityDoor_GetMotionIndex, self);
    const u32 motion = g_u32(ctx, g_u32(ctx, G_CARD_CITY_MODEL_TABLE) + MODELTAB_MOTIONS) + mi * 8;
    const u32 mdl = guest_call(ctx, K_TObjCardCityDoor_GetModelIndex, self);
    const u32 tab = g_u32(ctx, G_CARD_CITY_MODEL_TABLE);
    const u32 obj = g_u32(ctx, g_u32(ctx, tab + MODELTAB_MODELS) + (mdl << 4) + 8);
    setf(ctx, 1, lfs(ctx, self + CITYDOOR_FRAME));
    guest_call(ctx, K_Nj_DrawMotion, obj, g_u32(ctx, motion + 4));
    guest_call(ctx, K_Nj_PopMatrix);
}

/* PSO3_TObjCardCityMapWarp_Render(this) (original: 0x800B9744, 43 ins): like the door, with the model
 * index from GetVariantField0, the motion index from GetVariantField1 and the motion frame the int at
 * +0xB0 converted to a single (the 0x43300000 bias words stay at frame +8/+0xC). */
void port_TObjCardCityMapWarp_Render(CPUState* ctx) {
    enum { FRAME = 0x20 };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    guest_call(ctx, K_Nj_SetTexList, g_u32(ctx, G_CARD_CITY_TEXLIST));
    nj_push_place(ctx, self);
    const u32 v1 = guest_call(ctx, K_TObjCardCityMapWarp_GetVariantField1, self);
    const u32 motion = g_u32(ctx, g_u32(ctx, G_CARD_CITY_MODEL_TABLE) + MODELTAB_MOTIONS) + v1 * 8;
    const u32 v0 = guest_call(ctx, K_TObjCardCityMapWarp_GetVariantField0, self);
    const f64 frame = bias_s(ctx, sp + 8, g_u32(ctx, self + WARP_AUX));
    const u32 tab = g_u32(ctx, G_CARD_CITY_MODEL_TABLE);
    const u32 obj = g_u32(ctx, g_u32(ctx, tab + MODELTAB_MODELS) + (v0 << 4) + 8);
    setf(ctx, 1, frame);
    guest_call(ctx, K_Nj_DrawMotion, obj, g_u32(ctx, motion + 4));
    guest_call(ctx, K_Nj_PopMatrix);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TObjCityAreaWarp_DrawModel(this) (original: 0x800B9B9C, 36 ins): when the vtable +0x28 virtual
 * (f1/f2 = pool floats) says yes: texture list (r13-0x5684), place, fog off, motion
 * (object [0x18] of table +0x430, motion [0x34] of table +0x434) at frame float +0xC4, fog on. */
void port_TObjCityAreaWarp_DrawModel(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    setf(ctx, 1, pl(ctx, 0x6b94));
    setf(ctx, 2, pl(ctx, 0x6b90));
    if (guest_call(ctx, vfn(ctx, self, VSLOT_VISIBLE), self) == 0) return;
    guest_call(ctx, K_Nj_SetTexList, g_u32(ctx, G_CITY_WARP_TEXLIST));
    nj_push_place(ctx, self);
    guest_call(ctx, K_Fog_Disable);
    const u32 tab = g_u32(ctx, G_CITY_WARP_MODEL_TABLE);
    setf(ctx, 1, lfs(ctx, self + AREAWARP_FRAME));
    const u32 mdl = g_u32(ctx, g_u32(ctx, tab + MODELTAB_MODELS) + 0x18);
    const u32 mot = g_u32(ctx, g_u32(ctx, tab + MODELTAB_MOTIONS) + 0x34);
    guest_call(ctx, K_Nj_DrawMotion, mdl, mot);
    guest_call(ctx, K_Fog_Enable);
    guest_call(ctx, K_Nj_PopMatrix);
}

/* PSO3_TObjCityAreaWarp_Render_s20(this) (original: 0x800B9B14, 15 ins): DrawModel when a current scene
 * sub-object exists. */
void port_TObjCityAreaWarp_Render_s20(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (guest_call(ctx, K_Scene_GetCurrentSub) != 0) port_TObjCityAreaWarp_DrawModel(ctx);
    (void)self;
}

/* PSO3_TObjCityAreaWarp_Render(this) (original: 0x800B9B50, 19 ins): DrawModel when the scene is the
 * city and a current scene sub-object exists. */
void port_TObjCityAreaWarp_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (guest_call(ctx, K_TObjCityAreaWarp_IsSceneCity, self) == 0) return;
    if (guest_call(ctx, K_Scene_GetCurrentSub) == 0) return;
    ctx->gpr[3] = self;
    port_TObjCityAreaWarp_DrawModel(ctx);
}

/* PSO3_TBreakableContainer_DrawClosedModel(this) (original: 0x800BA538, 32 ins): gate r13-0x5650, texture
 * list r13-0x564C, model entry A (index 2) drawn as a tree. */
void port_TBreakableContainer_DrawClosedModel(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (!container_closed_ok(ctx, self, G_BREAKABLE_CONTAINER_MODEL)) return;
    guest_call(ctx, K_Nj_SetTexList, g_u32(ctx, G_BREAKABLE_CONTAINER_TEXLIST));
    nj_push_place(ctx, self);
    const u32 e = guest_call(ctx, K_TObjContainerBase_GetModelEntryA, 2);
    guest_call(ctx, K_NjObjectTree_DrawRecursive, e);
    guest_call(ctx, K_Nj_PopMatrix);
}

/* PSO3_TBreakableContainer4_DrawClosedModel(this) (original: 0x800BA850, 32 ins): same as the base
 * container (gate r13-0x5650, texture list r13-0x564C, model entry A index 2). */
void port_TBreakableContainer4_DrawClosedModel(CPUState* ctx) {
    port_TBreakableContainer_DrawClosedModel(ctx);
}

/* PSO3_TBreakableContainer3_DrawClosedModel(this) (original: 0x800BABEC, 36 ins): gate r13-0x5660, texture
 * list r13-0x565C, scaled tree at +0x34. */
void port_TBreakableContainer3_DrawClosedModel(CPUState* ctx) { container_scaled_draw(ctx); }

/* PSO3_TBreakableContainer2_DrawClosedModel(this) (original: 0x800BB038, 36 ins): identical to 3. */
void port_TBreakableContainer2_DrawClosedModel(CPUState* ctx) { container_scaled_draw(ctx); }

/* PSO3_TObjContainerItem_DrawClosedModel(this) (original: 0x800BB378, 36 ins): identical to 3. */
void port_TObjContainerItem_DrawClosedModel(CPUState* ctx) { container_scaled_draw(ctx); }

/* PSO3_TObjContainerBase_Render(this) (original: 0x800BB820, 51 ins): when the visibility virtual (vtable
 * +0x28, f1/f2 = floats at +0x334/+0x338) returns 1: +0x364 = 1; if Mode_DistXZSq(this+0x340, this+0x38)
 * is 1 the draw virtual (vtable +0x144) runs, wrapped in the +0x340 sub-object's virtuals (+0x20 before,
 * +0x24 after) when Mode_StubbedModeFlag_Thunk(this+0x340) is 1. */
void port_TObjContainerBase_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    setf(ctx, 1, lfs(ctx, self + CONT_VIS_ARG1));
    setf(ctx, 2, lfs(ctx, self + CONT_VIS_ARG2));
    if (guest_call(ctx, vfn(ctx, self, VSLOT_VISIBLE), self) != 1) return;
    g_w32(ctx, self + CONT_ACTIVE, 1);
    if (guest_call(ctx, K_Mode_DistXZSq, self + CONT_MODE_SUB, self + FOBJ_POS) != 1) return;
    if (guest_call(ctx, K_Mode_StubbedModeFlag_Thunk, self + CONT_MODE_SUB) == 1) {
        const u32 sub = self + CONT_MODE_SUB;
        guest_call(ctx, g_u32(ctx, g_u32(ctx, self + CONT_MODE_SUB_VTABLE) + MODESUB_VSLOT_BEGIN), sub);
        guest_call(ctx, vfn(ctx, self, CONT_VSLOT_DRAW), self);
        guest_call(ctx, g_u32(ctx, g_u32(ctx, self + CONT_MODE_SUB_VTABLE) + MODESUB_VSLOT_END), sub);
    } else {
        guest_call(ctx, vfn(ctx, self, CONT_VSLOT_DRAW), self);
    }
}

/* ---- names shared by the field effect objects below (rain, sign board, lamps, warps, ...) ---- */

/* constant-pool floats (r2 - offset), by value */
enum { POOL_F32_90000 = 0x6ae8,    /* f32 90000.0 */
       POOL_F32_12_0  = 0x6ae4,    /* f32 12.0 */
       POOL_F32_2_0   = 0x6a34,    /* f32 2.0 */
       POOL_F32_1_5   = 0x6a94,    /* f32 1.5 */
       POOL_F32_400_0 = 0x6a10,    /* f32 400.0 */
       POOL_F32_20_0  = 0x6a0c };  /* f32 20.0 */

/* NJS_OBJECT-style node: +4 model, +0x2C first child, +0x30 next sibling */
enum { NJ_OBJ_MODEL = 0x04, NJ_OBJ_CHILD = 0x2C, NJ_OBJ_SIBLING = 0x30 };

/* more field-object base offsets (see FOBJ_POS) */
enum { FOBJ_POS_Y = 0x3C, FOBJ_POS_Z = 0x40 };

#define ANGLE_HALF_TURN   0x8000      /* Ninja angle units: 0x10000 = full turn */
#define F64_MAGIC_HI      0x43300000u /* high word of the int-to-double magic 2^52 (the low word carries the int) */

/* shared model list of the field effects (BinModel table, r13-0x5620) and the small-data words next to it */
#define SD_EFFECT_MODELS  SMALL_DATA(-0x5620)
#define SD_WARP_MODELS    G_SD_WARP_MODELS   /* models table of the lobby warp: +0x430 models, +0x434 motions */
#define SD_WARP_TEXLIST   G_SD_WARP_TEXLIST   /* its texture list */

/* the texture-list table at 0x8044F744: +0x10 / +0x14 button prompt, +0x1C / +0x20 event lamp */
enum { EFFTEX_PROMPT_ON = 0x10, EFFTEX_PROMPT_OFF = 0x14, EFFTEX_LAMP_ON = 0x1C, EFFTEX_LAMP_OFF = 0x20 };

/* TObjRain: `count` drops of 0x20 bytes from +0x1C */
enum {
    RAIN_DROPS = 0x1C, RAIN_COUNT = 0x21C, RAIN_DROP_STRIDE = 0x20,
    RAIN_DROP_ACTIVE = 0x00,                 /* u32: non-zero while the drop falls */
    RAIN_DROP_POS = 0x04,                    /* f32[3]: position (x; y at +8, z at +0xC) */
    RAIN_DROP_POS_Y = 0x08, RAIN_DROP_POS_Z = 0x0C,
    RAIN_DROP_DIR = 0x10,                    /* f32[3]: fall direction (x; y at +0x14, z at +0x18) */
    RAIN_DROP_DIR_Y = 0x14, RAIN_DROP_DIR_Z = 0x18,
    RAIN_CAMERA_POS = 0x178,                 /* f32[3] in the camera object */
    RAIN_LINE_END = 0x0C,                    /* second vertex of the line buffer */
    /* frame slots */
    RAIN_STK_DIR = 0x08, RAIN_STK_DIR_Y = 0x0C, RAIN_STK_DIR_Z = 0x10,           /* normalized direction */
    RAIN_STK_POINT = 0x14, RAIN_STK_POINT_Y = 0x18, RAIN_STK_POINT_Z = 0x1C      /* drop position / streak end */
};

/* PSO3_TObjRain_DrawDrops(this) (original: 0x800BFEE0, 76 ins): draws the rain streaks.  For each of
 * the `count` (+0x21C) 0x20-byte drops from +0x1C whose active word is non-zero and that is nearer
 * (XZ, squared) than the pool limit to the camera (r13-0x5DB8 object + 0x178): the line segment
 * (drop position .. position - normalized(direction) * scale) is written into the global line buffer
 * (guest 0x8044F330 -> 2 vectors) and drawn with Gfx_DrawLines3D(buf, 1, 5).  Render state: blend
 * default before, src-alpha and the 7A58 global after. */
void port_TObjRain_DrawDrops(CPUState* ctx) {
    enum { FRAME = 0x30 };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    const u32 LINEBUF = G_LINEBUF;                    /* pointer to the 2-vector line buffer */
    /* streaks are drawn with the default blend; src-alpha is restored at the end */
    guest_call(ctx, K_Nj_SetAlphaBlendDefault);
    u32 drop = self + RAIN_DROPS;
    for (u32 i = 0; i < g_u32(ctx, self + RAIN_COUNT); i++, drop += RAIN_DROP_STRIDE) {
        /* skip drops that are not active */
        if (g_s32(ctx, drop + RAIN_DROP_ACTIVE) == 0) continue;
        /* line start = the drop position (also copied into the frame for the distance test) */
        guest_call(ctx, K_Global_Set7a58, 5);
        guest_call(ctx, K_Vec3_Copy, g_u32(ctx, LINEBUF), drop + RAIN_DROP_POS);
        g_w32(ctx, sp + RAIN_STK_POINT, g_u32(ctx, drop + RAIN_DROP_POS));
        g_w32(ctx, sp + RAIN_STK_POINT_Y, g_u32(ctx, drop + RAIN_DROP_POS_Y));
        g_w32(ctx, sp + RAIN_STK_POINT_Z, g_u32(ctx, drop + RAIN_DROP_POS_Z));
        /* drops 300 units or farther (squared 90000, XZ) from the camera are skipped */
        const u32 cam = g_u32(ctx, G_GAME_CAMERA_OBJ) + RAIN_CAMERA_POS;
        guest_call(ctx, K_Vec3_DistXZSq_b, cam, sp + RAIN_STK_POINT);
        if (!(ctx->fpr[1] < pl(ctx, POOL_F32_90000))) continue;          /* bge: also taken for NaN */
        /* streak vector = direction, normalized and scaled by 12.0 */
        g_w32(ctx, sp + RAIN_STK_DIR, g_u32(ctx, drop + RAIN_DROP_DIR));
        g_w32(ctx, sp + RAIN_STK_DIR_Y, g_u32(ctx, drop + RAIN_DROP_DIR_Y));
        g_w32(ctx, sp + RAIN_STK_DIR_Z, g_u32(ctx, drop + RAIN_DROP_DIR_Z));
        guest_call(ctx, K_Nj_Vec3_Normalize, sp + RAIN_STK_DIR);
        const f64 f3 = pl(ctx, POOL_F32_12_0);
        const f64 f2 = fmuls(lfs(ctx, sp + RAIN_STK_DIR), f3);
        const f64 f1 = fmuls(lfs(ctx, sp + RAIN_STK_DIR_Y), f3);
        const f64 f0 = fmuls(lfs(ctx, sp + RAIN_STK_DIR_Z), f3);
        stfs(ctx, sp + RAIN_STK_DIR, f2);
        stfs(ctx, sp + RAIN_STK_DIR_Y, f1);
        stfs(ctx, sp + RAIN_STK_DIR_Z, f0);
        /* line end = position - streak vector, then draw the segment */
        guest_call(ctx, K_Nj_Vec3_Sub, sp + RAIN_STK_POINT, drop + RAIN_DROP_DIR);
        guest_call(ctx, K_Vec3_Copy, g_u32(ctx, LINEBUF) + RAIN_LINE_END, sp + RAIN_STK_POINT);
        guest_call(ctx, K_Gfx_DrawLines3D, LINEBUF, 1, 5);
    }
    guest_call(ctx, K_Global_Set7a58_C);
    guest_call(ctx, K_Nj_SetBlendSrcAlpha);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TObjRain_Render(this) (original: 0x800C02F8, 8 ins): DrawDrops(this). */
void port_TObjRain_Render(CPUState* ctx) {
    guest_call(ctx, K_TObjRain_DrawDrops, ctx->gpr[3]);
}

/* TObjSinBoard: rotation (Z / X / Y order of use) and scale of the board; position is FOBJ_POS */
enum { SINBOARD_ROT_X = 0x5C, SINBOARD_ROT_Z = 0x64,
       SINBOARD_SCALE = 0x68, SINBOARD_SCALE_Y = 0x6C, SINBOARD_SCALE_Z = 0x70 };
/* draw packet in the frame: descriptor {vertices, colours, texcoords, count} and the data it points to */
enum { SB_STK_TEXCOORD0_U = 0x08, SB_STK_TEXCOORD0_V = 0x0A, SB_STK_TEXCOORD1_U = 0x0C, SB_STK_TEXCOORD1_V = 0x0E,
       SB_STK_TEXCOORD2_U = 0x10, SB_STK_TEXCOORD2_V = 0x12, SB_STK_TEXCOORD3_U = 0x14, SB_STK_TEXCOORD3_V = 0x16,
       SB_STK_DESC = 0x18, SB_STK_DESC_COLORS = 0x1C, SB_STK_DESC_TEXCOORDS = 0x20, SB_STK_DESC_COUNT = 0x24,
       SB_STK_COLORS = 0x28, SB_STK_VERTS = 0x38 };
#define SB_VERT_TABLE   G_SB_VERT_TABLE   /* 12 words copied into the packet's vertex block */
#define SB_COLOR_TABLE  G_SB_COLOR_TABLE   /* 4 words: the vertex colours */
#define SB_TEXLIST      G_SB_TEXLIST   /* texture list (texture 0 is used) */

/* PSO3_TObjSinBoard_Render(this) (original: 0x800C0914, 89 ins): the sign board - unless the
 * AdDrawLineCtrl instance answers 1 or r13-0x5628 is null: builds a draw packet in the frame (a 16-byte
 * vertex-colour block at +0x28 from table 0x803ED068, position shorts at +8..+0x16, the 12-word table
 * 0x803ED038 at +0x38 and a descriptor {+0x38, +0x28, +8, 4} at +0x18), then draws it as a triangle
 * strip (Gfx_DrawTriStrip(desc, 4, 0xE)) under the object's translate / Z-X-Y rotation / scale with
 * fog off and texture 0 of list 0x804A244C. */
void port_TObjSinBoard_Render(CPUState* ctx) {
    enum { FRAME = 0x70 };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    if (guest_call(ctx, K_TAdDrawLineCtrl_GetInstance) != 1 && g_u32(ctx, G_NJ_TEXMEM_BUF) != 0) {
        /* build the packet: vertex block and colours from the tables, texcoords (0,0) (0,255) (255,255) (255,0) */
        for (u32 k = 0; k < 12; k++) g_w32(ctx, sp + SB_STK_VERTS + 4 * k, g_u32(ctx, SB_VERT_TABLE + 4 * k));
        for (u32 k = 0; k < 4; k++) g_w32(ctx, sp + SB_STK_COLORS + 4 * k, g_u32(ctx, SB_COLOR_TABLE + 4 * k));
        g_w16(ctx, sp + SB_STK_TEXCOORD0_U, 0);
        g_w16(ctx, sp + SB_STK_TEXCOORD0_V, 0);
        g_w16(ctx, sp + SB_STK_TEXCOORD1_U, 0);
        g_w16(ctx, sp + SB_STK_TEXCOORD1_V, 0xff);
        g_w16(ctx, sp + SB_STK_TEXCOORD2_U, 0xff);
        g_w16(ctx, sp + SB_STK_TEXCOORD2_V, 0xff);
        g_w16(ctx, sp + SB_STK_TEXCOORD3_U, 0xff);
        g_w16(ctx, sp + SB_STK_TEXCOORD3_V, 0);
        /* descriptor {vertices, colours, texcoords, 4} */
        g_w32(ctx, sp + SB_STK_DESC, sp + SB_STK_VERTS);
        g_w32(ctx, sp + SB_STK_DESC_COLORS, sp + SB_STK_COLORS);
        g_w32(ctx, sp + SB_STK_DESC_TEXCOORDS, sp + SB_STK_TEXCOORD0_U);
        g_w32(ctx, sp + SB_STK_DESC_COUNT, 4);
        /* draw as a triangle strip under translate, Z-X-Y rotation and scale, with fog off */
        guest_call(ctx, K_Nj_SetBlendSrcAlpha);
        guest_call(ctx, K_Nj_SetTexList, SB_TEXLIST);
        guest_call(ctx, K_Nj_SetTextureNum, 0);
        guest_call(ctx, K_Fog_Disable);
        guest_call(ctx, K_Nj_PushMatrix);
        setf(ctx, 1, lfs(ctx, self + FOBJ_POS));
        setf(ctx, 2, lfs(ctx, self + FOBJ_POS_Y));
        setf(ctx, 3, lfs(ctx, self + FOBJ_POS_Z));
        guest_call(ctx, K_Nj_TranslateM, 0);
        guest_call(ctx, K_Nj_RotateZ, 0, g_u32(ctx, self + SINBOARD_ROT_Z));
        guest_call(ctx, K_Nj_RotateX, 0, g_u32(ctx, self + SINBOARD_ROT_X));
        guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, self + FOBJ_YAW));
        setf(ctx, 1, lfs(ctx, self + SINBOARD_SCALE));
        setf(ctx, 2, lfs(ctx, self + SINBOARD_SCALE_Y));
        setf(ctx, 3, lfs(ctx, self + SINBOARD_SCALE_Z));
        guest_call(ctx, K_Nj_Scale, 0);
        guest_call(ctx, K_Gfx_DrawTriStrip, sp + SB_STK_DESC, 4, 0xe);
        guest_call(ctx, K_Nj_PopMatrix);
        guest_call(ctx, K_Fog_Enable);
    }
    port_frame_leave(ctx, FRAME);
}

/* TEventEffects (the event lamp) */
enum { EVFX_POS = 0x1C, EVFX_PICKUP_FLAG = 0x28, EVFX_ANGLE = 0x38, EVFX_SPINNING = 0x3C };
#define EVFX_ANGLE_STEP  0x38e    /* angle change per frame */
#define EVFX_ANGLE_MAX   0x4000   /* angle limit (a quarter turn) */

/* PSO3_TEventEffects_Render(this) (original: 0x800C0B7C, 82 ins): the event lamp.  The spin angle
 * (+0x38) advances by 0x38E per frame while the flag (+0x3C) is set (clamped to 0x4000) and falls by
 * 0x38E otherwise (clamped to 0); then, with model entry 1 of the r13-0x5620 list, the lamp is drawn:
 * texture list 0x8044F744 +0x1C (flag +0x28 set) or +0x20, the base model, the 0x2C sub-part, and two
 * spinning pieces (+angle / -angle about Z). */
void port_TEventEffects_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 TEX = G_SOCCER_TEXLIST_TABLE;
    /* spin angle: up while the lamp is on (limit 0x4000), down to 0 while it is off */
    if (g_s32(ctx, self + EVFX_SPINNING) != 0) {
        g_w32(ctx, self + EVFX_ANGLE, g_u32(ctx, self + EVFX_ANGLE) + EVFX_ANGLE_STEP);
        if (g_s32(ctx, self + EVFX_ANGLE) >= EVFX_ANGLE_MAX) g_w32(ctx, self + EVFX_ANGLE, EVFX_ANGLE_MAX);
    } else {
        g_w32(ctx, self + EVFX_ANGLE, g_u32(ctx, self + EVFX_ANGLE) - EVFX_ANGLE_STEP);
        if (!(g_s32(ctx, self + EVFX_ANGLE) > 0)) g_w32(ctx, self + EVFX_ANGLE, 0);
    }
    /* model entry 1 of the shared model list; nothing to draw without it */
    const u32 m = guest_call(ctx, K_BinModel_GetEntry, g_u32(ctx, SD_EFFECT_MODELS), 1);
    if (m == 0) return;
    /* texture list: lit variant when the flag is set */
    if (g_s32(ctx, self + EVFX_PICKUP_FLAG) != 0) guest_call(ctx, K_Nj_SetTexList, g_u32(ctx, TEX + EFFTEX_LAMP_ON));
    else guest_call(ctx, K_Nj_SetTexList, g_u32(ctx, TEX + EFFTEX_LAMP_OFF));
    guest_call(ctx, K_Nj_PushMatrix);
    /* base model at the lamp position, then the sub-part */
    guest_call(ctx, K_Nj_Translate, self + EVFX_POS);
    guest_call(ctx, K_Nj_DrawModel, g_u32(ctx, m + NJ_OBJ_MODEL));
    guest_call(ctx, K_Nj_PushMatrix);
    const u32 parts = g_u32(ctx, m + NJ_OBJ_CHILD);
    guest_call(ctx, K_Nj_DrawModel, g_u32(ctx, parts + NJ_OBJ_MODEL));
    guest_call(ctx, K_Nj_PopMatrix);
    guest_call(ctx, K_Nj_PushMatrix);
    /* first spinning piece: +angle about Z, turned half way about Y */
    guest_call(ctx, K_Nj_RotateZ, 0, g_u32(ctx, self + EVFX_ANGLE));
    guest_call(ctx, K_Nj_RotateY, 0, ANGLE_HALF_TURN);
    {
        const u32 p1 = g_u32(ctx, g_u32(ctx, m + NJ_OBJ_CHILD) + NJ_OBJ_SIBLING);
        guest_call(ctx, K_Nj_DrawModel, g_u32(ctx, p1 + NJ_OBJ_MODEL));
    }
    guest_call(ctx, K_Nj_PopMatrix);
    guest_call(ctx, K_Nj_PushMatrix);
    /* second spinning piece (child of the first): -angle about Z */
    guest_call(ctx, K_Nj_RotateZ, 0, (u32)(-(s32)g_u32(ctx, self + EVFX_ANGLE)));
    {
        const u32 p2 = g_u32(ctx, g_u32(ctx, g_u32(ctx, m + NJ_OBJ_CHILD) + NJ_OBJ_SIBLING) + NJ_OBJ_SIBLING);
        guest_call(ctx, K_Nj_DrawModel, g_u32(ctx, p2 + NJ_OBJ_MODEL));
    }
    guest_call(ctx, K_Nj_PopMatrix);
    guest_call(ctx, K_Nj_PopMatrix);
}

/* TButtonPromptEffect */
enum { BTNPROMPT_POS = 0x1C, BTNPROMPT_YAW = 0x34, BTNPROMPT_STYLE = 0x50 };

/* PSO3_TButtonPromptEffect_Render(this) (original: 0x800C1208, 51 ins): the button prompt - needs
 * the shared model list (r13-0x5620 or 0x8044F744 + 0x10 non-null) and the scene halfword
 * (0x804A2480 + 0x48) not 6: texture list 0x8044F744 +0x10 (when +0x50 == 1) else +0x14, translate
 * +0x1C, rotate Y (+0x34), uniform scale (pool -0x6A94), model entry 4 drawn env-mapped. */
void port_TButtonPromptEffect_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 TEX = G_SOCCER_TEXLIST_TABLE;
    /* needs the shared model list or the prompt texture list */
    if (g_u32(ctx, SD_EFFECT_MODELS) == 0 && g_u32(ctx, TEX + EFFTEX_PROMPT_ON) == 0) return;
    if (g_u16(ctx, G_SCENE + 0x48) == 6) return;
    /* texture list by style (1 = the first) */
    if (g_s32(ctx, self + BTNPROMPT_STYLE) == 1) guest_call(ctx, K_Nj_SetTexList, g_u32(ctx, TEX + EFFTEX_PROMPT_ON));
    else guest_call(ctx, K_Nj_SetTexList, g_u32(ctx, TEX + EFFTEX_PROMPT_OFF));
    /* place the prompt: translate, rotate Y, uniform scale 1.5; model entry 4 drawn env-mapped */
    guest_call(ctx, K_Nj_PushMatrix);
    guest_call(ctx, K_Nj_Translate, self + BTNPROMPT_POS);
    guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, self + BTNPROMPT_YAW));
    const f64 s = pl(ctx, POOL_F32_1_5);
    setf(ctx, 1, s); setf(ctx, 2, s); setf(ctx, 3, s);
    guest_call(ctx, K_Nj_Scale, 0);
    const u32 m = guest_call(ctx, K_BinModel_GetEntry, g_u32(ctx, SD_EFFECT_MODELS), 4);
    guest_call(ctx, K_Nj_DrawObjectEnvMap, m);
    guest_call(ctx, K_Nj_PopMatrix);
}

/* TObjWarpString: font object at +0x1C, string id +0x48, alpha float +0x44 */
enum { WARPSTR_FONT = 0x1C, WARPSTR_ALPHA = 0x44, WARPSTR_ID = 0x48,
       /* frame slots */
       WS_STK_POS_X = 0x08, WS_STK_POS_Y = 0x0C, WS_STK_MAGIC = 0x10, WS_STK_HALF_WIDTH = 0x14,
       WS_STK_TMP1 = 0x18, WS_STK_TMP2 = 0x20 };
#define WS_MAGIC_U32_BIAS  G_WS_MAGIC_U32_BIAS   /* f64 2^52: unsigned int-to-float bias */

/* PSO3_TObjWarpString_Render(this) (original: 0x800C3140, 110 ins): the warp label drawn with a
 * one-pixel outline: the localized entry (two words: a float x and a float y, stored at frame +8/+0xC)
 * is centred by half the measured string width (Font_MeasureWidth(this+0x1C)), then the string is drawn
 * eight times in the outline colour (alpha = (int)float at +0x44, shifted into the top byte) around the
 * centre point (offset pool -0x6A34) and finally once more in white (0x00FFFFFF | alpha) with fog off. */
void port_TObjWarpString_Render(CPUState* ctx) {
    enum { FRAME = 0x60 };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    const u32 font = self + WARPSTR_FONT;
    /* the localized entry (x, y floats) goes to the frame */
    guest_call(ctx, K_TObjWarpString_GetLocalizedEntry, self, g_u16(ctx, self + WARPSTR_ID));
    g_w32(ctx, sp + WS_STK_POS_X, ctx->gpr[3]);
    g_w32(ctx, sp + WS_STK_POS_Y, ctx->gpr[4]);
    /* half the string width centres the text on x */
    const u32 w = guest_call(ctx, K_Font_MeasureWidth, font);
    g_w32(ctx, sp + WS_STK_HALF_WIDTH, w >> 1);
    /* outline colour: the float alpha as an int in the top byte */
    const u32 a1 = ctiwz(ctx, lfs(ctx, self + WARPSTR_ALPHA), sp + WS_STK_TMP1);        /* alpha, first copy */
    g_w32(ctx, sp + WS_STK_MAGIC, F64_MAGIC_HI);
    const f64 half = fsubs(lfd(ctx, sp + WS_STK_MAGIC), lfd(ctx, WS_MAGIC_U32_BIAS));
    f64 fx = fsubs(lfs(ctx, sp + WS_STK_POS_X), half);
    const f64 f30 = lfs(ctx, sp + WS_STK_POS_Y);                                 /* y */
    const f64 off = pl(ctx, POOL_F32_2_0);
    f64 f31 = fsubs(f30, off);
    const u32 col = a1 << 24;
    /* outline: the string is drawn at the eight neighbours of the centre (offset 2.0), in the original order */
    stfs(ctx, sp + WS_STK_POS_X, fx);
    /* the eight neighbours of the centre, in the original order */
    setf(ctx, 1, fsubs(fx, off)); setf(ctx, 2, f31);
    guest_call(ctx, K_Font_DrawStringDefaultScale, font, col);
    setf(ctx, 1, lfs(ctx, sp + WS_STK_POS_X)); setf(ctx, 2, f31);
    guest_call(ctx, K_Font_DrawStringDefaultScale, font, col);
    {
        const f64 oldy = f31;
        f31 = fadds(pl(ctx, POOL_F32_2_0), lfs(ctx, sp + WS_STK_POS_X));
        setf(ctx, 1, f31); setf(ctx, 2, oldy);
        guest_call(ctx, K_Font_DrawStringDefaultScale, font, col);
    }
    setf(ctx, 1, fsubs(lfs(ctx, sp + WS_STK_POS_X), pl(ctx, POOL_F32_2_0))); setf(ctx, 2, f30);
    guest_call(ctx, K_Font_DrawStringDefaultScale, font, col);
    setf(ctx, 1, f31); setf(ctx, 2, f30);
    guest_call(ctx, K_Font_DrawStringDefaultScale, font, col);
    {
        const f64 off2 = pl(ctx, POOL_F32_2_0);
        const f64 f29 = fadds(off2, f30);
        setf(ctx, 1, fsubs(lfs(ctx, sp + WS_STK_POS_X), off2)); setf(ctx, 2, f29);
        guest_call(ctx, K_Font_DrawStringDefaultScale, font, col);
        setf(ctx, 1, lfs(ctx, sp + WS_STK_POS_X)); setf(ctx, 2, f29);
        guest_call(ctx, K_Font_DrawStringDefaultScale, font, col);
        setf(ctx, 1, f31); setf(ctx, 2, f29);
        guest_call(ctx, K_Font_DrawStringDefaultScale, font, col);
    }
    /* finally the string itself, white with the same alpha, fog off */
    const u32 a2 = ctiwz(ctx, lfs(ctx, self + WARPSTR_ALPHA), sp + WS_STK_TMP2);
    const u32 white = (a2 << 24) | 0x00FFFFFFu;
    guest_call(ctx, K_Fog_Disable);
    setf(ctx, 1, lfs(ctx, sp + WS_STK_POS_X)); setf(ctx, 2, f30);
    guest_call(ctx, K_Font_DrawStringDefaultScale, font, white);
    guest_call(ctx, K_Fog_Enable);
    port_frame_leave(ctx, FRAME);
}

/* TObjWarpLobby: motion frame float +0xC8, enable word +0xCC; entries in the warp models table */
enum { WARPLOBBY_FRAME = 0xC8, WARPLOBBY_ENABLED = 0xCC, WARPLOBBY_TAB_MODELS = 0x430, WARPLOBBY_TAB_MOTIONS = 0x434 };

/* PSO3_TObjWarpLobby_Render(this) (original: 0x800C4924, 39 ins): the lobby warp - only with +0xCC
 * non-zero and the vtable +0x28 visibility virtual (f1/f2 = pool floats) true: texture list r13-0x560C,
 * place, fog off, motion (model [8] of table +0x430, motion [4] of table +0x434) at frame float
 * +0xC8, fog on. */
void port_TObjWarpLobby_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    /* only when enabled and the visibility virtual (called with the 400.0 / 20.0 cull distances) says so */
    if (g_s32(ctx, self + WARPLOBBY_ENABLED) == 0) return;
    setf(ctx, 1, pl(ctx, POOL_F32_400_0));
    setf(ctx, 2, pl(ctx, POOL_F32_20_0));
    if (guest_call(ctx, vfn(ctx, self, VSLOT_VISIBLE), self) == 0) return;
    /* draw the warp: place, fog off, the motion at the current frame, fog on */
    guest_call(ctx, K_Nj_SetTexList, g_u32(ctx, SD_WARP_TEXLIST));
    nj_push_place(ctx, self);
    guest_call(ctx, K_Fog_Disable);
    const u32 tab = g_u32(ctx, SD_WARP_MODELS);
    setf(ctx, 1, lfs(ctx, self + WARPLOBBY_FRAME));
    const u32 mdl = g_u32(ctx, g_u32(ctx, tab + WARPLOBBY_TAB_MODELS) + 8);
    const u32 mot = g_u32(ctx, g_u32(ctx, tab + WARPLOBBY_TAB_MOTIONS) + 4);
    guest_call(ctx, K_Nj_DrawMotion, mdl, mot);
    guest_call(ctx, K_Fog_Enable);
    guest_call(ctx, K_Nj_PopMatrix);
}

/* TObjLuker: per-player label tasks (u32 pointers) from +0x90 */
enum { LUKER_LABELS = 0x90, LUKER_TASK_FLAGS = 0x04 };
#define SE_LUKER_LABEL  0x52303

/* PSO3_TObjLuker_ShowLabelForPlayer(this, index) (original: 0x800C4D08, 27 ins): the label task at
 * this + ((index << 2) & 0x3FFFC) + 0x90; if present: plays SE 0x52303 when its flag halfword (+4) has
 * bit 4, then Flags4_ClearBit1 and TAdDrawLineTask_ClearFlag10 on it. */
void port_TObjLuker_ShowLabelForPlayer(CPUState* ctx) {
    /* address of the player's entry (index * 4, masked as the original does) */
    const u32 slot = ctx->gpr[3] + ((ctx->gpr[4] << 2) & 0x0003FFFCu);
    const u32 task = g_u32(ctx, slot + LUKER_LABELS);
    if (task == 0) return;
    /* sound if the label is still hidden (flag 4), then show it */
    if (g_u16(ctx, task + LUKER_TASK_FLAGS) & 4) guest_call(ctx, K_SE_Play, SE_LUKER_LABEL, 0, 0, 0);
    guest_call(ctx, K_Flags4_ClearBit1, g_u32(ctx, slot + LUKER_LABELS));
    guest_call(ctx, K_TAdDrawLineTask_ClearFlag10, g_u32(ctx, slot + LUKER_LABELS));
}

/* the camera object's per-player records: value (+0x194) goes to the s32 array at +0x94, position (+0x178) to the
 * 0xC-byte vectors at +0xA4 */
enum { SPLITCAM_VALUE = 0x194, SPLITCAM_POS = 0x178, SPLITCAM_VALUES = 0x94, SPLITCAM_POSITIONS = 0xA4 };
#define SPLIT_NO_PLAYER  0x64   /* "no single player" value for Global_SetHalf5da0 */

/* PSO3_Field_DrawSplitScreen() (original: 0x800C6E9C, 109 ins): draws the field once per viewport.
 * ObjList_PreUpdate_Stub first.  When Global_Get5db0 is >= 0 (a single pass for that player): player
 * index (s8) goes to Global_SetHalf5da0, the object list (0x804AA294) is updated and drawn in a full
 * viewport and the camera's +0x194 value / +0x178 vector are stored in its per-player arrays at
 * +0x94 / +0xA4.  Otherwise each of Global5DA4 viewports is drawn in turn (camera mode 5 or 9 stops the
 * loop after drawing one full-screen pass).  Finishes with Global_SetHalf5da0(0x64), the full
 * viewport scissor and ObjList_Present. */
void port_Field_DrawSplitScreen(CPUState* ctx) {
    const u32 LIST = G_GAME_SPECIALCAM_OBJ;
    guest_call(ctx, K_ObjList_PreUpdate_Stub, LIST);
    const u32 r31 = guest_call(ctx, K_Global_Get5db0);
    /* single pass for one player: update, draw in a full viewport, remember the camera values */
    if ((s32)(s8)r31 >= 0) {
        guest_call(ctx, K_Global_SetHalf5da0, (u32)(s32)(s8)r31);
        guest_call(ctx, K_Task_UpdateWithLayerMask, LIST);
        guest_call(ctx, K_Lobby_GetNthPlayerSlotFog_Thunk);
        guest_call(ctx, K_Gx_SetSplitViewport, 1, 0);
        guest_call(ctx, K_ObjList_Draw, LIST);
        const u32 cam = g_u32(ctx, G_GAME_CAMERA_OBJ);
        if (cam != 0) {
            const u32 idx = (u32)(s32)(s8)r31;
            g_w32(ctx, cam + idx * 4 + SPLITCAM_VALUES, g_u32(ctx, cam + SPLITCAM_VALUE));
            const u32 cam2 = g_u32(ctx, G_GAME_CAMERA_OBJ);
            guest_call(ctx, K_Vec3_Copy, cam2 + idx * 0xc + SPLITCAM_POSITIONS, cam2 + SPLITCAM_POS);
        }
    /* one pass per viewport */
    } else {
        for (s32 i = 0; i < (s32)guest_call(ctx, K_GetGlobal5DA4); i++) {
            guest_call(ctx, K_Global_SetHalf5da0, (u32)i);
            bool special = (guest_call(ctx, K_TCameraCtrl_GetCurrentMode) & 0xFFFF) == 5;
            if (!special) special = (guest_call(ctx, K_TCameraCtrl_GetCurrentMode) & 0xFFFF) == 9;
            /* camera modes 5 / 9 draw one full-screen pass and end the loop */
            if (!special) {
                if (i == 0) {
                    guest_call(ctx, K_Task_UpdateWithLayerMask, LIST);
                } else {
                    const u32 cam = g_u32(ctx, G_GAME_CAMERA_OBJ);
                    if (cam != 0) guest_call(ctx, vfn(ctx, cam, 0xc), cam);
                }
                const u32 n = guest_call(ctx, K_GetGlobal5DA4);
                guest_call(ctx, K_Gx_SetSplitViewport, n, (u32)i);
                guest_call(ctx, K_Lobby_GetNthPlayerSlotFog_Thunk);
                guest_call(ctx, K_ObjList_Draw, LIST);
                guest_call(ctx, K_Lobby_GetNthPlayerSlotPos, (u32)i, 0);
                guest_call(ctx, K_UiLayout_ClearFlag0);
            } else {
                guest_call(ctx, K_UiLayout_SetFlag0);
                if (i == 0) guest_call(ctx, K_Task_UpdateWithLayerMask, LIST);
                guest_call(ctx, K_Gx_SetSplitViewport, 1, 0);
                guest_call(ctx, K_Lobby_GetNthPlayerSlotFog_Thunk);
                guest_call(ctx, K_ObjList_Draw, LIST);
                guest_call(ctx, K_Lobby_GetNthPlayerSlotPos, (u32)i, 1);
                guest_call(ctx, K_UiLayout_SetFlag0);
                break;
            }
        }
    }
    /* restore, full-screen scissor, present */
    guest_call(ctx, K_Global_SetHalf5da0, SPLIT_NO_PLAYER);
    guest_call(ctx, K_Gx_SetFullViewportScissor);
    guest_call(ctx, K_ObjList_Present, LIST);
}

/* TTileAnimator: texture list +0x3C, a table of operations at +0x50 whose entry +8 draws the tile */
enum { TILEANIM_TEXLIST = 0x3C, TILEANIM_OPS = 0x50, TILEANIM_OPS_DRAW = 0x08 };

/* PSO3_TTileAnimator_DrawTile(this) (original: 0x800FD658, 25 ins): drawn unless split screen is active
 * and the local player index is non-zero: texture list +0x3C, the virtual at ((+0x50) + 8) with `this`,
 * then ApplyTileShuffle(this). */
void port_TTileAnimator_DrawTile(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    /* only the first viewport draws the tiles in split screen */
    if (guest_call(ctx, K_SplitScreen_IsActive) != 0 && guest_call(ctx, K_Battle_GetLocalPlayerIndexEx) != 0) return;
    /* texture list, the draw operation of the animator, then the tile shuffle step */
    guest_call(ctx, K_Nj_SetTexList, g_u32(ctx, self + TILEANIM_TEXLIST));
    guest_call(ctx, g_u32(ctx, g_u32(ctx, self + TILEANIM_OPS) + TILEANIM_OPS_DRAW), self);
    guest_call(ctx, K_TTileAnimator_ApplyTileShuffle, self);
}

/* ---- TRaderMapCore (the radar) ---- */

/* small-data words of the radar */
#define SD_RADAR_TEX_WORD      SMALL_DATA(-0x542c)   /* word stored in the compass sprite descriptor */
#define SD_RADAR_ENABLED       SMALL_DATA(-0x5434)   /* s32: radar switched on */
#define SD_RADAR_TASK          G_SD_RADAR_TASK   /* the radar task object */
#define SD_RADAR_ICON_COUNT    SMALL_DATA(-0x5448)   /* s32: map icons queued this frame (cleared after the render) */
#define SD_RADAR_COUNTER_544C  SMALL_DATA(-0x544c)   /* s32: second per-frame counter (cleared after the render) */
#define SD_RADAR_AREA_LIST     SMALL_DATA(-0x5450)   /* revealed-area list: +0 entries, +4 texture list, +8 count */

/* radar object fields */
enum {
    RADAR_TEXHOLDER = 0x90,         /* texture holder (its first word > 0 hides the radar) */
    RADAR_ARROWS = 0x94,            /* four player arrows, RADAR_ARROW_STRIDE bytes each */
    RADAR_COMPASS_ANGLE = 0x174,
    RADAR_ARROW_MODEL = 0x178, RADAR_ICON_MODEL_B = 0x17C, RADAR_ICON_MODEL_A = 0x180,
    RADAR_PLAYER = 0x184,           /* the player object the radar follows */
    RADAR_FADE_MAX = 0x1A0,         /* limit of the revealed-area fade-in */
    RADAR_COMPASS_ALPHA = 0x19C     /* f32 */
};

/* map icon table (RADAR_ICON_TABLE): 0x14-byte records */
#define RADAR_ICON_TABLE  G_RADAR_ICON_TABLE
enum { RADAR_ICON_STRIDE = 0x14, RADAR_ICON_X = 0x00, RADAR_ICON_Z = 0x04, RADAR_ICON_SCALE = 0x08,
       RADAR_ICON_ANGLE = 0x0C, RADAR_ICON_KIND = 0x0E, RADAR_ICON_COLOR = 0x10 };

/* player arrow records */
enum { RADAR_ARROW_STRIDE = 0x28, RADAR_ARROW_X = 0x00, RADAR_ARROW_Z = 0x08, RADAR_ARROW_ANGLE = 0x0C,
       RADAR_ARROW_SCALE = 0x10, RADAR_ARROW_SHOWN = 0x16, RADAR_ARROW_MATERIAL = 0x18 };

/* revealed-area entries */
enum { REVEAL_STRIDE = 0x28, REVEAL_FLAGS = 0x02, REVEAL_POS = 0x04, REVEAL_POS_Y = 0x08, REVEAL_POS_Z = 0x0C,
       REVEAL_ROT = 0x10, REVEAL_ROT_Y = 0x14, REVEAL_ROT_Z = 0x18, REVEAL_FADE = 0x1C, REVEAL_MODEL = 0x24,
       REVEAL_LIST_TEXLIST = 0x04, REVEAL_LIST_COUNT = 0x08 };

/* compass sprite: descriptor at 0x804551B4 (s16 offsets of the two sprite parts), position table by mode */
#define COMPASS_SPRITE     G_COMPASS_SPRITE
#define COMPASS_POS_TABLE  G_COMPASS_POS_TABLE    /* 16 bytes per mode: inner x, y, outer x, y */
#define COMPASS_BIAS       G_COMPASS_BIAS    /* f64 bias for the s16 -> float conversions */
enum { COMPASS_INNER_X = 0x00, COMPASS_INNER_Y = 0x04, COMPASS_OUTER_X = 0x08, COMPASS_OUTER_Y = 0x0C,
       COMPASS_SPR_INNER_X = 0x04, COMPASS_SPR_INNER_Y = 0x06, COMPASS_SPR_OUTER_X = 0x18, COMPASS_SPR_OUTER_Y = 0x1A };
enum { RC_STK_COLOR = 0x08, RC_STK_X = 0x0C, RC_STK_Y = 0x10, RC_STK_Z = 0x14, RC_STK_SCALE_X = 0x18, RC_STK_SCALE_Y = 0x1C,
       RC_STK_ANGLE = 0x20, RC_STK_WORD = 0x24, RC_STK_SPRITE = 0x28,
       RC_STK_TMP0 = 0x30, RC_STK_TMP1 = 0x38, RC_STK_TMP2 = 0x40, RC_STK_TMP3 = 0x48, RC_STK_TMP4 = 0x50 };

/* backdrop: tables at 0x80455108 (corner pairs by mode at +0xD4 and +0xEC, alpha float at +0x104) */
#define BACKDROP_BASE  G_BACKDROP_BASE
enum { BACKDROP_POS = 0xD4, BACKDROP_SIZE = 0xEC, BACKDROP_ALPHA = 0x104 };
enum { RB_STK_COLOR = 0x08, RB_STK_COLOR0 = 0x0C, RB_STK_COLOR1 = 0x10, RB_STK_COLOR2 = 0x14, RB_STK_COLOR3 = 0x18,
       RB_STK_DESC = 0x1C, RB_STK_DESC_COLORS = 0x20, RB_STK_DESC_TEXCOORDS = 0x24, RB_STK_DESC_COUNT = 0x28,
       RB_STK_V0_X = 0x2C, RB_STK_V0_Y = 0x30, RB_STK_V1_X = 0x34, RB_STK_V1_Y = 0x38,
       RB_STK_V2_X = 0x3C, RB_STK_V2_Y = 0x40, RB_STK_V3_X = 0x44, RB_STK_V3_Y = 0x48, RB_STK_TMP = 0x50 };

/* pool floats used by the radar */
enum { POOL_F32_0_0 = 0x6708, POOL_F32_13_6 = 0x66b4, POOL_F32_8_0 = 0x66b0, POOL_F32_5_6 = 0x66ac,
       POOL_F32_1_0 = 0x66fc, POOL_F32_0_8 = 0x66a4, POOL_F32_M10_0 = 0x66bc, POOL_F32_0_08 = 0x66a0 };

#define RADAR_SCENE_BYTE  G_CAM_MODE_BLOCK   /* current scene byte (5 and 9 hide the radar) */

/* PSO3_TRaderMapCore_ShouldDraw_Thunk(this) (original: 0x80110ED0, 9 ins): ShouldDraw(this, r13-0x543C). */
void port_TRaderMapCore_ShouldDraw_Thunk(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_TRaderMapCore_ShouldDraw, ctx->gpr[3], g_u32(ctx, SD_RADAR_MODE));
}

/* PSO3_TRaderMapCore_ShouldDrawViaThunk() (original: 0x80110EF4, 18 ins): 0 without the radar task
 * (r13-0x5438) or when its flag word (+4) has 0x10; else ShouldDraw_Thunk(task). */
void port_TRaderMapCore_ShouldDrawViaThunk(CPUState* ctx) {
    const u32 task = g_u32(ctx, SD_RADAR_TASK);
    if (task == 0 || (g_u16(ctx, task + 4) & 0x10) != 0) { ctx->gpr[3] = 0; return; }
    ctx->gpr[3] = guest_call(ctx, K_TRaderMapCore_ShouldDraw_Thunk, task);
}

/* PSO3_TRaderMapCore_DrawMapIcons(this) (original: 0x80111D34, 92 ins): draws the r13-0x5448 map icons
 * (0x14 bytes each from 0x804A7120: +0 x, +4 z, +8 scale, +0xC angle, +0xE kind, +0x10 colour index): each
 * is a material colour, translate (x, pool y, z), rotate Y and, by kind 0 (model +0x180, non-uniform
 * scale) or 1 (model +0x17C, uniform scale), drawn. */
void port_TRaderMapCore_DrawMapIcons(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    radar_begin(ctx, self, 0x100);
    /* walk the icon table */
    u32 icon = RADAR_ICON_TABLE;
    for (s32 i = 0; i < g_s32(ctx, SD_RADAR_ICON_COUNT); i++, icon += RADAR_ICON_STRIDE) {
        /* material colour, then translate to (x, 0, z) and rotate about Y */
        guest_call(ctx, K_TRaderMapCore_SetMaterialRGBA, self, g_u32(ctx, icon + RADAR_ICON_COLOR));
        guest_call(ctx, K_Nj_PushMatrix);
        setf(ctx, 1, lfs(ctx, icon + RADAR_ICON_X));
        setf(ctx, 2, pl(ctx, POOL_F32_0_0));
        setf(ctx, 3, lfs(ctx, icon + RADAR_ICON_Z));
        guest_call(ctx, K_Nj_TranslateM, 0);
        guest_call(ctx, K_Nj_RotateY, 0, g_u16(ctx, icon + RADAR_ICON_ANGLE));
        const s32 kind = g_s16(ctx, icon + RADAR_ICON_KIND);
        /* kind 0: model A with a non-uniform scale (13.6 s, 8.0, 5.6 s) */
        if (kind == 0) {
            const f64 s = lfs(ctx, icon + RADAR_ICON_SCALE);
            setf(ctx, 1, fmuls(pl(ctx, POOL_F32_13_6), s));
            setf(ctx, 2, pl(ctx, POOL_F32_8_0));
            setf(ctx, 3, fmuls(pl(ctx, POOL_F32_5_6), s));
            guest_call(ctx, K_Nj_Scale, 0);
            guest_call(ctx, K_Nj_DrawObject, g_u32(ctx, self + RADAR_ICON_MODEL_A));
        /* kind 1: model B with a uniform scale (8.0 s, 8.0, 8.0 s) */
        } else if (kind == 1) {
            const f64 u = fmuls(pl(ctx, POOL_F32_8_0), lfs(ctx, icon + RADAR_ICON_SCALE));
            setf(ctx, 1, u);
            setf(ctx, 2, pl(ctx, POOL_F32_8_0));
            setf(ctx, 3, u);
            guest_call(ctx, K_Nj_Scale, 0);
            guest_call(ctx, K_Nj_DrawObject, g_u32(ctx, self + RADAR_ICON_MODEL_B));
        }
        guest_call(ctx, K_Nj_PopMatrix);
    }
    guest_call(ctx, K_Nj_SetConstantMaterial, G_GAME_FIGURE_BASE_MATERIAL);
    radar_end(ctx);
}

/* PSO3_TRaderMapCore_DrawPlayerArrows(this) (original: 0x80111EA4, 71 ins): the four player arrows (0x28
 * bytes from this + 0x94: +0 x, +8 z, +0xC angle, +0x10 scale, +0x16 halfword -1 = hidden, +0x18
 * material): each visible one is drawn with model +0x178. */
void port_TRaderMapCore_DrawPlayerArrows(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    radar_begin(ctx, self, 0x100);
    /* the four arrows; an arrow whose shown halfword is -1 is hidden */
    u32 arrow = self + RADAR_ARROWS;
    for (u32 i = 0; (s32)i < 4; i++, arrow += RADAR_ARROW_STRIDE) {
        if (g_s16(ctx, arrow + RADAR_ARROW_SHOWN) == -1) continue;
        /* own material, translate to (x, 0, z), rotate about Y, uniform scale, draw the arrow model */
        guest_call(ctx, K_Nj_SetConstantMaterial, arrow + RADAR_ARROW_MATERIAL);
        guest_call(ctx, K_Nj_PushMatrix);
        setf(ctx, 1, lfs(ctx, arrow + RADAR_ARROW_X));
        setf(ctx, 2, pl(ctx, POOL_F32_0_0));
        setf(ctx, 3, lfs(ctx, arrow + RADAR_ARROW_Z));
        guest_call(ctx, K_Nj_TranslateM, 0);
        guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, arrow + RADAR_ARROW_ANGLE));
        const f64 s = lfs(ctx, arrow + RADAR_ARROW_SCALE);
        setf(ctx, 1, s); setf(ctx, 2, s); setf(ctx, 3, s);
        guest_call(ctx, K_Nj_Scale, 0);
        guest_call(ctx, K_Nj_DrawObject, g_u32(ctx, self + RADAR_ARROW_MODEL));
        guest_call(ctx, K_Nj_PopMatrix);
        guest_call(ctx, K_Nj_SetConstantMaterial, G_GAME_FIGURE_BASE_MATERIAL);
    }
    radar_end(ctx);
}

/* PSO3_TRaderMapCore_DrawCompass(this, mode) (original: 0x80112220, 109 ins): when the compass texture
 * list (Nj_SetTexList_Thunk(this + 0x90)) is available: draws two rotating 2D sprites at the table
 * positions of the mode (0x80455184 + mode * 16): the outer one (src-alpha blend, alpha = (int) float
 * +0x19C packed into the colour) and the inner one (default blend, angle +0x174 in the frame).  The
 * frame holds the sprite descriptor (x, y at +0xC/+0x10, floats, texture pointer 0x804551B4, r13-0x542C
 * word, colour at +8). */
void port_TRaderMapCore_DrawCompass(CPUState* ctx) {
    enum { FRAME = 0x60 };
    const u32 self = ctx->gpr[3], mode = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, FRAME);
    if (guest_call(ctx, K_Nj_SetTexList_Thunk, self + RADAR_TEXHOLDER) != 0) {
        /* sprite descriptor in the frame: position, z 0.0, scale 1.0, angle 0, texture word, sprite pointer, white */
        const f64 f1 = pl(ctx, POOL_F32_0_0), f0 = pl(ctx, POOL_F32_1_0);
        const u32 T = COMPASS_SPRITE;
        const u32 w542c = g_u32(ctx, SD_RADAR_TEX_WORD);
        stfs(ctx, sp + RC_STK_X, f1);
        stfs(ctx, sp + RC_STK_Y, f1);
        stfs(ctx, sp + RC_STK_Z, f1);
        stfs(ctx, sp + RC_STK_SCALE_X, f0);
        stfs(ctx, sp + RC_STK_SCALE_Y, f0);
        g_w32(ctx, sp + RC_STK_ANGLE, 0);
        g_w32(ctx, sp + RC_STK_WORD, w542c);
        g_w32(ctx, sp + RC_STK_SPRITE, T);
        g_w32(ctx, sp + RC_STK_COLOR, 0xFFFFFFFFu);
        guest_call(ctx, K_Fog_Disable);
        /* outer sprite: table position plus its s16 offsets, drawn src-alpha with the alpha float packed into the colour */
        const u32 pos = COMPASS_POS_TABLE + (mode << 4);
        const u32 bias = COMPASS_BIAS;
        const f64 ox = bias_mem(ctx, sp + RC_STK_TMP0, (u32)g_s16(ctx, T + COMPASS_SPR_OUTER_X), bias);
        const f64 oy = bias_mem(ctx, sp + RC_STK_TMP1, (u32)g_s16(ctx, T + COMPASS_SPR_OUTER_Y), bias);
        stfs(ctx, sp + RC_STK_X, fadds(lfs(ctx, pos + COMPASS_OUTER_X), ox));
        stfs(ctx, sp + RC_STK_Y, fadds(lfs(ctx, pos + COMPASS_OUTER_Y), oy));
        guest_call(ctx, K_Nj_SetBlendSrcAlpha);
        const f64 fa = lfs(ctx, self + RADAR_COMPASS_ALPHA);
        const u32 alpha = ctiwz(ctx, fa, sp + RC_STK_TMP2);
        g_w8(ctx, sp + RC_STK_COLOR + 3, alpha);
        const u32 w = g_u32(ctx, sp + RC_STK_COLOR);
        const u32 rot = (w << 16) | (w >> 16);
        u32 col = w >> 16;
        col = (col & 0x00FFFFFFu) | (rot & 0xFF000000u);
        col = (col & 0xFF00FFFFu) | (rot & 0x00FF0000u);
        setf(ctx, 1, pl(ctx, POOL_F32_0_8));
        guest_call(ctx, K_Ui_DrawRotatingSprite2D, sp + RC_STK_X, 1, col, 0x21);
        /* inner sprite: its own position, the compass angle, default blend */
        const f64 ix = bias_mem(ctx, sp + RC_STK_TMP3, (u32)g_s16(ctx, T + COMPASS_SPR_INNER_X), bias);
        const f64 iy = bias_mem(ctx, sp + RC_STK_TMP4, (u32)g_s16(ctx, T + COMPASS_SPR_INNER_Y), bias);
        stfs(ctx, sp + RC_STK_X, fadds(lfs(ctx, pos + COMPASS_INNER_X), ix));
        stfs(ctx, sp + RC_STK_Y, fadds(lfs(ctx, pos + COMPASS_INNER_Y), iy));
        g_w32(ctx, sp + RC_STK_ANGLE, g_u32(ctx, self + RADAR_COMPASS_ANGLE));
        guest_call(ctx, K_Nj_SetAlphaBlendDefault);
        setf(ctx, 1, pl(ctx, POOL_F32_0_8));
        guest_call(ctx, K_Ui_DrawRotatingSprite2D, sp + RC_STK_X, 0, 0xFFFFFFFFu, 0x21);
        guest_call(ctx, K_Fog_Enable);
    }
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TRaderMapCore_DrawBackdrop(this, mode) (original: 0x801123D4, 57 ins): the dark panel behind the
 * radar: a 4-vertex coloured 2D strip built in the frame from the mode's tables at 0x80455108 (+0xD4 /
 * +0xEC corner pairs, +0x104 the alpha as float -> byte of the colour), drawn src-alpha with fog off. */
void port_TRaderMapCore_DrawBackdrop(CPUState* ctx) {
    enum { FRAME = 0x60 };
    const u32 self = ctx->gpr[3], mode = ctx->gpr[4];
    (void)self;
    const u32 sp = port_frame_enter(ctx, FRAME);
    /* corner (x, y) of the mode plus its size give the quad; the alpha float becomes the colour alpha byte */
    const u32 base = BACKDROP_BASE;
    const f64 fa = lfs(ctx, base + BACKDROP_ALPHA + mode * 4);
    const u32 p = base + BACKDROP_POS + mode * 8, q = base + BACKDROP_SIZE + mode * 8;
    const f64 f3 = lfs(ctx, p), f2 = lfs(ctx, p + 4);
    const u32 alpha = ctiwz(ctx, fa, sp + RB_STK_TMP);
    const f64 f1 = fadds(f3, lfs(ctx, q));
    g_w32(ctx, sp + RB_STK_COLOR, 0);
    const f64 f0 = fadds(f2, lfs(ctx, q + 4));
    g_w32(ctx, sp + RB_STK_DESC, sp + RB_STK_V0_X);
    g_w8(ctx, sp + RB_STK_COLOR + 3, alpha);
    const u32 col = g_u32(ctx, sp + RB_STK_COLOR);
    g_w32(ctx, sp + RB_STK_DESC_COLORS, sp + RB_STK_COLOR0);
    g_w32(ctx, sp + RB_STK_DESC_TEXCOORDS, 0);
    g_w32(ctx, sp + RB_STK_DESC_COUNT, 4);
    stfs(ctx, sp + RB_STK_V0_X, f3);
    stfs(ctx, sp + RB_STK_V0_Y, f2);
    stfs(ctx, sp + RB_STK_V1_X, f1);
    stfs(ctx, sp + RB_STK_V1_Y, f2);
    stfs(ctx, sp + RB_STK_V2_X, f1);
    stfs(ctx, sp + RB_STK_V2_Y, f0);
    stfs(ctx, sp + RB_STK_V3_X, f3);
    stfs(ctx, sp + RB_STK_V3_Y, f0);
    g_w32(ctx, sp + RB_STK_COLOR0, col);
    g_w32(ctx, sp + RB_STK_COLOR1, col);
    g_w32(ctx, sp + RB_STK_COLOR2, col);
    g_w32(ctx, sp + RB_STK_COLOR3, col);
    /* draw the quad as a 4-vertex coloured 2D strip, src-alpha, fog off */
    guest_call(ctx, K_Nj_SetBlendSrcAlpha);
    guest_call(ctx, K_Fog_Disable);
    setf(ctx, 1, pl(ctx, POOL_F32_M10_0));
    guest_call(ctx, K_Gfx_DrawColoredStrip2D, sp + RB_STK_DESC, 4, 0x16);
    guest_call(ctx, K_Fog_Enable);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TRaderMapCore_DrawRevealedAreas(this) (original: 0x80112640, 99 ins): the revealed-area patches of
 * the radar list (r13-0x5450: +0 array of 0x28-byte entries, +4 texture list, +8 count).  Entries with
 * bit 1 of the halfword at +2 clear fade in (+0x1C += pool, clamped to this + 0x1A0) and are drawn as
 * the model at ((+0x24) + 4) with material colour = the fade value (frame +8..+0x14 start from the
 * 0x80455108 colour block). */
void port_TRaderMapCore_DrawRevealedAreas(CPUState* ctx) {
    enum { FRAME = 0x30, RV_STK_COLOR = 0x08 };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    radar_begin(ctx, self, 0x900);
    /* texture list of the area list, frame colour block initialised from the backdrop colours */
    const u32 tl = g_u32(ctx, g_u32(ctx, SD_RADAR_AREA_LIST) + REVEAL_LIST_TEXLIST);
    if (tl != 0) guest_call(ctx, K_Nj_SetTexList, tl);
    for (u32 k = 0; k < 4; k++) g_w32(ctx, sp + RV_STK_COLOR + 4 * k, g_u32(ctx, BACKDROP_BASE + 4 * k));
    u32 e = g_u32(ctx, g_u32(ctx, SD_RADAR_AREA_LIST));
    for (s32 i = 0; i < g_s32(ctx, g_u32(ctx, SD_RADAR_AREA_LIST) + REVEAL_LIST_COUNT); i++, e += REVEAL_STRIDE) {
        /* entries with bit 1 set are skipped; the others fade in up to the radar limit */
        if (g_s16(ctx, e + REVEAL_FLAGS) & 1) continue;
        stfs(ctx, e + REVEAL_FADE, fadds(lfs(ctx, e + REVEAL_FADE), pl(ctx, POOL_F32_0_08)));
        const f64 f0 = lfs(ctx, e + REVEAL_FADE), f1 = lfs(ctx, self + RADAR_FADE_MAX);
        if (f0 > f1) stfs(ctx, e + REVEAL_FADE, f1);
        stfs(ctx, sp + RV_STK_COLOR, lfs(ctx, e + REVEAL_FADE));
        /* material colour = the fade value, then place and draw the entry model */
        guest_call(ctx, K_Nj_SetConstantMaterial, sp + RV_STK_COLOR);
        guest_call(ctx, K_Nj_PushMatrix);
        setf(ctx, 1, lfs(ctx, e + REVEAL_POS));
        setf(ctx, 2, lfs(ctx, e + REVEAL_POS_Y));
        setf(ctx, 3, lfs(ctx, e + REVEAL_POS_Z));
        guest_call(ctx, K_Nj_TranslateM, 0);
        guest_call(ctx, K_Sub_803870F0, 0, g_u32(ctx, e + REVEAL_ROT), g_u32(ctx, e + REVEAL_ROT_Y), g_u32(ctx, e + REVEAL_ROT_Z));
        guest_call(ctx, K_Nj_DrawModel, g_u32(ctx, g_u32(ctx, e + REVEAL_MODEL) + 4));
        guest_call(ctx, K_Nj_PopMatrix);
        guest_call(ctx, K_Nj_SetConstantMaterial, G_GAME_FIGURE_BASE_MATERIAL);
    }
    radar_end(ctx);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TRaderMapCore_Render(this) (original: 0x801127CC, 94 ins): with a radar list (r13-0x5450) and
 * ShouldDraw(this, mode r13-0x543C) true, draws by mode: 0 backdrop + map layers + compass; 1 (full
 * screen) view reset, backdrop, screen shift, layers, view reset, +0x174 = 0, compass, screen shift;
 * 2 backdrop + map layers.  The two r13-0x544C / -0x5448 counters are cleared afterwards (also when
 * ShouldDraw fails). */
void port_TRaderMapCore_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (g_u32(ctx, SD_RADAR_AREA_LIST) == 0) return;
    if (guest_call(ctx, K_TRaderMapCore_ShouldDraw, self, g_u32(ctx, SD_RADAR_MODE)) != 0) {
        const s32 mode = g_s32(ctx, SD_RADAR_MODE);
        if (mode == 1) {
            guest_call(ctx, K_Gx_ResetFullScreenView);
            guest_call(ctx, K_TRaderMapCore_DrawBackdrop, self, g_u32(ctx, SD_RADAR_MODE));
            guest_call(ctx, K_Gx_ApplyScreenShift);
            radar_map_layers(ctx, self);
            guest_call(ctx, K_Gx_ResetFullScreenView);
            g_w32(ctx, self + RADAR_COMPASS_ANGLE, 0);
            guest_call(ctx, K_TRaderMapCore_DrawCompass, self, g_u32(ctx, SD_RADAR_MODE));
            guest_call(ctx, K_Gx_ApplyScreenShift);
        } else if (mode == 0) {
            guest_call(ctx, K_TRaderMapCore_DrawBackdrop, self, (u32)mode);
            radar_map_layers(ctx, self);
            guest_call(ctx, K_TRaderMapCore_DrawCompass, self, g_u32(ctx, SD_RADAR_MODE));
        } else if (mode == 2) {
            guest_call(ctx, K_TRaderMapCore_DrawBackdrop, self, (u32)mode);
            radar_map_layers(ctx, self);
        }
    }
    /* the per-frame counters restart */
    g_w32(ctx, SD_RADAR_COUNTER_544C, 0);
    g_w32(ctx, SD_RADAR_ICON_COUNT, 0);
}

/* PSO3_TRaderMapCore_ShouldDraw(this, mode) (original: 0x80112944, 77 ins): 0 unless r13-0x5434 is set
 * and the radar's player object (+0x184) exists, is not flagged 0x2000000 and (with flag 334 bit 0x100)
 * the mode is 1; 0 when Global bit 0x10 is set without the HUD hidden; clears +0x184 and returns 0 for
 * scene byte 0x804965A8 = 5 or 9; 0 when +0x90 > 0 or when mode 2 and a slot 0..3 player has flag
 * 334 bit 0x100; else whether the radar object is alive in the chain. */
void port_TRaderMapCore_ShouldDraw(CPUState* ctx) {
    const u32 self = ctx->gpr[3], mode = ctx->gpr[4];
    /* switched off, or no followed player: not drawn */
    if (g_s32(ctx, SD_RADAR_ENABLED) == 0) { ctx->gpr[3] = 0; return; }
    u32 p = g_u32(ctx, self + RADAR_PLAYER);
    if (p == 0) { ctx->gpr[3] = 0; return; }
    if (guest_call(ctx, K_TObjPlayer_IsFlag30_2000000, p) != 0) { ctx->gpr[3] = 0; return; }
    p = g_u32(ctx, self + RADAR_PLAYER);
    if (guest_call(ctx, K_TObj_HasFlag334_100, p) != 0 && g_s32(ctx, SD_RADAR_MODE) != 1) { ctx->gpr[3] = 0; return; }
    if (guest_call(ctx, K_Global_TestBit10) != 0 && guest_call(ctx, K_TRaderMapCore_IsHudHidden) == 0) {
        ctx->gpr[3] = 0; return;
    }
    /* scenes 5 and 9 drop the followed player and hide the radar */
    const u32 sc = g_u8(ctx, RADAR_SCENE_BYTE);
    if (sc == 5 || sc == 9) { g_w32(ctx, self + RADAR_PLAYER, 0); ctx->gpr[3] = 0; return; }
    if (g_s32(ctx, self + RADAR_TEXHOLDER) > 0) { ctx->gpr[3] = 0; return; }
    /* in mode 2 a slot 0..3 player with flag 334 bit 0x100 hides it */
    for (u32 i = 0; (s32)i < 4; i++) {
        const u32 pl_ = guest_call(ctx, K_TObjPlayer_GetBySlot, i);
        if (pl_ != 0 && guest_call(ctx, K_TObj_HasFlag334_100, pl_) != 0 && (s32)mode == 2) {
            ctx->gpr[3] = 0; return;
        }
    }
    /* finally: is the radar object itself alive */
    ctx->gpr[3] = guest_call(ctx, K_TObject_IsAliveChain, self) != 0 ? 1 : 0;
}

/* scene model lists: animated nodes (0x20 bytes: +0 model, +4 motion, +0xC frame float, +0x1C flags) at scene +0x24,
 * count +0x2C; static nodes (0x10 bytes: +0 model reference, +0xC flags) at scene +0x20, count +0x28 */
enum { ANODE_MODEL = 0x00, ANODE_MOTION = 0x04, ANODE_FRAME = 0x0C, ANODE_FLAGS = 0x1C, ANODE_STRIDE = 0x20 };
enum { SNODE_MODEL = 0x00, SNODE_FLAGS = 0x0C, SNODE_STRIDE = 0x10 };
/* model reference record: +4 effect slot, +8 its argument, +0xE its byte, +0xF the tev-dispatch argument */
enum { MODELREF_SLOT = 0x04, MODELREF_ARG = 0x08, MODELREF_BYTE = 0x0E, MODELREF_TEV = 0x0F };
/* node flag bits beyond SCN_*: effect handling */
enum { SCN_EFFECT_TEV = 0x80, SCN_EFFECT = 0x200, SCN_EFFECT_QUEUE = 0x400 };
/* animation script manager (G_GAME_ANIM_SCRIPT_MGR): +0x14 texture list */
enum { ANIMMGR_TEXLIST = 0x14 };
#define SD_SCENE_POSE_CB  G_SD_SCENE_POSE_CB   /* optional pose callback (pose, offset, flags) */
/* frame slots of the two walkers: shadow pose, callback pose; static also the queued draw record */
enum { SC_STK_CB_ANGLE = 0x08, SC_STK_CB_POS = 0x14, SC_STK_SHADOW_ANGLE = 0x20, SC_STK_SHADOW_POS = 0x2C,
       SC_STK_QUEUE_POS = 0x38, SC_STK_QUEUE_ANGLE = 0x44, SC_STK_QUEUE_TEXLIST = 0x50, SC_STK_QUEUE_OBJ = 0x54,
       SC_STK_QUEUE_FIELD = 0x58, SC_STK_QUEUE_TEV = 0x5A };

/* PSO3_TScene_DrawAnimatedModels(this, scene, onlyFlagged) (original: 0x8011D6BC, 177 ins): draws the
 * scene's animated model list (scene +0x24 array of 0x20-byte nodes, count +0x2C).  A node is skipped
 * unless it has a model (+0) and a motion (+4), passes the optional "flag 0x10000" filter and the mode
 * filter (r13-0x5380: 1 needs flag 0x100, 0 needs it clear).  Flags (+0x1C): 1 fog off, 2 render flag,
 * 0x10 spot shadow projection, 0x200 effect slot dispatch (with Gx_DisableIndirect afterwards).  Drawn with
 * DrawMotion (or DrawObject when the stubbed-mode flag is 1).  A pose callback (r13-0x5374) is invoked
 * with (pose, offset, flags) when set; a node callback (r13-0x5370) at the end. */
void port_TScene_DrawAnimatedModels(CPUState* ctx) {
    enum { FRAME = 0x60 };
    const u32 self = ctx->gpr[3], scene = ctx->gpr[4], only = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, FRAME);
    /* walk the animated nodes */
    u32 node = g_u32(ctx, scene + SCENE_ANIM_NODES);
    for (s32 i = 0; i < g_s32(ctx, scene + SCENE_ANIM_COUNT); i++, node += ANODE_STRIDE) {
        const u32 fa = node + ANODE_FLAGS;
        /* skip nodes without model or motion and those the filters reject */
        if (!scene_node_passes(ctx, fa, (s32)only)) continue;
        if (g_u32(ctx, node) == 0) continue;
        if (g_u32(ctx, node + ANODE_MOTION) == 0) continue;
        if (!scene_node_mode_ok(ctx, fa)) continue;
        /* per-node render state from the flags: fog off, render flag */
        if (g_u32(ctx, fa) & SCN_FOG) guest_call(ctx, K_Fog_Disable);
        if (g_u32(ctx, fa) & SCN_FLAG2) g_w32(ctx, G_NJ_RENDER_MODE, g_u32(ctx, G_NJ_RENDER_MODE) | 1);
        const u32 obj = guest_call(ctx, K_Object_GetIndirect, self, node);
        /* spot shadow projection from the node pose */
        if (g_u32(ctx, fa) & SCN_SHADOW) {
            scene_object_pose(ctx, obj, scene, sp + SC_STK_SHADOW_POS, sp + SC_STK_SHADOW_ANGLE);
            guest_call(ctx, K_Shadow_SetupSpotProjection, sp + SC_STK_SHADOW_POS, sp + SC_STK_SHADOW_ANGLE);
        }
        /* optional pose callback */
        if (g_u32(ctx, SD_SCENE_POSE_CB) != 0) {
            scene_object_pose(ctx, obj, scene, sp + SC_STK_CB_POS, sp + SC_STK_CB_ANGLE);
            guest_call(ctx, g_u32(ctx, SD_SCENE_POSE_CB), sp + SC_STK_CB_POS, sp + SC_STK_CB_ANGLE, g_u32(ctx, fa));
        }
        /* effect nodes: dispatch the effect slot around the motion draw */
        if (g_u32(ctx, fa) & SCN_EFFECT) {
            const u32 m = g_u32(ctx, node);
            if (m != 0) {
                const u32 slot = g_u32(ctx, m + MODELREF_SLOT);
                if (slot != 0) {
                    guest_call(ctx, K_EffSlot_DispatchViaThunk, slot, g_u32(ctx, m + MODELREF_ARG), g_u8(ctx, m + MODELREF_BYTE), 0);
                    guest_call(ctx, K_Nj_SetTexList, g_u32(ctx, g_u32(ctx, G_GAME_ANIM_SCRIPT_MGR) + ANIMMGR_TEXLIST));
                    guest_call(ctx, K_Sub_8038B504, g_u32(ctx, g_u32(ctx, G_GAME_ANIM_SCRIPT_MGR) + 4));
                    setf(ctx, 1, lfs(ctx, node + ANODE_FRAME));
                    guest_call(ctx, K_Nj_DrawMotion, obj, g_u32(ctx, node + ANODE_MOTION));
                    guest_call(ctx, K_Gx_DisableIndirect_b, slot, 0);
                }
            }
        /* plain nodes: object only in the stubbed mode, otherwise the motion at the node frame */
        } else if (guest_call(ctx, K_Mode_StubbedModeFlag) == 1) {
            guest_call(ctx, K_Sub_8038B504, g_u32(ctx, g_u32(ctx, G_GAME_ANIM_SCRIPT_MGR) + 4));
            guest_call(ctx, K_Nj_DrawObject, obj);
        } else {
            guest_call(ctx, K_Sub_8038B504, g_u32(ctx, g_u32(ctx, G_GAME_ANIM_SCRIPT_MGR) + 4));
            setf(ctx, 1, lfs(ctx, node + ANODE_FRAME));
            guest_call(ctx, K_Nj_DrawMotion, obj, g_u32(ctx, node + ANODE_MOTION));
        }
        scene_node_end(ctx, fa);
    }
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TScene_DrawStaticModels(this, scene, onlyFlagged) (original: 0x8011D980, 226 ins): as the animated
 * walker for the scene's static list (scene +0x20 array of 0x10-byte nodes, count +0x28, flags at +0xC,
 * object pointer through GetPtrOrDoubleDeref).  Flag 0x200 selects the effect paths: 0x80 = tev-dispatch
 * thunk (arg = model byte +0xF or -1) around the object draw; 0x400 = queue the draw in the model draw
 * queue (a 0x24-byte record built at frame +0x38 when the AdDrawLineCtrl instance answers 1); else the
 * effect-slot dispatch around the draw.  Without 0x200 the object is drawn plain. */
void port_TScene_DrawStaticModels(CPUState* ctx) {
    enum { FRAME = 0x80 };
    const u32 self = ctx->gpr[3], scene = ctx->gpr[4], only = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, FRAME);
    /* walk the static nodes */
    u32 node = g_u32(ctx, scene + SCENE_STATIC_NODES);
    for (s32 i = 0; i < g_s32(ctx, scene + SCENE_STATIC_COUNT); i++, node += SNODE_STRIDE) {
        const u32 fa = node + SNODE_FLAGS;
        /* skip nodes without model and those the filters reject */
        if (!scene_node_passes(ctx, fa, (s32)only)) continue;
        if (g_u32(ctx, node) == 0) continue;
        if (!scene_node_mode_ok(ctx, fa)) continue;
        /* per-node render state from the flags: fog off, render flag */
        if (g_u32(ctx, fa) & SCN_FOG) guest_call(ctx, K_Fog_Disable);
        if (g_u32(ctx, fa) & SCN_FLAG2) g_w32(ctx, G_NJ_RENDER_MODE, g_u32(ctx, G_NJ_RENDER_MODE) | 1);
        /* spot shadow projection from the object pose */
        if (g_u32(ctx, fa) & SCN_SHADOW) {
            const u32 o = guest_call(ctx, K_GetPtrOrDoubleDeref, self, node);
            if (o != 0) {
                scene_object_pose(ctx, o, scene, sp + SC_STK_SHADOW_POS, sp + SC_STK_SHADOW_ANGLE);
                guest_call(ctx, K_Shadow_SetupSpotProjection, sp + SC_STK_SHADOW_POS, sp + SC_STK_SHADOW_ANGLE);
            }
        }
        /* the object to draw, and the optional pose callback */
        const u32 obj = guest_call(ctx, K_GetPtrOrDoubleDeref, self, node);
        if (g_u32(ctx, SD_SCENE_POSE_CB) != 0) {
            scene_object_pose(ctx, obj, scene, sp + SC_STK_CB_POS, sp + SC_STK_CB_ANGLE);
            guest_call(ctx, g_u32(ctx, SD_SCENE_POSE_CB), sp + SC_STK_CB_POS, sp + SC_STK_CB_ANGLE, g_u32(ctx, fa));
        }
        const u32 fl = g_u32(ctx, fa);
        /* effect nodes: 0x80 tev dispatch, 0x400 queued draw, otherwise effect slot dispatch; plain nodes are just drawn */
        if (fl & SCN_EFFECT) {
            if (fl & SCN_EFFECT_TEV) {
                const u32 m = g_u32(ctx, node);
                guest_call(ctx, K_TEffectDispatcher_Dispatch_Thunk, m != 0 ? g_u8(ctx, m + MODELREF_TEV) : 0xFFFFFFFFu);
                guest_call(ctx, K_Nj_SetTexList, g_u32(ctx, g_u32(ctx, G_GAME_ANIM_SCRIPT_MGR) + ANIMMGR_TEXLIST));
                guest_call(ctx, K_Sub_8038B504, g_u32(ctx, g_u32(ctx, G_GAME_ANIM_SCRIPT_MGR) + 4));
                guest_call(ctx, K_Nj_DrawObject, obj);
                guest_call(ctx, K_Sub_8019208C);
            } else if (fl & SCN_EFFECT_QUEUE) {
                const u32 m = g_u32(ctx, node);
                if (m != 0 && guest_call(ctx, K_TAdDrawLineCtrl_GetInstance) == 1) {
                    stfs(ctx, sp + SC_STK_QUEUE_POS, lfs(ctx, obj + NJ_OBJ_POS));
                    stfs(ctx, sp + SC_STK_QUEUE_POS + 4, lfs(ctx, obj + NJ_OBJ_POS_Y));
                    stfs(ctx, sp + SC_STK_QUEUE_POS + 8, lfs(ctx, obj + NJ_OBJ_POS_Z));
                    guest_call(ctx, K_Nj_Vec3_Add, sp + SC_STK_QUEUE_POS, scene + SCENE_POS_OFFSET);
                    g_w32(ctx, sp + SC_STK_QUEUE_ANGLE, g_u32(ctx, obj + NJ_OBJ_ANGLE) + g_u32(ctx, scene + SCENE_ANGLE_OFFSET));
                    g_w32(ctx, sp + SC_STK_QUEUE_ANGLE + 4, g_u32(ctx, obj + NJ_OBJ_ANGLE_Y) + g_u32(ctx, scene + SCENE_ANGLE_OFFSET_Y));
                    g_w32(ctx, sp + SC_STK_QUEUE_ANGLE + 8, g_u32(ctx, obj + NJ_OBJ_ANGLE_Z) + g_u32(ctx, scene + SCENE_ANGLE_OFFSET_Z));
                    const u32 tab = g_u32(ctx, G_GAME_ANIM_SCRIPT_MGR);
                    g_w32(ctx, sp + SC_STK_QUEUE_TEXLIST, g_u32(ctx, tab + ANIMMGR_TEXLIST));
                    g_w32(ctx, sp + SC_STK_QUEUE_OBJ, obj);
                    g_w16(ctx, sp + SC_STK_QUEUE_FIELD, g_u32(ctx, tab + 4));
                    g_w8(ctx, sp + SC_STK_QUEUE_TEV, g_u8(ctx, m + MODELREF_TEV));
                    guest_call(ctx, K_ModelDrawQueue_Push, sp + SC_STK_QUEUE_POS);
                }
            } else {
                const u32 m = g_u32(ctx, node);
                if (m != 0) {
                    const u32 slot = g_u32(ctx, m + MODELREF_SLOT);
                    if (slot != 0) {
                        guest_call(ctx, K_EffSlot_DispatchViaThunk, slot, g_u32(ctx, m + MODELREF_ARG), g_u8(ctx, m + MODELREF_BYTE), 0);
                        guest_call(ctx, K_Nj_SetTexList, g_u32(ctx, g_u32(ctx, G_GAME_ANIM_SCRIPT_MGR) + ANIMMGR_TEXLIST));
                        guest_call(ctx, K_Sub_8038B504, g_u32(ctx, g_u32(ctx, G_GAME_ANIM_SCRIPT_MGR) + 4));
                        guest_call(ctx, K_Nj_DrawObject, obj);
                        guest_call(ctx, K_Gx_DisableIndirect_b, slot, 0);
                    }
                }
            }
        } else {
            guest_call(ctx, K_Sub_8038B504, g_u32(ctx, g_u32(ctx, G_GAME_ANIM_SCRIPT_MGR) + 4));
            guest_call(ctx, K_Nj_DrawObject, obj);
        }
        scene_node_end(ctx, fa);
    }
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TObjMotion_DrawWithCallback(obj) (original: 0x800A0608): only with a matrix buffer at
 * obj +0xE0: GAME_MOTION_MTX_OUT = it, and the motion drawn with PSO3_Nj_GetMatrix_Thunk as the
 * motion callback (each node's matrix copied out in turn) - the blended pair only when flag 0x400
 * is clear; then Nj_SetMotionCallback(0) and Nj_SetBlendSrcAlpha */
void port_TObjMotion_DrawWithCallback(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    const u32 s31 = frame31(ctx, obj);
    const u32 out = rd(ctx, obj + MOTION_MTX_BUF);
    ctx->gpr[0] = out;
    /* with a matrix buffer: each node matrix is copied out through the motion callback while the motion is drawn */
    if (out) {
        mem_write32(ctx, GAME_MOTION_MTX_OUT, out);
        guest_call(ctx, PSO3_Nj_SetMotionCallback, PSO3_Nj_GetMatrix_Thunk);
        const u32 fl = rd(ctx, obj + MOTION_FLAGS);
        lfs1(ctx, obj + MOTION_FRAME);
        if ((fl & MOTION_FLAG_BLENDING) && !(fl & MOTION_FLAG_NO_BLEND_DRAW))
            guest_call(ctx, NJ_FN_DRAW_MOTION_BLEND_ENVMAP, rd(ctx, obj + MOTION_TREE), obj + MOTION_BLEND_OLD);
        else
            guest_call(ctx, PSO3_Nj_DrawMotionEnvMap, rd(ctx, obj + MOTION_TREE), rd(ctx, obj + MOTION_DATA));
        /* callback off, blend back to src-alpha */
        guest_call(ctx, PSO3_Nj_SetMotionCallback, 0);
        guest_call(ctx, PSO3_Nj_SetBlendSrcAlpha);
    }
    leave31(ctx, s31);
}

/* PSO3_TObjMotion_DrawSkinned(obj) (original: 0x800A0704): the same between the two empty hooks
 * PSO3_Stub_Nop_EF() and PSO3_Stub_Nop_EG(obj +0) */
void port_TObjMotion_DrawSkinned(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    const u32 s31 = frame31(ctx, obj);
    /* alternate rotation interpolation on around the env-mapped motion draw */
    guest_call(ctx, PSO3_Nj_MotionRotAltInterpOn);
    guest_call(ctx, PSO3_Stub_Nop_EF);
    draw_motion_envmap(ctx, obj, rd(ctx, NJ_ENVMAP_MOTION_HOOK), true);
    guest_call(ctx, PSO3_Nj_SetBlendSrcAlpha);
    guest_call(ctx, PSO3_Stub_Nop_EG, rd(ctx, obj));
    guest_call(ctx, PSO3_Nj_MotionRotAltInterpOff);
    leave31(ctx, s31);
}

/* TObjKazariGeyserMizu: "seen" word +0xB8; frame slots: projected position (x, y), the saved r31 */
enum { GEYSER_SEEN = 0xB8, GEYSER_STK_POS = 0x08, GEYSER_STK_POS_Y = 0x0C, GEYSER_STK_SAVED_R31 = 0x1C };
/* screen box limits (pool floats): x in (-30, 660), y in (-30, 520) */
enum { POOL_F32_660_0 = 0x3CB0, POOL_F32_M30_0 = 0x3CAC, POOL_F32_520_0 = 0x3CA8 };

/* PSO3_TObjKazariGeyserMizu_Render(g) (original: 0x802793A4): marks the geyser seen (+0xB8 = 1) when
 * its position (+0x38) projects in front of the camera inside the screen box x in (r2-0x3CAC,
 * r2-0x3CB0), y in (r2-0x3CAC, r2-0x3CA8) */
void port_TObjKazariGeyserMizu_Render(CPUState* ctx) {
    const u32 g = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x20);
    mem_write32(ctx, f + GEYSER_STK_SAVED_R31, ctx->gpr[31]);
    const u32 s31 = ctx->gpr[31];
    ctx->gpr[31] = g;
    /* project the geyser position; inside the screen box and in front of the camera it counts as seen */
    if (guest_call(ctx, PSO3_TObject_IsAliveChain, g) != 0) {
        guest_call(ctx, PSO3_Vec3_Copy, f + GEYSER_STK_POS, g + FOBJ_POS);
        if (guest_call(ctx, PSO3_Camera_ProjectAndTestFront, f + GEYSER_STK_POS) != 0) {
            R_LFS(1, f + GEYSER_STK_POS); R_LFS(0, GUEST_R2 - POOL_F32_660_0);
            if (ctx->fpr[1] < ctx->fpr[0]) {
                R_LFS(0, GUEST_R2 - POOL_F32_M30_0);
                if (ctx->fpr[1] > ctx->fpr[0]) {
                    R_LFS(1, f + GEYSER_STK_POS_Y);
                    if (ctx->fpr[1] > ctx->fpr[0]) {
                        R_LFS(0, GUEST_R2 - POOL_F32_520_0);
                        if (ctx->fpr[1] < ctx->fpr[0]) mem_write32(ctx, g + GEYSER_SEEN, 1);
                    }
                }
            }
        }
    }
    ctx->gpr[31] = s31;
    port_frame_leave(ctx, 0x20);
}

/* ---- the object motion player ---- */

/* PSO3_TObjMotion_TestFlagB0(m, mask) (original: 0x800A0A68): 1 when any of `mask` is set in +0xB0 */
void port_TObjMotion_TestFlagB0(CPUState* ctx) {
    ctx->gpr[3] = (rd(ctx, ctx->gpr[3] + MOTION_FLAGS) & ctx->gpr[4]) ? 1 : 0;
}

/* PSO3_TObjMotion_ClearFlagsB0(m, mask) (original: 0x80042A50): `mask` cleared in +0xB0 */
void port_TObjMotion_ClearFlagsB0(CPUState* ctx) {
    const u32 m = ctx->gpr[3];
    mem_write32(ctx, m + MOTION_FLAGS, rd(ctx, m + MOTION_FLAGS) & ~ctx->gpr[4]);
}

/* PSO3_TObjMotion_GetMotionPtr(m, i) (original: 0x800A0244): entry (s16) i's motion data */
void port_TObjMotion_GetMotionPtr(CPUState* ctx) {
    ctx->gpr[3] = motion_data(ctx, ctx->gpr[3], (u32)(s32)(s16)ctx->gpr[4]);
}

/* PSO3_TObjMotion_CacheMotionPtr(m, i) (original: 0x800A021C): +0xF8 = entry i's motion data */
void port_TObjMotion_CacheMotionPtr(CPUState* ctx) {
    mem_write32(ctx, ctx->gpr[3] + MOTION_DATA, motion_data(ctx, ctx->gpr[3], ctx->gpr[4]));
}

/* PSO3_TObjMotion_SetMotionFlag80(m) (original: 0x800A0A54): the current motion's +0xA (u16) bit 0x80 */
void port_TObjMotion_SetMotionFlag80(CPUState* ctx) {
    const u32 d = rd(ctx, ctx->gpr[3] + MOTION_DATA);
    mem_write16(ctx, d + MOTIONDATA_FLAGS, mem_read16(ctx, d + MOTIONDATA_FLAGS) | 0x80);
}

/* PSO3_TObjMotion_BeginMotion(m, id) (original: 0x800A0804): motion `id` started (+0xBA = id after).
 * Flag 0x10 cleared, +0xB4 = the entry's flags. Immediately (motion flags 1 / 0x80, entry flag
 * 0x80000000, or the previous entry's 0x40000000): data cached, mode (+0xF4) and length (+0xC4) taken,
 * rate (+0xC8) = +0xD0 once after flag 0x100 else the entry's; a resumed motion (0x80) continues at
 * +0xEC (wrapped), else from r2-0x6E08. Otherwise a blend (mode 4): the old motion (+0xE4) and frame
 * (+0xEC) kept, the new one (+0xE8) from the start, its mode in +0xF6, rate +0xD4 once after 0x200 else
 * +0xCC. Entry flag 0x20000000 marks the motion data (SetMotionFlag80) */
void port_TObjMotion_BeginMotion(CPUState* ctx) {
    const u32 m = ctx->gpr[3], id = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x20);
    u32 s[3];
    stmw(ctx, f + 0x14, 29, s);
    ctx->gpr[29] = m; ctx->gpr[30] = id;
    /* clear flag 0x10, take the entry flags; decide whether the motion starts now or blends */
    const u32 i = (u32)(s32)(s16)id;
    mem_write32(ctx, m + MOTION_FLAGS, rd(ctx, m + MOTION_FLAGS) & ~0x10u);
    const u32 e = motion_entry(ctx, m, i);
    ctx->gpr[31] = e;
    mem_write32(ctx, m + MOTION_PLAYING_FLAGS, rd(ctx, e + MOTION_ENTRY_FLAGS));
    const u32 b0 = rd(ctx, m + MOTION_FLAGS);
    const int now = (b0 & 1) || (b0 & MOTION_FLAG_RESUME) || (rd(ctx, m + MOTION_PLAYING_FLAGS) & MOTION_ENTRY_NOW)
        || (rd(ctx, motion_entry(ctx, m, (u32)(s32)(s16)mem_read16(ctx, m + MOTION_CURRENT)) + MOTION_ENTRY_FLAGS) & MOTION_ENTRY_NEXT_NOW);
    /* start now: cache the data, rate (the once-only one after flag 0x100), mode and length; resume at the old frame or restart */
    if (now) {
        mem_write32(ctx, m + MOTION_FLAGS, rd(ctx, m + MOTION_FLAGS) & ~MOTION_FLAG_BLENDING);
        guest_call(ctx, PSO3_TObjMotion_CacheMotionPtr, m, i);
        if (guest_call(ctx, PSO3_TObjMotion_TestFlagB0, m, MOTION_FLAG_RATE_ONCE) != 0) {
            guest_call(ctx, PSO3_TObjMotion_ClearFlagsB0, m, MOTION_FLAG_RATE_ONCE);
            R_LFS(0, m + MOTION_RATE_NEXT); R_STFS(0, m + MOTION_RATE);
        } else { R_LFS(0, e + MOTION_ENTRY_RATE); R_STFS(0, m + MOTION_RATE); }
        mem_write16(ctx, m + MOTION_MODE, mem_read16(ctx, e + MOTION_ENTRY_MODE));
        motion_length(ctx, m, f);
        if (rd(ctx, m + MOTION_PLAYING_FLAGS) & MOTION_ENTRY_MARK_DATA) guest_call(ctx, PSO3_TObjMotion_SetMotionFlag80, m);
        const u32 b = rd(ctx, m + MOTION_FLAGS);
        if (b & MOTION_FLAG_RESUME) {
            mem_write32(ctx, m + MOTION_FLAGS, b & ~MOTION_FLAG_RESUME);
            R_LFS(0, GUEST_R2 - POOL_MOTION_1_0);
            R_LFS(1, m + MOTION_BLEND_OLD_FRAME); R_STFS(1, m + MOTION_FRAME);
            R_LFS(1, m + MOTION_FRAME); R_LFS(2, m + MOTION_LENGTH);
            R_FADDS(0, 0, 1);
            if (ctx->fpr[0] >= ctx->fpr[2]) { R_FSUBS(0, 1, 2); R_STFS(0, m + MOTION_FRAME); }
        } else { R_LFS(0, GUEST_R2 - POOL_MOTION_0_0); R_STFS(0, m + MOTION_FRAME); }
    /* blend (mode 4): keep the old motion and frame, start the new one from 0 at the blend rate */
    } else {
        R_LFS(0, m + MOTION_LENGTH); R_LFS(1, GUEST_R2 - POOL_MOTION_1_0); R_LFS(2, m + MOTION_FRAME);
        R_FSUBS(0, 0, 1);
        if (ctx->fpr[2] >= ctx->fpr[0]) { R_FSUBS(0, 2, 1); R_STFS(0, m + MOTION_FRAME); }
        mem_write16(ctx, m + MOTION_MODE, MOTION_MODE_BLEND);
        mem_write32(ctx, m + MOTION_FLAGS, rd(ctx, m + MOTION_FLAGS) | 6);
        mem_write32(ctx, m + MOTION_BLEND_OLD, rd(ctx, m + MOTION_DATA));
        R_LFS(0, m + MOTION_FRAME); R_STFS(0, m + MOTION_BLEND_OLD_FRAME);
        mem_write16(ctx, m + MOTION_PREVIOUS, mem_read16(ctx, m + MOTION_CURRENT));
        guest_call(ctx, PSO3_TObjMotion_CacheMotionPtr, m, i);
        mem_write32(ctx, m + MOTION_BLEND_NEW, rd(ctx, m + MOTION_DATA));
        R_LFS(0, GUEST_R2 - POOL_MOTION_0_0);
        R_STFS(0, m + MOTION_BLEND_NEW_FRAME);
        mem_write16(ctx, m + MOTION_BLEND_MODE, mem_read16(ctx, e + MOTION_ENTRY_MODE));
        R_STFS(0, m + MOTION_FRAME);
        motion_length(ctx, m, f);
        if (guest_call(ctx, PSO3_TObjMotion_TestFlagB0, m, MOTION_FLAG_BLEND_RATE_ONCE) != 0) {
            guest_call(ctx, PSO3_TObjMotion_ClearFlagsB0, m, MOTION_FLAG_BLEND_RATE_ONCE);
            R_LFS(0, m + MOTION_BLEND_RATE_NEXT); R_STFS(0, m + MOTION_RATE);
        } else { R_LFS(0, m + MOTION_BLEND_RATE); R_STFS(0, m + MOTION_RATE); }
        if (rd(ctx, m + MOTION_PLAYING_FLAGS) & MOTION_ENTRY_MARK_DATA) guest_call(ctx, PSO3_TObjMotion_SetMotionFlag80, m);
    }
    /* the entry is now the current one */
    mem_write16(ctx, m + MOTION_CURRENT, (u16)id);
    lmw(ctx, 29, s);
    port_frame_leave(ctx, 0x20);
}

/* PSO3_TObjMotion_AdvanceMotion(m) (original: 0x800A0BAC): unless frozen (+0xB0 bit 0x40), the frame
 * (+0xC0) advanced by the rate (+0xC8), flags 0x82A cleared, a pending motion (+0xB8 != +0xBA) begun
 * (wrapped first); then by mode (+0xF4): 1 loop at the length (+0xC4), the rate from +0xD0 once after
 * flag 0x100; 2 at the end (length - r2-0x6E04) chain to the entry's next (+2) when it has data (flag
 * 0x800), else loop; 3 at the end switch to mode 5 (flags 0x30, rate r2-0x6E08); 4 (blend) after
 * r2-0x6E04 frames back to the pending mode (+0xF6) with flag 4 off and 8 on; 5 keeps stepping back */
void port_TObjMotion_AdvanceMotion(CPUState* ctx) {
    const u32 m = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x20);
    port_save_fpr(ctx, f + 0x10, 31);
    const f64 s31f = ctx->fpr[31];
    mem_write32(ctx, f + 0xC, ctx->gpr[31]);
    const u32 s31 = ctx->gpr[31];
    ctx->gpr[31] = m;
    /* unless frozen: step the frame by the rate and clear the per-update flags */
    if ((rd(ctx, m + MOTION_FLAGS) & MOTION_FLAG_FROZEN) == 0) {
        R_LFS(2, m + MOTION_FRAME); R_LFS(1, m + MOTION_RATE); R_LFS(0, GUEST_R2 - POOL_MOTION_1_0);
        R_FADDS(1, 2, 1); R_STFS(1, m + MOTION_FRAME);
        mem_write32(ctx, m + MOTION_FLAGS, rd(ctx, m + MOTION_FLAGS) & ~MOTION_FLAGS_PER_UPDATE);
        R_LFS(1, m + MOTION_LENGTH);
        R_FSUBS(31, 1, 0);
        /* a pending motion (+0xB8 differs from the current one) is begun, the frame wrapped first */
        if ((s16)mem_read16(ctx, m + MOTION_PENDING) != (s16)mem_read16(ctx, m + MOTION_CURRENT)) {
            R_LFS(1, m + MOTION_FRAME); R_LFS(0, m + MOTION_LENGTH);
            if (ctx->fpr[1] >= ctx->fpr[0]) { R_LFS(0, m + MOTION_RATE); R_FSUBS(0, 1, 0); R_STFS(0, m + MOTION_FRAME); }
            guest_call(ctx, PSO3_TObjMotion_BeginMotion, m, (u32)(s32)(s16)mem_read16(ctx, m + MOTION_PENDING));
        }
        /* by playback mode */
        switch ((s16)mem_read16(ctx, m + MOTION_MODE)) {
        /* loop: wrap at the length */
        case MOTION_MODE_LOOP:
            R_LFS(0, m + MOTION_FRAME); R_LFS(1, m + MOTION_LENGTH);
            if (ctx->fpr[0] >= ctx->fpr[1]) {
                R_FSUBS(0, 0, 1); R_STFS(0, m + MOTION_FRAME);
                if (guest_call(ctx, PSO3_TObjMotion_TestFlagB0, m, MOTION_FLAG_RATE_ONCE) != 0) { R_LFS(0, m + MOTION_RATE_NEXT); R_STFS(0, m + MOTION_RATE); }
            }
            break;
        /* once: at the end chain to the entry's next motion when it has data, else loop */
        case MOTION_MODE_ONCE:
            R_LFS(0, m + MOTION_FRAME);
            if (ctx->fpr[0] >= ctx->fpr[31]) {
                const u32 b8 = (u32)(s32)(s16)mem_read16(ctx, m + MOTION_PENDING);
                if (guest_call(ctx, PSO3_TObjMotion_GetMotionPtr, m, (u32)(s32)(s16)mem_read16(ctx, motion_entry(ctx, m, b8) + MOTION_ENTRY_NEXT)) == 0) {
                    R_LFS(1, m + MOTION_FRAME); R_LFS(0, m + MOTION_LENGTH); R_FSUBS(0, 1, 0); R_STFS(0, m + MOTION_FRAME);
                } else {
                    const u32 b8b = (u32)(s32)(s16)mem_read16(ctx, m + MOTION_PENDING);
                    mem_write16(ctx, m + MOTION_PENDING, mem_read16(ctx, motion_entry(ctx, m, b8b) + MOTION_ENTRY_NEXT));
                    guest_call(ctx, PSO3_TObjMotion_BeginMotion, m, (u32)(s32)(s16)mem_read16(ctx, m + MOTION_PENDING));
                    mem_write32(ctx, m + MOTION_FLAGS, rd(ctx, m + MOTION_FLAGS) | 0x800);
                }
            }
            break;
        /* hold: at the end go to the reverse mode (rate 0.0) */
        case MOTION_MODE_HOLD:
            R_LFS(0, m + MOTION_FRAME);
            if (ctx->fpr[0] >= ctx->fpr[31]) {
                R_LFS(0, GUEST_R2 - POOL_MOTION_0_0);
                mem_write16(ctx, m + MOTION_MODE, MOTION_MODE_REVERSE);
                R_LFS(2, m + MOTION_FRAME); R_LFS(1, m + MOTION_RATE);
                R_FSUBS(1, 2, 1); R_STFS(1, m + MOTION_FRAME); R_STFS(0, m + MOTION_RATE);
                mem_write32(ctx, m + MOTION_FLAGS, rd(ctx, m + MOTION_FLAGS) | 0x30);
            }
            break;
        /* blend: after one frame return to the pending mode with the blend flag off and flag 8 on */
        case MOTION_MODE_BLEND:
            R_LFS(1, m + MOTION_FRAME); R_LFS(0, GUEST_R2 - POOL_MOTION_1_0);
            if (ctx->fpr[1] >= ctx->fpr[0]) {
                R_LFS(0, GUEST_R2 - POOL_MOTION_0_0); R_STFS(0, m + MOTION_FRAME);
                if (guest_call(ctx, PSO3_TObjMotion_TestFlagB0, m, MOTION_FLAG_RATE_ONCE) != 0) {
                    guest_call(ctx, PSO3_TObjMotion_ClearFlagsB0, m, MOTION_FLAG_RATE_ONCE);
                    R_LFS(0, m + MOTION_RATE_NEXT); R_STFS(0, m + MOTION_RATE);
                } else {
                    R_LFS(0, motion_entry(ctx, m, (u32)(s32)(s16)mem_read16(ctx, m + MOTION_PENDING)) + MOTION_ENTRY_RATE); R_STFS(0, m + MOTION_RATE);
                }
                mem_write16(ctx, m + MOTION_MODE, mem_read16(ctx, m + MOTION_BLEND_MODE));
                mem_write32(ctx, m + MOTION_FLAGS, rd(ctx, m + MOTION_FLAGS) & ~MOTION_FLAG_BLENDING);
                mem_write32(ctx, m + MOTION_FLAGS, rd(ctx, m + MOTION_FLAGS) | 8);
            }
            break;
        /* reverse: keep stepping back */
        case MOTION_MODE_REVERSE:
            R_LFS(1, m + MOTION_FRAME); R_LFS(0, m + MOTION_RATE); R_FSUBS(0, 1, 0); R_STFS(0, m + MOTION_FRAME);
            break;
        default: break;
        }
    }
    ctx->ps1[31] = g_f32(ctx, f + 0x1C); ctx->fpr[31] = s31f;
    ctx->gpr[31] = s31;
    port_frame_leave(ctx, 0x20);
}

/* TIconList (the battle HUD icon list) fields: sprite +0x4C, colour +0x54 (RGBA bytes), tint +0x58, tick +0x1A0;
 * ten icon slots from +0xD8 (0x14 bytes: object, then the eased x, y, z floats) */
enum { ICONLIST_SPRITE = 0x4C, ICONLIST_COLOR = 0x54, ICONLIST_TINT = 0x58, ICONLIST_TICK = 0x1A0,
       ICONLIST_SLOT_OBJ = 0xD8, ICONLIST_SLOT_X = 0xDC, ICONLIST_SLOT_Y = 0xE0, ICONLIST_SLOT_Z = 0xE4,
       ICONLIST_SLOT_STRIDE = 0x14 };
/* battle player virtuals (vtable at +8): state, "has state bit", "button pressed" */
#define ICON_SPRITE_IN_CARD_BATTLE  0xF1   /* sprite shown in a card battle without a queued player */
#define ICON_TINT_ON                0xFFFFFF
/* frame slots */
enum { ICON_STK_COUNTER_A = 0x08, ICON_STK_COUNTER_B = 0x0C, ICON_STK_TINT = 0x10, ICON_STK_VIEW = 0x20,
       ICON_STK_BIAS = 0x30, ICON_STK_BIAS_LO = 0x34, ICON_STK_SAVED_GPRS = 0x5C, ICON_STK_N_HI = 0x48, ICON_STK_N_LO = 0x4C };
/* pool floats */
enum { POOL_F32_255_0 = 0x3BF0, POOL_ICON_EASE_SNAP = 0x3BEC, POOL_ICON_EASE = 0x3BE8, POOL_ICON_Z = 0x3BF4 };

/* PSO3_TIconList_Update(il) (original: 0x80286388): the frame update (TCAeFrm_Update), tick (+0x1A0)
 * counted. The player is the battle player at GAME_HUD_SEAT (card battle, seat 0..3), else the frame
 * item's (+0x20) object (TObject_CallVf12); none - nothing more. Its view mask resets
 * (BattlePlayer_SetVisibility -1, 0). The sprite (+0x4C) is 0xF1 in a card battle without the seat's
 * queued player (Battle_PlayerQueryIfPresent), else -1 (rebuilt on change); the tint (+0x58) 0xFFFFFF
 * when the seat's flag 0x10 is clear and its animation plays or the player's state (virtual +0x14) is
 * 8, else -1. In a card battle:
 * - the layout (Object_ProcessM) gets the players this one can see: text 0xEC for one, 0xED / 0xEE for
 *   two; none - nothing; an active participant or three - "all" (0xEF, 100) and ruler mask 1;
 * - for the player's 0x20000 state without a queued player: button 0x10 sets ruler mask 1; 0x40 / 0x80
 *   / 0x20 toggle the view of the first ally / first and second opponent; an inactive participant sets
 *   ruler mask 1.
 * Icons 6 / 7 / 8 follow Global_Get4fc4Bit0 / Bit1 / Bit0B; icons 1..5 show while the second battle
 * counter (Battle_GetCounters) is in its range (GAME_ICON_COUNTER_RANGES) and the frame's card has flag
 * 0x2000, without a queued player. Each icon (10 slots of 0x14 from +0xD8) eases (r2-0x3BEC for the
 * first 10 ticks, then r2-0x3BE8) to its place in the row (x GAME_ICON_STEP_X n + GAME_ICON_BASE_X,
 * y GAME_ICON_Y, z r2-0x3BF4), is placed, updated (virtual +0xC) and tinted by +0x54 (RGBA / r2-0x3BF0) */
void port_TIconList_Update(CPUState* ctx) {
    const u32 il = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x80);
    u32 s[9];
    stmw(ctx, f + ICON_STK_SAVED_GPRS, 23, s);
    ctx->gpr[31] = il;
    /* frame update and tick */
    guest_call(ctx, PSO3_TCAeFrm_Update, il);
    mem_write32(ctx, il + ICONLIST_TICK, rd(ctx, il + ICONLIST_TICK) + 1);
    /* the player: the battle player of the HUD seat in a card battle, else the frame item's object; none - nothing to update */
    u32 player = 0;
    if (guest_call(ctx, PSO3_Scene_IsCardBattle) != 0) {
        const s32 seat = (s32)rd(ctx, GAME_HUD_SEAT);
        if (seat < 4 && seat >= 0) player = guest_call(ctx, PSO3_Battle_GetPlayerObj, (u32)seat);
    }
    if (player == 0) player = guest_call(ctx, PSO3_TObject_CallVf12, guest_call(ctx, PSO3_TCFrameItem_Get_20, il), 0xFFFFFFFFu);
    ctx->gpr[29] = player;
    if (player == 0) goto out;
    /* reset the view mask, then sprite and tint from the player's queued / animation state */
    guest_call(ctx, PSO3_BattlePlayer_SetVisibility, player, 0xFFFFFFFFu, 0);
    const u32 queued = guest_call(ctx, PSO3_Battle_PlayerQueryIfPresent,
                                  (u32)(s32)(s16)guest_call(ctx, PSO3_Card_GetSeatIndex, player));
    ctx->gpr[30] = queued;
    const u32 sprite = (guest_call(ctx, PSO3_Scene_IsCardBattle) != 0 && queued == 0) ? ICON_SPRITE_IN_CARD_BATTLE : 0xFFFFFFFFu;
    ctx->gpr[25] = sprite;
    u32 tint = 0xFFFFFFFFu;
    if (guest_call(ctx, PSO3_GameData_TestFlags10_ThunkJ, (u32)(s32)(s16)guest_call(ctx, PSO3_Card_GetSeatIndex, player)) == 0) {
        const u32 sub = guest_call(ctx, PSO3_Obj_GetSub20, guest_call(ctx, PSO3_TCFrameItem_Get_20, il));
        if (guest_call(ctx, PSO3_AnimCtl_IsPlaying, sub, 0xFFFFFFFFu) != 0) tint = ICON_TINT_ON;
        else {
            ctx->gpr[12] = rd(ctx, rd(ctx, player + BATTLEPLAYER_VTABLE) + BP_VSLOT_STATE);
            if (guest_call(ctx, ctx->gpr[12], player) == 8) tint = ICON_TINT_ON;
        }
    }
    mem_write32(ctx, il + ICONLIST_TINT, tint);
    if (rd(ctx, il + ICONLIST_SPRITE) != sprite) {
        mem_write32(ctx, il + ICONLIST_SPRITE, sprite);
        guest_call(ctx, PSO3_TCAeFrm_RebuildSprite, il, 1);
    }
    /* card battle: the layout shows the players this one can see; view buttons toggle them */
    const u32 lay = guest_call(ctx, PSO3_Object_ProcessM, il);
    ctx->gpr[25] = lay;
    if (guest_call(ctx, PSO3_Scene_IsCardBattle) != 0) {
        const u32 buf = f + ICON_STK_VIEW;
        if (lay) guest_call(ctx, PSO3_AeAnim_ResetChannelFrames, lay);
        s32 n = 0;
        for (u32 i = 0; i < 4; i++) {
            ctx->gpr[24] = i;
            if ((s32)i == (s32)(s16)guest_call(ctx, PSO3_Card_GetSeatIndex, player)) continue;
            if (guest_call(ctx, PSO3_BattlePlayer_CanSeePlayer, player, i) != 0) { mem_write32(ctx, buf + 4 * n, i); n++; }
        }
        if (guest_call(ctx, PSO3_Battle_GetActiveParticipatingPlayer, player, 1) != 0) n = -1;
        if (lay) {
            if (n == 1) guest_call(ctx, PSO3_LayoutElem_SetTextByIndex, lay, 0xEC, rd(ctx, buf) + 0x60);
            else if (n == 2) {
                guest_call(ctx, PSO3_LayoutElem_SetTextByIndex, lay, 0xED, rd(ctx, buf) + 0x60);
                guest_call(ctx, PSO3_LayoutElem_SetTextByIndex, lay, 0xEE, rd(ctx, buf + 4) + 0x60);
            } else if (n != 0) {
                n = -1;
                guest_call(ctx, PSO3_TCardRuler_SetVisibilityMask, player, 1);
                guest_call(ctx, PSO3_LayoutElem_SetTextByIndex, lay, 0xEF, 100);
            }
        }
        ctx->gpr[28] = (u32)n;
        /* the others: allies from buf[1] up, opponents from buf[3] down (buf[0] stays -1) */
        for (u32 i = 0; i < 4; i++) mem_write32(ctx, buf + 4 * i, 0xFFFFFFFFu);
        u32 na = 0, no = 0;
        for (u32 i = 0; i < 4; i++) {
            ctx->gpr[25] = i;
            const u32 o = guest_call(ctx, PSO3_Battle_GetPlayerObj, i);
            ctx->gpr[23] = o;
            if (o == 0 || (s32)i == (s32)(s16)guest_call(ctx, PSO3_Card_GetSeatIndex, player)) continue;
            const u32 team = guest_call(ctx, PSO3_Battle_GetPlayerTeam, player, 0xFFFFFFFFu);
            ctx->gpr[26] = team;
            if (guest_call(ctx, PSO3_Battle_GetPlayerTeam, o, 0xFFFFFFFFu) == team) { mem_write32(ctx, buf + na + 4, i); na += 4; }
            else { no++; mem_write32(ctx, buf + ((4 - no) << 2), i); }
        }
        ctx->gpr[12] = rd(ctx, rd(ctx, player + BATTLEPLAYER_VTABLE) + BP_VSLOT_HAS_STATE);
        if (guest_call(ctx, ctx->gpr[12], player, 0x20000) != 0 && queued == 0) {
            ctx->gpr[12] = rd(ctx, rd(ctx, player + BATTLEPLAYER_VTABLE) + BP_VSLOT_BUTTON);
            if (guest_call(ctx, ctx->gpr[12], player, 0x10) != 0) {
                guest_call(ctx, PSO3_TCardRuler_SetVisibilityMask, player, 1);
                guest_call(ctx, PSO3_SE_Play, 0x5144F, 0, 0, 0);
            }
            icon_view_toggle(ctx, player, 0x40, n, rd(ctx, buf + 4));
            icon_view_toggle(ctx, player, 0x80, n, rd(ctx, buf + 0xC));
            icon_view_toggle(ctx, player, 0x20, n, rd(ctx, buf + 8));
            if (guest_call(ctx, PSO3_Battle_GetActiveParticipatingPlayer, player, 0) != 0)
                guest_call(ctx, PSO3_TCardRuler_SetVisibilityMask, player, 1);
        }
    }
    /* icons 6..8 follow global flags; icons 1..5 follow the battle counter ranges */
    icon_show(ctx, il, 6, PSO3_Global_Get4fc4Bit0);
    icon_show(ctx, il, 7, PSO3_Global_Get4fc4Bit1);
    icon_show(ctx, il, 8, PSO3_Global_Get4fc4Bit0B);
    mem_write32(ctx, f + ICON_STK_COUNTER_B, 0); mem_write32(ctx, f + ICON_STK_COUNTER_A, 0);
    guest_call(ctx, PSO3_Battle_GetCounters, guest_call(ctx, PSO3_TCFrameItem_Get_20, il), f + ICON_STK_COUNTER_B, f + ICON_STK_COUNTER_A);
    for (u32 i = 0; i < 5; i++) {
        const s32 slot = (s32)guest_call(ctx, PSO3_TIconList_FindIconSlot, il, i + 1);
        ctx->gpr[25] = (u32)slot;
        const s32 c = (s32)rd(ctx, f + ICON_STK_COUNTER_A);
        int on = 0;
        if (c >= (s32)rd(ctx, GAME_ICON_COUNTER_RANGES + 4 * i) && c < (s32)rd(ctx, GAME_ICON_COUNTER_RANGES + 4 * i + 4)) {
            const u32 k = (u32)(s32)(s16)mem_read16(ctx, guest_call(ctx, PSO3_TCAeFrm_GetRectPtr, il) + 4);
            ctx->gpr[27] = k;
            on = (guest_call(ctx, PSO3_GetU32At5de4Indexed, guest_call(ctx, PSO3_TCFrameItem_Get_20, il), k) & 0x2000) && queued == 0;
        }
        if (on) { if (slot < 0) guest_call(ctx, PSO3_TIconList_AddIcon, il, i + 1); }
        else if (slot >= 0) guest_call(ctx, PSO3_TIconList_ReleaseIconSlot, il, (u32)slot);
    }
    /* the icon colour bytes as four floats (byte / 255.0) in the tint slot */
    {
        const u32 c = rd(ctx, il + ICONLIST_COLOR);
        const u32 b[4] = { c >> 24, (c >> 16) & 0xFF, (c >> 8) & 0xFF, c & 0xFF };
        ctx->fpr[5] = lfd_at(ctx, GAME_MAGIC_U32_L);
        R_LFS(4, GUEST_R2 - POOL_F32_255_0);
        for (u32 i = 0; i < 4; i++) {
            mem_write32(ctx, f + ICON_STK_BIAS + 8 * i, 0x43300000u); mem_write32(ctx, f + ICON_STK_BIAS_LO + 8 * i, b[i]);
            ctx->fpr[0] = lfd_at(ctx, f + ICON_STK_BIAS + 8 * i);
            R_FSUBS(0, 0, 5); R_FDIVS(0, 0, 4);
            R_STFS(0, f + ICON_STK_TINT + 4 * i);
        }
    }
    /* place the ten slots in a row, easing each toward its place, then update and tint it */
    u32 n = 0;
    for (u32 j = 0; j < 10; j++) {
        const u32 e = il + j * ICONLIST_SLOT_STRIDE;
        ctx->gpr[26] = e;
        if (rd(ctx, e + ICONLIST_SLOT_OBJ) == 0) continue;
        mem_write32(ctx, f + ICON_STK_N_LO, n ^ 0x80000000u); mem_write32(ctx, f + ICON_STK_N_HI, 0x43300000u);
        ctx->fpr[1] = lfd_at(ctx, GAME_MAGIC_S32_L);
        ctx->fpr[0] = lfd_at(ctx, f + ICON_STK_N_HI);
        R_LFS(2, GAME_ICON_STEP_X); R_FSUBS(1, 0, 1);
        R_LFS(0, GAME_ICON_BASE_X); R_LFS(3, GAME_ICON_Y);
        R_FMADDS(1, 2, 1, 0);
        R_LFS(4, GUEST_R2 - (rd(ctx, il + ICONLIST_TICK) < 10 ? POOL_ICON_EASE_SNAP : POOL_ICON_EASE));
        R_LFS(2, e + ICONLIST_SLOT_X); R_LFS(0, GUEST_R2 - POOL_ICON_Z);
        R_FSUBS(1, 1, 2); R_FMADDS(1, 4, 1, 2); R_STFS(1, e + ICONLIST_SLOT_X);
        R_LFS(2, e + ICONLIST_SLOT_Y); R_FSUBS(1, 3, 2); R_FMADDS(1, 4, 1, 2); R_STFS(1, e + ICONLIST_SLOT_Y);
        R_LFS(1, e + ICONLIST_SLOT_Z); R_FSUBS(0, 0, 1); R_FMADDS(0, 4, 0, 1); R_STFS(0, e + ICONLIST_SLOT_Z);
        R_LFS(1, e + ICONLIST_SLOT_X); R_LFS(2, e + ICONLIST_SLOT_Y);
        guest_call(ctx, PSO3_CardObj_SetXY18, rd(ctx, e + ICONLIST_SLOT_OBJ));
        const u32 o = rd(ctx, e + ICONLIST_SLOT_OBJ);
        ctx->gpr[12] = rd(ctx, rd(ctx, o) + 0xC);
        guest_call(ctx, ctx->gpr[12], o);
        guest_call(ctx, PSO3_AeObj_UpdateParticleCtrl34, rd(ctx, e + ICONLIST_SLOT_OBJ), f + ICON_STK_TINT);
        n++;
        ctx->gpr[23] = n;
    }
out:
    lmw(ctx, 23, s);
    port_frame_leave(ctx, 0x80);
}
