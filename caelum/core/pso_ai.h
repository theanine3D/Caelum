/* pso_ai.h - readable core: pure AI-planner helpers.
 *
 * Ports the small, side-effect-free pieces of the EP3 AI planner that
 * tools/aiprm.py documents and verifies against the decompiles (see
 * pso_ep3_ai_scorers.md). The stateful scorer bodies and the plan state machine
 * stay in tools/aiprm.py; these are the pure functions the executors call, taken
 * with explicit inputs so they are unit-testable and cross-checkable.
 *
 * Mirrored: tools/aiprm.py ai_behaviour_flag, ai_effective_move_range,
 * apply_plan_continuity_bonus, choose_escape_square, choose_guard_square,
 * choose_approach_card, select_plan_mode, ai_choose_strategy_37/3a.
 */
#ifndef PSO_AI_H
#define PSO_AI_H

/* PSO3_AI_ScoreWeighted_FGH (0x8025C4F4): the aggregate behaviour flag is max(). */
static inline int pso_ai_behaviour_flag(int f, int g, int h) {
    int m = f;
    if (g > m) m = g;
    if (h > m) m = h;
    return m;
}

/* PSO3_AI_GetEffectiveMoveRange (0x8025A084): min(player move cap, card MV). */
static inline int pso_ai_effective_move_range(int player_move_cap, int card_move_points) {
    return card_move_points < player_move_cap ? card_move_points : player_move_cap;
}

/* PSO3_AI_ApplyPlanContinuityBonus_54_5b (0x802705A0): for every existing plan
 * step whose id matches, add `weight` to candidate_scores[its kind]. */
static inline void pso_ai_apply_continuity(int scores[5], const int* ids, const int* kinds,
                                           int n, int step_id, int weight) {
    int i;
    for (i = 0; i < n; i++)
        if (ids[i] == step_id && kinds[i] >= 0 && kinds[i] < 5)
            scores[kinds[i]] += weight;
}

/* The square scan in PlanEscapeHunter/PlanApproachHunter: lowest threat, ties
 * broken by the lowest cost (the engine's `threat < best or (== and cost <=)`).
 * Returns the chosen square, or -1 when it is own_pos or the list is empty. */
static inline int pso_ai_choose_escape_square(const int* reach, int n, int own_pos,
                                              const int* threat, const int* cost) {
    int best = -1, bt = 0, bc = 0, i;
    for (i = 0; i < n; i++) {
        int t = threat[i], c = cost[i];
        if (best < 0 || t < bt || (t == bt && c <= bc)) { best = reach[i]; bt = t; bc = c; }
    }
    return (best < 0 || best == own_pos) ? -1 : best;
}

/* The square scan in PlanGuardArkz: lowest enemy_move_cost, ties keep the LAST
 * minimum (`<=`). Own cost is recorded in *own_out. Returns best square or -1. */
static inline int pso_ai_choose_guard_square(const int* lines, int n, const int* in_reach,
                                             const int* ecost, const int* ocost, int* own_out) {
    int best = -1, bc = 0, bo = 0, i;
    for (i = 0; i < n; i++) {
        if (!in_reach[i]) continue;
        if (best < 0 || ecost[i] <= bc) { best = lines[i]; bc = ecost[i]; bo = ocost[i]; }
    }
    *own_out = best < 0 ? 0 : bo;
    return best;
}

/* The own-card pre-pick in PlanApproachArkz: walk the cards in REVERSE, keep the
 * nearest to the target (strict `<`). Eligible if field1 != 0, or it is the
 * first examined card and the weight-0x59 rand() gate passed. Returns index/-1. */
static inline int pso_ai_choose_approach_card(const int* field1, const int* px,
                                              const int* py, int n, int tx, int ty,
                                              int rand_weight_ok) {
    int best = -1, best_d = 0, i;
    for (i = n - 1; i >= 0; i--) {
        int eligible = field1[i] != 0 || (best < 0 && rand_weight_ok);
        if (eligible) {
            int dx = px[i] > tx ? px[i] - tx : tx - px[i];
            int dy = py[i] > ty ? py[i] - ty : ty - py[i];
            int d = dx + dy;
            if (best < 0 || d < best_d) { best = i; best_d = d; }
        }
    }
    return best;
}

