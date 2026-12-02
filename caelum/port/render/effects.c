/* effects.c - render: 50 port(s), split out of hand_drwa.c, hand_drwc.c, hand_scra.c, render_draw.c; the original headers are in
 * caelum/port/_split_done/. See port.h for the rules of a port. */

#include "port.h"

#include "layout.h"

#include <stdlib.h>

#include <stdio.h>

/* register-level float ops, lanes as the recompiler sets them (single ops: both; fmr / fneg: ps0) */
#define R_LFS(d, a)        set_both(ctx, d, (f64)g_f32(ctx, a))

#define R_STFS(s, a)       st_f32(ctx, a, (f32)ctx->fpr[s])

#define R_FMR(d, s)        (ctx->fpr[d] = ctx->fpr[s])

#define R_FMULS(d, a, b)   set_both(ctx, d, (f64)fm(ctx->fpr[a], ctx->fpr[b]))

#define R_FADDS(d, a, b)   set_both(ctx, d, (f64)fa(ctx->fpr[a], ctx->fpr[b]))

#define R_FSUBS(d, a, b)   set_both(ctx, d, (f64)fs(ctx->fpr[a], ctx->fpr[b]))

#define R_FDIVS(d, a, b)   set_both(ctx, d, (f64)fd(ctx->fpr[a], ctx->fpr[b]))

  /* (size) -> block or 0 */
static const u32 K_SysAlloc         = PSO3_SysAlloc_8002C654;

/* ---- END OF PORTS (skipped functions are listed below) ---- */
/* SKIPPED (not ported):
 *   0x8000EE20 PSO3_GameMain             the forever game loop (scene state-table driver, per-state
 *                                        callbacks through ctr); a port would run the whole game inside one
 *                                        host guest call (dispatch budget, thread switches).
 *   0x8001C990 PSO3_TBinModel_LoadByName 385 instructions: reads whole model files through TGStream with
 *                                        Frame_RunForever / blocking sector reads, PRS decompress, GVR
 *                                        upload; reads callee-saved r21..r31 across blocking calls.
 *   0x8002B534 PSO3_Snapshot_CaptureAndSave  434 instructions: runs its own Frame_End render loop, memory
 *                                        card writes with blocking error screens and sends a network packet.
 *   0x8004C404 PSO3_Loader_WaitIdleFrames   loops Disc_DrawStatusScreen + Frame_End until the disc screen
 *                                        is done: a blocking per-frame wait that cannot run nested. */

/* ---- callee addresses ---- */
static const u32 K_TObject_Ctor        = PSO3_TObject_Ctor_80134A60;

   /* (this, parent) */
static const u32 K_TObject_Dtor        = PSO3_TObject_Dtor;

   /* (this, 0) */
static const u32 K_Heap_Alloc          = PSO3_Heap_Alloc_80134514;

   /* (size) */
static const u32 K_Heap_Free           = PSO3_Heap_Free;

static const u32 K_TObject_RenderChildren = PSO3_TObject_RenderChildren_80134750;

static const u32 K_TObject_UpdateChildren = PSO3_TObject_UpdateChildren_801347B0;

static const u32 K_UIObject_MarkForDelete = PSO3_UIObject_MarkForDelete_80017B74;

static const u32 K_Object_SetScaleFields = PSO3_Object_SetScaleFields;

static const u32 K_DrawLineTask_ForEachMatch = PSO3_DrawLineTask_ForEachMatch;

static const u32 K_DrawLineTask_Create = PSO3_TAdDrawLineTask_Create;

static const u32 K_DrawLineCtrl_SetWidthAll = PSO3_TAdDrawLineCtrl_SetWidthAll;

static const u32 K_DrawLineCtrl_Ctor   = PSO3_TAdDrawLineCtrl_Ctor;

static const u32 K_DrawLineTask_Ctor   = PSO3_TAdDrawLineTask_Ctor;

static const u32 K_Object_ProcessFlag  = PSO3_Object_ProcessFlag;

static const u32 K_Gx_SetZModeAndCompLoc = PSO3_Gx_SetZModeAndCompLoc_8009EECC;

static const u32 K_Gx_ApplyAlphaZState = PSO3_Gx_ApplyAlphaZState_8009F09C;

static const u32 K_Scene_GetCurrent    = PSO3_Scene_GetCurrent_8000E9C8;

static const u32 K_DrawLineCtrl_GetInstance = PSO3_TAdDrawLineCtrl_GetInstance;

static const u32 K_Nj_SetBlendSrcAlpha = PSO3_Nj_SetBlendSrcAlpha_8009F584;

static const u32 K_Nj_Draw2DSprites    = PSO3_Nj_Draw2DSprites;

static const u32 K_DrawLineTask_ClearFlag10 = PSO3_TAdDrawLineTask_ClearFlag10_80018220;

static const u32 K_DrawLineTask_SetFlag4 = PSO3_TAdDrawLineTask_SetFlag4;

static const u32 K_DrawLineTask_CopyRecord2C = PSO3_TAdDrawLineTask_CopyRecord2C;

static const u32 K_Struct10_CopyFloatsWord = PSO3_Struct10_CopyFloatsWord;

static const u32 K_UIObject_SetFlag0x10 = PSO3_UIObject_SetFlag0x10_80018538;

static const u32 K_sqrtf               = PSO3_sqrtf_80015100;

static const u32 K_Nj_PushMatrix       = PSO3_Nj_PushMatrix_803881B4;

static const u32 K_Nj_PopMatrix        = PSO3_Nj_PopMatrix_80388200;

static const u32 K_Nj_RotateY          = PSO3_Nj_RotateY_80387898;

static const u32 K_Nj_Begin2D          = PSO3_Nj_Begin2D_8038D610;

static const u32 K_Nj_End2D            = PSO3_Nj_End2D_8038D650;

static const u32 K_Nj_DrawSpriteQuad   = PSO3_Nj_DrawSpriteQuad_8038D670;

static const u32 K_Nj_SetSpriteTexAndColor = PSO3_Nj_SetSpriteTexAndColor_8038D904;

static const u32 K_Nj_SetTexList       = PSO3_Nj_SetTexList_80388E20;

static const u32 K_Nj_SetTexListIfNotNull = PSO3_Nj_SetTexListIfNotNull_80149E50;

static const u32 K_cvt_fp2unsigned     = SDK___cvt_fp2unsigned;

static const u32 K_FontSmall_DrawString = PSO3_FontSmall_DrawString;

static const u32 K_Table_GetBit0       = PSO3_Table_GetBit0;

static const u32 K_Table_GetBit10      = PSO3_Table_GetBit10;

static const u32 K_Table_MaskBitsD0    = PSO3_Table_MaskBitsD0;

static const u32 K_Table_GetBit40      = PSO3_Table_GetBit40;

static const u32 K_Gfx_DrawTriStrip    = PSO3_Gfx_DrawTriStrip;

static const u32 K_Gfx_DrawColoredStrip2D = PSO3_Gfx_DrawColoredStrip2D_800FC024;

static const u32 K_Nj_Translate        = PSO3_Nj_Translate_80388288;

static const u32 K_Nj_RotateXYZ        = 0x803870F0u;

   /* (0, rx, ry, rz) */
static const u32 K_Nj_EnvMapBegin      = 0x80393D60u;

   /* (1 | 2) */
static const u32 K_Nj_EnvMapEnd        = 0x80393D68u;

static const u32 K_Nj_DrawObjectEnvMap = PSO3_Nj_DrawObjectEnvMap_80393ADC;

static const u32 K_Gx_ResetFullScreenView = PSO3_Gx_ResetFullScreenView_8001E7A8;

static const u32 K_Gx_ApplyScreenShift = PSO3_Gx_ApplyScreenShift_8001E674;

static const u32 K_Nj_ColorBlendingMode = PSO3_Nj_ColorBlendingMode_8038B390;

static const u32 K_sprintf             = SDK_sprintf;

static const u32 K_Font_DrawStringMeasured = PSO3_Font_DrawStringMeasured;

static const u32 K_DLGraph_DrawBar     = PSO3_TDLGraph_DrawBar;

static const u32 K_DLGraph_DrawTimeRemaining = PSO3_TDLGraph_DrawTimeRemaining;

static const u32 K_DLGraph_DrawPercentText = PSO3_TDLGraph_DrawPercentText;

static const u32 K_DLGraph_UpdatePulseColors = PSO3_TDLGraph_UpdatePulseColors;

static const u32 K_Nj_SetConstantMaterial = PSO3_Nj_SetConstantMaterial_8038D528;

static const u32 K_Nj_SetConstantAttr  = PSO3_Nj_SetConstantAttr_8038D51C;

static const u32 K_Nj_DrawObject       = PSO3_Nj_DrawObject_80389B50;

static const u32 K_Nj_ScaleV           = PSO3_Nj_ScaleV_80388228;

static const u32 K_Fog_Disable         = PSO3_Fog_Disable_800FB938;

static const u32 K_Fog_Enable          = PSO3_Fog_Enable_800FB95C;

static const u32 K_Gx_CopyFramebufferToTexture = PSO3_Gx_CopyFramebufferToTexture;

static const u32 K_Nj_SetAlphaBlendDefault = PSO3_Nj_SetAlphaBlendDefault_8009F5B8;

static const u32 K_Nj_CalcPoint        = PSO3_Nj_CalcPoint_80386F90;

static const u32 K_Nj_SetTextureNum    = PSO3_Nj_SetTextureNum_80388E3C;

static const u32 K_Nj_DrawWithSetup    = PSO3_Nj_DrawWithSetup;

static const u32 K_Vec3_DistXZSq       = PSO3_Vec3_DistXZSq_8009F360;

static const u32 K_Gx_SetZAndAlphaMode = PSO3_Gx_SetZAndAlphaMode;

static const u32 K_Nj_SetFadeMode      = 0x80392B74u;

static const u32 K_SysFree             = PSO3_SysFree_8002C634;

static const u32 K_ConstantMaterialDraw_BeginDraw = PSO3_TConstantMaterialDraw_BeginDraw;

static const u32 K_ChatLog_GetBlockViaThunkC = PSO3_ChatLog_GetBlockViaThunkC;

static const u32 K_TTaskBase_Dtor      = PSO3_TTaskBase_Dtor;

static const u32 K_Object_Clear184 = PSO3_Object_Clear184;

static const u32 K_TAdDrawLineTask_ClearFlag10 = PSO3_TAdDrawLineTask_ClearFlag10_80018220;

static const u32 K_TAdDrawLineTask_SetFlag4 = PSO3_TAdDrawLineTask_SetFlag4;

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

/* ---- field offsets, stack slots and constants of the effect classes below ---- */
enum { OBJ_VTABLE = 0x18 };
/* TObject header: next sibling, first child; TItemEquip / TItemDualTrail: owner */
enum { TOBJ_NEXT = 0x0c, TOBJ_CHILD = 0x14, EQUIP_OWNER = 0xF0 };
/* TAdDrawLineCtrl: owns the record list and the root of the task tree */
enum { DLCTRL_RECORDS = 0x1c, DLCTRL_ROOT = 0x20, DLCTRL_WIDTH = 0x24, DLCTRL_MODE = 0x28 };
/* TAdDrawLineTask: +0x20.. is a copy of the 0x2c-byte record (key first); then start / end vertices
 * (x, y, z, colour word), speed, half-width scale; the quad vertices (0x10 bytes each) follow at +0x64 */
enum { DLTASK_CTRL = 0x1c, DLTASK_KEY = 0x20,
       DLTASK_START_X = 0x24, DLTASK_START_Y = 0x28, DLTASK_START_Z = 0x2c, DLTASK_START_COLOR = 0x30,
       DLTASK_END_X = 0x34, DLTASK_END_Y = 0x38, DLTASK_END_Z = 0x3c, DLTASK_END_COLOR = 0x40,
       DLTASK_SPEED = 0x44, DLTASK_WIDTH = 0x48, DLTASK_PROGRESS = 0x4c, DLTASK_LENGTH = 0x50,
       DLTASK_DIR_X = 0x54, DLTASK_DIR_Y = 0x58, DLTASK_DIR_Z = 0x5c, DLTASK_COLOR_STEP = 0x60,
       DLTASK_QUAD = 0x64, DLTASK_CUR_COLOR = 0xa4, DLTASK_HALF_X = 0xa8, DLTASK_HALF_Y = 0xac };
/* quad vertices at +0x64 (v0 = DLTASK_QUAD) .. +0x94, 0x10 bytes each: x, y, z, colour word */
enum {
       DLTASK_V0_Y = 0x68,
       DLTASK_V0_Z = 0x6c,
       DLTASK_V0_COLOR = 0x70,
       DLTASK_V1_X = 0x74,
       DLTASK_V1_Y = 0x78,
       DLTASK_V1_Z = 0x7c,
       DLTASK_V1_COLOR = 0x80,
       DLTASK_V2_X = 0x84,
       DLTASK_V2_Y = 0x88,
       DLTASK_V2_Z = 0x8c,
       DLTASK_V2_COLOR = 0x90,
       DLTASK_V3_X = 0x94,
       DLTASK_V3_Y = 0x98,
       DLTASK_V3_Z = 0x9c,
       DLTASK_V3_COLOR = 0xa0 };
/* record field (record = task + 0x20): the same value as DLTASK_SPEED */
enum { DLREC_SPEED = 0x24 };
/* TAdDrawLineTask_Ctor: the two colour words copied to the frame (byte-wise differences are taken from them) */
enum { STK_START_COLOR = 0x08, STK_END_COLOR = 0x0c };
/* TAdEndText: entry count, the (x, y) entries from +0x28, and the two sprite quads */
enum { ENDTEXT_COUNT = 0x1928, ENDTEXT_X = 0x28, ENDTEXT_Y = 0x2c, ENDTEXT_QUAD_A = 0x192c, ENDTEXT_QUAD_B = 0x194c };
/* the 8-float sprite quad DrawBitmapText builds on its stack frame, and the text buffer of the DLGraph */
enum { STK_QUAD_X0 = 0x08, STK_QUAD_Y0 = 0x0c, STK_QUAD_X1 = 0x10, STK_QUAD_Y1 = 0x14,
       STK_QUAD_U0 = 0x18, STK_QUAD_V0 = 0x1c, STK_QUAD_U1 = 0x20, STK_QUAD_V1 = 0x24, STK_TEXT = 8 };
/* TAdRicoRingCtrl / TAdRicoRing */
enum { RICOCTRL_FADE = 0x24, RICORING_MODEL = 0x4c, RICORING_TEXLIST = 0x50, RICORING_POS = 0x58,
       RICORING_ROT_X = 0x64, RICORING_ROT_Y = 0x68, RICORING_ROT_Z = 0x6c };
/* TDLGraph (download graph) */
enum { DLGRAPH_PROGRESS = 0x1c, DLGRAPH_FLAGS = 0x20, DLGRAPH_FRAME = 0x24, DLGRAPH_REMAINING = 0x2c,
       DLGRAPH_LAST_SAMPLE = 0x30, DLGRAPH_COLOR_FILL = 0x34, DLGRAPH_COLOR_REST = 0x38 };
/* TRingEffect */
enum { RINGFX_OBJECT = 0x34, RINGFX_POS = 0x38, RINGFX_ROT_Y = 0x60, RINGFX_SCALE = 0x68,
       RINGFX_MODE = 0x334, RINGFX_MATERIAL = 0x340, RINGFX_OWNER_ID = 0x358 };
