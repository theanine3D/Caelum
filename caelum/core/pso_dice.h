/* pso_dice.h - readable core: the EP3 turn-dice modifiers.
 *
 * A player's two dice live at player+0x58 / +0x59 (signed bytes). Before a roll
 * is used, every active assist effect code is applied to EACH die, then each die
 * is capped at 9 - see PSO3_Dice_ApplyModifiers (0x8023AB3C). The modifier is
 * applied ONLY when the die is > 0.
 *
 * Effect codes (assist list):
 *   1    halve, rounded up    ((die + 1) >> 1)
 *   2    +1
 *   3    force 5
 *   0x49 force 6
 *   else no change
 *
 * The dice themselves come from PSO3_Dice_Roll (0x8023C6A4): face = RandBelow(n)+1,
 * and the usable value is the SUM of the two dice.
 */
#ifndef PSO_DICE_H
#define PSO_DICE_H

#define PSO_DICE_MAX 9

/* apply one assist effect code to a die value (0/negative dice are unchanged) */
static inline int pso_dice_apply_modifier(int die, int code) {
    if (die <= 0) return die;
    switch (code) {
    case 1:    return (die + 1) >> 1;   /* halve, rounded up */
    case 2:    return die + 1;
    case 3:    return 5;
    case 0x49: return 6;
    default:   return die;
    }
}

/* the final cap applied to every die after all modifiers (only caps the top) */
static inline int pso_dice_clamp(int die) {
    return die < PSO_DICE_MAX ? die : PSO_DICE_MAX;
}

#endif /* PSO_DICE_H */
