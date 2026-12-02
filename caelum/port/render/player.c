/* player.c - render: 24 port(s), split out of hand_drwa.c, hand_drwb.c, hand_drwc.c, hand_scrb.c, hand_scrd.c, render_draw.c; the original headers are in
 * caelum/port/_split_done/. See port.h for the rules of a port. */

#include "port.h"

#include "layout.h"

/* `lis rX, hi` followed by `addi rY, rX, lo` (both as the disassembly prints them: signed) */
#define LISADDI(hi, lo) ((((u32)(hi) & 0xFFFFu) << 16) + (u32)(s32)(lo))

#include <stdlib.h>

#include <stdio.h>

/* register-level float ops, lanes as the recompiler sets them (single ops: both; fmr / fneg: ps0) */
#define R_LFS(d, a)        set_both(ctx, d, (f64)g_f32(ctx, a))

#define R_FMULS(d, a, b)   set_both(ctx, d, (f64)fm(ctx->fpr[a], ctx->fpr[b]))

/* File server task record fields (the record at SDA(-0x5C00)) */
enum {
    FST_FLAGS = 0x00,      /* FSF_* bits */
    FST_NAME = 0x08,       /* file name */
    FST_DEST = 0x28,       /* destination buffer */
    FST_BYTES = 0x2C,      /* size in bytes */
    FST_SECTORS = 0x30,    /* size in sectors */
    FST_TEXLIST = 0x3C,    /* gvr texture list */
    FST_BML = 0x64,
};

enum { FSF_STARTED = 0x100, FSF_CANCEL = 0x200, FSF_GVR = 0x02, FSF_BML = 0x04 };

/* ---- the "TGStream" reader: a small stream record (0x2C bytes) the loaders below build on the stack.
 *   +0x00 char[0x20] name   +0x20 ADXF handle   +0x24 flag (0 = stream buffer in use)
 *   +0x28 AFS entry (0x30-byte record in the archive table) or 0 for a plain file */
enum { TGS_HANDLE = 0x20, TGS_FLAG = 0x24, TGS_ENTRY = 0x28 };

enum { AFS_ENTRY_SIZE = 0x30, AFS_ENTRY_SECTOR = 0x20, AFS_ENTRY_BYTES = 0x24, AFS_ENTRY_RAWSIZE = 0x28 };

/* light state record at K_scrb_LightState */
enum {
    TLIGHT_DIR = 0x00,        /* normalised direction vector (3 floats) */
    TLIGHT_DIR2 = 0x0C,       /* direction vector used for the GX / Nj light (3 floats) */
    TLIGHT_B = 0x18,          /* 3 floats copied from source +0x18 */
    TLIGHT_COLOR = 0x28,      /* light colour r,g,b (3 floats) */
    TLIGHT_C = 0x38,          /* 3 floats copied from source +0x38 */
};

  /* (dst, src) -> dst */
static const u32 K_scrb_CopyCardRows       = PSO3_LobbyPlayerEntry_CopyCardRows;

  /* 14 button masks, index = hold counter slot */

/* pad record fields (0x50-byte record) */
enum {
    PAD_HELD = 0x48,        /* buttons held this frame */
    PAD_PRESSED = 0x4C,     /* buttons newly pressed this frame */
    PAD_COUNTERS = 0x2C,    /* 14 s16 hold counters, one per entry of the repeat mask table */
};

/* CARD result codes used by the mount logic */
enum {
    CARD_READY = 0, CARD_BUSY = -1, CARD_WRONGDEVICE = -2, CARD_NOCARD = -3,
    CARD_BROKEN = -6, CARD_NOFILE = -4, CARD_IOERROR = -5,
};

     /* size of the decrypted character image */

/* class of a CARD result code, as the original's compare trees group them */
enum { CARDC_OTHER, CARDC_DONE, CARDC_BUSY, CARDC_BROKEN, CARDC_WRONG };

  /* radians -> 16-bit angle units */

/* pad record fields (0x50 bytes, see PadState_ResetAll) */
enum {
    PADR_HELD_RAW = 0x00,    /* buttons from the raw pad, 0x04 pressed, 0x08 released, 0x0C repeat */
    PADR_TRIG_L = 0x10,      /* left / right analog trigger (u16) */
    PADR_TRIG_R = 0x12,
    PADR_STICK_X = 0x14,     /* main stick x, y; C-stick x, y (s16) */
    PADR_STICK_Y = 0x16,
    PADR_CSTICK_X = 0x18,
    PADR_CSTICK_Y = 0x1A,
    PADR_ANGLE_MAIN = 0x1C,  /* stick angle (16-bit units) */
    PADR_ANGLE_C = 0x20,
    PADR_MAG_MAIN = 0x24,    /* stick magnitude 0..max (float) */
    PADR_MAG_C = 0x28,
    PADR_PREV_HELD = 0x48,   /* masked held buttons */
    PADR_PREV_PRESSED = 0x4C
};

/* Skipped functions: none - all 134 functions of the scrb list are ported above. */

/* =====================================================================================
 *  Item trade state (r13-0x4D4D state byte, r13-0x4D50 flag halfword, r13-0x4D48 timer)
 * ===================================================================================== */
enum {
    TRADE_STATE = -0x4d4d,       /* s8 trade state */
    TRADE_FLAGS = -0x4d50,       /* u16 flag bits */
    TRADE_TIMER = -0x4d48,       /* frames waited for the other side */
    TRADE_PEER  = -0x4d4e,       /* s8 peer slot */
    TRADE_WIN   = -0x4d40        /* the trade window object */
};

enum { NAME_GUILDCARD = G_STR_CARD_GUILD_FALLBACK, NAME_CHARACTER = G_CF_FILE_REC, NAME_SYSTEM = G_STR_CARD_SYSTEM };

static const u32 K_Scene_IsInBattleStage = PSO3_Scene_IsInBattleStage_8022CDD4;

enum { AE_LAYER_VTABLE = VTABLE_TAeLayer, AE_CLIP_VTABLE = 0x8047B8C4, AE_OBJ_VTABLE = VTABLE_TAeObject };

static const u32 K_Battle_GetPlayerObj = PSO3_Battle_GetPlayerObj_801EC080;

static const u32 K_Battle_IsPlayerParticipating = PSO3_Battle_IsPlayerParticipating_801EB3B0;

static const u32 K_TestFlagsAt30       = PSO3_TestFlagsAt30_8000EFEC;

static const u32 K_IsState324Eq1       = PSO3_TObjPlayer_IsState324Eq1;

static const u32 K_Global_Get55c4      = PSO3_Global_Get55c4;

static const u32 K_FontSmall_NewInt    = PSO3_TFontSmallTask_NewInt;

 /* (desc, 4, 0x16, f1) */
static const u32 K_Nj_SetTexList        = PSO3_Nj_SetTexList_80388E20;

   /* (quad, f1 scale) */
static const u32 K_TObjPlayer_GetBySlot = PSO3_TObjPlayer_GetBySlot_800D7910;

static const u32 K_Nj_PushMatrix        = PSO3_Nj_PushMatrix_803881B4;

static const u32 K_Nj_PopMatrix         = PSO3_Nj_PopMatrix_80388200;

   /* (0, angle) */
static const u32 K_Nj_RotateY           = PSO3_Nj_RotateY_80387898;

   /* (0, in3, out2) */
static const u32 K_SplitScreen_IsActive = PSO3_SplitScreen_IsActive_800C64F0;

   /* f1 -> r3 */
static const u32 K_Battle_GetLocalPlayerIndexEx = PSO3_Battle_GetLocalPlayerIndexEx_800C66E0;

   /* (code) */
static const u32 K_Nj_DrawObjectEnvMappedAt = PSO3_Nj_DrawObjectEnvMappedAt;

static const u32 K_Fog_Disable          = PSO3_Fog_Disable_800FB938;

static const u32 K_Fog_Enable           = PSO3_Fog_Enable_800FB95C;

        /* (0, x, y, z) integer triple */
static const u32 K_Nj_SetMotionCallback = PSO3_Nj_SetMotionCallback_80394100;

static const u32 K_Nj_MotionRotAltInterpOn = PSO3_Nj_MotionRotAltInterpOn_80393FE4;

static const u32 K_Nj_MotionRotAltInterpOff = PSO3_Nj_MotionRotAltInterpOff_80393FF0;

   /* (matrix*) */
static const u32 K_Nj_TranslateM      = PSO3_Nj_TranslateM_80387CA8;

     /* (obj) -> f1 */
static const u32 K_ParticleCtrl_CopyRgba_Thunk8 = PSO3_ParticleCtrl_CopyRgba_Thunk8;

static const u32 K_ParticleCtrl_CopyRgba_Thunk9 = PSO3_ParticleCtrl_CopyRgba_Thunk9;

static const u32 K_Global_Get58bc = PSO3_Global_Get58bc;