/* float constants of the pool (r2), named by value; the value is in the name */
#define F32_1_0          CONST_POOL(-0x7f38)
#define F32_0_0          CONST_POOL(-0x7f34)
#define F32_M1_0         CONST_POOL(-0x7f30)
#define F32_0_5          CONST_POOL(-0x7f2c)
#define F32_2_0          CONST_POOL(-0x7f28)
#define F32_10_0         CONST_POOL(-0x7f24)
#define F32_20_0         CONST_POOL(-0x7f20)
#define F32_0_0_7F1C     CONST_POOL(-0x7f1c)
#define F32_1_128        CONST_POOL(-0x7f18)        /* 0.0078125: texel to UV */
#define ENDTEXT_FADE_IN_START   CONST_POOL(-0x7f14)  /* f32 40.0: the top margin ramps the alpha up from here */
#define ENDTEXT_FADE_OUT_END    CONST_POOL(-0x7f10)  /* f32 422.0: below this y the line is invisible */
#define ENDTEXT_FADE_IN_END     CONST_POOL(-0x7f0c)  /* f32 80.0 */
#define F32_255_0        CONST_POOL(-0x7f08)
#define ENDTEXT_FADE_OUT_START  CONST_POOL(-0x7f04)  /* f32 382.0: the bottom margin ramps the alpha down from here */
#define F32_0_99999      CONST_POOL(-0x7f00)         /* 0.99999: sprite depth / scale */
#define F32_1_0_7ED0     CONST_POOL(-0x7ed0)
#define F32_0_0_7ED4     CONST_POOL(-0x7ed4)
#define F32_50_0         CONST_POOL(-0x7ec8)
#define F32_M8_75        CONST_POOL(-0x7ec4)
#define F32_0_025        CONST_POOL(-0x7ec0)
#define F32_255_0_7EBC   CONST_POOL(-0x7ebc)
#define F32_M2_0_7EB8    CONST_POOL(-0x7eb8)
#define F32_100_0        CONST_POOL(-0x7c3c)
#define F32_1EM5         CONST_POOL(-0x7c38)         /* 1e-5: smallest usable rate */
#define F32_2_0_7C40     CONST_POOL(-0x7c40)
#define F32_M2_0_7C34    CONST_POOL(-0x7c34)
#define F32_M1_0_7C30    CONST_POOL(-0x7c30)
#define F32_1_0_7C4C     CONST_POOL(-0x7c4c)
#define DLGRAPH_TIME_X   CONST_POOL(-0x7c1c)         /* f32 543.0 */
#define DLGRAPH_TEXT_Y   CONST_POOL(-0x7c18)         /* f32 418.0 */
#define DLGRAPH_PERCENT_X CONST_POOL(-0x7c14)        /* f32 615.0 */
/* globals of the small-data area (r13) */
#define DRAWLINE_PRS_OBJ  SMALL_DATA(-0x5eac)
#define DRAWLINE_PRS_DATA SMALL_DATA(-0x5eb0)
#define ENDTEXT_TEXLIST   SMALL_DATA(-0x5ea4)
#define ENDTEXT_STRINGS   SMALL_DATA(-0x5ea0)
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

/* a virtual call through the object's vtable (pointer at +0x18): method at vtable + `slot` */
static u32 vcall(CPUState* ctx, u32 obj, u32 slot, u32 a1) {
    const u32 fn = g_u32(ctx, g_u32(ctx, obj + OBJ_VTABLE) + slot);
    ctx->gpr[12] = fn;
    return guest_call(ctx, fn, obj, a1);
}

/* The glyph index (0..0x52) of one ending-text character: letters / digits go through the three
 * character-class tables, punctuation through a fixed map, everything else is the blank (0x52). */
static u32 drwa_endtext_glyph(CPUState* ctx, u32 c) {
    if (guest_call(ctx, K_Table_MaskBitsD0, c) != 0) {
        if (guest_call(ctx, K_Table_GetBit0, c) != 0) return (c - 0x41u) & 0xFFu;
        if (guest_call(ctx, K_Table_GetBit40, c) != 0) return (c - 0x3du) & 0xFFu;
        if (guest_call(ctx, K_Table_GetBit10, c) != 0) return (c + 0x0eu) & 0xFFu;
        return c;
    }
    switch (c) {
        case 0x28: return 0x1a;      /* ( */
        case 0x29: return 0x1b;      /* ) */
        case 0x2f: return 0x1c;      /* / */
        case 0x2e: return 0x1d;      /* . */
        case 0x3a: return 0x1e;      /* : */
        case 0x26: return 0x1f;      /* & */
        case 0x7e: return 0x20;      /* ~ */
        case 0x5e: return 0x21;      /* ^ */
        case 0x2d: return 0x22;      /* - */
        case 0x2c: return 0x23;      /* , */
        case 0x3c: return 0x48;      /* < */
        case 0x3e: return 0x49;      /* > */
        default:   return 0x52;
    }
}

/* The shared tail of the draw-line step tasks: calls the callback pointer (if non-null) with the task
 * as argument, then sets flag 4 (TAdDrawLineTask_SetFlag4). */
static void drwa_step_finish(CPUState* ctx, u32 self, u32 cbOfs) {
    const u32 fn = g_u32(ctx, self + cbOfs);
    if (fn != 0) {
        ctx->gpr[12] = fn;
        guest_call(ctx, fn, self);
    }
    guest_call(ctx, K_DrawLineTask_SetFlag4, self);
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

static void st_f32(CPUState* ctx, u32 a, f32 v) { union { f32 f; u32 u; } x = { v }; mem_write32(ctx, a, x.u); }

/* stmw rN..r31 at `at` - the saves, and the values the callees see set by the caller */
static void stmw(CPUState* ctx, u32 at, u32 lo, u32* s) { for (u32 r = lo; r <= 31; r++) { mem_write32(ctx, at + (r - lo) * 4, ctx->gpr[r]); s[r - lo] = ctx->gpr[r]; } }

static void lmw(CPUState* ctx, u32 lo, const u32* s) { for (u32 r = lo; r <= 31; r++) ctx->gpr[r] = s[r - lo]; }

/* the fsubs / fmuls / fadds of the recompiler: the double result rounded to single */
static f32 fs(f64 a, f64 b) { return (f32)(a - b); }

static f32 fm(f64 a, f64 b) { return (f32)(a * b); }

static f32 fa(f64 a, f64 b) { return (f32)(a + b); }

/* ---- the equipped item's model draw, the 2D animation timeline ---- */

static f32 fd(f64 a, f64 b) { return (f32)(a / b); }

/* ---- the projected-shadow setup ---- */

static f64 lfd_at(CPUState* ctx, u32 a) {
    union { u64 u; f64 d; } m = { ((u64)rd(ctx, a) << 32) | rd(ctx, a + 4) };
    return m.d;
}

/* a drawable dual-trail item: an owner (+0xF0), flags 0xC both set, flag 0x80 clear */
static int dualtrail_visible(CPUState* ctx, u32 it) {
    return rd(ctx, it + EQUIP_OWNER) != 0
        && guest_call(ctx, PSO3_TItemEffCane_TestFlags1C0, it, 0xC) == 0xC
        && guest_call(ctx, PSO3_TItemEffCane_TestFlags1C0, it, 0x80) == 0;
}

/* 0x80017F78 PSO3_SysInit_AdDrawLine_Term (15 instructions): destroy the AdDrawLine relocated PRS file
 * object (r13-0x5EAC) and clear the object + data pointers (r13-0x5EAC / -0x5EB0). */
void port_SysInit_AdDrawLine_Term(CPUState* ctx) {
    const u32 obj = g_u32(ctx, DRAWLINE_PRS_OBJ);
    ctx->gpr[3] = obj;
    if (obj != 0) {
        guest_call(ctx, PSO3_RelPrsFile_Dtor, obj, 1);            /* RelPrsFile_Dtor(obj, delete = 1) */
        g_w32(ctx, DRAWLINE_PRS_OBJ, 0);
        g_w32(ctx, DRAWLINE_PRS_DATA, 0);
    }
}

/* 0x80017FB4 PSO3_SysInit_AdDrawLine_Init (22 instructions): allocate an 8-byte holder, load the
 * AdDrawLine relocated PRS file (name at 0x803E6580, 0x4800 bytes) into it, store the object at
 * r13-0x5EAC and its first 4 bytes of data (Object_Get4M) at r13-0x5EB0. */
void port_SysInit_AdDrawLine_Init(CPUState* ctx) {
    u32 obj = guest_call(ctx, K_SysAlloc, 8);
    if (obj != 0) obj = guest_call(ctx, PSO3_RelPrsFile_Load, obj, G_STR_AD_DRAW_LINE_TASK_PRS, 0x4800u);   /* RelPrsFile_Load */
    g_w32(ctx, DRAWLINE_PRS_OBJ, obj);
    if (obj != 0) {
        const u32 data = guest_call(ctx, PSO3_Object_Get4M, obj);                         /* Object_Get4M */
        g_w32(ctx, DRAWLINE_PRS_DATA, data);
    }
}

/* PSO3_TAdDrawLineCtrl_SetWidthAll(this, width) (original: 0x80017BFC, 22 ins): stores the width at
 * +0x24 and applies it (SetScaleFields) to every task on the list headed by this->+0x20 (+0x14,
 * linked by +0xc). */
void port_TAdDrawLineCtrl_SetWidthAll(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const f64 width = ctx->fpr[1];
    stfs(ctx, self + DLCTRL_WIDTH, width);
    for (u32 node = g_u32(ctx, g_u32(ctx, self + DLCTRL_ROOT) + TOBJ_CHILD); node != 0; node = g_u32(ctx, node + TOBJ_NEXT)) {
        setf(ctx, 1, width);
        guest_call(ctx, K_Object_SetScaleFields, node);
    }
}

/* PSO3_DrawLineTask_ForEachMatch(this, key) (original: 0x80017C54, 28 ins): walks the record list of
 * this->+0x1c (count at +0, 8-byte entries at the pointer at +4); for every entry whose first word
 * equals `key` creates a draw-line task from the entry's second word (Create_Thunk). */
void port_DrawLineTask_ForEachMatch(CPUState* ctx) {
    const u32 self = ctx->gpr[3], key = ctx->gpr[4];
    u32 i = 0, off = 0;
    for (;;) {
        const u32 list = g_u32(ctx, self + DLCTRL_RECORDS);
        if (i == g_u32(ctx, list + 0)) break;
        const u32 entry = g_u32(ctx, list + 4) + off;
        if (g_u32(ctx, entry) == key) guest_call(ctx, PSO3_TAdDrawLineTask_Create_Thunk, self, g_u32(ctx, entry + 4));
        i++;
        off += 8;
    }
}

/* PSO3_TAdDrawLineTask_Create_Thunk(this, index) (original: 0x80017CC4, 24 ins): creates a task from
 * record `index` (0x2c bytes each) of the list at this->+0x1c->+8 with parent this->+0x20, owner
 * this; when the task exists and the control's width (+0x24) differs from the pool constant the
 * task gets SetScaleFields(width).  Returns the last callee result. */
void port_TAdDrawLineTask_Create_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3], index = ctx->gpr[4];
    const u32 rec = g_u32(ctx, g_u32(ctx, self + DLCTRL_RECORDS) + 8) + index * 0x2cu;
    u32 r = guest_call(ctx, K_DrawLineTask_Create, g_u32(ctx, self + DLCTRL_ROOT), rec, self);
    if (r != 0) {
        const f64 w = lfs(ctx, self + DLCTRL_WIDTH);
        if (!(lfs(ctx, F32_0_0) == w)) {
            setf(ctx, 1, w);
            r = guest_call(ctx, K_Object_SetScaleFields, r);
        }
    }
    ctx->gpr[3] = r;
}

/* PSO3_TAdDrawLineCtrl_Render(this) (original: 0x80017D24, 33 ins): draws the draw-line children.
 * When this->+0x28 is 0: skips if Object_ProcessFlag(this) is non-zero, else sets Z mode.  When it
 * is non-zero: skips if the current scene is 2 and the control instance query returns 1.  Then sets
 * the src-alpha blend, renders the child tree at +0x20, and (for +0x28 == 0) restores the alpha/Z
 * state.  Host-side effect: draws. */
void port_TAdDrawLineCtrl_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 mode = g_u32(ctx, self + DLCTRL_MODE);
    if (mode == 0) {
        const u32 r = guest_call(ctx, K_Object_ProcessFlag, self);
        if (r != 0) return;
        guest_call(ctx, K_Gx_SetZModeAndCompLoc, r);
    } else {
        if (guest_call(ctx, K_Scene_GetCurrent) == 2) {
            if (guest_call(ctx, K_DrawLineCtrl_GetInstance) == 1) return;
        }
    }
    guest_call(ctx, K_Nj_SetBlendSrcAlpha);
    {
        const u32 child = g_u32(ctx, self + DLCTRL_ROOT);
        if (child != 0) guest_call(ctx, K_TObject_RenderChildren, child);
    }
    if (g_u32(ctx, self + DLCTRL_MODE) == 0) guest_call(ctx, K_Gx_ApplyAlphaZState);
}

/* PSO3_TAdDrawLineCtrl_Update(this) (original: 0x80017DB0, 14 ins): updates the child tree at +0x20,
 * or marks the control for deletion when there is none. */
void port_TAdDrawLineCtrl_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 child = g_u32(ctx, self + DLCTRL_ROOT);
    if (child != 0) guest_call(ctx, K_TObject_UpdateChildren, child);
    else guest_call(ctx, K_UIObject_MarkForDelete, self);
}

/* PSO3_TAdDrawLineCtrl_Dtor(this, flags) (original: 0x80017DE8, 31 ins): sets the vtable
 * (0x80434798), destroys the child at +0x20 through its virtual deleting destructor (slot +8,
 * flag 1), runs the base destructor and frees the memory when (s16)flags > 0.  Returns this. */
void port_TAdDrawLineCtrl_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TAdDrawLineCtrl);
        const u32 child = g_u32(ctx, self + DLCTRL_ROOT);
        if (child != 0) vcall(ctx, child, 8, 1);
        guest_call(ctx, K_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, K_Heap_Free, self);
    }
    ctx->gpr[3] = self;
}

/* PSO3_TAdDrawLineCtrl_Ctor(this, parent, records, width) (original: 0x80017E64, 38 ins): base
 * constructor, vtable 0x80434798, +0 = the class word at SMALL_DATA(-0x7ffc), +0x1c = records, +0x20 = a new
 * 0x1c-byte TObject root, +0x28 = 1, then SetWidthAll(width) and a ForEachMatch(this, -1) that
 * creates the tasks of the records keyed -1.  Returns this. */
void port_TAdDrawLineCtrl_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], parent = ctx->gpr[4], records = ctx->gpr[5];
    const f64 width = ctx->fpr[1];
    guest_call(ctx, K_TObject_Ctor, self, parent);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TAdDrawLineCtrl);
    g_w32(ctx, self + 0x00, g_u32(ctx, G_VTBL_PTR_TADDRAWLINECTRL));
    g_w32(ctx, self + DLCTRL_RECORDS, records);
    {
        u32 root = guest_call(ctx, K_Heap_Alloc, 0x1c);
        if (root != 0) root = guest_call(ctx, K_TObject_Ctor, root, 0);
        g_w32(ctx, self + DLCTRL_ROOT, root);
    }
    g_w32(ctx, self + DLCTRL_MODE, 1);
    setf(ctx, 1, width);
    guest_call(ctx, K_DrawLineCtrl_SetWidthAll, self);
    guest_call(ctx, K_DrawLineTask_ForEachMatch, self, 0xFFFFFFFFu);
    ctx->gpr[3] = self;
}

/* PSO3_TAdDrawLineCtrl_Spawn(parent, index, width) (original: 0x80017EFC, 31 ins): when the record
 * table pointer SMALL_DATA(-0x5eb0) is set, allocates a 0x2c-byte control and constructs it with record
 * `index` (0xc bytes each).  Returns the control, or 0. */
void port_TAdDrawLineCtrl_Spawn(CPUState* ctx) {
    const u32 parent = ctx->gpr[3], index = ctx->gpr[4];
    const f64 width = ctx->fpr[1];
    u32 r = 0;
    if (g_u32(ctx, DRAWLINE_PRS_DATA) != 0) {
        r = guest_call(ctx, K_Heap_Alloc, 0x2c);
        if (r != 0) {
            const u32 recs = g_u32(ctx, DRAWLINE_PRS_DATA) + index * 0xcu;
            setf(ctx, 1, width);
            r = guest_call(ctx, K_DrawLineCtrl_Ctor, r, parent, recs);
        }
    }
    ctx->gpr[3] = r;
}

/* PSO3_TAdDrawLineTask_Render(this) (original: 0x80018054, 15 ins): src-alpha blend, then draws the
 * 4-vertex 2D sprite strip at this+0x64 (Nj_Draw2DSprites(verts, 4, 1)).  Host-side effect: draws. */
void port_TAdDrawLineTask_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_Nj_SetBlendSrcAlpha);
    guest_call(ctx, K_Nj_Draw2DSprites, self + DLTASK_QUAD, 4, 1);
}

/* PSO3_TAdDrawLineTask_Update(this) (original: 0x80018090, 96 ins): one step of a drawn line.
 * Clears flag 0x10.  While progress (+0x4c) + step (pool -0x7f38) < length (+0x50): adds the RGBA
 * deltas (+0x60..+0x63) to the colour bytes (+0xa4..+0xa7), moves both quad end points
 * (+0x84.. and +0x94.. xyz) by the direction (+0x54..+0x5c), copies the colour word to +0x90 /
 * +0xa0 and advances the progress.  Otherwise snaps the end points to the target (+0x34.. +- the
 * half-width +0xa8/+0xac), copies the colour from +0x40, runs ForEachMatch on the parent control
 * with key +0x20 (if it has one) and sets flag 4. */
