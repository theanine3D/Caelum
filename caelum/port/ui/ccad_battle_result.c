/* p1g.c - readable ports of the battle-result and get-card screens (PAL addresses).
 *
 * Covers the team / person battle-result screens (TCCAdBattleResult_*), the get-card controller and
 * input objects (TCCGetCard*, TCCAdGetCard), the card-entry menu main state, the scrolling help window
 * constructor, the end-of-battle rating applier and the Darth Berura punch figure reset.  Everything
 * works on guest memory (big-endian, by guest address); the rules are in port.h.
 *
 * Addressing: r13 = 0x80581F20 (small data) -> SMALL_DATA(off); r2 = 0x80587340 (float pool) -> R2F(off).
 * Static file-local constants only (other drafts define the same names).
 */
#include "port.h"
#include "layout.h"
#include "leafops.h"

#define R2F(off) g_f32(ctx, G_QOPC_R2 + (u32)(s32)(off)) /* lfs fD, off(r2) */

/* ---- callee addresses ---- */
static const u32 K_AePackage_Ctor           = PSO3_AePackage_Ctor;  /* (this, parent, nameString, fromFile) */
static const u32 K_AePackage_CreateForLang  = PSO3_AePackage_CreateForLang;  /* (parent, nameString, fromFile, lang) */
static const u32 K_MenuSeqBase_Ctor         = PSO3_TCCMenuSeqBase_Ctor;  /* (this, _, kind) */
static const u32 K_MenuSeqBase_SetState     = PSO3_TCCMenuSeqBase_SetState;  /* (this, state) */
static const u32 K_MenuSeqBase_IsStateJustChanged = PSO3_TCCMenuSeqBase_IsStateJustChanged;
static const u32 K_MenuSeqBase_SetGlobalMenuFlags = PSO3_TCCMenuSeqBase_SetGlobalMenuFlags;
static const u32 K_ShortCut_IsActive        = PSO3_ShortCut_IsActive_Thunk;
static const u32 K_Pad_IsPressed            = PSO3_Pad_IsPressed;  /* (pad, mask) */
static const u32 K_Pad_IsHeld               = PSO3_Pad_IsHeld;  /* (pad, mask) */
static const u32 K_Pad_IsPressedWithStick   = PSO3_Pad_IsPressedWithStick;  /* (pad, mask) */
static const u32 K_Pad_IsPressedRepeatWithStick = PSO3_Pad_IsPressedRepeatWithStick; /* (pad, mask, delay, repeat) */
static const u32 K_Window_Close             = PSO3_Window_Close;
static const u32 K_PlayerBattleCtx_GetIfNotInBattle = PSO3_PlayerBattleCtx_GetIfNotInBattle;
static const u32 K_Status_GetRatingDisplay  = PSO3_Status_GetRatingDisplay;
static const u32 K_PlayerBattleCtx_GetName  = PSO3_PlayerBattleCtx_GetName;
static const u32 K_Battle_GetLocalPlayerIndex = PSO3_Battle_GetLocalPlayerIndex;
static const u32 K_Scene_IsCardBattle       = PSO3_Scene_IsCardBattle_8022D79C;
static const u32 K_RuleMenu_FindPlayerById  = PSO3_RuleMenu_FindPlayerById;
static const u32 K_RuleMenu_GetPlayerChoice = PSO3_RuleMenu_GetPlayerChoice;
static const u32 K_BattleResult_IsPlayerSlotFilled = PSO3_BattleResult_IsPlayerSlotFilled;
static const u32 K_Team_GetPlayerTeam       = PSO3_TCCAdBattleResult_Team_GetPlayerTeam;
static const u32 K_Team_GetOldRating        = PSO3_TCCAdBattleResult_Team_GetOldRating;
static const u32 K_Team_RatingInfo_Clear    = PSO3_TCCAdBattleResult_Team_RatingInfo_Clear;
static const u32 K_Team_GetPlayTimeMinSec   = PSO3_TCCAdBattleResult_Team_GetPlayTimeMinSec;
static const u32 K_Team_FormatTeamStats     = PSO3_TCCAdBattleResult_Team_FormatTeamStats;
static const u32 K_Table_GetSlotAc          = PSO3_Table_GetSlotAc;
static const u32 K_Battle_GetPlayerInfo54   = PSO3_Battle_GetPlayerInfo54;
static const u32 K_Number_ToDigitWords      = PSO3_Number_ToDigitWords;
static const u32 K_Person_FormatStats       = PSO3_TCCAdBattleResult_Person_FormatStats;
static const u32 K_Person_SetScrollState    = PSO3_TCCAdBattleResult_Person_SetScrollState;
static const u32 K_Person_GetCursorRow      = PSO3_TCCAdBattleResult_Person_GetCursorRow;
static const u32 K_Person_GetRowIndex       = PSO3_TCCAdBattleResult_Person_GetRowIndex;
static const u32 K_Person_FillTableIntro    = PSO3_TCCAdBattleResult_Person_FillTableIntro;
static const u32 K_Person_FillTableLarge    = PSO3_TCCAdBattleResult_Person_FillTableLarge;
static const u32 K_Person_CanExit           = PSO3_TCCAdBattleResult_Person_CanExit;
static const u32 K_Person_SetExitFlag8      = PSO3_TCCAdBattleResult_Person_SetExitFlag8;
static const u32 K_Field34_Equals           = PSO3_Field34_Equals;
static const u32 K_CardObj_SetXY18          = PSO3_CardObj_SetXY18_8024F2E0;
static const u32 K_LayoutElem_SetKind2      = PSO3_LayoutElem_SetKind2_8024EFA4;
static const u32 K_LayoutElem_Clear         = PSO3_LayoutElem_Clear_8024EEE4;

static f64 set_both(CPUState* ctx, u32 r, f64 v) { ctx->fpr[r] = v; ctx->ps1[r] = v; return v; }

/* fmadds through the recompiler's own fused multiply-add (single rounding, as the original) */
static f64 fmadds_x(CPUState* ctx, f64 a, f64 c, f64 b) {
    f64 r = 0;
    if (!ppc_fma(ctx, a, c, b, true, false, false, &r)) r = (f64)(f32)(a * c + b);
    return r;
}

/* lfd: a big-endian double from guest memory */
static f64 g_f64x(CPUState* ctx, u32 a) {
    union { u64 u; f64 d; } x;
    x.u = ((u64)g_u32(ctx, a) << 32) | g_u32(ctx, a + 4);
    return x.d;
}

/* stfs of a single */
static void st_f32x(CPUState* ctx, u32 a, f32 v) { union { f32 f; u32 u; } x = { v }; g_w32(ctx, a, x.u); }

/* The int-to-float idiom of the original: the two words 0x43300000 / (v ^ 0x80000000) are stored at
 * `at` (high word first) and read back as a double, then the bias double at `biasAddr` is subtracted
 * (fsubs, rounded to single).  The two stack words stay in memory like in the original. */
static f64 int_to_single(CPUState* ctx, u32 at, s32 v, u32 biasAddr) {
    union { u64 u; f64 d; } x;
    g_w32(ctx, at + 4, (u32)v ^ 0x80000000u);
    g_w32(ctx, at, 0x43300000u);
    x.u = ((u64)0x43300000u << 32) | ((u32)v ^ 0x80000000u);
    return (f64)(f32)(x.d - g_f64x(ctx, biasAddr));
}

/* The battle-result team screen constants / the pad array (one 0x50-byte record per pad). */
enum { PAD_BASE = G_BATTLE_SEAT_TABLE, PAD_STRIDE = 0x50, PAD_STATE = 0x20, PAD_STICK_H = 0x3A };
enum { TEAM_COLOR_DIM = 0xFF333333u };            /* the ARGB colour of the dimmed text lines */

/* TCFigureDarthBeruraPunch fields (names as in sys/cfigure_darth_berura_punch.c). */
enum { DP_STATE = 0x120, DP_TARGET = 0x124, DP_DIR = 0x128, DP_SPEED = 0x134, DP_START = 0x15C };

/* Fields shared by every TObject / TCCMenuSeqBase-derived screen (same names as the other port files). */
enum { OBJ_CLASS_ID = 0x00, OBJ_VTABLE = 0x18, MENUSEQ_STATE = 0x34, MENUSEQ_PACKAGE = 0x60 };
enum { VTABLE_SLOT_3 = 0xC, VTABLE_SLOT_10 = 0x28 };   /* byte offsets of vtable slots 3 and 0xA */
enum { LAYER_ELEMS = 0x1C };                            /* the element list inside a layout layer */
/* Stack slots of the int-to-float idiom / fctiwz result (same names as ccad_battle_result_2.c). */
enum { STK_CONV_HI = 0x8, STK_FCTIW = 0x10, STK_FCTIW_LO = 0x14 };

/* Sound effect ids (SE_Play first argument). */
#define SE_RESULT_CANCEL       0x51424  /* button 4: leave the result screen */
#define SE_RESULT_OK           0x51426  /* button 2: exit accepted */
#define SE_RESULT_REFUSED      0x51435  /* button 2: exit not allowed yet */
#define SE_RESULT_CURSOR       0x5145C  /* cursor / scroll step */
#define SE_TRADE_DONE          0x51901  /* trade-offer notice closed */