/* PSO3_AI_SelectPlanModeHunter/Arkz: if the step is the own SC, the self chooser;
 * else the step param selects the area (0/2), distance chooser, or 5 (stop). The
 * chooser results are passed directly (each chooser is only reached in one arm). */
static inline int pso_ai_select_plan_mode(int step_is_own_sc, int step_param,
                                          int choose_37, int choose_3e, int choose_46) {
    if (step_is_own_sc) return choose_37;
    if (step_param == 0 || step_param == 2) return choose_3e;
    if (step_param < 0 || step_param > 3) return 5;
    return choose_46;
}

/* PSO3_AI_ChooseStrategyHunter_37_3d (0x8026094C): 0/1/5 chooser. `w` is the
 * weight lookup (index by the weight id). */
static inline int pso_ai_choose_strategy_37(int hp_gt9, int actor_self, int active,
                                            int opt, int area_gt1, int ctx2,
                                            const int* ids, const int* kinds, int n,
                                            int step_id, const int* w) {
    int s[5], c;
    s[0] = w[0x37]; s[1] = 0; s[2] = 0; s[3] = w[0x38]; s[4] = 0;
    c = w[0x39];
    if (active > 0 && opt < 2) s[0] += w[0x3A];
    if (actor_self) {
        if (area_gt1) s[3] += w[0x3C];
        if (ctx2) s[3] += w[0x3B];
    }
    if (hp_gt9) c += w[0x3D];
    pso_ai_apply_continuity(s, ids, kinds, n, step_id, 0x54);
    if (active > 0 && s[3] <= s[0] && c <= s[0]) return 0;
    if (actor_self && s[0] <= s[3] && c <= s[3]) return 1;
    return 5;
}

/* PSO3_AI_ChooseStrategyArkz_3a_43 (0x8025CC90): the Arkz self/low-HP chooser. */
static inline int pso_ai_choose_strategy_3a(int hp_gt9, int actor_self, int active,
                                            int opt, int area_pos, int ctx2, int ctx8,
                                            const int* ids, const int* kinds, int n,
                                            int step_id, const int* w) {
    int s[5], c;
    s[0] = w[0x3A]; s[1] = 0; s[2] = 0; s[3] = w[0x3B]; s[4] = 0;
    c = w[0x3C];
    if (active > 0 && opt < 2) s[0] += w[0x3D];
    if (actor_self) {
        if (area_pos) s[3] += w[0x3F];
        if (ctx2) s[3] += w[0x3E];
        if (ctx8) s[3] += w[0x43];
    }
    if (hp_gt9) c += w[0x42];
    pso_ai_apply_continuity(s, ids, kinds, n, step_id, 0x5B);
    if (active > 0 && s[3] <= s[0] && c <= s[0]) return 0;
    if (actor_self && s[0] <= s[3] && c <= s[3]) return 1;
    return 5;
}

/* PSO3_AI_ScoreHunter_Target_1f_26 (0x8026EDC4): the Hunters target scorer.
 * `own_sc`/`target_sc` are (hp, x, y). `id_offset` shifts every weight id (the
 * Arkz counterpart _22_29 is identical with offset 3). */
static inline int pso_ai_target_hunter(int live_count, int ohp, int ox, int oy,
                                       int thp, int tx, int ty, int team_max_sc_hp,
                                       int team_max_dist, int id_offset, const int* w) {
    int n = live_count - 1, score = 0;
    int adx = tx - ox > 0 ? tx - ox : ox - tx;
    int ady = ty - oy > 0 ? ty - oy : oy - ty;
    (void)ohp;
    if (live_count == 1) score = w[0x20 + id_offset];
    else if (n == 1) score = w[0x21 + id_offset];
    else if (n == 2) score = w[0x22 + id_offset];
    else if (n > 2) score = w[0x23 + id_offset];
    if ((adx > ady ? adx : ady) <= 1) score += w[0x26 + id_offset];
    if (thp < 6) score += w[0x24 + id_offset];
    if (thp <= team_max_sc_hp) score += w[0x1F + id_offset];
    if (adx + ady <= team_max_dist) score += w[0x25 + id_offset];
    return score;
}

/* PSO3_AI_ApplyRepeatTargetPenalty_53_5a (0x8027041C): a candidate whose id is
 * already targeted by a plan step (kind != 2) is scaled by (100-weight)/100 and
 * its counter incremented. `scores`/`counts` are modified in place. */
