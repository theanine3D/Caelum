/* enemy.c - render: 20 port(s), split out of hand_drwa.c, render_draw.c; the original headers are in
 * caelum/port/_split_done/. See port.h for the rules of a port. */

#include "port.h"

#include "layout.h"

#include <stdlib.h>

#include <stdio.h>

/* ---- Field offsets of the enemy objects (this = r3 of the ports below) ---- */
enum {
    ENEMY_TEXLIST = 0x24,
    ENEMY_POS_X = 0x38,
    ENEMY_POS_Y = 0x3C,
    ENEMY_POS_Z = 0x40,
    ENEMY_YAW = 0x60,
    ENEMY_FLOOR_NORMAL = 0x248,
    ENEMY_DISPLAY_NAME_ID = 0x370,
    OBJ_POS = 0x2FC,   /* Vec3 world position (same name as sys/obj_enemy_base.c) */
};

/* ---- TObjEneMe1Canadin light trail ring buffer ---- */
enum {
    TRAIL_BASE_INDEX = 0x1C,
    TRAIL_CAPACITY = 0x20,
    TRAIL_HEAD = 0x24,
    TRAIL_VERTS = 0x28,
    TRAIL_RECORDS = 0x2C,
};

/* ---- TEnemyPaired ---- */
enum {
    PAIRED_MOTION_CB = 0x39C,   /* motion callback for the skinned body draw */
    PAIRED_ANCHOR_X = 0x3A0,    /* x of the point the ground marker is blended towards (z at +0x3A8) */
    PAIRED_ANCHOR_Z = 0x3A8,
    PAIRED_DRAW_ENABLE = 0x3DC, /* non-zero: the body is drawn */
    PAIRED_VIEW_EFFECTS = 0x400, /* per-view effect sub-objects, SUBEFFECT_SIZE bytes each */
    PAIRED_FLOOR_Y = 0x384,
    PAIRED_MARKER_ENABLE = 0x3E0,
};

/* ---- TEnemyPartAttached ---- */
enum {
    PART_STATE = 0x378,
    PART_PARENT_LINK = 0x384,
    PART_MARKER_POS = 0x3A4,
    PART_MARKER_POS_Y = 0x3A8,
    PART_MARKER_POS_Z = 0x3AC,
    PART_MARKER_SRC = 0x3E0,
    PART_MOTION_CB = 0x3DC,     /* motion callback for the skinned body draw */
    PART_VIEW_EFFECTS = 0x3EC,  /* per-view effect sub-objects, SUBEFFECT_SIZE bytes each */
};

/* ---- TObjEneSlimeTailAttack / WaterBomb ---- */
enum {
    TAIL_PROGRESS = 0xC0,
    TAIL_TARGET = 0x374,
    TAIL_ACTIVE = 0x378,
    TAIL_FLOOR_Y = 0x380,
    TAIL_SCALE = 0x38C,
    TAIL_POSE = 0x390,
    TAIL_FLOOR_POINTS = 0x39C,
    BOMB_FLOOR_Y = 0x380,
};

/* ---- TObjEneSlimeOne ---- */
enum {
    SLIME_PART_ORIGIN = 0x374,
    SLIME_HEAP = 0x380,
    SLIME_RENDER_DATA = 0x388,
    SLIME_FADE = 0x3A0,
    SLIME_Y_OFFSET = 0x3A4,
    SLIME_ROT = 0x3A8,
    SLIME_MODEL_INDEX = 0x3F4,
};

/* ---- slime render data (rd) fields ---- */
enum {
    SLIMERD_MODEL = 0x0,
    SLIMERD_STATE = 0x4,
    SLIMERD_MOTION_A = 0x8,
    SLIMERD_MOTION_A2 = 0x10,
    SLIMERD_MOTION_A3 = 0x14,
    SLIMERD_MOTION_B = 0x18,
    SLIMERD_TEXLIST_B = 0x1C,
    SLIMERD_MOTION_B2 = 0x20,
    SLIMERD_FRAME = 0x30,
    SLIMERD_TEXLIST = 0xC,
};

/* ---- trail source record / output vertex layouts ---- */
enum {
    TRAILREC_WEIGHT = 0x00,
    TRAILREC_WORD = 0x04,
    TRAILREC_BASE_X = 0x08,
    TRAILREC_BASE_Y = 0x0C,
    TRAILREC_BASE_Z = 0x10,
    TRAILREC_SIZE = 0x14,
    TRAILVERT_X = 0x00,
    TRAILVERT_Y = 0x04,
    TRAILVERT_Z = 0x08,
    TRAILVERT_WORD = 0x0C,
    TRAILVERT_SIZE = 0x10,
};

/* ---- scene light parameter block (same names as render/nj_rndb.c) and its stack copy ---- */
enum {
    LIGHT_DIR = 0xC,
    LIGHT_COLOR = 0x28,
    LIGHT_AMBIENT_VEC = 0x38,
    STK_LIGHT_COPY = 0x28,      /* copy of the scene light block */
    STK_LIGHT_SRC = 0x40,       /* u16[6] colour source */
    STK_LIGHT_COL_A = 0x8,      /* f32[4] unpacked colour a */
    STK_LIGHT_COL_B = 0x18,     /* f32[4] unpacked colour b */
};

/* ---- area light record (GAME_AREA_LIGHTS / _B) ---- */
enum {
    ALIGHT_DIR = 0x00,
    ALIGHT_COLOR = 0x10,
    ALIGHT_AMBIENT = 0x20,
    ALIGHT_FLAGS = 0x24,
    ALIGHT_AREA = 0x28,
    ALIGHT_SIZE = 0x2C,
};
#define SUBEFFECT_SIZE 0x1Cu    /* per-view effect sub-object */

/* ---- Stack slots (sp + ...) ---- */
enum {
    STK_ANGLE_Z = 0x8,
    STK_DELTA_X = 0x8,
    STK_POS_X = 0x8,
    STK_TAIL_CENTRE_X = 0x8,
    STK_TRAIL_DIR_X = 0x8,
    STK_ANGLE_X = 0xC,
    STK_DELTA_Y = 0xC,
    STK_POS_Y = 0xC,
    STK_TAIL_CENTRE_Y = 0xC,
    STK_TRAIL_DIR_Y = 0xC,
    STK_DELTA_Z = 0x10,
    STK_HIT_NORMAL = 0x10,
    STK_POS_Z = 0x10,
    STK_SCALE_X = 0x10,
    STK_TAIL_CENTRE_Z = 0x10,
    STK_TRAIL_DIR_Z = 0x10,
    STK_PART_SCALE_X = 0x14,
    STK_SCALE_Y = 0x14,
    STK_TAIL_DELTA_X = 0x14,
    STK_PART_SCALE_Y = 0x18,
    STK_SCALE_Z = 0x18,
    STK_TAIL_DELTA_Y = 0x18,
    STK_PART_SCALE_Z = 0x1C,
    STK_POINT_X = 0x1C,
    STK_TAIL_DELTA_Z = 0x1C,
    STK_CENTRE_X = 0x20,
    STK_POINT_Y = 0x20,
    STK_TAIL_FCTIWZ = 0x20,
    STK_CENTRE_Y = 0x24,
    STK_POINT_Z = 0x24,
    STK_PART_FCTIWZ = 0x30,
};

/* ---- Constants ---- */
#define ANGLE_90_DEG            0x4000u        /* angle units: 65536 = a full turn */
#define RAD_TO_ANGLE_F64        G_RAD_TO_ANGLE_F64    /* f64 10430.38 = 65536 / (2 pi): radians (atan2f) -> angle units */
#define CANADIN_TRAIL_DIR       G_CAM_BASIS_SIDE    /* 3 floats copied to the trail direction (sp+8) */
#define SLIME_PART_MODEL_TABLE  G_SLIME_PART_MODEL_TABLE    /* s32[]: model ids of the slime part, indexed by SLIME_MODEL_INDEX */
#define SLIME_VARIANT_MODEL_TABLE G_SLIME_VARIANT_MODEL_TABLE  /* s32[]: model ids of the slime variants, indexed by Object_Get3f4 */
#define RF_ENV_SHADED           0x00400000u    /* NJ_RENDER_MODE bit set while the shaded env-map variant draws */
#define RF_BIT_01000000         0x01000000u    /* NJ_RENDER_MODE bit set around a plain enemy body draw */
#define RF_BITS_ENEMY_RENDER2   0xC10u         /* NJ_RENDER_MODE bits set by TObjEnemy_Render2 */
#define RF_BITS_ENEMY_RENDER2_CLEAR 0xC11u     /* ... and the bits it clears afterwards (adds bit 0) */

