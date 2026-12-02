/* pso_effect_apply.h - readable core: the 96-opcode ability effect dispatcher.
 *
 * Faithful C port of PSO3_CardEffect_Apply (0x802461CC), the master effect
 * dispatcher, mirroring tools/rules.py: apply_effect() and its helpers. It is
 * the piece the whole card set runs through: every ability slot's effect opcode
 * is handed here with a phase mask, and the case mutates the target card.
 *
 * Phase masks (the ability trigger's phase): 1 attack-power, 2 final-power,
 * 4 direct state change, 8/0x10 defence, 0x20/0x40 incoming power. The function
 * first applies the global guards, then dispatches on the opcode.
 *
 * This module carries its own small mutable battle model (PsoFxBattle /
 * PsoFxCard / PsoFxStatus) so the dispatcher is unit-testable and can be
 * cross-checked against rules.py without the recompiled game. The engine's
 * hand/deck operations (opcodes 0x11/0x23/0x2D) and the 0x1b silence guard are
 * representable but modelled simply (a hand count, a callback), matching the
 * harness; the arithmetic and stat cases are exact.
 */
#ifndef PSO_EFFECT_APPLY_H
#define PSO_EFFECT_APPLY_H

#include <math.h>

#define PSO_FX_MAX_CARDS       16
#define PSO_FX_MAX_TARGETS     8
#define PSO_FX_MAX_STATUS      9
#define PSO_FX_MAX_REC_OPCODES 8
#define PSO_FX_MAX_LINKED      8
#define PSO_FX_MAX_ASSIST      16
#define PSO_FX_NONE            (-1)

typedef struct {
    int opcode;      /* effect code (slot->eff) */
    int duration;
    int flags;       /* bit1 => a stat delta was already recorded */
    int src_slot;    /* source ability-slot index */
    int src_card;    /* source card instance id */
    int mag;         /* magnitude (rules.py slot.mag) */
    int mag_applied; /* clamped magnitude actually applied */
    int related;     /* related card instance id */
    int extra;       /* extra */
    int rank;
} PsoFxStatus;

typedef struct {
    int owner;                       /* player index 0..3 */
    int slot;                        /* 0 = SC, 1..8 = board */
    int instance_id;
    int card_id;                     /* record id */
    int type;                        /* record.type: 0/1 SC (Hunter/Arkz), 2 item, 3 creature */
    int species;                     /* record.species */
    int cost;                        /* record.cost */
    int flags;                       /* card+0x50 (bit0/bit1 used here) */
    int guard_flags;                 /* card+0x15C bit array (PSO3_BitSet_Test reads its word at +0x164) */
    int atk_flags;                   /* card+0x80: the attack record's flag word (PSO3_BitSet_*At24(card+0x5C)):
                                        0x10 freeze AP total, 0x20 freeze TP total, 0x100 +5 power */
    int cur_hp, max_hp;
    int cur_ap, cur_tp;
    int base_ap, base_tp;            /* record base stats (linked-combo fold) */
    int ap_bonus, tp_bonus;
    int ap_total, tp_total;
    int power;                       /* +0x5F computed attack power */
    int hit_count;
    int attack_mode;                 /* 1 = physical, 2 = technique */
    int multiplier;                  /* +0x79 attack-power multiplier */
    int owner_flag;                  /* item card has an owning SC */
    int x, y;
    int incoming_power;              /* +0x163 damage-in channel */
    int defence_value, defence_bonus;
    int last_damage;                 /* +0x1F2 (set by apply_one_hit) */
    int defence_count;               /* +0x15F (interception 0x3B) */
    int linked_count;                /* combo/attached cards (+0x64) */
    int linked[PSO_FX_MAX_LINKED];
    int rec_opcodes[PSO_FX_MAX_REC_OPCODES];  /* the DEFINITION's ability opcodes */
    int rec_opcode_count;
    PsoFxStatus status[PSO_FX_MAX_STATUS];
    int status_count;
    int targets[PSO_FX_MAX_TARGETS];  /* declared targets (card indices) */
    int target_count;
} PsoFxCard;

