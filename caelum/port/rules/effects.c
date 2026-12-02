/* effects.c - a status ends: giving stats back, the persistence test, the sweeps; turn events (see port.h for the rules of a port, layout.h for the offsets). */
#include "port.h"
#include "layout.h"

/* Names local to this file (layout.h has the rest). */
enum {
    EFX_SLOT_COUNT = 9,             /* a card holds 9 status slots */
    EFX_SLOT_SIZE = 0x10,           /* ... of 0x10 bytes each */
    EFX_SLOTS_OFFSET = 0x70,        /* the slots start 0x70 into the card+STATUS_BASE block */

    /* status opcodes (slot + SLOT_OPCODE) */
    EFX_ST_ZERO_A = 0x05,           /* divisors: value -> 0; multipliers: -> 99 */
    EFX_ST_ZERO_B = 0x1C,           /* the same as 0x05 */
    EFX_ST_SWAP_AP_TP = 0x0C,       /* AP and TP swapped */
    EFX_ST_SWAP_AP_HP = 0x0D,       /* AP and HP swapped */
    EFX_ST_SET_99 = 0x12,           /* divisors: value -> 99; multipliers: -> 0 */
    EFX_ST_STEP = 0x15,             /* divisors: value - 1; multipliers: value + 1 */
    EFX_ST_SCALE = 0x28,            /* divisors: value / magnitude; multipliers: value x magnitude */
    EFX_ST_SHIELD_BY_ID = 0x50,     /* shields every card with the card id in its magnitude */
    EFX_ST_MULTIPLY = 0x52,         /* multiplies a value by its byte magnitude */
    EFX_ST_AP_DOWN_A = 0x54,        /* AP - magnitude (can move to another slot) */
    EFX_ST_TP_DOWN_A = 0x55,        /* TP - magnitude (can move to another slot) */
    EFX_ST_SHIELD_SELF = 0x56,      /* shields its own card */
    EFX_ST_AP_DOWN_B = 0x62,        /* AP - magnitude */
    EFX_ST_TP_DOWN_B = 0x63,        /* TP - magnitude */
    EFX_ST_AP_UP = 0x6F,            /* AP + magnitude */
    EFX_ST_TP_UP = 0x70,            /* TP + magnitude */

    EFX_MAX_CARDS = 8,              /* cards in a player's session */
    EFX_MAX_PLAYERS = 4,

    /* hit packet (kind 6, BattlePkt_InitKind06) */
    EFX_PKT_SOURCE = 0x08,          /* s16: the card reference of the source (CardSlotRef at +8) */
    EFX_PKT_CARD = 0x0A,            /* s16: the card instance hit */
    EFX_PKT_FIELD_C = 0x0C,         /* u8 */
    EFX_PKT_KIND = 0x10,            /* u8: 4 = status effect, 8 = die value */
    EFX_PKT_EFFECT = 0x11,          /* u8: the effect (minus the status opcode when a status ended) */
    EFX_PKT_INDEX = 0x12,           /* u8: slot index (optional) */
    EFX_PKT_DIE = 0x13,             /* u8: the die value */
    EFX_PKTKIND_STATUS = 4,
    EFX_PKTKIND_DIE = 8,
    EFX_PKT_EFFECT_SUPPORT = 0x7D,  /* the +5 support bonus */

    /* "who" record of an effect (EffectWho_Clear) */
    EFX_WHO_PLAYER_SLOT = 0,        /* u8: the card's player slot */
    EFX_WHO_KIND = 1,               /* u8: set to 3 */
    EFX_WHO_DIE = 2,                /* u8: the slot's die value */
    EFX_WHO_DIE_USED = 3,           /* u8: set once the effect used the die value */

    EFX_CARD_AP_COPY = 0x7E,        /* u8: the card's AP stat after the effect ran */
    EFX_CARD_TP_COPY = 0x7F,        /* u8: the card's TP stat after the effect ran */

    EFX_ABILITY_SIZE = 0x20,        /* bytes per ability in a card record (record + RECORD_ABILITIES + index * size) */

    /* stack slots (offsets into the frame) */
    EFX_SB_P_OUT = 8,               /* ApplySupportBonus: out value */
    EFX_SB_PACKET = 0xC,            /* ApplySupportBonus: hit packet */
    EFX_SE_WHO = 0x08,              /* ApplySlotEffect: who record */
    EFX_SE_ENTRY = 0x10,
    EFX_SE_PACKET_C = 0x20,         /* hit packets */
    EFX_SE_PACKET_B = 0x34,
    EFX_SE_PACKET_A = 0x48,
    EFX_SE_VARS = 0x5C,             /* ability variables */
};

/* cut a stat to -99..99 */
static s32 clamp99(s32 v) { return v > 99 ? 99 : v < -99 ? -99 : v; }

/* (slot): an empty status slot - all zero, source and target -1 (original: 0x802391BC) */
void port_StatusSlot_Clear(CPUState* ctx) {
    const u32 slot = ctx->gpr[3];
    for (u32 i = 0; i < 0x10; i++) g_w8(ctx, slot + i, 0);
    g_w16(ctx, slot + SLOT_SOURCE, 0xFFFF);
    g_w16(ctx, slot + SLOT_TARGET, 0xFFFF);
}

static void stat_add(CPUState* ctx, u32 rules, u32 card, u32 inst, u32 field, u32 code, s32 delta) {
    guest_call(ctx, PSO3_Card_NotifyStatChange, rules, card, inst, code, (u32)delta, 0, 0);
    g_w16(ctx, card + field, (u32)(g_s16(ctx, card + field) + delta));
    if (g_s16(ctx, card + field) < 0) g_w16(ctx, card + field, 0);
}