/* ---- Constant pool floats (r2-relative; value in the comment) ---- */
#define TRAIL_MIRROR_SCALE           CONST_POOL(-0x79B0)   /* f32 -1 */
#define F32_20_78F0                  CONST_POOL(-0x78F0)   /* f32 20 */
#define F32_5_78E4                   CONST_POOL(-0x78E4)   /* f32 5 */
#define PAIRED_MARKER_FADE_MIN       CONST_POOL(-0x78E0)   /* f32 0 */
#define F32_500_7890                 CONST_POOL(-0x7890)   /* f32 500 */
#define PAIRED_MARKER_MAX_RISE       CONST_POOL(-0x7888)   /* f32 19.8 */
#define F32_0_25_7884                CONST_POOL(-0x7884)   /* f32 0.25 */
#define F32_0_75_7880                CONST_POOL(-0x7880)   /* f32 0.75 */
#define PAIRED_MARKER_LIFT           CONST_POOL(-0x787C)   /* f32 0.2 */
#define PAIRED_MARKER_FADE_HEIGHT    CONST_POOL(-0x7878)   /* f32 40 */
#define F32_0_1_7874                 CONST_POOL(-0x7874)   /* f32 0.1 */
#define F32_0_65_7870                CONST_POOL(-0x7870)   /* f32 0.65 */
#define F32_1_786C                   CONST_POOL(-0x786C)   /* f32 1 */
#define F32_2_7868                   CONST_POOL(-0x7868)   /* f32 2 */
#define F32_0_7860                   CONST_POOL(-0x7860)   /* f32 0 */
#define F32_1_7854                   CONST_POOL(-0x7854)   /* f32 1 */
#define F32_500_7824                 CONST_POOL(-0x7824)   /* f32 500 */
#define F32_0_2_77F8                 CONST_POOL(-0x77F8)   /* f32 0.2 */
#define F32_2_77F4                   CONST_POOL(-0x77F4)   /* f32 2 */
#define F32_20_77F0                  CONST_POOL(-0x77F0)   /* f32 20 */
#define FLOOR_PROBE_LIFT             CONST_POOL(-0x77C4)   /* f32 10 */
#define MARKER_LIFT                  CONST_POOL(-0x77C0)   /* f32 0.1 */
#define F32_0_75_77BC                CONST_POOL(-0x77BC)   /* f32 0.75 */
#define F32_0_5_77B8                 CONST_POOL(-0x77B8)   /* f32 0.5 */
#define F32_1_77B4                   CONST_POOL(-0x77B4)   /* f32 1 */
#define F32_N0_5_77B0                CONST_POOL(-0x77B0)   /* f32 -0.5 */
#define F32_0_05_77AC                CONST_POOL(-0x77AC)   /* f32 0.05 */
#define F32_0_1_77A8                 CONST_POOL(-0x77A8)   /* f32 0.1 */
#define TAIL_STRETCH_FRAMES          CONST_POOL(-0x77A4)   /* f32 7 */
#define F32_41_77A0                  CONST_POOL(-0x77A0)   /* f32 41 */
#define F32_48_779C                  CONST_POOL(-0x779C)   /* f32 48 */
#define F32_12_7798                  CONST_POOL(-0x7798)   /* f32 12 */
#define F32_35_7794                  CONST_POOL(-0x7794)   /* f32 35 */
#define ZERO_777C                    CONST_POOL(-0x777C)   /* f32 0 */
#define BOMB_FADE_HEIGHT             CONST_POOL(-0x7768)   /* f32 40 */
#define F32_0_65_7764                CONST_POOL(-0x7764)   /* f32 0.65 */
#define F32_20_774C                  CONST_POOL(-0x774C)   /* f32 20 */
#define PART_CENTRE_Y_OFFSET         CONST_POOL(-0x7748)   /* f32 -1.125 */
#define F32_1_25_7744                CONST_POOL(-0x7744)   /* f32 1.25 */
#define F32_0_214286_7740            CONST_POOL(-0x7740)   /* f32 0.2142857 */
#define F32_11_773C                  CONST_POOL(-0x773C)   /* f32 11 */
#define F32_N1_7738                  CONST_POOL(-0x7738)   /* f32 -1 */
#define F32_500_7708                 CONST_POOL(-0x7708)   /* f32 500 */

static const u32 K_TestFlagsAt30       = PSO3_TestFlagsAt30_8000EFEC;

static const u32 K_Object_ProcessFlag  = PSO3_Object_ProcessFlag;

static const u32 K_Nj_PushMatrix       = PSO3_Nj_PushMatrix_803881B4;

static const u32 K_Nj_PopMatrix        = PSO3_Nj_PopMatrix_80388200;

static const u32 K_Nj_TranslateM       = PSO3_Nj_TranslateM_80387CA8;

static const u32 K_Nj_RotateX          = PSO3_Nj_RotateX_80387D2C;

static const u32 K_Nj_RotateY          = PSO3_Nj_RotateY_80387898;

static const u32 K_Nj_RotateZ          = PSO3_Nj_RotateZ_80387920;

static const u32 K_Nj_Scale            = PSO3_Nj_Scale_803871E0;

static const u32 K_Vec3_ToAngles       = PSO3_Vec3_ToAngles_8009F874;

static const u32 K_Screen_DrawBorderQuads = PSO3_Screen_DrawBorderQuads;

static const u32 K_Render_CullOff      = PSO3_Render_CullOff_8009EBBC;

static const u32 K_Nj_SetTexList       = PSO3_Nj_SetTexList_80388E20;

static const u32 K_Nj_Translate        = PSO3_Nj_Translate_80388288;

static const u32 K_Nj_DrawObjectEnvMap = PSO3_Nj_DrawObjectEnvMap_80393ADC;

static const u32 K_SplitScreen_IsActive = PSO3_SplitScreen_IsActive_800C64F0;

static const u32 K_Nj_SetConstantAttr  = PSO3_Nj_SetConstantAttr_8038D51C;

static const u32 K_Nj_ScaleV           = PSO3_Nj_ScaleV_80388228;

static const u32 K_Fog_Enable          = PSO3_Fog_Enable_800FB95C;

static const u32 K_Nj_SetAlphaBlendDefault = PSO3_Nj_SetAlphaBlendDefault_8009F5B8;

static const u32 K_Vec3_Copy           = PSO3_Vec3_Copy_8000EF4C;

static const u32 K_Nj_DrawStrip        = 0x8038DD8Cu;

static const u32 K_SysFree             = PSO3_SysFree_8002C634;

static const u32 K_Nj_SetMotionCallback_Thunk = PSO3_Nj_SetMotionCallback_Thunk;

static const u32 K_Nj_SetMotionCallbackViaThunk = PSO3_Nj_SetMotionCallbackViaThunk;

static const u32 K_TObjMotion_DrawSkinned = PSO3_TObjMotion_DrawSkinned;

static const u32 K_Global_GetSignedHalf5da0 = PSO3_Global_GetSignedHalf5da0;

static const u32 K_Fog_ApplyGlobalEnable = PSO3_Fog_ApplyGlobalEnable;

static const u32 K_Float_StepClamped2  = PSO3_Float_StepClamped2;

static const u32 K_Nj_CalcPoint_Thunk2 = PSO3_Nj_CalcPoint_Thunk2;

static const u32 K_TEnemyPaired_DrawBody = PSO3_TEnemyPaired_DrawBody;

static const u32 K_TEnemyPaired_DrawGroundMarker = PSO3_TEnemyPaired_DrawGroundMarker;

static const u32 K_TEnemyPartAttached_DrawBody = PSO3_TEnemyPartAttached_DrawBody;

static const u32 K_TEnemyPartAttached_DrawGroundMarker = PSO3_TEnemyPartAttached_DrawGroundMarker;

static const u32 K_Enemy_RaycastFloor  = PSO3_TObjEnemyBase_RaycastFloor;

static const u32 K_Nj_Vec3_Sub         = PSO3_Nj_Vec3_Sub_803879F4;

   /* (dst, src): dst -= src */
static const u32 K_Nj_Vec3_Length      = PSO3_Nj_Vec3_Length_8038725C;

   /* (v) -> f1 */
static const u32 K_atan2f              = PSO3_atan2f_8001594C;

static const u32 K_SlimeOne_ResetScale = PSO3_TObjEneSlimeOne_ResetScale;

   /* (f1) */
static const u32 K_SlimeOne_RestoreRenderFlags = PSO3_TObjEneSlimeOne_RestoreRenderFlags;

static const u32 K_Global_Clear5c64    = PSO3_Global_Clear5c64;

static const u32 K_Nj_SetMotionCallback = PSO3_Nj_SetMotionCallback_80394100;

static const u32 K_Struct34_CopyToGlobal = PSO3_Struct34_CopyToGlobal;

static const u32 K_SlimeTail_DrawBody  = PSO3_TObjEneSlimeTailAttack_DrawBody;

static const u32 K_SlimeTail_DrawStretchedTail = PSO3_TObjEneSlimeTailAttack_DrawStretchedTail;

static const u32 K_SlimeTail_DrawFloorMarkers = PSO3_TObjEneSlimeTailAttack_DrawFloorMarkers;

static const u32 K_Nj_Vec3_Add         = PSO3_Nj_Vec3_Add_80386F6C;

   /* (dst, src): dst += src */
static const u32 K_Nj_SetConstantMaterialAndAttr = PSO3_Nj_SetConstantMaterialAndAttr;

   /* (f1..f4) */
static const u32 K_Nj_RotateAll        = 0x80387230u;

   /* (0, ptr to 3 angles / floats) */
static const u32 K_BinModel_GetEntry   = PSO3_BinModel_GetEntry_8001B6B0;

static const u32 K_BinModel_GetEntryAux0C = PSO3_BinModel_GetEntryAux0C_8001B69C;

static const u32 K_Nj_EnvMapBegin2     = 0x80393D60u;

static const u32 K_Nj_EnvMapEnd2       = 0x80393D68u;

static const u32 K_Render_CullBackOn   = PSO3_Render_CullBackOn_8009EC04;

static const u32 K_Gfx_SetCullFront    = PSO3_Gfx_SetCullFront;

static const u32 K_Global5CF4_ActiveAndModeNot2or4 = PSO3_Global5CF4_ActiveAndModeNot2or4;

static const u32 K_Nj_DrawMotionEnvMap = PSO3_Nj_DrawMotionEnvMap_80393F14;

static const u32 K_Nj_DrawMotionEnvMapB = 0x80393F74u;

static const u32 K_Nj_MotionRotAltInterpOn = PSO3_Nj_MotionRotAltInterpOn_80393FE4;

static const u32 K_Nj_MotionRotAltInterpOff = PSO3_Nj_MotionRotAltInterpOff_80393FF0;

static const u32 K_SlimeOne_DrawModelVariant = PSO3_TObjEneSlimeOne_DrawModelVariant;

static const u32 K_SlimeOne_DrawPartEnvMapped = PSO3_TObjEneSlimeOne_DrawPartEnvMapped;

/* ---- skipped functions ----
 * 0x8002ABD0 PSO3_MemCardError_ShowBlocking (152 ins): a blocking per-frame loop (Pad_Update, ObjList_Draw,
 *            Disc_PollError, Frame_End until a frame count / disc error) - not portable as a one-shot.
 * Items worth a second look when proving: 0x80018288 (TAdDrawLineTask_Ctor: bias doubles assumed to be
 * 2^52+2^31 only through ints in -255..255), 0x80018618 / 0x80018A6C (end-text: per-glyph tables), 0x8003C8B4
 * (lightning bolt: reads f24/f25 left over from the caller when the point count is 0), 0x800334F8, 0x80032C04.
 * The brief's frame replay (generated/ports_frames.inc) is needed for every port that calls port_frame_enter here. */

/* ---- float helpers: the recompiler's own semantics, on register values (doubles) ---- */
static f64 lfs(CPUState* c, u32 a) { return (f64)g_f32(c, a); }

static f64 lfd(CPUState* c, u32 a) {                        /* lfd: a 64-bit double at a */
    union { u64 u; f64 f; } x; x.u = ((u64)g_u32(c, a) << 32) | g_u32(c, a + 4); return x.f;
}

static void stfs(CPUState* c, u32 a, f64 v) { union { f32 f; u32 u; } x; x.f = (f32)v; g_w32(c, a, x.u); }

static void setf(CPUState* c, u32 r, f64 v) { c->fpr[r] = v; c->ps1[r] = v; }

       /* a single result / argument */
static f64 fadds(f64 a, f64 b) { return (f64)(f32)(a + b); }

static f64 fsubs(f64 a, f64 b) { return (f64)(f32)(a - b); }

static f64 fmuls(f64 a, f64 b) { return (f64)(f32)(a * b); }

