/* state.c - the attack state and the defense state inside a live card (see port.h for the rules of a port, layout.h for the offsets). */
#include "port.h"
#include "layout.h"
#include <string.h>

/* These are the game's functions at 0x8024E558..0x8024E9E8. Each gets a pointer to one of the two
 * blocks (not to the card): the ATTACK STATE at card+0x5C or the DEFENSE STATE at card+0x15C.
 * The name list calls several of them by what the code looks like ("BitSet_SetAt24",
 * "List_Append36Short"); port.c keeps those names, the functions here say what they do. */

/* ---- defense state ---- */
void port_Def_TestBits(CPUState* ctx) { ctx->gpr[3] = (g_u32(ctx, ctx->gpr[3] + DS_BITS) & ctx->gpr[4]) != 0; }
void port_Def_ClearBits(CPUState* ctx) { g_w32(ctx, ctx->gpr[3] + DS_BITS, g_u32(ctx, ctx->gpr[3] + DS_BITS) & ~ctx->gpr[4]); }
void port_Def_SetBits(CPUState* ctx) { g_w32(ctx, ctx->gpr[3] + DS_BITS, g_u32(ctx, ctx->gpr[3] + DS_BITS) | ctx->gpr[4]); }

/* (defense state, defense card id, card, attacker instance): one more defense card, at most 8;
 * the state is stamped with the server's turn value */
void port_Def_AddDefenseCard(CPUState* ctx) {
    const u32 ds = ctx->gpr[3], id = ctx->gpr[4], card = ctx->gpr[5], against = ctx->gpr[6];
    port_frame_enter(ctx, 0x10);
    if ((int16_t)id != -1 && g_s8(ctx, ds + DS_DEFENSE_COUNT) < 8) {
        g_w16(ctx, ds + DS_DEFENSE_CARDS + (u32)g_s8(ctx, ds + DS_DEFENSE_COUNT) * 2, id);
        g_w16(ctx, ds + DS_DEFENSE_AGAINST + (u32)g_s8(ctx, ds + DS_DEFENSE_COUNT) * 2, against);
        g_w8(ctx, ds + DS_DEFENSE_COUNT, g_u8(ctx, ds + DS_DEFENSE_COUNT) + 1);
        g_w8(ctx, ds + DS_TURN_STAMP, guest_call(ctx, PSO3_Object_GetSigned40, g_u32(ctx, card + CARD_SERVER)));
    }
    port_frame_leave(ctx, 0x10);
}

/* (defense state, attacker instance): one more attacker, at most 0x24 */
void port_Def_AddAttacker(CPUState* ctx) {
    const u32 ds = ctx->gpr[3], id = ctx->gpr[4];
    s32 n = g_s8(ctx, ds + DS_ATTACKER_COUNT);
    if ((int16_t)id == -1 || n >= 0x24) return;
    g_w8(ctx, ds + DS_ATTACKER_COUNT, (u32)n + 1);
    g_w16(ctx, ds + DS_ATTACKERS + (u32)n * 2, id);
}

void port_Def_ClearDefenseCards(CPUState* ctx) {
    const u32 ds = ctx->gpr[3];
    for (u32 i = 0; i < 8; i++) {
        g_w16(ctx, ds + DS_DEFENSE_CARDS + i * 2, 0xFFFF);
        g_w16(ctx, ds + DS_DEFENSE_AGAINST + i * 2, 0xFFFF);
    }
    g_w8(ctx, ds + DS_DEFENSE_COUNT, 0);
}

void port_Def_ClearAttackers(CPUState* ctx) {
    const u32 ds = ctx->gpr[3];
    for (u32 i = 0; i < 0x24; i++) g_w16(ctx, ds + DS_ATTACKERS + i * 2, 0xFFFF);
    g_w8(ctx, ds + DS_ATTACKER_COUNT, 0);
}

/* (defense state): owner -1, both lists empty, totals and bits 0 */
void port_Def_Reset(CPUState* ctx) {
    const u32 ds = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    g_w16(ctx, ds + DS_OWNER, 0xFFFF);
    guest_call(ctx, PSO3_Def_ClearDefenseCards, ds);
    guest_call(ctx, PSO3_Def_ClearAttackers, ds);
    g_w8(ctx, ds + DS_DEFENSE_TOTAL, 0);
    g_w8(ctx, ds + DS_DEFENSE_BONUS, 0);
    g_w32(ctx, ds + DS_BITS, 0);
    g_w8(ctx, ds + DS_INCOMING_POWER, 0);
    port_frame_leave(ctx, 0x10);
}

void port_Def_ResetAndZero(CPUState* ctx) {
    const u32 ds = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_memset, ds, 0, 4);
    guest_call(ctx, PSO3_CardRef_Reset, ds);
    g_w16(ctx, ds + DS_OWNER, 0xFFFF);
    port_frame_leave(ctx, 0x10);
    ctx->gpr[3] = ds;
}

/* ---- attack state ---- */
void port_Atk_TestBits(CPUState* ctx) { ctx->gpr[3] = (g_u32(ctx, ctx->gpr[3] + AS_BITS) & ctx->gpr[4]) != 0; }
void port_Atk_ClearBits(CPUState* ctx) { g_w32(ctx, ctx->gpr[3] + AS_BITS, g_u32(ctx, ctx->gpr[3] + AS_BITS) & ~ctx->gpr[4]); }
void port_Atk_SetBits(CPUState* ctx) { g_w32(ctx, ctx->gpr[3] + AS_BITS, g_u32(ctx, ctx->gpr[3] + AS_BITS) | ctx->gpr[4]); }

