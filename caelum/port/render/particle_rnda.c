/* particle_rnda.c - render: 37 port(s), split out of hand_rnda.c; the original headers are in
 * caelum/port/_split_done/. See port.h for the rules of a port. */

#include "port.h"

#include "layout.h"

/* ---- small data (r13) and a few fixed objects ---- */
static const u32 K_NjStackBase   = G_NJ_ENVMAP_MATRIX;

        /* the matrix handed to Nj_PushMatrixFrom */
static const u32 K_ParticleDefTable2 = G_GAME_QUAD_BATCHES;

    /* texture-object table, 4 bytes per texture id */
static const u32 K_ParticleEditArea  = G_PARTICLE_EDIT_AREA;

    /* the particle editor's request block */
static const u32 K_ParticleTexIds    = G_PARTICLE_TEX_IDS;

static const u32 K_Nj_PopMatrix      = PSO3_Nj_PopMatrix_80388200;

static const u32 K_Heap_Alloc        = PSO3_Heap_Alloc_80134514;

static const u32 K_Heap_Free         = PSO3_Heap_Free;

static const u32 K_TObjRootBase_Ctor = PSO3_TObjRootBase_Ctor;

static const u32 K_TObjRootBase_Dtor = PSO3_TObjRootBase_Dtor;

static const u32 K_TObject_Ctor      = PSO3_TObject_Ctor_80134A60;

static const u32 K_TObject_Dtor      = PSO3_TObject_Dtor;

static const u32 K_LensFlare_Ctor    = PSO3_TEF_LensFlare_Ctor;

static const u32 K_SysAlloc          = PSO3_SysAlloc_8002C654;

static const u32 K_QuadSprite_Init   = PSO3_QuadSprite_Init;

static const u32 K_TEF_CreateDynamicTexture = PSO3_TEF_CreateDynamicTexture;

static const u32 K_PvrWave_GetInstance = PSO3_TEF_PvrWave_GetInstance;

static const u32 K_Texture_ReleaseAndFree = PSO3_Texture_ReleaseAndFree;

static const u32 K_Nj_SetTexList     = PSO3_Nj_SetTexList_80388E20;

static const u32 K_Nj_SetSpriteTexAndColor = PSO3_Nj_SetSpriteTexAndColor_8038D904;

static const u32 K_Nj_Begin2D        = PSO3_Nj_Begin2D_8038D610;

static const u32 K_Nj_End2D          = PSO3_Nj_End2D_8038D650;

static const u32 K_Nj_DrawSpriteQuad = PSO3_Nj_DrawSpriteQuad_8038D670;

static const u32 K_Nj_SetColorARGB   = PSO3_Nj_SetColorARGB_8038D954;

static const u32 K_Nj_Vec3_LengthSq  = PSO3_Nj_Vec3_LengthSq_80387384;

static const u32 K_Nj_Vec3_Normalize = PSO3_Nj_Vec3_Normalize;

    /* (r3) -> word at r13-0x3198 */
static const u32 K_Nj_ReleaseTexture = PSO3_Nj_ReleaseTexture_803887F4;

static const u32 K_ParticlePool_Alloc = PSO3_ParticlePool_Alloc;

static const u32 K_ParticleElem0_Ctor = PSO3_ParticleElem0_Ctor;

static const u32 K_ParticleElem_SpawnRegistered = PSO3_ParticleElem_SpawnRegistered;

static const u32 K_ParticleElem1_Ctor = PSO3_ParticleElem1_Ctor;

static const u32 K_ParticleElem_SpawnRegisteredAlt = PSO3_ParticleElem_SpawnRegisteredAlt;

static const u32 K_ParticleElem2_Ctor = PSO3_ParticleElem2_Ctor;

static const u32 K_ParticleElem_SpawnRegisteredAlt2 = PSO3_ParticleElem_SpawnRegisteredAlt2;

static const u32 K_ParticleElem_BaseCtor = PSO3_ParticleElem_BaseCtor_80033D88;

static const u32 K_ParticleElem_SpawnRegisteredAltThunk = PSO3_ParticleElem_SpawnRegisteredAltThunk;

static const u32 K_TParticleCtrl_Ctor  = PSO3_TParticleCtrl_Ctor;

static const u32 K_TParticleCtrlPos_Ctor = PSO3_TParticleCtrlPos_Ctor;

static const u32 K_TParticleCtrl_Ctor2 = PSO3_TParticleCtrl_Ctor2;

static const u32 K_TParticleCtrl_Ctor3 = PSO3_TParticleCtrl_Ctor3;

static const u32 K_rand              = SDK_rand;

static const u32 K_Nj_SinCosA        = PSO3_Nj_SinCosA_8002C304;

static const u32 K_Thunk_801960f0    = PSO3_Thunk_801960f0_801B3D80;

static const u32 K_ParticleTexId_Lookup = PSO3_ParticleTexId_Lookup;

static const u32 K_Object_InitFields1c = PSO3_Object_InitFields1c;

static const u32 K_TParticleEditor_CopyNamedParams = PSO3_TParticleEditor_CopyNamedParams;

static const u32 K_OperatorDelete    = PSO3_OperatorDelete_800A546C;

static const u32 K_OperatorNew       = PSO3_OperatorNew_800A5494;

static const u32 K_TBinModel_Release = PSO3_TBinModel_Release;

static const u32 K_SysFreeIfNotNull  = PSO3_SysFreeIfNotNull_8002C674;

static const u32 K_File_Read         = PSO3_File_Read_8004D528;

static const u32 K_memset            = SDK_memset;

static const u32 K_strcpy            = SDK_strcpy;

static const u32 K_sprintf           = SDK_sprintf;

static const u32 K_Scene_IsInBattleStage = PSO3_Scene_IsInBattleStage_8022CDD4;

static const u32 K_Scene_GetCurrentSub = PSO3_Scene_GetCurrentSub_8011BAB0;

static const u32 K_TBinModel_LoadByName = PSO3_TBinModel_LoadByName_8001C990;

static const u32 K_LoadPvmFileTls    = PSO3_LoadPvmFileTls;

static const u32 K_csnVecterUnderAndCopy2 = PSO3_csnVecterUnderAndCopy2;

static const u32 K_ParticleCtrl_NewById = PSO3_ParticleCtrl_NewById;

static const u32 K_Vec3_Copy         = PSO3_Vec3_Copy_8000EF4C;

       /* (obj, tree): obj+0 = node count, obj+4 = array of 0x1C-byte records */
static const u32 K_Nj_PushMatrixFrom = PSO3_Nj_PushMatrixFrom_80387E78;

static const u32 K_Nj_SetAlphaBlendDefault = PSO3_Nj_SetAlphaBlendDefault_8009F5B8;

static const u32 K_LensFlare_ReturnFalse = PSO3_TEF_LensFlare_ReturnFalse;

static const u32 K_Fog_Disable       = PSO3_Fog_Disable_800FB938;

static const u32 K_Fog_Enable        = PSO3_Fog_Enable_800FB95C;

static const u32 K_Obj_CalcScreenDistance = PSO3_Obj_CalcScreenDistance;

static const u32 K_Nj_RotateY        = PSO3_Nj_RotateY_80387898;

static const u32 K_Nj_RotateX        = PSO3_Nj_RotateX_80387D2C;

static const u32 K_Nj_CalcVector     = PSO3_Nj_CalcVector_80387438;

static const u32 K_Nj_Vec3_Dot       = PSO3_Nj_Vec3_Dot_80387044;

static const u32 K_Gfx_ResetZState   = PSO3_Gfx_ResetZState_8009EFB0;

static const u32 K_Nj_ProjectToScreen = PSO3_Nj_ProjectToScreen_803873A0;

static const u32 K_NjStateSave_Ctor  = PSO3_NjStateSave_Ctor_8022199C;

static const u32 K_NjStateSave_Dtor  = PSO3_NjStateSave_Dtor_80221934;

static const u32 K_Nj_SetConstantMaterial = PSO3_Nj_SetConstantMaterial_8038D528;

static const u32 K_Gx_ApplyAlphaZState = PSO3_Gx_ApplyAlphaZState_8009F09C;

/* ---- names for the numbers below (values are exactly the literals they replace) ---- */

/* small-data (r13) offsets */
#define SD_PDEFS_BASE    (-0x5CB8)  /* u32 -> the base particle definition table */
#define SD_PDEFS_AREA    (-0x5CB4)  /* u32 -> the stage's area definition table */
#define SD_AREA_MODEL    (-0x5CB0)  /* u32 -> the area TBinModel */
#define SD_AREA_TEX      (-0x5CAC)  /* u32 -> the area PVM (texture list) */
#define SD_PDEFS_COUNT   (-0x7F2C)  /* s32 number of base definitions */
#define SD_PDEFS_FILE    (-0x7F34)  /* u32 -> name of the base definition file */
#define SD_LF_TEXLIST    (-0x5CEC)  /* u32 texture list the lens flare draws with */
#define SD_LF_TEX        (-0x5CF0)  /* u32 sprite texture of the core / halo quads */
#define SD_LF_DIM_GLOW   (-0x7F84)  /* s32 screen dimension scale of the core / halo quads */
#define SD_LF_DIM_GHOST  (-0x7F80)  /* s32 screen dimension scale of the ghost quads */
#define SD_LF_HALO_SIZE  (-0x5CE8)  /* f32 persistent halo size */
#define SD_LF_HALO_INIT  (-0x5CE4)  /* u8 halo size set flag */

/* guest addresses / sizes */
#define LF_FORWARD_VEC      G_LF_FORWARD_VEC  /* the camera-local forward vector (0, 0, -1) */
#define LF_CONST_MATERIAL   G_LF_CONST_MATERIAL  /* constant material the ghosts draw with */
#define LF_GHOST_TABLE      G_LF_GHOST_TABLE  /* the four ghost entries (0x18 bytes each) */
#define PELEM_VTABLE_BASE   G_PELEM_VTABLE_BASE  /* vtable of the plain particle element */
#define PELEM_VTABLE_MODE2  G_EXPIRE_C_VTABLE  /* vtable of mode-2 elements */
#define PDEFS_AREA_MODEL_NAME G_PDEFS_AREA_MODEL_NAME /* name handed to TBinModel_LoadByName for the area model */
#define PDEFS_NAME_DEFAULT  G_PDEFS_NAME_DEFAULT  /* "particleentrya" */
#define PDEFS_NAME_BATTLE   G_PDEFS_NAME_BATTLE  /* "particleentryacard.dat" */
#define PDEFS_FMT_SMALL     G_PDEFS_FMT_SMALL  /* "particleentrya0%d.dat" (sub scene 0-9) */
#define PDEFS_FMT_BIG       G_PDEFS_FMT_BIG  /* "particleentrya%d.dat" (sub scene 10+) */
#define PDEFS_AREA_PVM      G_PDEFS_AREA_PVM  /* "tecregular.gvm" */
#define PELEM_ZERO_VEC      G_PELEM_ZERO_VEC  /* three 0.0 words: the default vector of the alt spawner */
#define PDEF_SIZE           0x98         /* bytes per particle definition */
#define PCTRL_SIZE          0x88         /* bytes per particle control object */
#define PARTICLE_TEX_ID_COUNT 0x36       /* entries in the particle texture id table */

/* float constant pool offsets (pl(ctx, X) reads f32 at r2 - X) */
#define LF_ZERO             0x7BD8  /* f32 0.0 */
#define LF_VISIBILITY_SCALE 0x7BD4  /* f32 200.0: scale of the visibility test distance */
#define LF_CORE_DOT_MIN     0x7BD0  /* f32 0.99: core glow shows above this dot */
#define LF_CORE_GAIN        0x7BCC  /* f32 50.0: core strength = 50 * (dot - 0.98) */
#define LF_CORE_DOT_BASE    0x7BC8  /* f32 0.98 */
#define LF_BYTE_MAX         0x7BC4  /* f32 255.0: alpha range */
#define LF_CORE_ALPHA_GAIN  0x7BC0  /* f32 0.9 */
#define LF_THREE            0x7BBC  /* f32 3.0 */
#define LF_TWO              0x7BB8  /* f32 2.0: half-size to size */
#define LF_ONE              0x7BB4  /* f32 1.0 */
#define LF_HALF             0x7BB0  /* f32 0.5: the depth the quads are drawn at */
#define LF_HALO_DOT_MIN     0x7BAC  /* f32 0.6: halo and ghosts show above this dot */
#define LF_SCREEN_CX        0x7BA8  /* f32 320.0: screen centre x */
#define LF_SCREEN_CY        0x7BA4  /* f32 240.0: screen centre y */
#define LF_HALO_ALPHA_GAIN  0x7BA0  /* f32 128.0 */
#define LF_HALO_SIZE        0x7B9C  /* f32 0.65: initial halo size */
#define PE_ZERO             0x7A94  /* f32 0.0 (base ctor) */
#define PE_ONE              0x7A8C  /* f32 1.0 (base ctor) */
#define PE0_ZERO            0x7A38  /* f32 0.0 */
#define PE0_RAND_SCALE      0x7A2C  /* f32 1/32768: scales rand() to [0, 1) */
#define PE0_HALF            0x7A30  /* f32 0.5: centres the random spread */
#define PE0_ONE             0x7A34  /* f32 1.0 */
#define PE0_DEG_FULL        0x7A10  /* f32 360.0 */
#define PE0_ANGLE_PER_DEG   0x7A24  /* f32 182.0444: Ninja angle units per degree (65536 / 360) */
#define PE1_RAND_SCALE      0x79E8  /* f32 1/32768 */
#define PE1_HALF            0x79E4  /* f32 0.5 */
#define PE1_TWO             0x79EC  /* f32 2.0 */
#define PE1_DEG_FULL        0x79E0  /* f32 360.0 */
#define PE1_ANGLE_PER_DEG   0x7A04  /* f32 182.0444 */
#define PE1_ZERO            0x7A00  /* f32 0.0 */
#define PE1_ONE             0x7A08  /* f32 1.0 */
#define PE2_RAND_SCALE      0x79C8  /* f32 1/32768 */
#define PE2_HALF            0x79C4  /* f32 0.5 */
#define PE2_ONE             0x79D8  /* f32 1.0 */
#define PE2_ZERO            0x79D4  /* f32 0.0 */

