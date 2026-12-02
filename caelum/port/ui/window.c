/* window.c - ui: 48 port(s), split out of hand_drwa.c, hand_drwb.c, hand_scrc.c, hand_scrd.c, render_draw.c; the original headers are in
 * caelum/port/_split_done/. See port.h for the rules of a port. */

#include "port.h"

#include "layout.h"

/* =====================================================================================
 *  Scene session: BGM choice, mode object creation, enter / tick / exit
 * ===================================================================================== */

#define SESSION_MODE     G_SESSION_MODE   /* current session sub-mode (screen id) */

#define SESSION_STATE    G_SESSION_STATE   /* 1 = delete the mode object, 2 = create a new one on the next tick */

/* `lis rX, hi` followed by `addi rY, rX, lo` (both as the disassembly prints them: signed) */
#define LISADDI(hi, lo) ((((u32)(hi) & 0xFFFFu) << 16) + (u32)(s32)(lo))

#include <stdlib.h>

#include <stdio.h>

/* register-level float ops, lanes as the recompiler sets them (single ops: both; fmr / fneg: ps0) */
#define R_LFS(d, a)        set_both(ctx, d, (f64)g_f32(ctx, a))

#define R_STFS(s, a)       st_f32(ctx, a, (f32)ctx->fpr[s])

#define R_FMR(d, s)        (ctx->fpr[d] = ctx->fpr[s])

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

   /* (list head) */
static const u32 K_scrc_Heap_Alloc    = PSO3_Heap_Alloc_80134514;

   /* (size) -> block */
static const u32 K_scrc_SysFreeIfNotNull = PSO3_SysFreeIfNotNull_8002C674;

/* (p) */
static const u32 K_scrc_SysAlloc2     = PSO3_SysAlloc2_8002C6BC;

   /* (size) -> block */
static const u32 K_scrc_sprintf       = SDK_sprintf;

static const u32 K_scrc_PRS_Decompress = PSO3_PRS_Decompress;

  /* (src, dst) */
static const u32 K_scrc_Gvr_UploadToGX = PSO3_Gvr_UploadToGX_8038C7E0;

   /* () */
static const u32 K_scrc_STR_PvmPath   = G_STR_PVM_PATH;

/* TObject field offsets (the common object header) */
enum {
    TOBJ_FLAGS  = 0x04,   /* u16: 0x20 = being destroyed */
    TOBJ_PREV   = 0x08,   /* previous sibling; the first child's PREV is the LAST child (circular back link) */
    TOBJ_NEXT   = 0x0C,   /* next sibling, 0 at the end */
    TOBJ_PARENT = 0x10,
    TOBJ_CHILD  = 0x14,   /* first child */
    TOBJ_VTABLE = 0x18,
    CAMERA_YAW  = 0x194   /* camera object: yaw angle */
};

/* TWindow (the common window base): +0x30 state bits, the target rectangle (+0x34..+0x40: x, y, x2, y2), the
 * current rectangle that animates toward it (+0x44..+0x50) and the animation steps left (+0x54) */
enum {
    WIN_STATE       = 0x30,   /* u32 state bits, see WINST_ */
    WIN_TARGET      = 0x34,   /* f32 x of the target rectangle (4 floats) */
    WIN_TARGET_Y    = 0x38,   /* f32 y of the target rectangle */
    WIN_CUR         = 0x44,   /* f32 x of the current (animated) rectangle (4 floats) */
    WIN_STEPS       = 0x54,   /* animation steps left until the current rectangle equals the target */
    WIN_ORIGIN_X    = 0x20,   /* f32 scaling origin x (Window_ScaleRect) */
    WIN_ORIGIN_Y    = 0x24,
    WIN_SCALE_X     = 0x28,   /* f32 x scale factor */
    WIN_SCALE_Y     = 0x2C
};

/* WIN_STATE bits */
enum {
    WINST_OPEN       = 0x01,
    WINST_CLOSING    = 0x02,
    WINST_CLOSE_REQ  = 0x04,   /* close requested while it was still closing / not open */
    WINST_SILENT     = 0x20    /* no close sound */
};

/* rect record of four floats (Window_ScaleRect) */
enum { RECT_X0 = 0x0, RECT_Y0 = 0x4, RECT_X1 = 0x8, RECT_Y1 = 0xC };

/* TWindowMenu fields */
enum {
    MENU_SENDER_SLOT = 0x20,   /* s16 slot of the player whose pad drives the menu */
    MENU_PARTS       = 0x24,   /* the window parts record handed to WinParts_DrawAll */
    MENU_FADE        = 0x60,   /* u32 fade value, 0x01000000 while not closing */
    MENU_FLAGS       = 0x74,   /* u16 flags */
    MENU_HELPER_INC  = 0x88,
    MENU_WARMUP      = 0x8C,   /* s16 frames counted before the menu reacts to the pad (3) */
    MENU_HELPER_Q    = 0x90
};
enum { MENUF_ALLOW_WITH_SHORTCUT = 0x2000 };

/* TWindowChat fields (see the comment above PadState): input state byte, flag halfword, keyboard object,
 * keyboard control and entry record; flags of the halfword; the two pad buttons the chat reacts to */
enum {
    CHAT_INPUT_STATE = 0x1C,
    CHAT_FLAGS       = 0x1E,
    CHAT_KEYBOARD    = 0x24,
    CHAT_KBCTRL      = 0x2C,
    CHAT_ENTRY       = 0x3C
};
enum {
    CHATF_BIT0           = 0x001,
    CHATF_KEYBOARD_OPEN  = 0x002,
    CHATF_HAS_TEXT       = 0x004,
    CHATF_SKIP_STATE1    = 0x800
};
enum {
    CHAT_PAD_OPEN  = 0x200,   /* opens / closes the input */
    CHAT_PAD_CYCLE = 0x400,   /* steps the input state */
    CHAT_STATE_COUNT = 4
};

/* TWindowCtrl (window controller) fields */
enum {
    CTRL_STEP_FRAME   = 0x1E,   /* s16 frame counter of the open sequence */
    CTRL_STEP         = 0x20,   /* s16 step of the open sequence */
    CTRL_CHAT_TIMER   = 0x22,   /* s16 counts down while the chat window exists */
    CTRL_REOPEN_WIN   = 0x30,   /* window closed while a shortcut is active, else opened */
    CTRL_DIALOG_WIN   = 0x34,   /* dialog window */
    CTRL_RADAR_WIN    = 0x38,   /* window closed while the radar is not drawn in split screen */
    CTRL_CHAT_WIN     = 0x3C,   /* TWindowChat */
    CTRL_GETCOMCARD_WIN = 0x40, /* TWindowGetComCard */
    CTRL_TRADEREQ_WIN = 0x44,   /* TWindowTradeRequest */
    CTRL_SPLIT_WINS   = 0x4C,   /* windows of the split-screen open sequence (4 bytes each) */
    CTRL_PARTY_WINS   = 0x7C,   /* the three party windows (4 bytes each) */
    CTRL_CHAT_MSG     = 0x98    /* chat message record handed to Scene_SendChatMessage */
};
enum { TRADEREQ_SIZE = 0x24, GETCOMCARD_SIZE = 0x2C };
enum { OPEN_COUNTER_WRAP_AT = 0x7530, OPEN_COUNTER_WRAP_BY = 0x2710 };
#define OPEN_DELAYS_SPLIT   G_OPEN_DELAYS_SPLIT   /* s16 per step: the frame each split-screen window opens */
#define OPEN_DELAYS_NORMAL  G_OPEN_DELAYS_NORMAL   /* s16 per step: the frame each party window opens */
#define POOL_PARTY_STEP_Y   (-0x6100)     /* f32 54.0: layout step between two party windows */
enum { SHORTCUT_MGR_FLAGS = 0x1C, SHORTCUTF_HELD = 0x40 };

/* shortcut member-function pointer {this adjust, virtual table offset (< 0: plain function), function} */
enum { PTMF_ADJUST = 0, PTMF_VOFF = 4, PTMF_FN = 8, STK_PTMF = 8, STK_DIALOG_POS = 8 };
#define SHORTCUT_PTMF_SRC   G_SHORTCUT_PTMF_SRC

/* the scroll-list volume state (r13 small-data words, see the comment above port_ScrollList_SetPosition_Thunk) */
#define VOL_SCROLL_POS      SMALL_DATA(-0x5124)
#define VOL_OFFSET1         SMALL_DATA(-0x5120)
#define VOL_OFFSET2         G_VOL_OFFSET2
#define VOL_OFFSET3         G_VOL_OFFSET3
#define VOL_SUM_ALL         SMALL_DATA(-0x511C)
#define VOL_SUM_OFFSETS     SMALL_DATA(-0x5118)
#define VOL_SCALED          SMALL_DATA(-0x5110)
#define VOL_OUTPUT          SMALL_DATA(-0x510C)
#define POOL_VOL_SCALE      (-0x6568)     /* f32 2.9921: volume units per scroll step */

/* the two on-demand message windows (pointers) */
#define MSG_WIN_ALT_SLOT    SMALL_DATA(-0x594c)
#define MSG_WIN_SLOT        SMALL_DATA(-0x5950)
enum { TEX_STK_PATH = 8, TEX_DEFAULT_BUF = 0x100000 };

/* TCardMapData fields */
enum {
    CARDMAP_PRS_DATA   = 0x5A38,   /* the compressed map buffer */
    CARDMAP_PENDING    = 0x5A3C,   /* set when a compressed map has arrived */
    CARDMAP_LOAD_DONE  = 0x5A40,
    CARDMAP_READY      = 0x5A44,   /* set to 1 after decompression */
    CARDMAP_LOAD_DECK  = 0x5A48,   /* nonzero: load the deck-edit state afterwards */
    CARDMAP_SUB_BASE   = 0x5A18    /* secondary-base offset of the thunk */
};

#define UILAYOUT_POS_TABLE      G_UILAYOUT_POS_TABLE   /* 8-byte position records, normal layout */
#define UILAYOUT_POS_TABLE_ALT  G_UILAYOUT_POS_TABLE_ALT   /* the same, with the layout flag 1 set */

/* Ui_DrawAdditiveGlow2D: the 0x28-byte entries of the table, the glow object, the stack frame */
#define GLOW_TABLE        G_BB_TABLE
enum {
    GLOW_ENTRY_SIZE   = 0x28,
    GLOWE_TEXLIST     = 0x04,
    GLOWE_SPRITE_TEX  = 0x08,
    GLOWE_RECTS       = 0x10,   /* rect table, 16 bytes per frame */
    GLOWE_SCALE_X     = 0x14,
    GLOWE_SCALE_Y     = 0x18,
    GLOWE_COLOUR      = 0x1C,
    GLOW_POS          = 0x70,   /* xyz */
    GLOW_POS_OFFSET   = 0x7C,   /* xyz added to the position */
    GLOW_SCALE_X      = 0x88,
    GLOW_SCALE_Y      = 0x8C,
    GLOW_COLOUR       = 0x90,
    GLOW_FRAME        = 0x94,   /* s8 frame of the entry's rect table */
    GLOW_SCREEN_SPACE = 0x95,   /* u8: 1 = the position is already in screen space */
    GLOW_ANGLE        = 0x96,   /* s16 rotation, 65536 = full turn */
    GLOW_STK_POS      = 0x08,   /* xyz world position */
    GLOW_STK_PROJ     = 0x14,   /* xyz projected position */
    GLOW_STK_QUAD     = 0x20,   /* rotated-quad descriptor: centre xyz, then 4 extent floats */
    GLOW_STK_SPR_X    = 0x40,   /* sprite rectangle: x, y, w, 0, 0, h */
    GLOW_STK_SPR_Y    = 0x44,
    GLOW_STK_SPR_W    = 0x48,
    GLOW_STK_SPR_K0   = 0x4C,
    GLOW_STK_SPR_K1   = 0x50,
    GLOW_STK_SPR_H    = 0x54
};

/* TMainCursor fields and pool constants */
enum {
    CURSOR_PULL    = 0x2C,   /* f32 pull toward the camera */
    CURSOR_REACH   = 0x30,   /* f32 arrow distance from the centre */
    CURSOR_POS     = 0x40,
    CURSOR_COLOUR  = 0x4C,   /* the colour-carrying object */
    CURSOR_STATE   = 0x1C
};
#define POOL_GLOW_MIN   0x6e48   /* f32 0.99999: the glow shows above this */
#define POOL_ZERO       0x6e50   /* f32 0.0 */
#define POOL_ONE        0x6e44   /* f32 1.0 */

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

  /* (pad, mask) */
static const u32 K_scrc_CloseInputWidgets = PSO3_TWindowChat_CloseInputWidgets;

static const u32 K_scrc_CreateInputWidget = PSO3_TWindowChat_CreateInputWidget;

static const u32 K_scrc_IsLobbyChat   = PSO3_TWindowChat_IsLobbyChat;

static const u32 K_scrc_IsInputModeActive = PSO3_TWindowChat_IsInputModeActive;

static const u32 K_scrc_ResetLists    = PSO3_TWindowChat_ResetLists;

static const u32 K_scrc_PlayerBattleCtx = PSO3_PlayerBattleCtx_GetIfNotInBattle;

/* (local slot) -> player context or 0 */
static const u32 K_scrc_GetBySlot_Thunk2 = PSO3_TObjPlayer_GetBySlot_Thunk2;

static const u32 K_scrc_ApplyPresetD  = PSO3_Window_ApplyPreset_ThunkD;

/* =====================================================================================
 *  Window controller (TWindowCtrl): HUD windows, trade request windows, chat log layout
 * ===================================================================================== */

static const u32 K_scrc_TObject_Ctor     = PSO3_TObject_Ctor_80134A60;

   /* (this, parent) */
static const u32 K_scrc_Window_OpenWithSE = PSO3_TWindow_OpenWithSE;

  /* PSO3_TWindow_OpenWithSE (window) */
static const u32 K_scrc_Window_BeginClose = PSO3_Window_BeginClose;

  /* PSO3_Window_BeginClose (window) */
static const u32 K_scrc_ShortCut_ThunkC  = PSO3_ShortCut_Invoke_ThunkC;

   /* (local slot) -> 1 while a shortcut is active */
static const u32 K_scrc_ShortCut_ThunkA  = PSO3_ShortCut_Invoke_ThunkA;

   /* (this, local slot) */
static const u32 K_scrc_Object_GetFlag   = PSO3_Object_GetFlag;

   /* PSO3_Object_GetFlag (local slot) */
static const u32 K_scrc_Scene_GetCurrentSub = PSO3_Scene_GetCurrentSub_8011BAB0;