/* PSO3_CardAbility_RemoveEffect(rules, status slot or 0, card) (original: 0x80243924) -> 1 (0
 * without a slot).
 *
 * The slot is emptied, and a status that changed a stat (slot flag 2) gives it back; the clients
 * are told of each stat change. By status (m = the slot's magnitude, cut to +-99):
 *   0x0C  AP and TP are swapped back
 *   0x0D  AP and HP are swapped back (HP set, then the card may be destroyed)
 *   0x54  AP - m      0x62  AP - m      0x6F  AP + m        (never below 0)
 *   0x55  TP - m      0x63  TP - m      0x70  TP + m
 * For 0x54 / 0x55 the original first asks PSO3_Card_FindBestStatusSlot_BROKEN for another slot
 * with the same status to move the magnitude to; that function always answers 0, so the stat
 * is always given back. */
void port_CardAbility_RemoveEffect(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], slot = ctx->gpr[4], card = ctx->gpr[5];
    port_frame_enter(ctx, 0x20);
    if (!slot) { port_frame_leave(ctx, 0x20); ctx->gpr[3] = 0; return; }
    const s32 m = clamp99(g_s16(ctx, slot + SLOT_MAGNITUDE));
    const s32 status = g_s8(ctx, slot + SLOT_OPCODE);
    const int gives_back = (g_u8(ctx, slot + SLOT_FLAGS) & 2) != 0;
    const u32 inst = guest_call(ctx, PSO3_Card_GetInstanceId, card);
    /* empty the slot first; the stat is given back from the values read above */
    guest_call(ctx, PSO3_StatusSlot_Clear, slot);

    if (status == EFX_ST_AP_DOWN_A || status == EFX_ST_TP_DOWN_A) {
        u32 other = guest_call(ctx, PSO3_Card_FindBestStatusSlot_BROKEN, card, (u32)status);
        if (gives_back) {
            if (other) g_w16(ctx, other + SLOT_MAGNITUDE, (u32)clamp99(g_s16(ctx, other + SLOT_MAGNITUDE) + m));
            else if (status == EFX_ST_AP_DOWN_A) stat_add(ctx, rules, card, inst, CARD_AP_STAT, STATCHANGE_AP, -m);
            else stat_add(ctx, rules, card, inst, CARD_TP_STAT, STATCHANGE_TP, -m);
        }
    } else if (gives_back) {
        switch (status) {
        case EFX_ST_SWAP_AP_TP: {
            port_branch("RemoveEffect: AP/TP swap undone");
            s32 ap = clamp99(g_s16(ctx, card + CARD_AP_STAT)), tp = clamp99(g_s16(ctx, card + CARD_TP_STAT));
            guest_call(ctx, PSO3_Card_NotifyStatChange, rules, card, inst, STATCHANGE_AP, (u32)(tp - ap), 0, 0);
            guest_call(ctx, PSO3_Card_NotifyStatChange, rules, card, inst, STATCHANGE_TP,
                       (u32)(ap - clamp99(g_s16(ctx, card + CARD_TP_STAT))), 0, 0);
            g_w16(ctx, card + CARD_AP_STAT, (u32)tp);
            g_w16(ctx, card + CARD_TP_STAT, (u32)ap);
            break;
        }
        case EFX_ST_SWAP_AP_HP: {
            port_branch("RemoveEffect: AP/HP swap undone");
            s32 ap = clamp99(g_s16(ctx, card + CARD_AP_STAT)), hp;
            if ((s32)guest_call(ctx, PSO3_Card_GetHP, card) > 99) hp = 99;
            else if ((s32)guest_call(ctx, PSO3_Card_GetHP, card) < -99) hp = -99;
            else hp = (s32)guest_call(ctx, PSO3_Card_GetHP, card);
            if (ap == hp) break;
            guest_call(ctx, PSO3_Card_NotifyStatChange, rules, card, inst, STATCHANGE_AP, (u32)(hp - ap), 0, 0);
            guest_call(ctx, PSO3_Card_NotifyStatChange, rules, card, inst, STATCHANGE_HP, (u32)(ap - hp), 0, 0);
            guest_call(ctx, PSO3_Card_SetHP, card, (u32)ap, 1, 1);
            g_w16(ctx, card + CARD_AP_STAT, (u32)hp);
            guest_call(ctx, PSO3_Card_CheckDestroyed, rules, card, inst);
            break;
        }
        case EFX_ST_AP_DOWN_B: stat_add(ctx, rules, card, inst, CARD_AP_STAT, STATCHANGE_AP, -m); break;
        case EFX_ST_AP_UP: stat_add(ctx, rules, card, inst, CARD_AP_STAT, STATCHANGE_AP, m); break;
        case EFX_ST_TP_DOWN_B: stat_add(ctx, rules, card, inst, CARD_TP_STAT, STATCHANGE_TP, -m); break;
        case EFX_ST_TP_UP: stat_add(ctx, rules, card, inst, CARD_TP_STAT, STATCHANGE_TP, m); break;
        default: break;
        }
    }
    port_frame_leave(ctx, 0x20);
    ctx->gpr[3] = 1;
}