enum {
    /* lens flare object */
    LENS_POINT = 0x38,        /* vec3: the flare's world point */
    LENS_POINT_Y = 0x3C, LENS_POINT_Z = 0x40,
    LENS_FADE = 0x68,         /* f32: when >= 0 the visibility test runs */
    LENS_GHOSTS = 0x90,       /* -> the ghost table */
    LENS_STRENGTH = 0x94,     /* f32 multiplier of every alpha */
    LENS_VTABLE = 0x18,       /* u32: the effect's vtable */
    /* TEF_PvrWave object (a dynamic-texture effect) */
    PVRW_VTABLE = 0x18, PVRW_SPRITE = 0x1C, PVRW_INDEX = 0x20, PVRW_QUAD = 0x24,
    PVRW_SAVED_0 = 0x2C, PVRW_SAVED_1 = 0x30, PVRW_SAVED_2 = 0x34,   /* the instance table entry it replaced */
    /* more particle object fields (same names as render/particle.c) */
    PART_LIFE = 0x58, PART_QUAD = 0x6C, PART_COLOUR = 0x90, PART_ANIM_FRAME = 0x94,
    PART_SCALE_X = 0xA4, PART_SCALE_Y = 0xA8,
    PART_MODEL = 0xB0, PART_TEXLIST = 0xB4, PART_MOTION = 0xB8, PART_MOTION_FRAME = 0xBC,
    PDEF_FADE_IN_END = 0x58, PDEF_FADE_OUT_START = 0x5C, PDEF_STREAK_W = 0x60, PDEF_STREAK_H = 0x64,
    /* the game camera object */
    GCAM_POS = 0x178, GCAM_POS_Y = 0x17C, GCAM_POS_Z = 0x180,
    GCAM_PITCH = 0x190, GCAM_YAW = 0x194,
    /* a ghost table entry */
    GHOST_ALONG = 4, GHOST_SIZE = 8, GHOST_FALLOFF = 0xC, GHOST_ALPHA = 0x10,
    /* lens flare render frame */
    STK_SCREEN_X = 0x14, STK_SCREEN_Y = 0x18,
    STK_CENTRE = 0x1C, STK_CENTRE_Y = 0x20, STK_CENTRE_Z = 0x24,
    STK_FWD_SRC = 0x28, STK_FWD = 0x34, STK_TO_POINT = 0x40,
    STK_COLOR = 0xF0,
    /* particle element object */
    PART_KIND = 0x1C, PART_ELEM = 0x20, PART_FLAGS = 0x24, PART_FOLLOW_ID = 0x26,
    PART_SIZE_X = 0x28, PART_SIZE_Y = 0x2C,
    PELEM_ORIGIN_X = 0x30, PELEM_ORIGIN_Y = 0x34, PELEM_ORIGIN_Z = 0x38,
    PELEM_VEL_X = 0x3C, PELEM_VEL_Y = 0x40, PELEM_VEL_Z = 0x44,
    PART_LIFE_STEP = 0x5C,
    PELEM_VTABLE = 0x18,      /* u32: the element's vtable */
    PART_ROT_X = 0x98, PART_ROT_Y = 0x9C, PART_ROT_Z = 0xA0,   /* vec3 the constructors set (zero, or the caller's vec) */
    PELEM_ALT_X = 0xD4, PELEM_ALT_Z = 0xD8, PELEM_ALT_W = 0xDC,  /* extra position-like words of the registered elements */
    PART_POS_X = 0x70, PART_POS_Y = 0x74, PART_POS_Z = 0x78,
    PART_SPIN = 0x96,
    PELEM_FLAG_THUNK_1F = 0x2000,   /* flags bit: the 0x1F thunk runs after construction */
    /* particle definition record (0x98 bytes) */
    PDEF_TEX_ID = 0x14,
    PDEF_JITTER_X = 0x18, PDEF_JITTER_Y = 0x1C, PDEF_JITTER_Z = 0x20,
    PDEF_SIZE_BASE = 0x24, PDEF_SIZE_SPREAD = 0x28,
    PDEF_SPEED_A_BASE = 0x30, PDEF_SPEED_B_BASE = 0x34, PDEF_SPEED_A_SPREAD = 0x38, PDEF_SPEED_B_SPREAD = 0x3C,
    PDEF_LIFE_BASE = 0x48, PDEF_LIFE_SPREAD = 0x4C,
    PARTELEM_FLAGS = 0x88,
    PDEF_FLAG_TEX_RATE = 1,         /* the rate divides by the texture object's word +0xC */
    PDEF_FLAG_FIXED_Y = 2,          /* the y position is not randomised */
    /* the particle editor object and its request block */
    PEDIT_INDEX = 0x70, PEDIT_PARAM74 = 0x74, PEDIT_TEX_SLOT = 0x78, PEDIT_DEF = 0x80, PEDIT_OBJ68 = 0x68,
    EDITREQ_CMD = 0, EDITREQ_INDEX = 4, EDITREQ_PARAMS = 8, EDITREQ_PARAM18 = 0x18, EDITREQ_TEX_ID = 0x1C,
};

/* ---- float helpers: the recompiler's own semantics, on register values (doubles) ---- */
static f64 pl(CPUState* c, u32 off) { return (f64)g_f32(c, GUEST_R2 - off); }

       /* lfs fD, -off(r2) */
static f64 lfs(CPUState* c, u32 a) { return (f64)g_f32(c, a); }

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

static f64 fmsubs(CPUState* c, f64 a, f64 m, f64 b) {          /* a * m - b */
    f64 r = 0;
    if (!ppc_fma(c, a, m, b, true, true, false, &r)) r = (f64)(f32)(a * m - b);
    return r;
}

static f64 fnmsubs(CPUState* c, f64 a, f64 m, f64 b) {         /* -(a * m - b) */
    f64 r = 0;
    if (!ppc_fma(c, a, m, b, true, true, true, &r)) r = (f64)(f32)(-(a * m - b));
    return r;
}

/* fctiwz f, v then stfd f, at(r1): the 64-bit result goes to `at`; returns its low word (lwz at+4) */
static u32 ctiwz(CPUState* c, f64 v, u32 at) {
    union { f64 d; u64 u; } o; o.d = v;
    u64 r = o.u;
    if (!ppc_fctiw(c, v, true, &r)) port_branch("rnda: float conversion refused");
    g_w32(c, at, (u32)(r >> 32)); g_w32(c, at + 4, (u32)r);
    return (u32)r;
}

/* =====================================================================================
 *  Particle control allocators (all: pick the definition by index, allocate 0x88 bytes, construct)
 * ===================================================================================== */

/* where definition `idx` lives: the base table (idx < count r13-0x7F2C: signed compare, no lower
 * bound) or the area table (count <= idx < count + 0x40, entry idx - 0x200). Returns 0 = none;
 * 1 = base, 2 = area; *idx is adjusted for the area table. */
static int def_table(CPUState* ctx, s32* idx) {
    const s32 count = g_s32(ctx, SMALL_DATA(SD_PDEFS_COUNT));
    if (count > *idx) return 1;
    if (count + 0x40 > *idx) { *idx -= 0x200; return 2; }
    return 0;
}

static u32 def_addr(CPUState* ctx, int table, s32 idx) {
    return g_u32(ctx, SMALL_DATA(table == 1 ? SD_PDEFS_BASE : SD_PDEFS_AREA)) + (u32)idx * PDEF_SIZE;
}

/* a random int as a single: rand(), the magic words written at `at` (hi) / `at + 4` (lo), like the
 * original's xoris / stw pair */
static f64 rnd_f(CPUState* ctx, u32 at) {
    const u32 r = guest_call(ctx, K_rand);
    g_w32(ctx, at + 4, r ^ 0x80000000u);
    g_w32(ctx, at, 0x43300000u);
    return (f64)(f32)(f64)(s32)r;
}

/* the element's lifetime-driven rate, shared by the three constructors that have it: a random int
 * scaled by `scale` times def[0x4C] + def[0x48] (fmadds), truncated (fctiwz, the words left at
 * sp+out); then this[0x5C] = num / (the texture object's word +0xC when def[0x88] bit 0 is set,
 * else the truncated value), as a single. rnd / p / q are the frame offsets of the three magic hi
 * words (random value, def+0x4C, def+0x48). */
static void elem_rate(CPUState* ctx, u32 sp, u32 self, u32 def, u32 rnd, u32 p, u32 q, u32 out, f64 scale, f64 num) {
    const f64 rf = rnd_f(ctx, sp + rnd);
    const u32 w4c = g_u32(ctx, def + PDEF_LIFE_SPREAD), w48 = g_u32(ctx, def + PDEF_LIFE_BASE);
    g_w32(ctx, sp + p + 4, w4c ^ 0x80000000u);
    g_w32(ctx, sp + p, 0x43300000u);
    g_w32(ctx, sp + q + 4, w48 ^ 0x80000000u);
    g_w32(ctx, sp + q, 0x43300000u);
    const u32 flag = g_u8(ctx, def + PARTELEM_FLAGS) & PDEF_FLAG_TEX_RATE;
    const f64 f2 = fmuls(scale, rf);
    const f64 f1 = (f64)(f32)(f64)(s32)w4c;
    const f64 f0 = (f64)(f32)(f64)(s32)w48;
    const u32 trunc = ctiwz(ctx, fmadds(ctx, f1, f2, f0), sp + out);
    f64 den;
    if (flag) {
        const u32 idx = g_u16(ctx, self + PART_KIND);
        u32 t = g_u32(ctx, K_ParticleDefTable2 + (idx << 2));
        t = g_u32(ctx, t + 0x28);
        const u32 w = g_u32(ctx, t + 0xC);
        g_w32(ctx, sp + out, 0x43300000u);
        g_w32(ctx, sp + out + 4, w ^ 0x80000000u);
        den = (f64)(f32)(f64)(s32)w;
    } else {
        g_w32(ctx, sp + out, 0x43300000u);
        g_w32(ctx, sp + out + 4, trunc ^ 0x80000000u);
        den = (f64)(f32)(f64)(s32)trunc;
    }
    stfs(ctx, self + PART_LIFE_STEP, fdivs(num, den));
}

/* =====================================================================================
 *  Lens flare and PVR wave effect objects (TEF)
 * ===================================================================================== */

/* PSO3_TEF_LensFlare_Create(arg) (original: 0x8002F398, 19 ins): Heap_Alloc(0x9C); when it succeeds
 * LensFlare_Ctor(mem, [r13-0x5054], arg); returns the object or 0. */
void port_TEF_LensFlare_Create(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    u32 r = guest_call(ctx, K_Heap_Alloc, 0x9C);
    if (r != 0) r = guest_call(ctx, K_LensFlare_Ctor, r, g_u32(ctx, G_WEIGHT_OWNER_PTR), arg);
    ctx->gpr[3] = r;
    port_frame_leave(ctx, 0x10);
}

/* PSO3_TEF_LensFlare_Dtor(this, flag) (original: 0x8002F3E4, 22 ins): this != 0: vtable word +0x18
 * = 0x80435CC8, TObjRootBase_Dtor(this, 0), Heap_Free(this) when (s16)flag > 0. Returns this. */
void port_TEF_LensFlare_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 flag = ctx->gpr[4];
    port_frame_enter(ctx, 0x10);
    if (self != 0) {
        g_w32(ctx, self + LENS_VTABLE, VTABLE_TEF_LensFlare);
        guest_call(ctx, K_TObjRootBase_Dtor, self, 0);
        if ((s32)(s16)flag > 0) guest_call(ctx, K_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    port_frame_leave(ctx, 0x10);
}

/* TEF fields (named in readability round 3). */
enum {
    LENS_FADING_OUT = 0x98,   /* u32 nonzero: strength fades out, 0: fades in */
};

/* PSO3_TEF_LensFlare_Ctor(this, parent, arg) (original: 0x8002FB80, 31 ins): TObjRootBase_Ctor(this,
 * parent); vtable (+0x18) = 0x80435CC8; this[0] = r13-0x7F7C; the virtual call vtable[+0x1C](this,
 * arg); +0x90 = 0x80435C40, +0x94 = 0.0, +0x98 = 1. Returns this. */
void port_TEF_LensFlare_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], parent = ctx->gpr[4], arg = ctx->gpr[5];
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, K_TObjRootBase_Ctor, self, parent);
    g_w32(ctx, self + LENS_VTABLE, VTABLE_TEF_LensFlare);
    g_w32(ctx, self, g_u32(ctx, G_VTBL_PTR_TEF_LENSFLARE));
    const u32 vt = g_u32(ctx, self + LENS_VTABLE);
    const u32 fn = g_u32(ctx, vt + 0x1C);
    guest_call(ctx, fn, self, arg);
    g_w32(ctx, self + LENS_GHOSTS, LF_GHOST_TABLE);
    stfs(ctx, self + LENS_STRENGTH, pl(ctx, LF_ZERO));   /* strength 0.0 */
    g_w32(ctx, self + LENS_FADING_OUT, 1);
    ctx->gpr[3] = self;
    port_frame_leave(ctx, 0x10);
}

