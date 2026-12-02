/* pso_model.h - readable core: the unified live-card / battle model.
 *
 * The readable core grew two complementary views of the same battle:
 *   - pso_target.h's PsoTcard/PsoTbattle (identity, board, spacing, targeting)
 *   - pso_effect_apply.h's PsoFxCard/PsoFxBattle (hp/ap/tp, power, effects)
 *
 * Step (a) of the readable-core plan is one live-card model that can drive a
 * whole headless battle turn. PsoModelBattle below is that model: it is the
 * union of both views. It stays additive - nothing in the verified modules is
 * changed - and the two materializers rebuild each verified view from it so the
 * existing (cross-checked) resolvers and effect dispatcher run on unified state.
 *
 *   pso_model_to_targets()  -> PsoTbattle   (for pso_target.h / pso_range.h)
 *   pso_model_to_fx()       -> PsoFxBattle  (for pso_effect_apply.h)
 */
#ifndef PSO_MODEL_H
#define PSO_MODEL_H

#include "pso_target.h"
#include "pso_effect_apply.h"
#include "pso_attack_resolve.h"

#define PSO_MODEL_MAX_CARDS   PSO_T_MAX_CARDS
#define PSO_MODEL_MAX_RECORDS PSO_T_MAX_RECORDS
#define PSO_MODEL_BOARD_SLOTS PSO_T_BOARD_SLOTS
#define PSO_MODEL_MAX_ASSIST  PSO_T_MAX_ASSIST

/* One live card: targeting side (PsoTcard) + effect side (PsoFxCard). Status
 * slots are stored once, in the richer PsoFxStatus form; the targeting code
 * reads their opcode via pso_model_status_code(). */
typedef struct {
    /* --- identity / board --- */
    int owner;
    int slot;                        /* 0 = SC, 1..8 = board */
    int instance_id;
    int card_id;                     /* record id */
    int type, species, cost;
    int x, y, facing;
    unsigned flags;                  /* card+0x50 */
    int pass_through;
    unsigned range_sel;              /* own record selector (bits 8-11 of +0x80) */
    unsigned range_grid[6];          /* own record inline grid rows (+0x70) */

    /* --- effect / combat state --- */
    int guard_flags;
    int atk_flags;                   /* card+0x80 (see PsoFxCard) */
    int cur_hp, max_hp;
    int cur_ap, cur_tp;
    int base_ap, base_tp;
    int ap_bonus, tp_bonus;
    int ap_total, tp_total;
    int power;
    int hit_count;
    int attack_mode;
    int multiplier;
    int owner_flag;
    int incoming_power;
    int defence_value, defence_bonus;
    int last_damage;
    int defence_count;
    int linked_count;
    int linked[PSO_FX_MAX_LINKED];
    int rec_opcodes[PSO_FX_MAX_REC_OPCODES];
    int rec_opcode_count;
    PsoFxStatus status[PSO_T_MAX_STATUS];
    int status_count;

    /* --- targeting side, declared targets --- */
    int targets[PSO_T_MAX_TARGETS];
    int target_count;
} PsoModelCard;

typedef struct {
    int valid;
    int team;
    int sc;                          /* card index, PSO_T_NONE = none */
    int board[PSO_MODEL_BOARD_SLOTS];
} PsoModelPlayer;

typedef struct {
    int id;
    unsigned sel;
    unsigned grid[6];
} PsoModelRecord;

typedef struct {
    PsoModelCard cards[PSO_MODEL_MAX_CARDS];
    int card_count;
    PsoModelPlayer players[4];
    PsoModelRecord records[PSO_MODEL_MAX_RECORDS];
    int record_count;
    int assist_codes[4][PSO_MODEL_MAX_ASSIST];
    int assist_count[4];
    int team_shield[2];
    int pool1[4], pool2[4];
    int hand_count[4];
    int team_loss_count[2];
    int stats_damage[2], stats_kills[2];
    int (*target_filter)(void* user, int source, int subject, int target,
                         const PsoTplan* plan);
    void* filter_user;
    int (*source_suppressed)(void* u, const PsoFxStatus* slot, int target);
    void* ss_user;
} PsoModelBattle;

/* status opcode for the targeting-side view (pso_target.h reads codes) */
static inline int pso_model_status_code(const PsoModelCard* c, int i) {
    return (i >= 0 && i < c->status_count) ? c->status[i].opcode : PSO_T_NONE;
}

