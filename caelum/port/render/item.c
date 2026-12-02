/* item.c - render: 105 port(s), split out of hand_drwb.c, hand_scrb.c; the original headers are in
 * caelum/port/_split_done/. See port.h for the rules of a port. */

#include "port.h"

#define SCRB_ITEMBUF      SMALL_DATA(-0x5B34)

#define SCRB_ITEMBUF_TMP  SMALL_DATA(-0x5B38)

#include "layout.h"
/* TObject fields (named in readability round 3). */
enum {
    OBJ_VTABLE = 0x18,   /* vtable pointer */
};


/* `lis rX, hi` followed by `addi rY, rX, lo` (both as the disassembly prints them: signed) */
#define LISADDI(hi, lo) ((((u32)(hi) & 0xFFFFu) << 16) + (u32)(s32)(lo))

   /* (0, f1 x, f2 y, f3 z) */

/* ---- shared item-draw state (small data, r13-relative) ---- */
#define ITEM_COLOR_FLAGS  G_NJ_RENDER_MODE   /* current Nj color flags word (bit 0x10 = constant material) */

#define ITEM_COLOR_B      G_NJ_CONST_ATTR_A

#define ITEM_COLOR_C      G_NJ_CONST_ATTR_B

#define ITEM_SAVE_FLAGS   G_GAME_SAVED_RENDER_MODE   /* saved copies of the three words above */

#define ITEM_SAVE_B       G_ITEM_SAVE_B

#define ITEM_SAVE_C       G_ITEM_SAVE_C

#define NODE_CB_MODEL     G_GAME_ITEM_MODEL_HOOK   /* DrawNodeTree: per-node model-draw callback (r3 = model) */

#define NODE_CB_NODE      G_GAME_ITEM_NODE_HOOK   /* DrawNodeTree: per-node callback (r3 = node) */

#define NODE_MATRIX_OUT   G_GAME_ITEM_MATRIX_OUT   /* DrawNodeTree: where each node's matrix is stored (+0x30 each) */

#define ITEM_DRAWSTATE    G_GAME_ITEM_BITS   /* bit set: bit 2 = fog off, bit 8 = shadow TEV */

#define NJ_RGBA_CUR       LISADDI(-0x7fac, -0x2c90)     /* the current material colour (4 floats) */

#define NJ_RGBA_SAVE      LISADDI(-0x7fb6, 0x660)       /* the buffer the originals save it into */

static const u32 K_scrb_Heap_Alloc     = PSO3_Heap_Alloc_80134514;

  /* (size) -> block */
static const u32 K_scrb_OperatorNew    = PSO3_OperatorNew_800A5494;

  /* (size) */
static const u32 K_scrb_OperatorDelete = PSO3_OperatorDelete_800A546C;

  /* (p) */
static const u32 K_scrb_TObject_Ctor   = PSO3_TObject_Ctor_80134A60;

 /* (list head) */
static const u32 K_scrb_TmpBuf_Alloc   = PSO3_TmpBuf_Alloc;

  /* (key string) -> buffer or 0 */
static const u32 K_scrb_TmpBuf_ReleaseByKey = PSO3_TmpBuf_ReleaseByKey;

static const u32 K_scrb_GetGlobal5DDC  = PSO3_GetGlobal5DDC_8001B7E0;

static const u32 K_scrb_ItemBuff_Release = PSO3_ItemBuff_Release;

static const u32 K_scrb_Kbd_ReadQueuedText = PSO3_Kbd_ReadQueuedText;

static const u32 K_scrb_UIObject_SetFlag0x10 = PSO3_UIObject_SetFlag0x10_80018538;

  /* debug message: out of memory */
static const u32 K_scrb_KEY_ItemBuf    = G_KEY_ITEM_BUF;

  /* vtable word stored at +0x18 of those objects */
static const u32 K_scrb_Vtbl_ReverseTech = VTABLE_TItemReverseTechCtrl;

static const u32 K_scrb_CheatTable     = G_CHEAT_TABLE;

/* File server task record fields (the record at SMALL_DATA(-0x5C00)) */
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

static const u32 K_Nj_Begin2D           = PSO3_Nj_Begin2D_8038D610;

static const u32 K_Nj_End2D             = PSO3_Nj_End2D_8038D650;

static const u32 K_Nj_SetSpriteTexAndColor = PSO3_Nj_SetSpriteTexAndColor_8038D904;

 /* (tex, rgba) */
static const u32 K_Nj_DrawSpriteQuad    = PSO3_Nj_DrawSpriteQuad_8038D670;

   /* (dst, src) */
static const u32 K_Nj_PushMatrixFrom    = PSO3_Nj_PushMatrixFrom_80387E78;

static const u32 K_Nj_PushMatrix        = PSO3_Nj_PushMatrix_803881B4;

static const u32 K_Nj_PopMatrix         = PSO3_Nj_PopMatrix_80388200;

static const u32 K_Nj_RotateX           = PSO3_Nj_RotateX_80387D2C;

   /* (0, angle) */
static const u32 K_Nj_RotateY           = PSO3_Nj_RotateY_80387898;

static const u32 K_Nj_RotateZ           = PSO3_Nj_RotateZ_80387920;

static const u32 K_BinModel_GetEntryAndAux = PSO3_BinModel_GetEntryAndAux;

 /* (id, &entry, &aux) */
static const u32 K_TParticleCtrl_CopyRgba = PSO3_TParticleCtrl_CopyRgba_80035654;

 /* (dst, src): 4 floats */
static const u32 K_Nj_SetModel          = PSO3_Nj_SetModel_8009EDC8;

static const u32 K_Fog_Disable          = PSO3_Fog_Disable_800FB938;

static const u32 K_Fog_Enable           = PSO3_Fog_Enable_800FB95C;

static const u32 K_Nj_SetTexListIfNotNull = PSO3_Nj_SetTexListIfNotNull_80149E50;

static const u32 K_Nj_Translate         = PSO3_Nj_Translate_80388288;

   /* (vec3*) */
static const u32 K_Nj_SetConstantMaterial = PSO3_Nj_SetConstantMaterial_8038D528;

static const u32 K_Nj_DrawModel         = PSO3_Nj_DrawModel_80389BF0;

static const u32 K_Nj_DrawObject        = PSO3_Nj_DrawObject_80389B50;

static const u32 K_Nj_SetBlendSrcAlpha  = PSO3_Nj_SetBlendSrcAlpha_8009F584;

static const u32 K_Call38af88With804a07d8 = PSO3_Call38af88With804a07d8_8009ED9C;

static const u32 K_TItem_TestFlagsDC    = PSO3_TItem_TestFlagsDC;

   /* (this, mask) */
static const u32 K_TItem_BeginNoFog     = PSO3_TItem_BeginNoFog_8005C86C;

static const u32 K_Bits32_Test          = PSO3_Bits32_Test_8001968C;

static const u32 K_Bits32_Set           = PSO3_Bits32_Set;

static const u32 K_Gfx_SetupShadowTev   = PSO3_Gfx_SetupShadowTev_800316FC;

static const u32 K_TItem_DrawNodeTree   = PSO3_TItem_DrawNodeTree_8005CFA0;

static const u32 K_TObject_IsAliveChain = PSO3_TObject_IsAliveChain_8013453C;

static const u32 K_TObjEnemy_SetFlag400 = PSO3_TObjEnemy_SetFlag400_800499F0;

static const u32 K_TObjEnemy_ClearFlag400 = PSO3_TObjEnemy_ClearFlag400_800499E0;

static const u32 K_TItem_GetEquipState  = PSO3_TItem_GetEquipState_8005BC60;

static const u32 K_Scene_IsBattleOrSubOutsideList = PSO3_Scene_IsBattleOrSubOutsideList;

static const u32 K_Nj_Scale             = PSO3_Nj_Scale_803871E0;

static const u32 K_Nj_RotateXYZ = PSO3_Nj_RotateXYZ_80388080;

           /* (angles3*, 1 = ZYX order flag) */
static const u32 K_TestFlagsAt30 = PSO3_TestFlagsAt30_8000EFEC;

          /* (obj, mask) */
static const u32 K_Nj_DrawMotion = PSO3_Nj_DrawMotion_8038AFF0;

static const u32 K_TItem_GetIfKind2 = PSO3_TItem_GetIfKind2;

static const u32 K_ByteSwap16InPlace_Thunk12 = PSO3_ByteSwap16InPlace_Thunk12;

static const u32 K_ByteSwap16InPlace_Thunk13 = PSO3_ByteSwap16InPlace_Thunk13;

static const u32 K_ByteSwap16InPlace_Thunk14 = PSO3_ByteSwap16InPlace_Thunk14;

/* =====================================================================================
 *  Mag items
 * ===================================================================================== */

static const u32 K_TItem_TestFlag40            = PSO3_TItem_TestFlag40_8005C534;

static const u32 K_TItemMag_TestBit1At4        = PSO3_TItemMag_TestBit1At4;

static const u32 K_TItemMag_GetF8              = PSO3_TItemMag_GetF8;

static const u32 K_TItemMag_IsFlag40Clear      = PSO3_TItemMag_IsFlag40Clear;

static const u32 K_TItemMag_ScaleF_C8          = PSO3_TItemMag_ScaleF_C8;

   /* (obj, f1 factor) */
static const u32 K_TItemEquipBase_GetOwnerF608 = PSO3_TItemEquipBase_GetOwnerF608_8005C5D8;

   /* -> f1 */
static const u32 K_ItemMag_SetFade             = PSO3_ItemMag_SetFade_801D70B8;

   /* (f1) */
static const u32 K_ParticleCtrl_CopyRgba_Thunk3 = PSO3_ParticleCtrl_CopyRgba_Thunk3_801D7228;

static const u32 K_TParticleCtrl_CopyRgbaViaThunk4 = PSO3_TParticleCtrl_CopyRgbaViaThunk4_801D707C;

static const u32 K_TParticleCtrl_CopyRgba_Thunk2 = PSO3_TParticleCtrl_CopyRgba_Thunk2_801D71DC;

static const u32 K_TItemMag_TestFlags64        = PSO3_TItemMag_TestFlags64;

static const u32 K_TItemMagGrowEff_ClearFlags64 = PSO3_TItemMagGrowEff_ClearFlags64;

static const u32 K_TItemMag_OwnerFlag334Bit9_Thunk = PSO3_TItemMag_OwnerFlag334Bit9_Thunk;

static const u32 K_Nj_CalcPointCur = PSO3_Nj_CalcPointCur_80387F0C;

        /* (out3*, in3*) */
static const u32 K_TItemMagSub_SetupDrawMatrix = PSO3_TItemMagSub_SetupDrawMatrix;

static const u32 K_TItemMag_Is324Eq7 = PSO3_TItemMag_Is324Eq7;

static const u32 K_TItemMagSub_GetFacingYawWithLean = PSO3_TItemMagSub_GetFacingYawWithLean;

static const u32 K_Nj_Func803870F0 = 0x803870F0u;

        /* (0, x, y, z) integer triple */
static const u32 K_Nj_SetMotionCallback = PSO3_Nj_SetMotionCallback_80394100;

static const u32 K_Nj_MotionRotAltInterpOn = PSO3_Nj_MotionRotAltInterpOn_80393FE4;

static const u32 K_Nj_MotionRotAltInterpOff = PSO3_Nj_MotionRotAltInterpOff_80393FF0;

static const u32 K_Nj_DrawMotionEnvMap = PSO3_Nj_DrawMotionEnvMap_80393F14;

    /* (obj, anim, f1 frame) */
static const u32 K_Nj_Func8038AFC8 = 0x8038AFC8u;

static const u32 K_Nj_SetWhiteMaterial = PSO3_Nj_SetWhiteMaterial_8009EC28;

static const u32 K_TItem_IsSphereOnScreen = PSO3_TItem_IsSphereOnScreen;

 /* (pos3*, f1, f2) */
static const u32 K_TCFigure_BeginBoneCapture = PSO3_TCFigure_BeginBoneCapture_80211AA8;

static const u32 K_CardFigure_BeginOverlayDraw = PSO3_CardFigure_BeginOverlayDraw_80211570;

static const u32 K_CardFigure_EndOverlayDraw = PSO3_CardFigure_EndOverlayDraw_802110C4;

static const u32 K_TItemProShield_DrawOnOwner = PSO3_TItemProShield_DrawOnOwner;

static const u32 K_Object_GetSigned179 = PSO3_Object_GetSigned179_80065BBC;

static const u32 K_TObjPlayer_GetEntry30 = PSO3_TObjPlayer_GetEntry30_8005A6E8;

static const u32 K_TItemShootModel_IsValid = PSO3_TItemShootModel_IsValid;

static const u32 K_Pair_CallBoth = PSO3_Pair_CallBoth_80149638;

/* =====================================================================================
 *  Weapon / equipment item draws (TItemEquip family)
 * ===================================================================================== */

static const u32 K_TItemEquip_DrawModel      = PSO3_TItemEquip_DrawModel_8007B67C;

   /* (this) */
static const u32 K_TItemEquip_GetAttachNodePos = PSO3_TItemEquip_GetAttachNodePos;

 /* (this, out3*) */
static const u32 K_TItemEquip_CallWithSlot   = PSO3_TItemEquip_CallWithSlot_8007B970;

   /* (this, mask) -> flags & mask */
static const u32 K_Item_GetGlobal5B60        = PSO3_Item_GetGlobal5B60_8007AFBC;

   /* lwz r13-0x5B60 */
static const u32 K_Nj_ScaleV                 = PSO3_Nj_ScaleV_80388228;

   /* (vec3*) */
static const u32 K_TItemEquipBase_GetByteEE  = PSO3_TItemEquipBase_GetByteEE;

static const u32 K_TItemWeapon_UpdateTrailEffect = PSO3_TItemWeapon_UpdateTrailEffect_800794B8;

 /* (this, which) */
static const u32 K_TObj_GetModelNodePos      = PSO3_TObj_GetModelNodePos_8007B54C;

/* ---- weapon draw transforms, part 2 ---- */
static const u32 K_Flags_AndNot       = PSO3_Flags_AndNot_8001967C;

   /* (word*, mask): *word &= ~mask */
static const u32 K_Nj_GetMatrix       = PSO3_Nj_GetMatrix_80386FE8;

   /* (matrix*) */
static const u32 K_Nj_TranslateM      = PSO3_Nj_TranslateM_80387CA8;

   /* (0, f1 x, f2 y, f3 z) */
static const u32 K_Nj_Func803875F8    = 0x803875F8u;

   /* (0, 6 floats*) */
static const u32 K_Counter_AddWrap64k = PSO3_Counter_AddWrap64k;

   /* (word*, delta) */
static const u32 K_TItemType19_Get_1F0 = PSO3_TItemType19_Get_1F0;

static const u32 K_TItemType19_Set_1F0 = PSO3_TItemType19_Set_1F0;

static const u32 K_TItemType19_RollChance = PSO3_TItemType19_RollChance;

static const u32 K_Object_Get24F = PSO3_Object_Get24F;

/* copy `n` pairs of words, the pair k being the words at base+4+8k and base+8+8k (the PowerPC
 * lwz / lwzu loop of the original; both are read before either is written) */
static void scrb_copy_pairs(CPUState* ctx, u32 dst, u32 src, u32 base, u32 n) {
    for (u32 k = 0; k < n; k++) {
        const u32 o = base + 4 + 8 * k;
        const u32 a = g_u32(ctx, src + o), b = g_u32(ctx, src + o + 4);
        g_w32(ctx, dst + o, a);
        g_w32(ctx, dst + o + 4, b);
    }
}

static void scrb_copy_word(CPUState* ctx, u32 dst, u32 src, u32 off) {
    g_w32(ctx, dst + off, g_u32(ctx, src + off));
}

/* ---- float helpers: the recompiler's own semantics, on register values (doubles) ---- */
static f64 pl(CPUState* c, u32 off) { return (f64)g_f32(c, GUEST_R2 - off); }

/* Constant-pool offsets (r2 - offset) read through pl(); values read with tools/port_peek.py. */
enum {
    POOL_1_0_REC_SCALE = 0x7390,       /* f32 1.0: numerator of 1/factor that undoes the mag scale */
    POOL_200_0 = 0x74b8,               /* f32 200.0: preloaded into f1 for the floor-item member call */
    POOL_5_0 = 0x74b4,                 /* f32 5.0: preloaded into f2 for the floor-item member call */
    POOL_1_0_ARMOR_Y = 0x744c,         /* f32 1.0: y scale of the armor effect */
    POOL_400_0 = 0x7368,               /* f32 400.0: preloaded into f1 for the on-screen sphere test */
    POOL_20_0 = 0x7364,                /* f32 20.0: preloaded into f2 for the on-screen sphere test */
    POOL_MIN_FADE_MAGSUB = 0x7360,     /* f32 0.1: owner fade float must exceed this to draw the sub-mag */
    POOL_MIN_FADE_SHIELD = 0x7348,     /* f32 0.1: owner fade float must exceed this to draw the shield */
    POOL_MIN_FADE_TYPE58 = 0x7228,     /* f32 0.1: owner fade float must exceed this for the Type58 overlay */
    POOL_MIN_FADE_SWING = 0x7208,      /* f32 0.1: owner fade float must exceed this for the swing overlay */
    POOL_1_0_TYPE03 = 0x7258,          /* f32 1.0: x scale of Type03 */
    POOL_0_1_COOLDOWN_DRAWN = 0x71d0,  /* f32 0.1: child-node scale while the extra model is drawn */
    POOL_1_0_COOLDOWN_REST = 0x71cc,   /* f32 1.0: child-node scale afterwards */
    POOL_0_0_SPEEDSCALE_A = 0x7194,    /* f32 0.0: speed-scale vector x/y/z and +0x18/+0x1C */
    POOL_1_0_SPEEDSCALE_B = 0x71a8,    /* f32 1.0: speed-scale vector +0x14 */
    POOL_0_0_DEPLOY_A = 0x70e0,        /* f32 0.0: x and z of the deploy translate */
    POOL_NEG1_0_DEPLOY_A = 0x70dc,     /* f32 -1.0: y factor of the deploy translate */
    POOL_0_0_TPDRAIN = 0x7060,         /* f32 0.0: x and z of the TP-drain translate */
    POOL_NEG1_0_TPDRAIN = 0x705c,      /* f32 -1.0: y factor of the TP-drain translate */
    POOL_1_0_TYPE07 = 0x7048,          /* f32 1.0: x and z scale of Type07 */
    POOL_0_0_FIVESHOT_B = 0x6fd0,      /* f32 0.0: x and z of the spread-B translate */
    POOL_0_0_DEPLOY_B = 0x6fac,        /* f32 0.0: x and z of the deploy-B translate */
    POOL_NEG1_0_DEPLOY_B = 0x6fa8,     /* f32 -1.0: y factor of the deploy-B translate */
};

/* TItemEquip fields shared by the mag / shield / overlay draws. */
enum {
    EQUIP_OWNER = 0xF0,               /* the owning player object */
    EQUIP_STATE_FLAGS = 0x1A4,        /* bit 2 = fog off, bit 8 = second model drawn */
    EQUIP_MAG_PART0 = 0x1B0,          /* two mag sub-object pointers (+0x1B0 / +0x1B4) */
    EQUIP_COOLDOWN = 0x23C,           /* cooldown counter of the cooldown weapon */
    OWNER_YAW = 0x60,                 /* the owner object's yaw (16-bit angle units) */
    OWNER_MODEL_LIST = 0xDB4,         /* the owner's table of 0x30-byte matrices (model list) */
    OWNER_MAG_BLOCK = 0x5B0,          /* the owner's mag block (bit 1 at +4, float at +8) */
};