static const u32 K_Nj_DrawObjectEnvMap = PSO3_Nj_DrawObjectEnvMap_80393ADC;

static const u32 K_Vec3_PullTowardCamera = PSO3_Vec3_PullTowardCamera_80141500;

     /* (in*, out*, f1) */
static const u32 K_Nj_TranslateV = PSO3_Nj_TranslateV_80387300;

static const u32 K_Stub_Return0_ThunkB = PSO3_Stub_Return0_ThunkB;

static const u32 K_Obj_Get1C = PSO3_Obj_Get1C_8001E930;

/* =====================================================================================
 *  Lock-on cursor, env-map draws, screen fade, flyers
 * ===================================================================================== */
static const u32 K_Bits32_Test_Thunk4 = PSO3_Bits32_Test_Thunk4;

static const u32 K_TLockOnCursor_GetTargetPlayer = PSO3_TLockOnCursor_GetTargetPlayer;

static const u32 K_TMainCursor_PaletteFindSlot_Thunk = PSO3_TMainCursor_PaletteFindSlot_Thunk;

 /* (palette*, plr, b, c) -> slot / -1 */
static const u32 K_Nj_SetMaterialNoLight = PSO3_Nj_SetMaterialNoLight;

         /* (obj, material) */
static const u32 K_Global_Get58c0 = PSO3_Global_Get58c0;

static const u32 K_TLockOnCursor_DrawMarker = PSO3_TLockOnCursor_DrawMarker;

static const u32 K_TLockOnCursor_GetEntry124 = PSO3_TLockOnCursor_GetEntry124;

static const u32 K_Record_TestNotBit2_Thunk = PSO3_Record_TestNotBit2_Thunk;

static const u32 K_TLockOnCursor_GetU32At0 = PSO3_TLockOnCursor_GetU32At0;

static const u32 K_TItemObject_Entry_At = PSO3_TItemObject_Entry_At;

          /* (list, index) -> list + 4 + 12 * index */
static const u32 K_TLockOnCursor_TestFlag1 = PSO3_TLockOnCursor_TestFlag1;

static const u32 K_TLockOnCursor_TestFlag2 = PSO3_TLockOnCursor_TestFlag2;

static const u32 K_TItemObject_Entry_GetId = PSO3_TItemObject_Entry_GetId;

static const u32 K_FieldObj_FindById = PSO3_FieldObj_FindById_800B0D30;

static const u32 K_TLockOnCursor_Action_GetId = PSO3_TLockOnCursor_Action_GetId;

static const u32 K_TLockOnCursor_Action_GetKind = PSO3_TLockOnCursor_Action_GetKind;

static const u32 K_Nj_PushAndPopMatrix_Thunk = PSO3_Nj_PushAndPopMatrix_Thunk_800FC778;

static const u32 K_Bits32_Test = PSO3_Bits32_Test_8001968C;

static const u32 K_DistXZSq_Thunk = PSO3_DistXZSq_Thunk;

static const u32 K_Heap_Alloc = PSO3_Heap_Alloc_80134514;

static const u32 K_Item_GetSlotKind3 = PSO3_Item_GetSlotKind3;

static const u32 K_LightFlash_AddOrUpdate = PSO3_LightFlash_AddOrUpdate;

static const u32 K_Light_ApplySceneLight = PSO3_Light_ApplySceneLight_8008ECB8;

static const u32 K_Nj_ApplyMaterialState = PSO3_Nj_ApplyMaterialState_800DCBD8;

static const u32 K_Nj_Control3D = PSO3_Nj_Control3D_8038D514;

static const u32 K_Nj_DrawMotionWithBlendB = PSO3_Nj_DrawMotionWithBlendB;

static const u32 K_Nj_RotateX = PSO3_Nj_RotateX_80387D2C;

static const u32 K_Nj_RotateZ = PSO3_Nj_RotateZ_80387920;

static const u32 K_Nj_Scale = PSO3_Nj_Scale_803871E0;

static const u32 K_Nj_SetConstantAttr = PSO3_Nj_SetConstantAttr_8038D51C;

static const u32 K_Nj_SetModel = PSO3_Nj_SetModel_8009EDC8;

static const u32 K_Nj_SetWhiteMaterial = PSO3_Nj_SetWhiteMaterial_8009EC28;

static const u32 K_PlayerData_CompareBlocks = PSO3_PlayerData_CompareBlocks;

static const u32 K_PlayerData_CompareBlocks2 = PSO3_PlayerData_CompareBlocks2;

static const u32 K_PlySlotList10_Clear = PSO3_PlySlotList10_Clear;

static const u32 K_Scene_IsSpecialCameraArea = PSO3_Scene_IsSpecialCameraArea_80191C70;

static const u32 K_Screen_DrawBorderQuads = PSO3_Screen_DrawBorderQuads;

static const u32 K_SpecialCam_EndDraw = PSO3_SpecialCam_EndDraw_80191F7C;

static const u32 K_SpecialCam_SetupScissorForLocalPlayer = PSO3_SpecialCam_SetupScissorForLocalPlayer_80191E20;

static const u32 K_TEffGuard_Create = PSO3_TEffGuard_Create;

static const u32 K_TFontSmallHelp_Ctor = PSO3_TFontSmallHelp_Ctor;

static const u32 K_TItemMag_TestBit1At4 = PSO3_TItemMag_TestBit1At4;

static const u32 K_TObjEnemyBase_ApplyObjectLighting = PSO3_TObjEnemyBase_ApplyObjectLighting_8008EDA0;

static const u32 K_TObjEnemy_ClearFlag400 = PSO3_TObjEnemy_ClearFlag400_800499E0;

static const u32 K_TObjEnemy_SetFlag400 = PSO3_TObjEnemy_SetFlag400_800499F0;

static const u32 K_TObjFieldBase_GetPosPtr = PSO3_TObjFieldBase_GetPosPtr;

static const u32 K_TObjFieldBase_GetU16_1C = PSO3_TObjFieldBase_GetU16_1C_8000F0E0;

static const u32 K_TObjFieldBase_OrFlags30 = PSO3_TObjFieldBase_OrFlags30;

static const u32 K_TObjMotion_ClearFlags30 = PSO3_TObjMotion_ClearFlags30;

static const u32 K_TObjMotion_DrawWithCallback = PSO3_TObjMotion_DrawWithCallback_800A0608;

static const u32 K_TObjMotion_GetF_C0 = PSO3_TObjMotion_GetF_C0;

static const u32 K_TObjMotion_PauseMotion = PSO3_TObjMotion_PauseMotion_800DF8AC;

static const u32 K_TObjMotion_SetMotionImmediate = PSO3_TObjMotion_SetMotionImmediate;

static const u32 K_TObjPlayer_ClearFlags334 = PSO3_TObjPlayer_ClearFlags334;

static const u32 K_TObjPlayer_Controller_Vf60 = PSO3_TObjPlayer_Controller_Vf60;

static const u32 K_TObjPlayer_Controller_Vf6C = PSO3_TObjPlayer_Controller_Vf6C;

static const u32 K_TObjPlayer_Draw = PSO3_TObjPlayer_Draw;

static const u32 K_TObjPlayer_DrawAttachedParts = PSO3_TObjPlayer_DrawAttachedParts_800D818C;

static const u32 K_TObjPlayer_DrawBodyAtPos = PSO3_TObjPlayer_DrawBodyAtPos;

static const u32 K_TObjPlayer_DrawExtra_Nop = PSO3_TObjPlayer_DrawExtra_Nop_800D8188;

static const u32 K_TObjPlayer_DrawModel = PSO3_TObjPlayer_DrawModel;

static const u32 K_TObjPlayer_DrawMotionWithCallback = PSO3_TObjPlayer_DrawMotionWithCallback_800A03F0;

static const u32 K_TObjPlayer_DrawShadowQuad = PSO3_TObjPlayer_DrawShadowQuad;

static const u32 K_TObjPlayer_GetScaleVec = PSO3_TObjPlayer_GetScaleVec;

static const u32 K_TObjPlayer_IsCFCNull = PSO3_TObjPlayer_IsCFCNull_80032164;

static const u32 K_TObjPlayer_IsState324Eq2 = PSO3_TObjPlayer_IsState324Eq2;

static const u32 K_TObjPlayer_PlaySeIfState1 = PSO3_TObjPlayer_PlaySeIfState1;

static const u32 K_TObjPlayer_SendSub83_UseClassSkill = PSO3_TObjPlayer_SendSub83_UseClassSkill;

static const u32 K_TObjPlayer_SetTransparencyMaterial = PSO3_TObjPlayer_SetTransparencyMaterial_800D16B0;

static const u32 K_TObjPlayer_ShowWeapon = PSO3_TObjPlayer_ShowWeapon;

static const u32 K_TObjPlayer_TestFlag334_4 = PSO3_TObjPlayer_TestFlag334_4;

static const u32 K_TObjPlayer_TestFlag334_800000 = PSO3_TObjPlayer_TestFlag334_800000;

