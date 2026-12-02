/* p1c.c - battle action execution: resolving an action's targets and running the action queue that
 * notifies the character figures (builder plan priority 1: these differ between the PAL and the
 * USA/Japan discs).
 *
 *   0x8023F150 PSO3_Action_ResolveTargets
 *   0x80217754 PSO3_Action_ExecAndNotifyFigures
 */
#include "port.h"
#include "layout.h"

/* ---- callees layout.h does not name (addresses from ghidra_scripts/ApplyPsoNames.txt) ---- */
static const u32 K_Battle_ResolveCardRefOrReport_Thunk = PSO3_Battle_ResolveCardRefOrReport_Thunk; /* (server, handle, code) */
static const u32 K_Card_CheckSlot96Equals15     = PSO3_Card_CheckSlot96Equals15;
static const u32 K_ActionRecord_Init            = PSO3_ActionRecord_Init;
static const u32 K_ActionRecord_Copy            = PSO3_ActionRecord_Copy;  /* (dst, src) */
static const u32 K_ActionRecord_Copy_Thunk      = PSO3_ActionRecord_Copy_Thunk;  /* (pool, consumed) drops the first records */
static const u32 K_ActionPool_Contains          = PSO3_ActionPool_Contains;
static const u32 K_ActionPool_CheckFirstState   = PSO3_ActionPool_CheckFirstState;
static const u32 K_ActionPool_FindNthPhase56Record = PSO3_ActionPool_FindNthPhase56Record;
static const u32 K_ActionPool_CheckFlag         = PSO3_ActionPool_CheckFlag;
static const u32 K_Action_CheckFields           = PSO3_Action_CheckFields;
static const u32 K_Action_BroadcastToFigures    = PSO3_Action_BroadcastToFigures;  /* (pool, battle, record, step) -> handled */
static const u32 K_PlayerState_HasPendingMove   = PSO3_PlayerState_HasPendingMove;
static const u32 K_BattlePlayer_IsOutOfOpponents = PSO3_BattlePlayer_IsOutOfOpponents;
static const u32 K_Battle_FindAssistEntry       = PSO3_Battle_FindAssistEntry;
static const u32 K_Card_HasBlockingCondition    = PSO3_Card_HasBlockingCondition;
static const u32 K_Global_SetFieldAndBit2       = PSO3_Global_SetFieldAndBit2;
static const u32 K_Object_Get10B                = PSO3_Object_Get10B;
static const u32 K_Object_SetFloat40C           = PSO3_Object_SetFloat40C;
static const u32 K_Object_SetFlagF0             = PSO3_Object_SetFlagF0;
static const u32 K_Object_Clear28               = PSO3_Object_Clear28;
static const u32 K_Creature_CheckSlotFlag       = PSO3_Creature_CheckSlotFlag;
static const u32 K_Window_ApplyPreset_b         = PSO3_Window_ApplyPreset_b;
static const u32 K_UIObject_SetFlag0x10ViaThunk2 = PSO3_UIObject_SetFlag0x10ViaThunk2;

/* u32[4]: the attacker bit (tested in card+0x5C's bit set) that selects the "re-aim at a living card
 * of that player" rule below, one per player slot (table contents not decoded) */
static const u32 K_TARGET_RULE_BITS = G_TARGET_RULE_BITS;
static const u32 K_CAMERA_ZOOM_F    = GUEST_R2 - 0x42C4;          /* f32 handed to Object_SetFloat40C */
static const u32 K_SE_BLOCK_CHAIN   = 0x40059477u;                /* sound id played for a 0x800-flagged chain */

/* ======================================================================================
 * PSO3_Action_ResolveTargets
 * ====================================================================================== */

/* the action an attack resolves (r4) */
enum {
    ACT_ATTACKER   = 0x04,   /* s16: the attacking card's handle */
    ACT_TARGETS    = 0x08,   /* s16[0x24]: target handles, -1 terminated */
    ACT_MAX_TARGETS = 0x24,
};
/* codes handed to PSO3_Battle_ResolveCardRefOrReport (negated by the thunk) */
enum { REF_ATTACKER = 3, REF_FINAL = 4, REF_TARGET = 5, REF_INTERCEPT_IN = 7, REF_INTERCEPT_OUT = 8 };
/* stack slots of port_Action_ResolveTargets */
enum {
    STK_REDIRECT     = 0x08,   /* the interceptor call's stack args: &redirect = 0, */
    STK_REDIRECT_ARG = 0x0C,   /*   condition arg = -1, */
    STK_CANCEL       = 0x10,   /*   &cancel = 0, */
    STK_COND_ID      = 0x14,   /*   condition id = -1 */
    STK_HIT          = 0x18,   /* s16[]: cards that take the hits */
    STK_FOUND        = 0x64,   /* s16[]: instance ids collected per player */
};

static u32 resolve_ref(CPUState* ctx, u32 server, u32 handle, u32 code) {
    return guest_call(ctx, K_Battle_ResolveCardRefOrReport_Thunk, server, handle, code);
}
static u32 target_at(CPUState* ctx, u32 action, s32 i) { return (u32)g_s16(ctx, action + ACT_TARGETS + 2 * (u32)i); }
static void push_s16(CPUState* ctx, u32 list, s32* n, u32 v) { g_w16(ctx, list + 2 * (u32)*n, v); (*n)++; }
static int card_destroyed(CPUState* ctx, u32 c) { return (g_u32(ctx, c + CARD_FLAGS) & CARD_FLAG_DESTROYED) != 0; }