static f64 fdivs(f64 a, f64 b) { return (f64)(f32)(a / b); }

static f64 fmadds(CPUState* c, f64 a, f64 m, f64 b) {          /* a * m + b, one rounding */
    f64 r = 0;
    if (!ppc_fma(c, a, m, b, true, false, false, &r)) r = (f64)(f32)(a * m + b);
    return r;
}

/* fctiwz f, v then stfd f, at(r1): the 64-bit result goes to `at`; returns its low word */
static u32 ctiwz(CPUState* c, f64 v, u32 at) {
    u64 r = 0;
    if (!ppc_fctiw(c, v, true, &r)) port_branch("drwa: float conversion refused");
    g_w32(c, at, (u32)(r >> 32)); g_w32(c, at + 4, (u32)r);
    return (u32)r;
}

/* One segment record of the Canadin light trail: from the source record (0x14 bytes: weight f at
 * +0, word at +4, base xyz at +8..+0x10) writes two 0x10-byte vertices to `out` (x,y,z,word): base
 * + dir * weight and base + dir * (weight * pool(-0x79b0)); `dir` = the 3 floats at sp+8. */
static u32 drwa_trail_emit(CPUState* ctx, u32 sp, u32 src, u32 out, f64 scale) {
    const f64 w = lfs(ctx, src + TRAILREC_WEIGHT);
    const u32 word = g_u32(ctx, src + TRAILREC_WORD);
    stfs(ctx, out + TRAILVERT_X, fmadds(ctx, lfs(ctx, sp + STK_TRAIL_DIR_X), w, lfs(ctx, src + TRAILREC_BASE_X)));
    stfs(ctx, out + TRAILVERT_Y, fmadds(ctx, lfs(ctx, sp + STK_TRAIL_DIR_Y), w, lfs(ctx, src + TRAILREC_BASE_Y)));
    stfs(ctx, out + TRAILVERT_Z, fmadds(ctx, lfs(ctx, sp + STK_TRAIL_DIR_Z), w, lfs(ctx, src + TRAILREC_BASE_Z)));
    const f64 w2 = fmuls(w, scale);
    g_w32(ctx, out + TRAILVERT_WORD, word);
    stfs(ctx, out + TRAILVERT_SIZE + TRAILVERT_X, fmadds(ctx, lfs(ctx, sp + STK_TRAIL_DIR_X), w2, lfs(ctx, src + TRAILREC_BASE_X)));
    stfs(ctx, out + TRAILVERT_SIZE + TRAILVERT_Y, fmadds(ctx, lfs(ctx, sp + STK_TRAIL_DIR_Y), w2, lfs(ctx, src + TRAILREC_BASE_Y)));
    stfs(ctx, out + TRAILVERT_SIZE + TRAILVERT_Z, fmadds(ctx, lfs(ctx, sp + STK_TRAIL_DIR_Z), w2, lfs(ctx, src + TRAILREC_BASE_Z)));
    g_w32(ctx, out + TRAILVERT_SIZE + TRAILVERT_WORD, word);
    return out + 2 * TRAILVERT_SIZE;
}

/* Calls the method at vtable slot `slot` of the object whose vtable pointer is at obj + vofs, with
 * (obj) as the only integer argument (the float arguments are the caller's f1 / f2 as set). */
static u32 drwa_vcall0(CPUState* ctx, u32 obj, u32 vofs, u32 slot) {
    const u32 fn = g_u32(ctx, g_u32(ctx, obj + vofs) + slot);
    ctx->gpr[12] = fn;
    return guest_call(ctx, fn, obj);
}

/* The body draw shared by the two enemy kinds: PushMatrix, Translate(this+0x38), RotateY(+0x60),
 * texture list +0x24, motion callback (word at `cbOfs`) set / skinned draw / callback cleared,
 * PopMatrix. */
static void drwa_enemy_draw_body(CPUState* ctx, u32 self, u32 cbOfs) {
    guest_call(ctx, K_Nj_PushMatrix);
    guest_call(ctx, K_Nj_Translate, self + ENEMY_POS_X);
    guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, self + ENEMY_YAW));
    guest_call(ctx, K_Nj_SetTexList, g_u32(ctx, self + ENEMY_TEXLIST));
    guest_call(ctx, K_Nj_SetMotionCallback_Thunk, g_u32(ctx, self + cbOfs));
    guest_call(ctx, K_TObjMotion_DrawSkinned, self);
    guest_call(ctx, K_Nj_SetMotionCallbackViaThunk, g_u32(ctx, self + cbOfs));
    guest_call(ctx, K_Nj_PopMatrix);
}

static u32 rd(CPUState* ctx, u32 a) { return mem_read32(ctx, a); }

static void set_both(CPUState* ctx, u32 r, f64 v) { ctx->fpr[r] = v; ctx->ps1[r] = v; }

static void st_f32(CPUState* ctx, u32 a, f32 v) { union { f32 f; u32 u; } x = { v }; mem_write32(ctx, a, x.u); }

/* stmw rN..r31 at `at` - the saves, and the values the callees see set by the caller */
static void stmw(CPUState* ctx, u32 at, u32 lo, u32* s) { for (u32 r = lo; r <= 31; r++) { mem_write32(ctx, at + (r - lo) * 4, ctx->gpr[r]); s[r - lo] = ctx->gpr[r]; } }

static void lmw(CPUState* ctx, u32 lo, const u32* s) { for (u32 r = lo; r <= 31; r++) ctx->gpr[r] = s[r - lo]; }

/* the fsubs / fmuls / fadds of the recompiler: the double result rounded to single */
static f32 fs(f64 a, f64 b) { return (f32)(a - b); }

/* ---- scene light, card draw state, motion shadow, camera / node points,
 * screen border quads ---- */

static void lfs_at(CPUState* ctx, u32 r, u32 a) { set_both(ctx, r, g_f32(ctx, a)); }

/* ---- the equipped item's model draw, the 2D animation timeline ---- */

static f32 fd(f64 a, f64 b) { return (f32)(a / b); }

/* ---- an object's area lighting, the per-frame update + render ---- */

static void light_vec(CPUState* ctx, u32 e) {
    lfs_at(ctx, 1, e); lfs_at(ctx, 2, e + 4); lfs_at(ctx, 3, e + 8);
    guest_call(ctx, PSO3_Nj_SetLightVector, 0);
    lfs_at(ctx, 1, e); lfs_at(ctx, 2, e + 4); lfs_at(ctx, 3, e + 8);
    guest_call(ctx, PSO3_GXInitLightDir, NJ_LIGHTS);
}

static void light_col(CPUState* ctx, u32 e) {
    lfs_at(ctx, 1, e); lfs_at(ctx, 2, e + 4); lfs_at(ctx, 3, e + 8);
    guest_call(ctx, PSO3_Nj_SetLightColor, 0);
}

static void light_amb(CPUState* ctx, u32 e) {
    lfs_at(ctx, 1, e); lfs_at(ctx, 2, e + 4); lfs_at(ctx, 3, e + 8);
    guest_call(ctx, PSO3_Nj_SetLightAmbient);
}

/* ---- the projected-shadow setup ---- */

static f64 lfd_at(CPUState* ctx, u32 a) {
    union { u64 u; f64 d; } m = { ((u64)rd(ctx, a) << 32) | rd(ctx, a + 4) };
    return m.d;
}

/* PSO3_TObjEneMe1Canadin_EffLight_Render(this) (original: 0x8003BD28, 158 ins): the ring-buffer
 * light trail.  The buffer has capacity +0x20, head +0x24, base index +0x1c, source records at
 * +0x2c (0x14 bytes each), output vertex buffer at +0x28.  Nothing is drawn while head ==
 * capacity - 1.  Otherwise the direction vector (copied from 0x8049659C into sp+8) is combined with
 * the records from the newest to the oldest (wrapping through +0x1c when head > capacity - 1),
 * producing two vertices per record, then the default alpha blend is set and the vertex strip is
 * drawn (0x8038DD8C(buffer, 2 * count, 1)).  Host-side effect: draws. */