/* does card `c` (of the handle's own player) shield the handle's card? */
static int shields(CPUState* ctx, u32 rules, u32 c, u32 rec, u32 handle) {
    for (u32 i = 0; i < EFX_SLOT_COUNT; i++) {
        u32 slot = c + CARD_STATUS + i * EFX_SLOT_SIZE;
        if (guest_call(ctx, PSO3_StatusSlot_IsSourceSuppressed, rules, slot, guest_call(ctx, PSO3_Card_GetInstanceId, c))) continue;
        s32 status = g_s8(ctx, slot + SLOT_OPCODE);
        if (status == EFX_ST_SHIELD_BY_ID) {       /* shields every card with the card id in its magnitude */
            if (!(g_u32(ctx, c + CARD_FLAGS) & 3) && g_s32(ctx, rec) == g_s16(ctx, slot + SLOT_MAGNITUDE)) return 1;
        } else if (status == EFX_ST_SHIELD_SELF) { /* shields itself */
            if (!(g_u32(ctx, c + CARD_FLAGS) & 1)
                && (int16_t)handle == (int16_t)guest_call(ctx, PSO3_Card_GetInstanceId, c))
                return 1;
        }
    }
    return 0;
}

/* PSO3_Card_IsImmuneOnTeam(rules, card handle) (original: 0x80243E18) -> 1 when a card of the
 * same player holds status 0x50 naming this card's id, or the card itself holds status 0x56.
 * (The name says "team"; the code looks only at the handle's own player.) */
void port_Card_IsImmuneOnTeam(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], handle = ctx->gpr[4];
    port_frame_enter(ctx, 0x30);
    u32 r = 0, player, rec, session;
    if ((int16_t)handle != -1
        && (int16_t)(player = guest_call(ctx, PSO3_CardHandle_GetPlayerIndex, handle)) != -1
        && (rec = guest_call(ctx, PSO3_Card_GetRecordByIdResolved, g_u32(ctx, rules + RULES_SERVER), handle)) != 0
        && (session = guest_call(ctx, PSO3_Ctx_GetPlayerSession, g_u32(ctx, rules + RULES_SERVER), (u32)(int16_t)player)) != 0) {
        for (u32 n = 0; !r && n < EFX_MAX_CARDS; n++) {
            u32 c = guest_call(ctx, PSO3_Session_GetCardAt, session, n);
            if (c && shields(ctx, rules, c, rec, handle)) r = 1;
        }
        if (!r) {
            u32 sc = guest_call(ctx, PSO3_Session_GetStoryCharacter, session);
            if (sc && shields(ctx, rules, sc, rec, handle)) r = 1;
        }
    }
    if (r) port_branch("IsImmuneOnTeam: shielded");
    port_frame_leave(ctx, 0x30);
    ctx->gpr[3] = r;
}

/* PSO3_Ability_ApplyMultiplierR(rules, team, s32* value, card) (original: 0x80244038): a living
 * card of that team multiplies the value by the byte magnitude of each of its unsuppressed
 * statuses 0x52. */
void port_Ability_ApplyMultiplierR(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], team = ctx->gpr[4], p_value = ctx->gpr[5], card = ctx->gpr[6];
    port_frame_enter(ctx, 0x20);
    if (team != 0xFFFFFFFFu && p_value && card) {
        u32 session = guest_call(ctx, PSO3_Card_GetSession, card);
        if (!(g_u32(ctx, card + CARD_FLAGS) & 3) && session
            && (s32)team == (s32)guest_call(ctx, PSO3_Session_GetTeamIndex, session)) {
            for (u32 i = 0; i < EFX_SLOT_COUNT; i++) {
                u32 slot = card + CARD_STATUS + i * EFX_SLOT_SIZE;
                if (guest_call(ctx, PSO3_StatusSlot_IsSourceSuppressed, rules, slot, guest_call(ctx, PSO3_Card_GetInstanceId, card))) continue;
                if (g_u8(ctx, slot + SLOT_OPCODE) != EFX_ST_MULTIPLY) continue;
                port_branch("ApplyMultiplierR: status 0x52 multiplies");
                g_w32(ctx, p_value, (u32)(g_s32(ctx, p_value) * g_s8(ctx, slot + SLOT_MAGNITUDE_BYTE)));
            }
        }
    }
    port_frame_leave(ctx, 0x20);
}

/* PSO3_CardAbility_EvaluatePersistence(rules, status slot, action record, card) (original:
 * 0x80244EDC) -> 1 = the status stays.
 *   - An empty slot: 1.
 *   - Its source card is gone (or destroyed and not this card itself) and was a Story
 *     Character or an item: the status ends (0) when source and card belong to the same player -
 *     unless its duration is 'f'.
 *   - A duration 'r' status lasts only while the source lives and this card is still among the
 *     targets of the ability that made it (PSO3_CardAbility_ResolveTargets). */
void port_CardAbility_EvaluatePersistence(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], slot = ctx->gpr[4], action = ctx->gpr[5], card = ctx->gpr[6];
    const u32 f = port_frame_enter(ctx, 0xC0);
    const u32 found = f + 8;
