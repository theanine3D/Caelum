/* camera.c - render: 50 port(s), split out of hand_scra.c, hand_scrc.c, hand_scrd.c, render_draw.c; the original headers are in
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

static const u32 K_Heap_Alloc       = PSO3_Heap_Alloc_80134514;

  /* (size) -> block or 0 */
static const u32 K_TObjPlayer_GetBySlot = PSO3_TObjPlayer_GetBySlot_800D7910;

static const u32 K_Nj_PushMatrixFrom = PSO3_Nj_PushMatrixFrom_80387E78;

static const u32 K_Nj_PopMatrix     = PSO3_Nj_PopMatrix_80388200;

static const u32 K_Nj_RotateY       = PSO3_Nj_RotateY_80387898;

static const u32 K_Nj_CalcPoint     = PSO3_Nj_CalcPoint_80386F90;

/* ---- fixed objects ---- */
static const u32 K_NjStackBase      = G_NJ_ENVMAP_MATRIX;

static const u32 K_CamFlags = G_CAM_FLAGS;

/* the camera-object table: 0x80434AD8[mode] (and [mode + local player index] in split screen) */
static const u32 K_CamObjTable = G_CAM_OBJ_TABLE;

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

/* =====================================================================================
 *  Camera names (Phase 3: names only - the compiled code is unchanged)
 * ===================================================================================== */

enum { VEC_X = 0, VEC_Y = 4, VEC_Z = 8 };

/* the camera base object (TCameraShake_Ctor builds it; the follow camera, debug camera and the
 * other camera modes derive from it). TObject header (+0x18 vtable) as in TOBJ_*. */
enum {
    CAMOBJ_FLAGS = 0x38,   /* u32 behaviour bits (CAMOBJ_F_*) read by TCameraCtrl_UpdateActiveCamera */
    CAMOBJ_EYE   = 0x3C,   /* vec3 camera position */
    CAMOBJ_AT    = 0x48,   /* vec3 look-at point */
    CAMOBJ_ANGLE = 0x54    /* u32 angle set by the constructors (FOLLOWCAM_ANGLE in the follow camera) */
};
#define CAMOBJ_F_PROBE        1u   /* probe collision before and after the eye is committed */
#define CAMOBJ_F_MOVE_LOCAL   4u   /* move eye and target toward the goals and the local player's cell */
#define CAMOBJ_F_APPROACH     8u   /* approach the local player */

/* vtable slots of the camera objects (offset = 4 * slot); slot 14 is called with a yaw */
enum { VSLOT_3 = 0xC, VSLOT_6 = 0x18, VSLOT_7 = 0x1C, VSLOT_10 = 0x28, VSLOT_11 = 0x2C, VSLOT_12 = 0x30,
       VSLOT_13 = 0x34, VSLOT_14 = 0x38 };

/* TDebugCamera extras */
enum { DBGCAM_YAW = 0x30, DBGCAM_DISTANCE = 0x70 };

/* the camera controller block (TCameraCtrl; pointer at r13-0x5DB8 = GAME_CAMERA_OBJ) */
enum {
    CAMCTRL_ACTIVE      = 0x1C,    /* u8: set by TCameraCtrl_Update */
    CAMCTRL_CELL_EYE    = 0xD4,    /* vec3[4], stride 0xC: the eye per local-player cell (split screen) */
    CAMCTRL_CELL_TARGET = 0x104,   /* vec3[4], stride 0xC: the target per cell */
    CAMCTRL_EYE         = 0x178,   /* vec3 live eye */
    CAMCTRL_TARGET      = 0x184,   /* vec3 live target (look-at) */
    CAMCTRL_PITCH       = 0x190,   /* angle, derived from eye -> target */
    CAMCTRL_YAW         = 0x194,   /* angle, derived from eye -> target */
    CAMCTRL_ROLL        = 0x198,   /* angle */
    CAMCTRL_FOV         = 0x19C,   /* the projection angle (0x3555 by default) */
    CAMCTRL_EYE_GOAL    = 0x1A0,   /* vec3 desired eye */
    CAMCTRL_TARGET_GOAL = 0x1AC,   /* vec3 desired target */
    CAMCTRL_EYE_RATE    = 0x1B8,   /* f32 fraction of the way the eye moves to its goal per frame */
    CAMCTRL_TARGET_RATE = 0x1BC    /* f32 the same for the target */
};
/* more TCameraCtrl fields (same values and meaning as the CAMB_* names in sys/math.c, CAMCTRL_BASE_MODE in sys/tutorial_support.c) */
enum {
    CAMCTRL_BASE_MODE      = 0x20,    /* u32 base camera mode */
    CAMB_CELL_PROBE_TARGET = 0x134,   /* vec3[4]: probe target of a split-screen cell */
    CAMB_CELL_HIT_FLAGS    = 0x164,   /* s32[4]: line-of-sight hit flag per cell */
    CAMB_HIT_FLAG          = 0x174,   /* s32: hit flag when not in split screen */
    CAMB_PROBE_TARGET      = 0x1C8    /* vec3: probe target (pulled in front of an obstacle) */
};

/* the camera mode block at 0x804965A8: u8 mode, u8 previous mode, u16, u32 object counter (+4), u32 flag word (+8) */
#define CAM_MODE_BLOCK   G_CAM_MODE_BLOCK
#define CAM_MODE_HALF    G_CAM_MODE_HALF
#define CAM_MODE_COUNTER G_CAM_MODE_COUNTER   /* how many camera objects are registered in G_CAM_OBJ_TABLE */
enum { CAMMODE_MODE = 0, CAMMODE_PREV = 1, CAMMODE_FLAGS = 8 };
#define CAM_MODE_SPLIT_5 5             /* the camera mode TCameraCtrl_Update builds per-cell matrices for */
/* the camera flag word (G_CAM_FLAGS = CAM_MODE_BLOCK + 8) */
#define CAMFLAG_2          0x2u
#define CAMFLAG_MODE_LOCK  0x4u        /* a mode request is under way: RequestMode refuses */
#define CAMFLAG_20         0x20u
#define CAMFLAG_40         0x40u
#define CAMFLAG_80         0x80u
#define CAMFLAG_100        0x100u
#define CAMFLAG_VIEW_RECT  0x200u      /* a scissor rect is set (the debug camera programs it) */
#define CAMFLAG_VIEW_PARAMS 0x400u     /* TCameraCtrl_SetViewParams has been requested */
#define CAMFLAG_800        0x800u

/* the camera output block at 0x80496568: eye vec3, look direction vec3, then matrices */
#define CAM_LOOK_BLOCK G_CAM_LOOK_BLOCK
enum {
    CAMLOOK_EYE         = 0,       /* vec3 */
    CAMLOOK_DIR         = 0xC,     /* vec3 normalised look direction */
    CAMLOOK_VIEW_MATRIX = 0xE8,    /* = GAME_VIEW_MATRIX - CAM_LOOK_BLOCK */
    CAMLOOK_CELL_MATRIX = 0x118    /* = GAME_PLAYER_VIEWS - CAM_LOOK_BLOCK, stride 0x30 per cell */
};
#define CAM_BASIS_SIDE G_CAM_BASIS_SIDE     /* second basis vector (the first is G_CAMERA_BASIS) */
#define CAM_UP_VEC     G_CAM_UP_VEC     /* vec3 (0, 1, 0) camera up */
#define CAM_CTOR_TABLE G_CAM_CTOR_TABLE     /* 15 camera-object constructors, called in order by TCameraCtrl_Ctor */
#define DEFAULT_VIEW_RECT G_DEFAULT_VIEW_RECT  /* f32[4] { 0, 0, 20, 15 } */
#define CAM_UNIT_X     G_CAM_UNIT_X     /* vec3 { 1, 0, 0 } */
#define CAM_UNIT_Z     G_CAM_UNIT_Z     /* vec3 { 0, 0, 1 } */
#define CAM_COMMIT_PENDING SMALL_DATA(-0x5DA8)   /* u32: bit 0 = commit the eye straight from the target */

/* GAME_VIEW block */
enum { GAMEVIEW_CENTER_X = 0x08, GAMEVIEW_CENTER_Y = 0x0C, GAMEVIEW_RECT = 0x30 };

/* vtables of the camera objects */
#define CAMVT_DEFAULT_ALT G_CAMVT_DEFAULT_ALT
#define CAMVT_BASE        G_CAMVT_BASE
#define CAMVT_CTRL        G_CAMVT_CTRL
#define CAMVT_ALT4        G_VTABLE_TARGET_TRACKER
#define CAMVT_ALT3        G_CAMVT_ALT3
#define CAMVT_DEFAULT     G_CAMVT_DEFAULT
#define CAMVT_ALT5        G_VTABLE_TARGET_TRACKER_PLAYER
#define CAMVT_ALT2        G_CAMVT_ALT2
#define CAMVT_FOLLOW      G_CAMVT_FOLLOW
#define CAMVT_THUNK       G_CAMVT_THUNK
#define CAMVT_UI_SHAKE    G_CAMVT_UI_SHAKE

/* float constants from the pool (r2-offset, value read from the DOL) */
#define F32_ZERO_7E74  CONST_POOL(-0x7E74)   /* f32 0.0 */
#define F32_ZERO_7E64  CONST_POOL(-0x7E64)   /* f32 0.0 */
#define F32_ZERO_7E40  G_F32_ZERO_7E40   /* f32 0.0 */
#define F32_ZERO_7D64  CONST_POOL(-0x7D64)   /* f32 0.0 */
#define F32_ZERO_7D98  CONST_POOL(-0x7D98)   /* f32 0.0 */
#define F32_ONE_7E68   CONST_POOL(-0x7E68)   /* f32 1.0 */
#define F32_ONE_7E3C   G_F32_ONE_7E3C   /* f32 1.0 */
#define F32_MINUS_1    G_F32_MINUS_1   /* f32 -1.0 */
#define F32_10_7DB4    CONST_POOL(-0x7DB4)   /* f32 10.0 */
#define F32_20_7D7C    CONST_POOL(-0x7D7C)   /* f32 20.0 */
#define F32_0_289      CONST_POOL(-0x7E48)   /* f32 0.289 */
#define F32_0_85       G_F32_0_85   /* f32 0.85 */
#define DBGCAM_FOCUS_LIFT       CONST_POOL(-0x7E70)   /* f32 10.0: the debug camera looks this far above the player */
#define DBGCAM_DEFAULT_DISTANCE CONST_POOL(-0x7E6C)   /* f32 25.0 */
#define DBGCAM_NUDGE            CONST_POOL(-0x7E54)   /* f32 0.01: z nudge for a zero-length view vector */
#define VIEW_CENTER_X           CONST_POOL(-0x7E50)   /* f32 320.0: half the 640 wide screen */
#define VIEW_CENTER_Y           CONST_POOL(-0x7E4C)   /* f32 240.0: half the 480 high screen */
#define CAM_ASPECT              CONST_POOL(-0x7E14)   /* f32 1.1333: projection aspect (NJ_FN_SET_PROJECTION f1) */
#define CAM_NEAR                G_F32_ONE_7E3C   /* f32 1.0: near plane (f2) */
#define CAM_FAR                 CONST_POOL(-0x7E10)   /* f32 21000.0: far plane (f3) */

/* follow camera (TFollowCamera) fields, on top of CAMOBJ_* */
enum {
    FOLLOWCAM_TARGET      = 0x1C,    /* the followed player object */
    FOLLOWCAM_SLOT        = 0x20,    /* u16 player slot to follow (0xFFFF none) */
    FOLLOWCAM_STATE       = 0x24,    /* 0 capture the start pose behind the player, 1 running */
    FOLLOWCAM_YAW         = 0x30,    /* angle of the camera around the target */
    FOLLOWCAM_ANGLE       = 0x54,    /* angle stepped toward CAM_ANGLE_NARROW / CAM_ANGLE_NORMAL (FLAGGED: presumably the projection angle) */
    FOLLOWCAM_SPEED       = 0x58,    /* f32 follow speed */
    FOLLOWCAM_EYE_OFFSET  = 0xDC,    /* vec3 eye offset, rotated by the yaw */
    FOLLOWCAM_AT_OFFSET   = 0xE8,    /* vec3 look-at offset, rotated by the target's yaw */
    FOLLOWCAM_IDLE_TIMER  = 0xF4,    /* frames without input (auto follow starts at FOLLOW_IDLE_FRAMES) */
    FOLLOWCAM_AUTO_STATE  = 0xF8,    /* 0 idle, 1 follow, 2 settle */
    FOLLOWCAM_FLAGS       = 0xFC,    /* FOLLOWCAM_F_* */
    FOLLOWCAM_LOCK_ON     = 0x100,   /* non-zero: the narrow angle, no reset button (FLAGGED: meaning inferred) */
    FOLLOWCAM_RESET_REQUEST = 0x104, /* non-zero: put the camera behind the player next frame */
    FOLLOWCAM_AT_LIFT     = 0x108    /* f32 height added to the look-at y */
};
#define FOLLOWCAM_F_OBSTRUCTED 0x01u   /* the line of sight to the target is blocked */
#define FOLLOWCAM_F_FAR        0x04u   /* the eye is far from the target in XZ */
#define FOLLOWCAM_F_KEEP       0x08u   /* ResetBehindPlayer leaves the offsets alone */
#define FOLLOWCAM_F_CLOSE      0x10u   /* blocked and the eye is close to the target */
#define CAM_ANGLE_NORMAL 0x36C1        /* the default angle (77 degrees) */
#define CAM_ANGLE_NARROW 0x22D8        /* the angle while FOLLOWCAM_LOCK_ON (49 degrees) */
#define CAM_ANGLE_STEP   0xB6
#define FOLLOW_IDLE_FRAMES 0xFA        /* idle frames before the auto follow settles */
#define HALF_TURN 0x8000u              /* 180 degrees in the game's 16-bit angle units */
enum { PLAYER_FLAGS = 0x30, PLAYER_POS = 0x38, PLAYER_YAW = 0x60,   /* the followed object: flags word, vec3 position, angle */
       PLAYER_ACTION = 0x326,    /* s16 current action id (as in battle/obj_player_2b.c) */
       PLAYER_CURSOR = 0x424 };  /* -> cursor / interaction record */
/* fields of the cursor record (obj + PLAYER_CURSOR), see battle/obj_player_2b.c: the talk target record at +0x510 holds (+0, +4 id, +8 distance squared) */
enum { CURSOR_TALK_ID = 0x514, CURSOR_TALK_DIST_SQ = 0x518 };
/* override state of the follow camera (small data) */
#define SDA_CAM_OVERRIDE       SMALL_DATA(-0x5D78)   /* u8: non-zero = the camera is overridden; bit 2 = look at player SDA_CAM_OVERRIDE_SLOT */
#define SDA_CAM_OVERRIDE_SLOT  SMALL_DATA(-0x7FC0)   /* u16 player slot to look at (0xFFFF none) */
enum { STK_OFFSET = 8, STK_DIR = 8, STK_POINT = 8, STK_FORWARD = 0x14, STK_SIDE = 8, STK_LOOKAT = 0x14, STK_LIFT_GOAL = 8,
       STK_MOVE = 0xC, STK_ROTATED = 0x18, STK_CTIWZ_X = 0x20, STK_CTIWZ_Y = 0x28 };
#define FOLLOW_BEHIND_OFFSET   G_FOLLOW_BEHIND_OFFSET   /* vec3 { 0, 0, 45.42 } */
#define FOLLOW_OVERRIDE_EYE    G_FOLLOW_OVERRIDE_EYE   /* vec3 zero */
#define FOLLOW_OVERRIDE_AT     G_FOLLOW_OVERRIDE_AT   /* vec3 zero */
#define FOLLOW_DEFAULT_EYE_OFFSET   G_FOLLOW_DEFAULT_EYE_OFFSET   /* vec3 { 0, 25.43, 45.42 } */
#define FOLLOW_DEFAULT_EYE_OFFSET_Y G_FOLLOW_DEFAULT_EYE_OFFSET_Y
#define FOLLOW_DEFAULT_EYE_OFFSET_Z G_FOLLOW_DEFAULT_EYE_OFFSET_Z
#define SCENE_CAM_RECORDS      G_SCENE_CAM_RECORDS   /* u32 -> the scene's camera defaults (24 bytes per scene) */
#define FOLLOW_LOOK_HEIGHT     CONST_POOL(-0x7D70)   /* f32 19.8: look-at height above the target */
#define FOLLOW_NEAR_DIST_SQ    CONST_POOL(-0x7D40)   /* f32 0.25 */
#define FOLLOW_SPEED_TURN      CONST_POOL(-0x7D3C)   /* f32 0.05 */
#define FOLLOW_SPEED_BEHIND    CONST_POOL(-0x7D38)   /* f32 0.67 */
#define FOLLOW_SPEED_SPLIT2    CONST_POOL(-0x7D24)   /* f32 0.56 */
#define FOLLOW_ANIM_DIST_SQ    CONST_POOL(-0x7D34)   /* f32 4900.0 (70 squared) */
#define FOLLOW_AT_OFFSET_Z     CONST_POOL(-0x7D30)   /* f32 -5.0 */
#define F32_1_4                CONST_POOL(-0x7D2C)   /* f32 1.4 */
#define F32_0_9                CONST_POOL(-0x7D28)   /* f32 0.9 */
#define FOLLOW_FAR_DIST_SQ     CONST_POOL(-0x7D20)   /* f32 529.0 (23 squared) */
#define FOLLOW_CLOSE_DIST_SQ   CONST_POOL(-0x7D1C)   /* f32 400.0 (20 squared) */
#define F32_25_43              CONST_POOL(-0x7D18)   /* f32 25.43 */
#define FOLLOW_LEAD_FRAMES     CONST_POOL(-0x7D14)   /* f32 18.0: look-ahead, the target's last movement x 18 */
#define F32_MINUS_3            CONST_POOL(-0x7D10)   /* f32 -3.0: look-at lift goal while locked on */
#define F32_20_43              CONST_POOL(-0x7D0C)   /* f32 20.43 */

/* chat window */
enum { CHATWIN_FLAGS = 0x1E };

/* fog controller (TFogCtrl) */
enum {
    FOG_STATE      = 0x20,    /* 0 idle, 1 swap, 2 start a blend, 3 blending */
    FOG_ENTRIES    = 0x174,   /* u32[]: pointers to the fog entries */
    FOG_LIVE       = 0x180,   /* the live (blended) fog entry */
    FOG_CURRENT    = 0x184,   /* the current entry index */
    FOG_REQ_FROM   = 0x19C,
    FOG_REQ_TO     = 0x1A0,
    FOG_REQ_FINAL  = 0x1A4,
    FOG_BLEND_FROM = 0x1AC,
    FOG_BLEND_TO   = 0x1B0,
    FOG_BLEND_FINAL = 0x1B4,
    FOG_BLEND_T    = 0x1B8,   /* f32 blend position 0..1 */
    FOG_BLEND_RATE = 0x1BC    /* f32 blend step per frame */
};
/* fog entry fields (same names and values as sys/scene_54.c; FOGENTRY_RATE is new) */
enum {
    FOGENTRY_COLOR = 4,          /* u32 0x00RRGGBB */
    FOGENTRY_VALUE1 = 8, FOGENTRY_VALUE2 = 0xC,
    FOGENTRY_RATE = 0x10,        /* f32 blend rate per frame (becomes FOG_BLEND_RATE) */
    FOGENTRY_SPEED = 0x18,
    FOGENTRY_WOBBLE1 = 0x20, FOGENTRY_WOBBLE2 = 0x28, FOGENTRY_WOBBLE3 = 0x30,
    FOGENTRY_PHASE1 = 0x3A, FOGENTRY_PHASE2 = 0x3C, FOGENTRY_PHASE3 = 0x3E,
    FOGENTRY_ROW = 0x40, FOGENTRY_FIELD_44 = 0x44
};
#define FOG_T_START  (GUEST_R2 - 0x7630)   /* f32 0.0 */
#define FOG_T_MIN    (GUEST_R2 - 0x761C)   /* f32 0.001: the smallest blend rate */
#define FOG_T_END    (GUEST_R2 - 0x7618)   /* f32 1.0 */

