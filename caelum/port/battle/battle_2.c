/* p1f.c - readable ports, builder-plan priority 1, cluster f.
 *
 * These twelve functions differ between the PAL and the USA/Japan discs, so they have to be readable
 * code instead of recompiled code: the network session constructor, the battle server constructor and
 * its turn logic, the Ep.III game (TCGame) constructor and update, the HUD gatherer, the hand insert
 * and the video frame helpers. See port.h for the rules of a port. Guest memory is big-endian and is
 * only touched through g_u32 / g_w32 and friends; callees go through guest_call in the original order.
 *
 * Host-side effects (the A/B fuzzer cannot rewind them): the battle server constructor, RefillHandAndSend
 * and TCGame_Update send battle packets; the network session constructor allocates and builds the
 * TProtocol object; TCGame_Ctor draws random numbers (rand) and spawns scene objects.
 */
#include "port.h"
#include "leafops.h"

/* the small-data register r13 and the float pool register r2 */
static const u32 K_IsModeFlag            = PSO3_Video_IsModeFlag_8000E8D8;   /* PSO3_Video_IsModeFlag: nonzero in the 25-frames-per-tick video mode */
static const u32 K_Memset                = SDK_memset;
static const u32 K_TObject_Ctor          = PSO3_TObject_Ctor_80134A60;
static const u32 K_Heap_Alloc            = PSO3_Heap_Alloc_80134514;
static const u32 K_GetTimeLow            = 0x80349330u;   /* (ptr or 0): the current tick count; also stores it through the pointer */
static const u32 K_TickDiff              = 0x80349368u;   /* (a, b): f1 = a - b as a double (signed difference) */
static const u32 K_CvtFpToUnsigned       = SDK___cvt_fp2unsigned;   /* f1 -> r3, __cvt_fp2unsigned */
static const u32 K_Rand                  = SDK_rand;
static const u32 K_Strlen                = SDK_strlen;
static const u32 K_Strncpy               = SDK_strncpy;
static const u32 K_Stub_NoOp             = PSO3_Stub_NoOp;
static const u32 K_Scene_GetCurrentId    = PSO3_Scene_GetCurrentId_802304C4;
static const u32 K_Scene_IsCardBattle    = PSO3_Scene_IsCardBattle_8022D79C;

/* =====================================================================================
 * 0x80306798  PSO3_Video_GetFrameStep  (13 instructions)
 * Result in f1: the pool float at r2-0x2D20 in the normal video mode, the one at r2-0x2D1C when
 * PSO3_Video_IsModeFlag() is nonzero. No arguments.
 * ===================================================================================== */
void port_Video_GetFrameStep(CPUState* ctx)
{
    const u32 pool = (guest_call(ctx, K_IsModeFlag) == 0) ? G_U32_41F00000 : G_U32_41C80000;
    ctx->fpr[1] = (f64)g_f32(ctx, pool);
    ctx->ps1[1] = ctx->fpr[1];
}

/* =====================================================================================
 * 0x801EAC9C  PSO3_Video_IsModeFlag_Thunk  (38 instructions)
 * r3 = a countdown record. How many frames are left of the turn time limit.
 * The limit is the turn-limit byte (0x804D7068 + 0x125) times 30 frames (25 when the video mode flag is set).
 * Byte 0 means "no limit": returns 0xD2F0.
 * Otherwise returns the limit, or, unless the record's mode word (+0x50) is 2, the limit minus the
 * elapsed counter (+0x70), floored at 0.
 * ===================================================================================== */
void port_Video_IsModeFlag_Thunk(CPUState* ctx)
{
    enum { MODE_WORD = 0x50, ELAPSED = 0x70 };
    const u32 rec = ctx->gpr[3];
    const u32 settings = G_LIVE_TCARD_DEMO_RECORD;
    const u32 limit_byte = settings + 0x125;
    if (g_s8(ctx, limit_byte) == 0) { ctx->gpr[3] = 0x10000u - 0x2D10u; return; }
    const s32 per_unit = (guest_call(ctx, K_IsModeFlag) == 0) ? 30 : 25;
    const s32 limit = g_s8(ctx, limit_byte) * per_unit;
    if (g_s32(ctx, rec + MODE_WORD) == 2) { ctx->gpr[3] = (u32)limit; return; }
    const s32 elapsed = g_s32(ctx, rec + ELAPSED);
    ctx->gpr[3] = (elapsed < limit) ? (u32)(limit - elapsed) : 0u;
}

/* =====================================================================================
 * 0x80235BEC  PSO3_Hand_InsertCard  (69 instructions)
 * r3 = a hand record, r4 = a card id (s16, -1 = none). Puts the card into the hand's ordered card list.
 *   +0x018  8-byte slot records (index from PSO3_CardHandle_GetSlotIndex, 0..30): the word is the slot state
 *   +0x10C  s16 card list (31 entries), +0x14C the number of cards in the list
 * A slot in state 4 is simply set to state 2 (return 1). A slot in state 0: find the card's entry in the
 * list (the first entry equal to it), shift the entries below the count up one place so that the entry at
 * the count becomes the old entry at the found index (a rotate that moves it to the end), put the card at
 * the end, set the slot to state 2 and count + 1 (return 1). Anything else, an unknown card or an index out
 * of 0..30: returns 0.
 * ===================================================================================== */
void port_Hand_InsertCard(CPUState* ctx)
{
    enum { SLOT_BASE = 0x18, CARD_LIST = 0x10C, CARD_COUNT = 0x14C, LIST_LEN = 0x1F };
    const u32 hand = ctx->gpr[3];
    const s32 card = (s16)ctx->gpr[4];                    /* extsh */
    if (card == -1) { ctx->gpr[3] = 0; return; }
    const s32 slot = (s32)guest_call(ctx, PSO3_CardHandle_GetSlotIndex, hand, ctx->gpr[4]);
    if (slot < 0 || slot >= LIST_LEN) { ctx->gpr[3] = 0; return; }
    const u32 slot_state = hand + (u32)slot * 8 + SLOT_BASE;
    const s32 state = g_s32(ctx, slot_state);
    if (state == 4) { g_w32(ctx, slot_state, 2); ctx->gpr[3] = 1; return; }
    if (state != 0) { ctx->gpr[3] = 0; return; }
    s32 found = 0;
    while (found < LIST_LEN && g_s16(ctx, hand + CARD_LIST + (u32)found * 2) != card) found++;
    if (found == LIST_LEN) { ctx->gpr[3] = 0; return; }
    for (;;) {                                            /* shift entries (count .. found-1) up by one */
        const s32 count = g_s32(ctx, hand + CARD_COUNT);
        if (!(found > count)) break;
        g_w16(ctx, hand + CARD_LIST + (u32)found * 2, (u32)g_s16(ctx, hand + CARD_LIST + (u32)(found - 1) * 2));
        found--;
    }
    const s32 count = g_s32(ctx, hand + CARD_COUNT);
    g_w16(ctx, hand + CARD_LIST + (u32)count * 2, ctx->gpr[4]);
    g_w32(ctx, slot_state, 2);
    g_w32(ctx, hand + CARD_COUNT, g_u32(ctx, hand + CARD_COUNT) + 1);
    ctx->gpr[3] = 1;
}

/* =====================================================================================
 * 0x8023E548  PSO3_Battle_RefillHandAndSend  (35 instructions)
 * r3 = battle server, r4 = a received event message (byte +0x10 = the seat, word +8 = a payload).
 * If this machine may control the battle: refills that seat's hand when its assist list says so
 * (PSO3_AssistList_GetEffectCodeAt_Thunk != 0), then builds a type-0x1E event packet on the stack, copies the
 * payload word into it (+0x10), byte-swaps the header and sends it with PSO3_Battle_SendEventPacket.
 * Host effect: sends a packet.
 * ===================================================================================== */
void port_Battle_RefillHandAndSend(CPUState* ctx)
{
    enum { MSG_SEAT = 0x10, MSG_PAYLOAD = 8, PKT = 8, PKT_PAYLOAD = 0x10 };
    const u32 server = ctx->gpr[3], msg = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x30);
    if (guest_call(ctx, PSO3_Battle_CanLocalControl, server) != 0) {
        const u32 session = guest_call(ctx, PSO3_Ctx_GetPlayerSession_80240D4C, server, (u32)g_s8(ctx, msg + MSG_SEAT));   /* GetPlayerSession */
        if (session != 0) {
            if (guest_call(ctx, PSO3_AssistList_GetEffectCodeAt_Thunk, session) != 0)
                guest_call(ctx, PSO3_Player_RefillHand, session, 0);
        }
        guest_call(ctx, PSO3_BattleMsg1E_Init, sp + PKT);
        g_w32(ctx, sp + PKT_PAYLOAD, g_u32(ctx, msg + MSG_PAYLOAD));
        guest_call(ctx, PSO3_Pkt_ByteSwapHdr16_32, sp + PKT);
        guest_call(ctx, PSO3_Battle_SendEventPacket_8023E6B0, server, sp + PKT);
    }
    port_frame_leave(ctx, 0x30);
}