/* (attack state, card): stamp the state with the server's turn value */
void port_Atk_StampTurn(CPUState* ctx) {
    const u32 as = ctx->gpr[3], card = ctx->gpr[4];
    port_frame_enter(ctx, 0x10);
    g_w8(ctx, as + AS_TURN_STAMP, guest_call(ctx, PSO3_Object_GetSigned40, g_u32(ctx, card + CARD_SERVER)));
    port_frame_leave(ctx, 0x10);
}

/* (attack state): may the declared attack run? Not if it already has (bit 4); else if it has targets */
void port_Atk_CanExecute(CPUState* ctx) {
    const u32 as = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    u32 r = guest_call(ctx, PSO3_BitSet_TestAt24, as, 4) ? 0 : g_s8(ctx, as + AS_TARGET_COUNT) != 0;
    port_frame_leave(ctx, 0x10);
    ctx->gpr[3] = r;
}

/* (attack state, server): the action is physical (kind 1) unless one of its action cards has
 * species 0x20, 0x21 or 0x24 - then it is a technique (kind 2) */
void port_Atk_ClassifyAction(CPUState* ctx) {
    const u32 as = ctx->gpr[3], server = ctx->gpr[4];
    port_frame_enter(ctx, 0x20);
    g_w8(ctx, as + AS_ACTION_KIND, 1);
    for (s32 i = 0; i < g_s8(ctx, as + AS_ACTION_COUNT); i++) {
        s32 id = g_s16(ctx, as + AS_ACTION_CARDS + (u32)i * 2);
        if (id == -1) continue;
        u32 rec = guest_call(ctx, PSO3_Card_GetRecordByIdResolved, server, (u32)id);
        if (!rec) continue;
        s32 species = g_s16(ctx, rec + RECORD_SPECIES);
        if (species == SPECIES_TECHNIQUE_A || species == SPECIES_TECHNIQUE_B || species == SPECIES_TECHNIQUE_C) {
            g_w8(ctx, as + AS_ACTION_KIND, 2);
            break;
        }
    }
    port_frame_leave(ctx, 0x20);
}

/* (attack state, action card id, -, server): the card joins the action (no id: none), the state
 * gets bit 8 "action declared" and the turn stamp */
void port_Atk_AddActionCard(CPUState* ctx) {
    const u32 as = ctx->gpr[3], id = ctx->gpr[4], server = ctx->gpr[6];
    port_frame_enter(ctx, 0x10);
    if ((int16_t)id != -1) {
        s32 n = g_s8(ctx, as + AS_ACTION_COUNT);
        g_w8(ctx, as + AS_ACTION_COUNT, (u32)n + 1);
        g_w16(ctx, as + AS_ACTION_CARDS + (u32)(n * 2), id);
    }
    guest_call(ctx, PSO3_BitSet_SetAt24, as, 8);
    g_w8(ctx, as + AS_TURN_STAMP, guest_call(ctx, PSO3_Object_GetSigned40, server));
    port_frame_leave(ctx, 0x10);
}

/* (attack state, target instance): one more target, at most 0x24 */
void port_Atk_AddTarget(CPUState* ctx) {
    const u32 as = ctx->gpr[3], id = ctx->gpr[4];
    s32 n = g_s8(ctx, as + AS_TARGET_COUNT);
    if ((int16_t)id == -1 || n >= 0x24) return;
    g_w8(ctx, as + AS_TARGET_COUNT, (u32)n + 1);
    g_w16(ctx, as + AS_TARGETS + (u32)n * 2, id);
}

void port_Atk_ClearTargets(CPUState* ctx) {
    const u32 as = ctx->gpr[3];
    g_w8(ctx, as + AS_TARGET_COUNT, 0);
    for (u32 i = 0; i < 0x24; i++) g_w16(ctx, as + AS_TARGETS + i * 2, 0xFFFF);
}

enum { AS_BYTE_20 = 0x20, AS_BYTE_21 = 0x21 };   /* unnamed bytes cleared by ZeroPower */

/* (attack state): AP, TP, bonuses, power and bytes +0x20, +0x21 become 0; hit count and multiplier 1 */
void port_Atk_ZeroPower(CPUState* ctx) {
    const u32 as = ctx->gpr[3];
    g_w8(ctx, as + AS_AP, 0);
    g_w8(ctx, as + AS_TP, 0);
    g_w8(ctx, as + AS_AP_BONUS, 0);
    g_w8(ctx, as + AS_TP_BONUS, 0);
    g_w8(ctx, as + AS_BYTE_20, 0);
    g_w8(ctx, as + AS_BYTE_21, 0);
    g_w8(ctx, as + AS_POWER, 0);
    g_w8(ctx, as + AS_HIT_COUNT, 1);
    g_w8(ctx, as + AS_MULTIPLIER, 1);
}

/* (attack state): everything back to "no action" */
void port_Atk_Reset(CPUState* ctx) {
    const u32 as = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    g_w16(ctx, as + AS_FIELD_6, 0xFFFF);
    g_w16(ctx, as + AS_OWNER, 0xFFFF);
    g_w8(ctx, as + AS_ACTION_KIND, 0);
    g_w32(ctx, as + AS_BITS, 0);
    g_w8(ctx, as + AS_TURN_STAMP, 0xFF);
    g_w8(ctx, as + AS_QUEUE_INDEX, 0xFF);
    guest_call(ctx, PSO3_Atk_ZeroPower, as);
    guest_call(ctx, PSO3_Record_InitPlus28, as);
    g_w8(ctx, as + AS_ACTION_COUNT, 0);
    for (u32 i = 0; i < 8; i++) g_w16(ctx, as + AS_ACTION_CARDS + i * 2, 0xFFFF);
    port_frame_leave(ctx, 0x10);
}