void port_TAdDrawLineTask_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    /* flag 0x10 ("just created") is done: clear it */
    guest_call(ctx, K_DrawLineTask_ClearFlag10, self);
    /* step = f32 1.0 per frame; progress = how far along the line, in frames */
    const f64 step = lfs(ctx, F32_1_0);
    const f64 progress = fadds(step, lfs(ctx, self + DLTASK_PROGRESS));
    if (progress < lfs(ctx, self + DLTASK_LENGTH)) {
        g_w8(ctx, self + DLTASK_CUR_COLOR + 2, g_u8(ctx, self + DLTASK_CUR_COLOR + 2) + g_u8(ctx, self + DLTASK_COLOR_STEP + 2));
        g_w8(ctx, self + DLTASK_CUR_COLOR + 1, g_u8(ctx, self + DLTASK_CUR_COLOR + 1) + g_u8(ctx, self + DLTASK_COLOR_STEP + 1));
        g_w8(ctx, self + DLTASK_CUR_COLOR, g_u8(ctx, self + DLTASK_CUR_COLOR) + g_u8(ctx, self + DLTASK_COLOR_STEP + 0));
        g_w8(ctx, self + DLTASK_CUR_COLOR + 3, g_u8(ctx, self + DLTASK_CUR_COLOR + 3) + g_u8(ctx, self + DLTASK_COLOR_STEP + 3));
        stfs(ctx, self + DLTASK_V2_X, fadds(lfs(ctx, self + DLTASK_V2_X), lfs(ctx, self + DLTASK_DIR_X)));
        stfs(ctx, self + DLTASK_V2_Y, fadds(lfs(ctx, self + DLTASK_V2_Y), lfs(ctx, self + DLTASK_DIR_Y)));
        stfs(ctx, self + DLTASK_V2_Z, fadds(lfs(ctx, self + DLTASK_V2_Z), lfs(ctx, self + DLTASK_DIR_Z)));
        g_w32(ctx, self + DLTASK_V2_COLOR, g_u32(ctx, self + DLTASK_CUR_COLOR));
        stfs(ctx, self + DLTASK_V3_X, fadds(lfs(ctx, self + DLTASK_V3_X), lfs(ctx, self + DLTASK_DIR_X)));
        stfs(ctx, self + DLTASK_V3_Y, fadds(lfs(ctx, self + DLTASK_V3_Y), lfs(ctx, self + DLTASK_DIR_Y)));
        stfs(ctx, self + DLTASK_V3_Z, fadds(lfs(ctx, self + DLTASK_V3_Z), lfs(ctx, self + DLTASK_DIR_Z)));
        g_w32(ctx, self + DLTASK_V3_COLOR, g_u32(ctx, self + DLTASK_CUR_COLOR));
        stfs(ctx, self + DLTASK_PROGRESS, fadds(lfs(ctx, self + DLTASK_PROGRESS), step));
        return;
    }
    stfs(ctx, self + DLTASK_V2_X, fadds(lfs(ctx, self + DLTASK_END_X), lfs(ctx, self + DLTASK_HALF_X)));
    stfs(ctx, self + DLTASK_V2_Y, fadds(lfs(ctx, self + DLTASK_END_Y), lfs(ctx, self + DLTASK_HALF_Y)));
    stfs(ctx, self + DLTASK_V2_Z, lfs(ctx, self + DLTASK_END_Z));
    g_w32(ctx, self + DLTASK_V2_COLOR, g_u32(ctx, self + DLTASK_END_COLOR));
    stfs(ctx, self + DLTASK_V3_X, fsubs(lfs(ctx, self + DLTASK_END_X), lfs(ctx, self + DLTASK_HALF_X)));
    stfs(ctx, self + DLTASK_V3_Y, fsubs(lfs(ctx, self + DLTASK_END_Y), lfs(ctx, self + DLTASK_HALF_Y)));
    stfs(ctx, self + DLTASK_V3_Z, lfs(ctx, self + DLTASK_END_Z));
    g_w32(ctx, self + DLTASK_V3_COLOR, g_u32(ctx, self + DLTASK_END_COLOR));
/* line finished: tell the control to start the tasks keyed with this task's key, then flag 4 below */
    {
        const u32 ctrl = g_u32(ctx, self + DLTASK_CTRL);
        if (ctrl != 0) guest_call(ctx, K_DrawLineTask_ForEachMatch, ctrl, g_u32(ctx, self + DLTASK_KEY));
    }
    guest_call(ctx, K_DrawLineTask_SetFlag4, self);
}

/* PSO3_TAdDrawLineTask_Dtor(this, flags) (original: 0x80018230, 22 ins): sets the vtable
 * (0x804347B0), runs the base destructor and frees when (s16)flags > 0.  Returns this. */
void port_TAdDrawLineTask_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TAdDrawLineTask);
        guest_call(ctx, K_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, K_Heap_Free, self);
    }
    ctx->gpr[3] = self;
}

/* PSO3_TAdDrawLineTask_Ctor(this, parent, record, ctrl) (original: 0x80018288, 172 ins): builds a
 * line task from a 0x2c-byte record: base ctor, vtable 0x804347B0, +0 = SMALL_DATA(-0x8000), +0x1c = ctrl,
 * record copied to +0x20.  Inverts the two durations (+0x2c, +0x3c), derives the segment direction
 * (dx = +0x34 - +0x24, dy = +0x38 - +0x28), the length (+0x50 = sqrt(dx^2+dy^2) / +0x44), the
 * unit steps (+0x54, +0x58, +0x5c) and the per-step colour deltas (+0x60..+0x63, a signed
 * byte difference of the two RGBA words at +0x30 / +0x40 divided by the length, truncated), the
 * half-width offsets (+0xa8/+0xac) and the two quads of corner positions at +0x64 / +0x74 which
 * are copied to +0x84 / +0x94.  Sets flag 0x10.  Returns this.  The frame words (bias doubles,
 * the colour copy at sp+8, the fctiwz results) are left as the original writes them. */
void port_TAdDrawLineTask_Ctor(CPUState* ctx) {
    enum { FRAME = 0x80 };
    const u32 self = ctx->gpr[3], parent = ctx->gpr[4], rec = ctx->gpr[5], ctrl = ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, FRAME);
    guest_call(ctx, K_TObject_Ctor, self, parent);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TAdDrawLineTask);
    g_w32(ctx, self + 0x00, g_u32(ctx, G_VTBL_PTR_TADDRAWLINETASK));
    g_w32(ctx, self + DLTASK_CTRL, ctrl);
    guest_call(ctx, K_DrawLineTask_CopyRecord2C, self + DLTASK_KEY, rec);
    {
        const f64 one = lfs(ctx, F32_M1_0);
        stfs(ctx, self + DLTASK_START_Z, fdivs(one, lfs(ctx, self + DLTASK_START_Z)));
        stfs(ctx, self + DLTASK_END_Z, fdivs(one, lfs(ctx, self + DLTASK_END_Z)));
    }
    const f64 f30 = fsubs(lfs(ctx, self + DLTASK_END_Y), lfs(ctx, self + DLTASK_START_Y));      /* dy */
    const f64 f31 = fsubs(lfs(ctx, self + DLTASK_END_X), lfs(ctx, self + DLTASK_START_X));      /* dx */
    {
        const f64 sq = fmuls(f30, f30);
        setf(ctx, 1, fmadds(ctx, f31, f31, sq));
        guest_call(ctx, K_sqrtf);
    }
    const f64 len = ctx->fpr[1];
    stfs(ctx, self + DLTASK_LENGTH, fdivs(len, lfs(ctx, self + DLTASK_SPEED)));
    /* int-to-double bias words (0x43300000) the original leaves in its frame */
    g_w32(ctx, sp + 0x10, 0x43300000u);
    g_w32(ctx, sp + 0x20, 0x43300000u);
    g_w32(ctx, sp + 0x30, 0x43300000u);
    g_w32(ctx, sp + 0x40, 0x43300000u);
    stfs(ctx, self + DLTASK_DIR_X, fdivs(f31, lfs(ctx, self + DLTASK_LENGTH)));
    stfs(ctx, self + DLTASK_DIR_Y, fdivs(f30, lfs(ctx, self + DLTASK_LENGTH)));
    {
        const f64 d = fsubs(lfs(ctx, self + DLTASK_END_Z), lfs(ctx, self + DLTASK_START_Z));
        stfs(ctx, self + DLTASK_DIR_Z, fdivs(d, lfs(ctx, self + DLTASK_LENGTH)));
    }
    g_w32(ctx, sp + STK_START_COLOR, g_u32(ctx, self + DLTASK_START_COLOR));
    g_w32(ctx, sp + STK_END_COLOR, g_u32(ctx, self + DLTASK_END_COLOR));
    {
        /* colour component differences, end - start: B (byte 2), G (byte 1), R (byte 0), A (byte 3) */
        const f64 f2 = lfs(ctx, self + DLTASK_LENGTH);
        const s32 dB = (s32)(g_u8(ctx, sp + 0x0e) - g_u8(ctx, sp + 0x0a));
        const s32 dG = (s32)(g_u8(ctx, sp + 0x0d) - g_u8(ctx, sp + 0x09));
        const s32 dR = (s32)(g_u8(ctx, sp + STK_END_COLOR) - g_u8(ctx, sp + STK_START_COLOR));
        const s32 dA = (s32)(g_u8(ctx, sp + 0x0f) - g_u8(ctx, sp + 0x0b));
        g_w32(ctx, sp + 0x14, (u32)dB ^ 0x80000000u);
        g_w32(ctx, sp + 0x24, (u32)dG ^ 0x80000000u);
        g_w32(ctx, sp + 0x34, (u32)dR ^ 0x80000000u);
        g_w32(ctx, sp + 0x44, (u32)dA ^ 0x80000000u);
        const f64 fB = fdivs((f64)(f32)dB, f2);
        u32 v = ctiwz(ctx, fB, sp + 0x18);
        g_w8(ctx, self + DLTASK_COLOR_STEP + 2, v);
        v = ctiwz(ctx, fdivs((f64)(f32)dG, lfs(ctx, self + DLTASK_LENGTH)), sp + 0x28);
        g_w8(ctx, self + DLTASK_COLOR_STEP + 1, v);
        v = ctiwz(ctx, fdivs((f64)(f32)dR, lfs(ctx, self + DLTASK_LENGTH)), sp + 0x38);
        g_w8(ctx, self + DLTASK_COLOR_STEP + 0, v);
        v = ctiwz(ctx, fdivs((f64)(f32)dA, lfs(ctx, self + DLTASK_LENGTH)), sp + 0x48);
        g_w8(ctx, self + DLTASK_COLOR_STEP + 3, v);
    }
    g_w32(ctx, self + DLTASK_CUR_COLOR, g_u32(ctx, self + DLTASK_START_COLOR));
    stfs(ctx, self + DLTASK_PROGRESS, lfs(ctx, F32_0_0));
    {
        const f64 wid = fmuls(lfs(ctx, self + DLTASK_WIDTH), lfs(ctx, F32_0_5));
        const f64 a = fmuls(fmuls(lfs(ctx, F32_M1_0), f30), wid);
        const f64 b = fmuls(f31, wid);
        stfs(ctx, self + DLTASK_HALF_X, fdivs(a, len));
        stfs(ctx, self + DLTASK_HALF_Y, fdivs(b, len));
    }
    stfs(ctx, self + DLTASK_QUAD, fadds(lfs(ctx, self + DLTASK_START_X), lfs(ctx, self + DLTASK_HALF_X)));
    stfs(ctx, self + DLTASK_V0_Y, fadds(lfs(ctx, self + DLTASK_START_Y), lfs(ctx, self + DLTASK_HALF_Y)));
    stfs(ctx, self + DLTASK_V0_Z, lfs(ctx, self + DLTASK_START_Z));
    g_w32(ctx, self + DLTASK_V0_COLOR, g_u32(ctx, self + DLTASK_START_COLOR));
    stfs(ctx, self + DLTASK_V1_X, fsubs(lfs(ctx, self + DLTASK_START_X), lfs(ctx, self + DLTASK_HALF_X)));
    stfs(ctx, self + DLTASK_V1_Y, fsubs(lfs(ctx, self + DLTASK_START_Y), lfs(ctx, self + DLTASK_HALF_Y)));
    stfs(ctx, self + DLTASK_V1_Z, lfs(ctx, self + DLTASK_START_Z));
    g_w32(ctx, self + DLTASK_V1_COLOR, g_u32(ctx, self + DLTASK_START_COLOR));
    guest_call(ctx, K_Struct10_CopyFloatsWord, self + DLTASK_V2_X, self + DLTASK_QUAD);
    guest_call(ctx, K_Struct10_CopyFloatsWord, self + DLTASK_V3_X, self + DLTASK_V1_X);
    guest_call(ctx, K_UIObject_SetFlag0x10, self);
    ctx->gpr[3] = self;
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TAdDrawLineTask_Create(parent, record, ctrl) (original: 0x800185A4, 29 ins): when `record` is
 * non-null and its width field (+0x24) differs from the pool constant, allocates 0xb0 bytes and
 * constructs a task (parent, record, ctrl).  Returns the task or 0. */
void port_TAdDrawLineTask_Create(CPUState* ctx) {
    const u32 parent = ctx->gpr[3], rec = ctx->gpr[4], ctrl = ctx->gpr[5];
    u32 r = 0;
    if (rec != 0 && !(lfs(ctx, F32_0_0) == lfs(ctx, rec + DLREC_SPEED))) {
        r = guest_call(ctx, K_Heap_Alloc, 0xb0);
        if (r != 0) r = guest_call(ctx, K_DrawLineTask_Ctor, r, parent, rec, ctrl);
    }
    ctx->gpr[3] = r;
}

/* PSO3_TAdEndText_DrawBitmapText(color, text, x, y, scale) (original: 0x80018618, 253 ins): draws a
 * NUL-terminated string with the bitmap font in 2D: src-alpha blend, Begin2D, the end-text texture
 * list; for every character (a '#' is skipped) builds the sprite quad at sp+8 (x, y, x + advance,
 * y + pool, then the 4 UV values from the glyph's row / column in the 6-wide texture page, 36 glyphs
 * per page; a lower-case style glyph uses the raised y = y + pool(-0x7f28)), switches the sprite
 * texture when the glyph's page changes (Nj_SetSpriteTexAndColor(page, color)) and draws it
 * (DrawSpriteQuad(quad, scale)).  The blank glyph 0x52 just advances x by pool(-0x7f24).  Glyph
 * advances are read from the table at 0x803E6610 (0x90 bytes per page).  Ends with End2D.
 * Host-side effect: draws.  The bias-double words in the frame are left as the original writes. */
