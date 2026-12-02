/* rp2b.c - readable ports of region-specific card-battle UI functions (PAL build):
 * the card ruler's partial state update, the card-watch pre-window constructor, and the
 * auction result / auction action menu states.
 *
 * These functions differ between the PAL, USA and Japan discs; these ports follow the PAL code
 * (DolRecomp/pso_output/generated/chunks) instruction for instruction in effect.
 */
#include "port.h"

/* ---- small data (r13) and float constant (r2) addressing ---- */
static const u32 K_memmove                      = SDK_memmove;
static const u32 K_Text_GetGroup2               = PSO3_Text_GetGroup2;
static const u32 K_SE_PlayKeyed                 = PSO3_SE_PlayKeyed_80130424;
static const u32 K_SE_Play                      = PSO3_SE_Play_80130608;
static const u32 K_BGM_PlayFile                 = PSO3_BGM_PlayFile_8013125C;
static const u32 K_Heap_Alloc                   = PSO3_Heap_Alloc_80134514;
static const u32 K_TObject_Ctor                 = PSO3_TObject_Ctor_80134A60;
static const u32 K_Vec2_Copy_Thunk7             = PSO3_Vec2_Copy_Thunk7;
static const u32 K_TWindow_OpenWithSE           = PSO3_TWindow_OpenWithSE;
static const u32 K_TWindowBase_SetPriority      = PSO3_TWindowBase_SetPriorityAndReinsert;
static const u32 K_ShortCut_Call1547d4IfActive  = PSO3_ShortCut_Call1547d4IfActive;
static const u32 K_Vec2_CopyViaThunk7           = PSO3_Vec2_CopyViaThunk7;
static const u32 K_TWindowMessageLog_Create     = PSO3_TWindowMessageLog_Create;
static const u32 K_LayoutElem_SetDrawCb_Thunk8  = PSO3_LayoutElem_SetDrawCallback_Thunk8;
static const u32 K_LayoutElem_SetDrawCb_Thunk7  = PSO3_LayoutElem_SetDrawCallback_Thunk7;
static const u32 K_Ae_SetF30                    = PSO3_Ae_SetF30_8024F298;
static const u32 K_CardObj_SetXY18              = PSO3_CardObj_SetXY18_8024F2E0;
static const u32 K_TAeLayer_Create              = PSO3_TAeLayer_Create;
static const u32 K_AeLayer_GetElement3C         = PSO3_AeLayer_GetElement3C;
static const u32 K_TCCMenuSeqBase_IsStateJustChanged = PSO3_TCCMenuSeqBase_IsStateJustChanged;
static const u32 K_Field20_IsZero               = PSO3_Field20_IsZero;
static const u32 K_UiFade_Start                 = PSO3_UiFade_Start;
static const u32 K_TObj8047f230_Ctor            = PSO3_TObj8047f230_Ctor;   /* the UI fade object */
static const u32 K_TCCMenuSeqBase_SetState      = PSO3_TCCMenuSeqBase_SetState;
static const u32 K_TCardRuler_UpdateDeckFromPacket = PSO3_TCardRuler_UpdateDeckFromPacket;
static const u32 K_Battle_GetStageBgmFile       = PSO3_Battle_GetStageBgmFile;
static const u32 K_AePackage_CreateForLang      = PSO3_AePackage_CreateForLang;
static const u32 K_TCardRuler_UpdateTimerDisplay = PSO3_TCardRuler_UpdateTimerDisplay;
static const u32 K_TCardRuler_RebuildPhaseWidgets = PSO3_TCardRuler_RebuildPhaseWidgets;
static const u32 K_CardBattleObj_Copy           = PSO3_CardBattleObj_Copy;
static const u32 K_CardWatchPreWindow_HideParty = PSO3_TMap_CardWatchPreWindow_HidePartyWindow;
static const u32 K_CardWatchPreWindow_SetFlags  = PSO3_TMap_CardWatchPreWindow_SetWindowFlags;
static const u32 K_PlayerBattleCtx_GetIfNotInBattle = PSO3_PlayerBattleCtx_GetIfNotInBattle;
static const u32 K_PlayerBattleCtx_GetName      = PSO3_PlayerBattleCtx_GetName;
static const u32 K_TWindowTimeServer_Ctor       = PSO3_TWindowTimeServer_Ctor;
static const u32 K_Auction_GetLocalPlayerIndex_Thunk = PSO3_Auction_GetLocalPlayerIndex_Thunk;
static const u32 K_TCCAuctionAct_ComputeBidAmount = PSO3_TCCAuctionAct_ComputeBidAmount;
static const u32 K_PlayerBattleCtx_QueryActive  = PSO3_PlayerBattleCtx_QueryActive;
static const u32 K_TCCAuction_GetLot            = PSO3_TCCAuction_GetLot;
static const u32 K_Object_Get244Bit0            = PSO3_Object_Get244Bit0;
static const u32 K_LayoutElem_SetTextAlt3       = PSO3_LayoutElem_SetTextFromStringAlt3;
static const u32 K_LayoutElem_SetTextAlt2       = PSO3_LayoutElem_SetTextFromStringAlt2;
static const u32 K_LayoutElem_ResetSpriteAnim   = PSO3_LayoutElem_ResetSpriteAnim;
static const u32 K_LayoutElem_SetTextAlt        = PSO3_LayoutElem_SetTextFromStringAlt;
static const u32 K_List_CheckFourAt34           = PSO3_List_CheckFourAt34;
static const u32 K_Video_GetFrameStep           = PSO3_Video_GetFrameStep;   /* f1 = frames per second of the video mode */

