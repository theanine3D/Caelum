/* rp1c.c - readable ports of PAL-specific UI / menu helpers (0x80114E48 .. 0x801BC788).
 *
 * These functions differ between the PAL, USA and Japan discs, so the release builder needs them as readable
 * ports of the PAL code:
 *   0x80114E48 PSO3_MemCard_ReadSystemFileData_Thunk     0x80160108 PSO3_WEntry_SetCardNameAndCount
 *   0x801601AC PSO3_WEntry_SetCardNameOwned              0x801719A0 PSO3_TWindowOptionCtrl_CreateResetConfirm
 *   0x8017C4F0 PSO3_TWindow_BattleHudPage1_Open          0x801A6E34 PSO3_TAdEnter_BuildAndReopen
 *   0x801A6EA8 PSO3_TAdEnter_ReopenWithTradeResultC      0x801A6F10 PSO3_TAdEnter_ReopenWithTradeResultB
 *   0x801A6F78 PSO3_TAdTimeSetGC_RemountAndSetState      0x801AB928 PSO3_TAdVIConfigGC_ApplyVideoMode
 *   0x801ABA04 PSO3_TAdVIConfigGC_OnFinishYes_ApplyVideoMode
 *   0x801B9A88 PSO3_TAdTrialModemChkGC_Ctor              0x801BC788 PSO3_TWinIconWidget_DrawWinIcon
 *
 * Every callee goes through guest_call in the original order with the original arguments; registers the
 * original passes through untouched (a callee result that is the next callee's r3, the f1 a GX call returns)
 * stay in ctx because guest_call only sets the arguments it is given. The callee-saved registers the
 * original keeps its values in (r29..r31, f31) hold the same values while the callees run - the callees
 * spill them into their frames - and are put back on return. r3 and f1 are left as the original leaves them.
 */
#include "port.h"

/* ---- callees ---- */
static const u32 FN_MemCard_ReadSystemFileData = PSO3_MemCard_ReadSystemFileData;
static const u32 FN_CardRec_GetName            = PSO3_TCShopTradeSequence_CardRec_GetName;  /* (card record) -> name string for the language */
static const u32 FN_WEntry_SetOwnedStr         = PSO3_WEntry_SetOwnedStr;  /* (entry, str, old, ownflag, copy) -> new str */
static const u32 FN_StrBuf_Reset               = PSO3_StrBuf_Reset;
static const u32 FN_StrBuf_AppendInt           = PSO3_StrBuf_AppendInt;
static const u32 FN_StrBuf_Append              = PSO3_StrBuf_Append;
static const u32 FN_StrBuf_GetBase             = PSO3_StrBuf_GetBase;
static const u32 FN_TWindowMessageYesNo_Create = PSO3_TWindowMessageYesNo_Create;
static const u32 FN_UiLayout_GetWidgetPos      = PSO3_UiLayout_GetWidgetPos;
static const u32 FN_Text_GetString             = PSO3_Text_GetString_8008DBDC;  /* (collection, id) -> string */
static const u32 FN_Popup_CreateYesNo0         = PSO3_Popup_CreateYesNo0;
static const u32 FN_TWindowSub_SetMenuCursor   = PSO3_TWindowSub_SetMenuCursor;
static const u32 FN_WinEntries_BuildFromDesc   = PSO3_WinEntries_BuildFromDesc;
static const u32 FN_BattleField_GetStatePtr    = PSO3_BattleField_GetStatePtr;
static const u32 FN_TWindowBase_GetEntry       = PSO3_TWindowBase_GetEntry;
static const u32 FN_Object_CheckByte1Zero      = PSO3_Object_CheckByte1Zero;
static const u32 FN_Text_GetGroup2             = PSO3_Text_GetGroup2;  /* (id) -> string of text collection 2 */
static const u32 FN_WEntry_SetText             = PSO3_WEntry_SetText;
static const u32 FN_CardTrade_EnsureSaveResult = PSO3_CardTrade_EnsureSaveResult;
static const u32 FN_strcpy                     = SDK_strcpy;
static const u32 FN_strcat                     = SDK_strcat;
static const u32 FN_TAdEnter_ReopenSubWindow   = PSO3_TAdEnter_ReopenSubWindow;
static const u32 FN_TWindowBase_GetFlag2       = PSO3_TWindowBase_GetFlag2;
static const u32 FN_Window_GetCurrentEntry     = PSO3_Window_GetCurrentEntry;
static const u32 FN_MemCard_Remount            = PSO3_MemCard_Remount;
static const u32 FN_TAdTimeSetGC_ResetCache    = PSO3_TAdTimeSetGC_ResetCache;
static const u32 FN_TAdTimeSetGC_SetState      = PSO3_TAdTimeSetGC_SetState;
static const u32 FN_SDK_8031D14C               = 0x8031D14Cu;  /* unnamed OS/VI mode setter, called with 1 */
static const u32 FN_GXGetYScaleFactor          = SDK_GXGetYScaleFactor;
static const u32 FN_GXSetDispCopyYScale        = SDK_GXSetDispCopyYScale;
static const u32 FN_Object_SetGlobalRatio      = PSO3_Object_SetGlobalRatio;
static const u32 FN_VIConfigure                = SDK_VIConfigure;
static const u32 FN_VIFlush                    = SDK_VIFlush;
static const u32 FN_VIWaitForRetrace           = SDK_VIWaitForRetrace;
static const u32 FN_TAdVIConfigGC_ApplyVideoMode = PSO3_TAdVIConfigGC_ApplyVideoMode;
static const u32 FN_TAdVIConfigGC_RequestDone  = PSO3_TAdVIConfigGC_RequestDone;
static const u32 FN_TAdWarningBaseGC_Ctor      = PSO3_TAdWarningBaseGC_Ctor;
static const u32 FN_TWinIconWidget_GetFlag4    = PSO3_TWinIconWidget_GetFlag4;
static const u32 FN_WinIcon_DrawSprite         = PSO3_WinIcon_DrawSprite;
static const u32 FN_UI_SetPending4F98          = PSO3_UI_SetPending4F98_801599CC;
static const u32 FN_Font_DrawText              = PSO3_Font_DrawText_8015961C;  /* (pos vec2*, str, colour, mode; f1, f2 scale) */
static const u32 FN_TWinIconWidget_FormatValueText = PSO3_TWinIconWidget_FormatValueText;
static const u32 FN_Font_MeasureWidth          = PSO3_Font_MeasureWidth_800A239C;
static const u32 FN_TWinIconWidget_GetLabelText = PSO3_TWinIconWidget_GetLabelText;
static const u32 FN_Vec2_Copy                  = PSO3_Vec2_Copy_8002AE98;