#define RETURN(v) do { port_frame_leave(ctx, 0xC0); ctx->gpr[3] = (v); return; } while (0)
    const u32 rec = guest_call(ctx, PSO3_Card_GetRecordByIdResolved, g_u32(ctx, rules + RULES_SERVER), (u32)g_s16(ctx, slot + SLOT_SOURCE));
    const u32 source = guest_call(ctx, PSO3_Ctx_GetCardByHandle, g_u32(ctx, rules + RULES_SERVER), (u32)g_s16(ctx, slot + SLOT_SOURCE));
    if (!slot || g_s8(ctx, slot + SLOT_OPCODE) == 0) RETURN(1);
    const int source_gone = !source || (source != card && (g_u32(ctx, source + CARD_FLAGS) & CARD_FLAG_DESTROYED));

    if (source_gone && rec) {
        s32 type = g_s8(ctx, rec + RECORD_TYPE);
        if ((type == 2 || type == 0 || type == 1) && g_u8(ctx, slot + SLOT_DURATION) != DURATION_F) {
            s32 card_player = (int16_t)guest_call(ctx, PSO3_CardHandle_GetPlayerIndex, guest_call(ctx, PSO3_Card_GetInstanceId, card));
            if ((int16_t)guest_call(ctx, PSO3_CardHandle_GetPlayerIndex, (u32)g_s16(ctx, slot + SLOT_SOURCE)) == card_player) {
                port_branch("EvaluatePersistence: source SC/item gone, status ends");
                RETURN(0);
            }
        }
    }
    if (g_u8(ctx, slot + SLOT_DURATION) != DURATION_R) RETURN(1);
    if (source_gone) RETURN(0);
    port_branch("EvaluatePersistence: 'r' duration, targets re-resolved");
    u32 arg = guest_call(ctx, PSO3_ParseDecimal,
                         rec + RECORD_ABILITIES + ABILITY_TARGET_ARG + (u32)(g_s8(ctx, slot + SLOT_ABILITY_INDEX) * EFX_ABILITY_SIZE));
    s32 count = (s32)guest_call(ctx, PSO3_CardAbility_ResolveTargets, rules, (u32)g_s16(ctx, slot + SLOT_SOURCE),
                                (u32)g_s8(ctx, slot + SLOT_ABILITY_INDEX), (u32)g_s16(ctx, slot + SLOT_TARGET), action, arg, found, 0);
    /* the status stays only while this card is still among the re-resolved targets */
    for (s32 i = 0; i < count; i++)
        if (g_u32(ctx, found + (u32)i * 4) == card) RETURN(1);
    RETURN(0);
#undef RETURN
}

/* PSO3_Card_ApplySlotDivisors(card+0x5C or 0, value) (original: 0x80245138) -> the value after
 * the card's statuses, in slot order: 5 / 0x1C -> 0; 0x12 -> 99; 0x15 -> value - 1;
 * 0x28 -> value / magnitude (99 if the magnitude is 0). */
void port_Card_ApplySlotDivisors(CPUState* ctx) {
    const u32 base = ctx->gpr[3];
    s32 v = (s32)ctx->gpr[4];
    for (u32 i = 0; base && i < EFX_SLOT_COUNT; i++) {
        u32 slot = base + EFX_SLOTS_OFFSET + i * EFX_SLOT_SIZE;
        switch (g_s8(ctx, slot + SLOT_OPCODE)) {
        case EFX_ST_ZERO_A: case EFX_ST_ZERO_B: v = 0; break;
        case EFX_ST_SET_99: v = 99; break;
        case EFX_ST_STEP: v -= 1; break;
        case EFX_ST_SCALE: { s32 m = g_s16(ctx, slot + SLOT_MAGNITUDE); v = m ? port_div(v, m) : 99; break; }
        default: break;
        }
    }
    ctx->gpr[3] = (u32)v;
}

/* PSO3_Card_ApplySlotMultipliers(card+0x5C or 0, value) (original: 0x802451E0): the mirror
 * image - 5 / 0x1C -> 99; 0x12 -> 0; 0x15 -> value + 1; 0x28 -> value x magnitude. */
void port_Card_ApplySlotMultipliers(CPUState* ctx) {
    const u32 base = ctx->gpr[3];
    s32 v = (s32)ctx->gpr[4];
    for (u32 i = 0; base && i < EFX_SLOT_COUNT; i++) {
        u32 slot = base + EFX_SLOTS_OFFSET + i * EFX_SLOT_SIZE;
        switch (g_s8(ctx, slot + SLOT_OPCODE)) {
        case EFX_ST_ZERO_A: case EFX_ST_ZERO_B: v = 99; break;
        case EFX_ST_SET_99: v = 0; break;
        case EFX_ST_STEP: v += 1; break;
        case EFX_ST_SCALE: v = (s32)((u32)v * (u32)g_s16(ctx, slot + SLOT_MAGNITUDE)); break;
        default: break;
        }
    }
    ctx->gpr[3] = (u32)v;
}

/* PSO3_Card_SweepLapsedEffects(rules, card, action record) (original: 0x80245278): every status
 * of the card that fails the persistence test is announced (hit packet kind 4, effect = minus
 * the status), removed, and the card replicated. */
