/* pso_target.h - readable core: the ability TARGET resolver + the battle model
 * its selects need.
 *
 * Faithful C port of PSO3_CardAbility_ResolveTargets (0x8024B608), mirroring
 * tools/rules.py: resolve_targets() and the Battle.Select* helpers. The engine
 * is a 50-entry switch (mode 0 = "no selector" sentinel, modes 1..0x31 real);
 * each case produces a target list from board queries, range masks, the plan
 * descriptor and the previous declared targets.
 *
 * The module also carries the small concrete battle model those queries read -
 * four player sessions, an SC + 8 board slots each, a card array, a record
 * table (for the range-id -> record lookup) and per-player assist codes. This
 * is the readable gameplay surface the port binds to the card table; it is the
 * C counterpart of rules.py's Battle / LiveCard.
 *
 * Range machinery (ported from the same Python reference):
 *   PSO3_Range_ResolveRangeId 0x8024376C / PSO3_Card_ResolveRangeSource
 *   0x80276C9C select WHICH card's pattern is used: the range id is a card id
 *   (0xd9 Gifoie, 0x9c Cross Slay, 0xed Earth Quake), -2 (Heavy Fog, assist
 *   0x1d) hides the range, and assist 0x2e (Simple) forces the card's own
 *   pattern. The pattern is the record's inline 6x5 nibble grid unless the
 *   selector (bits 8-11 of record+0x80) is 1..9, in which case a template from
 *   DOL 0x8047AF80 replaces it (pso_range.h).
 *
 * Model caveats (carried over from rules.py, section 5 of pso_ep3_rules_engine.md):
 *   - `filter_flag` in the engine runs a per-target condition check
 *     (EvalConditionByHandles); rules.py models it with the always-true "n00",
 *     so by default this port keeps every target. An optional target_filter
 *     callback lets a caller apply the real condition.
 *   - the fixed range ids 0xd9/0x9c/0xed and the assist codes 0x1d/0x2e are
 *     modelled; the `plan[+0x58]` gate on the override is not.
 */
#ifndef PSO_TARGET_H
#define PSO_TARGET_H

#include <string.h>
#include "pso_range.h"

#define PSO_T_MAX_CARDS   128
#define PSO_T_MAX_TARGETS  64
#define PSO_T_MAX_STATUS   16
#define PSO_T_MAX_RECORDS  64
#define PSO_T_MAX_ASSIST   16
#define PSO_T_BOARD_SLOTS   8
#define PSO_T_NONE         (-1)

/* Status-effect codes the resolver's selects look for. */
#define PSO_T_STATUS_FEAR  0x1C    /* mode 0x0D / predicate n20 */
#define PSO_T_STATUS_0B    0x0B    /* mode 0x18 / predicate n19 */
#define PSO_T_STATUS_WILD  0x78    /* find_status wildcard */

/* Assist codes that touch range resolution. */
#define PSO_T_ASSIST_HEAVY_FOG 0x1D    /* hides the range (range id -2) */
#define PSO_T_ASSIST_SIMPLE    0x2E    /* forces the card's own pattern */

/* The three fixed range ids the resolver reuses (real action cards). */
#define PSO_T_RANGE_GIFOIE     0xD9
#define PSO_T_RANGE_CROSS_SLAY 0x9C
#define PSO_T_RANGE_EARTHQUAKE 0xED

/* mask is one of these; CELLS carries the 9x9 grid. */
enum { PSO_T_MASK_EMPTY = 0, PSO_T_MASK_CELLS = 1, PSO_T_MASK_WHOLE = 2 };

typedef struct {
    int owner;                       /* player index 0..3 */
    int slot;                        /* 0 = SC, 1..8 = board */
    int card_id;                     /* record id (mode 3/9 range source) */
    int type;                        /* record type 0..3 */
    int species;
    int cost;
    int cur_hp, max_hp;
    int x, y, facing;
    unsigned flags;                  /* card+0x50 */
    int pass_through;
    int last_damage;                 /* card+0x1F2 */
    unsigned range_sel;              /* own record selector (bits 8-11 of +0x80) */
    unsigned range_grid[6];          /* own record inline grid rows (+0x70) */
    int status[PSO_T_MAX_STATUS];    /* status effect codes */
    int status_count;
} PsoTcard;

typedef struct {
    int valid;
    int team;
    int sc;                          /* card index, PSO_T_NONE = none */
    int board[PSO_T_BOARD_SLOTS];    /* card indices, PSO_T_NONE = empty */
} PsoTplayer;

typedef struct {
    int id;
    unsigned sel;
    unsigned grid[6];
} PsoTrecord;

/* The ability's plan descriptor (engine param_5): a referenced card and its
 * declared targets / subject slots. -1 = none. */
