/* pso_status.h - readable core: status-effect slots and their lifetime.
 *
 * A live card carries 9 status slots of 0x10 bytes at card + 0xCC (the array is
 * aliased as "live_state + 0x70" because PSO3_Card_GetLiveState returns card +
 * 0x5C). Layout and lifetime rules are from PSO3_Card_TickStatusEffects
 * (0x80238980) and PSO3_Card_ApplyStatusSlot (0x80236638).
 *
 * The slot lives in the game's BIG-ENDIAN RAM, so the 16-bit fields are stored
 * here as byte pairs and read through the be16 accessors.
 *
 * Duration (slot+0x01):
 *   1..98  countdown, decremented each turn
 *   99 'c' permanent (dies with its source)
 *   100 'd' permanent and survives source death
 *   102 'f' conditional (re-resolves its target list each turn)
 * If the sustaining condition lapses the duration is forced to 1 (ONE final
 * turn), not removed immediately. Slots tick in reverse (8 -> 0).
 */
#ifndef PSO_STATUS_H
#define PSO_STATUS_H

#include <stdint.h>
#include <stddef.h>
#include <string.h>

#define PSO_STATUS_SLOTS        9u
#define PSO_STATUS_SLOT_SIZE    0x10u
#define PSO_STATUS_ARRAY_OFFSET 0xCCu   /* within the live card */

#define PSO_STATUS_PERMANENT           99u   /* 'c' */
#define PSO_STATUS_PERMANENT_SURVIVE   100u  /* 'd' */
#define PSO_STATUS_CONDITIONAL         102u  /* 'f' */

typedef struct {
    uint8_t  opcode;          /* +0x00 effect code, 0 = empty slot */
    uint8_t  duration;        /* +0x01 */
    uint8_t  _pad02[2];
    uint8_t  flags;           /* +0x04 bit1 => revert stat delta on lapse */
    uint8_t  src_slot_index;  /* +0x05 */
    uint8_t  src_card_be[2];  /* +0x06 s16 source card id (big-endian) */
    uint8_t  param_be[2];     /* +0x08 s16 param (big-endian) */
    uint8_t  related_be[2];   /* +0x0A s16 related card (big-endian) */
    uint8_t  _pad0c[2];
    int8_t   rank;            /* +0x0E */
    uint8_t  _pad0f;
} PsoStatusSlot;

static inline int16_t pso_be16(const uint8_t* p) {
    return (int16_t)(((uint16_t)p[0] << 8) | p[1]);
}
static inline void pso_be16_put(uint8_t* p, int v) {
    uint16_t u = (uint16_t)v;
    p[0] = (uint8_t)(u >> 8);
    p[1] = (uint8_t)(u & 0xFF);
}
static inline int16_t pso_status_src_card(const PsoStatusSlot* s) { return pso_be16(s->src_card_be); }
static inline int16_t pso_status_param(const PsoStatusSlot* s)    { return pso_be16(s->param_be); }
static inline int16_t pso_status_related(const PsoStatusSlot* s)  { return pso_be16(s->related_be); }

/* A slot is permanent (never decrements) for the 99/100/102 sentinels. */
static inline int pso_status_is_permanent(unsigned duration) {
    return duration >= PSO_STATUS_PERMANENT;
}

/* Compute the next duration for a slot, given whether its sustaining condition
 * still holds this turn. 0 means the slot expires (is cleared). Mirrors the
 * tick rules above. */
static inline unsigned pso_status_next_duration(unsigned duration, int condition_holds) {
    if (pso_status_is_permanent(duration))
        return duration;                       /* 'c'/'d'/'f' do not count down */
    if (!condition_holds)
        return duration > 1u ? 1u : 0u;         /* one final turn, then expire */
    return duration > 1u ? duration - 1u : 0u;  /* normal countdown */
}

/* Mirror of PSO3_Card_QueryAbility (0x802789D8). Scans `count` status slots for
 * `opcode`; mode 0 keeps the slot with the highest rank (s8 +0x0E), mode != 0 the
 * highest param (s16 +0x08) - the FIRST slot wins ties. If out_sum is non-NULL,
 * every matching slot's param is added to *out_sum (the "sum stacked instances"
 * mode). Returns the winning slot index, or -1 when none match; when out_slot is
 * non-NULL the winning slot is copied out. */