void port_TObjEneMe1Canadin_EffLight_Render(CPUState* ctx) {
    enum { FRAME = 0x20 };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    const s32 cap = g_s32(ctx, self + TRAIL_CAPACITY);
    const s32 last = cap - 1;
    if (g_s32(ctx, self + TRAIL_HEAD) != last) {
        /* trail direction (3 floats) into the frame */
        guest_call(ctx, K_Vec3_Copy, sp + STK_TRAIL_DIR_X, CANADIN_TRAIL_DIR);
        const s32 head = g_s32(ctx, self + TRAIL_HEAD);
        u32 out = g_u32(ctx, self + TRAIL_VERTS);
        /* k = -1.0: the second vertex of a record is mirrored through the base */
        const f64 k = lfs(ctx, TRAIL_MIRROR_SCALE);
        s32 count;
        s32 i;
        /* ring buffer wrapped: newest..0 first, then the tail end down to the base index */
        if (head > last) {
            const s32 base = g_s32(ctx, self + TRAIL_BASE_INDEX);
            count = cap + (base - head);
            if (cap - 1 >= 0)
                for (i = cap - 1; i >= 0; i--)
                    out = drwa_trail_emit(ctx, sp, g_u32(ctx, self + TRAIL_RECORDS) + (u32)i * TRAILREC_SIZE, out, k);
            for (i = base - 1; i >= g_s32(ctx, self + TRAIL_HEAD); i--)
                out = drwa_trail_emit(ctx, sp, g_u32(ctx, self + TRAIL_RECORDS) + (u32)i * TRAILREC_SIZE, out, k);
        } else {
            count = cap - head;
            for (i = cap - 1; i >= g_s32(ctx, self + TRAIL_HEAD); i--)
                out = drwa_trail_emit(ctx, sp, g_u32(ctx, self + TRAIL_RECORDS) + (u32)i * TRAILREC_SIZE, out, k);
        }
        /* draw the strip: 2 vertices per record */
        guest_call(ctx, K_Nj_SetAlphaBlendDefault);
        guest_call(ctx, K_Nj_DrawStrip, g_u32(ctx, self + TRAIL_VERTS), (u32)count << 1, 1);
    }
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TEnemyPaired_DrawGroundMarker(this) (original: 0x800407FC, 77 ins): draws the shadow / floor
 * marker under a paired enemy unless the floor height (+0x384) is above the body height (+0x3c) +
 * pool(-0x7888).  Matrix: translate to (0.5 * +0x38 + pool * +0x3a0 ..., +0x384 + pool(-0x787c), ...)
 * (TranslateM), rotate Z / Y / X from the floor normal at +0x248 and the Y angle at +0x60, then
 * scale by a factor from the height difference clamped to [pool -0x78e0, -0x7878]: scale vector
 * (pool(-0x78e4) * k, pool(-0x7868) * k, pool(-0x786c)) with k = pool(-0x7870) * (pool(-0x786c) -
 * clamped / pool(-0x7878)) + pool(-0x7874); then draws the border quads.  Host-side effect: draws. */
void port_TEnemyPaired_DrawGroundMarker(CPUState* ctx) {
    enum { FRAME = 0x30 };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    {
        /* skip the marker when the floor is more than 19.8 above the body */
        const f64 top = fadds(lfs(ctx, PAIRED_MARKER_MAX_RISE), lfs(ctx, self + ENEMY_POS_Y));
        if (lfs(ctx, self + PAIRED_FLOOR_Y) > top) goto done;
    }
    guest_call(ctx, K_Nj_PushMatrix);
    {
        /* matrix at the marker position (floor height + 0.2) */
        const f64 c = lfs(ctx, F32_0_75_7880);
        const f64 f1a = fmuls(c, lfs(ctx, self + PAIRED_ANCHOR_X));
        const f64 f0a = fmuls(c, lfs(ctx, self + PAIRED_ANCHOR_Z));
        const f64 f6 = lfs(ctx, F32_0_25_7884);
        const f64 f3 = lfs(ctx, self + ENEMY_POS_X);
        const f64 f2 = lfs(ctx, self + ENEMY_POS_Z);
        const f64 f5 = lfs(ctx, PAIRED_MARKER_LIFT);
        const f64 f4 = lfs(ctx, self + PAIRED_FLOOR_Y);
        setf(ctx, 1, fmadds(ctx, f6, f3, f1a));
        setf(ctx, 3, fmadds(ctx, f6, f2, f0a));
        setf(ctx, 2, fadds(f5, f4));
        guest_call(ctx, K_Nj_TranslateM, 0);
    }
    /* tilt the marker to the floor normal */
    guest_call(ctx, K_Vec3_ToAngles, self + ENEMY_FLOOR_NORMAL, sp + STK_ANGLE_X, sp + STK_ANGLE_Z);
    guest_call(ctx, K_Nj_RotateZ, 0, g_u32(ctx, sp + STK_ANGLE_Z));
    guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, self + ENEMY_YAW));
    guest_call(ctx, K_Nj_RotateX, 0, g_u32(ctx, sp + STK_ANGLE_X) + ANGLE_90_DEG);
    {
        /* the marker shrinks with the height above the floor (clamped 0..40) */
        f64 d = fsubs(lfs(ctx, self + ENEMY_POS_Y), lfs(ctx, self + PAIRED_FLOOR_Y));
        const f64 hi = lfs(ctx, PAIRED_MARKER_FADE_HEIGHT);
        if (d > hi) d = hi;
        else {
            const f64 lo = lfs(ctx, PAIRED_MARKER_FADE_MIN);
            if (d < lo) d = lo;
        }
        const f64 q = fdivs(d, lfs(ctx, PAIRED_MARKER_FADE_HEIGHT));
        const f64 f4 = lfs(ctx, F32_1_786C);
        const f64 f5 = lfs(ctx, F32_0_65_7870), f2 = lfs(ctx, F32_0_1_7874);
        const f64 f1 = lfs(ctx, F32_5_78E4), f0 = lfs(ctx, F32_2_7868);
        stfs(ctx, sp + STK_SCALE_Z, f4);
        const f64 f3 = fsubs(f4, q);
        const f64 k = fmadds(ctx, f5, f3, f2);
        stfs(ctx, sp + STK_SCALE_X, fmuls(f1, k));
        stfs(ctx, sp + STK_SCALE_Y, fmuls(f0, k));
    }
    /* scale, then the flat border-quad marker */
    guest_call(ctx, K_Nj_ScaleV, sp + STK_SCALE_X);
    guest_call(ctx, K_Screen_DrawBorderQuads, 0);
    guest_call(ctx, K_Nj_PopMatrix);
done:
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TEnemyPaired_DrawBody(this) (original: 0x80040930, 25 ins): draws the skinned body with the
 * motion callback at +0x39c.  Host-side effect: draws. */
void port_TEnemyPaired_DrawBody(CPUState* ctx) {
    drwa_enemy_draw_body(ctx, ctx->gpr[3], PAIRED_MOTION_CB);
}

/* PSO3_TEnemyPartAttached_DrawBody(this) (original: 0x80043600, 25 ins): as above with the motion
 * callback at +0x3dc.  Host-side effect: draws. */
void port_TEnemyPartAttached_DrawBody(CPUState* ctx) {
    drwa_enemy_draw_body(ctx, ctx->gpr[3], PART_MOTION_CB);
}

/* PSO3_TEnemyPaired_Render(this) (original: 0x80040994, 74 ins): asks the object (virtual slot +0x28
 * with pool floats -0x7890 / -0x78f0) whether to draw; when yes and +0x3dc is set: fog global
 * enable, saves the render flags (SMALL_DATA(-0x58a8)), picks the effect sub-object at this + 0x400 +
 * 0x1c * (split-screen half index), steps it (StepClamped2), and if CalcPoint_Thunk2(sub,
 * this+0x2fc) is non-zero runs its pre method (+0x20), draws the body unless ProcessFlag(this),
 * runs its post method (+0x24); otherwise sets render-flag bit 0x01000000 and draws the body.
 * Restores flags, fog on, and draws the ground marker when +0x3e0 is non-zero.
 * Host-side effect: draws. */
void port_TEnemyPaired_Render(CPUState* ctx) {
    enum { FRAME = 0x20 };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    (void)sp;
    setf(ctx, 1, lfs(ctx, F32_500_7890));
    setf(ctx, 2, lfs(ctx, F32_20_78F0));
    /* visibility test (vtable slot 0x28; f1 = 500.0, f2 = 20.0) */
    if (drwa_vcall0(ctx, self, 0x18, 0x28) != 0) {
        u32 half = 0;
        if (guest_call(ctx, K_SplitScreen_IsActive) != 0) half = guest_call(ctx, K_Global_GetSignedHalf5da0);
        if (g_u32(ctx, self + PAIRED_DRAW_ENABLE) != 0) {
            /* fog on, remember the render flags */
            guest_call(ctx, K_Fog_ApplyGlobalEnable);
            g_w32(ctx, G_GAME_SAVED_RENDER_MODE, g_u32(ctx, G_NJ_RENDER_MODE));
            /* per-view effect sub-object (0x1c bytes each) */
            const u32 sub = self + (half * SUBEFFECT_SIZE + PAIRED_VIEW_EFFECTS);
            guest_call(ctx, K_Float_StepClamped2, sub);
            if (guest_call(ctx, K_Nj_CalcPoint_Thunk2, sub, self + OBJ_POS) != 0) {
                drwa_vcall0(ctx, sub, 0x14, 0x20);
                if (guest_call(ctx, K_Object_ProcessFlag, self) == 0)
                    guest_call(ctx, K_TEnemyPaired_DrawBody, self);
                drwa_vcall0(ctx, sub, 0x14, 0x24);
            } else {
                g_w32(ctx, G_NJ_RENDER_MODE, g_u32(ctx, G_NJ_RENDER_MODE) | RF_BIT_01000000);
                guest_call(ctx, K_TEnemyPaired_DrawBody, self);
            }
            /* restore the render flags, fog on, marker */
            g_w32(ctx, G_NJ_RENDER_MODE, g_u32(ctx, G_GAME_SAVED_RENDER_MODE));
            guest_call(ctx, K_Fog_Enable);
            if (g_u32(ctx, self + PAIRED_MARKER_ENABLE) != 0) guest_call(ctx, K_TEnemyPaired_DrawGroundMarker, self);
        }
    }
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TEnemyPartAttached_DrawGroundMarker(this) (original: 0x8004352C, 53 ins): copies the vector
 * at +0x3e0 to +0x3a4, raycasts to the floor (this, +0x3a4, sp+0x10); when it hits: raises +0x3a8
 * by pool(-0x77f8), translates there, rotates Z / Y(+0x60) / X(+0x4000) from the hit normal, scales
 * (pool -0x77f4, -0x77f4, -0x7854) and (unless the state at +0x378 is 7 or 8) draws the border
 * quads.  Host-side effect: draws. */
void port_TEnemyPartAttached_DrawGroundMarker(CPUState* ctx) {
    enum { FRAME = 0x30 };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    guest_call(ctx, K_Vec3_Copy, self + PART_MARKER_POS, self + PART_MARKER_SRC);
    /* floor hit: draw the marker flat on the floor */
    if (guest_call(ctx, K_Enemy_RaycastFloor, self, self + PART_MARKER_POS, sp + STK_HIT_NORMAL) != 0) {
        guest_call(ctx, K_Nj_PushMatrix);
        stfs(ctx, self + PART_MARKER_POS_Y, fadds(lfs(ctx, self + PART_MARKER_POS_Y), lfs(ctx, F32_0_2_77F8)));
        guest_call(ctx, K_Nj_Translate, self + PART_MARKER_POS);
        guest_call(ctx, K_Vec3_ToAngles, sp + STK_HIT_NORMAL, sp + STK_ANGLE_X, sp + STK_ANGLE_Z);
        guest_call(ctx, K_Nj_RotateZ, 0, g_u32(ctx, sp + STK_ANGLE_Z));
        guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, self + ENEMY_YAW));
        guest_call(ctx, K_Nj_RotateX, 0, g_u32(ctx, sp + STK_ANGLE_X) + ANGLE_90_DEG);
        {
            const f64 f1 = lfs(ctx, F32_2_77F4);
            setf(ctx, 1, f1);
            setf(ctx, 3, lfs(ctx, F32_1_7854));
            setf(ctx, 2, f1);
            guest_call(ctx, K_Nj_Scale, 0);
        }
        /* no marker while the state is 7 or 8 */
        const u32 st = g_u32(ctx, self + PART_STATE);
        if (st != 7 && st != 8) guest_call(ctx, K_Screen_DrawBorderQuads, 0);
        guest_call(ctx, K_Nj_PopMatrix);
    }
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TEnemyPartAttached_Render(this) (original: 0x80043664, 76 ins): asks the object (virtual
 * slot +0x28, pool floats -0x7824 / -0x77f0) and the parent link (+0x384): when either is zero
 * clears the marker position (+0x3a4..+0x3ac = pool -0x7860).  Otherwise as TEnemyPaired_Render
 * (effect sub-object at this + 0x3ec + 0x1c * half, render-flag bits 0x01000001 set) and always
 * draws the ground marker.  Host-side effect: draws. */