/* () */
static const u32 K_scrc_ChatLogLists     = G_CHAT_LOG_LISTS;

   /* 6 records of 0x1C bytes: +0 window list head, +8 / +0xC floats */
static const u32 K_scrc_Vtbl_ClipOut     = VTABLE_TWindowCtrlClipOut;

static const u32 K_scrc_Vtbl_Sub         = VTABLE_TWindowCtrlSub;

static const u32 K_scrc_Vtbl_Screen      = VTABLE_TWindowCtrlScreen;

static const u32 K_scrc_Vtbl_Main        = VTABLE_TWindowCtrlMain;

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

static const u32 K_SysFreeIfNotNull    = PSO3_SysFreeIfNotNull_8002C674;

enum { AE_LAYER_VTABLE = VTABLE_TAeLayer, AE_CLIP_VTABLE = 0x8047B8C4, AE_OBJ_VTABLE = VTABLE_TAeObject };

static const u32 K_PRS_Decompress      = PSO3_PRS_Decompress;

static const u32 K_MapData_ValidateStageId = PSO3_MapData_ValidateStageId;

static const u32 K_DeckEdit_LoadState  = PSO3_DeckEdit_LoadState;

static const u32 K_TCardMapData_DecompressWhenLoaded = PSO3_TCardMapData_DecompressWhenLoaded;

/* ---- skipped functions ----
 * none: all 120 functions of the list are ported above (see hand_scrd.rows).
 * Items worth a second look when proving: 0x801AE1E8 (frame leftovers of the table copy), 0x80250E38 (FPR
 * spill words via port_save_fpr; ps1 of f29..f31 is not re-quantised), 0x802A5C40 (large state machine),
 * 0x803167DC (PRS core: per-byte guest calls, ends only on the stream's end flag). */

static const u32 K_Nj_SetBlendSrcAlpha = PSO3_Nj_SetBlendSrcAlpha_8009F584;

static const u32 K_Nj_Begin2D          = PSO3_Nj_Begin2D_8038D610;

static const u32 K_Nj_End2D            = PSO3_Nj_End2D_8038D650;

static const u32 K_Nj_SetSpriteTexAndColor = PSO3_Nj_SetSpriteTexAndColor_8038D904;

static const u32 K_Nj_SetTexList       = PSO3_Nj_SetTexList_80388E20;

static const u32 K_Fog_Disable         = PSO3_Fog_Disable_800FB938;

static const u32 K_Fog_Enable          = PSO3_Fog_Enable_800FB95C;

static const u32 K_Nj_SetBlendAdd      = PSO3_Nj_SetBlendAdd_8009F51C;

static const u32 K_Nj_SetBlendAddInv   = PSO3_Nj_SetBlendAddInv_8009F550;

static const u32 K_Nj_SetAlphaBlendDefault = PSO3_Nj_SetAlphaBlendDefault_8009F5B8;

static const u32 K_Nj_CalcPoint        = PSO3_Nj_CalcPoint_80386F90;

static const u32 K_Vec3_Copy           = PSO3_Vec3_Copy_8000EF4C;

static const u32 K_Nj_SetColorARGB     = PSO3_Nj_SetColorARGB_8038D954;

static const u32 K_Nj_Cos              = PSO3_Nj_Cos_8038479C;

static const u32 K_Nj_Sin              = PSO3_Nj_Sin_80384780;

static const u32 K_Nj_DrawRotQuad      = 0x8038D7B0u;

static const u32 K_Nj_PushMatrix        = PSO3_Nj_PushMatrix_803881B4;

static const u32 K_Nj_PopMatrix         = PSO3_Nj_PopMatrix_80388200;

   /* (0, angle) */
static const u32 K_Nj_RotateY           = PSO3_Nj_RotateY_80387898;

static const u32 K_Nj_RotateZ           = PSO3_Nj_RotateZ_80387920;

   /* (0, in3, out2) */
static const u32 K_SplitScreen_IsActive = PSO3_SplitScreen_IsActive_800C64F0;

   /* f1 -> r3 */
static const u32 K_Battle_GetLocalPlayerIndexEx = PSO3_Battle_GetLocalPlayerIndexEx_800C66E0;

   /* (matrix*) */
static const u32 K_Nj_TranslateM      = PSO3_Nj_TranslateM_80387CA8;

static const u32 K_UiLayout_GetWidgetPos       = PSO3_UiLayout_GetWidgetPos;

  /* (id) */
static const u32 K_TWindowMessage_NewScaledSize = PSO3_TWindowMessage_NewScaledSize;

 /* (pos, size2*) */
static const u32 K_TWindow_AddLine             = PSO3_TWindow_AddLine;

static const u32 K_Text_GetGroup6_Thunk        = PSO3_Text_GetGroup6_Thunk;

static const u32 K_TWindowBase_SetPriorityAndReinsert = PSO3_TWindowBase_SetPriorityAndReinsert;

static const u32 K_TMainCursor_GetFloat0 = PSO3_TMainCursor_GetFloat0;

     /* (obj) -> f1 */
static const u32 K_ParticleCtrl_CopyRgba_Thunk8 = PSO3_ParticleCtrl_CopyRgba_Thunk8;

static const u32 K_ParticleCtrl_CopyRgba_Thunk9 = PSO3_ParticleCtrl_CopyRgba_Thunk9;

static const u32 K_Nj_SetConstantAttrAndMaterial = PSO3_Nj_SetConstantAttrAndMaterial;

 /* (obj, f1..f4) */
static const u32 K_Nj_SetConstantMaterialAndAttrThunk = PSO3_Nj_SetConstantMaterialAndAttrThunk;

static const u32 K_Global_Get58bc = PSO3_Global_Get58bc;

static const u32 K_Global_Get58c4 = PSO3_Global_Get58c4;

static const u32 K_Nj_DrawObjectEnvMap = PSO3_Nj_DrawObjectEnvMap_80393ADC;

static const u32 K_Vec3_PullTowardCamera = PSO3_Vec3_PullTowardCamera_80141500;

     /* (in*, out*, f1) */
static const u32 K_Nj_TranslateV = PSO3_Nj_TranslateV_80387300;

             /* (0, vec3*) */
static const u32 K_TMainCursor_DrawArrowGlow = PSO3_TMainCursor_DrawArrowGlow;

static const u32 K_TMainCursor_DrawArrow = PSO3_TMainCursor_DrawArrow;

static const u32 K_TMainCursor_TestFlag8 = PSO3_TMainCursor_TestFlag8;

static const u32 K_TMainCursor_TestFlag2 = PSO3_TMainCursor_TestFlag2;

static const u32 K_TMainCursor_GetOwnerId = PSO3_TMainCursor_GetOwnerId;

static const u32 K_Stub_Return0_ThunkB = PSO3_Stub_Return0_ThunkB;

static const u32 K_Obj_Get1C = PSO3_Obj_Get1C_8001E930;

static const u32 K_TMainCursor_SnapToTargetSphere = PSO3_TMainCursor_SnapToTargetSphere;

static const u32 K_TMainCursor_DrawTripleArrows = PSO3_TMainCursor_DrawTripleArrows;

static f64 sc_pl(CPUState* c, s32 off) { return (f64)g_f32(c, GUEST_R2 + (u32)off); }

   /* lfs fD, off(r2) */
static f64 sc_lfs(CPUState* c, u32 a) { return (f64)g_f32(c, a); }

static void sc_stfs(CPUState* c, u32 a, f64 v) { union { f32 f; u32 u; } x; x.f = (f32)v; g_w32(c, a, x.u); }

static void sc_setf(CPUState* c, u32 r, f64 v) { c->fpr[r] = v; c->ps1[r] = v; }

      /* a single result / argument */
static f64 sc_fadds(f64 a, f64 b) { return (f64)(f32)(a + b); }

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

/* the common end of an input-state step: with the lobby chat the local player's preset is applied,
 * then the input widgets close and flag 2 (keyboard open) is set */
static void chat_close_and_flag(CPUState* ctx, u32 win, u32 player) {
    if (guest_call(ctx, K_scrc_IsLobbyChat, win) != 0) {
        guest_call(ctx, K_scrc_GetBySlot_Thunk2, player);
        guest_call(ctx, K_scrc_ApplyPresetD, g_u32(ctx, G_GAME_HUD_SEAT));
    }
    guest_call(ctx, K_scrc_CloseInputWidgets, win);
    g_w16(ctx, win + CHAT_FLAGS, g_u16(ctx, win + CHAT_FLAGS) | CHATF_KEYBOARD_OPEN);
}

/* create a 0x1C-byte window-controller child object (0 when the allocation fails) */
static u32 ctrl_make_child(CPUState* ctx, u32 ctor, u32 parent) {
    u32 obj = guest_call(ctx, K_scrc_Heap_Alloc, 0x1C);
    if (obj != 0) obj = guest_call(ctx, ctor, obj, parent);
    return obj;
}

/* ---- float helpers: the recompiler's own semantics, on register values (doubles) ---- */
static f64 lfs(CPUState* c, u32 a) { return (f64)g_f32(c, a); }

static void stfs(CPUState* c, u32 a, f64 v) { union { f32 f; u32 u; } x; x.f = (f32)v; g_w32(c, a, x.u); }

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

/* ---- float helpers: the recompiler's own semantics, on register values (doubles) ---- */
static f64 pl(CPUState* c, u32 off) { return (f64)g_f32(c, GUEST_R2 - off); }

static void setf(CPUState* c, u32 r, f64 v) { c->fpr[r] = v; c->ps1[r] = v; }

/* the "make the window if it does not exist yet" step the message widgets share: when the pointer
 * at `slot` is 0, the two size words at `sizeAddr` go to frame +8 and the window is created with
 * TWindowMessage_NewScaledSize(UiLayout_GetWidgetPos(id), frame+8); returns the window */
static u32 msg_window_get(CPUState* ctx, u32 sp, u32 slot, u32 id, u32 sizeAddr, bool reinsert) {
    if (g_u32(ctx, slot) == 0) {
        g_w32(ctx, sp + 8, g_u32(ctx, sizeAddr));
        g_w32(ctx, sp + 0xc, g_u32(ctx, sizeAddr + 4));
        const u32 pos = guest_call(ctx, K_UiLayout_GetWidgetPos, id);
        const u32 w = guest_call(ctx, K_TWindowMessage_NewScaledSize, pos, sp + 8);
        g_w32(ctx, slot, w);
        if (reinsert) {
            setf(ctx, 1, pl(ctx, 0x6e58));
            guest_call(ctx, K_TWindowBase_SetPriorityAndReinsert, w);
        }
    }
    return g_u32(ctx, slot);
}

static u32 rd(CPUState* ctx, u32 a) { return mem_read32(ctx, a); }

static void set_both(CPUState* ctx, u32 r, f64 v) { ctx->fpr[r] = v; ctx->ps1[r] = v; }

static void st_f32(CPUState* ctx, u32 a, f32 v) { union { f32 f; u32 u; } x = { v }; mem_write32(ctx, a, x.u); }

/* stmw rN..r31 at `at` - the saves, and the values the callees see set by the caller */
static void stmw(CPUState* ctx, u32 at, u32 lo, u32* s) { for (u32 r = lo; r <= 31; r++) { mem_write32(ctx, at + (r - lo) * 4, ctx->gpr[r]); s[r - lo] = ctx->gpr[r]; } }

static void lmw(CPUState* ctx, u32 lo, const u32* s) { for (u32 r = lo; r <= 31; r++) ctx->gpr[r] = s[r - lo]; }

/* the fsubs / fmuls / fadds of the recompiler: the double result rounded to single */
static f32 fs(f64 a, f64 b) { return (f32)(a - b); }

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

/* one rect axis pair scaled about the window origin: v = (v - o) x k + o, unless k is r2-0x60D8 */
static void window_scale_axis(CPUState* ctx, u32 w, u32 r, u32 o, u32 k, u32 a, u32 b) {
    R_LFS(0, GUEST_R2 - 0x60D8); R_LFS(1, w + k);
    if (ctx->fpr[0] == ctx->fpr[1]) return;
    R_LFS(2, w + o); R_LFS(0, r + a); R_FSUBS(0, 0, 2); R_FMADDS(0, 1, 0, 2); R_STFS(0, r + a);
    R_LFS(2, w + o); R_LFS(0, r + b); R_LFS(1, w + k); R_FSUBS(0, 0, 2); R_FMADDS(0, 1, 0, 2); R_STFS(0, r + b);
}

/* =====================================================================================
 *  Sound: volumes, output mode, SE channels, BGM, movies
 * ===================================================================================== */

/* The volume state: r13-0x5124 scroll-list position, -0x5120 / -0x5128 / -0x5114 its offsets,
 * -0x511C / -0x5118 / -0x5110 / -0x510C the derived values; -0x5138 BGM volume, -0x5134 duck,
 * -0x513C base offset, -0x5130 / -0x512C the derived BGM values. */

/* PSO3_ScrollList_SetPosition_Thunk (original: 0x8012FF48, 11 ins).
 * Clears the scroll offset (r13-0x5120) and re-applies the stored position (r13-0x5124) with
 * PSO3_ScrollList_SetPosition. */
void port_ScrollList_SetPosition_Thunk(CPUState* ctx) {
    /* the stored position is re-applied after the offset is cleared */
    const u32 pos = g_u32(ctx, VOL_SCROLL_POS);
    g_w32(ctx, VOL_OFFSET1, 0);
    guest_call(ctx, PSO3_ScrollList_SetPosition, pos);
}

/* PSO3_ScrollList_SetPosition (original: 0x8012FFF8, 37 ins, frame 0x20).
 * Plays the cursor sound id r3 (PSO3_Audio_PlayById), derives the scroll volume values from r3 and the
 * offsets: -0x511C = r3 + off1 + off2, -0x5118 = off1 + off2, -0x5124 = r3, -0x5110 = (int)(r3 * k)
 * (k = the float at r2-0x6568), -0x510C = -0x5114 + that; then pushes the output volume. */
