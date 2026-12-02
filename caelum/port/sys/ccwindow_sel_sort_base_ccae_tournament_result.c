/* rp2d.c - readable ports of region-specific UI functions (PAL code): the sort / scroll menus of the
 * card-selection windows, the frame-step timer text, the tournament-result object's ctor / dtor, a card-id
 * test and the card text-line window. These functions differ between the PAL, USA and Japan discs, so
 * the release builder ships them as readable ports of the PAL behaviour. */
#include "port.h"
#include "layout.h"
#include "leafops.h"

/* ---- callees ---- */
static const u32 K_memset                        = SDK_memset;
static const u32 K_Text_GetString                = PSO3_Text_GetString_8008DBDC;   /* (collection, id) -> string */
static const u32 K_OperatorNew                   = PSO3_OperatorNew_800A5494;
static const u32 K_OperatorDelete                = PSO3_OperatorDelete_800A546C;
static const u32 K_Heap_Free                     = PSO3_Heap_Free;
static const u32 K_TObject_Dtor                  = PSO3_TObject_Dtor;
static const u32 K_TObject_Ctor                  = PSO3_TObject_Ctor_80134A60;
static const u32 K_TWindowMenu_SetCursorClamped  = PSO3_TWindowMenu_SetCursorClamped;
static const u32 K_TWindow_LayoutEntriesScroll   = PSO3_TWindow_LayoutEntriesScroll;
static const u32 K_TWindow_SetScrollTop          = PSO3_TWindow_SetScrollTop;   /* (menu, f1 = scroll top) */
static const u32 K_TWindow_AddItem               = PSO3_TWindow_AddItem;   /* (menu, text, style, value) */
static const u32 K_TWindowMenu_Create            = PSO3_TWindowMenu_Create;   /* (rect, item count, parent) */
static const u32 K_TWindowMenu_CreateWithScroll  = PSO3_TWindowMenu_CreateWithScroll;   /* (rect, 3, title, parent) */
static const u32 K_TWindow_ResetLines            = PSO3_TWindow_ResetLines;
static const u32 K_TWindow_AddLine               = PSO3_TWindow_AddLine;   /* (window, text, style) */
static const u32 K_CardTable_GetRecordById       = PSO3_CardTable_GetRecordById_8023D5C8;
static const u32 K_TWindowBase_GetEntry_Thunk    = PSO3_TWindowBase_GetEntry_Thunk;
static const u32 K_Object_InitFloats70           = PSO3_Object_InitFloats70;
static const u32 K_TWindowMessageScrollBar_Create = PSO3_TWindowMessageScrollBar_Create;
static const u32 K_SelSort_GetSortKey            = PSO3_TCCWindowSelSortBase_GetSortKey;   /* (this, kind) */
static const u32 K_SelSort_RebuildMenu           = PSO3_TCCWindowSelSortBase_RebuildMenu;   /* (this, menu) */
static const u32 K_Video_GetFrameStep            = PSO3_Video_GetFrameStep;   /* -> f1 */
static const u32 K_snprintf                      = SDK_snprintf;
static const u32 K_strncpy                       = SDK_strncpy;

/* ---- data ---- */
static const u32 K_TextLanguageFlag   = G_GAME_FONT_SINGLE_BYTE_OK;   /* r13-0x5A04: nonzero picks the second layout of a window */
static const u32 K_TObjectListHead    = G_TOBJECT_LIST_HEAD;   /* r13-0x6580: written to a new result object's +0 */
static const u32 K_SortMenuRect0      = G_SORT_MENU_RECT0;   /* sort menu rectangle (flag 0 / flag set) */
static const u32 K_SortMenuRect1      = G_SORT_MENU_RECT1;
static const u32 K_SortOrderTextIds   = G_SORT_ORDER_TEXT_IDS;   /* s32[2]: text id of the "other" / reversed order mark */
static const u32 K_ScrollMenuRect0    = G_SCROLL_MENU_RECT0;
static const u32 K_ScrollMenuRect1    = G_SCROLL_MENU_RECT1;
static const u32 K_FmtNameWithOrder   = G_FMT_NAME_WITH_ORDER;   /* "%s(%s)" */
static const u32 K_IntToFloatMagic    = G_INT_TO_FLOAT_MAGIC;   /* double 0x4330000080000000 */
static const u32 K_TournamentResultVt = VTABLE_TCCAeTournamentResult;   /* TCCAeTournamentResult vtable */
static const u32 K_CardLineFmtNameA   = G_CARD_LINE_FMT_NAME_A;   /* "%s\tC8<sep>%s\tC7\n" (card name at record +4) */
static const u32 K_CardLineFmtNameB   = G_CARD_LINE_FMT_NAME_B;   /* "%s\tC8%s\tC7\n" (card name at record +0xA0) */
static const u32 K_CardScrollRect     = G_CARD_SCROLL_RECT;
static const u32 K_CardScrollParams   = G_CARD_SCROLL_PARAMS;