static inline PsoModelCard* pso_model_card(PsoModelBattle* m, int idx) {
    return (idx >= 0 && idx < m->card_count) ? &m->cards[idx] : 0;
}

/* find a card by instance id ((owner<<8)|slot), as pso_t_instance builds it */
static inline PsoModelCard* pso_model_find(PsoModelBattle* m, int instance_id) {
    int i;
    for (i = 0; i < m->card_count; i++)
        if (m->cards[i].instance_id == instance_id) return &m->cards[i];
    return 0;
}

/* Rebuild the pso_target.h view (targeting/range) from the unified model. */
static inline void pso_model_to_targets(const PsoModelBattle* m, PsoTbattle* t) {
    int i, j, p;
    memset(t, 0, sizeof(*t));
    t->card_count = m->card_count;
    for (i = 0; i < m->card_count && i < PSO_T_MAX_CARDS; i++) {
        const PsoModelCard* s = &m->cards[i];
        PsoTcard* d = &t->cards[i];
        d->owner = s->owner; d->slot = s->slot; d->card_id = s->card_id;
        d->type = s->type; d->species = s->species; d->cost = s->cost;
        d->cur_hp = s->cur_hp; d->max_hp = s->max_hp;
        d->x = s->x; d->y = s->y; d->facing = s->facing;
        d->flags = s->flags; d->pass_through = s->pass_through;
        d->last_damage = s->last_damage;
        d->range_sel = s->range_sel;
        for (j = 0; j < 6; j++) d->range_grid[j] = s->range_grid[j];
        d->status_count = s->status_count < PSO_T_MAX_STATUS ? s->status_count : PSO_T_MAX_STATUS;
        for (j = 0; j < d->status_count; j++) d->status[j] = s->status[j].opcode;
    }
    for (p = 0; p < 4; p++) {
        t->players[p].valid = m->players[p].valid;
        t->players[p].team = m->players[p].team;
        t->players[p].sc = m->players[p].sc;
        for (j = 0; j < PSO_T_BOARD_SLOTS; j++) t->players[p].board[j] = m->players[p].board[j];
    }
    t->record_count = m->record_count;
    for (i = 0; i < m->record_count && i < PSO_T_MAX_RECORDS; i++) {
        t->records[i].id = m->records[i].id;
        t->records[i].sel = m->records[i].sel;
        for (j = 0; j < 6; j++) t->records[i].grid[j] = m->records[i].grid[j];
    }
    for (p = 0; p < 4; p++) {
        t->assist_count[p] = m->assist_count[p];
        for (j = 0; j < m->assist_count[p] && j < PSO_T_MAX_ASSIST; j++)
            t->assist_codes[p][j] = m->assist_codes[p][j];
    }
    t->target_filter = m->target_filter;
    t->filter_user = m->filter_user;
}

/* Rebuild the pso_effect_apply.h view (combat/effects) from the unified model.
 * PsoFxBattle holds at most PSO_FX_MAX_CARDS cards, so callers materialize only
 * the slice a single attack touches (attacker + targets + linked). */
