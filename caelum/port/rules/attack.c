/* attack.c - declaring and carrying out an attack, attack power (see port.h for the rules of a port, layout.h for the offsets). */
#include "port.h"
#include "layout.h"

/* Names local to this file (offsets of the card come from layout.h). */
enum {
    ATTACK_STAT_CAP       = 99,     /* AP, TP and attack power are cut at 99 */
    ACTION_KIND_PHYSICAL  = 1,      /* ATK_ACTION_KIND: a physical (AP) attack */
    ACTION_KIND_TECHNIQUE = 2,      /* ATK_ACTION_KIND: a technique (TP) attack */
    GUARDBIT_TARGETED     = 0x20,   /* CARD_GUARD_BITS: "is a target of this attack" */
    GUARDBIT_NO_DAMAGE    = 0x10,   /* CARD_GUARD_BITS: takes no damage */
    ATKBIT_EXEC_DONE      = 4,      /* attack bits: set after the attack ran */
    ATKBIT_EXEC_PENDING   = 8,      /* attack bits: cleared after the attack ran */
    ATKBIT_NO_ABILITIES   = 0x40,   /* attack bits cleared after an attack (same value as ATKBIT_SILENT) */
    STK_ATK_TP            = 8,      /* ComputeAttackPower: stack slot receiving TP */
    STK_ATK_AP            = 0xC,    /* ComputeAttackPower: stack slot receiving AP */
    STK_EXEC_ACTION       = 8,      /* Attack_Execute: the 0x70-byte action record on the stack */
    /* assist effect codes read by ComputeAttackPower */
    ASSISTFX_PHYS_MINUS_2 = 0x06,   /* combatants' physical attacks -2 AP */
    ASSISTFX_PHYS_PLUS_2  = 0x07,   /* combatants' physical attacks +2 AP */
    ASSISTFX_POWER_OVER_7 = 0x08,   /* power 7 or more becomes 0 */
    ASSISTFX_HALF_SET8    = 0x10,   /* combatants: AP + half of PSO3_List_CountSet8 */
    ASSISTFX_TECH_PLUS_2  = 0x1C,   /* techniques +2 TP (final step: physical power is 0) */
    ASSISTFX_POWER_2      = 0x26,   /* non-SC cards: power is 2 */
    ASSISTFX_COMBAT_TP_2  = 0x36,   /* combatants: TP +2 */
    ASSISTFX_SPECIES_FIRST = 0x37,  /* 0x37..0x3A: one species each (0x0A..0x0D), AP +2 */
    ASSISTFX_SPECIES_18   = 0x3B,   /* species 0x18: AP +2 */
    ASSISTFX_SPECIES_19   = 0x3C,   /* species 0x19: AP +2 */
    ASSISTFX_SPECIES_1A   = 0x3D,   /* species 0x1A: TP +2 */
    ASSISTFX_COST_4_UP    = 0x3E,   /* non-SC cost 4 or more: AP +2 */
    ASSISTFX_COST_3_DOWN  = 0x3F,   /* non-SC cost 3 or less: AP +2 */
    ASSISTFX_NEXT_TO_SC   = 0x40,   /* SC next to a teammate's SC: AP +3 */
    ASSISTFX_TEAM_LOSSES  = 0x43,   /* non-SC: AP + a third of the team's losses */
};

/* PSO3_Attack_DeclareTargets(card, -, action record, argument 4) (original: 0x802382D4): the
 * card declares an attack.
 *   - Its action bits are set up from the action (per player: group B bits 0x200.., group A bits
 *     0x2000.., and 0x20000 "no power" when PSO3_List_TestSlots8 says so).
 *   - If it has no targets yet, the action's target list is copied to it; each target card
 *     records the attacker, gets flag 8 and is replicated.
 *   - A card not yet in the server's attack queue is added with a copy of the action.
 *   - Link statuses are applied and the card is replicated. */