/* A living card of `session` other than the one with instance `handle`; with `want_slot96` only one whose
 * record has 0x15 at +0x96 (PSO3_Card_CheckSlot96Equals15). 0 if none. */
static u32 find_replacement(CPUState* ctx, u32 session, u32 action, s32 i, int want_slot96) {
    for (u32 k = 0; k < 8; k++) {
        u32 c = guest_call(ctx, PSO3_Session_GetCardAt, session, k);
        if (!c) continue;
        if ((int16_t)guest_call(ctx, PSO3_Card_GetInstanceId, c) == (s32)target_at(ctx, action, i)) continue;
        if (card_destroyed(ctx, c)) continue;
        if (want_slot96 && !guest_call(ctx, K_Card_CheckSlot96Equals15, c)) continue;
        return c;
    }
    return 0;
}

/** 8023F150 PSO3_Action_ResolveTargets (303 instructions).
 * r3 = the battle server, r4 = the action. Rewrites the action's target list (+8, -1 terminated):
 *   1. No attacker card -> the list becomes empty.
 *   2. Per player p (0..3), in list order: if the attacker has bit K_TARGET_RULE_BITS[p] set, the
 *      living targets of player p are kept; if all of them are gone and the player has no living card
 *      left, its Story Character (record type 0) takes their place. Without the bit, a living target
 *      stays as it is; a destroyed ITEM target is replaced by another living card of that player
 *      (preferring one whose record +0x96 is 0x15), else by the Story Character.
 *   3. Every collected id goes through ResolveCardRef(4) into the list.
 *   4. Every target is then offered to PSO3_Combat_ResolveInterceptor (direct, mode 1); the card that
 *      takes the hit (or the target) goes through ResolveCardRef(8) and ResolveCardRef(4) into the list.
 * No result. */
void port_Action_ResolveTargets(CPUState* ctx) {
    const u32 server = ctx->gpr[3], action = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0xF0);
    const u32 found = sp + STK_FOUND;        /* s16[]: instance ids collected in step 2 */
    const u32 hit = sp + STK_HIT;          /* s16[]: resolved cards that take the hits (step 4) */

    u32 card = guest_call(ctx, PSO3_Ctx_GetCardByHandle, server,
                          resolve_ref(ctx, server, (u32)g_s16(ctx, action + ACT_ATTACKER), REF_ATTACKER));
    if (!card) {
        g_w16(ctx, action + ACT_TARGETS, 0xFFFFu);
        port_frame_leave(ctx, 0xF0);
        return;
    }

    s32 n = 0;
    for (s32 p = 0; p < 4; p++) {
        if (guest_call(ctx, PSO3_BitSet_TestAt24, card + ATK_IMMUNE_BITS, g_u32(ctx, K_TARGET_RULE_BITS + 4 * (u32)p))) {
            s32 alive = 0, gone = 0;
            u32 session = guest_call(ctx, PSO3_Ctx_GetPlayerSession, server, (u32)p);
            if (!session) continue;
            s32 living = (s32)guest_call(ctx, PSO3_Session_CountLivingCards, session);
            for (s32 i = 0; i < ACT_MAX_TARGETS && (s32)target_at(ctx, action, i) != -1; i++) {
                if ((int16_t)guest_call(ctx, PSO3_CardHandle_GetPlayerIndex, target_at(ctx, action, i)) != p) continue;
                u32 c = guest_call(ctx, PSO3_Ctx_GetCardByHandle, server, target_at(ctx, action, i));
                if (!c || card_destroyed(ctx, c)) {
                    gone++;
                } else {
                    alive++;
                    push_s16(ctx, found, &n, guest_call(ctx, PSO3_Card_GetInstanceId, c));
                }
            }
            if (alive == 0 && gone > 0 && living <= 0) {
                u32 sc = guest_call(ctx, PSO3_Session_GetStoryCharacter, session);
                if (sc && guest_call(ctx, PSO3_Card_GetDefRecord, sc)
                    && g_s8(ctx, guest_call(ctx, PSO3_Card_GetDefRecord, sc) + RECORD_TYPE) == 0)
                    push_s16(ctx, found, &n, guest_call(ctx, PSO3_Card_GetInstanceId, sc));
            }
        } else {
            for (s32 i = 0; i < ACT_MAX_TARGETS && (s32)target_at(ctx, action, i) != -1; i++) {
                if ((int16_t)guest_call(ctx, PSO3_CardHandle_GetPlayerIndex, target_at(ctx, action, i)) != p) continue;
                u32 c = guest_call(ctx, PSO3_Ctx_GetCardByHandle, server,
                                   resolve_ref(ctx, server, target_at(ctx, action, i), REF_TARGET));
                u32 rec = guest_call(ctx, PSO3_Card_GetRecordByIdResolved, server, target_at(ctx, action, i));
                if (!rec) continue;
                u32 session = guest_call(ctx, PSO3_Ctx_GetPlayerSession, server, (u32)p);
                if (!session) continue;
                if (c && !card_destroyed(ctx, c)) {             /* a living target stays */
                    push_s16(ctx, found, &n, target_at(ctx, action, i));
                    continue;
                }
                if (g_u8(ctx, rec + RECORD_TYPE) != RECORD_TYPE_ITEM) continue;
                u32 other = find_replacement(ctx, session, action, i, 1);
                if (!other) other = find_replacement(ctx, session, action, i, 0);
                if (other) {
                    push_s16(ctx, found, &n, guest_call(ctx, PSO3_Card_GetInstanceId, other));
                } else {
                    u32 sc = guest_call(ctx, PSO3_Session_GetStoryCharacter, session);
                    if (sc) push_s16(ctx, found, &n, guest_call(ctx, PSO3_Card_GetInstanceId, sc));
                }
            }
        }
    }

    for (s32 i = 0; i < n; i++)
        g_w16(ctx, action + ACT_TARGETS + 2 * (u32)i, resolve_ref(ctx, server, (u32)g_s16(ctx, found + 2 * (u32)i), REF_FINAL));
    g_w16(ctx, action + ACT_TARGETS + 2 * (u32)n, 0xFFFFu);

    /* interceptors: who really takes each hit */
    s32 m = 0;
    for (s32 i = 0; i < ACT_MAX_TARGETS && (s32)target_at(ctx, action, i) != -1; i++) {
        u32 c = guest_call(ctx, PSO3_Ctx_GetCardByHandle, server,
                           resolve_ref(ctx, server, target_at(ctx, action, i), REF_INTERCEPT_IN));
        if (!c) continue;
        u32 inst = guest_call(ctx, PSO3_Card_GetInstanceId, c);
        g_w32(ctx, sp + STK_REDIRECT, 0);               /* stack args: &redirect = 0, condition arg = -1, */
        g_w32(ctx, sp + STK_REDIRECT_ARG, 0xFFFFFFFFu);     /* &cancel = 0, condition id = -1 */
        g_w32(ctx, sp + STK_CANCEL, 0);
        g_w32(ctx, sp + STK_COND_ID, 0xFFFFFFFFu);
        u32 who = guest_call(ctx, PSO3_Combat_ResolveInterceptor, g_u32(ctx, server + SERVER_RULES), inst, 1, 0,
                             (u32)g_s16(ctx, action + ACT_ATTACKER), 0xFFFFFFFFu, 1, 0);
        if (!who) who = c;
        push_s16(ctx, hit, &m, resolve_ref(ctx, server, guest_call(ctx, PSO3_Card_GetInstanceId, who), REF_INTERCEPT_OUT));
    }
    for (s32 i = 0; i < m; i++)
        g_w16(ctx, action + ACT_TARGETS + 2 * (u32)i, resolve_ref(ctx, server, (u32)g_s16(ctx, hit + 2 * (u32)i), REF_FINAL));
    g_w16(ctx, action + ACT_TARGETS + 2 * (u32)m, 0xFFFFu);

    port_frame_leave(ctx, 0xF0);
}