/* =====================================================================================
 *  Chat window (TWindowChat): soft keyboard, open / close, input widget
 * ===================================================================================== */

/* TWindowChat fields: +0x1C s8 input state (0..3), +0x1E u16 flags (0x2 = keyboard open, 0x4 = has
 * text, 0x8 = no reset, 0x800 = skip state 1), +0x24 the keyboard object, +0x2C the keyboard control,
 * +0x3C the pending entry record */
static const u32 K_scrc_PadState = G_PAD_STATE;

       /* the pad state record the Pad_IsPressed / IsHeld tests read */
static const u32 K_scrc_Pad_IsPressed = PSO3_Pad_IsPressed;

  /* (pad, mask) */
static const u32 K_scrc_Pad_IsHeld    = PSO3_Pad_IsHeld;

static const u32 K_scrc_PlayerBattleCtx = PSO3_PlayerBattleCtx_GetIfNotInBattle;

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

static const u32 K_TCameraShake_Ctor   = PSO3_TCameraShake_Ctor;

static const u32 K_TCameraShake_Create = PSO3_TCameraShake_Create;

static const u32 K_UIObject_SetFlag0x10 = PSO3_UIObject_SetFlag0x10_80018538;

/* ---- float helpers ---- */
static f64 sc_lfs(CPUState* c, u32 a) { return (f64)g_f32(c, a); }

static void sc_stfs(CPUState* c, u32 a, f64 v) { union { f32 f; u32 u; } x; x.f = (f32)v; g_w32(c, a, x.u); }

static void sc_setf(CPUState* c, u32 r, f64 v) { c->fpr[r] = v; c->ps1[r] = v; }

static f64 sc_fadds(f64 a, f64 b) { return (f64)(f32)(a + b); }

static f64 sc_fsubs(f64 a, f64 b) { return (f64)(f32)(a - b); }

static f64 sc_fmuls(f64 a, f64 b) { return (f64)(f32)(a * b); }

static void sc_copyf(CPUState* c, u32 dst, u32 src) { sc_stfs(c, dst, sc_lfs(c, src)); }

   /* lfs + stfs */
static f64 sc_fmadds(CPUState* c, f64 a, f64 m, f64 b) {          /* a * m + b, one rounding */
    f64 r = 0;
    if (!ppc_fma(c, a, m, b, true, false, false, &r)) r = (f64)(f32)(a * m + b);
    return r;
}

/* fctiwz f, v then stfd f, at(sp): the 64-bit result goes to `at`; returns its low word */
static u32 sc_ctiwz(CPUState* c, f64 v, u32 at) {
    union { f64 d; u64 u; } o; o.d = v;
    u64 r = o.u;
    if (!ppc_fctiw(c, v, true, &r)) port_branch("scra: float conversion refused");
    g_w32(c, at, (u32)(r >> 32)); g_w32(c, at + 4, (u32)r);
    return (u32)r;
}

/* the camera state block (pointer at r13-0x5DB8; +0x178 eye, +0x184 target, +0x190 / +0x194 angles ...) */
static u32 sc_cam(CPUState* c) { return g_u32(c, G_GAME_CAMERA_OBJ); }

/* PPC slw: shift left by the low 6 bits of the count; 32..63 gives 0 */
static u32 sc_slw(u32 v, u32 n) { n &= 0x3Fu; return (n & 0x20u) ? 0u : (v << n); }

/* Allocate `size` bytes on the game heap and, when that worked, run the in-place constructor
 * `ctor` on the block (the common shape of the camera-shake Create* functions). Returns the object or 0. */
static void sc_alloc_and_construct(CPUState* ctx, u32 size, u32 ctor) {
    u32 p = guest_call(ctx, K_Heap_Alloc, size);
    if (p != 0) p = guest_call(ctx, ctor, p);
    ctx->gpr[3] = p;
}

/* attach the camera targets to the local player's object and call vtable slot 42 (+0xA8) of every
 * player 0..3 object that exists (the shared tail of TFollowCamera_Update's two re-attach paths) */
static void sc_reattach_camera(CPUState* ctx) {
    const u32 player = guest_call(ctx, K_TObjPlayer_GetBySlot, g_u32(ctx, G_GAME_HUD_SEAT));
    guest_call(ctx, PSO3_TObjPlayer_AttachCameraTargets, player, 0);                     /* TObjPlayer_AttachCameraTargets */
    for (u32 slot = 0; slot < 4; slot++) {
        const u32 p = guest_call(ctx, K_TObjPlayer_GetBySlot, slot);
        if (p != 0) guest_call(ctx, PSO3_TObjPlayer_CallHeldItemVfA8, p);             /* TObjPlayer_CallHeldItemVfA8 */
    }
}

static f64 sc_pl(CPUState* c, s32 off) { return (f64)g_f32(c, GUEST_R2 + (u32)off); }

/* ---- float helpers: the recompiler's own semantics, on register values (doubles) ---- */
static f64 pl(CPUState* c, u32 off) { return (f64)g_f32(c, GUEST_R2 - off); }

static void stfs(CPUState* c, u32 a, f64 v) { union { f32 f; u32 u; } x; x.f = (f32)v; g_w32(c, a, x.u); }

static u32 rd(CPUState* ctx, u32 a) { return mem_read32(ctx, a); }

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

/* ---- the fog controller ---- */

/* fog_u2f(at, v): an unsigned byte through the 0x43300000 magic double (2^52, the words left in the
 * frame at `at`), as the single it becomes after the fsubs */
static f64 fog_u2f(CPUState* ctx, u32 at, u32 v) {
    mem_write32(ctx, at, 0x43300000u); mem_write32(ctx, at + 4, v);
    return (f64)(f32)(f64)v;
}

/* fog_mix(a, b, ka, kb): a x ka + b x kb, the original's fmuls then fmadds */
static f64 fog_mix(CPUState* ctx, f64 a, f64 b, f64 ka, f64 kb) {
    return fmadds_x(ctx, a, ka, (f64)fm(b, kb));
}

/* 0x8001D4DC PSO3_TCameraShake_CreateWithAllocF (14 instructions): allocate a 0x74-byte object and
 * construct a default camera shake in it. Returns the object or 0. */
void port_TCameraShake_CreateWithAllocF(CPUState* ctx) {
    u32 p = guest_call(ctx, K_Heap_Alloc, 0x74);
    if (p != 0) p = guest_call(ctx, PSO3_TCameraShake_CreateDefaultAlt, p);
    ctx->gpr[3] = p;
}

/* 0x8001D624 PSO3_TDebugCamera_SnapBehindPlayer (44 instructions): put the debug camera behind
 * player slot 0. r3 = camera. Copies the player's yaw (+0x60) to +0x30, rotates the offset
 * (0, 0, camera+0x70) by that yaw about Y through a pushed matrix, and sets eye = target (+0x48..)
 * + rotated offset (+0x3C..). Does nothing without a player. */
void port_TDebugCamera_SnapBehindPlayer(CPUState* ctx) {
    const u32 cam = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 player = guest_call(ctx, K_TObjPlayer_GetBySlot, 0);
    if (player != 0) {
        /* face the way the player faces */
        g_w32(ctx, cam + DBGCAM_YAW, g_u32(ctx, player + PLAYER_YAW));
        /* offset vector (0, 0, distance), built in the frame */
        const f64 zero = sc_lfs(ctx, F32_ZERO_7E74);
        sc_stfs(ctx, sp + STK_OFFSET, zero);
        sc_stfs(ctx, sp + STK_OFFSET + VEC_Y, zero);
        sc_stfs(ctx, sp + STK_OFFSET + VEC_Z, sc_lfs(ctx, cam + DBGCAM_DISTANCE));
        /* rotate it about Y by the camera yaw */
        guest_call(ctx, K_Nj_PushMatrixFrom, K_NjStackBase);
        guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, cam + DBGCAM_YAW));
        guest_call(ctx, K_Nj_CalcPoint, 0, sp + STK_OFFSET, sp + STK_OFFSET);
        guest_call(ctx, K_Nj_PopMatrix);
        /* eye = target + rotated offset */
        sc_stfs(ctx, cam + CAMOBJ_EYE, sc_fadds(sc_lfs(ctx, cam + CAMOBJ_AT), sc_lfs(ctx, sp + STK_OFFSET)));
        sc_stfs(ctx, cam + CAMOBJ_EYE + VEC_Y, sc_fadds(sc_lfs(ctx, cam + CAMOBJ_AT + VEC_Y), sc_lfs(ctx, sp + STK_OFFSET + VEC_Y)));
        sc_stfs(ctx, cam + CAMOBJ_EYE + VEC_Z, sc_fadds(sc_lfs(ctx, cam + CAMOBJ_AT + VEC_Z), sc_lfs(ctx, sp + STK_OFFSET + VEC_Z)));
    }
    port_frame_leave(ctx, 0x20);
}

/* 0x8001D6D4 PSO3_TDebugCamera_FocusOnPlayer (25 instructions): aim the debug camera at player slot
 * 0: target = (player.x, player.y + const, player.z) via TPositionHolder_SetVec48. r3 = camera. */
void port_TDebugCamera_FocusOnPlayer(CPUState* ctx) {
    const u32 cam = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 player = guest_call(ctx, K_TObjPlayer_GetBySlot, 0);
    if (player != 0) {
        /* point = the player's position, y lifted by 10 */
        sc_stfs(ctx, sp + STK_POINT, sc_lfs(ctx, player + PLAYER_POS));
        sc_stfs(ctx, sp + STK_POINT + VEC_Y, sc_fadds(sc_lfs(ctx, DBGCAM_FOCUS_LIFT), sc_lfs(ctx, player + PLAYER_POS + VEC_Y)));
        sc_stfs(ctx, sp + STK_POINT + VEC_Z, sc_lfs(ctx, player + PLAYER_POS + VEC_Z));
        /* make it the camera's target */
        guest_call(ctx, PSO3_TPositionHolder_SetVec48, cam, sp + STK_POINT);       /* TPositionHolder_SetVec48(camera, &vec) */
    }
    port_frame_leave(ctx, 0x20);
}

/* TDebugCamera fields (named in readability round 3). */
enum {
    DBGCAM_PITCH = 0x2C,   /* s32 orbit pitch angle (Nj angle units) */
};

/* 0x8001D754 PSO3_TDebugCamera_ResetCamera (18 instructions): distance (+0x70) = constant, clear
 * +0x2C / +0x34, then FocusOnPlayer and SnapBehindPlayer. r3 = camera. */
void port_TDebugCamera_ResetCamera(CPUState* ctx) {
    const u32 cam = ctx->gpr[3];
    /* back to the default distance, clear the two angle words */
    g_w32(ctx, cam + DBGCAM_DISTANCE, g_u32(ctx, DBGCAM_DEFAULT_DISTANCE));
    g_w32(ctx, cam + DBGCAM_PITCH, 0);
    g_w32(ctx, cam + 0x34, 0);
    /* aim at the player, then sit behind them */
    guest_call(ctx, PSO3_TDebugCamera_FocusOnPlayer, cam);
    guest_call(ctx, PSO3_TDebugCamera_SnapBehindPlayer, cam);
}

/* 0x8001D828 PSO3_TCameraShake_CreateDefaultAlt (26 instructions): construct a camera shake in place.
 * r3 = memory. Runs TCameraShake_Ctor, sets the vtable (0x80434A08) and a default data pointer
 * (0x804A2938), clears +0x38, then calls vtable slot 7 (+0x1C). Returns the object. */
void port_TCameraShake_CreateDefaultAlt(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, PSO3_TCameraShake_Ctor, self);
    /* switch to this class's vtable */
    g_w32(ctx, self + TOBJ_VTABLE, CAMVT_DEFAULT_ALT);
    g_w32(ctx, self + CAMOBJ_FLAGS, 0);
    g_w32(ctx, self + 0x6C, G_PAD_STATE);
    /* vtable slot 7 (init) */
    const u32 vt = g_u32(ctx, self + TOBJ_VTABLE);
    guest_call(ctx, g_u32(ctx, vt + 0x1C), self);
    ctx->gpr[3] = self;
}

/* 0x8001DB6C PSO3_TDebugCamera_UpdateCamera (117 instructions): per-frame update of the free
 * camera. Computes target - eye; if that has zero length the target is set to the eye with z +
 * const (else a vector with x == 0 and z == 0 gets its z nudged by a constant), derives yaw/pitch
 * (AngleAndDistC into +0x190/+0x194), builds the look-at offset, calls the view builder, mirrors the
 * eye into 0x80496568 and, when mode flag 0x200 is set, programs the scissor box offset and rect. */
void port_TDebugCamera_UpdateCamera(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x40);
    u32 cam = sc_cam(ctx);
    /* dir = target - eye */
    sc_stfs(ctx, sp + STK_DIR, sc_fsubs(sc_lfs(ctx, cam + CAMCTRL_TARGET), sc_lfs(ctx, cam + CAMCTRL_EYE)));
    sc_stfs(ctx, sp + STK_DIR + VEC_Y, sc_fsubs(sc_lfs(ctx, cam + CAMCTRL_TARGET + VEC_Y), sc_lfs(ctx, cam + CAMCTRL_EYE + VEC_Y)));
    sc_stfs(ctx, sp + STK_DIR + VEC_Z, sc_fsubs(sc_lfs(ctx, cam + CAMCTRL_TARGET + VEC_Z), sc_lfs(ctx, cam + CAMCTRL_EYE + VEC_Z)));
    guest_call(ctx, PSO3_Nj_Vec3_Length_8038725C, sp + STK_DIR);                              /* Nj_Vec3_Length */
    /* a zero-length view vector: put the target on the eye (z + 1.0), else nudge z when x and z are 0 */
    const f64 zero = sc_lfs(ctx, F32_ZERO_7E64);
    if (zero == ctx->fpr[1]) {
        guest_call(ctx, PSO3_Nj_Vec3_Normalize, sp + STK_DIR);                          /* Nj_Vec3_Normalize */
        const f64 c = sc_lfs(ctx, F32_ONE_7E68);
        cam = sc_cam(ctx); sc_copyf(ctx, cam + CAMCTRL_TARGET, cam + CAMCTRL_EYE);
        cam = sc_cam(ctx); sc_copyf(ctx, cam + CAMCTRL_TARGET + VEC_Y, cam + CAMCTRL_EYE + VEC_Y);
        cam = sc_cam(ctx); sc_stfs(ctx, cam + CAMCTRL_TARGET + VEC_Z, sc_fadds(c, sc_lfs(ctx, cam + CAMCTRL_EYE + VEC_Z)));
    } else if (zero == sc_lfs(ctx, sp + STK_DIR) && zero == sc_lfs(ctx, sp + STK_DIR + VEC_Z)) {
        cam = sc_cam(ctx);
        const f64 add = sc_lfs(ctx, DBGCAM_NUDGE);
        const f64 z = sc_lfs(ctx, cam + CAMCTRL_TARGET + VEC_Z);
        const f64 c = sc_lfs(ctx, F32_ONE_7E68);
        sc_stfs(ctx, cam + CAMCTRL_TARGET + VEC_Z, sc_fadds(z, add));
        sc_stfs(ctx, sp + STK_DIR + VEC_Z, c);
    }
    cam = sc_cam(ctx);
    /* pitch / yaw from the direction */
    guest_call(ctx, PSO3_AngleAndDistC, sp + STK_DIR, cam + CAMCTRL_PITCH, cam + CAMCTRL_YAW);   /* AngleAndDistC */
    /* look-at = target + the camera's look-at offset */
    const u32 off = guest_call(ctx, PSO3_Object_GetAt68, sc_cam(ctx));          /* Object_GetAt68 */
    cam = sc_cam(ctx);
    sc_stfs(ctx, sp + STK_LOOKAT, sc_fadds(sc_lfs(ctx, cam + CAMCTRL_TARGET), sc_lfs(ctx, off + VEC_X)));
    sc_stfs(ctx, sp + STK_LOOKAT + VEC_Y, sc_fadds(sc_lfs(ctx, cam + CAMCTRL_TARGET + VEC_Y), sc_lfs(ctx, off + VEC_Y)));
    sc_stfs(ctx, sp + STK_LOOKAT + VEC_Z, sc_fadds(sc_lfs(ctx, cam + CAMCTRL_TARGET + VEC_Z), sc_lfs(ctx, off + VEC_Z)));
    /* build the view matrix (eye, look-at point, up) */
    guest_call(ctx, NJ_FN_LOOK_AT, cam + CAMCTRL_EYE, sp + STK_LOOKAT, CAM_UP_VEC);
    cam = sc_cam(ctx);
    /* mirror the eye into the camera output block */
    const u32 flags = g_u32(ctx, K_CamFlags);
    sc_copyf(ctx, CAM_LOOK_BLOCK, cam + CAMCTRL_EYE);
    sc_copyf(ctx, G_CAM_LOOK_BLOCK_EYE_Y, cam + CAMCTRL_EYE + VEC_Y);
    sc_copyf(ctx, G_CAM_LOOK_BLOCK_EYE_Z, cam + CAMCTRL_EYE + VEC_Z);
    /* scissor rect mode: shift the scissor box by the screen centre offset, then set the rect */
    if ((flags & CAMFLAG_VIEW_RECT) != 0) {
        const u32 blk = G_GAME_VIEW;
        const f64 a = sc_fsubs(sc_lfs(ctx, blk + GAMEVIEW_CENTER_X), sc_lfs(ctx, VIEW_CENTER_X));
        const f64 b = sc_fsubs(sc_lfs(ctx, blk + GAMEVIEW_CENTER_Y), sc_lfs(ctx, VIEW_CENTER_Y));
        const u32 x = sc_ctiwz(ctx, -a, sp + STK_CTIWZ_X);
        const u32 y = sc_ctiwz(ctx, -b, sp + STK_CTIWZ_Y);
        guest_call(ctx, SDK_GXSetScissorBoxOffset, x, y);
        sc_setf(ctx, 1, sc_lfs(ctx, blk + GAMEVIEW_CENTER_X));
        sc_setf(ctx, 2, sc_lfs(ctx, blk + GAMEVIEW_CENTER_Y));
        guest_call(ctx, PSO3_Global_StoreVec2_800FBD14);                                   /* Global_StoreVec2(f1, f2) */
        guest_call(ctx, PSO3_Gx_SetScissorFromRect, 2, blk + GAMEVIEW_RECT);                    /* Gx_SetScissorFromRect */
    }
    port_frame_leave(ctx, 0x40);
}