static inline void pso_model_to_fx(const PsoModelBattle* m, PsoFxBattle* f) {
    int i, j, p;
    int n = m->card_count > PSO_FX_MAX_CARDS ? PSO_FX_MAX_CARDS : m->card_count;
    memset(f, 0, sizeof(*f));
    f->card_count = n;
    for (i = 0; i < n; i++) {
        const PsoModelCard* s = &m->cards[i];
        PsoFxCard* d = &f->cards[i];
        d->owner = s->owner; d->slot = s->slot; d->instance_id = s->instance_id;
        d->card_id = s->card_id; d->type = s->type; d->species = s->species;
        d->cost = s->cost; d->flags = s->flags; d->guard_flags = s->guard_flags;
        d->atk_flags = s->atk_flags;
        d->cur_hp = s->cur_hp; d->max_hp = s->max_hp;
        d->cur_ap = s->cur_ap; d->cur_tp = s->cur_tp;
        d->base_ap = s->base_ap; d->base_tp = s->base_tp;
        d->ap_bonus = s->ap_bonus; d->tp_bonus = s->tp_bonus;
        d->ap_total = s->ap_total; d->tp_total = s->tp_total;
        d->power = s->power; d->hit_count = s->hit_count;
        d->attack_mode = s->attack_mode; d->multiplier = s->multiplier;
        d->owner_flag = s->owner_flag;
        d->x = s->x; d->y = s->y;
        d->incoming_power = s->incoming_power;
        d->defence_value = s->defence_value; d->defence_bonus = s->defence_bonus;
        d->last_damage = s->last_damage; d->defence_count = s->defence_count;
        d->linked_count = s->linked_count < PSO_FX_MAX_LINKED ? s->linked_count : PSO_FX_MAX_LINKED;
        for (j = 0; j < d->linked_count; j++) d->linked[j] = s->linked[j];
        d->rec_opcode_count = s->rec_opcode_count < PSO_FX_MAX_REC_OPCODES
                            ? s->rec_opcode_count : PSO_FX_MAX_REC_OPCODES;
        for (j = 0; j < d->rec_opcode_count; j++) d->rec_opcodes[j] = s->rec_opcodes[j];
        d->status_count = s->status_count < PSO_FX_MAX_STATUS ? s->status_count : PSO_FX_MAX_STATUS;
        for (j = 0; j < d->status_count; j++) d->status[j] = s->status[j];
        d->target_count = s->target_count < PSO_FX_MAX_TARGETS ? s->target_count : PSO_FX_MAX_TARGETS;
        for (j = 0; j < d->target_count; j++) d->targets[j] = s->targets[j];
    }
    for (p = 0; p < 4; p++) {
        f->team[p] = m->players[p].team;
        f->player_valid[p] = m->players[p].valid;
        f->sc[p] = m->players[p].sc;
        for (j = 0; j < 8; j++) f->board[p][j] = m->players[p].board[j];
    }
    f->team_shield[0] = m->team_shield[0]; f->team_shield[1] = m->team_shield[1];
    for (p = 0; p < 4; p++) {
        f->pool1[p] = m->pool1[p]; f->pool2[p] = m->pool2[p];
        f->hand_count[p] = m->hand_count[p];
        f->assist_count[p] = m->assist_count[p];
        for (j = 0; j < m->assist_count[p] && j < PSO_FX_MAX_ASSIST; j++)
            f->assist_codes[p][j] = m->assist_codes[p][j];
    }
    f->team_loss_count[0] = m->team_loss_count[0];
    f->team_loss_count[1] = m->team_loss_count[1];
    f->stats_damage[0] = m->stats_damage[0]; f->stats_damage[1] = m->stats_damage[1];
    f->stats_kills[0] = m->stats_kills[0]; f->stats_kills[1] = m->stats_kills[1];
    f->source_suppressed = m->source_suppressed;
    f->ss_user = m->ss_user;
}

/* Write the mutable results of a PsoFxBattle back into the unified model after
 * the effect dispatcher / attack resolution has run on the materialized view
 * (the fx->model half of a turn). Only the first min(card_count) cards and the
 * covered players are written. */
static inline void pso_model_from_fx(PsoModelBattle* m, const PsoFxBattle* f) {
    int i, j, p;
    int n = m->card_count < f->card_count ? m->card_count : f->card_count;
    for (i = 0; i < n; i++) {
        const PsoFxCard* s = &f->cards[i];
        PsoModelCard* d = &m->cards[i];
        d->guard_flags = s->guard_flags;
        d->atk_flags = s->atk_flags;
        d->cur_hp = s->cur_hp; d->max_hp = s->max_hp;
        d->cur_ap = s->cur_ap; d->cur_tp = s->cur_tp;
        d->base_ap = s->base_ap; d->base_tp = s->base_tp;
        d->ap_bonus = s->ap_bonus; d->tp_bonus = s->tp_bonus;
        d->ap_total = s->ap_total; d->tp_total = s->tp_total;
        d->power = s->power; d->hit_count = s->hit_count;
        d->attack_mode = s->attack_mode; d->multiplier = s->multiplier;
        d->owner_flag = s->owner_flag;
        d->x = s->x; d->y = s->y;
        d->incoming_power = s->incoming_power;
        d->defence_value = s->defence_value; d->defence_bonus = s->defence_bonus;
        d->last_damage = s->last_damage; d->defence_count = s->defence_count;
        d->linked_count = s->linked_count;
        for (j = 0; j < s->linked_count && j < PSO_FX_MAX_LINKED; j++) d->linked[j] = s->linked[j];
        d->status_count = s->status_count < PSO_T_MAX_STATUS ? s->status_count : PSO_T_MAX_STATUS;
        for (j = 0; j < d->status_count; j++) d->status[j] = s->status[j];
    }
    for (p = 0; p < 4; p++) {
        m->players[p].valid = f->player_valid[p];
        m->players[p].team = f->team[p];
        m->players[p].sc = f->sc[p];
        for (j = 0; j < 8 && j < PSO_MODEL_BOARD_SLOTS; j++) m->players[p].board[j] = f->board[p][j];
    }
    m->team_shield[0] = f->team_shield[0]; m->team_shield[1] = f->team_shield[1];
    m->team_loss_count[0] = f->team_loss_count[0];
    m->team_loss_count[1] = f->team_loss_count[1];
    m->stats_damage[0] = f->stats_damage[0]; m->stats_damage[1] = f->stats_damage[1];
    m->stats_kills[0] = f->stats_kills[0]; m->stats_kills[1] = f->stats_kills[1];
}

