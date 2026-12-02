/* sprite.c - render: 33 port(s), split out of hand_drwa.c, hand_drwb.c, hand_drwc.c, render_draw.c; the original headers are in
 * caelum/port/_split_done/. See port.h for the rules of a port. */

#include "port.h"

#include "layout.h"

/* `lis rX, hi` followed by `addi rY, rX, lo` (both as the disassembly prints them: signed) */
#define LISADDI(hi, lo) ((((u32)(hi) & 0xFFFFu) << 16) + (u32)(s32)(lo))

#include <stdlib.h>

#include <stdio.h>
/* SpriteRect fields (named in readability round 3). */
enum {
    SPRITERECT_V1 = 0xC,   /* f32 v1: bottom texture coordinate of the sprite rect */
};


/* register-level float ops, lanes as the recompiler sets them (single ops: both; fmr / fneg: ps0) */
#define R_LFS(d, a)        set_both(ctx, d, (f64)g_f32(ctx, a))

#define R_STFS(s, a)       st_f32(ctx, a, (f32)ctx->fpr[s])

#define R_FMR(d, s)        (ctx->fpr[d] = ctx->fpr[s])

#define R_FNEG(d, s)       (ctx->fpr[d] = fneg_x(ctx->fpr[s]))

#define R_FMULS(d, a, b)   set_both(ctx, d, (f64)fm(ctx->fpr[a], ctx->fpr[b]))

#define R_FADDS(d, a, b)   set_both(ctx, d, (f64)fa(ctx->fpr[a], ctx->fpr[b]))

#define R_FSUBS(d, a, b)   set_both(ctx, d, (f64)fs(ctx->fpr[a], ctx->fpr[b]))

#define R_FDIVS(d, a, b)   set_both(ctx, d, (f64)fd(ctx->fpr[a], ctx->fpr[b]))

#define R_FMADDS(d, a, c, b) set_both(ctx, d, fmadds_x(ctx, ctx->fpr[a], ctx->fpr[c], ctx->fpr[b]))

   /* (this, parent) */
static const u32 K_TObject_Dtor        = PSO3_TObject_Dtor;

static const u32 K_Gx_ApplyAlphaZState = PSO3_Gx_ApplyAlphaZState_8009F09C;

static const u32 K_Nj_SetBlendSrcAlpha = PSO3_Nj_SetBlendSrcAlpha_8009F584;

static const u32 K_Nj_PushMatrix       = PSO3_Nj_PushMatrix_803881B4;

static const u32 K_Nj_PopMatrix        = PSO3_Nj_PopMatrix_80388200;

static const u32 K_Nj_RotateX          = PSO3_Nj_RotateX_80387D2C;

static const u32 K_Nj_RotateY          = PSO3_Nj_RotateY_80387898;

static const u32 K_Nj_Begin2D          = PSO3_Nj_Begin2D_8038D610;

static const u32 K_Nj_End2D            = PSO3_Nj_End2D_8038D650;

static const u32 K_Nj_DrawSpriteQuad   = PSO3_Nj_DrawSpriteQuad_8038D670;

static const u32 K_Nj_SetSpriteTexAndColor = PSO3_Nj_SetSpriteTexAndColor_8038D904;

static const u32 K_Nj_SetTexList       = PSO3_Nj_SetTexList_80388E20;

static const u32 K_Nj_Translate        = PSO3_Nj_Translate_80388288;

static const u32 K_SplitScreen_IsActive = PSO3_SplitScreen_IsActive_800C64F0;

static const u32 K_Gfx_ResetZState     = PSO3_Gfx_ResetZState_8009EFB0;

static const u32 K_Nj_SetConstantMaterial = PSO3_Nj_SetConstantMaterial_8038D528;

static const u32 K_Fog_Disable         = PSO3_Fog_Disable_800FB938;

static const u32 K_Fog_Enable          = PSO3_Fog_Enable_800FB95C;

static const u32 K_Shadow_SetupProjection = PSO3_Shadow_SetupProjection_800317B8;

static const u32 K_Nj_SetTextureNum    = PSO3_Nj_SetTextureNum_80388E3C;

static const u32 K_Gx_SetupTevAndTex2  = PSO3_Gx_SetupTevAndTex2;

static const u32 K_GXSetNumTevStages   = SDK_GXSetNumTevStages;

static const u32 K_GXSetNumTexGens     = SDK_GXSetNumTexGens;

static const u32 K_GXSetTevOp          = SDK_GXSetTevOp;

static const u32 K_Heap_FreeTo         = PSO3_Heap_FreeTo;

/* ---- skipped functions ----
 * 0x8002ABD0 PSO3_MemCardError_ShowBlocking (152 ins): a blocking per-frame loop (Pad_Update, ObjList_Draw,
 *            Disc_PollError, Frame_End until a frame count / disc error) - not portable as a one-shot.
 * Items worth a second look when proving: 0x80018288 (TAdDrawLineTask_Ctor: bias doubles assumed to be
 * 2^52+2^31 only through ints in -255..255), 0x80018618 / 0x80018A6C (end-text: per-glyph tables), 0x8003C8B4
 * (lightning bolt: reads f24/f25 left over from the caller when the point count is 0), 0x800334F8, 0x80032C04.
 * The brief's frame replay (generated/ports_frames.inc) is needed for every port that calls port_frame_enter here. */

static const u32 K_Heap_Free = PSO3_Heap_Free;

static const u32 K_Nj_CalcPoint = PSO3_Nj_CalcPoint_80386F90;

static const u32 K_Nj_CalcPointCur = PSO3_Nj_CalcPointCur_80387F0C;

static const u32 K_Nj_SetAlphaBlendDefault = PSO3_Nj_SetAlphaBlendDefault_8009F5B8;

static const u32 K_Nj_SetBlendAdd = PSO3_Nj_SetBlendAdd_8009F51C;

static const u32 K_Nj_SetBlendAddInv = PSO3_Nj_SetBlendAddInv_8009F550;

static const u32 K_Nj_SetColorARGB = PSO3_Nj_SetColorARGB_8038D954;

static const u32 K_OperatorDelete = PSO3_OperatorDelete_800A546C;

static const u32 K_QuadSprite_ResetLists = PSO3_QuadSprite_ResetLists_800FD9A4;

static const u32 K_TQuadSpriteBase_Ctor = PSO3_TQuadSpriteBase_Ctor_800FDA74;

static const u32 K_TQuadSpriteBase_Dtor = PSO3_TQuadSpriteBase_Dtor;

static const u32 K_Vec3_Copy = PSO3_Vec3_Copy_8000EF4C;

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

/* ---- names shared by the sprite ports below ---- */

/* a 2D sprite quad as the Nj_DrawSpriteQuad family takes it: 8 floats, the screen corners then the UV corners */
enum { QUAD_X0 = 0, QUAD_Y0 = 4, QUAD_X1 = 8, QUAD_Y1 = 0xC, QUAD_U0 = 0x10, QUAD_V0 = 0x14, QUAD_U1 = 0x18, QUAD_V1 = 0x1C };

/* a vec3 (x, y, z floats) */
enum { VEC_X = 0, VEC_Y = 4, VEC_Z = 8 };

/* a 2D textured vertex (0x18 bytes): position, UV, colour (ARGB) */
enum { VERT_X = 0, VERT_Y = 4, VERT_Z = 8, VERT_U = 0xC, VERT_V = 0x10, VERT_COLOR = 0x14, VERT_SIZE = 0x18 };

/* stack slots: the first quad / vec3 of the frame (right above the callee's argument area), and the
 * caller's stack arguments (arguments 9, 10 and 11 of a call, at the caller's r1 + 8 / + 0xC / + 0x10) */
enum { STK_QUAD = 8, STK_ARG9 = 8, STK_ARG10 = 0xC, STK_ARG11 = 0x10 };

/* int-to-double trick: high word 0x43300000 over the integer in the low word is 2^52 + n; subtracting
 * the f64 2^52 (at 0x803E7D28 or 0x803E6878) leaves n as a double */
#define F64_INT_BIAS G_F64_INT_BIAS
#define F64_INT_BIAS_SPRITE2D G_F64_INT_BIAS_SPRITE2D
#define F64_INT_BIAS_HI 0x43300000u

/* pool floats (offsets from CONST_POOL): 0.0, 10 / -10 (billboard half-size scale), 1.133 (billboard shadow projection) */
enum { POOL_F32_0_B = -0x7a94, POOL_F32_10 = -0x7a88, POOL_F32_NEG10 = -0x7a84, POOL_BB_PROJECTION = -0x7a80 };

/* TBillboardSprite: vtable, the texture number (u16, index into the table below), the world position
 * (f32[3]) plus its offset (f32[3]), the half sizes, the ARGB colour, the frame (s8: which UV rect) and the
 * heap flag (non-zero: the object lives in the alternative particle heap) */
enum { BB_VTABLE = 0x18, BB_TEXNUM = 0x1c, BB_CLEARED = 0x20, BB_POS = 0x70, BB_OFFSET = 0x7c, BB_HALF_W = 0x88, BB_HALF_H = 0x8c,
       BB_COLOR = 0x90, BB_FRAME = 0x94, BB_ALT_HEAP = 0xac };
#define VT_TBILLBOARDSPRITE G_PELEM_VTABLE_BASE

/* the texture table of the effect sprites: 0x28-byte entries (+0x10: the pointer to the UV rects, 16 bytes
 * each {u0, v0, u1, v1}); +0x16c = the billboard texture list */
#define BB_TABLE G_BB_TABLE
enum { BB_ENT_SIZE = 0x28, BB_ENT_RECTS = 0x10, BB_TABLE_TEXLIST = 0x16c };

/* the camera object: the Y and X angles billboards face */
enum { CAMERA_ANGLE_X = 0x190, CAMERA_ANGLE_Y = 0x194 };

/* billboard stack: the centre (vec3) and the four vertices */
enum { STK_BB_CENTER = 8, STK_BB_VERT0 = 0x14, STK_BB_VERT1 = STK_BB_VERT0 + VERT_SIZE, STK_BB_VERT2 = STK_BB_VERT1 + VERT_SIZE,
       STK_BB_VERT3 = STK_BB_VERT2 + VERT_SIZE };

/* the billboard's effect slot dispatched for the indirect variant */
enum { BB_EFFECT_SLOT_INDIRECT = 0x1f };

/* TQuadSpriteBase: vtable, the list-head array (0x2C bytes per list), the tail-pointer array (one per list),
 * the queued flag and the config; a queued instance: next pointer and its list number (s8) */
enum { QSB_VTABLE = 0x18, QSB_LISTS = 0x1C, QSB_TAILS = 0x20, QSB_QUEUED = 0x24, QSB_CONFIG = 0x28, QS_LIST_SIZE = 0x2C };
enum { QSI_NEXT = 0, QSI_LIST = 0x28 };
#define VT_TQUADSPRITEBASE G_VT_TQUADSPRITEBASE

/* the config record of a quad-sprite batch (see quad_sprite_render) */
enum { QSC_BLEND = 0, QSC_TEXLIST = 4, QSC_SPRITE_TEX = 8, QSC_LIST_COUNT = 0xC, QSC_UVS = 0x10, QSC_HALF_W = 0x14, QSC_HALF_H = 0x18,
       QSC_COLOR = 0x1C };

/* a queued instance of the scaled / coloured classes: next, position (+4), offset (+0x10), scale x / y,
 * ARGB colour, kind byte (1 = already in view space), rotation angle (s16) */
enum { QSN_NEXT = 0, QSN_POS = 4, QSN_OFFSET = 0x10, QSN_SCALE_X = 0x1C, QSN_SCALE_Y = 0x20, QSN_COLOR = 0x24, QSN_KIND = 0x29, QSN_ANGLE = 0x2A };

/* frame of the scaled quad sprite renders: the view-space point, the quad (UVs follow its corners), and the
 * rotated variant's projected quad (corner x, y, z, then two edge vectors) and its UV rect {u, v, du, 0, 0, dv} */
/* NJ_VIEW_SCREEN terms (as in ninja.c) */
enum { VSCR_CENTRE_X = 0x8, VSCR_CENTRE_Y = 0xC, VSCR_DISTANCE = 0x18, VSCR_WIDTH = 0x1C };
enum { STK_QS_POS = 8, STK_QS_CLIP = 0x30, STK_QS_VIEW = 0x14, STK_QS_QUAD = 0x20, STK_QSR_QUAD = 0x20, STK_QSR_UV = 0x40 };
enum { PQ_CORNER_X = 0, PQ_CORNER_Y = 4, PQ_CORNER_Z = 8, PQ_EDGE1_X = 0xC, PQ_EDGE1_Y = 0x10, PQ_EDGE2_X = 0x14, PQ_EDGE2_Y = 0x18 };
enum { UVR_U = 0, UVR_V = 4, UVR_DU = 8, UVR_ZERO_A = 0xC, UVR_ZERO_B = 0x10, UVR_DV = 0x14 };

/* pool floats (offsets below the pool base) of the scaled quad sprite renders */
enum { SCLCOL_F32_480 = 0x67B8, SCLCOL_NEAR_LIMIT = 0x67B4, SCLCOL_F32_1 = 0x67B0,
       SCLCOLROT_F32_480 = 0x67A8, SCLCOLROT_F32_0 = 0x67A4, SCLCOLROT_NEAR_LIMIT = 0x67A0, SCLCOLROT_F32_1 = 0x679C };

/* Ui_DrawSprite2D: the table of 8 sprites (0x14 bytes: x, y, w, h as unsigned ints, texture index) and the
 * four cached origin floats in the small-data area (each with its init flag byte 4 bytes above it) */
#define SPR2D_TABLE G_SPR2D_TABLE
enum { SPR2D_X = 0, SPR2D_Y = 4, SPR2D_W = 8, SPR2D_H = 0xC, SPR2D_TEX = 0x10, SPR2D_ENT_SIZE = 0x14, SPR2D_COUNT = 8 };
enum { SD_ORIGIN_X0 = -0x5e58, SD_ORIGIN_Y0 = -0x5e50, SD_ORIGIN_X1 = -0x5e48, SD_ORIGIN_Y1 = -0x5e40 };
enum { POOL_SPR2D_0 = -0x7eb0, POOL_SPR2D_1 = -0x7eac, POOL_SPR2D_NEG1 = -0x7ea8 };

/* Disc_DrawErrorSprite: pool offsets (below the base) of the quad: x0 128, y0 48, x1 512, y1 432, UV 0..1, scale 0.5 */
enum { DISCERR_X0 = 0x7660, DISCERR_Y0 = 0x765c, DISCERR_X1 = 0x7658, DISCERR_Y1 = 0x7654, DISCERR_UV0 = 0x7650, DISCERR_UV1 = 0x764c,
       DISCERR_SCALE = 0x7648 };
#define DISC_ERROR_TEXLIST LISADDI(-0x7fbc, -0x446c)

/* Sprite_DrawUVFlip: the sprite object (position vec3, texture list, rect record) and the rect record
 * (s16 x, y, w, h; the texture number at +0x10); pool floats 0.01 / 0.99 (UV edges), 0.5 (rect scale) */
enum { STK_UVFLIP_VERT = 8 };
enum { SPR_POS = 0, SPR_TEXLIST = 0x18, SPR_RECT = 0x1C };
enum { SPRREC_X = 0, SPRREC_Y = 2, SPRREC_W = 4, SPRREC_H = 6, SPRREC_TEXNUM = 0x10 };
enum { SPRFLIP_POOL_UV0 = 0x6820, SPRFLIP_POOL_UV1 = 0x681C, SPRFLIP_POOL_SCALE = 0x6818 };
enum { SPRFLIP_FLIP_U = 4, SPRFLIP_FLIP_V = 8 };
#define SPRFLIP_COLOR_BLACK 0xFF000000u

/* WinIcon_DrawSprite: icon 0x35 = none; pool floats 18.0 (offset) and 1/256 (texel scale) */
enum { WINICON_NONE = 0x35, WINICON_POOL_OFFSET = 0x5E70, WINICON_POOL_TEXEL = 0x5E6C };

/* sprite ids: low 27 bits the sprite, high bits the draw flags (the card sprite and BattleRes_GetSpriteUV) */
#define CARDID_MASK 0x07FFFFFFu
#define CARDID_HIGH_MASK 0xF8000000u
#define CARDID_ALT_BLEND 0x08000000u
#define CARDID_CENTER 0x10000000u
#define CARDID_SWAP_UV 0x20000000u
#define CARDID_FLIP_V 0x40000000u
#define CARDID_FLIP_U 0x80000000u

/* overlay table entries (GAME_CARD_OVERLAYS, 12 bytes per card id 1-9) */
enum { CARDOVL_CARD = 0, CARDOVL_FRAME = 4, CARDOVL_COUNT = 8, CARDOVL_SIZE = 0xC };

/* the card draw state (TCardModTex_DrawCardSprite, argument `state`): texture set up, blend, alternative
 * blend, the texture, the texture list context's word */
enum { CDS_ACTIVE = 0, CDS_BLEND = 4, CDS_ALT_BLEND = 8, CDS_TEX = 0xC, CDS_TEXLIST_WORD = 0x10 };

/* TCardModTex_DrawCardSprite frame: the colour band (out of GetSpriteUV), the sprite record
 * (texture index, h, w, v1, u1, v0, u0 as GetSpriteUV's out parameters), the corner position and the 4 vertices */
enum { STK_CARD_BAND = 0x18, STK_CARD_TEXIDX = 0x1C, STK_CARD_H = 0x20, STK_CARD_W = 0x24, STK_CARD_V1 = 0x28, STK_CARD_U1 = 0x2C,
       STK_CARD_V0 = 0x30, STK_CARD_U0 = 0x34, STK_CARD_POS = 0x38, STK_CARD_VERT = 0x44 };
