/* abilities.c - building action records and firing the ability events of an attack (see port.h for the rules of a port, layout.h for the offsets). */
#include "port.h"
#include "layout.h"

/* PSO3_CardAbility_ApplyAbnormalStatus(rules, event, card instance, action record, other
 * instance, 1, -1) is, despite its name in the list, "run the abilities of this card that have
 * this trigger". All functions here call it in that one shape. */
static u32 fire(CPUState* ctx, u32 rules, u32 event, u32 inst, u32 action, u32 other) {
    return guest_call(ctx, PSO3_CardAbility_ApplyAbnormalStatus, rules, event, inst, action, other, 1, 0xFFFFFFFFu);
}

/* PSO3_ActionCtx_BuildRemapped(rules, card or 0, out or 0) (original: 0x8024B1A8): the action
 * record of the card's own attack state - the card as source, its action cards, its targets. */
void port_Action_BuildAttack(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], card = ctx->gpr[4], out = ctx->gpr[5];
    const u32 f = port_frame_enter(ctx, 0x90);
    const u32 action = f + 8;
    /* empty record first */
    guest_call(ctx, PSO3_ActionCtx_PrepareExec, action);
    if (card) {
        /* source = the card's own instance */
        g_w16(ctx, action + ACTION_SOURCE, guest_call(ctx, PSO3_Battle_ResolveCardRefOrReport, rules,
                                                        guest_call(ctx, PSO3_Card_GetInstanceId, card), 4));
        /* action cards and targets, each resolved from the card's stored reference */
        for (s32 i = 0; i < g_s8(ctx, card + ATK_ACTION_COUNT); i++)
            g_w16(ctx, action + ACTION_CARDS + (u32)i * 2,
                  guest_call(ctx, PSO3_Battle_ResolveCardRefOrReport, rules, (u32)g_s16(ctx, card + ATK_ACTION_CARDS + (u32)i * 2), 5));
        for (s32 i = 0; i < g_s8(ctx, card + ATK_TARGET_COUNT); i++)
            g_w16(ctx, action + ACTION_TARGETS + (u32)i * 2,
                  guest_call(ctx, PSO3_Battle_ResolveCardRefOrReport, rules, (u32)g_s16(ctx, card + ATK_TARGETS + (u32)i * 2), 6));
    }
    /* hand the record to the caller's buffer, if it gave one */
    if (out) guest_call(ctx, PSO3_ActionCtx_Copy, out, action);
    port_frame_leave(ctx, 0x90);
}

/* PSO3_ActionCtx_BuildRemappedPair(rules, attacker or 0, defender or 0, out or 0) (original:
 * 0x8024B058): the action record of the defender's answer - the defense cards it set against
 * this attacker, the defender itself (+8) and the attacker (+0x62). */
void port_Action_BuildDefense(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], attacker = ctx->gpr[4], defender = ctx->gpr[5], out = ctx->gpr[6];
    const u32 f = port_frame_enter(ctx, 0xA0);
    const u32 action = f + 8;
    guest_call(ctx, PSO3_ActionCtx_PrepareExec, action);
    if (defender && attacker) {
        /* the defense cards the defender set against this attacker, packed into the action cards */
        u32 n = 0;
        for (s32 i = 0; i < g_s8(ctx, defender + CARD_DEF_COUNT); i++) {
            if (g_s16(ctx, defender + CARD_DEF_CARD_ID + (u32)i * 2) == -1) continue;
            if (g_s16(ctx, defender + CARD_DEF_AGAINST + (u32)i * 2) != (int16_t)guest_call(ctx, PSO3_Card_GetInstanceId, attacker)) continue;
            g_w16(ctx, action + ACTION_CARDS + n * 2,
                  guest_call(ctx, PSO3_Battle_ResolveCardRefOrReport, rules, (u32)g_s16(ctx, defender + CARD_DEF_CARD_ID + (u32)i * 2), 7));
            n++;
        }
    }
    /* the defender is the record's target (+8), the attacker its field at +0x62 */
    if (defender)
        g_w16(ctx, action + ACTION_TARGETS, guest_call(ctx, PSO3_Battle_ResolveCardRefOrReport, rules,
                                                         guest_call(ctx, PSO3_Card_GetInstanceId, defender), 8));
    if (attacker)
        g_w16(ctx, action + ACTION_FIELD_62, guest_call(ctx, PSO3_Battle_ResolveCardRefOrReport, rules,
                                                          guest_call(ctx, PSO3_Card_GetInstanceId, attacker), 9));
    if (out) guest_call(ctx, PSO3_ActionCtx_Copy, out, action);
    port_frame_leave(ctx, 0xA0);
}