/* PSO3_TEF_LensFlare_Render(this) (original: 0x8002F43C, 465 ins): the sun-style lens flare drawn
 * from the game camera (r13-0x5DB8) when the effect's point (+0x38) faces it: blend default; when
 * this+0x68 >= 0 the (always-false) visibility test LensFlare_ReturnFalse(f1 = (200 f)^2) may end it;
 * fog off; the screen distance of the point; the direction camera->point normalised and dotted with
 * the camera's forward vector (rotated by its yaw +0x194 / pitch +0x190); with a positive dot the Z
 * state is reset and the point projected to the screen; a big glow quad (alpha from (dot - 0.98)^2),
 * a second one (dot above 0.6) and four ghost sprites along the line to the screen centre, each in
 * 2D mode with Nj_SetColorARGB and Nj_DrawSpriteQuad(quad, 0.5); then Gx_ApplyAlphaZState; fog back
 * on. Host effects: many GX sprite draws, Ninja state saves, texture-list and 2D mode changes. */
void port_TEF_LensFlare_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];                                 /* r30 */
    const u32 sp = port_frame_enter(ctx, 0x1E0);
    u32 cam = g_u32(ctx, G_GAME_CAMERA_OBJ);
    if (cam == 0) { ctx->gpr[3] = self; port_frame_leave(ctx, 0x1E0); return; }
    const u32 r31 = sp + 0xD0;                                    /* the 8-float scratch block */
    const f64 z0 = pl(ctx, LF_ZERO);
    g_w32(ctx, sp + STK_COLOR, 0);
    for (u32 i = 0; i < 8; i++) stfs(ctx, r31 + 4 * i, z0);
    g_w8(ctx, sp + 0xF4, 0);
    g_w16(ctx, sp + 0xF6, 0);
    guest_call(ctx, K_Nj_SetAlphaBlendDefault);
    {
        f64 f1 = lfs(ctx, self + LENS_FADE);
        const f64 f0 = pl(ctx, LF_ZERO);
        if (f1 >= f0) {
            const f64 g0 = fmuls(pl(ctx, LF_VISIBILITY_SCALE), f1);
            f1 = fmuls(g0, g0);
            setf(ctx, 1, f1);
            const u32 r = guest_call(ctx, K_LensFlare_ReturnFalse, self);
            if (r != 0) { ctx->gpr[3] = r; port_frame_leave(ctx, 0x1E0); return; }
        }
    }
    guest_call(ctx, K_Fog_Disable);
    cam = g_u32(ctx, G_GAME_CAMERA_OBJ);
    guest_call(ctx, K_Obj_CalcScreenDistance, self + LENS_POINT, cam + GCAM_POS);
    cam = g_u32(ctx, G_GAME_CAMERA_OBJ);
    const f64 f26 = ctx->fpr[1];
    {
        f64 f1 = lfs(ctx, self + LENS_POINT), f0 = lfs(ctx, cam + GCAM_POS);
        stfs(ctx, sp + STK_TO_POINT, fsubs(f1, f0));
        f1 = lfs(ctx, self + LENS_POINT_Y); f0 = lfs(ctx, cam + GCAM_POS_Y);
        stfs(ctx, sp + 0x44, fsubs(f1, f0));
        f1 = lfs(ctx, self + LENS_POINT_Z); f0 = lfs(ctx, cam + GCAM_POS_Z);
        stfs(ctx, sp + 0x48, fsubs(f1, f0));
    }
    guest_call(ctx, K_Nj_Vec3_LengthSq, sp + STK_TO_POINT);
    if (!(pl(ctx, LF_ZERO) == ctx->fpr[1])) guest_call(ctx, K_Nj_Vec3_Normalize, sp + STK_TO_POINT);
    guest_call(ctx, K_Nj_PushMatrixFrom, K_NjStackBase);
    cam = g_u32(ctx, G_GAME_CAMERA_OBJ);
    {
        const u32 src = LF_FORWARD_VEC;
        const u32 w0 = g_u32(ctx, src), w1 = g_u32(ctx, src + 4), w2 = g_u32(ctx, src + 8);
        g_w32(ctx, sp + STK_FWD_SRC, w0); g_w32(ctx, sp + 0x2C, w1); g_w32(ctx, sp + 0x30, w2);
        guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, cam + GCAM_YAW));
        cam = g_u32(ctx, G_GAME_CAMERA_OBJ);
        guest_call(ctx, K_Nj_RotateX, 0, g_u32(ctx, cam + GCAM_PITCH));
        guest_call(ctx, K_Nj_CalcVector, 0, sp + STK_FWD_SRC, sp + STK_FWD);
        guest_call(ctx, K_Nj_PopMatrix);
    }
    guest_call(ctx, K_Nj_Vec3_Dot, sp + STK_FWD, sp + STK_TO_POINT);
    const f64 f27 = ctx->fpr[1];
    if (!(f27 > pl(ctx, LF_ZERO))) {
        ctx->gpr[3] = guest_call(ctx, K_Fog_Enable);
        port_frame_leave(ctx, 0x1E0);
        return;
    }
    guest_call(ctx, K_Gfx_ResetZState);
    guest_call(ctx, K_Nj_ProjectToScreen, 0, self + LENS_POINT, sp + STK_SCREEN_X);

    /* sprite: Begin2D, texture list r13-0x5CEC, sprite texture r13-0x5CF0 / colour -1, a quad of
     * half-size (scale0 * dim * x, scale0 * dim * y) centred on (sp+0x1C, sp+0x20), SetColorARGB(word at
     * sp+0xF0), the quad drawn at 0.5, End2D. `qa` is the quad's frame offset (0xAC or 0x8C); `hi_a` /
     * `hi_b` the magic-word frame offsets of the (s32)[r13-0x7F84] conversions. */
    #define SPRITE_SETUP(tex_or_r26)                                                              \
        guest_call(ctx, K_Nj_Begin2D, 1);                                                         \
        guest_call(ctx, K_Nj_SetTexList, g_u32(ctx, SMALL_DATA(SD_LF_TEXLIST)));                                \
        guest_call(ctx, K_Nj_SetSpriteTexAndColor, (tex_or_r26), (u32)-1)

    if (f27 > pl(ctx, LF_CORE_DOT_MIN)) {                              /* the core glow: dot above 0.99 */
        const f64 f0 = pl(ctx, LF_CORE_DOT_BASE), f1 = pl(ctx, LF_CORE_GAIN);
        f64 f21 = fmuls(f1, fsubs(f27, f0));
        f64 f3 = pl(ctx, LF_CORE_ALPHA_GAIN);
        const f64 f4 = lfs(ctx, self + LENS_STRENGTH);
        const f64 f2 = lfs(ctx, sp + STK_SCREEN_X);
        const f64 f1b = lfs(ctx, sp + STK_SCREEN_Y);
        const f64 fz = pl(ctx, LF_ZERO);
        f21 = fmuls(f21, f21);
        const f64 f5 = pl(ctx, LF_BYTE_MAX);
        g_w8(ctx, sp + 0x11, 0xFF); g_w8(ctx, sp + 0x12, 0xFF); g_w8(ctx, sp + 0x13, 0xFF);
        f3 = fmuls(f3, f21);
        f3 = fmuls(f4, f3);
        stfs(ctx, sp + STK_CENTRE, f2);
        const f64 f2b = fmuls(f5, f3);
        stfs(ctx, sp + STK_CENTRE_Y, f1b);
        stfs(ctx, sp + STK_CENTRE_Z, fz);
        const f64 fa = fmuls(f26, f2b);
        const u32 alpha = ctiwz(ctx, fa, sp + 0xF8);
        g_w8(ctx, sp + 0x10, alpha);
        g_w32(ctx, sp + STK_COLOR, g_u32(ctx, sp + 0x10));
        guest_call(ctx, K_Vec3_Copy, r31, sp + STK_CENTRE);
        const f64 sc = fmuls(pl(ctx, LF_THREE), f21);
        stfs(ctx, sp + 0xE8, sc);
        stfs(ctx, sp + 0xEC, sc);
        SPRITE_SETUP(g_u32(ctx, SMALL_DATA(SD_LF_TEX)));
        const u32 dim = g_u32(ctx, SMALL_DATA(SD_LF_DIM_GLOW));
        const f64 f1z = pl(ctx, LF_ZERO), fone = pl(ctx, LF_ONE);
        const f64 big = pl(ctx, LF_TWO);
        g_w32(ctx, sp + 0x104, dim ^ 0x80000000u); g_w32(ctx, sp + 0x100, 0x43300000u);
        const f64 f8a = (f64)(f32)(f64)(s32)dim;
        const f64 f3c = fmuls(big, lfs(ctx, sp + 0xE8));
        g_w32(ctx, sp + 0x10C, dim ^ 0x80000000u);
        const f64 f4c = fmuls(big, lfs(ctx, sp + 0xEC));
        const f64 f5c = lfs(ctx, sp + STK_CENTRE);
        g_w32(ctx, sp + 0x108, 0x43300000u);
        const f64 f8 = fmuls(f8a, f3c);
        const f64 f7 = lfs(ctx, sp + STK_CENTRE_Y);
        const f64 f6 = fmuls((f64)(f32)(f64)(s32)dim, f4c);
        stfs(ctx, sp + 0xBC, f1z);
        const f64 f2c = fadds(f5c, f8);
        const u32 col = g_u32(ctx, sp + STK_COLOR);
        const f64 f3d = fsubs(f5c, f8);
        stfs(ctx, sp + 0xC0, f1z);
        stfs(ctx, sp + 0xB4, f2c);
        const f64 f2d = fsubs(f7, f6);
        stfs(ctx, sp + 0xAC, f3d);
        const f64 f1c = fadds(f7, f6);
        stfs(ctx, sp + 0xC4, fone);
        stfs(ctx, sp + 0xB0, f2d);
        stfs(ctx, sp + 0xB8, f1c);
        stfs(ctx, sp + 0xC8, fone);
        guest_call(ctx, K_Nj_SetColorARGB, col);
        setf(ctx, 1, pl(ctx, LF_HALF));
        guest_call(ctx, K_Nj_DrawSpriteQuad, sp + 0xAC);
        guest_call(ctx, K_Nj_End2D);
    }

    /* the halo: strength f22 = 3 * (dot - 0.6) above 0.6, else 0 */
    f64 f22;
    if (f27 > pl(ctx, LF_HALO_DOT_MIN)) f22 = fmuls(pl(ctx, LF_THREE), fsubs(f27, pl(ctx, LF_HALO_DOT_MIN)));
    else f22 = pl(ctx, LF_ZERO);
    f64 f25, f24;
    {
        const f64 f1 = pl(ctx, LF_HALO_ALPHA_GAIN);
        const f64 f0 = lfs(ctx, self + LENS_STRENGTH);
        const f64 f2 = fmuls(f22, f22);
        const f64 f4 = lfs(ctx, sp + STK_SCREEN_X);
        const f64 f0b = fmuls(f1, f0);
        const f64 f1b = pl(ctx, LF_SCREEN_CX);
        const f64 f3 = fmuls(f22, f2);
        const f64 f5 = lfs(ctx, sp + STK_SCREEN_Y);
        f25 = fsubs(f1b, f4);
        const f64 f1c = fmuls(f0b, f26);
        const f64 f2b = pl(ctx, LF_SCREEN_CY);
        f22 = fmuls(f22, f3);
        const f64 f0z = pl(ctx, LF_ZERO);
        const u32 a = ctiwz(ctx, f1c, sp + 0x108);
        g_w8(ctx, sp + 0xD, 0xFF);
        f24 = fsubs(f2b, f5);
        g_w8(ctx, sp + 0xE, 0xFF);
        g_w8(ctx, sp + 0xC, a);
        g_w8(ctx, sp + 0xF, 0xFF);
        const u32 col = g_u32(ctx, sp + 0xC);
        stfs(ctx, sp + STK_CENTRE, f4);
        g_w32(ctx, sp + STK_COLOR, col);
        stfs(ctx, sp + STK_CENTRE_Y, f5);
        stfs(ctx, sp + STK_CENTRE_Z, f0z);
        guest_call(ctx, K_Vec3_Copy, r31, sp + STK_CENTRE);
    }
    /* the halo quad: a persistent size r13-0x5CE8, set to 0.65 the first time (flag r13-0x5CE4) */
    if ((s32)(s8)g_u8(ctx, SMALL_DATA(SD_LF_HALO_INIT)) == 0) {
        const f64 f0 = pl(ctx, LF_HALO_SIZE);
        g_w8(ctx, SMALL_DATA(SD_LF_HALO_INIT), 1);
        stfs(ctx, SMALL_DATA(SD_LF_HALO_SIZE), f0);
    }
    {
        const f64 f0 = lfs(ctx, SMALL_DATA(SD_LF_HALO_SIZE));
        stfs(ctx, sp + 0xE8, f0);
        stfs(ctx, sp + 0xEC, f0);
        SPRITE_SETUP(g_u32(ctx, SMALL_DATA(SD_LF_TEX)));
        const u32 dim = g_u32(ctx, SMALL_DATA(SD_LF_DIM_GLOW));
        const f64 f1z = pl(ctx, LF_ZERO), fone = pl(ctx, LF_ONE);
        const f64 big = pl(ctx, LF_TWO);
        g_w32(ctx, sp + 0x10C, dim ^ 0x80000000u); g_w32(ctx, sp + 0x108, 0x43300000u);
        const f64 f8a = (f64)(f32)(f64)(s32)dim;
        const f64 f3c = fmuls(big, lfs(ctx, sp + 0xE8));
        g_w32(ctx, sp + 0x104, dim ^ 0x80000000u);
        const f64 f2in = lfs(ctx, sp + 0xEC);
        g_w32(ctx, sp + 0x100, 0x43300000u);
        const f64 f4c = fmuls(big, f2in);
        const f64 f5c = lfs(ctx, sp + STK_CENTRE);
        const f64 f8 = fmuls(f8a, f3c);
        const f64 f7 = lfs(ctx, sp + STK_CENTRE_Y);
        const f64 f6 = fmuls((f64)(f32)(f64)(s32)dim, f4c);
        stfs(ctx, sp + 0x9C, f1z);
        const f64 f2c = fadds(f5c, f8);
        const u32 col = g_u32(ctx, sp + STK_COLOR);
        const f64 f3d = fsubs(f5c, f8);
        stfs(ctx, sp + 0xA0, f1z);
        stfs(ctx, sp + 0x94, f2c);
        const f64 f2d = fsubs(f7, f6);
        stfs(ctx, sp + 0x8C, f3d);
        const f64 f1c = fadds(f7, f6);
        stfs(ctx, sp + 0xA4, fone);
        stfs(ctx, sp + 0x90, f2d);
        stfs(ctx, sp + 0x98, f1c);
        stfs(ctx, sp + 0xA8, fone);
        guest_call(ctx, K_Nj_SetColorARGB, col);
        setf(ctx, 1, pl(ctx, LF_HALF));
        guest_call(ctx, K_Nj_DrawSpriteQuad, sp + 0x8C);
        guest_call(ctx, K_Nj_End2D);
    }

    /* the four ghosts: the table at this+0x90, 0x18 bytes each {tex, +4 pos along the line, +8 size,
     * +0xC size falloff, +0x10 alpha}, the sprites drawn through a saved Ninja state with the
     * constant material at 0x80435CB8 */
    {
        const f64 f27b = pl(ctx, LF_ONE);
        u32 r26 = g_u32(ctx, self + LENS_GHOSTS);
        const f64 f23 = fsubs(f27b, f22);
        const f64 f28 = pl(ctx, LF_ZERO);
        const f64 f29 = pl(ctx, LF_BYTE_MAX);
        const f64 f31 = pl(ctx, LF_TWO);
        for (u32 r27 = 1; r27 <= 4; r27++, r26 += 0x18) {
            f64 f0 = lfs(ctx, r26 + GHOST_FALLOFF);
            const f64 f1 = lfs(ctx, r26 + 8);
            f0 = fnmsubs(ctx, f23, f0, f27b);
            f64 f21 = fmuls(f1, f0);
            if (f21 < f28) f21 = f28;
            f0 = lfs(ctx, r26 + GHOST_ALPHA);
            f64 f2 = lfs(ctx, self + LENS_STRENGTH);
            f0 = fmuls(f22, f0);
            g_w8(ctx, sp + 9, 0xFF);
            const f64 f1x = lfs(ctx, sp + STK_SCREEN_X);
            g_w8(ctx, sp + 0xA, 0xFF);
            f2 = fmuls(f2, f0);
            g_w8(ctx, sp + 0xB, 0xFF);
            f0 = lfs(ctx, sp + STK_SCREEN_Y);
            f2 = fmuls(f29, f2);
            f2 = fmuls(f26, f2);
            f2 = fmuls(f26, f2);
            f2 = fmuls(f26, f2);
            const u32 a = ctiwz(ctx, f2, sp + 0x108);
            g_w8(ctx, sp + 8, a);
            g_w32(ctx, sp + STK_COLOR, g_u32(ctx, sp + 8));
            f2 = lfs(ctx, r26 + 4);
            const f64 px = fmadds(ctx, f25, f2, f1x);
            stfs(ctx, sp + STK_CENTRE_Z, f28);
            const f64 py = fmadds(ctx, f24, f2, f0);
            stfs(ctx, sp + STK_CENTRE, px);
            stfs(ctx, sp + STK_CENTRE_Y, py);
            guest_call(ctx, K_Vec3_Copy, r31, sp + STK_CENTRE);
            stfs(ctx, sp + 0xE8, f21);
            stfs(ctx, sp + 0xEC, (f64)(f32)f21);               /* frsp */
            guest_call(ctx, K_NjStateSave_Ctor, sp + 0x6C);
            u32 st = g_u32(ctx, G_NJ_RENDER_MODE);
            st &= ~0x20u;                                       /* rlwinm r0,r0,0,27,25 */
            g_w32(ctx, G_NJ_RENDER_MODE, st);
            st |= 0x810u;
            g_w32(ctx, G_NJ_RENDER_MODE, st);
            guest_call(ctx, K_Nj_SetConstantMaterial, LF_CONST_MATERIAL);
            SPRITE_SETUP(g_u32(ctx, r26));
            const u32 dim = g_u32(ctx, SMALL_DATA(SD_LF_DIM_GHOST));
            g_w32(ctx, sp + 0x104, dim ^ 0x80000000u);
            const f64 fa = lfs(ctx, sp + 0xE8);
            const f64 fb = lfs(ctx, sp + 0xEC);
            const f64 g1 = fmuls(f31, fa);
            const f64 g3 = fmuls(f31, fb);
            const f64 g4 = lfs(ctx, sp + STK_CENTRE);
            g_w32(ctx, sp + 0x100, 0x43300000u);
            const f64 g0 = lfs(ctx, sp + STK_CENTRE_Y);
            g_w32(ctx, sp + 0xFC, dim ^ 0x80000000u);
            f64 h2 = (f64)(f32)(f64)(s32)dim;
            const u32 col = g_u32(ctx, sp + STK_COLOR);
            g_w32(ctx, sp + 0xF8, 0x43300000u);
            h2 = fmuls(h2, g1);
            const f64 h5a = (f64)(f32)(f64)(s32)dim;
            stfs(ctx, sp + 0x5C, f28);
            const f64 h1 = fsubs(g4, h2);
            stfs(ctx, sp + 0x60, f28);
            const f64 h2b = fadds(g4, h2);
            const f64 h5 = fmuls(h5a, g3);
            stfs(ctx, sp + 0x64, f27b);
            stfs(ctx, sp + 0x4C, h1);
            const f64 h1b = fsubs(g0, h5);
            const f64 h0 = fadds(g0, h5);
            stfs(ctx, sp + 0x54, h2b);
            stfs(ctx, sp + 0x50, h1b);
            stfs(ctx, sp + 0x58, h0);
            stfs(ctx, sp + 0x68, f27b);
            guest_call(ctx, K_Nj_SetColorARGB, col);
            setf(ctx, 1, pl(ctx, LF_HALF));
            guest_call(ctx, K_Nj_DrawSpriteQuad, sp + 0x4C);
            guest_call(ctx, K_Nj_End2D);
            guest_call(ctx, K_NjStateSave_Dtor, sp + 0x6C, (u32)-1);
        }
        guest_call(ctx, K_Gx_ApplyAlphaZState);
    }
    #undef SPRITE_SETUP
    ctx->gpr[3] = guest_call(ctx, K_Fog_Enable);
    port_frame_leave(ctx, 0x1E0);
}

