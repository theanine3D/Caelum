/* object.c - sys: 39 port(s), split out of hand_drwc.c, hand_scra.c, hand_scrb.c, hand_scrc.c, hand_scrd.c, render_draw.c; the original headers are in
 * caelum/port/_split_done/. See port.h for the rules of a port. */

#include "port.h"

#include "layout.h"

#define SCRB_STREAM_DONE  SMALL_DATA(-0x5B74)   /* bytes of the file already read */

#include <stdlib.h>

#include <stdio.h>

/* register-level float ops, lanes as the recompiler sets them (single ops: both; fmr / fneg: ps0) */
#define R_LFS(d, a)        set_both(ctx, d, (f64)g_f32(ctx, a))

#define R_FMULS(d, a, b)   set_both(ctx, d, (f64)fm(ctx->fpr[a], ctx->fpr[b]))

#define R_FSUBS(d, a, b)   set_both(ctx, d, (f64)fs(ctx->fpr[a], ctx->fpr[b]))

static const u32 K_CamFlags = G_CAM_FLAGS;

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

  /* (p) */
static const u32 K_scrb_TObject_Ctor   = PSO3_TObject_Ctor_80134A60;

static const u32 K_scrb_Global_Init37000 = PSO3_Global_Init37000;

  /* object list head the rel files hang from */
static const u32 K_scrb_Vtbl_RelFile   = G_VTBL_REL_FILE;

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

static const u32 K_scrb_Vtbl_TLight15      = G_VTBL_TLIGHT15;

static const u32 K_scrb_Vtbl_TLight16      = G_VTBL_TLIGHT16;

/* light state record at K_scrb_LightState */
enum {
    TLIGHT_DIR = 0x00,        /* normalised direction vector (3 floats) */
    TLIGHT_DIR2 = 0x0C,       /* direction vector used for the GX / Nj light (3 floats) */
    TLIGHT_B = 0x18,          /* 3 floats copied from source +0x18 */
    TLIGHT_COLOR = 0x28,      /* light colour r,g,b (3 floats) */
    TLIGHT_C = 0x38,          /* 3 floats copied from source +0x38 */
};

  /* __construct_array(arr, ctor, dtor, n, size) */
static const u32 K_scrb_Struct_Clear4Bytes = PSO3_Struct_Clear4Bytes;

static const u32 K_scrb_TObj_TestFlags334  = PSO3_TObj_TestFlags334;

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

/* TObject flag bits (u16 at TOBJ_FLAGS) */
enum {
    TOBJF_DELETE_PENDING = 0x01,   /* destroy at the next update pass */
    TOBJF_RESET_CHILDREN = 0x02,   /* delete the children, update once, clear the flag */
    TOBJF_STATE_MASK     = 0x0F,   /* none of these set = a normal running object */
    TOBJF_NO_RENDER      = 0x10,   /* skipped by the pass-1 render walk */
    TOBJF_DESTROYING     = 0x20,   /* the destructor has started */
    TOBJF_NO_RENDER2     = 0x100,  /* skipped by the pass-2 render walk */
    TOBJF_RENDER_PENDING = 0x200  /* drawn by RenderFlaggedChildren, then cleared */
};

/* TBinModel fields (as in sys/zz_modkit_loaders.c): the creator's callback and its argument */
enum { BM_USER_A = 0x41C, BM_USER_B = 0x420 };

/* TObjPlayer: the action palette (as in sys/window_meseta.c) */
enum { PLAYER_PALETTE = 0x500 };

/* TItemEquip fields (as in render/item.c) and the owner player's attach-position virtual */
enum { EQUIP_OWNER = 0xF0, EQUIP_MODEL = 0xF4, PLAYER_VF_ATTACH_POS = 0x104 };

/* Ninja object node (NJS_OBJECT, as in render/ninja_model.c) */
enum { NJNODE_ANGLES = 0x14, NJNODE_CHILD = 0x2C, NJNODE_SIBLING = 0x30 };

/* sine-sway motion object (as in ui/cfigure_creature_base.c) and its sequence record */
enum { SINE_SEQUENCE = 0x20, SINE_STEP = 0x88, SINE_SEQ_CURSOR = 0x8C, SINE_SEQ_END = 0x90, SEQ_ANGLE_ADD = 8, SEQ_SCALE_FACTOR = 0xC };

/* TObject vtable slots (byte offsets into the vtable) */
enum {
    TVT_DESTROY = 0x08,   /* destroy(obj, delete_flag) */
    TVT_UPDATE  = 0x0C,
    TVT_RENDER  = 0x10,
    TVT_RENDER2 = 0x14
};

/* camera controller (TCameraCtrl, the object at G_GAME_CAMERA_OBJ; names as in render/camera.c) */
enum {
    CAMCTRL_CELL_EYE    = 0xD4,    /* per local player, 12 bytes each: eye */
    CAMCTRL_CELL_TARGET = 0x104,   /*   and target */
    CAMB_CELL_STRIDE    = 0xC,
    CAMCTRL_EYE         = 0x178,   /* live eye, then target (6 floats) */
    CAMCTRL_FOV         = 0x19C,   /* the projection angle */
    CAMCTRL_EYE_GOAL    = 0x1A0,   /* desired eye and target (6 floats) */
    CAMCTRL_EYE_RATE    = 0x1B8,   /* fraction of the way the eye moves to its goal per frame */
    CAMCTRL_TARGET_RATE = 0x1BC
};

/* the camera base object (source of Obj_CopyLocalPlayerPosition; names as in render/camera.c) */
enum { CAMOBJ_EYE = 0x3C, CAMOBJ_AT = 0x48, CAMOBJ_ANGLE = 0x54, FOLLOWCAM_SPEED = 0x58, FOLLOWCAM_TARGET_SPEED = 0x5C };

/* follow camera (TFollowCamera) fields set by TObj_GetU16_1C_Thunk5 */
enum { FOLLOWCAM_TARGET = 0x1C, FOLLOWCAM_SLOT = 0x20 };

/* camera flag bits (G_CAM_FLAGS) */
enum { CAMF_COPY_LIVE_MASK = 0xC, CAMF_MODE_CHANGED = 0x40 };

/* pulsing colour object (Obj_UpdateCosineMotion): tick s16 at +0x1E, colour word at +0x24 */
enum { PULSE_TICK = 0x1E, PULSE_COLOR = 0x24, PULSE_PERIOD = 100 };

/* stack slots of Obj_UpdateCosineMotion (2^52 bias double, fctiwz results) */
enum { PULSE_STK_BIAS = 0x8, PULSE_STK_ANGLE = 0x10, PULSE_STK_B = 0x28, PULSE_STK_C = 0x18, PULSE_STK_A = 0x20 };

/* TCalendarTextDisplay fields (as in sys/obj_player_62.c) */
enum { CAL_ENABLED = 0x1C, CAL_ORIGIN_X = 0x20 };

/* TChoiceMenu fields (as in sys/heap_71.c) */
enum { CHOICEMENU_STATE = 0x24, CHOICEMENU_COUNTER = 0x38, CHOICEMENU_CHILD = 0x40 };

/* UiFade object (TObj8047f230): the 0x24 sub-record cleared by Struct24_ClearFloats / Struct24_Reset */
enum { UIFADE_STRUCT24 = 0x24 };