void port_Attack_DeclareTargets(CPUState* ctx) {
    const u32 card = ctx->gpr[3], action = ctx->gpr[5], arg4 = ctx->gpr[6];
    port_frame_enter(ctx, 0x20);
    const u32 targets = action + ACTION_TARGETS, bits = card + STATUS_BASE;
    g_w8(ctx, card + CARD_FIELD_58, g_u8(ctx, action + 3));
    guest_call(ctx, PSO3_BitSet_SetAt24_Thunk, bits, arg4, targets, g_u32(ctx, card + CARD_SERVER));
    for (u32 player = 0; player < 4; player++) {
        if (guest_call(ctx, PSO3_Attack_TestGroupB, g_u32(ctx, g_u32(ctx, card + CARD_SERVER) + SERVER_COND_CTX), action, player))
            guest_call(ctx, PSO3_BitSet_SetAt24, bits, g_u32(ctx, PSO3_GROUP_B_BITS + player * 4));
        if (guest_call(ctx, PSO3_Attack_TestGroupA, g_u32(ctx, g_u32(ctx, card + CARD_SERVER) + SERVER_COND_CTX), action, player))
            guest_call(ctx, PSO3_BitSet_SetAt24, bits, g_u32(ctx, PSO3_GROUP_A_BITS + player * 4));
    }
    if (guest_call(ctx, PSO3_List_TestSlots8, g_u32(ctx, g_u32(ctx, card + CARD_SERVER) + SERVER_COND_CTX), action)) {
        port_branch("DeclareTargets: bit 0x20000 (no power) set");
        guest_call(ctx, PSO3_BitSet_SetAt24, bits, ATKBIT_NO_POWER);
    }

    if (g_s8(ctx, card + ATK_TARGET_COUNT) == 0) {
        for (u32 p = targets; g_s16(ctx, p) != -1; p += 2) {
            u32 h = (u32)g_s16(ctx, p);
            guest_call(ctx, PSO3_List_Append36Short, bits, h, g_u32(ctx, card + CARD_SERVER));
            u32 t = guest_call(ctx, PSO3_Ctx_GetCardByHandle, g_u32(ctx, card + CARD_SERVER), h);
            if (!t) continue;
            guest_call(ctx, PSO3_List_Append36Short2, t + CARD_GUARD_BITS, (u32)g_s16(ctx, card + CARD_INSTANCE),
                       g_u32(ctx, card + CARD_SERVER));
            g_w32(ctx, t + CARD_FLAGS, g_u32(ctx, t + CARD_FLAGS) | CARD_FLAG_TARGETED);
            guest_call(ctx, PSO3_Card_ReplicateState, t, 0);
        }
    } else {
        port_branch("DeclareTargets: the card already had targets");
    }

    if (g_s8(ctx, card + ATK_QUEUE_INDEX) < 0) {
        u32 server = g_u32(ctx, card + CARD_SERVER);
        g_w8(ctx, card + ATK_QUEUE_INDEX, g_u32(ctx, server + SERVER_QUEUE_COUNT));
        g_w32(ctx, server + SERVER_QUEUE_CARDS + g_u32(ctx, server + SERVER_QUEUE_COUNT) * 4, card);
        guest_call(ctx, PSO3_ActionCtx_Copy, server + SERVER_QUEUE_ACTIONS + g_u32(ctx, server + SERVER_QUEUE_COUNT) * 0x64, action);
        server = g_u32(ctx, card + CARD_SERVER);
        g_w32(ctx, server + SERVER_QUEUE_COUNT, g_u32(ctx, server + SERVER_QUEUE_COUNT) + 1);
    } else {
        port_branch("DeclareTargets: already in the attack queue");
    }
    guest_call(ctx, PSO3_CardAbility_ApplyLinkStatuses, g_u32(ctx, g_u32(ctx, card + CARD_SERVER) + SERVER_RULES), action, arg4);
    guest_call(ctx, PSO3_Card_ReplicateState, card, 0);
    port_frame_leave(ctx, 0x20);
}

/* PSO3_Attack_Finalize(card, -, action record) (original: 0x80238220): a defense action is
 * attached to the card - the action's card joins the card's defense list, link statuses are
 * applied, and every attacker aiming at the card is updated and replicated.
 * UNCERTAIN: the meaning of "finalize" - read from the calls only. */
void port_Attack_Finalize(CPUState* ctx) {
    const u32 card = ctx->gpr[3], action = ctx->gpr[5];
    port_frame_enter(ctx, 0x20);
    guest_call(ctx, PSO3_Card_AddTargetId, card + CARD_GUARD_BITS, (u32)g_s16(ctx, action + ACTION_FIELD_6), card,
               (u32)g_s16(ctx, action + ACTION_FIELD_62));
    guest_call(ctx, PSO3_CardAbility_ApplyLinkStatuses, g_u32(ctx, g_u32(ctx, card + CARD_SERVER) + SERVER_RULES),
               action, 0xFFFFFFFFu);
    for (s32 i = 0; i < g_s8(ctx, card + CARD_ATTACKER_COUNT); i++) {
        u32 a = guest_call(ctx, PSO3_Ctx_GetCardByHandle, g_u32(ctx, card + CARD_SERVER),
                           (u32)g_s16(ctx, card + CARD_ATTACKERS + (u32)i * 2));
        if (!a) continue;
        guest_call(ctx, PSO3_Object_SetByte1b, a + STATUS_BASE, card);
        guest_call(ctx, PSO3_Card_ReplicateState, a, 0);
    }
    guest_call(ctx, PSO3_Card_ReplicateState, card, 0);
    port_frame_leave(ctx, 0x20);
}