static inline void pso_ai_repeat_penalty(int* ids, int* scores, int* counts, int n,
                                         const int* plan_ids, int plan_n, int weight) {
    int i, j;
    for (i = 0; i < n; i++) {
        int hit = 0;
        for (j = 0; j < plan_n; j++) if (plan_ids[j] == ids[i]) { hit = 1; break; }
        if (hit) { scores[i] = scores[i] * (100 - weight) / 100; counts[i] += 1; }
    }
}

/* PSO3_AI_ScoreHunter_TargetPriority_27_36 (0x8026EA9C): the Hunters per-card
 * target-priority scorer. `id_offset` shifts every weight id (Arkz _2a_39 = +3). */
static inline int pso_ai_target_priority_hunter(int target_ap, int target_hp,
                                                int subcat, int target_tp, int ox, int oy,
                                                int tx, int ty, int team_min_dist,
                                                int id_offset, const int* w) {
    int score = 0;
    int adx = tx - ox > 0 ? tx - ox : ox - tx;
    int ady = ty - oy > 0 ? ty - oy : oy - ty;
    if (target_ap < 3) score += w[0x27 + id_offset];
    else if (target_ap < 5) score += w[0x28 + id_offset];
    else if (target_ap < 7) score += w[0x29 + id_offset];
    else if (target_ap < 9) score += w[0x2A + id_offset];
    else score += w[0x2B + id_offset];
    if (target_hp < 3) score += w[0x2C + id_offset];
    else if (target_hp < 5) score += w[0x2D + id_offset];
    else if (target_hp < 7) score += w[0x2E + id_offset];
    else if (target_hp < 9) score += w[0x2F + id_offset];
    if (target_hp > 8) score += w[0x30 + id_offset];
    if ((adx > ady ? adx : ady) <= 1) score += w[0x36 + id_offset];
    if (subcat == 1) score += w[0x31 + id_offset];
    else if (subcat == 2) score += w[0x32 + id_offset];
    if (target_tp < 1) score += w[0x34 + id_offset];
    else score += w[0x33 + id_offset];
    if (adx + ady <= team_min_dist) score += w[0x35 + id_offset];
    return score;
}

/* The DOL HP-ratio tiers. NOTE: tools/aiprm.py compares a float32-rounded ratio
 * against float64 literals, so mirror that exactly (compare the float against
 * double literals, not float literals). */
static inline int pso_ai_hp_tier(int cur_hp, int max_hp) {
    float ratio = max_hp ? (float)cur_hp / (float)max_hp : 0.0f;
    if (ratio <= 0.2) return 0;
    if (ratio <= 0.4) return 1;
    if (ratio <= 0.6) return 2;
    if (ratio <= 0.8) return 3;
    return 4;
}

/* PSO3_AI_ScoreHunter_SelfState_00_09 (0x8026F54C): the Hunters self-state scorer. */
static inline int pso_ai_self_state_hunter(int live_count, int cur_hp, int max_hp,
                                           const int* w) {
    int n = live_count - 1, score = 0;
    if (live_count == 1) score = w[0];
    else if (n >= 1 && n <= 3) score = w[n];
    else if (n > 3) score = w[4];
    score += w[5 + pso_ai_hp_tier(cur_hp, max_hp)];
    return score;
}

/* PSO3_AI_ScoreArkz_SelfState_00_0c (0x802701CC): the Arkz self-state scorer. */
static inline int pso_ai_self_state_arkz(int option_count, int cur_hp, int max_hp,
                                         int area_overlap_count, int ctx2, const int* w) {
    int n = option_count - 1, score = 0, m = area_overlap_count - 1;
    if (option_count == 1) score = w[0];
    else if (n == 1) score = w[1];
    else if (n == 2) score = w[2];
    else if (n > 2) score = w[3];
    score += w[4 + pso_ai_hp_tier(cur_hp, max_hp)];
    if (m == 1) score += w[0x0A];
    else if (m == 2) score += w[0x0B];
    else if (m > 2) score += w[0x0C];
    if (ctx2) score += w[9];
    return score;
}