typedef struct {
    int handle;                      /* plan card index, PSO_T_NONE = none */
    int targets[PSO_T_MAX_TARGETS];
    int target_count;
    int slots[PSO_T_MAX_TARGETS];    /* instance ids; PSO_T_NONE terminates */
    int slot_count;
} PsoTplan;

typedef struct {
    PsoTcard cards[PSO_T_MAX_CARDS];
    int card_count;
    PsoTplayer players[4];
    PsoTrecord records[PSO_T_MAX_RECORDS];
    int record_count;
    int assist_codes[4][PSO_T_MAX_ASSIST];
    int assist_count[4];
    /* optional per-target condition filter for filter_flag (see header note) */
    int (*target_filter)(void* user, int source, int subject, int target,
                         const PsoTplan* plan);
    void* filter_user;
} PsoTbattle;

/* --- small helpers -------------------------------------------------------- */

static inline int pso_t_instance(const PsoTcard* c) {
    return (c->owner << 8) | c->slot;
}

static inline PsoTcard* pso_t_card(PsoTbattle* b, int idx) {
    return (idx >= 0 && idx < b->card_count) ? &b->cards[idx] : 0;
}

static inline PsoTplayer* pso_t_player(PsoTbattle* b, int idx) {
    return (idx >= 0 && idx < 4) ? &b->players[idx] : 0;
}

static inline int pso_t_team(PsoTbattle* b, int owner) {
    PsoTplayer* p = pso_t_player(b, owner);
    return p ? p->team : -1;
}

static inline int pso_t_has_assist(PsoTbattle* b, int owner, int code) {
    int i;
    for (i = 0; i < b->assist_count[owner]; i++)
        if (b->assist_codes[owner][i] == code) return 1;
    return 0;
}

static inline int pso_t_has_status_mode(const PsoTcard* c, int code) {
    int i;
    for (i = 0; i < c->status_count; i++)
        if (code == PSO_T_NONE || c->status[i] == code ||
            (code == PSO_T_STATUS_WILD)) return 1;
    return 0;
}

static inline void pso_t_add(int out[PSO_T_MAX_TARGETS], int* n, int idx) {
    if (idx == PSO_T_NONE) return;
    if (*n < PSO_T_MAX_TARGETS) out[(*n)++] = idx;
}

static inline int pso_t_contains(const int* arr, int n, int v) {
    int i;
    for (i = 0; i < n; i++) if (arr[i] == v) return 1;
    return 0;
}

/* --- range machinery ------------------------------------------------------ */

/* Expand a row word into 9x9 mask coordinates. rules.py reads the five nibbles
 * high-first: col c = (row >> ((4-c)*4)) & 0xF. (The shipped template words are
 * reversal-symmetric, so pso_range_build_mask's low-first order agrees; inline
 * grids are the only place the order is observable.) */
static inline int pso_t_row_cell(unsigned row, int col) {
    if (col < 0 || col > 4) return 0;
    return (int)((row >> ((4 - col) * 4)) & 0xFu) != 0;
}

/* Resolve which record's pattern applies: returns its rows and selector.
 * Mirrors Battle._range_pattern_raw. Returns 0 when no pattern is available. */
static inline int pso_t_range_pattern(PsoTbattle* b, int owner_idx, int range_id,
                                      unsigned rows[6], unsigned* sel) {
    PsoTcard* o;
    int i;
    if (owner_idx < 0 || owner_idx >= b->card_count) return 0;
    o = &b->cards[owner_idx];
    if (pso_t_has_assist(b, o->owner, PSO_T_ASSIST_HEAVY_FOG)) return 0;
    if (range_id == -2) return 0;
    memcpy(rows, o->range_grid, sizeof(o->range_grid));
    *sel = o->range_sel;
    if (range_id != PSO_T_NONE && range_id != -1) {
        for (i = 0; i < b->record_count; i++) {
            if (b->records[i].id == range_id) {
                memcpy(rows, b->records[i].grid, sizeof(b->records[i].grid));
                *sel = b->records[i].sel;
                break;
            }
        }
    }
    if (pso_t_has_assist(b, o->owner, PSO_T_ASSIST_SIMPLE)) {
        memcpy(rows, o->range_grid, sizeof(o->range_grid));
        *sel = o->range_sel;
    }
    return 1;
}

/* Build the 9x9 in-range mask centred on (cx,cy); owner supplies position,
 * facing, assists and the fallback record. Mirrors Battle.build_range_mask.
 * Returns PSO_T_MASK_EMPTY (no pattern), PSO_T_MASK_WHOLE (whole field) or
 * PSO_T_MASK_CELLS (grid filled). */
