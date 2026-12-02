/* pso_rng.h - readable core: the two randomness cores.
 *
 * The game has two independent RNG streams (see pso_ep3_rng.md):
 *
 *  - the C runtime `rand` (0x80346500), an MSVC LCG used by the AI (its
 *    behaviour-probability gates and weighted card picks) and the rules-menu /
 *    item-drop seeds. Ported as PsoCRand, including PSO3_Rand_ShuffledIndices
 *    (0x80269DF4) and its documented quirk.
 *  - the V2/LFG stream (pso_v2.h) that drives the battle dice; PsoDice wraps a
 *    rand01() source so a seeded stream reproduces a battle (mirrors rules.py's
 *    Dice class).
 *
 * Both mirror tools/rules.py: CRand / Dice. The dice use pso_dice_apply_modifier
 * (pso_dice.h).
 */
#ifndef PSO_RNG_H
#define PSO_RNG_H

#include <stdint.h>
#include "pso_dice.h"

/* --- the C runtime rand (0x80346500) -------------------------------------- */
typedef struct { uint32_t state; } PsoCRand;

static inline PsoCRand pso_crand_init(uint32_t seed) {
    PsoCRand c; c.state = seed; return c;
}

/* state = state*0x41C64E6D + 0x3039 (mod 2^32); returns (state>>16) & 0x7FFF */
static inline int pso_crand_rand(PsoCRand* c) {
    c->state = c->state * 0x41C64E6Du + 0x3039u;
    return (int)((c->state >> 16) & 0x7FFFu);
}

static inline double pso_crand_rand01(PsoCRand* c) {
    return (double)pso_crand_rand(c) / 32768.0;
}

static inline int pso_crand_rand_below(PsoCRand* c, int n) {
    return n > 0 ? (int)(n * pso_crand_rand01(c)) : 0;
}

/* PSO3_Rand_ShuffledIndices (0x80269DF4): Fisher-Yates, but the swap target is
 * drawn in [0, count-1] every step (the full count, not the shrinking index), so
 * the shuffle is NOT uniform - a shipped quirk. The multiplier is exactly
 * 1/32768 (DOL 0x805835D8). */
static inline void pso_crand_shuffled_indices(PsoCRand* c, int count, int* out) {
    int i;
    for (i = 0; i < count; i++) out[i] = i;
    for (i = count - 1; i >= 1; i--) {
        int j = (int)(count * pso_crand_rand01(c));
        if (j >= count) j = count - 1;
        if (j < 0) j = 0;
        if (i != j) { int t = out[i]; out[i] = out[j]; out[j] = t; }
    }
}

/* --- the turn-dice roller -------------------------------------------------- */
/* rand01() supplies a float in [0,1); in the port this is the LFG/V2 stream
 * (pso_v2.h) via RandBelow, or the CRand stream for a replay. */
typedef struct {
    double (*rand01)(void* user);
    void* user;
    int draws;
    int last_d1, last_d2;   /* the ordered result (after swap) */
} PsoDice;

static inline PsoDice pso_dice_init(double (*rand01)(void*), void* user) {
    PsoDice d; d.rand01 = rand01; d.user = user; d.draws = 0; d.last_d1 = d.last_d2 = 0;
    return d;
}

static inline int pso_dice_rand_below(PsoDice* d, int n) {
    d->draws++;
    return n > 0 ? (int)(n * d->rand01(d->user)) : 0;
}

/* Two independent rolls in [dmin,dmax]; `modifiers` are per-die assist codes;
 * `plus_one` = the 0x48 dice-plus-one trait (d1 only); a non-zero assist rule
 * may swap which die is primary. Each die is clamped to [1,9]. Mirrors
 * rules.py Dice.roll_turn (old name PSO3_Player_RollTurnDice 0x8023B874). */
static inline void pso_dice_roll_turn(PsoDice* d, int dmin, int dmax, int swap,
                                      const int* modifiers, int nmod,
                                      int plus_one, int team_bonus) {
    int span = dmax - dmin + 1, i;
    int d1 = pso_dice_rand_below(d, span) + dmin;
    int d2 = pso_dice_rand_below(d, span) + dmin;
    for (i = 0; i < nmod; i++) {
        int code = modifiers[i];
        if (code == 1 || code == 2 || code == 3 || code == 0x49) {
            if (d1 > 0) d1 = pso_dice_apply_modifier(d1, code);
            if (d2 > 0) d2 = pso_dice_apply_modifier(d2, code);
        }
    }
    if (plus_one) d1 += 1;
    d1 += team_bonus; d2 += team_bonus;
    if (d1 < 1) d1 = 1; if (d1 > PSO_DICE_MAX) d1 = PSO_DICE_MAX;
    if (d2 < 1) d2 = 1; if (d2 > PSO_DICE_MAX) d2 = PSO_DICE_MAX;
    d->last_d1 = swap ? d2 : d1;
    d->last_d2 = swap ? d1 : d2;
}

/* The AI probability gate (`PSO3_AI_ScoreWeighted_F/G/H` 0x8025BAFC/0x8025BEF4/
 * 0x8025C0D4): `rand01() < 0.01*weight`, i.e. the behaviour weights are percent
 * chances (200 = always, 0 = never). Mirrors rules.py weighted_roll; the 0.01
 * scale is a float32 constant (DOL 0x8058348C), so the product is rounded to
 * single precision before the compare. */
static inline int pso_weighted_roll(int weight, double (*rand01)(void*), void* u) {
    float k2 = (float)(0.01f * (float)weight);   /* f32(0.01f * weight) */
    return rand01(u) < (double)k2;
}

/* The AI roulette-wheel pick (rules.py weighted_pick): sum the weights, draw
 * `int(total * rand01())`, and return the first bucket whose cumulative sum
 * EXCEEDS the roll (strict `<`). A total below 1 returns 0. */
static inline int pso_weighted_pick(const int* weights, int n, double (*rand01)(void*), void* u) {
    int total = 0, i, cum = 0, roll;
    for (i = 0; i < n; i++) total += weights[i];
    if (total < 1) return 0;
    roll = (int)(total * rand01(u));
    for (i = 0; i < n; i++) {
        cum += weights[i];
        if (roll < cum) return i;
    }
    return n - 1;
}

#endif /* PSO_RNG_H */
