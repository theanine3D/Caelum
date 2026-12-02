/* damage.c - how a hit turns into damage (see port.h for the rules of a port, layout.h for the offsets). */
#include "port.h"
#include "layout.h"
#include "pso_build.h"



/* Status-slot opcodes (the `opcode` byte of a card's status slots) */
enum {
    STATUS_TEAM_POOL      = 0x3F,   /* the team's damage pool absorbs the hit */
    STATUS_IGNORE_SMALL   = 0x6E,   /* damage <= magnitude is ignored */
    STATUS_HALVE_BIG      = 0x72,   /* damage >= magnitude is halved */
    STATUS_IGNORE_BIG     = 0x73,   /* damage >= magnitude is ignored */
    STATUS_POWER_BY_TARGET = 0x5F,  /* fixes the attack power against the card named in the slot's target field */
    STATUS_POWER_BY_EXTRA  = 0x60,  /* same, against the card named in the slot's extra field */
    STATUS_POWER_SCALE     = 0x7D,  /* attacker: scales the power; target: the attack does nothing */
    STATUS_ITEM_LOSS_GUARD = 0x5C,  /* the Story Character does not lose HP when its item is destroyed */
};

/* Assist effect codes used here (ASSIST_TEAM_POOL, ASSIST_GAUGE_ON_LOSS, ASSIST_RETURN_TO_HAND: layout.h) */
enum {
    ASSIST_NULLIFY_STRONG = 0x08,   /* the attacker's player: an attack that would do 7 or more is nullified */
    ASSIST_WEAK_ATTACKER  = 0x26,   /* the attacker's player: a non-Story-Character attacker hits for 2 */
    ASSIST_NO_PHYSICAL    = 0x1C,   /* the defender's player: a physical attack (action kind 1) does nothing */
};

enum {
    GUARD_NO_DAMAGE   = 0x10,       /* card guard bit: the card takes no damage */
    GUARD_FORCED_HIT  = 0x20,       /* card guard bit: the damage step runs even with no power waiting */
    CARD_FLAG_HURT    = 0x4,        /* card flag: the last hit did damage */
    CARD_FLAGS_HIT_MASK = 0xC,      /* card flags cleared at the start of PSO3_Card_ApplyDamage */
    POWER_STAT_CAP    = 99,         /* power / defense in the hit packet are capped at 99 */
    DAMAGE_PCT_RANGE  = 0x63,       /* PSO3_RandBelow range for a percent roll (0..98) */
    ACTION_KIND_PHYSICAL = 1,       /* attacker action kind 1 = a physical attack */
    ACTION_KIND_HEAL     = 3,       /* attacker action kind 3 = heals */
    POWER_SCALE_POOL_OFFSET = 0x4000, /* GUEST_R2 - 0x4000: f32 1.5, the power multiplier of status 0x7D */
};

/* hit packet (kind 06) fields, relative to the packet object */
enum {
    PKT_ATTACKER  = 0x08,           /* s16 attacker instance */
    PKT_TARGET    = 0x0A,           /* s16 target instance */
    PKT_AMOUNT    = 0x0C,           /* u8 amount (healing: negated heal; kind 4: 0; kind 0x41: 1) */
    PKT_POWER     = 0x0D,           /* u8 power (capped at 99) */
    PKT_DEFENSE   = 0x0E,           /* u8 defense (capped at 99) */
    PKT_REDUCTION = 0x0F,           /* u8 reduction (healing: the heal amount) */
    PKT_KIND      = 0x10,           /* u8 kind of hit */
    PKT_EFFECT    = 0x11,           /* u8 effect code (kind 4) */
    PKT_KIND_HIT       = 1,
    PKT_KIND_PREVENTED = 4,
    PKT_KIND_ITEM_LOSS = 0x41,
    PKT_EFFECT_SAVED   = 0x7D,
};

/* stack slots of port_Card_ApplyOneHit (frame-relative) */
enum {
    ONEHIT_STK_DAMAGE   = 0x08,     /* s32 damage, modified in place */
    ONEHIT_STK_PACKET   = 0x0C,     /* the event packet object */
    ONEHIT_STK_ATTACKER = 0x14,     /* packet +8: attacker instance */
    ONEHIT_STK_TARGET   = 0x16,     /* packet +0xA: target instance */
    ONEHIT_STK_DAMAGE_BYTE = 0x18,  /* packet +0xC: damage (one byte) */
    ONEHIT_STK_KIND     = 0x1C,     /* packet +0x10: kind of hit */
    ONEHIT_KIND_FLAGGED = 1,        /* kind when `flag` is set */
    ONEHIT_KIND_DEFAULT = 0x11,     /* kind when `flag` is clear */
};

/* stack slots of port_Card_ApplyDamage (frame-relative) */
enum {
    DMG_STK_ARG0     = 0x08,        /* stack arguments of PSO3_Combat_ResolveInterceptor (args 9..12) */
    DMG_STK_ARG1     = 0x0C,
    DMG_STK_ARG2     = 0x10,
    DMG_STK_ARG3     = 0x14,
    DMG_STK_DEALT    = 0x18,        /* s32 damage actually dealt by one hit */
    DMG_STK_CANCEL   = 0x1C,        /* s32 set when an interceptor cancels the damage */
    DMG_STK_DAMAGE   = 0x20,        /* s32 damage */
    DMG_STK_REDUCTION = 0x24,       /* s32 reduction */
    DMG_STK_DEFENSE  = 0x28,        /* s32 defense */
    DMG_STK_POWER    = 0x2C,        /* s32 power */
    DMG_STK_PACKET   = 0x30,        /* the hit packet object */
};

/* stack slots of port_Combat_TryPreventLethal / port_Card_OnDestroyed (frame-relative) */
enum {
    PREVENT_STK_OUT    = 0x08,      /* out slot of PSO3_SC_LookupAffinityPair */
    PREVENT_STK_PACKET = 0x0C,      /* the hit packet object */
    DESTROY_STK_PACKET = 0x08,      /* the effect packet object */
};

/* PSO3_Combat_ApplyDamageModifiers(rules, target card, s32* damage, attacker instance)
 * (original: 0x8024A940, called by PSO3_Card_ApplyOneHit for every hit).
 *
 * The target's status effects get a say in the damage it is about to take. Each of its nine
 * status slots counts only if its source is not suppressed and its condition holds for this
 * target/attacker pair. Then:
 *   0x3F  the team's damage pool absorbs the hit (and is used up by it); the clients are told
 *   0x6E  damage of `magnitude` or LESS is ignored
 *   0x72  damage of `magnitude` or MORE is halved (rounded toward zero)
 *   0x73  damage of `magnitude` or MORE is ignored
 * Slots are applied in order, each on the result of the one before. */
