/* pso_livecard.h - readable core: the live card object layout.
 *
 * The live card is the runtime card placed on the board (as opposed to the
 * static definition record in pso_card.h). Offsets below were re-verified
 * against PSO3_LiveCard_Construct (0x80238E00):
 *
 *   +0x18 vtable            +0x1C max HP (int)      +0x20 cur HP (int)
 *   +0x24 definition record (ptr)                   +0x28 player slot (u16)
 *   +0x2C player object (ptr)                       +0x30 card id (u16)
 *   +0x32 instance id (u16) +0x34 species/SC id (s16)
 *   +0x38 record-by-id (ptr)+0x3C obj+0x44D         +0x44 team (u32)
 *   +0x50 flags (u32)       +0x7E/0x7F cached AP/TP low bytes
 *   +0xCC status[9] stride 0x10 (PsoStatusSlot)
 *   +0x1D0 battle ctx (ptr) +0x1D4 aux (ptr)
 *   +0x1D8 AP (s16)         +0x1DA TP (s16)
 *
 * The object lives in the game's BIG-ENDIAN RAM, so multi-byte fields are byte
 * arrays read through the big-endian accessors. max HP / cur HP are 32-bit ints;
 * AP/TP are signed 16-bit.
 *
 * The SC bonus applied in the constructor is pso_sc_effective_hp() from pso_card.h:
 * when the card's species slot (+0x34) equals its instance id, HP becomes
 * clamp(max(15, rules[+0x14B]) + record[+0x4B], [1, 99]).
 */
#ifndef PSO_LIVECARD_H
#define PSO_LIVECARD_H

#include <stdint.h>
#include <stddef.h>

#include "pso_card.h"   /* PsoCardDef, pso_sc_effective_hp */
#include "pso_status.h" /* PsoStatusSlot, PSO_STATUS_SLOT_SIZE */

#define PSO_LIVE_STATUS_SLOTS 9u
#define PSO_LIVE_STATUS_OFFSET 0xCCu

typedef struct {
    uint8_t  _pad00[0x18];
    uint8_t  vtable[4];        /* +0x018 */
    uint8_t  max_hp[4];        /* +0x01C big-endian int */
    uint8_t  cur_hp[4];        /* +0x020 big-endian int */
    uint8_t  record[4];        /* +0x024 PsoCardDef* (big-endian) */
    uint8_t  player_slot[2];   /* +0x028 */
    uint8_t  _pad2a[2];
    uint8_t  player_obj[4];    /* +0x02C */
    uint8_t  card_id[2];       /* +0x030 */
    uint8_t  instance_id[2];   /* +0x032 */
    uint8_t  sc_id[2];         /* +0x034 signed: SC id when it matches instance_id */
    uint8_t  _pad36[2];
    uint8_t  record_by_id[4];  /* +0x038 */
    uint8_t  obj44d[4];        /* +0x03C */
    uint8_t  _pad40[4];
    uint8_t  team[4];          /* +0x044 big-endian u32 */
    uint8_t  _pad48[8];
    uint8_t  flags[4];         /* +0x050 big-endian u32 */
    uint8_t  byte54;
    uint8_t  byte55;
    uint8_t  byte56;
    uint8_t  _pad57;
    uint8_t  byte58;           /* +0x058 */
    uint8_t  _pad59[0x7E - 0x59];
    uint8_t  ap_lo;            /* +0x07E cached low byte of AP */
    uint8_t  tp_lo;            /* +0x07F cached low byte of TP */
    uint8_t  _pad80[PSO_LIVE_STATUS_OFFSET - 0x80];
    uint8_t  status[PSO_LIVE_STATUS_SLOTS * PSO_STATUS_SLOT_SIZE]; /* +0x0CC */
    uint8_t  _pad15c[0x1D0 - (PSO_LIVE_STATUS_OFFSET + PSO_LIVE_STATUS_SLOTS * PSO_STATUS_SLOT_SIZE)];
    uint8_t  battle_ctx[4];    /* +0x1D0 */
    uint8_t  field_1d4[4];     /* +0x1D4 */
    uint8_t  ap[2];            /* +0x1D8 signed */
    uint8_t  tp[2];            /* +0x1DA signed */
} PsoLiveCard;

/* big-endian readers */
static inline uint32_t pso_lc_u32(const uint8_t* p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}
static inline uint16_t pso_lc_u16(const uint8_t* p) {
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}
static inline int32_t pso_lc_s32(const uint8_t* p) { return (int32_t)pso_lc_u32(p); }
static inline int16_t pso_lc_s16(const uint8_t* p) { return (int16_t)pso_lc_u16(p); }

