/* pso_attack_power.h - readable core: the full attack-power computation.
 *
 * PSO3_Card_ComputeAttackPower (0x80236EE8), mirroring tools/rules.py:
 * compute_attack_power(). It fills a card's ap_total/tp_total, ap_bonus/tp_bonus
 * and final power:
 *
 *   1. reset hit_count + the bonuses; pick the attack-STAT mode from the status
 *      opcodes 0x71/0x75 (each toggles, self-cancelling) and select the
 *      primary/secondary stats (mode 2 -> HP,TP; mode 1 -> TP,AP; else AP,TP);
 *   2. fold in the combo/attached cards' base stats and, for an SC/creature, the
 *      friendly support Mags on the board (species 0x17, not destroyed);
 *   3. an item with an owning SC inherits the SC's totals (recursive);
 *   4. store the totals, honouring the freeze flags 0x10/0x20;
 *   5. broadcast ability effects under mask 1 (attack power);
 *   6. apply the assist AP/TP bonus table;
 *   7. compute the final power (mode -> AP or TP, x multiplier, clamped), then
 *      broadcast mask 2 and the flag-0x100 +5, then the three assist power
 *      overrides.
 *
 * The assist table/final/overrides live in pso_assist_power.h; the broadcast is
 * pso_effect_apply.h's pso_fx_broadcast_event.
 */
#ifndef PSO_ATTACK_POWER_H
#define PSO_ATTACK_POWER_H

#include "pso_effect_apply.h"
#include "pso_assist_power.h"

/* PSO3_Card_GetAttackStatMode (0x802435FC): 'q'(0x71) toggles mode 1, 'u'(0x75)
 * toggles mode 2 - each self-cancels on a second copy. */
static inline int pso_ap_stat_mode(const PsoFxCard* c) {
    int mode = 0, k;
    for (k = 0; k < c->status_count; k++) {
        if (c->status[k].opcode == 0x71) mode = (mode == 1) ? 0 : 1;
        else if (c->status[k].opcode == 0x75) mode = (mode == 2) ? 0 : 2;
    }
    return mode;
}

/* PSO3_Card_SelectAttackStats (0x802435C4) - same as pso_damage.h but by value. */
static inline void pso_ap_select_stats(int mode, int hp, int ap, int tp,
                                       int* out_atk, int* out_tech) {
    if (mode == 2)      { *out_atk = hp; *out_tech = tp; }
    else if (mode == 1) { *out_atk = tp; *out_tech = ap; }
    else                { *out_atk = ap; *out_tech = tp; }
}

/* rules.py _count_set8: the card's team's cards in play (SC + board). */
static inline int pso_ap_count_set8(const PsoFxBattle* b, int card) {
    int team = b->team[b->cards[card].owner], p, i, n = 0;
    for (p = 0; p < 4; p++) {
        if (!b->player_valid[p] || b->team[p] != team) continue;
        if (b->sc[p] != PSO_FX_NONE) n++;
        for (i = 0; i < 8; i++) if (b->board[p][i] != PSO_FX_NONE) n++;
    }
    return n;
}

/* assist 0x40: allied SCs within |dx|,|dy| < 2, excluding the card's owner. */
static inline int pso_ap_adjacent_allies(const PsoFxBattle* b, int card) {
    const PsoFxCard* c = &b->cards[card];
    int team = b->team[c->owner], p, n = 0;
    for (p = 0; p < 4; p++) {
        const PsoFxCard* sc;
        if (p == c->owner || !b->player_valid[p] || b->sc[p] == PSO_FX_NONE) continue;
        if (b->team[p] != team) continue;
        sc = &b->cards[b->sc[p]];
        if (c->x - sc->x < 2 && sc->x - c->x < 2 &&
            c->y - sc->y < 2 && sc->y - c->y < 2) n++;
    }
    return n;
}

