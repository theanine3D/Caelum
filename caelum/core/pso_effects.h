/* pso_effects.h - readable core: hand-written bits of effect semantics that sit
 * on top of the generated opcode table (pso_effect_table.h).
 *
 * - Effect 0x1D (a bulk cleanse) strips only a fixed set of status-effect codes;
 *   the 0x8047B404 table is a two-target FILTER (strip body / skip), and the
 *   strippable codes are the 13 below. All others are immune. Slots are scanned
 *   BACKWARDS (8 -> 0), so the removal order is observable.
 * - Effect 0x08 ("nullify big hits") is evaluated at TWO places with different
 *   thresholds: in ComputeAttackPower as `power > 6`, and in
 *   ComputeDamageComponents as `max(power - defence, 0) > 6`. Both run in one
 *   attack; record both rather than "fixing" the inconsistency.
 */
#ifndef PSO_EFFECTS_H
#define PSO_EFFECTS_H

#define PSO_CLEANSE_CODE_COUNT 13u

/* is `code` stripped by effect 0x1D? */
static inline int pso_effect_1d_strippable(unsigned code) {
    switch (code) {
    case 0x05: case 0x06: case 0x07: case 0x0A: case 0x0B:
    case 0x13: case 0x14: case 0x15: case 0x18: case 0x1A:
    case 0x1C: case 0x1E: case 0x2E:
        return 1;
    default:
        return 0;
    }
}

/* effect 0x08's two thresholds (keep both - they differ by when they run) */
static inline int pso_effect08_blocks_power(int power) { return power > 6; }
static inline int pso_effect08_blocks_damage_after_defense(int damage) { return damage > 6; }

/* Interception status-slot opcodes (ASCII), verified in
 * PSO3_Combat_ResolveInterceptor (0x80244318). The full selection is complex:
 * candidates are gathered across all players' cards and SCs, priority-flagged
 * ones win, otherwise a (die1+die2) % count dice pick selects one; a candidate
 * that is the attacker/source aborts the whole intercept. */
#define PSO_INTERCEPT_REDIRECT   ']'   /* redirect to a random other creature */
#define PSO_INTERCEPT_SAME_TEAM  'C'   /* SC/creature target on the same team */
#define PSO_INTERCEPT_SPECIFIC   ':'   /* intercept a specific target */
#define PSO_INTERCEPT_PHYSICAL   '9'   /* physical-attack case */
#define PSO_INTERCEPT_MULTI_DEF  ';'   /* only when target already has >1 defender */
#define PSO_INTERCEPT_IMMEDIATE  'v'   /* immediate intercept (returns at once) */

static inline int pso_intercept_opcode(char c) {
    return c == PSO_INTERCEPT_REDIRECT || c == PSO_INTERCEPT_SAME_TEAM ||
           c == PSO_INTERCEPT_SPECIFIC || c == PSO_INTERCEPT_PHYSICAL ||
           c == PSO_INTERCEPT_MULTI_DEF || c == PSO_INTERCEPT_IMMEDIATE;
}

#endif /* PSO_EFFECTS_H */