static inline int pso_t_build_mask(PsoTbattle* b, int owner_idx, int range_id,
                                   int cx, int cy, unsigned char grid[PSO_RANGE_GRID]) {
    unsigned rows[6], sel = 0, w;
    PsoTcard* o;
    int rr, cc;
    memset(grid, 0, PSO_RANGE_GRID);
    if (!pso_t_range_pattern(b, owner_idx, range_id, rows, &sel)) return PSO_T_MASK_EMPTY;
    o = &b->cards[owner_idx];
    if (sel >= 1u && sel <= PSO_RANGE_TEMPLATE_COUNT) {
        for (rr = 0; rr < 6; rr++) rows[rr] = pso_range_template_row(sel, (unsigned)rr);
    }
    if (rows[0] == PSO_RANGE_WHOLE_FIELD) return PSO_T_MASK_WHOLE;
    for (rr = 0; rr < 6; rr++) {
        w = rows[rr];
        for (cc = 0; cc < 5; cc++) {
            if (pso_t_row_cell(w, cc)) {
                int dx = cc - 2, dy = 4 - rr, t, f;
                for (f = 0; f < (o->facing & 3); f++) { t = dx; dx = -dy; dy = t; }
                {
                    int gx = o->x + dx - cx + 4;
                    int gy = o->y + dy - cy + 4;
                    if (gx >= 0 && gx < 9 && gy >= 0 && gy < 9)
                        grid[gx * 9 + gy] = 1;
                }
            }
        }
    }
    return PSO_T_MASK_CELLS;
}

/* Board cards of `session` whose square is inside the mask (side -1 = any).
 * Mirrors Battle.cards_in_range; only board cards, never the SC. */
static inline void pso_t_cards_in_range(PsoTbattle* b, int session, int mask_kind,
                                        const unsigned char grid[PSO_RANGE_GRID],
                                        int cx, int cy, int owner_idx, int side,
                                        int out[PSO_T_MAX_TARGETS], int* n) {
    PsoTplayer* p = pso_t_player(b, session);
    int i;
    (void)owner_idx;
    if (!p || !p->valid) return;
    for (i = 0; i < PSO_T_BOARD_SLOTS; i++) {
        PsoTcard* c = pso_t_card(b, p->board[i]);
        if (!c) continue;
        if (side != -1 && pso_t_team(b, c->owner) != side) continue;
        if (mask_kind == PSO_T_MASK_WHOLE) { pso_t_add(out, n, p->board[i]); continue; }
        if (mask_kind != PSO_T_MASK_CELLS) continue;
        {
            int gx = c->x - cx + 4, gy = c->y - cy + 4;
            if (gx >= 0 && gx < 9 && gy >= 0 && gy < 9 && grid[gx * 9 + gy])
                pso_t_add(out, n, p->board[i]);
        }
    }
}

/* _range_query: mask from `subject` (owner is subject->owner), then filter by
 * exclude_card / exclude_type / kinds. kinds is a 2-element allow list, or
 * kinds_n = 0 for "any". */
static inline void pso_t_range_query(PsoTbattle* b, int subject_idx, int range_id,
                                     int side, const int* kinds, int kinds_n,
                                     int exclude_type, int exclude_card,
                                     int out[PSO_T_MAX_TARGETS], int* n) {
    unsigned char grid[PSO_RANGE_GRID];
    PsoTcard* s = pso_t_card(b, subject_idx);
    int kind, i, start = *n;
    if (!s) return;
    kind = pso_t_build_mask(b, subject_idx, range_id, s->x, s->y, grid);
    pso_t_cards_in_range(b, s->owner, kind, grid, s->x, s->y, subject_idx,
                         side, out, n);
    for (i = start; i < *n; ) {
        PsoTcard* c = pso_t_card(b, out[i]);
        int drop = 0;
        if (c && exclude_card != PSO_T_NONE && out[i] == exclude_card) drop = 1;
        if (c && exclude_type != PSO_T_NONE && c->type == exclude_type) drop = 1;
        if (c && kinds_n && !pso_t_contains(kinds, kinds_n, c->type)) drop = 1;
        if (drop) { int j; for (j = i; j + 1 < *n; j++) out[j] = out[j + 1]; (*n)--; }
        else i++;
    }
}

/* --- the Select* helpers (exact ports of Battle.Select*) ------------------ */