/* ---- small helpers ---- */
static void rp1c_setf(CPUState* ctx, u32 r, f64 v) { ctx->fpr[r] = v; ctx->ps1[r] = v; }   /* lfs / fadds result */
static f64 rp1c_lfs(CPUState* ctx, u32 a) { return (f64)g_f32(ctx, a); }
static f64 rp1c_lfd(CPUState* ctx, u32 a) {
    union { u64 u; f64 d; } x;
    x.u = ((u64)g_u32(ctx, a) << 32) | g_u32(ctx, a + 4);
    return x.d;
}
static void rp1c_stfs(CPUState* ctx, u32 a, f64 v) { union { f32 f; u32 u; } x; x.f = (f32)v; g_w32(ctx, a, x.u); }
static f64 rp1c_fadds(f64 a, f64 b) { return (f64)(f32)(a + b); }
static f64 rp1c_fsubs(f64 a, f64 b) { return (f64)(f32)(a - b); }
static f64 rp1c_fdivs(f64 a, f64 b) { return (f64)(f32)(a / b); }

/* the int-to-float idiom: the bias words 0x43300000:lo at `at` (stack leftovers others read), the double
 * read back minus the bias constant at `bias`, rounded to single (fsubs) */
static f64 rp1c_int_to_float(CPUState* ctx, u32 at, u32 lo, u32 bias) {
    g_w32(ctx, at + 4, lo);
    g_w32(ctx, at, 0x43300000u);
    return rp1c_fsubs(rp1c_lfd(ctx, at), rp1c_lfd(ctx, bias));
}

/* =====================================================================================================
 * 0x80114E48 PSO3_MemCard_ReadSystemFileData_Thunk (8 instructions)
 * A plain forwarder: reads the system file of the memory card (MemCard_ReadSystemFileData takes no
 * arguments) and returns its result in r3.
 * ===================================================================================================== */
void port_MemCard_ReadSystemFileData_Thunk(CPUState* ctx) {
    guest_call(ctx, FN_MemCard_ReadSystemFileData);
}

/* ---- the window entry record (WEntry) fields the two card-name setters write ---- */
enum {
    WENTRY_FLAGS   = 0x02,   /* u16: bit 0x01 / 0x04 / 0x40 = entry shown / text set / layout dirty */
    WENTRY_SCALE   = 0x0C,   /* f32: text scale */
    WENTRY_VALUE   = 0x1C,   /* u32: caller value (card id / count tag) */
    WENTRY_TEXT1   = 0x24,   /* char*: first text (card name) */
    WENTRY_TEXT2   = 0x28,   /* char*: second text (count / ownership) */
    WENTRY_COLOR1  = 0x34,   /* u32: colour of text 1, -1 = default */
    WENTRY_COLOR2  = 0x38,   /* u32: colour of text 2, -1 = default */
};
static const u32 K_WEntryCardScale = G_QOPC_R2 - 0x5E74u;  /* r2-0x5E74 f32 -36.0: the card-name entry scale */
static const u32 K_OwnedLabels     = G_OWNED_LABELS;            /* char*[4]: ownership labels by state */

/* the common head of both setters: scale, then text 1 = the card's name (not owned by the entry) */
static void rp1c_set_card_name(CPUState* ctx, u32 entry, u32 card) {
    rp1c_stfs(ctx, entry + WENTRY_SCALE, rp1c_lfs(ctx, K_WEntryCardScale));
    const u32 name = guest_call(ctx, FN_CardRec_GetName, card);
    g_w32(ctx, entry + WENTRY_TEXT1,
          guest_call(ctx, FN_WEntry_SetOwnedStr, entry, name, g_u32(ctx, entry + WENTRY_TEXT1), 0u, 0u));
}
/* the common tail: default colours, the caller value, mark the entry shown / text set / dirty */
static void rp1c_finish_card_entry(CPUState* ctx, u32 entry, u32 value) {
    g_w32(ctx, entry + WENTRY_COLOR1, 0xFFFFFFFFu);
    g_w32(ctx, entry + WENTRY_COLOR2, 0xFFFFFFFFu);
    g_w32(ctx, entry + WENTRY_VALUE, value);
    g_w16(ctx, entry + WENTRY_FLAGS, g_u16(ctx, entry + WENTRY_FLAGS) | 0x45u);
}