void port_Atk_ResetAndZero(CPUState* ctx) {
    const u32 as = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_memset, as, 0, 4);
    guest_call(ctx, PSO3_CardState_Reset, as);
    port_frame_leave(ctx, 0x10);
}

/* (pointer): 0x9C bytes of zero (original: 0x8024E558) */
void port_Mem_Zero9C(CPUState* ctx) {
    const u32 p = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    u32 r = guest_call(ctx, PSO3_memset, p, 0, 0x9C);
    port_frame_leave(ctx, 0x10);
    ctx->gpr[3] = r;
}

/* ---- the battle player's per-card state record ---- */

/* in_kind(k): the card kinds most status / assist bits apply to - kind 0 or 7..14 */
static int in_kind(s32 k) { return k == 0 || (k >= 7 && k < 0xF); }

/* Offsets used by ComputeCardState and the Story Character code below. */
enum {
    /* card slot (the `slot` argument; copied by port_CardSlotState_Copy) */
    CSLOT_CARD_REF = 0x00,     /* s16: the slot's card reference (-1 = empty) */
    CSLOT_FIELD_2 = 0x02,      /* s16: copied to out +0x1C */
    CSLOT_FLAGS = 0x04,        /* u32: copied to the state's flags */
    CSLOT_BYTE_8 = 0x08,       /* position bytes copied to out +0x19..+0x1B */
    CSLOT_BYTE_9 = 0x09,
    CSLOT_TABLE_INDEX = 0x0A,  /* s8: index for BattleSlotTable_Get */
    CSLOT_BYTE_E = 0x0E,       /* copied to out +0x20 */
    /* live card (the `live` argument) */
    LIVE_ROLE_BYTE = 0x03,     /* copied to out +0x16 when (live +0x24 & 0xC) == 8 */
    LIVE_BYTE_22 = 0x22,
    LIVE_BYTE_23 = 0x23,
    LIVE_STATUS_FLAGS = 0x24,
    LIVE_STATUS_SLOTS = 0x70,  /* 9 status slots of 0x10 bytes: s8 code +0, s8 value +1, u8 flag +2 */
    LIVE_STATUS_STRIDE = 0x10,
    /* battle player object */
    PLAYER_VTABLE = 0x08,
    PLAYER_VFUNC_58 = 0x58,
    /* player block (Battle_GetPlayerBlock38) */
    PBLOCK_SC_CARD = 0x4C,     /* s16: the Story Character card */
    PBLOCK_SC_VALUE = 0x4E,    /* u8: the Story Character value byte */
    PBLOCK_SC_VALUE_HI = 0x4F, /* s8 */
    /* card record */
    REC_ABILITY_CODE = 0xC8,   /* u8 x3, 0x20 apart */
    REC_ABILITY_ALT = 0xD9,    /* s8 x3, 0x20 apart: 0x61 cancels the bit */
    REC_ABILITY_STRIDE = 0x20,
    /* player block fields (self + player * PLAYER_BLOCK_STRIDE) */
    PLAYER_FLAGS = 0x248,      /* u32: player flags; the value 1 is tested here */
    /* card state record (the `out` argument): fields beyond the CARDSTATE_* list in layout.h */
    CARDSTATE_ROLE_BYTE = 0x16,   /* from the live card's role byte */
    CARDSTATE_EXTRA_BYTE = 0x18,  /* from the extra argument +7 */
    CARDSTATE_POS_BYTE_0 = 0x19,  /* the slot's three position bytes */
    CARDSTATE_POS_BYTE_1 = 0x1A,
    CARDSTATE_POS_BYTE_2 = 0x1B,
    CARDSTATE_SLOT_FIELD_2 = 0x1C,
    CARDSTATE_LIVE_BYTE_23 = 0x1D,
    CARDSTATE_LIVE_BYTE_22 = 0x1E,
    CARDSTATE_MOVE_POINTS = 0x1F,
    CARDSTATE_SLOT_BYTE_E = 0x20,
};

/* PSO3_BattlePlayer_ComputeCardState(self, out, slot, live, ref, -, extra) (original: 0x801EC26C).
 * Fills one 0x4C-byte card state record (`out`; its player +0 and kind +1 are already set) for a
 * card of the battle player object `self`: the card reference from the slot (or, for an empty
 * Story Character slot, the player block's card +0x4C), the card's id / type, the slot's bytes,
 * the live card's bytes and move points (`live` may be 0), then the state bits +0x28: pass-through,
 * the sorted-id table, the assist list's codes 0x17..0x42, the live card's status slots (or, with no
 * live card, the record's own three ability codes) through the code -> bit tables, each bit with a
 * s8 value at +0x2C + bit number. Ends with the Story Character's +0x2C byte and the slot's three
 * position bytes. Argument r8 is unused. */