static const u32 K_TObjPlayer_TryUseItem = PSO3_TObjPlayer_TryUseItem;

static const u32 K_TObjPlayer_UseInventoryItemByCode = PSO3_TObjPlayer_UseInventoryItemByCode;

static const u32 K_TParticleCtrl_CopyRgba_Thunk3 = PSO3_TParticleCtrl_CopyRgba_Thunk3_800DCC1C;

static const u32 K_TPlyOnCountOver_DelayedParticle20_New = PSO3_TPlyOnCountOver_DelayedParticle20_New;

static const u32 K_TTecFollowEffect_Ctor = PSO3_TTecFollowEffect_Ctor;

static const u32 K_Vec3_Copy = PSO3_Vec3_Copy_8000EF4C;

static const u32 K_Vec3_ToAngles = PSO3_Vec3_ToAngles_8009F874;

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

static void setf(CPUState* c, u32 r, f64 v) { c->fpr[r] = v; c->ps1[r] = v; }

static void stfs(CPUState* c, u32 a, f64 v) { union { f32 f; u32 u; } x; x.f = (f32)v; g_w32(c, a, x.u); }

       /* a single result / argument */
static f64 fadds(f64 a, f64 b) { return (f64)(f32)(a + b); }

static f64 fsubs(f64 a, f64 b) { return (f64)(f32)(a - b); }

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

/* object fields named like the other port files (same class, same value) */
enum {
    OBJ_VTABLE = 0x18,          /* u32: vtable pointer of any game object */
    VT_GET_POS = 0x104,         /* player vtable slot: fill a body point position (obj, point id, out) */
    PCHAIR_ENABLED = 0x328,     /* TObjPlayer s16: non-zero = the chair action may be started */
    PLAYER_PALETTE = 0x500,     /* TObjPlayer: the action palette */
    PLY_MATERIAL = 0x608,       /* material (RGBA) record */
    CAMCTRL_YAW = 0x194,        /* camera controller: angle, derived from eye -> target */
    LOCKON_SUB48 = 0x48,        /* TLockOnCursor: sub-object (colour / material record) */
    LOCKON_CANDIDATE_ARRAY = 0x9C, /* TLockOnCursor candidate entry: its target list */
    FIELDOBJ_SPHERES = 0xA4,    /* field object: u32 -> array of collision spheres */
    SPHERE_STRIDE = 0x2C,       /* bytes per collision sphere */
    SPHERE_CENTER = 0x1C,       /* vec3 inside a sphere */
    CHARREC_CARD_ROWS = 0x3C0   /* roster / character record: card rows */
};

/* the function pointer at vtable offset `off` of the object (its vtable pointer sits at +0x18) */
static u32 vfn(CPUState* c, u32 obj, u32 off) { return g_u32(c, g_u32(c, obj + OBJ_VTABLE) + off); }

/* the player's normal in-world draw, shared by Render and Draw: clear motion flag 0x8000000, fog on,
 * object lighting; a state-2 player with flag 0x800000 is drawn at its position (DrawBodyAtPos with the
 * motion float +0xC0); otherwise, unless the halfword +4 has 0x400, DrawModel(this, (int)scale) with
 * render flag bit 0 set around it; then the material / model / extras wrap-up and the scene light.
 * `sp` is the caller's frame (the fctiwz result lands at sp + 8). */
static void player_draw_normal(CPUState* ctx, u32 self, f64 scale, u32 sp) {
    guest_call(ctx, K_TObjMotion_ClearFlags30, self, 0x8000000u);
    guest_call(ctx, K_Fog_Enable);
    guest_call(ctx, K_TObjEnemyBase_ApplyObjectLighting, self);
    if (guest_call(ctx, K_TObjPlayer_TestFlag334_800000, self) != 0 &&
        guest_call(ctx, K_TObjPlayer_IsState324Eq2, self) != 0) {
        guest_call(ctx, K_TObjMotion_GetF_C0, self);
        guest_call(ctx, K_TObjPlayer_DrawBodyAtPos, self);
    } else if ((g_u16(ctx, self + 4) & 0x400) == 0) {
        ctiwz(ctx, scale, sp + 8);
        g_w32(ctx, G_NJ_RENDER_MODE, g_u32(ctx, G_NJ_RENDER_MODE) | 1);
        guest_call(ctx, K_TObjPlayer_DrawModel, self, g_u32(ctx, sp + 0xc));
        g_w32(ctx, G_NJ_RENDER_MODE, g_u32(ctx, G_NJ_RENDER_MODE) & 0xFFFFFFFEu);
    }
    guest_call(ctx, K_TParticleCtrl_CopyRgba_Thunk3, self + PLY_MATERIAL);
    guest_call(ctx, K_TObjPlayer_SetTransparencyMaterial, self);
    guest_call(ctx, K_Nj_SetModel, 1);
    guest_call(ctx, K_TObjPlayer_DrawExtra_Nop, self);
    guest_call(ctx, K_Nj_ApplyMaterialState, self + PLY_MATERIAL);
    guest_call(ctx, K_Light_ApplySceneLight);
}

/* the "model hidden" draw: [flag set], the body at its position under rotation-alt interpolation, then the
 * material / transparency / extras wrap-up */
static void player_draw_body_only(CPUState* ctx, u32 self, bool or_flag) {
    if (or_flag) guest_call(ctx, K_TObjFieldBase_OrFlags30, self, 0x8000000u);
    guest_call(ctx, K_Nj_MotionRotAltInterpOn);
    guest_call(ctx, K_TObjMotion_GetF_C0, self);
    guest_call(ctx, K_TObjPlayer_DrawBodyAtPos, self);
    guest_call(ctx, K_Nj_MotionRotAltInterpOff);
    guest_call(ctx, K_TParticleCtrl_CopyRgba_Thunk3, self + PLY_MATERIAL);
    guest_call(ctx, K_TObjPlayer_SetTransparencyMaterial, self);
    guest_call(ctx, K_TObjPlayer_DrawExtra_Nop, self);
    guest_call(ctx, K_Nj_ApplyMaterialState, self + PLY_MATERIAL);
}

/* is the player drawable as a model: not flag 0x2000000 at +0x30, a null CFC, and (flag 334 bit 4 clear
 * or [set again and halfword +0x328 == 0]) - the same sequence of calls as the original */
static bool player_visible(CPUState* ctx, u32 self) {
    if (guest_call(ctx, K_TestFlagsAt30, self, 0x2000000u) != 0) return false;
    if (guest_call(ctx, K_TObjPlayer_IsCFCNull, self) == 0) return false;
    if (guest_call(ctx, K_TObjPlayer_TestFlag334_4, self) != 0) {
        if (guest_call(ctx, K_TObjPlayer_TestFlag334_4, self) == 0) return false;
        if (g_s16(ctx, self + PCHAIR_ENABLED) != 0) return false;
    }
    return true;
}

static u32 rd(CPUState* ctx, u32 a) { return mem_read32(ctx, a); }

/* open a 0x10 frame saving r31 at +0xC; r31 = v while the callees run */
static u32 frame31(CPUState* ctx, u32 v) {
    const u32 f = port_frame_enter(ctx, 0x10);
    mem_write32(ctx, f + 0xC, ctx->gpr[31]);
    const u32 s31 = ctx->gpr[31];
    ctx->gpr[31] = v;
    return s31;
}

static void leave31(CPUState* ctx, u32 s31) { ctx->gpr[31] = s31; port_frame_leave(ctx, 0x10); }

static void set_both(CPUState* ctx, u32 r, f64 v) { ctx->fpr[r] = v; ctx->ps1[r] = v; }

/* stmw rN..r31 at `at` - the saves, and the values the callees see set by the caller */
static void stmw(CPUState* ctx, u32 at, u32 lo, u32* s) { for (u32 r = lo; r <= 31; r++) { mem_write32(ctx, at + (r - lo) * 4, ctx->gpr[r]); s[r - lo] = ctx->gpr[r]; } }

static void lmw(CPUState* ctx, u32 lo, const u32* s) { for (u32 r = lo; r <= 31; r++) ctx->gpr[r] = s[r - lo]; }

/* the fsubs / fmuls / fadds of the recompiler: the double result rounded to single */
static f32 fs(f64 a, f64 b) { return (f32)(a - b); }

static f32 fm(f64 a, f64 b) { return (f32)(a * b); }

/* ---- the projected-shadow setup ---- */

static f64 lfd_at(CPUState* ctx, u32 a) {
    union { u64 u; f64 d; } m = { ((u64)rd(ctx, a) << 32) | rd(ctx, a + 4) };
    return m.d;
}

/* ---- the first particle element's step ---- */

