/* pso_ai_plan.h - readable core: AI plan-step record builders.
 *
 * Ports the Plan* step builders documented in tools/aiprm.py (and
 * pso_ep3_ai_scorers.md section 7): they assemble the 0xB4-byte plan-step record
 * the plan state machine stores and the executors replay. Pure functions of
 * their inputs, so they are unit-testable and cross-checkable against aiprm.py.
 *
 * Mirrored: build_set_card_step, build_escape_step, build_approach_step,
 * build_attack_step, build_guard_step (and the make_plan_step layout).
 */
#ifndef PSO_AI_PLAN_H
#define PSO_AI_PLAN_H

#define PSO_AI_STEP_MAX_IDS 16
#define PSO_AI_COMBO_SLOTS 6

/* label codes (the engine writes a short string; a code keeps it comparable) */
enum {
    PSO_AI_LABEL_NONE   = 0,
    PSO_AI_LABEL_ESCAPE = 1,
    PSO_AI_LABEL_APPROCH = 2,
    PSO_AI_LABEL_ATTACK = 3,
    PSO_AI_LABEL_GUARD  = 4
};

typedef struct {
    int action_type;                 /* +0x00 */
    int actor;                       /* +0x08 */
    int source_field;                /* +0x0C */
    int source_instance;             /* +0x10 */
    int target_id;                   /* +0x8A */
    int kind;                        /* +0x8C */
    int move_cost;                   /* +0x84 */
    int owner;                       /* +0x88 */
    int is_assist;                   /* +0x90 */
    int target_x;                    /* +0x74 */
    int target_y;                    /* +0x78 */
    int best_slot;                   /* +0x70 */
    int in_place_flag;               /* +0x7C */
    int label;                       /* +0x94 (label code) */
    int target_n;                    /* +0x26 list count */
    int target_ids[PSO_AI_STEP_MAX_IDS];
    int combo_n;                     /* +0x16 list count */
    int combo_ids[PSO_AI_STEP_MAX_IDS];
} PsoAiPlanStep;

/* make_plan_step defaults */
static inline void pso_ai_step_init(PsoAiPlanStep* s) {
    int i;
    s->action_type = s->actor = s->source_field = s->source_instance = 0;
    s->target_id = s->kind = s->move_cost = s->owner = 0;
    s->is_assist = s->target_x = s->target_y = s->best_slot = s->in_place_flag = 0;
    s->label = PSO_AI_LABEL_NONE;
    s->target_n = s->combo_n = 0;
    for (i = 0; i < PSO_AI_STEP_MAX_IDS; i++) { s->target_ids[i] = 0; s->combo_ids[i] = 0; }
}

/* PSO3_AI_PlanSetCardHunter (0x8026235C) / _Arkz (0x8025F6F4). */
static inline void pso_ai_build_set_card_step(PsoAiPlanStep* s, int owner, int source_field,
                                              int source_instance, int chosen_card_id,
                                              int set_cost, int is_assist, int assist_slot,
                                              int target_x, int target_y) {
    pso_ai_step_init(s);
    s->action_type = 2;
    s->actor = is_assist ? assist_slot : owner;
    s->source_field = source_field;
    s->source_instance = source_instance;
    s->target_id = chosen_card_id;
    s->kind = 0;
    s->move_cost = set_cost;
    s->owner = owner;
    s->is_assist = is_assist ? 1 : 0;
    s->target_x = target_x;
    s->target_y = target_y;
}

/* PSO3_AI_PlanEscapeHunter (0x80261C88). */
static inline void pso_ai_build_escape_step(PsoAiPlanStep* s, int owner, int source_field,
                                            int source_instance, int target_id, int x, int y,
                                            int move_cost) {
    pso_ai_step_init(s);
    s->action_type = 3;
    s->actor = owner;
    s->source_field = source_field;
    s->source_instance = source_instance;
    s->target_id = target_id;
    s->kind = 1;
    s->move_cost = move_cost;
    s->target_x = x;
    s->target_y = y;
    s->owner = owner;
    s->label = PSO_AI_LABEL_ESCAPE;
}

/* PSO3_AI_PlanApproachHunter (0x80260D34): the attack planner's fallback. */
static inline void pso_ai_build_approach_step(PsoAiPlanStep* s, int owner, int source_field,
                                              int source_instance, int target_id, int x, int y,
                                              int move_cost) {
    pso_ai_step_init(s);
    s->action_type = 3;
    s->actor = owner;
    s->source_field = source_field;
    s->source_instance = source_instance;
    s->target_id = target_id;
    s->kind = 3;
    s->move_cost = move_cost;
    s->target_x = x;
    s->target_y = y;
    s->owner = owner;
    s->label = PSO_AI_LABEL_APPROCH;
}