void port_BattlePlayer_ComputeCardState(CPUState* ctx) {
    const u32 self = ctx->gpr[3], out = ctx->gpr[4], slot = ctx->gpr[5], live = ctx->gpr[6], ref = ctx->gpr[7];
    const u32 extra = ctx->gpr[9];
    port_frame_enter(ctx, 0x40);
    const u32 ref_rec = guest_call(ctx, PSO3_Battle_GetCardRecordForPlayer,
                                   guest_call(ctx, PSO3_CardRef_ToCardId, (u32)g_s16(ctx, ref)), 0xFFFFFFFFu);
    u32 cref = (u32)g_s16(ctx, slot + CSLOT_CARD_REF);
    if ((s32)cref == -1 && g_u8(ctx, out + CARDSTATE_KIND) == 0xF) {   /* an empty Story Character slot */
        const u32 pl = (u32)g_s8(ctx, out + CARDSTATE_PLAYER);
        if (g_s16(ctx, guest_call(ctx, PSO3_Battle_GetPlayerBlock38, pl) + PBLOCK_SC_CARD) != -1) {
            const u32 b = guest_call(ctx, PSO3_Battle_GetPlayerBlock38, pl);
            port_branch("ccs empty SC slot");
            cref = guest_call(ctx, PSO3_Card_SetHighNibble, (u32)g_s8(ctx, out + CARDSTATE_PLAYER), (u32)g_s16(ctx, b + PBLOCK_SC_CARD));
        }
    }
    const u32 rec = guest_call(ctx, PSO3_Battle_GetCardRecordForPlayer, guest_call(ctx, PSO3_CardRef_ToCardId, cref),
                               0xFFFFFFFFu);
    if ((int16_t)cref == -1 || rec == 0) goto done;
    g_w16(ctx, out + CARDSTATE_CARD_REF, cref);
    g_w8(ctx, out + CARDSTATE_SLOT_FIELD_2, (u32)g_s16(ctx, slot + CSLOT_FIELD_2));
    g_w8(ctx, out + CARDSTATE_SLOT_BYTE_E, g_u8(ctx, slot + CSLOT_BYTE_E));
    g_w32(ctx, out + CARDSTATE_FLAGS, g_u32(ctx, slot + CSLOT_FLAGS));
    if (live) {
        g_w8(ctx, out + CARDSTATE_LIVE_BYTE_22, g_u8(ctx, live + LIVE_BYTE_22));
        g_w8(ctx, out + CARDSTATE_LIVE_BYTE_23, g_u8(ctx, live + LIVE_BYTE_23));
        const u32 ctl = guest_call(ctx, PSO3_GetBattleController4414);
        g_w8(ctx, out + CARDSTATE_MOVE_POINTS, guest_call(ctx, PSO3_Card_GetMovePoints, ctl, (u32)g_s16(ctx, slot + CSLOT_CARD_REF)));
    }
    if (ref_rec && (g_u32(ctx, ref + 4) & 2))
        g_w32(ctx, out + CARDSTATE_FLAGS, g_u32(ctx, out + CARDSTATE_FLAGS) | 2);
    g_w16(ctx, out + CARDSTATE_CARD_ID, g_u32(ctx, rec));
    g_w16(ctx, out + CARDSTATE_TYPE, (u32)g_s8(ctx, rec + RECORD_TYPE));
    g_w32(ctx, out + CARDSTATE_BITS, 0);
    if (in_kind(g_s8(ctx, out + CARDSTATE_KIND))) {
        ctx->gpr[12] = g_u32(ctx, g_u32(ctx, self + PLAYER_VTABLE) + PLAYER_VFUNC_58);      /* self's virtual +0x58 */
        const u32 v = guest_call(ctx, ctx->gpr[12], self);
        if (guest_call(ctx, PSO3_Card_HasPassThroughEffect, v, (u32)g_s16(ctx, out + CARDSTATE_CARD_REF)) != 0)
        { port_branch("ccs pass-through"); g_w32(ctx, out + CARDSTATE_BITS, g_u32(ctx, out + CARDSTATE_BITS) | 0x20000); }
        if (guest_call(ctx, PSO3_Table_ContainsSortedId, ref_rec) != 0 && g_u8(ctx, rec + RECORD_TYPE) == 2)
        { port_branch("ccs sorted id 0x200"); g_w32(ctx, out + CARDSTATE_BITS, g_u32(ctx, out + CARDSTATE_BITS) | 0x200); }
    }
    const s32 n = (s32)guest_call(ctx, PSO3_AssistList_GetCountGlobal, (u32)g_s8(ctx, out + CARDSTATE_PLAYER));
    for (s32 i = 0; i < n; i++) {
        const s32 code = (s32)guest_call(ctx, PSO3_AssistList_GetEffectCodeAtGlobal, (u32)i);
        const s32 k = g_s8(ctx, out + CARDSTATE_KIND);
        u32 bit = 0;
        switch (code) {
        case 0x17: if (in_kind(k)) bit = 0x10000000; break;
        case 0x19: if (k >= 7 && k < 0xF) bit = 0x20000000; break;
        case 0x1A:
            if (g_u8(ctx, rec + RECORD_TYPE) == 5 && !(k >= 1 && k < 7) && !(g_s32(ctx, rec) == 0x10C && k == 0xF))
                bit = 0x40000000;
            break;
        case 0x1B: if (in_kind(k)) bit = 0x20; break;
        case 0x1D: if (in_kind(k)) bit = 0x80000000; break;
        case 0x42: if (k >= 1 && k < 7) bit = 0x40000000; break;
        default: break;
        }
        if (bit) { port_branch("ccs assist bit"); g_w32(ctx, out + CARDSTATE_BITS, g_u32(ctx, out + CARDSTATE_BITS) | bit); }
    }
    if (live) {
        g_w8(ctx, out + CARDSTATE_ROLE_BYTE, (g_u32(ctx, live + LIVE_STATUS_FLAGS) & 0xC) == 8 ? g_u8(ctx, live + LIVE_ROLE_BYTE) : 0);
    }
    if (extra) g_w8(ctx, out + CARDSTATE_EXTRA_BYTE, g_u8(ctx, extra + 7));
    if (live) {                                          /* the live card's 9 status slots (0x10 apart at +0x70) */
        for (u32 s = 0; s < 9; s++) {
            const u32 p = live + s * LIVE_STATUS_STRIDE;
            s32 val = g_s8(ctx, p + LIVE_STATUS_SLOTS + 1);
            const s32 code = g_s8(ctx, p + LIVE_STATUS_SLOTS);
            if (val == 0 && g_u8(ctx, p + LIVE_STATUS_SLOTS + 2) == 1) val = -1;
            if (code == 0) continue;
            for (u32 e = 0; e < 0x1B; e++) {
                const u32 E = GAME_CARDSTATE_LIVE_BITS + e * 0xC;
                if (code != g_s32(ctx, E)) continue;
                if (g_u32(ctx, E + 8) != 0 && val <= 0) continue;
                const u32 b = guest_call(ctx, PSO3_Bits_ScanForward, g_u32(ctx, E + 4));
                const u32 m = g_u32(ctx, E + 4);
                port_branch("ccs live status match");
                if ((g_u32(ctx, out + CARDSTATE_BITS) & m) == 0 || g_s8(ctx, out + b + CARDSTATE_VALUES) < val) {
                    g_w32(ctx, out + CARDSTATE_BITS, g_u32(ctx, out + CARDSTATE_BITS) | m);
                    g_w8(ctx, out + b + CARDSTATE_VALUES, (u32)val);
                }
            }
        }
    } else {                                             /* no live card: the record's three ability codes */
        for (u32 j = 0; j < 3; j++) {
            const u32 code = g_u8(ctx, rec + REC_ABILITY_CODE + j * REC_ABILITY_STRIDE);
            const u32 cr = guest_call(ctx, PSO3_Battle_GetCardRecordForPlayer,
                                      guest_call(ctx, PSO3_CardRef_ToCardId, (u32)g_s16(ctx, slot + CSLOT_CARD_REF)), 0xFFFFFFFFu);
            if (code == 0) continue;
            for (u32 e = 0; e < 4; e++) {
                const u32 E = GAME_CARDSTATE_RECORD_BITS + e * 0xC;
                if ((s32)code != g_s32(ctx, E)) continue;
                if (g_u32(ctx, E + 8) != 0 && cr != 0 && g_s8(ctx, cr + REC_ABILITY_ALT + j * REC_ABILITY_STRIDE) == 0x61) continue;
                port_branch("ccs record ability bit");
                g_w32(ctx, out + CARDSTATE_BITS, g_u32(ctx, out + CARDSTATE_BITS) | g_u32(ctx, E + 4));
                const u32 b = guest_call(ctx, PSO3_Bits_ScanForward, g_u32(ctx, E + 4));
                g_w8(ctx, out + b + CARDSTATE_VALUES, 0xFF);
            }
        }
    }
    if (g_u8(ctx, out + CARDSTATE_KIND) == 0xF) {          /* the Story Character's value byte +0x2C */
        const u32 pl = (u32)g_s8(ctx, out + CARDSTATE_PLAYER);
        if (guest_call(ctx, PSO3_Battle_IsPlayerActive, pl) != 0 && guest_call(ctx, PSO3_Battle_GetPlayerBlock38, pl) != 0) {
            if (g_s8(ctx, guest_call(ctx, PSO3_Battle_GetPlayerBlock38, pl) + PBLOCK_SC_VALUE_HI) > 0 ||
                g_u8(ctx, guest_call(ctx, PSO3_Battle_GetPlayerBlock38, pl) + PBLOCK_SC_VALUE) == 0x5A)
                g_w8(ctx, out + CARDSTATE_VALUES, 0);
            else
                g_w8(ctx, out + CARDSTATE_VALUES, g_u8(ctx, guest_call(ctx, PSO3_Battle_GetPlayerBlock38, pl) + PBLOCK_SC_VALUE));
        }
    }
    {
        const s32 k = g_s8(ctx, out + CARDSTATE_KIND);
        if (k != 0 && (g_u32(ctx, self + (u32)(g_s8(ctx, out + CARDSTATE_PLAYER) * PLAYER_BLOCK_STRIDE) + PLAYER_FLAGS) != 1 ||
                       k < 7 || k >= 0xF))
            goto done;
        g_w8(ctx, out + CARDSTATE_POS_BYTE_0, g_u8(ctx, slot + CSLOT_BYTE_8));
        g_w8(ctx, out + CARDSTATE_POS_BYTE_1, g_u8(ctx, slot + CSLOT_BYTE_9));
        g_w8(ctx, out + CARDSTATE_POS_BYTE_2, guest_call(ctx, PSO3_BattleSlotTable_Get, (u32)g_s8(ctx, slot + CSLOT_TABLE_INDEX)));
    }
done:
    port_frame_leave(ctx, 0x40);
}

