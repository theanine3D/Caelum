/* p1b.c - draft port of PSO3_CardInfoPanel_Fill (PAL 0x8021F940), the battle card info panel.
 *
 * The panel is a layout element tree (LayoutElem_*): this function only registers texts, numbers and
 * draw callbacks on element ids of it; the actual drawing happens later when the layout is drawn.
 * PAL layout - the element ids / text indices are those of the PAL disc (they differ on USA/Japan).
 */
#include "port.h"

/* ---- callees ---- */
static const u32 K_GetCardRecordForPlayer = PSO3_Battle_GetCardRecordForPlayer_801E97F0;  /* PSO3_Battle_GetCardRecordForPlayer(card id, player) */
static const u32 K_StrTable3c30_Get       = PSO3_StrTable3c30_GetChecked;  /* PSO3_StrTable3c30_GetChecked(card id, line) -> text or 0 */
static const u32 K_strlen                 = SDK_strlen;
static const u32 K_GetIndexedRow          = PSO3_Global_GetIndexedRow;  /* PSO3_Global_GetIndexedRow(row, 1) -> text */
static const u32 K_SetText                = PSO3_LayoutElem_SetTextByIndex_8024EFF0;  /* PSO3_LayoutElem_SetTextByIndex(elem, id, text index) */
static const u32 K_SetPagerCallback       = PSO3_LayoutElem_SetDrawCallback_Thunk12;  /* PSO3_LayoutElem_SetDrawCallback_Thunk12(elem, id, page, pages) */
static const u32 K_SetTextPtr             = PSO3_LayoutElem_SetDrawCallback_Thunk7;  /* PSO3_LayoutElem_SetDrawCallback_Thunk7(elem, id, text) */
static const u32 K_SetNameText            = PSO3_LayoutElem_SetDrawCallback_Thunk4;  /* PSO3_LayoutElem_SetDrawCallback_Thunk4(elem, id, name) */
static const u32 K_SetDrawCallback        = PSO3_LayoutElem_SetDrawCallback_8024EF14;  /* PSO3_LayoutElem_SetDrawCallback(elem, id, fn, arg) */
static const u32 K_SetPacked              = PSO3_LayoutElem_SetPackedDrawCallback;  /* PSO3_LayoutElem_SetPackedDrawCallback(elem, id, kind, value, 0) */
static const u32 K_SetGlyphNumber         = PSO3_LayoutElem_SetGlyphNumber;  /* PSO3_LayoutElem_SetGlyphNumber(elem, id, glyph, value, style) */
static const u32 K_RegisterSlotA          = PSO3_CardDraw_RegisterSlotA;  /* PSO3_CardDraw_RegisterSlotA(elem, id, glyph, value, style) */
static const u32 K_RegisterSlotB          = PSO3_CardDraw_RegisterSlotB_80224B8C;  /* PSO3_CardDraw_RegisterSlotB(elem, id, value) */
static const u32 K_RegisterSlotC          = PSO3_CardDraw_RegisterSlotC;  /* PSO3_CardDraw_RegisterSlotC(elem, id, glyph, value, style) */
static const u32 K_SetDigits              = PSO3_LayoutElem_SetDigits;  /* PSO3_LayoutElem_SetDigits(elem, id, stat text, style) */
static const u32 K_SetGauge               = PSO3_LayoutElem_SetDrawCallback_Thunk14;  /* PSO3_LayoutElem_SetDrawCallback_Thunk14(elem, id, glyph; f1 = fill 0..1) */
static const u32 K_SetKind2               = PSO3_LayoutElem_SetKind2_8024EFA4;  /* PSO3_LayoutElem_SetKind2(elem, id, text index) */
static const u32 K_SetStatIcon            = PSO3_LayoutElem_SetDrawCallback_Thunk11;  /* PSO3_LayoutElem_SetDrawCallback_Thunk11(elem, id, glyph, style) */
static const u32 K_GetMoveCost            = PSO3_CardSlot_GetMoveCost;  /* PSO3_CardSlot_GetMoveCost(slot) */
static const u32 K_ReturnMinus1           = PSO3_Global_ReturnMinus1_8021968C;
static const u32 K_GetPlayerObj           = PSO3_Battle_GetPlayerObj_801EC080;  /* PSO3_Battle_GetPlayerObj(player) */
static const u32 K_IsPlayerParticipating  = PSO3_Battle_IsPlayerParticipating_801EB3B0;  /* PSO3_Battle_IsPlayerParticipating(player obj) */
static const u32 K_IsOutOfOpponents       = PSO3_BattlePlayer_IsOutOfOpponents;  /* PSO3_BattlePlayer_IsOutOfOpponents(player obj) */
static const u32 K_StatPageMode           = PSO3_Object_CallVf13ViaThunk2;  /* PSO3_Object_CallVf13ViaThunk2() -> 0..3 (no arguments) */
static const u32 K_DrawRangeOverlay       = PSO3_Board_DrawRangeOverlay;  /* PSO3_Board_DrawRangeOverlay - draw callback: the card's range grid */