enum { CARD_POOL_ZERO = 0x4210, CARD_POOL_HALF = 0x420C, CARD_POOL_UV_INSET = 0x41D8, CARD_POOL_SCREEN_MIN = 0x41D4,
       CARD_POOL_SCREEN_MAX_X = 0x41D0, CARD_POOL_SCREEN_MAX_Y = 0x41CC };

/* BattleRes_GetSpriteUV frame: the element pointer / texture (out of AeLayer_GetElement10), the element
 * record {id, x, y, w, h, texture w, texture h} (u16 each), and the sprite record (see the doc comment) */
enum { STK_SPR_ELEM_TEX = 8, STK_SPR_ELEM = 0xC, STK_SPR_REC = 0x1C };
enum { SREC_ID = 0, SREC_U0 = 4, SREC_V0 = 8, SREC_U1 = 0xC, SREC_V1 = 0x10, SREC_TEXSIZE = 0x14, SREC_W = 0x18, SREC_H = 0x1C };
enum { ELEM_ID = 0, ELEM_X = 2, ELEM_Y = 4, ELEM_W = 6, ELEM_H = 8, ELEM_TEX_W = 0xA, ELEM_TEX_H = 0xC };
enum { SPRKIND_NONE_A = 0, SPRKIND_CARD_FIRST = 1, SPRKIND_CARD_LAST = 9, SPRKIND_NONE_B = 0xB, SPRKIND_LAYER_FIRST = 0xC,
       SPRKIND_LAYER_LAST = 0x10, SPRKIND_NONE_C = 0x11, SPRKIND_PLAIN_FIRST = 4 };
enum { CARD_ID_END = 0x137B, CARD_TIME_DEFAULT = 6000 };
enum { CARD_POOL_TEXSIZE = 0x41DC, CARD_POOL_ONE = 0x4208 };

/* the card sprite view (GAME_SPRITE_VIEW): queue entries, pointer table, count, the position / scale mapping */
enum { SV_ENTRIES = 0x120, SV_PTRS = 0x124, SV_COUNT = 0x128, SV_MAP_X = 0x134, SV_MAP_Y = 0x138, SV_SCALE_X = 0x13C, SV_SCALE_Y = 0x140,
       SV_MAX = 0x80 };
enum { QE_POS = 8, QE_COLOR = 0x14, QE_ID = 0x18, QE_QUEUED = 0x1C, QE_KIND = 0x20, QE_SCALE_X = 0x24, QE_SCALE_Y = 0x28, QE_SIZE = 0x2C };
enum { STK_QUEUE_POS = 0x18 };
enum { QUEUE_POOL_CENTER_X = 0x41C8, QUEUE_POOL_CENTER_Y = 0x41C4 };

/* ClipToWindowRect: the window rectangle edges (f32 left, top, right, bottom) */
enum { CLIPWIN_X0 = 0x3C, CLIPWIN_Y0 = 0x40, CLIPWIN_X1 = 0x44, CLIPWIN_Y1 = 0x48 };
enum { CLIP_POOL_LIMIT = 0x60B8 };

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

/* Builds the billboard's 4 sprite vertices (x,y,z, u,v, colour: 0x18 bytes each, from sp + STK_BB_VERT0) and
 * the centre position (sp + STK_BB_CENTER) of PSO3_TBillboardSprite_DrawBillboard / ...Indirect, and returns
 * nothing: the position is this + BB_POS + this + BB_OFFSET, the half sizes this + BB_HALF_W / BB_HALF_H scaled by the
 * pool floats -0x7a88 / -0x7a84, the UVs the four corners of the rect (16 bytes per frame, frame =
 * s8 at BB_FRAME) in the table entry u16 BB_TEXNUM of 0x80452490 (BB_ENT_SIZE bytes each), the colour BB_COLOR. */
static void drwa_billboard_verts(CPUState* ctx, u32 self, u32 sp) {
    /* the UV rect of the current frame, from the table entry of the billboard's texture number */
    const s32 frame = g_s8(ctx, self + BB_FRAME);
    const u32 ent = BB_TABLE + g_u16(ctx, self + BB_TEXNUM) * BB_ENT_SIZE;
    const u32 rect = g_u32(ctx, ent + BB_ENT_RECTS) + (u32)(frame << 4);
    /* the centre = position + offset */
    stfs(ctx, sp + STK_BB_CENTER + VEC_X, fadds(lfs(ctx, self + BB_POS + VEC_X), lfs(ctx, self + BB_OFFSET + VEC_X)));
    const f64 f3 = lfs(ctx, CONST_POOL(POOL_F32_10)), f5 = lfs(ctx, CONST_POOL(POOL_F32_0_B)), f0 = lfs(ctx, CONST_POOL(POOL_F32_NEG10));
    stfs(ctx, sp + STK_BB_CENTER + VEC_Y, fadds(lfs(ctx, self + BB_POS + VEC_Y), lfs(ctx, self + BB_OFFSET + VEC_Y)));
    stfs(ctx, sp + STK_BB_CENTER + VEC_Z, fadds(lfs(ctx, self + BB_POS + VEC_Z), lfs(ctx, self + BB_OFFSET + VEC_Z)));
    /* the half sizes scaled by +-10 (the corners' x / y), z = 0 */
    const f64 w = lfs(ctx, self + BB_HALF_W);
    const f64 f7 = fmuls(f3, w), f1 = fmuls(f0, w);
    stfs(ctx, sp + STK_BB_VERT0 + VERT_X, f7);
    const f64 h = lfs(ctx, self + BB_HALF_H);
    const f64 f6 = fmuls(f3, h);
    stfs(ctx, sp + STK_BB_VERT0 + VERT_Z, f5);
    const f64 f3b = fmuls(f0, h);
    stfs(ctx, sp + STK_BB_VERT0 + VERT_Y, f6);
    /* vertex 0: (+w, +h), UV (u0, v0) */
    const f64 f4 = lfs(ctx, rect + 0);
    stfs(ctx, sp + STK_BB_VERT0 + VERT_U, f4);
    f64 g0 = lfs(ctx, rect + 4);
    stfs(ctx, sp + STK_BB_VERT0 + VERT_V, g0);
    const u32 col = g_u32(ctx, self + BB_COLOR);
    g_w32(ctx, sp + STK_BB_VERT0 + VERT_COLOR, col);
    /* vertex 1: (+w, -h), UV (u1, v0) */
    stfs(ctx, sp + STK_BB_VERT1 + VERT_X, f7);
    stfs(ctx, sp + STK_BB_VERT1 + VERT_Y, f3b);
    stfs(ctx, sp + STK_BB_VERT1 + VERT_Z, f5);
    const f64 f2 = lfs(ctx, rect + 8);
    stfs(ctx, sp + STK_BB_VERT1 + VERT_U, f2);
    stfs(ctx, sp + STK_BB_VERT1 + VERT_V, g0);
    g_w32(ctx, sp + STK_BB_VERT1 + VERT_COLOR, col);
    /* vertex 2: (-w, +h), UV (u0, v1) */
    stfs(ctx, sp + STK_BB_VERT2 + VERT_X, f1);
    stfs(ctx, sp + STK_BB_VERT2 + VERT_Y, f6);
    stfs(ctx, sp + STK_BB_VERT2 + VERT_Z, f5);
    stfs(ctx, sp + STK_BB_VERT2 + VERT_U, f4);
    g0 = lfs(ctx, rect + SPRITERECT_V1);
    stfs(ctx, sp + STK_BB_VERT2 + VERT_V, g0);
    g_w32(ctx, sp + STK_BB_VERT2 + VERT_COLOR, col);
    /* vertex 3: (-w, -h), UV (u1, v1) */
    stfs(ctx, sp + STK_BB_VERT3 + VERT_X, f1);
    stfs(ctx, sp + STK_BB_VERT3 + VERT_Y, f3b);
    stfs(ctx, sp + STK_BB_VERT3 + VERT_Z, f5);
    stfs(ctx, sp + STK_BB_VERT3 + VERT_U, f2);
    stfs(ctx, sp + STK_BB_VERT3 + VERT_V, g0);
    g_w32(ctx, sp + STK_BB_VERT3 + VERT_COLOR, col);
}

/* The common matrix set-up of both billboard draws: PushMatrix, Translate(sp+8), the camera's Y and X
 * angles (+0x194 / +0x190 of SMALL_DATA(-0x5db8)), Shadow_SetupProjection(pool -0x7a80), texture list of
 * table word +0x16c, texture number u16 +0x1c, and the TEV stage set-up (1 colour / 2 stages, 2 tex
 * gens, TevOp(0,0)). */
static void drwa_billboard_setup(CPUState* ctx, u32 self, u32 sp) {
    guest_call(ctx, K_Nj_PushMatrix);                          /* matrix: move to the centre, face the camera */
    guest_call(ctx, K_Nj_Translate, sp + STK_BB_CENTER);
    guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, g_u32(ctx, G_GAME_CAMERA_OBJ) + CAMERA_ANGLE_Y));
    guest_call(ctx, K_Nj_RotateX, 0, g_u32(ctx, g_u32(ctx, G_GAME_CAMERA_OBJ) + CAMERA_ANGLE_X));
    setf(ctx, 1, lfs(ctx, CONST_POOL(POOL_BB_PROJECTION)));
    guest_call(ctx, K_Shadow_SetupProjection);
    guest_call(ctx, K_Nj_SetTexList, g_u32(ctx, BB_TABLE + BB_TABLE_TEXLIST));
    guest_call(ctx, K_Nj_SetTextureNum, g_u16(ctx, self + BB_TEXNUM));
    guest_call(ctx, NJ_FN_2D_TEXTURED_SETUP, 1);
    guest_call(ctx, K_GXSetNumTevStages, 2);
    guest_call(ctx, K_GXSetNumTexGens, 2);
    guest_call(ctx, K_GXSetTevOp, 0, 0);
}

/* ---- float helpers: the recompiler's own semantics, on register values (doubles) ---- */
static f64 pl(CPUState* c, u32 off) { return (f64)g_f32(c, GUEST_R2 - off); }

static f64 fmadds(CPUState* c, f64 a, f64 m, f64 b) {          /* a * m + b, one rounding */
    f64 r = 0;
    if (!ppc_fma(c, a, m, b, true, false, false, &r)) r = (f64)(f32)(a * m + b);
    return r;
}

/* a quad-sprite subclass destructor: vtable, TQuadSpriteBase_Dtor(this, 0), free when (s16)flags > 0 */
static void quad_dtor(CPUState* ctx, u32 vtable) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    if (self != 0) {
        g_w32(ctx, self + QSB_VTABLE, vtable);
        guest_call(ctx, K_TQuadSpriteBase_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, K_Heap_Free, self);
    }
    ctx->gpr[3] = self;
}

/* a quad-sprite subclass constructor: Base_Ctor, vtable, +0 = the class word at r13 + sd.  Returns this. */
static void quad_ctor(CPUState* ctx, u32 vtable, s32 sd) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_TQuadSpriteBase_Ctor, self);
    g_w32(ctx, self + QSB_VTABLE, vtable);
    g_w32(ctx, self + 0x00, g_u32(ctx, SMALL_DATA(sd)));
    ctx->gpr[3] = self;
}

/* The sprite renderer shared by the three classes.  cfg = the pointer at this + 0x28: +0 blend flags
 * (2: src-alpha / add, 4: add-inverse), +4 texture list, +8 / +0x1C sprite texture and colour, +0xC list
 * count, +0x10 array of 4-float clip records, +0x14 / +0x18 half sizes; this + 0x1C = array of
 * 0x2C-byte list heads, each a chain of sprites (+4 position, +0x10 offset, +0x24 colour, +0x29 kind,
 * +0x1C / +0x20 per-sprite scale for Scl).  Each sprite position is transformed (kind 1 = already in
 * view space) and, when it passes the near test, its quad is drawn with Nj_DrawSpriteQuad.
 * Variants: Col (draws when z >= limit, sets the colour per sprite, End2D per list); Normal (z <= limit,
 * End2D once, nothing at all when +0x24 is 0); Scl (z <= limit, CalcPointCur, per-sprite scale, End2D per
 * list, nothing at all when +0x24 is 0). */
static void quad_sprite_render(CPUState* ctx, int variant) {
    enum { FRAME = 0xB0 };
    static const u16 pool_a[3] = { 0x67e8, 0x67d8, 0x67c8 };
    static const u16 pool_b[3] = { 0x67e4, 0x67d4, 0x67c4 };    /* near limit */
    static const u16 pool_c[3] = { 0x67e4, 0x67d0, 0x67c0 };    /* unit */
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    if (variant != QS_COL && g_s32(ctx, self + QSB_QUEUED) == 0) { port_frame_leave(ctx, FRAME); return; }
    const u32 flags = g_u32(ctx, g_u32(ctx, self + QSB_CONFIG));
    if (flags & 2) {
        if (flags & 4) guest_call(ctx, K_Nj_SetBlendAdd);
        else guest_call(ctx, K_Nj_SetBlendSrcAlpha);
    } else {
        if (flags & 4) guest_call(ctx, K_Nj_SetBlendAddInv);
        else guest_call(ctx, K_Nj_SetAlphaBlendDefault);
    }
    const u32 T = G_NJ_VIEW_SCREEN;
    const f64 p1 = pl(ctx, pool_a[variant]);
    f64 f0 = lfs(ctx, T + VSCR_WIDTH);
    const f64 f31 = lfs(ctx, T + VSCR_DISTANCE);
    f0 = fmuls(p1, f0);
    const f64 f29 = lfs(ctx, T + VSCR_CENTRE_X), f28 = lfs(ctx, T + VSCR_CENTRE_Y);
    f0 = fdivs(p1, f0);
    const f64 f30 = fmuls(f31, f0);
    if (variant != QS_SCL) {
        guest_call(ctx, K_Fog_Disable);
        guest_call(ctx, K_Nj_Begin2D, 1);
    } else {
        guest_call(ctx, K_Nj_Begin2D, 1);
    }
    guest_call(ctx, K_Nj_SetTexList, g_u32(ctx, g_u32(ctx, self + QSB_CONFIG) + QSC_TEXLIST));
    {
        const u32 c = g_u32(ctx, self + QSB_CONFIG);
        guest_call(ctx, K_Nj_SetSpriteTexAndColor, g_u32(ctx, c + QSC_SPRITE_TEX), g_u32(ctx, c + QSC_COLOR));
    }
    if (variant == QS_SCL) guest_call(ctx, K_Fog_Disable);
    const f64 f27 = pl(ctx, pool_b[variant]);
    u32 off16 = 0, off2c = 0;
    for (s32 i = 0; i < g_s32(ctx, g_u32(ctx, self + QSB_CONFIG) + QSC_LIST_COUNT); i++, off16 += 0x10, off2c += 0x2c) {
        const u32 cfg = g_u32(ctx, self + QSB_CONFIG);
        const u32 rec = g_u32(ctx, cfg + QSC_UVS) + off16;
        u32 node = g_u32(ctx, g_u32(ctx, self + QSB_LISTS) + off2c);
        for (u32 k = 0; k < 4; k++) stfs(ctx, sp + STK_QS_CLIP + 4 * k, lfs(ctx, rec + 4 * k));
        for (; node != 0; node = g_u32(ctx, node)) {
            stfs(ctx, sp + STK_QS_POS + VEC_X, fadds(lfs(ctx, node + QSN_POS + VEC_X), lfs(ctx, node + QSN_OFFSET + VEC_X)));
            stfs(ctx, sp + STK_QS_POS + VEC_Y, fadds(lfs(ctx, node + QSN_POS + VEC_Y), lfs(ctx, node + QSN_OFFSET + VEC_Y)));
            stfs(ctx, sp + STK_QS_POS + VEC_Z, fadds(lfs(ctx, node + QSN_POS + VEC_Z), lfs(ctx, node + QSN_OFFSET + VEC_Z)));
            const u32 kind = g_u8(ctx, node + QSN_KIND);
            if (kind != 1) {
                if (variant == QS_SCL) guest_call(ctx, K_Nj_CalcPointCur, sp + STK_QS_POS + VEC_X, sp + STK_QS_VIEW);
                else guest_call(ctx, K_Nj_CalcPoint, 0, sp + STK_QS_POS + VEC_X, sp + STK_QS_VIEW);
                stfs(ctx, sp + STK_QS_VIEW + VEC_Y, -lfs(ctx, sp + STK_QS_VIEW + VEC_Y));
            } else {
                guest_call(ctx, K_Vec3_Copy, sp + STK_QS_VIEW, sp + STK_QS_POS);
            }
            const f64 z = lfs(ctx, sp + STK_QS_VIEW + VEC_Z);
            const bool in_range = (variant == QS_COL) ? (z >= f27) : (z <= f27);   /* ordered compares */
            if (!in_range && kind != 1) continue;
            if (variant == QS_COL) guest_call(ctx, K_Nj_SetColorARGB, g_u32(ctx, node + QSN_COLOR));
            f64 f1, x, y, hx, hy;
            if (kind != 1) {
                const f64 unit = pl(ctx, pool_c[variant]);
                const f64 fx = lfs(ctx, sp + STK_QS_VIEW + VEC_X), fy = lfs(ctx, sp + STK_QS_VIEW + VEC_Y);
                f1 = fdivs(unit, -z);
                const f64 s3 = fmuls(f30, f1), s4 = fmuls(f31, f1);
                hx = s3; hy = s4;
                x = fmadds(ctx, fx, s3, f29);
                y = fmadds(ctx, fy, s4, f28);
            } else {
                hx = hy = pl(ctx, pool_c[variant]);
                f1 = z;
                x = lfs(ctx, sp + STK_QS_VIEW + VEC_X);
                y = lfs(ctx, sp + STK_QS_VIEW + VEC_Y);
            }
            const u32 c = g_u32(ctx, self + QSB_CONFIG);
            if (variant == QS_SCL) {
                const f64 a = fmuls(hx, lfs(ctx, c + QSC_HALF_W));
                const f64 b = fmuls(hy, lfs(ctx, c + QSC_HALF_H));
                hx = fmuls(a, lfs(ctx, node + QSN_SCALE_X));
                hy = fmuls(b, lfs(ctx, node + QSN_SCALE_Y));
            } else {
                hx = fmuls(hx, lfs(ctx, c + QSC_HALF_W));
                hy = fmuls(hy, lfs(ctx, c + QSC_HALF_H));
            }
            stfs(ctx, sp + STK_QS_QUAD + QUAD_X0, fsubs(x, hx));
            stfs(ctx, sp + STK_QS_QUAD + QUAD_X1, fadds(x, hx));
            stfs(ctx, sp + STK_QS_QUAD + QUAD_Y0, fsubs(y, hy));
            stfs(ctx, sp + STK_QS_QUAD + QUAD_Y1, fadds(y, hy));
            setf(ctx, 1, f1);
            guest_call(ctx, K_Nj_DrawSpriteQuad, sp + STK_QS_QUAD);
        }
        if (variant != QS_NORMAL) guest_call(ctx, K_Nj_End2D);
    }
    if (variant == QS_NORMAL) guest_call(ctx, K_Nj_End2D);
    guest_call(ctx, K_Fog_Enable);
    guest_call(ctx, K_QuadSprite_ResetLists, self);
    guest_call(ctx, K_Nj_SetBlendSrcAlpha);
    port_frame_leave(ctx, FRAME);
}