/* ---- data ---- */
static const u32 K_IntToFloatBias   = G_INT_TO_FLOAT_BIAS;   /* double 0x4330000080000000: the signed int-to-float bias */
static const u32 K_WatchAePath      = G_WATCH_AE_PATH;   /* the card-watch pre-window's .ae package name */
static const u32 K_WatchSlotIds     = G_WATCH_SLOT_IDS;   /* 28 layout element ids of the watch window's slots (u32 each) */
static const u32 K_WatchVtables     = G_WATCH_VTABLES;   /* class data: +0x00 draw callback arg, +0x20 vec2, +0x28 sub vtable */
static const u32 K_Pad0Record       = G_BATTLE_CARD_TABLE;   /* pad record table (0x50 bytes per pad) */

/* ---- constant pool offsets (r2-relative f32 constants) ---- */
#define POOL_MINUS_ONE        (-0x314C)   /* f32 -1.0 */
#define POOL_WINDOW_PRIORITY  (-0x3140)   /* f32 32200.0: window priority of the pre-window's windows */
#define POOL_TIMESERVER_DX    (-0x313C)   /* f32 8.0: time server window x offset from element 0x4D */
#define POOL_TIMESERVER_DY    (-0x3138)   /* f32 5.0: time server window y offset from element 0x4D */
#define POOL_FADE_SECONDS_RSLT (-0x30B8)  /* f32 0.5: result screen fade length (s) */
#define POOL_ANNOUNCE_SECONDS (-0x30B4)   /* f32 5.0: winner announce time (s) */
#define POOL_REVEAL_SECONDS   (-0x30B0)   /* f32 2.0: bid reveal minimum time (s) */
#define POOL_REPEAT_SECONDS   (-0x30A8)   /* f32 0.33: bid key repeat delay (s) */
#define POOL_FADE_SECONDS_ACT (-0x30A4)   /* f32 0.5: action screen fade length (s) */

/* ---- sound effect ids ---- */
enum {
    SE_AUCTION_BID_STEP    = 0x51435,   /* bid amount changes / blocked */
    SE_AUCTION_BID_OWN     = 0x5145C,   /* bid changed while being the local bidder */
    SE_AUCTION_WON         = 0x5147A,   /* a player won the lot */
    SE_AUCTION_NO_WINNER   = 0x5147B,   /* nobody won the lot */
    SE_AUCTION_REVEAL      = 0x5147C,   /* the bid panels flip */
    SE_AUCTION_TIE         = 0x5147D,   /* a bidder slot reported state 2 */
};

/* lfd of the double at guest address a */
static double rp2b_lfd(CPUState* ctx, u32 a) {
    union { u64 u; double d; } x = { ((u64)g_u32(ctx, a) << 32) | g_u32(ctx, a + 4) };
    return x.d;
}

/* the compiler's int-to-float idiom: writes 0x43300000 / (v ^ 0x80000000) at `at`, reads the
 * double back and subtracts the bias (fsubs, single rounding). Returns f0. */
static double rp2b_int_to_float(CPUState* ctx, u32 at, s32 v) {
    g_w32(ctx, at + 4, (u32)v ^ 0x80000000u);
    g_w32(ctx, at, 0x43300000u);
    return (double)(float)(rp2b_lfd(ctx, at) - rp2b_lfd(ctx, K_IntToFloatBias));
}

/* "frames per second * seconds" truncated to an int: Video_GetFrameStep, then fmuls with the
 * constant at r2+k_off, fctiwz, stfd at `at` (both words stay on the stack). Returns the low word. */
static u32 rp2b_frames_for(CPUState* ctx, s32 k_off, u32 at) {
    guest_call(ctx, K_Video_GetFrameStep);
    double f0 = (double)(float)((double)g_f32(ctx, CONST_POOL(k_off)) * ctx->fpr[1]);
    const double product = f0;
    u64 bits;
    if (ppc_fctiw(ctx, f0, true, &bits)) {
        union { u64 u; double d; } x = { bits };
        f0 = x.d;
    }
    union { double d; u64 u; } s = { f0 };
    g_w32(ctx, at, (u32)(s.u >> 32));
    g_w32(ctx, at + 4, (u32)s.u);
    ctx->fpr[0] = f0;
    ctx->ps1[0] = product;   /* fmuls set both lanes; fctiwz only the first */
    return (u32)s.u;
}