/* TItemMagSub (mag sub-object) fields. */
enum {
    MAGSUB_OWNER_ITEM = 0x1C,         /* the mag item that owns the sub-object */
    MAGSUB_OWNER_OBJ = 0x20,          /* the owner object (bounding sphere at +0x2FC, yaw at +0x60) */
    MAGSUB_MODEL = 0x24,
    MAGSUB_MOTION = 0x28,             /* motion for the env-map motion draw */
    MAGSUB_TEXLIST = 0x2C,
    MAGSUB_PARENT = 0x30,             /* optional parent (int position at +0x1C..+0x24) */
    MAGSUB_PARENT_OFS = 0x34,         /* int offset (3 words) added to the parent position */
    MAGSUB_PHASE_6C = 0x6C,           /* cleared before each draw */
    MAGSUB_MOTION_FRAME = 0x80,       /* motion frame (float) */
    MAGSUB_POS_A = 0xA0,              /* first translate (3 floats) */
    MAGSUB_POS_B = 0xAC,              /* second translate (3 floats) */
    MAGSUB_SCALE = 0xC8,              /* uniform scale (float) */
    PARENT_POS = 0x1C,                /* parent: position words (x, y, z at +0x1C, +0x20, +0x24) */
};

/* TItemShootModel fields. */
enum {
    SHOOT_POS = 0x1C,                 /* position (3 floats) */
    SHOOT_ROT = 0x28,                 /* XYZ rotation (3 angles); +0x28 is also the pitch of the model-by-flag draw */
    SHOOT_YAW = 0x2C,
    SHOOT_MODEL = 0x58,
    SHOOT_TEXLIST = 0x5C,
    SHOOT_ROT2 = 0x60,                /* second XYZ rotation */
    SHOOT_PAIR_ARG = 0x70,            /* u16 argument of Pair_CallBoth */
};

/* model-tree node fields. */
enum {
    TREENODE_OFFSET = 0x18,           /* int offset the overlay draws shift */
    TREENODE_CHILD = 0x2C,            /* first child */
    TREENODE_NEXT = 0x30,             /* next sibling */
    TREENODE_MODEL = 0x04,            /* model pointer */
    TREENODE_SCALE = 0x20,            /* scale (3 floats) */
};

/* TItemEffArmor object (names as in sys/obj_enemy_base.c). */
enum {
    EFFARMOR_FIELD_24 = 0x24,         /* f32 passed as f1 to Nj_DrawMotion */
    EFFARMOR_ARG_F1 = 0x28,           /* f32 uniform scale */
    EFFARMOR_POS = 0x2C,              /* position (3 floats) */
    EFFARMOR_COLOUR = 0x38,           /* constant-material RGBA */
    EFFARMOR_STATE = 0x68,            /* yaw (16-bit angle units) */
    EFFARMOR_MODEL = 0x70,            /* motion pair for Nj_DrawMotion (+0x74) */
    EFFARMOR_MODEL_B = 0x74,
    EFFARMOR_MODEL_C = 0x78,          /* texture list */
};

/* TItemEffNeedleBase object. */
enum {
    NEEDLE_COLOUR = 0x1C,             /* constant-material RGBA */
    NEEDLE_ITEM_ID = 0x2C,            /* id of the owning item (must be an equip-state-2 item) */
    NEEDLE_POS = 0x30,                /* position (3 floats) */
    NEEDLE_MODEL = 0x3C,
    NEEDLE_TEXLIST = 0x40,
    NEEDLE_ROT = 0x44,                /* XYZ rotation (3 angles) */
};

/* TItemReverseTechCtrl (cheat-code tracker) and TItemReverseTechBG objects. */
enum {
    REVTECH_VTABLE = 0x18,
    REVTECH_PROGRESS = 0x1C,          /* three s32 matcher progress counters (+0x1C, +0x20, +0x24) */
    REVTECH_BG_TEXLIST = 0x2C,
    REVTECH_BG_SPRITE_TEX = 0x30,
    REVTECH_BG_SPRITE_COLOR = 0x34,
    REVTECH_BG_QUAD = 0x38,           /* sprite quad */
    REVTECH_BG_SCALE = 0x58,          /* f32 passed as f1 to the quad draw */
    CHEAT_ENTRY_SIZE = 0x0C,          /* cheat table entry: +0 letters, +4 length, +8 handler */
    CHEAT_LENGTH = 4,
    CHEAT_HANDLER = 8,
};

/* small-data (r13) globals. */
enum {
    SDA_MAGSUB_CURRENT = -0x5A90,     /* the sub-mag currently being drawn (grow effect) */
    SDA_MAGSUB_PHASE = -0x5A8C,       /* its phase counter */
    SDA_SPEEDSCALE_FLAG = -0x5A30,    /* speed-scale weapon: 1 while the second model draws */
};

/* more object fields. */
enum {
    OBJ_POS = 0x2FC,                  /* the owner object's world position / bounding sphere (as in render/enemy.c) */
    SHIELD_TEXLIST = 0x24,            /* ProShield-style overlay: texture list */
    EQUIP_DRAW_PARAM_220 = 0x220,
    EQUIP_DRAW_PARAM_224 = 0x224,
    EQUIP_DRAW_PARAM_228 = 0x228,
    EQUIP_DRAW_PARAM_22C = 0x22C,
    EQUIP_DRAW_PARAM_234 = 0x234,
    EQUIP_TPDRAIN_FLOAT = 0x27C,      /* TP-drain weapon: float scaled into the translate */
    EQUIP_TPDRAIN_ANGLE = 0x280,      /* TP-drain weapon: Z rotation */
    BALLISTIC_ITEM_ID = 0x1C,         /* id of the owning item */
    BALLISTIC_POS = 0x2C,             /* position (3 floats) */
    BALLISTIC_PITCH = 0x38,
    BALLISTIC_YAW = 0x3C,
    BALLISTIC_ROLL = 0x40,
};

       /* lfs fD, -off(r2) */
static f64 lfs(CPUState* c, u32 a) { return (f64)g_f32(c, a); }

static void stfs(CPUState* c, u32 a, f64 v) { union { f32 f; u32 u; } x; x.f = (f32)v; g_w32(c, a, x.u); }

static void setf(CPUState* c, u32 r, f64 v) { c->fpr[r] = v; c->ps1[r] = v; }

static f64 fmuls(f64 a, f64 b) { return (f64)(f32)(a * b); }

static f64 fdivs(f64 a, f64 b) { return (f64)(f32)(a / b); }

/* a CodeWarrior pointer-to-member call (the tail of __ptmf_scall): `obj` + delta gets the function at
 * +8, or - for a virtual one (+4 >= 0) - entry +4 of the vtable whose pointer sits at that object +
 * (+8).  Returns the callee's r3. */
static u32 ptmf_call(CPUState* ctx, u32 obj, u32 pm) {
    const u32 d = g_u32(ctx, pm), v = g_u32(ctx, pm + 4), fn = g_u32(ctx, pm + 8);
    const u32 self = obj + d;
    ctx->gpr[12] = (s32)v < 0 ? fn : g_u32(ctx, g_u32(ctx, self + fn) + v);
    return guest_call(ctx, ctx->gpr[12], self);
}

/* a virtual call `lwz r12,0x18(this); lwz r12,off(r12); mtctr; bctrl` on the object's vtable (+0x18) */
static u32 vcall18(CPUState* ctx, u32 obj, u32 off) {
    const u32 fn = g_u32(ctx, g_u32(ctx, obj + OBJ_VTABLE) + off);
    ctx->gpr[12] = fn;
    return guest_call(ctx, fn, obj);
}

/* save / restore the three item colour words, as the item draws do around a model draw */
static void item_colors_save(CPUState* ctx) {
    g_w32(ctx, ITEM_SAVE_FLAGS, g_u32(ctx, ITEM_COLOR_FLAGS));
    g_w32(ctx, ITEM_SAVE_B, g_u32(ctx, ITEM_COLOR_B));
    g_w32(ctx, ITEM_SAVE_C, g_u32(ctx, ITEM_COLOR_C));
}

static void item_colors_restore(CPUState* ctx) {
    g_w32(ctx, ITEM_COLOR_B, g_u32(ctx, ITEM_SAVE_B));
    g_w32(ctx, ITEM_COLOR_C, g_u32(ctx, ITEM_SAVE_C));
    g_w32(ctx, ITEM_COLOR_FLAGS, g_u32(ctx, ITEM_SAVE_FLAGS));
}

/* the node-tree draw wrappers: install the per-node callbacks / matrix sink in small data, draw the
 * tree (DrawNodeTree walks the nodes and their siblings), clear the three words, restore blending */
static void node_tree_draw(CPUState* ctx, u32 tree, u32 cbNode, u32 matrixOut, u32 cbModel) {
    g_w32(ctx, NODE_CB_NODE, cbNode);
    g_w32(ctx, NODE_MATRIX_OUT, matrixOut);
    g_w32(ctx, NODE_CB_MODEL, cbModel);
    guest_call(ctx, K_TItem_DrawNodeTree, tree);
    g_w32(ctx, NODE_CB_MODEL, 0);
    g_w32(ctx, NODE_MATRIX_OUT, 0);
    g_w32(ctx, NODE_CB_NODE, 0);
    guest_call(ctx, K_Nj_SetBlendSrcAlpha);
}

/* the two-slot model loop of the mag render passes: for each of the two sub-objects at +0x1B0 /
 * +0x1B4 that exist and have flag 0x40 clear, call its virtual method `vslot` (vtable at +0x18);
 * with `scaled` the object's scale (+0xC8) is multiplied by `factor` around the call and divided
 * back (by 1/factor, constant at r2-0x7390) afterwards */
static void mag_draw_parts(CPUState* ctx, u32 self, u32 scaled, f64 factor, u32 vslot) {
    for (u32 i = 0; i < 2; i++) {
        const u32 slot = EQUIP_MAG_PART0 + i * 4;
        ctx->gpr[28] = i; ctx->gpr[31] = i * 4; ctx->gpr[29] = slot;   /* the originals' loop registers */
        if (g_u32(ctx, self + slot) == 0) continue;
        if (guest_call(ctx, K_TItemMag_IsFlag40Clear, g_u32(ctx, self + slot)) == 0) continue;
        const u32 obj = g_u32(ctx, self + slot);
        ctx->gpr[29] = obj;
        if (scaled != 0) {
            setf(ctx, 1, factor);
            guest_call(ctx, K_TItemMag_ScaleF_C8, obj);
            vcall18(ctx, obj, vslot);
            const f64 inv = fdivs(pl(ctx, POOL_1_0_REC_SCALE), factor);
            setf(ctx, 1, inv);
            guest_call(ctx, K_TItemMag_ScaleF_C8, obj);
        } else {
            vcall18(ctx, obj, vslot);
        }
    }
    ctx->gpr[28] = 2; ctx->gpr[31] = 8;
}

/* 2026-11-19 (sweep 3, card 61): the two mag passes run in the originals' 0x30 frame with their callee-saved
 * registers - r27 = this, r30 = the scale flag, f31 = the factor (fmr: ps0 only), r28/r29/r31 the loop -
 * because callees save them into their frames and later draws read those stack words. */
typedef struct { u32 r[5]; f64 f31; f64 f31b; } MagRegs;
static void mag_enter(CPUState* ctx, MagRegs* s, u32 self) {
    for (u32 r = 27; r <= 31; r++) s->r[r - 27] = ctx->gpr[r];
    s->f31 = ctx->fpr[31]; s->f31b = ctx->ps1[31];
    port_frame_enter(ctx, 0x30);
    ctx->gpr[27] = self;
}
static void mag_leave(CPUState* ctx, const MagRegs* s) {
    for (u32 r = 27; r <= 31; r++) ctx->gpr[r] = s->r[r - 27];
    ctx->fpr[31] = s->f31; ctx->ps1[31] = s->f31b;
    port_frame_leave(ctx, 0x30);
}

/* the motion draw both TItemMagSub renders share: Nj motion callback 0x7FF8FF6C-ish table entry
 * (LISADDI(-0x7ff9,-0x94)), alt-interp on, DrawMotionEnvMap(+0x24, +0x28, f1 = +0x80), interp off,
 * callback cleared */
static void magsub_motion_draw(CPUState* ctx, u32 self) {
    guest_call(ctx, K_Nj_SetMotionCallback, LISADDI(-0x7ff9, -0x94));
    guest_call(ctx, K_Nj_MotionRotAltInterpOn);
    setf(ctx, 1, lfs(ctx, self + MAGSUB_MOTION_FRAME));
    guest_call(ctx, K_Nj_DrawMotionEnvMap, g_u32(ctx, self + MAGSUB_MODEL), g_u32(ctx, self + MAGSUB_MOTION));
    guest_call(ctx, K_Nj_MotionRotAltInterpOff);
    guest_call(ctx, K_Nj_SetMotionCallback, 0);
}

/* the common tail: when grow flag 0x20 is set: fog on, colour state restored, flag cleared */
static void magsub_end_grow(CPUState* ctx, u32 self) {
    if (guest_call(ctx, K_TItemMag_TestFlags64, self, 0x20) != 0) {
        guest_call(ctx, K_Fog_Enable);
        guest_call(ctx, K_TParticleCtrl_CopyRgba, NJ_RGBA_CUR, NJ_RGBA_SAVE);
        g_w32(ctx, ITEM_COLOR_FLAGS, g_u32(ctx, ITEM_SAVE_FLAGS));
        guest_call(ctx, K_TItemMagGrowEff_ClearFlags64, self, 0x20);
    }
}

/* the common body of the shoot-model renders: texture list +0x5C, fog off, translate +0x1C, XYZ
 * rotation +0x28, DrawObject(+0x58), fog on, inside a pushed matrix */
static void shootmodel_draw(CPUState* ctx, u32 self) {
    guest_call(ctx, K_Nj_SetTexListIfNotNull, g_u32(ctx, self + SHOOT_TEXLIST));
    guest_call(ctx, K_Fog_Disable);
    guest_call(ctx, K_Nj_PushMatrix);
    guest_call(ctx, K_Nj_Translate, self + SHOOT_POS);
    guest_call(ctx, K_Nj_RotateXYZ, self + SHOOT_ROT, 1);
    guest_call(ctx, K_Nj_DrawObject, g_u32(ctx, self + SHOOT_MODEL));
    guest_call(ctx, K_Nj_PopMatrix);
    guest_call(ctx, K_Fog_Enable);
}

   /* (this, 0) */

/* the hierarchy flag words the overlay draws toggle: model-tree node word at +0 */
static void or_word(CPUState* ctx, u32 p, u32 bits) { g_w32(ctx, p, g_u32(ctx, p) | bits); }

static void clr_word(CPUState* ctx, u32 p, u32 bits) { g_w32(ctx, p, g_u32(ctx, p) & ~bits); }

/* the item phase `ph` (r13-0x5B60) read through the game's getter */
static s32 item_phase(CPUState* ctx) { return (s32)guest_call(ctx, K_Item_GetGlobal5B60); }

/* 2026-11-20 (sweep 5): the common original shape "stwu r1,-0x10; stw r31,0xc(r1); or r31,r3,r3" - enter the
 * 0x10 frame (r31 saved at +0xC) and keep r31 = this during the calls; callees save it into their frames and
 * later draws read those stack words.  Pair with frame10_r31_leave on every return. */
static u32 frame10_r31_enter(CPUState* ctx, u32 self) {
    const u32 s31 = ctx->gpr[31];
    const u32 f = port_frame_enter(ctx, 0x10);
    g_w32(ctx, f + 0xc, s31);
    ctx->gpr[31] = self;
    return s31;
}
static void frame10_r31_leave(CPUState* ctx, u32 s31) {
    ctx->gpr[31] = s31;
    port_frame_leave(ctx, 0x10);
}

/* the "model by flag" renders: valid, model (+0x58) and texture list (+0x5C): matrix, texture list,
 * translate +0x1C, yaw +0x2C, pitch +0x28 - 0x4000, draw, pop */
static void model_by_flag_body(CPUState* ctx, u32 self) {
    if (guest_call(ctx, K_TItemShootModel_IsValid, self) == 0) return;
    if (g_u32(ctx, self + SHOOT_MODEL) == 0) return;
    if (g_u32(ctx, self + SHOOT_TEXLIST) == 0) return;
    guest_call(ctx, K_Nj_PushMatrix);
    guest_call(ctx, K_Nj_SetTexListIfNotNull, g_u32(ctx, self + SHOOT_TEXLIST));
    guest_call(ctx, K_Nj_Translate, self + SHOOT_POS);
    guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, self + SHOOT_YAW));
    guest_call(ctx, K_Nj_RotateX, 0, g_u32(ctx, self + SHOOT_ROT) - 0x4000);
    guest_call(ctx, K_Nj_DrawObject, g_u32(ctx, self + SHOOT_MODEL));
    guest_call(ctx, K_Nj_PopMatrix);
}

/* 2026-11-20 (sweep 4, card 369): the original's 0x10 frame (r31 saved at +0xC) with r31 = this during the
 * calls - callees save it into their frames and later draws read those stack words. */
static void model_by_flag_render(CPUState* ctx, u32 self) {
    const u32 s31 = ctx->gpr[31];
    const u32 f = port_frame_enter(ctx, 0x10);
    g_w32(ctx, f + 0xc, s31);
    ctx->gpr[31] = self;
    model_by_flag_body(ctx, self);
    ctx->gpr[31] = s31;
    port_frame_leave(ctx, 0x10);
}

/* ---- weapon draw transforms, part 3 ---- */

/* TItemEquip (weapon / shield / mag items) object fields used by the draw hooks below. */
enum {
    EQUIP_MODEL = 0xF4,               /* the model-tree root currently drawn (temporarily swapped to draw a second model) */
    EQUIP_CAPTURE_FIGURE = 0xF8,      /* figure handed to TCFigure_BeginBoneCapture */
    EQUIP_CAPTURE_INDEX = 0xFC,       /* s16 bone-capture index */
    EQUIP_MODEL_188 = 0x188,          /* extra model-tree roots some weapon types keep */
    EQUIP_MODEL_18C = 0x18C,
    EQUIP_MODEL_190 = 0x190,
    EQUIP_DRAW_PARAM = 0x200,         /* per-type draw parameter: angle, scale, table index or cached 3-float position */
    EQUIP_DRAW_PARAM_208 = 0x208,
    EQUIP_DRAW_PARAM_20C = 0x20C,     /* second cached position (12 bytes) */
    EQUIP_DRAW_PARAM_204 = 0x204,
    EQUIP_DRAW_PARAM_210 = 0x210,
    EQUIP_DRAW_PARAM_214 = 0x214,
    EQUIP_DRAW_PARAM_218 = 0x218,
    EQUIP_DRAW_PARAM_21C = 0x21C,
    ITEM_NODE_HOOK_FN = 0xE0,         /* per-node hook for the node-tree draw */
};

/* TItem on the floor (gift box / dropped item) object fields. */
enum {
    FLOORITEM_TEXLIST = 0x24,         /* texture list set by BeginShadowDraw */
    FLOORITEM_POS = 0x38,             /* position (3 floats) */
    FLOORITEM_YAW = 0x60,             /* yaw (16-bit angle units) */
    FLOORITEM_BOX_COLOR = 0xEA,       /* s8 index into the constant-material table of the wrapped box */
    FLOORITEM_KIND = 0xEF,            /* item kind: selects the bin model / draw member */
};


