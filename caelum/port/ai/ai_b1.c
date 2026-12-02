/* ai_b1.c - readable ports of eight PSO Ep.III AI-planner / simulator helpers.
 * See port.h for the rules of a port. Every guest address constant here is file-local (K_...). */
#include "port.h"

/* ---- callees (guest addresses) ---- */
static const u32 K_ActionCtx_PrepareExec        = PSO3_ActionCtx_PrepareExec_801E50A4;
static const u32 K_ActionCtx_Copy               = PSO3_ActionCtx_Copy_801E23B4;
static const u32 K_Card_ComputeValidTargets     = PSO3_Card_ComputeValidTargets;
static const u32 K_CardRef_ToCardId             = PSO3_CardRef_ToCardId_801E9C00;
static const u32 K_Battle_GetCardRecordForPlayer = PSO3_Battle_GetCardRecordForPlayer_801E97F0;
static const u32 K_BattleSlotTable_Get          = PSO3_BattleSlotTable_Get_801E51F8;
static const u32 K_CardState_Copy               = PSO3_CardState_Copy;
static const u32 K_ActionCtx_SetupTargeting     = PSO3_ActionCtx_SetupTargeting;
static const u32 K_Plan_ComputeActionCost       = PSO3_Plan_ComputeActionCost;
static const u32 K_AI_ChooseBestTargetSide      = PSO3_AI_ChooseBestTargetSide;
static const u32 K_Battle_GetPlayerObj          = PSO3_Battle_GetPlayerObj_801EC080;
static const u32 K_Battle_GetPlayerTeam         = PSO3_Battle_GetPlayerTeam_801EF394;
static const u32 K_Object_GetByIndex5c          = PSO3_Object_GetByIndex5c_801EF3B0;
static const u32 K_CardTable_GetRecordById      = PSO3_CardTable_GetRecordById_Thunk_8022C7C0;
static const u32 K_CardRef_ToDeckCardId         = PSO3_CardRef_ToDeckCardId;
static const u32 K_rand                         = SDK_rand;
static const u32 K_memset                       = SDK_memset;
static const u32 K_CardHandle_GetPlayerIndex    = PSO3_CardHandle_GetPlayerIndex_80230910;
static const u32 K_Battle_IsPlayerSlotLive      = PSO3_Battle_IsPlayerSlotLive_ThunkC;
static const u32 K_BattleCtx_FindCardEntry      = PSO3_BattleCtx_FindCardEntry;
static const u32 K_Board_IsValidSquare          = PSO3_Board_IsValidSquare_Thunk;
static const u32 K_BattleEventRec_Copy          = PSO3_BattleEventRec_Copy;
static const u32 K_Record14_Copy                = PSO3_Record14_Copy;
static const u32 K_BattleEventRec_CopyB         = PSO3_BattleEventRec_CopyB;
static const u32 K_ActionRec_Copy               = PSO3_ActionRec_Copy_801ECE78;
static const u32 K_TCardRuler_Get24             = PSO3_TCardRuler_Get24;
static const u32 K_Object_Store78               = PSO3_Object_Store78;
static const u32 K_TCardDemo_CopyRecord         = PSO3_TCardDemo_CopyRecord;
static const u32 K_Struct18_CopyMixed           = PSO3_Struct18_CopyMixed;

/* the four per-player AI control blocks (array of four guest pointers, 0 = absent) */
static const u32 K_AiPlayerTable                = G_AI_PLAYER_TABLE;
/* the four live per-player battle-state objects the snapshot copies from (array of four pointers) */
static const u32 K_LivePlayerStateTable         = G_PLAYER_TABLE;
static const u32 K_LiveTCardDemoRecord          = G_LIVE_TCARD_DEMO_RECORD;
static const u32 K_LiveStruct18                 = G_GAME_TURN_SE_MODE;

/* constant-pool floats used by the combo-recipe chance roll */
#define CONST_ROLL_SCALE   (GUEST_R2 - 0x3EC8u)   /* f32 3.0517578125e-05 (1/32768): scales the rand() value */
#define CONST_CHANCE_SCALE (GUEST_R2 - 0x3EC4u)   /* f32 0.01: scales the recipe's chance (percent) */
/* score bonus for a side whose valid targets include a card of record type 0 or 1 */
#define TARGET_TYPE_BONUS  0x64