static inline void pso_t_select_by_species(PsoTbattle* b, int species, int side,
                                           int out[PSO_T_MAX_TARGETS], int* n) {
    int pi;
    for (pi = 0; pi < 4; pi++) {
        PsoTplayer* p = &b->players[pi];
        int i;
        if (!p->valid) continue;
        if (side != -1 && p->team != side) continue;
        if (pso_t_card(b, p->sc) && b->cards[p->sc].species == species)
            pso_t_add(out, n, p->sc);
        for (i = 0; i < PSO_T_BOARD_SLOTS; i++) {
            PsoTcard* c = pso_t_card(b, p->board[i]);
            if (c && c->species == species) pso_t_add(out, n, p->board[i]);
        }
    }
}

static inline void pso_t_select_scs_by_species(PsoTbattle* b, int species,
                                               int out[PSO_T_MAX_TARGETS], int* n) {
    int pi;
    for (pi = 0; pi < 4; pi++) {
        PsoTplayer* p = &b->players[pi];
        PsoTcard* sc = pso_t_card(b, p->sc);
        if (p->valid && sc && sc->species == species) pso_t_add(out, n, p->sc);
    }
}

static inline void pso_t_select_by_hp_range(PsoTbattle* b, int lo, int hi,
                                            int out[PSO_T_MAX_TARGETS], int* n) {
    int pi;
    for (pi = 0; pi < 4; pi++) {
        PsoTplayer* p = &b->players[pi];
        int i;
        if (!p->valid) continue;
        {
            PsoTcard* sc = pso_t_card(b, p->sc);
            if (sc && lo <= sc->cur_hp && sc->cur_hp <= hi) pso_t_add(out, n, p->sc);
        }
        for (i = 0; i < PSO_T_BOARD_SLOTS; i++) {
            PsoTcard* c = pso_t_card(b, p->board[i]);
            if (c && lo <= c->cur_hp && c->cur_hp <= hi) pso_t_add(out, n, p->board[i]);
        }
    }
}

static inline void pso_t_select_by_cost_range(PsoTbattle* b, int lo, int hi,
                                              int out[PSO_T_MAX_TARGETS], int* n) {
    int pi;
    for (pi = 0; pi < 4; pi++) {
        PsoTplayer* p = &b->players[pi];
        int i;
        if (!p->valid) continue;
        for (i = 0; i < PSO_T_BOARD_SLOTS; i++) {
            PsoTcard* c = pso_t_card(b, p->board[i]);
            if (c && lo <= c->cost && c->cost <= hi) pso_t_add(out, n, p->board[i]);
        }
    }
}

/* code == -1 matches any status. `exclude`/`assist` variants mirror rules.py
 * (the resolver always passes 0, so the assist branches are documented only). */
static inline void pso_t_select_by_status(PsoTbattle* b, int code, int exclude,
                                          int assist_code, int exclude_assist,
                                          int out[PSO_T_MAX_TARGETS], int* n) {
    int pi;
    for (pi = 0; pi < 4; pi++) {
        PsoTplayer* p = &b->players[pi];
        int i;
        if (!p->valid) continue;
        /* board first, then SC (rules.py order) */
        {
            int list[PSO_T_BOARD_SLOTS + 1], ln = 0;
            for (i = 0; i < PSO_T_BOARD_SLOTS; i++) if (p->board[i] != PSO_T_NONE) list[ln++] = p->board[i];
            if (p->sc != PSO_T_NONE) list[ln++] = p->sc;
            for (i = 0; i < ln; i++) {
                PsoTcard* c = pso_t_card(b, list[i]);
                int has, has_ex = 0;
                if (!c) continue;
                has = (code == PSO_T_NONE) || pso_t_has_status_mode(c, code);
                if (exclude != 0 && pso_t_has_status_mode(c, exclude)) has_ex = 1;
                if (exclude_assist) {
                    if (assist_code == 0x4C || pso_t_has_assist(b, pi, assist_code)) has = 1;
                    if (pso_t_has_assist(b, pi, exclude_assist)) has_ex = 1;
                }
                if (has && !has_ex) pso_t_add(out, n, list[i]);
            }
        }
    }
}

static inline void pso_t_select_team_cards(PsoTbattle* b, int player_index,
                                           int same_team,
                                           int out[PSO_T_MAX_TARGETS], int* n) {
    PsoTplayer* base = pso_t_player(b, player_index);
    int pi;
    if (!base || !base->valid) return;
    for (pi = 0; pi < 4; pi++) {
        PsoTplayer* p = &b->players[pi];
        int i, match;
        if (!p->valid) continue;
        match = (p->team == base->team) == (same_team != 0);
        if (!match) continue;
        pso_t_add(out, n, p->sc);
        for (i = 0; i < PSO_T_BOARD_SLOTS; i++) pso_t_add(out, n, p->board[i]);
    }
}