/* Guest data used by the battle-result screens. */
#define TEAM_STAT_SEED_TABLE   G_TEAM_STAT_SEED_TABLE  /* five 8-byte word pairs: the initial team stat sums */
#define BATTLE_RESULT_RECORDS  G_RANK_DEFAULTS  /* per player id: 0x28-byte record of result halfwords */
#define BATTLE_POINTS_HALF     G_BATTLE_POINTS_HALF  /* s16: the battle points shown on the team screen */
#define FMT_UNSIGNED_DECIMAL   (G_QOPC_R2 - 0x3A08u)  /* sprintf format of the stat strings */
#define RATING_END_VTABLE      G_RATING_END_VTABLE  /* vtable of the end-of-battle rating object */
#define RATING_DISPLAY_TABLE   G_RATING_DISPLAY_TABLE  /* u32[4]: PlayerHasFlag4(k) per player */
#define RATING_BITS_BLOCK      G_RATING_BITS_BLOCK  /* 0x10 bytes cleared before the end ratings are applied */

#define BIAS_DOUBLE_TEAM       G_BRES_BIAS_DOUBLE  /* f64 int-to-float bias of the play-time idiom */
#define STR_TEAM_PACKAGE_NAME  0x8041EE1Cu  /* AePackage name string of the team screen */
#define STR_PERSON_PACKAGE_NAME 0x8041F3F0u  /* AePackage name string of the person screen (layout) */
#define STR_PERSON_PACKAGE2_NAME 0x8041F408u  /* AePackage name string of the person screen (second package) */
#define FMT_PLAYTIME           0x8041EE10u  /* sprintf format of the play time (minutes, seconds) */
#define F64_PERSON_SCROLL_DOWN 0x8041F3E0u  /* f64 scroll factor of state 3 */
#define F64_PERSON_SCROLL_UP   0x8041F3E8u  /* f64 scroll factor of state 4 */
#define FMT_TRADE_OFFER        0x804EE538u  /* sprintf format of the trade-offer notice */
#define BIAS_DOUBLE_TRADE      G_BIAS_DOUBLE_TRADE  /* f64 int-to-float bias of the trade window scroll */

/* TCCAdBattleResult_Person fields. */
enum {
    PERSON_PKG_LAYOUT = 0x60, PERSON_PKG_SECOND = 0x64, PERSON_SPRITE = 0x6C, PERSON_LAYER = 0x70,
    PERSON_ROW_OFFSET = 0x88, PERSON_ANIM_POS = 0x8C, PERSON_ANIM_TARGET = 0x90, PERSON_PAGE = 0x94,
    PERSON_SUBSTATE = 0x98, PERSON_FLAGS = 0xD4, PERSON_TEXT_GEN = 0xD8, PERSON_TEXT_BUF = 0x76C,
    PERSON_ROW_TEXTS = 0xDC   /* table cleared with memset 0x690 = 21 rows x 0x50 bytes */
};
/* Person: four text records of 0x10 bytes {text ptr, colour, flags, ...} (same record as TEAM_LINE*). */
enum { PERSON_ROW0_TEXT = 0x9C, PERSON_ROW_COLOR = 0xA0, PERSON_ROW_FLAGS = 0xA4, PERSON_ROW1_TEXT = 0xAC,
       PERSON_ROW2_TEXT = 0xBC };
/* TCCAdBattleResult_Team fields. */
enum {
    TEAM_PKG_LAYOUT = 0x60, TEAM_LINE0_TEXT = 0x114, TEAM_LINE0_COLOR = 0x118, TEAM_LINE0_FLAGS = 0x11C,
    TEAMRES_TEXT_PTR = 0x124, TEAM_LINE1_COLOR = 0x128, TEAM_LINE1_FLAGS = 0x12C, TEAMRES_TIME_TEXT = 0x174,
    TEAM_PLAYTIME_STR = 0x2D0, TEAM_POINTS_STR = 0x2E4
};
/* More TCCAdBattleResult_Team fields (names as in sys/battle.c and sys/ccad_battle_result.c). */
enum {
    BRES_SLOT_TABLE = 0x10,       /* -> per-slot table read by Table_GetSlotAc / Team_GetOldRating, or 0 */
    BRES_LAYER_INTRO = 0x64, BRES_LAYER_68 = 0x68, BRES_LAYER_6C = 0x6C, BRES_LAYER_LARGE = 0x70,
    BRES_LAYER_RATING = 0x74,
    BRES_HOLD_TIMER = 0x7C,       /* s32 per team (stride 4) */
    BRES_PANELS = 0x84,           /* u32 per team (stride 0x10) x 4 */
    BRES_CURSOR = 0xA4,           /* u32 per team (stride 4): panel cursor, -1 = none */
    BRES_PANEL_COUNT = 0xAC,      /* s32 per team (stride 4): number of panels */
    BRES_RATING_REC = 0xB4,       /* per team (stride 0x10): rating record {present, number, trend, trend} */
    BRES_RATING_NUMBER = 0xB8,    /* the record's number: the account id of the team's first player */
    BRES_RATING_TREND = 0xBC,     /* the record's per-member trend (0 up, 1 down) */
    BRES_TEAM_ENTRIES = 0xD4,     /* per team (stride 0x20) x 4 entries of 8 bytes */
    BRES_CALLBACK_DATA = 0xD8,    /* second word of each entry */
    BRES_CAPTION = 0x134,         /* caption records, 0x10 bytes per slot (0x40 cleared) */
    BRES_PANEL_STATE = 0x188,     /* s32 per team (stride 4) */
    RESULT_NAMES = 0x190,         /* per team (RESULT_NAME_PLAYER_STRIDE) name / stat texts, cleared 0x140 */
    BRES_RATING_DIGITS = 0x1CC,   /* in a team column: the digit words of the rating number */
    BRES_STAT0_STR = 0x1E0, BRES_STAT1_STR = 0x1F4, BRES_STAT2_STR = 0x208, BRES_STAT3_STR = 0x21C
};
enum { RESULT_NAME_PLAYER_STRIDE = 0xA0 };   /* bytes between the two team columns of the text area */
/* The per-player result record at BATTLE_RESULT_RECORDS (halfwords summed into the team stats). */
enum { RESREC_STRIDE = 0x28, RESREC_STAT0 = 0, RESREC_STAT1 = 2, RESREC_STAT2 = 4, RESREC_STAT3 = 8 };
enum { PLAYERINFO_RECORD_FLAG = 7 };   /* s8: 0 = the player has a battle record */
/* TCCAdGetCard fields. */
enum {
    GETCARD_OWNER = 0x60, GETCARD_PKG_LAYOUT = 0x64, GETCARD_PKG_SECOND = 0x6C, GETCARD_PLAYER_CHOICE = 0x160,
    GETCARD_SLOT_LAYERS = 0xA0, GETCARD_REWARD = 0x168, GETCARD_RATE_TEXT = 0x1A0, GETCARD_SWAP_TEXT = 0x268,
    GETCARD_FLAGS = 0x334,
    GETCARD_REWARD_SLOT = 0x174, GETCARD_FLOAT = 0x178, GETCARD_TEXT_PTR = 0x17C, GETCARD_TEXT_COLOR = 0x180,
    GETCARD_TEXT_FLAGS = 0x184, GETCARD_TEXT_BUF = 0x18C
};
/* End-of-battle rating object (TCCMenuSeqBase, kind 7) fields. */
enum { RATEEND_PLAYER_WORD0 = 0x64, RATEEND_PLAYER_WORD1 = 0x68,   /* two words per player (stride 8) */
       RATEEND_DISPLAY = 0x9C,                                      /* u32 per player: the rating display */
       RATEEND_DELTA = 0xAC,                                        /* u32 per player: the rating change */
       MENUSEQ_STK_PACKET = 0x8, MENUSEQ_STK_PACKET_FLAG = 0x10 };  /* stack: the packet and its type byte */
/* TAdScrollWinGC fields (names as in battle/obj_field_base.c). */
enum { ADSCROLL_UV = 0x2C, ADSCROLL_ALPHA = 0x3C, ADSCROLL_CHILD = 0x40, ADSCROLL_TEXT_MODE = 0x44, ADSCROLL_MODE = 0x4C,
       ADSCROLL_AGE = 0x50 };   /* UV: four f32 (u0 v0 u1 v1) at +0x2C..+0x38 */
/* TCCGetCardInput fields. */
enum { IN_CTRL = 0x1C, IN_REC = 0x20, IN_STICK = 0x24, IN_FLAGS = 0x28 };
/* TCCGetCardCtrl / TCardEntryMenu fields. */
enum { CTRL_FRAMES = 0x48, CTRL_TEAM = 0x168, CTRL_TRADE_OBJ = 0x188 };
enum { STK_TRADE_TEXT = 8, STK_TRADE_I2F = 0x1B0 };   /* TradeOffer frame: the notice text, the int-to-float pair */
enum { TRADE_OFFER_FRAMES = 0x3C, TRADE_SCROLL_BIAS = 0x19 };
enum { CEM_HIDE_OBJ = 0x64, CEM_DECK_WIN = 0x74, CEM_OPP_WIN = 0x78, ENTRY_BLOCK_WIN = 0x90, ENTRY_DECK_ACT = 0xA8 };

/* =====================================================================================
 *  PSO3_TCCAdBattleResult_Team_GetPlayTimeMinSec (0x802A272C, 40 instructions)
 *  (out_minutes, out_seconds): the battle's length from the global frame counter
 *  (r13-0x4454) divided by the video's frame step (60 or 50): total = trunc(frames / step),
 *  seconds = total / 60, minutes = seconds / 60 (capped at 9999 min 59 s), seconds = the remainder.
 *  r3 -> u32 minutes, r4 -> u32 seconds.  Frame 0x30 (the bias words at sp+8 / sp+0xC, the
 *  fctiwz result at sp+0x10).
 * ===================================================================================== */