/* the Type47 / Type84 style apply-transform: phase 1 and flag bit 2 of the word at `flags` clear:
 * draw model +0x190 (bit 1 set) or +0x18C (clear) when present */
static void apply_pick_model_body(CPUState* ctx, u32 self, u32 flags) {
    if (item_phase(ctx) != 1) return;
    if (guest_call(ctx, K_Bits32_Test, flags, 2) != 0) return;
    u32 m;
    if (guest_call(ctx, K_Bits32_Test, flags, 1) != 0) m = g_u32(ctx, self + EQUIP_MODEL_190);
    else m = g_u32(ctx, self + EQUIP_MODEL_18C);
    if (m != 0) guest_call(ctx, K_Nj_DrawObject, m);
}

/* 2026-11-20 (sweep 4, card 369): the original's 0x10 frame, r31 = this during the calls (see above). */
static void apply_pick_model(CPUState* ctx, u32 self, u32 flags) {
    const u32 s31 = ctx->gpr[31];
    const u32 f = port_frame_enter(ctx, 0x10);
    g_w32(ctx, f + 0xc, s31);
    ctx->gpr[31] = self;
    apply_pick_model_body(ctx, self, flags);
    ctx->gpr[31] = s31;
    port_frame_leave(ctx, 0x10);
}

/* PSO3_ItemBuff_Release (original: 0x8005EC78, 20 instructions).
 * Frees the shared scratch buffer (tmp-buffer slot or heap block) and clears the pointer. */
void port_ItemBuff_Release(CPUState* ctx) {
    const u32 buf = g_u32(ctx, SCRB_ITEMBUF);
    if (buf != 0) {
        if (g_s32(ctx, SCRB_ITEMBUF_TMP) != 0) guest_call(ctx, K_scrb_TmpBuf_ReleaseByKey, K_scrb_KEY_ItemBuf);
        else guest_call(ctx, K_scrb_OperatorDelete, buf);
        g_w32(ctx, SCRB_ITEMBUF, 0);
    }
}

/* PSO3_ItemBuff_Create (original: 0x8005ECC8, 29 instructions).
 * Allocates the shared scratch buffer of `size` bytes: from the tmp-buffer pool when the pool is
 * available (SMALL_DATA(-0x5DDC)) and size < 0x37000, else with operator new. A size of 0 changes nothing.
 * Args: r3 = size. Result r3 = the current buffer pointer. */
void port_ItemBuff_Create(CPUState* ctx) {
    const s32 size = (s32)ctx->gpr[3];
    if (size != 0) {
        guest_call(ctx, K_scrb_ItemBuff_Release);
        const u32 pool = guest_call(ctx, K_scrb_GetGlobal5DDC);
        g_w32(ctx, SCRB_ITEMBUF_TMP, pool);
        if (pool != 0 && size < 0x37000)
            g_w32(ctx, SCRB_ITEMBUF, guest_call(ctx, K_scrb_TmpBuf_Alloc, K_scrb_KEY_ItemBuf));
        else
            g_w32(ctx, SCRB_ITEMBUF, guest_call(ctx, K_scrb_OperatorNew, (u32)size));
    }
    ctx->gpr[3] = g_u32(ctx, SCRB_ITEMBUF);
}

/* PSO3_TItemReverseTechCtrl_Update (original: 0x80075794, 55 instructions).
 * Cheat-code tracker: reads one queued typed character, maps a-z / A-Z to 0..25 and advances each
 * of the three code matchers (progress counters at this+0x1C..0x24 against the {letters, length,
 * handler} table at 0x8043FB98). A mismatch resets the matcher; reaching the code length runs
 * its handler and resets it. Args: r3 = this.
 * Host effect: reads the keyboard queue; a handler may do anything. */
void port_TItemReverseTechCtrl_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    port_frame_enter(ctx, 0x20);
    const s32 key = (s32)guest_call(ctx, K_scrb_Kbd_ReadQueuedText);
    s32 letter;
    if (key >= 0x61 && key <= 0x7A) letter = key - 0x61;
    else if (key >= 0x41 && key <= 0x5A) letter = key - 0x41;
    else letter = -1;
    if (letter != -1) {
        for (u32 i = 0; i < 3; i++) {
            const u32 entry = K_scrb_CheatTable + CHEAT_ENTRY_SIZE * i;
            const u32 slot = self + REVTECH_PROGRESS + 4 * i;
            const s32 progress = g_s32(ctx, slot);
            const s32 expected = g_s8(ctx, g_u32(ctx, entry) + (u32)progress);
            if (letter == expected) g_w32(ctx, slot, (u32)(progress + 1));
            else g_w32(ctx, slot, 0);
            const s32 now = g_s32(ctx, slot);
            if (now == g_s32(ctx, entry + CHEAT_LENGTH)) {
                ctx->gpr[3] = (u32)now;
                guest_call(ctx, g_u32(ctx, entry + CHEAT_HANDLER));
                g_w32(ctx, slot, 0);
            }
        }
    }
    port_frame_leave(ctx, 0x20);
}

/* PSO3_TItemReverseTechCtrl_Ctor (original: 0x80075870, 23 instructions).
 * TObject constructor + the three cheat-matcher counters cleared. Args: r3 = this, r4 = parent.
 * Result r3 = this. */
void port_TItemReverseTechCtrl_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_scrb_TObject_Ctor, self, ctx->gpr[4]);
    g_w32(ctx, self + REVTECH_VTABLE, K_scrb_Vtbl_ReverseTech);
    g_w32(ctx, self, g_u32(ctx, G_CLASSNAME_TITEMREVERSETECHCTRL));
    guest_call(ctx, K_scrb_UIObject_SetFlag0x10, self);
    g_w32(ctx, self + REVTECH_PROGRESS, 0);
    g_w32(ctx, self + REVTECH_PROGRESS + 4, 0);
    g_w32(ctx, self + REVTECH_PROGRESS + 8, 0);
    ctx->gpr[3] = self;
}

/* PSO3_TItemReverseTechCtrl_Create (original: 0x800758CC, 18 instructions).
 * Allocates (0x28 bytes) and constructs the controller. Args: r3 = parent. Result r3 = object or 0. */
void port_TItemReverseTechCtrl_Create(CPUState* ctx) {
    const u32 parent = ctx->gpr[3];
    u32 obj = guest_call(ctx, K_scrb_Heap_Alloc, 0x28);
    if (obj != 0) obj = guest_call(ctx, PSO3_TItemReverseTechCtrl_Ctor, obj, parent);
    ctx->gpr[3] = obj;
}

/* ItemRec / roster entry offsets used by the copy functions. */
enum {
    ROSTER_ITEMREC = 0x41C,           /* the item record block inside a roster entry */
    ROSTER_TAIL_0 = 0x39A8,           /* three plain words after the record block */
    ROSTER_TAIL_1 = 0x39AC,
    ROSTER_TAIL_2 = 0x39B0,
    ITEMREC_EXT0 = 0x450,             /* four extended records, ITEMREC_EXT_STRIDE apart */
    ITEMREC_EXT1 = 0x468,
    ITEMREC_EXT2 = 0x480,
    ITEMREC_EXT3 = 0x498,
    ITEMREC_ROWS = 0x960,             /* 20 rows of ITEMREC_ROW_SIZE bytes */
    ITEMREC_ROW_SIZE = 0x54,
    ITEMREC_ROWS_END = 0xFF0,
    ITEMREC_EXT_S16_A = 0x14,         /* the two s16 fields CopyExt copies after the item record */
    ITEMREC_EXT_S16_B = 0x16,
};

/* PSO3_ItemRec_CopyAllFromRoster (original: 0x80115F6C, 22 instructions).
 * Copies a roster entry: the entry tail, the item record block (+0x41C) and the three words at
 * +0x39A8..+0x39B0. Args: r3 = dst, r4 = src. Result r3 = dst. */
void port_ItemRec_CopyAllFromRoster(CPUState* ctx) {
    const u32 dst = ctx->gpr[3], src = ctx->gpr[4];
    guest_call(ctx, PSO3_PlayerRoster_CopyEntry_Tail, dst, src);
    guest_call(ctx, PSO3_ItemRec_CopyAll, dst + ROSTER_ITEMREC, src + ROSTER_ITEMREC);
    scrb_copy_word(ctx, dst, src, ROSTER_TAIL_0);
    scrb_copy_word(ctx, dst, src, ROSTER_TAIL_1);
    scrb_copy_word(ctx, dst, src, ROSTER_TAIL_2);
    ctx->gpr[3] = dst;
}

/* PSO3_ItemRec_CopyAll (original: 0x80115FC4, 189 instructions, frame 0x20).
 * Copies the whole item record block (0x358C bytes): header words, the equipment records, four
 * extended records (CopyExt, 0x18 bytes apart from +0x450), 20 rows of 0x54 bytes from +0x960
 * (Struct50_CopyRows), and a series of plain word runs. Args: r3 = dst, r4 = src. Result r3 = dst. */
void port_ItemRec_CopyAll(CPUState* ctx) {
    const u32 dst = ctx->gpr[3], src = ctx->gpr[4];
    for (u32 off = 0; off <= 0x14; off += 4) scrb_copy_word(ctx, dst, src, off);
    scrb_copy_pairs(ctx, dst, src, 0x14, 3);          /* +0x18..+0x2C */
    scrb_copy_word(ctx, dst, src, 0x30);
    scrb_copy_word(ctx, dst, src, 0x34);
    scrb_copy_word(ctx, dst, src, 0x38);
    scrb_copy_word(ctx, dst, src, 0x3C);
    scrb_copy_word(ctx, dst, src, 0x40);
    scrb_copy_pairs(ctx, dst, src, 0x40, 0x80);       /* +0x44..+0x440 */
    scrb_copy_word(ctx, dst, src, 0x444);
    scrb_copy_word(ctx, dst, src, 0x448);
    scrb_copy_word(ctx, dst, src, 0x44C);
    guest_call(ctx, PSO3_ItemRec_CopyExt, dst + ITEMREC_EXT0, src + ITEMREC_EXT0);
    guest_call(ctx, PSO3_ItemRec_CopyExt, dst + ITEMREC_EXT1, src + ITEMREC_EXT1);
    guest_call(ctx, PSO3_ItemRec_CopyExt, dst + ITEMREC_EXT2, src + ITEMREC_EXT2);
    guest_call(ctx, PSO3_ItemRec_CopyExt, dst + ITEMREC_EXT3, src + ITEMREC_EXT3);
    scrb_copy_pairs(ctx, dst, src, 0x4AC, 0x12);      /* +0x4B0..+0x53C */
    scrb_copy_pairs(ctx, dst, src, 0x53C, 0x84);      /* +0x540..+0x95C */
    u32 p = dst + ITEMREC_ROWS, q = src + ITEMREC_ROWS;
    do {                                              /* 20 rows of 0x54 bytes */
        guest_call(ctx, PSO3_Struct50_CopyRows, p, q);
        p += ITEMREC_ROW_SIZE;
        q += ITEMREC_ROW_SIZE;
    } while (p < dst + ITEMREC_ROWS_END);
    scrb_copy_pairs(ctx, dst, src, 0xFEC, 0x15);      /* +0xFF0..+0x1094 */
    scrb_copy_word(ctx, dst, src, 0x1098);
    scrb_copy_pairs(ctx, dst, src, 0x1098, 0x15);     /* +0x109C..+0x1140 */
    scrb_copy_word(ctx, dst, src, 0x1144);
    scrb_copy_pairs(ctx, dst, src, 0x1144, 3);        /* +0x1148..+0x115C */
    scrb_copy_word(ctx, dst, src, 0x1160);
    scrb_copy_pairs(ctx, dst, src, 0x1160, 0x20);     /* +0x1164..+0x1260 */
    scrb_copy_pairs(ctx, dst, src, 0x1260, 5);        /* +0x1264..+0x1288 */
    scrb_copy_pairs(ctx, dst, src, 0x1288, 5);        /* +0x128C..+0x12B0 */
    scrb_copy_pairs(ctx, dst, src, 0x12B0, 0x18);     /* +0x12B4..+0x1370 */
    scrb_copy_pairs(ctx, dst, src, 0x1370, 3);        /* +0x1374..+0x1388 */
    scrb_copy_word(ctx, dst, src, 0x138C);
    scrb_copy_pairs(ctx, dst, src, 0x138C, 0x43F);    /* +0x1390..+0x3584 */
    scrb_copy_word(ctx, dst, src, 0x3588);
    ctx->gpr[3] = dst;
}

/* PSO3_ItemRec_CopyExt (original: 0x801162B8, 17 instructions).
 * Copies an item record (TItem_CopyItemRecord) plus the two s16 fields at +0x14 / +0x16.
 * Args: r3 = dst, r4 = src. Result r3 = dst. */
void port_ItemRec_CopyExt(CPUState* ctx) {
    const u32 dst = ctx->gpr[3], src = ctx->gpr[4];
    guest_call(ctx, PSO3_TItem_CopyItemRecord, dst, src);
    g_w16(ctx, dst + ITEMREC_EXT_S16_A, g_u16(ctx, src + ITEMREC_EXT_S16_A));
    g_w16(ctx, dst + ITEMREC_EXT_S16_B, g_u16(ctx, src + ITEMREC_EXT_S16_B));
    ctx->gpr[3] = dst;
}

          /* (motion, anim, f1 frame) */

/* PSO3_TItem_DrawWrappedBox(this) (original: 0x8005B7F4, 78 ins): the gift-box item on the floor.
 * Looks up bin-model entry 6 (BinModel_GetEntryAndAux -> frame +0xC entry, +8 aux texture list);
 * with an entry: saves the Nj colour state, switches to model 3 without fog, translates / rotates
 * to the item (+0x38 position, +0x60 yaw) and draws the entry's two models with the constant
 * material table (0x8043E048 + 16 * (s8)(+0xEA) and +0x8F0 further), then restores the colour state.
 * Draws. */
void port_TItem_DrawWrappedBox(CPUState* ctx) {
    enum { FRAME = 0x20, ENTRY = 0xc, AUX = 8 };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    guest_call(ctx, K_BinModel_GetEntryAndAux, 6, sp + ENTRY, sp + AUX);
    if (g_u32(ctx, sp + ENTRY) != 0) {
        item_colors_save(ctx);
        guest_call(ctx, K_TParticleCtrl_CopyRgba, NJ_RGBA_SAVE, NJ_RGBA_CUR);
        g_w32(ctx, ITEM_COLOR_FLAGS, g_u32(ctx, ITEM_COLOR_FLAGS) | 0x10);
        guest_call(ctx, K_Nj_SetModel, 3);
        guest_call(ctx, K_Fog_Disable);
        guest_call(ctx, K_Nj_SetTexListIfNotNull, g_u32(ctx, sp + AUX));
        guest_call(ctx, K_Nj_PushMatrix);
        guest_call(ctx, K_Nj_Translate, self + FLOORITEM_POS);
        guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, self + FLOORITEM_YAW));
        u32 color = (u32)g_s8(ctx, self + FLOORITEM_BOX_COLOR);
        guest_call(ctx, K_Nj_SetConstantMaterial, LISADDI(-0x7fbc, -0x1fb8) + (color << 4));
        guest_call(ctx, K_Nj_DrawModel, g_u32(ctx, g_u32(ctx, sp + ENTRY) + 4));
        color = (u32)g_s8(ctx, self + FLOORITEM_BOX_COLOR);
        guest_call(ctx, K_Nj_SetConstantMaterial, LISADDI(-0x7fbc, -0x1f58) + (color << 4));
        guest_call(ctx, K_Nj_DrawModel, g_u32(ctx, g_u32(ctx, g_u32(ctx, sp + ENTRY) + TREENODE_CHILD) + TREENODE_MODEL));
        guest_call(ctx, K_Nj_PopMatrix);
        guest_call(ctx, K_Fog_Enable);
        guest_call(ctx, K_Nj_SetBlendSrcAlpha);
        guest_call(ctx, K_Call38af88With804a07d8);
        guest_call(ctx, K_TParticleCtrl_CopyRgba, NJ_RGBA_CUR, NJ_RGBA_SAVE);
        item_colors_restore(ctx);
    }
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TItem_DrawFloorModel(this) (original: 0x8005B92C, 34 ins): draws the bin model entry for the
 * item kind (+0xEF) at the item's position (+0x38) / yaw (+0x60) with model 3 and no fog.  Draws. */
void port_TItem_DrawFloorModel(CPUState* ctx) {
    enum { FRAME = 0x20, ENTRY = 0xc, AUX = 8 };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    guest_call(ctx, K_BinModel_GetEntryAndAux, g_u8(ctx, self + FLOORITEM_KIND), sp + ENTRY, sp + AUX);
    if (g_u32(ctx, sp + ENTRY) != 0) {
        guest_call(ctx, K_Nj_SetModel, 3);
        guest_call(ctx, K_Fog_Disable);
        guest_call(ctx, K_Nj_SetTexListIfNotNull, g_u32(ctx, sp + AUX));
        guest_call(ctx, K_Nj_PushMatrix);
        guest_call(ctx, K_Nj_Translate, self + FLOORITEM_POS);
        guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, self + FLOORITEM_YAW));
        guest_call(ctx, K_Nj_DrawObject, g_u32(ctx, sp + ENTRY));
        guest_call(ctx, K_Nj_PopMatrix);
        guest_call(ctx, K_Fog_Enable);
        guest_call(ctx, K_Nj_SetBlendSrcAlpha);
        guest_call(ctx, K_Call38af88With804a07d8);
    }
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TItem_DrawOnFloor(this) (original: 0x8005B9B4, 131 ins): if the item's virtual method +0x28
 * (is-visible) says yes, builds in the frame a table of 11 pointer-to-member functions (12 bytes
 * each) - first the 33 words at 0x803EA01C, then entries 0..7 and the words after them replaced by
 * the live table words at 0x8043E048 + 0x114..0x198 - and, for an item kind (+0xEF) below 11, calls
 * the member for that kind (the one at table +0x50 instead when TestFlagsDC(0x400)).  The call is
 * made with f1 / f2 preloaded from two float constants.  Draws (through the member). */
