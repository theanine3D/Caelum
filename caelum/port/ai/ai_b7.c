/* ai_b7.c - readable ports of three Arkz-side AI planner functions of Phantasy Star Online
 * Episode III (see port.h for the rules of a port).
 *
 *   0x8025D89C  PSO3_AI_PlanApproachArkz   port_AI_PlanApproachArkz
 *   0x8025DC30  PSO3_AI_ScoreMove          port_AI_ScoreMove
 *   0x8025E138  PSO3_AI_PlanAttackArkz     port_AI_PlanAttackArkz
 *
 * Vocabulary: "ai" is the COM planner context (the object the plan state machine runs on),
 * "sim" is the simulated board it points at (ai + 0xC00), a "plan step" is the 0xB4-byte record
 * the planner hands back (pso_ep3_ai_scorers.md section 7), a "card" is one entry of the sim
 * board's own-card table (0x19/0x1A = x/y, 0x08 = instance id, 0x24 = state flags).
 */
#include "port.h"

/* ---- callees (game addresses; file-local on purpose, other drafts define the same names) ---- */
static const u32 K_GridDistance          = PSO3_AI_GridDistance; /* (x1, y1, x2, y2) -> Manhattan distance */
static const u32 K_CostMap_ThresholdToRegion = PSO3_CostMap_ThresholdToRegion; /* (costMap, region, limit, mode) */
static const u32 K_CostMap_Set           = PSO3_CostMap_Set; /* (costMap, x, y, value) */
static const u32 K_CostMap_Get           = PSO3_CostMap_Get; /* (costMap, x, y) -> cost */
static const u32 K_BuildMoveCostMap      = PSO3_BuildMoveCostMap; /* (costMap, d8, cardId) */
static const u32 K_EvaluateMoveWrapper   = PSO3_AI_Sim_EvaluateMoveWrapper; /* (costMap, x, y, limit, blockRegion, sim, mode) */
static const u32 K_CostMap_Init          = PSO3_CostMap_Init; /* (costMap, fill) */
static const u32 K_GridRegion_DrawLine   = PSO3_GridRegion_DrawLine; /* (region, x1, y1, x2, y2) */
static const u32 K_GridRegion_TestBit    = PSO3_GridRegion_TestBit; /* (region, x, y) -> bit */
static const u32 K_GridRegion_ClearBit   = PSO3_GridRegion_ClearBit; /* (region, x, y) */
static const u32 K_GridRegion_SetBit     = PSO3_GridRegion_SetBit; /* (region, x, y) */
static const u32 K_GridRegion_Clear      = PSO3_GridRegion_Clear; /* (region) */
static const u32 K_GridRegion_Init       = PSO3_GridRegion_Init; /* (region, fill) */
static const u32 K_ResolveWarpTile       = PSO3_AI_Sim_ResolveWarpTile; /* (sim, &(x,y) s16 pair, flag) */
static const u32 K_BuildLineSegments     = PSO3_AI_BuildLineSegments; /* (sim) */
static const u32 K_Obj_GetD8             = PSO3_Obj_GetD8; /* (sim) -> the battle object ("d8") */
static const u32 K_EnumerateCandidateTargets = PSO3_AI_EnumerateCandidateTargets; /* (sim, out, x, y, param, seeds, nseeds) -> n */
static const u32 K_ScanSimEntries        = PSO3_AI_ScanSimEntries; /* (out, handle) -> nonzero when listed */
static const u32 K_Sim_GetCardGridPos    = PSO3_AI_Sim_GetCardGridPos_Thunk; /* (sim, cardId, &x, &y) */
static const u32 K_GetEffectiveMoveRange = PSO3_AI_GetEffectiveMoveRange; /* (sim, card) -> move range */
static const u32 K_Sim_PlayerIsTeamZero  = PSO3_AI_Sim_PlayerIsTeamZero; /* (sim, player) */
static const u32 K_Sim_GetCardSlot       = PSO3_AI_Sim_GetCardSlot; /* (sim, player, index) -> card */
static const u32 K_Sim_GetPlayerField28  = PSO3_AI_Sim_GetPlayerField28; /* (sim, player) -> self/target selector */
static const u32 K_AI_CheckAnyFlag       = PSO3_AI_CheckAnyFlag; /* (ai) -> nonzero */
static const u32 K_AI_PlanGuardArkz      = PSO3_AI_PlanGuardArkz; /* (ai, step, target) */
static const u32 K_StructRows_Copy8      = PSO3_StructRows_Copy8; /* (dst, src) */
static const u32 K_AI_EnumerateAttackCombos = PSO3_AI_EnumerateAttackCombos;
static const u32 K_AI_PlanApproachArkz   = PSO3_AI_PlanApproachArkz;
static const u32 K_AI_ScoreMove_Addr     = PSO3_AI_ScoreMove;
static const u32 K_AiPlan_EnumerateActionCombos_Thunk = PSO3_AiPlan_EnumerateActionCombos_Thunk;
static const u32 K_AI_GetWeight          = PSO3_AI_GetWeight; /* (ai + 0x2DC, weightId) -> value */
static const u32 K_PlanCtx_PrepareExec   = PSO3_ActionCtx_PrepareExec_801E50A4; /* (actionCtx) */
static const u32 K_Object_Get194         = PSO3_Object_Get194;
static const u32 K_TeamMask_ToIndex      = PSO3_TeamMask_ToIndex;
static const u32 K_BattleSlotTable_Get   = PSO3_BattleSlotTable_Get_801E51F8;
static const u32 K_CardHandle_GetPlayerIndex = PSO3_CardHandle_GetPlayerIndex_b;
static const u32 K_Obj_Get61A0           = PSO3_Obj_Get61A0_80158288;
static const u32 K_BattleCtx_GetSlotOwner140 = PSO3_BattleCtx_GetSlotOwner140;
static const u32 K_ActionList_FindActive = PSO3_ActionList_FindActive_Thunk2;
static const u32 K_Card_GetRange         = PSO3_Card_GetRange;
static const u32 K_AbilityCtx_GetRecordById_Thunk3 = PSO3_AbilityCtx_GetRecordById_Thunk3;
static const u32 K_TeamSlots_FindIndexById = PSO3_TeamSlots_FindIndexById;
static const u32 K_Plan_ComputeActionCost = PSO3_Plan_ComputeActionCost;
static const u32 K_AbilityCtx_GetRecordById = PSO3_AbilityCtx_GetRecordById;
static const u32 K_Card_CanAct           = PSO3_Card_CanAct;
static const u32 K_Record_CheckMismatch  = PSO3_Record_CheckMismatch;
static const u32 K_Battle_GetPlayerMoveCap = PSO3_Battle_GetPlayerMoveCap;
static const u32 K_Card_CanMove          = PSO3_Card_CanMove_80273CE8;
static const u32 K_Card_HasPassThroughEffect = PSO3_Card_HasPassThroughEffect_80278B78;
static const u32 K_Card_HasEnterOccupiedAbility = PSO3_Card_HasEnterOccupiedAbility;
static const u32 K_memmove               = SDK_memmove;
static const u32 K_sprintf               = SDK_sprintf;
static const u32 K_rand                  = SDK_rand;
static const u32 K_OSReport              = SDK_OSReport;