/* QuadSprite fields (named in readability round 3). */
enum {
    QUADSPRITE_VTABLE = 0x50,   /* ptr table of the sprite's virtual methods */
};

/* PSO3_TEF_PvrWave_Update(this) (original: 0x8002FC88, 12 ins): the virtual call
 * (*(*(this[0x1C] + 0x50) + 0xC))(this[0x1C]) - the wave's quad sprite object updates itself. */
void port_TEF_PvrWave_Update(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    const u32 spr = g_u32(ctx, ctx->gpr[3] + PVRW_SPRITE);
    const u32 vt = g_u32(ctx, spr + QUADSPRITE_VTABLE);
    const u32 fn = g_u32(ctx, vt + 0xC);
    ctx->gpr[3] = guest_call(ctx, fn, spr);
    port_frame_leave(ctx, 0x10);
}

/* PvrWaveInstance fields (named in readability round 3). */
enum {
    PVRWI_ENTRY_TABLE = 0x14,   /* ptr to the table of 12-byte wave entries */
};

/* PSO3_TEF_PvrWave_Dtor(this, flag) (original: 0x8002FCB8, 45 ins): this != 0: vtable = 0x80435D00;
 * the instance table (PvrWave_GetInstance()+0x14 -> [0]) entry `this[0x20]` (12 bytes) = {this[0x2C],
 * this[0x30], this[0x34]}; Texture_ReleaseAndFree(this[0x1C], 1); TObject_Dtor(this, 0); Heap_Free
 * when (s16)flag > 0. Returns this. */
void port_TEF_PvrWave_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    port_frame_enter(ctx, 0x10);
    if (self != 0) {
        g_w32(ctx, self + PVRW_VTABLE, VTABLE_TEF_PvrWave);
        const u32 inst = guest_call(ctx, K_PvrWave_GetInstance);
        const u32 r6 = g_u32(ctx, inst + PVRWI_ENTRY_TABLE);
        u32 idx = g_u32(ctx, self + PVRW_INDEX);
        g_w32(ctx, g_u32(ctx, r6) + idx * 0xC + 8, g_u32(ctx, self + PVRW_SAVED_2));
        idx = g_u32(ctx, self + PVRW_INDEX);
        g_w32(ctx, g_u32(ctx, r6) + idx * 0xC + 4, g_u32(ctx, self + PVRW_SAVED_1));
        idx = g_u32(ctx, self + PVRW_INDEX);
        g_w32(ctx, g_u32(ctx, r6) + idx * 0xC, g_u32(ctx, self + PVRW_SAVED_0));
        guest_call(ctx, K_Texture_ReleaseAndFree, g_u32(ctx, self + PVRW_SPRITE), 1);
        guest_call(ctx, K_TObject_Dtor, self, 0);
        if ((s32)(s16)flag > 0) guest_call(ctx, K_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    port_frame_leave(ctx, 0x10);
}

/* PSO3_TEF_PvrWave_Ctor(this, parent, a, b, idx) (original: 0x8002FD74, 61 ins): TObject_Ctor(this,
 * parent); vtable 0x80435D00; this[0] = r13-0x7F78; this[0x20] = idx; this[0x1C] = a 0x54-byte
 * quad sprite (SysAlloc + QuadSprite_Init(mem, this+0x24)) or 0; TEF_CreateDynamicTexture(sprite, a,
 * b); then the instance table entry `idx` (12 bytes) and this+0x2C..0x34 swap-copied: this[0x34] =
 * entry[8], this[0x30] = entry[4], this[0x2C] = entry[0]; entry[8] = this[0x24][2], entry[4] =
 * this[0x24][1], entry[0] = this[0x24][0]. Returns this. */
void port_TEF_PvrWave_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], parent = ctx->gpr[4], a = ctx->gpr[5], b = ctx->gpr[6], idx = ctx->gpr[7];
    port_frame_enter(ctx, 0x20);
    guest_call(ctx, K_TObject_Ctor, self, parent);
    g_w32(ctx, self + PVRW_VTABLE, VTABLE_TEF_PvrWave);
    g_w32(ctx, self, g_u32(ctx, G_VTBL_PTR_TEF_PVRWAVE));
    g_w32(ctx, self + PVRW_INDEX, idx);
    u32 spr = guest_call(ctx, K_SysAlloc, 0x54);
    if (spr != 0) spr = guest_call(ctx, K_QuadSprite_Init, spr, self + PVRW_QUAD);
    g_w32(ctx, self + PVRW_SPRITE, spr);
    guest_call(ctx, K_TEF_CreateDynamicTexture, g_u32(ctx, self + PVRW_SPRITE), a, b);
    const u32 inst = guest_call(ctx, K_PvrWave_GetInstance);
    const u32 r7 = g_u32(ctx, inst + PVRWI_ENTRY_TABLE);
    const u32 r6 = idx * 0xC;
    g_w32(ctx, self + PVRW_SAVED_2, g_u32(ctx, g_u32(ctx, r7) + r6 + 8));
    g_w32(ctx, self + PVRW_SAVED_1, g_u32(ctx, g_u32(ctx, r7) + r6 + 4));
    g_w32(ctx, self + PVRW_SAVED_0, g_u32(ctx, g_u32(ctx, r7) + r6));
    {
        const u32 s24 = g_u32(ctx, self + PVRW_QUAD);
        g_w32(ctx, g_u32(ctx, r7) + r6 + 8, g_u32(ctx, s24 + 8));
    }
    {
        const u32 s24 = g_u32(ctx, self + PVRW_QUAD);
        g_w32(ctx, g_u32(ctx, r7) + r6 + 4, g_u32(ctx, s24 + 4));
    }
    {
        const u32 s24 = g_u32(ctx, self + PVRW_QUAD);
        g_w32(ctx, g_u32(ctx, r7) + r6, g_u32(ctx, s24));
    }
    ctx->gpr[3] = self;
    port_frame_leave(ctx, 0x20);
}

