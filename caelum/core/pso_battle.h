/* pso_battle.h - readable core: match outcome rules.
 *
 * Mirrors the verified cascade in PSO3_Battle_DetermineWinner (0x8023DD54).
 * The original stops at the first difference, in this order:
 *   1. SC losses per team      - FEWER wins
 *   2. total SC current HP     - MORE wins
 *   3. kills dealt             - MORE wins
 *   4. damage dealt            - MORE wins
 *   5. weighted dice-off       - repeated until decisive (needs the battle RNG
 *                                and the match weights ctx[+0x1B78]/[+0x1B7C])
 *
 * Steps 1-4 are pure and are implemented here; step 5 is left to the caller
 * (it needs the shared dice stream), so the function returns PSO_TIE when the
 * four criteria are all equal. This is exactly what the original's dice stage
 * is reached on. The counters must accumulate exactly right or a close match is
 * awarded to the wrong team (the kill/damage accumulators are tiebreaker
 * inputs, not just stats).
 */
#ifndef PSO_BATTLE_H
#define PSO_BATTLE_H

typedef struct {
    int sc_losses;      /* Story Characters lost this match */
    int sc_hp_total;    /* total current HP across the team's SCs */
    int kills_dealt;    /* game_data[+0x1EE0] summed over the team */
    int damage_dealt;   /* game_data[+0x1EDC] summed over the team */
} PsoTeamScore;

enum { PSO_TEAM_A = 0, PSO_TEAM_B = 1, PSO_TIE = 2 };

/* The weighted dice-off used by BOTH PSO3_Battle_DetermineFirstPlayer (0x8023EC80)
 * and the winner cascade's final stage: each side's rolled dice sum is scaled by
 * its match weight and compared; the higher scaled sum wins, equal is a re-roll.
 * Returns 0 (team A), 1 (team B) or -1 (tie -> roll again). */
static inline int pso_weighted_dice_off(int sum_a, int sum_b, int weight_a, int weight_b) {
    int a = sum_a * weight_a, b = sum_b * weight_b;
    if (b < a) return 0;
    if (a < b) return 1;
    return -1;
}

/* Match weights from the rules object: ctx[+0x1B78] (= rules[+0x134]) is team B's
 * weight and ctx[+0x1B7C] (= rules[+0x130] - rules[+0x134]) is team A's. */
static inline void pso_first_player_weights(int rules_130, int rules_134,
                                            int* weight_a, int* weight_b) {
    *weight_b = rules_134;
    *weight_a = rules_130 - rules_134;
}

static inline int pso_battle_decide(const PsoTeamScore* a, const PsoTeamScore* b) {
    if (a->sc_losses != b->sc_losses)
        return a->sc_losses < b->sc_losses ? PSO_TEAM_A : PSO_TEAM_B;
    if (a->sc_hp_total != b->sc_hp_total)
        return a->sc_hp_total > b->sc_hp_total ? PSO_TEAM_A : PSO_TEAM_B;
    if (a->kills_dealt != b->kills_dealt)
        return a->kills_dealt > b->kills_dealt ? PSO_TEAM_A : PSO_TEAM_B;
    if (a->damage_dealt != b->damage_dealt)
        return a->damage_dealt > b->damage_dealt ? PSO_TEAM_A : PSO_TEAM_B;
    return PSO_TIE;
}

#endif /* PSO_BATTLE_H */