/* constant-pool floats of Obj_UpdateCosineMotion (r2 - x) */
enum {
    PULSE_C_HALF   = -0x6128,   /* f32 50.0: half period */
    PULSE_C_PERIOD = -0x612C,   /* f32 100.0: full period */
    PULSE_C_ONE    = -0x6120,   /* f32 1.0 */
    PULSE_C_ANGLE  = -0x611C,   /* f32 65536.0: phase 0..1 -> 16-bit angle */
    PULSE_C_SCALE  = -0x6124,   /* f32 0.85: cosine blend scale */
    PULSE_C_R0 = -0x610C,       /* f32 187.0: red / green / blue at blend 0 ... */
    PULSE_C_R1 = -0x6110,       /* f32 255.0: ... and at blend 1 */
    PULSE_C_G0 = -0x6104,       /* f32 83.0 */
    PULSE_C_G1 = -0x6108,       /* f32 174.0 */
    PULSE_C_B0 = -0x6114,       /* f32 19.0 */
    PULSE_C_B1 = -0x6118        /* f32 53.0 */
};

/* window controller (IsAliveChain_Thunk4): four tracked objects at +0x88, shown id at +0x28 */
enum { WINCTL_SHOWN_ID = 0x28, WINCTL_SLOTS = 0x88, WINCTL_SLOT_COUNT = 4 };

/* sine-motion height map (Obj_UpdateSineMotion): 64x64 bytes, 0xFF = empty cell */
enum { SMAP_SIZE = 0x40, SMAP_EMPTY = 0xFF, SMAP_MAX = 0xFE };
enum { SMAP_C_ANGLE_SCALE = 0x5354 };   /* r2 - x: f32 182.044 = 65536 / 360 (degrees -> 16-bit angle) */

static const u32 K_scrc_Vtbl_TObject = VTABLE_TObject;

/* ---- callee addresses ---- */
static const u32 K_TObject_Ctor        = PSO3_TObject_Ctor_80134A60;

static const u32 K_Heap_Alloc          = PSO3_Heap_Alloc_80134514;

static const u32 K_Vec2_Copy           = PSO3_Vec2_Copy_8002AE98;

static const u32 K_Nj_Sin              = PSO3_Nj_Sin_80384780;

static const u32 K_Table_GetU16        = PSO3_Table_GetU16;

static const u32 K_UIObject_MarkForDelete = PSO3_UIObject_MarkForDelete_80017B74;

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

static const u32 K_Object_GetSub4c     = PSO3_Object_GetSub4c;

static const u32 K_TAeLayer_Create     = PSO3_TAeLayer_Create;

static const u32 K_CardObjFlags_Set20  = PSO3_CardObjFlags_Set20_8024F244;

static const u32 K_TObj8047f230_Ctor   = PSO3_TObj8047f230_Ctor;

static const u32 K_Object_InitState1   = PSO3_Object_InitState1;

/* TCardAeFrameAnim fields (as in sys/obj_enemy_base.c): the AE package at +0x1C, the layers behind it,
 * the state words, and the UiFade object at +0x54 */
enum {
    AE_PLAYER = 0x1C,   /* offset of the AE player inside a layer */
    AEANIM_PACKAGE = 0x1C,
    AEANIM_CLIP_A = 0x20, AEANIM_CLIP_B = 0x24, AEANIM_CLIP_F = 0x34,
    AEANIM_STATE = 0x40, AEANIM_COUNTDOWN = 0x44, AEANIM_FRAME = 0x48, AEANIM_SKIP = 0x4C, AEANIM_TAIL_DONE = 0x50,
    AEANIM_FADE = 0x54
};

enum { AE_LAYER_VTABLE = VTABLE_TAeLayer, AE_CLIP_VTABLE = 0x8047B8C4, AE_OBJ_VTABLE = VTABLE_TAeObject };

static const u32 K_Struct24_ClearFloats = PSO3_Struct24_ClearFloats;

static const u32 K_Struct24_Reset      = PSO3_Struct24_Reset;

static const u32 K_Object_InitState1_  = PSO3_Object_InitState1;

static const u32 K_Struct_InitFlag8    = PSO3_Struct_InitFlag8;

static const u32 K_Object_GetAt24C = PSO3_Object_GetAt24C;

static const u32 K_Stub_Nop_DT = PSO3_Stub_Nop_DT;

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

/* ---- float helpers ---- */
static f64 sc_lfs(CPUState* c, u32 a) { return (f64)g_f32(c, a); }

static void sc_stfs(CPUState* c, u32 a, f64 v) { union { f32 f; u32 u; } x; x.f = (f32)v; g_w32(c, a, x.u); }

static void sc_copyf(CPUState* c, u32 dst, u32 src) { sc_stfs(c, dst, sc_lfs(c, src)); }

/* the camera state block (pointer at r13-0x5DB8; +0x178 eye, +0x184 target, +0x190 / +0x194 angles ...) */
static u32 sc_cam(CPUState* c) { return g_u32(c, G_GAME_CAMERA_OBJ); }

static f64 sc_pl(CPUState* c, s32 off) { return (f64)g_f32(c, GUEST_R2 + (u32)off); }

      /* a single result / argument */
static f64 sc_fadds(f64 a, f64 b) { return (f64)(f32)(a + b); }

static f64 sc_fsubs(f64 a, f64 b) { return (f64)(f32)(a - b); }

static f64 sc_fmuls(f64 a, f64 b) { return (f64)(f32)(a * b); }

static f64 sc_fdivs(f64 a, f64 b) { return (f64)(f32)(a / b); }

static f64 sc_fmadds(CPUState* c, f64 a, f64 m, f64 b) {      /* a * m + b, one rounding */
    f64 r = 0;
    if (!ppc_fma(c, a, m, b, true, false, false, &r)) r = (f64)(f32)(a * m + b);
    return r;
}

/* an unsigned int through 2^52 (words 0x43300000, v); the result is the int as a single */
static f64 sc_bias_u(CPUState* c, u32 at, u32 v) {
    g_w32(c, at, 0x43300000u); g_w32(c, at + 4, v);
    return (f64)(f32)(f64)v;
}

/* fctiwz f, v then stfd f, at(r1): the 64-bit result goes to `at`; returns its low word */
static u32 sc_ctiwz(CPUState* c, f64 v, u32 at) {
    u64 r = 0;
    if (!ppc_fctiw(c, v, true, &r)) port_branch("scrc: float conversion refused");
    g_w32(c, at, (u32)(r >> 32)); g_w32(c, at + 4, (u32)r);
    return (u32)r;
}

/* ---- float helpers: the recompiler's own semantics, on register values (doubles) ---- */
static f64 pl(CPUState* c, u32 off) { return (f64)g_f32(c, GUEST_R2 - off); }

static void stfs(CPUState* c, u32 a, f64 v) { union { f32 f; u32 u; } x; x.f = (f32)v; g_w32(c, a, x.u); }

static f64 fmuls(f64 a, f64 b) { return (f64)(f32)(a * b); }

/* an unsigned int through 0x4330000000000000 (words 0x43300000, v) */
static f64 bias_u(CPUState* c, u32 at, u32 v) {
    g_w32(c, at, 0x43300000u); g_w32(c, at + 4, v);
    return (f64)(f32)(f64)v;
}