/* ======================================================================================
 * PSO3_Action_ExecAndNotifyFigures
 * ====================================================================================== */

/* the action pool (r3; constructed by PSO3_ActionPool_Ctor 0x802174F8) */
enum {
    AQ_STEP        = 0x0000,   /* s32: the current step, handed to BroadcastToFigures */
    AQ_DELAY       = 0x0004,   /* s32: frames to wait before the next step */
    AQ_STEPS_DONE  = 0x0008,   /* s32 counter */
    AQ_WINDOWS     = 0x000C,   /* u32: the 12 window presets are applied */
    AQ_PENDING     = 0x0010,   /* u32: an action was announced and not finished yet */
    AQ_FIELD_14    = 0x0014,
    AQ_SUBSTEPS    = 0x0018,   /* s32 */
    AQ_NEXT_STEP   = 0x001C,   /* s32: the step to jump to, -1 = none */
    AQ_FIELD_20    = 0x0020,
    AQ_RECORDS     = 0x0024,   /* -> the queued action records (0x15C each) */
    AQ_COUNT       = 0x0028,   /* s32: number of queued records */
    AQ_LIST        = 0x0030,   /* the "declared" list: 0x24 records of 0x15C bytes */
    AQ_LIST_COUNT  = 0x3120,   /* s32 */
    AQ_LIST_AUTO   = 0x3124,   /* u32: 1 = a declaring player auto-finishes */
    AQ_LIST_TIMER  = 0x3128,   /* s32: frames the declared list stays up */
    AQ_EXEC_CTX    = 0x312C,   /* the action context the list is copied to */
    AQ_SPARE_REC   = 0x3190,   /* an action record re-initialised when the countdown below ends */
    AQ_SPARE_TIMER = 0x32EC,   /* s32 countdown */
    AQ_LIST_MAX    = 0x24,
};
/* an action record (0x15C bytes) */
enum {
    AREC_SIZE      = 0x15C,
    AREC_KIND      = 0x000,    /* s32: 2, 5 = last of a chain, 6 = chained, 7 = ... */
    AREC_FIELD_04  = 0x004,    /* s8 */
    AREC_HANDLE    = 0x00C,    /* s16: the acting card (-1 = none) */
    AREC_SLOT_BYTE = 0x019,    /* u8: from PSO3_BattleSlotTable_Get of the assist entry */
    AREC_PLAYER    = 0x050,    /* s8: the acting player */
    AREC_FIELD_52  = 0x052,    /* u8 */
    AREC_CARD      = 0x058,    /* s16: the card the list is sorted by */
    AREC_FIELD_66  = 0x066,    /* s8 */
    AREC_SLOT_STATE = 0x0E8,   /* the card slot state (PSO3_CardSlotState_Copy) */
    AREC_SET_CARD  = 0x0F0,    /* s16: the set card, -1 = none */
    AREC_IDS       = 0x13A,    /* s16[]: ids, count at +0x14C */
    AREC_ID_COUNT  = 0x14C,    /* s32 */
    AREC_COND      = 0x150,    /* s8: condition code for PSO3_Card_HasBlockingCondition */
    AREC_FLAGS     = 0x154,    /* u32 */
};
/* the per-player declaration blocks in the objects TObject_CallVf12/13 return (0x175C per player) */
enum {
    DECL_BLOCK     = 0x175C,
    DECL_ENTRY     = 0x24,     /* one declared action */
    DECL_HANDLE    = 0x1448,   /* s16 -> AREC_HANDLE */
    DECL_IDS       = 0x144A,   /* s16[] -> AREC_IDS */
    DECL_ID_COUNT  = 0x145C,   /* s32 -> AREC_ID_COUNT */
    DECL_CARD      = 0x1460,   /* s16 -> AREC_CARD */
    DECL_SET_CARD  = 0x1462,   /* s16 -> AREC_SET_CARD */
    DECL_COUNT     = 0x1958,   /* s32: declared actions in the block */
};
enum { PLAYER_STATE_DECLARE_A = 8, PLAYER_STATE_DECLARE_B = 9, WINDOW_PRESETS = 12 };
/* AREC_KIND values used here */
enum { AKIND_PLAYER_ACT = 2, AKIND_CHAIN_END = 5, AKIND_CHAINED = 6, AKIND_SPECIAL = 7,
       AKIND_QUEUE_DONE = 9, AKIND_CHAIN_DROPPED = 0xE };