/* ---- PSO3_AI_ChooseBestTargetSide (0x801E2570, 104 instructions, 0x220 frame) ----
 *
 * For each of the four "sides" (0..3) the function stamps the side index into byte 3 of a copy of the
 * action context and asks PSO3_Card_ComputeValidTargets how many valid targets that side offers.
 * A side with targets gets that count as its score, raised to count + 0x64 when one of the targets
 * is a card whose record type byte (+0x44) is 0 or 1. The OR of the slot-table masks of all sides
 * that had targets is the "usable sides" mask.
 *
 * It then picks the best side among those in the mask: the first one with the highest score
 * (a later side wins a tie only when its mask equals `preferred`).
 *
 * Arguments: r3 = out u32* usable-sides mask, r4 = out u32* chosen side mask, r5 = action context
 * to copy, r6 = preferred side mask (signed int), r7 = argument handed to ComputeValidTargets.
 * Returns 1 (always); the outputs are written at the end. */
void port_AI_ChooseBestTargetSide(CPUState* ctx) {
    const u32 out_mask = ctx->gpr[3], out_best = ctx->gpr[4], src_ctx = ctx->gpr[5];
    const s32 preferred = (s32)ctx->gpr[6];
    const u32 targets_arg = ctx->gpr[7];
    enum { FRAME = 0x220, SCORES = 0xC, ACTION_CTX = 0x1C, SIDE_BYTE = 0x1F,
           VALID_REFS = 0x80, SCRATCH_A = 0x158, SCRATCH_B = 0xC8, COUNT_OUT = 8, SIDES = 4,
           REC_TYPE = 0x44 };
    const u32 sp = port_frame_enter(ctx, FRAME);
    u32 usable = 0;

    /* build a private copy of the caller's action context to stamp the side into */

    guest_call(ctx, K_ActionCtx_PrepareExec, sp + ACTION_CTX);
    guest_call(ctx, K_ActionCtx_Copy, sp + ACTION_CTX, src_ctx);
    /* (the original also scans 8 halfwords of the copy for the first -1 here; the result is never used) */

    /* score every side: number of valid targets, plus the bonus for type-0/1 target cards */
    for (u32 side = 0; side < SIDES; side++) {
        g_w8(ctx, sp + SIDE_BYTE, side);
        g_w32(ctx, sp + SCORES + side * 4, 0);
        s32 n = (s32)guest_call(ctx, K_Card_ComputeValidTargets, targets_arg, sp + ACTION_CTX,
                                sp + VALID_REFS, sp + SCRATCH_A, sp + SCRATCH_B, sp + COUNT_OUT);
        if (n == 0) continue;
        g_w32(ctx, sp + SCORES + side * 4, (u32)n);
        for (s32 k = 0; k < n; k++) {
            u32 ref = (u32)g_s16(ctx, sp + VALID_REFS + (u32)k * 2);
            u32 id = guest_call(ctx, K_CardRef_ToCardId, ref);
            u32 rec = guest_call(ctx, K_Battle_GetCardRecordForPlayer, id, (u32)-1);
            if (rec != 0) {
                s32 type = (s8)g_u8(ctx, rec + REC_TYPE);
                if (type == 0 || type == 1) g_w32(ctx, sp + SCORES + side * 4, (u32)n + TARGET_TYPE_BONUS);
            }
        }
        usable |= guest_call(ctx, K_BattleSlotTable_Get, side);
    }

    /* pick the best-scoring side among the usable ones */
    u32 best_mask = 0;
    s32 best_score = 0;
    for (u32 side = 0; side < SIDES; side++) {
        u32 mask = guest_call(ctx, K_BattleSlotTable_Get, side);
        if ((mask & usable) == 0) continue;
        s32 score = g_s32(ctx, sp + SCORES + side * 4);
        int take = best_mask == 0 || best_score < score ||
                   ((s32)mask == preferred && best_score <= score);
        if (take) { best_mask = mask; best_score = score; }
    }
    /* publish the results */
    g_w32(ctx, out_mask, usable);
    g_w32(ctx, out_best, best_mask);
    port_frame_leave(ctx, FRAME);
    ctx->gpr[3] = 1;
}