/* =====================================================================================
 *  Particle texture ids and definition tables
 * ===================================================================================== */

/* PSO3_ParticleTexId_Lookup(id) (original: 0x80030CB0, 17 ins; no frame): the index of `id` in the
 * 54-entry table at 0x80497438 (signed compare), or 0 when absent. Loop bound 54. */
void port_ParticleTexId_Lookup(CPUState* ctx) {
    const s32 id = (s32)ctx->gpr[3];
    u32 res = 0;
    for (u32 i = 0; i < PARTICLE_TEX_ID_COUNT; i++) {
        if (id == (s32)g_u32(ctx, K_ParticleTexIds + 4 * i)) { res = i; break; }
    }
    ctx->gpr[3] = res;
}

/* PSO3_ParticleTexId_LookupAndCopy(editor) (original: 0x80035B7C, 54 ins): applies the particle
 * editor's request block at 0x80497510 (+0 command, +4 definition index, +8.. named params, +0x18, +0x1C
 * texture id) to the editor object: command 0 / 1 set editor+0x80 = the base definition table
 * (r13-0x5CB8) entry (index * 0x98); command 1 also Object_InitFields1c(editor[0x68], that) and
 * clears the command; then editor +0x70 = index, +0x78 = ParticleTexId_Lookup(texture id),
 * CopyNamedParams(editor, block + 8, editor[0x80]), editor +0x74 = block[0x18]. Returns that call's r3. */
void port_ParticleTexId_LookupAndCopy(CPUState* ctx) {
    const u32 ed = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    const s32 cmd = (s32)g_u32(ctx, K_ParticleEditArea);
    if (cmd == 0) {
        g_w32(ctx, ed + PEDIT_DEF, g_u32(ctx, SMALL_DATA(SD_PDEFS_BASE)) + g_u32(ctx, K_ParticleEditArea + EDITREQ_INDEX) * PDEF_SIZE);
    } else if (cmd == 1) {
        g_w32(ctx, ed + PEDIT_DEF, g_u32(ctx, SMALL_DATA(SD_PDEFS_BASE)) + g_u32(ctx, K_ParticleEditArea + EDITREQ_INDEX) * PDEF_SIZE);
        guest_call(ctx, K_Object_InitFields1c, g_u32(ctx, ed + PEDIT_OBJ68), g_u32(ctx, ed + PEDIT_DEF));
        g_w32(ctx, K_ParticleEditArea, 0);
    }
    g_w32(ctx, ed + PEDIT_INDEX, g_u32(ctx, K_ParticleEditArea + EDITREQ_INDEX));
    const u32 ti = guest_call(ctx, K_ParticleTexId_Lookup, g_u32(ctx, K_ParticleEditArea + EDITREQ_TEX_ID));
    g_w32(ctx, ed + PEDIT_TEX_SLOT, ti);
    ctx->gpr[3] = guest_call(ctx, K_TParticleEditor_CopyNamedParams, ed, K_ParticleEditArea + EDITREQ_PARAMS, g_u32(ctx, ed + PEDIT_DEF));
    g_w32(ctx, ed + PEDIT_PARAM74, g_u32(ctx, K_ParticleEditArea + EDITREQ_PARAM18));
    port_frame_leave(ctx, 0x10);
}

/* PSO3_ParticleDefs_FreeBase() (original: 0x80035C54, 11 ins): OperatorDelete(r13-0x5CB8); that
 * pointer = 0. */
void port_ParticleDefs_FreeBase(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, K_OperatorDelete, g_u32(ctx, SMALL_DATA(SD_PDEFS_BASE)));
    g_w32(ctx, SMALL_DATA(SD_PDEFS_BASE), 0);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_ParticleDefs_FreeArea() (original: 0x80035C80, 26 ins): OperatorDelete(r13-0x5CB4); it = 0;
 * the area model (r13-0x5CB0) released (TBinModel_Release(m, 1)) and cleared; the area texture list
 * (r13-0x5CAC): Nj_ReleaseTexture, SysFreeIfNotNull, cleared. */
void port_ParticleDefs_FreeArea(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, K_OperatorDelete, g_u32(ctx, SMALL_DATA(SD_PDEFS_AREA)));
    const u32 model = g_u32(ctx, SMALL_DATA(SD_AREA_MODEL));
    g_w32(ctx, SMALL_DATA(SD_PDEFS_AREA), 0);
    if (model != 0) {
        guest_call(ctx, K_TBinModel_Release, model, 1);
        g_w32(ctx, SMALL_DATA(SD_AREA_MODEL), 0);
    }
    const u32 tex = g_u32(ctx, SMALL_DATA(SD_AREA_TEX));
    if (tex != 0) {
        guest_call(ctx, K_Nj_ReleaseTexture, tex);
        guest_call(ctx, K_SysFreeIfNotNull, g_u32(ctx, SMALL_DATA(SD_AREA_TEX)));
        g_w32(ctx, SMALL_DATA(SD_AREA_TEX), 0);
    }
    port_frame_leave(ctx, 0x10);
}

/* PSO3_ParticleDefs_LoadBase() (original: 0x80035CE8, 21 ins): the base definition table: a
 * 0x13000-byte block (OperatorNew) at r13-0x5CB8, filled by File_Read(name r13-0x7F34, block); the
 * definition count r13-0x7F2C = 0, then bytes read / 0x98 (unsigned) when the read result is >= 0. */
void port_ParticleDefs_LoadBase(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    const u32 block = guest_call(ctx, K_OperatorNew, 0x13000);
    g_w32(ctx, SMALL_DATA(SD_PDEFS_BASE), block);
    const u32 n = guest_call(ctx, K_File_Read, g_u32(ctx, SMALL_DATA(SD_PDEFS_FILE)), block);
    g_w32(ctx, SMALL_DATA(SD_PDEFS_COUNT), 0);
    if ((s32)n >= 0) g_w32(ctx, SMALL_DATA(SD_PDEFS_COUNT), n / PDEF_SIZE);
    ctx->gpr[3] = n;
    port_frame_leave(ctx, 0x10);
}

/* PSO3_ParticleDefs_LoadArea() (original: 0x80035D3C, 65 ins): the stage's area definition file:
 * a 0x20-byte name buffer (frame +8) cleared, the default name strcpy'd, then in a battle stage a
 * second name; else with the current sub scene id n: sprintf(buf, fmt1, n) for 0 <= n < 10 or
 * sprintf(buf, fmt2, n) for n >= 10 - a negative n loads nothing at all. Then OperatorNew(0x2600)
 * at r13-0x5CB4 filled by File_Read(buf, it), a 0x444-byte model (SysAlloc, TBinModel_LoadByName(
 * mem, 1, 0x80436248, 0, 0, 0, 0)) at r13-0x5CB0 and the area PVM (LoadPvmFileTls(0x803E7EC8))
 * at r13-0x5CAC. Host effects: file reads. */
void port_ParticleDefs_LoadArea(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x30);
    guest_call(ctx, K_memset, sp + 8, 0, 0x20);
    guest_call(ctx, K_strcpy, sp + 8, PDEFS_NAME_DEFAULT);
    if (guest_call(ctx, K_Scene_IsInBattleStage) != 0) {
        guest_call(ctx, K_strcpy, sp + 8, PDEFS_NAME_BATTLE);
    } else {
        const s32 n = (s32)guest_call(ctx, K_Scene_GetCurrentSub);
        if (n >= 0xA) {
            guest_call(ctx, K_sprintf, sp + 8, PDEFS_FMT_BIG, (u32)n);
        } else if (n >= 0) {
            guest_call(ctx, K_sprintf, sp + 8, PDEFS_FMT_SMALL, (u32)n);
        } else {
            ctx->gpr[3] = (u32)n;               /* a negative sub scene id loads nothing; r3 stays the id */
            port_frame_leave(ctx, 0x30);
            return;
        }
    }
    const u32 block = guest_call(ctx, K_OperatorNew, 0x2600);
    g_w32(ctx, SMALL_DATA(SD_PDEFS_AREA), block);
    guest_call(ctx, K_File_Read, sp + 8, block);
    u32 mdl = guest_call(ctx, K_SysAlloc, 0x444);
    if (mdl != 0) mdl = guest_call(ctx, K_TBinModel_LoadByName, mdl, 1, PDEFS_AREA_MODEL_NAME, 0, 0, 0, 0);
    g_w32(ctx, SMALL_DATA(SD_AREA_MODEL), mdl);
    ctx->gpr[3] = guest_call(ctx, K_LoadPvmFileTls, PDEFS_AREA_PVM);
    g_w32(ctx, SMALL_DATA(SD_AREA_TEX), ctx->gpr[3]);
    port_frame_leave(ctx, 0x30);
}

/* PSO3_ParticleCtrl_NewById3(a, idx, b, c, d) (original: 0x800340CC, 56 ins): TParticleCtrl_Ctor2(mem,
 * a, def, 0, b, c, 0, d) in a fresh 0x88-byte heap block; 0 when idx is out of range or the
 * allocation fails. */
void port_ParticleCtrl_NewById3(CPUState* ctx) {
    const u32 a = ctx->gpr[3]; s32 idx = (s32)ctx->gpr[4];
    const u32 b = ctx->gpr[5], c = ctx->gpr[6], d = ctx->gpr[7];
    port_frame_enter(ctx, 0x20);
    const int t = def_table(ctx, &idx);
    u32 r = 0;
    if (t) {
        r = guest_call(ctx, K_Heap_Alloc, PCTRL_SIZE);
        if (r != 0) r = guest_call(ctx, K_TParticleCtrl_Ctor2, r, a, def_addr(ctx, t, idx), 0, b, c, 0, d);
    }
    ctx->gpr[3] = r;
    port_frame_leave(ctx, 0x20);
}

/* PSO3_ParticleCtrl_NewById(a, idx, b, c) (original: 0x800341AC, 53 ins): TParticleCtrl_Ctor3(mem, a,
 * def, 0, b, c, 0) (definition and allocation as above). */
void port_ParticleCtrl_NewById(CPUState* ctx) {
    const u32 a = ctx->gpr[3]; s32 idx = (s32)ctx->gpr[4];
    const u32 b = ctx->gpr[5], c = ctx->gpr[6];
    port_frame_enter(ctx, 0x20);
    const int t = def_table(ctx, &idx);
    u32 r = 0;
    if (t) {
        r = guest_call(ctx, K_Heap_Alloc, PCTRL_SIZE);
        if (r != 0) r = guest_call(ctx, K_TParticleCtrl_Ctor3, r, a, def_addr(ctx, t, idx), 0, b, c, 0);
    }
    ctx->gpr[3] = r;
    port_frame_leave(ctx, 0x20);
}

/* PSO3_ParticleCtrl_AllocAndCtor(a, b, idx, c, d, e) (original: 0x80034280, 59 ins):
 * TParticleCtrl_Ctor(mem, a, b, def, 0, c, d, 0, e) - e is the ninth (stack) argument. */
void port_ParticleCtrl_AllocAndCtor(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4]; s32 idx = (s32)ctx->gpr[5];
    const u32 c = ctx->gpr[6], d = ctx->gpr[7], e = ctx->gpr[8];
    const u32 sp = port_frame_enter(ctx, 0x30);
    const int t = def_table(ctx, &idx);
    u32 r = 0;
    if (t) {
        r = guest_call(ctx, K_Heap_Alloc, PCTRL_SIZE);
        if (r != 0) {
            g_w32(ctx, sp + 8, e);
            r = guest_call(ctx, K_TParticleCtrl_Ctor, r, a, b, def_addr(ctx, t, idx), 0, c, d, 0);
        }
    }
    ctx->gpr[3] = r;
    port_frame_leave(ctx, 0x30);
}

/* PSO3_ParticleCtrl_NewFromTables(a, b, idx, e) (original: 0x80034474, 57 ins):
 * TParticleCtrl_Ctor(mem, a, b, def, 1, 0, 0, 0, e). */
void port_ParticleCtrl_NewFromTables(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4]; s32 idx = (s32)ctx->gpr[5];
    const u32 e = ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const int t = def_table(ctx, &idx);
    u32 r = 0;
    if (t) {
        r = guest_call(ctx, K_Heap_Alloc, PCTRL_SIZE);
        if (r != 0) {
            g_w32(ctx, sp + 8, e);
            r = guest_call(ctx, K_TParticleCtrl_Ctor, r, a, b, def_addr(ctx, t, idx), 1, 0, 0, 0);
        }
    }
    ctx->gpr[3] = r;
    port_frame_leave(ctx, 0x20);
}

/* PSO3_ParticleCtrlPos_NewFromTables(a, b, idx) (original: 0x80034558, 54 ins):
 * TParticleCtrlPos_Ctor(mem, a, b, def, 1, 0, 0, 0). */
