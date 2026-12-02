/* effect_apply.c - PSO3_CardEffect_Apply, the card-ability effect dispatcher (see port.h for the rules of a port, layout.h for the offsets).
 *
 * One call applies one effect opcode (an ability's or a status slot's) to one live card. The
 * `phase` bits say which part of the effect the caller wants now (FX_* in layout.h - named after
 * the fields each bit guards in the cases below; what the callers mean by them is FLAGGED). The
 * opcode table is pso_ep3_effect_table.txt; this is the game's real function, case by case from
 * the disassembly (jump table 0x8047B4C0, 0x78 entries; opcode 0x1D has its own table 0x8047B404).
 *
 * Kept as the original does it (the A/B proof depends on it):
 *   - "clamp" is always to -99..99 (every stored value);
 *   - the HP / board-count reads that are clamped call their function up to three times (once
 *     for the > 99 test, once for the < -99 test, once for the value) - see clamp_hp;
 *   - the team damage pool (server +0x1B68) is read back after each write, as the original does,
 *     so a card moving damage within ONE team behaves exactly as there;
 *   - opcodes 0x31-0x37 and 0x49 return what their callee returns. */
#include <stdio.h>
#include "port.h"
#include "layout.h"

static s32 clamp99(s32 v) { return v > 99 ? 99 : (v < -99 ? -99 : v); }

/* the original's three-call clamp of the card's HP */
static s32 clamp_hp(CPUState* ctx, u32 card) {
    s32 v = (s32)guest_call(ctx, PSO3_Card_GetHP, card);
    if (v > 99) return 99;
    v = (s32)guest_call(ctx, PSO3_Card_GetHP, card);
    if (v < -99) return -99;
    return (s32)guest_call(ctx, PSO3_Card_GetHP, card);
}

/* the same three-call clamp of PSO3_Board_CountMatchingAllPlayers(rules, opcode, -1) */
static s32 clamp_count(CPUState* ctx, u32 rules, u32 opcode) {
    s32 v = (s32)guest_call(ctx, PSO3_Board_CountMatchingAllPlayers, rules, opcode, 0xFFFFFFFFu);
    if (v > 99) return 99;
    v = (s32)guest_call(ctx, PSO3_Board_CountMatchingAllPlayers, rules, opcode, 0xFFFFFFFFu);
    if (v < -99) return -99;
    return (s32)guest_call(ctx, PSO3_Board_CountMatchingAllPlayers, rules, opcode, 0xFFFFFFFFu);
}

/* add to an s8 field, clamped */
static void add_s8(CPUState* ctx, u32 a, s32 v) { g_w8(ctx, a, (u32)clamp99(g_s8(ctx, a) + v)); }

static void notify(CPUState* ctx, u32 rules, u32 card, u32 attacker, u32 stat, s32 delta, u32 a, u32 b) {
    guest_call(ctx, PSO3_Card_NotifyStatChange, rules, card, attacker, stat, (u32)delta, a, b);
}

/* SetHP(card, hp, 1, last) then CheckDestroyed - the pair every HP case ends with */
static void set_hp(CPUState* ctx, u32 rules, u32 card, u32 attacker, s32 hp, u32 last) {
    guest_call(ctx, PSO3_Card_SetHP, card, (u32)hp, 1, last);
    guest_call(ctx, PSO3_Card_CheckDestroyed, rules, card, attacker);
}

/* the session of the player a card belongs to, or 0 */
static u32 card_player_session(CPUState* ctx, u32 server, u32 card) {
    u32 inst = guest_call(ctx, PSO3_Card_GetInstanceId, card);
    s32 player = (s16)guest_call(ctx, PSO3_CardHandle_GetPlayerIndex, inst);
    if (player == -1) return 0;
    return g_u32(ctx, server + SERVER_SESSIONS + (u32)player * 4);
}

/* opcodes 0x3E / 0x77: destroy every card of `list` (instances, guest memory) that is alive and
 * meets the status slot's condition */
static void destroy_listed(CPUState* ctx, u32 rules, u32 server, u32 slot, u32 attacker_h, s32 kind,
                           u32 list, s32 n) {
    for (s32 i = 0; i < n; i++) {
        u32 c = guest_call(ctx, PSO3_Ctx_GetCardByHandle, server, (u32)g_s16(ctx, list + (u32)i * 2));
        if (!c || (s32)guest_call(ctx, PSO3_Card_GetHP, c) <= 0) continue;
        u32 inst = guest_call(ctx, PSO3_Card_GetInstanceId, c);
        if (!guest_call(ctx, PSO3_StatusSlot_EvalConditionByHandles, g_u32(ctx, server + SERVER_COND_CTX),
                        (u32)g_s16(ctx, slot + SLOT_SOURCE), (u32)g_s16(ctx, slot + SLOT_TARGET), inst,
                        (u32)g_s8(ctx, slot + SLOT_COND_ARG), (u32)kind))
            continue;
        port_branch("Effect: card destroyed by 0x3E/0x77");
        notify(ctx, rules, c, attacker_h, STAT_HP, -(s32)guest_call(ctx, PSO3_Card_GetHP, c), 0, 1);
        set_hp(ctx, rules, c, attacker_h, 0, 1);
    }
}

