/* cond.c - the ability condition and magnitude-variable subsystem (see port.h for the rules of a
 * port, layout.h for the offsets).
 *
 * PSO3_CardAbility_BuildVariables (0x802483EC) fills the 39-entry s32 variable table the magnitude
 * expression evaluator reads - "hp", "ap", "d", "ac", "ff", ... (the MAGVAR list in layout.h). The
 * table is 0x9C bytes (39 s32) and is zeroed first; everything else is asked of the game's own
 * helpers, so the order of those calls is part of the port. PSO3_CardCond_Evaluate (0x80248968)
 * runs the condition DSL over the same table. */
#include "port.h"
#include <stdio.h>
#include <stdlib.h>
#include "layout.h"

/* Byte offsets into the variable table BuildVariables fills (index x 4; the index is the variable's
 * number in layout.h's MAGVAR list, the suffix its name there: "hp" is index 4 = offset 0x10).
 * Index 0x10 ("dn") is never written here, so the table keeps its zero. */
enum {
    VARS_F   = 0x00, VARS_D   = 0x04, VARS_AP  = 0x08, VARS_TP  = 0x0C, VARS_HP  = 0x10, VARS_MHP = 0x14,
    VARS_DM  = 0x18, VARS_TDM = 0x1C, VARS_TF  = 0x20, VARS_AC  = 0x24, VARS_PHP = 0x28, VARS_DC  = 0x2C,
    VARS_CS  = 0x30, VARS_A   = 0x34, VARS_KAP = 0x38, VARS_KTP = 0x3C, VARS_HF  = 0x44, VARS_DF  = 0x48,
    VARS_FF  = 0x4C, VARS_EF  = 0x50, VARS_BI  = 0x54, VARS_AB  = 0x58, VARS_MC  = 0x5C, VARS_DK  = 0x60,
    VARS_SA  = 0x64, VARS_GN  = 0x68, VARS_WD  = 0x6C, VARS_TT  = 0x70, VARS_LV  = 0x74, VARS_ADM = 0x78,
    VARS_DDM = 0x7C, VARS_SAT = 0x80, VARS_EDM = 0x84, VARS_LDM = 0x88, VARS_RDM = 0x8C, VARS_FDM = 0x90,
    VARS_NDM = 0x94, VARS_EHP = 0x98,
};

/* BuildVariables' stack slots (sp-relative, inside its 0xE0-byte frame). */
enum {
    STK_SELECT_OUT   = 0x10,    /* the selection result buffer SelectBySpecies fills (value unused here) */
    STK_DMG_TOTAL    = 0x0C,    /* out: SelectDamagedThisAttack's total */
    STK_DMG_HITS     = 0x08,    /* out: SelectDamagedThisAttack's hit count */
};

/* PSO3_CardCond_Evaluate: the 9th argument (kind) is the first word of the caller's stack, caller sp + 8. */
enum { COND_STK_KIND = 0x08 };

/* Evaluate: bytes of a card record's ability slot (RECORD_ABILITIES + n x COND_SLOT_STRIDE). */
enum {
    COND_SLOT_STRIDE = 0x20,    /* one of the record's 3 ability slots */
    COND_SLOT_USED   = 0x01,    /* s8: 0 = the slot is empty */
    COND_SLOT_ARG    = 0x17,    /* u8: the condition text's first argument char (ABILITY_CONDITION is its family char) */
    COND_SPECIES_SLOTS = 3,     /* ability slots per record */
};

static int port_cond_sub_n(CPUState* ctx, u32 rules, u32 server, u32 action, u32 card,
                           u32 cctx, u32 handle6, u32 handle7, int sub);

/* CardAbility fields (named in readability round 3). */
enum {
    RULES_VARS_ACTION = 0x88,   /* copy of the action record the variables are built for (0x64 bytes) */
    RULES_KCARD_ID = 0xEC,   /* s16 id of the action card whose AP/TP is being summed */
};

/* CardRecord fields (named in readability round 3). */
enum {
    REC_AP_KIND = 0x4E,   /* s8 AP stat kind (3 = no AP value) */
    REC_TP_KIND = 0x52,   /* s8 TP stat kind (3 = no TP value) */
};

/* PSO3_CardAbility_BuildVariables(rules, out s32[0x27], action record, card, obj, handle,
 * handle2) (original: 0x802483EC): returns 1. `obj`'s byte +2 goes to vars[1] and vars[0xB]
 * (d and dc: the dice); `handle` / `handle2` select two cards by instance id (the acting card
 * and its link target). The variables are filled in this order: the living-card counts and the
 * per-species counts (ff, ef, bi..sa, gn, wd), then the card's own numbers (hand items, ap, tp,
 * hp, level), the acting card's power split by action kind, the damage statistics, and last
 * the action cards' summed AP / TP (kap, ktp). */