/* fctiwz fpr[r] in place (ps0 only), the double stored at `at`; the low word */
static u32 fctiwz_to(CPUState* ctx, u32 r, u32 at) {
    u64 v = 0;
    if (!ppc_fctiw(ctx, ctx->fpr[r], true, &v)) port_branch("fctiwz_to: float conversion refused");
    mem_write32(ctx, at, (u32)(v >> 32)); mem_write32(ctx, at + 4, (u32)v);
    return (u32)v;
}

/* one attached part's matrix: the player's entry `e` (TObjPlayer_GetEntry30) pushed, the texture list
 * at `tl`, a white material when the player has flag 0x400 (+4); that flag */
static int attached_part_begin(CPUState* ctx, u32 o, u32 e, u32 tl) {
    guest_call(ctx, PSO3_Nj_PushMatrixFrom, guest_call(ctx, PSO3_TObjPlayer_GetEntry30, o, e));
    guest_call(ctx, PSO3_Nj_SetTexList, o + tl);
    return (mem_read16(ctx, o + 4) & 0x400) != 0;
}

   /* same for Enter, colour triple at 0x803EB304 */

/* ---- TObjPlayer object fields (offsets from the player object) ---- */
enum {
    PLY_FLAGS = 0x04,           /* u16 flags, 0x400 = constant-attr / white-material draw */
    PLY_ID = 0x1C,              /* u16 object / player id */
    PLY_MODEL = 0x34,           /* model root (0 = nothing to draw) */
    PLY_POS = 0x38,             /* position vector (3 floats) */
    PLY_POS_Y = 0x3C,           /* y of the position */
    PLY_YAW = 0x60,             /* Y rotation (16-bit angle units) */
    PLY_MOTION_FLAGS = 0xB0,    /* motion flags: 0x400 blend B, 0x20 paused */
    PLY_MOTION_ID = 0xB8,       /* s16 current motion number */
    PLY_MOTION_FRAME = 0xC0,    /* motion frame (float) */
    PLY_MOTION_CALLBACK = 0xE0, /* motion callback passed to DrawMotionWithCallback */
    PLY_MOTION = 0xF8,          /* motion data */
    PLY_SLOT_LIST = 0x428,      /* slot list cleared by action 10 */
    PLY_MAG = 0x5B0,            /* item-mag record (bit 1 = scale the model) */
    PLY_Y_RAISE = 0x5FC,        /* float added to the model's y */
    PLY_TEXLIST = 0xCF4,        /* texture list */
    PLY_CTRL_BITS = 0x858       /* word list tested by DrawBodyIfControllerState */
};

/* ---- the three attached parts (DrawAttachedParts) ---- */
enum {
    PLY_PART_A = 0x8B4,         /* env-mapped part, bone entry 0x3A, texture list +0xB88 */
    PLY_PART_B = 0x8B0,         /* env-mapped part, bone entry 0x3B, texture list +0xA1C */
    PLY_PART_TINT = 0x8AC,      /* tinted part, bone entry 0x3B */
    PLY_TINT_REC = 0x85C        /* 0x50-byte record copied for the tinted part */
};

/* ---- constant-pool floats (CONST_POOL_BELOW offsets; value in the comment) ---- */
enum {
    POOL_0_0 = 0x69B8,          /* f32 0.0 */
    POOL_1_0 = 0x699C,          /* f32 1.0 */
    POOL_M1_0 = 0x6990,         /* f32 -1.0 */
    POOL_0_8 = 0x698C,          /* f32 0.8 */
    POOL_0_63 = 0x6988,         /* f32 0.63 */
    POOL_0_2 = 0x6984,          /* f32 0.2 */
    POOL_0_5 = 0x69A4,          /* f32 0.5 */
    POOL_0_3 = 0x6968,          /* f32 0.3: shadow lift above the foot */
    POOL_150 = 0x6964,          /* f32 150.0 */
    POOL_400 = 0x6960,          /* f32 400.0 */
    POOL_20 = 0x6974,           /* f32 20.0 */
    POOL_10 = 0x695C,           /* f32 10.0: near-distance limit (squared by DistXZSq) */
    POOL_1_0_B = 0x6910         /* f32 1.0 */
};

/* ---- stack slots of the draw functions (offsets from sp) ---- */
enum {
    STK_SHADOW_ANGLE_Z = 0x08,  /* DrawShadowQuad: Vec3_ToAngles output used for RotateZ */
    STK_SHADOW_ANGLE_X = 0x0C,  /* ... and for RotateX */
    STK_SHADOW_FOOT = 0x10,     /* foot position (x at +0x10, z at +0x18) */
    STK_SHADOW_FOOT_Z = 0x18,
    STK_MODEL_POS = 0x08,       /* DrawModel: position copy (y at +0xC) */
    STK_MODEL_POS_Y = 0x0C,
    STK_DRAW_BUF = 0x08,        /* DrawWeaponOrDefault: 4-word buffer */
    STK_SCALE_TMP = 0x08,       /* Render / Render2: scratch of the int -> float conversion */
    STK_SCALE_INT = 0x10,       /* Render2: converted scale (int in the low word at +0x14) */
    STK_SCALE_INT_LO = 0x14
};

/* CharRec fields (named in readability round 3). */
enum {
    GCREC_WORD_36C = 0x36C,   /* u32 single word between the pair blocks */
    GCREC_WORD_418 = 0x418,   /* u32 last word of the record (size 0x41C) */
};

/* PSO3_PlayerRoster_CopyEntry_Tail (original: 0x8009297C, 62 instructions).
 * Copies the tail of a lobby player entry: bytes 0..3, then the words from +4 to +0x3BC (in pairs,
 * as the original does), the card rows (+0x3C0, two 0x24-byte rows) through CopyCardRows, then the
 * words +0x404..+0x418. Args: r3 = dst, r4 = src. Result r3 = dst. */
void port_PlayerRoster_CopyEntry_Tail(CPUState* ctx) {
    const u32 dst = ctx->gpr[3], src = ctx->gpr[4];
    for (u32 i = 0; i < 4; i++) g_w8(ctx, dst + i, g_u8(ctx, src + i));
    for (u32 off = 4; off <= 0x364; off += 8) {           /* 0x6D word pairs: 4..0x368 */
        const u32 a = g_u32(ctx, src + off), b = g_u32(ctx, src + off + 4);
        g_w32(ctx, dst + off, a);
        g_w32(ctx, dst + off + 4, b);
    }
    g_w32(ctx, dst + GCREC_WORD_36C, g_u32(ctx, src + GCREC_WORD_36C));
    for (u32 off = 0x370; off <= 0x3B8; off += 8) {       /* 10 word pairs: 0x370..0x3BC */
        const u32 a = g_u32(ctx, src + off), b = g_u32(ctx, src + off + 4);
        g_w32(ctx, dst + off, a);
        g_w32(ctx, dst + off + 4, b);
    }
    guest_call(ctx, K_scrb_CopyCardRows, dst + CHARREC_CARD_ROWS, src + CHARREC_CARD_ROWS);
    for (u32 off = 0x408; off <= 0x410; off += 8) {       /* 2 word pairs: 0x408..0x414 */
        const u32 a = g_u32(ctx, src + off), b = g_u32(ctx, src + off + 4);
        g_w32(ctx, dst + off, a);
        g_w32(ctx, dst + off + 4, b);
    }
    g_w32(ctx, dst + GCREC_WORD_418, g_u32(ctx, src + GCREC_WORD_418));
    ctx->gpr[3] = dst;
}

/* PSO3_PlayerBattleCtx_GetIfNotInBattle(index) (original: 0x802EA3A4, 34 ins): the pointer at
 * 0x804F64B8 + index * 4 for an index 0..0xB, or 0 when the index is out of range or - in a battle
 * stage - the player object exists and is participating. */
void port_PlayerBattleCtx_GetIfNotInBattle(CPUState* ctx) {
    const s32 idx = (s32)ctx->gpr[3];
    if (idx < 0 || idx >= 0xc) { ctx->gpr[3] = 0; return; }
    const u32 ctxp = g_u32(ctx, G_PLAYER_BATTLE_CTX_ARRAY + (u32)idx * 4);
    if (guest_call(ctx, K_Scene_IsInBattleStage) != 0) {
        const u32 obj = guest_call(ctx, K_Battle_GetPlayerObj, (u32)idx);
        if (obj != 0 && guest_call(ctx, K_Battle_IsPlayerParticipating, obj) != 0) {
            ctx->gpr[3] = 0;
            return;
        }
    }
    ctx->gpr[3] = ctxp;
}

/* PSO3_TObjPlayer_ShowDamageNumber(this, owner, value) (original: 0x800153C4, 39 ins): same gate;
 * needs a non-null owner and (s16)value >= 0; when Global_Get55c4() is non-zero the object's u16 at
 * +0x1c must be >= 0x1000.  Then creates the integer label (colour -1, lifetime 0x14). */