typedef struct {
    PsoFxCard cards[PSO_FX_MAX_CARDS];
    int card_count;
    int team[4];                      /* player index -> team (0/1) */
    int player_valid[4];
    int sc[4];                        /* card index or PSO_FX_NONE */
    int board[4][8];                  /* card indices or PSO_FX_NONE */
    int team_shield[2];
    int pool1[4], pool2[4];
    int hand_count[4];
    int assist_codes[4][PSO_FX_MAX_ASSIST];
    int assist_count[4];
    int team_loss_count[2];
    int stats_damage[2];              /* battle.stats['damage'] per team */
    int stats_kills[2];               /* battle.stats['kills'] per team */
    /* optional 0x1b silence guard (rules.py models it off) */
    int (*source_suppressed)(void* u, const PsoFxStatus* slot, int target);
    void* ss_user;
} PsoFxBattle;

/* --- helpers (the signed-char clamps and the HP store) -------------------- */

/* rules.py _c99: magnitudes are stored in a signed char, and the engine clamps
 * to [-99, 99] rather than wrapping. */
static inline int pso_fx_c99(int v) {
    if (v <= -100) return -99;
    if (v >= 100) return 99;
    return v;
}

/* rules.py _set_hp(card, v, raise_max). Returns cur_hp < 1 (a kill). */
static inline int pso_fx_set_hp(PsoFxCard* c, int v, int raise_max) {
    if (raise_max && c->max_hp < v) c->max_hp = v;
    if (v < 0) v = 0;
    if (v > c->max_hp) v = c->max_hp;
    c->cur_hp = v;
    return c->cur_hp < 1;
}

static inline int pso_fx_all_cards(const PsoFxBattle* b, int idx[PSO_FX_MAX_CARDS]) {
    int p, i, n = 0;
    for (p = 0; p < 4; p++) {
        if (!b->player_valid[p]) continue;
        if (b->sc[p] != PSO_FX_NONE) idx[n++] = b->sc[p];
        for (i = 0; i < 8; i++)
            if (b->board[p][i] != PSO_FX_NONE) idx[n++] = b->board[p][i];
    }
    return n;
}

/* PSO3_Board_CountSameCardId (0x8024D16C) */
static inline int pso_fx_count_same_card_id(const PsoFxBattle* b, int card_id, int exclude_instance) {
    int idx[PSO_FX_MAX_CARDS], n = pso_fx_all_cards(b, idx), i, c = 0;
    for (i = 0; i < n; i++)
        if (b->cards[idx[i]].card_id == card_id &&
            b->cards[idx[i]].instance_id != exclude_instance) c++;
    return c;
}

/* PSO3_Board_CountMatchingAllPlayers (0x8024D308): the DEFINITION carries the opcode */
static inline int pso_fx_count_effect_in_play(const PsoFxBattle* b, int opcode) {
    int idx[PSO_FX_MAX_CARDS], n = pso_fx_all_cards(b, idx), i, k, c = 0;
    for (i = 0; i < n; i++) {
        const PsoFxCard* card = &b->cards[idx[i]];
        for (k = 0; k < card->rec_opcode_count; k++)
            if (card->rec_opcodes[k] == opcode) { c++; break; }
    }
    return c;
}

static inline int pso_fx_max_channel(const PsoFxBattle* b) {
    int idx[PSO_FX_MAX_CARDS], n = pso_fx_all_cards(b, idx), i, m = 0;
    for (i = 0; i < n; i++)
        if (b->cards[idx[i]].incoming_power > m) m = b->cards[idx[i]].incoming_power;
    return m;
}

static inline void pso_fx_return_to_hand(PsoFxBattle* b, int card) {
    int p = b->cards[card].owner, i;
    if (b->sc[p] == card) { b->sc[p] = PSO_FX_NONE; return; }
    for (i = 0; i < 8; i++) if (b->board[p][i] == card) { b->board[p][i] = PSO_FX_NONE; return; }
}