/* =====================================================================================================
 * 0x80160108 PSO3_WEntry_SetCardNameAndCount (41 instructions)
 * Fills a list entry with a card's name and a count: text 1 = the name, text 2 = the count printed into
 * the shared string buffer (copied, owned by the entry: own flag 0x10).
 *   r3 entry, r4 card record, r5 count, r6 value for +0x1C.  Returns r3 = the new text-2 pointer.
 * ===================================================================================================== */
void port_WEntry_SetCardNameAndCount(CPUState* ctx) {
    const u32 entry = ctx->gpr[3], card = ctx->gpr[4], count = ctx->gpr[5], value = ctx->gpr[6];
    const u32 s29 = ctx->gpr[29], s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    ctx->gpr[29] = entry; ctx->gpr[30] = count; ctx->gpr[31] = value;

    rp1c_set_card_name(ctx, entry, card);
    guest_call(ctx, FN_StrBuf_Reset);
    guest_call(ctx, FN_StrBuf_AppendInt, count);
    const u32 text = guest_call(ctx, FN_StrBuf_GetBase);
    g_w32(ctx, entry + WENTRY_TEXT2,
          guest_call(ctx, FN_WEntry_SetOwnedStr, entry, text, g_u32(ctx, entry + WENTRY_TEXT2), 0x10u, 1u));
    rp1c_finish_card_entry(ctx, entry, value);

    ctx->gpr[29] = s29; ctx->gpr[30] = s30; ctx->gpr[31] = s31;
}

/* =====================================================================================================
 * 0x801601AC PSO3_WEntry_SetCardNameOwned (44 instructions)
 * Like SetCardNameAndCount, but text 2 is one of four fixed ownership labels (state 0..3, not copied);
 * any other state leaves text 2 alone.
 *   r3 entry, r4 card record, r5 state (signed), r6 value for +0x1C.  Returns r3 = the last SetOwnedStr result.
 * ===================================================================================================== */
void port_WEntry_SetCardNameOwned(CPUState* ctx) {
    const u32 entry = ctx->gpr[3], card = ctx->gpr[4], value = ctx->gpr[6];
    const s32 state = (s32)ctx->gpr[5];
    const u32 s29 = ctx->gpr[29], s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    ctx->gpr[29] = entry; ctx->gpr[30] = (u32)state; ctx->gpr[31] = value;

    rp1c_set_card_name(ctx, entry, card);
    if (state >= 0 && state < 4) {
        const u32 label = g_u32(ctx, K_OwnedLabels + 4u * (u32)state);
        g_w32(ctx, entry + WENTRY_TEXT2,
              guest_call(ctx, FN_WEntry_SetOwnedStr, entry, label, g_u32(ctx, entry + WENTRY_TEXT2), 0u, 0u));
    }
    rp1c_finish_card_entry(ctx, entry, value);

    ctx->gpr[29] = s29; ctx->gpr[30] = s30; ctx->gpr[31] = s31;
}

/* =====================================================================================================
 * 0x801719A0 PSO3_TWindowOptionCtrl_CreateResetConfirm (30 instructions)
 * Opens the options menu's "reset settings?" yes/no message window: creates it (style 6), places it at
 * a layout widget's position with text (collection 7, id), and puts the cursor on entry 1 ("No").
 *   r3 parent, r4 text id, r5 layout widget index.  Returns r3 = the new window.
 * ===================================================================================================== */
static const u32 K_ResetConfirmScale = G_QOPC_R2 - 0x5B88u;  /* r2-0x5B88 f32 470.0: popup text scale */

void port_TWindowOptionCtrl_CreateResetConfirm(CPUState* ctx) {
    const u32 parent = ctx->gpr[3], text_id = ctx->gpr[4], widget = ctx->gpr[5];
    const u32 s29 = ctx->gpr[29], s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    ctx->gpr[29] = text_id; ctx->gpr[30] = widget;

    const u32 win = guest_call(ctx, FN_TWindowMessageYesNo_Create, parent, 6u);
    ctx->gpr[30] = win;
    const u32 pos = guest_call(ctx, FN_UiLayout_GetWidgetPos, widget);
    ctx->gpr[31] = pos;
    const u32 text = guest_call(ctx, FN_Text_GetString, 7u, text_id);
    rp1c_setf(ctx, 1, rp1c_lfs(ctx, K_ResetConfirmScale));
    guest_call(ctx, FN_Popup_CreateYesNo0, win, text, pos);
    guest_call(ctx, FN_TWindowSub_SetMenuCursor, win, 1u);

    ctx->gpr[3] = win;
    ctx->gpr[29] = s29; ctx->gpr[30] = s30; ctx->gpr[31] = s31;
}

/* =====================================================================================================
 * 0x8017C4F0 PSO3_TWindow_BattleHudPage1_Open (118 instructions)
 * Builds page 1 of the battle-info window: clamps the page counter (+0x60) to 7, builds the entry list from
 * the page's descriptor table, then fills the entries: rule labels (text collection 2, 0x1DC..0x1E1; entry 0
 * shows 0x1DC when the battle field's byte 1 is zero, else 0x1DD) and, when a battle field state exists, its
 * three name strings (+0x04, +0x4C at 0x40 chars; +0x6C).
 *   r3 window.  Returns r3 = the last SetText result. Frame 0x20 (int-to-float bias words at +8).
 * ===================================================================================================== */