/* PSO3_CardAbility_ApplyLinkStatuses(rules, action record, only this card or -1) (original:
 * 0x8024B2A0): the action cards of the record fire their "played" abilities - event 0x29, then
 * 0x2B for a defense record (other card = the defender) or 0x2A for an attack record (other
 * card = the attacker). */
void port_CardAbility_ApplyLinkStatuses(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], action = ctx->gpr[4];
    const s32 only = (int16_t)ctx->gpr[5];
    port_frame_enter(ctx, 0x20);
    for (u32 p = action + ACTION_CARDS; g_s16(ctx, p) != -1; p += 2) {
        s32 id = g_s16(ctx, p);
        if (only != -1 && only != id) continue;
        /* defense record (+0x62 set): other card = the defender; else attack record: other = the attacker */
        if (g_s16(ctx, action + ACTION_FIELD_62) != -1) {
            fire(ctx, rules, EVENT_LINK_29, (u32)id, action, (u32)g_s16(ctx, action + ACTION_TARGETS));
            fire(ctx, rules, EVENT_LINK_2B, (u32)g_s16(ctx, p), action, (u32)g_s16(ctx, action + ACTION_TARGETS));
        } else {
            fire(ctx, rules, EVENT_LINK_29, (u32)id, action, (u32)g_s16(ctx, action + ACTION_SOURCE));
            fire(ctx, rules, EVENT_LINK_2A, (u32)g_s16(ctx, p), action, (u32)g_s16(ctx, action + ACTION_SOURCE));
        }
    }
    port_frame_leave(ctx, 0x20);
}

/* PSO3_CardAbility_ApplyToStoryCharacter(rules, session, card instance) (original: 0x8024B598):
 * event 1 for that card, with an empty action record; other card = the session's Story Character */
void port_CardAbility_FireEvent1(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], session = ctx->gpr[4], inst = ctx->gpr[5];
    const u32 f = port_frame_enter(ctx, 0x80);
    const u32 action = f + 8;
    guest_call(ctx, PSO3_ActionCtx_PrepareExec, action);
    /* the other card is the session's Story Character, or none (-1) when there is none */
    u32 sc = guest_call(ctx, PSO3_Session_GetStoryCharacter, session);
    u32 r = fire(ctx, rules, EVENT_01, inst, action, sc ? guest_call(ctx, PSO3_Card_GetInstanceId, sc) : 0xFFFFFFFFu);
    port_frame_leave(ctx, 0x80);
    ctx->gpr[3] = r;
}

/* PSO3_CardAbility_ExecuteAndSendEvent7E(rules, killer or 0, card) (original: 0x8024AB2C; called
 * by PSO3_Card_OnDestroyed): the "on destroyed" abilities.
 *   - Event 5 for the destroyed card and for each defense card it had set against the killer.
 *   - Every status 0x18 on the killer runs its effect.
 *   - The clients are told (effect 0x7E on the card, source = the killer). */
void port_CardAbility_OnDestroyed(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], killer = ctx->gpr[4], card = ctx->gpr[5];
    const u32 f = port_frame_enter(ctx, 0xF0);
    const u32 defense = f + 8, attack = f + 0x6C;
    /* the killer's attack record and the destroyed card's defense record against the killer */
    guest_call(ctx, PSO3_ActionCtx_PrepareExec, attack);
    guest_call(ctx, PSO3_ActionCtx_BuildRemapped, rules, killer, attack);
    guest_call(ctx, PSO3_ActionCtx_PrepareExec, defense);
    guest_call(ctx, PSO3_ActionCtx_BuildRemappedPair, rules, killer, card, defense);
    /* event 5 for the destroyed card itself, then for each defense card it had set against the killer */
    fire(ctx, rules, EVENT_ON_DESTROYED, guest_call(ctx, PSO3_Card_GetInstanceId, card), defense, 0xFFFFFFFFu);
    for (u32 p = defense + ACTION_CARDS; g_s16(ctx, p) != -1; p += 2) {
        u32 inst = guest_call(ctx, PSO3_Card_GetInstanceId, card);
        fire(ctx, rules, EVENT_ON_DESTROYED, (u32)g_s16(ctx, p), defense, inst);
    }
    /* the killer's 9 status slots: each "on kill" status runs its effect */
    for (u32 i = 0; killer && i < 9; i++) {
        u32 slot = killer + CARD_STATUS + i * 0x10;
        if (g_u8(ctx, slot + SLOT_OPCODE) != ST_ON_KILL) continue;
        port_branch("OnDestroyed abilities: status 0x18 on the killer");
        guest_call(ctx, PSO3_CardEffect_Apply_Thunk, rules, slot, killer, 0, 0, ST_ON_KILL, 4, 0xFFFFFFFFu);
    }
    /* tell the clients (effect 0x7E on the card, source = the killer's instance in the attack record) */
    guest_call(ctx, PSO3_Battle_SendCardEvent7E, rules, card, (u32)g_s16(ctx, attack + ACTION_SOURCE));
    port_frame_leave(ctx, 0xF0);
}