/* ---- PSO3_AI_CanAffordAction (0x801E310C, 55 instructions, 0x190 frame) ----
 *
 * Can the acting card pay for the action, and does some side have a valid target for it?
 * Builds a fresh action context, copies the card state `state` into a local, sets the acting
 * instance (halfword at +4 of the copy = halfword +8 of `actor`) and runs SetupTargeting. If the
 * setup succeeds the action's cost is PSO3_Plan_ComputeActionCost(plan, ctx, 1, 0), else 0x63
 * ("cannot"). The cost is optionally stored as a byte at *cost_out. The answer is 0 when
 * cost > budget or cost >= 0x63; otherwise ChooseBestTargetSide decides: 1 if its first output
 * (the usable-sides mask) is non-zero.
 *
 * Arguments: r3 = actor record, r4 = action argument for SetupTargeting, r7 = budget (signed),
 * and three stack arguments at caller_sp+0xC/+0x10/+0x14: cost_out (u8*, may be 0), card state
 * to copy, plan pointer. Returns 0/1. Original name: PSO3_AI_CanAffordAction. */
void port_AI_CanAffordAction(CPUState* ctx) {
    const u32 actor = ctx->gpr[3], action_arg = ctx->gpr[4];
    const s32 budget = (s32)ctx->gpr[7];
    const u32 cost_out = g_u32(ctx, ctx->gpr[1] + 0xC);
    const u32 state_src = g_u32(ctx, ctx->gpr[1] + 0x10);
    const u32 plan = g_u32(ctx, ctx->gpr[1] + 0x14);
    enum { FRAME = 0x190, MASK_OUT = 0xC, SIDE_OUT = 8, ACTION_CTX = 0x10, CARD_STATE = 0x74,
           CARD_STATE_ACTOR = 4, ACTOR_INSTANCE = 8, CANNOT = 0x63 };
    const u32 sp = port_frame_enter(ctx, FRAME);
    u32 result;

    guest_call(ctx, K_ActionCtx_PrepareExec, sp + ACTION_CTX);
    guest_call(ctx, K_CardState_Copy, sp + CARD_STATE, state_src);
    g_w16(ctx, sp + CARD_STATE + CARD_STATE_ACTOR, g_u16(ctx, actor + ACTOR_INSTANCE));
    s32 cost;
    if (guest_call(ctx, K_ActionCtx_SetupTargeting, sp + ACTION_CTX, sp + CARD_STATE, action_arg,
                   (u32)-1, (u32)-1) != 0)
        cost = (s32)guest_call(ctx, K_Plan_ComputeActionCost, plan, sp + ACTION_CTX, 1, 0);
    else
        cost = CANNOT;
    if (cost_out != 0) g_w8(ctx, cost_out, (u32)cost);
    if (cost > budget || cost >= CANNOT) {
        result = 0;
    } else {
        guest_call(ctx, K_AI_ChooseBestTargetSide, sp + MASK_OUT, sp + SIDE_OUT, sp + ACTION_CTX, 0, plan);
        result = g_u32(ctx, sp + MASK_OUT) != 0;
    }
    port_frame_leave(ctx, FRAME);
    ctx->gpr[3] = result;
}

/* ---- PSO3_AI_SetPlayerTarget (0x802552A0, 38 instructions, 0x20 frame) ----
 *
 * Records which player object an AI player is currently targeting.
 * Arguments: r3 = AI player index (0..3, else nothing happens), r4 = target player index (s16).
 * In the player's AI control block (K_AiPlayerTable[player]): +0x4C = target index (s16),
 * +0x50 = the target's team, +0x54 = the target object's field from GetByIndex5c; all three are
 * set to -1 when the target has no player object. No explicit result (r3 is whatever was last in it). */
