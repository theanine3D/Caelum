/* pso_attack_resolve.h - readable core: one-hit resolution and the incoming-power
 * flush.
 *
 * The damage-application tail of an attack, over the pso_effect_apply.h model:
 *
 *   pso_apply_one_hit          PSO3_Card_ApplyOneHit (0x8023792C)
 *   pso_apply_power_overrides  PSO3_Combat_ApplyPowerOverrides (0x8024A61C) as
 *                              rules.py apply_power_overrides (status opcodes
 *                              0x5F -> related, 0x60 -> extra)
 *   pso_apply_damage_modifiers PSO3_Combat_ApplyDamageModifiers (0x8024A940)
 *   pso_flush_incoming_power   PSO3_Battle_RefreshAllCards (0x80236B04)
 *
 * Mirrors tools/rules.py: apply_one_hit()/apply_power_overrides()/
 * apply_damage_modifiers()/flush_incoming_power(). The engine's dice-driven
 * interception inside the flush is not drawn here (rules.py models the flush the
 * same way - use a full attack for interception).
 */
#ifndef PSO_ATTACK_RESOLVE_H
#define PSO_ATTACK_RESOLVE_H

#include "pso_effect_apply.h"
#include "pso_damage.h"
#include "pso_effects.h"

/* rules.py apply_power_overrides: '_' (0x5F) fixes power against the declared
 * target (status.related), '`' (0x60) against status.extra. Last match wins. */
static inline int pso_apply_power_overrides(const PsoFxBattle* b, int target, int power) {
    int idx[PSO_FX_MAX_CARDS], n = pso_fx_all_cards(b, idx), i, k;
    int inst = b->cards[target].instance_id;
    for (i = 0; i < n; i++) {
        const PsoFxCard* c = &b->cards[idx[i]];
        for (k = 0; k < c->status_count; k++) {
            const PsoFxStatus* s = &c->status[k];
            if (s->opcode == 0x5F && s->related == inst) power = s->mag;
            else if (s->opcode == 0x60 && s->extra == inst) power = s->mag;
        }
    }
    return power;
}

/* rules.py apply_damage_modifiers: 'n' (0x6E) immune to small, 's' (0x73)
 * immune to big, 'r' (0x72) halve big (floor). */
static inline int pso_apply_damage_modifiers(const PsoFxBattle* b, int target, int damage) {
    const PsoFxCard* t = &b->cards[target];
    int k;
    for (k = 0; k < t->status_count; k++) {
        const PsoFxStatus* s = &t->status[k];
        if (s->opcode == 0x6E && damage <= s->mag) return 0;
        if (s->opcode == 0x73 && damage >= s->mag) return 0;
        if (s->opcode == 0x72 && damage >= s->mag) damage >>= 1;
    }
    return damage;
}

/* rules.py apply_one_hit: team shield absorbs, guard bit 0x10 zeroes, HP clamps, death
 * is checked; records the kill/damage stats. `shields` = the team pools (server +0x1B68 +
 * 4 x team) ONLY while the target player's assists include effect 0x2D - the engine skips
 * the pool otherwise, and the pool is non-zero at other times (tools/cardlog.py, real hits). Returns destroyed; *out_damage is
 * the damage actually dealt. */
static inline int pso_apply_one_hit(PsoFxBattle* b, int attacker, int target, int damage,
                                    int shields[2], int* out_damage) {
    PsoFxCard* t = &b->cards[target];
    int team = b->team[t->owner], destroyed;
    if (shields[team] > 0 && damage > 0) {
        int absorbed = shields[team] < damage ? shields[team] : damage;
        shields[team] -= absorbed;
        damage -= absorbed;
    }
    /* the no-damage guard: PSO3_BitSet_Test(card + 0x15C, 0x10), i.e. the guard bit array that
     * effect 0x5E sets - not card+0x50 (session 27: was `flags & 0x10`, so 0x5E never protected) */
    if (t->guard_flags & 0x10) damage = 0;
    {
        int hp = t->cur_hp - damage;
        if (hp < 0) hp = 0;
        if (hp > t->max_hp) hp = t->max_hp;
        t->cur_hp = hp;
    }
    t->last_damage = damage;
    if (damage > 0) t->flags |= 4;
    destroyed = t->cur_hp < 1;
    if (attacker != PSO_FX_NONE) {
        int at = b->team[b->cards[attacker].owner];
        b->stats_damage[at] += damage > 0 ? damage : 0;
        if (destroyed) b->stats_kills[at] += 1;
    }
    if (out_damage) *out_damage = damage;
    return destroyed;
}

/* PSO3_Battle_RefreshAllCards: walk 4 players x (SC + 8) and apply the pending
 * incoming-power channel as damage. Writes the acted cards/damage/destroyed and
 * returns the count. */