enum {
    BHUD_ENTRY_COUNT = 0x20,   /* s16: number of entries for BuildFromDesc */
    BHUD_ENTRIES     = 0x24,   /* the entry list built from the descriptor table */
    BHUD_PAGE        = 0x60,   /* s32: page / line counter, clamped to 7 */
    BHUD_STK_BIAS    = 8,      /* stack: int-to-float bias words */
};
static const u32 K_BhudPageMax  = G_QOPC_R2 - 0x5970u;  /* r2-0x5970 f32 7.5: the clamp threshold (page > 7.5 -> 7) */
static const u32 K_IntBias      = G_INT_BIAS;            /* f64 4503601774854144.0 (signed int bias) */
static const u32 K_BhudDescs    = G_BHUD_DESCS;            /* the page's entry descriptor table */

static void rp1c_bhud_label(CPUState* ctx, u32 win, u32 idx, u32 text_id) {
    const u32 entry = guest_call(ctx, FN_TWindowBase_GetEntry, win, idx);
    ctx->gpr[30] = entry;
    const u32 text = guest_call(ctx, FN_Text_GetGroup2, text_id);
    guest_call(ctx, FN_WEntry_SetText, entry, text, 0u);
}

void port_TWindow_BattleHudPage1_Open(CPUState* ctx) {
    const u32 win = ctx->gpr[3];
    const u32 s29 = ctx->gpr[29], s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = win;

    const f64 page = rp1c_int_to_float(ctx, sp + BHUD_STK_BIAS, g_u32(ctx, win + BHUD_PAGE) ^ 0x80000000u, K_IntBias);
    rp1c_setf(ctx, 1, page);
    if (page > rp1c_lfs(ctx, K_BhudPageMax)) g_w32(ctx, win + BHUD_PAGE, 7u);

    guest_call(ctx, FN_WinEntries_BuildFromDesc, win + BHUD_ENTRIES, K_BhudDescs,
               (u32)g_s16(ctx, win + BHUD_ENTRY_COUNT));
    const u32 field = guest_call(ctx, FN_BattleField_GetStatePtr);
    ctx->gpr[29] = field;

    const u32 entry0 = guest_call(ctx, FN_TWindowBase_GetEntry, win, 0u);
    ctx->gpr[30] = entry0;
    const u32 id0 = guest_call(ctx, FN_Object_CheckByte1Zero, field) != 0 ? 0x1DCu : 0x1DDu;
    guest_call(ctx, FN_WEntry_SetText, entry0, guest_call(ctx, FN_Text_GetGroup2, id0), 0u);

    rp1c_bhud_label(ctx, win, 1u, 0x1DEu);
    if (field != 0) guest_call(ctx, FN_WEntry_SetText, guest_call(ctx, FN_TWindowBase_GetEntry, win, 3u), field + 0x04u, 0x40u);
    rp1c_bhud_label(ctx, win, 4u, 0x1DFu);
    if (field != 0) guest_call(ctx, FN_WEntry_SetText, guest_call(ctx, FN_TWindowBase_GetEntry, win, 6u), field + 0x4Cu, 0x40u);
    rp1c_bhud_label(ctx, win, 7u, 0x1E0u);
    if (field != 0) guest_call(ctx, FN_WEntry_SetText, guest_call(ctx, FN_TWindowBase_GetEntry, win, 9u), field + 0x6Cu, 0u);

    /* the last label: the original keeps this entry in r31 instead of r30 */
    const u32 entry10 = guest_call(ctx, FN_TWindowBase_GetEntry, win, 0xAu);
    ctx->gpr[31] = entry10;
    guest_call(ctx, FN_WEntry_SetText, entry10, guest_call(ctx, FN_Text_GetGroup2, 0x1E1u), 0u);

    port_frame_leave(ctx, 0x20);
    ctx->gpr[29] = s29; ctx->gpr[30] = s30; ctx->gpr[31] = s31;
}

/* =====================================================================================================
 * The card-trade counter's sub-window (TAdEnter): rebuild the message text at +0x6C and reopen the
 * sub-window with it (menu text = collection 0x14 id 0x16, style -2).
 * ===================================================================================================== */
enum { TADENTER_MSG = 0x6C };   /* char[]: the message text buffer */

static void rp1c_tadenter_reopen(CPUState* ctx, u32 self, u32 msg_id, int add_suffix) {
    const u32 s31 = ctx->gpr[31];
    ctx->gpr[31] = self;
    guest_call(ctx, FN_CardTrade_EnsureSaveResult, self);
    guest_call(ctx, FN_strcpy, self + TADENTER_MSG, guest_call(ctx, FN_Text_GetString, 0x14u, msg_id));
    if (add_suffix) guest_call(ctx, FN_strcat, self + TADENTER_MSG, G_U32_0A000000);
    const u32 menu = guest_call(ctx, FN_Text_GetString, 0x14u, 0x16u);
    guest_call(ctx, FN_TAdEnter_ReopenSubWindow, self, self + TADENTER_MSG, 0xFFFFFFFEu, menu, 0u);
    ctx->gpr[31] = s31;
}

/* 0x801A6E34 PSO3_TAdEnter_BuildAndReopen (29 instructions): message = text 0x14/1 followed by the short
 * string at r2-0x50E8.  r3 self.  Returns r3 = ReopenSubWindow's result. */