/* =====================================================================================
 * 0x80241EBC  PSO3_Battle_AdvanceTurn  (103 instructions)
 * r3 = battle server (TCardServer). Ends a turn: for each seated player refills the hand (when the assist list
 * says so) and applies the ability multiplier on that player's own turn; removes destroyed cards and
 * broadcasts it; sets phase (+0x2C) = 1; toggles the side-to-move flag (+0x34); counts the turn (+0x28).
 * When the side flag has come back to the first side (+0x34 == +0x30): works out whether the turn timer has
 * run out (rules byte +0x144 = minutes in 5-minute units * 300 ticks; the timeout flag +0xDCC is set once the
 * elapsed ticks since +0xDD0 pass the limit, or pass limit + 60 when +0xDD8 is 0), and when the timer flag is
 * set or the turn counter has passed 999 and no seat has session flag bit 4 set, decides the winner
 * (PSO3_Battle_DetermineWinner, 0). Finally turn count - 1 and the rules are broadcast.
 * No result.
 * ===================================================================================== */
void port_Battle_AdvanceTurn(CPUState* ctx)
{
    enum {
        SESSIONS = 0xE00, PHASE = 0x2C, SIDE_FLAG = 0x34, SIDE_FIRST = 0x30, TURN_COUNT = 0x28,
        RULES = 0xDDC, RULES_TIME_LIMIT = 0x144, TURN_START_TICK = 0xDD0, TIMEOUT_FLAG = 0xDCC, STRICT_TIMEOUT = 0xDD8,
        SESSION_FLAGS = 0x248, SESSION_FLAG_BIT4 = 0x4
    };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    for (u32 seat = 0; seat < 4; seat++) {
        const u32 slot = self + SESSIONS + seat * 4;
        if (g_u32(ctx, slot) == 0) continue;
        if (guest_call(ctx, PSO3_AssistList_GetEffectCodeAt_Thunk, g_u32(ctx, slot)) != 0)
            guest_call(ctx, PSO3_Player_RefillHand, g_u32(ctx, slot), 0);
        if (guest_call(ctx, PSO3_Player_IsMyTurn_8023BB88, g_u32(ctx, slot)) != 0)
            guest_call(ctx, PSO3_Ability_ApplyMultiplierAndPublish, g_u32(ctx, slot));
    }
    guest_call(ctx, PSO3_CardSet_RemoveDestroyedAndSend, self);
    g_w32(ctx, self + PHASE, 1);
    g_w32(ctx, self + SIDE_FLAG, g_u32(ctx, self + SIDE_FLAG) == 0 ? 1u : 0u);
    g_w32(ctx, self + TURN_COUNT, g_u32(ctx, self + TURN_COUNT) + 1);
    if (g_s32(ctx, self + SIDE_FLAG) != g_s32(ctx, self + SIDE_FIRST)) { port_frame_leave(ctx, 0x20); return; }

    if (g_s8(ctx, g_u32(ctx, self + RULES) + RULES_TIME_LIMIT) > 0) {
        const u32 now = guest_call(ctx, K_GetTimeLow, 0);
        guest_call(ctx, K_TickDiff, now, g_u32(ctx, self + TURN_START_TICK));      /* f1 = elapsed ticks */
        const u32 rules = g_u32(ctx, self + RULES);
        const f64 elapsed_f = ctx->fpr[1];
        /* fctiwz f0,f1 ; stfd f0,8(sp) ; lwz r3,0xc(sp): the truncated integer is the low word */
        u64 bits = lf_f64bits(elapsed_f), conv = 0;
        if (ppc_fctiw(ctx, elapsed_f, true, &conv)) bits = conv;
        g_w32(ctx, sp + 8, (u32)(bits >> 32));
        g_w32(ctx, sp + 0xC, (u32)bits);
        const s32 limit = g_s8(ctx, rules + RULES_TIME_LIMIT) * 300;
        const s32 elapsed = (s32)g_u32(ctx, sp + 0xC);
        if ((elapsed >= limit && g_u32(ctx, self + STRICT_TIMEOUT) != 0) || elapsed >= limit + 0x3C)
            g_w32(ctx, self + TIMEOUT_FLAG, 1);
    }
    if (g_u32(ctx, self + TIMEOUT_FLAG) != 0 || g_s32(ctx, self + TURN_COUNT) > 0x3E7) {
        int nobody_blocks = 1;
        for (u32 seat = 0; seat < 4; seat++) {
            const u32 s = g_u32(ctx, self + SESSIONS + seat * 4);
            if (s != 0 && (g_u32(ctx, s + SESSION_FLAGS) & SESSION_FLAG_BIT4) != 0) { nobody_blocks = 0; break; }
        }
        if (nobody_blocks) guest_call(ctx, PSO3_Battle_DetermineWinner, self, 0);
        g_w32(ctx, self + TURN_COUNT, g_u32(ctx, self + TURN_COUNT) - 1);
        guest_call(ctx, PSO3_Battle_BroadcastRulesIfChanged, self);
    }
    port_frame_leave(ctx, 0x20);
}

/* =====================================================================================
 * 0x8024242C  PSO3_Battle_ApplyTurnAssists_EnterPhase3  (152 instructions)
 * r3 = battle server. At the start of the main phase:
 *  1. announces (CardAbility_BroadcastEvent kind 6) every seated player's story character and the 8 cards of
 *     the player's session;
 *  2. publishes all players;
 *  3. for each seated player walks the assist list and acts on the effect codes: 0x18 / 0x22 shuffle the deck
 *     (unless the rules bytes +0x149 / +0x14A are set), 0x1E trash one card, 0x1F empty the hand, 0x20 "hitman",
 *     0x21 assist trash, 0x23 marks the player (flag array on the stack) to release his controlled card;
 *  4. releases the controlled card of every marked player;
 *  5. players whose assist duration is 90 and whose byte +0x24C is <= 0 also release it and publish their state;
 *  6. phase (+0x2C) = 3.
 * No result. Host effect: broadcasts / publishes (network).
 * ===================================================================================== */
void port_Battle_ApplyTurnAssists_EnterPhase3(CPUState* ctx)
{
    enum {
        SESSIONS = 0xE00, RULES_OBJ = 0xDE0, RULES = 0xDDC, ASSISTS = 0x1B3C, PHASE = 0x2C,
        SESSION_CARDS = 8, RULE_NO_SHUFFLE_A = 0x149, RULE_NO_SHUFFLE_B = 0x14A,
        SESSION_BYTE_24C = 0x24C, FLAGS = 8
    };
    static const u32 K_FlagInit = G_FLAG_INIT;                           /* 4 words (all zero) */
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x40);
    for (u32 seat = 0; seat < 4; seat++) {
        const u32 slot = self + SESSIONS + seat * 4;
        if (g_u32(ctx, slot) == 0) continue;
        u32 who = guest_call(ctx, PSO3_Session_GetStoryCharacter_8023C03C, g_u32(ctx, slot));
        if (who != 0) guest_call(ctx, PSO3_CardAbility_BroadcastEvent_80245FE4, g_u32(ctx, self + RULES_OBJ), 6, 0, who, 4, 0);   /* BroadcastEvent */
        for (s32 k = 0; k < SESSION_CARDS; k++) {
            who = guest_call(ctx, PSO3_Session_GetCardAt_8023C014, g_u32(ctx, slot), (u32)k);
            if (who != 0) guest_call(ctx, PSO3_CardAbility_BroadcastEvent_80245FE4, g_u32(ctx, self + RULES_OBJ), 6, 0, who, 4, 0);
        }
    }
    guest_call(ctx, PSO3_Battle_PublishAllPlayers, self, 0);
    for (u32 w = 0; w < 4; w++) g_w32(ctx, sp + FLAGS + w * 4, g_u32(ctx, K_FlagInit + w * 4));

    for (u32 seat = 0; seat < 4; seat++) {
        const u32 slot = self + SESSIONS + seat * 4;
        if (g_u32(ctx, slot) == 0) continue;
        const s32 n = (s32)guest_call(ctx, PSO3_AssistList_Rebuild_802695A4, g_u32(ctx, self + ASSISTS), (u32)(s32)(s16)seat);   /* AssistList_Rebuild */
        for (s32 i = 0; i < n; i++) {
            const u32 code = guest_call(ctx, PSO3_AssistList_GetEffectCodeAt_8026925C, g_u32(ctx, self + ASSISTS), (u32)i);   /* AssistList_GetEffectCodeAt */
            switch (code) {
            case 0x18: case 0x22: {                                      /* shuffle the deck unless the rules forbid it */
                const u32 rules = g_u32(ctx, self + RULES);
                if (g_s8(ctx, rules + RULE_NO_SHUFFLE_A) != 0) break;
                if (g_s8(ctx, rules + RULE_NO_SHUFFLE_B) != 0) break;
                guest_call(ctx, PSO3_Player_ShuffleDeck, g_u32(ctx, slot));
                break;
            }
            case 0x1E: guest_call(ctx, PSO3_Player_Trash1, g_u32(ctx, slot)); break;
            case 0x1F: guest_call(ctx, PSO3_Player_EmptyHand, g_u32(ctx, slot)); break;
            case 0x20: guest_call(ctx, PSO3_Player_Hitman, g_u32(ctx, slot)); break;
            case 0x21: guest_call(ctx, PSO3_Player_AssistTrash, g_u32(ctx, slot)); break;
            case 0x23: g_w32(ctx, sp + FLAGS + seat * 4, 1); break;      /* release this player's controlled card below */
            default: break;
            }
        }
    }
    for (u32 seat = 0; seat < 4; seat++) {
        const u32 s = g_u32(ctx, self + SESSIONS + seat * 4);
        if (s != 0 && g_s32(ctx, sp + FLAGS + seat * 4) != 0)
            guest_call(ctx, PSO3_Player_ReleaseControlledCard, s);
    }
    for (u32 seat = 0; seat < 4; seat++) {
        const u32 s = g_u32(ctx, self + SESSIONS + seat * 4);
        if (s == 0) continue;
        if (guest_call(ctx, PSO3_Player_GetAssistDuration, s) != 90) continue;
        if (g_s8(ctx, s + SESSION_BYTE_24C) > 0) continue;
        guest_call(ctx, PSO3_Player_ReleaseControlledCard, s);
        guest_call(ctx, PSO3_Player_PublishState_8023BD98, s, 0);
    }
    g_w32(ctx, self + PHASE, 3);
    port_frame_leave(ctx, 0x40);
}