static inline void pso_fx_instant_kill(PsoFxBattle* b, int card) {
    pso_fx_set_hp(&b->cards[card], 0, 0);
    b->cards[card].flags |= 2;
}

/* PSO3_CardEffect_NullifyVsSpecies (0x802460F0) */
static inline int pso_fx_nullify_vs_species(PsoFxBattle* b, int phase_mask, int species,
                                            int target, const PsoFxStatus* slot, int source) {
    int acted = 0;
    (void)slot;
    if (b->cards[target].species == species) {
        if (phase_mask & 2) {
            b->cards[target].ap_total = b->cards[target].tp_total = 0;
            b->cards[target].ap_bonus = b->cards[target].tp_bonus = 0;
            acted = 1;
        }
        if (phase_mask & 0x10) {
            b->cards[target].defence_value = 99;
            b->cards[target].defence_bonus = 0;
            acted = 1;
        }
    }
    if (source != PSO_FX_NONE && b->cards[source].species == species && (phase_mask & 0x10)) {
        b->cards[target].defence_value = 99;
        b->cards[target].defence_bonus = 0;
        acted = 1;
    }
    return acted;
}

/* --- the dispatcher ------------------------------------------------------- */

/* PSO3_CardEffect_Apply (0x802461CC). `slot` may be NULL (no status bookkeeping).
 * Returns the engine's 1 = "acted" / 0 = "no-op". */
