/* particle.c - render: 27 port(s), split out of hand_drwa.c, hand_drwc.c, hand_scrc.c, hand_scrd.c, render_draw.c; the original headers are in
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

#define R_FMADDS(d, a, c, b) set_both(ctx, d, fmadds_x(ctx, ctx->fpr[a], ctx->fpr[c], ctx->fpr[b]))

/* SE record flag bits (word at +0 of a 0x28-byte record) */
enum {
    SE_F_PLAYING_BIT = 0x00000200,    /* cleared at the start of each update */
    SE_F_KEYED       = 0x00000400,    /* the channel has been started */
    SE_F_RETRIGGER   = 0x00001000,    /* kick it again while the countdown runs */
    SE_COUNTDOWN     = 0x18,          /* s16 frames left */
    SE_HANDLE        = 0x08           /* the voice handle / pointer */
};

/* TObject field offsets (the common object header) */
enum {
    TOBJ_FLAGS  = 0x04,   /* u16: 0x20 = being destroyed */
    TOBJ_PREV   = 0x08,   /* previous sibling; the first child's PREV is the LAST child (circular back link) */
    TOBJ_NEXT   = 0x0C,   /* next sibling, 0 at the end */
    TOBJ_PARENT = 0x10,
    TOBJ_CHILD  = 0x14,   /* first child */
    TOBJ_VTABLE = 0x18
};

/* quad-sprite batch (GAME_QUAD_BATCHES[kind]): its config record, whose word at +0xC is the frame count
 * (same names as render/sprite.c) */
enum { QSB_CONFIG = 0x28, QSC_LIST_COUNT = 0xC };

/* the Ninja draw-state save record (CopyRgba_Thunk / Thunk3): render mode, constant attributes, constant
 * material colour; Thunk also draw mode and a nesting level */
enum { NJSAVE_RENDER_MODE = 0, NJSAVE_CONST_ATTR_A = 4, NJSAVE_CONST_ATTR_B = 8, NJSAVE_ADD_COLOUR = 0xC,
       NJSAVE_DRAW_MODE = 0x1C, NJSAVE_LEVEL = 0x20 };

/* the mag fade state (GAME_MAG_FADE_STATE): the saved material state of the fade */
enum { MAGFADE_RENDER_MODE = 0, MAGFADE_CONST_ATTR_A = 4, MAGFADE_CONST_ATTR_B = 8, MAGFADE_ADD_COLOUR = 0xC,
       MAGFADE_SAVED_ADD_COLOUR = 0x1C, MAGFADE_AMOUNT = 0x2C /* f32 */ };

/* TEffStarLight2D child node: the two screen points the rays are drawn between */
enum { RAYNODE_POINT_A = 0x20, RAYNODE_POINT_B = 0x28 };

/* TObjPlayer position, camera object eye (same names as other port files) */
enum { PLAYER_POS = 0x38, CAMCTRL_EYE = 0x178 };

/* TObjParticle: the UI object it owns (same name as sys/sys_init_61.c) */
enum { OBJPARTICLE_UI = 0x90 };

/* stack slots: packed colour bytes (A R G B) staged for the PART_COLOUR word */
enum { STK_PACK_ARGB = 0x08 };

/* Elem0 render */
enum { STK_E0R_SCREEN_TAIL = 0x08, STK_E0R_SCREEN_HEAD = 0x10, STK_E0R_ANGLE_X = 0x18, STK_E0R_ANGLE_Y = 0x1C,
       STK_E0R_ANGLE_Z = 0x20, STK_E0R_POS = 0x24, STK_E0R_AXIS_A = 0x30, STK_E0R_AXIS_C = 0x3C, STK_E0R_AXIS_B = 0x48,
       STK_E0R_HEAD = 0x54, STK_E0R_TAIL = 0x60, STK_E0R_CVT = 0x70 };
/* Elem1 render */
enum { STK_E1R_POS = 0x08 };
/* Elem0 update: scratch double slots */
enum { STK_E0U_ARGB = 0x08, STK_E0U_VEC = 0x0C, STK_E0U_CVT0 = 0x18, STK_E0U_CVT1 = 0x20, STK_E0U_CVT2 = 0x28, STK_E0U_CVT3 = 0x30 };
/* Elem1 update */
enum { STK_E1U_LIFT = 0x0C, STK_E1U_ORBIT = 0x18, STK_E1U_LIFT_A = 0x24, STK_E1U_CVT = 0x30, STK_E1U_SCRATCH = 0x50 };
/* TParticleCtrl update: the colour buffer (4 floats) and word handed to pc_setup, by spawn kind */
enum { STK_PU_BUF_MODE0 = 0x70, STK_PU_WORD_MODE0 = 0x1C,
       STK_PU_BUF_MODE1_AIMED = 0x60, STK_PU_WORD_MODE1_AIMED = 0x18, STK_PU_BUF_MODE1 = 0x40, STK_PU_WORD_MODE1 = 0x10,
       STK_PU_BUF_MODE2_AIMED = 0x50, STK_PU_WORD_MODE2_AIMED = 0x14, STK_PU_BUF_MODE2 = 0x30, STK_PU_WORD_MODE2 = 0x0C,
       STK_PU_BUF_REG = 0x20, STK_PU_WORD_REG = 0x08 };

static const u32 K_memmove             = SDK_memmove;

static const u32 K_DCFlushRange        = SDK_DCFlushRange;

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

enum { AE_LAYER_VTABLE = VTABLE_TAeLayer, AE_CLIP_VTABLE = 0x8047B8C4, AE_OBJ_VTABLE = VTABLE_TAeObject };

/* ---- skipped functions ----
 * none: all 120 functions of the list are ported above (see hand_scrd.rows).
 * Items worth a second look when proving: 0x801AE1E8 (frame leftovers of the table copy), 0x80250E38 (FPR
 * spill words via port_save_fpr; ps1 of f29..f31 is not re-quantised), 0x802A5C40 (large state machine),
 * 0x803167DC (PRS core: per-byte guest calls, ends only on the stream's end flag). */

static const u32 K_Gx_ApplyAlphaZState = PSO3_Gx_ApplyAlphaZState_8009F09C;

static const u32 K_Nj_SetBlendSrcAlpha = PSO3_Nj_SetBlendSrcAlpha_8009F584;

static const u32 K_Nj_PushMatrix       = PSO3_Nj_PushMatrix_803881B4;

static const u32 K_Nj_PopMatrix        = PSO3_Nj_PopMatrix_80388200;

static const u32 K_Nj_RotateY          = PSO3_Nj_RotateY_80387898;

static const u32 K_Nj_Scale            = PSO3_Nj_Scale_803871E0;

static const u32 K_Nj_SetTexList       = PSO3_Nj_SetTexList_80388E20;

static const u32 K_Nj_Translate        = PSO3_Nj_Translate_80388288;

static const u32 K_Nj_DrawObjectEnvMap = PSO3_Nj_DrawObjectEnvMap_80393ADC;

static const u32 K_Gfx_ResetZState     = PSO3_Gfx_ResetZState_8009EFB0;

static const u32 K_Nj_SetConstantMaterial = PSO3_Nj_SetConstantMaterial_8038D528;

static const u32 K_Fog_Disable         = PSO3_Fog_Disable_800FB938;

static const u32 K_Fog_Enable          = PSO3_Fog_Enable_800FB95C;

static const u32 K_Gfx_DrawColoredStripRGBA = PSO3_Gfx_DrawColoredStripRGBA;

static const u32 K_StarLight2D_DrawRay = PSO3_TEffStarLight2D_DrawRay;

static const u32 K_TObject_IsAliveChain = PSO3_TObject_IsAliveChain_8013453C;

static const u32 K_Nj_SetAlphaBlendDefault = PSO3_Nj_SetAlphaBlendDefault_8009F5B8;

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

/* particle object (the Elem0 / Elem1 / Elem2 classes) field offsets */
enum {
    PART_KIND = 0x1C,         /* u16: quad-sprite batch kind (+0x36 when the element flag 0x20 is set) */
    PART_ELEM = 0x20,         /* the element definition this particle was spawned from */
    PART_FLAGS = 0x24,        /* u16: 0x10 follows an object, 0x100 own colour, 0x200 3D model, 0x400 shadow, 0x800 glow, 0x1000 camera yaw, 0x2000 indirect */
    PART_FOLLOW_ID = 0x26,    /* u16: id of the followed field object */
    PART_SIZE_X = 0x28,       /* base size */
    PART_SIZE_Y = 0x2C,
    PART_LIFE = 0x58,         /* life 0..1 */
    PART_LIFE_STEP = 0x5C,
    PART_QUAD = 0x6C,         /* the quad-sprite instance record queued to the batch */
    PART_POS_X = 0x70,
    PART_POS_Y = 0x74,
    PART_POS_Z = 0x78,
    PART_OFFSET_X = 0x7C,     /* offset added to the position (the followed object's delta) */
    PART_OFFSET_Y = 0x80,
    PART_OFFSET_Z = 0x84,
    PART_DRAW_W = 0x88,       /* f32 drawn size (base size x scale / stretch) */
    PART_DRAW_H = 0x8C,
    PART_COLOUR = 0x90,       /* packed A R G B bytes */
    PART_ANIM_FRAME = 0x94,   /* u8 */
    PART_SPIN = 0x96,         /* s16 screen-plane spin angle */
    PART_ROT_X = 0x98,
    PART_ROT_Y = 0x9C,
    PART_ROT_Z = 0xA0,
    PART_SCALE_X = 0xA4,
    PART_SCALE_Y = 0xA8,
    PART_MODEL = 0xB0,        /* 3D model object */
    PART_TEXLIST = 0xB4,
    PART_MOTION = 0xB8,
    PART_MOTION_FRAME = 0xBC, /* f32 */
    PART_MOTION_STEP = 0xC0,
    PARTELEM_FLAGS = 0x88     /* u8 in the element definition: 2 random lift, 4 stretched, 8 approach, 0x10 frame by life, 0x20 +0x36 kind, 0x40 facing fade */
};

/* more particle (element instance) fields, besides the PART_* above */
enum {
    PART_GOAL         = 0x30,   /* vec3: where the particle moves toward (the start position for the spawners) */
    PART_STEP         = 0x3C,   /* vec3: the last step / the velocity */
    PART_OWN_COLOUR_R = 0x4C,   /* f32: base colour used with flag PART_F_OWN_COLOUR */
    PART_OWN_COLOUR_G = 0x50,
    PART_OWN_COLOUR_B = 0x54,
    PART_SPEED        = 0x68,   /* f32: speed along the path */
    PART_FADE_IN      = 0x60,   /* f32: fade-in rate */
    PART_FADE_OUT     = 0x64,   /* f32: fade-out rate */
    PART_TARGET_VEC   = 0xC4,   /* vec3: the aim target when PART_TARGET_FLAGS bit 1 is set */
    PART_TARGET_FLAGS = 0xD0,
    PART_AUX_VEC      = 0xD4,   /* vec3: the velocity of the stretched element / the base position of the Elem2 spawner */
    PART_RADIUS       = 0xE0,   /* f32: orbit radius */
    PART_RISE         = 0xE4,   /* f32: Elem1 vertical offset, grows by the step y every update (the spawners clear it) */
    PART_ORBIT_ANGLE  = 0xE8,   /* s32 angle: Elem1 orbit angle around the aim point, grows by step x; the spawners seed it (also the start spin) */
    PART_ANGLE        = 0xEC,   /* s32 angle: spin that drives the size wobble */
    PART_MARK         = 0x95    /* u8: set to 1 by the constructor when PART_FLAGS has bit 0x80; cleared by Init */
};

/* bits of PART_FLAGS (u16) */
enum {
    PART_F_FOLLOW     = 0x10,   /* follows the field object PART_FOLLOW_ID */
    PART_F_OWN_COLOUR = 0x100,
    PART_F_MODEL      = 0x200,  /* drawn as a 3D model */
    PART_F_SHADOW     = 0x400,
    PART_F_CAMERA_YAW = 0x1000,
    PART_F_INDIRECT   = 0x2000
};

/* bits of the element definition's flag byte (PARTELEM_FLAGS) */
enum {
    PARTELEM_F_LIFE_FROM_FRAMES = 1,   /* life = the frame count of the kind's quad batch */
    PARTELEM_F_NO_Z_JITTER      = 2,   /* Elem0: no random jitter on the Z axis */
    PARTELEM_F_STREAK           = 4,   /* stretched along its step */
    PARTELEM_F_FRAME_BY_LIFE    = 0x10,/* animation frame follows the age */
    PARTELEM_F_KIND2            = 0x20 /* use the second set of quad batches (kind + 0x36) */
};
enum { PARTELEM_KIND2_OFFSET = 0x36 };

/* the element definition (the particle's PART_ELEM, the spawner's parameter block) */
enum {
    PDEF_MODE            = 0x10,   /* spawn mode of the emitter's element: 0, 1, 2 */
    PDEF_JITTER_X        = 0x18,   /* position jitter range per axis */
    PDEF_JITTER_Y        = 0x1C,
    PDEF_JITTER_Z        = 0x20,
    PDEF_SIZE_BASE       = 0x24,
    PDEF_SIZE_SPREAD     = 0x28,
    PDEF_SIZE_DECAY      = 0x2C,   /* Elem2: per-update size factor */
    PDEF_SPEED_A_BASE    = 0x30,
    PDEF_SPEED_B_BASE    = 0x34,
    PDEF_SPEED_A_SPREAD  = 0x38,   /* Elem0 */
    PDEF_SPEED_B_SPREAD  = 0x3C,   /* Elem0 */
    PDEF_PHASE_SPEED     = 0x40,   /* emitter: pulse phase speed (0 = steady) */
    PDEF_RATE            = 0x44,   /* emitter: particles per update */
    PDEF_LIFE_BASE       = 0x48,
    PDEF_LIFE_SPREAD     = 0x4C,
    PDEF_SPEED_DECAY     = 0x50,   /* Elem2: per-update speed factor */
    PDEF_FADE_IN_END     = 0x58,   /* Elem2: age until which the fade-in applies */
    PDEF_FADE_OUT_START  = 0x5C,
    PDEF_STREAK_W        = 0x60,   /* Elem2: streak size per step length */
    PDEF_STREAK_H        = 0x64,
    PDEF_GRAVITY         = 0x54,   /* Elem0: added to the step y every update */
    PDEF_SPIN_DEG        = 0x60,   /* Elem0 (step at rest): spin per update, degrees */
    PDEF_E0_STREAK_W     = 0x64,   /* Elem0 streak (flag 4): drawn width per step length */
    PDEF_E0_STREAK_H     = 0x68,   /* Elem0 streak: drawn height per step length */
    PDEF_WOBBLE_SPEED    = 0x6C,   /* Elem1: PART_ANGLE advance per step length */
    PDEF_WOBBLE_SIZE     = 0x70,   /* Elem1: size wobble amplitude (x cos(PART_ANGLE)) */
    PDEF_E1_COLOUR_RATE_0 = 0x50,  /* Elem1: colour change per age */
    PDEF_E1_COLOUR_RATE_1 = 0x38,
    PDEF_E1_COLOUR_RATE_2 = 0x3C,
    PDEF_ALT_RADIUS_BASE   = 0x60, /* SpawnRegisteredAlt: orbit radius = base + spread x u */
    PDEF_ALT_RADIUS_SPREAD = 0x64,
    PDEF_ALT_SPEED_B_SPREAD = 0x68,/* SpawnRegisteredAlt */
    PDEF_ALT_SPEED_A_SPREAD = 0x74,
    PDEF_COLOUR_RATE_0   = 0x6C,   /* Elem2: colour change per age */
    PDEF_COLOUR_RATE_1   = 0x70,
    PDEF_COLOUR_RATE_2   = 0x74,
    PDEF_COLOUR_BASE_0   = 0x7C,   /* Elem2: starting colour */
    PDEF_COLOUR_BASE_1   = 0x80,
    PDEF_COLOUR_BASE_2   = 0x84
};

/* the emitter (TParticleCtrl) */
enum {
    EMIT_ACCUM       = 0x1C,   /* f32: spawn accumulator, one particle per 1.0 */
    EMIT_PHASE       = 0x20,   /* pulse phase (angle units) */
    EMIT_RATE        = 0x24,   /* f32: emitter rate multiplier */
    EMIT_ELEM        = 0x28,   /* the element definition */
    EMIT_FLAGS       = 0x2C,   /* u16, EMIT_F_* */
    EMIT_ARG         = 0x2E,   /* u16: passed to the spawner with flag 0x10 */
    EMIT_KILL        = 0x30,   /* 1 = delete after this update */
    EMIT_DELAY       = 0x34,   /* updates left before it starts */
    EMIT_TICK_LIMIT  = 0x38,   /* delete when EMIT_TICKS reaches it (0 = never) */
    EMIT_TICKS       = 0x3C,
    EMIT_PARENT      = 0x58,
    EMIT_TARGET      = 0x60,   /* vec3 aim target (flag 0x10, mode 2) */
    EMIT_COLOUR      = 0x48,   /* RGBA bytes, the particle colour for flag 0x100 */
    EMIT_ATTRACT_X   = 0x4C,   /* attractor point (flag 0x200), passed to SetAttractor */
    EMIT_ATTRACT_Y   = 0x50,
    EMIT_ATTRACT_Z   = 0x54,
    EMIT_ATTRACT_POWER = 0x5C, /* f32: attractor strength */
    EMIT_STATE       = 0x6C,
    EMIT_POS         = 0x70,   /* vec3 */
    EMIT_DIR         = 0x7C    /* vec3 */
};
enum {
    EMIT_F_ONE_SHOT   = 0x0001,   /* only clears itself */
    EMIT_F_NO_CULL    = 0x0040,   /* never emptied for distance */
    EMIT_F_AIMED      = 0x0010,   /* spawn with EMIT_ARG, mode 2 aims at EMIT_TARGET */
    EMIT_F_ALT        = 0x0080,   /* spawn with 0xFFFF */
    EMIT_F_TRAIL      = 0x2000,   /* enable the trail pass on the spawned particle */
    EMIT_F_ROOT_SWAP  = 0x2600    /* flags 0x200 | 0x400 | 0x2000: the parent root changes */
};
enum { TOBJ_F_HIDDEN = 0x10 };    /* TOBJ_FLAGS bit: hidden */
enum { VT_DTOR = 0x08,            /* TObject vtable slot 2: deleting destructor (obj, 1) */
       VT_GET_POSITION = 0x24 };  /* field object vtable slot 9: returns a pointer to the object's position vec3 */
enum { PARTICLE_SCALE_X = 0x40, PARTICLE_SCALE_Y = 0x44 };   /* emitter (TParticleCtrl): scale factors */

/* constant-pool floats (r2 - offset; values by port_peek) */
enum {
    POOL_ZERO_7A38 = 0x7A38, POOL_ZERO_7A00 = 0x7A00, POOL_ZERO_79D4 = 0x79D4,         /* f32 0.0 */
    POOL_ONE_7A34 = 0x7A34, POOL_ONE_7A08 = 0x7A08, POOL_ONE_79D8 = 0x79D8,            /* f32 1.0 */
    POOL_MINUS_ONE = 0x7A18,                                                           /* f32 -1.0 */
    POOL_1_33_7A14 = 0x7A14, POOL_1_33_79F0 = 0x79F0,                                  /* f32 1.33: shadow projection scale */
    POOL_HALF = 0x7A30,                                                                /* f32 0.5 */
    POOL_254_7A28 = 0x7A28, POOL_254_79FC = 0x79FC,                                    /* f32 254.0: colour byte scale */
    POOL_ANGLE_PER_DEG_7A24 = 0x7A24, POOL_ANGLE_PER_DEG_7A04 = 0x7A04,                /* f32 182.0444 = 65536 / 360 */
    POOL_20 = 0x7A20, POOL_8_7A1C = 0x7A1C, POOL_8_79F8 = 0x79F8, POOL_10 = 0x79F4,    /* f32 20.0, 8.0, 8.0, 10.0 */
    POOL_1_OVER_32768 = 0x7A2C,                                                        /* f32 3.0517578125e-05 */
    POOL_255 = 0x7A64                                                                  /* f32 255.0: byte to unit colour */
};

/* ---- the quad-sprite classes: Base is the shared list owner; Col / Normal / Scl differ only in how the
 * sprites are projected and when they are drawn (see quad_sprite_render) ---- */
enum { QS_VT_COL = VTABLE_TQuadSpriteCol, QS_VT_NORMAL = VTABLE_TQuadSpriteNormal, QS_VT_SCL = VTABLE_TQuadSpriteScl,
       QS_VT_SCLCOL = VTABLE_TQuadSpriteSclCol, QS_VT_SCLCOLROT = VTABLE_TQuadSpriteSclColRot };

enum { QS_COL = 0, QS_NORMAL = 1, QS_SCL = 2 };

/* shared by the two scene model walkers: one node's start (fog / flag bits) and end */
enum { SCN_FOG = 1, SCN_FLAG2 = 2, SCN_SHADOW = 0x10 };

static f64 sc_pl(CPUState* c, s32 off) { return (f64)g_f32(c, GUEST_R2 + (u32)off); }

   /* lfs fD, off(r2) */
static f64 sc_lfs(CPUState* c, u32 a) { return (f64)g_f32(c, a); }

static void sc_stfs(CPUState* c, u32 a, f64 v) { union { f32 f; u32 u; } x; x.f = (f32)v; g_w32(c, a, x.u); }

static f64 sc_fmuls(f64 a, f64 b) { return (f64)(f32)(a * b); }

/* a signed int through the magic double: words (0x43300000, v ^ 0x80000000) go to `at`; the result is the
 * int as a single (fsubs against 2^52 + 2^31) */
static f64 sc_bias_s(CPUState* c, u32 at, u32 v) {
    g_w32(c, at, 0x43300000u); g_w32(c, at + 4, v ^ 0x80000000u);
    return (f64)(f32)(f64)(s32)v;
}

/* fctiwz f, v then stfd f, at(r1): the 64-bit result goes to `at`; returns its low word */
static u32 sc_ctiwz(CPUState* c, f64 v, u32 at) {
    u64 r = 0;
    if (!ppc_fctiw(c, v, true, &r)) port_branch("scrc: float conversion refused");
    g_w32(c, at, (u32)(r >> 32)); g_w32(c, at + 4, (u32)r);
    return (u32)r;
}

