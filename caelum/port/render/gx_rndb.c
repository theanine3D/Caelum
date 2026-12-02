/* gx_rndb.c - render: 35 port(s), split out of hand_rndb.c, hand_rndc.c; the original headers are in
 * caelum/port/_split_done/. See port.h for the rules of a port. */

#include "pso_build.h"
#include "port.h"

#define NJ_STATE_FLAGS G_NJ_RENDER_MODE

/* ---- r13 / r2 based addressing and memory access (mem_* also reaches the scratchpad / FIFO) ---- */
static const u32 K_R13 = 0x80581F20u;

  /* particle colour/pos table, 0x2C bytes per entry (8 entries) */
static const u32 K_SwapTab      = G_SWAP_TAB;

     /* (mask, bits) */
static const u32 K_Nj_SetConstantMaterial = PSO3_Nj_SetConstantMaterial_8038D528;

static const u32 K_Nj_SetBlendSrcAlpha = PSO3_Nj_SetBlendSrcAlpha_8009F584;

       /* (code) -> glyph advance */
static const u32 K_cvt_fp2unsigned = SDK___cvt_fp2unsigned;

static const u32 K_ParticleCtrl_CopyRgba = PSO3_TParticleCtrl_CopyRgba_80035654;

    /* (dst, src) */
static const u32 K_GXSetTevSwapModeTable = SDK_GXSetTevSwapModeTable;

static const u32 K_GXSetTevSwapMode      = SDK_GXSetTevSwapMode;

static const u32 K_Global_GetNested20 = PSO3_Global_GetNested20;

static const u32 K_GXGetTexBufferSize = SDK_GXGetTexBufferSize;

static const u32 K_DCFlushRangeNoSync = SDK_DCFlushRangeNoSync;

static const u32 K_Gx_DrawFramebufferTexQuad = PSO3_Gx_DrawFramebufferTexQuad;

static const u32 K_Nj_Func80391FB8 = 0x80391FB8u;

static const u32 K_Gfx_DrawLines3D = PSO3_Gfx_DrawLines3D;

static const u32 K_Gfx_DrawTriStrip = PSO3_Gfx_DrawTriStrip;

static const u32 K_Table_SelectByThreshold = PSO3_Table_SelectByThreshold;

static const u32 K_Gfx_DrawFullScreenOverlay = PSO3_Gfx_DrawFullScreenOverlay;

/* ---- callees (original addresses) ---- */
static const u32 K_Nj_PushMatrix        = PSO3_Nj_PushMatrix_803881B4;

static const u32 K_Nj_PopMatrix         = PSO3_Nj_PopMatrix_80388200;

static const u32 K_Nj_PopMatrixN        = PSO3_Nj_PopMatrixN_80387EE0;

static const u32 K_Nj_PushMatrixFrom    = PSO3_Nj_PushMatrixFrom_80387E78;

static const u32 K_Nj_Translate         = PSO3_Nj_Translate_80388288;

   /* (vec3*) */
static const u32 K_Nj_TranslateM        = PSO3_Nj_TranslateM_80387CA8;

   /* (m, f1 x, f2 y, f3 z) */
static const u32 K_Nj_RotateXYZ         = PSO3_Nj_RotateXYZ_80388080;

   /* (vec3 angles*, order) */
static const u32 K_Nj_RotateX           = PSO3_Nj_RotateX_80387D2C;

static const u32 K_Nj_RotateY           = PSO3_Nj_RotateY_80387898;

static const u32 K_Nj_ScaleV            = PSO3_Nj_ScaleV_80388228;

   /* (vec3*) */
static const u32 K_Nj_CalcPoint         = PSO3_Nj_CalcPoint_80386F90;

static const u32 K_Nj_UnitMatrix        = PSO3_Nj_UnitMatrix_80387358;

static const u32 K_Nj_SetTexList        = PSO3_Nj_SetTexList_80388E20;

static const u32 K_Nj_LoadTexNum        = PSO3_Nj_LoadTexNum_80390FF8;

static const u32 K_Nj_DrawModel         = PSO3_Nj_DrawModel_80389BF0;

static const u32 K_Nj_SetAlphaBlendDefault = PSO3_Nj_SetAlphaBlendDefault_8009F5B8;

static const u32 K_Gx_ApplyAlphaZState  = PSO3_Gx_ApplyAlphaZState_8009F09C;

static const u32 K_Gx_SetZModeAndCompLoc = PSO3_Gx_SetZModeAndCompLoc_8009EECC;

static const u32 K_Gfx_ResetZState      = PSO3_Gfx_ResetZState_8009EFB0;

static const u32 K_Fog_Enable           = PSO3_Fog_Enable_800FB95C;

static const u32 K_Fog_Disable          = PSO3_Fog_Disable_800FB938;

static const u32 K_Vec3_Copy            = PSO3_Vec3_Copy_8000EF4C;

static const u32 K_Vec2_Copy            = PSO3_Vec2_Copy_8002AE98;

/* GX SDK */
static const u32 K_GXSetTexCoordGen     = SDK_GXSetTexCoordGen;

static const u32 K_GXSetNumTexGens      = SDK_GXSetNumTexGens;

static const u32 K_GXSetNumIndStages    = SDK_GXSetNumIndStages;

static const u32 K_GXSetIndTexOrder     = SDK_GXSetIndTexOrder;

static const u32 K_GXSetIndTexCoordScale = SDK_GXSetIndTexCoordScale;

static const u32 K_GXSetTevIndWarp      = SDK_GXSetTevIndWarp;

static const u32 K_GXSetIndTexMtx       = SDK_GXSetIndTexMtx;

static const u32 K_GXSetTevDirect       = SDK_GXSetTevDirect;

static const u32 K_GXSetTevOrder        = SDK_GXSetTevOrder;

static const u32 K_GXSetTevOp           = SDK_GXSetTevOp;

static const u32 K_GXSetTevColor        = SDK_GXSetTevColor;

static const u32 K_GXSetTevColorIn      = SDK_GXSetTevColorIn;

static const u32 K_GXSetTevColorOp      = SDK_GXSetTevColorOp;

static const u32 K_GXSetChanMatColor    = SDK_GXSetChanMatColor;

static const u32 K_GXSetScissor         = SDK_GXSetScissor;

static const u32 K_GXSetViewport        = SDK_GXSetViewport;

static const u32 K_GXSetBlendMode       = SDK_GXSetBlendMode;

static const u32 K_GXSetCopyFilter      = SDK_GXSetCopyFilter;

static const u32 K_MTXConcat            = SDK_MTXConcat;

static const u32 K_MTXLightPerspective  = SDK_MTXLightPerspective;

/* render-state leaf helpers (unnamed in Ghidra) */
static const u32 K_Nj_State_AFAC        = 0x8038AFACu;

static const u32 K_Nj_State_AF98        = 0x8038AF98u;

static const u32 K_Nj_State_AF90        = 0x8038AF90u;

static const u32 K_Nj_State_9A10        = 0x80392A10u;

static const u32 K_Nj_State_9A1C        = 0x80392A1Cu;

static const u32 K_Nj_State_0FBC        = 0x80390FBCu;

static const u32 K_Nj_State_0F84        = 0x80390F84u;

/* ===================================================================================== */
/* full-screen overlay thunks                                                             */
/* ===================================================================================== */
static const u32 K_DrawFullScreenOverlayWithMaterial = PSO3_Gfx_DrawFullScreenOverlayWithMaterial;

/* ===================================================================================== */
/* motion sampling                                                                        */
/* ===================================================================================== */
static const u32 K_NjMotion_SampleClamped = PSO3_NjMotion_SampleClamped;

static u32 SD(s32 off) { return K_R13 + (u32)off; }

                 /* the small-data address r13 + off */
static u32 read_u32(CPUState* c, u32 a) { return mem_read32(c, a); }

static u32 read_u16(CPUState* c, u32 a) { return mem_read16(c, a); }

static void write_u32(CPUState* c, u32 a, u32 v) { mem_write32(c, a, v); }

static f32 bits_f32(u32 b) { union { u32 u; f32 f; } x = { b }; return x.f; }

static u32 f32_bits(f32 f) { union { f32 f; u32 u; } x = { f }; return x.u; }

static f32 getf(CPUState* c, u32 a) { return bits_f32(mem_read32(c, a)); }

           /* lfs */
static void putf(CPUState* c, u32 a, f32 v) { mem_write32(c, a, f32_bits(v)); }

       /* stfs */
static f32 read_toc_f32(CPUState* c, s32 off) { return bits_f32(mem_read32(c, GUEST_R2 + (u32)off)); }

/* a float argument / result register: the value in both lanes */
static void fset(CPUState* c, int n, f64 v) { c->fpr[n] = v; c->ps1[n] = v; }

static f32 fmuls(f32 a, f32 b) { return (f32)((f64)a * (f64)b); }

/* ---- memory / float helpers ---- */
static u32 rd(CPUState* c, u32 a) { return mem_read32(c, a); }

static void wr(CPUState* c, u32 a, u32 v) { mem_write32(c, a, v); }

static f64 lfs(CPUState* c, u32 a) { union { u32 u; f32 f; } x; x.u = mem_read32(c, a); return (f64)x.f; }

static void stfs(CPUState* c, u32 a, f64 v) { union { f32 f; u32 u; } x; x.f = (f32)v; mem_write32(c, a, x.u); }

static f64 lfd(CPUState* c, u32 a) {
    union { u64 u; f64 d; } x;
    x.u = ((u64)mem_read32(c, a) << 32) | mem_read32(c, a + 4);
    return x.d;
}

static void setf(CPUState* c, int n, f64 v) { c->fpr[n] = v; c->ps1[n] = v; }

static f64 round_to_single(f64 v) { return (f64)(f32)v; }

                    /* round to single */
/* the double a 0x43300000:lo word pair reads back as (lfd) */
static f64 magic(u32 hi, u32 lo) { union { u64 u; f64 d; } x; x.u = ((u64)hi << 32) | lo; return x.d; }

/* fmadds / fmsubs / fnmadds / fnmsubs: a * c (+|-) b, optionally negated, one rounding to single */
static f64 fma_s(CPUState* c, f64 a, f64 cc, f64 b, bool sub, bool neg) {
    f64 r = 0;
    if (!ppc_fma(c, a, cc, b, true, sub, neg, &r)) {                 /* not reached in practice */
        f64 t = a * cc;
        t = sub ? t - b : t + b;
        r = (f64)(f32)(neg ? -t : t);
    }
    return r;
}