static void rp2b_se(CPUState* ctx, u32 id) {
    guest_call(ctx, K_SE_Play, id, 0, 0, 0);
}

/* ==================================================================================== */

/* TCardRuler (card battle ruler / HUD controller) fields */
enum {
    RULER_SYNC_BYTE   = 0x329,  /* copied from packet byte 1 */
    RULER_SYNC_BLOCK  = 0x32C,  /* 0x20 bytes copied from packet + 4 */
    RULER_PHASE_SLOTS = 0x318,  /* 5 phase widget bytes: 4, 3, 5, 5, 5 */
    RULER_CARD_OBJS   = 0xA68,  /* 64 card battle objects of 0x24 bytes */
};
enum { PKT_CARD_OBJS = 0x4A8 }; /* the packet's 64 card objects (0x24 bytes each) */

/* Layer fields (named in readability round 3). */
enum {
    LAYER_ELEM = 0x1C,   /* layout element embedded in a layer object */
};

/**
 * Applies a partial battle state packet to the card ruler: copies the 0x20-byte block at
 * packet+4 and byte 1, the 64 card battle objects, updates the deck from the packet, resets the
 * five phase widget bytes (4, 3, 5, 5, 5) and rebuilds the phase widgets and timer display.
 * Does nothing when `packet` is null.
 *   r3 = ruler, r4 = packet. Returns nothing (r3 = UpdateTimerDisplay's leftover, or ruler).
 * Original 0x802E8008 PSO3_TCardRuler_PartialStateUpdate, 50 instructions.
 */
void port_TCardRuler_PartialStateUpdate(CPUState* ctx) {
    const u32 ruler = ctx->gpr[3], packet = ctx->gpr[4];
    if (packet == 0) return;

    guest_call(ctx, K_memmove, ruler + RULER_SYNC_BLOCK, packet + 4, 0x20);
    g_w8(ctx, ruler + RULER_SYNC_BYTE, g_u8(ctx, packet + 1));
    for (u32 i = 0; i < 64; i++)
        guest_call(ctx, K_CardBattleObj_Copy, ruler + RULER_CARD_OBJS + i * 0x24, packet + PKT_CARD_OBJS + i * 0x24);
    guest_call(ctx, K_TCardRuler_UpdateDeckFromPacket, ruler, packet);

    g_w8(ctx, ruler + RULER_PHASE_SLOTS + 0, 4);
    g_w8(ctx, ruler + RULER_PHASE_SLOTS + 1, 3);
    for (u32 i = 2; i < 5; i++) g_w8(ctx, ruler + RULER_PHASE_SLOTS + i, 5);

    guest_call(ctx, K_TCardRuler_RebuildPhaseWidgets, ruler);
    guest_call(ctx, K_TCardRuler_UpdateTimerDisplay, ruler);
}

/* ==================================================================================== */

/* TMap_CardWatchPreWindow fields */
enum {
    CWPW_VTABLE      = 0x00,
    CWPW_SUBVTABLE   = 0x18,
    CWPW_STATE       = 0x1C,   /* cleared at the end of construction */
    CWPW_PACKAGE     = 0x20,   /* the .ae package */
    CWPW_LAYER_TITLE = 0x24,   /* layer 0x3A */
    CWPW_LAYER_MAIN  = 0x28,   /* layer 0x37 */
    CWPW_MSGLOG      = 0x2C,   /* TWindowMessageLog */
    CWPW_TIMESERVER  = 0x30,   /* TWindowTimeServer (0x68 bytes) */
    CWPW_SLOTS       = 0x34,   /* 28 slot records of 0x10 bytes; byte 0 cleared */
};
enum { AE_ELEMENT_POS = 0x24 };   /* GetElement3C's out record: +0x24 = pointer to its position (x at +4, y at +8) */

/* stack slots of the Ctor frame (0xF0 bytes) */
enum {
    STK_TS_POS       = 0x08,   /* time server window position (x, y floats) */
    STK_LOG_SIZE     = 0x10,   /* message log size (w, h floats) */
    STK_LOG_POS      = 0x18,   /* message log position (x, y floats) */
    STK_ELEM_TS      = 0x20,   /* GetElement3C out record for element 0x4D */
    STK_ELEM_LOG     = 0x5C,   /* GetElement3C out record for element 0x4C (size at +8, +0xC) */
    STK_ELEM_MAIN    = 0x98,   /* GetElement3C out record for element 0x4F */
};

