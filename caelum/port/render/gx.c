/* gx.c - render: 42 port(s), split out of hand_drwb.c, hand_rnda.c, hand_scrb.c, render_draw.c; the original headers are in
 * caelum/port/_split_done/. See port.h for the rules of a port. */

#include "port.h"

#include "layout.h"

/* `lis rX, hi` followed by `addi rY, rX, lo` (both as the disassembly prints them: signed) */
#define LISADDI(hi, lo) ((((u32)(hi) & 0xFFFFu) << 16) + (u32)(s32)(lo))

/* ---- small data (r13) and a few fixed objects ---- */
#include <stdlib.h>

#include <stdio.h>

/* register-level float ops, lanes as the recompiler sets them (single ops: both; fmr / fneg: ps0) */
#define R_LFS(d, a)        set_both(ctx, d, (f64)g_f32(ctx, a))

#define R_STFS(s, a)       st_f32(ctx, a, (f32)ctx->fpr[s])

#define R_FMR(d, s)        (ctx->fpr[d] = ctx->fpr[s])

#define R_FNEG(d, s)       (ctx->fpr[d] = fneg_x(ctx->fpr[s]))

static const u32 K_scrb_Heap_Alloc     = PSO3_Heap_Alloc_80134514;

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

  /* first file (slot 0x44) */
static const u32 K_scrb_Nj_SetLightColor   = PSO3_Nj_SetLightColor_8038DBA8;

  /* (index, r, g, b in f1..f3) */
static const u32 K_scrb_Nj_SetLightVector  = PSO3_Nj_SetLightVector_8038DC78;

  /* (index, x, y, z in f1..f3) */
static const u32 K_scrb_GXInitLightDir     = SDK_GXInitLightDir;

  /* (light obj, x, y, z in f1..f3) */
static const u32 K_scrb_Nj_CalcVector      = PSO3_Nj_CalcVector_80387438;

static const u32 K_scrb_Nj_GetMatrix       = PSO3_Nj_GetMatrix_80386FE8;

static const u32 K_scrb_Nj_Vec3_Length     = PSO3_Nj_Vec3_Length_8038725C;

static const u32 K_scrb_Nj_Vec3_Normalize  = PSO3_Nj_Vec3_Normalize;

static const u32 K_scrb_TLight_EmptyStub   = PSO3_TLightObject_EmptyStub;

static const u32 K_scrb_TLight_ApplyDir    = PSO3_TLightObject_ApplyLightDir;

static const u32 K_scrb_TLight_ApplyColor  = PSO3_TLightObject_ApplyLightColor;

static const u32 K_scrb_TLight_Setup       = PSO3_TLightObject_SetupDirectionalLight;

static const u32 K_scrb_Object_CtorThunk15 = PSO3_Object_CtorThunk15;

static const u32 K_scrb_Object_CtorThunk16 = PSO3_Object_CtorThunk16;

static const u32 K_scrb_LightState         = G_GAME_LIGHT_PARAMS;

  /* the current area light record (see TLIGHT_*) */
static const u32 K_scrb_GxLightObj         = G_NJ_LIGHTS;

/* texture list entry / texture / GX header offsets (as in ninja_state.c); the texture list holder is read like an entry */
enum { TLENTRY_TEXTURE = 8, TEX_GX_HEADER = 0xC, GXHDR_IMAGE = 0x20, EFFIND_TEXLIST = 0x2C /* TEffIndirectCtrl texture list */ };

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

static const u32 K_Nj_CalcVector        = PSO3_Nj_CalcVector_80387438;

   /* (word*, mask): *word &= ~mask */
static const u32 K_Nj_GetMatrix       = PSO3_Nj_GetMatrix_80386FE8;

   /* (kbd, key) */
static const u32 K_Nj_Vec3_Length      = PSO3_Nj_Vec3_Length_8038725C;

   /* (v) -> f1 */
static const u32 K_Nj_Vec3_Normalize   = PSO3_Nj_Vec3_Normalize;

   /* (v) */
static const u32 K_Nj_Func8038DAC0     = 0x8038DAC0u;

static const u32 K_TLightObject_ApplyLightDir   = PSO3_TLightObject_ApplyLightDir;

static const u32 K_TLightObject_ApplyLightColor = PSO3_TLightObject_ApplyLightColor;

static const u32 K_TLightObject_EmptyStub       = PSO3_TLightObject_EmptyStub;

static const u32 K_GXInitLightSpot     = SDK_GXInitLightSpot;

   /* (light, f1 cutoff, spot func) */
static const u32 K_GXInitLightDistAttn = SDK_GXInitLightDistAttn;

   /* (light, f1 dist, f2 brightness, func) */
static const u32 K_Nj_LoadLight        = PSO3_Nj_LoadLight_8038DD3C;

static const u32 K_TexListHolder = G_GX_FB_TEXLIST;

        /* the texture-list pointer holder used by the frame-copy texture */
static const u32 K_ShadowTexList = G_SHADOW_TEX_LIST;

    /* 54 particle texture ids */
static const u32 K_ShadowLightPos    = G_GAME_SHADOW_LIGHT_ORIGIN;

    /* two words (+0 / +4) the same */

/* ---- callee addresses ---- */
static const u32 K_Memset            = 0x8033DC1Cu;

static const u32 K_Global_Set5dae    = PSO3_Global_Set5dae;

    /* (x, y) -> two halfwords at r13-0x5dae / -0x5dac */
static const u32 K_Global_Set7fd0    = PSO3_Global_Set7fd0;

    /* (w, h) -> two halfwords at r13-0x7fd0 / -0x7fce */
static const u32 K_GXSetViewport     = SDK_GXSetViewport;

static const u32 K_GXSetScissor      = SDK_GXSetScissor;

static const u32 K_GXSetScissorBoxOffset = SDK_GXSetScissorBoxOffset;

static const u32 K_FullViewportScissor = PSO3_Gx_SetFullViewportScissor;

static const u32 K_Vec2_Copy         = PSO3_Vec2_Copy_8002AE98;

static const u32 K_DrawFramebufferTexQuad = PSO3_Gx_DrawFramebufferTexQuad;

static const u32 K_Nj_PushMatrix     = PSO3_Nj_PushMatrix_803881B4;

static const u32 K_Nj_PopMatrix      = PSO3_Nj_PopMatrix_80388200;

static const u32 K_Nj_SetTexList     = PSO3_Nj_SetTexList_80388E20;

static const u32 K_GXSetCopyClear    = SDK_GXSetCopyClear;

static const u32 K_GXSetTexCopySrc   = SDK_GXSetTexCopySrc;

static const u32 K_GXSetTexCopyDst   = SDK_GXSetTexCopyDst;

static const u32 K_GXCopyTex         = SDK_GXCopyTex;

static const u32 K_GXPixModeSync     = SDK_GXPixModeSync;

static const u32 K_Pad_IsHeld        = PSO3_Pad_IsHeld;

static const u32 K_Gx_SetTevSwapMode = PSO3_Gx_SetTevSwapMode_Thunk;

static const u32 K_Gx_SetTevSwapAlphaFromRed = PSO3_Gx_SetTevSwapAlphaFromRed_8009EA70;

static const u32 K_DrawSpriteQuadWithTex = PSO3_Nj_DrawSpriteQuadWithTex;

static const u32 K_SplitScreen_IsActive = PSO3_SplitScreen_IsActive_800C64F0;

static const u32 K_GXSetTevOrder     = SDK_GXSetTevOrder;

static const u32 K_GXSetTevOp        = SDK_GXSetTevOp;

static const u32 K_Gx_SetTexCoordGenViaThunk4 = PSO3_Gx_SetTexCoordGenViaThunk4_800316D4;

static const u32 K_Nj_LoadTexNum     = PSO3_Nj_LoadTexNum_80390FF8;

static const u32 K_Nj_SetTexUnit77   = 0x8038AF98u;

    /* (r3 & 0xFF) -> byte 0x77 of a Ninja state block */
static const u32 K_Nj_SetTexUnit78   = 0x8038AFACu;

    /* (r3 & 0xFF) -> byte 0x78 of the same block */
static const u32 K_Camera_GetViewOffsetNorm = PSO3_Camera_GetViewOffsetNorm_8003134C;

static const u32 K_Camera_FovToShadowScale  = PSO3_Camera_FovToShadowScale_80031B20;

static const u32 K_Global_Test5d9e   = PSO3_Global_Test5d9e_8001E1BC;

static const u32 K_MTXLightPerspective = SDK_MTXLightPerspective;

static const u32 K_MTXConcat         = SDK_MTXConcat;

static const u32 K_Nj_LoadTexMtx     = 0x80390FBCu;

    /* (slot) GXLoadTexMtxImm(current matrix, table[slot]) */
static const u32 K_Nj_LoadPosMtx     = 0x80390F84u;

    /* (slot) GXLoadPosMtxImm(current matrix, table[slot]) */
static const u32 K_Shadow_IsEnabled  = PSO3_Shadow_IsEnabled_800320E8;

static const u32 K_Global_Set5cd0One = PSO3_Global_Set5cd0One;

static const u32 K_Gx_ResetFullScreenView = PSO3_Gx_ResetFullScreenView_8001E7A8;

static const u32 K_Nj_Vec3_LengthSq  = PSO3_Nj_Vec3_LengthSq_80387384;

static const u32 K_MTXFrustum        = SDK_MTXFrustum;

static const u32 K_GXSetProjection   = SDK_GXSetProjection;

static const u32 K_Nj_SetLightAmbient = PSO3_Nj_SetLightAmbient_8038DA0C;

static const u32 K_Nj_LightEnable    = 0x8038DAC0u;

static const u32 K_Nj_Unknown391200  = 0x80391200u;

    /* no arguments; advances the Ninja matrix stack top by 0x30 */
static const u32 K_Nj_Translate3     = 0x80390EA8u;

    /* (f1, f2, f3) translation of the current matrix */
static const u32 K_Nj_RotateAngle    = 0x80390F2Cu;

    /* (angle) */
static const u32 K_Nj_SetUnknown3198 = 0x8038BD3Cu;

static const u32 K_Nj_SetTextureInfo = PSO3_Nj_SetTextureInfo;

static const u32 K_Nj_SetTextureName = PSO3_Nj_SetTextureName;

static const u32 K_Nj_RegisterTexture = 0x8038C3ACu;

static const u32 K_Gfx_CreateFrameCopyTex = PSO3_Gfx_CreateFrameCopyTex;

/* the 640 x 480 frame, in pixels */
enum { SCREEN_PX_W = 0x280, SCREEN_PX_H = 0x1E0 };

/* GXSetCopyClear z value: 24-bit maximum */
#define COPY_CLEAR_Z 0x00FFFFFFu