/* AREC_FLAGS bits */
enum { AFLAG_DECLARED = 0x1, AFLAG_REACTION = 0x2, AFLAG_ASSIST = 0x4, AFLAG_BLOCKING_MODE = 0x10,
       AFLAG_HIDDEN_A = 0x40, AFLAG_HIDDEN_B = 0x4000, AFLAG_BLOCK_CHAIN = 0x800, AFLAG_FIRST_DECLARED = 0x11 };
/* frame counts */
enum { LIST_TIMER_FRAMES = 0x14, DELAY_BLOCK_CHAIN = 0x96, DELAY_CARD = 0x41, DELAY_NO_CARD = 0xF };
/* stack slots of port_Action_ExecAndNotifyFigures */
enum { STK_EXEC_CTX = 0x8, STK_MSG_END = 0x6C, STK_MSG_FLUSH = 0x1C8, STK_SWAP_TMP = 0x324 };
/* the action context built for AQ_EXEC_CTX */
enum { XCTX_FIELD_00 = 0x0, XCTX_HANDLE = 0x4, XCTX_IDS = 0x50 };

static s32 list_count(CPUState* ctx, u32 pool) { return g_s32(ctx, pool + AQ_LIST_COUNT); }
static u32 list_rec(CPUState* ctx, u32 pool, s32 i) { return pool + AQ_LIST + (u32)i * AREC_SIZE; }
/* the list record at the CURRENT count (the original re-reads the count for every store) */
static u32 list_tail(CPUState* ctx, u32 pool) { return list_rec(ctx, pool, list_count(ctx, pool)); }

/* the player object's state (virtual method vt+0x14) is 8 or 9; the second call only if the first is not 8 */
static int player_declaring(CPUState* ctx, u32 pl) {
    const u32 vt = g_u32(ctx, pl + 8);
    if (guest_call(ctx, g_u32(ctx, vt + 0x14), pl) == PLAYER_STATE_DECLARE_A) return 1;
    return guest_call(ctx, g_u32(ctx, g_u32(ctx, pl + 8) + 0x14), pl) == PLAYER_STATE_DECLARE_B;
}

/* Global_SetFieldAndBit2(0xFF), then the battle's camera object (+0 -> +0x10) gets the float at r2-0x42C4 at +0x40 */
static void reset_camera(CPUState* ctx, u32 battle) {
    guest_call(ctx, K_Global_SetFieldAndBit2, 0xFF);
    u32 o = guest_call(ctx, PSO3_Obj_GetWord0, battle);
    o = guest_call(ctx, K_Object_Get10B, o);
    const f32 v = g_f32(ctx, K_CAMERA_ZOOM_F);
    ctx->fpr[1] = v; ctx->ps1[1] = v;
    guest_call(ctx, K_Object_SetFloat40C, o);
}

/* Phase A: when every player in its phase turn has finished declaring, copy their declared actions
 * into the declared list and broadcast them. Returns 1 if any player is in state 8/9 ("busy"). */