static u32 rd(CPUState* ctx, u32 a) { return mem_read32(ctx, a); }

/* ---- full-screen overlays, the flipped sprite quad, the scissor from a
 * rectangle, the RGBA colour strip, the frame copy, the Ninja state record ---- */

static f32 pool(CPUState* ctx, u32 off) { return g_f32(ctx, GUEST_R2 - off); }
float hostgfx_wide_factor(void);   /* host_gfx.c: share of the window the game's 640 spans (1 = 4:3) */

static void set_both(CPUState* ctx, u32 r, f64 v) { ctx->fpr[r] = v; ctx->ps1[r] = v; }

static void st_f32(CPUState* ctx, u32 a, f32 v) { union { f32 f; u32 u; } x = { v }; mem_write32(ctx, a, x.u); }

/* stmw rN..r31 at `at` - the saves, and the values the callees see set by the caller */
static void stmw(CPUState* ctx, u32 at, u32 lo, u32* s) { for (u32 r = lo; r <= 31; r++) { mem_write32(ctx, at + (r - lo) * 4, ctx->gpr[r]); s[r - lo] = ctx->gpr[r]; } }

static void lmw(CPUState* ctx, u32 lo, const u32* s) { for (u32 r = lo; r <= 31; r++) ctx->gpr[r] = s[r - lo]; }

/* the fsubs / fmuls / fadds of the recompiler: the double result rounded to single */
static f32 fs(f64 a, f64 b) { return (f32)(a - b); }

static f32 fm(f64 a, f64 b) { return (f32)(a * b); }

static f32 fa(f64 a, f64 b) { return (f32)(a + b); }

/* an s16 through the 0x43300000 trick into the frame words at `at` (the magic is 2^52 + 2^31) */
static f32 s16_single(CPUState* ctx, u32 at, s32 v) {
    mem_write32(ctx, at, 0x43300000u); mem_write32(ctx, at + 4, (u32)v ^ 0x80000000u);
    return (f32)(f64)v;
}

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

/* a quad-sprite batch's blend from its config flags (+0 bit 2: additive, bit 4: inverted) */
static void quad_blend(CPUState* ctx, u32 fl) {
    if (fl & 2) guest_call(ctx, (fl & 4) ? PSO3_Nj_SetBlendAdd : PSO3_Nj_SetBlendSrcAlpha);
    else guest_call(ctx, (fl & 4) ? PSO3_Nj_SetBlendAddInv : PSO3_Nj_SetAlphaBlendDefault);
}

/* one instance's position (+4 + its offset +0x10) into view space at f+0x14 (screen-fixed
 * instances, +0x29 = 1, copied as is), y negated; returns whether it is drawn (z <= `zmax`, or
 * screen-fixed) */
static bool quad_inst_pos(CPUState* ctx, u32 f, u32 n, u32 zmax) {
    for (u32 i = 0; i < 3; i++) {
        R_LFS(1, n + QSN_POS + 4 * i); R_LFS(0, n + QSN_OFFSET + 4 * i); R_FADDS(0, 1, 0); R_STFS(0, f + STK_QS_POS + 4 * i);
    }
    if (mem_read8(ctx, n + QSN_KIND) != 1) {
        guest_call(ctx, PSO3_Nj_CalcPointCur, f + STK_QS_POS, f + STK_QS_VIEW);
        R_LFS(0, f + STK_QS_VIEW + VEC_Y); R_FNEG(0, 0); R_STFS(0, f + STK_QS_VIEW + VEC_Y);
    } else guest_call(ctx, PSO3_Vec3_Copy, f + STK_QS_VIEW, f + STK_QS_POS);
    R_LFS(0, f + STK_QS_VIEW + VEC_Z);
    return ctx->fpr[0] <= ctx->fpr[zmax] || mem_read8(ctx, n + QSN_KIND) == 1;
}

/* ---- the battle sprite UV lookup ---- */

/* an integer as a single through the 0x4330 magic double left at `at` (unsigned or signed form) */
static f64 magic_single(CPUState* ctx, u32 at, u32 v, bool is_signed) {
    mem_write32(ctx, at, 0x43300000u); mem_write32(ctx, at + 4, is_signed ? v ^ 0x80000000u : v);
    return (f64)(f32)(is_signed ? (f64)(s32)v : (f64)v);
}

/* ---- sprite clipping, light colours, the SJIS glyph map, layout number / sprite callbacks ---- */

/* fnmsubs through the recompiler's fused multiply-add: -(a x c - b), single rounding */
static f64 fnmsubs_x(CPUState* ctx, f64 a, f64 c, f64 b) {
    f64 r = 0;
    if (!ppc_fma(ctx, a, c, b, true, true, true, &r)) r = (f64)(f32)-(a * c - b);
    return r;
}

/* PSO3_Ui_DrawRotScaledSprite_Thunk(...) (original: 0x80017BB4, 9 ins): bumps the wrap counter
 * (Counter_IncWrap30), then runs Ui_DrawRotScaledSprite with the caller's arguments unchanged
 * (r3 = the counter result). Host-side effect: draws. */
void port_Ui_DrawRotScaledSprite_Thunk(CPUState* ctx) {
    guest_call(ctx, PSO3_Counter_IncWrap30);
    guest_call(ctx, PSO3_Ui_DrawRotScaledSprite);
}

/* int-to-double scratch slots of Ui_DrawSprite2D (8 bytes each: high word 0x43300000, low word the value) */
enum { STK_S2D_A = 0x28, STK_S2D_B = 0x30, STK_S2D_C = 0x38, STK_S2D_D = 0x40, STK_S2D_E = 0x48, STK_S2D_F = 0x50, S2D_HI = 0, S2D_LO = 4 };

/* PSO3_Ui_DrawSprite2D(texlist, texBase, color, mode, scaleDiv) (original: 0x80019B8C, 134 ins):
 * draws the 8 sprites of the 2D frame table at 0x804348E8 (0x14 bytes each: x, y, w, h as unsigned
 * ints and a texture index at +0x10).  Four cached origin floats (SMALL_DATA(-0x5e58), -0x5e50, -0x5e48,
 * -0x5e40) are initialised to the pool value -0x7eb0 on first use.  Begin2D(mode), binds the
 * texture list, then per sprite: SetSpriteTexAndColor(texBase + index, color) and a quad at sp+8
 * (x0,y0,x1,y1 = origin + the table values, uv = pool constants) drawn with scale pool(-0x7ea8) /
 * scaleDiv.  Host-side effect: draws. */