void port_Card_SweepLapsedEffects(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], card = ctx->gpr[4], action = ctx->gpr[5];
    const u32 f = port_frame_enter(ctx, 0x40);
    const u32 packet = f + 8;
    for (u32 i = 0; i < EFX_SLOT_COUNT; i++) {
        u32 slot = card + CARD_STATUS + i * EFX_SLOT_SIZE;
        if (g_s8(ctx, slot + SLOT_OPCODE) == 0) continue;
        if (guest_call(ctx, PSO3_CardAbility_EvaluatePersistence, rules, slot, action, card)) continue;
        port_branch("SweepLapsedEffects: a status lapsed");
        if (g_s8(ctx, slot + SLOT_OPCODE) != 0) {
            guest_call(ctx, PSO3_BattlePkt_InitKind06, packet);
            guest_call(ctx, PSO3_CardSlotRef_Clear, packet + EFX_PKT_SOURCE);
            g_w8(ctx, packet + EFX_PKT_KIND, EFX_PKTKIND_STATUS);
            g_w16(ctx, packet + EFX_PKT_SOURCE, 0xFFFF);
            g_w16(ctx, packet + EFX_PKT_CARD, guest_call(ctx, PSO3_Card_GetInstanceId, card));
            g_w8(ctx, packet + EFX_PKT_FIELD_C, 0);
            g_w8(ctx, packet + EFX_PKT_EFFECT, (u32)-(s32)g_u8(ctx, slot + SLOT_OPCODE));
            guest_call(ctx, PSO3_BattlePkt_SwapAndDecodeBody, packet);
            guest_call(ctx, PSO3_Battle_SendEventPacket, g_u32(ctx, rules + RULES_SERVER), packet);
        }
        guest_call(ctx, PSO3_CardAbility_RemoveEffect, rules, slot, card);
        guest_call(ctx, PSO3_Card_ReplicateState, card, 0);
    }
    port_frame_leave(ctx, 0x40);
}

/* send one event to the card's own status slots, then to the abilities (ApplyAbnormalStatus) */
static u32 fire(CPUState* ctx, u32 rules, u32 action, u32 event, u32 card, u32 sc_inst) {
    guest_call(ctx, PSO3_CardAbility_NotifyEvent, rules, action, event, card, 4);
    return guest_call(ctx, PSO3_CardAbility_ApplyAbnormalStatus, rules, event, guest_call(ctx, PSO3_Card_GetInstanceId, card),
                      action, sc_inst, 1, 0xFFFFFFFFu);
}

/* PSO3_Battle_SweepAllLapsedEffects(rules, card) (original: 0x80245370): the sweep above for
 * every card of every player (seen from `card`), then events 0x27 and 0x13 for `card`. */
void port_Battle_SweepAllLapsedEffects(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], card = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x90);
    const u32 action = f + 8;
    guest_call(ctx, PSO3_ActionCtx_PrepareExec, action);
    guest_call(ctx, PSO3_ActionCtx_BuildRemapped, rules, card, action);
    for (u32 player = 0; player < EFX_MAX_PLAYERS; player++) {
        u32 session = g_u32(ctx, g_u32(ctx, rules + RULES_SERVER) + SERVER_SESSIONS + player * 4);
        if (!session) continue;
        u32 c = guest_call(ctx, PSO3_Session_GetStoryCharacter, session);
        if (c) guest_call(ctx, PSO3_Card_SweepLapsedEffects, rules, c, action);
        for (u32 n = 0; n < EFX_MAX_CARDS; n++) {
            c = guest_call(ctx, PSO3_Session_GetCardAt, session, n);
            if (c) guest_call(ctx, PSO3_Card_SweepLapsedEffects, rules, c, action);
        }
    }
    fire(ctx, rules, action, EVENT_27, card, 0xFFFFFFFFu);
    u32 r = fire(ctx, rules, action, EVENT_13, card, 0xFFFFFFFFu);
    port_frame_leave(ctx, 0x90);
    ctx->gpr[3] = r;
}

/* PSO3_CardAbility_PrepareAndApply(rules, card) (original: 0x802454AC): events 9 and 0x27 for the card */
void port_CardAbility_PrepareAndApply(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], card = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x80);
    const u32 action = f + 8;
    guest_call(ctx, PSO3_ActionCtx_PrepareExec, action);
    guest_call(ctx, PSO3_ActionCtx_BuildRemapped, rules, card, action);
    fire(ctx, rules, action, EVENT_09, card, 0xFFFFFFFFu);
    u32 r = fire(ctx, rules, action, EVENT_27, card, 0xFFFFFFFFu);
    port_frame_leave(ctx, 0x80);
    ctx->gpr[3] = r;
}

/* PSO3_CardAbility_ExecuteForTurnPlayerAlt(rules, card) (original: 0x80245570; the last call of
 * the status countdown): builds an action record from the card's own attack state (its
 * instance, action cards, targets) and sends event 0x46 - and event 4 when it is the turn of
 * the card's player. */
void port_CardAbility_TurnEvents(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], card = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x80);
    const u32 action = f + 8;
    guest_call(ctx, PSO3_ActionCtx_PrepareExec, action);
    const u32 session = guest_call(ctx, PSO3_Card_GetSession, card);
    g_w16(ctx, action + ACTION_SOURCE, guest_call(ctx, PSO3_Card_GetInstanceId, card));
    for (s32 i = 0; i < g_s8(ctx, card + ATK_ACTION_COUNT); i++)
        g_w16(ctx, action + ACTION_CARDS + (u32)i * 2, (u32)g_s16(ctx, card + ATK_ACTION_CARDS + (u32)i * 2));
    for (s32 i = 0; i < g_s8(ctx, card + ATK_TARGET_COUNT); i++)
        g_w16(ctx, action + ACTION_TARGETS + (u32)i * 2, (u32)g_s16(ctx, card + ATK_TARGETS + (u32)i * 2));
    u32 sc_inst = 0xFFFFFFFFu, s = guest_call(ctx, PSO3_Card_GetSession, card), sc;
    if (s && (sc = guest_call(ctx, PSO3_Session_GetStoryCharacter, s)) != 0) sc_inst = guest_call(ctx, PSO3_Card_GetInstanceId, sc);
    u32 r = fire(ctx, rules, action, EVENT_46, card, sc_inst);
    if (guest_call(ctx, PSO3_Player_IsMyTurn, session)) r = fire(ctx, rules, action, EVENT_04, card, sc_inst);
    else r = 0;
    port_frame_leave(ctx, 0x80);
    ctx->gpr[3] = r;
}