void port_TCCAdBattleResult_Team_GetPlayTimeMinSec(CPUState* ctx) {
    enum { FRAME = 0x30 };
    const u32 outMin = ctx->gpr[3], outSec = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, FRAME);
    const s32 frames = (s32)guest_call(ctx, PSO3_Global_Get4454);
    guest_call(ctx, PSO3_Video_GetFrameStep);                                    /* PSO3_Video_GetFrameStep -> f1 */
    const f64 step = ctx->fpr[1];
    const f64 f0 = int_to_single(ctx, sp + STK_CONV_HI, frames, BIAS_DOUBLE_TEAM);
    set_both(ctx, 0, (f64)(f32)(f0 / step));                         /* fdivs */
    lf_fctiw(ctx, 0, 0, 1);                                          /* fctiwz */
    {
        const u64 bits = lf_f64bits(ctx->fpr[0]);
        g_w32(ctx, sp + STK_FCTIW, (u32)(bits >> 32));
        g_w32(ctx, sp + STK_FCTIW_LO, (u32)bits);
    }
    const u32 secs = g_u32(ctx, sp + STK_FCTIW_LO) / 60u;
    u32 minutes = secs / 60u;
    u32 sec = secs - minutes * 60u;
    if (minutes > 0x270Fu) { minutes = 0x270Fu; sec = 0x3Bu; }
    if (sec > 0x3Bu) sec = 0x3Bu;
    g_w32(ctx, outMin, minutes);
    g_w32(ctx, outSec, sec);
    port_frame_leave(ctx, FRAME);
}

/* TCFigureDarthBeruraPunch fields (named in readability round 3). */
enum {
    DP_RENDER_Y = 0x138,   /* f32 vertical offset added to the translate in Render */
    DP_SUBOBJ_VTABLE = 0x118,   /* vtable of the embedded sub-object at +0x104 */
    DP_SUBOBJ = 0x104,   /* embedded sub-object (Vt80436b80) used around the draw */
};

/* =====================================================================================
 *  PSO3_TCFigureDarthBeruraPunch_ResetAll (0x801FAE40, 32 instructions)
 *  (this): clears the punch state words (+0x120 / +0x124, +0x13C / +0x140), the float fields
 *  (+0x128..+0x138, +0x15C..+0x164) to the pool constant r2-0x46A0, calls the virtual method at
 *  slot 3 (+0xC) of the object whose vtable pointer is at +0x118 with (this + 0x104, 0), then
 *  ResetTimers(this).  Returns ResetTimers' r3.
 * ===================================================================================== */
void port_TCFigureDarthBeruraPunch_ResetAll(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    /* the pool float every punch float field is reset to */
    const f32 f0 = R2F(-0x46A0);
    g_w32(ctx, self + DP_STATE, 0);
    g_w32(ctx, self + DP_TARGET, 0);
    st_f32x(ctx, self + DP_DIR, f0);
    st_f32x(ctx, self + DP_DIR + 4, f0);
    st_f32x(ctx, self + DP_DIR + 8, f0);
    st_f32x(ctx, self + DP_SPEED, f0);
    st_f32x(ctx, self + DP_RENDER_Y, f0);
    g_w32(ctx, self + 0x13C, 0);
    g_w32(ctx, self + 0x140, 0);
    st_f32x(ctx, self + DP_START + 8, f0);
    st_f32x(ctx, self + DP_START + 4, f0);
    st_f32x(ctx, self + DP_START, f0);
    const u32 vt = g_u32(ctx, self + DP_SUBOBJ_VTABLE);
    guest_call(ctx, g_u32(ctx, vt + VTABLE_SLOT_3), self + DP_SUBOBJ, 0);
    ctx->gpr[3] = guest_call(ctx, PSO3_TCFigureDarthBeruraPunch_ResetTimers, self);
}

/* =====================================================================================
 *  PSO3_TCCGetCardInput_Ctor (0x802C6C64, 24 instructions)
 *  (this, _, record, pad-slot): TObject_Ctor, vtable 0x80480E80 at +0x18, +0 = r13-0x69D8,
 *  +0x1C = r4, +0x20 = r5, +0x28 = +0x24 = 0.  Returns this.
 * ===================================================================================== */
void port_TCCGetCardInput_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], controller = ctx->gpr[4], record = ctx->gpr[5];
    guest_call(ctx, PSO3_TObject_Ctor, self);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TCCGetCardInput);
    g_w32(ctx, self + OBJ_CLASS_ID, g_u32(ctx, G_TCCGETCARDINPUT_CLASS_PTR));
    g_w32(ctx, self + IN_CTRL, controller);
    g_w32(ctx, self + IN_REC, record);
    g_w32(ctx, self + IN_FLAGS, 0);
    g_w32(ctx, self + IN_STICK, 0);
    ctx->gpr[3] = self;
}

/* =====================================================================================
 *  PSO3_TCCGetCardInput_Update (0x802C6A54, 110 instructions)
 *  (this): per-frame input sampling of the get-card screen.  +0x28 (input flags) starts at 0.
 *  When the controller (+0x1C) exists and its +0x160 is set: pad index = the record value of the
 *  player in +0x20 (negative -> 0).  Unless a shortcut is active: +0x24 = the stick's horizontal
 *  halfword (+0x3A of the pad record), else 0.  Flags: 4 = button 4 held (8 added when it was newly
 *  pressed); else 1 = button 0x80 pressed, 2 = button 0x40 pressed; 0x14 = button 0x400 held.
 *  Reads the pad (host-side input state).
 * ===================================================================================== */
void port_TCCGetCardInput_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    g_w32(ctx, self + IN_FLAGS, 0);
    const u32 ctrl = g_u32(ctx, self + IN_CTRL);
    if (ctrl == 0) return;
    if (guest_call(ctx, PSO3_TCCGetCardInput_Get_160, ctrl) == 0) return;
    s32 idx = (s32)guest_call(ctx, PSO3_TCCGetCardInput_GetRecordValueIfActive, (u32)(s32)(s16)g_u32(ctx, self + IN_REC)); /* GetRecordValueIfActive */
    if (idx < 0) idx = 0;
    const u32 padRec = PAD_BASE + (u32)idx * PAD_STRIDE;
    const u32 pad = padRec + PAD_STATE;
    u32 stick = 0;
    if (guest_call(ctx, K_ShortCut_IsActive) == 0) stick = (u32)g_s16(ctx, padRec + PAD_STICK_H);
    g_w32(ctx, self + IN_STICK, stick);
    int done = 0;
    if (guest_call(ctx, K_ShortCut_IsActive) == 0) {
        if (guest_call(ctx, K_Pad_IsHeld, pad, 4) != 0) {
            g_w32(ctx, self + IN_FLAGS, g_u32(ctx, self + IN_FLAGS) | 4);
            if (guest_call(ctx, K_ShortCut_IsActive) == 0 && guest_call(ctx, K_Pad_IsPressed, pad, 4) != 0)
                g_w32(ctx, self + IN_FLAGS, g_u32(ctx, self + IN_FLAGS) | 8);
            done = 1;
        }
    }
    if (!done) {
        if (guest_call(ctx, K_ShortCut_IsActive) == 0 && guest_call(ctx, K_Pad_IsPressedWithStick, pad, 0x80) != 0)
            g_w32(ctx, self + IN_FLAGS, g_u32(ctx, self + IN_FLAGS) | 1);
        else if (guest_call(ctx, K_ShortCut_IsActive) == 0 && guest_call(ctx, K_Pad_IsPressedWithStick, pad, 0x40) != 0)
            g_w32(ctx, self + IN_FLAGS, g_u32(ctx, self + IN_FLAGS) | 2);
    }
    if (guest_call(ctx, K_ShortCut_IsActive) == 0 && guest_call(ctx, K_Pad_IsHeld, pad, 0x400) != 0)
        g_w32(ctx, self + IN_FLAGS, g_u32(ctx, self + IN_FLAGS) | 0x14);
}

/* =====================================================================================
 *  PSO3_TAdScrollWinGC_Ctor (0x801B337C, 96 instructions)
 *  (this, _, mode, text): the scrolling message window of the GC ad screens.  TObject_Ctor, vtable
 *  0x804693E8, +0 = r13-0x72F8, r13-0x4BE0 = Global_Get4e18(), +0x3C/+0x40/+0x48/+0x4C/+0x50 = 0,
 *  +0x44 = mode.  code = GetResultCode(this); +0x40 = a message scroll-bar window; its text lines:
 *  mode 0/1 -> ten strings 0x12.. (code + 0..9); mode 2/3/5 -> the text; mode 4 -> string(0x12, code).
 *  Then the window lines are reset and its floats initialised; +0x2C..+0x38 = pool floats
 *  r2-0x4FC4/-0x4FC0/-0x4FBC/-0x4FB8.  Returns this.
 * ===================================================================================== */