/* opcodes 0x54/0x55 (set), 0x62/0x63 (add), 0x6F/0x70 (take): change the card's AP or TP for the
 * life of a status slot and remember the change in the slot (+8) so it can be given back; only
 * once per slot (slot +4 bit 2) */
static void slot_stat_set(CPUState* ctx, u32 rules, u32 slot, u32 card, u32 attacker_h, u32 field,
                          u32 stat, s32 v) {
    g_w16(ctx, slot + SLOT_MAGNITUDE, (u32)clamp99(v - g_s16(ctx, card + field)));
    notify(ctx, rules, card, attacker_h, stat, g_s16(ctx, slot + SLOT_MAGNITUDE), 0, 0);
    g_w16(ctx, card + field, (u32)v);
    g_w8(ctx, slot + SLOT_FLAGS, g_u8(ctx, slot + SLOT_FLAGS) | 2);
}
static void slot_stat_add(CPUState* ctx, u32 rules, u32 slot, u32 card, u32 attacker_h, u32 field,
                          u32 stat, s32 v, int take) {
    s32 old = g_s16(ctx, card + field), was = clamp99(old);
    g_w16(ctx, card + field, (u32)clamp99(take ? old - v : v + old));
    if (g_s16(ctx, card + field) < 0) g_w16(ctx, card + field, 0);
    g_w16(ctx, slot + SLOT_MAGNITUDE, (u32)clamp99(take ? was - g_s16(ctx, card + field)
                                                        : g_s16(ctx, card + field) - was));
    notify(ctx, rules, card, attacker_h, stat, take ? -g_s16(ctx, slot + SLOT_MAGNITUDE)
                                                    : g_s16(ctx, slot + SLOT_MAGNITUDE), 0, 0);
    g_w8(ctx, slot + SLOT_FLAGS, g_u8(ctx, slot + SLOT_FLAGS) | 2);
}

/* opcode 0x1D: the status opcodes it strips (table 0x8047B404) */
static int strippable_status(s32 op) {
    switch (op) {
    case 0x05: case 0x06: case 0x07: case 0x0A: case 0x0B: case 0x13: case 0x14: case 0x15:
    case 0x18: case 0x1A: case 0x1C: case 0x1E: case 0x2E: return 1;
    default: return 0;
    }
}

/* stack-frame slots of apply() (offsets from the frame base f) */
enum {
    STK_LIST_ATK = 0x08,         /* opcode 0x3E: s16 handles of attacker and card */
    STK_ENTRY = 0x18,            /* opcode 0x18: card entry filled by FillCardEntry (+4 = flags) */
    STK_LIST_TARGETS = 0x28,     /* opcode 0x77: s16 handles of attacker and its targets */
    STK_PKT = 0x48,              /* opcode 0x1D: battle packet */
    STK_PKT_REF = 0x50,          /* card slot ref inside the packet (s16 card handle) */
    STK_PKT_REF_INST = 0x52,     /* s16 instance id of the card */
    STK_PKT_REF_SLOT = 0x54,
    STK_PKT_KIND = 0x58,
    STK_PKT_STATUS_DELTA = 0x59, /* minus the stripped status's magnitude */
    STK_PKT_STATUS_INDEX = 0x5A, /* index of the stripped status slot */
    STK_CVT_HI = 0x60, STK_CVT_LO = 0x64,       /* int->double conversion words (0x43300000, hp ^ 0x80000000) */
    STK_FCTIW_HI = 0x68, STK_FCTIW_LO = 0x6C    /* fctiw result words */
};