/* ---- constant-pool floats (GUEST_R2 - offset), by meaning; the value is in the comment ---- */
enum {
    /* viewport / split-screen cell sizes */
    CP_ZERO_A = 0x7E40,          /* f32 0.0: viewport origin and near depth */
    CP_ONE_A = 0x7E3C,           /* f32 1.0: viewport far depth */
    CP_SCREEN_W = 0x7E38,        /* f32 640.0 */
    CP_SCREEN_H = 0x7E34,        /* f32 480.0 */
    CP_CELL_W = 0x7E30,          /* f32 320.0: width of a quarter cell */
    CP_CELL_H = 0x7E2C,          /* f32 240.0: height of a quarter cell */
    /* directional light */
    CP_LIGHT_ZERO = 0x6EA0,      /* f32 0.0: a direction of this length is left unnormalised */
    CP_LIGHT_SPOT_CUTOFF = 0x6E9C, /* f32 180.0 */
    CP_LIGHT_ATTN_DIST = 0x6E98, /* f32 100000000.0 */
    CP_LIGHT_ATTN_BRIGHT = 0x6E94, /* f32 0.9 */
    /* frame-copy quad and capture */
    CP_QUAD_POS_X = 0x7CB4,      /* f32 192.0: default quad position */
    CP_QUAD_POS_Y = 0x7CB0,      /* f32 144.0 */
    CP_QUAD_SIZE_W = 0x7CAC,     /* f32 345.6 */
    CP_QUAD_SIZE_H = 0x7CA8,     /* f32 259.2 */
    CP_CAP_POS_X = 0x7B48,       /* f32 192.0: default capture position */
    CP_CAP_POS_Y = 0x7B20,       /* f32 144.0 */
    CP_CAP_HALF_W = 0x7B28,      /* f32 128.0: half the 256-wide capture */
    CP_CAP_HALF_H = 0x7B24,      /* f32 96.0: half the 192-high capture */
    CP_CLEAR_A = 0x1CD0,         /* clear colour used by mode 0 of the capture */
    /* shadow */
    CP_256 = 0x7B40,             /* f32 256.0 */
    CP_HALF = 0x7B2C,            /* f32 0.5 */
    CP_NEG_HALF = 0x7AF8,        /* f32 -0.5 */
    CP_ZERO_B = 0x7B38,          /* f32 0.0 */
    CP_ONE_B = 0x7B30,           /* f32 1.0 */
    CP_SHADOW_REACH = 0x7AD4,    /* f32 0.4: the light sits 0.4 * 256 along the view direction */
    CP_FRUSTUM_RIGHT = 0x7AF0,   /* f32 2.1 */
    CP_FRUSTUM_LEFT = 0x7AEC,    /* f32 -2.1 */
    CP_FRUSTUM_NEAR = 0x7AE8,    /* f32 500.0 */
    CP_FRUSTUM_FAR = 0x7AD0,     /* f32 20000.0 */
    CP_SHADOW_CAM_Z = 0x7AF4,    /* f32 -15000.0: the shadow camera's distance */
    /* scissor from a rectangle */
    CP_SCISSOR_SCALE = 0x6814,   /* f32 32.0 */
    CP_ONE_C = 0x6810,           /* f32 1.0 */
    CP_MAX_H = 0x680C,           /* f32 480.0 */
    CP_MAX_W = 0x6808,           /* f32 640.0 */
    CP_OFS_A_BASE = 0x6800,      /* f32 240.0 */
    CP_OFS_B_BASE = 0x6804,      /* f32 320.0 */
    CP_ZERO_C = 0x67FC,          /* f32 0.0 */
    /* colours */
    CP_255 = 0x41B0,             /* f32 255.0 */
    CP_ONE_D = 0x41B4,           /* f32 1.0 */
    /* indirect texture warp */
    CP_ZERO_D = 0x535C,          /* f32 0.0 */
    CP_HALF_D = 0x5360,          /* f32 0.5 */
    CP_CLEAR_B = 0x1CCC,         /* clear colour used by mode 1 of the capture */
    CP_CLEAR_C = 0x1CD8,         /* clear colour used by the plain frame copy */
};

/* light object (TLightObject, vtable 0x80446944) fields */
enum { TLOBJ_VTABLE = 0x18, TLOBJ_MATRIX = 0x1C };

/* the game camera object (G_GAME_CAMERA_OBJ): eye and target positions (3 floats each) */
enum { GCAM_EYE = 0x178, GCAM_EYE_Y = 0x17C, GCAM_EYE_Z = 0x180, GCAM_TARGET = 0x184, GCAM_TARGET_Y = 0x188, GCAM_TARGET_Z = 0x18C };

/* the GX light state record at LISADDI(-0x7fb6, -0x5540): the direction vector sits at +0xC */
enum { LSTATE_DIR_X = 0x0C, LSTATE_DIR_Y = 0x10, LSTATE_DIR_Z = 0x14 };

/* a mesh with UV arrays: count, array pairs, running UV offset */
enum { MESH_UV_COUNT = 4, MESH_UV_PAIRS = 8, MESH_UV_OFS_U = 0x10, MESH_UV_OFS_V = 0x12 };
/* a UV array header: +2 u16 length, +8 destination */
enum { UVHDR_LENGTH = 2, UVHDR_DEST = 8 };

/* set both lanes of an FPR, as the recompiled lfs does */
static void scrb_setf(CPUState* ctx, u32 r, float v) { ctx->fpr[r] = (f64)v; ctx->ps1[r] = (f64)v; }

/* ---- float helpers: the recompiler's own semantics, on register values (doubles) ---- */
static f64 pl(CPUState* c, u32 off) { return (f64)g_f32(c, GUEST_R2 - off); }

       /* lfs fD, -off(r2) */
static f64 lfs(CPUState* c, u32 a) { return (f64)g_f32(c, a); }

static void stfs(CPUState* c, u32 a, f64 v) { union { f32 f; u32 u; } x; x.f = (f32)v; g_w32(c, a, x.u); }

static void setf(CPUState* c, u32 r, f64 v) { c->fpr[r] = v; c->ps1[r] = v; }

static f64 fsubs(f64 a, f64 b) { return (f64)(f32)(a - b); }

static f64 fmuls(f64 a, f64 b) { return (f64)(f32)(a * b); }

static f64 fmadds(CPUState* c, f64 a, f64 m, f64 b) {          /* a * m + b, one rounding */
    f64 r = 0;
    if (!ppc_fma(c, a, m, b, true, false, false, &r)) r = (f64)(f32)(a * m + b);
    return r;
}

/* a signed int through the magic double: the two words (0x43300000, v ^ 0x80000000) go to `at`, the
 * result is fsubs(that double, 2^52 + 2^31) = the int as a single */
static f64 bias_s(CPUState* c, u32 at, u32 v) {
    g_w32(c, at, 0x43300000u); g_w32(c, at + 4, v ^ 0x80000000u);
    return (f64)(f32)(f64)(s32)v;
}

/* fctiwz f, v then stfd f, at(r1): the 64-bit result goes to `at`; returns its low word (lwz at+4) */
static u32 ctiwz(CPUState* c, f64 v, u32 at) {
    union { f64 d; u64 u; } o; o.d = v;
    u64 r = o.u;
    if (!ppc_fctiw(c, v, true, &r)) port_branch("rnda: float conversion refused");
    g_w32(c, at, (u32)(r >> 32)); g_w32(c, at + 4, (u32)r);
    return (u32)r;
}

/* the viewport from the four screen-rect halfwords (x r13-0x5dae, y -0x5dac, w -0x7fd0, h -0x7fce):
 * GXSetViewport(x, y, w, h, 0.0, 1.0). xo/yo/wo/ho are the frame offsets of the magic-double hi
 * words the original used for each of the four ints. */
static void viewport_from_rect(CPUState* ctx, u32 sp, u32 xo, u32 yo, u32 wo, u32 ho) {
    const u32 x = (u32)g_s16(ctx, SMALL_DATA(-0x5dae)), y = (u32)g_s16(ctx, SMALL_DATA(-0x5dac));
    const u32 w = (u32)g_s16(ctx, G_SCREEN_WIDTH_S16), h = (u32)g_s16(ctx, G_SCREEN_HEIGHT_S16);
    const f64 f1 = bias_s(ctx, sp + xo, x), f2 = bias_s(ctx, sp + yo, y);
    const f64 f3 = bias_s(ctx, sp + wo, w), f4 = bias_s(ctx, sp + ho, h);
    const f64 f5 = pl(ctx, CP_ZERO_A), f6 = pl(ctx, CP_ONE_A);
    setf(ctx, 1, f1); setf(ctx, 2, f2); setf(ctx, 3, f3); setf(ctx, 4, f4); setf(ctx, 5, f5); setf(ctx, 6, f6);
    guest_call(ctx, K_GXSetViewport);
}

/* GXSetScissor(x, y, w, h) from the same four halfwords */
static void scissor_from_rect(CPUState* ctx) {
    const u32 x = (u32)g_s16(ctx, SMALL_DATA(-0x5dae)), y = (u32)g_s16(ctx, SMALL_DATA(-0x5dac));
    const u32 w = (u32)g_s16(ctx, G_SCREEN_WIDTH_S16), h = (u32)g_s16(ctx, G_SCREEN_HEIGHT_S16);
    guest_call(ctx, K_GXSetScissor, x, y, w, h);
}

/* the split-screen cell of side `side` (0 = left, 1 = right; the arithmetic is the original's:
 * x = trunc(320 * (side % 2)), y = trunc(240 * (side / 2)), C remainder / quotient) - the rect is
 * (x, y) and 320 x 240. rem_hi / half_hi are the magic-word frame offsets, out_a / out_b the
 * fctiwz result slots. */
static void split_cell(CPUState* ctx, u32 sp, s32 side, u32 rem_hi, u32 half_hi, u32 out_a, u32 out_b) {
    const s32 rem = side % 2, half = side / 2;
    f64 f2 = bias_s(ctx, sp + rem_hi, (u32)rem);
    f64 f0 = bias_s(ctx, sp + half_hi, (u32)half);
    f2 = fmuls(pl(ctx, CP_CELL_W), f2);
    f0 = fmuls(pl(ctx, CP_CELL_H), f0);
    const u32 x = ctiwz(ctx, f2, sp + out_a);
    const u32 y = ctiwz(ctx, f0, sp + out_b);
    guest_call(ctx, K_Global_Set5dae, x, y);
}

/* stack slots of port_Gx_CaptureFramebufferToTexture: the clear colours (mode 0 / mode 1), the source
 * position Vec2 and the two fctiwz results (left, top) */
enum { CAPT_CLEAR1 = 8, CAPT_CLEAR0 = 0xC, CAPT_SRC = 0x10, CAPT_SRC_Y = 0x14, CAPT_CVT_X = 0x28, CAPT_CVT_Y = 0x30 };

/* the capture texture is 256 x 192 */
enum { CAPT_TEX_W = 0x100, CAPT_TEX_H = 0xC0 };

/* stack slots of capture_tail: the quad position and size Vec2 */
enum { CAPTAIL_SIZE = 0x18, CAPTAIL_SIZE_Y = 0x1C, CAPTAIL_POS = 0x20, CAPTAIL_POS_Y = 0x24 };

/* pad button mask checked while drawing the captured quad */
enum { CAPTAIL_PAD_MASK = 0x100 };

/* PSO3_Gx_CaptureFramebufferToTexture(mode, pos) (original: 0x8003105C, 188 ins): the debug / effect
 * capture of the frame into the 256 x 192 frame-copy texture. GXSetCopyClear first; then, for mode
 * 0, the region at (pos - (128, 96)) or (192, 144) is copied to the texture, the copy drawn back
 * through Gx_DrawFramebufferTexQuad (swap table 0 and alpha-from-red while pad mask 0x100 of the
 * pad block at 0x804A2BD8 is held) and Nj_DrawSpriteQuadWithTex, and the region (0xC0, 0x90) copied
 * again; mode 1 copies the whole 640 x 480 frame first. Other modes do nothing after the clear
 * colour. Host effects: GX copy-clear / copy commands, texture copies, FIFO writes. */