void port_Combat_ApplyDamageModifiers(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], card = ctx->gpr[4], p_damage = ctx->gpr[5], attacker_inst = ctx->gpr[6];
    port_frame_enter(ctx, 0x30);                /* no locals of its own; keeps the callees' frames where they were */

    u32 attacker = guest_call(ctx, PSO3_Ctx_GetCardByHandle, g_u32(ctx, rules + RULES_SERVER), attacker_inst);
    s32 attacker_field = attacker ? g_s8(ctx, attacker + CARD_ATK_FIELD75) : 0;

    for (int i = 0; i < 9; i++) {
        const u32 slot = card + CARD_STATUS + 0x10 * (u32)i;

        u32 inst = guest_call(ctx, PSO3_Card_GetInstanceId, card);
        if (guest_call(ctx, PSO3_StatusSlot_IsSourceSuppressed, rules, slot, inst)) continue;
        s32 opcode = g_s8(ctx, slot + SLOT_OPCODE);
        if (opcode == 0) continue;

        inst = guest_call(ctx, PSO3_Card_GetInstanceId, card);
        u32 server = g_u32(ctx, rules + RULES_SERVER);
        if (!guest_call(ctx, PSO3_StatusSlot_EvalConditionByHandles, g_u32(ctx, server + SERVER_COND_CTX),
                        (u32)g_s16(ctx, slot + SLOT_COND), inst, attacker_inst,
                        (u32)g_s8(ctx, slot + SLOT_COND_ARG), (u32)attacker_field))
            continue;

        s32 damage = g_s32(ctx, p_damage);
        s32 magnitude = g_s16(ctx, slot + SLOT_MAGNITUDE);
        switch (opcode) {
        case STATUS_TEAM_POOL: {
            port_branch("DamageModifiers: 0x3F team pool");
            u32 session = guest_call(ctx, PSO3_Card_GetSession, card);
            if (!session) break;
            u32 team = guest_call(ctx, PSO3_Session_GetTeamIndex, session);
            u32 pool_addr = g_u32(ctx, rules + RULES_SERVER) + SERVER_TEAM_POOL + 4 * team;
            s32 pool = g_s32(ctx, pool_addr), absorbed;
            if (pool >= damage) {               /* the pool takes all of it */
                g_w32(ctx, pool_addr, (u32)(pool - damage));
                g_w32(ctx, p_damage, 0);
                absorbed = damage;
            } else {                            /* the pool is used up, the rest goes through */
                g_w32(ctx, p_damage, (u32)(damage - pool));
                g_w32(ctx, g_u32(ctx, rules + RULES_SERVER) + SERVER_TEAM_POOL + 4 * team, 0);
                absorbed = pool;
            }
            guest_call(ctx, PSO3_Battle_SendCardStatsEvent, rules, card, attacker_inst, (u32)-absorbed, 1);
            guest_call(ctx, PSO3_Battle_RecalcAtkLevel, rules, team);
            break;
        }
        case STATUS_IGNORE_SMALL:
            port_branch("DamageModifiers: 0x6E ignore small");
            if (damage <= magnitude) g_w32(ctx, p_damage, 0);
            break;
        case STATUS_HALVE_BIG:
            port_branch("DamageModifiers: 0x72 halve big");
            if (damage >= magnitude) g_w32(ctx, p_damage, (u32)(damage / 2));
            break;
        case STATUS_IGNORE_BIG:
            port_branch("DamageModifiers: 0x73 ignore big");
            if (damage >= magnitude) g_w32(ctx, p_damage, 0);
            break;
        default:
            break;
        }
    }
    port_frame_leave(ctx, 0x30);
}

/* PSO3_Card_ApplyOneHit(card, damage, attacker card, hit record or NULL, flag, s32* damage out or NULL)
 * (original: 0x8023792C).
 *
 * One hit lands on `card`:
 *   1. the card's status effects adjust the damage (PSO3_Combat_ApplyDamageModifiers);
 *   2. for every assist of the owner with effect 0x2D, the team's damage pool absorbs what it
 *      can (never more than it holds, never a negative amount), and the clients are told;
 *   3. a card with guard bit 0x10 takes nothing;
 *   4. HP drops (clamped to 0..max), the players' statistics are updated, the card remembers the
 *      hit and gets flag 0x4 if it hurt; at 0 HP the card is destroyed (PSO3_Card_OnDestroyed);
 *   5. the "hit" event packet (kind 06: attacker instance, target instance, damage) is sent;
 *   6. a team that shares HP is brought in line, and a Story Character's damage is counted. */
