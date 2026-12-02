/* ab_cli.c - cross-check CLI for the movement ability predicates
 * (pso_abilities.h). Reads one scenario per stdin line:
 *
 *   nlive live... nrec rec... nassist assists... is_item owner_sc_has_0x24
 *
 * and prints "pass_through can_enter_occupied". tools/abcross.py drives it
 * against tools/rules.py. Not part of the game runtime.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pso_abilities.h"

int main(void) {
    char line[1024];
    while (fgets(line, sizeof(line), stdin)) {
        int v[64], n = 0, i = 0, k, nn;
        int live[16], rec[16], ass[16];
        PsoAbilityCtx c;
        char* tok = strtok(line, " \t\r\n");
        while (tok && n < 64) { v[n++] = (int)strtol(tok, NULL, 0); tok = strtok(NULL, " \t\r\n"); }
        if (n < 2) continue;
        nn = v[i++]; if (nn > 16) nn = 16;
        c.live = live; c.nlive = nn;
        for (k = 0; k < nn; k++) live[k] = v[i++];
        nn = v[i++]; if (nn > 16) nn = 16;
        c.record = rec; c.nrec = nn;
        for (k = 0; k < nn; k++) rec[k] = v[i++];
        nn = v[i++]; if (nn > 16) nn = 16;
        c.assists = ass; c.nassist = nn;
        for (k = 0; k < nn; k++) ass[k] = v[i++];
        c.is_item = v[i++];
        c.owner_sc_has_0x24 = v[i++];
        printf("%d %d\n", pso_ab_pass_through(&c), pso_ab_can_enter_occupied(&c));
    }
    return 0;
}