/* PSO3_AI_PlanAttackHunter (0x80261450): attack-move vs attack-in-place. */
static inline void pso_ai_build_attack_step(PsoAiPlanStep* s, int owner, int moved,
                                            int source_field, int source_instance,
                                            int target_id, int best_x, int best_y,
                                            int move_cost, int action_cost,
                                            const int* target_ids, int target_n,
                                            const int* combo_ids, int combo_n,
                                            int best_slot) {
    int i;
    pso_ai_step_init(s);
    if (moved) {
        s->action_type = 3;
        s->actor = owner;
        s->source_field = 0;
        s->source_instance = source_instance;
        s->target_id = target_id;
        s->kind = 2;
        s->move_cost = move_cost;
        s->target_x = best_x;
        s->target_y = best_y;
        s->owner = owner;
        s->label = PSO_AI_LABEL_ATTACK;
        return;
    }
    s->action_type = 4;
    s->actor = owner;
    s->source_field = source_field;
    s->source_instance = source_instance;
    s->target_id = target_id;
    s->kind = 3;
    s->move_cost = action_cost;
    s->owner = owner;
    s->target_n = target_n < PSO_AI_STEP_MAX_IDS ? target_n : PSO_AI_STEP_MAX_IDS;
    for (i = 0; i < s->target_n; i++) s->target_ids[i] = target_ids[i];
    s->combo_n = combo_n < PSO_AI_STEP_MAX_IDS ? combo_n : PSO_AI_STEP_MAX_IDS;
    for (i = 0; i < s->combo_n; i++) s->combo_ids[i] = combo_ids[i];
    s->best_slot = best_slot;
    s->in_place_flag = 1;
}

/* PSO3_AI_PlanGuardArkz (0x8025D3BC). */
static inline void pso_ai_build_guard_step(PsoAiPlanStep* s, int owner, int source_field,
                                           int source_instance, int target_id, int x, int y,
                                           int move_cost) {
    pso_ai_step_init(s);
    s->action_type = 3;
    s->actor = owner;
    s->source_field = source_field;
    s->source_instance = source_instance;
    s->target_id = target_id;
    s->kind = 4;
    s->move_cost = move_cost;
    s->target_x = x;
    s->target_y = y;
    s->owner = owner;
    s->label = PSO_AI_LABEL_GUARD;
}

/* PSO3_AI_EnumerateAttackCombos (0x8025D0B8): walk the 5 faction recipes and
 * emit a combo for every fully-matched recipe. `rec_count[wv]`/`rec_ids[wv]` are
 * the recipe table keyed by the weight VALUE `w[base+i]` (count 0 = no recipe);
 * candidate arrays are parallel; `deck_type[id]` is `record+0x44`; the mocks are
 * recipe_satisfied (always true), action_cost/sum_stat (sums), cond_special (0)
 * and record_second (`cand_rec_second`). Returns the combo count. */
static inline int pso_ai_enumerate_attack_combos(
        int faction, int base_id,
        const int* cand_deck_id, const int* cand_cost, const int* cand_stat,
        const int* cand_flags, const int* cand_rec_second, int ncand,
        int budget, int guard, const int* w,
        const int* rec_count, const int rec_ids[11][7], const int* deck_type,
        int out_cards[5][6], int* out_n, int* out_cost, int* out_stat, int* out_flags,
        int* out_special, int* out_tag, int out_cap) {
    int ncombos = 0, base, i, slot, ci, k;
    if (guard < 1) { *out_n = 0; return 0; }
    base = faction == 0 ? 0x74 : 0x7b;
    for (i = 0; i < 5; i++) {
        int wv = w[base + i];
        int count = rec_count[wv];
        int ids[7], used[64], cards[6], ncards = 0, cost = 0, flags = 0;
        if (count <= 0) continue;                      /* recipe None */
        for (k = 0; k < count && k < 7; k++) ids[k] = rec_ids[wv][k];
        if (deck_type[ids[0]] != 4) {                  /* drop the base action card */
            for (k = 1; k < count; k++) ids[k - 1] = ids[k];
            count -= 1;
        }
        if (count < 0 || count > 6 || count > ncand) continue;
        for (ci = 0; ci < ncand; ci++) used[ci] = 0;
        for (slot = 0; slot < count; slot++)
            for (ci = 0; ci < ncand; ci++)
                if (!used[ci] && cand_deck_id[ci] == ids[slot]) {
                    used[ci] = 1; cards[ncards++] = ci;
                }
        if (ncards != count) continue;
        for (k = 0; k < ncards; k++) cost += cand_cost[cards[k]];
        if (cost > budget) continue;
        for (k = 0; k < ncards; k++) flags |= cand_flags[cards[k]];
        if (ncombos >= out_cap) break;
        for (k = 0; k < ncards && k < 6; k++) out_cards[ncombos][k] = cards[k];
        for (k = ncards; k < 6; k++) out_cards[ncombos][k] = -1;
        out_cost[ncombos] = cost;
        { int ss = 0; for (k = 0; k < ncards; k++) ss += cand_stat[cards[k]];
          out_stat[ncombos] = ss; }
        out_flags[ncombos] = flags;
        out_special[ncombos] = 0;
        out_tag[ncombos] = 0x19;
        ncombos++;
    }
    *out_n = ncombos;
    return ncombos;
}