/* PSO3_Card_IsStoryCharOwned(card_id, player) (original: 0x801E9AA4): is this Story Character
 * card (id SC_CARD_ID_MIN..SC_CARD_ID_MAX) owned by this player?  In a card battle the answer is
 * the per-player SC-active flag; outside one, whether the player has a current identity. */
void port_Card_IsStoryCharOwned(CPUState* ctx) {
    const s32 id = (s32)(s16)ctx->gpr[3];
    const s32 player = (s32)ctx->gpr[4];
    ctx->gpr[3] = 0;
    if (id < SC_CARD_ID_MIN || id > SC_CARD_ID_MAX) return;
    if (player < 0 || player >= 4) return;
    if (guest_call(ctx, PSO3_Scene_IsCardBattle))
        ctx->gpr[3] = g_s8(ctx, SC_OWNED_FLAGS + (u32)player) != 0;
    else
        ctx->gpr[3] = guest_call(ctx, PSO3_GetCurrentIdentity, (u32)player) != 0;
}

/* PSO3_Battle_GetCardRecordForPlayer(card_id, player) (original: 0x801E97F0): the card record
 * for a card of this player.  For a Story Character card of a player who owns it, the record is
 * copied into the per-player cache (0x804D6188 + player * 0x128) with the player name pasted at
 * +4 and +0xA0.  Otherwise (or on any null) the raw database record is returned. */
