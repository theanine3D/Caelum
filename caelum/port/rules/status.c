/* status.c - the nine status slots of a card (see port.h for the rules of a port, layout.h for the offsets). */
#include "port.h"
#include "layout.h"

/* A status slot is 0x10 bytes; a card has nine of them (CARD_STATUS in a live card). */
#define STATUS_SLOT_SIZE 0x10u
#define STATUS_SLOT_COUNT 9
/* The status functions get card+STATUS_BASE; the first slot is at +0x70 of that. */
#define STATUS_FIRST_SLOT 0x70u
/* Priority a freshly written status gets (the lookup keeps the highest). */
#define STATUS_NEW_PRIORITY 10
/* Duration values: >= 0x63 never counts down. */
#define DURATION_PERMANENT_E 0x63 /* duration letter 'e' */
#define DURATION_FIRST_PERMANENT 0x63
#define DURATION_ENDS_NOW 1
#define MAGNITUDE_LIMIT 99 /* status 0x6A: the old magnitude is cut to +-99 */
/* Stack slot of the temporary action context in TickStatusEffects / ResolvePersistence. */
enum { STK_ACTION = 8 };

/* PSO3_Card_FindStatusSlot(card+0x5C, opcode, extra (s16, -1 = any), condition argument (s8,
 *     -1 = any), magnitude (s16, -1 = any), out s16* or 0) (original: 0x80236534) -> 1 if found.
 *
 * Looks through the nine status slots. Without `out` the first match answers. With `out` all
 * slots are looked at and `out` gets the magnitude of the first match, replaced by any later
 * match whose priority byte is higher. */
void port_Card_FindStatusSlot(CPUState* ctx) {
    const u32 slots = ctx->gpr[3] + STATUS_FIRST_SLOT, out = ctx->gpr[8];
    const s32 opcode = (s32)ctx->gpr[4];
    const s32 extra = (int16_t)ctx->gpr[5], cond_arg = (int8_t)ctx->gpr[6], magnitude = (int16_t)ctx->gpr[7];
    s32 best = STATUS_NEW_PRIORITY; /* above any real priority: the first match always wins */
    u32 found = 0;
    for (u32 i = 0; i < STATUS_SLOT_COUNT; i++) {
        u32 slot = slots + i * STATUS_SLOT_SIZE;
        if (opcode != ST_ANY && g_s8(ctx, slot + SLOT_OPCODE) != opcode) continue;
        if (cond_arg != -1 && g_s8(ctx, slot + SLOT_COND_ARG) != cond_arg) continue;
        if (extra != -1 && g_s16(ctx, slot + SLOT_COND) != extra) continue;
        if (magnitude != -1 && g_s16(ctx, slot + SLOT_MAGNITUDE) != magnitude) continue;
        if (!found || g_s8(ctx, slot + SLOT_PRIORITY) > best) {
            if (!out) { ctx->gpr[3] = 1; return; }
            g_w16(ctx, out, (u32)g_s16(ctx, slot + SLOT_MAGNITUDE));
            best = g_s8(ctx, slot + SLOT_PRIORITY);
        }
        found = 1;
    }
    ctx->gpr[3] = found;
}

/* PSO3_Card_QueryStatusEffect(card, opcode, extra, condition argument, magnitude, out)
 * (original: 0x80236614): PSO3_Card_FindStatusSlot on the card's own slots. */
void port_Card_QueryStatusEffect(CPUState* ctx) {
    const u32 card = ctx->gpr[3];
    const u32 a4 = ctx->gpr[4], a5 = ctx->gpr[5], a6 = ctx->gpr[6], a7 = ctx->gpr[7], a8 = ctx->gpr[8];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[3] = guest_call(ctx, PSO3_Card_FindStatusSlot, card + STATUS_BASE, a4, a5, a6, a7, a8);
    port_frame_leave(ctx, 0x10);
}

/* (card, opcode): the original walks the slots for the highest-priority one with this opcode
 * and then returns 0 whatever it found - a function that never worked (hence _BROKEN). */
void port_Card_FindBestStatusSlot(CPUState* ctx) { ctx->gpr[3] = 0; }

/* PSO3_Card_ApplyStatusSlot(card, ability slot, condition argument, source instance, target
 *     instance, magnitude, die (negative = roll), extra byte) (original: 0x80236638)
 * -> the status slot used, or -1 when all nine are taken.
 *
 * Writes a status onto the card. The slot is the one already holding this status from the same
 * source and condition argument (status 0x6A: any slot holding 0x6A), else the first empty one.
 * Whatever was in the slot is removed first. Status 0x6A keeps its old magnitude (cut to +-99)
 * and adds the new one. The duration comes from the ability's duration letter and number:
 *   't' n turns (slot+1)   'a' n in the second counter (slot+2)   'e' 0x63 = permanent
 *   'f' 0x64               'r' 0x66                                others: left as removed
 * Finally the card's slots are sorted by rank. */