static inline PsoAssistCard pso_ap_assist_card(const PsoFxBattle* b, int card) {
    PsoAssistCard a;
    const PsoFxCard* c = &b->cards[card];
    a.type = c->type; a.species = c->species; a.cost = c->cost;
    a.attack_mode = c->attack_mode;
    a.team_count = pso_ap_count_set8(b, card);
    a.team_loss_count = b->team_loss_count[b->team[c->owner]];
    a.adjacent_allies = pso_ap_adjacent_allies(b, card);
    return a;
}

/* PSO3_Card_ComputeAttackPower (0x80236EE8). Returns the card's final power. */
static inline int pso_compute_attack_power(PsoFxBattle* b, int card, int broadcast, int recurse) {
    PsoFxCard* c = &b->cards[card];
    int mode, atk, tech, primary, secondary, i;
    c->hit_count = 1;
    c->ap_bonus = 0;
    c->tp_bonus = 0;
    mode = pso_ap_stat_mode(c);
    pso_ap_select_stats(mode, c->cur_hp, c->cur_ap, c->cur_tp, &primary, &secondary);
    atk = primary;
    tech = secondary;

    if (!recurse) {
        for (i = 0; i < c->linked_count; i++) {
            const PsoFxCard* lc = &b->cards[c->linked[i]];
            atk += lc->base_ap;
            tech += lc->base_tp;
        }
    }
    if (c->type == 0 || c->type == 1) {
        int p = c->owner;
        for (i = 0; i < 8; i++) {
            int bi = b->board[p][i];
            if (bi == PSO_FX_NONE) continue;
            if (b->cards[bi].species == 0x17 && !(b->cards[bi].flags & 2)) {
                int a2, t2;
                pso_ap_select_stats(mode, b->cards[bi].cur_hp, b->cards[bi].cur_ap,
                                    b->cards[bi].cur_tp, &a2, &t2);
                atk += a2;
                tech += t2;
            }
        }
    }
    if (c->type == 2 && c->owner_flag) {
        int sc = b->sc[c->owner];
        if (sc != PSO_FX_NONE && sc != card) {
            pso_compute_attack_power(b, sc, broadcast, 1);
            atk = b->cards[sc].ap_total + b->cards[sc].ap_bonus + atk;
            tech = b->cards[sc].tp_total + b->cards[sc].tp_bonus + tech;
        }
    }
    /* the freeze bits live in the attack record's flag word (card+0x80, PSO3_BitSet_TestAt24(
     * card+0x5C, 0x10/0x20)) - not card+0x50 (session 27, tools/cardlog.py on real attacks) */
    if (!(c->atk_flags & 0x10u)) c->ap_total = pso_clamp99(atk);
    if (!(c->atk_flags & 0x20u)) c->tp_total = pso_clamp99(tech);

    if (broadcast) pso_fx_broadcast_event(b, card, 1);

    {
        PsoAssistCard ac = pso_ap_assist_card(b, card);
        int dap = 0, dtp = 0;
        pso_assist_stat_bonus(&ac, b->assist_codes[c->owner], b->assist_count[c->owner],
                              &dap, &dtp);
        c->ap_bonus += dap;                 /* rules.py adds unclamped here */
        c->tp_bonus += dtp;
    }

    {
        int total;
        if (c->attack_mode == 2)      total = c->tp_total + c->tp_bonus;
        else if (c->attack_mode == 1) total = c->ap_total + c->ap_bonus;
        else                          total = 0;
        total *= c->multiplier;
        c->power = pso_clamp99(total);
    }
    if (broadcast) {
        pso_fx_broadcast_event(b, card, 2);
        /* card+0x80 bit 0x100 (card+0x50 bit 0x100 is set on every attacker - reading it gave +5
         * to all 119 real attacks checked, the game to none) */
        if (c->atk_flags & 0x100u) c->power = pso_clamp99(c->power + 5);
    }
    for (i = 0; i < b->assist_count[c->owner]; i++) {
        int code = b->assist_codes[c->owner][i];
        if (code == 0x1C && c->attack_mode == 1) c->power = 0;
        else if (code == 8 && c->power > 6) c->power = 0;
        else if (code == 0x26 && c->type != 0 && c->type != 1) c->power = 2;
    }
    return c->power;
}

#endif /* PSO_ATTACK_POWER_H */