void port_ScrollList_SetPosition(CPUState* ctx) {
    const u32 pos = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    /* cursor sound, then the volume values derived from the position */
    guest_call(ctx, PSO3_Audio_PlayById, pos);
    const f64 f1 = sc_bias_s(ctx, sp + 8, pos);
    const u32 off1 = g_u32(ctx, VOL_OFFSET1);
    const u32 off2 = g_u32(ctx, VOL_OFFSET2);
    const u32 off3 = g_u32(ctx, VOL_OFFSET3);
    const f64 scaled = sc_fmuls(sc_pl(ctx, POOL_VOL_SCALE), f1);
    g_w32(ctx, VOL_SUM_ALL, off2 + (pos + off1));
    g_w32(ctx, VOL_SUM_OFFSETS, off2 + off1);
    g_w32(ctx, VOL_SCROLL_POS, pos);
    const u32 conv = sc_ctiwz(ctx, scaled, sp + 0x10);
    g_w32(ctx, VOL_SCALED, conv);
    g_w32(ctx, VOL_OUTPUT, off3 + conv);
    /* push the new output volume */
    guest_call(ctx, PSO3_Adx_SetOutVol_Thunk2, off3 + conv);
    port_frame_leave(ctx, 0x20);
}

/* =====================================================================================
 *  Texture list / PVM loaders
 * ===================================================================================== */

/* PSO3_TexList_LoadNamedPvmEx (original: 0x80149E84, 40 ins, frame 0xA0).
 * Args: r3 = file base name, r4 = texture list, r5 = decompression buffer size. Builds the path
 * (sprintf), reads the compressed file (PSO3_SetGlobal5C28_Call59138), decompresses it into a fresh
 * buffer of r5 bytes and uploads the textures to the GX texture list; frees both buffers.
 * Returns r3 = 1, or 0 when the file could not be read. */
void port_TexList_LoadNamedPvmEx(CPUState* ctx) {
    const u32 name = ctx->gpr[3], texlist = ctx->gpr[4], size = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0xA0);
    /* build the file path, read the compressed file */
    guest_call(ctx, K_scrc_sprintf, sp + TEX_STK_PATH, K_scrc_STR_PvmPath, name);
    const u32 file = guest_call(ctx, PSO3_SetGlobal5C28_Call59138, sp + TEX_STK_PATH);
    if (file == 0) {
        guest_call(ctx, K_scrc_SysFreeIfNotNull, 0);
        ctx->gpr[3] = 0;   /* file missing */
    } else {
        const u32 buf = guest_call(ctx, K_scrc_SysAlloc2, size);
        /* decompress, upload to the GX texture list, free both buffers */
        guest_call(ctx, K_scrc_PRS_Decompress, file, buf);
        guest_call(ctx, K_scrc_Gvr_UploadToGX, buf, texlist);
        guest_call(ctx, K_scrc_SysFreeIfNotNull, buf);
        guest_call(ctx, K_scrc_SysFreeIfNotNull, file);
        ctx->gpr[3] = 1;
    }
    port_frame_leave(ctx, 0xA0);
}

/* PSO3_TexList_LoadNamedPvm (original: 0x80149F24, 39 ins, frame 0xA0).
 * Same as PSO3_TexList_LoadNamedPvmEx with a fixed 0x100000-byte decompression buffer.
 * Args: r3 = file base name, r4 = texture list. Returns r3 = 1 / 0. */
void port_TexList_LoadNamedPvm(CPUState* ctx) {
    const u32 name = ctx->gpr[3], texlist = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0xA0);
    /* build the file path, read the compressed file */
    guest_call(ctx, K_scrc_sprintf, sp + TEX_STK_PATH, K_scrc_STR_PvmPath, name);
    const u32 file = guest_call(ctx, PSO3_SetGlobal5C28_Call59138, sp + TEX_STK_PATH);
    if (file == 0) {
        guest_call(ctx, K_scrc_SysFreeIfNotNull, 0);
        ctx->gpr[3] = 0;   /* file missing */
    } else {
        const u32 buf = guest_call(ctx, K_scrc_SysAlloc2, TEX_DEFAULT_BUF);
        /* decompress, upload to the GX texture list, free both buffers */
        guest_call(ctx, K_scrc_PRS_Decompress, file, buf);
        guest_call(ctx, K_scrc_Gvr_UploadToGX, buf, texlist);
        guest_call(ctx, K_scrc_SysFreeIfNotNull, buf);
        guest_call(ctx, K_scrc_SysFreeIfNotNull, file);
        ctx->gpr[3] = 1;
    }
    port_frame_leave(ctx, 0xA0);
}

/* PSO3_Window_CopyLayoutSlotK (original: 0x8014A428, 12 ins).
 * Remembers the current session mode and switches to mode 0x1A, asking for a mode-object rebuild. */
void port_Window_CopyLayoutSlotK(CPUState* ctx) {
    /* remember the current mode */
    guest_call(ctx, PSO3_Copy77E0To77DC);
    g_w32(ctx, SESSION_MODE, 0x1A);
    g_w32(ctx, SESSION_STATE, 1);   /* 1 = rebuild the mode object */
}

/* =====================================================================================
 *  Window objects (TWindow field +0x30 = state bits) and the chat window
 * ===================================================================================== */

/* PSO3_TWindow_IsIdleAndNotFlag4 (original: 0x8014E9C4, 19 ins).
 * Arg r3 = window. 0 when PSO3_Object_CheckBit0Of30Clear says so, else 1 when state bit 0x4 is clear. */
void port_TWindow_IsIdleAndNotFlag4(CPUState* ctx) {
    const u32 win = ctx->gpr[3];
    if (guest_call(ctx, PSO3_Object_CheckBit0Of30Clear, win) != 0) {
        ctx->gpr[3] = 0;
    } else {
        ctx->gpr[3] = ((g_u32(ctx, win + WIN_STATE) & WINST_CLOSE_REQ) == 0) ? 1u : 0u;
    }
}

/* PSO3_Window_BeginClose (original: 0x8014EA90, 35 ins).
 * Arg r3 = window. State word +0x30: bit 0 = open, bit 1 = closing, bit 2 = close requested,
 * bit 5 (0x20) = silent. Not open: just clears bit 2. Open and already closing: sets bit 2. Otherwise
 * plays the close sound (SE 0x51430, unless silent), clears bit 0 and sets bit 1 (closing). */
void port_Window_BeginClose(CPUState* ctx) {
    const u32 win = ctx->gpr[3];
    const u32 state = g_u32(ctx, win + WIN_STATE);
    /* not open: only drop the close request */
    if ((state & WINST_OPEN) == 0) {
        g_w32(ctx, win + WIN_STATE, state & ~WINST_CLOSE_REQ);
    } else if ((state & WINST_CLOSING) != 0) {   /* already closing: remember the request */
        g_w32(ctx, win + WIN_STATE, state | WINST_CLOSE_REQ);
    } else {   /* open: close sound, then open -> closing */
        if ((state & WINST_SILENT) == 0)
            guest_call(ctx, PSO3_SE_Play_80130608, 0x51430, 0, 0, 0);
        g_w32(ctx, win + WIN_STATE, g_u32(ctx, win + WIN_STATE) & ~WINST_OPEN);
        g_w32(ctx, win + WIN_STATE, g_u32(ctx, win + WIN_STATE) | WINST_CLOSING);
    }
}

/* PSO3_TWindow_CheckIdleAndFlag4 (original: 0x8014EE60, 65 ins, frame 0x20).
 * Args: r3 = a window, r4 / r5 = its two rectangle corner vectors, r6 = first candidate of a window
 * list (next at +0xC). Returns 0 when `a` is not a live idle window (state bit 7 set, bit 9 clear,
 * idle and bit 4 clear are required); otherwise the first candidate in the list (other than `a`)
 * that is such a window, whose "bit 8" state does not clash (not both have it) and whose rectangle
 * overlaps (PSO3_Geometry_AabbOverlaps2(cand, r4, r5)); 0 if none. */
void port_TWindow_CheckIdleAndFlag4(CPUState* ctx) {
    const u32 win = ctx->gpr[3], corner1 = ctx->gpr[4], corner2 = ctx->gpr[5];
    u32 candidate = ctx->gpr[6];
    if (guest_call(ctx, PSO3_Object_Get30Bit7, win) == 0 ||
        guest_call(ctx, PSO3_Object_Get30Bit9, win) != 0 ||
        guest_call(ctx, PSO3_TWindow_IsIdleAndNotFlag4, win) == 0) {
        ctx->gpr[3] = 0;
        return;
    }
    /* first other idle window that overlaps the rectangle */
    for (; candidate != 0; candidate = g_u32(ctx, candidate + TOBJ_NEXT)) {
        if (guest_call(ctx, PSO3_Object_Get30Bit7, candidate) == 0) continue;
        if (guest_call(ctx, PSO3_Object_Get30Bit9, candidate) != 0) continue;
        if (guest_call(ctx, PSO3_TWindow_IsIdleAndNotFlag4, candidate) == 0) continue;
        if (candidate == win) continue;
        if (guest_call(ctx, PSO3_Object_Get30Bit8, win) != 0) {
            if (guest_call(ctx, PSO3_Object_Get30Bit8, candidate) != 0) continue;
        }
        if (guest_call(ctx, PSO3_Geometry_AabbOverlaps2, candidate, corner1, corner2) != 0) {
            ctx->gpr[3] = candidate;
            return;
        }
    }
    ctx->gpr[3] = 0;
}

/* PSO3_TWindow_CheckIdleAndFlag4_Thunk (original: 0x8014EF7C, 11 ins).
 * Args: r3 = window, r4 = first candidate. Calls PSO3_TWindow_CheckIdleAndFlag4(win, win+0x34,
 * win+0x3C, cand). */
void port_TWindow_CheckIdleAndFlag4_Thunk(CPUState* ctx) {
    const u32 win = ctx->gpr[3], cand = ctx->gpr[4];
    ctx->gpr[3] = guest_call(ctx, PSO3_TWindow_CheckIdleAndFlag4, win, win + WIN_TARGET, win + WIN_TARGET + 8, cand);
}

  /* PSO3_Window_ApplyPreset_ThunkD (slot) */

/* PSO3_TWindowChat_PollSoftKeyboard (original: 0x80151A90, 63 ins).
 * Arg r3 = chat window. Returns 0 when there is no keyboard object (+0x24), or it has no finished
 * input; 1 when the keyboard was cancelled (lists reset) or finished (the entered text sent as a
 * chat message, or encoded back into the entry). */
void port_TWindowChat_PollSoftKeyboard(CPUState* ctx) {
    const u32 win = ctx->gpr[3];
    /* no keyboard object: nothing to poll */
    if (g_u32(ctx, win + CHAT_KEYBOARD) == 0) { ctx->gpr[3] = 0; return; }
    if (guest_call(ctx, PSO3_Object_Get64HalfBit4, g_u32(ctx, win + CHAT_KEYBOARD)) != 0) {     /* PSO3_Object_Get64HalfBit4: cancelled */
        guest_call(ctx, K_scrc_ResetLists, g_u32(ctx, win + CHAT_KEYBOARD));
        guest_call(ctx, PSO3_Object_Set1eBit5, win);
        ctx->gpr[3] = 1;
        return;
    }
    if (guest_call(ctx, PSO3_Object_Get64HalfBit0B, g_u32(ctx, win + CHAT_KEYBOARD)) == 0) {    /* PSO3_Object_Get64HalfBit0B: finished? */
        ctx->gpr[3] = 0;
        return;
    }
    /* finished: either take the selected entry or encode the typed text */
    guest_call(ctx, PSO3_Object_Set1eBit4, win);
    if (guest_call(ctx, PSO3_Object_Get64HalfBit5, g_u32(ctx, win + CHAT_KEYBOARD)) != 0) {
        const u32 selected = guest_call(ctx, PSO3_Object_GetByte69, g_u32(ctx, win + CHAT_KEYBOARD));
        const u32 entry = guest_call(ctx, PSO3_GameData_GetEntry54, (u32)(s32)(s8)selected);
        guest_call(ctx, PSO3_Struct50_CopyRows, g_u32(ctx, win + CHAT_ENTRY), entry);
        if (g_u32(ctx, g_u32(ctx, win + CHAT_ENTRY)) == 3 && guest_call(ctx, K_scrc_IsLobbyChat, win) == 0) {
            const u32 snd = guest_call(ctx, PSO3_GameData_GetEntry58ViaThunk3, g_u32(ctx, win + CHAT_ENTRY) + 4);  /* GetEntry58ViaThunk3 */
            guest_call(ctx, PSO3_SE_Play_Thunk4, snd);
        }
    } else {
        guest_call(ctx, PSO3_TWindowChat_EncodeInput, g_u32(ctx, win + CHAT_KEYBOARD), g_u32(ctx, win + CHAT_ENTRY) + 4);   /* EncodeInput */
    }
    guest_call(ctx, K_scrc_ResetLists, g_u32(ctx, win + CHAT_KEYBOARD));
    ctx->gpr[3] = 1;
}

/* PSO3_TWindowChat_CreateInputWidgetUnlessClosing (original: 0x80151D24, 27 ins).
 * Arg r3 = chat window. When PSO3_TWindowChat_IsClosing is non-zero: resets and recreates the input,
 * clears flag 1 of +0x1E, sets flag 2, clears the keyboard control's flags (+0x2C) and creates the
 * input widget. */
void port_TWindowChat_CreateInputWidgetUnlessClosing(CPUState* ctx) {
    const u32 win = ctx->gpr[3];
    if (guest_call(ctx, PSO3_TWindowChat_IsClosing, win) != 0) {
        guest_call(ctx, PSO3_TWindowChat_ResetAndCreateInput, win);
        guest_call(ctx, PSO3_TWindowChat_CreateInputWidget_Thunk, win);
        g_w16(ctx, win + CHAT_FLAGS, g_u16(ctx, win + CHAT_FLAGS) & ~CHATF_BIT0);
        g_w16(ctx, win + CHAT_FLAGS, g_u16(ctx, win + CHAT_FLAGS) | CHATF_KEYBOARD_OPEN);
        guest_call(ctx, PSO3_Object_Clear64BitsB, g_u32(ctx, win + CHAT_KBCTRL));
        guest_call(ctx, K_scrc_CreateInputWidget, win);
    }
}

/* PSO3_TWindowChat_UpdateActiveInput (original: 0x80151FD4, 139 ins).
 * Arg r3 = chat window. Needs a player battle context. With the keyboard open (flag 2 of +0x1E): handles
 * the reset-input shortcuts, polls the soft keyboard and closes the input widgets when it finished.
 * Otherwise steps the input state byte at +0x1C (0 = poll keyboard, 1 = async result, 2 = window entry
 * flags + SE, 3 = entry flags, input-bit-4 or lobby chat) and, when the step reports input in input
 * mode, finishes with chat_close_and_flag. */
