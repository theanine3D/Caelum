/* ap_cli.c - cross-check CLI for the full attack-power computation
 * (pso_attack_power.h). Builds the same mock battles as tools/apcross.py and
 * prints ap_total / tp_total / ap_bonus / tp_bonus / power per config.
 * Not part of the game runtime.
 */
#include <stdio.h>
#include <string.h>
#include "pso_attack_power.h"

static void cset(PsoFxCard* c, int owner, int slot, int type, int species, int cost,
                 int hp, int ap, int tp) {
    memset(c, 0, sizeof(*c));
    c->owner = owner; c->slot = slot; c->instance_id = (owner << 8) | slot;
    c->card_id = 0x50 + slot + owner * 8; c->type = type; c->species = species;
    c->cost = cost; c->cur_hp = hp; c->max_hp = hp; c->cur_ap = ap; c->cur_tp = tp;
    c->multiplier = 1; c->attack_mode = 1;
}

static void base(PsoFxBattle* b) {
    int p, i;
    memset(b, 0, sizeof(*b));
    b->card_count = 7;
    for (p = 0; p < 4; p++) {
        b->player_valid[p] = (p < 3);
        b->team[p] = p / 2;
        b->sc[p] = PSO_FX_NONE;
        for (i = 0; i < 8; i++) b->board[p][i] = PSO_FX_NONE;
    }
    b->sc[0] = 0; b->board[0][0] = 3;
    b->sc[1] = 4;
    b->sc[2] = 6;
    cset(&b->cards[0], 0, 0, 3, 0x01, 1, 10, 7, 4);
    cset(&b->cards[1], 0, 1, 3, 0x01, 1, 5, 0, 0); b->cards[1].base_ap = 3; b->cards[1].base_tp = 5;
    cset(&b->cards[2], 0, 2, 3, 0x01, 1, 5, 0, 0); b->cards[2].base_ap = 3; b->cards[2].base_tp = 5;
    cset(&b->cards[3], 0, 3, 3, 0x17, 1, 5, 2, 3);   /* support Mag on p0's board */
    cset(&b->cards[4], 1, 0, 3, 0x01, 1, 5, 0, 0);   /* p1 SC (team count) */
    cset(&b->cards[5], 0, 5, 2, 0x01, 1, 5, 7, 4);   /* item */
    cset(&b->cards[6], 2, 0, 3, 0x01, 1, 5, 0, 0);   /* p2 SC */
}

/* returns the main card index */
static int setup(PsoFxBattle* b, int cfg) {
    base(b);
    switch (cfg) {
    case 0: break;                                    /* plain: mode1 AP,TP */
    case 1:                                           /* mode 2 via 0x71 */
        b->cards[0].status[0].opcode = 0x71; b->cards[0].status_count = 1;
        break;
    case 2:                                           /* multiplier 2 + combos */
        b->cards[0].multiplier = 2;
        b->cards[0].linked[0] = 1; b->cards[0].linked[1] = 2; b->cards[0].linked_count = 2;
        break;
    case 3:                                           /* SC folds in the support Mag */
        b->cards[0].type = 0;
        break;
    case 4:                                           /* item inherits the SC */
        b->cards[0].type = 3; b->cards[0].cur_ap = 5; b->cards[0].cur_tp = 2;
        b->cards[5].owner_flag = 1;
        return 5;
    case 5:                                           /* assist AP table */
        b->assist_codes[0][0] = 7; b->assist_codes[0][1] = 0x10; b->assist_count[0] = 2;
        break;
    case 6:                                           /* broadcast + flag 0x100 */
        b->cards[0].status[0].opcode = 0x01; b->cards[0].status[0].mag = 3;
        b->cards[0].status_count = 1;
        b->cards[0].atk_flags = 0x100;
        break;
    case 7:                                           /* assist power override 8 */
        b->assist_codes[0][0] = 8; b->assist_count[0] = 1;
        break;
    default: break;
    }
    return 0;
}

int main(void) {
    int cfg;
    for (cfg = 0; cfg < 8; cfg++) {
        PsoFxBattle b;
        int main_card = setup(&b, cfg);
        int broadcast = (cfg == 6);
        int power = pso_compute_attack_power(&b, main_card, broadcast, 0);
        printf("cfg %d\n", cfg);
        printf("main %d\n", main_card);
        printf("%d %d %d %d %d\n", b.cards[main_card].ap_total, b.cards[main_card].tp_total,
               b.cards[main_card].ap_bonus, b.cards[main_card].tp_bonus, power);
    }
    return 0;
}