/* a layer pointer as the layout calls take it: the layer's element at +0x1C, or null */
static u32 rp2b_layer_elem(CPUState* ctx, u32 self, u32 field) {
    const u32 layer = g_u32(ctx, self + field);
    return layer != 0 ? layer + LAYER_ELEM : 0;
}

/* TAeLayer fields (named in readability round 3). */
enum {
    AELAYER_EMBEDDED = 0x1C,   /* embedded layout element of a TAeLayer */
};

/* TWindowTimeServer fields (named in readability round 3). */
enum {
    TSW_SHOW_FRAME = 0x64,   /* word: nonzero draws the frame */
};

/**
 * Constructs the card-watch pre-window (the screen a spectator sees before watching a card
 * battle): base TObject, vtables, the language-specific .ae package and its two layers, the
 * title and slot text callbacks, a message log window and a time server window (both at
 * priority 32200), then hides the party window.
 *   r3 = self (r4 passes through to TObject_Ctor as the parent). Returns self.
 * Original 0x802E9F5C PSO3_TMap_CardWatchPreWindow_Ctor, 172 instructions.
 */
void port_TMap_CardWatchPreWindow_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0xF0);

    guest_call(ctx, K_TObject_Ctor, self);           /* r4 = our own r4, the parent */
    g_w32(ctx, self + CWPW_SUBVTABLE, K_WatchVtables + 0x28);
    g_w32(ctx, self + CWPW_VTABLE, g_u32(ctx, G_TMAP_CARD_WATCH_PRE_WINDOW_VTABLE_PTR));
    for (u32 i = 0; i < 28; i++) g_w8(ctx, self + CWPW_SLOTS + i * 0x10, 0);

    g_w32(ctx, self + CWPW_PACKAGE,
          guest_call(ctx, K_AePackage_CreateForLang, self, K_WatchAePath, 1, g_u32(ctx, G_GAME_FONT_SINGLE_BYTE_OK)));
    g_w32(ctx, self + CWPW_LAYER_TITLE, guest_call(ctx, K_TAeLayer_Create, g_u32(ctx, self + CWPW_PACKAGE), 0x3A, 0));
    g_w32(ctx, self + CWPW_LAYER_MAIN, guest_call(ctx, K_TAeLayer_Create, g_u32(ctx, self + CWPW_PACKAGE), 0x37, 0x10));

    ctx->fpr[1] = ctx->ps1[1] = (double)g_f32(ctx, CONST_POOL(POOL_MINUS_ONE));     /* -1.0 */
    guest_call(ctx, K_Ae_SetF30, g_u32(ctx, self + CWPW_LAYER_MAIN) + AELAYER_EMBEDDED);

    /* the main layer goes to element 0x4F's position */
    guest_call(ctx, K_AeLayer_GetElement3C, g_u32(ctx, self + CWPW_PACKAGE), 0x4F, sp + STK_ELEM_MAIN);
    {
        const u32 pos = g_u32(ctx, sp + STK_ELEM_MAIN + AE_ELEMENT_POS);
        const u32 layer = g_u32(ctx, self + CWPW_LAYER_MAIN);
        ctx->fpr[1] = ctx->ps1[1] = (double)g_f32(ctx, pos + 4);
        ctx->fpr[2] = ctx->ps1[2] = (double)g_f32(ctx, pos + 8);
        guest_call(ctx, K_CardObj_SetXY18, layer + AELAYER_EMBEDDED);
    }

    /* text callbacks */
    {
        const u32 elem = rp2b_layer_elem(ctx, self, CWPW_LAYER_TITLE);
        const u32 text = guest_call(ctx, K_Text_GetGroup2, 0x151);
        guest_call(ctx, K_LayoutElem_SetDrawCb_Thunk7, elem, 0x4B, text);
    }
    guest_call(ctx, K_LayoutElem_SetDrawCb_Thunk7, rp2b_layer_elem(ctx, self, CWPW_LAYER_TITLE), 0x4E, K_WatchVtables);
    {
        const u32 elem = rp2b_layer_elem(ctx, self, CWPW_LAYER_MAIN);
        const u32 text = guest_call(ctx, K_Text_GetGroup2, 0x14D);
        guest_call(ctx, K_LayoutElem_SetDrawCb_Thunk8, elem, 0x24, text);
    }
    {
        const u32 elem = rp2b_layer_elem(ctx, self, CWPW_LAYER_MAIN);
        const u32 text = guest_call(ctx, K_Text_GetGroup2, 0x14E);
        guest_call(ctx, K_LayoutElem_SetDrawCb_Thunk8, elem, 0x25, text);
    }
    for (u32 i = 0; i < 28; i++)
        guest_call(ctx, K_LayoutElem_SetDrawCb_Thunk8, rp2b_layer_elem(ctx, self, CWPW_LAYER_MAIN),
                   g_u32(ctx, K_WatchSlotIds + i * 4), self + CWPW_SLOTS + i * 0x10);

    /* the message log window at element 0x4C: position (sp+0x18) and size (sp+0x10) */
    guest_call(ctx, K_AeLayer_GetElement3C, g_u32(ctx, self + CWPW_PACKAGE), 0x4C, sp + STK_ELEM_LOG);
    {
        const u32 pos = g_u32(ctx, sp + STK_ELEM_LOG + AE_ELEMENT_POS);
        const double w = (double)g_f32(ctx, sp + STK_ELEM_LOG + 8);
        double f2 = (double)g_f32(ctx, pos + 4);
        const double h = (double)g_f32(ctx, sp + STK_ELEM_LOG + 0xC);
        union { float f; u32 u; } x;
        x.f = (float)f2; g_w32(ctx, sp + STK_LOG_POS, x.u);
        const u32 log_arg = g_u32(ctx, G_GAME_HUD_SEAT);
        f2 = (double)g_f32(ctx, pos + 8);
        x.f = (float)f2; g_w32(ctx, sp + STK_LOG_POS + 4, x.u);
        x.f = (float)w;  g_w32(ctx, sp + STK_LOG_SIZE, x.u);
        x.f = (float)h;  g_w32(ctx, sp + STK_LOG_SIZE + 4, x.u);
        ctx->fpr[0] = ctx->ps1[0] = h;
        ctx->fpr[1] = ctx->ps1[1] = w;
        ctx->fpr[2] = ctx->ps1[2] = f2;
        g_w32(ctx, self + CWPW_MSGLOG, guest_call(ctx, K_TWindowMessageLog_Create, sp + STK_LOG_POS, sp + STK_LOG_SIZE, log_arg));
    }
    guest_call(ctx, K_CardWatchPreWindow_SetFlags, g_u32(ctx, self + CWPW_MSGLOG));
    {
        const u32 win = g_u32(ctx, self + CWPW_MSGLOG);
        ctx->fpr[1] = ctx->ps1[1] = (double)g_f32(ctx, CONST_POOL(POOL_WINDOW_PRIORITY));  /* priority 32200 */
        guest_call(ctx, K_TWindowBase_SetPriority, win);
    }
    guest_call(ctx, K_ShortCut_Call1547d4IfActive);
    guest_call(ctx, K_CardWatchPreWindow_HideParty);

    /* the time server window at element 0x4D's position minus (8, 5) */
    guest_call(ctx, K_AeLayer_GetElement3C, g_u32(ctx, self + CWPW_PACKAGE), 0x4D, sp + STK_ELEM_TS);
    {
        const u32 pos = g_u32(ctx, sp + STK_ELEM_TS + AE_ELEMENT_POS);
        union { float f; u32 u; } x;
        const double dx = (double)g_f32(ctx, CONST_POOL(POOL_TIMESERVER_DX));            /* 8.0 */
        const double px = (double)g_f32(ctx, pos + 4);
        const double dy = (double)g_f32(ctx, CONST_POOL(POOL_TIMESERVER_DY));            /* 5.0 */
        const double fx = (double)(float)(px - dx);
        x.f = (float)fx; g_w32(ctx, sp + STK_TS_POS, x.u);
        const double py = (double)g_f32(ctx, pos + 8);
        const double fy = (double)(float)(py - dy);
        x.f = (float)fy; g_w32(ctx, sp + STK_TS_POS + 4, x.u);
        ctx->fpr[0] = ctx->ps1[0] = fy;
        ctx->fpr[1] = ctx->ps1[1] = py;
        ctx->fpr[2] = ctx->ps1[2] = px;
    }
    {
        u32 obj = guest_call(ctx, K_Heap_Alloc, 0x68);
        if (obj != 0) obj = guest_call(ctx, K_TWindowTimeServer_Ctor, obj);
        g_w32(ctx, self + CWPW_TIMESERVER, obj);
    }
    g_w32(ctx, g_u32(ctx, self + CWPW_TIMESERVER) + TSW_SHOW_FRAME, 0);
    guest_call(ctx, K_Vec2_Copy_Thunk7, g_u32(ctx, self + CWPW_TIMESERVER), sp + STK_TS_POS);
    guest_call(ctx, K_TWindow_OpenWithSE, g_u32(ctx, self + CWPW_TIMESERVER));
    {
        const u32 win = g_u32(ctx, self + CWPW_TIMESERVER);
        ctx->fpr[1] = ctx->ps1[1] = (double)g_f32(ctx, CONST_POOL(POOL_WINDOW_PRIORITY));  /* priority 32200 */
        guest_call(ctx, K_TWindowBase_SetPriority, win);
    }
    guest_call(ctx, K_Vec2_CopyViaThunk7, K_WatchVtables + 0x20);
    g_w32(ctx, self + CWPW_STATE, 0);

    port_frame_leave(ctx, 0xF0);
    ctx->gpr[3] = self;
}