void port_Battle_GetCardRecordForPlayer(CPUState* ctx) {
    const u32 card_id = ctx->gpr[3];
    const s32 player = (s32)ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    if (player < 0 || player >= 4 ||
        !guest_call(ctx, PSO3_Card_IsStoryCharOwned, card_id, (u32)player)) {
        port_frame_leave(ctx, 0x10);
        ctx->gpr[3] = guest_call(ctx, PSO3_CardTable_GetRecordById_Thunk, card_id);
        return;
    }
    const u32 name = guest_call(ctx, PSO3_Battle_GetPlayerName, (u32)player);
    const u32 record = guest_call(ctx, PSO3_CardTable_GetRecordById_Thunk, card_id);
    if (!record || !name) {
        port_frame_leave(ctx, 0x10);
        ctx->gpr[3] = record;
        return;
    }
    const u32 buf = SC_REC_CACHE + (u32)player * SC_REC_CACHE_SIZE;
    guest_call(ctx, PSO3_CardRecord_Copy, buf, record);
    guest_call(ctx, PSO3_strcpy, buf + SC_REC_NAME_OFF, name);
    guest_call(ctx, PSO3_strcpy, buf + 4, name);
    port_frame_leave(ctx, 0x10);
    ctx->gpr[3] = buf;
}

/* PSO3_TCMapFolder_GetSeatOrActivePlayerObj(self, seat) (original: 0x801DF514): the player object
 * for a seat of the map folder.  The folder's active player (+0xDC) must be set; a valid seat
 * (0..3) with a player index at +0xBC+seat*4 that is >= 0 wins, otherwise the active player's
 * object is returned if that player is active (Battle_IsPlayerActive), else 0. */
enum { MAPF_COMMITTED_TARGET = 0xDC, MAPF_COMMITTED_MASK = 0xBC };   /* TCMapFolder: active player; 4 seat ids */
void port_TCMapFolder_GetSeatOrActivePlayerObj(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const s32 seat = (s32)ctx->gpr[4];
    const s32 active = (s32)g_u32(ctx, self + MAPF_COMMITTED_TARGET);
    if (active < 0) { ctx->gpr[3] = 0; return; }
    if (seat >= 0 && seat < 4) {
        const s32 player = (s32)g_u32(ctx, self + MAPF_COMMITTED_MASK + (u32)seat * 4);
        if (player >= 0) {
            ctx->gpr[3] = guest_call(ctx, PSO3_Battle_GetPlayerObj, (u32)player);
            return;
        }
    }
    if (guest_call(ctx, PSO3_Battle_IsPlayerActive, (u32)active))
        ctx->gpr[3] = guest_call(ctx, PSO3_Battle_GetPlayerObj, (u32)active);
    else
        ctx->gpr[3] = 0;
}

/* helpers for the collision ray-triangle test */
static inline u32 f32_bits(f32 v) { union { f32 f; u32 u; } x = { v }; return x.u; }
static f32 vec3_dot(CPUState* ctx, u32 a, u32 b) {
    f64 acc = (f64)(f32)(g_f32(ctx, a) * g_f32(ctx, b));
    ppc_fma(ctx, g_f32(ctx, a + 4), g_f32(ctx, b + 4), acc, true, false, false, &acc);
    ppc_fma(ctx, g_f32(ctx, a + 8), g_f32(ctx, b + 8), acc, true, false, false, &acc);
    return (f32)acc;
}
static void cross3(CPUState* ctx, u32 a, u32 b, u32 out) {
    f32 ax = g_f32(ctx, a), ay = g_f32(ctx, a + 4), az = g_f32(ctx, a + 8);
    f32 bx = g_f32(ctx, b), by = g_f32(ctx, b + 4), bz = g_f32(ctx, b + 8);
    g_w32(ctx, out, f32_bits((f32)(ay * bz - az * by)));
    g_w32(ctx, out + 4, f32_bits((f32)(az * bx - ax * bz)));
    g_w32(ctx, out + 8, f32_bits((f32)(ax * by - ay * bx)));
}
/* collision triangle record (see sys/scene_54.c) and hit record fields */
enum { COLLTRI_V1 = 2, COLLTRI_V2 = 4, COLLTRI_FLAGS = 6, COLLTRI_NORMAL_X = 8, COLLTRI_NORMAL_Y = 0xC,
       COLLTRI_NORMAL_Z = 0x10,
       COLLHIT_NORMAL = 0xC, COLLHIT_FLAGS = 0x18, COLLHIT_SIZE = 0x1C };   /* hit: vec3 point, vec3 normal, u32 flags */
static void store_hit(CPUState* ctx, u32 normal, u32 tri, bool set_found) {
    if (set_found) g_w32(ctx, g_u32(ctx, COLL_FOUND_PTR), 1);
    const u32 rec = g_u32(ctx, COLL_RESULT_PTR);
    guest_call(ctx, PSO3_Vec3_Copy, rec, COLL_HIT_POINT);
    guest_call(ctx, PSO3_Vec3_Copy, rec + COLLHIT_NORMAL, normal);
    g_w32(ctx, rec + COLLHIT_FLAGS, g_u16(ctx, tri + COLLTRI_FLAGS));
}

/* PSO3_Collision_RayTriangle(origin, dir, mask, tri, verts, mode) (original: 0x80027B64).
 * Ray-triangle intersection (Moller-Trumbore style).  Args: r3 = ray origin (Vec3), r4 = ray
 * direction (Vec3), r5 = face-flag mask (u16), r6 = triangle record (u16 vertex indices at
 * +0/+2/+4, u16 face flags at +6, Vec3 normal at +8), r7 = vertex array (Vec3 each 0xC), r8 =
 * result mode (0 = closest hit, 1 = overwrite, 2 = collect up to 0x20, 3 = closest without
 * found-flag).  Returns 1 on hit (or mode-2 full list), 0 otherwise.
 *
 * Float constants (DOL float pool r2): -1e-5 backface epsilon, +1e-5 distance epsilon, 0.0
 * edge-test threshold, 1.0 range upper bound.  Scratch buffers at 0x804A0680.. are the original's
 * static temporaries. */