/* TCameraShake fields (named in readability round 3). */
enum {
    FOLLOWCAM_TARGET_SPEED = 0x5C,   /* f32 target follow speed (default 0.289 pool const) */
};

/* 0x8001DF24 PSO3_TCameraShake_Ctor (42 instructions): TObject_Ctor(this, 0), vtable 0x80434AA4,
 * default shake parameters (vectors zero, scale constants, id 0x36C1, half 0xFFFF at +0x20). */
void port_TCameraShake_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, 0);
    /* base camera vtable, then the default parameters */
    g_w32(ctx, self + TOBJ_VTABLE, CAMVT_BASE);
    const f64 zero = sc_lfs(ctx, F32_ZERO_7E64), one = sc_lfs(ctx, F32_ONE_7E68), k = sc_lfs(ctx, F32_0_289);
    sc_stfs(ctx, self + CAMOBJ_EYE, zero); sc_stfs(ctx, self + CAMOBJ_EYE + VEC_Y, zero); sc_stfs(ctx, self + CAMOBJ_EYE + VEC_Z, zero);
    g_w32(ctx, self + 0x2C, 0); g_w32(ctx, self + 0x30, 0); g_w32(ctx, self + 0x34, 0);
    sc_stfs(ctx, self + CAMOBJ_AT, zero); sc_stfs(ctx, self + CAMOBJ_AT + VEC_Y, zero); sc_stfs(ctx, self + CAMOBJ_AT + VEC_Z, one);
    sc_stfs(ctx, self + 0x60, zero); sc_stfs(ctx, self + 0x64, zero); sc_stfs(ctx, self + 0x68, zero);
    g_w32(ctx, self + 0x28, 0); g_w32(ctx, self + FOLLOWCAM_STATE, 0); g_w32(ctx, self + CAMOBJ_FLAGS, 0);
    sc_stfs(ctx, self + FOLLOWCAM_SPEED, zero); sc_stfs(ctx, self + FOLLOWCAM_TARGET_SPEED, k);
    /* the angle (CAMOBJ_ANGLE) starts at the normal 77 degrees */
    g_w32(ctx, self + CAMOBJ_ANGLE, CAM_ANGLE_NORMAL);
    g_w16(ctx, self + FOLLOWCAM_SLOT, 0xFFFFu);
    ctx->gpr[3] = self;
}

/* 0x8001EC14 PSO3_TCameraCtrl_ResetViewRect (27 instructions): copy the default 4-word view rect
 * (0x803E6D24) to the frame, clear camera flag 0x200 if set, and set the scissor from the rect
 * (Gx_SetScissorFromRect(0, &rect)). */
void port_TCameraCtrl_ResetViewRect(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 flags = g_u32(ctx, K_CamFlags);
    /* copy the default view rect to the frame */
    for (u32 i = 0; i < 4; i++) g_w32(ctx, sp + 8 + 4 * i, g_u32(ctx, DEFAULT_VIEW_RECT + 4 * i));
    if ((flags & CAMFLAG_VIEW_RECT) != 0) g_w32(ctx, K_CamFlags, flags & ~CAMFLAG_VIEW_RECT);
    /* set the scissor from it */
    guest_call(ctx, PSO3_Gx_SetScissorFromRect, 0, sp + 8);
    port_frame_leave(ctx, 0x20);
}

/* 0x8001EC80 PSO3_TCameraCtrl_SetViewParamsViaThunk (18 instructions): when camera flag 0x400 is
 * clear, set it and call TCameraCtrl_SetViewParams with the caller's arguments (r3 = block, f1..f9)
 * left untouched; returns 1. When already set returns 0. */
void port_TCameraCtrl_SetViewParamsViaThunk(CPUState* ctx) {
    const u32 flags = g_u32(ctx, K_CamFlags);
    if ((flags & CAMFLAG_VIEW_PARAMS) != 0) { ctx->gpr[3] = 0; return; }
    /* mark the request, then run SetViewParams with the caller's registers */
    g_w32(ctx, K_CamFlags, flags | CAMFLAG_VIEW_PARAMS);
    guest_call(ctx, PSO3_TCameraCtrl_SetViewParams);
    ctx->gpr[3] = 1;
}

/* 0x8001F2B8 PSO3_TCameraCtrl_CommitEyeFromTargetAndLocal (47 instructions): r3 = camera block.
 * When bit 0 of r13-0x5DA8 is set: CommitEyeFromTarget(block) and clear that global. Otherwise move
 * the eye (+0x178, or this local player's cell +0xD4 then copied to +0x178) and the target (+0x184 /
 * cell +0x104) toward the desired positions (+0x1A0 / +0x1AC) by the fractions at +0x1B8 / +0x1BC
 * (Vec3_ApproachFraction(dst, src, f1 = fraction)). */
void port_TCameraCtrl_CommitEyeFromTargetAndLocal(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    /* commit from the target at once when asked */
    if ((g_u32(ctx, CAM_COMMIT_PENDING) & 1u) != 0) {
        guest_call(ctx, PSO3_TCameraCtrl_CommitEyeFromTarget, self);                             /* CommitEyeFromTarget */
        guest_call(ctx, PSO3_Global_Clear5da8);                                   /* Global_Clear5da8 */
        return;
    }
    /* split screen: move this cell's eye and target, and copy them to the live ones */
    if (guest_call(ctx, PSO3_SplitScreen_IsActive_800C64F0) != 0) {                            /* SplitScreen_IsActive */
        const u32 cell = self + guest_call(ctx, PSO3_Battle_GetLocalPlayerIndexEx_800C66E0) * 0xC;
        sc_setf(ctx, 1, sc_lfs(ctx, self + CAMCTRL_EYE_RATE));
        guest_call(ctx, PSO3_Vec3_ApproachFraction_80022774, cell + CAMCTRL_CELL_EYE, self + CAMCTRL_EYE_GOAL);        /* Vec3_ApproachFraction */
        guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + CAMCTRL_EYE, cell + CAMCTRL_CELL_EYE);        /* Vec3_Copy */
        sc_setf(ctx, 1, sc_lfs(ctx, self + CAMCTRL_TARGET_RATE));
        guest_call(ctx, PSO3_Vec3_ApproachFraction_80022774, cell + CAMCTRL_CELL_TARGET, self + CAMCTRL_TARGET_GOAL);
        guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + CAMCTRL_TARGET, cell + CAMCTRL_CELL_TARGET);
    } else {
        /* single screen: move the live eye and target toward the goals */
        sc_setf(ctx, 1, sc_lfs(ctx, self + CAMCTRL_EYE_RATE));
        guest_call(ctx, PSO3_Vec3_ApproachFraction_80022774, self + CAMCTRL_EYE, self + CAMCTRL_EYE_GOAL);
        sc_setf(ctx, 1, sc_lfs(ctx, self + CAMCTRL_TARGET_RATE));
        guest_call(ctx, PSO3_Vec3_ApproachFraction_80022774, self + CAMCTRL_TARGET, self + CAMCTRL_TARGET_GOAL);
    }
}

/* 0x8001F600 PSO3_TCameraCtrl_RequestMode (41 instructions): r3 = camera mode id. Refused (0) while
 * flag 4 of the camera flag word is set; else sets flag 4, stores the mode in byte 0 (the old mode
 * goes to byte 1 unless it was 5 or 9, and unless unchanged), then calls vtable slot 7 of the camera
 * object in table 0x80434AD8[mode]. Returns 1. */
void port_TCameraCtrl_RequestMode(CPUState* ctx) {
    const u32 mode = ctx->gpr[3];
    const u32 base = CAM_MODE_BLOCK;
    const u32 flags = g_u32(ctx, base + CAMMODE_FLAGS);
    if ((flags & CAMFLAG_MODE_LOCK) != 0) { ctx->gpr[3] = 0; return; }
    /* remember the previous mode (not when it was 5 or 9) */
    const u32 cur = g_u8(ctx, base);
    g_w32(ctx, base + CAMMODE_FLAGS, flags | CAMFLAG_MODE_LOCK);
    if ((s32)mode == (s32)cur) {
        g_w8(ctx, base, mode);
    } else {
        if (cur != 5 && cur != 9) g_w8(ctx, base + CAMMODE_PREV, cur);
        g_w8(ctx, base, mode);
    }
    /* tell the new mode's camera object (vtable slot 7) */
    const u32 obj = g_u32(ctx, G_CAM_OBJ_TABLE + g_u8(ctx, base) * 4);
    if (obj != 0) guest_call(ctx, g_u32(ctx, g_u32(ctx, obj + TOBJ_VTABLE) + VSLOT_7), obj);
    ctx->gpr[3] = 1;
}

/* 0x8001F6A4 PSO3_TCameraCtrl_AdvanceModeFlagsAndResetView (71 instructions): normalise the camera
 * flag word: clear 0x20, 0x80 and 0x800; if 0x2 was set, clear it and set 0x100, else if 0x100 is
 * set, set 0x80 and clear 0x100; then clear 0x40. Unless 0x100 or 0x80 is now set, zero the camera
 * block's view state (+0x20 .. +0x5C: ints / floats / one half at +0x64). */
void port_TCameraCtrl_AdvanceModeFlagsAndResetView(CPUState* ctx) {
    const u32 base = CAM_MODE_BLOCK;
    /* clear 0x20, 0x80 and 0x800, remembering whether 0x2 was set */
    u32 w = g_u32(ctx, base + CAMMODE_FLAGS) & ~CAMFLAG_20;
    g_w32(ctx, base + CAMMODE_FLAGS, w);
    const bool pending = (w & CAMFLAG_2) != 0;
    w &= ~CAMFLAG_80;
    g_w32(ctx, base + CAMMODE_FLAGS, w);
    w &= ~CAMFLAG_800;
    g_w32(ctx, base + CAMMODE_FLAGS, w);
    /* 0x2 -> 0x100; else 0x100 -> 0x80 */
    if (pending) {
        w &= ~CAMFLAG_2;
        g_w32(ctx, base + CAMMODE_FLAGS, w);
        w |= CAMFLAG_100;
        g_w32(ctx, base + CAMMODE_FLAGS, w);
    } else if ((w & CAMFLAG_100) != 0) {
        w |= CAMFLAG_80;
        g_w32(ctx, base + CAMMODE_FLAGS, w);
        w &= ~CAMFLAG_100;
        g_w32(ctx, base + CAMMODE_FLAGS, w);
    }
    w = g_u32(ctx, base + CAMMODE_FLAGS);
    /* clear 0x40 */
    if ((w & CAMFLAG_40) != 0) g_w32(ctx, base + CAMMODE_FLAGS, w & ~CAMFLAG_40);
    w = g_u32(ctx, base + CAMMODE_FLAGS);
    if ((w & CAMFLAG_100) != 0 || (w & CAMFLAG_80) != 0) return;
    /* no transition under way: zero the view state of the camera block */
    const u32 cam = sc_cam(ctx);
    if (cam == 0) return;
    const f64 zero = sc_lfs(ctx, F32_ZERO_7E40);
    g_w32(ctx, cam + CAMCTRL_BASE_MODE, 0); g_w32(ctx, cam + 0x24, 0); g_w32(ctx, cam + 0x28, 0);
    sc_stfs(ctx, cam + 0x2C, zero); sc_stfs(ctx, cam + 0x30, zero);
    g_w32(ctx, cam + 0x34, 0);
    g_w16(ctx, cam + 0x64, 0);
    for (u32 off = 0x38; off <= 0x5C; off += 4) sc_stfs(ctx, cam + off, zero);
}

/* 0x8001FAA8 PSO3_SysInit_Camera_Term (16 instructions): clear r13-0x5D9E, call Stub_Nop_FY and zero the
 * camera mode block 0x804965A8 (byte 0, half +2, words +4 / +8). */
void port_SysInit_Camera_Term(CPUState* ctx) {
    g_w16(ctx, G_GAME_VIEW_SHIFTED, 0);
    guest_call(ctx, PSO3_Stub_Nop_FY);
    g_w8(ctx, CAM_MODE_BLOCK, 0);
    g_w16(ctx, CAM_MODE_HALF, 0);
    g_w32(ctx, CAM_MODE_COUNTER, 0);
    g_w32(ctx, G_CAM_FLAGS, 0);
}

/* 0x8001FAE8 PSO3_SysInit_Camera_Init (45 instructions): reset the camera globals: mode block
 * 0x804965A8 (byte, half, two words), the 0x804965B4 view block floats, and the globals at
 * r13-0x5DA8 / -0x5DB4 / -0x5DB0 (= 0xFF) / -0x5D9E. */
void port_SysInit_Camera_Init(CPUState* ctx) {
    /* pool values for the view block */
    const f64 f2 = sc_lfs(ctx, F32_ZERO_7E40), f1 = sc_lfs(ctx, F32_ONE_7E3C), f0 = sc_lfs(ctx, F32_0_85);
    const u32 blk = G_GAME_VIEW;
    /* clear the commit flag, the mode block and the flag word */
    g_w32(ctx, CAM_COMMIT_PENDING, 0);
    g_w8(ctx, CAM_MODE_BLOCK, 0);
    g_w16(ctx, CAM_MODE_HALF, 0);
    g_w32(ctx, CAM_MODE_COUNTER, 0);
    g_w32(ctx, G_CAM_FLAGS, 0);
    /* view block floats: zero / one / 0.85 */
    sc_stfs(ctx, blk + 0x18, f2);
    sc_stfs(ctx, blk + 0x28, f2);
    sc_stfs(ctx, blk + 0x2C, f2);
    sc_stfs(ctx, blk + GAMEVIEW_CENTER_X, f2);
    sc_stfs(ctx, blk + GAMEVIEW_CENTER_Y, f2);
    sc_stfs(ctx, blk + GAMEVIEW_RECT, f2);
    sc_stfs(ctx, blk + 0x34, f2);
    sc_stfs(ctx, blk + 0x38, f2);
    sc_stfs(ctx, blk + 0x3C, f2);
    sc_stfs(ctx, blk + 0x40, f1);
    sc_stfs(ctx, blk + 0x44, f0);
    guest_call(ctx, PSO3_Stub_Nop_FX, blk);                   /* Stub_Nop_FX */
    /* the up vector (0, 1, 0) */
    const f64 z = sc_lfs(ctx, F32_ZERO_7E40), one = sc_lfs(ctx, F32_ONE_7E3C);
    sc_stfs(ctx, CAM_UP_VEC, z);
    sc_stfs(ctx, G_CAM_UP_VEC_Y, one);
    sc_stfs(ctx, G_CAM_UP_VEC_Z, z);
    /* the other camera globals */
    g_w32(ctx, SMALL_DATA(-0x5DB4), 0);
    g_w8(ctx, SMALL_DATA(-0x5DB0), 0xFF);
    g_w16(ctx, G_GAME_VIEW_SHIFTED, 0);
    ctx->gpr[3] = 0;
}

/* 0x8001FD68 PSO3_TCameraCtrl_SetModeSnap (54 instructions): r3 = mode. Store the mode byte, call
 * vtable slot 7 of that mode's camera object (table 0x80434AD8) and, with a camera block, copy the
 * object's eye / target floats (+0x3C..+0x50) both to the desired (+0x1A0..) and live (+0x178..)
 * slots. */
void port_TCameraCtrl_SetModeSnap(CPUState* ctx) {
    const u32 mode = ctx->gpr[3];
    const u32 obj = g_u32(ctx, K_CamObjTable + ((mode << 2) & 0x3FCu));
    /* set the mode, init that mode's camera object (vtable slot 7) */
    g_w8(ctx, CAM_MODE_BLOCK, mode);
    if (obj == 0) return;
    guest_call(ctx, g_u32(ctx, g_u32(ctx, obj + TOBJ_VTABLE) + VSLOT_7), obj);
    if (sc_cam(ctx) == 0) return;
    /* copy eye + target to the goals and to the live ones */
    for (u32 i = 0; i < 6; i++) {
        sc_copyf(ctx, sc_cam(ctx) + CAMCTRL_EYE_GOAL + 4 * i, obj + CAMOBJ_EYE + 4 * i);
        sc_copyf(ctx, sc_cam(ctx) + CAMCTRL_EYE + 4 * i, obj + CAMOBJ_EYE + 4 * i);
    }
}

/* TCameraCtrl fields (named in readability round 3). */
enum {
    CAMCTRL_CELL_YAW = 0x94,   /* s32[4]: camera yaw per local-player cell (mirror of CAMCTRL_YAW) */
};

/* 0x8001FF54 PSO3_TCameraCtrl_UpdateActiveCamera (136 instructions): r3 = camera block. Picks the
 * active camera object (table 0x80434AD8[mode + cell], cell = local player index in split screen
 * for modes 0 / 11), updates it through its vtable (slot 3 unless flag 0x800; slot 6 with 0 / 1 for
 * flags 0x2 / 0x80), copies the object's position, then commits the eye through the commit /
 * probe functions chosen by the object's flags (+0x38: 1 probe, 4 move to target and local player,
 * 8 approach), calls slot 11, and finally mirrors +0x194 to +0x94 outside split screen. */