/* fctiwz f, v then stfd f, at(r1): the 64-bit result goes to `at`; returns its low word */
static u32 ctiwz(CPUState* c, f64 v, u32 at) {
    u64 r = 0;
    if (!ppc_fctiw(c, v, true, &r)) port_branch("scrd: float conversion refused");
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

/* stmw rN..r31 at `at` - the saves, and the values the callees see set by the caller */
static void stmw(CPUState* ctx, u32 at, u32 lo, u32* s) { for (u32 r = lo; r <= 31; r++) { mem_write32(ctx, at + (r - lo) * 4, ctx->gpr[r]); s[r - lo] = ctx->gpr[r]; } }

static void lmw(CPUState* ctx, u32 lo, const u32* s) { for (u32 r = lo; r <= 31; r++) ctx->gpr[r] = s[r - lo]; }

/* the fsubs / fmuls / fadds of the recompiler: the double result rounded to single */
static f32 fs(f64 a, f64 b) { return (f32)(a - b); }

static f32 fm(f64 a, f64 b) { return (f32)(a * b); }

/* ---- the object-tree walkers, the colour modulate ---- */

/* a TObject: +4 u16 flags, +0xC the next sibling, +0x14 the first child, +0x18 the vtable
 * (+8 destroy(obj, 1), +0xC update, +0x10 render, +0x14 render pass 2) */
static u32 tobj_vcall(CPUState* ctx, u32 obj, u32 slot) {
    ctx->gpr[12] = rd(ctx, rd(ctx, obj + TOBJ_VTABLE) + slot);
    return guest_call(ctx, ctx->gpr[12], obj);
}

/* the render walk shared by both passes: each child without the `skip` flag renders itself
 * (vtable `slot`), then its own children (the walker itself, recursively) */
static void tobj_render_walk(CPUState* ctx, u32 skip, u32 slot, u32 self) {
    const u32 parent = ctx->gpr[3];
    const u32 s31 = frame31(ctx, 0);
    for (u32 c = rd(ctx, parent + TOBJ_CHILD); c; c = rd(ctx, c + TOBJ_NEXT)) {
        ctx->gpr[31] = c;
        if (mem_read16(ctx, c + TOBJ_FLAGS) & skip) continue;
        tobj_vcall(ctx, c, slot);
        guest_call(ctx, self, c);
    }
    leave31(ctx, s31);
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

/* 0x8000E8AC PSO3_TObject_UpdateChildren_Thunk2 (10 instructions): TObject_UpdateChildren(0x804AA2C8). */
void port_TObject_UpdateChildren_Thunk2(CPUState* ctx) {
    guest_call(ctx, PSO3_TObject_UpdateChildren_801347B0, G_TOBJECT_NAME_FOG);
}

/* 0x8001B9E0 PSO3_Object_SetFlag400AndNotify (16 instructions): obj |= 0x400 in flags word 0, then
 * call the notify callback at +0x41C (with the word at +0x420) when set. r3 = object. */
void port_Object_SetFlag400AndNotify(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    g_w32(ctx, obj, g_u32(ctx, obj) | 0x400u);
    const u32 fn = g_u32(ctx, obj + BM_USER_A);
    if (fn != 0) guest_call(ctx, fn, g_u32(ctx, obj + BM_USER_B));
}

/* 0x8001D494 PSO3_TObj_GetU16_1C_Thunk5 (16 instructions): set the owner pointer at +0x1C and copy
 * the owner's u16 field (TObjFieldBase_GetU16_1C) to +0x20. r3 = this, r4 = owner (may be 0). */
void port_TObj_GetU16_1C_Thunk5(CPUState* ctx) {
    const u32 self = ctx->gpr[3], owner = ctx->gpr[4];
    g_w32(ctx, self + FOLLOWCAM_TARGET, owner);
    if (owner != 0) {
        const u32 v = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, owner);
        g_w16(ctx, self + FOLLOWCAM_SLOT, v);
    }
}

/* 0x8001DD40 PSO3_Obj_CopyLocalPlayerPosition (99 instructions): copy a follow-camera record's six
 * floats (+0x3C..+0x50: eye and target) into the camera block (+0x1A0..), and when the mode flags
 * 4 or 8 are set also into the live eye/target (+0x178..) and this local player's cell
 * (+0xD4 / +0x104 + 12 * LocalPlayerIndexEx). Then copies +0x58/+0x5C (to +0x1B8/+0x1BC) and the
 * mode word +0x54 (to +0x19C, setting dirty flag 0x40 on change). r3 = record. */
void port_Obj_CopyLocalPlayerPosition(CPUState* ctx) {
    const u32 src = ctx->gpr[3];
    const u32 flags = g_u32(ctx, K_CamFlags);
    /* eye + target of the record -> the camera's incoming eye/target */
    for (u32 i = 0; i < 6; i++) sc_copyf(ctx, sc_cam(ctx) + CAMCTRL_EYE_GOAL + 4 * i, src + CAMOBJ_EYE + 4 * i);
    if ((flags & CAMF_COPY_LIVE_MASK) != 0) {
        /* modes 4 / 8: the live eye/target follow at once, and so does this local player's cell */
        for (u32 i = 0; i < 6; i++) sc_copyf(ctx, sc_cam(ctx) + CAMCTRL_EYE + 4 * i, sc_cam(ctx) + CAMCTRL_EYE_GOAL + 4 * i);
        const u32 cell = guest_call(ctx, PSO3_Battle_GetLocalPlayerIndexEx_800C66E0) * (u32)CAMB_CELL_STRIDE;           /* Battle_GetLocalPlayerIndexEx */
        guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sc_cam(ctx) + cell + CAMCTRL_CELL_EYE, src + CAMOBJ_EYE);
        guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sc_cam(ctx) + cell + CAMCTRL_CELL_TARGET, src + CAMOBJ_AT);
    }
    sc_copyf(ctx, sc_cam(ctx) + CAMCTRL_EYE_RATE, src + FOLLOWCAM_SPEED);
    sc_copyf(ctx, sc_cam(ctx) + CAMCTRL_TARGET_RATE, src + FOLLOWCAM_TARGET_SPEED);
    /* a changed mode word is stored and flagged dirty */
    const u32 cam = sc_cam(ctx);
    const u32 mode = g_u32(ctx, src + CAMOBJ_ANGLE);
    if ((s32)g_u32(ctx, cam + CAMCTRL_FOV) != (s32)mode) {
        g_w32(ctx, K_CamFlags, g_u32(ctx, K_CamFlags) | (u32)CAMF_MODE_CHANGED);
        g_w32(ctx, cam + CAMCTRL_FOV, mode);
    }
}

/* 0x8004BB08 PSO3_Object_CtorThunk18 (15 instructions): TObject_Ctor(this, parent) and set the
 * vtable (0x80438FB0). r3 = memory, r4 = parent (passed through). Returns this. */
void port_Object_CtorThunk18(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, ctx->gpr[4]);
    g_w32(ctx, self + TOBJ_VTABLE, G_VTABLE_TTASKBASE);
    ctx->gpr[3] = self;
}

/* 0x8004BC08 PSO3_Object_CtorThunk18_Thunk2 (24 instructions): r3 = memory, r5 = value. Constructs
 * the base (CtorThunk18(this, word at r13-0x5030)), sets vtable 0x80438F80, +0x24 = r5, +0x1C = a pool
 * float and clears bytes +0x20 / +0x21 / +0x22. Returns this. */
void port_Object_CtorThunk18_Thunk2(CPUState* ctx) {
    const u32 self = ctx->gpr[3], value = ctx->gpr[5];
    guest_call(ctx, PSO3_Object_CtorThunk18, self, g_u32(ctx, G_GAME_OBJ_ROOT_E));
    const f64 f = sc_lfs(ctx, G_STEPC_LIMIT);    /* f32 255.0 */
    g_w32(ctx, self + TOBJ_VTABLE, G_VTABLE_STEPB);
    g_w32(ctx, self + 0x24, value);
    sc_stfs(ctx, self + 0x1C, f);
    g_w8(ctx, self + 0x20, 0);
    g_w8(ctx, self + 0x21, 0);
    g_w8(ctx, self + 0x22, 0);
    ctx->gpr[3] = self;
}

/* PSO3_Object_CtorThunk17 (original: 0x8004D39C, 15 instructions).
 * TObject constructor with the rel-file vtable. Args: r3 = this, r4 = parent. Result r3 = this. */