static f64 fmadds(CPUState* c, f64 a, f64 cc, f64 b)  { return fma_s(c, a, cc, b, false, false); }

static f64 fnmadds(CPUState* c, f64 a, f64 cc, f64 b) { return fma_s(c, a, cc, b, false, true); }

static f64 fnmsubs(CPUState* c, f64 a, f64 cc, f64 b) { return fma_s(c, a, cc, b, true, true); }

/* fctiwz + stfd to `at`: both words of the converted double are stored (high word as the CPU makes
 * it); returns the low word (the integer) */
static u32 fctiwz_st(CPUState* c, u32 at, f64 v) {
    u64 r = 0;
    ppc_fctiw(c, v, true, &r);
    wr(c, at, (u32)(r >> 32));
    wr(c, at + 4, (u32)r);
    return (u32)r;
}

/* ---- constant-pool floats (GUEST_R2 - x), values read with tools/port_peek.py ---- */
enum {
    POOL_OVERLAY_MIN_ALPHA   = 0x5778,  /* f32 0.0: overlays with alpha <= this are skipped */
    POOL_F32_1_0             = 0x5774,  /* f32 1.0: default colour / opacity */
    POOL_LINE_ALPHA_SCALE    = 0x5780,  /* f32 24.0: alpha-to-byte scale of the line list */
    POOL_STRIP_ALPHA_SCALE   = 0x577C,  /* f32 64.0: alpha-to-byte scale of the tri strip */
    POOL_F32_255             = 0x5708,  /* f32 255.0: alpha 0..1 -> byte */
    POOL_STRIP_F1_ARG        = 0x5704,  /* f32 -1.5: f1 argument of DrawColoredStripRGBA */
    POOL_STRIP2D_F1_ARG      = 0x4F90,  /* f32 -120.0: f1 argument of DrawColoredStrip2D */
    POOL_CURVE_START_T       = 0x5238,  /* f32 0.0: first sample time of the dotted curve */
    POOL_IND_MTX_ZERO_ALT    = 0x535C,  /* f32 0.0: indirect matrix zero entries (Alt) */
    POOL_IND_MTX_HALF_ALT    = 0x5360,  /* f32 0.5: indirect matrix diagonal (Alt) */
    POOL_IND_MTX_ZERO_WARP   = 0x5348,  /* f32 0.0: indirect matrix zero entries (Warp) */
    POOL_IND_MTX_HALF_WARP   = 0x5328,  /* f32 0.5: indirect matrix diagonal (Warp) */
    POOL_VIEWPORT_ZERO       = 0x379C,  /* f32 0.0: viewport origin / near depth */
    POOL_PROJ_TRANSLATE_Z    = 0x377C,  /* f32 -20.0: z of the projected viewport matrix */
    POOL_ANGLE_PER_UNIT      = 0x378C,  /* f32 182.0444: 65536 / 360, degrees -> angle units */
    POOL_LIGHT_HALF          = 0x5438,  /* f32 0.5: light-perspective scale / offset */
    POOL_LIGHT_ASPECT        = 0x543C,  /* f32 1.1333: light-perspective aspect */
    POOL_LIGHT_NEG_HALF      = 0x5434,  /* f32 -0.5: light-perspective offset */
    POOL_SHADOW_ZERO         = 0x48B0,  /* f32 0.0: zero start position of the spot shadow */
    POOL_SHADOW_RADIUS_K     = 0x48AC,  /* f32 10.0: radius factor of the spot-shadow range test */
    POOL_SHADOW_CHILD_LIMIT  = 0x489C   /* f32 8000.0: limit passed to the child nodes */
};

/* ---- stack slots, object fields, constants of the functions below (names from this pass) ---- */
enum {
    STK_SWAP_W0 = 0x8, STK_SWAP_W1 = 0xC, STK_SWAP_W2 = 0x10, STK_SWAP_W3 = 0x14   /* copy of the 4 swap-table words */
};
enum {
    STK_FBQUAD_RECT1 = 0x10,   /* 2 words: copy of the rectangle at 0x803EB3CC */
    STK_FBQUAD_RECT1_B = 0x14,
    STK_FBQUAD_RECT0 = 0x8,    /* 2 words: copy of the rectangle at 0x803EB3D4 */
    STK_FBQUAD_RECT0_B = 0xC
};
enum {
    STK_LIGHT_COLOUR = 0x8,    /* material colour word passed to GXSetChanMatColor */
    STK_LIGHT_VIEW_B = 0xC,    /* second output of Camera_GetViewOffsetNorm */
    STK_LIGHT_VIEW_A = 0x10,   /* first output of Camera_GetViewOffsetNorm */
    STK_LIGHT_MTX = 0x14       /* the light perspective matrix (3x4 floats) */
};
#define SHADOW_FLAG_LIGHT_SETUP 0x80u   /* flags bit: build the light projection and TEV stages */
enum {
    STK_IND_MTX_A = 0x8, STK_IND_MTX_B = 0xC, STK_IND_MTX_C = 0x10,   /* the 2x3 indirect matrix: */
    STK_IND_MTX_D = 0x14, STK_IND_MTX_E = 0x18, STK_IND_MTX_F = 0x1C, /* {h 0 0 / 0 h 0}, h = 0.5 */
    STK_IND_TBL2 = 0x20,       /* copy of the 5-word table 0x80411858 (the scales) */
    STK_IND_TBL1 = 0x34        /* copy of the 5-word table 0x80411844 (the orders) */
};
enum {
    INDOBJ_TEXLIST_ALT = 0x2C, /* texture list of the SetupIndirectTextureAlt object */
    INDOBJ_TEXLIST = 0x38,     /* texture list word of the SetupIndirectWarpStages object */
    SCREEN_ANTIALIAS = 0x19, SCREEN_SAMPLE_PATTERN = 0x1A, SCREEN_VFILTER = 0x32 /* Nj screen record */
};
enum {
    STK_CURVE_P1 = 0x8,        /* sample at t + step */
    STK_CURVE_P0 = 0x14,       /* sample at t */
    CURVE_OBJ_POS = 0x38,      /* vec3: where the curve is drawn */
    CURVE_OBJ_ROT_Y = 0x60     /* angle: rotation about Y */
};
#define DOT_COLOUR 0xF0F0F0FFu  /* RGBA of the curve dots (both ends) */
enum {
    STK_SHADOW_MTX_POS = 0x8,  /* matrix translation read by 0x8038701C (z at +8) */
    STK_SHADOW_MTX_Z = 0x10,
    STK_SHADOW_NODE_POS = 0x14,/* vec3: running position + node position */
    STK_SHADOW_NODE_POS_Y = 0x18,
    STK_SHADOW_NODE_POS_Z = 0x1C,
    STK_SHADOW_PARENT_POS = 0x20, /* vec3: position of the parent */
    STK_SHADOW_PARENT_POS_Y = 0x24,
    STK_SHADOW_PARENT_POS_Z = 0x28
};
enum {
    SHNODE_MODEL = 0x4,        /* model (0 = none); model+0x20 = bounding radius */
    SHNODE_POS = 0x8,          /* vec3 position */
    SHNODE_POS_Y = 0xC,
    SHNODE_POS_Z = 0x10,
    SHNODE_ROT = 0x14,         /* vec3 angles */
    SHNODE_SCALE = 0x20,       /* vec3 */
    SHNODE_CHILD = 0x2C,
    SHNODE_SIBLING = 0x30,
    SHMODEL_RADIUS = 0x20
};
enum {
    SD_TEV_INIT_DONE = 0x4510, /* r13-x: byte, the one-time init of SD_TEV_OP_INDEX is done */
    SD_TEV_OP_INDEX = 0x4514,  /* r13-x: word, index into TEVOP_TABLE (set to 1) */
    SD_TEV_CONST_COLOUR = 0x6DDC, /* r13-x: word, colour passed to GXSetTevColor(3) */
    SD_STATE_TEXLIST = 0x3C18, /* r13-x: word, texture list of the TEV/texture setup (0 = none) */
    SD_COPY_FILTER_MODE = 0x6730 /* r13-x: word, last mode given to SetCopyFilterMode */
};
#define TEVOP_TABLE G_TEVOP_TABLE /* word table of GX TEV ops (0, 1, 3, 2, ...) */
enum {
    STK_LINE_WIDTHS = 0x8,     /* 2 widths (both = w) */
    STK_LINE_P0 = 0x10,        /* vec2 */
    STK_LINE_P1 = 0x18,        /* vec2 */
    STK_LINE_DESC = 0x20       /* descriptor {pts, widths, 0, 2}: 4 words */
};
enum {
    STK_TEV_COLOUR = 0x8       /* colour word passed to GXSetTevColor */
};
#define PROJ_POINT_ADDR G_PROJ_POINT_ADDR /* vec3 {0, 0, 0}: the point transformed by the current matrix */
#define PROJ_MAGIC_BIAS G_PROJ_MAGIC_BIAS /* f64 2^52 + 2^31: int -> float conversion bias */
#define F64_MAGIC_HI 0x43300000u    /* high word of 2^52: int -> float conversion trick */
#define NJ_FLAG_800000 0x800000u
#define NJ_FLAG_10 0x10u
enum {
    STK_VP_XFORM_X = 0x8,      /* CalcPoint result (screen x, y) */
    STK_VP_XFORM_Y = 0xC,
    STK_VP_POINT = 0x14,       /* copy of the point at PROJ_POINT_ADDR (3 words) */
    STK_VP_POINT_Y = 0x18,
    STK_VP_POINT_Z = 0x1C,
    STK_VP_CVT_W = 0x20,       /* fctiwz outputs and int->double conversion temps */
    STK_VP_CVT_H = 0x28,
    STK_VP_MAGIC_A = 0x30, STK_VP_MAGIC_A_LO = 0x34,
    STK_VP_MAGIC_B = 0x38, STK_VP_MAGIC_B_LO = 0x3C,
    STK_VP_MAGIC_C = 0x40, STK_VP_MAGIC_C_LO = 0x44,
    STK_VP_CVT_RX = 0x48,
    STK_VP_CVT_RY = 0x50
};
enum {
    VPOBJ_RECTS = 0x4,         /* array of 0x3C-byte rectangle entries */
    VPRECT_STRIDE = 0x3C,
    VPRECT_W = 0x8,            /* float: scissor width */
    VPRECT_H = 0xC,            /* float: scissor height */
    VPPARAM_ROT_X = 0x70,      /* float degrees */
    VPPARAM_ROT_Y = 0x74       /* float degrees */
};
enum {
    POOL_SCREEN_W_F = 0x3784,  /* f32 640.0: viewport width */
    POOL_SCREEN_H_F = 0x3780,  /* f32 480.0: viewport height */
    POOL_VIEWPORT_FAR = 0x37A0,/* f32 1.0: viewport far depth */
    POOL_F32_0_5 = 0x37A4,     /* f32 0.5 */
    POOL_LIGHT_MAT_COLOUR = 0x5458 /* u32 0xFF0000FF: light material colour */
};

