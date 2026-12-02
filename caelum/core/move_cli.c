/* move_cli.c - cross-check CLI for pso_move.h (move points + step cost).
 *
 * One scenario per stdin line:
 *   base_mv step_base step_extra nstatus (op param rank)... nassist (code)...
 *
 * Prints "move_points step_cost". tools/movecross.py drives it against
 * tools/rules.py. Not part of the game runtime.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pso_move.h"

int main(void) {
    char line[1024];
    while (fgets(line, sizeof(line), stdin)) {
        int v[256], n = 0, i = 0, k, ns, na, assists[8];
        PsoStatusSlot slots[9], w;
        int base_mv, step_base, step_extra, has6a = 0, b6a = 0, has40 = 0, o40 = 0;
        char* tok = strtok(line, " \t\r\n");
        while (tok && n < 256) { v[n++] = (int)strtol(tok, NULL, 0); tok = strtok(NULL, " \t\r\n"); }
        if (n < 4) continue;
        base_mv = v[i++]; step_base = v[i++]; step_extra = v[i++];
        ns = v[i++]; if (ns > 9) ns = 9;
        memset(slots, 0, sizeof(slots));
        for (k = 0; k < ns; k++) {
            int op = v[i++], pr = v[i++], rk = v[i++];
            slots[k].opcode = (uint8_t)op;
            pso_be16_put(slots[k].param_be, pr);
            slots[k].rank = (int8_t)rk;
        }
        na = v[i++]; if (na > 8) na = 8;
        for (k = 0; k < na; k++) assists[k] = v[i++];
        if (pso_status_query(slots, ns, 0x6A, 1, &w, NULL) >= 0) { has6a = 1; b6a = pso_status_param(&w); }
        if (pso_status_query(slots, ns, 0x40, 1, &w, NULL) >= 0) { has40 = 1; o40 = pso_status_param(&w); }
        printf("%d %d\n",
               pso_move_points(base_mv, b6a, has6a, o40, has40, assists, na),
               pso_step_cost(slots, ns, step_base, step_extra));
    }
    return 0;
}