void port_Object_CtorThunk17(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_scrb_TObject_Ctor, self, ctx->gpr[4]);
    g_w32(ctx, self + TOBJ_VTABLE, K_scrb_Vtbl_RelFile);
    ctx->gpr[3] = self;
}

/* PSO3_Object_CtorThunk26 (original: 0x8004D3D8, 16 instructions).
 * Same as above with parent = 0. Args: r3 = this. Result r3 = this. */
void port_Object_CtorThunk26(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_scrb_TObject_Ctor, self, 0);
    g_w32(ctx, self + TOBJ_VTABLE, K_scrb_Vtbl_RelFile);
    ctx->gpr[3] = self;
}

/* PSO3_Object_ResetGlobal (original: 0x8005943C, 10 instructions).
 * Clears the bytes-read counter and re-initialises the stream window (0x37000). */
void port_Object_ResetGlobal(CPUState* ctx) {
    g_w32(ctx, SCRB_STREAM_DONE, 0);
    guest_call(ctx, K_scrb_Global_Init37000);
}

/* PSO3_Object_CtorThunk15 (original: 0x8008EB50, 15 instructions).
 * TObject constructor (parent r4) + light-object vtable. Result r3 = this. */
void port_Object_CtorThunk15(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_scrb_TObject_Ctor, self, ctx->gpr[4]);
    g_w32(ctx, self + TOBJ_VTABLE, K_scrb_Vtbl_TLight15);
    ctx->gpr[3] = self;
}

/* PSO3_Object_CtorThunk16 (original: 0x8008E6F0, 15 instructions). Same, vtable 0x8044695C. */
void port_Object_CtorThunk16(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_scrb_TObject_Ctor, self, ctx->gpr[4]);
    g_w32(ctx, self + TOBJ_VTABLE, K_scrb_Vtbl_TLight16);
    ctx->gpr[3] = self;
}

/* PSO3_Object_ProcessD (original: 0x80099690, 12 instructions).
 * Element constructor of the arrays above: clears the 4 bytes via 0x800996C0. Result r3 = this. */
void port_Object_ProcessD(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_scrb_Struct_Clear4Bytes, self);
    ctx->gpr[3] = self;
}

/* PSO3_TObj_HasFlag334_100 (original: 0x800D254C, 9 instructions).
 * Is flag 0x100 set in the flags word at +0x334 of object r3? Result r3 = 0 / 1. */
void port_TObj_HasFlag334_100(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_scrb_TObj_TestFlags334, ctx->gpr[3], 0x100);
}

/* PSO3_TObject_Dtor (original: 0x80134944, 71 ins).
 * Args: r3 = object (0 is allowed), r4 = delete flag (s16; > 0 frees the memory). Sets the base
 * vtable, marks the object as being destroyed (flag 0x20), then destroys every child through its
 * virtual destructor (vtable slot +8, arg 1) until the child list is empty (each child unlinks
 * itself), unlinks the object from its parent's sibling list and frees it when asked.
 * Returns r3 = the object. May not terminate if a child does not unlink itself. */
void port_TObject_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const s32 flag = (s32)ctx->gpr[4];
    if (self != 0) {
        g_w32(ctx, self + TOBJ_VTABLE, K_scrc_Vtbl_TObject);
        const u32 flags = g_u16(ctx, self + TOBJ_FLAGS);
        if ((flags & TOBJF_DESTROYING) == 0) {
            g_w16(ctx, self + TOBJ_FLAGS, flags | TOBJF_DESTROYING);
            for (;;) {
                const u32 child = g_u32(ctx, self + TOBJ_CHILD);
                if (child == 0) break;
                const u32 vtable = g_u32(ctx, child + TOBJ_VTABLE);
                guest_call(ctx, g_u32(ctx, vtable + TVT_DESTROY), child, 1);   /* child->~TObject(1) */
            }
            const u32 parent = g_u32(ctx, self + TOBJ_PARENT);
            if (parent != 0) {
                const u32 prev = g_u32(ctx, self + TOBJ_PREV);
                if (prev == self) {
                    g_w32(ctx, parent + TOBJ_CHILD, 0);         /* the only child */
                } else if (g_u32(ctx, parent + TOBJ_CHILD) == self) {
                    const u32 next = g_u32(ctx, self + TOBJ_NEXT);     /* the first of several */
                    g_w32(ctx, parent + TOBJ_CHILD, next);
                    g_w32(ctx, prev + TOBJ_NEXT, 0);
                    if (next != 0) g_w32(ctx, next + TOBJ_PREV, g_u32(ctx, self + TOBJ_PREV));
                } else {
                    g_w32(ctx, prev + TOBJ_NEXT, g_u32(ctx, self + TOBJ_NEXT));   /* a middle / last one */
                    const u32 next = g_u32(ctx, self + TOBJ_NEXT);
                    if (next != 0) {
                        g_w32(ctx, next + TOBJ_PREV, g_u32(ctx, self + TOBJ_PREV));
                    } else {
                        const u32 first = g_u32(ctx, g_u32(ctx, self + TOBJ_PARENT) + TOBJ_CHILD);
                        g_w32(ctx, first + TOBJ_PREV, g_u32(ctx, self + TOBJ_PREV));
                    }
                }
            }
        }
        if ((s16)flag > 0)
            guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
}

/* PSO3_Object_GetFlag (original: 0x80155878, 8 ins).
 * Returns PSO3_Object_GetBit1cC(arg): bit 5 of the halfword at +0x1C of the shortcut manager
 * (r13-0x4FC8; 0 without one). */
void port_Object_GetFlag(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, PSO3_Object_GetBit1cC, ctx->gpr[3]);
}

/* PSO3_Obj_UpdateCosineMotion (original: 0x80156214, 72 ins, frame 0x40).
 * Arg r3 = object. Reads a tick counter (s16 at +0x1E) modulo 100, folds it into a triangle wave
 * (the value is mirrored with the r2-0x612C constant when above r2-0x6128), scales it, takes the cosine
 * (PSO3_Nj_Cos of the truncated angle), maps it to a 0..limit blend factor t and writes the colour
 * word +0x24 = 0xFF000000 | R << 16 | G << 8 | B with each channel lerped as
 * (c0 * (1 - t) + c1 * t) truncated; the three channel pairs sit at r2-0x610C.. */