void port_ParticleCtrlPos_NewFromTables(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4]; s32 idx = (s32)ctx->gpr[5];
    port_frame_enter(ctx, 0x20);
    const int t = def_table(ctx, &idx);
    u32 r = 0;
    if (t) {
        r = guest_call(ctx, K_Heap_Alloc, PCTRL_SIZE);
        if (r != 0) r = guest_call(ctx, K_TParticleCtrlPos_Ctor, r, a, b, def_addr(ctx, t, idx), 1, 0, 0, 0);
    }
    ctx->gpr[3] = r;
    port_frame_leave(ctx, 0x20);
}

/* PSO3_ParticleCtrl_Create(a, b, idx, e) (original: 0x80034630, 57 ins):
 * TParticleCtrl_Ctor(mem, a, b, def, 0, 0, 0, 0, e). */
void port_ParticleCtrl_Create(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4]; s32 idx = (s32)ctx->gpr[5];
    const u32 e = ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const int t = def_table(ctx, &idx);
    u32 r = 0;
    if (t) {
        r = guest_call(ctx, K_Heap_Alloc, PCTRL_SIZE);
        if (r != 0) {
            g_w32(ctx, sp + 8, e);
            r = guest_call(ctx, K_TParticleCtrl_Ctor, r, a, b, def_addr(ctx, t, idx), 0, 0, 0, 0);
        }
    }
    ctx->gpr[3] = r;
    port_frame_leave(ctx, 0x20);
}

/* PSO3_ParticleCtrl_NewById2(a, b, idx) (original: 0x80034714, 54 ins):
 * TParticleCtrlPos_Ctor(mem, a, b, def, 0, 0, 0, 0). */
void port_ParticleCtrl_NewById2(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4]; s32 idx = (s32)ctx->gpr[5];
    port_frame_enter(ctx, 0x20);
    const int t = def_table(ctx, &idx);
    u32 r = 0;
    if (t) {
        r = guest_call(ctx, K_Heap_Alloc, PCTRL_SIZE);
        if (r != 0) r = guest_call(ctx, K_TParticleCtrlPos_Ctor, r, a, b, def_addr(ctx, t, idx), 0, 0, 0, 0);
    }
    ctx->gpr[3] = r;
    port_frame_leave(ctx, 0x20);
}

/* PSO3_Particle_CreateWithArg(a, idx, c) (original: 0x800347EC, 54 ins):
 * TParticleCtrl_Ctor2(mem, a, def, 1, 0, 0, 0, c). */
void port_Particle_CreateWithArg(CPUState* ctx) {
    const u32 a = ctx->gpr[3]; s32 idx = (s32)ctx->gpr[4];
    const u32 c = ctx->gpr[5];
    port_frame_enter(ctx, 0x20);
    const int t = def_table(ctx, &idx);
    u32 r = 0;
    if (t) {
        r = guest_call(ctx, K_Heap_Alloc, PCTRL_SIZE);
        if (r != 0) r = guest_call(ctx, K_TParticleCtrl_Ctor2, r, a, def_addr(ctx, t, idx), 1, 0, 0, 0, c);
    }
    ctx->gpr[3] = r;
    port_frame_leave(ctx, 0x20);
}

/* PSO3_Particle_Create(a, idx) (original: 0x800348C4, 51 ins): TParticleCtrl_Ctor3(mem, a, def, 1, 0,
 * 0, 0). */
void port_Particle_Create(CPUState* ctx) {
    const u32 a = ctx->gpr[3]; s32 idx = (s32)ctx->gpr[4];
    port_frame_enter(ctx, 0x10);
    const int t = def_table(ctx, &idx);
    u32 r = 0;
    if (t) {
        r = guest_call(ctx, K_Heap_Alloc, PCTRL_SIZE);
        if (r != 0) r = guest_call(ctx, K_TParticleCtrl_Ctor3, r, a, def_addr(ctx, t, idx), 1, 0, 0, 0);
    }
    ctx->gpr[3] = r;
    port_frame_leave(ctx, 0x10);
}

/* PSO3_Particle_CreateWithArgFlag0(a, idx, c) (original: 0x80034990, 54 ins):
 * TParticleCtrl_Ctor2(mem, a, def, 0, 0, 0, 0, c). */
void port_Particle_CreateWithArgFlag0(CPUState* ctx) {
    const u32 a = ctx->gpr[3]; s32 idx = (s32)ctx->gpr[4];
    const u32 c = ctx->gpr[5];
    port_frame_enter(ctx, 0x20);
    const int t = def_table(ctx, &idx);
    u32 r = 0;
    if (t) {
        r = guest_call(ctx, K_Heap_Alloc, PCTRL_SIZE);
        if (r != 0) r = guest_call(ctx, K_TParticleCtrl_Ctor2, r, a, def_addr(ctx, t, idx), 0, 0, 0, 0, c);
    }
    ctx->gpr[3] = r;
    port_frame_leave(ctx, 0x20);
}

/* PSO3_Particle_CreateFlag0(a, idx) (original: 0x80034A68, 51 ins): TParticleCtrl_Ctor3(mem, a, def, 0,
 * 0, 0, 0). */
void port_Particle_CreateFlag0(CPUState* ctx) {
    const u32 a = ctx->gpr[3]; s32 idx = (s32)ctx->gpr[4];
    port_frame_enter(ctx, 0x10);
    const int t = def_table(ctx, &idx);
    u32 r = 0;
    if (t) {
        r = guest_call(ctx, K_Heap_Alloc, PCTRL_SIZE);
        if (r != 0) r = guest_call(ctx, K_TParticleCtrl_Ctor3, r, a, def_addr(ctx, t, idx), 0, 0, 0, 0);
    }
    ctx->gpr[3] = r;
    port_frame_leave(ctx, 0x10);
}

/* PSO3_ParticleCtrl_NewById_Thunk(pos, param) (original: 0x8003E0A8, 17 ins): csnVecterUnderAndCopy2(pos,
 * &local) - the position dropped onto the floor below - then ParticleCtrl_NewById(&local, 0xE5, 0,
 * param). */
void port_ParticleCtrl_NewById_Thunk(CPUState* ctx) {
    const u32 pos = ctx->gpr[3], param = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x20);
    guest_call(ctx, K_csnVecterUnderAndCopy2, pos, sp + 8);
    ctx->gpr[3] = guest_call(ctx, K_ParticleCtrl_NewById, sp + 8, 0xE5, 0, param);
    port_frame_leave(ctx, 0x20);
}

/* =====================================================================================
 *  Particle elements
 * ===================================================================================== */

/* ParticleElem fields (named in readability round 3). */
enum {
    PART_OWN_COLOUR_R = 0x4C,   /* f32 own base colour red (PART_F_OWN_COLOUR) */
    PART_OWN_COLOUR_G = 0x50,   /* f32 own base colour green */
    PART_OWN_COLOUR_B = 0x54,   /* f32 own base colour blue */
    PART_FADE_IN = 0x60,   /* f32 fade-in rate = 1/def fade-in end */
    PART_FADE_OUT = 0x64,   /* f32 fade-out rate = 1/def fade-out start */
    PART_MARK = 0x95,   /* u8 mark flag, cleared by the constructor */
};

/* PSO3_ParticleElem_BaseCtor(this, def, parent) (original: 0x80033D88, 79 ins): the common part of every
 * particle element: TObject_Ctor(this, parent); vtable 0x80436208; this+0xB0/+0xB4/+0xB8 = 0,
 * +0xBC = +0x48..+0x54 = 0.0, +0x98/+0x9C/+0xA0 = 0, +0xA4/+0xA8 = 1.0; +0x20 = def; +0x60 =
 * 1 / def[0x58] (0 when it is not positive), +0x64 = 1 / def[0x5C] likewise; +0x1C (u16) =
 * ParticleTexId_Lookup(def[0x14]); +0x28/+0x2C = 1.0; the rest of the element cleared; +0x26
 * (u16) = 0xFFFF. Returns this. */
void port_ParticleElem_BaseCtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], def = ctx->gpr[4], parent = ctx->gpr[5];
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, K_TObject_Ctor, self, parent);
    f64 f1 = pl(ctx, PE_ZERO);
    f64 f0 = pl(ctx, PE_ONE);
    g_w32(ctx, self + PELEM_VTABLE, PELEM_VTABLE_BASE);
    g_w32(ctx, self + PART_MODEL, 0); g_w32(ctx, self + PART_TEXLIST, 0); g_w32(ctx, self + PART_MOTION, 0);
    stfs(ctx, self + PART_MOTION_FRAME, f1); stfs(ctx, self + 0x48, f1); stfs(ctx, self + PART_OWN_COLOUR_R, f1);
    stfs(ctx, self + PART_OWN_COLOUR_G, f1); stfs(ctx, self + PART_OWN_COLOUR_B, f1);
    g_w32(ctx, self + PART_ROT_X, 0); g_w32(ctx, self + PART_ROT_Y, 0); g_w32(ctx, self + PART_ROT_Z, 0);
    stfs(ctx, self + PART_SCALE_X, f0); stfs(ctx, self + PART_SCALE_Y, f0);
    g_w32(ctx, self + PART_ELEM, def);
    {
        const u32 d = g_u32(ctx, self + PART_ELEM);
        const f64 f2 = lfs(ctx, d + PDEF_FADE_IN_END);
        if (f2 > f1) f1 = fdivs(f0, f2);
        stfs(ctx, self + PART_FADE_IN, f1);
    }
    f0 = pl(ctx, PE_ZERO);
    {
        const u32 d = g_u32(ctx, self + PART_ELEM);
        const f64 g1 = lfs(ctx, d + PDEF_FADE_OUT_START);
        if (g1 > f0) { f0 = pl(ctx, PE_ONE); f0 = fdivs(f0, g1); }
        stfs(ctx, self + PART_FADE_OUT, f0);
    }
    {
        const u32 d = g_u32(ctx, self + PART_ELEM);
        const u32 tex = guest_call(ctx, K_ParticleTexId_Lookup, g_u32(ctx, d + PDEF_TEX_ID));
        g_w16(ctx, self + PART_KIND, tex);
    }
    f1 = pl(ctx, PE_ONE);
    f0 = pl(ctx, PE_ZERO);
    stfs(ctx, self + PART_SIZE_X, f1); stfs(ctx, self + PART_SIZE_Y, f1);
    stfs(ctx, self + PELEM_VEL_X, f0); stfs(ctx, self + PELEM_VEL_Y, f0); stfs(ctx, self + PELEM_VEL_Z, f0);
    stfs(ctx, self + PART_LIFE, f0); stfs(ctx, self + PART_LIFE_STEP, f0);
    for (u32 o = 0x70; o <= 0x8C; o += 4) stfs(ctx, self + o, f0);
    g_w32(ctx, self + PART_COLOUR, 0);
    g_w8(ctx, self + PART_ANIM_FRAME, 0); g_w8(ctx, self + PART_MARK, 0); g_w16(ctx, self + PART_SPIN, 0);
    g_w32(ctx, self + PART_QUAD, 0);
    g_w16(ctx, self + PART_FLAGS, 0);
    g_w16(ctx, self + PART_FOLLOW_ID, 0xFFFF);
    ctx->gpr[3] = self;
    port_frame_leave(ctx, 0x10);
}

/* ParticleElem fields (named in readability round 3). */
enum {
    PDEF_GRAVITY = 0x54,   /* f32 Elem0 gravity added to step y each update */
    PART_SPEED = 0x68,   /* f32 speed along the path */
};

/* PSO3_ParticleElem_SpawnRegistered(this, def, pos, parent) (original: 0x80038EDC, 267 ins): the
 * "registered" element constructor, (this, def, pos[3], parent): BaseCtor; vtable 0x80436AB8;
 * +0xD4..+0xDC = 0.0; +0x70 / +0x78 / +0x74 = pos + def[0x18] / [0x20] / [0x1C] * (random spread)
 * (+0x74 = pos.y + def[0x1C] when def[0x88] bit 1 is set, no random); +0x30 / +0x34 / +0x38 = pos;
 * +0x28 = def[0x24] + def[0x28] * rand (copied to +0x2C); the rate +0x5C; +0x3C / +0x40 from def
 * [0x30]/[0x38], [0x34]/[0x3C] with +0x44 = 0.0; the pair at +0x3C rotated (Nj_SinCosA) by a random
 * angle; with def[0x54], [0x34], [0x30] all 0.0: +0x96 = 0 and +0x68 = 0.0, else +0x96 = a random
 * angle and +0x68 = a random spread. When this+0x24 bit 0x2000 is set the thunk 0x801B3D80(0x1F) is
 * called. Returns this. Calls rand() (10 times). */