void port_Card_ApplyOneHit(CPUState* ctx) {
    const u32 card = ctx->gpr[3], damage_in = ctx->gpr[4], attacker = ctx->gpr[5];
    const u32 hit_record = ctx->gpr[6], flag = ctx->gpr[7], p_damage_out = ctx->gpr[8];
    const u32 frame = port_frame_enter(ctx, 0x40);
    const u32 p_damage = frame + ONEHIT_STK_DAMAGE, packet = frame + ONEHIT_STK_PACKET;

    g_w32(ctx, p_damage, damage_in);

    /* 1 */
    u32 attacker_inst = guest_call(ctx, PSO3_Card_GetInstanceId, attacker);
    guest_call(ctx, PSO3_Combat_ApplyDamageModifiers, g_u32(ctx, g_u32(ctx, card + CARD_SERVER) + SERVER_RULES),
               card, p_damage, attacker_inst);

    /* 2 */
    s32 assists = (s32)guest_call(ctx, PSO3_AssistList_Rebuild, g_u32(ctx, g_u32(ctx, card + CARD_SERVER) + SERVER_ASSISTS),
                                  (u32)g_s16(ctx, card + CARD_OWNER_SLOT));
    for (s32 i = 0; i < assists; i++) {
        if (guest_call(ctx, PSO3_AssistList_GetEffectCodeAt, g_u32(ctx, g_u32(ctx, card + CARD_SERVER) + SERVER_ASSISTS),
                       (u32)i) != ASSIST_TEAM_POOL)
            continue;
        port_branch("ApplyOneHit: assist 0x2D team pool");
#if PSO_THIS_BUILD == PSO_BUILD_NTSC
        /* NTSC-U build only (compare 0x80237180 with the PAL body): the team pool counts only when the attacking card's byte
         * +0x75 is 1; the PAL build always lets it absorb */
        if (g_u8(ctx, attacker + 0x75) != 1) continue;
#endif
        u32 team = guest_call(ctx, PSO3_Session_GetTeamIndex, g_u32(ctx, card + CARD_SESSION));
        u32 pool_addr = g_u32(ctx, card + CARD_SERVER) + SERVER_TEAM_POOL + 4 * team;
        s32 pool = g_s32(ctx, pool_addr), damage = g_s32(ctx, p_damage);
        s32 absorbed = pool < damage ? pool : damage;
        if (absorbed < 0) absorbed = 0;
        s32 left = pool - absorbed;
        g_w32(ctx, pool_addr, (u32)(left > 0 ? left : 0));
        g_w32(ctx, p_damage, (u32)(g_s32(ctx, p_damage) - absorbed));
        guest_call(ctx, PSO3_Battle_ComputeTeamCounter, g_u32(ctx, card + CARD_SERVER), team);
        guest_call(ctx, PSO3_TCardServer_BroadcastRulesIfChanged, g_u32(ctx, card + CARD_SERVER), 0);
#if PSO_THIS_BUILD != PSO_BUILD_NTSC
        /* the NTSC-U build does not tell the clients about the absorbed amount here (no GetInstanceId / SendCardStatsEvent) */
        attacker_inst = guest_call(ctx, PSO3_Card_GetInstanceId, attacker);
        guest_call(ctx, PSO3_Battle_SendCardStatsEvent, g_u32(ctx, g_u32(ctx, card + CARD_SERVER) + SERVER_RULES),
                   card, attacker_inst, (u32)-absorbed, 1);
#endif
        if (hit_record)
            g_w8(ctx, hit_record + HITSTATS_ABSORBED, g_u8(ctx, hit_record + HITSTATS_ABSORBED) + (u32)absorbed);
    }

    /* 3 */
    if (guest_call(ctx, PSO3_BitSet_Test, card + CARD_GUARD_BITS, GUARD_NO_DAMAGE)) {
        port_branch("ApplyOneHit: guard bit 0x10 (no damage)");
        g_w32(ctx, p_damage, 0);
    }

    /* 4 */
    g_w32(ctx, card + CARD_HP, (u32)(g_s32(ctx, card + CARD_HP) - g_s32(ctx, p_damage)));
    u32 attacker_session = guest_call(ctx, PSO3_Card_GetSession, attacker);
    g_w16(ctx, attacker_session + SESSION_DMG_DEALT, g_u16(ctx, attacker_session + SESSION_DMG_DEALT) + g_u32(ctx, p_damage));
    u32 owner_session = g_u32(ctx, card + CARD_SESSION);
    g_w16(ctx, owner_session + SESSION_DMG_TAKEN, g_u16(ctx, owner_session + SESSION_DMG_TAKEN) + g_u32(ctx, p_damage));

    s32 hp = g_s32(ctx, card + CARD_HP);
    if (hp < 0) hp = 0;
    else if (hp > g_s32(ctx, card + CARD_MAX_HP)) hp = g_s32(ctx, card + CARD_MAX_HP);
    g_w32(ctx, card + CARD_HP, (u32)hp);

    if (g_s32(ctx, p_damage) > 0) {
        attacker_session = guest_call(ctx, PSO3_Card_GetSession, attacker);
        if ((s32)g_u16(ctx, attacker_session + SESSION_MAX_HIT) < g_s32(ctx, p_damage))
            g_w16(ctx, attacker_session + SESSION_MAX_HIT, g_u32(ctx, p_damage));
    }
    g_w16(ctx, card + CARD_LAST_DAMAGE, g_u32(ctx, p_damage));
    if (g_s32(ctx, p_damage) > 0)
        g_w32(ctx, card + CARD_FLAGS, g_u32(ctx, card + CARD_FLAGS) | CARD_FLAG_HURT);
    if (g_s32(ctx, card + CARD_HP) <= 0) {
        port_branch("ApplyOneHit: card destroyed");
        guest_call(ctx, PSO3_Card_OnDestroyed, card, attacker);
    }

    /* 5: the event packet is built in the frame: +0x14 attacker instance, +0x16 target instance,
     * +0x18 damage (one byte), +0x1C the kind of hit (1 when `flag` is set, else 0x11) */
    guest_call(ctx, PSO3_BattlePkt_InitKind06, packet);
    guest_call(ctx, PSO3_CardSlotRef_Clear, frame + ONEHIT_STK_ATTACKER);
    if (hit_record)
        guest_call(ctx, PSO3_BattlePkt_CopySubHeader, packet, hit_record);
    g_w8(ctx, frame + ONEHIT_STK_KIND, flag ? ONEHIT_KIND_FLAGGED : ONEHIT_KIND_DEFAULT);
    g_w16(ctx, frame + ONEHIT_STK_ATTACKER, (u32)g_s16(ctx, attacker + CARD_INSTANCE));
    g_w16(ctx, frame + ONEHIT_STK_TARGET, (u32)g_s16(ctx, card + CARD_INSTANCE));
    g_w8(ctx, frame + ONEHIT_STK_DAMAGE_BYTE, g_u32(ctx, p_damage));
    guest_call(ctx, PSO3_BattlePkt_Hook_Nop, packet);
    guest_call(ctx, PSO3_BattlePkt_SwapAndDecodeBody, packet);
    guest_call(ctx, PSO3_Battle_SendEventPacket, g_u32(ctx, card + CARD_SERVER), packet);

    /* 6 */
    guest_call(ctx, PSO3_Team_SyncSharedHP, card);
    s32 type = g_s8(ctx, g_u32(ctx, card + CARD_RECORD) + RECORD_TYPE);
    if (type == 0 || type == 1) {
        owner_session = g_u32(ctx, card + CARD_SESSION);
        g_w16(ctx, owner_session + SESSION_SC_DMG, g_u16(ctx, owner_session + SESSION_SC_DMG) + g_u32(ctx, p_damage));
    }
    if (p_damage_out)
        g_w32(ctx, p_damage_out, g_u32(ctx, p_damage));
    port_frame_leave(ctx, 0x40);
}

/* PSO3_Card_ApplyDamage(card, attacker card) (original: 0x80237C14).
 *
 * Applies the attack power waiting on `card` (card+0x163, put there by the attack resolution).
 *
 *   - Nothing to do without an attacker, or with no power waiting and guard bit 0x20 clear.
 *   - A healing action (attacker +0x75 == 3) adds its amount once per hit, capped at max HP, and
 *     sends the hit packet with the negated amount.
 *   - Otherwise: power overrides, then PSO3_Card_ComputeDamageComponents fills in power, defense
 *     and a reduction; damage = max(power - defense, 0) - reduction. An interceptor card may take
 *     the hit instead of `card` (PSO3_Combat_ResolveInterceptor), which can also cancel the damage.
 *     Unless either card is already destroyed, a "prevent lethal" effect gets its chance.
 *   - The target takes the damage once per hit of the action (a destroyed target gets a single
 *     zero hit, for its packet); if an interceptor took it, `card` still gets a zero hit.
 *   - Statistics are counted and all player summaries are sent. */