void port_Collision_RayTriangle(CPUState* ctx) {
    const u32 origin = ctx->gpr[3], dir = ctx->gpr[4];
    const u32 mask = ctx->gpr[5], tri = ctx->gpr[6], verts = ctx->gpr[7];
    const s32 mode = (s32)ctx->gpr[8];
    /* face flags check */
    if (!((u32)g_u16(ctx, tri + COLLTRI_FLAGS) & mask)) { ctx->gpr[3] = 0; return; }
    /* copy triangle normal to the stack local at r1+8 (same as the original) */
    const u32 sp = port_frame_enter(ctx, 0x40);
    (void)sp;
    g_w32(ctx, sp + 8, g_u32(ctx, tri + COLLTRI_NORMAL_X));
    g_w32(ctx, sp + 0xC, g_u32(ctx, tri + COLLTRI_NORMAL_Y));
    g_w32(ctx, sp + 0x10, g_u32(ctx, tri + COLLTRI_NORMAL_Z));
    /* backface test: dot(dir, normal) < -1e-5 */
    f32 dot1 = vec3_dot(ctx, dir, sp + 8);
    if (!(dot1 < -1e-5f)) { port_frame_leave(ctx, 0x40); ctx->gpr[3] = 0; return; }
    /* distance: dot(origin - vertex0, normal) > +1e-5 */
    const u32 v0 = verts + g_u16(ctx, tri) * 12;
    g_w32(ctx, COLL_SCRATCH, f32_bits((f32)(g_f32(ctx, origin) - g_f32(ctx, v0))));
    g_w32(ctx, COLL_SCRATCH + 4, f32_bits((f32)(g_f32(ctx, origin + 4) - g_f32(ctx, v0 + 4))));
    g_w32(ctx, COLL_SCRATCH + 8, f32_bits((f32)(g_f32(ctx, origin + 8) - g_f32(ctx, v0 + 8))));
    f32 dot2 = vec3_dot(ctx, COLL_SCRATCH, sp + 8);
    if (!(dot2 > 1e-5f)) { port_frame_leave(ctx, 0x40); ctx->gpr[3] = 0; return; }
    /* t = -dot2/dot1 (fdivs then fneg, single precision); valid range [0, 1] */
    f32 dot2f = (f32)dot2, dot1f = (f32)dot1;
    f64 t = (f64)(f32)(-(dot2f / dot1f));
    if (t > 1.0f || t < 0.0f) { port_frame_leave(ctx, 0x40); ctx->gpr[3] = 0; return; }
    /* hit point = origin + dir * t */
    {
        f64 r;
        ppc_fma(ctx, g_f32(ctx, dir), t, g_f32(ctx, origin), true, false, false, &r);
        g_w32(ctx, COLL_HIT_POINT, f32_bits((f32)r));
        ppc_fma(ctx, g_f32(ctx, dir + 4), t, g_f32(ctx, origin + 4), true, false, false, &r);
        g_w32(ctx, COLL_HIT_POINT + 4, f32_bits((f32)r));
        ppc_fma(ctx, g_f32(ctx, dir + 8), t, g_f32(ctx, origin + 8), true, false, false, &r);
        g_w32(ctx, COLL_HIT_POINT + 8, f32_bits((f32)r));
    }
    /* edge vectors: vi - hit (original Vec3_Sub(hit, vi, buf) gives vi - hit) */
    const u32 v1 = verts + g_u16(ctx, tri + COLLTRI_V1) * 12;
    const u32 v2 = verts + g_u16(ctx, tri + COLLTRI_V2) * 12;
    guest_call(ctx, PSO3_Vec3_Sub, COLL_HIT_POINT, v0, COLL_SCRATCH);           /* +0x680 = v0-hit */
    guest_call(ctx, PSO3_Vec3_Sub, COLL_HIT_POINT, v1, COLL_SCRATCH + 0x20);    /* +0x6A0 = v1-hit */
    /* edge test 1: ((v0-hit) x (v1-hit)) . normal >= 0 */
    cross3(ctx, COLL_SCRATCH, COLL_SCRATCH + 0x20, COLL_SCRATCH + 0x60);
    f32 test = vec3_dot(ctx, COLL_SCRATCH + 0x60, sp + 8);
    if (!(test >= 0.0f)) { port_frame_leave(ctx, 0x40); ctx->gpr[3] = 0; return; }
    /* edge test 2: ((v1-hit) x (v2-hit)) . normal >= 0 */
    guest_call(ctx, PSO3_Vec3_Sub, COLL_HIT_POINT, v2, COLL_SCRATCH + 0x40);    /* +0x6C0 = v2-hit */
    cross3(ctx, COLL_SCRATCH + 0x20, COLL_SCRATCH + 0x40, COLL_SCRATCH + 0x60);
    test = vec3_dot(ctx, COLL_SCRATCH + 0x60, sp + 8);
    if (!(test >= 0.0f)) { port_frame_leave(ctx, 0x40); ctx->gpr[3] = 0; return; }
    /* edge test 3: ((v2-hit) x (v0-hit)) . normal >= 0 */
    cross3(ctx, COLL_SCRATCH + 0x40, COLL_SCRATCH, COLL_SCRATCH + 0x60);
    test = vec3_dot(ctx, COLL_SCRATCH + 0x60, sp + 8);
    if (!(test >= 0.0f)) { port_frame_leave(ctx, 0x40); ctx->gpr[3] = 0; return; }
    /* result storage by mode */
    const u32 normal = sp + 8;
    switch (mode) {
    case 0: /* closest hit */
        if (!(t < g_f32(ctx, COLL_CLOSEST_T))) break;
        g_w32(ctx, COLL_CLOSEST_T, f32_bits((f32)t));
        store_hit(ctx, normal, tri, true);
        break;
    case 1: /* overwrite */
        store_hit(ctx, normal, tri, true);
        break;
    case 2: { /* collect */
        if (g_u32(ctx, COLL_HIT_COUNT) >= COLL_MAX_HITS) {
            port_frame_leave(ctx, 0x40);
            ctx->gpr[3] = 0;
            return;
        }
        store_hit(ctx, normal, tri, true);
        const u32 cnt = g_u32(ctx, COLL_HIT_COUNT);
        g_w32(ctx, COLL_RESULT_PTR, g_u32(ctx, COLL_RESULT_PTR) + COLLHIT_SIZE);
        g_w32(ctx, COLL_HIT_COUNT, cnt + 1);
        break;
    }
    case 3: /* closest hit, no found-flag */
        if (!(t < g_f32(ctx, COLL_CLOSEST_T))) break;
        g_w32(ctx, COLL_CLOSEST_T, f32_bits((f32)t));
        store_hit(ctx, normal, tri, false);
        break;
    default:
        break;
    }
    port_frame_leave(ctx, 0x40);
    ctx->gpr[3] = 1;
}