void port_ParticleElem_SpawnRegistered(CPUState* ctx) {
    const u32 self = ctx->gpr[3], def = ctx->gpr[4], pos = ctx->gpr[5], parent = ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0x40);
    guest_call(ctx, K_ParticleElem_BaseCtor, self, def, parent);
    g_w32(ctx, self + PELEM_VTABLE, G_GAME_PARTICLE0_VTABLE);
    const f64 zero = pl(ctx, PE0_ZERO);
    stfs(ctx, self + PELEM_ALT_X, zero); stfs(ctx, self + PELEM_ALT_Z, zero); stfs(ctx, self + PELEM_ALT_W, zero);
    {   /* +0x70 */
        const f64 f4 = rnd_f(ctx, sp + 8);
        const f64 f3 = pl(ctx, PE0_RAND_SCALE), f2 = pl(ctx, PE0_HALF);
        const f64 f1 = lfs(ctx, def + PDEF_JITTER_X), f0 = lfs(ctx, pos);
        stfs(ctx, self + PART_POS_X, fmadds(ctx, f1, fmsubs(ctx, f3, f4, f2), f0));
    }
    {   /* +0x78 */
        const f64 f4 = rnd_f(ctx, sp + 0x10);
        const f64 f3 = pl(ctx, PE0_RAND_SCALE), f2 = pl(ctx, PE0_HALF);
        const f64 f1 = lfs(ctx, def + PDEF_JITTER_Z), f0 = lfs(ctx, pos + 8);
        stfs(ctx, self + PART_POS_Z, fmadds(ctx, f1, fmsubs(ctx, f3, f4, f2), f0));
    }
    if (g_u8(ctx, def + PARTELEM_FLAGS) & PDEF_FLAG_FIXED_Y) {
        stfs(ctx, self + PART_POS_Y, fadds(lfs(ctx, pos + 4), lfs(ctx, def + PDEF_JITTER_Y)));
    } else {
        const f64 f4 = rnd_f(ctx, sp + 0x10);
        const f64 f3 = pl(ctx, PE0_RAND_SCALE), f2 = pl(ctx, PE0_HALF);
        const f64 f1 = lfs(ctx, def + PDEF_JITTER_Y), f0 = lfs(ctx, pos + 4);
        stfs(ctx, self + PART_POS_Y, fmadds(ctx, f1, fmsubs(ctx, f3, f4, f2), f0));
    }
    stfs(ctx, self + PELEM_ORIGIN_X, lfs(ctx, pos));
    stfs(ctx, self + PELEM_ORIGIN_Z, lfs(ctx, pos + 8));
    stfs(ctx, self + PELEM_ORIGIN_Y, lfs(ctx, pos + 4));
    {   /* +0x28 / +0x2C */
        const f64 f3 = rnd_f(ctx, sp + 0x10);
        const f64 f2 = fmuls(pl(ctx, PE0_RAND_SCALE), f3);
        const f64 f1 = lfs(ctx, def + PDEF_SIZE_SPREAD), f0 = lfs(ctx, def + PDEF_SIZE_BASE);
        stfs(ctx, self + PART_SIZE_X, fmadds(ctx, f1, f2, f0));
        stfs(ctx, self + PART_SIZE_Y, lfs(ctx, self + PART_SIZE_X));
    }
    elem_rate(ctx, sp, self, def, 8, 0x18, 0x20, 0x28, pl(ctx, PE0_RAND_SCALE), pl(ctx, PE0_ONE));
    {   /* +0x3C */
        const f64 f3 = rnd_f(ctx, sp + 0x28);
        const f64 f2 = fmuls(pl(ctx, PE0_RAND_SCALE), f3);
        const f64 f1 = lfs(ctx, def + PDEF_SPEED_A_SPREAD), f0 = lfs(ctx, def + PDEF_SPEED_A_BASE);
        stfs(ctx, self + PELEM_VEL_X, fmadds(ctx, f1, f2, f0));
    }
    {   /* +0x40, +0x44 */
        const f64 f4 = rnd_f(ctx, sp + 0x20);
        const f64 f3 = fmuls(pl(ctx, PE0_RAND_SCALE), f4);
        const f64 f2 = lfs(ctx, def + PDEF_SPEED_B_SPREAD), f1 = lfs(ctx, def + PDEF_SPEED_B_BASE);
        const f64 f0 = pl(ctx, PE0_ZERO);
        stfs(ctx, self + PELEM_VEL_Y, fmadds(ctx, f2, f3, f1));
        stfs(ctx, self + PELEM_VEL_Z, f0);
    }
    {   /* rotate the (x, z) pair at +0x3C / +0x44 by a random angle */
        const f64 f3 = rnd_f(ctx, sp + 0x18);
        const f64 f2 = fmuls(pl(ctx, PE0_RAND_SCALE), f3);
        const f64 f1 = fmuls(pl(ctx, PE0_DEG_FULL), f2);
        const f64 f0 = fmuls(pl(ctx, PE0_ANGLE_PER_DEG), f1);
        const u32 ang = ctiwz(ctx, f0, sp + 0x10);
        guest_call(ctx, K_Nj_SinCosA, self + PELEM_VEL_X, self + PELEM_VEL_X, ang);
    }
    {
        const f64 f1 = pl(ctx, PE0_ZERO);
        if (f1 == lfs(ctx, def + PDEF_GRAVITY) && f1 == lfs(ctx, def + PDEF_SPEED_B_BASE) && f1 == lfs(ctx, def + PDEF_SPEED_A_BASE)) {
            g_w16(ctx, self + PART_SPIN, 0);
            stfs(ctx, self + PART_SPEED, f1);
        } else {
            const f64 f3 = rnd_f(ctx, sp + 0x28);
            const f64 f2 = fmuls(pl(ctx, PE0_RAND_SCALE), f3);
            const f64 f1b = fmuls(pl(ctx, PE0_DEG_FULL), f2);
            const f64 f0 = fmuls(pl(ctx, PE0_ANGLE_PER_DEG), f1b);
            const u32 ang = ctiwz(ctx, f0, sp + 0x20);
            g_w16(ctx, self + PART_SPIN, ang);
            const f64 g2 = rnd_f(ctx, sp + 0x18);
            const f64 g1 = pl(ctx, PE0_RAND_SCALE), g0 = pl(ctx, PE0_HALF);
            stfs(ctx, self + PART_SPEED, fmsubs(ctx, g1, g2, g0));
        }
    }
    if (g_u16(ctx, self + PART_FLAGS) & PELEM_FLAG_THUNK_1F) guest_call(ctx, K_Thunk_801960f0, 0x1F);
    ctx->gpr[3] = self;
    port_frame_leave(ctx, 0x40);
}

/* ParticleElem1 fields (named in readability round 3). */
enum {
    PART_ORBIT_ANGLE = 0xE8,   /* s32 orbit angle, seeded random; also the start spin */
    PART_RADIUS = 0xE0,   /* f32 orbit radius, random between def streak W and H */
    PART_ANGLE = 0xEC,   /* s32 spin angle driving the size wobble */
    PART_RISE = 0xE4,   /* f32 vertical offset, starts at a constant */
};

/* PSO3_ParticleElem1_Ctor(this, def, pos, vec, parent, flags, flags2) (original: 0x80039FC4, 271 ins):
 * the mode-1 element: BaseCtor(this, def, parent); vtable 0x80436AD0; the 3 words of `vec` copied to
 * +0x98..+0xA0; +0xD4 / +0xD8 / +0x74 = pos + (def[0x18] / [0x20] / [0x1C] * 0.5-ish scale) * random
 * spread; +0x30 / +0x38 = pos, +0x34 = +0x74; +0x24 (u16) = flags (bit 0x80: +0x95 = 1), +0x26 (u16)
 * = flags2; +0x28 / +0x2C random size; the rate +0x5C; +0x3C / +0x40 / +0xE0 random from def
 * [0x74,0x30] / [0x68,0x34] / [0x64,0x60]; +0xE8 / +0xEC random angles (+0x96 = +0xE8); +0x68
 * random; +0xE4 = a constant. When +0x24 bit 0x2000 is set the thunk 0x801B3D80(0x1F) is called.
 * Returns this. Calls rand() (11 times). */
void port_ParticleElem1_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], def = ctx->gpr[4], pos = ctx->gpr[5], vec = ctx->gpr[6];
    const u32 parent = ctx->gpr[7], flags = ctx->gpr[8], flags2 = ctx->gpr[9];
    const u32 sp = port_frame_enter(ctx, 0x60);
    guest_call(ctx, K_ParticleElem_BaseCtor, self, def, parent);
    g_w32(ctx, self + PELEM_VTABLE, G_GAME_PARTICLE_ALT_VTABLE);
    g_w32(ctx, self + PART_ROT_X, g_u32(ctx, vec));
    g_w32(ctx, self + PART_ROT_Y, g_u32(ctx, vec + 4));
    g_w32(ctx, self + PART_ROT_Z, g_u32(ctx, vec + 8));
    #define SPREAD(dst, at, defo, poso) do {                                                    \
        const f64 f5 = rnd_f(ctx, sp + (at));                                                  \
        const f64 f4 = pl(ctx, PE1_RAND_SCALE), f3 = pl(ctx, PE1_HALF), f2 = pl(ctx, PE1_TWO);            \
        const f64 f1 = fmuls(f2, lfs(ctx, def + (defo)));                                      \
        const f64 f0 = lfs(ctx, pos + (poso));                                                 \
        stfs(ctx, self + (dst), fmadds(ctx, f1, fmsubs(ctx, f4, f5, f3), f0));                 \
    } while (0)
    SPREAD(0xD4, 8, PDEF_JITTER_X, 0);
    SPREAD(0xD8, 0x10, PDEF_JITTER_Z, 8);
    SPREAD(PART_POS_Y, 0x18, PDEF_JITTER_Y, 4);
    #undef SPREAD
    stfs(ctx, self + PELEM_ORIGIN_X, lfs(ctx, pos));
    stfs(ctx, self + PELEM_ORIGIN_Z, lfs(ctx, pos + 8));
    stfs(ctx, self + PELEM_ORIGIN_Y, lfs(ctx, self + PART_POS_Y));
    g_w16(ctx, self + PART_FLAGS, flags);
    if (g_u16(ctx, self + PART_FLAGS) & 0x80) g_w8(ctx, self + PART_MARK, 1);
    g_w16(ctx, self + PART_FOLLOW_ID, flags2);
    {
        const f64 f3 = rnd_f(ctx, sp + 0x18);
        const f64 f2 = fmuls(pl(ctx, PE1_RAND_SCALE), f3);
        const f64 f1 = lfs(ctx, def + PDEF_SIZE_SPREAD), f0 = lfs(ctx, def + PDEF_SIZE_BASE);
        stfs(ctx, self + PART_SIZE_X, fmadds(ctx, f1, f2, f0));
        stfs(ctx, self + PART_SIZE_Y, lfs(ctx, self + PART_SIZE_X));
    }
    elem_rate(ctx, sp, self, def, 0x10, 8, 0x20, 0x28, pl(ctx, PE1_RAND_SCALE), pl(ctx, PE1_ONE));
    #define RANGE(dst, at, d1, d0) do {                                                         \
        const f64 f3 = rnd_f(ctx, sp + (at));                                                  \
        const f64 f2 = fmuls(pl(ctx, PE1_RAND_SCALE), f3);                                             \
        const f64 f1 = lfs(ctx, def + (d1)), f0 = lfs(ctx, def + (d0));                        \
        stfs(ctx, self + (dst), fmadds(ctx, f1, f2, f0));                                      \
    } while (0)
    RANGE(PELEM_VEL_X, 0x28, 0x74, PDEF_SPEED_A_BASE);
    RANGE(PELEM_VEL_Y, 0x20, 0x68, PDEF_SPEED_B_BASE);
    #undef RANGE
    {   /* +0xE8 */
        const f64 f3 = rnd_f(ctx, sp + 0x18);
        const f64 f2 = fmuls(pl(ctx, PE1_RAND_SCALE), f3);
        const f64 f1 = fmuls(pl(ctx, PE1_DEG_FULL), f2);
        const f64 f0 = fmuls(pl(ctx, PE1_ANGLE_PER_DEG), f1);
        g_w32(ctx, self + PART_ORBIT_ANGLE, ctiwz(ctx, f0, sp + 0x10));
    }
    {   /* +0xE0 */
        const f64 f3 = rnd_f(ctx, sp + 8);
        const f64 f2 = fmuls(pl(ctx, PE1_RAND_SCALE), f3);
        const f64 f1 = lfs(ctx, def + PDEF_STREAK_H), f0 = lfs(ctx, def + PDEF_STREAK_W);
        stfs(ctx, self + PART_RADIUS, fmadds(ctx, f1, f2, f0));
    }
    {   /* +0xEC */
        const f64 f3 = rnd_f(ctx, sp + 0x30);
        const f64 f2 = fmuls(pl(ctx, PE1_RAND_SCALE), f3);
        const f64 f1 = fmuls(pl(ctx, PE1_DEG_FULL), f2);
        const f64 f0 = fmuls(pl(ctx, PE1_ANGLE_PER_DEG), f1);
        g_w32(ctx, self + PART_ANGLE, ctiwz(ctx, f0, sp + 0x38));
    }
    g_w16(ctx, self + PART_SPIN, g_u32(ctx, self + PART_ORBIT_ANGLE));
    {   /* +0x68, +0xE4 */
        const f64 f3 = rnd_f(ctx, sp + 0x40);
        const f64 f2 = pl(ctx, PE1_RAND_SCALE), f1 = pl(ctx, PE1_HALF);
        const f64 f0 = pl(ctx, PE1_ZERO);
        stfs(ctx, self + PART_SPEED, fmsubs(ctx, f2, f3, f1));
        stfs(ctx, self + PART_RISE, f0);
    }
    if (g_u16(ctx, self + PART_FLAGS) & PELEM_FLAG_THUNK_1F) guest_call(ctx, K_Thunk_801960f0, 0x1F);
    ctx->gpr[3] = self;
    port_frame_leave(ctx, 0x60);
}