/* Resolve the cards a `range_id` pattern around `subject` reaches, using the
 * verified targeting resolver on a materialized PsoTbattle. `out` receives model
 * card indices (the materializer preserves indices). */
static inline void pso_model_resolve_targets(const PsoModelBattle* m, int subject,
                                             int range_id, int side,
                                             const int* kinds, int kinds_n,
                                             int exclude_type, int exclude_card,
                                             int out[PSO_T_MAX_TARGETS], int* n) {
    PsoTbattle t;
    *n = 0;
    pso_model_to_targets(m, &t);
    pso_t_range_query(&t, subject, range_id, side, kinds, kinds_n,
                      exclude_type, exclude_card, out, n);
}

/* Resolve ability targets with the full 49-mode resolver
 * (PSO3_CardAbility_ResolveTargets) on a materialized PsoTbattle. `out` receives
 * model card indices. Returns the target count. */
static inline int pso_model_resolve(PsoModelBattle* m, int source, int subject_handle,
                                    int target_handle, const PsoTplan* plan,
                                    int mode, int filter_flag,
                                    int out[PSO_T_MAX_TARGETS]) {
    PsoTbattle t;
    pso_model_to_targets(m, &t);
    return pso_resolve_targets(&t, source, subject_handle, target_handle, plan, mode,
                               filter_flag, out);
}

/* Resolve one attack through the unified model: materialize the fx view, run the
 * verified attack resolver (interception -> modifiers -> HP), then write the
 * results back. Returns the hit count; *target_io is updated to any interceptor. */
static inline int pso_model_attack(PsoModelBattle* m, int attacker, int* target_io,
                                   int defense, int die1, int die2, int hits,
                                   int power, int reduction, int shields[2],
                                   PsoHitResult* log, int log_cap) {
    PsoFxBattle f;
    int n;
    pso_model_to_fx(m, &f);
    n = pso_simulate_attack(&f, attacker, target_io, defense, die1, die2, hits,
                            power, reduction, shields, log, log_cap);
    pso_model_from_fx(m, &f);
    return n;
}

/* Flush the pending incoming-power channel for every card, through the verified
 * pso_flush_incoming_power, and write the results back to the model. */
static inline int pso_model_flush(PsoModelBattle* m, int source, int shields[2],
                                  int out_cards[], int out_damage[],
                                  int out_destroyed[]) {
    PsoFxBattle f;
    int n;
    pso_model_to_fx(m, &f);
    n = pso_flush_incoming_power(&f, source, shields, out_cards, out_damage, out_destroyed);
    pso_model_from_fx(m, &f);
    return n;
}

/* Apply one ability effect to a target through the verified 96-opcode dispatcher
 * (materialize -> pso_fx_apply -> write-back). Returns 1 = acted / 0 = no-op. */
static inline int pso_model_apply_effect(PsoModelBattle* m, int target,
                                         PsoFxStatus* slot, int mag1, int mag2,
                                         int opcode, int phase_mask, int source) {
    PsoFxBattle f;
    int r;
    pso_model_to_fx(m, &f);
    r = pso_fx_apply(&f, slot, target, mag1, mag2, opcode, phase_mask, source);
    pso_model_from_fx(m, &f);
    return r;
}

#endif /* PSO_MODEL_H */