/* The three records every function below keeps in its frame (same places as the original). */
enum { F_DEFENSE2 = 0x08, F_DEFENSE = 0x6C, F_ATTACK = 0xD0 };

static u32 instance_or_none(CPUState* ctx, u32 card) {
    return card ? guest_call(ctx, PSO3_Card_GetInstanceId, card) : 0xFFFFFFFFu;
}

static u32 card_by_instance(CPUState* ctx, u32 rules, u32 p) {
    return guest_call(ctx, PSO3_Ctx_GetCardByHandle, g_u32(ctx, rules + RULES_SERVER), (u32)g_s16(ctx, p));
}

/* One event for a whole attack:
 *   1. The attacker's status slots get `event` with its attack record; each target's status
 *      slots get it with that target's defense record.
 *   2. The attacker's abilities fire (other card = its Story Character), then those of each of
 *      its action cards (other card = the attacker).
 *   3. For each target: event 0x0A for the target's abilities (other = the attacker), then
 *      `event` for each defense card it set against the attacker (other = the target).
 * given = a ready attack record, or 0 to build it from the card's attack state. */
static void attack_event(CPUState* ctx, u32 rules, u32 card, u32 given, u32 event) {
    const u32 f = port_frame_enter(ctx, 0x150);
    const u32 defense2 = f + F_DEFENSE2, defense = f + F_DEFENSE, attack = f + F_ATTACK;
    guest_call(ctx, PSO3_ActionCtx_PrepareExec, attack);
    if (given) guest_call(ctx, PSO3_ActionCtx_Copy, attack, given);
    else       guest_call(ctx, PSO3_ActionCtx_BuildRemapped, rules, card, attack);
    /* step 1: status slots (attacker with the attack record, each target with its defense record) */
    guest_call(ctx, PSO3_CardAbility_NotifyEvent, rules, attack, event, card, 4);
    for (u32 p = attack + ACTION_TARGETS; g_s16(ctx, p) != -1; p += 2) {
        u32 target = card_by_instance(ctx, rules, p);
        if (!target) continue;
        guest_call(ctx, PSO3_ActionCtx_PrepareExec, defense);
        guest_call(ctx, PSO3_ActionCtx_BuildRemappedPair, rules, card, target, defense);
        guest_call(ctx, PSO3_CardAbility_NotifyEvent, rules, defense, event, target, 4);
    }

    /* step 2: abilities of the attacker, then of its action cards */
    u32 sc_inst = instance_or_none(ctx, guest_call(ctx, PSO3_Card_GetOwnStoryCharacter, rules, card));
    fire(ctx, rules, event, guest_call(ctx, PSO3_Card_GetInstanceId, card), attack, sc_inst);
    for (u32 p = attack + ACTION_CARDS; g_s16(ctx, p) != -1; p += 2) {
        u32 inst = guest_call(ctx, PSO3_Card_GetInstanceId, card);
        fire(ctx, rules, event, (u32)g_s16(ctx, p), attack, inst);
    }

    /* step 3: abilities of each target and of the defense cards it set against the attacker */
    for (u32 p = attack + ACTION_TARGETS; g_s16(ctx, p) != -1; p += 2) {
        u32 target = card_by_instance(ctx, rules, p);
        if (!target) continue;
        guest_call(ctx, PSO3_ActionCtx_PrepareExec, defense2);
        guest_call(ctx, PSO3_ActionCtx_BuildRemappedPair, rules, card, target, defense2);
        u32 inst = guest_call(ctx, PSO3_Card_GetInstanceId, card);
        fire(ctx, rules, EVENT_0A, (u32)g_s16(ctx, p), defense2, inst);
        for (u32 q = defense2 + ACTION_CARDS; g_s16(ctx, q) != -1; q += 2) {
            inst = guest_call(ctx, PSO3_Card_GetInstanceId, target);
            fire(ctx, rules, event, (u32)g_s16(ctx, q), defense2, inst);
        }
    }
    port_frame_leave(ctx, 0x150);
}

