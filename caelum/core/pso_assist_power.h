/* pso_assist_power.h - readable core: the assist AP/TP bonus table and the final
 * attack-power aggregation.
 *
 * The tail of PSO3_Card_ComputeAttackPower (0x80236EE8), mirroring
 * tools/rules.py: compute_attack_power(). The engine folds raw AP/TP, then
 * applies the active assist list's stat bonuses (the table below), computes the
 * final power from the attack mode and the multiplier, and finally applies three
 * assist power overrides.
 *
 * Assist code -> stat bonus (per card):
 *   6   physical combatant: AP -2
 *   7   physical combatant: AP +2
 *   0x10 any combatant: AP += team_count / 2
 *   0x1c technique attacker: TP +2
 *   0x36 any combatant: TP +2
 *   0x37..0x3c  species 0x0A/0x0B/0x0C/0x0D/0x18/0x19: AP +2
 *   0x3d species 0x1A: TP +2
 *   0x3e non-SC with cost > 3: AP +2
 *   0x3f non-SC with cost < 4: AP +2
 *   0x40 SC/creature adjacent (|dx|,|dy| < 2) to an allied SC: AP +3
 *   0x43 non-SC: AP += team_loss_count / 3
 *
 * Final power overrides:
 *   0x1c with attack_mode 1 -> power 0
 *   8    when power > 6     -> power 0
 *   0x26 non-SC             -> power 2
 */
#ifndef PSO_ASSIST_POWER_H
#define PSO_ASSIST_POWER_H

#include "pso_damage.h"      /* is_combatant + clamp99 */

/* The card facts the table reads. `team_count` is _count_set8 (the card's team's
 * cards in play); `adjacent_allies` is the number of allied SCs within one
 * square; `team_loss_count` is the team's SC-loss counter. */
typedef struct {
    int type;                /* record.type (0/1 SC, 2 item, 3 creature) */
    int species;
    int cost;
    int attack_mode;         /* 0 none, 1 physical, 2 technique */
    int team_count;
    int team_loss_count;
    int adjacent_allies;
} PsoAssistCard;

/* The AP/TP deltas the assist list contributes (rules.py's in-loop table). */
static inline void pso_assist_stat_bonus(const PsoAssistCard* c, const int* codes, int n,
                                         int* out_ap, int* out_tp) {
    int i, ap = 0, tp = 0;
    for (i = 0; i < n; i++) {
        int code = codes[i];
        switch (code) {
        case 6:  if (pso_is_combatant(c->type) && c->attack_mode == 1) ap += -2; break;
        case 7:  if (pso_is_combatant(c->type) && c->attack_mode == 1) ap += 2; break;
        case 0x10: if (pso_is_combatant(c->type)) ap += c->team_count / 2; break;
        case 0x1c: if (c->attack_mode == 2) tp += 2; break;
        case 0x36: if (pso_is_combatant(c->type)) tp += 2; break;
        case 0x37: case 0x38: case 0x39:
        case 0x3A: case 0x3B: case 0x3C: {
            int sp = (code == 0x37) ? 0x0A : (code == 0x38) ? 0x0B : (code == 0x39) ? 0x0C :
                     (code == 0x3A) ? 0x0D : (code == 0x3B) ? 0x18 : 0x19;
            if (c->species == sp) ap += 2;
            break;
        }
        case 0x3D: if (c->species == 0x1A) tp += 2; break;
        case 0x3E: if (c->type != 0 && c->type != 1 && c->cost > 3) ap += 2; break;
        case 0x3F: if (c->type != 0 && c->type != 1 && c->cost < 4) ap += 2; break;
        case 0x40: if ((c->type == 0 || c->type == 1) && c->adjacent_allies > 0) ap += 3; break;
        case 0x43: if (c->type != 0 && c->type != 1) ap += c->team_loss_count / 3; break;
        default: break;
        }
    }
    if (out_ap) *out_ap = ap;
    if (out_tp) *out_tp = tp;
}

/* The final aggregation: mode picks AP or TP, times the multiplier, clamped to
 * the signed-char 99 ceiling, then the three assist power overrides. */
static inline int pso_attack_power_final(const PsoAssistCard* c, int ap_total, int ap_bonus,
                                         int tp_total, int tp_bonus, int multiplier,
                                         const int* codes, int n) {
    int total, power, i;
    if (c->attack_mode == 2)      total = tp_total + tp_bonus;
    else if (c->attack_mode == 1) total = ap_total + ap_bonus;
    else                          total = 0;
    total *= multiplier;
    power = pso_clamp99(total);
    for (i = 0; i < n; i++) {
        int code = codes[i];
        if (code == 0x1C && c->attack_mode == 1) power = 0;
        else if (code == 8 && power > 6) power = 0;
        else if (code == 0x26 && c->type != 0 && c->type != 1) power = 2;
    }
    return power;
}

/* The totals stage of PSO3_Card_ComputeAttackPower: pick the primary/secondary
 * stats by the attack-STAT mode (status 0x71/0x75 - pso_attack_stat_mode), add
 * the caller-folded linked-card and support-Mag sums, optionally inherit the
 * owner SC's totals (item cards), then clamp to [-99,99]. The freeze flags
 * 0x10/0x20 keep the incoming totals unchanged; `flags` is the attack record's flag word
 * (card+0x80), not card+0x50. */
static inline void pso_attack_totals(int stat_mode, int hp, int ap, int tp,
                                     int linked_ap, int linked_tp,
                                     int support_ap, int support_tp,
                                     int have_owner_totals, int owner_ap_total,
                                     int owner_tp_total, int owner_ap_bonus,
                                     int owner_tp_bonus, unsigned flags,
                                     int in_ap_total, int in_tp_total,
                                     int* out_ap_total, int* out_tp_total) {
    int primary, secondary, atk, tech;
    pso_select_attack_stats(stat_mode, hp, ap, tp, &primary, &secondary);
    atk = primary + linked_ap + support_ap;
    tech = secondary + linked_tp + support_tp;
    if (have_owner_totals) {
        atk += owner_ap_total + owner_ap_bonus;
        tech += owner_tp_total + owner_tp_bonus;
    }
    *out_ap_total = (flags & 0x10u) ? in_ap_total : pso_clamp99(atk);
    *out_tp_total = (flags & 0x20u) ? in_tp_total : pso_clamp99(tech);
}

#endif /* PSO_ASSIST_POWER_H */