static inline void pso_lc_put32(uint8_t* p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);  p[3] = (uint8_t)v;
}

static inline int      pso_live_max_hp(const PsoLiveCard* c)   { return pso_lc_s32(c->max_hp); }
static inline int      pso_live_cur_hp(const PsoLiveCard* c)   { return pso_lc_s32(c->cur_hp); }
static inline int      pso_live_player_slot(const PsoLiveCard* c) { return pso_lc_u16(c->player_slot); }
static inline int      pso_live_card_id(const PsoLiveCard* c)  { return pso_lc_u16(c->card_id); }
static inline int      pso_live_instance_id(const PsoLiveCard* c) { return pso_lc_u16(c->instance_id); }
static inline int      pso_live_sc_id(const PsoLiveCard* c)    { return pso_lc_s16(c->sc_id); }
static inline int      pso_live_team(const PsoLiveCard* c)     { return (int)pso_lc_u32(c->team); }
static inline unsigned pso_live_flags(const PsoLiveCard* c)    { return pso_lc_u32(c->flags); }
static inline int      pso_live_ap(const PsoLiveCard* c)       { return pso_lc_s16(c->ap); }
static inline int      pso_live_tp(const PsoLiveCard* c)       { return pso_lc_s16(c->tp); }
static inline uint32_t pso_live_record_ptr(const PsoLiveCard* c) { return pso_lc_u32(c->record); }
static inline PsoStatusSlot* pso_live_status(const PsoLiveCard* c, unsigned i) {
    return (PsoStatusSlot*)(c->status + i * PSO_STATUS_SLOT_SIZE);
}

/* Apply PSO3_Card_SetHP's clamp to the live card (clamp_mode 0 RAISES the max HP
 * to fit, else clamps to [0, max HP]; negatives become 0). Returns the new cur
 * HP; both fields are written big-endian. */
static inline int pso_live_set_hp(PsoLiveCard* c, int hp, int clamp_mode) {
    int maxh = pso_lc_s32(c->max_hp);
    if (hp < 0) hp = 0;
    if (clamp_mode == 0) {
        if (maxh < hp) { maxh = hp; pso_lc_put32(c->max_hp, (uint32_t)maxh); }
    } else if (maxh < hp) {
        hp = maxh;
    }
    pso_lc_put32(c->cur_hp, (uint32_t)hp);
    return hp;
}

#if defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(offsetof(PsoLiveCard, vtable) == 0x18, "livecard vtable");
_Static_assert(offsetof(PsoLiveCard, max_hp) == 0x1C, "livecard max_hp");
_Static_assert(offsetof(PsoLiveCard, cur_hp) == 0x20, "livecard cur_hp");
_Static_assert(offsetof(PsoLiveCard, record) == 0x24, "livecard record");
_Static_assert(offsetof(PsoLiveCard, player_slot) == 0x28, "livecard player_slot");
_Static_assert(offsetof(PsoLiveCard, player_obj) == 0x2C, "livecard player_obj");
_Static_assert(offsetof(PsoLiveCard, card_id) == 0x30, "livecard card_id");
_Static_assert(offsetof(PsoLiveCard, instance_id) == 0x32, "livecard instance_id");
_Static_assert(offsetof(PsoLiveCard, sc_id) == 0x34, "livecard sc_id");
_Static_assert(offsetof(PsoLiveCard, team) == 0x44, "livecard team");
_Static_assert(offsetof(PsoLiveCard, flags) == 0x50, "livecard flags");
_Static_assert(offsetof(PsoLiveCard, ap_lo) == 0x7E, "livecard ap_lo");
_Static_assert(offsetof(PsoLiveCard, tp_lo) == 0x7F, "livecard tp_lo");
_Static_assert(offsetof(PsoLiveCard, status) == 0xCC, "livecard status");
_Static_assert(offsetof(PsoLiveCard, battle_ctx) == 0x1D0, "livecard battle_ctx");
_Static_assert(offsetof(PsoLiveCard, ap) == 0x1D8, "livecard ap");
_Static_assert(offsetof(PsoLiveCard, tp) == 0x1DA, "livecard tp");
_Static_assert(sizeof(PsoLiveCard) == 0x1DC, "livecard size");
#endif

#endif /* PSO_LIVECARD_H */