void port_Card_ApplyStatusSlot(CPUState* ctx) {
    const u32 card = ctx->gpr[3], ability = ctx->gpr[4];
    const u32 cond_arg = ctx->gpr[5], source = ctx->gpr[6], target = ctx->gpr[7], magnitude = ctx->gpr[8];
    const u32 die = ctx->gpr[9], extra = ctx->gpr[10];
    port_frame_enter(ctx, 0x40);
    s32 index = -1;
    for (s32 i = 0; i < STATUS_SLOT_COUNT; i++) {
        u32 slot = card + CARD_STATUS + (u32)i * STATUS_SLOT_SIZE;
        u32 effect = g_u8(ctx, ability + ABILITY_EFFECT);
        if (g_s8(ctx, slot + SLOT_OPCODE) != (s32)effect) continue;
        if (effect != ST_STACKING
            && (g_s8(ctx, slot + SLOT_COND_ARG) != (int8_t)cond_arg || g_s16(ctx, slot + SLOT_COND) != (int16_t)source))
            continue;
        index = i;
        break;
    }
    for (s32 i = 0; index < 0 && i < STATUS_SLOT_COUNT; i++)
        if (g_s8(ctx, card + CARD_STATUS + (u32)i * STATUS_SLOT_SIZE + SLOT_OPCODE) == 0) index = i;
    if (index < 0) { port_branch("ApplyStatusSlot: no free slot"); port_frame_leave(ctx, 0x40); ctx->gpr[3] = 0xFFFFFFFFu; return; }

    const u32 slot = card + CARD_STATUS + (u32)index * 0x10;
    s32 old = 0;
    if (g_u8(ctx, ability + ABILITY_EFFECT) == ST_STACKING && g_u8(ctx, slot + SLOT_OPCODE) == ST_STACKING) {
        port_branch("ApplyStatusSlot: status 0x6A adds up");
        old = g_s16(ctx, slot + SLOT_MAGNITUDE);
    }
    if (old > MAGNITUDE_LIMIT) old = MAGNITUDE_LIMIT;
    if (old < -MAGNITUDE_LIMIT) old = -MAGNITUDE_LIMIT;
    guest_call(ctx, PSO3_CardAbility_RemoveEffect, g_u32(ctx, g_u32(ctx, card + CARD_SERVER) + SERVER_RULES), slot, card);
    g_w8(ctx, slot + SLOT_OPCODE, g_u8(ctx, ability + ABILITY_EFFECT));
    g_w16(ctx, slot + SLOT_COND, source);
    g_w16(ctx, slot + SLOT_TARGET, target);
    g_w8(ctx, slot + SLOT_COND_ARG, cond_arg);
    g_w8(ctx, slot + SLOT_PRIORITY, STATUS_NEW_PRIORITY);
    if ((int16_t)die >= 0) g_w8(ctx, slot + SLOT_DIE, die);
    else g_w8(ctx, slot + SLOT_DIE, guest_call(ctx, PSO3_Dice_GetValue, g_u32(ctx, card + CARD_SESSION), 1));
    g_w8(ctx, slot + SLOT_FIELD_4, 0);
    s32 total = (int16_t)magnitude + old;
    g_w16(ctx, slot + SLOT_MAGNITUDE, (u32)total);
    g_w8(ctx, slot + SLOT_MAGNITUDE_BYTE, (u32)total);
    g_w8(ctx, slot + SLOT_FIELD_C, extra);
    u32 number = guest_call(ctx, PSO3_ParseDecimal, ability + ABILITY_DURATION_N);
    switch (g_s8(ctx, ability + ABILITY_DURATION)) {
    case 't': g_w8(ctx, slot + SLOT_DURATION, number); break;
    case 'a': g_w8(ctx, slot + SLOT_COUNTER2, number); break;
    case 'e': g_w8(ctx, slot + SLOT_DURATION, DURATION_PERMANENT_E); break;
    case 'f': g_w8(ctx, slot + SLOT_DURATION, DURATION_F); break;
    case 'r': g_w8(ctx, slot + SLOT_DURATION, DURATION_R); break;
    default: break;
    }
    guest_call(ctx, PSO3_Card_SortStatusSlotsByRank, g_u32(ctx, g_u32(ctx, card + CARD_SERVER) + SERVER_RULES), card);
    port_frame_leave(ctx, 0x40);
    ctx->gpr[3] = (u32)index;
}