/* PSO3_CardAbility_Execute(rules, attacker card) (original: 0x80249928; called when an attack's
 * state is reset = the attack is declared): event 0x0F everywhere it matters. */
void port_CardAbility_OnAttackDeclared(CPUState* ctx) {
    attack_event(ctx, ctx->gpr[3], ctx->gpr[4], 0, EVENT_ATTACK_DECLARED);
}

/* PSO3_CardAbility_ExecuteForTurnPlayer(rules, card) (original: 0x80249B1C): the same with
 * event 0x0E, and only while it is the turn of the card's player. */
void port_CardAbility_OnTurnPlayerAttack(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], card = ctx->gpr[4];
    if (!guest_call(ctx, PSO3_Player_IsMyTurn, guest_call(ctx, PSO3_Card_GetSession, card))) return;
    attack_event(ctx, rules, card, 0, EVENT_0E);
}

/* PSO3_CardAbility_BroadcastEvent_Base0a(rules, card, attack record or 0) (original: 0x80249D24;
 * called by the action queue after the action cards fired): the same with event 0x0A. */
void port_CardAbility_QueuedEvent0A(CPUState* ctx) {
    attack_event(ctx, ctx->gpr[3], ctx->gpr[4], ctx->gpr[5], EVENT_0A);
}

/* A phase of an attack has a group of triggers:
 *   main     for every card involved
 *   own      a second one for the attacker and its action cards
 *   owner    one for the attacker - or, when the attacker is an item, for the Story Character
 *            that holds it instead
 *   target   a second one for the targets (and their defense cards) */
typedef struct {
    u32 main, own, owner, target;
    int target_by_card;     /* the target's instance is read from the card, not from the record */
    int defense_cards;      /* the defense cards of each target fire too */
} Phase;

/*   1. Status slots: the attacker's get main + own, the owner's get `owner`, each target's get
 *      main + target (with that target's defense record).
 *   2. Abilities: the attacker's main + own, the owner's `owner` (other card = the Story
 *      Character), then main + own for each action card (other = the attacker).
 *   3. For each target: main + target (other = the attacker), then the same for each of its
 *      defense cards (other = the target) if the phase has that. */