void port_TAdEndText_DrawBitmapText(CPUState* ctx) {
    enum { FRAME = 0xC0 };
    const u32 color = ctx->gpr[3];
    u32 text = ctx->gpr[4];
    f64 x = ctx->fpr[1];                       /* f28: the pen position */
    const f64 y = ctx->fpr[2];                 /* f29 */
    const f64 scale = ctx->fpr[3];             /* f30 */
    u32 page = 0xFE;                           /* r30: the texture page currently bound */
    const u32 sp = port_frame_enter(ctx, FRAME);
    guest_call(ctx, K_Nj_SetBlendSrcAlpha);
    guest_call(ctx, K_Nj_Begin2D, 1);
    guest_call(ctx, K_Nj_SetTexListIfNotNull, g_u32(ctx, ENDTEXT_TEXLIST));
    const f64 yRaised = fadds(lfs(ctx, F32_2_0), y);                        /* f31 */
    /* one iteration per character; the pen x advances by the glyph's advance width */
    while ((s8)g_u8(ctx, text) != 0) {
        const u32 c = g_u8(ctx, text);
        text++;
        if (c == 0x23) continue;               /* '#': ignored */
        stfs(ctx, sp + STK_QUAD_X0, x);
        stfs(ctx, sp + STK_QUAD_Y0, guest_call(ctx, K_Table_GetBit40, c) != 0 ? yRaised : y);
        const u32 glyph = drwa_endtext_glyph(ctx, c) & 0xFFu;
        if (glyph == 0x52) {
            const f64 adv = lfs(ctx, F32_10_0);
            const f64 f1 = lfs(ctx, sp + STK_QUAD_X0);
            const f64 f2 = lfs(ctx, F32_20_0);
            x = fadds(x, adv);
            const f64 f0 = lfs(ctx, F32_0_0_7F1C);
            const f64 xe = fadds(adv, f1);
            const f64 f1b = lfs(ctx, sp + STK_QUAD_Y0);
            stfs(ctx, sp + STK_QUAD_U0, f0);
            const f64 ye = fadds(f2, f1b);
            stfs(ctx, sp + STK_QUAD_X1, xe);
            stfs(ctx, sp + STK_QUAD_Y1, ye);
            stfs(ctx, sp + STK_QUAD_V0, f0);
            stfs(ctx, sp + STK_QUAD_U1, f0);
            stfs(ctx, sp + STK_QUAD_V1, f0);
        } else {
            const u32 pg = glyph / 0x24u, idx = glyph - pg * 0x24u;
            const u32 row = idx / 6u, col = idx - row * 6u;
            const f64 f5 = lfd(ctx, G_ADENDTEXT_BIAS_U32_F64);
            f64 f3 = lfd(ctx, G_ADENDTEXT_BIAS_S32_F64);
            const f64 f7 = lfs(ctx, F32_20_0);
            const f64 f4 = lfs(ctx, F32_1_128);
            g_w32(ctx, sp + 0x28, 0x43300000u);
            g_w32(ctx, sp + 0x38, 0x43300000u);
            g_w32(ctx, sp + 0x58, 0x43300000u);
            g_w32(ctx, sp + 0x60, 0x43300000u);
            g_w32(ctx, sp + 0x48, 0x43300000u);
            g_w32(ctx, sp + 0x50, 0x43300000u);
            stfs(ctx, sp + STK_QUAD_Y1, fadds(f7, lfs(ctx, sp + STK_QUAD_Y0)));
            g_w32(ctx, sp + 0x3c, row ^ 0x80000000u);
            f64 f0 = fsubs(lfd(ctx, sp + 0x38), f3);
            f0 = fmuls(f7, f0);
            g_w32(ctx, sp + 0x2c, col ^ 0x80000000u);
            f3 = fsubs(lfd(ctx, sp + 0x28), f3);
            const f64 f6 = lfs(ctx, G_ADEND_TEXT_GLYPH_ADVANCE_TABLE + pg * 0x90u + idx * 4u);       /* glyph advance */
            const f64 f2 = f0;
            const f64 xr = fadds(lfs(ctx, sp + STK_QUAD_X0), f6);
            f64 f1 = fmuls(f7, f3);
            ctiwz(ctx, f2, sp + 0x40);
            x = fadds(x, f6);
            ctiwz(ctx, f1, sp + 0x30);
            const u32 a = g_u32(ctx, sp + 0x44) & 0xFFu;
            stfs(ctx, sp + STK_QUAD_X1, xr);
            const u32 b = g_u32(ctx, sp + 0x34) & 0xFFu;
            g_w32(ctx, sp + 0x64, a);
            g_w32(ctx, sp + 0x5c, b);
            f0 = lfd(ctx, sp + 0x60);
            f1 = lfd(ctx, sp + 0x58);
            g_w32(ctx, sp + 0x4c, b);
            f0 = fsubs(f0, f5);
            f1 = fsubs(f1, f5);
            g_w32(ctx, sp + 0x54, a);
            f3 = lfd(ctx, sp + 0x48);
            f0 = fadds(f7, f0);
            const f64 f2b = lfd(ctx, sp + 0x50);
            f1 = fadds(f1, f6);
            f3 = fsubs(f3, f5);
            const f64 f2c = fsubs(f2b, f5);
            f1 = fmuls(f1, f4);
            f3 = fmuls(f3, f4);
            const f64 f2d = fmuls(f2c, f4);
            f0 = fmuls(f0, f4);
            stfs(ctx, sp + STK_QUAD_U1, f1);
            stfs(ctx, sp + STK_QUAD_U0, f3);
            stfs(ctx, sp + STK_QUAD_V0, f2d);
            stfs(ctx, sp + STK_QUAD_V1, f0);
        }
        {
            const u32 want = ((glyph / 0x24u)) & 0xFFu;
            if (want != (page & 0xFFu)) {
                guest_call(ctx, K_Nj_SetSpriteTexAndColor, want, color);
                page = want;
            }
        }
        setf(ctx, 1, scale);
        guest_call(ctx, K_Nj_DrawSpriteQuad, sp + STK_QUAD_X0);
    }
    guest_call(ctx, K_Nj_End2D);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TAdEndText_Render(this) (original: 0x80018A6C, 235 ins incl. a following function): draws the
 * credits lines.  For each of the this->+0x1928 entries (8 bytes each from this+0x28: x at +0x28, y
 * at +0x2c) the fade colour is derived from y: white (0x00FFFFFF) when y <= pool(-0x7f14) or
 * y >= pool(-0x7f10); the top / bottom margin (pool -0x7f14..-0x7f0c and -0x7f04..-0x7f10) ramps
 * the alpha byte 0..255 (cvt_fp2unsigned of the ramp * pool(-0x7f08)) shifted into 0xAAFFFFFF.
 * The entry's text (pointer table at SMALL_DATA(-0x5ea0)) is a bitmap string, or - for "!" / "@" - a
 * sprite quad (this+0x192c / +0x194c, texture 3 / 4); otherwise a small-font string.  Entries
 * whose colour has alpha 0 are skipped.  Host-side effect: draws. */
void port_TAdEndText_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const f64 f30 = lfs(ctx, ENDTEXT_FADE_IN_START);
    const f64 f31 = lfs(ctx, ENDTEXT_FADE_OUT_START);
    const u32 count = g_u32(ctx, self + ENDTEXT_COUNT);
    for (u32 i = 0; i < count; i++) {
        const u32 ent = self + i * 8u;
        const f64 y = lfs(ctx, ent + ENDTEXT_Y);
        u32 color = 0xFFFFFFFFu;
        /* fade colour from the line's y: opaque inside the window, ramped in the 40..80 / 382..422 margins */
        if (y <= f30 || lfs(ctx, ENDTEXT_FADE_OUT_END) <= y) color = 0x00FFFFFFu;
        if (f30 < y) {
            if (y < lfs(ctx, ENDTEXT_FADE_IN_END)) {
                const f64 f0 = fsubs(y, f30);
                const f64 k = lfs(ctx, F32_255_0);
                setf(ctx, 1, fdivs(fmuls(k, f0), f30));
                color = (guest_call(ctx, K_cvt_fp2unsigned) << 24) | 0x00FFFFFFu;
            }
        }
        if (f31 < y) {
            const f64 f0 = lfs(ctx, ENDTEXT_FADE_OUT_END);
            if (y < f0) {
                const f64 f1 = fsubs(f0, y);
                const f64 k = lfs(ctx, F32_255_0);
                const f64 d = lfs(ctx, ENDTEXT_FADE_IN_START);
                setf(ctx, 1, fdivs(fmuls(k, f1), d));
                color = (guest_call(ctx, K_cvt_fp2unsigned) << 24) | 0x00FFFFFFu;
            }
        }
        /* the line's text: '!' / '@' draw a sprite, '#' a bitmap string, anything else the small font */
        const u32 text = g_u32(ctx, g_u32(ctx, ENDTEXT_STRINGS) + i * 4u);
        const s32 first = g_s8(ctx, text);
        if (first == 0x21 || first == 0x40) {
            guest_call(ctx, K_Nj_SetTexList, g_u32(ctx, ENDTEXT_TEXLIST));
            guest_call(ctx, K_Nj_Begin2D, 1);
            guest_call(ctx, K_Nj_SetSpriteTexAndColor, first == 0x21 ? 3u : 4u, 0xFFFFFFFFu);
            setf(ctx, 1, lfs(ctx, F32_0_99999));
            guest_call(ctx, K_Nj_DrawSpriteQuad, self + (first == 0x21 ? ENDTEXT_QUAD_A : ENDTEXT_QUAD_B));
            guest_call(ctx, K_Nj_End2D);
        } else if (color - 0xFF0000u != 0xFFFFu) {
            setf(ctx, 2, y);
            setf(ctx, 1, lfs(ctx, ent + ENDTEXT_X));
            setf(ctx, 3, lfs(ctx, F32_0_99999));
            if (first == 0x23) guest_call(ctx, PSO3_TAdEndText_DrawBitmapText, color, text);
            else guest_call(ctx, K_FontSmall_DrawString, color, text);
        }
    }
}

/* TAdRicoRingCtrl fields (named in readability round 3). */
enum {
    RICORING_QUAD_V0_Y = 0x4,   /* f32 y of tri-strip vertex 0 */
    RICORING_QUAD_V0_Z = 0x8,   /* f32 z of tri-strip vertex 0 */
    RICORING_QUAD_V1_X = 0xC,   /* f32 x of tri-strip vertex 1 */
    RICORING_QUAD_V1_Y = 0x10,   /* f32 y of tri-strip vertex 1 */
    RICORING_QUAD_V1_Z = 0x14,   /* f32 z of tri-strip vertex 1 */
    RICORING_QUAD_V2_X = 0x18,   /* f32 x of tri-strip vertex 2 */
    RICORING_QUAD_V2_Y = 0x1C,   /* f32 y of tri-strip vertex 2 */
    RICORING_QUAD_V2_Z = 0x20,   /* f32 z of tri-strip vertex 2 */
    RICORING_QUAD_V3_X = 0x24,   /* f32 x of tri-strip vertex 3 */
    RICORING_QUAD_V3_Y = 0x28,   /* f32 y of tri-strip vertex 3 */
    RICORING_QUAD_V3_Z = 0x2C,   /* f32 z of tri-strip vertex 3 */
};

/* PSO3_TAdRicoRingCtrl_Render(this) (original: 0x800191F4, 155 ins): draws the ring flash while the
 * fade value (+0x24) is below the pool limit.  On first use it caches (flag bytes at
 * SMALL_DATA(-0x5e90), -0x5e88, -0x5e80, -0x5e78, -0x5e70, -0x5e68) six coordinates derived from the
 * pool table at 0x803E6858, and builds (flag SMALL_DATA(-0x5e67)) a 4-vertex position strip at
 * 0x80434858 (3 floats x 4).  Draws the triangle strip (0x80434888, 4, 6); then, while +0x24
 * exceeds the pool threshold, writes the colour (cvt_fp2unsigned(pool * +0x24)) to the four colour
 * words at 0x80496538 and draws a coloured 2D strip (the 4 words at 0x803E6864, 4, 6).
 * Host-side effect: draws. */
void port_TAdRicoRingCtrl_Render(CPUState* ctx) {
    enum { FRAME = 0x20 };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    if (!(lfs(ctx, self + RICOCTRL_FADE) >= lfs(ctx, F32_1_0_7ED0))) {
        if ((s8)g_u8(ctx, G_RICORING_STATIC_GUARD_A) == 0) {
            const f64 k = lfs(ctx, F32_50_0), t = lfs(ctx, G_RICORING_F32_1_8);
            g_w8(ctx, G_RICORING_STATIC_GUARD_A, 1);
            stfs(ctx, G_RICORING_STATIC_F32_A, fsubs(t, k));
        }
        if ((s8)g_u8(ctx, G_RICORING_STATIC_GUARD_B) == 0) {
            const f64 k = lfs(ctx, F32_50_0), t = lfs(ctx, G_RICORING_F32_1_8);
            g_w8(ctx, G_RICORING_STATIC_GUARD_B, 1);
            stfs(ctx, G_RICORING_STATIC_F32_B, fadds(k, t));
        }
        if ((s8)g_u8(ctx, G_RICORING_STATIC_GUARD_C) == 0) {
            const f64 f0 = lfs(ctx, F32_1_0_7ED0), f1 = lfs(ctx, G_RICORING_F32_0_3), f2 = lfs(ctx, F32_M8_75);
            g_w8(ctx, G_RICORING_STATIC_GUARD_C, 1);
            stfs(ctx, G_RICORING_STATIC_F32_C, fadds(f2, fsubs(f1, f0)));
        }
        if ((s8)g_u8(ctx, G_RICORING_STATIC_GUARD_D) == 0) {
            const f64 f0 = lfs(ctx, F32_1_0_7ED0), f1 = lfs(ctx, G_RICORING_F32_0_3), f2 = lfs(ctx, F32_0_025);
            g_w8(ctx, G_RICORING_STATIC_GUARD_D, 1);
            stfs(ctx, G_RICORING_STATIC_F32_D, fadds(f2, fsubs(f1, f0)));
        }
        if ((s8)g_u8(ctx, G_RICORING_STATIC_GUARD_E) == 0) {
            g_w8(ctx, G_RICORING_STATIC_GUARD_E, 1);
            stfs(ctx, G_RICORING_STATIC_F32_E, lfs(ctx, G_RICORING_F32_M5_0));
        }
        if ((s8)g_u8(ctx, G_RICORING_STATIC_GUARD_F) == 0) {
            const f64 f1 = lfs(ctx, F32_50_0), f0 = lfs(ctx, G_RICORING_F32_M5_0);
            g_w8(ctx, G_RICORING_STATIC_GUARD_F, 1);
            stfs(ctx, G_RICORING_STATIC_F32_F, fadds(f1, f0));
        }
        if ((s8)g_u8(ctx, SMALL_DATA(-0x5e67)) == 0) {
            const u32 v = 0x80434858u;
            const f64 f3 = lfs(ctx, G_RICORING_STATIC_F32_A), f0 = lfs(ctx, G_RICORING_STATIC_F32_D), f1 = lfs(ctx, G_RICORING_STATIC_F32_E);
            const f64 f2 = lfs(ctx, G_RICORING_STATIC_F32_B), f4 = lfs(ctx, G_RICORING_STATIC_F32_C), f5 = lfs(ctx, G_RICORING_STATIC_F32_F);
            stfs(ctx, v + 0x00, f3);
            stfs(ctx, v + RICORING_QUAD_V0_Y, f0);
            stfs(ctx, v + RICORING_QUAD_V0_Z, f1);
            stfs(ctx, v + RICORING_QUAD_V1_X, f2);
            stfs(ctx, v + RICORING_QUAD_V1_Y, f0);
            stfs(ctx, v + RICORING_QUAD_V1_Z, f1);
            stfs(ctx, v + RICORING_QUAD_V2_X, f2);
            stfs(ctx, v + RICORING_QUAD_V2_Y, f4);
            stfs(ctx, v + RICORING_QUAD_V2_Z, f5);
            stfs(ctx, v + RICORING_QUAD_V3_X, f3);
            stfs(ctx, v + RICORING_QUAD_V3_Y, f4);
            stfs(ctx, v + RICORING_QUAD_V3_Z, f5);
            g_w8(ctx, SMALL_DATA(-0x5e67), 1);
        }
        guest_call(ctx, K_Gfx_DrawTriStrip, G_AD_RICO_RING_TRISTRIP, 4, 6);
        {
            const f64 fade = lfs(ctx, self + RICOCTRL_FADE);
            if (fade > lfs(ctx, F32_0_0_7ED4)) {
                const f64 k = lfs(ctx, F32_255_0_7EBC);
                g_w32(ctx, sp + 0x08, g_u32(ctx, G_RICORING_DRAW_PARAM_PTR_A));
                g_w32(ctx, sp + 0x0c, g_u32(ctx, G_RICORING_DRAW_PARAM_PTR_B));
                g_w32(ctx, sp + 0x10, g_u32(ctx, G_RICORING_DRAW_PARAM_C));
                g_w32(ctx, sp + 0x14, g_u32(ctx, G_RICORING_DRAW_PARAM_D));
                setf(ctx, 1, fmuls(k, fade));
                const u32 col = guest_call(ctx, K_cvt_fp2unsigned);
                for (u32 i = 0; i < 4; i++) g_w32(ctx, G_ADRICO_RING_COLORS + i * 4u, col);
                setf(ctx, 1, lfs(ctx, F32_M2_0_7EB8));
                guest_call(ctx, K_Gfx_DrawColoredStrip2D, sp + 0x08, 4, 6);
            }
        }
    }
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TAdRicoRing_Render(this) (original: 0x80019744, 30 ins): pushes a matrix, binds the texture
 * list at +0x50, translates by the vector at +0x58, rotates by the three angles at +0x64/+0x68/
 * +0x6c, then draws the model at +0x4c twice with the environment-map modes 1 and 2 and ends the
 * env-map state.  Host-side effect: draws. */
void port_TAdRicoRing_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_Nj_PushMatrix);
    guest_call(ctx, K_Nj_SetTexList, g_u32(ctx, self + RICORING_TEXLIST));
    guest_call(ctx, K_Nj_Translate, self + RICORING_POS);
    guest_call(ctx, K_Nj_RotateXYZ, 0, g_u32(ctx, self + RICORING_ROT_X), g_u32(ctx, self + RICORING_ROT_Y), g_u32(ctx, self + RICORING_ROT_Z));
    guest_call(ctx, K_Nj_EnvMapBegin, 1);
    guest_call(ctx, K_Nj_DrawObjectEnvMap, g_u32(ctx, self + RICORING_MODEL));
    guest_call(ctx, K_Nj_EnvMapBegin, 2);
    guest_call(ctx, K_Nj_DrawObjectEnvMap, g_u32(ctx, self + RICORING_MODEL));
    guest_call(ctx, K_Nj_EnvMapEnd);
    guest_call(ctx, K_Nj_PopMatrix);
}

/* PSO3_TDLGraph_DrawPercentText(this, x, y) (original: 0x8002CAD4, 52 ins): when flag 2 of +0x20 is
 * set, formats the progress (+0x1c * pool, truncated, clamped 0..100) with the string at
 * 0x803E7468 into sp+8 and draws it at (int)x, (int)y with Font_DrawStringMeasured.
 * Host-side effect: draws. */