/* --- PSO3_AiPlan_EnumerateActionCombos (0x80269934) ----------------------- */

/* The 0x4C action-combo record. */
typedef struct {
    int cards[PSO_AI_COMBO_SLOTS];   /* +0x00 */
    int stats[PSO_AI_COMBO_SLOTS];   /* +0x18 cumulative */
    int sum_stat;                    /* +0x30 */
    int count;                       /* +0x34 */
    int action_cost;                 /* +0x38 */
    int flags;                       /* +0x3C */
    int special;                     /* +0x40 */
    int valid;                       /* +0x44 */
    int tag;                         /* +0x48 */
} PsoAiCombo;

/* PSO3_Object_InitFields18: a blank combo record. */
static inline void pso_ai_make_combo(PsoAiCombo* c) {
    int i;
    for (i = 0; i < PSO_AI_COMBO_SLOTS; i++) { c->cards[i] = -1; c->stats[i] = 0; }
    c->sum_stat = c->count = c->action_cost = c->flags = c->special = 0;
    c->valid = 0;
    c->tag = 0;
}

/* PSO3_Struct4c_Copy (0x80269F20): copy a combo record (whole-record here). */
static inline void pso_ai_copy_combo(PsoAiCombo* dst, const PsoAiCombo* src) {
    *dst = *src;
}

typedef struct {
    void* user;
    int (*card_id)(void* u, int card);
    int (*slot_id)(void* u, int card);
    int (*record_species)(void* u, int cid);
    int (*card_flags)(void* u, int card);
    int (*in_special_list)(void* u, int cid);
    int (*share_ability)(void* u, int a, int b);
    int (*action_cost)(void* u, const int* ids, int n);
    int (*sum_stat)(void* u, const int* ids, int n);
    int (*cond_special)(void* u, const int* ids, int n);
} PsoAiComboCtx;

/* The depth-limited recursive action-combo builder. `out`/`*out_n` accumulate
 * copies; `combo`/`bitmask` are the recursion state. Returns *out_n. */
static inline int pso_ai_enumerate_action_combos(
        int base_card, const int* candidates, int ncand, int budget, int max_size,
        PsoAiCombo* out, int* out_n, int capacity, PsoAiCombo* combo, unsigned bitmask,
        PsoAiComboCtx* cx) {
    int count = combo->count, mask = 1, i;
    int last;
    if (combo->valid != 0 && count > 0 && *out_n < capacity) {
        pso_ai_copy_combo(&out[*out_n], combo);
        *out_n = *out_n + 1;
    }
    if (count >= max_size || *out_n >= capacity || combo->action_cost >= budget)
        return *out_n;
    last = count == 0 ? base_card : combo->cards[count - 1];
    for (i = 0; i < ncand; i++) {
        int card = candidates[i];
        int cid, is_special, ids[8], k, cost;
        if (bitmask & (unsigned)mask) { mask <<= 1; continue; }
        cid = cx->card_id(cx->user, card);
        is_special = cx->in_special_list(cx->user, cid);
        for (k = 0; k < count; k++) ids[k] = cx->slot_id(cx->user, combo->cards[k]);
        ids[count] = cx->slot_id(cx->user, card);
        cost = cx->action_cost(cx->user, ids, count + 1);
        if (cost <= budget && cx->share_ability(cx->user, last, card)) {
            int special = cx->cond_special(cx->user, ids, count + 1);
            int stat = cx->sum_stat(cx->user, ids, count + 1);
            int sac = combo->action_cost, sss = combo->sum_stat, sfl = combo->flags;
            int ssp = combo->special, svd = combo->valid, stg = combo->tag;
            int s = cx->record_species(cx->user, cid), a = 0x22 - s;
            combo->action_cost = cost;
            combo->sum_stat = stat;
            combo->flags |= cx->card_flags(cx->user, card);
            combo->special = special;
            combo->valid = (a - ((a == 0 ? 1 : 0) + (0x21 - s))) & 0xFF;
            if (combo->tag == 0 && is_special) combo->tag = 1;
            combo->cards[count] = card;
            combo->stats[count] = stat;
            combo->count = count + 1;
            pso_ai_enumerate_action_combos(base_card, candidates, ncand, budget, max_size,
                                           out, out_n, capacity, combo,
                                           bitmask | (unsigned)mask, cx);
            combo->action_cost = sac; combo->sum_stat = sss; combo->flags = sfl;
            combo->special = ssp; combo->valid = svd; combo->tag = stg;
            combo->count = count;
            combo->cards[count] = -1;
            if (*out_n >= capacity) return *out_n;
        }
        mask <<= 1;
    }
    return *out_n;
}