void port_TAdScrollWinGC_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], mode = ctx->gpr[5], text = ctx->gpr[6];
    guest_call(ctx, PSO3_TObject_Ctor, self);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TAdScrollWinGC);
    g_w32(ctx, self + OBJ_CLASS_ID, g_u32(ctx, G_CLASSDESC_TADSCROLLWINGC));
    g_w32(ctx, SMALL_DATA(-0x4BE0), guest_call(ctx, PSO3_Global_Get4e18));
    g_w32(ctx, self + ADSCROLL_ALPHA, 0);
    g_w32(ctx, self + ADSCROLL_CHILD, 0);
    g_w32(ctx, self + ADSCROLL_TEXT_MODE, mode);
    g_w32(ctx, self + 0x48, 0);
    g_w32(ctx, self + ADSCROLL_MODE, 0);
    g_w32(ctx, self + ADSCROLL_AGE, 0);
    const u32 code = guest_call(ctx, PSO3_TAdScrollWinGC_GetResultCode, self);
    g_w32(ctx, self + ADSCROLL_CHILD, guest_call(ctx, PSO3_TWindowMessageScrollBar_Create, G_ADSCROLL_SCROLLBAR_POS, G_ADSCROLL_SCROLLBAR_SIZE, 0, 0x1E)); /* TWindowMessageScrollBar_Create */
    const s32 m = g_s32(ctx, self + ADSCROLL_TEXT_MODE);
    if (m == 0 || m == 1) {
        for (u32 i = 0; i < 10; i++) {
            const u32 str = guest_call(ctx, PSO3_Text_GetString, 0x12, code + i);
            guest_call(ctx, PSO3_TWindow_AddLine, g_u32(ctx, self + ADSCROLL_CHILD), str, 1);
        }
    } else if (m == 2 || m == 3 || m == 5) {
        guest_call(ctx, PSO3_TWindow_AddLine, g_u32(ctx, self + ADSCROLL_CHILD), text, 1);
    } else if (m == 4) {
        const u32 str = guest_call(ctx, PSO3_Text_GetString, 0x12, code);
        guest_call(ctx, PSO3_TWindow_AddLine, g_u32(ctx, self + ADSCROLL_CHILD), str, 1);
    }
    guest_call(ctx, PSO3_TWindow_ResetLines, g_u32(ctx, self + ADSCROLL_CHILD));
    guest_call(ctx, PSO3_TWindowBase_GetEntry_Thunk, g_u32(ctx, self + ADSCROLL_CHILD));
    guest_call(ctx, PSO3_Object_InitFloats70, g_u32(ctx, self + ADSCROLL_CHILD));
    st_f32x(ctx, self + ADSCROLL_UV, R2F(-0x4FC4));
    st_f32x(ctx, self + ADSCROLL_UV + 4, R2F(-0x4FC0));
    st_f32x(ctx, self + ADSCROLL_UV + 8, R2F(-0x4FBC));
    st_f32x(ctx, self + ADSCROLL_UV + 12, R2F(-0x4FB8));
    ctx->gpr[3] = self;
}

/* =====================================================================================
 *  PSO3_Battle_ApplyEndRatings (0x802A75D8, 86 instructions) - really the constructor of the
 *  end-of-battle rating object.  (this, _): MenuSeqBase_Ctor(this, _, 7), vtable 0x8047FFB8,
 *  state fields cleared (+0x34 = 0, +0x38 = -1, +0x60, +0x84..+0x98), per player 0..3: +0x64/+0x68 + 8k
 *  = 0, +0x9C + 4k = the player's rating display (0 when not in battle), table 0x804F25C0[k] =
 *  PlayerHasFlag4(k).  memset(0x804F25B0, 0, 0x10); in a card battle with the global flag 0x1B58 set
 *  the local player's bit is set (Table_SetBitGlobal2); then ApplyEndRatingsAndRecord(), +0xAC + 4k =
 *  RatingDelta(k), and a 4-byte-kind packet (type 4) built by GetGlobalByte6CC8ViaThunk is sent
 *  (host-side network send); the global menu flag 4 is set.  Returns this.
 * ===================================================================================== */
void port_Battle_ApplyEndRatings(CPUState* ctx) {
    enum { FRAME = 0x30 };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    guest_call(ctx, K_MenuSeqBase_Ctor, self, ctx->gpr[4], 7);
    g_w32(ctx, self + OBJ_VTABLE, RATING_END_VTABLE);
    g_w32(ctx, self + MENUSEQ_STATE, 0);
    g_w32(ctx, self + 0x38, 0xFFFFFFFFu);
    g_w32(ctx, self + 0x84, 0);
    g_w32(ctx, self + 0x88, 0);
    g_w32(ctx, self + 0x8C, 0);
    g_w32(ctx, self + 0x90, 0);
    g_w32(ctx, self + 0x98, 0);
    g_w32(ctx, self + 0x94, 0);
    g_w32(ctx, self + MENUSEQ_PACKAGE, 0);
    for (u32 k = 0; k < 4; k++) {
        g_w32(ctx, self + RATEEND_PLAYER_WORD0 + 8 * k, 0);
        g_w32(ctx, self + RATEEND_PLAYER_WORD1 + 8 * k, 0);
        g_w32(ctx, self + RATEEND_DISPLAY + 4 * k, 0);
        const u32 pc = guest_call(ctx, K_PlayerBattleCtx_GetIfNotInBattle, k);
        if (pc != 0) g_w32(ctx, self + RATEEND_DISPLAY + 4 * k, guest_call(ctx, K_Status_GetRatingDisplay, pc));
        g_w32(ctx, RATING_DISPLAY_TABLE + 4 * k, guest_call(ctx, PSO3_Battle_PlayerHasFlag4_801EA788, k));
    }
    guest_call(ctx, PSO3_memset, RATING_BITS_BLOCK, 0, 0x10);
    if (guest_call(ctx, K_Scene_IsCardBattle) != 0) {
        if (guest_call(ctx, PSO3_GlobalFlag_TestBoolViaThunk2) != 0) {                       /* PSO3_GlobalFlag_TestBoolViaThunk2 (flag 0x1B58) */
            const u32 local = guest_call(ctx, K_Battle_GetLocalPlayerIndex);
            guest_call(ctx, PSO3_Table_SetBitGlobal2, (u32)(s32)(s16)local);
        }
    }
    guest_call(ctx, PSO3_Battle_ApplyEndRatingsAndRecord);
    for (u32 k = 0; k < 4; k++)
        g_w32(ctx, self + RATEEND_DELTA + 4 * k, guest_call(ctx, PSO3_RatingDelta_Calculate, k));
    guest_call(ctx, PSO3_GetGlobalByte6CC8ViaThunk, sp + MENUSEQ_STK_PACKET);
    g_w8(ctx, sp + MENUSEQ_STK_PACKET_FLAG, 4);
    guest_call(ctx, PSO3_Net_PrepareAndSend, sp + MENUSEQ_STK_PACKET);
    guest_call(ctx, K_MenuSeqBase_SetGlobalMenuFlags, 4);
    ctx->gpr[3] = self;
    port_frame_leave(ctx, FRAME);
}

/* =====================================================================================
 *  PSO3_TCCAdBattleResult_Team_RatingInfo / Team_Ctor (0x802A3F74, 123 instructions)
 *  (this, _): MenuSeqBase_Ctor(this, _, 10), vtable 0x8047FD60, +0 = r13-0x6A98, state fields,
 *  two 4-entry tables per team cleared (+0x84, +0xD4/+0xD8), per team (0..1) +0xAC/+0x7C/+0x188 = 0,
 *  +0xA4 = -1, RatingInfo_Clear(this + 0xB4 + 0x10 t); text buffers cleared with memset (+0x190 0x140,
 *  +0x2D0 / +0x2E4 / +0x174 0x14, +0x134 0x40); text 0x29/0 at +0x114; the dim colour / flags at
 *  +0x118 / +0x11C / +0x128 / +0x12C; +0x124 = this + 0x174; +0x60 = the layout package for the
 *  language (state 3 = failed when it is 0); then FormatTeamStats(this).  Returns this.
 * ===================================================================================== */
void port_TCCAdBattleResult_Team_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_MenuSeqBase_Ctor, self, ctx->gpr[4], 0xA);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TCCAdBattleResult_Team);
    g_w32(ctx, self + OBJ_CLASS_ID, g_u32(ctx, G_TCCADBATTLERESULT_TEAM_CLASS_PTR));
    g_w32(ctx, self + MENUSEQ_STATE, 0);
    g_w32(ctx, self + 0x38, 0xFFFFFFFFu);
    g_w32(ctx, self + BRES_LAYER_INTRO, 0);
    g_w32(ctx, self + BRES_LAYER_68, 0);
    g_w32(ctx, self + BRES_LAYER_6C, 0);
    g_w32(ctx, self + BRES_LAYER_LARGE, 0);
    g_w32(ctx, self + BRES_LAYER_RATING, 0);
    g_w32(ctx, self + 0x78, 0);
    for (u32 i = 0; i < 2; i++)
        for (u32 j = 0; j < 4; j++) {
            g_w32(ctx, self + BRES_PANELS + 0x10 * i + 4 * j, 0);
            g_w32(ctx, self + BRES_TEAM_ENTRIES + 0x20 * i + 8 * j, 0);
            g_w32(ctx, self + BRES_CALLBACK_DATA + 0x20 * i + 8 * j, 0);
        }
    for (u32 t = 0; t < 2; t++) {
        g_w32(ctx, self + BRES_PANEL_COUNT + 4 * t, 0);
        g_w32(ctx, self + BRES_CURSOR + 4 * t, 0xFFFFFFFFu);
        g_w32(ctx, self + BRES_HOLD_TIMER + 4 * t, 0);
        g_w32(ctx, self + BRES_PANEL_STATE + 4 * t, 0);
        guest_call(ctx, K_Team_RatingInfo_Clear, self + BRES_RATING_REC + 0x10 * t);
    }
    guest_call(ctx, PSO3_memset, self + RESULT_NAMES, 0, 0x140);
    guest_call(ctx, PSO3_memset, self + TEAM_PLAYTIME_STR, 0, 0x14);
    guest_call(ctx, PSO3_memset, self + TEAM_POINTS_STR, 0, 0x14);
    guest_call(ctx, PSO3_memset, self + TEAMRES_TIME_TEXT, 0, 0x14);
    guest_call(ctx, PSO3_memset, self + BRES_CAPTION, 0, 0x40);
    g_w32(ctx, self + TEAM_LINE0_COLOR, TEAM_COLOR_DIM);
    g_w32(ctx, self + TEAM_LINE0_FLAGS, 1);
    g_w32(ctx, self + TEAM_LINE0_TEXT, guest_call(ctx, PSO3_Text_GetString, 0x29, 0));
    g_w32(ctx, self + TEAM_LINE1_COLOR, TEAM_COLOR_DIM);
    g_w32(ctx, self + TEAM_LINE1_FLAGS, 1);
    g_w32(ctx, self + TEAMRES_TEXT_PTR, self + TEAMRES_TIME_TEXT);
    g_w32(ctx, self + TEAM_PKG_LAYOUT, guest_call(ctx, K_AePackage_CreateForLang, self, STR_TEAM_PACKAGE_NAME, 1, g_u32(ctx, G_GAME_FONT_SINGLE_BYTE_OK)));
    if (g_u32(ctx, self + TEAM_PKG_LAYOUT) == 0) guest_call(ctx, K_MenuSeqBase_SetState, self, 3);
    guest_call(ctx, K_Team_FormatTeamStats, self);
    ctx->gpr[3] = self;
}