/* ---- simple record copies (pure memory copies, documented for the layouts) ---- */

/* PSO3_ActionRec_Copy(dst, src) (original: 0x801ECE78): copy a 0x74-byte action / defense
 * record.  Layout: s16 +0, bytes +2..+7, u32 +8, 9 x 8-byte pairs +0xC..+0x53, four u32 pairs
 * +0x54..+0x73.  This is the record at card+0x15C (the defense state, packet kind 0x4D). */
void port_ActionRec_Copy(CPUState* ctx) {
    memcpy(g_ptr(ctx, ctx->gpr[3]), g_ptr(ctx, ctx->gpr[4]), 0x74);
}

/* PSO3_CardState_Copy(dst, src) (original: 0x801E31E8): copy a 0x100-byte card state record.
 * Layout: 4 bytes +0, two s16 +4/+6, four u32 +8..+0x14, 12 bytes +0x18..+0x23, u32 +0x24,
 * 9 x 8-byte pairs +0x28..+0x6F, 18 x 8-byte pairs +0x70..+0xFF. */
void port_CardState_Copy(CPUState* ctx) {
    memcpy(g_ptr(ctx, ctx->gpr[3]), g_ptr(ctx, ctx->gpr[4]), 0x100);
}

/* PSO3_Struct60_Copy(dst, src) (original: 0x8022553C): copy a 0x60-byte struct.  Layout: two
 * u32 +0/+4, two f32 +8/+0xC, u16 +0x10, four u32 +0x14..+0x20, u32 +0x24, 6 x 8-byte pairs
 * +0x28..+0x57, two u32 +0x58/+0x5C. */
void port_Struct60_Copy(CPUState* ctx) {
    /* NOT one memcpy: the original skips the 2 padding bytes at +0x12..+0x13 (after the u16 at
     * +0x10), so the destination's padding must stay as it was */
    const u32 d = ctx->gpr[3], s = ctx->gpr[4];
    u8* dp = g_ptr(ctx, d);
    const u8* sp = g_ptr(ctx, s);
    memcpy(dp, sp, 0x12);
    memcpy(dp + 0x14, sp + 0x14, 0x60 - 0x14);
}

/* CardSlotState fields (named in readability round 3). */
enum {
    SLOTSTATE_FLAGS = 0xC,   /* u32 flag bits of the slot state */
    SD_FLAGS = 0x24,   /* u32 state flags (0x2 = guarding) */
};

/* PSO3_CardSlotState_Copy(dst, src) (original: 0x801EDB50): copy a 0x4C-byte card slot state.
 * Layout: 3 bytes +0..+2, three s16 +4/+6/+8, two u32 +0xC/+0x10, 13 bytes +0x14..+0x20,
 * u32 +0x24, then 9 u32s +0x28..+0x4B (the first copied separately, the rest in an 8-byte-pair
 * loop).  Note the gaps at +3, +0xA..+0xB and +0x21..+0x23 (not copied). */
void port_CardSlotState_Copy(CPUState* ctx) {
    const u32 d = ctx->gpr[3], s = ctx->gpr[4];
    g_w8(ctx, d, g_u8(ctx, s));
    g_w8(ctx, d + 1, g_u8(ctx, s + 1));
    g_w8(ctx, d + 2, g_u8(ctx, s + 2));
    g_w16(ctx, d + 4, g_u16(ctx, s + 4));
    g_w16(ctx, d + 6, g_u16(ctx, s + 6));
    g_w16(ctx, d + 8, g_u16(ctx, s + 8));
    g_w32(ctx, d + SLOTSTATE_FLAGS, g_u32(ctx, s + SLOTSTATE_FLAGS));
    g_w32(ctx, d + 0x10, g_u32(ctx, s + 0x10));
    for (u32 i = 0x14; i <= 0x20; i++)
        g_w8(ctx, d + i, g_u8(ctx, s + i));
    g_w32(ctx, d + SD_FLAGS, g_u32(ctx, s + SD_FLAGS));
    for (u32 i = 0x28; i < 0x4C; i += 4)
        g_w32(ctx, d + i, g_u32(ctx, s + i));
}