/* =====================================================================================
 * 0x80242BB0  PSO3_TCardServer_Ctor  (126 instructions)
 * r3 = the object to construct (the battle server, TCardServer). Sets the vtable, copies the rules pointer
 * (+0x10) to +0xDDC, clears the 4 player slots (+0xE00, +0xE10), creates the special-card object (0xF0 bytes,
 * PSO3_TCardSpecial_Ctor) into +0xDE0, sets the turn bookkeeping, runs ClearPlayerReadyFlags and the
 * V2 crypt init (+0xCE0), zeroes the counters, fills the 0x18 bytes at +0xDE8 with 0xFF, broadcasts the rules,
 * creates the assist server (0xC4 bytes) into +0x1B3C and the ruler server (0x94 bytes) into +0x1B44,
 * links them (StoreTriple), then builds a type-0x46 event packet on the stack with two 0x40-byte text fields
 * copied from the data strings and sends it. Returns the result of SendEventPacket (r3 is whatever it left).
 * Host effect: sends a battle packet; allocates.
 * ===================================================================================== */
void port_TCardServer_Ctor(CPUState* ctx)
{
    enum {
        SESSIONS = 0xE00, SESSIONS_B = 0xE10, RULES_PTR = 0x10, RULES = 0xDDC, SPECIAL = 0xDE0, ASSISTS = 0x1B3C,
        ASSISTS_STATE = 0x1B40, RULER = 0x1B44, TRIPLE = 0xDE8, CRYPT = 0xCE0,
        TURN_COUNT = 0x28, PHASE = 0x2C, SIDE_FIRST = 0x30, SIDE_FLAG = 0x34,
        SRV_STARTED = 0x38, SRV_PHASE = 0x3C, CARDSRV_NEXT_PLAYER = 0x44, LOBBY_DEMO_RECORD = 0x20,
        PKT = 8, PKT_TEXT_A = 0x10, PKT_TEXT_B = 0x50, PKT_TERM = 0x90
    };
    static const u32 K_TextA = G_STR_V1_FINAL2_0_03_09_13_15_30_BY_K_TOYA, K_TextB = G_STR_APR_5_2004_15_03_57;
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0xE0);
    /* vtable, then the rules pointer is copied from +0x10 to its working slot */
    g_w32(ctx, self + 0, g_u32(ctx, G_VTABLE_PTR_TCARDSERVER));                   /* vtable */
    g_w32(ctx, self + RULES, g_u32(ctx, self + RULES_PTR));
    for (u32 i = 0; i < 4; i++) { g_w32(ctx, self + SESSIONS + i * 4, 0); g_w32(ctx, self + SESSIONS_B + i * 4, 0); }
    u32 obj = guest_call(ctx, K_Heap_Alloc, 0xF0);
    if (obj != 0) obj = guest_call(ctx, PSO3_TCardSpecial_Ctor, obj, self);
    g_w32(ctx, self + SPECIAL, obj);
    /* turn bookkeeping: turn count 1, phase 0, first side and side-to-move both -1 (not yet decided) */
    g_w32(ctx, self + TURN_COUNT, 1);
    g_w32(ctx, self + PHASE, 0);
    g_w32(ctx, self + SIDE_FIRST, 0xFFFFFFFFu);
    g_w32(ctx, self + SIDE_FLAG, g_u32(ctx, self + SIDE_FIRST));
    g_w8(ctx, self + 0x40, 0);
    g_w32(ctx, self + CARDSRV_NEXT_PLAYER, g_u32(ctx, self + SIDE_FLAG));
    guest_call(ctx, PSO3_TCardServer_ClearPlayerReadyFlags, self);
    g_w32(ctx, self + SRV_PHASE, 0);
    g_w8(ctx, self + SRV_STARTED, 0);
    /* crypt state, then clear the counters and timers */
    guest_call(ctx, PSO3_V2Crypt_Init, self + CRYPT, 0);
    static const u16 zeroed[] = {                                        /* the word fields cleared, in the original's order */
        0x1B6C, 0x1B68, 0x1B74, 0x1B70, 0x1B7C, 0x1B78, 0x1B84, 0x1B80, 0x1B8C, 0x1B88, 0xDCC, 0x1B90, 0xDD0,
        0x1C, 0x20, 0xDD4, 0x1DBC, 0x1DC0, 0x1DB4, 0x1DB8, 0x24, 0x1F60, 0x1F5C, 0xDD8
    };
    for (unsigned i = 0; i < sizeof zeroed / sizeof zeroed[0]; i++) g_w32(ctx, self + zeroed[i], 0);
    guest_call(ctx, K_Memset, self + TRIPLE, 0xFFFFFFFFu, 0x18);
    guest_call(ctx, PSO3_TCardServer_BroadcastRulesIfChanged_80241D94, self, 0);
    /* the assist server and the ruler server, linked to the rules and the triple */
    obj = guest_call(ctx, K_Heap_Alloc, 0xC4);
    if (obj != 0) obj = guest_call(ctx, PSO3_TCardAssistServer_Ctor, obj, self);
    g_w32(ctx, self + ASSISTS, obj);
    g_w16(ctx, self + ASSISTS_STATE, 1);
    obj = guest_call(ctx, K_Heap_Alloc, 0x94);
    if (obj != 0) obj = guest_call(ctx, PSO3_TCardRulerServer_Ctor, obj, self);
    g_w32(ctx, self + RULER, obj);
    {
        const u32 rules = g_u32(ctx, self + RULES);
        const u32 ruler = g_u32(ctx, self + RULER);
        const u32 assists = g_u32(ctx, self + ASSISTS);
        guest_call(ctx, PSO3_Object_StoreTriple6cB, ruler, rules + LOBBY_DEMO_RECORD, self + TRIPLE, assists);
    }
    /* the type-0x46 event packet: two 0x40-byte text fields, terminator byte, byte-swapped header, sent */
    guest_call(ctx, PSO3_BattleCmdHandler_46, sp + PKT);
    guest_call(ctx, K_Strncpy, sp + PKT_TEXT_A, K_TextA, 0x40);
    guest_call(ctx, K_Strncpy, sp + PKT_TEXT_B, K_TextB, 0x40);
    g_w8(ctx, sp + PKT_TERM, 0);
    guest_call(ctx, PSO3_ByteSwap16At2And32Alt43, sp + PKT);
    ctx->gpr[3] = guest_call(ctx, PSO3_Battle_SendEventPacket_8023E6B0, self, sp + PKT);
    port_frame_leave(ctx, 0xE0);
}