#define CR1_EQ (1u << 25)   /* crclr cr1eq before a varargs call: no float arguments */
#define ITEM_TEXT_MAX 0x27   /* snprintf limit of a 0x28-byte text buffer (room for the NUL) */
#define INT_TO_FLOAT_HI 0x43300000u   /* high word of the int-to-double trick (2^52 exponent) */
#define SIGN_FLIP 0x80000000u   /* xoris 0x8000: signed int -> biased low word */

/* ---- TCCWindowSelSortBase fields ---- */
enum {
    SELSORT_REVERSED  = 0x28,   /* s32: 0 = the current key is sorted in its second direction */
    SELSORT_KEY_IDS   = 0x44,   /* s32[kind][8]: text ids of the sort keys of each kind, < 0 ends the list */
    SELSORT_PARENT    = 0xA4,   /* parent window */
    SELSORT_KIND      = 0xA8,   /* s32: which key list is active */
    SELSORT_SCROLLTOP = 0xB4,   /* f32: scroll position of the menu */
};

/* stack slots of CreateSortMenu */
enum { STK_ITEM_TEXT = 8 };

static u32 selsort_key_id(CPUState* ctx, u32 self, u32 i) {
    return g_u32(ctx, self + ((g_u32(ctx, self + SELSORT_KIND) << 5) + i * 4 + SELSORT_KEY_IDS));
}

/* PSO3_TCCWindowSelSortBase_CreateSortMenu(this) (original 0x802F8800, 113 ins).
 * Builds the "sort by" menu: counts the active kind's sort keys (up to 8, stopping at the first
 * negative id), creates a menu of that many items (rectangle by the r13-0x5A04 flag), and adds one item
 * per key: the key name alone for kind 0, otherwise "name(mark)" where mark is the order text - the
 * current key shows its direction (+0x28 == 0 picks the second text), the others the first text. Then
 * puts the cursor on the current key, applies the saved scroll top (+0xB4) and lays the entries out.
 * Returns the menu, or 0 when it could not be created. */
void port_TCCWindowSelSortBase_CreateSortMenu(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x50);
    const u32 text = sp + STK_ITEM_TEXT;   /* char[0x27] item text */
    /* step 1: count the active kind's sort keys (the list ends at the first negative id) */
    u32 count = 0;
    for (u32 i = 0; i < 8; i++) {
        if (g_s32(ctx, self + ((g_u32(ctx, self + SELSORT_KIND) << 5) + i * 4 + SELSORT_KEY_IDS)) < 0) break;
        count++;
    }
    /* step 2: create the menu with one item per key */
    const u32 rect = g_u32(ctx, K_TextLanguageFlag) == 0 ? K_SortMenuRect0 : K_SortMenuRect1;
    const u32 menu = guest_call(ctx, K_TWindowMenu_Create, rect, count, g_u32(ctx, self + SELSORT_PARENT));
    if (menu == 0) { port_frame_leave(ctx, 0x50); ctx->gpr[3] = 0; return; }

    /* step 3: the current key (cursor position), then add the items */
    const u32 key = guest_call(ctx, K_SelSort_GetSortKey, self, g_u32(ctx, self + SELSORT_KIND));
    for (u32 i = 0; (s32)i < (s32)count; i++) {
        const u32 current = guest_call(ctx, K_SelSort_GetSortKey, self, g_u32(ctx, self + SELSORT_KIND));
        const u32 name = guest_call(ctx, K_Text_GetString, 0x2F, selsort_key_id(ctx, self, i));
        if (g_u32(ctx, self + SELSORT_KIND) == 0) {
            guest_call(ctx, K_TWindow_AddItem, menu, name, 5, i);
            continue;
        }
        u32 mark;
        if (i != current)
            mark = guest_call(ctx, K_Text_GetString, 0x2F, g_u32(ctx, K_SortOrderTextIds));
        else {
            const u32 second = g_u32(ctx, self + SELSORT_REVERSED) == 0 ? 4u : 0u;
            mark = guest_call(ctx, K_Text_GetString, 0x2F, g_u32(ctx, K_SortOrderTextIds + second));
        }
        ctx->cr &= ~CR1_EQ;
        guest_call(ctx, K_snprintf, text, ITEM_TEXT_MAX, K_FmtNameWithOrder, name, mark);
        guest_call(ctx, K_TWindow_AddItem, menu, text, 5, i);
    }
    /* step 4: cursor on the current key, restore the scroll top, lay the entries out */
    guest_call(ctx, K_TWindowMenu_SetCursorClamped, menu, (u32)(s32)(int16_t)key);
    ctx->fpr[1] = g_f32(ctx, self + SELSORT_SCROLLTOP);
    ctx->ps1[1] = ctx->fpr[1];
    guest_call(ctx, K_TWindow_SetScrollTop, menu);
    guest_call(ctx, K_TWindow_LayoutEntriesScroll, menu);
    port_frame_leave(ctx, 0x50);
    ctx->gpr[3] = menu;
}