void port_TItem_DrawOnFloor(CPUState* ctx) {
    enum {
        FRAME = 0xf0, TBL = 8, ENT = 12, NENT = 11, SPECIAL = 0x50,
        TBL_TAIL = 0x68,                  /* stack: where the last 9 live words land */
        STK_SCRATCH_8C = 0x8c, STK_SCRATCH_90 = 0x90, STK_SCRATCH_94 = 0x94,
        STK_SCRATCH_98 = 0x98, STK_SCRATCH_9C = 0x9c, STK_SCRATCH_A0 = 0xa0,
        LIVE_HEAD = 0x114,                /* live table (0x8043E048 + off): first 24 words */
        LIVE_TAIL = 0x174,                /* ... and the 9 words after them */
        LIVE_17C = 0x17c, LIVE_180 = 0x180, LIVE_184 = 0x184, LIVE_188 = 0x188, LIVE_18C = 0x18c, LIVE_190 = 0x190,
        VT_IS_VISIBLE = 0x28,             /* virtual method: is the item visible */
        TESTFLAG_SPECIAL = 0x400,         /* TestFlagsDC bit that selects the special member */
        STATIC_WORDS = 33, HEAD_WORDS = 24, TAIL_WORDS = 9,
    };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    const u32 live = LISADDI(-0x7fbc, -0x1fb8);
    /* the member call below takes its two float arguments in f1 / f2 */
    setf(ctx, 1, pl(ctx, POOL_200_0));
    setf(ctx, 2, pl(ctx, POOL_5_0));
    ctx->gpr[3] = vcall18(ctx, self, VT_IS_VISIBLE);
    if (ctx->gpr[3] != 0) {
        /* build the 11-entry pointer-to-member table: static defaults first ... */
        const u32 src = LISADDI(-0x7fc1, -0x5fe4);
        for (u32 i = 0; i < STATIC_WORDS; i++) g_w32(ctx, sp + TBL + i * 4, g_u32(ctx, src + i * 4));
        /* ... then the live words overwrite the head and the tail of the table */
        for (u32 i = 0; i < HEAD_WORDS; i++) g_w32(ctx, sp + TBL + i * 4, g_u32(ctx, live + LIVE_HEAD + i * 4));
        for (u32 i = 0; i < TAIL_WORDS; i++) g_w32(ctx, sp + TBL_TAIL + i * 4, g_u32(ctx, live + LIVE_TAIL + i * 4));
        /* the scratch words the original's register shuffle leaves in the frame */
        g_w32(ctx, sp + STK_SCRATCH_A0, g_u32(ctx, live + LIVE_17C));
        g_w32(ctx, sp + STK_SCRATCH_8C, g_u32(ctx, live + LIVE_180));
        g_w32(ctx, sp + STK_SCRATCH_90, g_u32(ctx, live + LIVE_184));
        g_w32(ctx, sp + STK_SCRATCH_94, g_u32(ctx, live + LIVE_188));
        g_w32(ctx, sp + STK_SCRATCH_98, g_u32(ctx, live + LIVE_18C));
        g_w32(ctx, sp + STK_SCRATCH_9C, g_u32(ctx, live + LIVE_190));
        /* the kind selects the member; the special member replaces it while the 0x400 flag is set */
        const u32 kind = g_u8(ctx, self + FLOORITEM_KIND);
        if (kind < NENT) {
            if (guest_call(ctx, K_TItem_TestFlagsDC, self, TESTFLAG_SPECIAL) != 0)
                ctx->gpr[3] = ptmf_call(ctx, self, sp + SPECIAL);
            else
                ctx->gpr[3] = ptmf_call(ctx, self, sp + TBL + kind * ENT);
        }
    }
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TItem_BeginShadowDraw(this) (original: 0x8005C7D0, 23 ins): BeginNoFog(this), then once per
 * frame (draw-state bit 8 at r13-0x5B5C clear): Gfx_SetupShadowTev(0), SetTexListIfNotNull(+0x24)
 * and sets the bit.  Draws. */
void port_TItem_BeginShadowDraw(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_TItem_BeginNoFog, self);
    if (guest_call(ctx, K_Bits32_Test, ITEM_DRAWSTATE, 8) == 0) {
        guest_call(ctx, K_Gfx_SetupShadowTev, 0);
        guest_call(ctx, K_Nj_SetTexListIfNotNull, g_u32(ctx, self + FLOORITEM_TEXLIST));
        guest_call(ctx, K_Bits32_Set, ITEM_DRAWSTATE, 8);
    }
}

/* PSO3_TItem_DrawNodeTreeWithBlend(tree, nodeCallback) (original: 0x8005D0F4, 19 ins): draws the tree
 * with the node callback `nodeCallback`, no matrix sink and the model callback at
 * LISADDI(-0x7fc7,-0x6410); then restores blending.  Draws. */
void port_TItem_DrawNodeTreeWithBlend(CPUState* ctx) {
    node_tree_draw(ctx, ctx->gpr[3], ctx->gpr[4], 0, LISADDI(-0x7fc7, -0x6410));
}

/* PSO3_TItem_DrawModelObject(this) (original: 0x8005D140, 9 ins): Nj_DrawObject(+0xF4).  Draws. */
void port_TItem_DrawModelObject(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_Nj_DrawObject, g_u32(ctx, ctx->gpr[3] + EQUIP_MODEL));
}

/* PSO3_TItem_DrawTreeWithModels_b(this, matrixOut) (original: 0x8005D1B4, 20 ins): draws the tree at
 * +0xF4 with node callback +0xE0, matrix sink `matrixOut` and the model callback table entry.  Draws. */
void port_TItem_DrawTreeWithModels_b(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    node_tree_draw(ctx, g_u32(ctx, self + EQUIP_MODEL), g_u32(ctx, self + ITEM_NODE_HOOK_FN), ctx->gpr[4], LISADDI(-0x7fc7, -0x6410));
}

/* PSO3_TItem_DrawTreeNoModels(this, matrixOut) (original: 0x8005D204, 19 ins): the same without the
 * model callback.  Draws. */
void port_TItem_DrawTreeNoModels(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    node_tree_draw(ctx, g_u32(ctx, self + EQUIP_MODEL), g_u32(ctx, self + ITEM_NODE_HOOK_FN), ctx->gpr[4], 0);
}

/* PSO3_TItem_Render2(this) (original: 0x8005E258, 56 ins): for a live item: sets enemy flag 0x400,
 * and when its equip state (+0xEB, signed byte) is 2 and the scene is a battle (or outside the sub
 * list): model 1, saves the colour state, calls the item's virtual draw (+0x6C), restores the colour
 * state and blending.  Finally clears flag 0x400.  Draws. */
void port_TItem_Render2(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (guest_call(ctx, K_TObject_IsAliveChain, self) == 0) return;
    guest_call(ctx, K_TObjEnemy_SetFlag400, self);
    const u32 state = guest_call(ctx, K_TItem_GetEquipState, self);
    if ((s8)state == 2 && guest_call(ctx, K_Scene_IsBattleOrSubOutsideList) != 0) {
        guest_call(ctx, K_Nj_SetModel, 1);
        item_colors_save(ctx);
        guest_call(ctx, K_TParticleCtrl_CopyRgba, NJ_RGBA_SAVE, NJ_RGBA_CUR);
        vcall18(ctx, self, 0x6c);
        guest_call(ctx, K_TParticleCtrl_CopyRgba, NJ_RGBA_CUR, NJ_RGBA_SAVE);
        item_colors_restore(ctx);
        guest_call(ctx, K_Nj_SetBlendSrcAlpha);
        guest_call(ctx, K_Call38af88With804a07d8);
    }
    guest_call(ctx, K_TObjEnemy_ClearFlag400, self);
}

/* PSO3_TItemEffArmor_Render(this) (original: 0x80063268, 46 ins): the armor effect: matrix with
 * translate (+0x2C), yaw (+0x68) and uniform scale (+0x28, y scaled by a constant), the Nj colour
 * state saved with the constant-material flag 0x10 set, constant material +0x38, texture list +0x78
 * and Nj_DrawMotion(+0x70, +0x74, f1 = +0x24); then the colour state is restored.  Draws. */
void port_TItemEffArmor_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_Nj_PushMatrix);
    guest_call(ctx, K_Nj_Translate, self + EFFARMOR_POS);
    guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, self + EFFARMOR_STATE));
    const f64 s = lfs(ctx, self + EFFARMOR_ARG_F1);
    setf(ctx, 1, s);
    setf(ctx, 2, pl(ctx, POOL_1_0_ARMOR_Y));
    setf(ctx, 3, s);
    guest_call(ctx, K_Nj_Scale, 0);
    const u32 flags = g_u32(ctx, ITEM_COLOR_FLAGS);
    g_w32(ctx, ITEM_SAVE_FLAGS, flags);
    g_w32(ctx, ITEM_COLOR_FLAGS, flags | 0x10);
    guest_call(ctx, K_TParticleCtrl_CopyRgba, NJ_RGBA_SAVE, NJ_RGBA_CUR);
    guest_call(ctx, K_Nj_SetConstantMaterial, self + EFFARMOR_COLOUR);
    guest_call(ctx, K_Nj_SetTexListIfNotNull, g_u32(ctx, self + EFFARMOR_MODEL_C));
    setf(ctx, 1, lfs(ctx, self + EFFARMOR_FIELD_24));
    guest_call(ctx, K_Nj_DrawMotion, g_u32(ctx, self + EFFARMOR_MODEL), g_u32(ctx, self + EFFARMOR_MODEL_B));
    guest_call(ctx, K_TParticleCtrl_CopyRgba, NJ_RGBA_CUR, NJ_RGBA_SAVE);
    g_w32(ctx, ITEM_COLOR_FLAGS, g_u32(ctx, ITEM_SAVE_FLAGS));
    guest_call(ctx, K_Nj_PopMatrix);
}

       /* (id) -> item if its equip state is 2 */

/* PSO3_TItemEffNeedleBase_Render(this) (original: 0x80065280, 52 ins): for a live effect whose item
 * (id at +0x2C, must be an equip-state-2 item) and model (+0x3C) exist: saves the colour state with
 * flag 0x20, sets the constant material +0x1C and texture list +0x40, draws the model without fog
 * at +0x30 with XYZ rotation +0x44, then restores the colour state.  Draws. */
void port_TItemEffNeedleBase_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (guest_call(ctx, K_TObject_IsAliveChain, self) == 0) return;
    if (guest_call(ctx, K_TItem_GetIfKind2, g_u32(ctx, self + NEEDLE_ITEM_ID)) == 0) return;
    if (g_u32(ctx, self + NEEDLE_MODEL) == 0) return;
    const u32 flags = g_u32(ctx, ITEM_COLOR_FLAGS);
    g_w32(ctx, ITEM_SAVE_FLAGS, flags);
    g_w32(ctx, ITEM_COLOR_FLAGS, flags | 0x20);
    guest_call(ctx, K_TParticleCtrl_CopyRgba, NJ_RGBA_SAVE, NJ_RGBA_CUR);
    guest_call(ctx, K_Nj_SetConstantMaterial, self + NEEDLE_COLOUR);
    guest_call(ctx, K_Nj_SetTexListIfNotNull, g_u32(ctx, self + NEEDLE_TEXLIST));
    guest_call(ctx, K_Fog_Disable);
    guest_call(ctx, K_Nj_PushMatrix);
    guest_call(ctx, K_Nj_Translate, self + NEEDLE_POS);
    guest_call(ctx, K_Nj_RotateXYZ, self + NEEDLE_ROT, 1);
    guest_call(ctx, K_Nj_DrawObject, g_u32(ctx, self + NEEDLE_MODEL));
    guest_call(ctx, K_Nj_PopMatrix);
    guest_call(ctx, K_Fog_Enable);
    guest_call(ctx, K_TParticleCtrl_CopyRgba, NJ_RGBA_CUR, NJ_RGBA_SAVE);
    g_w32(ctx, ITEM_COLOR_FLAGS, g_u32(ctx, ITEM_SAVE_FLAGS));
}

/* PSO3_TItem_Record_HasDisplayInfo(rec) (original: 0x80068380, 77 ins): 1 when the packet record
 * carries something to display.  By the type byte (+0): 0 -> any of the bytes +6, +8, +10 non-zero;
 * 1 -> by subtype byte +1: 1 with byte +5 non-zero, or subtype 1 / 2 when the (byte-swapping) getter
 * ByteSwap16InPlace_Thunk12 or _Thunk13 returns a positive halfword, subtype 3 when _Thunk14 does;
 * 2 -> subtype 0x1D, 0x21, 0x22 or 0x27.  Otherwise 0.  (The getters swap the record's fields in place.) */
void port_TItem_Record_HasDisplayInfo(CPUState* ctx) {
    const u32 rec = ctx->gpr[3];
    u32 r = 0;
    const u32 type = g_u8(ctx, rec);
    const u32 sub = g_u8(ctx, rec + 1);
    if (type == 0) {
        for (u32 i = 0; i < 6; i += 2)
            if (g_u8(ctx, rec + 6 + i) != 0) { r = 1; break; }
    } else if (type == 1) {
        if (sub == 1 || sub == 2) {
            if (sub == 1 && g_u8(ctx, rec + 5) != 0) {
                r = 1;
            } else if ((s16)guest_call(ctx, K_ByteSwap16InPlace_Thunk12, rec) > 0) {
                r = 1;
            } else if ((s16)guest_call(ctx, K_ByteSwap16InPlace_Thunk13, rec) > 0) {
                r = 1;
            }
        } else if (sub == 3) {
            /* r3 still holds the record pointer here */
            if ((s16)guest_call(ctx, K_ByteSwap16InPlace_Thunk14, rec) > 0) r = 1;
        }
    } else if (type == 2) {
        if (sub == 0x1d || sub == 0x21 || sub == 0x22 || sub == 0x27) r = 1;
    }
    ctx->gpr[3] = r;
}

/* PSO3_TItemMag_RenderModelPass2(this) (original: 0x8006E928, 69 ins): second mag pass.  Needs the
 * equipment owner (+0xF0), the owner without flag 0x8000000 at +0x30, and the item itself without
 * flag 0x40.  Reads the owner's mag block (+0x5B0): bit 1 at +4 (scale-draw) and the float at +8,
 * then, inside a pushed matrix, draws the two parts with virtual method +0x14.  Draws. */
void port_TItemMag_RenderModelPass2(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    MagRegs s;
    mag_enter(ctx, &s, self);
    /* needs an owner that is drawn and an item that is not hidden */
    const u32 owner = g_u32(ctx, self + EQUIP_OWNER);
    if (owner == 0) { mag_leave(ctx, &s); return; }
    if (guest_call(ctx, K_TestFlagsAt30, self, 0x8000000) != 0) { mag_leave(ctx, &s); return; }
    if (guest_call(ctx, K_TItem_TestFlag40, self) != 0) { mag_leave(ctx, &s); return; }
    /* the mag block says whether to scale the parts, and by how much */
    const u32 scaled = guest_call(ctx, K_TItemMag_TestBit1At4, g_u32(ctx, self + EQUIP_OWNER) + OWNER_MAG_BLOCK);
    ctx->gpr[30] = scaled;
    guest_call(ctx, K_TItemMag_GetF8, g_u32(ctx, self + EQUIP_OWNER) + OWNER_MAG_BLOCK);
    const f64 factor = ctx->fpr[1];
    ctx->fpr[31] = factor;
    guest_call(ctx, K_Nj_PushMatrix);
    mag_draw_parts(ctx, self, scaled, factor, 0x14);
    guest_call(ctx, K_Nj_PopMatrix);
    mag_leave(ctx, &s);
}

/* PSO3_TItemMag_RenderModel(this) (original: 0x8006EAB4, 75 ins): first mag pass; as pass 2 but
 * wraps the parts in the colour set-up (CopyRgba thunks, ItemMag_SetFade(owner float +0x608)) and
 * draws them with virtual method +0x10.  Draws. */
void port_TItemMag_RenderModel(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    MagRegs s;
    mag_enter(ctx, &s, self);
    /* needs an owner that is drawn and an item that is not hidden */
    const u32 owner = g_u32(ctx, self + EQUIP_OWNER);
    if (owner == 0) { mag_leave(ctx, &s); return; }
    if (guest_call(ctx, K_TestFlagsAt30, self, 0x8000000) != 0) { mag_leave(ctx, &s); return; }
    if (guest_call(ctx, K_TItem_TestFlag40, self) != 0) { mag_leave(ctx, &s); return; }
    /* the mag block says whether to scale the parts, and by how much */
    const u32 scaled = guest_call(ctx, K_TItemMag_TestBit1At4, g_u32(ctx, self + EQUIP_OWNER) + OWNER_MAG_BLOCK);
    ctx->gpr[30] = scaled;
    guest_call(ctx, K_TItemMag_GetF8, g_u32(ctx, self + EQUIP_OWNER) + OWNER_MAG_BLOCK);
    const f64 factor = ctx->fpr[1];
    ctx->fpr[31] = factor;
    guest_call(ctx, K_Nj_PushMatrix);
    guest_call(ctx, K_ParticleCtrl_CopyRgba_Thunk3);
    guest_call(ctx, K_TItemEquipBase_GetOwnerF608, self);
    guest_call(ctx, K_ItemMag_SetFade);
    mag_draw_parts(ctx, self, scaled, factor, 0x10);
    guest_call(ctx, K_TParticleCtrl_CopyRgbaViaThunk4);
    guest_call(ctx, K_TParticleCtrl_CopyRgba_Thunk2);
    guest_call(ctx, K_Nj_PopMatrix);
    mag_leave(ctx, &s);
}

/* PSO3_TItemMagSub_DrawWithMatrix(this, point) (original: 0x800700E4, 37 ins): returns 1 after
 * transforming the point `point` (3 floats) through the sub-object's draw matrix: unless the owner
 * (+0x1C) has its flag-334-bit-9 set or the point is null; pushes the base matrix, SetupDrawMatrix,
 * and Nj_CalcPointCur(out = frame +8 preset from the constant 3 words, point).  0 otherwise. */
void port_TItemMagSub_DrawWithMatrix(CPUState* ctx) {
    enum { FRAME = 0x20, OUT = 8 };
    const u32 self = ctx->gpr[3], pt = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, FRAME);
    u32 r = 0;
    if (guest_call(ctx, K_TItemMag_OwnerFlag334Bit9_Thunk, g_u32(ctx, self + MAGSUB_OWNER_ITEM)) == 0 && pt != 0) {
        guest_call(ctx, K_Nj_PushMatrixFrom, LISADDI(-0x7fac, -0x2cc0));
        guest_call(ctx, K_TItemMagSub_SetupDrawMatrix, self);
        const u32 src = LISADDI(-0x7fc1, -0x59d8);
        g_w32(ctx, sp + OUT, g_u32(ctx, src));
        g_w32(ctx, sp + OUT + 4, g_u32(ctx, src + 4));
        g_w32(ctx, sp + OUT + 8, g_u32(ctx, src + 8));
        guest_call(ctx, K_Nj_CalcPointCur, sp + OUT, pt);
        guest_call(ctx, K_Nj_PopMatrix);
        r = 1;
    }
    ctx->gpr[3] = r;
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TItemMagSub_SetupDrawMatrix(this) (original: 0x80070178, 48 ins): builds the sub-mag's
 * draw matrix: translate +0xA0; yaw = GetFacingYawWithLean(this) when the owner object (+0x20) is of
 * kind 7 (Is324Eq7), else the owner's yaw (+0x60); translate +0xAC; when a parent (+0x30) exists, an
 * integer offset (parent +0x1C/+0x20/+0x24 plus this +0x34/+0x38/+0x3C) through Nj func 0x803870F0;
 * then uniform scale (+0xC8). */
void port_TItemMagSub_SetupDrawMatrix(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_Nj_Translate, self + MAGSUB_POS_A);
    if (guest_call(ctx, K_TItemMag_Is324Eq7, g_u32(ctx, self + MAGSUB_OWNER_OBJ)) != 0) {
        const u32 yaw = guest_call(ctx, K_TItemMagSub_GetFacingYawWithLean, self);
        guest_call(ctx, K_Nj_RotateY, 0, yaw);
    } else {
        guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, g_u32(ctx, self + MAGSUB_OWNER_OBJ) + OWNER_YAW));
    }
    guest_call(ctx, K_Nj_Translate, self + MAGSUB_POS_B);
    const u32 parent = g_u32(ctx, self + MAGSUB_PARENT);
    if (parent != 0) {
        const u32 x = g_u32(ctx, parent + PARENT_POS) + g_u32(ctx, self + MAGSUB_PARENT_OFS);
        const u32 y = g_u32(ctx, parent + PARENT_POS + 4) + g_u32(ctx, self + MAGSUB_PARENT_OFS + 4);
        const u32 z = g_u32(ctx, parent + PARENT_POS + 8) + g_u32(ctx, self + MAGSUB_PARENT_OFS + 8);
        guest_call(ctx, K_Nj_Func803870F0, 0, x, y, z);
    }
    const f64 s = lfs(ctx, self + MAGSUB_SCALE);
    setf(ctx, 1, s); setf(ctx, 2, s); setf(ctx, 3, s);
    guest_call(ctx, K_Nj_Scale, 0);
}

