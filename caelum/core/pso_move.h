/* pso_move.h - readable core: movement allowance and step cost.
 *
 * PSO3_Card_GetMovePoints (0x8027469C): allowance = (s8)record[+0x57] (the MV
 * stat); effect 0x6A adds its param, effect 0x40 overrides with its param,
 * clamped up to 0; then the assist list is scanned - effect 0x35 pins the result
 * to 1 (returns immediately), effect 0x1B forces 9, else the hard cap is 9.
 *
 * PSO3_Pathfind_StepCost: for each of the 9 status slots, opcode 0x12 sets the
 * cost to 0, 0x15 adds 1, 0x28 multiplies by the slot param; then an extra term
 * is added and the result is clamped to [0, 99]. QUIRK: when the slot array is
 * NULL the base is returned unchanged - the extra term is NOT added.
 */
#ifndef PSO_MOVE_H
#define PSO_MOVE_H

#include "pso_status.h"

/* Move allowance. `bonus_6a`/`override_40` come from a type-1 (max param)
 * QueryAbility; pass has_* = 0 when the effect is absent. `assist_codes` is the
 * rebuilt assist effect-code list (may be NULL). */
static inline int pso_move_points(int base_mv, int bonus_6a, int has_bonus_6a,
                                  int override_40, int has_override_40,
                                  const int* assist_codes, int assist_count) {
    int v = base_mv, force9 = 0, i;
    if (has_bonus_6a) v += bonus_6a;
    if (has_override_40) v = override_40;
    if (v < 0) v = 0;
    for (i = 0; i < assist_count; i++) {
        int c = assist_codes[i];
        if (c == 0x35) return 1;
        if (c < 0x35 && c == 0x1b) force9 = 1;
    }
    if (force9) return 9;
    if (v > 9) v = 9;
    return v;
}

/* Per-step cost given the moving card's status slots. */
static inline int pso_step_cost(const PsoStatusSlot* slots, int count, int base, int extra) {
    int v = base, i;
    if (!slots) return base;                       /* quirk: extra is not added */
    for (i = 0; i < count; i++) {
        unsigned op = slots[i].opcode;
        if (op == 0x15)      v += 1;
        else if (op == 0x12) v = 0;
        else if (op == 0x28) v = v * pso_status_param(&slots[i]);
    }
    v += extra;
    if (v > 99) v = 99;
    if (v < 0) v = 0;
    return v;
}

#endif /* PSO_MOVE_H */