void port_Ui_DrawSprite2D(CPUState* ctx) {
    enum { FRAME = 0xD0 };
    const u32 texlist = ctx->gpr[3], base = ctx->gpr[4], color = ctx->gpr[5], mode = ctx->gpr[6];
    const f64 div = ctx->fpr[1];                                /* f30 */
    const u32 sp = port_frame_enter(ctx, FRAME);
    static const u32 flag[4] = { 0x5e54u, 0x5e4cu, 0x5e44u, 0x5e3cu };
    /* first use: the four cached origins start at 0.0 */
    for (int k = 0; k < 4; k++) {
        const u32 fa = SMALL_DATA(-(s32)flag[k]);
        if ((s8)g_u8(ctx, fa) == 0) {
            const f64 v = lfs(ctx, CONST_POOL(POOL_SPR2D_0));
            g_w8(ctx, fa, 1);
            stfs(ctx, fa - 4, v);
        }
    }
    /* 2D mode, the texture list, then the 8 table sprites */
    guest_call(ctx, K_Nj_Begin2D, mode);
    guest_call(ctx, K_Nj_SetTexList, texlist);
    const f64 f27 = lfs(ctx, CONST_POOL(POOL_SPR2D_0));
    const f64 f31 = lfd(ctx, F64_INT_BIAS_SPRITE2D);
    const f64 f28 = lfs(ctx, CONST_POOL(POOL_SPR2D_1));
    const f64 f29 = lfs(ctx, CONST_POOL(POOL_SPR2D_NEG1));
    for (u32 i = 0; i < SPR2D_COUNT; i++) {
        const u32 ent = SPR2D_TABLE + i * SPR2D_ENT_SIZE;
        /* texture and colour of this sprite; scale = -1 / scaleDiv */
        guest_call(ctx, K_Nj_SetSpriteTexAndColor, base + g_u32(ctx, ent + SPR2D_TEX), color);
        /* each rectangle = origin + the table x, y (x1 = x + w, y1 = y + h; the unsigned ints go through the 2^52 trick) */
        const u32 w0 = g_u32(ctx, ent + SPR2D_X), w1 = g_u32(ctx, ent + SPR2D_Y), w2 = g_u32(ctx, ent + SPR2D_W), w3 = g_u32(ctx, ent + SPR2D_H);
        setf(ctx, 1, fdivs(f29, div));
        g_w32(ctx, sp + STK_S2D_C + S2D_LO, w0);
        g_w32(ctx, sp + STK_S2D_C + S2D_HI, F64_INT_BIAS_HI);
        const f64 oy = lfs(ctx, SMALL_DATA(SD_ORIGIN_X1));
        f64 f0 = lfd(ctx, sp + STK_S2D_C + S2D_HI);
        g_w32(ctx, sp + STK_S2D_D + S2D_LO, w2);
        f64 f4 = fsubs(f0, f31);
        const f64 ox = lfs(ctx, SMALL_DATA(SD_ORIGIN_X0));
        g_w32(ctx, sp + STK_S2D_D + S2D_HI, F64_INT_BIAS_HI);
        const f64 oy0 = lfs(ctx, SMALL_DATA(SD_ORIGIN_Y0));
        f0 = lfd(ctx, sp + STK_S2D_D + S2D_HI);
        g_w32(ctx, sp + STK_S2D_E + S2D_LO, w1);
        f64 f2 = fsubs(f0, f31);
        const f64 oy1 = lfs(ctx, SMALL_DATA(SD_ORIGIN_Y1));
        g_w32(ctx, sp + STK_S2D_E + S2D_HI, F64_INT_BIAS_HI);
        f4 = fadds(f4, f2);
        f0 = lfd(ctx, sp + STK_S2D_E + S2D_HI);
        g_w32(ctx, sp + STK_S2D_F + S2D_LO, w3);
        f2 = fsubs(f0, f31);
        g_w32(ctx, sp + STK_S2D_F + S2D_HI, F64_INT_BIAS_HI);
        f4 = fadds(oy, f4);
        f0 = lfd(ctx, sp + STK_S2D_F + S2D_HI);
        g_w32(ctx, sp + STK_S2D_A + S2D_LO, w0);
        f0 = fsubs(f0, f31);
        g_w32(ctx, sp + STK_S2D_A + S2D_HI, F64_INT_BIAS_HI);
        f64 f5 = lfd(ctx, sp + STK_S2D_A + S2D_HI);
        f0 = fadds(f2, f0);
        g_w32(ctx, sp + STK_S2D_B + S2D_LO, w1);
        f5 = fsubs(f5, f31);
        f0 = fadds(oy1, f0);
        g_w32(ctx, sp + STK_S2D_B + S2D_HI, F64_INT_BIAS_HI);
        f2 = lfd(ctx, sp + STK_S2D_B + S2D_HI);
        const f64 f3 = fadds(ox, f5);
        stfs(ctx, sp + STK_QUAD + QUAD_X1, f4);
        f2 = fsubs(f2, f31);
        stfs(ctx, sp + STK_QUAD + QUAD_X0, f3);
        f2 = fadds(oy0, f2);
        stfs(ctx, sp + STK_QUAD + QUAD_Y1, f0);
        stfs(ctx, sp + STK_QUAD + QUAD_U0, f27);
        stfs(ctx, sp + STK_QUAD + QUAD_Y0, f2);
        stfs(ctx, sp + STK_QUAD + QUAD_V0, f27);
        stfs(ctx, sp + STK_QUAD + QUAD_U1, f28);
        stfs(ctx, sp + STK_QUAD + QUAD_V1, f28);
        guest_call(ctx, K_Nj_DrawSpriteQuad, sp + STK_QUAD);
    }
    guest_call(ctx, K_Nj_End2D);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_Ui_DrawSprite2D_Thunk(texlist, texBase, color) (original: 0x80019DA4, 9 ins): Ui_DrawSprite2D
 * with mode 1 (the float argument passes through).  Host-side effect: draws. */
void port_Ui_DrawSprite2D_Thunk(CPUState* ctx) {
    guest_call(ctx, PSO3_Ui_DrawSprite2D, ctx->gpr[3], ctx->gpr[4], ctx->gpr[5], 1);
}

/* constant-pool offsets (from the pool base register) used by Ui_DrawBlendedSprite; the value is in the name */
enum { POOL_F32_0_25 = -0x7c94, POOL_F32_0 = -0x7ca4, POOL_F32_640 = -0x7c90, POOL_F32_96 = -0x7c8c,
       POOL_F32_128 = -0x7c88, POOL_F32_480 = -0x7c84, POOL_F32_27 = -0x7c80, POOL_F32_0_5 = -0x7c6c,
       POOL_F32_0_3176 = -0x7c7c, POOL_F32_0_4941 = -0x7c78, POOL_F32_0_4235 = -0x7c74, POOL_F32_0_6 = -0x7c70 };

/* a strip vertex of the frame bars is 0x10 bytes: x, y, z (+8), colour (+0xC) */
enum { STK_BLEND_V0 = 0x28, BLEND_VERT_SIZE = 0x10, BLEND_VERT_X = 0, BLEND_VERT_Y = 4, BLEND_VERT_Z = 8, BLEND_VERT_COLOR = 0xC };

/* colour word of the frame bars: ARGB, alpha 0x8F (about 56%), black */
#define BLEND_COLOR_BLACK_56 0x8F000000u

/* PSO3_Ui_DrawBlendedSprite() (original: 0x8002BC98, 214 ins): draws a screen-corner frame around
 * the rectangle at 0x80435A9C (x, y): src-alpha blend, 4 vertex slots (+0x28.. stride 0x10, float at
 * +8 = pool(-0x7c94), colour word 0x8F000000 at +0xc), ResetZState, then four 4-vertex strips
 * (setup 0x80391F78(1), vertices 0x80391E34(sp+0x28, 4), end 0x80391E14) for the four sides, then
 * four 2D sprite quads at sp+8 (texture list SMALL_DATA(-0x4fd0), sprite tex 1 / colour -1) and End2D /
 * ApplyAlphaZState.  Host-side effect: draws. */
void port_Ui_DrawBlendedSprite(CPUState* ctx) {
    enum { FRAME = 0x70 };
    const u32 sp = port_frame_enter(ctx, FRAME);
    const u32 R = G_SNAP_CAPTURE_TEX;                           /* r31: frame rectangle: x at +0, y at +4 */
    /* source-alpha blending for the translucent frame bars */
    guest_call(ctx, K_Nj_SetBlendSrcAlpha);
    /* fill the constant parts of the 4 strip vertices: z (f32 0.25) and colour */
    for (u32 i = 0; i < 4; i++) {
        stfs(ctx, sp + STK_BLEND_V0 + i * BLEND_VERT_SIZE + BLEND_VERT_Z, lfs(ctx, CONST_POOL(POOL_F32_0_25)));
        g_w32(ctx, sp + STK_BLEND_V0 + i * BLEND_VERT_SIZE + BLEND_VERT_COLOR, BLEND_COLOR_BLACK_56);
    }
    guest_call(ctx, K_Gfx_ResetZState);
#define STRIP() do { guest_call(ctx, 0x80391F78u, 1); guest_call(ctx, 0x80391E34u, sp + STK_BLEND_V0, 4); guest_call(ctx, 0x80391E14u); } while (0)
    {
        const f64 f3 = lfs(ctx, CONST_POOL(POOL_F32_0)), f2 = lfs(ctx, CONST_POOL(POOL_F32_640));
        const f64 f0 = fsubs(lfs(ctx, R + 4), lfs(ctx, CONST_POOL(POOL_F32_96)));
        stfs(ctx, sp + STK_BLEND_V0 + 0 * BLEND_VERT_SIZE + BLEND_VERT_X, f3); stfs(ctx, sp + STK_BLEND_V0 + 0 * BLEND_VERT_SIZE + BLEND_VERT_Y, f3);
        stfs(ctx, sp + STK_BLEND_V0 + 1 * BLEND_VERT_SIZE + BLEND_VERT_X, f2); stfs(ctx, sp + STK_BLEND_V0 + 1 * BLEND_VERT_SIZE + BLEND_VERT_Y, f3);
        stfs(ctx, sp + STK_BLEND_V0 + 2 * BLEND_VERT_SIZE + BLEND_VERT_X, f3); stfs(ctx, sp + STK_BLEND_V0 + 2 * BLEND_VERT_SIZE + BLEND_VERT_Y, f0);
        stfs(ctx, sp + STK_BLEND_V0 + 3 * BLEND_VERT_SIZE + BLEND_VERT_X, f2); stfs(ctx, sp + STK_BLEND_V0 + 3 * BLEND_VERT_SIZE + BLEND_VERT_Y, f0);
        STRIP();
    }
    {
        const f64 f4 = lfs(ctx, CONST_POOL(POOL_F32_0)), f0 = lfs(ctx, CONST_POOL(POOL_F32_480));
        const f64 f3 = fsubs(lfs(ctx, R + 4), lfs(ctx, CONST_POOL(POOL_F32_96)));
        const f64 f1 = fsubs(lfs(ctx, R + 0), lfs(ctx, CONST_POOL(POOL_F32_128)));
        stfs(ctx, sp + STK_BLEND_V0 + 0 * BLEND_VERT_SIZE + BLEND_VERT_X, f4); stfs(ctx, sp + STK_BLEND_V0 + 0 * BLEND_VERT_SIZE + BLEND_VERT_Y, f3);
        stfs(ctx, sp + STK_BLEND_V0 + 1 * BLEND_VERT_SIZE + BLEND_VERT_X, f1); stfs(ctx, sp + STK_BLEND_V0 + 1 * BLEND_VERT_SIZE + BLEND_VERT_Y, f3);
        stfs(ctx, sp + STK_BLEND_V0 + 2 * BLEND_VERT_SIZE + BLEND_VERT_X, f4); stfs(ctx, sp + STK_BLEND_V0 + 2 * BLEND_VERT_SIZE + BLEND_VERT_Y, f0);
        stfs(ctx, sp + STK_BLEND_V0 + 3 * BLEND_VERT_SIZE + BLEND_VERT_X, f1); stfs(ctx, sp + STK_BLEND_V0 + 3 * BLEND_VERT_SIZE + BLEND_VERT_Y, f0);
        STRIP();
    }
    {
        const f64 f0 = lfs(ctx, CONST_POOL(POOL_F32_640));
        const f64 f2 = lfs(ctx, R + 0);
        const f64 f3 = fadds(lfs(ctx, CONST_POOL(POOL_F32_128)), f2);
        const f64 f4 = lfs(ctx, R + 4);
        const f64 k = lfs(ctx, CONST_POOL(POOL_F32_96));
        const f64 g2 = fsubs(f4, k), g1 = fadds(k, f4);
        stfs(ctx, sp + STK_BLEND_V0 + 1 * BLEND_VERT_SIZE + BLEND_VERT_X, f0);
        stfs(ctx, sp + STK_BLEND_V0 + 0 * BLEND_VERT_SIZE + BLEND_VERT_X, f3); stfs(ctx, sp + STK_BLEND_V0 + 0 * BLEND_VERT_SIZE + BLEND_VERT_Y, g2);
        stfs(ctx, sp + STK_BLEND_V0 + 1 * BLEND_VERT_SIZE + BLEND_VERT_Y, g2); stfs(ctx, sp + STK_BLEND_V0 + 2 * BLEND_VERT_SIZE + BLEND_VERT_X, f3);
        stfs(ctx, sp + STK_BLEND_V0 + 2 * BLEND_VERT_SIZE + BLEND_VERT_Y, g1); stfs(ctx, sp + STK_BLEND_V0 + 3 * BLEND_VERT_SIZE + BLEND_VERT_X, f0);
        stfs(ctx, sp + STK_BLEND_V0 + 3 * BLEND_VERT_SIZE + BLEND_VERT_Y, g1);
        STRIP();
    }
    {
        const f64 f1 = lfs(ctx, CONST_POOL(POOL_F32_640));
        const f64 f4 = fsubs(lfs(ctx, R + 0), lfs(ctx, CONST_POOL(POOL_F32_128)));
        const f64 f3 = lfs(ctx, CONST_POOL(POOL_F32_96));
        const f64 f2 = fadds(f3, lfs(ctx, R + 4));
        const f64 f0 = lfs(ctx, CONST_POOL(POOL_F32_480));
        stfs(ctx, sp + STK_BLEND_V0 + 1 * BLEND_VERT_SIZE + BLEND_VERT_X, f1); stfs(ctx, sp + STK_BLEND_V0 + 0 * BLEND_VERT_SIZE + BLEND_VERT_X, f4);
        stfs(ctx, sp + STK_BLEND_V0 + 0 * BLEND_VERT_SIZE + BLEND_VERT_Y, f2); stfs(ctx, sp + STK_BLEND_V0 + 1 * BLEND_VERT_SIZE + BLEND_VERT_Y, f2);
        stfs(ctx, sp + STK_BLEND_V0 + 2 * BLEND_VERT_SIZE + BLEND_VERT_X, f4); stfs(ctx, sp + STK_BLEND_V0 + 2 * BLEND_VERT_SIZE + BLEND_VERT_Y, f0);
        stfs(ctx, sp + STK_BLEND_V0 + 3 * BLEND_VERT_SIZE + BLEND_VERT_X, f1); stfs(ctx, sp + STK_BLEND_V0 + 3 * BLEND_VERT_SIZE + BLEND_VERT_Y, f0);
        STRIP();
    }
#undef STRIP
    guest_call(ctx, K_Nj_SetTexList, g_u32(ctx, G_GAME_WINICON_TEXLIST));
    guest_call(ctx, K_Nj_SetSpriteTexAndColor, 1, 0xFFFFFFFFu);
    guest_call(ctx, K_Nj_Begin2D, 1);
    /* the four corner sprites, uv from the pool, each scaled by f32 0.5 */
    {   /* sprite 1 */
        const f64 f7 = lfs(ctx, R + 4), f6 = lfs(ctx, R + 0);
        const f64 k = lfs(ctx, CONST_POOL(POOL_F32_27));
        const f64 f5 = fsubs(f7, k), f1 = fsubs(f6, k);
        stfs(ctx, sp + STK_QUAD + QUAD_Y0, f5); stfs(ctx, sp + STK_QUAD + QUAD_X0, f1);
        stfs(ctx, sp + STK_QUAD + QUAD_X1, f6); stfs(ctx, sp + STK_QUAD + QUAD_Y1, f7);
        stfs(ctx, sp + STK_QUAD + QUAD_U0, lfs(ctx, CONST_POOL(POOL_F32_0_3176)));
        stfs(ctx, sp + STK_QUAD + QUAD_V0, lfs(ctx, CONST_POOL(POOL_F32_0_4941)));
        stfs(ctx, sp + STK_QUAD + QUAD_U1, lfs(ctx, CONST_POOL(POOL_F32_0_4235)));
        stfs(ctx, sp + STK_QUAD + QUAD_V1, lfs(ctx, CONST_POOL(POOL_F32_0_6)));
        setf(ctx, 1, lfs(ctx, CONST_POOL(POOL_F32_0_5)));
        guest_call(ctx, K_Nj_DrawSpriteQuad, sp + STK_QUAD + QUAD_X0);
    }
    {   /* sprite 2 */
        const f64 f7 = lfs(ctx, R + 4), f1 = lfs(ctx, R + 0);
        const f64 k = lfs(ctx, CONST_POOL(POOL_F32_27));
        const f64 f4 = lfs(ctx, CONST_POOL(POOL_F32_0_3176)), f2 = lfs(ctx, CONST_POOL(POOL_F32_0_4235));
        const f64 f6 = fsubs(f7, k), f5 = fadds(k, f1);
        const f64 f3 = lfs(ctx, CONST_POOL(POOL_F32_0_4941)), f0 = lfs(ctx, CONST_POOL(POOL_F32_0_6));
        stfs(ctx, sp + STK_QUAD + QUAD_X0, f1); stfs(ctx, sp + STK_QUAD + QUAD_Y0, f6);
        stfs(ctx, sp + STK_QUAD + QUAD_X1, f5); stfs(ctx, sp + STK_QUAD + QUAD_Y1, f7);
        stfs(ctx, sp + STK_QUAD + QUAD_U0, f2); stfs(ctx, sp + STK_QUAD + QUAD_V0, f3);
        stfs(ctx, sp + STK_QUAD + QUAD_U1, f4); stfs(ctx, sp + STK_QUAD + QUAD_V1, f0);
        setf(ctx, 1, lfs(ctx, CONST_POOL(POOL_F32_0_5)));
        guest_call(ctx, K_Nj_DrawSpriteQuad, sp + STK_QUAD + QUAD_X0);
    }
    {   /* sprite 3 */
        const f64 f7 = lfs(ctx, R + 4), f6 = lfs(ctx, R + 0);
        const f64 k = lfs(ctx, CONST_POOL(POOL_F32_27));
        const f64 f3 = lfs(ctx, CONST_POOL(POOL_F32_0_4941)), f0 = lfs(ctx, CONST_POOL(POOL_F32_0_6));
        const f64 f4 = lfs(ctx, CONST_POOL(POOL_F32_0_3176)), f2 = lfs(ctx, CONST_POOL(POOL_F32_0_4235));
        const f64 f5 = fadds(k, f7), f1 = fsubs(f6, k);
        stfs(ctx, sp + STK_QUAD + QUAD_X0, f1); stfs(ctx, sp + STK_QUAD + QUAD_Y0, f7);
        stfs(ctx, sp + STK_QUAD + QUAD_X1, f6); stfs(ctx, sp + STK_QUAD + QUAD_Y1, f5);
        stfs(ctx, sp + STK_QUAD + QUAD_U0, f4); stfs(ctx, sp + STK_QUAD + QUAD_V0, f0);
        stfs(ctx, sp + STK_QUAD + QUAD_U1, f2); stfs(ctx, sp + STK_QUAD + QUAD_V1, f3);
        setf(ctx, 1, lfs(ctx, CONST_POOL(POOL_F32_0_5)));
        guest_call(ctx, K_Nj_DrawSpriteQuad, sp + STK_QUAD + QUAD_X0);
    }
    {   /* sprite 4 */
        const f64 f8 = lfs(ctx, R + 4), f7 = lfs(ctx, R + 0);
        const f64 k = lfs(ctx, CONST_POOL(POOL_F32_27));
        const f64 f4 = lfs(ctx, CONST_POOL(POOL_F32_0_3176)), f3 = lfs(ctx, CONST_POOL(POOL_F32_0_4941));
        const f64 f2 = lfs(ctx, CONST_POOL(POOL_F32_0_4235)), f0 = lfs(ctx, CONST_POOL(POOL_F32_0_6));
        const f64 f5 = fadds(k, f8), f6 = fadds(k, f7);
        stfs(ctx, sp + STK_QUAD + QUAD_X0, f7); stfs(ctx, sp + STK_QUAD + QUAD_Y0, f8);
        stfs(ctx, sp + STK_QUAD + QUAD_X1, f6); stfs(ctx, sp + STK_QUAD + QUAD_Y1, f5);
        stfs(ctx, sp + STK_QUAD + QUAD_U0, f2); stfs(ctx, sp + STK_QUAD + QUAD_V0, f0);
        stfs(ctx, sp + STK_QUAD + QUAD_U1, f4); stfs(ctx, sp + STK_QUAD + QUAD_V1, f3);
        setf(ctx, 1, lfs(ctx, CONST_POOL(POOL_F32_0_5)));
        guest_call(ctx, K_Nj_DrawSpriteQuad, sp + STK_QUAD + QUAD_X0);
    }
    guest_call(ctx, K_Nj_End2D);
    guest_call(ctx, K_Gx_ApplyAlphaZState);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TBillboardSprite_DrawBillboard(this) (original: 0x8003385C, 110 ins): unless the split screen
 * is active: fog off, builds the billboard quad (drwa_billboard_verts), faces the camera
 * (drwa_billboard_setup), sets the TEV / tex-gen 2 state and draws the 4 vertices
 * (0x80391C84(sp+0x14, 4), 0x80391C64()), pops the matrix and turns fog on.
 * Host-side effect: draws. */
void port_TBillboardSprite_DrawBillboard(CPUState* ctx) {
    enum { FRAME = 0x80 };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    if (guest_call(ctx, K_SplitScreen_IsActive) == 0) {
        guest_call(ctx, K_Fog_Disable);
        /* the quad, then the matrix and texture state */
        drwa_billboard_verts(ctx, self, sp);
        drwa_billboard_setup(ctx, self, sp);
        /* draw the 4 vertices, then restore */
        guest_call(ctx, K_Gx_SetupTevAndTex2);
        guest_call(ctx, NJ_FN_EMIT_2D_UV, sp + STK_BB_VERT0, 4);
        guest_call(ctx, NJ_FN_2D_UV_END);
        guest_call(ctx, PSO3_Stub_Return0_Thunk_800315F8);
        guest_call(ctx, K_Nj_PopMatrix);
        guest_call(ctx, K_Fog_Enable);
    }
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TBillboardSprite_DrawBillboardIndirect(this) (original: 0x80033A14, 116 ins): as
 * DrawBillboard, but dispatches effect slot 0x1f (0x801B3D48(0x1f, 0, 1)) before the TEV set-up and
 * disables the indirect state afterwards (0x801B3D00(1)).  Host-side effect: draws. */
void port_TBillboardSprite_DrawBillboardIndirect(CPUState* ctx) {
    enum { FRAME = 0x80 };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    if (guest_call(ctx, K_SplitScreen_IsActive) == 0) {
        guest_call(ctx, K_Fog_Disable);
        /* the quad, then the matrix and texture state */
        drwa_billboard_verts(ctx, self, sp);
        drwa_billboard_setup(ctx, self, sp);
        guest_call(ctx, PSO3_EffSlot_Dispatch_Thunk_801B3D48, BB_EFFECT_SLOT_INDIRECT, 0, 1);
        guest_call(ctx, K_Gx_SetupTevAndTex2);
        guest_call(ctx, NJ_FN_EMIT_2D_UV, sp + STK_BB_VERT0, 4);
        guest_call(ctx, NJ_FN_2D_UV_END);
        guest_call(ctx, PSO3_Stub_Return0_Thunk_800315F8);
        guest_call(ctx, PSO3_Gx_DisableIndirect_801B3D00, 1);
        guest_call(ctx, K_Nj_PopMatrix);
        guest_call(ctx, K_Fog_Enable);
    }
    port_frame_leave(ctx, FRAME);
}

/* pool floats of SetupMaterialColor: 1.0 and 255.0 (byte to unit scale); 0.0 is POOL_F32_0_B */
enum { POOL_F32_1_B = -0x7a8c, POOL_F32_255 = -0x7a7c };

/* stack of SetupMaterialColor: the constant material (a, r, g, b floats), the spilled colour word (mode != 0 / mode == 0) and the int-to-double slots */
enum { STK_MAT = 0x10, MAT_A = 0, MAT_R = 4, MAT_G = 8, MAT_B = 0xC, STK_MAT_COLOR_SPILL = 0x0C, STK_MAT_COLOR_SPILL_0 = 0x08,
       STK_MAT_INT_0 = 0x20, STK_MAT_INT_1 = 0x28, STK_MAT_INT_2 = 0x30 };

/* PSO3_TBillboardSprite_SetupMaterialColor(this, mode) (original: 0x80033BE4, 81 ins): sets the
 * constant material from the colour word at +0x90.  mode != 0: calls 0x8038AFC8(1, 4, 1, 0) and the
 * material (sp+0x10) = (pool -0x7a94, -(1 - r/255-ish), -(1 - g/..), -(1 - b/..)) where r, g, b are
 * the colour bytes 1..3 divided by pool(-0x7a7c) and subtracted from pool(-0x7a8c).  mode == 0:
 * 0x8038AFC8(1, 4, 5, 0) and the material is (-(pool(-0x7a8c) - a/..), pool, pool, pool) with a the
 * colour's byte 0.  Then Nj_SetConstantMaterial(sp+0x10). */
void port_TBillboardSprite_SetupMaterialColor(CPUState* ctx) {
    enum { FRAME = 0x40 };
    const u32 self = ctx->gpr[3], mode = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, FRAME);
    /* mode != 0: material = (0, -(1 - r/255), -(1 - g/255), -(1 - b/255)) */
    if (mode != 0) {
        guest_call(ctx, 0x8038AFC8u, 1, 4, 1, 0);
        /* spill the colour word to the stack to read its bytes (big-endian: a, r, g, b) */
        g_w32(ctx, sp + STK_MAT_COLOR_SPILL, g_u32(ctx, self + BB_COLOR));
        const f64 f6 = lfs(ctx, CONST_POOL(POOL_F32_0_B));
        const f64 f4 = lfd(ctx, F64_INT_BIAS);
        const u32 b1 = g_u8(ctx, sp + STK_MAT_COLOR_SPILL + 1), b2 = g_u8(ctx, sp + STK_MAT_COLOR_SPILL + 2), b3 = g_u8(ctx, sp + STK_MAT_COLOR_SPILL + 3);
        g_w32(ctx, sp + STK_MAT_INT_0 + S2D_LO, b1);
        g_w32(ctx, sp + STK_MAT_INT_1 + S2D_LO, b2);
        g_w32(ctx, sp + STK_MAT_INT_0 + S2D_HI, F64_INT_BIAS_HI);
        const f64 f3 = lfs(ctx, CONST_POOL(POOL_F32_255));
        f64 f0 = fsubs(lfd(ctx, sp + STK_MAT_INT_0 + S2D_HI), f4);
        const f64 f5 = lfs(ctx, CONST_POOL(POOL_F32_1_B));
        g_w32(ctx, sp + STK_MAT_INT_1 + S2D_HI, F64_INT_BIAS_HI);
        f64 f1 = lfd(ctx, sp + STK_MAT_INT_1 + S2D_HI);
        f64 f2 = fdivs(f0, f3);
        g_w32(ctx, sp + STK_MAT_INT_2 + S2D_LO, b3);
        g_w32(ctx, sp + STK_MAT_INT_2 + S2D_HI, F64_INT_BIAS_HI);
        f0 = lfd(ctx, sp + STK_MAT_INT_2 + S2D_HI);
        stfs(ctx, sp + STK_MAT + MAT_A, f6);
        f1 = fsubs(f1, f4);
        f0 = fsubs(f0, f4);
        f2 = fsubs(f5, f2);
        f1 = fdivs(f1, f3);
        f0 = fdivs(f0, f3);
        f1 = fsubs(f5, f1);
        f0 = fsubs(f5, f0);
        stfs(ctx, sp + STK_MAT + MAT_R, -f2);
        stfs(ctx, sp + STK_MAT + MAT_G, -f1);
        stfs(ctx, sp + STK_MAT + MAT_B, -f0);
    } else {
        /* mode == 0: material = (-(1 - a/255), 0, 0, 0) */
        guest_call(ctx, 0x8038AFC8u, 1, 4, 5, 0);
        const u32 c = g_u32(ctx, self + BB_COLOR);
        const f64 f0 = lfs(ctx, CONST_POOL(POOL_F32_0_B));
        g_w32(ctx, sp + STK_MAT_COLOR_SPILL_0, c);
        const f64 f3 = lfd(ctx, F64_INT_BIAS);
        const u32 b0 = g_u8(ctx, sp + STK_MAT_COLOR_SPILL_0);
        g_w32(ctx, sp + STK_MAT_INT_2 + S2D_HI, F64_INT_BIAS_HI);
        const f64 f1 = lfs(ctx, CONST_POOL(POOL_F32_255));
        g_w32(ctx, sp + STK_MAT_INT_2 + S2D_LO, b0);
        const f64 f4 = lfs(ctx, CONST_POOL(POOL_F32_1_B));
        f64 f2 = lfd(ctx, sp + STK_MAT_INT_2 + S2D_HI);
        stfs(ctx, sp + STK_MAT + MAT_R, f0);
        f2 = fsubs(f2, f3);
        stfs(ctx, sp + STK_MAT + MAT_G, f0);
        const f64 q = fdivs(f2, f1);
        stfs(ctx, sp + STK_MAT + MAT_B, f0);
        stfs(ctx, sp + STK_MAT + MAT_A, -fsubs(f4, q));
    }
    /* apply the constant material built above */
    guest_call(ctx, K_Nj_SetConstantMaterial, sp + STK_MAT);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TBillboardSprite_Dtor(this, flags) (original: 0x80033D28, 24 ins): vtable 0x80436208,
 * clears +0x20, base destructor, OperatorDelete when (s16)flags > 0.  Returns this. */
void port_TBillboardSprite_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    if (self != 0) {
        /* this class vtable, the cleared word, then the base destructor and the optional free */
        g_w32(ctx, self + BB_VTABLE, VT_TBILLBOARDSPRITE);
        g_w32(ctx, self + BB_CLEARED, 0);
        guest_call(ctx, K_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_TBillboardSprite_OperatorDelete, self);
    }
    ctx->gpr[3] = self;
}

/* PSO3_TBillboardSprite_OperatorDelete(p) (original: 0x80033EC4, 17 ins): returns the object to its
 * heap: the heap at SMALL_DATA(-0x5cc0) when the byte at +0xac is non-zero, else the one at SMALL_DATA(-0x58ac)
 * (Heap_FreeTo(heap, p)); nothing for null. */
void port_TBillboardSprite_OperatorDelete(CPUState* ctx) {
    const u32 p = ctx->gpr[3];
    if (p == 0) return;
    if (g_u8(ctx, p + BB_ALT_HEAP) != 0) guest_call(ctx, K_Heap_FreeTo, g_u32(ctx, G_GAME_PARTICLE_HEAP_ALT), p);
    else guest_call(ctx, K_Heap_FreeTo, g_u32(ctx, G_GAME_PARTICLE_HEAP), p);
}

/* PSO3_Disc_DrawErrorSprite(tex) (original: 0x8004C290, 37 ins): builds a 4-corner + 2-size quad in
 * the frame from six float constants, selects the disc-error texture list and draws one 2D sprite
 * with texture `tex` and colour -1.  Draws. */
void port_Disc_DrawErrorSprite(CPUState* ctx) {
    enum { FRAME = 0x30 };
    const u32 tex = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    /* the quad: screen corners (128, 48)-(512, 432), UVs 0..1 */
    const f64 f1 = pl(ctx, DISCERR_UV0), f0 = pl(ctx, DISCERR_UV1);
    stfs(ctx, sp + STK_QUAD + QUAD_X0, pl(ctx, DISCERR_X0));
    stfs(ctx, sp + STK_QUAD + QUAD_Y0, pl(ctx, DISCERR_Y0));
    stfs(ctx, sp + STK_QUAD + QUAD_X1, pl(ctx, DISCERR_X1));
    stfs(ctx, sp + STK_QUAD + QUAD_Y1, pl(ctx, DISCERR_Y1));
    stfs(ctx, sp + STK_QUAD + QUAD_U0, f1);
    stfs(ctx, sp + STK_QUAD + QUAD_V0, f1);
    stfs(ctx, sp + STK_QUAD + QUAD_U1, f0);
    stfs(ctx, sp + STK_QUAD + QUAD_V1, f0);
    /* draw it with the disc-error texture list: 2D mode, one sprite at scale 0.5, 2D off */
    guest_call(ctx, K_Nj_SetTexList, DISC_ERROR_TEXLIST);
    guest_call(ctx, K_Nj_Begin2D, 0);
    guest_call(ctx, K_Nj_SetSpriteTexAndColor, tex, 0xFFFFFFFFu);
    setf(ctx, 1, pl(ctx, DISCERR_SCALE));
    guest_call(ctx, K_Nj_DrawSpriteQuad, sp + STK_QUAD);
    guest_call(ctx, K_Nj_End2D);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TQuadSpriteBase_Dtor(this, flags) (original: 0x800FD9F8, 31 ins): vtable 0x80452460, deletes and
 * clears the arrays at +0x20 and +0x1C, TObject_Dtor(this, 0), frees when (s16)flags > 0.  Returns this. */
void port_TQuadSpriteBase_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    if (self != 0) {
        g_w32(ctx, self + QSB_VTABLE, VT_TQUADSPRITEBASE);
        /* free and clear the tail array, then the list array */
        guest_call(ctx, K_OperatorDelete, g_u32(ctx, self + QSB_TAILS));
        g_w32(ctx, self + QSB_TAILS, 0);
        guest_call(ctx, K_OperatorDelete, g_u32(ctx, self + QSB_LISTS));
        g_w32(ctx, self + QSB_LISTS, 0);
        guest_call(ctx, K_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, K_Heap_Free, self);
    }
    ctx->gpr[3] = self;
}

/* PSO3_TQuadSpriteCol_Render(this) (original: 0x800FDAE0, 169 ins): see quad_sprite_render, variant Col. */
void port_TQuadSpriteCol_Render(CPUState* ctx) { quad_sprite_render(ctx, QS_COL); }

/* PSO3_TQuadSpriteCol_Dtor(this, flags) (original: 0x800FDD84, 22 ins). */
void port_TQuadSpriteCol_Dtor(CPUState* ctx) { quad_dtor(ctx, QS_VT_COL); }

/* PSO3_TQuadSpriteCol_Ctor(this) (original: 0x800FDDDC, 17 ins): +0 = r13-0x7A40. */
void port_TQuadSpriteCol_Ctor(CPUState* ctx) { quad_ctor(ctx, QS_VT_COL, -0x7a40); }

/* PSO3_TQuadSpriteNormal_Render(this) (original: 0x800FE088, 169 ins): see quad_sprite_render. */
void port_TQuadSpriteNormal_Render(CPUState* ctx) { quad_sprite_render(ctx, QS_NORMAL); }

/* PSO3_TQuadSpriteNormal_Dtor(this, flags) (original: 0x800FE32C, 22 ins). */
void port_TQuadSpriteNormal_Dtor(CPUState* ctx) { quad_dtor(ctx, QS_VT_NORMAL); }

/* PSO3_TQuadSpriteNormal_Ctor(this) (original: 0x800FE384, 17 ins): +0 = r13-0x7A30. */
void port_TQuadSpriteNormal_Ctor(CPUState* ctx) { quad_ctor(ctx, QS_VT_NORMAL, -0x7a30); }

/* PSO3_TQuadSpriteScl_Render(this) (original: 0x800FE3C8, 172 ins): see quad_sprite_render. */
void port_TQuadSpriteScl_Render(CPUState* ctx) { quad_sprite_render(ctx, QS_SCL); }

/* PSO3_TQuadSpriteScl_Dtor(this, flags) (original: 0x800FE678, 22 ins). */
void port_TQuadSpriteScl_Dtor(CPUState* ctx) { quad_dtor(ctx, QS_VT_SCL); }

/* PSO3_TQuadSpriteScl_Ctor(this) (original: 0x800FE6D0, 17 ins): +0 = r13-0x7A28. */
void port_TQuadSpriteScl_Ctor(CPUState* ctx) { quad_ctor(ctx, QS_VT_SCL, -0x7a28); }

/* PSO3_TQuadSpriteSclCol_Dtor(this, flags) (original: 0x800FE9D0, 22 ins). */
void port_TQuadSpriteSclCol_Dtor(CPUState* ctx) { quad_dtor(ctx, QS_VT_SCLCOL); }

/* PSO3_TQuadSpriteSclColRot_Dtor(this, flags) (original: 0x800FEDF8, 22 ins). */
void port_TQuadSpriteSclColRot_Dtor(CPUState* ctx) { quad_dtor(ctx, QS_VT_SCLCOLROT); }

/* PSO3_TQuadSpriteSclColRot_Ctor(this) (original: 0x800FEE50, 17 ins): +0 = r13-0x7A18. */
void port_TQuadSpriteSclColRot_Ctor(CPUState* ctx) { quad_ctor(ctx, QS_VT_SCLCOLROT, -0x7a18); }

/* PSO3_Sprite_DrawUVFlip(sprite, -, flags) (original: 0x800FBA28): the sprite's texture (+0x18 the
 * list, +0x1C -> its rectangle record: s16 x, y, w, h and +0x10 the texture number) as a textured 2D
 * quad at the sprite's position (+0 x, +4 y, +8 z): x +- (x0 = scale * rx - w), y +- (scale * ry -
 * h), scale = the float at r2-0x6818; UVs (0, 1) flipped in U with flag 4, in V with flag 8;
 * colour 0xFF000000; drawn with Nj_Draw2DUV(vertices, 4, blend 1) */
void port_Sprite_DrawUVFlip(CPUState* ctx) {
    const u32 spr = ctx->gpr[3], flags = ctx->gpr[5];
    const u32 f = port_frame_enter(ctx, 0x90);
    u32 s[2];
    stmw(ctx, f + 0x88, 30, s);
    ctx->gpr[31] = spr; ctx->gpr[30] = flags;
    /* the sprite texture list and texture number (from its rect record) */
    guest_call(ctx, PSO3_Nj_SetTexList, mem_read32(ctx, spr + SPR_TEXLIST));
    guest_call(ctx, PSO3_Nj_SetTextureNum, (u32)(s32)(s16)mem_read16(ctx, mem_read32(ctx, spr + SPR_RECT) + SPRREC_TEXNUM));
    /* UV 0.01..0.99, swapped in U / V by the flip flags */
    const f32 c0 = pool(ctx, SPRFLIP_POOL_UV0), c1 = pool(ctx, SPRFLIP_POOL_UV1);
    f32 u0 = c0, v0 = c0, u1 = c1, v1 = c1;
    if (flags & SPRFLIP_FLIP_U) { u0 = c1; u1 = c0; }
    if (flags & SPRFLIP_FLIP_V) { v0 = c1; v1 = c0; }
    /* the rect record as floats, scaled by 0.5, gives the quad centre (position + scaled x, y) and half size */
    const u32 r = mem_read32(ctx, spr + SPR_RECT);
    const f32 ra = s16_single(ctx, f + 0x68, (s16)mem_read16(ctx, r + SPRREC_X)), rb = s16_single(ctx, f + 0x70, (s16)mem_read16(ctx, r + SPRREC_Y));
    const f32 rc = s16_single(ctx, f + 0x78, (s16)mem_read16(ctx, r + SPRREC_W)), rd_ = s16_single(ctx, f + 0x80, (s16)mem_read16(ctx, r + SPRREC_H));
    const f32 sc = pool(ctx, SPRFLIP_POOL_SCALE);
    const f32 sa = fm(sc, ra), sb = fm(sc, rb);
    const f32 cx = fa(g_f32(ctx, spr + SPR_POS + VEC_X), sa), cy = fa(g_f32(ctx, spr + SPR_POS + VEC_Y), sb);
    const f32 hx = fs(sa, rc), hy = fs(sb, rd_);
    const f32 x0 = fs(cx, hx), x1 = fa(cx, hx), y0 = fs(cy, hy), y1 = fa(cy, hy);
    const f32 z = g_f32(ctx, spr + SPR_POS + VEC_Z);
    /* the four vertices, a triangle strip (z = the sprite z, colour black) */
    const f32 vx[4] = {x0, x0, x1, x1}, vy[4] = {y0, y1, y0, y1};
    const f32 vu[4] = {u0, u0, u1, u1}, vv[4] = {v0, v1, v0, v1};
    for (u32 k = 0; k < 4; k++) {
        const u32 v = f + STK_UVFLIP_VERT + k * VERT_SIZE;
        st_f32(ctx, v + VERT_X, vx[k]); st_f32(ctx, v + VERT_Y, vy[k]); st_f32(ctx, v + VERT_Z, z);
        st_f32(ctx, v + VERT_U, vu[k]); st_f32(ctx, v + VERT_V, vv[k]);
        mem_write32(ctx, v + VERT_COLOR, SPRFLIP_COLOR_BLACK);
    }
    /* draw: blend mode 1 */
    guest_call(ctx, NJ_FN_DRAW_2D_UV, f + 8, 4, 1);
    lmw(ctx, 30, s);
    port_frame_leave(ctx, 0x90);
}

/* PSO3_WinIcon_DrawSprite(window, pos {x, y}, icon, colour, f1 z) (original: 0x8016067C): icon
 * 0x35 (low byte) is none. Else a 2D sprite from the icon texture list (GAME_WINICON_TEXLIST,
 * texture 1 with the colour): the quad pos + the pool offset .. pos + offset + the icon's size
 * (Table_GetRecord8D: {w, h}) - u / v = size x and (offset + size) x the pool scale - clipped and
 * scaled to the window (TGaugeBar_ClipAndScaleRect) and drawn at depth z when anything is left */
void port_WinIcon_DrawSprite(CPUState* ctx) {
    const u32 win = ctx->gpr[3], pos = ctx->gpr[4], icon = ctx->gpr[5], colour = ctx->gpr[6];
    const f64 z = ctx->fpr[1];
    const u32 f = port_frame_enter(ctx, 0x50);
    port_save_fpr(ctx, f + 0x40, 31);
    const f64 s31f = ctx->fpr[31];
    u32 s[4];
    stmw(ctx, f + 0x30, 28, s);
    ctx->gpr[30] = icon; ctx->fpr[31] = z; ctx->gpr[28] = win; ctx->gpr[29] = pos; ctx->gpr[31] = colour;
    ctx->gpr[0] = icon & 0xFF;
    /* icon "none" draws nothing */
    if ((icon & 0xFF) != WINICON_NONE) {
        guest_call(ctx, PSO3_Nj_Begin2D, 1);
        guest_call(ctx, PSO3_Nj_SetTexList, mem_read32(ctx, GAME_WINICON_TEXLIST));
        guest_call(ctx, PSO3_Nj_SetSpriteTexAndColor, 1, colour);
        /* the quad: pos + 18.0 .. pos + 18.0 + the icon size (w, h); UVs = size x 1/256 */
        const u32 rec = guest_call(ctx, PSO3_Table_GetRecord8D, icon);
        const f32 off = pool(ctx, WINICON_POOL_OFFSET), sc = pool(ctx, WINICON_POOL_TEXEL);
        const f32 x = g_f32(ctx, pos), y = g_f32(ctx, pos + VEC_Y), w = g_f32(ctx, rec), h = g_f32(ctx, rec + VEC_Y);
        st_f32(ctx, f + STK_QUAD + QUAD_X0, x); st_f32(ctx, f + STK_QUAD + QUAD_Y0, y);
        st_f32(ctx, f + STK_QUAD + QUAD_X1, fa(off, x)); st_f32(ctx, f + STK_QUAD + QUAD_Y1, fa(off, y));
        st_f32(ctx, f + STK_QUAD + QUAD_U0, fm(w, sc)); st_f32(ctx, f + STK_QUAD + QUAD_U1, fm(fa(off, w), sc));
        st_f32(ctx, f + STK_QUAD + QUAD_V0, fm(h, sc)); st_f32(ctx, f + STK_QUAD + QUAD_V1, fm(fa(off, h), sc));
        /* clip to the window; draw at depth z when anything is left */
        if (guest_call(ctx, PSO3_TGaugeBar_ClipAndScaleRect, win, f + STK_QUAD) != 0) {
            ctx->fpr[1] = z;                                            /* fmr: ps0 only */
            guest_call(ctx, PSO3_Nj_DrawSpriteQuad, f + STK_QUAD);
        }
        guest_call(ctx, PSO3_Nj_End2D);
    }
    ctx->ps1[31] = g_f32(ctx, f + 0x4C); ctx->fpr[31] = s31f;
    lmw(ctx, 28, s);
    port_frame_leave(ctx, 0x50);
}

/* ---- the card sprite ---- */

/* PSO3_TCardModTex_DrawCardSprite(pos, colour, card, flags, blend, project, &w_out, &h_out,
 * [stack] state, second_pass, given_size; f1 w, f2 h) (original: 0x80226418) -> 1, or 0 when no
 * corner is on screen. *w_out / *h_out start at the pool's 0. The card's sprite (texture list,
 * texture number, UV rectangle u0 +0x34 / u1 +0x2C, v0 +0x30 / v1 +0x28, size w +0x24 / h +0x20 and
 * the colour band +0x18 in the frame) comes from BattleRes_GetSpriteUV (card id through the
 * int -> float -> int round trip); `given_size` takes f1 / f2 as the size, else they scale it. Card
 * ids 1-9 with a colour band < 4 (or no texture list) first draw their overlay: the table
 * GAME_CARD_OVERLAYS (12 bytes per id: card, base frame or -1, frame count) gives a card and frame
 * ((flags & 0x07FFFFFF) - 1) mod count + base (the flag high bits kept), drawn by a recursive call
 * with the size found here; a colour band < 4 then tints the colour (Color_Modulate with band << 30 |
 * 0x0FFFFFFF) and forces blend 1. Flag 0x10000000 centres the quad (x -= w / 2 the fused way: fnmsubs);
 * ids outside 4-9 shrink the UVs by the pool's inset; flag 0x20000000 swaps the UV layout. With
 * `project` the corners go through the current matrix (z kept). Drawn only if a corner is inside the
 * pool's screen box (NaN counts as inside): with a draw state the texture is set up only when it
 * changed (CardDraw_EndState, Nj_2DTexturedBegin(blend), the state's +0 / +4 / +8 / +0xC / +0x10;
 * flag 0x08000000 = the alternative blend) and the quad emitted (Nj_Emit2DProjectedUV); without one
 * it is drawn as a strip (Nj_Draw2DStripTextured), the blend restored after flag 0x08000000. The
 * two PSO3_Stub_Nop_BZ calls bracket it. `second_pass` asks BattleRes_GetSpriteUV once more (mode 1). */
void port_TCardModTex_DrawCardSprite(CPUState* ctx) {
    enum { STK_CARD_SAVE_F31 = 0x100, STK_CARD_SAVE_F30 = 0xF0, STK_CARD_SAVE_GPRS = 0xC4, STK_CARD_SAVE_F31_PS1 = 0x10C, STK_CARD_SAVE_F30_PS1 = 0xFC,
           STK_CARD_FCTIW_HI = 0xA8, STK_CARD_FCTIW_LO = 0xAC, STK_CARD_FCTIW_OUT_HI = 0xB0, STK_CARD_FCTIW_OUT_LO = 0xB4 };
    const u32 pos = ctx->gpr[3], card = ctx->gpr[5], flags = ctx->gpr[6], project = ctx->gpr[8];
    u32 colour = ctx->gpr[4], blend = ctx->gpr[7];
    const u32 wout = ctx->gpr[9], hout = ctx->gpr[10];
    const u32 caller = ctx->gpr[1];
    const u32 st = mem_read32(ctx, caller + STK_ARG9), pass2 = mem_read32(ctx, caller + STK_ARG10), given = mem_read32(ctx, caller + STK_ARG11);
    const f64 sw = ctx->fpr[1], sh = ctx->fpr[2];
    const u32 f = port_frame_enter(ctx, 0x110);
    port_save_fpr(ctx, f + STK_CARD_SAVE_F31, 31); port_save_fpr(ctx, f + STK_CARD_SAVE_F30, 30);
    const f64 s30 = ctx->fpr[30], s31 = ctx->fpr[31];
    u32 s[11];
    stmw(ctx, f + STK_CARD_SAVE_GPRS, 21, s);
    ctx->gpr[27] = wout; ctx->gpr[28] = hout; ctx->gpr[29] = st; ctx->gpr[30] = pass2; ctx->gpr[31] = given;
    ctx->gpr[21] = pos; ctx->gpr[22] = colour; ctx->gpr[23] = card; ctx->gpr[24] = flags; ctx->gpr[25] = blend; ctx->gpr[26] = project;
    ctx->fpr[30] = sw; ctx->fpr[31] = sh;                               /* fmr: ps0 only */
    /* the out sizes start at 0.0 */
    const u32 zero = mem_read32(ctx, GUEST_R2 - CARD_POOL_ZERO);
    if (wout) mem_write32(ctx, wout, zero);
    if (hout) mem_write32(ctx, hout, zero);
    /* work on a copy of the position */
    guest_call(ctx, PSO3_Vec3_Copy, f + STK_CARD_POS + VEC_X, pos);
    /* the card sprite: texture list, texture number, UVs and size (GetSpriteUV, with its stack arguments at f + 8..0x10) */
    /* the card id as a float and back (fctiwz) - the frame words the original leaves */
    mem_write32(ctx, f + STK_CARD_FCTIW_HI, 0x43300000u); mem_write32(ctx, f + STK_CARD_FCTIW_LO, card ^ 0x80000000u);
    u64 iv = 0;
    if (!ppc_fctiw(ctx, (f64)(f32)(f64)(s32)card, true, &iv)) port_branch("RenderDraw: float conversion refused");
    mem_write32(ctx, f + STK_CARD_FCTIW_OUT_HI, (u32)(iv >> 32)); mem_write32(ctx, f + STK_CARD_FCTIW_OUT_LO, (u32)iv);
    mem_write32(ctx, f + STK_ARG9, f + STK_CARD_H); mem_write32(ctx, f + STK_ARG10, 0); mem_write32(ctx, f + STK_ARG11, f + STK_CARD_BAND);
    const u32 tl = guest_call(ctx, PSO3_BattleRes_GetSpriteUV, (u32)iv, flags, f + STK_CARD_TEXIDX, f + STK_CARD_U0, f + STK_CARD_V0, f + STK_CARD_U1, f + STK_CARD_V1, f + STK_CARD_W);
    ctx->gpr[31] = tl;
    if (given) { st_f32(ctx, f + STK_CARD_W, (f32)sw); st_f32(ctx, f + STK_CARD_H, (f32)sh); }
    else { st_f32(ctx, f + STK_CARD_W, fm(g_f32(ctx, f + STK_CARD_W), sw)); st_f32(ctx, f + STK_CARD_H, fm(g_f32(ctx, f + STK_CARD_H), sh)); }
    /* cards 1-9 without a texture (or with a colour band < 4): draw their overlay card first, and tint */
    if ((s32)card > 0 && (s32)card <= 9 && (tl == 0 || mem_read32(ctx, f + STK_CARD_BAND) < 4)) {
        const u32 e = GAME_CARD_OVERLAYS + card * CARDOVL_SIZE;
        const s32 ocard = (s32)mem_read32(ctx, e + CARDOVL_CARD), cnt = (s32)mem_read32(ctx, e + CARDOVL_COUNT);
        s32 frame = (s32)mem_read32(ctx, e + CARDOVL_FRAME);
        const s32 low = (s32)(flags & CARDID_MASK);
        if (frame >= 0) { const s32 k = low - 1; frame += k - port_div(k, cnt) * cnt; }
        if (low > 0 && !((s32)card == ocard && low == frame)) {
            u32 oflags, keep = 0;
            if (frame < 0) oflags = flags;
            else { oflags = (u32)frame | (flags & CARDID_HIGH_MASK); keep = 1; }
            if (ocard >= 0) {
                mem_write32(ctx, f + STK_ARG9, st); mem_write32(ctx, f + STK_ARG10, keep); mem_write32(ctx, f + STK_ARG11, 1);
                set_both(ctx, 1, g_f32(ctx, f + STK_CARD_W)); set_both(ctx, 2, g_f32(ctx, f + STK_CARD_H));
                guest_call(ctx, PSO3_TCardModTex_DrawCardSprite, pos, colour, (u32)ocard, oflags, blend, project, 0, 0);
            }
        }
        const u32 band = mem_read32(ctx, f + STK_CARD_BAND);
        if (band < 4) {
            blend = 1; ctx->gpr[25] = 1;
            colour = guest_call(ctx, PSO3_Color_Modulate, (band << 30) | 0x0FFFFFFFu, colour);
            ctx->gpr[22] = colour;
        }
    }
    /* report the size, then centre the quad when asked */
    if (wout) mem_write32(ctx, wout, mem_read32(ctx, f + STK_CARD_W));
    if (hout) mem_write32(ctx, hout, mem_read32(ctx, f + STK_CARD_H));
    if (flags & CARDID_CENTER) {
        const f64 half = (f64)pool(ctx, CARD_POOL_HALF);
        f64 r = 0;
        if (ppc_fma(ctx, half, (f64)g_f32(ctx, f + STK_CARD_W), (f64)g_f32(ctx, f + STK_CARD_POS + VEC_X), true, true, true, &r)) st_f32(ctx, f + STK_CARD_POS + VEC_X, (f32)r);
        if (ppc_fma(ctx, half, (f64)g_f32(ctx, f + STK_CARD_H), (f64)g_f32(ctx, f + STK_CARD_POS + VEC_Y), true, true, true, &r)) st_f32(ctx, f + STK_CARD_POS + VEC_Y, (f32)r);
    }
    /* Caelum: the large-portrait tiles (kind 3, story_char.h sc_portrait_tile) are drawn without the inset, so the 2x2
     * picture has no seams (each tile lost a texel at every edge). */
    if (((s32)card < 4 || (s32)card > 9) && !(card == 3 && (flags & CARDID_MASK) && sc_portrait_tile((flags & CARDID_MASK) - 1u))) {
        const f32 d = pool(ctx, CARD_POOL_UV_INSET);
        st_f32(ctx, f + STK_CARD_U0, fa(g_f32(ctx, f + STK_CARD_U0), d));
        st_f32(ctx, f + STK_CARD_U1, fs(g_f32(ctx, f + STK_CARD_U1), d));
        st_f32(ctx, f + STK_CARD_V0, fa(g_f32(ctx, f + STK_CARD_V0), d));
        st_f32(ctx, f + STK_CARD_V1, fs(g_f32(ctx, f + STK_CARD_V1), d));
    }
    {
        const u32 x = mem_read32(ctx, f + STK_CARD_POS + VEC_X), y = mem_read32(ctx, f + STK_CARD_POS + VEC_Y), z = mem_read32(ctx, f + STK_CARD_POS + VEC_Z);
        union { f32 v; u32 u; } yh = { fa(g_f32(ctx, f + STK_CARD_POS + VEC_Y), g_f32(ctx, f + STK_CARD_H)) }, xw = { fa(g_f32(ctx, f + STK_CARD_POS + VEC_X), g_f32(ctx, f + STK_CARD_W)) };
        const u32 a = mem_read32(ctx, f + STK_CARD_U0), b = mem_read32(ctx, f + STK_CARD_U1), c = mem_read32(ctx, f + STK_CARD_V0), dd = mem_read32(ctx, f + STK_CARD_V1);
        /* u, v per corner: normal {a c}, {a dd}, {b c}, {b dd}; swapped {a dd}, {b dd}, {a c}, {b c} */
        const bool swap = (flags & CARDID_SWAP_UV) != 0;
        const u32 vx[4] = {x, x, xw.u, xw.u}, vy[4] = {y, yh.u, y, yh.u};
        const u32 nu[4] = {a, a, b, b}, nv[4] = {c, dd, c, dd};
        const u32 su[4] = {a, b, a, b}, sv[4] = {dd, dd, c, c};
        for (u32 k = 0; k < 4; k++) {
            const u32 v = f + STK_CARD_VERT + k * VERT_SIZE;
            mem_write32(ctx, v + VERT_X, vx[k]); mem_write32(ctx, v + VERT_Y, vy[k]); mem_write32(ctx, v + VERT_Z, z);
            mem_write32(ctx, v + VERT_U, swap ? su[k] : nu[k]); mem_write32(ctx, v + VERT_V, swap ? sv[k] : nv[k]);
            mem_write32(ctx, v + VERT_COLOR, colour);
        }
    }
    /* with `project`, the corners go through the current matrix (z kept) */
    if (project) {
        for (u32 k = 0; k < 4; k++) {
            const u32 v = f + STK_CARD_VERT + k * VERT_SIZE;
            ctx->gpr[26] = k; ctx->gpr[21] = k * VERT_SIZE; ctx->gpr[22] = v;
            guest_call(ctx, PSO3_Nj_CalcPoint, 0, v, v);
            mem_write32(ctx, v + VERT_Z, mem_read32(ctx, f + STK_CARD_POS + VEC_Z));
        }
        ctx->gpr[26] = 4; ctx->gpr[21] = 0x60;
    }
    /* draw only when a corner is on screen */
    bool visible = false;
    {
        const f64 lo = (f64)pool(ctx, CARD_POOL_SCREEN_MIN), hx = (f64)pool(ctx, CARD_POOL_SCREEN_MAX_X), hy = (f64)pool(ctx, CARD_POOL_SCREEN_MAX_Y);
        /* widescreen (2026-10-29): the test is the 4:3 picture (x -10..650), so the HP bar fill and the player name
         * above a head (play_1029_174730.q4) vanished - glyph by glyph - in the side areas while the bar frame
         * stayed; x is tested against the visible width instead. PSO_WIDE_SPRITE_CULL=0 = original. */
        static int wideOff = -1;
        if (wideOff < 0) { const char* e = getenv("PSO_WIDE_SPRITE_CULL"); wideOff = e && e[0] == '0'; }
        const float wf = wideOff ? 1.f : hostgfx_wide_factor();
        const f64 extra = wf < 1.f && wf > 0.f ? 320.0 / wf - 320.0 : 0.0;   /* wf includes the cull margin */
        for (u32 k = 0; k < 4 && !visible; k++) {
            const u32 v = f + STK_CARD_VERT + k * VERT_SIZE;
            const f64 px = (f64)g_f32(ctx, v), py = (f64)g_f32(ctx, v + VERT_Y);
            if (px < lo - extra || px > hx + extra || py < lo || py > hy) continue;
            visible = true;
        }
    }
    u32 result = 1;
    if (!visible) { result = 0; goto out; }
    /* set the texture up (or reuse the draw state\'s) and emit the quad */
    if (tl) {
        const u32 tex = mem_read32(ctx, mem_read32(ctx, mem_read32(ctx, tl) + mem_read32(ctx, f + STK_CARD_TEXIDX) * 0xC + 8) + 0xC) + 4;
        ctx->gpr[21] = tex;
        const bool cached = st && mem_read32(ctx, st + CDS_ACTIVE) != 0 && mem_read32(ctx, st + CDS_TEX) == tex;
        if (!cached) {
            guest_call(ctx, PSO3_Nj_SetTexList, tl);
            guest_call(ctx, PSO3_Nj_SetTextureNum, mem_read32(ctx, f + STK_CARD_TEXIDX));
            if (st) {
                guest_call(ctx, PSO3_CardDraw_EndState, st);
                mem_write32(ctx, st + CDS_TEXLIST_WORD, mem_read32(ctx, mem_read32(ctx, NJ_TEXLIST_PTR) + 0xC));
                mem_write32(ctx, st + CDS_TEX, tex);
                mem_write32(ctx, st + CDS_ACTIVE, 1);
                guest_call(ctx, PSO3_Stub_Nop_BZ, 0x18000);
                if (flags & CARDID_ALT_BLEND) {
                    guest_call(ctx, PSO3_Nj_ColorBlendingMode, 0, 8);
                    guest_call(ctx, PSO3_Nj_ColorBlendingMode, 1, 0xA);
                    mem_write32(ctx, st + CDS_ALT_BLEND, 1);
                } else mem_write32(ctx, st + CDS_ALT_BLEND, 0);
                mem_write32(ctx, st + CDS_BLEND, blend);
                guest_call(ctx, NJ_FN_2D_TEXTURED_BEGIN, blend);
            }
        }
        if (st) guest_call(ctx, NJ_FN_2D_EMIT_PROJECTED_UV, f + STK_CARD_VERT, 4);
        else {
            const u32 saved = mem_read32(ctx, mem_read32(ctx, NJ_TEXLIST_PTR) + 0xC);
            ctx->gpr[21] = saved;
            guest_call(ctx, PSO3_Stub_Nop_BZ, 0x18000);
            if (flags & CARDID_ALT_BLEND) {
                guest_call(ctx, PSO3_Nj_ColorBlendingMode, 0, 8);
                guest_call(ctx, PSO3_Nj_ColorBlendingMode, 1, 0xA);
                guest_call(ctx, NJ_FN_2D_STRIP_TEXTURED, f + STK_CARD_VERT, 4, blend);
                guest_call(ctx, PSO3_Nj_ColorBlendingMode, 0, 8);
                guest_call(ctx, PSO3_Nj_ColorBlendingMode, 1, 6);
            } else guest_call(ctx, NJ_FN_2D_STRIP_TEXTURED, f + STK_CARD_VERT, 4, blend);
            guest_call(ctx, PSO3_Stub_Nop_BZ, saved & ~0x18000u);
        }
    }
    /* second pass: ask GetSpriteUV once more (mode 1) */
    if (pass2) {
        mem_write32(ctx, f + STK_ARG9, f + STK_CARD_H); mem_write32(ctx, f + STK_ARG10, 1); mem_write32(ctx, f + STK_ARG11, 0);
        guest_call(ctx, PSO3_BattleRes_GetSpriteUV, card, flags, f + STK_CARD_TEXIDX, f + STK_CARD_U0, f + STK_CARD_V0, f + STK_CARD_U1, f + STK_CARD_V1, f + STK_CARD_W);
    }
out:
    ctx->gpr[3] = result;
    ctx->ps1[31] = g_f32(ctx, f + STK_CARD_SAVE_F31_PS1); ctx->fpr[31] = s31;
    ctx->ps1[30] = g_f32(ctx, f + STK_CARD_SAVE_F30_PS1); ctx->fpr[30] = s30;
    lmw(ctx, 21, s);
    port_frame_leave(ctx, 0x110);
}

/* PSO3_QuadSprite_PushInstance(batch, inst) (original: 0x800FD970): append the instance to list
 * (s8) inst +0x28 of the batch: tails (+0x20)[list]->next = inst, tail = inst; +0x24 = 1 (queued) */
void port_QuadSprite_PushInstance(CPUState* ctx) {
    const u32 b = ctx->gpr[3], inst = ctx->gpr[4];
    const u32 off = (u32)((s32)(int8_t)mem_read8(ctx, inst + QSI_LIST) << 2);
    /* link it after the current tail of its list, make it the tail */
    mem_write32(ctx, inst + QSI_NEXT, 0);
    mem_write32(ctx, rd(ctx, rd(ctx, b + QSB_TAILS) + off), inst);
    mem_write32(ctx, rd(ctx, b + QSB_TAILS) + off, inst);
    mem_write32(ctx, b + QSB_QUEUED, 1);
}

/* PSO3_QuadSprite_ResetLists(batch) (original: 0x800FD9A4): every list (config +0xC of them,
 * heads 0x2C bytes apart at +0x1C) emptied, its tail = its head; +0x24 = 0 */
void port_QuadSprite_ResetLists(CPUState* ctx) {
    const u32 b = ctx->gpr[3];
    for (s32 i = 0; i < (s32)rd(ctx, rd(ctx, b + QSB_CONFIG) + QSC_LIST_COUNT); i++) {
        /* empty list i: head 0, tail = the head */
        mem_write32(ctx, rd(ctx, b + QSB_LISTS) + (u32)i * QS_LIST_SIZE, 0);
        mem_write32(ctx, rd(ctx, b + QSB_TAILS) + (u32)i * 4, rd(ctx, b + QSB_LISTS) + (u32)i * QS_LIST_SIZE);
    }
    mem_write32(ctx, b + QSB_QUEUED, 0);
}

/* PSO3_TQuadSpriteSclCol_Render(batch) (original: 0x800FE714): the queued scaled, coloured quad
 * sprites. With any queued: the blend, the projection terms from NJ_VIEW_SCREEN (f29 = d x pool
 * / (pool x w), f28 / f27 the centre), fog off, 2D on, the texture list (config +4) and sprite
 * texture / colour (+8, +0x1C); per list (config +0xC; UVs config +0x10, 16 bytes each) each
 * instance in view (z <= pool r2-0x67B4) drawn as a quad centred on its projected position, half
 * size config +0x14 / +0x18 x its +0x1C / +0x20 (x 1 / -z when projected), colour +0x24; 2D off per
 * list. Then fog on, the lists reset, the default blend. */
void port_TQuadSpriteSclCol_Render(CPUState* ctx) {
    const u32 b = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0xB0);
    f64 sf[5];
    for (u32 r = 31, at = 0xA0; r >= 27; r--, at -= 0x10) { port_save_fpr(ctx, f + at, r); sf[r - 27] = ctx->fpr[r]; }
    u32 s[5];
    stmw(ctx, f + 0x4C, 27, s);
    ctx->gpr[31] = b;
    if (rd(ctx, b + QSB_QUEUED) != 0) {
        /* blend from the config flags; view projection terms from the screen record */
        quad_blend(ctx, rd(ctx, rd(ctx, b + QSB_CONFIG)));
        const u32 v = NJ_VIEW_SCREEN;
        R_LFS(1, GUEST_R2 - SCLCOL_F32_480); R_LFS(0, v + VSCR_WIDTH); R_LFS(30, v + VSCR_DISTANCE); R_FMULS(0, 1, 0);
        R_LFS(28, v + VSCR_CENTRE_X); R_LFS(27, v + VSCR_CENTRE_Y); R_FDIVS(0, 1, 0); R_FMULS(29, 30, 0);
        /* fog off, 2D mode, the batch texture list, sprite texture and colour */
        guest_call(ctx, PSO3_Fog_Disable);
        guest_call(ctx, PSO3_Nj_Begin2D, 1);
        guest_call(ctx, PSO3_Nj_SetTexList, rd(ctx, rd(ctx, b + QSB_CONFIG) + QSC_TEXLIST));
        guest_call(ctx, PSO3_Nj_SetSpriteTexAndColor, rd(ctx, rd(ctx, b + QSB_CONFIG) + QSC_SPRITE_TEX), rd(ctx, rd(ctx, b + QSB_CONFIG) + QSC_COLOR));
        R_LFS(31, GUEST_R2 - SCLCOL_NEAR_LIMIT);
        ctx->gpr[28] = 0; ctx->gpr[30] = 0; ctx->gpr[29] = 0;
        for (u32 i = 0; (s32)i < (s32)rd(ctx, rd(ctx, b + QSB_CONFIG) + QSC_LIST_COUNT); ) {
            /* per list: its UV rect (config) and its chain of queued instances */
            const u32 uv = rd(ctx, rd(ctx, b + QSB_CONFIG) + QSC_UVS) + i * 0x10;
            u32 n = rd(ctx, rd(ctx, b + QSB_LISTS) + i * QS_LIST_SIZE);
            ctx->gpr[27] = n;
            for (u32 k = 0; k < 4; k++) { R_LFS(0, uv + 4 * k); R_STFS(0, f + STK_QS_QUAD + QUAD_U0 + 4 * k); }
            for (; n; n = rd(ctx, n), ctx->gpr[27] = n) {
                /* view-space position; skip instances beyond the near limit */
                if (!quad_inst_pos(ctx, f, n, 31)) continue;
                guest_call(ctx, PSO3_Nj_SetColorARGB, rd(ctx, n + QSN_COLOR));
                if (mem_read8(ctx, n + QSN_KIND) != 1) {
                    R_LFS(0, f + STK_QS_VIEW + VEC_Z); R_LFS(3, GUEST_R2 - SCLCOL_F32_1); R_FNEG(1, 0);
                    R_LFS(2, f + STK_QS_VIEW + VEC_X); R_LFS(0, f + STK_QS_VIEW + VEC_Y); R_FDIVS(1, 3, 1);
                    R_FMULS(3, 29, 1); R_FMULS(4, 30, 1); R_FMR(7, 3); R_FMR(8, 4);
                    R_FMADDS(5, 2, 3, 28); R_FMADDS(6, 0, 4, 27);
                } else {
                    R_LFS(7, GUEST_R2 - SCLCOL_F32_1); R_LFS(1, f + STK_QS_VIEW + VEC_Z); R_FMR(8, 7);
                    R_LFS(5, f + STK_QS_VIEW + VEC_X); R_LFS(6, f + STK_QS_VIEW + VEC_Y);
                }
                /* half size = config size x instance scale (x 1 / -z when projected); the quad corners around the centre */
                const u32 cfg = rd(ctx, b + QSB_CONFIG);
                R_LFS(2, n + QSN_SCALE_X); R_LFS(0, cfg + QSC_HALF_W); R_LFS(3, cfg + QSC_HALF_H); R_FMULS(7, 7, 0);
                R_LFS(0, n + QSN_SCALE_Y); R_FMULS(8, 8, 3); R_FMULS(7, 7, 2); R_FMULS(8, 8, 0);
                R_FSUBS(4, 5, 7); R_FADDS(3, 5, 7); R_FSUBS(2, 6, 8); R_FADDS(0, 6, 8);
                R_STFS(4, f + STK_QS_QUAD + QUAD_X0); R_STFS(3, f + STK_QS_QUAD + QUAD_X1); R_STFS(2, f + STK_QS_QUAD + QUAD_Y0); R_STFS(0, f + STK_QS_QUAD + QUAD_Y1);
                ctx->gpr[4] = cfg;                          /* as the original leaves r4 */
                guest_call(ctx, PSO3_Nj_DrawSpriteQuad, f + STK_QS_QUAD);
            }
            guest_call(ctx, PSO3_Nj_End2D);
            i++;
            ctx->gpr[28] = i; ctx->gpr[30] = i * 0x10; ctx->gpr[29] = i * QS_LIST_SIZE;
        }
        /* fog on, lists emptied, default blend back */
        guest_call(ctx, PSO3_Fog_Enable);
        guest_call(ctx, PSO3_QuadSprite_ResetLists, b);
        guest_call(ctx, PSO3_Nj_SetBlendSrcAlpha);
    }
    for (u32 r = 31, at = 0xA0; r >= 27; r--, at -= 0x10) { ctx->ps1[r] = g_f32(ctx, f + at + 0xC); ctx->fpr[r] = sf[r - 27]; }
    lmw(ctx, 27, s);
    port_frame_leave(ctx, 0xB0);
}

/* TQuadSpriteSclColRot fields (named in readability round 3). */
enum {
    QSUV_V_END = 0xC,   /* f32 end v of the sprite UV rect (u, v, u_end, v_end) */
};

/* PSO3_TQuadSpriteSclColRot_Render(batch) (original: 0x800FEA6C): the same for rotated sprites:
 * per list the UV rect {u, v, du, 0, 0, dv} (zeros: pool r2-0x67A4), in view = z <= r2-0x67A0; each
 * instance's half size rotated by its s16 angle +0x2A (Nj_Cos / Nj_Sin) into the corner and the two
 * edge vectors of a projected quad (Nj_DrawSpriteQuadProjected), z (or 1 / -z) at +0x28. */
void port_TQuadSpriteSclColRot_Render(CPUState* ctx) {
    const u32 b = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x140);
    f64 sf[12];
    for (u32 r = 31, at = 0x130; r >= 20; r--, at -= 0x10) { port_save_fpr(ctx, f + at, r); sf[r - 20] = ctx->fpr[r]; }
    u32 s[5];
    stmw(ctx, f + 0x6C, 27, s);
    ctx->gpr[31] = b;
    if (rd(ctx, b + QSB_QUEUED) != 0) {
        /* blend from the config flags; view projection terms from the screen record */
        quad_blend(ctx, rd(ctx, rd(ctx, b + QSB_CONFIG)));
        const u32 v = NJ_VIEW_SCREEN;
        R_LFS(1, GUEST_R2 - SCLCOLROT_F32_480); R_LFS(0, v + VSCR_WIDTH); R_LFS(28, v + VSCR_DISTANCE); R_FMULS(0, 1, 0);
        R_LFS(25, v + VSCR_CENTRE_X); R_LFS(24, v + VSCR_CENTRE_Y); R_FDIVS(0, 1, 0); R_FMULS(26, 28, 0);
        /* fog off, 2D mode, the batch texture list, sprite texture and colour */
        guest_call(ctx, PSO3_Fog_Disable);
        guest_call(ctx, PSO3_Nj_Begin2D, 1);
        guest_call(ctx, PSO3_Nj_SetTexList, rd(ctx, rd(ctx, b + QSB_CONFIG) + QSC_TEXLIST));
        guest_call(ctx, PSO3_Nj_SetSpriteTexAndColor, rd(ctx, rd(ctx, b + QSB_CONFIG) + QSC_SPRITE_TEX), rd(ctx, rd(ctx, b + QSB_CONFIG) + QSC_COLOR));
        R_LFS(30, GUEST_R2 - SCLCOLROT_NEAR_LIMIT);
        ctx->gpr[28] = 0;
        R_LFS(29, GUEST_R2 - SCLCOLROT_F32_0);
        ctx->gpr[30] = 0; ctx->gpr[29] = 0;
        for (u32 i = 0; (s32)i < (s32)rd(ctx, rd(ctx, b + QSB_CONFIG) + QSC_LIST_COUNT); ) {
            /* per list: its UV rect becomes {u, v, du, 0, 0, dv} */
            const u32 uv = rd(ctx, rd(ctx, b + QSB_CONFIG) + QSC_UVS) + i * 0x10;
            u32 n = rd(ctx, rd(ctx, b + QSB_LISTS) + i * QS_LIST_SIZE);
            ctx->gpr[27] = n;
            R_LFS(2, uv); R_STFS(2, f + STK_QSR_UV + UVR_U);
            R_LFS(1, uv + 4); R_STFS(1, f + STK_QSR_UV + UVR_V);
            R_LFS(0, uv + 8); R_FSUBS(0, 0, 2);
            R_STFS(29, f + STK_QSR_UV + UVR_ZERO_A); R_STFS(29, f + STK_QSR_UV + UVR_ZERO_B); R_STFS(0, f + STK_QSR_UV + UVR_DU);
            R_LFS(0, uv + QSUV_V_END); R_FSUBS(0, 0, 1); R_STFS(0, f + STK_QSR_UV + UVR_DV);
            for (; n; n = rd(ctx, n), ctx->gpr[27] = n) {
                /* view-space position; skip instances beyond the near limit */
                if (!quad_inst_pos(ctx, f, n, 30)) continue;
                guest_call(ctx, PSO3_Nj_SetColorARGB, rd(ctx, n + QSN_COLOR));
                if (mem_read8(ctx, n + QSN_KIND) != 1) {
                    R_LFS(0, f + STK_QS_VIEW + VEC_Z); R_LFS(3, GUEST_R2 - SCLCOLROT_F32_1); R_FNEG(2, 0);
                    R_LFS(1, f + STK_QS_VIEW + VEC_X); R_LFS(0, f + STK_QS_VIEW + VEC_Y); R_FDIVS(27, 3, 2);
                    R_FMULS(2, 26, 27); R_FMULS(3, 28, 27); R_FMR(21, 2); R_FMR(20, 3);
                    R_FMADDS(23, 1, 2, 25); R_FMADDS(22, 0, 3, 24);
                } else {
                    R_LFS(21, GUEST_R2 - SCLCOLROT_F32_1); R_LFS(27, f + STK_QS_VIEW + VEC_Z); R_FMR(20, 21);
                    R_LFS(23, f + STK_QS_VIEW + VEC_X); R_LFS(22, f + STK_QS_VIEW + VEC_Y);
                }
                const u32 cfg = rd(ctx, b + QSB_CONFIG);
                R_LFS(1, n + QSN_SCALE_X); R_LFS(0, cfg + QSC_HALF_W); R_LFS(2, cfg + QSC_HALF_H); R_FMULS(21, 21, 0);
                R_LFS(0, n + QSN_SCALE_Y); R_FMULS(20, 20, 2);
                R_FMULS(21, 21, 1); R_FMULS(20, 20, 0);
                /* rotate the half size by the instance angle into the corner and the two edge vectors */
                guest_call(ctx, PSO3_Nj_Cos, (u32)(s32)(s16)mem_read16(ctx, n + QSN_ANGLE));
                R_FMR(31, 1);
                guest_call(ctx, PSO3_Nj_Sin, (u32)(s32)(s16)mem_read16(ctx, n + QSN_ANGLE));
                R_FNEG(5, 1); R_STFS(27, f + STK_QSR_QUAD + PQ_CORNER_Z); R_FNEG(1, 21);
                ctx->gpr[3] = f + STK_QSR_QUAD;
                R_FMULS(0, 20, 31); R_FMULS(2, 20, 5); R_FADDS(20, 20, 20);
                R_FMADDS(0, 1, 5, 0); R_FMADDS(2, 21, 31, 2); R_FADDS(21, 21, 21);
                R_FSUBS(1, 22, 0); R_FSUBS(4, 23, 2); R_FNEG(0, 21); R_FMULS(3, 21, 31);
                R_STFS(1, f + STK_QSR_QUAD + PQ_CORNER_Y); R_FMULS(1, 20, 5); R_FMULS(2, 0, 5); R_STFS(4, f + STK_QSR_QUAD + PQ_CORNER_X);
                R_FMULS(0, 20, 31);
                R_STFS(3, f + STK_QSR_QUAD + PQ_EDGE1_X); R_STFS(2, f + STK_QSR_QUAD + PQ_EDGE1_Y); R_STFS(1, f + STK_QSR_QUAD + PQ_EDGE2_X); R_STFS(0, f + STK_QSR_QUAD + PQ_EDGE2_Y);
                guest_call(ctx, PSO3_Nj_DrawSpriteQuadProjected, f + STK_QSR_QUAD);
            }
            guest_call(ctx, PSO3_Nj_End2D);
            i++;
            ctx->gpr[28] = i; ctx->gpr[30] = i * 0x10; ctx->gpr[29] = i * QS_LIST_SIZE;
        }
        /* fog on, lists emptied, default blend back */
        guest_call(ctx, PSO3_Fog_Enable);
        guest_call(ctx, PSO3_QuadSprite_ResetLists, b);
        guest_call(ctx, PSO3_Nj_SetBlendSrcAlpha);
    }
    for (u32 r = 31, at = 0x130; r >= 20; r--, at -= 0x10) { ctx->ps1[r] = g_f32(ctx, f + at + 0xC); ctx->fpr[r] = sf[r - 20]; }
    lmw(ctx, 27, s);
    port_frame_leave(ctx, 0x140);
}