/* =====================================================================================
 * 0x802AC7C8  PSO3_BattleHud_GatherPlayerInfo  (97 instructions)
 * r3 = the battle HUD, r4 = an output array of 4 records of 0x20 bytes (one per seat). Fills for each seat:
 *   +0x00 seat in use, +0x04 has a visible card, +0x08 seat is on our team, +0x0C the card's owner is on our
 *   team, +0x10 -> the seat's card entry (battle player obj + 0x6C4 + seat * 0x175C), +0x14 / +0x18 / +0x1C the
 *   card record's value (s16 at +0x98) as digits: (v/1000)%10, (v/100)%10 and v%100.
 *   Unused words are cleared (flags 0, digits -1).
 * Nothing is written when the HUD's player object does not exist. No result.
 * ===================================================================================== */
void port_BattleHud_GatherPlayerInfo(CPUState* ctx)
{
    enum { HUD_SEAT = 0x1C, HUD_BATTLE = 0xC00, HUD_TEAM = 0x24, ENTRIES = 0x6C4, ENTRY_STRIDE = 0x175C, OUT_STRIDE = 0x20,
           ENTRY_CARD = 6, ENTRY_HANDLE = 8, RECORD_VALUE = 0x98,
           OUT_IN_USE = 0, OUT_HAS_CARD = 4, OUT_OUR_TEAM = 8, OUT_OWNER_OUR_TEAM = 0xC, OUT_ENTRY = 0x10,
           OUT_DIGIT_A = 0x14, OUT_DIGIT_B = 0x18, OUT_DIGIT_C = 0x1C };
    const u32 hud = ctx->gpr[3];
    const u32 out = ctx->gpr[4];
    const u32 player_obj = guest_call(ctx, PSO3_Battle_GetPlayerObj_801EC080, (u32)g_s16(ctx, hud + HUD_SEAT));
    if (player_obj == 0) return;
    const u32 d8 = guest_call(ctx, PSO3_Obj_GetD8, g_u32(ctx, hud + HUD_BATTLE));
    for (u32 i = 0; i < 4; i++) {
        const u32 rec = out + i * OUT_STRIDE;
        const u32 entry = player_obj + ENTRIES + i * ENTRY_STRIDE;
        for (u32 w = 0; w < 5; w++) g_w32(ctx, rec + w * 4, 0);
        for (u32 w = 5; w < 8; w++) g_w32(ctx, rec + w * 4, 0xFFFFFFFFu);
        if (guest_call(ctx, PSO3_AI_Sim_IsValidPlayerIndex, i) == 0) continue;
        if (guest_call(ctx, PSO3_Battle_IsPlayerSlotLiveAndEntryLive, d8, i) == 0) continue;                     /* IsPlayerSlotLiveAndEntryLive */
        g_w32(ctx, rec + OUT_IN_USE, 1);
        const u32 team = guest_call(ctx, PSO3_AI_Sim_GetPlayerTeam, g_u32(ctx, hud + HUD_BATTLE), i);
        g_w32(ctx, rec + OUT_OUR_TEAM, team == g_u32(ctx, hud + HUD_TEAM) ? 1u : 0u);
        if (entry == 0) continue;                                    /* the original tests the sum with add. */
        if (g_s16(ctx, entry + ENTRY_HANDLE) == -1) continue;
        const u32 card = guest_call(ctx, PSO3_CardTable_GetRecordById_Thunk_8022C7C0, (u32)g_s16(ctx, entry + ENTRY_CARD));   /* GetRecordById_Thunk */
        g_w32(ctx, rec + OUT_HAS_CARD, 1);
        g_w32(ctx, rec + OUT_ENTRY, entry);
        s32 v = g_s16(ctx, card + RECORD_VALUE);
        s32 q = v / 1000;
        g_w32(ctx, rec + OUT_DIGIT_A, (u32)(q - (q / 10) * 10));
        v = g_s16(ctx, card + RECORD_VALUE);
        q = v / 100;
        g_w32(ctx, rec + OUT_DIGIT_B, (u32)(q - (q / 10) * 10));
        v = g_s16(ctx, card + RECORD_VALUE);
        g_w32(ctx, rec + OUT_DIGIT_C, (u32)(v - (v / 100) * 100));
        const u32 owner = guest_call(ctx, PSO3_CardHandle_GetPlayerIndex_b, (u32)g_s16(ctx, entry + ENTRY_HANDLE));   /* GetPlayerIndex_b */
        const u32 team2 = guest_call(ctx, PSO3_AI_Sim_GetPlayerTeam, g_u32(ctx, hud + HUD_BATTLE), owner);
        g_w32(ctx, rec + OUT_OWNER_OUR_TEAM, team2 == g_u32(ctx, hud + HUD_TEAM) ? 1u : 0u);
    }
}

/* =====================================================================================
 * 0x80229C38  PSO3_TCGame_Ctor  (209 instructions)
 * r3 = the TCGame object (the in-game scene root). Runs TObject_Ctor, sets the vtable (0x8047A2DC) and the
 * class word, fills the 256-byte random table at +0x5C with bytes drawn from rand(), registers itself as the
 * current game (r13-0x4450) if none is, clears the counters, stores the starting tick (+0x15C), the scene id
 * (+0x44) and the scene's table row (r13-0x4458 + id * 32; its +8 goes to +0x174), and creates the scene's
 * objects: the map folders (one TCMapFolder per entry of the row) with their per-folder callbacks, the init
 * table, and, unless the scene is the lobby root, the 2D screen layer, the big effect object, the rain
 * controller (scene 7), the special-camera object, the after-display manager, the floor item loader, the
 * scene light and the card rulers. Returns the object (r3). If PSO3_SceneInit_IsAborted() is true after the
 * scene fields are set it returns at once.
 * Host effect: rand() draws; allocations; scene objects spawn.
 * ===================================================================================== */