static void capture_tail(CPUState* ctx, u32 sp, u32 quad_flag) {
    const u32 r31 = G_BATTLE_SEAT_TABLE + 0x110u;
    const f64 f2 = pl(ctx, CP_CAP_POS_X), f1 = pl(ctx, CP_CAP_POS_Y), f0 = pl(ctx, CP_256);
    /* the quad at (192, 144), size (192, 144) from the pool */
    stfs(ctx, sp + CAPTAIL_POS, f2); stfs(ctx, sp + CAPTAIL_POS_Y, f1); stfs(ctx, sp + CAPTAIL_SIZE, f0); stfs(ctx, sp + CAPTAIL_SIZE_Y, f2);
    if (guest_call(ctx, K_Pad_IsHeld, r31, CAPTAIL_PAD_MASK) != 0) guest_call(ctx, K_Gx_SetTevSwapMode, 0);
    /* draw the captured frame back as a quad (swap table 0 while the pad button is held) */
    guest_call(ctx, K_DrawFramebufferTexQuad, (u32)-1, sp + CAPTAIL_POS, sp + CAPTAIL_SIZE, quad_flag);
    if (guest_call(ctx, K_Pad_IsHeld, r31, CAPTAIL_PAD_MASK) != 0) guest_call(ctx, K_Gx_SetTevSwapAlphaFromRed);
    guest_call(ctx, K_DrawSpriteQuadWithTex);
    /* copy the (0xC0, 0x90) region again into the texture */
    guest_call(ctx, K_GXSetTexCopySrc, 0xC0, 0x90, CAPT_TEX_W, CAPT_TEX_H);
    guest_call(ctx, K_GXSetTexCopyDst, CAPT_TEX_W, CAPT_TEX_H, 4, 0);
    {
        u32 t = g_u32(ctx, K_TexListHolder);
        t = g_u32(ctx, t + TLENTRY_TEXTURE); t = g_u32(ctx, t + TEX_GX_HEADER); t = g_u32(ctx, t + GXHDR_IMAGE);
        guest_call(ctx, K_GXCopyTex, t, 1);
    }
    guest_call(ctx, K_GXPixModeSync);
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

/* ---- full-screen overlays, the flipped sprite quad, the scissor from a
 * rectangle, the RGBA colour strip, the frame copy, the Ninja state record ---- */

static f32 pool(CPUState* ctx, u32 off) { return g_f32(ctx, GUEST_R2 - off); }

static void set_both(CPUState* ctx, u32 r, f64 v) { ctx->fpr[r] = v; ctx->ps1[r] = v; }

static void st_f32(CPUState* ctx, u32 a, f32 v) { union { f32 f; u32 u; } x = { v }; mem_write32(ctx, a, x.u); }

/* stmw rN..r31 at `at` - the saves, and the values the callees see set by the caller */
static void stmw(CPUState* ctx, u32 at, u32 lo, u32* s) { for (u32 r = lo; r <= 31; r++) { mem_write32(ctx, at + (r - lo) * 4, ctx->gpr[r]); s[r - lo] = ctx->gpr[r]; } }

static void lmw(CPUState* ctx, u32 lo, const u32* s) { for (u32 r = lo; r <= 31; r++) ctx->gpr[r] = s[r - lo]; }

/* the fsubs / fmuls / fadds of the recompiler: the double result rounded to single */
static f32 fs(f64 a, f64 b) { return (f32)(a - b); }

static f32 fm(f64 a, f64 b) { return (f32)(a * b); }

static f32 fa(f64 a, f64 b) { return (f32)(a + b); }

/* ---- scene light, card draw state, motion shadow, camera / node points,
 * screen border quads ---- */

static void lfs_at(CPUState* ctx, u32 r, u32 a) { set_both(ctx, r, g_f32(ctx, a)); }

/* ---- the equipped item's model draw, the 2D animation timeline ---- */

static f32 fd(f64 a, f64 b) { return (f32)(a / b); }

/* ---- the animation-element tracks and transform, element lookups, the colour lerp ---- */

/* fmadds through the recompiler's own fused multiply-add (single rounding, as the original) */
static f64 fmadds_x(CPUState* ctx, f64 a, f64 c, f64 b) {
    f64 r = 0;
    if (!ppc_fma(ctx, a, c, b, true, false, false, &r)) r = (f64)(f32)(a * c + b);
    return r;
}

static f64 fneg_x(f64 v) { union { f64 d; u64 u; } x = { v }; x.u ^= 0x8000000000000000ull; return x.d; }

/* PSO3_Gx_SetTexCoordGenViaThunk5 / 4 (original: 0x80251D5C / 0x800316D4): GXSetTexCoordGen2 with
 * the four arguments passed on, no normalisation (0) and the identity post-matrix (0x7D) */
static void texgen_thunk(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_GXSetTexCoordGen, ctx->gpr[3], ctx->gpr[4], ctx->gpr[5], ctx->gpr[6], 0, 0x7D);
    port_frame_leave(ctx, 0x10);
}

/* ---- mesh UV scroll, card draw callbacks, Ae-frame highlight and position ---- */

/* the original's byte wrap of a UV offset: (low byte << 24, less the sign) rotated left by 8, plus
 * the sign, as an s16 */
static s32 uv_offset_wrap(u32 v) {
    const u32 a = (u32)(s32)(s16)v, sign = a >> 31;
    u32 t = ((a & 0xFF) << 24) - sign;
    t = (t << 8) | (t >> 24);
    return (s32)(s16)(t + sign);
}

/* PSO3_TLightObject_ApplyLightColor (original: 0x8008E2B0, 14 instructions).
 * Sets Nj light 0's colour from the light record's colour floats. */
void port_TLightObject_ApplyLightColor(CPUState* ctx) {
    scrb_setf(ctx, 1, g_f32(ctx, K_scrb_LightState + TLIGHT_COLOR));
    scrb_setf(ctx, 2, g_f32(ctx, K_scrb_LightState + TLIGHT_COLOR + 4));
    scrb_setf(ctx, 3, g_f32(ctx, K_scrb_LightState + TLIGHT_COLOR + 8));
    guest_call(ctx, K_scrb_Nj_SetLightColor, 0);
}

/* PSO3_TLightObject_ApplyLightDir (original: 0x8008E2E8, 22 instructions).
 * Sets Nj light 0's direction and the GX light object's direction from the record's direction. */
void port_TLightObject_ApplyLightDir(CPUState* ctx) {
    const u32 d = K_scrb_LightState + TLIGHT_DIR2;
    scrb_setf(ctx, 1, g_f32(ctx, d));
    scrb_setf(ctx, 2, g_f32(ctx, d + 4));
    scrb_setf(ctx, 3, g_f32(ctx, d + 8));
    guest_call(ctx, K_scrb_Nj_SetLightVector, 0);
    scrb_setf(ctx, 1, g_f32(ctx, d));
    scrb_setf(ctx, 2, g_f32(ctx, d + 4));
    scrb_setf(ctx, 3, g_f32(ctx, d + 8));
    guest_call(ctx, K_scrb_GXInitLightDir, K_scrb_GxLightObj);
}

/* PSO3_TLightObject_SetupDirectionalLight (original: 0x8008E344, 29 instructions).
 * Constructs the light object r3 (vtable 0x80446944), has Nj compute the light vector from the
 * record, applies direction and colour, registers it in SMALL_DATA(-0x59F0) and reads its matrix (+0x1C).
 * Result r3 = this. */
void port_TLightObject_SetupDirectionalLight(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    /* base constructor, then the light vtable */
    guest_call(ctx, K_scrb_Object_CtorThunk15, self);
    g_w32(ctx, self + TLOBJ_VTABLE, G_VTABLE_TLIGHTOBJECT);
    /* light vector from the record, then direction / colour into Nj and GX */
    guest_call(ctx, K_scrb_Nj_CalcVector, 0, K_scrb_LightState, K_scrb_LightState + TLIGHT_DIR2);
    guest_call(ctx, K_scrb_TLight_EmptyStub, self);
    guest_call(ctx, K_scrb_TLight_ApplyDir, self);
    guest_call(ctx, K_scrb_TLight_ApplyColor, self);
    /* register this light, read its matrix */
    g_w32(ctx, G_DIRECTIONAL_LIGHT_OBJECT, self);
    guest_call(ctx, K_scrb_Nj_GetMatrix, self + TLOBJ_MATRIX);
    ctx->gpr[3] = self;
}

/* PSO3_Light_SetAreaLight (original: 0x8008E3B8, 67 instructions, frame 0x20).
 * Installs an area light from the source record r3: copies its direction (normalised unless its
 * length is exactly 0.0) and the colour / auxiliary float triples into the light state record, then
 * creates the directional light object (0x4C bytes) and a second 0x1C-byte object under the
 * parent at SMALL_DATA(-0x5068). Args: r3 = source record. */
void port_Light_SetAreaLight(CPUState* ctx) {
    const u32 src = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 v = sp + 8;
    /* copy the source direction to a local vector */
    g_w32(ctx, v, g_u32(ctx, src));
    g_w32(ctx, v + 4, g_u32(ctx, src + 4));
    g_w32(ctx, v + 8, g_u32(ctx, src + 8));
    /* normalise it unless its length is exactly 0.0 */
    guest_call(ctx, K_scrb_Nj_Vec3_Length, v);
    if (g_f32(ctx, GUEST_R2 - CP_LIGHT_ZERO) != (float)ctx->fpr[1])
        guest_call(ctx, K_scrb_Nj_Vec3_Normalize, v);
    /* direction, then the colour / auxiliary triples, into the light state record */
    const u32 L = K_scrb_LightState;
    g_w32(ctx, L + 0, g_u32(ctx, v));
    g_w32(ctx, L + 4, g_u32(ctx, v + 4));
    g_w32(ctx, L + 8, g_u32(ctx, v + 8));
    static const u8 copy_offsets[] = { 0x18, 0x1C, 0x20, 0x28, 0x2C, 0x30, 0x38, 0x3C, 0x40, 0x0C, 0x10, 0x14 };
    for (u32 i = 0; i < sizeof copy_offsets; i++)
        g_w32(ctx, L + copy_offsets[i], g_u32(ctx, src + copy_offsets[i]));
    /* the directional light object (0x4C bytes), then a 0x1C-byte companion object */
    u32 obj = guest_call(ctx, K_scrb_Heap_Alloc, 0x4C);
    if (obj != 0) guest_call(ctx, K_scrb_TLight_Setup, obj, g_u32(ctx, G_SD_TASK_PARENT_5068));
    obj = guest_call(ctx, K_scrb_Heap_Alloc, 0x1C);
    if (obj != 0) guest_call(ctx, K_scrb_Object_CtorThunk16, obj, g_u32(ctx, G_SD_TASK_PARENT_5068));
    port_frame_leave(ctx, 0x20);
}

/* PSO3_TLightObject_Render(this) (original: 0x8008E1BC, 61 ins): loads the object's matrix (+0x1C),
 * transforms the light direction word group at 0x803E... (LISADDI(-0x7fb6,-0x5540) + 0xC) by it,
 * normalises the three floats (base +0xC, +0x10, +0x14) unless the length is the constant, writes
 * them back, calls Nj func 0x8038DAC0(0, 1), ApplyLightDir / ApplyLightColor / EmptyStub, sets the
 * GX light spot (cutoff constant, func 1) and distance attenuation (func 0) of the light at
 * LISADDI(-0x7fac,-0x2c28) and loads light 0.  Writes the GX light state. */
void port_TLightObject_Render(CPUState* ctx) {
    enum { FRAME = 0x30, V = 8 };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    const u32 base = LISADDI(-0x7fb6, -0x5540);
    const u32 dirp = base + LSTATE_DIR_X;
    /* the object's matrix transforms the light direction */
    guest_call(ctx, K_Nj_GetMatrix, self + TLOBJ_MATRIX);
    guest_call(ctx, K_Nj_CalcVector, 0, base, dirp);
    /* copy the three floats to a local and normalise unless the length is 0.0 */
    stfs(ctx, sp + V, lfs(ctx, dirp));
    stfs(ctx, sp + V + 4, lfs(ctx, base + LSTATE_DIR_Y));
    stfs(ctx, sp + V + 8, lfs(ctx, base + LSTATE_DIR_Z));
    guest_call(ctx, K_Nj_Vec3_Length, sp + V);
    if (!(ctx->fpr[1] == pl(ctx, CP_LIGHT_ZERO))) guest_call(ctx, K_Nj_Vec3_Normalize, sp + V);
    /* write the result back */
    stfs(ctx, dirp, lfs(ctx, sp + V));
    stfs(ctx, base + LSTATE_DIR_Y, lfs(ctx, sp + V + 4));
    stfs(ctx, base + LSTATE_DIR_Z, lfs(ctx, sp + V + 8));
    /* apply to Nj, then the GX spot cone and distance attenuation of the light */
    guest_call(ctx, K_Nj_Func8038DAC0, 0, 1);
    guest_call(ctx, K_TLightObject_ApplyLightDir, self);
    guest_call(ctx, K_TLightObject_ApplyLightColor, self);
    guest_call(ctx, K_TLightObject_EmptyStub, self);
    const u32 light = LISADDI(-0x7fac, -0x2c28);
    setf(ctx, 1, pl(ctx, CP_LIGHT_SPOT_CUTOFF));
    guest_call(ctx, K_GXInitLightSpot, light, 1);
    setf(ctx, 1, pl(ctx, CP_LIGHT_ATTN_DIST));
    setf(ctx, 2, pl(ctx, CP_LIGHT_ATTN_BRIGHT));
    guest_call(ctx, K_GXInitLightDistAttn, light, 0);
    guest_call(ctx, K_Nj_LoadLight, 0);
    port_frame_leave(ctx, FRAME);
}

/* =====================================================================================
 *  GX: init, viewport, scissor, framebuffer copies
 * ===================================================================================== */

/* PSO3_Gx_Init(dst, byte, n) (original: 0x8000C358, 12 ins; in fact a memset wrapper): the game's
 * memset (0x8033DC1C) called and the destination returned. */
void port_Gx_Init(CPUState* ctx) {
    const u32 dst = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, K_Memset, dst, ctx->gpr[4], ctx->gpr[5]);
    ctx->gpr[3] = dst;
    port_frame_leave(ctx, 0x10);
}

/* PSO3_Gx_SetFullViewportScissor() (original: 0x8001E1D4, 51 ins): the screen rect = (0, 0, 640, 480);
 * viewport and scissor set to it, the scissor box offset to (0, 0). Draws nothing; GX state only. */
