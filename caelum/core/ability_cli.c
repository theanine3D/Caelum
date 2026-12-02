/* ability_cli.c - cross-check CLI for pso_turn_ability (pso_turn.h).
 *
 * Reads "mode opcode mag1 mag2 phase" per line and, on a fixed two-card battle,
 * resolves targets (49-mode) then applies one effect to each via the model's
 * effect wrapper; prints the chosen targets and the resulting HP/AP/TP/status
 * count so tools/abilitycross.py can compare with tools/rules.py.
 * Not part of the game runtime.
 */
#include <stdio.h>
#include <string.h>
#include "pso_turn.h"

int main(void) {
    int mode, opcode, mag1, mag2, phase;
    while (scanf("%d %d %d %d %d", &mode, &opcode, &mag1, &mag2, &phase) == 5) {
        PsoModelBattle m;
        PsoTplan plan;
        PsoFxStatus slot;
        int tg[PSO_T_MAX_TARGETS], nt, i, j;
        memset(&m, 0, sizeof(m));
        memset(&plan, 0, sizeof(plan));
        plan.handle = 1;
        memset(&slot, 0, sizeof(slot));
        slot.opcode = opcode;
        slot.src_card = 0x0000;
        m.card_count = 3;
        for (i = 0; i < 4; i++)
            for (j = 0; j < PSO_MODEL_BOARD_SLOTS; j++) m.players[i].board[j] = PSO_T_NONE;
        m.players[0].valid = 1; m.players[0].team = 0; m.players[0].sc = 0;
        m.players[1].valid = 1; m.players[1].team = 1; m.players[1].sc = 1;
        m.players[1].board[0] = 2;
        m.cards[0].owner = 0; m.cards[0].slot = 0; m.cards[0].instance_id = 0x0000;
        m.cards[0].card_id = 0x10; m.cards[0].type = 0; m.cards[0].species = 0x01;
        m.cards[0].cur_hp = 10; m.cards[0].max_hp = 10; m.cards[0].cur_ap = 3; m.cards[0].cur_tp = 4;
        m.cards[0].status_count = 1; m.cards[0].status[0].opcode = 0x0B;
        m.cards[1].owner = 1; m.cards[1].slot = 0; m.cards[1].instance_id = 0x0100;
        m.cards[1].card_id = 0x11; m.cards[1].type = 0; m.cards[1].species = 0x0A;
        m.cards[1].cur_hp = 10; m.cards[1].max_hp = 20; m.cards[1].cur_ap = 5; m.cards[1].cur_tp = 6;
        m.cards[1].hit_count = 1;
        m.cards[0].hit_count = 1;
        m.cards[2].owner = 1; m.cards[2].slot = 1; m.cards[2].instance_id = 0x0101;
        m.cards[2].card_id = 0x12; m.cards[2].type = 0; m.cards[2].species = 0x01;
        m.cards[2].cur_hp = 8; m.cards[2].max_hp = 8; m.cards[2].cur_ap = 2; m.cards[2].cur_tp = 1;
        m.cards[2].incoming_power = 3;

        pso_turn_ability(&m, 0, 1, PSO_T_NONE, &plan, mode, 0, &slot, mag1, mag2, opcode,
                         phase, tg, &nt);
        printf("%d %d", mode, nt);
        for (i = 0; i < nt; i++) printf(" %d", tg[i]);
        printf(" %d %d %d %d %d %d %d %d\n", m.cards[1].cur_hp, m.cards[1].cur_ap,
               m.cards[1].cur_tp, m.cards[1].status_count, m.cards[1].power,
               m.cards[1].hit_count, m.cards[1].ap_bonus, m.cards[1].tp_bonus);
    }
    return 0;
}