void port_TWindowChat_UpdateActiveInput(CPUState* ctx) {
    const u32 win = ctx->gpr[3];
    const u32 player_ctx = guest_call(ctx, K_scrc_PlayerBattleCtx, g_u32(ctx, G_GAME_HUD_SEAT));
    if (player_ctx == 0) return;
    if ((g_u16(ctx, win + CHAT_FLAGS) & CHATF_KEYBOARD_OPEN) != 0) {
        guest_call(ctx, PSO3_FollowCamera_HandleResetInput, win);
        if (guest_call(ctx, PSO3_TWindowChat_PollSoftKeyboard, win) != 0)
            guest_call(ctx, K_scrc_CloseInputWidgets, win);
        return;
    }
    /* input state: 0 keyboard, 1 async result, 2 window entry + SE, 3 entry flags */
    switch (g_s8(ctx, win + CHAT_INPUT_STATE)) {
    case 0:
        if (guest_call(ctx, PSO3_TWindowChat_PollSoftKeyboard, win) != 0 && guest_call(ctx, K_scrc_IsInputModeActive, win) != 0)
            chat_close_and_flag(ctx, win, player_ctx);
        break;
    case 1:
        if (guest_call(ctx, PSO3_Object_ProcessAsyncResult, win) != 0 && guest_call(ctx, K_scrc_IsInputModeActive, win) != 0)  /* ProcessAsyncResult */
            chat_close_and_flag(ctx, win, player_ctx);
        break;
    case 2:
        if (guest_call(ctx, PSO3_WindowEntry_GetFlagsAndPlaySE, win) != 0 && guest_call(ctx, K_scrc_IsInputModeActive, win) != 0)  /* WindowEntry_GetFlagsAndPlaySE */
            chat_close_and_flag(ctx, win, player_ctx);
        break;
    case 3:
        if (guest_call(ctx, PSO3_TWindow_GetEntryFlags, win) != 0 && guest_call(ctx, K_scrc_IsInputModeActive, win) != 0) {   /* TWindow_GetEntryFlags */
            if (guest_call(ctx, PSO3_Object_Get1eBit4, win) != 0) {
                chat_close_and_flag(ctx, win, player_ctx);
            } else if (guest_call(ctx, K_scrc_IsLobbyChat, win) == 0) {
                guest_call(ctx, K_scrc_CloseInputWidgets, win);
                g_w16(ctx, win + CHAT_FLAGS, g_u16(ctx, win + CHAT_FLAGS) | CHATF_KEYBOARD_OPEN);
            }
        }
        break;
    default:
        break;
    }
}

/* PSO3_TWindowChat_UpdateOpenClose (original: 0x80152218, 124 ins, frame 0x20).
 * Arg r3 = chat window. Needs a player battle context. Keyboard open (flag 2): the confirm button
 * (0x200) pressed without the modifier closes it (clears flag 2, closes / recreates the widgets, lobby
 * chat: preset G + clear warp flags). Keyboard closed: button 0x200 (with the keyboard control flag or
 * input mode) resets the lists, closes the widgets, sets flag 2 and recreates the widget (lobby chat:
 * preset D); otherwise button 0x400 steps the input state byte (+0x1C, skipping 1 with flag 0x800,
 * wrapping at 4) and recreates the widget. */
void port_TWindowChat_UpdateOpenClose(CPUState* ctx) {
    const u32 win = ctx->gpr[3];
    const u32 player_ctx = guest_call(ctx, K_scrc_PlayerBattleCtx, g_u32(ctx, G_GAME_HUD_SEAT));
    if (player_ctx == 0) return;
    if ((g_u16(ctx, win + CHAT_FLAGS) & CHATF_KEYBOARD_OPEN) != 0) {
        if (guest_call(ctx, K_scrc_Pad_IsPressed, K_scrc_PadState, CHAT_PAD_OPEN) == 0) return;
        const u32 modifier_mask = guest_call(ctx, PSO3_GameData_TestFlags10ViaThunk2, g_u32(ctx, G_GAME_HUD_SEAT));
        if (guest_call(ctx, K_scrc_Pad_IsHeld, K_scrc_PadState, modifier_mask) != 0) return;
        g_w16(ctx, win + CHAT_FLAGS, g_u16(ctx, win + CHAT_FLAGS) & ~CHATF_KEYBOARD_OPEN);
        guest_call(ctx, K_scrc_CloseInputWidgets, win);
        guest_call(ctx, K_scrc_CreateInputWidget, win);
        if (guest_call(ctx, K_scrc_IsLobbyChat, win) != 0) {
            guest_call(ctx, PSO3_Window_ApplyPreset_ThunkG, g_u32(ctx, G_GAME_HUD_SEAT));
            guest_call(ctx, PSO3_TObjPlayer_ClearWarpFlags, player_ctx);
        }
        return;
    }
    /* keyboard closed: the open button (re)creates the input widget */
    bool open_it = false;
    if (guest_call(ctx, PSO3_TKeyBoardControl_GetFlag100, g_u32(ctx, win + CHAT_KBCTRL)) != 0) {
        if (guest_call(ctx, K_scrc_IsInputModeActive, win) != 0 &&
            guest_call(ctx, K_scrc_Pad_IsPressed, K_scrc_PadState, CHAT_PAD_OPEN) != 0)
            open_it = true;
    } else {
        open_it = true;
    }
    if (open_it) {
        if (guest_call(ctx, K_scrc_IsInputModeActive, win) != 0 &&
            guest_call(ctx, K_scrc_Pad_IsPressed, K_scrc_PadState, CHAT_PAD_OPEN) != 0)
            guest_call(ctx, K_scrc_ResetLists, g_u32(ctx, win + CHAT_KEYBOARD));
        guest_call(ctx, K_scrc_CloseInputWidgets, win);
        g_w16(ctx, win + CHAT_FLAGS, g_u16(ctx, win + CHAT_FLAGS) | CHATF_KEYBOARD_OPEN);
        guest_call(ctx, K_scrc_CreateInputWidget, win);
        if (guest_call(ctx, K_scrc_IsLobbyChat, win) != 0) {
            guest_call(ctx, K_scrc_GetBySlot_Thunk2, player_ctx);
            guest_call(ctx, K_scrc_ApplyPresetD, g_u32(ctx, G_GAME_HUD_SEAT));
        }
        return;
    }
    /* otherwise the cycle button steps the input state (skipping 1 with the skip flag, wrapping at 4) */
    if (guest_call(ctx, K_scrc_Pad_IsPressed, K_scrc_PadState, CHAT_PAD_CYCLE) == 0) return;
    if (guest_call(ctx, PSO3_Object_CheckFields, g_u32(ctx, win + CHAT_KEYBOARD)) != 0) return;
    guest_call(ctx, K_scrc_CloseInputWidgets, win);
    g_w8(ctx, win + CHAT_INPUT_STATE, g_u8(ctx, win + CHAT_INPUT_STATE) + 1u);
    if ((g_u16(ctx, win + CHAT_FLAGS) & CHATF_SKIP_STATE1) != 0 && g_u8(ctx, win + CHAT_INPUT_STATE) == 1)
        g_w8(ctx, win + CHAT_INPUT_STATE, g_u8(ctx, win + CHAT_INPUT_STATE) + 1u);
    const u32 input_state = g_u8(ctx, win + CHAT_INPUT_STATE);
    if ((s8)input_state >= CHAT_STATE_COUNT)
        g_w8(ctx, win + CHAT_INPUT_STATE, input_state - CHAT_STATE_COUNT);
    guest_call(ctx, K_scrc_CreateInputWidget, win);
}

/* PSO3_TWindowChat_Update (original: 0x8015261C, 36 ins).
 * Arg r3 = chat window. Unless closing or flag bit 3 / 4 of +0x1E is set (PSO3_Object_Get1eBit3 /
 * Get1eBit4): updates open / close and the active input, then sets flag 4 of +0x1E when the keyboard
 * object has fields (PSO3_Object_CheckFields), else clears it. */
void port_TWindowChat_Update(CPUState* ctx) {
    const u32 win = ctx->gpr[3];
    if (guest_call(ctx, PSO3_TWindowChat_IsClosing, win) != 0) return;
    if (guest_call(ctx, PSO3_Object_Get1eBit3, win) != 0) return;
    if (guest_call(ctx, PSO3_Object_Get1eBit4, win) != 0) return;
    guest_call(ctx, PSO3_TWindowChat_UpdateOpenClose, win);
    guest_call(ctx, PSO3_TWindowChat_UpdateActiveInput, win);
    if (guest_call(ctx, PSO3_Object_CheckFields, g_u32(ctx, win + CHAT_KEYBOARD)) != 0)
        g_w16(ctx, win + CHAT_FLAGS, g_u16(ctx, win + CHAT_FLAGS) | CHATF_HAS_TEXT);
    else
        g_w16(ctx, win + CHAT_FLAGS, g_u16(ctx, win + CHAT_FLAGS) & ~CHATF_HAS_TEXT);
}

/* PSO3_ShortCut_Invoke_ThunkB (original: 0x801558B8, 20 ins, frame 0x20).
 * Args: r3 (unused), r4 = shortcut index. Copies the 3-word member-function pointer at 0x8045AEA0
 * into the frame (sp+8..0x10) and invokes PSO3_ShortCut_Invoke(index, &ptmf). Returns its result. */
void port_ShortCut_Invoke_ThunkB(CPUState* ctx) {
    const u32 index = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x20);
    /* copy the fixed member-function pointer into the frame and invoke it */
    const u32 src = SHORTCUT_PTMF_SRC;
    g_w32(ctx, sp + STK_PTMF, g_u32(ctx, src));
    g_w32(ctx, sp + STK_PTMF + 4, g_u32(ctx, src + 4));
    g_w32(ctx, sp + STK_PTMF + 8, g_u32(ctx, src + 8));
    ctx->gpr[3] = guest_call(ctx, PSO3_ShortCut_Invoke, index, sp + STK_PTMF);
    port_frame_leave(ctx, 0x20);
}

/* PSO3_ShortCut_Invoke (original: 0x801559C4, 18 ins).
 * Args: r3 = shortcut index, r4 = pointer to a member-function-pointer triple {this adjust, virtual
 * table offset (< 0 = plain function), function / vptr offset}. Looks the shortcut object up
 * (PSO3_ShortCut_GetEntry); 0 when there is none, else calls the member function on it through
 * __ptmf_scall semantics (this += adjust; a virtual one fetches the function from the vtable) and
 * returns its result. */
void port_ShortCut_Invoke(CPUState* ctx) {
    const u32 ptmf = ctx->gpr[4];
    /* the shortcut object of the index */
    const u32 entry = guest_call(ctx, PSO3_ShortCut_GetEntry, ctx->gpr[3]);
    if (entry == 0) { ctx->gpr[3] = 0; return; }
    /* this += adjust; a virtual member is looked up in the vtable */
    const u32 self = entry + g_u32(ctx, ptmf + PTMF_ADJUST);
    const s32 voff = g_s32(ctx, ptmf + PTMF_VOFF);
    u32 fn = g_u32(ctx, ptmf + PTMF_FN);
    if (voff >= 0)
        fn = g_u32(ctx, g_u32(ctx, self + fn) + (u32)voff);
    ctx->gpr[12] = fn;
    ctx->gpr[3] = guest_call(ctx, fn, self);
}

/* PSO3_Window_OpenDialogWithSE (original: 0x80156334, 54 ins, frame 0x20).
 * Arg r3 = window controller; its dialog window is at +0x34. Without a window nothing happens; without
 * a local player object the window starts closing. In scene sub-mode 0xF the window is moved to
 * (its own x, the y of widget 0xBB when a shortcut is active, else of widget 0xBA) with
 * PSO3_Vec2_Copy_Thunk10 and opened with its sound; in other modes it opens when the object flag
 * (r13-0x5BB8 slot) is set and closes otherwise. */
void port_Window_OpenDialogWithSE(CPUState* ctx) {
    const u32 ctrl = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    if (g_u32(ctx, ctrl + CTRL_DIALOG_WIN) != 0) {
        if (guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, g_u32(ctx, G_GAME_HUD_SEAT)) == 0) {
            guest_call(ctx, PSO3_Window_BeginClose, g_u32(ctx, ctrl + CTRL_DIALOG_WIN));
        } else if (guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0) == 0xF) {
            /* sub-mode 0xF: keep x, take y from widget 0xBB (shortcut active) or 0xBA, then open */
            const u32 win = g_u32(ctx, ctrl + CTRL_DIALOG_WIN);
            sc_stfs(ctx, sp + STK_DIALOG_POS, sc_lfs(ctx, win + WIN_TARGET));
            u32 pos;
            if (guest_call(ctx, PSO3_ShortCut_Invoke_ThunkC, g_u32(ctx, G_GAME_HUD_SEAT)) != 0)   /* ShortCut_Invoke_ThunkC */
                pos = guest_call(ctx, PSO3_UiLayout_GetWidgetPos, 0xBB);
            else
                pos = guest_call(ctx, PSO3_UiLayout_GetWidgetPos, 0xBA);
            sc_stfs(ctx, sp + STK_DIALOG_POS + 4, sc_lfs(ctx, pos + 4));
            guest_call(ctx, PSO3_Vec2_Copy_Thunk10, g_u32(ctx, ctrl + CTRL_DIALOG_WIN), sp + STK_DIALOG_POS);
            guest_call(ctx, PSO3_TWindow_OpenWithSE, g_u32(ctx, ctrl + CTRL_DIALOG_WIN));
        } else if (guest_call(ctx, PSO3_Object_GetFlag, g_u32(ctx, G_GAME_HUD_SEAT)) != 0) {
            guest_call(ctx, PSO3_TWindow_OpenWithSE, g_u32(ctx, ctrl + CTRL_DIALOG_WIN));
        } else {
            guest_call(ctx, PSO3_Window_BeginClose, g_u32(ctx, ctrl + CTRL_DIALOG_WIN));
        }
    }
    port_frame_leave(ctx, 0x20);
}

/* PSO3_Window_CloseAndReopen (original: 0x8015640C, 22 ins).
 * Arg r3 = window controller; its window at +0x30 starts closing while a shortcut is active
 * (ThunkC), otherwise it is (re)opened with its sound. Nothing without a window. */
void port_Window_CloseAndReopen(CPUState* ctx) {
    const u32 ctrl = ctx->gpr[3];
    if (g_u32(ctx, ctrl + CTRL_REOPEN_WIN) != 0) {
        if (guest_call(ctx, PSO3_ShortCut_Invoke_ThunkC, g_u32(ctx, G_GAME_HUD_SEAT)) != 0)
            guest_call(ctx, PSO3_Window_BeginClose, g_u32(ctx, ctrl + CTRL_REOPEN_WIN));
        else
            guest_call(ctx, PSO3_TWindow_OpenWithSE, g_u32(ctx, ctrl + CTRL_REOPEN_WIN));
    }
}