/* PSO3_TCCWindowSelSortBase_CreateScrollMenu(this) (original 0x802F8AF8, 42 ins).
 * Creates the scrolling key menu titled text (0x2F, 0x12) with 3 visible rows (rectangle by the
 * r13-0x5A04 flag) under the parent window (+0xA4) and fills it (RebuildMenu). Returns the menu or 0. */
void port_TCCWindowSelSortBase_CreateScrollMenu(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 rect = g_u32(ctx, K_TextLanguageFlag) == 0 ? K_ScrollMenuRect0 : K_ScrollMenuRect1;
    const u32 title = guest_call(ctx, K_Text_GetString, 0x2F, 0x12);
    const u32 menu = guest_call(ctx, K_TWindowMenu_CreateWithScroll, rect, 3, title, g_u32(ctx, self + SELSORT_PARENT));
    if (menu == 0) { ctx->gpr[3] = 0; return; }
    guest_call(ctx, K_SelSort_RebuildMenu, self, menu);
    ctx->gpr[3] = menu;
}

/* PSO3_Text_FormatFrameStepString(this, frames) (original 0x80305DD8, 40 ins).
 * Clears the 0x28-byte text at this+0xA0 and formats frames (negative counts as 0) divided by the
 * video frame step (Video_GetFrameStep, f1) - truncated to an integer - with format text (0x29, 0x15)
 * into it (max 0x27 chars). The int-to-float and fctiwz words stay in the frame as the original leaves
 * them. Returns snprintf's result. */
void port_Text_FormatFrameStepString(CPUState* ctx) {
    enum { TEXT = 0xA0 };   /* 0x28-byte text buffer */
    enum { STK_CVT_HI = 8, STK_CVT_LO = 0xC, STK_FCTIW_HI = 0x10, STK_FCTIW_LO = 0x14 };   /* int<->float conversion words */
    const u32 self = ctx->gpr[3];
    s32 frames = (s32)ctx->gpr[4];
    if (frames < 0) frames = 0;
    const u32 sp = port_frame_enter(ctx, 0x20);
    /* clear the text, fetch the frame step (f1) */
    guest_call(ctx, K_memset, self + TEXT, 0, 0x28);
    guest_call(ctx, K_Video_GetFrameStep);
    const f64 step = ctx->fpr[1];
    const u32 low = (u32)frames ^ SIGN_FLIP;   /* int -> double: biased low word */
    g_w32(ctx, sp + STK_CVT_LO, low);
    g_w32(ctx, sp + STK_CVT_HI, INT_TO_FLOAT_HI);
    const f64 magic = lf_f64(((u64)g_u32(ctx, K_IntToFloatMagic) << 32) | g_u32(ctx, K_IntToFloatMagic + 4));
    f64 value = (f64)(f32)(lf_f64(((u64)INT_TO_FLOAT_HI << 32) | low) - magic);   /* fsubs */
    value = (f64)(f32)(value / step);                                           /* fdivs */
    u64 bits = lf_f64bits(value), converted;
    if (ppc_fctiw(ctx, value, true, &converted)) bits = converted;              /* fctiwz */
    g_w32(ctx, sp + STK_FCTIW_HI, (u32)(bits >> 32));
    g_w32(ctx, sp + STK_FCTIW_LO, (u32)bits);
    ctx->fpr[0] = lf_f64(bits);
    ctx->fpr[2] = magic;
    const u32 seconds = (u32)bits;
    const u32 format = guest_call(ctx, K_Text_GetString, 0x29, 0x15);
    ctx->cr &= ~CR1_EQ;
    guest_call(ctx, K_snprintf, self + TEXT, ITEM_TEXT_MAX, format, seconds);
    port_frame_leave(ctx, 0x20);
}