void port_TObjPlayer_ShowDamageNumber(CPUState* ctx) {
    const u32 self = ctx->gpr[3], owner = ctx->gpr[4], val = ctx->gpr[5];
    if (!drwa_number_allowed(ctx, self)) return;
    if (owner == 0) return;
    if ((s32)(s16)val < 0) return;
    if (guest_call(ctx, K_Global_Get55c4) != 0 && g_u16(ctx, self + PLY_ID) < 0x1000) return;
    guest_call(ctx, K_FontSmall_NewInt, owner, 0xFFFFFFFFu, 0x14, (u32)(s32)(s16)val);
}

/* =====================================================================================
 *  Items: floor / wrapped-box draws, node-tree draw wrappers, effect renders
 * ===================================================================================== */

/* PSO3_TPlayerBoneTracker_Render(this) (original: 0x8005A5A0, 8 ins): tail call of
 * Nj_DrawObjectEnvMappedAt(this).  Draws. */
void port_TPlayerBoneTracker_Render(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_Nj_DrawObjectEnvMappedAt, ctx->gpr[3]);
}

/* PSO3_TLockOnCursor_DrawMarker(this, node, kind, id) (original: 0x8009CC78, 79 ins): draws the
 * lock-on marker for the cursor's target: needs the cursor not hidden (Bits32_Test_Thunk4), a live
 * target player (GetTargetPlayer & 0xFFFF through GetBySlot) and a palette slot for (kind, id)
 * (PaletteFindSlot, -1 = none).  Texture list, matrix, position (node +0x1C pulled toward the camera
 * by node float +0xC), camera yaw, fog off, TranslateM(0, c, node float +0xC, c), then two
 * env-mapped objects (outer ring with the palette entry 0x50, inner with entry slot * 16).  Draws. */
void port_TLockOnCursor_DrawMarker(CPUState* ctx) {
    enum { FRAME = 0x40, OUT = 8 };
    const u32 self = ctx->gpr[3], node = ctx->gpr[4], kind = ctx->gpr[5], id = ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, FRAME);
    do {
        if (guest_call(ctx, K_Bits32_Test_Thunk4, self) == 0) break;
        const u32 slot = guest_call(ctx, K_TLockOnCursor_GetTargetPlayer, self) & 0xFFFF;
        const u32 plr = guest_call(ctx, K_TObjPlayer_GetBySlot, slot);
        if (plr == 0) break;
        const u32 found = guest_call(ctx, K_TMainCursor_PaletteFindSlot_Thunk, plr + PLAYER_PALETTE, plr, kind, id);
        if (found == 0xFFFFFFFFu) break;
        guest_call(ctx, K_Nj_SetTexList, LISADDI(-0x7fbd, 0x6138));
        const f64 reach = lfs(ctx, node + 0xc);
        guest_call(ctx, K_Nj_PushMatrix);
        setf(ctx, 1, reach);
        guest_call(ctx, K_Vec3_PullTowardCamera, node + SPHERE_CENTER, sp + OUT);
        guest_call(ctx, K_Nj_TranslateV, 0, sp + OUT);
        guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, g_u32(ctx, G_GAME_CAMERA_OBJ) + CAMCTRL_YAW));
        guest_call(ctx, K_Fog_Disable);
        guest_call(ctx, K_Nj_PushMatrix);
        const f64 c = pl(ctx, 0x6e50);
        setf(ctx, 1, c); setf(ctx, 2, reach); setf(ctx, 3, c);
        guest_call(ctx, K_Nj_TranslateM, 0);
        guest_call(ctx, K_ParticleCtrl_CopyRgba_Thunk8, self + LOCKON_SUB48);
        const u32 table = LISADDI(-0x7fbc, 0x6bac);
        guest_call(ctx, K_Nj_SetMaterialNoLight, self + LOCKON_SUB48, table + 0x50);
        const u32 ring = guest_call(ctx, K_Global_Get58bc);
        guest_call(ctx, K_Nj_DrawObjectEnvMap, ring);
        guest_call(ctx, K_Nj_SetMaterialNoLight, self + LOCKON_SUB48, table + (found << 4));
        const u32 inner = guest_call(ctx, K_Global_Get58c0);
        guest_call(ctx, K_Nj_DrawObjectEnvMap, inner);
        guest_call(ctx, K_ParticleCtrl_CopyRgba_Thunk9, self + LOCKON_SUB48);
        guest_call(ctx, K_Nj_PopMatrix);
        guest_call(ctx, K_Fog_Enable);
        guest_call(ctx, K_Nj_PopMatrix);
    } while (0);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TLockOnCursor_Render(this) (original: 0x8009CDBC, 82 ins): in split screen only when the
 * target player's owner is the local player, else not when bit 0x10 of Obj_Get1C(...) is set.  For
 * each of 4 action entries (0x124 bytes from +0x5C; skipped when TestNotBit2 is 0) walks its target
 * list (count at entry +0x9C, 12-byte records) and, for records without flags 1 / 2, with an id !=
 * 0xFFFF and a found field object (halfword +0 -> FindById; its table +0xA4 + 0x2C * (s16)(+2)),
 * draws the marker (this, node, action kind, action id).  Draws. */
void port_TLockOnCursor_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (guest_call(ctx, K_SplitScreen_IsActive) != 0) {
        const u32 tp = guest_call(ctx, K_TLockOnCursor_GetTargetPlayer, self);
        const u32 owner = guest_call(ctx, K_Stub_Return0_ThunkB, tp);
        if (guest_call(ctx, K_Battle_GetLocalPlayerIndexEx) != owner) return;
    } else {
        const u32 flags = guest_call(ctx, K_Obj_Get1C, LISADDI(-0x7fb5, -0x5d6c));
        if ((flags & 0x10) != 0) return;
    }
    for (u32 a = 0; (s32)a < 4; a++) {
        const u32 entry = guest_call(ctx, K_TLockOnCursor_GetEntry124, self, a);
        if (guest_call(ctx, K_Record_TestNotBit2_Thunk, entry) == 0) continue;
        const u32 count = guest_call(ctx, K_TLockOnCursor_GetU32At0, entry + LOCKON_CANDIDATE_ARRAY);
        u32 rec = guest_call(ctx, K_TItemObject_Entry_At, entry + LOCKON_CANDIDATE_ARRAY, 0);
        for (u32 i = 0; (s32)i < (s32)count; i++, rec += 0xc) {
            if (guest_call(ctx, K_TLockOnCursor_TestFlag1, rec) != 0) continue;
            if (guest_call(ctx, K_TLockOnCursor_TestFlag2, rec) != 0) continue;
            const u32 rid = guest_call(ctx, K_TItemObject_Entry_GetId, rec);
            if ((rid & 0xFFFF) == 0xFFFF) continue;
            const u32 obj = guest_call(ctx, K_FieldObj_FindById, g_u16(ctx, rec));
            if (obj == 0) continue;
            const u32 node = g_u32(ctx, obj + FIELDOBJ_SPHERES) + (u32)(g_s16(ctx, rec + 2) * SPHERE_STRIDE);
            if (node == 0) continue;
            const u32 id = guest_call(ctx, K_TLockOnCursor_Action_GetId, entry) & 0xFF;
            const u32 kind = guest_call(ctx, K_TLockOnCursor_Action_GetKind, entry) & 0xFF;
            guest_call(ctx, K_TLockOnCursor_DrawMarker, self, node, kind, id);
        }
    }
}

/* PSO3_TObjPlayer_DrawMotionWithCallback(this, motion, callback, f1 frame) (original: 0x800A03F0, 34 ins):
 * returns 0 without a motion (r4) or a model (+0x34).  Otherwise alt-interp on, stores `callback` at
 * r13-0x588C, sets the motion callback LISADDI(-0x7ff6,0x558), draws (model, motion, f1 = frame),
 * clears the callback, alt-interp off; returns 1.  Draws. */
void port_TObjPlayer_DrawMotionWithCallback(CPUState* ctx) {
    const u32 self = ctx->gpr[3], motion = ctx->gpr[4], cb = ctx->gpr[5];
    const f64 frame = ctx->fpr[1];
    if (motion == 0 || g_u32(ctx, self + PLY_MODEL) == 0) { ctx->gpr[3] = 0; return; }
    guest_call(ctx, K_Nj_MotionRotAltInterpOn);
    g_w32(ctx, G_GAME_MOTION_MTX_OUT, cb);
    guest_call(ctx, K_Nj_SetMotionCallback, LISADDI(-0x7ff6, 0x558));
    setf(ctx, 1, frame);
    guest_call(ctx, K_Nj_PushAndPopMatrix_Thunk, g_u32(ctx, self + PLY_MODEL), motion);
    guest_call(ctx, K_Nj_SetMotionCallback, 0);
    guest_call(ctx, K_Nj_MotionRotAltInterpOff);
    ctx->gpr[3] = 1;
}

/* PSO3_TObjPlayer_DrawBodyAtPos(this, scale) (original: 0x800CD4E8, 28 ins): the body at its own
 * position: translate to GetPosPtr, rotate Y (+0x60), DrawMotionWithCallback(this, +0xF8, +0xE0, f1). */