void port_TEnemyPartAttached_Render(CPUState* ctx) {
    enum { FRAME = 0x20 };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    (void)sp;
    setf(ctx, 1, lfs(ctx, F32_500_7824));
    setf(ctx, 2, lfs(ctx, F32_20_77F0));
    const u32 vis = drwa_vcall0(ctx, self, 0x18, 0x28);
    /* invisible or detached: park the marker position at 0 */
    if (vis == 0 || g_u32(ctx, self + PART_PARENT_LINK) == 0) {
        const f64 z = lfs(ctx, F32_0_7860);
        stfs(ctx, self + PART_MARKER_POS_Z, z);
        stfs(ctx, self + PART_MARKER_POS_Y, z);
        stfs(ctx, self + PART_MARKER_POS, z);
    } else {
        u32 half = 0;
        if (guest_call(ctx, K_SplitScreen_IsActive) != 0) half = guest_call(ctx, K_Global_GetSignedHalf5da0);
        /* fog on, render flags 0x01000001 for the draw */
        guest_call(ctx, K_Fog_ApplyGlobalEnable);
        const u32 flags = g_u32(ctx, G_NJ_RENDER_MODE);
        g_w32(ctx, G_GAME_SAVED_RENDER_MODE, flags);
        g_w32(ctx, G_NJ_RENDER_MODE, flags | RF_BIT_01000000 | 1u);
        /* per-view effect sub-object (0x1c bytes each) */
        const u32 sub = self + (half * SUBEFFECT_SIZE + PART_VIEW_EFFECTS);
        guest_call(ctx, K_Float_StepClamped2, sub);
        if (guest_call(ctx, K_Nj_CalcPoint_Thunk2, sub, self + OBJ_POS) != 0) {
            drwa_vcall0(ctx, sub, 0x14, 0x20);
            if (guest_call(ctx, K_Object_ProcessFlag, self) == 0)
                guest_call(ctx, K_TEnemyPartAttached_DrawBody, self);
            drwa_vcall0(ctx, sub, 0x14, 0x24);
        } else {
            guest_call(ctx, K_TEnemyPartAttached_DrawBody, self);
        }
        g_w32(ctx, G_NJ_RENDER_MODE, g_u32(ctx, G_GAME_SAVED_RENDER_MODE));
        guest_call(ctx, K_Fog_Enable);
        guest_call(ctx, K_TEnemyPartAttached_DrawGroundMarker, self);
    }
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TObjEneSlimeTailAttack_DrawFloorMarkers(this) (original: 0x80044A84, 65 ins): for each of the
 * 4 points (3 floats at this + 0x39c + 12 i): copies it to sp+0x1c, raises y by pool(-0x77c4),
 * raycasts to the floor (this, point, sp+0x10 = normal) and on a hit draws the floor ring: matrix,
 * TranslateM(x, pool(-0x77c0) + y, z), Z / X rotation from the normal (+0x4000), uniform scale pool
 * (-0x77bc) and the border quads.  Host-side effect: draws. */
void port_TObjEneSlimeTailAttack_DrawFloorMarkers(CPUState* ctx) {
    enum { FRAME = 0x50 };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    const f64 lift = lfs(ctx, FLOOR_PROBE_LIFT);
    /* one marker per floor point */
    for (u32 i = 0; i < 4; i++) {
        const u32 src = self + TAIL_FLOOR_POINTS + i * 12u;
        g_w32(ctx, sp + STK_POINT_X, g_u32(ctx, src + 0));
        g_w32(ctx, sp + STK_POINT_Y, g_u32(ctx, src + 4));
        stfs(ctx, sp + STK_POINT_Y, fadds(lfs(ctx, sp + STK_POINT_Y), lift));
        g_w32(ctx, sp + STK_POINT_Z, g_u32(ctx, src + 8));
        /* on a floor hit draw the ring there */
        if (guest_call(ctx, K_Enemy_RaycastFloor, self, sp + STK_POINT_X, sp + STK_HIT_NORMAL) != 0) {
            guest_call(ctx, K_Nj_PushMatrix);
            const f64 y = fadds(lfs(ctx, MARKER_LIFT), lfs(ctx, sp + STK_POINT_Y));
            setf(ctx, 2, y);
            setf(ctx, 1, lfs(ctx, sp + STK_POINT_X));
            setf(ctx, 3, lfs(ctx, sp + STK_POINT_Z));
            guest_call(ctx, K_Nj_TranslateM, 0);
            guest_call(ctx, K_Vec3_ToAngles, sp + STK_HIT_NORMAL, sp + STK_ANGLE_X, sp + STK_ANGLE_Z);
            guest_call(ctx, K_Nj_RotateZ, 0, g_u32(ctx, sp + STK_ANGLE_Z));
            guest_call(ctx, K_Nj_RotateX, 0, g_u32(ctx, sp + STK_ANGLE_X) + ANGLE_90_DEG);
            const f64 s = lfs(ctx, F32_0_75_77BC);
            setf(ctx, 1, s);
            setf(ctx, 2, s);
            setf(ctx, 3, s);
            guest_call(ctx, K_Nj_Scale, 0);
            guest_call(ctx, K_Screen_DrawBorderQuads, 0);
            guest_call(ctx, K_Nj_PopMatrix);
        }
    }
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TObjEneSlimeTailAttack_DrawStretchedTail(this, from, to, stretch) (original: 0x80044B88, 89
 * ins): draws the slime tail stretched between two points.  d = to - from (sp+0x14), len = |d|;
 * matrix at from + d * (pool(-0x77b8) * (pool(-0x77b4) + stretch)) with y offset pool(-0x77b0)
 * (fmadds on the y component), Y rotation = atan2f(dx, dz) * pool double 0x803E8BF0 (fctiwz),
 * scale (pool(-0x77b4), pool(-0x77b8), (pool(-0x77b4) - stretch) * len / pool(-0x77c4)); texture
 * list +0x24; ResetScale(pool(-0x77a8) * stretch + pool(-0x77ac)); the model's scale field +0xc0 is
 * set to pool(-0x77a4) for the skinned draw and restored; RestoreRenderFlags; PopMatrix.
 * Host-side effect: draws. */
void port_TObjEneSlimeTailAttack_DrawStretchedTail(CPUState* ctx) {
    enum { FRAME = 0x50 };
    const u32 self = ctx->gpr[3], from = ctx->gpr[4], to = ctx->gpr[5];
    const f64 stretch = ctx->fpr[1];                            /* f30 */
    const u32 sp = port_frame_enter(ctx, FRAME);
    /* delta = to - from, len = |delta| */
    guest_call(ctx, K_Vec3_Copy, sp + STK_TAIL_DELTA_X, to);
    guest_call(ctx, K_Nj_Vec3_Sub, sp + STK_TAIL_DELTA_X, from);
    guest_call(ctx, K_Nj_Vec3_Length, sp + STK_TAIL_DELTA_X);
    const f64 len = ctx->fpr[1];                                /* f31 */
    guest_call(ctx, K_Nj_PushMatrix);
    {
        /* centre = from + delta * (0.5 * (1.0 + stretch)), y -0.5 */
        const f64 f0 = fadds(lfs(ctx, F32_1_77B4), stretch);
        const f64 f5 = fmuls(lfs(ctx, F32_0_5_77B8), f0);
        g_w32(ctx, sp + STK_TAIL_CENTRE_X, g_u32(ctx, from + 0));
        f64 f1 = lfs(ctx, sp + STK_TAIL_DELTA_Y);
        g_w32(ctx, sp + STK_TAIL_CENTRE_Y, g_u32(ctx, from + 4));
        f64 g0 = lfs(ctx, F32_N0_5_77B0);
        g_w32(ctx, sp + STK_TAIL_CENTRE_Z, g_u32(ctx, from + 8));
        g0 = fmadds(ctx, f5, f1, g0);
        f1 = lfs(ctx, sp + STK_TAIL_CENTRE_Y);
        const f64 f4 = lfs(ctx, sp + STK_TAIL_DELTA_X), f3 = lfs(ctx, sp + STK_TAIL_CENTRE_X);
        const f64 f2 = fadds(f1, g0);
        f1 = lfs(ctx, sp + STK_TAIL_DELTA_Z);
        g0 = lfs(ctx, sp + STK_TAIL_CENTRE_Z);
        const f64 h3 = fmadds(ctx, f5, f4, f3);
        stfs(ctx, sp + STK_TAIL_CENTRE_Y, f2);
        const f64 h0 = fmadds(ctx, f5, f1, g0);
        stfs(ctx, sp + STK_TAIL_CENTRE_X, h3);
        stfs(ctx, sp + STK_TAIL_CENTRE_Z, h0);
    }
    guest_call(ctx, K_Nj_Translate, sp + STK_TAIL_CENTRE_X);
    setf(ctx, 1, lfs(ctx, sp + STK_TAIL_DELTA_X));
    setf(ctx, 2, lfs(ctx, sp + STK_TAIL_DELTA_Z));
    /* yaw from atan2f(dx, dz), radians -> angle units */
    guest_call(ctx, K_atan2f);
    {
        const f64 scaled = lfd(ctx, RAD_TO_ANGLE_F64) * ctx->fpr[1];
        const u32 ang = ctiwz(ctx, scaled, sp + STK_TAIL_FCTIWZ);
        guest_call(ctx, K_Nj_RotateY, 0, ang);
    }
    {
        /* scale (1, 0.5, (1 - stretch) * len / 10) */
        const f64 f1 = lfs(ctx, F32_1_77B4);
        const f64 f0 = lfs(ctx, FLOOR_PROBE_LIFT);
        f64 f3 = fsubs(f1, stretch);
        const f64 f2 = lfs(ctx, F32_0_5_77B8);
        f3 = fmuls(f3, len);
        f3 = fdivs(f3, f0);
        setf(ctx, 1, f1);
        setf(ctx, 2, f2);
        setf(ctx, 3, f3);
        guest_call(ctx, K_Nj_Scale, 0);
    }
    guest_call(ctx, K_Nj_SetTexList, g_u32(ctx, self + ENEMY_TEXLIST));
    {
        const f64 a = lfs(ctx, F32_0_1_77A8), b = lfs(ctx, F32_0_05_77AC);
        setf(ctx, 1, fmadds(ctx, a, stretch, b));
        guest_call(ctx, K_SlimeOne_ResetScale);
    }
    /* draw with the object scale field temporarily set to 7.0 */
    const u32 oldScale = g_u32(ctx, self + TAIL_PROGRESS);
    stfs(ctx, self + TAIL_PROGRESS, lfs(ctx, TAIL_STRETCH_FRAMES));
    guest_call(ctx, K_TObjMotion_DrawSkinned, self);
    g_w32(ctx, self + TAIL_PROGRESS, oldScale);
    guest_call(ctx, K_SlimeOne_RestoreRenderFlags);
    guest_call(ctx, K_Nj_PopMatrix);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TObjEneSlimeTailAttack_DrawBody(this) (original: 0x80044CEC, 55 ins): matrix at +0x38 with
 * Y rotation +0x60 and the texture list +0x24; then the skinned draw with the motion callback
 * 0x800449F8 (cleared afterwards), with the pose copied to the global (Struct34_CopyToGlobal(+0x390))
 * and +0x390 copied into +0x2fc.  When +0x378 is 0 the scale (ResetScale(f at +0x38c)),
 * 0x80387230(0, +0x380) and the render-flag restore are done as well.  Host-side effect: draws. */
void port_TObjEneSlimeTailAttack_DrawBody(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_Nj_PushMatrix);
    guest_call(ctx, K_Nj_Translate, self + ENEMY_POS_X);
    guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, self + ENEMY_YAW));
    guest_call(ctx, K_Nj_SetTexList, g_u32(ctx, self + ENEMY_TEXLIST));
    /* active: draw with the pose copied out; inactive: scale + rotate first */
    if (g_u32(ctx, self + TAIL_ACTIVE) != 0) {
        guest_call(ctx, K_Global_Clear5c64);
        guest_call(ctx, K_Nj_SetMotionCallback, PSO3_Camera_WorldToView_Thunk4);
        guest_call(ctx, K_TObjMotion_DrawSkinned, self);
        guest_call(ctx, K_Nj_SetMotionCallback, 0);
        guest_call(ctx, K_Struct34_CopyToGlobal, self + TAIL_POSE);
        guest_call(ctx, K_Vec3_Copy, self + OBJ_POS, self + TAIL_POSE);
    } else {
        setf(ctx, 1, lfs(ctx, self + TAIL_SCALE));
        guest_call(ctx, K_SlimeOne_ResetScale);
        guest_call(ctx, 0x80387230u, 0, self + TAIL_FLOOR_Y);
        guest_call(ctx, K_Global_Clear5c64);
        guest_call(ctx, K_Nj_SetMotionCallback, PSO3_Camera_WorldToView_Thunk4);
        guest_call(ctx, K_TObjMotion_DrawSkinned, self);
        guest_call(ctx, K_Nj_SetMotionCallback, 0);
        guest_call(ctx, K_Struct34_CopyToGlobal, self + TAIL_POSE);
        guest_call(ctx, K_Vec3_Copy, self + OBJ_POS, self + TAIL_POSE);
        guest_call(ctx, K_SlimeOne_RestoreRenderFlags);
    }
    guest_call(ctx, K_Nj_PopMatrix);
}

