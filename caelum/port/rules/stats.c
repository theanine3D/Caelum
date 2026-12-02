/* stats.c - telling the clients about stat changes; status lookups that respect "silence" (see port.h for the rules of a port, layout.h for the offsets). */
#include "port.h"
#include "layout.h"

/* The battle "hit" packet built on the stack (a kind-06 packet; the stack frame holds it at
 * +8, after the frame header) and its fields. */
enum {
    STK_PACKET        = 0x08,   /* frame offset of the packet */
    STATPKT_SOURCE    = 0x08,   /* u16: the card ref that causes the change */
    STATPKT_CARD_ID   = 0x0A,   /* u16: instance id of the card whose stats change */
    STATPKT_DELTA     = 0x0C,   /* u8: the negated stat change (0 for a plain stats event) */
    STATPKT_HP        = 0x0D,   /* u8: HP 0..99, bit 0x80 unless "keep" */
    STATPKT_AP        = 0x0E,   /* u8: AP 0..99 */
    STATPKT_TP        = 0x0F,   /* u8: TP 0..99 */
    STATPKT_KIND      = 0x10,   /* u8: hit packet kind (2 = stats event; code | 2 = stat change) */
    STATPKT_BYTE      = 0x13,   /* u8: the caller's extra byte (stats event only) */
    STAT_MAX          = 99,     /* the stat bytes top out at 99 */
    STAT_HP_FLAG      = 0x80,   /* set in the HP byte unless "keep" */
    STAT_ALL_DELTA    = 50,     /* an HP change beyond +-50 means "all of it" */
    SLOT_COUNT        = 9,      /* status slots per card */
    SLOT_SIZE         = 0x10,   /* bytes per status slot */
    CARDREF_REPORT_ID = 0xA     /* the id passed to ResolveCardRefOrReport */
};

/* (dst, src): one 0x10-byte status slot (original: 0x802480D0) */
void port_StatusSlot_Copy(CPUState* ctx) {
    for (u32 i = 0; i < SLOT_SIZE; i++) g_w8(ctx, ctx->gpr[3] + i, g_u8(ctx, ctx->gpr[4] + i));
}

/* (same eight arguments) -> PSO3_CardEffect_Apply (original: 0x8024813C) */
void port_CardEffect_Apply_Thunk(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    u32 r = guest_call(ctx, PSO3_CardEffect_Apply, ctx->gpr[3], ctx->gpr[4], ctx->gpr[5], ctx->gpr[6], ctx->gpr[7], ctx->gpr[8],
                       ctx->gpr[9], ctx->gpr[10]);
    port_frame_leave(ctx, 0x10);
    ctx->gpr[3] = r;
}

/* (-, card) -> the Story Character of the card's player, or 0 (original: 0x8024B170) */
void port_Card_GetOwnStoryCharacter(CPUState* ctx) {
    const u32 card = ctx->gpr[4];
    port_frame_enter(ctx, 0x10);
    u32 session = guest_call(ctx, PSO3_Card_GetSession, card);
    u32 r = session ? guest_call(ctx, PSO3_Session_GetStoryCharacter, session) : 0;
    port_frame_leave(ctx, 0x10);
    ctx->gpr[3] = r;
}

/* bytes 0xD-0xF of a stat packet: the card's HP, AP and TP, each 0..99; HP gets bit 0x80
 * unless `keep`. The original has a slip that is kept: a TP above 99 caps the AP byte to 99
 * instead of the TP byte. */