void port_Gx_SetFullViewportScissor(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x30);
    /* the screen rect: origin (0, 0), size 640 x 480 */
    guest_call(ctx, K_Global_Set5dae, 0, 0);
    guest_call(ctx, K_Global_Set7fd0, SCREEN_PX_W, SCREEN_PX_H);
    /* viewport and scissor from it; the box offset to (0, 0) */
    viewport_from_rect(ctx, sp, 8, 0x10, 0x18, 0x20);
    scissor_from_rect(ctx);
    ctx->gpr[3] = guest_call(ctx, K_GXSetScissorBoxOffset, 0, 0);
    port_frame_leave(ctx, 0x30);
}

/* PSO3_Gx_SetSplitViewport(layout, side) (original: 0x8001E2B8, 203 ins): layout 2 = top-down
 * (viewport 640 x 240 at y 0, the scissor and box offset for the upper (side 0) or lower half),
 * 3 = quarter cells (side 2 = the fixed (160, 240) cell), 4 = quarter cells by side, anything else
 * (and 1) = the full screen. GX state only. */
void port_Gx_SetSplitViewport(CPUState* ctx) {
    const s32 layout = (s32)ctx->gpr[3];
    const s32 side = (s32)ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x50);
    if (layout == 2) {
        /* top-down: a 640 x 240 rect at y 0 */
        guest_call(ctx, K_Global_Set5dae, 0, 0);
        guest_call(ctx, K_Global_Set7fd0, 0x280, 0xF0);
        const f64 f1 = pl(ctx, CP_ZERO_A);
        setf(ctx, 1, f1); setf(ctx, 2, f1); setf(ctx, 3, pl(ctx, CP_SCREEN_W)); setf(ctx, 4, pl(ctx, CP_SCREEN_H));
        setf(ctx, 5, f1); setf(ctx, 6, pl(ctx, CP_ONE_A));
        guest_call(ctx, K_GXSetViewport);
        if (side == 0) {
            guest_call(ctx, K_GXSetScissor, 0, 0x6A, 0x280, 0xF0);
            guest_call(ctx, K_GXSetScissorBoxOffset, 0, 0x6A);
        } else {
            guest_call(ctx, K_GXSetScissor, 0, 0x74, 0x280, 0xF0);
            guest_call(ctx, K_GXSetScissorBoxOffset, 0, (u32)-0x7C);
        }
    } else if (layout == 3) {
        /* quarter cells: side 2 is the fixed (160, 240) cell, otherwise from the side number */
        if (side == 2) {
            guest_call(ctx, K_Global_Set5dae, 0xA0, 0xF0);
            guest_call(ctx, K_Global_Set7fd0, 0x140, 0xF0);
        } else {
            split_cell(ctx, sp, side, 8, 0x18, 0x10, 0x20);
            guest_call(ctx, K_Global_Set7fd0, 0x140, 0xF0);
        }
        viewport_from_rect(ctx, sp, 0x20, 0x18, 0x10, 8);
        scissor_from_rect(ctx);
    } else if (layout == 4) {
        /* quarter cells by side */
        split_cell(ctx, sp, side, 0x20, 0x10, 0x18, 8);
        guest_call(ctx, K_Global_Set7fd0, 0x140, 0xF0);
        viewport_from_rect(ctx, sp, 0x28, 0x30, 0x38, 0x40);
        scissor_from_rect(ctx);
    } else {
        /* anything else: the full screen */
        guest_call(ctx, K_FullViewportScissor);
    }
    port_frame_leave(ctx, 0x50);
}

/* stack slots of port_Gx_DrawFramebufferTexQuadWithCopy: position and size Vec2 */
enum { DFQ_SIZE = 8, DFQ_SIZE_Y = 0xC, DFQ_POS = 0x10, DFQ_POS_Y = 0x14 };

/* PSO3_Gx_DrawFramebufferTexQuadWithCopy(pos) (original: 0x8002AE30, 26 ins): Gx_DrawFramebufferTexQuad(
 * -1, pos or (192, 144), (345.6, 259.2), 1); pos (a Vec2 pointer) may be 0. Draws (GX FIFO). */
void port_Gx_DrawFramebufferTexQuadWithCopy(CPUState* ctx) {
    const u32 pos = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    /* the position: default (192, 144) or a copy of the caller's Vec2 */
    if (pos == 0) {
        const f64 f1 = pl(ctx, CP_QUAD_POS_X), f0 = pl(ctx, CP_QUAD_POS_Y);
        stfs(ctx, sp + DFQ_POS, f1); stfs(ctx, sp + DFQ_POS_Y, f0);
    } else {
        guest_call(ctx, K_Vec2_Copy, sp + DFQ_POS, pos);
    }
    /* the size (345.6, 259.2), then draw */
    const f64 f1 = pl(ctx, CP_QUAD_SIZE_W), f0 = pl(ctx, CP_QUAD_SIZE_H);
    stfs(ctx, sp + DFQ_SIZE, f1); stfs(ctx, sp + DFQ_SIZE_Y, f0);
    ctx->gpr[3] = guest_call(ctx, K_DrawFramebufferTexQuad, (u32)-1, sp + DFQ_POS, sp + DFQ_SIZE, 1);
    port_frame_leave(ctx, 0x20);
}


void port_Gx_CaptureFramebufferToTexture(CPUState* ctx) {
    const s32 mode = (s32)ctx->gpr[3];
    const u32 pos = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x40);
    g_w32(ctx, sp + CAPT_CLEAR0, g_u32(ctx, GUEST_R2 - CP_CLEAR_A));
    guest_call(ctx, K_GXSetCopyClear, sp + CAPT_CLEAR0, COPY_CLEAR_Z);
    if (mode == 0) {
        /* source corner: the caller's position less (128, 96), else (192, 144) */
        if (pos != 0) {
            guest_call(ctx, K_Vec2_Copy, sp + CAPT_SRC, pos);
            const f64 f3 = lfs(ctx, sp + CAPT_SRC), f1 = lfs(ctx, sp + CAPT_SRC_Y);
            const f64 f2 = fsubs(f3, pl(ctx, CP_CAP_HALF_W)), f0 = fsubs(f1, pl(ctx, CP_CAP_HALF_H));
            stfs(ctx, sp + CAPT_SRC, f2); stfs(ctx, sp + CAPT_SRC_Y, f0);
        } else {
            const f64 f1 = pl(ctx, CP_CAP_POS_X), f0 = pl(ctx, CP_CAP_POS_Y);
            stfs(ctx, sp + CAPT_SRC, f1); stfs(ctx, sp + CAPT_SRC_Y, f0);
        }
        /* copy that 256 x 192 region of the frame to the frame-copy texture */
        const f64 f1 = lfs(ctx, sp + CAPT_SRC), f0 = lfs(ctx, sp + CAPT_SRC_Y);
        const u32 left = ctiwz(ctx, f1, sp + CAPT_CVT_X);
        const u32 top = ctiwz(ctx, f0, sp + CAPT_CVT_Y);
        guest_call(ctx, K_GXSetTexCopySrc, left, top, CAPT_TEX_W, CAPT_TEX_H);
        guest_call(ctx, K_GXSetTexCopyDst, CAPT_TEX_W, CAPT_TEX_H, 4, 0);
        {
            u32 t = g_u32(ctx, K_TexListHolder);
            t = g_u32(ctx, t + TLENTRY_TEXTURE); t = g_u32(ctx, t + TEX_GX_HEADER); t = g_u32(ctx, t + GXHDR_IMAGE);
            guest_call(ctx, K_GXCopyTex, t, 1);
        }
        guest_call(ctx, K_GXPixModeSync);
        capture_tail(ctx, sp, 1);
    } else if (mode == 1) {
        /* mode 1: copy the whole 640 x 480 frame first */
        g_w32(ctx, sp + CAPT_CLEAR1, g_u32(ctx, GUEST_R2 - CP_CLEAR_B));
        guest_call(ctx, K_GXSetCopyClear, sp + CAPT_CLEAR1, COPY_CLEAR_Z);
        guest_call(ctx, K_GXSetTexCopySrc, 0, 0, SCREEN_PX_W, SCREEN_PX_H);
        guest_call(ctx, K_GXSetTexCopyDst, SCREEN_PX_W, SCREEN_PX_H, 4, 0);
        {
            u32 t = g_u32(ctx, K_TexListHolder);
            t = g_u32(ctx, t + TLENTRY_TEXTURE); t = g_u32(ctx, t + TEX_GX_HEADER); t = g_u32(ctx, t + GXHDR_IMAGE);
            guest_call(ctx, K_GXCopyTex, t, 1);
        }
        guest_call(ctx, K_GXPixModeSync);
        capture_tail(ctx, sp, 0);
    }
    port_frame_leave(ctx, 0x40);
}

/* PSO3_Gx_SetupTevAndTex2() (original: 0x8003163C, 38 ins): unless split screen is active: TEV
 * stage 1 order (texcoord 1, texmap 1, colour channel 4), TEV op 1 = 2, texcoord generator 1 via
 * the thunk (0, 0, 0x1E), the frame-copy texture list and its texture 0 loaded, bit 0x80000 of the
 * Ninja render mode (r13-0x3194) set, then two Ninja unit bytes set to 1. GX state. */
void port_Gx_SetupTevAndTex2(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    if (guest_call(ctx, K_SplitScreen_IsActive) == 0) {
        /* TEV stage 1 samples the frame-copy texture on map 1 */
        guest_call(ctx, K_GXSetTevOrder, 1, 1, 1, 4);
        guest_call(ctx, K_GXSetTevOp, 1, 2);
        guest_call(ctx, K_Gx_SetTexCoordGenViaThunk4, 1, 0, 0, 0x1E);
        guest_call(ctx, K_Nj_SetTexList, K_TexListHolder);
        guest_call(ctx, K_Nj_LoadTexNum, 0, 0, 0, 1);
        /* bind its texture 0, set the shadow render-mode bit, set two Ninja unit bytes */
        g_w32(ctx, G_NJ_RENDER_MODE, g_u32(ctx, G_NJ_RENDER_MODE) | 0x00080000u);
        guest_call(ctx, K_Nj_SetTexUnit78, 1);
        ctx->gpr[3] = guest_call(ctx, K_Nj_SetTexUnit77, 1);
    }
    port_frame_leave(ctx, 0x10);
}

/* PSO3_Gx_CopyFramebufferToTexture() (original: 0x80032678, 47 ins): unless bit 4 of the byte at
 * r13-0x5CCC is set: GXSetCopyClear(colour at r2-0x1CD8, 0xFFFFFF), the whole 640 x 480 frame
 * copied into the frame-copy texture (cleared afterwards only when bit 8 of that byte is set),
 * GXPixModeSync. Host effects: GX copy commands. */
void port_Gx_CopyFramebufferToTexture(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    if ((g_u8(ctx, G_GAME_SCREEN_CAPTURE_FLAGS) & 4) == 0) {
        /* clear colour, then copy the whole frame (clearing it afterwards if flag bit 8) */
        g_w32(ctx, sp + 8, g_u32(ctx, GUEST_R2 - CP_CLEAR_C));
        guest_call(ctx, K_GXSetCopyClear, sp + 8, COPY_CLEAR_Z);
        guest_call(ctx, K_GXSetTexCopySrc, 0, 0, SCREEN_PX_W, SCREEN_PX_H);
        guest_call(ctx, K_GXSetTexCopyDst, SCREEN_PX_W, SCREEN_PX_H, 4, 0);
        const u32 clear = (g_u8(ctx, G_GAME_SCREEN_CAPTURE_FLAGS) & 8) ? 1u : 0u;
        u32 t = g_u32(ctx, K_TexListHolder);
        t = g_u32(ctx, t + TLENTRY_TEXTURE); t = g_u32(ctx, t + TEX_GX_HEADER); t = g_u32(ctx, t + GXHDR_IMAGE);
        guest_call(ctx, K_GXCopyTex, t, clear);
        ctx->gpr[3] = guest_call(ctx, K_GXPixModeSync);
    }
    port_frame_leave(ctx, 0x10);
}

/* PSO3_Gfx_CreateFrameCopyTex_Thunk() (original: 0x800327A4, 11 ins): byte r13-0x5CCC = 0, then
 * Gfx_CreateFrameCopyTex(1). */