/* ---- float helpers: the recompiler's own semantics, on register values (doubles) ---- */
static f64 lfs(CPUState* c, u32 a) { return (f64)g_f32(c, a); }

static f64 lfd(CPUState* c, u32 a) {                        /* lfd: a 64-bit double at a */
    union { u64 u; f64 f; } x; x.u = ((u64)g_u32(c, a) << 32) | g_u32(c, a + 4); return x.f;
}

static void stfs(CPUState* c, u32 a, f64 v) { union { f32 f; u32 u; } x; x.f = (f32)v; g_w32(c, a, x.u); }

static void setf(CPUState* c, u32 r, f64 v) { c->fpr[r] = v; c->ps1[r] = v; }

static f64 fsubs(f64 a, f64 b) { return (f64)(f32)(a - b); }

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

/* ---- the animation-element tracks and transform, element lookups, the colour lerp ---- */

/* fmadds through the recompiler's own fused multiply-add (single rounding, as the original) */
static f64 fmadds_x(CPUState* ctx, f64 a, f64 c, f64 b) {
    f64 r = 0;
    if (!ppc_fma(ctx, a, c, b, true, false, false, &r)) r = (f64)(f32)(a * c + b);
    return r;
}

/* ---- the battle sprite UV lookup ---- */

/* an integer as a single through the 0x4330 magic double left at `at` (unsigned or signed form) */
static f64 magic_single(CPUState* ctx, u32 at, u32 v, bool is_signed) {
    mem_write32(ctx, at, 0x43300000u); mem_write32(ctx, at + 4, is_signed ? v ^ 0x80000000u : v);
    return (f64)(f32)(is_signed ? (f64)(s32)v : (f64)v);
}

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

/* one colour channel: c = k x life (f0) + base (fmadds) clamped to [pool zero, pool one]; `mul` scales
 * a non-negative result by the fade (fpr[fade]) - the original's two arrangements, register for register */
static void pe_channel(CPUState* ctx, u32 k, u32 base, u32 dst, u32 tmp, u32 kreg, int mul, u32 fade, u32 zero, u32 one) {
    R_LFS(kreg, k); R_LFS(tmp, base); R_LFS(dst, GUEST_R2 - zero);
    R_FMADDS(tmp, kreg, 0, tmp);
    if (!(ctx->fpr[tmp] >= ctx->fpr[dst])) return;               /* below 0 (or NaN): 0, unscaled */
    if (mul) {
        R_LFS(dst, GUEST_R2 - one);
        if (ctx->fpr[tmp] >= ctx->fpr[dst]) R_FMR(tmp, dst);
        R_FMULS(dst, fade, tmp);
    } else {
        R_LFS(dst, GUEST_R2 - one);
        if (!(ctx->fpr[tmp] >= ctx->fpr[dst])) R_FMR(dst, tmp);
    }
}

/* the last channel (into `dst`, the life register f0 reused): as pe_channel, then the fade register
 * reset to one when multiplied */
static void pe_channel_last(CPUState* ctx, u32 k, u32 base, u32 dst, int mul, u32 zero, u32 one) {
    R_LFS(5, k); R_LFS(4, base); R_LFS(dst, GUEST_R2 - zero);
    if (mul) {
        R_FMADDS(4, 5, 0, 4);
        if (ctx->fpr[4] >= ctx->fpr[dst]) {
            R_LFS(0, GUEST_R2 - one);
            if (ctx->fpr[4] >= ctx->fpr[0]) R_FMR(4, 0);
            R_FMULS(dst, 1, 4);
        }
        R_LFS(1, GUEST_R2 - one);
    } else {
        R_FMADDS(0, 5, 0, 4);
        if (ctx->fpr[0] >= ctx->fpr[dst]) {
            R_LFS(dst, GUEST_R2 - one);
            if (!(ctx->fpr[0] >= ctx->fpr[dst])) R_FMR(dst, 0);
        }
    }
}

/* the particle colour: f0 = life, f3 / f4 = one; the fade-in (life below the element's +0x58: life x
 * +0x60) and fade-out (one - life below +0x5C: x +0x64), the lesser into f1; the three channels
 * (slopes k1..k3; bases the particle's +0x4C.. with flag 0x100 of +0x24, else the element's +0x7C..)
 * into f2 / f3 / `last` */
static void pe_colour(CPUState* ctx, u32 p, u32 el, u32 k1, u32 k2, u32 k3, u32 last, u32 zero, u32 one) {
    R_LFS(0, p + PART_LIFE); R_LFS(1, el + PDEF_FADE_IN_END);
    if (!(ctx->fpr[1] <= ctx->fpr[0])) { R_LFS(1, p + PART_FADE_IN); R_FMULS(3, 0, 1); }
    R_LFS(2, GUEST_R2 - one); R_LFS(1, el + PDEF_FADE_OUT_START); R_FSUBS(2, 2, 0);
    if (!(ctx->fpr[2] >= ctx->fpr[1])) { R_LFS(1, p + PART_FADE_OUT); R_FMULS(4, 2, 1); }
    if (ctx->fpr[3] >= ctx->fpr[4]) R_FMR(1, 4); else R_FMR(1, 3);
    const u32 kind_tbl = rd(ctx, GAME_QUAD_BATCHES + ((u32)mem_read16(ctx, p + PART_KIND) << 2));
    const int mul = (rd(ctx, rd(ctx, kind_tbl + QSB_CONFIG)) & 1) != 0;
    const int own = (mem_read16(ctx, p + PART_FLAGS) & 0x100) != 0;
    pe_channel(ctx, el + k1, own ? p + PART_OWN_COLOUR_R : el + PDEF_COLOUR_BASE_0, 2, 3, 4, mul, 1, zero, one);
    pe_channel(ctx, el + k2, own ? p + PART_OWN_COLOUR_G : el + PDEF_COLOUR_BASE_1, 3, 4, 5, mul, 1, zero, one);
    pe_channel_last(ctx, el + k3, own ? p + PART_OWN_COLOUR_B : el + PDEF_COLOUR_BASE_2, last, mul, zero, one);
}

/* the packed colour: A / R / G / B = scale x f1 / f2 / f3 / `last` as ints (f5 / f2 / f1 / f0 the
 * products, fctiwz into f3 / f2 / f1 / f0 stored at `at`, +8, +0x10, +0x18) bytes at f+8, into p+0x90 */
static void pe_pack(CPUState* ctx, u32 p, u32 f, u32 at, u32 prod_a, u32 last) {
    R_FMULS(prod_a, 0, 1); R_FMULS(2, 0, 2); R_FMULS(1, 0, 3); R_FMULS(0, 0, last);
    ctx->fpr[3] = ctx->fpr[prod_a];
    const u32 a = fctiwz_to(ctx, 3, at), r = fctiwz_to(ctx, 2, at + 8);
    const u32 g = fctiwz_to(ctx, 1, at + 0x10), b = fctiwz_to(ctx, 0, at + 0x18);
    mem_write8(ctx, f + STK_PACK_ARGB, (u8)a); mem_write8(ctx, f + STK_PACK_ARGB + 1, (u8)r); mem_write8(ctx, f + STK_PACK_ARGB + 2, (u8)g); mem_write8(ctx, f + STK_PACK_ARGB + 3, (u8)b);
    mem_write32(ctx, p + PART_COLOUR, rd(ctx, f + STK_PACK_ARGB));
}

/* the animation frame +0x94: by life (element flag 0x10: life x (count - 1), signed magic `magic`,
 * converted at `at` / at - 8), else stepped and wrapped at the batch kind's frame count */
static void pe_anim_frame(CPUState* ctx, u32 p, u32 at, u32 magic) {
    const u32 kind_tbl = rd(ctx, GAME_QUAD_BATCHES + ((u32)mem_read16(ctx, p + PART_KIND) << 2));
    const s32 n = (s32)rd(ctx, rd(ctx, kind_tbl + QSB_CONFIG) + QSC_LIST_COUNT);
    if (mem_read8(ctx, rd(ctx, p + PART_ELEM) + PARTELEM_FLAGS) & 0x10) {
        mem_write32(ctx, at + 4, (u32)(n - 1) ^ 0x80000000u); mem_write32(ctx, at, 0x43300000u);
        ctx->fpr[1] = lfd_at(ctx, magic);
        R_LFS(2, p + PART_LIFE);
        ctx->fpr[0] = lfd_at(ctx, at);
        R_FSUBS(0, 0, 1); R_FMULS(0, 2, 0);
        mem_write8(ctx, p + PART_ANIM_FRAME, (u8)fctiwz_to(ctx, 0, at - 8));
    } else {
        mem_write8(ctx, p + PART_ANIM_FRAME, (u8)(mem_read8(ctx, p + PART_ANIM_FRAME) + 1));
        if (!(n > (s32)(int8_t)mem_read8(ctx, p + PART_ANIM_FRAME))) mem_write8(ctx, p + PART_ANIM_FRAME, 0);
    }
}

/* the texture scroll +0xBC clamped to the texture count - 1 (+0xB8 -> +4; unsigned magic, at `at`) */
static void pe_scroll_clamp(CPUState* ctx, u32 p, u32 at, u32 magic) {
    const u32 m = rd(ctx, rd(ctx, p + PART_MOTION) + 4) - 1;
    mem_write32(ctx, at, 0x43300000u);
    ctx->fpr[2] = lfd_at(ctx, magic);
    mem_write32(ctx, at + 4, m);
    R_LFS(0, p + PART_MOTION_FRAME);
    ctx->fpr[1] = lfd_at(ctx, at); R_FSUBS(1, 1, 2);
    if (ctx->fpr[1] <= ctx->fpr[0]) {
        mem_write32(ctx, at + 4, m); mem_write32(ctx, at, 0x43300000u);
        ctx->fpr[0] = lfd_at(ctx, at); R_FSUBS(0, 0, 2); R_STFS(0, p + PART_MOTION_FRAME);
    }
}

/* the spin +0x96 from |k x +0x3C x +0x40| (fabsf, capped at pool `cap`), signed by +0x68 (>= zero
 * subtracts); f4 = k on entry for the second kind, `kel` the element slope for the first */
static void pe_spin(CPUState* ctx, u32 p, u32 f31_src_k, int k_is_reg, u32 cap, u32 zero, u32 scale, u32 at) {
    if (k_is_reg) { R_LFS(1, p + PART_STEP); R_LFS(0, p + PART_STEP + 4); R_FMULS(1, f31_src_k, 1); R_FMULS(31, 1, 0); }
    else { R_LFS(1, f31_src_k); R_LFS(0, p + PART_STEP); R_LFS(2, p + PART_STEP + 4); R_FMULS(0, 1, 0); R_FMULS(31, 2, 0); }
    R_FMR(1, 31);
    guest_call(ctx, PSO3_fabsf);
    R_LFS(0, GUEST_R2 - cap);
    if (!(ctx->fpr[1] <= ctx->fpr[0])) R_FMR(31, 0);
    R_LFS(1, p + PART_SPEED); R_LFS(0, GUEST_R2 - zero);
    const int sub = ctx->fpr[1] >= ctx->fpr[0];
    R_LFS(0, GUEST_R2 - scale);
    const s32 h = (s32)(s16)mem_read16(ctx, p + PART_SPIN);
    R_FMULS(0, 0, 31);
    const s32 d = (s32)fctiwz_to(ctx, 0, at);
    mem_write16(ctx, p + PART_SPIN, (u16)(sub ? h - d : h + d));
}

/* all three of a second-kind particle's rotation angles set */
static int pe1_rot3(CPUState* ctx, u32 p) { return rd(ctx, p + PART_ROT_X) != 0 && rd(ctx, p + PART_ROT_Y) != 0 && rd(ctx, p + PART_ROT_Z) != 0; }

/* the rotation of a second-kind particle's offset (+0x98 / +0x9C / +0xA0, X then Y then Z, through
 * NJ_ENVMAP_MATRIX) applied in place to the vectors at a (and b) */
static void pe1_rotate(CPUState* ctx, u32 p, u32 a, u32 b) {
    guest_call(ctx, PSO3_Nj_PushMatrixFrom, NJ_ENVMAP_MATRIX);
    guest_call(ctx, PSO3_Nj_RotateX, 0, rd(ctx, p + PART_ROT_X));
    guest_call(ctx, PSO3_Nj_RotateY, 0, rd(ctx, p + PART_ROT_Y));
    guest_call(ctx, PSO3_Nj_RotateZ, 0, rd(ctx, p + PART_ROT_Z));
    guest_call(ctx, PSO3_Nj_CalcVectorCur, a, a);
    if (b) guest_call(ctx, PSO3_Nj_CalcVectorCur, b, b);
    guest_call(ctx, PSO3_Nj_PopMatrix);
}

/* one particle slot's object (+0x134 + 4i) deleted (virtual +8 with 1) and the slot cleared */
static void stop_particle_slot(CPUState* ctx, u32 at) {
    const u32 o = rd(ctx, at);
    if (o == 0) return;
    ctx->gpr[12] = rd(ctx, rd(ctx, o + TOBJ_VTABLE) + VT_DTOR);
    guest_call(ctx, ctx->gpr[12], o, 1);
    mem_write32(ctx, at, 0);
}

/* ---- the ready frame update ---- */

static f64 fmsubs_x(CPUState* ctx, f64 a, f64 c, f64 b) {
    f64 r = 0;
    if (!ppc_fma(ctx, a, c, b, true, true, false, &r)) r = (f64)(f32)(a * c - b);
    return r;
}

/* ---- the particle emitter update ---- */

/* the emitter colour (+0x48, RGBA bytes) as four floats at `buf`, each byte / r2-0x7A64; the word is
 * staged at `w`, the bytes built as doubles at f+0x80..+0x98 (`rev`: red at +0x98 down, else red at
 * +0x80 up). `ab`: the original's slip where blue takes the alpha byte too */
static void pc_colour(CPUState* ctx, u32 f, u32 buf, u32 w, int rev, int ab) {
    const u32 c = rd(ctx, ctx->gpr[31] + EMIT_COLOUR);
    mem_write32(ctx, w, c);
    const u32 b[4] = { c >> 24, (c >> 16) & 0xFF, ab ? (c & 0xFF) : ((c >> 8) & 0xFF), c & 0xFF };
    ctx->fpr[5] = lfd_at(ctx, GAME_MAGIC_U32_K);
    R_LFS(4, GUEST_R2 - POOL_255);
    for (u32 i = 0; i < 4; i++) {
        const u32 d = rev ? f + 0x98 - 8 * i : f + 0x80 + 8 * i;
        mem_write32(ctx, d, 0x43300000u); mem_write32(ctx, d + 4, b[i]);
        ctx->fpr[0] = lfd_at(ctx, d);
        R_FSUBS(0, 0, 5); R_FDIVS(0, 0, 4);
        R_STFS(0, buf + 4 * i);
    }
}

/* a spawned particle `p` set up from the emitter (r31): scale (+0x40 / +0x44), the velocity (+0x7C,
 * `vel`), the colour for flag 0x100, the attractor (+0x4C..+0x54, strength +0x5C, flag 0x400 its mode)
 * for flag 0x200 */
static void pc_setup(CPUState* ctx, u32 f, u32 p, int vel, u32 buf, u32 w, int rev, int ab) {
    const u32 e = ctx->gpr[31];
    R_LFS(1, e + PARTICLE_SCALE_X); R_LFS(2, e + PARTICLE_SCALE_Y);
    guest_call(ctx, PSO3_TParticleCtrl_SetScaleXY, p);
    if (vel) guest_call(ctx, PSO3_TParticleCtrl_CopyVelocityTo, p, e + EMIT_DIR);
    if (mem_read16(ctx, e + EMIT_FLAGS) & 0x100) {
        pc_colour(ctx, f, buf, w, rev, ab);
        guest_call(ctx, PSO3_TParticleCtrl_MarkColorDirty, p, buf);
    }
    const u32 fl = mem_read16(ctx, e + EMIT_FLAGS);
    if (fl & 0x200) {
        R_LFS(1, e + EMIT_ATTRACT_POWER);
        guest_call(ctx, PSO3_TParticleCtrl_SetAttractor, p, rd(ctx, e + EMIT_ATTRACT_X), rd(ctx, e + EMIT_ATTRACT_Y),
                   rd(ctx, e + EMIT_ATTRACT_Z), (fl & 0x400) ? 1 : 0);
    }
}

/* ---- the second particle element update ---- */

/* a colour channel at time t (f0): rate (def `ra`) x t + base (`ba`); below r2-0x79D4 that floor as is,
 * else at most r2-0x79D8 - scaled by the fade (f1) when `fade`. Result in f`out` */
static void pe2_channel(CPUState* ctx, u32 ra, u32 ba, int fade, u32 out) {
    R_LFS(5, ra); R_LFS(4, ba);
    R_FMADDS(4, 5, 0, 4);
    R_LFS(out, GUEST_R2 - POOL_ZERO_79D4);
    if (ctx->fpr[4] < ctx->fpr[out]) return;
    R_LFS(out, GUEST_R2 - POOL_ONE_79D8);
    if (ctx->fpr[4] < ctx->fpr[out]) R_FMR(out, 4);
    if (fade) R_FMULS(out, 1, out);
}

/* ---- the second particle element render ---- */

/* the particle's position into `dst`: +0x70, plus the target offset +0x7C for `add` */
static void pe2_pos(CPUState* ctx, u32 p, u32 dst, int add) {
    if (!add) { guest_call(ctx, PSO3_Vec3_Copy, dst, p + PART_POS_X); return; }
    for (u32 i = 0; i < 3; i++) { R_LFS(1, p + PART_POS_X + 4 * i); R_LFS(0, p + PART_OFFSET_X + 4 * i); R_FADDS(0, 1, 0); R_STFS(0, dst + 4 * i); }
}

/* ---- the alternate registered particle spawner ---- */

/* spa_rand(at): rand() as a single through the signed 0x4330 magic double left at `at` */
static f64 spa_rand(CPUState* ctx, u32 at) {
    return magic_single(ctx, at, guest_call(ctx, PSO3_rand), true);
}

/* spa_int(v, at): fctiwz of v (the double left at `at`), the low word */
static s32 spa_int(CPUState* ctx, f64 v, u32 at) {
    set_both(ctx, 0, v);
    return (s32)fctiwz_to(ctx, 0, at);
}

/* spa_copy(dst, src): a single copied through lfs / stfs */
static void spa_copy(CPUState* ctx, u32 dst, u32 src) {
    R_LFS(0, src); R_STFS(0, dst);
}

/* spa_store(dst, v): a single result stored (stfs) */
static void spa_store(CPUState* ctx, u32 dst, f64 v) {
    set_both(ctx, 0, v); R_STFS(0, dst);
}

/* ---- the first particle element's constructor ---- */

/* a u32 parameter as the signed 0x4330 magic double minus the magic constant at GAME_MAGIC_S32_E:
 * the two stw pairing + fsubs fX, fX, fMagic of the original, exactly its value */
static f64 spa_u2d(CPUState* ctx, u32 at, u32 v) {
    mem_write32(ctx, at, 0x43300000u); mem_write32(ctx, at + 4, v ^ 0x80000000u);
    return lfd_at(ctx, at) - lfd_at(ctx, GAME_MAGIC_S32_E);
}

/* TEffIndirectCtrl (the indirect-texture effect controller) fields */
enum {
    INDCTL_TEX_BUF      = 0x1C,    /* the 0x1000-byte indirect texture buffer */
    INDCTL_INFO         = 0x20,    /* the current info record (INDINFO_*) */
    INDCTL_INFO_INDEX   = 0x24,    /* u8: index of the current info record */
    INDCTL_OFFSET_A     = 0x3C,    /* sine motion offset, advanced each update */
    INDCTL_OFFSET_B     = 0x40,
    INDCTL_PHASE        = 0x44,    /* u16 phase of the sine motion */
    INDCTL_UPDATE_REQ   = 0x46,    /* u16: 1 = an update was requested */
    INDCTL_AMP_A        = 0x48,    /* f32 amplitude from info s8 +1 */
    INDCTL_AMP_B        = 0x4C,    /* f32 from info s8 +2 */
    INDCTL_RANDOM       = 0x50,    /* f32 random value, redrawn every 32nd frame */
    INDCTL_TEX_SIZE     = 0x1000
};

/* one info record of the controller */
enum {
    INDINFO_SELECTOR    = 0,       /* u8: which member function runs (< 3) */
    INDINFO_AMP_A       = 1,       /* s8 */
    INDINFO_AMP_B       = 2,       /* s8 */
    INDINFO_PHASE_STEP  = 3,       /* s8: phase step per update (also the scale of the random value) */
    INDINFO_OFFSET_A_STEP = 4,     /* s8 */
    INDINFO_OFFSET_B_STEP = 5,     /* s8 */
    INDINFO_NEXT_INDEX  = 7        /* u8: becomes the controller's info index */
};

/* the table of three member-function pointers (3 words each: this adjust, vtable offset, function) */
enum { INDCTL_PTMF_TABLE = 0x80466590, INDCTL_PTMF_SIZE = 0xC, INDCTL_PTMF_WORDS = 9 };

/* stack slots */
enum { STK_IU_AMP_INT = 0x08 };
enum { STK_IC_PTMF = 0x08, STK_IC_MAGIC_A_HI = 0x30, STK_IC_MAGIC_A_LO = 0x34,
       STK_IC_MAGIC_B_HI = 0x38, STK_IC_MAGIC_B_LO = 0x3C };

/* constant pool (r2 - offset) */
enum { POOL_INDIRECT_RANDOM_SCALE = -0x5358 };           /* f32 3.0517578125e-05 (1 / 32768) */

/* PSO3_TEffIndirectCtrl_UploadAndUpdate (original: 0x8019665C, 33 ins, frame 0x20).
 * Arg r3 = effect controller. Uploads the indirect texture of the current info record
 * (PSO3_TEffIndirectCtrl_GetInfoPtr(byte +0x24), PSO3_TEffIndirectCtrl_UploadTexture), advances the
 * phase halfword (+0x44) by the s8 at info+3, runs the sine motion on the texture buffer (+0x1C) with
 * (int)float(+0x48), +0x3C, +0x40, the phase, and flushes the 0x1000-byte buffer from the data cache. */