void port_TDLGraph_DrawPercentText(CPUState* ctx) {
    enum { FRAME = 0x50 };
    const u32 self = ctx->gpr[3];
    const f64 x = ctx->fpr[1], y = ctx->fpr[2];
    const u32 sp = port_frame_enter(ctx, FRAME);
    if (g_u32(ctx, self + DLGRAPH_FLAGS) & 2u) {
        g_w8(ctx, sp + STK_TEXT, 0);
        s32 v = (s32)ctiwz(ctx, fmuls(lfs(ctx, F32_100_0), lfs(ctx, self + DLGRAPH_PROGRESS)), sp + 0x10);
        if (v < 0) v = 0; else if (v > 0x64) v = 0x64;
        guest_call(ctx, K_sprintf, sp + STK_TEXT, G_STR_PCT_3D_PCT, (u32)v);
        const u32 ix = ctiwz(ctx, x, sp + 0x10);
        const u32 iy = ctiwz(ctx, y, sp + 0x18);
        guest_call(ctx, K_Font_DrawStringMeasured, self, ix, iy, sp + STK_TEXT);
    }
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TDLGraph_DrawTimeRemaining(this, x, y) (original: 0x8002CBA4, 102 ins): when flag 1 of +0x20
 * is set and the remaining frames (+0x2c) are positive: formats "m:ss.f" (frames/1800 minutes,
 * (frames/30)%60 seconds, (frames%30)/3) with 0x803E7470, or "ss.f" with 0x803E747C when under a
 * minute, and draws it at (int)x, (int)y.  Then, if the last-sample (+0x30) is positive, +0x24 -
 * +0x30 > 0x4b and the rate (+0x1c) exceeds pool(-0x7c38): re-estimates +0x2c from the rate
 * (capped 0x464f) and stores +0x30 = +0x24.  Finally decrements +0x2c while it is above 5.
 * Host-side effect: draws. */
void port_TDLGraph_DrawTimeRemaining(CPUState* ctx) {
    enum { FRAME = 0x50 };
    const u32 self = ctx->gpr[3];
    const f64 x = ctx->fpr[1], y = ctx->fpr[2];
    const u32 sp = port_frame_enter(ctx, FRAME);
    if (g_u32(ctx, self + DLGRAPH_FLAGS) & 1u) {
        g_w8(ctx, sp + STK_TEXT, 0);
        const s32 frames = g_s32(ctx, self + DLGRAPH_REMAINING);
        if (frames > 0) {
            const s32 total = frames / 30;                  /* r8: seconds */
            const s32 mins = frames / 0x708;
            const s32 secs = total - (total / 60) * 60;
            const s32 tenths = (frames - total * 30) / 3;
            if (mins > 0) guest_call(ctx, K_sprintf, sp + STK_TEXT, G_STR_PCT_D_PCT_02D_PCT_D, (u32)mins, (u32)secs, (u32)tenths);
            else guest_call(ctx, K_sprintf, sp + STK_TEXT, G_STR_PCT_D_PCT_D, (u32)secs, (u32)tenths);
            const u32 ix = ctiwz(ctx, x, sp + 0x18);
            const u32 iy = ctiwz(ctx, y, sp + 0x20);
            guest_call(ctx, K_Font_DrawStringMeasured, self, ix, iy, sp + STK_TEXT);
            const s32 last = g_s32(ctx, self + DLGRAPH_LAST_SAMPLE);
            if (last > 0) {
                const s32 now = g_s32(ctx, self + DLGRAPH_FRAME);
                if (now - last > 0x4b) {
                    const f64 rate = lfs(ctx, self + DLGRAPH_PROGRESS);
                    if (rate > lfs(ctx, F32_1EM5)) {
                        const f64 f3 = lfs(ctx, F32_1_0_7C4C);
                        const f64 f2 = fdivs(f3, rate);
                        g_w32(ctx, sp + 0x24, (u32)now ^ 0x80000000u);
                        g_w32(ctx, sp + 0x20, 0x43300000u);
                        const f64 d = fsubs(lfd(ctx, sp + 0x20), lfd(ctx, G_DLGRAPH_BIAS_S32_F64));
                        const f64 r = fmuls(fsubs(f2, f3), d);
                        g_w32(ctx, self + DLGRAPH_REMAINING, ctiwz(ctx, r, sp + 0x18));
                        if (g_s32(ctx, self + DLGRAPH_REMAINING) > 0x464f) g_w32(ctx, self + DLGRAPH_REMAINING, 0x464f);
                        g_w32(ctx, self + DLGRAPH_LAST_SAMPLE, g_u32(ctx, self + DLGRAPH_FRAME));
                    }
                }
            }
            const s32 cur = g_s32(ctx, self + DLGRAPH_REMAINING);
            if (cur > 5) g_w32(ctx, self + DLGRAPH_REMAINING, (u32)(cur - 1));
        }
    }
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TDLGraph_DrawBar(this, pos, size) (original: 0x8002CD3C, 95 ins): the download bar from
 * float pairs pos (x, y) and size (w, h): a coloured 2D strip (4 verts, colour 0xFF) for the
 * frame (one pool unit larger on each side), then the filled part (width = w * progress at +0x1c,
 * colour +0x34) and the remainder (starting at x + w, colour +0x38).  The strip descriptor words
 * at sp+8 are the vertex / colour pointers plus two words from 0x803E744C.  Host-side effect:
 * draws. */
void port_TDLGraph_DrawBar(CPUState* ctx) {
    enum { FRAME = 0x60 };
    const u32 self = ctx->gpr[3], pos = ctx->gpr[4], size = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, FRAME);
    const u32 V = sp + 0x28, C = sp + 0x18;
    {
        const f64 f5 = lfs(ctx, F32_2_0_7C40);
        const f64 f3 = lfs(ctx, pos + 0), f0 = lfs(ctx, size + 0), f1 = lfs(ctx, pos + 4);
        const f64 f4 = fsubs(f3, f5), f2 = fadds(f3, f0);
        const f64 h = lfs(ctx, size + 4);
        const f64 g0 = fadds(f1, h);
        const f64 g3 = fadds(f5, f2), g2 = fsubs(f1, f5);
        const f64 g0b = fadds(f5, g0);
        g_w32(ctx, sp + 0x08, V);
        g_w32(ctx, sp + 0x0c, C);
        g_w32(ctx, sp + 0x10, g_u32(ctx, G_DLGRAPH_BAR_PARAM_C));
        g_w32(ctx, sp + 0x14, g_u32(ctx, G_DLGRAPH_BAR_PARAM_D));
        for (u32 o = 0; o < 16; o += 4) g_w32(ctx, C + o, 0xFF);
        stfs(ctx, sp + 0x40, f4); stfs(ctx, sp + 0x28, f4);
        stfs(ctx, sp + 0x38, g3); stfs(ctx, sp + 0x30, g3);
        stfs(ctx, sp + 0x34, g2); stfs(ctx, sp + 0x2c, g2);
        stfs(ctx, sp + 0x44, g0b); stfs(ctx, sp + 0x3c, g0b);
        setf(ctx, 1, lfs(ctx, F32_M2_0_7C34));
        guest_call(ctx, K_Gfx_DrawColoredStrip2D, sp + 0x08, 4, 2);
    }
    {
        const u32 col = g_u32(ctx, self + DLGRAPH_COLOR_FILL);
        for (u32 o = 0; o < 16; o += 4) g_w32(ctx, C + o, col);
        const f64 f5 = lfs(ctx, pos + 0), f4 = lfs(ctx, size + 0), f2 = lfs(ctx, pos + 4);
        const f64 f0 = fadds(lfs(ctx, size + 4), f2);
        setf(ctx, 1, lfs(ctx, F32_M1_0_7C30));
        stfs(ctx, sp + 0x40, f5); stfs(ctx, sp + 0x28, f5);
        const f64 f3 = fmadds(ctx, f4, lfs(ctx, self + DLGRAPH_PROGRESS), f5);
        stfs(ctx, sp + 0x34, f2); stfs(ctx, sp + 0x2c, f2);
        stfs(ctx, sp + 0x38, f3); stfs(ctx, sp + 0x30, f3);
        stfs(ctx, sp + 0x44, f0); stfs(ctx, sp + 0x3c, f0);
        guest_call(ctx, K_Gfx_DrawColoredStrip2D, sp + 0x08, 4, 2);
    }
    {
        const f64 f0 = fadds(lfs(ctx, size + 0), lfs(ctx, pos + 0));
        const u32 col = g_u32(ctx, self + DLGRAPH_COLOR_REST);
        setf(ctx, 1, lfs(ctx, F32_M1_0_7C30));
        for (u32 o = 0; o < 16; o += 4) g_w32(ctx, C + o, col);
        stfs(ctx, sp + 0x40, f0); stfs(ctx, sp + 0x28, f0);
        guest_call(ctx, K_Gfx_DrawColoredStrip2D, sp + 0x08, 4, 2);
    }
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TDLGraph_Render(this) (original: 0x8002D12C, 33 ins): src-alpha blend, full-screen view, the
 * bar (pos 0x803E7434, size 0x803E743C), the time remaining at the pool position (-0x7c1c,
 * -0x7c18), the percent text at (-0x7c14, -0x7c18), screen shift, the pulse colours update and
 * the frame counter (+0x24) increment.  Host-side effect: draws. */
void port_TDLGraph_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_Nj_SetBlendSrcAlpha);
    guest_call(ctx, K_Gx_ResetFullScreenView);
    guest_call(ctx, K_DLGraph_DrawBar, self, G_DLGRAPH_BAR_POS_XY, G_DLGRAPH_BAR_SIZE_WH);
    setf(ctx, 1, lfs(ctx, DLGRAPH_TIME_X));
    setf(ctx, 2, lfs(ctx, DLGRAPH_TEXT_Y));
    guest_call(ctx, K_DLGraph_DrawTimeRemaining, self);
    setf(ctx, 1, lfs(ctx, DLGRAPH_PERCENT_X));
    setf(ctx, 2, lfs(ctx, DLGRAPH_TEXT_Y));
    guest_call(ctx, K_DLGraph_DrawPercentText, self);
    guest_call(ctx, K_Gx_ApplyScreenShift);
    guest_call(ctx, K_DLGraph_UpdatePulseColors, self);
    g_w32(ctx, self + DLGRAPH_FRAME, g_u32(ctx, self + DLGRAPH_FRAME) + 1);
}

/* PSO3_TRingEffect_Render(this) (original: 0x80030244, 73 ins): draws a ring model.  Looks up the
 * owning field object (FindAlive(u16 at +0x358)); when found and alive, asks it (virtual slot
 * +0x28 with the pool floats -0x7b78 / -0x7b74) whether to draw; with no owner it draws.  Binds
 * the texture list of model SMALL_DATA(-0x5ce0) entry 1, pushes a matrix, translates (+0x38), rotates Y
 * (+0x60), scales (+0x68) and draws object +0x34: for mode (+0x334) 0 or 1 plainly, for mode 2
 * with the constant material at +0x340 and render-flag bits 0x8820 set during the draw (the old
 * flags are saved in SMALL_DATA(-0x58a8)), then restores the default material / attributes.
 * Host-side effect: draws. */
void port_TRingEffect_Render(CPUState* ctx) {
    enum { FRAME = 0x20 };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    (void)sp;
    u32 draw = 1;
    const u32 owner = guest_call(ctx, PSO3_FieldObj_FindAlive, g_u16(ctx, self + RINGFX_OWNER_ID));
    if (owner != 0) {
        if (guest_call(ctx, PSO3_TObject_IsAliveChain_8013453C, owner) != 0) {
            setf(ctx, 1, lfs(ctx, G_F32_400_0_F7C8));
            setf(ctx, 2, lfs(ctx, G_F32_20_0_F7CC));
            const u32 fn = g_u32(ctx, g_u32(ctx, owner + OBJ_VTABLE) + 0x28);
            ctx->gpr[12] = fn;
            draw = guest_call(ctx, fn, owner);
        }
    }
    if (draw != 0) {
        const u32 aux = guest_call(ctx, PSO3_BinModel_GetEntryAux0C_8001B69C, g_u32(ctx, G_ICE_EFF_MODEL), 1);
        guest_call(ctx, K_Nj_SetTexList, aux);
        guest_call(ctx, K_Nj_PushMatrix);
        guest_call(ctx, K_Nj_Translate, self + RINGFX_POS);
        guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, self + RINGFX_ROT_Y));
        guest_call(ctx, K_Nj_ScaleV, self + RINGFX_SCALE);
        const s32 mode = g_s32(ctx, self + RINGFX_MODE);
        if (mode == 2) {
            const u32 flags = g_u32(ctx, G_NJ_RENDER_MODE);
            g_w32(ctx, G_GAME_SAVED_RENDER_MODE, flags);
            g_w32(ctx, G_NJ_RENDER_MODE, flags | 0x8820u);
            guest_call(ctx, K_Nj_SetConstantMaterial, self + RINGFX_MATERIAL);
            guest_call(ctx, K_Nj_DrawObject, g_u32(ctx, self + RINGFX_OBJECT));
            g_w32(ctx, G_NJ_RENDER_MODE, g_u32(ctx, G_NJ_RENDER_MODE) & 0xFFFF77DFu);
            guest_call(ctx, K_Nj_SetConstantAttr, 0xFF00u, 0);
            guest_call(ctx, K_Nj_SetConstantMaterial, G_GAME_FIGURE_BASE_MATERIAL);
            g_w32(ctx, G_NJ_RENDER_MODE, g_u32(ctx, G_GAME_SAVED_RENDER_MODE));
        } else if (mode >= 0 && mode < 2) {
            guest_call(ctx, K_Nj_DrawObject, g_u32(ctx, self + RINGFX_OBJECT));
        }
        guest_call(ctx, K_Nj_PopMatrix);
    }
    port_frame_leave(ctx, FRAME);
}

/* ---- pass 2: names for the screen-capture, fade, lightning, dead-spot, step and dual-trail effects ---- */
/* TScreenCaptureEffect: flags word (+0x1c bit 0 = a capture exists); GetFlags bit 4 = do not draw */
enum { SCREENCAP_FLAGS = 0x1c, SCREENCAP_CAPTURED = 1, SCREENCAP_NO_DRAW = 4 };
#define SCREENCAP_BLEND_ALPHA  SMALL_DATA(-0x7f60)   /* u8 0x8F: alpha of the captured frame when it is drawn back */
#define F32_0_0_7B38           CONST_POOL(-0x7b38)    /* f32 0.0: depth of the captured-frame quad */
/* Nj_SetFadeMode arguments of the two fade interpolators */
enum { NJFADE_MODE_1D00 = 0x1d00, NJFADE_MODE_2500 = 0x2500 };
/* NJ_RENDER_MODE bits the constant-material drawers set (0x8820) and the mask that clears them again;
 * the constant attribute (0xFF00 mask) value of BeginDraw */
#define RENDER_CONSTMAT_BITS   0x8820u
#define RENDER_CONSTMAT_CLEAR  0xFFFF77DFu
#define CONSTATTR_MASK         0xFF00u
enum { CONSTATTR_VALUE = 0x800 };
/* TConstantMaterialDraw: vtable word at +0x14 and its value after the destructor ran */
enum { CONSTMAT_VTABLE_SLOT = 0x14 };
#define CONSTMAT_VTABLE_VALUE  G_CONSTMAT_VTABLE_VALUE
/* TLightningBolt: draw flag, point count, point array (12 bytes each), colour word */
enum { LBOLT_ACTIVE = 0x340, LBOLT_COUNT = 0x38, LBOLT_POINTS = 0x108, LBOLT_COLOR = 0x32c };
/* TLightningBolt_Render stack: the projected point (x, y, z), the two half-width arrays (x, y; one f32 per
 * point), the screen points (x, y, 1/z; 12 bytes each) and the ribbon vertices */
enum { STK_LB_X = 0x08, STK_LB_Y = 0x0c, STK_LB_Z = 0x10, STK_LB_HALF_Y = 0x14, STK_LB_HALF_X = 0x58,
       STK_LB_SCREEN = 0x9c, STK_LB_VERTS = 0x168 };
/* ribbon vertex (0x18 bytes): x, y, z, u, v, colour word */
enum { LBV_X = 0x00, LBV_Y = 0x04, LBV_Z = 0x08, LBV_U = 0x0c, LBV_V = 0x10, LBV_COLOR = 0x14, LBV_STRIDE = 0x18 };
#define LBOLT_SCREEN_H  CONST_POOL(-0x7980)  /* f32 480.0: screen height, scales the projection */
#define F32_1_0_7990    CONST_POOL(-0x7990)  /* f32 1.0: depth clamp and ribbon u / v step */
#define F32_0_0_7984    CONST_POOL(-0x7984)  /* f32 0.0: first u / v */
/* TDeadSpot */
enum { DEADSPOT_QUAD = 0x1c, DEADSPOT_POS = 0x7c, DEADSPOT_TEXLIST = 0xb8, DEADSPOT_TEXNUM = 0xbc,
       DEADSPOT_FADE = 0xc4, CAMERA_POS = 0x178, DEADSPOT_ZALPHA_MODE = 0x8f };