void port_Gfx_CreateFrameCopyTex_Thunk(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    g_w8(ctx, G_GAME_SCREEN_CAPTURE_FLAGS, 0);
    ctx->gpr[3] = guest_call(ctx, K_Gfx_CreateFrameCopyTex, 1);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_Gfx_CreateFrameCopyTex(small) (original: 0x80032804, 31 ins): describes a 640 x 480 (small: x 448,
 * format 6) texture - Nj_SetTextureInfo(&info, 0, fmt (4, or 6 when small), 640, 480 or 448),
 * Nj_SetTextureName(*K_TexListHolder, &info, 0x2EE0, 0x08800000) and registers it (0x8038C3AC).
 * Host effects: texture registration. */
void port_Gfx_CreateFrameCopyTex(CPUState* ctx) {
    const u32 small = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x30);
    /* the 640 x 480 (or 448 high, format 6) texture description */
    u32 fmt, w, h;
    if (small != 0) { fmt = 6; w = 0x280; h = 0x1C0; }
    else            { fmt = 4; w = 0x280; h = 0x1E0; }
    guest_call(ctx, K_Nj_SetTextureInfo, sp + 8, 0, fmt, w & 0xFFFF, h & 0xFFFF);
    guest_call(ctx, K_Nj_SetTextureName, g_u32(ctx, K_TexListHolder), sp + 8, 0x2EE0, 0x08800000u);
    ctx->gpr[3] = guest_call(ctx, K_Nj_RegisterTexture, K_TexListHolder);
    port_frame_leave(ctx, 0x30);
}

/* =====================================================================================
 *  Shadow
 * ===================================================================================== */

/* stack slots of port_Shadow_SetupProjection: the normalised view offset (y, x) and the light matrix */
enum { SSP_OFS_Y = 8, SSP_OFS_X = 0xC, SSP_MATRIX = 0x10 };

/* PSO3_Shadow_SetupProjection(f1 = fov-ish scale) (original: 0x800317B8, 59 ins): unless split screen is
 * active: the camera view offset (x, y) normalised; Nj_PushMatrix; scale = (f32)(0.00549316 *
 * Camera_FovToShadowScale()); a light-perspective matrix (scale, f1, 0.5 [- x], -0.5, 0.5 [- y]
 * ...) in a local, concatenated with the matrix at r13-0x31AC (in place), texture matrix 0 loaded,
 * Nj_PopMatrix, position matrix 0 loaded. Host effects: GX matrix loads. */
void port_Shadow_SetupProjection(CPUState* ctx) {
    const f64 f30 = ctx->fpr[1];
    const u32 sp = port_frame_enter(ctx, 0x60);
    if (guest_call(ctx, K_SplitScreen_IsActive) == 0) {
        /* camera view offset, then the scale from the field of view */
        guest_call(ctx, K_Camera_GetViewOffsetNorm, sp + SSP_OFS_X, sp + SSP_OFS_Y);
        guest_call(ctx, K_Nj_PushMatrix);
        guest_call(ctx, K_Camera_FovToShadowScale);
        union { u64 u; f64 d; } k; k.u = ((u64)g_u32(ctx, G_GAME_SHADOW_FOV_SCALE) << 32) | g_u32(ctx, G_GAME_SHADOW_FOV_SCALE + 4);
        const f64 f31 = (f64)(f32)(k.d * ctx->fpr[1]);          /* fmul (double) then frsp */
        /* the light-perspective matrix: shifted by the view offset when the global test is set */
        if (guest_call(ctx, K_Global_Test5d9e) != 0) {
            const f64 f3 = pl(ctx, CP_HALF);
            const f64 f4 = lfs(ctx, sp + SSP_OFS_X), f0 = lfs(ctx, sp + SSP_OFS_Y);
            const f64 f5 = fsubs(f3, f4), f6 = fsubs(f3, f0);
            setf(ctx, 1, f31); setf(ctx, 2, f30); setf(ctx, 3, f3); setf(ctx, 4, pl(ctx, CP_NEG_HALF));
            setf(ctx, 5, f5); setf(ctx, 6, f6);
            guest_call(ctx, K_MTXLightPerspective, sp + SSP_MATRIX);
        } else {
            const f64 f3 = pl(ctx, CP_HALF);
            setf(ctx, 1, f31); setf(ctx, 2, f30); setf(ctx, 3, f3); setf(ctx, 4, pl(ctx, CP_NEG_HALF));
            setf(ctx, 5, f3); setf(ctx, 6, f3);
            guest_call(ctx, K_MTXLightPerspective, sp + SSP_MATRIX);
        }
        /* concatenate with the current matrix, load as texture matrix 0 and position matrix 0 */
        const u32 m = g_u32(ctx, G_NJ_CURRENT);
        guest_call(ctx, K_MTXConcat, sp + SSP_MATRIX, m, m);
        guest_call(ctx, K_Nj_LoadTexMtx, 0);
        guest_call(ctx, K_Nj_PopMatrix);
        ctx->gpr[3] = guest_call(ctx, K_Nj_LoadPosMtx, 0);
    }
    port_frame_leave(ctx, 0x60);
}

/* PSO3_Shadow_BindTexture() (original: 0x80031C2C, 21 ins): unless split screen is active and when
 * shadows are enabled: Nj_SetTexList(0x80436160); Nj_LoadTexNum(0, 0, 0, 1). */
void port_Shadow_BindTexture(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    if (guest_call(ctx, K_SplitScreen_IsActive) == 0 && guest_call(ctx, K_Shadow_IsEnabled) != 0) {
        guest_call(ctx, K_Nj_SetTexList, K_ShadowTexList);
        ctx->gpr[3] = guest_call(ctx, K_Nj_LoadTexNum, 0, 0, 0, 1);
    }
    port_frame_leave(ctx, 0x10);
}

/* stack slots of port_Shadow_SetupProjectionAndLight: the view direction (3 floats) and the frustum matrix */
enum { SSL_DIR = 8, SSL_DIR_Y = 0xC, SSL_DIR_Z = 0x10, SSL_FRUSTUM = 0x14 };

/* PSO3_Shadow_SetupProjectionAndLight() (original: 0x80031E4C, 108 ins): unless split screen is active
 * and when shadows are enabled: Global r13-0x5CD0 = 1, full-screen view reset; with a camera
 * (r13-0x5DB8): the vector camera->(+0x184,+0x188,+0x18C) - (+0x178,+0x17C,+0x180) normalised,
 * the shadow light position at 0x80436168 = camera pos + 0.4 * 256 * dir (x and z; y = camera y), or
 * zero when the direction is zero; then the shadow render state: Nj_PushMatrix, viewport 256 x 256,
 * scissor (1, 1, 254, 254), frustum (+-2.1, +-2.1, 500, 20000) projection, white ambient, light 0
 * loaded, a translate by 0, 0, -15000, a rotate by 0x3800, a translate by -lightpos, unit byte 2.
 * Host effects: GX viewport / scissor / projection / matrix loads. */
void port_Shadow_SetupProjectionAndLight(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x60);
    if (guest_call(ctx, K_SplitScreen_IsActive) == 0) {
        guest_call(ctx, K_Global_Set5cd0One);
        if (guest_call(ctx, K_Shadow_IsEnabled) != 0) {
            guest_call(ctx, K_Gx_ResetFullScreenView);
            /* the view direction: camera target - eye, normalised (zero stays zero) */
            u32 cam = g_u32(ctx, G_GAME_CAMERA_OBJ);
            if (cam != 0) {
                f64 f1 = lfs(ctx, cam + GCAM_TARGET), f0 = lfs(ctx, cam + GCAM_EYE);
                stfs(ctx, sp + SSL_DIR, fsubs(f1, f0));
                f1 = lfs(ctx, cam + GCAM_TARGET_Y); f0 = lfs(ctx, cam + GCAM_EYE_Y);
                stfs(ctx, sp + SSL_DIR_Y, fsubs(f1, f0));
                f1 = lfs(ctx, cam + GCAM_TARGET_Z); f0 = lfs(ctx, cam + GCAM_EYE_Z);
                stfs(ctx, sp + SSL_DIR_Z, fsubs(f1, f0));
                guest_call(ctx, K_Nj_Vec3_LengthSq, sp + SSL_DIR);
                f1 = ctx->fpr[1];
                f0 = pl(ctx, CP_ZERO_B);
                if (!(f0 == f1)) {
                    guest_call(ctx, K_Nj_Vec3_Normalize, sp + SSL_DIR);
                    const f64 f3 = pl(ctx, CP_256);
                    f0 = lfs(ctx, sp + SSL_DIR);
                    cam = g_u32(ctx, G_GAME_CAMERA_OBJ);
                    f64 f2 = fmuls(f3, f0);
                    const f64 f4 = pl(ctx, CP_SHADOW_REACH);
                    f1 = lfs(ctx, cam + GCAM_EYE);
                    f0 = lfs(ctx, sp + SSL_DIR_Z);
                    f2 = fmadds(ctx, f4, f2, f1);
                    f1 = fmuls(f3, f0);
                    stfs(ctx, K_ShadowLightPos, f2);
                    f0 = lfs(ctx, cam + GCAM_EYE_Y);
                    stfs(ctx, K_ShadowLightPos + 4, f0);
                    f0 = lfs(ctx, cam + GCAM_EYE_Z);
                    f0 = fmadds(ctx, f4, f1, f0);
                    stfs(ctx, K_ShadowLightPos + 8, f0);
                    {   /* PC: the C-stick zoom moves the eye, but the texture must stay around the player: it covers a
                         * limited area at a fixed distance ahead of the eye, so measure from the unzoomed eye */
                        extern float host_cstick_zoom(void);
                        const f64 zoom = host_cstick_zoom();
                        if (zoom != 1.0) {
                            static const u32 ax[3] = { 0, 4, 8 };
                            for (unsigned k = 0; k < 3; k++) {
                                const f64 eye = lfs(ctx, cam + GCAM_EYE + ax[k]), target = lfs(ctx, cam + GCAM_TARGET + ax[k]);
                                const f64 back = (eye - target) * (1.0 / zoom - 1.0);
                                stfs(ctx, K_ShadowLightPos + ax[k], lfs(ctx, K_ShadowLightPos + ax[k]) + back);
                            }
                        }
                    }
                } else {
                    stfs(ctx, K_ShadowLightPos, f0);
                    stfs(ctx, K_ShadowLightPos + 4, f0);
                    stfs(ctx, K_ShadowLightPos + 8, f0);
                }
                /* the shadow render state: 256 x 256 viewport, (1, 1, 254, 254) scissor */
                guest_call(ctx, K_Nj_PushMatrix);
                f1 = pl(ctx, CP_ZERO_B);
                f64 f3 = pl(ctx, CP_256);
                const f64 f6 = pl(ctx, CP_ONE_B);
                setf(ctx, 1, f1); setf(ctx, 2, f1); setf(ctx, 3, f3); setf(ctx, 4, f3); setf(ctx, 5, f1); setf(ctx, 6, f6);
                guest_call(ctx, K_GXSetViewport);
                guest_call(ctx, K_GXSetScissor, 1, 1, 0xFE, 0xFE);
                /* frustum projection (+-2.1, near 500, far 20000), white ambient, light 0 */
                f1 = pl(ctx, CP_FRUSTUM_RIGHT);
                f3 = pl(ctx, CP_FRUSTUM_LEFT);
                const f64 f2 = -f1;
                const f64 f5 = pl(ctx, CP_FRUSTUM_NEAR);
                const f64 f4 = -f3;
                const f64 f6b = pl(ctx, CP_FRUSTUM_FAR);
                setf(ctx, 1, f1); setf(ctx, 2, f2); setf(ctx, 3, f3); setf(ctx, 4, f4); setf(ctx, 5, f5); setf(ctx, 6, f6b);
                guest_call(ctx, K_MTXFrustum, sp + SSL_FRUSTUM);
                guest_call(ctx, K_GXSetProjection, sp + SSL_FRUSTUM, 0);
                f1 = pl(ctx, CP_ONE_B);
                setf(ctx, 1, f1); setf(ctx, 2, f1); setf(ctx, 3, f1);
                guest_call(ctx, K_Nj_SetLightAmbient);
                guest_call(ctx, K_Nj_LightEnable, 0, 0);
                guest_call(ctx, K_Nj_LoadLight, 0);
                guest_call(ctx, K_Nj_Unknown391200);
                f1 = pl(ctx, CP_ZERO_B);
                /* the shadow camera: back 15000, tilted 0x3800, moved by -light position */
                f3 = pl(ctx, CP_SHADOW_CAM_Z);
                setf(ctx, 1, f1); setf(ctx, 2, f1); setf(ctx, 3, f3);
                guest_call(ctx, K_Nj_Translate3);
                guest_call(ctx, K_Nj_RotateAngle, 0x3800);
                f1 = lfs(ctx, K_ShadowLightPos);
                f64 f2b = lfs(ctx, K_ShadowLightPos + 4);
                f0 = lfs(ctx, K_ShadowLightPos + 8);
                setf(ctx, 1, -f1); setf(ctx, 2, -f2b); setf(ctx, 3, -f0);
                guest_call(ctx, K_Nj_Translate3);
                ctx->gpr[3] = guest_call(ctx, K_Nj_SetUnknown3198, 2);
            }
        }
    }
    port_frame_leave(ctx, 0x60);
}