/* PSO3_TItemMagSub_Render2(this) (original: 0x80070238, 98 ins): sub-mag render with a saved colour
 * state.  With a model (+0x24): registers itself as the current grow effect (r13-0x5A90), texture
 * list +0x2C, matrix + SetupDrawMatrix, phase counter and +0x6C reset, then draws the motion
 * (+0x28 present: env-map motion draw) or the plain object with the white material and flag 0x8011
 * (func 0x8038AFC8(1, 4, 5, 0); flags & 0xFFFF7FEE afterwards).  Clears the phase and the current
 * effect and ends a running grow.  Finally restores blending and the three colour words.  Draws. */
void port_TItemMagSub_Render2(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_Nj_SetBlendSrcAlpha);
    item_colors_save(ctx);
    guest_call(ctx, K_TParticleCtrl_CopyRgba, NJ_RGBA_SAVE, NJ_RGBA_CUR);
    if (g_u32(ctx, self + MAGSUB_MODEL) != 0) {
        g_w32(ctx, SMALL_DATA(SDA_MAGSUB_CURRENT), self);
        guest_call(ctx, K_Nj_SetTexListIfNotNull, g_u32(ctx, self + MAGSUB_TEXLIST));
        guest_call(ctx, K_Nj_PushMatrix);
        guest_call(ctx, K_TItemMagSub_SetupDrawMatrix, self);
        g_w32(ctx, SMALL_DATA(SDA_MAGSUB_PHASE), 0);
        g_w32(ctx, self + MAGSUB_PHASE_6C, 0);
        if (g_u32(ctx, self + MAGSUB_MOTION) != 0) {
            magsub_motion_draw(ctx, self);
        } else {
            g_w32(ctx, ITEM_COLOR_FLAGS, g_u32(ctx, ITEM_COLOR_FLAGS) | 0x8011);
            guest_call(ctx, K_Nj_Func8038AFC8, 1, 4, 5, 0);
            guest_call(ctx, K_Nj_SetWhiteMaterial);
            guest_call(ctx, K_Nj_DrawObject, g_u32(ctx, self + MAGSUB_MODEL));
            g_w32(ctx, ITEM_COLOR_FLAGS, g_u32(ctx, ITEM_COLOR_FLAGS) & 0xFFFF7FEEu);
        }
        g_w32(ctx, SMALL_DATA(SDA_MAGSUB_PHASE), 0);
        guest_call(ctx, K_Nj_PopMatrix);
        g_w32(ctx, SMALL_DATA(SDA_MAGSUB_CURRENT), 0);
        magsub_end_grow(ctx, self);
    }
    guest_call(ctx, K_Nj_SetBlendSrcAlpha);
    guest_call(ctx, K_TParticleCtrl_CopyRgba, NJ_RGBA_CUR, NJ_RGBA_SAVE);
    item_colors_restore(ctx);
}

/* PSO3_TItemMagSub_Render(this) (original: 0x800703C0, 93 ins): sub-mag render.  Needs the owner's
 * bounding sphere (+0x20 + 0x2FC) on screen (f1 / f2 from two constants) and a model (+0x24).
 * Registers itself as the current grow effect, sets the texture list (+0x2C) and a matrix; when the
 * owner (+0x1C) exists its float (+0x608 via GetOwnerF608) must exceed a constant or the draw is
 * skipped.  Otherwise SetupDrawMatrix, phase / +0x6C reset, optional card-figure bone capture
 * (owner +0xF8 / +0xFC), then the env-map motion (+0x28) or the node tree with blend.  Pops the
 * matrix, clears the current effect and ends a running grow.  Draws. */
void port_TItemMagSub_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    setf(ctx, 1, pl(ctx, POOL_400_0));
    setf(ctx, 2, pl(ctx, POOL_20_0));
    if (guest_call(ctx, K_TItem_IsSphereOnScreen, g_u32(ctx, self + MAGSUB_OWNER_OBJ) + OBJ_POS) == 0) return;
    if (g_u32(ctx, self + MAGSUB_MODEL) == 0) return;
    g_w32(ctx, SMALL_DATA(SDA_MAGSUB_CURRENT), self);
    guest_call(ctx, K_Nj_SetTexListIfNotNull, g_u32(ctx, self + MAGSUB_TEXLIST));
    guest_call(ctx, K_Nj_PushMatrix);
    u32 draw = 1;
    const u32 owner0 = g_u32(ctx, self + MAGSUB_OWNER_ITEM);
    if (owner0 != 0) {
        guest_call(ctx, K_TItemEquipBase_GetOwnerF608, owner0);
        if (!(ctx->fpr[1] > pl(ctx, POOL_MIN_FADE_MAGSUB))) draw = 0;
    }
    if (draw) {
        guest_call(ctx, K_TItemMagSub_SetupDrawMatrix, self);
        g_w32(ctx, SMALL_DATA(SDA_MAGSUB_PHASE), 0);
        g_w32(ctx, self + MAGSUB_PHASE_6C, 0);
        const u32 owner = g_u32(ctx, self + MAGSUB_OWNER_ITEM);
        if (owner != 0) {
            const u32 fig = g_u32(ctx, owner + EQUIP_CAPTURE_FIGURE);
            if (fig != 0) {
                guest_call(ctx, K_TCFigure_BeginBoneCapture, fig, (u32)(s32)(s16)g_u32(ctx, owner + EQUIP_CAPTURE_INDEX));
                guest_call(ctx, K_CardFigure_BeginOverlayDraw);
            }
        }
        if (g_u32(ctx, self + MAGSUB_MOTION) != 0)
            magsub_motion_draw(ctx, self);
        else
            guest_call(ctx, PSO3_TItem_DrawNodeTreeWithBlend, g_u32(ctx, self + MAGSUB_MODEL), LISADDI(-0x7ff9, -0x94));
        g_w32(ctx, SMALL_DATA(SDA_MAGSUB_PHASE), 0);
        const u32 o2 = g_u32(ctx, self + MAGSUB_OWNER_ITEM);
        if (o2 != 0 && g_u32(ctx, o2 + EQUIP_CAPTURE_FIGURE) != 0) guest_call(ctx, K_CardFigure_EndOverlayDraw);
    }
    guest_call(ctx, K_Nj_PopMatrix);
    g_w32(ctx, SMALL_DATA(SDA_MAGSUB_CURRENT), 0);
    magsub_end_grow(ctx, self);
}

/* PSO3_TItemProShield_RenderModel(this) (original: 0x80073354, 27 ins): with flag 8 in +0x1A4 draws
 * the shield on the owner twice (slot 0x13 with the current model, then slot 0xA with the model
 * pointer +0xF4 temporarily replaced by +0x190); otherwise once with the slot from
 * Object_GetSigned179.  Draws. */
void port_TItemProShield_RenderModel(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if ((g_u32(ctx, self + EQUIP_STATE_FLAGS) & 8) != 0) {
        guest_call(ctx, K_TItemProShield_DrawOnOwner, self, 0x13);
        const u32 saved = g_u32(ctx, self + EQUIP_MODEL);
        g_w32(ctx, self + EQUIP_MODEL, g_u32(ctx, self + EQUIP_MODEL_190));
        guest_call(ctx, K_TItemProShield_DrawOnOwner, self, 0xa);
        g_w32(ctx, self + EQUIP_MODEL, saved);
    } else {
        const u32 slot = guest_call(ctx, K_Object_GetSigned179, self);
        ctx->gpr[3] = guest_call(ctx, K_TItemProShield_DrawOnOwner, self, (u32)(s32)(s8)slot);
    }
}

/* PSO3_TItemProShield_DrawOnOwner(this, slot) (original: 0x800733C0, 62 ins): draws the shield model
 * (+0xF4) on its owner's (+0xF0) body part `slot`: skipped without model / owner, with owner flag
 * 0x8000000, with item flag 0x40 or when the owner float (+0x608) is not above a constant.  Matrix
 * from the owner's entry 0x30 (GetEntry30), bone capture (+0xF8 / +0xFC), fade from the owner
 * float, optional fog off (flag 2 in +0x1A4), texture list +0x24, DrawObject and the end-overlay.
 * Draws. */
void port_TItemProShield_DrawOnOwner(CPUState* ctx) {
    const u32 self = ctx->gpr[3], slot = ctx->gpr[4];
    if (g_u32(ctx, self + EQUIP_MODEL) == 0) return;
    if (g_u32(ctx, self + EQUIP_OWNER) == 0) return;
    if (guest_call(ctx, K_TestFlagsAt30, self, 0x8000000) != 0) return;
    if (guest_call(ctx, K_TItem_TestFlag40, self) != 0) return;
    guest_call(ctx, K_TItemEquipBase_GetOwnerF608, self);
    if (!(ctx->fpr[1] > pl(ctx, POOL_MIN_FADE_SHIELD))) return;
    const u32 entry = guest_call(ctx, K_TObjPlayer_GetEntry30, g_u32(ctx, self + EQUIP_OWNER), slot);
    guest_call(ctx, K_Nj_PushMatrixFrom, entry);
    guest_call(ctx, K_TCFigure_BeginBoneCapture, g_u32(ctx, self + EQUIP_CAPTURE_FIGURE), (u32)(s32)(s16)g_u32(ctx, self + EQUIP_CAPTURE_INDEX));
    guest_call(ctx, K_CardFigure_BeginOverlayDraw);
    guest_call(ctx, K_ParticleCtrl_CopyRgba_Thunk3);
    g_w32(ctx, ITEM_COLOR_FLAGS, g_u32(ctx, ITEM_COLOR_FLAGS) & ~0x10u);
    guest_call(ctx, K_TItemEquipBase_GetOwnerF608, self);
    guest_call(ctx, K_ItemMag_SetFade);
    if ((g_u32(ctx, self + EQUIP_STATE_FLAGS) & 2) != 0) guest_call(ctx, K_Fog_Disable);
    guest_call(ctx, K_Nj_SetTexListIfNotNull, g_u32(ctx, self + SHIELD_TEXLIST));
    guest_call(ctx, K_Nj_DrawObject, g_u32(ctx, self + EQUIP_MODEL));
    if ((g_u32(ctx, self + EQUIP_STATE_FLAGS) & 2) != 0) guest_call(ctx, K_Fog_Enable);
    guest_call(ctx, K_TParticleCtrl_CopyRgbaViaThunk4);
    guest_call(ctx, K_TParticleCtrl_CopyRgba_Thunk2);
    guest_call(ctx, K_CardFigure_EndOverlayDraw);
    guest_call(ctx, K_Nj_PopMatrix);
}

/* PSO3_TItemReverseTechBG_Render(this) (original: 0x80074794, 22 ins): blending reset, texture list
 * +0x2C, 2D mode, sprite texture +0x30 / colour +0x34 and one sprite quad (+0x38, f1 = +0x58).
 * Draws. */
void port_TItemReverseTechBG_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_Nj_SetBlendSrcAlpha);
    guest_call(ctx, K_Nj_SetTexListIfNotNull, g_u32(ctx, self + REVTECH_BG_TEXLIST));
    guest_call(ctx, K_Nj_Begin2D, 1);
    guest_call(ctx, K_Nj_SetSpriteTexAndColor, g_u32(ctx, self + REVTECH_BG_SPRITE_TEX), g_u32(ctx, self + REVTECH_BG_SPRITE_COLOR));
    setf(ctx, 1, lfs(ctx, self + REVTECH_BG_SCALE));
    guest_call(ctx, K_Nj_DrawSpriteQuad, self + REVTECH_BG_QUAD);
    ctx->gpr[3] = guest_call(ctx, K_Nj_End2D);
}

/* PSO3_TItemShootModelRotZ_Render(this) (original: 0x8007644C, 33 ins): when the shoot model is
 * valid (IsValid) and has a model (+0x58): the common shoot-model draw.  Draws. */
void port_TItemShootModelRotZ_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (guest_call(ctx, K_TItemShootModel_IsValid, self) == 0) return;
    if (g_u32(ctx, self + SHOOT_MODEL) == 0) return;
    shootmodel_draw(ctx, self);
}

/* PSO3_TItemShootGun_Render(this) (original: 0x8007659C, 37 ins): as ShootModelRotZ but first calls
 * Pair_CallBoth(model->+4, (u16)(+0x70)).  Draws. */
void port_TItemShootGun_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (guest_call(ctx, K_TItemShootModel_IsValid, self) == 0) return;
    const u32 model = g_u32(ctx, self + SHOOT_MODEL);
    if (model == 0) return;
    guest_call(ctx, K_Pair_CallBoth, g_u32(ctx, model + 4), g_u32(ctx, self + SHOOT_PAIR_ARG) & 0xFFFF);
    shootmodel_draw(ctx, self);
}

/* PSO3_TItemShootModel_Render(this) (original: 0x80076AEC, 32 ins): valid shoot model with a model
 * (+0x58): texture list +0x5C, fog off, translate +0x1C, XYZ rotations +0x28 and +0x60, draw, fog on.
 * Draws. */
void port_TItemShootModel_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (guest_call(ctx, K_TItemShootModel_IsValid, self) == 0) return;
    if (g_u32(ctx, self + SHOOT_MODEL) == 0) return;
    guest_call(ctx, K_Nj_SetTexListIfNotNull, g_u32(ctx, self + SHOOT_TEXLIST));
    guest_call(ctx, K_Fog_Disable);
    guest_call(ctx, K_Nj_PushMatrix);
    guest_call(ctx, K_Nj_Translate, self + SHOOT_POS);
    guest_call(ctx, K_Nj_RotateXYZ, self + SHOOT_ROT, 1);
    guest_call(ctx, K_Nj_RotateXYZ, self + SHOOT_ROT2, 1);
    guest_call(ctx, K_Nj_DrawObject, g_u32(ctx, self + SHOOT_MODEL));
    guest_call(ctx, K_Nj_PopMatrix);
    guest_call(ctx, K_Fog_Enable);
}

/* PSO3_TItemEquip_DrawAtAttachNode(this, outA, outB) (original: 0x8007A864, 22 ins): DrawModel,
 * then the attach-node position into outA, the model drawn once more through slot 0x23, and the
 * attach-node position into outB. */
void port_TItemEquip_DrawAtAttachNode(CPUState* ctx) {
    const u32 self = ctx->gpr[3], a = ctx->gpr[4], b = ctx->gpr[5];
    guest_call(ctx, K_TItemEquip_DrawModel, self);
    guest_call(ctx, K_TItemEquip_GetAttachNodePos, self, a);
    guest_call(ctx, K_TItemEquip_CallWithSlot, self, 0x23);
    ctx->gpr[3] = guest_call(ctx, K_TItemEquip_GetAttachNodePos, self, b);
}

/* the shared "when the global item phase is 1" transforms */
/* PSO3_TItemOpenAngleTwinA_ApplyDrawTransform(this) (original: 0x8007C5BC, 16 ins): phase 1 ->
 * RotateX(0, +0x200). */
void port_TItemOpenAngleTwinA_ApplyDrawTransform(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if ((s32)guest_call(ctx, K_Item_GetGlobal5B60) == 1)
        guest_call(ctx, K_Nj_RotateX, 0, g_u32(ctx, self + EQUIP_DRAW_PARAM));
}

/* PSO3_TItemOpenAngleTwinB_ApplyDrawTransform(this) (original: 0x8007D230, 16 ins): same. */
void port_TItemOpenAngleTwinB_ApplyDrawTransform(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if ((s32)guest_call(ctx, K_Item_GetGlobal5B60) == 1)
        guest_call(ctx, K_Nj_RotateX, 0, g_u32(ctx, self + EQUIP_DRAW_PARAM));
}

/* PSO3_TItemType31_ApplyDrawTransform(this) (original: 0x8007CBD8, 31 ins): phase 1 -> ScaleV(+0x200). */
void port_TItemType31_ApplyDrawTransform(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if ((s32)guest_call(ctx, K_Item_GetGlobal5B60) == 1) guest_call(ctx, K_Nj_ScaleV, self + EQUIP_DRAW_PARAM);
}

/* PSO3_TItemType61_ApplyDrawTransform(this) (original: 0x8007D9D4, 45 ins): phase 1 -> ScaleV(+0x200). */
void port_TItemType61_ApplyDrawTransform(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if ((s32)guest_call(ctx, K_Item_GetGlobal5B60) == 1) guest_call(ctx, K_Nj_ScaleV, self + EQUIP_DRAW_PARAM);
}

/* PSO3_TItemType2E_ApplyDrawTransform(this) (original: 0x8007E724, 15 ins): phase 0 -> ScaleV(+0x200). */
void port_TItemType2E_ApplyDrawTransform(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if ((s32)guest_call(ctx, K_Item_GetGlobal5B60) == 0) guest_call(ctx, K_Nj_ScaleV, self + EQUIP_DRAW_PARAM);
}

/* PSO3_TItemType4B_DrawModelAndCacheNodes(this) (original: 0x8007CE2C, 24 ins): DrawModel and cache
 * the attach-node position into +0x200; then with the model slot (+0xF4) temporarily replaced by
 * +0x188 draws slot 0x23 and caches the position into +0x20C; restores +0xF4. */
void port_TItemType4B_DrawModelAndCacheNodes(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved = g_u32(ctx, self + EQUIP_MODEL);
    guest_call(ctx, K_TItemEquip_DrawModel, self);
    guest_call(ctx, K_TItemEquip_GetAttachNodePos, self, self + EQUIP_DRAW_PARAM);
    g_w32(ctx, self + EQUIP_MODEL, g_u32(ctx, self + EQUIP_MODEL_188));
    guest_call(ctx, K_TItemEquip_CallWithSlot, self, 0x23);
    ctx->gpr[3] = guest_call(ctx, K_TItemEquip_GetAttachNodePos, self, self + EQUIP_DRAW_PARAM_20C);
    g_w32(ctx, self + EQUIP_MODEL, saved);
}

/* PSO3_TItemType03_ApplyDrawTransform(this) (original: 0x8007CFE8, 25 ins): when the byte +0xEE is 5
 * and the phase is 3 or 4: uniform scale (f1 constant, f2 = f3 = float +0x200). */
void port_TItemType03_ApplyDrawTransform(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 b = guest_call(ctx, K_TItemEquipBase_GetByteEE, self);
    if ((b & 0xFF) == 5) {
        const s32 ph = (s32)guest_call(ctx, K_Item_GetGlobal5B60);
        if (ph < 5 && ph >= 3) {
            const f64 s = lfs(ctx, self + EQUIP_DRAW_PARAM);
            setf(ctx, 2, s);
            setf(ctx, 1, pl(ctx, POOL_1_0_TYPE03));
            setf(ctx, 3, s);
            guest_call(ctx, K_Nj_Scale, 0);
        }
    }
}

/* PSO3_TItemType61_DrawModelsAndTrails(this) (original: 0x8007DA88, 25 ins): slot 0x2F, both weapon
 * trails, then with +0xF4 replaced by +0x190 slot 0x22, restoring +0xF4. */
void port_TItemType61_DrawModelsAndTrails(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved = g_u32(ctx, self + EQUIP_MODEL);
    guest_call(ctx, K_TItemEquip_CallWithSlot, self, 0x2f);
    guest_call(ctx, K_TItemWeapon_UpdateTrailEffect, self, 0);
    guest_call(ctx, K_TItemWeapon_UpdateTrailEffect, self, 1);
    g_w32(ctx, self + EQUIP_MODEL, g_u32(ctx, self + EQUIP_MODEL_190));
    ctx->gpr[3] = guest_call(ctx, K_TItemEquip_CallWithSlot, self, 0x22);
    g_w32(ctx, self + EQUIP_MODEL, saved);
}