/* PSO3_Combat_ApplySupportBonus(rules, attacker card) (original: 0x80245914; the mirror of
 * PSO3_Combat_TryPreventLethal). An attack with positive power may get +5: if the attacker's
 * Story Character and its team partner's form a pair in the affinity table, the pair's percent
 * chance (entry +2) is rolled, once per battle and player. On success the attacker gets action
 * bit 0x100 (PSO3_Card_ComputeAttackPower then adds 5) and a hit packet of kind 4 / effect 0x7D
 * is sent. Seen in play (plain story battles: pair found 12 times, +5 granted
 * once), so the pair table and the roll work as read; what the game calls the pairing is not
 * known - "affinity" is this project's word. */
void port_Combat_ApplySupportBonus(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], card = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x40);
    const u32 p_out = f + EFX_SB_P_OUT, packet = f + EFX_SB_PACKET;
#define LEAVE() do { port_frame_leave(ctx, 0x40); return; } while (0)
    if (g_s8(ctx, card + ATK_POWER) <= 0) LEAVE();
    u32 partner = guest_call(ctx, PSO3_Ctx_GetTeammateSC, g_u32(ctx, g_u32(ctx, rules + RULES_SERVER) + SERVER_COND_CTX),
                             guest_call(ctx, PSO3_Card_GetInstanceId, card));
    if ((int16_t)partner == -1) LEAVE();
    u32 partner_card = guest_call(ctx, PSO3_Ctx_GetCardByHandle, g_u32(ctx, rules + RULES_SERVER), partner);
    if (!partner_card || (g_u32(ctx, partner_card + CARD_FLAGS) & CARD_FLAG_DESTROYED)) LEAVE();
    u32 partner_player = guest_call(ctx, PSO3_CardHandle_GetPlayerIndex, partner);
    if ((int16_t)partner_player == -1) LEAVE();
    u32 card_player = guest_call(ctx, PSO3_CardHandle_GetPlayerIndex, guest_call(ctx, PSO3_Card_GetInstanceId, card));
    if ((int16_t)card_player == -1) LEAVE();
    u32 state = guest_call(ctx, PSO3_Battle_GetPlayerState1C,
                           g_u32(ctx, g_u32(ctx, rules + RULES_SERVER) + SERVER_COND_CTX), partner_player);
    if (!state || g_s8(ctx, state + PLAYERSTATE_ACTIVE) == 0) LEAVE();
    guest_call(ctx, PSO3_Battle_GetPlayerState1C, g_u32(ctx, g_u32(ctx, rules + RULES_SERVER) + SERVER_COND_CTX), card_player);
    u32 session = guest_call(ctx, PSO3_Card_GetSession, card);
    if (!session || g_s8(ctx, session + SESSION_BONUSES_USED) > 0) LEAVE();
    u32 inst = guest_call(ctx, PSO3_Card_GetInstanceId, card);
    if (g_u8(ctx, guest_call(ctx, PSO3_Card_GetDefRecord, card) + RECORD_TYPE) == RECORD_TYPE_ITEM) {
        u32 sc = guest_call(ctx, PSO3_Session_GetStoryCharacter, session);      /* an item acts for its Story Character */
        if (sc) inst = guest_call(ctx, PSO3_Card_GetInstanceId, sc);
    }
    u32 card_id = guest_call(ctx, PSO3_Card_ResolveEffectiveCardId, g_u32(ctx, rules + RULES_SERVER), inst);
    if ((int16_t)card_id == -1) LEAVE();
    u32 partner_id = guest_call(ctx, PSO3_Card_ResolveEffectiveCardId, g_u32(ctx, rules + RULES_SERVER), partner);
    if ((int16_t)partner_id == -1) LEAVE();
    u32 pair = guest_call(ctx, PSO3_SC_LookupAffinityPair, card_id, partner_id, 1, p_out);
    if (!pair) LEAVE();
    port_branch("ApplySupportBonus: partner pair found, rolling");
    s32 roll = (s32)guest_call(ctx, PSO3_RandBelow, g_u32(ctx, rules + RULES_SERVER), 0x63);
    if (g_s8(ctx, pair + AFFINITY_BONUS_CHANCE) <= roll) LEAVE();
    port_branch("ApplySupportBonus: +5 granted");

    g_w8(ctx, session + SESSION_BONUSES_USED, g_u8(ctx, session + SESSION_BONUSES_USED) + 1);
    guest_call(ctx, PSO3_BitSet_SetAt24, card + STATUS_BASE, ATKBIT_PLUS_5);
    guest_call(ctx, PSO3_BattlePkt_InitKind06, packet);
    guest_call(ctx, PSO3_CardSlotRef_Clear, packet + EFX_PKT_SOURCE);
    g_w8(ctx, packet + EFX_PKT_KIND, EFX_PKTKIND_STATUS);
    g_w16(ctx, packet + EFX_PKT_SOURCE, guest_call(ctx, PSO3_Battle_ResolveCardRefOrReport, rules, guest_call(ctx, PSO3_Card_GetInstanceId, card), 0x11));
    g_w16(ctx, packet + EFX_PKT_CARD, guest_call(ctx, PSO3_Card_GetInstanceId, card));
    g_w8(ctx, packet + EFX_PKT_FIELD_C, 0);
    g_w8(ctx, packet + EFX_PKT_EFFECT, EFX_PKT_EFFECT_SUPPORT);
    guest_call(ctx, PSO3_BattlePkt_SwapAndDecodeBody, packet);
    guest_call(ctx, PSO3_Battle_SendEventPacket, g_u32(ctx, rules + RULES_SERVER), packet);
    LEAVE();