/* PSO3_Gfx_DrawFullScreenOverlay(a, b, c, f1) (original: 0x800FB9D0): Ui_DrawRotatedSprite(a, b, c,
 * f1) with the full-screen view (Gx_ResetFullScreenView before, Gx_ApplyScreenShift after) */
void port_Gfx_DrawFullScreenOverlay(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4], c = ctx->gpr[5];
    const f64 x = ctx->fpr[1];
    const u32 f = port_frame_enter(ctx, 0x20);
    union { f64 d; u64 u; } sv = { ctx->fpr[31] };
    mem_write32(ctx, f + 0x18, (u32)(sv.u >> 32)); mem_write32(ctx, f + 0x1C, (u32)sv.u);
    const f64 s_f31 = ctx->fpr[31];
    u32 s[3];
    stmw(ctx, f + 0xC, 29, s);
    ctx->gpr[29] = a; ctx->gpr[30] = b; ctx->gpr[31] = c;
    ctx->fpr[31] = x;                                                   /* fmr: ps0 only */
    guest_call(ctx, PSO3_Gx_ResetFullScreenView);
    ctx->fpr[1] = x;
    guest_call(ctx, PSO3_Ui_DrawRotatedSprite, a, b, c);
    guest_call(ctx, PSO3_Gx_ApplyScreenShift);
    ctx->fpr[31] = s_f31;
    lmw(ctx, 29, s);
    port_frame_leave(ctx, 0x20);
}

/* the rectangle record of port_Gx_SetScissorFromRect (4 floats) */
enum { SRECT_X0 = 0, SRECT_Y0 = 4, SRECT_X1 = 8, SRECT_Y1 = 0xC };

/* PSO3_Gx_SetScissorFromRect(mode, rect {f32 x0, y0, x1, y1}) (original: 0x800FBBB8): mode 2 = the
 * scissor around the rectangle scaled by the float at r2-0x6814 - height s (1 + y1 - y0) and width
 * s (x1 - x0), each capped at 480 / 640 (>=, so NaN is kept), moved by the screen offset
 * (GAME_SCREEN_OFS_A / _B minus pool constants - FLAGGED: which is x and which y is not known; a non-negative A offset is taken off the height
 * and its negation added to the top - else the top adds f31 AS THE CALLER LEFT IT, as the original
 * does), each converted with __cvt_fp2unsigned; any other mode = the full 640 x 480 scissor */
void port_Gx_SetScissorFromRect(CPUState* ctx) {
    const u32 mode = ctx->gpr[3], rect = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x70);
    f64 sf[5], sp1[5];
    for (u32 r = 31, at = 0x60; r >= 27; r--, at -= 0x10) { port_save_fpr(ctx, f + at, r); sf[r - 27] = ctx->fpr[r]; sp1[r - 27] = ctx->ps1[r]; }
    u32 s[3];
    stmw(ctx, f + 0x14, 29, s);
    if (mode == 2) {
        /* scale the rectangle by 32.0; the height is (1 + y1 - y0), each capped at 480 / 640 */
        const f32 x0 = g_f32(ctx, rect + SRECT_X0), y0 = g_f32(ctx, rect + SRECT_Y0), x1 = g_f32(ctx, rect + SRECT_X1), y1 = g_f32(ctx, rect + SRECT_Y1);
        const f32 sc = pool(ctx, CP_SCISSOR_SCALE);
        const f32 top = fm(sc, y0), left = fm(sc, x0);
        f32 h = fm(sc, fa(pool(ctx, CP_ONE_C), fs(y1, y0)));
        f32 w = fm(sc, fs(x1, x0));
        set_both(ctx, 27, w);
        if (h > pool(ctx, CP_MAX_H) || h == pool(ctx, CP_MAX_H)) h = pool(ctx, CP_MAX_H);
        if (w > pool(ctx, CP_MAX_W) || w == pool(ctx, CP_MAX_W)) { w = pool(ctx, CP_MAX_W); ctx->fpr[27] = w; }   /* fmr: ps0 only */
        /* move by the screen offset (FLAGGED: which of A / B is x is not known) */
        f32 ox = fs(g_f32(ctx, GAME_SCREEN_OFS_A), pool(ctx, CP_OFS_A_BASE));
        const f32 oy = fs(g_f32(ctx, GAME_SCREEN_OFS_B), pool(ctx, CP_OFS_B_BASE));
        set_both(ctx, 29, top); set_both(ctx, 30, left); set_both(ctx, 28, oy);
        const f32 zero = pool(ctx, CP_ZERO_C);
        if (ox > zero || ox == zero) { ctx->fpr[31] = -(f64)ox; ox = zero; }   /* fneg / fmr: ps0 only */
        /* convert height, width, top, left to unsigned and set the scissor */
        set_both(ctx, 1, fs(h, ox));
        const u32 ih = guest_call(ctx, PSO3_cvt_fp2unsigned);
        ctx->gpr[29] = ih;
        ctx->fpr[1] = w;                                                /* fmr: ps0 only */
        const u32 iw = guest_call(ctx, PSO3_cvt_fp2unsigned);
        ctx->gpr[30] = iw;
        set_both(ctx, 1, fa(top, ctx->fpr[31]));
        const u32 it = guest_call(ctx, PSO3_cvt_fp2unsigned);
        ctx->gpr[31] = it;
        set_both(ctx, 1, fs(left, oy));
        const u32 il = guest_call(ctx, PSO3_cvt_fp2unsigned);
        guest_call(ctx, PSO3_GXSetScissor, il, it, iw, ih);
    } else {
        /* any other mode: the full screen */
        guest_call(ctx, PSO3_GXSetScissor, 0, 0, SCREEN_PX_W, SCREEN_PX_H);
    }
    for (u32 r = 27; r <= 31; r++) {
        const u32 at = f + 0x20 + (r - 27) * 0x10;
        ctx->ps1[r] = g_f32(ctx, at + 0xC);
        ctx->fpr[r] = sf[r - 27];
        (void)sp1;
    }
    lmw(ctx, 29, s);
    port_frame_leave(ctx, 0x70);
}

/* PSO3_Gfx_DrawColoredStripRGBA(strip, n, flags) (original: 0x800FBF8C): Gfx_DrawColoredStrip2D;
 * with flag 2 the strip's n colours (+4) are turned from RGBA to ARGB around it (rotated left 8,
 * then back) */
void port_Gfx_DrawColoredStripRGBA(CPUState* ctx) {
    const u32 strip = ctx->gpr[3];
    const s32 n = (s32)ctx->gpr[4];
    const u32 fl = ctx->gpr[5];
    const u32 f = port_frame_enter(ctx, 0x10);
    u32 s[2];
    stmw(ctx, f + 8, 30, s);
    ctx->gpr[30] = strip; ctx->gpr[31] = (u32)n;
    if (!(fl & 2)) {
        guest_call(ctx, PSO3_Gfx_DrawColoredStrip2D);                  /* r3-r5 as given */
    } else {
        u32 p = mem_read32(ctx, strip + 4);
        for (s32 i = 0; i < n; i++, p += 4) { const u32 w = mem_read32(ctx, p); mem_write32(ctx, p, (w << 8) | (w >> 24)); }
        guest_call(ctx, PSO3_Gfx_DrawColoredStrip2D, strip, (u32)n);
        p = mem_read32(ctx, strip + 4);
        for (s32 i = 0; i < n; i++, p += 4) { const u32 w = mem_read32(ctx, p); mem_write32(ctx, p, (w << 24) | (w >> 8)); }
    }
    lmw(ctx, 30, s);
    port_frame_leave(ctx, 0x10);
}

/* Gfx fields (named in readability round 3). */
enum {
    TLUTPAL_ENTRIES = 0xA,   /* s16 entry count of the palette, passed to Nj_Tex_LoadTlut */
};

/* PSO3_Gfx_CopyFrameAndWait(x, tlut, n) (original: 0x800C8F54): PSO3_Global5C28_SetAndStore (r3-r5
 * as given), then Nj_Tex_LoadTlut(n, tlut +4 u16, tlut +0xA s16, tlut +0) and GXDrawDone */
void port_Gfx_CopyFrameAndWait(CPUState* ctx) {
    const u32 t = ctx->gpr[4], n = ctx->gpr[5];
    const u32 f = port_frame_enter(ctx, 0x10);
    u32 s[2];
    stmw(ctx, f + 8, 30, s);
    ctx->gpr[30] = t; ctx->gpr[31] = n;
    guest_call(ctx, PSO3_Global5C28_SetAndStore);
    guest_call(ctx, NJ_FN_TEX_LOAD_TLUT, n, mem_read16(ctx, t + 4), (u32)(s32)(s16)mem_read16(ctx, t + TLUTPAL_ENTRIES), mem_read32(ctx, t));
    guest_call(ctx, PSO3_GXDrawDone);
    lmw(ctx, 30, s);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_Light_ApplySceneLight (original: 0x8008ECB8): the scene's light parameters
 * (LightParams_Copy from GAME_LIGHT_PARAMS into the frame, BattleTable_GetEntry8(that, 0)) to Ninja
 * light 0 - Nj_SetLightVector / GXInitLightDir(NJ_LIGHTS) with the direction (+0xC), Nj_SetLightColor
 * (+0x28), Nj_LoadLight - and the ambient (+0x38). Scene_GetCurrentSub is asked whether this is
 * scene 15, but both branches of the original are the same code. */
void port_Light_ApplySceneLight(CPUState* ctx) {
    const u32 f = port_frame_enter(ctx, 0x50);
    /* the scene's light parameters into the frame, then to Nj light 0 (direction, colour) and the ambient */
    guest_call(ctx, PSO3_LightParams_Copy, f + 8, GAME_LIGHT_PARAMS);
    guest_call(ctx, PSO3_BattleTable_GetEntry8, f + 8, 0);
    guest_call(ctx, PSO3_Scene_GetCurrentSub);
    lfs_at(ctx, 1, f + 0x14); lfs_at(ctx, 2, f + 0x18); lfs_at(ctx, 3, f + 0x1C);
    guest_call(ctx, PSO3_Nj_SetLightVector, 0);
    lfs_at(ctx, 1, f + 0x14); lfs_at(ctx, 2, f + 0x18); lfs_at(ctx, 3, f + 0x1C);
    guest_call(ctx, PSO3_GXInitLightDir, NJ_LIGHTS);
    lfs_at(ctx, 1, f + 0x30); lfs_at(ctx, 2, f + 0x34); lfs_at(ctx, 3, f + 0x38);
    guest_call(ctx, PSO3_Nj_SetLightColor, 0);
    guest_call(ctx, PSO3_Nj_LoadLight, 0);
    lfs_at(ctx, 1, f + 0x40); lfs_at(ctx, 2, f + 0x44); lfs_at(ctx, 3, f + 0x48);
    guest_call(ctx, PSO3_Nj_SetLightAmbient);
    port_frame_leave(ctx, 0x50);
}

/* PSO3_Color_Modulate(a, b) (original: 0x80228548): the per-channel product of two RGBA8888
 * colours - each byte / 255 (through the 0x4330 magic double, whose words stay in the frame),
 * multiplied, then 255 x that through __cvt_fp2unsigned, or 0xFF when the product is >= 1.0
 * (the pool's r2-0x41B4). All in single precision, as the original. */
void port_Color_Modulate(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x80);
    port_save_fpr(ctx, f + 0x70, 31); port_save_fpr(ctx, f + 0x60, 30); port_save_fpr(ctx, f + 0x50, 29);
    const f64 s31 = ctx->fpr[31], s30 = ctx->fpr[30], s29 = ctx->fpr[29];
    mem_write32(ctx, f + 0x4C, ctx->gpr[31]);
    const u32 r31_saved = ctx->gpr[31];
    /* the eight bytes, in the original's frame order: b and a for each channel, high to low */
    const u32 by[8] = { b >> 24, a >> 24, (b >> 16) & 0xFF, (a >> 16) & 0xFF,
                        (b >> 8) & 0xFF, (a >> 8) & 0xFF, b & 0xFF, a & 0xFF };
    /* each byte / 255, the products of each pair, then 255 x product back to a byte */
    f64 q[8];
    const f64 k255 = (f64)pool(ctx, CP_255);
    for (u32 i = 0; i < 8; i++) {
        mem_write32(ctx, f + 8 + 8 * i, 0x43300000u); mem_write32(ctx, f + 0xC + 8 * i, by[i]);
        q[i] = (f64)fd((f64)(f32)(f64)by[i], k255);
    }
    f64 p[4];
    for (u32 i = 0; i < 4; i++) p[i] = (f64)fm(q[2 * i], q[2 * i + 1]);
    set_both(ctx, 31, p[1]); set_both(ctx, 30, p[2]); set_both(ctx, 29, p[3]);
    static const u32 sh[4] = { 24, 16, 8, 0 };
    static const u32 mask[4] = { 0xFF000000u, 0xFFFF0000u, 0xFFFFFF00u, 0xFFFFFFFFu };
    u32 out = 0;
    for (u32 i = 0; i < 4; i++) {
        const f64 one = (f64)pool(ctx, CP_ONE_D);
        if (p[i] >= one) out |= 0xFFu << sh[i];
        else {
            set_both(ctx, 1, (f64)fm(k255, p[i]));
            guest_call(ctx, PSO3_cvt_fp2unsigned);
            out |= (ctx->gpr[3] << sh[i]) & mask[i];
        }
        ctx->gpr[31] = out;
    }
    ctx->gpr[31] = r31_saved;
    ctx->ps1[31] = g_f32(ctx, f + 0x7C); ctx->fpr[31] = s31;
    ctx->ps1[30] = g_f32(ctx, f + 0x6C); ctx->fpr[30] = s30;
    ctx->ps1[29] = g_f32(ctx, f + 0x5C); ctx->fpr[29] = s29;
    port_frame_leave(ctx, 0x80);
    ctx->gpr[3] = out;
}