#define F32_0_0_7944       CONST_POOL(-0x7944)   /* f32 0.0: the fade must exceed this */
#define DEADSPOT_MAX_DIST_SQ CONST_POOL(-0x793c) /* f32 22500.0: (150 units)^2 */
/* TFadeEffect: fade value (f32 0..255), its byte copy and the vertex colour word */
enum { FADEFX_VALUE = 0x1c, FADEFX_COLOR = 0x20, FADEFX_BYTE = 0x23 };
/* TFadeEffect_Render stack: strip descriptor (vertices, colours, 0, count), colours, vertices, the
 * int-to-double conversion slots */
enum { STK_FADEFX_DESC = 0x18, STK_FADEFX_COLORS = 0x08, STK_FADEFX_VERTS = 0x28, STK_FADEFX_CVT = 0x48,
       STK_FADEFX_CVT_HI = 0x50, STK_FADEFX_CVT_LO = 0x54 };
#define F32_0_0_7690      CONST_POOL(-0x7690)    /* f32 0.0: strip origin / fully transparent */
#define F32_640_0         CONST_POOL(-0x768c)    /* f32 640.0: screen width */
#define F32_480_0         CONST_POOL(-0x7688)    /* f32 480.0: screen height */
#define F32_M10_0         CONST_POOL(-0x7684)    /* f32 -10.0: strip depth */
#define CVT_DOUBLE_HI     0x43300000u            /* high word of the 2^52 magic double (int -> double) */
#define FADEFX_CVT_BIAS   G_FADEFX_CVT_BIAS            /* f64 2^52: bias subtracted after the magic conversion */
/* TDrawLineStepA/B/C: fade value, its byte copy; A also holds a chat-log block (+0x24, arg +0x20) and
 * keeps its finish callback at +0x28; B and C keep it at +0x24 */
enum { STEP_FADE = 0x1c, STEP_ALPHA_BYTE = 0x23, STEPA_BLOCK = 0x24, STEPA_BLOCK_ARG = 0x20,
       STEPA_CALLBACK = 0x28, STEP_CALLBACK = 0x24, STK_STEPA_CVT = 0x08 };
#define STEPA_LIMIT   CONST_POOL(-0x767c)        /* f32 128.0: A stops here */
#define STEPA_RATE    CONST_POOL(-0x7670)        /* f32 2.0: A's fade per update */
#define STEP_RATE     CONST_POOL(-0x7678)        /* f32 8.0: B / C fade per update */
#define STEPC_LIMIT   G_STEPC_LIMIT        /* f32 255.0: C stops here */
#define VTABLE_STEPA  G_VTABLE_STEPA
#define VTABLE_STEPB  G_VTABLE_STEPB
/* TFadeStateMachine: threshold, raise height, level, state, figure, motion pair, phase */
enum { FSM_THRESHOLD = 0x1c, FSM_RAISE = 0x20, FSM_LEVEL = 0x24, FSM_STATE = 0x28, FSM_MOTION = 0x2c,
       FSM_MOTION_LEN = 0x30, FSM_FIGURE = 0x34, FSM_PHASE = 0x38 };
enum { FSM_RISING = 0, FSM_FALLING = 1, FSM_FOLLOW = 2, FSM_HIDDEN = 3 };
/* TFadeStateMachine_Render stack: constant material (f32[4]), position (x, y, z), the Ninja state save */
enum { STK_FSMR_MATERIAL = 0x08, STK_FSMR_POS = 0x18, STK_FSMR_SAVE = 0x24, STK_FSMR_REGS = 0x48 };
#define FSM_RENDER_BITS 0x8021u                  /* NJ_RENDER_MODE bits set while the fade figure draws */
/* TFadeStateMachine_Update stack: Ninja state save, the conversion slots, saved r31 */
enum { STK_FSMU_SAVE = 0x08, STK_FSMU_CVT_HI = 0x28, STK_FSMU_CVT_LO = 0x2c, STK_FSMU_R31 = 0x3c };
#define FSM_LEVEL_STEP  CONST_POOL(-0x3DA8)      /* f32 0.01: level change per update */
#define F32_255_0_3DA4  CONST_POOL(-0x3DA4)      /* f32 255.0: alpha byte range */
#define F32_1_0_3DA0    CONST_POOL(-0x3DA0)      /* f32 1.0: phase step / level base */
#define F32_0_0_3D9C    CONST_POOL(-0x3D9C)      /* f32 0.0: phase after the wrap */
/* TItemDualTrail: flag word tests (TestFlags1C0), equip slots, virtuals, holder and trail effects */
enum { ITEM_FLAG_HIDDEN = 1, ITEM_FLAG_DUAL = 0x400, ITEM_FLAG_HELD = 0x800,
       DUALTRAIL_SLOT_A = 0x30, DUALTRAIL_SLOT_B = 0x23,
       DUALTRAIL_VIRT_PREPARE = 0xDC, DUALTRAIL_HOLDER = 0xF8, DUALTRAIL_HOLDER_SLOT = 0xFC,
       DUALTRAIL_HOLDER_VIRT = 0xC8, DUALTRAIL_EFFECTS = 0x194, DUALTRAIL_EFFECT_COUNT = 4 };
/* TEnvMapModelRenderer: kind (colour index), age, position, yaw; the entry of the env-map bin it draws */
enum { ENVMAP_KIND = 0x1e, ENVMAP_POS = 0x24, ENVMAP_AGE = 0x34, ENVMAP_YAW = 0x38,
       ENVMAP_MAX_AGE = 100, ENVMAP_BIN_ENTRY = 4, ENVMAP_SCALE_GUARD = 4 };
enum { STK_ENVMAP_MATERIAL = 0x08, STK_ENVMAP_SAVE = 0x18, STK_ENVMAP_REGS = 0x44 };
#define ENVMAP_SCALE_INIT  CONST_POOL(-0x34CC)   /* f32 0.26: the scale stored on first use */

/* PSO3_TScreenCaptureEffect_Render(this) (original: 0x80031424, 37 ins): unless GetFlags(this) has
 * bit 4: when the capture flag (+0x1c bit 0) is set and IsCaptureReady() == 1, draws the captured
 * frame (full-screen view, fog off, 2D textured blend with alpha byte SMALL_DATA(-0x7f60) << 24 and the
 * pool float -0x7b38, fog on, screen shift, Global_Set8fClearBit); when the flag is clear it
 * requests a capture and copies the framebuffer to the texture.  Then, if GetFlag10() is set,
 * clears it and sets the TEV swap alpha-from-red.  Host-side effect: draws / GX copy. */
void port_TScreenCaptureEffect_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    /* flag bit 4: the effect is not drawn at all */
    if ((guest_call(ctx, PSO3_TScreenCaptureEffect_GetFlags, self) & SCREENCAP_NO_DRAW) != 0) return;
    /* a capture exists: draw it back over the whole screen once it is ready */
    if ((g_u32(ctx, self + SCREENCAP_FLAGS) & SCREENCAP_CAPTURED) != 0) {
        if (guest_call(ctx, PSO3_TScreenCaptureEffect_IsCaptureReady) == 1) {
            guest_call(ctx, K_Gx_ResetFullScreenView);
            guest_call(ctx, K_Fog_Disable);
            setf(ctx, 1, lfs(ctx, F32_0_0_7B38));
            guest_call(ctx, PSO3_Gx_Setup2DTexturedBlendState, g_u8(ctx, SCREENCAP_BLEND_ALPHA) << 24, 0);
            guest_call(ctx, K_Fog_Enable);
            guest_call(ctx, K_Gx_ApplyScreenShift);
            guest_call(ctx, PSO3_Global_Set8fClearBit);
        }
    } else {
        /* no capture yet: ask for one and copy the framebuffer into its texture */
        guest_call(ctx, PSO3_TScreenCaptureEffect_RequestCapture);
        guest_call(ctx, K_Gx_CopyFramebufferToTexture);
    }
    /* flag 0x10: clear it and restore the TEV swap (alpha from red) */
    if (guest_call(ctx, PSO3_TScreenCaptureEffect_GetFlag10) != 0) {
        guest_call(ctx, PSO3_TScreenCaptureEffect_ClearFlag10);
        guest_call(ctx, PSO3_Gx_SetTevSwapAlphaFromRed_8009EA70);
    }
}

/* PSO3_TScreenCaptureEffect_Render2() (original: 0x80031528, 13 ins): when the capture effect's
 * flag 0x10 is set, resets the TEV swap mode (Gx_SetTevSwapMode_Thunk(0)). */
void port_TScreenCaptureEffect_Render2(CPUState* ctx) {
    if (guest_call(ctx, PSO3_TScreenCaptureEffect_GetFlag10) != 0) guest_call(ctx, PSO3_Gx_SetTevSwapMode_Thunk, 0);
}

/* PSO3_TFadeInterpolator_BeginDraw(this) (original: 0x8003C2C0, 10 ins): constant-material begin
 * (this passes through), then 0x80392B74(0x1d00). */
void port_TFadeInterpolator_BeginDraw(CPUState* ctx) {
    guest_call(ctx, K_ConstantMaterialDraw_BeginDraw);
    guest_call(ctx, K_Nj_SetFadeMode, NJFADE_MODE_1D00);
}

/* PSO3_TFadeInterpolator2_BeginDraw(this) (original: 0x8003D850, 10 ins): as above with 0x2500. */
void port_TFadeInterpolator2_BeginDraw(CPUState* ctx) {
    guest_call(ctx, K_ConstantMaterialDraw_BeginDraw);
    guest_call(ctx, K_Nj_SetFadeMode, NJFADE_MODE_2500);
}

/* PSO3_TFadeInterpolator_EndDraw() (original: 0x8003E1A0, 18 ins): clears render-flag bits 0x8820
 * (and the others of mask 0xFFFF77DF), SetConstantAttr(0xFF00, 0), 0x80392B74(0x2500). */
void port_TFadeInterpolator_EndDraw(CPUState* ctx) {
    g_w32(ctx, G_NJ_RENDER_MODE, g_u32(ctx, G_NJ_RENDER_MODE) & RENDER_CONSTMAT_CLEAR);
    guest_call(ctx, K_Nj_SetConstantAttr, CONSTATTR_MASK, 0);
    guest_call(ctx, K_Nj_SetFadeMode, NJFADE_MODE_2500);
}

/* PSO3_TConstantMaterialDraw_BeginDraw(material) (original: 0x8003E1E8, 54 ins): sets render-flag
 * bits 0x8820, the constant material (the argument) and the constant attribute (0xFF00, 0x800). */
void port_TConstantMaterialDraw_BeginDraw(CPUState* ctx) {
    const u32 mat = ctx->gpr[3];
    g_w32(ctx, G_NJ_RENDER_MODE, g_u32(ctx, G_NJ_RENDER_MODE) | RENDER_CONSTMAT_BITS);
    guest_call(ctx, K_Nj_SetConstantMaterial, mat);
    guest_call(ctx, K_Nj_SetConstantAttr, CONSTATTR_MASK, CONSTATTR_VALUE);
}

/* PSO3_TConstantMaterialDraw_Dtor(this, flags) (original: 0x8003E2F8, 18 ins): for a non-null
 * object sets the vtable word +0x14 = 0x80436CB0 and frees it (SysFree) when (s16)flags > 0.
 * Returns this. */
void port_TConstantMaterialDraw_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    if (self != 0) {
        g_w32(ctx, self + CONSTMAT_VTABLE_SLOT, CONSTMAT_VTABLE_VALUE);
        if ((s16)flags > 0) guest_call(ctx, K_SysFree, self);
    }
    ctx->gpr[3] = self;
}

/* NJ_VIEW_SCREEN fields (named in readability round 3). */
enum {
    VSCR_WIDTH = 0x1C,   /* f32 view-screen width term */
    VSCR_DISTANCE = 0x18,   /* f32 projection plane distance */
    VSCR_CENTRE_X = 0x8,   /* f32 screen centre x */
    VSCR_CENTRE_Y = 0xC,   /* f32 screen centre y */
};

/* PSO3_TLightningBolt_Render(this) (original: 0x8003C8B4, 210 ins): draws the lightning as a
 * camera-facing ribbon.  When +0x340 is non-zero: saves the render flags (SMALL_DATA(-0x58a8)) and sets
 * bit 0x10; projects each of the +0x38 points (this + 0x108 + 12 * i, Nj_CalcPoint into sp+8) and
 * stores per point a screen position (sp+0x9c + 12 i: x, y, 1/z) and two widths (sp+0x58[i],
 * sp+0x14[i]) scaled by the config at 0x8053D3A8; then for each segment builds a quad of two
 * vertices pairs across the segment normal (vertices of 0x18 bytes at sp+0x168, colour word
 * +0x32c | 0xFFFFFF, v advancing by pool(-0x7990)), the last quad closes with the last widths, and
 * draws them (0x800FBD24(verts, 2 * n, SMALL_DATA(-0x5ca8), 1)); finally restores the constant material
 * 0x80446E10 and the render flags.  With n == 0 the original reads f24 / f25 left over from the
 * caller (callee-saved registers) - read the same way.  Host-side effect: draws. */