static void put_stats(CPUState* ctx, u32 packet, u32 card, u32 keep) {
    s32 hp = (s32)guest_call(ctx, PSO3_Card_GetHP, card);
    s32 ap = g_s16(ctx, card + CARD_AP_STAT), tp = g_s16(ctx, card + CARD_TP_STAT);
    if (ap < 0) ap = 0;
    if (hp < 0) hp = 0;
    if (tp < 0) tp = 0;
    if (ap > STAT_MAX) ap = STAT_MAX;
    if (tp > STAT_MAX) { port_branch("stat packet: TP above 99 (the original caps AP instead)"); ap = STAT_MAX; }
    if (hp > STAT_MAX) hp = STAT_MAX;
    if (!keep) hp |= STAT_HP_FLAG;
    g_w8(ctx, packet + STATPKT_HP, (u32)hp);
    g_w8(ctx, packet + STATPKT_AP, (u32)ap);
    g_w8(ctx, packet + STATPKT_TP, (u32)tp);
}

/* PSO3_Battle_SendCardStatsEvent(rules, card, source handle, byte, keep) (original: 0x8024815C):
 * a hit packet of kind 2 with the card's current stats */
void port_Battle_SendCardStatsEvent(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], card = ctx->gpr[4], source = ctx->gpr[5], byte = ctx->gpr[6], keep = ctx->gpr[7];
    const u32 f = port_frame_enter(ctx, 0x40);
    const u32 packet = f + STK_PACKET;
    guest_call(ctx, PSO3_BattlePkt_InitKind06, packet);
    guest_call(ctx, PSO3_CardSlotRef_Clear, packet + STATPKT_SOURCE);
    g_w8(ctx, packet + STATPKT_KIND, 2);
    g_w16(ctx, packet + STATPKT_SOURCE, guest_call(ctx, PSO3_Battle_ResolveCardRefOrReport, rules, source, CARDREF_REPORT_ID));
    g_w16(ctx, packet + STATPKT_CARD_ID, guest_call(ctx, PSO3_Card_GetInstanceId, card));
    g_w8(ctx, packet + STATPKT_DELTA, 0);
    g_w8(ctx, packet + STATPKT_BYTE, byte);
    put_stats(ctx, packet, card, keep);
    guest_call(ctx, PSO3_BattlePkt_SwapAndDecodeBody, packet);
    guest_call(ctx, PSO3_Battle_SendEventPacket, g_u32(ctx, rules + RULES_SERVER), packet);
    port_frame_leave(ctx, 0x40);
}

/* PSO3_Card_NotifyStatChange(rules, card, source handle, stat code, delta, clamp to HP, keep)
 * (original: 0x8024825C): tells the clients that a stat of the card is about to change by
 * `delta` (hit packet kind = code | 2: 0xA0 AP, 0x80 TP, 0x20 HP; byte 0xC = -delta). It does not
 * change the stat itself.
 *   - An HP change beyond +-50 means "all of it": to 0, or up to max HP.
 *   - With `clamp`, the delta is cut so that HP + delta stays within max HP; nothing is sent
 *     when that leaves 0. */
void port_Card_NotifyStatChange(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], card = ctx->gpr[4], source = ctx->gpr[5], code = ctx->gpr[6];
    s32 delta = (s32)ctx->gpr[7];
    const u32 clamp = ctx->gpr[8], keep = ctx->gpr[9];
    const u32 f = port_frame_enter(ctx, 0x40);
    const u32 packet = f + STK_PACKET;
    if ((delta > STAT_ALL_DELTA || delta < -STAT_ALL_DELTA) && code == STATCHANGE_HP) {
        if (delta < 0) delta = -(s32)guest_call(ctx, PSO3_Card_GetHP, card);
        else {
            delta = (s32)guest_call(ctx, PSO3_Card_GetMaxHP, card);
            delta -= (s32)guest_call(ctx, PSO3_Card_GetHP, card);
        }
    }
    if (clamp) {
        delta += (s32)guest_call(ctx, PSO3_Card_GetHP, card);
        if ((s32)guest_call(ctx, PSO3_Card_GetMaxHP, card) < delta) delta = (s32)guest_call(ctx, PSO3_Card_GetMaxHP, card);
        delta -= (s32)guest_call(ctx, PSO3_Card_GetHP, card);
        if (delta == 0) { port_frame_leave(ctx, 0x40); return; }
    }
    guest_call(ctx, PSO3_BattlePkt_InitKind06, packet);
    guest_call(ctx, PSO3_CardSlotRef_Clear, packet + STATPKT_SOURCE);
    g_w8(ctx, packet + STATPKT_KIND, code | 2);
    g_w16(ctx, packet + STATPKT_SOURCE, guest_call(ctx, PSO3_Battle_ResolveCardRefOrReport, rules, source, CARDREF_REPORT_ID));
    g_w16(ctx, packet + STATPKT_CARD_ID, guest_call(ctx, PSO3_Card_GetInstanceId, card));
    g_w8(ctx, packet + STATPKT_DELTA, (u32)-delta);
    put_stats(ctx, packet, card, keep);
    guest_call(ctx, PSO3_BattlePkt_SwapAndDecodeBody, packet);
    guest_call(ctx, PSO3_Battle_SendEventPacket, g_u32(ctx, rules + RULES_SERVER), packet);
    port_frame_leave(ctx, 0x40);
}

