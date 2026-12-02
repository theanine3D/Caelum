/* pso_status_revert.h - readable core: reverting a status slot's stat delta.
 *
 * PSO3_CardAbility_RemoveEffect (0x80243924), decompile-verified. When a status
 * slot expires (or is overwritten) the engine clears the slot and, if the slot
 * recorded a stat delta (flags bit 0x02), undoes it on the live card:
 *
 *   opcode 0x62        AP -= mag          (clamped at 0)
 *   opcode 0x54        AP -= mag          (the "best 0x54 slot" search returns 0)
 *   opcode 0x55        TP -= mag
 *   opcode 0x6F        AP += mag
 *   opcode 0x63        TP -= mag          (0x63..0x6E, but the engine guards
 *                                          `opcode < 100`, so only 0x63 qualifies)
 *   opcode 0x70        TP += mag
 *   opcode 0x0C        swap AP/TP back
 *   opcode 0x0D        swap AP/HP back (HP = AP, AP = old HP)
 *
 * The mag is clamped to [-99, 99] and the card's AP/TP/HP are read through the
 * same clamp before the arithmetic. The 0x54/0x55 cases rely on
 * PSO3_Card_FindBestStatusSlot (0x802364D8) which, as shipped, ALWAYS returns 0
 * (the loop fills its local but the function still `return 0`), so they take the
 * no-match path. The engine runs `PSO3_Struct10_Clear` on the slot first and a
 * stat-change notification; this helper only reverts (the caller clears).
 */
#ifndef PSO_STATUS_REVERT_H
#define PSO_STATUS_REVERT_H

#include "pso_effect_apply.h"   /* PsoFxCard + pso_fx_set_hp */

static inline void pso_status_revert_delta(PsoFxCard* c, unsigned opcode, int param, int flags) {
    int s, ap, tp, hp;
    if (!(flags & 2)) return;                 /* no delta was recorded */
    s  = param;  if (s > 99) s = 99;   else if (s < -99) s = -99;
    ap = c->cur_ap; if (ap > 99) ap = 99; else if (ap < -99) ap = -99;
    tp = c->cur_tp; if (tp > 99) tp = 99; else if (tp < -99) tp = -99;
    hp = c->cur_hp; if (hp > 99) hp = 99; else if (hp < -99) hp = -99;

    if (opcode == 0x62) {
        c->cur_ap = ap - s; if (c->cur_ap < 0) c->cur_ap = 0;
    } else if (opcode < 0x62) {
        if (opcode == 0x54) {
            c->cur_ap = ap - s; if (c->cur_ap < 0) c->cur_ap = 0;
        } else if (opcode < 0x54) {
            if (opcode == 0x0D) {
                if (ap != hp) { pso_fx_set_hp(c, ap, 1); c->cur_ap = hp; }
            } else if (opcode == 0x0C) {
                c->cur_ap = tp; c->cur_tp = ap;
            }
        } else if (opcode == 0x55) {
            c->cur_tp = tp - s; if (c->cur_tp < 0) c->cur_tp = 0;
        }
    } else if (opcode == 0x6F) {
        c->cur_ap = ap + s; if (c->cur_ap < 0) c->cur_ap = 0;
    } else if (opcode < 0x6F) {
        if (opcode < 100) { c->cur_tp = tp - s; if (c->cur_tp < 0) c->cur_tp = 0; }
    } else if (opcode == 0x70) {
        c->cur_tp = tp + s; if (c->cur_tp < 0) c->cur_tp = 0;
    }
}

#endif /* PSO_STATUS_REVERT_H */