void port_TCameraCtrl_UpdateActiveCamera(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 base = CAM_MODE_BLOCK;
    /* in modes 0 and 0xB with split screen, the active object is the local player's cell */
    u32 cell = 0;
    const u32 mode = g_u8(ctx, base);
    if (mode == 0 || mode == 0xB) {
        if (guest_call(ctx, PSO3_SplitScreen_IsActive_800C64F0) != 0)               /* SplitScreen_IsActive */
            cell = guest_call(ctx, PSO3_Battle_GetLocalPlayerIndexEx_800C66E0);             /* Battle_GetLocalPlayerIndexEx */
    }
    const u32 cam = g_u32(ctx, K_CamObjTable + ((g_u8(ctx, base) + cell) << 2));
    if (cam == 0) return;
    /* update through vtable slot 3 (not while flag 0x800) */
    if ((g_u32(ctx, base + CAMMODE_FLAGS) & CAMFLAG_800) == 0)
        guest_call(ctx, g_u32(ctx, g_u32(ctx, cam + TOBJ_VTABLE) + VSLOT_3), cam);
    u32 w = g_u32(ctx, base + CAMMODE_FLAGS);
    /* slot 6 with 0 / 1 for flags 0x2 / 0x80 */
    if ((w & CAMFLAG_2) != 0)
        guest_call(ctx, g_u32(ctx, g_u32(ctx, cam + TOBJ_VTABLE) + VSLOT_6), cam, 0);
    else if ((w & CAMFLAG_80) != 0)
        guest_call(ctx, g_u32(ctx, g_u32(ctx, cam + TOBJ_VTABLE) + VSLOT_6), cam, 1);
    /* copy the local player's position into the object */
    guest_call(ctx, PSO3_Obj_CopyLocalPlayerPosition, cam);                       /* Obj_CopyLocalPlayerPosition */
    /* decide whether to commit the eye straight from the target */
    bool commit_only = false;
    if (guest_call(ctx, PSO3_SplitScreen_IsActive_800C64F0) != 0) {
        w = g_u32(ctx, base + CAMMODE_FLAGS);
        if ((w & CAMFLAG_20) != 0 || (w & CAMFLAG_800) != 0) {
            if ((w & sc_slw(0x1000u, cell)) == 0) {
                commit_only = true;
                g_w32(ctx, base + CAMMODE_FLAGS, g_u32(ctx, base + CAMMODE_FLAGS) & sc_slw(0xFFFFEFFFu, cell));
            }
        }
    } else {
        w = g_u32(ctx, base + CAMMODE_FLAGS);
        if ((w & CAMFLAG_20) != 0 || (w & CAMFLAG_800) != 0) commit_only = true;
    }
    /* commit the eye (probing collision first when the object asks for it) */
    if (commit_only) {
        guest_call(ctx, PSO3_TCameraCtrl_CommitEyeFromTarget, self);                  /* TCameraCtrl_CommitEyeFromTarget */
    } else {
        if ((g_u32(ctx, cam + CAMOBJ_FLAGS) & CAMOBJ_F_PROBE) != 0) guest_call(ctx, PSO3_Collision_ProbeFromLocalPlayer, self, cam);
        const u32 cf = g_u32(ctx, cam + CAMOBJ_FLAGS);
        if ((cf & CAMOBJ_F_MOVE_LOCAL) != 0) guest_call(ctx, PSO3_TCameraCtrl_CommitEyeFromTargetAndLocal, self);
        else if ((cf & CAMOBJ_F_APPROACH) != 0) guest_call(ctx, PSO3_CameraCtrl_ApproachLocalPlayer, self);     /* ApproachLocalPlayer */
        else guest_call(ctx, PSO3_TCameraCtrl_CommitEyeFromTarget, self);
        if ((g_u32(ctx, cam + CAMOBJ_FLAGS) & CAMOBJ_F_PROBE) != 0) guest_call(ctx, PSO3_Collision_ProbeFromLocalPlayerAlt, self, cam);
        guest_call(ctx, PSO3_Nj_Sin_Thunk, self);                  /* Nj_Sin_Thunk */
    }
    /* projection: aspect / near / far for the projection angle */
    sc_setf(ctx, 1, sc_lfs(ctx, CAM_ASPECT));
    sc_setf(ctx, 2, sc_lfs(ctx, CAM_NEAR));
    sc_setf(ctx, 3, sc_lfs(ctx, CAM_FAR));
    guest_call(ctx, NJ_FN_SET_PROJECTION, g_u32(ctx, self + CAMCTRL_FOV));
    /* vtable slot 11 of the camera object */
    guest_call(ctx, g_u32(ctx, g_u32(ctx, cam + TOBJ_VTABLE) + VSLOT_11), cam);
    if (guest_call(ctx, PSO3_SplitScreen_IsActive_800C64F0) == 0) g_w32(ctx, self + CAMCTRL_CELL_YAW, g_u32(ctx, self + CAMCTRL_YAW));
}

/* 0x80020330 PSO3_TCameraCtrl_UpdateBasisVectors (49 instructions): r3 = camera block. Rotates a
 * constant forward vector (0x803E6D0C) by yaw (+0x194) and a constant side vector (0x803E6D18) by
 * pitch (+0x190) through a pushed matrix, storing the results at 0x80496590 / 0x8049659C
 * (Nj_CalcVectorCur(in, out)). */
void port_TCameraCtrl_UpdateBasisVectors(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x30);
    /* load the two unit vectors into the frame */
    for (u32 i = 0; i < 3; i++) {
        g_w32(ctx, sp + STK_FORWARD + 4 * i, g_u32(ctx, CAM_UNIT_X + 4 * i));
        g_w32(ctx, sp + STK_SIDE + 4 * i, g_u32(ctx, CAM_UNIT_Z + 4 * i));
    }
    guest_call(ctx, K_Nj_PushMatrixFrom, K_NjStackBase);
    /* forward vector turned by the yaw */
    guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, self + CAMCTRL_YAW));
    guest_call(ctx, PSO3_Nj_CalcVectorCur_80388018, sp + STK_FORWARD, G_CAMERA_BASIS);       /* Nj_CalcVectorCur */
    guest_call(ctx, K_Nj_PopMatrix);
    guest_call(ctx, K_Nj_PushMatrixFrom, K_NjStackBase);
    /* side vector turned by the pitch */
    guest_call(ctx, PSO3_Nj_RotateX_80387D2C, 0, g_u32(ctx, self + CAMCTRL_PITCH));  /* Nj_RotateX(0, pitch) */
    guest_call(ctx, PSO3_Nj_CalcVectorCur_80388018, sp + STK_SIDE, CAM_BASIS_SIDE);
    guest_call(ctx, K_Nj_PopMatrix);
    port_frame_leave(ctx, 0x30);
}

/* 0x800203F4 PSO3_TCameraCtrl_Update (144 instructions): the per-frame camera controller update.
 * r3 = controller (= camera block). Marks it active (+0x1C = 1), runs UpdateBgmAndCameraOwner,
 * CycleSpectatorTarget, UpdateActiveCamera and AdvanceModeFlagsAndResetView, runs the (result
 * ignored) IsInfOrNan checks on the eye / target floats, recomputes the normalised look direction
 * (eye-to-target plus offset) into 0x80496568.., and rebuilds the camera matrices (per cell in split
 * screen mode 5) before UpdateBasisVectors. */
void port_TCameraCtrl_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x30);
    const u32 out = CAM_LOOK_BLOCK;
    /* mark the controller active, run the per-frame sub-steps */
    g_w8(ctx, self + CAMCTRL_ACTIVE, 1);
    guest_call(ctx, PSO3_TCameraCtrl_UpdateBgmAndCameraOwner, self);                         /* UpdateBgmAndCameraOwner */
    guest_call(ctx, PSO3_TCameraCtrl_CycleSpectatorTarget, self);                         /* CycleSpectatorTarget */
    guest_call(ctx, PSO3_TCameraCtrl_UpdateActiveCamera, self);                         /* UpdateActiveCamera */
    guest_call(ctx, PSO3_TCameraCtrl_AdvanceModeFlagsAndResetView, self);                         /* AdvanceModeFlagsAndResetView */
    if (sc_cam(ctx) != 0) {
        /* the original's debug checks for infinite / NaN floats (results ignored) */
        /* the original's debug checks: three IsInfOrNan calls each in three groups of the eye and target */
        static const u32 group_a[3] = { CAMCTRL_EYE, CAMCTRL_EYE + VEC_Y, CAMCTRL_EYE + VEC_Z };
        static const u32 group_b[3] = { CAMCTRL_TARGET, CAMCTRL_TARGET + VEC_Y, CAMCTRL_TARGET + VEC_Z };
        for (int round = 0; round < 2; round++) {                  /* the eye is checked twice */
            for (int i = 0; i < 3; i++) {
                sc_setf(ctx, 1, sc_lfs(ctx, sc_cam(ctx) + group_a[i]));
                if (guest_call(ctx, PSO3_TCameraCtrl_IsInfOrNan, sc_cam(ctx)) != 0) break;   /* TCameraCtrl_IsInfOrNan(f1) */
            }
        }
        for (int i = 0; i < 3; i++) {
            sc_setf(ctx, 1, sc_lfs(ctx, sc_cam(ctx) + group_b[i]));
            if (guest_call(ctx, PSO3_TCameraCtrl_IsInfOrNan, sc_cam(ctx)) != 0) break;
        }
    }
    if (sc_cam(ctx) != 0) {
        /* look direction = normalise(eye -> target + look-at offset) */
        const u32 off = guest_call(ctx, PSO3_Object_GetAt68, self);     /* Object_GetAt68 */
        const u32 cam = sc_cam(ctx);
        sc_stfs(ctx, sp + STK_DIR, sc_fsubs(sc_fadds(sc_lfs(ctx, off + VEC_X), sc_lfs(ctx, cam + CAMCTRL_TARGET)), sc_lfs(ctx, cam + CAMCTRL_EYE)));
        sc_stfs(ctx, sp + STK_DIR + VEC_Y, sc_fsubs(sc_fadds(sc_lfs(ctx, off + VEC_Y), sc_lfs(ctx, cam + CAMCTRL_TARGET + VEC_Y)), sc_lfs(ctx, cam + CAMCTRL_EYE + VEC_Y)));
        sc_stfs(ctx, sp + STK_DIR + VEC_Z, sc_fsubs(sc_fadds(sc_lfs(ctx, off + VEC_Z), sc_lfs(ctx, cam + CAMCTRL_TARGET + VEC_Z)), sc_lfs(ctx, cam + CAMCTRL_EYE + VEC_Z)));
        sc_copyf(ctx, out + CAMLOOK_EYE, self + CAMCTRL_EYE);
        sc_copyf(ctx, out + CAMLOOK_EYE + VEC_Y, self + CAMCTRL_EYE + VEC_Y);
        sc_copyf(ctx, out + CAMLOOK_EYE + VEC_Z, self + CAMCTRL_EYE + VEC_Z);
        guest_call(ctx, PSO3_Nj_Vec3_LengthSq_80387384, sp + STK_DIR);                   /* Nj_Vec3_LengthSq */
        if (!(sc_lfs(ctx, F32_ZERO_7E40) == ctx->fpr[1]))
            guest_call(ctx, PSO3_Nj_Vec3_Normalize, sp + STK_DIR);               /* Nj_Vec3_Normalize */
        sc_copyf(ctx, out + CAMLOOK_DIR, sp + STK_DIR);
        sc_copyf(ctx, out + CAMLOOK_DIR + VEC_Y, sp + STK_DIR + VEC_Y);
        sc_copyf(ctx, out + CAMLOOK_DIR + VEC_Z, sp + STK_DIR + VEC_Z);
        guest_call(ctx, PSO3_Nj_Vec3_Length_8038725C, sp + STK_DIR);                   /* Nj_Vec3_Length */
    }
    /* view matrix: per cell in split screen, else the single one */
    if (guest_call(ctx, PSO3_SplitScreen_IsActive_800C64F0) != 0) {                    /* SplitScreen_IsActive */
        if (g_u8(ctx, CAM_MODE_BLOCK) == CAM_MODE_SPLIT_5) {
            const u32 cell = guest_call(ctx, PSO3_Battle_GetLocalPlayerIndexEx_800C66E0);
            guest_call(ctx, PSO3_Nj_InvertAndGetMatrix, out, out + CAMLOOK_CELL_MATRIX + cell * 0x30);   /* Nj_InvertAndGetMatrix */
            for (u32 i = 1; i < 4; i++)
                guest_call(ctx, PSO3_TCameraCtrl_CopyCameraState, out + CAMLOOK_CELL_MATRIX + i * 0x30, out + CAMLOOK_CELL_MATRIX);   /* CopyCameraState */
        } else {
            const u32 cell = guest_call(ctx, PSO3_Battle_GetLocalPlayerIndexEx_800C66E0);
            guest_call(ctx, PSO3_Nj_InvertAndGetMatrix, out, out + CAMLOOK_CELL_MATRIX + cell * 0x30);
        }
    } else {
        guest_call(ctx, PSO3_Nj_InvertAndGetMatrix, out, out + CAMLOOK_VIEW_MATRIX);
    }
    /* finally the basis vectors */
    guest_call(ctx, PSO3_TCameraCtrl_UpdateBasisVectors, self);                         /* UpdateBasisVectors */
    port_frame_leave(ctx, 0x30);
}

/* 0x800207BC PSO3_TCameraCtrl_Ctor (148 instructions): r3 = memory, r4 = parent (passed through to
 * TObject_Ctor). Sets the vtable (0x80434B50), the global camera pointer (r13-0x5DB8), clears every
 * eye / target / view float and the per-cell blocks (4 cells), then calls the 15 camera-object
 * constructors listed at 0x80434B14 and stores each result in the object table 0x80434AD8[n++]
 * (counter at 0x804965AC); finally clears the mode byte, the per-cell vectors and 0x80496568. */
void port_TCameraCtrl_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, ctx->gpr[4]);            /* TObject_Ctor(this, parent) */
    g_w32(ctx, self + TOBJ_VTABLE, CAMVT_CTRL);
    /* start from zero for every float below */
    const f64 zero = sc_lfs(ctx, F32_ZERO_7E40);
    g_w32(ctx, self + 0, g_u32(ctx, G_VTBL_PTR_TCAMERACTRL));
    g_w8(ctx, self + CAMCTRL_ACTIVE, 0);
    /* publish this controller as the global camera */
    g_w32(ctx, G_GAME_CAMERA_OBJ, self);
    g_w32(ctx, self + CAMCTRL_FOV, 0x3555u);
    /* clear the four per-cell blocks */
    g_w32(ctx, self + 0x90, 0);
    g_w32(ctx, self + CAMB_HIT_FLAG, 0);
    sc_stfs(ctx, self + CAMB_PROBE_TARGET, zero); sc_stfs(ctx, self + CAMB_PROBE_TARGET + VEC_Y, zero); sc_stfs(ctx, self + CAMB_PROBE_TARGET + VEC_Z, zero);
    for (u32 i = 0; i < 4; i++) {
        g_w32(ctx, self + CAMCTRL_CELL_YAW + 4 * i, 0);
        sc_stfs(ctx, self + 0xA4 + 12 * i, zero); sc_stfs(ctx, self + 0xA8 + 12 * i, zero);
        sc_stfs(ctx, self + 0xAC + 12 * i, zero);
        sc_stfs(ctx, self + CAMB_CELL_PROBE_TARGET + 12 * i, zero); sc_stfs(ctx, self + CAMB_CELL_PROBE_TARGET + VEC_Y + 12 * i, zero);
        sc_stfs(ctx, self + CAMB_CELL_PROBE_TARGET + VEC_Z + 12 * i, zero);
        g_w32(ctx, self + CAMB_CELL_HIT_FLAGS + 4 * i, 0);
    }
    /* eye, eye goal, target, target goal: all zero */
    static const u32 float_offs[] = { CAMCTRL_EYE, CAMCTRL_EYE + VEC_Y, CAMCTRL_EYE + VEC_Z, CAMCTRL_EYE_GOAL, CAMCTRL_EYE_GOAL + VEC_Y,
                                      CAMCTRL_EYE_GOAL + VEC_Z, CAMCTRL_TARGET, CAMCTRL_TARGET + VEC_Y, CAMCTRL_TARGET + VEC_Z,
                                      CAMCTRL_TARGET_GOAL, CAMCTRL_TARGET_GOAL + VEC_Y, CAMCTRL_TARGET_GOAL + VEC_Z };
    for (u32 i = 0; i < sizeof float_offs / sizeof float_offs[0]; i++) sc_stfs(ctx, self + float_offs[i], zero);
    g_w32(ctx, self + CAMCTRL_PITCH, 0); g_w32(ctx, self + CAMCTRL_YAW, 0); g_w32(ctx, self + CAMCTRL_ROLL, 0);
    g_w32(ctx, self + 0x1C0, 0);
    sc_stfs(ctx, self + CAMCTRL_EYE_RATE, zero); sc_stfs(ctx, self + CAMCTRL_TARGET_RATE, zero);
    g_w32(ctx, self + 0x8C, 0);
    sc_stfs(ctx, self + 0x68, zero); sc_stfs(ctx, self + 0x6C, zero); sc_stfs(ctx, self + 0x70, zero);
    g_w32(ctx, self + CAMCTRL_BASE_MODE, 0); g_w32(ctx, self + 0x24, 0); g_w32(ctx, self + 0x28, 0);
    sc_stfs(ctx, self + 0x2C, zero); sc_stfs(ctx, self + 0x30, zero);
    g_w32(ctx, self + 0x34, 0);
    g_w16(ctx, self + 0x64, 0);
    for (u32 off = 0x38; off <= 0x5C; off += 4) sc_stfs(ctx, self + off, zero);
    sc_stfs(ctx, self + 0x74, zero); sc_stfs(ctx, self + 0x78, zero); sc_stfs(ctx, self + 0x7C, zero);
    sc_stfs(ctx, self + 0x80, zero);
    /* build the 15 camera objects and register them in G_CAM_OBJ_TABLE */
    ctx->gpr[3] = G_OS_LIS_LEFTOVER;                                  /* what r3 holds at the first call */
    for (u32 i = 0; i < 15; i++) {
        const u32 obj = guest_call(ctx, g_u32(ctx, CAM_CTOR_TABLE + 4 * i));   /* camera-object constructor */
        const u32 n = g_u32(ctx, CAM_MODE_COUNTER);
        g_w32(ctx, CAM_MODE_COUNTER, n + 1);
        g_w32(ctx, G_CAM_OBJ_TABLE + n * 4, obj);
    }
    /* mode 0, then clear the per-cell eye / target vectors */
    g_w8(ctx, CAM_MODE_BLOCK, 0);
    for (u32 i = 0; i < 4; i++) {
        sc_stfs(ctx, self + CAMCTRL_CELL_EYE + 12 * i, zero); sc_stfs(ctx, self + CAMCTRL_CELL_EYE + VEC_Y + 12 * i, zero);
        sc_stfs(ctx, self + CAMCTRL_CELL_EYE + VEC_Z + 12 * i, zero);
        sc_stfs(ctx, self + CAMCTRL_CELL_TARGET + 12 * i, zero); sc_stfs(ctx, self + CAMCTRL_CELL_TARGET + VEC_Y + 12 * i, zero);
        sc_stfs(ctx, self + CAMCTRL_CELL_TARGET + VEC_Z + 12 * i, zero);
    }
    /* the output block: five zeros, then -1.0 at +0x14 (CAMLOOK_DIR + VEC_Z) */
    const f64 one_ish = sc_lfs(ctx, F32_MINUS_1);
    for (u32 i = 0; i < 5; i++) sc_stfs(ctx, CAM_LOOK_BLOCK + 4 * i, zero);
    sc_stfs(ctx, CAM_LOOK_BLOCK + CAMLOOK_DIR + VEC_Z, one_ish);
    ctx->gpr[3] = self;
}

/* 0x8002221C PSO3_TCameraShake_CreateWithAllocE (14 instructions): Heap_Alloc(0x6C) + CreateDefaultAlt4. */
void port_TCameraShake_CreateWithAllocE(CPUState* ctx) { sc_alloc_and_construct(ctx, 0x6C, PSO3_TCameraShake_CreateDefaultAlt4); }

/* 0x80022368 PSO3_TCameraShake_CreateDefaultAlt4 (19 instructions): TCameraShake_Ctor(this), vtable
 * 0x80434C10, mode word +0x38 = 4, r13-0x5D88 = 0. r3 = memory; returns it. */
void port_TCameraShake_CreateDefaultAlt4(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, PSO3_TCameraShake_Ctor, self);
    /* this class's vtable */
    g_w32(ctx, self + TOBJ_VTABLE, CAMVT_ALT4);
    g_w32(ctx, self + CAMOBJ_FLAGS, 4);
    g_w32(ctx, G_CAMERA_LIGHT_ACTIVE, 0);
    ctx->gpr[3] = self;
}

/* 0x800223B4 PSO3_TCameraShake_CreateWithAllocD (14 instructions): Heap_Alloc(0x70) + CreateDefaultAlt3. */
void port_TCameraShake_CreateWithAllocD(CPUState* ctx) { sc_alloc_and_construct(ctx, 0x70, PSO3_TCameraShake_CreateDefaultAlt3); }

/* 0x8002255C PSO3_TCameraShake_CreateDefaultAlt3 (19 instructions): TCameraShake_Ctor(this), vtable
 * 0x80434C40, +0x6C = a float constant, +0x38 = 0. r3 = memory; returns it. */