/* PSO3_Color_LerpARGB(a, b, f1 t) (original: 0x80228724): each ARGB byte a + t x (b - a) (fmadds,
 * fctiwz); a result outside 0-255 (negative too) gives 0xFF. A leaf with a 0x70 frame (no LR save)
 * holding the 0x4330 magic words and the four conversions. */
void port_Color_LerpARGB(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4];
    const f64 t = ctx->fpr[1];
    const u32 f = ctx->gpr[1] - 0x70;
    mem_write32(ctx, f, ctx->gpr[1]);
    static const u32 ao[4] = { 0x8, 0x10, 0x18, 0x20 }, bo[4] = { 0x28, 0x38, 0x48, 0x58 }, ro[4] = { 0x30, 0x40, 0x50, 0x60 };
    static const u32 sh[4] = { 24, 16, 8, 0 };
    /* per ARGB byte: a + t * (b - a) converted to an integer, 0xFF when out of range */
    u32 out = 0;
    for (u32 i = 0; i < 4; i++) {
        const u32 av = (a >> sh[i]) & 0xFF, bv = (b >> sh[i]) & 0xFF;
        mem_write32(ctx, f + ao[i], 0x43300000u); mem_write32(ctx, f + ao[i] + 4, av);
        mem_write32(ctx, f + bo[i], 0x43300000u); mem_write32(ctx, f + bo[i] + 4, bv);
        const f64 af = (f64)(f32)(f64)av, bf = (f64)(f32)(f64)bv;
        const f64 v = fmadds_x(ctx, t, (f64)fs(bf, af), af);
        u64 r = 0;
        if (!ppc_fctiw(ctx, v, true, &r)) port_branch("Color_LerpARGB: float conversion refused");
        mem_write32(ctx, f + ro[i], (u32)(r >> 32)); mem_write32(ctx, f + ro[i] + 4, (u32)r);
        const u32 c = (u32)r;
        out |= (c & 0xFFFFFF00u) ? (0xFFu << sh[i]) : ((c & 0xFF) << sh[i]);
    }
    ctx->gpr[3] = out;
}

/* PSO3_LightParams_Copy(dst, src) (original: 0x8008E8F8): 0x44 bytes, word by word in order */
void port_LightParams_Copy(CPUState* ctx) {
    const u32 d = ctx->gpr[3], s = ctx->gpr[4];
    for (u32 i = 0; i < 0x44; i += 4) mem_write32(ctx, d + i, rd(ctx, s + i));
}

/* PSO3_Shadow_IsEnabled() (original: 0x800320E8): 0 when Global_Get5cd0 is 0; in scene 15, 0 when any
 * of the four player slots has a player whose CFC is null (TObjPlayer_IsCFCNull == 0 - FLAGGED: the
 * callee's name reads inverted); else 1 */
void port_Shadow_IsEnabled(CPUState* ctx) {
    const u32 f = port_frame_enter(ctx, 0x10);
    u32 s[2];
    stmw(ctx, f + 8, 30, s);
    ctx->gpr[31] = 1;
    u32 r;
    if (guest_call(ctx, PSO3_Global_Get5cd0) == 0) r = 0;
    else {
        if ((s32)guest_call(ctx, PSO3_Scene_GetCurrent) == 0xF) {
            for (u32 i = 0; i < 4; i++) {
                ctx->gpr[30] = i;
                const u32 p = guest_call(ctx, PSO3_TObjPlayer_GetBySlot, i);
                if (p && guest_call(ctx, PSO3_TObjPlayer_IsCFCNull, p) == 0) ctx->gpr[31] = 0;
            }
            ctx->gpr[30] = 4;
        }
        r = ctx->gpr[31];
    }
    lmw(ctx, 30, s);
    port_frame_leave(ctx, 0x10);
    ctx->gpr[3] = r;
}

void port_Gx_SetTexCoordGenViaThunk5(CPUState* ctx) { texgen_thunk(ctx); }

void port_Gx_SetTexCoordGenViaThunk4(CPUState* ctx) { texgen_thunk(ctx); }

/* PSO3_Gfx_SetupShadowTev(modulate) (original: 0x800316FC): unless SplitScreen_IsActive, the shadow
 * texture stage: TEV order (1, 1, 1, 4), TEV op 1 = modulate (0) or replace-ish (1) by the flag,
 * tex coord 1 from the texture matrix 0x1E, the shadow texture list (GX_FB_TEXLIST) texture 0 on
 * map 1, render-mode bit 0x80000 and the two Ninja reserved settings 77 / 78 = 1 */
void port_Gfx_SetupShadowTev(CPUState* ctx) {
    const u32 m = ctx->gpr[3];
    const u32 s31 = frame31(ctx, m);
    if (guest_call(ctx, PSO3_SplitScreen_IsActive) == 0) {
        guest_call(ctx, PSO3_GXSetTevOrder, 1, 1, 1, 4);
        guest_call(ctx, PSO3_GXSetTevOp, 1, m ? 0 : 1);
        guest_call(ctx, PSO3_Gx_SetTexCoordGenViaThunk4, 1, 0, 0, 0x1E);
        guest_call(ctx, PSO3_Nj_SetTexList, GX_FB_TEXLIST);
        guest_call(ctx, PSO3_Nj_LoadTexNum, 0, 0, 0, 1);
        mem_write32(ctx, NJ_RENDER_MODE, rd(ctx, NJ_RENDER_MODE) | 0x80000);
        guest_call(ctx, PSO3_Nj_SetReserved78, 1);
        guest_call(ctx, PSO3_Nj_SetReserved77, 1);
    }
    leave31(ctx, s31);
}

/* PSO3_Mesh_OffsetUVArrays(mesh, du, dv) (original: 0x801B37F8): every UV array of the mesh (+4 count,
 * +8 {header, source} pairs; the header +2 u16 length, +8 destination) rewritten from its source
 * with the (wrapped) offsets added, s16 pairs, then flushed to memory (DCFlushRangeNoSync) */
void port_Mesh_OffsetUVArrays(CPUState* ctx) {
    const u32 mesh = ctx->gpr[3];
    const s32 du = uv_offset_wrap(ctx->gpr[4]), dv = uv_offset_wrap(ctx->gpr[5]);
    const u32 f = port_frame_enter(ctx, 0x20);
    u32 s[5];
    stmw(ctx, f + 0xC, 27, s);
    ctx->gpr[30] = mesh; ctx->gpr[27] = (u32)du; ctx->gpr[28] = (u32)dv;
    ctx->gpr[31] = 0; ctx->gpr[29] = 0;
    /* every UV array: rewrite the destination from the source with the offsets added, then flush */
    for (u32 i = 0; (s32)i < (s32)rd(ctx, mesh + MESH_UV_COUNT); ) {
        const u32 pair = rd(ctx, mesh + MESH_UV_PAIRS) + i * 8;
        const u32 hdr = rd(ctx, pair);
        u32 src = rd(ctx, pair + 4), dst = rd(ctx, hdr + UVHDR_DEST);
        for (s32 j = 0; j < (s32)mem_read16(ctx, hdr + UVHDR_LENGTH); j++, src += 4, dst += 4) {
            mem_write16(ctx, dst, (u16)((s32)(s16)mem_read16(ctx, src) + du));
            mem_write16(ctx, dst + 2, (u16)((s32)(s16)mem_read16(ctx, src + 2) + dv));
        }
        guest_call(ctx, PSO3_DCFlushRangeNoSync, rd(ctx, hdr + UVHDR_DEST), (u32)mem_read16(ctx, hdr + UVHDR_LENGTH) << 2);
        i++;
        ctx->gpr[31] = i; ctx->gpr[29] = i * 8;
    }
    lmw(ctx, 27, s);
    port_frame_leave(ctx, 0x20);
}

/* PSO3_Mesh_OffsetUVArrays_Thunk(mesh, du, dv) (original: 0x801B37B8): the mesh's running offset
 * (+0x10 / +0x12, s16) advanced, then the arrays rewritten with it */
void port_Mesh_OffsetUVArrays_Thunk(CPUState* ctx) {
    const u32 mesh = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    mem_write16(ctx, mesh + MESH_UV_OFS_U, (u16)((s32)(s16)mem_read16(ctx, mesh + MESH_UV_OFS_U) + (s32)ctx->gpr[4]));
    mem_write16(ctx, mesh + MESH_UV_OFS_V, (u16)((s32)(s16)mem_read16(ctx, mesh + MESH_UV_OFS_V) + (s32)ctx->gpr[5]));
    guest_call(ctx, PSO3_Mesh_OffsetUVArrays, mesh, (u32)(s32)(s16)mem_read16(ctx, mesh + MESH_UV_OFS_U),
               (u32)(s32)(s16)mem_read16(ctx, mesh + MESH_UV_OFS_V));
    port_frame_leave(ctx, 0x10);
}

/* ---- indirect texture setup, the board reflection draw, card texture lookups ---- */

/* PSO3_Gx_SetupIndirectTexture(obj, tex, scale_mode, warp) (original: 0x8019637C): one indirect stage
 * (map 0 coord 0 from texture map 5 - order (0, 0, 5)), its coordinate scale GAME_INDTEX_SCALES[mode]
 * both ways (the five-word table copied to the frame), the warp of TEV stage 1 (on with `warp`: the
 * matrix {s, 0, 0; 0, s, 0} with s = GAME_INDTEX_WARP_SCALE - initialised once to the pool's r2-0x5360 -
 * and exponent GAME_INDTEX_WARP_EXP (once -2); off: s = r2-0x5360, exponent 1); then the object's
 * texture list (+0x2C) and texture `tex` loaded on map 5 */