void port_TLightningBolt_Render(CPUState* ctx) {
    enum { FRAME = 0x560 };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    if (g_u32(ctx, self + LBOLT_ACTIVE) != 0) {
        /* save the render mode (restored at the end) and project every point to the screen */
        const u32 cfg = G_NJ_VIEW_SCREEN;
        const u32 flags = g_u32(ctx, G_NJ_RENDER_MODE);
        g_w32(ctx, G_GAME_SAVED_RENDER_MODE, flags);
        g_w32(ctx, G_NJ_RENDER_MODE, flags | 0x10u);
        const f64 one = lfs(ctx, LBOLT_SCREEN_H);
        f64 f0 = fmuls(one, lfs(ctx, cfg + VSCR_WIDTH));
        const f64 f23c = lfs(ctx, cfg + VSCR_DISTANCE);
        const f64 f31c = lfs(ctx, cfg + VSCR_CENTRE_X);
        f0 = fdivs(one, f0);
        const f64 f27c = lfs(ctx, cfg + VSCR_CENTRE_Y);
        const u32 color = g_u32(ctx, self + LBOLT_COLOR) | 0x00FFFFFFu;
        const f64 zmax = lfs(ctx, F32_1_0_7990);
        const f64 f26c = fmuls(f23c, f0);
        s32 i = 0;
        while (i < g_s32(ctx, self + LBOLT_COUNT)) {
            const u32 off = (u32)i * 12u;
            guest_call(ctx, K_Nj_CalcPoint, 0, self + LBOLT_POINTS + off, sp + STK_LB_X);
            if (lfs(ctx, sp + STK_LB_Z) >= zmax) stfs(ctx, sp + STK_LB_Z, zmax);
            const f64 z = lfs(ctx, sp + STK_LB_Z);
            const u32 pt = sp + STK_LB_SCREEN + off;
            const f64 y = lfs(ctx, sp + STK_LB_Y);
            const f64 f2 = -z;
            const f64 x = lfs(ctx, sp + STK_LB_X);
            const f64 ny = -y;
            i++;
            const f64 inv = fdivs(zmax, f2);
            stfs(ctx, sp + STK_LB_Y, ny);
            const f64 w1 = fmuls(f26c, inv), w2 = fmuls(f23c, inv);
            const f64 px = fmadds(ctx, x, w1, f31c);
            stfs(ctx, sp + STK_LB_HALF_X + (u32)(i - 1) * 4u, w1);
            const f64 py = fmadds(ctx, ny, w2, f27c);
            stfs(ctx, sp + STK_LB_HALF_Y + (u32)(i - 1) * 4u, w2);
            stfs(ctx, pt + 0, px);
            stfs(ctx, pt + 4, py);
            stfs(ctx, pt + 8, inv);
        }
        /* ribbon: one quad edge per segment, widened across the segment normal */
        const f64 vstep = lfs(ctx, F32_1_0_7990);
        const f64 f23_0 = lfs(ctx, F32_0_0_7984);
        f64 f23 = f23_0;
        const f64 f22 = f23_0;
        f64 f30 = lfs(ctx, sp + STK_LB_SCREEN), f29 = lfs(ctx, sp + STK_LB_SCREEN + 4), f28 = lfs(ctx, sp + STK_LB_SCREEN + 8);
        f64 f24 = ctx->fpr[24], f25 = ctx->fpr[25];
        u32 vp = sp + STK_LB_VERTS, pp = sp + STK_LB_SCREEN + 12;
        s32 n = 0;
        for (;;) {
            const s32 cnt = g_s32(ctx, self + LBOLT_COUNT);
            if (!(n < cnt - 1)) break;
            const f64 f26 = lfs(ctx, pp + 4), f27 = lfs(ctx, pp + 0);
            f24 = fsubs(f26, f29);
            f25 = fsubs(f27, f30);
            const f64 sq = fmuls(f24, f24);
            setf(ctx, 1, fmadds(ctx, f25, f25, sq));
            guest_call(ctx, K_sqrtf);
            const f64 inv = fdivs(vstep, ctx->fpr[1]);
            const f64 b = lfs(ctx, sp + STK_LB_HALF_X + (u32)n * 4u);
            const f64 a = lfs(ctx, sp + STK_LB_HALF_Y + (u32)n * 4u);
            n++;
            f25 = fmuls(f25, inv);
            f24 = fmuls(f24, inv);
            const f64 t1 = fmuls(f24, b);
            const f64 t0 = fmuls(-f25, a);
            const f64 u1 = fmuls(vstep, t1);
            const f64 u3 = fmuls(vstep, t0);
            const f64 xa = fadds(f30, u1), xb = fsubs(f30, u1);
            const f64 ya = fadds(f29, u3), yb = fsubs(f29, u3);
            stfs(ctx, vp + LBV_X, xa);
            stfs(ctx, vp + LBV_Y, ya);
            f30 = f27;
            f29 = f26;
            stfs(ctx, vp + LBV_Z, f28);
            stfs(ctx, vp + LBV_U, f22);
            stfs(ctx, vp + LBV_V, f23);
            g_w32(ctx, vp + LBV_COLOR, color);
            stfs(ctx, vp + LBV_STRIDE + LBV_X, xb);
            stfs(ctx, vp + LBV_STRIDE + LBV_Y, yb);
            stfs(ctx, vp + LBV_STRIDE + LBV_Z, f28);
            f28 = lfs(ctx, pp + 8);
            pp += 0xc;
            stfs(ctx, vp + LBV_STRIDE + LBV_U, vstep);
            stfs(ctx, vp + LBV_STRIDE + LBV_V, f23);
            f23 = fadds(f23, vstep);
            g_w32(ctx, vp + LBV_STRIDE + LBV_COLOR, color);
            vp += 2 * LBV_STRIDE;
        }
        /* the last point closes the ribbon with the last widths */
        {
            const s32 cnt = g_s32(ctx, self + LBOLT_COUNT);
            const f64 b = lfs(ctx, sp + STK_LB_HALF_X - 4 + (u32)cnt * 4u);
            const f64 a = lfs(ctx, sp + STK_LB_HALF_Y - 4 + (u32)cnt * 4u);
            const f64 t1 = fmuls(f24, b);
            const f64 t0 = fmuls(-f25, a);
            const f64 u1 = fmuls(vstep, t1), u3 = fmuls(vstep, t0);
            const f64 xa = fadds(f30, u1), xb = fsubs(f30, u1);
            const f64 ya = fadds(f29, u3), yb = fsubs(f29, u3);
            stfs(ctx, vp + LBV_X, xa);
            stfs(ctx, vp + LBV_Y, ya);
            stfs(ctx, vp + LBV_Z, f28);
            stfs(ctx, vp + LBV_U, f23_0);
            stfs(ctx, vp + LBV_V, f23);
            g_w32(ctx, vp + LBV_COLOR, color);
            stfs(ctx, vp + LBV_STRIDE + LBV_X, xb);
            stfs(ctx, vp + LBV_STRIDE + LBV_Y, yb);
            stfs(ctx, vp + LBV_STRIDE + LBV_Z, f28);
            stfs(ctx, vp + LBV_STRIDE + LBV_U, vstep);
            stfs(ctx, vp + LBV_STRIDE + LBV_V, f23);
            g_w32(ctx, vp + LBV_STRIDE + LBV_COLOR, color);
        }
        /* draw 2 vertices per point, then put the constant material and render mode back */
        guest_call(ctx, K_Nj_SetAlphaBlendDefault);
        guest_call(ctx, K_Nj_DrawWithSetup, sp + STK_LB_VERTS, (u32)g_s32(ctx, self + LBOLT_COUNT) << 1,
                   g_u32(ctx, SMALL_DATA(-0x5ca8)), 1);
        guest_call(ctx, K_Nj_SetConstantMaterial, G_GAME_FIGURE_BASE_MATERIAL);
        g_w32(ctx, G_NJ_RENDER_MODE, g_u32(ctx, G_GAME_SAVED_RENDER_MODE));
    }
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TDeadSpot_Render(this) (original: 0x8003D92C, 77 ins): draws the dead-spot quad when the
 * draw-line control instance is not 1, the fade (+0xc4) exceeds pool(-0x7944) and the XZ distance
 * squared from this+0x7c to the camera position (+0x178 of SMALL_DATA(-0x5db8)) is below pool(-0x793c):
 * src-alpha blend, Z/alpha mode 0x8f, texture list +0xb8 / number +0xbc, quad (this+0x1c, 4, 1),
 * restore the alpha/Z state and render flags.  Host-side effect: draws. */
void port_TDeadSpot_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    /* only drawn while the draw-line control instance is not 1, the fade is up and the camera is within 150 units (XZ) */
    if (guest_call(ctx, K_DrawLineCtrl_GetInstance) == 1) return;
    if (!(lfs(ctx, self + DEADSPOT_FADE) > lfs(ctx, F32_0_0_7944))) return;
    guest_call(ctx, K_Vec3_DistXZSq, self + DEADSPOT_POS, g_u32(ctx, G_GAME_CAMERA_OBJ) + CAMERA_POS);
    if (!(ctx->fpr[1] < lfs(ctx, DEADSPOT_MAX_DIST_SQ))) return;
    /* src-alpha blend, texture, the quad; then restore the alpha / Z state and render mode */
    g_w32(ctx, G_GAME_SAVED_RENDER_MODE, g_u32(ctx, G_NJ_RENDER_MODE));
    guest_call(ctx, K_Nj_SetBlendSrcAlpha);
    guest_call(ctx, K_Gx_SetZAndAlphaMode, DEADSPOT_ZALPHA_MODE);
    guest_call(ctx, K_Nj_SetTexList, g_u32(ctx, self + DEADSPOT_TEXLIST));
    guest_call(ctx, K_Nj_SetTextureNum, g_u32(ctx, self + DEADSPOT_TEXNUM));
    guest_call(ctx, NJ_FN_DRAW_2D_UV, self + DEADSPOT_QUAD, 4, 1);
    guest_call(ctx, K_Gx_ApplyAlphaZState);
    g_w32(ctx, G_NJ_RENDER_MODE, g_u32(ctx, G_GAME_SAVED_RENDER_MODE));
}

/* PSO3_TFadeEffect_Render(this) (original: 0x8004B248, 77 ins): full-screen fade quad.  Resets the
 * full-screen view, sets colour blending (0,8) and (1,6), stores the fade value (+0x1c) as a byte at
 * +0x23 (fctiwz), builds a 4-vertex strip (pool -0x7690 / -0x768c / -0x7688 coordinates, colour
 * word +0x20 on each vertex; descriptor at sp+0x18) and draws it unless the byte equals pool(-0x7690)
 * (fully transparent); then applies the screen shift.  Host-side effect: draws. */
void port_TFadeEffect_Render(CPUState* ctx) {
    enum { FRAME = 0x60 };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    const u32 V = sp + STK_FADEFX_VERTS, C = sp + STK_FADEFX_COLORS;
    /* full-screen view with colour blending, then the quad strip descriptor */
    guest_call(ctx, K_Gx_ResetFullScreenView);
    guest_call(ctx, K_Nj_ColorBlendingMode, 0, 8);
    guest_call(ctx, K_Nj_ColorBlendingMode, 1, 6);
    g_w32(ctx, sp + STK_FADEFX_DESC, V);
    g_w32(ctx, sp + STK_FADEFX_DESC + 4, C);
    g_w32(ctx, sp + STK_FADEFX_DESC + 8, 0);
    g_w32(ctx, sp + STK_FADEFX_DESC + 12, 4);
    const f64 f3 = lfs(ctx, F32_0_0_7690);
    const f64 bias = lfd(ctx, FADEFX_CVT_BIAS);
    const f64 f2 = lfs(ctx, F32_640_0), f0 = lfs(ctx, F32_480_0);
    /* fade value -> byte (+0x23) through the magic-double conversion; four corners, all with the fade colour */
    g_w32(ctx, sp + STK_FADEFX_CVT_HI, CVT_DOUBLE_HI);
    g_w8(ctx, self + FADEFX_BYTE, ctiwz(ctx, lfs(ctx, self + FADEFX_VALUE), sp + STK_FADEFX_CVT));
    stfs(ctx, V + 0x00, f3);
    stfs(ctx, V + 0x04, f3);
    g_w32(ctx, C + 0x00, g_u32(ctx, self + FADEFX_COLOR));
    stfs(ctx, V + 0x08, f2);
    stfs(ctx, V + 0x0c, f3);
    g_w32(ctx, C + 0x04, g_u32(ctx, self + FADEFX_COLOR));
    stfs(ctx, V + 0x10, f2);
    stfs(ctx, V + 0x14, f0);
    g_w32(ctx, C + 0x08, g_u32(ctx, self + FADEFX_COLOR));
    stfs(ctx, V + 0x18, f3);
    stfs(ctx, V + 0x1c, f0);
    g_w32(ctx, C + 0x0c, g_u32(ctx, self + FADEFX_COLOR));
    g_w32(ctx, sp + STK_FADEFX_CVT_LO, g_u8(ctx, self + FADEFX_BYTE));
    const f64 a = fsubs(lfd(ctx, sp + STK_FADEFX_CVT_HI), bias);
    /* skipped when the byte is 0 (fully transparent) */
    if (!(f3 == a)) {
        setf(ctx, 1, lfs(ctx, F32_M10_0));
        guest_call(ctx, K_Gfx_DrawColoredStrip2D, sp + 0x18, 4, 0x16);
    }
    guest_call(ctx, K_Gx_ApplyScreenShift);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TDrawLineStepA_Update(this) (original: 0x8004B954, 35 ins): advances the fade (+0x1c) by
 * pool(-0x7670); once it reaches pool(-0x767c) it is clamped, the callback at +0x28 (if any) is
 * called with the task and flag 4 is set.  Then the byte at +0x23 = (int)(+0x1c) and
 * ChatLog_GetBlockViaThunkC(+0x24, +0x20) is called. */
void port_TDrawLineStepA_Update(CPUState* ctx) {
    enum { FRAME = 0x20 };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    /* fade up by 2 per update; at 128 clamp, call the finish callback and set flag 4 */
    const f64 lim = lfs(ctx, STEPA_LIMIT);
    stfs(ctx, self + STEP_FADE, fadds(lfs(ctx, self + STEP_FADE), lfs(ctx, STEPA_RATE)));
    if (lfs(ctx, self + STEP_FADE) >= lim) {
        stfs(ctx, self + STEP_FADE, lim);
        drwa_step_finish(ctx, self, STEPA_CALLBACK);
    }
    /* byte copy of the fade value, then the chat-log block call */
    g_w8(ctx, self + STEP_ALPHA_BYTE, ctiwz(ctx, lfs(ctx, self + STEP_FADE), sp + STK_STEPA_CVT));
    guest_call(ctx, K_ChatLog_GetBlockViaThunkC, g_u32(ctx, self + STEPA_BLOCK), g_u32(ctx, self + STEPA_BLOCK_ARG));
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TDrawLineStepA_Dtor(this, flags) (original: 0x8004B9E0, 26 ins): vtable 0x80438F68,
 * ChatLog_GetBlockViaThunkC(+0x24, 0), TTaskBase_Dtor(this, 0), Heap_Free when (s16)flags > 0.
 * Returns this. */
void port_TDrawLineStepA_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_STEPA);
        guest_call(ctx, K_ChatLog_GetBlockViaThunkC, g_u32(ctx, self + STEPA_BLOCK), 0);
        guest_call(ctx, K_TTaskBase_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, K_Heap_Free, self);
    }
    ctx->gpr[3] = self;
}

/* PSO3_TDrawLineStepB_Update(this) (original: 0x8004BB44, 27 ins): decreases the fade (+0x1c) by
 * pool(-0x7678); once it is <= pool(-0x7690) it is clamped, the callback at +0x24 (if any) is
 * called and flag 4 is set. */
void port_TDrawLineStepB_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    /* fade down by 8 per update; at 0 clamp, call the finish callback and set flag 4 */
    const f64 lim = lfs(ctx, F32_0_0_7690);
    stfs(ctx, self + STEP_FADE, fsubs(lfs(ctx, self + STEP_FADE), lfs(ctx, STEP_RATE)));
    if (lfs(ctx, self + STEP_FADE) <= lim) {
        stfs(ctx, self + STEP_FADE, lim);
        drwa_step_finish(ctx, self, STEP_CALLBACK);
    }
}

/* PSO3_TDrawLineStepB_Dtor(this, flags) (original: 0x8004BBB0, 22 ins): vtable 0x80438F80,
 * TTaskBase_Dtor(this, 0), Heap_Free when (s16)flags > 0.  Returns this. */
void port_TDrawLineStepB_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_STEPB);
        guest_call(ctx, K_TTaskBase_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, K_Heap_Free, self);
    }
    ctx->gpr[3] = self;
}

/* PSO3_TDrawLineStepC_Update(this) (original: 0x8004BC68, 27 ins): increases the fade (+0x1c) by
 * pool(-0x7678); once it is >= pool(-0x7674) it is clamped, the callback at +0x24 (if any) is
 * called and flag 4 is set. */
void port_TDrawLineStepC_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    /* fade up by 8 per update; at 255 clamp, call the finish callback and set flag 4 */
    const f64 lim = lfs(ctx, STEPC_LIMIT);
    stfs(ctx, self + STEP_FADE, fadds(lfs(ctx, self + STEP_FADE), lfs(ctx, STEP_RATE)));
    if (lfs(ctx, self + STEP_FADE) >= lim) {
        stfs(ctx, self + STEP_FADE, lim);
        drwa_step_finish(ctx, self, STEP_CALLBACK);
    }
}

/* PSO3_TAdDrawLineTask_SetFlag4_Thunk() (original: 0x80100078, 11 ins): SetFlag4 on the task at r13-0x5490
 * when there is one. */
void port_TAdDrawLineTask_SetFlag4_Thunk(CPUState* ctx) {
    const u32 task = g_u32(ctx, G_QUEST_FILE_MODE_RUN);
    if (task != 0) guest_call(ctx, K_TAdDrawLineTask_SetFlag4, task);
}

/* PSO3_TAdDrawLineTask_ClearFlag10_Thunk() (original: 0x80110FBC, 13 ins): with the task at r13-0x5438:
 * Object_Clear184(task), then ClearFlag10(task). */
void port_TAdDrawLineTask_ClearFlag10_Thunk(CPUState* ctx) {
    const u32 task = g_u32(ctx, G_SD_RADAR_TASK);
    if (task == 0) return;
    guest_call(ctx, K_Object_Clear184, task);
    guest_call(ctx, K_TAdDrawLineTask_ClearFlag10, g_u32(ctx, G_SD_RADAR_TASK));
}

/* PSO3_TFadeStateMachine_Render(fade) (original: 0x80268784): with a figure (+0x34) and not in
 * state 3: its motion (+0x2C / +0x30, frame +0x38) drawn at the figure's position raised by +0x20,
 * with GAME_FADE_TEXLIST, the alternate rotation interpolation, a saved Ninja state, render-mode
 * bits 0x8021 set, the constant material GAME_FADE_MATERIAL with alpha +0x24, and the alternate
 * blend (1, 4, 5, 0) */