void port_Card_ApplyDamage(CPUState* ctx) {
    const u32 card = ctx->gpr[3], attacker = ctx->gpr[4];
    if (!attacker) return;
    const u32 f = port_frame_enter(ctx, 0x60);
    const u32 p_dealt = f + DMG_STK_DEALT, p_cancel = f + DMG_STK_CANCEL, p_damage = f + DMG_STK_DAMAGE;
    const u32 p_reduction = f + DMG_STK_REDUCTION, p_defense = f + DMG_STK_DEFENSE, p_power = f + DMG_STK_POWER, packet = f + DMG_STK_PACKET;

    g_w32(ctx, card + CARD_FLAGS, g_u32(ctx, card + CARD_FLAGS) & ~(u32)CARD_FLAGS_HIT_MASK);
    g_w32(ctx, p_power, 0);
    g_w32(ctx, p_defense, 0);
    g_w32(ctx, p_reduction, 0);
    g_w32(ctx, p_defense, guest_call(ctx, PSO3_Card_GetDefense, card, attacker));
    int forced = guest_call(ctx, PSO3_BitSet_Test, card + CARD_GUARD_BITS, GUARD_FORCED_HIT) != 0;
    s32 waiting = g_s8(ctx, card + CARD_INCOMING_POWER);
    g_w32(ctx, p_power, (u32)waiting);
    if (waiting == 0 && !forced) { port_frame_leave(ctx, 0x60); return; }

    /* the hit packet (kind 06): +8 attacker instance, +0xA target instance, +0xC healed amount
     * (negated), +0xD power, +0xE defense, +0xF reduction / heal amount, +0x10 kind of hit */
    guest_call(ctx, PSO3_BattlePkt_InitKind06, packet);
    guest_call(ctx, PSO3_CardSlotRef_Clear, packet + PKT_ATTACKER);
    g_w8(ctx, packet + PKT_KIND, PKT_KIND_HIT);
    g_w16(ctx, packet + PKT_ATTACKER, (u32)g_s16(ctx, attacker + CARD_INSTANCE));
    g_w16(ctx, packet + PKT_TARGET, (u32)g_s16(ctx, card + CARD_INSTANCE));

    if (g_u8(ctx, attacker + ATK_ACTION_KIND) == ACTION_KIND_HEAL) {           /* a healing action */
        port_branch("ApplyDamage: healing action");
        for (s32 i = 0; i < g_s8(ctx, attacker + ATK_HIT_COUNT); i++) {
            g_w32(ctx, card + CARD_HP, (u32)(g_s32(ctx, card + CARD_HP) + g_s8(ctx, attacker + ATK_HEAL_AMOUNT)));
            if (g_s32(ctx, card + CARD_HP) > g_s32(ctx, card + CARD_MAX_HP))
                g_w32(ctx, card + CARD_HP, g_u32(ctx, card + CARD_MAX_HP));
        }
        guest_call(ctx, PSO3_Team_SyncSharedHP, card);
        s32 amount = g_s8(ctx, attacker + ATK_HEAL_AMOUNT);
        g_w8(ctx, packet + PKT_REDUCTION, (u32)amount);
        g_w32(ctx, p_reduction, (u32)amount);
        g_w8(ctx, packet + PKT_AMOUNT, (u32)-amount);
        guest_call(ctx, PSO3_BattlePkt_Hook_Nop, packet);
        guest_call(ctx, PSO3_BattlePkt_SwapAndDecodeBody, packet);
        guest_call(ctx, PSO3_Battle_SendEventPacket, g_u32(ctx, card + CARD_SERVER), packet);
        port_frame_leave(ctx, 0x60);
        return;
    }

    u32 attacker_inst = guest_call(ctx, PSO3_Card_GetInstanceId, attacker);
    guest_call(ctx, PSO3_Combat_ApplyPowerOverrides, g_u32(ctx, g_u32(ctx, card + CARD_SERVER) + SERVER_RULES),
               card, p_power, attacker_inst);
    guest_call(ctx, PSO3_Card_ComputeDamageComponents, card, attacker, p_power, p_defense, p_reduction);

    s32 damage = g_s32(ctx, p_power) - g_s32(ctx, p_defense);
    s32 reduction = g_s32(ctx, p_reduction);
    g_w32(ctx, p_cancel, 0);
    if (damage < 0) damage = 0;
    g_w32(ctx, p_damage, (u32)damage);
    damage -= reduction;
    g_w32(ctx, p_damage, (u32)damage);
    g_w16(ctx, card + CARD_NET_DAMAGE, (u32)damage);

    /* who takes it: an interceptor, or the card itself (four more arguments go on the stack) */
    attacker_inst = guest_call(ctx, PSO3_Card_GetInstanceId, attacker);
    u32 card_inst = guest_call(ctx, PSO3_Card_GetInstanceId, card);
    g_w32(ctx, f + DMG_STK_ARG0, p_cancel);
    g_w32(ctx, f + DMG_STK_ARG1, 0xFFFFFFFFu);
    g_w32(ctx, f + DMG_STK_ARG2, 0);
    g_w32(ctx, f + DMG_STK_ARG3, 0xFFFFFFFFu);
    u32 target = guest_call(ctx, PSO3_Combat_ResolveInterceptor, g_u32(ctx, g_u32(ctx, card + CARD_SERVER) + SERVER_RULES),
                            card_inst, 1, 0, attacker_inst, 0xFFFFFFFFu, 0, 0);
    if (!target) target = card;
    else port_branch("ApplyDamage: interceptor takes the hit");
    if (g_u32(ctx, p_cancel)) { port_branch("ApplyDamage: interception cancels the damage"); g_w32(ctx, p_damage, 0); }

    if (!(g_u32(ctx, card + CARD_FLAGS) & CARD_FLAG_DESTROYED) && !(g_u32(ctx, attacker + CARD_FLAGS) & CARD_FLAG_DESTROYED))
        guest_call(ctx, PSO3_Combat_TryPreventLethal, g_u32(ctx, g_u32(ctx, card + CARD_SERVER) + SERVER_RULES),
                   attacker, card, p_damage);

    s32 power = g_s32(ctx, p_power), defense = g_s32(ctx, p_defense);
    g_w8(ctx, packet + PKT_POWER, (u32)(power >= POWER_STAT_CAP ? POWER_STAT_CAP : power));
    g_w8(ctx, packet + PKT_DEFENSE, (u32)(defense >= POWER_STAT_CAP ? POWER_STAT_CAP : defense));
    g_w8(ctx, packet + PKT_REDUCTION, g_u32(ctx, p_reduction));
    u32 session = g_u32(ctx, card + CARD_SESSION);
    g_w16(ctx, session + SESSION_ATTACKS_TAKEN, g_u16(ctx, session + SESSION_ATTACKS_TAKEN) + 1);

    if (g_u32(ctx, target + CARD_FLAGS) & CARD_FLAG_DESTROYED) {
        port_branch("ApplyDamage: target already destroyed");
        guest_call(ctx, PSO3_Card_ApplyOneHit, target, 0, attacker, packet, 0, 0);
    } else {
        for (s32 i = 0; i < g_s8(ctx, attacker + ATK_HIT_COUNT); ) {
            guest_call(ctx, PSO3_Card_ApplyOneHit, target, g_u32(ctx, p_damage), attacker, packet, (u32)i, p_dealt);
            s32 dealt = g_s32(ctx, p_dealt);
            i++;
            s32 over = g_s16(ctx, card + CARD_FIELD_1FC) - dealt;
            session = g_u32(ctx, card + CARD_SESSION);
            g_w16(ctx, session + SESSION_OVERKILL, g_u16(ctx, session + SESSION_OVERKILL) + (u32)(over > 0 ? over : 0));
        }
    }
    if (card != target)
        guest_call(ctx, PSO3_Card_ApplyOneHit, card, 0, attacker, packet, 0, 0);
    guest_call(ctx, PSO3_Battle_SendAllPlayerSummaries, g_u32(ctx, card + CARD_SERVER));
    port_frame_leave(ctx, 0x60);
}