/* PSO3_Window_OpenWithSEStub (original: 0x80156464, 33 ins).
 * Arg r3 = window controller; its window at +0x38 is closed when a shortcut is active
 * (ThunkC / ThunkA), or in split-screen mode while the radar does not draw; otherwise it is opened
 * with its sound. Does nothing without a window. */
void port_Window_OpenWithSEStub(CPUState* ctx) {
    const u32 ctrl = ctx->gpr[3];
    const u32 win = g_u32(ctx, ctrl + CTRL_RADAR_WIN);
    if (win == 0) return;
    const u32 slot = g_u32(ctx, G_GAME_HUD_SEAT);
    /* close under a shortcut, or in split screen while the radar is not drawn */
    bool close = false;
    if (guest_call(ctx, K_scrc_ShortCut_ThunkC, slot) != 0) {
        close = true;
    } else if (guest_call(ctx, K_scrc_ShortCut_ThunkA, ctrl, g_u32(ctx, G_GAME_HUD_SEAT)) != 0) {
        close = true;
    } else if (guest_call(ctx, PSO3_SplitScreen_IsActive_800C64F0) != 0) {
        if (guest_call(ctx, PSO3_TRaderMapCore_ShouldDrawViaThunk) == 0)
            close = true;
    }
    if (close) guest_call(ctx, K_scrc_Window_BeginClose, g_u32(ctx, ctrl + CTRL_RADAR_WIN));
    else       guest_call(ctx, K_scrc_Window_OpenWithSE, g_u32(ctx, ctrl + CTRL_RADAR_WIN));
}

/* PSO3_ShortCut_ProcessInputForScene (original: 0x801564E8, 37 ins).
 * Arg r3 = window controller. In scene sub-mode 0xF with no shortcut active and the object flag clear:
 * when the modifier button of the local player's game data is newly pressed, toggles the flags with
 * PSO3_GameData_ModifyFlagsWithGlobal. */
void port_ShortCut_ProcessInputForScene(CPUState* ctx) {
    const u32 ctrl = ctx->gpr[3];
    if (guest_call(ctx, K_scrc_Scene_GetCurrentSub) != 0xF) return;
    if (guest_call(ctx, K_scrc_ShortCut_ThunkC, g_u32(ctx, G_GAME_HUD_SEAT)) != 0) return;
    if (guest_call(ctx, K_scrc_ShortCut_ThunkA, ctrl, g_u32(ctx, G_GAME_HUD_SEAT)) != 0) return;
    if (guest_call(ctx, K_scrc_Object_GetFlag, g_u32(ctx, G_GAME_HUD_SEAT)) != 0) return;
    const u32 button = guest_call(ctx, PSO3_GameData_TestFlags10ViaThunk2, g_u32(ctx, G_GAME_HUD_SEAT));   /* TestFlags10ViaThunk2 */
    if (guest_call(ctx, K_scrc_Pad_IsPressed, K_scrc_PadState, button) != 0)
        guest_call(ctx, PSO3_GameData_ModifyFlagsWithGlobal, g_u32(ctx, G_GAME_HUD_SEAT));
}

/* PSO3_TWindowTradeRequest_Create (original: 0x80156608, 48 ins).
 * Arg r3 = window controller. Creates (+0x44) the trade-request window object (0x24 bytes,
 * PSO3_TWindowTradeRequest_Ctor) when the trade bit of the global at 0x4FC4 is set, no shortcut or
 * object flag blocks it, the card-get window (+0x40) is absent and the entry (+0x3C) is absent or not
 * active; otherwise marks an existing one for deletion and clears the slot. */
void port_TWindowTradeRequest_Create(CPUState* ctx) {
    const u32 ctrl = ctx->gpr[3];
    /* decide whether the window should exist */
    bool create = false;
    if (guest_call(ctx, PSO3_Global_Get4fc4Bit2) != 0 &&
        guest_call(ctx, K_scrc_Object_GetFlag, g_u32(ctx, G_GAME_HUD_SEAT)) == 0 &&
        guest_call(ctx, K_scrc_ShortCut_ThunkC, g_u32(ctx, G_GAME_HUD_SEAT)) == 0 &&
        g_u32(ctx, ctrl + CTRL_GETCOMCARD_WIN) == 0) {
        const u32 entry = g_u32(ctx, ctrl + CTRL_CHAT_WIN);
        if (entry == 0 || guest_call(ctx, PSO3_WEntry_IsActive, entry) == 0)
            create = true;
    }
    if (!create) {
        const u32 w = g_u32(ctx, ctrl + CTRL_TRADEREQ_WIN);
        if (w != 0) {
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, w);
            g_w32(ctx, ctrl + CTRL_TRADEREQ_WIN, 0);
        }
    } else if (g_u32(ctx, ctrl + CTRL_TRADEREQ_WIN) == 0) {
        u32 obj = guest_call(ctx, K_scrc_Heap_Alloc, TRADEREQ_SIZE);
        if (obj != 0) obj = guest_call(ctx, PSO3_TWindowTradeRequest_Ctor, obj, ctrl);    /* TWindowTradeRequest_Ctor */
        g_w32(ctx, ctrl + CTRL_TRADEREQ_WIN, obj);
    }
}

/* PSO3_TWindowTradeRequest_CreateFromShortCut (original: 0x801566C8, 56 ins).
 * Arg r3 = window controller. First forgets a dead card-get window (+0x40). Then creates it (0x2C
 * bytes, PSO3_TWindowGetComCard_Ctor) under the mirrored conditions of PSO3_TWindowTradeRequest_Create
 * (bit 0 of the 0x4FC4 global, trade-request window +0x44 absent) or deletes it. */
void port_TWindowTradeRequest_CreateFromShortCut(CPUState* ctx) {
    const u32 ctrl = ctx->gpr[3];
    u32 w = g_u32(ctx, ctrl + CTRL_GETCOMCARD_WIN);
    if (w != 0 && guest_call(ctx, PSO3_TObject_IsAliveChain_8013453C, w) == 0)
        g_w32(ctx, ctrl + CTRL_GETCOMCARD_WIN, 0);
    /* decide whether the card-get window should exist */
    bool create = false;
    if (guest_call(ctx, PSO3_Global_Get4fc4Bit0_80151544) != 0 &&
        guest_call(ctx, K_scrc_Object_GetFlag, g_u32(ctx, G_GAME_HUD_SEAT)) == 0 &&
        guest_call(ctx, K_scrc_ShortCut_ThunkC, g_u32(ctx, G_GAME_HUD_SEAT)) == 0 &&
        g_u32(ctx, ctrl + CTRL_TRADEREQ_WIN) == 0) {
        const u32 entry = g_u32(ctx, ctrl + CTRL_CHAT_WIN);
        if (entry == 0 || guest_call(ctx, PSO3_WEntry_IsActive, entry) == 0)
            create = true;
    }
    if (!create) {
        w = g_u32(ctx, ctrl + CTRL_GETCOMCARD_WIN);
        if (w != 0) {
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, w);
            g_w32(ctx, ctrl + CTRL_GETCOMCARD_WIN, 0);
        }
    } else if (g_u32(ctx, ctrl + CTRL_GETCOMCARD_WIN) == 0) {
        u32 obj = guest_call(ctx, K_scrc_Heap_Alloc, GETCOMCARD_SIZE);
        if (obj != 0) obj = guest_call(ctx, PSO3_TWindowGetComCard_Ctor, obj, ctrl);    /* TWindowGetComCard_Ctor */
        g_w32(ctx, ctrl + CTRL_GETCOMCARD_WIN, obj);
    }
}

/* PSO3_TWindowChat_CloseIfNotInBattle (original: 0x801567A8, 66 ins).
 * Arg r3 = window controller; its chat window is at +0x3C. Counts down the halfword at +0x22; closes
 * the chat (PSO3_TWindowChat_Close) when there is no player battle context, when bit 1cB / the object
 * flag is set, when no shortcut allows it (flag 0x40 of the shortcut manager's halfword +0x1C, ThunkC)
 * or when ShortCut_Invoke_ThunkB says so. Otherwise keeps the input widget alive: creates it unless
 * closing, resets and recreates it when the chat has message input waiting
 * (PSO3_Scene_SendChatMessage_Thunk2), and recreates the widget in input mode. */
void port_TWindowChat_CloseIfNotInBattle(CPUState* ctx) {
    const u32 ctrl = ctx->gpr[3];
    const u32 chat = g_u32(ctx, ctrl + CTRL_CHAT_WIN);
    if (chat == 0) return;
    const s32 timer = g_s16(ctx, ctrl + CTRL_CHAT_TIMER);
    if (timer > 0) g_w16(ctx, ctrl + CTRL_CHAT_TIMER, (u32)(timer - 1));
    const u32 player = guest_call(ctx, K_scrc_PlayerBattleCtx, g_u32(ctx, G_GAME_HUD_SEAT));
    if (player == 0) {
        guest_call(ctx, PSO3_TWindowChat_Close, g_u32(ctx, ctrl + CTRL_CHAT_WIN));
        return;
    }
    /* conditions that close the chat */
    bool close = false;
    if (guest_call(ctx, PSO3_Object_GetBit1cB, player) != 0) {
        close = true;
    } else if (guest_call(ctx, K_scrc_Object_GetFlag, g_u32(ctx, G_GAME_HUD_SEAT)) != 0) {
        close = true;
    } else {
        bool check_invoke = true;
        const u32 mgr = g_u32(ctx, G_WINCTRL_INSTANCE);
        if ((g_u16(ctx, mgr + SHORTCUT_MGR_FLAGS) & SHORTCUTF_HELD) == 0) {
            if (guest_call(ctx, K_scrc_ShortCut_ThunkC, g_u32(ctx, G_GAME_HUD_SEAT)) != 0) {
                close = true;
                check_invoke = false;
            }
        }
        if (check_invoke && guest_call(ctx, PSO3_ShortCut_Invoke_ThunkB, ctrl, g_u32(ctx, G_GAME_HUD_SEAT)) != 0)
            close = true;       /* PSO3_ShortCut_Invoke_ThunkB */
    }
    if (close) {
        guest_call(ctx, PSO3_TWindowChat_Close, g_u32(ctx, ctrl + CTRL_CHAT_WIN));
        return;
    }
    /* keep the input widget alive */
    guest_call(ctx, PSO3_TWindowChat_CreateInputWidgetUnlessClosing, g_u32(ctx, ctrl + CTRL_CHAT_WIN));      /* CreateInputWidgetUnlessClosing */
    if (guest_call(ctx, PSO3_Object_Get1eBit3, g_u32(ctx, ctrl + CTRL_CHAT_WIN)) != 0) {
        if (guest_call(ctx, PSO3_Scene_SendChatMessage_Thunk2, ctrl + CTRL_CHAT_MSG) != 0)
            guest_call(ctx, PSO3_TWindowChat_ResetAndCreateInput, g_u32(ctx, ctrl + CTRL_CHAT_WIN));         /* ResetAndCreateInput */
    }
    if (guest_call(ctx, PSO3_Object_Get1eBit4, g_u32(ctx, ctrl + CTRL_CHAT_WIN)) != 0)
        guest_call(ctx, PSO3_TWindowChat_CreateInputWidget_Thunk, g_u32(ctx, ctrl + CTRL_CHAT_WIN));  /* CreateInputWidget_Thunk */
}

/* PSO3_TWindowCtrl_UpdatePartyWindows (original: 0x801568D0, 68 ins, frame 0x30).
 * Arg r3 = window controller. For its three party windows (+0x7C + 4 * i): with a live window not
 * flagged (PSO3_Object_Mask4_4), reads the window's player slot, clears that slot's byte in the table
 * at r13-0x4400 when the player has no battle context, and closes the window when there is none, or
 * the object flag / a shortcut / the controller's halfword bit is set; otherwise opens it with its
 * sound, and when its float at +0x38 differs from the running layout value moves it there (and sets
 * +0x54 = 0xF). The running value starts at the widget position 0xB3 and advances by the float at
 * r2-0x6100 per opened window. */
void port_TWindowCtrl_UpdatePartyWindows(CPUState* ctx) {
    const u32 ctrl = ctx->gpr[3];
    guest_call(ctx, PSO3_UiLayout_GetWidgetPos_Thunk3, 0xB3);                         /* PSO3_UiLayout_GetWidgetPos_Thunk3 -> f1 */
    f64 y = ctx->fpr[1];   /* running y of the next party window */                                        /* f31 */
    for (u32 i = 0; i < 3; i++) {
        const u32 win = g_u32(ctx, ctrl + CTRL_PARTY_WINS + 4 * i);
        if (win == 0) continue;
        if (guest_call(ctx, PSO3_Object_Mask4_4, win) != 0) continue;
        const s32 slot = (s32)(s16)guest_call(ctx, PSO3_Object_GetSignedHalf20, win);
        const u32 battle_ctx = guest_call(ctx, K_scrc_PlayerBattleCtx, (u32)slot);
        if (battle_ctx == 0)
            g_w8(ctx, G_SHOP_SEAT_STATES + (u32)slot, 0);
        bool close = true;
        if (battle_ctx != 0 &&
            guest_call(ctx, K_scrc_Object_GetFlag, g_u32(ctx, G_GAME_HUD_SEAT)) == 0 &&
            guest_call(ctx, K_scrc_ShortCut_ThunkC, g_u32(ctx, G_GAME_HUD_SEAT)) == 0 &&
            guest_call(ctx, PSO3_Object_Get1cHalfBit1, ctrl) == 0)
            close = false;
        if (close) {
            guest_call(ctx, K_scrc_Window_BeginClose, win);
            continue;
        }
        guest_call(ctx, K_scrc_Window_OpenWithSE, win);
        if (sc_lfs(ctx, win + WIN_TARGET_Y) != y) {
            sc_stfs(ctx, win + WIN_TARGET_Y, y);
            g_w32(ctx, win + WIN_STEPS, 0xF);
        }
        /* next window sits one step further */
        y = sc_fadds(y, sc_pl(ctx, POOL_PARTY_STEP_Y));
    }
}

/* PSO3_TWindowCtrl_UpdateAllHudWindows (original: 0x801569EC, 29 ins).
 * Arg r3 = window controller. Runs, in order: party windows, chat close check, card-get window,
 * trade-request window, dead-object cleanup, shortcut input, window open stub, close-and-reopen,
 * dialog window, cosine colour motion. */