/* PSO3_TObjEneSlimeTailAttack_Render(this) (original: 0x80044DC8, 49 ins): DrawBody; when the attack
 * is active (+0x378 != 0) draws the stretched tail: for progress p = +0xc0 below pool(-0x77a4) from
 * +0x374 -> this at stretch p / pool(-0x77a4); or, for p within [pool(-0x77a0), pool(-0x779c)),
 * from this -> +0x374 at (p - pool(-0x77a0)) / pool(-0x77a4).  Then, when p is within
 * [pool(-0x7798), pool(-0x7794)), draws the floor markers.  Host-side effect: draws. */
void port_TObjEneSlimeTailAttack_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_SlimeTail_DrawBody, self);
    /* attack active: stretch the tail out (p < 7) or back in (41 <= p < 48) */
    if (g_u32(ctx, self + TAIL_ACTIVE) != 0) {
        const f64 p = lfs(ctx, self + TAIL_PROGRESS);
        const f64 c = lfs(ctx, TAIL_STRETCH_FRAMES);
        if (p < c) {
            setf(ctx, 1, fdivs(p, c));
            guest_call(ctx, K_SlimeTail_DrawStretchedTail, self, g_u32(ctx, self + TAIL_TARGET) + ENEMY_POS_X, self + ENEMY_POS_X);
        } else {
            const f64 lo = lfs(ctx, F32_41_77A0);
            if (p >= lo && p < lfs(ctx, F32_48_779C)) {
                setf(ctx, 1, fdivs(fsubs(p, lo), c));
                guest_call(ctx, K_SlimeTail_DrawStretchedTail, self, self + ENEMY_POS_X, g_u32(ctx, self + TAIL_TARGET) + ENEMY_POS_X);
            }
        }
    }
    {
        const f64 p = lfs(ctx, self + TAIL_PROGRESS);
        if (p >= lfs(ctx, F32_12_7798) && p < lfs(ctx, F32_35_7794))
            guest_call(ctx, K_SlimeTail_DrawFloorMarkers, self);
    }
}

/* PSO3_TObjEneSlimeWaterBomb_Render(this) (original: 0x80045610, 56 ins): the water-bomb ground
 * marker: matrix at (+0x38, pool(-0x77c0) + +0x380, +0x40), Z / X rotation from the normal at
 * +0x248 (+0x4000), scale vector (k, k, pool(-0x77b4)) where k = pool(-0x7764) * (pool(-0x77b4) -
 * clamp(+0x3c - +0x380, pool -0x777c .. -0x7768) / pool(-0x7768)) + pool(-0x77c0); draws the border
 * quads.  Host-side effect: draws. */