#undef LEAVE
}

/* (rules, status slot) (original: 0x80246088, misnamed ..._Thunk3) -> the ability slot of the
 * source card that made this status (source record + 0xC7 + index * 0x20), or 0 when the
 * source is unknown or that ability has no effect */
void port_StatusSlot_GetAbility(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], slot = ctx->gpr[4];
    port_frame_enter(ctx, 0x10);
    u32 rec = guest_call(ctx, PSO3_Card_GetRecordByIdResolved, g_u32(ctx, rules + RULES_SERVER), (u32)g_s16(ctx, slot + SLOT_SOURCE));
    u32 ability = rec ? rec + RECORD_ABILITIES + (u32)(g_s8(ctx, slot + SLOT_ABILITY_INDEX) * EFX_ABILITY_SIZE) : 0;
    if (ability && g_u8(ctx, ability + ABILITY_EFFECT) == 0) ability = 0;
    port_frame_leave(ctx, 0x10);
    ctx->gpr[3] = ability;
}

/* the "status gone" hit packet: kind 4, source, card, effect = minus the status */
static void send_status_gone(CPUState* ctx, u32 rules, u32 packet, u32 slot, u32 card, u32 source, u32 code, s32 index) {
    guest_call(ctx, PSO3_BattlePkt_InitKind06, packet);
    guest_call(ctx, PSO3_CardSlotRef_Clear, packet + EFX_PKT_SOURCE);
    g_w8(ctx, packet + EFX_PKT_KIND, EFX_PKTKIND_STATUS);
    g_w16(ctx, packet + EFX_PKT_SOURCE, guest_call(ctx, PSO3_Battle_ResolveCardRefOrReport, rules, source, code));
    g_w16(ctx, packet + EFX_PKT_CARD, guest_call(ctx, PSO3_Card_GetInstanceId, card));
    g_w8(ctx, packet + EFX_PKT_FIELD_C, 0);
    if (index >= 0) g_w8(ctx, packet + EFX_PKT_INDEX, (u32)index);
    g_w8(ctx, packet + EFX_PKT_EFFECT, (u32)-(s32)g_u8(ctx, slot + SLOT_OPCODE));
    guest_call(ctx, PSO3_BattlePkt_SwapAndDecodeBody, packet);
    guest_call(ctx, PSO3_Battle_SendEventPacket, g_u32(ctx, rules + RULES_SERVER), packet);
}

/* PSO3_CardAbility_ApplySlotEffect(rules, event, status slot, slot index, action record, card,
 *     flags, quiet) (original: 0x80245B48) -> 0 = nothing / the status ended, 1 = handled.
 *
 * One status slot of a card meets one event. In order:
 *   1. An empty slot: nothing.
 *   2. Live (flag 4) and the status fails its persistence test: announced, removed, done.
 *   3. Event 2, status 0x0A, live, and the card took damage (flag 4 of the card): the same.
 *   4. Event 4, status 0x14, live, source not suppressed: the card loses 1 HP (and may die).
 *   5. If the ability that made the status does not have this event as its trigger, the
 *      "live" flag is dropped; with no flags left, or a suppressed source: nothing more.
 *   6. Otherwise the ability's effect runs again on the card: its variables are built, its
 *      magnitude expression evaluated, and the effect applied (PSO3_CardEffect_Apply).
 *      Live: the card's power is recomputed and the card replicated.
 *   7. If the effect used the status's die value and that was not announced yet, the clients
 *      get it (hit packet kind 8) - unless `quiet`. */
void port_CardAbility_ApplySlotEffect(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], slot = ctx->gpr[5], index = ctx->gpr[6], action = ctx->gpr[7], card = ctx->gpr[8];
    const s32 event = (s32)ctx->gpr[4];
    u32 flags = ctx->gpr[9];
    const u32 quiet = ctx->gpr[10];
    const u32 f = port_frame_enter(ctx, 0x130);
    const u32 who = f + EFX_SE_WHO, entry = f + EFX_SE_ENTRY, packet_c = f + EFX_SE_PACKET_C, packet_b = f + EFX_SE_PACKET_B, packet_a = f + EFX_SE_PACKET_A, vars = f + EFX_SE_VARS;