static void attack_phase(CPUState* ctx, u32 rules, u32 card, u32 given, const Phase* ph) {
    const u32 f = port_frame_enter(ctx, 0x160);
    const u32 defense2 = f + F_DEFENSE2, defense = f + F_DEFENSE, attack = f + F_ATTACK;
    guest_call(ctx, PSO3_ActionCtx_PrepareExec, attack);
    if (given) guest_call(ctx, PSO3_ActionCtx_Copy, attack, given);
    else       guest_call(ctx, PSO3_ActionCtx_BuildRemapped, rules, card, attack);
    /* the owner of the triggers: the card itself, or the Story Character holding it if it is an item */
    u32 sc = guest_call(ctx, PSO3_Card_GetOwnStoryCharacter, rules, card);
    u32 sc_inst = instance_or_none(ctx, sc);
    u32 owner = card;
    if (guest_call(ctx, PSO3_Card_GetDefRecord, card)
        && g_u8(ctx, guest_call(ctx, PSO3_Card_GetDefRecord, card) + RECORD_TYPE) == RECORD_TYPE_ITEM && sc)
        owner = sc;

    /* step 1: status slots */
    guest_call(ctx, PSO3_CardAbility_NotifyEvent, rules, attack, ph->main, card, 4);
    guest_call(ctx, PSO3_CardAbility_NotifyEvent, rules, attack, ph->own, card, 4);
    if (owner) guest_call(ctx, PSO3_CardAbility_NotifyEvent, rules, attack, ph->owner, owner, 4);
    for (u32 p = attack + ACTION_TARGETS; g_s16(ctx, p) != -1; p += 2) {
        u32 target = card_by_instance(ctx, rules, p);
        if (!target) continue;
        guest_call(ctx, PSO3_ActionCtx_PrepareExec, defense);
        guest_call(ctx, PSO3_ActionCtx_BuildRemappedPair, rules, card, target, defense);
        guest_call(ctx, PSO3_CardAbility_NotifyEvent, rules, defense, ph->main, target, 4);
        guest_call(ctx, PSO3_CardAbility_NotifyEvent, rules, defense, ph->target, target, 4);
    }

    /* step 2: abilities of the attacker, the owner and the action cards */
    fire(ctx, rules, ph->main, guest_call(ctx, PSO3_Card_GetInstanceId, card), attack, sc_inst);
    fire(ctx, rules, ph->own, guest_call(ctx, PSO3_Card_GetInstanceId, card), attack, sc_inst);
    if (owner) fire(ctx, rules, ph->owner, guest_call(ctx, PSO3_Card_GetInstanceId, owner), attack, sc_inst);
    for (u32 p = attack + ACTION_CARDS; g_s16(ctx, p) != -1; p += 2) {
        u32 inst = guest_call(ctx, PSO3_Card_GetInstanceId, card);
        fire(ctx, rules, ph->main, (u32)g_s16(ctx, p), attack, inst);
        inst = guest_call(ctx, PSO3_Card_GetInstanceId, card);
        fire(ctx, rules, ph->own, (u32)g_s16(ctx, p), attack, inst);
    }

    for (u32 p = attack + ACTION_TARGETS; g_s16(ctx, p) != -1; p += 2) {
        u32 target = card_by_instance(ctx, rules, p);
        if (!target) continue;
        guest_call(ctx, PSO3_ActionCtx_PrepareExec, defense2);
        guest_call(ctx, PSO3_ActionCtx_BuildRemappedPair, rules, card, target, defense2);
        /* step 3: the targets (main + target trigger), then their defense cards if the phase has them */
        const u32 events[2] = { ph->main, ph->target };
        for (int e = 0; e < 2; e++) {
            u32 inst = guest_call(ctx, PSO3_Card_GetInstanceId, card);
            u32 id = ph->target_by_card ? guest_call(ctx, PSO3_Card_GetInstanceId, target) : (u32)g_s16(ctx, p);
            fire(ctx, rules, events[e], id, defense2, inst);
        }
        if (!ph->defense_cards) continue;
        for (u32 q = defense2 + ACTION_CARDS; g_s16(ctx, q) != -1; q += 2)
            for (int e = 0; e < 2; e++) {
                u32 inst = guest_call(ctx, PSO3_Card_GetInstanceId, target);
                fire(ctx, rules, events[e], (u32)g_s16(ctx, q), defense2, inst);
            }
    }
    port_frame_leave(ctx, 0x160);
}

/* PSO3_CardAbility_BroadcastEvent_Base22(rules, card, attack record or 0) (original: 0x80249F34;
 * the action queue's last event of an action): triggers 0x3D / 0x3E / 0x22 / 0x3F. */
void port_CardAbility_QueuedEvent3D(CPUState* ctx) {
    static const Phase ph = { EVENT_3D, EVENT_3E, EVENT_22, EVENT_3F, 1, 0 };
    attack_phase(ctx, ctx->gpr[3], ctx->gpr[4], ctx->gpr[5], &ph);
}

/* PSO3_CardAbility_ExecuteWithStatus(rules, card) (original: 0x8024A244; PSO3_Attack_Execute
 * calls it after the attack power is computed and before the support bonus): triggers
 * 0x03 / 0x0D / 0x21 / 0x17. */
void port_CardAbility_AttackEvent03(CPUState* ctx) {
    static const Phase ph = { EVENT_03, EVENT_0D, EVENT_21, EVENT_17, 1, 1 };
    attack_phase(ctx, ctx->gpr[3], ctx->gpr[4], 0, &ph);
}

/* PSO3_CardAbility_BroadcastEvent_Base02(rules, card) (original: 0x8024AC5C; PSO3_Attack_Execute
 * calls it after the final power is known, before the hits land): triggers
 * 0x02 / 0x0C / 0x20 / 0x16. */
void port_CardAbility_AttackEvent02(CPUState* ctx) {
    static const Phase ph = { EVENT_02, EVENT_0C, EVENT_20, EVENT_16, 0, 1 };
    attack_phase(ctx, ctx->gpr[3], ctx->gpr[4], 0, &ph);
}