void port_TObjPlayer_DrawBodyAtPos(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const f64 f31 = ctx->fpr[1];
    guest_call(ctx, K_Nj_PushMatrix);
    const u32 pos = guest_call(ctx, K_TObjFieldBase_GetPosPtr, self);
    guest_call(ctx, K_Nj_TranslateV, 0, pos);
    guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, self + PLY_YAW));
    setf(ctx, 1, f31);
    guest_call(ctx, K_TObjPlayer_DrawMotionWithCallback, self, g_u32(ctx, self + PLY_MOTION), g_u32(ctx, self + PLY_MOTION_CALLBACK));
    guest_call(ctx, K_Nj_PopMatrix);
}

/* PSO3_TObjPlayer_DrawBodyAtPosDefault(this) (original: 0x800CD558, 25 ins): as DrawBodyAtPos with the
 * pool float -0x69B8 as the scale argument. */
void port_TObjPlayer_DrawBodyAtPosDefault(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_Nj_PushMatrix);
    const u32 pos = guest_call(ctx, K_TObjFieldBase_GetPosPtr, self);
    guest_call(ctx, K_Nj_TranslateV, 0, pos);
    guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, self + PLY_YAW));
    const u32 mot = g_u32(ctx, self + PLY_MOTION);
    setf(ctx, 1, pl(ctx, POOL_0_0));
    guest_call(ctx, K_TObjPlayer_DrawMotionWithCallback, self, mot, g_u32(ctx, self + PLY_MOTION_CALLBACK));
    guest_call(ctx, K_Nj_PopMatrix);
}

/* PSO3_TObjPlayer_ShowWeapon(this) (original: 0x800CFB6C, 9 ins): ClearFlags334(this, 0x1000). */
void port_TObjPlayer_ShowWeapon(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_TObjPlayer_ClearFlags334, ctx->gpr[3], 0x1000);
}

/* PSO3_TObjPlayer_DispatchActionUse(this, action) (original: 0x800D0044, 94 ins): the action-use
 * menu entry -> game call.  0..7 = TryUseItem(this, 3, a, b) with (a,b) = (0,0) (0,1) (0,2) (1,0) (1,1)
 * (1,2) (6,0) (6,1); 8 = UseInventoryItemByCode(this, 3, 3); 9 = (3, 4); 10 = clear the slot list at
 * +0x428 then (3, 5); 11 = (3, 7); 12 = (3, 8); 13..16 = SendSub83_UseClassSkill(this, 0..3).  Any
 * action > 0x10 returns 0.  Returns the callee's result. */
void port_TObjPlayer_DispatchActionUse(CPUState* ctx) {
    const u32 self = ctx->gpr[3], act = ctx->gpr[4];
    static const u8 use_a[8] = { 0, 0, 0, 1, 1, 1, 6, 6 };
    static const u8 use_b[8] = { 0, 1, 2, 0, 1, 2, 0, 1 };
    if (act > 0x10) { ctx->gpr[3] = 0; return; }
    if (act < 8) {
        ctx->gpr[3] = guest_call(ctx, K_TObjPlayer_TryUseItem, self, 3, use_a[act], use_b[act]);
    } else if (act <= 12) {
        static const u8 code[5] = { 3, 4, 5, 7, 8 };
        if (act == 10) guest_call(ctx, K_PlySlotList10_Clear, self + PLY_SLOT_LIST);
        ctx->gpr[3] = guest_call(ctx, K_TObjPlayer_UseInventoryItemByCode, self, 3, code[act - 8]);
    } else {
        ctx->gpr[3] = guest_call(ctx, K_TObjPlayer_SendSub83_UseClassSkill, self, act - 13);
    }
}

/* PSO3_Player_ShowLevelUpEffect(player, text) (original: 0x800D3DD8, 62 ins): plays the level-up SE
 * (if state 1), creates the 0x60-byte small-help font window (player id, -1, 0x3C, text), the delayed
 * particle, the follow effect (0x64 bytes; colours written into the globals 0x804A0680 / 0x804A0780
 * from pool floats) and the light flash for the player. */
void port_Player_ShowLevelUpEffect(CPUState* ctx) {
    const u32 self = ctx->gpr[3], text = ctx->gpr[4];
    guest_call(ctx, K_TObjPlayer_PlaySeIfState1, self);
    u32 w = guest_call(ctx, K_Heap_Alloc, 0x60);
    if (w != 0) {
        const u32 id = guest_call(ctx, K_TObjFieldBase_GetU16_1C, self);
        guest_call(ctx, K_TFontSmallHelp_Ctor, w, id & 0xFFFF, 0xFFFFFFFFu, 0x3c, text);
    }
    const u32 id2 = guest_call(ctx, K_TObjFieldBase_GetU16_1C, self);
    guest_call(ctx, K_TPlyOnCountOver_DelayedParticle20_New, id2);
    const f64 f4 = pl(ctx, POOL_0_0), f3 = pl(ctx, POOL_M1_0), f2 = pl(ctx, POOL_1_0), f1 = pl(ctx, POOL_0_8), f0 = pl(ctx, POOL_0_63);
    const u32 a = G_COLL_SCRATCH, b = 0x804A0780u;
    stfs(ctx, a + 0, f4);
    stfs(ctx, a + 4, f3);
    stfs(ctx, a + 8, f4);
    stfs(ctx, b + 0, f2);
    stfs(ctx, b + 4, f2);
    stfs(ctx, b + 8, f1);
    stfs(ctx, b + 0xc, f0);
    const u32 e = guest_call(ctx, K_Heap_Alloc, 0x64);
    if (e != 0) {
        setf(ctx, 1, pl(ctx, POOL_0_2));
        guest_call(ctx, K_TTecFollowEffect_Ctor, e, b, a, 0xa, self, g_u32(ctx, G_GAME_OBJ_ROOT_C));
    }
    const u32 id3 = guest_call(ctx, K_TObjFieldBase_GetU16_1C, self);
    setf(ctx, 1, pl(ctx, POOL_1_0));
    setf(ctx, 2, pl(ctx, POOL_0_5));
    guest_call(ctx, K_LightFlash_AddOrUpdate, id3 & 0xFFFF);
}

/* PSO3_TObjPlayer_DrawWeaponOrDefault(this) (original: 0x800D6C94, 27 ins): the weapon slot object
 * (Item_GetSlotKind3(this)) draws itself through its vtable +0x78; without one the player's vtable
 * +0x104 (this, 0x24, buf) fills a 4-word buffer in the frame and TEffGuard_Create(buf) is called.
 * Returns the callee's result. */
void port_TObjPlayer_DrawWeaponOrDefault(CPUState* ctx) {
    enum { FRAME = 0x20 };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    const u32 w = guest_call(ctx, K_Item_GetSlotKind3, self);
    if (w != 0) {
        ctx->gpr[3] = guest_call(ctx, vfn(ctx, w, 0x78), w);
    } else {
        guest_call(ctx, vfn(ctx, self, VT_GET_POS), self, 0x24, sp + STK_DRAW_BUF);
        ctx->gpr[3] = guest_call(ctx, K_TEffGuard_Create, sp + STK_DRAW_BUF);
    }
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TObjPlayer_DrawShadowQuad(this, scale, arg) (original: 0x800D80B8, 52 ins): the player's
 * ground-shadow quad: the position virtual (+0x104: this, 1, frame+0x10) gives the foot position;
 * Vec3_ToAngles(this+0x248) gives two angles; translate (x, y = +0x3C + pool, z), rotate Z / X / Y
 * (+0x60), X by -0x4000; an optional scale vector (x, z, pool) and Screen_DrawBorderQuads(arg). */
void port_TObjPlayer_DrawShadowQuad(CPUState* ctx) {
    enum { FRAME = 0x30 };
    const u32 self = ctx->gpr[3], scale = ctx->gpr[4], arg = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, FRAME);
    guest_call(ctx, vfn(ctx, self, VT_GET_POS), self, 1, sp + STK_SHADOW_FOOT);
    guest_call(ctx, K_Nj_PushMatrix);
    guest_call(ctx, K_Vec3_ToAngles, self + 0x248, sp + STK_SHADOW_ANGLE_X, sp + STK_SHADOW_ANGLE_Z);
    const f64 f2 = pl(ctx, POOL_0_3), f0 = lfs(ctx, self + PLY_POS_Y);
    const f64 f1 = lfs(ctx, sp + STK_SHADOW_FOOT);
    const f64 f3 = lfs(ctx, sp + STK_SHADOW_FOOT_Z);
    setf(ctx, 1, f1); setf(ctx, 2, fadds(f2, f0)); setf(ctx, 3, f3);
    guest_call(ctx, K_Nj_TranslateM, 0);
    guest_call(ctx, K_Nj_RotateZ, 0, g_u32(ctx, sp + STK_SHADOW_ANGLE_Z));
    guest_call(ctx, K_Nj_RotateX, 0, g_u32(ctx, sp + STK_SHADOW_ANGLE_X));
    guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, self + PLY_YAW));
    guest_call(ctx, K_Nj_RotateX, 0, 0xFFFFC000u);
    if (scale != 0) {
        setf(ctx, 1, lfs(ctx, scale));
        setf(ctx, 2, lfs(ctx, scale + 8));
        setf(ctx, 3, pl(ctx, POOL_1_0));
        guest_call(ctx, K_Nj_Scale, 0);
    }
    guest_call(ctx, K_Screen_DrawBorderQuads, arg);
    guest_call(ctx, K_Nj_PopMatrix);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TObjPlayer_DrawModel(this, mode) (original: 0x800D8368, 90 ins): the player model itself:
 * translate to +0x38 with y raised by the float at +0x5FC, rotate Y (+0x60), the optional item-mag
 * scale (+0x5B0 test bit 1), material (+0x608 RGBA), Nj_Control3D(8), transparency material, with flag
 * 0x400 of the halfword +4 the constant-attr / white-material setup, texture list +0xCF4; the motion is
 * drawn with blend B (mode == 2, sets +0xB0 bit 0x400) or with the callback (clears it); then the
 * attached parts, material restore, pop, and the shadow quad (scaled when item-mag scale applies). */