/* PSO3_BattleRes_GetSpriteUV(kind, id, *tex_index, *u0, *v0, *u1, *v1, *w, [stack] *h, arg10,
 * *time) (original: 0x80226004; 11 arguments, the last three at the caller's r1 + 8 / + 0xC /
 * + 0x10). The sprite record (frame +0x1C: id, u0, v0, u1, v1 in texels, the texture size, w, h)
 * of `id` (low 27 bits): kinds 1-9 a card texture - GAME_CARD_TEX_TABLE[kind] copied
 * (Struct20_CopyWordFloats), *tex_index = id - 1 (id 1-0x137A, else 0 returned); kinds 0xC-0x10 a
 * battle resource layer element (BattleRes_GetLazy, AeLayer_GetElement10; u16 rect and size, the
 * texture size from the pool r2-0x41DC); 0, 0xB and 0x11 return 0 at once. Other kinds use the frame
 * words as they are (the original reads its uninitialised frame - the same guest memory here).
 * The UVs = texels / size, swapped by id bit 31 (u) / bit 30 (v); *w / *h = the record's size when
 * both are positive, else |u1 - u0| / |v0 - v1| (+ pool r2-0x4208 outside kinds 4-9). *time = 6000
 * when given. Returns the texture: kinds 1-9 CardModTex_GetTexture(kind - 1, *tex_index, arg10,
 * *time) (and *tex_index = 0), kinds 0xC-0x10 the element's, else GAME_DEFAULT_SPRITE_TEX. */
