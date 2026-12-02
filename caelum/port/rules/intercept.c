/* intercept.c - which card takes a hit instead of the target (see port.h for the rules of a port, layout.h for the offsets). */
#include "port.h"
#include "layout.h"

/* Stack frame of port_Combat_ResolveInterceptor (frame size INTC_FRAME_SIZE) and a few constants. */
enum {
    INTC_FRAME_SIZE     = 0x240,
    STK_SECOND_KIND     = 0x08,     /* u32: argument 4 saved for the callees */
    STK_POSE            = 0x0C,     /* u8[3]: board pose of the target */
    STK_HANDLES         = 0x10,     /* s16[]: handles of the cards found in range */
    STK_MASK            = 0x58,     /* range mask built by Board_BuildRangeMask */
    STK_P_REDIRECT      = 0x248,    /* caller's stack argument: &redirect */
    STK_COND_ARG        = 0x24C,    /* caller's stack argument: condition argument */
    STK_P_CANCEL        = 0x250,    /* caller's stack argument: &cancel */
    STK_COND_ID         = 0x256,    /* caller's stack argument: s16 condition id (low half of the word) */
    INTC_PHASE_BATTLE   = 4,        /* the only battle phase in which hits are intercepted */
    INTC_STATUS_SLOTS   = 9,        /* status slots per card */
    INTC_SLOT_SIZE      = 0x10,     /* bytes per status slot */
    INTC_SESSION_CARDS  = 8,        /* cards per player session */
    INTC_PLAYERS        = 4,
    INTC_RANGE_MASK_ID  = 0xD9,     /* range shape passed to Board_BuildRangeMask */
    INTC_BOARD_RANGE    = 0x20      /* offset in the board object of the range data */
};

typedef struct {
    u32 rules, target, attacker;        /* target / attacker: live cards, may be 0 */
    u32 target_h, attacker_h, other_h;  /* the handles as passed (compared as s16) */
    u32 direct, second_kind, mode;      /* arguments 3, 4 and 7 */
    u32 p_redirect, p_cancel;           /* optional outputs */
    s32 cond_arg, cond_id;              /* the last two stack arguments */
    s32 atk75, immune, side, target_player;
    u32 cards[INTERCEPTOR_MAX];
    s32 count;
} Interceptor;

/* one status slot of a possible interceptor `c` (of player `player`); returns 1 when `c` is the
 * answer at once (status 0x76) */