void port_Gx_SetupIndirectTexture(CPUState* ctx) {
    const u32 obj = ctx->gpr[3], tex = ctx->gpr[4], mode = ctx->gpr[5], warp = ctx->gpr[6];
    const u32 f = port_frame_enter(ctx, 0x60);
    u32 s[4];
    stmw(ctx, f + 0x50, 28, s);
    ctx->gpr[31] = tex; ctx->gpr[28] = mode; ctx->gpr[30] = obj; ctx->gpr[29] = warp;
    for (u32 i = 0; i < 5; i++) mem_write32(ctx, f + 0x38 + 4 * i, rd(ctx, GAME_INDTEX_SCALES + 4 * i));
    guest_call(ctx, PSO3_GXSetNumIndStages, 1);
    guest_call(ctx, PSO3_GXSetIndTexOrder, 0, 0, 5);
    {
        const u32 sc = rd(ctx, f + 0x38 + ((mode << 2) & 0x3FC));
        guest_call(ctx, PSO3_GXSetIndTexCoordScale, 0, sc, sc);
    }
    if (warp) {
        if ((int8_t)mem_read8(ctx, GAME_INDTEX_WARP_EXP + 4) == 0) { mem_write32(ctx, GAME_INDTEX_WARP_EXP, (u32)-2); mem_write8(ctx, GAME_INDTEX_WARP_EXP + 4, 1); }
        if ((int8_t)mem_read8(ctx, GAME_INDTEX_WARP_EXP + 0xC) == 0) { mem_write32(ctx, GAME_INDTEX_WARP_EXP + 8, 0); mem_write8(ctx, GAME_INDTEX_WARP_EXP + 0xC, 1); }
        if ((int8_t)mem_read8(ctx, GAME_INDTEX_WARP_SCALE + 4) == 0) {
            R_LFS(0, GUEST_R2 - CP_HALF_D);
            mem_write8(ctx, GAME_INDTEX_WARP_SCALE + 4, 1);
            R_STFS(0, GAME_INDTEX_WARP_SCALE);
        }
        guest_call(ctx, PSO3_GXSetTevIndWarp, 1, 0, 0, 0, 1);
        R_LFS(0, GUEST_R2 - CP_ZERO_D); R_LFS(1, GAME_INDTEX_WARP_SCALE);
        const u32 e = (u32)(s32)(int8_t)(u8)rd(ctx, GAME_INDTEX_WARP_EXP);
        R_STFS(1, f + 0x20); R_STFS(0, f + 0x24); R_STFS(0, f + 0x28); R_STFS(0, f + 0x2C); R_STFS(1, f + 0x30); R_STFS(0, f + 0x34);
        guest_call(ctx, PSO3_GXSetIndTexMtx, 1, f + 0x20, e);
    } else {
        guest_call(ctx, PSO3_GXSetTevIndWarp, 0, 0, 0, 0, 1);
        R_LFS(0, GUEST_R2 - CP_ZERO_D); R_LFS(1, GUEST_R2 - CP_HALF_D);
        R_STFS(0, f + 0xC); R_STFS(1, f + 8); R_STFS(0, f + 0x10); R_STFS(0, f + 0x14); R_STFS(1, f + 0x18); R_STFS(0, f + 0x1C);
        guest_call(ctx, PSO3_GXSetIndTexMtx, 1, f + 8, 1);
    }
    guest_call(ctx, PSO3_Nj_SetTexList, rd(ctx, obj + EFFIND_TEXLIST));
    guest_call(ctx, PSO3_Nj_LoadTexNum, 0, tex, tex, 5);
    lmw(ctx, 28, s);
    port_frame_leave(ctx, 0x60);
}

/* PSO3_Gx_SetupTevStagesB() (original: 0x802118F0): TEV stage 2 = order (2, 2, 2, 4), the op
 * GAME_TEVB_OPS[GAME_TEVB_OP_SEL] (the selector once initialised to 1), register 3 = GAME_TEVB_COLOUR,
 * colour in (0xF, 0, 6, 0xF) and op (0, 0, 0, 1, 0) */
void port_Gx_SetupTevStagesB(CPUState* ctx) {
    const u32 f = port_frame_enter(ctx, 0x10);
    if ((int8_t)mem_read8(ctx, GAME_TEVB_OP_SEL + 4) == 0) {
        mem_write32(ctx, GAME_TEVB_OP_SEL, 1); mem_write8(ctx, GAME_TEVB_OP_SEL + 4, 1);
    }
    guest_call(ctx, PSO3_GXSetTevOrder, 2, 2, 2, 4);
    guest_call(ctx, PSO3_GXSetTevOp, 2, rd(ctx, GAME_TEVB_OPS + (rd(ctx, GAME_TEVB_OP_SEL) << 2)));
    mem_write32(ctx, f + 8, rd(ctx, GAME_TEVB_COLOUR));
    guest_call(ctx, PSO3_GXSetTevColor, 3, f + 8);
    guest_call(ctx, PSO3_GXSetTevColorIn, 2, 0xF, 0, 6, 0xF);
    guest_call(ctx, PSO3_GXSetTevColorOp, 2, 0, 0, 0, 1, 0);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_Gx_DisableIndirect(on) (original: 0x801B3D00): TEV stage `on ? 1 : 0` direct, no indirect
 * stages, Ninja reserved setting 77 off */
void port_Gx_DisableIndirect(CPUState* ctx) {
    const u32 on = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_GXSetTevDirect, on ? 1 : 0);
    guest_call(ctx, PSO3_GXSetNumIndStages, 0);
    guest_call(ctx, PSO3_Nj_SetReserved77, 0);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_Shadow_Disable() (original: 0x80031994): unless SplitScreen_IsActive, with shadows on: render-mode bit
 * 0x80000 cleared and the Ninja reserved settings 78 / 77 off */
void port_Shadow_Disable(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    if (guest_call(ctx, PSO3_SplitScreen_IsActive) == 0 && guest_call(ctx, PSO3_Shadow_IsEnabled) != 0) {
        mem_write32(ctx, NJ_RENDER_MODE, rd(ctx, NJ_RENDER_MODE) & ~0x80000u);
        guest_call(ctx, PSO3_Nj_SetReserved78, 0);
        guest_call(ctx, PSO3_Nj_SetReserved77, 0);
    }
    port_frame_leave(ctx, 0x10);
}

/* PSO3_Gx_SetTexCoordGen_Thunk3(dst, type, src, mtx) (original: 0x80212A08): GXSetTexCoordGen with no
 * normalisation and the identity post-matrix (0x7D) */
void port_Gx_SetTexCoordGen_Thunk3(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_GXSetTexCoordGen, ctx->gpr[3], ctx->gpr[4], ctx->gpr[5], ctx->gpr[6], 0, 0x7D);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_Gx_SetTexCoordGenViaThunk3A() (original: 0x8021199C): tex coord 2 from position-matrix
 * row 0x3C (Gx_SetTexCoordGen_Thunk3(2, 0, 0, 0x3C)) */
void port_Gx_SetTexCoordGenViaThunk3A(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Gx_SetTexCoordGen_Thunk3, 2, 0, 0, 0x3C);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_Gx_DisableIndirect_b(obj, on) (original: 0x80195FD0): Gx_DisableIndirect with the flag second */
void port_Gx_DisableIndirect_b(CPUState* ctx) {
    const u32 on = ctx->gpr[4];
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_GXSetTevDirect, on ? 1 : 0);
    guest_call(ctx, PSO3_GXSetNumIndStages, 0);
    guest_call(ctx, PSO3_Nj_SetReserved77, 0);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_Color_Modulate_Thunk(kind, colour) (original: 0x80224EDC): kinds 1-6 modulate the colour by
 * GAME_CARD_KIND_COLOURS[kind] (Color_Modulate); other kinds return it as is */
void port_Color_Modulate_Thunk(CPUState* ctx) {
    const s32 k = (s32)ctx->gpr[3]; const u32 c = ctx->gpr[4];
    port_frame_enter(ctx, 0x10);
    if (k >= 1 && k <= 6) guest_call(ctx, PSO3_Color_Modulate, c, rd(ctx, GAME_CARD_KIND_COLOURS + ((u32)k << 2)));
    else ctx->gpr[3] = c;
    port_frame_leave(ctx, 0x10);
}

/* ---- the spot-light shadow projection, the tinted env-map draw, the phase frame render ---- */

/* PSO3_Shadow_SetupSpotProjection(pos, rot) (original: 0x800319E4): unless SplitScreen_IsActive, with shadows
 * on: the light's view (a unit matrix moved by r2-0x7B38 / r2-0x7AF4, tilted 0x3800, moved back by the
 * light origin GAME_SHADOW_LIGHT_ORIGIN, to `pos`, turned by `rot`) times a light frustum (r2-0x7AF0 /
 * r2-0x7AEC half extents, near r2-0x7AE8, scale / offset r2-0x7B2C) as texture matrix 0; TEV stage 1
 * = order (1, 1, 1, 4), op 1, tex coord 1 from matrix 0x1E; render-mode bit 0x80000, reserved 78 / 77 */
void port_Shadow_SetupSpotProjection(CPUState* ctx) {
    const u32 pos = ctx->gpr[3], rot = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x50);
    u32 s[2];
    stmw(ctx, f + 0x48, 30, s);
    ctx->gpr[30] = pos; ctx->gpr[31] = rot;
    if (guest_call(ctx, PSO3_SplitScreen_IsActive) == 0 && guest_call(ctx, PSO3_Shadow_IsEnabled) != 0) {
        /* the light view: tilt, move by -light origin, move to pos, turn by rot */
        guest_call(ctx, NJ_FN_PUSH_UNIT);
        R_LFS(1, GUEST_R2 - CP_ZERO_B); R_LFS(3, GUEST_R2 - CP_SHADOW_CAM_Z); R_FMR(2, 1);
        guest_call(ctx, NJ_FN_TRANSLATE_CUR_PS);
        guest_call(ctx, NJ_FN_ROTATE_X_CUR_PS, 0x3800);
        R_LFS(1, GAME_SHADOW_LIGHT_ORIGIN); R_LFS(2, GAME_SHADOW_LIGHT_ORIGIN + 4); R_FNEG(1, 1);
        R_LFS(0, GAME_SHADOW_LIGHT_ORIGIN + 8); R_FNEG(2, 2); R_FNEG(3, 0);
        guest_call(ctx, NJ_FN_TRANSLATE_CUR_PS);
        R_LFS(1, pos); R_LFS(2, pos + 4); R_LFS(3, pos + 8);
        guest_call(ctx, NJ_FN_TRANSLATE_CUR_PS);
        guest_call(ctx, PSO3_Nj_RotateXYZ, rot, 1);
        /* times the light frustum, as texture matrix 0 */
        R_LFS(6, GUEST_R2 - CP_HALF); R_LFS(2, GUEST_R2 - CP_FRUSTUM_RIGHT); R_LFS(3, GUEST_R2 - CP_FRUSTUM_LEFT);
        R_FMR(7, 6); R_FMR(8, 6); R_STFS(6, f + 8);
        R_FNEG(1, 2); R_LFS(5, GUEST_R2 - CP_FRUSTUM_NEAR); R_FNEG(4, 3);
        guest_call(ctx, PSO3_MTXLightFrustum, f + 0x10);
        {
            const u32 cur = rd(ctx, NJ_CURRENT);
            guest_call(ctx, PSO3_MTXConcat, f + 0x10, cur, cur);
        }
        guest_call(ctx, PSO3_Nj_LoadTexMtx, 0);
        guest_call(ctx, PSO3_Nj_PopMatrix);
        guest_call(ctx, PSO3_Nj_LoadPosMtx, 0);
        /* TEV stage 1 for the shadow texture, render-mode bit and Ninja settings */
        guest_call(ctx, PSO3_GXSetTevOrder, 1, 1, 1, 4);
        guest_call(ctx, PSO3_GXSetTevOp, 1, 1);
        guest_call(ctx, PSO3_Gx_SetTexCoordGenViaThunk4, 1, 0, 0, 0x1E);
        mem_write32(ctx, NJ_RENDER_MODE, rd(ctx, NJ_RENDER_MODE) | 0x80000);
        guest_call(ctx, PSO3_Nj_SetReserved78, 1);
        guest_call(ctx, PSO3_Nj_SetReserved77, 1);
    }
    lmw(ctx, 30, s);
    port_frame_leave(ctx, 0x50);
}

/* PSO3_Struct20_CopyFloats(dst, src) (original: 0x800A2ED0): eight floats */
void port_Struct20_CopyFloats(CPUState* ctx) {
    const u32 d = ctx->gpr[3], s = ctx->gpr[4];
    for (u32 i = 0; i < 0x20; i += 4) { R_LFS(0, s + i); R_STFS(0, d + i); }
}

/* PSO3_Struct20_CopyWordFloats(dst, src) (original: 0x8022790C): a word, then seven floats */
void port_Struct20_CopyWordFloats(CPUState* ctx) {
    const u32 d = ctx->gpr[3], s = ctx->gpr[4];
    ctx->gpr[0] = rd(ctx, s); mem_write32(ctx, d, ctx->gpr[0]);
    for (u32 i = 4; i < 0x20; i += 4) { R_LFS(0, s + i); R_STFS(0, d + i); }
}