/* PSO3_Card_HasStatusEffectFromOtherSource(-, card, status, source, other) (original:
 * 0x80249454): looks for the first slot holding `status` whose source is NOT `source`; found:
 * 1 (or, when `other` is given, whether source == other); none: 0 */
void port_Card_HasStatusFromOtherSource(CPUState* ctx) {
    const u32 card = ctx->gpr[4];
    const s32 status = (s32)ctx->gpr[5], source = (int16_t)ctx->gpr[6], other = (int16_t)ctx->gpr[7];
    for (u32 i = 0; i < SLOT_COUNT; i++) {
        u32 slot = card + CARD_STATUS + i * SLOT_SIZE;
        if (g_s8(ctx, slot + SLOT_OPCODE) != status || g_s16(ctx, slot + SLOT_SOURCE) == source) continue;
        ctx->gpr[3] = other == -1 ? 1 : source == other;
        return;
    }
    ctx->gpr[3] = 0;
}

/* PSO3_StatusSlot_IsSourceSuppressed(rules, status slot) (original: 0x802493FC) -> 1 when the
 * card the status came from is silenced (holds status 0x1B): its statuses then count for nothing */
void port_StatusSlot_IsSourceSuppressed(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], slot = ctx->gpr[4];
    port_frame_enter(ctx, 0x10);
    u32 source = guest_call(ctx, PSO3_Ctx_GetCardByHandle, g_u32(ctx, rules + RULES_SERVER), (u32)g_s16(ctx, slot + SLOT_SOURCE));
    u32 r = source ? guest_call(ctx, PSO3_Card_HasStatusFromOtherSource, rules, source, ST_SILENCED, 0xFFFFFFFFu, 0xFFFFFFFFu) : 0;
    if (r) port_branch("IsSourceSuppressed: the source is silenced");
    port_frame_leave(ctx, 0x10);
    ctx->gpr[3] = r;
}

/* PSO3_Card_FindStatusSlotEx(rules, card, status (0x78 = any), source (-1 = any), ability byte
 *     (-1 = any)) (original: 0x802492E4) -> the matching slot with the highest priority, or 0.
 * Slots from silenced sources do not count. The last filter compares byte 0 of the ability
 * slot that made the status. */
void port_Card_FindStatusSlotEx(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], card = ctx->gpr[4];
    const s32 status = (s32)ctx->gpr[5], source = (int16_t)ctx->gpr[6], ability_byte = (int8_t)ctx->gpr[7];
    port_frame_enter(ctx, 0x40);
    u32 best = 0;
    s32 best_priority = 9;
    for (u32 i = 0; i < SLOT_COUNT; i++) {
        u32 slot = card + CARD_STATUS + i * SLOT_SIZE;
        if (g_s8(ctx, slot + SLOT_OPCODE) == 0) continue;
        if (guest_call(ctx, PSO3_StatusSlot_IsSourceSuppressed, rules, slot, guest_call(ctx, PSO3_Card_GetInstanceId, card))) continue;
        if (status != ST_ANY && g_s8(ctx, slot + SLOT_OPCODE) != status) continue;
        if (source != -1 && g_s16(ctx, slot + SLOT_SOURCE) != source) continue;
        u32 ability = guest_call(ctx, PSO3_StatusSlot_GetAbility, rules, slot);
        if (ability_byte != -1 && (!ability || g_s8(ctx, ability) != ability_byte)) continue;
        if (best && g_s8(ctx, slot + SLOT_PRIORITY) <= best_priority) continue;
        best_priority = g_s8(ctx, slot + SLOT_PRIORITY);
        best = slot;
    }
    port_frame_leave(ctx, 0x40);
    ctx->gpr[3] = best;
}