/* ---- data ---- */
static const u32 K_InfoTbl       = G_INFO_TBL;  /* lis -0x7fb9; addi 0x7028: the info panel's id tables */
static const u32 K_FontSingleByte = G_GAME_FONT_SINGLE_BYTE_OK; /* r13-0x5A04 (GAME_FONT_SINGLE_BYTE_OK): 0 = two-byte (Japanese) names */
static const u32 K_MagicS32      = G_GAME_MAGIC_S32_Q;  /* f64 0x4330000080000000, the int-to-float bias (GAME_MAGIC_S32_Q) */

/* the id tables at K_InfoTbl */
enum {
    TBL_STATE_ROWS  = 0x54,   /* 13 x 12 bytes: {u32 state-flag mask, u32 text index, s32 help row (-1 = none)} */
    TBL_STATE_ROW_SIZE = 12,
    TBL_STATE_ROW_COUNT = 13,
    TBL_LEFT_IDS    = 0xF0,   /* u32[n]: first element id of the left colour pips, for n pips (0..5) */
    TBL_RIGHT_IDS   = 0x108,  /* the same for the right pips */
    TBL_TOP_IDS     = 0x120,  /* the same for the top pips */
    TBL_STATE_TEXT_IDS  = 0x138, /* u32[3]: first element id of the state list for 1..3 states (stride 3 per row) */
    TBL_STATE_VALUE_IDS = 0x144, /* u32[3]: the same for the state value numbers */
};

/* the card slot the panel shows (r3) */
enum {
    SLOT_PLAYER    = 0x00,   /* s8  owning player (-1 = none) */
    SLOT_KIND      = 0x01,   /* s8  slot kind: 0 or 7..14 = a live (field) card, 15 = special counter card */
    SLOT_SUBKIND   = 0x02,   /* u8  1 = check "out of opponents" on the player line */
    SLOT_MODE      = 0x04,   /* s16 5 = show the raw printed stats only */
    SLOT_CARD_ID   = 0x06,   /* s16 card id */
    SLOT_HP        = 0x1C,   /* s8  current HP (gauge numerator) */
    SLOT_TP        = 0x1D,   /* s8  current TP (-1 = printed) */
    SLOT_AP        = 0x1E,   /* s8  current AP (-1 = printed) */
    SLOT_MV        = 0x1F,   /* s8  current MV (-1 = printed) */
    SLOT_FLAGS     = 0x28,   /* u32 state flags */
    SLOT_STATE_VAL = 0x2C,   /* s8[32] value of state flag bit n */
};
#define SLOT_FLAG_HIDDEN   0x40000000u  /* face-down / unknown card */
#define SLOT_FLAG_NO_PIP3  0x00000200u  /* hide right pips of colour 3 */

/* the card record (PSO3_Battle_GetCardRecordForPlayer) */
enum {
    REC_CARD_ID    = 0x00,   /* u32 card id */
    REC_NAME_JP    = 0x04,   /* name, two-byte font */
    REC_TYPE       = 0x44,   /* s8  0 Hunter SC, 1 Arkz SC, 2 item, 3 creature, 4 action, 5 assist */
    REC_COST       = 0x45,   /* s8  cost (> 0 shown) */
    REC_COST_KIND  = 0x46,   /* u8  2 / 3 = special cost glyph */
    REC_HP_TEXT    = 0x48,   /* printed stat records, 4 bytes each (text form for SetDigits) */
    REC_AP_TEXT    = 0x4C,
    REC_AP_KIND    = 0x4E,   /* s8  AP stat kind (1 = plain number, 4+ = printed text) */
    REC_TP_TEXT    = 0x50,
    REC_TP_KIND    = 0x52,   /* s8  TP stat kind */
    REC_MV_TEXT    = 0x54,
    REC_LEFT_PIPS  = 0x58,   /* s8[8] colour pips (0 ends) */
    REC_RIGHT_PIPS = 0x60,
    REC_TOP_PIPS   = 0x68,
    REC_NAME_EN    = 0xA0,   /* name, single-byte font */
    REC_SHORT_JP   = 0xB4,   /* short name, two-byte font */
    REC_SHORT_EN   = 0xBF,   /* short name, single-byte font ("" = use REC_NAME_EN) */
};

