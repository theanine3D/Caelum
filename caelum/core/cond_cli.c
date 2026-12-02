/* cond_cli.c - cross-check CLI for pso_cond_eval.h (PSO3_CardCond_Evaluate).
 *
 * Reads a mock battle dataset on stdin (see tools/condcross.py) and evaluates
 * every 'Q' condition against it using the real DSL interpreter, printing one
 * 0/1 per condition. The dataset format keeps the C mock and the rules.py mock
 * in condcross.py fed from exactly the same values.
 *
 *   G plan_valid plan_handle dice arg mode suppressed dice_ctx_missing subject source other
 *   R id species type cost nslots cond...
 *   C handle valid cur_hp power turn_counter combo_depth defence_count pass_through
 *            cur_ap flags owner record nstatus (code src extra)...
 *   P index nboard handle...
 *   L ntargets handle... nslots record_id...
 *   Q cond
 *
 * Not part of the game runtime.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pso_cond_eval.h"

#define MAXC 32
#define MAXR 32
#define MAXP 8
#define MAXSLOT 8
#define MAXSTAT 8

typedef struct { int id, species, type, cost, nslots; char slot[MAXSLOT][8]; } Rec;
typedef struct {
    int handle, valid, cur_hp, power, turn_counter, combo_depth, defence_count;
    int pass_through, cur_ap, owner, record, nstat;
    unsigned flags;
    int stat[MAXSTAT][3];
} Card;
typedef struct { int index, nboard, board[MAXC]; } Player;

static Rec g_rec[MAXR];
static Card g_card[MAXC];
static Player g_play[MAXP];
static int g_ntarget, g_target[MAXC];
static int g_nslot, g_slot[MAXR];
static int g_plan_valid, g_plan_handle, g_dice, g_arg, g_mode, g_suppressed, g_missing;
static int g_subject, g_source, g_other;

static Card* card(int h) { return (h >= 0 && h < MAXC) ? &g_card[h] : NULL; }
static Rec* rec_of(int h) { Card* c = card(h); return c ? &g_rec[c->record] : NULL; }

static int cb_valid(void* u, int c)   { (void)u; Card* x = card(c); return x ? x->valid : 0; }
static int cb_hp(void* u, int c)      { (void)u; Card* x = card(c); return x ? x->cur_hp : 0; }
static int cb_power(void* u, int c)   { (void)u; Card* x = card(c); return x ? x->power : 0; }
static int cb_type(void* u, int c)    { (void)u; Rec* r = rec_of(c); return r ? r->type : 0; }
static int cb_species(void* u, int c) { (void)u; Rec* r = rec_of(c); return r ? r->species : 0; }
static int cb_cost(void* u, int c)    { (void)u; Rec* r = rec_of(c); return r ? r->cost : 0; }
static int cb_turn(void* u, int c)    { (void)u; Card* x = card(c); return x ? x->turn_counter : 0; }
static int cb_combo(void* u, int c)   { (void)u; Card* x = card(c); return x ? x->combo_depth : 0; }
static int cb_def(void* u, int c)     { (void)u; Card* x = card(c); return x ? x->defence_count : 0; }
static int cb_pass(void* u, int c)    { (void)u; Card* x = card(c); return x ? x->pass_through : 0; }
static int cb_ap(void* u, int c)      { (void)u; Card* x = card(c); return x ? x->cur_ap : 0; }
static int cb_flag(void* u, int c, unsigned m) { (void)u; Card* x = card(c); return (x && (x->flags & m)) ? 1 : 0; }
static int cb_pidx(void* u, int c)    { (void)u; Card* x = card(c); return x ? x->owner : -1; }

static int cb_status(void* u, int c, int code, int src, int extra) {
    (void)u; Card* x = card(c); int i;
    if (!x) return -1;
    for (i = 0; i < x->nstat; i++) {
        int eff = x->stat[i][0], s = x->stat[i][1], e = x->stat[i][2];
        if (eff == code || code == 0x78) {
            if (src >= 0 && s != src) continue;
            if (extra >= 0 && e != extra) continue;
            return i;
        }
    }
    return -1;
}

static int cb_hasdigit(void* u, int pi, int d) {
    (void)u; int b;
    if (pi < 0 || pi >= MAXP) return 0;
    for (b = 0; b < g_play[pi].nboard; b++) {
        Rec* r = rec_of(g_play[pi].board[b]); int i;
        if (!r) continue;
        for (i = 0; i < r->nslots; i++) {
            char* s = r->slot[i];
            if ((s[0] == 'c' || s[0] == 'C') && s[1] >= '0' && s[1] <= '9' && (s[1] - '0') == d)
                return 1;
        }
    }
    return 0;
}

static int cb_tgtflag(void* u, unsigned m) {
    (void)u; int i;
    for (i = 0; i < g_ntarget; i++) { Card* c = card(g_target[i]); if (c && (c->flags & m)) return 1; }
    return 0;
}
static int cb_slotspecies(void* u, const int* sp, int n) {
    (void)u; int i, j;
    for (i = 0; i < g_nslot; i++) { Rec* r = &g_rec[g_slot[i]]; for (j = 0; j < n; j++) if (r->species == sp[j]) return 1; }
    return 0;
}
static int cb_tgttype(void* u, unsigned m) {
    (void)u; int i;
    for (i = 0; i < g_ntarget; i++) { Rec* r = rec_of(g_target[i]); if (r && ((m >> r->type) & 1u)) return 1; }
    return 0;
}
static unsigned cb_pmask(void* u, int n, int idx) { (void)u; return 1u << (idx + (n == 0x15 ? 0 : 4)); }

static int toks(const char* s, char out[][64], int max) {
    int n = 0; const char* p = s;
    while (*p && n < max) {
        int i = 0;
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
        if (!*p) break;
        while (*p && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n' && i < 63) out[n][i++] = *p++;
        out[n][i] = 0; n++;
    }
    return n;
}

int main(void) {
    char line[8192];
    while (fgets(line, sizeof(line), stdin)) {
        char tk[80][64]; int n = toks(line, tk, 80); int i;
        if (n == 0) continue;
        if (tk[0][0] == 'G') {
            g_plan_valid = atoi(tk[1]); g_plan_handle = atoi(tk[2]); g_dice = atoi(tk[3]);
            g_arg = atoi(tk[4]); g_mode = atoi(tk[5]); g_suppressed = atoi(tk[6]);
            g_missing = atoi(tk[7]); g_subject = atoi(tk[8]); g_source = atoi(tk[9]); g_other = atoi(tk[10]);
        } else if (tk[0][0] == 'R') {
            int id = atoi(tk[1]); Rec* r = &g_rec[id];
            r->id = id; r->species = atoi(tk[2]); r->type = atoi(tk[3]); r->cost = atoi(tk[4]);
            r->nslots = atoi(tk[5]);
            for (i = 0; i < r->nslots && i < MAXSLOT; i++) { strncpy(r->slot[i], tk[6 + i], 7); r->slot[i][7] = 0; }
        } else if (tk[0][0] == 'C') {
            int h = atoi(tk[1]); Card* c = &g_card[h];
            c->handle = h; c->valid = atoi(tk[2]); c->cur_hp = atoi(tk[3]); c->power = atoi(tk[4]);
            c->turn_counter = atoi(tk[5]); c->combo_depth = atoi(tk[6]); c->defence_count = atoi(tk[7]);
            c->pass_through = atoi(tk[8]); c->cur_ap = atoi(tk[9]); c->flags = (unsigned)strtoul(tk[10], NULL, 0);
            c->owner = atoi(tk[11]); c->record = atoi(tk[12]); c->nstat = atoi(tk[13]);
            for (i = 0; i < c->nstat && i < MAXSTAT; i++) {
                c->stat[i][0] = atoi(tk[14 + i * 3]); c->stat[i][1] = atoi(tk[15 + i * 3]); c->stat[i][2] = atoi(tk[16 + i * 3]);
            }
        } else if (tk[0][0] == 'P') {
            int idx = atoi(tk[1]); Player* p = &g_play[idx];
            p->index = idx; p->nboard = atoi(tk[2]);
            for (i = 0; i < p->nboard && i < MAXC; i++) p->board[i] = atoi(tk[3 + i]);
        } else if (tk[0][0] == 'L') {
            int cur = 1;
            g_ntarget = atoi(tk[cur++]);
            for (i = 0; i < g_ntarget; i++) g_target[i] = atoi(tk[cur++]);
            g_nslot = atoi(tk[cur++]);
            for (i = 0; i < g_nslot; i++) g_slot[i] = atoi(tk[cur++]);
        } else if (tk[0][0] == 'Q') {
            PsoCondCtx cx; int r;
            memset(&cx, 0, sizeof(cx));
            cx.user = NULL;
            cx.subject = g_subject; cx.source = g_source; cx.other = g_other;
            cx.plan_valid = g_plan_valid; cx.plan_handle = g_plan_handle;
            cx.dice = g_dice; cx.arg = g_arg; cx.mode = g_mode;
            cx.suppressed = g_suppressed; cx.dice_ctx_missing = g_missing;
            cx.card_valid = cb_valid; cx.card_cur_hp = cb_hp; cx.card_power = cb_power;
            cx.card_type = cb_type; cx.card_species = cb_species; cx.card_cost = cb_cost;
            cx.card_turn_counter = cb_turn; cx.card_combo_depth = cb_combo;
            cx.card_defence_count = cb_def; cx.card_pass_through = cb_pass;
            cx.card_cur_ap = cb_ap; cx.card_flag_test = cb_flag; cx.card_player_index = cb_pidx;
            cx.card_find_status = cb_status; cx.player_has_cond_digit = cb_hasdigit;
            cx.plan_has_target_flag = cb_tgtflag; cx.plan_has_slot_species = cb_slotspecies;
            cx.plan_has_target_type = cb_tgttype; cx.player_mask = cb_pmask;
            r = pso_cond_eval(tk[1], &cx);
            printf("%d\n", r ? 1 : 0);
        }
    }
    return 0;
}