void port_AI_SetPlayerTarget(CPUState* ctx) {
    enum { FRAME = 0x20, TARGET_INDEX = 0x4C, TARGET_TEAM = 0x50, TARGET_FIELD = 0x54 };
    const s32 player = (s32)ctx->gpr[3];
    const u32 target = ctx->gpr[4];
    if (player < 0 || player >= 4) return;
    u32 block = g_u32(ctx, K_AiPlayerTable + (u32)player * 4);
    ctx->gpr[3] = K_AiPlayerTable;                      /* the original's r3 here */
    if (block == 0) return;
    const u32 sp = port_frame_enter(ctx, FRAME);
    (void)sp;
    u32 obj = guest_call(ctx, K_Battle_GetPlayerObj, (u32)(s32)(int16_t)target);
    if (obj == 0) {
        g_w16(ctx, block + TARGET_INDEX, 0xFFFFu);
        g_w32(ctx, block + TARGET_TEAM, 0xFFFFFFFFu);
        g_w32(ctx, block + TARGET_FIELD, 0xFFFFFFFFu);
        ctx->gpr[3] = 0;
    } else {
        g_w16(ctx, block + TARGET_INDEX, target);
        u32 team = guest_call(ctx, K_Battle_GetPlayerTeam, obj, (u32)-1);
        g_w32(ctx, block + TARGET_TEAM, team);
        u32 field = guest_call(ctx, K_Object_GetByIndex5c, obj, (u32)-1);
        g_w32(ctx, block + TARGET_FIELD, field);
        ctx->gpr[3] = field;
    }
    port_frame_leave(ctx, FRAME);
}

/* ---- PSO3_AI_ComboRecipe_IsSatisfied (0x80256B84, 246 instructions, 0x80 frame) ----
 *
 * Does the player's board contain the cards a "combo recipe" asks for?
 * Recipe record (r7): +2 s16 id that must equal `recipe_id`, +4 s16 chance, +8 / +0xC / +0x10
 * pointers to three lists (each: s16 count, then that many s16 deck-card ids): A = cards needed
 * in slot list 1 (6 slots at player+0x10, stride 0x10), B = cards needed in slot list 2
 * (8 slots at player+0x70), C = the result card(s), first one is the "output" (checked against
 * the card table: type must be 5 iff mode == 2, i.e. assist vs. other).
 * Steps (any failure returns 0): C non-empty; output card record exists with the right type;
 * recipe_id matches; a rand() roll against the chance; then each id of A must be matched by a
 * distinct slot of list 1 (matching is by PSO3_CardRef_ToDeckCardId of the slot's halfword), each
 * id of B by a distinct slot of list 2; if the output's record type is 2 or 3 and `own_deck_id` is
 * not -1 it must equal that output id (the output id is then consumed); finally every remaining
 * id of C must be matched by a distinct slot of list 1.
 *
 * Arguments: r3 = battle context (player pointers at +0x2C + 4*index), r4 = player index (s16),
 * r5 = recipe id (full register compared with the s16 at recipe+2), r6 = card ref (-> deck id),
 * r7 = recipe, r8 = mode. Returns 1 if satisfied else 0. Calls rand() (draws one random number). */
