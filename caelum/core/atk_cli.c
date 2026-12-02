/* atk_cli.c - cross-check CLI for the readable assist-power table
 * (pso_assist_power.h). Reads one scenario per stdin line:
 *
 *   type species cost mode team_count losses adjacent ap_total tp_total mult nc code...
 *
 * and prints "ap_bonus tp_bonus power". tools/atkcross.py drives it against
 * tools/rules.py. Not part of the game runtime.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pso_assist_power.h"

int main(void) {
    char line[512];
    while (fgets(line, sizeof(line), stdin)) {
        long f[12];
        int codes[16], nc, i, n = 0;
        char* tok = strtok(line, " \t\r\n");
        while (tok && n < 12) { f[n++] = strtol(tok, NULL, 0); tok = strtok(NULL, " \t\r\n"); }
        if (n < 12) continue;
        nc = (int)f[11];
        if (nc > 16) nc = 16;
        for (i = 0; i < nc; i++) {
            if (!tok) { codes[i] = 0; continue; }
            codes[i] = (int)strtol(tok, NULL, 0);
            tok = strtok(NULL, " \t\r\n");
        }
        {
            PsoAssistCard c;
            int dap = 0, dtp = 0, power, ap_total, tp_total;
            c.type = (int)f[0]; c.species = (int)f[1]; c.cost = (int)f[2];
            c.attack_mode = (int)f[3]; c.team_count = (int)f[4];
            c.team_loss_count = (int)f[5]; c.adjacent_allies = (int)f[6];
            pso_assist_stat_bonus(&c, codes, nc, &dap, &dtp);
            power = pso_attack_power_final(&c, (int)f[7], dap, (int)f[8], dtp,
                                           (int)f[9], codes, nc);
            pso_attack_totals(0, 10, (int)f[7], (int)f[8], 0, 0, 0, 0, 0, 0, 0, 0, 0,
                              (unsigned)f[10], 0, 0, &ap_total, &tp_total);
            printf("%d %d %d %d %d\n", dap, dtp, power, ap_total, tp_total);
        }
    }
    return 0;
}
