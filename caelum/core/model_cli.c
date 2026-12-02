/* model_cli.c - cross-check CLI for the unified model's attack path.
 *
 * Reads "P H D K S R" lines (attacker power, target HP, defense, hit count,
 * shield pool for both teams, damage reduction), builds a two-card
 * PsoModelBattle, runs pso_model_attack (model -> PsoFxBattle ->
 * pso_simulate_attack -> write-back) and prints the result so tools/modelcross.py
 * can compare it against tools/rules.py. Exercises the fx materializer end to
 * end. Not part of the game runtime.
 */
#include <stdio.h>
#include <string.h>
#include "pso_model.h"

int main(void) {
    int P, H, D, K, S, R;
    while (scanf("%d %d %d %d %d %d", &P, &H, &D, &K, &S, &R) == 6) {
        PsoModelBattle m;
        PsoHitResult log[8];
        int ti = 1, shields[2] = {0, 0}, hits, i;
        memset(&m, 0, sizeof(m));
        m.card_count = 2;
        m.players[0].valid = 1; m.players[0].team = 0; m.players[0].sc = 0;
        m.players[1].valid = 1; m.players[1].team = 1; m.players[1].sc = 1;
        m.cards[0].owner = 0; m.cards[0].slot = 0; m.cards[0].instance_id = 0x0000;
        m.cards[0].cur_hp = 5; m.cards[0].max_hp = 5; m.cards[0].power = P;
        m.cards[1].owner = 1; m.cards[1].slot = 0; m.cards[1].instance_id = 0x0100;
        m.cards[1].cur_hp = H; m.cards[1].max_hp = H;
        shields[0] = S; shields[1] = S;

        hits = pso_model_attack(&m, 0, &ti, D, 1, 1, K, P, R, shields, log, 8);
        printf("%d %d %d %d\n", hits, ti, m.cards[1].cur_hp, m.cards[1].last_damage);
        for (i = 0; i < hits && i < 8; i++)
            printf("%d %d\n", log[i].damage, log[i].destroyed);
    }
    return 0;
}