void port_TObjEneSlimeWaterBomb_Render(CPUState* ctx) {
    enum { FRAME = 0x30 };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    guest_call(ctx, K_Nj_PushMatrix);
    {
        const f64 y = fadds(lfs(ctx, MARKER_LIFT), lfs(ctx, self + BOMB_FLOOR_Y));
        setf(ctx, 2, y);
        setf(ctx, 1, lfs(ctx, self + ENEMY_POS_X));
        setf(ctx, 3, lfs(ctx, self + ENEMY_POS_Z));
        guest_call(ctx, K_Nj_TranslateM, 0);
    }
    /* tilt to the floor normal */
    guest_call(ctx, K_Vec3_ToAngles, self + ENEMY_FLOOR_NORMAL, sp + STK_ANGLE_X, sp + STK_ANGLE_Z);
    guest_call(ctx, K_Nj_RotateZ, 0, g_u32(ctx, sp + STK_ANGLE_Z));
    guest_call(ctx, K_Nj_RotateX, 0, g_u32(ctx, sp + STK_ANGLE_X) + ANGLE_90_DEG);
    {
        /* marker size from the height above the floor (clamped 0..40) */
        f64 d = fsubs(lfs(ctx, self + ENEMY_POS_Y), lfs(ctx, self + BOMB_FLOOR_Y));
        const f64 hi = lfs(ctx, BOMB_FADE_HEIGHT);
        if (d > hi) d = hi;
        else {
            const f64 lo = lfs(ctx, ZERO_777C);
            if (d < lo) d = lo;
        }
        const f64 q = fdivs(d, lfs(ctx, BOMB_FADE_HEIGHT));
        const f64 f2 = lfs(ctx, F32_1_77B4);
        const f64 f3 = lfs(ctx, F32_0_65_7764), f0 = lfs(ctx, MARKER_LIFT);
        stfs(ctx, sp + STK_SCALE_Z, f2);
        const f64 k = fmadds(ctx, f3, fsubs(f2, q), f0);
        stfs(ctx, sp + STK_SCALE_Y, k);
        stfs(ctx, sp + STK_SCALE_X, k);
    }
    /* scale, then the border-quad marker */
    guest_call(ctx, K_Nj_ScaleV, sp + STK_SCALE_X);
    guest_call(ctx, K_Screen_DrawBorderQuads, 0);
    guest_call(ctx, K_Nj_PopMatrix);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TObjEneSlimeOne_DrawPartEnvMapped(this) (original: 0x80045A34, 106 ins): draws the slime's
 * detached part as an environment-mapped model between two points.  d = (this+0x38) - (this+0x374)
 * scaled by pool(-0x77b8) (sp+8), the centre = +0x374 + d with y + pool(-0x7748) (sp+0x20), the
 * Y angle = atan2f(dx, dz) * pool double 0x803E8BF0 (fctiwz), the scale vector (sp+0x14: pool
 * -0x7744, y limit, pool -0x7740) with y = min(y, |d| * pool(-0x7744) / pool(-0x773c)).  Drawn only
 * when both pool(-0x77b8) * (+0x3a0) and the scale y are not below pool(-0x77ac): material
 * (SetConstantMaterialAndAttr), matrix, RotateY, scale, model entry from the table at 0x80437E2C
 * indexed by +0x3f4, DrawObjectEnvMap, PopMatrix, RestoreRenderFlags.  Host-side effect: draws. */
void port_TObjEneSlimeOne_DrawPartEnvMapped(CPUState* ctx) {
    enum { FRAME = 0x50 };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    const f64 f31 = fmuls(lfs(ctx, F32_0_5_77B8), lfs(ctx, self + SLIME_FADE));
    g_w32(ctx, sp + STK_DELTA_X, g_u32(ctx, self + ENEMY_POS_X));
    g_w32(ctx, sp + STK_DELTA_Y, g_u32(ctx, self + ENEMY_POS_Y));
    g_w32(ctx, sp + STK_DELTA_Z, g_u32(ctx, self + ENEMY_POS_Z));
    guest_call(ctx, K_Nj_Vec3_Sub, sp + STK_DELTA_X, self + SLIME_PART_ORIGIN);
    {
        const f64 k = lfs(ctx, F32_0_5_77B8);
        const f64 a = fmuls(lfs(ctx, sp + STK_DELTA_X), k), b = fmuls(lfs(ctx, sp + STK_DELTA_Y), k), c = fmuls(lfs(ctx, sp + STK_DELTA_Z), k);
        stfs(ctx, sp + STK_DELTA_X, a);
        stfs(ctx, sp + STK_DELTA_Y, b);
        stfs(ctx, sp + STK_DELTA_Z, c);
    }
    guest_call(ctx, K_Vec3_Copy, sp + STK_CENTRE_X, self + SLIME_PART_ORIGIN);
    guest_call(ctx, K_Nj_Vec3_Add, sp + STK_CENTRE_X, sp + STK_DELTA_X);
    {
        const f64 y = fadds(lfs(ctx, sp + STK_CENTRE_Y), lfs(ctx, PART_CENTRE_Y_OFFSET));
        const f64 x = lfs(ctx, sp + STK_DELTA_X), z = lfs(ctx, sp + STK_DELTA_Z);
        stfs(ctx, sp + STK_CENTRE_Y, y);
        setf(ctx, 1, x);
        setf(ctx, 2, z);
    }
    /* yaw from the delta */
    guest_call(ctx, K_atan2f);
    stfs(ctx, sp + STK_PART_SCALE_Y, lfs(ctx, F32_0_214286_7740));
    stfs(ctx, sp + STK_PART_SCALE_X, lfs(ctx, F32_1_25_7744));
    const u32 angle = ctiwz(ctx, lfd(ctx, RAD_TO_ANGLE_F64) * ctx->fpr[1], sp + STK_PART_FCTIWZ);
    /* limit the first scale float by |delta| */
    guest_call(ctx, K_Nj_Vec3_Length, sp + STK_DELTA_X);
    {
        f64 lim = fmuls(lfs(ctx, F32_1_25_7744), ctx->fpr[1]);
        lim = fdivs(lim, lfs(ctx, F32_11_773C));
        const f64 cur = lfs(ctx, sp + STK_PART_SCALE_X);
        stfs(ctx, sp + STK_PART_SCALE_Z, lim);
        if (cur > lim) stfs(ctx, sp + STK_PART_SCALE_X, lim);
    }
    /* draw only when neither size is below 0.05 */
    const f64 c = lfs(ctx, F32_0_05_77AC);
    if (!(f31 < c) && !(lfs(ctx, sp + STK_PART_SCALE_X) < c)) {
        setf(ctx, 1, f31);
        setf(ctx, 2, lfs(ctx, F32_N1_7738));
        setf(ctx, 3, lfs(ctx, ZERO_777C));
        setf(ctx, 4, lfs(ctx, F32_1_77B4));
        guest_call(ctx, K_Nj_SetConstantMaterialAndAttr);
        guest_call(ctx, K_Nj_PushMatrix);
        guest_call(ctx, K_Nj_Translate, sp + STK_CENTRE_X);
        guest_call(ctx, K_Nj_RotateY, 0, angle);
        guest_call(ctx, K_Nj_RotateAll, 0, sp + STK_PART_SCALE_X);
        const u32 model = g_u32(ctx, SLIME_PART_MODEL_TABLE + g_u32(ctx, self + SLIME_MODEL_INDEX) * 4u);
        const u32 aux = guest_call(ctx, K_BinModel_GetEntryAux0C, g_u32(ctx, self + SLIME_HEAP), model);
        guest_call(ctx, K_Nj_SetTexList, aux);
        const u32 ent = guest_call(ctx, K_BinModel_GetEntry, g_u32(ctx, self + SLIME_HEAP), model);
        guest_call(ctx, K_Nj_DrawObjectEnvMap, ent);
        guest_call(ctx, K_Nj_PopMatrix);
        guest_call(ctx, K_SlimeOne_RestoreRenderFlags);
    }
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TObjEneSlimeOne_Render(this) (original: 0x800478EC, 67 ins): when Global5CF4_ActiveAndModeNot2or4
 * is 0, the fade (+0x3a0) is above pool(-0x777c) and the object's virtual slot +0x28 (pool floats
 * -0x7708 / -0x774c) says draw: ProcessFlag(this) selects the shaded variant; below pool(-0x77b4)
 * the scale is reset first; fog global enable, matrix at (+0x38, +0x3c + +0x3a4, +0x40), Y rotation
 * +0x60, 0x80387230(0, +0x3a8), DrawModelVariant(+0x388, processFlag), PopMatrix, fog on,
 * RestoreRenderFlags below pool(-0x77b4), then the env-mapped part.  Host-side effect: draws. */
void port_TObjEneSlimeOne_Render(CPUState* ctx) {
    enum { FRAME = 0x20 };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    if (guest_call(ctx, K_Global5CF4_ActiveAndModeNot2or4) == 0 &&
        !(lfs(ctx, self + SLIME_FADE) <= lfs(ctx, ZERO_777C))) {
        setf(ctx, 1, lfs(ctx, F32_500_7708));
        setf(ctx, 2, lfs(ctx, F32_20_774C));
        if (drwa_vcall0(ctx, self, 0x18, 0x28) != 0) {
            /* shaded variant flag */
            const u32 pf = guest_call(ctx, K_Object_ProcessFlag, self);
            const f64 fade = lfs(ctx, self + SLIME_FADE);
            setf(ctx, 1, fade);
            if (fade < lfs(ctx, F32_1_77B4)) guest_call(ctx, K_SlimeOne_ResetScale);
            guest_call(ctx, K_Fog_ApplyGlobalEnable);
            /* matrix: position + Y offset, yaw, rotation */
            guest_call(ctx, K_Nj_PushMatrix);
            g_w32(ctx, sp + STK_POS_Y, g_u32(ctx, self + ENEMY_POS_Y));
            g_w32(ctx, sp + STK_POS_X, g_u32(ctx, self + ENEMY_POS_X));
            const f64 y = fadds(lfs(ctx, sp + STK_POS_Y), lfs(ctx, self + SLIME_Y_OFFSET));
            g_w32(ctx, sp + STK_POS_Z, g_u32(ctx, self + ENEMY_POS_Z));
            stfs(ctx, sp + STK_POS_Y, y);
            guest_call(ctx, K_Nj_Translate, sp + STK_POS_X);
            guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, self + ENEMY_YAW));
            guest_call(ctx, K_Nj_RotateAll, 0, self + SLIME_ROT);
            guest_call(ctx, K_SlimeOne_DrawModelVariant, g_u32(ctx, self + SLIME_RENDER_DATA), pf);
            guest_call(ctx, K_Nj_PopMatrix);
            guest_call(ctx, K_Fog_Enable);
            if (lfs(ctx, self + SLIME_FADE) < lfs(ctx, F32_1_77B4)) guest_call(ctx, K_SlimeOne_RestoreRenderFlags);
            guest_call(ctx, K_SlimeOne_DrawPartEnvMapped, self);
        }
    }
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TObjEneSlimeOne_DrawModelVariant(rd, shaded) (original: 0x80048B7C, 140 ins): draws the
 * slime render data `rd` (state at +4, -1 = nothing): state < 7: texture list of the model entry
 * (table 0x80438410[Get3f4(rd[0])]) from Global_Get5c68(), skinned draw of rd[0]; states 7 / 8:
 * texture list rd[3], motion env-map draw (0x80393F74 with rd[2], rd[4], rd[5], f1 = rd[0xc]);
 * states >= 9: texture list rd[3], MotionRotAltInterpOn, DrawMotionEnvMap(rd[2], rd[4]) and
 * (texture list rd[7]) DrawMotionEnvMap(rd[6], rd[8]), MotionRotAltInterpOff.  `shaded` != 0 uses
 * env-map mode 1 with render-flag bit 0x400000 set during the draw; 0 uses mode 2 with the
 * back-face then front-face passes.  Host-side effect: draws. */
void port_TObjEneSlimeOne_DrawModelVariant(CPUState* ctx) {
    const u32 rd = ctx->gpr[3], shaded = ctx->gpr[4];
    const s32 state = g_s32(ctx, rd + SLIMERD_STATE);
    if (state == -1) return;
    const u32 FLAGS = G_NJ_RENDER_MODE;
    /* state < 7: skinned model */
    if (state < 7) {
        const u32 idx = guest_call(ctx, PSO3_Object_Get3f4, g_u32(ctx, rd + SLIMERD_MODEL));
        const u32 heap = guest_call(ctx, PSO3_Global_Get5c68);
        const u32 aux = guest_call(ctx, K_BinModel_GetEntryAux0C, heap, g_u32(ctx, SLIME_VARIANT_MODEL_TABLE + idx * 4u));
        guest_call(ctx, K_Nj_SetTexList, aux);
        if (shaded != 0) {
            g_w32(ctx, FLAGS, g_u32(ctx, FLAGS) | RF_ENV_SHADED);
            guest_call(ctx, K_Nj_EnvMapBegin2, 1);
            guest_call(ctx, K_TObjMotion_DrawSkinned, g_u32(ctx, rd + SLIMERD_MODEL));
            guest_call(ctx, K_Nj_EnvMapEnd2);
            g_w32(ctx, FLAGS, g_u32(ctx, FLAGS) & ~RF_ENV_SHADED);
        } else {
            guest_call(ctx, K_Render_CullBackOn);
            guest_call(ctx, K_Nj_EnvMapBegin2, 2);
            guest_call(ctx, K_TObjMotion_DrawSkinned, g_u32(ctx, rd + SLIMERD_MODEL));
            guest_call(ctx, K_Gfx_SetCullFront);
            guest_call(ctx, K_TObjMotion_DrawSkinned, g_u32(ctx, rd + SLIMERD_MODEL));
            guest_call(ctx, K_Render_CullOff);
            guest_call(ctx, K_Nj_EnvMapEnd2);
        }
        return;
    }
    /* states 7 and 8: single motion env-map draw */
    if (state < 9) {
        guest_call(ctx, K_Nj_SetTexList, g_u32(ctx, rd + SLIMERD_TEXLIST));
#define DRAW_B() do { setf(ctx, 1, lfs(ctx, rd + SLIMERD_FRAME)); \
        guest_call(ctx, K_Nj_DrawMotionEnvMapB, g_u32(ctx, rd + SLIMERD_MOTION_A), g_u32(ctx, rd + SLIMERD_MOTION_A2), g_u32(ctx, rd + SLIMERD_MOTION_A3)); } while (0)
        if (shaded != 0) {
            g_w32(ctx, FLAGS, g_u32(ctx, FLAGS) | RF_ENV_SHADED);
            guest_call(ctx, K_Nj_EnvMapBegin2, 1);
            DRAW_B();
            guest_call(ctx, K_Nj_EnvMapEnd2);
            g_w32(ctx, FLAGS, g_u32(ctx, FLAGS) & ~RF_ENV_SHADED);
        } else {
            guest_call(ctx, K_Nj_EnvMapBegin2, 2);
            guest_call(ctx, K_Render_CullBackOn);
            DRAW_B();
            guest_call(ctx, K_Gfx_SetCullFront);
            DRAW_B();
            guest_call(ctx, K_Render_CullOff);
            guest_call(ctx, K_Nj_EnvMapEnd2);
        }
#undef DRAW_B
        return;
    }
    guest_call(ctx, K_Nj_SetTexList, g_u32(ctx, rd + SLIMERD_TEXLIST));
    guest_call(ctx, K_Nj_MotionRotAltInterpOn);
