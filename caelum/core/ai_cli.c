/* ai_cli.c - cross-check CLI for pso_ai.h (the pure AI-planner helpers).
 *
 * Reads tagged scenario lines (see tools/aicross.py) and prints the result of
 * the corresponding pso_ai helper. Not part of the game runtime.
 *
 *   B f g h
 *   M cap mv
 *   N step_id weight n (id kind)...
 *   S own_pos n (sq threat cost)...
 *   G n (sq inreach ecost ocost)...
 *   A tx ty rand_ok n (field1 x y)...
 *   P self param c37 c3e c46
 *   H hp_gt9 self active opt area_gt1 ctx2 nsteps step_id (id kind)...
 *   K hp_gt9 self active opt area_pos ctx2 ctx8 nsteps step_id (id kind)...
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pso_ai.h"
#include "pso_ai_plan.h"

typedef struct {
    int a_step_type, a_ret, b_ret, begin_ret;
    int begin_c, apply_c, refresh_c, append_c, repeat_c, reset_c, reset_alt_c;
} MockUser;

static void mock_apply(void* u, const PsoAiPlanStep* s) { (void)s; ((MockUser*)u)->apply_c++; }
static void mock_refresh(void* u) { ((MockUser*)u)->refresh_c++; }
static void mock_append(void* u, const PsoAiPlanStep* s) { (void)s; ((MockUser*)u)->append_c++; }
static void mock_repeat(void* u) { ((MockUser*)u)->repeat_c++; }
static void mock_reset(void* u) { ((MockUser*)u)->reset_c++; }
static void mock_reset_alt(void* u) { ((MockUser*)u)->reset_alt_c++; }
static int mock_begin(void* u) { ((MockUser*)u)->begin_c++; return ((MockUser*)u)->begin_ret; }
static int mock_plan_a(void* u, PsoAiPlanStep* s) {
    s->action_type = ((MockUser*)u)->a_step_type;
    return ((MockUser*)u)->a_ret;
}
static int mock_plan_b(void* u, PsoAiPlanStep* s, int cand) {
    (void)s; (void)cand; return ((MockUser*)u)->b_ret;
}

static void print_step(const PsoAiPlanStep* s) {
    int i;
    printf("%d %d %d %d %d %d %d %d %d %d %d %d %d %d %d",
           s->action_type, s->actor, s->source_field, s->source_instance, s->target_id,
           s->kind, s->move_cost, s->owner, s->is_assist, s->target_x, s->target_y,
           s->best_slot, s->in_place_flag, s->label, s->target_n);
    for (i = 0; i < s->target_n; i++) printf(" %d", s->target_ids[i]);
    printf(" %d", s->combo_n);
    for (i = 0; i < s->combo_n; i++) printf(" %d", s->combo_ids[i]);
    printf("\n");
}

static char tk[256][24];

static int toks(const char* s) {
    int n = 0; const char* p = s;
    while (*p && n < 256) {
        int i = 0;
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
        if (!*p) break;
        while (*p && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n' && i < 23) tk[n][i++] = *p++;
        tk[n][i] = 0; n++;
    }
    return n;
}

static const int REC_COUNT[11] = {1, 2, 2, 1, 1, 3, 1, 2, 1, 1, 2};
static const int REC_IDS[11][7] = {
    {0x13, 0, 0, 0, 0, 0, 0}, {0x10, 0x11, 0, 0, 0, 0, 0},
    {0x10, 0x13, 0, 0, 0, 0, 0}, {0x15, 0, 0, 0, 0, 0, 0},
    {0x12, 0, 0, 0, 0, 0, 0}, {0x10, 0x11, 0x12, 0, 0, 0, 0},
    {0x14, 0, 0, 0, 0, 0, 0}, {0x11, 0x12, 0, 0, 0, 0, 0},
    {0x10, 0, 0, 0, 0, 0, 0}, {0x11, 0, 0, 0, 0, 0, 0},
    {0x12, 0x13, 0, 0, 0, 0, 0}
};
static const int DECK_TYPE[0x20] = {
    [0x10] = 4, [0x11] = 2, [0x12] = 2, [0x13] = 2, [0x14] = 2, [0x15] = 2, [0x16] = 4
};

static int m_card_id(void* u, int c) { (void)u; return c + 6; }
static int m_slot_id(void* u, int c) { (void)u; return c + 8; }
static int m_species(void* u, int cid) { (void)u; return cid; }
static int m_flags(void* u, int c) { (void)u; return 1 << (c % 3); }
static int m_special(void* u, int cid) { (void)u; return (cid % 2) == 0; }
static int m_share(void* u, int a, int b) { (void)u; (void)a; (void)b; return 1; }
static int m_acost(void* u, const int* ids, int n) {
    int i, s = 0; (void)u;
    for (i = 0; i < n; i++) s += 1 + (ids[i] % 3);
    return s;
}
static int m_sstat(void* u, const int* ids, int n) {
    int i, s = 0; (void)u;
    for (i = 0; i < n; i++) s += ids[i] % 5;
    return s;
}
static int m_cspecial(void* u, const int* ids, int n) { (void)u; (void)ids; (void)n; return 0; }

int main(void) {
    char line[8192];
    int W[256], i;
    for (i = 0; i < 256; i++) W[i] = (i * 7 + 3) % 11;
    while (fgets(line, sizeof(line), stdin)) {
        int n = toks(line);
        if (n == 0) continue;
        if (tk[0][0] == 'B') {
            printf("%d\n", pso_ai_behaviour_flag(atoi(tk[1]), atoi(tk[2]), atoi(tk[3])));
        } else if (tk[0][0] == 'f') {
            int base_card = atoi(tk[1]), max_size = atoi(tk[2]), capacity = atoi(tk[3]);
            int budget = atoi(tk[4]), ncand = atoi(tk[5]);
            int candidates[16], i2, j;
            PsoAiCombo out[16], combo;
            PsoAiComboCtx cx;
            int out_n = 0;
            for (i2 = 0; i2 < ncand; i2++) candidates[i2] = atoi(tk[6 + i2]);
            pso_ai_make_combo(&combo);
            cx.user = 0;
            cx.card_id = m_card_id; cx.slot_id = m_slot_id; cx.record_species = m_species;
            cx.card_flags = m_flags; cx.in_special_list = m_special; cx.share_ability = m_share;
            cx.action_cost = m_acost; cx.sum_stat = m_sstat; cx.cond_special = m_cspecial;
            pso_ai_enumerate_action_combos(base_card, candidates, ncand, budget, max_size,
                                           out, &out_n, capacity, &combo, 0, &cx);
            printf("%d", out_n);
            for (i2 = 0; i2 < out_n; i2++) {
                printf(" | %d %d %d %d %d %d %d", out[i2].count, out[i2].action_cost,
                       out[i2].sum_stat, out[i2].flags, out[i2].special, out[i2].valid,
                       out[i2].tag);
                for (j = 0; j < 6; j++) printf(" %d", out[i2].cards[j]);
                for (j = 0; j < 6; j++) printf(" %d", out[i2].stats[j]);
            }
            printf("\n");
        } else if (tk[0][0] == 'e') {
            int faction = atoi(tk[1]), base_id = atoi(tk[2]), ncand = atoi(tk[3]);
            int cd[64], cc[64], cs[64], cf[64], cr[64];
            int budget, guard, nn, k = 4, i2, oc[5][6], oco[5], ost[5], ofl[5], osp[5], otg[5];
            for (i2 = 0; i2 < ncand; i2++) {
                cd[i2] = atoi(tk[k++]); cc[i2] = atoi(tk[k++]); cs[i2] = atoi(tk[k++]);
                cf[i2] = atoi(tk[k++]); cr[i2] = atoi(tk[k++]);
            }
            budget = atoi(tk[k++]); guard = atoi(tk[k++]);
            pso_ai_enumerate_attack_combos(faction, base_id, cd, cc, cs, cf, cr, ncand,
                                           budget, guard, W, REC_COUNT, REC_IDS, DECK_TYPE,
                                           oc, &nn, oco, ost, ofl, osp, otg, 5);
            printf("%d", nn);
            for (i2 = 0; i2 < nn; i2++) {
                int j, cnt = 0;
                for (j = 0; j < 6; j++) if (oc[i2][j] >= 0) cnt++;
                printf(" | %d %d %d %d %d %d", cnt, oco[i2], ost[i2], ofl[i2], osp[i2], otg[i2]);
                for (j = 0; j < 6; j++) printf(" %d", oc[i2][j]);
            }
            printf("\n");
        } else if (tk[0][0] == 'g') {
            int entries[PSO_AI_SIM_ENTRIES][PSO_AI_SIM_IDS], counts[PSO_AI_SIM_ENTRIES];
            int ne = atoi(tk[2]), k = 3, e, j;
            memset(entries, 0, sizeof(entries));
            memset(counts, 0, sizeof(counts));
            for (e = 0; e < ne; e++) {
                counts[e] = atoi(tk[k++]);
                for (j = 0; j < counts[e]; j++) entries[e][j] = atoi(tk[k++]);
            }
            printf("%d\n", pso_ai_sim_scan_entries(entries, counts, ne, atoi(tk[1])));
        } else if (tk[0][0] == 'h') {
            int ids[PSO_AI_SIM_IDS], add[PSO_AI_SIM_IDS];
            int init = atoi(tk[1]), an = atoi(tk[2]), k = 3, i2, r;
            for (i2 = 0; i2 < an; i2++) add[i2] = atoi(tk[k++]);
            r = pso_ai_sim_append_values(ids, &init, add, an);
            printf("%d %d\n", r, init);
        } else if (tk[0][0] == 'i') {
            int entries[PSO_AI_SIM_ENTRIES][PSO_AI_SIM_IDS], counts[PSO_AI_SIM_ENTRIES];
            int ne = atoi(tk[1]), k = 2, e;
            memset(entries, 0, sizeof(entries));
            memset(counts, 0, sizeof(counts));
            for (e = 0; e < ne; e++) counts[e] = atoi(tk[k++]);
            pso_ai_sim_reset_entries(entries, counts, ne);
            for (e = 0; e < ne; e++) printf(e ? " %d" : "%d", counts[e]);
            printf("\n");
        } else if (tk[0][0] == 'c') {
            PsoAiCombo c, d;
            int i2;
            memset(&c, 0, sizeof(c));
            c.sum_stat = atoi(tk[1]); c.count = atoi(tk[2]); c.action_cost = atoi(tk[3]);
            c.flags = atoi(tk[4]); c.special = atoi(tk[5]); c.valid = atoi(tk[6]);
            c.tag = atoi(tk[7]);
            for (i2 = 0; i2 < 6; i2++) c.cards[i2] = atoi(tk[8 + i2]);
            for (i2 = 0; i2 < 6; i2++) c.stats[i2] = atoi(tk[14 + i2]);
            pso_ai_copy_combo(&d, &c);
            printf("%d %d %d %d %d %d %d", d.sum_stat, d.count, d.action_cost, d.flags,
                   d.special, d.valid, d.tag);
            for (i2 = 0; i2 < 6; i2++) printf(" %d", d.cards[i2]);
            for (i2 = 0; i2 < 6; i2++) printf(" %d", d.stats[i2]);
            printf("\n");
        } else if (tk[0][0] == 'q') {
            PsoAiPlanState st;
            MockUser mu;
            PsoAiPlanStep steps[8];
            int cands[8], ne, k;
            memset(&st, 0, sizeof(st));
            memset(&mu, 0, sizeof(mu));
            memset(steps, 0, sizeof(steps));
            for (i = 0; i < 8; i++) cands[i] = i;
            ne = atoi(tk[1]);
            st.commit = atoi(tk[2]); st.cand_index = atoi(tk[3]); st.cand_count = atoi(tk[4]);
            st.step_count = atoi(tk[5]); st.faction = atoi(tk[6]);
            st.sc_present = atoi(tk[7]); st.phase = atoi(tk[8]);
            mu.begin_ret = atoi(tk[9]); mu.a_ret = atoi(tk[10]);
            mu.b_ret = atoi(tk[11]); mu.a_step_type = atoi(tk[12]);
            st.steps = steps; st.candidates = cands; st.user = &mu;
            st.apply_step = mock_apply; st.refresh = mock_refresh;
            st.append_step = mock_append; st.repeat_penalty = mock_repeat;
            st.reset_state = mock_reset; st.reset_state_alt = mock_reset_alt;
            st.plan_step_a = mock_plan_a; st.plan_step_b = mock_plan_b; st.begin = mock_begin;
            k = 13;
            for (i = 0; i < ne; i++) pso_ai_plan_driver(&st, atoi(tk[k++]));
            printf("%d %d %d %d %d", st.phase, st.commit, st.cand_index, st.cand_count,
                   st.step_count);
            printf(" %d %d %d %d %d %d %d\n", mu.begin_c, mu.apply_c, mu.refresh_c,
                   mu.append_c, mu.repeat_c, mu.reset_c, mu.reset_alt_c);
        } else if (tk[0][0] == 'j') {
            PsoAiPlanStep s;
            pso_ai_build_set_card_step(&s, atoi(tk[1]), atoi(tk[2]), atoi(tk[3]),
                                       atoi(tk[4]), atoi(tk[5]), atoi(tk[6]), atoi(tk[7]),
                                       atoi(tk[8]), atoi(tk[9]));
            print_step(&s);
        } else if (tk[0][0] == 'k' || tk[0][0] == 'l' || tk[0][0] == 'n') {
            PsoAiPlanStep s;
            if (tk[0][0] == 'k')
                pso_ai_build_escape_step(&s, atoi(tk[1]), atoi(tk[2]), atoi(tk[3]),
                                         atoi(tk[4]), atoi(tk[5]), atoi(tk[6]), atoi(tk[7]));
            else if (tk[0][0] == 'l')
                pso_ai_build_approach_step(&s, atoi(tk[1]), atoi(tk[2]), atoi(tk[3]),
                                           atoi(tk[4]), atoi(tk[5]), atoi(tk[6]), atoi(tk[7]));
            else
                pso_ai_build_guard_step(&s, atoi(tk[1]), atoi(tk[2]), atoi(tk[3]),
                                        atoi(tk[4]), atoi(tk[5]), atoi(tk[6]), atoi(tk[7]));
            print_step(&s);
        } else if (tk[0][0] == 'm') {
            PsoAiPlanStep s;
            int tids[16], cids[16], nt, nc, k = 11;
            nt = atoi(tk[10]);
            for (i = 0; i < nt; i++) tids[i] = atoi(tk[k++]);
            nc = atoi(tk[k++]);
            for (i = 0; i < nc; i++) cids[i] = atoi(tk[k++]);
            pso_ai_build_attack_step(&s, atoi(tk[1]), atoi(tk[2]), atoi(tk[3]), atoi(tk[4]),
                                     atoi(tk[5]), atoi(tk[6]), atoi(tk[7]), atoi(tk[8]),
                                     atoi(tk[9]), tids, nt, cids, nc, atoi(tk[k]));
            print_step(&s);
        } else if (tk[0][0] == 'M') {
            printf("%d\n", pso_ai_effective_move_range(atoi(tk[1]), atoi(tk[2])));
        } else if (tk[0][0] == 'N') {
            int scores[5] = {0, 0, 0, 0, 0}, ids[64], kinds[64], m, k = 4;
            m = atoi(tk[3]);
            for (i = 0; i < m; i++) { ids[i] = atoi(tk[k]); kinds[i] = atoi(tk[k + 1]); k += 2; }
            pso_ai_apply_continuity(scores, ids, kinds, m, atoi(tk[1]), atoi(tk[2]));
            printf("%d %d %d %d %d\n", scores[0], scores[1], scores[2], scores[3], scores[4]);
        } else if (tk[0][0] == 'S') {
            int reach[64], threat[64], cost[64], m, k = 3;
            m = atoi(tk[2]);
            for (i = 0; i < m; i++) { reach[i] = atoi(tk[k]); threat[i] = atoi(tk[k + 1]); cost[i] = atoi(tk[k + 2]); k += 3; }
            printf("%d\n", pso_ai_choose_escape_square(reach, m, atoi(tk[1]), threat, cost));
        } else if (tk[0][0] == 'G') {
            int lines_[64], reach[64], ec[64], oc[64], m, k = 2, own = 0;
            m = atoi(tk[1]);
            for (i = 0; i < m; i++) { lines_[i] = atoi(tk[k]); reach[i] = atoi(tk[k + 1]); ec[i] = atoi(tk[k + 2]); oc[i] = atoi(tk[k + 3]); k += 4; }
            { int best = pso_ai_choose_guard_square(lines_, m, reach, ec, oc, &own);
              printf("%d %d\n", best, own); }
        } else if (tk[0][0] == 'A') {
            int f1[64], px[64], py[64], m, k = 5;
            m = atoi(tk[4]);
            for (i = 0; i < m; i++) { f1[i] = atoi(tk[k]); px[i] = atoi(tk[k + 1]); py[i] = atoi(tk[k + 2]); k += 3; }
            printf("%d\n", pso_ai_choose_approach_card(f1, px, py, m, atoi(tk[1]), atoi(tk[2]), atoi(tk[3])));
        } else if (tk[0][0] == 'P') {
            printf("%d\n", pso_ai_select_plan_mode(atoi(tk[1]), atoi(tk[2]), atoi(tk[3]),
                                                   atoi(tk[4]), atoi(tk[5])));
        } else if (tk[0][0] == 'H') {
            int ids[64], kinds[64], m, k = 9;
            m = atoi(tk[7]);
            for (i = 0; i < m; i++) { ids[i] = atoi(tk[k]); kinds[i] = atoi(tk[k + 1]); k += 2; }
            printf("%d\n", pso_ai_choose_strategy_37(atoi(tk[1]), atoi(tk[2]), atoi(tk[3]),
                     atoi(tk[4]), atoi(tk[5]), atoi(tk[6]), ids, kinds, m, atoi(tk[8]), W));
        } else if (tk[0][0] == 'K') {
            int ids[64], kinds[64], m, k = 10;
            m = atoi(tk[8]);
            for (i = 0; i < m; i++) { ids[i] = atoi(tk[k]); kinds[i] = atoi(tk[k + 1]); k += 2; }
            printf("%d\n", pso_ai_choose_strategy_3a(atoi(tk[1]), atoi(tk[2]), atoi(tk[3]),
                     atoi(tk[4]), atoi(tk[5]), atoi(tk[6]), atoi(tk[7]), ids, kinds, m,
                     atoi(tk[9]), W));
        } else if (tk[0][0] == 'E') {
            printf("%d\n", pso_ai_plan_executor_for_mode(atoi(tk[1])));
        } else if (tk[0][0] == 'T') {
            printf("%d\n", pso_ai_target_hunter(
                     atoi(tk[1]), atoi(tk[2]), atoi(tk[3]), atoi(tk[4]), atoi(tk[5]),
                     atoi(tk[6]), atoi(tk[7]), atoi(tk[8]), atoi(tk[9]), atoi(tk[10]), W));
        } else if (tk[0][0] == 'F') {
            int ids[64], kinds[64], m, k = 9;
            m = atoi(tk[5]);
            for (i = 0; i < m; i++) { ids[i] = atoi(tk[k]); kinds[i] = atoi(tk[k + 1]); k += 2; }
            printf("%d\n", pso_ai_choose_strategy(atoi(tk[1]), atoi(tk[2]), atoi(tk[3]),
                     atoi(tk[4]), ids, kinds, m, atoi(tk[6]), W, atoi(tk[7]), atoi(tk[8])));
        } else if (tk[0][0] == 'O') {
            int ids[64], kinds[64], m, k = 9;
            m = atoi(tk[5]);
            for (i = 0; i < m; i++) { ids[i] = atoi(tk[k]); kinds[i] = atoi(tk[k + 1]); k += 2; }
            printf("%d\n", pso_ai_choose_strategy_area(atoi(tk[1]), atoi(tk[2]), atoi(tk[3]),
                     atoi(tk[4]), ids, kinds, m, atoi(tk[6]), W, atoi(tk[7]), atoi(tk[8])));
        } else if (tk[0][0] == 'W') {
            printf("%d\n", pso_ai_weight_for_card_entry(atoi(tk[1]), atoi(tk[2]),
                     atoi(tk[3]), atoi(tk[4]), W, atoi(tk[5]) ? 6 : 0));
        } else if (tk[0][0] == 'U') {
            int p[4], o[4];
            for (i = 0; i < 4; i++) p[i] = atoi(tk[1 + i]);
            pso_ai_picker_weights_arkz(p, atoi(tk[5]), atoi(tk[6]), atoi(tk[7]),
                                       atoi(tk[8]), W, o);
            printf("%d %d %d %d\n", o[0], o[1], o[2], o[3]);
        } else if (tk[0][0] == 'V') {
            int p[5], o[5];
            for (i = 0; i < 5; i++) p[i] = atoi(tk[1 + i]);
            pso_ai_picker_weights_hunter(p, atoi(tk[6]), atoi(tk[7]), atoi(tk[8]),
                                         atoi(tk[9]), W, o);
            printf("%d %d %d %d %d\n", o[0], o[1], o[2], o[3], o[4]);
        } else if (tk[0][0] == 'Y') {
            printf("%d\n", pso_ai_self_state_hunter(atoi(tk[1]), atoi(tk[2]), atoi(tk[3]), W));
        } else if (tk[0][0] == 'Z') {
            printf("%d\n", pso_ai_self_state_arkz(atoi(tk[1]), atoi(tk[2]), atoi(tk[3]),
                                                  atoi(tk[4]), atoi(tk[5]), W));
        } else if (tk[0][0] == 'y') {
            int cards[64], kind[64], score[64], ncards, n, k = 12, i2;
            ncards = atoi(tk[11]);
            for (i2 = 0; i2 < ncards * 6; i2++) cards[i2] = atoi(tk[k++]);
            n = pso_ai_score_candidates(atoi(tk[1]), atoi(tk[2]), atoi(tk[3]), atoi(tk[4]),
                    atoi(tk[5]), atoi(tk[6]), atoi(tk[7]), atoi(tk[8]), atoi(tk[9]),
                    atoi(tk[10]), cards, ncards, atoi(tk[k]), W, kind, score, 64);
            printf("%d", n);
            for (i2 = 0; i2 < n; i2++) printf(" | %d %d", kind[i2], score[i2]);
            printf("\n");
        } else if (tk[0][0] == 'z') {
            int cs[64], kind[64], score[64], nc, n, k = 3, i2;
            nc = atoi(tk[2]);
            for (i2 = 0; i2 < nc; i2++) cs[i2] = atoi(tk[k++]);
            n = pso_ai_self_state_candidates(atoi(tk[1]), cs, nc, kind, score, 64);
            printf("%d", n);
            for (i2 = 0; i2 < n; i2++) printf(" | %d %d", kind[i2], score[i2]);
            printf("\n");
        } else if (tk[0][0] == 'x') {
            printf("%d\n", pso_ai_priority_hunter_12_1e(
                     atoi(tk[1]), atoi(tk[2]), atoi(tk[3]), atoi(tk[4]), atoi(tk[5]),
                     atoi(tk[6]), W));
        } else if (tk[0][0] == 'X') {
            printf("%d\n", pso_ai_target_priority_hunter(
                     atoi(tk[1]), atoi(tk[2]), atoi(tk[3]), atoi(tk[4]), atoi(tk[5]),
                     atoi(tk[6]), atoi(tk[7]), atoi(tk[8]), atoi(tk[9]), atoi(tk[10]), W));
        } else if (tk[0][0] == 'R') {
            int ids[64], scores[64], counts[64], pids[64], m, k = 3, j;
            int n = atoi(tk[2]);
            for (i = 0; i < n; i++) {
                ids[i] = atoi(tk[k]); scores[i] = atoi(tk[k + 1]); counts[i] = atoi(tk[k + 2]);
                k += 3;
            }
            m = atoi(tk[k]); k++;
            {
                int pc = 0;
                for (j = 0; j < m; j++) {
                    int pid = atoi(tk[k]), pk = atoi(tk[k + 1]);
                    k += 2;
                    if (pk != 2) pids[pc++] = pid;
                }
                m = pc;
            }
            pso_ai_repeat_penalty(ids, scores, counts, n, pids, m, atoi(tk[1]));
            for (i = 0; i < n; i++) printf(i ? " %d %d %d" : "%d %d %d",
                                           ids[i], scores[i], counts[i]);
            printf("\n");
        }
    }
    return 0;
}