/* PSO3_CardAbility_BroadcastEvent_Base01(rules, attacker, defender) (original: 0x8024AFA4;
 * PSO3_Attack_Execute calls it for each target first): events 1 and 0x15 for each defense card
 * the defender set against this attacker (other card = the defender). */
void port_CardAbility_DefenseCardsEvent01(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], attacker = ctx->gpr[4], defender = ctx->gpr[5];
    const u32 f = port_frame_enter(ctx, 0x80);
    const u32 defense = f + 8;
    guest_call(ctx, PSO3_ActionCtx_PrepareExec, defense);
    guest_call(ctx, PSO3_ActionCtx_BuildRemappedPair, rules, attacker, defender, defense);
    /* every defense card gets event 1 then event 0x15 (other card = the defender) */
    for (u32 q = defense + ACTION_CARDS; g_s16(ctx, q) != -1; q += 2) {
        u32 inst = guest_call(ctx, PSO3_Card_GetInstanceId, defender);
        fire(ctx, rules, EVENT_01, (u32)g_s16(ctx, q), defense, inst);
        inst = guest_call(ctx, PSO3_Card_GetInstanceId, defender);
        fire(ctx, rules, EVENT_15, (u32)g_s16(ctx, q), defense, inst);
    }
    port_frame_leave(ctx, 0x80);
}

/* PSO3_CardAbility_BroadcastEvent_Queued01(rules, action record) (original: 0x8024B380; the
 * action queue calls it when it takes up an action): the record becomes the rules object's
 * current action, then its action cards fire.
 *   - a defense record: events 1 and 0x15 (other card = the defender), if the defender resolves
 *   - an attack record: events 1 and 0x0B (other card = the attacker); then events 0x33 and
 *     0x34 for the attacker itself and 0x35 for each target (other = the attacker). */
void port_CardAbility_QueuedActionCards(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], action = ctx->gpr[4];
    port_frame_enter(ctx, 0x20);
    /* the record becomes the rules object's current action */
    guest_call(ctx, PSO3_ActionCtx_Copy, rules + RULES_CURRENT_ACTION, action);
#define RESOLVE(off_or_ptr, code) guest_call(ctx, PSO3_Battle_ResolveCardRefOrReport, rules, (u32)g_s16(ctx, (off_or_ptr)), (code))
    for (u32 p = action + ACTION_CARDS; (int16_t)RESOLVE(p, 0x1E) != -1; p += 2) {
        if ((int16_t)RESOLVE(action + ACTION_FIELD_62, 0x1F) != -1) {
            u32 defender = RESOLVE(action + ACTION_TARGETS, 0x20);
            if ((int16_t)defender == -1) continue;
            fire(ctx, rules, EVENT_01, (u32)g_s16(ctx, p), action, defender);
            fire(ctx, rules, EVENT_15, (u32)g_s16(ctx, p), action, defender);
        } else {
            u32 attacker = RESOLVE(action + ACTION_SOURCE, 0x21);
            fire(ctx, rules, EVENT_01, (u32)g_s16(ctx, p), action, attacker);
            attacker = RESOLVE(action + ACTION_SOURCE, 0x22);
            fire(ctx, rules, EVENT_0B, (u32)g_s16(ctx, p), action, attacker);
        }
    }
    /* attack record only: events 0x33 / 0x34 for the attacker itself, 0x35 for each target */
    if (g_s16(ctx, action + ACTION_FIELD_62) == -1) {
        u32 other = RESOLVE(action + ACTION_SOURCE, 0x23);
        u32 self = RESOLVE(action + ACTION_SOURCE, 0x25);
        fire(ctx, rules, EVENT_33, self, action, other);
        other = RESOLVE(action + ACTION_SOURCE, 0x24);
        self = RESOLVE(action + ACTION_SOURCE, 0x26);
        fire(ctx, rules, EVENT_34, self, action, other);
        for (u32 p = action + ACTION_TARGETS; (int16_t)RESOLVE(p, 0x27) != -1; p += 2)
            fire(ctx, rules, EVENT_35, (u32)g_s16(ctx, p), action, (u32)g_s16(ctx, action + ACTION_SOURCE));
    }
#undef RESOLVE
    port_frame_leave(ctx, 0x20);
}
