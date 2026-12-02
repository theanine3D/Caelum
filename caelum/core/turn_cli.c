/* turn_cli.c - cross-check CLI for the turn layer (pso_turn.h).
 *
 * Reads one selector mode per line and, against a fixed two-card battle
 * (attacker = P0 SC, target = P1 SC), runs the full turn step:
 * resolve targets (49-mode) -> compute power -> attack each -> flush, then
 * prints the chosen targets, resulting HP, team damage and DetermineWinner.
 * tools/turncross.py compares it with tools/rules.py. Not part of the runtime.
 */
#include <stdio.h>
#include <string.h>
#include "pso_turn.h"

int main(void) {
    int mode, hits_in, defense, reduction, sh, intercept;
    while (scanf("%d %d %d %d %d %d", &mode, &hits_in, &defense, &reduction, &sh,
                 &intercept) == 6) {
        PsoModelBattle m;
        PsoTplan plan;
        int tg[PSO_T_MAX_TARGETS], nt, i, j, shields[2];
        memset(&m, 0, sizeof(m));
        memset(&plan, 0, sizeof(plan));
        plan.handle = 2;
        plan.slot_count = 0;
        plan.target_count = 0;
        m.card_count = 5;
        for (i = 0; i < 4; i++)
            for (j = 0; j < PSO_MODEL_BOARD_SLOTS; j++) m.players[i].board[j] = PSO_T_NONE;
        m.players[0].valid = 1; m.players[0].team = 0; m.players[0].sc = 0;
        m.players[1].valid = 1; m.players[1].team = 1; m.players[1].sc = 1;
        m.players[0].board[0] = 2;
        m.players[1].board[0] = 3;
        m.cards[0].owner = 0; m.cards[0].slot = 0; m.cards[0].instance_id = 0x0000;
        m.cards[0].type = 0; m.cards[0].species = 0x01;
        m.cards[0].cur_hp = 5; m.cards[0].max_hp = 5;
        m.cards[0].cur_ap = 6; m.cards[0].attack_mode = 1; m.cards[0].multiplier = 1;
        m.cards[1].owner = 1; m.cards[1].slot = 0; m.cards[1].instance_id = 0x0100;
        m.cards[1].type = 0; m.cards[1].species = 0x0A;
        m.cards[1].cur_hp = 10; m.cards[1].max_hp = 10;
        m.cards[1].status_count = 1; m.cards[1].status[0].opcode = 0x0B;
        m.cards[2].owner = 0; m.cards[2].slot = 1; m.cards[2].instance_id = 0x0001;
        m.cards[2].type = 0; m.cards[2].species = 0x01;
        m.cards[2].cur_hp = 5; m.cards[2].max_hp = 6; m.cards[2].pass_through = 1;
        m.cards[3].owner = 1; m.cards[3].slot = 1; m.cards[3].instance_id = 0x0101;
        m.cards[3].type = 0; m.cards[3].species = 0x01;
        m.cards[3].cur_hp = 4; m.cards[3].max_hp = 5; m.cards[3].incoming_power = 4;
        if (intercept) { m.cards[3].status_count = 1; m.cards[3].status[0].opcode = 0x39; }
        m.cards[4].owner = 0; m.cards[4].slot = 2; m.cards[4].instance_id = 0x0002;
        m.cards[4].base_ap = 2;
        m.cards[0].linked_count = 1; m.cards[0].linked[0] = 4;

        shields[0] = sh; shields[1] = sh;
        pso_turn_attack_mode(&m, 0, PSO_T_NONE, 1, PSO_T_NONE, &plan, mode, 0,
                             defense, 0, 0, hits_in, PSO_FX_POWER_NONE, reduction,
                             shields, tg, &nt);
        printf("%d %d", mode, nt);
        for (i = 0; i < nt; i++) printf(" %d", tg[i]);
        printf(" %d %d %d %d %d %d\n", m.cards[0].cur_hp, m.cards[1].cur_hp,
               m.cards[2].cur_hp, m.cards[3].cur_hp, m.stats_damage[0], pso_turn_winner(&m));
    }
    return 0;
}