void port_TCGame_Ctor(CPUState* ctx)
{
    enum {
        CLASS_WORD = 0x18, RANDOM_TABLE = 0x5C, RANDOM_COUNT = 0x100,
        TEAM_A = 0x30, TEAM_B = 0x20, SCENE_ID = 0x44, CORNERS = 0x48, BRIGHT = 0x40, FRAMES_ALL = 0x58, FIELD_1C = 0x1C,
        ROW_FOLDER_COUNT = 0xC, ROW_CALLBACKS = 0x10, ROW_FOLDER_IDS = 0x14, ROW_SCENE_WORD = 8,
        START_TICK = 0x15C, ELAPSED = 0x160, FRAMES = 0x164, BGM_DELAY = 0x168, TIMER_ON = 0x16C, FOLDER_LIST = 0x170,
        SCENE_WORD = 0x174, ROW_STRIDE_SHIFT = 5
    };
    static const u32 K_VtableBase = G_VTABLE_BASE;                         /* r31 */
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x60);
    guest_call(ctx, K_TObject_Ctor, self);                               /* r4 = the caller's second argument, unchanged */
    g_w32(ctx, self + CLASS_WORD, K_VtableBase + 0x1DB4);
    const f64 magic = lf_f64(((u64)g_u32(ctx, G_TCGAME_I2F_BIAS_F64) << 32) | g_u32(ctx, 0x80419BACu));   /* f29: 2^52 + 2^31 */
    g_w32(ctx, self + 0, g_u32(ctx, G_VTABLE_PTR_TCGAME));
    const f64 scale_a = (f64)g_f32(ctx, G_F64_5_87747ENEG39);                /* f30 */
    const f64 scale_b = (f64)g_f32(ctx, G_F32_8192_0);                /* f31 */
    for (u32 i = 0; i < RANDOM_COUNT; i++) {
        const u32 r = guest_call(ctx, K_Rand);
        const u32 low = r ^ 0x80000000u;
        g_w32(ctx, sp + 8, 0x43300000u);
        g_w32(ctx, sp + 0xC, low);
        const f64 as_double = lf_f64(((u64)0x43300000u << 32) | low);
        const f64 f0 = (f64)(f32)(as_double - magic);                    /* fsubs */
        const f64 f1 = (f64)(f32)(scale_b * (f64)(f32)(scale_a * f0));   /* fmuls, fmuls */
        ctx->fpr[1] = f1; ctx->ps1[1] = f1;
        g_w8(ctx, self + RANDOM_TABLE + i, guest_call(ctx, K_CvtFpToUnsigned));
    }
    if (g_u32(ctx, G_CURRENT_TCGAME) == 0) g_w32(ctx, G_CURRENT_TCGAME, self);   /* the current game object */
    /* clear the two 4-word tables, then the counters and the starting clock */
    for (u32 i = 0; i < 4; i++) { g_w32(ctx, self + TEAM_A + i * 4, 0); g_w32(ctx, self + TEAM_B + i * 4, 0); }
    g_w32(ctx, self + FIELD_1C, 0);
    g_w32(ctx, self + BRIGHT, g_u32(ctx, G_BLEND_FLOOR_F32));              /* lfs + stfs: starting screen brightness */
    g_w32(ctx, self + FRAMES_ALL, 0);
    g_w32(ctx, self + TIMER_ON, 0);
    g_w32(ctx, self + START_TICK, guest_call(ctx, K_GetTimeLow, 0));
    g_w32(ctx, self + ELAPSED, 0);
    g_w32(ctx, self + FRAMES, 0);
    g_w32(ctx, self + BGM_DELAY, 1);
    g_w32(ctx, G_STAGE_SCENE_TABLE, K_VtableBase + 0x1988);                  /* the scene table (rows of 32 bytes) */
    g_w32(ctx, self + SCENE_ID, guest_call(ctx, K_Scene_GetCurrentId));
    const u32 row = g_u32(ctx, G_STAGE_SCENE_TABLE) + (g_u32(ctx, self + SCENE_ID) << ROW_STRIDE_SHIFT);
    const u32 corner = g_u32(ctx, G_BLEND_FULL_F32);
    g_w32(ctx, self + CORNERS + 0x0, corner);
    g_w32(ctx, self + CORNERS + 0x4, corner);
    g_w32(ctx, self + CORNERS + 0x8, corner);
    g_w32(ctx, self + CORNERS + 0xC, corner);
    g_w32(ctx, self + SCENE_WORD, g_u32(ctx, row + ROW_SCENE_WORD));
    g_w32(ctx, self + FOLDER_LIST, 0);
    if (guest_call(ctx, PSO3_SceneInit_IsAborted) != 0) {
        ctx->gpr[3] = self;
        port_frame_leave(ctx, 0x60);
        return;
    }
    /* the folder list object (a plain TObject child of the game) */
    {
        u32 obj = guest_call(ctx, K_Heap_Alloc, 0x1C);
        if (obj != 0) obj = guest_call(ctx, K_TObject_Ctor, obj, self);
        g_w32(ctx, self + FOLDER_LIST, obj);
    }
    /* the scene row: +0xC = number of map folders, +0x10 -> the callback records (16 bytes each, ended by a record
     * whose first three words are all zero), +0x14 -> the folder ids (one word per folder). For every folder: a
     * TCMapFolder is created, then every callback record is run: word 0 is a function called with the registers as
     * they are (the original passes nothing), word 8 makes a component from the folder, and the component's
     * sub-object (+0xC) gets its vtable slot 8 (+0x20) called with the record's word 3. */
    for (s32 f = 0; f < g_s32(ctx, row + ROW_FOLDER_COUNT); f++) {
        u32 folder = guest_call(ctx, K_Heap_Alloc, 0xFC);
        if (folder != 0) {
            const u32 ids = g_u32(ctx, row + ROW_FOLDER_IDS);
            folder = guest_call(ctx, PSO3_TCMapFolder_Ctor, folder, self, (u32)f, g_u32(ctx, ids + (u32)f * 4));
        }
        for (u32 rec = g_u32(ctx, row + ROW_CALLBACKS);; rec += 0x10) {
            if (g_u32(ctx, rec) == 0 && g_u32(ctx, rec + 4) == 0 && g_u32(ctx, rec + 8) == 0) break;
            if (g_u32(ctx, rec) != 0) guest_call(ctx, g_u32(ctx, rec));
            if (g_u32(ctx, rec + 8) != 0) {
                const u32 comp = guest_call(ctx, g_u32(ctx, rec + 8), folder);
                if (comp != 0) {
                    const u32 vt = g_u32(ctx, comp + 0xC);
                    guest_call(ctx, g_u32(ctx, vt + 0x20), comp, g_u32(ctx, rec + 0xC));
                }
            }
        }
    }
    /* run the init table, then (outside the lobby root) the 2D layers and effect objects */
    guest_call(ctx, PSO3_InitTable_RunForward, K_VtableBase + 0x1BE8, 0x70);
    if (guest_call(ctx, PSO3_Scene_IsLobbyRoot) == 0) {                             /* PSO3_Scene_IsLobbyRoot: no */
        const u32 root = G_GAME_OBJ_ROOT_F;
        u32 obj = guest_call(ctx, K_Heap_Alloc, 0x20);
        if (obj != 0) guest_call(ctx, PSO3_Object_CtorThunk9, obj, g_u32(ctx, root), 1);
        guest_call(ctx, PSO3_Eff2DScreenLayer_Create, g_u32(ctx, root));
        obj = guest_call(ctx, K_Heap_Alloc, 0x20);
        if (obj != 0) guest_call(ctx, PSO3_Object_CtorThunk9, obj, g_u32(ctx, root), 0);
        guest_call(ctx, PSO3_Object_CreateWithCtorBig, g_u32(ctx, root));
        if (guest_call(ctx, K_Scene_GetCurrentId) == 7) guest_call(ctx, PSO3_TObjRainCtrl_Spawn);
        if (guest_call(ctx, PSO3_Scene_IsSpecialCameraArea_80191C70) != 0) {
            if (g_s8(ctx, G_LIVE_TCARD_DEMO_RECORD + 0x110) <= 3) {
                obj = guest_call(ctx, K_Heap_Alloc, 0x3C);
                if (obj != 0) guest_call(ctx, PSO3_Object_CreateWithCtor, obj, g_u32(ctx, root));
            }
        }
    }
    {
        const u32 obj = guest_call(ctx, K_Heap_Alloc, 0x1C);
        if (obj != 0) guest_call(ctx, PSO3_TCMapFolder_ManageAfterDisp_Ctor, obj, g_u32(ctx, G_GAME_OBJ_ROOT_F));   /* TCMapFolder_ManageAfterDisp_Ctor */
    }
    /* floor items, scene light and the card rulers finish the scene setup */
    guest_call(ctx, PSO3_Stub_Nop_FA);
    guest_call(ctx, PSO3_TItemLoad_CreateAndSpawnFloorItem);
    guest_call(ctx, PSO3_Light_ApplySceneLight_8008ECB8);
    guest_call(ctx, PSO3_TCGame_CreateCardRulers, self);
    ctx->gpr[3] = self;
    port_frame_leave(ctx, 0x60);
}

/* =====================================================================================
 * 0x802296D4  PSO3_TCGame_Update  (175 instructions)
 * r3 = the TCGame object. Runs only when the folder list (+0x170) exists. Each frame:
 *  - creates the card rulers and counts the frame (+0x58);
 *  - the battle clock: with the timer on (+0x16C) it converts the ticks since +0x15C into a frame count
 *    (+0x160) = ticks * PSO3_Global_Get6ca8, counts calls (+0x164), and when the battle has a time limit and the
 *    remaining time (PSO3_Battle_GetTimeRemaining) has just reached 0 sends the "time up" packet; with the timer
 *    off it restarts the clock (+0x15C = now, counters 0);
 *  - mirrors the clock into r13-0x4454 while the mode byte (0x804D6F46) is below 4;
 *  - the stage BGM countdown (+0x168): ticks down while IsBgmDelayElapsed and, at 0, starts the stage's BGM file
 *    when its name is longer than 3 characters;
 *  - eases the two corner pairs (+0x48/+0x4C and +0x50/+0x54) toward their second value, applies the screen
 *    brightness (+0x40) as a global (alpha, 0..255) or clears it, and scales +0x40 down;
 *  - in scene 7 (outside the active modes) picks the fog entry by phase window and passes the target brightness.
 * Host effect: may send a packet; plays BGM; changes globals.
 * ===================================================================================== */
