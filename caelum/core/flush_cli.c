/* flush_cli.c - cross-check CLI for the incoming-power flush / one-hit resolution
 * (pso_attack_resolve.h). Builds a fixed battle, runs the flush and prints the
 * log + shields + stats + HP. tools/flushcross.py reproduces the identical text
 * with tools/rules.py. Not part of the game runtime.
 */
#include <stdio.h>
#include <string.h>
#include "pso_attack_resolve.h"

static void cset(PsoFxCard* c, int owner, int slot, int hp, int max_hp) {
    memset(c, 0, sizeof(*c));
    c->owner = owner; c->slot = slot;
    c->instance_id = (owner << 8) | slot;
    c->card_id = 0x50 + slot + owner * 8;
    c->species = 0x01; c->type = 3; c->cost = 1;
    c->cur_hp = hp; c->max_hp = max_hp;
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

    cset(&b->cards[0], 0, 0, 20, 20);
    b->cards[0].status[0].opcode = 0x60; b->cards[0].status[0].mag = 8;
    b->cards[0].status[0].extra = 1; b->cards[0].status_count = 1;

    cset(&b->cards[1], 0, 1, 12, 20);
    b->cards[1].incoming_power = 10; b->cards[1].defence_value = 3;
    b->cards[1].status[0].opcode = 0x72; b->cards[1].status[0].mag = 5;
    b->cards[1].status_count = 1;

    cset(&b->cards[2], 0, 2, 10, 10);
    b->cards[2].incoming_power = 2;
    b->cards[2].status[0].opcode = 0x6E; b->cards[2].status[0].mag = 5;
    b->cards[2].status_count = 1;

    cset(&b->cards[3], 1, 0, 15, 15);
    b->cards[3].incoming_power = 100; b->cards[3].guard_flags = 0x20;

    cset(&b->cards[4], 1, 1, 4, 4);

    cset(&b->cards[5], 2, 0, 18, 18);
    b->cards[5].guard_flags = 0x20;

    cset(&b->cards[6], 2, 1, 8, 8);
    b->cards[6].incoming_power = 4; b->cards[6].defence_value = 10;
    b->cards[6].status[0].opcode = 0x73; b->cards[6].status[0].mag = 3;
    b->cards[6].status_count = 1;

    cset(&b->cards[7], 2, 2, 6, 6);
    b->cards[7].incoming_power = 6;
    b->cards[7].status[0].opcode = 0x73; b->cards[7].status[0].mag = 5;
    b->cards[7].status_count = 1;
}

int main(void) {
    PsoFxBattle b;
    int shields[2], ci[16], cd[16], ck[16];
    int n, i;
    build(&b);
    shields[0] = 0; shields[1] = 2;
    n = pso_flush_incoming_power(&b, 2, shields, ci, cd, ck);
    printf("count %d\n", n);
    for (i = 0; i < n; i++) printf("%d %d %d\n", ci[i], cd[i], ck[i]);
    printf("shields %d %d\n", shields[0], shields[1]);
    printf("stats %d %d %d %d\n",
           b.stats_damage[0], b.stats_kills[0], b.stats_damage[1], b.stats_kills[1]);
    printf("hp");
    for (i = 0; i < b.card_count; i++) printf(" %d", b.cards[i].cur_hp);
    printf("\n");
    printf("in");
    for (i = 0; i < b.card_count; i++) printf(" %d", b.cards[i].incoming_power);
    printf("\n");
    printf("last");
    for (i = 0; i < b.card_count; i++) printf(" %d", b.cards[i].last_damage);
    printf("\n");
    return 0;
}