#define RETURN(v) do { port_frame_leave(ctx, 0x130); ctx->gpr[3] = (v); return; } while (0)

    const int suppressed = guest_call(ctx, PSO3_StatusSlot_IsSourceSuppressed, rules, slot, guest_call(ctx, PSO3_Card_GetInstanceId, card)) != 0;
    s32 source = g_s16(ctx, action + ACTION_SOURCE);
    if (source == -1) source = g_s16(ctx, action + ACTION_FIELD_62);
    const u32 ability = guest_call(ctx, PSO3_StatusSlot_GetAbility, rules, slot);
    if (g_s8(ctx, slot + SLOT_OPCODE) == 0) RETURN(0);
    const u32 live = flags & SLOTEVENT_LIVE;

    if (live && !guest_call(ctx, PSO3_CardAbility_EvaluatePersistence, rules, slot, action, card)) {
        port_branch("ApplySlotEffect: persistence lost on an event");
        if (g_s8(ctx, slot + SLOT_OPCODE) != 0) send_status_gone(ctx, rules, packet_a, slot, card, (u32)source, 0xD, -1);
        guest_call(ctx, PSO3_CardAbility_RemoveEffect, rules, slot, card);
        guest_call(ctx, PSO3_Card_ReplicateState, card, 0);
        RETURN(0);
    }
    if (event == 2 && g_u8(ctx, slot + SLOT_OPCODE) == ST_REMOVED_BY_DAMAGE && live) {
        guest_call(ctx, PSO3_Object_ClearByteF, entry);
        guest_call(ctx, PSO3_LiveCard_FillCardEntry, card, entry);
        if (g_u32(ctx, entry + 4) & 4) {                    /* the card's "took damage" flag */
            port_branch("ApplySlotEffect: status 0x0A ended by damage");
            send_status_gone(ctx, rules, packet_b, slot, card, (u32)source, 0xE, (s32)(index & 0xFF));
            guest_call(ctx, PSO3_CardAbility_RemoveEffect, rules, slot, card);
            guest_call(ctx, PSO3_Card_ReplicateState, card, 0);
            RETURN(0);
        }
    }
    if (event == 4 && live && !suppressed && g_u8(ctx, slot + SLOT_OPCODE) == ST_HP_DRAIN) {
        s32 hp = (s32)guest_call(ctx, PSO3_Card_GetHP, card) - 1;
        if (hp >= 0) {
            port_branch("ApplySlotEffect: status 0x14 drains 1 HP");
            guest_call(ctx, PSO3_Card_NotifyStatChange, rules, card, (u32)g_s16(ctx, slot + SLOT_SOURCE), STATCHANGE_HP, 0xFFFFFFFFu, 0, 1);
            guest_call(ctx, PSO3_Card_SetHP, card, (u32)hp, 1, 1);
            guest_call(ctx, PSO3_Card_CheckDestroyed, rules, card, (u32)g_s16(ctx, slot + SLOT_TARGET));
        }
    }
    if (!ability || g_s8(ctx, ability + ABILITY_TRIGGER) != event) flags &= ~(u32)SLOTEVENT_LIVE;
    if (flags == 0 || suppressed) RETURN(0);

    /* step 6: build the ability's variables and the 'who' record, then evaluate and apply */
    guest_call(ctx, PSO3_Mem_Zero9C, vars);
    guest_call(ctx, PSO3_EffectWho_Clear, who);
    g_w8(ctx, who + EFX_WHO_PLAYER_SLOT, guest_call(ctx, PSO3_Card_GetPlayerSlot, card));
    g_w8(ctx, who + EFX_WHO_KIND, 3);
    g_w8(ctx, who + EFX_WHO_DIE, g_u8(ctx, slot + SLOT_DIE));
    g_w8(ctx, who + EFX_WHO_DIE_USED, 0);
    const u32 announced = g_u8(ctx, slot + SLOT_FLAGS) & SLOTFLAG_ANNOUNCED;
    if (!guest_call(ctx, PSO3_CardAbility_BuildVariables, rules, vars, action, card, who,
                    (u32)g_s16(ctx, slot + SLOT_SOURCE), (u32)g_s16(ctx, slot + SLOT_TARGET)))
        RETURN(1);
    u32 magnitude = guest_call(ctx, PSO3_CardAbility_ParseMagnitude, rules, vars, ability + ABILITY_MAGNITUDE, who);
    guest_call(ctx, PSO3_CardEffect_Apply_Thunk, rules, slot, card, magnitude, (u32)g_s16(ctx, slot + SLOT_MAGNITUDE),
               g_u8(ctx, ability + ABILITY_EFFECT), flags, (u32)source);
    if (flags & SLOTEVENT_LIVE) {
        if (!(g_u32(ctx, card + CARD_FLAGS) & CARD_FLAG_DESTROYED)) guest_call(ctx, PSO3_Card_ComputeAttackPower, card, 1, 0);
        g_w8(ctx, card + EFX_CARD_AP_COPY, (u32)g_s16(ctx, card + CARD_AP_STAT));
        g_w8(ctx, card + EFX_CARD_TP_COPY, (u32)g_s16(ctx, card + CARD_TP_STAT));
        guest_call(ctx, PSO3_Card_ReplicateState, card, 0);
    }
    if (g_s8(ctx, who + EFX_WHO_DIE_USED) != 0 && !announced && !quiet) {
        port_branch("ApplySlotEffect: die value announced");
        g_w8(ctx, slot + SLOT_FLAGS, g_u8(ctx, slot + SLOT_FLAGS) | SLOTFLAG_ANNOUNCED);
        guest_call(ctx, PSO3_BattlePkt_InitKind06, packet_c);
        guest_call(ctx, PSO3_CardSlotRef_Clear, packet_c + EFX_PKT_SOURCE);
        g_w8(ctx, packet_c + EFX_PKT_KIND, EFX_PKTKIND_DIE);
        g_w16(ctx, packet_c + EFX_PKT_SOURCE, guest_call(ctx, PSO3_Battle_ResolveCardRefOrReport, rules, (u32)source, 0x10));
        g_w16(ctx, packet_c + EFX_PKT_CARD, (u32)g_s16(ctx, slot + SLOT_SOURCE));
        g_w8(ctx, packet_c + EFX_PKT_DIE, g_u8(ctx, who + EFX_WHO_DIE));
        guest_call(ctx, PSO3_BattlePkt_SwapAndDecodeBody, packet_c);
        guest_call(ctx, PSO3_Battle_SendEventPacket, g_u32(ctx, rules + RULES_SERVER), packet_c);
    }
    RETURN(1);
#undef RETURN
}