/* ==================================================================================== */

/* the shared "fade out, then go to state 5" state of the auction menus. `fade_field` is the
 * menu's fade object pointer; `k_off` the r2 offset of the fade length in seconds. */
static void rp2b_auction_fade_out(CPUState* ctx, u32 fade_field, s32 k_off) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);

    if (guest_call(ctx, K_TCCMenuSeqBase_IsStateJustChanged, self) != 0) {
        u32 fade = guest_call(ctx, K_Heap_Alloc, 0x4C);
        if (fade != 0) fade = guest_call(ctx, K_TObj8047f230_Ctor, fade, self);
        g_w32(ctx, self + fade_field, fade);
        if (g_u32(ctx, self + fade_field) == 0) {
            guest_call(ctx, K_TCCMenuSeqBase_SetState, self, 5);
            port_frame_leave(ctx, 0x20);
            return;
        }
        const u32 frames = rp2b_frames_for(ctx, k_off, sp + 8);
        guest_call(ctx, K_UiFade_Start, g_u32(ctx, self + fade_field), 0, frames);
    }
    if (guest_call(ctx, K_Field20_IsZero, g_u32(ctx, self + fade_field)) == 0)
        guest_call(ctx, K_TCCMenuSeqBase_SetState, self, 5);

    port_frame_leave(ctx, 0x20);
}