void port_TFadeStateMachine_Render(CPUState* ctx) {
    const u32 fade = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x50);
    u32 s[2];
    stmw(ctx, f + STK_FSMR_REGS, 30, s);
    ctx->gpr[30] = fade;
    const u32 fig = rd(ctx, fade + FSM_FIGURE);
    if (fig && rd(ctx, fade + FSM_STATE) != FSM_HIDDEN) {
        /* the figure's position, raised by +0x20 */
        guest_call(ctx, PSO3_TCFigureCreatureBase_GetPosAndRot, fig, f + STK_FSMR_POS, 0);
        R_LFS(1, f + STK_FSMR_POS + 4); R_LFS(0, fade + FSM_RAISE); R_FADDS(0, 1, 0); R_STFS(0, f + STK_FSMR_POS + 4);
        guest_call(ctx, PSO3_Nj_SetTexList, rd(ctx, GAME_FADE_TEXLIST));
        guest_call(ctx, PSO3_Nj_PushMatrix);
        guest_call(ctx, PSO3_Nj_MotionRotAltInterpOn);
        guest_call(ctx, PSO3_Nj_Translate, f + STK_FSMR_POS);
        /* the fade material (alpha = level) as constant material, alternate blend, then the motion */
        ctx->gpr[31] = GAME_FADE_MATERIAL;
        ctx->gpr[4] = 0x80420000u;                          /* as the original leaves r4 (lis) */
        guest_call(ctx, PSO3_NjStateSave_Ctor, f + STK_FSMR_SAVE);
        mem_write32(ctx, NJ_RENDER_MODE, rd(ctx, NJ_RENDER_MODE) | FSM_RENDER_BITS);
        for (u32 i = 0; i < 0x10; i += 4) mem_write32(ctx, f + STK_FSMR_MATERIAL + i, rd(ctx, GAME_FADE_MATERIAL + i));
        R_LFS(0, fade + FSM_LEVEL); R_STFS(0, f + STK_FSMR_MATERIAL);
        guest_call(ctx, PSO3_Nj_SetConstantMaterial, f + STK_FSMR_MATERIAL);
        guest_call(ctx, NJ_FN_SET_ALT_BLEND, 1, 4, 5, 0);
        R_LFS(1, fade + FSM_PHASE);
        guest_call(ctx, PSO3_Nj_DrawMotion, rd(ctx, fade + FSM_MOTION), rd(ctx, fade + FSM_MOTION_LEN));
        guest_call(ctx, PSO3_NjStateSave_Dtor, f + STK_FSMR_SAVE, (u32)-1);
        guest_call(ctx, PSO3_Nj_MotionRotAltInterpOff);
        guest_call(ctx, PSO3_Nj_PopMatrix);
    }
    lmw(ctx, 30, s);
    port_frame_leave(ctx, 0x50);
}

/* ---- the fade state machine step, the card-figure overlay draw setup ---- */

/* TFadeStateMachine fields (named in readability round 3). */
enum {
    FSM_FIGURE_VSLOT_COLOR = 0xD4,   /* vtable byte offset of the figure's colour getter (top byte = alpha) */
};

/* PSO3_TFadeStateMachine_Update(fsm) (original: 0x8026887C): with an entity (+0x34): the state +0x28
 * follows the entity's count (TCFigureCreatureBase_GetSlotCardSubD8) against the threshold +0x1C
 * (0 / 2 -> 1 once reached; others -> 0 once below); state 0 raises the level +0x24 by r2-0x3DA8 up
 * to GAME_FADE_LEVEL_MAX (then 2), state 1 lowers it down to GAME_FADE_LEVEL_MIN (then 3), state 2
 * sets it from the entity's virtual +0xD4 alpha (top byte: (a - r2-0x3DA4) / r2-0x3DA4 below
 * r2-0x3DA4 x (r2-0x3DA0 + max), else the max) inside a Ninja state save; then the phase +0x38
 * advances by r2-0x3DA0 and wraps to r2-0x3D9C at the cycle length (+0x30 -> +4) */
void port_TFadeStateMachine_Update(CPUState* ctx) {
    const u32 m = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x40);
    mem_write32(ctx, f + STK_FSMU_R31, ctx->gpr[31]);
    const u32 s31 = ctx->gpr[31];
    ctx->gpr[31] = m;
    if (rd(ctx, m + FSM_FIGURE) != 0) {
        /* state change: follow the figure's card count against the threshold */
        const s32 n = (s32)guest_call(ctx, PSO3_TCFigureCreatureBase_GetSlotCardSubD8, rd(ctx, m + FSM_FIGURE));
        const s32 st0 = (s32)rd(ctx, m + FSM_STATE);
        if (st0 == FSM_RISING || st0 == FSM_FOLLOW) { if ((s32)rd(ctx, m + FSM_THRESHOLD) >= n) mem_write32(ctx, m + FSM_STATE, FSM_FALLING); }
        else if ((s32)rd(ctx, m + FSM_THRESHOLD) < n) mem_write32(ctx, m + FSM_STATE, FSM_RISING);
        const s32 st = (s32)rd(ctx, m + FSM_STATE);
        if (st == FSM_RISING) {
            R_LFS(1, m + FSM_LEVEL); R_LFS(0, FSM_LEVEL_STEP); R_FADDS(0, 1, 0); R_STFS(0, m + FSM_LEVEL);
            R_LFS(0, m + FSM_LEVEL); R_LFS(1, GAME_FADE_LEVEL_MAX);
            if (!(ctx->fpr[0] <= ctx->fpr[1])) { R_STFS(1, m + FSM_LEVEL); mem_write32(ctx, m + FSM_STATE, FSM_FOLLOW); }
        } else if (st == FSM_FALLING) {
            R_LFS(1, m + FSM_LEVEL); R_LFS(0, FSM_LEVEL_STEP); R_FSUBS(0, 1, 0); R_STFS(0, m + FSM_LEVEL);
            R_LFS(0, m + FSM_LEVEL); R_LFS(1, GAME_FADE_LEVEL_MIN);
            if (!(ctx->fpr[0] >= ctx->fpr[1])) { R_STFS(1, m + FSM_LEVEL); mem_write32(ctx, m + FSM_STATE, FSM_HIDDEN); }
        } else if (st == FSM_FOLLOW) {
            guest_call(ctx, PSO3_NjStateSave_Ctor, f + STK_FSMU_SAVE);
            const u32 o = rd(ctx, m + FSM_FIGURE);
            ctx->gpr[12] = rd(ctx, rd(ctx, o + OBJ_VTABLE) + FSM_FIGURE_VSLOT_COLOR);
            const u32 b = (guest_call(ctx, ctx->gpr[12], o) >> 24) & 0xFF;
            mem_write32(ctx, f + STK_FSMU_CVT_LO, b ^ 0x80000000u); mem_write32(ctx, f + STK_FSMU_CVT_HI, CVT_DOUBLE_HI);
            R_LFS(0, F32_1_0_3DA0); R_LFS(4, GAME_FADE_LEVEL_MAX); R_FADDS(0, 0, 4); R_LFS(1, F32_255_0_3DA4);
            ctx->fpr[3] = lfd_at(ctx, GAME_MAGIC_S32_D);
            ctx->fpr[2] = lfd_at(ctx, f + STK_FSMU_CVT_HI);
            R_FMULS(0, 1, 0); R_FSUBS(2, 2, 3);
            if (!(ctx->fpr[2] >= ctx->fpr[0])) {
                mem_write32(ctx, f + STK_FSMU_CVT_LO, b ^ 0x80000000u); mem_write32(ctx, f + STK_FSMU_CVT_HI, CVT_DOUBLE_HI);
                ctx->fpr[0] = lfd_at(ctx, f + STK_FSMU_CVT_HI);
                R_FSUBS(0, 0, 3); R_FSUBS(0, 0, 1); R_FDIVS(0, 0, 1); R_STFS(0, m + FSM_LEVEL);
            } else R_STFS(4, m + FSM_LEVEL);
            guest_call(ctx, PSO3_NjStateSave_Dtor, f + STK_FSMU_SAVE, (u32)-1);
        }
        /* advance the phase by 1; wrap to 0 once it reaches the motion length */
        R_LFS(0, F32_1_0_3DA0); ctx->fpr[2] = lfd_at(ctx, GAME_MAGIC_U32_C);
        R_LFS(1, m + FSM_PHASE); R_FADDS(1, 1, 0);
        mem_write32(ctx, f + STK_FSMU_CVT_HI, CVT_DOUBLE_HI);
        R_LFS(0, F32_0_0_3D9C); R_STFS(1, m + FSM_PHASE);
        R_LFS(3, m + FSM_PHASE);
        mem_write32(ctx, f + STK_FSMU_CVT_LO, rd(ctx, rd(ctx, m + FSM_MOTION_LEN) + 4));
        ctx->fpr[1] = lfd_at(ctx, f + STK_FSMU_CVT_HI); R_FSUBS(1, 1, 2);
        if (ctx->fpr[3] >= ctx->fpr[1]) R_STFS(0, m + FSM_PHASE);
    }
    ctx->gpr[31] = s31;
    port_frame_leave(ctx, 0x40);
}

/* PSO3_TItemDualTrail_DrawWithTrails(item) (original: 0x8007A8BC): flag 0x400 - the two slot models
 * (0x30, 0x23) each with its trail (0, 1); else, unless flag 1, the equipped model and both trails */
void port_TItemDualTrail_DrawWithTrails(CPUState* ctx) {
    const u32 it = ctx->gpr[3];
    const u32 s31 = frame31(ctx, it);
    if (guest_call(ctx, PSO3_TItemEffCane_TestFlags1C0, it, ITEM_FLAG_DUAL) != 0) {
        guest_call(ctx, PSO3_TItemEquip_CallWithSlot, it, DUALTRAIL_SLOT_A);
        guest_call(ctx, PSO3_TItemWeapon_UpdateTrailEffect, it, 0);
        guest_call(ctx, PSO3_TItemEquip_CallWithSlot, it, DUALTRAIL_SLOT_B);
        guest_call(ctx, PSO3_TItemWeapon_UpdateTrailEffect, it, 1);
    } else if (guest_call(ctx, PSO3_TItemEffCane_TestFlags1C0, it, ITEM_FLAG_HIDDEN) == 0) {
        guest_call(ctx, PSO3_TItemEquip_DrawModel, it);
        guest_call(ctx, PSO3_TItemWeapon_UpdateTrailEffect, it, 0);
        guest_call(ctx, PSO3_TItemWeapon_UpdateTrailEffect, it, 1);
    }
    leave31(ctx, s31);
}

/* PSO3_TItemDualTrail_RenderModelPass3(item) (original: 0x8007A95C): when visible, its virtual +0xDC
 * then the model with trails */
void port_TItemDualTrail_RenderModelPass3(CPUState* ctx) {
    const u32 it = ctx->gpr[3];
    const u32 s31 = frame31(ctx, it);
    if (dualtrail_visible(ctx, it)) {
        ctx->gpr[12] = rd(ctx, rd(ctx, it + OBJ_VTABLE) + DUALTRAIL_VIRT_PREPARE); guest_call(ctx, ctx->gpr[12], it);
        guest_call(ctx, PSO3_TItemDualTrail_DrawWithTrails, it);
    }
    leave31(ctx, s31);
}

/* PSO3_TItemDualTrail_RenderModel(item) (original: 0x8007AA9C): when visible: flag 0x800, or a holder
 * (+0xF8) whose virtual +0xC8 accepts the slot (+0xFC, s16), registers the item's +0xD8 record
 * (TableB0_EnsureInitAndSet); otherwise virtual +0xDC, the model with trails and the four effect
 * trails (+0x194..) */
void port_TItemDualTrail_RenderModel(CPUState* ctx) {
    const u32 it = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x20);
    u32 s[3];
    stmw(ctx, f + 0x14, 29, s);
    ctx->gpr[29] = it;
    if (dualtrail_visible(ctx, it)) {
        int held = guest_call(ctx, PSO3_TItemEffCane_TestFlags1C0, it, ITEM_FLAG_HELD) != 0;
        if (!held) {
            const u32 h = rd(ctx, it + DUALTRAIL_HOLDER);
            if (h) {
                ctx->gpr[12] = rd(ctx, rd(ctx, h + OBJ_VTABLE) + DUALTRAIL_HOLDER_VIRT);
                held = guest_call(ctx, ctx->gpr[12], h, (u32)(s32)(s16)rd(ctx, it + DUALTRAIL_HOLDER_SLOT)) != 0;
            }
        }
        /* held / carried: only register the item record; otherwise draw the model and the four effect trails */
        if (held) guest_call(ctx, PSO3_TableB0_EnsureInitAndSet, guest_call(ctx, PSO3_TItem_Get_D8, it));
        else {
            ctx->gpr[12] = rd(ctx, rd(ctx, it + OBJ_VTABLE) + DUALTRAIL_VIRT_PREPARE); guest_call(ctx, ctx->gpr[12], it);
            guest_call(ctx, PSO3_TItemDualTrail_DrawWithTrails, it);
            for (u32 i = 0; i < DUALTRAIL_EFFECT_COUNT; i++) {
                ctx->gpr[30] = i; ctx->gpr[31] = i * 4;
                const u32 t = rd(ctx, it + DUALTRAIL_EFFECTS + i * 4);
                if (t) guest_call(ctx, PSO3_TItemEffectWeapon_DrawTrail, t);
            }
        }
    }
    lmw(ctx, 29, s);
    port_frame_leave(ctx, 0x20);
}

/* PSO3_TEnvMapModelRenderer_Render(r) (original: 0x802D0A64): below age 100 (+0x34) and with the env-map
 * model bin (GAME_ENVMAP_BIN): inside a Ninja state save, entry 4's object env-mapped with its texture
 * list (entry 4 aux), the colour of kind +0x1E as constant material, at +0x24 turned by +0x38 (yaw),
 * scaled by GAME_ENVMAP_SCALE (once r2-0x34CC), render mode +0x10 / -0x20 */
void port_TEnvMapModelRenderer_Render(CPUState* ctx) {
    const u32 r = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x50);
    u32 s[3];
    stmw(ctx, f + STK_ENVMAP_REGS, 29, s);
    ctx->gpr[29] = r;
    if ((s32)rd(ctx, r + ENVMAP_AGE) < ENVMAP_MAX_AGE && rd(ctx, GAME_ENVMAP_BIN) != 0) {
        /* object and texture list of entry 4; the colour of this effect's kind becomes the constant material */
        guest_call(ctx, PSO3_NjStateSave_Ctor, f + STK_ENVMAP_SAVE);
        const u32 obj = guest_call(ctx, PSO3_BinModel_GetEntry, rd(ctx, GAME_ENVMAP_BIN), ENVMAP_BIN_ENTRY);
        ctx->gpr[31] = obj;
        const u32 tl = guest_call(ctx, PSO3_BinModel_GetEntryAux0C, rd(ctx, GAME_ENVMAP_BIN), ENVMAP_BIN_ENTRY);
        ctx->gpr[30] = tl;
        guest_call(ctx, PSO3_ParticleCtrl_CopyRgba_Thunk2, (u32)(s32)(s16)mem_read16(ctx, r + ENVMAP_KIND), f + STK_ENVMAP_MATERIAL);
        guest_call(ctx, PSO3_Nj_SetTexList, tl);
        guest_call(ctx, PSO3_Nj_PushMatrix);
        guest_call(ctx, PSO3_Nj_Translate, r + ENVMAP_POS);
        guest_call(ctx, PSO3_Nj_RotateY, 0, rd(ctx, r + ENVMAP_YAW));
        {
            const u32 rm = rd(ctx, NJ_RENDER_MODE) | 0x10;
            mem_write32(ctx, NJ_RENDER_MODE, rm);
            mem_write32(ctx, NJ_RENDER_MODE, rm & ~0x20u);
        }
        /* env-map render mode: bit 0x10 on, bit 0x20 off; constant scale (0.26 stored on first use) */
        guest_call(ctx, PSO3_Nj_SetConstantMaterial, f + STK_ENVMAP_MATERIAL);
        if ((int8_t)mem_read8(ctx, GAME_ENVMAP_SCALE + ENVMAP_SCALE_GUARD) == 0) {
            R_LFS(0, ENVMAP_SCALE_INIT);
            mem_write8(ctx, GAME_ENVMAP_SCALE + ENVMAP_SCALE_GUARD, 1);
            R_STFS(0, GAME_ENVMAP_SCALE);
        }
        R_LFS(1, GAME_ENVMAP_SCALE); R_FMR(2, 1); R_FMR(3, 1);
        guest_call(ctx, PSO3_Nj_Scale, 0);
        guest_call(ctx, PSO3_Nj_DrawObjectEnvMap, obj);
        guest_call(ctx, PSO3_Nj_PopMatrix);
        guest_call(ctx, PSO3_NjStateSave_Dtor, f + STK_ENVMAP_SAVE, (u32)-1);
    }
    lmw(ctx, 29, s);
    port_frame_leave(ctx, 0x50);
}

/* PSO3_TAdDrawLineTask_ClearFlag10(task) (original: 0x80018220): +4 (u16) bit 0x10 cleared */
void port_TAdDrawLineTask_ClearFlag10(CPUState* ctx) {
    const u32 t = ctx->gpr[3];
    ctx->gpr[0] = mem_read16(ctx, t + 4) & 0xFFEFu;
    mem_write16(ctx, t + 4, (u16)ctx->gpr[0]);
}

/* PSO3_TAdDrawLineCtrl_GetInstance() (original: 0x80017DA8): GAME_DRAW_LINE_CTRL */
void port_TAdDrawLineCtrl_GetInstance(CPUState* ctx) { ctx->gpr[3] = rd(ctx, GAME_DRAW_LINE_CTRL); }

/* PSO3_TScreenCaptureEffect_GetFlag10() (original: 0x800314C8): bit 0x10 of GAME_SCREEN_CAPTURE_FLAGS */
void port_TScreenCaptureEffect_GetFlag10(CPUState* ctx) {
    ctx->gpr[0] = mem_read8(ctx, GAME_SCREEN_CAPTURE_FLAGS);
    ctx->gpr[3] = (ctx->gpr[0] >> 4) & 1;
}
