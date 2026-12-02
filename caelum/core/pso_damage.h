/* pso_damage.h - readable core: the pure damage / attack-stat arithmetic.
 *
 * Small, side-effect-free pieces of the combat engine that the port needs and
 * that are easy to get subtly wrong. Each mirrors a verified routine; the
 * quirks are kept deliberately (they are observable in the retail game).
 *
 *   compute_damage      PSO3_Card_ApplyDamage (0x80237C14)
 *   attack_stat_mode    PSO3_Card_GetAttackStatMode (0x802435FC)
 *   select_attack_stats PSO3_Card_SelectAttackStats (0x802435C4)
 *   is_combatant        PSO3_Card_IsCombatant
 *   clamp99             the signed-char 99-ceiling store used everywhere
 */
#ifndef PSO_DAMAGE_H
#define PSO_DAMAGE_H

/* The max(power - defense, 0) is applied BEFORE the flat reduction, so the
 * result can go NEGATIVE; the engine does not re-clamp. Keep that. */
static inline int pso_compute_damage(int power, int defense, int reduction) {
    int v = power - defense;
    if (v < 0) v = 0;
    return v - reduction;
}

/* 'q' (0x71) toggles mode 1, 'u' (0x75) toggles mode 2; each self-cancels on a
 * second copy. Scans the card's status-effect codes in slot order. */
static inline int pso_attack_stat_mode(const unsigned char* effects, int count) {
    int mode = 0, i;
    for (i = 0; i < count; i++) {
        if (effects[i] == 0x71) mode = (mode == 1) ? 0 : 1;
        else if (effects[i] == 0x75) mode = (mode == 2) ? 0 : 2;
    }
    return mode;
}

/* mode 2 -> (HP, TP); mode 1 -> (TP, AP) swapped; default -> (AP, TP). */
static inline void pso_select_attack_stats(int mode, int hp, int ap, int tp,
                                           int* primary, int* secondary) {
    if (mode == 2)      { *primary = hp; *secondary = tp; }
    else if (mode == 1) { *primary = tp; *secondary = ap; }
    else                { *primary = ap; *secondary = tp; }
}

/* SC (0/1) or creature (3) is a combatant; actions/assists are not. */
static inline int pso_is_combatant(int record_type) {
    return record_type == 0 || record_type == 1 || record_type == 3;
}

/* The engine stores these through a signed char with a 99 ceiling
 * (`if (v < 99) byte = v; else byte = 99`), so a negative result WRAPS (mod 256)
 * rather than clamping. Keep that. */
static inline int pso_clamp99(int v) {
    unsigned u;
    if (v >= 99) v = 99;
    u = (unsigned)v & 0xFFu;
    return (u & 0x80u) ? (int)u - 0x100 : (int)u;
}

/* PSO3_Card_SetHP (0x80236A64). `clamp_mode` (param_4) 0 RAISES the max HP to
 * fit the requested value (that is how max-HP-up effects work); otherwise the
 * value is clamped to [0, max_hp]. Negatives become 0 in both modes. Returns the
 * new current HP; *max_hp is updated in place when raised. */
static inline int pso_card_set_hp(int* max_hp, int hp, int clamp_mode) {
    if (hp < 0) hp = 0;
    if (clamp_mode == 0) {
        if (*max_hp < hp) *max_hp = hp;
    } else {
        if (*max_hp < hp) hp = *max_hp;
    }
    return hp;
}

/* The interceptor selection index (PSO3_Combat_ResolveInterceptor): a candidate
 * index driven by the two dice - (die1 + die2) % count, NOT a separate RNG. */
static inline int pso_intercept_pick(int die1, int die2, int count) {
    if (count <= 0) return 0;
    return (die1 + die2) % count;
}

/* Per-hit damage modifiers (PSO3_Combat_ApplyDamageModifiers 0x8024A940), read
 * from the TARGET's status slots:
 *   'n' damage <= param -> 0   (immune to SMALL hits)
 *   's' param <= damage -> 0   (immune to BIG hits)
 *   'q'/'r' param <= damage -> damage / 2  (arithmetic halve toward zero)
 * Anything else is left unchanged. '?' (absorb into the team shield) is handled
 * by pso_shield_absorb. */
static inline int pso_damage_modifier(int damage, char op, int param) {
    switch (op) {
    case 'n': return damage <= param ? 0 : damage;
    case 's': return param <= damage ? 0 : damage;
    case 'q':
    case 'r':
        if (param <= damage)
            return (damage >> 1) + ((damage < 0 && (damage & 1)) ? 1 : 0);
        return damage;
    default: return damage;
    }
}

/* '?' absorb: the damage drains the team shield pool first. Returns the damage
 * that still gets through; *pool is reduced (to 0 if it was exhausted). */
static inline int pso_shield_absorb(int damage, int* pool) {
    if (*pool < damage) {
        int remaining = damage - *pool;
        *pool = 0;
        return remaining;
    }
    *pool -= damage;
    return 0;
}

/* Fixed-power override (PSO3_Combat_ApplyPowerOverrides 0x8024A61C). A status
 * slot whose opcode is '`' (0x60) sets a fixed power when the TARGET's instance
 * id equals the slot's source card (slot[+0xD2]); '_' (0x5F, i.e. '^'..'`')
 * when it equals the slot's related card (slot[+0xD6]). The fixed value is the
 * signed byte slot[+0xD9]. Returns the override power, or -1 when it does not
 * match (so the caller keeps the computed power). The same routine also applies
 * ability 0x7D: present on the TARGET it zeroes the power; on the attacker it
 * scales the power by a float constant. */
static inline int pso_power_override(char op, int target_instance,
                                     int slot_src_card, int slot_related_card,
                                     int slot_fixed) {
    if (op == '`' && target_instance == slot_src_card)
        return slot_fixed;
    if (op > '^' && op < '`' && target_instance == slot_related_card)
        return slot_fixed;
    return -1;
}

/* The final step of PSO3_Card_ComputeAttackPower (0x80236EE8): the attack uses
 * TP+TPbonus in technique mode (2), AP+APbonus in physical mode (1), else 0;
 * multiplied by card[+0x79], clamped to 99. In the broadcast pass (the second
 * call) flag bit 0x100 adds a further +5, clamped again. */
static inline int pso_final_attack_power(int attack_mode, int ap_total, int ap_bonus,
                                         int tp_total, int tp_bonus, int multiplier,
                                         int flag_100) {
    int v;
    if (attack_mode == 2)      v = tp_total + tp_bonus;
    else if (attack_mode == 1) v = ap_total + ap_bonus;
    else                       v = 0;
    v *= multiplier;
    if (v >= 99) v = 99;
    if (flag_100) {
        v += 5;
        if (v >= 99) v = 99;
    }
    return v;
}

#endif /* PSO_DAMAGE_H */