/* ---- TCCAeTournamentResult fields ---- */
enum {
    TRES_LIST      = 0x00,    /* copied from r13-0x6580 */
    TRES_VTABLE    = 0x18,
    TRES_1C        = 0x1C,
    TRES_20        = 0x20,    /* s32[2] */
    TRES_28        = 0x28,
    TRES_ARG       = 0x2C,    /* the ctor's third argument */
    TRES_30        = 0x30,    /* -1 */
    TRES_34        = 0x34,
    TRES_38        = 0x38,
    TRES_BLOCK3C   = 0x3C,    /* 0x64 bytes cleared */
    TRES_TEXT      = 0xA0,    /* 0x28-byte text */
    TRES_ROWS      = 0xC8,    /* 11 rows of 16 bytes: value, colour, size */
    TRES_178       = 0x178,
    TRES_17C       = 0x17C,
    TRES_180       = 0x180,
};

/* PSO3_TCCAeTournamentResult_Dtor(this, flags) (original 0x8030662C, 22 ins).
 * For a non-null object: restores the class vtable, runs the TObject destructor and frees the object
 * when (s16)flags > 0. Returns this. */
void port_TCCAeTournamentResult_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 flags = ctx->gpr[4];
    if (self != 0) {
        g_w32(ctx, self + TRES_VTABLE, K_TournamentResultVt);
        guest_call(ctx, K_TObject_Dtor, self, 0);
        if ((int16_t)flags > 0) guest_call(ctx, K_Heap_Free, self);
    }
    ctx->gpr[3] = self;
}

/* PSO3_TCCAeTournamentResult_Ctor(this, parent, arg) (original 0x80306684, 69 ins).
 * Runs the TObject constructor (this, parent), sets the class vtable and initialises the fields: +0
 * from r13-0x6580, +0x2C = arg, +0x30 = -1, the other words 0; 11 display rows at +0xC8 (16 bytes:
 * value 0, colour 0xFFFFFFFF - 0xFF333333 for rows 9 and 10 - and size 0x20); clears 0x64 bytes at
 * +0x3C and the 0x28-byte text at +0xA0. Returns this. */
void port_TCCAeTournamentResult_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 parent = ctx->gpr[4];
    const u32 arg = ctx->gpr[5];
    /* base object, vtable, then the scalar fields */
    guest_call(ctx, K_TObject_Ctor, self, parent);
    g_w32(ctx, self + TRES_VTABLE, K_TournamentResultVt);
    g_w32(ctx, self + TRES_LIST, g_u32(ctx, K_TObjectListHead));
    g_w32(ctx, self + TRES_17C, 0);
    g_w32(ctx, self + TRES_180, 0);
    g_w32(ctx, self + TRES_ARG, arg);
    g_w32(ctx, self + TRES_30, 0xFFFFFFFFu);
    g_w32(ctx, self + TRES_34, 0);
    g_w32(ctx, self + TRES_38, 0);
    g_w32(ctx, self + TRES_178, 0);
    g_w32(ctx, self + TRES_1C, 0);
    g_w32(ctx, self + TRES_28, 0);
    for (u32 i = 0; i < 2; i++) g_w32(ctx, self + TRES_20 + i * 4, 0);
    /* the 11 display rows (rows 9 and 10 use the dark colour) */
    for (u32 row = 0; row < 11; row++) {
        const u32 r = self + TRES_ROWS + row * 16;
        g_w32(ctx, r, 0);
        g_w32(ctx, r + 4, (row == 9 || row == 10) ? 0xFF333333u : 0xFFFFFFFFu);
        g_w32(ctx, r + 8, 0x20);
    }
    /* clear the 0x64-byte block and the text */
    guest_call(ctx, K_memset, self + TRES_BLOCK3C, 0, 0x64);
    guest_call(ctx, K_memset, self + TRES_TEXT, 0, 0x28);
    ctx->gpr[3] = self;
}

/* PSO3_IsCardId2beOr2bf(id) (original 0x80306978, 9 ins): 1 when (s16)id is card 0x2BE or 0x2BF,
 * else 0. */