void port_TCGame_Update(CPUState* ctx)
{
    enum {
        SCENE_ID = 0x44, BRIGHT = 0x40, CORNER_A = 0x48, CORNER_A2 = 0x4C, CORNER_B = 0x50, CORNER_B2 = 0x54,
        FRAMES_ALL = 0x58, START_TICK = 0x15C, ELAPSED = 0x160, FRAMES = 0x164, BGM_DELAY = 0x168, TIMER_ON = 0x16C,
        FOLDER_LIST = 0x170
    };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x40);
    guest_call(ctx, K_Stub_NoOp);
    if (g_u32(ctx, self + FOLDER_LIST) == 0) { port_frame_leave(ctx, 0x40); return; }
    guest_call(ctx, PSO3_TCGame_CreateCardRulers, self);
    g_w32(ctx, self + FRAMES_ALL, g_u32(ctx, self + FRAMES_ALL) + 1);
    const s32 remaining = (s32)guest_call(ctx, PSO3_Battle_GetTimeRemaining_80229554);
    if (g_s32(ctx, self + TIMER_ON) != 0) {
        const u32 now = guest_call(ctx, K_GetTimeLow, 0);
        guest_call(ctx, K_TickDiff, now, g_u32(ctx, self + START_TICK));
        const f64 ticks = ctx->fpr[1];                                   /* f31 */
        const u32 rate = guest_call(ctx, PSO3_Global_Get6ca8);
        g_w32(ctx, sp + 0x24, rate);
        g_w32(ctx, sp + 0x20, 0x43300000u);
        const f64 unsigned_rate = lf_f64(((u64)0x43300000u << 32) | rate)
                                - lf_f64(((u64)g_u32(ctx, G_TCGAME_U2F_BIAS_F64) << 32) | g_u32(ctx, 0x80419BB4u));   /* fsub (double) */
        const f64 frames = ticks * unsigned_rate;                        /* fmul (double) */
        ctx->fpr[1] = frames; ctx->ps1[1] = frames;
        g_w32(ctx, self + ELAPSED, guest_call(ctx, K_CvtFpToUnsigned));
        g_w32(ctx, self + FRAMES, g_u32(ctx, self + FRAMES) + 1);
        if (remaining > 0 && guest_call(ctx, PSO3_Battle_GetTimeRemaining_80229554) == 0) {
            guest_call(ctx, PSO3_TCGame_InitTimeUpPacket, sp + 0xC);
            guest_call(ctx, PSO3_TCGame_SendTimeUpPacket, sp + 0xC);
        }
    } else {
        g_w32(ctx, self + START_TICK, guest_call(ctx, K_GetTimeLow, 0));
        g_w32(ctx, self + FRAMES, 0);
        g_w32(ctx, self + ELAPSED, 0);
    }
    guest_call(ctx, K_Stub_NoOp);
    if (g_s8(ctx, G_GAME_TURN_SE_MODE + 6) < 4) g_w32(ctx, G_GAME_LAST_ELAPSED, g_u32(ctx, self + ELAPSED));
    if (g_u32(ctx, self + BGM_DELAY) != 0 && g_s32(ctx, self + TIMER_ON) != 0) {
        if (guest_call(ctx, PSO3_TCGame_IsBgmDelayElapsed) != 0)
            g_w32(ctx, self + BGM_DELAY, g_u32(ctx, self + BGM_DELAY) - 1);
        if (g_u32(ctx, self + BGM_DELAY) == 0) {
            const u32 file = guest_call(ctx, PSO3_TCGame_GetStageBgmFile, g_u32(ctx, self + SCENE_ID));
            if (file != 0 && guest_call(ctx, K_Strlen, file) > 3)
                guest_call(ctx, PSO3_BGM_PlayFile_8013125C, file);
        }
    }
    /* ease the corners: value = first + k * (second - first) (single precision, fused), then the second := the constant */
    {
        const f64 k = (f64)g_f32(ctx, G_F32_0_07);
        const f64 c_end = (f64)g_f32(ctx, G_BLEND_FULL_F32);
        const f64 c_min = (f64)g_f32(ctx, G_F64_5_37764ENEG19);
        f64 a = (f64)g_f32(ctx, self + CORNER_A), b = (f64)g_f32(ctx, self + CORNER_A2);
        f64 d = (f64)(f32)(b - a);
        f64 r = 0;
        if (!ppc_fma(ctx, k, d, a, true, false, false, &r)) r = (f64)(f32)(k * d + a);
        { union { f32 f; u32 u; } x; x.f = (f32)r; g_w32(ctx, self + CORNER_A, x.u); }
        { union { f32 f; u32 u; } x; x.f = (f32)c_end; g_w32(ctx, self + CORNER_A2, x.u); }
        a = (f64)g_f32(ctx, self + CORNER_B); b = (f64)g_f32(ctx, self + CORNER_B2);
        d = (f64)(f32)(b - a);
        if (!ppc_fma(ctx, k, d, a, true, false, false, &r)) r = (f64)(f32)(k * d + a);
        { union { f32 f; u32 u; } x; x.f = (f32)r; g_w32(ctx, self + CORNER_B, x.u); }
        { union { f32 f; u32 u; } x; x.f = (f32)c_end; g_w32(ctx, self + CORNER_B2, x.u); }
        /* brightness: above the minimum it becomes the global alpha byte (min(255, trunc(b * const))) */
        const f64 bright = (f64)g_f32(ctx, self + BRIGHT);
        if (bright > c_min) {
            const f64 scaled = (f64)(f32)((f64)g_f32(ctx, G_F32_256_0) * bright);
            ctx->fpr[1] = scaled; ctx->ps1[1] = scaled;
            u32 alpha = guest_call(ctx, K_CvtFpToUnsigned);
            if (alpha > 0xFF) alpha = 0xFF;
            guest_call(ctx, PSO3_Global_SetFieldAndBit2, alpha & 0xFFu);
        } else {
            guest_call(ctx, PSO3_Global_Set8fClearBit);
        }
        const f64 shrunk = (f64)(f32)((f64)g_f32(ctx, self + BRIGHT) * (f64)g_f32(ctx, G_F64_0_0065625));
        { union { f32 f; u32 u; } x; x.f = (f32)shrunk; g_w32(ctx, self + BRIGHT, x.u); }
    }
    if (guest_call(ctx, K_Scene_GetCurrentId) == 7 && guest_call(ctx, PSO3_Global5CF4_ActiveAndModeNot2or4) == 0) {   /* ..._ActiveAndModeNot2or4 */
        if (guest_call(ctx, PSO3_BattleTime_IsInPhaseWindow, 8, 0, 0, 0, 0) != 0)
            guest_call(ctx, PSO3_FogEntry_CopyViaThunk3, 0xF, 0);
        else if (guest_call(ctx, PSO3_BattleTime_IsInPhaseWindow, 9, 0, 0, 0, 0) != 0)
            guest_call(ctx, PSO3_FogEntry_CopyViaThunk3, 0xE, 0);
        else
            guest_call(ctx, PSO3_FogEntry_CopyViaThunk3, 0xC, 0);
        if (guest_call(ctx, PSO3_BattleTime_IsInPhaseWindow, 0xA, 0, 0, sp + 8, 0) != 0) {
            const f64 target = (f64)(f32)((f64)g_f32(ctx, G_BLEND_FULL_F32) - (f64)g_f32(ctx, sp + 8));
            ctx->fpr[1] = target; ctx->ps1[1] = target;
            guest_call(ctx, PSO3_TCGame_SetTargetBrightness, self);
        }
    }
    guest_call(ctx, K_Stub_NoOp);
    port_frame_leave(ctx, 0x40);
}

/* =====================================================================================
 * 0x8025633C  PSO3_TCAeFrmTaisenShikou_Update  (236 instructions)
 * r3 = the battle "who is ready" frame widget (TCAeFrm subclass). Runs the base update, then decides which
 * message sprite the frame shows (+0x4C): -1 = none, 0x16E = "waiting for the others", 0x172 = "ready, waiting".
 * Inputs: for each seat the frame item's slot tables say whether the local player has a slot (+ ally ready);
 * the map folder / action pool / player queries clear the "active" flag; the time counter at +0xD8 counts up to
 * 0x14 frames before a message is allowed. When the sprite changes it resets the secondary owner and rebuilds
 * the sprite (PSO3_TCAeFrm_RebuildSprite). Finally a numeric child (+0x90) is set to a value, and when its float
 * result crosses a threshold while the sprite is visible a sound effect plays.
 * Host effect: plays a sound effect (PSO3_SE_Play) and rebuilds the sprite.
 * ===================================================================================== */