static inline void pso_t_select_allied_creatures(PsoTbattle* b, int player_index,
                                                 int out[PSO_T_MAX_TARGETS], int* n) {
    PsoTplayer* base = pso_t_player(b, player_index);
    int pi;
    if (!base || !base->valid) return;
    for (pi = 0; pi < 4; pi++) {
        PsoTplayer* p = &b->players[pi];
        int i;
        if (!p->valid || p->team != base->team) continue;
        for (i = 0; i < PSO_T_BOARD_SLOTS; i++) pso_t_add(out, n, p->board[i]);
    }
}

static inline void pso_t_select_all_board(PsoTbattle* b,
                                          int out[PSO_T_MAX_TARGETS], int* n) {
    int pi;
    for (pi = 0; pi < 4; pi++) {
        PsoTplayer* p = &b->players[pi];
        int i;
        if (!p->valid) continue;
        for (i = 0; i < PSO_T_BOARD_SLOTS; i++) pso_t_add(out, n, p->board[i]);
    }
}

static inline void pso_t_select_wounded(PsoTbattle* b, int margin,
                                        int out[PSO_T_MAX_TARGETS], int* n) {
    int pi;
    for (pi = 0; pi < 4; pi++) {
        PsoTplayer* p = &b->players[pi];
        int i;
        if (!p->valid) continue;
        for (i = 0; i < PSO_T_BOARD_SLOTS; i++) {
            PsoTcard* c = pso_t_card(b, p->board[i]);
            if (c && margin + c->cur_hp <= c->max_hp) pso_t_add(out, n, p->board[i]);
        }
        {
            PsoTcard* sc = pso_t_card(b, p->sc);
            if (sc && margin + sc->cur_hp <= sc->max_hp) pso_t_add(out, n, p->sc);
        }
    }
}

static inline void pso_t_select_damaged(PsoTbattle* b,
                                        int out[PSO_T_MAX_TARGETS], int* n) {
    int pi;
    for (pi = 0; pi < 4; pi++) {
        PsoTplayer* p = &b->players[pi];
        int i;
        if (!p->valid) continue;
        {
            PsoTcard* sc = pso_t_card(b, p->sc);
            if (sc && sc->last_damage > 0) pso_t_add(out, n, p->sc);
        }
        for (i = 0; i < PSO_T_BOARD_SLOTS; i++) {
            PsoTcard* c = pso_t_card(b, p->board[i]);
            if (c && c->last_damage > 0) pso_t_add(out, n, p->board[i]);
        }
    }
}

static inline void pso_t_select_pass_through(PsoTbattle* b, int want,
                                             int out[PSO_T_MAX_TARGETS], int* n) {
    int pi;
    for (pi = 0; pi < 4; pi++) {
        PsoTplayer* p = &b->players[pi];
        int i;
        if (!p->valid) continue;
        for (i = 0; i < PSO_T_BOARD_SLOTS; i++) {
            PsoTcard* c = pso_t_card(b, p->board[i]);
            if (c && (c->pass_through != 0) == (want != 0)) pso_t_add(out, n, p->board[i]);
        }
        {
            PsoTcard* sc = pso_t_card(b, p->sc);
            if (sc && (sc->pass_through != 0) == (want != 0)) pso_t_add(out, n, p->sc);
        }
    }
}

static inline void pso_t_select_player_sc(PsoTbattle* b, int player_index,
                                          int out[PSO_T_MAX_TARGETS], int* n) {
    PsoTplayer* p = pso_t_player(b, player_index);
    if (p && p->valid && p->sc != PSO_T_NONE) pso_t_add(out, n, p->sc);
}

/* plan card of type 2 -> own SC first then the card; 0..3 -> the card. */
static inline void pso_t_select_target_plus_owner_sc(PsoTbattle* b, const PsoTplan* plan,
                                                     int out[PSO_T_MAX_TARGETS], int* n) {
    PsoTcard* c = pso_t_card(b, plan->handle);
    if (!c) return;
    if (c->type == 2) {
        PsoTplayer* p = pso_t_player(b, c->owner);
        if (p && p->sc != PSO_T_NONE) pso_t_add(out, n, p->sc);
        pso_t_add(out, n, plan->handle);
    } else if (c->type >= 0 && c->type <= 3) {
        pso_t_add(out, n, plan->handle);
    }
}

static inline void pso_t_select_target_if_action_or_assist(PsoTbattle* b, const PsoTplan* plan,
                                                           int out[PSO_T_MAX_TARGETS], int* n) {
    PsoTcard* c = pso_t_card(b, plan->handle);
    if (c && (c->type == 2 || c->type == 3)) pso_t_add(out, n, plan->handle);
}

