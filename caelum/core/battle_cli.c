/* battle_cli.c - cross-check CLI for pso_battle.h (DetermineWinner).
 * One scenario per stdin line:
 *   a_lost b_lost a_hp b_hp a_kills b_kills a_dmg b_dmg
 * Prints 0 (team A), 1 (team B) or 2 (tie -> dice-off). tools/battlecross.py
 * drives it against tools/rules.py. Not part of the game runtime.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pso_battle.h"

int main(void) {
    char line[256];
    while (fgets(line, sizeof(line), stdin)) {
        int v[8], n = 0;
        PsoTeamScore a, b;
        char* tok = strtok(line, " \t\r\n");
        while (tok && n < 8) { v[n++] = (int)strtol(tok, NULL, 0); tok = strtok(NULL, " \t\r\n"); }
        if (n < 8) continue;
        a.sc_losses = v[0]; a.sc_hp_total = v[2]; a.kills_dealt = v[4]; a.damage_dealt = v[6];
        b.sc_losses = v[1]; b.sc_hp_total = v[3]; b.kills_dealt = v[5]; b.damage_dealt = v[7];
        printf("%d\n", pso_battle_decide(&a, &b));
    }
    return 0;
}