void port_TEffIndirectCtrl_UploadAndUpdate(CPUState* ctx) {
    const u32 ctl = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    /* pick the info record for the current index and upload its texture */
    const u32 info = guest_call(ctx, PSO3_TEffIndirectCtrl_GetInfoPtr, g_u8(ctx, ctl + INDCTL_INFO_INDEX));
    guest_call(ctx, PSO3_TEffIndirectCtrl_UploadTexture, ctl, info);
    /* advance the phase by the record's phase_step, then run the sine motion on the texture buffer */
    const u32 info_rec = g_u32(ctx, ctl + INDCTL_INFO);
    const f64 amplitude = sc_lfs(ctx, ctl + INDCTL_AMP_A);
    const s32 phase_step = g_s8(ctx, info_rec + INDINFO_PHASE_STEP);
    g_w16(ctx, ctl + INDCTL_PHASE, g_u16(ctx, ctl + INDCTL_PHASE) + (u32)phase_step);
    const u32 amplitude_int = sc_ctiwz(ctx, amplitude, sp + STK_IU_AMP_INT);
    guest_call(ctx, PSO3_Obj_UpdateSineMotion, g_u32(ctx, ctl + INDCTL_TEX_BUF), g_u32(ctx, ctl + INDCTL_OFFSET_A), g_u32(ctx, ctl + INDCTL_OFFSET_B),
               amplitude_int, g_u16(ctx, ctl + INDCTL_PHASE));                  /* PSO3_Obj_UpdateSineMotion */
    /* make the buffer visible to the GPU */
    guest_call(ctx, SDK_DCFlushRange, g_u32(ctx, ctl + INDCTL_TEX_BUF), INDCTL_TEX_SIZE);
    port_frame_leave(ctx, 0x20);
}

/* PSO3_TEffIndirectCtrl_Update (original: 0x801967E4, 121 ins, frame 0x50).
 * Arg r3 = effect controller. Runs while the global 5CF4 state is active (and the mode is not 2 / 4) or
 * the request halfword (+0x46) is clear. Advances the offsets +0x3C / +0x40 by the s8 values at
 * info+4 / info+5, sets the floats +0x48 / +0x4C from the s8 at info+1 / info+2, and - every 32nd
 * frame of the counter r13-0x5BB4 - the random float +0x50 = c * rand() * s8(info+3) (c = r2-0x5358).
 * Then calls the member function selected by the byte at info+0 (when < 3) from the table of three
 * member-function pointers at 0x80466590 with the controller, copies the byte at info+7 to +0x24 and
 * requests an update (+0x46 = 1). */
void port_TEffIndirectCtrl_Update(CPUState* ctx) {
    const u32 ctl = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x50);
    const u32 ptmf_table = INDCTL_PTMF_TABLE;
    /* nothing to do while idle (state inactive or mode 2 / 4) and no update is requested */
    if (guest_call(ctx, PSO3_Global5CF4_ActiveAndModeNot2or4) == 0 && g_u16(ctx, ctl + INDCTL_UPDATE_REQ) != 0) {
        port_frame_leave(ctx, 0x50);
        return;
    }
    /* advance both sine offsets by the record's steps */
    u32 info_rec = g_u32(ctx, ctl + INDCTL_INFO);
    g_w32(ctx, ctl + INDCTL_OFFSET_A, g_u32(ctx, ctl + INDCTL_OFFSET_A) + (u32)g_s8(ctx, info_rec + INDINFO_OFFSET_A_STEP));
    info_rec = g_u32(ctx, ctl + INDCTL_INFO);
    g_w32(ctx, ctl + INDCTL_OFFSET_B, g_u32(ctx, ctl + INDCTL_OFFSET_B) + (u32)g_s8(ctx, info_rec + INDINFO_OFFSET_B_STEP));
    /* amplitudes: the record's s8 values as floats (signed 0x4330 magic doubles) */
    g_w32(ctx, sp + STK_IC_MAGIC_A_HI, 0x43300000u);
    g_w32(ctx, sp + STK_IC_MAGIC_B_HI, 0x43300000u);
    info_rec = g_u32(ctx, ctl + INDCTL_INFO);
    sc_stfs(ctx, ctl + INDCTL_AMP_A, sc_bias_s(ctx, sp + STK_IC_MAGIC_A_HI, (u32)g_s8(ctx, info_rec + INDINFO_AMP_A)));
    info_rec = g_u32(ctx, ctl + INDCTL_INFO);
    sc_stfs(ctx, ctl + INDCTL_AMP_B, sc_bias_s(ctx, sp + STK_IC_MAGIC_B_HI, (u32)g_s8(ctx, info_rec + INDINFO_AMP_B)));
    /* the three member-function pointers (3 words each) are copied into the frame at sp+8 (the original
     * first copies 9 words from 0x80411820 to the same place, overwritten at once) */
    for (u32 i = 0; i < INDCTL_PTMF_WORDS; i++)
        g_w32(ctx, sp + STK_IC_PTMF + i * 4, g_u32(ctx, ptmf_table + i * 4));
    /* every 32nd tick: a new random value = (1 / 32768) * rand() * scale */
    if ((g_u32(ctx, G_GAME_FIGURE_TICK) & 0x1F) == 0) {
        const u32 rand_value = guest_call(ctx, SDK_rand);
        info_rec = g_u32(ctx, ctl + INDCTL_INFO);
        g_w32(ctx, sp + STK_IC_MAGIC_B_LO, rand_value ^ 0x80000000u);
        const s32 scale_s8 = g_s8(ctx, info_rec + INDINFO_PHASE_STEP);
        g_w32(ctx, sp + STK_IC_MAGIC_B_HI, 0x43300000u);
        g_w32(ctx, sp + STK_IC_MAGIC_A_LO, (u32)scale_s8 ^ 0x80000000u);
        const f64 rand_scale_k = sc_pl(ctx, POOL_INDIRECT_RANDOM_SCALE);
        const f64 rand_f = (f64)(f32)(f64)(s32)rand_value;
        /* amplitudes: the record's s8 values as floats (signed 0x4330 magic doubles) */
    g_w32(ctx, sp + STK_IC_MAGIC_A_HI, 0x43300000u);
        const f64 scale_f = (f64)(f32)(f64)scale_s8;
        const f64 scaled = sc_fmuls(rand_scale_k, rand_f);
        sc_stfs(ctx, ctl + INDCTL_RANDOM, sc_fmuls(scale_f, scaled));
    }
    /* run the member function the record selects (selector < 3) on the controller */
    info_rec = g_u32(ctx, ctl + INDCTL_INFO);
    const u32 selector = g_u8(ctx, info_rec);
    if (selector < 3) {
        const u32 ptmf = sp + STK_IC_PTMF + selector * INDCTL_PTMF_SIZE;
        const u32 self = ctl + g_u32(ctx, ptmf);
        const s32 voff = g_s32(ctx, ptmf + 4);
        u32 fn = g_u32(ctx, ptmf + 8);
        if (voff >= 0)
            fn = g_u32(ctx, g_u32(ctx, self + fn) + (u32)voff);
        ctx->gpr[12] = fn;
        guest_call(ctx, fn, self);
    }
    /* switch to the next record and request an update */
    info_rec = g_u32(ctx, ctl + INDCTL_INFO);
    g_w8(ctx, ctl + INDCTL_INFO_INDEX, g_u8(ctx, info_rec + INDINFO_NEXT_INDEX));
    guest_call(ctx, PSO3_TEffIndirectCtrl_RequestUpdate, ctl);
    port_frame_leave(ctx, 0x50);
}

/* =====================================================================================
 *  Sine motion table, AdSelectCur menu cursor
 * ===================================================================================== */

/* PSO3_TEffIndirectCtrl_UploadTexture(obj, src) (original: 0x80196A3C, 16 ins): copies 0x1000 bytes
 * from `src` to the buffer pointer at obj+0x1c (memmove) and flushes that buffer from the data cache
 * (DCFlushRange). */
void port_TEffIndirectCtrl_UploadTexture(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    const u32 buf = g_u32(ctx, obj + INDCTL_TEX_BUF);
    guest_call(ctx, K_memmove, buf, ctx->gpr[4], INDCTL_TEX_SIZE);
    ctx->gpr[3] = guest_call(ctx, K_DCFlushRange, g_u32(ctx, obj + INDCTL_TEX_BUF), INDCTL_TEX_SIZE);
}

/* TEffClitical fields */
enum {
    CLIT_POS        = 0x20,    /* translation vector */
    CLIT_MATERIAL   = 0x2C,    /* constant material */
    CLIT_SCALE_X    = 0x3C,
    CLIT_SCALE_Y    = 0x40,
    CLIT_SCALE_Z    = 0x44,
    CLIT_COPY_COUNT = 0x70     /* the copy op's last argument is this + 1 */
};
enum { CLIT_TEXLIST = 0x80435E78, CLIT_COPY_DATA = G_TECHNIC_TEXLIST, STK_CLIT_COPY_OP = 0x08, CLIT_RENDER_FLAG = 0x10 };
enum { CAMERA_YAW = 0x194, CAMERA_ANGLE_X = 0x190 };    /* camera object: the Y angle */

/* PSO3_TEffClitical_Render(this) (original: 0x80030684, 54 ins): resets Z state, builds a copy op in
 * the frame (InitCopyOp(sp+8, 0x80435E78, 0x8045983C, 0, +0x70 + 1)), sets render-flag bit 0x10
 * (old flags kept in SMALL_DATA(-0x58a8)), disables fog, sets the constant material (+0x2c), copies the
 * vector to the source, draws the env-mapped model at **SMALL_DATA(-0x5cd8) with the camera's Y angle
 * (+0x194 of SMALL_DATA(-0x5db8)) at translation +0x20 and scale (+0x3c, +0x40, +0x44), copies the vector
 * back, restores flags, re-enables fog and the alpha/Z state.  Host-side effect: draws. */
void port_TEffClitical_Render(CPUState* ctx) {
    enum { FRAME = 0x20 };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    /* reset the Z state and prepare the copy op for the vector pair */
    guest_call(ctx, K_Gfx_ResetZState);
    guest_call(ctx, PSO3_TEffClitical_InitCopyOp, sp + STK_CLIT_COPY_OP, CLIT_TEXLIST, CLIT_COPY_DATA, 0, g_u32(ctx, self + CLIT_COPY_COUNT) + 1);
    /* render flag 0x10 on (old flags saved), no fog, constant material */
    {
        const u32 flags = g_u32(ctx, G_NJ_RENDER_MODE);
        g_w32(ctx, G_GAME_SAVED_RENDER_MODE, flags);
        g_w32(ctx, G_NJ_RENDER_MODE, flags | CLIT_RENDER_FLAG);
    }
    guest_call(ctx, K_Fog_Disable);
    guest_call(ctx, K_Nj_SetConstantMaterial, self + CLIT_MATERIAL);
    guest_call(ctx, PSO3_TEffClitical_CopyVecToSrc, sp + STK_CLIT_COPY_OP);
    /* draw the env-mapped model at the effect's position, scale and the camera yaw */
    guest_call(ctx, K_Nj_PushMatrix);
    guest_call(ctx, K_Nj_SetTexList, CLIT_TEXLIST);
    guest_call(ctx, K_Nj_Translate, self + CLIT_POS);
    guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, g_u32(ctx, G_GAME_CAMERA_OBJ) + CAMERA_YAW));
    setf(ctx, 1, lfs(ctx, self + CLIT_SCALE_X));
    setf(ctx, 2, lfs(ctx, self + CLIT_SCALE_Y));
    setf(ctx, 3, lfs(ctx, self + CLIT_SCALE_Z));
    guest_call(ctx, K_Nj_Scale, 0);
    guest_call(ctx, K_Nj_DrawObjectEnvMap, g_u32(ctx, g_u32(ctx, G_EFFECT_FILE_ENTRY)));
    guest_call(ctx, K_Nj_PopMatrix);
    /* copy the vector back, restore flags, fog and the alpha / Z state */
    guest_call(ctx, PSO3_TEffClitical_CopyVecToDst, sp + STK_CLIT_COPY_OP);
    g_w32(ctx, G_NJ_RENDER_MODE, g_u32(ctx, G_GAME_SAVED_RENDER_MODE));
    guest_call(ctx, K_Fog_Enable);
    guest_call(ctx, K_Gx_ApplyAlphaZState);
    port_frame_leave(ctx, FRAME);
}

/* TEffStarLight2D fields */
enum {
    RAY_BASE_ALPHA  = 0x40,    /* u8 */
    RAY_COLOUR      = 0x41,    /* u8 r, g, b */
    RAY_NO_BLEND    = 0x44,    /* 0 = set the default alpha blend before drawing */
    RAY_ALPHA_STEP  = 0x48     /* f32 alpha added per ray index */
};
/* stack slots of DrawRay: magic doubles (hi, lo words), the strip descriptor, colours, vertices */
enum {
    STK_RAY_IDX_HI = 0x50, STK_RAY_IDX_LO = 0x54, STK_RAY_BASE_A_HI = 0x58, STK_RAY_BASE_A_LO = 0x5C,
    STK_RAY_IDX1_HI = 0x60, STK_RAY_IDX1_LO = 0x64, STK_RAY_BASE_B_HI = 0x68, STK_RAY_BASE_B_LO = 0x6C,
    STK_RAY_DESC = 0x20, STK_RAY_VERTS = 0x30, STK_RAY_COLOURS = 0x10, STK_RAY_COL1 = 0x0C, STK_RAY_COL2 = 0x08
};
/* strip descriptor: vertex array, colour array, 0, count */
enum { RAYDESC_VERTS = 0, RAYDESC_COLOURS = 4, RAYDESC_ZERO = 8, RAYDESC_COUNT = 0xC };
/* constant pool (r2 + offset) */
enum { POOL_RAY_ALPHA_MIN = -0x7AB8, POOL_RAY_ALPHA_MAX = -0x7AB4, POOL_RAY_STRIP_Z = -0x7AB0 };   /* f32 0.0, 255.0, -15.0 */
#define RAY_MAGIC_S32 G_RAY_MAGIC_S32    /* f64 0x4330000080000000: signed int-to-float magic */
#define RAY_MAGIC_U32 G_RAY_MAGIC_U32    /* f64 0x4330000000000000: unsigned int-to-float magic */

/* PSO3_TEffStarLight2D_DrawRay(this, a, b, c, d, index) (original: 0x80032C04, 132 ins): draws one
 * 4-vertex ray strip between the point pairs a, b (x, y each) and c, d.  The two alpha values are
 * index * this->+0x48 + (u8 at +0x40) and (index + 1) * ... , clamped to the pool range
 * [-0x7ab8, -0x7ab4] and truncated to bytes: the first two vertices get alpha1, the last two
 * alpha2, all with RGB from +0x41..+0x43.  When this->+0x44 is 0 the default alpha blend is set
 * first.  The strip (descriptor at sp+0x20, vertices sp+0x30, colours sp+0x10) goes to
 * Gfx_DrawColoredStripRGBA(desc, 4, 7, pool -0x7ab0).  Host-side effect: draws. */
void port_TEffStarLight2D_DrawRay(CPUState* ctx) {
    enum { FRAME = 0xB0 };
    const u32 self = ctx->gpr[3], point_a = ctx->gpr[4], point_b = ctx->gpr[5], point_c = ctx->gpr[6], point_d = ctx->gpr[7];
    const u32 ray_index = ctx->gpr[8];
    const u32 sp = port_frame_enter(ctx, FRAME);
    /* both alphas = (index [+ 1]) * step + base alpha, as floats via the magic doubles */
    const u32 base = g_u8(ctx, self + RAY_BASE_ALPHA);
    f64 f31 = lfs(ctx, CONST_POOL(POOL_RAY_ALPHA_MIN)), f30;
    const f64 f4 = lfd(ctx, RAY_MAGIC_S32), f2 = lfd(ctx, RAY_MAGIC_U32);
    g_w32(ctx, sp + STK_RAY_IDX_LO, ray_index ^ 0x80000000u);
    g_w32(ctx, sp + STK_RAY_IDX_HI, 0x43300000u);
    g_w32(ctx, sp + STK_RAY_BASE_A_LO, base);
    g_w32(ctx, sp + STK_RAY_IDX1_LO, (ray_index + 1) ^ 0x80000000u);
    f64 f3 = fsubs(lfd(ctx, sp + STK_RAY_IDX_HI), f4);
    const f64 f5 = lfs(ctx, self + RAY_ALPHA_STEP);
    g_w32(ctx, sp + STK_RAY_BASE_A_HI, 0x43300000u);
    f64 f1 = fsubs(lfd(ctx, sp + STK_RAY_BASE_A_HI), f2);
    g_w32(ctx, sp + STK_RAY_IDX1_HI, 0x43300000u);
    f3 = fmadds(ctx, f3, f5, f1);
    g_w32(ctx, sp + STK_RAY_BASE_B_LO, base);
    f1 = fsubs(lfd(ctx, sp + STK_RAY_IDX1_HI), f4);
    g_w32(ctx, sp + STK_RAY_BASE_B_HI, 0x43300000u);
    f64 f0 = fsubs(lfd(ctx, sp + STK_RAY_BASE_B_HI), f2);
    f0 = fmadds(ctx, f1, f5, f0);
    /* clamp both alpha values into [A, B] (pool -0x7ab8 .. -0x7ab4) */
    if (f3 < f31) { /* stays A */ }
    else { f31 = lfs(ctx, CONST_POOL(POOL_RAY_ALPHA_MAX)); if (f3 < f31) f31 = f3; }
    f30 = lfs(ctx, CONST_POOL(POOL_RAY_ALPHA_MIN));
    if (f0 < f30) { /* stays A */ }
    else { f30 = lfs(ctx, CONST_POOL(POOL_RAY_ALPHA_MAX)); if (f0 < f30) f30 = f0; }
    /* default alpha blend when requested, then fill the colours and vertices of the strip */
    if (g_u32(ctx, self + RAY_NO_BLEND) == 0) guest_call(ctx, K_Nj_SetAlphaBlendDefault);
    const u32 r = g_u8(ctx, self + RAY_COLOUR), g = g_u8(ctx, self + RAY_COLOUR + 1), b = g_u8(ctx, self + RAY_COLOUR + 2);
    const u32 verts = sp + STK_RAY_VERTS, colours = sp + STK_RAY_COLOURS;
    const u32 a1 = ctiwz(ctx, f31, sp + STK_RAY_BASE_B_HI);
    g_w32(ctx, sp + STK_RAY_DESC + RAYDESC_VERTS, verts);
    const u32 a2 = ctiwz(ctx, f30, sp + STK_RAY_IDX1_HI);
    g_w32(ctx, sp + STK_RAY_DESC + RAYDESC_COLOURS, colours);
    g_w32(ctx, sp + STK_RAY_DESC + RAYDESC_ZERO, 0);
    g_w32(ctx, sp + STK_RAY_DESC + RAYDESC_COUNT, 4);
    g_w8(ctx, sp + STK_RAY_COL1, a1);
    stfs(ctx, verts + 0x00, lfs(ctx, point_a + 0));
    g_w8(ctx, sp + STK_RAY_COL1 + 1, r);
    stfs(ctx, verts + 0x04, lfs(ctx, point_a + 4));
    g_w8(ctx, sp + STK_RAY_COL1 + 2, g);
    g_w8(ctx, sp + STK_RAY_COL1 + 3, b);
    const u32 colour_word1 = g_u32(ctx, sp + STK_RAY_COL1);
    g_w32(ctx, colours + 0x00, colour_word1);
    g_w8(ctx, sp + STK_RAY_COL2, a2);
    stfs(ctx, verts + 0x08, lfs(ctx, point_b + 0));
    g_w8(ctx, sp + STK_RAY_COL2 + 1, r);
    stfs(ctx, verts + 0x0c, lfs(ctx, point_b + 4));
    g_w8(ctx, sp + STK_RAY_COL2 + 2, g);
    g_w32(ctx, colours + 0x04, colour_word1);
    g_w8(ctx, sp + STK_RAY_COL2 + 3, b);
    const u32 colour_word2 = g_u32(ctx, sp + STK_RAY_COL2);
    stfs(ctx, verts + 0x10, lfs(ctx, point_c + 0));
    stfs(ctx, verts + 0x14, lfs(ctx, point_c + 4));
    g_w32(ctx, colours + 0x08, colour_word2);
    stfs(ctx, verts + 0x18, lfs(ctx, point_d + 0));
    stfs(ctx, verts + 0x1c, lfs(ctx, point_d + 4));
    g_w32(ctx, colours + 0x0c, colour_word2);
    /* draw the strip (f1 = Z of the strip) */
    setf(ctx, 1, lfs(ctx, CONST_POOL(POOL_RAY_STRIP_Z)));
    guest_call(ctx, K_Gfx_DrawColoredStripRGBA, sp + STK_RAY_DESC, 4, 7);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TEffStarLight2D_Render(this) (original: 0x80032E14, 39 ins): walks the effect's node list
 * (this->+0x14, next at +0xc); for every node with a successor, when both the node and its
 * successor are alive (TObject_IsAliveChain) draws a ray between them
 * (DrawRay(this, n+0x20, n+0x28, s+0x28, s+0x20, running index)); ends with the src-alpha blend.
 * Host-side effect: draws. */
void port_TEffStarLight2D_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 idx = 0;
    for (u32 n = g_u32(ctx, self + TOBJ_CHILD); n != 0; n = g_u32(ctx, n + TOBJ_NEXT)) {
        const u32 next = g_u32(ctx, n + TOBJ_NEXT);
        if (next == 0) continue;
        if (guest_call(ctx, K_TObject_IsAliveChain, n) == 0) continue;
        if (guest_call(ctx, K_TObject_IsAliveChain, next) == 0) continue;
        guest_call(ctx, K_StarLight2D_DrawRay, self, n + RAYNODE_POINT_A, n + RAYNODE_POINT_B, next + RAYNODE_POINT_B, next + RAYNODE_POINT_A, idx);
        idx++;
    }
    guest_call(ctx, K_Nj_SetBlendSrcAlpha);
}

/* PSO3_TObjParticle_Render(this) (original: 0x800BDDD0, 15 ins): checks TObject_IsAliveChain(this) and,
 * when alive, reads the +0x90 word and compares it with 0 - nothing is drawn (the original body is
 * empty after the test). */
void port_TObjParticle_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (guest_call(ctx, K_TObject_IsAliveChain, self) != 0) (void)g_u32(ctx, self + OBJPARTICLE_UI);
}