/* TCCAdBattleResult fields (named in readability round 3). */
enum {
    BTLRES_INTRO_LAYOUT = 0x68,   /* u32 -> intro layout layer (0 = failed, state 1) */
    BTLRES_RANK_ICONS = 0x74,   /* u32[4] -> rank icon layers */
};

/* =====================================================================================
 *  PSO3_TCCAdBattleResult_Person_Ctor (0x802A8E44, 112 instructions)
 *  (this, _): the personal battle-result screen.  MenuSeqBase_Ctor(this, _, 9), vtable 0x80480030,
 *  +0 = r13-0x6A5C, state fields cleared, +0x74..+0x80 cleared, +0x88 = 2, +0x8C / +0x90 = the pool
 *  float r2-0x3974, memset(+0xDC, 0x690) and memset(+0x76C, 0x14); +0x60 = package for the language,
 *  +0x64 = a second AePackage (0x5C bytes from the heap); either missing -> state 3.  Four table rows
 *  at +0xA0 + 0x10 i: colour 0xFF333333 (row 3: -1) and +0xA4 = 1; +0xD4 = 12 for a non-English
 *  language; +0x9C / +0xAC = strings 0x29/0 and 0x29/1; +0xBC = this + 0x76C; FormatStats(this).
 *  Returns this.
 * ===================================================================================== */
void port_TCCAdBattleResult_Person_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_MenuSeqBase_Ctor, self, ctx->gpr[4], 9);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TCCAdBattleResult_Person);
    g_w32(ctx, self + OBJ_CLASS_ID, g_u32(ctx, G_TCCADBATTLERESULT_PERSON_CLASS_PTR));
    g_w32(ctx, self + MENUSEQ_STATE, 0);
    g_w32(ctx, self + 0x38, 0xFFFFFFFFu);
    g_w32(ctx, self + PERSON_SUBSTATE, 0);
    g_w32(ctx, self + PERSON_PAGE, 0);
    g_w32(ctx, self + BTLRES_INTRO_LAYOUT, 0);
    g_w32(ctx, self + PERSON_SPRITE, 0);
    g_w32(ctx, self + PERSON_LAYER, 0);
    g_w32(ctx, self + 0x84, 0);
    for (u32 i = 0; i < 4; i++) g_w32(ctx, self + BTLRES_RANK_ICONS + 4 * i, 0);
    g_w32(ctx, self + PERSON_ROW_OFFSET, 2);
    const f32 f0 = R2F(-0x3974);
    st_f32x(ctx, self + PERSON_ANIM_POS, f0);
    st_f32x(ctx, self + PERSON_ANIM_TARGET, f0);
    guest_call(ctx, PSO3_memset, self + PERSON_ROW_TEXTS, 0, 0x690);
    guest_call(ctx, PSO3_memset, self + PERSON_TEXT_BUF, 0, 0x14);
    g_w32(ctx, self + PERSON_PKG_LAYOUT, guest_call(ctx, K_AePackage_CreateForLang, self, STR_PERSON_PACKAGE_NAME, 1, g_u32(ctx, G_GAME_FONT_SINGLE_BYTE_OK)));
    if (g_u32(ctx, self + PERSON_PKG_LAYOUT) == 0) guest_call(ctx, K_MenuSeqBase_SetState, self, 3);
    u32 pkg = guest_call(ctx, PSO3_Heap_Alloc, 0x5C);
    if (pkg != 0) pkg = guest_call(ctx, K_AePackage_Ctor, pkg, self, STR_PERSON_PACKAGE2_NAME, 1);
    g_w32(ctx, self + PERSON_PKG_SECOND, pkg);
    if (g_u32(ctx, self + PERSON_PKG_SECOND) == 0) guest_call(ctx, K_MenuSeqBase_SetState, self, 3);
    for (u32 i = 0; i < 4; i++) {
        g_w32(ctx, self + PERSON_ROW_COLOR + 0x10 * i, i == 3 ? 0xFFFFFFFFu : TEAM_COLOR_DIM);
        g_w32(ctx, self + PERSON_ROW_FLAGS + 0x10 * i, 1);
    }
    if (g_s32(ctx, G_GAME_FONT_SINGLE_BYTE_OK) != 0) g_w32(ctx, self + PERSON_FLAGS, 0xC);
    g_w32(ctx, self + PERSON_ROW0_TEXT, guest_call(ctx, PSO3_Text_GetString, 0x29, 0));
    g_w32(ctx, self + PERSON_ROW1_TEXT, guest_call(ctx, PSO3_Text_GetString, 0x29, 1));
    g_w32(ctx, self + PERSON_ROW2_TEXT, self + PERSON_TEXT_BUF);
    guest_call(ctx, K_Person_FormatStats, self);
    ctx->gpr[3] = self;
}

/* TCCAdGetCard fields (named in readability round 3). */
enum {
    GETCARD_NEXT_STATE = 0x330,   /* s32 state to switch to when the pending flag is handled */
    GETCARD_LAYER = 0x74,   /* u32 -> intro AeLayer (0 until created) */
};

/* =====================================================================================
 *  PSO3_TCCAdGetCard_Ctor (0x802C4CD4, 111 instructions)
 *  (this, parent): the get-card screen.  MenuSeqBase_Ctor(this, _, 12), vtable 0x80480DD0,
 *  +0 = r13-0x69E0, +0x60 = parent; +0x160 = RuleMenu_GetPlayerChoice(GetPlayerSlot(parent));
 *  the state fields, tables (+0x78 x6, +0x90 x4, +0xA0 x30, +0x120 x15) and two 0xC8-byte buffers
 *  (+0x1A0, +0x268) cleared; +0x178 = pool float r2-0x3634; +0x174 = -1; +0x18C text buffer 0x14
 *  with the dim colour (+0x180 / +0x184 / +0x17C); +0x64 = the language package (name r13-0x69E8),
 *  +0x6C = a second AePackage (name r13-0x69E4, 0x5C bytes from the heap); state 3.  Returns this.
 * ===================================================================================== */
void port_TCCAdGetCard_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], parent = ctx->gpr[4];
    guest_call(ctx, K_MenuSeqBase_Ctor, self, parent, 0xC);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TCCAdGetCard);
    g_w32(ctx, self + OBJ_CLASS_ID, g_u32(ctx, G_TCCADGETCARD_CLASS_PTR));
    g_w32(ctx, self + GETCARD_OWNER, parent);
    const u32 slot = guest_call(ctx, PSO3_TCCAdGetCard_GetPlayerSlot, g_u32(ctx, self + GETCARD_OWNER));
    g_w32(ctx, self + GETCARD_PLAYER_CHOICE, guest_call(ctx, K_RuleMenu_GetPlayerChoice, slot));
    g_w32(ctx, self + GETCARD_NEXT_STATE, 0);
    g_w32(ctx, self + GETCARD_FLAGS, 0);
    g_w32(ctx, self + 0x164, 0);
    st_f32x(ctx, self + GETCARD_FLOAT, R2F(-0x3634));
    g_w32(ctx, self + GETCARD_REWARD_SLOT, 0xFFFFFFFFu);
    g_w32(ctx, self + GETCARD_REWARD, 0);
    guest_call(ctx, PSO3_memset, self + GETCARD_RATE_TEXT, 0, 0xC8);
    guest_call(ctx, PSO3_memset, self + GETCARD_SWAP_TEXT, 0, 0xC8);
    g_w32(ctx, self + GETCARD_PKG_LAYOUT, 0);
    g_w32(ctx, self + 0x68, 0);
    g_w32(ctx, self + 0x70, 0);
    g_w32(ctx, self + GETCARD_LAYER, 0);
    for (u32 i = 0; i < 6; i++) g_w32(ctx, self + 0x78 + 4 * i, 0);
    g_w32(ctx, self + 0x15C, 0);
    for (u32 i = 0; i < 4; i++) g_w32(ctx, self + 0x90 + 4 * i, 0);
    for (u32 i = 0; i < 0x1E; i++) g_w32(ctx, self + GETCARD_SLOT_LAYERS + 4 * i, 0);
    for (u32 i = 0; i < 0xF; i++) g_w32(ctx, self + 0x120 + 4 * i, 0);
    g_w32(ctx, self + 0x118, 0);
    g_w32(ctx, self + 0x11C, 0);
    guest_call(ctx, PSO3_memset, self + GETCARD_TEXT_BUF, 0, 0x14);
    g_w32(ctx, self + GETCARD_TEXT_COLOR, TEAM_COLOR_DIM);
    g_w32(ctx, self + GETCARD_TEXT_FLAGS, 1);
    g_w32(ctx, self + GETCARD_TEXT_PTR, self + GETCARD_TEXT_BUF);
    g_w32(ctx, self + GETCARD_PKG_LAYOUT, guest_call(ctx, K_AePackage_CreateForLang, self, g_u32(ctx, SMALL_DATA(-0x69E8)), 0, g_u32(ctx, G_GAME_FONT_SINGLE_BYTE_OK)));
    u32 pkg = guest_call(ctx, PSO3_Heap_Alloc, 0x5C);
    if (pkg != 0) pkg = guest_call(ctx, K_AePackage_Ctor, pkg, parent, g_u32(ctx, SMALL_DATA(-0x69E4)), 0);
    g_w32(ctx, self + GETCARD_PKG_SECOND, pkg);
    guest_call(ctx, K_MenuSeqBase_SetState, self, 3);
    ctx->gpr[3] = self;
}

