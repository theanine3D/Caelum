/* mag_eval_cli.c - stdin -> magnitude evaluations, for cross-checking the C
 * evaluator against tools/rules.py on the shipped card data.
 *
 * Reads one magnitude expression per line and prints "<value> <dice>". Uses the
 * deterministic variable function varfn(index) = index + 1 so the Python side can
 * reproduce it with `lambda name: MAG_INDEX[name] + 1`.
 */
#include <stdio.h>
#include <string.h>

#include "pso_magnitude_eval.h"

static int varfn(int token_index, void* user) {
    (void)user;
    return token_index + 1;
}

int main(void) {
    char line[512];
    while (fgets(line, sizeof(line), stdin)) {
        size_t n = strlen(line);
        PsoMagResult r;
        while (n && (line[n - 1] == '\n' || line[n - 1] == '\r')) line[--n] = 0;
        r = pso_mag_eval(line, varfn, NULL);
        printf("%d %d\n", r.value, r.dice_dependent);
    }
    return 0;
}