/* ---- the particle element render ---- */

/* PSO3_ParticleElem0_Render(p) (original: 0x8003846C): one particle (while its owner chain lives).
 * Size (+0x88 / +0x8C) from the base size +0x28 / +0x2C: element flag 4 (+0x20 -> +0x88) = stretched
 * along its velocity +0xD4 - both ends projected, the screen angle (atan2 x GAME_PARTICLE_ANGLE_SCALE)
 * to +0x96, the size = the element's +0x64 / +0x68 x the speed; flag 0x40 = faded by how much it faces
 * the camera (three axes GAME_PARTICLE_AXES turned by its +0x9C and the camera's +0x194 / +0x190
 * yaws, dotted; a negative dot x pool r2-0x7A18; +0x24 bit 8 / 4 keep one side); else as is. Then
 * x the scale +0xA4 / +0xA8. Drawn by +0x24 bits: 0x200 a 3D model (+0xB0, texture list +0xB4,
 * motion +0xB8 at frame +0xBC) facing its velocity, 0x2000 / 0x400 a billboard (indirect / plain),
 * 0x800 an additive 2D glow, else queued on quad-sprite batch GAME_QUAD_BATCHES[+0x1C] (+0x36 for
 * the element flag 0x20 set). */
void port_ParticleElem0_Render(CPUState* ctx) {
    const u32 p = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x90);
    port_save_fpr(ctx, f + 0x80, 31);
    const f64 s31f = ctx->fpr[31];
    u32 s[2];
    stmw(ctx, f + 0x78, 30, s);
    ctx->gpr[31] = p;
    if (guest_call(ctx, PSO3_TObject_IsAliveChain, p) == 0) goto out;
    {
        const u32 fl88 = mem_read8(ctx, rd(ctx, p + PART_ELEM) + PARTELEM_FLAGS);
        /* size: stretched along the velocity (flag 4), faded by facing (flag 0x40) or the plain base size */
        if (fl88 & 4) {
            if (mem_read16(ctx, p + PART_FLAGS) & 0x10) {
                for (u32 i = 0; i < 3; i++) { R_LFS(1, p + PART_POS_X + 4 * i); R_LFS(0, p + PART_OFFSET_X + 4 * i); R_FADDS(0, 1, 0); R_STFS(0, f + STK_E0R_HEAD + 4 * i); }
            } else guest_call(ctx, PSO3_Vec3_Copy, f + STK_E0R_HEAD, p + PART_POS_X);
            R_LFS(1, f + STK_E0R_HEAD); R_LFS(0, p + PART_AUX_VEC); R_LFS(2, f + STK_E0R_HEAD + 4); R_FADDS(0, 1, 0); R_LFS(1, f + STK_E0R_HEAD + 8);
            R_STFS(0, f + STK_E0R_TAIL); R_LFS(0, p + PART_AUX_VEC + 4); R_FADDS(0, 2, 0); R_STFS(0, f + STK_E0R_TAIL + 4);
            R_LFS(0, p + PART_AUX_VEC + 8); R_FADDS(0, 1, 0); R_STFS(0, f + STK_E0R_TAIL + 8);
            guest_call(ctx, PSO3_Nj_Vec3_Length, p + PART_AUX_VEC);
            R_FMR(31, 1);
            guest_call(ctx, PSO3_Nj_ProjectToScreen, 0, f + STK_E0R_HEAD, f + STK_E0R_SCREEN_HEAD);
            guest_call(ctx, PSO3_Nj_ProjectToScreen, 0, f + STK_E0R_TAIL, f + STK_E0R_SCREEN_TAIL);
            R_LFS(2, f + STK_E0R_SCREEN_TAIL); R_LFS(0, f + STK_E0R_SCREEN_HEAD); R_LFS(1, f + STK_E0R_SCREEN_TAIL + 4); R_FSUBS(2, 2, 0); R_LFS(0, f + STK_E0R_SCREEN_HEAD + 4); R_FSUBS(1, 1, 0);
            R_STFS(2, f + STK_E0R_SCREEN_TAIL); R_STFS(1, f + STK_E0R_SCREEN_TAIL + 4);
            guest_call(ctx, PSO3_atan2f);
            { union { u64 u; f64 d; } k = { ((u64)rd(ctx, GAME_PARTICLE_ANGLE_SCALE) << 32) | rd(ctx, GAME_PARTICLE_ANGLE_SCALE + 4) };
              ctx->fpr[0] = k.d * ctx->fpr[1]; }                                  /* fmul (double, ps0 only) */
            u64 r = 0;
            if (!ppc_fctiw(ctx, ctx->fpr[0], true, &r)) port_branch("ParticleElem0: float conversion refused");
            { union { u64 u; f64 d; } x = { r }; ctx->fpr[0] = x.d; }
            mem_write32(ctx, f + STK_E0R_CVT, (u32)(r >> 32)); mem_write32(ctx, f + STK_E0R_CVT + 4, (u32)r);
            mem_write16(ctx, p + PART_SPIN, (u16)r);
            R_LFS(0, rd(ctx, p + PART_ELEM) + PDEF_E0_STREAK_W); R_FMULS(0, 0, 31); R_STFS(0, p + PART_DRAW_W);
            R_LFS(0, rd(ctx, p + PART_ELEM) + PDEF_E0_STREAK_H); R_FMULS(0, 0, 31); R_STFS(0, p + PART_DRAW_H);
        } else if (fl88 & 0x40) {
            static const u32 dst[9] = { STK_E0R_AXIS_B, STK_E0R_AXIS_B + 4, STK_E0R_AXIS_B + 8, STK_E0R_AXIS_C, STK_E0R_AXIS_C + 4, STK_E0R_AXIS_C + 8, STK_E0R_AXIS_A, STK_E0R_AXIS_A + 4, STK_E0R_AXIS_A + 8 };
            static const u32 src[9] = { 0, 4, 8, 0xC, 0x10, 0x14, 0x18, 0x1C, 0x20 };
            for (u32 i = 0; i < 9; i++) mem_write32(ctx, f + dst[i], rd(ctx, GAME_PARTICLE_AXES + src[i]));
            const u32 vecs[3] = { f + STK_E0R_AXIS_A, f + STK_E0R_AXIS_B, f + STK_E0R_AXIS_C };
            for (u32 i = 0; i < 3; i++) {
                guest_call(ctx, PSO3_Nj_PushMatrixFrom, NJ_ENVMAP_MATRIX);
                const u32 yaw = i == 0 ? rd(ctx, p + PART_ROT_Y) : rd(ctx, rd(ctx, GAME_CAMERA_OBJ) + (i == 1 ? CAMERA_YAW : CAMERA_ANGLE_X));
                guest_call(ctx, PSO3_Nj_RotateY, 0, yaw);
                guest_call(ctx, PSO3_Nj_CalcVectorCur, vecs[i], vecs[i]);
                guest_call(ctx, PSO3_Nj_PopMatrix);
            }
            guest_call(ctx, PSO3_Nj_Vec3_Dot, f + STK_E0R_AXIS_A, f + STK_E0R_AXIS_B);
            R_FMR(31, 1);
            guest_call(ctx, PSO3_Nj_Vec3_Dot, f + STK_E0R_AXIS_A, f + STK_E0R_AXIS_C);
            R_LFS(0, GUEST_R2 - POOL_ZERO_7A38);
            if (ctx->fpr[1] < ctx->fpr[0]) { R_LFS(0, GUEST_R2 - POOL_MINUS_ONE); R_FMULS(1, 1, 0); }
            R_LFS(0, GUEST_R2 - POOL_ZERO_7A38);
            if (ctx->fpr[31] < ctx->fpr[0]) { R_LFS(0, GUEST_R2 - POOL_MINUS_ONE); R_FMULS(31, 31, 0); }
            const u32 fl = mem_read16(ctx, p + PART_FLAGS);
            if (fl & 8) {
                R_LFS(0, p + PART_SIZE_X); R_STFS(0, p + PART_DRAW_W); R_LFS(0, p + PART_SIZE_Y); R_FMULS(0, 0, 1); R_STFS(0, p + PART_DRAW_H);
            } else if (fl & 4) {
                R_LFS(0, p + PART_SIZE_X); R_FMULS(0, 0, 31); R_STFS(0, p + PART_DRAW_W); R_LFS(0, p + PART_SIZE_Y); R_STFS(0, p + PART_DRAW_H);
            } else {
                R_LFS(0, p + PART_SIZE_X); R_FMULS(0, 0, 31); R_STFS(0, p + PART_DRAW_W); R_LFS(0, p + PART_SIZE_Y); R_FMULS(0, 0, 1); R_STFS(0, p + PART_DRAW_H);
            }
        } else {
            R_LFS(0, p + PART_SIZE_X); R_STFS(0, p + PART_DRAW_W); R_LFS(0, p + PART_SIZE_Y); R_STFS(0, p + PART_DRAW_H);
        }
    }
    /* apply the scale to the drawn size */
    R_LFS(1, p + PART_DRAW_W); R_LFS(0, p + PART_SCALE_X); R_FMULS(0, 1, 0); R_STFS(0, p + PART_DRAW_W);
    R_LFS(1, p + PART_DRAW_H); R_LFS(0, p + PART_SCALE_Y); R_FMULS(0, 1, 0); R_STFS(0, p + PART_DRAW_H);
    {
        const u32 fl = mem_read16(ctx, p + PART_FLAGS);
        /* draw by flag: 0x200 3D model, 0x2000 / 0x400 billboard, 0x800 additive glow, else a queued quad sprite */
        if (fl & 0x200) {
            if (guest_call(ctx, PSO3_SplitScreen_IsActive) != 0 && (mem_read16(ctx, p + PART_FLAGS) & 0x400)) goto out;
            if (!rd(ctx, p + PART_TEXLIST) || !rd(ctx, p + PART_MODEL)) goto out;
            R_LFS(1, p + PART_POS_X); R_LFS(0, p + PART_OFFSET_X); R_FADDS(0, 1, 0); R_STFS(0, f + STK_E0R_POS);
            R_LFS(1, p + PART_POS_Y); R_LFS(0, p + PART_OFFSET_Y); R_FADDS(0, 1, 0); R_STFS(0, f + STK_E0R_POS + 4);
            R_LFS(1, p + PART_POS_Z); R_LFS(0, p + PART_OFFSET_Z); R_FADDS(0, 1, 0);
            mem_write32(ctx, f + STK_E0R_ANGLE_X, rd(ctx, GAME_PARTICLE_ANGLES0)); mem_write32(ctx, f + STK_E0R_ANGLE_Y, rd(ctx, GAME_PARTICLE_ANGLES0 + 4));
            R_STFS(0, f + STK_E0R_POS + 8); mem_write32(ctx, f + STK_E0R_ANGLE_Z, rd(ctx, GAME_PARTICLE_ANGLES0 + 8));
            guest_call(ctx, PSO3_Vec3_ToAngles, p + PART_AUX_VEC, f + STK_E0R_ANGLE_X, f + STK_E0R_ANGLE_Z);
            guest_call(ctx, PSO3_Nj_PushMatrix);
            guest_call(ctx, PSO3_Nj_Translate, f + STK_E0R_POS);
            R_LFS(1, p + PART_DRAW_W); R_FMR(2, 1); R_FMR(3, 1);
            guest_call(ctx, PSO3_Nj_Scale, 0);
            guest_call(ctx, PSO3_Nj_RotateZ, 0, rd(ctx, f + STK_E0R_ANGLE_Z));
            guest_call(ctx, PSO3_Nj_RotateX, 0, rd(ctx, f + STK_E0R_ANGLE_X));
            if (mem_read16(ctx, p + PART_FLAGS) & 0x1000) {
                const u32 cam = rd(ctx, GAME_CAMERA_OBJ);
                if (cam) guest_call(ctx, PSO3_Nj_RotateY, 0, rd(ctx, cam + CAMERA_YAW));
            } else {
                guest_call(ctx, PSO3_Nj_RotateY, 0, rd(ctx, f + STK_E0R_ANGLE_Y));
                guest_call(ctx, PSO3_Nj_RotateY, 0, (u32)(s32)(s16)mem_read16(ctx, p + PART_SPIN));
            }
            if (mem_read16(ctx, p + PART_FLAGS) & 0x400) { R_LFS(1, GUEST_R2 - POOL_1_33_7A14); guest_call(ctx, PSO3_Shadow_SetupProjection); }
            guest_call(ctx, PSO3_Fog_Disable);
            if (mem_read16(ctx, p + PART_FLAGS) & 0x400) guest_call(ctx, PSO3_Gfx_SetupShadowTev, 0);
            else {
                const u32 mode = rd(ctx, NJ_RENDER_MODE);
                mem_write32(ctx, GAME_SAVED_RENDER_MODE, mode);
                mem_write32(ctx, NJ_RENDER_MODE, mode | 0x8021);
                const u32 bit0 = guest_call(ctx, PSO3_TBillboardSprite_IsTexFlagBit0, p);
                guest_call(ctx, PSO3_TBillboardSprite_SetupMaterialColor, p, (s32)bit0 != 0 ? 1 : 0);
            }
            guest_call(ctx, PSO3_Nj_SetTexList, rd(ctx, p + PART_TEXLIST));
            guest_call(ctx, PSO3_Nj_SetModel, 3);
            if (rd(ctx, p + PART_MOTION)) { R_LFS(1, p + PART_MOTION_FRAME); guest_call(ctx, PSO3_Nj_DrawMotion, rd(ctx, p + PART_MODEL), rd(ctx, p + PART_MOTION)); }
            else guest_call(ctx, PSO3_Nj_DrawObject, rd(ctx, p + PART_MODEL));
            if (mem_read16(ctx, p + PART_FLAGS) & 0x400) guest_call(ctx, PSO3_Stub_Return0_Thunk);
            else mem_write32(ctx, NJ_RENDER_MODE, rd(ctx, GAME_SAVED_RENDER_MODE));
            guest_call(ctx, PSO3_Call38af88With804a07d8);
            guest_call(ctx, PSO3_Fog_Enable);
            guest_call(ctx, PSO3_Nj_PopMatrix);
        } else if (fl & 0x2000) {
            guest_call(ctx, PSO3_TBillboardSprite_DrawBillboardIndirect, p);
        } else if (fl & 0x800) {
            const u32 k = mem_read16(ctx, p + PART_KIND) + ((mem_read8(ctx, rd(ctx, p + PART_ELEM) + PARTELEM_FLAGS) & 0x20) ? PARTELEM_KIND2_OFFSET : 0);
            ctx->gpr[30] = k;
            guest_call(ctx, PSO3_Gx_SetZModeAndCompLoc);
            guest_call(ctx, PSO3_Ui_DrawAdditiveGlow2D, p, k);
            guest_call(ctx, PSO3_Gx_ApplyAlphaZState);
        } else if (fl & 0x400) {
            guest_call(ctx, PSO3_TBillboardSprite_DrawBillboard, p);
        } else {
            const u32 k = mem_read16(ctx, p + PART_KIND) + ((mem_read8(ctx, rd(ctx, p + PART_ELEM) + PARTELEM_FLAGS) & 0x20) ? PARTELEM_KIND2_OFFSET : 0);
            guest_call(ctx, PSO3_QuadSprite_PushInstance, rd(ctx, GAME_QUAD_BATCHES + k * 4), p + PART_QUAD);
        }
    }
out:
    ctx->ps1[31] = g_f32(ctx, f + 0x8C); ctx->fpr[31] = s31f;
    lmw(ctx, 30, s);
    port_frame_leave(ctx, 0x90);
}

/* ---- the second particle render, the camera front test, the geyser render ---- */

/* PSO3_ParticleElem1_Render(p) (original: 0x80039CB8): a pulsing particle (while its owner chain
 * lives): size = base (+0x28 / +0x2C) x (pool r2-0x7A08 +/- the element's +0x70 x cos(+0xEC)),
 * x the scale +0xA4 / +0xA8. Drawn as ParticleElem0_Render does - a 3D model (+0x24 bit 0x200;
 * rotated Z / X / Y by +0xA0 / +0x98 / +0x9C, then +0x96 and the camera yaw for bit 0x1000; the
 * shadow projection for bit 0x400 is set with fog off, and fog is turned back on before the draw,
 * as the original), a billboard (0x2000 indirect, 0x400 plain), or queued on a quad-sprite batch. */
void port_ParticleElem1_Render(CPUState* ctx) {
    const u32 p = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x20);
    mem_write32(ctx, f + 0x1C, ctx->gpr[31]);
    const u32 s31 = ctx->gpr[31];
    ctx->gpr[31] = p;
    if (guest_call(ctx, PSO3_TObject_IsAliveChain, p) == 0) goto out;
    guest_call(ctx, PSO3_Nj_Cos, rd(ctx, p + PART_ANGLE));
    {
        const u32 el = rd(ctx, p + PART_ELEM);
        R_LFS(0, GUEST_R2 - POOL_ONE_7A08); R_LFS(3, el + PDEF_WOBBLE_SIZE); R_LFS(2, p + PART_SIZE_X); R_FMULS(3, 3, 1);
        R_FADDS(1, 0, 3); R_FSUBS(0, 0, 3); R_FMULS(1, 2, 1); R_STFS(1, p + PART_DRAW_W);
        R_LFS(1, p + PART_SIZE_Y); R_FMULS(0, 1, 0); R_STFS(0, p + PART_DRAW_H);
    }
    R_LFS(1, p + PART_DRAW_W); R_LFS(0, p + PART_SCALE_X); R_FMULS(0, 1, 0); R_STFS(0, p + PART_DRAW_W);
    R_LFS(1, p + PART_DRAW_H); R_LFS(0, p + PART_SCALE_Y); R_FMULS(0, 1, 0); R_STFS(0, p + PART_DRAW_H);
    {
        const u32 fl = mem_read16(ctx, p + PART_FLAGS);
        if (fl & 0x200) {
            if (guest_call(ctx, PSO3_SplitScreen_IsActive) != 0 && (mem_read16(ctx, p + PART_FLAGS) & 0x400)) goto out;
            if (!rd(ctx, p + PART_TEXLIST) || !rd(ctx, p + PART_MODEL)) goto out;
            for (u32 i = 0; i < 3; i++) { R_LFS(1, p + PART_POS_X + 4 * i); R_LFS(0, p + PART_OFFSET_X + 4 * i); R_FADDS(0, 1, 0); R_STFS(0, f + STK_E1R_POS + 4 * i); }
            guest_call(ctx, PSO3_Nj_PushMatrix);
            guest_call(ctx, PSO3_Nj_Translate, f + STK_E1R_POS);
            R_LFS(1, p + PART_DRAW_W); R_FMR(2, 1); R_FMR(3, 1);
            guest_call(ctx, PSO3_Nj_Scale, 0);
            guest_call(ctx, PSO3_Nj_RotateZ, 0, rd(ctx, p + PART_ROT_Z));
            guest_call(ctx, PSO3_Nj_RotateX, 0, rd(ctx, p + PART_ROT_X));
            guest_call(ctx, PSO3_Nj_RotateY, 0, rd(ctx, p + PART_ROT_Y));
            mem_write32(ctx, GAME_SAVED_RENDER_MODE, rd(ctx, NJ_RENDER_MODE));
            if (mem_read16(ctx, p + PART_FLAGS) & 0x400) {
                guest_call(ctx, PSO3_Fog_Disable);
                R_LFS(1, GUEST_R2 - POOL_1_33_79F0);
                guest_call(ctx, PSO3_Shadow_SetupProjection);
            }
            guest_call(ctx, PSO3_Nj_RotateY, 0, (u32)(s32)(s16)mem_read16(ctx, p + PART_SPIN));
            if (mem_read16(ctx, p + PART_FLAGS) & 0x1000) {
                const u32 cam = rd(ctx, GAME_CAMERA_OBJ);
                if (cam) guest_call(ctx, PSO3_Nj_RotateY, 0, rd(ctx, cam + CAMERA_YAW));
            }
            guest_call(ctx, PSO3_Fog_Enable);
            if (mem_read16(ctx, p + PART_FLAGS) & 0x400) guest_call(ctx, PSO3_Gfx_SetupShadowTev, 0);
            else {
                const u32 mode = rd(ctx, NJ_RENDER_MODE);
                mem_write32(ctx, GAME_SAVED_RENDER_MODE, mode);
                mem_write32(ctx, NJ_RENDER_MODE, mode | 0x8021);
                const u32 bit0 = guest_call(ctx, PSO3_TBillboardSprite_IsTexFlagBit0, p);
                guest_call(ctx, PSO3_TBillboardSprite_SetupMaterialColor, p, (s32)bit0 != 0 ? 1 : 0);
            }
            guest_call(ctx, PSO3_Nj_SetTexList, rd(ctx, p + PART_TEXLIST));
            guest_call(ctx, PSO3_Nj_SetModel, 3);
            if (rd(ctx, p + PART_MOTION)) { R_LFS(1, p + PART_MOTION_FRAME); guest_call(ctx, PSO3_Nj_DrawMotion, rd(ctx, p + PART_MODEL), rd(ctx, p + PART_MOTION)); }
            else guest_call(ctx, PSO3_Nj_DrawObject, rd(ctx, p + PART_MODEL));
            if (mem_read16(ctx, p + PART_FLAGS) & 0x400) guest_call(ctx, PSO3_Stub_Return0_Thunk);
            mem_write32(ctx, NJ_RENDER_MODE, rd(ctx, GAME_SAVED_RENDER_MODE));
            guest_call(ctx, PSO3_Fog_Enable);
            guest_call(ctx, PSO3_Nj_PopMatrix);
        } else if (fl & 0x2000) {
            guest_call(ctx, PSO3_TBillboardSprite_DrawBillboardIndirect, p);
        } else if (fl & 0x400) {
            guest_call(ctx, PSO3_TBillboardSprite_DrawBillboard, p);
        } else {
            const u32 k = mem_read16(ctx, p + PART_KIND) + ((mem_read8(ctx, rd(ctx, p + PART_ELEM) + PARTELEM_FLAGS) & 0x20) ? PARTELEM_KIND2_OFFSET : 0);
            guest_call(ctx, PSO3_QuadSprite_PushInstance, rd(ctx, GAME_QUAD_BATCHES + k * 4), p + PART_QUAD);
        }
    }