/* guest data the originals point at */
static const u32 K_StrDebugA     = G_STR_DEBUG_A; /* "A " - the OSReport string of PlanAttackArkz */
static const u32 K_StrApproach   = G_STR_APPROACH; /* "approch" (sic) - label of an approach step */
static const u32 K_StrAttack     = G_STR_ATTACK; /* "attack" - label of an attack-move step */
static const u32 K_FloatGateScale = G_FLOAT_GATE_SCALE; /* f32 0.01 (r2 - 0x3EA8): weight -> percent */
static const u32 K_FloatRandScale = G_FLOAT_RAND_SCALE; /* f32 1/32768 (r2 - 0x3EAC): rand() -> [0,1) */

/* ---- AI context (ai) fields ---- */
enum {
    AI_SIM            = 0xC00,  /* ptr: the simulated board ("sim") */
    AI_PLAYER         = 0x1C,   /* s16: the controlled player's index */
    AI_OWN_CARD_COUNT = 0x50,   /* s32: number of own cards (the attack scan walks them last to first) */
    AI_FLAG_2C        = 0x2C,   /* s32: when > 3 the attacker does not move */
    AI_WEIGHTS        = 0x2DC,  /* the weight table GetWeight reads (pass ai + this) */
    AI_CARDS_PTRS     = 0x70,   /* ptr[]: the own cards list the approach pre-pick walks (ai[0x94] entries) */
    AI_CARD_LIST_N    = 0x94,   /* s32: entries of that list */
    /* the attack planner's best-choice scratch block (ai + 0x738 ...) */
    AI_BEST           = 0x738,  /* u32: a best choice exists */
    AI_BEST_X         = 0x73C,  /* u8 */
    AI_BEST_Y         = 0x73D,  /* u8 */
    AI_BEST_SLOT      = 0x73E,  /* u8: battle slot-table entry of the team index */
    AI_BEST_SCORE     = 0x740,  /* s32 */
    AI_BEST_MOVE_COST = 0x744,  /* s32 */
    AI_BEST_ACT_COST  = 0x748,  /* s32 */
    AI_BEST_TOTAL     = 0x74C,  /* s32: move cost + action cost (the tie-break) */
    AI_BEST_CARD      = 0x750,  /* ptr: the acting card */
    AI_BEST_COMBO     = 0x754,  /* ptr[]: the combo's card handles */
    AI_BEST_COMBO_N   = 0x76C,  /* s32 */
    AI_BEST_TARGETS   = 0x770,  /* s16[]: target ids */
    AI_BEST_TARGETS_N = 0x7B8,  /* s32 */
    AI_CARD_CURSOR    = 0x7BC   /* s32: how many own cards the attack scan has finished */
};

/* ---- plan-step record (0xB4 bytes) fields ---- */
enum {
    STEP_ACTION_TYPE = 0x00,    /* u32: 3 = move, 4 = attack in place */
    STEP_CHOOSER     = 0x04,    /* u32: the chooser parameter (target[4]; 0/1 raise the second gate) */
    STEP_OWNER       = 0x08,    /* u32 */
    STEP_SRC_FIELD   = 0x0C,    /* u32: card[+1] */
    STEP_SRC_ID      = 0x10,    /* u16: card instance id */
    STEP_COMBO_IDS   = 0x16,    /* s16[]: the combo cards' instance ids */
    STEP_TARGET_IDS  = 0x26,    /* s16[]: the target ids */
    STEP_SLOT        = 0x70,    /* u32 */
    STEP_X           = 0x74,    /* u32 */
    STEP_Y           = 0x78,    /* u32 */
    STEP_IN_PLACE    = 0x7C,    /* u32: 1 for an attack in place */
    STEP_COST        = 0x84,    /* u32 */
    STEP_OWNER16     = 0x88,    /* u16 */
    STEP_TARGET_ID   = 0x8A,    /* u16 */
    STEP_KIND        = 0x8C,    /* u32: 2 = attack-move, 3 = approach / attack in place */
    STEP_LABEL       = 0x94     /* char[] */
};

/* ---- card record fields ---- */
enum {
    CARD_FLD1   = 0x01,         /* s8 */
    CARD_ID     = 0x08,         /* s16: instance id */
    CARD_X      = 0x19,         /* s8 */
    CARD_Y      = 0x1A,         /* s8 */
    CARD_FLAGS  = 0x24          /* u32 */
};

/* ---- combo record (0x4C bytes) fields ---- */
enum {
    COMBO_CARDS    = 0x00,      /* ptr[6] */
    COMBO_SUM_STAT = 0x30,      /* s32 */
    COMBO_N        = 0x34,      /* s32 */
    COMBO_COST     = 0x38,      /* s32: action cost */
    COMBO_TAG      = 0x48,      /* s32 */
    COMBO_SIZE     = 0x4C
};

/* ---- the candidate-target buffer EnumerateCandidateTargets fills (4 entries of 0x50, count at +0x140) ---- */
enum {
    TGT_ENTRY_SIZE  = 0x50,
    TGT_ENTRY_IDS   = 0x00,     /* s16[]: target ids of that team index */
    TGT_ENTRY_N     = 0x48,     /* s32 */
    TGT_ENTRY_CAP   = 0x4C,     /* s32: the cap when nonzero, else TGT_ENTRY_N */
    TGT_COUNT       = 0x140     /* s32: entries in use */
};

