/* pso_abilities.h - readable core: the movement ability predicates.
 *
 * PSO3_Card_HasPassThroughEffect (0x80278B78) / PSO3_Card_CanEnterOccupied
 * (0x80278AF0) / PSO3_Card_HasEnterOccupiedAbility (0x80278B48) / PSO3_Card_
 * QueryAbility (0x802789D8) as rules.py exposes them for the movement system:
 *
 *   has_pass_through  = assist 0x15 on the owner, OR ability 0x24 on the card,
 *                       OR (item) ability 0x24 on its owning SC
 *   can_enter_occupied = ability 0x27 OR has_pass_through
 *
 * `_has_ability` reads the card's LIVE status slots first (what QueryAbility
 * sees), then falls back to its DEFINITION's ability slots - MODELLED because
 * the harness does not install every passive record slot as a live slot.
 */
#ifndef PSO_ABILITIES_H
#define PSO_ABILITIES_H

static inline int pso_ab_contains(const int* a, int n, int v) {
    int i;
    for (i = 0; i < n; i++) if (a[i] == v) return 1;
    return 0;
}

typedef struct {
    const int* live;    int nlive;     /* the card's live status opcodes */
    const int* record;  int nrec;      /* the card's definition ability opcodes */
    const int* assists; int nassist;   /* the owner's rebuilt assist codes */
    int is_item;                       /* the card is a type-2 item */
    int owner_sc_has_0x24;             /* its owning SC carries ability 0x24 */
} PsoAbilityCtx;

/* rules.py _has_ability: a live status slot OR a definition slot carries `code`. */
static inline int pso_ab_has(const PsoAbilityCtx* c, int code) {
    return pso_ab_contains(c->live, c->nlive, code) ||
           pso_ab_contains(c->record, c->nrec, code);
}

static inline int pso_ab_pass_through(const PsoAbilityCtx* c) {
    if (pso_ab_contains(c->assists, c->nassist, 0x15)) return 1;
    if (pso_ab_has(c, 0x24)) return 1;
    if (c->is_item && c->owner_sc_has_0x24) return 1;
    return 0;
}

static inline int pso_ab_can_enter_occupied(const PsoAbilityCtx* c) {
    return pso_ab_has(c, 0x27) || pso_ab_pass_through(c);
}

#endif /* PSO_ABILITIES_H */