void port_TAdEnter_BuildAndReopen(CPUState* ctx) { rp1c_tadenter_reopen(ctx, ctx->gpr[3], 1u, 1); }

/* 0x801A6EA8 PSO3_TAdEnter_ReopenWithTradeResultC (26 instructions): message = text 0x14/0x26.
 * r3 self.  Returns r3 = ReopenSubWindow's result. */
void port_TAdEnter_ReopenWithTradeResultC(CPUState* ctx) { rp1c_tadenter_reopen(ctx, ctx->gpr[3], 0x26u, 0); }

/* 0x801A6F10 PSO3_TAdEnter_ReopenWithTradeResultB (26 instructions): message = text 0x14/0x27.
 * r3 self.  Returns r3 = ReopenSubWindow's result. */
void port_TAdEnter_ReopenWithTradeResultB(CPUState* ctx) { rp1c_tadenter_reopen(ctx, ctx->gpr[3], 0x27u, 0); }

/* =====================================================================================================
 * 0x801A6F78 PSO3_TAdTimeSetGC_RemountAndSetState (26 instructions)
 * The time-set screen: when its window (+0x58) exists and has flag 2 set, remount memory-card slot 0,
 * reset the cached values and go back to state 0.
 *   r3 self.  Returns r3 = 0 (no window / flag clear) or SetState's result.
 * ===================================================================================================== */
enum { TADTIMESET_WINDOW = 0x58 };

void port_TAdTimeSetGC_RemountAndSetState(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 s31 = ctx->gpr[31];
    ctx->gpr[31] = self;
    const u32 win = g_u32(ctx, self + TADTIMESET_WINDOW);
    ctx->gpr[3] = win;
    if (win != 0 && guest_call(ctx, FN_TWindowBase_GetFlag2, win) != 0) {
        guest_call(ctx, FN_Window_GetCurrentEntry, g_u32(ctx, self + TADTIMESET_WINDOW));   /* result unused */
        guest_call(ctx, FN_MemCard_Remount, 0u);
        guest_call(ctx, FN_TAdTimeSetGC_ResetCache, self);
        guest_call(ctx, FN_TAdTimeSetGC_SetState, self, 0u);
    }
    ctx->gpr[31] = s31;
}

/* =====================================================================================================
 * 0x801AB928 PSO3_TAdVIConfigGC_ApplyVideoMode (23 instructions)
 * Switches the video mode to the PAL60 / chosen render mode record at 0x8048D050: sets the OS mode flag,
 * stores the render mode pointer (r13-0x31EC), sets the display-copy Y scale for its EFB / XFB heights,
 * sets the object frame ratio to 30, configures and flushes VI and waits two retraces.
 *   No arguments.  Returns r3 = VIWaitForRetrace's result.
 * HOST SIDE: writes the GX FIFO (GXSetDispCopyYScale) and VI registers, waits for retraces.
 * ===================================================================================================== */
static const u32 G_RenderMode      = G_NJ_SCREEN;   /* GXRenderModeObj*: the current render mode */
static const u32 K_VIConfigRenderMode = G_GX_RMODE_EURGB60;     /* GXRenderModeObj: the mode this screen applies */
enum { RMODE_EFB_HEIGHT = 0x06, RMODE_XFB_HEIGHT = 0x08 };   /* u16 fields of GXRenderModeObj */

void port_TAdVIConfigGC_ApplyVideoMode(CPUState* ctx) {
    guest_call(ctx, FN_SDK_8031D14C, 1u);
    g_w32(ctx, G_RenderMode, K_VIConfigRenderMode);
    guest_call(ctx, FN_GXGetYScaleFactor, g_u16(ctx, K_VIConfigRenderMode + RMODE_EFB_HEIGHT),
               g_u16(ctx, K_VIConfigRenderMode + RMODE_XFB_HEIGHT));
    guest_call(ctx, FN_GXSetDispCopyYScale);              /* f1 = the scale GXGetYScaleFactor returned */
    guest_call(ctx, FN_Object_SetGlobalRatio, 0x1Eu);
    guest_call(ctx, FN_VIConfigure, g_u32(ctx, G_RenderMode));
    guest_call(ctx, FN_VIFlush);
    guest_call(ctx, FN_VIWaitForRetrace);
    guest_call(ctx, FN_VIWaitForRetrace);
}

/* =====================================================================================================
 * 0x801ABA04 PSO3_TAdVIConfigGC_OnFinishYes_ApplyVideoMode (13 instructions)
 * "Yes" on the video-mode screen: apply the mode, then mark the screen done.
 *   r3 self.  Returns r3 = RequestDone's leftover r3 (self).
 * HOST SIDE: through ApplyVideoMode (GX FIFO, VI registers, retrace waits).
 * ===================================================================================================== */
void port_TAdVIConfigGC_OnFinishYes_ApplyVideoMode(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 s31 = ctx->gpr[31];
    ctx->gpr[31] = self;
    guest_call(ctx, FN_TAdVIConfigGC_ApplyVideoMode);     /* takes no arguments (sets its own r3) */
    guest_call(ctx, FN_TAdVIConfigGC_RequestDone, self);
    ctx->gpr[31] = s31;
}

/* =====================================================================================================
 * 0x801B9A88 PSO3_TAdTrialModemChkGC_Ctor (17 instructions)
 * Constructs the trial-edition modem-check warning task: the warning base, then its own type name
 * (+0x18) and vtable (+0, from r13-0x7298).
 *   r3 self.  Returns r3 = self.
 * ===================================================================================================== */