/* Nj render-state flag set by the TEV/texture setup helpers (bit 0x80000, meaning not known) */
#define NJ_FLAG_80000 0x80000u

/* screen size in pixels */
#define SCREEN_W 0x280  /* 640 */
#define SCREEN_H 0x1E0  /* 480 */

/* Gfx_DrawFullScreenOverlayWithMaterial frame: descriptor words */
enum {
    STK_OVL_ARG0 = 0x8,        /* the first argument (a) */
    STK_OVL_DESC = 0xC,        /* descriptor passed to DrawFullScreenOverlay (pos.x, pos.y, ...) */
    STK_OVL_TABLE = 0x28       /* output of Table_SelectByThreshold */
};

/* Gfx_DrawColoredStrip2D_Thunk frame */
enum {
    STK_STRIP2D_COLOURS = 0x8, /* 4 colour words */
    STK_STRIP2D_DESC    = 0x18,/* descriptor {verts, colours, 0, 4} */
    STK_STRIP2D_VERTS   = 0x28 /* 4 vertices (x, y) */
};

/* Gfx_DrawColoredStripRGBA_Thunk frame */
enum {
    STK_STRIPRGBA_DESC    = 0x8,  /* descriptor {points, colours, 0, 6} */
    STK_STRIPRGBA_COLOURS = 0x18, /* 6 colour words */
    STK_STRIPRGBA_POINTS  = 0x30  /* 6 points (x, y) */
};

/* the GXSetTexCoordGen thunks (r3 = coord, r4 = type, r5 = source, r6 = matrix): the same call with
 * normalise = 0 (r7) and post-matrix 0x7D (r8) */
static void texcoordgen_thunk(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_GXSetTexCoordGen, ctx->gpr[3], ctx->gpr[4], ctx->gpr[5], ctx->gpr[6], 0, 0x7D);
}

/* ======================================================================================
 * GX TEV swap helpers, vector helpers, material setters
 * ====================================================================================== */

/* PSO3_Gx_SetTevSwapAlphaFromRed() (original: 0x8009EA70, 17 ins): swap table 1 = (r, r, r, a);
 * GXSetTevSwapMode(stage 0, table 0, table 0). Writes GX state. */
void port_Gx_SetTevSwapAlphaFromRed(CPUState* ctx) {
    guest_call(ctx, K_GXSetTevSwapModeTable, 1, 0, 0, 0, 3);
    ctx->gpr[3] = guest_call(ctx, K_GXSetTevSwapMode, 0, 0, 0);
}

/* PSO3_Gx_SetTevSwapMode_Thunk(n) (original: 0x8009EAB4, 26 ins): when (n & 0xFF) < 4 selects swap
 * table word [n] of the 4-word table at 0x803EB360: GXSetTevSwapMode(0, w, w). */
void port_Gx_SetTevSwapMode_Thunk(CPUState* ctx) {
    const u32 n = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    /* only the four table entries exist: n = 0..3 */
    if ((n & 0xFF) < 4) {
        /* copy the 4-word table to the stack */
        const u32 a = read_u32(ctx, K_SwapTab), b = read_u32(ctx, K_SwapTab + 4), c = read_u32(ctx, K_SwapTab + 8), d = read_u32(ctx, K_SwapTab + 0xC);
        write_u32(ctx, sp + STK_SWAP_W0, a); write_u32(ctx, sp + STK_SWAP_W1, b); write_u32(ctx, sp + STK_SWAP_W2, c); write_u32(ctx, sp + STK_SWAP_W3, d);
        /* pick the word for n and use it for both swap-table selectors of stage 0 */
        const u32 w = read_u32(ctx, sp + STK_SWAP_W0 + ((n << 2) & 0x3FC));
        ctx->gpr[3] = guest_call(ctx, K_GXSetTevSwapMode, 0, w, w);
    }
    port_frame_leave(ctx, 0x20);
}

/* PSO3_Gx_TexBufferSizeAndFlush(a, dst, src) (original: 0x800A12BC, 36 ins)
 * Calls the function pointers at r13-0x4C34 (dst, width, height) and r13-0x4C40 (dst, src, nested
 * buffer), then flushes the data cache for GXGetTexBufferSize(width, height, fmt 6, 0, 0) bytes
 * starting at the nested-20 buffer. Indirect calls: runs whatever those pointers hold. */
void port_Gx_TexBufferSizeAndFlush(CPUState* ctx) {
    const u32 dst = ctx->gpr[4], src = ctx->gpr[5];
    guest_call(ctx, read_u32(ctx, SD(-0x4C34)), dst, read_u32(ctx, SD(-0x583C)), read_u32(ctx, SD(-0x5838)));
    const u32 nested = guest_call(ctx, K_Global_GetNested20);
    guest_call(ctx, read_u32(ctx, SD(-0x4C40)), dst, src, nested);
    const u32 size = guest_call(ctx, K_GXGetTexBufferSize, read_u32(ctx, SD(-0x583C)) & 0xFFFF, read_u32(ctx, SD(-0x5838)) & 0xFFFF, 6, 0, 0);
    const u32 buf = guest_call(ctx, K_Global_GetNested20);
    ctx->gpr[3] = guest_call(ctx, K_DCFlushRangeNoSync, buf, size);
}

/* PSO3_Gx_DrawFramebufferTexQuad_Thunk() (original: 0x800A13F4, 25 ins): copies the two 2-word
 * rectangles at 0x803EB3CC (-> sp+0x10) and 0x803EB3D4 (-> sp+8), calls DrawFramebufferTexQuad(-1,
 * rect1, rect0, 0); returns 1. Draws (GX). */
#if PSO_THIS_BUILD == PSO_BUILD_NTSC
/* NTSC-U body (0x800A11BC): a different routine from the PAL one. When the word at arg+0x58 is >= 2 it calls 0x80032094 with
 * (-1, 0) and f1 = the pool constant r2-0x6DF0, and it always returns 1. */
void port_Gx_DrawFramebufferTexQuad_Thunk(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    if (g_s32(ctx, arg + 0x58) >= 2) {
        ctx->fpr[1] = (f64)g_f32(ctx, GUEST_R2 - 0x6DF0);
        ctx->ps1[1] = ctx->fpr[1];
        guest_call(ctx, 0x80032094u, 0xFFFFFFFFu, 0);
    }
    ctx->gpr[3] = 1;
}
#else
void port_Gx_DrawFramebufferTexQuad_Thunk(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x20);
    /* read the two rectangles (2 words each) from the data table */
    const u32 a = read_u32(ctx, G_FBTEXQUAD_COORD_A), b = read_u32(ctx, G_FBTEXQUAD_COORD_B), c = read_u32(ctx, G_FBTEXQUAD_COORD_C), d = read_u32(ctx, G_FBTEXQUAD_COORD_D);
    write_u32(ctx, sp + STK_FBQUAD_RECT1, a);
    write_u32(ctx, sp + STK_FBQUAD_RECT1_B, b);
    write_u32(ctx, sp + STK_FBQUAD_RECT0, c);
    write_u32(ctx, sp + STK_FBQUAD_RECT0_B, d);
    /* draw the framebuffer texture quad (-1 = default), return 1 */
    guest_call(ctx, K_Gx_DrawFramebufferTexQuad, 0xFFFFFFFFu, sp + STK_FBQUAD_RECT1, sp + STK_FBQUAD_RECT0, 0);
    ctx->gpr[3] = 1;
    port_frame_leave(ctx, 0x20);
}
#endif

/* PSO3_Gx_SetBlendAndTevSwap() (original: 0x8014F374, 17 ins): when the u16 at r13-0x4FCC is >= 2:
 * 0x80391FB8(), src-alpha blend, TEV swap alpha-from-red. Writes GX state. */
void port_Gx_SetBlendAndTevSwap(CPUState* ctx) {
    if (read_u16(ctx, SD(-0x4FCC)) >= 2) {
        guest_call(ctx, K_Nj_Func80391FB8);
        guest_call(ctx, K_Nj_SetBlendSrcAlpha);
        ctx->gpr[3] = guest_call(ctx, PSO3_Gx_SetTevSwapAlphaFromRed_8009EA70);
    }
}

/* PSO3_Gfx_DrawLinesAndTriStrip(f1 alpha) (original: 0x80189620, 52 ins): 32 colour words
 * (alpha = r2-0x5780 * f1 as unsigned << 24 | 0x00FFFFA0) for a 16-point line list at 0x804079E8
 * (DrawLines3D(desc, 0x10, 5)), then the two colour words at 0x80465048 / +4 = (r2-0x577C * f1) |
 * 0x40404000 and DrawTriStrip(0x80465058, 4, 7). Draws (GX). */
void port_Gfx_DrawLinesAndTriStrip(CPUState* ctx) {
    const f32 a = (f32)ctx->fpr[1];
    const u32 sp = port_frame_enter(ctx, 0xB0);
    fset(ctx, 1, fmuls(read_toc_f32(ctx, -POOL_LINE_ALPHA_SCALE), a));
    u32 v = guest_call(ctx, K_cvt_fp2unsigned);
    const u32 col = (v << 24) | 0x00FF0000u | 0xFFA0u;
    for (u32 i = 0; i < 0x20; i++) write_u32(ctx, sp + 0x18 + 4 * i, col);
    write_u32(ctx, sp + 8, 0x804079E8u);
    write_u32(ctx, sp + 0xC, sp + 0x18);
    write_u32(ctx, sp + 0x10, 0);
    write_u32(ctx, sp + 0x14, 0x20);
    guest_call(ctx, K_Gfx_DrawLines3D, sp + 8, 0x10, 5);
    fset(ctx, 1, fmuls(read_toc_f32(ctx, -POOL_STRIP_ALPHA_SCALE), a));
    v = guest_call(ctx, K_cvt_fp2unsigned);
    const u32 c2 = v | 0x40400000u | 0x4000u;
    write_u32(ctx, G_GFX_TRISTRIP_COLORS + 4, c2);
    write_u32(ctx, G_GFX_TRISTRIP_COLORS, c2);
    ctx->gpr[3] = guest_call(ctx, K_Gfx_DrawTriStrip, G_GFX_TRISTRIP_PTR_TABLE, 4, 7);
    port_frame_leave(ctx, 0xB0);
}