#define DRAW_A(a, b) do { setf(ctx, 1, lfs(ctx, rd + SLIMERD_FRAME)); \
        guest_call(ctx, K_Nj_DrawMotionEnvMap, g_u32(ctx, rd + (a)), g_u32(ctx, rd + (b))); } while (0)
    if (shaded != 0) {
        g_w32(ctx, FLAGS, g_u32(ctx, FLAGS) | RF_ENV_SHADED);
        guest_call(ctx, K_Nj_EnvMapBegin2, 1);
        DRAW_A(SLIMERD_MOTION_A, SLIMERD_MOTION_A2);
        guest_call(ctx, K_Nj_SetTexList, g_u32(ctx, rd + SLIMERD_TEXLIST_B));
        DRAW_A(SLIMERD_MOTION_B, SLIMERD_MOTION_B2);
        guest_call(ctx, K_Nj_EnvMapEnd2);
        g_w32(ctx, FLAGS, g_u32(ctx, FLAGS) & ~RF_ENV_SHADED);
    } else {
        guest_call(ctx, K_Nj_EnvMapBegin2, 2);
        guest_call(ctx, K_Render_CullBackOn);
        DRAW_A(SLIMERD_MOTION_A, SLIMERD_MOTION_A2);
        guest_call(ctx, K_Gfx_SetCullFront);
        DRAW_A(SLIMERD_MOTION_A, SLIMERD_MOTION_A2);
        guest_call(ctx, K_Nj_SetTexList, g_u32(ctx, rd + SLIMERD_TEXLIST_B));
        guest_call(ctx, K_Render_CullBackOn);
        DRAW_A(SLIMERD_MOTION_B, SLIMERD_MOTION_B2);
        guest_call(ctx, K_Gfx_SetCullFront);
        DRAW_A(SLIMERD_MOTION_B, SLIMERD_MOTION_B2);
        guest_call(ctx, K_Render_CullOff);
        guest_call(ctx, K_Nj_EnvMapEnd2);
    }
#undef DRAW_A
    guest_call(ctx, K_Nj_MotionRotAltInterpOff);
}

/* PSO3_TObjEneSlimeOne_FreeRenderData(this, flags) (original: 0x800490C8, 15 ins): SysFree(this) when
 * non-null and (s16)flags > 0.  Returns this. */
void port_TObjEneSlimeOne_FreeRenderData(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    if (self != 0 && (s16)flags > 0) guest_call(ctx, K_SysFree, self);
    ctx->gpr[3] = self;
}

/* PSO3_TObjEnemy_Render2(this) (original: 0x80049958, 34 ins): when flag 0x800 of +0x30 is clear:
 * sets enemy flag 0x400, render-flag bits 0xC10, SetConstantAttr(-1, 0x800), the white material, runs
 * the object's virtual draw (vtable +0x18 slot 0x10), clears enemy flag 0x400 and clears the render
 * bits 0xC11.  Host-side effect: draws. */
void port_TObjEnemy_Render2(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (guest_call(ctx, K_TestFlagsAt30, self, 0x800) != 0) return;
    guest_call(ctx, PSO3_TObjEnemy_SetFlag400_800499F0, self);
    g_w32(ctx, G_NJ_RENDER_MODE, g_u32(ctx, G_NJ_RENDER_MODE) | RF_BITS_ENEMY_RENDER2);
    guest_call(ctx, K_Nj_SetConstantAttr, 0xFFFFFFFFu, 0x800);
    guest_call(ctx, PSO3_Nj_SetWhiteMaterial_8009EC28);
    drwa_vcall0(ctx, self, 0x18, 0x10);
    guest_call(ctx, PSO3_TObjEnemy_ClearFlag400_800499E0, self);
    g_w32(ctx, G_NJ_RENDER_MODE, g_u32(ctx, G_NJ_RENDER_MODE) & ~RF_BITS_ENEMY_RENDER2_CLEAR);
}

/* PSO3_TObjEnemy_GetDisplayName(this) (original: 0x80049A00, 9 ins): calls TObjEnemy_ReturnZero
 * with the word at +0x370 and returns its result (always 0). */
void port_TObjEnemy_GetDisplayName(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    ctx->gpr[3] = guest_call(ctx, PSO3_TObjEnemy_ReturnZero, g_u32(ctx, self + ENEMY_DISPLAY_NAME_ID));
}

/* PSO3_TObjEnemyBase_ApplyObjectLighting(obj) (original: 0x8008EDA0): Ninja light 0 for an object.
 * The scene's light parameters are copied into the frame (LightParams_Copy from GAME_LIGHT_PARAMS;
 * in a battle stage the colours are unpacked into the frame's ambient (+0x34) and colour (+0x24)
 * with TObjEnemyBase_UnpackLightColors; BattleTable_GetEntry8(params, obj)). Then the first area
 * light (GAME_AREA_LIGHTS, 0x2C bytes each, GAME_AREA_LIGHT_COUNT of them; +0 direction, +0x10
 * colour, +0x20 ambient level, +0x24 flags, +0x28 area) of the object's area (TObjFieldBase_GetU16_1C):
 * flags 1+2 = its own ambient (one level for r, g, b), direction and colour, loaded; flag 1 alone = the
 * scene ambient, loaded; else its direction and colour - loaded only in scene 15 (elsewhere the
 * original never calls Nj_LoadLight here). Failing that, the first of the second table
 * (GAME_AREA_LIGHTS_B / _B_COUNT) for the area: its direction, the scene ambient, its colour,
 * loaded. Failing both: the scene's ambient, direction and colour, loaded. */
void port_TObjEnemyBase_ApplyObjectLighting(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x90);
    u32 s[6];
    stmw(ctx, f + 0x78, 26, s);
    const u32 base = GAME_LIGHT_PARAMS;
    ctx->gpr[31] = base; ctx->gpr[26] = obj;
    guest_call(ctx, PSO3_LightParams_Copy, f + STK_LIGHT_COPY, base);
    if (guest_call(ctx, PSO3_Scene_IsInBattleStage) != 0) {
        guest_call(ctx, PSO3_TObjEnemyBase_UnpackLightColors, f + STK_LIGHT_SRC, f + STK_LIGHT_COL_A, f + STK_LIGHT_COL_B);
        guest_call(ctx, PSO3_TParticleCtrl_CopyRgba, f + 0x5C, f + STK_LIGHT_COL_B);
        guest_call(ctx, PSO3_TParticleCtrl_CopyRgba, f + 0x4C, f + STK_LIGHT_COL_A);
    }
    guest_call(ctx, PSO3_BattleTable_GetEntry8, f + STK_LIGHT_COPY, obj);
    const s32 na = (s32)mem_read32(ctx, GAME_AREA_LIGHT_COUNT);
    for (s32 i = 0; i < na; i++) {
        ctx->gpr[27] = (u32)i; ctx->gpr[30] = (u32)i * ALIGHT_SIZE;
        const u32 area = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C, obj) & 0xFFFF;
        const u32 e = GAME_AREA_LIGHTS + (u32)i * ALIGHT_SIZE;
        ctx->gpr[29] = e;
        if (mem_read32(ctx, e + ALIGHT_AREA) != area) continue;
        const u32 fl = mem_read32(ctx, e + ALIGHT_FLAGS);
        ctx->gpr[27] = e + 4; ctx->gpr[28] = e + 8;
        if ((fl & 1) && (fl & 2)) {
            const f64 lv = (f64)g_f32(ctx, e + ALIGHT_AMBIENT);
            set_both(ctx, 1, lv); ctx->fpr[2] = lv; ctx->fpr[3] = lv;   /* fmr: ps0 only */
            guest_call(ctx, PSO3_Nj_SetLightAmbient);
            light_vec(ctx, e + ALIGHT_DIR);
            light_col(ctx, e + ALIGHT_COLOR);
            guest_call(ctx, PSO3_Nj_LoadLight, 0);
        } else if (fl & 1) {
            light_amb(ctx, f + STK_LIGHT_COPY + LIGHT_AMBIENT_VEC);
            guest_call(ctx, PSO3_Nj_LoadLight, 0);
        } else {
            const bool load = (s32)guest_call(ctx, PSO3_Scene_GetCurrentSub) == 0xF;
            light_vec(ctx, e + ALIGHT_DIR);
            light_col(ctx, e + ALIGHT_COLOR);
            if (load) guest_call(ctx, PSO3_Nj_LoadLight, 0);
        }
        goto out;
    }
    {
        const s32 nb = (s32)mem_read32(ctx, GAME_AREA_LIGHTS_B_COUNT);
        for (s32 i = 0; i < nb; i++) {
            ctx->gpr[28] = (u32)i; ctx->gpr[30] = (u32)i * ALIGHT_SIZE;
            const u32 area = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C, obj) & 0xFFFF;
            const u32 e = GAME_AREA_LIGHTS_B + (u32)i * ALIGHT_SIZE;
            ctx->gpr[27] = e;
            if (mem_read32(ctx, e + ALIGHT_AREA) != area) continue;
            ctx->gpr[29] = e + 4; ctx->gpr[28] = e + 8;
            light_vec(ctx, e + ALIGHT_DIR);
            light_amb(ctx, f + STK_LIGHT_COPY + LIGHT_AMBIENT_VEC);
            light_col(ctx, e + ALIGHT_COLOR);
            guest_call(ctx, PSO3_Nj_LoadLight, 0);
            goto out;
        }
    }
    light_amb(ctx, f + STK_LIGHT_COPY + LIGHT_AMBIENT_VEC);
    light_vec(ctx, f + STK_LIGHT_COPY + LIGHT_DIR);
    light_col(ctx, f + STK_LIGHT_COPY + LIGHT_COLOR);
    guest_call(ctx, PSO3_Nj_LoadLight, 0);
out:
    lmw(ctx, 26, s);
    port_frame_leave(ctx, 0x90);
}

/* PSO3_TObjEnemyBase_UnpackLightColors(u16 src[6], f32 a[4], f32 b[4]) (original: 0x8009001C): two
 * colours, each {r2-0x6E7C, then three channels u16 / r2-0x6E78} (unsigned int-to-float through the
 * 0x4330 magic GAME_MAGIC_U32). A leaf with a 0x40 frame (no LR save) holding the six conversions. */
void port_TObjEnemyBase_UnpackLightColors(CPUState* ctx) {
    const u32 src = ctx->gpr[3], a = ctx->gpr[4], b = ctx->gpr[5];
    const u32 f = ctx->gpr[1] - 0x40;
    mem_write32(ctx, f, ctx->gpr[1]);
    const f32 c3 = g_f32(ctx, GUEST_R2 - 0x6E7C);
    const f64 c1 = g_f32(ctx, GUEST_R2 - 0x6E78), magic = lfd_at(ctx, GAME_MAGIC_U32);
    for (u32 i = 0; i < 6; i++) {
        const u32 dst = (i < 3 ? a : b) + 4 + 4 * (i % 3);
        if (i % 3 == 0) st_f32(ctx, i < 3 ? a : b, c3);
        mem_write32(ctx, f + 8 + 8 * i, 0x43300000u);
        mem_write32(ctx, f + 0xC + 8 * i, mem_read16(ctx, src + 2 * i));
        st_f32(ctx, dst, fd(fs(lfd_at(ctx, f + 8 + 8 * i), magic), c1));
    }
    ctx->gpr[0] = 0x43300000u;
}