static int collect_declarations(CPUState* ctx, u32 pool, u32 battle, u32 all) {
    s32 not_ready = 0, auto_done = 0, ready = 0;
    u32 last = 0;
    int busy = 0;
    for (u32 i = 0; i < 4; i++) {
        u32 pl = guest_call(ctx, PSO3_TObject_CallVf13, battle, i);
        if (!pl || !guest_call(ctx, PSO3_Battle_IsPlayersPhaseTurn, pl, 0xFFFFFFFFu)) continue;
        if (player_declaring(ctx, pl) && !guest_call(ctx, K_Action_CheckFields, pl, 1)
            && !guest_call(ctx, K_PlayerState_HasPendingMove, pl)) {
            last = pl;
            ready++;
            if ((guest_call(ctx, PSO3_Object_Get54B, pl) & 1) || guest_call(ctx, K_BattlePlayer_IsOutOfOpponents, pl))
                auto_done++;
        } else {
            not_ready++;
        }
        if (player_declaring(ctx, pl)) busy = 1;
    }
    if (not_ready != 0 || !last || ready == 0) return busy;

    const s32 old_count = list_count(ctx, pool);
    g_w32(ctx, pool + AQ_LIST_COUNT, 0);
    g_w32(ctx, pool + AQ_LIST_TIMER, LIST_TIMER_FRAMES);
    g_w32(ctx, pool + AQ_LIST_AUTO, auto_done ? 1 : 0);
    u32 total = 0;
    for (u32 k = 0; k < 4; k++) total += g_u32(ctx, last + DECL_COUNT + k * DECL_BLOCK);
    if (total == 0) return busy;

    for (u32 k = 0; k < 4; k++) {
        const u32 block = last + k * DECL_BLOCK;
        /* NOTE: the bound comes from `all` (TObject_CallVf12), the entries from `last` - as in the original */
        for (s32 j = 0; j < g_s32(ctx, all + DECL_COUNT + k * DECL_BLOCK) && list_count(ctx, pool) < AQ_LIST_MAX; j++) {
            const u32 src = block + (u32)j * DECL_ENTRY;
            guest_call(ctx, K_ActionRecord_Init, list_tail(ctx, pool));
            g_w16(ctx, list_tail(ctx, pool) + AREC_HANDLE, (u32)g_s16(ctx, src + DECL_HANDLE));
            g_w16(ctx, list_tail(ctx, pool) + AREC_SET_CARD, (u32)g_s16(ctx, src + DECL_SET_CARD));
            g_w16(ctx, list_tail(ctx, pool) + AREC_CARD, (u32)g_s16(ctx, src + DECL_CARD));
            u32 assist = guest_call(ctx, K_Battle_FindAssistEntry, (u32)g_s16(ctx, list_tail(ctx, pool) + AREC_HANDLE));
            if (assist) {
                u32 v = guest_call(ctx, PSO3_BattleSlotTable_Get, (u32)g_s8(ctx, assist + 3));
                g_w8(ctx, list_tail(ctx, pool) + AREC_SLOT_BYTE, v);
            }
            g_w32(ctx, list_tail(ctx, pool) + AREC_ID_COUNT, g_u32(ctx, src + DECL_ID_COUNT));
            for (s32 t = 0; t < g_s32(ctx, src + DECL_ID_COUNT); t++)
                g_w16(ctx, list_tail(ctx, pool) + AREC_IDS + 2 * (u32)t, (u32)g_s16(ctx, src + DECL_IDS + 2 * (u32)t));
            g_w32(ctx, list_tail(ctx, pool) + AREC_FLAGS, list_count(ctx, pool) == 0 ? AFLAG_FIRST_DECLARED : AFLAG_DECLARED);
            if (list_count(ctx, pool) > 0)                 /* the previous record becomes "chained" */
                g_w32(ctx, list_rec(ctx, pool, list_count(ctx, pool) - 1) + AREC_KIND, AKIND_CHAINED);
            g_w32(ctx, list_tail(ctx, pool) + AREC_KIND, AKIND_CHAIN_END);
            g_w32(ctx, pool + AQ_LIST_COUNT, (u32)(list_count(ctx, pool) + 1));
        }
    }
    if (old_count != 0 || list_count(ctx, pool) == 0) return busy;
    reset_camera(ctx, battle);
    for (s32 i = 0; i < list_count(ctx, pool); i++)
        guest_call(ctx, K_Action_BroadcastToFigures, pool, battle, list_rec(ctx, pool, i), 0);
    return busy;
}

/* Does a queued chain record go into the declared list? */
static int chain_record_wanted(CPUState* ctx, u32 r, int blocking_mode) {
    const u32 f = g_u32(ctx, r + AREC_FLAGS);
    if ((f & AFLAG_DECLARED) && !(f & AFLAG_HIDDEN_A)) return 1;
    if ((f & AFLAG_REACTION) && !(f & AFLAG_HIDDEN_B)) return 1;
    if (!(f & AFLAG_ASSIST)) return 0;
    if (!blocking_mode) return 1;
    if (!guest_call(ctx, K_Card_HasBlockingCondition, (u32)g_s8(ctx, r + AREC_COND))) return 0;
    if (g_s16(ctx, r + AREC_HANDLE) != g_s16(ctx, r + AREC_CARD)) return 1;
    return g_s8(ctx, r + AREC_FIELD_66) != 0;
}

/* Phase B: if the queue starts with a chain (kind 5/6), rebuild the declared list from it. */
static void collect_chain(CPUState* ctx, u32 pool) {
    if (!guest_call(ctx, K_ActionPool_CheckFirstState, pool)) return;
    u32 first = guest_call(ctx, PSO3_ActionPool_GetRecord, pool, 0);
    if (!first) return;
    s32 kind = g_s32(ctx, first + AREC_KIND);
    if (kind >= AKIND_SPECIAL || kind < AKIND_CHAIN_END) return;

    u32 chain_flags = 0;
    for (s32 i = 0;;) {
        u32 r = guest_call(ctx, PSO3_ActionPool_GetRecord, pool, (u32)i);
        if (!r) break;
        kind = g_s32(ctx, r + AREC_KIND);
        if (kind != AKIND_CHAINED && kind != AKIND_CHAIN_END) break;
        i++;
        chain_flags |= g_u32(ctx, r + AREC_FLAGS);
        if (kind == AKIND_CHAIN_END) break;
    }
    const int blocking_mode = (chain_flags & AFLAG_BLOCKING_MODE) != 0;

    g_w32(ctx, pool + AQ_LIST_COUNT, 0);
    g_w32(ctx, pool + AQ_LIST_TIMER, LIST_TIMER_FRAMES);
    for (s32 n = 0; list_count(ctx, pool) < AQ_LIST_MAX; n++) {
        u32 r = guest_call(ctx, PSO3_ActionPool_GetRecord, pool, (u32)n);
        if (!r) break;
        kind = g_s32(ctx, r + AREC_KIND);
        if (kind != AKIND_CHAINED && kind != AKIND_CHAIN_END) break;
        if (chain_record_wanted(ctx, r, blocking_mode)) {
            const s32 c = list_count(ctx, pool);
            int duplicate = 0;
            if (c != 0) {                                   /* same as the previous entry -> skip */
                const u32 prev = list_rec(ctx, pool, c - 1);
                duplicate = g_s16(ctx, prev + AREC_HANDLE) == g_s16(ctx, r + AREC_HANDLE)
                         && g_s16(ctx, prev + AREC_SET_CARD) == g_s16(ctx, r + AREC_SET_CARD)
                         && g_s16(ctx, prev + AREC_CARD) == g_s16(ctx, r + AREC_CARD);
            }
            if (!duplicate) {
                const s32 at = list_count(ctx, pool);
                g_w32(ctx, pool + AQ_LIST_COUNT, (u32)(at + 1));
                guest_call(ctx, K_ActionRecord_Copy, list_rec(ctx, pool, at), r);
            }
        }
        if (g_s32(ctx, r + AREC_KIND) == AKIND_CHAIN_END) break;
    }
}