out:
    ctx->gpr[31] = s31;
    port_frame_leave(ctx, 0x20);
}

/* ---- board cell lookups, particle colours, Ae-layer frame draw, expire checks ---- */

/* PSO3_TParticleCtrl_CopyRgba(dst, src) (original: 0x80035654): the four float colour channels copied */
void port_TParticleCtrl_CopyRgba(CPUState* ctx) {
    const u32 d = ctx->gpr[3], s = ctx->gpr[4];
    for (u32 i = 0; i < 0x10; i += 4) { R_LFS(0, s + i); R_STFS(0, d + i); }
}

/* AeObj fields (named in readability round 3). */
enum {
    AEOBJ_COLOR_RGBA = 0x34,   /* f32[4] particle colour copied by TParticleCtrl_CopyRgba */
};

/* PSO3_AeObj_UpdateParticleCtrl34(obj, rgba) (original: 0x8024F2A0): the object's colour (+0x34) set */
void port_AeObj_UpdateParticleCtrl34(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_TParticleCtrl_CopyRgba, ctx->gpr[3] + AEOBJ_COLOR_RGBA, ctx->gpr[4]);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_TParticleCtrl_CopyRgba_Thunk(save) (original: 0x8022185C; FLAGGED: misnamed - it saves the
 * Ninja draw state): on the first nesting level (+0x20 = 0) the render mode, the constant attributes,
 * the constant material colour (NJ_ADD_COLOUR) and NJ_DRAW_MODE recorded; the level raised */
void port_TParticleCtrl_CopyRgba_Thunk(CPUState* ctx) {
    const u32 sv = ctx->gpr[3];
    const u32 s31 = frame31(ctx, sv);
    if (rd(ctx, sv + NJSAVE_LEVEL) == 0) {
        mem_write32(ctx, sv + NJSAVE_RENDER_MODE, rd(ctx, NJ_RENDER_MODE));
        mem_write32(ctx, sv + NJSAVE_CONST_ATTR_A, rd(ctx, NJ_CONST_ATTR_A));
        mem_write32(ctx, sv + NJSAVE_CONST_ATTR_B, rd(ctx, NJ_CONST_ATTR_B));
        guest_call(ctx, PSO3_TParticleCtrl_CopyRgba, sv + NJSAVE_ADD_COLOUR, NJ_ADD_COLOUR);
        mem_write32(ctx, sv + NJSAVE_DRAW_MODE, rd(ctx, NJ_DRAW_MODE));
    }
    mem_write32(ctx, sv + NJSAVE_LEVEL, rd(ctx, sv + NJSAVE_LEVEL) + 1);
    leave31(ctx, s31);
}

/* PSO3_ParticleElem0_Update(p) (original: 0x80037C60): one step of a first-kind particle (element
 * definition +0x20): its velocity +0x3C (rotated by +0x98 / +0x9C / +0xA0 through NJ_ENVMAP_MATRIX, the
 * order by flag 2 of +0x24) added to the position +0x70 - or, with element flag 8, approached toward
 * +0x30 by |+0x40| once the life +0x58 reaches r2-0x7A30; a random vertical speed (element flag 2,
 * below +0x34); velocity / size damping and gravity from the element; the life advanced by +0x5C; the
 * colour +0x90 (A from the fade-in / fade-out, RGB from the element's per-life slopes, multiplied by
 * the fade when the batch kind's flag 1 says so) x r2-0x7A28; the spin +0x96; the animation frame
 * +0x94; a followed object's offset (+0x24 flag 0x10; gone = deleted); the texture scroll +0xBC
 * wrapped to the texture count; then TExpireEffectA_CheckExpire */
void port_ParticleElem0_Update(CPUState* ctx) {
    const u32 p = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x50);
    port_save_fpr(ctx, f + 0x40, 31);
    const f64 s31f = ctx->fpr[31];
    u32 s[2];
    stmw(ctx, f + 0x38, 30, s);
    ctx->gpr[31] = p;
    if (mem_read8(ctx, rd(ctx, p + PART_ELEM) + PARTELEM_FLAGS) & 8) {
        R_LFS(1, p + PART_LIFE); R_LFS(0, GUEST_R2 - POOL_HALF);
        if (ctx->fpr[1] >= ctx->fpr[0]) {
            R_LFS(1, p + PART_STEP + 4);
            guest_call(ctx, PSO3_fabsf);
            guest_call(ctx, PSO3_Vec3_ApproachFraction, p + PART_POS_X, p + PART_GOAL);
        } else {
            guest_call(ctx, PSO3_Nj_Vec3_Add, p + PART_POS_X, p + PART_STEP);
            guest_call(ctx, PSO3_Vec3_Copy, p + PART_AUX_VEC, p + PART_STEP);
        }
    } else {
        const int ordered = (mem_read16(ctx, p + PART_FLAGS) & 2) != 0;
        if (!ordered && rd(ctx, p + PART_ROT_X) == 0 && rd(ctx, p + PART_ROT_Y) == 0 && rd(ctx, p + PART_ROT_Z) == 0)
            guest_call(ctx, PSO3_Vec3_Copy, p + PART_AUX_VEC, p + PART_STEP);
        else {
            guest_call(ctx, PSO3_Nj_PushMatrixFrom, NJ_ENVMAP_MATRIX);
            if (ordered) {
                guest_call(ctx, PSO3_Nj_RotateX, 0, rd(ctx, p + PART_ROT_X));
                guest_call(ctx, PSO3_Nj_RotateY, 0, rd(ctx, p + PART_ROT_Y));
                guest_call(ctx, PSO3_Nj_RotateZ, 0, rd(ctx, p + PART_ROT_Z));
            } else {
                guest_call(ctx, PSO3_Nj_RotateZ, 0, rd(ctx, p + PART_ROT_Z));
                guest_call(ctx, PSO3_Nj_RotateX, 0, rd(ctx, p + PART_ROT_X));
                guest_call(ctx, PSO3_Nj_RotateY, 0, rd(ctx, p + PART_ROT_Y));
            }
            guest_call(ctx, PSO3_Nj_CalcVectorCur, p + PART_STEP, p + PART_AUX_VEC);
            guest_call(ctx, PSO3_Nj_PopMatrix);
        }
        guest_call(ctx, PSO3_Nj_Vec3_Add, p + PART_POS_X, p + PART_AUX_VEC);
    }
    {
        const u32 el = rd(ctx, p + PART_ELEM);
        ctx->gpr[30] = el;
        if (mem_read8(ctx, el + PARTELEM_FLAGS) & 2) {
            R_LFS(1, p + PART_GOAL + 4); R_LFS(0, p + PART_POS_Y);
            if (!(ctx->fpr[1] <= ctx->fpr[0])) {
                const u32 r = guest_call(ctx, PSO3_rand);
                mem_write32(ctx, f + STK_E0U_CVT0 + 4, r ^ 0x80000000u); mem_write32(ctx, f + STK_E0U_CVT0, 0x43300000u);
                ctx->fpr[1] = lfd_at(ctx, GAME_MAGIC_S32_E);
                R_LFS(3, GUEST_R2 - POOL_1_OVER_32768);
                ctx->fpr[0] = lfd_at(ctx, f + STK_E0U_CVT0);
                R_LFS(2, el + PDEF_SPEED_B_SPREAD);
                R_FSUBS(4, 0, 1);
                R_LFS(1, el + PDEF_SPEED_B_BASE); R_LFS(0, el + 0x60);
                R_FMULS(3, 3, 4); R_FMADDS(1, 2, 3, 1); R_FMULS(0, 0, 1);
                R_STFS(0, p + PART_STEP + 4);
            }
        }
    }
    R_LFS(3, GUEST_R2 - POOL_ONE_7A34);
    R_LFS(1, p + PART_STEP); R_LFS(0, rd(ctx, p + PART_ELEM) + PDEF_SPEED_DECAY); R_FMR(4, 3); R_FMULS(0, 1, 0); R_STFS(0, p + PART_STEP);
    R_LFS(1, p + PART_STEP + 8); R_LFS(0, rd(ctx, p + PART_ELEM) + PDEF_SPEED_DECAY); R_FMULS(0, 1, 0); R_STFS(0, p + PART_STEP + 8);
    R_LFS(1, p + PART_STEP + 4); R_LFS(0, rd(ctx, p + PART_ELEM) + PDEF_GRAVITY); R_FADDS(0, 1, 0); R_STFS(0, p + PART_STEP + 4);
    R_LFS(1, p + PART_SIZE_X); R_LFS(0, rd(ctx, p + PART_ELEM) + PDEF_SIZE_DECAY); R_FMULS(0, 1, 0); R_STFS(0, p + PART_SIZE_X);
    R_LFS(1, p + PART_SIZE_Y); R_LFS(0, rd(ctx, p + PART_ELEM) + PDEF_SIZE_DECAY); R_FMULS(0, 1, 0); R_STFS(0, p + PART_SIZE_Y);
    R_LFS(1, p + PART_LIFE); R_LFS(0, p + PART_LIFE_STEP); R_FADDS(0, 1, 0); R_STFS(0, p + PART_LIFE);
    /* the colour: f0 = life; f3 / f4 the fade-in / fade-out (1 outside them), f1 the lesser */
    const u32 el = rd(ctx, p + PART_ELEM);
    R_LFS(0, p + PART_LIFE); R_LFS(1, el + PDEF_FADE_IN_END);
    if (!(ctx->fpr[1] <= ctx->fpr[0])) { R_LFS(1, p + PART_FADE_IN); R_FMULS(3, 0, 1); }
    R_LFS(2, GUEST_R2 - POOL_ONE_7A34); R_LFS(1, el + PDEF_FADE_OUT_START); R_FSUBS(2, 2, 0);
    if (!(ctx->fpr[2] >= ctx->fpr[1])) { R_LFS(1, p + PART_FADE_OUT); R_FMULS(4, 2, 1); }
    if (ctx->fpr[3] >= ctx->fpr[4]) R_FMR(1, 4); else R_FMR(1, 3);
    {
        const u32 kind_tbl = rd(ctx, GAME_QUAD_BATCHES + ((u32)mem_read16(ctx, p + PART_KIND) << 2));
        const int mul = (rd(ctx, rd(ctx, kind_tbl + QSB_CONFIG)) & 1) != 0;
        const int own = (mem_read16(ctx, p + PART_FLAGS) & 0x100) != 0;
        const u32 b1 = own ? p + PART_OWN_COLOUR_R : el + PDEF_COLOUR_BASE_0, b2 = own ? p + PART_OWN_COLOUR_G : el + PDEF_COLOUR_BASE_1, b3 = own ? p + PART_OWN_COLOUR_B : el + PDEF_COLOUR_BASE_2;
        pe_channel(ctx, el + PDEF_COLOUR_RATE_0, b1, 2, 3, 4, mul, 1, POOL_ZERO_7A38, POOL_ONE_7A34);
        pe_channel(ctx, el + PDEF_COLOUR_RATE_1, b2, 3, 4, 5, mul, 1, POOL_ZERO_7A38, POOL_ONE_7A34);
        /* the third channel: the result into f6, the life register (f0) reused */
        R_LFS(5, el + PDEF_COLOUR_RATE_2); R_LFS(4, b3); R_LFS(6, GUEST_R2 - POOL_ZERO_7A38);
        if (mul) {
            R_FMADDS(4, 5, 0, 4);
            if (ctx->fpr[4] >= ctx->fpr[6]) {
                R_LFS(0, GUEST_R2 - POOL_ONE_7A34);
                if (ctx->fpr[4] >= ctx->fpr[0]) R_FMR(4, 0);
                R_FMULS(6, 1, 4);
            }
            R_LFS(1, GUEST_R2 - POOL_ONE_7A34);
        } else {
            R_FMADDS(0, 5, 0, 4);
            if (ctx->fpr[0] >= ctx->fpr[6]) {
                R_LFS(6, GUEST_R2 - POOL_ONE_7A34);
                if (!(ctx->fpr[0] >= ctx->fpr[6])) R_FMR(6, 0);
            }
        }
    }
    R_LFS(0, GUEST_R2 - POOL_254_7A28); R_LFS(4, GUEST_R2 - POOL_ZERO_7A38);
    R_FMULS(5, 0, 1); R_FMULS(2, 0, 2); R_FMULS(1, 0, 3); R_FMULS(0, 0, 6);
    {
        ctx->fpr[3] = ctx->fpr[5];
        const u32 a = fctiwz_to(ctx, 3, f + STK_E0U_CVT0), r = fctiwz_to(ctx, 2, f + STK_E0U_CVT1);
        const u32 g = fctiwz_to(ctx, 1, f + STK_E0U_CVT2), b = fctiwz_to(ctx, 0, f + STK_E0U_CVT3);
        mem_write8(ctx, f + STK_E0U_ARGB, (u8)a); mem_write8(ctx, f + STK_E0U_ARGB + 1, (u8)r); mem_write8(ctx, f + STK_E0U_ARGB + 2, (u8)g); mem_write8(ctx, f + STK_E0U_ARGB + 3, (u8)b);
        mem_write32(ctx, p + PART_COLOUR, rd(ctx, f + STK_E0U_ARGB));
    }
    {
        const u32 e = rd(ctx, p + PART_ELEM);
        if (ctx->fpr[4] == (f64)g_f32(ctx, e + PDEF_GRAVITY) && ctx->fpr[4] == (f64)g_f32(ctx, e + PDEF_SPEED_B_BASE) && ctx->fpr[4] == (f64)g_f32(ctx, e + PDEF_SPEED_A_BASE)) {
            R_LFS(0, e + PDEF_SPIN_DEG); R_LFS(1, GUEST_R2 - POOL_ANGLE_PER_DEG_7A24);
            const s32 h = (s32)(s16)mem_read16(ctx, p + PART_SPIN);
            R_FMULS(0, 1, 0);
            mem_write16(ctx, p + PART_SPIN, (u16)(h + (s32)fctiwz_to(ctx, 0, f + STK_E0U_CVT3)));
        } else if (!(mem_read8(ctx, e + PARTELEM_FLAGS) & 4)) {
            R_LFS(1, e + PDEF_E0_STREAK_W); R_LFS(0, p + PART_STEP); R_LFS(2, p + PART_STEP + 4);
            R_FMULS(0, 1, 0); R_FMULS(31, 2, 0); R_FMR(1, 31);
            guest_call(ctx, PSO3_fabsf);
            R_LFS(0, GUEST_R2 - POOL_20);
            if (!(ctx->fpr[1] <= ctx->fpr[0])) R_FMR(31, 0);
            R_LFS(1, p + PART_SPEED); R_LFS(0, GUEST_R2 - POOL_ZERO_7A38);
            const int sub = ctx->fpr[1] >= ctx->fpr[0];
            R_LFS(0, GUEST_R2 - POOL_ANGLE_PER_DEG_7A24);
            const s32 h = (s32)(s16)mem_read16(ctx, p + PART_SPIN);
            R_FMULS(0, 0, 31);
            const s32 d = (s32)fctiwz_to(ctx, 0, f + STK_E0U_CVT3);
            mem_write16(ctx, p + PART_SPIN, (u16)(sub ? h - d : h + d));
        }
    }
    {
        const u32 kind_tbl = rd(ctx, GAME_QUAD_BATCHES + ((u32)mem_read16(ctx, p + PART_KIND) << 2));
        const s32 n = (s32)rd(ctx, rd(ctx, kind_tbl + QSB_CONFIG) + QSC_LIST_COUNT);
        if (mem_read8(ctx, rd(ctx, p + PART_ELEM) + PARTELEM_FLAGS) & 0x10) {
            mem_write32(ctx, f + STK_E0U_CVT3 + 4, (u32)(n - 1) ^ 0x80000000u); mem_write32(ctx, f + STK_E0U_CVT3, 0x43300000u);
            ctx->fpr[1] = lfd_at(ctx, GAME_MAGIC_S32_E);
            R_LFS(2, p + PART_LIFE);
            ctx->fpr[0] = lfd_at(ctx, f + STK_E0U_CVT3);
            R_FSUBS(0, 0, 1); R_FMULS(0, 2, 0);
            mem_write8(ctx, p + PART_ANIM_FRAME, (u8)fctiwz_to(ctx, 0, f + STK_E0U_CVT2));
        } else {
            mem_write8(ctx, p + PART_ANIM_FRAME, (u8)(mem_read8(ctx, p + PART_ANIM_FRAME) + 1));
            if (!(n > (s32)(int8_t)mem_read8(ctx, p + PART_ANIM_FRAME))) mem_write8(ctx, p + PART_ANIM_FRAME, 0);
        }
    }
    int deleted = 0;
    if (mem_read16(ctx, p + PART_FLAGS) & 0x10) {
        const u32 o = guest_call(ctx, PSO3_FieldObj_FindById, (u32)mem_read16(ctx, p + PART_FOLLOW_ID));
        if (o == 0) { guest_call(ctx, PSO3_UIObject_MarkForDelete, p); deleted = 1; }
        else {
            ctx->gpr[12] = rd(ctx, rd(ctx, o + TOBJ_VTABLE) + VT_GET_POSITION);
            const u32 v = guest_call(ctx, ctx->gpr[12], o);
            if (v) {
                u32 src = v;
                if (mem_read16(ctx, p + PART_FLAGS) & 0x20) {
                    R_LFS(1, GUEST_R2 - POOL_8_7A1C);
                    guest_call(ctx, PSO3_Vec3_PullTowardCamera, v, f + STK_E0U_VEC);
                    src = f + STK_E0U_VEC;
                }
                for (u32 i = 0; i < 0xC; i += 4) { R_LFS(1, src + i); R_LFS(0, p + PART_GOAL + i); R_FSUBS(0, 1, 0); R_STFS(0, p + PART_OFFSET_X + i); }
            }
        }
    }
    if (!deleted) {
        R_LFS(1, p + PART_MOTION_FRAME); R_LFS(0, p + PART_MOTION_STEP); R_FADDS(0, 1, 0); R_STFS(0, p + PART_MOTION_FRAME);
        const u32 q = rd(ctx, p + PART_MOTION);
        if (q) {
            const u32 m = rd(ctx, q + 4) - 1;
            mem_write32(ctx, f + STK_E0U_CVT3, 0x43300000u);
            ctx->fpr[2] = lfd_at(ctx, GAME_MAGIC_U32_D);
            mem_write32(ctx, f + STK_E0U_CVT3 + 4, m);
            R_LFS(0, p + PART_MOTION_FRAME);
            ctx->fpr[1] = lfd_at(ctx, f + STK_E0U_CVT3); R_FSUBS(1, 1, 2);
            if (ctx->fpr[1] <= ctx->fpr[0]) {
                mem_write32(ctx, f + STK_E0U_CVT3 + 4, m); mem_write32(ctx, f + STK_E0U_CVT3, 0x43300000u);
                ctx->fpr[0] = lfd_at(ctx, f + STK_E0U_CVT3); R_FSUBS(0, 0, 2); R_STFS(0, p + PART_MOTION_FRAME);
            }
        }
        guest_call(ctx, PSO3_TExpireEffectA_CheckExpire, p);
    }
    ctx->ps1[31] = g_f32(ctx, f + 0x4C); ctx->fpr[31] = s31f;
    lmw(ctx, 30, s);
    port_frame_leave(ctx, 0x50);
}

/* PSO3_ParticleElem1_Update(p) (original: 0x8003940C): one step of a second-kind (orbiting) particle:
 * the orbit angle +0xE8 advanced by +0x3C x r2-0x7A04; the position +0x70 / +0x78 = the centre (a
 * followed object's position, +0x24 flag 0x10 - gone = deleted - or +0xD4 / +0xD8) + radius +0xE0 x
 * (cos, sin); without all three rotation angles the orbit is turned by them (Nj_CalcVectorCur) with
 * the rise +0xE4 (advanced by +0x40) as its height, with them the height rises by +0x40 directly; the
 * size damped by the element +0x2C; the colour as the first kind (slopes +0x50 / +0x38 / +0x3C, scale
 * r2-0x79FC); the spin +0xEC advanced by element +0x6C x r2-0x7A04; the life advanced; the spin +0x96
 * from |r2-0x79F8 x +0x3C x +0x40|; the animation frame; the size scaled by +0xA4 / +0xA8; the
 * texture scroll; then TExpireEffectB_CheckExpire */