static int interceptor_slot(CPUState* ctx, Interceptor* q, u32 c, u32 slot, s32 player) {
    u32 server = g_u32(ctx, q->rules + RULES_SERVER);
    if (q->mode == 0
        && guest_call(ctx, PSO3_StatusSlot_IsSourceSuppressed, q->rules, slot, guest_call(ctx, PSO3_Card_GetInstanceId, c)))
        return 0;
    if (g_s8(ctx, slot + SLOT_OPCODE) == 0) return 0;
    u32 inst = guest_call(ctx, PSO3_Card_GetInstanceId, c);
    if (!guest_call(ctx, PSO3_StatusSlot_EvalConditionByHandles, g_u32(ctx, server + SERVER_COND_CTX),
                    (u32)g_s16(ctx, slot + SLOT_COND), inst, q->attacker_h, (u32)g_s8(ctx, slot + SLOT_COND_ARG), (u32)q->atk75))
        return 0;
    int add = 0;
    switch (g_s8(ctx, slot + SLOT_OPCODE)) {
    case ST_FORCED_TARGET:
        if (q->mode != 0 || !q->direct) return 0;
        if ((int16_t)q->target_h == g_s16(ctx, slot + SLOT_TARGET)) {
            port_branch("Interceptor: status 0x76, target accepted");
            if (q->p_redirect) g_w32(ctx, q->p_redirect, 0);
            return 1;
        }
        port_branch("Interceptor: status 0x76, wrong target (hit cancelled)");
        if (q->p_redirect) g_w32(ctx, q->p_redirect, 1);
        return 0;
    case ST_GUARD_ONE:
        if (q->immune || q->mode != 0 || !q->direct) return 0;
        if ((int16_t)q->target_h != g_s16(ctx, slot + SLOT_TARGET)) return 0;
        port_branch("Interceptor: status 0x39 guard");
        add = 1;
        break;
    case ST_GUARD_ONE_B:
        if (q->immune || q->mode != 0 || !q->second_kind) return 0;
        if ((int16_t)q->target_h != g_s16(ctx, slot + SLOT_TARGET)) return 0;
        port_branch("Interceptor: status 0x3A guard");
        q->cards[q->count++] = c;
        if (q->cond_arg < 0 || (int16_t)q->other_h == -1) return 0;
        inst = guest_call(ctx, PSO3_Card_GetInstanceId, c);
        /* the argument order differs from the call above - kept exactly as the original passes it */
        if (!guest_call(ctx, PSO3_StatusSlot_EvalConditionByHandles,
                        g_u32(ctx, g_u32(ctx, q->rules + RULES_SERVER) + SERVER_COND_CTX),
                        q->other_h, (u32)q->cond_id, inst, (u32)q->cond_arg, (u32)q->atk75)
            && q->p_cancel)
            g_w32(ctx, q->p_cancel, 1);
        return 0;
    case ST_GUARD_MULTI:
        if (q->immune || q->mode != 0 || !q->attacker) return 0;
        if (g_s8(ctx, q->attacker + ATK_TARGET_COUNT) <= 1 || !q->direct) return 0;
        if (q->side != (s32)guest_call(ctx, PSO3_Card_GetSide, c)) return 0;
        port_branch("Interceptor: status 0x3B guard");
        add = 1;
        break;
    case ST_GUARD_SC:
        if (q->immune || q->mode == 0) return 0;
        if (!q->direct && !q->second_kind) return 0;
        if (q->target_player != player || !q->target) return 0;
        if (g_u8(ctx, guest_call(ctx, PSO3_Card_GetDefRecord, q->target) + RECORD_TYPE) != 1
            && g_s8(ctx, guest_call(ctx, PSO3_Card_GetDefRecord, q->target) + RECORD_TYPE) != 0)
            return 0;
        port_branch("Interceptor: status 0x43 guard");
        add = 1;
        break;
    default:
        return 0;
    }
    if (add) q->cards[q->count++] = c;
    return 0;
}

/* PSO3_Combat_ResolveInterceptor(rules, target handle, direct, second kind, attacker handle,
 *     other handle, mode, pose argument, [stack:] &redirect, condition argument, &cancel,
 *     condition id) (original: 0x80244318) -> the card that takes the hit instead, or 0.
 *
 * Only in battle phase 4 with a positive value at server+0x40 (PSO3_Object_GetSigned40), and
 * never when the target is the attacker or the "other" card.
 *   1. Status 0x5D on the target itself (mode 0, attacker not immune): the hit goes to a random
 *      creature/item in range of the target (chosen with the owner's two dice), if there is one.
 *   2. Every living card of every player is searched for guard statuses (see the enum); up to
 *      0x24 candidates are collected. Status 0x76 answers at once.
 *   3. No candidate -> 0. If a candidate IS the other card (or, with no other card, the
 *      attacker), nobody intercepts. One candidate -> it; several -> the target owner's dice pick
 *      (mode 1: always the first).
 * The original also keeps a flag per candidate that would return it immediately, but nothing ever
 * sets the flag, so that loop is left out. */