static inline int pso_fx_apply(PsoFxBattle* b, PsoFxStatus* slot, int target,
                               int mag1, int mag2, int opcode, int phase_mask, int source) {
    PsoFxCard* t;
    int m1, a, bb, team, i;
    if (target < 0 || target >= b->card_count) return 0;
    t = &b->cards[target];
    m1 = pso_fx_c99(mag1);
    if (slot) slot->mag_applied = m1;

    if (b->source_suppressed && b->source_suppressed(b->ss_user, slot, target))
        return 0;
    if (t->flags & 1) return 0;
    if ((t->flags & 3) ||
        ((t->guard_flags & 0x10) && slot &&
         slot->src_card != t->instance_id && slot->related != t->instance_id))
        phase_mask &= ~4;
    if (phase_mask == 0) return 0;

    a  = m1 > 0 ? m1 : 0;
    bb = pso_fx_c99(mag2); if (bb < 0) bb = 0;
    team = b->team[t->owner];

    switch (opcode) {
    case 0x01:
        if (phase_mask & 1) t->ap_bonus = pso_fx_c99(t->ap_bonus + a);
        return 1;
    case 0x02: case 0x05: case 0x06: case 0x07: case 0x0A: case 0x0B:
    case 0x0E: case 0x0F: case 0x12: case 0x13: case 0x14: case 0x15:
    case 0x1B: case 0x1C: case 0x4A: case 0x4B: case 0x4C: case 0x4D:
        return 0;                                   /* passive markers / no-op */
    case 0x03:
        if (phase_mask & 1) t->hit_count = a;
        return 1;
    case 0x04:
        if (phase_mask & 2) t->power = pso_fx_c99(a);
        return 1;
    case 0x08:
        if (phase_mask & 1) t->tp_bonus = pso_fx_c99(t->tp_bonus + a);
        return 1;
    case 0x09:
        if (phase_mask & 4) {
            int hp = t->cur_hp, nw = pso_fx_c99(hp - a);
            if (nw < 0) nw = 0;
            if (nw != hp) pso_fx_set_hp(t, nw, 0);
        }
        return 1;
    case 0x0C: case 0x57:
        if (phase_mask & 4) {
            int tmp = t->cur_ap; t->cur_ap = t->cur_tp; t->cur_tp = tmp;
            if (slot) slot->flags |= 2;
        }
        return 1;
    case 0x0D: case 0x58:
        if (phase_mask & 4) {
            int tmp = t->cur_ap; t->cur_ap = t->cur_hp; t->cur_hp = tmp;
            if (t->cur_hp != t->cur_ap) { pso_fx_set_hp(t, t->cur_ap, 0); if (slot) slot->flags |= 2; }
        }
        return 1;
    case 0x10:
        if (phase_mask & 4) {
            int hp = t->cur_hp, nw = pso_fx_c99(hp + a);
            if (nw != hp) pso_fx_set_hp(t, nw, 0);
        }
        return 1;
    case 0x11:
        if (phase_mask & 4) pso_fx_return_to_hand(b, target);
        return 1;
    case 0x16:
        if (phase_mask & 1) t->ap_bonus = pso_fx_c99(t->ap_bonus + bb);
        if (phase_mask & 4) b->pool2[t->owner] = 0;
        return 1;
    case 0x17:
        if (phase_mask & 1) {
            int n = pso_fx_count_effect_in_play(b, 0x17);
            t->ap_bonus = pso_fx_c99(t->ap_bonus + n * a);
        }
        return 0;
    case 0x18:
        if (phase_mask & 4) {
            for (i = 0; i < t->target_count; i++) {
                PsoFxCard* tc = &b->cards[t->targets[i]];
                if (tc->cur_hp > 0) {
                    int nw = t->cur_hp - 1;
                    pso_fx_set_hp(t, nw > 0 ? nw : 0, 0);
                }
            }
        }
        return 1;
    case 0x19:
        if (phase_mask & 1) {
            int n = pso_fx_count_effect_in_play(b, 0x19);
            t->ap_bonus = pso_fx_c99(t->ap_bonus + n * n);
        }
        return 0;
    case 0x1A:
        if (phase_mask & 4) t->guard_flags |= 0x40;
        if (phase_mask & 3) {
            t->ap_total = t->tp_total = 0;
            t->ap_bonus = t->tp_bonus = 0;
        }
        return 1;
    case 0x1D:
        if (phase_mask & 4) {
            static const int strip[13] = { 0x05,0x06,0x07,0x0A,0x0B,0x13,0x14,0x15,0x18,0x1A,0x1C,0x1E,0x2E };
            int k, w = 0, s;
            for (k = 0; k < t->status_count; k++) {
                int drop = 0;
                for (s = 0; s < 13; s++) if (t->status[k].opcode == strip[s]) { drop = 1; break; }
                if (!drop) t->status[w++] = t->status[k];
            }
            t->status_count = w;
        }
        return 0;
    case 0x1E:
        if ((phase_mask & 4) && (source == PSO_FX_NONE || b->cards[source].attack_mode == 1)) {
            int hp = pso_fx_c99(t->cur_hp);
            int nw = (int)floor((double)hp * 0.5 + 0.5);
            if (nw != hp) pso_fx_set_hp(t, nw, 0);
        }
        return 1;
    case 0x1F:
        if (phase_mask & 0x40) {
            int n = pso_fx_count_effect_in_play(b, 0x1F);
            t->incoming_power = pso_fx_c99(n * n);
        }
        return 0;
    case 0x22:
        if (phase_mask & 4) t->cur_tp = a;
        return 1;
    case 0x23:
        if (phase_mask & 4) { if (b->hand_count[t->owner] > 0) b->hand_count[t->owner]--; }
        return 1;
    case 0x25:
        if (phase_mask & 1) t->ap_bonus = pso_fx_c99(t->ap_bonus - a);
        return 1;
    case 0x26:
        if (phase_mask & 1) {
            int n = pso_fx_count_same_card_id(b, t->card_id, PSO_FX_NONE);
            t->ap_bonus = pso_fx_c99(t->ap_bonus + n);
        }
        return 1;
    case 0x2A:
        return 0;
    case 0x2B:
        if ((phase_mask & 4) && a != 0)
            pso_fx_set_hp(t, pso_fx_c99(t->cur_hp + a), 1);
        return 1;
    case 0x2C:
        if (phase_mask & 4) {
            int pool = b->team_shield[team];
            if (a < pool) { b->team_shield[team] = pool - a; b->team_shield[1 - team] += a; }
            else { b->team_shield[1 - team] += pool; b->team_shield[team] = 0; }
        }
        return 1;
    case 0x2D:
        if (phase_mask & 4) {
            for (i = 0; i < a; i++)
                if (b->hand_count[t->owner] > 0) b->hand_count[t->owner]--;
        }
        return 1;
    case 0x2E:
        if (phase_mask & 4) { b->team_shield[team] -= 3; if (b->team_shield[team] < 0) b->team_shield[team] = 0; }
        return 1;
    case 0x2F:
        if (phase_mask & 4) t->linked_count = 0;
        return 1;
    case 0x30:
        if ((phase_mask & 4) && t->defence_value < 99 && t->cur_hp != a)
            pso_fx_set_hp(t, a, 0);
        return 1;
    case 0x31: case 0x32: case 0x33: case 0x34: case 0x35: case 0x36: case 0x37: {
        int sp = (opcode == 0x31) ? 0x0A : (opcode == 0x32) ? 0x0B : (opcode == 0x33) ? 0x0C :
                 (opcode == 0x34) ? 0x0D : (opcode == 0x35) ? 0x18 : (opcode == 0x36) ? 0x19 : 0x1A;
        return pso_fx_nullify_vs_species(b, phase_mask, sp, target, slot, source);
    }
    case 0x38:
        if (phase_mask & 4) b->pool1[t->owner] -= a;
        return 1;
    case 0x39: case 0x3A: case 0x3B:
        return 1;
    case 0x3C:
        if (phase_mask & 4) { b->team_shield[team] += a; if (b->team_shield[team] < 0) b->team_shield[team] = 0; }
        return 1;
    case 0x3D:
        if (phase_mask & 4) t->cur_ap = a;
        return 1;
    case 0x3E:
        if (phase_mask & 4) pso_fx_instant_kill(b, target);
        return 0;
    case 0x3F: case 0x40: case 0x6A:
        return 1;
    case 0x41:
        if (phase_mask & 1) {
            int n = pso_fx_count_same_card_id(b, t->card_id, t->instance_id);
            t->ap_bonus = pso_fx_c99(t->ap_bonus + n * a);
        }
        return 1;
    case 0x42:
        if (phase_mask & 4) {
            int n = pso_fx_max_channel(b), nw = pso_fx_c99(t->cur_hp - n);
            if (nw < 0) nw = 0;
            if (nw != t->cur_hp) pso_fx_set_hp(t, nw, 0);
        }
        return 1;
    case 0x49:
        if ((phase_mask & 4) && source != PSO_FX_NONE && source != target) {
            PsoFxCard* s = &b->cards[source];
            int k;
            t->status_count = s->status_count;
            for (k = 0; k < s->status_count; k++) {
                PsoFxStatus* d = &t->status[k];
                memset(d, 0, sizeof(*d));
                d->opcode = s->status[k].opcode;
                d->duration = s->status[k].duration;
                d->mag = s->status[k].mag;
                d->src_card = t->instance_id;
                d->extra = s->status[k].extra;
                d->rank = s->status[k].rank;
            }
        }
        return 1;
    case 0x4E:
        if (phase_mask & 4) t->cur_ap = pso_fx_c99(t->cur_ap + a);
        return 1;
    case 0x4F:
        if (phase_mask & 4) t->cur_tp = pso_fx_c99(t->cur_tp + a);
        return 1;
    case 0x51:
        if ((phase_mask & 4) && source != PSO_FX_NONE && source != target) {
            PsoFxCard* s = &b->cards[source];
            if (a < 0x33) { s->cur_ap = t->cur_ap >> 1; s->cur_tp = t->cur_tp >> 1; }
            else          { s->cur_ap = t->cur_ap;       s->cur_tp = t->cur_tp; }
        }
        return 1;
    case 0x53:
        if (phase_mask & 8) t->defence_bonus = pso_fx_c99(t->defence_bonus + a);
        return 1;
    case 0x54:
        if ((phase_mask & 4) && slot && !(slot->flags & 2)) {
            int delta = a - t->cur_ap;
            slot->mag_applied = pso_fx_c99(delta);
            t->cur_ap = a;
            slot->flags |= 2;
        }
        return 1;
    case 0x55:
        if ((phase_mask & 4) && slot && !(slot->flags & 2)) {
            int delta = a - t->cur_tp;
            slot->mag_applied = pso_fx_c99(delta);
            t->cur_tp = a;
            slot->flags |= 2;
        }
        return 1;
    case 0x59: case 0x64: case 0x6B:
        if (phase_mask & 0x20) t->incoming_power = pso_fx_c99(t->incoming_power + a);
        return 1;
    case 0x5E:
        if (phase_mask & 4) t->guard_flags |= 0x10;
        return 1;
    case 0x61:
        if (phase_mask & 1) {
            int n = pso_fx_count_same_card_id(b, t->card_id, PSO_FX_NONE);
            t->tp_bonus = pso_fx_c99(t->tp_bonus + n);
        }
        return 1;
    case 0x62:
        if ((phase_mask & 4) && slot && !(slot->flags & 2)) {
            int old = t->cur_ap;
            t->cur_ap = old + a; if (t->cur_ap < 0) t->cur_ap = 0;
            slot->mag_applied = pso_fx_c99(t->cur_ap - old);
            slot->flags |= 2;
        }
        return 0;
    case 0x63:
        if ((phase_mask & 4) && slot && !(slot->flags & 2)) {
            int old = t->cur_tp;
            t->cur_tp = old + a; if (t->cur_tp < 0) t->cur_tp = 0;
            slot->mag_applied = pso_fx_c99(t->cur_tp - old);
            slot->flags |= 2;
        }
        return 0;
    case 0x65: case 0x6C:
        if (phase_mask & 0x20) {
            int nw = pso_fx_c99(t->incoming_power - a);
            t->incoming_power = nw > 0 ? nw : 0;
        }
        return 1;
    case 0x66: case 0x6D:
        if (phase_mask & 0x40) t->incoming_power = m1;
        return 1;
    case 0x67:
        if (phase_mask & 0x40) t->incoming_power = 0;
        return 1;
    case 0x6F:
        if ((phase_mask & 4) && slot && !(slot->flags & 2)) {
            int old = t->cur_ap;
            t->cur_ap = old - a; if (t->cur_ap < 0) t->cur_ap = 0;
            slot->mag_applied = pso_fx_c99(old - t->cur_ap);
            slot->flags |= 2;
        }
        return 0;
    case 0x70:
        if ((phase_mask & 4) && slot && !(slot->flags & 2)) {
            int old = t->cur_tp;
            t->cur_tp = old - a; if (t->cur_tp < 0) t->cur_tp = 0;
            slot->mag_applied = pso_fx_c99(old - t->cur_tp);
            slot->flags |= 2;
        }
        return 0;
    case 0x74:
        if (phase_mask & 1) t->tp_bonus = pso_fx_c99(t->tp_bonus - a);
        return 1;
    case 0x77:
        if (phase_mask & 4) {
            pso_fx_instant_kill(b, target);
            for (i = 0; i < t->target_count; i++)
                pso_fx_instant_kill(b, t->targets[i]);
        }
        return 0;
    default:
        return 0;
    }
}

/* PSO3_CardAbility_BroadcastEvent (0x80245FE4), trigger 3: walk a card's status
 * slots and apply each effect with the given mask. */
static inline void pso_fx_broadcast_event(PsoFxBattle* b, int card, int mask) {
    int k, n = b->cards[card].status_count;
    for (k = 0; k < n && k < b->cards[card].status_count; k++) {
        PsoFxStatus* s = &b->cards[card].status[k];
        pso_fx_apply(b, s, card, s->mag, 0, s->opcode, mask, card);
    }
}

#endif /* PSO_EFFECT_APPLY_H */