/* PSO3_Card_GetDefense(card, attacker card) -> the defense `card` puts up against `attacker`
 * (original: 0x80236868).
 *
 * The defender's defense cards are listed with the attacker instance each one answers. For the
 * ones answering this attacker: their ability hook runs, then their defense values are summed
 * into card+0x161; the "defense" ability events (triggers 8 and 0x10) may add card+0x162. */
void port_Card_GetDefense(CPUState* ctx) {
    const u32 card = ctx->gpr[3], attacker = ctx->gpr[4];
    if (!attacker) { ctx->gpr[3] = 0; return; }
    port_frame_enter(ctx, 0x20);
    const u32 rules_of = card + CARD_SERVER;

    for (s32 i = 0; i < g_s8(ctx, card + CARD_DEF_COUNT); i++)
        if (g_s16(ctx, attacker + CARD_INSTANCE) == g_s16(ctx, card + CARD_DEF_AGAINST + 2 * (u32)i))
            guest_call(ctx, PSO3_Combat_DefenseAbilityHook, g_u32(ctx, g_u32(ctx, rules_of) + SERVER_RULES), attacker, card,
                       (u32)g_s16(ctx, card + CARD_DEF_CARD_ID + 2 * (u32)i));

    g_w8(ctx, card + CARD_DEF_TOTAL, 0);
    g_w8(ctx, card + CARD_DEF_BONUS, 0);
    for (s32 i = 0; i < g_s8(ctx, card + CARD_DEF_COUNT); i++) {
        if (g_s16(ctx, attacker + CARD_INSTANCE) != g_s16(ctx, card + CARD_DEF_AGAINST + 2 * (u32)i)) continue;
        port_branch("GetDefense: a defense card answers");
        u32 record = guest_call(ctx, PSO3_Card_GetRecordByIdResolved, g_u32(ctx, rules_of),
                                (u32)g_s16(ctx, card + CARD_DEF_CARD_ID + 2 * (u32)i));
        if (record)
            g_w8(ctx, card + CARD_DEF_TOTAL, g_u8(ctx, card + CARD_DEF_TOTAL) + g_u8(ctx, record + RECORD_DEFENSE));
    }
    guest_call(ctx, PSO3_CardAbility_BroadcastEvent, g_u32(ctx, g_u32(ctx, rules_of) + SERVER_RULES), 3, attacker, card, 8, 0);
    guest_call(ctx, PSO3_CardAbility_BroadcastEvent, g_u32(ctx, g_u32(ctx, rules_of) + SERVER_RULES), 3, attacker, card, 0x10, 0);
    if (g_s8(ctx, card + CARD_DEF_BONUS)) port_branch("GetDefense: ability bonus");
    ctx->gpr[3] = (u32)(g_s8(ctx, card + CARD_DEF_TOTAL) + g_s8(ctx, card + CARD_DEF_BONUS));
    port_frame_leave(ctx, 0x20);
}

/* PSO3_Card_ComputeDamageComponents(card, attacker card, s32* power, s32* defense, unused)
 * (original: 0x8023638C).
 *
 * Assist cards in play change the attack power:
 *   the ATTACKER's player has assist effect 8:    an attack that would do 7 or more is nullified
 *   the ATTACKER's player has assist effect 0x26: an attacker that is not a Story Character hits for 2
 *   the DEFENDER's player has assist effect 0x1C: a physical attack (action kind 1) does nothing */