/* Phase C: bubble-sort the declared list by AREC_CARD, then merge neighbours with the same card
 * (the later one takes the earlier one's ids and slot state). */
static void sort_and_merge_list(CPUState* ctx, u32 pool, u32 swap_tmp) {
    if (list_count(ctx, pool) != 0) {
        int swapped;
        do {
            swapped = 0;
            for (s32 i = 1; i < list_count(ctx, pool); i++) {
                const u32 prev = list_rec(ctx, pool, i - 1), cur = list_rec(ctx, pool, i);
                if (g_s16(ctx, prev + AREC_CARD) > g_s16(ctx, cur + AREC_CARD)) {
                    guest_call(ctx, K_ActionRecord_Copy, swap_tmp, cur);
                    guest_call(ctx, K_ActionRecord_Copy, cur, prev);
                    guest_call(ctx, K_ActionRecord_Copy, prev, swap_tmp);
                    swapped = 1;
                }
            }
        } while (swapped);
    }
    if (list_count(ctx, pool) == 0) return;

    s32 out = 0, last, i;
    for (i = 0; i < (last = list_count(ctx, pool) - 1); i++) {
        const u32 cur = list_rec(ctx, pool, i), next = list_rec(ctx, pool, i + 1);
        if (g_s16(ctx, cur + AREC_CARD) != g_s16(ctx, next + AREC_CARD)) {
            const u32 dst = list_rec(ctx, pool, out);
            out++;
            guest_call(ctx, K_ActionRecord_Copy, dst, cur);
            continue;
        }
        if (g_s32(ctx, cur + AREC_ID_COUNT) > 0) {
            s32 j = 0, ids;
            while (j < (ids = g_s32(ctx, cur + AREC_ID_COUNT))) {
                g_w16(ctx, next + AREC_IDS + 2 * (u32)j, (u32)g_s16(ctx, cur + AREC_IDS + 2 * (u32)j));
                j++;
            }
            g_w32(ctx, next + AREC_ID_COUNT, (u32)ids);
        }
        if (g_s16(ctx, cur + AREC_SET_CARD) != -1)
            guest_call(ctx, PSO3_CardSlotState_Copy, next + AREC_SLOT_STATE, cur + AREC_SLOT_STATE);
    }
    const u32 dst = list_rec(ctx, pool, out);
    out++;
    guest_call(ctx, K_ActionRecord_Copy, dst, list_rec(ctx, pool, last));
    g_w32(ctx, pool + AQ_LIST_COUNT, (u32)out);
}