static inline void pso_t_declared_or_plan(PsoTbattle* b, const PsoTplan* plan,
                                          int out[PSO_T_MAX_TARGETS], int* n) {
    int i;
    if (plan->handle == PSO_T_NONE) {
        for (i = 0; i < plan->target_count; i++)
            if (pso_t_card(b, plan->targets[i])) pso_t_add(out, n, plan->targets[i]);
    } else if (pso_t_card(b, plan->handle)) {
        pso_t_add(out, n, plan->handle);
    }
}

/* keep one SC per owner (first wins) */
static inline void pso_t_dedupe_sc_per_owner(PsoTbattle* b, int out[PSO_T_MAX_TARGETS], int* n) {
    int owners[4] = { 0, 0, 0, 0 }, i, w = 0;
    for (i = 0; i < *n; i++) {
        PsoTcard* c = pso_t_card(b, out[i]);
        if (c && c->type == 0) {
            if (owners[c->owner]) continue;
            owners[c->owner] = 1;
        }
        out[w++] = out[i];
    }
    *n = w;
}

/* filter_targets_post_pass: keep only targets inside the subject's own
 * PSO_T_RANGE_EARTHQUAKE (whole-field-ish) mask. */
static inline void pso_t_filter_post_pass(PsoTbattle* b, int subject_idx,
                                          int out[PSO_T_MAX_TARGETS], int* n) {
    unsigned char grid[PSO_RANGE_GRID];
    int in_range[PSO_T_MAX_TARGETS], ic = 0, kind, i, w = 0;
    PsoTcard* s = pso_t_card(b, subject_idx);
    if (!s) return;
    kind = pso_t_build_mask(b, subject_idx, PSO_T_RANGE_EARTHQUAKE, s->x, s->y, grid);
    pso_t_cards_in_range(b, s->owner, kind, grid, s->x, s->y, subject_idx,
                         -1, in_range, &ic);
    for (i = 0; i < *n; i++)
        if (pso_t_contains(in_range, ic, out[i])) out[w++] = out[i];
    *n = w;
}

/* --- the resolver --------------------------------------------------------- */

/* PSO3_CardAbility_ResolveTargets (0x8024B608). `source` is the ability's
 * provider card (index or PSO_T_NONE); subject_handle/target_handle are card
 * indices or PSO_T_NONE; `mode` is the selector byte (slot+0x1a). Returns the
 * number of targets written to `out`. */