void port_Card_ComputeDamageComponents(CPUState* ctx) {
    const u32 card = ctx->gpr[3], attacker = ctx->gpr[4], p_power = ctx->gpr[5], p_defense = ctx->gpr[6];
    port_frame_enter(ctx, 0x20);

    u32 slot = guest_call(ctx, PSO3_Card_GetPlayerSlot, attacker);
    s32 n = (s32)guest_call(ctx, PSO3_AssistList_Rebuild, g_u32(ctx, g_u32(ctx, card + CARD_SERVER) + SERVER_ASSISTS), slot);
    for (s32 i = 0; i < n; i++) {
        s32 code = (s32)guest_call(ctx, PSO3_AssistList_GetEffectCodeAt,
                                   g_u32(ctx, g_u32(ctx, card + CARD_SERVER) + SERVER_ASSISTS), (u32)i);
        if (code == ASSIST_NULLIFY_STRONG) {
            port_branch("DamageComponents: assist 8");
            s32 d = g_s32(ctx, p_power) - g_s32(ctx, p_defense);
            if (d < 0) d = 0;
            if (d >= 7) g_w32(ctx, p_power, 0);
        } else if (code == ASSIST_WEAK_ATTACKER) {
            port_branch("DamageComponents: assist 0x26");
            if (attacker) {
                s32 type = g_s8(ctx, g_u32(ctx, attacker + CARD_RECORD) + RECORD_TYPE);
                if (type != 0 && type != 1) g_w32(ctx, p_power, 2);
            }
        }
    }

    n = (s32)guest_call(ctx, PSO3_AssistList_Rebuild, g_u32(ctx, g_u32(ctx, card + CARD_SERVER) + SERVER_ASSISTS),
                        (u32)g_s16(ctx, card + CARD_OWNER_SLOT));
    for (s32 i = 0; i < n; i++) {
        s32 code = (s32)guest_call(ctx, PSO3_AssistList_GetEffectCodeAt,
                                   g_u32(ctx, g_u32(ctx, card + CARD_SERVER) + SERVER_ASSISTS), (u32)i);
        if (code == ASSIST_NO_PHYSICAL && g_u8(ctx, attacker + ATK_ACTION_KIND) == ACTION_KIND_PHYSICAL) {
            port_branch("DamageComponents: assist 0x1C");
            g_w32(ctx, p_power, 0);
        }
    }
    port_frame_leave(ctx, 0x20);
}

/* one card's nine status slots, for port_Combat_ApplyPowerOverrides */
static void power_override_scan(CPUState* ctx, u32 rules, u32 holder, u32 card, u32 p_power, u32 attacker_inst,
                                s32 attacker_field, u32 target_inst) {
    for (int i = 0; i < 9; i++) {
        const u32 slot = holder + CARD_STATUS + 0x10 * (u32)i;
        u32 inst = guest_call(ctx, PSO3_Card_GetInstanceId, holder);
        if (guest_call(ctx, PSO3_StatusSlot_IsSourceSuppressed, rules, slot, inst)) continue;
        if (g_s8(ctx, slot + SLOT_OPCODE) == 0) continue;
        inst = guest_call(ctx, PSO3_Card_GetInstanceId, card);
        if (!guest_call(ctx, PSO3_StatusSlot_EvalConditionByHandles,
                        g_u32(ctx, g_u32(ctx, rules + RULES_SERVER) + SERVER_COND_CTX), (u32)g_s16(ctx, slot + SLOT_COND),
                        inst, attacker_inst, (u32)g_s8(ctx, slot + SLOT_COND_ARG), (u32)attacker_field))
            continue;
        s32 opcode = g_s8(ctx, slot + SLOT_OPCODE);
        if (opcode == STATUS_POWER_BY_TARGET && (int16_t)target_inst == g_s16(ctx, slot + SLOT_OVERRIDE_BY_TARGET)) {
            port_branch("PowerOverrides: status 0x5F");
            g_w32(ctx, p_power, (u32)g_s8(ctx, slot + SLOT_OVERRIDE_POWER));
        } else if (opcode == STATUS_POWER_BY_EXTRA && (int16_t)target_inst == g_s16(ctx, slot + SLOT_OVERRIDE_BY_EXTRA)) {
            port_branch("PowerOverrides: status 0x60");
            g_w32(ctx, p_power, (u32)g_s8(ctx, slot + SLOT_OVERRIDE_POWER));
        }
    }
}

/* PSO3_Combat_ApplyPowerOverrides(rules, target card, s32* power, attacker instance)
 * (original: 0x8024A61C).
 *
 * Any card in play (every player's eight board cards, then their Story Character; destroyed
 * cards excepted) can hold a status that FIXES the power of attacks against one particular
 * card: 0x5F names it in the slot's target field, 0x60 in its extra field. The last one that
 * matches wins. Then status 0x7D: on the attacker it scales the power by a constant of the
 * game (truncated), on the target it makes the attack do nothing. */
void port_Combat_ApplyPowerOverrides(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], card = ctx->gpr[4], p_power = ctx->gpr[5], attacker_inst = ctx->gpr[6];
    port_frame_enter(ctx, 0x60);

    u32 attacker = guest_call(ctx, PSO3_Ctx_GetCardByHandle, g_u32(ctx, rules + RULES_SERVER), attacker_inst);
    s32 attacker_field = attacker ? g_s8(ctx, attacker + CARD_ATK_FIELD75) : 0;
    u32 target_inst = guest_call(ctx, PSO3_Card_GetInstanceId, card);

    for (u32 player = 0; player < 4; player++) {
        u32 session = guest_call(ctx, PSO3_Ctx_GetPlayerSession, g_u32(ctx, rules + RULES_SERVER), player);
        if (!session) continue;
        for (u32 k = 0; k < 8; k++) {
            u32 c = guest_call(ctx, PSO3_Session_GetCardAt, session, k);
            if (c && !(g_u32(ctx, c + CARD_FLAGS) & 3))
                power_override_scan(ctx, rules, c, card, p_power, attacker_inst, attacker_field, target_inst);
        }
        u32 sc = guest_call(ctx, PSO3_Session_GetStoryCharacter, session);
        if (sc && !(g_u32(ctx, sc + CARD_FLAGS) & 3))
            power_override_scan(ctx, rules, sc, card, p_power, attacker_inst, attacker_field, target_inst);
    }

    if (attacker && guest_call(ctx, PSO3_Card_QueryStatusEffect, attacker, STATUS_POWER_SCALE, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0)) {
        port_branch("PowerOverrides: 0x7D on the attacker");
        float scale = g_f32(ctx, GUEST_R2 - POWER_SCALE_POOL_OFFSET);
        g_w32(ctx, p_power, (u32)(s32)((float)g_s32(ctx, p_power) * scale));
    }
    if (card && guest_call(ctx, PSO3_Card_QueryStatusEffect, card, STATUS_POWER_SCALE, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0)) {
        port_branch("PowerOverrides: 0x7D on the target");
        g_w32(ctx, p_power, 0);
    }
    port_frame_leave(ctx, 0x60);
}

/* PSO3_Combat_TryPreventLethal(rules, attacker card, card, &damage) (original: 0x802456E8).
 *
 * A hit that would bring `card` to 0 HP may be cancelled by its team partner: if the two Story
 * Characters form a pair in the affinity table, the pair's percent chance is rolled (once per
 * battle and player - the session counts the saves). On success the damage becomes 0, the card
 * gets guard bit 0x10 (takes no damage) and a hit packet of kind 4 / effect 0x7D is sent.
 * UNCERTAIN: "affinity" and the meaning of the per-player state byte are read from the code's
 * shape, not confirmed in play - no logged battle has reached the roll. */