/* PSO3_TItemType58_DrawModelAndOverlay(this) (original: 0x8007E0D4, 111 ins): draws the weapon with
 * three model-tree nodes (via +0xF4 -> +0x2C -> +0x2C / +0x30) flagged 8, then slot 0x30, clears the
 * flags, and draws the overlay: node 1 flagged 1, node 2 un-flagged 2 and shifted by +0x200 (int at
 * +0x18), node 3 the opposite; with the model-node position (node 1) found: translate, owner yaw,
 * bone capture and, when the owner float exceeds a constant, DrawObject(node 1).  Restores the node
 * flags / offsets and the colour thunks.  Draws. */
void port_TItemType58_DrawModelAndOverlay(CPUState* ctx) {
    enum { FRAME = 0x30, POS = 8 };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    do {
        if (g_u32(ctx, self + EQUIP_MODEL) == 0) break;
        if (guest_call(ctx, K_TItem_TestFlag40, self) != 0) break;
        const u32 n1 = g_u32(ctx, g_u32(ctx, self + EQUIP_MODEL) + TREENODE_CHILD);
        or_word(ctx, n1, 8);
        const u32 n2 = g_u32(ctx, n1 + TREENODE_CHILD);
        or_word(ctx, n2, 8);
        const u32 n3 = g_u32(ctx, n2 + TREENODE_NEXT);
        or_word(ctx, n3, 8);
        guest_call(ctx, K_TItemEquip_CallWithSlot, self, 0x30);
        clr_word(ctx, n1, 8);
        clr_word(ctx, n2, 8);
        clr_word(ctx, n3, 8);
        guest_call(ctx, K_ParticleCtrl_CopyRgba_Thunk3);
        g_w32(ctx, ITEM_COLOR_FLAGS, g_u32(ctx, ITEM_COLOR_FLAGS) & ~0x10u);
        guest_call(ctx, K_TItemEquipBase_GetOwnerF608, self);
        guest_call(ctx, K_ItemMag_SetFade);
        or_word(ctx, n1, 1);
        clr_word(ctx, n2, 2);
        g_w32(ctx, n2 + TREENODE_OFFSET, g_u32(ctx, n2 + TREENODE_OFFSET) + g_u32(ctx, self + EQUIP_DRAW_PARAM));
        clr_word(ctx, n3, 2);
        g_w32(ctx, n3 + TREENODE_OFFSET, g_u32(ctx, n3 + TREENODE_OFFSET) - g_u32(ctx, self + EQUIP_DRAW_PARAM));
        if (guest_call(ctx, K_TObj_GetModelNodePos, self, 1, sp + POS) != 0) {
            guest_call(ctx, K_Nj_PushMatrix);
            guest_call(ctx, K_Nj_Translate, sp + POS);
            guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, g_u32(ctx, self + EQUIP_OWNER) + OWNER_YAW));
            guest_call(ctx, K_TCFigure_BeginBoneCapture, g_u32(ctx, self + EQUIP_CAPTURE_FIGURE), (u32)(s32)(s16)g_u32(ctx, self + EQUIP_CAPTURE_INDEX));
            guest_call(ctx, K_CardFigure_BeginOverlayDraw);
            guest_call(ctx, K_TItemEquipBase_GetOwnerF608, self);
            if (ctx->fpr[1] > pl(ctx, POOL_MIN_FADE_TYPE58)) guest_call(ctx, K_Nj_DrawObject, n1);
            guest_call(ctx, K_CardFigure_EndOverlayDraw);
            guest_call(ctx, K_Nj_PopMatrix);
        }
        clr_word(ctx, n1, 1);
        or_word(ctx, n2, 2);
        g_w32(ctx, n2 + TREENODE_OFFSET, g_u32(ctx, n2 + TREENODE_OFFSET) - g_u32(ctx, self + EQUIP_DRAW_PARAM));
        or_word(ctx, n3, 2);
        g_w32(ctx, n3 + TREENODE_OFFSET, g_u32(ctx, n3 + TREENODE_OFFSET) + g_u32(ctx, self + EQUIP_DRAW_PARAM));
        guest_call(ctx, K_TParticleCtrl_CopyRgbaViaThunk4);
        guest_call(ctx, K_TParticleCtrl_CopyRgba_Thunk2);
    } while (0);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TItemType37_DrawModel(this) (original: 0x8007E440, 18 ins): DrawModel, then with +0xF4
 * replaced by +0x190 slot 0x23; restores +0xF4. */
void port_TItemType37_DrawModel(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved = g_u32(ctx, self + EQUIP_MODEL);
    guest_call(ctx, K_TItemEquip_DrawModel, self);
    g_w32(ctx, self + EQUIP_MODEL, g_u32(ctx, self + EQUIP_MODEL_190));
    ctx->gpr[3] = guest_call(ctx, K_TItemEquip_CallWithSlot, self, 0x23);
    g_w32(ctx, self + EQUIP_MODEL, saved);
}

/* PSO3_TItemType0D_DrawModelsAndTrails(this) (original: 0x8007E5DC, 18 ins): slot 0x31, both trails. */
void port_TItemType0D_DrawModelsAndTrails(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_TItemEquip_CallWithSlot, self, 0x31);
    guest_call(ctx, K_TItemWeapon_UpdateTrailEffect, self, 0);
    ctx->gpr[3] = guest_call(ctx, K_TItemWeapon_UpdateTrailEffect, self, 1);
}

/* PSO3_TItemScaleTPWeapon_ApplyDrawTransform(this) (original: 0x8007E89C, 37 ins): by phase: 1 or
 * 4 -> BeginNoFog and ScaleV(12-byte table entry [+0x200] of the table at LISADDI(-0x7fc1, -0x5720) (phase 1)
 * or LISADDI(-0x7fc1, -0x56c0) (phase 4)); 7 -> BeginNoFog only. */
void port_TItemScaleTPWeapon_ApplyDrawTransform(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const s32 ph = (s32)guest_call(ctx, K_Item_GetGlobal5B60);
    if (ph == 1 || ph == 4) {
        guest_call(ctx, K_TItem_BeginNoFog);
        const u32 idx = g_u32(ctx, self + EQUIP_DRAW_PARAM);
        const u32 tbl = ph == 1 ? LISADDI(-0x7fc1, -0x5720) : LISADDI(-0x7fc1, -0x56c0);
        guest_call(ctx, K_Nj_ScaleV, tbl + idx * 12);
    } else if (ph == 7) {
        guest_call(ctx, K_TItem_BeginNoFog);
    }
}

/* PSO3_TItemSwingHelperWeapon_DrawModelAndOverlay(this) (original: 0x8007F09C, 76 ins): draws slot
 * 0x30 with the node reached by +0xF4 -> +0x2C -> +0x30 -> +0x30 flagged 0x18; then, when the
 * model-node position 5 is found: matrix, colour thunks, bone capture, and when the owner float is
 * above a constant: fade, translate, owner yaw, node flagged 0x11 drawn, fog off, its child drawn,
 * fog on, flags cleared.  Two matrix pops at the end, exactly as the original.  Draws. */
void port_TItemSwingHelperWeapon_DrawModelAndOverlay(CPUState* ctx) {
    enum { FRAME = 0x20, POS = 8 };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    do {
        if (g_u32(ctx, self + EQUIP_MODEL) == 0) break;
        if (guest_call(ctx, K_TItem_TestFlag40, self) != 0) break;
        u32 n = g_u32(ctx, g_u32(ctx, self + EQUIP_MODEL) + TREENODE_CHILD);
        n = g_u32(ctx, n + TREENODE_NEXT);
        const u32 node = g_u32(ctx, n + TREENODE_NEXT);
        or_word(ctx, node, 0x18);
        guest_call(ctx, K_TItemEquip_CallWithSlot, self, 0x30);
        clr_word(ctx, node, 0x18);
        if (guest_call(ctx, K_TObj_GetModelNodePos, self, 5, sp + POS) == 0) break;
        guest_call(ctx, K_Nj_PushMatrix);
        guest_call(ctx, K_ParticleCtrl_CopyRgba_Thunk3);
        g_w32(ctx, ITEM_COLOR_FLAGS, g_u32(ctx, ITEM_COLOR_FLAGS) & ~0x10u);
        guest_call(ctx, K_TCFigure_BeginBoneCapture, g_u32(ctx, self + EQUIP_CAPTURE_FIGURE), (u32)(s32)(s16)g_u32(ctx, self + EQUIP_CAPTURE_INDEX));
        guest_call(ctx, K_CardFigure_BeginOverlayDraw);
        guest_call(ctx, K_TItemEquipBase_GetOwnerF608, self);
        if (ctx->fpr[1] > pl(ctx, POOL_MIN_FADE_SWING)) {
            guest_call(ctx, K_TItemEquipBase_GetOwnerF608, self);
            guest_call(ctx, K_ItemMag_SetFade);
            guest_call(ctx, K_Nj_Translate, sp + POS);
            guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, g_u32(ctx, self + EQUIP_OWNER) + OWNER_YAW));
            or_word(ctx, node, 0x11);
            guest_call(ctx, K_Nj_DrawObject, node);
            guest_call(ctx, K_Fog_Disable);
            guest_call(ctx, K_Nj_DrawObject, g_u32(ctx, node + TREENODE_CHILD));
            guest_call(ctx, K_Fog_Enable);
            clr_word(ctx, node, 0x11);
            guest_call(ctx, K_TParticleCtrl_CopyRgbaViaThunk4);
        }
        guest_call(ctx, K_CardFigure_EndOverlayDraw);
        guest_call(ctx, K_Nj_PopMatrix);
        guest_call(ctx, K_Nj_PopMatrix);
    } while (0);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TItemType4A_ApplyDrawTransform(this) (original: 0x8007F650, 74 ins): phases 1..3 ->
 * RotateZ(0, +0x208); phase 4 with a model at +0x190 and +0x200 == 1 -> DrawObject(+0x190). */
void port_TItemType4A_ApplyDrawTransform(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const s32 ph = (s32)guest_call(ctx, K_Item_GetGlobal5B60);
    if (ph > 0 && ph < 4) {
        guest_call(ctx, K_Nj_RotateZ, 0, g_u32(ctx, self + EQUIP_DRAW_PARAM_208));
    } else if (ph == 4) {
        const u32 m = g_u32(ctx, self + EQUIP_MODEL_190);
        if (m != 0 && (s32)g_u32(ctx, self + EQUIP_DRAW_PARAM) == 1) guest_call(ctx, K_Nj_DrawObject, m);
    }
}

/* PSO3_TItemType30_ApplyDrawTransform(this) (original: 0x8007FC34, 31 ins): phase 1 -> BeginNoFog,
 * RotateZ(0, +0x200); phase 4 -> BeginNoFog, RotateZ(0, -(+0x200)). */
void port_TItemType30_ApplyDrawTransform(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const s32 ph = (s32)guest_call(ctx, K_Item_GetGlobal5B60);
    if (ph == 1) {
        guest_call(ctx, K_TItem_BeginNoFog);
        guest_call(ctx, K_Nj_RotateZ, 0, g_u32(ctx, self + EQUIP_DRAW_PARAM));
    } else if (ph == 4) {
        guest_call(ctx, K_TItem_BeginNoFog);
        guest_call(ctx, K_Nj_RotateZ, 0, 0u - g_u32(ctx, self + EQUIP_DRAW_PARAM));
    }
}

/* PSO3_TItemType60_DrawModelsAndTrails(this) (original: 0x8007FE40, 21 ins): slot 0x31, trails 0..2. */
void port_TItemType60_DrawModelsAndTrails(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_TItemEquip_CallWithSlot, self, 0x31);
    guest_call(ctx, K_TItemWeapon_UpdateTrailEffect, self, 0);
    guest_call(ctx, K_TItemWeapon_UpdateTrailEffect, self, 1);
    ctx->gpr[3] = guest_call(ctx, K_TItemWeapon_UpdateTrailEffect, self, 2);
}

/* PSO3_TItemCooldownWeapon_DrawExtraIfNotCooling(this) (original: 0x80080388, 50 ins): phase 1, extra
 * model (+0x190) present and cooldown counter (+0x23C) zero: sets the child node's three floats
 * (+0x20..+0x28) to a constant, clears node flag 4, draws the model, sets flag 4 and the floats to a
 * second constant.  Draws. */
void port_TItemCooldownWeapon_DrawExtraIfNotCooling(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (item_phase(ctx) != 1) return;
    const u32 model = g_u32(ctx, self + EQUIP_MODEL_190);
    if (model == 0) return;
    if ((s32)g_u32(ctx, self + EQUIP_COOLDOWN) != 0) return;
    const u32 node = g_u32(ctx, model + TREENODE_CHILD);
    if (node == 0) return;
    f64 c = pl(ctx, POOL_0_1_COOLDOWN_DRAWN);
    stfs(ctx, node + TREENODE_SCALE, c); stfs(ctx, node + TREENODE_SCALE + 4, c); stfs(ctx, node + TREENODE_SCALE + 8, c);
    clr_word(ctx, node, 4);
    guest_call(ctx, K_Nj_DrawObject, g_u32(ctx, self + EQUIP_MODEL_190));
    or_word(ctx, node, 4);
    c = pl(ctx, POOL_1_0_COOLDOWN_REST);
    stfs(ctx, node + TREENODE_SCALE, c); stfs(ctx, node + TREENODE_SCALE + 4, c); stfs(ctx, node + TREENODE_SCALE + 8, c);
}

/* PSO3_TItemFourShotWeapon_ApplyDrawTransform(this) (original: 0x80081114, 16 ins): phase 1 ->
 * RotateY(0, +0x200). */
void port_TItemFourShotWeapon_ApplyDrawTransform(CPUState* ctx) {
    const u32 self = ctx->gpr[3], s31 = ctx->gpr[31];
    ctx->gpr[31] = self;               /* or r31, r3, r3: item_phase replaces r3 (2026-11-19 fix) */
    if (item_phase(ctx) == 1) guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, self + EQUIP_DRAW_PARAM));
    ctx->gpr[31] = s31;
}

/* PSO3_TItemSpeedScaleWeapon_ApplyDrawTransform(this) (original: 0x800814BC, 32 ins): phase 0, byte
 * +0xEE == 3 and the flag word r13-0x5A30 set: builds six floats in the frame (x/y/z = constant A at
 * +8..+0x10, +0x18 / +0x1C = A, +0x14 = constant B) and passes (0, frame+8) to Nj func 0x803875F8. */
void port_TItemSpeedScaleWeapon_ApplyDrawTransform(CPUState* ctx) {
    enum { FRAME = 0x30, V = 8 };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    if (item_phase(ctx) == 0 &&
        (guest_call(ctx, K_TItemEquipBase_GetByteEE, self) & 0xFF) == 3 &&
        (s32)g_u32(ctx, SMALL_DATA(SDA_SPEEDSCALE_FLAG)) != 0) {
        const f64 a = pl(ctx, POOL_0_0_SPEEDSCALE_A), b = pl(ctx, POOL_1_0_SPEEDSCALE_B);
        stfs(ctx, sp + 0x10, a); stfs(ctx, sp + 0x0c, a); stfs(ctx, sp + 0x08, a);
        stfs(ctx, sp + 0x1c, a); stfs(ctx, sp + 0x18, a); stfs(ctx, sp + 0x14, b);
        guest_call(ctx, K_Nj_Func803875F8, 0, sp + V);
    }
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TItemSpeedScaleWeapon_DrawModelVariant3(this) (original: 0x800815F0, 23 ins): for byte +0xEE
 * == 3: clears r13-0x5A30, DrawModel, sets it to 1 and draws slot 0x23. */
void port_TItemSpeedScaleWeapon_DrawModelVariant3(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if ((guest_call(ctx, K_TItemEquipBase_GetByteEE, self) & 0xFF) != 3) return;
    g_w32(ctx, SMALL_DATA(SDA_SPEEDSCALE_FLAG), 0);
    guest_call(ctx, K_TItemEquip_DrawModel, self);
    g_w32(ctx, SMALL_DATA(SDA_SPEEDSCALE_FLAG), 1);
    ctx->gpr[3] = guest_call(ctx, K_TItemEquip_CallWithSlot, self, 0x23);
}

/* PSO3_TItemType28_ApplyDrawTransform(this) (original: 0x80081938, 31 ins): phase 1 -> ScaleV(+0x200). */
void port_TItemType28_ApplyDrawTransform(CPUState* ctx) {
    const u32 self = ctx->gpr[3], s31 = ctx->gpr[31];
    ctx->gpr[31] = self;               /* or r31, r3, r3: item_phase replaces r3 (2026-11-19 fix) */
    if (item_phase(ctx) == 1) guest_call(ctx, K_Nj_ScaleV, self + EQUIP_DRAW_PARAM);
    ctx->gpr[31] = s31;
}

/* PSO3_TItemType64_ApplyDrawTransform(this) (original: 0x80081AB0, 15 ins): phase 2 -> ScaleV(+0x200). */
void port_TItemType64_ApplyDrawTransform(CPUState* ctx) {
    const u32 self = ctx->gpr[3], s31 = ctx->gpr[31];
    ctx->gpr[31] = self;               /* or r31, r3, r3: item_phase replaces r3 (2026-11-19 fix) */
    if (item_phase(ctx) == 2) guest_call(ctx, K_Nj_ScaleV, self + EQUIP_DRAW_PARAM);
    ctx->gpr[31] = s31;
}

/* PSO3_TItemTwinRecoilA_ApplyDrawTransform(this) (original: 0x80081FCC, 17 ins): when the signed
 * word +0x218 equals the phase -> RotateY(0, +0x21C). */
void port_TItemTwinRecoilA_ApplyDrawTransform(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const s32 ph = item_phase(ctx);
    if ((s32)g_u32(ctx, self + EQUIP_DRAW_PARAM_218) == ph) guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, self + EQUIP_DRAW_PARAM_21C));
}

/* PSO3_TItemTwinRecoilA_DrawTwinModels(this) (original: 0x80082158, 10 ins): DrawAtAttachNode(this,
 * this+0x200, this+0x20C). */
void port_TItemTwinRecoilA_DrawTwinModels(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    ctx->gpr[3] = guest_call(ctx, PSO3_TItemEquip_DrawAtAttachNode, self, self + EQUIP_DRAW_PARAM, self + EQUIP_DRAW_PARAM_20C);
}

/* PSO3_TItemType69_DrawModelsAndTrails(this) (original: 0x80082B94, 31 ins): slot 0x31, trails 0 and 1,
 * slot 0x24 with +0xF4 replaced by +0x190, trails 2 and 3. */
void port_TItemType69_DrawModelsAndTrails(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_TItemEquip_CallWithSlot, self, 0x31);
    guest_call(ctx, K_TItemWeapon_UpdateTrailEffect, self, 0);
    guest_call(ctx, K_TItemWeapon_UpdateTrailEffect, self, 1);
    const u32 saved = g_u32(ctx, self + EQUIP_MODEL);
    g_w32(ctx, self + EQUIP_MODEL, g_u32(ctx, self + EQUIP_MODEL_190));
    guest_call(ctx, K_TItemEquip_CallWithSlot, self, 0x24);
    g_w32(ctx, self + EQUIP_MODEL, saved);
    guest_call(ctx, K_TItemWeapon_UpdateTrailEffect, self, 2);
    ctx->gpr[3] = guest_call(ctx, K_TItemWeapon_UpdateTrailEffect, self, 3);
}