/* PSO3_Gfx_DrawFullScreenOverlayWithMaterial(a, p, q, mat, f1) (original: 0x8018972C, 57 ins)
 * When mat.x (*(f32*)mat) > r2-0x5778: builds the overlay descriptor on the frame (a, p.x, p.y *
 * r13-0x74B8, r2-0x5774, q.x, q.y * r13-0x74B8, table pointer from Table_SelectByThreshold), copies the
 * colour block 0x8053D370 over 0x804A0660 (and back afterwards), sets the constant material `mat` and
 * draws DrawFullScreenOverlay(desc + 4, a, 0x22, f1). Draws (GX). */
void port_Gfx_DrawFullScreenOverlayWithMaterial(CPUState* ctx) {
    const u32 a = ctx->gpr[3], p = ctx->gpr[4], q = ctx->gpr[5], mat = ctx->gpr[6];
    const f32 f31 = (f32)ctx->fpr[1];
    const u32 sp = port_frame_enter(ctx, 0x50);
    write_u32(ctx, sp + STK_OVL_ARG0, a);
    if (!(getf(ctx, mat) <= read_toc_f32(ctx, -POOL_OVERLAY_MIN_ALPHA))) {
        const f32 k = getf(ctx, SD(-0x74B8));
        putf(ctx, sp + 0x14, read_toc_f32(ctx, -POOL_F32_1_0));
        putf(ctx, sp + STK_OVL_DESC, getf(ctx, p));
        putf(ctx, sp + 0x10, fmuls(k, getf(ctx, p + 4)));
        putf(ctx, sp + 0x18, getf(ctx, q));
        write_u32(ctx, sp + 0x24, G_CM_ICON_PVM_TEXLIST);
        putf(ctx, sp + 0x1C, fmuls(k, getf(ctx, q + 4)));
        fset(ctx, 1, k);
        guest_call(ctx, K_Table_SelectByThreshold, sp + STK_OVL_TABLE, sp + STK_OVL_ARG0);
        guest_call(ctx, K_ParticleCtrl_CopyRgba, G_GAME_RSTATE_BASE, G_NJ_ENV_VALUE);
        guest_call(ctx, K_Nj_SetConstantMaterial, mat);
        fset(ctx, 1, f31);
        guest_call(ctx, K_Gfx_DrawFullScreenOverlay, sp + STK_OVL_DESC, read_u32(ctx, sp + STK_OVL_ARG0), 0x22);
        ctx->gpr[3] = guest_call(ctx, K_ParticleCtrl_CopyRgba, G_NJ_ENV_VALUE, G_GAME_RSTATE_BASE);
    }
    port_frame_leave(ctx, 0x50);
}

/* PSO3_Gfx_DrawFullScreenOverlayWithMaterial_Thunk(r3, r4, r5, f1, f2 alpha, f3 colour) (original:
 * 0x80189810, 17 ins): when alpha (f2) is NOT <= the pool constant r2-0x5778, the overlay is drawn
 * with a material {f2, f3, f3, f3} built in the frame (+8..+0x14) passed as the 4th argument. */
void port_Gfx_DrawFullScreenOverlayWithMaterial_Thunk(CPUState* ctx) {
    const f64 limit = lfs(ctx, CONST_POOL_BELOW(POOL_OVERLAY_MIN_ALPHA));
    if (ctx->fpr[2] <= limit) return;                              /* fcmpo + cror: f2 <= f0 skips */
    const u32 sp = port_frame_enter(ctx, 0x20);
    stfs(ctx, sp + 8, ctx->fpr[2]);
    stfs(ctx, sp + 0x14, ctx->fpr[3]);
    stfs(ctx, sp + 0x10, ctx->fpr[3]);
    stfs(ctx, sp + 0xC, ctx->fpr[3]);
    ctx->gpr[3] = guest_call(ctx, K_DrawFullScreenOverlayWithMaterial, ctx->gpr[3], ctx->gpr[4], ctx->gpr[5], sp + 8);
    port_frame_leave(ctx, 0x20);
}

/* PSO3_Gfx_DrawFullScreenOverlayWithMaterial_Thunk2(r3, r4, r5, f1, f2) (original: 0x80189854, 13
 * ins): the same with f3 = the pool constant r2-0x5774, only when f2 is not <= r2-0x5778. */
void port_Gfx_DrawFullScreenOverlayWithMaterial_Thunk2(CPUState* ctx) {
    const f64 limit = lfs(ctx, CONST_POOL_BELOW(POOL_OVERLAY_MIN_ALPHA));
    if (ctx->fpr[2] <= limit) return;
    setf(ctx, 3, lfs(ctx, CONST_POOL_BELOW(POOL_F32_1_0)));
    ctx->gpr[3] = guest_call(ctx, PSO3_Gfx_DrawFullScreenOverlayWithMaterial_Thunk, ctx->gpr[3], ctx->gpr[4], ctx->gpr[5]);
}

/* PSO3_Gfx_DrawFullScreenOverlayWithMaterialViaThunk2(r3, r4, r5, f1) (original: 0x801898C8, 9 ins):
 * f2 = the pool constant r2-0x5774, then the Thunk2 above. */
void port_Gfx_DrawFullScreenOverlayWithMaterialViaThunk2(CPUState* ctx) {
    setf(ctx, 2, lfs(ctx, CONST_POOL_BELOW(POOL_F32_1_0)));
    ctx->gpr[3] = guest_call(ctx, PSO3_Gfx_DrawFullScreenOverlayWithMaterial_Thunk2, ctx->gpr[3], ctx->gpr[4], ctx->gpr[5]);
}

/* PSO3_Gfx_DrawColoredStripRGBA_Thunk(r4 origin vec2*, r5 colour, f1 t, f2 alpha) (original:
 * 0x8018A9AC, 53 ins, loops 2): builds 6 points origin + t * table[i] (the pairs at 0x80407BC0, fused
 * multiply-add) at frame+0x30, 6 colour words (colour with the top byte = cvt_fp2unsigned(k * alpha))
 * at frame+0x18 and a descriptor {points, colours, 0, 6} at frame+8, then Gfx_DrawColoredStripRGBA(
 * desc, 6, 6, 6, f1 = pool constant r2-0x5704). Host effect: draws (GX FIFO). */
void port_Gfx_DrawColoredStripRGBA_Thunk(CPUState* ctx) {
    static const u32 K_StripTable = G_STRIP_TABLE;
    const u32 org = ctx->gpr[4], colour = ctx->gpr[5];
    const f64 t = ctx->fpr[1], alpha = ctx->fpr[2];
    const u32 sp = port_frame_enter(ctx, 0x70);
    for (u32 i = 0; i < 6; i++) {                                   /* ctr = 6, r3 += 8 */
        const u32 o = i * 8;
        const f64 f4 = lfs(ctx, K_StripTable + o), f3 = lfs(ctx, K_StripTable + o + 4);
        f64 f0 = lfs(ctx, org);
        f0 = fmadds(ctx, t, f4, f0);
        stfs(ctx, sp + STK_STRIPRGBA_POINTS + o, f0);
        f0 = lfs(ctx, org + 4);
        f0 = fmadds(ctx, t, f3, f0);
        stfs(ctx, sp + STK_STRIPRGBA_POINTS + o + 4, f0);
    }
    setf(ctx, 1, round_to_single(lfs(ctx, CONST_POOL_BELOW(POOL_F32_255)) * alpha));
    const u32 a8 = guest_call(ctx, K_cvt_fp2unsigned);
    const u32 col = (colour & 0x00FFFFFFu) | ((a8 & 0xFFu) << 24);   /* rlwimi r5,r3,24,0,7 */
    for (u32 i = 0; i < 6; i++) wr(ctx, sp + STK_STRIPRGBA_COLOURS + 4 * i, col);
    wr(ctx, sp + 0xC, sp + STK_STRIPRGBA_COLOURS);
    wr(ctx, sp + 0x10, 0);
    wr(ctx, sp + 0x14, 6);
    wr(ctx, sp + STK_STRIPRGBA_DESC, sp + STK_STRIPRGBA_POINTS);
    setf(ctx, 1, lfs(ctx, CONST_POOL_BELOW(POOL_STRIP_F1_ARG)));
    ctx->gpr[3] = guest_call(ctx, PSO3_Gfx_DrawColoredStripRGBA, sp + STK_STRIPRGBA_DESC, 6, 6, 6);
    port_frame_leave(ctx, 0x70);
}

/* PSO3_Shadow_SetupLightMatrixAndTev(r3, r4, flags r5) (original: 0x80192438, 97 ins): with a camera
 * (r13-0x5DB8) and a texture list (r13-0x4E48): Camera_GetViewOffsetNorm(frame+0x10, frame+0xC); then
 * only when flags & 0x80: pushes a matrix, builds a GX light-perspective matrix (fov = k *
 * Camera_FovToShadowScale(); with the view offsets folded in when Global_Test5d9e() is nonzero) in
 * frame+0x14, concatenates it with the matrix at r13-0x31AC, sets TEV stage 1 (order 1,1,2,4; op 2),
 * texgen 1 (0x24), the material colour (chan 4 = the word r2-0x5458), TEV stage 0 (op 0), sets
 * render-state flag 0x80000 and the three Nj state helpers with 1. Host effect: GX state writes. */