static const u32 K_TrialModemChkName = VTABLE_TAdTrialModemChkGC;      /* the task type name string */
static const u32 G_TrialModemChkVtbl = SMALL_DATA_BELOW(0x7298); /* the class vtable pointer */
enum { TOBJ_VTABLE = 0x00, TOBJ_NAME = 0x18 };

void port_TAdTrialModemChkGC_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 s31 = ctx->gpr[31];
    ctx->gpr[31] = self;
    guest_call(ctx, FN_TAdWarningBaseGC_Ctor, self);
    g_w32(ctx, self + TOBJ_NAME, K_TrialModemChkName);
    g_w32(ctx, self + TOBJ_VTABLE, g_u32(ctx, G_TrialModemChkVtbl));
    ctx->gpr[3] = self;
    ctx->gpr[31] = s31;
}

/* =====================================================================================================
 * 0x801BC788 PSO3_TWinIconWidget_DrawWinIcon (226 instructions)
 * Draws one icon widget of a window: when the widget is visible (flag 4) and its row lies inside the
 * window's clip range, draws the icon sprite, then (by kind +0x20) the label text and, for kind 1, the
 * right-aligned value and the item label; then the optional "a <sep> b" pair (+0x27/+0x28, unless
 * +0x28 = -1) and always the "c / d" pair (+0x25/+0x26) right-aligned at the current pen position.
 *   r3 widget, r4 window (draw context).  Returns nothing meaningful (r3 / f1 = DrawText's leftovers,
 *   or GetFlag4's 0 / the row bottom on the early exits). Frame 0x40 (f31 spilled at +0x30/+0x38).
 * HOST SIDE: draws (sprites, text).
 * ===================================================================================================== */
enum {
    WICON_FLAGS    = 0x02,   /* u16: bit 0x20 = no value text */
    WICON_X        = 0x0C,   /* f32: x offset in the window */
    WICON_Y        = 0x10,   /* f32: y offset */
    WICON_H        = 0x18,   /* f32: row height */
    WICON_KIND     = 0x20,   /* s8: 0 = label, 1 = label + value + item label */
    WICON_SPRITE   = 0x21,   /* u8: sprite id */
    WICON_LABEL_ID = 0x22,   /* s8: item label id (text 0x13C + id) */
    WICON_C        = 0x25,   /* s8: the "c / d" pair */
    WICON_D        = 0x26,
    WICON_A        = 0x27,   /* s8: the "a <sep> b" pair, b = -1 hides it */
    WICON_B        = 0x28,
    WICON_VALUE    = 0x2C,   /* s32: the value FormatValueText prints */
    WICON_TEXT     = 0x30,   /* char*: the label text */
};
enum {   /* stack slots of the 0x40 frame */
    WICON_STK_PAIR = 0x08,   /* vec2: pen copy for the "a / b" pair */
    WICON_STK_VPOS = 0x10,   /* vec2: value text position */
    WICON_STK_POS  = 0x18,   /* vec2: the pen */
    WICON_STK_BIAS = 0x20,   /* int-to-float bias words */
    WICON_STK_F31  = 0x30,   /* saved f31 */
    WICON_STK_PS1  = 0x3C,   /* f31 paired-single word */
};
enum {
    WWIN_X       = 0x10,     /* f32: window content x */
    WWIN_Y       = 0x14,     /* f32: window content y */
    WWIN_STATE   = 0x30,     /* s32: < 0 = not drawable */
    WWIN_SCALE   = 0x38,     /* f32: zoom */
    WWIN_CLIP_T  = 0x40,     /* f32: clip top */
    WWIN_CLIP_B  = 0x48,     /* f32: clip bottom */
};
static const u32 G_SepInit     = SMALL_DATA_BELOW(0x4B14);   /* s8: the separator pointer below is set */
static const u32 G_SepStr      = SMALL_DATA_BELOW(0x4B18);   /* char*: the pair separator string (r2-0x4E78) */
static const u32 K_UIntBias    = G_UINT_BIAS;        /* f64 4503599627370496.0 (unsigned int bias) */

/* the body, between the frame set-up and the f31 / r30 / r31 restore; `sp` = the 0x40 frame */
/* constant-pool floats of the icon widget layout (offsets below r2) */
#define WICON_K_SPRITE_ZOOM_BASE CONST_POOL_BELOW(0x4E70)   /* f32 0.1495: added to the window zoom for the sprite scale (also the initial f1) */
#define WICON_K_SPRITE_NUMERATOR CONST_POOL_BELOW(0x4E74)   /* f32 -1.0: sprite scale numerator */
#define WICON_K_SPRITE_ADVANCE CONST_POOL_BELOW(0x4E6C)   /* f32 18.0: pen advance past the icon sprite */
#define WICON_K_TEXT_SCALE_X CONST_POOL_BELOW(0x4E68)   /* f32 100000.0: text scale f1 (effectively unscaled) */
#define WICON_K_TEXT_SCALE_Y CONST_POOL_BELOW(0x4E64)   /* f32 0.0: text scale f2 */
#define WICON_K_ADV1 CONST_POOL_BELOW(0x4E60)   /* f32 210.0: kind 0 pen advance 1 */
#define WICON_K_ADV2 CONST_POOL_BELOW(0x4E5C)   /* f32 108.0: kind 0 pen advance 2 */
#define WICON_K_ADV3 CONST_POOL_BELOW(0x4E58)   /* f32 96.0: kind 0 pen advance 3 */
#define WICON_K_ADV4 CONST_POOL_BELOW(0x4E54)   /* f32 157.0: kind 0 pen advance 4 */
#define WICON_K_PEN_TO_VALUE CONST_POOL_BELOW(0x4E50)   /* f32 283.0: kind 1 pen advance to the value column */
#define WICON_K_PEN_TO_LABEL CONST_POOL_BELOW(0x4E4C)   /* f32 8.0: kind 1 pen advance to the item label */
#define WICON_K_PEN_TO_PAIR CONST_POOL_BELOW(0x4E48)   /* f32 280.0: kind 1 pen advance to the pair column */
#define WICON_K_PEN_BACK CONST_POOL_BELOW(0x4E44)   /* f32 124.0: pen moves back after the "a / b" pair */