/* sim/board fields */
enum {
    SIM_BOARD_PTR  = 0x14,      /* sim[+0x14] -> board (s16 width at +4, s16 height at +6) */
    BOARD_WIDTH    = 0x4,       /* board: s16 width */
    BOARD_HEIGHT   = 0x6,       /* board: s16 height */
    AIACT_ACTOR    = 0x4,       /* action context: s16 actor card handle */
    SIM_BLOCK_REG  = 0x98       /* sim + 0x98: the blocked-squares region rows */
};

/* ---- extra names: planner weight ids (GetWeight), card flags, sim/player record layout ---- */
enum {
    WGT_DIST2_OWN    = 0x4A,    /* weight: target at distance 2, own side */
    WGT_DIST3_OWN    = 0x4B,    /* weight: target at distance 3+, own side */
    WGT_DIST2_ENEMY  = 0x52,    /* weight: target at distance 2, enemy side */
    WGT_DIST3_ENEMY  = 0x53,    /* weight: target at distance 3+, enemy side */
    WGT_GATE1        = 0x55,    /* weight (percent): gate 1 of the combo-count roll */
    WGT_GATE2        = 0x56,    /* weight (percent): gate 2 of the combo-count roll */
    WGT_GATE2_EXTRA  = 0x58,    /* weight added to gate 2 when the chooser is 0 or 1 */
    WGT_ACTOR_BONUS  = 0x59     /* weight: bonus for an actor in the team table (also the approach pre-pick gate) */
};
enum {
    CARD_FLAG_NO_MOVE = 0x80,   /* card flags: the card may not move */
    CARD_FLAG_NO_ACT  = 0x100   /* card flags: the card cannot act */
};
enum {
    SIM_PLAYER_RECS   = 0x10,   /* sim[+0x10] -> array of player records */
    PLAYER_REC_SIZE   = 0x175C, /* bytes per player record */
    PLAYER_CARDS      = 0x7C,   /* player record: 6 card slots start here */
    PLAYER_CARD_SIZE  = 0x4C,   /* bytes per card slot */
    ABILITY_KIND      = 0xE6,   /* ability record: kind byte of slot 0 */
    ABILITY_STRIDE    = 0x20,   /* ability record: bytes per ability slot (3 slots) */
    ABILITY_KIND_T    = 0x74    /* 't' */
};
#define PATH_COST_MAX 0x7F      /* "unreachable" / search limit of the cost maps and distances */

#define SIM(ctx, ai) g_u32((ctx), (ai) + AI_SIM)
#define WEIGHT(ctx, ai, id) ((s32)guest_call((ctx), K_AI_GetWeight, (ai) + AI_WEIGHTS, (id)))
#define S8(v) ((u32)(s32)(int8_t)(v))

/* PSO3_AI_PlanApproachArkz (0x8025D89C, 229 instructions).
 * The Arkz "move toward the target" planner. First it picks which own card should go: of the
 * cards in the list (ai[0x70 + i*4], ai[0x94] entries, scanned last to first) the one nearest by
 * grid distance to the target's square; a card with card[1] == 0 only competes while nothing was
 * picked yet and when the weight 0x59 roll is >= 0. Then it floods the picked card's reach, finds
 * among the squares it can step on (inside its move range) the one with the lowest cost to the
 * target (tie: lowest own move cost), and when that square differs from where the card already
 * stands writes a move step (action type 3, kind 3, label "approch"). Afterwards, when
 * CheckAnyFlag is set, it lets PlanGuardArkz try to overwrite the step with a guard.
 * Arguments: r3 = ai, r4 = plan step to fill, r5 = target record (s16 id at +0).
 * Returns nothing (r3 is left unspecified). */