/* the body; returns the original's r3 */
static u32 apply(CPUState* ctx, u32 f, u32 rules, u32 slot, u32 card, s32 mag_raw, s32 mag2_raw,
                 u32 opcode, u32 phase, u32 attacker_h) {
    const u32 server = g_u32(ctx, rules + RULES_SERVER);
    const s32 mag = clamp99(mag_raw), mag2 = clamp99(mag2_raw);
    s32 v, v2, kind, hp, nv;
    u32 attacker, session, flags;

    g_w8(ctx, slot + SLOT_MAGNITUDE_BYTE, (u32)mag);
    if (guest_call(ctx, PSO3_StatusSlot_IsSourceSuppressed, rules, slot, guest_call(ctx, PSO3_Card_GetInstanceId, card)))
        return 0;
    flags = g_u32(ctx, card + CARD_FLAGS);
    if (flags & 1) return 0;
    /* a card that is leaving (flag 2), or guarded (bit 0x10) against a status that is neither its
     * own nor aimed at it, takes no immediate effect */
    if (flags & 3) {
        phase &= ~(u32)FX_NOW;
    } else if (guest_call(ctx, PSO3_BitSet_Test, card + CARD_GUARD_BITS, 0x10)
               && g_s16(ctx, slot + SLOT_SOURCE) != (s16)guest_call(ctx, PSO3_Card_GetInstanceId, card)
               && g_s16(ctx, slot + SLOT_TARGET) != (s16)guest_call(ctx, PSO3_Card_GetInstanceId, card)) {
        phase &= ~(u32)FX_NOW;
    }
    if (phase == 0) return 0;
    guest_call(ctx, PSO3_Stub_Nop_P, rules, opcode, (u32)mag, (u32)mag2, phase, card);
    v = mag < 0 ? 0 : mag;
    v2 = mag2 < 0 ? 0 : mag2;
    attacker = guest_call(ctx, PSO3_Ctx_GetCardByHandle, server, attacker_h);
    kind = attacker ? g_s8(ctx, attacker + CARD_ATK_KIND) : 0;
    if (opcode > 0x77) return 0;
    {   /* which opcodes a run reaches (the A/B proof covers only those) */
        static char tags[0x78][8];
        if (!tags[opcode][0]) snprintf(tags[opcode], sizeof tags[opcode], "op%02X", (unsigned)opcode);
        port_branch(tags[opcode]);
    }

    switch (opcode) {
    case 0x01:                                          /* AP bonus + */
        if (phase & FX_ATTACK) add_s8(ctx, card + ATK_AP_BONUS, v);
        return 1;
    case 0x03:                                          /* number of hits = */
        if (phase & FX_ATTACK) g_w8(ctx, card + ATK_HIT_COUNT, (u32)v);
        return 1;
    case 0x04:                                          /* attack power = */
        if (phase & FX_POWER) g_w8(ctx, card + ATK_POWER, (u32)v);
        return 1;
    case 0x08:                                          /* TP bonus + */
        if (phase & FX_ATTACK) add_s8(ctx, card + ATK_TP_BONUS, v);
        return 1;

    case 0x09:                                          /* HP - v (not below 0) */
        if (phase & FX_NOW) {
            hp = clamp_hp(ctx, card);
            nv = clamp99(hp - v);
            notify(ctx, rules, card, attacker_h, STAT_HP, -v, 0, 1);
            if (nv < 0) nv = 0;
            if (nv != hp) set_hp(ctx, rules, card, attacker_h, nv, 1);
        }
        return 1;

    case 0x0C: case 0x57:                               /* swap AP and TP */
        if (phase & FX_NOW) {
            s32 ap = clamp99(g_s16(ctx, card + CARD_AP_STAT)), tp = clamp99(g_s16(ctx, card + CARD_TP_STAT));
            notify(ctx, rules, card, attacker_h, STAT_AP, tp - ap, 0, 0);
            notify(ctx, rules, card, attacker_h, STAT_TP, ap - tp, 0, 0);
            g_w16(ctx, card + CARD_AP_STAT, (u32)tp);
            g_w16(ctx, card + CARD_TP_STAT, (u32)ap);
            g_w8(ctx, slot + SLOT_FLAGS, g_u8(ctx, slot + SLOT_FLAGS) | 2);
        }
        return 1;

    case 0x0D: case 0x58:                               /* swap AP and HP */
        if (phase & FX_NOW) {
            s32 ap = clamp99(g_s16(ctx, card + CARD_AP_STAT));
            hp = clamp_hp(ctx, card);
            notify(ctx, rules, card, attacker_h, STAT_AP, hp - ap, 0, 0);
            notify(ctx, rules, card, attacker_h, STAT_HP, ap - hp, 1, 0);
            g_w8(ctx, slot + SLOT_FLAGS, g_u8(ctx, slot + SLOT_FLAGS) | 2);
            if (ap != hp) {
                guest_call(ctx, PSO3_Card_SetHP, card, (u32)ap, 1, 1);
                g_w16(ctx, card + CARD_AP_STAT, (u32)hp);
                guest_call(ctx, PSO3_Card_CheckDestroyed, rules, card, attacker_h);
            }
        }
        return 1;

    case 0x10:                                          /* HP + v */
        if (phase & FX_NOW) {
            hp = clamp_hp(ctx, card);
            nv = clamp99(hp + v);
            notify(ctx, rules, card, attacker_h, STAT_HP, nv - hp, 1, 1);
            if (nv != hp) set_hp(ctx, rules, card, attacker_h, nv, 1);
        }
        return 1;

    case 0x11:                                          /* return the card to its owner's hand */
        if (!(phase & FX_NOW)) return 0;
        if (!(session = card_player_session(ctx, server, card))) return 0;
        if ((g_u32(ctx, card + CARD_FLAGS) & 2) || guest_call(ctx, PSO3_Card_ShouldBeDestroyed, rules, card))
            return 1;
        port_branch("Effect: 0x11 card back to hand");
        guest_call(ctx, PSO3_Battle_SendCardEvent7E, rules, card, attacker_h);
        guest_call(ctx, PSO3_CardState_ClearGuardFlags, card);
        if (guest_call(ctx, PSO3_Hand_InsertCardInstance, session, guest_call(ctx, PSO3_Card_GetInstanceId, card)))
            return 0;
        return guest_call(ctx, PSO3_Hand_DiscardCard, session, guest_call(ctx, PSO3_Card_GetInstanceId, card), 0);

    case 0x16:                                          /* AP bonus + v2, spend pool 2 */
        session = guest_call(ctx, PSO3_Card_GetSession, card);
        {
            u32 pool = guest_call(ctx, PSO3_Session_GetPool2, session);
            if (phase & FX_ATTACK) add_s8(ctx, card + ATK_AP_BONUS, v2);
            if (phase & FX_NOW) guest_call(ctx, PSO3_Session_SpendPool2, session, pool);
        }
        return 1;

    case 0x17:                                          /* AP bonus + v x (cards with 0x17) */
        if (phase & FX_ATTACK) {
            s32 n = clamp_count(ctx, rules, 0x17);
            add_s8(ctx, card + ATK_AP_BONUS, n * v);
        }
        return 0;
    case 0x19:                                          /* AP bonus + n^2 (cards with 0x19) */
        if (phase & FX_ATTACK) {
            s32 n = clamp_count(ctx, rules, 0x19);
            add_s8(ctx, card + ATK_AP_BONUS, n * n);
        }
        return 0;
    case 0x1F:                                          /* incoming power = n^2 (cards with 0x1F) */
        if (phase & FX_INCOMING_SET) {
            s32 n = clamp_count(ctx, rules, 0x1F);
            g_w8(ctx, card + CARD_INCOMING_POWER, (u32)clamp99(n * n));
        }
        return 0;

    case 0x18:                                          /* 1 damage per target with entry bit 2 */
        if (phase & FX_NOW) {
            const u32 entry = f + STK_ENTRY;
            for (s32 i = 0; i < g_s8(ctx, card + ATK_TARGET_COUNT); i++) {
                u32 c = guest_call(ctx, PSO3_Ctx_GetCardByHandle, server, (u32)g_s16(ctx, card + ATK_TARGETS + (u32)i * 2));
                guest_call(ctx, PSO3_Object_ClearByteF, entry);
                if (!c) continue;
                guest_call(ctx, PSO3_LiveCard_FillCardEntry, c, entry);
                if (!(g_u32(ctx, entry + 4) & 2)) continue;
                hp = clamp_hp(ctx, card);
                nv = hp - 1;
                notify(ctx, rules, card, attacker_h, STAT_HP, -1, 0, 1);
                if (nv < 0) nv = 0;
                if (nv != hp) set_hp(ctx, rules, card, attacker_h, nv, 1);
            }
        }
        return 1;

    case 0x1A:
        if (phase & FX_NOW) guest_call(ctx, PSO3_BitSet_SetAt24, card + ATK_AP, 0x40);
        if (phase & (FX_ATTACK | FX_POWER)) guest_call(ctx, PSO3_Card_ZeroAttackPowerBlock, card + ATK_AP);
        return 1;
    case 0x5E:                                          /* guard bit 0x10 */
        if (phase & FX_NOW) guest_call(ctx, PSO3_Object_Or8, card + CARD_GUARD_BITS, 0x10);
        return 1;

    case 0x1D:                                          /* strip the card's (de)buff statuses */
        if (phase & FX_NOW) {
            const u32 pkt = f + STK_PKT, ref = f + STK_PKT_REF;
            for (s32 i = 8; i >= 0; i--) {
                u32 s = card + CARD_STATUS + (u32)i * 0x10;
                if (!strippable_status(g_s8(ctx, s))) continue;
                port_branch("Effect: 0x1D status stripped");
                guest_call(ctx, PSO3_BattlePkt_InitKind06, pkt);
                guest_call(ctx, PSO3_CardSlotRef_Clear, ref);
                g_w8(ctx, f + STK_PKT_KIND, 4);
                g_w16(ctx, f + STK_PKT_REF, guest_call(ctx, PSO3_Battle_ResolveCardRefOrReport, rules, attacker_h, 0xC));
                g_w16(ctx, f + STK_PKT_REF_INST, guest_call(ctx, PSO3_Card_GetInstanceId, card));
                g_w8(ctx, f + STK_PKT_REF_SLOT, 0);
                g_w8(ctx, f + STK_PKT_STATUS_INDEX, (u32)i);
                g_w8(ctx, f + STK_PKT_STATUS_DELTA, (u32)-(s32)g_u8(ctx, s));
                guest_call(ctx, PSO3_BattlePkt_SwapAndDecodeBody, pkt);
                guest_call(ctx, PSO3_Battle_SendEventPacket, server, pkt);
                guest_call(ctx, PSO3_CardAbility_RemoveEffect, rules, s, card);
                guest_call(ctx, PSO3_Card_ReplicateState, card, 0);
            }
        }
        return 0;

    case 0x1E:                                          /* HP halved, rounded half up */
        if (phase & FX_NOW) {
            u32 a = guest_call(ctx, PSO3_Ctx_GetCardByHandle, server, attacker_h);
            if (!a || g_u8(ctx, a + CARD_ATK_KIND) == 1) {
                union { u32 bits; f32 value; } half = { g_u32(ctx, GUEST_R2 + (u32)SDA2_FLOAT_HALF) };
                u64 result = 0;
                port_branch("Effect: 0x1E HP halved");
                hp = clamp_hp(ctx, card);
                /* the int -> double trick leaves its two words in the frame */
                g_w32(ctx, f + STK_CVT_HI, 0x43300000u);
                g_w32(ctx, f + STK_CVT_LO, (u32)hp ^ 0x80000000u);
                ctx->fpr[1] = (f64)(f32)((f64)(f32)(f64)hp * (f64)half.value);
                ctx->ps1[1] = ctx->fpr[1];
                guest_call(ctx, PSO3_Float_AddAndRound, rules);
                if (!ppc_fctiw(ctx, ctx->fpr[1], true, &result)) port_branch("Effect: float conversion refused");
                g_w32(ctx, f + STK_FCTIW_HI, (u32)(result >> 32));
                g_w32(ctx, f + STK_FCTIW_LO, (u32)result);
                nv = (s32)(u32)result;
                notify(ctx, rules, card, attacker_h, STAT_HP, nv - hp, 0, 1);
                if (nv != hp) set_hp(ctx, rules, card, attacker_h, nv, 1);
            }
        }
        return 1;

    case 0x22:                                          /* TP = v */
        if (phase & FX_NOW) {
            notify(ctx, rules, card, attacker_h, STAT_TP, v - g_s16(ctx, card + CARD_TP_STAT), 0, 1);
            g_w16(ctx, card + CARD_TP_STAT, (u32)v);
        }
        return 1;
    case 0x3D:                                          /* AP = v */
        if (phase & FX_NOW) {
            notify(ctx, rules, card, attacker_h, STAT_AP, v - g_s16(ctx, card + CARD_AP_STAT), 0, 1);
            g_w16(ctx, card + CARD_AP_STAT, (u32)v);
        }
        return 1;

    case 0x23:                                          /* discard the card */
        if (!(phase & FX_NOW)) return 1;
        if (!(session = card_player_session(ctx, server, card))) return 0;
        port_branch("Effect: 0x23 card discarded");
        guest_call(ctx, PSO3_CardState_ClearGuardFlags, card);
        return guest_call(ctx, PSO3_Hand_DiscardCard, session, guest_call(ctx, PSO3_Card_GetInstanceId, card), 1);

    case 0x25:                                          /* AP bonus - v */
        if (phase & FX_ATTACK) add_s8(ctx, card + ATK_AP_BONUS, -v);
        return 1;
    case 0x74:                                          /* TP bonus - v */
        if (phase & FX_ATTACK) add_s8(ctx, card + ATK_TP_BONUS, -v);
        return 1;
    case 0x26:                                          /* AP bonus + copies of card id (raw magnitude) */
        if (phase & FX_ATTACK)
            add_s8(ctx, card + ATK_AP_BONUS,
                   (s32)guest_call(ctx, PSO3_Board_CountSameCardId, rules, (u32)(s32)(s16)mag_raw, 0xFFFFFFFFu));
        return 1;
    case 0x61:                                          /* TP bonus + copies of card id (raw magnitude) */
        if (phase & FX_ATTACK)
            add_s8(ctx, card + ATK_TP_BONUS,
                   (s32)guest_call(ctx, PSO3_Board_CountSameCardId, rules, (u32)(s32)(s16)mag_raw, 0xFFFFFFFFu));
        return 1;

    case 0x42:                                          /* HP - the board's channel-0 maximum */
        if (phase & FX_NOW) {
            hp = clamp_hp(ctx, card);
            if (hp - (s32)guest_call(ctx, PSO3_Board_MaxChannelValue, rules, 0) > 99) nv = 99;
            else if (hp - (s32)guest_call(ctx, PSO3_Board_MaxChannelValue, rules, 0) < -99) nv = -99;
            else nv = hp - (s32)guest_call(ctx, PSO3_Board_MaxChannelValue, rules, 0);
            notify(ctx, rules, card, attacker_h, STAT_HP, nv - hp, 0, 1);
            if (nv < 0) nv = 0;
            if (nv != hp) set_hp(ctx, rules, card, attacker_h, nv, 1);
        }
        return 1;

    case 0x2B:                                          /* HP + v (HP read even when not applied) */
        hp = clamp_hp(ctx, card);
        if (phase & FX_NOW) {
            notify(ctx, rules, card, attacker_h, STAT_HP, v, 0, 1);
            if (v != 0) set_hp(ctx, rules, card, attacker_h, clamp99(hp + v), 0);
        }
        return 1;

    case 0x2C:                                          /* move v team damage from the card's team to the source's */
        if (phase & FX_NOW) {
            s32 p_src = (s16)guest_call(ctx, PSO3_CardHandle_GetPlayerIndex, (u32)g_s16(ctx, slot + SLOT_SOURCE));
            s32 p_own = (s16)guest_call(ctx, PSO3_CardHandle_GetPlayerIndex, guest_call(ctx, PSO3_Card_GetInstanceId, card));
            u32 s_src, s_own;
            s32 t_src, t_own, delta;
            if (p_src == -1 || p_own == -1) return 1;
            s_src = g_u32(ctx, server + SERVER_SESSIONS + (u32)p_src * 4);
            s_own = g_u32(ctx, server + SERVER_SESSIONS + (u32)p_own * 4);
            if (!s_src || !s_own) return 1;
            port_branch("Effect: 0x2C team damage moved");
            t_src = (s32)guest_call(ctx, PSO3_Session_GetTeamIndex, s_src);
            t_own = (s32)guest_call(ctx, PSO3_Session_GetTeamIndex, s_own);
            {
                u32 pool = g_u32(ctx, rules + RULES_SERVER) + SERVER_TEAM_POOL;
                s32 own = g_s32(ctx, pool + (u32)t_own * 4);
                if (own > v) {
                    g_w32(ctx, pool + (u32)t_own * 4, (u32)(own - v));
                    delta = -v;
                    pool = g_u32(ctx, rules + RULES_SERVER) + SERVER_TEAM_POOL;
                    g_w32(ctx, pool + (u32)t_src * 4, (u32)(g_s32(ctx, pool + (u32)t_src * 4) + v));
                } else {
                    g_w32(ctx, pool + (u32)t_src * 4, (u32)(g_s32(ctx, pool + (u32)t_src * 4) + own));
                    pool = g_u32(ctx, rules + RULES_SERVER) + SERVER_TEAM_POOL;
                    delta = -g_s32(ctx, pool + (u32)t_own * 4);
                    g_w32(ctx, pool + (u32)t_own * 4, 0);
                }
            }
            guest_call(ctx, PSO3_Battle_RecalcAtkLevel, rules, (u32)t_src);
            guest_call(ctx, PSO3_Battle_RecalcAtkLevel, rules, (u32)t_own);
            guest_call(ctx, PSO3_Battle_SendCardStatsEvent, rules, card, attacker_h, (u32)delta, 1);
            guest_call(ctx, PSO3_TCardServer_BroadcastRulesIfChanged, g_u32(ctx, rules + RULES_SERVER), 0);
        }
        return 1;

    case 0x2D:                                          /* v times: a dice-picked hand card back to the deck */
        session = guest_call(ctx, PSO3_Card_GetSession, card);
        if (phase & FX_NOW) {
            port_branch("Effect: 0x2D hand cards back to deck");
            for (s32 n = v; n > 0; n--) {
                s32 size = (s32)guest_call(ctx, PSO3_CountValidEntries6, session);
                if (size <= 0) continue;
                s32 d2 = (s32)guest_call(ctx, PSO3_Dice_GetValue, session, 2);
                s32 d1 = (s32)guest_call(ctx, PSO3_Dice_GetValue, session, 1);
                s32 sum = d1 + d2;
                u32 h = guest_call(ctx, PSO3_Player_GetHandCardAt, session, (u32)(sum - port_div(sum, size) * size));
                if ((s16)h != -1) guest_call(ctx, PSO3_Player_ReturnHandCardToDeck, session, h);
            }
            guest_call(ctx, PSO3_Player_PublishState, session, 0);
        }
        return 1;

    case 0x2E:                                          /* the card's team: 3 less damage in the pool */
        if ((phase & FX_NOW) && (session = guest_call(ctx, PSO3_Card_GetSession, card)) != 0) {
            s32 t = (s32)guest_call(ctx, PSO3_Session_GetTeamIndex, session), delta = 0;
            u32 pool = g_u32(ctx, rules + RULES_SERVER) + SERVER_TEAM_POOL + (u32)t * 4;
            s32 cur = g_s32(ctx, pool);
            port_branch("Effect: 0x2E team pool -3");
            if (cur > 3) { delta = -3; g_w32(ctx, pool, (u32)(cur - 3)); }
            else g_w32(ctx, pool, 0);
            guest_call(ctx, PSO3_Battle_RecalcAtkLevel, rules, (u32)t);
            guest_call(ctx, PSO3_Battle_SendCardStatsEvent, rules, card, attacker_h, (u32)delta, 1);
        }
        return 1;

    case 0x3C:                                          /* the card's team pool + magnitude (signed, not below 0) */
        if ((phase & FX_NOW) && (session = card_player_session(ctx, server, card)) != 0) {
            s32 t = (s32)guest_call(ctx, PSO3_Session_GetTeamIndex, session), delta;
            u32 pool = g_u32(ctx, rules + RULES_SERVER) + SERVER_TEAM_POOL + (u32)t * 4;
            s32 cur = g_s32(ctx, pool);
            port_branch("Effect: 0x3C team pool changed");
            if (mag + cur < 0) { g_w32(ctx, pool, 0); delta = -cur; }
            else { g_w32(ctx, pool, (u32)(cur + mag)); delta = mag; }
            guest_call(ctx, PSO3_Battle_SendCardStatsEvent, rules, card, attacker_h, (u32)delta, 1);
            guest_call(ctx, PSO3_Battle_RecalcAtkLevel, rules, (u32)t);
            guest_call(ctx, PSO3_TCardServer_BroadcastRulesIfChanged, g_u32(ctx, rules + RULES_SERVER), 0);
        }
        return 1;

    case 0x2F:                                          /* hand the action cards back */
        if (phase & FX_NOW) {
            for (s32 i = 0; i < g_s8(ctx, card + ATK_ACTION_COUNT); i++)
                guest_call(ctx, PSO3_Session_GetStoryCharacterRecord, rules, (u32)g_s16(ctx, card + ATK_ACTION_CARDS + (u32)i * 2));
            g_w8(ctx, card + ATK_ACTION_COUNT, 0);
        }
        return 1;

    case 0x30:                                          /* HP = v (unless the defense total is 99+) */
        hp = (s32)guest_call(ctx, PSO3_Card_GetHP, card);
        if ((phase & FX_NOW) && g_s8(ctx, card + CARD_DEF_TOTAL) < 99) {
            notify(ctx, rules, card, attacker_h, STAT_HP, v - hp, 0, 1);
            if (hp != v) set_hp(ctx, rules, card, attacker_h, v, 0);
        }
        return 1;

    case 0x31: case 0x32: case 0x33: case 0x34: case 0x35: case 0x36: case 0x37: {
        static const u32 species[7] = { 0x0A, 0x0B, 0x0C, 0x0D, 0x18, 0x19, 0x1A };
        return guest_call(ctx, PSO3_CardEffect_NullifyVsSpecies, rules, phase, species[opcode - 0x31], card,
                          (u32)g_s16(ctx, slot + SLOT_TARGET), attacker_h);
    }

    case 0x38:                                          /* pool 1 = pool 1 - v */
        session = guest_call(ctx, PSO3_Card_GetSession, card);
        if (session && (phase & FX_NOW)) {
            s32 p = (s32)guest_call(ctx, PSO3_Session_GetPool1, session);
            guest_call(ctx, PSO3_Session_SpendPool1, session, (u32)(p - v));
            guest_call(ctx, PSO3_Player_PublishState, session, 0);
        }
        return 1;

    case 0x39: case 0x3A: case 0x3B: case 0x3F: case 0x40: case 0x6A:
        return 1;                                       /* read elsewhere; nothing to apply */
    case 0x2A:
        return 0;

    case 0x3E:                                          /* destroy the attacker (and this card) on the condition */
        if (attacker && (phase & FX_NOW)) {
            const u32 list = f + STK_LIST_ATK;
            s32 n = 1;
            g_w16(ctx, list, guest_call(ctx, PSO3_Card_GetInstanceId, attacker));
            if (attacker != card) {
                g_w16(ctx, list + 2, guest_call(ctx, PSO3_Card_GetInstanceId, card));
                n = 2;
            }
            destroy_listed(ctx, rules, server, slot, attacker_h, kind, list, n);
        }
        return 0;
    case 0x77:                                          /* destroy the attacker and its targets on the condition */
        if (attacker && (phase & FX_NOW)) {
            const u32 list = f + STK_LIST_TARGETS;
            s32 n = 1, count;
            g_w16(ctx, list, guest_call(ctx, PSO3_Card_GetInstanceId, attacker));
            count = g_s8(ctx, attacker + ATK_TARGET_COUNT);
            for (s32 i = 0; i < count; i++, n++)
                g_w16(ctx, list + (u32)n * 2, g_u16(ctx, attacker + ATK_TARGETS + (u32)i * 2));
            destroy_listed(ctx, rules, server, slot, attacker_h, kind, list, n);
        }
        return 0;

    case 0x41:                                          /* AP bonus + v x (other copies of this card) */
        if (phase & FX_ATTACK) {
            u32 rec = guest_call(ctx, PSO3_Card_GetDefRecord, card);
            if (rec) {
                s32 n;
                #define COPIES() (s32)guest_call(ctx, PSO3_Board_CountSameCardId, rules, \
                    (u32)(s32)(s16)(g_u32(ctx, rec) & 0xFFFF), guest_call(ctx, PSO3_Card_GetInstanceId, card))
                n = COPIES();
                if (n > 99) n = 99;
                else if ((n = COPIES()) < -99) n = -99;
                else n = COPIES();
                #undef COPIES
                add_s8(ctx, card + ATK_AP_BONUS, n * v);
            }
        }
        return 1;

    case 0x49:                                          /* copy this card's statuses onto the attacker */
        {
            u32 a = guest_call(ctx, PSO3_Ctx_GetCardByHandle, server, attacker_h);
            if (a && (phase & FX_NOW) && a != card) {
                port_branch("Effect: 0x49 statuses copied");
                for (s32 i = 8; i >= 0; i--)
                    guest_call(ctx, PSO3_CardAbility_RemoveEffect, rules, a + CARD_STATUS + (u32)i * 0x10, a);
                for (s32 i = 0; i < 9; i++)
                    guest_call(ctx, PSO3_StatusSlot_Copy, a + CARD_STATUS + (u32)i * 0x10, card + CARD_STATUS + (u32)i * 0x10);
                for (s32 i = 0; i < 9; i++) {
                    u32 s = a + CARD_STATUS + (u32)i * 0x10;
                    if (g_u8(ctx, s) != 0x49)
                        guest_call(ctx, PSO3_CardEffect_Apply, rules, s, a, (u32)v, (u32)v2, opcode, phase, attacker_h);
                }
            }
        }
        return 1;

    case 0x54: if ((phase & FX_NOW) && !(g_u8(ctx, slot + SLOT_FLAGS) & 2))
                   slot_stat_set(ctx, rules, slot, card, attacker_h, CARD_AP_STAT, STAT_AP, v);
               return 1;
    case 0x55: if ((phase & FX_NOW) && !(g_u8(ctx, slot + SLOT_FLAGS) & 2))
                   slot_stat_set(ctx, rules, slot, card, attacker_h, CARD_TP_STAT, STAT_TP, v);
               return 1;
    case 0x62: if ((phase & FX_NOW) && !(g_u8(ctx, slot + SLOT_FLAGS) & 2))
                   slot_stat_add(ctx, rules, slot, card, attacker_h, CARD_AP_STAT, STAT_AP, v, 0);
               return 0;
    case 0x63: if ((phase & FX_NOW) && !(g_u8(ctx, slot + SLOT_FLAGS) & 2))
                   slot_stat_add(ctx, rules, slot, card, attacker_h, CARD_TP_STAT, STAT_TP, v, 0);
               return 0;
    case 0x6F: if ((phase & FX_NOW) && !(g_u8(ctx, slot + SLOT_FLAGS) & 2))
                   slot_stat_add(ctx, rules, slot, card, attacker_h, CARD_AP_STAT, STAT_AP, v, 1);
               return 0;
    case 0x70: if ((phase & FX_NOW) && !(g_u8(ctx, slot + SLOT_FLAGS) & 2))
                   slot_stat_add(ctx, rules, slot, card, attacker_h, CARD_TP_STAT, STAT_TP, v, 1);
               return 0;

    case 0x4E:                                          /* AP + v */
        if (phase & FX_NOW) {
            notify(ctx, rules, card, attacker_h, STAT_AP, v, 0, 1);
            g_w16(ctx, card + CARD_AP_STAT, (u32)clamp99(g_s16(ctx, card + CARD_AP_STAT) + v));
        }
        return 1;
    case 0x4F:                                          /* TP + v */
        if (phase & FX_NOW) {
            notify(ctx, rules, card, attacker_h, STAT_TP, v, 0, 1);
            g_w16(ctx, card + CARD_TP_STAT, (u32)clamp99(v + g_s16(ctx, card + CARD_TP_STAT)));
        }
        return 1;

    case 0x51:                                          /* the attacker gets this card's AP/TP (halved when v <= 50) */
        {
            u32 a = guest_call(ctx, PSO3_Ctx_GetCardByHandle, server, attacker_h);
            if (a && (phase & FX_NOW) && a != card) {
                s32 ap, tp;
                port_branch("Effect: 0x51 AP/TP copied to the attacker");
                if (v > 50) {
                    ap = clamp99(g_s16(ctx, card + CARD_AP_STAT));
                    tp = clamp99(g_s16(ctx, card + CARD_TP_STAT));
                } else {
                    ap = clamp99(g_s16(ctx, card + CARD_AP_STAT) / 2);
                    tp = clamp99(g_s16(ctx, card + CARD_TP_STAT) / 2);
                }
                notify(ctx, rules, a, attacker_h, STAT_AP, ap - g_s16(ctx, a + CARD_AP_STAT), 0, 0);
                notify(ctx, rules, a, attacker_h, STAT_TP, tp - g_s16(ctx, a + CARD_TP_STAT), 0, 0);
                g_w16(ctx, a + CARD_AP_STAT, (u32)ap);
                g_w16(ctx, a + CARD_TP_STAT, (u32)tp);
            }
        }
        return 1;

    case 0x53:                                          /* defense bonus + v */
        if (phase & FX_DEFENSE) add_s8(ctx, card + CARD_DEF_BONUS, v);
        return 1;

    case 0x59: case 0x64: case 0x6B:                    /* incoming power + v */
        if (phase & FX_INCOMING) add_s8(ctx, card + CARD_INCOMING_POWER, v);
        return 1;
    case 0x65: case 0x6C:                               /* incoming power - v (not below 0) */
        if (phase & FX_INCOMING) {
            add_s8(ctx, card + CARD_INCOMING_POWER, -v);
            if (g_s8(ctx, card + CARD_INCOMING_POWER) < 0) g_w8(ctx, card + CARD_INCOMING_POWER, 0);
        }
        return 1;
    case 0x66: case 0x6D:                               /* incoming power = v */
        if (phase & FX_INCOMING_SET) g_w8(ctx, card + CARD_INCOMING_POWER, (u32)v);
        return 1;
    case 0x67:                                          /* incoming power = 0 on a matching turn parity */
        if (phase & FX_INCOMING_SET) {
            s32 x = (s32)guest_call(ctx, PSO3_Object_Get28B, server);
            if (kind == ((x / 2) & 1) + 1) g_w8(ctx, card + CARD_INCOMING_POWER, 0);
        }
        return 1;

    default:                                            /* 0x00, 0x02, 0x05-0x07, ... (no case) */
        return 0;
    }
}

/* PSO3_CardEffect_Apply(rules, status slot, card, magnitude, magnitude 2, opcode, phase bits,
 * attacker handle) (original: 0x802461CC) */
void port_CardEffect_Apply(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], slot = ctx->gpr[4], card = ctx->gpr[5];
    const s32 mag = (s32)ctx->gpr[6], mag2 = (s32)ctx->gpr[7];
    const u32 opcode = ctx->gpr[8], phase = ctx->gpr[9], attacker_h = ctx->gpr[10];
    const u32 f = port_frame_enter(ctx, FX_FRAME);
    u32 r = apply(ctx, f, rules, slot, card, mag, mag2, opcode, phase, attacker_h);
    port_frame_leave(ctx, FX_FRAME);
    ctx->gpr[3] = r;
}