void port_Combat_TryPreventLethal(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], attacker = ctx->gpr[4], card = ctx->gpr[5], p_damage = ctx->gpr[6];
    const u32 f = port_frame_enter(ctx, 0x40);
    const u32 p_out = f + PREVENT_STK_OUT, packet = f + PREVENT_STK_PACKET;
#define LEAVE() do { port_frame_leave(ctx, 0x40); return; } while (0)
    if (!p_damage) LEAVE();
    if ((s32)guest_call(ctx, PSO3_Card_GetHP, card) > g_s32(ctx, p_damage)) LEAVE();   /* not lethal */

    u32 server = g_u32(ctx, rules + RULES_SERVER);
    u32 inst = guest_call(ctx, PSO3_Card_GetInstanceId, card);
    u32 partner = guest_call(ctx, PSO3_Ctx_GetTeammateSC, g_u32(ctx, server + SERVER_COND_CTX), inst);
    if ((int16_t)partner == -1) LEAVE();
    u32 partner_card = guest_call(ctx, PSO3_Ctx_GetCardByHandle, g_u32(ctx, rules + RULES_SERVER), partner);
    if (!partner_card) LEAVE();
    if (g_u32(ctx, partner_card + CARD_FLAGS) & CARD_FLAG_DESTROYED) LEAVE();
    u32 partner_player = guest_call(ctx, PSO3_CardHandle_GetPlayerIndex, partner);
    if ((int16_t)partner_player == -1) LEAVE();
    inst = guest_call(ctx, PSO3_Card_GetInstanceId, card);
    u32 card_player = guest_call(ctx, PSO3_CardHandle_GetPlayerIndex, inst);
    if ((int16_t)card_player == -1) LEAVE();
    u32 state = guest_call(ctx, PSO3_Battle_GetPlayerState1C,
                           g_u32(ctx, g_u32(ctx, rules + RULES_SERVER) + SERVER_COND_CTX), partner_player);
    if (!state) LEAVE();
    if (g_s8(ctx, state + PLAYERSTATE_ACTIVE) == 0) LEAVE();
    guest_call(ctx, PSO3_Battle_GetPlayerState1C,
               g_u32(ctx, g_u32(ctx, rules + RULES_SERVER) + SERVER_COND_CTX), card_player);   /* result unused */
    inst = guest_call(ctx, PSO3_Card_GetInstanceId, card);
    u32 card_id = guest_call(ctx, PSO3_Card_ResolveEffectiveCardId, g_u32(ctx, rules + RULES_SERVER), inst);
    if ((int16_t)card_id == -1) LEAVE();
    u32 partner_id = guest_call(ctx, PSO3_Card_ResolveEffectiveCardId, g_u32(ctx, rules + RULES_SERVER), partner);
    if ((int16_t)partner_id == -1) LEAVE();
    u32 session = guest_call(ctx, PSO3_Card_GetSession, card);
    if (!session) LEAVE();
    if (g_s8(ctx, session + SESSION_SAVES_USED) > 0) LEAVE();
    u32 pair = guest_call(ctx, PSO3_SC_LookupAffinityPair, card_id, partner_id, 0, p_out);
    if (!pair) LEAVE();
    port_branch("TryPreventLethal: partner pair found, rolling");
    s32 roll = (s32)guest_call(ctx, PSO3_RandBelow, g_u32(ctx, rules + RULES_SERVER), DAMAGE_PCT_RANGE);
    if (g_s8(ctx, pair + AFFINITY_CHANCE) <= roll) LEAVE();
    port_branch("TryPreventLethal: the hit is cancelled");

    g_w8(ctx, session + SESSION_SAVES_USED, g_u8(ctx, session + SESSION_SAVES_USED) + 1);
    guest_call(ctx, PSO3_BattlePkt_InitKind06, packet);
    guest_call(ctx, PSO3_CardSlotRef_Clear, packet + PKT_ATTACKER);
    g_w8(ctx, packet + PKT_KIND, PKT_KIND_PREVENTED);
    inst = guest_call(ctx, PSO3_Card_GetInstanceId, attacker);
    g_w16(ctx, packet + PKT_ATTACKER, guest_call(ctx, PSO3_Battle_ResolveCardRefOrReport, rules, inst, 0x12));
    g_w16(ctx, packet + PKT_TARGET, guest_call(ctx, PSO3_Card_GetInstanceId, card));
    g_w8(ctx, packet + PKT_AMOUNT, 0);
    g_w8(ctx, packet + PKT_EFFECT, PKT_EFFECT_SAVED);
    guest_call(ctx, PSO3_BattlePkt_SwapAndDecodeBody, packet);
    guest_call(ctx, PSO3_Battle_SendEventPacket, g_u32(ctx, rules + RULES_SERVER), packet);
    g_w32(ctx, p_damage, 0);
    guest_call(ctx, PSO3_Object_Or8, card + CARD_GUARD_BITS, GUARD_NO_DAMAGE);
    LEAVE();
#undef LEAVE
}

/* PSO3_Card_OnDestroyed(card, killer card or 0) (original: 0x802384B0).
 *
 *   - HP becomes 0. Nothing more if the card is already marked destroyed.
 *   - A card protected from destruction only remembers who would have destroyed it.
 *   - Otherwise: "on destroyed" abilities run, the card is marked destroyed, statistics are
 *     counted, and a killer of the other team gives 3 attack gauge to the team with index
 *     (card's team == 0) - i.e. team 1 when a team-0 card dies. (Which team that is in play is
 *     not checked here.)
 *   - A destroyed ITEM costs its Story Character 1 HP (unless status 0x5C protects it); with an
 *     enemy killer an effect packet (kind 0x41) is sent; if that brings the SC to 0 it is
 *     destroyed in turn.
 *   - Under the rule flag at (+0x1D4)->+0x14C == 1, a destroyed Story Character takes all of its
 *     player's cards with it.
 *   - Assists of every seated player: 0x25 and 0x45 (see the enum). */
