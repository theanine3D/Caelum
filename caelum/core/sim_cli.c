/* sim_cli.c - cross-check CLI for interception + a full attack
 * (pso_attack_resolve.h). Builds the same mock battles as tools/simcross.py and
 * runs pso_simulate_attack over a table of configs (every intercept opcode, a
 * team-mismatch, a crowd threshold, a mid-attack kill, a power override).
 * Not part of the game runtime.
 */
#include <stdio.h>
#include <string.h>
#include "pso_attack_resolve.h"

static void cset(PsoFxCard* c, int owner, int slot, int type, int hp) {
    memset(c, 0, sizeof(*c));
    c->owner = owner; c->slot = slot; c->instance_id = (owner << 8) | slot;
    c->card_id = 0x50 + slot + owner * 8; c->type = type; c->species = 0x01; c->cost = 1;
    c->cur_hp = hp; c->max_hp = hp;
}

static void build(PsoFxBattle* b) {
    int p, i;
    memset(b, 0, sizeof(*b));
    b->card_count = 8;
    for (p = 0; p < 4; p++) {
        b->player_valid[p] = (p != 3);
        b->team[p] = p / 2;
        b->sc[p] = PSO_FX_NONE;
        for (i = 0; i < 8; i++) b->board[p][i] = PSO_FX_NONE;
    }
    b->sc[0] = 0; b->board[0][0] = 1; b->board[0][1] = 2;
    b->sc[1] = 3; b->board[1][0] = 4;
    b->sc[2] = 5; b->board[2][0] = 6; b->board[2][1] = 7;
    cset(&b->cards[0], 0, 0, 0, 20);
    cset(&b->cards[1], 0, 1, 3, 12);
    cset(&b->cards[2], 0, 2, 3, 10);
    cset(&b->cards[3], 1, 0, 0, 15);
    cset(&b->cards[4], 1, 1, 3, 4);
    cset(&b->cards[5], 2, 0, 0, 18);
    cset(&b->cards[6], 2, 1, 3, 8);
    cset(&b->cards[7], 2, 2, 3, 6);
}

/* op, card, related(t1), target defence_count, target hp, hits, power_none */
typedef struct { int op, card, rel, defcnt, thp, hits, pnone; } SimCfg;
static const SimCfg CFG[11] = {
    { 0,    0, 0, 0, 8, 2, 0 },
    { 0x39, 7, 0, 0, 8, 2, 0 },
    { 0x39, 5, 0, 0, 8, 2, 0 },   /* also puts 0x39 on card 7 (two candidates) */
    { 0,    0, 0, 0, 8, 2, 1 },   /* power override */
    { 0x43, 5, 0, 0, 8, 2, 0 },   /* team intercept (card5 team1 == target team1) */
    { 0x43, 4, 0, 0, 8, 2, 0 },   /* team intercept but team0 != target team1 */
    { 0x3A, 7, 1, 0, 8, 2, 0 },   /* declared-target intercept */
    { 0x3B, 7, 0, 2, 8, 2, 0 },   /* crowd: defence_count > 1 */
    { 0x3B, 7, 0, 1, 8, 2, 0 },   /* crowd: defence_count == 1 -> none */
    { 0,    0, 0, 0, 4, 3, 0 },   /* kill on hit 2 */
    { 0x39, 7, 0, 0, 8, 2, 0 },   /* TWO 0x39 slots on card 7 (duplicate candidate) */
};

static void run(int cfg) {
    PsoFxBattle b;
    PsoHitResult log[8];
    const SimCfg* c = &CFG[cfg];
    int shields[2], target = 6, n, i;
    int power = 5, defense = 2, hits = c->hits, die1 = 1, die2 = 1, reduction = 0;

    build(&b);
    shields[0] = 0; shields[1] = 0;
    b.cards[6].cur_hp = c->thp; b.cards[6].max_hp = c->thp;
    b.cards[6].defence_count = c->defcnt;
    if (c->op) {
        b.cards[c->card].status[0].opcode = c->op;
        if (c->rel) b.cards[c->card].status[0].related = b.cards[6].instance_id;
        b.cards[c->card].status_count = 1;
        if (c->op == 0x39 && c->card == 5) {
            b.cards[7].status[0].opcode = 0x39; b.cards[7].status_count = 1;
        }
        if (cfg == 10) {
            b.cards[7].status[1].opcode = 0x39; b.cards[7].status_count = 2;
        }
    }
    if (c->pnone) {
        power = PSO_FX_POWER_NONE;
        b.cards[2].power = 7;
        b.cards[0].status[0].opcode = 0x5F;
        b.cards[0].status[0].related = b.cards[6].instance_id;
        b.cards[0].status[0].mag = 4;
        b.cards[0].status_count = 1;
    }
    n = pso_simulate_attack(&b, 2, &target, defense, die1, die2, hits, power,
                            reduction, shields, log, 8);
    printf("cfg %d\n", cfg);
    printf("target %d\n", target);
    printf("n %d\n", n);
    for (i = 0; i < n && i < 8; i++)
        printf("%d %d %d\n", log[i].hit, log[i].damage, log[i].destroyed);
    printf("hp");
    for (i = 0; i < b.card_count; i++) printf(" %d", b.cards[i].cur_hp);
    printf("\n");
}

int main(void) {
    int cfg;
    for (cfg = 0; cfg < 11; cfg++) run(cfg);
    return 0;
}