/* panel layout element ids (the PAL layout); EL_V0_* = variant 0, EL_LINE_* = variant 1 line, EL_COMPACT_* = variant 3 */
enum {
    EL_V0_TYPE = 9,
    EL_V0_NAME = 0x3C,
    EL_V0_RANGE = 0x3D,
    EL_V0_ART = 0xA,
    EL_V0_HP = 0x3E,
    EL_V0_AP = 0x3F,
    EL_V0_TP = 0x40,
    EL_V0_MV = 0x41,
    EL_V0_COST = 0x3B,
    EL_GAUGE_FILL = 0xE7,
    EL_GAUGE_BG = 0xE6,
    EL_V0_COUNTER = 0x52,
    EL_V0_COUNTER_LABEL = 0x53,
    EL_HELP_TYPE = 0x5C,
    EL_HELP_NEXT_TEXT = 0x5D,
    EL_HELP_PAGER = 0x5E,
    EL_HELP_PREV_TEXT = 0x5F,
    EL_HELP_NEXT_ARROW = 0x60,
    EL_HELP_PREV_ARROW = 0x61,
    EL_HELP_BODY = 0x62,
    EL_LINE_TYPE = 0xF5,
    EL_LINE_ART = 0xF6,
    EL_LINE_RANGE = 0xF7,
    EL_LINE_STAT = 0xF8,
    EL_LINE_NAME = 0xF9,
    EL_LINE_COST = 0xFA,
    EL_V2_TEXT = 0x7F,
    EL_COMPACT_ART = 0xFE,
    EL_COMPACT_STAT = 0x100,
    EL_COMPACT_ICON = 0x103,
};
#define GLYPH_NUMBER   0x227  /* glyph set of plain stat numbers */
#define GLYPH_SMALL_NUMBER 0xAB  /* glyph set of the small stat line */
#define GLYPH_GAUGE    0x236  /* HP gauge glyph */
#define GLYPH_99_PLUS  0xDC   /* fixed glyph shown for values of 99 and more */
#define GLYPH_PLAYER_PARTICIPATING 0xEC  /* player marker of a participating player */
#define PACK_GLYPH     0xC    /* SetPackedDrawCallback kind: fixed glyph */
#define TEXT_GAUGE_BG  0xE9   /* text index of the gauge background */
/* stack slots of PSO3_CardInfoPanel_Fill: the int-to-float scratch doubles at sp+0x30 / sp+0x38 */
enum { STK_SCRATCH_A = 0x30, STK_SCRATCH_B = 0x38 };

/* card type -> text index: the "type" label for each panel variant (default = other types) */
static u32 p1b_type_text(s32 type, u32 t0, u32 t1, u32 t2, u32 t3, u32 t5, u32 other) {
    switch (type) {
    case 0: return t0;
    case 1: return t1;
    case 2: return t2;
    case 3: return t3;
    case 5: return t5;
    default: return other;
    }
}

/* a live field card: slot kind 0 or 7..14 */
static int p1b_is_live(CPUState* ctx, u32 slot) {
    const s32 kind = g_s8(ctx, slot + SLOT_KIND);
    return kind == 0 || (kind >= 7 && kind < 0xF);
}

/* the int-to-float idiom: writes {0x43300000, v ^ 0x80000000} at `at` (left there, as the original
 * does) and returns (f32)(that double - the bias constant) */
static f32 p1b_s32_to_f32(CPUState* ctx, u32 at, s32 v) {
    g_w32(ctx, at + 4, (u32)v ^ 0x80000000u);
    g_w32(ctx, at, 0x43300000u);
    union { u64 u; f64 d; } a, b;
    a.u = ((u64)g_u32(ctx, at) << 32) | g_u32(ctx, at + 4);
    b.u = ((u64)g_u32(ctx, K_MagicS32) << 32) | g_u32(ctx, K_MagicS32 + 4);
    return (f32)(a.d - b.d);
}

/* the HP gauge: fill = current HP / move cost, element 0xE7 with glyph 0x236. `cost_at` / `hp_at` are
 * the frame offsets of the two conversion scratch doubles (the two callers use them swapped). */