/* PSO3_Card_ComputeIncomingPower(card, attacker or 0, action record or 0) (original: 0x80236D80)
 * -> 1 if `card` is one of the targets.
 * Puts the attacker's power on `card` (+0x163, never negative) when it is a target - taken from
 * the action record's list if there is one, else from the attacker's own list - clears the
 * damage results of the last attack, and lets abilities react (events 3 and 0x17). An attacker
 * with bit 0x20000, or a destroyed card, ends with power 0. */
void port_Card_ComputeIncomingPower(CPUState* ctx) {
    const u32 card = ctx->gpr[3], attacker = ctx->gpr[4], action = ctx->gpr[5];
    port_frame_enter(ctx, 0x30);
    u32 found = 0;
    s32 power = 0;
    if (attacker) {
        if (action) {
            for (u32 p = action + ACTION_TARGETS; g_s16(ctx, p) != -1; p += 2)
                if (g_s16(ctx, p) == (int16_t)guest_call(ctx, PSO3_Card_GetInstanceId, card)) { found = 1; break; }
        } else {
            for (s32 i = 0; i < g_s8(ctx, attacker + ATK_TARGET_COUNT); i++)
                if (g_s16(ctx, attacker + ATK_TARGETS + (u32)i * 2) == (int16_t)guest_call(ctx, PSO3_Card_GetInstanceId, card)) {
                    found = 1;
                    break;
                }
        }
        if (found) power = g_s8(ctx, attacker + ATK_POWER);
    }
    if (power < 0) power = 0;
    g_w8(ctx, card + CARD_INCOMING_POWER, (u32)power);
    g_w16(ctx, card + CARD_NET_DAMAGE, 0);
    g_w16(ctx, card + CARD_LAST_DAMAGE, 0);
    if (attacker) {
        guest_call(ctx, PSO3_CardAbility_BroadcastEvent, g_u32(ctx, g_u32(ctx, card + CARD_SERVER) + SERVER_RULES),
                   3, attacker, card, 0x20, action);
        guest_call(ctx, PSO3_CardAbility_BroadcastEvent, g_u32(ctx, g_u32(ctx, card + CARD_SERVER) + SERVER_RULES),
                   0x17, attacker, card, 0x40, action);
    }
    if ((attacker && guest_call(ctx, PSO3_BitSet_TestAt24, attacker + ATK_IMMUNE_BITS, ATKBIT_NO_POWER))
        || (g_u32(ctx, card + CARD_FLAGS) & CARD_FLAG_DESTROYED)) {
        port_branch("IncomingPower: forced to 0");
        g_w8(ctx, card + CARD_INCOMING_POWER, 0);
    }
    port_frame_leave(ctx, 0x30);
    ctx->gpr[3] = found;
}

static void incoming_for(CPUState* ctx, u32 c, u32 attacker, u32 action) {
    if (guest_call(ctx, PSO3_Card_ComputeIncomingPower, c, attacker, action))
        guest_call(ctx, PSO3_Object_Or8, c + CARD_GUARD_BITS, GUARDBIT_TARGETED);
    else
        guest_call(ctx, PSO3_Object_Clear8, c + CARD_GUARD_BITS, GUARDBIT_TARGETED);
}

/* PSO3_Battle_UpdateTargetableFlags(card, attacker, action record) (original: 0x80236BA0).
 * Every card on the board gets the attacker's waiting power (PSO3_Card_ComputeIncomingPower) and
 * guard bit 0x20 = "is a target of this attack". Two passes over the seated players: first the
 * teams other than the server's value +0x44C (PSO3_Object_Get44C), then that team. */
void port_Battle_UpdateTargetableFlags(CPUState* ctx) {
    const u32 card = ctx->gpr[3], attacker = ctx->gpr[4], action = ctx->gpr[5];
    port_frame_enter(ctx, 0x30);
    for (int pass = 0; pass < 2; pass++) {
        for (u32 player = 0; player < 4; player++) {
            u32 server = g_u32(ctx, card + CARD_SERVER);
            u32 session = g_u32(ctx, server + SERVER_SESSIONS + player * 4);
            if (!session) continue;
            s32 team = (s32)guest_call(ctx, PSO3_Object_Get44C, server);
            int same = (s32)guest_call(ctx, PSO3_Session_GetTeamIndex, session) == team;
            if (same != pass) continue;
            u32 sc = guest_call(ctx, PSO3_Session_GetStoryCharacter, session);
            if (sc) incoming_for(ctx, sc, attacker, action);
            for (u32 n = 0; n < 8; n++) {
                u32 c = guest_call(ctx, PSO3_Session_GetCardAt, session, n);
                if (c) incoming_for(ctx, c, attacker, action);
            }
        }
    }
    port_frame_leave(ctx, 0x30);
}

static void bump(CPUState* ctx, u32 addr, s32 by) { g_w8(ctx, addr, g_u8(ctx, addr) + (u32)by); }