/* PSO3_AI_WeightForCardEntry (0x8026D764), faction-SHARED (+6 for Arkz). */
static inline int pso_ai_weight_for_card_entry(int in_team_slot, int count, int card_limit,
                                               int board_count, const int* w, int off) {
    int base = in_team_slot ? w[0x61 + off] : w[0x62 + off];
    int score = count * 5 + base;
    if (card_limit <= count) score += w[0x63 + off];
    if (board_count == 2) score += w[0x64 + off];
    else if (board_count == 3) score += w[0x65 + off];
    else if (board_count > 3) score += w[0x66 + off];
    return score;
}

/* PSO3_AI_ScoreArkz_5c_65 (0x8025F288): the four Arkz assist-picker weights. */
static inline void pso_ai_picker_weights_arkz(const int* present, int own_area,
                                              int enemy_area, int option_count,
                                              int choose_result, const int* w, int out[4]) {
    int w0 = present[0] ? w[0x5C] : 0;
    int w1 = w[0x5D];
    int w2 = w[0x5E];
    int w3 = present[3] ? w[0x5F] : 0;
    if (own_area < 1) w1 += w[0x60];
    if (enemy_area > 0) w1 += w[0x61];
    if (option_count == 1) w2 += w[0x62];
    else if (option_count == 2) w2 += w[99];
    if (choose_result == 1) w2 += w[100];
    else if (choose_result > 1) w2 += w[0x65];
    out[0] = w0 > 0 ? w0 : 0;
    out[1] = present[1] ? (w1 > 0 ? w1 : 0) : 0;
    out[2] = present[2] ? (w2 > 0 ? w2 : 0) : 0;
    out[3] = w3 > 0 ? w3 : 0;
}

/* PSO3_AI_ScoreHunter_55_5f (0x80261F08): the five Hunters action-picker weights. */
static inline void pso_ai_picker_weights_hunter(const int* present, int has_nonsubclass,
                                                int has_subclass, int option_count,
                                                int choose_result, const int* w, int out[5]) {
    int w0 = present[0] ? w[0x55] : 0;
    int w1 = present[1] ? w[0x56] : 0;
    int w2 = w[0x57];
    int w3 = w[0x58];
    int w4 = present[4] ? w[0x59] : 0;
    if (!has_nonsubclass) w2 += w[0x5A];
    if (!has_subclass) w2 += w[0x5B];
    if (!present[2]) w2 = 0;
    if (option_count == 1) w3 += w[0x5C];
    else if (option_count == 2) w3 += w[0x5D];
    if (choose_result == 1) w3 += w[0x5E];
    else if (choose_result > 1) w3 += w[0x5F];
    if (!present[3]) w3 = 0;
    out[0] = w0 > 0 ? w0 : 0;
    out[1] = w1 > 0 ? w1 : 0;
    out[2] = w2 > 0 ? w2 : 0;
    out[3] = w3 > 0 ? w3 : 0;
    out[4] = w4 > 0 ? w4 : 0;
}

/* PSO3_AI_ScoreHunter_46_4b / Arkz _4c_51: the strategy chooser (returns 0/3/5). */
static inline int pso_ai_choose_strategy(int active, int opt, int dist, int plan_param,
                                         const int* ids, const int* kinds, int n, int step_id,
                                         const int* w, int base_id, int cont_w) {
    int s[5], c;
    s[0] = w[base_id]; s[1] = 0; s[2] = 0; s[3] = w[base_id + 1]; s[4] = 0;
    c = w[base_id + 2];
    if (active > 0 && opt < 2) s[0] += w[base_id + 3];
    if (dist < 2) s[3] += w[base_id + 5];
    if (plan_param > 0x3B) s[3] += w[base_id + 4];
    pso_ai_apply_continuity(s, ids, kinds, n, step_id, cont_w);
    if (active > 0 && s[3] <= s[0] && c <= s[0]) return 0;
    if (s[0] <= s[3] && c <= s[3]) return 3;
    return 5;
}