/* PSO3_Battle_RecalcAtkLevel(rules, team) (original: 0x8024A5A4): the team's level (server
 * +0x1B70) = its pool (+0x1B68) / (its count (+0x1B78) x 12), at most 8. The multiplier call
 * in between gets no card and so changes nothing. */
void port_Battle_RecalcAtkLevel(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], team = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x20);
    const u32 p_value = f + STK_PACKET;
    u32 server = g_u32(ctx, rules + RULES_SERVER);
    g_w32(ctx, p_value, (u32)port_div(g_s32(ctx, server + SERVER_TEAM_POOL + team * 4),
                                      (s32)((u32)g_s32(ctx, server + SERVER_TEAM_COUNT + team * 4) * 12u)));
    guest_call(ctx, PSO3_Ability_ApplyMultiplierR, rules, team, p_value, 0);
    s32 level = g_s32(ctx, p_value);
    if (level >= 8) level = 8;
    g_w32(ctx, p_value, (u32)level);
    g_w32(ctx, g_u32(ctx, rules + RULES_SERVER) + SERVER_TEAM_LEVEL + team * 4, (u32)level);
    port_frame_leave(ctx, 0x20);
}

/* PSO3_CardEffect_NullifyVsSpecies(rules, flags, species, card, handle a, handle b) (original:
 * 0x802460F0) -> 1. Against a card of the given species: if card a is one, `card` loses its
 * attack numbers (flag 2) and/or gets defense 99 (flag 0x10); if card b is one, defense 99
 * (flag 0x10). */
void port_CardEffect_NullifyVsSpecies(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], flags = ctx->gpr[4], species = ctx->gpr[5], card = ctx->gpr[6];
    const u32 handle_a = ctx->gpr[7], handle_b = ctx->gpr[8];
    port_frame_enter(ctx, 0x20);
    u32 c = guest_call(ctx, PSO3_Ctx_GetCardByHandle, g_u32(ctx, rules + RULES_SERVER), handle_a), rec;
    if (c && (rec = guest_call(ctx, PSO3_Card_GetDefRecord, c)) != 0 && g_s16(ctx, rec + RECORD_SPECIES) == (int16_t)species) {
        port_branch("NullifyVsSpecies: matched");
        if (flags & NULLIFY_ATTACK) guest_call(ctx, PSO3_Atk_ZeroPower, card + STATUS_BASE);
        if (flags & NULLIFY_DEFENSE) { g_w8(ctx, card + CARD_DEF_TOTAL, 99); g_w8(ctx, card + CARD_DEF_BONUS, 0); }
    }
    c = guest_call(ctx, PSO3_Ctx_GetCardByHandle, g_u32(ctx, rules + RULES_SERVER), handle_b);
    if (c && (rec = guest_call(ctx, PSO3_Card_GetDefRecord, c)) != 0 && g_s16(ctx, rec + RECORD_SPECIES) == (int16_t)species) {
        port_branch("NullifyVsSpecies: matched");
        if (flags & NULLIFY_DEFENSE) { g_w8(ctx, card + CARD_DEF_TOTAL, 99); g_w8(ctx, card + CARD_DEF_BONUS, 0); }
    }
    port_frame_leave(ctx, 0x20);
    ctx->gpr[3] = 1;
}