void port_TCAeFrmTaisenShikou_Update(CPUState* ctx)
{
    enum { SPRITE = 0x4C, FLAGS54 = 0x54, SPRITE_SLOT = 0x58, WAIT_COUNT = 0xD8, CARD_INDEX16 = 0x28, CHILD = 0x90, LAST_F = 0xDC,
           WAIT_LIMIT = 0x14, MSG_WAIT_OTHERS = 0x16E, MSG_READY = 0x172 };
    static const u32 K_FrameItem = PSO3_TCFrameItem_Get_20_80201DA0;
    static const u32 K_Slot5dd4 = PSO3_Table_GetSlot5dd4, K_Slot5dc4 = PSO3_Table_GetSlot5dc4_8021C8D8;
    static const u32 K_AllyReady = PSO3_Battle_IsPlayerOrAllyReady;
    const u32 self = ctx->gpr[3];
    guest_call(ctx, PSO3_TCAeFrm_Update_8021DAD0, self);
    int has_slot = 0;       /* r31 */
    int active = 0;         /* r30 */
    int ready = 0;          /* r29 */
    int blocked = 0;        /* r28 */
    if (guest_call(ctx, K_Scene_IsCardBattle) != 0) {
        for (s32 i = 0; i < 4; i++) {
            if (i != g_s32(ctx, G_GAME_HUD_SEAT)) continue;              /* only our own seat counts */
            active = 1;
            const u32 item = guest_call(ctx, K_FrameItem, self);
            if (guest_call(ctx, K_Slot5dd4, item, (u32)i) != 0) {
                has_slot = 1;
                int r = 0;
                if (guest_call(ctx, K_AllyReady, (u32)i) != 0 || ready != 0) r = 1;
                ready = r;
            }
        }
        const s32 seat = g_s32(ctx, G_GAME_HUD_SEAT);
        if (seat >= 0 && seat < 4) {
            const u32 sub = guest_call(ctx, PSO3_Battle_GetPlayerSub8C, (u32)(s32)(s16)seat);
            if (sub != 0 && (g_u32(ctx, sub + 4) & 2u) != 0) active = 0;
        }
    } else {
        for (s32 i = 0; i < 4; i++) {
            if (guest_call(ctx, K_Slot5dc4, guest_call(ctx, K_FrameItem, self), (u32)i) == 0) continue;
            active = 1;
            if (guest_call(ctx, K_Slot5dd4, guest_call(ctx, K_FrameItem, self), (u32)i) != 0) {
                has_slot = 1;
                int r = 0;
                if (guest_call(ctx, K_AllyReady, (u32)i) != 0 || ready != 0) r = 1;
                ready = r;
            }
        }
    }
    if (guest_call(ctx, K_FrameItem, self) != 0
        && guest_call(ctx, PSO3_Obj_GetSub20_801DEA0C, guest_call(ctx, K_FrameItem, self)) != 0
        && guest_call(ctx, PSO3_ActionPool_GetCount, guest_call(ctx, PSO3_Obj_GetSub20_801DEA0C, guest_call(ctx, K_FrameItem, self))) != 0)   /* ActionPool_GetCount */
        active = 0;
    if (guest_call(ctx, PSO3_Battle_AnyPlayerHas104) != 0) blocked = 1;
    {
        const u32 word0 = guest_call(ctx, PSO3_Obj_GetWord0_801DEA04, guest_call(ctx, K_FrameItem, self));
        if (guest_call(ctx, PSO3_TCMapFolder_AreAllPlayersIdleViaThunk_801DF48C, word0) != 0) blocked = 1;       /* TCMapFolder_AreAllPlayersIdleViaThunk */
    }
    const u32 card = guest_call(ctx, PSO3_TObject_CallVf12_801DD254, guest_call(ctx, K_FrameItem, self), (u32)g_s16(ctx, self + CARD_INDEX16));   /* CallVf12 */
    if (card != 0 && guest_call(ctx, PSO3_Battle_AllPlayersReady_801EEE30) == 0) blocked = 1;
    if (guest_call(ctx, K_Scene_IsCardBattle) == 0 && card != 0) {
        const s32 v = (s32)guest_call(ctx, g_u32(ctx, g_u32(ctx, card + 8) + 0x14), card);   /* the card's vtable slot 5 */
        if (v <= 1) active = 0;
    }
    int kill = 0;
    if (card != 0) {
        const u32 seat = guest_call(ctx, PSO3_Card_GetSeatIndex_801DD2DC, card);
        if (guest_call(ctx, PSO3_Battle_PlayerQueryIfPresent_801EB364, (u32)(s32)(s16)seat) != 0) kill = 1;
    }
    if (!kill && g_s8(ctx, G_GAME_TURN_SE_MODE + 6) >= 4) kill = 1;
    if (kill) { has_slot = 0; active = 0; ready = 0; }

    s32 sprite = -1;
    if (card == 0 || !active) {
        g_w32(ctx, self + WAIT_COUNT, 0);
    } else if (!has_slot) {
        const s32 n = g_s32(ctx, self + WAIT_COUNT);
        if (n >= WAIT_LIMIT) sprite = MSG_WAIT_OTHERS;
        else if (!blocked) g_w32(ctx, self + WAIT_COUNT, (u32)n + 1);
    } else if (!ready) {
        g_w32(ctx, self + WAIT_COUNT, 0);
    } else {
        const s32 n = g_s32(ctx, self + WAIT_COUNT);
        if (n >= WAIT_LIMIT) sprite = MSG_READY;
        else if (!blocked) g_w32(ctx, self + WAIT_COUNT, (u32)n + 1);
    }
    if (sprite != g_s32(ctx, self + SPRITE)) {
        if (sprite == -1) guest_call(ctx, PSO3_TCAeFrm_SetSecondaryOwner_80212A30, self, 1);
        if (!(sprite == -1 && (g_u32(ctx, self + FLAGS54) & 0xF0000000u) != 0)) {
            guest_call(ctx, PSO3_TCAeFrm_SetSecondaryOwner_80212A30, self, 0);
            g_w32(ctx, self + SPRITE_SLOT, 0xFFFFFFFFu);
            g_w32(ctx, self + SPRITE, (u32)sprite);
            guest_call(ctx, PSO3_TCAeFrm_RebuildSprite_8021DFF4, self, 1);
        }
    }
    const u32 child = g_u32(ctx, self + CHILD);
    if (child != 0) {
        ctx->fpr[1] = (f64)g_f32(ctx, G_F64_3_05176ENEG5); ctx->ps1[1] = ctx->fpr[1];
        guest_call(ctx, PSO3_Ae_SetF30_8024F298, child);
        guest_call(ctx, PSO3_Object_GetFloatByIndex, g_u32(ctx, self + CHILD), 2);
        const f64 value = ctx->fpr[1];                                   /* f31 */
        const f64 threshold = (f64)g_f32(ctx, G_F32_0_2_3454);
        const f64 last = (f64)g_f32(ctx, self + LAST_F);
        if (value >= threshold && last < threshold && (g_u32(ctx, self + FLAGS54) & 0xF0000000u) != 0)
            guest_call(ctx, PSO3_SE_Play_80130608, 0x51474u, 0, 0, 0);
        { union { f32 f; u32 u; } x; x.f = (f32)value; g_w32(ctx, self + LAST_F, x.u); }
    }
}

/* NetSession fields (named in readability round 3). */
enum {
    NETSESSION_VTABLE = 0x18,   /* u32 vtable pointer (VTABLE_TLobby) */
};

/* =====================================================================================
 * 0x80098C74  PSO3_NetSession_Ctor  (442 instructions)
 * r3 = the object to construct. The network session (the online lobby / battle connection): TObject_Ctor, the
 * vtable (0x80446B5C), then resets the whole block of session globals around r13-0x5BB8 .. r13-0x5918 (the
 * seat, the room and download counters, the current-session pointer r13-0x5918 = this object), clears the three
 * session buffers (0x8049E4DC 0x20 bytes, 0x8049F288 0xC0, 0x8049E4FC 0xD50), allocates the TProtocol object
 * (0xDD38 bytes, 0x42 or 0x43 as the channel count by the video mode flag) and stores it in r13-0x59B0.
 * Finally installs the protocol's command handler table: 70 function pointers (the "net command" handlers
 * for login, ship/block select, lobby, battle sync, card trades, downloads ...) at proto + 0xDC10 .. 0xDD34.
 * Returns the object (r3).
 * Host effect: allocates the protocol object (it opens the connection in its own constructor).
 * ===================================================================================== */