void port_TCameraShake_CreateDefaultAlt3(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, PSO3_TCameraShake_Ctor, self);
    /* this class's vtable */
    g_w32(ctx, self + TOBJ_VTABLE, CAMVT_ALT3);
    sc_stfs(ctx, self + 0x6C, sc_lfs(ctx, F32_10_7DB4));
    g_w32(ctx, self + CAMOBJ_FLAGS, 0);
    ctx->gpr[3] = self;
}

/* 0x80022B24 PSO3_TCameraShake_CreateWithAllocC (14 instructions): Heap_Alloc(0xA4) + CreateDefault. */
void port_TCameraShake_CreateWithAllocC(CPUState* ctx) { sc_alloc_and_construct(ctx, 0xA4, PSO3_TCameraShake_CreateDefault); }

/* 0x80022EBC PSO3_TCameraShake_CreateDefault (36 instructions): TCameraShake_Ctor(this), vtable
 * 0x80434C70 and the extended shake fields (+0x6C..+0x80, +0x84..+0x94, +0x98..+0xA0); clears
 * r13-0x5D7C / -0x5D80. r3 = memory; returns it. */
void port_TCameraShake_CreateDefault(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, PSO3_TCameraShake_Ctor, self);
    const f64 k = sc_lfs(ctx, F32_ZERO_7D98);
    /* this class's vtable */
    g_w32(ctx, self + TOBJ_VTABLE, CAMVT_DEFAULT);
    g_w32(ctx, self + CAMOBJ_FLAGS, 0);
    g_w32(ctx, G_CAMERA_SPLINE_FOV_DEFAULT, 0);
    g_w32(ctx, G_CAMERA_TARGETED_TARGET, 0);
    g_w8(ctx, self + 0x99, 0);
    g_w8(ctx, self + 0x98, 0);
    g_w16(ctx, self + 0x9A, 0);
    sc_stfs(ctx, self + 0x9C, k); sc_stfs(ctx, self + 0xA0, k);
    for (u32 off = 0x6C; off <= 0x80; off += 4) sc_stfs(ctx, self + off, k);
    for (u32 off = 0x84; off <= 0x94; off += 4) g_w32(ctx, self + off, 0);
    ctx->gpr[3] = self;
}

/* 0x800230AC PSO3_TCameraShake_CreateWithAllocB (14 instructions): Heap_Alloc(0x6C) + CreateDefaultAlt5. */
void port_TCameraShake_CreateWithAllocB(CPUState* ctx) { sc_alloc_and_construct(ctx, 0x6C, PSO3_TCameraShake_CreateDefaultAlt5); }

/* 0x800231CC PSO3_TCameraShake_CreateDefaultAlt5 (17 instructions): TCameraShake_Ctor(this), vtable
 * 0x80434E80, +0x38 = 4. r3 = memory; returns it. */
void port_TCameraShake_CreateDefaultAlt5(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, PSO3_TCameraShake_Ctor, self);
    /* this class's vtable */
    g_w32(ctx, self + TOBJ_VTABLE, CAMVT_ALT5);
    g_w32(ctx, self + CAMOBJ_FLAGS, 4);
    ctx->gpr[3] = self;
}

/* 0x80023210 PSO3_TCameraShake_CreateWithAllocA (14 instructions): Heap_Alloc(0x70) + CreateDefaultAlt2. */
void port_TCameraShake_CreateWithAllocA(CPUState* ctx) { sc_alloc_and_construct(ctx, 0x70, PSO3_TCameraShake_CreateDefaultAlt2); }

/* 0x80023584 PSO3_TCameraShake_CreateDefaultAlt2 (19 instructions): TCameraShake_Ctor(this), vtable
 * 0x80434EB0, +0x6C = a float constant, +0x38 = 0. r3 = memory; returns it. */
void port_TCameraShake_CreateDefaultAlt2(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, PSO3_TCameraShake_Ctor, self);
    /* this class's vtable */
    g_w32(ctx, self + TOBJ_VTABLE, CAMVT_ALT2);
    sc_stfs(ctx, self + 0x6C, sc_lfs(ctx, F32_20_7D7C));
    g_w32(ctx, self + CAMOBJ_FLAGS, 0);
    ctx->gpr[3] = self;
}

/* 0x800236B4 PSO3_TFollowCamera_ApplyCameraOverride (42 instructions): r3 = follow camera. When the
 * override byte at r13-0x5D78 is non-zero: +0x38 = 0, +0x3C = the default offset vector (0x80434EF8),
 * and the look-at (+0x48): bit 2 of the override byte = the position of player slot (u16 at
 * r13-0x7FC0) with y raised by a constant, else the default vector 0x80434F04. Returns 1 when
 * applied, 0 otherwise. */
void port_TFollowCamera_ApplyCameraOverride(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (g_u8(ctx, SDA_CAM_OVERRIDE) == 0) { ctx->gpr[3] = 0; return; }
    /* no behaviour flags, a default eye offset */
    g_w32(ctx, self + CAMOBJ_FLAGS, 0);
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + CAMOBJ_EYE, FOLLOW_OVERRIDE_EYE);           /* Vec3_Copy */
    /* look at the chosen player (y lifted), else at the default point */
    if ((g_u8(ctx, SDA_CAM_OVERRIDE) & 2u) != 0) {
        const u32 player = guest_call(ctx, K_TObjPlayer_GetBySlot, g_u16(ctx, SDA_CAM_OVERRIDE_SLOT));
        if (player != 0) {
            const f64 k = sc_lfs(ctx, FOLLOW_LOOK_HEIGHT);
            sc_copyf(ctx, self + CAMOBJ_AT, player + PLAYER_POS);
            sc_stfs(ctx, self + CAMOBJ_AT + VEC_Y, sc_fadds(k, sc_lfs(ctx, player + PLAYER_POS + VEC_Y)));
            sc_copyf(ctx, self + CAMOBJ_AT + VEC_Z, player + PLAYER_POS + VEC_Z);
        }
    } else {
        guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + CAMOBJ_AT, FOLLOW_OVERRIDE_AT);
    }
    ctx->gpr[3] = 1;
}

/* 0x800237DC PSO3_TFollowCamera_IsMouseLookHeld (16 instructions): 0 in split screen, else bit 17 of
 * word +8 of peripheral record 0x12 (Nj_GetPeripheral). */
void port_TFollowCamera_IsMouseLookHeld(CPUState* ctx) {
    if (guest_call(ctx, PSO3_SplitScreen_IsActive_800C64F0) != 0) { ctx->gpr[3] = 0; return; }   /* SplitScreen_IsActive */
    /* the peripheral record: bit 17 of word +8 is the mouse-look button */
    const u32 rec = guest_call(ctx, PSO3_Nj_GetPeripheral_8038D318, 0x12);
    ctx->gpr[3] = (g_u32(ctx, rec + 8) >> 17) & 1u;
}

/* 0x80023FC8 PSO3_TFollowCamera_UpdateAutoFollowYaw (160 instructions): r3 = follow camera. The
 * auto-follow state machine (+0xF8: 0 idle, 1 follow, 2 settle): "near" = the squared distance to the
 * follow target below a pool constant. State 0 waits for near (-> 1) or for +0xF4 to pass 250 (-> 2);
 * state 1 turns the yaw (+0x30) toward the target yaw (Angle_StepTowardIfFar, step 0x16C / 5 / 2) and falls
 * back to 0 when no longer near; state 2 snaps the yaw behind the target's yaw. */
void port_TFollowCamera_UpdateAutoFollowYaw(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x30);
    do {
        /* q = the followed object's previous position, pos = its current one */
        const u32 q = guest_call(ctx, PSO3_Object_GetAt44C, g_u32(ctx, self + FOLLOWCAM_TARGET));          /* Object_GetAt44C */
        const u32 pos = guest_call(ctx, PSO3_TObjFieldBase_GetPosPtr, g_u32(ctx, self + FOLLOWCAM_TARGET));        /* GetPosPtr */
        if (q == 0 || pos == 0) break;
        /* dir = pos - q; its squared length against FOLLOW_NEAR_DIST_SQ decides near / far */
        sc_stfs(ctx, sp + STK_DIR, sc_fsubs(sc_lfs(ctx, pos + VEC_X), sc_lfs(ctx, q + VEC_X)));
        sc_stfs(ctx, sp + STK_DIR + VEC_Y, sc_fsubs(sc_lfs(ctx, pos + VEC_Y), sc_lfs(ctx, q + VEC_Y)));
        sc_stfs(ctx, sp + STK_DIR + VEC_Z, sc_fsubs(sc_lfs(ctx, pos + VEC_Z), sc_lfs(ctx, q + VEC_Z)));
        guest_call(ctx, PSO3_Nj_Vec3_LengthSq_80387384, sp + STK_DIR);                                         /* Nj_Vec3_LengthSq */
        const u32 far_ = (ctx->fpr[1] < sc_lfs(ctx, FOLLOW_NEAR_DIST_SQ)) ? 0u : 1u;          /* r31 */
        const s32 state = g_s32(ctx, self + FOLLOWCAM_AUTO_STATE);
        /* state 0 idle: wait until the target moves away (-> 1) or the idle timer passes 250 (-> 2) */
        if (state == 0) {
            if (far_ != 0) g_w32(ctx, self + FOLLOWCAM_AUTO_STATE, 1);
            const u32 target = g_u32(ctx, self + FOLLOWCAM_TARGET);
            const u32 w = g_u32(ctx, target + PLAYER_FLAGS);
            if ((w & 0x100000u) != 0 || (w & 0x20u) != 0 || g_s16(ctx, target + PLAYER_ACTION) == 8)
                g_w32(ctx, self + FOLLOWCAM_IDLE_TIMER, 0);
            if (g_s32(ctx, self + FOLLOWCAM_IDLE_TIMER) > FOLLOW_IDLE_FRAMES) g_w32(ctx, self + FOLLOWCAM_AUTO_STATE, 2);
        } else if (state == 1) {
            /* state 1 follow: turn the yaw toward the target's yaw, back to 0 when near again */
            g_w32(ctx, self + FOLLOWCAM_IDLE_TIMER, 0);
            const u32 w = g_u32(ctx, self + FOLLOWCAM_FLAGS);
            if ((w & FOLLOWCAM_F_OBSTRUCTED) != 0) {
                if ((w & FOLLOWCAM_F_CLOSE) != 0) {
                    sc_copyf(ctx, self + FOLLOWCAM_SPEED, FOLLOW_SPEED_TURN);
                    const u32 y = guest_call(ctx, PSO3_TFollowCamera_GetTargetYaw, self);                 /* GetTargetYaw */
                    g_w32(ctx, self + FOLLOWCAM_YAW, guest_call(ctx, PSO3_Angle_StepTowardIfFar, g_u32(ctx, self + FOLLOWCAM_YAW), y, 0x16C));
                } else {
                    sc_copyf(ctx, self + FOLLOWCAM_SPEED, FOLLOW_SPEED_BEHIND);
                    const u32 yaw = g_u32(ctx, g_u32(ctx, self + FOLLOWCAM_TARGET) + PLAYER_YAW);
                    guest_call(ctx, g_u32(ctx, g_u32(ctx, self + TOBJ_VTABLE) + VSLOT_14), self, yaw + HALF_TURN);
                    g_w32(ctx, self + FOLLOWCAM_YAW, g_u32(ctx, g_u32(ctx, self + FOLLOWCAM_TARGET) + PLAYER_YAW) + HALF_TURN);
                }
            } else {
                const u32 step = ((w & FOLLOWCAM_F_FAR) != 0) ? 2u : 5u;
                u32 skip = 0;
                const u32 rec = g_u32(ctx, g_u32(ctx, self + FOLLOWCAM_TARGET) + PLAYER_CURSOR);
                if (rec != 0 && g_u16(ctx, rec + CURSOR_TALK_ID) != 0xFFFFu &&
                    sc_lfs(ctx, rec + CURSOR_TALK_DIST_SQ) <= sc_lfs(ctx, FOLLOW_ANIM_DIST_SQ))
                    skip = 1;
                if (skip == 0) {
                    const u32 y = guest_call(ctx, PSO3_TFollowCamera_GetTargetYaw, self);
                    g_w32(ctx, self + FOLLOWCAM_YAW, guest_call(ctx, PSO3_Angle_StepTowardIfFar, g_u32(ctx, self + FOLLOWCAM_YAW), y, step));
                }
            }
            if (far_ == 0) g_w32(ctx, self + FOLLOWCAM_AUTO_STATE, 0);
        } else if (state == 2) {
            /* state 2 settle: snap behind the target, then follow again once it moves away */
            const u32 yaw = g_u32(ctx, g_u32(ctx, self + FOLLOWCAM_TARGET) + PLAYER_YAW);
            guest_call(ctx, g_u32(ctx, g_u32(ctx, self + TOBJ_VTABLE) + VSLOT_14), self, yaw + HALF_TURN);
            const u32 y = guest_call(ctx, PSO3_TFollowCamera_GetTargetYaw, self);
            g_w32(ctx, self + FOLLOWCAM_YAW, guest_call(ctx, PSO3_Angle_StepTowardIfFar, g_u32(ctx, self + FOLLOWCAM_YAW), y, 3));
            if (far_ != 0) {
                g_w32(ctx, self + FOLLOWCAM_AUTO_STATE, 1);
                g_w32(ctx, self + FOLLOWCAM_IDLE_TIMER, 0);
            }
        }
    } while (0);
    port_frame_leave(ctx, 0x30);
}

/* 0x80024250 PSO3_TFollowCamera_UpdateEyePosition (37 instructions): r3 = follow camera. Rotates the
 * offset at +0xDC about Y by the camera yaw (+0x30) through a pushed matrix and sets eye (+0x3C) =
 * the follow target's (+0x1C) position (+0x38..) + the rotated offset. */
void port_TFollowCamera_UpdateEyePosition(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    /* rotate the eye offset about Y by the camera yaw */
    guest_call(ctx, K_Nj_PushMatrixFrom, K_NjStackBase);
    guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, self + FOLLOWCAM_YAW));
    guest_call(ctx, K_Nj_CalcPoint, 0, self + FOLLOWCAM_EYE_OFFSET, sp + STK_OFFSET);
    guest_call(ctx, PSO3_Nj_PopMatrixN_80387EE0, 1);                                    /* Nj_PopMatrixN(1) */
    /* eye = the target's position + the rotated offset */
    sc_stfs(ctx, self + CAMOBJ_EYE, sc_fadds(sc_lfs(ctx, g_u32(ctx, self + FOLLOWCAM_TARGET) + PLAYER_POS), sc_lfs(ctx, sp + STK_OFFSET)));
    sc_stfs(ctx, self + CAMOBJ_EYE + VEC_Y, sc_fadds(sc_lfs(ctx, g_u32(ctx, self + FOLLOWCAM_TARGET) + PLAYER_POS + VEC_Y), sc_lfs(ctx, sp + STK_OFFSET + VEC_Y)));
    sc_stfs(ctx, self + CAMOBJ_EYE + VEC_Z, sc_fadds(sc_lfs(ctx, g_u32(ctx, self + FOLLOWCAM_TARGET) + PLAYER_POS + VEC_Z), sc_lfs(ctx, sp + STK_OFFSET + VEC_Z)));
    port_frame_leave(ctx, 0x20);
}

/* 0x800242E4 PSO3_TFollowCamera_ResetBehindPlayer (51 instructions): r3 = follow camera. Unless flag
 * 8 of +0xFC is set: call vtable slot 14 (+0x38) with the target's yaw + 0x8000, set the offset
 * vector +0xE8 and the default eye offset +0xDC (from 0x80434EE0), halving-style scaling of +0xE4 /
 * +0xE0 in split screen mode 2. Always clears flag 8 of +0xFC. */
void port_TFollowCamera_ResetBehindPlayer(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if ((g_u32(ctx, self + FOLLOWCAM_FLAGS) & FOLLOWCAM_F_KEEP) == 0) {
        const u32 yaw = g_u32(ctx, g_u32(ctx, self + FOLLOWCAM_TARGET) + PLAYER_YAW);
        /* set the yaw behind the target (vtable slot 14) */
        guest_call(ctx, g_u32(ctx, g_u32(ctx, self + TOBJ_VTABLE) + VSLOT_14), self, yaw + HALF_TURN);
        /* default look-at offset and eye offset */
        sc_copyf(ctx, self + FOLLOWCAM_AT_OFFSET, F32_ZERO_7D64);
        sc_copyf(ctx, self + FOLLOWCAM_AT_OFFSET + VEC_Y, FOLLOW_LOOK_HEIGHT);
        sc_copyf(ctx, self + FOLLOWCAM_AT_OFFSET + VEC_Z, FOLLOW_AT_OFFSET_Z);
        sc_copyf(ctx, self + FOLLOWCAM_EYE_OFFSET, FOLLOW_DEFAULT_EYE_OFFSET);
        sc_copyf(ctx, self + FOLLOWCAM_EYE_OFFSET + VEC_Y, FOLLOW_DEFAULT_EYE_OFFSET_Y);
        sc_copyf(ctx, self + FOLLOWCAM_EYE_OFFSET + VEC_Z, FOLLOW_DEFAULT_EYE_OFFSET_Z);
        /* split screen mode 2: scale the eye offset y / z */
        if (guest_call(ctx, PSO3_SplitScreen_IsActive_800C64F0) != 0 && guest_call(ctx, PSO3_GetGlobal5DA4_8001E1CC) == 2) {
            sc_stfs(ctx, self + FOLLOWCAM_EYE_OFFSET + VEC_Z, sc_fmuls(sc_lfs(ctx, self + FOLLOWCAM_EYE_OFFSET + VEC_Z), sc_lfs(ctx, F32_1_4)));
            sc_stfs(ctx, self + FOLLOWCAM_EYE_OFFSET + VEC_Y, sc_fmuls(sc_lfs(ctx, self + FOLLOWCAM_EYE_OFFSET + VEC_Y), sc_lfs(ctx, F32_0_9)));
        }
    }
    /* the reset is done either way */
    g_w32(ctx, self + FOLLOWCAM_FLAGS, g_u32(ctx, self + FOLLOWCAM_FLAGS) & ~FOLLOWCAM_F_KEEP);
}

/* 0x800243B0 PSO3_TFollowCamera_UpdateModeFlags (88 instructions): r3 = follow camera. Sets mode +0x38
 * = 5 and the speed float +0x58 (a constant for split mode 2, else another); flag 4 of +0xFC =
 * (XZ distance squared from the camera eye to the target (+0x184) >= a constant). Then runs the
 * ProbeLineOfSight(this): on a hit flag 1 is set (and flag 0x10 when the XZ distance of the eye to
 * the follow target is not above a constant), else flags 1 and 0x10 are cleared. Finally calls
 * vtable slot 13 (+0x34). */