void port_TWindowCtrl_UpdateAllHudWindows(CPUState* ctx) {
    const u32 ctrl = ctx->gpr[3];
    guest_call(ctx, PSO3_TWindowCtrl_UpdatePartyWindows, ctrl);
    guest_call(ctx, PSO3_TWindowChat_CloseIfNotInBattle, ctrl);
    guest_call(ctx, PSO3_TWindowTradeRequest_CreateFromShortCut, ctrl);
    guest_call(ctx, PSO3_TWindowTradeRequest_Create, ctrl);
    guest_call(ctx, PSO3_TObject_IsAliveChain_Thunk4, ctrl);
    guest_call(ctx, PSO3_ShortCut_ProcessInputForScene, ctrl);
    guest_call(ctx, PSO3_Window_OpenWithSEStub, ctrl);
    guest_call(ctx, PSO3_Window_CloseAndReopen, ctrl);
    guest_call(ctx, PSO3_Window_OpenDialogWithSE, ctrl);
    guest_call(ctx, PSO3_Obj_UpdateCosineMotion, ctrl);
}

/* PSO3_TWindowCtrl_StepOpenSequence (original: 0x80156A60, 65 ins).
 * Arg r3 = window controller. Plays the staggered opening of the party windows: s16 +0x1E is the frame
 * counter (wrapping at 0x7530), s16 +0x20 the step. When the counter equals the step's entry in the
 * delay table (0x803F2C74 in split-screen mode, 0x803F2C80 otherwise) the step's window
 * (+0x4C + 4 * step / +0x7C + 4 * step) gets its flag bit cleared (PSO3_Flags4_ClearBit1) and the step
 * advances; in normal mode the party windows are updated and the window's +0x54 cleared first. */
void port_TWindowCtrl_StepOpenSequence(CPUState* ctx) {
    const u32 ctrl = ctx->gpr[3];
    const bool split = guest_call(ctx, PSO3_SplitScreen_IsActive_800C64F0) != 0;
    /* the step opens its window when the frame counter reaches the step's delay */
    const s32 step = g_s16(ctx, ctrl + CTRL_STEP);
    const s32 counter = g_s16(ctx, ctrl + CTRL_STEP_FRAME);
    if (split) {
        if (counter == g_s16(ctx, OPEN_DELAYS_SPLIT + (u32)step * 2)) {
            const u32 w = g_u32(ctx, ctrl + (u32)step * 4 + CTRL_SPLIT_WINS);
            if (w != 0) guest_call(ctx, PSO3_Flags4_ClearBit1, w);
            g_w16(ctx, ctrl + CTRL_STEP, (u32)(g_s16(ctx, ctrl + CTRL_STEP) + 1));
        }
    } else {
        if (counter == g_s16(ctx, OPEN_DELAYS_NORMAL + (u32)step * 2)) {
            const u32 w = g_u32(ctx, ctrl + (u32)step * 4 + CTRL_PARTY_WINS);
            if (w != 0) {
                guest_call(ctx, PSO3_Flags4_ClearBit1, w);
                guest_call(ctx, PSO3_TWindowCtrl_UpdatePartyWindows, ctrl);
                const u32 w2 = g_u32(ctx, ctrl + (u32)g_s16(ctx, ctrl + CTRL_STEP) * 4 + CTRL_PARTY_WINS);
                g_w32(ctx, w2 + WIN_STEPS, 0);
            }
            g_w16(ctx, ctrl + CTRL_STEP, (u32)(g_s16(ctx, ctrl + CTRL_STEP) + 1));
        }
    }
    /* count the frame; wrap very large counters */
    s32 c = g_s16(ctx, ctrl + CTRL_STEP_FRAME);
    if (c > OPEN_COUNTER_WRAP_AT)
        g_w16(ctx, ctrl + CTRL_STEP_FRAME, (u32)(c - OPEN_COUNTER_WRAP_BY));
    g_w16(ctx, ctrl + CTRL_STEP_FRAME, (u32)(g_s16(ctx, ctrl + CTRL_STEP_FRAME) + 1));
}

/* PSO3_TWindowCtrl_Update (original: 0x80156B64, 14 ins).
 * Arg r3 = window controller. Steps the open sequence, updates all HUD windows, then runs
 * PSO3_Trade_UpdateAndSendMatchResult (HOST EFFECT: may send a trade packet). */
void port_TWindowCtrl_Update(CPUState* ctx) {
    const u32 ctrl = ctx->gpr[3];
    guest_call(ctx, PSO3_TWindowCtrl_StepOpenSequence, ctrl);
    guest_call(ctx, PSO3_TWindowCtrl_UpdateAllHudWindows, ctrl);
    guest_call(ctx, PSO3_Trade_UpdateAndSendMatchResult);
}

/* PSO3_TWindowCtrlClipOut_Ctor (original: 0x80157158, 17 ins).
 * Args r3 = this, r4 = parent. TObject constructor, sets the clip-out vtable (0x8045AF70) and the
 * word at +0 from r13-0x7774. Returns this. */
void port_TWindowCtrlClipOut_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_scrc_TObject_Ctor, self, ctx->gpr[4]);
    g_w32(ctx, self + TOBJ_VTABLE, K_scrc_Vtbl_ClipOut);
    g_w32(ctx, self, g_u32(ctx, G_TWINDOWCTRLCLIPOUT_CLASS_NAME_PTR));
    ctx->gpr[3] = self;
}

/* PSO3_TWindowCtrlSub_Update (original: 0x8015719C, 11 ins).
 * Resolves chat-log window overlaps, integrates / clamps the log scroll table, updates the children of
 * the sub controller (r13-0x4FB4). */
void port_TWindowCtrlSub_Update(CPUState* ctx) {
    guest_call(ctx, PSO3_ChatLog_GetFirstEntry);
    guest_call(ctx, PSO3_Table_IntegrateAndClamp);
    guest_call(ctx, PSO3_TObject_UpdateChildren_801347B0, g_u32(ctx, G_WINCTRL_SUB_ROOT));
}

/* PSO3_TWindowCtrlSub_Ctor (original: 0x80157228, 17 ins).
 * Args r3 = this, r4 = parent. TObject constructor, vtable 0x8045AF88, word +0 from r13-0x7778.
 * Returns this. */
void port_TWindowCtrlSub_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_scrc_TObject_Ctor, self, ctx->gpr[4]);
    g_w32(ctx, self + TOBJ_VTABLE, K_scrc_Vtbl_Sub);
    g_w32(ctx, self, g_u32(ctx, G_TWINDOWCTRLSUB_CLASS_NAME_PTR));
    ctx->gpr[3] = self;
}

/* PSO3_TWindowCtrlScreen_Ctor (original: 0x8015736C, 17 ins).
 * Args r3 = this, r4 = parent. TObject constructor, vtable 0x8045AFA0, word +0 from r13-0x777C.
 * Returns this. */
void port_TWindowCtrlScreen_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_scrc_TObject_Ctor, self, ctx->gpr[4]);
    g_w32(ctx, self + TOBJ_VTABLE, K_scrc_Vtbl_Screen);
    g_w32(ctx, self, g_u32(ctx, G_TWINDOWCTRLSCREEN_CLASS_NAME_PTR));
    ctx->gpr[3] = self;
}

/* PSO3_TWindowCtrlMain_Ctor (original: 0x80157AC8, 92 ins, frame 0x20).
 * Arg r3 = this. TObject constructor under the layer r13-0x502C, vtable 0x8045AFB8, word +0 from
 * r13-0x7780; then creates, when not yet there, the shared child objects: the sub root (r13-0x4FB4),
 * its child (-0x4FB8), six chat-log list roots (each record at 0x804AC9B0 first gets its floats
 * initialised, PSO3_Struct1c_InitFloats), the screen object (-0x4FB0), the sub controller (-0x4FAC)
 * and the clip-out object (-0x4FA8). Returns this. */
void port_TWindowCtrlMain_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_scrc_TObject_Ctor, self, g_u32(ctx, G_OBJ_LAYER_WINDOW_CTRL));
    g_w32(ctx, self + TOBJ_VTABLE, K_scrc_Vtbl_Main);
    g_w32(ctx, self, g_u32(ctx, G_TWINDOWCTRLMAIN_CLASS_NAME_PTR));
    if (g_u32(ctx, G_WINCTRL_SUB_ROOT) == 0)
        g_w32(ctx, G_WINCTRL_SUB_ROOT, ctrl_make_child(ctx, K_scrc_TObject_Ctor, 0));
    if (g_u32(ctx, G_WINCTRL_SUB_ROOT_CHILD) == 0)
        g_w32(ctx, G_WINCTRL_SUB_ROOT_CHILD, ctrl_make_child(ctx, K_scrc_TObject_Ctor, g_u32(ctx, G_WINCTRL_SUB_ROOT)));
    /* one list root per chat-log record */
    for (u32 i = 0; i < 6; i++) {
        const u32 rec = K_scrc_ChatLogLists + i * 0x1C;
        guest_call(ctx, PSO3_Struct1c_InitFloats, rec);
        const u32 root = ctrl_make_child(ctx, K_scrc_TObject_Ctor, g_u32(ctx, G_WINCTRL_SUB_ROOT));
        g_w32(ctx, rec, root);
    }
    if (g_u32(ctx, G_TWINDOWCTRLSCREEN_INST_8057CF70) == 0)
        g_w32(ctx, G_TWINDOWCTRLSCREEN_INST_8057CF70, ctrl_make_child(ctx, PSO3_TWindowCtrlScreen_Ctor, g_u32(ctx, G_OBJ_LAYER_UI_MAIN)));
    if (g_u32(ctx, G_TWINDOWCTRLSUB_INST_8057CF74) == 0)
        g_w32(ctx, G_TWINDOWCTRLSUB_INST_8057CF74, ctrl_make_child(ctx, PSO3_TWindowCtrlSub_Ctor, g_u32(ctx, G_TOBJECT_PARENT)));
    if (g_u32(ctx, G_TWINDOWCTRLCLIPOUT_INST_8057CF78) == 0)
        g_w32(ctx, G_TWINDOWCTRLCLIPOUT_INST_8057CF78, ctrl_make_child(ctx, PSO3_TWindowCtrlClipOut_Ctor, g_u32(ctx, G_PARTICLE_PARENT_ALT)));
    ctx->gpr[3] = self;
}

/* PSO3_WindowSys_Reset (original: 0x80157D68, 44 ins, frame 0x20).
 * Loads the window textures (PSO3_GvrPrs_LoadAndUploadByName), clears the 0x4FA0 global, allocates the
 * window-parts block (PSO3_SysAlloc_ThunkI), then resets the state: r13-0x4FBC = 6, -0x4FC0 = 0, the
 * five window-system object pointers (-0x4FB4, -0x4FB0, -0x4FAC, -0x4FA8, -0x4FB8) = 0, the float at
 * -0x4FA4 = the r2-0x60DC constant, four (0, 2) word pairs at 0x804AC9B0 + 0xA8 / 0xB8 and the six
 * chat-log records re-initialised (PSO3_Struct1c_InitFloats). */
void port_WindowSys_Reset(CPUState* ctx) {
    guest_call(ctx, PSO3_GvrPrs_LoadAndUploadByName);
    guest_call(ctx, PSO3_Global_Clear4fa0);
    guest_call(ctx, PSO3_SysAlloc_ThunkI);
    /* reset the window-system globals and the chat-log records */
    const f64 k = sc_pl(ctx, -0x60DC);
    g_w32(ctx, SMALL_DATA(-0x4FBC), 6);
    g_w32(ctx, SMALL_DATA(-0x4FC0), 0);
    g_w32(ctx, G_WINCTRL_SUB_ROOT, 0);
    g_w32(ctx, G_TWINDOWCTRLSCREEN_INST_8057CF70, 0);
    g_w32(ctx, G_TWINDOWCTRLSUB_INST_8057CF74, 0);
    g_w32(ctx, G_TWINDOWCTRLCLIPOUT_INST_8057CF78, 0);
    g_w32(ctx, G_WINCTRL_SUB_ROOT_CHILD, 0);
    sc_stfs(ctx, G_GLOBAL_WINDOW_DEPTH, k);
    for (u32 i = 0; i < 4; i++) {
        g_w32(ctx, K_scrc_ChatLogLists + 0xA8 + i * 4, 0);
        g_w32(ctx, K_scrc_ChatLogLists + 0xB8 + i * 4, 2);
    }
    for (u32 i = 0; i < 6; i++)   /* re-initialise the six records */
        guest_call(ctx, PSO3_Struct1c_InitFloats, K_scrc_ChatLogLists + i * 0x1C);
}

/* PSO3_TWindowMenu_Update (original: 0x8016CA04, 236 ins, frame 0x20).
 * Arg r3 = menu window. Per frame: lays out the entry heights; without the +0x30 bit 2 sets +0x60 to
 * 0x01000000. When the menu may take input (not hidden, not disabled, UI layout not locked, no
 * shortcut unless +0x74 bit 0x2000, window idle): the first 3 frames only count (+0x8C) / clear the
 * hold counters of the sender's pad; then polls up / down (with the pad variants chosen by +0x74 bits
 * 0x1000 / 0x800 / 0x10: repeat-with-stick B, repeat, repeat-with-stick; the menu's own repeat as
 * alternative) to move the cursor skipping disabled entries, confirm (button 4) and cancel (button 2).
 * Without input the counter resets. Then, when the +0x60 value is >= the r2-0x5C68 limit, processes
 * the +0x90 / +0x88 helper objects, and updates close animation, slide, rectangle, scrolling and draws
 * the parts (PSO3_WinParts_DrawAll). HOST EFFECTS: draws, plays sounds, reads pad. */
