/* trigger.c - running the abilities of a card for one trigger (see port.h for the rules of a port, layout.h for the offsets). */
#include "port.h"
#include "layout.h"

/* Stack frame of port_CardAbility_RunTrigger (0x1D0 bytes). The first slots are the outgoing
 * stack arguments of the guest calls (arguments 9 and up). */
enum {
    STK_ARG9 = 0x08,          /* ninth argument (the trigger for the condition test, else 0) */
    STK_ARG10 = 0x0C,         /* tenth argument: ability index */
    STK_ARG11 = 0x10,         /* eleventh argument: address of STK_BLOCKED */
    STK_ARG12 = 0x14,         /* twelfth argument: the other card instance */
    STK_FOR_ALL = 0x18,       /* saved "run for all targets" flag */
    STK_ONLY_TARGET = 0x1C,   /* saved s16: the one target instance that may run (if not for all) */
    STK_BLOCKED = 0x20,       /* u32 written by the interceptor: the status is blocked */
    STK_WHO = 0x24,           /* condition "who" record (player, dice, used-dice flag) */
    STK_ROLL_PACKET = 0x2C,   /* event packet announcing the dice roll */
    STK_PACKET = 0x40,        /* event packet announcing the new status */
    STK_VARS = 0x54,          /* 0x9C bytes of variables for the magnitude text */
    STK_TARGETS = 0xF0        /* array of resolved target card addresses */
};

/* battle event packet (kind 06) fields, relative to the packet object (same names as damage.c / stats.c) */
enum {
    PKT_ATTACKER = 0x08,   /* s16 source card reference */
    PKT_TARGET   = 0x0A,   /* s16 target instance */
    PKT_AMOUNT   = 0x0C,   /* u8 (kind 4: the status duration) */
    PKT_KIND     = 0x10,   /* u8 kind of event (4 = new status, 8 = dice roll) */
    PKT_EFFECT   = 0x11,   /* u8 effect code (kind 4) */
    PKT_BYTE     = 0x13,   /* u8 extra byte (kind 8: the die value) */
    ABILITY_STRIDE = 0x20  /* bytes per ability slot of a card record */
};

/* is this ability's condition (the text at +0x16) true for this target? */
static u32 condition_holds(CPUState* ctx, u32 f, u32 rules, u32 action, u32 target, u32 ability,
                           u32 who, u32 inst, u32 other, s32 random, u32 trigger) {
    g_w32(ctx, f + STK_ARG9, trigger);     /* the ninth argument goes on the stack */
    return guest_call(ctx, PSO3_CardCond_Evaluate, rules, action, target, ability + ABILITY_CONDITION, who, inst, other, (u32)random);
}

/* PSO3_CardAbility_ApplyAbnormalStatus(rules, trigger, card instance, action record, other card
 * instance, run for all targets, or only for this target instance) (original: 0x8024CB78; its
 * debug text is "!set abnormal.."): every ability of the card that has this trigger is put on
 * its targets as a status, and the status then runs at once.
 *
 *   - Nothing happens if the same card (by card number) was already played earlier in this
 *     action: the second copy of an action card does not fire.
 *   - One random number below 99 and the player's dice are drawn once for the whole call.
 *   - For each of the card's three abilities with this trigger:
 *       1. its targets are resolved (at most what PSO3_CardAbility_ResolveTargets gives);
 *       2. effects 0x64..0x66 are all-or-nothing: only if the condition holds for every
 *          target, the ability goes once to the card itself (or, if it is not on the board,
 *          to the other card), without a second condition test;
 *       3. otherwise each target whose condition holds gets the status: the magnitude is
 *          worked out, an interceptor may take it instead, a blocked status gets no slot;
 *       4. the clients are told (event packet, kind 4), and the slot's effect runs if the
 *          call asked for all targets or for exactly this one.
 *   - If any condition or magnitude used the dice, the clients are told the roll (kind 8). */