void port_TFollowCamera_UpdateModeFlags(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    g_w32(ctx, self + CAMOBJ_FLAGS, 5);
    /* speed for split mode 2 or the normal one */
    if (guest_call(ctx, PSO3_GetGlobal5DA4_8001E1CC) == 2) sc_copyf(ctx, self + FOLLOWCAM_SPEED, FOLLOW_SPEED_SPLIT2);
    else sc_copyf(ctx, self + FOLLOWCAM_SPEED, FOLLOW_SPEED_BEHIND);
    /* the eye of this player's cell (split screen) or the live eye */
    u32 eye;
    if (guest_call(ctx, PSO3_SplitScreen_IsActive_800C64F0) != 0) {
        const s32 cell = (s32)guest_call(ctx, PSO3_Global_GetSignedHalf5da0);
        eye = sc_cam(ctx) + (u32)(cell * 0xC) + CAMCTRL_CELL_EYE;
    } else {
        eye = sc_cam(ctx) + CAMCTRL_EYE;
    }
    /* flag FAR = the eye is far from the camera target in XZ */
    guest_call(ctx, PSO3_Vec3_DistXZSq_8009F360, sc_cam(ctx) + CAMCTRL_TARGET, eye);              /* Vec3_DistXZSq */
    if (ctx->fpr[1] >= sc_lfs(ctx, FOLLOW_FAR_DIST_SQ))
        g_w32(ctx, self + FOLLOWCAM_FLAGS, g_u32(ctx, self + FOLLOWCAM_FLAGS) | FOLLOWCAM_F_FAR);
    else
        g_w32(ctx, self + FOLLOWCAM_FLAGS, g_u32(ctx, self + FOLLOWCAM_FLAGS) & ~FOLLOWCAM_F_FAR);
    /* line of sight: blocked sets OBSTRUCTED (and CLOSE when the eye is near the player), clear otherwise */
    if (guest_call(ctx, PSO3_Collision_ProbeLineOfSight, self) != 0) {                      /* Collision_ProbeLineOfSight */
        u32 e2;
        if (guest_call(ctx, PSO3_SplitScreen_IsActive_800C64F0) != 0) {
            const s32 cell = (s32)guest_call(ctx, PSO3_Global_GetSignedHalf5da0);
            e2 = sc_cam(ctx) + (u32)(cell * 0xC) + CAMCTRL_CELL_EYE;
        } else {
            e2 = sc_cam(ctx) + CAMCTRL_EYE;
        }
        guest_call(ctx, PSO3_Vec3_DistXZSq_8009F360, e2, g_u32(ctx, self + FOLLOWCAM_TARGET) + PLAYER_POS);
        if (ctx->fpr[1] > sc_lfs(ctx, FOLLOW_CLOSE_DIST_SQ)) {
            g_w32(ctx, self + FOLLOWCAM_FLAGS, g_u32(ctx, self + FOLLOWCAM_FLAGS) | FOLLOWCAM_F_OBSTRUCTED);
        } else {
            g_w32(ctx, self + FOLLOWCAM_FLAGS, g_u32(ctx, self + FOLLOWCAM_FLAGS) | FOLLOWCAM_F_OBSTRUCTED);
            g_w32(ctx, self + FOLLOWCAM_FLAGS, g_u32(ctx, self + FOLLOWCAM_FLAGS) | FOLLOWCAM_F_CLOSE);
        }
    } else {
        g_w32(ctx, self + FOLLOWCAM_FLAGS, g_u32(ctx, self + FOLLOWCAM_FLAGS) & ~FOLLOWCAM_F_OBSTRUCTED);
        g_w32(ctx, self + FOLLOWCAM_FLAGS, g_u32(ctx, self + FOLLOWCAM_FLAGS) & ~FOLLOWCAM_F_CLOSE);
    }
    /* vtable slot 13 */
    guest_call(ctx, g_u32(ctx, g_u32(ctx, self + TOBJ_VTABLE) + VSLOT_13), self);
}

/* 0x80024740 PSO3_TFollowCamera_ResetToSceneDefault (144 instructions): r3 = follow camera. With a
 * player in slot (r13-0x5BB8) the camera is put behind the player (yaw + 0x8000, offset vector
 * rotated by it, look-at = player position + constants); otherwise the per-scene defaults are
 * copied from the scene's camera record (pointer at 0x80579F48; scene 0, 0xF or 0x12: eye, look-at,
 * a word at +0x54 and two floats to 0x803849CC). Finally Stub_Nop_CC(0x80496568, +0x54) and
 * 0x80384870(eye). */
void port_TFollowCamera_ResetToSceneDefault(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    /* the offset vector (0, 0, 45.42) in the frame */
    for (u32 i = 0; i < 3; i++) g_w32(ctx, sp + STK_OFFSET + 4 * i, g_u32(ctx, FOLLOW_BEHIND_OFFSET + 4 * i));
    const u32 player = guest_call(ctx, K_TObjPlayer_GetBySlot, g_u32(ctx, G_GAME_HUD_SEAT));
    const u32 scene = guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0);                     /* Scene_GetCurrentSub */
    const u32 rec_ptr = SCENE_CAM_RECORDS;
    /* a player to follow: sit behind them */
    if (player != 0) {
        /* yaw behind the player, offset rotated by it */
        g_w32(ctx, self + FOLLOWCAM_YAW, g_u32(ctx, player + PLAYER_YAW) + HALF_TURN);
        guest_call(ctx, K_Nj_PushMatrixFrom, K_NjStackBase);
        guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, self + FOLLOWCAM_YAW));
        guest_call(ctx, K_Nj_CalcPoint, 0, sp + STK_OFFSET, sp + STK_OFFSET);
        guest_call(ctx, PSO3_Nj_PopMatrixN_80387EE0, 1);
        /* look-at = the player's position raised by 19.8 + 25.43; eye = look-at + rotated offset */
        sc_copyf(ctx, self + CAMOBJ_AT, player + PLAYER_POS);
        const f64 f1 = sc_lfs(ctx, FOLLOW_LOOK_HEIGHT), f2 = sc_lfs(ctx, F32_25_43);
        sc_stfs(ctx, self + CAMOBJ_AT + VEC_Y, sc_fadds(f2, sc_fadds(f1, sc_lfs(ctx, player + PLAYER_POS + VEC_Y))));
        sc_copyf(ctx, self + CAMOBJ_AT + VEC_Z, player + PLAYER_POS + VEC_Z);
        sc_stfs(ctx, self + CAMOBJ_EYE, sc_fadds(sc_lfs(ctx, self + CAMOBJ_AT), sc_lfs(ctx, sp + STK_OFFSET)));
        sc_stfs(ctx, self + CAMOBJ_EYE + VEC_Y, sc_fadds(sc_lfs(ctx, self + CAMOBJ_AT + VEC_Y), sc_lfs(ctx, sp + STK_OFFSET + VEC_Y)));
        sc_stfs(ctx, self + CAMOBJ_EYE + VEC_Z, sc_fadds(sc_lfs(ctx, self + CAMOBJ_AT + VEC_Z), sc_lfs(ctx, sp + STK_OFFSET + VEC_Z)));
    } else {
        /* no player: copy the scene's camera defaults (scenes 0, 0xF, 0x12) */
        u32 base = 0, wordoff = 0, floatoff = 0;
        bool have = true;
        if (scene == 0) { base = 0x00; wordoff = 0x18; floatoff = 0x1C; }
        else if (scene == 0xF) { base = 0x24; wordoff = 0x3C; floatoff = 0x40; }
        else if (scene == 0x12) { base = 0x48; wordoff = 0x60; floatoff = 0x64; }
        else have = false;
        if (have) {
            const u32 p = g_u32(ctx, rec_ptr);
            guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + CAMOBJ_EYE, g_u32(ctx, rec_ptr) + base);       /* Vec3_Copy */
            guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + CAMOBJ_AT, g_u32(ctx, rec_ptr) + base + 0xC);
            (void)p;
            g_w32(ctx, self + FOLLOWCAM_ANGLE, g_u32(ctx, g_u32(ctx, rec_ptr) + wordoff));
            const u32 q = g_u32(ctx, rec_ptr);
            sc_setf(ctx, 1, sc_lfs(ctx, q + floatoff));
            sc_setf(ctx, 2, sc_lfs(ctx, q + floatoff + 4));
            guest_call(ctx, 0x803849CCu, q);
        }
    }
    guest_call(ctx, PSO3_Stub_Nop_CC, CAM_LOOK_BLOCK, g_u32(ctx, self + FOLLOWCAM_ANGLE));    /* Stub_Nop_CC */
    sc_setf(ctx, 1, sc_lfs(ctx, self + CAMOBJ_EYE));
    sc_setf(ctx, 2, sc_lfs(ctx, self + CAMOBJ_EYE + VEC_Y));
    sc_setf(ctx, 3, sc_lfs(ctx, self + CAMOBJ_EYE + VEC_Z));
    guest_call(ctx, 0x80384870u);
    port_frame_leave(ctx, 0x20);
}

/* 0x800249B8 PSO3_TFollowCamera_UpdateLookAtPoint (104 instructions): r3 = follow camera. Computes
 * the vector from the camera-follow target's previous position to its current one (LengthSq call
 * kept for its side effects only), rotates the look-at offset (+0xE8) about Y by target yaw +
 * 0x8000, and sets the look-at (+0x48..+0x50) = target position + rotated offset, x and z scaled
 * through one fused multiply-add with a pool constant. Then eases the vertical offset +0x108
 * (AbsDiffFloat toward 0 or a pool constant) in scenes 0 / 0x12 and adds it to y (+0x4C). */
void port_TFollowCamera_UpdateLookAtPoint(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x60);
    /* q = the target's previous position, pos = the current one; sp+STK_MOVE = pos - q */
    const u32 q = guest_call(ctx, PSO3_Object_GetAt44C, g_u32(ctx, self + FOLLOWCAM_TARGET));         /* Object_GetAt44C */
    const u32 pos = guest_call(ctx, PSO3_TObjFieldBase_GetPosPtr, g_u32(ctx, self + FOLLOWCAM_TARGET));       /* GetPosPtr */
    sc_stfs(ctx, sp + STK_MOVE, sc_fsubs(sc_lfs(ctx, pos + VEC_X), sc_lfs(ctx, q + VEC_X)));
    sc_stfs(ctx, sp + STK_MOVE + VEC_Y, sc_fsubs(sc_lfs(ctx, pos + VEC_Y), sc_lfs(ctx, q + VEC_Y)));
    sc_stfs(ctx, sp + STK_MOVE + VEC_Z, sc_fsubs(sc_lfs(ctx, pos + VEC_Z), sc_lfs(ctx, q + VEC_Z)));
    guest_call(ctx, PSO3_Nj_Vec3_LengthSq_80387384, sp + STK_MOVE);                                      /* Nj_Vec3_LengthSq */
    /* rotate the look-at offset about Y by the target's yaw + half a turn */
    guest_call(ctx, K_Nj_PushMatrixFrom, K_NjStackBase);
    guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, g_u32(ctx, self + FOLLOWCAM_TARGET) + PLAYER_YAW) + HALF_TURN);
    guest_call(ctx, K_Nj_CalcPoint, 0, self + FOLLOWCAM_AT_OFFSET, sp + STK_ROTATED);
    guest_call(ctx, PSO3_Nj_PopMatrixN_80387EE0, 1);                                             /* Nj_PopMatrixN(1) */
    /* look-at x / z = target + rotated offset + 18 x its last movement (fused multiply-add); y has no lead */
    const u32 t = g_u32(ctx, self + FOLLOWCAM_TARGET);
    const f64 x = sc_fadds(sc_lfs(ctx, sp + STK_ROTATED), sc_lfs(ctx, t + PLAYER_POS));       /* f2 */
    const f64 z = sc_fadds(sc_lfs(ctx, sp + STK_ROTATED + VEC_Z), sc_lfs(ctx, t + PLAYER_POS + VEC_Z));       /* f0 */
    const f64 k = sc_lfs(ctx, FOLLOW_LEAD_FRAMES);
    const f64 lx = sc_fmadds(ctx, k, sc_lfs(ctx, sp + STK_MOVE), x);                  /* f31 */
    const f64 lz = sc_fmadds(ctx, k, sc_lfs(ctx, sp + STK_MOVE + VEC_Z), z);                 /* f29 */
    const f64 ly = sc_fadds(sc_lfs(ctx, sp + STK_ROTATED + VEC_Y), sc_lfs(ctx, t + PLAYER_POS + VEC_Y));      /* f30 */
    if (guest_call(ctx, PSO3_SplitScreen_IsActive_800C64F0) != 0) guest_call(ctx, PSO3_Global_GetSignedHalf5da0);         /* result unused */
    /* store the look-at point */
    sc_stfs(ctx, self + CAMOBJ_AT, lx);
    sc_stfs(ctx, self + CAMOBJ_AT + VEC_Y, ly);
    sc_stfs(ctx, self + CAMOBJ_AT + VEC_Z, lz);
    /* scenes 0 / 0x12: ease the vertical lift toward 0 (or -3 while locked on) */
    if (guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0) == 0 || guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0) == 0x12) {   /* Scene_GetCurrentSub */
        const f64 target = (g_s32(ctx, self + FOLLOWCAM_LOCK_ON) != 0) ? sc_lfs(ctx, F32_MINUS_3) : sc_lfs(ctx, F32_ZERO_7D64);
        sc_stfs(ctx, sp + STK_LIFT_GOAL, target);
        sc_setf(ctx, 1, sc_lfs(ctx, F32_1_4));
        guest_call(ctx, PSO3_AbsDiffFloat, self + FOLLOWCAM_AT_LIFT, sp + STK_LIFT_GOAL);                      /* AbsDiffFloat */
    }
    /* add the lift to the look-at y */
    sc_stfs(ctx, self + CAMOBJ_AT + VEC_Y, sc_fadds(sc_lfs(ctx, self + CAMOBJ_AT + VEC_Y), sc_lfs(ctx, self + FOLLOWCAM_AT_LIFT)));
    port_frame_leave(ctx, 0x60);
}

/* 0x80024B58 PSO3_TFollowCamera_Update (232 instructions): r3 = follow camera; the per-frame follow
 * camera update. Looks up the followed player object (slot half at +0x20 -> +0x1C; none: attach to
 * the local player, mode +0x38 = 0, done). Outside split screen re-attaches the camera targets when the
 * followed object's 0x3E0 differs from the local player's, or when the followed slot is not the
 * local one and ShouldReattachCamera says so. Steps the roll (+0x54) toward 0x22D8 / 0x36C1 in
 * 0xB6 steps, applies the camera override (-> reset + clear input flags, done), then by state
 * +0x24: 0 captures eye / look-at / yaw behind the player (-> 1); 1 handles the camera reset
 * button, mouse look, stick turn or auto follow yaw, then UpdateEyePosition + UpdateLookAtPoint.
 * Always ends with ClearFrameInputFlags. */
void port_TFollowCamera_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    /* the followed player object (none: attach to the local player and stop) */
    const u32 pl = guest_call(ctx, K_TObjPlayer_GetBySlot, g_u16(ctx, self + FOLLOWCAM_SLOT));
    g_w32(ctx, self + FOLLOWCAM_TARGET, pl);
    if (g_u32(ctx, self + FOLLOWCAM_TARGET) == 0) {
        const u32 local = guest_call(ctx, K_TObjPlayer_GetBySlot, g_u32(ctx, G_GAME_HUD_SEAT));
        guest_call(ctx, PSO3_TObj_GetU16_1C_Thunk5, self, local);               /* TObj_SetOwner (u16 field copy) */
        g_w32(ctx, self + CAMOBJ_FLAGS, 0);
        return;
    }
    /* single screen: re-attach the camera targets when the followed object's 0x3E0 differs from the local player's */
    if (guest_call(ctx, PSO3_SplitScreen_IsActive_800C64F0) == 0) {                     /* SplitScreen_IsActive */
        const u32 local = guest_call(ctx, K_TObjPlayer_GetBySlot, g_u32(ctx, G_GAME_HUD_SEAT));
        if (local != 0) {
            const u32 v_local = guest_call(ctx, PSO3_TObjPlayer_Get3E0, local);                 /* TObjPlayer_Get3E0 */
            const u32 v_follow = guest_call(ctx, PSO3_TObjPlayer_Get3E0, g_u32(ctx, self + FOLLOWCAM_TARGET));
            if ((s32)v_follow != (s32)v_local) {
                sc_reattach_camera(ctx);
                return;
            }
            if ((s32)g_u16(ctx, self + FOLLOWCAM_SLOT) != g_s32(ctx, G_GAME_HUD_SEAT) && g_u32(ctx, self + FOLLOWCAM_TARGET) != 0 &&
                guest_call(ctx, PSO3_TFollowCamera_ShouldReattachCamera, g_u32(ctx, self + FOLLOWCAM_TARGET)) != 0)         /* ShouldReattachCamera */
                sc_reattach_camera(ctx);
        }
    }
    /* step the angle: narrow while locked on, else back to normal (the pad button holds it in scenes 0 / 0x12) */
    if (g_s32(ctx, self + FOLLOWCAM_LOCK_ON) != 0) {
        g_w32(ctx, self + FOLLOWCAM_IDLE_TIMER, 0);
        g_w32(ctx, self + FOLLOWCAM_ANGLE, guest_call(ctx, PSO3_S16_StepToward, g_u32(ctx, self + FOLLOWCAM_ANGLE), CAM_ANGLE_NARROW, CAM_ANGLE_STEP));
    } else {
        const u32 s = guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0);
        if (s == 0 || guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0) == 0x12) {
            if (guest_call(ctx, PSO3_SplitScreen_IsActive_800C64F0) == 0) {
                if (guest_call(ctx, PSO3_Pad_IsHeld, G_PAD_STATE_SLOT_12, 0x20000u) == 0)       /* Pad_IsHeld */
                    g_w32(ctx, self + FOLLOWCAM_ANGLE, guest_call(ctx, PSO3_S16_StepToward, g_u32(ctx, self + FOLLOWCAM_ANGLE), CAM_ANGLE_NORMAL, CAM_ANGLE_STEP));
            }
        } else {
            g_w32(ctx, self + FOLLOWCAM_ANGLE, guest_call(ctx, PSO3_S16_StepToward, g_u32(ctx, self + FOLLOWCAM_ANGLE), CAM_ANGLE_NORMAL, CAM_ANGLE_STEP));
        }
    }
    if (guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0) == 0 || guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0) == 0x12)
        sc_copyf(ctx, self + FOLLOWCAM_EYE_OFFSET + VEC_Y, F32_20_43);
    /* vtable slot 12 */
    guest_call(ctx, g_u32(ctx, g_u32(ctx, self + TOBJ_VTABLE) + VSLOT_12), self);              /* vtable slot 12 */
    /* a camera override takes over this frame */
    if (guest_call(ctx, PSO3_TFollowCamera_ApplyCameraOverride, self) != 0) {                                  /* ApplyCameraOverride */
        guest_call(ctx, PSO3_Camera_ResetIfMode0);                                               /* Camera_ResetIfMode0 */
        guest_call(ctx, PSO3_TFollowCamera_ClearFrameInputFlags, self);                                         /* ClearFrameInputFlags */
        return;
    }
    /* state 0: capture the start pose behind the player; state 1: normal per-frame update */
    const s32 state = g_s32(ctx, self + FOLLOWCAM_STATE);
    if (state == 0) {
        const u32 t = g_u32(ctx, self + FOLLOWCAM_TARGET);
        sc_copyf(ctx, self + CAMOBJ_AT, t + PLAYER_POS);
        sc_stfs(ctx, self + CAMOBJ_AT + VEC_Y, sc_fadds(sc_lfs(ctx, FOLLOW_LOOK_HEIGHT), sc_lfs(ctx, g_u32(ctx, self + FOLLOWCAM_TARGET) + PLAYER_POS + VEC_Y)));
        sc_copyf(ctx, self + CAMOBJ_AT + VEC_Z, g_u32(ctx, self + FOLLOWCAM_TARGET) + PLAYER_POS + VEC_Z);
        g_w32(ctx, self + FOLLOWCAM_YAW, g_u32(ctx, g_u32(ctx, self + FOLLOWCAM_TARGET) + PLAYER_YAW) + HALF_TURN);
        g_w32(ctx, self + FOLLOWCAM_STATE, 1);
    } else if (state == 1) {
        /* the local player's slot and object, for the reset-button check */
        const u32 idx = guest_call(ctx, PSO3_Battle_GetLocalPlayerIndexEx_800C66E0);                               /* LocalPlayerIndexEx */
        const u32 slot = guest_call(ctx, PSO3_Lobby_GetNthPlayerSlot, idx) & 0xFFFFu;               /* Lobby_GetNthPlayerSlot */
        const u32 obj = guest_call(ctx, K_TObjPlayer_GetBySlot, slot);
        bool check_reset = true;
        if (obj != 0 && guest_call(ctx, PSO3_TObj_HasFlag334_100, obj) != 0) {                   /* TObj_HasFlag334_100 */
            check_reset = (guest_call(ctx, PSO3_TFollowCamera_IsCameraLockEnabled) == 1);                      /* IsCameraLockEnabled */
        } else if (obj == 0) {
            check_reset = (guest_call(ctx, PSO3_TFollowCamera_IsCameraLockEnabled) == 1);
        }
        /* camera reset button (or a pending request): turn behind the player */
        if (check_reset) {
            const u32 mask = guest_call(ctx, PSO3_TFollowCamera_GetCameraResetButtonMask, slot);                    /* GetCameraResetButtonMask */
            const u32 pad = guest_call(ctx, PSO3_Get3CC, obj);                      /* Get3CC */
            const u32 pressed = guest_call(ctx, PSO3_Pad_IsPressed, G_BATTLE_CARD_TABLE + pad * 0x50u + 0x20u, mask);
            bool reset;
            if (pressed != 0 && g_s32(ctx, self + FOLLOWCAM_LOCK_ON) == 0) reset = true;
            else reset = (g_s32(ctx, self + FOLLOWCAM_RESET_REQUEST) != 0);
            if (reset) {
                g_w32(ctx, self + FOLLOWCAM_RESET_REQUEST, 0);
                g_w32(ctx, self + FOLLOWCAM_YAW, g_u32(ctx, g_u32(ctx, self + FOLLOWCAM_TARGET) + PLAYER_YAW) + HALF_TURN);
            }
        }
        /* yaw input: mouse look, stick turn or auto follow */
        if (guest_call(ctx, PSO3_TFollowCamera_IsMouseLookHeld, self) != 0) {                              /* IsMouseLookHeld */
            g_w32(ctx, self + FOLLOWCAM_IDLE_TIMER, 0);
            guest_call(ctx, PSO3_TFollowCamera_UpdateMouseLook, self);                                     /* UpdateMouseLook */
        } else {
            const u32 w = g_u32(ctx, g_u32(ctx, self + FOLLOWCAM_TARGET) + PLAYER_FLAGS);
            if ((w & 0x100000u) != 0 || (w & 0x20u) != 0) {
                g_w32(ctx, self + FOLLOWCAM_IDLE_TIMER, 0);
            } else if ((w & 0x800u) != 0) {
                g_w32(ctx, self + FOLLOWCAM_IDLE_TIMER, 0);
                guest_call(ctx, PSO3_TFollowCamera_UpdateStickTurn, self);                                 /* UpdateStickTurn */
            } else {
                guest_call(ctx, PSO3_TFollowCamera_UpdateAutoFollowYaw, self);                                 /* UpdateAutoFollowYaw */
            }
        }
        /* then place the eye and the look-at point */
        guest_call(ctx, PSO3_TFollowCamera_UpdateEyePosition, self);                                         /* UpdateEyePosition */
        guest_call(ctx, PSO3_TFollowCamera_UpdateLookAtPoint, self);                                         /* UpdateLookAtPoint */
    }
    guest_call(ctx, PSO3_TFollowCamera_ClearFrameInputFlags, self);                                             /* ClearFrameInputFlags */
}