void port_TObjPlayer_DrawModel(CPUState* ctx) {
    enum { FRAME = 0x20 };
    const u32 self = ctx->gpr[3], mode = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, FRAME);
    guest_call(ctx, K_Nj_PushMatrix);
    /* position copy, raised by the model y offset */
    guest_call(ctx, K_Vec3_Copy, sp + STK_MODEL_POS, self + PLY_POS);
    {
        const f64 f1 = lfs(ctx, sp + STK_MODEL_POS_Y), f0 = lfs(ctx, self + PLY_Y_RAISE);
        stfs(ctx, sp + STK_MODEL_POS_Y, fadds(f1, f0));
    }
    guest_call(ctx, K_Nj_TranslateV, 0, sp + STK_MODEL_POS);
    guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, self + PLY_YAW));
    /* item-mag scale applies to the model */
    if (guest_call(ctx, K_TItemMag_TestBit1At4, self + PLY_MAG) != 0) {
        const u32 v = guest_call(ctx, K_TObjPlayer_GetScaleVec, self + PLY_MAG);
        setf(ctx, 1, lfs(ctx, v));
        setf(ctx, 2, lfs(ctx, v + 4));
        setf(ctx, 3, lfs(ctx, v + 8));
        guest_call(ctx, K_Nj_Scale, 0);
    }
    /* material, 3D control, transparency */
    guest_call(ctx, K_TParticleCtrl_CopyRgba_Thunk3, self + PLY_MATERIAL);
    guest_call(ctx, K_Nj_Control3D, 8);
    guest_call(ctx, K_TObjPlayer_SetTransparencyMaterial, self);
    if (g_u16(ctx, self + PLY_FLAGS) & 0x400) {
        g_w32(ctx, G_NJ_RENDER_MODE, g_u32(ctx, G_NJ_RENDER_MODE) | 0x810);
        guest_call(ctx, K_Nj_SetConstantAttr, 0xFFFFFFFFu, 0x800);
        guest_call(ctx, K_Nj_SetWhiteMaterial);
    }
    guest_call(ctx, K_Nj_SetTexList, self + PLY_TEXLIST);
    /* draw the motion: blend B for mode 2, else with the callback */
    guest_call(ctx, K_Nj_MotionRotAltInterpOn);
    if ((s32)mode == 2) {
        g_w32(ctx, self + PLY_MOTION_FLAGS, g_u32(ctx, self + PLY_MOTION_FLAGS) | 0x400);
        guest_call(ctx, K_Nj_DrawMotionWithBlendB, self);
    } else {
        g_w32(ctx, self + PLY_MOTION_FLAGS, g_u32(ctx, self + PLY_MOTION_FLAGS) & ~0x400u);
        guest_call(ctx, K_TObjMotion_DrawWithCallback, self);
    }
    guest_call(ctx, K_Nj_MotionRotAltInterpOff);
    /* attached parts, then restore the material and matrix */
    guest_call(ctx, K_TObjPlayer_DrawAttachedParts, self);
    guest_call(ctx, K_Nj_ApplyMaterialState, self + PLY_MATERIAL);
    guest_call(ctx, K_Nj_PopMatrix);
    if (guest_call(ctx, K_TItemMag_TestBit1At4, self + PLY_MAG) != 0) {
        const u32 v = guest_call(ctx, K_TObjPlayer_GetScaleVec, self + PLY_MAG);
        guest_call(ctx, K_TObjPlayer_DrawShadowQuad, self, v, 0);
    } else {
        guest_call(ctx, K_TObjPlayer_DrawShadowQuad, self, 0, 0);
    }
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TObjPlayer_Render(this) (original: 0x800D84D8, 148 ins): the full player render entry.  A
 * hidden / special player gets the body-only draw.  Otherwise the draw scale is the integer from the
 * vtable +0x2C virtual (this, f1..f3 = pool floats) as a float: scale == pool -0x69B8 -> body-only draw
 * (with flag 0x8000000 or-ed in); else with the camera-area bit (0x20 of Obj_Get1C of the object list)
 * set in a special camera area the draw is wrapped in the local-player scissor (SpecialCam setup /
 * EndDraw) and done by TObjPlayer_Draw; otherwise the normal draw. */