void port_Obj_UpdateCosineMotion(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x40);
    /* step 1: tick modulo the period, folded into a triangle wave 0..1 */
    const f64 half = sc_pl(ctx, PULSE_C_HALF);
    const u32 tick = (u32)g_s16(ctx, obj + PULSE_TICK);
    const u32 rem = tick - (tick / PULSE_PERIOD) * PULSE_PERIOD;                /* divwu / mullw / subf */
    f64 phase = sc_bias_u(ctx, sp + PULSE_STK_BIAS, rem);                    /* the remainder as a single, via the 2^52 bias */
    if (phase > half)
        phase = sc_fsubs(sc_pl(ctx, PULSE_C_PERIOD), phase);
    phase = sc_fdivs(phase, sc_pl(ctx, PULSE_C_PERIOD));
    /* step 2: phase -> 16-bit angle -> cosine -> blend factor t (clamped to 1.0) */
    const f64 scaled = sc_fmuls(sc_pl(ctx, PULSE_C_ANGLE), phase);
    const u32 angle = sc_ctiwz(ctx, scaled, sp + PULSE_STK_ANGLE);
    guest_call(ctx, PSO3_Nj_Cos_8038479C, angle);                        /* PSO3_Nj_Cos -> f1 */
    const f64 one = sc_pl(ctx, PULSE_C_ONE);
    f64 t = sc_fmuls(sc_pl(ctx, PULSE_C_SCALE), sc_fadds(one, ctx->fpr[1]));
    if (t > one) t = one;
    /* step 3: lerp each channel c0 * (1 - t) + c1 * t */
    const f64 inv = sc_fsubs(sc_pl(ctx, PULSE_C_ONE), t);
    f64 a = sc_fmuls(sc_pl(ctx, PULSE_C_R0), inv);
    f64 b = sc_fmuls(sc_pl(ctx, PULSE_C_G0), inv);
    f64 c = sc_fmuls(sc_pl(ctx, PULSE_C_B0), inv);
    a = sc_fmadds(ctx, sc_pl(ctx, PULSE_C_R1), t, a);
    b = sc_fmadds(ctx, sc_pl(ctx, PULSE_C_G1), t, b);
    c = sc_fmadds(ctx, sc_pl(ctx, PULSE_C_B1), t, c);
    /* step 4: truncate to bytes and pack 0xFF RR GG BB */
    const u32 va = sc_ctiwz(ctx, a, sp + PULSE_STK_A);
    const u32 vc = sc_ctiwz(ctx, c, sp + PULSE_STK_C);
    const u32 vb = sc_ctiwz(ctx, b, sp + PULSE_STK_B);
    const u32 color = (((va << 16) & 0x00FF0000u) | 0xFF000000u)
                    | ((vb << 8) & 0x0000FF00u)
                    | (vc & 0xFFu);
    g_w32(ctx, obj + PULSE_COLOR, color);
    port_frame_leave(ctx, 0x40);
}

/* PSO3_TObject_IsAliveChain_Thunk4 (original: 0x8015657C, 35 ins, frame 0x30).
 * Arg r3 = window controller. For its four object slots (+0x88 + 4 * i): when the object is no longer
 * alive (PSO3_TObject_IsAliveChain false), forgets it - clearing the shown-id halfword at +0x28 to
 * 0xFFFF when it equals the object's halfword (PSO3_Object_GetHalf7c) - and zeroes the slot. */
void port_TObject_IsAliveChain_Thunk4(CPUState* ctx) {
    const u32 ctrl = ctx->gpr[3];
    for (u32 i = 0; i < WINCTL_SLOT_COUNT; i++) {
        const u32 slot = ctrl + WINCTL_SLOTS + 4 * i;
        const u32 obj = g_u32(ctx, slot);
        if (obj == 0) continue;
        if (guest_call(ctx, PSO3_TObject_IsAliveChain_8013453C, obj) != 0) continue;
        const u32 id = guest_call(ctx, PSO3_Object_GetHalf7c, obj) & 0xFFFFu;
        if (g_u16(ctx, ctrl + WINCTL_SHOWN_ID) == id)
            g_w16(ctx, ctrl + WINCTL_SHOWN_ID, 0xFFFF);
        g_w32(ctx, slot, 0);
    }
}

/* PSO3_Object_ReleaseAt0 (original: 0x80157020, 21 ins).
 * Arg r3 = pointer to an object pointer. When the pointed-to object exists, destroys it through its
 * virtual destructor (vtable +8, arg 1) and clears the pointer. */
void port_Object_ReleaseAt0(CPUState* ctx) {
    const u32 holder = ctx->gpr[3];
    const u32 obj = g_u32(ctx, holder);
    if (obj != 0) {
        const u32 vtable = g_u32(ctx, obj + TOBJ_VTABLE);
        guest_call(ctx, g_u32(ctx, vtable + TVT_DESTROY), obj, 1);
        g_w32(ctx, holder, 0);
    }
}

/* PSO3_Obj_UpdateSineMotion(buf, rowSel, colSel, amplitude, phase) (original: 0x801970DC, 141 ins):
 * `buf` is a 64x64 byte map (0xFF = empty cell).  delta = trunc((amplitude & 0xFF) *
 * sin(trunc(phase * scale))).  With neither selector the whole map is shifted by delta (clamped,
 * signed 16-bit arithmetic).  Otherwise, for each selector (the first selector first, each handled
 * once; its low 6 bits are the line start) every cell of the map is moved to the table index returned
 * by Table_GetU16 with the same delta applied (unsigned clamp to 0xFE), via a 64-entry halfword
 * scratch table in the frame (0x160-byte frame, table at sp+8). */
void port_Obj_UpdateSineMotion(CPUState* ctx) {
    enum { FRAME = 0x160, TBL = 8, BIAS0 = 0x108, FCT0 = 0x110, BIAS1 = 0x118, FCT1 = 0x120 };
    const u32 buf = ctx->gpr[3], selA = ctx->gpr[4], selB = ctx->gpr[5], amp = ctx->gpr[6], phase = ctx->gpr[7];
    const u32 sp = port_frame_enter(ctx, FRAME);
    /* step 1: delta = trunc((amplitude & 0xFF) * sin(trunc(phase * 182.04 = 65536 / 360))) */
    const f64 scale = pl(ctx, SMAP_C_ANGLE_SCALE);
    g_w32(ctx, sp + BIAS0 + 4, phase);                              /* the unsigned int through 2^52 */
    f64 f0 = bias_u(ctx, sp + BIAS0, phase);
    f0 = fmuls(scale, f0);
    const u32 angle = ctiwz(ctx, f0, sp + FCT0);
    ctx->gpr[3] = angle;
    guest_call(ctx, K_Nj_Sin, angle);
    const f64 sn = ctx->fpr[1];
    f0 = bias_u(ctx, sp + BIAS1, amp & 0xFF);
    f0 = fmuls(f0, sn);
    const u32 delta = ctiwz(ctx, f0, sp + FCT1);

    /* step 2: which selectors are active (bit 0 = first, bit 1 = second) */
    u32 mask = 0, passes = 0;
    if (selA != 0) { mask |= 1; passes = 1; }
    if (selB != 0) { mask |= 2; passes += 1; }

    if (mask == 0) {
        /* whole map: unless the cell is 0xFF, add delta, clamped through the signed 16-bit value */
        u32 p = buf;
        for (u32 row = 0; row < SMAP_SIZE; row++) {
            for (u32 col = 0; col < SMAP_SIZE; col++) {
                u32 v = g_u8(ctx, p);
                if ((s32)(s16)v != SMAP_EMPTY) {
                    v += delta;
                    if ((s32)(s16)v >= SMAP_EMPTY) v = SMAP_MAX;
                    if ((s32)(s16)v <= 0) v = 0;
                }
                g_w8(ctx, p, v);
                p++;
            }
        }
    } else {
        /* per selector: rebuild every line through the Table_GetU16 index map */
        const u32 startA = selA & 0x3F, startB = selB & 0x3F;
        const s32 d16 = (s16)delta;
        for (s32 pass = 0; pass < (s32)passes; pass++) {
            const u32 useA = mask & 1;
            const u32 start = useA ? startA : startB;
            for (u32 i = 0; i < SMAP_SIZE; i++) {
                u32 k = start;                                  /* running position (wraps at 0x40) */
                for (u32 j = 0; j < SMAP_SIZE; j++) {
                    u32 idx;
                    if (useA) idx = guest_call(ctx, K_Table_GetU16, k & 0xFF, i & 0xFF, 0x40);
                    else      idx = guest_call(ctx, K_Table_GetU16, i & 0xFF, k & 0xFF, 0x40);
                    u32 v = g_u8(ctx, buf + idx);
                    if (v != SMAP_EMPTY) {
                        v += (u32)d16;
                        if (v >= SMAP_EMPTY) v = SMAP_MAX;
                    }
                    g_w16(ctx, sp + TBL + j * 4 + 2, v);       /* the value, to slot j */
                    g_w16(ctx, sp + TBL + k * 4, idx);         /* the target index, to slot k */
                    k++;
                    if (k >= 0x40) k -= 0x40;
                }
                for (u32 n = 0; n < 0x40; n++) {
                    const u32 e = sp + TBL + n * 4;
                    g_w8(ctx, buf + g_u16(ctx, e), g_u16(ctx, e + 2));
                }
            }
            mask = useA ? (mask & ~1u) : (mask & ~2u);
        }
    }
    port_frame_leave(ctx, FRAME);
}