/* 0x8002500C PSO3_TCameraShake_CreateWithPlayerSlot (56 instructions): construct the follow camera
 * (a camera-shake-derived object) in r3 = memory: TCameraShake_Ctor, vtable 0x80434F10, clear the
 * override byte (r13-0x5D78), set the player-slot half (r13-0x7FC0) to 0xFFFF, zero the flags /
 * state words (+0xFC / +0xF4 / +0xF8), zero the offset vectors (+0xDC..+0xF0), mode +0x38 = 5, set
 * the owner to the local player's object, call vtable slot 10 (+0x28), clear +0x100 / +0x104 /
 * +0x10C, +0x108 = a pool float, and clear four 0x1C-byte sub-structs from +0x6C. Returns r3. */
void port_TCameraShake_CreateWithPlayerSlot(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, PSO3_TCameraShake_Ctor, self);
    g_w32(ctx, self + TOBJ_VTABLE, CAMVT_FOLLOW);
    const f64 zero = sc_lfs(ctx, F32_ZERO_7D64);
    /* no override, no player slot */
    g_w8(ctx, SDA_CAM_OVERRIDE, 0);
    g_w16(ctx, SDA_CAM_OVERRIDE_SLOT, 0xFFFFu);
    g_w32(ctx, self + FOLLOWCAM_FLAGS, 0);
    g_w32(ctx, self + FOLLOWCAM_IDLE_TIMER, 0);
    g_w32(ctx, self + FOLLOWCAM_AUTO_STATE, 0);
    /* clear the eye / look-at offsets (+0xDC..+0xF0) */
    for (u32 off = FOLLOWCAM_EYE_OFFSET; off <= 0xF0; off += 4) sc_stfs(ctx, self + off, zero);
    g_w32(ctx, self + CAMOBJ_FLAGS, 5);
    /* owner = the local player's object, then vtable slot 10 */
    const u32 local = guest_call(ctx, K_TObjPlayer_GetBySlot, g_u32(ctx, G_GAME_HUD_SEAT));
    guest_call(ctx, PSO3_TObj_GetU16_1C_Thunk5, self, local);
    guest_call(ctx, g_u32(ctx, g_u32(ctx, self + TOBJ_VTABLE) + VSLOT_10), self);
    g_w32(ctx, self + FOLLOWCAM_LOCK_ON, 0);
    const f64 z2 = sc_lfs(ctx, F32_ZERO_7D64);
    g_w32(ctx, self + FOLLOWCAM_RESET_REQUEST, 0);
    g_w32(ctx, self + 0x10C, 0);
    sc_stfs(ctx, self + FOLLOWCAM_AT_LIFT, z2);
    /* four 0x1C-byte sub-structs from +0x6C */
    for (u32 i = 0; i < 4; i++) guest_call(ctx, PSO3_Struct1c_ClearFloatsB, self + 0x6C + 0x1C * i);   /* Struct1c_ClearFloatsB */
    ctx->gpr[3] = self;
}

/* PSO3_FollowCamera_HandleResetInput (original: 0x80151D90, 109 ins).
 * Arg r3 = chat window. Unless flag 8 of +0x1E is set, the player is not in a battle context, the chat
 * target is idle and the camera-reset button is not held: sends one of eight canned chat messages
 * (PSO3_Scene_SendChatMessageFromEntry 0 / 3 / 1 / 2 without the modifier held, 4 / 7 / 5 / 6 with it)
 * for each of the four buttons newly pressed (button masks 0x10 / 0x20 / 0x80 / 0x40 in a battle
 * stage; the same with 0x04000000 / 0x08000000 / 0x20000000 / 0x10000000 added outside one). HOST EFFECT: sends chat packets. */
void port_FollowCamera_HandleResetInput(CPUState* ctx) {
    const u32 win = ctx->gpr[3];
    /* bail out when the chat window forbids it, the player is not in a battle context, the chat target is busy or the camera-reset button is held */
    if ((g_u16(ctx, win + CHATWIN_FLAGS) & 0x8) != 0) return;
    if (guest_call(ctx, K_scrc_PlayerBattleCtx, g_u32(ctx, G_GAME_HUD_SEAT)) == 0) return;
    if (guest_call(ctx, PSO3_ChatTarget_IsBusy) != 0) return;
    const u32 reset_mask = guest_call(ctx, PSO3_TFollowCamera_GetCameraResetButtonMask, g_u32(ctx, G_GAME_HUD_SEAT));   /* GetCameraResetButtonMask */
    if (guest_call(ctx, K_scrc_Pad_IsHeld, K_scrc_PadState, reset_mask) != 0) return;
    /* the four quick-chat buttons: battle stage masks, or the same plus the 0x0C-- bits elsewhere */
    u32 b0, b1, b2, b3;     /* r30, r29, r27, r28 of the original */
    if (guest_call(ctx, PSO3_Scene_IsInBattleStage_8022CDD4) != 0) {
        b0 = 0x10; b1 = 0x20; b2 = 0x40; b3 = 0x80;
    } else {
        b0 = 0x04000010u; b1 = 0x08000020u; b2 = 0x10000040u; b3 = 0x20000080u;
    }
    /* the modifier button selects the second set of eight messages */
    const u32 modifier = guest_call(ctx, PSO3_GameData_TestFlags10ViaThunk2, g_u32(ctx, G_GAME_HUD_SEAT));
    const u32 send_msg = PSO3_Scene_SendChatMessageFromEntry;
    /* newly pressed button -> canned message */
    if (guest_call(ctx, K_scrc_Pad_IsHeld, K_scrc_PadState, modifier) == 0) {
        if (guest_call(ctx, K_scrc_Pad_IsPressed, K_scrc_PadState, b0) != 0) guest_call(ctx, send_msg, 0);
        if (guest_call(ctx, K_scrc_Pad_IsPressed, K_scrc_PadState, b1) != 0) guest_call(ctx, send_msg, 3);
        if (guest_call(ctx, K_scrc_Pad_IsPressed, K_scrc_PadState, b3) != 0) guest_call(ctx, send_msg, 1);
        if (guest_call(ctx, K_scrc_Pad_IsPressed, K_scrc_PadState, b2) != 0) guest_call(ctx, send_msg, 2);
    } else {
        if (guest_call(ctx, K_scrc_Pad_IsPressed, K_scrc_PadState, b0) != 0) guest_call(ctx, send_msg, 4);
        if (guest_call(ctx, K_scrc_Pad_IsPressed, K_scrc_PadState, b1) != 0) guest_call(ctx, send_msg, 7);
        if (guest_call(ctx, K_scrc_Pad_IsPressed, K_scrc_PadState, b3) != 0) guest_call(ctx, send_msg, 5);
        if (guest_call(ctx, K_scrc_Pad_IsPressed, K_scrc_PadState, b2) != 0) guest_call(ctx, send_msg, 6);
    }
}

/* PSO3_TCameraShake_Ctor_Thunk (original: 0x8018A4D0, 34 ins).
 * Arg r3 = this. Base constructor (PSO3_TCameraShake_Ctor), then the shake vtable 0x804651D0 and
 * defaults: +0x38 = 0, floats +0x48 / +0x50 / +0x88 / +0x8C = r2-0x5764, +0x4C = r2-0x5714,
 * +0x6C = r2-0x5710, words +0x70 / +0x74 / +0x7C = 0, +0x78 = 2, +0x54 = 0x438E, r13-0x4E90 = 0.
 * Returns this. */
void port_TCameraShake_Ctor_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, PSO3_TCameraShake_Ctor, self);
    /* this class's vtable and defaults */
    g_w32(ctx, self + TOBJ_VTABLE, CAMVT_THUNK);
    const f64 f2 = sc_pl(ctx, -0x5764);
    const f64 f1 = sc_pl(ctx, -0x5714);
    const f64 f0 = sc_pl(ctx, -0x5710);
    g_w32(ctx, self + CAMOBJ_FLAGS, 0);
    sc_stfs(ctx, self + CAMOBJ_AT, f2);
    sc_stfs(ctx, self + CAMOBJ_AT + VEC_Y, f1);
    sc_stfs(ctx, self + CAMOBJ_AT + VEC_Z, f2);
    sc_stfs(ctx, self + 0x6C, f0);
    g_w32(ctx, self + 0x74, 0);
    g_w32(ctx, self + 0x70, 0);
    g_w32(ctx, self + 0x78, 2);
    g_w32(ctx, self + 0x7C, 0);
    sc_stfs(ctx, self + 0x88, f2);
    sc_stfs(ctx, self + 0x8C, f2);
    g_w32(ctx, G_NJ_FADE_STATE, 0);
    g_w32(ctx, self + CAMOBJ_ANGLE, 0x438E);
    ctx->gpr[3] = self;
}

/* PSO3_TCameraShake_CreateWithHeap() (original: 0x80252C88, 14 ins): allocates 0x1A4 bytes and
 * constructs a TCameraShake in them (TCameraShake_Create); returns it (0 on failure). */
void port_TCameraShake_CreateWithHeap(CPUState* ctx) {
    u32 p = guest_call(ctx, K_Heap_Alloc, 0x1a4);
    if (p != 0) p = guest_call(ctx, K_TCameraShake_Create, p);
    ctx->gpr[3] = p;
}

/* PSO3_TCameraShake_Create(this) (original: 0x80252D18, 53 ins): TCameraShake_Ctor, vtable 0x8047D3B8,
 * +0xA4 = 6, +0xB0 = 0, +0xAC = 1, UIObject_SetFlag0x10, then the shake parameters: the colour floats
 * +0xCC..+0xDC = pool -0x3F80, +0xE0 = -0x3F70, +0x54 = 0x31C7, the six vec3 floats at
 * +0x6C/+0x84/+0x78/+0x90 = -0x3F80, the ints +0x9C / +0xA0 / +0xA8 = 0, +0xF4..+0xFC = -0x3F90.
 * Returns `this`. */
void port_TCameraShake_Create(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_TCameraShake_Ctor, self);
    /* this class's vtable and basic fields */
    g_w32(ctx, self + TOBJ_VTABLE, CAMVT_UI_SHAKE);
    g_w32(ctx, self + 0xa4, 6);
    g_w32(ctx, self + 0xb0, 0);
    g_w32(ctx, self + 0xac, 1);
    guest_call(ctx, K_UIObject_SetFlag0x10, self);
    /* pool floats: f2 = pool -0x3F80, f1 = -0x3F70, f0 = -0x3F90 */
    const f64 f2 = pl(ctx, 0x3f80), f1 = pl(ctx, 0x3f70), f0 = pl(ctx, 0x3f90);
    stfs(ctx, self + 0xcc, f2);
    stfs(ctx, self + 0xd0, f2);
    stfs(ctx, self + 0xd4, f2);
    stfs(ctx, self + 0xd8, f2);
    stfs(ctx, self + 0xdc, f2);
    stfs(ctx, self + 0xe0, f1);
    g_w32(ctx, self + CAMOBJ_ANGLE, 0x31c7);
    stfs(ctx, self + 0x6c, f2);
    stfs(ctx, self + 0x70, f2);
    stfs(ctx, self + 0x74, f2);
    stfs(ctx, self + 0x84, f2);
    stfs(ctx, self + 0x88, f2);
    stfs(ctx, self + 0x8c, f2);
    g_w32(ctx, self + 0x9c, 0);
    stfs(ctx, self + 0x78, f2);
    stfs(ctx, self + 0x7c, f2);
    stfs(ctx, self + 0x80, f2);
    stfs(ctx, self + 0x90, f2);
    stfs(ctx, self + 0x94, f2);
    stfs(ctx, self + 0x98, f2);
    g_w32(ctx, self + 0xa0, 0);
    stfs(ctx, self + 0xf4, f0);
    stfs(ctx, self + 0xf8, f0);
    stfs(ctx, self + 0xfc, f0);
    g_w32(ctx, self + 0xa8, 0);
    ctx->gpr[3] = self;
}

/* PSO3_Camera_WorldToView(in, out) (original: 0x8001E818): out = the camera matrix x in, under a
 * pushed matrix: the camera is the local player's (GAME_PLAYER_VIEWS[PSO3_Battle_GetLocalPlayerIndexEx])
 * when PSO3_SplitScreen_IsActive is non-zero, else GAME_VIEW_MATRIX; Nj_MultiMatrixPre, Nj_CalcPoint */
void port_Camera_WorldToView(CPUState* ctx) {
    const u32 in = ctx->gpr[3], out = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x10);
    u32 s[2];
    stmw(ctx, f + 8, 30, s);
    ctx->gpr[30] = in; ctx->gpr[31] = out;
    /* view matrix: the local player's cell in split screen, else the single one */
    guest_call(ctx, PSO3_Nj_PushMatrix);
    if (guest_call(ctx, PSO3_SplitScreen_IsActive) != 0) {
        const u32 i = guest_call(ctx, PSO3_Battle_GetLocalPlayerIndexEx);
        guest_call(ctx, PSO3_Nj_MultiMatrixPre, 0, GAME_PLAYER_VIEWS + i * 0x30);
    } else {
        guest_call(ctx, PSO3_Nj_MultiMatrixPre, 0, GAME_VIEW_MATRIX);
    }
    guest_call(ctx, PSO3_Nj_CalcPoint, 0, in, out);
    guest_call(ctx, PSO3_Nj_PopMatrix);
    lmw(ctx, 30, s);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_Camera_ProjectAndTestFront(v) (original: 0x8022841C): v projected to the screen in place
 * (x / y from Nj_ProjectToScreen, z from Nj_CalcPoint); returns 1 unless v lies at or behind the
 * camera - the dot of the camera's forward axis (GAME_CAMERA_FORWARD0 turned by its yaw / pitch /
 * roll +0x194 / +0x190 / +0x198 from NJ_ENVMAP_MATRIX) with v - the camera position (+0x178) is at
 * most the pool's r2-0x41B8 (a NaN counts as in front) */