void port_ParticleElem1_Update(CPUState* ctx) {
    const u32 p = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x70);
    port_save_fpr(ctx, f + 0x60, 31);
    const f64 s31f = ctx->fpr[31];
    u32 s[2];
    stmw(ctx, f + 0x58, 30, s);
    ctx->gpr[31] = p;
    R_LFS(1, GUEST_R2 - POOL_ANGLE_PER_DEG_7A04); R_LFS(0, p + PART_STEP); R_FMULS(0, 1, 0);
    mem_write32(ctx, p + PART_ORBIT_ANGLE, rd(ctx, p + PART_ORBIT_ANGLE) + fctiwz_to(ctx, 0, f + STK_E1U_CVT));
    if (mem_read16(ctx, p + PART_FLAGS) & 0x10) {
        const u32 o = guest_call(ctx, PSO3_FieldObj_FindById, (u32)mem_read16(ctx, p + PART_FOLLOW_ID));
        if (o == 0) {
            guest_call(ctx, PSO3_UIObject_MarkForDelete, p);
            goto out;
        }
        ctx->gpr[12] = rd(ctx, rd(ctx, o + TOBJ_VTABLE) + VT_GET_POSITION);
        const u32 v = guest_call(ctx, ctx->gpr[12], o);
        ctx->gpr[30] = v;
        R_LFS(1, p + PART_AUX_VEC); R_LFS(0, p + PART_GOAL); R_FSUBS(0, 1, 0); R_STFS(0, p + PART_OFFSET_X);
        R_LFS(1, p + PART_AUX_VEC + 4); R_LFS(0, p + PART_GOAL + 8); R_FSUBS(0, 1, 0); R_STFS(0, p + PART_OFFSET_Z);
        guest_call(ctx, PSO3_Nj_Cos, rd(ctx, p + PART_ORBIT_ANGLE));
        R_LFS(2, p + PART_RADIUS); R_LFS(0, v); R_FMADDS(0, 2, 1, 0); R_STFS(0, p + PART_POS_X);
        guest_call(ctx, PSO3_Nj_Sin, rd(ctx, p + PART_ORBIT_ANGLE));
        if (pe1_rot3(ctx, p)) {
            R_LFS(2, p + PART_RADIUS); R_LFS(0, v + 8); R_FMADDS(0, 2, 1, 0); R_STFS(0, p + PART_POS_Z);
        } else {
            R_LFS(3, p + PART_RADIUS); R_LFS(2, v + 8); R_LFS(0, GUEST_R2 - POOL_ZERO_7A00);
            R_FMADDS(1, 3, 1, 2); R_STFS(1, p + PART_POS_Z);
            R_LFS(1, v + 4); R_STFS(1, p + PART_POS_Y);
            R_LFS(2, p + PART_RISE); R_LFS(1, p + PART_STEP + 4); R_FADDS(1, 2, 1); R_STFS(1, p + PART_RISE);
            R_STFS(0, f + STK_E1U_LIFT_A); R_STFS(0, f + STK_E1U_LIFT_A + 8);
            R_LFS(0, p + PART_RISE); R_STFS(0, f + STK_E1U_LIFT_A + 4);
            pe1_rotate(ctx, p, f + STK_E1U_LIFT_A, 0);
            for (u32 i = 0; i < 0xC; i += 4) { R_LFS(1, p + PART_POS_X + i); R_LFS(0, f + STK_E1U_LIFT_A + i); R_FADDS(0, 1, 0); R_STFS(0, p + PART_POS_X + i); }
        }
    } else if (pe1_rot3(ctx, p)) {
        guest_call(ctx, PSO3_Nj_Cos, rd(ctx, p + PART_ORBIT_ANGLE));
        R_LFS(2, p + PART_RADIUS); R_LFS(0, p + PART_AUX_VEC); R_FMADDS(0, 2, 1, 0); R_STFS(0, p + PART_POS_X);
        guest_call(ctx, PSO3_Nj_Sin, rd(ctx, p + PART_ORBIT_ANGLE));
        R_LFS(2, p + PART_RADIUS); R_LFS(0, p + PART_AUX_VEC + 4); R_FMADDS(0, 2, 1, 0); R_STFS(0, p + PART_POS_Z);
    } else {
        guest_call(ctx, PSO3_Nj_Cos, rd(ctx, p + PART_ORBIT_ANGLE));
        R_LFS(0, p + PART_RADIUS); R_FMULS(0, 0, 1); R_STFS(0, f + STK_E1U_ORBIT);
        guest_call(ctx, PSO3_Nj_Sin, rd(ctx, p + PART_ORBIT_ANGLE));
        R_LFS(0, p + PART_RADIUS); R_LFS(2, GUEST_R2 - POOL_ZERO_7A00); R_FMULS(0, 0, 1);
        R_STFS(2, f + STK_E1U_ORBIT + 4); R_STFS(0, f + STK_E1U_ORBIT + 8);
        R_LFS(1, p + PART_RISE); R_LFS(0, p + PART_STEP + 4); R_FADDS(0, 1, 0); R_STFS(0, p + PART_RISE);
        R_STFS(2, f + STK_E1U_LIFT); R_STFS(2, f + STK_E1U_LIFT + 8);
        R_LFS(0, p + PART_RISE); R_STFS(0, f + STK_E1U_LIFT + 4);
        pe1_rotate(ctx, p, f + STK_E1U_ORBIT, f + STK_E1U_LIFT);
        R_LFS(1, p + PART_AUX_VEC); R_LFS(0, f + STK_E1U_ORBIT); R_LFS(2, f + STK_E1U_LIFT); R_FADDS(0, 1, 0); R_FADDS(0, 2, 0); R_STFS(0, p + PART_POS_X);
        R_LFS(1, p + PART_AUX_VEC + 4); R_LFS(0, f + STK_E1U_ORBIT + 8); R_LFS(2, f + STK_E1U_LIFT + 8); R_FADDS(0, 1, 0); R_FADDS(0, 2, 0); R_STFS(0, p + PART_POS_Z);
        R_LFS(1, p + PART_GOAL + 4); R_LFS(0, f + STK_E1U_ORBIT + 4); R_LFS(2, f + STK_E1U_LIFT + 4); R_FADDS(0, 1, 0); R_FADDS(0, 2, 0); R_STFS(0, p + PART_POS_Y);
    }
    if (pe1_rot3(ctx, p)) { R_LFS(1, p + PART_POS_Y); R_LFS(0, p + PART_STEP + 4); R_FADDS(0, 1, 0); R_STFS(0, p + PART_POS_Y); }
    R_LFS(3, GUEST_R2 - POOL_ONE_7A08);
    R_LFS(1, p + PART_SIZE_X); R_LFS(0, rd(ctx, p + PART_ELEM) + PDEF_SIZE_DECAY); R_FMR(4, 3); R_FMULS(0, 1, 0); R_STFS(0, p + PART_SIZE_X);
    R_LFS(1, p + PART_SIZE_Y); R_LFS(0, rd(ctx, p + PART_ELEM) + PDEF_SIZE_DECAY); R_FMULS(0, 1, 0); R_STFS(0, p + PART_SIZE_Y);
    pe_colour(ctx, p, rd(ctx, p + PART_ELEM), PDEF_E1_COLOUR_RATE_0, PDEF_E1_COLOUR_RATE_1, PDEF_E1_COLOUR_RATE_2, 7, POOL_ZERO_7A00, POOL_ONE_7A08);
    R_LFS(0, GUEST_R2 - POOL_254_79FC); R_LFS(5, GUEST_R2 - POOL_ANGLE_PER_DEG_7A04);
    R_LFS(4, GUEST_R2 - POOL_8_79F8);
    pe_pack(ctx, p, f, f + STK_E1U_CVT, 6, 7);
    {
        R_LFS(0, rd(ctx, p + PART_ELEM) + PDEF_WOBBLE_SPEED); R_FMULS(0, 5, 0);
        mem_write32(ctx, p + PART_ANGLE, rd(ctx, p + PART_ANGLE) + fctiwz_to(ctx, 0, f + STK_E1U_SCRATCH));
    }
    R_LFS(1, p + PART_LIFE); R_LFS(0, p + PART_LIFE_STEP); R_FADDS(0, 1, 0); R_STFS(0, p + PART_LIFE);
    pe_spin(ctx, p, 4, 1, POOL_10, POOL_ZERO_7A00, POOL_ANGLE_PER_DEG_7A04, f + STK_E1U_SCRATCH);
    pe_anim_frame(ctx, p, f + STK_E1U_SCRATCH, GAME_MAGIC_S32_F);
    R_LFS(1, p + PART_SIZE_X); R_LFS(0, p + PART_SCALE_X); R_FMULS(0, 1, 0); R_STFS(0, p + PART_SIZE_X);
    R_LFS(1, p + PART_SIZE_Y); R_LFS(0, p + PART_SCALE_Y); R_FMULS(0, 1, 0); R_STFS(0, p + PART_SIZE_Y);
    if (rd(ctx, p + PART_MOTION) != 0) {
        R_LFS(1, p + PART_MOTION_FRAME); R_LFS(0, p + PART_MOTION_STEP); R_FADDS(0, 1, 0); R_STFS(0, p + PART_MOTION_FRAME);
        pe_scroll_clamp(ctx, p, f + STK_E1U_SCRATCH, GAME_MAGIC_U32_E);
    }
    guest_call(ctx, PSO3_TExpireEffectB_CheckExpire, p);
out:
    ctx->ps1[31] = g_f32(ctx, f + 0x6C); ctx->fpr[31] = s31f;
    lmw(ctx, 30, s);
    port_frame_leave(ctx, 0x70);
}

/* PSO3_TParticleCtrl_CopyRgba_Thunk3(save) (original: 0x800DCC1C; FLAGGED: misnamed - an unnested Ninja
 * material-state save): render mode, constant attributes and the constant material colour recorded */
void port_TParticleCtrl_CopyRgba_Thunk3(CPUState* ctx) {
    const u32 sv = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    mem_write32(ctx, sv + NJSAVE_RENDER_MODE, rd(ctx, NJ_RENDER_MODE));
    mem_write32(ctx, sv + NJSAVE_CONST_ATTR_A, rd(ctx, NJ_CONST_ATTR_A));
    mem_write32(ctx, sv + NJSAVE_CONST_ATTR_B, rd(ctx, NJ_CONST_ATTR_B));
    guest_call(ctx, PSO3_TParticleCtrl_CopyRgba, sv + NJSAVE_ADD_COLOUR, NJ_ADD_COLOUR);
    port_frame_leave(ctx, 0x10);
}

/* ---- the particle pool allocator, the Ae animation traversal, the dice frame update ---- */

/* ---- names shared by the particle emitter / element functions below ---- */

/* the particle block header: which heap the block came from */
enum { POOLBLK_FROM_ALT = 0xAC };

/* TCFigureCreatureBase: the particle object slots (11 words) */
enum { FIG_PARTICLE_SLOTS = 0x134, FIG_SLOT_LIMIT = 0xB, FIG_SLOT_ALL_COUNT = 8 };


/* constant pool floats (r2 - offset; values by port_peek) */
enum {
    POOL_ZERO_7A78 = 0x7A78,           /* f32 0.0 */
    POOL_ONE_7A74 = 0x7A74,            /* f32 1.0 */
    POOL_ANGLE_PER_DEG_7A70 = 0x7A70,  /* f32 182.0444 = 65536 / 360 */
    POOL_10000 = 0x7A6C,               /* f32 10000.0: squared distance, one player */
    POOL_40000 = 0x7A68,               /* f32 40000.0: squared distance, the camera */
    POOL_254_79D0 = 0x79D0,            /* f32 254.0 */
    POOL_1_33_79CC = 0x79CC,           /* f32 1.33 */
    POOL_1_OVER_32768_79E8 = 0x79E8,   /* f32 3.0517578125e-05 */
    POOL_TWO_79EC = 0x79EC,            /* f32 2.0 */
    POOL_HALF_79E4 = 0x79E4,           /* f32 0.5 */
    POOL_360_79E0 = 0x79E0,            /* f32 360.0 */
    POOL_360_7A10 = 0x7A10             /* f32 360.0 */
};

/* stack slots */
enum { STK_PU_CVT = 0x80 };
enum { STK_E2U_ARGB = 0x08, STK_E2U_STEP = 0x0C, STK_E2U_CVT0 = 0x18, STK_E2U_CVT1 = 0x20, STK_E2U_CVT2 = 0x28,
       STK_E2U_CVT3 = 0x30, STK_E2U_MAGIC_HI = 0x30, STK_E2U_MAGIC_LO = 0x34 };
enum { STK_E2R_SCREEN_B = 0x08, STK_E2R_SCREEN_A = 0x10, STK_E2R_TRANSLATE = 0x18, STK_E2R_ANGLES = 0x24,
       STK_E2R_POS = 0x30, STK_E2R_END = 0x3C, STK_E2R_CVT = 0x48 };
enum { PART_RENDER_MODE_BITS = 0x8021 };

/* PSO3_ParticlePool_Alloc(size) (original: 0x80033F08): a block from the particle heap
 * (GAME_PARTICLE_HEAP; its +0xAC flag 0), else from the overflow heap (GAME_PARTICLE_HEAP_ALT; flag 1);
 * 0 when both fail */
void port_ParticlePool_Alloc(CPUState* ctx) {
    const u32 size = ctx->gpr[3];
    const u32 s31 = frame31(ctx, size);
    /* a block from the main particle heap; its flag byte says 0 = main heap */
    u32 block = guest_call(ctx, PSO3_Heap_AllocFrom, rd(ctx, GAME_PARTICLE_HEAP), size);
    if (block) mem_write8(ctx, block + POOLBLK_FROM_ALT, 0);
    /* main heap full: try the overflow heap (flag 1) */
    else if (rd(ctx, GAME_PARTICLE_HEAP_ALT) != 0) {
        block = guest_call(ctx, PSO3_Heap_AllocFrom, rd(ctx, GAME_PARTICLE_HEAP_ALT), size);
        if (block) mem_write8(ctx, block + POOLBLK_FROM_ALT, 1);
    }
    leave31(ctx, s31);
}

/* ---- the mag fade state, battle layer update, bone capture, particle slots, trails ---- */

/* PSO3_TParticleCtrl_CopyRgba_Thunk4() (original: 0x801D7158; FLAGGED: misnamed - restores the mag
 * fade's saved colour): NJ_ADD_COLOUR = the fade state's +0x1C */
void port_TParticleCtrl_CopyRgba_Thunk4(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_TParticleCtrl_CopyRgba, NJ_ADD_COLOUR, rd(ctx, GAME_MAG_FADE_STATE) + MAGFADE_SAVED_ADD_COLOUR);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_ParticleCtrl_CopyRgba_Thunk4(rgba) (original: 0x801D7188; FLAGGED: misnamed - saves NJ_ADD_COLOUR
 * to the fade state's +0x1C and, given `rgba`, replaces it) */
void port_ParticleCtrl_CopyRgba_Thunk4(CPUState* ctx) {
    const u32 rgba = ctx->gpr[3];
    const u32 s31 = frame31(ctx, rgba);
    guest_call(ctx, PSO3_TParticleCtrl_CopyRgba, rd(ctx, GAME_MAG_FADE_STATE) + MAGFADE_SAVED_ADD_COLOUR, NJ_ADD_COLOUR);
    if (rgba) guest_call(ctx, PSO3_TParticleCtrl_CopyRgba, NJ_ADD_COLOUR, rgba);
    leave31(ctx, s31);
}

/* PSO3_TParticleCtrl_CopyRgbaViaThunk4() (original: 0x801D707C): while the mag fade (+0x2C) is below
 * r2-0x49A0, the env-map command 0x2500 and the saved colour put back */
void port_TParticleCtrl_CopyRgbaViaThunk4(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    R_LFS(0, GUEST_R2 - 0x49A0);
    R_LFS(1, rd(ctx, GAME_MAG_FADE_STATE) + MAGFADE_AMOUNT);
    if (ctx->fpr[1] < ctx->fpr[0]) {
        guest_call(ctx, NJ_FN_ENVMAP_CMD_A, 0x2500);
        guest_call(ctx, PSO3_TParticleCtrl_CopyRgba_Thunk4);
    }
    port_frame_leave(ctx, 0x10);
}

/* PSO3_TParticleCtrl_CopyRgba_Thunk2() (original: 0x801D71DC; FLAGGED: misnamed - restores the material
 * state saved by ParticleCtrl_CopyRgba_Thunk3): render mode, NJ_ADD_COLOUR and the constant attributes
 * from the fade state's +0 / +0xC / +4 / +8 */
void port_TParticleCtrl_CopyRgba_Thunk2(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    const u32 st = rd(ctx, GAME_MAG_FADE_STATE);
    mem_write32(ctx, NJ_RENDER_MODE, rd(ctx, st + MAGFADE_RENDER_MODE));
    guest_call(ctx, PSO3_TParticleCtrl_CopyRgba, NJ_ADD_COLOUR, st + MAGFADE_ADD_COLOUR);
    const u32 st2 = rd(ctx, GAME_MAG_FADE_STATE);
    mem_write32(ctx, NJ_CONST_ATTR_A, rd(ctx, st2 + MAGFADE_CONST_ATTR_A));
    mem_write32(ctx, NJ_CONST_ATTR_B, rd(ctx, st2 + MAGFADE_CONST_ATTR_B));
    port_frame_leave(ctx, 0x10);
}

/* PSO3_ParticleCtrl_CopyRgba_Thunk3() (original: 0x801D7228; FLAGGED: misnamed - saves the material
 * state): render mode, NJ_ADD_COLOUR and the constant attributes to the fade state's +0 / +0xC / +4 / +8 */
void port_ParticleCtrl_CopyRgba_Thunk3(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    mem_write32(ctx, rd(ctx, GAME_MAG_FADE_STATE) + MAGFADE_RENDER_MODE, rd(ctx, NJ_RENDER_MODE));
    guest_call(ctx, PSO3_TParticleCtrl_CopyRgba, rd(ctx, GAME_MAG_FADE_STATE) + MAGFADE_ADD_COLOUR, NJ_ADD_COLOUR);
    mem_write32(ctx, rd(ctx, GAME_MAG_FADE_STATE) + MAGFADE_CONST_ATTR_A, rd(ctx, NJ_CONST_ATTR_A));
    mem_write32(ctx, rd(ctx, GAME_MAG_FADE_STATE) + MAGFADE_CONST_ATTR_B, rd(ctx, NJ_CONST_ATTR_B));
    port_frame_leave(ctx, 0x10);
}

/* PSO3_TCFigureCreatureBase_StopParticleSlot(fig, i) (original: 0x8020BCAC): slot i (0-10) of the
 * figure's particle objects deleted; any other i - slots 0-7 */
void port_TCFigureCreatureBase_StopParticleSlot(CPUState* ctx) {
    const u32 fig = ctx->gpr[3]; const s32 slot = (s32)ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x20);
    u32 saved_gprs[5];
    stmw(ctx, f + 0xC, 27, saved_gprs);
    ctx->gpr[27] = fig;
    /* a slot out of range: stop slots 0-7, else only the one slot */
    if (slot < 0 || slot >= FIG_SLOT_LIMIT) {
        ctx->gpr[31] = 0; ctx->gpr[28] = 0; ctx->gpr[30] = 0;
        for (u32 k = 0; k < FIG_SLOT_ALL_COUNT; k++) {
            ctx->gpr[28] = k; ctx->gpr[31] = 4 * k; ctx->gpr[29] = 4 * k + FIG_PARTICLE_SLOTS;
            stop_particle_slot(ctx, fig + FIG_PARTICLE_SLOTS + 4 * k);
        }
    } else {
        ctx->gpr[29] = fig + 4 * (u32)slot;
        stop_particle_slot(ctx, fig + FIG_PARTICLE_SLOTS + 4 * (u32)slot);
    }
    lmw(ctx, 27, saved_gprs);
    port_frame_leave(ctx, 0x20);
}

/* PSO3_TParticleCtrl_Update(em) (original: 0x80034C10): for a live emitter (TObject_IsAliveChain)
 * whose delay (+0x34) has run out: the tick count (+0x3C) rises; flag 1 (+0x2C) only clears itself.
 * With an element (+0x28) the spawn accumulator (+0x1C) gains rate (+0x44) x the emitter rate (+0x24) -
 * pulsed by |sin| of a phase (+0x20) advancing by element +0x40 x r2-0x7A70 when that is non-zero. Unless
 * the object is hidden (+4 bit 0x10), with a camera (GAME_CAMERA_OBJ) and no flag 0x40 the accumulator
 * empties when no player is within r2-0x7A6C (XZ squared, SplitScreen_IsActive on) / the camera is r2-0x7A68 or
 * more away; then a particle spawns per r2-0x7A74 of it, by the element mode (+0x10): 0 SpawnMode0 with the
 * emitter flags; flag 0x10 / 0x80 SpawnMode1 / SpawnMode2 (0x10: with flags +0x2E, mode 2 also aimed at
 * +0x60); else the registered spawner (table GAME_PARTICLE_SPAWNERS) with velocity and, for flag 0x2000,
 * the trail pass. Ends: mark for delete when +0x30 is 1 or the tick count reached the limit (+0x38).
 * The parent (+0x58) when GAME_OBJ_ROOT_C becomes GAME_OBJ_ROOT_F for flags 0x200 / 0x2000 / 0x400 */