void port_Combat_ResolveInterceptor(CPUState* ctx) {
    Interceptor q;
    q.rules = ctx->gpr[3]; q.target_h = ctx->gpr[4]; q.direct = ctx->gpr[5]; q.second_kind = ctx->gpr[6];
    q.attacker_h = ctx->gpr[7]; q.other_h = ctx->gpr[8]; q.mode = ctx->gpr[9];
    const u32 pose_arg = ctx->gpr[10];
    const u32 f = port_frame_enter(ctx, INTC_FRAME_SIZE);
    const u32 pose = f + STK_POSE, handles = f + STK_HANDLES, mask = f + STK_MASK;
    q.p_redirect = g_u32(ctx, f + STK_P_REDIRECT);
    q.cond_arg = g_s32(ctx, f + STK_COND_ARG);
    q.p_cancel = g_u32(ctx, f + STK_P_CANCEL);
    q.cond_id = g_s16(ctx, f + STK_COND_ID);
    q.count = 0;
    g_w32(ctx, f + STK_SECOND_KIND, q.second_kind);
#define RETURN(v) do { ctx->gpr[3] = (v); port_frame_leave(ctx, INTC_FRAME_SIZE); return; } while (0)

    /* look up the live cards, the target owner, and the board pose; clear both optional outputs */
    q.attacker = guest_call(ctx, PSO3_Ctx_GetCardByHandle, g_u32(ctx, q.rules + RULES_SERVER), q.attacker_h);
    q.target = guest_call(ctx, PSO3_Ctx_GetCardByHandle, g_u32(ctx, q.rules + RULES_SERVER), q.target_h);
    q.target_player = (int16_t)guest_call(ctx, PSO3_CardHandle_GetPlayerIndex, q.target_h);
    q.side = -1;
    if (q.p_redirect) g_w32(ctx, q.p_redirect, 0);
    if (q.target) q.side = (s32)guest_call(ctx, PSO3_Card_GetSide, q.target);
    if (q.p_cancel) g_w32(ctx, q.p_cancel, 0);
    if (q.target) {
        guest_call(ctx, PSO3_Card_GetBoardPose, q.rules, pose, q.target, pose_arg, q.attacker);
    } else {
        g_w8(ctx, pose, 0); g_w8(ctx, pose + 1, 0); g_w8(ctx, pose + 2, 0);
    }
    q.atk75 = q.attacker ? g_s8(ctx, q.attacker + CARD_ATK_FIELD75) : 0;

    /* early outs: wrong phase, no positive value at server+0x40, target is the attacker or the other card */
    if (guest_call(ctx, PSO3_Ctx_GetPhase, g_u32(ctx, q.rules + RULES_SERVER)) != INTC_PHASE_BATTLE) RETURN(0);
    if ((s32)guest_call(ctx, PSO3_Object_GetSigned40, g_u32(ctx, q.rules + RULES_SERVER)) <= 0) RETURN(0);
    if ((int16_t)q.target_h == (int16_t)q.attacker_h) RETURN(0);
    if ((int16_t)q.target_h == (int16_t)q.other_h) RETURN(0);

    /* the attacker ignores guards when the target player's bit is set in its immunity bits */
    q.immune = 0;
    if (q.target_player != -1 && q.attacker
        && guest_call(ctx, PSO3_BitSet_TestAt24, q.attacker + ATK_IMMUNE_BITS,
                      g_u32(ctx, PSO3_PLAYER_BIT_TABLE + (u32)q.target_player * 4)))
        q.immune = 1;

    /* 1. status 0x5D on the target: a random other card in range takes it */
    if (q.target && !(g_u32(ctx, q.target + CARD_FLAGS) & 3)) {
        for (u32 i = 0; i < INTC_STATUS_SLOTS; i++) {
            u32 slot = q.target + CARD_STATUS + i * INTC_SLOT_SIZE;
            if (q.mode == 0
                && guest_call(ctx, PSO3_StatusSlot_IsSourceSuppressed, q.rules, slot,
                              guest_call(ctx, PSO3_Card_GetInstanceId, q.target)))
                continue;
            if (g_s8(ctx, slot + SLOT_OPCODE) == 0) continue;
            u32 inst = guest_call(ctx, PSO3_Card_GetInstanceId, q.target);
            if (!guest_call(ctx, PSO3_StatusSlot_EvalConditionByHandles,
                            g_u32(ctx, g_u32(ctx, q.rules + RULES_SERVER) + SERVER_COND_CTX),
                            (u32)g_s16(ctx, slot + SLOT_COND), inst, q.attacker_h,
                            (u32)g_s8(ctx, slot + SLOT_COND_ARG), (u32)q.atk75))
                continue;
            if (g_u8(ctx, slot + SLOT_OPCODE) != ST_RANDOM_REDIRECT) continue;
            if (q.immune || q.mode != 0) continue;
            u32 session = guest_call(ctx, PSO3_Card_GetSession, q.target);
            if (!session) continue;
            port_branch("Interceptor: status 0x5D (random redirect) looked for cards");
            guest_call(ctx, PSO3_Board_BuildRangeMask, mask, INTC_RANGE_MASK_ID, pose, g_u32(ctx, q.rules + RULES_BOARD) + INTC_BOARD_RANGE);
            s32 found = (s32)guest_call(ctx, PSO3_Board_QueryCardsInRange, session, handles, mask, pose, 0xFFFFFFFFu);
            s32 kept = 0;
            for (s32 k = 0; k < found; k++) {
                s32 h = g_s16(ctx, handles + (u32)k * 2);
                if (h == (int16_t)q.attacker_h || h == (int16_t)q.other_h || h == (int16_t)q.target_h) continue;
                u32 rec = guest_call(ctx, PSO3_Card_GetRecordByIdResolved, g_u32(ctx, q.rules + RULES_SERVER), (u32)h);
                if (!rec) continue;
                /* keep only cards whose record type is not 0/1 */
                s32 type = g_s8(ctx, rec + RECORD_TYPE);
                if (type == 0 || type == 1) continue;                   /* not a Story Character */
                g_w16(ctx, handles + (u32)kept * 2, g_u16(ctx, handles + (u32)k * 2));
                kept++;
            }
            if (kept > 0) {
                port_branch("Interceptor: status 0x5D redirected the hit");
                /* the owner's two dice choose among the kept cards */
                s32 a = (s32)guest_call(ctx, PSO3_Dice_GetValue, session, 2);
                s32 b = (s32)guest_call(ctx, PSO3_Dice_GetValue, session, 1);
                u32 pick = (u32)g_s16(ctx, handles + (u32)((b + a) % kept) * 2);
                RETURN(guest_call(ctx, PSO3_Ctx_GetCardByHandle, g_u32(ctx, q.rules + RULES_SERVER), pick));
            }
        }
    }

    /* 2. guards among all living cards */
    for (s32 player = 0; player < INTC_PLAYERS; player++) {
        u32 session = guest_call(ctx, PSO3_Ctx_GetPlayerSession, g_u32(ctx, q.rules + RULES_SERVER), (u32)player);
        if (!session) continue;
        for (u32 n = 0; n < INTC_SESSION_CARDS; n++) {
            u32 c = guest_call(ctx, PSO3_Session_GetCardAt, session, n);
            if (!c || (g_u32(ctx, c + CARD_FLAGS) & 3)) continue;
            for (u32 i = 0; i < INTC_STATUS_SLOTS && q.count < INTERCEPTOR_MAX; i++)
                if (interceptor_slot(ctx, &q, c, c + CARD_STATUS + i * INTC_SLOT_SIZE, player)) RETURN(c);
        }
        u32 sc = guest_call(ctx, PSO3_Session_GetStoryCharacter, session);
        if (!sc || (g_u32(ctx, sc + CARD_FLAGS) & 3)) continue;
        for (u32 i = 0; i < INTC_STATUS_SLOTS && q.count < INTERCEPTOR_MAX; i++)
            if (interceptor_slot(ctx, &q, sc, sc + CARD_STATUS + i * INTC_SLOT_SIZE, player)) RETURN(sc);
    }

    /* 3. choose: nobody if a candidate is the other card (or the attacker); else one or the dice pick */
    if (q.count == 0) RETURN(0);
    for (s32 i = 0; i < q.count; i++) {
        s32 other = (int16_t)q.other_h;
        if (other == (int16_t)guest_call(ctx, PSO3_Card_GetInstanceId, q.cards[i])
            || (other == -1 && (int16_t)q.attacker_h == (int16_t)guest_call(ctx, PSO3_Card_GetInstanceId, q.cards[i]))) {
            port_branch("Interceptor: the guard is the attacker itself - nobody intercepts");
            RETURN(0);
        }
    }
    /* a single candidate, or mode 1, always takes the first */
    s32 pick = 0;
    u32 session = guest_call(ctx, PSO3_Card_GetSession, q.target);
    if (session && q.count > 1) {
        port_branch("Interceptor: several guards, dice pick");
        s32 sum = 0;
        if (q.mode == 0) {
            s32 a = (s32)guest_call(ctx, PSO3_Dice_GetValue, session, 2);
            sum = (s32)guest_call(ctx, PSO3_Dice_GetValue, session, 1) + a;
        }
        pick = sum % q.count;
    }
    port_branch("Interceptor: a guard takes the hit");
    RETURN(q.cards[pick]);
#undef RETURN
}