static void plan_approach_arkz(CPUState* ctx, u32 sp, u32 ai, u32 step, u32 target) {
    /* the original compares against r31 before it ever assigns it: with no earlier winner the
     * "equal cost" test reads the caller's r31 (callee-saved, so it is still in the register) */
    s32 best_own_cost = (s32)ctx->gpr[31];
    const u32 p_tx = sp + 0xC, p_ty = sp + 8;            /* the target's square */
    const u32 cost_own = sp + 0x1D0, cost_target = sp + 0xD0;
    const u32 reach = sp + 0x50;      /* squares the card can step to (within its move range) */
    const u32 blocked = sp + 0x90, flood = sp + 0x10;

    if (g_s32(ctx, ai + AI_CARD_LIST_N) <= 0) return;
    guest_call(ctx, K_Sim_GetCardGridPos, SIM(ctx, ai), (u32)g_s16(ctx, target), p_tx, p_ty);

    /* pick the nearest own card */
    u32 card = 0;
    s32 best_dist = PATH_COST_MAX;
    for (s32 i = g_s32(ctx, ai + AI_CARD_LIST_N) - 1; i >= 0; i--) {
        const u32 c = g_u32(ctx, ai + AI_CARDS_PTRS + (u32)i * 4);
        if (g_s8(ctx, c + CARD_FLD1) == 0) {
            if (card != 0) continue;
            if ((s32)guest_call(ctx, K_AI_GetWeight, ai + AI_WEIGHTS, WGT_ACTOR_BONUS) < 0) continue;
        }
        const s32 d = (s32)guest_call(ctx, K_GridDistance, S8(g_u8(ctx, c + CARD_X)), S8(g_u8(ctx, c + CARD_Y)),
                                      g_u32(ctx, p_tx), g_u32(ctx, p_ty));
        if (best_dist > d) { best_dist = d; card = c; }
    }
    if (card == 0) return;

    /* region the card can reach in its move range, as a cost map of its own movement */
    const u32 range = guest_call(ctx, K_GetEffectiveMoveRange, SIM(ctx, ai), card);
    guest_call(ctx, K_Sim_PlayerIsTeamZero, SIM(ctx, ai), (u32)g_s16(ctx, ai + AI_PLAYER));
    guest_call(ctx, K_CostMap_Init, cost_own, 0);
    guest_call(ctx, K_GridRegion_Init, blocked, 0);
    guest_call(ctx, K_GridRegion_Init, reach, 0);
    guest_call(ctx, K_StructRows_Copy8, blocked, SIM(ctx, ai) + SIM_BLOCK_REG);
    guest_call(ctx, K_GridRegion_ClearBit, blocked, S8(g_u8(ctx, card + CARD_X)), S8(g_u8(ctx, card + CARD_Y)));
    u32 d8 = guest_call(ctx, K_Obj_GetD8, SIM(ctx, ai));
    guest_call(ctx, K_BuildMoveCostMap, cost_own, d8, (u32)g_s16(ctx, card + CARD_ID));
    guest_call(ctx, K_CostMap_ThresholdToRegion, cost_own, reach, range, 1);

    /* cost from the target's square to every square, passing through what the card may pass */
    guest_call(ctx, K_CostMap_Init, cost_target, 0);
    guest_call(ctx, K_GridRegion_Init, flood, 0);
    d8 = guest_call(ctx, K_Obj_GetD8, SIM(ctx, ai));
    u32 mode;
    if (guest_call(ctx, K_Card_HasPassThroughEffect, d8, (u32)g_s16(ctx, card + CARD_ID))) mode = 1;
    else if (guest_call(ctx, K_Card_HasEnterOccupiedAbility, d8, (u32)g_s16(ctx, card + CARD_ID))) mode = 2;
    else mode = 0;
    guest_call(ctx, K_EvaluateMoveWrapper, cost_target, g_u32(ctx, p_tx), g_u32(ctx, p_ty), PATH_COST_MAX, blocked,
               SIM(ctx, ai), mode);
    guest_call(ctx, K_CostMap_ThresholdToRegion, cost_target, flood, PATH_COST_MAX, 0);
    if (guest_call(ctx, K_GridRegion_TestBit, flood, S8(g_u8(ctx, card + CARD_X)), S8(g_u8(ctx, card + CARD_Y))))
        guest_call(ctx, K_EvaluateMoveWrapper, cost_target, g_u32(ctx, p_tx), g_u32(ctx, p_ty), PATH_COST_MAX, blocked,
                   SIM(ctx, ai), 3);

    /* the reachable square nearest the target (rows top to bottom, columns left to right) */
    const u32 board = g_u32(ctx, SIM(ctx, ai) + SIM_BOARD_PTR);
    const s32 width = g_s16(ctx, board + BOARD_WIDTH), height = g_s16(ctx, board + BOARD_HEIGHT);
    bool found = false;
    s32 best_cost = PATH_COST_MAX, best_x = 0, best_y = 0;
    for (s32 y = 0; y < height; y++) {
        for (s32 x = 0; x < width; x++) {
            if (!guest_call(ctx, K_GridRegion_TestBit, reach, (u32)x, (u32)y)) continue;
            const s32 c_target = (s32)guest_call(ctx, K_CostMap_Get, cost_target, (u32)x, (u32)y);
            const s32 c_own = (s32)guest_call(ctx, K_CostMap_Get, cost_own, (u32)x, (u32)y);
            if (best_cost < c_target) continue;
            if (best_cost == c_target && best_own_cost < c_own) continue;
            best_cost = c_target;
            best_own_cost = c_own;
            best_x = x; best_y = y;
            found = true;
        }
    }

    const bool moves = !(g_s8(ctx, card + CARD_X) == best_x && g_s8(ctx, card + CARD_Y) == best_y);
    if (found && moves) {
        g_w32(ctx, step + STEP_ACTION_TYPE, 3);
        g_w32(ctx, step + STEP_COST, (u32)best_own_cost);
        g_w16(ctx, step + STEP_OWNER16, (u32)g_s16(ctx, ai + AI_PLAYER));
        g_w16(ctx, step + STEP_TARGET_ID, (u32)g_s16(ctx, target));
        g_w32(ctx, step + STEP_KIND, 3);
        guest_call(ctx, K_sprintf, step + STEP_LABEL, K_StrApproach);
        g_w32(ctx, step + STEP_OWNER, (u32)g_s16(ctx, ai + AI_PLAYER));
        g_w16(ctx, step + STEP_SRC_ID, (u32)g_s16(ctx, card + CARD_ID));
        g_w32(ctx, step + STEP_SRC_FIELD, (u32)g_s8(ctx, card + CARD_FLD1));
        g_w32(ctx, step + STEP_X, (u32)best_x);
        g_w32(ctx, step + STEP_Y, (u32)best_y);
    }
    if (guest_call(ctx, K_AI_CheckAnyFlag, ai))
        guest_call(ctx, K_AI_PlanGuardArkz, ai, step, target);
}

/* port_AI_PlanApproachArkz: PSO3_AI_PlanApproachArkz, see plan_approach_arkz above (frame 0x310). */
void port_AI_PlanApproachArkz(CPUState* ctx) {
    const u32 ai = ctx->gpr[3], step = ctx->gpr[4], target = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x310);
    plan_approach_arkz(ctx, sp, ai, step, target);
    port_frame_leave(ctx, 0x310);
}

/* PSO3_AI_ScoreMove (0x8025DC30, 322 instructions) - the Arkz attack scan's scorer.
 * Scores letting `actor` act from square (x, y): the number of targets it would hit times the
 * actor's range (or the combo's summed stat), +10 when the own SC's line to the actor crosses the
 * square, the distance weights (0x4A/0x52 for distance 2, 0x4B/0x53 for 3+, own/enemy side), the
 * combo tag, up to one weight-0x59 bonus, and +1 for an ability slot of kind 't'. It also builds
 * the deduplicated list of target ids the action would affect.
 * Arguments: r3 = ai, r4 = target record (s16 id at +0), r5/r6 = x/y (s16), r7 = team param
 * passed to EnumerateCandidateTargets, r8 = actor card, r9 = combo record or 0,
 * r10 = out s16 id list, 9th argument (stack, caller's 8(r1)) = out count pointer (u32).
 * Returns the score in r3 (0 when there is no target).
 * Note: GetWeight(0x59) is called twice in a row and a third time for the bonus, as in the
 * original (the weight getter may roll rand(), so the call count matters). */