/* Phase E: run the queued actions step by step, broadcasting each to the figures. -> r3 result. */
static u32 run_queue(CPUState* ctx, u32 pool, u32 battle, u32 all, u32 msg_end, u32 msg_flush) {
    int handled = 0;
    while (g_s32(ctx, pool + AQ_COUNT) > 0) {
        u32 chain_flags = 0;
        int any_card = 0, any_flag10 = 0;
        if (guest_call(ctx, K_ActionPool_FindNthPhase56Record, pool, 0xFFFFFFFFu, 0)) {
            g_w32(ctx, pool + AQ_PENDING, 1);
            return 1;
        }
        int someone_waits = 0;
        for (u32 p = 0; p < 4; p++) {
            u32 po = guest_call(ctx, PSO3_Battle_GetPlayerObj, p);
            if (!po || !guest_call(ctx, PSO3_Battle_IsPlayerActive, p) || guest_call(ctx, PSO3_Battle_IsPlayerParticipating, po))
                continue;
            if (guest_call(ctx, g_u32(ctx, g_u32(ctx, po + 8) + 0x48), po, 4, 0, 0)) { someone_waits = 1; break; }
        }
        if (g_s32(ctx, g_u32(ctx, pool + AQ_RECORDS)) == AKIND_SPECIAL) {
            if (guest_call(ctx, K_Object_SetFlagF0, 1) != 0
                || (g_s32(ctx, pool + AQ_STEP) == 0 && !someone_waits
                    && guest_call(ctx, K_Creature_CheckSlotFlag, g_u32(ctx, guest_call(ctx, PSO3_Obj_GetWord0, battle) + 0xB8)))) {
                g_w32(ctx, pool + AQ_PENDING, 1);
                return 1;
            }
        }

        /* the chained (kind 6) records, then the record that ends the chain */
        u32 rec = g_u32(ctx, pool + AQ_RECORDS);
        s32 n = 0;
        while (g_s32(ctx, rec + AREC_KIND) == AKIND_CHAINED) {
            const u32 f = g_u32(ctx, rec + AREC_FLAGS);
            chain_flags |= f;
            if (f & AFLAG_BLOCKING_MODE) any_flag10 = 1;
            if (g_s16(ctx, rec + AREC_HANDLE) != -1) any_card = 1;
            if (guest_call(ctx, K_Action_BroadcastToFigures, pool, battle, rec, g_u32(ctx, pool + AQ_STEP))) handled = 1;
            rec += AREC_SIZE;
            n++;
        }
        int hidden = 0;   /* card battle: a kind-2 record of another player of the viewer's team is not shown */
        if (guest_call(ctx, PSO3_Scene_IsCardBattle)) {
            const s32 seat = g_s32(ctx, GAME_HUD_SEAT);
            if (seat < 4 && g_s32(ctx, rec + AREC_KIND) == AKIND_PLAYER_ACT && g_u8(ctx, rec + AREC_FIELD_52) == 7
                && g_s8(ctx, rec + AREC_PLAYER) != seat) {
                u32 team = guest_call(ctx, PSO3_Battle_GetPlayerTeam, all, (u32)seat);
                if (guest_call(ctx, PSO3_Battle_GetPlayerTeam, all, (u32)g_s8(ctx, rec + AREC_PLAYER)) == team) hidden = 1;
            }
        }
        if (!hidden) {
            if (g_s16(ctx, rec + AREC_HANDLE) != -1) any_card = 1;
            if (g_u32(ctx, rec + AREC_FLAGS) & AFLAG_BLOCKING_MODE) any_flag10 = 1;
            if (guest_call(ctx, K_Action_BroadcastToFigures, pool, battle, rec, g_u32(ctx, pool + AQ_STEP))) handled = 1;
        }
        if (!any_flag10 && g_s32(ctx, pool + AQ_STEP) > 3 && handled
            && guest_call(ctx, PSO3_Battle_AllPlayersHaveNoSCPos, battle)
            && g_s32(ctx, g_u32(ctx, pool + AQ_RECORDS)) != AKIND_SPECIAL && someone_waits)
            handled = 0;

        const s32 kind = g_s32(ctx, rec + AREC_KIND);
        if (kind == AKIND_CHAINED || kind == AKIND_CHAIN_END) {
            chain_flags |= g_u32(ctx, rec + AREC_FLAGS);
            if (handled) {
                if (g_u32(ctx, pool + AQ_WINDOWS) == 0) {
                    for (u32 w = 0; w < WINDOW_PRESETS; w++) guest_call(ctx, PSO3_Window_ApplyPreset8045af18, w);
                    g_w32(ctx, pool + AQ_WINDOWS, 1);
                }
                if (g_u32(ctx, pool + AQ_STEP) == 0) {
                    if (g_s32(ctx, pool + AQ_SUBSTEPS) > 0) {
                        g_w32(ctx, pool + AQ_DELAY, 0);
                        const u32 root = g_u32(ctx, GAME_OBJ_ROOT_C);
                        if (root) guest_call(ctx, K_UIObject_SetFlag0x10ViaThunk2, pool, root);
                    } else if (any_card) {
                        if (chain_flags & AFLAG_BLOCK_CHAIN) {
                            g_w32(ctx, pool + AQ_DELAY, DELAY_BLOCK_CHAIN);
                            guest_call(ctx, PSO3_SE_Play, K_SE_BLOCK_CHAIN, 0, 0, 0);
                        } else {
                            g_w32(ctx, pool + AQ_DELAY, DELAY_CARD);
                        }
                    } else {
                        g_w32(ctx, pool + AQ_DELAY, DELAY_NO_CARD);
                    }
                }
            } else {
                g_w32(ctx, pool + AQ_LIST_TIMER, 0);
                g_w32(ctx, pool + AQ_LIST_COUNT, 0);
                g_w32(ctx, pool + AQ_LIST_AUTO, 0);
                if (g_u32(ctx, pool + AQ_PENDING)) reset_camera(ctx, battle);
            }
        }
        if (handled) break;

        /* nothing to show: drop the chain and go on with the next queued action */
        if (g_u32(ctx, pool + AQ_WINDOWS) != 0 && guest_call(ctx, K_ActionPool_CheckFlag)) {
            g_w32(ctx, pool + AQ_WINDOWS, 0);
            for (u32 w = 0; w < WINDOW_PRESETS; w++) guest_call(ctx, K_Window_ApplyPreset_b, w);
        }
        if (g_s32(ctx, pool + AQ_SUBSTEPS) > 0) guest_call(ctx, K_Object_Clear28, pool);
        g_w32(ctx, pool + AQ_SUBSTEPS, 0);
        g_w32(ctx, pool + AQ_STEP, 0);
        g_w32(ctx, pool + AQ_NEXT_STEP, 0xFFFFFFFFu);
        guest_call(ctx, K_ActionRecord_Copy_Thunk, pool, (u32)(n + 1));
        g_w32(ctx, pool + AQ_FIELD_14, 0);
        g_w32(ctx, pool + AQ_FIELD_20, 0xFFFFFFFFu);
        if (g_u32(ctx, pool + AQ_PENDING)) {
            guest_call(ctx, K_ActionRecord_Init, msg_flush);
            g_w32(ctx, msg_flush + AREC_KIND, AKIND_CHAIN_DROPPED);
            guest_call(ctx, K_Action_BroadcastToFigures, pool, battle, msg_flush, 0);
        }
        g_w32(ctx, pool + AQ_PENDING, 0);
    }

    if (handled) {
        const s32 next = g_s32(ctx, pool + AQ_NEXT_STEP);
        if (next >= 0) {
            g_w32(ctx, pool + AQ_STEP, (u32)next);
            g_w32(ctx, pool + AQ_SUBSTEPS, g_u32(ctx, pool + AQ_SUBSTEPS) + 1);
            g_w32(ctx, pool + AQ_STEPS_DONE, g_u32(ctx, pool + AQ_STEPS_DONE) + 1);
        } else {
            g_w32(ctx, pool + AQ_STEP, g_u32(ctx, pool + AQ_STEP) + 1);
        }
        g_w32(ctx, pool + AQ_NEXT_STEP, 0xFFFFFFFFu);
        g_w32(ctx, pool + AQ_PENDING, 1);
        return 1;
    }
    /* the queue ran dry: tell the figures the action is over (record kind 9) */
    guest_call(ctx, K_ActionRecord_Init, msg_end);
    g_w32(ctx, msg_end + AREC_KIND, AKIND_QUEUE_DONE);
    g_w32(ctx, pool + AQ_SUBSTEPS, 0);
    g_w32(ctx, pool + AQ_NEXT_STEP, 0xFFFFFFFFu);
    g_w32(ctx, pool + AQ_STEP, 0);
    guest_call(ctx, K_Action_BroadcastToFigures, pool, battle, msg_end, 0);
    g_w32(ctx, pool + AQ_PENDING, 0);
    return 0;
}