/* =====================================================================================
 *  PSO3_TCCAdBattleResult_Person_HandleInput (0x802A88A8, 146 instructions)
 *  (this): input of the personal result screen, only while the sub-state (+0x98) is 0.
 *  Unless a shortcut is active: button 4 -> state 2 + sound 0x51424; button 2 -> when CanExit:
 *  SetExitFlag8, state 2, sound 0x51426, else the refusal sound 0x51435.  In menu state 1 (+0x34):
 *  stick up/down (0x10 / 0x20, repeat 6/1) moves the cursor (+0x94) within 0..10 with sound
 *  0x5145C; leaving the range starts a scroll (sub-state 2 / 1) and clamps.  A move clears +0xD8
 *  while +0xD4 has bit 4 or 8.  Reads the pad and plays sounds (host-side).
 * ===================================================================================== */
void port_TCCAdBattleResult_Person_HandleInput(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (g_s32(ctx, self + PERSON_SUBSTATE) != 0) return;
    const u32 pad = PAD_BASE + PAD_STATE;
    u32 moved = 0;
    int handled = 0;
    if (guest_call(ctx, K_ShortCut_IsActive) == 0 && guest_call(ctx, K_Pad_IsPressed, pad, 4) != 0) {
        guest_call(ctx, K_MenuSeqBase_SetState, self, 2);
        guest_call(ctx, PSO3_SE_Play, SE_RESULT_CANCEL, 0, 0, 0);
        handled = 1;
    } else if (guest_call(ctx, K_ShortCut_IsActive) == 0 && guest_call(ctx, K_Pad_IsPressed, pad, 2) != 0) {
        if (guest_call(ctx, K_Person_CanExit, self) != 0) {
            guest_call(ctx, K_Person_SetExitFlag8, self);
            guest_call(ctx, K_MenuSeqBase_SetState, self, 2);
            guest_call(ctx, PSO3_SE_Play, SE_RESULT_OK, 0, 0, 0);
        } else {
            guest_call(ctx, PSO3_SE_Play, SE_RESULT_REFUSED, 0, 0, 0);
        }
        handled = 1;
    }
    if (!handled && guest_call(ctx, K_Field34_Equals, self, 1) != 0) {
        int up = 0;
        if (guest_call(ctx, K_ShortCut_IsActive) == 0 && guest_call(ctx, K_Pad_IsPressedRepeatWithStick, pad, 0x10, 6, 1) != 0) {
            up = 1;
            g_w32(ctx, self + PERSON_PAGE, g_u32(ctx, self + PERSON_PAGE) - 1);
            if (g_s32(ctx, self + PERSON_PAGE) >= 0) {
                guest_call(ctx, PSO3_SE_Play, SE_RESULT_CURSOR, 0, 0, 0);
                moved = 1;
            }
        }
        if (!up && guest_call(ctx, K_ShortCut_IsActive) == 0 &&
            guest_call(ctx, K_Pad_IsPressedRepeatWithStick, pad, 0x20, 6, 1) != 0) {
            g_w32(ctx, self + PERSON_PAGE, g_u32(ctx, self + PERSON_PAGE) + 1);
            if (g_s32(ctx, self + PERSON_PAGE) < 0xB) {
                guest_call(ctx, PSO3_SE_Play, SE_RESULT_CURSOR, 0, 0, 0);
                moved = 1;
            }
        }
        if (g_s32(ctx, self + PERSON_PAGE) < 0) {
            guest_call(ctx, K_Person_SetScrollState, self, 2);
            g_w32(ctx, self + PERSON_PAGE, 0);
        }
        if (g_s32(ctx, self + PERSON_PAGE) >= 0xB) {
            guest_call(ctx, K_Person_SetScrollState, self, 1);
            g_w32(ctx, self + PERSON_PAGE, 0xA);
        }
    }
    if (moved != 0 && (g_u32(ctx, self + PERSON_FLAGS) & 0xC) != 0) g_w32(ctx, self + PERSON_TEXT_GEN, 0);
}

/* =====================================================================================
 *  PSO3_TCCAdBattleResult_Person_UpdateScroll (0x802A8650, 150 instructions)
 *  (this): per-frame scroll state machine of the personal result screen (sub-state +0x98).
 *  1 / 2: when the cursor row allows it, sound 0x5145C and scroll state 3 / 4, else state 0.
 *  3 / 4: animate +0x8C by f(+0x90) (fmadds with the pool constants) and move the table sprite
 *  (+0x6C object, +0x1C layout): when the animation ends the row offset (+0x88) steps by +-1,
 *  the progress resets and state 7 refills the table (intro or large, by +0x34) and returns to 0.
 *  Finally the up / down arrow elements (+0x70) are set or cleared by the row index.
 *  Plays sounds / sets layout elements (host-side).
 * ===================================================================================== */
void port_TCCAdBattleResult_Person_UpdateScroll(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const s32 state = g_s32(ctx, self + PERSON_SUBSTATE);
    int refill = 0;
    if (state == 1) {
        if ((s32)guest_call(ctx, K_Person_GetCursorRow, self) < 0x14) {
            guest_call(ctx, PSO3_SE_Play, SE_RESULT_CURSOR, 0, 0, 0);
            guest_call(ctx, K_Person_SetScrollState, self, 3);
        } else {
            guest_call(ctx, K_Person_SetScrollState, self, 0);
        }
    } else if (state == 2) {
        if ((s32)guest_call(ctx, K_Person_GetCursorRow, self) > 0) {
            guest_call(ctx, PSO3_SE_Play, SE_RESULT_CURSOR, 0, 0, 0);
            guest_call(ctx, K_Person_SetScrollState, self, 4);
        } else {
            guest_call(ctx, K_Person_SetScrollState, self, 0);
        }
    } else if (state == 3 || state == 4) {
        const f64 d = g_f64x(ctx, state == 3 ? F64_PERSON_SCROLL_DOWN : F64_PERSON_SCROLL_UP);
        f64 f2 = (f64)(f32)d;                                                  /* frsp */
        const f64 f4 = R2F(-0x3970), f3 = g_f32(ctx, self + PERSON_ANIM_TARGET), f0a = g_f32(ctx, self + PERSON_ANIM_POS);
        f64 f1 = R2F(-0x396C);
        st_f32x(ctx, self + PERSON_ANIM_POS, (f32)fmadds_x(ctx, f4, f3, f0a));
        const f64 f0 = g_f32(ctx, self + PERSON_ANIM_POS);
        f2 = (f64)(f32)(f2 * f0);                                              /* fmuls */
        set_both(ctx, 1, f1);
        set_both(ctx, 2, f2);
        guest_call(ctx, K_CardObj_SetXY18, g_u32(ctx, self + PERSON_SPRITE) + LAYER_ELEMS);
        const f32 remain = (f32)((f64)g_f32(ctx, self + PERSON_ANIM_TARGET) - (f64)g_f32(ctx, self + PERSON_ANIM_POS));
        if (!(remain > R2F(-0x3974))) {
            const s32 step = (g_s32(ctx, self + PERSON_SUBSTATE) == 3) ? 1 : -1;
            g_w32(ctx, self + PERSON_ROW_OFFSET, (u32)(g_s32(ctx, self + PERSON_ROW_OFFSET) + step));
            f1 = R2F(-0x396C);
            st_f32x(ctx, self + PERSON_ANIM_POS, R2F(-0x3974));
            set_both(ctx, 1, f1);
            set_both(ctx, 2, f1);
            guest_call(ctx, K_CardObj_SetXY18, g_u32(ctx, self + PERSON_SPRITE) + LAYER_ELEMS);
            if ((g_u32(ctx, self + PERSON_FLAGS) & 0xC) != 0) g_w32(ctx, self + PERSON_TEXT_GEN, 0);
            guest_call(ctx, K_Person_SetScrollState, self, 7);
            refill = 1;
        }
    } else if (state == 7) {
        refill = 1;
    }
    if (refill) {
        if (g_s32(ctx, self + MENUSEQ_STATE) == 0) guest_call(ctx, K_Person_FillTableIntro, self);
        else guest_call(ctx, K_Person_FillTableLarge, self);
        guest_call(ctx, K_Person_SetScrollState, self, 0);
    }
    if (g_u32(ctx, self + PERSON_LAYER) != 0) {
        if ((s32)guest_call(ctx, K_Person_GetRowIndex, self, 0) > 0)
            guest_call(ctx, K_LayoutElem_SetKind2, g_u32(ctx, self + PERSON_LAYER) + LAYER_ELEMS, 0x18E, 0x2B);
        else
            guest_call(ctx, K_LayoutElem_Clear, g_u32(ctx, self + PERSON_LAYER) + LAYER_ELEMS, 0x18E);
        if ((s32)guest_call(ctx, K_Person_GetRowIndex, self, 0xA) < 0x14)
            guest_call(ctx, K_LayoutElem_SetKind2, g_u32(ctx, self + PERSON_LAYER) + LAYER_ELEMS, 0x18D, 0x20);
        else
            guest_call(ctx, K_LayoutElem_Clear, g_u32(ctx, self + PERSON_LAYER) + LAYER_ELEMS, 0x18D);
    }
}