static inline int pso_status_query(const PsoStatusSlot* slots, int count,
                                   unsigned opcode, int mode,
                                   PsoStatusSlot* out_slot, int* out_sum) {
    int best = -1, best_rank = 0, best_param = 0, i;
    if (out_sum) *out_sum = 0;
    for (i = 0; i < count; i++) {
        const PsoStatusSlot* s = &slots[i];
        if (s->opcode != opcode) continue;
        if (mode == 0) {
            if (best < 0 || best_rank < (int)s->rank) { best_rank = (int)s->rank; best = i; }
        } else {
            int p = pso_status_param(s);
            if (best < 0 || best_param < p) { best_param = p; best = i; }
        }
        if (out_sum) *out_sum += pso_status_param(s);
    }
    if (best >= 0 && out_slot) *out_slot = slots[best];
    return best;
}

/* Slot selection for PSO3_Card_ApplyStatusSlot (0x80236638): an existing slot
 * matching the opcode AND source (opcode 0x6A matches on the opcode ALONE, so it
 * always stacks in place), else the first empty slot, else -1. The chosen slot is
 * then RemoveEffect'd and rewritten. */
static inline int pso_status_find_slot(const PsoStatusSlot* slots, int count,
                                       unsigned opcode, int src_slot, int src_card) {
    int i, first_free = -1;
    for (i = 0; i < count; i++) {
        if (slots[i].opcode == opcode &&
            (opcode == 0x6A ||
             (slots[i].src_slot_index == (uint8_t)src_slot &&
              pso_status_src_card(&slots[i]) == (int16_t)src_card)))
            return i;
        if (first_free < 0 && slots[i].opcode == 0)
            first_free = i;
    }
    return first_free;
}

/* Duration-mode byte (the ability slot's +0x12 letter) -> the status-slot
 * duration byte. Mirrors PSO3_Card_ApplyStatusSlot's switch:
 *   't' = N turns (n)          'e' = 99 'c' permanent
 *   'f' = 100 'd' permanent+survives-source   'r' = 102 'f' conditional
 *   'a' = writes the MAGNITUDE instead (returns 0; *out_magnitude = n)
 * Returns 1 for a duration mode, 0 for 'a', -1 for an unknown letter. */
static inline int pso_duration_mode(char mode, int n, unsigned* out_duration, int* out_magnitude) {
    if (out_duration) *out_duration = 0;
    if (out_magnitude) *out_magnitude = 0;
    switch (mode) {
    case 't': if (out_duration) *out_duration = (unsigned)n; return 1;
    case 'e': if (out_duration) *out_duration = PSO_STATUS_PERMANENT; return 1;
    case 'f': if (out_duration) *out_duration = PSO_STATUS_PERMANENT_SURVIVE; return 1;
    case 'r': if (out_duration) *out_duration = PSO_STATUS_CONDITIONAL; return 1;
    case 'a': if (out_magnitude) *out_magnitude = n; return 0;
    default:  return -1;
    }
}

/* One slot's step of PSO3_Card_TickStatusEffects (0x80238980). The card-level
 * caller increments card[+0x1EC] and sweeps slots 8 -> 0; per non-empty slot:
 * if the card is destroyed (flags & 2) or the persistence condition lapsed
 * (PSO3_CardAbility_EvaluatePersistence == 0) the duration is FORCED to 1;
 * then a duration below 99 decrements and, reaching 0, the slot is cleared (the
 * caller runs RemoveEffect). Durations 99/100/102 never reach the decrement.
 * Returns 1 when the slot became empty. */
static inline int pso_status_tick_slot(PsoStatusSlot* s, int destroyed, int persistence_holds) {
    if (s->opcode == 0) return 0;
    if (destroyed || !persistence_holds) s->duration = 1;
    if (s->duration < PSO_STATUS_PERMANENT) {
        s->duration--;
        if (s->duration < 1) { s->opcode = 0; return 1; }
    }
    return 0;
}

/* PSO3_Card_ApplyStatusSlot (0x80236638), decompile-verified. Find or allocate a
 * slot (opcode+source, or opcode 0x6A which always stacks in place), then write
 * the new status into it. The caller runs RemoveEffect on the returned slot
 * first (the engine does) and the rank sort after; this helper does the pure
 * selection + field write.
 *   opcode        ability slot +0x01
 *   src_slot/src_card   the source (matched, except opcode 0x6A)
 *   related/mag   slot +0x0A / +0x08 (mag is the base; for 0x6A the previous
 *                 param is added back, clamped to [-99,99])
 *   extra         slot +0x0C
 *   duration_mode ability slot +0x12 ('t'/'e'/'f'/'r'/'a')
 *   duration_n    ability slot +0x13 parsed decimal
 *   dice_duration when negative, slot+0x03 takes dice_value (Dice_GetValue)
 * Returns the slot index, or -1 when every slot is occupied and unmatched. */