static void rp1c_draw_win_icon(CPUState* ctx, u32 self, u32 win, u32 sp) {
    const u32 pos = sp + WICON_STK_POS, vpos = sp + WICON_STK_VPOS, pair = sp + WICON_STK_PAIR, bias = sp + WICON_STK_BIAS;   /* vec2 locals, bias words */

    if (g_s8(ctx, G_SepInit) == 0) {
        g_w32(ctx, G_SepStr, G_U32_2F000000);
        g_w8(ctx, G_SepInit, 1);
    }
    if (guest_call(ctx, FN_TWinIconWidget_GetFlag4, self) == 0) return;

    /* the row's top and bottom in window space; skip rows outside the clip range */
    const f64 top = rp1c_fadds(rp1c_lfs(ctx, win + WWIN_Y), rp1c_lfs(ctx, self + WICON_Y));
    const f64 bottom = rp1c_fadds(rp1c_lfs(ctx, self + WICON_H), top);
    rp1c_setf(ctx, 1, bottom);
    if (bottom < rp1c_lfs(ctx, win + WWIN_CLIP_T)) return;
    if (top > rp1c_lfs(ctx, win + WWIN_CLIP_B)) return;
    if (g_s32(ctx, win + WWIN_STATE) < 0) return;

    /* the icon sprite at (x, top), scaled by K / (K' + zoom) */
    const f64 x = rp1c_fadds(rp1c_lfs(ctx, win + WWIN_X), rp1c_lfs(ctx, self + WICON_X));
    rp1c_setf(ctx, 1, rp1c_lfs(ctx, WICON_K_SPRITE_ZOOM_BASE));
    rp1c_stfs(ctx, pos + 4, top);
    rp1c_stfs(ctx, pos, x);
    const f64 scale = rp1c_fdivs(rp1c_lfs(ctx, WICON_K_SPRITE_NUMERATOR),
                                 rp1c_fadds(rp1c_lfs(ctx, WICON_K_SPRITE_ZOOM_BASE), rp1c_lfs(ctx, win + WWIN_SCALE)));
    rp1c_setf(ctx, 31, scale);
    ctx->fpr[1] = scale;                                    /* fmr: ps1 keeps the previous value */
    guest_call(ctx, FN_WinIcon_DrawSprite, win, pos, g_u8(ctx, self + WICON_SPRITE), 0xFFFFFFFFu);

    rp1c_stfs(ctx, pos, rp1c_fadds(rp1c_lfs(ctx, pos), rp1c_lfs(ctx, WICON_K_SPRITE_ADVANCE)));
    ctx->fpr[1] = scale;                                    /* fmr */
    rp1c_setf(ctx, 2, rp1c_lfs(ctx, WICON_K_TEXT_SCALE_X));
    guest_call(ctx, FN_UI_SetPending4F98, win, 1u, 1u);

    /* text drawn at pen `at` with the common text scale pair (f1 = r2-0x4E68, f2 = r2-0x4E64) */
#define RP1C_DRAW_TEXT(at, str, mode) do {                                   \
        rp1c_setf(ctx, 1, rp1c_lfs(ctx, WICON_K_TEXT_SCALE_X));                    \
        rp1c_setf(ctx, 2, rp1c_lfs(ctx, WICON_K_TEXT_SCALE_Y));                    \
        guest_call(ctx, FN_Font_DrawText, (at), (str), 0xFFFFFFFFu, (mode)); \
    } while (0)
    /* pen x += the constant `off` (the original's lfs f1 / fadds f0 / stfs pair) */