void port_Shadow_SetupLightMatrixAndTev(CPUState* ctx) {
    const u32 flags = ctx->gpr[5];
    /* nothing to do without a camera or a texture list */
    if (rd(ctx, G_GAME_CAMERA_OBJ) == 0) return;
    if (rd(ctx, G_NJ_TEXLIST_C) == 0) return;
    const u32 sp = port_frame_enter(ctx, 0x60);
    /* view offsets: shift the projection centre of the light */
    guest_call(ctx, PSO3_Camera_GetViewOffsetNorm_8003134C, sp + STK_LIGHT_VIEW_A, sp + STK_LIGHT_VIEW_B);              /* Camera_GetViewOffsetNorm */
    if (flags & SHADOW_FLAG_LIGHT_SETUP) {
        /* light projection: fov (scaled by 0.9629, f32 0x80408688) -> perspective matrix */
        guest_call(ctx, K_Nj_PushMatrix);
        guest_call(ctx, PSO3_Camera_FovToShadowScale_80031B20);                              /* Camera_FovToShadowScale -> f1 */
        const f64 f31 = round_to_single(lfd(ctx, G_SHADOW_LIGHT_SCALE_F64) * ctx->fpr[1]);   /* fmul (double) then frsp */
        const u32 t = guest_call(ctx, PSO3_Global_Test5d9e_8001E1BC);                /* Global_Test5d9e */
        if (t != 0) {
            const f64 f3 = lfs(ctx, CONST_POOL_BELOW(POOL_LIGHT_HALF));
            const f64 f2 = lfs(ctx, sp + STK_LIGHT_VIEW_A);
            const f64 f0 = lfs(ctx, sp + STK_LIGHT_VIEW_B);
            const f64 f5 = round_to_single(f3 - f2);
            const f64 f6 = round_to_single(f3 - f0);
            ctx->fpr[1] = f31;
            setf(ctx, 2, lfs(ctx, CONST_POOL_BELOW(POOL_LIGHT_ASPECT)));
            setf(ctx, 3, f3);
            setf(ctx, 4, lfs(ctx, CONST_POOL_BELOW(POOL_LIGHT_NEG_HALF)));
            setf(ctx, 5, f5);
            setf(ctx, 6, f6);
            guest_call(ctx, K_MTXLightPerspective, sp + STK_LIGHT_MTX);
        } else {
            const f64 f3 = lfs(ctx, CONST_POOL_BELOW(POOL_LIGHT_HALF));
            ctx->fpr[1] = f31;
            setf(ctx, 2, lfs(ctx, CONST_POOL_BELOW(POOL_LIGHT_ASPECT)));
            setf(ctx, 3, f3);
            ctx->fpr[5] = f3;                                       /* fmr: ps0 only */
            setf(ctx, 4, lfs(ctx, CONST_POOL_BELOW(POOL_LIGHT_NEG_HALF)));
            ctx->fpr[6] = f3;
            guest_call(ctx, K_MTXLightPerspective, sp + STK_LIGHT_MTX);
        }
        /* fold it into the current matrix, then set TEV stage 1 (shadow texture) and stage 0 */
        const u32 m = rd(ctx, G_NJ_CURRENT);
        guest_call(ctx, K_MTXConcat, sp + STK_LIGHT_MTX, m, m);
        guest_call(ctx, K_Nj_State_0FBC, 2);
        guest_call(ctx, K_Nj_PopMatrix);
        guest_call(ctx, K_Nj_State_0F84, 2);
        guest_call(ctx, K_GXSetTevOrder, 1, 1, 2, 4);
        guest_call(ctx, K_GXSetTevOp, 1, 2);
        guest_call(ctx, PSO3_Gx_SetTexCoordGen_Thunk6, 1, 0, 0, 0x24);               /* texcoord gen thunk */
        wr(ctx, sp + STK_LIGHT_COLOUR, rd(ctx, CONST_POOL_BELOW(POOL_LIGHT_MAT_COLOUR)));
        guest_call(ctx, K_GXSetChanMatColor, 4, sp + STK_LIGHT_COLOUR);
        guest_call(ctx, K_GXSetTevOrder, 0, 0, 0, 4);
        guest_call(ctx, K_GXSetTevOp, 0, 0);
        /* mark the state and switch the Nj state helpers on */
        wr(ctx, NJ_STATE_FLAGS, rd(ctx, NJ_STATE_FLAGS) | NJ_FLAG_80000);
        guest_call(ctx, K_Nj_State_AFAC, 1);
        guest_call(ctx, K_Nj_State_AF98, 1);
        guest_call(ctx, K_Nj_State_AF90, 1);
    }
    port_frame_leave(ctx, 0x60);
}

/* PSO3_Gx_SetTexCoordGen_Thunk6 / 5 / 4 / 2 / (plain), originals: 0x801925BC, 0x801981B0, 0x801C0460,
 * 0x802C7504, 0x802E7284 (10 ins each): GXSetTexCoordGen(r3, r4, r5, r6, 0, 0x7D). Host effect: GX FIFO. */
void port_Gx_SetTexCoordGen_Thunk6(CPUState* ctx) { texcoordgen_thunk(ctx); }

void port_Gx_SetTexCoordGen_Thunk5(CPUState* ctx) { texcoordgen_thunk(ctx); }

void port_Gx_SetTexCoordGen_Thunk4(CPUState* ctx) { texcoordgen_thunk(ctx); }

void port_Gx_SetTexCoordGen_Thunk2(CPUState* ctx) { texcoordgen_thunk(ctx); }

void port_Gx_SetTexCoordGen_Thunk(CPUState* ctx) { texcoordgen_thunk(ctx); }

/* PSO3_Gx_SetTevDirectAndIndStages(r3, flag r4) (original: 0x80196334, 18 ins): GXSetTevDirect(flag ?
 * 1 : 0), GXSetNumIndStages(0), the unnamed 0x8038AF98(0). Host effect: GX state. */
void port_Gx_SetTevDirectAndIndStages(CPUState* ctx) {
    guest_call(ctx, K_GXSetTevDirect, ctx->gpr[4] != 0 ? 1 : 0);
    guest_call(ctx, K_GXSetNumIndStages, 0);
    ctx->gpr[3] = guest_call(ctx, K_Nj_State_AF98, 0);
}

/* PSO3_Gx_SetupIndirectTextureAlt(obj r3, r4, tex r5, mode r6) (original: 0x80196524, 78 ins): only
 * for (mode & 0xFF) < 5. Copies two 5-word tables (0x80411844 -> frame+0x34, 0x80411858 -> frame+0x20),
 * then GXSetNumIndStages(1), GXSetIndTexOrder(0, table1[2], 5), GXSetIndTexCoordScale(0, s, s) with
 * s = the word at frame+0x20 + ((mode * 4) & 0x3FC), GXSetTevIndWarp(1,0,0,0,1), the 2x3 indirect
 * matrix (r2-0x5360 / r2-0x535C) at frame+8 via GXSetIndTexMtx(1, m, 1), then
 * Nj_SetTexList(obj+0x2C) and Nj_LoadTexNum(0, tex, tex, 5). Host effect: GX state. */
void port_Gx_SetupIndirectTextureAlt(CPUState* ctx) {
    const u32 obj = ctx->gpr[3], tex = ctx->gpr[5], mode = ctx->gpr[6];
    if ((mode & 0xFFu) >= 5) return;
    const u32 sp = port_frame_enter(ctx, 0x60);
    /* copy the two 5-word tables to the stack */
    static const u32 K_Tbl1 = 0x80411844u, K_Tbl2 = G_GX_INDIRECT_TEX_TABLE_B;
    wr(ctx, sp + STK_IND_TBL1, rd(ctx, K_Tbl1));
    wr(ctx, sp + STK_IND_TBL1 + 4, rd(ctx, K_Tbl1 + 4));
    wr(ctx, sp + STK_IND_TBL1 + 8, rd(ctx, K_Tbl1 + 8));
    wr(ctx, sp + STK_IND_TBL1 + 12, rd(ctx, K_Tbl1 + 12));
    wr(ctx, sp + STK_IND_TBL1 + 16, rd(ctx, K_Tbl1 + 16));
    wr(ctx, sp + STK_IND_TBL2, rd(ctx, K_Tbl2));
    wr(ctx, sp + STK_IND_TBL2 + 4, rd(ctx, K_Tbl2 + 4));
    wr(ctx, sp + STK_IND_TBL2 + 8, rd(ctx, K_Tbl2 + 8));
    wr(ctx, sp + STK_IND_TBL2 + 12, rd(ctx, K_Tbl2 + 12));
    wr(ctx, sp + STK_IND_TBL2 + 16, rd(ctx, K_Tbl2 + 16));
    /* one indirect stage: order from table 1, coordinate scale from table 2[mode] */
    guest_call(ctx, K_GXSetNumIndStages, 1);
    guest_call(ctx, K_GXSetIndTexOrder, 0, rd(ctx, sp + STK_IND_TBL1 + 8), 5);
    const u32 s = rd(ctx, sp + STK_IND_TBL2 + ((mode << 2) & 0x3FCu));
    guest_call(ctx, K_GXSetIndTexCoordScale, 0, s, s);
    guest_call(ctx, K_GXSetTevIndWarp, 1, 0, 0, 0, 1);
    /* indirect matrix {0.5 0 0 / 0 0.5 0}, then load the texture */
    const f64 f0 = lfs(ctx, CONST_POOL_BELOW(POOL_IND_MTX_ZERO_ALT)), f1 = lfs(ctx, CONST_POOL_BELOW(POOL_IND_MTX_HALF_ALT));
    stfs(ctx, sp + STK_IND_MTX_B, f0);
    stfs(ctx, sp + STK_IND_MTX_A, f1);
    stfs(ctx, sp + STK_IND_MTX_C, f0);
    stfs(ctx, sp + STK_IND_MTX_D, f0);
    stfs(ctx, sp + STK_IND_MTX_E, f1);
    stfs(ctx, sp + STK_IND_MTX_F, f0);
    guest_call(ctx, K_GXSetIndTexMtx, 1, sp + STK_IND_MTX_A, 1);
    guest_call(ctx, K_Nj_SetTexList, rd(ctx, obj + INDOBJ_TEXLIST_ALT));
    ctx->gpr[3] = guest_call(ctx, K_Nj_LoadTexNum, 0, tex, tex, 5);
    port_frame_leave(ctx, 0x60);
}

/* PSO3_Gx_SetTevDirectAndIndStages_Thunk(obj) (original: 0x801981D8, 10 ins):
 * SetTevDirectAndIndStages(obj+0x38's word, 0). */
void port_Gx_SetTevDirectAndIndStages_Thunk(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, PSO3_Gx_SetTevDirectAndIndStages, rd(ctx, ctx->gpr[3] + INDOBJ_TEXLIST), 0);
}

/* PSO3_Gx_SetupIndirectWarpStages(obj) (original: 0x80198200, 49 ins): GXSetNumTexGens(2),
 * GXSetNumIndStages(1), texcoord gen thunk (1,1,4,0x3C), GXSetIndTexOrder(0,1,1),
 * GXSetIndTexCoordScale(0,0,0), GXSetTevIndWarp(0,0,1,0,1), the indirect matrix (r2-0x5328 /
 * r2-0x5348) in frame+8 via GXSetIndTexMtx(1, m, 1), SetTexListAndLoadTexNum(obj+0x38's word, 1, 1).
 * Host effect: GX state. */