static inline int pso_status_apply_slot(PsoStatusSlot* slots, int count,
                                        unsigned opcode, int src_slot, int src_card,
                                        int related, int mag, int extra,
                                        char duration_mode, int duration_n,
                                        int dice_duration, int dice_value) {
    int idx = pso_status_find_slot(slots, count, opcode, src_slot, src_card);
    int accum = 0;
    PsoStatusSlot* s;
    if (idx < 0) return -1;
    s = &slots[idx];
    if (opcode == 0x6Au && s->opcode == 0x6Au) accum = pso_status_param(s);
    if (accum > 99) accum = 99;
    if (accum < -99) accum = -99;
    memset(s, 0, sizeof(*s));
    s->opcode = (uint8_t)opcode;
    pso_be16_put(s->src_card_be, src_card);
    pso_be16_put(s->related_be, related);
    s->src_slot_index = (uint8_t)src_slot;
    s->rank = 10;
    s->flags = 0;
    s->_pad02[1] = (uint8_t)(dice_duration < 0 ? dice_value : dice_duration);  /* +0x03 */
    pso_be16_put(s->param_be, mag + accum);
    *(int8_t*)&s->_pad0c[1] = (int8_t)(mag + accum);                          /* +0x0D */
    s->_pad0c[0] = (uint8_t)extra;                                            /* +0x0C */
    switch (duration_mode) {
    case 'a': s->_pad02[0] = (uint8_t)duration_n; break;   /* magnitude, not duration */
    case 'e': s->duration = (uint8_t)PSO_STATUS_PERMANENT; break;
    case 'f': s->duration = (uint8_t)PSO_STATUS_PERMANENT_SURVIVE; break;
    case 'r': s->duration = (uint8_t)PSO_STATUS_CONDITIONAL; break;
    case 't': s->duration = (uint8_t)duration_n; break;
    default: break;
    }
    return idx;
}

/* The whole-card driver of PSO3_Card_TickStatusEffects (0x80238980): bump the
 * card's turn counter (+0x1EC), sweep slots 8 -> 0 applying pso_status_tick_slot
 * (persistence_holds is a per-slot array, or NULL for "always holds"), and return
 * the number of slots that were cleared (the engine runs RemoveEffect on each).
 * The trailing ExecuteForTurnPlayerAlt is the caller's. */
static inline int pso_status_tick_card(PsoStatusSlot* slots, int count, int* turn_counter,
                                       int destroyed, const int* persistence_holds) {
    int k, removed = 0;
    if (turn_counter) (*turn_counter)++;
    for (k = count - 1; k >= 0; k--)
        if (pso_status_tick_slot(&slots[k], destroyed,
                                 persistence_holds ? persistence_holds[k] : 1))
            removed++;
    return removed;
}

/* PSO3_Card_SortStatusSlotsByRank (0x8024326C). The decompile collects the
 * occupied slots, bubble-sorts their rank bytes ascending (swapping the RANK
 * BYTE only, never the slot contents), then renumbers the occupied slots 0..n-1
 * in slot order - so the observable result is simply sequential ranks in slot
 * order (the sort is overwritten by the renumber). Returns the occupied count. */
static inline int pso_status_sort_by_rank(PsoStatusSlot* slots, int count) {
    int i, n = 0;
    for (i = 0; i < count; i++) if (slots[i].opcode != 0) n++;
    n = 0;
    for (i = 0; i < count; i++)
        if (slots[i].opcode != 0) slots[i].rank = (int8_t)(n++);
    return n;
}

#if defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(sizeof(PsoStatusSlot) == PSO_STATUS_SLOT_SIZE, "status slot must stay 0x10 bytes");
_Static_assert(offsetof(PsoStatusSlot, duration) == 0x01, "duration offset");
_Static_assert(offsetof(PsoStatusSlot, flags) == 0x04, "flags offset");
_Static_assert(offsetof(PsoStatusSlot, src_card_be) == 0x06, "src_card offset");
_Static_assert(offsetof(PsoStatusSlot, param_be) == 0x08, "param offset");
_Static_assert(offsetof(PsoStatusSlot, related_be) == 0x0A, "related offset");
_Static_assert(offsetof(PsoStatusSlot, rank) == 0x0E, "rank offset");
#endif

#endif /* PSO_STATUS_H */
