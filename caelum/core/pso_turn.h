/* pso_turn.h - readable core: a minimal battle-turn step runner.
 *
 * Sequences the verified pieces over the unified model (pso_model.h): compute the
 * attacker's power (pso_attack_power.h's PSO3_Card_ComputeAttackPower), run the
 * attack against each chosen target (pso_model_attack), flush pending incoming
 * power (pso_model_flush), and report the DetermineWinner result over scores
 * built from the model. Target CHOICE stays with the caller / the 49-mode
 * resolver; this sequences only the apply phase of a turn.
 */
#ifndef PSO_TURN_H
#define PSO_TURN_H

#include "pso_model.h"
#include "pso_attack_power.h"
#include "pso_battle.h"

#define PSO_TURN_MAX_LOG 16

typedef struct {
    int attacker;                    /* model card index */
    int targets[PSO_T_MAX_TARGETS];  /* model card indices */
    int target_count;
    int defense;
    int die1, die2;
    int hits;
    int power;                       /* PSO_FX_POWER_NONE = compute from attacker */
    int reduction;
    int shields[2];
} PsoTurnAction;

/* One attack action: hit every chosen target, then flush pending incoming power.
 * Returns the total number of hits landed. */
static inline int pso_turn_attack(PsoModelBattle* m, PsoTurnAction* a) {
    PsoFxBattle f;
    PsoHitResult log[PSO_TURN_MAX_LOG];
    int i, power, total = 0;
    pso_model_to_fx(m, &f);
    power = (a->power == PSO_FX_POWER_NONE)
              ? pso_compute_attack_power(&f, a->attacker, 1, 0) : a->power;
    for (i = 0; i < a->target_count; i++) {
        int ti = a->targets[i];
        total += pso_model_attack(m, a->attacker, &ti, a->defense, a->die1, a->die2,
                                  a->hits, power, a->reduction, a->shields, log,
                                  PSO_TURN_MAX_LOG);
    }
    pso_model_flush(m, a->attacker, a->shields, 0, 0, 0);
    return total;
}

/* Choose targets with the full 49-mode resolver, then run the attack action.
 * `targets_out`/`n_out` receive the chosen model card indices. Returns hits. */
static inline int pso_turn_attack_mode(PsoModelBattle* m, int attacker, int source,
                                       int subject_handle, int target_handle,
                                       const PsoTplan* plan, int mode, int filter_flag,
                                       int defense, int die1, int die2, int hits,
                                       int power, int reduction, int shields[2],
                                       int targets_out[PSO_T_MAX_TARGETS], int* n_out) {
    PsoTurnAction a;
    int i, total;
    *n_out = pso_model_resolve(m, source, subject_handle, target_handle, plan, mode,
                               filter_flag, targets_out);
    memset(&a, 0, sizeof(a));
    a.attacker = attacker;
    a.target_count = *n_out;
    for (i = 0; i < *n_out; i++) a.targets[i] = targets_out[i];
    a.defense = defense; a.die1 = die1; a.die2 = die2; a.hits = hits;
    a.power = power; a.reduction = reduction;
    a.shields[0] = shields[0]; a.shields[1] = shields[1];
    total = pso_turn_attack(m, &a);
    shields[0] = a.shields[0]; shields[1] = a.shields[1];
    return total;
}

/* Choose targets with the 49-mode resolver, then apply one ability effect to each
 * (pso_apply_effect family). `targets_out`/`n_out` receive the chosen indices.
 * Returns the number of targets the effect was applied to. */
static inline int pso_turn_ability(PsoModelBattle* m, int source, int subject_handle,
                                   int target_handle, const PsoTplan* plan, int mode,
                                   int filter_flag, PsoFxStatus* slot, int mag1,
                                   int mag2, int opcode, int phase_mask,
                                   int targets_out[PSO_T_MAX_TARGETS], int* n_out) {
    int i;
    *n_out = pso_model_resolve(m, source, subject_handle, target_handle, plan, mode,
                               filter_flag, targets_out);
    for (i = 0; i < *n_out; i++)
        pso_model_apply_effect(m, targets_out[i], slot, mag1, mag2, opcode, phase_mask,
                               source);
    return *n_out;
}

/* rules.py team_sc_hp: sum of the team's Story Characters' current HP. */
static inline int pso_turn_team_sc_hp(const PsoModelBattle* m, int team) {
    int p, total = 0;
    for (p = 0; p < 4; p++) {
        const PsoModelPlayer* pl = &m->players[p];
        if (!pl->valid || pl->sc < 0 || pl->sc >= m->card_count) continue;
        if (pl->team != team) continue;
        total += m->cards[pl->sc].cur_hp > 0 ? m->cards[pl->sc].cur_hp : 0;
    }
    return total;
}

/* battedrv.py's match-outcome rule: a team has lost its SC when any of its
 * Story Characters is at 0 HP. */
static inline int pso_turn_team_sc_lost(const PsoModelBattle* m, int team) {
    int p;
    for (p = 0; p < 4; p++) {
        const PsoModelPlayer* pl = &m->players[p];
        if (!pl->valid || pl->sc < 0 || pl->sc >= m->card_count) continue;
        if (pl->team != team) continue;
        if (m->cards[pl->sc].cur_hp < 1) return 1;
    }
    return 0;
}

/* Build the DetermineWinner score pair from the model's tracked stats. */
static inline void pso_turn_scores(const PsoModelBattle* m, PsoTeamScore out[2]) {
    int i;
    memset(out, 0, sizeof(PsoTeamScore) * 2);
    for (i = 0; i < 2; i++) {
        out[i].sc_losses = pso_turn_team_sc_lost(m, i);
        out[i].kills_dealt = m->stats_kills[i];
        out[i].damage_dealt = m->stats_damage[i];
        out[i].sc_hp_total = pso_turn_team_sc_hp(m, i);
    }
}

/* DetermineWinner over the model (PSO_TEAM_A / PSO_TEAM_B / PSO_TIE). */
static inline int pso_turn_winner(const PsoModelBattle* m) {
    PsoTeamScore s[2];
    pso_turn_scores(m, s);
    return pso_battle_decide(&s[0], &s[1]);
}

#endif /* PSO_TURN_H */