void port_CardAbility_BuildVariables(CPUState* ctx) {
    const u32 rules   = ctx->gpr[3];
    const u32 vars    = ctx->gpr[4];
    const u32 action  = ctx->gpr[5];
    const u32 card    = ctx->gpr[6];
    const u32 obj     = ctx->gpr[7];
    const u32 handle  = ctx->gpr[8];
    const u32 handle2 = ctx->gpr[9];
    const u32 server  = g_u32(ctx, rules + RULES_SERVER);
    const u32 f = port_frame_enter(ctx, 0xE0);
    const u32 out = f + STK_SELECT_OUT, loc_total = f + STK_DMG_TOTAL, loc_hits = f + STK_DMG_HITS;
    u32 acting, sel2, sel1;
    s32 total_living = 0, same = 0, other = 0, team = -1, hand_items = 0, cards_lost;
    s32 i, v;

    /* the acting card: the action's source, else (a defense record) the attacker it answers */
    guest_call(ctx, PSO3_ActionCtx_Copy, rules + RULES_VARS_ACTION, action);
    acting = guest_call(ctx, PSO3_Ctx_GetCardByHandle, server, (u32)g_s16(ctx, action + ACTION_SOURCE));
    if (!acting && (s32)g_s16(ctx, action + ACTION_FIELD_62) != -1)
        acting = guest_call(ctx, PSO3_Ctx_GetCardByHandle, server, (u32)g_s16(ctx, action + ACTION_FIELD_62));

    /* zero the table, then f = the number of living cards of the card's owner */
    guest_call(ctx, PSO3_Mem_Zero9C, vars);
    g_w32(ctx, vars + VARS_F, guest_call(ctx, PSO3_Session_CountLivingCards,
                                       guest_call(ctx, PSO3_Card_GetSession, card)));

    /* the two selected cards (handle falls back to handle2) */
    sel2 = guest_call(ctx, PSO3_Ctx_GetCardByHandle, server, handle2);
    sel1 = guest_call(ctx, PSO3_Ctx_GetCardByHandle, server, handle);
    if (!sel1) sel1 = sel2;

    /* a = living cards of all four players */
    for (i = 0; i < 4; i++) {
        u32 s = guest_call(ctx, PSO3_Ctx_GetPlayerSession, server, (u32)i);
        if (s) total_living += (s32)guest_call(ctx, PSO3_Session_CountLivingCards, s);
    }
    /* ff / ef = living cards on the selected card's team / on the other teams */
    if (sel1) team = (s32)guest_call(ctx, PSO3_Session_GetTeamIndex,
                                     guest_call(ctx, PSO3_Card_GetSession, sel1));
    for (i = 0; i < 4; i++) {
        u32 s = guest_call(ctx, PSO3_Ctx_GetPlayerSession, server, (u32)i);
        if (!s) continue;
        if (team == (s32)guest_call(ctx, PSO3_Session_GetTeamIndex, s))
            same += (s32)guest_call(ctx, PSO3_Session_CountLivingCards, s);
        else
            other += (s32)guest_call(ctx, PSO3_Session_CountLivingCards, s);
    }
    g_w32(ctx, vars + VARS_FF, (u32)same);
    g_w32(ctx, vars + VARS_EF, (u32)other);

    /* counts of the cards of one species (0x0A..0x0D, 0x18..0x1A): bi ab mc dk sa, then sat for the card's own side, gn wd */
    g_w32(ctx, vars + VARS_BI, guest_call(ctx, PSO3_CardAbility_SelectBySpecies, rules, 0x0A, out, 0xFFFFFFFFu, 1));
    g_w32(ctx, vars + VARS_AB, guest_call(ctx, PSO3_CardAbility_SelectBySpecies, rules, 0x0B, out, 0xFFFFFFFFu, 1));
    g_w32(ctx, vars + VARS_MC, guest_call(ctx, PSO3_CardAbility_SelectBySpecies, rules, 0x0C, out, 0xFFFFFFFFu, 1));
    g_w32(ctx, vars + VARS_DK, guest_call(ctx, PSO3_CardAbility_SelectBySpecies, rules, 0x0D, out, 0xFFFFFFFFu, 1));
    g_w32(ctx, vars + VARS_SA, guest_call(ctx, PSO3_CardAbility_SelectBySpecies, rules, 0x18, out, 0xFFFFFFFFu, 1));
    if (card) {
        u32 side = guest_call(ctx, PSO3_Card_GetSide, card);
        g_w32(ctx, vars + VARS_SAT, guest_call(ctx, PSO3_CardAbility_SelectBySpecies, rules, 0x18, out, side, 1));
    } else {
        g_w32(ctx, vars + VARS_SAT, 0);
    }
    g_w32(ctx, vars + VARS_GN, guest_call(ctx, PSO3_CardAbility_SelectBySpecies, rules, 0x19, out, 0xFFFFFFFFu, 1));
    g_w32(ctx, vars + VARS_WD, guest_call(ctx, PSO3_CardAbility_SelectBySpecies, rules, 0x1A, out, 0xFFFFFFFFu, 1));

    /* hf = items (record type 2 or 3) among the owner's 6 hand cards */
    cards_lost = g_s32(ctx, guest_call(ctx, PSO3_Card_GetSession, card) + SESSION_CARDS_LOST);
    for (i = 0; i < 6; i++) {
        u32 h = guest_call(ctx, PSO3_Player_GetHandCardAt,
                           guest_call(ctx, PSO3_Card_GetSession, card), (u32)i);
        u32 rec;
        if ((int16_t)h == -1) continue;      /* the compare is sign-extended, the call is not */
        rec = guest_call(ctx, PSO3_CardTable_GetRecordById_b, server, h);
        if (rec && ((s32)g_s8(ctx, rec + RECORD_TYPE) == 2 || (s32)g_s8(ctx, rec + RECORD_TYPE) == 3)) hand_items++;
    }
    g_w32(ctx, vars + VARS_HF, (u32)hand_items);
    g_w32(ctx, vars + VARS_A, (u32)total_living);
    g_w32(ctx, vars + VARS_DF, g_u32(ctx, card + CARD_LOSS_SEEN));

    /* d / dc = the dice byte of `obj`; ap tp hp mhp = the card's attack points, technique points, HP, max HP */
    if (obj) {
        v = (s32)g_s8(ctx, obj + 2);
        g_w32(ctx, vars + VARS_D, (u32)v);
        g_w32(ctx, vars + VARS_DC, (u32)v);
    }
    g_w32(ctx, vars + VARS_AP, (u32)(s32)g_s8(ctx, card + ATK_AP));
    g_w32(ctx, vars + VARS_TP, (u32)(s32)g_s8(ctx, card + ATK_TP));
    g_w32(ctx, vars + VARS_HP, guest_call(ctx, PSO3_Card_GetHP, card));
    g_w32(ctx, vars + VARS_MHP, guest_call(ctx, PSO3_Card_GetMaxHP, card));
    /* lv = the card's team level */
    if (card)
        g_w32(ctx, vars + VARS_LV, g_u32(ctx, server + guest_call(ctx, PSO3_Card_GetSide, card) * 4 + SERVER_TEAM_LEVEL));
    else
        g_w32(ctx, vars + VARS_LV, 0);

    /* the acting card's state: a technique action (card+0x75 == 1 or 2) has no power total */
    if (acting) {
        s32 mode = (s32)g_s8(ctx, acting + ATK_ACTION_KIND);   /* +0x75 */
        s32 power = (s32)g_s8(ctx, acting + ATK_POWER);        /* +0x5F */
        g_w32(ctx, vars + VARS_DM, mode == 2 ? 0u : (u32)power);
        g_w32(ctx, vars + VARS_TDM, mode == 1 ? 0u : (u32)power);
        g_w32(ctx, vars + VARS_ADM, (u32)power);
        g_w32(ctx, vars + VARS_TT, mode == 2 ? 0u : (u32)power);
    } else {
        g_w32(ctx, vars + VARS_DM, 0);
        g_w32(ctx, vars + VARS_TDM, 0);
        g_w32(ctx, vars + VARS_ADM, 0);
        g_w32(ctx, vars + VARS_TT, 0);
    }
    /* ddm = the power waiting on the card, ldm / rdm = its net and last damage */
    g_w32(ctx, vars + VARS_DDM, (u32)(s32)g_s8(ctx, card + CARD_INCOMING_POWER));
    g_w32(ctx, vars + VARS_LDM, (u32)(s32)g_s16(ctx, card + CARD_NET_DAMAGE));
    g_w32(ctx, vars + VARS_RDM, (u32)(s32)g_s16(ctx, card + CARD_LAST_DAMAGE));

    /* fdm / ndm = the damaged-this-attack selection's total and hit count */
    g_w32(ctx, loc_total, 0);
    g_w32(ctx, loc_hits, 0);
    guest_call(ctx, PSO3_CardAbility_SelectDamagedThisAttack, rules, 0, loc_total, loc_hits);
    g_w32(ctx, vars + VARS_FDM, g_u32(ctx, loc_total));
    g_w32(ctx, vars + VARS_NDM, g_u32(ctx, loc_hits));

    /* edm / ehp = the selected card's waiting power and HP */
    if (sel1) {
        g_w32(ctx, vars + VARS_EDM, (u32)(s32)g_s8(ctx, sel1 + CARD_INCOMING_POWER));
        g_w32(ctx, vars + VARS_EHP, guest_call(ctx, PSO3_Card_GetHP, sel1));
    } else {
        g_w32(ctx, vars + VARS_EDM, 0);
        g_w32(ctx, vars + VARS_EHP, 0);
    }
    /* tf = the owner's cards lost, ac = its second pool, cs = the card's cost, php = a copy of mhp */
    g_w32(ctx, vars + VARS_TF, (u32)cards_lost);
    g_w32(ctx, vars + VARS_AC, guest_call(ctx, PSO3_Session_GetPool2,
                                        guest_call(ctx, PSO3_Card_GetSession, card)));
    g_w32(ctx, vars + VARS_CS, (u32)(s32)g_s8(ctx, guest_call(ctx, PSO3_Card_GetDefRecord, card) + RECORD_COST));
    g_w32(ctx, vars + VARS_PHP, g_u32(ctx, vars + VARS_MHP));

    /* sum the action cards' AP / TP that were played with the action: skip to `handle` (the
     * selecting card), then from there to the end of the list (ORIGINAL: a match is skipped) */
    {
        u32 p = action + ACTION_CARDS;
        const s16 target = (s16)handle;
        if (target != (s16)g_s16(ctx, action + ACTION_SOURCE)) {
            for (;;) {
                s16 c = (s16)g_s16(ctx, p);
                if (c == -1) break;
                p += 2;
                if (c == target) break;
            }
        }
        g_w32(ctx, vars + VARS_KAP, 0);
        g_w32(ctx, vars + VARS_KTP, 0);
        while ((s16)g_s16(ctx, p) != -1) {
            u32 rec;
            g_w16(ctx, rules + RULES_KCARD_ID, g_u16(ctx, p));
            rec = guest_call(ctx, PSO3_Card_GetRecordByIdResolved, server, (u32)(s32)(s16)g_s16(ctx, p));
            if (rec) {
                if ((s32)g_s8(ctx, rec + REC_AP_KIND) != 3)
                    g_w32(ctx, vars + VARS_KAP, g_u32(ctx, vars + VARS_KAP) + (u32)(s32)g_s8(ctx, rec + RECORD_AP_VALUE));
                if ((s32)g_s8(ctx, rec + REC_TP_KIND) != 3)
                    g_w32(ctx, vars + VARS_KTP, g_u32(ctx, vars + VARS_KTP) + (u32)(s32)g_s8(ctx, rec + RECORD_TP_VALUE));
            }
            p += 2;
        }
    }

    port_frame_leave(ctx, 0xE0);
    ctx->gpr[3] = 1;
}

