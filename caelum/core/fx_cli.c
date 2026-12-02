/* fx_cli.c - cross-check CLI for the readable effect dispatcher.
 *
 * Builds the same mock battle as tools/fxcross.py (via tools/rules.py) and, for
 * every opcode 0..0x77 x phase masks x five input configs, applies the effect
 * and prints a full state snapshot of the target + source + battle. Used by
 * tools/fxcross.py; not part of the game runtime.
 */
#include <stdio.h>
#include <string.h>
#include "pso_effect_apply.h"

static void cset(PsoFxCard* c, int owner, int inst, int card_id, int species,
                 int hp, int max_hp, int ap, int tp) {
    memset(c, 0, sizeof(*c));
    c->owner = owner; c->instance_id = inst; c->card_id = card_id; c->species = species;
    c->cur_hp = hp; c->max_hp = max_hp; c->cur_ap = ap; c->cur_tp = tp;
}

static void build(PsoFxBattle* b, int cfg, int* mag1_out, int* mag2_out, int* source_out) {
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
    b->team_shield[0] = 10; b->team_shield[1] = 4;
    b->pool1[0] = 50; b->pool2[0] = 30; b->hand_count[0] = 2;

    cset(&b->cards[0], 0, 0x0000, 0x10, 0x0A, 20, 20, 5, 5);
    cset(&b->cards[1], 0, 0x0001, 0x21, 0x0B, 12, 20, 7, 3);
    b->cards[1].ap_bonus = 1; b->cards[1].tp_bonus = 2;
    b->cards[1].ap_total = 4; b->cards[1].tp_total = 5;
    b->cards[1].power = 6; b->cards[1].hit_count = 1; b->cards[1].attack_mode = 1;
    b->cards[1].incoming_power = 2; b->cards[1].defence_value = 3; b->cards[1].defence_bonus = 1;
    b->cards[1].status[0].opcode = 0x05; b->cards[1].status[0].mag = 4;
    b->cards[1].status[0].src_card = 0x0101; b->cards[1].status[0].related = 0x0101;
    b->cards[1].status[0].extra = 7; b->cards[1].status[0].rank = 2;
    b->cards[1].status_count = 1;
    b->cards[1].rec_opcodes[0] = 0x17; b->cards[1].rec_opcodes[1] = 0x1F;
    b->cards[1].rec_opcodes[2] = 0x05; b->cards[1].rec_opcode_count = 3;
    b->cards[1].targets[0] = 6; b->cards[1].target_count = 1;

    cset(&b->cards[2], 0, 0x0002, 0x12, 0x0B, 10, 10, 9, 8);
    b->cards[2].attack_mode = 1;
    b->cards[2].status[0].opcode = 0x09; b->cards[2].status[0].mag = 2;
    b->cards[2].status[0].src_card = 0x0002; b->cards[2].status[0].extra = 3;
    b->cards[2].status[0].rank = 5; b->cards[2].status_count = 1;

    cset(&b->cards[3], 1, 0x0100, 0x20, 0x0A, 15, 15, 4, 4);
    cset(&b->cards[4], 1, 0x0101, 0x21, 0x0C, 4, 4, 2, 2);
    cset(&b->cards[5], 2, 0x0200, 0x30, 0x01, 18, 18, 6, 6);
    cset(&b->cards[6], 2, 0x0201, 0x31, 0x0A, 8, 8, 3, 3);
    cset(&b->cards[7], 2, 0x0202, 0x32, 0x00, 6, 6, 2, 2);

    *mag1_out = 3; *mag2_out = 5; *source_out = 2;
    if (cfg == 1) b->cards[1].flags = 1;
    else if (cfg == 2) b->cards[1].guard_flags = 0x10;
    else if (cfg == 3) { *mag1_out = -5; *mag2_out = -1; }
    else if (cfg == 4) *source_out = PSO_FX_NONE;
}

static void snapshot(const PsoFxBattle* b, int opcode, int pm, int cfg, int ret) {
    const PsoFxCard* t = &b->cards[1];
    const PsoFxCard* s = &b->cards[2];
    printf("%d %d %d %d", opcode, pm, cfg, ret);
    printf(" %d %d %d %d %d %d %d %d %d %d %d %d %d %d %u %d %d",
           t->cur_hp, t->max_hp, t->cur_ap, t->cur_tp, t->ap_bonus, t->tp_bonus,
           t->ap_total, t->tp_total, t->power, t->hit_count, t->incoming_power,
           t->defence_value, t->defence_bonus, t->guard_flags,
           (unsigned)t->flags, t->linked_count, t->status_count);
    printf(" %d %d %d %d %d", t->status_count > 0 ? t->status[0].opcode : -1,
           t->status_count > 0 ? t->status[0].flags : -1,
           t->status_count > 0 ? t->status[0].mag_applied : -999,
           t->status_count > 1 ? t->status[1].opcode : -1, t->target_count);
    printf(" %d %d", s->status_count, s->cur_ap);
    printf(" %d %d %d %d %d %d %d %d %d\n",
           b->team_shield[0], b->team_shield[1], b->pool1[0], b->pool2[0],
           b->hand_count[0], b->sc[0], b->board[0][0], b->board[0][1], s->cur_tp);
}

int main(void) {
    static const int masks[8] = { 1, 2, 4, 8, 0x10, 0x20, 0x40, 0x7F };
    PsoFxBattle b;
    int opcode, mi, cfg;
    for (opcode = 0; opcode <= 0x77; opcode++) {
        for (mi = 0; mi < 8; mi++) {
            for (cfg = 0; cfg < 5; cfg++) {
                int mag1, mag2, source, ret;
                build(&b, cfg, &mag1, &mag2, &source);
                ret = pso_fx_apply(&b, &b.cards[1].status[0], 1, mag1, mag2,
                                   opcode, masks[mi], source);
                snapshot(&b, opcode, masks[mi], cfg, ret);
            }
        }
    }
    return 0;
}