/* PSO3_ParticleElem2_Ctor(this, def, pos, parent, flags, flags2) (original: 0x8003B320, 177 ins): the
 * mode-2 element: BaseCtor(this, def, parent); vtable 0x80436AE8; +0x70 / +0x74 / +0x78 = pos +
 * def[0x18] / [0x1C] / [0x20] * random spread; +0x24 (u16) = flags (bit 0x80: +0x95 = 1), +0x26
 * (u16) = flags2; +0x30..+0x38 = pos; +0x28 (copied to +0x2C) random size; the rate +0x5C
 * (numerator pool r2-0x79D8); +0x68 random; +0x3C / +0x40 / +0x44 = 0.0 (pool r2-0x79D4); the 0x2000
 * thunk. Returns this. Calls rand() (6 times). */
void port_ParticleElem2_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], def = ctx->gpr[4], pos = ctx->gpr[5], parent = ctx->gpr[6];
    const u32 flags = ctx->gpr[7], flags2 = ctx->gpr[8];
    const u32 sp = port_frame_enter(ctx, 0x50);
    guest_call(ctx, K_ParticleElem_BaseCtor, self, def, parent);
    g_w32(ctx, self + PELEM_VTABLE, PELEM_VTABLE_MODE2);
    #define SPREAD2(dst, at, defo, poso) do {                                                   \
        const f64 f4 = rnd_f(ctx, sp + (at));                                                  \
        const f64 f3 = pl(ctx, PE2_RAND_SCALE), f2 = pl(ctx, PE2_HALF);                                  \
        const f64 f1 = lfs(ctx, def + (defo)), f0 = lfs(ctx, pos + (poso));                    \
        stfs(ctx, self + (dst), fmadds(ctx, f1, fmsubs(ctx, f3, f4, f2), f0));                 \
    } while (0)
    SPREAD2(PART_POS_X, 8, PDEF_JITTER_X, 0);
    SPREAD2(PART_POS_Y, 0x10, PDEF_JITTER_Y, 4);
    SPREAD2(PART_POS_Z, 0x18, PDEF_JITTER_Z, 8);
    #undef SPREAD2
    g_w16(ctx, self + PART_FLAGS, flags);
    if (g_u16(ctx, self + PART_FLAGS) & 0x80) g_w8(ctx, self + PART_MARK, 1);
    g_w16(ctx, self + PART_FOLLOW_ID, flags2);
    stfs(ctx, self + PELEM_ORIGIN_X, lfs(ctx, pos));
    stfs(ctx, self + PELEM_ORIGIN_Y, lfs(ctx, pos + 4));
    stfs(ctx, self + PELEM_ORIGIN_Z, lfs(ctx, pos + 8));
    {
        const f64 f3 = rnd_f(ctx, sp + 0x18);
        const f64 f2 = fmuls(pl(ctx, PE2_RAND_SCALE), f3);
        const f64 f1 = lfs(ctx, def + PDEF_SIZE_SPREAD), f0 = lfs(ctx, def + PDEF_SIZE_BASE);
        stfs(ctx, self + PART_SIZE_X, fmadds(ctx, f1, f2, f0));
        stfs(ctx, self + PART_SIZE_Y, lfs(ctx, self + PART_SIZE_X));
    }
    elem_rate(ctx, sp, self, def, 0x10, 8, 0x20, 0x28, pl(ctx, PE2_RAND_SCALE), pl(ctx, PE2_ONE));
    {
        const f64 f4 = rnd_f(ctx, sp + 0x28);
        const f64 f3 = fmuls(pl(ctx, PE2_RAND_SCALE), f4);
        const f64 f2 = lfs(ctx, def + PDEF_SPEED_A_SPREAD), f1 = lfs(ctx, def + PDEF_SPEED_A_BASE);
        const f64 f0 = pl(ctx, PE2_ZERO);
        stfs(ctx, self + PART_SPEED, fmadds(ctx, f2, f3, f1));
        stfs(ctx, self + PELEM_VEL_X, f0); stfs(ctx, self + PELEM_VEL_Y, f0); stfs(ctx, self + PELEM_VEL_Z, f0);
    }
    if (g_u16(ctx, self + PART_FLAGS) & PELEM_FLAG_THUNK_1F) guest_call(ctx, K_Thunk_801960f0, 0x1F);
    ctx->gpr[3] = self;
    port_frame_leave(ctx, 0x50);
}

/* PSO3_ParticleElem_SpawnRegisteredAlt2(this, def, pos, parent) (original: 0x8003B5E4, 168 ins): the same
 * as ParticleElem2_Ctor without the flags: BaseCtor; vtable 0x80436AE8; +0x70 / +0x74 / +0x78 random
 * around pos; +0x30..+0x38 = pos; +0x28 / +0x2C; the rate +0x5C; +0x68; +0x3C..+0x44 = 0.0; the
 * 0x2000 thunk. Returns this. Calls rand() (6 times). */
void port_ParticleElem_SpawnRegisteredAlt2(CPUState* ctx) {
    const u32 self = ctx->gpr[3], def = ctx->gpr[4], pos = ctx->gpr[5], parent = ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0x60);
    guest_call(ctx, K_ParticleElem_BaseCtor, self, def, parent);
    g_w32(ctx, self + PELEM_VTABLE, PELEM_VTABLE_MODE2);
    #define SPREAD3(dst, at, defo, poso) do {                                                   \
        const f64 f4 = rnd_f(ctx, sp + (at));                                                  \
        const f64 f3 = pl(ctx, PE2_RAND_SCALE), f2 = pl(ctx, PE2_HALF);                                  \
        const f64 f1 = lfs(ctx, def + (defo)), f0 = lfs(ctx, pos + (poso));                    \
        stfs(ctx, self + (dst), fmadds(ctx, f1, fmsubs(ctx, f3, f4, f2), f0));                 \
    } while (0)
    SPREAD3(PART_POS_X, 8, PDEF_JITTER_X, 0);
    SPREAD3(PART_POS_Y, 0x10, PDEF_JITTER_Y, 4);
    SPREAD3(PART_POS_Z, 0x18, PDEF_JITTER_Z, 8);
    #undef SPREAD3
    stfs(ctx, self + PELEM_ORIGIN_X, lfs(ctx, pos));
    stfs(ctx, self + PELEM_ORIGIN_Y, lfs(ctx, pos + 4));
    stfs(ctx, self + PELEM_ORIGIN_Z, lfs(ctx, pos + 8));
    {
        const f64 f3 = rnd_f(ctx, sp + 0x20);
        const f64 f2 = fmuls(pl(ctx, PE2_RAND_SCALE), f3);
        const f64 f1 = lfs(ctx, def + PDEF_SIZE_SPREAD), f0 = lfs(ctx, def + PDEF_SIZE_BASE);
        stfs(ctx, self + PART_SIZE_X, fmadds(ctx, f1, f2, f0));
        stfs(ctx, self + PART_SIZE_Y, lfs(ctx, self + PART_SIZE_X));
    }
    elem_rate(ctx, sp, self, def, 0x28, 0x30, 0x38, 0x40, pl(ctx, PE2_RAND_SCALE), pl(ctx, PE2_ONE));
    {
        const f64 f4 = rnd_f(ctx, sp + 0x40);
        const f64 f3 = fmuls(pl(ctx, PE2_RAND_SCALE), f4);
        const f64 f2 = lfs(ctx, def + PDEF_SPEED_A_SPREAD), f1 = lfs(ctx, def + PDEF_SPEED_A_BASE);
        const f64 f0 = pl(ctx, PE2_ZERO);
        stfs(ctx, self + PART_SPEED, fmadds(ctx, f2, f3, f1));
        stfs(ctx, self + PELEM_VEL_X, f0); stfs(ctx, self + PELEM_VEL_Y, f0); stfs(ctx, self + PELEM_VEL_Z, f0);
    }
    if (g_u16(ctx, self + PART_FLAGS) & PELEM_FLAG_THUNK_1F) guest_call(ctx, K_Thunk_801960f0, 0x1F);
    ctx->gpr[3] = self;
    port_frame_leave(ctx, 0x60);
}

/* the pool-allocate-then-construct spawners: ParticlePool_Alloc(size); when it succeeds the
 * constructor with (mem, args...); returns the element or 0 */
/* PSO3_ParticleElem_SpawnMode0(a..f) (original: 0x80037AF4, 28 ins): ParticleElem0_Ctor(mem(0xE0), a..f) */
void port_ParticleElem_SpawnMode0(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4], c = ctx->gpr[5], d = ctx->gpr[6], e = ctx->gpr[7], f = ctx->gpr[8];
    port_frame_enter(ctx, 0x20);
    u32 r = guest_call(ctx, K_ParticlePool_Alloc, 0xE0);
    if (r != 0) r = guest_call(ctx, K_ParticleElem0_Ctor, r, a, b, c, d, e, f);
    ctx->gpr[3] = r;
    port_frame_leave(ctx, 0x20);
}

/* PSO3_ParticleElem_SpawnRegisteredThunk(a, b, c) (original: 0x80037B64, 22 ins): SpawnRegistered(mem(0xE0), a, b, c) */
void port_ParticleElem_SpawnRegisteredThunk(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4], c = ctx->gpr[5];
    port_frame_enter(ctx, 0x20);
    u32 r = guest_call(ctx, K_ParticlePool_Alloc, 0xE0);
    if (r != 0) r = guest_call(ctx, K_ParticleElem_SpawnRegistered, r, a, b, c);
    ctx->gpr[3] = r;
    port_frame_leave(ctx, 0x20);
}

/* PSO3_ParticleElem_SpawnMode1(a..f) (original: 0x80039308, 28 ins): ParticleElem1_Ctor(mem(0xF0), a..f) */
void port_ParticleElem_SpawnMode1(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4], c = ctx->gpr[5], d = ctx->gpr[6], e = ctx->gpr[7], f = ctx->gpr[8];
    port_frame_enter(ctx, 0x20);
    u32 r = guest_call(ctx, K_ParticlePool_Alloc, 0xF0);
    if (r != 0) r = guest_call(ctx, K_ParticleElem1_Ctor, r, a, b, c, d, e, f);
    ctx->gpr[3] = r;
    port_frame_leave(ctx, 0x20);
}

/* PSO3_ParticleElem_SpawnRegisteredAltThunk(a, b, c, d) (original: 0x80039378, 24 ins):
 * SpawnRegisteredAlt(mem(0xF0), a, b, c, d) */
void port_ParticleElem_SpawnRegisteredAltThunk(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4], c = ctx->gpr[5], d = ctx->gpr[6];
    port_frame_enter(ctx, 0x20);
    u32 r = guest_call(ctx, K_ParticlePool_Alloc, 0xF0);
    if (r != 0) r = guest_call(ctx, K_ParticleElem_SpawnRegisteredAlt, r, a, b, c, d);
    ctx->gpr[3] = r;
    port_frame_leave(ctx, 0x20);
}

/* PSO3_ParticleElem_SpawnMode2(a..e) (original: 0x8003A818, 26 ins): ParticleElem2_Ctor(mem(0xD4), a..e) */
void port_ParticleElem_SpawnMode2(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4], c = ctx->gpr[5], d = ctx->gpr[6], e = ctx->gpr[7];
    port_frame_enter(ctx, 0x20);
    u32 r = guest_call(ctx, K_ParticlePool_Alloc, 0xD4);
    if (r != 0) r = guest_call(ctx, K_ParticleElem2_Ctor, r, a, b, c, d, e);
    ctx->gpr[3] = r;
    port_frame_leave(ctx, 0x20);
}

/* PSO3_ParticleElem_SpawnRegisteredAlt2Thunk(a, b, c) (original: 0x8003A880, 22 ins):
 * SpawnRegisteredAlt2(mem(0xD4), a, b, c) */
void port_ParticleElem_SpawnRegisteredAlt2Thunk(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4], c = ctx->gpr[5];
    port_frame_enter(ctx, 0x20);
    u32 r = guest_call(ctx, K_ParticlePool_Alloc, 0xD4);
    if (r != 0) r = guest_call(ctx, K_ParticleElem_SpawnRegisteredAlt2, r, a, b, c);
    ctx->gpr[3] = r;
    port_frame_leave(ctx, 0x20);
}

/* PSO3_ParticleElem_SpawnRegisteredAltThunk_Thunk(a, b, _, d) (original: 0x80034008, 18 ins): the three
 * words at 0x803E7D00 copied to the frame (+8) and SpawnRegisteredAltThunk(a, b, &copy, d). */
void port_ParticleElem_SpawnRegisteredAltThunk_Thunk(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4], d = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 src = PELEM_ZERO_VEC;
    const u32 w0 = g_u32(ctx, src), w1 = g_u32(ctx, src + 4), w2 = g_u32(ctx, src + 8);
    g_w32(ctx, sp + 8, w0); g_w32(ctx, sp + 0xC, w1); g_w32(ctx, sp + 0x10, w2);
    ctx->gpr[3] = guest_call(ctx, K_ParticleElem_SpawnRegisteredAltThunk, a, b, sp + 8, d);
    port_frame_leave(ctx, 0x20);
}