void port_Gx_SetupIndirectWarpStages(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x30);
    /* 2 texgens, 1 indirect stage fed by texcoord 1 */
    guest_call(ctx, K_GXSetNumTexGens, 2);
    guest_call(ctx, K_GXSetNumIndStages, 1);
    guest_call(ctx, PSO3_Gx_SetTexCoordGen_Thunk5_801981B0, 1, 1, 4, 0x3C);
    guest_call(ctx, K_GXSetIndTexOrder, 0, 1, 1);
    guest_call(ctx, K_GXSetIndTexCoordScale, 0, 0, 0);
    guest_call(ctx, K_GXSetTevIndWarp, 0, 0, 1, 0, 1);
    /* indirect matrix {0.5 0 0 / 0 0.5 0}, then load the texture list */
    const f64 f0 = lfs(ctx, CONST_POOL_BELOW(POOL_IND_MTX_ZERO_WARP)), f1 = lfs(ctx, CONST_POOL_BELOW(POOL_IND_MTX_HALF_WARP));
    stfs(ctx, sp + STK_IND_MTX_B, f0);
    stfs(ctx, sp + STK_IND_MTX_A, f1);
    stfs(ctx, sp + STK_IND_MTX_C, f0);
    stfs(ctx, sp + STK_IND_MTX_D, f0);
    stfs(ctx, sp + STK_IND_MTX_E, f1);
    stfs(ctx, sp + STK_IND_MTX_F, f0);
    guest_call(ctx, K_GXSetIndTexMtx, 1, sp + STK_IND_MTX_A, 1);
    ctx->gpr[3] = guest_call(ctx, PSO3_Nj_SetTexListAndLoadTexNum_801962EC, rd(ctx, obj + INDOBJ_TEXLIST), 1, 1);
    port_frame_leave(ctx, 0x30);
}

/* PSO3_Gfx_DrawDottedCurve(obj r3, motion r4, r5, f1 step) (original: 0x8019C504, 51 ins, loops 1):
 * samples the motion at t = start (r2-0x5238), t + step, ...: each iteration samples the point at t
 * (frame+0x14) and at t + step (frame+8; the call's result says whether the second is still inside),
 * and in a pushed matrix (translate obj+0x38, RotateY obj+0x60) calls Stub_Nop_EK(p0, p1, 0xF0F0F0FF,
 * 0xF0F0F0FF) (the dot draw, a no-op stub here). Stops when the second sample is no longer inside.
 * May not terminate if step is 0/negative and the sampler never reports "outside". */
void port_Gfx_DrawDottedCurve(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4], c = ctx->gpr[5];
    const f64 step = ctx->fpr[1];
    f64 t = lfs(ctx, CONST_POOL_BELOW(POOL_CURVE_START_T));
    const u32 sp = port_frame_enter(ctx, 0x60);
    u32 inside;
    do {
        /* sample the motion at t (the start of the segment) */
        ctx->fpr[1] = t;                                            /* fmr f1, f31: ps0 only */
        guest_call(ctx, K_NjMotion_SampleClamped, a, b, c, sp + STK_CURVE_P0);
        /* advance t by the step and sample the end of the segment; its result says if it is still inside */
        t = round_to_single(t + step);
        ctx->fpr[1] = t;                                            /* fmr f1, f31 */
        inside = guest_call(ctx, K_NjMotion_SampleClamped, a, b, c, sp + STK_CURVE_P1);
        /* draw the segment (a dot stub) at the object position and rotation */
        guest_call(ctx, K_Nj_PushMatrix);
        guest_call(ctx, K_Nj_Translate, a + CURVE_OBJ_POS);
        guest_call(ctx, K_Nj_RotateY, 0, rd(ctx, a + CURVE_OBJ_ROT_Y));
        guest_call(ctx, PSO3_Stub_Nop_EK, sp + STK_CURVE_P0, sp + STK_CURVE_P1, DOT_COLOUR, DOT_COLOUR);   /* Stub_Nop_EK */
        guest_call(ctx, K_Nj_PopMatrix);
    } while (inside != 0);
    port_frame_leave(ctx, 0x60);
}

/* PSO3_Gx_Flush2(x) (original: 0x801B1FD8, 8 ins): a tail call into the 4-instruction leaf at
 * 0x803433A8, which is abs(): r3 = |r3| (r4 = the sign mask, r0 = r4 ^ r3 are left behind). */
void port_Gx_Flush2(CPUState* ctx) {
    const u32 v = ctx->gpr[3];
    const u32 sign = (u32)((s32)v >> 31);
    ctx->gpr[4] = sign;
    ctx->gpr[0] = sign ^ v;
    ctx->gpr[3] = (sign ^ v) - sign;
}

/* PSO3_Gfx_DrawColoredStrip2D_Thunk(pos r3 vec2*, size r4 vec2*) (original: 0x801B48BC, 59 ins): the
 * quad (x, y) (x, y+h) (x+w, y+h) (x+w, y) in frame+0x28 with four colour words 0x8F in frame+8, a
 * descriptor {verts, colours, 0, 4} at frame+0x18 and Gfx_DrawColoredStrip2D(desc, 4, 7, colours, 0,
 * f1 = r2-0x4F90). Host effect: draws. */
void port_Gfx_DrawColoredStrip2D_Thunk(CPUState* ctx) {
    const u32 pos = ctx->gpr[3], size = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x50);
    const u32 c = 0x8F;
    const f64 x = lfs(ctx, pos), y = lfs(ctx, pos + 4);
    wr(ctx, sp + 0x1C, sp + STK_STRIP2D_COLOURS);
    wr(ctx, sp + 0x24, 4);
    wr(ctx, sp + STK_STRIP2D_DESC, sp + STK_STRIP2D_VERTS);
    wr(ctx, sp + 0x20, 0);
    stfs(ctx, sp + STK_STRIP2D_VERTS, x);
    stfs(ctx, sp + 0x2C, y);
    wr(ctx, sp + STK_STRIP2D_COLOURS, c);
    stfs(ctx, sp + 0x30, lfs(ctx, pos));
    stfs(ctx, sp + 0x34, round_to_single(lfs(ctx, pos + 4) + lfs(ctx, size + 4)));
    wr(ctx, sp + 0xC, c);
    stfs(ctx, sp + 0x38, round_to_single(lfs(ctx, pos) + lfs(ctx, size)));
    stfs(ctx, sp + 0x3C, round_to_single(lfs(ctx, pos + 4) + lfs(ctx, size + 4)));
    wr(ctx, sp + 0x10, c);
    stfs(ctx, sp + 0x40, round_to_single(lfs(ctx, pos) + lfs(ctx, size)));
    stfs(ctx, sp + 0x44, lfs(ctx, pos + 4));
    wr(ctx, sp + 0x14, c);
    setf(ctx, 1, lfs(ctx, CONST_POOL_BELOW(POOL_STRIP2D_F1_ARG)));
    ctx->gpr[3] = guest_call(ctx, PSO3_Gfx_DrawColoredStrip2D_800FC024, sp + STK_STRIP2D_DESC, 4, 7, sp + STK_STRIP2D_COLOURS, 0);
    port_frame_leave(ctx, 0x50);
}

/* PSO3_Shadow_DrawSpotShadow(r3, node r4, parent pos r5 (or 0), f1 limit) (original: 0x801DD54C, 81
 * ins, loops 1): walks a node tree (siblings +0x30, children +0x2C). The running position (frame+0x20)
 * starts as a copy of *r5 (or zero); per node: frame+0x14 = it + node.pos (fadds each), push matrix,
 * translate / rotate / scale, the unnamed 0x8038701C(0, frame+8) reads the matrix translation, and
 * when the model's radius test passes (z < R, -(k*R) + limit < z) the spot projection is set
 * (Shadow_SetupSpotProjection(frame+0x14, node+0x14)), the model drawn (Nj_DrawModel) and
 * Shadow_Disable called. Children are recursed with f1 = r2-0x489C and the new position. Host effect:
 * draws (GX state + FIFO). */
void port_Shadow_DrawSpotShadow(CPUState* ctx) {
    static const u32 K_Shadow_SetupSpotProjection = PSO3_Shadow_SetupSpotProjection, K_Shadow_Disable = PSO3_Shadow_Disable;
    const u32 arg0 = ctx->gpr[3];
    u32 n = ctx->gpr[4];
    const u32 parent = ctx->gpr[5];
    const f64 limit = ctx->fpr[1];                                  /* f31 */
    const u32 sp = port_frame_enter(ctx, 0x50);
    /* start position: the parent position, or zero for the root */
    if (parent != 0) {
        guest_call(ctx, K_Vec3_Copy, sp + STK_SHADOW_PARENT_POS, parent);
    } else {
        const f64 z = lfs(ctx, CONST_POOL_BELOW(POOL_SHADOW_ZERO));
        stfs(ctx, sp + STK_SHADOW_PARENT_POS_Z, z);
        stfs(ctx, sp + STK_SHADOW_PARENT_POS_Y, z);
        stfs(ctx, sp + STK_SHADOW_PARENT_POS, z);
    }
    while (n != 0) {
        /* node position = running position + node.pos (component-wise) */
        guest_call(ctx, K_Vec3_Copy, sp + STK_SHADOW_NODE_POS, sp + STK_SHADOW_PARENT_POS);
        f64 f1 = lfs(ctx, sp + STK_SHADOW_NODE_POS);
        f64 f0 = lfs(ctx, n + SHNODE_POS);
        const f64 f2 = lfs(ctx, sp + STK_SHADOW_NODE_POS_Y);
        f0 = round_to_single(f1 + f0);
        f1 = lfs(ctx, sp + STK_SHADOW_NODE_POS_Z);
        stfs(ctx, sp + STK_SHADOW_NODE_POS, f0);
        f0 = lfs(ctx, n + SHNODE_POS_Y);
        f0 = round_to_single(f2 + f0);
        stfs(ctx, sp + STK_SHADOW_NODE_POS_Y, f0);
        f0 = lfs(ctx, n + SHNODE_POS_Z);
        f0 = round_to_single(f1 + f0);
        stfs(ctx, sp + STK_SHADOW_NODE_POS_Z, f0);
        /* node transform, then read the matrix translation */
        guest_call(ctx, K_Nj_PushMatrix);
        guest_call(ctx, K_Nj_Translate, n + SHNODE_POS);
        guest_call(ctx, K_Nj_RotateXYZ, n + SHNODE_ROT, 0);
        guest_call(ctx, K_Nj_ScaleV, n + SHNODE_SCALE);
        guest_call(ctx, 0x8038701Cu, 0, sp + STK_SHADOW_MTX_POS);
        /* draw the shadow only if the node is in range of the limit */
        u32 model = rd(ctx, n + SHNODE_MODEL);
        if (model != 0) {
            const f64 z = lfs(ctx, sp + STK_SHADOW_MTX_Z);
            const f64 radius = lfs(ctx, model + SHMODEL_RADIUS);
            if (z < radius) {
                const f64 g = fnmadds(ctx, lfs(ctx, CONST_POOL_BELOW(POOL_SHADOW_RADIUS_K)), radius, limit);
                if (g < z) {
                    guest_call(ctx, K_Shadow_SetupSpotProjection, sp + STK_SHADOW_NODE_POS, n + SHNODE_ROT);
                    guest_call(ctx, K_Nj_DrawModel, rd(ctx, n + SHNODE_MODEL));
                    guest_call(ctx, K_Shadow_Disable);
                }
            }
        }
        /* recurse into the children with the fixed limit (f1 = 8000.0) */
        const u32 child = rd(ctx, n + SHNODE_CHILD);
        if (child != 0) {
            setf(ctx, 1, lfs(ctx, CONST_POOL_BELOW(POOL_SHADOW_CHILD_LIMIT)));
            guest_call(ctx, PSO3_Shadow_DrawSpotShadow, arg0, child, sp + STK_SHADOW_NODE_POS);
        }
        guest_call(ctx, K_Nj_PopMatrix);
        n = rd(ctx, n + SHNODE_SIBLING);
    }
    port_frame_leave(ctx, 0x50);
}