static s32 score_move(CPUState* ctx, u32 sp, u32 out_count) {
    const u32 ai = ctx->gpr[3], target = ctx->gpr[4];
    const u32 x_in = ctx->gpr[5] & 0xFFFFu, y_in = ctx->gpr[6] & 0xFFFFu;
    const u32 team_param = ctx->gpr[7], actor = ctx->gpr[8], combo = ctx->gpr[9];
    u32 out_ids = ctx->gpr[10];
    const u32 p_pos = sp + 0x10;       /* s16 x, s16 y: the square, after warp resolution */
    const u32 p_seed = sp + 0x14;      /* s16[]: the actor's handle + the combo's cards' handles */
    const u32 p_region = sp + 0x24;
    const u32 p_buf = sp + 0x64;       /* the candidate-target buffer */
    const u32 p_ox = sp + 0xC, p_oy = sp + 8;   /* the target's own square */

    g_w16(ctx, p_pos, x_in);
    g_w16(ctx, p_pos + 2, y_in);
    guest_call(ctx, K_BuildLineSegments, SIM(ctx, ai));
    guest_call(ctx, K_ResolveWarpTile, SIM(ctx, ai), p_pos, 1);
    const s32 x = g_s16(ctx, p_pos), y = g_s16(ctx, p_pos + 2);

    /* seed list: the actor, then every card of the combo */
    g_w16(ctx, p_seed, (u32)g_s16(ctx, actor + CARD_ID));
    u32 seed_n = 1;
    if (combo != 0) {
        for (s32 i = 0; i < g_s32(ctx, combo + COMBO_N); i++) {
            const u32 c = g_u32(ctx, combo + COMBO_CARDS + (u32)i * 4);
            g_w16(ctx, p_seed + (u32)(i + 1) * 2, (u32)g_s16(ctx, c + CARD_ID));
            seed_n++;
        }
    }
    const s32 n_targets = (s32)guest_call(ctx, K_EnumerateCandidateTargets, SIM(ctx, ai), p_buf, (u32)x, (u32)y,
                                          team_param, p_seed, seed_n);
    if (n_targets <= 0) return 0;

    /* the own SC (when the target card belongs to its player) is the second candidate "actor" */
    const u32 target_id = (u32)g_s16(ctx, target);
    u32 sc = 0;
    const u32 player = guest_call(ctx, K_CardHandle_GetPlayerIndex, target_id);
    if (guest_call(ctx, K_Sim_GetPlayerField28, SIM(ctx, ai), player) == 0) {
        sc = guest_call(ctx, K_Sim_GetCardSlot, SIM(ctx, ai), player, 0);
        if (g_s16(ctx, sc + CARD_ID) == (s32)(int16_t)target_id ||
            !guest_call(ctx, K_ScanSimEntries, p_buf, (u32)g_s16(ctx, sc + CARD_ID)))
            sc = 0;
    }
    if (!guest_call(ctx, K_ScanSimEntries, p_buf, target_id) && sc == 0) return 0;

    /* the target-id list: the SC (or the target) first, then each entry's ids that are not the target */
    g_w32(ctx, out_count, 0);
    g_w16(ctx, out_ids, sc ? (u32)g_s16(ctx, sc + CARD_ID) : target_id);
    out_ids += 2;
    g_w32(ctx, out_count, g_u32(ctx, out_count) + 1);
    for (s32 e = 0; e < g_s32(ctx, p_buf + TGT_COUNT); e++) {
        const u32 ent = p_buf + (u32)e * TGT_ENTRY_SIZE;
        s32 added = 0;
        s32 cap = g_s32(ctx, ent + TGT_ENTRY_CAP) != 0 ? g_s32(ctx, ent + TGT_ENTRY_CAP)
                                                       : g_s32(ctx, ent + TGT_ENTRY_N);
        const s32 n = g_s32(ctx, ent + TGT_ENTRY_N);
        for (s32 i = 0; i < n; i++) {                    /* the target itself is already listed */
            if (g_s16(ctx, target) == g_s16(ctx, ent + TGT_ENTRY_IDS + (u32)i * 2)) { cap--; break; }
        }
        for (s32 i = 0; i < g_s32(ctx, ent + TGT_ENTRY_N); i++) {
            if (added >= cap) break;
            const s32 id = g_s16(ctx, ent + TGT_ENTRY_IDS + (u32)i * 2);
            if (g_s16(ctx, target) == id) continue;
            g_w16(ctx, out_ids, (u32)id);
            added++;
            out_ids += 2;
            g_w32(ctx, out_count, g_u32(ctx, out_count) + 1);
        }
    }

    /* range term: the combo's summed stat, or the actor's own range, per target */
    const u32 d8 = guest_call(ctx, K_Obj_GetD8, SIM(ctx, ai));
    u32 range;
    if (combo != 0 && g_s32(ctx, combo + COMBO_N) > 0) range = g_u32(ctx, combo + COMBO_SUM_STAT);
    else range = guest_call(ctx, K_Card_GetRange, d8, (u32)g_s16(ctx, actor + CARD_ID));
    guest_call(ctx, K_Sim_GetCardGridPos, SIM(ctx, ai), target_id, p_ox, p_oy);
    const s32 dist = (s32)guest_call(ctx, K_GridDistance, S8(g_u8(ctx, actor + CARD_X)), S8(g_u8(ctx, actor + CARD_Y)),
                                     g_u32(ctx, p_ox), g_u32(ctx, p_oy));
    s32 score = (s32)(range * (u32)n_targets);

    /* a guard line: +10 when the line from the own SC to the target passes through the actor's square */
    const u32 own_sc = guest_call(ctx, K_Sim_GetCardSlot, SIM(ctx, ai), (u32)g_s16(ctx, ai + AI_PLAYER), 0);
    if (guest_call(ctx, K_AI_CheckAnyFlag, ai) != 0 && (g_u32(ctx, actor + CARD_FLAGS) & CARD_FLAG_NO_MOVE) == 0 &&
        own_sc != 0 && own_sc != actor) {
        guest_call(ctx, K_GridRegion_Init, p_region, 0);
        guest_call(ctx, K_GridRegion_Clear, p_region);
        guest_call(ctx, K_GridRegion_DrawLine, p_region, S8(g_u8(ctx, own_sc + CARD_X)), S8(g_u8(ctx, own_sc + CARD_Y)),
                   g_u32(ctx, p_ox), g_u32(ctx, p_oy));
        if (guest_call(ctx, K_GridRegion_TestBit, p_region, S8(g_u8(ctx, actor + CARD_X)), S8(g_u8(ctx, actor + CARD_Y))))
            score += 10;
    }

    /* distance weights: 2 squares -> 0x4A (own side) / 0x52 (enemy), 3 or more -> 0x4B / 0x53 */
    const u32 side = guest_call(ctx, K_Sim_GetPlayerField28, SIM(ctx, ai),
                                guest_call(ctx, K_CardHandle_GetPlayerIndex, target_id));
    if (dist == 2) score += WEIGHT(ctx, ai, side == 0 ? WGT_DIST2_OWN : WGT_DIST2_ENEMY);
    else if (dist >= 3) score += WEIGHT(ctx, ai, side == 0 ? WGT_DIST3_OWN : WGT_DIST3_ENEMY);
    if (combo != 0) score += g_s32(ctx, combo + COMBO_TAG);

    /* the weight-0x59 bonus: only for an actor that is in the team table (it has a slot) */
    const s32 slot_idx = (int16_t)guest_call(ctx, K_TeamSlots_FindIndexById, d8, (u32)g_s16(ctx, actor + CARD_ID));
    const bool in_team = slot_idx != -1;
    const bool moved = !(g_s8(ctx, actor + CARD_X) == x && g_s8(ctx, actor + CARD_Y) == y);
    const bool w_nonneg = WEIGHT(ctx, ai, WGT_ACTOR_BONUS) >= 0;
    const bool w_neg = WEIGHT(ctx, ai, WGT_ACTOR_BONUS) < 0;
    if (in_team && (w_nonneg || (w_neg && moved)))
        score += WEIGHT(ctx, ai, WGT_ACTOR_BONUS);

    /* +1 when the actor's record has an ability slot (3 of them, 0x20 apart at +0xE6) of kind 't' */
    const u32 rec = guest_call(ctx, K_AbilityCtx_GetRecordById, d8, (u32)g_s16(ctx, actor + CARD_ID));
    if (rec != 0) {
        bool has_t = false;
        for (u32 i = 0; i < 3; i++)
            if (g_s8(ctx, rec + ABILITY_KIND + i * ABILITY_STRIDE) == ABILITY_KIND_T) { has_t = true; break; }
        score += has_t ? 1 : 0;
    }
    return score;
}