static void p1b_hp_gauge(CPUState* ctx, u32 elem, u32 slot, u32 sp, u32 cost_at, u32 hp_at) {
    const s32 cost = (s32)guest_call(ctx, K_GetMoveCost, slot);
    const f32 fcost = p1b_s32_to_f32(ctx, sp + cost_at, cost);
    const f32 fhp = p1b_s32_to_f32(ctx, sp + hp_at, g_s8(ctx, slot + SLOT_HP));
    const f32 fill = fhp / fcost;
    ctx->fpr[1] = fill;
    ctx->ps1[1] = fill;
    guest_call(ctx, K_SetGauge, elem, EL_GAUGE_FILL, GLYPH_GAUGE);
}

/* a stat that may be shown as the live value (`live` >= 0 and stat kind < 4) or the printed text:
 * kind 1 -> plain glyph number, other kinds -> RegisterSlotA (signed number) */
static void p1b_stat(CPUState* ctx, u32 elem, u32 id, s32 live, s32 kind, u32 text, u32 style) {
    if (live >= 0 && kind < 4) {
        if (kind == 1) guest_call(ctx, K_SetGlyphNumber, elem, id, GLYPH_NUMBER, (u32)live, style);
        else guest_call(ctx, K_RegisterSlotA, elem, id, GLYPH_NUMBER, (u32)live, style);
    } else {
        guest_call(ctx, K_SetDigits, elem, id, text, style);
    }
}

/* the small stat line (RegisterSlotC with glyph 0xAB): live cards show the slot value (0 if not > 0,
 * HP uses style 2 then), other cards the printed stat text */
static void p1b_small_stat(CPUState* ctx, u32 elem, u32 id, u32 slot, u32 rec, u32 slot_off, u32 rec_off, u32 style, int hp) {
    if (p1b_is_live(ctx, slot)) {
        const s32 v = g_s8(ctx, slot + slot_off);
        if (v > 0) guest_call(ctx, K_RegisterSlotC, elem, id, GLYPH_SMALL_NUMBER, (u32)v, style);
        else guest_call(ctx, K_RegisterSlotC, elem, id, GLYPH_SMALL_NUMBER, 0, hp ? 2 : style);
    } else {
        guest_call(ctx, K_SetDigits, elem, id, rec + rec_off, style);
    }
}

/* count the colour pips of a record (consecutive non-zero s8, at most 8) */
static s32 p1b_count_pips(CPUState* ctx, u32 pips) {
    s32 n = 0;
    for (int k = 0; k < 8; k++) {
        if (g_s8(ctx, pips + (u32)n) == 0) break;
        n++;
    }
    return n;
}

/**
 * Fills the battle card info panel (layout `elem`) for the card in `slot`.
 *   r3 slot     the card slot (SLOT_* fields)
 *   r4 elem     the panel layout element; 0 = only count the help pages
 *   r5 variant  which panel: 0 full card view, 1 player/hand line, 2 (unused text), 3 compact stat
 *               line, 4 HP gauge only, 5 player marker
 *   r6 page     help page to show (> 0 = page `page` of the card's help text), -1 = none
 * Returns the number of help pages (variant 0 with page >= 0 only; 0 otherwise), or 0 when the card
 * has no record or is hidden.
 * Original: 0x8021F940 PSO3_CardInfoPanel_Fill (PAL), 1,013 instructions, frame 0x70.
 */