/* =====================================================================================
 *  PSO3_TCCAdBattleResult_Team_FormatTeamStats (0x802A3414, 187 instructions)
 *  (this): fills the team result screen's text.  Per player slot 0..3 (found by RuleMenu id, filled
 *  slot required): the player's four result halfwords (table 0x804D7928 + 0x28 id: +0, +2, +4, +8)
 *  are added to the stat sums of its team (index 0, or 1 when GetPlayerTeam says 0; sums and a member
 *  count live in the frame at sp+0x30 / 0x28 / 0x20 / 0x18 / 0x10, seeded from the table at
 *  0x8041ED98); a player with a battle record (info byte +7 == 0) marks the team slot
 *  (this + 0x10 t: +0xB4 = 1, +0xB8 = slot account id) and for its first two members compares the
 *  rating display with the old rating (+0xBC + 4 n = 0 up / 1 down).  Then the play time string
 *  (+0x2D0), the points string (+0x2E4) and per team the digit words (+0x1CC), and four stat strings
 *  (+0x1E0 / +0x1F4 / +0x208 / +0x21C, stride 0xA0 per team) are built with sprintf.
 * ===================================================================================== */
void port_TCCAdBattleResult_Team_FormatTeamStats(CPUState* ctx) {
    enum { STK_MINUTES = 0xC, STK_SECONDS = 8, FRAME = 0x60, STAT0 = 0x30, STAT1 = 0x28, STAT2 = 0x20, STAT3 = 0x18, COUNT = 0x10 };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    for (u32 n = 0; n < 5; n++) {                                  /* seed the five word pairs from the table */
        g_w32(ctx, sp + 0x30 - 8 * n, g_u32(ctx, TEAM_STAT_SEED_TABLE + 8 * n));
        g_w32(ctx, sp + 0x34 - 8 * n, g_u32(ctx, TEAM_STAT_SEED_TABLE + 8 * n + 4));
    }
    for (u32 slot = 0; slot < 4; slot++) {
        s32 id = (s32)guest_call(ctx, K_RuleMenu_FindPlayerById, slot);
        if (id < 0) continue;
        if (guest_call(ctx, K_BattleResult_IsPlayerSlotFilled, (u32)id) == 0) continue;
        const u32 rec = BATTLE_RESULT_RECORDS + (u32)id * RESREC_STRIDE;
        const u32 team = guest_call(ctx, K_Team_GetPlayerTeam, (u32)id);
        const u32 t = (team == 0) ? 1 : 0;                         /* the team index; byte offset t * 4 */
        const u32 o = t * 4;
        const u32 s0 = g_u32(ctx, sp + STAT0 + o) + g_u16(ctx, rec + RESREC_STAT0);
        const u32 s1 = g_u32(ctx, sp + STAT1 + o) + g_u16(ctx, rec + RESREC_STAT1);
        const u32 s2 = g_u32(ctx, sp + STAT2 + o) + g_u16(ctx, rec + RESREC_STAT2);
        const u32 s3 = g_u32(ctx, sp + STAT3 + o) + g_u16(ctx, rec + RESREC_STAT3);
        g_w32(ctx, sp + STAT0 + o, s0);
        g_w32(ctx, sp + STAT1 + o, s1);
        g_w32(ctx, sp + STAT2 + o, s2);
        g_w32(ctx, sp + STAT3 + o, s3);
        const s32 choice = (s32)guest_call(ctx, K_RuleMenu_GetPlayerChoice, (u32)id);
        if (choice < 0) continue;
        const u32 info = guest_call(ctx, K_Battle_GetPlayerInfo54, (u32)(s32)(s16)choice);
        if (info == 0) continue;
        if ((s32)(s8)g_u8(ctx, info + PLAYERINFO_RECORD_FLAG) != 0) continue;
        const u32 ts = self + (t << 4);
        g_w32(ctx, ts + BRES_RATING_REC, 1);
        g_w32(ctx, ts + BRES_RATING_NUMBER, 0);
        if (g_u32(ctx, self + BRES_SLOT_TABLE) != 0)
            g_w32(ctx, ts + BRES_RATING_NUMBER, guest_call(ctx, K_Table_GetSlotAc, g_u32(ctx, self + BRES_SLOT_TABLE), (u32)choice));
        const s32 n = g_s32(ctx, sp + COUNT + o);
        g_w32(ctx, sp + COUNT + o, (u32)(n + 1));
        if (n >= 2) continue;
        const u32 pc = guest_call(ctx, K_PlayerBattleCtx_GetIfNotInBattle, (u32)choice);
        if (pc == 0) continue;
        const s32 now = (s32)guest_call(ctx, K_Status_GetRatingDisplay, pc);
        const s32 old = (s32)guest_call(ctx, K_Team_GetOldRating, g_u32(ctx, self + BRES_SLOT_TABLE), (u32)choice);
        if (now > old) g_w32(ctx, ts + BRES_RATING_TREND + 4 * (u32)n, 0);
        else if (now < old) g_w32(ctx, ts + BRES_RATING_TREND + 4 * (u32)n, 1);
    }
    guest_call(ctx, K_Team_GetPlayTimeMinSec, sp + STK_MINUTES, sp + STK_SECONDS);
    guest_call(ctx, PSO3_sprintf, self + TEAM_PLAYTIME_STR, FMT_PLAYTIME, g_u32(ctx, sp + STK_MINUTES), g_u32(ctx, sp + STK_SECONDS));
    guest_call(ctx, PSO3_sprintf, self + TEAM_POINTS_STR, FMT_UNSIGNED_DECIMAL, (u32)g_s16(ctx, BATTLE_POINTS_HALF));
    for (u32 k = 0; k < 2; k++) {
        const u32 col = self + RESULT_NAME_PLAYER_STRIDE * k;
        guest_call(ctx, K_Number_ToDigitWords, g_u32(ctx, self + BRES_RATING_NUMBER + 0x10 * k), col + BRES_RATING_DIGITS, 4, 5);
        guest_call(ctx, PSO3_sprintf, col + BRES_STAT0_STR, FMT_UNSIGNED_DECIMAL, g_u32(ctx, sp + STAT0 + 4 * k));
        guest_call(ctx, PSO3_sprintf, col + BRES_STAT1_STR, FMT_UNSIGNED_DECIMAL, g_u32(ctx, sp + STAT1 + 4 * k));
        guest_call(ctx, PSO3_sprintf, col + BRES_STAT2_STR, FMT_UNSIGNED_DECIMAL, g_u32(ctx, sp + STAT2 + 4 * k));
        guest_call(ctx, PSO3_sprintf, col + BRES_STAT3_STR, FMT_UNSIGNED_DECIMAL, g_u32(ctx, sp + STAT3 + 4 * k));
    }
    port_frame_leave(ctx, FRAME);
}

/* =====================================================================================
 *  PSO3_TCCGetCardCtrl_State4_TradeOffer (0x802C23F4, 142 instructions)
 *  (this): state 4 of the get-card controller - the "trade offer" notice.
 *  On entering the state: when the player's team (+0x168) is 0, the local battle-slot byte
 *  (0x804EE538 is the format; its first byte must be non-zero) or the local player's battle context
 *  is missing -> state 5.  Otherwise the notice text sprintf(buf, fmt, name) is built in a frame buffer,
 *  a CardTrade object (0x34 bytes) is created into +0x188 and the text is shown (non-English: reset +
 *  add line; English: AddLine_Thunk2).  Every frame (non-English with window r13-0x4190 open): the
 *  window scrolls with the controller's +0x24 value (+-0x19 offset) through Object_AddFloat98 / Alt.
 *  After 0x3C frames (+0x48) with the controller's bit 2 set: the trade object is marked for delete,
 *  the window is closed, state 5 and sound 0x51901.  Draws windows / plays a sound (host-side).
 * ===================================================================================== */