/* TCCAuctionRslt (auction result screen) fields */
enum {
    AUCRSLT_REVEAL_TIME = 0x48,   /* frames the reveal state has run (s32, read only here) */
    AUCRSLT_LAYOUT      = 0x64,   /* the result layout element */
    AUCRSLT_LOT         = 0x68,   /* current lot index */
    AUCRSLT_TIMER       = 0x6C,   /* frames the announce state has run */
    AUCRSLT_FADE        = 0x70,   /* the fade object */
};

/**
 * Auction result state: fade out over 0.5 s, then go to state 5. On entering the state it
 * creates a UI fade object (0x4C bytes) and starts it; if the allocation fails it goes to
 * state 5 at once. Every frame: when the fade is done (Field20_IsZero == 0) -> state 5.
 *   r3 = auction result menu. Returns nothing.
 * Original 0x802ED7A0 PSO3_TCCAuctionRslt_State_FadeOut, 44 instructions.
 */
void port_TCCAuctionRslt_State_FadeOut(CPUState* ctx) {
    rp2b_auction_fade_out(ctx, AUCRSLT_FADE, POOL_FADE_SECONDS_RSLT);   /* 0.5 s */
}

/**
 * Auction result state: announce the winner of the current lot. On entering the state it asks
 * which players bid on the lot (4 words at sp+8): a bidder state of 2 plays the tie sound; a
 * winner (>= 0) not in battle has its name shown and plays the win sound, else the "no winner"
 * text and sound; then the layout's sprite animation restarts and the timer is cleared.
 * Every frame the timer counts up; after 5 s the lot index advances: state 3 for the next lot,
 * or state 4 and the stage BGM when there is none.
 *   r3 = auction result menu. Returns nothing (r3/f1 leftovers as the original).
 * Original 0x802ED8B4 PSO3_TCCAuctionRslt_State_AnnounceWinner, 103 instructions.
 */
void port_TCCAuctionRslt_State_AnnounceWinner(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x30);
    const u32 bidders = sp + 8;   /* 4 words filled by QueryActive */

    if (guest_call(ctx, K_TCCMenuSeqBase_IsStateJustChanged, self) != 0) {
        const s32 winner = (s32)guest_call(ctx, K_PlayerBattleCtx_QueryActive, g_u32(ctx, self + AUCRSLT_LOT), bidders);
        ctx->gpr[4] = bidders;                       /* addi r4,r1,8 (left in r4) */
        for (u32 i = 0; i < 4; i++) {
            if (g_s32(ctx, bidders + i * 4) == 2) {
                rp2b_se(ctx, SE_AUCTION_TIE);
                break;
            }
        }
        if (winner >= 0 && guest_call(ctx, K_PlayerBattleCtx_GetIfNotInBattle, (u32)winner) != 0) {
            const u32 name = guest_call(ctx, K_PlayerBattleCtx_GetName);   /* r3 = the player context */
            guest_call(ctx, K_LayoutElem_SetTextAlt2, g_u32(ctx, self + AUCRSLT_LAYOUT), name);
            rp2b_se(ctx, SE_AUCTION_WON);
        } else {
            guest_call(ctx, K_LayoutElem_SetTextAlt3, g_u32(ctx, self + AUCRSLT_LAYOUT));
            rp2b_se(ctx, SE_AUCTION_NO_WINNER);
        }
        guest_call(ctx, K_LayoutElem_ResetSpriteAnim, g_u32(ctx, self + AUCRSLT_LAYOUT), bidders);
        g_w32(ctx, self + AUCRSLT_TIMER, 0);
    }

    guest_call(ctx, K_Video_GetFrameStep);
    const s32 timer = g_s32(ctx, self + AUCRSLT_TIMER);
    const double limit = (double)(float)((double)g_f32(ctx, CONST_POOL(POOL_ANNOUNCE_SECONDS)) * ctx->fpr[1]);   /* 5 s in frames */
    ctx->fpr[1] = ctx->ps1[1] = limit;
    const double elapsed = rp2b_int_to_float(ctx, sp + 0x18, timer);
    g_w32(ctx, self + AUCRSLT_TIMER, (u32)(timer + 1));
    ctx->gpr[3] = (u32)timer ^ 0x80000000u;          /* xoris leftover */

    if (elapsed > limit) {
        const u32 lot = g_u32(ctx, self + AUCRSLT_LOT) + 1;
        g_w32(ctx, self + AUCRSLT_LOT, lot);
        if (guest_call(ctx, K_TCCAuction_GetLot, lot) != 0) {
            guest_call(ctx, K_TCCMenuSeqBase_SetState, self, 3);
        } else {
            guest_call(ctx, K_TCCMenuSeqBase_SetState, self, 4);
            guest_call(ctx, K_Battle_GetStageBgmFile);
            guest_call(ctx, K_BGM_PlayFile);                 /* r3 = the BGM file */
        }
    }
    port_frame_leave(ctx, 0x30);
}

