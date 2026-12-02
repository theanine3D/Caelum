/* pso_magnitude_eval.h - readable core: the magnitude-expression evaluator.
 *
 * Mirrors PSO3_CardAbility_ParseMagnitude (0x80249690) as reconstructed in
 * tools/rules.py: eval_magnitude(). A single left-to-right accumulator with a
 * one-token operator delay (NOT precedence). The tokenizer mirrors
 * PSO3_MagnitudeExpr_NextToken (0x802494BC): identifiers are lowercase runs that
 * must match the 39-entry variable table (pso_magnitude.h); unknown identifiers
 * are silently skipped. Only '+' '-' '*' '/' '//' and decimal digits appear.
 *
 * `varfn(index, user)` supplies a variable's value by its table index (0 when the
 * caller has no value). The result's dice_dependent flag is set when a
 * die-valued token ('d' index 1 or 'dc' index 11 - rules.py DICE_INDICES) occurs.
 *
 * The arithmetic is 32-bit signed with wraparound; division uses single
 * precision and rounds '/' half-up, '//' down, and yields 0 on divide-by-zero.
 */
#ifndef PSO_MAGNITUDE_EVAL_H
#define PSO_MAGNITUDE_EVAL_H

#include <math.h>

#include "pso_magnitude.h"

#define PSO_MAG_DICE_D   1   /* index of 'd'  */
#define PSO_MAG_DICE_DC 11   /* index of 'dc' */

typedef int (*PsoMagVarFn)(int token_index, void* user);

typedef struct {
    int value;
    int dice_dependent;
} PsoMagResult;

/* 32-bit signed wraparound */
static inline int pso_mag_i32(unsigned x) {
    return (x & 0x80000000u) ? (int)(x - 0x80000000u) + (int)0x80000000u : (int)x;
}

/* operator codes match PSO3_MagnitudeExpr_NextToken: 3 -, 4 +, 5 /, 6 //, 7 * */
static inline int pso_mag_apply(int acc, int cur, int op) {
    switch (op) {
    case 3: return (int)((unsigned)acc - (unsigned)cur);
    case 4: return (int)((unsigned)acc + (unsigned)cur);
    case 5:
        if (cur == 0) return 0;
        return (int)floorf((float)((float)acc / (float)cur) + 0.5f);
    case 6:
        if (cur == 0) return 0;
        return (int)floorf((float)((float)acc / (float)cur));
    case 7: return (int)((unsigned)acc * (unsigned)cur);
    default: return cur;
    }
}

static inline PsoMagResult pso_mag_eval(const char* expr, PsoMagVarFn varfn, void* user) {
    PsoMagResult r;
    int acc = 0, cur = 0, op = 0, dice = 0;
    const char* p = expr;
    if (!p) { r.value = 0; r.dice_dependent = 0; return r; }

    while (*p) {
        char c = *p;
        if (c == '+') { cur = pso_mag_apply(acc, cur, op); acc = cur; op = 4; cur = 0; p++; }
        else if (c == '-') { cur = pso_mag_apply(acc, cur, op); acc = cur; op = 3; cur = 0; p++; }
        else if (c == '*') { cur = pso_mag_apply(acc, cur, op); acc = cur; op = 7; cur = 0; p++; }
        else if (c == '/') {
            int o = 5;
            p++;
            if (*p == '/') { o = 6; p++; }
            cur = pso_mag_apply(acc, cur, op); acc = cur; op = o; cur = 0;
        } else if (c == ' ') {
            p++;
        } else if (c >= '0' && c <= '9') {
            int num = 0;
            while (*p >= '0' && *p <= '9') { num = num * 10 + (*p - '0'); p++; }
            cur = num;
        } else if (c >= 'a' && c <= 'z') {
            char word[8];
            int n = 0;
            while (*p >= 'a' && *p <= 'z' && n < 7) { word[n++] = *p; p++; }
            while (*p >= 'a' && *p <= 'z') p++;
            word[n] = 0;
            int idx = pso_mag_token_index(word);
            if (idx >= 0) {
                if (idx == PSO_MAG_DICE_D || idx == PSO_MAG_DICE_DC) dice = 1;
                cur = varfn ? varfn(idx, user) : 0;
            }
        } else {
            p++;
        }
    }
    r.value = pso_mag_apply(acc, cur, op);
    r.dice_dependent = dice;
    return r;
}

#endif /* PSO_MAGNITUDE_EVAL_H */