void port_NetSession_Ctor(CPUState* ctx)
{
    static const u32 K_SessionBase = G_SESSION_BASE;                        /* r26 */
    /* the r13 globals set to zero (word) in the original's order; the halfwords and the ones set to 1 follow below */
    struct P1fSd { s16 off; u8 size; u8 value; };
    static const struct P1fSd globals[] = {
        { -0x5960, 4, 0 }, { -0x595C, 4, 0 }, { -0x5958, 4, 0 }, { -0x5954, 4, 0 }, { -0x5950, 4, 0 }, { -0x594C, 4, 0 },
        { -0x5948, 4, 0 }, { -0x5944, 4, 0 }, { -0x5940, 4, 0 }, { -0x593C, 4, 0 }, { -0x5938, 4, 0 }, { -0x5934, 4, 0 },
        { -0x5930, 4, 0 }, { -0x592C, 4, 0 }, { -0x5928, 4, 0 }, { -0x5924, 4, 0 }, { -0x59AC, 4, 0 }, { -0x59A8, 4, 0 },
        { -0x59A4, 2, 0 }, { -0x59A2, 2, 0 }, { -0x59A0, 2, 0 }, { -0x599C, 4, 0 }, { -0x5998, 4, 0 }, { -0x5994, 4, 1 },
        { -0x5990, 4, 0 }, { -0x598C, 4, 0 }, { -0x5988, 4, 0 }, { -0x5984, 4, 0 }, { -0x5980, 4, 0 }, { -0x597C, 4, 0 },
        { -0x5978, 4, 0 }, { -0x5974, 4, 0 }, { -0x5970, 4, 1 }, { -0x596C, 4, 0 }, { -0x5968, 4, 0 }, { -0x5964, 4, 0 },
        { -0x5920, 4, 0 }, { -0x5BB8, 4, 0 }, { -0x5BAC, 4, 0 }
    };
    /* the TProtocol handler table: { offset in the protocol object, handler address (0 = none) } in the original's store order */
    static const struct { u32 off; u32 fn; } handlers[] = {
    { 0x0DC10u, PSO3_Net_Cmd_LoginResult },
    { 0x0DC14u, PSO3_Net_Cmd_NameCheckResult },
    { 0x0DC18u, PSO3_Net_Cmd_LoginStatus },
    { 0x0DC1Cu, PSO3_Net_Cmd_CloseSessionUI },
    { 0x0DC2Cu, 0x00000000u },   /*  */
    { 0x0DC28u, PSO3_Net_Cmd_ShowMessage_0xd4 },
    { 0x0DC20u, PSO3_Net_Cmd_ShipBlockSelect },
    { 0x0DC24u, PSO3_Net_Cmd_ShipBlockSelect_Alt },
    { 0x0DC30u, PSO3_Net_Cmd_ShowMessage_0xd5 },
    { 0x0DC38u, 0x00000000u },   /*  */
    { 0x0DC3Cu, 0x00000000u },   /*  */
    { 0x0DC40u, PSO3_Net_Cmd_GameStart },
    { 0x0DC44u, 0x00000000u },   /*  */
    { 0x0DC48u, PSO3_Lobby_Start },
    { 0x0DC34u, PSO3_Net_Cmd_ReceiveInfoText },
    { 0x0DC4Cu, PSO3_Net_Cmd_Nop },
    { 0x0DC54u, PSO3_Net_Cmd_BurstOverwritePlayer },
    { 0x0DC58u, PSO3_Net_Cmd_PlayerExitKick },
    { 0x0DC5Cu, PSO3_Net_Cmd_BurstPlayerJoin },
    { 0x0DC60u, PSO3_Net_Cmd_PlayerExitSimple },
    { 0x0DC74u, PSO3_Net_Cmd_TransferStep },
    { 0x0DC78u, PSO3_NetCb_GuildCardSearchResult },
    { 0x0DC64u, PSO3_Net_Cmd_RegistrationResult },
    { 0x0DC68u, PSO3_Net_Cmd_NameCheckResult2 },
    { 0x0DC70u, PSO3_SendCharInfoPacket2 },
    { 0x0DC7Cu, PSO3_Net_Cmd_SyncCameraPos },
    { 0x0DC80u, PSO3_Net_Cmd_CharSelectFlow },
    { 0x0DC84u, PSO3_Net_Cmd_MiscTrigger_1 },
    { 0x0DC88u, PSO3_Net_Cmd_MiscTrigger_3 },
    { 0x0DC8Cu, PSO3_Net_Cmd_MergeRankingEntries },
    { 0x0DCF0u, PSO3_Net_Cmd38_TurnStart },
    { 0x0DCF4u, PSO3_Net_Cmd_StoreRoomData },
    { 0x0DCF8u, PSO3_Net_Cmd3a_SetCard },
    { 0x0DCFCu, PSO3_Net_Cmd_RelayPacket },
    { 0x0DD00u, PSO3_Net_Cmd_MiscTrigger_2 },
    { 0x0DD04u, PSO3_Net_Cmd34_PartialState },
    { 0x0DC94u, PSO3_Net_Cmd_RecvRecord11d4 },
    { 0x0DC98u, PSO3_Net_Cmd_RecvRecord124 },
    { 0x0DC9Cu, PSO3_NetCb_OnlineQuestOpenFile },
    { 0x0DCA0u, PSO3_NetCb_OnlineQuestWriteChunk },
    { 0x0DCA4u, PSO3_Lobby_DownloadStart },
    { 0x0DCA8u, PSO3_Lobby_DownloadComplete },
    { 0x0DCACu, PSO3_QuestDl_BeginFile },
    { 0x0DCB0u, PSO3_QuestDl_ReceiveChunk },
    { 0x0DCBCu, PSO3_Net_Cmd2b_RoomMessage },
    { 0x0DCB8u, PSO3_Net_Cmd_ShowInfoList },
    { 0x0DCC0u, PSO3_Net_Cmd_KickPlayersByRoom },
    { 0x0DCC8u, PSO3_Net_Cmd_MergeRankingEntries_dcc8 },
    { 0x0DD08u, PSO3_NetCb_ItemTradeReceiveItems },
    { 0x0DD0Cu, PSO3_MatchResult_UserResponse },
    { 0x0DD10u, PSO3_NetCb_ItemTradeExecute },
    { 0x0DC90u, PSO3_Net_Cmd_MiscTrigger_4 },
    { 0x0DCCCu, PSO3_Net_Cmd_StoreSessionPtr598c },
    { 0x0DCD0u, PSO3_Net_Cmd_LoadPlayerExtraData_Wrapper },
    { 0x0DCD4u, PSO3_Net_Cmd_ShowInfoList_KansenList },
    { 0x0DCD8u, PSO3_Net_Cmd32_BattleFullState },
    { 0x0DCDCu, PSO3_Net_CmdInfoCounter },
    { 0x0DCE0u, PSO3_Net_Cmd3d_CardGameInit },
    { 0x0DCE4u, PSO3_Net_Cmd35_BattleFieldUpdate },
    { 0x0DCE8u, PSO3_Net_Cmd_UpdateDeckMap },
    { 0x0DCECu, PSO3_Net_Cmd37_PhaseEnd },
    { 0x0DD14u, PSO3_Net_Cmd41_BattleStart },
    { 0x0DD18u, PSO3_Net_Cmd_UpdateRosterSlot },
    { 0x0DD1Cu, PSO3_Net_Cmd42_TeamSelect },
    { 0x0DD20u, PSO3_Net_Cmd_BurstJoinIdentity },
    { 0x0DD24u, PSO3_Net_Cmd45_GameReady },
    { 0x0DD34u, PSO3_Net_Cmd_TriggerEvent20 },
    { 0x0DD28u, PSO3_Net_Cmd_CardTradeMsgA },
    { 0x0DD2Cu, PSO3_Net_Cmd47_CardTradeAbort },
    { 0x0DD30u, PSO3_Net_Cmd_CardTradeMsgB },
    };
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_TObject_Ctor, self);                               /* r4 = the caller's second argument, unchanged */
    g_w32(ctx, self + NETSESSION_VTABLE, VTABLE_TLobby);                                /* vtable */
    guest_call(ctx, PSO3_Nop_80026208, self + 0x1C);
    guest_call(ctx, PSO3_Stub_Nop_EN);
    g_w32(ctx, self + 0, g_u32(ctx, G_CLASSNAME_TLOBBY));
    g_w32(ctx, G_CURRENT_NET_SESSION, self);                                   /* the current session */
    for (unsigned i = 0; i < sizeof globals / sizeof globals[0]; i++) {
        const u32 at = SMALL_DATA(globals[i].off);
        if (globals[i].size == 2) g_w16(ctx, at, globals[i].value);
        else g_w32(ctx, at, globals[i].value);
    }
    guest_call(ctx, K_Memset, K_SessionBase + 0x32DC, 0, 0x20);
    guest_call(ctx, K_Memset, K_SessionBase + 0x4088, 0, 0xC0);
    guest_call(ctx, K_Memset, K_SessionBase + 0x32FC, 0, 0xD50);
    const u32 channels = ((guest_call(ctx, K_IsModeFlag) == 0) ? 1u : 0u) + 0x42;      /* r28 */
    u32 proto = guest_call(ctx, PSO3_Heap_AllocFromViaThunk2, 0x10000u - 0x22C8u);
    if (proto != 0) {
        const u32 addr_a = guest_call(ctx, PSO3_Global_GetAddr469810);                 /* PSO3_Global_GetAddr469810 (r27) */
        const u32 addr_b = guest_call(ctx, PSO3_Global_GetAddr468b9c);                 /* PSO3_Global_GetAddr468b9c (r26) */
        const u32 hex = guest_call(ctx, PSO3_TAdEnterSerialAccessGC_ParseU32Hex_Thunk);
        proto = guest_call(ctx, PSO3_TProtocol_Ctor, proto, self, channels, g_u32(ctx, G_GAME_FONT_SINGLE_BYTE_OK), hex, addr_b, addr_a);
    }
    g_w32(ctx, G_NET_OBJECT, proto);
    for (unsigned i = 0; i < sizeof handlers / sizeof handlers[0]; i++)
        g_w32(ctx, proto + handlers[i].off, handlers[i].fn);
    ctx->gpr[3] = self;
}
