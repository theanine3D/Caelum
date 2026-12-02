/* pso_card.h - readable core: the PSO Episode III card definition record.
 *
 * This is the first brick of the hand-written readable core that will replace
 * recompiled subsystems one at a time (see pso_ep3_recomp_vs_decomp.md). It
 * encodes the card DEFINITION record (the 0x128-byte node body the card DB
 * returns at record = node + 0x1C) exactly as the reverse-engineering
 * documented it, so the offsets are compiler-checked rather than comments.
 *
 * Offsets come from the campaign's verified findings (see the memory index /
 * ANALYSIS_PROGRESS.md "Card data system" and "CARD BASE STATS PROVEN"):
 *   +0x00 card id            +0x44 card type  (0 Hunter SC, 1 Arkz SC, 2 item, 3 creature,
 *                                              4 action, 5 assist)
 *   +0x45 cost               +0x4B HP  +0x4F AP  +0x53 TP  +0x57 MV  (base stats)
 *   +0x93 rarity             +0x96 species/class discriminator (big-endian u16, <= 40)
 *
 * Session 27 (tools/snapcheck.py, real battle states + the card DB): the type enum was
 * 0 creature/1 SC/2 action/3 assist, +0x45 was called rarity and species was read as the
 * byte at +0x96 (always 0 - the high byte). The real records: Hero SCs type 0, Arkz SCs 1,
 * creatures 3, the Hero side's equipment 2; the card DB has types 0-5 (39/39/259/120/168/75),
 * +0x45 holds 0-7 (cost), +0x93 1-11 (rarity), +0x96 a u16 <= 40.
 *   +0xC7 three ability slots, stride 0x20 (slot[+0x01] opcode, [+0x02] magnitude
 *         text, [+0x11] trigger, [+0x16] condition text, [+0x1B] decimal operand)
 *
 * The record lives in the game's BIG-ENDIAN RAM, so the id is big-endian.
 * The struct is only a layout description; always access it through these
 * accessors.
 *
 * The `_Static_assert`s at the bottom fail the build if an offset drifts from
 * the documented value - the same "validate the format" discipline the data
 * decoders use.
 */
#ifndef PSO_CARD_H
#define PSO_CARD_H

#include <stdint.h>
#include <stddef.h>

#define PSO_CARD_RECORD_SIZE 0x128u
#define PSO_CARD_ABILITY_SLOTS 3u
#define PSO_CARD_ABILITY_SLOT_SIZE 0x20u

/* card_type values (record +0x44) */
enum {
    PSO_CARD_TYPE_HUNTER_SC = 0,
    PSO_CARD_TYPE_ARKZ_SC   = 1,
    PSO_CARD_TYPE_ITEM      = 2,
    PSO_CARD_TYPE_CREATURE  = 3,
    PSO_CARD_TYPE_ACTION    = 4,
    PSO_CARD_TYPE_ASSIST    = 5
};

typedef struct {
    uint8_t  id[4];              /* +0x000 card id, big-endian */
    uint8_t  _pad004[0x44 - 0x04];
    uint8_t  card_type;          /* +0x044 */
    uint8_t  cost;               /* +0x045 */
    uint8_t  _pad046[0x4B - 0x46];
    int8_t   hp;                 /* +0x04B base HP  (stat slot 0 byte 3; SIGNED - SC records hold -1, -3) */
    uint8_t  _pad04c[0x4F - 0x4C];
    int8_t   ap;                 /* +0x04F base AP  (stat slot 1 byte 3; signed char in the constructor) */
    uint8_t  _pad050[0x53 - 0x50];
    int8_t   tp;                 /* +0x053 base TP  (stat slot 2 byte 3; signed char in the constructor) */
    uint8_t  _pad054[0x57 - 0x54];
    int8_t   mv;                 /* +0x057 base MV  (stat slot 3 byte 3) */
    uint8_t  _pad058[0x93 - 0x58];
    uint8_t  rarity;             /* +0x093 */
    uint8_t  _pad094[0x96 - 0x94];
    uint8_t  species[2];         /* +0x096 species / class discriminator, big-endian u16 */
    uint8_t  _pad098[0xC7 - 0x98];
    uint8_t  ability[PSO_CARD_ABILITY_SLOTS][PSO_CARD_ABILITY_SLOT_SIZE]; /* +0x0C7 */
    uint8_t  _pad127[PSO_CARD_RECORD_SIZE - (0xC7 + PSO_CARD_ABILITY_SLOTS * PSO_CARD_ABILITY_SLOT_SIZE)];
} PsoCardDef;

/* big-endian card id */
static inline uint32_t pso_card_id(const PsoCardDef* d) {
    return ((uint32_t)d->id[0] << 24) | ((uint32_t)d->id[1] << 16) |
           ((uint32_t)d->id[2] << 8) | (uint32_t)d->id[3];
}

static inline uint8_t pso_card_type(const PsoCardDef* d) { return d->card_type; }
static inline int pso_card_is_sc(const PsoCardDef* d) { return d->card_type <= PSO_CARD_TYPE_ARKZ_SC; }
static inline uint8_t pso_card_cost(const PsoCardDef* d) { return d->cost; }
static inline uint8_t pso_card_rarity(const PsoCardDef* d) { return d->rarity; }
static inline uint16_t pso_card_species(const PsoCardDef* d) {
    return (uint16_t)(((unsigned)d->species[0] << 8) | d->species[1]);
}
/* The game's stat unpack at load (the function at 8023D884): packed = mode * 1000 + value.
 * value 999 = a VARIABLE stat (an ability supplies it): value 0, mode 1 -> 5, 2 -> 6, 3 -> 7,
 * 4 -> 8; otherwise mode 0 -> 0, modes 1/2/4 -> value, mode 3 -> -value; a mode >= 5 in the
 * file leaves the value byte alone (0). Pinned to tools/rules.py unpack_stat by core_selftest. */