void port_Card_OnDestroyed(CPUState* ctx) {
    const u32 card = ctx->gpr[3], killer = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x40);
    const u32 packet = f + DESTROY_STK_PACKET;

    g_w32(ctx, card + CARD_HP, 0);
    if (g_u32(ctx, card + CARD_FLAGS) & CARD_FLAG_DESTROYED) { port_frame_leave(ctx, 0x40); return; }
    if (guest_call(ctx, PSO3_Card_IsProtectedFromDestruction,
                   g_u32(ctx, g_u32(ctx, card + CARD_SERVER) + SERVER_COND_CTX), (u32)g_s16(ctx, card + CARD_INSTANCE))) {
        port_branch("OnDestroyed: protected from destruction");
        if (g_u32(ctx, card + CARD_SAVED_BY) == 0 && killer) {
            u32 s = guest_call(ctx, PSO3_Card_GetSession, killer);
            g_w32(ctx, card + CARD_SAVED_BY, guest_call(ctx, PSO3_Session_GetStoryCharacter, s));
        }
        port_frame_leave(ctx, 0x40);
        return;
    }
    guest_call(ctx, PSO3_CardAbility_ExecuteAndSendEvent7E, g_u32(ctx, g_u32(ctx, card + CARD_SERVER) + SERVER_RULES),
               killer, card);
    g_w32(ctx, card + CARD_FLAGS, g_u32(ctx, card + CARD_FLAGS) | CARD_FLAG_DESTROYED);
    guest_call(ctx, PSO3_Card_RecordLossCounters, card);
    u32 session = g_u32(ctx, card + CARD_SESSION);
    g_w16(ctx, session + SESSION_LOSSES, g_u16(ctx, session + SESSION_LOSSES) + 1);
    if (killer && g_s32(ctx, killer + CARD_TEAM) != g_s32(ctx, card + CARD_TEAM)) {
        u32 s = guest_call(ctx, PSO3_Card_GetSession, killer);
        g_w16(ctx, s + SESSION_KILLS, g_u16(ctx, s + SESSION_KILLS) + 1);
        guest_call(ctx, PSO3_Battle_AddAtkGauge, g_u32(ctx, card + CARD_SERVER),
                   g_u32(ctx, card + CARD_TEAM) == 0 ? 1u : 0u, 3);
    }

    if (g_s32(ctx, card + CARD_FIELD_3C) == 0 && g_u8(ctx, g_u32(ctx, card + CARD_RECORD) + RECORD_TYPE) == RECORD_TYPE_ITEM) {
        u32 sc = guest_call(ctx, PSO3_Session_GetStoryCharacter, g_u32(ctx, card + CARD_SESSION));
        if (!(g_u32(ctx, sc + CARD_FLAGS) & CARD_FLAG_DESTROYED)
            && guest_call(ctx, PSO3_Card_QueryStatusEffect, sc, STATUS_ITEM_LOSS_GUARD, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0) == 0) {
            port_branch("OnDestroyed: item lost, SC loses 1 HP");
            u32 hp = guest_call(ctx, PSO3_Card_GetHP, sc);
            guest_call(ctx, PSO3_Card_SetHP, sc, hp - 1, 1, 1);
            u32 s = g_u32(ctx, sc + CARD_SESSION);
            g_w16(ctx, s + SESSION_SC_DMG, g_u16(ctx, s + SESSION_SC_DMG) + 1);
            if (killer && g_s32(ctx, killer + CARD_TEAM) != g_s32(ctx, card + CARD_TEAM)) {
                guest_call(ctx, PSO3_BattlePkt_InitKind06, packet);
                guest_call(ctx, PSO3_CardSlotRef_Clear, packet + PKT_ATTACKER);
                g_w8(ctx, packet + PKT_KIND, PKT_KIND_ITEM_LOSS);
                g_w16(ctx, packet + PKT_ATTACKER, (u32)g_s16(ctx, killer + CARD_INSTANCE));
                g_w16(ctx, packet + PKT_TARGET, (u32)g_s16(ctx, sc + CARD_INSTANCE));
                g_w8(ctx, packet + PKT_AMOUNT, 1);
                guest_call(ctx, PSO3_BattlePkt_Hook_Nop, packet);
                guest_call(ctx, PSO3_BattlePkt_SwapAndDecodeBody, packet);
                guest_call(ctx, PSO3_Battle_SendEventPacket, g_u32(ctx, card + CARD_SERVER), packet);
            }
            if ((s32)guest_call(ctx, PSO3_Card_GetHP, sc) <= 0) {
                port_branch("OnDestroyed: the item loss destroys the SC");
                guest_call(ctx, PSO3_Card_OnDestroyed, sc, killer);
            }
        }
    }

    if (g_u8(ctx, g_u32(ctx, card + CARD_FIELD_1D4) + HPRULE_OFFSET) == 1
        && guest_call(ctx, PSO3_Session_GetStoryCharacter, g_u32(ctx, card + CARD_SESSION)) == card) {
        port_branch("OnDestroyed: SC lost, all its cards are lost");
        for (u32 i = 0; i < 8; i++) {
            u32 c = guest_call(ctx, PSO3_Session_GetCardAt, g_u32(ctx, card + CARD_SESSION), i);
            if (c) g_w32(ctx, c + CARD_FLAGS, g_u32(ctx, c + CARD_FLAGS) | CARD_FLAG_DESTROYED);
        }
    }

    for (u32 player = 0; player < 4; player++) {
        u32 server = g_u32(ctx, card + CARD_SERVER);
        if (!g_u32(ctx, server + SERVER_SESSIONS + player * 4)) continue;
        s32 n = (s32)guest_call(ctx, PSO3_AssistList_Rebuild, g_u32(ctx, server + SERVER_ASSISTS), player);
        for (s32 i = 0; i < n; i++) {
            u32 code = guest_call(ctx, PSO3_AssistList_GetEffectCodeAt,
                                  g_u32(ctx, g_u32(ctx, card + CARD_SERVER) + SERVER_ASSISTS), (u32)i);
            if (code == ASSIST_RETURN_TO_HAND) {
                if ((s32)player == g_s16(ctx, card + CARD_OWNER_SLOT)) {
                    port_branch("OnDestroyed: assist 0x45 (back to the hand)");
                    guest_call(ctx, PSO3_Hand_InsertCardAndPublish, g_u32(ctx, card + CARD_SESSION),
                               (u32)g_s16(ctx, card + CARD_INSTANCE));
                }
            } else if (code == ASSIST_GAUGE_ON_LOSS) {
                u32 team = guest_call(ctx, PSO3_Session_GetTeamIndex,
                                      g_u32(ctx, g_u32(ctx, card + CARD_SERVER) + SERVER_SESSIONS + player * 4));
                if ((s32)team == (s32)guest_call(ctx, PSO3_Session_GetTeamIndex, g_u32(ctx, card + CARD_SESSION))) {
                    port_branch("OnDestroyed: assist 0x25 (gauge for the loss)");
                    guest_call(ctx, PSO3_Battle_AddAtkGauge, g_u32(ctx, card + CARD_SERVER), team,
                               g_u32(ctx, card + CARD_MAX_HP));
                }
            }
        }
    }
    port_frame_leave(ctx, 0x40);
}