void port_TCCGetCardCtrl_State4_TradeOffer(CPUState* ctx) {
    enum { FRAME = 0x1C0 };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    const u32 fmt = FMT_TRADE_OFFER;
    if (guest_call(ctx, K_MenuSeqBase_IsStateJustChanged, self) != 0) {
        if (guest_call(ctx, K_Team_GetPlayerTeam, g_u32(ctx, self + CTRL_TEAM)) == 0) {
            guest_call(ctx, K_MenuSeqBase_SetState, self, 5);
            port_frame_leave(ctx, FRAME);
            return;
        }
        if ((s32)(s8)g_u8(ctx, fmt) == 0) {
            guest_call(ctx, K_MenuSeqBase_SetState, self, 5);
            port_frame_leave(ctx, FRAME);
            return;
        }
        const u32 local = guest_call(ctx, K_Battle_GetLocalPlayerIndex);
        const u32 pc = guest_call(ctx, K_PlayerBattleCtx_GetIfNotInBattle, (u32)(s32)(s16)local);
        if (pc == 0) {
            guest_call(ctx, K_MenuSeqBase_SetState, self, 5);
            port_frame_leave(ctx, FRAME);
            return;
        }
        const u32 name = guest_call(ctx, K_PlayerBattleCtx_GetName, pc);
        guest_call(ctx, PSO3_sprintf, sp + STK_TRADE_TEXT, fmt, name);
        u32 obj = guest_call(ctx, PSO3_Heap_Alloc, 0x34);
        if (obj != 0) obj = guest_call(ctx, PSO3_CardTrade_SaveResult, obj, self, 0, 5);
        g_w32(ctx, self + CTRL_TRADE_OBJ, obj);
        if (g_s32(ctx, G_GAME_FONT_SINGLE_BYTE_OK) != 0)
            guest_call(ctx, PSO3_TWindow_ResetAndAddLine_Thunk, sp + STK_TRADE_TEXT, 2);
        else
            guest_call(ctx, PSO3_TWindow_AddLine_Thunk2, 0x80480D10u, 0x80421308u, sp + STK_TRADE_TEXT, 2);
    }
    if (g_s32(ctx, G_GAME_FONT_SINGLE_BYTE_OK) != 0 && g_u32(ctx, G_SCROLLBAR_WINDOW_8057DD90) != 0) {
        const u32 ctrl = guest_call(ctx, PSO3_TCCGetCardCtrl_Get_164, self);
        s32 v = (s32)guest_call(ctx, PSO3_Object_Get24, ctrl);
        if (v < 0) {
            const u32 win = g_u32(ctx, G_SCROLLBAR_WINDOW_8057DD90);
            v += TRADE_SCROLL_BIAS;
            if (win != 0) {
                const f64 f0 = int_to_single(ctx, sp + STK_TRADE_I2F, v, BIAS_DOUBLE_TRADE);
                const f64 f2 = R2F(-0x366C);
                set_both(ctx, 1, (f64)(f32)(f2 * f0));
                guest_call(ctx, PSO3_Object_AddFloat98, win);
            }
        }
        if (v > 0) {
            const u32 win = g_u32(ctx, G_SCROLLBAR_WINDOW_8057DD90);
            if (win != 0) {
                const f64 f0 = int_to_single(ctx, sp + STK_TRADE_I2F, v - TRADE_SCROLL_BIAS, BIAS_DOUBLE_TRADE);
                const f64 f2 = R2F(-0x366C);
                set_both(ctx, 1, (f64)(f32)(f2 * f0));
                guest_call(ctx, PSO3_Object_AddFloat98Alt, win);
            }
        }
    }
    if (g_s32(ctx, self + CTRL_FRAMES) > TRADE_OFFER_FRAMES) {
        const u32 ctrl = guest_call(ctx, PSO3_TCCGetCardCtrl_Get_164, self);
        if (guest_call(ctx, PSO3_Object_GetBit2_28, ctrl) != 0) {
            const u32 obj = g_u32(ctx, self + CTRL_TRADE_OBJ);
            if (obj != 0) {
                guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, obj);
                g_w32(ctx, self + CTRL_TRADE_OBJ, 0);
            }
            if (g_s32(ctx, G_GAME_FONT_SINGLE_BYTE_OK) != 0) guest_call(ctx, PSO3_Window_Close_Thunk9);
            else guest_call(ctx, PSO3_UI_CloseWindow4194);
            guest_call(ctx, K_MenuSeqBase_SetState, self, 5);
            guest_call(ctx, PSO3_SE_Play, SE_TRADE_DONE, 0, 0, 0);
        }
    }
    port_frame_leave(ctx, FRAME);
}

/* =====================================================================================
 *  PSO3_TCardEntryMenu_StateMainMenu (0x8028EEBC, 174 instructions)
 *  (this): the card-entry menu's main state.  First frame of the state: hides the object at +0x64,
 *  closes the windows +0x74 / +0x78 / +0x6C / +0x70, the global windows, re-opens the rule window and
 *  calls the vtable slot 0xA (+0x28 of the table at +0x18).  Then, with the menu widget r13-0x4268
 *  (none -> the "local player FF" entry packet is sent): the selection (half at widget +0x7C) and
 *  CheckStartable decide whether the start-block reason is shown (selection 8) or the +0x90 window is
 *  closed.  Pad button 8 selects 8 and confirms the widget.  A confirmed widget acts on its selection:
 *  1/2/4/5 -> deck selection (when its table entry exists; else the widget is refreshed), 7 ->
 *  state 0xD, 8 -> card battle: entry action (0, 0xE, 0xB) after setting the widget bits 0x80/0x40,
 *  otherwise state 0x11.  Not confirmed: the entry action (3, 0xA, -1) when the widget's bit 1 is
 *  set, no battle flag 4404 and the local index matches.  Sends packets / reads the pad (host-side).
 * ===================================================================================== */
void port_TCardEntryMenu_StateMainMenu(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (guest_call(ctx, K_MenuSeqBase_IsStateJustChanged, self) != 0) {
        if (g_u32(ctx, self + CEM_HIDE_OBJ) != 0) guest_call(ctx, PSO3_UIObj_HideAndSnapPos, g_u32(ctx, self + CEM_HIDE_OBJ));
        static const u32 wins[4] = { CEM_DECK_WIN, CEM_OPP_WIN, 0x6C, 0x70 };
        for (int i = 0; i < 4; i++) {
            const u32 w = g_u32(ctx, self + wins[i]);
            if (w != 0) {
                guest_call(ctx, K_Window_Close, w);
                g_w32(ctx, self + wins[i], 0);
            }
        }
        guest_call(ctx, PSO3_UI_CloseWindow4194);
        guest_call(ctx, PSO3_Object_DeleteWrap_Thunk);
        guest_call(ctx, PSO3_TWindow_OpenWithSE_Thunk2);
        guest_call(ctx, g_u32(ctx, g_u32(ctx, self + OBJ_VTABLE) + VTABLE_SLOT_10), self);
    }
    const u32 widget = guest_call(ctx, PSO3_Global_Get4268);
    if (widget == 0) {
        guest_call(ctx, PSO3_TCCEntryCounter_SendLocalPlayerFF);
        return;
    }
    const s32 sel = (s32)guest_call(ctx, PSO3_Object_GetSignedHalf7c, widget);
    const u32 startable = guest_call(ctx, PSO3_BattlePrep_CheckStartable);
    if (sel == 8) {
        if (g_s32(ctx, G_GAME_FONT_SINGLE_BYTE_OK) == 0)
            guest_call(ctx, PSO3_TCardEntryMenu_ShowStartBlockReason, self, G_CARDENTRY_MAIN_WINDOW_RECT_A, G_CARDENTRY_START_REASON_POS_A, startable);  /* ShowStartBlockReason */
        else
            guest_call(ctx, PSO3_TCardEntryMenu_ShowStartBlockReason, self, G_CARDENTRY_MAIN_WINDOW_RECT_B, G_CARDENTRY_START_REASON_POS_B, startable);
    } else if (g_u32(ctx, self + ENTRY_BLOCK_WIN) != 0) {
        guest_call(ctx, K_Window_Close, g_u32(ctx, self + ENTRY_BLOCK_WIN));
        g_w32(ctx, self + ENTRY_BLOCK_WIN, 0);
    }
    const u32 padIdx = guest_call(ctx, PSO3_Global_Return0, self);
    if (guest_call(ctx, K_Pad_IsPressed, PAD_BASE + padIdx * PAD_STRIDE + PAD_STATE, 8) != 0) {
        guest_call(ctx, PSO3_Object_SetField7c, widget, 8);
        guest_call(ctx, PSO3_TWindowMenuStringLayout_OnConfirm, widget);
        return;
    }
    if (guest_call(ctx, PSO3_TWindowMenuStringLayout_IsConfirmed, widget) != 0) {
        const s32 act = (s32)guest_call(ctx, PSO3_Object_GetSignedHalf7c, widget);
        if (act == 1 || act == 2 || act == 4 || act == 5) {
            const u32 entry = guest_call(ctx, PSO3_Table_GetEntry10c, g_u32(ctx, G_RULEWIN_SLOT_TABLE + (u32)act * 4));
            if (entry == 0) {
                guest_call(ctx, PSO3_Widget_SetByte18AndRefresh_Thunk2, widget);
            } else {
                g_w32(ctx, self + ENTRY_DECK_ACT, (u32)act);
                guest_call(ctx, PSO3_TCardEntryMenu_SendDeckSelection, self, 0, 0, 0, 0);
            }
        } else if (act == 7) {
            guest_call(ctx, K_MenuSeqBase_SetState, self, 0xD);
        } else if (act == 8) {
            if (guest_call(ctx, K_Scene_IsCardBattle) != 0) {
                guest_call(ctx, PSO3_Object_Set74Bit80, widget);
                guest_call(ctx, PSO3_Object_Set74Bit40, widget);
                guest_call(ctx, PSO3_TCardEntryMenu_SendEntryAction, self, 0, 0xE, 0xB);
            } else {
                guest_call(ctx, K_MenuSeqBase_SetState, self, 0x11);
            }
        }
    } else if (guest_call(ctx, PSO3_Object_Get74Bit1, widget) != 0) {
        if (guest_call(ctx, PSO3_Battle_IsFlag4404Set) == 0 &&
            guest_call(ctx, PSO3_Battle_IsLocalIdxEq5BAC) != 0)
            guest_call(ctx, PSO3_TCardEntryMenu_SendEntryAction, self, 3, 0xA, 0xFFFFFFFFu);
    }
}