void port_AI_ComboRecipe_IsSatisfied(CPUState* ctx) {
    enum { FRAME = 0x80, USED = 8, USED_BYTES = 0x20, REC_TYPE = 0x44, PLAYERS = 0x2C,
           LIST1 = 0x10, LIST1_SLOTS = 6, LIST2 = 0x70, LIST2_SLOTS = 8, SLOT_STRIDE = 0x10,
           RECIPE_ID = 2, RECIPE_CHANCE = 4, RECIPE_A = 8, RECIPE_B = 0xC, RECIPE_C = 0x10 };
    const u32 battle = ctx->gpr[3];
    const s32 player = (int16_t)ctx->gpr[4];
    const s32 recipe_id_arg = (s32)ctx->gpr[5];
    const u32 card_ref = ctx->gpr[6], recipe = ctx->gpr[7];
    const s32 mode = (s32)ctx->gpr[8];
    const u32 sp = port_frame_enter(ctx, FRAME);
    u32 result = 0;

    /* the three id lists: count + pointer to the first id (count 0 / pointer 0 when absent) */
    s32 count_a = 0, count_b = 0, count_c = 0;
    u32 ids_a = 0, ids_b = 0, ids_c = 0;
    u32 p;
    if ((p = g_u32(ctx, recipe + RECIPE_A)) != 0) { count_a = g_s16(ctx, p); ids_a = p + 2; }
    if ((p = g_u32(ctx, recipe + RECIPE_B)) != 0) { count_b = g_s16(ctx, p); ids_b = p + 2; }
    if ((p = g_u32(ctx, recipe + RECIPE_C)) != 0) { count_c = g_s16(ctx, p); ids_c = p + 2; }

    if (count_c == 0) goto out;
    {
        u32 rec = guest_call(ctx, K_CardTable_GetRecordById, (u32)g_s16(ctx, ids_c));
        if (rec == 0) goto out;
        u32 type = g_u8(ctx, rec + REC_TYPE);
        if (mode == 2 ? type != 5 : type == 5) goto out;
    }
    if (g_s16(ctx, recipe + RECIPE_ID) != recipe_id_arg) goto out;
    {
        /* chance roll: fails when rand * (1/32768) > chance * 0.01 (single precision, constants in r2's pool) */
        s32 roll = (s32)guest_call(ctx, K_rand);
        float lhs = g_f32(ctx, CONST_ROLL_SCALE) * (float)roll;
        float rhs = g_f32(ctx, CONST_CHANCE_SCALE) * (float)g_s16(ctx, recipe + RECIPE_CHANCE);
        if (lhs > rhs) goto out;
    }
    s32 own_deck_id = (s32)guest_call(ctx, K_CardRef_ToDeckCardId, card_ref);
    const u32 pl_off = (u32)player * 4 + PLAYERS;

    /* Match `count` ids against `slots` slots (stride 0x10, starting at the player block + first_off);
     * every id needs a distinct slot. Returns how many ids found a slot (stops at the first miss). */
#define MATCH_LIST(matched, ids, count, first_off, slots)                                           \
    do {                                                                                            \
        guest_call(ctx, K_memset, sp + USED, 0, USED_BYTES);                                        \
        (matched) = 0;                                                                              \
        for (s32 i = 0; i < (count); i++) {                                                         \
            u32 slot = g_u32(ctx, battle + pl_off) + (first_off);                                   \
            s32 want = g_s16(ctx, (ids) + (u32)i * 2);                                              \
            int found = 0;                                                                          \
            for (u32 j = 0; j < (slots); j++, slot += SLOT_STRIDE) {                                \
                s32 d = (int16_t)guest_call(ctx, K_CardRef_ToDeckCardId, (u32)g_s16(ctx, slot));    \
                if (d != -1 && g_u32(ctx, sp + USED + j * 4) == 0 && d == want) {                   \
                    g_w32(ctx, sp + USED + j * 4, 1);                                               \
                    found = 1;                                                                      \
                    (matched)++;                                                                    \
                    break;                                                                          \
                }                                                                                   \
            }                                                                                       \
            if (!found) break;                                                                      \
        }                                                                                           \
    } while (0)

    s32 matched;
    MATCH_LIST(matched, ids_a, count_a, LIST1, LIST1_SLOTS);
    if (count_a > 0 && matched != count_a) goto out;

    MATCH_LIST(matched, ids_b, count_b, LIST2, LIST2_SLOTS);
    if (count_b > 0 && matched != count_b) goto out;

    {
        u32 rec = guest_call(ctx, K_CardTable_GetRecordById, (u32)g_s16(ctx, ids_c));
        s32 type = (s8)g_u8(ctx, rec + REC_TYPE);
        if (type == 2 || type == 3) {
            s32 own = (int16_t)own_deck_id;
            if (own != -1 && own != g_s16(ctx, ids_c)) goto out;
            ids_c += 2;
            count_c -= 1;
        }
    }
    MATCH_LIST(matched, ids_c, count_c, LIST1, LIST1_SLOTS);
    result = matched == count_c;
#undef MATCH_LIST
out:
    port_frame_leave(ctx, FRAME);
    ctx->gpr[3] = result;
}

/* ---- PSO3_AI_Sim_GetCardGridPos (0x80257280, 53 instructions, 0x20 frame) ----
 *
 * Finds the board square of a card in the AI simulation.
 * Arguments: r3 = sim/battle context, r4 = card handle, r5 = out s32* x, r6 = out s32* y
 * (both set to -1 first). The card's player index comes from the handle; if the player slot is
 * not "live" (-1 -> return 0) the position record is the player's own entry at ctx+0x2C+4*index
 * (state 0) or else FindCardEntry(ctx, handle). x and y are the signed bytes at record+8 / +9.
 * Returns 1 when that square is valid on the board, else 0. */