/* PSO3_Card_ComputeAttackPower(card, run ability events, nested) (original: 0x80236EE8).
 *
 * Fills in the card's attack numbers: AP (+0x5C), TP (+0x5D), their assist bonuses (+0x5E, +0x7B)
 * and the final power of its action (+0x5F).
 *
 *   base     the card's own stats (PSO3_Card_SelectAttackStats, by stat mode and HP)
 *          + AP / TP of every action card played with the attack (not when `nested`)
 *          + for a Story Character: the stats of each of its set cards of species 0x17
 *          + for an item with +0x38 set: its Story Character's AP, TP and bonuses (computed by a
 *            nested call)
 *            -> stored, cut at 99, unless the freeze bits 0x10 (AP) / 0x20 (TP) are set
 *   assists  of the card's owner change the bonuses (table in the switch below)
 *   power    physical action (kind 1): AP + AP bonus; technique (kind 2): TP + TP bonus;
 *            times the multiplier (+0x79), cut at 99
 *   events   with `events`: abilities react before the assists (event 3 / 1) and after the power
 *            (event 3 / 2); bit 0x100 then adds 5
 *   last     assists 8 (power 7 or more becomes 0), 0x26 (non-SC: power is 2), 0x1C (physical:
 *            power is 0)
 */
void port_Card_ComputeAttackPower(CPUState* ctx) {
    const u32 card = ctx->gpr[3], events = ctx->gpr[4], nested = ctx->gpr[5];
    const u32 f = port_frame_enter(ctx, 0x30);
    const u32 p_tp = f + STK_ATK_TP, p_ap = f + STK_ATK_AP, bits = card + STATUS_BASE;

    guest_call(ctx, PSO3_Card_GetRecordByIdResolved_Thunk, bits, g_u32(ctx, card + CARD_SERVER));
    g_w8(ctx, card + ATK_HIT_COUNT, 1);
    g_w8(ctx, card + ATK_AP_BONUS, 0);
    g_w8(ctx, card + ATK_TP_BONUS, 0);
    u32 mode = guest_call(ctx, PSO3_Card_GetAttackStatMode, g_u32(ctx, g_u32(ctx, card + CARD_SERVER) + SERVER_RULES), card);
    u32 hp = guest_call(ctx, PSO3_Card_GetHP, card);
    guest_call(ctx, PSO3_Card_SelectAttackStats, g_u32(ctx, g_u32(ctx, card + CARD_SERVER) + SERVER_RULES), mode, p_ap, p_tp,
               hp, (u32)g_s16(ctx, card + CARD_STAT_A), (u32)g_s16(ctx, card + CARD_STAT_B));
    s32 ap = g_s32(ctx, p_ap), tp = g_s32(ctx, p_tp);

    for (s32 i = 0; !nested && i < g_s8(ctx, card + ATK_ACTION_COUNT); i++) {
        u32 rec = guest_call(ctx, PSO3_Card_GetRecordByIdResolved, g_u32(ctx, card + CARD_SERVER),
                             (u32)g_s16(ctx, card + ATK_ACTION_CARDS + (u32)i * 2));
        if (!rec) continue;
        ap += g_s8(ctx, rec + RECORD_AP_VALUE);
        tp += g_s8(ctx, rec + RECORD_TP_VALUE);
    }

    s32 type = g_s8(ctx, g_u32(ctx, card + CARD_RECORD) + RECORD_TYPE);
    const int is_sc = type == 0 || type == 1;
    if (is_sc) {
        for (u32 n = 0; n < 8; n++) {
            u32 c = guest_call(ctx, PSO3_Session_GetCardAt, g_u32(ctx, card + CARD_SESSION), n);
            if (!c) continue;
            if (g_s16(ctx, g_u32(ctx, c + CARD_RECORD) + RECORD_SPECIES) != SPECIES_ADDS_STATS) continue;
            if (g_u32(ctx, c + CARD_FLAGS) & CARD_FLAG_DESTROYED) continue;
            port_branch("AttackPower: a species-0x17 card adds its stats");
            hp = guest_call(ctx, PSO3_Card_GetHP, c);
            guest_call(ctx, PSO3_Card_SelectAttackStats, g_u32(ctx, g_u32(ctx, card + CARD_SERVER) + SERVER_RULES), mode,
                       p_ap, p_tp, hp, (u32)g_s16(ctx, c + CARD_STAT_A), (u32)g_s16(ctx, c + CARD_STAT_B));
            ap += g_s32(ctx, p_ap);
            tp += g_s32(ctx, p_tp);
        }
    }
    if (g_u8(ctx, g_u32(ctx, card + CARD_RECORD) + RECORD_TYPE) == RECORD_TYPE_ITEM && g_u32(ctx, card + CARD_FIELD_38)) {
        port_branch("AttackPower: item adds its SC's power");
        u32 sc = guest_call(ctx, PSO3_Session_GetStoryCharacter, g_u32(ctx, card + CARD_SESSION));
        guest_call(ctx, PSO3_Card_ComputeAttackPower, sc, events, 1);
        ap += g_s8(ctx, sc + ATK_AP_BONUS) + g_s8(ctx, sc + ATK_AP);
        tp += g_s8(ctx, sc + ATK_TP_BONUS) + g_s8(ctx, sc + ATK_TP);
    }
    if (!guest_call(ctx, PSO3_BitSet_TestAt24, bits, ATKBIT_FREEZE_AP)) g_w8(ctx, card + ATK_AP, (u32)(ap >= ATTACK_STAT_CAP ? ATTACK_STAT_CAP : ap));
    else port_branch("AttackPower: AP frozen (bit 0x10)");
    if (!guest_call(ctx, PSO3_BitSet_TestAt24, bits, ATKBIT_FREEZE_TP)) g_w8(ctx, card + ATK_TP, (u32)(tp >= ATTACK_STAT_CAP ? ATTACK_STAT_CAP : tp));
    else port_branch("AttackPower: TP frozen (bit 0x20)");

    if (events)
        guest_call(ctx, PSO3_CardAbility_BroadcastEvent, g_u32(ctx, g_u32(ctx, card + CARD_SERVER) + SERVER_RULES),
                   3, card, card, 1, 0);

    /* assists of the owner: bonuses */
    s32 count = (s32)guest_call(ctx, PSO3_AssistList_Rebuild, g_u32(ctx, g_u32(ctx, card + CARD_SERVER) + SERVER_ASSISTS),
                                (u32)g_s16(ctx, card + CARD_OWNER_SLOT));
    for (s32 j = 0; j < count; j++) {
        u32 code = guest_call(ctx, PSO3_AssistList_GetEffectCodeAt,
                              g_u32(ctx, g_u32(ctx, card + CARD_SERVER) + SERVER_ASSISTS), (u32)j);
        u32 rec = g_u32(ctx, card + CARD_RECORD);
        s32 species = g_s16(ctx, rec + RECORD_SPECIES);
        type = g_s8(ctx, rec + RECORD_TYPE);
        s32 hit = 1;                                    /* for the branch counter */
        switch (code) {
        case ASSISTFX_PHYS_MINUS_2:      /* physical attacks of combatants: -2 */
            if (guest_call(ctx, PSO3_Card_IsCombatant, card) && g_u8(ctx, card + ATK_ACTION_KIND) == ACTION_KIND_PHYSICAL) bump(ctx, card + ATK_AP_BONUS, -2);
            else hit = 0;
            break;
        case ASSISTFX_PHYS_PLUS_2:      /* physical attacks of combatants: +2 */
            if (guest_call(ctx, PSO3_Card_IsCombatant, card) && g_u8(ctx, card + ATK_ACTION_KIND) == ACTION_KIND_PHYSICAL) bump(ctx, card + ATK_AP_BONUS, 2);
            else hit = 0;
            break;
        case ASSISTFX_HALF_SET8:      /* combatants: + half the count of PSO3_List_CountSet8 of the owner */
            if (guest_call(ctx, PSO3_Card_IsCombatant, card)) {
                s32 n = (s32)guest_call(ctx, PSO3_List_CountSet8, guest_call(ctx, PSO3_Card_GetSession, card));
                bump(ctx, card + ATK_AP_BONUS, n / 2);
            } else hit = 0;
            break;
        case ASSISTFX_TECH_PLUS_2:      /* techniques: +2 */
            if (g_u8(ctx, card + ATK_ACTION_KIND) == ACTION_KIND_TECHNIQUE) bump(ctx, card + ATK_TP_BONUS, 2);
            else hit = 0;
            break;
        case ASSISTFX_COMBAT_TP_2:      /* combatants: technique +2 */
            if (guest_call(ctx, PSO3_Card_IsCombatant, card)) bump(ctx, card + ATK_TP_BONUS, 2);
            else hit = 0;
            break;
        case ASSISTFX_SPECIES_FIRST: case ASSISTFX_SPECIES_FIRST + 1: case ASSISTFX_SPECIES_FIRST + 2: case ASSISTFX_SPECIES_FIRST + 3: {   /* one species each: +2 */
            if (species == (s32)(code - ASSISTFX_SPECIES_FIRST + 0x0A)) bump(ctx, card + ATK_AP_BONUS, 2);
            else hit = 0;
            break;
        }
        case ASSISTFX_SPECIES_18:
            if (species == 0x18) bump(ctx, card + ATK_AP_BONUS, 2); else hit = 0;
            break;
        case ASSISTFX_SPECIES_19:
            if (species == 0x19) bump(ctx, card + ATK_AP_BONUS, 2); else hit = 0;
            break;
        case ASSISTFX_SPECIES_1A:
            if (species == 0x1A) bump(ctx, card + ATK_TP_BONUS, 2); else hit = 0;
            break;
        case ASSISTFX_COST_4_UP:      /* non-SC cards of cost 4 or more: +2 */
            if (type != 0 && type != 1 && g_s8(ctx, rec + RECORD_COST) >= 4) bump(ctx, card + ATK_AP_BONUS, 2);
            else hit = 0;
            break;
        case ASSISTFX_COST_3_DOWN:      /* non-SC cards of cost 3 or less: +2 */
            if (type != 0 && type != 1 && g_s8(ctx, rec + RECORD_COST) <= 3) bump(ctx, card + ATK_AP_BONUS, 2);
            else hit = 0;
            break;
        case ASSISTFX_NEXT_TO_SC: {    /* a Story Character next to a teammate's Story Character: +3 */
            hit = 0;
            if (type != 0 && type != 1) break;
            s32 near = 0;
            for (s32 player = 0; player < 4; player++) {
                if (player == g_s16(ctx, card + CARD_OWNER_SLOT)) continue;
                u32 s = guest_call(ctx, PSO3_Ctx_GetPlayerSession, g_u32(ctx, card + CARD_SERVER), (u32)player);
                if (!s) continue;
                if (g_s32(ctx, card + CARD_TEAM) != (s32)guest_call(ctx, PSO3_Session_GetTeamIndex, s)) continue;
                u32 sc = guest_call(ctx, PSO3_Session_GetStoryCharacter, s);
                if (!sc) continue;
                s32 dx = g_s8(ctx, card + CARD_POS_X) - g_s8(ctx, sc + CARD_POS_X);
                s32 dy = g_s8(ctx, card + CARD_POS_Y) - g_s8(ctx, sc + CARD_POS_Y);
                if ((dx < 0 ? -dx : dx) <= 1 && (dy < 0 ? -dy : dy) <= 1) near++;
            }
            if (near > 0) { bump(ctx, card + ATK_AP_BONUS, 3); hit = 1; }
            break;
        }
        case ASSISTFX_TEAM_LOSSES:      /* non-SC cards: + a third of the team's loss counter */
            if (type != 0 && type != 1)
                bump(ctx, card + ATK_AP_BONUS,
                     g_s32(ctx, g_u32(ctx, card + CARD_SERVER) + SERVER_TEAM_LOSSES + g_u32(ctx, card + CARD_TEAM) * 4) / 3);
            else hit = 0;
            break;
        default:
            hit = 0;
            break;
        }
        if (hit) port_branch("AttackPower: an assist changed a bonus");
    }

    s32 total = 0, kind = g_s8(ctx, card + ATK_ACTION_KIND);
    if (kind == ACTION_KIND_PHYSICAL) total = g_s8(ctx, card + ATK_AP) + g_s8(ctx, card + ATK_AP_BONUS);
    else if (kind == ACTION_KIND_TECHNIQUE) total = g_s8(ctx, card + ATK_TP) + g_s8(ctx, card + ATK_TP_BONUS);
    guest_call(ctx, PSO3_Card_GetSide, card);                               /* result unused */
    total *= g_s8(ctx, card + ATK_MULTIPLIER);
    g_w8(ctx, card + ATK_POWER, (u32)(total >= ATTACK_STAT_CAP ? ATTACK_STAT_CAP : total));

    if (events) {
        guest_call(ctx, PSO3_CardAbility_BroadcastEvent, g_u32(ctx, g_u32(ctx, card + CARD_SERVER) + SERVER_RULES),
                   3, card, card, 2, 0);
        if (guest_call(ctx, PSO3_BitSet_TestAt24, bits, ATKBIT_PLUS_5)) {
            port_branch("AttackPower: +5 (bit 0x100)");
            s32 v = g_s8(ctx, card + ATK_POWER) + 5;
            g_w8(ctx, card + ATK_POWER, (u32)(v >= ATTACK_STAT_CAP ? ATTACK_STAT_CAP : v));
        }
    }

    /* assists of the owner: the final word on the power */
    u32 slot = guest_call(ctx, PSO3_Card_GetPlayerSlot, card);
    count = (s32)guest_call(ctx, PSO3_AssistList_Rebuild, g_u32(ctx, g_u32(ctx, card + CARD_SERVER) + SERVER_ASSISTS), slot);
    for (s32 j = 0; j < count; j++) {
        u32 code = guest_call(ctx, PSO3_AssistList_GetEffectCodeAt,
                              g_u32(ctx, g_u32(ctx, card + CARD_SERVER) + SERVER_ASSISTS), (u32)j);
        if (code == ASSISTFX_POWER_OVER_7) {
            if (g_s8(ctx, card + ATK_POWER) >= 7) { port_branch("AttackPower: assist 8 (7 or more -> 0)"); g_w8(ctx, card + ATK_POWER, 0); }
        } else if (code == ASSISTFX_POWER_2) {
            type = g_s8(ctx, g_u32(ctx, card + CARD_RECORD) + RECORD_TYPE);
            if (type != 0 && type != 1) { port_branch("AttackPower: assist 0x26 (power is 2)"); g_w8(ctx, card + ATK_POWER, 2); }
        } else if (code == ASSISTFX_TECH_PLUS_2) {
            if (g_u8(ctx, card + ATK_ACTION_KIND) == ACTION_KIND_PHYSICAL) { port_branch("AttackPower: assist 0x1C (physical -> 0)"); g_w8(ctx, card + ATK_POWER, 0); }
        }
    }
    port_frame_leave(ctx, 0x30);
}