void port_TParticleCtrl_Update(CPUState* ctx) {
    const u32 em = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0xC0);
    port_save_fpr(ctx, f + 0xB0, 31);
    const f64 s31f = ctx->fpr[31];
    u32 saved_gprs[3];
    stmw(ctx, f + 0xA4, 29, saved_gprs);
    ctx->gpr[31] = em;
    /* only a live emitter whose start delay has run out updates */
    if (guest_call(ctx, PSO3_TObject_IsAliveChain, em) == 0) goto out;
    const s32 delay_left = (s32)rd(ctx, em + EMIT_DELAY);
    mem_write32(ctx, em + EMIT_DELAY, (u32)(delay_left - 1));
    if (delay_left > 0) goto out;
    mem_write32(ctx, em + EMIT_DELAY, 0);
    mem_write32(ctx, em + EMIT_TICKS, rd(ctx, em + EMIT_TICKS) + 1);
    /* flag 1 just clears itself; the root parent swaps for some flags */
    u32 flags = mem_read16(ctx, em + EMIT_FLAGS);
    if (flags & EMIT_F_ONE_SHOT) { mem_write16(ctx, em + EMIT_FLAGS, (u16)(flags & 0xFFFE)); goto out; }
    if ((flags & EMIT_F_ROOT_SWAP) && rd(ctx, em + EMIT_PARENT) == rd(ctx, GAME_OBJ_ROOT_C))
        mem_write32(ctx, em + EMIT_PARENT, rd(ctx, GAME_OBJ_ROOT_F));
    u32 elem_def = rd(ctx, em + EMIT_ELEM);
    if (elem_def == 0) goto out;
    /* steady rate (phase speed 0): accumulate rate x emitter rate; else pulse by |sin(phase)| */
    R_LFS(0, GUEST_R2 - POOL_ZERO_7A78); R_LFS(1, elem_def + PDEF_PHASE_SPEED);
    if (ctx->fpr[0] == ctx->fpr[1]) {
        R_LFS(2, elem_def + PDEF_RATE); R_LFS(1, em + EMIT_RATE); R_LFS(0, em + EMIT_ACCUM);
        R_FMADDS(0, 2, 1, 0); R_STFS(0, em + EMIT_ACCUM);
    } else {
        R_LFS(0, GUEST_R2 - POOL_ANGLE_PER_DEG_7A70); R_FMULS(0, 0, 1);
        const u32 phase_add = fctiwz_to(ctx, 0, f + STK_PU_CVT);
        mem_write32(ctx, em + EMIT_PHASE, rd(ctx, em + EMIT_PHASE) + phase_add);
        guest_call(ctx, PSO3_Nj_Sin, rd(ctx, em + EMIT_PHASE));
        guest_call(ctx, PSO3_fabsf);
        R_LFS(2, em + EMIT_RATE); R_LFS(3, rd(ctx, em + EMIT_ELEM) + PDEF_RATE); R_LFS(0, em + EMIT_ACCUM);
        R_FMULS(1, 3, 1); R_FMADDS(0, 2, 1, 0); R_STFS(0, em + EMIT_ACCUM);
    }
    /* unless hidden: empty the accumulator when no player / the camera is near enough */
    if (mem_read16(ctx, em + TOBJ_FLAGS) & TOBJ_F_HIDDEN) goto tail;
    if (rd(ctx, GAME_CAMERA_OBJ) != 0 && !(mem_read16(ctx, em + EMIT_FLAGS) & EMIT_F_NO_CULL)) {
        if (guest_call(ctx, PSO3_SplitScreen_IsActive) != 0) {
            if (guest_call(ctx, PSO3_TLoadCtrl_IsActive) == 0) {
                R_LFS(31, GUEST_R2 - POOL_10000);
                int near_player = 0;
                for (u32 i = 0; i < 4; i++) {
                    ctx->gpr[29] = i;
                    const u32 player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot, i);
                    if (player == 0) continue;
                    guest_call(ctx, PSO3_Vec3_DistXZSq, em + EMIT_POS, player + PLAYER_POS);
                    if (ctx->fpr[1] < ctx->fpr[31]) near_player = 1;
                }
                ctx->gpr[30] = (u32)near_player;
                if (!near_player) { R_LFS(0, GUEST_R2 - POOL_ZERO_7A78); R_STFS(0, em + EMIT_ACCUM); }
            }
        } else if (guest_call(ctx, PSO3_TLoadCtrl_IsActive) == 0) {
            guest_call(ctx, PSO3_Vec3_DistXZSq, em + EMIT_POS, rd(ctx, GAME_CAMERA_OBJ) + CAMCTRL_EYE);
            R_LFS(0, GUEST_R2 - POOL_40000);
            if (!(ctx->fpr[1] < ctx->fpr[0])) { R_LFS(0, GUEST_R2 - POOL_ZERO_7A78); R_STFS(0, em + EMIT_ACCUM); }
        }
    }
    /* spawn one particle per 1.0 of the accumulator, by the element mode */
    R_LFS(31, GUEST_R2 - POOL_ONE_7A74);
    for (;;) {
        R_LFS(0, em + EMIT_ACCUM);
        if (!(ctx->fpr[0] >= ctx->fpr[31])) break;
        R_FSUBS(0, 0, 31); R_STFS(0, em + EMIT_ACCUM);
        elem_def = rd(ctx, em + EMIT_ELEM);
        const s32 spawn_mode = (s32)rd(ctx, elem_def + PDEF_MODE);
        flags = mem_read16(ctx, em + EMIT_FLAGS);
        if (spawn_mode == 0) {
            const u32 p = guest_call(ctx, PSO3_ParticleElem_SpawnMode0, elem_def, em + EMIT_POS, em + EMIT_DIR,
                                     rd(ctx, em + EMIT_PARENT), flags, mem_read16(ctx, em + EMIT_ARG));
            ctx->gpr[29] = p;
            if (p) pc_setup(ctx, f, p, 0, f + STK_PU_BUF_MODE0, f + STK_PU_WORD_MODE0, 0, 0);
        } else if (flags & (EMIT_F_AIMED | EMIT_F_ALT)) {
            /* flag 0x10: the emitter's EMIT_ARG; else (0x80) 0xFFFF */
            const u32 k = (flags & EMIT_F_AIMED) ? EMIT_F_AIMED : EMIT_F_ALT;
            const u32 x = (flags & EMIT_F_AIMED) ? mem_read16(ctx, em + EMIT_ARG) : 0xFFFF;
            u32 p = 0;
            if (spawn_mode == 1) {
                p = guest_call(ctx, PSO3_ParticleElem_SpawnMode1, elem_def, em + EMIT_POS, em + EMIT_DIR, rd(ctx, em + EMIT_PARENT), k, x);
                ctx->gpr[30] = p;
                if (p) pc_setup(ctx, f, p, 0, k == EMIT_F_AIMED ? f + STK_PU_BUF_MODE1_AIMED : f + STK_PU_BUF_MODE1, k == EMIT_F_AIMED ? f + STK_PU_WORD_MODE1_AIMED : f + STK_PU_WORD_MODE1, 1, 0);
            } else if (spawn_mode == 2) {
                p = guest_call(ctx, PSO3_ParticleElem_SpawnMode2, elem_def, em + EMIT_POS, rd(ctx, em + EMIT_PARENT), k, x);
                ctx->gpr[30] = p;
                if (p) {
                    pc_setup(ctx, f, p, 0, k == EMIT_F_AIMED ? f + STK_PU_BUF_MODE2_AIMED : f + STK_PU_BUF_MODE2, k == EMIT_F_AIMED ? f + STK_PU_WORD_MODE2_AIMED : f + STK_PU_WORD_MODE2, 1, k == EMIT_F_AIMED);
                    if (k == EMIT_F_AIMED) {
                        mem_write32(ctx, em + EMIT_STATE, rd(ctx, em + EMIT_STATE) | 1);
                        guest_call(ctx, PSO3_TParticleCtrl_SetTargetPoint, p, em + EMIT_TARGET);
                    }
                }
            }
        } else if (spawn_mode < 3) {
            ctx->gpr[12] = rd(ctx, GAME_PARTICLE_SPAWNERS + (u32)spawn_mode * 8 + 4);
            const u32 p = guest_call(ctx, ctx->gpr[12], elem_def, em + EMIT_POS, rd(ctx, em + EMIT_PARENT));
            ctx->gpr[30] = p;
            if (p) {
                pc_setup(ctx, f, p, 1, f + STK_PU_BUF_REG, f + STK_PU_WORD_REG, 1, 0);
                if (mem_read16(ctx, em + EMIT_FLAGS) & EMIT_F_TRAIL) guest_call(ctx, PSO3_TParticleCtrl_EnableTrailPass, p);
            }
        }
    }
tail:
    /* delete when asked to, or when the tick limit is reached */
    if (rd(ctx, em + EMIT_KILL) == 1) guest_call(ctx, PSO3_UIObject_MarkForDelete, em);
    {
        const s32 tick_limit = (s32)rd(ctx, em + EMIT_TICK_LIMIT);
        if (tick_limit != 0 && (s32)rd(ctx, em + EMIT_TICKS) >= tick_limit) guest_call(ctx, PSO3_UIObject_MarkForDelete, em);
    }
out:
    ctx->ps1[31] = g_f32(ctx, f + 0xBC); ctx->fpr[31] = s31f;
    lmw(ctx, 29, saved_gprs);
    port_frame_leave(ctx, 0xC0);
}

/* PSO3_ParticleElem2_Update(el) (original: 0x8003A930): the speed (+0x68) decays by the definition's
 * (+0x20) factor (+0x50) and the particle moves that far toward its goal (+0x30; Vec3_MoveTowards: the
 * step into +0x3C, then added to the position +0x70); size (+0x28 / +0x2C) decays by def +0x2C; age
 * (+0x58) advances by +0x5C. The fade is the lesser of fade-in (age x +0x60 while under def +0x58) and
 * fade-out ((1 - age) x +0x64 while under def +0x5C). Colour channels (def +0x6C..+0x74 x age + base:
 * the element's +0x4C.. for flag 0x100 (+0x24), else def +0x7C..) are clamped; batches (GAME_QUAD_BATCHES
 * by kind +0x1C, entry +0x28) with bit 1 take the fade in the colour (alpha 1), else in the alpha. The
 * ARGB bytes go to +0x90. The animation frame (+0x94) follows the age (def +0x88 bit 0x10) or steps,
 * wrapping at the batch's frame count (+0xC). Flag 0x10 aims at a target (+0xC4 for +0xD0 bit 1, else
 * the field object +0x26's position, virtual +0x24 of +0x18; gone - the particle is deleted): the offset
 * into +0x7C. A texture animation (+0xB8) advances +0xBC by +0xC0, held at its last frame. Then
 * TExpireEffectC_CheckExpire */
void port_ParticleElem2_Update(CPUState* ctx) {
    const u32 el = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x40);
    mem_write32(ctx, f + 0x3C, ctx->gpr[31]);
    const u32 s31 = ctx->gpr[31];
    ctx->gpr[31] = el;
    /* speed decays; move toward the goal; the step is what moved */
    R_LFS(1, el + PART_SPEED); R_LFS(0, rd(ctx, el + PART_ELEM) + PDEF_SPEED_DECAY);
    R_FMULS(0, 1, 0); R_STFS(0, el + PART_SPEED);
    /* speed decays; move toward the goal; the step is what moved */
    R_LFS(1, el + PART_SPEED);
    guest_call(ctx, PSO3_Vec3_MoveTowards, el + PART_POS_X, el + PART_GOAL, f + STK_E2U_STEP);
    for (u32 i = 0; i < 3; i++) {
        R_LFS(1, f + STK_E2U_STEP + 4 * i); R_LFS(0, el + PART_POS_X + 4 * i);
        R_FSUBS(0, 1, 0); R_STFS(0, el + PART_STEP + 4 * i);
    }
    guest_call(ctx, PSO3_Nj_Vec3_Add, el + PART_POS_X, el + PART_STEP);
    /* sizes decay, the age advances, fade = the lesser of fade-in and fade-out */
    R_LFS(3, GUEST_R2 - POOL_ONE_79D8);
    R_LFS(1, el + PART_SIZE_X); R_LFS(0, rd(ctx, el + PART_ELEM) + PDEF_SIZE_DECAY); R_FMULS(0, 1, 0); R_STFS(0, el + PART_SIZE_X);
    R_LFS(1, el + PART_SIZE_Y); R_LFS(0, rd(ctx, el + PART_ELEM) + PDEF_SIZE_DECAY); R_FMULS(0, 1, 0); R_STFS(0, el + PART_SIZE_Y);
    R_LFS(1, el + PART_LIFE); R_LFS(0, el + PART_LIFE_STEP); R_FADDS(0, 1, 0); R_STFS(0, el + PART_LIFE);
    R_FMR(4, 3);
    const u32 def = rd(ctx, el + PART_ELEM);
    R_LFS(0, el + PART_LIFE);
    R_LFS(1, def + PDEF_FADE_IN_END);
    if (ctx->fpr[1] > ctx->fpr[0]) { R_LFS(1, el + PART_FADE_IN); R_FMULS(3, 0, 1); }
    R_LFS(2, GUEST_R2 - POOL_ONE_79D8); R_LFS(1, def + PDEF_FADE_OUT_START);
    R_FSUBS(2, 2, 0);
    if (ctx->fpr[2] < ctx->fpr[1]) { R_LFS(1, el + PART_FADE_OUT); R_FMULS(4, 2, 1); }
    if (ctx->fpr[3] < ctx->fpr[4]) R_FMR(1, 3); else R_FMR(1, 4);
    const u32 batch = rd(ctx, rd(ctx, GAME_QUAD_BATCHES + 4 * mem_read16(ctx, el + PART_KIND)) + QSB_CONFIG);
    const int tinted = rd(ctx, batch) & 1;
    const int own = mem_read16(ctx, el + PART_FLAGS) & PART_F_OWN_COLOUR;
    /* the three colour channels: rate x age + base, clamped */
    pe2_channel(ctx, def + PDEF_COLOUR_RATE_0, own ? el + PART_OWN_COLOUR_R : def + PDEF_COLOUR_BASE_0, tinted, 2);
    pe2_channel(ctx, def + PDEF_COLOUR_RATE_1, own ? el + PART_OWN_COLOUR_G : def + PDEF_COLOUR_BASE_1, tinted, 3);
    pe2_channel(ctx, def + PDEF_COLOUR_RATE_2, own ? el + PART_OWN_COLOUR_B : def + PDEF_COLOUR_BASE_2, tinted, 6);
    if (tinted) R_LFS(1, GUEST_R2 - POOL_ONE_79D8);
    R_LFS(0, GUEST_R2 - POOL_254_79D0);
    R_FMULS(4, 0, 1); R_FMULS(1, 0, 3); R_FMULS(2, 0, 2); R_FMULS(0, 0, 6);
    const u32 ca = fctiwz_to(ctx, 4, f + STK_E2U_CVT0);
    const u32 c0 = fctiwz_to(ctx, 2, f + STK_E2U_CVT1);
    const u32 c1 = fctiwz_to(ctx, 1, f + STK_E2U_CVT2);
    const u32 c2 = fctiwz_to(ctx, 0, f + STK_E2U_CVT3);
    mem_write8(ctx, f + STK_E2U_ARGB, (u8)ca); mem_write8(ctx, f + STK_E2U_ARGB + 1, (u8)c0);
    mem_write8(ctx, f + STK_E2U_ARGB + 2, (u8)c1); mem_write8(ctx, f + STK_E2U_ARGB + 3, (u8)c2);
    /* pack the ARGB bytes */
    mem_write32(ctx, el + PART_COLOUR, rd(ctx, f + STK_E2U_ARGB));
    /* the animation frame follows the age, or steps and wraps at the frame count */
    const s32 frames = (s32)rd(ctx, rd(ctx, rd(ctx, GAME_QUAD_BATCHES + 4 * mem_read16(ctx, el + PART_KIND)) + QSB_CONFIG) + QSC_LIST_COUNT);
    if (mem_read8(ctx, rd(ctx, el + PART_ELEM) + PARTELEM_FLAGS) & PARTELEM_F_FRAME_BY_LIFE) {
        mem_write32(ctx, f + STK_E2U_MAGIC_LO, (u32)(frames - 1) ^ 0x80000000u); mem_write32(ctx, f + STK_E2U_MAGIC_HI, 0x43300000u);
        ctx->fpr[1] = lfd_at(ctx, GAME_MAGIC_S32_N);
        R_LFS(2, el + PART_LIFE);
        ctx->fpr[0] = lfd_at(ctx, f + STK_E2U_MAGIC_HI);
        R_FSUBS(0, 0, 1); R_FMULS(0, 2, 0);
        mem_write8(ctx, el + PART_ANIM_FRAME, (u8)fctiwz_to(ctx, 0, f + STK_E2U_CVT2));
    } else {
        mem_write8(ctx, el + PART_ANIM_FRAME, (u8)(mem_read8(ctx, el + PART_ANIM_FRAME) + 1));
        if (!(frames > (s32)(int8_t)mem_read8(ctx, el + PART_ANIM_FRAME))) mem_write8(ctx, el + PART_ANIM_FRAME, 0);
    }
    /* a following particle: offset to the target object's position */
    if (mem_read16(ctx, el + PART_FLAGS) & PART_F_FOLLOW) {
        u32 p;
        if (rd(ctx, el + PART_TARGET_FLAGS) & 1) p = el + PART_TARGET_VEC;
        else {
            const u32 o = guest_call(ctx, PSO3_FieldObj_FindById, mem_read16(ctx, el + PART_FOLLOW_ID));
            if (o == 0) { guest_call(ctx, PSO3_UIObject_MarkForDelete, el); goto out; }
            ctx->gpr[12] = rd(ctx, rd(ctx, o + TOBJ_VTABLE) + VT_GET_POSITION);
            p = guest_call(ctx, ctx->gpr[12], o);
        }
        for (u32 i = 0; i < 3; i++) {
            R_LFS(1, p + 4 * i); R_LFS(0, el + PART_GOAL + 4 * i);
            R_FSUBS(0, 1, 0); R_STFS(0, el + PART_OFFSET_X + 4 * i);
        }
    }
    /* texture animation: advance the frame, held at the last */
    if (rd(ctx, el + PART_MOTION) != 0) {
        R_LFS(1, el + PART_MOTION_FRAME); R_LFS(0, el + PART_MOTION_STEP);
        ctx->fpr[2] = lfd_at(ctx, GAME_MAGIC_U32_N);
        R_FADDS(0, 1, 0); R_STFS(0, el + PART_MOTION_FRAME);
        mem_write32(ctx, f + STK_E2U_MAGIC_HI, 0x43300000u);
        const u32 last = rd(ctx, rd(ctx, el + PART_MOTION) + 4) - 1;
        R_LFS(0, el + PART_MOTION_FRAME);
        mem_write32(ctx, f + STK_E2U_MAGIC_LO, last);
        ctx->fpr[1] = lfd_at(ctx, f + STK_E2U_MAGIC_HI);
        R_FSUBS(1, 1, 2);
        if (ctx->fpr[1] < ctx->fpr[0] || ctx->fpr[1] == ctx->fpr[0]) R_STFS(1, el + PART_MOTION_FRAME);
    }
    guest_call(ctx, PSO3_TExpireEffectC_CheckExpire, el);
out:
    ctx->gpr[31] = s31;
    port_frame_leave(ctx, 0x40);
}

/* PSO3_ParticleElem2_Render(p) (original: 0x8003AEAC): while the owner chain lives. A streak (def +0x88
 * bit 4) faces along its step (+0x3C): its screen angle (atan2 of the projected step x
 * GAME_PARTICLE2_ANGLE_SCALE) into +0x96 and its size the def's +0x60 / +0x64 x the step length (none -
 * not drawn); else the size is +0x28 / +0x2C. Both x the scale +0xA4 / +0xA8. Drawn as a 3D model (+0x24
 * bit 0x200: placed at the position - plus +0x7C for a streak - scaled, turned to the step's angles
 * (Vec3_ToAngles, Z / X / Y) for a streak, the camera yaw for 0x1000, fog off, the shadow projection
 * (r2-0x79CC) and shadow TEV for 0x400, else the material colour with the render mode | 0x8021 saved and
 * restored), a billboard (0x2000 indirect, 0x400 plain), or queued on a quad-sprite batch (the second set
 * for def bit 0x20) */
void port_ParticleElem2_Render(CPUState* ctx) {
    const u32 p = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x70);
    port_save_fpr(ctx, f + 0x60, 31);
    const f64 s31f = ctx->fpr[31];
    mem_write32(ctx, f + 0x5C, ctx->gpr[31]);
    const u32 s31 = ctx->gpr[31];
    ctx->gpr[31] = p;
    if (guest_call(ctx, PSO3_TObject_IsAliveChain, p) == 0) goto out;
    /* a streak: faces along its step, sized by the step length (none: not drawn) */
    if (mem_read8(ctx, rd(ctx, p + PART_ELEM) + PARTELEM_FLAGS) & PARTELEM_F_STREAK) {
        pe2_pos(ctx, p, f + STK_E2R_POS, mem_read16(ctx, p + PART_FLAGS) & PART_F_FOLLOW);
        for (u32 i = 0; i < 3; i++) { R_LFS(1, f + STK_E2R_POS + 4 * i); R_LFS(0, p + PART_STEP + 4 * i); R_FADDS(0, 1, 0); R_STFS(0, f + STK_E2R_END + 4 * i); }
        guest_call(ctx, PSO3_Nj_Vec3_Length, p + PART_STEP);
        R_FMR(31, 1);
        R_LFS(0, GUEST_R2 - POOL_ZERO_79D4);
        if (ctx->fpr[0] == ctx->fpr[31]) goto out;
        guest_call(ctx, PSO3_Nj_ProjectToScreen, 0, f + STK_E2R_POS, f + STK_E2R_SCREEN_A);
        guest_call(ctx, PSO3_Nj_ProjectToScreen, 0, f + STK_E2R_END, f + STK_E2R_SCREEN_B);
        R_LFS(2, f + STK_E2R_SCREEN_B); R_LFS(0, f + STK_E2R_SCREEN_A); R_LFS(1, f + STK_E2R_SCREEN_B + 4);
        R_FSUBS(2, 2, 0); R_LFS(0, f + STK_E2R_SCREEN_A + 4); R_FSUBS(1, 1, 0);
        R_STFS(2, f + STK_E2R_SCREEN_B); R_STFS(1, f + STK_E2R_SCREEN_B + 4);
        guest_call(ctx, PSO3_atan2f);
        ctx->fpr[0] = lfd_at(ctx, GAME_PARTICLE2_ANGLE_SCALE) * ctx->fpr[1];
        mem_write16(ctx, p + PART_SPIN, (u16)fctiwz_to(ctx, 0, f + STK_E2R_CVT));
        R_LFS(0, rd(ctx, p + PART_ELEM) + PDEF_STREAK_W); R_FMULS(0, 0, 31); R_STFS(0, p + PART_DRAW_W);
        R_LFS(0, rd(ctx, p + PART_ELEM) + PDEF_STREAK_H); R_FMULS(0, 0, 31); R_STFS(0, p + PART_DRAW_H);
    } else {
        R_LFS(0, p + PART_SIZE_X); R_STFS(0, p + PART_DRAW_W);
        R_LFS(0, p + PART_SIZE_Y); R_STFS(0, p + PART_DRAW_H);
    }
    /* drawn size = size x scale */
    R_LFS(1, p + PART_DRAW_W); R_LFS(0, p + PART_SCALE_X); R_FMULS(0, 1, 0); R_STFS(0, p + PART_DRAW_W);
    R_LFS(1, p + PART_DRAW_H); R_LFS(0, p + PART_SCALE_Y); R_FMULS(0, 1, 0); R_STFS(0, p + PART_DRAW_H);
    {
        const u32 flags = mem_read16(ctx, p + PART_FLAGS);
        /* a 3D model: placed, scaled, turned, drawn with its own texlist / motion */
        if (flags & PART_F_MODEL) {
            if (guest_call(ctx, PSO3_SplitScreen_IsActive) != 0 && (mem_read16(ctx, p + PART_FLAGS) & PART_F_SHADOW)) goto out;
            if (!rd(ctx, p + PART_TEXLIST) || !rd(ctx, p + PART_MODEL)) goto out;
            for (u32 i = 0; i < 3; i++) mem_write32(ctx, f + STK_E2R_ANGLES + 4 * i, rd(ctx, GAME_PARTICLE2_ANGLES0 + 4 * i));
            guest_call(ctx, PSO3_Vec3_ToAngles, p + PART_STEP, f + STK_E2R_ANGLES, f + STK_E2R_ANGLES + 8);
            const int streak = mem_read8(ctx, rd(ctx, p + PART_ELEM) + PARTELEM_FLAGS) & PARTELEM_F_STREAK;
            pe2_pos(ctx, p, f + STK_E2R_TRANSLATE, streak);
            guest_call(ctx, PSO3_Nj_PushMatrix);
            guest_call(ctx, PSO3_Nj_Translate, f + STK_E2R_TRANSLATE);
            R_LFS(1, p + PART_DRAW_W); R_FMR(2, 1); R_FMR(3, 1);
            guest_call(ctx, PSO3_Nj_Scale, 0);
            if (mem_read8(ctx, rd(ctx, p + PART_ELEM) + PARTELEM_FLAGS) & PARTELEM_F_STREAK) {
                guest_call(ctx, PSO3_Nj_RotateZ, 0, rd(ctx, f + STK_E2R_ANGLES + 8));
                guest_call(ctx, PSO3_Nj_RotateX, 0, rd(ctx, f + STK_E2R_ANGLES));
                guest_call(ctx, PSO3_Nj_RotateY, 0, rd(ctx, f + STK_E2R_ANGLES + 4));
            }
            if (mem_read16(ctx, p + PART_FLAGS) & PART_F_CAMERA_YAW) {
                const u32 cam = rd(ctx, GAME_CAMERA_OBJ);
                if (cam) guest_call(ctx, PSO3_Nj_RotateY, 0, rd(ctx, cam + CAMERA_YAW));
            }
            guest_call(ctx, PSO3_Fog_Disable);
            if (mem_read16(ctx, p + PART_FLAGS) & PART_F_SHADOW) {
                R_LFS(1, GUEST_R2 - POOL_1_33_79CC);
                guest_call(ctx, PSO3_Shadow_SetupProjection);
            }
            guest_call(ctx, PSO3_Nj_RotateY, 0, (u32)(s32)(s16)mem_read16(ctx, p + PART_SPIN));
            const int shadow = mem_read16(ctx, p + PART_FLAGS) & PART_F_SHADOW;
            if (shadow) guest_call(ctx, PSO3_Gfx_SetupShadowTev, 0);
            else {
                const u32 mode = rd(ctx, NJ_RENDER_MODE);
                mem_write32(ctx, GAME_SAVED_RENDER_MODE, mode);
                mem_write32(ctx, NJ_RENDER_MODE, mode | PART_RENDER_MODE_BITS);
                const u32 bit0 = guest_call(ctx, PSO3_TBillboardSprite_IsTexFlagBit0, p);
                guest_call(ctx, PSO3_TBillboardSprite_SetupMaterialColor, p, (s32)bit0 != 0 ? 1 : 0);
            }
            guest_call(ctx, PSO3_Nj_SetTexList, rd(ctx, p + PART_TEXLIST));
            guest_call(ctx, PSO3_Nj_SetModel, 3);
            if (rd(ctx, p + PART_MOTION)) { R_LFS(1, p + PART_MOTION_FRAME); guest_call(ctx, PSO3_Nj_DrawMotion, rd(ctx, p + PART_MODEL), rd(ctx, p + PART_MOTION)); }
            else guest_call(ctx, PSO3_Nj_DrawObject, rd(ctx, p + PART_MODEL));
            if (mem_read16(ctx, p + PART_FLAGS) & PART_F_SHADOW) guest_call(ctx, PSO3_Stub_Return0_Thunk);
            else mem_write32(ctx, NJ_RENDER_MODE, rd(ctx, GAME_SAVED_RENDER_MODE));
            guest_call(ctx, PSO3_Fog_Enable);
            guest_call(ctx, PSO3_Nj_PopMatrix);
        } else if (flags & PART_F_INDIRECT) {
            /* billboards */
            guest_call(ctx, PSO3_TBillboardSprite_DrawBillboardIndirect, p);
        } else if (flags & PART_F_SHADOW) {
            guest_call(ctx, PSO3_TBillboardSprite_DrawBillboard, p);
        } else {
            /* a quad sprite: queued on the kind's batch (second set for def bit 0x20) */
            const u32 k = mem_read16(ctx, p + PART_KIND) + ((mem_read8(ctx, rd(ctx, p + PART_ELEM) + PARTELEM_FLAGS) & PARTELEM_F_KIND2) ? PARTELEM_KIND2_OFFSET : 0);
            guest_call(ctx, PSO3_QuadSprite_PushInstance, rd(ctx, GAME_QUAD_BATCHES + k * 4), p + PART_QUAD);
        }
    }