/* PSO3_Card_TickStatusEffects(card) (original: 0x80238980) - the status countdown.
 * Slots are visited from the last to the first. A status whose persistence test fails (or whose
 * card is destroyed) gets duration 1, so it ends now. Every non-permanent status loses one turn
 * and is removed at 0. Then the card's turn abilities run. */
void port_Card_TickStatusEffects(CPUState* ctx) {
    const u32 card = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x80);
    const u32 action = f + STK_ACTION;
    g_w32(ctx, card + CARD_TICK_COUNT, g_u32(ctx, card + CARD_TICK_COUNT) + 1);
    for (s32 i = STATUS_SLOT_COUNT - 1; i >= 0; i--) {
        u32 slot = card + CARD_STATUS + (u32)i * STATUS_SLOT_SIZE;
        if (g_s8(ctx, slot + SLOT_OPCODE) == 0) continue;
        guest_call(ctx, PSO3_ActionCtx_PrepareExec, action);
        if ((g_u32(ctx, card + CARD_FLAGS) & CARD_FLAG_DESTROYED)
            || !guest_call(ctx, PSO3_CardAbility_EvaluatePersistence,
                           g_u32(ctx, g_u32(ctx, card + CARD_SERVER) + SERVER_RULES), slot, action, card)) {
            port_branch("TickStatus: persistence lost, status ends now");
            g_w8(ctx, slot + SLOT_DURATION, DURATION_ENDS_NOW);
        }
        s32 left = g_s8(ctx, slot + SLOT_DURATION);
        if (left >= DURATION_FIRST_PERMANENT) continue;
        left = (int8_t)(left - 1);
        g_w8(ctx, slot + SLOT_DURATION, (u32)left);
        if (left > 0) continue;
        port_branch("TickStatus: a status ran out");
        guest_call(ctx, PSO3_CardAbility_RemoveEffect, g_u32(ctx, g_u32(ctx, card + CARD_SERVER) + SERVER_RULES), slot, card);
    }
    guest_call(ctx, PSO3_CardAbility_ExecuteForTurnPlayerAlt, g_u32(ctx, g_u32(ctx, card + CARD_SERVER) + SERVER_RULES), card);
    port_frame_leave(ctx, 0x80);
}

/* PSO3_CardAbility_ResolvePersistenceAndPower(card, check first) (original: 0x802387DC).
 * Goes through the status slots from the last to the first: a status whose persistence test
 * fails is removed; one with duration 0 counts its second counter (slot+2) down and is removed
 * at 0. Then the card's attack power and its incoming power (with no attacker: cleared) are
 * recomputed, and the card is replicated if a status went away. */
void port_Card_ResolvePersistence(CPUState* ctx) {
    const u32 card = ctx->gpr[3], check = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x90);
    const u32 action = f + STK_ACTION;
    int changed = 0;
    for (s32 i = STATUS_SLOT_COUNT - 1; i >= 0; i--) {
        u32 slot = card + CARD_STATUS + (u32)i * STATUS_SLOT_SIZE;
        if (g_s8(ctx, slot + SLOT_OPCODE) == 0) continue;
        if (check && !guest_call(ctx, PSO3_StatusSlot_StillValid, g_u32(ctx, g_u32(ctx, card + CARD_SERVER) + SERVER_RULES), slot))
            continue;
        guest_call(ctx, PSO3_ActionCtx_PrepareExec, action);
        if (!guest_call(ctx, PSO3_CardAbility_EvaluatePersistence, g_u32(ctx, g_u32(ctx, card + CARD_SERVER) + SERVER_RULES),
                        slot, action, card)) {
            port_branch("ResolvePersistence: persistence lost, status removed");
            guest_call(ctx, PSO3_CardAbility_RemoveEffect, g_u32(ctx, g_u32(ctx, card + CARD_SERVER) + SERVER_RULES), slot, card);
            changed = 1;
            continue;
        }
        if (g_s8(ctx, slot + SLOT_DURATION) != 0) continue;
        s32 left = (int8_t)(g_u8(ctx, slot + SLOT_COUNTER2) - 1);
        g_w8(ctx, slot + SLOT_COUNTER2, (u32)left);
        if (left > 0) continue;
        port_branch("ResolvePersistence: second counter ran out, status removed");
        guest_call(ctx, PSO3_CardAbility_RemoveEffect, g_u32(ctx, g_u32(ctx, card + CARD_SERVER) + SERVER_RULES), slot, card);
        changed = 1;
    }
    guest_call(ctx, PSO3_Card_ComputeAttackPower, card, 1, 0);
    guest_call(ctx, PSO3_Card_ComputeIncomingPower, card, 0, 0);
    if (changed) guest_call(ctx, PSO3_Card_ReplicateState, card, 0);
    port_frame_leave(ctx, 0x90);
}