/* PSO3_Attack_Execute(attacker card) (original: 0x80237F78) - one declared attack is carried out.
 *
 *   1. Nothing happens if the card may not attack (PSO3_Card_CanExecuteAttack).
 *   2. The declared targets go through PSO3_Action_ResolveTargets (which may replace them) and
 *      are written back to the card.
 *   3. Each target remembers its waiting power (+0x1FC) and "is attacked" abilities run.
 *   4. The attack power is computed, the attacker's own abilities run, support bonuses are
 *      added (power recomputed before and after), targetable flags and all cards are refreshed,
 *      and the "after attack" abilities run. A silent attacker (bit 0x40) skips the abilities.
 *   5. Bookkeeping: attack counted, action bits 8 -> 4, flag 0x200, every player's guard flags
 *      cleared, the card's state replicated. */
void port_Attack_Execute(CPUState* ctx) {
    const u32 card = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x80);
    const u32 action = f + STK_EXEC_ACTION, bits = card + ATK_IMMUNE_BITS;
    if (!guest_call(ctx, PSO3_Card_CanExecuteAttack, bits, g_u32(ctx, card + CARD_SERVER))) { port_frame_leave(ctx, 0x80); return; }

    u32 session = g_u32(ctx, card + CARD_SESSION);
    if ((s32)g_u16(ctx, session + SESSION_MAX_74) < g_s8(ctx, card + ATK_FIELD_74))
        g_w16(ctx, session + SESSION_MAX_74, (u32)g_s8(ctx, card + ATK_FIELD_74));

    guest_call(ctx, PSO3_ActionCtx_PrepareExec, action);
    g_w16(ctx, action + 4, guest_call(ctx, PSO3_Card_GetInstanceId, card));
    for (s32 i = 0; i < g_s8(ctx, card + ATK_TARGET_COUNT); i++)
        g_w16(ctx, action + ACTION_TARGETS + (u32)i * 2, (u32)g_s16(ctx, card + ATK_TARGETS + (u32)i * 2));
    guest_call(ctx, PSO3_Action_ResolveTargets, g_u32(ctx, card + CARD_SERVER), action);
    g_w8(ctx, card + ATK_TARGET_COUNT, 0);
    for (;;) {
        s32 n = g_s8(ctx, card + ATK_TARGET_COUNT);
        s32 h = g_s16(ctx, action + ACTION_TARGETS + (u32)(n * 2));
        if (h == -1) break;
        g_w16(ctx, card + ATK_TARGETS + (u32)(n * 2), (u32)h);
        g_w8(ctx, card + ATK_TARGET_COUNT, g_u8(ctx, card + ATK_TARGET_COUNT) + 1);
    }

    for (s32 i = 0; i < g_s8(ctx, card + ATK_TARGET_COUNT); i++) {
        u32 target = guest_call(ctx, PSO3_Ctx_GetCardByHandle, g_u32(ctx, card + CARD_SERVER),
                                (u32)g_s16(ctx, card + ATK_TARGETS + (u32)i * 2));
        if (!target) continue;
        g_w16(ctx, target + CARD_FIELD_1FC, (u32)g_s8(ctx, target + CARD_INCOMING_POWER));
        if (!guest_call(ctx, PSO3_BitSet_TestAt24, bits, ATKBIT_SILENT))
            guest_call(ctx, PSO3_CardAbility_BroadcastEvent_Base01,
                       g_u32(ctx, g_u32(ctx, card + CARD_SERVER) + SERVER_RULES), card, target);
    }

    guest_call(ctx, PSO3_Card_ComputeAttackPower, card, 1, 0);
    if (!guest_call(ctx, PSO3_BitSet_TestAt24, bits, ATKBIT_SILENT))
        guest_call(ctx, PSO3_CardAbility_ExecuteWithStatus, g_u32(ctx, g_u32(ctx, card + CARD_SERVER) + SERVER_RULES), card);
    else
        port_branch("Attack_Execute: silent attacker (bit 0x40)");
    if (!(g_u32(ctx, card + CARD_FLAGS) & CARD_FLAG_DESTROYED)) {
        guest_call(ctx, PSO3_Card_ComputeAttackPower, card, 1, 0);
        guest_call(ctx, PSO3_Combat_ApplySupportBonus, g_u32(ctx, g_u32(ctx, card + CARD_SERVER) + SERVER_RULES), card);
    } else {
        port_branch("Attack_Execute: attacker destroyed by its own abilities");
    }
    guest_call(ctx, PSO3_Card_ComputeAttackPower, card, 1, 0);
    guest_call(ctx, PSO3_Battle_UpdateTargetableFlags, card, card, 0);
    guest_call(ctx, PSO3_Battle_RefreshAllCards, card, card);
    if (!guest_call(ctx, PSO3_BitSet_TestAt24, bits, ATKBIT_SILENT))
        guest_call(ctx, PSO3_CardAbility_BroadcastEvent_Base02, g_u32(ctx, g_u32(ctx, card + CARD_SERVER) + SERVER_RULES), card);

    session = g_u32(ctx, card + CARD_SESSION);
    g_w16(ctx, session + SESSION_ATTACKS, g_u16(ctx, session + SESSION_ATTACKS) + 1);
    guest_call(ctx, PSO3_BitSet_ClearAt24, bits, ATKBIT_EXEC_PENDING);
    guest_call(ctx, PSO3_BitSet_SetAt24, bits, ATKBIT_EXEC_DONE);
    g_w32(ctx, card + CARD_FLAGS, g_u32(ctx, card + CARD_FLAGS) | CARD_FLAG_ATTACKED);
    guest_call(ctx, PSO3_Record_InitPlus28, bits);
    for (u32 player = 0; player < 4; player++) {
        u32 s = g_u32(ctx, g_u32(ctx, card + CARD_SERVER) + SERVER_SESSIONS + player * 4);
        if (s) guest_call(ctx, PSO3_CardState_ClearGuardFlags_Thunk, s);
    }
    guest_call(ctx, PSO3_Card_ReplicateState, card, 0);
    port_frame_leave(ctx, 0x80);
}