/* PSO3_Gx_SetupTevStagesA() (original: 0x802119CC, 43 ins): the one-time init of the globals (byte
 * r13-0x4510 == 0 -> word r13-0x4514 = 1, byte = 1), GXSetTevOrder(2,2,2,4), GXSetTevOp(2, the op at
 * table 0x804742E0[word r13-0x4514]), GXSetTevColor(3, the colour word r13-0x6DDC via frame+8),
 * GXSetTevColorIn(2, 0xF, 0, 6, 0xF), GXSetTevColorOp(2, 0, 0, 0, 1, 0). Host effect: GX state. */
void port_Gx_SetupTevStagesA(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* one-time init of the op index */
    if ((mem_read8(ctx, SMALL_DATA_BELOW(SD_TEV_INIT_DONE)) & 0xFFu) == 0) {
        wr(ctx, SMALL_DATA_BELOW(SD_TEV_OP_INDEX), 1);
        mem_write8(ctx, SMALL_DATA_BELOW(SD_TEV_INIT_DONE), 1);
    }
    /* TEV stage 2: order, op from the table, constant colour, colour input / output */
    guest_call(ctx, K_GXSetTevOrder, 2, 2, 2, 4);
    const u32 idx = rd(ctx, SMALL_DATA_BELOW(SD_TEV_OP_INDEX));
    const u32 op = rd(ctx, TEVOP_TABLE + (idx << 2));
    guest_call(ctx, K_GXSetTevOp, 2, op);
    wr(ctx, sp + STK_TEV_COLOUR, rd(ctx, SMALL_DATA_BELOW(SD_TEV_CONST_COLOUR)));
    guest_call(ctx, K_GXSetTevColor, 3, sp + STK_TEV_COLOUR);
    guest_call(ctx, K_GXSetTevColorIn, 2, 0xF, 0, 6, 0xF);
    ctx->gpr[3] = guest_call(ctx, K_GXSetTevColorOp, 2, 0, 0, 0, 1, 0);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_Gx_SetTexCoordGenViaThunk3B() (original: 0x80211A78, 12 ins): the texcoord gen thunk at
 * 0x80212A08 with (2, 0, 0, 0x3C). */
void port_Gx_SetTexCoordGenViaThunk3B(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, PSO3_Gx_SetTexCoordGen_Thunk3_80212A08, 2, 0, 0, 0x3C);
}

/* PSO3_Gfx_DrawClippedLineStrip(r3, pivot r4, a r5 vec2*, b r6 vec2*, w r7, f1 width) (original:
 * 0x802B4134, 41 ins): two points copied (Vec2_Copy) to frame+0x10 / frame+0x18 with a descriptor
 * {pts, widths, 0, 2} at frame+0x20 (both widths = r7); Ui_ClampAndScaleAboutPivot(r4, frame+0x10,
 * frame+0x18) and, when it returns nonzero, Gfx_DrawLineStrip2D(desc, 2, 1, f1). Host effect: draws. */
void port_Gfx_DrawClippedLineStrip(CPUState* ctx) {
    const u32 pivot = ctx->gpr[4], a = ctx->gpr[5], b = ctx->gpr[6], w = ctx->gpr[7];
    const f64 width = ctx->fpr[1];
    const u32 sp = port_frame_enter(ctx, 0x50);
    /* descriptor {pts, widths, 0, 2} */
    wr(ctx, sp + STK_LINE_DESC, sp + STK_LINE_P0);
    wr(ctx, sp + STK_LINE_DESC + 4, sp + STK_LINE_WIDTHS);
    wr(ctx, sp + STK_LINE_DESC + 8, 0);
    wr(ctx, sp + STK_LINE_DESC + 12, 2);
    wr(ctx, sp + STK_LINE_WIDTHS, w);
    wr(ctx, sp + STK_LINE_WIDTHS + 4, w);
    /* copy the two points, clamp them to the screen about the pivot */
    guest_call(ctx, K_Vec2_Copy, sp + STK_LINE_P0, a);
    guest_call(ctx, K_Vec2_Copy, sp + STK_LINE_P1, b);
    const u32 ok = guest_call(ctx, PSO3_Ui_ClampAndScaleAboutPivot, pivot, sp + STK_LINE_P0, sp + STK_LINE_P1);
    /* draw only if some of the line is left */
    if (ok != 0) {
        ctx->fpr[1] = width;                                        /* fmr f1, f31 */
        ctx->gpr[3] = guest_call(ctx, PSO3_Gfx_DrawLineStrip2D_800FBD6C, sp + STK_LINE_DESC, 2, 1);
    } else {
        ctx->gpr[3] = ok;
    }
    port_frame_leave(ctx, 0x50);
}

/* PSO3_Gx_ApplyScissorViewportAndAlphaZ() (original: 0x802B9EF0, 24 ins): the render-state flags
 * (r13-0x3194) = the saved word r13-0x58A8; Nj_PopMatrixN(1); Gx_ApplyAlphaZState(); GXSetScissor(0,
 * 0, 640, 480); GXSetViewport(k, k, r2-0x3784, r2-0x3780, k, r2-0x37A0) with k = r2-0x379C. Host
 * effect: GX state. */
void port_Gx_ApplyScissorViewportAndAlphaZ(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    wr(ctx, NJ_STATE_FLAGS, rd(ctx, G_GAME_SAVED_RENDER_MODE));
    guest_call(ctx, K_Nj_PopMatrixN, 1);
    guest_call(ctx, K_Gx_ApplyAlphaZState);
    guest_call(ctx, K_GXSetScissor, 0, 0, SCREEN_W, SCREEN_H);
    const f64 f1 = lfs(ctx, CONST_POOL_BELOW(POOL_VIEWPORT_ZERO));
    const f64 f3 = lfs(ctx, G_F32_640_0_3BBC);
    const f64 f4 = lfs(ctx, G_F64_1_84468E19);
    const f64 f6 = lfs(ctx, G_POOL_ONE_37A0);
    setf(ctx, 1, f1);
    ctx->fpr[2] = f1;
    setf(ctx, 3, f3);
    setf(ctx, 4, f4);
    ctx->fpr[5] = f1;
    setf(ctx, 6, f6);
    guest_call(ctx, K_GXSetViewport);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_Gx_DrawProjectedViewport(obj r3, index r4, params r5) (original: 0x802B9F50, 109 ins):
 * transforms the point {x, y, z} at 0x80420D38 by the current matrix (CalcPoint -> frame+8); the
 * rectangle entry = obj+4's array + index * 0x3C: its +8 / +0xC floats (truncated to ints:
 * xw / yh) give the scissor size and, with the transformed point, the GX viewport
 * (GXSetViewport(x - (...)*k, y, ..., r2-0x379C, r2-0x37A0)); GXSetScissor(cvt(point.x), cvt(point.y),
 * w, h); Gx_SetZModeAndCompLoc(); PushMatrixFrom(0); UnitMatrix(0); GXSetBlendMode(1, 4, 5, 0); the
 * saved flags word r13-0x58A8 = the state flags, state flags |= 0x800010; TranslateM(0, k, k,
 * r2-0x377C); RotateX(0, (int)(r2-0x378C * params+0x70)); RotateY(0, (int)(r2-0x378C *
 * params+0x74)). Host effect: GX state writes (viewport, scissor, blend). */