void port_BattleRes_GetSpriteUV(CPUState* ctx) {
    const s32 kind = (s32)ctx->gpr[3];
    const u32 id = ctx->gpr[4], pidx = ctx->gpr[5], pu0 = ctx->gpr[6], pv0 = ctx->gpr[7], pu1 = ctx->gpr[8];
    const u32 pv1 = ctx->gpr[9], pw = ctx->gpr[10];
    const u32 caller = ctx->gpr[1];
    const u32 ph = rd(ctx, caller + STK_ARG9), a10 = rd(ctx, caller + STK_ARG10), ptime = rd(ctx, caller + STK_ARG11);
    const u32 f = port_frame_enter(ctx, 0xA0);
    u32 s[11];
    stmw(ctx, f + 0x74, 21, s);
    ctx->gpr[21] = (u32)kind; ctx->gpr[22] = id; ctx->gpr[23] = pidx; ctx->gpr[24] = pu0; ctx->gpr[25] = pv0;
    ctx->gpr[26] = pu1; ctx->gpr[27] = pv1; ctx->gpr[28] = pw; ctx->gpr[29] = ph; ctx->gpr[30] = a10; ctx->gpr[31] = ptime;
    /* defaults: time 6000, texture index 0, all outputs 0.0, no element */
    u32 r = 0;
    if (ptime) mem_write32(ctx, ptime, CARD_TIME_DEFAULT);
    mem_write32(ctx, pidx, 0);
    const f32 zero = pool(ctx, CARD_POOL_ZERO);
    st_f32(ctx, ph, zero); st_f32(ctx, pw, zero); st_f32(ctx, pv1, zero); st_f32(ctx, pu1, zero);
    st_f32(ctx, pv0, zero); st_f32(ctx, pu0, zero);
    st_f32(ctx, f + STK_SPR_REC + SREC_W, zero); st_f32(ctx, f + STK_SPR_REC + SREC_H, zero);
    mem_write32(ctx, f + STK_SPR_ELEM_TEX, 0);
    if (kind == SPRKIND_NONE_A || kind == SPRKIND_NONE_B || kind == SPRKIND_NONE_C) goto out;
    /* kinds 1-9: the card texture table gives the record; texture index = id - 1 */
    if (kind >= SPRKIND_CARD_FIRST && kind <= SPRKIND_CARD_LAST) {
        const u32 n = id & CARDID_MASK;
        if ((s32)n >= CARD_ID_END || n == 0) goto out;
        mem_write32(ctx, pidx, n - 1);
        guest_call(ctx, PSO3_Struct20_CopyWordFloats, f + STK_SPR_REC + SREC_ID, rd(ctx, GAME_CARD_TEX_TABLE + (u32)kind * 4));
    /* kinds 0xC-0x10: a battle-resource layer element gives the rect and size (in texels) */
    } else if (kind >= SPRKIND_LAYER_FIRST && kind <= SPRKIND_LAYER_LAST) {
        const u32 res = guest_call(ctx, PSO3_BattleRes_GetLazy, (u32)kind, 0);
        if (res && guest_call(ctx, PSO3_AeLayer_GetElement10, res, id & CARDID_MASK, f + STK_SPR_ELEM, f + STK_SPR_ELEM_TEX) != 0) {
            const u32 eid = mem_read16(ctx, f + STK_SPR_ELEM + ELEM_ID), x = mem_read16(ctx, f + STK_SPR_ELEM + ELEM_X), y = mem_read16(ctx, f + STK_SPR_ELEM + ELEM_Y);
            const u32 w = mem_read16(ctx, f + STK_SPR_ELEM + ELEM_W), h = mem_read16(ctx, f + STK_SPR_ELEM + ELEM_H);
            const u32 sw = mem_read16(ctx, f + STK_SPR_ELEM + ELEM_TEX_W), sh = mem_read16(ctx, f + STK_SPR_ELEM + ELEM_TEX_H);
            mem_write32(ctx, pidx, eid);
            const f64 u0 = magic_single(ctx, f + 0x40, x, false), v0 = magic_single(ctx, f + 0x48, y, false);
            const f64 u1 = magic_single(ctx, f + 0x50, x + w, true), v1 = magic_single(ctx, f + 0x58, y + h, true);
            const f64 ww = magic_single(ctx, f + 0x60, sw, false), hh = magic_single(ctx, f + 0x68, sh, false);
            mem_write32(ctx, f + STK_SPR_REC + SREC_ID, eid);
            st_f32(ctx, f + STK_SPR_REC + SREC_U0, (f32)u0); st_f32(ctx, f + STK_SPR_REC + SREC_V0, (f32)v0); st_f32(ctx, f + STK_SPR_REC + SREC_U1, (f32)u1);
            st_f32(ctx, f + STK_SPR_REC + SREC_V1, (f32)v1); st_f32(ctx, f + STK_SPR_REC + SREC_TEXSIZE, pool(ctx, CARD_POOL_TEXSIZE));
            st_f32(ctx, f + STK_SPR_REC + SREC_W, (f32)ww); st_f32(ctx, f + STK_SPR_REC + SREC_H, (f32)hh);
        }
    }
    {
        /* UVs = texels / texture size; the id flip bits swap the pair (bit 31 u, bit 30 v) */
        const f64 sz = (f64)g_f32(ctx, f + STK_SPR_REC + SREC_TEXSIZE);
        const f32 a = fd((f64)g_f32(ctx, f + STK_SPR_REC + SREC_U0), sz), b = fd((f64)g_f32(ctx, f + STK_SPR_REC + SREC_U1), sz);
        if (id & CARDID_FLIP_U) { st_f32(ctx, pu1, a); st_f32(ctx, pu0, b); } else { st_f32(ctx, pu0, a); st_f32(ctx, pu1, b); }
        const f32 c = fd((f64)g_f32(ctx, f + STK_SPR_REC + SREC_V0), sz), d = fd((f64)g_f32(ctx, f + STK_SPR_REC + SREC_V1), sz);
        if (id & CARDID_FLIP_V) { st_f32(ctx, pv1, c); st_f32(ctx, pv0, d); } else { st_f32(ctx, pv0, c); st_f32(ctx, pv1, d); }
        set_both(ctx, 0, (f64)d); set_both(ctx, 1, (f64)g_f32(ctx, f + STK_SPR_REC + SREC_V1));
        /* size: the record size when both are positive, else the UV span (+ 1.0 outside kinds 4-9) */
        const f64 rw = (f64)g_f32(ctx, f + STK_SPR_REC + SREC_W), z = (f64)pool(ctx, CARD_POOL_ZERO);
        set_both(ctx, 2, rw); set_both(ctx, 1, z);
        if (rw > z && (f64)g_f32(ctx, f + STK_SPR_REC + SREC_H) > z) {
            st_f32(ctx, pw, (f32)rw); mem_write32(ctx, ph, rd(ctx, f + STK_SPR_REC + SREC_H));
        } else {
            const bool plain = kind >= SPRKIND_PLAIN_FIRST && kind <= SPRKIND_CARD_LAST;
            set_both(ctx, 1, (f64)fs((f64)g_f32(ctx, f + STK_SPR_REC + SREC_U1), (f64)g_f32(ctx, f + STK_SPR_REC + SREC_U0)));
            guest_call(ctx, PSO3_fabsf);
            st_f32(ctx, pw, plain ? (f32)ctx->fpr[1] : fa((f64)pool(ctx, CARD_POOL_ONE), ctx->fpr[1]));
            set_both(ctx, 1, (f64)fs((f64)g_f32(ctx, f + STK_SPR_REC + SREC_V0), (f64)g_f32(ctx, f + STK_SPR_REC + SREC_V1)));
            guest_call(ctx, PSO3_fabsf);
            st_f32(ctx, ph, plain ? (f32)ctx->fpr[1] : fa((f64)pool(ctx, CARD_POOL_ONE), ctx->fpr[1]));
        }
    }
    /* the texture to draw with */
    if (kind >= SPRKIND_CARD_FIRST && kind <= SPRKIND_CARD_LAST) {
        r = guest_call(ctx, PSO3_CardModTex_GetTexture, (u32)(kind - 1), rd(ctx, pidx), a10, ptime);
        mem_write32(ctx, pidx, 0);
    /* kinds 0xC-0x10: a battle-resource layer element gives the rect and size (in texels) */
    } else if (kind >= SPRKIND_LAYER_FIRST && kind <= SPRKIND_LAYER_LAST) r = rd(ctx, f + STK_SPR_ELEM_TEX);
    else r = rd(ctx, GAME_DEFAULT_SPRITE_TEX);
out:
    lmw(ctx, 21, s);
    port_frame_leave(ctx, 0xA0);
    ctx->gpr[3] = r;
}