/* PSO3_Object_CreateWithVec2(this) (original: 0x801A5DC8, 23 ins): TObject_Ctor, vtable 0x804680FC,
 * +0 = r13-0x735C, +0x1C = 0, vec2 at +0x20 copied from 0x80467C50. Returns `this`. */
void port_Object_CreateWithVec2(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_TObject_Ctor, self);
    g_w32(ctx, self + TOBJ_VTABLE, G_VTABLE_TCALENDARTEXTDISPLAY);
    g_w32(ctx, self + 0x00, g_u32(ctx, G_CLASSNAME_T_ATS_DRAWCALENDAR));
    g_w32(ctx, self + CAL_ENABLED, 0);
    guest_call(ctx, K_Vec2_Copy, self + CAL_ORIGIN_X, G_OBJECT_DEFAULT_ORIGIN_VEC2);
    ctx->gpr[3] = self;
}

/* PSO3_Object_CtorThunk20(this, a) (original: 0x801BA220, 29 ins): TObject_Ctor, vtable 0x80469BC0,
 * +0x1C = a, +0x20/+0x24 = 0, +0x28 = float pool -0x4EE8, +0x2C/+0x30/+0x34 = float pool -0x4EE4,
 * +0x38/+0x3C/+0x40 = 0.  Returns `this`. */
void port_Object_CtorThunk20(CPUState* ctx) {
    const u32 self = ctx->gpr[3], a = ctx->gpr[4];
    guest_call(ctx, K_TObject_Ctor, self);
    g_w32(ctx, self + TOBJ_VTABLE, G_CHOICEMENU_VTABLE);
    const f64 f1 = pl(ctx, 0x4ee8), f0 = pl(ctx, 0x4ee4);    /* f1 = f32 0.0, f0 = f32 1.0 */
    g_w32(ctx, self + 0x1c, a);
    g_w32(ctx, self + 0x20, 0);
    g_w32(ctx, self + CHOICEMENU_STATE, 0);
    stfs(ctx, self + 0x28, f1);
    stfs(ctx, self + 0x2c, f0);
    stfs(ctx, self + 0x30, f0);
    stfs(ctx, self + 0x34, f0);
    g_w32(ctx, self + CHOICEMENU_COUNTER, 0);
    g_w32(ctx, self + 0x3c, 0);
    g_w32(ctx, self + CHOICEMENU_CHILD, 0);
    ctx->gpr[3] = self;
}

/* PSO3_Object_CtorThunk14(this, a) (original: 0x801BACD0, 17 ins): TObject_Ctor, vtable 0x80469BF0,
 * +0x1C = a.  Returns `this`. */
void port_Object_CtorThunk14(CPUState* ctx) {
    const u32 self = ctx->gpr[3], a = ctx->gpr[4];
    guest_call(ctx, K_TObject_Ctor, self);
    g_w32(ctx, self + TOBJ_VTABLE, G_TTITLEROOT_VTABLE);
    g_w32(ctx, self + 0x1c, a);
    ctx->gpr[3] = self;
}

/* PSO3_Obj8047f230_CreateWithAe(this, owner) (original: 0x801BBD5C, 88 ins): TObject_Ctor, vtable
 * 0x80469CF8, clears +0x1C, +0x20..+0x3C (8 words) and +0x40..+0x50, fetches the owner's AE package
 * (Object_GetSub4c -> +0x1C) and creates its layers: +0x20 (id 0x1A2, or 0x19B when the language is 0;
 * flags 0x10), +0x24 (0x1CE), +0x28 (0x1B7), +0x2C (0x1BB), +0x30 (0x1DA) - each with flags 0x40 and
 * Set20 on the layer's +0x1C - and +0x34 (0x1D1, flags 1); then a 0x4C-byte sub-object (+0x54) that
 * is put into state 1.  Returns `this`. */
void port_Obj8047f230_CreateWithAe(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_TObject_Ctor, self);
    g_w32(ctx, self + TOBJ_VTABLE, G_TCARDAEFRAMEANIM_VTABLE);
    g_w32(ctx, self + AEANIM_PACKAGE, 0);
    for (u32 i = 0; i < 8; i++) g_w32(ctx, self + AEANIM_CLIP_A + i * 4, 0);
    g_w32(ctx, self + AEANIM_STATE, 0);
    g_w32(ctx, self + AEANIM_FRAME, 0);
    g_w32(ctx, self + AEANIM_COUNTDOWN, 0);
    g_w32(ctx, self + AEANIM_SKIP, 0);
    g_w32(ctx, self + AEANIM_TAIL_DONE, 0);
    g_w32(ctx, self + AEANIM_PACKAGE, guest_call(ctx, K_Object_GetSub4c, 0x20));
    u32 id = 0x1a2;
    if (g_s32(ctx, G_GAME_FONT_SINGLE_BYTE_OK) == 0) id = 0x19b;
    g_w32(ctx, self + AEANIM_CLIP_A, guest_call(ctx, K_TAeLayer_Create, g_u32(ctx, self + AEANIM_PACKAGE), id, 0x10));
    static const u32 ids[4] = { 0x1ce, 0x1b7, 0x1bb, 0x1da };
    for (u32 k = 0; k < 4; k++) {
        const u32 slot = self + AEANIM_CLIP_B + k * 4;
        g_w32(ctx, slot, guest_call(ctx, K_TAeLayer_Create, g_u32(ctx, self + AEANIM_PACKAGE), ids[k], 0x40));
        guest_call(ctx, K_CardObjFlags_Set20, g_u32(ctx, slot) + AE_PLAYER);
    }
    g_w32(ctx, self + AEANIM_CLIP_F, guest_call(ctx, K_TAeLayer_Create, g_u32(ctx, self + AEANIM_PACKAGE), 0x1d1, 1));
    u32 p = guest_call(ctx, K_Heap_Alloc, 0x4c);
    if (p != 0) p = guest_call(ctx, K_TObj8047f230_Ctor, p, self);
    g_w32(ctx, self + AEANIM_FADE, p);
    guest_call(ctx, K_Object_InitState1, g_u32(ctx, self + AEANIM_FADE));
    ctx->gpr[3] = self;
}

/* PSO3_Object_ReleaseIfFlag() (original: 0x801BC160, 24 ins): when bit 2 of r13-0x4B30 is set: the
 * package at r13-0x4B24 (if any) is destroyed through its virtual deleting destructor
 * (vtable slot +8, flag 1), the pointer cleared, and bit 2 cleared. */
void port_Object_ReleaseIfFlag(CPUState* ctx) {
    if ((g_u32(ctx, G_SCREEN_FLASH_FLAGS) & 2) == 0) return;
    const u32 pkg = g_u32(ctx, G_CARDLOAD_OBJ_A);
    if (pkg != 0) {
        const u32 fn = g_u32(ctx, g_u32(ctx, pkg + TOBJ_VTABLE) + TVT_DESTROY);
        ctx->gpr[12] = fn;
        guest_call(ctx, fn, pkg, 1);
        g_w32(ctx, G_CARDLOAD_OBJ_A, 0);
    }
    g_w32(ctx, G_SCREEN_FLASH_FLAGS, g_u32(ctx, G_SCREEN_FLASH_FLAGS) & ~2u);
}