void port_AI_Sim_GetCardGridPos(CPUState* ctx) {
    enum { FRAME = 0x20, PLAYERS = 0x2C, POS_X = 8, POS_Y = 9 };
    const u32 sim = ctx->gpr[3], handle = ctx->gpr[4], out_x = ctx->gpr[5], out_y = ctx->gpr[6];
    port_frame_enter(ctx, FRAME);
    u32 result = 0;
    g_w32(ctx, out_x, 0xFFFFFFFFu);
    g_w32(ctx, out_y, 0xFFFFFFFFu);
    u32 player = guest_call(ctx, K_CardHandle_GetPlayerIndex, handle);
    s32 live = (s32)guest_call(ctx, K_Battle_IsPlayerSlotLive, sim, player);
    if (live != -1) {
        u32 entry;
        if (live == 0) entry = g_u32(ctx, sim + (u32)((s32)(int16_t)player * 4) + PLAYERS);
        else entry = guest_call(ctx, K_BattleCtx_FindCardEntry, sim, handle);
        g_w32(ctx, out_x, (u32)g_s8(ctx, entry + POS_X));
        g_w32(ctx, out_y, (u32)g_s8(ctx, entry + POS_Y));
        u32 x = g_u32(ctx, out_x), y = g_u32(ctx, out_y);
        result = guest_call(ctx, K_Board_IsValidSquare, sim, x, y) != 0;
    }
    port_frame_leave(ctx, FRAME);
    ctx->gpr[3] = result;
}

/* ---- PSO3_AI_Sim_SnapshotBattleState (0x80257BF4, 75 instructions, 0x30 frame) ----
 *
 * Copies the live battle state into the AI simulator's snapshot `snap` (r3).
 * For each of the four players whose live state pointer (K_LivePlayerStateTable[i]) is non-null,
 * and with dst = snapshot's per-player pointers at snap + 4*i (+0x94 event record, +0xA4 sixteen
 * 0x10-byte records, +0xB4 second event record, +0xC4 nine 0x100-byte card states, +0xD4 nine
 * 0x74-byte action records):
 *   event record  <- live+0x38;  16 x Record14 <- live+0x8C (stride 0x10);  record B <- live+0x18C;
 *   9 x { CardState <- live+0x1E4 + k*0x100,  ActionRec <- live+0xAE4 + k*0x74 };
 *   then Object_Store78(snap, i, TCardRuler_Get24(live)).
 * Finally snap+0xE4 <- the live TCardDemo record and snap+0xE8 <- the live Struct18 (mixed copy). */
void port_AI_Sim_SnapshotBattleState(CPUState* ctx) {
    enum { FRAME = 0x30, DST_EVENT = 0x94, DST_REC14 = 0xA4, DST_EVENT_B = 0xB4, DST_CARDSTATE = 0xC4,
           DST_ACTION = 0xD4, DST_DEMO = 0xE4, DST_STRUCT18 = 0xE8,
           SRC_EVENT = 0x38, SRC_REC14 = 0x8C, SRC_EVENT_B = 0x18C, SRC_CARDSTATE = 0x1E4,
           SRC_ACTION = 0xAE4, CARDSTATE_STRIDE = 0x100, ACTION_STRIDE = 0x74 };
    const u32 snap = ctx->gpr[3];
    port_frame_enter(ctx, FRAME);
    for (u32 i = 0; i < 4; i++) {
        u32 live = g_u32(ctx, K_LivePlayerStateTable + i * 4);
        if (live == 0) continue;
        const u32 dst = snap + i * 4;
        guest_call(ctx, K_BattleEventRec_Copy, g_u32(ctx, dst + DST_EVENT), live + SRC_EVENT);
        for (u32 k = 0; k < 0x10; k++) {
            live = g_u32(ctx, K_LivePlayerStateTable + i * 4);
            guest_call(ctx, K_Record14_Copy, g_u32(ctx, dst + DST_REC14) + k * 0x10,
                       live + SRC_REC14 + k * 0x10);
        }
        live = g_u32(ctx, K_LivePlayerStateTable + i * 4);
        guest_call(ctx, K_BattleEventRec_CopyB, g_u32(ctx, dst + DST_EVENT_B), live + SRC_EVENT_B);
        for (u32 k = 0; k < 9; k++) {
            live = g_u32(ctx, K_LivePlayerStateTable + i * 4);
            guest_call(ctx, K_CardState_Copy, g_u32(ctx, dst + DST_CARDSTATE) + k * CARDSTATE_STRIDE,
                       live + SRC_CARDSTATE + k * CARDSTATE_STRIDE);
            live = g_u32(ctx, K_LivePlayerStateTable + i * 4);
            guest_call(ctx, K_ActionRec_Copy, g_u32(ctx, dst + DST_ACTION) + k * ACTION_STRIDE,
                       live + SRC_ACTION + k * ACTION_STRIDE);
        }
        live = g_u32(ctx, K_LivePlayerStateTable + i * 4);
        u32 ruler = guest_call(ctx, K_TCardRuler_Get24, live);
        guest_call(ctx, K_Object_Store78, snap, (u32)(s32)(int16_t)i, ruler);
    }
    guest_call(ctx, K_TCardDemo_CopyRecord, g_u32(ctx, snap + DST_DEMO), K_LiveTCardDemoRecord);
    guest_call(ctx, K_Struct18_CopyMixed, g_u32(ctx, snap + DST_STRUCT18), K_LiveStruct18);
    port_frame_leave(ctx, FRAME);
}