/** 80217754 PSO3_Action_ExecAndNotifyFigures (832 instructions).
 * r3 = the action pool, r4 = the battle object, r5 = non-zero to run queued actions this frame.
 * Each frame: counts down the spare record timer; (A) when every player in its phase turn has finished
 * declaring, copies the declared actions into the pool's declared list and broadcasts them to the
 * figures; (B) if the queue starts with a chain, rebuilds the declared list from it; (C) sorts and merges
 * that list; (D) counts down the list timer and copies the first entry into the pool's action context;
 * (E) if allowed and no delay is pending, runs the queue: broadcasts the next chain to the figures
 * (PSO3_Action_BroadcastToFigures), sets the delay / window presets / sound, or drops records nobody
 * shows. Returns 1 while an action is in progress (or waiting), 0 when the queue is empty/finished. */
void port_Action_ExecAndNotifyFigures(CPUState* ctx) {
    const u32 pool = ctx->gpr[3], battle = ctx->gpr[4], may_run = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x4C0);
    const u32 exec_ctx = sp + STK_EXEC_CTX;      /* the action context built for AQ_EXEC_CTX */
    const u32 msg_end = sp + STK_MSG_END;      /* action record "queue finished" (kind 9) */
    const u32 msg_flush = sp + STK_MSG_FLUSH;   /* action record "chain dropped" (kind 0xE) */
    const u32 swap_tmp = sp + STK_SWAP_TMP;    /* action record used by the sort */

    if (g_s32(ctx, pool + AQ_SPARE_TIMER) != 0) {
        g_w32(ctx, pool + AQ_SPARE_TIMER, g_u32(ctx, pool + AQ_SPARE_TIMER) - 1);
        if (g_s32(ctx, pool + AQ_SPARE_TIMER) == 0) guest_call(ctx, K_ActionRecord_Init, pool + AQ_SPARE_REC);
    }
    const u32 all = guest_call(ctx, PSO3_TObject_CallVf12, battle, 0xFFFFFFFFu);
    int busy = 0;
    if (!guest_call(ctx, PSO3_AnimCtl_IsPlaying, pool, 0xFFFFFFFFu) && !guest_call(ctx, K_ActionPool_Contains, pool, 7)
        && guest_call(ctx, PSO3_Battle_AllPlayersHaveNoSCPos, battle))
        busy = collect_declarations(ctx, pool, battle, all);

    collect_chain(ctx, pool);
    sort_and_merge_list(ctx, pool, swap_tmp);

    const s32 timer = g_s32(ctx, pool + AQ_LIST_TIMER);
    if (timer != 0 && !busy) {
        g_w32(ctx, pool + AQ_LIST_TIMER, (u32)(timer - 1));
        if (g_s32(ctx, pool + AQ_LIST_TIMER) == 0) {
            g_w32(ctx, pool + AQ_LIST_COUNT, 0);
            g_w32(ctx, pool + AQ_LIST_AUTO, 0);
        }
    }

    guest_call(ctx, PSO3_ActionCtx_PrepareExec, exec_ctx);
    if (list_count(ctx, pool) > 0) {
        const u32 head = list_rec(ctx, pool, 0);
        g_w16(ctx, exec_ctx + XCTX_HANDLE, (u32)g_s16(ctx, head + AREC_HANDLE));
        for (s32 j = 0; j < g_s32(ctx, head + AREC_ID_COUNT); j++)
            g_w16(ctx, exec_ctx + XCTX_IDS + 2 * (u32)j, (u32)g_s16(ctx, head + AREC_IDS + 2 * (u32)j));
        g_w16(ctx, exec_ctx + XCTX_FIELD_00, (u32)g_s8(ctx, head + AREC_FIELD_04));
    }
    guest_call(ctx, PSO3_ActionCtx_Copy, pool + AQ_EXEC_CTX, exec_ctx);

    u32 result;
    if (g_s32(ctx, pool + AQ_COUNT) <= 0 || may_run == 0) {
        result = 0;
    } else if (g_s32(ctx, pool + AQ_DELAY) > 0) {
        g_w32(ctx, pool + AQ_DELAY, g_u32(ctx, pool + AQ_DELAY) - 1);
        result = 1;
    } else {
        result = run_queue(ctx, pool, battle, all, msg_end, msg_flush);
    }
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x4C0);
}