/* PSO3_TItemType2F_ApplyDrawTransform(this) (original: 0x80082D90, 15 ins): phase 0 -> ScaleV(+0x200). */
void port_TItemType2F_ApplyDrawTransform(CPUState* ctx) {
    const u32 self = ctx->gpr[3], s31 = ctx->gpr[31];
    ctx->gpr[31] = self;               /* or r31, r3, r3: item_phase replaces r3 (2026-11-19 fix) */
    if (item_phase(ctx) == 0) guest_call(ctx, K_Nj_ScaleV, self + EQUIP_DRAW_PARAM);
    ctx->gpr[31] = s31;
}

/* PSO3_TItemType7D_DrawModelsAndTrails(this) (original: 0x80083150, 18 ins): slot 0x31, trails 0 / 1. */
void port_TItemType7D_DrawModelsAndTrails(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_TItemEquip_CallWithSlot, self, 0x31);
    guest_call(ctx, K_TItemWeapon_UpdateTrailEffect, self, 0);
    ctx->gpr[3] = guest_call(ctx, K_TItemWeapon_UpdateTrailEffect, self, 1);
}

/* PSO3_TItemType86_ApplyDrawTransform(this) (original: 0x80083330, 31 ins): phase 1 -> ScaleV(+0x204). */
void port_TItemType86_ApplyDrawTransform(CPUState* ctx) {
    const u32 self = ctx->gpr[3], s31 = ctx->gpr[31];
    ctx->gpr[31] = self;               /* or r31, r3, r3: item_phase replaces r3 (2026-11-19 fix) */
    if (item_phase(ctx) == 1) guest_call(ctx, K_Nj_ScaleV, self + EQUIP_DRAW_PARAM_204);
    ctx->gpr[31] = s31;
}

/* PSO3_TItemType77_DrawModel(this) (original: 0x800835A8, 10 ins): DrawAtAttachNode(this, +0x204, +0x210). */
void port_TItemType77_DrawModel(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    ctx->gpr[3] = guest_call(ctx, PSO3_TItemEquip_DrawAtAttachNode, self, self + EQUIP_DRAW_PARAM_204, self + EQUIP_DRAW_PARAM_210);
}

/* PSO3_TItemType83_DrawModel(this) (original: 0x80084CF4, 10 ins): the same. */
void port_TItemType83_DrawModel(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    ctx->gpr[3] = guest_call(ctx, PSO3_TItemEquip_DrawAtAttachNode, self, self + EQUIP_DRAW_PARAM_204, self + EQUIP_DRAW_PARAM_210);
}

/* PSO3_TItemModelByFlag4A_Render(this) (original: 0x800837D8, 35 ins): see model_by_flag_render.  Draws. */
void port_TItemModelByFlag4A_Render(CPUState* ctx) { model_by_flag_render(ctx, ctx->gpr[3]); }

/* PSO3_TItemModelByFlag4B_Render(this) (original: 0x800870E8, 35 ins): the same.  Draws. */
void port_TItemModelByFlag4B_Render(CPUState* ctx) { model_by_flag_render(ctx, ctx->gpr[3]); }

/* PSO3_TItemType84_ApplyDrawTransform(this) (original: 0x80083AEC, 30 ins): phase 1 and bit 2 of
 * the flag word +0x204 clear: draws the model +0x190 (bit 1 set) or +0x18C (bit 1 clear) when
 * present.  Draws. */
void port_TItemType84_ApplyDrawTransform(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (item_phase(ctx) != 1) return;
    if (guest_call(ctx, K_Bits32_Test, self + EQUIP_DRAW_PARAM_204, 2) != 0) return;
    u32 m;
    if (guest_call(ctx, K_Bits32_Test, self + EQUIP_DRAW_PARAM_204, 1) != 0) m = g_u32(ctx, self + EQUIP_MODEL_190);
    else m = g_u32(ctx, self + EQUIP_MODEL_18C);
    if (m != 0) guest_call(ctx, K_Nj_DrawObject, m);
}

/* PSO3_TItemType84_CacheDrawNodes(this) (original: 0x80083B64, 34 ins): sets flag 1 in +0x204, draws
 * slot 0x30 and caches the node-1 position into +0x208; replaces +0xF4 by +0x188, clears the flag,
 * draws slot 0x23 and caches the node-1 position into +0x214; restores +0xF4. */
void port_TItemType84_CacheDrawNodes(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved = g_u32(ctx, self + EQUIP_MODEL);
    guest_call(ctx, K_Bits32_Set, self + EQUIP_DRAW_PARAM_204, 1);
    guest_call(ctx, K_TItemEquip_CallWithSlot, self, 0x30);
    guest_call(ctx, K_TObj_GetModelNodePos, self, 1, self + EQUIP_DRAW_PARAM_208);
    g_w32(ctx, self + EQUIP_MODEL, g_u32(ctx, self + EQUIP_MODEL_188));
    guest_call(ctx, K_Flags_AndNot, self + EQUIP_DRAW_PARAM_204, 1);
    guest_call(ctx, K_TItemEquip_CallWithSlot, self, 0x23);
    ctx->gpr[3] = guest_call(ctx, K_TObj_GetModelNodePos, self, 1, self + EQUIP_DRAW_PARAM_214);
    g_w32(ctx, self + EQUIP_MODEL, saved);
}

/* PSO3_TItemType80_ApplyDrawTransform(this) (original: 0x80083D90, 16 ins): phase 0 -> RotateZ(0, +0x204). */
void port_TItemType80_ApplyDrawTransform(CPUState* ctx) {
    const u32 self = ctx->gpr[3], s31 = ctx->gpr[31];
    ctx->gpr[31] = self;               /* or r31, r3, r3: item_phase replaces r3 (2026-11-19 fix) */
    if (item_phase(ctx) == 0) guest_call(ctx, K_Nj_RotateZ, 0, g_u32(ctx, self + EQUIP_DRAW_PARAM_204));
    ctx->gpr[31] = s31;
}

/* PSO3_TItemFiveShotSpreadA_ApplyDrawTransform(this) (original: 0x8008447C, 23 ins): phase 1 ->
 * RotateZ(0, +0x208); then (phase re-read) phase 4 -> RotateZ(0, -(+0x208)). */
void port_TItemFiveShotSpreadA_ApplyDrawTransform(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (item_phase(ctx) == 1) guest_call(ctx, K_Nj_RotateZ, 0, g_u32(ctx, self + EQUIP_DRAW_PARAM_208));
    if (item_phase(ctx) == 4) guest_call(ctx, K_Nj_RotateZ, 0, 0u - g_u32(ctx, self + EQUIP_DRAW_PARAM_208));
}

/* PSO3_TItemDeployWeaponA_ApplyDrawTransform(this) (original: 0x800847CC, 20 ins): phase 1 ->
 * Nj_TranslateM(0, x = const, y = const2 * float +0x204, z = x). */
void port_TItemDeployWeaponA_ApplyDrawTransform(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (item_phase(ctx) != 1) return;
    const f64 x = pl(ctx, POOL_0_0_DEPLOY_A), k = pl(ctx, POOL_NEG1_0_DEPLOY_A);
    const f64 v = lfs(ctx, self + EQUIP_DRAW_PARAM_204);
    setf(ctx, 1, x);
    setf(ctx, 3, x);
    setf(ctx, 2, fmuls(k, v));
    guest_call(ctx, K_Nj_TranslateM, 0);
}

/* PSO3_TItemSpinWeaponA_ApplyDrawTransform(this) (original: 0x80084E2C, 16 ins): phase 3 ->
 * RotateX(0, +0x204). */
void port_TItemSpinWeaponA_ApplyDrawTransform(CPUState* ctx) {
    const u32 self = ctx->gpr[3], s31 = ctx->gpr[31];
    ctx->gpr[31] = self;               /* or r31, r3, r3: item_phase replaces r3 (2026-11-19 fix) */
    if (item_phase(ctx) == 3) guest_call(ctx, K_Nj_RotateX, 0, g_u32(ctx, self + EQUIP_DRAW_PARAM_204));
    ctx->gpr[31] = s31;
}

/* PSO3_TItemSpinWeaponA_DrawModelAndTrail(this) (original: 0x80084E6C, 52 ins): with an owner (+0xF0):
 * while the spin counter +0x210 is 0 the blade node (+0xF4 -> +0x2C -> +0x30 -> +0x30) is flagged
 * 0x10 around DrawModel and trail 0.  Draws. */
void port_TItemSpinWeaponA_DrawModelAndTrail(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (g_u32(ctx, self + EQUIP_OWNER) == 0) return;
    u32 n = g_u32(ctx, g_u32(ctx, self + EQUIP_MODEL) + TREENODE_CHILD);
    n = g_u32(ctx, n + TREENODE_NEXT);
    const u32 node = g_u32(ctx, n + TREENODE_NEXT);
    if ((s32)g_u32(ctx, self + EQUIP_DRAW_PARAM_210) == 0) or_word(ctx, node, 0x10);
    guest_call(ctx, K_TItemEquip_DrawModel, self);
    guest_call(ctx, K_TItemWeapon_UpdateTrailEffect, self, 0);
    if ((s32)g_u32(ctx, self + EQUIP_DRAW_PARAM_210) == 0) clr_word(ctx, node, 0x10);
}

/* PSO3_TItemType1F_ApplyDrawTransform(this) (original: 0x800856CC, 19 ins): phase 2 ->
 * RotateZ(0, +0x200) and the counter +0x200 advances by 0x1999 (wrap 16 bit). */
void port_TItemType1F_ApplyDrawTransform(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (item_phase(ctx) != 2) return;
    guest_call(ctx, K_Nj_RotateZ, 0, g_u32(ctx, self + EQUIP_DRAW_PARAM));
    ctx->gpr[3] = guest_call(ctx, K_Counter_AddWrap64k, self + EQUIP_DRAW_PARAM, 0x1999);
}

/* PSO3_TItemType19_DrawModelsAndTrails(this) (original: 0x80085C58, 64 ins): the +0x1F0 state
 * (signed halfword) is saved; for each of the two models (+0xF4, then +0x190 with slot 0x23) a
 * RollChance(this) of 0 forces the state to 8 and sets draw-state bit 4; trail 0 / 1 is updated
 * unless the state is 8; the model slot and the state are restored.  RollChance may draw random
 * numbers.  Draws. */
void port_TItemType19_DrawModelsAndTrails(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 r = guest_call(ctx, K_TItemType19_Get_1F0, self);
    const u32 saved = g_u32(ctx, self + EQUIP_MODEL);
    const u32 state = (u32)(s32)(s16)r;
    if (guest_call(ctx, K_TItemType19_RollChance, self) == 0) {
        guest_call(ctx, K_TItemType19_Set_1F0, self, 8);
        guest_call(ctx, K_Bits32_Set, ITEM_DRAWSTATE, 4);
    }
    guest_call(ctx, K_TItemEquip_DrawModel, self);
    if ((s16)guest_call(ctx, K_TItemType19_Get_1F0, self) != 8)
        guest_call(ctx, K_TItemWeapon_UpdateTrailEffect, self, 0);
    g_w32(ctx, self + EQUIP_MODEL, g_u32(ctx, self + EQUIP_MODEL_190));
    if (guest_call(ctx, K_TItemType19_RollChance, self) == 0) {
        guest_call(ctx, K_TItemType19_Set_1F0, self, 8);
        guest_call(ctx, K_Bits32_Set, ITEM_DRAWSTATE, 4);
    } else {
        guest_call(ctx, K_TItemType19_Set_1F0, self, state);
    }
    guest_call(ctx, K_TItemEquip_CallWithSlot, self, 0x23);
    if ((s16)guest_call(ctx, K_TItemType19_Get_1F0, self) != 8)
        guest_call(ctx, K_TItemWeapon_UpdateTrailEffect, self, 1);
    g_w32(ctx, self + EQUIP_MODEL, saved);
    guest_call(ctx, K_TItemType19_Set_1F0, self, state);
}

/* PSO3_TItemMesetaWeapon_ApplyDrawTransform(this) (original: 0x80085F20, 43 ins): byte +0xEE 6 and
 * phase 4 -> RotateZ(0, +0x200); byte 5 by phase: 1 -> Translate(+0x210), 2 -> Translate(+0x21C),
 * 3 -> ScaleV(+0x204). */
void port_TItemMesetaWeapon_ApplyDrawTransform(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 b = guest_call(ctx, K_TItemEquipBase_GetByteEE, self) & 0xFF;
    if (b == 6) {
        if (item_phase(ctx) == 4) guest_call(ctx, K_Nj_RotateZ, 0, g_u32(ctx, self + EQUIP_DRAW_PARAM));
    } else if (b == 5) {
        const s32 ph = item_phase(ctx);
        if (ph == 1) guest_call(ctx, K_Nj_Translate, self + EQUIP_DRAW_PARAM_210);
        else if (ph == 2) guest_call(ctx, K_Nj_Translate, self + EQUIP_DRAW_PARAM_21C);
        else if (ph == 3) guest_call(ctx, K_Nj_ScaleV, self + EQUIP_DRAW_PARAM_204);
    }
}

/* PSO3_TItemType3C_ApplyDrawTransform(this) (original: 0x80086220, 19 ins): phase 0 -> RotateZ(0, +0x200). */
void port_TItemType3C_ApplyDrawTransform(CPUState* ctx) {
    const u32 self = ctx->gpr[3], s31 = ctx->gpr[31];
    ctx->gpr[31] = self;               /* or r31, r3, r3: item_phase replaces r3 (2026-11-19 fix) */
    if (item_phase(ctx) == 0) guest_call(ctx, K_Nj_RotateZ, 0, g_u32(ctx, self + EQUIP_DRAW_PARAM));
    ctx->gpr[31] = s31;
}

/* PSO3_TItemTPDrainWeapon_ApplyDrawTransform(this) (original: 0x800867FC, 41 ins): by phase: 1 ->
 * Nj_TranslateM(0, c, c2 * float +0x27C, c); 2 -> RotateZ(0, +0x280); 5 -> RotateZ(0, -(+0x280));
 * 3, 4, 6 -> BeginNoFog. */
void port_TItemTPDrainWeapon_ApplyDrawTransform(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const s32 ph = item_phase(ctx);
    if (ph == 2) {
        guest_call(ctx, K_Nj_RotateZ, 0, g_u32(ctx, self + EQUIP_TPDRAIN_ANGLE));
    } else if (ph == 5) {
        guest_call(ctx, K_Nj_RotateZ, 0, 0u - g_u32(ctx, self + EQUIP_TPDRAIN_ANGLE));
    } else if (ph == 1) {
        const f64 x = pl(ctx, POOL_0_0_TPDRAIN), k = pl(ctx, POOL_NEG1_0_TPDRAIN);
        const f64 v = lfs(ctx, self + EQUIP_TPDRAIN_FLOAT);
        setf(ctx, 1, x);
        setf(ctx, 3, x);
        setf(ctx, 2, fmuls(k, v));
        guest_call(ctx, K_Nj_TranslateM, 0);
    } else if (ph == 3 || ph == 4 || ph == 6) {
        guest_call(ctx, K_TItem_BeginNoFog);
    }
}

/* PSO3_TItemType55_ApplyDrawTransform(this) (original: 0x80086A20, 20 ins): loads (Nj_GetMatrix) the
 * owner's matrix number `phase` (owner +0xF0 -> +0xDB4 table of 0x30-byte matrices); phase 9 also
 * BeginNoFog. */
void port_TItemType55_ApplyDrawTransform(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 ph = guest_call(ctx, K_Item_GetGlobal5B60);
    const u32 tbl = g_u32(ctx, g_u32(ctx, self + EQUIP_OWNER) + OWNER_MODEL_LIST);
    guest_call(ctx, K_Nj_GetMatrix, tbl + ph * 0x30);
    if ((s32)ph == 9) guest_call(ctx, K_TItem_BeginNoFog);
}

/* PSO3_TItemType13_ApplyDrawTransform(this) (original: 0x80086C44, 32 ins): phase 1 ->
 * RotateZ(0, -(+0x204)); 2 -> RotateZ(0, +0x204); 3 -> RotateX(0, +0x200). */
void port_TItemType13_ApplyDrawTransform(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const s32 ph = item_phase(ctx);
    if (ph == 1) guest_call(ctx, K_Nj_RotateZ, 0, 0u - g_u32(ctx, self + EQUIP_DRAW_PARAM_204));
    else if (ph == 2) guest_call(ctx, K_Nj_RotateZ, 0, g_u32(ctx, self + EQUIP_DRAW_PARAM_204));
    else if (ph == 3) guest_call(ctx, K_Nj_RotateX, 0, g_u32(ctx, self + EQUIP_DRAW_PARAM));
}

/* PSO3_TItemType07_ApplyDrawTransform(this) (original: 0x80086DE0, 22 ins): byte +0xEE == 5 and
 * phase 3 -> Nj_Scale(0, c, float +0x200, c). */
void port_TItemType07_ApplyDrawTransform(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if ((guest_call(ctx, K_TItemEquipBase_GetByteEE, self) & 0xFF) != 5) return;
    if (item_phase(ctx) != 3) return;
    const f64 c = pl(ctx, POOL_1_0_TYPE07);
    setf(ctx, 1, c);
    setf(ctx, 2, lfs(ctx, self + EQUIP_DRAW_PARAM));
    setf(ctx, 3, c);
    guest_call(ctx, K_Nj_Scale, 0);
}

/* PSO3_TItemType47_ApplyDrawTransform(this) (original: 0x800873EC, 30 ins): see apply_pick_model with
 * the flag word at +0x200.  Draws. */
void port_TItemType47_ApplyDrawTransform(CPUState* ctx) { apply_pick_model(ctx, ctx->gpr[3], ctx->gpr[3] + EQUIP_DRAW_PARAM); }

/* PSO3_TItemType47_CacheDrawNodes(this) (original: 0x80087464, 33 ins): sets flag 1 in +0x200,
 * DrawModel and caches node-1 position into +0x204; with +0xF4 replaced by +0x188 clears the flag,
 * draws slot 0x23 and caches the position into +0x210; restores +0xF4.  Draws. */
void port_TItemType47_CacheDrawNodes(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved = g_u32(ctx, self + EQUIP_MODEL);
    /* 2026-11-20 (sweep 4, card 369): the original's 0x10 frame (stmw r30 at +8) with r30 = this and
     * r31 = the saved +0xF4 during the calls; callees save them into their frames. */
    const u32 s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    const u32 f = port_frame_enter(ctx, 0x10);
    g_w32(ctx, f + 8, s30);
    g_w32(ctx, f + 0xc, s31);
    ctx->gpr[30] = self; ctx->gpr[31] = saved;
    guest_call(ctx, K_Bits32_Set, self + EQUIP_DRAW_PARAM, 1);
    guest_call(ctx, K_TItemEquip_DrawModel, self);
    guest_call(ctx, K_TObj_GetModelNodePos, self, 1, self + EQUIP_DRAW_PARAM_204);
    g_w32(ctx, self + EQUIP_MODEL, g_u32(ctx, self + EQUIP_MODEL_188));
    guest_call(ctx, K_Flags_AndNot, self + EQUIP_DRAW_PARAM, 1);
    guest_call(ctx, K_TItemEquip_CallWithSlot, self, 0x23);
    const u32 r = guest_call(ctx, K_TObj_GetModelNodePos, self, 1, self + EQUIP_DRAW_PARAM_210);
    g_w32(ctx, self + EQUIP_MODEL, saved);
    ctx->gpr[30] = s30; ctx->gpr[31] = s31;
    port_frame_leave(ctx, 0x10);
    ctx->gpr[3] = r;
}