/* ---- PSO3_AI_Sim_ResetPlayers (0x80257F8C, 52 instructions, leaf) ----
 *
 * Between simulated moves: (1) clears every square flag of the board grid except bits 0x61
 * (grid at *(sim+0x14): s16 width at +4, s16 height at +6, flag bytes from +8, row stride 0x10);
 * (2) for each of the 4 players (block *(sim+0x10) + p*0x175C): zeroes the first word of each of
 * the `*(block+0x1738)` entries of 0x24 bytes at block+0x1248, then zeroes word +0x3C of the
 * sixteen 0x4C-byte entries at block+0 (i.e. block+k*0x4C+0x3C). Argument r3 = sim. No result. */
void port_AI_Sim_ResetPlayers(CPUState* ctx) {
    enum { GRID = 0x14, PLAYERS = 0x10, GRID_W = 4, GRID_H = 6, GRID_FLAGS = 8, ROW_STRIDE = 0x10,
           KEEP_MASK = 0x61, PLAYER_STRIDE = 0x175C, LIST_BASE = 0x1248, LIST_STRIDE = 0x24,
           LIST_COUNT = 0x1738, TABLE_STRIDE = 0x4C, TABLE_FIELD = 0x3C };
    const u32 sim = ctx->gpr[3];
    const s32 width = g_s16(ctx, g_u32(ctx, sim + GRID) + GRID_W);
    const s32 height = g_s16(ctx, g_u32(ctx, sim + GRID) + GRID_H);
    for (s32 y = 0; y < height; y++) {
        for (s32 x = 0; x < width; x++) {
            u32 cell = g_u32(ctx, sim + GRID) + (u32)x + GRID_FLAGS + (u32)y * ROW_STRIDE;
            g_w8(ctx, cell, g_u8(ctx, cell) & KEEP_MASK);
        }
    }
    for (u32 p = 0; p < 4; p++) {
        const u32 off = p * PLAYER_STRIDE;
        for (s32 i = 0; i < g_s32(ctx, g_u32(ctx, sim + PLAYERS) + off + LIST_COUNT); i++)
            g_w32(ctx, g_u32(ctx, sim + PLAYERS) + off + LIST_BASE + (u32)i * LIST_STRIDE, 0);
        for (u32 k = 0; k < 0x10; k++)
            g_w32(ctx, g_u32(ctx, sim + PLAYERS) + k * TABLE_STRIDE + off + TABLE_FIELD, 0);
    }
}

/* ---- PSO3_AI_CopyPlayerBlock (0x802580B8, 92 instructions, leaf) ----
 *
 * Copies one simulated player's whole state block (0x175C bytes, a straight word-by-word copy)
 * from src (r4) to dst (r3). The original unrolls it in segments (0x00-0x2F, 0x30-0x4EC,
 * 0x4F0-0xDEC, 0xDF0-0x11FC, 0x1200-0x1220, 0x1224-0x1734, 0x1738-0x1758). No result. */
void port_AI_CopyPlayerBlock(CPUState* ctx) {
    enum { BLOCK_SIZE = 0x175C };
    const u32 dst = ctx->gpr[3], src = ctx->gpr[4];
    for (u32 off = 0; off < BLOCK_SIZE; off += 4)
        g_w32(ctx, dst + off, g_u32(ctx, src + off));
}