out:
    ctx->ps1[31] = g_f32(ctx, f + 0x6C); ctx->fpr[31] = s31f;
    ctx->gpr[31] = s31;
    port_frame_leave(ctx, 0x70);
}

/* PSO3_ParticleElem_SpawnRegisteredAlt(e, p, pos, dir, a5) (original: 0x8003A400): constructs a particle
 * element (ParticleElem_BaseCtor(e, p, a5), vtable GAME_PARTICLE_ALT_VTABLE) from the spawner parameters
 * p at pos, keeping dir (+0x98..). With r = rand() as a single and u = r x pool -0x79E8 (the 0..1 scale),
 * each draw in the original's order: the position jitter (+0xD4 / +0xD8 / +0x74 = pos + pool -0x79EC x
 * p+0x18 / +0x20 / +0x1C x (u - pool -0x79E4)), the start position (+0x30..), the size (+0x28 = +0x2C =
 * p+0x24 + p+0x28 x u), the life rate (+0x5C = pool -0x7A08 / life, life p+0x48 + p+0x4C x u truncated, or
 * with p+0x88 bit 0 the frame count of the kind's quad batch, GAME_QUAD_BATCHES[+0x1C] +0x28 -> +0xC), the
 * speeds +0x3C (p+0x30 + p+0x74 x u) / +0x40 (p+0x34 + p+0x68 x u), the spin +0xE8 / start angle +0x96 and
 * +0xEC (pool -0x7A04 x pool -0x79E0 x u, truncated), +0xE0 (p+0x60 + p+0x64 x u) and +0x68 (u - pool
 * -0x79E4), +0xE4 pool -0x7A00. Flag 0x2000 at +0x24 calls Thunk_801960f0(0x1F). Returns e */
void port_ParticleElem_SpawnRegisteredAlt(CPUState* ctx) {
    const u32 e = ctx->gpr[3], p = ctx->gpr[4], pos = ctx->gpr[5], dir = ctx->gpr[6], a5 = ctx->gpr[7];
    const u32 f = port_frame_enter(ctx, 0x60);
    u32 s[4];
    stmw(ctx, f + 0x50, 28, s);
    ctx->gpr[31] = pos; ctx->gpr[29] = e; ctx->gpr[30] = p; ctx->gpr[28] = dir;
    guest_call(ctx, PSO3_ParticleElem_BaseCtor, e, p, a5);
    mem_write32(ctx, e + TOBJ_VTABLE, GAME_PARTICLE_ALT_VTABLE);
    for (u32 i = 0; i < 0xC; i += 4) mem_write32(ctx, e + PART_ROT_X + i, rd(ctx, dir + i));
#define SPA_K(off) ((f64)g_f32(ctx, GUEST_R2 - (off)))
#define SPA_F(a)   ((f64)g_f32(ctx, (a)))
    /* the position jitter: pos + k x p[..] x (u - half) */
    static const u32 jp[3] = { PDEF_JITTER_X, PDEF_JITTER_Z, PDEF_JITTER_Y }, jpos[3] = { 0, 8, 4 }, jdst[3] = { 0xD4, 0xD8, PART_POS_Y };
    for (u32 i = 0; i < 3; i++) {
        const f64 r = spa_rand(ctx, f + 8 + 8 * i);
        const f64 c = fmsubs_x(ctx, SPA_K(POOL_1_OVER_32768_79E8), r, SPA_K(POOL_HALF_79E4));
        const f64 k = (f64)fm(SPA_K(POOL_TWO_79EC), SPA_F(p + jp[i]));
        spa_store(ctx, e + jdst[i], fmadds_x(ctx, k, c, SPA_F(pos + jpos[i])));
    }
    spa_copy(ctx, e + PART_GOAL, pos); spa_copy(ctx, e + PART_GOAL + 8, pos + 8); spa_copy(ctx, e + PART_GOAL + 4, e + PART_POS_Y);
    /* the size */
    {
        const f64 u = (f64)fm(SPA_K(POOL_1_OVER_32768_79E8), spa_rand(ctx, f + 0x20));
        spa_store(ctx, e + PART_SIZE_X, fmadds_x(ctx, SPA_F(p + PDEF_SIZE_SPREAD), u, SPA_F(p + PDEF_SIZE_BASE)));
        spa_copy(ctx, e + PART_SIZE_Y, e + PART_SIZE_X);
    }
    /* the life rate */
    {
        const f64 u = (f64)fm(SPA_K(POOL_1_OVER_32768_79E8), spa_rand(ctx, f + 0x28));
        const f64 spread = magic_single(ctx, f + 0x30, rd(ctx, p + PDEF_LIFE_SPREAD), true);
        const f64 base = magic_single(ctx, f + 0x38, rd(ctx, p + PDEF_LIFE_BASE), true);
        u32 life = (u32)spa_int(ctx, fmadds_x(ctx, spread, u, base), f + 0x40);
        if (mem_read8(ctx, p + PARTELEM_FLAGS) & PARTELEM_F_LIFE_FROM_FRAMES)
            life = rd(ctx, rd(ctx, rd(ctx, GAME_QUAD_BATCHES + 4 * mem_read16(ctx, e + PART_KIND)) + QSB_CONFIG) + QSC_LIST_COUNT);
        spa_store(ctx, e + PART_LIFE_STEP, (f64)fd(SPA_K(POOL_ONE_7A08), magic_single(ctx, f + 0x40, life, true)));
    }
    /* the speeds */
    {
        const f64 u = (f64)fm(SPA_K(POOL_1_OVER_32768_79E8), spa_rand(ctx, f + 0x40));
        spa_store(ctx, e + PART_STEP, fmadds_x(ctx, SPA_F(p + PDEF_ALT_SPEED_A_SPREAD), u, SPA_F(p + PDEF_SPEED_A_BASE)));
    }
    {
        const f64 u = (f64)fm(SPA_K(POOL_1_OVER_32768_79E8), spa_rand(ctx, f + 0x38));
        spa_store(ctx, e + PART_STEP + 4, fmadds_x(ctx, SPA_F(p + PDEF_ALT_SPEED_B_SPREAD), u, SPA_F(p + PDEF_SPEED_B_BASE)));
    }
    /* the spin, +0xE0, the start angle */
    {
        const f64 u = (f64)fm(SPA_K(POOL_1_OVER_32768_79E8), spa_rand(ctx, f + 0x30));
        const f64 v = (f64)fm(SPA_K(POOL_ANGLE_PER_DEG_7A04), (f64)fm(SPA_K(POOL_360_79E0), u));
        mem_write32(ctx, e + PART_ORBIT_ANGLE, (u32)spa_int(ctx, v, f + 0x28));
    }
    {
        const f64 u = (f64)fm(SPA_K(POOL_1_OVER_32768_79E8), spa_rand(ctx, f + 0x20));
        spa_store(ctx, e + PART_RADIUS, fmadds_x(ctx, SPA_F(p + PDEF_ALT_RADIUS_SPREAD), u, SPA_F(p + PDEF_ALT_RADIUS_BASE)));
    }
    {
        const f64 u = (f64)fm(SPA_K(POOL_1_OVER_32768_79E8), spa_rand(ctx, f + 0x18));
        const f64 v = (f64)fm(SPA_K(POOL_ANGLE_PER_DEG_7A04), (f64)fm(SPA_K(POOL_360_79E0), u));
        mem_write32(ctx, e + PART_ANGLE, (u32)spa_int(ctx, v, f + 0x10));
    }
    mem_write16(ctx, e + PART_SPIN, (u16)rd(ctx, e + PART_ORBIT_ANGLE));
    {
        const f64 r = spa_rand(ctx, f + 8);
        spa_store(ctx, e + PART_SPEED, fmsubs_x(ctx, SPA_K(POOL_1_OVER_32768_79E8), r, SPA_K(POOL_HALF_79E4)));
        spa_copy(ctx, e + PART_RISE, GUEST_R2 - POOL_ZERO_7A00);
    }
#undef SPA_K
#undef SPA_F
    if (mem_read16(ctx, e + PART_FLAGS) & PART_F_INDIRECT) guest_call(ctx, PSO3_Thunk_801960f0, 0x1F);
    lmw(ctx, 28, s);
    port_frame_leave(ctx, 0x60);
    ctx->gpr[3] = e;
}

/* PSO3_ParticleElem0_Ctor(e, p, pos, dir, a5, hw24, hw26) (original: 0x80038A70): the first-kind
 * element's constructor - ParticleElem_BaseCtor(e, p, a5), then the vtable GAME_PARTICLE0_VTABLE:
 * the three floats +0xD4 / +0xD8 / +0xDC = pool -0x7A38; the halfwords +0x24 = hw24 (with its bit
 * 0x0080, +0x95 = 1) and +0x26 = hw26; the direction vector kept from +0x98. Then 11 rand() values
 * in the original order, each through the signed 0x4330 magic double: with u a draw and
 * c = (u x pool -0x7A2C) - pool -0x7A30, the position jitter +0x70 = pos.x + p0x18 x c, +0x78 =
 * pos.y + p0x20 x c, +0x74 = pos.z + p0x1C x the same expression of a FRESH draw (unless p+0x88
 * bit 1: +0x74 = pos.z + p+0x1c exactly, no rand); the start position +0x30.. copied; the size
 * +0x28 = +0x2C = p+0x24 + p+0x28 x (u x pool -0x7A2C); the life RATE +0x5C = pool -0x7A34 / life,
 * the life = (s32)( (f64)(s32)u32 of p+0x4C x (u x pool -0x7A2C) + (f64)(s32)u32 of p+0x48 )
 * truncated - or, with p+0x88 bit 0, the frame count of the kind's quad batch
 * (GAME_QUAD_BATCHES[+0x1C] +0x28 -> +0xC), a fresh rand; the velocity +0x3C = p+0x30 + p+0x38 x
 * (u x pool -0x7A2C), +0x40 = p+0x34 + p+0x3C x the same with a fresh rand, +0x44 = pool -0x7A38;
 * the angle: (s16)( pool -0x7A24 x pool -0x7A10 x (u x pool -0x7A2C) ) truncated, passed to
 * Nj_SinCosA(e+0x3C, e+0x3C, idx) ALREADY (always). Then p+0x54 / +0x34 / +0x30 all exactly pool
 * -0x7A38 (0): the start angle +0x96 = 0 and +0x68 = that pool; otherwise fresh rands: +0x96 =
 * that truncation of another draw, +0x68 = (u' x pool -0x7A2C) - pool -0x7A30. Flag 0x2000 at
 * +0x24 calls Thunk_801960f0(0x1F). Returns e. */
void port_ParticleElem0_Ctor(CPUState* ctx) {
    const u32 e = ctx->gpr[3], p = ctx->gpr[4], pos = ctx->gpr[5], dir = ctx->gpr[6];
    const u32 a5 = ctx->gpr[7], hw24 = ctx->gpr[8], hw26 = ctx->gpr[9];
    const u32 f = port_frame_enter(ctx, 0x50);
    u32 s[6];
    stmw(ctx, f + 0x38, 26, s);
    ctx->gpr[31] = pos; ctx->gpr[29] = e; ctx->gpr[30] = p; ctx->gpr[26] = dir;
    ctx->gpr[27] = hw24; ctx->gpr[28] = hw26;
    guest_call(ctx, PSO3_ParticleElem_BaseCtor, e, p, a5);
    mem_write32(ctx, e + TOBJ_VTABLE, GAME_PARTICLE0_VTABLE);
#define PC_K(off) ((f64)g_f32(ctx, GUEST_R2 - (off)))
#define PC_F(a)   ((f64)g_f32(ctx, (a)))
    ctx->fpr[0] = PC_K(POOL_ZERO_7A38); ctx->ps1[0] = ctx->fpr[0];
    R_STFS(0, e + PART_AUX_VEC); R_STFS(0, e + PART_AUX_VEC + 4); R_STFS(0, e + PART_AUX_VEC + 8);
    mem_write16(ctx, e + PART_FLAGS, (u16)hw24);
    if ((u16)hw24 & 0x80) mem_write8(ctx, e + PART_MARK, 1);
    mem_write16(ctx, e + PART_FOLLOW_ID, (u16)hw26);
    for (u32 i = 0; i < 0xC; i += 4) mem_write32(ctx, e + PART_ROT_X + i, rd(ctx, dir + i));
    /* the position jitter (+0x70 / +0x78 / +0x74): pos + p[..] x (u x K - half) */
    {
        static const u32 pk[3] = { PDEF_JITTER_X, PDEF_JITTER_Z, PDEF_JITTER_Y }, pp[3] = { 0, 8, 4 }, jd[3] = { PART_POS_X, PART_POS_Z, PART_POS_Y };
        for (u32 i = 0; i < 3; i++) {
            if (i == 2 && (mem_read8(ctx, p + PARTELEM_FLAGS) & PARTELEM_F_NO_Z_JITTER)) {          /* bit 1 = no z jitter: fadds */
                R_LFS(1, pos + pp[i]); R_LFS(0, p + pk[i]); R_FADDS(0, 1, 0); R_STFS(0, e + jd[i]);
                continue;
            }
            const f64 u = spa_rand(ctx, i < 2 ? f + 8 + 8 * i : f + 0x10);
            const f64 c = fmsubs_x(ctx, PC_K(POOL_1_OVER_32768), u, PC_K(POOL_HALF));
            spa_store(ctx, e + jd[i], fmadds_x(ctx, PC_F(p + pk[i]), c, PC_F(pos + pp[i])));
        }
    }
    /* the start position +0x30 / +0x38 / +0x34 = pos */
    { R_LFS(0, pos + 0); R_STFS(0, e + PART_GOAL); R_LFS(0, pos + 8); R_STFS(0, e + PART_GOAL + 8);
      R_LFS(0, pos + 4); R_STFS(0, e + PART_GOAL + 4); }
    /* the size +0x28 = +0x2C = p+0x24 + p+0x28 x (u x K) */
    {
        const f64 u = (f64)fm(PC_K(POOL_1_OVER_32768), spa_rand(ctx, f + 0x10));
        spa_store(ctx, e + PART_SIZE_X, fmadds_x(ctx, PC_F(p + PDEF_SIZE_SPREAD), u, PC_F(p + PDEF_SIZE_BASE)));
        R_LFS(0, e + PART_SIZE_X); R_STFS(0, e + PART_SIZE_Y);
    }
    /* the life rate +0x5C = pool -0x7A34 / life (the p+0x4C spread x the fresh u + the p+0x48 base,
     * truncated; with p+0x88 bit 0 the kind's quad-batch frame count) */
    {
        const f64 u = spa_rand(ctx, f + 8);
        const f64 k = (f64)fm(PC_K(POOL_1_OVER_32768), u);
        const f64 spread = spa_u2d(ctx, f + 0x18, rd(ctx, p + PDEF_LIFE_SPREAD));
        const f64 base = spa_u2d(ctx, f + 0x20, rd(ctx, p + PDEF_LIFE_BASE));
        u32 life = (u32)spa_int(ctx, fmadds_x(ctx, spread, k, base), f + 0x28);
        if (mem_read8(ctx, p + PARTELEM_FLAGS) & PARTELEM_F_LIFE_FROM_FRAMES)
            life = rd(ctx, rd(ctx, rd(ctx, GAME_QUAD_BATCHES + 4 * mem_read16(ctx, e + PART_KIND)) + QSB_CONFIG) + QSC_LIST_COUNT);
        spa_store(ctx, e + PART_LIFE_STEP, (f64)fd(PC_K(POOL_ONE_7A34), spa_u2d(ctx, f + 0x28, life)));
    }
    /* the velocity +0x3C / +0x40 / +0x44 */
    {
        const f64 u = spa_rand(ctx, f + 0x28);
        spa_store(ctx, e + PART_STEP, fmadds_x(ctx, PC_F(p + PDEF_SPEED_A_SPREAD), (f64)fm(PC_K(POOL_1_OVER_32768), u), PC_F(p + PDEF_SPEED_A_BASE)));
    }
    {
        const f64 u = spa_rand(ctx, f + 0x20);
        spa_store(ctx, e + PART_STEP + 4, fmadds_x(ctx, PC_F(p + PDEF_SPEED_B_SPREAD), (f64)fm(PC_K(POOL_1_OVER_32768), u), PC_F(p + PDEF_SPEED_B_BASE)));
    }
    { R_LFS(0, GUEST_R2 - POOL_ZERO_7A38); R_STFS(0, e + PART_STEP + 8); }
    /* the angle index of a fresh draw into Nj_SinCosA(e+0x3C, e+0x3C, idx) (always called) */
    {
        const u32 v = guest_call(ctx, PSO3_rand);
        const f64 a = (f64)fm(PC_K(POOL_ANGLE_PER_DEG_7A24), fm(PC_K(POOL_360_7A10), (f64)fm(PC_K(POOL_1_OVER_32768), (f64)(s32)v)));
        const s32 idx = spa_int(ctx, a, f + 0x10);
        guest_call(ctx, PSO3_Nj_SinCosA, e + PART_STEP, e + PART_STEP, (u32)idx);
    }
    /* the start angle +0x96 and +0x68: rest only when p+0x54 / +0x34 / +0x30 are all exactly
     * pool -0x7A38 (checked in this order) */
    {
        const f64 zero = PC_K(POOL_ZERO_7A38);
        if (PC_F(p + PDEF_GRAVITY) != zero || PC_F(p + PDEF_SPEED_B_BASE) != zero || PC_F(p + PDEF_SPEED_A_BASE) != zero) {
            const f64 u = spa_rand(ctx, f + 0x28);
            mem_write16(ctx, e + PART_SPIN,
                        (u16)spa_int(ctx, fm(PC_K(POOL_ANGLE_PER_DEG_7A24), fm(PC_K(POOL_360_7A10), (f64)fm(PC_K(POOL_1_OVER_32768), u))), f + 0x20));
            const f64 u2 = spa_rand(ctx, f + 0x18);
            spa_store(ctx, e + PART_SPEED, fmsubs_x(ctx, PC_K(POOL_1_OVER_32768), u2, PC_K(POOL_HALF)));
        } else {
            mem_write16(ctx, e + PART_SPIN, 0);
            R_LFS(1, GUEST_R2 - POOL_ZERO_7A38); R_STFS(1, e + PART_SPEED);
        }
    }
#undef PC_K
#undef PC_F
    if (mem_read16(ctx, e + PART_FLAGS) & PART_F_INDIRECT) guest_call(ctx, PSO3_Thunk_801960f0, 0x1F);
    lmw(ctx, 26, s);
    port_frame_leave(ctx, 0x50);
    ctx->gpr[3] = e;
}