/**
 * Auction result state: reveal the bids. On entering the state the layout's bid panels start
 * flipping; while a panel flips (List_CheckFourAt34 != 0) the reveal sound plays (keyed to the
 * menu). Once the state has run longer than 2 s and no panel is flipping -> state 2.
 *   r3 = auction result menu. Returns nothing (r3/f1 leftovers as the original).
 * Original 0x802EDA50 PSO3_TCCAuctionRslt_State_Reveal, 47 instructions.
 */
void port_TCCAuctionRslt_State_Reveal(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);

    if (guest_call(ctx, K_TCCMenuSeqBase_IsStateJustChanged, self) != 0)
        guest_call(ctx, K_LayoutElem_SetTextAlt, g_u32(ctx, self + AUCRSLT_LAYOUT));
    if (guest_call(ctx, K_List_CheckFourAt34, g_u32(ctx, self + AUCRSLT_LAYOUT)) != 0)
        guest_call(ctx, K_SE_PlayKeyed, SE_AUCTION_REVEAL, self, 0, 0, 0);

    guest_call(ctx, K_Video_GetFrameStep);
    const s32 time = g_s32(ctx, self + AUCRSLT_REVEAL_TIME);
    const double limit = (double)(float)((double)g_f32(ctx, CONST_POOL(POOL_REVEAL_SECONDS)) * ctx->fpr[1]);   /* 2 s in frames */
    ctx->fpr[2] = ctx->ps1[2] = limit;
    const double elapsed = rp2b_int_to_float(ctx, sp + 8, time);
    ctx->fpr[1] = rp2b_lfd(ctx, K_IntToFloatBias);   /* lfd f1 (ps1 untouched) */
    ctx->gpr[3] = (u32)time ^ 0x80000000u;           /* xoris leftover */

    if (elapsed > limit && guest_call(ctx, K_List_CheckFourAt34, g_u32(ctx, self + AUCRSLT_LAYOUT)) == 0)
        guest_call(ctx, K_TCCMenuSeqBase_SetState, self, 2);

    port_frame_leave(ctx, 0x20);
}

/* ==================================================================================== */

/* TCCAuctionAct (auction bidding screen) fields */
enum {
    AUCACT_STATE       = 0x34,   /* menu state; bidding input runs in state 3 */
    AUCACT_PANEL       = 0x68,   /* the bid panel object */
    AUCACT_REPEAT_UP   = 0xA0,   /* frames until the next "raise" repeat */
    AUCACT_REPEAT_DOWN = 0xA4,   /* frames until the next "lower" repeat */
    AUCACT_FADE        = 0xA8,   /* the fade object */
};
/* function-local statics of UpdateBidInput (small data) */
static const u32 K_BidPrevInput      = G_BID_PREV_INPUT;   /* r13-0x3BC8: last frame's pad input (s32) */
static const u32 K_BidPrevInputInit  = G_BID_PREV_INPUT_INIT;   /* r13-0x3BC4: its static-init guard (s8) */
static const u32 K_BidBlocked        = G_BID_BLOCKED;   /* r13-0x3BC0: 1 = the step sound already played (latch) */
static const u32 K_BidBlockedInit    = G_BID_BLOCKED_INIT;   /* r13-0x3BBC: its static-init guard (s8) */
enum { PAD_BID_INPUT = 0x3A };   /* s16 at pad 0's record + 0x3A: the up/down input the bid follows (sign = direction) */