static inline int pso_flush_incoming_power(PsoFxBattle* b, int source, int shields[2],
                                           int out_cards[], int out_damage[],
                                           int out_destroyed[]) {
    int idx[PSO_FX_MAX_CARDS], n = pso_fx_all_cards(b, idx), i, count = 0;
    for (i = 0; i < n; i++) {
        int ti = idx[i];
        PsoFxCard* t = &b->cards[ti];
        int power, d, destroyed;
        /* PSO3_Card_ApplyDamage: incoming power, or PSO3_BitSet_Test(card+0x15C, 0x20) - the guard
         * word (session 27; was card+0x50 bit 0x20) */
        if (t->incoming_power == 0 && !(t->guard_flags & 0x20)) continue;
        power = pso_apply_power_overrides(b, ti, t->incoming_power);
        d = pso_compute_damage(power, t->defence_value, 0);
        d = pso_apply_damage_modifiers(b, ti, d);
        destroyed = pso_apply_one_hit(b, source, ti, d, shields, &d);
        t->incoming_power = 0;
        if (out_cards) out_cards[count] = ti;
        if (out_damage) out_damage[count] = d;
        if (out_destroyed) out_destroyed[count] = destroyed;
        count++;
    }
    return count;
}

/* --- interception + a full attack ---------------------------------------- */

#define PSO_FX_POWER_NONE 0x40000000

/* Opcodes that can intercept (rules.py INTERCEPT_OPS). */
#define PSO_FX_OP_REDIRECT    0x5D   /* ']' random other creature */
#define PSO_FX_OP_INTER_TEAM  0x43   /* 'C' team mate of the target */
#define PSO_FX_OP_INTER_TGT   0x3A   /* ':' the declared target (related) */
#define PSO_FX_OP_INTER_PHYS  0x39   /* '9' the physical case */
#define PSO_FX_OP_INTER_CROWD 0x3B   /* ';' target already has >1 defender */
#define PSO_FX_OP_INTER_NOW   0x76   /* 'v' immediate */

/* PSO3_Combat_ResolveInterceptor (0x80244318), mirroring rules.py
 * resolve_interceptor. Returns the intercepting card index (or PSO_FX_NONE); the
 * choice is dice-driven: (die1 + die2) % candidate_count. A card contributes one
 * candidate per MATCHING status slot (rules.py does not break), so a card with
 * two intercept statuses can appear twice - keep that. */
static inline int pso_resolve_interceptor(const PsoFxBattle* b, int attacker, int target,
                                          int die1, int die2) {
    int idx[PSO_FX_MAX_CARDS], n = pso_fx_all_cards(b, idx);
    int cand[PSO_FX_MAX_CARDS * PSO_FX_MAX_STATUS], count = 0, i, k;
    int ttype = b->cards[target].type, tteam = b->team[b->cards[target].owner];
    int tinst = b->cards[target].instance_id;
    for (i = 0; i < n; i++) {
        int ci = idx[i];
        const PsoFxCard* c = &b->cards[ci];
        if (c->flags & 3) continue;
        for (k = 0; k < c->status_count; k++) {
            int op = c->status[k].opcode;
            int ok = 0;
            if (op == PSO_FX_OP_INTER_TEAM)
                ok = (ttype == 0 || ttype == 3) && b->team[c->owner] == tteam;
            else if (op == PSO_FX_OP_INTER_TGT)
                ok = c->status[k].related == tinst;
            else if (op == PSO_FX_OP_INTER_PHYS)
                ok = 1;
            else if (op == PSO_FX_OP_INTER_CROWD)
                ok = b->cards[target].defence_count > 1 && b->team[c->owner] == tteam;
            else if (op == PSO_FX_OP_INTER_NOW || op == PSO_FX_OP_REDIRECT)
                ok = ci != attacker;
            else
                continue;
            if (ok && ci != attacker) cand[count++] = ci;
        }
    }
    if (count == 0) return PSO_FX_NONE;
    for (i = 0; i < count; i++) if (cand[i] == attacker) return PSO_FX_NONE;
    {
        int pick = (die1 + die2) % count;
        if (pick < 0) pick = 0;
        return cand[pick];
    }
}

typedef struct { int hit; int damage; int destroyed; } PsoHitResult;

/* PSO3_...one attack: interception -> per-hit modifiers -> shield/HP (rules.py
 * simulate_attack with use_formula=False). `power` = PSO_FX_POWER_NONE uses the
 * attacker's computed power and then applies the power overrides; otherwise the
 * given power is used verbatim. Returns the hit count; *target_io becomes the
 * interceptor if one was chosen. */
static inline int pso_simulate_attack(PsoFxBattle* b, int attacker, int* target_io,
                                      int defense, int die1, int die2, int hits,
                                      int power, int reduction, int shields[2],
                                      PsoHitResult* log, int log_cap) {
    int inter, i, nlog = 0;
    inter = pso_resolve_interceptor(b, attacker, *target_io, die1, die2);
    if (inter != PSO_FX_NONE) *target_io = inter;
    if (power == PSO_FX_POWER_NONE)
        power = pso_apply_power_overrides(b, *target_io, b->cards[attacker].power);
    for (i = 0; i < hits; i++) {
        int d = pso_compute_damage(power, defense, reduction);
        int destroyed;
        d = pso_apply_damage_modifiers(b, *target_io, d);
        destroyed = pso_apply_one_hit(b, attacker, *target_io, d, shields, &d);
        if (log && nlog < log_cap) {
            log[nlog].hit = i + 1; log[nlog].damage = d; log[nlog].destroyed = destroyed;
        }
        nlog++;
        if (destroyed) break;
    }
    return nlog;
}

#endif /* PSO_ATTACK_RESOLVE_H */