void port_TWindowMenu_Update(CPUState* ctx) {
    const u32 menu = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    guest_call(ctx, PSO3_TWindowMenu_LayoutEntryHeights, menu);
    if ((g_u32(ctx, menu + WIN_STATE) & WINST_CLOSING) == 0)
        g_w32(ctx, menu + MENU_FADE, 0x01000000u);
    /* the menu takes input only when visible, enabled, unlocked and idle */
    bool input_ok = true;
    if (guest_call(ctx, PSO3_TWindowMenu_IsFlag74Bit6, menu) != 0) input_ok = false;          /* IsFlag74Bit6 */
    else if (guest_call(ctx, PSO3_TWindowBase_GetFlag2, menu) != 0) input_ok = false;     /* TWindowBase_GetFlag2 */
    else if (guest_call(ctx, PSO3_UiLayout_IsFlag0Clear) == 0) input_ok = false;           /* UiLayout_IsFlag0Clear */
    else if ((g_u16(ctx, menu + MENU_FLAGS) & MENUF_ALLOW_WITH_SHORTCUT) == 0 && guest_call(ctx, PSO3_ShortCut_IsActive_Thunk) != 0)
        input_ok = false;                                       /* PSO3_ShortCut_IsActive_Thunk */
    else if (guest_call(ctx, PSO3_TWindow_IsIdleAndNotFlag4, menu) == 0) input_ok = false;     /* IsIdleAndNotFlag4 */
    if (!input_ok) {
        g_w16(ctx, menu + MENU_WARMUP, 0);
    } else {
        /* pad of the sender: counters warm up for 3 frames, then up / down / confirm / cancel */
        const u32 sender = guest_call(ctx, PSO3_Chat_ResolveSenderId, (u32)g_s16(ctx, menu + MENU_SENDER_SLOT));   /* ResolveSenderId */
        const s32 warmup = g_s16(ctx, menu + MENU_WARMUP);
        const u32 pad = K_scrc_PadState + sender * 0x50;      /* 0x804A2918 + sender * 0x50 + 0x20 */
        if (warmup < 3) {
            if ((g_u32(ctx, menu + WIN_STATE) & WINST_CLOSING) == 0)
                g_w16(ctx, menu + MENU_WARMUP, (u32)(warmup + 1));
            else
                guest_call(ctx, PSO3_Pad_ClearHoldCounters, pad);
        } else {
            const u32 flags = g_u16(ctx, menu + MENU_FLAGS);
            u32 up_mask, down_mask;
            if ((flags & 0x1000) != 0) { up_mask = 0x10; down_mask = 0x20; }
            else { up_mask = 0x04000010u; down_mask = 0x08000020u; }
            u32 repeat_fn;      /* the pad repeat test: (pad, mask, 6, 1) */
            if ((flags & 0x800) != 0)      repeat_fn = PSO3_Pad_IsPressedRepeatWithStickB;     /* IsPressedRepeatWithStickB */
            else if ((flags & 0x10) != 0)  repeat_fn = PSO3_Pad_IsPressedRepeat;     /* IsPressedRepeat */
            else                           repeat_fn = PSO3_Pad_IsPressedRepeatWithStick;     /* IsPressedRepeatWithStick */
            if (guest_call(ctx, repeat_fn, pad, up_mask, 6, 1) != 0 ||
                guest_call(ctx, PSO3_TWindowMenu_Pad_PressedRepeat, menu, 0x10) != 0)
                guest_call(ctx, PSO3_TWindowMenu_CursorUpSkipping, menu);             /* CursorUpSkipping */
            if (guest_call(ctx, repeat_fn, pad, down_mask, 6, 1) != 0 ||
                guest_call(ctx, PSO3_TWindowMenu_Pad_PressedRepeat, menu, 0x20) != 0)
                guest_call(ctx, PSO3_TWindowMenu_CursorDownSkipping, menu);             /* CursorDownSkipping */
            if (guest_call(ctx, K_scrc_Pad_IsPressed, pad, 4) != 0 ||
                guest_call(ctx, PSO3_TWindowMenu_Pad_Pressed, menu, 4) != 0)
                guest_call(ctx, PSO3_TWindowMenu_OnConfirm, menu);             /* OnConfirm */
            if (guest_call(ctx, K_scrc_Pad_IsPressed, pad, 2) != 0 ||
                guest_call(ctx, PSO3_TWindowMenu_Pad_Pressed, menu, 2) != 0)
                guest_call(ctx, PSO3_TWindow_PlaySEIfFlag2, menu);             /* PlaySEIfFlag2 */
        }
    }
    /* once the fade has reached the limit (7.5) the helper objects run */
    const f64 value = sc_bias_s(ctx, sp + 8, g_u32(ctx, menu + MENU_FADE));
    if (value >= sc_pl(ctx, -0x5C68)) {
        const u32 q = g_u32(ctx, menu + MENU_HELPER_Q);
        if (q != 0) guest_call(ctx, PSO3_Object_ProcessQ, q);
        const u32 inc = g_u32(ctx, menu + MENU_HELPER_INC);
        if (inc != 0) guest_call(ctx, PSO3_Object_Inc8, inc);
    }
    /* animations, scrolling and the draw */
    guest_call(ctx, PSO3_TWindow_Thunk150ebc, menu);
    guest_call(ctx, PSO3_TWindowMenu_UpdateSlideY, menu);
    guest_call(ctx, PSO3_TWindow_AnimateRect, menu);
    guest_call(ctx, PSO3_TWindowMenu_UpdateCursorScroll, menu);
    guest_call(ctx, PSO3_TWindowMenu_ClampScrollToView, menu);
    guest_call(ctx, PSO3_TWindowMenu_SkipEmptyTopEntries, menu);
    guest_call(ctx, PSO3_WinParts_DrawAll, menu, menu + MENU_PARTS);
    port_frame_leave(ctx, 0x20);
}

/* PSO3_UiLayout_GetWidgetPos_Thunk3 (original: 0x80172E08, 9 ins).
 * Arg r3 = widget id. Returns r3 = the widget's position record (PSO3_UiLayout_GetWidgetPos) and
 * f1 = its float at +4. */
void port_UiLayout_GetWidgetPos_Thunk3(CPUState* ctx) {
    const u32 pos = guest_call(ctx, PSO3_UiLayout_GetWidgetPos, ctx->gpr[3]);
    sc_setf(ctx, 1, sc_lfs(ctx, pos + 4));
    ctx->gpr[3] = pos;
}

/* PSO3_UiLayout_GetWidgetPos (original: 0x80172E40, 20 ins).
 * Arg r3 = widget id. Returns the address of its 8-byte position record: table 0x8041FC38 normally,
 * 0x80420370 when PSO3_UiLayout_GetFlag1 is set. */
void port_UiLayout_GetWidgetPos(CPUState* ctx) {
    const u32 id = ctx->gpr[3];
    u32 pos = UILAYOUT_POS_TABLE + id * 8;
    if (guest_call(ctx, PSO3_UiLayout_GetFlag1) != 0)
        pos = UILAYOUT_POS_TABLE_ALT + id * 8;
    ctx->gpr[3] = pos;
}

/* PSO3_TCardMapData_DecompressWhenLoaded(this) (original: 0x80285898, 34 ins): when the compressed
 * map has arrived (+0x5A3C != 0 and +0x5A40 != 0): clears +0x5A3C, PRS-decompresses the buffer at
 * +0x5A38 into the object, validates the stage id, frees the buffer (pointer cleared), sets
 * +0x5A44 = 1 and - when +0x5A48 is set - loads the deck-edit state. */
void port_TCardMapData_DecompressWhenLoaded(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (g_u32(ctx, self + CARDMAP_PENDING) != 0 && g_s32(ctx, self + CARDMAP_LOAD_DONE) != 0) {
        /* the compressed map has arrived: unpack it into the object and free the buffer */
        g_w32(ctx, self + CARDMAP_PENDING, 0);
        guest_call(ctx, K_PRS_Decompress, g_u32(ctx, self + CARDMAP_PRS_DATA), self);
        guest_call(ctx, K_MapData_ValidateStageId, self);
        guest_call(ctx, K_SysFreeIfNotNull, g_u32(ctx, self + CARDMAP_PRS_DATA));
        g_w32(ctx, self + CARDMAP_PRS_DATA, 0);
        g_w32(ctx, self + CARDMAP_READY, 1);
        if (g_s32(ctx, self + CARDMAP_LOAD_DECK) != 0) ctx->gpr[3] = guest_call(ctx, K_DeckEdit_LoadState, self);
    }
}

/* PSO3_TCardMapData_SubThunk_DecompressWhenLoaded(sub) (original: 0x802860C4, 2 ins): the
 * secondary-base thunk: DecompressWhenLoaded(sub - 0x5A18). */
void port_TCardMapData_SubThunk_DecompressWhenLoaded(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_TCardMapData_DecompressWhenLoaded, ctx->gpr[3] - CARDMAP_SUB_BASE);
}

/* NJ_VIEW_SCREEN fields (named in readability round 3). */
enum {
    VSCR_WIDTH = 0x1C,   /* f32 screen width term of the view-screen block */
    VSCR_DISTANCE = 0x18,   /* f32 view distance of the view-screen block */
    VSCR_CENTRE_X = 0x8,   /* f32 screen centre x of the view-screen block */
    VSCR_CENTRE_Y = 0xC,   /* f32 screen centre y of the view-screen block */
};

/* PSO3_Ui_DrawAdditiveGlow2D(this, index) (original: 0x800334F8, 196 ins): draws a 2D glow sprite
 * for entry `index` (0x28 bytes each) of the table at 0x80452490: blend mode from flags (bit 2:
 * src-alpha / add, bit 4: inverse add; default alpha blend), fog off, Begin2D(1), the entry's
 * texture list / sprite texture + colour.  The sprite rect comes from the entry's rect table
 * (+0x10, 16 bytes per frame, frame = s8 at this+0x94); the position is this->+0x70 + +0x7c
 * (xyz), projected with Nj_CalcPoint (or copied when this->+0x95 == 1; y negated after the
 * projection).  When the projected z is within the pool limit (or +0x95 == 1) it sets the colour
 * (+0x90) and draws a rotated quad (descriptor at sp+0x20: centre, rotated half-extents from the
 * angle at +0x96 and the scales at +0x88/+0x8c and the entry's +0x14/+0x18).  Ends with End2D,
 * fog on, src-alpha blend.  Host-side effect: draws. */
void port_Ui_DrawAdditiveGlow2D(CPUState* ctx) {
    enum { FRAME = 0xD0 };
    const u32 self = ctx->gpr[3], index = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, FRAME);
    const u32 ent = GLOW_TABLE + index * GLOW_ENTRY_SIZE;
    /* blend mode from the entry flags: bit 2 = src-alpha / add, bit 4 = inverse add */
    const u32 flags = g_u32(ctx, ent);
    if (flags & 2u) {
        if (flags & 4u) guest_call(ctx, K_Nj_SetBlendAdd, flags);
        else guest_call(ctx, K_Nj_SetBlendSrcAlpha, flags);
    } else {
        if (flags & 4u) guest_call(ctx, K_Nj_SetBlendAddInv, flags);
        else guest_call(ctx, K_Nj_SetAlphaBlendDefault, flags);
    }
    /* view-screen constants (f32 480.0 = CONST_POOL -0x7a98) */
    const u32 cfg = G_NJ_VIEW_SCREEN;
    const f64 one = lfs(ctx, G_F64_1_84467E19);
    f64 f0 = fmuls(one, lfs(ctx, cfg + VSCR_WIDTH));
    f64 f31 = lfs(ctx, cfg + VSCR_DISTANCE);
    f64 f29 = lfs(ctx, cfg + VSCR_CENTRE_X);
    f64 f28 = lfs(ctx, cfg + VSCR_CENTRE_Y);
    f0 = fdivs(one, f0);
    f64 f30 = fmuls(f31, f0);
    /* 2D sprite setup: fog off, texture list, sprite texture and colour */
    guest_call(ctx, K_Fog_Disable);
    guest_call(ctx, K_Nj_Begin2D, 1);
    guest_call(ctx, K_Nj_SetTexList, g_u32(ctx, ent + GLOWE_TEXLIST));
    guest_call(ctx, K_Nj_SetSpriteTexAndColor, g_u32(ctx, ent + GLOWE_SPRITE_TEX), g_u32(ctx, ent + GLOWE_COLOUR));
    {
        /* sprite rectangle of the current frame (f32 0.0 = CONST_POOL -0x7a94 for the two unused words) */
        const u32 rect = g_u32(ctx, ent + GLOWE_RECTS) + (u32)(g_s8(ctx, self + GLOW_FRAME) << 4);
        const f64 f3 = lfs(ctx, rect + 0), f2 = lfs(ctx, rect + 4);
        stfs(ctx, sp + GLOW_STK_SPR_X, f3);
        stfs(ctx, sp + GLOW_STK_SPR_Y, f2);
        const f64 f1 = fsubs(lfs(ctx, rect + 8), f3);
        const f64 k = lfs(ctx, G_F32_ZERO_F8AC);
        stfs(ctx, sp + GLOW_STK_SPR_K0, k);
        stfs(ctx, sp + GLOW_STK_SPR_K1, k);
        stfs(ctx, sp + GLOW_STK_SPR_W, f1);
        stfs(ctx, sp + GLOW_STK_SPR_H, fsubs(lfs(ctx, rect + RECT_Y1), f2));
    }
    stfs(ctx, sp + GLOW_STK_POS, fadds(lfs(ctx, self + GLOW_POS), lfs(ctx, self + GLOW_POS_OFFSET)));
    stfs(ctx, sp + GLOW_STK_POS + 4, fadds(lfs(ctx, self + GLOW_POS + 4), lfs(ctx, self + GLOW_POS_OFFSET + 4)));
    stfs(ctx, sp + GLOW_STK_POS + 8, fadds(lfs(ctx, self + GLOW_POS + 8), lfs(ctx, self + GLOW_POS_OFFSET + 8)));
    /* world position + offset, projected (y negated) unless already in screen space */
    if (g_u8(ctx, self + GLOW_SCREEN_SPACE) != 1) {
        guest_call(ctx, K_Nj_CalcPoint, 0, sp + GLOW_STK_POS, sp + GLOW_STK_PROJ);
        stfs(ctx, sp + GLOW_STK_PROJ + 4, -lfs(ctx, sp + GLOW_STK_PROJ + 4));
    } else {
        guest_call(ctx, K_Vec3_Copy, sp + GLOW_STK_PROJ, sp + GLOW_STK_POS);
    }
    /* visible when z <= f32 -1.0 (CONST_POOL -0x7a90) or screen-space: draw the rotated quad */
    if (lfs(ctx, sp + GLOW_STK_PROJ + 8) <= lfs(ctx, G_F32_NEG_ONE_F8B0) || g_u8(ctx, self + GLOW_SCREEN_SPACE) == 1) {
        guest_call(ctx, K_Nj_SetColorARGB, g_u32(ctx, self + GLOW_COLOUR));
        f64 f27, f26;
        if (g_u8(ctx, self + GLOW_SCREEN_SPACE) != 1) {
            const f64 f3 = lfs(ctx, G_F32_ONE_F8B4), f2 = -lfs(ctx, sp + GLOW_STK_PROJ + 8);
            const f64 f1 = lfs(ctx, sp + GLOW_STK_PROJ), f0b = lfs(ctx, sp + GLOW_STK_PROJ + 4);
            f27 = fdivs(f3, f2);
            const f64 n2 = fmuls(f30, f27), n3 = fmuls(f31, f27);
            f30 = n2;
            f31 = n3;
            f29 = fmadds(ctx, f1, n2, f29);
            f26 = fmadds(ctx, f0b, n3, f28);
        } else {
            f30 = lfs(ctx, G_F32_ONE_F8B4);
            f27 = lfs(ctx, sp + GLOW_STK_PROJ + 8);
            f31 = f30;
            f29 = lfs(ctx, sp + GLOW_STK_PROJ);
            f26 = lfs(ctx, sp + GLOW_STK_PROJ + 4);
        }
        {
            const f64 s1 = lfs(ctx, self + GLOW_SCALE_X), s2 = lfs(ctx, self + GLOW_SCALE_Y);
            const f64 e1 = lfs(ctx, ent + GLOWE_SCALE_X), e2 = lfs(ctx, ent + GLOWE_SCALE_Y);
            f30 = fmuls(f30, e1);
            f31 = fmuls(f31, e2);
            f30 = fmuls(f30, s1);
            f31 = fmuls(f31, s2);
        }
        /* rotate the half-extents by the entry angle */
        const u32 ang = (u32)(s32)(s16)g_u16(ctx, self + GLOW_ANGLE);
        guest_call(ctx, K_Nj_Cos, ang);
        const f64 c = ctx->fpr[1];
        guest_call(ctx, K_Nj_Sin, ang);
        const f64 s = -ctx->fpr[1];                      /* f5 */
        stfs(ctx, sp + GLOW_STK_QUAD + 8, f27);
        const f64 ng30 = -f30;
        f64 t0 = fmuls(f31, c);
        f64 t2 = fmuls(f31, s);
        const f64 d31 = fadds(f31, f31);
        t0 = fmadds(ctx, ng30, s, t0);
        t2 = fmadds(ctx, f30, c, t2);
        const f64 d30 = fadds(f30, f30);
        const f64 y0 = fsubs(f26, t0);
        const f64 x0 = fsubs(f29, t2);
        const f64 nd30 = -d30;
        const f64 v3 = fmuls(d30, c);
        stfs(ctx, sp + GLOW_STK_QUAD + 4, y0);
        const f64 v1 = fmuls(d31, s);
        const f64 v2 = fmuls(nd30, s);
        stfs(ctx, sp + GLOW_STK_QUAD, x0);
        const f64 v0 = fmuls(d31, c);
        stfs(ctx, sp + GLOW_STK_QUAD + 0xC, v3);
        stfs(ctx, sp + GLOW_STK_QUAD + 0x10, v2);
        stfs(ctx, sp + GLOW_STK_QUAD + 0x14, v1);
        stfs(ctx, sp + GLOW_STK_QUAD + 0x18, v0);
        guest_call(ctx, K_Nj_DrawRotQuad, sp + GLOW_STK_QUAD);
    }
    /* restore the render state */
    guest_call(ctx, K_Nj_End2D);
    guest_call(ctx, K_Fog_Enable);
    guest_call(ctx, K_Nj_SetBlendSrcAlpha);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_Window_BuildMessageWithLayoutAlt(msgId) (original: 0x800987B4, 30 ins): the 0xD0 window
 * (pointer r13-0x594C, created on demand) gets the text Text_GetGroup6_Thunk(msgId) as a line (mode 1). */