/* --- sim target-entry helpers + the 0x4C combo record --------------------- */

#define PSO_AI_SIM_ENTRIES 4
#define PSO_AI_SIM_IDS     40

/* PSO3_AI_ScanSimEntries (0x80259EF0) + PSO3_List_ContainsShort7 (0x80259FAC):
 * any entry whose id list contains card_id. `counts` gives each list's length. */
static inline int pso_ai_sim_scan_entries(const int entries[PSO_AI_SIM_ENTRIES][PSO_AI_SIM_IDS],
                                          const int* counts, int nentries, int card_id) {
    int e, k;
    for (e = 0; e < nentries; e++)
        for (k = 0; k < counts[e]; k++)
            if (entries[e][k] == card_id) return 1;
    return 0;
}

/* PSO3_AI_AppendSimValues (0x80259FE8): append while the count is <= 0x23 (cap
 * 0x24 = 36). Returns 0 when the cap is hit before finishing, else 1. */
static inline int pso_ai_sim_append_values(int* ids, int* count, const int* add, int add_n) {
    int i;
    for (i = 0; i < add_n; i++) {
        if (*count > 0x23) return 0;
        ids[*count] = add[i];
        *count = *count + 1;
    }
    return 1;
}

/* PSO3_AI_Sim_ResetFour (0x80259F5C): clear 4 target entries. */
static inline void pso_ai_sim_reset_entries(int entries[PSO_AI_SIM_ENTRIES][PSO_AI_SIM_IDS],
                                            int* counts, int nentries) {
    int i;
    for (i = 0; i < 4; i++) if (i < nentries) counts[i] = 0;
    (void)entries;
}

/* --- the plan state machine (PSO3_AI_PlanStateMachine 0x8027066C) ---------- */

typedef struct {
    int commit;                      /* +0x72C */
    int cand_index;                  /* +0x728 */
    int cand_count;                  /* +0x2D8 */
    int step_count;                  /* +0x720 */
    int faction;                     /* +0x20 */
    int sc_present;                  /* the actor sim block +8 >= 1 */
    int phase;                       /* +0x724 (the driver's phase) */
    PsoAiPlanStep* steps;            /* the working plan-step array */
    int* candidates;                 /* the candidate array */
    void* user;
    void (*apply_step)(void* u, const PsoAiPlanStep* step);
    void (*refresh)(void* u);
    void (*append_step)(void* u, const PsoAiPlanStep* step);
    void (*repeat_penalty)(void* u);
    void (*reset_state)(void* u);
    void (*reset_state_alt)(void* u);
    int (*plan_step_a)(void* u, PsoAiPlanStep* step);
    int (*plan_step_b)(void* u, PsoAiPlanStep* step, int cand);
    int (*begin)(void* u);
} PsoAiPlanState;

/* One tick. Returns 1 when the plan is finished, else 0. */
static inline int pso_ai_plan_state_machine(PsoAiPlanState* st) {
    if (st->commit == 1) {
        PsoAiPlanStep* step;
        st->cand_index = st->cand_index + 1;
        step = &st->steps[st->step_count];
        if (step->action_type != 6) {
            st->apply_step(st->user, step);
            st->refresh(st->user);
            st->step_count = st->step_count + 1;
            st->append_step(st->user, step);
            st->repeat_penalty(st->user);
            st->cand_index = 0;
        }
        if (st->faction == 0) st->reset_state(st->user);
        else if (st->faction == 1) st->reset_state_alt(st->user);
        st->commit = 0;
        return 0;
    }
    if (st->commit == 0) {
        if (st->cand_count <= st->cand_index || !st->sc_present || st->step_count > 5)
            return 1;
        if (st->faction == 0) {
            if (st->plan_step_a(st->user, &st->steps[st->step_count])) st->commit = 1;
        } else if (st->faction == 1) {
            if (st->plan_step_b(st->user, &st->steps[st->step_count],
                                st->candidates[st->cand_index])) st->commit = 1;
        } else {
            return 1;
        }
    }
    return 0;
}

/* PSO3_AI_PlanDriver (0x80270860): the outer driver on phase 0/1/2. */
static inline int pso_ai_plan_driver(PsoAiPlanState* st, int event) {
    if (event == 0) { st->phase = 0; return 0; }
    if (st->phase == 1) {
        if (pso_ai_plan_state_machine(st)) { st->phase = 2; return 1; }
    } else if (st->phase == 0) {
        if (st->begin(st->user)) st->phase = 1;
    }
    return 0;
}

#endif /* PSO_AI_PLAN_H */