/* PSO3_AI_ChooseStrategyHunter_3e_43 / Arkz _44_49: the AREA variant. */
static inline int pso_ai_choose_strategy_area(int active, int opt, int area_pos,
                                              int plan_param, const int* ids, const int* kinds,
                                              int n, int step_id, const int* w, int base_id,
                                              int cont_w) {
    int s[5], c;
    s[0] = w[base_id]; s[1] = 0; s[2] = 0; s[3] = w[base_id + 1]; s[4] = 0;
    c = w[base_id + 2];
    if (active > 0 && opt < 2) s[0] += w[base_id + 3];
    if (area_pos) s[3] += w[base_id + 5];
    if (plan_param > 0x4F) s[3] += w[base_id + 4];
    pso_ai_apply_continuity(s, ids, kinds, n, step_id, cont_w);
    if (active > 0 && s[3] <= s[0] && c <= s[0]) return 0;
    if (s[0] <= s[3] && c <= s[3]) return 3;
    return 5;
}

/* PSO3_AI_ScoreHunter_12_1e (0x8026EFFC): the second per-card priority scorer.
 * `id_offset` shifts every id (Arkz _15_21 = +3). */
static inline int pso_ai_priority_hunter_12_1e(int target_ap, int target_hp, int subcat,
                                               int target_tp, int closest_sc, int id_offset,
                                               const int* w) {
    int score = 0;
    if (target_ap == 0) score += w[0x12 + id_offset];
    else if (target_ap < 3) score += w[0x13 + id_offset];
    else if (target_ap < 5) score += w[0x14 + id_offset];
    else if (target_ap < 7) score += w[0x15 + id_offset];
    else if (target_ap > 6) score += w[0x16 + id_offset];
    if (target_hp < 3) score += w[0x17 + id_offset];
    else if (target_hp < 5) score += w[0x18 + id_offset];
    else if (target_hp < 7) score += w[0x19 + id_offset];
    else if (target_hp > 6) score += w[0x1A + id_offset];
    if (subcat == 1) score += w[0x1B + id_offset];
    else if (subcat == 2) score += w[0x1C + id_offset];
    if (target_tp < 1) score += w[0x1E + id_offset];
    else score += w[0x1D + id_offset];
    if (closest_sc) score += w[0x10 + id_offset];
    return score;
}

/* PSO3_AI_ScoreHunter_Dispatch / Arkz: one target player's candidate list - the
 * SC (kind 1, target scorer) then each board card (kind 3, priority scorer).
 * Returns the candidate count; fills out_kind/out_score. */
static inline int pso_ai_score_candidates(int faction, int ohp, int ox, int oy,
                                          int live_count, int sc_hp, int sc_x, int sc_y,
                                          int team_max_sc_hp, int team_max_dist,
                                          const int* cards, int ncards, int team_min_dist,
                                          const int* w, int* out_kind, int* out_score,
                                          int out_cap) {
    int off = faction ? 3 : 0, i, n = 0;
    (void)ohp;
    if (n >= out_cap) return 0;
    out_kind[n] = 1;
    out_score[n] = pso_ai_target_hunter(live_count, ohp, ox, oy, sc_hp, sc_x, sc_y,
                                        team_max_sc_hp, team_max_dist, off, w);
    n++;
    for (i = 0; i < ncards && n < out_cap; i++) {
        const int* c = &cards[i * 6];
        out_kind[n] = 3;
        out_score[n] = pso_ai_target_priority_hunter(c[0], c[1], c[2], c[3], ox, oy,
                                                     c[4], c[5], team_min_dist, off, w);
        n++;
    }
    return n;
}

/* PSO3_AI_ScoreHunter_SelfStateCombined / Arkz: the SC candidate (kind 0) scores
 * base_score, each own board card (kind 2) scores base_score + its stat score. */
static inline int pso_ai_self_state_candidates(int base_score, const int* card_scores,
                                               int ncards, int* out_kind, int* out_score,
                                               int out_cap) {
    int i, n = 0;
    if (n >= out_cap) return 0;
    out_kind[n] = 0; out_score[n] = base_score; n++;
    for (i = 0; i < ncards && n < out_cap; i++) {
        out_kind[n] = 2; out_score[n] = base_score + card_scores[i]; n++;
    }
    return n;
}

/* PlanStep_ModeA/ModeB dispatch: 0 -> set_card, 1 -> escape, 3 -> attack, else
 * none. Returns 0 = none / 1 = set_card / 2 = escape / 3 = attack. */
static inline int pso_ai_plan_executor_for_mode(int mode) {
    if (mode == 0) return 1;
    if (mode == 1) return 2;
    if (mode == 3) return 3;
    return 0;
}

#endif /* PSO_AI_H */