void port_CardInfoPanel_Fill(CPUState* ctx) {
    const u32 slot = ctx->gpr[3], elem = ctx->gpr[4];
    const s32 variant = (s32)ctx->gpr[5], page = (s32)ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0x70);
    /* frame locals (variant 0 state list): sp+8 s32[3] state values, sp+0x1C u32[3] state texts,
     * sp+0x30..0x3F the int-to-float scratch doubles */
    enum { F_STATE_VALUE = 0x08, F_STATE_TEXT = 0x1C };
    u32 result = 0;                                        /* r25: the help page count */

    const u32 rec = guest_call(ctx, K_GetCardRecordForPlayer, (u32)g_s16(ctx, slot + SLOT_CARD_ID), (u32)g_s8(ctx, slot + SLOT_PLAYER));
    if (rec == 0) goto done;

    u32 chosen = 0;                                        /* r29: the help text of page `page` */
    if (variant == 0 && page >= 0 && !(g_u32(ctx, slot + SLOT_FLAGS) & SLOT_FLAG_HIDDEN)) {
        /* help pages 1: the card's own help lines (at least 2 characters) */
        s32 lines = 0;
        for (u32 k = 0; k < 9; k++) {
            const u32 s = guest_call(ctx, K_StrTable3c30_Get, (u32)g_s16(ctx, slot + SLOT_CARD_ID), k);
            if (s != 0 && guest_call(ctx, K_strlen, s) >= 2) {
                lines++;
                if (lines == page) chosen = s;
            }
        }
        /* help pages 2: one per active state flag that has a help row */
        s32 states = 0;
        for (u32 k = 0; k < TBL_STATE_ROW_COUNT; k++) {
            const u32 row = K_InfoTbl + TBL_STATE_ROWS + k * TBL_STATE_ROW_SIZE;
            if (!(g_u32(ctx, slot + SLOT_FLAGS) & g_u32(ctx, row))) continue;
            const s32 help = g_s32(ctx, row + 8);
            if (help < 0) continue;
            states++;
            if (page == states + lines) chosen = guest_call(ctx, K_GetIndexedRow, (u32)help, 1);
        }
        result = (u32)(lines + states);
    }
    if (elem == 0) goto done;

    if (page > 0 && chosen != 0) {
        /* a help page: type header, pager arrows, page number, the text */
        const s32 count = (s32)result;
        guest_call(ctx, K_SetText, elem, EL_HELP_TYPE, p1b_type_text(g_s8(ctx, rec + REC_TYPE), 0xAF, 0xAD, 0xB0, 0xAE, GLYPH_SMALL_NUMBER, 0xA8));
        guest_call(ctx, K_SetText, elem, EL_HELP_PREV_ARROW, 0xA9);
        guest_call(ctx, K_SetText, elem, EL_HELP_PREV_TEXT, 0x152);
        if (count > page) {
            guest_call(ctx, K_SetText, elem, EL_HELP_NEXT_ARROW, 0xAA);
            guest_call(ctx, K_SetText, elem, EL_HELP_NEXT_TEXT, 0x153);
        }
        if (page >= 0 && count >= 0) guest_call(ctx, K_SetPagerCallback, elem, EL_HELP_PAGER, (u32)page, (u32)count);
        if (chosen != 0) guest_call(ctx, K_SetTextPtr, elem, EL_HELP_BODY, chosen);
        goto done;
    }

    switch (variant) {
    case 0: {
        /* the full card view */
        if (g_u32(ctx, slot + SLOT_FLAGS) & SLOT_FLAG_HIDDEN) {
            guest_call(ctx, K_SetText, elem, EL_V0_TYPE, 0x95);
            result = 0;
            goto done;
        }
        guest_call(ctx, K_SetText, elem, EL_V0_TYPE, p1b_type_text(g_s8(ctx, rec + REC_TYPE), 0x99, 0x97, 0x9A, 0x98, 0x93, 0x80));
        if (g_s32(ctx, K_FontSingleByte) == 0) guest_call(ctx, K_SetNameText, elem, EL_V0_NAME, rec + REC_NAME_JP);
        else guest_call(ctx, K_SetNameText, elem, EL_V0_NAME, rec + REC_NAME_EN);
        guest_call(ctx, K_SetDrawCallback, elem, EL_V0_RANGE, K_DrawRangeOverlay, g_u32(ctx, rec + REC_CARD_ID));
        guest_call(ctx, K_SetPacked, elem, EL_V0_ART, 1, g_u32(ctx, rec + REC_CARD_ID), 0);

        /* HP / AP / TP / MV (elements 0x3E..0x41) */
        if (g_s16(ctx, slot + SLOT_MODE) == 5) {
            guest_call(ctx, K_SetDigits, elem, EL_V0_HP, rec + REC_HP_TEXT, 0);
            guest_call(ctx, K_SetDigits, elem, EL_V0_AP, rec + REC_AP_TEXT, 0);
            guest_call(ctx, K_SetDigits, elem, EL_V0_TP, rec + REC_TP_TEXT, 0);
            guest_call(ctx, K_SetDigits, elem, EL_V0_MV, rec + REC_MV_TEXT, 0);
        } else {
            if (p1b_is_live(ctx, slot)) {
                const s32 hp = g_s8(ctx, slot + SLOT_HP);
                guest_call(ctx, K_SetGlyphNumber, elem, EL_V0_HP, GLYPH_NUMBER, hp > 0 ? (u32)hp : 0, 0);
            } else {
                guest_call(ctx, K_SetDigits, elem, EL_V0_HP, rec + REC_HP_TEXT, 0);
            }
            p1b_stat(ctx, elem, EL_V0_AP, g_s8(ctx, slot + SLOT_AP), g_s8(ctx, rec + REC_AP_KIND), rec + REC_AP_TEXT, 0);
            p1b_stat(ctx, elem, EL_V0_TP, g_s8(ctx, slot + SLOT_TP), g_s8(ctx, rec + REC_TP_KIND), rec + REC_TP_TEXT, 0);
            const s32 mv = g_s8(ctx, slot + SLOT_MV);
            if (mv >= 0) guest_call(ctx, K_SetGlyphNumber, elem, EL_V0_MV, GLYPH_NUMBER, (u32)mv, 0);
            else guest_call(ctx, K_SetDigits, elem, EL_V0_MV, rec + REC_MV_TEXT, 0);
        }

        /* colour pips: count, clamp to 5, then one text per pip (text = n + (colour - 1) * 5 + 0xBF) */
        s32 nl = p1b_count_pips(ctx, rec + REC_LEFT_PIPS);
        s32 nr = 0;                                        /* right pips, colour 3 skipped under SLOT_FLAG_NO_PIP3 */
        for (u32 k = 0; k < 8; k++) {
            const s32 c = g_s8(ctx, rec + REC_RIGHT_PIPS + k);
            if (c == 0) break;
            if ((g_u32(ctx, slot + SLOT_FLAGS) & SLOT_FLAG_NO_PIP3) && c == 3) continue;
            nr++;
        }
        s32 nt = p1b_count_pips(ctx, rec + REC_TOP_PIPS);
        if (nl > 5) nl = 5;
        if (nr > 5) nr = 5;
        if (nt > 5) nt = 5;
        for (s32 i = 0; i < nl; i++) {
            const u32 id = g_u32(ctx, K_InfoTbl + TBL_LEFT_IDS + ((u32)nl << 2)) + (u32)i;
            const s32 c = g_s8(ctx, rec + REC_LEFT_PIPS + (u32)i);
            guest_call(ctx, K_SetText, elem, id, (u32)(nl + (c - 1) * 5 + 0xBF));
        }
        for (s32 k = 0, shown = 0; k < 8 && shown < nr; k++) {
            const s32 c = g_s8(ctx, rec + REC_RIGHT_PIPS + (u32)k);
            if (c == 0) break;
            if ((g_u32(ctx, slot + SLOT_FLAGS) & SLOT_FLAG_NO_PIP3) && c == 3) continue;
            const u32 id = g_u32(ctx, K_InfoTbl + TBL_RIGHT_IDS + ((u32)nr << 2)) + (u32)shown;
            guest_call(ctx, K_SetText, elem, id, (u32)(nr + (c - 1) * 5 + 0xBF));
            shown++;
        }
        for (s32 i = 0; i < nt; i++) {
            const u32 id = g_u32(ctx, K_InfoTbl + TBL_TOP_IDS + ((u32)nt << 2)) + (u32)i;
            const s32 c = g_s8(ctx, rec + REC_TOP_PIPS + (u32)i);
            guest_call(ctx, K_SetText, elem, id, (u32)(nt + (c - 1) * 5 + 0xBF));
        }

        /* cost */
        {
            const s32 cost = g_s8(ctx, rec + REC_COST);
            if (cost > 0) {
                const u32 ck = g_u8(ctx, rec + REC_COST_KIND);
                u32 t = (u32)(cost + 0xEC);
                if (ck == 2) t = 0xF4;
                if ((s32)(s8)ck == 3) t = 0xF5;
                guest_call(ctx, K_SetText, elem, EL_V0_COST, t);
            }
        }

        /* HP gauge for live cards */
        if (p1b_is_live(ctx, slot)) {
            p1b_hp_gauge(ctx, elem, slot, sp, STK_SCRATCH_A, STK_SCRATCH_B);
            guest_call(ctx, K_SetKind2, elem, EL_GAUGE_BG, TEXT_GAUGE_BG);
        }

        if (g_u8(ctx, slot + SLOT_KIND) == 0xF) {
            /* counter card: one counter value (element 0x52), 99+ shown as a fixed glyph */
            if (g_s8(ctx, slot + SLOT_STATE_VAL) <= 0) goto done;
            guest_call(ctx, K_SetText, elem, EL_V0_COUNTER_LABEL, 0x94);
            const s32 v = g_s8(ctx, slot + SLOT_STATE_VAL);
            if (v >= 0x63) guest_call(ctx, K_SetPacked, elem, EL_V0_COUNTER, PACK_GLYPH, GLYPH_99_PLUS, 0);
            else guest_call(ctx, K_RegisterSlotB, elem, EL_V0_COUNTER, (u32)v);
            goto done;
        }

        /* state list: up to 3 active state flags (with a value >= 0), in table order */
        s32 n = 0;
        for (u32 k = 0; k < TBL_STATE_ROW_COUNT; k++) {
            const u32 row = K_InfoTbl + TBL_STATE_ROWS + k * TBL_STATE_ROW_SIZE;
            if (!(g_u32(ctx, slot + SLOT_FLAGS) & g_u32(ctx, row))) continue;
            u32 bit = 0;                                   /* the mask's lowest set bit (32 if none) */
            for (int t = 0; t < 32; t++) {
                if ((1u << bit) & g_u32(ctx, row)) break;
                bit++;
            }
            const s32 v = g_s8(ctx, slot + SLOT_STATE_VAL + bit);
            if (v < 0) continue;
            n++;
            g_w32(ctx, sp + F_STATE_TEXT + (u32)(n - 1) * 4, g_u32(ctx, row + 4));
            g_w32(ctx, sp + F_STATE_VALUE + (u32)(n - 1) * 4, (u32)v);
            if (n >= 3) break;
        }
        for (s32 i = 0; i < n; i++) {
            const u32 text_id = g_u32(ctx, K_InfoTbl + TBL_STATE_TEXT_IDS + (u32)(n - 1) * 4) + (u32)i * 3;
            guest_call(ctx, K_SetText, elem, text_id, g_u32(ctx, sp + F_STATE_TEXT + (u32)i * 4));
            const s32 v = g_s32(ctx, sp + F_STATE_VALUE + (u32)i * 4);
            if (v > 0) {
                const u32 value_id = g_u32(ctx, K_InfoTbl + TBL_STATE_VALUE_IDS + (u32)(n - 1) * 4) + (u32)i * 3;
                if (v >= 0x63) guest_call(ctx, K_SetPacked, elem, value_id, PACK_GLYPH, GLYPH_99_PLUS, 0);
                else guest_call(ctx, K_RegisterSlotB, elem, value_id, (u32)v);
            }
        }
        break;
    }

    case 1: {
        /* the player / hand line */
        const s32 player = g_s8(ctx, slot + SLOT_PLAYER);
        if (player >= 0) {
            const u32 pobj = guest_call(ctx, K_GetPlayerObj, (u32)player);
            int hidden = (g_u32(ctx, slot + SLOT_FLAGS) & SLOT_FLAG_HIDDEN) != 0;
            if (!hidden && g_u8(ctx, slot + SLOT_SUBKIND) == 1 && pobj != 0 && guest_call(ctx, K_IsOutOfOpponents, pobj) != 0)
                hidden = 1;
            if (hidden) {
                guest_call(ctx, K_SetText, elem, EL_LINE_TYPE, 0x1C5);
                result = 0;
                goto done;
            }
        }
        guest_call(ctx, K_SetText, elem, EL_LINE_TYPE, p1b_type_text(g_s8(ctx, rec + REC_TYPE), 0x1C9, 0x1C7, 0x1CA, 0x1C8, 0x1C4, 0x1C3));
        if (g_s32(ctx, K_FontSingleByte) == 0) guest_call(ctx, K_SetNameText, elem, EL_LINE_NAME, rec + REC_SHORT_JP);
        else if (g_s8(ctx, rec + REC_SHORT_EN) == 0) guest_call(ctx, K_SetNameText, elem, EL_LINE_NAME, rec + REC_NAME_EN);
        else guest_call(ctx, K_SetNameText, elem, EL_LINE_NAME, rec + REC_SHORT_EN);
        guest_call(ctx, K_SetDrawCallback, elem, EL_LINE_RANGE, K_DrawRangeOverlay, g_u32(ctx, rec + REC_CARD_ID));
        u32 last = guest_call(ctx, K_SetPacked, elem, EL_LINE_ART, 2, g_u32(ctx, rec + REC_CARD_ID), 0);
        {
            const s32 cost = g_s8(ctx, rec + REC_COST);
            if (cost > 0) {
                const u32 ck = g_u8(ctx, rec + REC_COST_KIND);
                u32 t = (u32)(cost + 0xB8);
                if (ck == 2) t = 0xB7;
                if ((s32)(s8)ck == 3) t = 0xB8;
                last = guest_call(ctx, K_SetText, elem, EL_LINE_COST, t);
            }
        }
        if (g_s16(ctx, slot + SLOT_MODE) == 5) goto done;
        /* one stat (element 0xF8), chosen by the stat page mode: 1 HP, 2 AP, 3 TP */
        switch ((s32)guest_call(ctx, K_StatPageMode, last)) {   /* r3 passes through, unused by the callee */
        case 1: p1b_small_stat(ctx, elem, EL_LINE_STAT, slot, rec, SLOT_HP, REC_HP_TEXT, 1, 1); break;
        case 2: p1b_small_stat(ctx, elem, EL_LINE_STAT, slot, rec, SLOT_AP, REC_AP_TEXT, 3, 0); break;
        case 3: p1b_small_stat(ctx, elem, EL_LINE_STAT, slot, rec, SLOT_TP, REC_TP_TEXT, 5, 0); break;
        default: break;
        }
        break;
    }

    case 2: {
        const s32 t = (s32)guest_call(ctx, K_ReturnMinus1, (u32)g_s16(ctx, slot + SLOT_CARD_ID));
        if (t >= 0) guest_call(ctx, K_SetText, elem, EL_V2_TEXT, (u32)(t + 3));
        break;
    }

    case 3: {
        /* the compact stat line: card id, then one stat (element 0x100) with its icon (0x103) */
        if (g_u32(ctx, slot + SLOT_FLAGS) & SLOT_FLAG_HIDDEN) {
            guest_call(ctx, K_SetText, elem, EL_COMPACT_ART, 0x1C1);
            result = 0;
            goto done;
        }
        const u32 last = guest_call(ctx, K_SetPacked, elem, EL_COMPACT_ART, 2, g_u32(ctx, rec + REC_CARD_ID), 0);
        if (g_s16(ctx, slot + SLOT_MODE) == 5) goto done;
        switch ((s32)guest_call(ctx, K_StatPageMode, last)) {   /* r3 passes through, unused by the callee */
        case 1: {                                                /* HP */
            u32 style = 0;
            if (p1b_is_live(ctx, slot)) {
                const s32 hp = g_s8(ctx, slot + SLOT_HP);
                if (hp > 0) { style = 1; guest_call(ctx, K_RegisterSlotC, elem, EL_COMPACT_STAT, GLYPH_SMALL_NUMBER, (u32)hp, 1); }
                else { style = 2; guest_call(ctx, K_RegisterSlotC, elem, EL_COMPACT_STAT, GLYPH_SMALL_NUMBER, 0, 2); }
            } else {
                guest_call(ctx, K_SetDigits, elem, EL_COMPACT_STAT, rec + REC_HP_TEXT, 1);
            }
            guest_call(ctx, K_SetStatIcon, elem, EL_COMPACT_ICON, 0xEF, style);
            break;
        }
        case 2:                                                  /* AP */
            p1b_stat(ctx, elem, EL_COMPACT_STAT, g_s8(ctx, slot + SLOT_AP), g_s8(ctx, rec + REC_AP_KIND), rec + REC_AP_TEXT, 3);
            guest_call(ctx, K_SetStatIcon, elem, EL_COMPACT_ICON, 0xEC, 3);
            break;
        case 3:                                                  /* TP */
            p1b_stat(ctx, elem, EL_COMPACT_STAT, g_s8(ctx, slot + SLOT_TP), g_s8(ctx, rec + REC_TP_KIND), rec + REC_TP_TEXT, 5);
            guest_call(ctx, K_SetStatIcon, elem, EL_COMPACT_ICON, 0xF2, 5);
            break;
        default: break;
        }
        break;
    }

    case 4:
        /* HP gauge only (live cards) */
        if (p1b_is_live(ctx, slot)) {
            guest_call(ctx, K_SetKind2, elem, EL_GAUGE_BG, TEXT_GAUGE_BG);
            p1b_hp_gauge(ctx, elem, slot, sp, STK_SCRATCH_B, STK_SCRATCH_A);
        }
        break;

    case 5: {
        /* player marker: participating player -> fixed glyph 0xEC, else 0xE8 + player */
        const u32 pobj = guest_call(ctx, K_GetPlayerObj, (u32)g_s8(ctx, slot + SLOT_PLAYER));
        if (pobj != 0 && guest_call(ctx, K_IsPlayerParticipating, pobj) != 0)
            guest_call(ctx, K_SetPacked, elem, EL_LINE_TYPE, PACK_GLYPH, GLYPH_PLAYER_PARTICIPATING, 0);
        else
            guest_call(ctx, K_SetPacked, elem, EL_LINE_TYPE, PACK_GLYPH, (u32)(g_s8(ctx, slot + SLOT_PLAYER) + 0xE8), 0);
        break;
    }

    default:
        break;
    }

done:
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x70);
}