static inline int pso_resolve_targets(PsoTbattle* b, int source, int subject_handle,
                                      int target_handle, const PsoTplan* plan,
                                      int mode, int filter_flag,
                                      int out[PSO_T_MAX_TARGETS]) {
    int n = 0, i, player_index;
    int handleA = (source != PSO_T_NONE && pso_t_card(b, source)) ? source : 0xFFFF;
    PsoTcard* src = pso_t_card(b, source);
    PsoTplan empty_plan;
    if (!plan) {
        memset(&empty_plan, 0, sizeof(empty_plan));
        empty_plan.handle = PSO_T_NONE;
        empty_plan.slot_count = 0;
        plan = &empty_plan;
    }
    player_index = src ? src->owner : 0xFF;
    {
        PsoTcard* subject = src ? src : pso_t_card(b, subject_handle);
        int subj_owner = subject ? subject->owner : -1;
        int sx = subject ? subject->x : 0, sy = subject ? subject->y : 0;

        switch (mode) {
        case 1: case 5:
            pso_t_add(out, &n, subject_handle);
            break;
        case 2:
            if (plan->handle == PSO_T_NONE) {
                for (i = 0; i < plan->target_count; i++)
                    if (pso_t_card(b, plan->targets[i])) pso_t_add(out, &n, plan->targets[i]);
            } else if (pso_t_card(b, plan->handle)) {
                pso_t_add(out, &n, plan->handle);
            }
            break;
        case 3:
            if (subject)
                pso_t_range_query(b, src ? source : subject_handle, subject->card_id,
                                  -1, 0, 0, PSO_T_NONE, PSO_T_NONE, out, &n);
            break;
        case 4: {
            int started = 0;
            for (i = 0; i < plan->slot_count; i++) {
                int sid = plan->slots[i];
                if (sid == PSO_T_NONE) break;
                if (!started) { if (sid == handleA) started = 1; else continue; }
                if (pso_t_card(b, sid)) pso_t_add(out, &n, sid);
            }
            break;
        }
        case 6:  pso_t_select_target_plus_owner_sc(b, plan, out, &n); break;
        case 7:  pso_t_select_target_if_action_or_assist(b, plan, out, &n); break;
        case 8: case 0x12: pso_t_select_player_sc(b, player_index, out, &n); break;
        case 9:
            if (subject)
                pso_t_range_query(b, src ? source : subject_handle, subject->card_id,
                                  pso_t_team(b, subject->owner), 0, 0,
                                  PSO_T_NONE, PSO_T_NONE, out, &n);
            break;
        case 10:
            pso_t_select_team_cards(b, player_index, 1, out, &n);
            pso_t_filter_post_pass(b, src ? source : subject_handle, out, &n);
            break;
        case 0xB:
            pso_t_select_allied_creatures(b, player_index, out, &n);
            pso_t_filter_post_pass(b, src ? source : subject_handle, out, &n);
            break;
        case 0xC:
            pso_t_select_pass_through(b, 0, out, &n);
            pso_t_filter_post_pass(b, src ? source : subject_handle, out, &n);
            break;
        case 0xD:
            pso_t_select_by_status(b, PSO_T_STATUS_FEAR, 0, 0, 0, out, &n);
            pso_t_filter_post_pass(b, src ? source : subject_handle, out, &n);
            break;
        case 0xE:
            pso_t_select_by_hp_range(b, -1000, 3, out, &n);
            pso_t_filter_post_pass(b, src ? source : subject_handle, out, &n);
            break;
        case 0xF:
            pso_t_select_all_board(b, out, &n);
            pso_t_filter_post_pass(b, src ? source : subject_handle, out, &n);
            break;
        case 0x10:
            pso_t_select_by_hp_range(b, 8, 1000, out, &n);
            pso_t_filter_post_pass(b, src ? source : subject_handle, out, &n);
            break;
        case 0x11:
            if (src) pso_t_add(out, &n, source);
            break;
        case 0x13: pso_t_select_scs_by_species(b, 0, out, &n); break;
        case 0x14: pso_t_select_scs_by_species(b, 1, out, &n); break;
        case 0x15: pso_t_select_scs_by_species(b, 2, out, &n); break;
        case 0x16:
            if (subject) {
                pso_t_range_query(b, src ? source : subject_handle, PSO_T_RANGE_GIFOIE,
                                  pso_t_team(b, subject->owner), 0, 0, 2,
                                  src ? source : subject_handle, out, &n);
                pso_t_add(out, &n, src ? source : subject_handle);
            }
            break;
        case 0x17:
            if (subject)
                pso_t_range_query(b, src ? source : subject_handle, PSO_T_RANGE_GIFOIE,
                                  -1, 0, 0, 2, PSO_T_NONE, out, &n);
            break;
        case 0x18: pso_t_select_by_status(b, PSO_T_STATUS_0B, 0, 0, 0, out, &n); break;
        case 0x19: pso_t_select_pass_through(b, 1, out, &n); break;
        case 0x1A: pso_t_select_wounded(b, 1, out, &n); break;
        case 0x1B: pso_t_select_by_species(b, 0x0A, -1, out, &n); break;
        case 0x1C: pso_t_select_by_species(b, 0x0B, -1, out, &n); break;
        case 0x1D: pso_t_select_by_species(b, 0x0C, -1, out, &n); break;
        case 0x1E: pso_t_select_by_species(b, 0x0D, -1, out, &n); break;
        case 0x1F: pso_t_select_by_species(b, 0x18, -1, out, &n); break;
        case 0x20: pso_t_select_by_species(b, 0x19, -1, out, &n); break;
        case 0x21: pso_t_select_by_species(b, 0x1A, -1, out, &n); break;
        case 0x22:
            pso_t_declared_or_plan(b, plan, out, &n);
            for (i = 0; i < n; ) {
                PsoTcard* c = pso_t_card(b, out[i]);
                if (c && (c->type == 0 || c->type == 1)) {
                    int j; for (j = i; j + 1 < n; j++) out[j] = out[j + 1]; n--;
                } else i++;
            }
            break;
        case 0x23:
            pso_t_range_query(b, src ? source : subject_handle, PSO_T_RANGE_GIFOIE,
                              -1, 0, 0, PSO_T_NONE, PSO_T_NONE, out, &n);
            pso_t_dedupe_sc_per_owner(b, out, &n);
            break;
        case 0x24:
            pso_t_declared_or_plan(b, plan, out, &n);
            for (i = 0; i < n; ) {
                PsoTcard* c = pso_t_card(b, out[i]);
                if (c && !(c->type == 0 || c->type == 1)) {
                    int j; for (j = i; j + 1 < n; j++) out[j] = out[j + 1]; n--;
                } else i++;
            }
            break;
        case 0x25:
            pso_t_select_team_cards(b, player_index, 0, out, &n);
            pso_t_filter_post_pass(b, src ? source : subject_handle, out, &n);
            break;
        case 0x26:
            if (subject)
                pso_t_range_query(b, src ? source : subject_handle, PSO_T_RANGE_GIFOIE,
                                  pso_t_team(b, subject->owner), 0, 0, 2,
                                  src ? source : subject_handle, out, &n);
            break;
        case 0x27:
            pso_t_select_by_cost_range(b, 4, 99, out, &n);
            pso_t_filter_post_pass(b, src ? source : subject_handle, out, &n);
            break;
        case 0x28:
            pso_t_select_by_cost_range(b, 0, 3, out, &n);
            pso_t_filter_post_pass(b, src ? source : subject_handle, out, &n);
            break;
        case 0x29: case 0x31: {
            int kinds[2]; int kinds_n;
            kinds[0] = 3; kinds[1] = 2; kinds_n = 2;
            if (subject) {
                pso_t_range_query(b, src ? source : subject_handle, PSO_T_RANGE_GIFOIE,
                                  (mode == 0x31) ? pso_t_team(b, subject->owner) : -1,
                                  kinds, kinds_n, PSO_T_NONE,
                                  src ? source : subject_handle, out, &n);
                {
                    PsoTplayer* p = &b->players[subject->owner];
                    for (i = 0; i < PSO_T_BOARD_SLOTS; i++) {
                        PsoTcard* c = pso_t_card(b, p->board[i]);
                        if (c && c->type == 2 && !pso_t_contains(out, n, p->board[i]))
                            pso_t_add(out, &n, p->board[i]);
                    }
                }
            }
            break;
        }
        case 0x2A: {
            int before;
            pso_t_declared_or_plan(b, plan, out, &n);
            before = n;
            for (i = 0; i < before; i++) {
                PsoTcard* c = pso_t_card(b, out[i]);
                if (c && c->type == 2) {
                    PsoTplayer* p = pso_t_player(b, c->owner);
                    if (p) pso_t_add(out, &n, p->sc);
                }
            }
            break;
        }
        case 0x2B:
            for (i = 0; i < plan->target_count; i++) {
                PsoTcard* c = pso_t_card(b, plan->targets[i]);
                if (c && c->type != 0 && c->type != 1 && (c->flags & 2u)) {
                    PsoTplayer* p = pso_t_player(b, c->owner);
                    if (p) pso_t_add(out, &n, p->sc);
                }
            }
            break;
        case 0x2C:
            if (subject) {
                PsoTplayer* p = pso_t_player(b, subject->owner);
                for (i = 0; p && i < PSO_T_BOARD_SLOTS; i++)
                    if (p->board[i] != PSO_T_NONE) pso_t_add(out, &n, p->board[i]);
                pso_t_filter_post_pass(b, src ? source : subject_handle, out, &n);
            }
            break;
        case 0x2D:
            pso_t_select_damaged(b, out, &n);
            pso_t_filter_post_pass(b, src ? source : subject_handle, out, &n);
            break;
        case 0x2E:
            if (subject)
                pso_t_range_query(b, src ? source : subject_handle, PSO_T_RANGE_CROSS_SLAY,
                                  -1, 0, 0, 2, PSO_T_NONE, out, &n);
            break;
        case 0x2F: {
            int pi = 0xFF;
            PsoTcard* pc = pso_t_card(b, plan->handle);
            if (pc) pi = pc->owner;
            if (pi != 0xFF) pso_t_select_player_sc(b, pi, out, &n);
            break;
        }
        case 0x30:
            if (subject) {
                pso_t_range_query(b, src ? source : subject_handle, PSO_T_RANGE_GIFOIE,
                                  -1, 0, 0, PSO_T_NONE, PSO_T_NONE, out, &n);
                pso_t_dedupe_sc_per_owner(b, out, &n);
            }
            if (pso_t_card(b, target_handle)) pso_t_add(out, &n, target_handle);
            break;
        default:
            break;                        /* mode 0 = no selector */
        }
        (void)subj_owner; (void)sx; (void)sy;

        /* the per-target condition filter (engine EvalConditionByHandles; rules.py
         * models it as the always-true "n00", so default keeps everything) */
        if (filter_flag && b->target_filter) {
            int subj = src ? source : subject_handle, w = 0;
            for (i = 0; i < n; i++) {
                PsoTcard* c = pso_t_card(b, out[i]);
                if (c && b->target_filter(b->filter_user, source, subj, out[i], plan))
                    out[w++] = out[i];
            }
            n = w;
        }
    }

    /* de-dup preserving order (the engine can append duplicates) */
    {
        int w = 0;
        int seen[PSO_T_MAX_TARGETS];
        for (i = 0; i < n; i++)
            if (!pso_t_contains(seen, w, out[i])) { seen[w] = out[i]; out[w] = out[i]; w++; }
        n = w;
    }
    return n;
}

#endif /* PSO_TARGET_H */