void port_Gx_DrawProjectedViewport(CPUState* ctx) {
    const u32 obj = ctx->gpr[3], idx = ctx->gpr[4], params = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x70);
    /* transform the fixed point by the current matrix */
    const u32 point = PROJ_POINT_ADDR;
    const u32 w0 = rd(ctx, point), w1 = rd(ctx, point + 4), w2 = rd(ctx, point + 8);
    wr(ctx, sp + STK_VP_POINT, w0);
    wr(ctx, sp + STK_VP_POINT_Y, w1);
    wr(ctx, sp + STK_VP_POINT_Z, w2);
    guest_call(ctx, K_Nj_CalcPoint, 0, sp + STK_VP_POINT, sp + STK_VP_XFORM_X);
    /* the rectangle entry: its size (truncated to ints) gives the scissor; with the point it gives the viewport */
    const u32 ent = rd(ctx, obj + VPOBJ_RECTS) + idx * VPRECT_STRIDE;
    const f64 bias = lfd(ctx, PROJ_MAGIC_BIAS);                         /* f9 */
    f64 f0 = lfs(ctx, ent + VPRECT_H);
    f64 f1 = lfs(ctx, ent + VPRECT_W);
    ctx->fpr[0] = f0;
    wr(ctx, sp + STK_VP_MAGIC_A, F64_MAGIC_HI);
    const f64 f4a = lfs(ctx, CONST_POOL_BELOW(POOL_SCREEN_W_F));
    const f64 f3a = lfs(ctx, CONST_POOL_BELOW(POOL_SCREEN_H_F));
    const u32 h = fctiwz_st(ctx, sp + STK_VP_CVT_H, f0);                    /* r28 */
    const f64 f7 = lfs(ctx, CONST_POOL_BELOW(POOL_F32_0_5));
    (void)f1;
    const u32 w = fctiwz_st(ctx, sp + STK_VP_CVT_W, lfs(ctx, ent + VPRECT_W));     /* r29 */
    const u32 r4 = h ^ 0x80000000u;
    const f64 px = lfs(ctx, sp + STK_VP_XFORM_X);
    wr(ctx, sp + STK_VP_MAGIC_A_LO, r4);
    const u32 r0 = w ^ 0x80000000u;
    f0 = magic(F64_MAGIC_HI, r4);
    wr(ctx, sp + STK_VP_MAGIC_B, F64_MAGIC_HI);
    f0 = round_to_single(f0 - bias);
    const f64 py = lfs(ctx, sp + STK_VP_XFORM_Y);
    wr(ctx, sp + STK_VP_MAGIC_B_LO, r0);
    const f64 f5 = lfs(ctx, CONST_POOL_BELOW(POOL_VIEWPORT_ZERO));
    const f64 f8a = round_to_single(f4a * f0);
    f0 = magic(F64_MAGIC_HI, r0);
    wr(ctx, sp + STK_VP_MAGIC_C_LO, r4);
    const f64 f4b = round_to_single(f0 - bias);
    const f64 f6 = lfs(ctx, CONST_POOL_BELOW(POOL_VIEWPORT_FAR));
    const f64 f3b = round_to_single(f8a / f3a);
    wr(ctx, sp + STK_VP_MAGIC_C, F64_MAGIC_HI);
    f0 = magic(F64_MAGIC_HI, r4);
    const f64 f8b = round_to_single(f3b - f4b);
    const f64 f4c = round_to_single(f0 - bias);
    const f64 vx = fnmsubs(ctx, f8b, f7, px);
    setf(ctx, 1, vx);
    setf(ctx, 2, py);
    setf(ctx, 3, f3b);
    setf(ctx, 4, f4c);
    setf(ctx, 5, f5);
    setf(ctx, 6, f6);
    guest_call(ctx, K_GXSetViewport);
    /* scissor: the transformed point (as unsigned ints) and the rectangle size */
    setf(ctx, 1, lfs(ctx, sp + STK_VP_XFORM_Y));
    const u32 cy = guest_call(ctx, K_cvt_fp2unsigned);
    setf(ctx, 1, lfs(ctx, sp + STK_VP_XFORM_X));
    const u32 cx = guest_call(ctx, K_cvt_fp2unsigned);
    guest_call(ctx, K_GXSetScissor, cx, cy, w, h);
    /* new matrix + blend; remember the old state flags and set the 2D-overlay flags */
    guest_call(ctx, K_Gx_SetZModeAndCompLoc);
    guest_call(ctx, K_Nj_PushMatrixFrom, 0);
    guest_call(ctx, K_Nj_UnitMatrix, 0);
    guest_call(ctx, K_GXSetBlendMode, 1, 4, 5, 0);
    const u32 flags = rd(ctx, NJ_STATE_FLAGS);
    wr(ctx, G_GAME_SAVED_RENDER_MODE, flags);
    wr(ctx, NJ_STATE_FLAGS, (flags | NJ_FLAG_800000) | NJ_FLAG_10);
    /* translate to (0, 0, -20), then rotate X and Y by the angles in params (degrees -> angle units) */
    setf(ctx, 1, lfs(ctx, CONST_POOL_BELOW(POOL_VIEWPORT_ZERO)));
    ctx->fpr[2] = ctx->fpr[1];                                     /* fmr f2, f1 */
    setf(ctx, 3, lfs(ctx, CONST_POOL_BELOW(POOL_PROJ_TRANSLATE_Z)));
    guest_call(ctx, K_Nj_TranslateM, 0);
    setf(ctx, 1, lfs(ctx, CONST_POOL_BELOW(POOL_ANGLE_PER_UNIT)));
    f0 = round_to_single(ctx->fpr[1] * lfs(ctx, params + VPPARAM_ROT_X));
    const u32 rx = fctiwz_st(ctx, sp + STK_VP_CVT_RX, f0);
    guest_call(ctx, K_Nj_RotateX, 0, rx);
    setf(ctx, 1, lfs(ctx, CONST_POOL_BELOW(POOL_ANGLE_PER_UNIT)));
    f0 = round_to_single(ctx->fpr[1] * lfs(ctx, params + VPPARAM_ROT_Y));
    const u32 ry = fctiwz_st(ctx, sp + STK_VP_CVT_RY, f0);
    ctx->gpr[3] = guest_call(ctx, K_Nj_RotateY, 0, ry);
    port_frame_leave(ctx, 0x70);
}

/* PSO3_Gx_ApplyBlendFogAlphaZ() (original: 0x802D1F04, 10 ins): Nj_SetBlendSrcAlpha(); Fog_Enable();
 * Gx_ApplyAlphaZState(). Host effect: GX state. */
void port_Gx_ApplyBlendFogAlphaZ(CPUState* ctx) {
    guest_call(ctx, K_Nj_SetBlendSrcAlpha);
    guest_call(ctx, K_Fog_Enable);
    ctx->gpr[3] = guest_call(ctx, K_Gx_ApplyAlphaZState);
}

/* PSO3_Gfx_ResetRenderStateForEffect(additive r3) (original: 0x802D1F2C, 20 ins): Fog_Disable();
 * Gfx_ResetZState(); Nj_SetTexListAndLoadTexNum3(); r3 != 0: Nj_SetAlphaBlendDefault() else
 * Nj_SetBlendSrcAlpha(); Nj_Load2DScreenMatrix(); Nj_Begin2DBlend(). Host effect: GX state. */
void port_Gfx_ResetRenderStateForEffect(CPUState* ctx) {
    const u32 flag = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    /* reset fog, depth and textures */
    guest_call(ctx, K_Fog_Disable);
    guest_call(ctx, K_Gfx_ResetZState);
    guest_call(ctx, PSO3_Nj_SetTexListAndLoadTexNum3_8003263C);
    /* blend: additive effect -> default alpha blend, else source alpha */
    if ((s32)flag != 0) guest_call(ctx, K_Nj_SetAlphaBlendDefault);
    else guest_call(ctx, K_Nj_SetBlendSrcAlpha);
    /* 2D screen matrix and 2D blend mode */
    guest_call(ctx, PSO3_Nj_Load2DScreenMatrix_80391318);                                   /* Nj_Load2DScreenMatrix */
    ctx->gpr[3] = guest_call(ctx, PSO3_Nj_Begin2DBlend_8039148C);                     /* Nj_Begin2DBlend */
    port_frame_leave(ctx, 0x10);
}

/* PSO3_Gx_SetupTevAndTex() (original: 0x802E71B4, 41 ins): when the texture list word r13-0x3C18 is
 * set: GXSetTevOrder(1,1,1,4), GXSetTevOp(1,2), texcoord gen thunk (1, 0xA, 0x13, 0x3C),
 * Nj_SetTexList(list), Nj_LoadTexNum(0,0,0,1), render-state flag |= 0x80000, and the four state
 * helpers 0x8038AFAC / AF98 / 0x80392A10 / 1C with 1. Host effect: GX state. */
void port_Gx_SetupTevAndTex(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    if (rd(ctx, SMALL_DATA_BELOW(SD_STATE_TEXLIST)) != 0) {
        /* TEV stage 1 with a generated texcoord, then load the texture */
        guest_call(ctx, K_GXSetTevOrder, 1, 1, 1, 4);
        guest_call(ctx, K_GXSetTevOp, 1, 2);
        guest_call(ctx, PSO3_Gx_SetTexCoordGen_Thunk, 1, 0xA, 0x13, 0x3C);
        guest_call(ctx, K_Nj_SetTexList, rd(ctx, SMALL_DATA_BELOW(SD_STATE_TEXLIST)));
        guest_call(ctx, K_Nj_LoadTexNum, 0, 0, 0, 1);
        /* mark the state and switch the Nj state helpers on */
        wr(ctx, NJ_STATE_FLAGS, rd(ctx, NJ_STATE_FLAGS) | NJ_FLAG_80000);
        guest_call(ctx, K_Nj_State_AFAC, 1);
        guest_call(ctx, K_Nj_State_AF98, 1);
        guest_call(ctx, K_Nj_State_9A10, 1);
        ctx->gpr[3] = guest_call(ctx, K_Nj_State_9A1C, 1);
    }
    port_frame_leave(ctx, 0x10);
}

/* PSO3_Gx_SetCopyFilterMode(mode r3) (original: 0x802E92E4, 14 ins): r13-0x6730 = mode;
 * GXSetCopyFilter(byte (r13-0x31EC)+0x19, p+0x1A, mode & 0xFF, p+0x32) with p = the word at
 * r13-0x31EC. Host effect: GX copy filter. */
void port_Gx_SetCopyFilterMode(CPUState* ctx) {
    const u32 mode = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    /* p = the screen object: sample pattern at +0x19, vertical filter at +0x32 */
    const u32 p = rd(ctx, G_NJ_SCREEN);
    wr(ctx, SMALL_DATA_BELOW(SD_COPY_FILTER_MODE), mode);
    const u32 aa = mem_read8(ctx, p + SCREEN_ANTIALIAS) & 0xFFu;
    /* apply the filter with the stored mode */
    ctx->gpr[3] = guest_call(ctx, K_GXSetCopyFilter, aa, p + SCREEN_SAMPLE_PATTERN, mode & 0xFFu, p + SCREEN_VFILTER);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_Gx_SetCopyFilterMode_Thunk() (original: 0x802E9330, 11 ins): r13-0x6730 = 1, then
 * SetCopyFilterMode(1). */
void port_Gx_SetCopyFilterMode_Thunk(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    wr(ctx, G_GX_COPY_FILTER_MODE, 1);
    ctx->gpr[3] = guest_call(ctx, PSO3_Gx_SetCopyFilterMode, 1);
    port_frame_leave(ctx, 0x10);
}