/* PSO3_CardCond_Evaluate(rules, action record, card, text, ctx, handle6, handle7, dice,
 * ctx_kind) (original: 0x80248968): the ability CONDITION DSL. The first character selects the
 * family ('C' 0x43, 'b' 0x62, 'c'/'C' 0x63/'c' - the table's own case value, 0x63 = 'c',
 * 0x64 'd', 0x68 'h', 0x69 'i', 0x6D 'm', 0x6E 'n' with decimal sub-codes, 0x6F 'o', 0x72 'r',
 * 0x73 's', 0x74 't', 0x43 'C'), then the argument is read from text+1 with ParseDecimal or as
 * two ASCII digits. Returns 1 when the condition holds.
 * The main jump table is 0x8047B4A0 (index char-0x43); the 'n' sub-table is 0x8047B6A0
 * (index ParseDecimal(text+1), 0..0x16). */
void port_CardCond_Evaluate(CPUState* ctx) {
    const u32 rules  = ctx->gpr[3];
    const u32 action = ctx->gpr[4];
    u32 card         = ctx->gpr[5];
    const u32 text   = ctx->gpr[6];
    const u32 cctx   = ctx->gpr[7];
    const u32 handle6 = ctx->gpr[8];
    const u32 handle7 = ctx->gpr[9];
    /* r10 is the random roll the 'r' family tests (seen 22..90: a percentage, so 'r50' = a 50% chance; the variable keeps
     * its old name "dice") (r26: extsb + cmpw in the 'r' case, 0x802490E4) and the 9th argument - the first stack word,
     * caller sp + 8 (lwz r27, 72(r1) after the 0x40 frame, 0x8024897C) - is the kind ('t': cmpwi r27, 4, 0x80249070).
     * The port had them swapped and read one byte at caller sp + 0x48, so 'r' compared garbage (-128 in the card test,
     * card 63 Counter+: returned 1, the original 0; found 2026-11-18 by tools/card_test). */
    const s32 dice   = (s32)(s8)(u8)ctx->gpr[10];
    const s32 kind9  = (s32)g_u32(ctx, ctx->gpr[1] + COND_STK_KIND);
    const u32 server = g_u32(ctx, rules + RULES_SERVER);
    s32 inst12, silenced = 0;
    s32 c;

    port_frame_enter(ctx, 0x40);

    /* the acting card's instance: the action's source, else the attacker a defense record answers */
    inst12 = -1;
    if (action) {
        inst12 = (s16)g_u16(ctx, action + ACTION_SOURCE);
        if (inst12 == -1) inst12 = (s16)g_u16(ctx, action + ACTION_FIELD_62);
    }
    /* silenced = the handle6 card holds the Silenced status (from anyone): then 'd' and 'r' never hold */
    {
        u32 h = guest_call(ctx, PSO3_Ctx_GetCardByHandle, server, handle6);
        if (h && guest_call(ctx, PSO3_Card_HasStatusFromOtherSource, rules, h, ST_SILENCED, 0xFFFFFFFFu, 0xFFFFFFFFu))
            silenced = 1;
    }

    /* the family character selects the condition kind */
    c = (s8)g_u8(ctx, text);
    {   /* PSO_COND_TRACE=1 (test aid): each condition this port evaluates */
        static int tr = -1;
        if (tr < 0) { const char* e = getenv("PSO_COND_TRACE"); tr = e && e[0] == '1'; }
        if (tr) {
            char t[8] = {0};
            for (int i = 0; i < 7; i++) { const u8 ch = g_u8(ctx, text + (u32)i); if (!ch) break; t[i] = (ch >= 32 && ch < 127) ? (char)ch : '?'; }
            printf("  [cond] '%s' card %08X h6 %08X h7 %08X dice %d kind %d\n", t, card, handle6, handle7, dice, kind9);
        }
    }

    switch (c) {
    case 'C':   /* 0x43: pick the acting card (handle6, else handle7); fall through to 'c' */
        card = guest_call(ctx, PSO3_Ctx_GetCardByHandle, server, handle6);
        if (!card) card = guest_call(ctx, PSO3_Ctx_GetCardByHandle, server, handle7);
        if (!card) { port_frame_leave(ctx, 0x40); ctx->gpr[3] = 0; return; }
        /* fall through */
    case 99:    /* 'c': the digits text[1], text[2] name a creature species on a set card */
        {
            s32 d1 = (s8)g_u8(ctx, text + 1) - 0x30;
            s32 d2 = (s8)g_u8(ctx, text + 2) - 0x30;
            if (d1 < 0 || d1 > 9 || d2 < 0 || d2 > 9) { port_frame_leave(ctx, 0x40); ctx->gpr[3] = 0; return; }
            {
                s16 player = (s16)guest_call(ctx, PSO3_CardHandle_GetPlayerIndex,
                                             guest_call(ctx, PSO3_Card_GetInstanceId, card));
                u32 session = guest_call(ctx, PSO3_Ctx_GetPlayerSession, server, (u32)(s32)player);
                if (session) {
                    for (s32 i = 0; i < 8; i++) {
                        u32 cc = guest_call(ctx, PSO3_Session_GetCardAt, session, (u32)i);
                        u32 rec;
                        if (!cc) continue;
                        rec = guest_call(ctx, PSO3_Card_GetDefRecord, cc);
                        if (!rec) continue;
                        for (s32 k = 0; k < COND_SPECIES_SLOTS; k++) {
                            u32 slot = rec + RECORD_ABILITIES + (u32)k * COND_SLOT_STRIDE;
                            s32 cond;
                            if ((s8)g_u8(ctx, slot + COND_SLOT_USED) == 0) break;
                            cond = (s8)g_u8(ctx, slot + ABILITY_CONDITION);
                            if (cond == 'c' || cond == 'C') {
                                s32 d = (s8)g_u8(ctx, slot + COND_SLOT_ARG) - 0x30;
                                if (d < 0 || d > 9) { port_frame_leave(ctx, 0x40); ctx->gpr[3] = 0; return; }
                                if (d == d2) { port_frame_leave(ctx, 0x40); ctx->gpr[3] = 1; return; }
                            }
                        }
                    }
                }
            }
            port_frame_leave(ctx, 0x40); ctx->gpr[3] = 0; return;
        }
    case 'b':   /* 0x62: the acting card's power (card+0x5F) >= the decimal argument */
        if (!action) { port_frame_leave(ctx, 0x40); ctx->gpr[3] = 0; return; }
        inst12 = (s32)guest_call(ctx, PSO3_Ctx_GetCardByHandle, server, (u32)inst12);
        {
            int arg = (s32)guest_call(ctx, PSO3_ParseDecimal, text + 1);
            if (inst12 && (s32)g_s8(ctx, (u32)inst12 + ATK_POWER) >= arg) { port_frame_leave(ctx, 0x40); ctx->gpr[3] = 1; return; }
        }
        break;
    case 'd':   /* 0x64: the dice is in [text[1], text[2]] (writes cctx+3 = 1) */
        if (!cctx || silenced) { port_frame_leave(ctx, 0x40); ctx->gpr[3] = 0; return; }
        {
            s32 lo = (s8)g_u8(ctx, text + 1) - 0x30;
            s32 hi = (s8)g_u8(ctx, text + 2) - 0x30;
            if (lo > -1 && lo < 10 && hi > -1 && hi < 10) {
                s32 m = hi, n = lo;
                if (hi < lo) { m = lo; n = hi; }
                g_w8(ctx, cctx + COND_USED_DICE, 1);
                if ((s32)g_s8(ctx, cctx + COND_DICE) >= n && (s32)g_s8(ctx, cctx + COND_DICE) <= m) { port_frame_leave(ctx, 0x40); ctx->gpr[3] = 1; return; }
                port_frame_leave(ctx, 0x40); ctx->gpr[3] = 0; return;
            }
            port_frame_leave(ctx, 0x40); ctx->gpr[3] = 0; return;
        }
    case 'h':   /* 0x68: card HP >= the decimal argument */
        {
            int arg = (s32)guest_call(ctx, PSO3_ParseDecimal, text + 1);
            if (arg <= (s32)guest_call(ctx, PSO3_Card_GetHP, card)) { port_frame_leave(ctx, 0x40); ctx->gpr[3] = 1; return; }
        }
        break;
    case 'i':   /* 0x69: card HP <= the decimal argument */
        {
            int arg = (s32)guest_call(ctx, PSO3_ParseDecimal, text + 1);
            if ((s32)guest_call(ctx, PSO3_Card_GetHP, card) <= arg) { port_frame_leave(ctx, 0x40); ctx->gpr[3] = 1; return; }
        }
        break;
    case 'm':   /* 0x6D: the acting card's power (card+0x5F) <= the decimal argument */
        if (!action) { port_frame_leave(ctx, 0x40); ctx->gpr[3] = 0; return; }
        inst12 = (s32)guest_call(ctx, PSO3_Ctx_GetCardByHandle, server, (u32)inst12);
        {
            int arg = (s32)guest_call(ctx, PSO3_ParseDecimal, text + 1);
            if (inst12 && arg <= (s32)g_s8(ctx, (u32)inst12 + ATK_POWER)) { port_frame_leave(ctx, 0x40); ctx->gpr[3] = 1; return; }
        }
        break;
    case 0x6E:  /* 'n': the sub-code selects a predicate (0..0x16) */
        {
            int sub = (s32)guest_call(ctx, PSO3_ParseDecimal, text + 1);
            if (sub < 0 || sub > 0x16) { port_frame_leave(ctx, 0x40); ctx->gpr[3] = 0; return; }
            if (port_cond_sub_n(ctx, rules, server, action, card, cctx, handle6, handle7, sub)) {
                port_frame_leave(ctx, 0x40); ctx->gpr[3] = 1; return;
            }
            port_frame_leave(ctx, 0x40); ctx->gpr[3] = 0; return;
        }
    case 0x6F:  /* 'o': decimal arg; the tens digit 1 re-picks the card; status 0x78 test */
        {
            int arg = (s32)guest_call(ctx, PSO3_ParseDecimal, text + 1);
            if (arg / 10 == 1) {
                u32 h = guest_call(ctx, PSO3_Ctx_GetCardByHandle, server, handle6);
                if (!h) h = guest_call(ctx, PSO3_Ctx_GetCardByHandle, server, handle7);
                if (h) card = h;
            }
            if (arg % 10 == 0) {
                if (guest_call(ctx, PSO3_Card_FindStatusSlotEx, rules, card, ST_ANY, handle6, 0xFFFFFFFFu)) {
                    port_frame_leave(ctx, 0x40); ctx->gpr[3] = 1; return;
                }
            } else {
                if (guest_call(ctx, PSO3_Card_FindStatusSlotEx, rules, card, ST_ANY, handle6, (u32)(s32)(s8)(arg % 10))) {
                    port_frame_leave(ctx, 0x40); ctx->gpr[3] = 1; return;
                }
            }
            port_frame_leave(ctx, 0x40); ctx->gpr[3] = 0; return;
        }
    case 0x72:  /* 'r': not silenced and the random roll (r10, 0-99) < the decimal argument: an N% chance */
        if (silenced) { port_frame_leave(ctx, 0x40); ctx->gpr[3] = 0; return; }
        {
            int arg = (s32)guest_call(ctx, PSO3_ParseDecimal, text + 1);
            if (dice < arg) { port_frame_leave(ctx, 0x40); ctx->gpr[3] = 1; return; }
        }
        break;
    case 0x73:  /* 's': the record's cost (record+0x45) in [text[1], text[2]] */
        {
            u32 rec = guest_call(ctx, PSO3_Card_GetDefRecord, card);
            s32 lo = (s8)g_u8(ctx, text + 1) - 0x30;
            s32 hi = (s8)g_u8(ctx, text + 2) - 0x30;
            s32 cost = (s32)g_s8(ctx, rec + RECORD_COST);
            if (lo <= cost && cost <= hi) { port_frame_leave(ctx, 0x40); ctx->gpr[3] = 1; return; }
        }
        break;
    case 0x74:  /* 't': a turn-count divisibility test on the acting card (+0x1EC) */
        {
            u32 arg = guest_call(ctx, PSO3_ParseDecimal, text + 1);
            u32 h = guest_call(ctx, PSO3_Ctx_GetCardByHandle, server, handle6);
            if (!h) { port_frame_leave(ctx, 0x40); ctx->gpr[3] = 0; return; }
            if (kind9 == 4) {
                u32 v = g_u32(ctx, h + CARD_TICK_COUNT);
                u32 m = arg & 0xFFFFFFFEu, vv = v & 0xFFFFFFFEu;
                if ((s32)v > 0 && m && (s32)vv == port_div((s32)vv, (s32)m) * (s32)m) { port_frame_leave(ctx, 0x40); ctx->gpr[3] = 1; return; }
            } else {
                s32 v = g_s32(ctx, h + CARD_TICK_COUNT);
                if (v > 0 && v == port_div(v, (s32)(arg + 1)) * (s32)(arg + 1)) { port_frame_leave(ctx, 0x40); ctx->gpr[3] = 1; return; }
            }
            port_frame_leave(ctx, 0x40); ctx->gpr[3] = 0; return;
        }
    }
    port_frame_leave(ctx, 0x40);
    ctx->gpr[3] = 0;
}