void port_IsCardId2beOr2bf(CPUState* ctx) {
    const s32 id = (int16_t)ctx->gpr[3];
    ctx->gpr[0] = (u32)id;
    ctx->gpr[3] = (id == 0x2BE || id == 0x2BF) ? 1u : 0u;
}

/* CardRecord fields (named in readability round 3). */
enum {
    CARDREC_NAME_ALT = 0xA0,   /* char[] alternate card name (used when the language flag is set) */
};

/* PSO3_TWindow_AddCardTextLine(this) (original 0x8030B890, 126 ins).
 * Builds the card-list message window: counts the positive card ids among the 0x2F1 s16 slots at
 * this+0x88, allocates three buffers (text = count*0x50 + 0x80, two scratch buffers of count*0x50,
 * all zeroed), then - for each of the FIRST `count` slots (quirk: not the counted ones) holding a
 * positive id with a card record - appends the card's name line to the scratch text (snprintf into
 * the second buffer with the r13-0x5A04-selected format and name field, then strncpy back). Formats
 * the whole list with text (0x32, 1) into the text buffer, frees the scratch buffers, creates the
 * scroll-bar message window (stored at +0x66C) and, when it exists, adds the text as a line, resets
 * its lines, scrolls to the last entry and resets its floats; finally frees the text buffer. r3 is
 * left as the original leaves it (last callee result). */
void port_TWindow_AddCardTextLine(CPUState* ctx) {
    enum { CARD_IDS = 0x88, MSG_WINDOW = 0x66C };
    const u32 self = ctx->gpr[3];
    /* step 1: count the positive card ids */
    s32 count = 0;
    for (u32 i = 0; i < 0x2F1; i++)
        if (g_s16(ctx, self + CARD_IDS + i * 2) > 0) count++;
    /* step 2: allocate and zero the text and the two scratch buffers */
    const u32 len = (u32)count * 0x50;
    const u32 total = len + 0x80;
    const u32 text = guest_call(ctx, K_OperatorNew, total);
    guest_call(ctx, K_memset, text, 0, total);
    const u32 list = guest_call(ctx, K_OperatorNew, len);
    const u32 scratch = guest_call(ctx, K_OperatorNew, len);
    guest_call(ctx, K_memset, list, 0, len);
    guest_call(ctx, K_memset, scratch, 0, len);
    /* step 3: append each card's name line */
    const u32 max = len - 1;
    for (s32 i = 0; i < count; i++) {
        const s32 id = g_s16(ctx, self + CARD_IDS + (u32)i * 2);
        if (id <= 0) continue;
        const u32 rec = guest_call(ctx, K_CardTable_GetRecordById, (u32)id);
        if (rec == 0) continue;
        ctx->cr &= ~CR1_EQ;
        if (g_u32(ctx, K_TextLanguageFlag) == 0)
            guest_call(ctx, K_snprintf, scratch, max, K_CardLineFmtNameA, list, rec + 4);
        else
            guest_call(ctx, K_snprintf, scratch, max, K_CardLineFmtNameB, list, rec + CARDREC_NAME_ALT);
        guest_call(ctx, K_strncpy, list, scratch, max);
    }
    /* step 4: format the whole list, free the scratch buffers */
    const u32 format = guest_call(ctx, K_Text_GetString, 0x32, 1);
    ctx->cr &= ~CR1_EQ;
    u32 r3 = guest_call(ctx, K_snprintf, text, total - 1, format, list);
    if (list != 0) r3 = guest_call(ctx, K_OperatorDelete, list);
    if (scratch != 0) r3 = guest_call(ctx, K_OperatorDelete, scratch);
    /* step 5: create the scroll-bar message window and fill it */
    g_w32(ctx, self + MSG_WINDOW, guest_call(ctx, K_TWindowMessageScrollBar_Create, K_CardScrollRect, K_CardScrollParams, 0, 0x1E));
    r3 = g_u32(ctx, self + MSG_WINDOW);
    if (r3 != 0) {
        guest_call(ctx, K_TWindow_AddLine, r3, text, 3);
        guest_call(ctx, K_TWindow_ResetLines, g_u32(ctx, self + MSG_WINDOW));
        guest_call(ctx, K_TWindowBase_GetEntry_Thunk, g_u32(ctx, self + MSG_WINDOW));
        r3 = guest_call(ctx, K_Object_InitFloats70, g_u32(ctx, self + MSG_WINDOW));
    }
    if (text != 0) r3 = guest_call(ctx, K_OperatorDelete, text);
    ctx->gpr[3] = r3;
}