/* port_AI_ScoreMove: PSO3_AI_ScoreMove, see score_move above (frame 0x1E0). */
void port_AI_ScoreMove(CPUState* ctx) {
    const u32 out_count = g_u32(ctx, ctx->gpr[1] + 8);   /* the 9th argument, on the caller's stack */
    const u32 sp = port_frame_enter(ctx, 0x1E0);
    const s32 score = score_move(ctx, sp, out_count);
    port_frame_leave(ctx, 0x1E0);
    ctx->gpr[3] = (u32)score;
}

/* PSO3_AI_PlanAttackArkz (0x8025E138, 494 instructions) - one step of the Arkz attack planner.
 * Called repeatedly by the plan executor (PlanStep_ModeB). Each call handles ONE own card, the
 * cards being taken from the last to the first (ai[0x7BC] counts the finished ones):
 *   - the card cannot act (flag 0x100 set, or Card_CanAct says no): skip it;
 *   - otherwise its reachable squares are flooded (or just its own square when it may not move:
 *     ai[0x2C] > 3, flag 0x80, or Card_CanMove says no), and two rand() gates built from the
 *     weights 0x55 / 0x56 (+0x58 when target[4] is 0 or 1) decide how many attack combos to
 *     enumerate (0, 1 or 6 extra ones; "no combo" is always tried);
 *   - for every (combo, reachable square within the movement budget, team index 0..3) it asks
 *     ScoreMove and keeps the best score (tie: the lower move+action cost) in the scratch block
 *     ai[0x738..0x7BC].
 * When every card is done (remaining < 0): with nothing found it falls back to PlanApproachArkz,
 * otherwise it writes the step - a move to the best square (action type 3, kind 2, label
 * "attack") or an attack in place (type 4, kind 3, with the target/combo id lists).
 * Arguments: r3 = ai, r4 = plan step to fill, r5 = target record.
 * Returns r3 = 0 while cards remain to be scanned, 1 when planning for this step is finished.
 * Host-side effects: OSReport("A ") and the rand() draws (two per card). */