void port_Window_BuildMessageWithLayoutAlt(CPUState* ctx) {
    enum { FRAME = 0x20 };
    const u32 id = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    /* make the window on demand, then add the text as one line */
    msg_window_get(ctx, sp, MSG_WIN_ALT_SLOT, 0xd0, LISADDI(-0x7fc1, -0x5064), false);
    const u32 text = guest_call(ctx, K_Text_GetGroup6_Thunk, id);
    ctx->gpr[3] = guest_call(ctx, K_TWindow_AddLine, g_u32(ctx, MSG_WIN_ALT_SLOT), text, 1);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_Window_BuildMessageWithLayout(text) (original: 0x80098860, 30 ins): the 0xCF window (pointer
 * r13-0x5950; on creation its priority is set and it is reinserted) gets `text` as a line (mode 1). */
void port_Window_BuildMessageWithLayout(CPUState* ctx) {
    enum { FRAME = 0x20 };
    const u32 text = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    /* make the window on demand (reinserted with its priority), then add the text as one line */
    msg_window_get(ctx, sp, MSG_WIN_SLOT, 0xcf, LISADDI(-0x7fc1, -0x506c), true);
    ctx->gpr[3] = guest_call(ctx, K_TWindow_AddLine, g_u32(ctx, MSG_WIN_SLOT), text, 1);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TMainCursor_DrawArrowGlow(this) (original: 0x80099FFC, 27 ins): when the cursor's float
 * (+0x4C object, GetFloat0) exceeds a constant: saves the colour (Thunk8), sets constant attr /
 * material (f1..f4 constants) on it, draws the env-mapped glow object (Global_Get58bc) and restores
 * (Thunk9).  Draws. */
void port_TMainCursor_DrawArrowGlow(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_TMainCursor_GetFloat0, self + CURSOR_COLOUR);
    /* glow only above the threshold (f32 0.99999) */
    if (!(ctx->fpr[1] > pl(ctx, POOL_GLOW_MIN))) return;
    guest_call(ctx, K_ParticleCtrl_CopyRgba_Thunk8, self + CURSOR_COLOUR);
    /* constant material: f1 = 1.0, f2..f4 = 0.0 */
    const f64 f2 = pl(ctx, POOL_ZERO), f1 = pl(ctx, POOL_ONE);
    setf(ctx, 1, f1); setf(ctx, 2, f2); setf(ctx, 3, f2); setf(ctx, 4, f2);
    guest_call(ctx, K_Nj_SetConstantAttrAndMaterial, self + CURSOR_COLOUR);
    const u32 obj = guest_call(ctx, K_Global_Get58bc);
    guest_call(ctx, K_Nj_DrawObjectEnvMap, obj);
    ctx->gpr[3] = guest_call(ctx, K_ParticleCtrl_CopyRgba_Thunk9, self + CURSOR_COLOUR);
}

/* PSO3_TMainCursor_DrawArrow(this) (original: 0x8009A078, 18 ins): colour save (Thunk8), constant
 * material / attr, draw the env-mapped arrow object (Global_Get58c4), restore (Thunk9).  Draws. */
void port_TMainCursor_DrawArrow(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_ParticleCtrl_CopyRgba_Thunk8, self + CURSOR_COLOUR);
    guest_call(ctx, K_Nj_SetConstantMaterialAndAttrThunk, self + CURSOR_COLOUR);
    const u32 obj = guest_call(ctx, K_Global_Get58c4);
    guest_call(ctx, K_Nj_DrawObjectEnvMap, obj);
    ctx->gpr[3] = guest_call(ctx, K_ParticleCtrl_CopyRgba_Thunk9, self + CURSOR_COLOUR);
}

/* PSO3_TMainCursor_DrawTripleArrows(this) (original: 0x8009A0C8, 73 ins): fog off; the position
 * (+0x40) pulled toward the camera by the float +0x2C and translated to; camera yaw; then three
 * arrows, each in its own matrix: RotateZ by 0x2AAA, 0x7FFF, 0xD554 and Nj_TranslateM(0, c, float
 * +0x30, c), drawing glow then arrow; fog on.  Draws. */
void port_TMainCursor_DrawTripleArrows(CPUState* ctx) {
    enum { FRAME = 0x30, OUT = 8 };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    guest_call(ctx, K_Fog_Disable);
    const f64 reach = lfs(ctx, self + CURSOR_REACH);
    /* move to the cursor position, pulled toward the camera, and face the camera yaw */
    guest_call(ctx, K_Nj_PushMatrix);
    setf(ctx, 1, lfs(ctx, self + CURSOR_PULL));
    guest_call(ctx, K_Vec3_PullTowardCamera, self + CURSOR_POS, sp + OUT);
    guest_call(ctx, K_Nj_TranslateV, 0, sp + OUT);
    guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, g_u32(ctx, G_GAME_CAMERA_OBJ) + CAMERA_YAW));
    /* 0x2AAA / 0x7FFF / 0xD554 of 65536 = 60 / 180 / 300 degrees */
    static const u32 angles[3] = { 0x2aaa, 0x7fff, 0xd554 };
    for (int i = 0; i < 3; i++) {
        guest_call(ctx, K_Nj_PushMatrix);
        guest_call(ctx, K_Nj_RotateZ, 0, angles[i]);
        const f64 c = pl(ctx, POOL_ZERO);
        setf(ctx, 1, c); setf(ctx, 2, reach); setf(ctx, 3, c);
        guest_call(ctx, K_Nj_TranslateM, 0);
        guest_call(ctx, K_TMainCursor_DrawArrowGlow, self);
        guest_call(ctx, K_TMainCursor_DrawArrow, self);
        guest_call(ctx, K_Nj_PopMatrix);
    }
    guest_call(ctx, K_Nj_PopMatrix);
    guest_call(ctx, K_Fog_Enable);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TMainCursor_Render(this) (original: 0x8009A6D8, 50 ins): not drawn with flag 8 or flag 2 set;
 * in split screen only for the cursor whose owner is the local player; otherwise not when bit 0x10
 * of Obj_Get1C(0x804A...) is set.  By state (+0x1C): 0 / 1 -> SnapToTargetSphere first, 2 -> directly;
 * then texture list LISADDI(-0x7fbd,0x6138) and DrawTripleArrows.  Draws. */
void port_TMainCursor_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (guest_call(ctx, K_TMainCursor_TestFlag8, self) != 0) return;
    if (guest_call(ctx, K_TMainCursor_TestFlag2, self) != 0) return;
    if (guest_call(ctx, K_SplitScreen_IsActive) != 0) {
        const u32 id = guest_call(ctx, K_TMainCursor_GetOwnerId, self);
        const u32 owner = guest_call(ctx, K_Stub_Return0_ThunkB, id);
        if (guest_call(ctx, K_Battle_GetLocalPlayerIndexEx) != owner) return;
    } else {
        const u32 flags = guest_call(ctx, K_Obj_Get1C, LISADDI(-0x7fb5, -0x5d6c));
        if ((flags & 0x10) != 0) return;
    }
    /* states 0 / 1 snap to the target sphere first, 2 draws directly */
    const s32 state = (s32)g_u32(ctx, self + CURSOR_STATE);
    if (state == 2) {
        /* straight to the draw */
    } else if (state >= 0 && state < 2) {
        guest_call(ctx, K_TMainCursor_SnapToTargetSphere, self);
    } else {
        return;
    }
    guest_call(ctx, K_Nj_SetTexList, LISADDI(-0x7fbd, 0x6138));
    guest_call(ctx, K_TMainCursor_DrawTripleArrows, self);
}

/* PSO3_UiText_DrawFont10(pos, colour, id, table) (original: 0x80226FE8): a font-10 sprite: the
 * table's colour (Table4_GetPtr74d0) modulated by `colour`, queued at pos, scale 1 (pool r2-0x4208),
 * sprite kind 0x10, id (low 27 bits) */
void port_UiText_DrawFont10(CPUState* ctx) {
    const u32 pos = ctx->gpr[3], colour = ctx->gpr[4], id = ctx->gpr[5], table = ctx->gpr[6];
    const u32 frame_base = port_frame_enter(ctx, 0x20);
    u32 saved[3];
    stmw(ctx, frame_base + 0x14, 29, saved);
    ctx->gpr[29] = pos; ctx->gpr[30] = colour; ctx->gpr[31] = id;
    /* the table colour modulated by the given colour */
    const u32 base = guest_call(ctx, PSO3_Table4_GetPtr74d0, table);
    const u32 modulated = guest_call(ctx, PSO3_Color_Modulate, base, colour);
    /* scale 1.0 (r2-0x4208), then queue the sprite: kind 0x10, id = low 27 bits */
    R_LFS(1, GUEST_R2 - 0x4208); R_FMR(2, 1);
    guest_call(ctx, PSO3_CardModTex_QueueSprite, pos, modulated, 0x10, id & 0x07FFFFFFu, 1);
    lmw(ctx, 29, saved);
    port_frame_leave(ctx, 0x20);
}

/* PSO3_Window_ScaleRect(win, rect) (original: 0x801585A0): the rect's x pair (+0 / +8) scaled by +0x28
 * about +0x20 and its y pair (+4 / +0xC) by +0x2C about +0x24 */
void port_Window_ScaleRect(CPUState* ctx) {
    const u32 w = ctx->gpr[3], r = ctx->gpr[4];
    window_scale_axis(ctx, w, r, WIN_ORIGIN_X, WIN_SCALE_X, RECT_X0, RECT_X1);
    window_scale_axis(ctx, w, r, WIN_ORIGIN_Y, WIN_SCALE_Y, RECT_Y0, RECT_Y1);
}

/* ---- window rect animation, the card drawn at a calculated point ---- */

/* PSO3_Window_AnimateRectStep(win) (original: 0x80150CB0): with steps left (+0x54), each rect value
 * (+0x44..+0x50) moves 1/steps of the way to its target (+0x34..+0x40) and a step is used; with none,
 * the rect is synced from the target (TWindow_SyncRectFromTarget) */
void port_Window_AnimateRectStep(CPUState* ctx) {
    const u32 w = ctx->gpr[3];
    const u32 frame = port_frame_enter(ctx, 0x30);
    /* no steps left: take the target; else move each value 1/steps of the way */
    const u32 steps_left = rd(ctx, w + WIN_STEPS);
    ctx->gpr[5] = steps_left;
    if (steps_left == 0) guest_call(ctx, PSO3_TWindow_SyncRectFromTarget, w);
    else {
        ctx->fpr[3] = lfd_at(ctx, GAME_MAGIC_U32_I);
        for (u32 i = 0; i < 4; i++) {
            mem_write32(ctx, frame + 8 + 8 * i, 0x43300000u);
            mem_write32(ctx, frame + 0xC + 8 * i, rd(ctx, w + WIN_STEPS));
            R_LFS(2, w + WIN_CUR + 4 * i); R_LFS(1, w + WIN_TARGET + 4 * i);
            ctx->fpr[0] = lfd_at(ctx, frame + 8 + 8 * i);
            R_FSUBS(1, 1, 2); R_FSUBS(0, 0, 3); R_FDIVS(0, 1, 0); R_FADDS(0, 2, 0);
            R_STFS(0, w + WIN_CUR + 4 * i);
        }
        mem_write32(ctx, w + WIN_STEPS, rd(ctx, w + WIN_STEPS) - 1);
    }
    port_frame_leave(ctx, 0x30);
}
