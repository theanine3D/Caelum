/* rng_cli.c - cross-check CLI for the readable randomness core (pso_rng.h).
 *
 * Prints a deterministic stream from the C runtime LCG (PsoCRand) and the turn
 * dice (PsoDice). tools/rngcross.py reproduces the identical text with
 * tools/rules.py's CRand/Dice and compares. Not part of the game runtime.
 */
#include <stdio.h>
#include "pso_rng.h"

static double crand01(void* u) { return pso_crand_rand01((PsoCRand*)u); }

int main(void) {
    PsoCRand cr = pso_crand_init(0x12345678u);
    PsoDice d;
    int out[10], i;

    printf("rand");
    for (i = 0; i < 16; i++) printf(" %d", pso_crand_rand(&cr));
    printf("\n");

    printf("below");
    for (i = 0; i < 8; i++) printf(" %d", pso_crand_rand_below(&cr, 6));
    printf("\n");

    pso_crand_shuffled_indices(&cr, 10, out);
    printf("shuf");
    for (i = 0; i < 10; i++) printf(" %d", out[i]);
    printf("\n");

    d = pso_dice_init(crand01, &cr);
    {
        static const int m1[1] = { 1 };
        static const int m23[2] = { 2, 3 };
        static const int m49[1] = { 0x49 };
        static const int m12[2] = { 1, 2 };
        pso_dice_roll_turn(&d, 1, 6, 0, NULL, 0, 0, 0);   printf("roll %d %d\n", d.last_d1, d.last_d2);
        pso_dice_roll_turn(&d, 1, 6, 0, m1, 1, 0, 0);     printf("roll %d %d\n", d.last_d1, d.last_d2);
        pso_dice_roll_turn(&d, 1, 6, 0, m23, 2, 0, 0);    printf("roll %d %d\n", d.last_d1, d.last_d2);
        pso_dice_roll_turn(&d, 1, 6, 0, m49, 1, 0, 0);    printf("roll %d %d\n", d.last_d1, d.last_d2);
        pso_dice_roll_turn(&d, 1, 6, 0, NULL, 0, 1, 0);   printf("roll %d %d\n", d.last_d1, d.last_d2);
        pso_dice_roll_turn(&d, 1, 6, 0, NULL, 0, 0, 2);   printf("roll %d %d\n", d.last_d1, d.last_d2);
        pso_dice_roll_turn(&d, 1, 6, 1, NULL, 0, 0, 0);   printf("roll %d %d\n", d.last_d1, d.last_d2);
        pso_dice_roll_turn(&d, 1, 6, 0, m12, 2, 1, 1);    printf("roll %d %d\n", d.last_d1, d.last_d2);
    }

    /* AI weighted gate + roulette pick, on a fresh LCG stream */
    {
        PsoCRand w = pso_crand_init(0x0BADF00Du);
        static const int wts[6] = { 50, 30, 10, 5, 3, 2 };
        static const int zero[2] = { 0, 0 };
        int i;
        printf("gate");
        for (i = 0; i < 10; i++) printf(" %d", pso_weighted_roll(50, crand01, &w));
        for (i = 0; i < 3; i++) printf(" %d", pso_weighted_roll(0, crand01, &w));
        for (i = 0; i < 3; i++) printf(" %d", pso_weighted_roll(200, crand01, &w));
        printf("\n");
        printf("pick");
        for (i = 0; i < 16; i++) printf(" %d", pso_weighted_pick(wts, 6, crand01, &w));
        printf("\n");
        printf("pick0 %d\n", pso_weighted_pick(zero, 2, crand01, &w));
    }
    return 0;
}