static u32 plan_attack_arkz(CPUState* ctx, u32 sp, u32 ai, u32 step, u32 target) {
    const u32 p_score_n = sp + 0x10;    /* out: ids written by ScoreMove */
    const u32 p_atk_n = sp + 0x14;      /* out: recipe combos found */
    const u32 p_combo_n = sp + 0x18;    /* out: action combos found, then both */
    const u32 p_cards = sp + 0x1C;      /* ptr[6]: the own cards that can be used */
    const u32 reach = sp + 0x34;        /* region: squares the card can act from */
    const u32 p_ids = sp + 0x74;        /* s16[]: ScoreMove's target ids */
    const u32 action_ctx = sp + 0xBC;
    const u32 cost_map = sp + 0x120;    /* move cost of the card to every square */
    const u32 combos = sp + 0x220;      /* combo records, COMBO_SIZE each */
    const u32 best = ai + AI_BEST;

    guest_call(ctx, K_OSReport, K_StrDebugA);
    const u32 d8 = guest_call(ctx, K_Obj_GetD8, SIM(ctx, ai));
    const u32 player = (u32)g_s16(ctx, ai + AI_PLAYER);
    const u32 player_rec = g_u32(ctx, SIM(ctx, ai) + SIM_PLAYER_RECS) + player * PLAYER_REC_SIZE;   /* this player's record */
    const s32 move_cap = (s32)guest_call(ctx, K_Battle_GetPlayerMoveCap, d8, player);
    if (move_cap <= 0) return 1;
    if (!guest_call(ctx, K_Record_CheckMismatch, d8)) return 1;

    /* the own cards that have an ability record (6 slots of 0x4C from player_rec + 0x7C) */
    u32 n_cards = 0;
    for (u32 i = 0; i < 6; i++) {
        const u32 rec = player_rec + PLAYER_CARDS + i * PLAYER_CARD_SIZE;
        const s32 id = g_s16(ctx, rec + CARD_ID);
        if (id != -1 && guest_call(ctx, K_AbilityCtx_GetRecordById_Thunk3, d8, (u32)id) != 0)
            g_w32(ctx, p_cards + 4 * n_cards++, rec);
    }

    const s32 cursor = g_s32(ctx, ai + AI_CARD_CURSOR);
    const s32 remaining = g_s32(ctx, ai + AI_OWN_CARD_COUNT) - 1 - cursor;
    const u32 board = g_u32(ctx, SIM(ctx, ai) + SIM_BOARD_PTR);
    const s32 width = g_s16(ctx, board + BOARD_WIDTH), height = g_s16(ctx, board + BOARD_HEIGHT);

    if (remaining < 0) {
        /* ---- all cards scanned: turn the best choice into the plan step ---- */
        if (g_u32(ctx, best) == 0) {
            guest_call(ctx, K_AI_PlanApproachArkz, ai, step, target);
            return 1;
        }
        const u32 bcard = g_u32(ctx, ai + AI_BEST_CARD);
        const bool moves = !(g_s8(ctx, ai + AI_BEST_X) == g_s8(ctx, bcard + CARD_X) &&
                             g_s8(ctx, ai + AI_BEST_Y) == g_s8(ctx, bcard + CARD_Y));
        if (moves) {
            g_w32(ctx, step + STEP_ACTION_TYPE, 3);
            g_w32(ctx, step + STEP_COST, g_u32(ctx, ai + AI_BEST_MOVE_COST));
            g_w16(ctx, step + STEP_OWNER16, (u32)g_s16(ctx, ai + AI_PLAYER));
            g_w16(ctx, step + STEP_TARGET_ID, (u32)g_s16(ctx, target));
            g_w32(ctx, step + STEP_KIND, 2);
            guest_call(ctx, K_sprintf, step + STEP_LABEL, K_StrAttack);
            g_w32(ctx, step + STEP_OWNER, (u32)g_s16(ctx, ai + AI_PLAYER));
            g_w32(ctx, step + STEP_SRC_FIELD, (u32)g_s8(ctx, g_u32(ctx, ai + AI_BEST_CARD) + CARD_FLD1));
            g_w16(ctx, step + STEP_SRC_ID, (u32)g_s16(ctx, g_u32(ctx, ai + AI_BEST_CARD) + CARD_ID));
            g_w32(ctx, step + STEP_X, (u32)g_s8(ctx, ai + AI_BEST_X));
            g_w32(ctx, step + STEP_Y, (u32)g_s8(ctx, ai + AI_BEST_Y));
        } else {
            g_w32(ctx, step + STEP_ACTION_TYPE, 4);
            g_w32(ctx, step + STEP_COST, g_u32(ctx, ai + AI_BEST_ACT_COST));
            g_w16(ctx, step + STEP_OWNER16, (u32)g_s16(ctx, ai + AI_PLAYER));
            g_w16(ctx, step + STEP_TARGET_ID, (u32)g_s16(ctx, target));
            g_w32(ctx, step + STEP_KIND, 3);
            g_w32(ctx, step + STEP_OWNER, (u32)g_s16(ctx, ai + AI_PLAYER));
            g_w32(ctx, step + STEP_SRC_FIELD, (u32)g_s8(ctx, g_u32(ctx, ai + AI_BEST_CARD) + CARD_FLD1));
            g_w16(ctx, step + STEP_SRC_ID, (u32)g_s16(ctx, g_u32(ctx, ai + AI_BEST_CARD) + CARD_ID));
            guest_call(ctx, K_memmove, step + STEP_TARGET_IDS, ai + AI_BEST_TARGETS,
                       g_u32(ctx, ai + AI_BEST_TARGETS_N) << 1);
            for (s32 i = 0; i < g_s32(ctx, ai + AI_BEST_COMBO_N); i++) {
                const u32 c = g_u32(ctx, ai + AI_BEST_COMBO + (u32)i * 4);
                g_w16(ctx, step + STEP_COMBO_IDS + (u32)i * 2, (u32)g_s16(ctx, c + CARD_ID));
            }
            g_w32(ctx, step + STEP_SLOT, (u32)g_s8(ctx, ai + AI_BEST_SLOT));
            g_w32(ctx, step + STEP_IN_PLACE, 1);
        }
        return 1;
    }

    /* ---- scan own card number `remaining` ---- */
    if (g_u32(ctx, best) != 0 && remaining == 0) {      /* nothing left worth scanning */
        g_w32(ctx, ai + AI_CARD_CURSOR, (u32)(cursor + 1));
        return 0;
    }
    const u32 card = guest_call(ctx, K_Sim_GetCardSlot, SIM(ctx, ai), player, (u32)remaining);
    const u32 flags = g_u32(ctx, card + CARD_FLAGS);
    const u32 can_act = guest_call(ctx, K_Card_CanAct, d8, (u32)g_s16(ctx, card + CARD_ID));
    if ((flags & CARD_FLAG_NO_ACT) != 0 || can_act == 0) {
        g_w32(ctx, ai + AI_CARD_CURSOR, g_u32(ctx, ai + AI_CARD_CURSOR) + 1);
        return 0;
    }

    /* squares it can act from */
    guest_call(ctx, K_CostMap_Init, cost_map, 0);
    guest_call(ctx, K_GridRegion_Init, reach, 0);
    const bool may_move = g_s32(ctx, ai + AI_FLAG_2C) <= 3 && (g_u32(ctx, card + CARD_FLAGS) & CARD_FLAG_NO_MOVE) == 0 &&
                          guest_call(ctx, K_Card_CanMove, d8, player, (u32)g_s16(ctx, card + CARD_ID), 0) != 0;
    if (!may_move) {                                    /* only its own square, at cost 0 */
        guest_call(ctx, K_GridRegion_Clear, reach);
        guest_call(ctx, K_GridRegion_SetBit, reach, S8(g_u8(ctx, card + CARD_X)), S8(g_u8(ctx, card + CARD_Y)));
        guest_call(ctx, K_CostMap_Set, cost_map, S8(g_u8(ctx, card + CARD_X)), S8(g_u8(ctx, card + CARD_Y)), 0);
    } else {
        const u32 range = guest_call(ctx, K_GetEffectiveMoveRange, SIM(ctx, ai), card) - 1;
        guest_call(ctx, K_BuildMoveCostMap, cost_map, d8, (u32)g_s16(ctx, card + CARD_ID));
        guest_call(ctx, K_CostMap_ThresholdToRegion, cost_map, reach, range, 1);
    }

    /* the two gates: how many combos are tried (none extra / 1 / 6) */
    const f32 pct = g_f32(ctx, K_FloatGateScale), unit = g_f32(ctx, K_FloatRandScale);
    const f32 limit1 = pct * (f32)WEIGHT(ctx, ai, WGT_GATE1);
    const f32 roll1 = unit * (f32)(s32)guest_call(ctx, K_rand);
    const bool gate1 = roll1 < limit1;
    f32 limit2 = (f32)WEIGHT(ctx, ai, WGT_GATE2);
    const u32 chooser = g_u32(ctx, target + STEP_CHOOSER);
    if (chooser == 0 || chooser == 1) limit2 = limit2 + (f32)WEIGHT(ctx, ai, WGT_GATE2_EXTRA);
    const f32 roll2 = unit * (f32)(s32)guest_call(ctx, K_rand);
    const bool gate2 = roll2 < pct * limit2;
    const u32 max_size = gate1 ? (gate2 ? 6u : 1u) : 0u;

    g_w32(ctx, p_combo_n, 0);
    g_w32(ctx, sp + 8, 10);                             /* 9th argument: the output cap */
    guest_call(ctx, K_AiPlan_EnumerateActionCombos_Thunk, d8, card, p_cards, n_cards, (u32)move_cap, max_size,
               combos, p_combo_n);
    guest_call(ctx, K_AI_EnumerateAttackCombos, ai, card, p_cards, n_cards, (u32)move_cap,
               combos + g_u32(ctx, p_combo_n) * COMBO_SIZE, p_atk_n, 5);
    g_w32(ctx, p_combo_n, g_u32(ctx, p_combo_n) + g_u32(ctx, p_atk_n));

    /* combo 0 = "no combo" (a plain attack), then combos 1..n */
    for (s32 k = 0; k < g_s32(ctx, p_combo_n) + 1; k++) {
        u32 combo = 0;
        s32 action_cost;
        if (k == 0) {
            guest_call(ctx, K_PlanCtx_PrepareExec, action_ctx);
            g_w16(ctx, action_ctx, (u32)g_s16(ctx, ai + AI_PLAYER));
            g_w16(ctx, action_ctx + AIACT_ACTOR, (u32)g_s16(ctx, card + CARD_ID));
            action_cost = (s32)guest_call(ctx, K_Plan_ComputeActionCost, d8, action_ctx, 0, 0);
        } else {
            combo = combos + (u32)(k - 1) * COMBO_SIZE;
            action_cost = g_s32(ctx, combo + COMBO_COST);
        }
        for (s32 y = 0; y < height; y++) {
            for (s32 x = 0; x < width; x++) {
                if (!guest_call(ctx, K_GridRegion_TestBit, reach, (u32)x, (u32)y)) continue;
                const s32 move_cost0 = (s32)guest_call(ctx, K_CostMap_Get, cost_map, (u32)x, (u32)y);
                if (move_cap - move_cost0 < action_cost) continue;    /* cannot afford it */
                for (s32 t = 0; t < 4; t++) {
                    /* the team index: t + the index of the team mask of the actor's slot owner */
                    u32 mask = 0;
                    const u32 active = guest_call(ctx, K_ActionList_FindActive, ai);
                    const u32 obj = guest_call(ctx, K_Obj_Get61A0, active);
                    if (obj != 0) {
                        const u32 owner = guest_call(ctx, K_BattleCtx_GetSlotOwner140, obj,
                                                     (u32)g_s16(ctx, card + CARD_ID));
                        if (owner != 0 && guest_call(ctx, K_Object_Get194, owner) != 0)
                            mask = guest_call(ctx, K_Object_Get194, owner);
                    }
                    const s32 team = ((s32)((u32)t + guest_call(ctx, K_TeamMask_ToIndex, mask))) % 4;
                    g_w32(ctx, sp + 8, p_score_n);                  /* 9th argument */
                    const s32 score = (s32)guest_call(ctx, K_AI_ScoreMove_Addr, ai, target, (u32)x, (u32)y,
                                                      (u32)team, card, combo, p_ids);
                    const s32 move_cost = (s32)guest_call(ctx, K_CostMap_Get, cost_map, (u32)x, (u32)y);
                    const s32 total = move_cost + action_cost;
                    if (score <= 0) continue;
                    if (score < g_s32(ctx, ai + AI_BEST_SCORE)) continue;
                    if (score == g_s32(ctx, ai + AI_BEST_SCORE) && total >= g_s32(ctx, ai + AI_BEST_TOTAL)) continue;
                    g_w32(ctx, best, 1);
                    g_w8(ctx, ai + AI_BEST_X, (u32)x);
                    g_w8(ctx, ai + AI_BEST_Y, (u32)y);
                    g_w8(ctx, ai + AI_BEST_SLOT, guest_call(ctx, K_BattleSlotTable_Get, (u32)team));
                    g_w32(ctx, ai + AI_BEST_MOVE_COST, (u32)move_cost);
                    g_w32(ctx, ai + AI_BEST_ACT_COST, (u32)action_cost);
                    g_w32(ctx, ai + AI_BEST_TOTAL, (u32)total);
                    g_w32(ctx, ai + AI_BEST_SCORE, (u32)score);
                    g_w32(ctx, ai + AI_BEST_CARD, card);
                    g_w32(ctx, ai + AI_BEST_COMBO, 0);
                    g_w32(ctx, ai + AI_BEST_COMBO_N, 0);
                    if (combo != 0) {
                        g_w32(ctx, ai + AI_BEST_COMBO_N, g_u32(ctx, combo + COMBO_N));
                        guest_call(ctx, K_memmove, ai + AI_BEST_COMBO, combo, g_u32(ctx, combo + COMBO_N) << 2);
                    }
                    guest_call(ctx, K_memmove, ai + AI_BEST_TARGETS, p_ids, g_u32(ctx, p_score_n) << 1);
                    g_w32(ctx, ai + AI_BEST_TARGETS_N, g_u32(ctx, p_score_n));
                }
            }
        }
    }
    g_w32(ctx, ai + AI_CARD_CURSOR, g_u32(ctx, ai + AI_CARD_CURSOR) + 1);
    return 0;
}

/* port_AI_PlanAttackArkz: PSO3_AI_PlanAttackArkz, see plan_attack_arkz above. r3 = ai, r4 = step, r5 = target. */
void port_AI_PlanAttackArkz(CPUState* ctx) {
    const u32 ai = ctx->gpr[3], step = ctx->gpr[4], target = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x710);
    const u32 r = plan_attack_arkz(ctx, sp, ai, step, target);
    port_frame_leave(ctx, 0x710);
    ctx->gpr[3] = r;
}