/* ---- the card sprite queue, the item node tree, the ready-frame glow, small helpers ---- */

/* PSO3_CardModTex_QueueSprite(pos, colour, kind, id, queued, f1 sx, f2 sy) (original: 0x80226C34):
 * nothing (0) unless NJ_DRAW_MODE bit 1. With a sprite view (GAME_SPRITE_VIEW) the position is
 * mapped through it (x, y about the pool centre r2-0x41C8 / r2-0x41C4 x its +0x134 / +0x138, fmadds)
 * and the scale x its +0x13C / +0x140. Queued: appended to the view's list (+0x120 0x2C-byte
 * entries {+8 pos, +0x14 colour, +0x18 id, +0x1C queued, +0x20 kind, +0x24 / +0x28 scale}, count
 * +0x128 below 0x80, pointer table +0x124) - 1, or 0 when full or without a view. Else drawn at once
 * (TCardModTex_DrawCardSprite, fog off around it) and its result returned. */
void port_CardModTex_QueueSprite(CPUState* ctx) {
    enum { STK_QUEUE_SAVE_F31 = 0x50, STK_QUEUE_SAVE_F30 = 0x40, STK_QUEUE_SAVE_GPRS = 0x28, STK_QUEUE_SAVE_F31_PS1 = 0x5C, STK_QUEUE_SAVE_F30_PS1 = 0x4C };
    const u32 pos = ctx->gpr[3], colr = ctx->gpr[4], kind = ctx->gpr[5], id = ctx->gpr[6], queued = ctx->gpr[7];
    const u32 f = port_frame_enter(ctx, 0x60);
    port_save_fpr(ctx, f + STK_QUEUE_SAVE_F31, 31); port_save_fpr(ctx, f + STK_QUEUE_SAVE_F30, 30);
    const f64 s31f = ctx->fpr[31], s30f = ctx->fpr[30];
    u32 s[6];
    stmw(ctx, f + STK_QUEUE_SAVE_GPRS, 26, s);
    u32 r = 0;
    R_FMR(30, 1); R_FMR(31, 2);
    ctx->gpr[26] = colr; ctx->gpr[28] = kind; ctx->gpr[29] = id; ctx->gpr[30] = queued;
    /* nothing outside the opaque pass */
    if (!(rd(ctx, NJ_DRAW_MODE) & 1)) goto out;
    {
        /* with a view: map the position and scale into its space; without a view the position is copied as it is */
        const u32 v = rd(ctx, GAME_SPRITE_VIEW);
        if (v) {
            R_LFS(1, pos); R_LFS(3, GUEST_R2 - QUEUE_POOL_CENTER_X); R_LFS(0, v + SV_MAP_X); R_FSUBS(1, 1, 3);
            R_LFS(2, GUEST_R2 - QUEUE_POOL_CENTER_Y); R_FMADDS(0, 1, 0, 3); R_STFS(0, f + STK_QUEUE_POS + VEC_X);
            R_LFS(1, pos + VEC_Y); R_LFS(0, v + SV_MAP_Y); R_FSUBS(1, 1, 2); R_FMADDS(0, 1, 0, 2); R_STFS(0, f + STK_QUEUE_POS + VEC_Y);
            R_LFS(0, pos + VEC_Z); R_STFS(0, f + STK_QUEUE_POS + VEC_Z);
            R_LFS(1, v + SV_SCALE_X); R_LFS(0, v + SV_SCALE_Y); R_FMULS(30, 30, 1); R_FMULS(31, 31, 0);
        } else guest_call(ctx, PSO3_Vec3_Copy, f + STK_QUEUE_POS, pos);
    }
    /* queued: append an entry {position, colour, id, flag, kind, scale} to the view list (max 0x80) */
    if (queued) {
        const u32 v = rd(ctx, GAME_SPRITE_VIEW);
        if (!v) goto out;
        const u32 n = rd(ctx, v + SV_COUNT);
        ctx->gpr[27] = n;
        if ((s32)n >= SV_MAX) goto out;
        const u32 off = n * QE_SIZE;
        ctx->gpr[31] = off;
        guest_call(ctx, PSO3_Vec3_Copy, rd(ctx, v + SV_ENTRIES) + off + QE_POS, f + STK_QUEUE_POS);
        const u32 e = rd(ctx, rd(ctx, GAME_SPRITE_VIEW) + SV_ENTRIES) + off;
        mem_write32(ctx, e + QE_COLOR, colr); mem_write32(ctx, e + QE_ID, id);
        mem_write32(ctx, e + QE_QUEUED, queued); mem_write32(ctx, e + QE_KIND, kind);
        R_STFS(30, e + QE_SCALE_X); R_STFS(31, e + QE_SCALE_Y);
        const u32 v2 = rd(ctx, GAME_SPRITE_VIEW);
        mem_write32(ctx, v2 + SV_COUNT, rd(ctx, v2 + SV_COUNT) + 1);
        mem_write32(ctx, rd(ctx, v2 + SV_PTRS) + n * 4, rd(ctx, v2 + SV_ENTRIES) + off);
        r = 1;
    } else {
        /* not queued: draw at once, fog off around it */
        guest_call(ctx, PSO3_Fog_Disable);
        mem_write32(ctx, f + STK_ARG9, 0); mem_write32(ctx, f + STK_ARG10, 1); mem_write32(ctx, f + STK_ARG11, 0);
        R_FMR(1, 30); R_FMR(2, 31);
        r = guest_call(ctx, PSO3_TCardModTex_DrawCardSprite, f + STK_QUEUE_POS, colr, kind, id, queued, 0, 0, 0);
        ctx->gpr[27] = r;
        guest_call(ctx, PSO3_Fog_Enable);
    }
out:
    ctx->ps1[31] = g_f32(ctx, f + STK_QUEUE_SAVE_F31_PS1); ctx->fpr[31] = s31f;
    ctx->ps1[30] = g_f32(ctx, f + STK_QUEUE_SAVE_F30_PS1); ctx->fpr[30] = s30f;
    lmw(ctx, 26, s);
    port_frame_leave(ctx, 0x60);
    ctx->gpr[3] = r;
}