/* PSO3_Battle_RefreshAllCards(card, attacker) (original: 0x80236B04). Despite the name in the
 * list this APPLIES THE WAITING DAMAGE: PSO3_Card_ApplyDamage(x, attacker) for every seated
 * player's Story Character and then its eight card slots. */
void port_Battle_RefreshAllCards(CPUState* ctx) {
    const u32 card = ctx->gpr[3], attacker = ctx->gpr[4];
    port_frame_enter(ctx, 0x20);
    for (u32 player = 0; player < 4; player++) {
        u32 session = g_u32(ctx, g_u32(ctx, card + CARD_SERVER) + SERVER_SESSIONS + player * 4);
        if (!session) continue;
        u32 sc = guest_call(ctx, PSO3_Session_GetStoryCharacter, session);
        if (sc) guest_call(ctx, PSO3_Card_ApplyDamage, sc, attacker);
        for (u32 n = 0; n < 8; n++) {
            u32 c = guest_call(ctx, PSO3_Session_GetCardAt, session, n);
            if (c) guest_call(ctx, PSO3_Card_ApplyDamage, c, attacker);
        }
    }
    port_frame_leave(ctx, 0x20);
}

/* PSO3_CardState_ClearGuardFlags(card) (original: 0x80238904): after an attack the card loses
 * flags 0x800 and 0x4 ("took damage"), guard bits 0x10 and 0x20, action bits 0x40 and 0x100;
 * then its abilities' persistence and power are resolved again. */
void port_CardState_ClearGuardFlags(CPUState* ctx) {
    const u32 card = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    g_w32(ctx, card + CARD_FLAGS, g_u32(ctx, card + CARD_FLAGS) & ~0x800u);
    g_w32(ctx, card + CARD_FLAGS, g_u32(ctx, card + CARD_FLAGS) & ~0x4u);
    guest_call(ctx, PSO3_Object_Clear8, card + CARD_GUARD_BITS, GUARDBIT_NO_DAMAGE);
    guest_call(ctx, PSO3_Object_Clear8, card + CARD_GUARD_BITS, GUARDBIT_TARGETED);
    guest_call(ctx, PSO3_BitSet_ClearAt24, card + ATK_IMMUNE_BITS, ATKBIT_NO_ABILITIES);
    guest_call(ctx, PSO3_BitSet_ClearAt24, card + ATK_IMMUNE_BITS, 0x100);
    guest_call(ctx, PSO3_CardAbility_ResolvePersistenceAndPower, card, 0);
    port_frame_leave(ctx, 0x10);
}