/* PSO3_TItemType48_DrawModel(this) (original: 0x80087970, 10 ins): DrawAtAttachNode(this, +0x200, +0x20C). */
void port_TItemType48_DrawModel(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    ctx->gpr[3] = guest_call(ctx, PSO3_TItemEquip_DrawAtAttachNode, self, self + EQUIP_DRAW_PARAM, self + EQUIP_DRAW_PARAM_20C);
}

/* PSO3_TItemType49_DrawModel(this) (original: 0x8008A870, 10 ins): the same. */
void port_TItemType49_DrawModel(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    ctx->gpr[3] = guest_call(ctx, PSO3_TItemEquip_DrawAtAttachNode, self, self + EQUIP_DRAW_PARAM, self + EQUIP_DRAW_PARAM_20C);
}

/* PSO3_TItemType18_ApplyDrawTransform(this) (original: 0x80087B54, 16 ins): phase > 0 -> RotateX(0, +0x200). */
void port_TItemType18_ApplyDrawTransform(CPUState* ctx) {
    const u32 self = ctx->gpr[3], s31 = ctx->gpr[31];
    ctx->gpr[31] = self;               /* or r31, r3, r3: item_phase replaces r3 (2026-11-19 fix) */
    if (item_phase(ctx) > 0) guest_call(ctx, K_Nj_RotateX, 0, g_u32(ctx, self + EQUIP_DRAW_PARAM));
    ctx->gpr[31] = s31;
}

/* PSO3_TItemBladeAngleWeapon_ApplyDrawTransform(this) (original: 0x80087CEC, 16 ins): phase 0 ->
 * RotateZ(0, +0x200). */
void port_TItemBladeAngleWeapon_ApplyDrawTransform(CPUState* ctx) {
    const u32 self = ctx->gpr[3], s31 = ctx->gpr[31];
    ctx->gpr[31] = self;               /* or r31, r3, r3: item_phase replaces r3 (2026-11-19 fix) */
    if (item_phase(ctx) == 0) guest_call(ctx, K_Nj_RotateZ, 0, g_u32(ctx, self + EQUIP_DRAW_PARAM));
    ctx->gpr[31] = s31;
}

/* PSO3_TItemOpenAngleWeapon_ApplyDrawTransform(this) (original: 0x80089848, 16 ins): phase 1 ->
 * RotateX(0, +0x200). */
void port_TItemOpenAngleWeapon_ApplyDrawTransform(CPUState* ctx) {
    const u32 self = ctx->gpr[3], s31 = ctx->gpr[31];
    ctx->gpr[31] = self;               /* or r31, r3, r3: item_phase replaces r3 (2026-11-19 fix) */
    if (item_phase(ctx) == 1) guest_call(ctx, K_Nj_RotateX, 0, g_u32(ctx, self + EQUIP_DRAW_PARAM));
    ctx->gpr[31] = s31;
}

/* PSO3_TItemType3A_ApplyDrawTransform(this) (original: 0x80089C9C, 15 ins): phase 2 -> ScaleV(+0x200). */
void port_TItemType3A_ApplyDrawTransform(CPUState* ctx) {
    const u32 self = ctx->gpr[3], s31 = ctx->gpr[31];
    ctx->gpr[31] = self;               /* or r31, r3, r3: item_phase replaces r3 (2026-11-19 fix) */
    if (item_phase(ctx) == 2) guest_call(ctx, K_Nj_ScaleV, self + EQUIP_DRAW_PARAM);
    ctx->gpr[31] = s31;
}

/* PSO3_TItemType3B_ApplyDrawTransform(this) (original: 0x8008A990, 15 ins): phase 2 -> ScaleV(+0x200). */
void port_TItemType3B_ApplyDrawTransform(CPUState* ctx) {
    const u32 self = ctx->gpr[3], s31 = ctx->gpr[31];
    ctx->gpr[31] = self;               /* or r31, r3, r3: item_phase replaces r3 (2026-11-19 fix) */
    if (item_phase(ctx) == 2) guest_call(ctx, K_Nj_ScaleV, self + EQUIP_DRAW_PARAM);
    ctx->gpr[31] = s31;
}

/* PSO3_TItemSlicerA_ApplyDrawTransform(this) (original: 0x80088598, 50 ins): by byte +0xEE: 5 -> phase 1
 * RotateX(0, +0x200), phase 2 ScaleV(+0x204); 7 -> phase 2 RotateZ(0, +0x200), phase 4
 * Translate(+0x204). */
void port_TItemSlicerA_ApplyDrawTransform(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 b = guest_call(ctx, K_TItemEquipBase_GetByteEE, self) & 0xFF;
    if (b == 5) {
        const s32 ph = item_phase(ctx);
        if (ph == 1) guest_call(ctx, K_Nj_RotateX, 0, g_u32(ctx, self + EQUIP_DRAW_PARAM));
        else if (ph == 2) guest_call(ctx, K_Nj_ScaleV, self + EQUIP_DRAW_PARAM_204);
    } else if (b == 7) {
        const s32 ph = item_phase(ctx);
        if (ph == 2) guest_call(ctx, K_Nj_RotateZ, 0, g_u32(ctx, self + EQUIP_DRAW_PARAM));
        else if (ph == 4) guest_call(ctx, K_Nj_Translate, self + EQUIP_DRAW_PARAM_204);
    }
}

/* PSO3_TItemFiveShotSpreadB_ApplyDrawTransform(this) (original: 0x800889DC, 56 ins): phase p against
 * the five phase-ids at +0x214 / +0x218 / +0x21C / +0x220 / +0x224.  Byte +0xEE != 6: at +0x224
 * Nj_TranslateM(0, c, float +0x22C, c); the angle a = +0x228.  Byte 6: at +0x224 RotateX(0, -(+0x228));
 * a = (2 * +0x228) / 3.  Then +0x214 or +0x21C -> RotateZ(0, a); +0x218 or +0x220 -> RotateZ(0, -a). */
void port_TItemFiveShotSpreadB_ApplyDrawTransform(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const s32 ph = item_phase(ctx);
    const u32 b = guest_call(ctx, K_TItemEquipBase_GetByteEE, self) & 0xFF;
    s32 a;
    if (b != 6) {
        if (ph == (s32)g_u32(ctx, self + EQUIP_DRAW_PARAM_224)) {
            const f64 c = pl(ctx, POOL_0_0_FIVESHOT_B);
            setf(ctx, 1, c);
            setf(ctx, 2, lfs(ctx, self + EQUIP_DRAW_PARAM_22C));
            setf(ctx, 3, c);
            guest_call(ctx, K_Nj_TranslateM, 0);
        }
        a = (s32)g_u32(ctx, self + EQUIP_DRAW_PARAM_228);
    } else {
        if (ph == (s32)g_u32(ctx, self + EQUIP_DRAW_PARAM_224))
            guest_call(ctx, K_Nj_RotateX, 0, 0u - g_u32(ctx, self + EQUIP_DRAW_PARAM_228));
        a = port_div((s32)(g_u32(ctx, self + EQUIP_DRAW_PARAM_228) << 1), 3);
    }
    if (ph == (s32)g_u32(ctx, self + EQUIP_DRAW_PARAM_214) || ph == (s32)g_u32(ctx, self + EQUIP_DRAW_PARAM_21C))
        guest_call(ctx, K_Nj_RotateZ, 0, (u32)a);
    if (ph == (s32)g_u32(ctx, self + EQUIP_DRAW_PARAM_218) || ph == (s32)g_u32(ctx, self + EQUIP_DRAW_PARAM_220))
        guest_call(ctx, K_Nj_RotateZ, 0, 0u - (u32)a);
}

/* PSO3_TItemBallisticModel_Render(this) (original: 0x80088FE4, 34 ins): the item (id +0x1C, an
 * equip-state-2 item) must have a model (+0x190): texture list from Object_Get24F(item), matrix,
 * translate +0x2C, yaw +0x3C, pitch +0x38, roll +0x40, draw, pop.  Draws. */
void port_TItemBallisticModel_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 item = guest_call(ctx, K_TItem_GetIfKind2, g_u32(ctx, self + BALLISTIC_ITEM_ID));
    if (item == 0) return;
    const u32 model = g_u32(ctx, item + EQUIP_MODEL_190);
    if (model == 0) return;
    const u32 tex = guest_call(ctx, K_Object_Get24F, item);
    guest_call(ctx, K_Nj_SetTexListIfNotNull, tex);
    guest_call(ctx, K_Nj_PushMatrix);
    guest_call(ctx, K_Nj_Translate, self + BALLISTIC_POS);
    guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, self + BALLISTIC_YAW));
    guest_call(ctx, K_Nj_RotateX, 0, g_u32(ctx, self + BALLISTIC_PITCH));
    guest_call(ctx, K_Nj_RotateZ, 0, g_u32(ctx, self + BALLISTIC_ROLL));
    guest_call(ctx, K_Nj_DrawObject, model);
    guest_call(ctx, K_Nj_PopMatrix);
}

/* PSO3_TItemDeployWeaponB_ApplyDrawTransform(this) (original: 0x80089208, 20 ins): phase 1 ->
 * Nj_TranslateM(0, x = const, y = const2 * float +0x200, z = x). */
void port_TItemDeployWeaponB_ApplyDrawTransform(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (item_phase(ctx) != 1) return;
    const f64 x = pl(ctx, POOL_0_0_DEPLOY_B), k = pl(ctx, POOL_NEG1_0_DEPLOY_B);
    const f64 v = lfs(ctx, self + EQUIP_DRAW_PARAM);
    setf(ctx, 1, x);
    setf(ctx, 3, x);
    setf(ctx, 2, fmuls(k, v));
    guest_call(ctx, K_Nj_TranslateM, 0);
}

/* PSO3_TItemType5C_ApplyDrawTransform(this) (original: 0x8008993C, 34 ins): phase 1 -> BeginNoFog,
 * RotateY(0, +0x200); phase 3 -> BeginNoFog, RotateY(0, -(+0x200)). */
void port_TItemType5C_ApplyDrawTransform(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const s32 ph = item_phase(ctx);
    if (ph == 1) {
        guest_call(ctx, K_TItem_BeginNoFog);
        guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, self + EQUIP_DRAW_PARAM));
    } else if (ph == 3) {
        guest_call(ctx, K_TItem_BeginNoFog);
        guest_call(ctx, K_Nj_RotateY, 0, 0u - g_u32(ctx, self + EQUIP_DRAW_PARAM));
    }
}

/* PSO3_TItemType23_ApplyDrawTransform(this) (original: 0x80089B58, 32 ins): phase 1 -> BeginNoFog,
 * RotateZ(0, +0x200); phase 2 -> BeginNoFog, RotateZ(0, -(+0x200)); phase 3 -> BeginNoFog. */
void port_TItemType23_ApplyDrawTransform(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 s31 = frame10_r31_enter(ctx, self);   /* 2026-11-20 (sweep 5, card 401) */
    const s32 ph = item_phase(ctx);
    if (ph == 1) {
        guest_call(ctx, K_TItem_BeginNoFog);
        guest_call(ctx, K_Nj_RotateZ, 0, g_u32(ctx, self + EQUIP_DRAW_PARAM));
    } else if (ph == 2) {
        guest_call(ctx, K_TItem_BeginNoFog);
        guest_call(ctx, K_Nj_RotateZ, 0, 0u - g_u32(ctx, self + EQUIP_DRAW_PARAM));
    } else if (ph == 3) {
        guest_call(ctx, K_TItem_BeginNoFog);
    }
    frame10_r31_leave(ctx, s31);
}

/* PSO3_TItemSlicerB_ApplyDrawTransform(this) (original: 0x8008A290, 45 ins): phase 1 ->
 * RotateX(0, +0x20C); 2 -> ScaleV(+0x200); 3 -> RotateX(0, -(+0x20C)). */
void port_TItemSlicerB_ApplyDrawTransform(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const s32 ph = item_phase(ctx);
    if (ph == 1) guest_call(ctx, K_Nj_RotateX, 0, g_u32(ctx, self + EQUIP_DRAW_PARAM_20C));
    else if (ph == 2) guest_call(ctx, K_Nj_ScaleV, self + EQUIP_DRAW_PARAM);
    else if (ph == 3) guest_call(ctx, K_Nj_RotateX, 0, 0u - g_u32(ctx, self + EQUIP_DRAW_PARAM_20C));
}

/* PSO3_TItemType0A_ApplyDrawTransform(this) (original: 0x8008AC24, 23 ins): byte +0xEE == 5 and
 * phase 1 -> uniform Nj_Scale by the float +0x200. */
void port_TItemType0A_ApplyDrawTransform(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if ((guest_call(ctx, K_TItemEquipBase_GetByteEE, self) & 0xFF) != 5) return;
    if (item_phase(ctx) != 1) return;
    const f64 s = lfs(ctx, self + EQUIP_DRAW_PARAM);
    setf(ctx, 1, s); setf(ctx, 2, s); setf(ctx, 3, s);
    guest_call(ctx, K_Nj_Scale, 0);
}

/* PSO3_TItemSpinner_Render(this) (original: 0x8008AF28, 37 ins): valid, with model (+0x58) and
 * texture list (+0x5C): matrix, texture list, translate +0x1C, yaw +0x2C, pitch +0x28, draw, pop.
 * Draws. */
void port_TItemSpinner_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (guest_call(ctx, K_TItemShootModel_IsValid, self) == 0) return;
    if (g_u32(ctx, self + SHOOT_MODEL) == 0) return;
    if (g_u32(ctx, self + SHOOT_TEXLIST) == 0) return;
    guest_call(ctx, K_Nj_PushMatrix);
    guest_call(ctx, K_Nj_SetTexListIfNotNull, g_u32(ctx, self + SHOOT_TEXLIST));
    guest_call(ctx, K_Nj_Translate, self + SHOOT_POS);
    guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, self + SHOOT_YAW));
    guest_call(ctx, K_Nj_RotateX, 0, g_u32(ctx, self + SHOOT_ROT));
    guest_call(ctx, K_Nj_DrawObject, g_u32(ctx, self + SHOOT_MODEL));
    guest_call(ctx, K_Nj_PopMatrix);
}

/* PSO3_TItemSpinWeaponB_ApplyDrawTransform(this) (original: 0x8008B1CC, 16 ins): phase 3 ->
 * RotateX(0, +0x200). */
void port_TItemSpinWeaponB_ApplyDrawTransform(CPUState* ctx) {
    const u32 self = ctx->gpr[3], s31 = ctx->gpr[31];
    ctx->gpr[31] = self;               /* or r31, r3, r3: item_phase replaces r3 (2026-11-19 fix) */
    if (item_phase(ctx) == 3) guest_call(ctx, K_Nj_RotateX, 0, g_u32(ctx, self + EQUIP_DRAW_PARAM));
    ctx->gpr[31] = s31;
}

/* PSO3_TItemSpinWeaponB_DrawModelAndTrail(this) (original: 0x8008B20C, 52 ins): as SpinWeaponA but the
 * spin counter is +0x20C.  Draws. */
void port_TItemSpinWeaponB_DrawModelAndTrail(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (g_u32(ctx, self + EQUIP_OWNER) == 0) return;
    u32 n = g_u32(ctx, g_u32(ctx, self + EQUIP_MODEL) + TREENODE_CHILD);
    n = g_u32(ctx, n + TREENODE_NEXT);
    const u32 node = g_u32(ctx, n + TREENODE_NEXT);
    if ((s32)g_u32(ctx, self + EQUIP_DRAW_PARAM_20C) == 0) or_word(ctx, node, 0x10);
    guest_call(ctx, K_TItemEquip_DrawModel, self);
    guest_call(ctx, K_TItemWeapon_UpdateTrailEffect, self, 0);
    if ((s32)g_u32(ctx, self + EQUIP_DRAW_PARAM_20C) == 0) clr_word(ctx, node, 0x10);
}

/* PSO3_TItemTwinRecoilB_DrawModelsAndCacheNodes(this) (original: 0x8008B424, 30 ins): DrawModel and
 * caches node 3 -> +0x210, node 1 -> +0x228; slot 0x23, then node 3 -> +0x21C, node 1 -> +0x234. */
void port_TItemTwinRecoilB_DrawModelsAndCacheNodes(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_TItemEquip_DrawModel, self);
    guest_call(ctx, K_TObj_GetModelNodePos, self, 3, self + EQUIP_DRAW_PARAM_210);
    guest_call(ctx, K_TObj_GetModelNodePos, self, 1, self + EQUIP_DRAW_PARAM_228);
    guest_call(ctx, K_TItemEquip_CallWithSlot, self, 0x23);
    guest_call(ctx, K_TObj_GetModelNodePos, self, 3, self + EQUIP_DRAW_PARAM_21C);
    ctx->gpr[3] = guest_call(ctx, K_TObj_GetModelNodePos, self, 1, self + EQUIP_DRAW_PARAM_234);
}

/* PSO3_TItemTwinRecoilB_ApplyDrawTransform(this) (original: 0x8008B49C, 15 ins): phase 2 -> Translate(+0x204). */
void port_TItemTwinRecoilB_ApplyDrawTransform(CPUState* ctx) {
    const u32 self = ctx->gpr[3], s31 = ctx->gpr[31];
    ctx->gpr[31] = self;               /* or r31, r3, r3: item_phase replaces r3 (2026-11-19 fix) */
    if (item_phase(ctx) == 2) guest_call(ctx, K_Nj_Translate, self + EQUIP_DRAW_PARAM_204);
    ctx->gpr[31] = s31;
}

/* PSO3_TItemType65_ApplyDrawTransform(this) (original: 0x8008B830, 15 ins): phase 1 -> Translate(+0x200). */
void port_TItemType65_ApplyDrawTransform(CPUState* ctx) {
    const u32 self = ctx->gpr[3], s31 = ctx->gpr[31];
    ctx->gpr[31] = self;               /* or r31, r3, r3: item_phase replaces r3 (2026-11-19 fix) */
    if (item_phase(ctx) == 1) guest_call(ctx, K_Nj_Translate, self + EQUIP_DRAW_PARAM);
    ctx->gpr[31] = s31;
}

/* PSO3_TItemRecoilSpawnWeapon_ApplyDrawTransform(this) (original: 0x8008BAE0, 44 ins): phase 1 ->
 * Translate(+0x214); phase 2 -> ScaleV(+0x204). */
void port_TItemRecoilSpawnWeapon_ApplyDrawTransform(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const s32 ph = item_phase(ctx);
    if (ph == 1) guest_call(ctx, K_Nj_Translate, self + EQUIP_DRAW_PARAM_214);
    else if (ph == 2) guest_call(ctx, K_Nj_ScaleV, self + EQUIP_DRAW_PARAM_204);
}

/* PSO3_TItemType6B_ApplyDrawTransform(this) (original: 0x8008BE18, 15 ins): phase 1 -> Translate(+0x204). */
void port_TItemType6B_ApplyDrawTransform(CPUState* ctx) {
    const u32 self = ctx->gpr[3], s31 = ctx->gpr[31];
    ctx->gpr[31] = self;               /* or r31, r3, r3: item_phase replaces r3 (2026-11-19 fix) */
    if (item_phase(ctx) == 1) guest_call(ctx, K_Nj_Translate, self + EQUIP_DRAW_PARAM_204);
    ctx->gpr[31] = s31;
}