/**
 * Auction bidding: the pad's up/down input raises or lowers the local bid, with key repeat.
 * Only while the bid panel exists, is not busy (Get244Bit0 == 0) and the menu is in state 3.
 * An input (s16 at pad record 0 + 0x3A, sign = direction) is acted on when the repeat timer of
 * its direction has run out (both timers count down every frame). ComputeBidAmount(self, -1 up /
 * +1 down) gives the change: 0 = cannot change -> the step sound, unless it already beeped and
 * the direction did not flip; otherwise if Auction_GetLocalPlayerIndex_Thunk(self, change) != 0
 * the own-bid sound plays and the beep latch clears, else as for 0. The direction's repeat timer
 * is then reloaded with 0.33 s in frames. The input is remembered for the direction-flip test.
 *   r3 = auction action menu. Returns nothing (r3 leftovers as the original).
 * Original 0x802EDF6C PSO3_TCCAuctionAct_UpdateBidInput, 137 instructions.
 * Reads the guest pad record (written by the pad code each frame), plays sounds.
 */
static void rp2b_update_bid_input(CPUState* ctx, u32 self, u32 sp) {
    const u32 panel = g_u32(ctx, self + AUCACT_PANEL);
    ctx->gpr[3] = panel;
    if (panel == 0) return;
    if (guest_call(ctx, K_Object_Get244Bit0, panel) != 0) return;
    if (g_s32(ctx, self + AUCACT_STATE) != 3) return;

    if (g_s8(ctx, K_BidPrevInputInit) == 0) {
        g_w32(ctx, K_BidPrevInput, 0);
        g_w8(ctx, K_BidPrevInputInit, 1);
    }
    if (g_s8(ctx, K_BidBlockedInit) == 0) {
        g_w32(ctx, K_BidBlocked, 0);
        g_w8(ctx, K_BidBlockedInit, 1);
    }

    {
        const s32 input = g_s16(ctx, K_Pad0Record + PAD_BID_INPUT);
        ctx->gpr[3] = K_Pad0Record;
        if (input != 0) {
            const s32 prev = g_s32(ctx, K_BidPrevInput);
            const int flipped = (prev >= 0 && input < 0) || (prev <= 0 && input > 0);

            const s32 up = g_s32(ctx, self + AUCACT_REPEAT_UP);
            if (up > 0) g_w32(ctx, self + AUCACT_REPEAT_UP, (u32)(up - 1));
            const s32 down = g_s32(ctx, self + AUCACT_REPEAT_DOWN);
            if (down > 0) g_w32(ctx, self + AUCACT_REPEAT_DOWN, (u32)(down - 1));
            ctx->gpr[3] = (u32)down;

            /* still repeating in this direction: nothing this frame (the input is not remembered) */
            if (input > 0 && g_s32(ctx, self + AUCACT_REPEAT_UP) > 0) return;
            if (input < 0 && g_s32(ctx, self + AUCACT_REPEAT_DOWN) > 0) return;

            const u32 change = guest_call(ctx, K_TCCAuctionAct_ComputeBidAmount, self, input < 0 ? 1u : (u32)-1);
            if (change != 0 && guest_call(ctx, K_Auction_GetLocalPlayerIndex_Thunk, self, change) != 0) {
                g_w32(ctx, K_BidBlocked, 0);
                rp2b_se(ctx, SE_AUCTION_BID_OWN);
            } else {
                if (g_s32(ctx, K_BidBlocked) == 0 || flipped) rp2b_se(ctx, SE_AUCTION_BID_STEP);
                g_w32(ctx, K_BidBlocked, 1);
            }

            const u32 frames = rp2b_frames_for(ctx, POOL_REPEAT_SECONDS, sp + 8);   /* 0.33 s */
            g_w32(ctx, self + (input > 0 ? AUCACT_REPEAT_UP : AUCACT_REPEAT_DOWN), frames);
        }
        g_w32(ctx, K_BidPrevInput, (u32)input);
    }
}

/* 0x802EDF6C PSO3_TCCAuctionAct_UpdateBidInput: the frame (0x20, fctiwz scratch at sp+8) around the body above */
void port_TCCAuctionAct_UpdateBidInput(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    rp2b_update_bid_input(ctx, self, sp);
    port_frame_leave(ctx, 0x20);
}

/**
 * Auction action state 4: fade out over 0.5 s, then go to state 5 (same as the result
 * screen's fade-out state, with the fade object at +0xA8).
 *   r3 = auction action menu. Returns nothing.
 * Original 0x802EE190 PSO3_TCCAuctionAct_State4_FadeOut, 44 instructions.
 */
void port_TCCAuctionAct_State4_FadeOut(CPUState* ctx) {
    rp2b_auction_fade_out(ctx, AUCACT_FADE, POOL_FADE_SECONDS_ACT);    /* 0.5 s */
}