static inline void pso_card_unpack_stat(int packed, int* mode, int* value) {
    int m = packed / 1000, v = packed - m * 1000;
    if (v == 999) { *mode = m == 1 ? 5 : m == 2 ? 6 : m == 3 ? 7 : m == 4 ? 8 : m; *value = 0; return; }
    *mode = m;
    *value = (m == 1 || m == 2 || m == 4) ? v : m == 3 ? -v : 0;
}

static inline int pso_card_hp(const PsoCardDef* d) { return d->hp; }
static inline int pso_card_ap(const PsoCardDef* d) { return d->ap; }
static inline int pso_card_tp(const PsoCardDef* d) { return d->tp; }
static inline int pso_card_mv(const PsoCardDef* d) { return d->mv; }

/* ability slot fields; slot 0..2 */
static inline uint8_t pso_slot_opcode(const PsoCardDef* d, unsigned slot)    { return d->ability[slot][0x01]; }
static inline uint8_t pso_slot_trigger(const PsoCardDef* d, unsigned slot)   { return d->ability[slot][0x11]; }
static inline uint8_t pso_slot_operand(const PsoCardDef* d, unsigned slot)   { return d->ability[slot][0x1B]; }
static inline const char* pso_slot_magnitude(const PsoCardDef* d, unsigned slot) { return (const char*)&d->ability[slot][0x02]; }
static inline const char* pso_slot_condition(const PsoCardDef* d, unsigned slot) { return (const char*)&d->ability[slot][0x16]; }

/* Ability trigger encoding (PSO3_CardAbility_BroadcastEvent_Base02 0x8024AC5C):
 * most event families dispatch one event across the acting card, its owner SC
 * and the affected list using trigger = event_base + role*10, roles:
 *   0 acting card itself | 1 acting card 2nd pass | 2 each affected card |
 *   3 the owning SC.
 * CAVEAT: this holds for the 0x01/0x02/0x03/0x05 families; the 0x29/0x2A/0x2B,
 * 0x33-0x35 and 0x3D-0x3F families use CONSECUTIVE codes, a second scheme. */
#define PSO_TRIGGER_ROLE_STRIDE 10u
enum {
    PSO_TRIG_ROLE_ACTING     = 0,   /* the acting card itself            (base+0x00) */
    PSO_TRIG_ROLE_ACTING_2ND = 1,   /* the acting card, second pass      (base+0x0A) */
    PSO_TRIG_ROLE_AFFECTED   = 2,   /* each other / affected card        (base+0x14) */
    PSO_TRIG_ROLE_OWNER_SC   = 3    /* the owning Story Character        (base+0x1E) */
};

/* role index (0..3) if `trigger` belongs to the event family `event_base`,
 * else -1. */
static inline int pso_trigger_role_index(unsigned trigger, unsigned event_base) {
    unsigned d;
    if (trigger < event_base)
        return -1;
    d = trigger - event_base;
    if (d % PSO_TRIGGER_ROLE_STRIDE != 0u)
        return -1;
    d /= PSO_TRIGGER_ROLE_STRIDE;
    return d <= 3u ? (int)d : -1;
}

/* A Story Character's effective HP - PSO3_LiveCard_Construct (0x80238E00): the base is the
 * rules value at +0x14B when it is > 0 (a signed char), else 15; the record HP (+0x4B, a signed
 * char) is added and the sum clamped to [1, 99]. Session 27, tools/snapcheck.py on real battle
 * states: this used to be max(15, rules) + an unsigned record byte, which gave 19 for rules 10 +
 * record 4 (the game: 14) and 99 for records -1 / -3 (the game: 14 / 12). */
static inline int pso_sc_effective_hp(int rules_hp, int record_hp) {
    int hp = (rules_hp > 0 ? rules_hp : 15) + record_hp;
    if (hp > 99) hp = 99;
    if (hp < 1)  hp = 1;
    return hp;
}

#if defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(sizeof(PsoCardDef) == PSO_CARD_RECORD_SIZE,
               "card record must stay 0x128 bytes");
_Static_assert(offsetof(PsoCardDef, card_type) == 0x44, "card_type offset");
_Static_assert(offsetof(PsoCardDef, cost) == 0x45, "cost offset");
_Static_assert(offsetof(PsoCardDef, rarity) == 0x93, "rarity offset");
_Static_assert(offsetof(PsoCardDef, hp) == 0x4B, "hp offset");
_Static_assert(offsetof(PsoCardDef, ap) == 0x4F, "ap offset");
_Static_assert(offsetof(PsoCardDef, tp) == 0x53, "tp offset");
_Static_assert(offsetof(PsoCardDef, mv) == 0x57, "mv offset");
_Static_assert(offsetof(PsoCardDef, species) == 0x96, "species offset");
_Static_assert(offsetof(PsoCardDef, ability) == 0xC7, "ability offset");
#endif

#endif /* PSO_CARD_H */