/* PSO3_Object_InitState1(this) (original: 0x802952F8, 15 ins): Struct24_ClearFloats(this+0x24), then
 * +0x1C = 1 and +0x20 = 1. */
void port_Object_InitState1(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_Struct24_ClearFloats, self + UIFADE_STRUCT24);
    g_w32(ctx, self + 0x1c, 1);
    g_w32(ctx, self + 0x20, 1);
}

/* PSO3_TObj8047f230_Ctor(this) (original: 0x80295334, 19 ins): TObject_Ctor, vtable 0x8047F230,
 * Struct24_Reset(this+0x24), InitState1(this).  Returns `this`. */
void port_TObj8047f230_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_TObject_Ctor, self);
    g_w32(ctx, self + TOBJ_VTABLE, G_TWAITTHENFLAG_VTABLE);
    guest_call(ctx, K_Struct24_Reset, self + UIFADE_STRUCT24);
    guest_call(ctx, K_Object_InitState1_, self);
    ctx->gpr[3] = self;
}

/* PSO3_Object_MarkForDelete_Thunk10() (original: 0x802E70E4, 13 ins): marks the card text manager
 * (r13-0x3C30) for deletion and clears the pointer. */
void port_Object_MarkForDelete_Thunk10(CPUState* ctx) {
    const u32 p = g_u32(ctx, G_CARD_TEXT_MAN);
    if (p != 0) {
        guest_call(ctx, K_UIObject_MarkForDelete, p);
        g_w32(ctx, G_CARD_TEXT_MAN, 0);
    }
}

/* PSO3_Object_InitAndClear(this) (original: 0x80316A94, 21 ins): Struct_InitFlag8(this), then clears
 * the words +0x10 .. +0x2C.  Returns `this`. */
void port_Object_InitAndClear(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_Struct_InitFlag8, self);
    for (u32 o = 0x10; o <= 0x2c; o += 4) g_w32(ctx, self + o, 0);
    ctx->gpr[3] = self;
}

/* PSO3_Object_DispatchFlag(this, flag) (original: 0x800D2C08, 14 ins): flag == 1 -> Object_GetAt24C
 * (this + PLAYER_PALETTE), anything else -> the nop stub with the same argument. */
void port_Object_DispatchFlag(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (ctx->gpr[4] == 1) ctx->gpr[3] = guest_call(ctx, K_Object_GetAt24C, self + PLAYER_PALETTE);
    else ctx->gpr[3] = guest_call(ctx, K_Stub_Nop_DT, self + PLAYER_PALETTE);
}

/* PSO3_TObj_GetModelNodePos(obj, node, out) (original: 0x8007B54C) -> 0 without a model (+0xF0),
 * else 1. Node -1 / -2 ask the model's own virtual (vtable +0x104) for point 0x30 / 0x23; with a
 * model matrix set (+0xF4) the node's matrix record (Object_GetRecord30) times the local player's
 * view (TObjPlayer_GetLocalPlayerSaveSlot - FLAGGED: named as a save slot, used as a matrix) applied
 * to the origin (Nj_CalcPointCur), else the virtual for point 0x30 (out passed through in r5) */
void port_TObj_GetModelNodePos(CPUState* ctx) {
    const u32 obj = ctx->gpr[3], node = ctx->gpr[4], out = ctx->gpr[5];
    const u32 f = port_frame_enter(ctx, 0x30);
    u32 s[3];
    stmw(ctx, f + 0x24, 29, s);
    ctx->gpr[29] = obj; ctx->gpr[30] = node; ctx->gpr[31] = out;
    const u32 m = mem_read32(ctx, obj + EQUIP_OWNER);
    u32 result = 1;
    if (!m) result = 0;
    else if ((s32)node == -1 || (s32)node == -2 || !mem_read32(ctx, obj + EQUIP_MODEL)) {
        const u32 pt = (s32)node == -2 ? 0x23 : 0x30;     /* the model's point id */
        ctx->gpr[12] = mem_read32(ctx, mem_read32(ctx, m + TOBJ_VTABLE) + PLAYER_VF_ATTACH_POS);
        guest_call(ctx, ctx->gpr[12], m, pt, out);
    } else {
        const u32 zero = mem_read32(ctx, GUEST_R2 - 0x72A0);     /* f32 0.0: the local origin */
        mem_write32(ctx, f + 0x10, zero); mem_write32(ctx, f + 0xC, zero); mem_write32(ctx, f + 8, zero);
        guest_call(ctx, PSO3_Nj_PushMatrix);
        const u32 rec = guest_call(ctx, PSO3_Object_GetRecord30, mem_read32(ctx, obj + EQUIP_OWNER), node);
        guest_call(ctx, PSO3_Nj_SetMatrix, 0, rec);
        const u32 view = guest_call(ctx, PSO3_TObjPlayer_GetLocalPlayerSaveSlot);
        guest_call(ctx, PSO3_Nj_MultiMatrixPre, 0, view);
        guest_call(ctx, PSO3_Nj_CalcPointCur, f + 8, out);
        guest_call(ctx, PSO3_Nj_PopMatrix);
    }
    ctx->gpr[3] = result;
    lmw(ctx, 29, s);
    port_frame_leave(ctx, 0x30);
}

/* PSO3_TObject_RenderChildren(obj) (original: 0x80134750): render every child whose flag 0x10
 * is clear (vtable +0x10), then its subtree */
void port_TObject_RenderChildren(CPUState* ctx) { tobj_render_walk(ctx, TOBJF_NO_RENDER, TVT_RENDER, PSO3_TObject_RenderChildren); }

/* PSO3_TObject_RenderChildrenPass2(obj) (original: 0x801346F0): the same with flag 0x100 and
 * vtable +0x14 */
void port_TObject_RenderChildrenPass2(CPUState* ctx) { tobj_render_walk(ctx, TOBJF_NO_RENDER2, TVT_RENDER2, PSO3_TObject_RenderChildrenPass2); }

/* PSO3_TObject_DeleteChildren(obj) (original: 0x801348F0): destroy (vtable +8, argument 1) the
 * first child until there is none - each destroy unlinks it */
void port_TObject_DeleteChildren(CPUState* ctx) {
    const u32 parent = ctx->gpr[3];
    const u32 s31 = frame31(ctx, parent);
    for (u32 c; (c = rd(ctx, parent + TOBJ_CHILD)) != 0; ) {
        ctx->gpr[12] = rd(ctx, rd(ctx, c + TOBJ_VTABLE) + TVT_DESTROY);
        guest_call(ctx, ctx->gpr[12], c, 1);
    }
    leave31(ctx, s31);
}

/* PSO3_TObject_UpdateChildren(obj) (original: 0x801347B0): one update pass over the children
 * (the next sibling is read before each child runs; the walk stops when the parent has no
 * children left). Flags (u16 +4): none of 0xF = update (vtable +0xC) and the subtree; flag 1 =
 * cleared, and unless flag 0x20 holds the child is destroyed (vtable +8, argument 1); else flag 2
 * = its children deleted, one update (vtable +0xC), flag 2 cleared. Flags 4 / 8 alone: nothing. */