/* PSO3_Sprite_ClipToWindowRect(win, quad) (original: 0x80158960): 0 when the quad misses the window
 * (Geometry_PointInBox); else each edge of the quad {x0, y0, x1, y1, u0, v0, u1, v1} past the window's
 * (+0x3C..+0x48) by more than r2-0x60B8 pulled in, its texture coordinate moved along with it (the
 * per-unit u / v slopes, fmadds / fnmsubs), and 1 */
void port_Sprite_ClipToWindowRect(CPUState* ctx) {
    const u32 w = ctx->gpr[3], q = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x10);
    u32 s[2];
    stmw(ctx, f + 8, 30, s);
    ctx->gpr[30] = w; ctx->gpr[31] = q;
    u32 r = 0;
    if (guest_call(ctx, PSO3_Geometry_PointInBox, w, q) != 0) {
        /* UV change per screen unit along x and y */
        const f64 x0 = g_f32(ctx, q + QUAD_X0);
        const f64 su = fd(fs(g_f32(ctx, q + QUAD_U1), g_f32(ctx, q + QUAD_U0)), fs(g_f32(ctx, q + QUAD_X1), x0));
        const f64 sv = fd(fs(g_f32(ctx, q + QUAD_V1), g_f32(ctx, q + QUAD_V0)), fs(g_f32(ctx, q + QUAD_Y1), g_f32(ctx, q + QUAD_Y0)));
        const f64 lim = g_f32(ctx, GUEST_R2 - CLIP_POOL_LIMIT);
        /* each edge past the window by more than the limit is pulled in; its UV moves with it */
        f64 d = fs(g_f32(ctx, w + CLIPWIN_X0), x0);
        if (!(d <= lim)) { st_f32(ctx, q + QUAD_X0, g_f32(ctx, w + CLIPWIN_X0)); st_f32(ctx, q + QUAD_U0, (f32)fmadds_x(ctx, d, su, g_f32(ctx, q + QUAD_U0))); }
        d = fs(g_f32(ctx, w + CLIPWIN_Y0), g_f32(ctx, q + QUAD_Y0));
        if (!(d <= lim)) { st_f32(ctx, q + QUAD_Y0, g_f32(ctx, w + CLIPWIN_Y0)); st_f32(ctx, q + QUAD_V0, (f32)fmadds_x(ctx, d, sv, g_f32(ctx, q + QUAD_V0))); }
        d = fs(g_f32(ctx, q + QUAD_X1), g_f32(ctx, w + CLIPWIN_X1));
        if (!(d <= lim)) { st_f32(ctx, q + QUAD_X1, g_f32(ctx, w + CLIPWIN_X1)); st_f32(ctx, q + QUAD_U1, (f32)fnmsubs_x(ctx, d, su, g_f32(ctx, q + QUAD_U1))); }
        d = fs(g_f32(ctx, q + QUAD_Y1), g_f32(ctx, w + CLIPWIN_Y1));
        if (!(d <= lim)) { st_f32(ctx, q + QUAD_Y1, g_f32(ctx, w + CLIPWIN_Y1)); st_f32(ctx, q + QUAD_V1, (f32)fnmsubs_x(ctx, d, sv, g_f32(ctx, q + QUAD_V1))); }
        r = 1;
    }
    lmw(ctx, 30, s);
    port_frame_leave(ctx, 0x10);
    ctx->gpr[3] = r;
}