void port_TObjPlayer_Render(CPUState* ctx) {
    enum { FRAME = 0x30 };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    if (!player_visible(ctx, self)) {
        player_draw_body_only(ctx, self, false);
        port_frame_leave(ctx, FRAME);
        return;
    }
    setf(ctx, 1, pl(ctx, POOL_150));
    setf(ctx, 2, pl(ctx, POOL_400));
    setf(ctx, 3, pl(ctx, POOL_20));
    const u32 r = guest_call(ctx, vfn(ctx, self, 0x2c), self);
    const f64 f31 = bias_mem(ctx, sp + STK_SCALE_TMP, r, G_GAME_MAGIC_S32_H);
    if (pl(ctx, POOL_0_0) == f31) {
        player_draw_body_only(ctx, self, true);
    } else {
        const u32 flags = guest_call(ctx, K_Obj_Get1C, G_GAME_SPECIALCAM_OBJ);
        if ((flags & 0x20) && guest_call(ctx, K_Scene_IsSpecialCameraArea) != 0) {
            const u32 ok = guest_call(ctx, K_SpecialCam_SetupScissorForLocalPlayer, g_u16(ctx, self + PLY_ID), 1);
            if (ok != 0) {
                setf(ctx, 1, f31);
                guest_call(ctx, K_TObjPlayer_Draw, self);
                guest_call(ctx, K_SpecialCam_EndDraw, 1);
            }
        } else {
            player_draw_normal(ctx, self, f31, sp);
        }
    }
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TObjPlayer_Draw(this, scale) (original: 0x800D8728, 56 ins): the normal in-world draw of the
 * player with the scale argument in f1 (see player_draw_normal). */
void port_TObjPlayer_Draw(CPUState* ctx) {
    enum { FRAME = 0x20 };
    const u32 self = ctx->gpr[3];
    const f64 f31 = ctx->fpr[1];
    const u32 sp = port_frame_enter(ctx, FRAME);
    player_draw_normal(ctx, self, f31, sp);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TObjPlayer_Render2(this) (original: 0x800D8808, 78 ins): the near-distance render pass: when
 * DistXZSq_Thunk(this + 0x38, pool) says near: set enemy flag 0x400, fog off; for a drawable player
 * (see player_visible) the scale from the vtable +0x2C virtual, motion flag clear, DrawModel(this,
 * (int)scale), material / transparency / extras wrap-up; fog on and clear enemy flag 0x400. */
void port_TObjPlayer_Render2(CPUState* ctx) {
    enum { FRAME = 0x30 };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    setf(ctx, 1, pl(ctx, POOL_10));
    if (guest_call(ctx, K_DistXZSq_Thunk, self + PLY_POS) != 0) {
        guest_call(ctx, K_TObjEnemy_SetFlag400, self);
        guest_call(ctx, K_Fog_Disable);
        if (player_visible(ctx, self)) {
            setf(ctx, 1, pl(ctx, POOL_150));
            setf(ctx, 2, pl(ctx, POOL_400));
            setf(ctx, 3, pl(ctx, POOL_20));
            const u32 r = guest_call(ctx, vfn(ctx, self, 0x2c), self);
            const f64 f31 = bias_mem(ctx, sp + STK_SCALE_TMP, r, G_GAME_MAGIC_S32_H);
            guest_call(ctx, K_TObjMotion_ClearFlags30, self, 0x8000000u);
            ctiwz(ctx, f31, sp + STK_SCALE_INT);
            guest_call(ctx, K_TObjPlayer_DrawModel, self, g_u32(ctx, sp + STK_SCALE_INT_LO));
            guest_call(ctx, K_TParticleCtrl_CopyRgba_Thunk3, self + PLY_MATERIAL);
            guest_call(ctx, K_TObjPlayer_SetTransparencyMaterial, self);
            guest_call(ctx, K_TObjPlayer_DrawExtra_Nop, self);
            guest_call(ctx, K_Nj_ApplyMaterialState, self + PLY_MATERIAL);
        }
        guest_call(ctx, K_Fog_Enable);
        guest_call(ctx, K_TObjEnemy_ClearFlag400, self);
    }
    port_frame_leave(ctx, FRAME);
}

/* TObjMotion fields (named in readability round 3). */
enum {
    MOTION_END = 0xC4,   /* f32 end frame of the motion */
};

/* PSO3_TObjPlayer_DrawBodyIfControllerState(this) (original: 0x800E1C28, 37 ins): picks the motion
 * (halfword +0xB8) from the controller virtual - Vf60 when bit 1 of the word list at +0x858 is set, else
 * Vf6C - sets it immediately, puts the frame (+0xC0) at +0xC4 minus the pool float, draws the body at its
 * position, pauses the motion and clears motion flag 0x20 (+0xB0). */
void port_TObjPlayer_DrawBodyIfControllerState(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (guest_call(ctx, K_Bits32_Test, self + PLY_CTRL_BITS, 1) != 0)
        g_w16(ctx, self + PLY_MOTION_ID, guest_call(ctx, K_TObjPlayer_Controller_Vf60, self));
    else
        g_w16(ctx, self + PLY_MOTION_ID, guest_call(ctx, K_TObjPlayer_Controller_Vf6C, self));
    guest_call(ctx, K_TObjMotion_SetMotionImmediate, self, (u32)g_s16(ctx, self + PLY_MOTION_ID));
    stfs(ctx, self + PLY_MOTION_FRAME, fsubs(lfs(ctx, self + MOTION_END), pl(ctx, POOL_1_0_B)));
    setf(ctx, 1, lfs(ctx, self + PLY_MOTION_FRAME));
    guest_call(ctx, K_TObjPlayer_DrawBodyAtPos, self);
    guest_call(ctx, K_TObjMotion_PauseMotion, self);
    g_w32(ctx, self + PLY_MOTION_FLAGS, g_u32(ctx, self + PLY_MOTION_FLAGS) & ~0x20u);
}

/* PSO3_TObjPlayer_ShowWeapon_Thunk(this) (original: 0x80107790, 8 ins): TObjPlayer_ShowWeapon(this). */
void port_TObjPlayer_ShowWeapon_Thunk(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_TObjPlayer_ShowWeapon, ctx->gpr[3]);
}

/* PSO3_PlayerData_CompareBlocksDispatch(a, i, b, j) (original: 0x80115E40, 20 ins): i >= 4 and j <= 3 ->
 * CompareBlocks2; i <= 3 and j >= 4 -> CompareBlocks; otherwise 0.  (signed compares) */
void port_PlayerData_CompareBlocksDispatch(CPUState* ctx) {
    const u32 a = ctx->gpr[3], i = ctx->gpr[4], b = ctx->gpr[5], j = ctx->gpr[6];
    if ((s32)i >= 4 && (s32)j <= 3) ctx->gpr[3] = guest_call(ctx, K_PlayerData_CompareBlocks2, a, i, b, j);
    else if ((s32)i <= 3 && (s32)j >= 4) ctx->gpr[3] = guest_call(ctx, K_PlayerData_CompareBlocks, a, i, b, j);
    else ctx->gpr[3] = 0;
}

/* PSO3_TObjPlayer_DrawExtra_Nop(obj) (original: 0x800D8188): nothing */
void port_TObjPlayer_DrawExtra_Nop(CPUState* ctx) { (void)ctx; }

/* PSO3_TObjPlayer_DrawEnvMapped(obj) (original: 0x800CDBDC): the object env-mapped (the original asks
 * TObjPlayer_IsSubScene0F in scenes 0xE / 0xF and draws the same either way) */
void port_TObjPlayer_DrawEnvMapped(CPUState* ctx) {
    const u32 o = ctx->gpr[3];
    const u32 s31 = frame31(ctx, o);
    if (guest_call(ctx, PSO3_Scene_GetCurrent) == 0xE || guest_call(ctx, PSO3_Scene_GetCurrent) == 0xF)
        guest_call(ctx, PSO3_TObjPlayer_IsSubScene0F);
    guest_call(ctx, PSO3_Nj_DrawObjectEnvMap, o);
    leave31(ctx, s31);
}

/* PSO3_TObjPlayer_DrawAttachedParts(obj) (original: 0x800D818C): the player's attached parts, each in
 * its bone's matrix: +0x8B4 env-mapped at entry 0x3A (texture list +0xB88); +0x8B0 env-mapped at entry
 * 0x3B (texture list +0xA1C, texture 0x1F flagged); +0x8AC drawn tinted at entry 0x3B - its 0x50-byte
 * record (+0x85C) copied with the three colour halves scaled by +0x628 / +0x62C / +0x630, through the
 * material (+0x608, TItem_GetF1C) - each closed by the blend back to source alpha */
void port_TObjPlayer_DrawAttachedParts(CPUState* ctx) {
    const u32 o = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x90);
    u32 s[2];
    stmw(ctx, f + 0x88, 30, s);
    ctx->gpr[30] = o;
    /* part A: env-mapped, bone entry 0x3A */
    if (rd(ctx, o + PLY_PART_A) != 0) {
        if (attached_part_begin(ctx, o, 0x3A, 0xB88)) guest_call(ctx, PSO3_Nj_SetWhiteMaterial);
        guest_call(ctx, PSO3_TObjPlayer_DrawEnvMapped, rd(ctx, o + PLY_PART_A));
        guest_call(ctx, PSO3_Nj_SetBlendSrcAlpha);
        guest_call(ctx, PSO3_Nj_PopMatrix);
    }
    /* part B: env-mapped, bone entry 0x3B, texture 0x1F flagged */
    if (rd(ctx, o + PLY_PART_B) != 0) {
        if (attached_part_begin(ctx, o, 0x3B, 0xA1C)) guest_call(ctx, PSO3_Nj_SetWhiteMaterial);
        guest_call(ctx, PSO3_Nj_SetTexNumAndFlag, 0x1F);
        guest_call(ctx, PSO3_Nj_DrawObjectEnvMap, rd(ctx, o + PLY_PART_B));
        guest_call(ctx, PSO3_Nj_ResetTexNumAndFlag);
        guest_call(ctx, PSO3_Nj_SetBlendSrcAlpha);
        guest_call(ctx, PSO3_Nj_PopMatrix);
    }
    /* tinted part: scale the record colours, then draw env-mapped tinted */
    if (rd(ctx, o + PLY_PART_TINT) != 0) {
        const int white = attached_part_begin(ctx, o, 0x3B, 0xA1C);
        ctx->gpr[31] = (u32)white;
        guest_call(ctx, PSO3_Nj_SetTexNumAndFlag, 0x1F);
        for (u32 i = 0; i < 0x50; i += 4) mem_write32(ctx, f + 8 + i, rd(ctx, o + PLY_TINT_REC + i));
        const f64 magic = lfd_at(ctx, GAME_MAGIC_S32_H);
        static const u32 at[3] = { 0x4A, 0x4C, 0x4E }, scl[3] = { 0x628, 0x62C, 0x630 }, mg[3] = { 0x58, 0x68, 0x78 }, cv[3] = { 0x60, 0x70, 0x80 };
        s32 h[3];
        for (u32 i = 0; i < 3; i++) h[i] = (s32)(s16)mem_read16(ctx, f + at[i]);
        for (u32 i = 0; i < 3; i++) {
            mem_write32(ctx, f + mg[i], 0x43300000u); mem_write32(ctx, f + mg[i] + 4, (u32)h[i] ^ 0x80000000u);
            set_both(ctx, 0, (f64)fs(lfd_at(ctx, f + mg[i]), magic));
            R_LFS(1, o + scl[i]); R_FMULS(0, 0, 1);
            mem_write16(ctx, f + at[i], (u16)fctiwz_to(ctx, 0, f + cv[i]));
        }
        guest_call(ctx, PSO3_TItem_GetF1C, o + PLY_MATERIAL);
        guest_call(ctx, PSO3_ChrModel_DrawEnvMapTinted, rd(ctx, o + PLY_PART_TINT), f + 8, (u32)white);
        guest_call(ctx, PSO3_Nj_ResetTexNumAndFlag);
        guest_call(ctx, PSO3_Nj_SetBlendSrcAlpha);
        guest_call(ctx, PSO3_Nj_PopMatrix);
    }
    lmw(ctx, 30, s);
    port_frame_leave(ctx, 0x90);
}
