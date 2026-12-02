/* cardhud.c - render: 94 port(s), split out of hand_scrd.c, render_draw.c; the original headers are in
 * caelum/port/_split_done/. See port.h for the rules of a port. */

#include "pso_build.h"
#include "port.h"

#include "layout.h"

#define MT_FLAGS   g_u32(ctx, G_GAME_CARD_TEX_MARKS)   /* byte per texture id: bit0 wanted, bit1 loaded, bit2 priority */

#define MT_LOADERS g_u32(ctx, G_GAME_CARD_LOADER_BUFS)   /* 0x50 loader object pointers */

#define MT_IDS     g_u32(ctx, G_GAME_CARD_LOADER_IDS)   /* 0x50 texture ids (-1 = free) */

#include <stdlib.h>

#include <stdio.h>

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

/* ---- callee addresses ---- */
static const u32 K_TObject_Ctor        = PSO3_TObject_Ctor_80134A60;

static const u32 K_Heap_Alloc          = PSO3_Heap_Alloc_80134514;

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

static const u32 K_AePackage_CreateForLang = PSO3_AePackage_CreateForLang;

/* =====================================================================================
 *  TCardModTex (card-module texture streamer), scene tests
 * ===================================================================================== */
static const u32 K_TCardModTex_ReleaseFinishedAeObjects = PSO3_TCardModTex_ReleaseFinishedAeObjects;

static const u32 K_TCardModTex_GetTexIndexForGroup = PSO3_TCardModTex_GetTexIndexForGroup_8022763C;

   /* (group, cardId) -> table index */
static const u32 K_TCardModTex_FindLoaderSlot = PSO3_TCardModTex_FindLoaderSlot_8022766C;

static const u32 K_TCardModTex_GetPendingIoCount = PSO3_TCardModTex_GetPendingIoCount;

static const u32 K_TCardModTex_SetLoaderPriority = PSO3_TCardModTex_SetLoaderPriority;

static const u32 K_TCardTexLoad_Request = PSO3_TCardTexLoad_Request;

static const u32 K_TCardTexLoad_Ctor   = PSO3_TCardTexLoad_Ctor;

static const u32 K_TCardModTex_GetLoadedTexList = PSO3_TCardModTex_GetLoadedTexList_80227EE0;

static const u32 K_Audio_StopAndDeleteObject = PSO3_Audio_StopAndDeleteObject;

static const u32 K_Scene_IsInBattleStage = PSO3_Scene_IsInBattleStage_8022CDD4;

static const u32 K_Battle_IsPlayerActive = PSO3_Battle_IsPlayerActive_801EB9E4;

static const u32 K_Battle_GetPlayerSub8C = PSO3_Battle_GetPlayerSub8C;

static const u32 K_CardRef_ToCardId    = PSO3_CardRef_ToCardId_801E9C00;

static const u32 K_Stub_Nop_E          = PSO3_Stub_Nop_E;

static const u32 K_TCardModTex_AllocTables = PSO3_TCardModTex_AllocTables;

static const u32 K_CardTexAram_LoadPae = PSO3_CardTexAram_LoadPae;

static const u32 K_OperatorNew         = PSO3_OperatorNew_800A5494;

static const u32 K_OperatorDelete      = PSO3_OperatorDelete_800A546C;

static const u32 K_memset              = SDK_memset;

enum { AE_LAYER_VTABLE = VTABLE_TAeLayer, AE_CLIP_VTABLE = 0x8047B8C4, AE_OBJ_VTABLE = VTABLE_TAeObject };

enum { OBJ_VTABLE = 0x18 };   /* every TObject: the vtable pointer */
/* ---- names used by the helpers at the top (the field blocks they belong to are moved up here) ---- */
/* Fields of a figure object (TCFigureCreatureBase and the player / humor figures built on it) */
enum {
    FIG_TREE = 0x34,             /* the model's node tree */
    FIG_FLAGS = 0xB0,            /* bit 4: draw the blended motion pair */
    FIG_FRAME = 0xC0,            /* f32 motion frame */
    FIG_BLEND_MOTION = 0xE4,     /* second motion of the blended pair */
    FIG_MOTION = 0xF8,           /* the current motion */
    FIG_BRIGHTNESS = 0x998,      /* f32 grey level of the humor figure (see GetDrawColor) */
    FIG_FLAGS100 = 0x100,        /* non-zero for a shown figure */
    FIG_LABEL = 0x114,           /* the figure's name label (Ae object) */
    FIG_SLOT = 0x160,            /* s16 card slot the figure shows */
    FIG_COLOR = 0x164,           /* the figure's colour (ARGB) */
    FIG_POS = 0x174,             /* f32 x, y, z */
    FIG_POS_Y = 0x178,
    FIG_POS_Z = 0x17C,
    FIG_ROT = 0x184,             /* three rotation words, FIG_YAW the middle one */
    FIG_YAW = 0x188,
    FIG_OWNER = 0x198,           /* the owning card frame */
    FIG_STATE_FLAGS = 0x19C,     /* bit 0x40: counting */
    FIG_COUNTER = 0x1A0,
    FIG_HOVER_PHASE = 0x1D4,
    FIG_HEIGHT_A = 0x1E8,        /* f32 raise of the draw position */
    FIG_HEAD_OFFSET = 0x210,     /* u16 label offset above the projected head */
    FIG_DAMAGE_LIMIT = 0x212,    /* s16, negative = none */
    FIG_DRAW_FLAGS = 0x216,      /* u16, bit 1: opaque draw mode stays */
    FIG_STATUS = 0x21C,
    FIG_AURA_INDEX = 0x428,      /* which status aura effect is shown next (cycles 0..3) */
    FIG_CELL_FLOOR = 0x16C,      /* f32 floor height of the figure cell */
    FIG_AURA_FX = 0x430,         /* the glow particle object of the status aura (0 = none) */
    FIG_HEIGHT_B = 0x42C,        /* f32 second raise of the draw position */
    FIG_HOVER = 0x41C,
    FIG_NJ_STATE = 0x434,        /* saved Ninja state record (overlay draw) */
    FIG_TRAIL_MARK = 0x460,
    FIG_TRAIL_ANCHOR_X = 0x464,  /* trail anchors, caught up with the targets below */
    FIG_TRAIL_ANCHOR_Y = 0x468,
    FIG_TRAIL_TARGET_X = 0x46C,
    FIG_TRAIL_TARGET_Y = 0x470,
    FIG_TRAIL_COUNT = 0x474,     /* recorded trail points (max 4) */
    FIG_TRAIL_POINTS = 0x478,    /* 4 x 12-byte points */
    FIG_TRAIL_ORIGIN = 0x4DC,    /* the bone-capture origin */
    FIG_FADE = 0x4E8,            /* f32 shadow fade / frame time base */
    FIG_RISE = 0x4EC,            /* f32 how far the figure is raised (0 = resting) */
    FIG_REST_A = 0x4F0,          /* f32 rest-pose measures */
    FIG_REST_B = 0x4F4,
    FIG_APPEAR_TIMER = 0x534,    /* steps since the figure appeared (0x3C = fully scaled) */
    FIG_HUMOR_TEXLIST = 0xCF4,
    FIG_HUMOR_BODY = 0xA1C,      /* body texture block */
    FIG_HUMOR_FACE = 0xB88,      /* face texture block */
    FIG_HUMOR_FLAGS = 0xCFC,     /* state flags (bits 0x78 while loading); non-zero draws the plain motion */
    FIG_HUMOR_MATERIAL = 0x608   /* saved material state */
};


/* Fields of a frame item / Ae frame (TCFrameItem, TCAeFrm; layouts shared by their ports below) */
enum {
    FRM_AE_TABLE = 0x20,
    FRM_AE_SLOT = 0x28,
    FRM_KIND = 0x30,
    FRM_TEXT_BASE = 0x34,
    FRM_TEXT_OFS = 0x38,
    FRM_COLOR_MOD = 0x3C,
    FRM_TARGET_POS = 0x40,
    FRM_LAYOUT_ELEM = 0x4C,
    FRM_PARAM = 0x50,
    FRM_COLOR = 0x54,
    FRM_COLOR_BASE = 0x58,
    FRM_POS = 0x5C,
    FRM_STEPS = 0x68,
    FRM_HIGHLIGHT = 0x6C,
    FRM_OWNER = 0x70,
    FRM_OWNER2 = 0x74,
    FRM_ALPHA = 0x78,
    FRM_RISE = 0x7C,
    FRM_RISE_VEL = 0x80,
    FRM_RISE_ACCEL = 0x84,
    FRM_HELPER_VT = 0x88,
    FRM_AE_OBJ = 0x90,
    FRM_AGE = 0xC6,
    FRM_FADE_LEVEL = 0xC8,
    FRM_DRAW_CARD = 0xCC,
    FRM_HIGHLIGHT_OFF = 0x8C,
    FRM_LAYOUT_FRAME = 0xC4,
    FRM_ANCHOR = 0xD0,
    FRM_XFORM = 0x94,            /* f32 x, y, z of the transformed element */
    FRM_XFORM_Y = 0x98,
    FRM_XFORM_Z = 0x9C,
    FRM_SPRITE_ALPHA = 0x64      /* f32 alpha of the frame sprite */
};

/* frame kinds (FRM_KIND): 0-0x11 are card sprites */
#define FRMKIND_AEOBJ       0x12   /* drives an Ae object */
#define FRMKIND_LAYOUT_TEXT 0x13   /* layout element showing text / a card */
#define FRMKIND_LAYOUT      0x14   /* layout element, synced only */


enum {
    HUDE_CLIP_NAME = 0x04, HUDE_CLIP_FRAME = 0x08, HUDE_ID_MAIN = 0x0C, HUDE_ID_NAME = 0x10, HUDE_ID_FRAME = 0x14,
    HUDE_SCALE = 0x18, HUDE_CARD = 0x1C, HUDE_CARD_IDS = 0x20, HUDE_CARD_IDS_B = 0x22,
    HUDE_TP_SHOWN = 0x2C, HUDE_AP_SHOWN = 0x30, HUDE_HP_SHOWN = 0x34, HUDE_EXTRA_SHOWN = 0x38,
    HUDE_TP_FRAC = 0x3C, HUDE_AP_FRAC = 0x40, HUDE_HP_FRAC = 0x44, HUDE_EXTRA_FRAC = 0x48,
    HUDE_TP_RAW = 0x4C, HUDE_AP_RAW = 0x50, HUDE_HP_RAW = 0x54, HUDE_EXTRA_RAW = 0x58,
    HUDE_TP_TIMER = 0x5C, HUDE_AP_TIMER = 0x60, HUDE_HP_TIMER = 0x64, HUDE_EXTRA_TIMER = 0x68,
    HUDE_SE_DONE = 0x6C, HUDE_SPRING_POS = 0x70, HUDE_SPRING_VEL = 0x74, HUDE_XFORM = 0x78, HUDE_XFORM_Y = 0x7C, HUDE_XFORM_Z = 0x80,
    HUDE_ALPHA = 0xA8, HUDE_EDGE_FADE = 0xAC
};


enum { PTC_STATE = 0x1C, PTC_CLASS = 0x20, PTC_PORTRAIT = 0x24, PTC_FACE = 0x28, PTC_BODY = 0x2C, PTC_MODEL = 0x30, PTC_OWNER = 0x34,
       PTC_OWNER2 = 0x38, PTC_SAVED = 0x3C,
       PTC_OWNER2_FLAGS = 0x4A8, /* state flags of the secondary owner (the primary owner's are FIG_HUMOR_FLAGS) */
       PTC_MODEL_TEX = 0x430 };  /* the model's texture list: 16-byte records, +8 the texture */


enum { BC_PAGE = 0, BC_PAGE_COUNT = 4, BC_FLIP = 8, BC_CARD = 0xC, BC_ZOOM = 0x10, BC_WANTED_PAGE = 0xA0 };


/* virtuals of an Ae object / clip player (vtable at +0) */
enum { AEVT_UPDATE = 0xC };

/* the frame item's helper vtable (FRM_HELPER_VT) */
enum {
    FRMVT_GET_POS = 0xC,            /* (frm, out) the position, 0 when there is none */
    FRMVT_GET_SIZE = 0x18,          /* (frm, out) the virtual size / scale */
    FRMVT_MAY_APPROACH = 0x20,      /* (frm, far, target) whether the position may move toward the target */
    FRMVT_ADJUST_TARGET = 0x30,     /* (frm, pos) adjusts the target position */
    FRMVT_ADJUST_COLOR = 0x34,      /* (frm, colour*) adjusts the colour */
    FRMVT_GET_ALPHA_TARGET = 0x38,  /* (frm, value*) from the frame param, the alpha to approach */
    FRMVT_SET_HIGHLIGHT = 0x44,     /* (frm) takes over the highlight / fade level */
    FRMVT_GET_OWNER_AE = 0x48,      /* (frm) the owner's Ae object (0 = none) */
    FRMVT_GET_TEXT_BOX = 0x4C       /* (frm) the text box of the layout */
};

/* a battle player object (TObject_CallVf12 / Battle_GetPlayerObj): its vtable is at +8, slot 0x14 the phase */
enum { PLAYER_VTABLE = 0x8, VT_PHASE = 0x14 };

/* figure virtuals not named above (offsets into the vtable at OBJ_VTABLE) */
enum { FIGVT_DRAW_PART_A = 0xD8, FIGVT_DRAW_PART_B = 0xDC, FIGVT_GET_OWNER_VALUE = 0xE8, FIGVT_SET_OWNER_STATE = 0x38 };

/* the card slot sub-record (CardSlot_GetSubD8) */
enum {
    SD_TYPE = 0x04,   /* s16 0 = story character, 1 = item / creature */
    SD_GRID_X = 0x19, /* s8 */
    SD_GRID_Y = 0x1A, /* s8 */
    SD_HP = 0x1C,     /* s8 */
    SD_AP = 0x1D,     /* s8 attack points */
    SD_TP = 0x1E,     /* s8 technique points */
    SD_FLAGS = 0x24,  /* u32 state flags (0x2 = guarding) */
    SD_COND = 0x28    /* u32 condition bits */
};

/* card table record fields */
enum { CARDREC_KIND = 0x44, CARDREC_AP = 0x4F, CARDREC_TP = 0x53 };

/* the card-battle host object (TCCardBattle stage) */
enum { HOST_BATTLE_PHASE = 0x5D94, HOST_INTERACTIVE = 0x5DBC, HOST_COUNTDOWN = 0x6800 };

/* the map folder (Obj_GetWord0 of the frame item's TCFrameItem_Get_20) */
enum { MAPF_IDLE = 0xB4, MAPF_COMMITTED_TEAM_A = 0xEC, MAPF_COMMITTED_TEAM_B = 0xF8 };

/* TCFigureHumor: the player it drives (slot number and link) */
enum { HUMOR_PLAYER_SLOT = 0x538, HUMOR_PLAYER_LINK = 0x14 };

/* the overlay figure state (GAME_OVERLAY_FIG, see card_draw.c) */
enum { OVL_BUILD_FLAG = 0x458, OVL_ANCHOR_N = 0x4A8 };

/* TCFigureMotion: the position and rotation it hands to GetPosAndRot */
enum { FIGMOTION_POS = 0x38, FIGMOTION_ROT = 0x5C };

/* a card texture slot (loader object of TCardModTex): state byte (2 = loaded) and the texture list */
enum { TEXSLOT_STATE = 0x24, TEXSLOT_TEXLIST = 0x30 };

/* the texture list context behind NJ_TEXLIST_PTR */
enum { TLCTX_LIST_PTR = 0x20 };

/* the stage's board model (StageComp_AnimModelB): the cell grid, the frame counter, the RGBA table copy */
enum { ANIMB_CELL_POS = 0x10, ANIMB_CELL_ROT = 0xC10, ANIMB_FRAME = 0x1820, ANIMB_RGBA = 0x1810 };

/* Ninja object (NJS_OBJECT): model, first child, next sibling */
enum { NJ_OBJ_MODEL = 0x04 };

/* big card frame: the card-info sub-object's vtable and the polled slot state record */
enum { BC_VTABLE = 0xA8, BC_SLOT_STATE = 0x54 };

/* ---- skipped functions ----
 * none: all 120 functions of the list are ported above (see hand_scrd.rows).
 * Items worth a second look when proving: 0x801AE1E8 (frame leftovers of the table copy), 0x80250E38 (FPR
 * spill words via port_save_fpr; ps1 of f29..f31 is not re-quantised), 0x802A5C40 (large state machine),
 * 0x803167DC (PRS core: per-byte guest calls, ends only on the stream's end flag). */

/* ---- float helpers: the recompiler's own semantics, on register values (doubles) ---- */
static f64 pl(CPUState* c, u32 off) { return (f64)g_f32(c, GUEST_R2 - off); }

static void stfs(CPUState* c, u32 a, f64 v) { union { f32 f; u32 u; } x; x.f = (f32)v; g_w32(c, a, x.u); }

static u32 rd(CPUState* ctx, u32 a) { return mem_read32(ctx, a); }

static void lfs1(CPUState* ctx, u32 a) { const f64 v = (f64)g_f32(ctx, a); ctx->fpr[1] = v; ctx->ps1[1] = v; }

/* open a 0x10 frame saving r31 at +0xC; r31 = v while the callees run */
static u32 frame31(CPUState* ctx, u32 v) {
    const u32 f = port_frame_enter(ctx, 0x10);
    mem_write32(ctx, f + 0xC, ctx->gpr[31]);
    const u32 s31 = ctx->gpr[31];
    ctx->gpr[31] = v;
    return s31;
}

static void leave31(CPUState* ctx, u32 s31) { ctx->gpr[31] = s31; port_frame_leave(ctx, 0x10); }

/* the object's motion drawn with the env-map node callback: flag 4 = the blended pair
 * (Nj_DrawMotionBlendEnvMap(tree, obj + 0xE4, frame)), else Nj_DrawMotionEnvMap(tree, motion, frame)
 * between Nj_SetMotionCallback(cb) and (0) */
static void draw_motion_envmap(CPUState* ctx, u32 obj, u32 cb, bool blend_has_cb) {
    if ((rd(ctx, obj + FIG_FLAGS) & 4) && blend_has_cb) {
        lfs1(ctx, obj + FIG_FRAME);
        guest_call(ctx, NJ_FN_DRAW_MOTION_BLEND_ENVMAP, rd(ctx, obj + FIG_TREE), obj + FIG_BLEND_MOTION);
        return;
    }
    guest_call(ctx, PSO3_Nj_SetMotionCallback, cb);
    lfs1(ctx, obj + FIG_FRAME);
    guest_call(ctx, PSO3_Nj_DrawMotionEnvMap, rd(ctx, obj + FIG_TREE), rd(ctx, obj + FIG_MOTION));
    guest_call(ctx, PSO3_Nj_SetMotionCallback, 0);
}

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

/* one glow pulse of a ready frame: level `lv` (<= the pool's r2-0x425C) to an alpha - below the
 * period r2-0x4264 rising (r2-0x4220 x lv / period + r2-0x4224), above it falling (r2-0x425C -
 * (lv - period) / period) - into register `areg`, then the sine of lv x r2-0x4218 x r2-0x421C (as
 * a Ninja angle) to a scale period x sin + r2-0x425C, and the sprite icon drawn (f1 scale, f2 alpha) */
static void ready_pulse(CPUState* ctx, u32 f, u32 rf, u32 lvreg, u32 areg) {
    R_LFS(2, GUEST_R2 - 0x4264);
    if (ctx->fpr[lvreg] < ctx->fpr[2]) {
        R_FDIVS(1, lvreg, 2); R_LFS(2, GUEST_R2 - 0x4220); R_LFS(0, GUEST_R2 - 0x4224); R_FMADDS(areg, 2, 1, 0);
    } else {
        R_FSUBS(0, lvreg, 2); R_LFS(1, GUEST_R2 - 0x425C); R_FDIVS(0, 0, 2); R_FSUBS(areg, 1, 0);
    }
    R_LFS(0, GUEST_R2 - 0x4218); R_LFS(1, GUEST_R2 - 0x421C); R_FMULS(0, 0, lvreg); R_FMULS(0, 1, 0);
    u64 r = 0;
    if (!ppc_fctiw(ctx, ctx->fpr[0], true, &r)) port_branch("TCardReadyFrame: float conversion refused");
    { union { u64 u; f64 d; } x = { r }; ctx->fpr[0] = x.d; }
    mem_write32(ctx, f + 8, (u32)(r >> 32)); mem_write32(ctx, f + 0xC, (u32)r);
    guest_call(ctx, PSO3_Nj_Sin, (u32)r);
    R_LFS(3, GUEST_R2 - 0x4264); R_FMR(2, areg); R_LFS(0, GUEST_R2 - 0x425C);
    R_FMADDS(1, 3, 1, 0);
    guest_call(ctx, PSO3_TCardReadyFrame_DrawSpriteIcon, rf);
}

/* ---- the projected-shadow setup ---- */

static f64 lfd_at(CPUState* ctx, u32 a) {
    union { u64 u; f64 d; } m = { ((u64)rd(ctx, a) << 32) | rd(ctx, a + 4) };
    return m.d;
}

/* the board for the board-cell lookups: `board`, else the stage's (TObject_CallVf12(stage, -1)) */
static u32 board_or_stage(CPUState* ctx, u32 stage, u32 board) {
    return board ? board : guest_call(ctx, PSO3_TObject_CallVf12, stage, (u32)-1);
}

/* ---- sprite clipping, light colours, the SJIS glyph map, layout number / sprite callbacks ---- */

/* fnmsubs through the recompiler's fused multiply-add: -(a x c - b), single rounding */
static f64 fnmsubs_x(CPUState* ctx, f64 a, f64 c, f64 b) {
    f64 r = 0;
    if (!ppc_fma(ctx, a, c, b, true, true, true, &r)) r = (f64)(f32)-(a * c - b);
    return r;
}

/* ---- the Ae-frame update (frame item motion / colour, the Ae object sync) ---- */

/* a frame's virtual (vtable +0x88) at `off` */
static u32 frm_vfn(CPUState* ctx, u32 frm, u32 off) { return ctx->gpr[12] = rd(ctx, rd(ctx, frm + FRM_HELPER_VT) + off); }

/* the layout half of the Ae-frame update (kinds 0x13 / 0x14): the element (+0x4C) redrawn transformed
 * (TAeLayer_DrawTransformed with +0x94) unless the transform is clean and the layout's frame (+8)
 * already the recorded one (+0xC4); then +0x9C = the layout's +0x20 */
static void aefrm_sync_layout(CPUState* ctx, u32 frm, u32 lay) {
    int redo = 1;
    if (guest_call(ctx, PSO3_TCAeFrm_IsTransformDirty, frm) != 0) {
        const u32 g = guest_call(ctx, PSO3_TCAeFrm_Get8, lay);
        if ((u32)(s32)(s16)mem_read16(ctx, frm + FRM_LAYOUT_FRAME) == g) redo = 0;
    }
    if (redo && guest_call(ctx, PSO3_TAeLayer_DrawTransformed, lay, rd(ctx, frm + FRM_LAYOUT_ELEM), frm + FRM_XFORM) != 0)
        mem_write16(ctx, frm + FRM_LAYOUT_FRAME, (u16)guest_call(ctx, PSO3_TCAeFrm_Get8, lay));
    guest_call(ctx, PSO3_Object_GetFloat20, lay);
    R_STFS(1, frm + FRM_XFORM_Z);
}

/* ---- the first particle element's step ---- */

/* fctiwz fpr[r] in place (ps0 only), the double stored at `at`; the low word */
static u32 fctiwz_to(CPUState* ctx, u32 r, u32 at) {
    u64 v = 0;
    if (!ppc_fctiw(ctx, ctx->fpr[r], true, &v)) port_branch("fctiwz_to: float conversion refused");
    mem_write32(ctx, at, (u32)(v >> 32)); mem_write32(ctx, at + 4, (u32)v);
    return (u32)v;
}

/* the figure's player (TObjPlayer_GetBySlot(+0x538)) when it is the figure's owner (+0x14), else 0 */
static u32 humor_owned_player(CPUState* ctx, u32 o) {
    const u32 p = guest_call(ctx, PSO3_TObjPlayer_GetBySlot, rd(ctx, o + HUMOR_PLAYER_SLOT));
    return p && rd(ctx, o + HUMOR_PLAYER_LINK) == p ? p : 0;
}

/* ---- the creature figure's main render ---- */

/* four colour bytes of `c` (A R G B by `sh`) to floats k x byte + base (unsigned magic GAME_MAGIC_U32_F
 * through the frame words at `mw`, fmadds) stored at `out` */
static void figure_colour(CPUState* ctx, u32 c, u32 f, const u32* mw, const u32* sh, u32 n, u32 out, f64 k, f64 base) {
    const f64 magic = lfd_at(ctx, GAME_MAGIC_U32_F);
    for (u32 i = 0; i < n; i++) {
        mem_write32(ctx, f + mw[i], 0x43300000u); mem_write32(ctx, f + mw[i] + 4, (c >> sh[i]) & 0xFF);
        st_f32(ctx, out + 4 * i, (f32)fmadds_x(ctx, (f64)fs(lfd_at(ctx, f + mw[i]), magic), k, base));
    }
}

/* the dice frame's battle object: TObject_CallVf12(TCFrameItem_Get_20(frm), its slot +0x28) */
static u32 dice_obj(CPUState* ctx, u32 frm) {
    const u32 x = guest_call(ctx, PSO3_TCFrameItem_Get_20, frm);
    return guest_call(ctx, PSO3_TObject_CallVf12, x, (u32)(s32)(s16)mem_read16(ctx, frm + FRM_AE_SLOT));
}

/* a per-slot query on the frame's owner: fn(TCFrameItem_Get_20(frm), slot +0x28) */
static u32 dice_query(CPUState* ctx, u32 frm, u32 fn) {
    const u32 x = guest_call(ctx, PSO3_TCFrameItem_Get_20, frm);
    return guest_call(ctx, fn, x, (u32)(s32)(s16)mem_read16(ctx, frm + FRM_AE_SLOT));
}

/* whether the player's two fields (+0x22C / +0x228 views of the battle object) agree */
static int dice_fields_equal(CPUState* ctx, u32 frm) {
    const u32 a = guest_call(ctx, PSO3_Battle_GetPlayerField22c, dice_obj(ctx, frm), (u32)-1);
    ctx->gpr[28] = a;
    const u32 b = guest_call(ctx, PSO3_AI_Sim_GetPlayerField228, dice_obj(ctx, frm), (u32)-1);
    return b == a;
}

/* the frame's Ae slot is held (TCAeFrm_ReleaseAeSlot) and resolves (Object_GetSlotFromIndex) */
static int dice_slot_ok(CPUState* ctx, u32 frm) {
    return guest_call(ctx, PSO3_TCAeFrm_ReleaseAeSlot, frm) != 0 && guest_call(ctx, PSO3_Object_GetSlotFromIndex, frm) != 0;
}

/* ---- the phase frame update ---- */

/* the phase of the battle slot object `slot` (TObject_CallVf12 of the frame's +0x20 with `i`): its
 * virtual +0x14 (vtable at +8) */
static u32 phase_frame_slot_kind(CPUState* ctx, u32 frm, u32 i) {
    const u32 o = guest_call(ctx, PSO3_TObject_CallVf12, rd(ctx, frm + FRM_AE_TABLE), i);
    ctx->gpr[12] = rd(ctx, rd(ctx, o + PLAYER_VTABLE) + VT_PHASE);
    return guest_call(ctx, ctx->gpr[12], o);
}

/* ---- the creature figure's status aura ---- */

/* a lazily set f32 global (guard byte at +4) */
static void aura_lazy(CPUState* ctx, u32 at, u32 pool) {
    if ((int8_t)mem_read8(ctx, at + 4) == 0) {
        R_LFS(0, GUEST_R2 - pool);
        mem_write8(ctx, at + 4, 1);
        R_STFS(0, at);
    }
}

/* ---- the ready frame update ---- */

static f64 fmsubs_x(CPUState* ctx, f64 a, f64 c, f64 b) {
    f64 r = 0;
    if (!ppc_fma(ctx, a, c, b, true, true, false, &r)) r = (f64)(f32)(a * c - b);
    return r;
}

/* a u8 hold counter: raised (to 0xFA) while `on`, else reset */
static void ready_hold(CPUState* ctx, u32 at, int on) {
    if (!on) { mem_write8(ctx, at, 0); return; }
    const u32 v = mem_read8(ctx, at);
    if (v < 0xFA) mem_write8(ctx, at, (u8)(v + 1));
}

/* the frame colour modulated by `mod`, the pulse (+0x80) reset to r2-0x425C */
static u32 ready_tint(CPUState* ctx, u32 frm, u32 col, u32 mod) {
    col = guest_call(ctx, PSO3_Color_Modulate, col, mod);
    R_LFS(0, GUEST_R2 - 0x425C); R_STFS(0, frm + FRM_RISE_VEL);
    return col;
}

/* an owned Ae object deleted (vtable at +`vt`, slot +8, with 1) and its pointer cleared */
static void ready_delete(CPUState* ctx, u32 at, u32 vt) {
    const u32 o = rd(ctx, at);
    if (o) {
        ctx->gpr[12] = rd(ctx, rd(ctx, o + vt) + 8);
        guest_call(ctx, ctx->gpr[12], o, 1);
    }
    mem_write32(ctx, at, 0);
}

/* ---- the figure idle animation picker ---- */

/* a random idle variant 1..6: rand() x r2-0x42CC x r2-0x42D0 truncated, mod 6, + 1 (the double built at
 * `lo`, the integer stored at `hi`) */
static u32 idle_random(CPUState* ctx, u32 lo, u32 hi) {
    const u32 x = guest_call(ctx, PSO3_rand);
    mem_write32(ctx, lo + 4, x ^ 0x80000000u); mem_write32(ctx, lo, 0x43300000u);
    R_LFS(1, GUEST_R2 - 0x42CC);
    ctx->fpr[3] = lfd_at(ctx, GAME_MAGIC_S32_K);
    ctx->fpr[2] = lfd_at(ctx, lo);
    R_LFS(0, GUEST_R2 - 0x42D0);
    R_FSUBS(2, 2, 3); R_FMULS(1, 1, 2); R_FMULS(0, 0, 1);
    const s32 v = (s32)fctiwz_to(ctx, 0, hi);
    return (u32)(v - port_div(v, 6) * 6 + 1);
}

/* board cell (x, y): its position at +0x10 and rotation at +0xC10 (0xC bytes each, rows of 0xC0) */
static u32 bd_cell(u32 sc, u32 x, u32 y) { return sc + y * 0xC0 + x * 0xC; }

/* Nj_TranslateM(0, f1, f2, f3) with the three registers as set */
static void bd_trans(CPUState* ctx) { guest_call(ctx, PSO3_Nj_TranslateM, 0); }

/* TranslateM(0) by (r2-0x4910, y, r2-0x4910) where y = `pool` (or, with `add_fade`, pool + f1) */
static void bd_lift(CPUState* ctx, u32 pool, int add_fade) {
    R_LFS(0, GUEST_R2 - pool);
    if (add_fade) R_FADDS(2, 0, 1); else R_FMR(2, 0);
    R_LFS(1, GUEST_R2 - 0x4910); R_FMR(3, 1);
    bd_trans(ctx);
}

/* push, move to cell (x, y) and its rotation */
static void bd_at_cell(CPUState* ctx, u32 sc, u32 x, u32 y) {
    guest_call(ctx, PSO3_Nj_PushMatrix);
    const u32 c = bd_cell(sc, x, y);
    guest_call(ctx, PSO3_Nj_Translate, c + ANIMB_CELL_POS);
    guest_call(ctx, PSO3_Nj_RotateXYZ, c + ANIMB_CELL_ROT, 0);
}

/* |sin(angle)| */
static void bd_abs_sin(CPUState* ctx, u32 ang) {
    guest_call(ctx, PSO3_Nj_Sin, ang);
    guest_call(ctx, PSO3_fabsf);
}

/* a pulsing colour: the lerp of two GAME_BOARD_FX colours by |sin(speed x frame)| */
static u32 bd_pulse(CPUState* ctx, u32 sc, u32 speed, u32 a, u32 b) {
    bd_abs_sin(ctx, rd(ctx, GAME_BOARD_FX + speed) * rd(ctx, sc + ANIMB_FRAME));
    return guest_call(ctx, PSO3_Color_LerpARGB, rd(ctx, GAME_BOARD_FX + a), rd(ctx, GAME_BOARD_FX + b));
}

/* a board model's entry (BinModel_GetEntry) model pointer (+4) */
static u32 bd_model(CPUState* ctx, u32 res, u32 i) { return rd(ctx, guest_call(ctx, PSO3_BinModel_GetEntry, res, i) + 4); }

/* the texture list of board model i */
static void bd_texlist(CPUState* ctx, u32 res, u32 i) {
    guest_call(ctx, PSO3_Nj_SetTexList, guest_call(ctx, PSO3_BinModel_GetEntryAux0C, res, i));
}

/* ---- the battle HUD set-card entry ---- */

/* `v` (at `at`) eased toward `to` by `rate`: v + rate x (to - v) */
static void hud_ease(CPUState* ctx, u32 at, u32 to, u32 rate) {
    R_LFS(2, at); R_LFS(0, to); R_LFS(1, rate);
    R_FSUBS(0, 0, 2); R_FMADDS(0, 1, 0, 2); R_STFS(0, at);
}

/* clip slot `obj` (id at `id`) switched to clip `want` from battle resource 0xD: the old player deleted
 * (virtual +8, 1); a negative id only recorded; a new TAeAnimClipPlayer_Ctor2 (mode 0x10) recorded once
 * made. `se`: the 0x51457 sound when a clip appears where there was none */
static void hud_clip(CPUState* ctx, u32 obj, u32 id, s32 want, int se) {
    if ((s32)rd(ctx, id) == want) return;
    const u32 o = rd(ctx, obj);
    if (o) {
        ctx->gpr[12] = rd(ctx, rd(ctx, o) + 8);
        guest_call(ctx, ctx->gpr[12], o, 1);
        mem_write32(ctx, obj, 0);
    }
    const u32 res = guest_call(ctx, PSO3_BattleRes_GetLazy, 0xD, 1);
    ctx->gpr[14] = res;
    if (res == 0) return;
    if (want < 0) { mem_write32(ctx, id, (u32)want); return; }
    u32 m = guest_call(ctx, PSO3_SysAlloc, 0x88);
    if (m) m = guest_call(ctx, PSO3_TAeAnimClipPlayer_Ctor2, m, res, (u32)want, 0x10, 1);
    mem_write32(ctx, obj, m);
    if (rd(ctx, obj) == 0) return;
    if (se && (s32)rd(ctx, id) < 0) guest_call(ctx, PSO3_SE_Play, 0x51457, 0, 0, 0);
    mem_write32(ctx, id, (u32)want);
}

/* a clip player placed: tint (alpha x the entry alpha +0xA8 x the edge fade f31, applied to `tint_to`
 * as the original does), position (pos x, y), depth pos z, scale (f27, f28), then updated (virtual +0xC) */
static void hud_place(CPUState* ctx, u32 e, u32 o, u32 tint_to, u32 buf, u32 pos) {
    R_LFS(1, GUEST_R2 - 0x3E30);
    R_STFS(1, buf); R_STFS(1, buf + 4); R_STFS(1, buf + 8); R_STFS(1, buf + 0xC);
    R_LFS(0, e + HUDE_ALPHA); R_FMULS(0, 0, 31); R_FMULS(0, 1, 0); R_STFS(0, buf);
    guest_call(ctx, PSO3_AeObj_UpdateParticleCtrl34, tint_to, buf);
    R_LFS(1, pos); R_LFS(2, pos + 4);
    guest_call(ctx, PSO3_CardObj_SetXY18, rd(ctx, o));
    R_LFS(1, pos + 8);
    guest_call(ctx, PSO3_Ae_SetF20, rd(ctx, o));
    R_FMR(1, 27); R_FMR(2, 28);
    guest_call(ctx, PSO3_CardObj_SetScale28, rd(ctx, o));
    const u32 p = rd(ctx, o);
    ctx->gpr[12] = rd(ctx, rd(ctx, p) + AEVT_UPDATE);
    guest_call(ctx, ctx->gpr[12], p);
}

/* the int-to-float of a signed value staged at `at` (magic GAME_MAGIC_S32_O in f3) into f`r` */
static void hud_s2f(CPUState* ctx, u32 at, s32 v, u32 r) {
    mem_write32(ctx, at, 0x43300000u); mem_write32(ctx, at + 4, (u32)v ^ 0x80000000u);
    ctx->fpr[r] = lfd_at(ctx, at);
    R_FSUBS(r, r, 3);
}

/* the random sound `id` + `add`, variant rand() x r2-0x3E24 x `scale` (Object_CreateWithVec3WithAlloc) */
static void hud_rand_se(CPUState* ctx, u32 f, u32 id, u32 scale, u32 add) {
    const u32 x = guest_call(ctx, PSO3_rand);
    mem_write32(ctx, f + 0x7C, x ^ 0x80000000u); mem_write32(ctx, f + 0x78, 0x43300000u);
    ctx->fpr[2] = lfd_at(ctx, GAME_MAGIC_S32_O);
    R_LFS(1, GUEST_R2 - 0x3E24);
    ctx->fpr[0] = lfd_at(ctx, f + 0x78);
    R_FSUBS(2, 0, 2); R_LFS(0, scale);
    R_FMULS(1, 1, 2); R_FMULS(0, 0, 1);
    guest_call(ctx, PSO3_Object_CreateWithVec3WithAlloc, id, fctiwz_to(ctx, 0, f + 0x70) + add, 0);
}

/* the stat panel of the main clip (0x217 title `title`, values 0x213 / 0x214, gauge 0x215 at `gauge`,
 * number 0x216 = `num`) */
static void hud_stat(CPUState* ctx, u32 o, u32 title, u32 gauge, u32 num) {
    guest_call(ctx, PSO3_LayoutElem_SetTextByIndex, rd(ctx, o), 0x217, title);
    guest_call(ctx, PSO3_LayoutElem_SetTextByIndex, rd(ctx, o), 0x213, 0x82);
    guest_call(ctx, PSO3_LayoutElem_SetTextByIndex, rd(ctx, o), 0x214, 0x83);
    R_LFS(1, gauge);
    guest_call(ctx, PSO3_LayoutElem_SetDrawCallback_Thunk15, rd(ctx, o), 0x215, 0xE0);
    guest_call(ctx, PSO3_LayoutElem_SetDrawCallback_Thunk, rd(ctx, o), 0x216, 0xD0, num, 0);
}

/* ---- the battle HUD set-card row layout ---- */

/* the signed int `v` as a float (GAME_MAGIC_S32_O) through the double at `at` */
static f64 row_s2f(CPUState* ctx, u32 at, s32 v) {
    mem_write32(ctx, at, 0x43300000u); mem_write32(ctx, at + 4, (u32)v ^ 0x80000000u);
    ctx->fpr[0] = lfd_at(ctx, at);
    ctx->fpr[1] = lfd_at(ctx, GAME_MAGIC_S32_O);
    R_FSUBS(0, 0, 1);
    return ctx->fpr[0];
}

/* the row scroll that brings x (f`xr`) inside the visible band (GAME_HUD_EDGE_CENTRE +/- r2-0x3E48 x
 * the column step GAME_HUD_EDGE_SPAN, margin r2-0x3E3C, entry width r2-0x3E40): whole columns
 * (divw of the overshoot by the step, + 1), positive when x is left of the band, negative when right.
 * Result in f10 (unchanged when x is inside) */
static void row_scroll(CPUState* ctx, u32 f, u32 xr) {
    R_LFS(6, GAME_HUD_EDGE_SPAN); R_LFS(0, GUEST_R2 - 0x3E48);
    R_FMULS(8, 0, 6); R_LFS(9, GAME_HUD_EDGE_CENTRE);
    R_LFS(3, GUEST_R2 - 0x3E3C);
    R_FSUBS(7, 9, 8); R_FSUBS(0, 7, 3);
    if (ctx->fpr[xr] < ctx->fpr[0]) {
        R_LFS(1, GUEST_R2 - 0x3E40);
        const s32 step = (s32)fctiwz_to(ctx, 6, f + 0x30);
        R_FNEG(2, xr); R_FSUBS(1, 7, 1); R_FSUBS(0, 1, 3); R_FADDS(0, 2, 0);
        const s32 t = (s32)fctiwz_to(ctx, 0, f + 0x28);
        row_s2f(ctx, f + 0x38, port_div(t, step) + 1);
        R_FMULS(10, 6, 0);
    }
    R_FADDS(0, 9, 8); R_LFS(1, GUEST_R2 - 0x3E3C); R_FADDS(0, 1, 0);
    if (ctx->fpr[xr] > ctx->fpr[0]) {
        R_FSUBS(1, xr, 0);
        const s32 step = (s32)fctiwz_to(ctx, 6, f + 0x30);
        const s32 t = (s32)fctiwz_to(ctx, 1, f + 0x38);
        row_s2f(ctx, f + 0x28, port_div(t, step) + 1);
        R_FMULS(0, 6, 0); R_FNEG(10, 0);
    }
}

/* ---- the dice charge gauge ---- */

/* the frame item's animation plays (AnimCtl_IsPlayingAndGetSub20) and its object's +0x14 bit 0 is clear */
static int dc_anim_busy(CPUState* ctx, u32 d) {
    if (guest_call(ctx, PSO3_AnimCtl_IsPlayingAndGetSub20, guest_call(ctx, PSO3_TCFrameItem_Get_20, d)) == 0) return 0;
    const u32 sub = guest_call(ctx, PSO3_Obj_GetSub20, guest_call(ctx, PSO3_TCFrameItem_Get_20, d));
    return !(guest_call(ctx, PSO3_Object_Get14, sub) & 1);
}

/* ---- the player texture controller ---- */

/* a texture stage: with no loader in `slot`, a TCCPlayerTexLoad (0x44 bytes, Heap_Alloc) requests texture
 * `get`(ctl) into the slot - refused, it is deleted (virtual +8 of its +0x18 table, 1) and the slot
 * cleared; with one, the state moves to `next` once it has loaded (Object_GetSub2cIfMode2) */
static void ptc_load(CPUState* ctx, u32 c, u32 slot, u32 get, u32 next) {
    if (rd(ctx, slot) == 0) {
        u32 m = guest_call(ctx, PSO3_Heap_Alloc, 0x44);
        if (m) m = guest_call(ctx, PSO3_TCCPlayerTexLoad_Ctor, m, c);
        mem_write32(ctx, slot, m);
        const u32 id = guest_call(ctx, get, c);
        if (guest_call(ctx, PSO3_TCCPlayerTexLoad_Request, rd(ctx, slot), id, slot) == 0) {
            const u32 o = rd(ctx, slot);
            if (o) { ctx->gpr[12] = rd(ctx, rd(ctx, o + OBJ_VTABLE) + 8); guest_call(ctx, ctx->gpr[12], o, 1); }
            mem_write32(ctx, slot, 0);
        }
    } else if (guest_call(ctx, PSO3_Object_GetSub2cIfMode2, rd(ctx, slot)) != 0) mem_write32(ctx, c + PTC_STATE, next);
}

/* a ready texture (`ready`(ctl): two words) into `dst`, clearing `bit` of the flag word */
static void ptc_apply(CPUState* ctx, u32 c, u32 ready, u32 dst, u32 flags, u32 bit) {
    const u32 t = guest_call(ctx, ready, c);
    if (!t) return;
    mem_write32(ctx, dst, rd(ctx, t)); mem_write32(ctx, dst + 4, rd(ctx, t + 4));
    mem_write32(ctx, flags, rd(ctx, flags) & ~bit);
}

/* ---- the turn banner ---- */

/* turn_name(w, slot, p): fills the turn banner's layout (+0x90) name slot with player p: the participating
 * text 0x92 for a participating player, else the seat badge kind 0x30B + 4 * seat */
static void turn_name(CPUState* ctx, u32 w, u32 slot, u32 p) {
    if (guest_call(ctx, PSO3_Battle_IsPlayerParticipating, p) != 0)
        guest_call(ctx, PSO3_LayoutElem_SetTextByIndex, rd(ctx, w + FRM_AE_OBJ), slot, 0x92);
    else
        guest_call(ctx, PSO3_LayoutElem_SetKind2, rd(ctx, w + FRM_AE_OBJ), slot,
                   ((u32)(s32)(s16)guest_call(ctx, PSO3_Card_GetSeatIndex, p) << 2) + 0x30B);
}

/* ---- the big card's flip ---- */

/* bc_vt(w, off): loads the big card frame's virtual `off` (vtable +0xA8) into r12 and returns it */
static u32 bc_vt(CPUState* ctx, u32 w, u32 off) {
    return ctx->gpr[12] = rd(ctx, rd(ctx, w + BC_VTABLE) + off);
}

/* bc_refill(w, f): copies the polled slot state (f+0x1C) into the frame (+0x54) and refreshes the page count
 * (+4, CardInfoPanel_Fill, at least 1), pulling the current page (+0) back inside it */
static void bc_refill(CPUState* ctx, u32 w, u32 f) {
    guest_call(ctx, PSO3_CardSlotState_Copy, w + BC_SLOT_STATE, f + 0x1C);
    mem_write32(ctx, w + BC_PAGE_COUNT, guest_call(ctx, PSO3_CardInfoPanel_Fill, f + 0x1C, 0, 0, 0));
    if ((s32)rd(ctx, w + 4) <= 1) mem_write32(ctx, w + 4, 1);
    if ((s32)rd(ctx, w) > (s32)rd(ctx, w + 4)) mem_write32(ctx, w, rd(ctx, w + 4));
}

/* ---- the one-line battle frame's text (timer / turn name) ---- */

/* ol_vt(holder, off): the frame's virtual functions sit in pointer fields ([obj+8] for the shown
 * player's wrapper, [self+0x88] the layout); load the callee's address into r12 and return it */
static u32 ol_vt(CPUState* ctx, u32 holder, u32 off) {
    return ctx->gpr[12] = rd(ctx, rd(ctx, holder) + off);
}

/* ---- the pre-dice pose banner (the pose overlay over a deck) -
 * RETRY 2 (cont. 107): per-callee bisection ---- */

/* pd_i2d(ctx, at, v): an s32 as a double the original's way (the 0x4330 magic with its sign half
 * toggled in the frame's slot `at`, minus the magic constant at GAME_PREDICE_MAGIC) */
static f64 pd_i2d(CPUState* ctx, u32 at, u32 v) {
    mem_write32(ctx, at, 0x43300000u);
    mem_write32(ctx, at + 4, v ^ 0x80000000u);
    return lfd_at(ctx, at) - lfd_at(ctx, GAME_PREDICE_MAGIC);
}

/* pd_tint(ctx, self, f): the sprite bytes -> 4 floats (/ 255), array at f+0x14, to the card-2
 * layer via PSO3_AeObj_UpdateParticleCtrl34 (original 0x802AB628..0x802AB6B0) */
static void pd_tint(CPUState* ctx, u32 self, u32 f) {
    const u32 c = rd(ctx, self + FRM_COLOR);
    const f64 dv = (f64)g_f32(ctx, GAME_PREDICE_TINT_DIV);
    st_f32(ctx, f + 0x14, (f32)(pd_i2d(ctx, f + 0x28, c >> 24) / dv));
    st_f32(ctx, f + 0x18, (f32)(pd_i2d(ctx, f + 0x30, (c >> 16) & 0xFF) / dv));
    st_f32(ctx, f + 0x1C, (f32)(pd_i2d(ctx, f + 0x38, (c >> 8) & 0xFF) / dv));
    st_f32(ctx, f + 0x20, (f32)(pd_i2d(ctx, f + 0x40, c & 0xFF) / dv));
    guest_call(ctx, PSO3_AeObj_UpdateParticleCtrl34, rd(ctx, self + FRM_AE_OBJ), f + 0x14);
}

/* TCardModTex fields (self = the streamer object; +0x18 is the vtable of every TObject) */
enum {
    MT_PARENT = 0x00,           /* copied from r13-0x6D90 by the ctor */
    MT_ROOM_VIEW = 0x11C,       /* cleared by the ctor */
    MT_WORK_BIG = 0x120,        /* 0x1600-byte work area */
    MT_WORK_SMALL = 0x124,      /* 0x200-byte work area */
    MT_UNKNOWN_128 = 0x128,     /* cleared by the ctor */
    MT_FRAMES = 0x12C,          /* frames updated */
    MT_PENDING = 0x130,         /* loads still pending after the last update */
    MT_FLOATS = 0x134,          /* four f32 set to 1.0 by the ctor (0x134..0x140) */
    MT_PACKAGES = 0x144         /* one package object per table row (6 words) */
};

/* small-data (r13) slots of the three tables: texture marks, loader objects, loader texture ids,
 * and the "rebuild requested" flag */
enum {
    MT_SLOT_MARKS = -0x4494,
    MT_SLOT_LOADERS = -0x4490,
    MT_SLOT_IDS = -0x448C,
    MT_REBUILD = -0x4498,
    MT_SLOT_SELF = -0x6D90
};

#define MT_OVERLAY_SLOTS 10          /* request slots at G_GAME_CARD_OVERLAYS (stride 0xC: kind, card id, ...) */
#define MT_CARD_COUNT    0x30C       /* card ids below this have textures */
#define MT_TEX_COUNT     0x137B      /* size of the texture mark table */
#define MT_LOADER_COUNT  0x50        /* loader slots */
#define MT_ROW_NAMES     G_RES_IDS_TABLE /* 6 package names */
#define MT_ROW_FLAGS     G_RES_FLAGS_TABLE /* 6 row flags: 2 ARAM PAE, 4 enabled, 8 language variant */

/* PSO3_TCardModTex_Update(this) (original: 0x8022588C, 221 ins): per-frame update of the card texture
 * streamer.  Releases finished AE objects, then (when the three tables exist) marks the textures the
 * 10 request slots at 0x80477458 (kind 1..2, card id < 0x30C) and, in a battle stage, the 4 players'
 * active cards want (flag bit 0, unless already loaded: bit 1).  When a rebuild was requested
 * (r13-0x4498): loaders whose texture is no longer wanted are stopped and deleted, loaded ones get
 * flag bit 1; then each wanted texture without a loader gets one (TCardTexLoad_Ctor / Request;
 * priority 0 for flag bit 2 or ids 0xD59..0x1068) - only while nothing is pending.  +0x12C counts
 * frames, +0x130 the pending loads.  Streams files (host-side I/O through the loaders). */
void port_TCardModTex_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    /* step 1: let finished AE objects go */
    guest_call(ctx, K_TCardModTex_ReleaseFinishedAeObjects, self);
    if (MT_LOADERS != 0 && MT_FLAGS != 0 && MT_IDS != 0) {
    /* step 2: mark the textures of the 10 sprite request slots as wanted (bit 0) unless already loaded (bit 1) */
        for (u32 i = 0; i < MT_OVERLAY_SLOTS; i++) {
            const u32 e = G_GAME_CARD_OVERLAYS + i * 0xC;
            const s32 kind = g_s32(ctx, e), card = g_s32(ctx, e + 4);
            if (kind >= 1 && kind < 3 && card >= 0 && card < MT_CARD_COUNT) {
                const s32 idx = (s32)guest_call(ctx, K_TCardModTex_GetTexIndexForGroup, (u32)(kind - 1), (u32)card);
                if (idx >= 0) {
                    const u32 b = g_u8(ctx, MT_FLAGS + (u32)idx);
                    if ((b & 2) == 0) g_w8(ctx, MT_FLAGS + (u32)idx, b | 1);
                }
            }
        }
    /* step 3: in a battle stage the 4 players' active cards want their textures too */
        if (guest_call(ctx, K_Scene_IsInBattleStage) != 0) {
            for (u32 p = 0; p < 4; p++) {
                if (guest_call(ctx, K_Battle_IsPlayerActive, p) == 0) continue;
                const u32 sub = guest_call(ctx, K_Battle_GetPlayerSub8C, (u32)(s32)(s16)p);
                if (sub == 0) continue;
                const s32 ref = g_s16(ctx, sub);
                if (ref == -1) continue;
                const u32 r = guest_call(ctx, K_CardRef_ToCardId, (u32)ref);
                const s32 id16 = (s16)r;
                if (id16 == -1 || id16 >= MT_CARD_COUNT || id16 < 0) continue;
                const s32 idx = (s32)guest_call(ctx, K_TCardModTex_GetTexIndexForGroup, 1, (u32)id16);
                if (idx < 0) continue;
                const u32 b = g_u8(ctx, MT_FLAGS + (u32)idx);
                if ((b & 2) == 0) g_w8(ctx, MT_FLAGS + (u32)idx, b | 1);
            }
        }
    }
    /* step 4: count the frame, reset the pending count */
    g_w32(ctx, self + MT_FRAMES, g_u32(ctx, self + MT_FRAMES) + 1);
    g_w32(ctx, self + MT_PENDING, 0);
    if (g_s32(ctx, SMALL_DATA(MT_REBUILD)) != 0 && MT_LOADERS != 0 && MT_FLAGS != 0 && MT_IDS != 0) {
    /* step 5 (only when a rebuild was requested): drop loaders whose texture is no longer wanted, mark finished ones loaded */
        u32 pending = 0, released = 0;
        for (u32 i = 0; i < MT_LOADER_COUNT; i++) {
            const u32 obj = g_u32(ctx, MT_LOADERS + i * 4);
            if (obj == 0) continue;
            const s32 id = g_s32(ctx, MT_IDS + i * 4);
            if (id < 0 || id >= MT_TEX_COUNT) continue;
            if ((g_u8(ctx, MT_FLAGS + (u32)id) & 1) == 0) {
                guest_call(ctx, K_Audio_StopAndDeleteObject, obj);
                g_w32(ctx, MT_LOADERS + i * 4, 0);
                released++;
                g_w32(ctx, MT_IDS + i * 4, 0xFFFFFFFFu);
            } else if (guest_call(ctx, K_TCardModTex_GetLoadedTexList, obj) == 0) {
                pending++;
            } else {
                g_w8(ctx, MT_FLAGS + (u32)id, g_u8(ctx, MT_FLAGS + (u32)id) | 2);
            }
        }
    /* step 6: start a loader for each wanted texture without one (only while nothing is pending or released this round), then clear the wanted bit */
        for (u32 id = 0; id < MT_TEX_COUNT; id++) {
            if (g_u8(ctx, MT_FLAGS + id) & 1) {
                if ((s32)guest_call(ctx, K_TCardModTex_FindLoaderSlot, id) < 0 && pending == 0 && released == 0 &&
                    (s32)guest_call(ctx, K_TCardModTex_GetPendingIoCount) <= 0) {
                    const s32 slot = (s32)guest_call(ctx, K_TCardModTex_FindLoaderSlot, 0xFFFFFFFFu);
                    if (slot >= 0) {
                        const u32 off = (u32)slot * 4;
                        u32 p = guest_call(ctx, K_Heap_Alloc, 0x54);
                        if (p != 0) p = guest_call(ctx, K_TCardTexLoad_Ctor, p, self);
                        g_w32(ctx, MT_LOADERS + off, p);
                        const u32 ld = g_u32(ctx, MT_LOADERS + off);
                        if (ld != 0) {
                            const u32 fl = g_u8(ctx, MT_FLAGS + id);
                            if ((fl & 4) != 0 || (id >= 0xd59 && id <= 0x1068))
                                guest_call(ctx, K_TCardModTex_SetLoaderPriority, ld, 0);
                            const u32 slotAddr = MT_LOADERS + off;
                            if (guest_call(ctx, K_TCardTexLoad_Request, g_u32(ctx, slotAddr), id, slotAddr) == 0) {
                                const u32 o = g_u32(ctx, MT_LOADERS + off);
                                if (o != 0) {
                                    const u32 fn = g_u32(ctx, g_u32(ctx, o + OBJ_VTABLE) + 8);
                                    ctx->gpr[12] = fn;
                                    guest_call(ctx, fn, o, 1);
                                }
                                g_w32(ctx, MT_LOADERS + off, 0);
                            } else {
                                pending++;
                                g_w32(ctx, MT_IDS + off, id);
                            }
                        }
                    }
                }
            }
            g_w8(ctx, MT_FLAGS + id, g_u8(ctx, MT_FLAGS + id) & ~1u);
        }
    /* remember how many loads are still pending */
        g_w32(ctx, self + MT_PENDING, pending);
    }
    /* the rebuild request is consumed */
    g_w32(ctx, SMALL_DATA(MT_REBUILD), 0);
}

/* PSO3_TCardModTex_Ctor(this, owner, mode) (original: 0x80227458, 121 ins): TObject_Ctor, vtable
 * 0x80478348, +0 = r13-0x6D90, clears the frame counters (+0x12C / +0x130), allocates the tables
 * (AllocTables) and, for the six 16-byte-stride table rows (names at 0x80477420, flags at 0x8047743C),
 * sets / clears flag 4 from `mode` (1 -> mask 0x10, 2 -> 0x20, else 0x70) and loads each enabled
 * row's package: ARAM load of the PAE (flag 2; 8 chooses the language variant) or an AE package
 * (CreateForLang for flag 8, else AePackage_Ctor) into this+0x144+row*4.  Registers itself in
 * r13-0x4488 when none is, and allocates its 0x1600- and 0x200-byte work areas (+0x120 / +0x124). */
void port_TCardModTex_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const s32 mode = (s32)ctx->gpr[5];
    /* base object, our vtable, parent from the small-data slot */
    guest_call(ctx, K_TObject_Ctor, self);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TCardModTex);
    g_w32(ctx, self + MT_PARENT, g_u32(ctx, SMALL_DATA(MT_SLOT_SELF)));
    guest_call(ctx, K_Stub_Nop_E);
    g_w32(ctx, self + MT_PENDING, 0);
    g_w32(ctx, self + MT_FRAMES, 0);
    /* tables for texture marks / loaders / ids */
    guest_call(ctx, K_TCardModTex_AllocTables);
    /* mode picks which table rows may be enabled: 1 -> 0x10, 2 -> 0x20, else 0x70 */
    u32 mask;
    if (mode == 2) mask = 0x20;
    else if (mode > 2) mask = 0x70;
    else if (mode >= 1) mask = 0x10;
    else mask = 0x70;
    const u32 names = MT_ROW_NAMES, flags = MT_ROW_FLAGS;
    /* per row: set or clear the enabled bit (4), then load an enabled row's package */
    for (u32 k = 0; k < 6; k++) {
        const u32 o = k * 4;
        const u32 name = g_u32(ctx, names + o);
        if (name != 0 && (mask & g_u32(ctx, flags + o)) != 0)
            g_w32(ctx, flags + o, g_u32(ctx, flags + o) | 4);
        else
            g_w32(ctx, flags + o, g_u32(ctx, flags + o) & ~4u);
        const u32 f = g_u32(ctx, flags + o);
        if ((f & 4) == 0) {
            g_w32(ctx, self + MT_PACKAGES + o, 0);
        } else if (f & 2) {
            guest_call(ctx, K_CardTexAram_LoadPae, name, (f & 8) ? 1u : 0u, 5);
            g_w32(ctx, self + MT_PACKAGES + o, 0);
        } else {
            u32 p;
            if (f & 8) {
                p = guest_call(ctx, K_AePackage_CreateForLang, self, name, 1, 5);
            } else {
                p = guest_call(ctx, K_Heap_Alloc, 0x5c);
                if (p != 0) p = guest_call(ctx, PSO3_AePackage_Ctor, p, self, g_u32(ctx, names + o), 1);
            }
            g_w32(ctx, self + MT_PACKAGES + o, p);
        }
    }
    /* register as the global sprite view if none is set, allocate the work areas, init the four floats */
    if (g_u32(ctx, G_GAME_SPRITE_VIEW) == 0) g_w32(ctx, G_GAME_SPRITE_VIEW, self);
    g_w32(ctx, self + MT_UNKNOWN_128, 0);
    g_w32(ctx, self + MT_WORK_BIG, guest_call(ctx, K_OperatorNew, 0x1600));
    g_w32(ctx, self + MT_WORK_SMALL, guest_call(ctx, K_OperatorNew, 0x200));
    g_w32(ctx, self + MT_ROOM_VIEW, 0);
    const f64 f0 = pl(ctx, 0x4208);   /* f32 1.0 */
    stfs(ctx, self + MT_FLOATS, f0);
    stfs(ctx, self + MT_FLOATS + 4, f0);
    stfs(ctx, self + MT_FLOATS + 8, f0);
    stfs(ctx, self + MT_FLOATS + 12, f0);
    ctx->gpr[3] = self;
}

/* PSO3_TCardModTex_AllocTables() (original: 0x802277BC, 82 ins): frees the three tables (r13-0x4494
 * 0x137B-byte flag table, r13-0x4490 and r13-0x448C 0x140-byte tables) when present, allocates fresh
 * ones; on success zeroes the first two, fills the id table with -1 (0x50 words) and returns 1; if any
 * allocation failed frees what was allocated and returns 0. */
void port_TCardModTex_AllocTables(CPUState* ctx) {
    /* free the old tables */
    static const s32 slots[3] = { MT_SLOT_MARKS, MT_SLOT_LOADERS, MT_SLOT_IDS };
    for (int i = 0; i < 3; i++) {
        const u32 p = g_u32(ctx, SMALL_DATA(slots[i]));
        if (p != 0) {
            guest_call(ctx, K_OperatorDelete, p);
            g_w32(ctx, SMALL_DATA(slots[i]), 0);
        }
    }
    /* allocate the new ones */
    g_w32(ctx, G_GAME_CARD_TEX_MARKS, guest_call(ctx, K_OperatorNew, MT_TEX_COUNT));
    g_w32(ctx, G_GAME_CARD_LOADER_BUFS, guest_call(ctx, K_OperatorNew, 0x140));
    const u32 c = guest_call(ctx, K_OperatorNew, 0x140);
    g_w32(ctx, G_GAME_CARD_LOADER_IDS, c);
    if (c != 0 && g_u32(ctx, G_GAME_CARD_TEX_MARKS) != 0 && g_u32(ctx, G_GAME_CARD_LOADER_BUFS) != 0) {
    /* all allocated: clear the marks and loaders, ids = -1 (free), return 1 */
        guest_call(ctx, K_memset, g_u32(ctx, G_GAME_CARD_TEX_MARKS), 0, MT_TEX_COUNT);
        guest_call(ctx, K_memset, g_u32(ctx, G_GAME_CARD_LOADER_BUFS), 0, 0x140);
        for (u32 i = 0; i < MT_LOADER_COUNT; i++) g_w32(ctx, g_u32(ctx, G_GAME_CARD_LOADER_IDS) + i * 4, 0xFFFFFFFFu);
        ctx->gpr[3] = 1;
        return;
    }
    /* an allocation failed: free what exists, return 0 */
    static const s32 order[3] = { MT_SLOT_IDS, MT_SLOT_MARKS, MT_SLOT_LOADERS };
    for (int i = 0; i < 3; i++) {
        const u32 p = g_u32(ctx, SMALL_DATA(order[i]));
        if (p != 0) {
            guest_call(ctx, K_OperatorDelete, p);
            g_w32(ctx, SMALL_DATA(order[i]), 0);
        }
    }
    ctx->gpr[3] = 0;
}


/* figure virtuals (offsets into the vtable at OBJ_VTABLE) */
enum { FIGVT_TICK_BEGIN = 0xA8, FIGVT_TICK_END = 0xAC, FIGVT_GET_COLOR = 0xD4 };

/* The card draw state record (CardDraw_EndState) */
enum {
    CDS_OPEN = 0x00,             /* a 2D draw is open */
    CDS_BLEND_CHANGED = 0x08,    /* the colour blend was changed from the default */
    CDS_FLAGS = 0x10             /* bits 0x18000 are masked off before the stub call */
};

/* PSO3_TCFigureCreatureBase_DrawMotionEnvMap(obj) (original: 0x800A0690): the alternative rotation
 * interpolation on, the motion drawn (the single one with NJ_ENVMAP_MOTION_HOOK as the motion
 * callback), Nj_SetBlendSrcAlpha, the interpolation off */
void port_TCFigureCreatureBase_DrawMotionEnvMap(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    const u32 s31 = frame31(ctx, obj);
    /* rotation interpolation on, draw with the env-map callback, restore */
    guest_call(ctx, PSO3_Nj_MotionRotAltInterpOn);
    draw_motion_envmap(ctx, obj, rd(ctx, NJ_ENVMAP_MOTION_HOOK), true);
    guest_call(ctx, PSO3_Nj_SetBlendSrcAlpha);
    guest_call(ctx, PSO3_Nj_MotionRotAltInterpOff);
    leave31(ctx, s31);
}

/* PSO3_CardDraw_EndState(state) (original: 0x802219F8): when a 2D draw is open (+0): it is ended
 * (Nj_2DEnd 0x80391FB8) and +0 cleared; a changed blend (+8) goes back to the default (src 8 / dst
 * 6) and +8 cleared; PSO3_Stub_Nop_BZ(+0x10 without bits 0x18000) */
void port_CardDraw_EndState(CPUState* ctx) {
    const u32 st = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x10);
    mem_write32(ctx, f + 0xC, ctx->gpr[31]);
    const u32 s31 = ctx->gpr[31];
    ctx->gpr[31] = st;
    ctx->gpr[0] = mem_read32(ctx, st + CDS_OPEN);
    if (ctx->gpr[0]) {
    /* close the open 2D draw */
        guest_call(ctx, NJ_FN_2D_END_B);
        mem_write32(ctx, st + CDS_OPEN, 0);
        if (mem_read32(ctx, st + CDS_BLEND_CHANGED)) {
            /* put the default blend back (src 8, dst 6) */
            guest_call(ctx, PSO3_Nj_ColorBlendingMode, 0, 8);
            guest_call(ctx, PSO3_Nj_ColorBlendingMode, 1, 6);
            mem_write32(ctx, st + CDS_BLEND_CHANGED, 0);
        }
    /* a stub is told the flags without bits 0x18000 */
        ctx->gpr[0] = mem_read32(ctx, st + CDS_FLAGS);
        guest_call(ctx, PSO3_Stub_Nop_BZ, ctx->gpr[0] & ~0x18000u);
    }
    ctx->gpr[31] = s31;
    port_frame_leave(ctx, 0x10);
}

/* PSO3_TCFigureCreatureBase_DrawMotionShadow(obj, f1 frame) (original: 0x800A0478) -> 0 without a
 * motion (+0xF8) or tree (+0x34), else 1: the node matrices collected (GAME_MOTION_MTX_OUT = the
 * buffer at GAME_MOTION_MTX_BUF, Nj_GetMatrix_Thunk as the motion callback) by
 * Nj_PushAndPopMatrix_Thunk(tree, motion, frame), with the alternative interpolation on. f31 is saved
 * with stfd only. */
void port_TCFigureCreatureBase_DrawMotionShadow(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    const f64 frame = ctx->fpr[1];
    const u32 f = port_frame_enter(ctx, 0x20);
    union { f64 d; u64 u; } sv = { ctx->fpr[31] };
    mem_write32(ctx, f + 0x18, (u32)(sv.u >> 32)); mem_write32(ctx, f + 0x1C, (u32)sv.u);
    const f64 s_f31 = ctx->fpr[31];
    mem_write32(ctx, f + 0x14, ctx->gpr[31]);
    const u32 s31 = ctx->gpr[31];
    ctx->fpr[31] = frame;                                               /* fmr: ps0 only */
    ctx->gpr[31] = obj;
    /* a figure with motion and tree: collect its node matrices by drawing the motion with the matrix-capture callback */
    u32 result = 0;
    if (mem_read32(ctx, obj + FIG_MOTION) && mem_read32(ctx, obj + FIG_TREE)) {
        guest_call(ctx, PSO3_Nj_MotionRotAltInterpOn);
        ctx->gpr[0] = mem_read32(ctx, GAME_MOTION_MTX_BUF);
        mem_write32(ctx, GAME_MOTION_MTX_OUT, ctx->gpr[0]);
        guest_call(ctx, PSO3_Nj_SetMotionCallback, PSO3_Nj_GetMatrix_Thunk);
        ctx->fpr[1] = frame;
        guest_call(ctx, PSO3_Nj_PushAndPopMatrix_Thunk, mem_read32(ctx, obj + FIG_TREE), mem_read32(ctx, obj + FIG_MOTION));
        guest_call(ctx, PSO3_Nj_SetMotionCallback, 0);
        guest_call(ctx, PSO3_Nj_MotionRotAltInterpOff);
        result = 1;
    } else ctx->gpr[0] = 0;
    /* return 1 when collected, 0 otherwise; put the saved registers back */
    ctx->gpr[3] = result;
    ctx->fpr[31] = s_f31;
    ctx->gpr[31] = s31;
    port_frame_leave(ctx, 0x20);
}


/* PSO3_TCFrameItem_Render(item) (original: 0x80212D98): when the item is shown (+0x54 top byte)
 * and its sprite kind (+0x30) is 0-0x11, queue its card sprite: position +0x5C offset by +0x7C in
 * x and y, scale +0x78 both ways, flags +0x54, frame +0x38 + +0x34 (CardModTex_QueueSprite) */
void port_TCFrameItem_Render(CPUState* ctx) {
    const u32 it = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x20);
    mem_write32(ctx, f + 0x1C, ctx->gpr[31]);
    const u32 s31 = ctx->gpr[31];
    ctx->gpr[31] = it;
    const s32 kind = (s32)rd(ctx, it + FRM_KIND);
    if ((rd(ctx, it + FRM_COLOR) & 0xFF000000u) && kind >= 0 && kind < FRMKIND_AEOBJ) {
        guest_call(ctx, PSO3_Vec3_Copy, f + 8, it + FRM_POS);
        set_both(ctx, 2, (f64)g_f32(ctx, it + FRM_RISE));
        set_both(ctx, 1, (f64)fa((f64)g_f32(ctx, f + 8), ctx->fpr[2]));
        set_both(ctx, 0, (f64)fa((f64)g_f32(ctx, f + 0xC), ctx->fpr[2]));
        st_f32(ctx, f + 8, (f32)ctx->fpr[1]); st_f32(ctx, f + 0xC, (f32)ctx->fpr[0]);
        set_both(ctx, 1, (f64)g_f32(ctx, it + FRM_ALPHA));
        ctx->fpr[2] = ctx->fpr[1];
        guest_call(ctx, PSO3_CardModTex_QueueSprite, f + 8, rd(ctx, it + FRM_COLOR), (u32)kind,
                   rd(ctx, it + FRM_TEXT_OFS) + rd(ctx, it + FRM_TEXT_BASE), 1);
    }
    ctx->gpr[31] = s31;
    port_frame_leave(ctx, 0x20);
}

/* PSO3_TCAeFrm_Render(frm) (original: 0x8021DEB0): the frame item, then - with a loading frame
 * (+0x90) - its frame set; when shown, the loading frame queued (BattleUi_QueueFx12) and, when the
 * vtable (+0x88) +0x48 gives one, that too */
void port_TCAeFrm_Render(CPUState* ctx) {
    const u32 frm = ctx->gpr[3];
    const u32 s31 = frame31(ctx, frm);
    guest_call(ctx, PSO3_TCFrameItem_Render, frm);
    if (rd(ctx, frm + FRM_AE_OBJ)) {
        guest_call(ctx, PSO3_TCAeFrm_SetLoadingFrame, rd(ctx, frm + FRM_AE_OBJ));
        if (rd(ctx, frm + FRM_COLOR) & 0xF0000000u) {
            guest_call(ctx, PSO3_BattleUi_QueueFx12, rd(ctx, frm + FRM_AE_OBJ));
            ctx->gpr[12] = rd(ctx, rd(ctx, frm + FRM_HELPER_VT) + FRMVT_GET_OWNER_AE);
            if (guest_call(ctx, ctx->gpr[12], frm) != 0) {
                ctx->gpr[12] = rd(ctx, rd(ctx, frm + FRM_HELPER_VT) + FRMVT_GET_OWNER_AE);
                const u32 x = guest_call(ctx, ctx->gpr[12], frm);
                guest_call(ctx, PSO3_BattleUi_QueueFx12, x);
            }
        }
    }
    leave31(ctx, s31);
}

/* stage component props: GAME_STAGE_COMP + 0x430 is a table of 16-byte records, +8 the prop's object;
 * an object's node list starts at +0x2C, nodes are linked by +0x30 and their flags word (+0) bit 8 hides them */
enum { STAGECOMP_PROPS = 0x430, SEPROP_STRIDE = 0x10, SEPROP_OBJ = 8, NJ_OBJ_CHILD = 0x2C, NJ_OBJ_SIBLING = 0x30 };
#define NODE_HIDDEN 8u

/* PSO3_StageComp_SEProp_DrawWithGlowNode(_, prop) (original: 0x802E28E8): stage prop `prop`
 * (GAME_STAGE_COMP +0x430, 16 bytes each, +8 the object) drawn with its glow node - node
 * GAME_SEPROP_GLOW_NODE[prop] of the object's node list (+0x2C, linked by +0x30) - hidden (flag 8),
 * then that node alone without fog. When no node matches, r31 keeps its incoming value and the
 * original goes on with it (the same here). */
void port_StageComp_SEProp_DrawWithGlowNode(CPUState* ctx) {
    const u32 prop = ctx->gpr[4];
    port_frame_enter(ctx, 0x10);
    const u32 f = ctx->gpr[1];
    mem_write32(ctx, f + 0xC, ctx->gpr[31]);
    const u32 s31 = ctx->gpr[31];
    /* the prop's object and the index of its glow node */
    const u32 obj = rd(ctx, rd(ctx, rd(ctx, GAME_STAGE_COMP) + STAGECOMP_PROPS) + prop * SEPROP_STRIDE + SEPROP_OBJ);
    const s32 want = (s32)rd(ctx, GAME_SEPROP_GLOW_NODE + prop * 4);
    s32 i = 0;
    /* find the glow node and hide it for the first draw */
    for (u32 n = rd(ctx, obj + NJ_OBJ_CHILD); n; n = rd(ctx, n + NJ_OBJ_SIBLING), i++)
        if (i == want) { ctx->gpr[31] = n; mem_write32(ctx, n, rd(ctx, n) | NODE_HIDDEN); }
    /* draw the whole object (glow node hidden) */
    guest_call(ctx, PSO3_Nj_DrawObject, obj);
    guest_call(ctx, PSO3_Fog_Disable);
    /* then the glow node alone, shown, without fog */
    const u32 g = ctx->gpr[31];
    mem_write32(ctx, g, rd(ctx, g) & ~NODE_HIDDEN);
    guest_call(ctx, PSO3_Nj_DrawObject, g);
    guest_call(ctx, PSO3_Fog_Enable);
    ctx->gpr[31] = s31;
    port_frame_leave(ctx, 0x10);
}

/* TCardReadyFrame: f32 glow level */
enum {
    READY_PANEL = 0xD8,          /* the card info panel record */
    READY_CARD_KIND = 0xD9,      /* s8 */
    READY_FRAME_KIND = 0xDC,     /* s16 */
    READY_SEAT = 0xDE,           /* s16 */
    READY_STATE = 0xE4,          /* bits: 1 / 2 / 4 / 8 / 0x1FF0 / 0x2000 */
    READY_SEL = 0xFC,            /* selection flags: 2 / 4 */
    READY_FLAGS = 0x100,
    READY_SCALE_X = 0x124,       /* f32 */
    READY_SCALE_Y = 0x128,       /* f32 */
    READY_GLOW = 0x12C,
    READY_CLIP = 0x130,          /* clip player made for the panel */
    READY_GREY = 0x134,          /* s16 frames greyed (to 0x3E8) */
    READY_HOLD_A = 0x136,        /* u8 hold counters */
    READY_HOLD_B = 0x137,
    READY_TIMER = 0x13C,         /* ready timer, counts down */
    READY_WIDGET = 0x140         /* widget owner */
};

/* PSO3_TCardReadyFrame_Render(rf) (original: 0x80220F98): the frame (TCAeFrm_Render), then while
 * its glow level +0x12C is above r2-0x4228 one pulse at the level (capped at r2-0x425C), and when
 * the capped level less one period is above r2-0x4260 a second pulse - at the raw capped level again,
 * as the original */
void port_TCardReadyFrame_Render(CPUState* ctx) {
    const u32 rf = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x40);
    port_save_fpr(ctx, f + 0x30, 31); port_save_fpr(ctx, f + 0x20, 30);
    const f64 s31f = ctx->fpr[31], s30f = ctx->fpr[30];
    mem_write32(ctx, f + 0x1C, ctx->gpr[31]);
    const u32 s31 = ctx->gpr[31];
    ctx->gpr[31] = rf;
    /* draw the frame itself */
    guest_call(ctx, PSO3_TCAeFrm_Render, rf);
    /* glow: only above the minimum level (f32 0.01) */
    R_LFS(1, rf + READY_GLOW); R_LFS(0, GUEST_R2 - 0x4228);   /* r2-0x4228 = 0.01 */
    if (ctx->fpr[1] > ctx->fpr[0]) {
        R_LFS(0, GUEST_R2 - 0x425C); R_FMR(31, 1);   /* r2-0x425C = 1 */
        if (ctx->fpr[1] > ctx->fpr[0]) R_FMR(31, 0);
    /* first pulse at the level capped at 1.0 */
        ready_pulse(ctx, f, rf, 31, 30);
    /* second pulse: capped level less one period (0.5) must stay above 0.0 */
        R_LFS(1, GUEST_R2 - 0x4264); R_LFS(0, GUEST_R2 - 0x4260); R_FSUBS(31, 31, 1);   /* r2-0x4264 = 0.5, r2-0x4260 = 0 */
        if (ctx->fpr[31] > ctx->fpr[0]) {
            R_LFS(3, rf + READY_GLOW); R_LFS(0, GUEST_R2 - 0x425C);   /* r2-0x425C = 1 */
            if (ctx->fpr[3] > ctx->fpr[0]) R_FMR(3, 0);
            ready_pulse(ctx, f, rf, 3, 31);
        }
    }
    ctx->ps1[31] = g_f32(ctx, f + 0x3C); ctx->fpr[31] = s31f;
    ctx->ps1[30] = g_f32(ctx, f + 0x2C); ctx->fpr[30] = s30f;
    ctx->gpr[31] = s31;
    port_frame_leave(ctx, 0x40);
}

/* PSO3_TCAeFrm_Get8(obj) (original: 0x8024ED20): obj +8 */
void port_TCAeFrm_Get8(CPUState* ctx) { ctx->gpr[3] = rd(ctx, ctx->gpr[3] + 8); }

/* PSO3_TCAeFrm_GetRectPtr(frm) (original: 0x802132E4): frm + 0x24 */
void port_TCAeFrm_GetRectPtr(CPUState* ctx) { ctx->gpr[3] += 0x24; }

/* PSO3_TCAeFrm_SetLoadingFrame(x) (original: 0x8021DA70): GAME_AE_LOADING_FRAME = x */
void port_TCAeFrm_SetLoadingFrame(CPUState* ctx) { mem_write32(ctx, GAME_AE_LOADING_FRAME, ctx->gpr[3]); }

/* PSO3_TCAeFrm_HasOwner(frm) (original: 0x802132EC): 1 when +0x70 or +0x74 is set */
void port_TCAeFrm_HasOwner(CPUState* ctx) {
    const u32 frm = ctx->gpr[3];
    ctx->gpr[3] = (rd(ctx, frm + FRM_OWNER) != 0 || rd(ctx, frm + FRM_OWNER2) != 0) ? 1 : 0;
}

/* TCAeFrm fields (named in readability round 3). */
enum {
    FRM_XFORM3_X = 0xAC,   /* f32 x of 3rd transformed point */
    FRM_XFORM2_Y = 0xA4,   /* f32 y of 2nd transformed point */
};

/* PSO3_TCAeFrm_IsTransformDirty(frm) (original: 0x8021DF34): 1 unless +0x94 == +0xAC and
 * +0x98 == +0xA4 (fcmpu: a NaN counts as changed) */
void port_TCAeFrm_IsTransformDirty(CPUState* ctx) {
    const u32 frm = ctx->gpr[3];
    R_LFS(1, frm + FRM_XFORM); R_LFS(0, frm + FRM_XFORM3_X);
    if (!(ctx->fpr[1] == ctx->fpr[0])) { ctx->gpr[3] = 1; return; }
    R_LFS(1, frm + FRM_XFORM_Y); R_LFS(0, frm + FRM_XFORM2_Y);
    ctx->gpr[3] = (ctx->fpr[1] == ctx->fpr[0]) ? 0 : 1;
}

/* PSO3_TCAeFrm_ModifyColor(frm, *colour) (original: 0x8021D7D4): an owned frame's colour loses its
 * alpha byte */
void port_TCAeFrm_ModifyColor(CPUState* ctx) {
    const u32 frm = ctx->gpr[3], pc = ctx->gpr[4];
    const u32 s31 = frame31(ctx, pc);
    if ((s32)guest_call(ctx, PSO3_TCAeFrm_HasOwner, frm) != 0) mem_write32(ctx, pc, rd(ctx, pc) & 0x00FFFFFFu);
    leave31(ctx, s31);
}

/* TCAeFrm fields (named in readability round 3). */
enum {
    FRM_XFORM4_X = 0xB8,   /* f32 x of 4th transformed point */
    FRM_XFORM2_X = 0xA0,   /* f32 x of 2nd transformed point */
};

/* PSO3_TCAeFrm_GetExtent(frm, out) (original: 0x8021D818): out = 0 (pool r2-0x427C); a kind-0x12
 * frame's extent from its layer element (BattleRes_GetLayerElement3C(+0x34, +0x4C, out, out + 4),
 * its result returned); else 0 when +0x94 == +0xAC, otherwise {|+0xB8 - +0xA0|, |+0x98 - +0xA4|,
 * r2-0x4278} and 1 */
void port_TCAeFrm_GetExtent(CPUState* ctx) {
    const u32 frm = ctx->gpr[3], out = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x10);
    u32 s[2];
    R_LFS(0, GUEST_R2 - 0x427C);   /* r2-0x427C = 0 */
    stmw(ctx, f + 8, 30, s);
    ctx->gpr[31] = out; ctx->gpr[30] = frm;
    R_STFS(0, out + 8); R_STFS(0, out + 4); R_STFS(0, out);
    u32 r;
    if ((s32)rd(ctx, frm + FRM_KIND) == FRMKIND_AEOBJ)
        r = guest_call(ctx, PSO3_BattleRes_GetLayerElement3C, rd(ctx, frm + FRM_TEXT_BASE), rd(ctx, frm + FRM_LAYOUT_ELEM), out, out + 4);
    else {
        R_LFS(1, frm + FRM_XFORM); R_LFS(0, frm + FRM_XFORM3_X);
        if (ctx->fpr[1] == ctx->fpr[0]) r = 0;
        else {
            R_LFS(1, frm + FRM_XFORM4_X); R_LFS(0, frm + FRM_XFORM2_X); R_FSUBS(1, 1, 0);
            guest_call(ctx, PSO3_fabsf); R_STFS(1, out);
            R_LFS(1, frm + FRM_XFORM_Y); R_LFS(0, frm + FRM_XFORM2_Y); R_FSUBS(1, 1, 0);
            guest_call(ctx, PSO3_fabsf); R_STFS(1, out + 4);
            r = 1;
            R_LFS(0, GUEST_R2 - 0x4278); R_STFS(0, out + 8);   /* r2-0x4278 = 0.0005 */
        }
    }
    lmw(ctx, 30, s);
    port_frame_leave(ctx, 0x10);
    ctx->gpr[3] = r;
}

/* PSO3_TCAeFrm_GetScale(frm, out) (original: 0x8021D8C8): the vtable (+0x88) +0x18 fills out (its
 * result returned); a kind-0x12 frame's x / y are then scaled by its +0x50 run through vtable +0x38,
 * and 1 returned */
void port_TCAeFrm_GetScale(CPUState* ctx) {
    const u32 frm = ctx->gpr[3], out = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x20);
    u32 s[2];
    stmw(ctx, f + 0x18, 30, s);
    ctx->gpr[30] = frm; ctx->gpr[31] = out;
    ctx->gpr[12] = rd(ctx, rd(ctx, frm + FRM_HELPER_VT) + FRMVT_GET_SIZE);
    u32 r = guest_call(ctx, ctx->gpr[12], frm, out);
    if ((s32)rd(ctx, frm + FRM_KIND) == FRMKIND_AEOBJ) {
        R_LFS(0, frm + FRM_PARAM); R_STFS(0, f + 8);
        ctx->gpr[12] = rd(ctx, rd(ctx, frm + FRM_HELPER_VT) + FRMVT_GET_ALPHA_TARGET);
        guest_call(ctx, ctx->gpr[12], frm, f + 8);
        R_LFS(1, out); R_LFS(0, f + 8); R_FMULS(0, 1, 0); R_STFS(0, out);
        R_LFS(1, out + 4); R_LFS(0, f + 8); R_FMULS(0, 1, 0); R_STFS(0, out + 4);
        r = 1;
    }
    lmw(ctx, 30, s);
    port_frame_leave(ctx, 0x20);
    ctx->gpr[3] = r;
}

/* PSO3_TCFigureHumor_GetDrawColor(fig) (original: 0x80200404): a grey of brightness +0x998 x pool
 * r2-0x45B4 (__cvt_fp2unsigned, at most 0xFF) in all four bytes, modulated by the figure's colour
 * (TCFigureCreatureBase_GetU32_164Slot53) */
void port_TCFigureHumor_GetDrawColor(CPUState* ctx) {
    const u32 fig = ctx->gpr[3];
    const u32 s31 = frame31(ctx, fig);
    /* brightness x 255.0, as an unsigned byte */
    R_LFS(1, GUEST_R2 - 0x45B4); R_LFS(0, fig + FIG_BRIGHTNESS); R_FMULS(1, 1, 0);   /* r2-0x45B4 = 255 */
    u32 v = guest_call(ctx, PSO3_cvt_fp2unsigned);
    if (v > 0xFF) v = 0xFF;
    /* the byte in all four colour bytes */
    const u32 grey = v | ((v << 8) & 0xFFFFFF00u) | ((v << 24) & 0xFF000000u) | ((v << 16) & 0xFFFF0000u);
    ctx->gpr[31] = grey;
    /* modulate it with the figure's own colour */
    const u32 c = guest_call(ctx, PSO3_TCFigureCreatureBase_GetU32_164Slot53, fig);
    guest_call(ctx, PSO3_Color_Modulate, grey, c);
    leave31(ctx, s31);
}

/* PSO3_TCardModTex_GetTexIndexForGroup(group, index) (original: 0x8022763C): groups 0-8: index +
 * GAME_CARD_TEX_GROUP_BASE[group]; else 0 */
void port_TCardModTex_GetTexIndexForGroup(CPUState* ctx) {
    const s32 g = (s32)ctx->gpr[3];
    ctx->gpr[3] = (g < 0 || g >= 9) ? 0 : ctx->gpr[4] + rd(ctx, GAME_CARD_TEX_GROUP_BASE + (u32)g * 4);
}

/* StageComp_AnimModelB stage fields: the fade timer, the board's cell bytes, its state and the selected cell */
enum { ANIMB_TIMER = 0x1824, ANIMB_STATE = 0x114, ANIMB_SEL_X = 0x204, ANIMB_SEL_Y = 0x208, ANIMB_CELLS = 0x5F98 };
#define ANIMB_FADE_END 0x78   /* the fade is over at this timer value (120 frames) */

/* PSO3_StageComp_AnimModelB_GetFadeScale(stage, row, col) (original: 0x801DBB1C): f1 = the board
 * cell's fade scale. From timer +0x1824 = 0x78 on: pool r2-0x4910. Else the cell's start time
 * (BattleRules_GetByte5C(row x 16 + col) x r2-0x4900 x r2-0x48FC, to an int): before it r2-0x48F0;
 * after it r2-0x48F0 x s^2 with s = r2-0x48F8 - elapsed / r2-0x48F4, at least r2-0x4910. */
void port_StageComp_AnimModelB_GetFadeScale(CPUState* ctx) {
    const u32 st = ctx->gpr[3], row = ctx->gpr[4], col = ctx->gpr[5];
    const u32 f = port_frame_enter(ctx, 0x20);
    mem_write32(ctx, f + 0x1C, ctx->gpr[31]);
    const u32 s31 = ctx->gpr[31];
    ctx->gpr[31] = st;
    /* fade over: the minimum scale */
    if ((s32)rd(ctx, st + ANIMB_TIMER) >= ANIMB_FADE_END) R_LFS(1, GUEST_R2 - 0x4910);   /* r2-0x4910 = 0 */
    else {
    /* the cell's start time from its rules byte (cell index = row * 16 + col), as a float */
        const u32 b = guest_call(ctx, PSO3_BattleRules_GetByte5C, (col + (row << 4)) & 0xFF) & 0xFF;
        mem_write32(ctx, f + 0xC, b ^ 0x80000000u); mem_write32(ctx, f + 8, 0x43300000u);
        { union { u64 u; f64 d; } m = { ((u64)rd(ctx, GAME_MAGIC_S32_B) << 32) | rd(ctx, GAME_MAGIC_S32_B + 4) }; ctx->fpr[4] = m.d; }
        R_LFS(1, GUEST_R2 - 0x4900);   /* r2-0x4900 = 0.00390625 */
        { union { u64 u; f64 d; } m = { ((u64)rd(ctx, f + 8) << 32) | rd(ctx, f + 0xC) }; ctx->fpr[2] = m.d; }
        R_LFS(0, GUEST_R2 - 0x48FC);   /* r2-0x48FC = 70 */
        R_FSUBS(2, 2, 4);
        const s32 t = (s32)rd(ctx, st + ANIMB_TIMER);
        R_FMULS(1, 2, 1); R_FMULS(1, 1, 0);
        u64 r = 0;
        if (!ppc_fctiw(ctx, ctx->fpr[1], true, &r)) port_branch("AnimModelB_GetFadeScale: float conversion refused");
        { union { u64 u; f64 d; } x = { r }; ctx->fpr[0] = x.d; }
        mem_write32(ctx, f + 0x10, (u32)(r >> 32)); mem_write32(ctx, f + 0x14, (u32)r);
    /* start time as an int */
        const s32 start = (s32)(u32)r;
    /* after the start: scale falls with the squared remaining fraction; before it: full scale */
        if (t > start) {
            mem_write32(ctx, f + 0x10, 0x43300000u);
            R_LFS(1, GUEST_R2 - 0x48F4);   /* r2-0x48F4 = 50 */
            mem_write32(ctx, f + 0x14, (u32)(t - start) ^ 0x80000000u);
            R_LFS(3, GUEST_R2 - 0x48F8);   /* r2-0x48F8 = 1 */
            { union { u64 u; f64 d; } m = { ((u64)rd(ctx, f + 0x10) << 32) | rd(ctx, f + 0x14) }; ctx->fpr[2] = m.d; }
            R_LFS(0, GUEST_R2 - 0x4910);   /* r2-0x4910 = 0 */
            R_FSUBS(2, 2, 4); R_FDIVS(1, 2, 1); R_FSUBS(1, 3, 1);
            if (ctx->fpr[1] < ctx->fpr[0]) R_FMR(1, 0);
            R_FMULS(0, 1, 1); R_LFS(1, GUEST_R2 - 0x48F0); R_FMULS(1, 1, 0);   /* r2-0x48F0 = 500 */
        } else R_LFS(1, GUEST_R2 - 0x48F0);   /* r2-0x48F0 = 500 */
    }
    ctx->gpr[31] = s31;
    port_frame_leave(ctx, 0x20);
}

/* PSO3_TCAeFrm_SetHighlight(frm, on, step) (original: 0x80213018): the highlight level +0x6C: on =
 * +1 per step (or set to 1), off = -1 per step (or set to 0) and +0x8C = 1 */
void port_TCAeFrm_SetHighlight(CPUState* ctx) {
    const u32 frm = ctx->gpr[3], on = ctx->gpr[4], step = ctx->gpr[5];
    if (on == 0) {
        mem_write32(ctx, frm + FRM_HIGHLIGHT_OFF, 1);
        mem_write32(ctx, frm + FRM_HIGHLIGHT, step ? rd(ctx, frm + FRM_HIGHLIGHT) - 1 : 0);
    } else mem_write32(ctx, frm + FRM_HIGHLIGHT, step ? rd(ctx, frm + FRM_HIGHLIGHT) + 1 : 1);
}

/* TCAeFrm fields (named in readability round 3). */
enum {
    FRM_XFORM4_Y = 0xBC,   /* f32 y of 4th transformed point */
};

/* PSO3_TCAeFrm_GetPosition(frm, out) (original: 0x8021D9C8): out = the position +0x5C; 1 for a kind-0x12
 * frame; else 0 when +0x94 == +0xAC, otherwise x / y = the lesser of +0x94 / +0xB8 and +0x98 / +0xBC
 * (a NaN keeps the first), z = +0x9C, and 1 */
void port_TCAeFrm_GetPosition(CPUState* ctx) {
    const u32 frm = ctx->gpr[3], out = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x10);
    u32 s[2];
    stmw(ctx, f + 8, 30, s);
    ctx->gpr[30] = frm; ctx->gpr[31] = out;
    guest_call(ctx, PSO3_Vec3_Copy, out, frm + FRM_POS);
    u32 r = 1;
    if ((s32)rd(ctx, frm + FRM_KIND) != FRMKIND_AEOBJ) {
        R_LFS(1, frm + FRM_XFORM); R_LFS(0, frm + FRM_XFORM3_X);
        if (ctx->fpr[1] == ctx->fpr[0]) r = 0;
        else {
            R_LFS(0, frm + FRM_XFORM4_X);
            if (!(ctx->fpr[1] > ctx->fpr[0])) R_FMR(0, 1);
            R_STFS(0, out);
            R_LFS(1, frm + FRM_XFORM_Y); R_LFS(0, frm + FRM_XFORM4_Y);
            if (!(ctx->fpr[1] > ctx->fpr[0])) R_FMR(0, 1);
            R_STFS(0, out + 4);
            R_LFS(0, frm + FRM_XFORM_Z); R_STFS(0, out + 8);
        }
    }
    lmw(ctx, 30, s);
    port_frame_leave(ctx, 0x10);
    ctx->gpr[3] = r;
}

/* PSO3_TCAeFrm_GetTopLeft(frm, out) (original: 0x8021D958): the vtable (+0x88) +0xC position less
 * the anchor offset +0xD0 / +0xD4; 0 when the vtable call fails */
void port_TCAeFrm_GetTopLeft(CPUState* ctx) {
    const u32 frm = ctx->gpr[3], out = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x10);
    u32 s[2];
    stmw(ctx, f + 8, 30, s);
    ctx->gpr[30] = frm; ctx->gpr[31] = out;
    ctx->gpr[12] = rd(ctx, rd(ctx, frm + FRM_HELPER_VT) + FRMVT_GET_POS);
    u32 r = 0;
    if (guest_call(ctx, ctx->gpr[12], frm, out) != 0) {
        R_LFS(1, out); R_LFS(0, frm + FRM_ANCHOR); R_FSUBS(0, 1, 0); R_STFS(0, out);
        R_LFS(1, out + 4); R_LFS(0, frm + FRM_ANCHOR + 4); R_FSUBS(0, 1, 0); R_STFS(0, out + 4);
        r = 1;
    }
    lmw(ctx, 30, s);
    port_frame_leave(ctx, 0x10);
    ctx->gpr[3] = r;
}

/* NjModel fields (named in readability round 3). */
enum {
    NJMODEL_CENTER_Y = 0x18,   /* f32 y of the bounding sphere centre */
    NJMODEL_CENTER = 0x14,   /* f32[3] bounding sphere centre (x first) */
    NJMODEL_CENTER_Z = 0x1C,   /* f32 z of the bounding sphere centre */
};

/* PSO3_StageComp_AnimModelB_DrawWithReflection(stage, model, f1 height) (original: 0x801DB81C): while
 * the stage timer (+0x1824) is below 0x78, the model's mirror image - flipped about X (0x8000) and
 * moved by -(its +0x14 / +0x18 / +0x1C), y less the height; then the model itself at -(pos) with y
 * plus the height (Nj_TranslateM, Nj_DrawModel) */
void port_StageComp_AnimModelB_DrawWithReflection(CPUState* ctx) {
    const u32 st = ctx->gpr[3], m = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x20);
    port_save_fpr(ctx, f + 0x10, 31);
    const f64 s31f = ctx->fpr[31];
    mem_write32(ctx, f + 0xC, ctx->gpr[31]);
    const u32 s31 = ctx->gpr[31];
    R_FMR(31, 1);
    ctx->gpr[31] = m;
    /* pass 0: the mirror image (only while fading), pass 1: the model itself */
    for (u32 pass = 0; pass < 2; pass++) {
        if (pass == 0) {
            if ((s32)rd(ctx, st + ANIMB_TIMER) >= ANIMB_FADE_END) continue;
            guest_call(ctx, PSO3_Nj_PushMatrix);
            guest_call(ctx, PSO3_Nj_RotateX, 0, 0x8000);
        }
        R_LFS(0, m + NJMODEL_CENTER_Y); R_LFS(1, m + NJMODEL_CENTER); R_FNEG(2, 0); R_LFS(0, m + NJMODEL_CENTER_Z); R_FNEG(1, 1); R_FNEG(3, 0);
        if (pass == 0) R_FSUBS(2, 2, 31); else R_FADDS(2, 2, 31);
        guest_call(ctx, PSO3_Nj_TranslateM, 0);
        guest_call(ctx, PSO3_Nj_DrawModel, m);
        if (pass == 0) guest_call(ctx, PSO3_Nj_PopMatrix);
    }
    ctx->ps1[31] = g_f32(ctx, f + 0x1C); ctx->fpr[31] = s31f;
    ctx->gpr[31] = s31;
    port_frame_leave(ctx, 0x20);
}

/* PSO3_TCardModTex_GetLoadedTexList(slot) (original: 0x80227EE0): the slot's texture list (+0x30) once
 * loaded (+0x24 = 2), else 0 */
void port_TCardModTex_GetLoadedTexList(CPUState* ctx) {
    const u32 t = ctx->gpr[3];
    ctx->gpr[3] = mem_read8(ctx, t + TEXSLOT_STATE) == 2 ? t + TEXSLOT_TEXLIST : 0;
}

/* PSO3_TCardModTex_FindLoaderSlot(id) (original: 0x8022766C): of the 0x50 card texture loader slots
 * (ids GAME_CARD_LOADER_IDS, buffers GAME_CARD_LOADER_BUFS): id >= 0 - the slot holding it with a
 * buffer; id < 0 - the first slot with a negative id and no buffer (a free one); else -1 */
void port_TCardModTex_FindLoaderSlot(CPUState* ctx) {
    const s32 id = (s32)ctx->gpr[3];
    const u32 ids = rd(ctx, GAME_CARD_LOADER_IDS), bufs = rd(ctx, GAME_CARD_LOADER_BUFS);
    for (u32 i = 0; i < 0x50; i++) {
        const s32 v = (s32)rd(ctx, ids + i * 4);
        if (id >= 0 ? (v == id && rd(ctx, bufs + i * 4) != 0) : (v < 0 && rd(ctx, bufs + i * 4) == 0)) { ctx->gpr[3] = i; return; }
    }
    ctx->gpr[3] = (u32)-1;
}

/* PSO3_TCFigure_IsAnimPlaying(fig) (original: 0x8021CB48): its anim control (Obj_GetSub20) playing anything */
void port_TCFigure_IsAnimPlaying(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    const u32 c = guest_call(ctx, PSO3_Obj_GetSub20, ctx->gpr[3]);
    guest_call(ctx, PSO3_AnimCtl_IsPlaying, c, (u32)-1);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_StageComp_AnimModelB_GetBoardCell(stage, x, y, board) (original: 0x801DCC3C): the board's
 * cell byte (+0x5F98, 16 per row, signed), 0 without a board */
void port_StageComp_AnimModelB_GetBoardCell(CPUState* ctx) {
    const u32 x = ctx->gpr[4], y = ctx->gpr[5];
    const u32 f = port_frame_enter(ctx, 0x10);
    u32 s[2];
    stmw(ctx, f + 8, 30, s);
    ctx->gpr[30] = x; ctx->gpr[31] = y;
    /* the given board, else the stage's */
    const u32 b = board_or_stage(ctx, ctx->gpr[3], ctx->gpr[6]);
    ctx->gpr[3] = b ? (u32)(s32)(int8_t)mem_read8(ctx, b + (y << 4) + x + ANIMB_CELLS) : 0;
    lmw(ctx, 30, s);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_StageComp_AnimModelB_GetSelectedCell(stage, *x, *y, board) (original: 0x801DCCA0): with the
 * board in state 2 (+0x114) and a selected cell (+0x204 / +0x208 both >= 0): the cell out and 1; else 0 */
void port_StageComp_AnimModelB_GetSelectedCell(CPUState* ctx) {
    const u32 px = ctx->gpr[4], py = ctx->gpr[5];
    const u32 f = port_frame_enter(ctx, 0x10);
    u32 s[2];
    stmw(ctx, f + 8, 30, s);
    ctx->gpr[30] = px; ctx->gpr[31] = py;
    const u32 b = board_or_stage(ctx, ctx->gpr[3], ctx->gpr[6]);
    u32 r = 0;
    /* a board in state 2 with a selected cell reports it */
    if (b && (s32)rd(ctx, b + ANIMB_STATE) == 2 && (s32)rd(ctx, b + ANIMB_SEL_X) >= 0 && (s32)rd(ctx, b + ANIMB_SEL_Y) >= 0) {
        if (px) mem_write32(ctx, px, rd(ctx, b + ANIMB_SEL_X));
        if (py) mem_write32(ctx, py, rd(ctx, b + ANIMB_SEL_Y));
        r = 1;
    }
    lmw(ctx, 30, s);
    port_frame_leave(ctx, 0x10);
    ctx->gpr[3] = r;
}

/* PSO3_TCAeFrmDice_Render(frm) (original: 0x80214E1C): the plain Ae-frame render */
void port_TCAeFrmDice_Render(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_TCAeFrm_Render, ctx->gpr[3]);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_TCAeFrm_ReleaseAeSlot(frm) (original: 0x80213150): its Ae slot (+0x28, s16) released from the
 * table (+0x20) through Table_GetSlot5dc4 */
void port_TCAeFrm_ReleaseAeSlot(CPUState* ctx) {
    const u32 frm = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Table_GetSlot5dc4, rd(ctx, frm + FRM_AE_TABLE), (u32)(s32)(s16)mem_read16(ctx, frm + FRM_AE_SLOT));
    port_frame_leave(ctx, 0x10);
}

/* PSO3_TCardModTex_ResolveTexIndex(mgr, group, idx) (original: 0x80227380): the loader buffer
 * (GAME_CARD_LOADER_BUFS) of the group's texture, 0 when it has no index or no loader slot */
void port_TCardModTex_ResolveTexIndex(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    u32 r = 0;
    const s32 t = (s32)guest_call(ctx, PSO3_TCardModTex_GetTexIndexForGroup, ctx->gpr[4], ctx->gpr[5]);
    if (t >= 0) {
        const s32 sl = (s32)guest_call(ctx, PSO3_TCardModTex_FindLoaderSlot, (u32)t);
        if (sl >= 0) r = rd(ctx, rd(ctx, GAME_CARD_LOADER_BUFS) + (u32)sl * 4);
    }
    port_frame_leave(ctx, 0x10);
    ctx->gpr[3] = r;
}

/* PSO3_CardModTex_GetTexture(group, idx, mark, *half) (original: 0x802272B0): with the card texture
 * manager (GAME_SPRITE_VIEW): the texture's use mark (GAME_CARD_TEX_MARKS byte, bit 1) set when asked,
 * then for a loaded buffer its +0x26 half (Object_GetHalf26) out and its loaded texture list; else
 * the half 0 and 0 */
void port_CardModTex_GetTexture(CPUState* ctx) {
    const u32 g = ctx->gpr[3], idx = ctx->gpr[4], mark = ctx->gpr[5], out = ctx->gpr[6];
    const u32 f = port_frame_enter(ctx, 0x20);
    u32 s[4];
    stmw(ctx, f + 0x10, 28, s);
    ctx->gpr[31] = g; ctx->gpr[28] = idx; ctx->gpr[29] = mark; ctx->gpr[30] = out;
    const u32 mgr = rd(ctx, GAME_SPRITE_VIEW);
    u32 r = 0;
    if (mgr) {
        const u32 buf = guest_call(ctx, PSO3_TCardModTex_ResolveTexIndex, mgr, g, idx);
        ctx->gpr[31] = buf;
        const s32 t = (s32)guest_call(ctx, PSO3_TCardModTex_GetTexIndexForGroup, g, idx);
        if (t >= 0) {
            const u32 marks = rd(ctx, GAME_CARD_TEX_MARKS);
            if (marks && mark) mem_write8(ctx, marks + (u32)t, mem_read8(ctx, marks + (u32)t) | 1);
        }
        if (buf) {
            if (out) mem_write32(ctx, out, guest_call(ctx, PSO3_Object_GetHalf26, buf));
            r = guest_call(ctx, PSO3_TCardModTex_GetLoadedTexList, buf);
        } else if (out) mem_write32(ctx, out, 0);
    }
    lmw(ctx, 28, s);
    port_frame_leave(ctx, 0x20);
    ctx->gpr[3] = r;
}

/* PSO3_TCAeFrm_SetKind38(frm, v) (original: 0x80213070): +0x38 = v */
void port_TCAeFrm_SetKind38(CPUState* ctx) { mem_write32(ctx, ctx->gpr[3] + FRM_TEXT_OFS, ctx->gpr[4]); }

/* PSO3_TCAeFrm_SetSecondaryOwner(frm, v) (original: 0x80212A30): +0x74 = v */
void port_TCAeFrm_SetSecondaryOwner(CPUState* ctx) { mem_write32(ctx, ctx->gpr[3] + FRM_OWNER2, ctx->gpr[4]); }

/* CardObj fields (named in readability round 3). */
enum {
    CARDOBJ_POS_X = 0x18,   /* f32 x position */
    CARDOBJ_POS_Y = 0x1C,   /* f32 y position */
};

/* PSO3_CardObj_SetXY18(obj, f1, f2) (original: 0x8024F2E0): +0x18 / +0x1C */
void port_CardObj_SetXY18(CPUState* ctx) { R_STFS(1, ctx->gpr[3] + CARDOBJ_POS_X); R_STFS(2, ctx->gpr[3] + CARDOBJ_POS_Y); }

/* CardObj fields (named in readability round 3). */
enum {
    CARDOBJ_SCALE_X = 0x28,   /* f32 x scale */
    CARDOBJ_SCALE_Y = 0x2C,   /* f32 y scale */
};

/* PSO3_CardObj_SetScale28(obj, f1, f2) (original: 0x8024F2CC): +0x28 / +0x2C */
void port_CardObj_SetScale28(CPUState* ctx) { R_STFS(1, ctx->gpr[3] + CARDOBJ_SCALE_X); R_STFS(2, ctx->gpr[3] + CARDOBJ_SCALE_Y); }

/* PSO3_TCFrameItem_Update(frm) (original: 0x80212A7C): one step of a frame item: the target position
 * (+0x40, through virtual +0x30, y raised by +0x80) approached by the factor r2-0x437C when virtual +0x20
 * (told whether it is farther than r2-0x4380) allows; the rise +0x7C / +0x80 / +0x84 integrated (+0x80
 * damped by r2-0x4378; +0x84 = r2-0x4374 x -rise + r2-0x4378 x +0x84); the colour +0x58 modulated by
 * +0x3C (and by 0x00FFFFFF while highlighted, +0x6C > 0), adjusted by virtual +0x34 and blended into
 * +0x54 (Color_LerpARGB r2-0x4370); the alpha +0x78 approached to virtual +0x38's value (from +0x50);
 * the step count +0x68 raised */
void port_TCFrameItem_Update(CPUState* ctx) {
    const u32 frm = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x30);
    mem_write32(ctx, f + 0x2C, ctx->gpr[31]);
    const u32 s31 = ctx->gpr[31];
    ctx->gpr[31] = frm;
    guest_call(ctx, PSO3_Vec3_Copy, f + 0x10, frm + FRM_TARGET_POS);
    guest_call(ctx, frm_vfn(ctx, frm, FRMVT_ADJUST_TARGET), frm, f + 0x10);
    R_LFS(1, f + 0x14); R_LFS(0, frm + FRM_RISE_VEL); R_FADDS(0, 1, 0); R_STFS(0, f + 0x14);
    guest_call(ctx, PSO3_Nj_Vec3_Distance, f + 0x10, frm + FRM_POS);
    R_LFS(0, GUEST_R2 - 0x4380);   /* r2-0x4380 = 1 */
    const u32 far = !(ctx->fpr[1] <= ctx->fpr[0]) ? 1 : 0;
    if (guest_call(ctx, frm_vfn(ctx, frm, FRMVT_MAY_APPROACH), frm, far, f + 0x10) != 0) {
        R_LFS(1, GUEST_R2 - 0x437C);   /* r2-0x437C = 0.3 */
        for (u32 i = 0; i < 0xC; i += 4) {
            R_LFS(2, frm + FRM_POS + i); R_LFS(0, f + 0x10 + i); R_FSUBS(0, 0, 2); R_FMADDS(0, 1, 0, 2); R_STFS(0, frm + FRM_POS + i);
        }
    }
    R_LFS(1, frm + FRM_RISE); R_LFS(0, frm + FRM_RISE_ACCEL); R_LFS(3, GUEST_R2 - 0x4378); R_FADDS(0, 1, 0); R_LFS(2, GUEST_R2 - 0x4374);   /* r2-0x4378 = 0.9, r2-0x4374 = 0.6 */
    R_STFS(0, frm + FRM_RISE);
    R_LFS(0, frm + FRM_RISE_VEL); R_FMULS(0, 0, 3); R_STFS(0, frm + FRM_RISE_VEL);
    R_LFS(1, frm + FRM_RISE); R_LFS(0, frm + FRM_RISE_ACCEL); R_FNEG(1, 1); R_FMULS(0, 3, 0); R_FMADDS(0, 2, 1, 0); R_STFS(0, frm + FRM_RISE_ACCEL);
    u32 c = guest_call(ctx, PSO3_Color_Modulate, rd(ctx, frm + FRM_COLOR_BASE), rd(ctx, frm + FRM_COLOR_MOD));
    mem_write32(ctx, f + 0xC, c);
    if ((s32)rd(ctx, frm + FRM_HIGHLIGHT) > 0) {
        c = guest_call(ctx, PSO3_Color_Modulate, c, 0x00FFFFFFu);
        mem_write32(ctx, f + 0xC, c);
    }
    guest_call(ctx, frm_vfn(ctx, frm, FRMVT_ADJUST_COLOR), frm, f + 0xC);
    R_LFS(1, GUEST_R2 - 0x4370);   /* r2-0x4370 = 0.25 */
    mem_write32(ctx, frm + FRM_COLOR, guest_call(ctx, PSO3_Color_LerpARGB, rd(ctx, frm + FRM_COLOR), rd(ctx, f + 0xC)));
    R_LFS(0, frm + FRM_PARAM); R_STFS(0, f + 8);
    guest_call(ctx, frm_vfn(ctx, frm, FRMVT_GET_ALPHA_TARGET), frm, f + 8);
    R_LFS(2, frm + FRM_ALPHA); R_LFS(0, f + 8); R_LFS(1, GUEST_R2 - 0x437C); R_FSUBS(0, 0, 2); R_FMADDS(0, 1, 0, 2); R_STFS(0, frm + FRM_ALPHA);   /* r2-0x437C = 0.3 */
    mem_write32(ctx, frm + FRM_STEPS, rd(ctx, frm + FRM_STEPS) + 1);
    ctx->gpr[31] = s31;
    port_frame_leave(ctx, 0x30);
}

/* PSO3_TCAeFrm_Update(frm) (original: 0x8021DAD0): the frame item step (TCFrameItem_Update); the Ae
 * object (+0x90) and the owner's (virtual +0x48) ticked (their virtual +0xC) while the colour +0x54
 * has alpha bits 0xF0000000; the age +0xC6 raised up to 0x7000; the highlight level +0xC8 raised by
 * GAME_AE_FADE_IN_STEP up to r2-0x4284 with an owner (TCAeFrm_HasOwner), else lowered by
 * GAME_AE_FADE_OUT_STEP down to r2-0x427C, and handed to virtual +0x44; then by kind (+0x30):
 * 0x12 - the Ae object's (and the owner's) colour (the +0x54 bytes / r2-0x4288), position +0x5C / +0x60,
 * +0x64 (when above r2-0x4274; the owner's plus r2-0x4270) and scale +0x78 updated;
 * 0x13 - the layout element (+0x4C) set to text +0x38 + +0x34 (or, with +0xCC, drawn by
 * CardDraw_DrawCardFromAeFrame) and synced; 0x14 - synced only */
void port_TCAeFrm_Update(CPUState* ctx) {
    const u32 frm = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x50);
    port_save_fpr(ctx, f + 0x40, 31);
    const f64 s31f = ctx->fpr[31];
    u32 s[2];
    stmw(ctx, f + 0x38, 30, s);
    ctx->gpr[31] = frm;
    guest_call(ctx, PSO3_TCFrameItem_Update, frm);
    {
        const u32 ae = rd(ctx, frm + FRM_AE_OBJ);
        if (ae && (rd(ctx, frm + FRM_COLOR) & 0xF0000000u)) {
            ctx->gpr[12] = rd(ctx, rd(ctx, ae) + AEVT_UPDATE); guest_call(ctx, ctx->gpr[12], ae);
            if (guest_call(ctx, frm_vfn(ctx, frm, FRMVT_GET_OWNER_AE), frm) != 0) {
                const u32 o = guest_call(ctx, frm_vfn(ctx, frm, FRMVT_GET_OWNER_AE), frm);
                ctx->gpr[12] = rd(ctx, rd(ctx, o) + AEVT_UPDATE); guest_call(ctx, ctx->gpr[12], o);
            }
        }
    }
    {
        const s32 h = (s32)(s16)mem_read16(ctx, frm + FRM_AGE);
        if (h < 0x7000) mem_write16(ctx, frm + FRM_AGE, (u16)(h + 1));
    }
    if (guest_call(ctx, PSO3_TCAeFrm_HasOwner, frm) != 0) {
        R_LFS(2, frm + FRM_FADE_LEVEL); R_LFS(1, GAME_AE_FADE_IN_STEP); R_LFS(0, GUEST_R2 - 0x4284);   /* r2-0x4284 = 1 */
        R_FADDS(1, 2, 1); R_STFS(1, frm + FRM_FADE_LEVEL); R_LFS(1, frm + FRM_FADE_LEVEL);
        if (!(ctx->fpr[1] <= ctx->fpr[0])) R_STFS(0, frm + FRM_FADE_LEVEL);
    } else {
        R_LFS(2, frm + FRM_FADE_LEVEL); R_LFS(1, GAME_AE_FADE_OUT_STEP); R_LFS(0, GUEST_R2 - 0x427C);   /* r2-0x427C = 0 */
        R_FSUBS(1, 2, 1); R_STFS(1, frm + FRM_FADE_LEVEL); R_LFS(1, frm + FRM_FADE_LEVEL);
        if (!(ctx->fpr[1] >= ctx->fpr[0])) R_STFS(0, frm + FRM_FADE_LEVEL);
    }
    R_LFS(1, frm + FRM_FADE_LEVEL);
    guest_call(ctx, frm_vfn(ctx, frm, FRMVT_SET_HIGHLIGHT), frm);
    const s32 kind = (s32)rd(ctx, frm + FRM_KIND);
    if (kind == FRMKIND_AEOBJ) {
        guest_call(ctx, PSO3_TCAeFrm_SetLoadingFrame, rd(ctx, frm + FRM_AE_OBJ));
        const u32 ae = rd(ctx, frm + FRM_AE_OBJ);
        if (ae) {
            const u32 c = rd(ctx, frm + FRM_COLOR);
            const f64 magic = lfd_at(ctx, GAME_MAGIC_U32_B), div = g_f32(ctx, GUEST_R2 - 0x4288);   /* r2-0x4288 = 255 */
            static const u32 sh[4] = { 24, 16, 8, 0 };
            for (u32 i = 0; i < 4; i++) {
                mem_write32(ctx, f + 0x18 + 8 * i, 0x43300000u); mem_write32(ctx, f + 0x1C + 8 * i, (c >> sh[i]) & 0xFF);
                st_f32(ctx, f + 8 + 4 * i, fd(fs(lfd_at(ctx, f + 0x18 + 8 * i), magic), div));
            }
            guest_call(ctx, PSO3_AeObj_UpdateParticleCtrl34, ae, f + 8);
            R_LFS(1, frm + FRM_POS); R_LFS(2, frm + FRM_POS + 4);
            guest_call(ctx, PSO3_CardObj_SetXY18, rd(ctx, frm + FRM_AE_OBJ));
            R_LFS(1, frm + FRM_POS + 8); R_LFS(0, GUEST_R2 - 0x4274);   /* r2-0x4274 = 0.1 */
            if (!(ctx->fpr[1] <= ctx->fpr[0])) guest_call(ctx, PSO3_Ae_SetF20, rd(ctx, frm + FRM_AE_OBJ));
            R_LFS(1, frm + FRM_ALPHA); R_FMR(2, 1);
            guest_call(ctx, PSO3_CardObj_SetScale28, rd(ctx, frm + FRM_AE_OBJ));
            if (guest_call(ctx, frm_vfn(ctx, frm, FRMVT_GET_OWNER_AE), frm) != 0) {
                u32 o = guest_call(ctx, frm_vfn(ctx, frm, FRMVT_GET_OWNER_AE), frm);
                R_LFS(1, frm + FRM_POS); R_LFS(2, frm + FRM_POS + 4);
                guest_call(ctx, PSO3_CardObj_SetXY18, o);
                o = guest_call(ctx, frm_vfn(ctx, frm, FRMVT_GET_OWNER_AE), frm);
                guest_call(ctx, PSO3_AeObj_UpdateParticleCtrl34, o, f + 8);
                R_LFS(31, frm + FRM_ALPHA);
                o = guest_call(ctx, frm_vfn(ctx, frm, FRMVT_GET_OWNER_AE), frm);
                R_FMR(1, 31); R_FMR(2, 31);
                guest_call(ctx, PSO3_CardObj_SetScale28, o);
                R_LFS(31, frm + FRM_POS + 8); R_LFS(0, GUEST_R2 - 0x4274);   /* r2-0x4274 = 0.1 */
                if (!(ctx->fpr[31] <= ctx->fpr[0])) {
                    o = guest_call(ctx, frm_vfn(ctx, frm, FRMVT_GET_OWNER_AE), frm);
                    R_LFS(0, GUEST_R2 - 0x4270); R_FADDS(1, 0, 31);   /* r2-0x4270 = 0.0001 */
                    guest_call(ctx, PSO3_Ae_SetF20, o);
                }
            }
        }
    } else if (kind == FRMKIND_LAYOUT_TEXT || kind == FRMKIND_LAYOUT) {
        const u32 lay = guest_call(ctx, PSO3_Object_ProcessM, frm);
        ctx->gpr[30] = lay;
        if (lay) {
            if (kind == FRMKIND_LAYOUT_TEXT) {
                if (rd(ctx, frm + FRM_DRAW_CARD) == 0)
                    guest_call(ctx, PSO3_LayoutElem_SetTextByIndex, lay, rd(ctx, frm + FRM_LAYOUT_ELEM), rd(ctx, frm + FRM_TEXT_OFS) + rd(ctx, frm + FRM_TEXT_BASE));
                else
                    guest_call(ctx, PSO3_LayoutElem_SetDrawCallback, lay, rd(ctx, frm + FRM_LAYOUT_ELEM), PSO3_CardDraw_DrawCardFromAeFrame, frm);
            }
            aefrm_sync_layout(ctx, frm, lay);
        }
    }
    ctx->ps1[31] = g_f32(ctx, f + 0x4C); ctx->fpr[31] = s31f;
    lmw(ctx, 30, s);
    port_frame_leave(ctx, 0x50);
}

/* PSO3_CardFigure_BeginOverlayDraw() (original: 0x80211570): for the overlay figure (GAME_OVERLAY_FIG)
 * and its slot (GAME_OVERLAY_SLOT, -1 = none): a kind-2 card with flag 4 (and a threshold count from
 * its +0x137 byte) or flag 2 ticks the figure (virtual +0xA8), flag 2 also pushing a matrix scaled by
 * r2-0x4408 - its +0x4EC (GAME_OVERLAY_SCALED = 1) and the first tick copying +0x4DC to +0x478; a kind-1
 * card (or one TableC34_LookupPair accepts) gets the overlay draw state: the Ninja state saved
 * (+0x434), TEV stage B and the shadow light matrix (kind 1, yaw 0x222) or GAME_OVERLAY_SCALE scaling
 * (unless kind 2), TEV stage A and the shadow light matrix (yaw 0xB6) with stage-1 colour (0xF, 0,
 * 0xC, 8); effect slot 0x1F; the overlay texture (GAME_OVERLAY_TEX of GAME_OVERLAY_TEXLIST) on map 2;
 * reserved settings 78 / 77 and the env-map stages / tex gens 2. Finally, for the current slot (or
 * a scaled one) with the figure out of its rest pose (+0x4F0 / +0x4F4 above r2-0x43E4, +0x4E8 below
 * r2-0x43DC, +0x4EC above r2-0x43B0): the overlay strip hook and array hook (the alternate transform
 * when scaled) and +0x46C / +0x470 reset */
void port_CardFigure_BeginOverlayDraw(CPUState* ctx) {
    const u32 f = port_frame_enter(ctx, 0x20);
    u32 s[4];
    stmw(ctx, f + 0x10, 28, s);
    /* step 1: the overlay figure and its slot; the scaled flag starts cleared */
    u32 scaled = 0;
    ctx->gpr[31] = 0;
    mem_write32(ctx, GAME_OVERLAY_SCALED, 0);
    const u32 fig = rd(ctx, GAME_OVERLAY_FIG);
    const s32 slot = (s32)(s16)mem_read16(ctx, GAME_OVERLAY_SLOT);
    if (fig && slot != -1) {
    /* the slot's entry */
        const u32 ent = guest_call(ctx, PSO3_TCFigureCreatureBase_GetBattleSlotEntry, fig, (u32)slot);
        ctx->gpr[30] = ent;
        if (ent) {
            if ((s16)mem_read16(ctx, guest_call(ctx, PSO3_CardSlot_GetSubD8, ent) + 4) == 2) {
    /* a kind-2 card with flag 4 (and a threshold count) or flag 2 ticks the figure */
                int tick = 0;
                if (rd(ctx, guest_call(ctx, PSO3_CardSlot_GetSubD8, ent) + SD_FLAGS) & 4) {
                    const u32 b = guest_call(ctx, PSO3_Object_GetByte137, ent);
                    if (guest_call(ctx, PSO3_Table_CountThresholds, b) != 0) tick = 1;
                }
                if (!tick && (rd(ctx, guest_call(ctx, PSO3_CardSlot_GetSubD8, ent) + SD_FLAGS) & 2)) tick = 1;
                if (tick) {
                    if (rd(ctx, guest_call(ctx, PSO3_CardSlot_GetSubD8, ent) + SD_FLAGS) & 2) {
                        scaled = 1; ctx->gpr[31] = 1;
                        mem_write32(ctx, GAME_OVERLAY_SCALED, 1);
                        guest_call(ctx, PSO3_Nj_PushMatrix);
                        R_LFS(3, GUEST_R2 - 0x4408); R_LFS(0, rd(ctx, GAME_OVERLAY_FIG) + FIG_RISE);   /* r2-0x4408 = 1 */
                        R_FSUBS(1, 3, 0); R_FMR(2, 1);
                        guest_call(ctx, PSO3_Nj_Scale, 0);
                    }
                    {
                        const u32 o = rd(ctx, GAME_OVERLAY_FIG);
                        if (rd(ctx, o + FIG_TRAIL_COUNT) == 0) {
                            guest_call(ctx, PSO3_Vec3_Copy, o + FIG_TRAIL_POINTS, o + FIG_TRAIL_ORIGIN);
                            const u32 o2 = rd(ctx, GAME_OVERLAY_FIG);
                            mem_write32(ctx, o2 + FIG_TRAIL_COUNT, rd(ctx, o2 + FIG_TRAIL_COUNT) + 1);
                        }
                    }
                    {
                        const u32 o = rd(ctx, GAME_OVERLAY_FIG);
                        ctx->gpr[12] = rd(ctx, rd(ctx, o + OBJ_VTABLE) + FIGVT_TICK_BEGIN);
                        guest_call(ctx, ctx->gpr[12], o, (u32)(s32)(s16)mem_read16(ctx, GAME_OVERLAY_SLOT));
                    }
                }
            }
    /* kind-1 cards (or ones TableC34 accepts) get the overlay draw state */
            int draw = 1;
            if ((s16)mem_read16(ctx, guest_call(ctx, PSO3_CardSlot_GetSubD8, ent) + 4) != 1) {
                const u32 d = guest_call(ctx, PSO3_CardSlot_GetSubD8, ent);
                if (guest_call(ctx, PSO3_TableC34_LookupPair, (u32)(s32)(s16)mem_read16(ctx, d + 6), 0) == 0) draw = 0;
            }
            if (draw) {
    /* save the Ninja state, remember the texture list */
                guest_call(ctx, PSO3_TParticleCtrl_CopyRgba_Thunk, rd(ctx, GAME_OVERLAY_FIG) + FIG_NJ_STATE);
                ctx->gpr[29] = GAME_OVERLAY_TEXLIST;
                const u32 saved_tl = rd(ctx, rd(ctx, NJ_TEXLIST_PTR) + TLCTX_LIST_PTR);
                ctx->gpr[28] = saved_tl;
                guest_call(ctx, PSO3_Nj_PushMatrix);
                if ((s16)mem_read16(ctx, guest_call(ctx, PSO3_CardSlot_GetSubD8, ent) + 4) == 1) {
                    guest_call(ctx, PSO3_Gx_SetupTevStagesB, 2);
                    guest_call(ctx, PSO3_Gx_SetTexCoordGenViaThunk3A, 2);
                    guest_call(ctx, PSO3_Gfx_SetupShadowTev, 0);
                    guest_call(ctx, PSO3_Shadow_BuildLightMatrixFromCamera, 0x222);
                } else {
                    if ((int8_t)mem_read8(ctx, GAME_OVERLAY_SCALE + 4) == 0) {
                        R_LFS(0, GUEST_R2 - 0x4388);   /* r2-0x4388 = 1.5 */
                        mem_write8(ctx, GAME_OVERLAY_SCALE + 4, 1);
                        R_STFS(0, GAME_OVERLAY_SCALE);
                    }
                    if ((s16)mem_read16(ctx, guest_call(ctx, PSO3_CardSlot_GetSubD8, ent) + 4) != 2) {
                        guest_call(ctx, PSO3_Nj_UnitMatrix, 0);
                        R_LFS(1, GAME_OVERLAY_SCALE); R_FMR(2, 1); R_FMR(3, 1);
                        guest_call(ctx, PSO3_Nj_Scale, 0);
                    }
                    guest_call(ctx, PSO3_Gx_SetupTevStagesA, 2);
                    guest_call(ctx, PSO3_Gx_SetTexCoordGenViaThunk3B, 2);
                    guest_call(ctx, PSO3_Gfx_SetupShadowTev, 0);
                    guest_call(ctx, PSO3_Shadow_BuildLightMatrixFromCamera, 0xB6);
                    guest_call(ctx, PSO3_GXSetTevColorIn, 1, 0xF, 0, 0xC, 8);
                    guest_call(ctx, PSO3_GXSetTevColorOp, 1, 0, 0, 0, 1, 0);
                }
    /* effect slot 0x1F, then the overlay texture (map 2) with the overlay texlist, then the reserved settings and env-map stages / tex gens 2 */
                guest_call(ctx, PSO3_Nj_PopMatrix);
                guest_call(ctx, PSO3_EffSlot_Dispatch_Thunk, 0x1F, 0, 1);
                if ((int8_t)mem_read8(ctx, GAME_OVERLAY_TEX + 4) == 0) {
                    mem_write32(ctx, GAME_OVERLAY_TEX, 0); mem_write8(ctx, GAME_OVERLAY_TEX + 4, 1);
                }
                mem_write32(ctx, rd(ctx, NJ_TEXLIST_PTR) + TLCTX_LIST_PTR, GAME_OVERLAY_TEXLIST);
                guest_call(ctx, PSO3_Nj_LoadTexNum, rd(ctx, GAME_OVERLAY_TEX), 1, 1, 2);
                mem_write32(ctx, rd(ctx, NJ_TEXLIST_PTR) + TLCTX_LIST_PTR, saved_tl);
                guest_call(ctx, PSO3_Nj_SetReserved78, 2);
                guest_call(ctx, PSO3_Nj_SetReserved77, 2);
                guest_call(ctx, PSO3_Nj_EnvMapSetStages, 2);
                guest_call(ctx, PSO3_Nj_EnvMapSetTexGens, 2);
            }
        }
    }
    {
    /* finally: a figure out of its rest pose gets the strip and array hooks and its trail targets reset */
        const u32 o = rd(ctx, GAME_OVERLAY_FIG);
        if (o) {
            const s32 a = (s32)(s16)mem_read16(ctx, o + FIG_SLOT), b = (s32)(s16)mem_read16(ctx, GAME_OVERLAY_SLOT);
            if (a == b || b == -1 || a == -1 || scaled) {
                const f64 lim = g_f32(ctx, GUEST_R2 - 0x43E4);   /* r2-0x43E4 = 0.1 */
                if ((f64)g_f32(ctx, o + FIG_REST_A) > lim || (f64)g_f32(ctx, o + FIG_REST_B) > lim
                    || (f64)g_f32(ctx, o + FIG_FADE) < (f64)g_f32(ctx, GUEST_R2 - 0x43DC)   /* r2-0x43DC = 0.99 */
                    || !((f64)g_f32(ctx, o + FIG_RISE) <= (f64)g_f32(ctx, GUEST_R2 - 0x43B0))) {   /* r2-0x43B0 = 0.01 */
                    guest_call(ctx, PSO3_Nj_EnvMapSetStripHook, PSO3_CardFigure_ComputeOverlayTransform);
                    guest_call(ctx, PSO3_Nj_SetArrayHook, scaled ? PSO3_CardFigure_ComputeOverlayTransformAlt : PSO3_CardFigure_DrawOverlayCallback);
                    R_LFS(1, GUEST_R2 - 0x43F4); R_LFS(0, GUEST_R2 - 0x43F0);   /* r2-0x43F4 = 500, r2-0x43F0 = -500 */
                    R_STFS(1, rd(ctx, GAME_OVERLAY_FIG) + FIG_TRAIL_TARGET_X);
                    R_STFS(0, rd(ctx, GAME_OVERLAY_FIG) + FIG_TRAIL_TARGET_Y);
                }
            }
        }
    }
    lmw(ctx, 28, s);
    port_frame_leave(ctx, 0x20);
}

/* PSO3_CardFigure_EndOverlayDraw() (original: 0x802110C4): the close of BeginOverlayDraw: the same
 * slot checks (here the +0x136 byte's threshold count) pop the scaled matrix and tick the figure
 * (virtual +0xAC); a drawn overlay turns indirect / env-map / reserved settings off and restores the
 * Ninja state (+0x434). Then, for a figure out of its rest pose: hooks off; the trail anchors +0x464 /
 * +0x468 caught up with +0x46C / +0x470; a raised figure (+0x4EC above r2-0x43B0) records up to four
 * trail points (GAME_OVERLAY_TRAIL_BASE lerped by +0x4EC, through GAME_OVERLAY_TRAIL_MTX) into +0x478;
 * a resting one draws its marker in a Ninja state save: the inverse of GAME_OVERLAY_VIEW_MTX, render
 * mode +0x10 / -0x221, a constant material from +0x4F0, and (opaque pass) the rotated marker
 * (CardFigure_DrawRotatedMarker) at +0x460 / +0x468 scaled by +0x4F4. Finally the overlay globals are
 * cleared and the texture list context restored */
void port_CardFigure_EndOverlayDraw(CPUState* ctx) {
    const u32 f = port_frame_enter(ctx, 0x70);
    port_save_fpr(ctx, f + 0x60, 31);
    const f64 s31f = ctx->fpr[31];
    u32 s[3];
    stmw(ctx, f + 0x54, 29, s);
    /* step 1: remember the texture list; the same slot checks as BeginOverlayDraw */
    u32 scaled = 0;
    ctx->gpr[31] = 0;
    const u32 saved_tl = rd(ctx, rd(ctx, NJ_TEXLIST_PTR) + TLCTX_LIST_PTR);
    ctx->gpr[30] = saved_tl;
    const u32 fig = rd(ctx, GAME_OVERLAY_FIG);
    const s32 slot = (s32)(s16)mem_read16(ctx, GAME_OVERLAY_SLOT);
    if (fig && slot != -1) {
        const u32 ent = guest_call(ctx, PSO3_TCFigureCreatureBase_GetBattleSlotEntry, fig, (u32)slot);
        ctx->gpr[29] = ent;
        if (ent) {
            if ((s16)mem_read16(ctx, guest_call(ctx, PSO3_CardSlot_GetSubD8, ent) + 4) == 2) {
                int tick = 0;
                if (rd(ctx, guest_call(ctx, PSO3_CardSlot_GetSubD8, ent) + SD_FLAGS) & 4) {
                    const u32 b = guest_call(ctx, PSO3_Object_GetByte136, ent);
                    if (guest_call(ctx, PSO3_Table_CountThresholds, b) != 0) tick = 1;
                }
                if (!tick && (rd(ctx, guest_call(ctx, PSO3_CardSlot_GetSubD8, ent) + SD_FLAGS) & 2)) tick = 1;
                if (tick) {
                    if (rd(ctx, guest_call(ctx, PSO3_CardSlot_GetSubD8, ent) + SD_FLAGS) & 2) {
                        scaled = 1; ctx->gpr[31] = 1;
                        guest_call(ctx, PSO3_Nj_PopMatrix);
                    }
    /* step 2: a figure out of its rest pose: hooks off, trail anchors caught up, trail points or the marker drawn */
                    const u32 o = rd(ctx, GAME_OVERLAY_FIG);
                    ctx->gpr[12] = rd(ctx, rd(ctx, o + OBJ_VTABLE) + FIGVT_TICK_END);
                    guest_call(ctx, ctx->gpr[12], o, (u32)(s32)(s16)mem_read16(ctx, GAME_OVERLAY_SLOT));
                }
            }
    /* a drawn overlay: indirect / env-map / reserved settings off, Ninja state restored */
            int drawn = 1;
            if ((s16)mem_read16(ctx, guest_call(ctx, PSO3_CardSlot_GetSubD8, ent) + 4) != 1) {
                const u32 d = guest_call(ctx, PSO3_CardSlot_GetSubD8, ent);
                if (guest_call(ctx, PSO3_TableC34_LookupPair, (u32)(s32)(s16)mem_read16(ctx, d + 6), 0) == 0) drawn = 0;
            }
            if (drawn) {
                guest_call(ctx, PSO3_Gx_DisableIndirect, 1);
                guest_call(ctx, PSO3_Stub_Return0_Thunk);
                guest_call(ctx, PSO3_Nj_EnvMapSetStages, 0);
                guest_call(ctx, PSO3_Nj_EnvMapSetTexGens, 0);
                guest_call(ctx, PSO3_Nj_SetReserved78, 0);
                guest_call(ctx, PSO3_Nj_SetReserved77, 0);
                guest_call(ctx, PSO3_Nj_SetupConstantMaterialWith3D, rd(ctx, GAME_OVERLAY_FIG) + FIG_NJ_STATE);
            }
        }
    }
    u32 o = rd(ctx, GAME_OVERLAY_FIG);
    if (o) {
        const s32 a = (s32)(s16)mem_read16(ctx, o + FIG_SLOT), b = (s32)(s16)mem_read16(ctx, GAME_OVERLAY_SLOT);
        const f64 lim = g_f32(ctx, GUEST_R2 - 0x43E4);   /* r2-0x43E4 = 0.1 */
        if ((a == b || b == -1 || a == -1 || scaled)
            && ((f64)g_f32(ctx, o + FIG_REST_A) > lim || (f64)g_f32(ctx, o + FIG_REST_B) > lim
                || (f64)g_f32(ctx, o + FIG_FADE) < (f64)g_f32(ctx, GUEST_R2 - 0x43DC)   /* r2-0x43DC = 0.99 */
                || !((f64)g_f32(ctx, o + FIG_RISE) <= (f64)g_f32(ctx, GUEST_R2 - 0x43B0)))) {   /* r2-0x43B0 = 0.01 */
            guest_call(ctx, PSO3_Nj_EnvMapSetStripHook, 0);
            guest_call(ctx, PSO3_Nj_SetArrayHook, 0);
            const f64 c1 = g_f32(ctx, GUEST_R2 - 0x43F4), c2 = g_f32(ctx, GUEST_R2 - 0x43F0);   /* r2-0x43F4 = 500, r2-0x43F0 = -500 */
            o = rd(ctx, GAME_OVERLAY_FIG);
            if (c1 == (f64)g_f32(ctx, o + FIG_TRAIL_ANCHOR_X) && c1 != (f64)g_f32(ctx, o + FIG_TRAIL_TARGET_X)) st_f32(ctx, o + FIG_TRAIL_ANCHOR_X, g_f32(ctx, o + FIG_TRAIL_TARGET_X));
            o = rd(ctx, GAME_OVERLAY_FIG);
            {
                const f64 f2 = g_f32(ctx, o + FIG_TRAIL_ANCHOR_Y), f470 = g_f32(ctx, o + FIG_TRAIL_TARGET_Y);
                const int put = c2 == f2 ? c2 != f470 : (c2 != f470 && !(f470 >= f2));
                if (put) st_f32(ctx, o + FIG_TRAIL_ANCHOR_Y, g_f32(ctx, o + FIG_TRAIL_TARGET_Y));
            }
            o = rd(ctx, GAME_OVERLAY_FIG);
            const f64 rise = g_f32(ctx, o + FIG_RISE);
            if (!(rise <= (f64)g_f32(ctx, GUEST_R2 - 0x43B0))) {   /* r2-0x43B0 = 0.01 */
                if ((s32)rd(ctx, o + FIG_TRAIL_COUNT) < 4 && c1 != (f64)g_f32(ctx, o + FIG_TRAIL_TARGET_X) && c2 != (f64)g_f32(ctx, o + FIG_TRAIL_TARGET_Y)) {
                    R_LFS(3, o + FIG_RISE); R_LFS(2, o + FIG_TRAIL_TARGET_X); R_LFS(1, o + FIG_TRAIL_TARGET_Y);
                    R_FSUBS(0, 2, 1); R_FMADDS(0, 3, 0, 1);
                    for (u32 i = 0; i < 0xC; i += 4) mem_write32(ctx, f + 0x24 + i, rd(ctx, GAME_OVERLAY_TRAIL_BASE + i));
                    R_STFS(0, f + 0x2C);
                    guest_call(ctx, PSO3_Nj_PushMatrix);
                    guest_call(ctx, PSO3_Nj_CalcPoint, 0, f + 0x24, f + 0x18);
                    guest_call(ctx, PSO3_Nj_SetMatrix, 0, rd(ctx, GAME_OVERLAY_TRAIL_MTX));
                    const u32 o2 = rd(ctx, GAME_OVERLAY_FIG), n = rd(ctx, o2 + FIG_TRAIL_COUNT);
                    mem_write32(ctx, o2 + FIG_TRAIL_COUNT, n + 1);
                    guest_call(ctx, PSO3_Nj_CalcPoint, 0, f + 0x18, o2 + FIG_TRAIL_POINTS + n * 0xC);
                    guest_call(ctx, PSO3_Nj_PopMatrix);
                }
            } else {
                guest_call(ctx, PSO3_NjStateSave_Ctor, f + 0x30);
                guest_call(ctx, PSO3_Nj_PushMatrix);
                guest_call(ctx, PSO3_Nj_SetMatrix, 0, rd(ctx, GAME_OVERLAY_VIEW_MTX));
                guest_call(ctx, PSO3_Nj_InvertMatrix, 0);
                {
                    const u32 rm = rd(ctx, NJ_RENDER_MODE) | 0x10;
                    mem_write32(ctx, NJ_RENDER_MODE, rm);
                    mem_write32(ctx, NJ_RENDER_MODE, rm & 0xFFFFFDDFu);
                }
                o = rd(ctx, GAME_OVERLAY_FIG);
                if (rd(ctx, o + OVL_BUILD_FLAG) == 0) {
                    R_LFS(2, GUEST_R2 - 0x438C); R_LFS(3, o + FIG_REST_A); R_LFS(0, GUEST_R2 - 0x43E4); R_LFS(1, GUEST_R2 - 0x43FC);   /* r2-0x438C = 0.7, r2-0x43E4 = 0.1, r2-0x43FC = 0.5 */
                    R_FMADDS(2, 2, 3, 0); R_LFS(0, GUEST_R2 - 0x4408); R_FMADDS(1, 1, 3, 1);   /* r2-0x4408 = 1 */
                } else {
                    R_LFS(4, GUEST_R2 - 0x43FC); R_LFS(3, o + FIG_REST_A); R_LFS(2, GUEST_R2 - 0x43E4);   /* r2-0x43FC = 0.5, r2-0x43E4 = 0.1 */
                    R_FMADDS(1, 4, 3, 4); R_LFS(0, GUEST_R2 - 0x4408); R_FMADDS(2, 4, 3, 2);   /* r2-0x4408 = 1 */
                }
                R_STFS(0, f + 0x14); R_STFS(2, f + 8); R_STFS(1, f + 0xC); R_STFS(1, f + 0x10);
                guest_call(ctx, PSO3_Nj_SetConstantMaterial, f + 8);
                o = rd(ctx, GAME_OVERLAY_FIG);
                if (rd(ctx, o + OVL_BUILD_FLAG) != 0) {
                    if (rd(ctx, NJ_DRAW_MODE) & 2) {
                        if (c1 != (f64)g_f32(ctx, o + FIG_TRAIL_TARGET_X)) {
                            guest_call(ctx, PSO3_Nj_PushMatrix);
                            R_LFS(1, GUEST_R2 - 0x441C); R_FMR(3, 1); R_LFS(2, rd(ctx, GAME_OVERLAY_FIG) + FIG_TRAIL_MARK);   /* r2-0x441C = 0 */
                            guest_call(ctx, PSO3_Nj_TranslateM, 0);
                            R_LFS(2, GUEST_R2 - 0x4408); R_LFS(1, rd(ctx, GAME_OVERLAY_FIG) + FIG_REST_B); R_FMR(3, 1);   /* r2-0x4408 = 1 */
                            guest_call(ctx, PSO3_Nj_Scale, 0);
                            guest_call(ctx, PSO3_Nj_PopMatrix);
                        }
                        guest_call(ctx, PSO3_CardFigure_DrawRotatedMarker, rd(ctx, GAME_OVERLAY_FIG), 0);
                    }
                } else if (rd(ctx, NJ_DRAW_MODE) & 2) {
                    R_LFS(31, o + FIG_TRAIL_ANCHOR_Y);
                    if (c2 == ctx->fpr[31]) R_LFS(31, GUEST_R2 - 0x441C);   /* r2-0x441C = 0 */
                    guest_call(ctx, PSO3_CardFigure_DrawRotatedMarker, o, 1);
                    guest_call(ctx, PSO3_Nj_PushMatrix);
                    R_LFS(1, GUEST_R2 - 0x441C); R_FMR(3, 31); R_FMR(2, 1);   /* r2-0x441C = 0 */
                    guest_call(ctx, PSO3_Nj_TranslateM, 0);
                    guest_call(ctx, PSO3_Nj_RotateX, 0, 0x4000);
                    R_LFS(1, GUEST_R2 - 0x4400); R_LFS(0, rd(ctx, GAME_OVERLAY_FIG) + FIG_REST_B); R_LFS(2, GUEST_R2 - 0x4408);   /* r2-0x4400 = 0.2, r2-0x4408 = 1 */
                    R_FMULS(1, 1, 0); R_FMR(3, 1);
                    guest_call(ctx, PSO3_Nj_Scale, 0);
                    guest_call(ctx, PSO3_Nj_PopMatrix);
                }
                guest_call(ctx, PSO3_Nj_PopMatrix);
                guest_call(ctx, PSO3_NjStateSave_Dtor, f + 0x30, (u32)-1);
            }
        }
    }
    /* step 3: clear the overlay globals and put the texture list back */
    mem_write32(ctx, GAME_OVERLAY_FIG, 0);
    mem_write32(ctx, GAME_OVERLAY_SCALED, 0);
    mem_write16(ctx, GAME_OVERLAY_SLOT, 0xFFFF);
    mem_write32(ctx, rd(ctx, NJ_TEXLIST_PTR) + TLCTX_LIST_PTR, saved_tl);
    ctx->ps1[31] = g_f32(ctx, f + 0x6C); ctx->fpr[31] = s31f;
    lmw(ctx, 29, s);
    port_frame_leave(ctx, 0x70);
}

/* PSO3_TCFigureHumor_DrawBody(obj) (original: 0x801F4C88): with rotation interpolation on: a normal body
 * (no flag 0x2000000 at +0x30, no +0xCFC) lit by the object lights (unless the special camera area)
 * and drawn in a pushed matrix - material state saved (+0x608), the transparency material, texture
 * list +0xCF4, the motion, the state put back, the attached parts - then the scene light back; else
 * the motion with callback (+0xF8, +0xE0, f1 = +0xC0) */
void port_TCFigureHumor_DrawBody(CPUState* ctx) {
    const u32 o = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x10);
    u32 s[2];
    stmw(ctx, f + 8, 30, s);
    ctx->gpr[30] = o; ctx->gpr[31] = 0;
    /* sp: the special camera area is active (no object lighting then) */
    const int sp = ((guest_call(ctx, PSO3_Obj_Get1C, GAME_SPECIALCAM_OBJ) & 0x20) && guest_call(ctx, PSO3_Scene_IsSpecialCameraArea) != 0);
    ctx->gpr[31] = (u32)sp;
    guest_call(ctx, PSO3_Nj_MotionRotAltInterpOn);
    if (guest_call(ctx, PSO3_TestFlagsAt30, o, 0x2000000) == 0 && rd(ctx, o + FIG_HUMOR_FLAGS) == 0) {
        if (!sp) guest_call(ctx, PSO3_TObjEnemyBase_ApplyObjectLighting, o);
    /* normal body: draw with transparency material and attached parts */
        guest_call(ctx, PSO3_Nj_PushMatrix);
        guest_call(ctx, PSO3_TParticleCtrl_CopyRgba_Thunk3, o + FIG_HUMOR_MATERIAL);
        guest_call(ctx, PSO3_TObjPlayer_SetTransparencyMaterial, o);
        guest_call(ctx, PSO3_Nj_SetTexList, o + FIG_HUMOR_TEXLIST);
        guest_call(ctx, PSO3_TObjMotion_DrawWithCallback, o);
        guest_call(ctx, PSO3_Nj_ApplyMaterialState, o + FIG_HUMOR_MATERIAL);
        guest_call(ctx, PSO3_TObjPlayer_DrawAttachedParts, o);
        guest_call(ctx, PSO3_Nj_PopMatrix);
        if (!sp) guest_call(ctx, PSO3_Light_ApplySceneLight);
    /* flagged body: only the motion with its callback */
    } else {
        guest_call(ctx, PSO3_Nj_PushMatrix);
        R_LFS(1, o + FIG_FRAME);
        guest_call(ctx, PSO3_TObjPlayer_DrawMotionWithCallback, o, rd(ctx, o + FIG_MOTION), rd(ctx, o + 0xE0));
        guest_call(ctx, PSO3_Nj_PopMatrix);
    }
    guest_call(ctx, PSO3_Nj_MotionRotAltInterpOff);
    lmw(ctx, 30, s);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_TCFigurePlayer_DrawModel(obj) (original: 0x801F4D74): with rotation interpolation on: a normal
 * body lit by the object lights (unless the special camera area) for the (empty) extra draw, then the
 * scene light back */
void port_TCFigurePlayer_DrawModel(CPUState* ctx) {
    const u32 o = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x10);
    u32 s[2];
    stmw(ctx, f + 8, 30, s);
    ctx->gpr[30] = o; ctx->gpr[31] = 0;
    /* sp: the special camera area is active (no object lighting then) */
    const int sp = ((guest_call(ctx, PSO3_Obj_Get1C, GAME_SPECIALCAM_OBJ) & 0x20) && guest_call(ctx, PSO3_Scene_IsSpecialCameraArea) != 0);
    ctx->gpr[31] = (u32)sp;
    guest_call(ctx, PSO3_Nj_MotionRotAltInterpOn);
    if (guest_call(ctx, PSO3_TestFlagsAt30, o, 0x2000000) == 0 && rd(ctx, o + FIG_HUMOR_FLAGS) == 0) {
        if (!sp) guest_call(ctx, PSO3_TObjEnemyBase_ApplyObjectLighting, o);
    /* the (empty) extra draw */
        guest_call(ctx, PSO3_TObjPlayer_DrawExtra_Nop, o);
        if (!sp) guest_call(ctx, PSO3_Light_ApplySceneLight);
    }
    guest_call(ctx, PSO3_Nj_MotionRotAltInterpOff);
    lmw(ctx, 30, s);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_TCFigureHumor_DrawBodyIfOwned(fig) (original: 0x80200DF4): the owning player's body */
void port_TCFigureHumor_DrawBodyIfOwned(CPUState* ctx) {
    const u32 o = ctx->gpr[3];
    const u32 s31 = frame31(ctx, o);
    /* the figure's owning player, if any */
    const u32 p = humor_owned_player(ctx, o);
    if (p) guest_call(ctx, PSO3_TCFigureHumor_DrawBody, p);
    leave31(ctx, s31);
}

/* PSO3_TCFigureHumor_DrawModel(fig) (original: 0x80200DA4): the owning player's model */
void port_TCFigureHumor_DrawModel(CPUState* ctx) {
    const u32 o = ctx->gpr[3];
    const u32 s31 = frame31(ctx, o);
    /* the figure's owning player, if any */
    const u32 p = humor_owned_player(ctx, o);
    if (p) guest_call(ctx, PSO3_TCFigurePlayer_DrawModel, p);
    leave31(ctx, s31);
}

/* TCAeLayBattle0: the layer count and the two effect pointer lists (0 and 0x90) */
enum { LAYBATTLE_COUNT = 0x120, LAYBATTLE_LIST_B = 0x90 };

/* PSO3_TCAeLayBattle0_Render(lay) (original: 0x80267A28): the Ae frame, then its layers (+0x120) updated */
void port_TCAeLayBattle0_Render(CPUState* ctx) {
    const u32 o = ctx->gpr[3];
    const u32 s31 = frame31(ctx, o);
    /* the Ae frame, then queue the layers' effects */
    guest_call(ctx, PSO3_TCAeFrm_Render, o);
    guest_call(ctx, PSO3_TCAeLayBattle0_UpdateLayers, o + LAYBATTLE_COUNT);
    leave31(ctx, s31);
}

/* ---- the creature figure's second render, the player's attached parts ---- */

/* PSO3_TCFigureCreatureBase_Render2(fig) (original: 0x8020DB60): for a shown figure (virtual +0xD4 top
 * byte, +0x100) with a map-folder entry: inside a Ninja state save, with flag 0x400 set and fog off,
 * a pushed matrix - the cine figure's (CineFigure_GetMotionFrameCounter) when the card's motion frame
 * is in its clip, else +0x174..+0x17C turned by +0x188 (yaw) - scaled up over the first 0x3C steps
 * (+0x534: r2-0x441C below 0x1E, then (t - 0x1E) / r2-0x4414, y by r2-0x4408), and virtuals +0xD8 /
 * +0xDC drawn */
void port_TCFigureCreatureBase_Render2(CPUState* ctx) {
    const u32 fig = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x40);
    u32 s[2];
    stmw(ctx, f + 0x38, 30, s);
    ctx->gpr[30] = fig;
    /* a shown figure (virtual colour has alpha, FIG_FLAGS100 set) with a map-folder entry is drawn */
    guest_call(ctx, PSO3_TCFigureCreatureBase_GetCardSlotObj, fig, (u32)-1);
    ctx->gpr[12] = rd(ctx, rd(ctx, fig + OBJ_VTABLE) + FIGVT_GET_COLOR);
    if ((guest_call(ctx, ctx->gpr[12], fig) & 0xFF000000u) == 0 || rd(ctx, fig + FIG_FLAGS100) == 0) goto out;
    if (guest_call(ctx, PSO3_TCFigureCreatureBase_GetMapFolderEntry, guest_call(ctx, PSO3_TCFigureCreatureBase_GetOwnerCardData, fig)) == 0) goto out;
    {
    /* the cine figure's matrix when the card's motion frame is inside a clip, else the figure's own position */
        u32 mtx = 0;
        ctx->gpr[31] = 0;
        u32 d = guest_call(ctx, PSO3_CardSlot_GetSubD8, guest_call(ctx, PSO3_TCFigureCreatureBase_GetCardSlotObj, fig, (u32)-1));
        if (guest_call(ctx, PSO3_Motion_IsFrameInClip, (u32)(s32)(s16)mem_read16(ctx, d + 6)) != 0) {
            d = guest_call(ctx, PSO3_CardSlot_GetSubD8, guest_call(ctx, PSO3_TCFigureCreatureBase_GetCardSlotObj, fig, (u32)-1));
            const u32 k = guest_call(ctx, PSO3_Motion_IsFrameInClip_Thunk, (u32)(s32)(s16)mem_read16(ctx, d + 6));
            if (k == 0) goto out;
            mtx = guest_call(ctx, PSO3_CineFigure_GetMotionFrameCounter, k);
            ctx->gpr[31] = mtx;
        }
    /* draw inside a Ninja state save with flag 0x400 and fog off */
        guest_call(ctx, PSO3_TObjEnemy_SetFlag400, fig);
        guest_call(ctx, PSO3_TCFigureCreatureBase_FogDisable_Push);
        guest_call(ctx, PSO3_NjStateSave_Ctor, f + 8);
        guest_call(ctx, PSO3_Nj_PushMatrix);
        if (mtx) guest_call(ctx, PSO3_Nj_MultiMatrix, 0, mtx);
        else {
            R_LFS(1, fig + FIG_POS); R_LFS(2, fig + FIG_POS + 4); R_LFS(3, fig + FIG_POS + 8);
            guest_call(ctx, PSO3_Nj_TranslateM, 0);
            guest_call(ctx, PSO3_Nj_RotateY, 0, rd(ctx, fig + FIG_YAW));
        }
    /* scale up over the first 0x3C steps: 0.0 below 0x1E, then (t - 0x1E) / 30.0 */
        const s32 t = (s32)rd(ctx, fig + FIG_APPEAR_TIMER);
        if (t != 0 && t < 0x3C) {
            if (t < 0x1E) R_LFS(1, GUEST_R2 - 0x441C);   /* r2-0x441C = 0 */
            else {
                mem_write32(ctx, f + 0x2C, (u32)(t - 0x1E) ^ 0x80000000u); mem_write32(ctx, f + 0x28, 0x43300000u);
                ctx->fpr[2] = lfd_at(ctx, GAME_MAGIC_S32_G);
                R_LFS(0, GUEST_R2 - 0x4414);   /* r2-0x4414 = 30 */
                ctx->fpr[1] = lfd_at(ctx, f + 0x28);
                R_FSUBS(1, 1, 2); R_FDIVS(1, 1, 0);
            }
            R_FMR(3, 1); R_LFS(2, GUEST_R2 - 0x4408);   /* r2-0x4408 = 1 */
            guest_call(ctx, PSO3_Nj_Scale, 0);
        }
    /* draw the two parts (virtuals 0xD8 / 0xDC) */
        ctx->gpr[12] = rd(ctx, rd(ctx, fig + OBJ_VTABLE) + FIGVT_DRAW_PART_A); guest_call(ctx, ctx->gpr[12], fig);
        ctx->gpr[12] = rd(ctx, rd(ctx, fig + OBJ_VTABLE) + FIGVT_DRAW_PART_B); guest_call(ctx, ctx->gpr[12], fig);
        guest_call(ctx, PSO3_Nj_PopMatrix);
        guest_call(ctx, PSO3_NjStateSave_Dtor, f + 8, (u32)-1);
        guest_call(ctx, PSO3_TCFigureCreatureBase_FogEnable_Pop);
        guest_call(ctx, PSO3_TObjEnemy_ClearFlag400, fig);
    }
out:
    lmw(ctx, 30, s);
    port_frame_leave(ctx, 0x40);
}

/* PSO3_TCFigureCreatureBase_Render(fig) (original: 0x8020DD20): the creature figure's draw, with its
 * owner's card data present (and TObject_CallVf12 of it), inside a Ninja state save, the base material
 * GAME_FIGURE_BASE_MATERIAL: a kind-3 card below r2-0x43DC (+0x4E8) in the opaque pass first gets a
 * shadow-material pass (fading by +0x4E8); then, for a shown figure with a map-folder entry, inside a
 * second save: the cine figure's matrix (motion frame in clip; out of clip ends the draw), the colour
 * from the figure's virtual +0xD4 (alpha below 0xF5: translucent pass only, the draw mode 3 unless +0x216
 * flag 1, render mode +0x820 / -0x211, constant attribute 0x800, the ARGB as material; opaque: the draw
 * mode 3 / skip in the opaque pass, a tint when R, G, B are all below 0xF0); object lighting (or the
 * special-camera scissor), the inverse view matrix (GAME_OVERLAY_TRAIL_MTX), +0x4A8 / +0x474 reset,
 * fog off for flagged owners, the body drawn (virtuals +0xD8 / +0xB0 / +0xDC / +0xB4, +0xA8 / +0xAC
 * around them while +0x19C flag 0x40 counts +0x1A0 past +0x212) at the cine matrix or +0x174.. (y
 * raised by +0x1E8 + +0x42C) turned by +0x188; then the label (+0x114) placed over the figure's
 * projected head (+0x210 above it) when the owner has a seat */
void port_TCFigureCreatureBase_Render(CPUState* ctx) {
    const u32 fig = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0xE0);
    u32 s[5];
    stmw(ctx, f + 0xCC, 27, s);
    ctx->gpr[29] = fig;
    const u32 slot = guest_call(ctx, PSO3_TCFigureCreatureBase_GetCardSlotObj, fig, (u32)-1);
    ctx->gpr[28] = slot;
    if (guest_call(ctx, PSO3_TCFigureCreatureBase_GetOwnerCardData, fig) == 0) goto out;
    if (guest_call(ctx, PSO3_TObject_CallVf12, guest_call(ctx, PSO3_TCFigureCreatureBase_GetOwnerCardData, fig), (u32)-1) == 0) goto out;
    /* outer Ninja state save, special-camera test, the base material */
    guest_call(ctx, PSO3_NjStateSave_Ctor, f + 0x84);
    {
        ctx->gpr[31] = 0;
        const int sp = (guest_call(ctx, PSO3_Obj_Get1C, GAME_SPECIALCAM_OBJ) & 0x20) && guest_call(ctx, PSO3_Scene_IsSpecialCameraArea) != 0;
        ctx->gpr[31] = (u32)sp;
        guest_call(ctx, PSO3_Nj_SetConstantMaterial, GAME_FIGURE_BASE_MATERIAL);
    /* kind-3 card below the fade limit in the opaque pass: first a shadow-material pass */
        if ((s16)mem_read16(ctx, guest_call(ctx, PSO3_CardSlot_GetSubD8, slot) + 4) == 3 && !sp) {
            R_LFS(1, fig + FIG_FADE); R_LFS(0, GUEST_R2 - 0x43DC);   /* r2-0x43DC = 0.99 */
            if (!(ctx->fpr[1] >= ctx->fpr[0]) && (rd(ctx, NJ_DRAW_MODE) & 2)) {
                guest_call(ctx, PSO3_NjStateSave_Ctor, f + 0x64);
                {
                    const u32 rm = rd(ctx, NJ_RENDER_MODE) | 0x10;
                    mem_write32(ctx, NJ_RENDER_MODE, rm);
                    mem_write32(ctx, NJ_RENDER_MODE, rm & 0xFFFFFDDFu);
                }
                R_LFS(0, GUEST_R2 - 0x43D0); R_LFS(1, fig + FIG_FADE);   /* r2-0x43D0 = 0.8 */
                if (!(ctx->fpr[1] <= ctx->fpr[0])) {
                    R_FSUBS(0, 1, 0); R_LFS(1, GUEST_R2 - 0x43D4); R_LFS(2, GUEST_R2 - 0x43D8);   /* r2-0x43D4 = 5, r2-0x43D8 = 0.6 */
                    R_FMULS(0, 1, 0);
                    set_both(ctx, 1, fnmsubs_x(ctx, ctx->fpr[2], ctx->fpr[0], ctx->fpr[2]));
                } else R_LFS(1, GUEST_R2 - 0x43D8);   /* r2-0x43D8 = 0.6 */
                R_LFS(0, GUEST_R2 - 0x43D0);   /* r2-0x43D0 = 0.8 */
                R_STFS(1, f + 0x34); R_STFS(0, f + 0x38); R_STFS(0, f + 0x3C); R_STFS(0, f + 0x40);
                guest_call(ctx, PSO3_Nj_SetConstantMaterial, f + 0x34);
                guest_call(ctx, PSO3_Nj_PushMatrix);
                R_LFS(2, GUEST_R2 - 0x43E4); R_LFS(0, fig + FIG_CELL_FLOOR); R_LFS(1, fig + FIG_POS); R_FADDS(2, 2, 0); R_LFS(3, fig + FIG_POS + 8);   /* r2-0x43E4 = 0.1 */
                guest_call(ctx, PSO3_Nj_TranslateM, 0);
                guest_call(ctx, PSO3_Nj_RotateY, 0, rd(ctx, fig + FIG_YAW));
                guest_call(ctx, PSO3_Nj_PopMatrix);
                guest_call(ctx, PSO3_NjStateSave_Dtor, f + 0x64, (u32)-1);
            }
        }
    /* only a shown figure with a map-folder entry goes on */
        ctx->gpr[12] = rd(ctx, rd(ctx, fig + OBJ_VTABLE) + FIGVT_GET_COLOR);
        if ((guest_call(ctx, ctx->gpr[12], fig) & 0xFF000000u) == 0 || rd(ctx, fig + FIG_FLAGS100) == 0
            || guest_call(ctx, PSO3_TCFigureCreatureBase_GetMapFolderEntry, guest_call(ctx, PSO3_TCFigureCreatureBase_GetOwnerCardData, fig)) == 0) {
            guest_call(ctx, PSO3_NjStateSave_Dtor, f + 0x84, (u32)-1);
            goto out;
        }
    /* inner Ninja state save: colour from the figure, cine matrix, draw / render mode and constant material by translucency */
        guest_call(ctx, PSO3_NjStateSave_Ctor, f + 0x44);
        ctx->gpr[12] = rd(ctx, rd(ctx, fig + OBJ_VTABLE) + FIGVT_GET_COLOR);
        u32 col = guest_call(ctx, ctx->gpr[12], fig);
        ctx->gpr[28] = col;
        const u32 dm = rd(ctx, NJ_DRAW_MODE);
        ctx->gpr[27] = dm;
        u32 mtx = 0;
        ctx->gpr[30] = 0;
        int quit = 0;
        {
            u32 d = guest_call(ctx, PSO3_CardSlot_GetSubD8, guest_call(ctx, PSO3_TCFigureCreatureBase_GetCardSlotObj, fig, (u32)-1));
            if (guest_call(ctx, PSO3_Motion_IsFrameInClip, (u32)(s32)(s16)mem_read16(ctx, d + 6)) != 0) {
                d = guest_call(ctx, PSO3_CardSlot_GetSubD8, guest_call(ctx, PSO3_TCFigureCreatureBase_GetCardSlotObj, fig, (u32)-1));
                const u32 k = guest_call(ctx, PSO3_Motion_IsFrameInClip_Thunk, (u32)(s32)(s16)mem_read16(ctx, d + 6));
                if (k) { mtx = guest_call(ctx, PSO3_CineFigure_GetMotionFrameCounter, k); ctx->gpr[30] = mtx; }
                else quit = 1;
            }
        }
    /* translucent colour (alpha below 0xF5): translucent pass only; opaque: tint when R, G, B are all below 0xF0 */
        if (!quit) {
            if (((col >> 24) & 0xFF) < 0xF5) {
                if (!(dm & 2) || !(col & 0xF0000000u)) quit = 1;
                else {
                    if (!(mem_read16(ctx, fig + FIG_DRAW_FLAGS) & 1)) guest_call(ctx, NJ_FN_SET_DRAW_MODE, 3);
                    ctx->gpr[12] = rd(ctx, rd(ctx, fig + OBJ_VTABLE) + FIGVT_GET_COLOR);
                    col = guest_call(ctx, ctx->gpr[12], fig);
                    ctx->gpr[28] = col;
                    {
                        const u32 rm = rd(ctx, NJ_RENDER_MODE) | 0x820;
                        mem_write32(ctx, NJ_RENDER_MODE, rm);
                        mem_write32(ctx, NJ_RENDER_MODE, rm & 0xFFFFFDEFu);
                    }
                    guest_call(ctx, PSO3_Nj_SetConstantAttr, (u32)-1, 0x800);
                    static const u32 mw[4] = { 0xA8, 0xB0, 0xB8, 0xC0 }, sh[4] = { 24, 16, 8, 0 };
                    figure_colour(ctx, col, f, mw, sh, 4, f + 0x24, g_f32(ctx, GUEST_R2 - 0x43C8), g_f32(ctx, GUEST_R2 - 0x43CC));   /* r2-0x43C8 = 0.00390625, r2-0x43CC = -1 */
                    guest_call(ctx, PSO3_Nj_SetConstantMaterial, f + 0x24);
                }
            } else {
                if (!(mem_read16(ctx, fig + FIG_DRAW_FLAGS) & 1)) {
                    if (dm & 2) quit = 1;
                    else guest_call(ctx, NJ_FN_SET_DRAW_MODE, 3);
                }
                if (!quit && ((col >> 16) & 0xFF) < 0xF0 && ((col >> 8) & 0xFF) < 0xF0 && (col & 0xFF) < 0xF0) {
                    const u32 rm = rd(ctx, NJ_RENDER_MODE) | 0x820;
                    mem_write32(ctx, NJ_RENDER_MODE, rm);
                    mem_write32(ctx, NJ_RENDER_MODE, rm & 0xFFFFFDEFu);
                    static const u32 mw[3] = { 0xC0, 0xB8, 0xB0 }, sh[3] = { 16, 8, 0 };
                    R_LFS(6, GUEST_R2 - 0x441C); R_STFS(6, f + 0x14);   /* r2-0x441C = 0 */
                    figure_colour(ctx, col, f, mw, sh, 3, f + 0x18, g_f32(ctx, GUEST_R2 - 0x43C8), g_f32(ctx, GUEST_R2 - 0x43CC));   /* r2-0x43C8 = 0.00390625, r2-0x43CC = -1 */
                    guest_call(ctx, PSO3_Nj_SetConstantMaterial, f + 0x14);
                }
            }
        }
        if (quit) {
            guest_call(ctx, PSO3_NjStateSave_Dtor, f + 0x44, (u32)-1);
            guest_call(ctx, PSO3_NjStateSave_Dtor, f + 0x84, (u32)-1);
            goto out;
        }
    /* lighting, then the inverse view matrix and the trail reset */
        if (sp) guest_call(ctx, PSO3_SpecialCam_SetupScissorOnly, fig + FIG_POS);
        else guest_call(ctx, PSO3_TObjEnemyBase_ApplyObjectLighting, fig);
        guest_call(ctx, PSO3_Nj_GetMatrix, rd(ctx, GAME_OVERLAY_TRAIL_MTX));
        guest_call(ctx, PSO3_Nj_InvertMatrix, rd(ctx, GAME_OVERLAY_TRAIL_MTX));
        mem_write32(ctx, fig + OVL_ANCHOR_N, 0);
        mem_write32(ctx, fig + FIG_TRAIL_COUNT, 0);
        const s32 lim = (s32)(s16)mem_read16(ctx, fig + FIG_DAMAGE_LIMIT);
        const int counting = (rd(ctx, fig + FIG_STATE_FLAGS) & 0x40) && rd(ctx, fig + FIG_COUNTER) > (u32)lim && lim >= 0;
        ctx->gpr[27] = (u32)counting;
        ctx->gpr[28] = 0;
        const int fog = (guest_call(ctx, PSO3_Object_Get14, guest_call(ctx, PSO3_Obj_GetSub20, guest_call(ctx, PSO3_TCFigureCreatureBase_GetOwnerCardData, fig))) & 0x20) != 0;
        ctx->gpr[28] = (u32)fog;
        if (fog) guest_call(ctx, PSO3_TCFigureCreatureBase_FogDisable_Push);
    /* place the figure at the cine matrix or its own position, draw the parts with the begin / end ticks while counting */
        guest_call(ctx, PSO3_Nj_PushMatrix);
        if (mtx) {
            guest_call(ctx, PSO3_Nj_MultiMatrix, 0, mtx);
            const u32 yaw = guest_call(ctx, PSO3_Object_GetNested14);
            guest_call(ctx, PSO3_Nj_RotateY, 0, yaw);
        } else {
            R_LFS(1, fig + FIG_POS + 4); R_LFS(0, fig + FIG_HEIGHT_A); R_LFS(2, fig + FIG_HEIGHT_B); R_FADDS(0, 1, 0);
            R_LFS(1, fig + FIG_POS); R_LFS(3, fig + FIG_POS + 8); R_FADDS(2, 2, 0);
            guest_call(ctx, PSO3_Nj_TranslateM, 0);
            guest_call(ctx, PSO3_Nj_RotateY, 0, rd(ctx, fig + FIG_YAW));
        }
        if (counting) { ctx->gpr[12] = rd(ctx, rd(ctx, fig + OBJ_VTABLE) + FIGVT_TICK_BEGIN); guest_call(ctx, ctx->gpr[12], fig, (u32)-1); }
        guest_call(ctx, PSO3_Gx_SetupTevAndTex);
        static const u32 vf[4] = { 0xD8, 0xB0, 0xDC, 0xB4 };
        for (u32 i = 0; i < 4; i++) { ctx->gpr[12] = rd(ctx, rd(ctx, fig + OBJ_VTABLE) + vf[i]); guest_call(ctx, ctx->gpr[12], fig); }
        guest_call(ctx, PSO3_Nj_ResetStateIfFlag);
        if (counting) { ctx->gpr[12] = rd(ctx, rd(ctx, fig + OBJ_VTABLE) + FIGVT_TICK_END); guest_call(ctx, ctx->gpr[12], fig, (u32)-1); }
        guest_call(ctx, PSO3_Nj_PopMatrix);
        if (fog) guest_call(ctx, PSO3_TCFigureCreatureBase_FogEnable_Pop);
        if (sp) guest_call(ctx, PSO3_SpecialCam_EndDraw, 1);
        else guest_call(ctx, PSO3_Light_ApplySceneLight);
    /* the label over the projected head, when the owner has a seat */
        if (rd(ctx, fig + FIG_LABEL) != 0
            && guest_call(ctx, PSO3_Object_CallVf12AndGetSeatA, guest_call(ctx, PSO3_TCFigureCreatureBase_GetOwnerCardData, fig)) != 0) {
            R_LFS(0, fig + FIG_POS);
            mem_write32(ctx, f + 0xC0, 0x43300000u);
            R_LFS(3, GUEST_R2 - 0x43C4);   /* r2-0x43C4 = 3 */
            R_STFS(0, f + 8);
            ctx->fpr[1] = lfd_at(ctx, GAME_MAGIC_U32_F);
            mem_write32(ctx, f + 0xC4, mem_read16(ctx, fig + FIG_HEAD_OFFSET));
            R_LFS(2, fig + FIG_POS + 4);
            ctx->fpr[0] = lfd_at(ctx, f + 0xC0);
            R_FSUBS(0, 0, 1); R_FADDS(0, 2, 0); R_FADDS(0, 3, 0); R_STFS(0, f + 0xC);
            R_LFS(0, fig + FIG_POS + 8); R_STFS(0, f + 0x10);
            if (guest_call(ctx, PSO3_Camera_ProjectAndTestFront, f + 8) != 0) {
                if ((int8_t)mem_read8(ctx, GAME_FIGURE_LABEL_DX + 4) == 0) {
                    R_LFS(0, GUEST_R2 - 0x441C); mem_write8(ctx, GAME_FIGURE_LABEL_DX + 4, 1); R_STFS(0, GAME_FIGURE_LABEL_DX);   /* r2-0x441C = 0 */
                }
                if ((int8_t)mem_read8(ctx, GAME_FIGURE_LABEL_DY + 4) == 0) {
                    R_LFS(0, GUEST_R2 - 0x43C0); mem_write8(ctx, GAME_FIGURE_LABEL_DY + 4, 1); R_STFS(0, GAME_FIGURE_LABEL_DY);   /* r2-0x43C0 = -5 */
                }
                R_LFS(3, f + 8); R_LFS(1, GAME_FIGURE_LABEL_DX); R_LFS(2, f + 0xC); R_LFS(0, GAME_FIGURE_LABEL_DY);
                R_FSUBS(1, 3, 1); R_FADDS(2, 2, 0);
                guest_call(ctx, PSO3_CardObj_SetXY18, rd(ctx, fig + FIG_LABEL));
                R_LFS(1, GUEST_R2 - 0x43CC); R_LFS(0, f + 0x10); R_FDIVS(1, 1, 0);   /* r2-0x43CC = -1 */
                guest_call(ctx, PSO3_Ae_SetF20, rd(ctx, fig + FIG_LABEL));
                guest_call(ctx, PSO3_BattleUi_QueueFx12, rd(ctx, fig + FIG_LABEL));
            }
        }
        guest_call(ctx, PSO3_NjStateSave_Dtor, f + 0x44, (u32)-1);
        guest_call(ctx, PSO3_NjStateSave_Dtor, f + 0x84, (u32)-1);
    }
out:
    lmw(ctx, 27, s);
    port_frame_leave(ctx, 0xE0);
}

/* dice frame fields (on top of the FRM_ ones): shown face, the slot is held, the roll tracker */
enum { DICE_FACE = 0xD8, DICE_HELD = 0xE0, DICE_ROLL = 0xE4 };

/* PSO3_TCAeFrmDice_Update(frm) (original: 0x80214818): the Ae-frame step, then the dice face colour
 * +0x58 (0x00FFFFFF dimmed / -1 full) by the frame kind (+0x4C pairs 0x21E/0x2AC, 0x220/0x2AE,
 * 0x222/0x2B0, 0x224/0x2B2, 0x226/0x2B4) from the slot's state (Object_GetAt64c0 into +0xE0, the
 * Ae layout flags, the player's +0x22C / +0x228 fields); a phase-3 slot whose object is idle and not
 * in state 2 dims +0x54; the shown face +0xD8 (a player field or Object_Load65c0 by the kind's side;
 * a change while the slot is busy dims +0x54) into +0x38; the 0x21E / 0x2AC kinds track the roll
 * (DiceFrame_TrackRoll at +0xE4). Without a battle object of phase 3 or more: +0x58 = 0x00FFFFFF */
void port_TCAeFrmDice_Update(CPUState* ctx) {
    const u32 frm = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x20);
    u32 s[5];
    stmw(ctx, f + 0xC, 27, s);
    ctx->gpr[29] = frm;
    /* the plain frame step, then the battle object of the frame's slot */
    guest_call(ctx, PSO3_TCAeFrm_Update, frm);
    ctx->gpr[30] = 0;
    u32 bo;
    {
        const u32 x = guest_call(ctx, PSO3_TCFrameItem_Get_20, frm);
        bo = guest_call(ctx, PSO3_TObject_CallVf13, x, (u32)(s32)(s16)mem_read16(ctx, frm + FRM_AE_SLOT));
    }
    ctx->gpr[28] = bo;
    const u32 lay = guest_call(ctx, PSO3_Object_ProcessM, frm);
    ctx->gpr[31] = lay;
    int phase_ok = 0;
    if (bo) { ctx->gpr[12] = rd(ctx, rd(ctx, bo + PLAYER_VTABLE) + VT_PHASE); phase_ok = (s32)guest_call(ctx, ctx->gpr[12], bo) >= 3; }
    /* before phase 3 the face colour is dimmed (0x00FFFFFF) */
    if (!phase_ok) { mem_write32(ctx, frm + FRM_COLOR_BASE, 0x00FFFFFFu); goto out; }
    /* is the slot held, is its layout free */
    mem_write32(ctx, frm + DICE_HELD, dice_query(ctx, frm, PSO3_Object_GetAt64c0) != 0 ? 1 : 0);
    const u32 held = rd(ctx, frm + DICE_HELD);
    ctx->gpr[28] = held;
    int free_ = 1;
    if (dice_query(ctx, frm, PSO3_Object_GetAt65e0) != 0) {
        if (lay == 0 || (guest_call(ctx, PSO3_Ae_Get4, lay) & 0x100) || (guest_call(ctx, PSO3_Ae_Get4, lay) & 0x40)) free_ = 0;
    }
    ctx->gpr[27] = (u32)free_;
    s32 side;
    int track = 0;
    /* the face colour by the layout element (the dice faces of the two sides) */
    const s32 kind = (s32)rd(ctx, frm + FRM_LAYOUT_ELEM);
    if (kind == 0x21E || kind == 0x2AC || kind == 0x226 || kind == 0x2B4) {
        side = (kind == 0x21E || kind == 0x2AC) ? 0 : 1;
        ctx->gpr[31] = (u32)side;
        if ((kind == 0x21E || kind == 0x2AC) ? held != 0 : held == 0) mem_write32(ctx, frm + FRM_COLOR_BASE, 0xFFFFFFFFu);
        else if (dice_slot_ok(ctx, frm) && !free_ && !dice_fields_equal(ctx, frm)) mem_write32(ctx, frm + FRM_COLOR_BASE, 0x00FFFFFFu);
        else mem_write32(ctx, frm + FRM_COLOR_BASE, 0xFFFFFFFFu);
    } else if (kind == 0x222 || kind == 0x2B0 || kind == 0x220 || kind == 0x2AE || kind == 0x224 || kind == 0x2B2) {
        side = (kind == 0x222 || kind == 0x2B0) ? (held != 0) : (kind == 0x220 || kind == 0x2AE) ? -1 : 1;
        ctx->gpr[31] = (u32)side;
        const int dim = (dice_slot_ok(ctx, frm) && free_) || dice_fields_equal(ctx, frm);
        mem_write32(ctx, frm + FRM_COLOR_BASE, dim ? 0x00FFFFFFu : 0xFFFFFFFFu);
        if (kind == 0x224 || kind == 0x2B2) { track = 1; ctx->gpr[30] = 1; }
    } else {
        side = 1;
        ctx->gpr[31] = 1;
        mem_write32(ctx, frm + FRM_COLOR_BASE, 0xFFFFFFFFu);
    }
    /* an idle phase-3 slot not in state 2 dims the sprite colour */
    if (dice_slot_ok(ctx, frm) && dice_query(ctx, frm, PSO3_Object_GetAt66b0) == 3) {
        const u32 q = dice_obj(ctx, frm);
        ctx->gpr[12] = rd(ctx, rd(ctx, q + PLAYER_VTABLE) + 0x18);
        if (guest_call(ctx, ctx->gpr[12], q) == 0 && guest_call(ctx, PSO3_Object_Check50Is2, dice_obj(ctx, frm)) == 0)
            mem_write32(ctx, frm + FRM_COLOR, 0x00FFFFFFu);
    }
    /* the shown face: a player field (rolling) or the stored one; a change while busy dims the sprite */
    if (side < 0) mem_write32(ctx, frm + DICE_FACE, 0xFFFFFFFFu);
    else {
        u32 face;
        if (track) {
            const u32 sl = (u32)(s32)(s16)mem_read16(ctx, frm + FRM_AE_SLOT);
            ctx->gpr[28] = sl;
            const u32 x = guest_call(ctx, PSO3_TCFrameItem_Get_20, frm);
            face = guest_call(ctx, PSO3_Battle_GetPlayerField22c, guest_call(ctx, PSO3_TObject_CallVf12, x, sl), sl);
        } else {
            const u32 x = guest_call(ctx, PSO3_TCFrameItem_Get_20, frm);
            face = guest_call(ctx, PSO3_Object_Load65c0, x, (u32)side, (u32)(s32)(s16)mem_read16(ctx, frm + FRM_AE_SLOT));
        }
        ctx->gpr[30] = face;
        const s32 d = (s32)rd(ctx, frm + DICE_FACE);
        if (!(d >= 0 && d == (s32)face)) {
            if (d >= 0 && dice_query(ctx, frm, PSO3_Object_GetAt65e0) != 0) mem_write32(ctx, frm + FRM_COLOR, 0x00FFFFFFu);
            mem_write32(ctx, frm + DICE_FACE, face);
        }
    }
    {
        const s32 d = (s32)rd(ctx, frm + DICE_FACE);
        if (d >= 0) guest_call(ctx, PSO3_TCAeFrm_SetKind38, frm, (u32)d);
        else if (kind == 0x2AE || kind == 0x220) guest_call(ctx, PSO3_TCAeFrm_SetKind38, frm, 0);
    }
    {
    /* the first two elements track the roll */
        const s32 k2 = (s32)rd(ctx, frm + FRM_LAYOUT_ELEM);
        if (k2 == 0x2AC || k2 == 0x21E) guest_call(ctx, PSO3_DiceFrame_TrackRoll, frm + DICE_ROLL, rd(ctx, frm + DICE_FACE), frm);
    }
out:
    lmw(ctx, 27, s);
    port_frame_leave(ctx, 0x20);
}

/* ---- creature-figure card lookups, draw-line task helpers, anim state ---- */

/* PSO3_TCFigureCreatureBase_GetOwnerCardData(fig) (original: 0x80210960): the owner (+0x198)'s
 * TCFrameItem_Get_20, 0 without one */
void port_TCFigureCreatureBase_GetOwnerCardData(CPUState* ctx) {
    const u32 own = rd(ctx, ctx->gpr[3] + FIG_OWNER);
    port_frame_enter(ctx, 0x10);
    /* the owner's frame data, 0 without an owner */
    if (own) guest_call(ctx, PSO3_TCFrameItem_Get_20, own);
    else ctx->gpr[3] = 0;
    port_frame_leave(ctx, 0x10);
}

/* PSO3_TCFigureCreatureBase_GetCardSlotObj(fig, i) (original: 0x802109FC): i < 0 (or no owner) - the
 * owner (+0x198) itself; else the battle's player slot entry i of the owner card's player
 * (BattleCtx_GetPlayerSlotEntry with the owner's signed +0xD8) */
void port_TCFigureCreatureBase_GetCardSlotObj(CPUState* ctx) {
    const u32 fig = ctx->gpr[3], i = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x20);
    u32 s[3];
    stmw(ctx, f + 0x14, 29, s);
    ctx->gpr[30] = i; ctx->gpr[29] = fig;
    const u32 own = rd(ctx, fig + FIG_OWNER);
    /* i < 0 or no owner: the owner itself, else the owner player's slot entry i */
    if ((s32)i < 0 || own == 0) ctx->gpr[3] = own;
    else {
        const u32 pl = guest_call(ctx, PSO3_Object_GetSignedD8, own);
        ctx->gpr[31] = pl;
        const u32 cd = guest_call(ctx, PSO3_TCFigureCreatureBase_GetOwnerCardData, fig);
        guest_call(ctx, PSO3_BattleCtx_GetPlayerSlotEntry, cd, i, pl);
    }
    lmw(ctx, 29, s);
    port_frame_leave(ctx, 0x20);
}

/* PSO3_TCFigureCreatureBase_GetSlotCardData(fig, i) (original: 0x80210994): slot i's card data
 * (CardSlot_GetSubD8), 0 for an empty slot */
void port_TCFigureCreatureBase_GetSlotCardData(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    /* the slot entry, then its card data */
    const u32 sl = guest_call(ctx, PSO3_TCFigureCreatureBase_GetCardSlotObj, ctx->gpr[3], ctx->gpr[4]);
    if (sl) guest_call(ctx, PSO3_CardSlot_GetSubD8, sl);
    else ctx->gpr[3] = 0;
    port_frame_leave(ctx, 0x10);
}

/* PSO3_TCFigureCreatureBase_GetSlotCardSubD8(fig) (original: 0x8020C8B8): for a kind-0 card, the number
 * of slots 7-14 holding a card with a positive +0x1C byte; else 0 */
void port_TCFigureCreatureBase_GetSlotCardSubD8(CPUState* ctx) {
    const u32 fig = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x20);
    u32 s[3];
    stmw(ctx, f + 0x14, 29, s);
    ctx->gpr[29] = fig;
    /* count slots 7-14 holding a card with a positive +0x1C byte (kind-0 cards only) */
    u32 n = 0;
    ctx->gpr[31] = 0;
    const u32 own = guest_call(ctx, PSO3_TCFigureCreatureBase_GetCardSlotObj, fig, (u32)-1);
    if (own && (s16)mem_read16(ctx, guest_call(ctx, PSO3_CardSlot_GetSubD8, own) + SD_TYPE) == 0) {
        for (u32 i = 7; i < 0xF; i++) {
            ctx->gpr[30] = i;
            const u32 d = guest_call(ctx, PSO3_TCFigureCreatureBase_GetSlotCardData, fig, i);
            if (d && (int8_t)mem_read8(ctx, d + SD_HP) > 0) { n++; ctx->gpr[31] = n; }
        }
    }
    lmw(ctx, 29, s);
    port_frame_leave(ctx, 0x20);
    ctx->gpr[3] = n;
}

/* PSO3_TCFigureCreatureBase_GetBattleSlotEntry(fig, i) (original: 0x802109C8): BattleCtx_GetSlotEntry5910
 * of the owner card's data */
void port_TCFigureCreatureBase_GetBattleSlotEntry(CPUState* ctx) {
    const u32 i = ctx->gpr[4];
    const u32 s31 = frame31(ctx, i);
    guest_call(ctx, PSO3_BattleCtx_GetSlotEntry5910, guest_call(ctx, PSO3_TCFigureCreatureBase_GetOwnerCardData, ctx->gpr[3]), i);
    leave31(ctx, s31);
}

/* PSO3_TCFigureCreatureBase_GetMapFolderEntry(x) (original: 0x802129A0): TCMapFolder_IsSelectable of
 * its first word (Obj_GetWord0) */
void port_TCFigureCreatureBase_GetMapFolderEntry(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Obj_GetWord0, ctx->gpr[3]);
    guest_call(ctx, PSO3_TCMapFolder_IsSelectable, ctx->gpr[3]);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_TCFigureCreatureBase_IsCardDataEmpty(fig) (original: 0x8020E76C): 1 when the owner card's
 * +1 byte is zero */
void port_TCFigureCreatureBase_IsCardDataEmpty(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    /* the owner card data: its +1 byte is zero when empty */
    const u32 d = guest_call(ctx, PSO3_CardSlot_GetSubD8, guest_call(ctx, PSO3_TCFigureCreatureBase_GetCardSlotObj, ctx->gpr[3], (u32)-1));
    const u32 b = (u32)(s32)(int8_t)mem_read8(ctx, d + 1);
    ctx->gpr[3] = b == 0 ? 1 : 0;
    port_frame_leave(ctx, 0x10);
}

/* PSO3_TCFigureHumor_GetFlags100(fig) (original: 0x80201254): +0x100 */
void port_TCFigureHumor_GetFlags100(CPUState* ctx) { ctx->gpr[3] = rd(ctx, ctx->gpr[3] + FIG_FLAGS100); }

/* PSO3_TCFigureCreatureBase_GetU32_164Slot53(fig) (original: 0x8020DD18): +0x164 */
void port_TCFigureCreatureBase_GetU32_164Slot53(CPUState* ctx) { ctx->gpr[3] = rd(ctx, ctx->gpr[3] + FIG_COLOR); }

/* phase frame fields (on top of the FRM_ ones): the current phase, step counter, phase sound, phase icon */
enum { PHASE_CUR = 0xD8, PHASE_STEPS = 0xDC, PHASE_SE = 0xE0, PHASE_ICON = 0xE4 };

/* PSO3_TCAeFrmPhase_Render(frm) (original: 0x802159FC): the Ae frame, then for a phase icon (+0xE4 >= 0)
 * with a clean transform: the icon sprite (CardModTex_QueueSprite, kind 0xC, scale r2-0x4300) at the
 * frame position (+0x94, y raised by GAME_PHASE_ICON_DY - once r2-0x4308 - z r2-0x4304), its alpha
 * r2-0x42F0 x a pulse (without an Ae slot: r2-0x42F8 x (1 + sin(+0xDC x 6 x r2-0x42F4)) x r2-0x430C +
 * r2-0x42FC; else r2-0x4300), capped at 0xFF, modulating the frame colour +0x54 */
void port_TCAeFrmPhase_Render(CPUState* ctx) {
    const u32 frm = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x40);
    port_save_fpr(ctx, f + 0x30, 31);
    const f64 s31f = ctx->fpr[31];
    mem_write32(ctx, f + 0x2C, ctx->gpr[31]);
    const u32 s31 = ctx->gpr[31];
    ctx->gpr[31] = frm;
    /* the frame, then for a frame with a phase icon and a clean transform the icon sprite */
    guest_call(ctx, PSO3_TCAeFrm_Render, frm);
    if ((s32)rd(ctx, frm + PHASE_ICON) >= 0 && guest_call(ctx, PSO3_TCAeFrm_IsTransformDirty, frm) != 0) {
        if ((int8_t)mem_read8(ctx, GAME_PHASE_ICON_DY + 4) == 0) {
            R_LFS(0, GUEST_R2 - 0x4308); mem_write8(ctx, GAME_PHASE_ICON_DY + 4, 1); R_STFS(0, GAME_PHASE_ICON_DY);   /* r2-0x4308 = 0 */
        }
    /* icon position: the frame position, y raised by a lazily set offset, z = f32 0.992 */
        guest_call(ctx, PSO3_Vec3_Copy, f + 8, frm + FRM_XFORM);
        R_LFS(2, f + 0xC); R_LFS(1, GAME_PHASE_ICON_DY); R_LFS(0, GUEST_R2 - 0x4304);   /* r2-0x4304 = 0.992 */
        R_FADDS(1, 2, 1); R_LFS(31, GUEST_R2 - 0x4300);   /* r2-0x4300 = 1 */
        R_STFS(0, f + 0x10); R_STFS(1, f + 0xC);
    /* without an Ae slot the alpha pulses with the step counter (sine) */
        if (guest_call(ctx, PSO3_TCAeFrm_ReleaseAeSlot, frm) == 0) {
            mem_write32(ctx, f + 0x18, 0x43300000u);
            ctx->fpr[1] = lfd_at(ctx, GAME_MAGIC_U32_G);
            R_LFS(2, GUEST_R2 - 0x42F4);   /* r2-0x42F4 = 182.0444 = 65536/360 */
            mem_write32(ctx, f + 0x1C, rd(ctx, frm + PHASE_STEPS) * 6);
            ctx->fpr[0] = lfd_at(ctx, f + 0x18);
            R_FSUBS(0, 0, 1); R_FMULS(0, 2, 0);
            const u32 ang = fctiwz_to(ctx, 0, f + 0x20);
            guest_call(ctx, PSO3_Nj_Sin, ang);
            R_LFS(0, GUEST_R2 - 0x430C); R_LFS(2, GUEST_R2 - 0x42F8);   /* r2-0x430C = 0.5, r2-0x42F8 = 0.9 */
            R_FMADDS(1, 0, 1, 0);
            R_LFS(0, GUEST_R2 - 0x42FC);   /* r2-0x42FC = 0.1 */
            R_FMADDS(31, 2, 1, 0);
        }
    /* alpha = 255.0 x pulse, at most 0xFF, modulating the frame colour; queue the sprite (kind 0xC) */
        R_LFS(0, GUEST_R2 - 0x42F0); R_FMULS(1, 0, 31);   /* r2-0x42F0 = 255 */
        u32 a = guest_call(ctx, PSO3_cvt_fp2unsigned);
        if (a > 0xFF) a = 0xFF;
        const u32 col = guest_call(ctx, PSO3_Color_Modulate, rd(ctx, frm + FRM_COLOR), ((a << 24) & 0xFF000000u) | 0x00FFFFFFu);
        R_LFS(1, GUEST_R2 - 0x4300); R_FMR(2, 1);   /* r2-0x4300 = 1 */
        guest_call(ctx, PSO3_CardModTex_QueueSprite, f + 8, col, 0xC, rd(ctx, frm + PHASE_ICON), 1);
    }
    ctx->ps1[31] = g_f32(ctx, f + 0x3C); ctx->fpr[31] = s31f;
    ctx->gpr[31] = s31;
    port_frame_leave(ctx, 0x40);
}

/* PSO3_TCAeLayBattle0_UpdateLayers(lay) (original: 0x80264110): for each of the +0x120 layers, both
 * effects (+0 and +0x90 lists) queued (BattleUi_QueueFx12_Thunk) */
void port_TCAeLayBattle0_UpdateLayers(CPUState* ctx) {
    const u32 lay = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x20);
    u32 s[4];
    stmw(ctx, f + 0x10, 28, s);
    ctx->gpr[28] = lay;
    for (s32 i = 0; i < (s32)rd(ctx, lay + LAYBATTLE_COUNT); i++) {
        const u32 e = lay + 4 * (u32)i;
        ctx->gpr[29] = (u32)i; ctx->gpr[31] = 4 * (u32)i; ctx->gpr[30] = e;
        if (rd(ctx, e)) guest_call(ctx, PSO3_BattleUi_QueueFx12_Thunk, rd(ctx, e));
        if (rd(ctx, e + LAYBATTLE_LIST_B)) guest_call(ctx, PSO3_BattleUi_QueueFx12_Thunk, rd(ctx, e + LAYBATTLE_LIST_B));
    }
    lmw(ctx, 28, s);
    port_frame_leave(ctx, 0x20);
}

/* PSO3_TCFigure_BeginBoneCapture(fig, slot) (original: 0x80211AA8): the overlay figure / slot set, the
 * scaled flag cleared; the view matrix (GAME_OVERLAY_VIEW_MTX) fetched and inverted; the figure's +0x4DC
 * = GAME_BONE_CAPTURE_ORIGIN through the current matrix, then through GAME_OVERLAY_TRAIL_MTX */
void port_TCFigure_BeginBoneCapture(CPUState* ctx) {
    const u32 fig = ctx->gpr[3], slot = ctx->gpr[4];
    port_frame_enter(ctx, 0x10);
    /* remember the figure and slot for the overlay draw, clear the scaled flag */
    if (fig) {
        const u32 view = rd(ctx, GAME_OVERLAY_VIEW_MTX);
        mem_write16(ctx, GAME_OVERLAY_SLOT, (u16)slot);
        mem_write32(ctx, GAME_OVERLAY_FIG, fig);
        mem_write32(ctx, GAME_OVERLAY_SCALED, 0);
    /* fetch the view matrix and invert it */
        if (view) {
            guest_call(ctx, PSO3_Nj_GetMatrix, view);
            guest_call(ctx, PSO3_Nj_InvertMatrix, rd(ctx, GAME_OVERLAY_VIEW_MTX));
        }
    /* transform the capture origin to the figure's trail origin, then once more through the trail matrix */
        if (rd(ctx, GAME_OVERLAY_FIG)) {
            guest_call(ctx, PSO3_Nj_PushMatrix);
            guest_call(ctx, PSO3_Nj_CalcPoint, 0, GAME_BONE_CAPTURE_ORIGIN, rd(ctx, GAME_OVERLAY_FIG) + FIG_TRAIL_ORIGIN);
            guest_call(ctx, PSO3_Nj_SetMatrix, 0, rd(ctx, GAME_OVERLAY_TRAIL_MTX));
            const u32 p = rd(ctx, GAME_OVERLAY_FIG) + FIG_TRAIL_ORIGIN;
            guest_call(ctx, PSO3_Nj_CalcPoint, 0, p, p);
            guest_call(ctx, PSO3_Nj_PopMatrix);
        }
    }
    port_frame_leave(ctx, 0x10);
}

/* PSO3_TCFigureRiRi_MotionNodeCallback() (original: 0x802056D0): per motion node (GAME_RIRI_NODE_INDEX,
 * counted up): node 1 turned by GAME_RIRI_NODE_ANGLE (Nj_RotateY); node 0xE - the two points at
 * GAME_RIRI_NODE_POINTS taken through the local player's view matrix */
void port_TCFigureRiRi_MotionNodeCallback(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    /* node counter: node 1 is turned, node 0xE has its two points taken through the local player's view matrix */
    const s32 n = (s32)rd(ctx, GAME_RIRI_NODE_INDEX);
    if (n == 1) guest_call(ctx, PSO3_Nj_RotateY, 0, rd(ctx, GAME_RIRI_NODE_ANGLE));
    else if (n == 0xE) {
        guest_call(ctx, PSO3_Nj_PushMatrix);
        guest_call(ctx, PSO3_Camera_GetViewMatrixForLocalPlayer);
        const u32 p = rd(ctx, GAME_RIRI_NODE_POINTS);
        guest_call(ctx, PSO3_Nj_CalcPoints, 0, p, p, 2);
        guest_call(ctx, PSO3_Nj_PopMatrix);
    }
    mem_write32(ctx, GAME_RIRI_NODE_INDEX, rd(ctx, GAME_RIRI_NODE_INDEX) + 1);
    port_frame_leave(ctx, 0x10);
}

/* TCAeFrmPhase fields (named in readability round 3). */
enum {
    FRM_TARGET_POS_Z = 0x48,   /* f32 z of the vec3 at FRM_TARGET_POS (0x40) */
};

/* PSO3_TCAeFrmPhase_Update(frm) (original: 0x80215608): the Ae frame updated, the step counter (+0xDC)
 * raised, +0x48 / +0x64 = r2-0x4310. While anything is busy (map folder +0xA0, the figure's animation,
 * a busy figure) only phase 8 goes on. Kind 0x12 frames: on a phase change (+0xD8) that is the
 * player's turn and acting moment with the map folder's +0xF8 = +0xEC - for a single-step (+0x3C <= 1)
 * interactive stage without +0x54 bit 2: sprite 0x2F6 rebuilt, the secondary owner cleared, the new
 * phase taken (slot +0x28), colour 0xFFFFFF / -1, layout element 0x2F4 set from
 * GAME_PHASE_FRAME_TABLES +0x30, the phase sound (+0x60) played once; otherwise the sprite reset to -1.
 * Then the Ae object's +0x30 = r2-0x430C and, ownerless with Ae flag 0x100 clear, Object_Max67f0(2).
 * Other frames: with a slot (Object_GetSlotFromIndex), when the shared Ae layout exists, all active
 * players share one phase and TCMapFolder_AreAllPlayersIdleViaThunk gives 0, the phase icon (+0xE4) =
 * GAME_PHASE_FRAME_TABLES[phase]; without a slot, the icon -1 and the layout's elements 0x2C0 / 0x2BC
 * cleared */
void port_TCAeFrmPhase_Update(CPUState* ctx) {
    const u32 frm = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x30);
    u32 s[7];
    stmw(ctx, f + 0x14, 25, s);
    ctx->gpr[30] = frm; ctx->gpr[31] = GAME_PHASE_FRAME_TABLES;
    /* step 1: the frame step, the step counter, f32 0.995 in two floats */
    guest_call(ctx, PSO3_TCAeFrm_Update, frm);
    mem_write32(ctx, frm + PHASE_STEPS, rd(ctx, frm + PHASE_STEPS) + 1);
    R_LFS(0, GUEST_R2 - 0x4310);   /* r2-0x4310 = 0.995 */
    R_STFS(0, frm + FRM_TARGET_POS_Z); R_STFS(0, frm + FRM_SPRITE_ALPHA);
    /* step 2: while anything is busy only phase 8 goes on */
    int busy = guest_call(ctx, PSO3_Object_GetA0, guest_call(ctx, PSO3_Obj_GetWord0, guest_call(ctx, PSO3_TCFrameItem_Get_20, frm))) != 0;
    if (!busy) busy = guest_call(ctx, PSO3_TCFigure_IsAnimPlaying, guest_call(ctx, PSO3_TCFrameItem_Get_20, frm)) != 0;
    if (!busy) {
        guest_call(ctx, PSO3_TObject_CallVf12, guest_call(ctx, PSO3_TCFrameItem_Get_20, frm), (u32)-1);
        busy = guest_call(ctx, PSO3_Battle_AnyFigureBusy, 0) != 0;
    }
    if (busy && phase_frame_slot_kind(ctx, frm, (u32)-1) != 8) goto out;

    /* step 3: the Ae-object kind: the phase sprite follows the phase */
    if (rd(ctx, frm + FRM_KIND) == FRMKIND_AEOBJ) {
        int changed = rd(ctx, frm + PHASE_CUR) != phase_frame_slot_kind(ctx, frm, (u32)-1);
        if (changed) changed = guest_call(ctx, PSO3_Battle_IsPlayersPhaseTurn, guest_call(ctx, PSO3_TObject_CallVf12, rd(ctx, frm + FRM_AE_TABLE), (u32)-1), (u32)-1) != 0;
        if (changed) changed = guest_call(ctx, PSO3_Battle_PlayerMayActNow, guest_call(ctx, PSO3_TObject_CallVf12, rd(ctx, frm + FRM_AE_TABLE), (u32)-1), (u32)-1, 0) != 0;
    /* phase changed on the player's turn at an acting moment: look at the map folder's two words */
        if (changed) {
            const u32 a = rd(ctx, guest_call(ctx, PSO3_Obj_GetWord0, guest_call(ctx, PSO3_TCFrameItem_Get_20, frm)) + MAPF_COMMITTED_TEAM_B);
            ctx->gpr[29] = a;
            changed = rd(ctx, guest_call(ctx, PSO3_Obj_GetWord0, guest_call(ctx, PSO3_TCFrameItem_Get_20, frm)) + MAPF_COMMITTED_TEAM_A) == a;
        }
        if (changed) {
    /* a single-step interactive stage without bit 2: rebuild the sprite 0x2F6 for the new phase */
            int show = (s32)guest_call(ctx, PSO3_Object_Get3cE, guest_call(ctx, PSO3_TObject_CallVf12, rd(ctx, frm + FRM_AE_TABLE), (u32)-1)) <= 1;
            if (show) show = guest_call(ctx, PSO3_StageComp_ChildHost_IsStageInteractive, guest_call(ctx, PSO3_TCFrameItem_Get_20, frm)) != 0;
            if (show) show = (guest_call(ctx, PSO3_Object_Get54B, guest_call(ctx, PSO3_TObject_CallVf12, rd(ctx, frm + FRM_AE_TABLE), (u32)-1)) & 2) == 0;
            if (show) {
                mem_write32(ctx, frm + FRM_LAYOUT_ELEM, 0x2F6);
                guest_call(ctx, PSO3_TCAeFrm_RebuildSprite, frm, 0x10);
                guest_call(ctx, PSO3_TCAeFrm_SetSecondaryOwner, frm, 0);
                mem_write32(ctx, frm + PHASE_CUR, phase_frame_slot_kind(ctx, frm, (u32)(s32)(s16)mem_read16(ctx, frm + FRM_AE_SLOT)));
                mem_write32(ctx, frm + FRM_COLOR, 0x00FFFFFFu);
                mem_write32(ctx, frm + FRM_COLOR_BASE, (u32)-1);
                const u32 lv = rd(ctx, GAME_PHASE_FRAME_TABLES + 0x30 + 4 * rd(ctx, frm + PHASE_CUR));
                if (lv != 0 && rd(ctx, frm + FRM_AE_OBJ) != 0) guest_call(ctx, PSO3_LayoutElem_SetKind2, rd(ctx, frm + FRM_AE_OBJ), 0x2F4, lv);
                const u32 se = rd(ctx, GAME_PHASE_FRAME_TABLES + 0x60 + 4 * rd(ctx, frm + PHASE_CUR));
                if (rd(ctx, frm + PHASE_SE) != se && (s32)se >= 0) {
                    mem_write32(ctx, frm + PHASE_SE, se);
                    guest_call(ctx, PSO3_SE_Play, rd(ctx, frm + PHASE_SE), 0, 0x78, 0);
                }
            } else if ((s32)rd(ctx, frm + FRM_LAYOUT_ELEM) >= 0) {
                mem_write32(ctx, frm + FRM_LAYOUT_ELEM, (u32)-1);
                guest_call(ctx, PSO3_TCAeFrm_RebuildSprite, frm, 0x10);
            }
        }
        if (rd(ctx, frm + FRM_AE_OBJ) != 0) {
            R_LFS(1, GUEST_R2 - 0x430C);   /* r2-0x430C = 0.5 */
            guest_call(ctx, PSO3_Ae_SetF30, rd(ctx, frm + FRM_AE_OBJ));
        }
        if (guest_call(ctx, PSO3_TCAeFrm_HasOwner, frm) == 0 && rd(ctx, frm + FRM_AE_OBJ) != 0
            && (guest_call(ctx, PSO3_Ae_Get4, rd(ctx, frm + FRM_AE_OBJ)) & 0x100) == 0)
            guest_call(ctx, PSO3_Object_Max67f0, guest_call(ctx, PSO3_TCFrameItem_Get_20, frm), 2);
    /* step 4: the other kind: the phase icon from the table when all active players share one phase */
    } else {
        const u32 lay = guest_call(ctx, PSO3_Object_ProcessM, frm);
        ctx->gpr[29] = lay;
        if (guest_call(ctx, PSO3_Object_GetSlotFromIndex, frm) != 0) {
            u32 ok = 1; s32 first = -1;
            ctx->gpr[28] = 1; ctx->gpr[27] = (u32)-1;
            for (u32 i = 0; i < 4; i++) {
                ctx->gpr[26] = i;
                const u32 p = guest_call(ctx, PSO3_Battle_GetPlayerObj, i);
                ctx->gpr[25] = p;
                if (p == 0 || guest_call(ctx, PSO3_Battle_IsPlayerActive, i) == 0) continue;
                if (first < 0) {
                    ctx->gpr[12] = rd(ctx, rd(ctx, p + PLAYER_VTABLE) + VT_PHASE);
                    first = (s32)guest_call(ctx, ctx->gpr[12], p);
                    ctx->gpr[27] = (u32)first;
                }
                ctx->gpr[12] = rd(ctx, rd(ctx, p + PLAYER_VTABLE) + VT_PHASE);
                if ((u32)first != guest_call(ctx, ctx->gpr[12], p)) { ok = 0; ctx->gpr[28] = 0; break; }
            }
            if (lay && ok && guest_call(ctx, PSO3_TCMapFolder_AreAllPlayersIdleViaThunk, guest_call(ctx, PSO3_Obj_GetWord0, guest_call(ctx, PSO3_TCFrameItem_Get_20, frm))) == 0) {
                mem_write32(ctx, frm + PHASE_CUR, phase_frame_slot_kind(ctx, frm, (u32)(s32)(s16)mem_read16(ctx, frm + FRM_AE_SLOT)));
                const u32 icon = rd(ctx, GAME_PHASE_FRAME_TABLES + 4 * rd(ctx, frm + PHASE_CUR));
                if (icon) mem_write32(ctx, frm + PHASE_ICON, icon);
            }
        } else {
            mem_write32(ctx, frm + PHASE_ICON, (u32)-1);
            if (lay) {
                guest_call(ctx, PSO3_LayoutElem_Clear, lay, 0x2C0);
                guest_call(ctx, PSO3_LayoutElem_Clear, lay, 0x2BC);
            }
        }
    }
out:
    lmw(ctx, 25, s);
    port_frame_leave(ctx, 0x30);
}

/* PSO3_TCFigureCreatureBase_GetPosAndRot(fig, pos, rot) (original: 0x802107AC): the position (+0x174)
 * and the rotation words (+0x184..+0x18C) copied out where asked; 1 */
void port_TCFigureCreatureBase_GetPosAndRot(CPUState* ctx) {
    const u32 fig = ctx->gpr[3], pos = ctx->gpr[4], rot = ctx->gpr[5];
    const u32 f = port_frame_enter(ctx, 0x10);
    u32 s[2];
    stmw(ctx, f + 8, 30, s);
    ctx->gpr[30] = fig; ctx->gpr[31] = rot;
    if (pos) guest_call(ctx, PSO3_Vec3_Copy, pos, fig + FIG_POS);
    if (rot) for (u32 i = 0; i < 0xC; i += 4) mem_write32(ctx, rot + i, rd(ctx, fig + FIG_ROT + i));
    lmw(ctx, 30, s);
    port_frame_leave(ctx, 0x10);
    ctx->gpr[3] = 1;
}

/* PSO3_TCFigureCreatureBase_GetFrameTime(fig, n) (original: 0x80210A98): f1 = +0x4E8 + n / r2-0x4390 */
void port_TCFigureCreatureBase_GetFrameTime(CPUState* ctx) {
    const u32 fig = ctx->gpr[3];
    const u32 f = ctx->gpr[1] - 0x10;
    mem_write32(ctx, f, ctx->gpr[1]);
    ctx->gpr[4] ^= 0x80000000u;
    mem_write32(ctx, f + 0xC, ctx->gpr[4]);
    mem_write32(ctx, f + 8, 0x43300000u);
    ctx->fpr[3] = lfd_at(ctx, GAME_MAGIC_S32_G);
    R_LFS(0, GUEST_R2 - 0x4390);   /* r2-0x4390 = 50 */
    ctx->fpr[2] = lfd_at(ctx, f + 8);
    R_LFS(1, fig + FIG_FADE);
    R_FSUBS(2, 2, 3); R_FDIVS(0, 2, 0); R_FADDS(1, 1, 0);
}

/* PSO3_TCFigureMotion_GetPosAndRot(m, fig) (original: 0x80212624): the figure's pose into +0x38 / +0x5C */
void port_TCFigureMotion_GetPosAndRot(CPUState* ctx) {
    const u32 m = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_TCFigureCreatureBase_GetPosAndRot, ctx->gpr[4], m + FIGMOTION_POS, m + FIGMOTION_ROT);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_TCFigureMotion_AdvanceMotion(obj, keep, pause) (original: 0x802126B8): the object's motion
 * advanced (TObjMotion_AdvanceMotion), paused around it when `pause` and not already (B0 bit 5); without
 * `keep`, flag B0 set before and B0 bit 0 cleared after */
void port_TCFigureMotion_AdvanceMotion(CPUState* ctx) {
    const u32 o = ctx->gpr[3], keep = ctx->gpr[4], pause = ctx->gpr[5];
    const u32 f = port_frame_enter(ctx, 0x20);
    u32 s[3];
    stmw(ctx, f + 0x14, 29, s);
    ctx->gpr[29] = o; ctx->gpr[30] = pause;
    if (keep == 0) guest_call(ctx, PSO3_Object_SetFlagB0, o, keep, pause);
    const u32 paused = guest_call(ctx, PSO3_Object_GetB0Bit5, o);
    ctx->gpr[31] = paused;
    if (pause && !paused) guest_call(ctx, PSO3_TObjMotion_PauseMotion, o);
    guest_call(ctx, PSO3_TObjMotion_AdvanceMotion, o);
    if (pause && !paused) guest_call(ctx, PSO3_TObjMotion_ResumeMotion, o);
    if (keep == 0) guest_call(ctx, PSO3_Object_ClearB0Bit0, o);
    lmw(ctx, 29, s);
    port_frame_leave(ctx, 0x20);
}

/* PSO3_TCFigureCreatureBase_GetHoverOffset(fig) (original: 0x8020C844): f1 = r2-0x441C, plus for a
 * hovering figure (+0x41C, +0x21C low half 1 with bit 0x20000000) a bob r2-0x43EC x sin(+0x1D4 << 9) +
 * r2-0x43E8 */
void port_TCFigureCreatureBase_GetHoverOffset(CPUState* ctx) {
    const u32 fig = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x20);
    port_save_fpr(ctx, f + 0x10, 31);
    const f64 s31f = ctx->fpr[31];
    R_LFS(31, GUEST_R2 - 0x441C);   /* r2-0x441C = 0 */
    const u32 st = rd(ctx, fig + FIG_STATUS);
    if (rd(ctx, fig + FIG_HOVER) != 0 && (st & 0xFFFF) == 1 && (st & 0x20000000u) != 0) {
        guest_call(ctx, PSO3_Nj_Sin, (rd(ctx, fig + FIG_HOVER_PHASE) << 9) & 0xFFFFFE00u);
        R_LFS(2, GUEST_R2 - 0x43EC); R_LFS(0, GUEST_R2 - 0x43E8);   /* r2-0x43EC = 2, r2-0x43E8 = 20 */
        R_FMADDS(0, 2, 1, 0);
        R_FADDS(31, 31, 0);
    }
    R_FMR(1, 31);
    ctx->ps1[31] = g_f32(ctx, f + 0x1C); ctx->fpr[31] = s31f;
    port_frame_leave(ctx, 0x20);
}

/* PSO3_TCFigureCreatureBase_IsDeadOrOverDamaged(fig) (original: 0x8020BF00): 1 when the owner card's
 * data has flag 0x01000000 (+0x28), or a damage limit (+0x212 >= 0) is set, flag 0x40 (+0x19C) is on
 * and +0x1A0 exceeds it (unsigned) */
void port_TCFigureCreatureBase_IsDeadOrOverDamaged(CPUState* ctx) {
    const u32 fig = ctx->gpr[3];
    const u32 s31 = frame31(ctx, fig);
    const u32 d = guest_call(ctx, PSO3_CardSlot_GetSubD8, guest_call(ctx, PSO3_TCFigureCreatureBase_GetCardSlotObj, fig, (u32)-1));
    u32 r = 0;
    if (rd(ctx, d + SD_COND) & 0x01000000u) r = 1;
    else {
        const s32 h = (s16)mem_read16(ctx, fig + FIG_DAMAGE_LIMIT);
        if (h >= 0 && (rd(ctx, fig + FIG_STATE_FLAGS) & 0x40) && rd(ctx, fig + FIG_COUNTER) > (u32)h) r = 1;
    }
    leave31(ctx, s31);
    ctx->gpr[3] = r;
}

/* PSO3_TCFigureCreatureBase_SyncOwnerState(fig) (original: 0x8020BF70): virtual +0x38 with virtual
 * +0xE8's value and IsDeadOrOverDamaged */
void port_TCFigureCreatureBase_SyncOwnerState(CPUState* ctx) {
    const u32 fig = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x10);
    u32 s[2];
    stmw(ctx, f + 8, 30, s);
    ctx->gpr[30] = fig;
    const u32 dead = guest_call(ctx, PSO3_TCFigureCreatureBase_IsDeadOrOverDamaged, fig);
    ctx->gpr[31] = dead;
    ctx->gpr[12] = rd(ctx, rd(ctx, fig + OBJ_VTABLE) + FIGVT_GET_OWNER_VALUE);
    const u32 v = guest_call(ctx, ctx->gpr[12], fig);
    ctx->gpr[12] = rd(ctx, rd(ctx, fig + OBJ_VTABLE) + FIGVT_SET_OWNER_STATE);
    guest_call(ctx, ctx->gpr[12], fig, v, dead);
    lmw(ctx, 30, s);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_TCFigureCreatureBase_UpdateStatusAura(fig) (original: 0x8020A0EC): for an owner card with data:
 * - unless the data is hidden (+0x24 bit 2), its status bits (+0x28) tested against GAME_STATUS_AURA_MASKS;
 *   every r2-0x4414 / count frames (GAME_FIGURE_TICK) the next set status after +0x428 (cyclic) becomes
 *   current and, for a shown figure (+0x164 top nibble), its particle (GAME_STATUS_AURA_EFFECTS) is made
 *   above the figure (+0x174, y + r2-0x4410);
 * - the glow (+0x42C) eased (r2-0x4400) toward GAME_AURA_PULSE_BASE + _AMP x sin(tick x _RATE) while status
 *   bit 0x20000 is on, else toward r2-0x441C;
 * - status bit 0x01000000 keeps an aura object (+0x430: Heap_Alloc 0x36C,
 *   TCFigureCreature_CreateWithParticle sized by +0x210 x r2-0x43FC / r2-0x43F8), else it is released;
 *   the object's draw-line flag follows the figure being shown */
void port_TCFigureCreatureBase_UpdateStatusAura(CPUState* ctx) {
    const u32 fig = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x70);
    port_save_fpr(ctx, f + 0x60, 31);
    const f64 s31f = ctx->fpr[31];
    port_save_fpr(ctx, f + 0x50, 30);
    const f64 s30f = ctx->fpr[30];
    u32 s[2];
    stmw(ctx, f + 0x48, 30, s);
    ctx->gpr[30] = fig;
    const u32 own = guest_call(ctx, PSO3_TCFigureCreatureBase_GetCardSlotObj, fig, (u32)-1);
    ctx->gpr[31] = own;
    if (own == 0 || guest_call(ctx, PSO3_CardSlot_GetSubD8, own) == 0) goto out;
    {
        const u32 d = guest_call(ctx, PSO3_CardSlot_GetSubD8, own);
        ctx->gpr[31] = d;
        if ((rd(ctx, d + SD_FLAGS) & 2) == 0) {
            s32 n = 0;
            for (u32 i = 0; i < 4; i++) {
                const u32 on = (rd(ctx, d + SD_COND) & rd(ctx, GAME_STATUS_AURA_MASKS + 4 * i)) ? 1 : 0;
                n += (s32)on;
                mem_write32(ctx, f + 0x24 + 4 * i, on);
                mem_write32(ctx, f + 0x14 + 4 * i, on);
            }
            if (n > 0) {
                mem_write32(ctx, f + 0x3C, (u32)n ^ 0x80000000u); mem_write32(ctx, f + 0x38, 0x43300000u);
                ctx->fpr[1] = lfd_at(ctx, GAME_MAGIC_S32_G);
                R_LFS(2, GUEST_R2 - 0x4414);   /* r2-0x4414 = 30 */
                ctx->fpr[0] = lfd_at(ctx, f + 0x38);
                R_FSUBS(0, 0, 1); R_FDIVS(0, 2, 0);
                const s32 period = (s32)fctiwz_to(ctx, 0, f + 0x40);
                const s32 tick = (s32)rd(ctx, GAME_FIGURE_TICK);
                if (tick - port_div(tick, period) * period == 0) {
                    u32 k = rd(ctx, fig + FIG_AURA_INDEX) + 1;
                    while ((s32)k < 8 && rd(ctx, f + 0x14 + 4 * k) == 0) k++;
                    mem_write32(ctx, fig + FIG_AURA_INDEX, (s32)k >= 4 ? k - 4 : k);
                    if (rd(ctx, fig + FIG_COLOR) & 0xF0000000u) {
                        mem_write32(ctx, f + 8, rd(ctx, fig + FIG_POS));
                        mem_write32(ctx, f + 0xC, rd(ctx, fig + FIG_POS_Y));
                        mem_write32(ctx, f + 0x10, rd(ctx, fig + FIG_POS_Z));
                        R_LFS(0, GUEST_R2 - 0x4410); R_LFS(1, f + 0xC);   /* r2-0x4410 = 8 */
                        R_FADDS(0, 1, 0); R_STFS(0, f + 0xC);
                        guest_call(ctx, PSO3_Particle_Create, f + 8, rd(ctx, GAME_STATUS_AURA_EFFECTS + 4 * rd(ctx, fig + FIG_AURA_INDEX)));
                    }
                }
            }
        }
        aura_lazy(ctx, GAME_AURA_PULSE_BASE, 0x440C);   /* r2-0x440C = 2.5 */
        aura_lazy(ctx, GAME_AURA_PULSE_AMP, 0x4408);   /* r2-0x4408 = 1 */
        aura_lazy(ctx, GAME_AURA_PULSE_RATE, 0x4404);   /* r2-0x4404 = 1280 */
        if ((rd(ctx, d + SD_FLAGS) & 2) == 0 && (rd(ctx, d + SD_COND) & 0x20000u) != 0) {
            mem_write32(ctx, f + 0x40, 0x43300000u);
            mem_write32(ctx, f + 0x44, (rd(ctx, GAME_FIGURE_TICK) & 0xFFFF) ^ 0x80000000u);
            ctx->fpr[2] = lfd_at(ctx, GAME_MAGIC_S32_G);
            R_LFS(0, GAME_AURA_PULSE_RATE);
            ctx->fpr[1] = lfd_at(ctx, f + 0x40);
            R_FSUBS(1, 1, 2); R_FMULS(0, 1, 0);
            guest_call(ctx, PSO3_Nj_Sin, fctiwz_to(ctx, 0, f + 0x38));
            R_LFS(2, GAME_AURA_PULSE_AMP); R_LFS(0, GAME_AURA_PULSE_BASE);
            R_FMADDS(0, 2, 1, 0);
        } else R_LFS(0, GUEST_R2 - 0x441C);   /* r2-0x441C = 0 */
        R_LFS(1, fig + FIG_HEIGHT_B); R_LFS(2, GUEST_R2 - 0x4400);   /* r2-0x4400 = 0.2 */
        R_FSUBS(0, 0, 1); R_FMADDS(0, 2, 0, 1);
        R_STFS(0, fig + FIG_HEIGHT_B);
        if ((rd(ctx, d + SD_FLAGS) & 2) == 0 && (rd(ctx, d + SD_COND) & 0x01000000u) != 0) {
            if (rd(ctx, fig + FIG_AURA_FX) == 0) {
                const u32 h = mem_read16(ctx, fig + FIG_HEAD_OFFSET);
                mem_write32(ctx, f + 0x40, 0x43300000u); mem_write32(ctx, f + 0x44, h);
                R_LFS(4, GUEST_R2 - 0x43FC);   /* r2-0x43FC = 0.5 */
                mem_write32(ctx, f + 0x3C, h);
                ctx->fpr[3] = lfd_at(ctx, GAME_MAGIC_U32_F);
                ctx->fpr[0] = lfd_at(ctx, f + 0x40);
                R_FSUBS(2, 0, 3);
                R_LFS(1, GUEST_R2 - 0x43F8);   /* r2-0x43F8 = 0.3 */
                mem_write32(ctx, f + 0x38, 0x43300000u);
                ctx->fpr[0] = lfd_at(ctx, f + 0x38);
                R_FMULS(31, 4, 2);
                R_FSUBS(0, 0, 3);
                R_FMULS(30, 1, 0);
                u32 a = guest_call(ctx, PSO3_Heap_Alloc, 0x36C);
                if (a) {
                    R_FMR(1, 31); R_FMR(2, 30);
                    a = guest_call(ctx, PSO3_TCFigureCreature_CreateWithParticle, a, fig);
                }
                mem_write32(ctx, fig + FIG_AURA_FX, a);
            }
        } else if (rd(ctx, fig + FIG_AURA_FX) != 0) {
            guest_call(ctx, PSO3_ParticleSystem_CreateWithModel, rd(ctx, fig + FIG_AURA_FX));
            mem_write32(ctx, fig + FIG_AURA_FX, 0);
        }
        if (rd(ctx, fig + FIG_AURA_FX) != 0) {
            if (rd(ctx, fig + FIG_COLOR) & 0xF0000000u) guest_call(ctx, PSO3_TAdDrawLineTask_ClearFlag10, rd(ctx, fig + FIG_AURA_FX));
            else guest_call(ctx, PSO3_UIObject_SetFlag0x10, rd(ctx, fig + FIG_AURA_FX));
        }
    }
out:
    ctx->ps1[31] = g_f32(ctx, f + 0x6C); ctx->fpr[31] = s31f;
    ctx->ps1[30] = g_f32(ctx, f + 0x5C); ctx->fpr[30] = s30f;
    lmw(ctx, 30, s);
    port_frame_leave(ctx, 0x70);
}

/* ---- the figure animation flags ---- */

/* ActionRec fields (named in readability round 3). */
enum {
    ANIMREC_KIND = 0x52,   /* s8 sub-event kind (7 = set/equip, 15 = assist) */
};

/* ChildHost fields (named in readability round 3). */
enum {
    HOST_TEXT_LENGTH = 0x6920,   /* s32 length of the message text */
};

/* PSO3_StageComp_ChildHost_GetFigureAnimFlags(host, i, obj) (original: 0x8021A110): the animation flags
 * of player i's figure (`obj`, else TObject_CallVf12):
 * - player inactive, threshold check set, or no figure (+0x5DBC): 0x400 when the threshold check
 *   (CheckThresholdForIndex of the host's +0xB8) is set, else 0;
 * - while its animation plays: 0x20, | 8 for an action-pool record of kind 7 / 0xF during anim 2 or 4,
 *   | 4 for sub-object flag 0x10;
 * - no anim kind (Object_GetAt5e08): 0x80;
 * - else the entry for the kind and the object's phase (virtual +0x14) in GAME_FIGURE_ANIM_TABLES
 *   (+0x6C0 / +0x720 when the player may act, +0x6F0 / +0x750 otherwise; the later pair with +0x5D94),
 *   default 0x80; | 0x4000 with under 0x83D60 time left or with +0x6920 > 0 and +0x6800 != 0 */
void port_StageComp_ChildHost_GetFigureAnimFlags(CPUState* ctx) {
    const u32 host = ctx->gpr[3], i = ctx->gpr[4];
    u32 obj = ctx->gpr[5];
    const u32 f = port_frame_enter(ctx, 0x20);
    u32 s[6];
    stmw(ctx, f + 8, 26, s);
    ctx->gpr[31] = obj; ctx->gpr[30] = host; ctx->gpr[26] = i; ctx->gpr[27] = GAME_FIGURE_ANIM_TABLES;
    u32 r;
    if (obj == 0) { obj = guest_call(ctx, PSO3_TObject_CallVf12, host, i); ctx->gpr[31] = obj; }
    const u32 kind = guest_call(ctx, PSO3_Object_GetAt5e08, host, i);
    ctx->gpr[28] = kind;
    ctx->gpr[12] = rd(ctx, rd(ctx, obj + PLAYER_VTABLE) + VT_PHASE);
    const u32 phase = guest_call(ctx, ctx->gpr[12], obj);
    ctx->gpr[29] = phase;
    if (guest_call(ctx, PSO3_Battle_IsPlayerActive, i) == 0
        || guest_call(ctx, PSO3_CheckThresholdForIndex, rd(ctx, rd(ctx, host) + 0xB8)) != 0
        || rd(ctx, host + HOST_INTERACTIVE) == 0) {
        r = guest_call(ctx, PSO3_CheckThresholdForIndex, rd(ctx, rd(ctx, host) + 0xB8)) != 0 ? 0x400 : 0;
    } else if (guest_call(ctx, PSO3_TCFigure_IsAnimPlaying, host) != 0) {
        r = 0x20;
        ctx->gpr[28] = r;
        const u32 a = guest_call(ctx, PSO3_Obj_GetSub20, host);
        ctx->gpr[27] = a;
        if (a && (guest_call(ctx, PSO3_AnimCtl_IsPlaying, a, 2) != 0 || guest_call(ctx, PSO3_AnimCtl_IsPlaying, a, 4) != 0)) {
            const u32 rec = guest_call(ctx, PSO3_ActionPool_GetRecord, a, 0);
            if (rec) {
                const s32 k = (int8_t)mem_read8(ctx, rec + ANIMREC_KIND);
                if (k == 7 || k == 0xF) { r |= 8; ctx->gpr[28] = r; }
            }
        }
        const u32 b = guest_call(ctx, PSO3_Obj_GetSub20, host);
        if (b && (guest_call(ctx, PSO3_Object_Get14, b) & 0x10)) { r |= 4; ctx->gpr[28] = r; }
    } else if (kind == 0) {
        r = 0x80;
    } else {
        r = 0x80;
        ctx->gpr[31] = r;
        const int may = guest_call(ctx, PSO3_Battle_PlayerMayActNowFromObj, host, obj) != 0;
        const int alt = rd(ctx, host + HOST_BATTLE_PHASE) != 0;
        const u32 off = may ? (alt ? 0x720 : 0x6C0) : (alt ? 0x750 : 0x6F0);
        const u32 p = rd(ctx, GAME_FIGURE_ANIM_TABLES + off + ((kind << 2) & ~3u));
        if (p) { r = rd(ctx, p + ((phase << 3) & ~7u) + 4); ctx->gpr[31] = r; }
        if ((s32)guest_call(ctx, PSO3_Battle_GetTimeRemaining) < 0x83D60
            || ((s32)rd(ctx, host + HOST_TEXT_LENGTH) > 0 && rd(ctx, host + HOST_COUNTDOWN) != 0)) r |= 0x4000;
    }
    lmw(ctx, 26, s);
    port_frame_leave(ctx, 0x20);
    ctx->gpr[3] = r;
}

/* TCCPlayerTexLoad fields: state (1 reading, 2 counting, 3 retry upload), request, ADX file, timer, queued request, argument */
enum { PTL_STATE = 0x20, PTL_REQUEST = 0x24, PTL_FILE = 0x28, PTL_TIMER = 0x38, PTL_QUEUED = 0x3C, PTL_ARG = 0x40 };

/* PSO3_TCCPlayerTexLoad_Update(ld) (original: 0x802C8A40): a queued request (+0x3C >= 0) restarts the
 * load (Reset, Request of +0x24 / +0x40). Reading (+0x20 = 1): the ADX file (+0x28) finished (status 3)
 * is closed, the state set to 3 and, when GetGlobal5DDC allows, decompressed and uploaded; status 1 or 4
 * restarts the load. State 3 retries the upload; state 2 counts +0x38 up to 0x1770 */
void port_TCCPlayerTexLoad_Update(CPUState* ctx) {
    const u32 ld = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x10);
    u32 s[2];
    stmw(ctx, f + 8, 30, s);
    ctx->gpr[30] = ld;
    /* a queued request restarts the load; else by state: read finished -> upload, failed -> restart, counting up while waiting */
    int restart = 0;
    if ((s32)rd(ctx, ld + PTL_QUEUED) >= 0) restart = 1;
    else {
        const s32 st = (s32)rd(ctx, ld + PTL_STATE);
        if (st == 1) {
            const s32 a = (s32)guest_call(ctx, PSO3_ADXF_GetStat, rd(ctx, ld + PTL_FILE));
            if (a == 3) {
                guest_call(ctx, PSO3_ADXF_Close, rd(ctx, ld + PTL_FILE));
                mem_write32(ctx, ld + PTL_STATE, 3);
                if (guest_call(ctx, PSO3_GetGlobal5DDC) != 0) guest_call(ctx, PSO3_TCCPlayerTexLoad_DecompressAndUpload, ld);
            } else if (a == 1 || a == 4) restart = 1;
        } else if (st == 3) {
            if (guest_call(ctx, PSO3_GetGlobal5DDC) != 0) guest_call(ctx, PSO3_TCCPlayerTexLoad_DecompressAndUpload, ld);
        } else if (st == 2) {
            if (rd(ctx, ld + PTL_TIMER) < 0x1770) mem_write32(ctx, ld + PTL_TIMER, rd(ctx, ld + PTL_TIMER) + 1);
        }
    }
    /* restart: reset the loader and request the same file again */
    if (restart) {
        const u32 req = rd(ctx, ld + PTL_REQUEST);
        ctx->gpr[31] = req;
        guest_call(ctx, PSO3_TCCPlayerTexLoad_Reset, ld);
        guest_call(ctx, PSO3_TCCPlayerTexLoad_Request, ld, req, rd(ctx, ld + PTL_ARG));
    }
    lmw(ctx, 30, s);
    port_frame_leave(ctx, 0x10);
}

/* ---- struct copies, float bits, window rect scale, ready-frame timer / scale ---- */

/* PSO3_TCFrameItem_Get_20(item) (original: 0x80201DA0): +0x20 */
void port_TCFrameItem_Get_20(CPUState* ctx) { ctx->gpr[3] = rd(ctx, ctx->gpr[3] + FRM_AE_TABLE); }

/* PSO3_TCardReadyFrame_IsReadyByTimer(frm) (original: 0x8021F29C): 1 when the card data's +1 byte is 0
 * and the frame's scale y (+0x128) is at most GAME_READY_FRAME_MIN_SCALE */
void port_TCardReadyFrame_IsReadyByTimer(CPUState* ctx) {
    const u32 frm = ctx->gpr[3];
    const u32 s31 = frame31(ctx, frm);
    /* the card data's +1 byte is 0 and the scale y is at most the minimum scale */
    const u32 d = guest_call(ctx, PSO3_CardSlot_GetSubD8, frm);
    u32 r = 0;
    if ((int8_t)mem_read8(ctx, d + 1) == 0) {
        R_LFS(1, frm + READY_SCALE_Y); R_LFS(0, GAME_READY_FRAME_MIN_SCALE);
        if (ctx->fpr[1] <= ctx->fpr[0]) r = 1;
    }
    leave31(ctx, s31);
    ctx->gpr[3] = r;
}

/* PSO3_TCardReadyFrame_GetScale(frm, out) (original: 0x8021F224): ready by timer - out = +0x124 / +0x128
 * and 1; else TCAeFrm_GetScale */
void port_TCardReadyFrame_GetScale(CPUState* ctx) {
    const u32 frm = ctx->gpr[3], out = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x10);
    u32 s[2];
    stmw(ctx, f + 8, 30, s);
    ctx->gpr[30] = frm; ctx->gpr[31] = out;
    if (guest_call(ctx, PSO3_TCardReadyFrame_IsReadyByTimer, frm) != 0) {
        R_LFS(0, frm + READY_SCALE_X); R_STFS(0, out);
        R_LFS(0, frm + READY_SCALE_Y); R_STFS(0, out + 4);
        ctx->gpr[3] = 1;
    } else guest_call(ctx, PSO3_TCAeFrm_GetScale, frm, out);
    lmw(ctx, 30, s);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_TCardReadyFrame_TickReadyTimer(frm, _, pos) (original: 0x8021E464): an ownerless, unattached
 * (+0x6C), visible (+0x54 top byte) frame counts its ready timer (+0x13C) down; on reaching 0 farther
 * than r2-0x4268 from `pos` (+0x5C) sound 0x5143A plays. 1 once the timer is 0 (or negative) */
void port_TCardReadyFrame_TickReadyTimer(CPUState* ctx) {
    const u32 frm = ctx->gpr[3], pos = ctx->gpr[5];
    const u32 f = port_frame_enter(ctx, 0x10);
    u32 s[2];
    stmw(ctx, f + 8, 30, s);
    ctx->gpr[30] = frm; ctx->gpr[31] = pos;
    /* count the timer down for an ownerless, unattached, visible frame; at 0 play the sound when far from pos */
    if ((s32)rd(ctx, frm + READY_TIMER) > 0
        && guest_call(ctx, PSO3_TCAeFrm_HasOwner, frm) == 0 && rd(ctx, frm + FRM_HIGHLIGHT) == 0
        && (rd(ctx, frm + FRM_COLOR) & 0xFF000000u) != 0) {
        mem_write32(ctx, frm + READY_TIMER, rd(ctx, frm + READY_TIMER) - 1);
        if (rd(ctx, frm + READY_TIMER) == 0) {
            guest_call(ctx, PSO3_Nj_Vec3_Distance, pos, frm + FRM_POS);
            R_LFS(0, GUEST_R2 - 0x4268);   /* r2-0x4268 = 50 */
            if (!(ctx->fpr[1] <= ctx->fpr[0])) guest_call(ctx, PSO3_SE_Play, 0x5143A, 0, 0, 0);
        }
    }
    const u32 t = rd(ctx, frm + READY_TIMER);
    lmw(ctx, 30, s);
    port_frame_leave(ctx, 0x10);
    ctx->gpr[3] = (t == 0 || (t & 0x80000000u)) ? 1 : 0;
}

/* TCardReadyFrame fields (named in readability round 3). */
enum {
    READY_SLOT_X = 0xF1,   /* s8 board column (CardSlotState +0x19 inside READY_PANEL) */
    READY_SLOT_Y = 0xF2,   /* s8 board row (CardSlotState +0x1A inside READY_PANEL) */
    READY_SLOT_DIR = 0xF3,   /* s8 facing (CardSlotState +0x1B inside READY_PANEL) */
};

/* PSO3_TCardReadyFrame_Update(frm) (original: 0x80220914): per frame -
 * - hold counters +0x136 / +0x137 (selection flags +0xFC 2 / 4); the glow +0x12C ramps (r2-0x4240 to
 *   r2-0x423C) while +0xE4 bit 2, else r2-0x4260;
 * - the colour (+0x58): white when selected (unless card kind +0xD9 is 1..6 or >= 0xF), else -1; pulsed
 *   (+0x80, sin(+0x68 x 0x300)) for +0xE4 bits 0x1FF0; tinted for +0xE4 4 / 8, +0x100 & 0x4E, and when
 *   neither active (1 / 2 / 0x2000) nor ready; greyed when active-but-not-1 (+0x80 = r2-0x4230, +0x134
 *   counting to 0x3E8);
 * - the sprite (+0x4C) and layout state by the scale (+0x124 / +0x128 against r2-0x4260 / r2-0x422C and
 *   GAME_READY_FRAME_MIN_SCALE / _MAX_SCALE), 0xF5 / 5 when ready by timer; the layout and info panel
 *   (+0xD8) refreshed;
 * - on the first greyed frame a clip player (+0x130, BattleRes 0xE) made for the panel; it goes when its
 *   Ae flag 0x100 is set;
 * - a widget owner (+0x140) kept for kinds 0 / 1 / 3 with +0xF1 / +0xF2 non-negative;
 * - the Ae frame updated; a ready frame's Ae scale = its scale over the frame's virtual +0x18 size */
void port_TCardReadyFrame_Update(CPUState* ctx) {
    const u32 frm = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x30);
    u32 s[3];
    stmw(ctx, f + 0x24, 29, s);
    ctx->gpr[30] = frm;
    /* step 1: the two hold counters follow the selection flags; the glow ramps up while state bit 2 is set, else it drops to 0.0 */
    ready_hold(ctx, frm + READY_HOLD_A, (rd(ctx, frm + READY_SEL) & 2) != 0);
    ready_hold(ctx, frm + READY_HOLD_B, (rd(ctx, frm + READY_SEL) & 4) != 0);
    if (rd(ctx, frm + READY_STATE) & 2) {
        R_LFS(2, frm + READY_GLOW); R_LFS(1, GUEST_R2 - 0x4240); R_LFS(0, GUEST_R2 - 0x423C);   /* r2-0x4240 = 0.08, r2-0x423C = 1.5 */
        R_FADDS(1, 2, 1); R_STFS(1, frm + READY_GLOW);
        R_LFS(1, frm + READY_GLOW);
        if (!(ctx->fpr[1] <= ctx->fpr[0])) R_STFS(0, frm + READY_GLOW);
    } else { R_LFS(0, GUEST_R2 - 0x4260); R_STFS(0, frm + READY_GLOW); }   /* r2-0x4260 = 0 */

    /* step 2: the colour: white when selected (unless the card kind is 1-6 or 0xF+), else -1; pulsed, tinted or greyed by the state */
    u32 col = (u32)-1;
    if (rd(ctx, frm + READY_SEL) & 2) {
        const s32 k = (int8_t)mem_read8(ctx, frm + READY_CARD_KIND);
        if (k == 0 || (k >= 7 && k < 0xF)) col = 0x00FFFFFFu;
    }
    ctx->gpr[31] = col;
    if (rd(ctx, frm + READY_STATE) & 0x1FF0) {
        guest_call(ctx, PSO3_Nj_Sin, rd(ctx, frm + FRM_STEPS) * 0x300);
        R_LFS(2, GUEST_R2 - 0x4238); R_LFS(0, GUEST_R2 - 0x4234);   /* r2-0x4238 = 5, r2-0x4234 = 9 */
        set_both(ctx, 0, fmsubs_x(ctx, ctx->fpr[2], ctx->fpr[1], ctx->fpr[0]));
        R_STFS(0, frm + FRM_RISE_VEL);
    }
    if (rd(ctx, frm + READY_STATE) & 4) { col = ready_tint(ctx, frm, col, 0xFFFF8080u); ctx->gpr[31] = col; }
    if (rd(ctx, frm + READY_STATE) & 8) { col = ready_tint(ctx, frm, col, 0xFF8080FFu); ctx->gpr[31] = col; }
    if (rd(ctx, frm + READY_FLAGS) & 0x4E) { col = ready_tint(ctx, frm, col, 0xFF80FF80u); ctx->gpr[31] = col; }
    {
        const u32 e = rd(ctx, frm + READY_STATE);
        if (!(e & 1) && !(e & 2) && !(e & 0x2000) && guest_call(ctx, PSO3_TCardReadyFrame_IsReadyByTimer, frm) == 0) {
            col = ready_tint(ctx, frm, col, 0xFF808080u); ctx->gpr[31] = col;
        }
    }
    {
        const u32 e = rd(ctx, frm + READY_STATE);
        if (e & 2) {
            if (!(e & 1)) { col = guest_call(ctx, PSO3_Color_Modulate, col, 0xFFD0D0D0u); ctx->gpr[31] = col; }
            R_LFS(0, GUEST_R2 - 0x4230); R_STFS(0, frm + FRM_RISE_VEL);   /* r2-0x4230 = -5 */
            const s32 h = (s16)mem_read16(ctx, frm + READY_GREY);
            if (h < 0x3E8) mem_write16(ctx, frm + READY_GREY, (u16)(h + 1));
        } else mem_write16(ctx, frm + READY_GREY, 0);
    }
    mem_write32(ctx, frm + FRM_COLOR_BASE, col);

    /* step 3: the sprite and the layout state from the scale (0xF5 / 5 when ready by the timer), rebuilt when it changes */
    const s32 g = (s32)guest_call(ctx, PSO3_Global_ReturnMinus1, (u32)(s32)(s16)mem_read16(ctx, frm + READY_SEAT));
    s32 spr, st;
    R_LFS(1, frm + READY_SCALE_X); R_LFS(0, GUEST_R2 - 0x4260);   /* r2-0x4260 = 0 */
    int in = 0;
    if (!(ctx->fpr[1] < ctx->fpr[0])) { R_LFS(0, GUEST_R2 - 0x422C); if (ctx->fpr[1] <= ctx->fpr[0]) in = 1; }   /* r2-0x422C = 200 */
    if (!in) {
        R_LFS(2, frm + READY_SCALE_Y); R_LFS(0, GUEST_R2 - 0x4260);   /* r2-0x4260 = 0 */
        if (!(ctx->fpr[2] < ctx->fpr[0])) { R_LFS(0, GUEST_R2 - 0x422C); if (ctx->fpr[2] <= ctx->fpr[0]) in = 1; }   /* r2-0x422C = 200 */
    }
    if (!in) {
        R_LFS(0, GUEST_R2 - 0x4260);   /* r2-0x4260 = 0 */
        if (ctx->fpr[1] < ctx->fpr[0] || !(ctx->fpr[2] >= ctx->fpr[0])) { spr = 0x7F; st = -1; }
        else { spr = 9; st = 0; }
    } else {
        R_LFS(1, frm + READY_SCALE_Y); R_LFS(0, GAME_READY_FRAME_MIN_SCALE);
        if (!(ctx->fpr[1] > ctx->fpr[0]) && g >= 0) { spr = 0x7F; st = 2; }
        else {
            R_LFS(0, GAME_READY_FRAME_MAX_SCALE);
            if (!(ctx->fpr[1] <= ctx->fpr[0])) { spr = 0xF5; st = 1; }
            else { spr = 0xFE; st = 3; }
        }
    }
    ctx->gpr[31] = (u32)spr; ctx->gpr[29] = (u32)st;
    if (guest_call(ctx, PSO3_TCardReadyFrame_IsReadyByTimer, frm) != 0) { spr = 0xF5; st = 5; ctx->gpr[31] = 0xF5; ctx->gpr[29] = 5; }
    if ((s32)rd(ctx, frm + FRM_LAYOUT_ELEM) != spr && spr >= 0) {
        mem_write32(ctx, frm + FRM_LAYOUT_ELEM, (u32)spr);
        guest_call(ctx, PSO3_TCAeFrm_RebuildSprite, frm, 1);
    }
    if (rd(ctx, frm + FRM_AE_OBJ) != 0) {
        guest_call(ctx, PSO3_AeAnim_ResetChannelFrames, rd(ctx, frm + FRM_AE_OBJ));
        if (st >= 0) guest_call(ctx, PSO3_CardInfoPanel_Fill, frm + READY_PANEL, rd(ctx, frm + FRM_AE_OBJ), (u32)st, 0);
    }
    /* step 4: on the first greyed frame a clip player is made for the panel; it is deleted when its Ae flag 0x100 is set */
    if ((s16)mem_read16(ctx, frm + READY_GREY) == 1) {
        if (rd(ctx, frm + READY_CLIP) != 0) ready_delete(ctx, frm + READY_CLIP, 0);
        if (st >= 0) {
            const u32 res = guest_call(ctx, PSO3_BattleRes_GetLazy, 0xE, 1);
            ctx->gpr[31] = res;
            if (res) {
                u32 a = guest_call(ctx, PSO3_SysAlloc, 0x88);
                if (a) a = guest_call(ctx, PSO3_TAeAnimClipPlayer_Ctor2, a, res, 9, 0, 1);
                mem_write32(ctx, frm + READY_CLIP, a);
            }
            if (rd(ctx, frm + READY_CLIP) != 0) guest_call(ctx, PSO3_CardInfoPanel_Fill, frm + READY_PANEL, rd(ctx, frm + READY_CLIP), (u32)st, 0);
        }
    }
    if (rd(ctx, frm + READY_CLIP) != 0 && (guest_call(ctx, PSO3_Ae_Get4, rd(ctx, frm + READY_CLIP)) & 0x100) != 0)
        ready_delete(ctx, frm + READY_CLIP, 0);
    {
    /* step 5: a widget owner is kept for frame kinds 0 / 1 / 3 with non-negative +0xF1 / +0xF2 */
        const s32 h = (s16)mem_read16(ctx, frm + READY_FRAME_KIND);
        if ((h == 0 || h == 3 || h == 1) && (int8_t)mem_read8(ctx, frm + READY_SLOT_X) >= 0 && (int8_t)mem_read8(ctx, frm + READY_SLOT_Y) >= 0) {
            if (rd(ctx, frm + READY_WIDGET) == 0) {
                mem_write32(ctx, frm + READY_WIDGET, guest_call(ctx, PSO3_ModuleTable_FindWidgetOwner_Thunk, frm, (u32)(s32)(s16)mem_read16(ctx, frm + READY_SEAT)));
                guest_call(ctx, PSO3_TeamMask_ToBattleSlot, rd(ctx, frm + READY_WIDGET), (u32)(s32)(int8_t)mem_read8(ctx, frm + READY_SLOT_DIR), 1);
            }
        } else if (rd(ctx, frm + READY_WIDGET) != 0) ready_delete(ctx, frm + READY_WIDGET, 0x18);
    }
    /* step 6: the frame step, then a ready frame's Ae scale = its scale over the virtual size */
    guest_call(ctx, PSO3_TCAeFrm_Update, frm);
    if (guest_call(ctx, PSO3_TCardReadyFrame_IsReadyByTimer, frm) != 0 && rd(ctx, frm + FRM_AE_OBJ) != 0) {
        ctx->gpr[12] = rd(ctx, rd(ctx, frm + FRM_HELPER_VT) + FRMVT_GET_SIZE);
        if (guest_call(ctx, ctx->gpr[12], frm, f + 8) != 0) {
            R_LFS(3, frm + READY_SCALE_X); R_LFS(1, f + 8); R_LFS(2, frm + READY_SCALE_Y); R_LFS(0, f + 0xC);
            R_FDIVS(1, 3, 1); R_FDIVS(2, 2, 0);
            guest_call(ctx, PSO3_CardObj_SetScale28, rd(ctx, frm + FRM_AE_OBJ));
        }
    }
    lmw(ctx, 29, s);
    port_frame_leave(ctx, 0x30);
}

/* ---- board to world, photon colours ---- */

/* PSO3_StageComp_AnimModelB_BoardToWorld(_, out, in, ext) (original: 0x801DB9AC): a board position to
 * world space: x = ox + k x (in.x - s x w), y = k x in.y, z = oz + k x (s x h - in.z) (w / h:
 * GAME_BOARD_DIMS, ox / oz: GAME_BOARD_WORLD_ORIGIN, s: r2-0x4908, k: r2-0x490C, all s16); with a
 * ground mesh (Global_Get48e4) y snaps to the ground under the point (raised by r2-0x4904). `ext`
 * (when given) is zeroed. 1 */
void port_StageComp_AnimModelB_BoardToWorld(CPUState* ctx) {
    const u32 out = ctx->gpr[4], in = ctx->gpr[5], ext = ctx->gpr[6];
    const u32 f = port_frame_enter(ctx, 0x40);
    u32 s[2];
    stmw(ctx, f + 0x38, 30, s);
    ctx->gpr[30] = out; ctx->gpr[31] = ext;
    /* board width / height and world origin, int-to-float through the frame words */
    const u32 a = (u32)(s32)(s16)mem_read16(ctx, GAME_BOARD_DIMS), b = (u32)(s32)(s16)mem_read16(ctx, GAME_BOARD_DIMS + 2);
    const u32 c = (u32)(s32)(s16)mem_read16(ctx, GAME_BOARD_WORLD_ORIGIN), d = (u32)(s32)(s16)mem_read16(ctx, GAME_BOARD_WORLD_ORIGIN + 2);
    mem_write32(ctx, f + 0x30, 0x43300000u); mem_write32(ctx, f + 0x34, a ^ 0x80000000u);
    mem_write32(ctx, f + 0x28, 0x43300000u); mem_write32(ctx, f + 0x2C, c ^ 0x80000000u);
    mem_write32(ctx, f + 0x20, 0x43300000u); mem_write32(ctx, f + 0x24, b ^ 0x80000000u);
    mem_write32(ctx, f + 0x18, 0x43300000u); mem_write32(ctx, f + 0x1C, d ^ 0x80000000u);
    ctx->fpr[5] = lfd_at(ctx, GAME_MAGIC_S32_B);
    R_LFS(2, GUEST_R2 - 0x4908); R_LFS(3, GUEST_R2 - 0x490C);   /* r2-0x4908 = 0.5, r2-0x490C = 25 */
    ctx->fpr[0] = lfd_at(ctx, f + 0x30);
    R_LFS(1, in);
    R_FSUBS(0, 0, 5); R_FMULS(0, 2, 0); R_FMULS(0, 3, 0);
    set_both(ctx, 0, fmsubs_x(ctx, ctx->fpr[3], ctx->fpr[1], ctx->fpr[0]));
    ctx->fpr[4] = lfd_at(ctx, f + 0x28);
    R_FSUBS(1, 4, 5); R_FADDS(0, 1, 0);
    ctx->fpr[1] = lfd_at(ctx, f + 0x20);
    R_FSUBS(4, 1, 5);
    R_STFS(0, out);
    R_LFS(1, in + 4);
    R_FMULS(0, 2, 4);
    ctx->fpr[2] = lfd_at(ctx, f + 0x18);
    R_FMULS(1, 3, 1); R_FMULS(0, 3, 0); R_FSUBS(2, 2, 5);
    R_STFS(1, out + 4);
    R_LFS(1, in + 8); R_FNEG(1, 1);
    R_FMADDS(0, 3, 1, 0); R_FADDS(0, 2, 0);
    R_STFS(0, out + 8);
    /* with a ground mesh y snaps to the ground under the point; ext is zeroed */
    if (guest_call(ctx, PSO3_Global_Get48e4, b ^ 0x80000000u) == 0) {
        if (ext) { mem_write32(ctx, ext, 0); mem_write32(ctx, ext + 4, 0); mem_write32(ctx, ext + 8, 0); }
    } else {
        guest_call(ctx, PSO3_Vec3_Copy, f + 8, out);
        R_LFS(1, f + 0xC); R_LFS(0, GUEST_R2 - 0x4904); R_FADDS(0, 1, 0); R_STFS(0, f + 0xC);   /* r2-0x4904 = 30 */
        const u32 h = guest_call(ctx, PSO3_csnVecterUnder_Thunk, f + 8);
        if (ext) { mem_write32(ctx, ext, 0); mem_write32(ctx, ext + 4, 0); mem_write32(ctx, ext + 8, 0); }
        if (h) { R_LFS(0, rd(ctx, h + 4) + 4); R_STFS(0, out + 4); }
    }
    lmw(ctx, 30, s);
    port_frame_leave(ctx, 0x40);
    ctx->gpr[3] = 1;
}

/* the card drawer: the points array (0x3C bytes each, x / y at +8 / +0xC), depth, flags, four colour floats */
#define CDR_POINT_STRIDE 0x3C
enum { CDR_POINTS = 4, CDR_DEPTH = 0xC, CDR_FLAGS = 0x10, CDR_COLOR = 0x14, CDP_X = 8, CDP_Y = 0xC };

/* PSO3_CardDraw_DrawCardAtCalculatedPoint(dr, i, packed) (original: 0x802251F8): point i (+4, 0x3C each:
 * x +8, y +0xC) of the card drawer gets the card sprite. `packed`: card id (low 16), mode (bits 16-27),
 * colour slot (top 4). Mode 1 near the camera (length below r2-0x41E0) becomes 2 unless the card record
 * (CardTable_GetRecordById_Thunk) has kind 0 / 1. Drawn at (x, y) x r2-0x420C, depth +0xC, flag
 * 0x08000000 for +0x10 bit 4, coloured by +0x14..+0x20 x r2-0x4204 (RGBA bytes) through the slot, scaled
 * to the glyph size (CardGlyph_GetSize, else r2-0x4208) */
void port_CardDraw_DrawCardAtCalculatedPoint(CPUState* ctx) {
    const u32 dr = ctx->gpr[3], i = ctx->gpr[4], pk = ctx->gpr[5];
    const u32 f = port_frame_enter(ctx, 0x90);
    port_save_fpr(ctx, f + 0x80, 31);
    const f64 s31f = ctx->fpr[31];
    port_save_fpr(ctx, f + 0x70, 30);
    const f64 s30f = ctx->fpr[30];
    u32 s[4];
    stmw(ctx, f + 0x60, 28, s);
    ctx->gpr[28] = dr;
    /* unpack: mode bits 16-27, colour slot the top nibble, card id the low 16 bits (with the 0x10000000 card flag) */
    u32 mode = (pk >> 16) & 0xFFF;
    u32 slot = pk >> 28;
    u32 id = (pk & 0xFFFF) | 0x10000000u;
    ctx->gpr[30] = mode; ctx->gpr[29] = slot; ctx->gpr[31] = id;
    const u32 e = rd(ctx, dr + CDR_POINTS) + i * CDR_POINT_STRIDE;
    R_LFS(31, e + CDP_X); R_LFS(30, e + CDP_Y);
    /* mode 1 near the camera becomes 2 unless the card record has kind 0 / 1 */
    if (mode == 1) {
        R_LFS(0, GUEST_R2 - 0x4210);   /* r2-0x4210 = 0 */
        R_STFS(31, f + 0x20); R_STFS(30, f + 0x24); R_STFS(0, f + 0x28);
        guest_call(ctx, PSO3_Nj_CalcVector, 0, f + 0x20, f + 0x20);
        guest_call(ctx, PSO3_Nj_Vec3_LengthSq, f + 0x20);
        R_LFS(0, GUEST_R2 - 0x41E0);   /* r2-0x41E0 = 43380 */
        if (!(ctx->fpr[1] >= ctx->fpr[0])) {
            const u32 c = guest_call(ctx, PSO3_CardTable_GetRecordById_Thunk, (u32)(s32)(s16)(id & 0x07FFFFFFu));
            const s32 k = c ? (int8_t)mem_read8(ctx, c + CARDREC_KIND) : -1;
            if (c == 0 || (k != 0 && k != 1)) { mode = 2; ctx->gpr[30] = 2; }
        }
    }
    R_LFS(0, GUEST_R2 - 0x420C);   /* r2-0x420C = 0.5 */
    R_FMULS(1, 0, 31); R_FMULS(0, 0, 30);
    R_STFS(1, f + 0x2C); R_STFS(0, f + 0x30);
    R_LFS(0, dr + CDR_DEPTH); R_STFS(0, f + 0x34);
    if (mem_read16(ctx, dr + CDR_FLAGS) & 4) { id |= 0x08000000u; ctx->gpr[31] = id; }
    /* the colour floats x 255.0 to RGBA bytes, modulated through the colour slot */
    R_LFS(4, GUEST_R2 - 0x4204);   /* r2-0x4204 = 255 */
    R_LFS(1, dr + CDR_COLOR); R_LFS(0, dr + CDR_COLOR + 4); R_LFS(2, dr + CDR_COLOR + 8); R_LFS(3, dr + CDR_COLOR + 12);
    R_FMULS(1, 4, 1); R_FMULS(0, 4, 0); R_FMULS(2, 4, 2); R_FMULS(3, 4, 3);
    const u32 cr = fctiwz_to(ctx, 1, f + 0x48);
    const u32 cg = fctiwz_to(ctx, 0, f + 0x50);
    const u32 cb = fctiwz_to(ctx, 2, f + 0x40);
    ctx->fpr[1] = ctx->fpr[3];
    const u32 ca = fctiwz_to(ctx, 1, f + 0x38);
    const u32 rgba = (cr << 24) | ((cg << 16) & 0xFFFF0000u) | ((cb << 8) & 0xFFFFFF00u) | ca;
    const u32 col = guest_call(ctx, PSO3_Color_Modulate_Thunk, slot, rgba);
    ctx->gpr[29] = col;
    /* scale from the glyph size (1.0 when unknown), then draw the sprite */
    R_LFS(0, GUEST_R2 - 0x4208);   /* r2-0x4208 = 1 */
    R_STFS(0, f + 0x18); R_STFS(0, f + 0x1C);
    if (guest_call(ctx, PSO3_CardGlyph_GetSize, mode, id, f + 0x1C, f + 0x18) != 0) {
        R_LFS(1, f + 0x1C); R_LFS(0, f + 0x18);
        R_FDIVS(1, 31, 1); R_FDIVS(0, 30, 0);
        R_STFS(1, f + 0x1C); R_STFS(0, f + 0x18);
    }
    mem_write32(ctx, f + 8, 0); mem_write32(ctx, f + 0xC, 1); mem_write32(ctx, f + 0x10, 0);
    R_LFS(1, f + 0x1C); R_LFS(2, f + 0x18);
    guest_call(ctx, PSO3_TCardModTex_DrawCardSprite, f + 0x2C, col, mode, id, 1, 1, 0, 0);
    ctx->ps1[31] = g_f32(ctx, f + 0x8C); ctx->fpr[31] = s31f;
    ctx->ps1[30] = g_f32(ctx, f + 0x7C); ctx->fpr[30] = s30f;
    lmw(ctx, 28, s);
    port_frame_leave(ctx, 0x90);
}

/* the idle animation record of a stage child host: counter, next switch point, current animation, the
 * arguments of the last pick */
enum { IDLE_NEXT = 4, IDLE_ANIM = 8, IDLE_DEFAULT = 0xC, IDLE_RANDOMIZE = 0x10, IDLE_ALT = 0x14, IDLE_LONG = 0x18 };

/* PSO3_StageComp_ChildHost_PickIdleAnim(a, def, randomize, alt, long) (original: 0x80216528): records
 * the arguments (+0xC def, +0x10 randomize, +0x14 alt - def when negative, +0x18 long); returns the idle
 * animation (+8):
 * - randomize: a random variant, counters (+0 / +4) reset;
 * - counter +0 at 100 or more (holding): past 0x78 (long) / 0x6E it ends (+0 = 1000) with `alt`, else
 *   counts on with `def`;
 * - else it counts; when it passes the next switch point (+4, then 2 x count + 2) a new random variant,
 *   or past 0x1B `def` and the hold starts (+0 = 100) */
void port_StageComp_ChildHost_PickIdleAnim(CPUState* ctx) {
    const u32 a = ctx->gpr[3], def = ctx->gpr[4], rnd = ctx->gpr[5];
    u32 alt = ctx->gpr[6];
    const u32 lng = ctx->gpr[7];
    const u32 f = port_frame_enter(ctx, 0x20);
    mem_write32(ctx, f + 0x1C, ctx->gpr[31]);
    const u32 s31 = ctx->gpr[31];
    ctx->gpr[31] = a;
    /* record the arguments (a negative alt becomes def) */
    mem_write32(ctx, a + IDLE_DEFAULT, def);
    mem_write32(ctx, a + IDLE_RANDOMIZE, rnd);
    mem_write32(ctx, a + IDLE_LONG, lng);
    mem_write32(ctx, a + IDLE_ALT, alt);
    if ((s32)rd(ctx, a + IDLE_ALT) < 0) { mem_write32(ctx, a + IDLE_ALT, def); alt = def; }
    u32 r;
    /* randomize: a random variant, counters reset */
    if (rnd != 0) {
        mem_write32(ctx, a + IDLE_ANIM, idle_random(ctx, f + 8, f + 0x10));
        mem_write32(ctx, a, 0); mem_write32(ctx, a + IDLE_NEXT, 0);
        r = rd(ctx, a + IDLE_ANIM);
    } else {
    /* counter 100 or more: holding; below: counting to the next switch point */
        const s32 t = (s32)rd(ctx, a);
        if (t >= 100) {
            const u32 l = rd(ctx, a + IDLE_LONG);
            if ((l != 0 && t > 0x78) || (l == 0 && t > 0x6E)) { mem_write32(ctx, a, 1000); r = alt; }
            else { mem_write32(ctx, a, rd(ctx, a) + 1); r = def; }
        } else {
            mem_write32(ctx, a, (u32)(t + 1));
            if ((s32)rd(ctx, a + IDLE_NEXT) < (s32)rd(ctx, a)) {
                mem_write32(ctx, a + IDLE_NEXT, (rd(ctx, a) << 1) + 2);
                if ((s32)rd(ctx, a) > 0x1B) { mem_write32(ctx, a + IDLE_ANIM, def); mem_write32(ctx, a, 100); }
                else mem_write32(ctx, a + IDLE_ANIM, idle_random(ctx, f + 0x10, f + 8));
            }
            r = rd(ctx, a + IDLE_ANIM);
        }
    }
    ctx->gpr[31] = s31;
    port_frame_leave(ctx, 0x20);
    ctx->gpr[3] = r;
}

/* PSO3_StageComp_ChildHost_IsIdleAnimHolding(a) (original: 0x802166E8): during the hold (counter in
 * [0x73, 1000)) the long flag (+0x18), else 0 */
void port_StageComp_ChildHost_IsIdleAnimHolding(CPUState* ctx) {
    const s32 t = (s32)rd(ctx, ctx->gpr[3]);
    ctx->gpr[0] = (u32)t;
    ctx->gpr[3] = (t >= 0x73 && t < 1000) ? rd(ctx, ctx->gpr[3] + IDLE_LONG) : 0;
}

/* PSO3_StageComp_ChildHost_IsIdleAnimFinished(a) (original: 0x8021671C): 1 once the counter reached 1000 */
void port_StageComp_ChildHost_IsIdleAnimFinished(CPUState* ctx) {
    ctx->gpr[3] = (s32)rd(ctx, ctx->gpr[3]) >= 1000 ? 1 : 0;
}

/* ActionRec fields (named in readability round 3). */
enum {
    ACTREC_CELL_X = 0x70,   /* s32 board column of the action's target cell (0..15) */
    ACTREC_CELL_Y = 0x74,   /* s32 board row of the action's target cell (0..15) */
};

/* PSO3_StageComp_AnimModelB_RenderBoard(sc) (original: 0x801DBC00): the 16 x 16 battle board, once the
 * stage has reached step 5 (+0x1824), frame counter +0x1820:
 * 1. per player (TObject_CallVf13 0..3): the cell of its pending kind-2 action marked (bit 8 + player);
 *    pulse colours from GAME_BOARD_FX; per cell its flags (GetBoardCell) collected, a tint chosen by the
 *    flags (0x60 with a phase-5/3 player, 0x12, 8, 0x84; none without bit 1) and summed as 4 channels,
 *    and around the selected cell (GetSelectedCell) a moving ripple ring summed as a glow;
 * 2. with the board models (GAME_BOARD_RES) and reflections on (GAME_BOARD_MODE_FLAGS bit 2, or scene
 *    0xD): every lit cell's tile (model 7, the averaged tint; scene 0xD adds the base plate 6), and its
 *    glow (model 3) when bright enough;
 * 3. the marked cells (bit 1) drawn with reflection (model 1, or 2 for scene 0xD);
 * 4. with reflections on and a player that may act: each player's placed cards' markers (model 0,
 *    its vertices scrolled by Global_Get164OrNull), coloured per player (GAME_BOARD_PLAYER_TINTS);
 * 5. with reflections on: over cells with flags 0xFF85 and bit 1, player-colour spinners (model 8) for
 *    the action marks and the selection arrows (model 7) bobbing between the two pulse phases.
 * Inside fog off / cull back / a Ninja state save, all restored after */
void port_StageComp_AnimModelB_RenderBoard(CPUState* ctx) {
    const u32 sc = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x23D0);
    f64 sv[8];
    for (u32 i = 0; i < 8; i++) { port_save_fpr(ctx, f + 0x2350 + 0x10 * i, 24 + i); sv[i] = ctx->fpr[24 + i]; }
    u32 s[18];
    stmw(ctx, f + 0x2308, 14, s);
    ctx->gpr[15] = sc;
    const u32 CELLS = f + 0xD0, TINT = f + 0x12D0, GLOW = f + 0x2D0;
    if ((s32)rd(ctx, sc + ANIMB_TIMER) < 5) goto out;
    {
        const u32 fr = rd(ctx, sc + ANIMB_FRAME);
        bd_abs_sin(ctx, (rd(ctx, GAME_BOARD_FX + 0x20) * fr) & 0x3FFF);
        R_FMR(26, 1);
        R_LFS(0, GUEST_R2 - 0x48EC); R_FMULS(31, 0, 26);   /* r2-0x48EC = 7 */
        bd_abs_sin(ctx, (rd(ctx, GAME_BOARD_FX + 0x20) * rd(ctx, sc + ANIMB_FRAME) + 0x2000) & 0x3FFF);
        R_FMR(27, 1);
        R_LFS(0, GUEST_R2 - 0x48EC); R_LFS(25, GUEST_R2 - 0x4910);   /* r2-0x48EC = 7, r2-0x4910 = 0 */
        R_FMULS(30, 0, 27);
    }
    guest_call(ctx, PSO3_memset, CELLS, 0, 0x200);
    guest_call(ctx, PSO3_memset, TINT, 0, 0x1000);
    guest_call(ctx, PSO3_memset, GLOW, 0, 0x1000);

    /* 1. per player: marks, tints, ripples */
    for (u32 p = 0; p < 4; p++) {
        const u32 pl = guest_call(ctx, PSO3_TObject_CallVf13, sc, p);
        if (pl == 0) continue;
        const u32 seat = guest_call(ctx, PSO3_Card_GetSeatIndex, pl);
        R_LFS(0, GUEST_R2 - 0x48F8); R_FADDS(25, 25, 0);   /* r2-0x48F8 = 1 */
        u32 pcol = rd(ctx, GAME_BOARD_SEAT_COLOURS + (((u32)(s32)(s16)seat << 2) & ~3u));
        if (rd(ctx, guest_call(ctx, PSO3_ActionList_GetActiveRecord, pl)) == 2 && guest_call(ctx, PSO3_List_FindLastKind2, pl) != 0) {
            const s32 cx = (s32)rd(ctx, guest_call(ctx, PSO3_ActionList_GetActiveField194, pl) + ACTREC_CELL_X);
            const s32 cy = (s32)rd(ctx, guest_call(ctx, PSO3_ActionList_GetActiveField194, pl) + ACTREC_CELL_Y);
            if (cx >= 0 && cy >= 0 && cx < 0x10 && cy < 0x10) {
                const u32 at = CELLS + ((u32)cy << 5) + ((u32)cx << 1);
                mem_write16(ctx, at, (u16)(mem_read16(ctx, at) | (1u << (p + 8))));
            }
        }
        mem_write32(ctx, f + 0x22F8, bd_pulse(ctx, sc, 0x08, 0x00, 0x04));
        mem_write32(ctx, f + 0x22F4, bd_pulse(ctx, sc, 0x14, 0x0C, 0x10));
        const u32 c2 = bd_pulse(ctx, sc, 0x20, 0x18, 0x1C);
        const u32 c3 = bd_pulse(ctx, sc, 0x2C, 0x24, 0x28);
        mem_write32(ctx, f + 0x22F0, bd_pulse(ctx, sc, 0x38, 0x30, 0x34));
        mem_write32(ctx, f + 0x22FC, guest_call(ctx, PSO3_Color_Modulate, pcol, c2));
        pcol = guest_call(ctx, PSO3_Color_Modulate, pcol, c3);
        R_LFS(29, GUEST_R2 - 0x48E8);   /* r2-0x48E8 = 255 */
        ctx->fpr[28] = lfd_at(ctx, GAME_MAGIC_U32_J);
        for (u32 y = 0; y < 16; y++) {
            for (u32 x = 0; x < 16; x++) {
                const u32 k = guest_call(ctx, PSO3_StageComp_AnimModelB_GetBoardCell, sc, x, y, pl);
                const u32 fl = k & 0xFF;
                const u32 at = CELLS + y * 0x20 + x * 2;
                mem_write16(ctx, at, (u16)(mem_read16(ctx, at) | fl));
                u32 col = rd(ctx, f + 0x22F0);
                if (k & 0x60) {
                    for (u32 q = 0; q < 4; q++) {
                        const u32 o = guest_call(ctx, PSO3_TObject_CallVf13, sc, q);
                        if (o == 0) continue;
                        ctx->gpr[12] = rd(ctx, rd(ctx, o + PLAYER_VTABLE) + VT_PHASE);
                        if (guest_call(ctx, ctx->gpr[12], o) != 5) continue;
                        ctx->gpr[12] = rd(ctx, rd(ctx, o + PLAYER_VTABLE) + 0x18);
                        if (guest_call(ctx, ctx->gpr[12], o) == 3) col = rd(ctx, f + 0x22F8);
                    }
                }
                if (fl & 0x12) col = rd(ctx, f + 0x22F4);
                if (fl & 8) col = pcol;
                if (fl & 0x84) col = rd(ctx, f + 0x22FC);
                if (!(fl & 1)) col = 0;
                const u32 acc = TINT + y * 0x100 + x * 0x10;
                for (u32 ch = 0; ch < 4; ch++) {
                    mem_write32(ctx, f + 0x22D0 + 8 * ch, 0x43300000u);
                    mem_write32(ctx, f + 0x22D4 + 8 * ch, (col >> (24 - 8 * ch)) & 0xFF);
                    ctx->fpr[0] = lfd_at(ctx, f + 0x22D0 + 8 * ch);
                    R_FSUBS(0, 0, 28); R_FDIVS(0, 0, 29);
                    R_LFS(1, acc + 4 * ch); R_FADDS(0, 1, 0); R_STFS(0, acc + 4 * ch);
                }
                if (guest_call(ctx, PSO3_StageComp_AnimModelB_GetSelectedCell, sc, f + 0xC, f + 8, pl) == 0) continue;
                {
                    const s32 n = (s32)rd(ctx, sc + ANIMB_FRAME);
                    const s32 dy = (s32)rd(ctx, f + 8) - (s32)y, dx = (s32)rd(ctx, f + 0xC) - (s32)x;
                    const s32 m = n - port_div(n, 0x30) * 0x30;
                    R_LFS(0, GUEST_R2 - 0x48E4);   /* r2-0x48E4 = 0.25 */
                    ctx->fpr[2] = lfd_at(ctx, GAME_MAGIC_S32_B);
                    mem_write32(ctx, f + 0x22E8, 0x43300000u); mem_write32(ctx, f + 0x22EC, (u32)m ^ 0x80000000u);
                    ctx->fpr[1] = lfd_at(ctx, f + 0x22E8);
                    R_FSUBS(1, 1, 2); R_FMULS(24, 1, 0);
                    mem_write32(ctx, f + 0x22E0, 0x43300000u); mem_write32(ctx, f + 0x22E4, (u32)(dx * dx + dy * dy) ^ 0x80000000u);
                    ctx->fpr[0] = lfd_at(ctx, f + 0x22E0);
                    R_FSUBS(1, 0, 2);
                    guest_call(ctx, PSO3_sqrtf);
                    R_FSUBS(24, 1, 24); R_FMR(1, 24);
                    guest_call(ctx, PSO3_fabsf);
                    R_LFS(0, GAME_BOARD_FX + 0x3C);
                    if (!(ctx->fpr[1] >= ctx->fpr[0])) {
                        R_FDIVS(0, 24, 0);
                        R_LFS(1, GUEST_R2 - 0x48DC); R_LFS(2, GUEST_R2 - 0x48E0);   /* r2-0x48DC = 90, r2-0x48E0 = 182.0444 = 65536/360 */
                        R_FMULS(0, 1, 0); R_FMULS(0, 2, 0);
                        guest_call(ctx, PSO3_Nj_Cos, fctiwz_to(ctx, 0, f + 0x22E8));
                        R_LFS(2, GAME_BOARD_FX + 0x54); R_LFS(0, GAME_BOARD_FX + 0x50);
                        R_FMADDS(1, 2, 1, 0);
                    } else R_LFS(1, GAME_BOARD_FX + 0x50);
                    R_LFS(3, GAME_BOARD_FX + 0x40); R_LFS(2, GAME_BOARD_FX + 0x44); R_LFS(4, GAME_BOARD_FX + 0x48);
                    if (!(fl & 0x8E)) { R_LFS(0, GAME_BOARD_FX + 0x4C); R_FMULS(1, 1, 0); }
                    const u32 g = GLOW + y * 0x100 + x * 0x10;
                    R_LFS(0, g); R_FADDS(0, 0, 1); R_STFS(0, g);
                    R_LFS(0, g + 4); R_FADDS(0, 0, 3); R_STFS(0, g + 4);
                    R_LFS(0, g + 8); R_FADDS(0, 0, 2); R_STFS(0, g + 8);
                    R_LFS(0, g + 0xC); R_FADDS(0, 0, 4); R_STFS(0, g + 0xC);
                }
            }
        }
    }
    R_LFS(0, GUEST_R2 - 0x48F8);   /* r2-0x48F8 = 1 */
    if (ctx->fpr[25] < ctx->fpr[0]) R_FMR(25, 0);
    R_LFS(0, GUEST_R2 - 0x48F8); R_FDIVS(28, 0, 25);   /* r2-0x48F8 = 1 */
    guest_call(ctx, PSO3_Fog_Disable);
    guest_call(ctx, PSO3_Render_CullBackOn);
    guest_call(ctx, PSO3_NjStateSave_Ctor, f + 0x70);
    const int scene_d = guest_call(ctx, PSO3_Scene_GetCurrentId) == 0xD;
    {
        const u32 rm = rd(ctx, NJ_RENDER_MODE) | 0x10;
        mem_write32(ctx, NJ_RENDER_MODE, rm);
        mem_write32(ctx, NJ_RENDER_MODE, rm & ~0x221u);
    }
    const u32 refl = rd(ctx, GAME_BOARD_MODE_FLAGS) & 2;
    ctx->gpr[20] = refl;

    /* 2. tiles and glows */
    if (rd(ctx, GAME_BOARD_RES) != 0 && (refl || scene_d)) {
        const u32 res = rd(ctx, GAME_BOARD_RES);
        guest_call(ctx, PSO3_Nj_PushMatrix);
        R_LFS(1, GUEST_R2 - 0x4910); R_LFS(2, GUEST_R2 - 0x48D8); R_FMR(3, 1);   /* r2-0x4910 = 0, r2-0x48D8 = 0.1 */
        bd_trans(ctx);
        R_LFS(29, GUEST_R2 - 0x48F8); R_LFS(25, GUEST_R2 - 0x48D4);   /* r2-0x48F8 = 1, r2-0x48D4 = 0.05 */
        for (u32 y = 0; y < 16; y++) {
            for (u32 x = 0; x < 16; x++) {
                guest_call(ctx, PSO3_TParticleCtrl_CopyRgba, f + 0x40, TINT + y * 0x100 + x * 0x10);
                for (u32 ch = 0; ch < 4; ch++) { R_LFS(0, f + 0x40 + 4 * ch); R_FMULS(0, 0, 28); R_STFS(0, f + 0x40 + 4 * ch); }
                guest_call(ctx, PSO3_TParticleCtrl_CopyRgba, f + 0x30, GLOW + y * 0x100 + x * 0x10);
                for (u32 ch = 0; ch < 4; ch++) { R_LFS(0, f + 0x30 + 4 * ch); if (!(ctx->fpr[0] <= ctx->fpr[29])) R_STFS(29, f + 0x30 + 4 * ch); }
                R_LFS(0, f + 0x40);
                if (!(ctx->fpr[0] > ctx->fpr[25])) continue;
                bd_at_cell(ctx, sc, x, y);
                if (scene_d) {
                    bd_texlist(ctx, res, 6);
                    const u32 plate = bd_model(ctx, res, 6);
                    guest_call(ctx, PSO3_Nj_PushMatrix);
                    guest_call(ctx, PSO3_StageComp_AnimModelB_GetFadeScale, sc, x, y);
                    bd_lift(ctx, 0x48D0, 1);
                    R_LFS(1, GUEST_R2 - 0x48F8); R_LFS(2, GUEST_R2 - 0x48CC); R_FMR(3, 1);   /* r2-0x48F8 = 1, r2-0x48CC = -1 */
                    guest_call(ctx, PSO3_Nj_Scale, 0);
                    guest_call(ctx, PSO3_Nj_SetConstantMaterial, GAME_FIGURE_BASE_MATERIAL);
                    guest_call(ctx, PSO3_Nj_DrawModel, plate);
                    guest_call(ctx, PSO3_Nj_PopMatrix);
                    bd_lift(ctx, 0x48C8, 0);
                    guest_call(ctx, PSO3_BinModel_GetEntry, res, 7);
                }
                guest_call(ctx, PSO3_Nj_SetConstantMaterial, f + 0x40);
                bd_texlist(ctx, res, 3);
                {
                    const u32 tile = bd_model(ctx, res, 7);
                    guest_call(ctx, PSO3_StageComp_AnimModelB_GetFadeScale, sc, x, y);
                    R_LFS(2, tile + NJMODEL_CENTER_Y); R_LFS(0, tile + NJMODEL_CENTER_Z); R_FNEG(2, 2); R_LFS(4, tile + NJMODEL_CENTER);
                    R_FNEG(3, 0); R_FADDS(2, 2, 1); R_FNEG(1, 4);
                    bd_trans(ctx);
                    guest_call(ctx, PSO3_Nj_DrawModel, tile);
                }
                R_LFS(1, f + 0x30); R_LFS(0, GUEST_R2 - 0x48D4);   /* r2-0x48D4 = 0.05 */
                if (!(ctx->fpr[1] <= ctx->fpr[0])) {
                    guest_call(ctx, PSO3_Nj_SetConstantMaterial, f + 0x30);
                    const u32 glow = bd_model(ctx, res, 3);
                    bd_lift(ctx, 0x48C8, 0);
                    guest_call(ctx, PSO3_Nj_DrawModel, glow);
                }
                guest_call(ctx, PSO3_Nj_PopMatrix);
            }
        }
        guest_call(ctx, PSO3_Nj_PopMatrix);
    }

    /* 3. marked cells with reflection */
    if (rd(ctx, GAME_BOARD_RES) != 0 && (refl || scene_d)) {
        const u32 res = rd(ctx, GAME_BOARD_RES);
        guest_call(ctx, PSO3_Nj_SetConstantMaterial, sc + ANIMB_RGBA);
        guest_call(ctx, PSO3_NjStateSave_Ctor, f + 0x50);
        const u32 mdl = bd_model(ctx, res, 1);
        if (!scene_d) bd_texlist(ctx, res, 1);
        else {
            mem_write32(ctx, NJ_RENDER_MODE, rd(ctx, NJ_RENDER_MODE) | 0x01000000u);
            bd_texlist(ctx, res, 2);
        }
        guest_call(ctx, PSO3_Nj_PushMatrix);
        bd_lift(ctx, 0x48C4, 0);
        for (u32 x = 0; x < 16; x++) {
            for (u32 y = 0; y < 16; y++) {
                if (!(mem_read16(ctx, CELLS + y * 0x20 + x * 2) & 1)) continue;
                bd_at_cell(ctx, sc, x, y);
                guest_call(ctx, PSO3_StageComp_AnimModelB_GetFadeScale, sc, x, y);
                guest_call(ctx, PSO3_StageComp_AnimModelB_DrawWithReflection, sc, mdl);
                guest_call(ctx, PSO3_Nj_PopMatrix);
            }
        }
        guest_call(ctx, PSO3_Nj_PopMatrix);
        guest_call(ctx, PSO3_NjStateSave_Dtor, f + 0x50, (u32)-1);
    }

    /* 4. placed-card markers */
    {
        const u32 pl = guest_call(ctx, PSO3_TObject_CallVf12, sc, (u32)-1);
        ctx->gpr[21] = pl;
        int go = 0;
        if (rd(ctx, GAME_BOARD_RES) != 0 && refl) {
            const u32 b8 = rd(ctx, rd(ctx, sc) + 0xB8);
            if (guest_call(ctx, PSO3_CheckThresholdForIndex, b8) != 0
                || guest_call(ctx, PSO3_Figure_QueryFlagByIndex, rd(ctx, rd(ctx, sc) + 0xB8)) != 0) go = pl != 0;
            else if (pl && guest_call(ctx, PSO3_Obj_Get61A0, pl) != 0
                     && guest_call(ctx, PSO3_Object_CallVf12AndGetSeatB, guest_call(ctx, PSO3_Obj_Get61A0, pl)) != 0) go = 1;
        }
        if (go) {
            const u32 res = rd(ctx, GAME_BOARD_RES);
            bd_texlist(ctx, res, 0);
            if ((int8_t)mem_read8(ctx, GAME_BOARD_SCROLL_RATE + 4) == 0) { mem_write32(ctx, GAME_BOARD_SCROLL_RATE, 2); mem_write8(ctx, GAME_BOARD_SCROLL_RATE + 4, 1); }
            if ((int8_t)mem_read8(ctx, GAME_BOARD_BOB_RATE + 4) == 0) { mem_write32(ctx, GAME_BOARD_BOB_RATE, 2); mem_write8(ctx, GAME_BOARD_BOB_RATE + 4, 1); }
            const u32 t = guest_call(ctx, PSO3_Global_Get164OrNull);
            const u32 sh = (t * rd(ctx, GAME_BOARD_SCROLL_RATE)) & 0x1FF;
            const u32 m0 = guest_call(ctx, PSO3_BinModel_GetEntry, res, 0);
            guest_call(ctx, PSO3_Ui2D_ShiftVertices, rd(ctx, rd(ctx, rd(ctx, m0 + NJ_OBJ_CHILD) + NJ_OBJ_SIBLING) + NJ_OBJ_MODEL), 0,
                       (u32)(s32)(s16)(sh - (u32)(s32)(s16)mem_read16(ctx, GAME_BOARD_SCROLL_POS)), 2, 1);
            mem_write16(ctx, GAME_BOARD_SCROLL_POS, (u16)sh);
            guest_call(ctx, PSO3_PPCSync);
            guest_call(ctx, PSO3_Nj_Sin, rd(ctx, GAME_BOARD_BOB_RATE) * (t * 0x222));
            R_LFS(2, GUEST_R2 - 0x4908); R_LFS(0, GUEST_R2 - 0x48F8);   /* r2-0x4908 = 0.5, r2-0x48F8 = 1 */
            R_FMADDS(3, 2, 1, 2);
            R_LFS(2, GUEST_R2 - 0x48C0); R_LFS(1, GUEST_R2 - 0x48C4);   /* r2-0x48C0 = 0.7, r2-0x48C4 = 0.3 */
            R_STFS(0, f + 0x2C); R_FMADDS(1, 2, 3, 1);
            R_STFS(0, f + 0x28); R_STFS(0, f + 0x24); R_STFS(1, f + 0x20);
            for (u32 p = 0; p < 4; p++) {
                for (u32 i = 0; i < 16; i++) {
                    const u32 e = guest_call(ctx, PSO3_BattlePlayer_GetCardSlotRec, pl, i, p);
                    if (e == 0) continue;
                    const s32 cx = (int8_t)mem_read8(ctx, e + SD_GRID_X), cy = (int8_t)mem_read8(ctx, e + SD_GRID_Y);
                    if (cx < 0 || cy < 0) continue;
                    bd_at_cell(ctx, sc, (u32)cx, (u32)cy);
                    guest_call(ctx, PSO3_StageComp_AnimModelB_GetFadeScale, sc, (u32)cx, (u32)cy);
                    bd_lift(ctx, 0x48BC, 1);
                    guest_call(ctx, PSO3_Nj_SetConstantMaterial, GAME_BOARD_PLAYER_TINTS + p * 0x10);
                    guest_call(ctx, PSO3_Nj_DrawModel, rd(ctx, m0 + NJ_OBJ_MODEL));
                    guest_call(ctx, PSO3_Nj_SetConstantMaterial, f + 0x20);
                    const u32 sub = rd(ctx, m0 + NJ_OBJ_CHILD);
                    guest_call(ctx, PSO3_Nj_DrawModel, rd(ctx, sub + NJ_OBJ_MODEL));
                    guest_call(ctx, PSO3_Nj_SetConstantMaterial, GAME_BOARD_PLAYER_TINTS + 0x40);
                    guest_call(ctx, PSO3_Nj_DrawModel, rd(ctx, rd(ctx, sub + NJ_OBJ_SIBLING) + NJ_OBJ_MODEL));
                    guest_call(ctx, PSO3_Nj_PopMatrix);
                }
            }
        }
    }

    /* 5. action spinners and selection arrows */
    if (refl) {
        guest_call(ctx, PSO3_Nj_PushMatrix);
        R_LFS(1, GUEST_R2 - 0x4910); R_LFS(2, GUEST_R2 - 0x48D8); R_FMR(3, 1);   /* r2-0x4910 = 0, r2-0x48D8 = 0.1 */
        bd_trans(ctx);
        R_LFS(0, GUEST_R2 - 0x48F8);   /* r2-0x48F8 = 1 */
        R_FSUBS(27, 0, 27); R_FSUBS(26, 0, 26);
        for (u32 y = 0; y < 16; y++) {
            for (u32 x = 0; x < 16; x++) {
                const u32 at = CELLS + y * 0x20 + x * 2;
                const u32 c = mem_read16(ctx, at);
                if (!(c & 0xFF85) || !(c & 1)) continue;
                guest_call(ctx, PSO3_TParticleCtrl_CopyRgba, f + 0x10, TINT + y * 0x100 + x * 0x10);
                R_LFS(1, f + 0x10); R_LFS(0, f + 0x14);
                R_FMULS(3, 1, 28);
                R_LFS(1, f + 0x1C);
                R_FMULS(2, 0, 28);
                R_LFS(0, GUEST_R2 - 0x48D8);   /* r2-0x48D8 = 0.1 */
                R_FMULS(1, 1, 28);
                R_FMULS(29, 3, 28);
                R_STFS(3, f + 0x10);
                R_STFS(2, f + 0x14);
                R_STFS(29, f + 0x10);
                R_STFS(1, f + 0x1C);
                if (!(ctx->fpr[29] > ctx->fpr[0])) continue;
                bd_at_cell(ctx, sc, x, y);
                if ((mem_read16(ctx, at) & 0xFF00) && rd(ctx, GAME_BOARD_RES) != 0) {
                    s32 n = 0;
                    for (u32 p = 0; p < 4; p++) {
                        if (mem_read16(ctx, at) & (1u << (p + 8))) {
                            guest_call(ctx, PSO3_ParticleCtrl_CopyRgba_Thunk2, p, f + 0x90 + 0x10 * (u32)n);
                            n++;
                        }
                    }
                    const u32 res = rd(ctx, GAME_BOARD_RES);
                    bd_texlist(ctx, res, 8);
                    const u32 spin = bd_model(ctx, res, 8);
                    R_LFS(25, GUEST_R2 - 0x4908);   /* r2-0x4908 = 0.5 */
                    for (u32 p = 0; p < 4 && n > 0; p++) {
                        guest_call(ctx, PSO3_Nj_SetConstantMaterial, f + 0x90 + ((u32)(p - (u32)port_div((s32)p, n) * (u32)n) << 4));
                        guest_call(ctx, PSO3_Nj_PushMatrix);
                        guest_call(ctx, PSO3_StageComp_AnimModelB_GetFadeScale, sc, x, y);
                        R_LFS(0, spin + NJMODEL_CENTER_Y); R_FSUBS(0, 25, 0); R_FADDS(2, 0, 1);
                        R_LFS(1, GUEST_R2 - 0x4910); R_FMR(3, 1);   /* r2-0x4910 = 0 */
                        bd_trans(ctx);
                        guest_call(ctx, PSO3_Nj_RotateY, 0, (p << 14) & 0xFFFFC000u);
                        guest_call(ctx, PSO3_Nj_DrawModel, spin);
                        guest_call(ctx, PSO3_Nj_PopMatrix);
                    }
                }
                if (mem_read16(ctx, at) & 4) {
                    const u32 res = rd(ctx, GAME_BOARD_RES);
                    bd_texlist(ctx, res, 3);
                    const u32 arw = bd_model(ctx, res, 7);
                    R_LFS(1, arw + NJMODEL_CENTER); R_LFS(2, arw + NJMODEL_CENTER_Y); R_LFS(0, arw + NJMODEL_CENTER_Z);
                    R_FNEG(1, 1); R_FNEG(2, 2); R_FNEG(3, 0);
                    bd_trans(ctx);
                    /* the two arrow halves: (scale k by f27 / f26, lift by f30 / f31), drawn in the
                     * original's order - the f31 > f30 case pushes around the first */
                    const int hi = !(ctx->fpr[31] <= ctx->fpr[30]);
                    for (int half = 0; half < 2; half++) {
                        const int a = hi ? half == 0 : half == 1;   /* 1: the 0x4908 x f27 / f30 half */
                        R_FMULS(0, 29, a ? 27 : 26);
                        R_LFS(1, GUEST_R2 - (a ? 0x4908 : 0x48B8));
                        R_FMULS(0, 1, 0); R_STFS(0, f + 0x10);
                        guest_call(ctx, PSO3_Nj_SetConstantMaterial, f + 0x10);
                        if (half == 0) guest_call(ctx, PSO3_Nj_PushMatrix);
                        guest_call(ctx, PSO3_StageComp_AnimModelB_GetFadeScale, sc, x, y);
                        R_FADDS(2, a ? 30 : 31, 1);
                        R_LFS(1, GUEST_R2 - 0x4910); R_FMR(3, 1);   /* r2-0x4910 = 0 */
                        bd_trans(ctx);
                        guest_call(ctx, PSO3_Nj_DrawModel, arw);
                        if (half == 0) guest_call(ctx, PSO3_Nj_PopMatrix);
                    }
                }
                guest_call(ctx, PSO3_Nj_PopMatrix);
            }
        }
        guest_call(ctx, PSO3_Nj_PopMatrix);
    }
    guest_call(ctx, PSO3_Render_CullOff);
    guest_call(ctx, PSO3_Fog_Enable);
    guest_call(ctx, PSO3_NjStateSave_Dtor, f + 0x70, (u32)-1);
out:
    for (u32 i = 0; i < 8; i++) { ctx->ps1[24 + i] = g_f32(ctx, f + 0x2350 + 0x10 * i + 0xC); ctx->fpr[24 + i] = sv[i]; }
    lmw(ctx, 14, s);
    port_frame_leave(ctx, 0x23D0);
}

/* A HUD entry of a set card: clip players (main / name / frame, each with an id word), the card ids, the four stats as raw value,
 * fraction of the maximum, shown value and change counter (HP, AP, TP, extra), the spring and the fades */

/* CardSlotState fields (named in readability round 3). */
enum {
    CREC_FLAGS = 0xC,   /* u32 cursor-frame flag bits (bit 0 = FlagCursorCard) */
    CS_COUNT = 0x18,   /* s8 count of the card state's refs (HUD extra gauge) */
};

/* PSO3_BattleHud_DrawSetCardEntry(e, bctx, pos, card, set_id, dim, setmode, hidden, layout; f1 sx, f2 sy)
 * (original: 0x802642C0): one HUD entry for a card slot - three clip players (main +0 / id +0xC, frame
 * +8 / +0x14, name +4 / +0x10; resource 0xD):
 * - the slot's card ids (BattleHud_GetSlotCardIds) into +0x20.., with `set_id` (or -1) appended;
 * - the entry alpha (+0xA8) eases in, or out (hidden; set mode with the HP counter +0x64 running);
 * - with a slot entry (BattleCtx_GetSlotEntry5910; none - AiPlan_Reset): the card data (CardSlot_GetSubD8)
 *   gives flags (+0x24; 2 when its kind byte +2 is 1), dimmed / highlight bits, and - unless kind 1 -
 *   the HP / AP / TP / extra (+0x54 / +0x50 / +0x4C / +0x58) as fractions (+0x44 / +0x40 / +0x3C / +0x48)
 *   of the summed card maxima (CardHandle_GetRecord +0x4F / +0x53, AbilityCtx_GetEffectiveHP); a new card
 *   snaps the shown values (+0x34 / +0x30 / +0x2C / +0x38); a change starts its counter (+0x64 HP - a drop
 *   also Object_Set74FromGlobalFloat, +0x5C, +0x60, +0x68); past GAME_HUD_EASE_DELAY ticks the shown value
 *   eases (r2-0x3E2C), the extra always;
 * - the clips: set mode - 0x1B5 / 0x123 (layout <= 1) or 0x165 / 0x11E for a set card; else an HP-change
 *   sound (0x51455, random), a near-full kind-2 card's 0x51471 sound once (+0x6C) and its clips
 *   (two cards 0x1D9 / 0x169, else 0x1C8 / 0x167 ...), or by card count (GAME_HUD_CARD_CLIPS) / 0x173;
 * - an edge fade (f31) for layouts above 1 near GAME_HUD_EDGE_* (r2-0x3E3C margin, r2-0x3E40 width);
 * - scale (+0x18) eases to 1 or GAME_HUD_HIGHLIGHT_SCALE (+0x84 highlight); the frame / name / main clips
 *   are placed, filled (card ids, the owner's name, the stat panels) and tinted (dimmed: r2-0x3E10 /
 *   r2-0x3E0C); the main clip bounces on a spring (+0x70 / +0x74, GAME_HUD_SPRING_K / _DAMP) */
void port_BattleHud_DrawSetCardEntry(CPUState* ctx) {
    const u32 e = ctx->gpr[3], bctx = ctx->gpr[4], pos = ctx->gpr[5], card = ctx->gpr[6];
    const u32 set_id = ctx->gpr[7], dim = ctx->gpr[8], setmode = ctx->gpr[9];
    const u32 hidden = ctx->gpr[10];
    const s32 layout = (s32)rd(ctx, ctx->gpr[1] + 8);
    const u32 f = port_frame_enter(ctx, 0x130);
    f64 sv[5];
    for (u32 i = 0; i < 5; i++) { port_save_fpr(ctx, f + 0xE0 + 0x10 * i, 27 + i); sv[i] = ctx->fpr[27 + i]; }
    u32 s[18];
    stmw(ctx, f + 0x98, 14, s);
    R_FMR(27, 1); R_FMR(28, 2);
    ctx->gpr[27] = e; ctx->gpr[15] = card; ctx->gpr[28] = pos; ctx->gpr[31] = (u32)layout;
    ctx->gpr[29] = set_id; ctx->gpr[30] = setmode;
    mem_write32(ctx, f + 8, bctx); mem_write32(ctx, f + 0xC, dim);
    mem_write32(ctx, f + 0x8C, 0x262);
    s32 c_main = -1, c_frame = -1, c_name = -1, kind2 = -1;
    u32 frame_cb = 0x235;
    ctx->gpr[25] = ctx->gpr[24] = ctx->gpr[23] = ctx->gpr[21] = 0xFFFFFFFFu;
    ctx->gpr[22] = frame_cb; ctx->gpr[19] = 0;
    const s32 n = (s32)guest_call(ctx, PSO3_BattleHud_GetSlotCardIds, e, bctx, card, e + HUDE_CARD_IDS);
    ctx->gpr[26] = (u32)n;
    const int has_set = (s16)set_id != -1;
    if (has_set) { mem_write16(ctx, e + HUDE_CARD_IDS + 2 * n, (u16)set_id); mem_write16(ctx, e + HUDE_CARD_IDS_B + 2 * n, 0xFFFF); }
    else mem_write16(ctx, e + HUDE_CARD_IDS + 2 * n, 0xFFFF);
    /* the entry alpha */
    R_LFS(2, e + HUDE_ALPHA);
    const int fade_out = setmode ? rd(ctx, e + HUDE_HP_TIMER) != 0 : hidden != 0;
    if (fade_out) {
        R_LFS(1, GUEST_R2 - (setmode ? 0x3E2C : 0x3E38));
        R_FNEG(0, 2); R_FMADDS(0, 1, 0, 2);
    } else {
        R_LFS(0, GUEST_R2 - 0x3E30); R_LFS(1, GUEST_R2 - 0x3E38);   /* r2-0x3E30 = 1, r2-0x3E38 = 0.3 */
        R_FSUBS(0, 0, 2); R_FMADDS(0, 1, 0, 2);
    }
    R_STFS(0, e + HUDE_ALPHA);
    mem_write32(ctx, f + 0x88, 0); mem_write32(ctx, f + 0x84, 0);
    /* the card's slot entry (none: reset the plan) */
    const u32 slot = guest_call(ctx, PSO3_BattleCtx_GetSlotEntry5910, rd(ctx, f + 8), card);
    ctx->gpr[20] = slot;
    u32 flags = 0;
    if (slot == 0) {
        guest_call(ctx, PSO3_AiPlan_Reset, e);
        goto tail;
    }
    if ((s16)card != (s16)mem_read16(ctx, e + HUDE_CARD)) guest_call(ctx, PSO3_AiPlan_Reset, e);
    /* the card data gives the flags (2 for a kind-1 card) and, for others, the four stats as fractions of the summed maxima */
    flags = rd(ctx, guest_call(ctx, PSO3_CardSlot_GetSubD8, slot) + SD_FLAGS);
    if (mem_read8(ctx, guest_call(ctx, PSO3_CardSlot_GetSubD8, slot) + 2) == 1) flags |= 2;
    else {
        if (rd(ctx, guest_call(ctx, PSO3_CardSlot_GetSubD8, slot) + CREC_FLAGS) & 1) mem_write32(ctx, f + 0x84, 1);
        if (rd(ctx, guest_call(ctx, PSO3_CardSlot_GetSubD8, slot) + CREC_FLAGS) & 0x10) mem_write32(ctx, f + 0x88, 1);
        s32 hp = 0, sum53 = 0, sum4f_a = 0, sum4f_b = 0;
        for (s32 i = 0; i < n; i++) {
            mem_write32(ctx, f + 0x80, (u32)i);
            const u32 rec = guest_call(ctx, PSO3_CardHandle_GetRecord, card);
            mem_write32(ctx, f + 0x90, rec);
            if (rec == 0) continue;
            hp = (s32)guest_call(ctx, PSO3_AbilityCtx_GetEffectiveHP, guest_call(ctx, PSO3_TCFigure_Get6930, rd(ctx, f + 8)), card);
            sum53 += (int8_t)mem_read8(ctx, rec + CARDREC_TP);
            sum4f_a += (int8_t)mem_read8(ctx, rec + CARDREC_AP);
            sum4f_b += (int8_t)mem_read8(ctx, rec + CARDREC_AP);
        }
        mem_write32(ctx, f + 0x80, (u32)(n > 0 ? n : 0));
        if (hp <= 0) hp = 1;
        if (sum53 <= 0) sum53 = 1;
        if (sum4f_a <= 0) sum4f_a = 1;
        if (sum4f_b <= 0) sum4f_b = 1;
        mem_write32(ctx, e + HUDE_HP_RAW, (u32)(s32)(int8_t)mem_read8(ctx, guest_call(ctx, PSO3_CardSlot_GetSubD8, slot) + SD_HP));
        mem_write32(ctx, e + HUDE_AP_RAW, (u32)(s32)(int8_t)mem_read8(ctx, guest_call(ctx, PSO3_CardSlot_GetSubD8, slot) + SD_AP));
        mem_write32(ctx, e + HUDE_TP_RAW, (u32)(s32)(int8_t)mem_read8(ctx, guest_call(ctx, PSO3_CardSlot_GetSubD8, slot) + SD_TP));
        mem_write32(ctx, e + HUDE_EXTRA_RAW, (u32)(s32)(int8_t)mem_read8(ctx, guest_call(ctx, PSO3_CardSlot_GetSubD8, slot) + CS_COUNT));
        ctx->gpr[14] = (u32)hp; ctx->gpr[16] = (u32)sum4f_b; ctx->gpr[17] = (u32)sum4f_a; ctx->gpr[18] = (u32)sum53;
        ctx->fpr[3] = lfd_at(ctx, GAME_MAGIC_S32_O);
        const u32 vals[4] = { HUDE_HP_RAW, HUDE_AP_RAW, HUDE_TP_RAW, HUDE_EXTRA_RAW }, outs[4] = { HUDE_HP_FRAC, HUDE_AP_FRAC, HUDE_TP_FRAC, HUDE_EXTRA_FRAC };
        const s32 dens[4] = { hp, sum53, sum4f_a, sum4f_b };
        for (u32 i = 0; i < 4; i++) {
            hud_s2f(ctx, f + 0x40 + 0x10 * i, (s32)rd(ctx, e + vals[i]), 1);
            hud_s2f(ctx, f + 0x48 + 0x10 * i, dens[i], 0);
            R_FDIVS(1, 1, 0); R_STFS(1, e + outs[i]);
        }
    }
    ctx->gpr[19] = flags;
    /* a new card: the shown values snap to the fractions */
    if ((s16)card != (s16)mem_read16(ctx, e + HUDE_CARD)) {
        R_LFS(0, e + HUDE_HP_FRAC); R_STFS(0, e + HUDE_HP_SHOWN);
        R_LFS(0, e + HUDE_AP_FRAC); R_STFS(0, e + HUDE_AP_SHOWN);
        R_LFS(0, e + HUDE_TP_FRAC); R_STFS(0, e + HUDE_TP_SHOWN);
        R_LFS(0, e + HUDE_EXTRA_FRAC); R_STFS(0, e + HUDE_EXTRA_SHOWN);
        mem_write16(ctx, e + HUDE_CARD, (u16)card);
    }
    {
    /* a changed stat starts its counter; past the ease delay the shown value eases toward it */
        static const u32 ctr[4] = { HUDE_HP_TIMER, HUDE_TP_TIMER, HUDE_AP_TIMER, HUDE_EXTRA_TIMER };
        for (u32 i = 0; i < 4; i++)
            if ((s32)rd(ctx, e + ctr[i]) > 0) mem_write32(ctx, e + ctr[i], rd(ctx, e + ctr[i]) + 1);
        /* value (+0x44..), shown (+0x34..), counter */
        static const u32 val[4] = { HUDE_HP_FRAC, HUDE_TP_FRAC, HUDE_AP_FRAC, HUDE_EXTRA_FRAC }, shown[4] = { HUDE_HP_SHOWN, HUDE_TP_SHOWN, HUDE_AP_SHOWN, HUDE_EXTRA_SHOWN },
                           cnt[4] = { HUDE_HP_TIMER, HUDE_TP_TIMER, HUDE_AP_TIMER, HUDE_EXTRA_TIMER };
        for (u32 i = 0; i < 4; i++) {
            R_LFS(1, e + val[i]); R_LFS(0, e + shown[i]);
            if (ctx->fpr[1] == ctx->fpr[0] || rd(ctx, e + cnt[i]) != 0) continue;
            if (i == 0 && ctx->fpr[1] < ctx->fpr[0]) guest_call(ctx, PSO3_Object_Set74FromGlobalFloat, e);
            mem_write32(ctx, e + cnt[i], 1);
        }
        for (u32 i = 0; i < 3; i++)
            if ((s32)rd(ctx, e + cnt[i]) >= (s32)rd(ctx, GAME_HUD_EASE_DELAY)) hud_ease(ctx, e + shown[i], e + val[i], GUEST_R2 - 0x3E2C);   /* r2-0x3E2C = 0.1 */
        hud_ease(ctx, e + HUDE_EXTRA_SHOWN, e + HUDE_EXTRA_FRAC, GUEST_R2 - 0x3E2C);   /* r2-0x3E2C = 0.1 */
    }
    /* pick the clips: set mode - the set card's; else by the HP-change sound, the near-full state and the card count */
    if (setmode) {
        if (has_set) {
            if (layout <= 1) { c_main = 0x1B5; c_frame = 0x123; }
            else { c_main = 0x165; c_frame = 0x11E; }
        }
    } else {
        if (rd(ctx, e + HUDE_HP_TIMER) == 1) hud_rand_se(ctx, f, 0x51455, GUEST_R2 - 0x3E28, 0);   /* r2-0x3E28 = 4 */
        if (rd(ctx, e + HUDE_SE_DONE) == 0 && (flags & 2)) {
            R_LFS(1, e + HUDE_HP_FRAC); R_LFS(0, e + HUDE_HP_SHOWN); R_FSUBS(1, 1, 0);
            guest_call(ctx, PSO3_fabsf);
            R_LFS(0, GUEST_R2 - 0x3E20);   /* r2-0x3E20 = 0.01 */
            if (ctx->fpr[1] < ctx->fpr[0]) {
                mem_write32(ctx, e + HUDE_SE_DONE, 1);
                hud_rand_se(ctx, f, 0x51471, GUEST_R2 - 0x3E1C, 2);   /* r2-0x3E1C = 7 */
            }
        }
        int near_full = 0;
        if (flags & 2) {
            R_LFS(1, e + HUDE_HP_FRAC); R_LFS(0, e + HUDE_HP_SHOWN); R_FSUBS(1, 1, 0);
            guest_call(ctx, PSO3_fabsf);
            R_LFS(0, GUEST_R2 - 0x3E20);   /* r2-0x3E20 = 0.01 */
            near_full = ctx->fpr[1] < ctx->fpr[0];
        }
        if (near_full) {
            if (layout <= 1) {
                c_main = n == 2 ? 0x1D9 : 0x1C8; kind2 = n == 2 ? 0x1D5 : 0x1C4;
                c_frame = 0x11B; frame_cb = 0x11C; c_name = 0x261;
            } else {
                mem_write32(ctx, f + 0x8C, 0x25D);
                c_main = n == 2 ? 0x169 : 0x167; kind2 = n == 2 ? 0x1FF : 0x193;
                c_frame = 0x11E; frame_cb = 0x11F; c_name = 0x25C;
            }
        } else if (layout <= 1) {
            c_main = n > 0 ? (s32)rd(ctx, GAME_HUD_CARD_CLIPS + 4 * (u32)n) : 0x16B;
            c_frame = 0x11B; frame_cb = 0x11C; c_name = 0x261;
        } else {
            mem_write32(ctx, f + 0x8C, 0x25D);
            c_main = 0x173; c_frame = 0x11E; frame_cb = 0x11F; c_name = 0x25C;
        }
    }
    ctx->gpr[25] = (u32)c_main; ctx->gpr[24] = (u32)c_frame; ctx->gpr[23] = (u32)c_name;
    ctx->gpr[22] = frame_cb; ctx->gpr[21] = (u32)kind2;
    hud_clip(ctx, e, e + HUDE_ID_MAIN, c_main, has_set && setmode);
    hud_clip(ctx, e + HUDE_CLIP_FRAME, e + HUDE_ID_FRAME, c_frame, 0);
    hud_clip(ctx, e + HUDE_CLIP_NAME, e + HUDE_ID_NAME, c_name, 0);
    /* tail: clear the transform rows, ease the scale, compute the edge fade from the entry position */
tail:
    R_LFS(0, GUEST_R2 - 0x3E44);   /* r2-0x3E44 = 0 */
    for (u32 i = 0; i < 4; i++) { R_STFS(0, e + HUDE_XFORM_Z + 0xC * i); R_STFS(0, e + HUDE_XFORM_Y + 0xC * i); R_STFS(0, e + HUDE_XFORM + 0xC * i); }
    if ((int8_t)mem_read8(ctx, GAME_HUD_HIGHLIGHT_INIT) == 0) {
        R_LFS(0, GUEST_R2 - 0x3E18);   /* r2-0x3E18 = 1.2 */
        mem_write8(ctx, GAME_HUD_HIGHLIGHT_INIT, 1);
        R_STFS(0, GAME_HUD_HIGHLIGHT_SCALE);
    }
    if (rd(ctx, f + 0x88) != 0) R_LFS(0, GAME_HUD_HIGHLIGHT_SCALE); else R_LFS(0, GUEST_R2 - 0x3E30);   /* r2-0x3E30 = 1 */
    R_LFS(1, e + HUDE_SCALE); R_LFS(2, GUEST_R2 - 0x3E48);   /* r2-0x3E48 = 0.5 */
    R_FSUBS(0, 0, 1); R_LFS(31, GUEST_R2 - 0x3E30);   /* r2-0x3E30 = 1 */
    R_FMADDS(0, 2, 0, 1); R_STFS(0, e + HUDE_SCALE);
    R_LFS(1, pos); R_LFS(3, e + HUDE_SPRING_POS); R_LFS(0, pos + 4);
    R_FADDS(30, 1, 3); R_FADDS(29, 0, 3);
    if (layout > 1) {
        R_LFS(0, GAME_HUD_EDGE_SPAN); R_LFS(5, GAME_HUD_EDGE_CENTRE);
        R_FMULS(4, 2, 0); R_LFS(1, GUEST_R2 - 0x3E3C);   /* r2-0x3E3C = 5 */
        R_FSUBS(2, 5, 4); R_FSUBS(3, 2, 1);
        if (ctx->fpr[30] < ctx->fpr[3]) {
            R_LFS(0, GUEST_R2 - 0x3E40); R_FSUBS(0, 2, 0); R_FSUBS(0, 0, 1);   /* r2-0x3E40 = 120 */
            if (ctx->fpr[30] < ctx->fpr[0]) R_LFS(31, GUEST_R2 - 0x3E44);   /* r2-0x3E44 = 0 */
            else { R_FSUBS(1, 30, 0); R_FSUBS(0, 3, 0); R_FDIVS(31, 1, 0); }
        }
        R_FADDS(2, 5, 4); R_LFS(1, GUEST_R2 - 0x3E3C); R_FADDS(3, 1, 2);   /* r2-0x3E3C = 5 */
        if (ctx->fpr[30] > ctx->fpr[3]) {
            R_LFS(0, GUEST_R2 - 0x3E40); R_FADDS(0, 0, 2); R_FADDS(0, 1, 0);   /* r2-0x3E40 = 120 */
            if (ctx->fpr[30] > ctx->fpr[0]) R_LFS(31, GUEST_R2 - 0x3E44);   /* r2-0x3E44 = 0 */
            else { R_FSUBS(1, 30, 3); R_LFS(2, GUEST_R2 - 0x3E30); R_FSUBS(0, 0, 3); R_FDIVS(0, 1, 0); R_FSUBS(31, 2, 0); }   /* r2-0x3E30 = 1 */
        }
    }
    R_STFS(31, e + HUDE_EDGE_FADE);
    /* the frame clip: the card ids (or the set card's) */
    if (rd(ctx, e + HUDE_CLIP_FRAME) != 0) {
        guest_call(ctx, PSO3_AeAnim_ResetChannelFrames, rd(ctx, e + HUDE_CLIP_FRAME));
        if (setmode) {
            if (has_set) guest_call(ctx, PSO3_LayoutElem_SetDrawCallback_Thunk13, rd(ctx, e + HUDE_CLIP_FRAME), ctx->gpr[22], e + HUDE_CARD_IDS + 2 * (u32)n, 3);
        } else if (n > 0) guest_call(ctx, PSO3_LayoutElem_SetDrawCallback_Thunk13, rd(ctx, e + HUDE_CLIP_FRAME), ctx->gpr[22], e + HUDE_CARD_IDS, 3);
        hud_place(ctx, e, e + HUDE_CLIP_FRAME, rd(ctx, e), f + 0x30, pos);
    }
    /* the name clip: the owner's name */
    if (rd(ctx, e + HUDE_CLIP_NAME) != 0) {
        guest_call(ctx, PSO3_AeAnim_ResetChannelFrames, rd(ctx, e + HUDE_CLIP_NAME));
        if (!setmode && n > 0) {
            const u32 owner = (u32)(s32)(s16)guest_call(ctx, PSO3_CardHandle_GetSlotOwner, (u32)(s32)(s16)mem_read16(ctx, e + HUDE_CARD_IDS));
            const u32 pl = guest_call(ctx, PSO3_Battle_GetParticipatingPlayerObj, owner);
            guest_call(ctx, PSO3_LayoutElem_SetTextByIndex, rd(ctx, e + HUDE_CLIP_NAME), rd(ctx, f + 0x8C), pl);
        }
        hud_place(ctx, e, e + HUDE_CLIP_NAME, rd(ctx, e + HUDE_CLIP_NAME), f + 0x20, pos);
    }
    /* the main clip */
    if (rd(ctx, e) != 0) {
        guest_call(ctx, PSO3_AeAnim_ResetChannelFrames, rd(ctx, e));
        s32 last = -1;
        if (setmode) {
            if (has_set) guest_call(ctx, PSO3_LayoutElem_SetDrawCallback_Thunk3, rd(ctx, e), 0x23B, set_id, 0);
        } else {
            const s32 k2 = (s32)ctx->gpr[21];
            if (k2 >= 0) guest_call(ctx, PSO3_LayoutElem_SetKind2, rd(ctx, e), (u32)k2, 0x132);
            for (s32 k = 0; k < n; k++) {
                if (k2 >= 0 && k == n - 1) continue;
                last = 0x235 + 2 * k;
                guest_call(ctx, PSO3_LayoutElem_SetDrawCallback_Thunk3, rd(ctx, e), (u32)last,
                           (u32)(s32)(s16)mem_read16(ctx, e + HUDE_CARD_IDS + 2 * k), 0);
            }
            if ((s32)rd(ctx, e + HUDE_HP_TIMER) >= 0) {
                guest_call(ctx, PSO3_LayoutElem_SetTextByIndex, rd(ctx, e), 0x223, 0x86);
                guest_call(ctx, PSO3_LayoutElem_SetTextByIndex, rd(ctx, e), 0x21F, 0x82);
                guest_call(ctx, PSO3_LayoutElem_SetTextByIndex, rd(ctx, e), 0x220, 0x83);
                R_LFS(1, e + HUDE_HP_SHOWN);
                guest_call(ctx, PSO3_LayoutElem_SetDrawCallback_Thunk15, rd(ctx, e), 0x221, 0xE0);
                guest_call(ctx, PSO3_LayoutElem_SetDrawCallback_Thunk, rd(ctx, e), 0x222, 0xD0, rd(ctx, e + HUDE_HP_RAW), 0);
            }
            if ((s32)rd(ctx, e + HUDE_AP_TIMER) >= 1 && !(ctx->gpr[19] & 2)) hud_stat(ctx, e, 0x91, e + HUDE_AP_SHOWN, rd(ctx, e + HUDE_AP_RAW));
            if ((s32)rd(ctx, e + HUDE_TP_TIMER) >= 1 && !(ctx->gpr[19] & 2)) hud_stat(ctx, e, 0x84, e + HUDE_TP_SHOWN, rd(ctx, e + HUDE_TP_RAW));
        }
        ctx->gpr[16] = (u32)last;
        R_FMR(1, 30); R_FMR(2, 29);
        guest_call(ctx, PSO3_CardObj_SetXY18, rd(ctx, e));
        R_LFS(1, pos + 8); R_LFS(0, GUEST_R2 - 0x3E14); R_FSUBS(1, 1, 0);   /* r2-0x3E14 = 0.0001 */
        guest_call(ctx, PSO3_Ae_SetF20, rd(ctx, e));
        R_LFS(0, e + HUDE_SCALE); R_FMULS(1, 27, 0); R_FMULS(2, 28, 0);
        guest_call(ctx, PSO3_CardObj_SetScale28, rd(ctx, e));
        if (last >= 0) guest_call(ctx, PSO3_TAeLayer_DrawTransformed, rd(ctx, e), (u32)last, e + HUDE_XFORM);
        R_LFS(0, GUEST_R2 - 0x3E30);   /* r2-0x3E30 = 1 */
        R_STFS(0, f + 0x10); R_STFS(0, f + 0x14); R_STFS(0, f + 0x18); R_STFS(0, f + 0x1C);
        if (rd(ctx, f + 0x84) == 0 && rd(ctx, f + 0xC) != 0) {
            R_LFS(0, GUEST_R2 - 0x3E0C); R_LFS(1, GUEST_R2 - 0x3E10);   /* r2-0x3E0C = 0.7, r2-0x3E10 = 0.9 */
            R_STFS(0, f + 0x14); R_STFS(1, f + 0x10); R_STFS(0, f + 0x18); R_STFS(0, f + 0x1C);
        }
        R_LFS(0, e + HUDE_ALPHA); R_LFS(1, f + 0x10);
        R_FMULS(0, 31, 0); R_FMULS(0, 1, 0); R_STFS(0, f + 0x10);
        guest_call(ctx, PSO3_AeObj_UpdateParticleCtrl34, rd(ctx, e), f + 0x10);
        const u32 o = rd(ctx, e);
        ctx->gpr[12] = rd(ctx, rd(ctx, o) + AEVT_UPDATE);
        guest_call(ctx, ctx->gpr[12], o);
    }
    /* the bounce spring */
    R_LFS(2, e + HUDE_SPRING_POS); R_LFS(1, e + HUDE_SPRING_VEL); R_LFS(0, GAME_HUD_SPRING_DAMP);
    R_FNEG(3, 2); R_LFS(2, GAME_HUD_SPRING_K);
    R_FMULS(0, 1, 0); R_FMADDS(0, 3, 2, 0); R_STFS(0, e + HUDE_SPRING_VEL);
    R_LFS(1, e + HUDE_SPRING_POS); R_LFS(0, e + HUDE_SPRING_VEL); R_FADDS(0, 1, 0); R_STFS(0, e + HUDE_SPRING_POS);
    for (u32 i = 0; i < 5; i++) { ctx->ps1[27 + i] = g_f32(ctx, f + 0xE0 + 0x10 * i + 0xC); ctx->fpr[27 + i] = sv[i]; }
    lmw(ctx, 14, s);
    port_frame_leave(ctx, 0x130);
}

/* the HUD list of set cards: entries 0x15C apart with the card at +0x58 and its set card at +0xF0; the row (a TCAeLayBattle0)
 * scrolls in x / y */
#define HUDLIST_STRIDE 0x15C
enum { HUDLIST_CARD = 0x58, HUDLIST_SET = 0xF0, HUDROW_SCROLL_X = 0x13C, HUDROW_SCROLL_Y = 0x140 };

/* PSO3_BattleHud_LayoutSetCardRow(row, bctx, list, n, hidden) (original: 0x80263B10): the HUD row of
 * set cards (at most 0x24; `list` entries 0x15C apart: card +0x58, set card +0xF0). A count change
 * releases the row (TCAeLayBattle0_ReleaseAll) and makes the missing entries (0xB0 bytes,
 * AiPlan_Reset_Thunk) - a normal one (+0) and a set-mode one (+0x90) per card. Any card with flag 1 dims
 * the row; the last one with flag 0x10 (or the first with 0x10 and 0x4000) is the focus. The row is laid
 * out in two lines (GAME_HUD_EDGE_SPAN / GAME_HUD_ROW_STEP_Y apart) centred on GAME_HUD_EDGE_CENTRE /
 * GAME_HUD_ROW_CENTRE_Y; its scroll (+0x13C, +0x140 back to 0) eases (r2-0x3E38) to keep the focus - or
 * the row's start - in view. Each card's two entries are then drawn (BattleHud_DrawSetCardEntry, depth
 * r2-0x3E34, scale 1, the row size as its layout) */
void port_BattleHud_LayoutSetCardRow(CPUState* ctx) {
    const u32 row = ctx->gpr[3], bctx = ctx->gpr[4], list = ctx->gpr[5];
    s32 n = (s32)ctx->gpr[6];
    const u32 hidden = ctx->gpr[7];
    const u32 f = port_frame_enter(ctx, 0xB0);
    f64 sv[4];
    for (u32 i = 0; i < 4; i++) { port_save_fpr(ctx, f + 0x70 + 0x10 * i, 28 + i); sv[i] = ctx->fpr[28 + i]; }
    u32 s[11];
    stmw(ctx, f + 0x44, 21, s);
    ctx->gpr[28] = row; ctx->gpr[29] = bctx; ctx->gpr[30] = list; ctx->gpr[31] = hidden;
    u32 dim = 0;
    s32 focus_card = -1, focus = -1;
    if (n >= 0x24) n = 0x24;   /* at most 0x24 cards */
    /* a changed count: release the row, make the missing entries (a normal and a set-mode one per card) */
    if ((s32)rd(ctx, row + LAYBATTLE_COUNT) != n) {
        guest_call(ctx, PSO3_TCAeLayBattle0_ReleaseAll, row);
        for (s32 i = 0; i < n; i++) {
            for (u32 k = 0; k < 2; k++) {
                const u32 slot = row + 4 * (u32)i + LAYBATTLE_LIST_B * k;
                if (rd(ctx, slot) != 0) continue;
                u32 m = guest_call(ctx, PSO3_SysAlloc, 0xB0);
                if (m) m = guest_call(ctx, PSO3_AiPlan_Reset_Thunk, m);
                mem_write32(ctx, slot, m);
            }
        }
        mem_write32(ctx, row + LAYBATTLE_COUNT, (u32)n);
    }
    if ((s32)rd(ctx, row + LAYBATTLE_COUNT) <= 0) goto out;
    /* dim the row when a card has flag 1; the focus is the last card with flag 0x10 (or the first with 0x4000) */
    for (s32 i = 0; i < (s32)rd(ctx, row + LAYBATTLE_COUNT); i++) {
        const u32 at = list + HUDLIST_CARD + HUDLIST_STRIDE * (u32)i;
        const u32 se = guest_call(ctx, PSO3_BattleCtx_GetSlotEntry5910, bctx, (u32)(s32)(s16)mem_read16(ctx, at));
        if (se && (rd(ctx, guest_call(ctx, PSO3_CardSlot_GetSubD8, se) + CREC_FLAGS) & 1)) dim = 1;
        if (se && (rd(ctx, guest_call(ctx, PSO3_CardSlot_GetSubD8, se) + CREC_FLAGS) & 0x10)) {
            focus_card = (s16)mem_read16(ctx, at); focus = i; dim = 1;
            if (rd(ctx, guest_call(ctx, PSO3_CardSlot_GetSubD8, se) + CREC_FLAGS) & 0x4000) break;
        }
    }
    ctx->gpr[26] = dim; ctx->gpr[25] = (u32)focus_card; ctx->gpr[24] = (u32)focus;
    {
    /* lay the row out in two lines and ease its scroll to keep the focus in view */
        const s32 cnt = (s32)rd(ctx, row + LAYBATTLE_COUNT);
        if (cnt > 1) {
            const s32 h = port_div(port_div(cnt + 1, 2) - 1, 2);
            R_LFS(0, GAME_HUD_ROW_STEP_Y); R_LFS(5, GAME_HUD_EDGE_SPAN);
            R_FNEG(3, 0); R_FNEG(2, 5);
            R_LFS(6, GAME_HUD_EDGE_CENTRE);
            row_s2f(ctx, f + 0x20, h);
            R_LFS(4, GUEST_R2 - 0x3E48); R_LFS(1, GAME_HUD_ROW_CENTRE_Y);   /* r2-0x3E48 = 0.5 */
            R_FMADDS(30, 4, 3, 1);
            R_FMADDS(0, 2, 0, 6);
            ctx->fpr[31] = fnmsubs_x(ctx, ctx->fpr[4], ctx->fpr[5], ctx->fpr[0]);
            if (cnt == 2) R_FMR(31, 6);
        } else {
            R_LFS(30, GUEST_R2 - 0x3E44); R_FMR(31, 30);   /* r2-0x3E44 = 0 */
        }
        R_LFS(10, GUEST_R2 - 0x3E44);   /* r2-0x3E44 = 0 */
        if (focus_card != -1 && focus >= 0) {
            row_s2f(ctx, f + 0x20, port_div(focus, 2));
            R_LFS(6, GAME_HUD_EDGE_SPAN);
            R_FMADDS(5, 6, 0, 31);
            row_scroll(ctx, f, 5);
        } else if (cnt > 1) row_scroll(ctx, f, 31);
    }
    R_LFS(3, row + HUDROW_SCROLL_X); R_LFS(2, GUEST_R2 - 0x3E38);   /* r2-0x3E38 = 0.3 */
    R_FSUBS(1, 10, 3); R_FMADDS(1, 2, 1, 3); R_STFS(1, row + HUDROW_SCROLL_X);
    R_LFS(0, GUEST_R2 - 0x3E44); R_LFS(1, row + HUDROW_SCROLL_Y);   /* r2-0x3E44 = 0 */
    R_FSUBS(0, 0, 1); R_FMADDS(0, 2, 0, 1); R_STFS(0, row + HUDROW_SCROLL_Y);
    R_LFS(1, row + HUDROW_SCROLL_X); R_LFS(0, row + HUDROW_SCROLL_Y);
    R_FADDS(31, 31, 1); R_FADDS(30, 30, 0);
    /* draw each card's two entries (normal, set mode) */
    R_LFS(29, GUEST_R2 - 0x3E34);   /* r2-0x3E34 = 0.99 */
    ctx->fpr[28] = lfd_at(ctx, GAME_MAGIC_S32_O);
    for (s32 i = 0; i < (s32)rd(ctx, row + LAYBATTLE_COUNT); i++) {
        ctx->gpr[23] = (u32)i;
        R_STFS(29, f + 0x18);
        const f64 col = row_s2f(ctx, f + 0x38, port_div(i, 2));
        const f64 line = row_s2f(ctx, f + 0x30, i % 2);
        ctx->fpr[2] = col; ctx->fpr[0] = line;
        R_LFS(3, GAME_HUD_EDGE_SPAN); R_LFS(1, GAME_HUD_ROW_STEP_Y);
        R_FMADDS(2, 3, 2, 31); R_FMADDS(0, 1, 0, 30);
        R_STFS(2, f + 0x10); R_STFS(0, f + 0x14);
        const u32 at = list + HUDLIST_STRIDE * (u32)i;
        for (u32 k = 0; k < 2; k++) {
            const u32 e = rd(ctx, row + 4 * (u32)i + LAYBATTLE_LIST_B * k);
            if (e == 0) continue;
            mem_write32(ctx, f + 8, rd(ctx, row + LAYBATTLE_COUNT));
            R_LFS(1, GUEST_R2 - 0x3E30); R_FMR(2, 1);   /* r2-0x3E30 = 1 */
            guest_call(ctx, PSO3_BattleHud_DrawSetCardEntry, e, bctx, f + 0x10,
                       (u32)(s32)(s16)mem_read16(ctx, at + HUDLIST_CARD), (u32)(s32)(s16)mem_read16(ctx, at + HUDLIST_SET),
                       dim, k, hidden);
        }
    }
out:
    for (u32 i = 0; i < 4; i++) { ctx->ps1[28 + i] = g_f32(ctx, f + 0x70 + 0x10 * i + 0xC); ctx->fpr[28 + i] = sv[i]; }
    lmw(ctx, 21, s);
    port_frame_leave(ctx, 0xB0);
}

/* TCAeLayDiceCharge fields (on top of the FRM_ ones): the clip, the shown dice / gauge per team (two words each), the targets,
 * the team (and the viewed team), the moving flag and its timer */
enum { DCH_CLIP = 0xD8, DCH_DICE = 0xDC, DCH_GAUGE = 0xE4, DCH_TARGET_DICE = 0xEC, DCH_TARGET_GAUGE = 0xF4, DCH_VIEW_TEAM = 0xFC,
       DCH_TEAM = 0x100, DCH_MOVING = 0x104, DCH_TIMER = 0x108, DCH_HIDDEN = 0x2A };

/* PSO3_TCAeLayDiceCharge_Update(d) (original: 0x802BCCA0): the frame update (TCAeFrm_Update); nothing
 * more while the frame item's animation is idle and every player is idle (TCMapFolder). Per team (0 / 1)
 * the dice charge (Battle_GetPlayerField195c) of the frame item's player (TObject_CallVf12) becomes a
 * gauge: (charge mod 12 x the team's span - GAME_DICE_CHARGE_LIMITS, s8 high / low) / that span x
 * r2-0x3740, with the dice count (Battle_GetPlayerField1964); no player - zeros, team -1. Targets go to
 * +0xEC / +0xF4, the team (Battle_GetPlayerTeam, or GAME_DICE_VIEW_TEAM while the map folder's +0x3120
 * is set) to +0xFC / +0x100; the layout (+0x90) shows the team's shown values (UpdateGauge). The shown
 * values (dice +0xDC, gauge +0xE4) of the player's team catch up: at rest (+0x104 clear, both reached)
 * the timer (+0x108) is r2-0x3730 and the tint (+0x58) is -1 when hidden (+0x2A zero, or the card's
 * flag 0x2000), else 0xFFFFFF; otherwise the timer counts up to r2-0x373C (at r2-0x3738 per tick unless
 * the animation is busy) - passing it with a new dice count plays clip 0x32 (+0xD8, timer r2-0x3734) -
 * then the gauge steps toward its target (sound 0x51460 up), then the dice (0x51461 up); the tint
 * follows the animation. The other team takes its targets at once; +0x54 copies the tint while moving;
 * the clip is deleted when done */
void port_TCAeLayDiceCharge_Update(CPUState* ctx) {
    const u32 d = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x90);
    f64 sv[2];
    for (u32 i = 0; i < 2; i++) { port_save_fpr(ctx, f + 0x70 + 0x10 * i, 30 + i); sv[i] = ctx->fpr[30 + i]; }
    u32 s[10];
    stmw(ctx, f + 0x48, 22, s);
    ctx->gpr[25] = d;
    /* the frame step; nothing more while the animation is idle and every player is idle */
    guest_call(ctx, PSO3_TCAeFrm_Update, d);
    if (guest_call(ctx, PSO3_AnimCtl_IsPlaying, guest_call(ctx, PSO3_Obj_GetSub20, guest_call(ctx, PSO3_TCFrameItem_Get_20, d)), 0xFFFFFFFFu) == 0 &&
        guest_call(ctx, PSO3_TCMapFolder_AreAllPlayersIdleViaThunk, guest_call(ctx, PSO3_Obj_GetWord0, guest_call(ctx, PSO3_TCFrameItem_Get_20, d))) != 0)
        goto out;
    {
        const s32 lo = (int8_t)mem_read8(ctx, GAME_DICE_CHARGE_LIMITS + 4);
        const s32 hi = (int8_t)mem_read8(ctx, GAME_DICE_CHARGE_LIMITS);
        mem_write32(ctx, f + 8, (u32)lo); mem_write32(ctx, f + 0xC, (u32)(hi - lo));
    }
    /* the player's dice count and charge gauge per team (two teams) */
    const u32 pl = guest_call(ctx, PSO3_TObject_CallVf12, guest_call(ctx, PSO3_TCFrameItem_Get_20, d), 0xFFFFFFFFu);
    ctx->gpr[28] = pl;
    s32 team;
    if (pl) {
        team = (s32)guest_call(ctx, PSO3_Battle_GetPlayerTeam, pl, 0xFFFFFFFFu);
        if (guest_call(ctx, PSO3_Obj_GetSub20, guest_call(ctx, PSO3_TCFrameItem_Get_20, d)) != 0 &&
            rd(ctx, guest_call(ctx, PSO3_Obj_GetSub20, guest_call(ctx, PSO3_TCFrameItem_Get_20, d)) + 0x3120) != 0)
            team = (int8_t)mem_read8(ctx, GAME_DICE_VIEW_TEAM);
        R_LFS(31, GUEST_R2 - 0x3740);   /* r2-0x3740 = 40 */
        ctx->fpr[30] = lfd_at(ctx, GAME_MAGIC_S32_P);
        for (u32 i = 0; i < 2; i++) {
            const s32 m = (s32)rd(ctx, f + 8 + 4 * i) * 0xC;
            mem_write32(ctx, f + 0x10 + 4 * i, (u32)m);
            const s32 v = (s32)guest_call(ctx, PSO3_Battle_GetPlayerField195c, pl, i);
            mem_write32(ctx, f + 0x18 + 4 * i, (u32)(v - port_div(v, m) * m));
            mem_write32(ctx, f + 0x30, 0x43300000u); mem_write32(ctx, f + 0x34, (u32)m ^ 0x80000000u);
            mem_write32(ctx, f + 0x28, 0x43300000u); mem_write32(ctx, f + 0x2C, rd(ctx, f + 0x18 + 4 * i) ^ 0x80000000u);
            ctx->fpr[0] = lfd_at(ctx, f + 0x30); R_FSUBS(0, 0, 30);
            ctx->fpr[1] = lfd_at(ctx, f + 0x28); R_FSUBS(1, 1, 30);
            R_FDIVS(0, 1, 0); R_FMULS(0, 0, 31);
            mem_write32(ctx, f + 0x18 + 4 * i, fctiwz_to(ctx, 0, f + 0x38));
            mem_write32(ctx, f + 0x20 + 4 * i, guest_call(ctx, PSO3_Battle_GetPlayerField1964, pl, i));
        }
    } else {
        team = -1;
        for (u32 i = 0; i < 2; i++) { mem_write32(ctx, f + 0x20 + 4 * i, 0); mem_write32(ctx, f + 0x18 + 4 * i, 0); }
    }
    /* targets and team into the frame; the layout shows the team's shown values */
    ctx->gpr[27] = (u32)team;
    for (u32 i = 0; i < 2; i++) {
        mem_write32(ctx, d + DCH_TARGET_DICE + 4 * i, rd(ctx, f + 0x20 + 4 * i));
        mem_write32(ctx, d + DCH_TARGET_GAUGE + 4 * i, rd(ctx, f + 0x18 + 4 * i));
    }
    mem_write32(ctx, d + DCH_TEAM, (u32)team); mem_write32(ctx, d + DCH_VIEW_TEAM, (u32)team);
    if (rd(ctx, d + FRM_AE_OBJ) != 0 && pl != 0) {
        const u32 k = rd(ctx, d + DCH_VIEW_TEAM);
        guest_call(ctx, PSO3_TCAeLayDiceCharge_UpdateGauge, rd(ctx, d + FRM_AE_OBJ), k, rd(ctx, d + DCH_GAUGE + 4 * k), rd(ctx, d + DCH_DICE + 4 * k));
    }
    {
        /* the player's team (team -1 reads the slots below, as the original does) */
    /* the player's team: at rest the timer is 0 and the tint follows hidden; else the shown gauge / dice step toward the targets */
        const u32 t4 = (u32)(team * 4);
        const u32 p = d + t4;
        const s32 dice = (s32)rd(ctx, f + 0x20 + t4), gauge = (s32)rd(ctx, f + 0x18 + t4);
        if (rd(ctx, d + DCH_MOVING) == 0 && (s32)rd(ctx, p + DCH_DICE) == dice && (s32)rd(ctx, p + DCH_GAUGE) == gauge) {
            mem_write32(ctx, p + DCH_DICE, (u32)dice);
            R_LFS(0, GUEST_R2 - 0x3730);   /* r2-0x3730 = 0 */
            mem_write32(ctx, p + DCH_GAUGE, (u32)gauge);
            R_STFS(0, d + DCH_TIMER);
            int hide = (s16)mem_read16(ctx, d + DCH_HIDDEN) == 0;
            if (!hide && pl) {
                const s32 seat = (s16)guest_call(ctx, PSO3_Card_GetSeatIndex, pl);
                hide = (guest_call(ctx, PSO3_GetU32At5de4Indexed, guest_call(ctx, PSO3_TCFrameItem_Get_20, d), (u32)seat) & 0x2000) != 0;
            }
            mem_write32(ctx, d + FRM_COLOR_BASE, hide ? 0xFFFFFFFFu : 0xFFFFFF);
        } else {
            mem_write32(ctx, d + DCH_MOVING, 1);
            R_LFS(0, GUEST_R2 - 0x373C); R_LFS(1, d + DCH_TIMER);   /* r2-0x373C = 0.98 */
            if (ctx->fpr[1] < ctx->fpr[0] || ctx->fpr[1] == ctx->fpr[0]) {
                if (!dc_anim_busy(ctx, d)) { R_LFS(1, d + DCH_TIMER); R_LFS(0, GUEST_R2 - 0x3738); R_FADDS(0, 1, 0); R_STFS(0, d + DCH_TIMER); }   /* r2-0x3738 = 0.01666667 */
                R_LFS(1, d + DCH_TIMER); R_LFS(0, GUEST_R2 - 0x373C);   /* r2-0x373C = 0.98 */
                if (ctx->fpr[1] > ctx->fpr[0] && (s32)rd(ctx, p + DCH_DICE) != (s32)rd(ctx, f + 0x20 + t4)) {
                    R_LFS(0, GUEST_R2 - 0x3734); R_STFS(0, d + DCH_TIMER);   /* r2-0x3734 = 1 */
                    const u32 res = guest_call(ctx, PSO3_BattleRes_GetLazy, 0xC, 1);
                    ctx->gpr[22] = res;
                    if (res) {
                        u32 m = guest_call(ctx, PSO3_SysAlloc, 0x88);
                        if (m) m = guest_call(ctx, PSO3_TAeAnimClipPlayer_Ctor2, m, res, 0x32, 0, 1);
                        mem_write32(ctx, d + DCH_CLIP, m);
                    }
                }
            } else {
                const s32 g = (s32)rd(ctx, f + 0x18 + t4), cur = (s32)rd(ctx, p + DCH_GAUGE);
                if (cur < g) {
                    const u32 key = guest_call(ctx, PSO3_Object_Get66dc, guest_call(ctx, PSO3_TCFrameItem_Get_20, d));
                    guest_call(ctx, PSO3_SE_PlayKeyed, 0x51460, key, 0, 0, 0);
                    mem_write32(ctx, p + DCH_GAUGE, rd(ctx, p + DCH_GAUGE) + 1);
                } else if (cur > g && !((s32)rd(ctx, f + 0x20 + t4) > (s32)rd(ctx, p + DCH_DICE))) {
                    mem_write32(ctx, p + DCH_GAUGE, (u32)(cur - 1));
                } else {
                    mem_write32(ctx, p + DCH_GAUGE, (u32)g);
                    const s32 dc = (s32)rd(ctx, p + DCH_DICE), a = (s32)rd(ctx, f + 0x20 + t4);
                    if (dc < a) {
                        guest_call(ctx, PSO3_SE_Play, 0x51461, 0, 0, 0);
                        mem_write32(ctx, p + DCH_DICE, rd(ctx, p + DCH_DICE) + 1);
                    } else if (dc > a) mem_write32(ctx, p + DCH_DICE, (u32)(dc - 1));
                    else mem_write32(ctx, p + DCH_DICE, (u32)a);
                }
            }
            mem_write32(ctx, d + FRM_COLOR_BASE, dc_anim_busy(ctx, d) ? 0xFFFFFF : 0xFFFFFFFFu);
        }
    }
    /* the other team takes its targets at once */
    for (s32 i = 0; i < 2; i++) {
        if (team == i) continue;
        mem_write32(ctx, d + DCH_DICE + 4 * (u32)i, rd(ctx, f + 0x20 + 4 * (u32)i));
        mem_write32(ctx, d + DCH_GAUGE + 4 * (u32)i, rd(ctx, f + 0x18 + 4 * (u32)i));
    }
    if (rd(ctx, d + DCH_MOVING) != 0) mem_write32(ctx, d + FRM_COLOR, rd(ctx, d + FRM_COLOR_BASE));
    if (rd(ctx, d + DCH_CLIP) != 0 && (guest_call(ctx, PSO3_Ae_Get4, rd(ctx, d + DCH_CLIP)) & 0x100)) {
        const u32 o = rd(ctx, d + DCH_CLIP);
        if (o) { ctx->gpr[12] = rd(ctx, rd(ctx, o) + 8); guest_call(ctx, ctx->gpr[12], o, 1); }
        mem_write32(ctx, d + DCH_CLIP, 0);
    }
out:
    for (u32 i = 0; i < 2; i++) { ctx->ps1[30 + i] = g_f32(ctx, f + 0x70 + 0x10 * i + 0xC); ctx->fpr[30 + i] = sv[i]; }
    lmw(ctx, 22, s);
    port_frame_leave(ctx, 0x90);
}

/* TCCPlayerTexCtrl fields: state, class, three texture loaders, the class model, the owner (and its second form), saved textures */

/* PSO3_TCCPlayerTexCtrl_Update(c) (original: 0x802C9BC0): the player texture loader's state machine
 * (+0x1C; the switch table at 0x80481120 as Ghidra recovers it): 0 / 1 portrait (loader +0x24), 3 face
 * (+0x28), 5 body (+0x2C) - each skipped when its id for the class is 0x40, else loaded (2 / 4 / 6) - 7 the
 * class model (none: skipped): once the owner (+0x34, flags +0xCFC; or +0x38, flags +0x4A8) is idle
 * (flags & 0x78 clear, State_CheckFlags 0, GetGlobal5DDC) a TBinModel (0x444 bytes, kind 2) loads it into
 * +0x30 (8) until Word0_TestBit10; 9 copies the ready portrait / body / face textures into the owner
 * (clearing flag bits 4 / 1 / 2); 10 moves the portrait source's three textures to +0x3C..+0x44, replaced
 * by the model's textures (+0x430 list, 16 bytes each, +8) named in GAME_PLAYER_TEX_SLOTS[+0x20]; 11 done */
void port_TCCPlayerTexCtrl_Update(CPUState* ctx) {
    const u32 c = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x30);
    u32 s[5];
    stmw(ctx, f + 0x1C, 27, s);
    ctx->gpr[31] = c;
    /* the state machine: 0-2 portrait, 3-4 face, 5-6 body (each skipped when its texture id is 0x40), 7-8 the class model, 9 copy to the owner, 10 swap the textures, 11 done */
    switch (rd(ctx, c + PTC_STATE)) {
    case 0: case 1:
        if (guest_call(ctx, PSO3_TCCPlayerTexCtrl_GetPortraitTexIdForClass, c) == 0x40) { mem_write32(ctx, c + PTC_STATE, 3); break; }
        mem_write32(ctx, c + PTC_STATE, 2);
        /* fall through */
    case 2:
        ptc_load(ctx, c, c + PTC_PORTRAIT, PSO3_TCCPlayerTexCtrl_GetPortraitTexIdForClass, 3);
        break;
    case 3:
        if (guest_call(ctx, PSO3_TCCPlayerTexCtrl_GetFaceTexIdForClass, c) == 0x40) { mem_write32(ctx, c + PTC_STATE, 5); break; }
        mem_write32(ctx, c + PTC_STATE, 4);
        /* fall through */
    case 4:
        ptc_load(ctx, c, c + PTC_FACE, PSO3_TCCPlayerTexCtrl_GetFaceTexIdForClass, 5);
        break;
    case 5:
        if (guest_call(ctx, PSO3_TCCPlayerTexCtrl_GetBodyTexIdForClass, c) == 0x40) { mem_write32(ctx, c + PTC_STATE, 7); break; }
        mem_write32(ctx, c + PTC_STATE, 6);
        /* fall through */
    case 6:
        ptc_load(ctx, c, c + PTC_BODY, PSO3_TCCPlayerTexCtrl_GetBodyTexIdForClass, 7);
        break;
    case 7:
        if (guest_call(ctx, PSO3_TCCPlayerTexCtrl_GetModelForClass, c) == 0) { mem_write32(ctx, c + PTC_STATE, 9); break; }
        mem_write32(ctx, c + PTC_STATE, 8);
        /* fall through */
    case 8:
        if (rd(ctx, c + PTC_MODEL) == 0) {
            const u32 a = rd(ctx, c + PTC_OWNER);
            if (a == 0 && rd(ctx, c + PTC_OWNER2) == 0) break;
            const u32 fp = a ? a + FIG_HUMOR_FLAGS : rd(ctx, c + PTC_OWNER2) + PTC_OWNER2_FLAGS;
            if (rd(ctx, fp) & 0x78) break;
            const u32 busy = guest_call(ctx, PSO3_State_CheckFlags, fp);
            if (busy != 0) break;
            if (guest_call(ctx, PSO3_GetGlobal5DDC, busy) == 0) break;
            u32 m = guest_call(ctx, PSO3_SysAlloc, 0x444);
            ctx->gpr[30] = m;
            if (m) m = guest_call(ctx, PSO3_TBinModel_LoadByName, m, 2, guest_call(ctx, PSO3_TCCPlayerTexCtrl_GetModelForClass, c), 0, 0, 0, 0);
            mem_write32(ctx, c + PTC_MODEL, m);
        } else if (guest_call(ctx, PSO3_Word0_TestBit10, rd(ctx, c + PTC_MODEL)) != 0) mem_write32(ctx, c + PTC_STATE, 9);
        break;
    case 9: {
        const u32 a = rd(ctx, c + PTC_OWNER);
        if (a == 0 && rd(ctx, c + PTC_OWNER2) == 0) break;
        u32 portrait, body, face, flags;
        if (a) { portrait = a + FIG_HUMOR_TEXLIST; body = a + FIG_HUMOR_BODY; face = a + FIG_HUMOR_FACE; flags = a + FIG_HUMOR_FLAGS; }
        else {
            portrait = guest_call(ctx, PSO3_Object_GetAt490, rd(ctx, c + PTC_OWNER2));
            body = guest_call(ctx, PSO3_Object_GetAt1b8, rd(ctx, c + PTC_OWNER2));
            face = guest_call(ctx, PSO3_Object_GetAt324, rd(ctx, c + PTC_OWNER2));
            flags = rd(ctx, c + PTC_OWNER2) + PTC_OWNER2_FLAGS;
        }
        ctx->gpr[30] = portrait; ctx->gpr[29] = body; ctx->gpr[28] = face; ctx->gpr[27] = flags;
        ptc_apply(ctx, c, PSO3_TCCPlayerTexCtrl_IsPortraitTexReady, portrait, flags, 4);
        ptc_apply(ctx, c, PSO3_TCCPlayerTexCtrl_IsBodyTexReady, body, flags, 1);
        ptc_apply(ctx, c, PSO3_TCCPlayerTexCtrl_IsFaceTexReady, face, flags, 2);
        mem_write32(ctx, c + PTC_STATE, 10);
        break;
    }
    case 10: {
        if (guest_call(ctx, PSO3_TCCPlayerTexCtrl_GetModelForClass, c) == 0) { mem_write32(ctx, c + PTC_STATE, 0xB); break; }
        guest_call(ctx, PSO3_TCCPlayerTexCtrl_GetPortraitSource, c, f + 8);
        const u32 p = rd(ctx, f + 8);
        if (p == 0) break;
        const u32 e = rd(ctx, GAME_PLAYER_TEX_SLOTS + 4 * rd(ctx, c + PTC_CLASS));
        for (u32 k = 0; k < 3; k++) mem_write32(ctx, c + PTC_SAVED + 4 * k, rd(ctx, p + 4 * k));
        for (u32 k = 0; k < 3; k++) mem_write32(ctx, p + 4 * k, 0);
        for (u32 k = 0; k < 3; k++) {
            const s32 idx = (s32)rd(ctx, e + 4 + 4 * k);
            if (idx == -1) continue;
            mem_write32(ctx, p + 4 * k, rd(ctx, rd(ctx, rd(ctx, c + PTC_MODEL) + PTC_MODEL_TEX) + (u32)idx * 16 + 8));
        }
        mem_write32(ctx, c + PTC_STATE, 0xB);
        break;
    }
    default:
        break;
    }
    lmw(ctx, 27, s);
    port_frame_leave(ctx, 0x30);
}

/* ---- the win / lose banner ---- */

/* TCAeLayWinLose fields (on top of the FRM_ ones): tick, intro step, result (0 win, 3 loss) */
enum { WL_TICK = 0xD8, WL_STEP = 0xDC, WL_RESULT = 0xE0 };
/* an entry of GAME_WINLOSE_ENTRIES: sprite, two layout slots for the rank values, the badge slot, then per player (0x10 apart) the seat text and name slots */
enum { WLE_PLAYER_STRIDE = 0x10, WLE_SPRITE = 0, WLE_EXTRA = 4, WLE_RANK = 8, WLE_BADGE = 0xC, WLE_SEAT_TEXT = 0x10, WLE_NAME = 0x14 };

/* PSO3_TCAeLayWinLose_Update(w) (original: 0x8021602C): the frame update (TCAeFrm_Update). Shown once
 * the frame item's player (TObject_CallVf12) is in state 10 (virtual +0x14), its figure animation has
 * stopped and every player is idle (TCMapFolder): the result (+0xE0) is a win (0, Battle_PlayerHasFlag4
 * of its seat) or a loss (3); any player with a positive virtual +0x18 skips the intro (+0xDC 0 / 1 -> 2);
 * a tick (+0xD8, to 100) resets the 12 window presets at 2 and plays the jingle sound (0x4D7 win / 0x4D8
 * lose) at 5 and its music (GAME_WIN_BGM / GAME_LOSE_BGM) at 15; the intro steps (+0xDC) as the layout's
 * (+0x90) animation ends. The entry GAME_WINLOSE_ENTRIES[result + step] gives the sprite (+0, rebuilt with
 * flags 0x10 on change; tint -1, secondary owner off) and layout slots: the rank value / extra (+8 / +4,
 * TCAeLayWinLose_GetEntryValue of the seat's tier), the badge kind (+0xC, unless Object_Get78Bit1) and
 * for the first two present players their seat text (+0x10) and name (+0x14). Otherwise it is hidden
 * (secondary owner on, tint 0xFFFFFF; with a clear alpha the sprite resets to -1 and the step to 0) */
void port_TCAeLayWinLose_Update(CPUState* ctx) {
    const u32 w = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x30);
    u32 s[7];
    stmw(ctx, f + 0x14, 25, s);
    ctx->gpr[29] = w;
    guest_call(ctx, PSO3_TCAeFrm_Update, w);
    /* the frame item's player; shown once it is in state 10 with its animation stopped and every player idle */
    const u32 pl = guest_call(ctx, PSO3_TObject_CallVf12, guest_call(ctx, PSO3_TCFrameItem_Get_20, w), 0xFFFFFFFFu);
    ctx->gpr[31] = pl;
    guest_call(ctx, PSO3_Obj_GetSub20, guest_call(ctx, PSO3_TCFrameItem_Get_20, w));
    int show = 0;
    if (pl) {
        ctx->gpr[12] = rd(ctx, rd(ctx, pl + PLAYER_VTABLE) + VT_PHASE);
        show = guest_call(ctx, ctx->gpr[12], pl) == 10 &&
               guest_call(ctx, PSO3_TCFigure_IsAnimPlaying, guest_call(ctx, PSO3_TCFrameItem_Get_20, w)) == 0 &&
               guest_call(ctx, PSO3_TCMapFolder_AreAllPlayersIdle_Thunk,
                          guest_call(ctx, PSO3_Obj_GetWord0, guest_call(ctx, PSO3_TCFrameItem_Get_20, w))) != 0;
    }
    /* hidden: secondary owner on, tint 0xFFFFFF; with a clear alpha the sprite resets */
    if (!show) {
        guest_call(ctx, PSO3_TCAeFrm_SetSecondaryOwner, w, 1);
        mem_write32(ctx, w + FRM_COLOR_BASE, 0xFFFFFF);
        if (!(rd(ctx, w + FRM_COLOR) & 0xFF000000u) && (s32)rd(ctx, w + FRM_LAYOUT_ELEM) >= 0) {
            mem_write32(ctx, w + FRM_LAYOUT_ELEM, 0xFFFFFFFFu);
            guest_call(ctx, PSO3_TCAeFrm_RebuildSprite, w, 0x10);
            mem_write32(ctx, w + WL_STEP, 0);
        }
        goto out;
    }
    {
    /* any player with a positive virtual +0x18 skips the intro */
        int any = 0;
        for (u32 i = 0; i < 4 && !any; i++) {
            ctx->gpr[30] = i;
            const u32 o = guest_call(ctx, PSO3_Battle_GetPlayerObj, i);
            if (!o) continue;
            ctx->gpr[12] = rd(ctx, rd(ctx, o + PLAYER_VTABLE) + 0x18);
            if ((s32)guest_call(ctx, ctx->gpr[12], o) >= 1) any = 1;
        }
        const u32 step = rd(ctx, w + WL_STEP);
        if (any && (step == 0 || step == 1)) mem_write32(ctx, w + WL_STEP, 2);
    }
    /* the result: win (0) when the seat has flag 4, else loss (3) */
    mem_write32(ctx, w + WL_RESULT,
                guest_call(ctx, PSO3_Battle_PlayerHasFlag4, (u32)(s32)(s16)guest_call(ctx, PSO3_Card_GetSeatIndex, pl)) ? 0 : 3);
    /* the tick: window presets at 2, the jingle at 5, the music at 15 */
    if ((s32)rd(ctx, w + WL_TICK) < 100) {
        mem_write32(ctx, w + WL_TICK, rd(ctx, w + WL_TICK) + 1);
        if (rd(ctx, w + WL_TICK) == 2)
            for (u32 k = 0; k < 0xC; k++) guest_call(ctx, PSO3_Window_ApplyPreset8045af18, k);
        const u32 res = rd(ctx, w + WL_RESULT);
        if (res == 3 || res == 0) {
            if (rd(ctx, w + WL_TICK) == 5) guest_call(ctx, PSO3_SE_Play, res == 3 ? 0x4D8 : 0x4D7, 0, 0, 0);
            if (rd(ctx, w + WL_TICK) == 0xF) guest_call(ctx, PSO3_BGM_PlayFile, res == 3 ? GAME_LOSE_BGM : GAME_WIN_BGM);
        }
    }
    {
        const u32 step = rd(ctx, w + WL_STEP);
        if ((step == 0 || step == 1) && rd(ctx, w + FRM_AE_OBJ) != 0 && (guest_call(ctx, PSO3_Ae_Get4, rd(ctx, w + FRM_AE_OBJ)) & 0x100))
            mem_write32(ctx, w + WL_STEP, rd(ctx, w + WL_STEP) + 1);
    }
    {
    /* the entry for result + step: sprite, rank values, badge, then the first two present players' seat text and name */
        const u32 ent = rd(ctx, GAME_WINLOSE_ENTRIES + 4 * (rd(ctx, w + WL_RESULT) + rd(ctx, w + WL_STEP)));
        const u32 sprite = rd(ctx, ent);
        ctx->gpr[30] = ent; ctx->gpr[28] = sprite;
        guest_call(ctx, PSO3_TCAeFrm_SetSecondaryOwner, w, 0);
        mem_write32(ctx, w + FRM_COLOR_BASE, 0xFFFFFFFFu);
        if (rd(ctx, w + FRM_LAYOUT_ELEM) != sprite) {
            mem_write32(ctx, w + FRM_LAYOUT_ELEM, sprite);
            guest_call(ctx, PSO3_TCAeFrm_RebuildSprite, w, 0x10);
        }
        if (rd(ctx, w + FRM_AE_OBJ) == 0) goto out;
        const u32 tier = guest_call(ctx, PSO3_Rank_ComputeTierFromValue, 0xFFFFFFFFu,
                                    (u32)(s32)(s16)guest_call(ctx, PSO3_Card_GetSeatIndex, pl),
                                    0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu);
        ctx->gpr[27] = tier;
        if (guest_call(ctx, PSO3_TCAeLayWinLose_GetEntryValue, tier, f + 0xC, f + 8) != 0) {
            if ((s32)rd(ctx, ent + WLE_RANK) >= 0 && (s32)rd(ctx, f + 0xC) >= 0)
                guest_call(ctx, PSO3_LayoutElem_SetTextByIndex, rd(ctx, w + FRM_AE_OBJ), rd(ctx, ent + WLE_RANK), rd(ctx, f + 0xC));
            if ((s32)rd(ctx, ent + WLE_EXTRA) >= 0 && (s32)rd(ctx, f + 8) >= 0)
                guest_call(ctx, PSO3_LayoutElem_SetTextByIndex, rd(ctx, w + FRM_AE_OBJ), rd(ctx, ent + WLE_EXTRA), rd(ctx, f + 8));
        }
        if ((s32)rd(ctx, ent + WLE_BADGE) >= 0 && (pl == 0 || guest_call(ctx, PSO3_Object_Get78Bit1, pl) == 0))
            guest_call(ctx, PSO3_LayoutElem_SetKind2, rd(ctx, w + FRM_AE_OBJ), rd(ctx, ent + WLE_BADGE), 0x81);
        u32 n = 0;
        for (u32 i = 0; i < 4 && n < 2; i++) {
            ctx->gpr[26] = i;
            if (guest_call(ctx, PSO3_TObject_CallVf13, guest_call(ctx, PSO3_TCFrameItem_Get_20, w), i) == 0) continue;
            const u32 e = ent + WLE_PLAYER_STRIDE * n;
            if ((s32)rd(ctx, e + WLE_SEAT_TEXT) >= 0) guest_call(ctx, PSO3_LayoutElem_SetTextByIndex, rd(ctx, w + FRM_AE_OBJ), rd(ctx, e + WLE_SEAT_TEXT), i * 2);
            const u32 nm = guest_call(ctx, PSO3_Battle_GetPlayerName, i);
            if ((s32)rd(ctx, e + WLE_NAME) >= 0 && nm != 0)
                guest_call(ctx, PSO3_LayoutElem_SetDrawCallback_Thunk6, rd(ctx, w + FRM_AE_OBJ), rd(ctx, e + WLE_NAME), nm);
            guest_call(ctx, PSO3_TCAeLayWinLose_GetEntryPtr, tier);
            n++;
        }
    }
out:
    lmw(ctx, 25, s);
    port_frame_leave(ctx, 0x30);
}

/* TCAeLayTurn fields (on top of the FRM_ ones): the team's players, their count, the tick, the armed flag */
enum { TURN_PLAYERS = 0xD8, TURN_COUNT = 0xE8, TURN_TICK = 0xEC, TURN_ARMED = 0xF0 };

/* PSO3_TCAeLayTurn_Update(w) (original: 0x802B5960): the frame update (TCAeFrm_Update). While the map
 * folder (TCFrameItem_Get_20 -> Obj_GetWord0) has +0xB4 clear, its turn team (+0xF8) equals its +0xEC and
 * Object_GetA0 is clear, the players of that team (Battle_GetPlayerTeam) are gathered into +0xD8.. with
 * their count in +0xE8; a changed list (or count) with at least one player arms the banner (+0xF0 1, tick
 * +0xEC 0). Once the figure animation has stopped, every player has no SC position and Object_GetA0 is
 * clear, the tick advances; an armed banner queues rumble event 0x5A / 0xD for each listed seat not
 * present (Battle_PlayerQueryIfPresent) and, when the frame item's player is in state 3 (virtual +0x14),
 * rebuilds the sprite (flags 0x10), plays the turn sound (0x51476 for a GAME_TURN_SE_MODE of at most 1,
 * else 0x51449), fills the name slots (one player: 0x31E; two: 0x31F / 0x320), shows the banner (secondary
 * owner off, tint and alpha -1) and, while the layout animation still runs, holds the item (Object_Max67f0
 * 2). Unarmed or in another state it hides once the layout animation ends. The arm flag is then cleared */
void port_TCAeLayTurn_Update(CPUState* ctx) {
    const u32 w = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x30);
    u32 s[7];
    stmw(ctx, f + 0x14, 25, s);
    ctx->gpr[31] = w;
    guest_call(ctx, PSO3_TCAeFrm_Update, w);
    /* gather the players of the turn team; a changed list arms the banner */
    if (rd(ctx, guest_call(ctx, PSO3_Obj_GetWord0, guest_call(ctx, PSO3_TCFrameItem_Get_20, w)) + MAPF_IDLE) == 0) {
        const u32 team = rd(ctx, guest_call(ctx, PSO3_Obj_GetWord0, guest_call(ctx, PSO3_TCFrameItem_Get_20, w)) + MAPF_COMMITTED_TEAM_B);
        if (rd(ctx, guest_call(ctx, PSO3_Obj_GetWord0, guest_call(ctx, PSO3_TCFrameItem_Get_20, w)) + MAPF_COMMITTED_TEAM_A) == team &&
            guest_call(ctx, PSO3_Object_GetA0, guest_call(ctx, PSO3_Obj_GetWord0, guest_call(ctx, PSO3_TCFrameItem_Get_20, w))) == 0) {
            int changed = 0;
            s32 n = 0;
            for (u32 i = 0; i < 4; i++) {
                ctx->gpr[27] = i;
                const u32 o = guest_call(ctx, PSO3_Battle_GetPlayerObj, i);
                ctx->gpr[25] = o;
                if (!o) continue;
                const u32 t = rd(ctx, guest_call(ctx, PSO3_Obj_GetWord0, guest_call(ctx, PSO3_TCFrameItem_Get_20, w)) + MAPF_COMMITTED_TEAM_B);
                ctx->gpr[29] = t;
                if (guest_call(ctx, PSO3_Battle_GetPlayerTeam, o, 0xFFFFFFFFu) != t) continue;
                if ((s32)rd(ctx, w + TURN_COUNT) > n && rd(ctx, w + TURN_PLAYERS + 4 * n) != o) changed = 1;
                mem_write32(ctx, w + TURN_PLAYERS + 4 * n, o);
                n++;
                ctx->gpr[26] = (u32)n; ctx->gpr[30] = (u32)(4 * n);
            }
            if (n != (s32)rd(ctx, w + TURN_COUNT)) changed = 1;
            mem_write32(ctx, w + TURN_COUNT, (u32)n);
            if (changed && n > 0) {
                mem_write32(ctx, w + TURN_ARMED, 1);
                mem_write32(ctx, w + TURN_TICK, 0);
            }
        }
    }
    if (guest_call(ctx, PSO3_TCFigure_IsAnimPlaying, guest_call(ctx, PSO3_TCFrameItem_Get_20, w)) != 0 ||
        guest_call(ctx, PSO3_Battle_AllPlayersHaveNoSCPos, guest_call(ctx, PSO3_TCFrameItem_Get_20, w)) == 0 ||
        guest_call(ctx, PSO3_Object_GetA0, guest_call(ctx, PSO3_Obj_GetWord0, guest_call(ctx, PSO3_TCFrameItem_Get_20, w))) != 0)
        goto out;
    /* the figure animation has stopped: the tick advances; an armed banner queues rumble for absent seats */
    mem_write32(ctx, w + TURN_TICK, rd(ctx, w + TURN_TICK) + 1);
    if (rd(ctx, w + TURN_ARMED) != 0)
        for (s32 i = 0; i < (s32)rd(ctx, w + TURN_COUNT); i++) {
            ctx->gpr[25] = (u32)i;
            const u32 p = w + TURN_PLAYERS + 4 * i;
            if (guest_call(ctx, PSO3_Battle_PlayerQueryIfPresent, (u32)(s32)(s16)guest_call(ctx, PSO3_Card_GetSeatIndex, rd(ctx, p))) == 0)
                guest_call(ctx, PSO3_Rumble_QueueEvent13, 0x5A, 0xD, guest_call(ctx, PSO3_Card_GetSeatIndex, rd(ctx, p)));
        }
    /* in state 3 the banner is shown: sprite, turn sound, the name slots */
    int shown = 0;
    if (rd(ctx, w + TURN_ARMED) != 0) {
        const u32 pl = guest_call(ctx, PSO3_TObject_CallVf12, guest_call(ctx, PSO3_TCFrameItem_Get_20, w), 0xFFFFFFFFu);
        ctx->gpr[12] = rd(ctx, rd(ctx, pl + PLAYER_VTABLE) + VT_PHASE);
        if (guest_call(ctx, ctx->gpr[12], pl) == 3) {
            shown = 1;
            guest_call(ctx, PSO3_TCAeFrm_RebuildSprite, w, 0x10);
            guest_call(ctx, PSO3_SE_Play, (s32)(s16)mem_read16(ctx, GAME_TURN_SE_MODE) > 1 ? 0x51449 : 0x51476, 0, 0x78, 0);
            if (rd(ctx, w + FRM_AE_OBJ) != 0) {
                const s32 n = (s32)rd(ctx, w + TURN_COUNT);
                if (n == 2 || n == 1) {
                    if (n == 2) {
                        turn_name(ctx, w, 0x31F, rd(ctx, w + TURN_PLAYERS));
                        turn_name(ctx, w, 0x320, rd(ctx, w + TURN_PLAYERS + 4));
                    } else {
                        turn_name(ctx, w, 0x31E, rd(ctx, w + TURN_PLAYERS));
                    }
                    guest_call(ctx, PSO3_TCAeFrm_SetSecondaryOwner, w, 0);
                    mem_write32(ctx, w + FRM_COLOR_BASE, 0xFFFFFFFFu);
                    mem_write32(ctx, w + FRM_COLOR, rd(ctx, w + FRM_COLOR_BASE));
                }
            }
            if (rd(ctx, w + FRM_AE_OBJ) != 0 && !(guest_call(ctx, PSO3_Ae_Get4, rd(ctx, w + FRM_AE_OBJ)) & 0x100))
                guest_call(ctx, PSO3_Object_Max67f0, guest_call(ctx, PSO3_TCFrameItem_Get_20, w), 2);
        }
    }
    if (!shown && rd(ctx, w + FRM_AE_OBJ) != 0 && (guest_call(ctx, PSO3_Ae_Get4, rd(ctx, w + FRM_AE_OBJ)) & 0x100))
        guest_call(ctx, PSO3_TCAeFrm_SetSecondaryOwner, w, 1);
    mem_write32(ctx, w + TURN_ARMED, 0);
out:
    lmw(ctx, 25, s);
    port_frame_leave(ctx, 0x30);
}

/* big card frame fields: shown page, page count, flip, the card, its zoom, the wanted page */

/* PSO3_TCAeFrmBigCard_UpdateCardFlip(w) (original: 0x80213F6C): polls the shown card (virtual +0x1C into a
 * CardSlotState at f+0x1C and a forced page at f+8, -1 for none). The wanted page (+0xA0) moves down / up with
 * virtual +0x10 (0 / 1) while virtual +0x20 allows input and a card is shown, clamped to [virtual +8, page
 * count +4] (out of range wraps to the minimum), with sound 0x5143A on a change. The flip (+8) shrinks by
 * pool -0x4330 for no page, grows by GAME_BIGCARD_FLIP_IN_STEP towards pool -0x433C for page 0 or falls by
 * GAME_BIGCARD_FLIP_OUT_STEP towards pool -0x4334 otherwise; passing pool -0x4338 commits the page (+0). An
 * unchanged card (+0xC) eases the zoom (+0x10) towards pool -0x433C (pool -0x4350); a card going away first
 * shrinks the zoom (pool -0x4348) while above pool -0x432C; otherwise the card is taken (flip reset, +0xC
 * set) and the frame told (virtual +0x14: -1 for none, 0x5C for a later page, 9 for page 0). The page is
 * then drawn into the card object (virtual +0x18): CardInfoPanel_Fill, a sin(|flip| x pool -0x4324 x pool
 * -0x4328) x-scale and the zoom as its particle-control scale */
void port_TCAeFrmBigCard_UpdateCardFlip(CPUState* ctx) {
    const u32 w = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x90);
    u32 s[6];
    stmw(ctx, f + 0x78, 26, s);
    ctx->gpr[30] = w;
    mem_write32(ctx, f + 8, 0xFFFFFFFFu);
    guest_call(ctx, PSO3_CardSlotState_Init, f + 0x1C);
    if (guest_call(ctx, bc_vt(ctx, w, 0x1C), w, f + 0x1C, f + 8) == 0) guest_call(ctx, PSO3_CardSlotState_Init, f + 0x1C);
    s32 sel = (s32)rd(ctx, w + BC_WANTED_PAGE);
    int done = 0;
    const s32 old = (s32)rd(ctx, w);
    const s32 lo = (s32)guest_call(ctx, bc_vt(ctx, w, 8), w);
    s16 id = (s16)mem_read16(ctx, f + 0x24);
    ctx->gpr[29] = (u32)old; ctx->gpr[28] = (u32)lo; ctx->gpr[26] = 0;
    if (guest_call(ctx, bc_vt(ctx, w, 0x20), w) != 0 && id != -1) {
        if (guest_call(ctx, bc_vt(ctx, w, 0x10), w, 0) != 0) sel--;
        if (guest_call(ctx, bc_vt(ctx, w, 0x10), w, 1) != 0) sel++;
    }
    if (sel < lo) sel = lo;
    if (sel > (s32)rd(ctx, w + BC_PAGE_COUNT)) sel = lo;
    if ((s32)rd(ctx, w + BC_WANTED_PAGE) != sel && guest_call(ctx, bc_vt(ctx, w, 0x20), w) != 0 && id != -1)
        guest_call(ctx, PSO3_SE_Play, 0x5143A, 0, 0, 0);
    if ((s32)rd(ctx, f + 8) >= 0) sel = (s32)rd(ctx, f + 8);
    if (sel < 0) {
        R_LFS(1, w + BC_FLIP); id = -1;
        R_LFS(0, GUEST_R2 - 0x4330); R_FMULS(0, 1, 0); R_STFS(0, w + BC_FLIP);   /* r2-0x4330 = 0.9 */
    } else if (sel == 0) {
        R_LFS(2, w + BC_FLIP); R_LFS(1, GAME_BIGCARD_FLIP_IN_STEP); R_LFS(0, GUEST_R2 - 0x433C);   /* r2-0x433C = 1 */
        R_FADDS(1, 2, 1); R_STFS(1, w + BC_FLIP); R_LFS(1, w + BC_FLIP);
        if (ctx->fpr[1] > ctx->fpr[0]) R_STFS(0, w + BC_FLIP);
        R_LFS(1, w + BC_FLIP); R_LFS(0, GUEST_R2 - 0x4338);   /* r2-0x4338 = 0 */
        if (ctx->fpr[1] >= ctx->fpr[0]) done = 1;
    } else {
        R_LFS(2, w + BC_FLIP); R_LFS(1, GAME_BIGCARD_FLIP_OUT_STEP); R_LFS(0, GUEST_R2 - 0x4334);   /* r2-0x4334 = -1 */
        R_FSUBS(1, 2, 1); R_STFS(1, w + BC_FLIP); R_LFS(1, w + BC_FLIP);
        if (ctx->fpr[1] < ctx->fpr[0]) R_STFS(0, w + BC_FLIP);
        R_LFS(1, w + BC_FLIP); R_LFS(0, GUEST_R2 - 0x4338);   /* r2-0x4338 = 0 */
        if (ctx->fpr[1] <= ctx->fpr[0]) done = 1;
    }
    if (done) mem_write32(ctx, w, (u32)sel);
    const s32 now = (s32)rd(ctx, w);
    int steady;
    if (old != now && now == 0 && old >= 0) steady = 0;
    else if (old != now && now >= 0 && old == 0) steady = 0;
    else steady = id == (s16)mem_read16(ctx, w + BC_CARD);
    int shrink = 0;
    if (!steady && id == -1) {
        R_LFS(1, w + BC_ZOOM); R_LFS(0, GUEST_R2 - 0x432C);   /* r2-0x432C = 0.1 */
        shrink = ctx->fpr[1] > ctx->fpr[0];
    }
    if (steady) {
        R_LFS(2, w + BC_ZOOM); R_LFS(0, GUEST_R2 - 0x433C); R_LFS(1, GUEST_R2 - 0x4350);   /* r2-0x433C = 1, r2-0x4350 = 0.3 */
        R_FSUBS(0, 0, 2); R_FMADDS(0, 1, 0, 2); R_STFS(0, w + BC_ZOOM);
        bc_refill(ctx, w, f);
    } else if (shrink) {
        R_LFS(0, GUEST_R2 - 0x4348); R_FMULS(0, 1, 0); R_STFS(0, w + BC_ZOOM);   /* r2-0x4348 = 0.7 */
    } else {
        R_LFS(0, GUEST_R2 - 0x4338); R_STFS(0, w + BC_FLIP);   /* r2-0x4338 = 0 */
        mem_write16(ctx, w + BC_CARD, (u16)id);
        bc_refill(ctx, w, f);
        if ((s16)mem_read16(ctx, w + BC_CARD) == -1) {
            if (sel == -1) mem_write32(ctx, w, (u32)sel);
            else sel = (s32)rd(ctx, w);
            guest_call(ctx, bc_vt(ctx, w, 0x14), w, 0xFFFFFFFFu);
        } else {
            sel = (s32)rd(ctx, w);
            guest_call(ctx, bc_vt(ctx, w, 0x14), w, sel > 0 ? 0x5C : 9);
        }
    }
    if ((s32)rd(ctx, f + 8) < 0) mem_write32(ctx, w + BC_WANTED_PAGE, (u32)sel);
    const u32 o = guest_call(ctx, bc_vt(ctx, w, 0x18), w);
    ctx->gpr[26] = o;
    if (o) {
        guest_call(ctx, PSO3_AeAnim_ResetChannelFrames, o);
        const s32 c = (s32)rd(ctx, w);
        guest_call(ctx, PSO3_CardInfoPanel_Fill, w + BC_SLOT_STATE, o, 0, c < 0 ? 0 : (u32)c);
        R_LFS(1, w + BC_FLIP);
        guest_call(ctx, PSO3_fabsf);
        R_LFS(2, GUEST_R2 - 0x4324); R_LFS(0, GUEST_R2 - 0x4328);   /* r2-0x4324 = 90, r2-0x4328 = 182.0444 = 65536/360 */
        R_FMULS(1, 2, 1); R_FMULS(0, 0, 1);
        guest_call(ctx, PSO3_Nj_Sin, fctiwz_to(ctx, 0, f + 0x68));
        R_LFS(2, GUEST_R2 - 0x433C);   /* r2-0x433C = 1 */
        guest_call(ctx, PSO3_CardObj_SetScale28, o);
        R_LFS(1, w + BC_ZOOM); R_LFS(0, GUEST_R2 - 0x433C);   /* r2-0x433C = 1 */
        R_STFS(1, f + 0xC); R_STFS(0, f + 0x10); R_STFS(0, f + 0x14); R_STFS(0, f + 0x18);
        guest_call(ctx, PSO3_AeObj_UpdateParticleCtrl34, o, f + 0xC);
    }
    lmw(ctx, 26, s);
    port_frame_leave(ctx, 0x90);
}

/* one-line frame fields: hold counter, text buffer, last shown slot, result flag, format switch, and the text-box plan */
enum { ONELINE_HOLD = 0xD8, ONELINE_TEXT = 0xDC, ONELINE_LAST_SLOT = 0x268, ONELINE_RESULT = 0x26C, ONELINE_FORMAT = 0x270,
       ONELINE_PLAN = 0x274, ONELINE_PLAN_B = 0x278, ONELINE_PLAN_C = 0x27C, ONELINE_PLAN_D = 0x280 };

/* PSO3_TCAeFrmOneLine_Update(self) (original: 0x802150B4): the one-line text at the top of the
 * player's battle frame - the round timer while the normal phase runs, a slot / turn name while
 * the round is frozen (>= 540000 time remaining), or the battle's result text once it exists.
 * Fields: +0xDC the text, +0x26C the result flag, +0x268 the last shown slot, +0xD8 a hold
 * counter, +0x270 the countdown / name format switch, +0x58 / +0x54 the sprite, +0x64 the alpha.
 * After the text it fills the TEXT-BOX plan (+0x274 pointer, +0x27C/+0x278/+0x280) and calls the
 * layout's virtual 0x4C / LayoutElem_SetTextBoxed, then the end-of-round tint */
void port_TCAeFrmOneLine_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    port_frame_enter(ctx, 0x20);
    guest_call(ctx, PSO3_TCAeFrm_Update, self);
    /* a result text exists: show it */
    if (guest_call(ctx, PSO3_Battle_GetResultBlock, guest_call(ctx, PSO3_TCFrameItem_Get_20, self), 0, 0)) {
        guest_call(ctx, PSO3_Battle_GetResultBlock,
                   guest_call(ctx, PSO3_TCFrameItem_Get_20, self), self + ONELINE_RESULT, self + ONELINE_HOLD);
        guest_call(ctx, PSO3_strcpy, self + ONELINE_TEXT, ctx->gpr[3]);
        mem_write32(ctx, self + ONELINE_LAST_SLOT, 0xFFFFFFFFu);
        mem_write32(ctx, self + ONELINE_FORMAT, rd(ctx, self + ONELINE_RESULT) == 0 ? 1 : 0);
        goto layout;
    }
    /* no result: the round timer while the round runs, else the slot / turn name */
    mem_write32(ctx, self + ONELINE_RESULT, 0);
    const u32 t = guest_call(ctx, PSO3_Battle_GetTimeRemaining);
    const u32 ob = guest_call(ctx, PSO3_TObject_CallVf12, guest_call(ctx, PSO3_TCFrameItem_Get_20, self), 0xFFFFFFFFu);
    if (ob != 0) {
        u32 slot = guest_call(ctx, ol_vt(ctx, ob + PLAYER_VTABLE, VT_PHASE), ob);
        if (guest_call(ctx, PSO3_Object_GetSlotFromIndex, self) == 0) slot = 0xB;
        if ((rd(ctx, self + FRM_COLOR) & 0xF0000000u) != 0)               /* the frame sprite being drawn re-arms the hold */
            mem_write32(ctx, self + ONELINE_HOLD, rd(ctx, self + ONELINE_HOLD) + 1);
        if (slot != rd(ctx, self + ONELINE_LAST_SLOT) || t < 540000)
            mem_write32(ctx, self + ONELINE_HOLD, 0);
        if (rd(ctx, self + ONELINE_HOLD) == 0) {
            if (t < 540000) {                                        /* the round timer, "m:ss" */
                mem_write32(ctx, self + ONELINE_FORMAT, 0);
                u32 min, sec;
#if PSO_THIS_BUILD == PSO_BUILD_NTSC
                min = t / 1800; sec = (t - min * 1800) / 30;           /* NTSC-U: always 30 frames per tick */
#else
                if (guest_call(ctx, PSO3_Video_IsModeFlag) == 0) {    /* the mode flag picks 30 / 25 frames per tick */
                    min = t / 1800; sec = (t - min * 1800) / 30;
                } else {
                    min = t / 1500; sec = (t - min * 1500) / 25;
                }
#endif
                const u32 fmt = guest_call(ctx, PSO3_Text_GetString, 0x2B, t != 0 ? 0x36 : 0x37);
                guest_call(ctx, PSO3_sprintf, self + ONELINE_TEXT, fmt ? fmt : GAME_ONELINE_FMT_FALLBACK, min, sec);
            } else {                                                 /* a slot / turn name */
                u32 name;
                if ((s32)slot < 0 || slot > 10) {
                    name = GAME_ONELINE_NAME_DEFAULT;                /* an empty string in the constant pool */
                } else {
                    mem_write32(ctx, self + ONELINE_FORMAT, 1);
                    u32 id;
                    if (guest_call(ctx, PSO3_Object_Get78Bit1, ob) != 0) {
                        id = rd(ctx, GAME_ONELINE_NAME_TAB_A + slot * 4);
                    } else if (slot == 7 && guest_call(ctx, PSO3_GetBattleController4414_Thunk, ob) == 0) {
                        id = 0xB;
                    } else if (guest_call(ctx, PSO3_Object_GetByIndex5c, ob, 0xFFFFFFFFu) == 0) {
                        id = rd(ctx, GAME_ONELINE_NAME_TAB_B + slot * 4);
                    } else {
                        id = rd(ctx, GAME_ONELINE_NAME_TAB_C + slot * 4);
                    }
                    name = guest_call(ctx, PSO3_Text_GetString, 0x2B, id);
                }
                guest_call(ctx, PSO3_strcpy, self + ONELINE_TEXT, name ? name : GAME_ONELINE_NAME_NOTFOUND);
            }
            mem_write32(ctx, self + ONELINE_LAST_SLOT, slot);
        }
    }
layout:
    /* the text layout: fill the text-box plan and set it */
    if (rd(ctx, self + FRM_AE_OBJ) != 0) {                                 /* the text layout */
        mem_write32(ctx, self + ONELINE_PLAN, self + ONELINE_TEXT);
        if (rd(ctx, self + ONELINE_FORMAT) == 0) {
            mem_write32(ctx, self + ONELINE_PLAN_C, 0x78);
            mem_write32(ctx, self + ONELINE_PLAN_D, 0);
        } else {
            mem_write32(ctx, self + ONELINE_PLAN_C, 0x3C);
            mem_write32(ctx, self + ONELINE_PLAN_D, rd(ctx, self + ONELINE_HOLD));
        }
        mem_write32(ctx, self + ONELINE_PLAN_B, 0xFFFFFFFFu);
        guest_call(ctx, PSO3_LayoutElem_SetTextBoxed, rd(ctx, self + FRM_AE_OBJ),
                   guest_call(ctx, ol_vt(ctx, self + FRM_HELPER_VT, FRMVT_GET_TEXT_BOX), self), self + ONELINE_PLAN);
    }
    /* sprite colour and alpha: dimmed when the result is up, white when idle, clear otherwise */
    if ((f64)g_f32(ctx, self + FRM_FADE_LEVEL) < (f64)g_f32(ctx, GAME_ONELINE_DIM_LIMIT) || rd(ctx, self + ONELINE_RESULT) != 0) {
        if (guest_call(ctx, PSO3_TCFigure_IsAnimPlaying, guest_call(ctx, PSO3_TCFrameItem_Get_20, self)) == 0 &&
            guest_call(ctx, PSO3_Battle_AllPlayersHaveNoSCPos, guest_call(ctx, PSO3_TCFrameItem_Get_20, self)) != 0) {
            if (rd(ctx, self + ONELINE_RESULT) != 0) {                        /* the result is up: dim the sprite */
                lfs1(ctx, GAME_ONELINE_RESULT_ALPHA);
                mem_write32(ctx, self + FRM_COLOR_BASE, 0xFFFF5050u);
                mem_write32(ctx, self + FRM_COLOR, 0xFFFF5050u);
                st_f32(ctx, self + FRM_SPRITE_ALPHA, g_f32(ctx, GAME_ONELINE_RESULT_ALPHA));
                if (rd(ctx, self + FRM_AE_OBJ) != 0)                       /* the same alpha to the Ae object */
                    guest_call(ctx, PSO3_Ae_SetF20, rd(ctx, self + FRM_AE_OBJ));
                goto done;
            }
            lfs1(ctx, GAME_ONELINE_IDLE_ALPHA);
            mem_write32(ctx, self + FRM_COLOR_BASE, 0xFFFFFFFFu);
            st_f32(ctx, self + FRM_SPRITE_ALPHA, g_f32(ctx, GAME_ONELINE_IDLE_ALPHA));
            goto done;
        }
    }
    lfs1(ctx, GAME_ONELINE_IDLE_ALPHA);
    mem_write32(ctx, self + FRM_COLOR_BASE, 0x00FFFFFFu);
    st_f32(ctx, self + FRM_SPRITE_ALPHA, g_f32(ctx, GAME_ONELINE_IDLE_ALPHA));
done:
    port_frame_leave(ctx, 0x20);
}

/* pre-dice banner fields: the player index, the pulse, the dice-roll ring, the panel rows ratio */
enum { PD_PLAYER = 0x38, PD_PANEL_RATIO = 0xDC, PD_PULSE = 0xE0, PD_ROLL_RING = 0xE4 };

/* PSO3_TCAeLayPreDice_Update(self) (original: 0x802AB304). Fields: +0x38 the player index,
 * +0x4C the sprite kind (-1 none, 0x41 / 0x59), +0x58 the tint, +0xE0 the pulse, +0xE4.. the
 * dice-roll ring, +0xDC the panel rows ratio (written by LayoutPanelForPlayer).
 * PSO_PREDICE_DEBUG bisect masks: 1 skip the +0x58 writes, 2 skip the kind commit (+0x4C /
 * rebuild), 3 skip the +0xE0 pulses, 4 skip the whole panel-trio, 5 skip ScanPlayerTypes,
 * 6 skip the tint, 0x8 skip only AeAnim_ResetChannelFrames, 0x10 only FillPlayerPanel,
 * 0x20 only DiceFrame_TrackRoll. Default 0 = the full path. */
void port_TCAeLayPreDice_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x60);
    static int dbg = -1;
    if (dbg < 0) dbg = getenv("PSO_PREDICE_DEBUG") ? (int)strtol(getenv("PSO_PREDICE_DEBUG"), 0, 0) : 0;
    if (dbg == -2) {                                       /* -2: the port as a pure DELEGATE */
        ctx->gpr[3] = self;
        host_guest_call_original(ctx, PSO3_TCAeLayPreDice_Update, 1, &self);
        port_frame_leave(ctx, 0x60);
        return;
    }
    if (!(dbg & 0x40) && dbg != -1)                        /* 0x40 (or -1: the port fully off) */
        guest_call(ctx, PSO3_TCAeFrm_Update, self);
    /* the player this banner belongs to; shown only for an active player */
    const s32 pidx = (s32)rd(ctx, self + PD_PLAYER);
    const u32 obj = guest_call(ctx, PSO3_Battle_GetPlayerObj, (u32)pidx);
    if (obj && guest_call(ctx, PSO3_Battle_GetPlayerTeam, obj, 0xFFFFFFFFu) != -1 &&
        guest_call(ctx, PSO3_Battle_IsPlayerActive, (u32)pidx) != 0) {   /* the INDEX (mr r3, r29) */
        if (!(dbg & 5))
            guest_call(ctx, PSO3_TCAeLayPreDice_ScanPlayerTypes, self, f + 0x10, f + 0xC, f + 8);
        const s32 fa = (s32)rd(ctx, f + 0x10), fb = (s32)rd(ctx, f + 0xC);
        const f64 cap = (f64)g_f32(ctx, GAME_PREDICE_FADE_CAP);
        const f64 tin = (f64)g_f32(ctx, GAME_PREDICE_FADE_IN);
        const f64 dec = (f64)g_f32(ctx, GAME_PREDICE_FADE_DECAY);
        if (!(dbg & 5) && fa != 0 && fb == 0) {                /* this player shows the banner */
            if (!(dbg & 4))
                guest_call(ctx, PSO3_TCAeLayPreDice_LayoutPanelForPlayer, self, (u32)pidx);
            s32 kind;
            u32 pane;
            if (guest_call(ctx, PSO3_Battle_PlayerMayActNow, obj, 0xFFFFFFFFu, 0) != 0 ||
                guest_call(ctx, PSO3_Battle_IsPlayerParticipating, obj) != 0) {
                pane = guest_call(ctx, PSO3_Object_Load65c0, guest_call(ctx, PSO3_TCFrameItem_Get_20, self), 0, (u32)pidx);
                kind = guest_call(ctx, PSO3_Battle_AllPlayersFlag8, (u32)pidx) != 0 ? 0x59 : 0x41;
            } else {                                           /* a spectator: flag 8 first, then the panel */
                const int fl8 = guest_call(ctx, PSO3_Battle_AllPlayersFlag8, (u32)pidx) != 0;
                pane = guest_call(ctx, PSO3_Object_Load65c0, guest_call(ctx, PSO3_TCFrameItem_Get_20, self), 0, (u32)pidx);
                kind = fl8 ? 0x59 : 0x41;
            }
            if (!(dbg & 2) && (s32)rd(ctx, self + FRM_LAYOUT_ELEM) != kind &&
                (kind >= 0 || (rd(ctx, self + FRM_COLOR) & 0xF0000000u) == 0)) {
                mem_write32(ctx, self + FRM_LAYOUT_ELEM, (u32)kind);
                guest_call(ctx, PSO3_TCAeFrm_RebuildSprite, self, kind == 0x41 ? 1 : 0x10);
            }
            const u32 g = guest_call(ctx, PSO3_Object_ProcessM, self);
            if (g && !(dbg & 4)) {
                if (!(dbg & 0x08))
                    guest_call(ctx, PSO3_AeAnim_ResetChannelFrames, g);
                if (!(dbg & 0x10))
                    guest_call(ctx, PSO3_TCAeLayPreDice_FillPlayerPanel, g, obj, pane, rd(ctx, self + PD_PANEL_RATIO));
                if (!(dbg & 0x20))
                    guest_call(ctx, PSO3_DiceFrame_TrackRoll, self + PD_ROLL_RING, pane, self);
            }
            const s32 team = (s32)guest_call(ctx, PSO3_Battle_GetPlayerTeam, obj, 0xFFFFFFFFu);
            if (!(dbg & 1)) {                                  /* [bisection 1] */
            if ((int)rd(ctx, f + 8) == 0 &&
                (s8)mem_read8(ctx, GAME_DICE_VIEW_TEAM) == team)
                goto grey_hide;                                /* the map-view team's banner is hidden */
            if (guest_call(ctx, PSO3_Battle_PlayerMayActNow, obj, 0xFFFFFFFFu, 0) != 0 &&
                guest_call(ctx, PSO3_Battle_AllPlayersReady, obj) != 0 &&
                guest_call(ctx, PSO3_BattlePlayer_QueryStage, obj) != 0 &&
                guest_call(ctx, PSO3_Battle_IsPlayersPhaseTurn, obj, 0xFFFFFFFFu) != 0 &&
                guest_call(ctx, PSO3_Battle_AllPlayersFlag8, 0xFFFFFFFFu) == 0) {
grey_hide:
                mem_write32(ctx, self + FRM_COLOR_BASE, 0xFFFFFFFFu);
            } else {
                mem_write32(ctx, self + FRM_COLOR_BASE, PREDICE_TINT_GREY);
            }
            }
            if (!(dbg & 1) &&                                  /* [bisection 1] */
                (guest_call(ctx, PSO3_TCFigure_IsAnimPlaying, guest_call(ctx, PSO3_TCFrameItem_Get_20, self)) != 0 ||
                 guest_call(ctx, PSO3_Battle_AllPlayersHaveNoSCPos, guest_call(ctx, PSO3_TCFrameItem_Get_20, self)) == 0))
                mem_write32(ctx, self + FRM_COLOR_BASE, 0x00FFFFFFu);
            if (!(dbg & 3) && (rd(ctx, self + FRM_COLOR) & 0xF0000000u) != 0) {
                const f32 v = (f32)((f64)g_f32(ctx, self + PD_PULSE) + tin);   /* fadds, then re-loaded */
                st_f32(ctx, self + PD_PULSE, v);
                if ((f64)v > cap) st_f32(ctx, self + PD_PULSE, (f32)cap);
            }
        } else {                                               /* nothing to show */
            if (!(dbg & 1)) mem_write32(ctx, self + FRM_COLOR_BASE, 0x00FFFFFFu);
            if (!(dbg & 2) && (s32)rd(ctx, self + FRM_LAYOUT_ELEM) != -1 && (rd(ctx, self + FRM_COLOR) & 0xF0000000u) == 0) {
                mem_write32(ctx, self + FRM_LAYOUT_ELEM, 0xFFFFFFFFu);
                guest_call(ctx, PSO3_TCAeFrm_RebuildSprite, self, 0x10);
            }
            if (!(dbg & 3))
                st_f32(ctx, self + PD_PULSE, (f32)((f64)g_f32(ctx, self + PD_PULSE) * dec));
        }
        if (rd(ctx, self + FRM_AE_OBJ) != 0 && !(dbg & 6)) pd_tint(ctx, self, f);
    }
    port_frame_leave(ctx, 0x60);
}