void port_CardAbility_RunTrigger(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], trigger = ctx->gpr[4], action = ctx->gpr[6], other = ctx->gpr[7];
    const u32 for_all = ctx->gpr[8];
    const s32 only_target = (int16_t)ctx->gpr[9];
    const u32 f = port_frame_enter(ctx, 0x1D0);
    const u32 blocked = f + STK_BLOCKED, who = f + STK_WHO, roll_packet = f + STK_ROLL_PACKET,
              packet = f + STK_PACKET, vars = f + STK_VARS, targets = f + STK_TARGETS;
    const u32 server = g_u32(ctx, rules + RULES_SERVER);
    g_w32(ctx, f + STK_FOR_ALL, for_all);
    g_w16(ctx, f + STK_ONLY_TARGET, (u32)only_target);

    /* the card instance this trigger belongs to, and its record; nothing to do without a record */
    const u32 inst = guest_call(ctx, PSO3_Battle_ResolveCardRefOrReport, rules, ctx->gpr[5], 1);
    const u32 record = guest_call(ctx, PSO3_Card_GetRecordByIdResolved, server, inst);
    if (!record) {
        port_frame_leave(ctx, 0x1D0);
        return;
    }
    guest_call(ctx, PSO3_Ctx_GetCardByHandle, server, inst);
    /* the source of the action (falls back to the second source field when the first is -1) */
    u32 source = guest_call(ctx, PSO3_Battle_ResolveCardRefOrReport, rules, (u32)g_s16(ctx, action + ACTION_SOURCE), 2);
    if ((int16_t)source == -1)
        source = guest_call(ctx, PSO3_Battle_ResolveCardRefOrReport, rules, (u32)g_s16(ctx, action + ACTION_FIELD_62), 3);

    /* a second copy of a card already played in this action stays silent */
    int found_self = 0, same_card_before = 0;
    for (u32 p = action + ACTION_CARDS; g_s16(ctx, p) != -1; p += 2) {
        u32 rec = guest_call(ctx, PSO3_Card_GetRecordByIdResolved, server, (u32)g_s16(ctx, p));
        if (g_s16(ctx, p) == (int16_t)inst) {
            found_self = 1;
            break;
        }
        if (rec && g_u32(ctx, rec) == g_u32(ctx, record)) same_card_before = 1;
    }
    const int silent = found_self && same_card_before;
    if (silent) port_branch("RunTrigger: second copy of an action card stays silent");

    /* one random number below 99 and the player's dice, drawn once for the whole call */
    s32 random = 0;
    int used_dice = 0;
    if (server) random = (int8_t)guest_call(ctx, PSO3_RandBelow, server, 0x63);
    guest_call(ctx, PSO3_EffectWho_Clear, who);
    const u32 player = guest_call(ctx, PSO3_CardHandle_GetPlayerIndex, inst);
    u32 session = 0;
    if ((int16_t)player != -1) session = g_u32(ctx, server + SERVER_SESSIONS + (u32)(int16_t)player * 4);
    const u32 dice = session ? guest_call(ctx, PSO3_Dice_GetValue, session, 1) : 1;
    g_w8(ctx, who + COND_PLAYER, player);
    g_w8(ctx, who + COND_FIELD_1, 3);
    g_w8(ctx, who + COND_DICE, dice);
    g_w8(ctx, who + COND_USED_DICE, 0);

    /* each of the card's three abilities with this trigger */
    for (s32 n = 0; n < 3 && !silent; n++) {
        const u32 ability = record + RECORD_ABILITIES + (u32)n * ABILITY_STRIDE;
        if (g_u8(ctx, ability + ABILITY_EFFECT) == 0) break;
        if (g_s8(ctx, ability + ABILITY_TRIGGER) != (s32)trigger) continue;

        /* step 1: resolve the targets */
        s32 count = (s32)guest_call(ctx, PSO3_CardAbility_ResolveTargets, rules, inst, (u32)n, other, action,
                                    guest_call(ctx, PSO3_ParseDecimal, ability + ABILITY_TARGET_ARG), targets, 1);
        /* step 2: effects 0x64..0x66 are all-or-nothing */
        int unconditional = 0;
        const u8 effect = g_u8(ctx, ability + ABILITY_EFFECT);
        if (effect >= 0x64 && effect <= 0x66 && count > 0) {
            s32 holds = 0;
            for (s32 i = 0; i < count; i++) {
                g_w8(ctx, who + COND_USED_DICE, 0);
                if (condition_holds(ctx, f, rules, action, g_u32(ctx, targets + (u32)i * 4), ability, who, inst, other, random, trigger))
                    holds++;
                if (g_s8(ctx, who + COND_USED_DICE)) used_dice = 1;
            }
            if (holds == count) {
                port_branch("RunTrigger: all-or-nothing ability (0x64..0x66) applies");
                u32 self = guest_call(ctx, PSO3_Ctx_GetCardByHandle, server, inst);
                if (!self) self = guest_call(ctx, PSO3_Ctx_GetCardByHandle, server, other);
                g_w32(ctx, targets, self);
                count = self ? 1 : 0;
                unconditional = 1;
            } else {
                count = 0;
            }
        }

        /* step 3: each target whose condition holds gets the status */
        for (s32 i = 0; i < count; i++) {
            const u32 wanted = targets + (u32)i * 4;
            g_w8(ctx, who + COND_USED_DICE, 0);
            if (unconditional
                || condition_holds(ctx, f, rules, action, g_u32(ctx, wanted), ability, who, inst, other, random, trigger)) {
                guest_call(ctx, PSO3_Mem_Zero9C, vars);
                s32 magnitude = 0;
                if (guest_call(ctx, PSO3_CardAbility_BuildVariables, rules, vars, action, g_u32(ctx, wanted), who, inst, other))
                    magnitude = (int16_t)guest_call(ctx, PSO3_CardAbility_ParseMagnitude, rules, vars, ability + ABILITY_MAGNITUDE, who);

                /* an interceptor may take the status instead of the target */
                g_w32(ctx, blocked, 0);
                u32 wanted_inst = guest_call(ctx, PSO3_Card_GetInstanceId, g_u32(ctx, wanted));
                g_w32(ctx, f + STK_ARG9, 0);
                g_w32(ctx, f + STK_ARG10, (u32)n);
                g_w32(ctx, f + STK_ARG11, blocked);
                g_w32(ctx, f + STK_ARG12, other);
                u32 target = guest_call(ctx, PSO3_Combat_ResolveInterceptor, rules, wanted_inst, 0, 1, source, inst, 0, action);
                if (!target) target = g_u32(ctx, wanted);

                /* put the status on the target unless it is blocked (slot -1) */
                s32 slot;
                if (g_u32(ctx, blocked) || guest_call(ctx, PSO3_Card_IsStatusBlocked, rules, ability, target, inst, other)) {
                    slot = -1;
                } else {
                    slot = (s32)guest_call(ctx, PSO3_Card_ApplyStatusSlot, target, ability, (u32)n, inst, other, (u32)magnitude,
                                           (u32)g_s8(ctx, who + COND_DICE), (u32)random);
                    guest_call(ctx, PSO3_Stub_Nop_O, rules, trigger, 4, vars, PSO3_STR_SET_ABNORMAL, target, g_u8(ctx, ability + ABILITY_EFFECT));
                }
                const u32 status = target + CARD_STATUS + ((u32)slot << 4);
                /* step 4: tell the clients (event packet kind 4) */
                if (slot >= 0) {
                    guest_call(ctx, PSO3_BattlePkt_InitKind06, packet);
                    guest_call(ctx, PSO3_CardSlotRef_Clear, packet + PKT_ATTACKER);
                    g_w8(ctx, packet + PKT_KIND, 4);
                    g_w16(ctx, packet + PKT_ATTACKER, guest_call(ctx, PSO3_Battle_ResolveCardRefOrReport, rules, source, 0x14));
                    g_w16(ctx, packet + PKT_TARGET, guest_call(ctx, PSO3_Card_GetInstanceId, target));
                    g_w8(ctx, packet + PKT_AMOUNT, g_u8(ctx, status + SLOT_DURATION));
                    g_w8(ctx, packet + PKT_EFFECT, g_u8(ctx, ability + ABILITY_EFFECT));
                    guest_call(ctx, PSO3_BattlePkt_SwapAndDecodeBody, packet);
                    guest_call(ctx, PSO3_Battle_SendEventPacket, server, packet);
                }
                /* (the original does this for slot -1 too, which lands on card+0xC0) */
                if (g_s8(ctx, who + COND_USED_DICE)) {
                    if (slot < 0) port_branch("RunTrigger: dice flag written with no slot (card+0xC0)");
                    g_w8(ctx, status + SLOT_FLAGS, g_u8(ctx, status + SLOT_FLAGS) | 1);
                }
                /* run the slot's effect now if the call asked for all targets or for exactly this one */
                if (slot >= 0
                    && (g_u32(ctx, f + STK_FOR_ALL)
                        || (int16_t)guest_call(ctx, PSO3_Card_GetInstanceId, g_u32(ctx, wanted)) == g_s16(ctx, f + STK_ONLY_TARGET)))
                    guest_call(ctx, PSO3_CardAbility_ApplySlotEffect, rules, trigger, status, (u32)slot, action, target, SLOTEVENT_LIVE, 1);
                guest_call(ctx, PSO3_Card_ReplicateState, target, 0);
            }
            if (g_s8(ctx, who + COND_USED_DICE)) used_dice = 1;
        }
    }

    /* tell the clients the dice roll (event packet kind 8) */
    if (used_dice) {
        port_branch("RunTrigger: the dice roll is sent");
        guest_call(ctx, PSO3_BattlePkt_InitKind06, roll_packet);
        guest_call(ctx, PSO3_CardSlotRef_Clear, roll_packet + PKT_ATTACKER);
        g_w8(ctx, roll_packet + PKT_KIND, 8);
        g_w16(ctx, roll_packet + PKT_ATTACKER, guest_call(ctx, PSO3_Battle_ResolveCardRefOrReport, rules, source, 0x15));
        g_w16(ctx, roll_packet + PKT_TARGET, inst);
        g_w8(ctx, roll_packet + PKT_BYTE, g_u8(ctx, who + COND_DICE));
        guest_call(ctx, PSO3_BattlePkt_SwapAndDecodeBody, roll_packet);
        guest_call(ctx, PSO3_Battle_SendEventPacket, server, roll_packet);
    }
    port_frame_leave(ctx, 0x1D0);
}