/* the 'n' sub-predicates of PSO3_CardCond_Evaluate (sub-table 0x8047B6A0): the decimal argument
 * after 'n' selects one of them. Returns 1 when the predicate holds. */
static int port_cond_sub_n(CPUState* ctx, u32 rules, u32 server, u32 action, u32 card,
                           u32 cctx, u32 handle6, u32 handle7, int sub) {
    switch (sub) {
    case 0x00: return 1;
    case 0x01:  /* card exists and is NOT a Story Character (record type != 0,1) */
        if (!card) return 1;
        return (s32)g_s8(ctx, guest_call(ctx, PSO3_Card_GetDefRecord, card) + RECORD_TYPE) != 0
            && (s32)g_s8(ctx, guest_call(ctx, PSO3_Card_GetDefRecord, card) + RECORD_TYPE) != 1;
    case 0x02:  /* some action target has flag 0x2 set (took damage) */
        if (!action) return 0;
        for (u32 p = action + ACTION_TARGETS; (s16)g_u16(ctx, p) != -1; p += 2) {
            u32 h = guest_call(ctx, PSO3_Ctx_GetCardByHandle, server, (u32)(s32)(s16)g_u16(ctx, p));
            if (h && guest_call(ctx, PSO3_Object_Mask50, h, 2)) return 1;
        }
        return 0;
    case 0x03:  /* some action card is a technique species (0x20/0x21/0x24) */
        if (!action) return 0;
        for (s32 k = 0; k < 8; k++) {
            u32 id = (u32)(s32)(s16)g_u16(ctx, action + ACTION_CARDS + (u32)k * 2);
            if (id == (u32)-1) continue;
            u32 rec = guest_call(ctx, PSO3_Card_GetRecordByIdResolved, server, id);
            if (rec) {
                s32 sp = (s16)g_u16(ctx, rec + RECORD_SPECIES);
                if (sp == SPECIES_TECHNIQUE_A || sp == SPECIES_TECHNIQUE_C || sp == SPECIES_TECHNIQUE_B) return 1;
            }
        }
        return 0;
    /* 2026-11-21 (sweep 6, cards 559-562): the attack state is at card + 0x5C (ATK_AP); the port passed card + AS_AP
     * (0x00) here and in 0x15/0x16, so 'n04' held when the original's did not. */
    case 0x04: return guest_call(ctx, PSO3_BitSet_TestAt24, card + ATK_AP, 0x1E000u) ? 1 : 0;
    case 0x05: return guest_call(ctx, PSO3_BitSet_TestAt24, card + ATK_AP, 0x1E00u) ? 1 : 0;
    case 0x06: return (s16)g_u16(ctx, guest_call(ctx, PSO3_Card_GetDefRecord, card) + RECORD_SPECIES) == 10;
    case 0x07: return (s16)g_u16(ctx, guest_call(ctx, PSO3_Card_GetDefRecord, card) + RECORD_SPECIES) == 0x0B;
    case 0x08: return (s16)g_u16(ctx, guest_call(ctx, PSO3_Card_GetDefRecord, card) + RECORD_SPECIES) == 0x0C;
    case 0x09: return (s16)g_u16(ctx, guest_call(ctx, PSO3_Card_GetDefRecord, card) + RECORD_SPECIES) == 0x0D;
    case 0x0A: return (s16)g_u16(ctx, guest_call(ctx, PSO3_Card_GetDefRecord, card) + RECORD_SPECIES) == 0x18;
    case 0x0B: return (s16)g_u16(ctx, guest_call(ctx, PSO3_Card_GetDefRecord, card) + RECORD_SPECIES) == 0x19;
    case 0x0C: return (s16)g_u16(ctx, guest_call(ctx, PSO3_Card_GetDefRecord, card) + RECORD_SPECIES) == 0x1A;
    case 0x0D:  /* species not 0x15/0x17 and the card has ability 0x43 (else false) */
        {
            s32 sp = (s16)g_u16(ctx, guest_call(ctx, PSO3_Card_GetDefRecord, card) + RECORD_SPECIES);
            if (sp != 0x15 && sp != SPECIES_ADDS_STATS) {
                u32 inst = guest_call(ctx, PSO3_Card_GetInstanceId, card);
                if (!guest_call(ctx, PSO3_Card_QueryAbility, g_u32(ctx, server + SERVER_COND_CTX), inst, 0x43, 0, 0, 0))
                    return 0;
            }
            return 1;
        }
    case 0x0E: return (s32)g_s8(ctx, guest_call(ctx, PSO3_Card_GetDefRecord, card) + RECORD_TYPE) == 0
                    || (s32)g_s8(ctx, guest_call(ctx, PSO3_Card_GetDefRecord, card) + RECORD_TYPE) == 1;
    case 0x0F: return (s32)g_s8(ctx, card + ATK_ACTION_COUNT) == 0
                    && (s32)g_s8(ctx, card + CARD_DEF_COUNT) == 0;
    case 0x10: return guest_call(ctx, PSO3_Card_HasPassThroughEffect,
                                 g_u32(ctx, server + SERVER_COND_CTX),
                                 guest_call(ctx, PSO3_Card_GetInstanceId, card)) ? 1 : 0;
    case 0x11:  /* card's AP (card+0x1D8) equals handle7's AP (or, unresolved, its record AP) */
        {
            u32 h = guest_call(ctx, PSO3_Ctx_GetCardByHandle, server, handle7);
            s16 mine = (s16)g_u16(ctx, card + CARD_STAT_A);
            s32 other = -1;
            if (!h) {
                u32 rec = guest_call(ctx, PSO3_Card_GetRecordByIdResolved, server, handle7);
                if (rec) other = (s32)g_s8(ctx, rec + RECORD_AP_VALUE);
            } else {
                other = (s32)(s16)g_u16(ctx, h + CARD_STAT_A);
            }
            return other == mine;
        }
    case 0x12:  /* some action target is a Story Character (record type 0,1) */
        for (u32 p = action + ACTION_TARGETS; (s16)g_u16(ctx, p) != -1; p += 2) {
            u32 h = guest_call(ctx, PSO3_Ctx_GetCardByHandle, server, (u32)(s32)(s16)g_u16(ctx, p));
            if (h) {
                s32 t = (s32)g_s8(ctx, guest_call(ctx, PSO3_Card_GetDefRecord, h) + RECORD_TYPE);
                if (t == 0 || t == 1) return 1;
            }
        }
        return 0;
    case 0x13:  /* the card has ability 0x0B */
        return guest_call(ctx, PSO3_Card_QueryAbility, g_u32(ctx, server + SERVER_COND_CTX),
                          guest_call(ctx, PSO3_Card_GetInstanceId, card), 0x0B, 0, 0, 0) ? 1 : 0;
    case 0x14:  /* the card has ability 0x1C */
        return guest_call(ctx, PSO3_Card_QueryAbility, g_u32(ctx, server + SERVER_COND_CTX),
                          guest_call(ctx, PSO3_Card_GetInstanceId, card), 0x1C, 0, 0, 0) ? 1 : 0;
    case 0x15:  /* the card's attack bits hold the handle7 player's bit (table 0x8047B314) */
        {
            s16 player = (s16)guest_call(ctx, PSO3_CardHandle_GetPlayerIndex, handle7);
            if (player == -1) return 0;
            return guest_call(ctx, PSO3_BitSet_TestAt24, card + ATK_AP,
                              g_u32(ctx, PSO3_PLAYER_BIT_TABLE_HI + (u32)player * 4)) ? 1 : 0;
        }
    case 0x16:  /* the same with the other table (0x8047B324) */
        {
            s16 player = (s16)guest_call(ctx, PSO3_CardHandle_GetPlayerIndex, handle7);
            if (player == -1) return 0;
            return guest_call(ctx, PSO3_BitSet_TestAt24, card + ATK_AP,
                              g_u32(ctx, PSO3_PLAYER_BIT_TABLE_LO + (u32)player * 4)) ? 1 : 0;
        }
    }
    return 0;
}