void port_Camera_ProjectAndTestFront(CPUState* ctx) {
    const u32 v = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x30);
    mem_write32(ctx, f + 0x2C, ctx->gpr[31]);
    const u32 s31 = ctx->gpr[31];
    ctx->gpr[31] = v;
    /* the forward axis, turned by the camera's yaw / pitch / roll */
    for (u32 i = 0; i < 3; i++) mem_write32(ctx, f + 0x1C + 4 * i, rd(ctx, GAME_CAMERA_FORWARD0 + 4 * i));
    guest_call(ctx, PSO3_Nj_PushMatrixFrom, NJ_ENVMAP_MATRIX);
    guest_call(ctx, PSO3_Nj_RotateY, 0, rd(ctx, rd(ctx, GAME_CAMERA_OBJ) + CAMCTRL_YAW));
    guest_call(ctx, PSO3_Nj_RotateX, 0, rd(ctx, rd(ctx, GAME_CAMERA_OBJ) + CAMCTRL_PITCH));
    guest_call(ctx, PSO3_Nj_RotateZ, 0, rd(ctx, rd(ctx, GAME_CAMERA_OBJ) + CAMCTRL_ROLL));
    guest_call(ctx, PSO3_Nj_CalcVector, 0, f + 0x1C, f + 0x1C);
    guest_call(ctx, PSO3_Nj_PopMatrix);
    {
        /* frame + 0x10 = v - the camera position */
        const u32 cam = rd(ctx, GAME_CAMERA_OBJ);
        for (u32 i = 0; i < 3; i++) { R_LFS(1, v + 4 * i); R_LFS(0, cam + CAMCTRL_EYE + 4 * i); R_FSUBS(0, 1, 0); R_STFS(0, f + 0x10 + 4 * i); }
    }
    guest_call(ctx, PSO3_Nj_PushMatrix);
    /* project v to the screen (x / y); z comes from the view transform */
    guest_call(ctx, PSO3_Nj_ProjectToScreen, 0, v, f + 8);
    guest_call(ctx, PSO3_Nj_PopMatrix);
    guest_call(ctx, PSO3_Nj_CalcPoint, 0, v, v);
    R_LFS(0, f + 8); R_STFS(0, v); R_LFS(0, f + 0xC); R_STFS(0, v + 4);
    guest_call(ctx, PSO3_Nj_Vec3_Dot, f + 0x1C, f + 0x10);
    R_LFS(0, GUEST_R2 - 0x41B8);
    /* in front when dot(forward, v - eye) is above the pool limit */
    const u32 r = (ctx->fpr[1] < ctx->fpr[0] || ctx->fpr[1] == ctx->fpr[0]) ? 0 : 1;
    ctx->gpr[31] = s31;
    port_frame_leave(ctx, 0x30);
    ctx->gpr[3] = r;
}

/* PSO3_Camera_GetViewOffsetNorm(*x, *y) (original: 0x8003134C): the screen centre (GAME_VIEW +8 / +0xC)
 * relative to the pool's reference centre, scaled and normalised: *x = r2-0x7B14 x (cx - r2-0x7B1C) /
 * r2-0x7B10, *y = r2-0x7B0C x (cy - r2-0x7B18) / r2-0x7B08 */
void port_Camera_GetViewOffsetNorm(CPUState* ctx) {
    const u32 px = ctx->gpr[3], py = ctx->gpr[4], v = GAME_VIEW;
    R_LFS(1, GUEST_R2 - 0x7B1C); R_LFS(0, GUEST_R2 - 0x7B18); R_LFS(3, v + GAMEVIEW_CENTER_X); R_LFS(2, v + GAMEVIEW_CENTER_Y);
    R_FSUBS(3, 3, 1); R_LFS(1, GUEST_R2 - 0x7B14); R_FSUBS(4, 2, 0); R_LFS(0, GUEST_R2 - 0x7B0C);
    R_LFS(2, GUEST_R2 - 0x7B10); R_FMULS(3, 1, 3); R_FMULS(1, 0, 4); R_LFS(0, GUEST_R2 - 0x7B08);
    R_FDIVS(2, 3, 2); R_FDIVS(0, 1, 0);
    R_STFS(2, px); R_STFS(0, py);
}

/* PSO3_Camera_FovToShadowScale() (original: 0x80031B20): f1 = the shadow projection's field of view
 * from the camera's (+0x19C, a Ninja angle): a = +0x19C x r2-0x7AE0 x r2-0x7B2C (to an int);
 * sin(a) / cos(a) / r2-0x7AFC through Float_Ceil (FLAGGED: given a tangent and turned back into an
 * angle here, it is more likely atanf than a ceiling), x GAME_SHADOW_RAD_TO_ANGLE (double), to an
 * int, doubled, as a single. Without a camera: r2-0x7AE4. */
void port_Camera_FovToShadowScale(CPUState* ctx) {
    const u32 f = port_frame_enter(ctx, 0x40);
    port_save_fpr(ctx, f + 0x30, 31);
    const f64 s31f = ctx->fpr[31];
    mem_write32(ctx, f + 0x2C, ctx->gpr[31]);
    const u32 s31 = ctx->gpr[31];
    /* the camera's projection angle; without a camera the result is r2-0x7AE4 */
    const u32 cam = rd(ctx, GAME_CAMERA_OBJ);
    R_LFS(1, GUEST_R2 - 0x7AE4);
    if (cam) {
        const u32 a = rd(ctx, cam + CAMCTRL_FOV);
        mem_write32(ctx, f + 8, 0x43300000u); mem_write32(ctx, f + 0xC, a ^ 0x80000000u);
        ctx->fpr[3] = lfd_at(ctx, GAME_MAGIC_S32_C);
        R_LFS(1, GUEST_R2 - 0x7AE0);
        ctx->fpr[2] = lfd_at(ctx, f + 8);
        R_LFS(0, GUEST_R2 - 0x7B2C);
        R_FSUBS(2, 2, 3); R_FMULS(2, 2, 1); R_FMULS(0, 2, 0);
        u64 r = 0;
        if (!ppc_fctiw(ctx, ctx->fpr[0], true, &r)) port_branch("FovToShadowScale: float conversion refused");
        { union { u64 u; f64 d; } x = { r }; ctx->fpr[0] = x.d; }
        mem_write32(ctx, f + 0x10, (u32)(r >> 32)); mem_write32(ctx, f + 0x14, (u32)r);
        ctx->gpr[31] = (u32)r;
        guest_call(ctx, PSO3_Nj_Cos, (u32)r);
        R_FMR(31, 1);
        guest_call(ctx, PSO3_Nj_Sin, (u32)r);
        R_FDIVS(1, 1, 31); R_LFS(0, GUEST_R2 - 0x7AFC); R_FDIVS(1, 1, 0);
        guest_call(ctx, PSO3_Float_Ceil);
        mem_write32(ctx, f + 0x20, 0x43300000u);
        ctx->fpr[0] = lfd_at(ctx, GAME_SHADOW_RAD_TO_ANGLE);
        ctx->fpr[0] = ctx->fpr[0] * ctx->fpr[1];                        /* fmul (double, ps0 only) */
        ctx->fpr[1] = lfd_at(ctx, GAME_MAGIC_S32_C);
        u64 q = 0;
        if (!ppc_fctiw(ctx, ctx->fpr[0], true, &q)) port_branch("FovToShadowScale: float conversion refused");
        { union { u64 u; f64 d; } x = { q }; ctx->fpr[0] = x.d; }
        mem_write32(ctx, f + 0x18, (u32)(q >> 32)); mem_write32(ctx, f + 0x1C, (u32)q);
        mem_write32(ctx, f + 0x24, ((u32)q << 1) ^ 0x80000000u);
        ctx->fpr[0] = lfd_at(ctx, f + 0x20);
        R_FSUBS(1, 0, 1);
    }
    ctx->ps1[31] = g_f32(ctx, f + 0x3C); ctx->fpr[31] = s31f;
    ctx->gpr[31] = s31;
    port_frame_leave(ctx, 0x40);
}

/* PSO3_Shadow_BuildLightMatrixFromCamera(yaw) (original: 0x800318A4): unless SplitScreen_IsActive, the
 * projected-shadow texture matrix: the current matrix turned by `yaw`, a light perspective of the
 * camera's shadow field of view (FovToShadowScale x GAME_SHADOW_FOV_SCALE, as a single), aspect
 * r2-0x7AFC, scales r2-0x7B2C / r2-0x7AF8 and the view centre offset (Camera_GetViewOffsetNorm) when
 * Global_Test5d9e (else centred), concatenated with the current Ninja matrix (NJ_CURRENT) and loaded
 * as texture matrix 0 (the position matrix reloaded) */
void port_Shadow_BuildLightMatrixFromCamera(CPUState* ctx) {
    const u32 yaw = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x60);
    port_save_fpr(ctx, f + 0x50, 31);
    const f64 s31f = ctx->fpr[31];
    mem_write32(ctx, f + 0x4C, ctx->gpr[31]);
    const u32 s31 = ctx->gpr[31];
    ctx->gpr[31] = yaw;
    /* single screen only: build the shadow light matrix */
    if (guest_call(ctx, PSO3_SplitScreen_IsActive) == 0) {
        guest_call(ctx, PSO3_Camera_GetViewOffsetNorm, f + 0xC, f + 8);
        guest_call(ctx, PSO3_Nj_PushMatrix);
        guest_call(ctx, PSO3_Nj_RotateY, 0, yaw);
        guest_call(ctx, PSO3_Camera_FovToShadowScale);
        ctx->fpr[0] = lfd_at(ctx, GAME_SHADOW_FOV_SCALE);
        ctx->fpr[31] = ctx->fpr[0] * ctx->fpr[1];                       /* fmul (double, ps0 only) */
        set_both(ctx, 31, (f64)(f32)ctx->fpr[31]);                      /* frsp: both lanes */
        if (guest_call(ctx, PSO3_Global_Test5d9e) != 0) {
            R_LFS(3, GUEST_R2 - 0x7B2C); R_FMR(1, 31); R_LFS(2, f + 0xC); R_LFS(0, f + 8);
            R_FSUBS(5, 3, 2); R_LFS(2, GUEST_R2 - 0x7AFC); R_FSUBS(6, 3, 0); R_LFS(4, GUEST_R2 - 0x7AF8);
        } else {
            R_LFS(3, GUEST_R2 - 0x7B2C); R_FMR(1, 31); R_LFS(2, GUEST_R2 - 0x7AFC); R_FMR(5, 3);
            R_LFS(4, GUEST_R2 - 0x7AF8); R_FMR(6, 3);
        }
        /* light perspective from fov, aspect and scales (f1..f6 set above) */
        guest_call(ctx, PSO3_MTXLightPerspective, f + 0x10);
        /* concatenate with the current matrix and load it as texture matrix 0 */
        const u32 cur = rd(ctx, NJ_CURRENT);
        guest_call(ctx, PSO3_MTXConcat, f + 0x10, cur, cur);
        guest_call(ctx, PSO3_Nj_LoadTexMtx, 0);
        guest_call(ctx, PSO3_Nj_PopMatrix);
        guest_call(ctx, PSO3_Nj_LoadPosMtx, 0);
    }
    ctx->ps1[31] = g_f32(ctx, f + 0x5C); ctx->fpr[31] = s31f;
    ctx->gpr[31] = s31;
    port_frame_leave(ctx, 0x60);
}

/* PSO3_TCameraCtrl_IsInfOrNan(f1) (original: 0x8002065C): 1 when the single's exponent is all ones.
 * A leaf with a 0x10 frame (no LR save) the single is stored through. */
void port_TCameraCtrl_IsInfOrNan(CPUState* ctx) {
    const u32 f = ctx->gpr[1] - 0x10;
    mem_write32(ctx, f, ctx->gpr[1]);
    R_STFS(1, f + 8);
    /* exponent all ones = infinity or NaN */
    const u32 e = rd(ctx, f + 8) & 0x7F800000u;
    ctx->gpr[0] = e == 0x7F800000u ? 32 : 0;
    ctx->gpr[3] = e == 0x7F800000u ? 1 : 0;
}

/* PSO3_TFogCtrl_Update(w) (original: 0x8004EF58): the fog state machine (+0x20) over the fog entries
 * (+0x174.., pointers) and the live fog (+0x180). State 0 re-applies the current entry (+0x184) while
 * TFogCtrl_IsEntryAnimated says so; state 1 swaps entries +0x1A0 / +0x1A4 (TFogCtrl_SwapEntries) and makes
 * +0x1A4 current; state 2 starts a blend from entry +0x19C (kept in +0x1AC) to +0x1A0 (+0x1B0, final +0x1B4)
 * at t = pool -0x7630 (+0x1B8), its rate (+0x1BC) the target's (or, with target 0, the source's) +0x10,
 * pool -0x761C when not positive; it copies the target's +0x40 into the live fog and goes to state 3.
 * State 3 lerps the live fog by t (+0x44 reset to pool -0x7630): the colour (+4, RGB bytes through
 * __cvt_fp2unsigned, alpha cleared), the floats +8 / +0xC / +0x20 / +0x28 / +0x30, +0x18 copied from the
 * target and the bytes +0x3A / +0x3C / +0x3E (fctiwz); t then grows by the rate. Once t reaches pool
 * -0x7618 the entries are swapped, +0x1B4 becomes current and the state returns to 0. Every state but 0
 * (and state 0 when animated) ends with TFogCtrl_ApplyAnimatedEntry of the current entry */
void port_TFogCtrl_Update(CPUState* ctx) {
    const u32 w = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0xC0);
    port_save_fpr(ctx, f + 0xB0, 31); port_save_fpr(ctx, f + 0xA0, 30);
    const f64 s31 = ctx->fpr[31], s30 = ctx->fpr[30];
    u32 s[7];
    stmw(ctx, f + 0x84, 25, s);
    ctx->gpr[25] = w;
    int apply = 0;
    /* dispatch on the fog state */
    const s32 st = (s32)rd(ctx, w + FOG_STATE);
    if (st == 0) {
        if (guest_call(ctx, PSO3_TFogCtrl_IsEntryAnimated, w, rd(ctx, w + FOG_CURRENT)) != 0) apply = 1;
    } else if (st == 1) {
        /* state 1: swap the entries, the requested final one becomes current */
        guest_call(ctx, PSO3_TFogCtrl_SwapEntries, w, rd(ctx, w + FOG_REQ_TO), rd(ctx, w + FOG_REQ_FINAL));
        apply = 1;
        mem_write32(ctx, w + FOG_CURRENT, rd(ctx, w + FOG_REQ_FINAL));
        mem_write32(ctx, w + FOG_STATE, 0);
    } else if (st == 2 || st == 3) {
        /* states 2 / 3: blend from FROM to TO */
        if (st == 2) {
            R_LFS(0, FOG_T_START);
            mem_write32(ctx, w + FOG_BLEND_FROM, rd(ctx, w + FOG_REQ_FROM));
            mem_write32(ctx, w + FOG_BLEND_TO, rd(ctx, w + FOG_REQ_TO));
            mem_write32(ctx, w + FOG_BLEND_FINAL, rd(ctx, w + FOG_REQ_FINAL));
            R_STFS(0, w + FOG_BLEND_T);
            const u32 src = rd(ctx, w + FOG_BLEND_TO) != 0 ? rd(ctx, w + FOG_BLEND_TO) : rd(ctx, w + FOG_BLEND_FROM);
            R_LFS(0, rd(ctx, w + FOG_ENTRIES + 4 * src) + FOGENTRY_RATE); R_STFS(0, w + FOG_BLEND_RATE);
            R_LFS(1, w + FOG_BLEND_RATE); R_LFS(0, FOG_T_START);
            if (ctx->fpr[1] <= ctx->fpr[0]) { R_LFS(0, FOG_T_MIN); R_STFS(0, w + FOG_BLEND_RATE); }
            mem_write32(ctx, w + FOG_CURRENT, 3);
            mem_write32(ctx, rd(ctx, w + FOG_LIVE) + FOGENTRY_ROW, rd(ctx, rd(ctx, w + FOG_ENTRIES + 4 * rd(ctx, w + FOG_BLEND_TO)) + FOGENTRY_ROW));
            mem_write32(ctx, w + FOG_STATE, 3);
        }
        /* t = 0 at the start; the live fog entry and the two entries being blended */
        const u32 live = rd(ctx, w + FOG_LIVE);
        const u32 a = rd(ctx, w + FOG_ENTRIES + 4 * rd(ctx, w + FOG_BLEND_FROM));
        const u32 b = rd(ctx, w + FOG_ENTRIES + 4 * rd(ctx, w + FOG_BLEND_TO));
        ctx->gpr[29] = live; ctx->gpr[28] = a; ctx->gpr[27] = b;
        R_LFS(1, FOG_T_START); R_LFS(0, FOG_T_END);
        R_STFS(1, live + FOGENTRY_FIELD_44);
        R_LFS(31, w + FOG_BLEND_T);
        if (ctx->fpr[31] >= ctx->fpr[0]) {
            guest_call(ctx, PSO3_TFogCtrl_SwapEntries, w, rd(ctx, w + FOG_REQ_TO), rd(ctx, w + FOG_REQ_FINAL));
            mem_write32(ctx, w + FOG_CURRENT, rd(ctx, w + FOG_BLEND_FINAL));
            mem_write32(ctx, w + FOG_STATE, 0);
        } else {
            const u32 ca = rd(ctx, a + FOGENTRY_COLOR), cb = rd(ctx, b + FOGENTRY_COLOR);
            ctx->gpr[31] = ca; ctx->gpr[30] = cb;
            R_FSUBS(30, 0, 31);
            const f64 t = ctx->fpr[31], u = ctx->fpr[30];
            static const u32 sh[3] = { 16, 8, 0 };
            u32 rgb = 0;
            for (u32 i = 0; i < 3; i++) {
                const f64 fa_ = fog_u2f(ctx, f + 8 + 0x10 * i, (ca >> sh[i]) & 0xFF);
                const f64 fb_ = fog_u2f(ctx, f + 0x10 + 0x10 * i, (cb >> sh[i]) & 0xFF);
                set_both(ctx, 1, (f64)fa((f64)fm(fa_, u), (f64)fm(fb_, t)));
                rgb |= (guest_call(ctx, PSO3_cvt_fp2unsigned) & 0xFF) << sh[i];
                ctx->gpr[26] = rgb;
            }
            mem_write32(ctx, live + FOGENTRY_COLOR, rgb);
            static const u32 fo[5] = { FOGENTRY_VALUE1, FOGENTRY_VALUE2, FOGENTRY_WOBBLE1, FOGENTRY_WOBBLE2, FOGENTRY_WOBBLE3 };
            for (u32 i = 0; i < 5; i++) {
                if (fo[i] == FOGENTRY_WOBBLE1) { R_LFS(0, b + FOGENTRY_SPEED); R_STFS(0, live + FOGENTRY_SPEED); }
                set_both(ctx, 0, fog_mix(ctx, g_f32(ctx, a + fo[i]), g_f32(ctx, b + fo[i]), u, t));
                R_STFS(0, live + fo[i]);
            }
            static const u32 bo[3] = { FOGENTRY_PHASE1, FOGENTRY_PHASE2, FOGENTRY_PHASE3 }, ao[3] = { 0x38, 0x50, 0x68 }, io[3] = { 0x48, 0x60, 0x78 };
            for (u32 i = 0; i < 3; i++) {
                const f64 fa_ = fog_u2f(ctx, f + ao[i], mem_read8(ctx, a + bo[i]));
                const f64 fb_ = fog_u2f(ctx, f + ao[i] + 8, mem_read8(ctx, b + bo[i]));
                set_both(ctx, 0, fog_mix(ctx, fa_, fb_, u, t));
                mem_write8(ctx, live + bo[i], (u8)fctiwz_to(ctx, 0, f + io[i]));
            }
            R_LFS(1, w + FOG_BLEND_T); R_LFS(0, w + FOG_BLEND_RATE); R_FADDS(0, 1, 0); R_STFS(0, w + FOG_BLEND_T);
        }
        apply = 1;
    }
    /* re-apply the current entry whenever something changed */
    if (apply) guest_call(ctx, PSO3_TFogCtrl_ApplyAnimatedEntry, w, rd(ctx, w + FOG_CURRENT));
    ctx->ps1[31] = g_f32(ctx, f + 0xBC); ctx->fpr[31] = s31;
    ctx->ps1[30] = g_f32(ctx, f + 0xAC); ctx->fpr[30] = s30;
    lmw(ctx, 25, s);
    port_frame_leave(ctx, 0xC0);
}
