/* target_cli.c - cross-check CLI for the readable target resolver.
 *
 * Builds the same mock battle as tools/targetcross.py (via tools/rules.py) and
 * prints one line per (mode, config) case:
 *
 *   <mode> <config> <count> <handle> <handle> ...
 *
 * Handles are the engine's instance encoding (owner<<8 | slot), so the Python
 * side can compare directly. Used by tools/targetcross.py; not part of the game
 * runtime.
 */
#include <stdio.h>
#include <string.h>
#include "pso_target.h"

static int set_card(PsoTbattle* b, int idx, int owner, int slot, int id, int type,
                    int species, int hp, int max_hp, int x, int y, int cost) {
    PsoTcard* c = &b->cards[idx];
    memset(c, 0, sizeof(*c));
    c->owner = owner; c->slot = slot; c->card_id = id; c->type = type;
    c->species = species; c->cur_hp = hp; c->max_hp = max_hp;
    c->x = x; c->y = y; c->cost = cost;
    return 0;
}

static void build_battle(PsoTbattle* b) {
    int i, j;
    memset(b, 0, sizeof(*b));
    b->card_count = 8;
    for (i = 0; i < 4; i++)
        for (j = 0; j < PSO_T_BOARD_SLOTS; j++) b->players[i].board[j] = PSO_T_NONE;
    b->players[0].valid = 1; b->players[0].team = 0; b->players[0].sc = 0;
    b->players[0].board[0] = 1; b->players[0].board[1] = 2;
    b->players[1].valid = 1; b->players[1].team = 0; b->players[1].sc = 3;
    b->players[1].board[0] = 4;
    b->players[2].valid = 1; b->players[2].team = 1; b->players[2].sc = 5;
    b->players[2].board[0] = 6; b->players[2].board[1] = 7;
    b->players[3].valid = 0;

    set_card(b, 0, 0, 0, 0x10, 0, 0x00, 20, 20, 2, 2, 0);
    b->cards[0].range_sel = 2;
    set_card(b, 1, 0, 1, 0x11, 3, 0x0A, 10, 12, 3, 3, 5);
    b->cards[1].pass_through = 1;
    set_card(b, 2, 0, 2, 0x12, 2, 0x00, 5, 5, 2, 3, 0);
    b->cards[2].range_sel = 6;
    set_card(b, 3, 1, 0, 0x20, 0, 0x00, 15, 15, 8, 8, 0);
    set_card(b, 4, 1, 1, 0x21, 3, 0x0B, 4, 4, 9, 8, 1);
    set_card(b, 5, 2, 0, 0x30, 0, 0x01, 18, 18, 12, 12, 0);
    set_card(b, 6, 2, 1, 0x31, 3, 0x0A, 8, 8, 11, 12, 4);
    b->cards[6].status[0] = 0x0B; b->cards[6].status_count = 1;
    set_card(b, 7, 2, 2, 0x32, 2, 0x00, 6, 6, 12, 11, 0);
    b->cards[7].pass_through = 1;
}

/* the three fixed input configs, identical in tools/targetcross.py */
static void run_case(PsoTbattle* b, int mode, int config) {
    PsoTplan plan;
    int out[PSO_T_MAX_TARGETS];
    int n, i, source, subject, target;
    memset(&plan, 0, sizeof(plan));
    plan.handle = PSO_T_NONE;
    plan.slot_count = 0;
    switch (config) {
    case 0:
        source = PSO_T_NONE; subject = 1; target = PSO_T_NONE;
        plan.handle = 2;
        break;
    case 1:
        source = 2; subject = 0; target = 4;
        plan.handle = PSO_T_NONE;
        plan.targets[0] = 1; plan.targets[1] = 3; plan.target_count = 2;
        break;
    default:
        source = 1; subject = 1; target = PSO_T_NONE;
        plan.handle = 2;
        plan.slots[0] = 1; plan.slots[1] = 2; plan.slots[2] = 5; plan.slot_count = 3;
        break;
    }
    n = pso_resolve_targets(b, source, subject, target, &plan, mode, 0, out);
    printf("%d %d %d", mode, config, n);
    for (i = 0; i < n; i++)
        printf(" %d", pso_t_instance(pso_t_card(b, out[i])));
    printf("\n");
}

int main(void) {
    PsoTbattle b;
    int mode, config;
    build_battle(&b);
    for (mode = 0; mode <= 0x32; mode++)
        for (config = 0; config < 3; config++)
            run_case(&b, mode, config);
    return 0;
}