#define RP1C_PEN_ADD(off) do {                                               \
        const f64 pen_ = rp1c_lfs(ctx, pos);                                 \
        rp1c_setf(ctx, 1, pen_);                                             \
        rp1c_stfs(ctx, pos, rp1c_fadds(pen_, rp1c_lfs(ctx, (off))));   \
    } while (0)

    const s32 kind = g_s8(ctx, self + WICON_KIND);
    if (kind == 0) {
        RP1C_DRAW_TEXT(pos, g_u32(ctx, self + WICON_TEXT), 1u);
        /* four advances, each stored (only the last value stays) */
        const f64 p1 = rp1c_fadds(rp1c_lfs(ctx, pos), rp1c_lfs(ctx, WICON_K_ADV1));
        const f64 p2 = rp1c_fadds(p1, rp1c_lfs(ctx, WICON_K_ADV2));
        rp1c_stfs(ctx, pos, p1);
        const f64 p3 = rp1c_fadds(p2, rp1c_lfs(ctx, WICON_K_ADV3));
        rp1c_stfs(ctx, pos, p2);
        const f64 p4 = rp1c_fadds(p3, rp1c_lfs(ctx, WICON_K_ADV4));
        rp1c_stfs(ctx, pos, p3);
        rp1c_stfs(ctx, pos, p4);
        rp1c_setf(ctx, 1, p3);
    } else if (kind == 1) {
        RP1C_DRAW_TEXT(pos, g_u32(ctx, self + WICON_TEXT), 1u);
        RP1C_PEN_ADD(WICON_K_PEN_TO_VALUE);
        if ((g_u16(ctx, self + WICON_FLAGS) & 0x20u) == 0) {
            /* the value, right-aligned to the pen: (pen x - width, row top) */
            const u32 text = guest_call(ctx, FN_TWinIconWidget_FormatValueText, self, g_u32(ctx, self + WICON_VALUE));
            ctx->gpr[30] = text;
            const u32 width = guest_call(ctx, FN_Font_MeasureWidth, text);
            const f64 row_y = rp1c_lfs(ctx, pos + 4);
            const f64 w = rp1c_int_to_float(ctx, bias, width, K_UIntBias);
            rp1c_stfs(ctx, vpos + 4, row_y);
            rp1c_stfs(ctx, vpos, rp1c_fsubs(rp1c_lfs(ctx, pos), w));
            RP1C_DRAW_TEXT(vpos, text, 0u);
        }
        RP1C_PEN_ADD(WICON_K_PEN_TO_LABEL);
        const u32 label = guest_call(ctx, FN_TWinIconWidget_GetLabelText, self, g_u8(ctx, self + WICON_LABEL_ID));
        RP1C_DRAW_TEXT(pos, label, 0u);
        RP1C_PEN_ADD(WICON_K_PEN_TO_PAIR);
    }

    if (g_s8(ctx, self + WICON_B) != -1) {
        /* "a <x> <sep> b <y>" right-aligned to a copy of the pen; then the pen moves back */
        guest_call(ctx, FN_Vec2_Copy, pair, pos);
        guest_call(ctx, FN_StrBuf_Reset);
        guest_call(ctx, FN_StrBuf_AppendInt, (u32)g_s8(ctx, self + WICON_A));
        guest_call(ctx, FN_StrBuf_Append, guest_call(ctx, FN_Text_GetGroup2, 0x1E2u));
        guest_call(ctx, FN_StrBuf_Append, g_u32(ctx, G_SepStr));
        guest_call(ctx, FN_StrBuf_AppendInt, (u32)g_s8(ctx, self + WICON_B));
        guest_call(ctx, FN_StrBuf_Append, guest_call(ctx, FN_Text_GetGroup2, 0x1E3u));
        const u32 width = guest_call(ctx, FN_Font_MeasureWidth, guest_call(ctx, FN_StrBuf_GetBase));
        const f64 w = rp1c_int_to_float(ctx, bias, width, K_UIntBias);
        rp1c_stfs(ctx, pair, rp1c_fsubs(rp1c_lfs(ctx, pair), w));
        const u32 text = guest_call(ctx, FN_StrBuf_GetBase);
        RP1C_DRAW_TEXT(pair, text, 0u);
        const f64 pen = rp1c_lfs(ctx, pos);
        rp1c_setf(ctx, 1, pen);
        rp1c_stfs(ctx, pos, rp1c_fsubs(pen, rp1c_lfs(ctx, WICON_K_PEN_BACK)));
    }

    /* "c <sep> d", right-aligned to the pen */
    guest_call(ctx, FN_StrBuf_Reset);
    guest_call(ctx, FN_StrBuf_AppendInt, (u32)g_s8(ctx, self + WICON_C));
    guest_call(ctx, FN_StrBuf_Append, g_u32(ctx, G_SepStr));
    guest_call(ctx, FN_StrBuf_AppendInt, (u32)g_s8(ctx, self + WICON_D));
    {
        const u32 width = guest_call(ctx, FN_Font_MeasureWidth, guest_call(ctx, FN_StrBuf_GetBase));
        const f64 w = rp1c_int_to_float(ctx, bias, width, K_UIntBias);
        rp1c_stfs(ctx, pos, rp1c_fsubs(rp1c_lfs(ctx, pos), w));
        const u32 text = guest_call(ctx, FN_StrBuf_GetBase);
        RP1C_DRAW_TEXT(pos, text, 0u);
    }
#undef RP1C_DRAW_TEXT
#undef RP1C_PEN_ADD
}

void port_TWinIconWidget_DrawWinIcon(CPUState* ctx) {
    const u32 self = ctx->gpr[3], win = ctx->gpr[4];
    const u32 s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    port_save_fpr(ctx, sp + WICON_STK_F31, 31);
    const f64 s_f31 = ctx->fpr[31];
    ctx->gpr[31] = self; ctx->gpr[30] = win;

    rp1c_draw_win_icon(ctx, self, win, sp);

    /* psq_l f31 (ps1 from the frame's paired-single word) then lfd f31 */
    ctx->ps1[31] = (f64)g_f32(ctx, sp + WICON_STK_PS1);
    ctx->fpr[31] = s_f31;
    port_frame_leave(ctx, 0x40);
    ctx->gpr[30] = s30; ctx->gpr[31] = s31;
}