void port_TObject_UpdateChildren(CPUState* ctx) {
    const u32 parent = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x20);
    u32 s[3];
    stmw(ctx, f + 0x14, 29, s);
    ctx->gpr[29] = parent;
    u32 next = rd(ctx, parent + TOBJ_CHILD);
    ctx->gpr[31] = next;
    while (rd(ctx, parent + TOBJ_CHILD) != 0 && next != 0) {
        const u32 c = next;
        ctx->gpr[30] = c;
        next = rd(ctx, c + TOBJ_NEXT);       /* read before the child runs: it may destroy itself */
        ctx->gpr[31] = next;
        u32 fl = mem_read16(ctx, c + TOBJ_FLAGS);
        /* a normal running child: update it and its subtree */
        if ((fl & TOBJF_STATE_MASK) == 0) {
            tobj_vcall(ctx, c, TVT_UPDATE);
            guest_call(ctx, PSO3_TObject_UpdateChildren, c);
            continue;
        }
        /* delete-pending: clear the flag, destroy the child unless it is already being destroyed */
        if (fl & TOBJF_DELETE_PENDING) {
            mem_write16(ctx, c + TOBJ_FLAGS, (u16)(fl & 0xFFFE));
            if (!(mem_read16(ctx, c + TOBJ_FLAGS) & TOBJF_DESTROYING)) {
                ctx->gpr[12] = rd(ctx, rd(ctx, c + TOBJ_VTABLE) + TVT_DESTROY);
                guest_call(ctx, ctx->gpr[12], c, 1);
                continue;
            }
        }
        /* reset-children: delete the children, one update, clear the flag */
        if (mem_read16(ctx, c + TOBJ_FLAGS) & TOBJF_RESET_CHILDREN) {
            guest_call(ctx, PSO3_TObject_DeleteChildren, c);
            tobj_vcall(ctx, c, TVT_UPDATE);
            mem_write16(ctx, c + TOBJ_FLAGS, (u16)(mem_read16(ctx, c + TOBJ_FLAGS) & 0xFFFD));
        }
    }
    lmw(ctx, 29, s);
    port_frame_leave(ctx, 0x20);
}

/* PSO3_Object_GetFloat20(obj) (original: 0x8024F2D8): f1 = +0x20 */
void port_Object_GetFloat20(CPUState* ctx) { R_LFS(1, ctx->gpr[3] + 0x20); }

/* PSO3_Object_ProcessM(frm) (original: 0x80214604): the shared Ae layout (Global_Get44a0) */
void port_Object_ProcessM(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Global_Get44a0);
    port_frame_leave(ctx, 0x10);
}

/* ---- weapon trail draws, the env-map model renderer, player / figure body draws ---- */

/* PSO3_Obj_Get1C(obj) (original: 0x8001E930): +0x1C */
void port_Obj_Get1C(CPUState* ctx) { ctx->gpr[3] = rd(ctx, ctx->gpr[3] + 0x1C); }

/* ---- the node sine sway, the player texture loader ---- */

/* PSO3_Obj_UpdateSineMotionAlt3(ctl, node, angle, scale) (original: 0x8005A1A8): over `node` and its
 * siblings (+0x30), recursing into children (+0x2C): node number +0x88 counted; the node whose number is
 * the next key's (+0x8C -> s32 +0); keys end at a negative number) gets +0x14..+0x1C = the key's base
 * ints (+0x90) + its f32 amplitudes (+4..+0xC) x scale x sin(angle) truncated, and both key cursors
 * step; a child's angle adds the sway's +0x20 -> +8 and its scale is scaled by +0x20 -> +0xC */
void port_Obj_UpdateSineMotionAlt3(CPUState* ctx) {
    const u32 ctl = ctx->gpr[3];
    u32 node = ctx->gpr[4];
    const u32 angle = ctx->gpr[5], scale = ctx->gpr[6];
    const u32 f = port_frame_enter(ctx, 0x40);
    u32 s[4];
    stmw(ctx, f + 0x30, 28, s);
    ctx->gpr[28] = ctl; ctx->gpr[30] = angle; ctx->gpr[31] = scale;
    while (node) {
        ctx->gpr[29] = node;
        const s32 k = (s32)rd(ctx, rd(ctx, ctl + SINE_SEQ_CURSOR));
        if (k < 0) break;
        if (k == (s32)rd(ctx, ctl + SINE_STEP)) {
            guest_call(ctx, PSO3_Nj_Sin, angle);
            mem_write32(ctx, f + 0xC, scale ^ 0x80000000u); mem_write32(ctx, f + 8, 0x43300000u);
            ctx->fpr[2] = lfd_at(ctx, GAME_MAGIC_S32_J);
            ctx->fpr[0] = lfd_at(ctx, f + 8);
            R_FSUBS(2, 0, 2);
            R_FMULS(1, 2, 1);
            for (u32 i = 0; i < 3; i++) {
                R_LFS(0, rd(ctx, ctl + SINE_SEQ_CURSOR) + 4 + 4 * i);
                R_FMULS(0, 0, 1);
                const u32 v = fctiwz_to(ctx, 0, f + 0x10 + 8 * i);
                mem_write32(ctx, node + NJNODE_ANGLES + 4 * i, rd(ctx, rd(ctx, ctl + SINE_SEQ_END) + 4 * i) + v);
            }
            mem_write32(ctx, ctl + SINE_SEQ_END, rd(ctx, ctl + SINE_SEQ_END) + 0xC);
            mem_write32(ctx, ctl + SINE_SEQ_CURSOR, rd(ctx, ctl + SINE_SEQ_CURSOR) + 0x10);
            if ((s32)rd(ctx, rd(ctx, ctl + SINE_SEQ_CURSOR)) < 0) break;
        }
        mem_write32(ctx, ctl + SINE_STEP, rd(ctx, ctl + SINE_STEP) + 1);
        const u32 child = rd(ctx, node + NJNODE_CHILD);
        if (child) {
            const u32 sw = rd(ctx, ctl + SINE_SEQUENCE);
            mem_write32(ctx, f + 0x24, scale ^ 0x80000000u); mem_write32(ctx, f + 0x20, 0x43300000u);
            ctx->fpr[1] = lfd_at(ctx, GAME_MAGIC_S32_J);
            ctx->fpr[0] = lfd_at(ctx, f + 0x20);
            R_LFS(2, sw + SEQ_SCALE_FACTOR);
            R_FSUBS(0, 0, 1);
            R_FMULS(0, 2, 0);
            const u32 sc = fctiwz_to(ctx, 0, f + 0x18);
            guest_call(ctx, PSO3_Obj_UpdateSineMotionAlt3, ctl, child, angle + rd(ctx, sw + SEQ_ANGLE_ADD), sc);
        }
        node = rd(ctx, node + NJNODE_SIBLING);
    }
    lmw(ctx, 28, s);
    port_frame_leave(ctx, 0x40);
}

/* ---- flagged child render, the item render dispatch ---- */

/* PSO3_TObject_RenderFlaggedChildren(obj) (original: 0x80134688): over the child list (+0x14, next
 * +0xC), depth first: a child with flag 0x200 (+4) drawn (virtual +0x10) and its flag bits cleared
 * (Object_Clear4Bits), then its own children */
void port_TObject_RenderFlaggedChildren(CPUState* ctx) {
    const u32 o = ctx->gpr[3];
    const u32 s31 = frame31(ctx, rd(ctx, o + TOBJ_CHILD));
    for (u32 c = rd(ctx, o + TOBJ_CHILD); c; c = rd(ctx, c + TOBJ_NEXT)) {
        ctx->gpr[31] = c;
        if (mem_read16(ctx, c + TOBJ_FLAGS) & TOBJF_RENDER_PENDING) {
            ctx->gpr[12] = rd(ctx, rd(ctx, c + TOBJ_VTABLE) + TVT_RENDER);
            guest_call(ctx, ctx->gpr[12], c);
            guest_call(ctx, PSO3_Object_Clear4Bits, c);
        }
        guest_call(ctx, PSO3_TObject_RenderFlaggedChildren, c);
    }
    leave31(ctx, s31);
}
