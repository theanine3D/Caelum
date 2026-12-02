/* ai_b11.c - readable ports of two Hunter-side AI planner functions of Phantasy Star Online
 * Episode III (see port.h for the rules of a port). They are the Hunter counterparts of
 * PlanAttackArkz / ScoreMove (ai_b7.c) but NOT mirror copies: the Hunter plans with its own SC
 * (slot 0) as the acting card, walks the candidate cards first to last and scores differently.
 *
 *   0x80261028  PSO3_AI_ScoreHunter_44_4d   port_AI_ScoreHunter_44_4d
 *   0x80261450  PSO3_AI_PlanAttackHunter    port_AI_PlanAttackHunter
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
static const u32 K_CostMap_Init          = PSO3_CostMap_Init; /* (costMap, fill) */
static const u32 K_GridRegion_TestBit    = PSO3_GridRegion_TestBit; /* (region, x, y) -> bit */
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
static const u32 K_Sim_GetCardSlot       = PSO3_AI_Sim_GetCardSlot; /* (sim, player, index) -> card */
static const u32 K_Sim_GetPlayerField28  = PSO3_AI_Sim_GetPlayerField28; /* (sim, player) -> self/target selector */
static const u32 K_AI_EnumerateAttackCombos = PSO3_AI_EnumerateAttackCombos;
static const u32 K_AI_PlanApproachHunter = PSO3_AI_PlanApproachHunter; /* (ai, step, target) */
static const u32 K_AiPlan_EnumerateActionCombos_Thunk = PSO3_AiPlan_EnumerateActionCombos_Thunk;
static const u32 K_AI_GetWeight          = PSO3_AI_GetWeight; /* (ai + 0x2DC, weightId) -> value */
static const u32 K_AI_ScoreHunter_Addr   = PSO3_AI_ScoreHunter_44_4d;
static const u32 K_PlanCtx_PrepareExec   = PSO3_ActionCtx_PrepareExec_801E50A4; /* (actionCtx) */
static const u32 K_Object_Get194         = PSO3_Object_Get194;
static const u32 K_TeamMask_ToIndex      = PSO3_TeamMask_ToIndex;
static const u32 K_BattleSlotTable_Get   = PSO3_BattleSlotTable_Get_801E51F8;
static const u32 K_CardHandle_GetPlayerIndex = PSO3_CardHandle_GetPlayerIndex_b;
static const u32 K_CardTable_GetRecordById_Thunk = PSO3_CardTable_GetRecordById_Thunk_8022C7C0; /* (cardId) -> card-table record */
static const u32 K_Obj_Get61A0           = PSO3_Obj_Get61A0_80158288;
static const u32 K_BattleCtx_GetSlotOwner140 = PSO3_BattleCtx_GetSlotOwner140;
static const u32 K_ActionList_FindActive = PSO3_ActionList_FindActive_Thunk2;
static const u32 K_Card_GetRange         = PSO3_Card_GetRange; /* (d8, cardId) */
static const u32 K_Battle_IsPlayerSlotLive = PSO3_Battle_IsPlayerSlotLive_ThunkD; /* (d8, player) -> card id of its live slot */
static const u32 K_AbilityCtx_GetRecordById_Thunk3 = PSO3_AbilityCtx_GetRecordById_Thunk3;
static const u32 K_TeamSlots_FindIndexById = PSO3_TeamSlots_FindIndexById;
static const u32 K_Plan_ComputeActionCost = PSO3_Plan_ComputeActionCost;
static const u32 K_AbilityCtx_GetRecordById = PSO3_AbilityCtx_GetRecordById;
static const u32 K_Card_CanAct           = PSO3_Card_CanAct;
static const u32 K_Record_CheckMismatch  = PSO3_Record_CheckMismatch;
static const u32 K_Battle_GetPlayerMoveCap = PSO3_Battle_GetPlayerMoveCap;
static const u32 K_Card_CanMove          = PSO3_Card_CanMove_80273CE8;
static const u32 K_memmove               = SDK_memmove;
static const u32 K_sprintf               = SDK_sprintf;
static const u32 K_rand                  = SDK_rand;
static const u32 K_OSReport              = SDK_OSReport;

/* guest data the originals point at */
static const u32 K_StrDebugA     = G_STR_DEBUG_A_805834B8; /* "A " - the OSReport string of PlanAttackHunter */
static const u32 K_StrAttack     = G_STR_ATTACK_8041B340; /* "attack" - label of an attack-move step */
static const u32 K_FloatGateScale = G_FLOAT_GATE_SCALE_805834C0; /* f32 0.01 (r2 - 0x3E80): weight -> percent */
static const u32 K_FloatRandScale = G_FLOAT_RAND_SCALE_805834BC; /* f32 1/32768 (r2 - 0x3E84): rand() -> [0,1) */

/* ---- AI context (ai) fields ---- */
enum {
    AI_SIM            = 0xC00,  /* ptr: the simulated board ("sim") */
    AI_PLAYER         = 0x1C,   /* s16: the controlled player's index */
    AI_FLAG_2C        = 0x2C,   /* s32: when > 3 the attacker does not move */
    AI_WEIGHTS        = 0x2DC,  /* the weight table GetWeight reads (pass ai + this) */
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
    AI_CARD_CURSOR    = 0x7BC   /* s32: how many candidate cards the attack scan has finished */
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
    STEP_KIND        = 0x8C,    /* u32: 2 = attack-move, 3 = attack in place */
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
    SIM_PLAYERS_PTR = 0x10,     /* sim[+0x10] -> player records, PLAYER_REC_SIZE each */
    SIM_BOARD_PTR   = 0x14      /* sim[+0x14] -> board (s16 width at +4, s16 height at +6) */
};

/* player record fields */
enum {
    PLAYER_REC_SIZE      = 0x175C,
    PLAYER_ABILITY_CARDS = 0x7C,    /* 6 entries of 0x4C: own cards that may carry an ability record */
    PLAYER_HAND_CARDS    = 0x244    /* 8 entries of 0x4C directly after them */
};

/* card record: more fields and flag bits */
enum {
    CARD_TABLE_ID        = 0x06,    /* s16: id of the card-table record (K_CardTable_GetRecordById) */
    CARD_FLAG_NO_MOVE    = 0x80,    /* CARD_FLAGS bit: the card may not move */
    CARD_FLAG_NO_ACT     = 0x100    /* CARD_FLAGS bit: the card may not act (the scan skips it) */
};

/* card-table record: byte that must be 0 for a hand card to be a candidate */
enum { CARDTAB_CANDIDATE_BYTE = 0x8F };

/* ability record: 3 slots, SLOT_STRIDE apart, whose kind byte sits at ABILITY_SLOT_KIND */
enum {
    ABILITY_SLOT_KIND   = 0xE6,
    ABILITY_SLOT_STRIDE = 0x20,
    ABILITY_SLOT_COUNT  = 3,
    ABILITY_KIND_T      = 0x74      /* 't' */
};

/* AI weight ids (ai + AI_WEIGHTS table) */
enum {
    WT_DIST2_OWN    = 0x44,         /* ScoreHunter: target 2 squares from the SC, own side */
    WT_DIST3_OWN    = 0x45,         /* ... 3 or more squares, own side */
    WT_DIST2_ENEMY  = 0x4C,         /* ... 2 squares, enemy side */
    WT_DIST3_ENEMY  = 0x4D,         /* ... 3 or more squares, enemy side */
    WT_COMBO_GATE1  = 0x4F,         /* PlanAttackHunter: first rand() gate (some combos) */
    WT_COMBO_GATE2  = 0x50,         /* second rand() gate (six combos) */
    WT_COMBO_GATE2_EXTRA = 0x52     /* added to gate 2 when the chooser parameter is 0 or 1 */
};

/* stack slots (offsets from sp inside the port frame) */
enum {
    STK_ARG9        = 0x08,         /* 9th argument slot of a guest_call */
    /* ScoreHunter (frame SCORE_FRAME) */
    STK_SH_OY       = 0x08,         /* s32: the target's own square, y */
    STK_SH_OX       = 0x0C,         /* s32: the target's own square, x */
    STK_SH_POS      = 0x10,         /* s16 x, s16 y: the square after warp resolution */
    STK_SH_SEED     = 0x14,         /* s16[]: actor handle + the combo cards' handles */
    STK_SH_BUF      = 0x24,         /* candidate-target buffer */
    /* PlanAttackHunter (frame PLAN_FRAME) */
    STK_PA_SCORE_N  = 0x10,
    STK_PA_ATK_N    = 0x14,
    STK_PA_COMBO_N  = 0x18,
    STK_PA_LIST     = 0x1C,
    STK_PA_CARDS    = 0x3C,
    STK_PA_REACH    = 0x54,
    STK_PA_IDS      = 0x94,
    STK_PA_ACTION_CTX = 0xDC,
    STK_PA_COST_MAP = 0x140,
    STK_PA_COMBOS   = 0x240
};

/* port frame sizes */
#define SCORE_FRAME 0x190
#define PLAN_FRAME  0x5B0

#define SIM(ctx, ai) g_u32((ctx), (ai) + AI_SIM)
#define WEIGHT(ctx, ai, id) ((s32)guest_call((ctx), K_AI_GetWeight, (ai) + AI_WEIGHTS, (id)))
#define S8(v) ((u32)(s32)(int8_t)(v))

/* PSO3_AI_ScoreHunter_44_4d (0x80261028, 266 instructions) - the Hunter attack scan's scorer.
 * Scores letting `actor` act from square (x, y): the number of targets it would hit times the
 * actor's range (or the combo's summed stat; for an actor that is not in the team table the range
 * of the player's live slot card is added), the distance of the own SC to the target (2 squares:
 * weight 0x44 own side / 0x4C enemy side, 3 or more: 0x45 / 0x4D), the combo tag, and +1 when the
 * SC slot's ability record has a slot of kind 't'. It also builds the deduplicated list of
 * target ids the action would affect.
 * Arguments: r3 = ai, r4 = target record (s16 id at +0), r5/r6 = x/y (s16), r7 = team param
 * passed to EnumerateCandidateTargets, r8 = actor card, r9 = combo record or 0,
 * r10 = out s16 id list, 9th argument (stack, caller's 8(r1)) = out count pointer (u32).
 * Returns the score in r3 (0 when there is no target). */
static s32 score_hunter(CPUState* ctx, u32 sp, u32 out_count) {
    const u32 ai = ctx->gpr[3], target = ctx->gpr[4];
    const u32 x_in = ctx->gpr[5] & 0xFFFFu, y_in = ctx->gpr[6] & 0xFFFFu;
    const u32 team_param = ctx->gpr[7], actor = ctx->gpr[8], combo = ctx->gpr[9];
    u32 out_ids = ctx->gpr[10];
    const u32 p_pos = sp + STK_SH_POS;       /* s16 x, s16 y: the square, after warp resolution */
    const u32 p_seed = sp + STK_SH_SEED;      /* s16[]: the actor's handle + the combo's cards' handles */
    const u32 p_buf = sp + STK_SH_BUF;       /* the candidate-target buffer */
    const u32 p_ox = sp + STK_SH_OX, p_oy = sp + STK_SH_OY;   /* the target's own square */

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

    /* the own SC (when the target card belongs to its player) is listed first in the id list */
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

    /* range term: the combo's summed stat, or the actor's own range (plus the live slot's range
     * when the actor is not in the team table), per target */
    const u32 d8 = guest_call(ctx, K_Obj_GetD8, SIM(ctx, ai));
    u32 range;
    if (combo != 0 && g_s32(ctx, combo + COMBO_N) > 0) {
        range = g_u32(ctx, combo + COMBO_SUM_STAT);
    } else {
        range = guest_call(ctx, K_Card_GetRange, d8, (u32)g_s16(ctx, actor + CARD_ID));
        const s32 idx = (int16_t)guest_call(ctx, K_TeamSlots_FindIndexById, d8, (u32)g_s16(ctx, actor + CARD_ID));
        if (idx == -1) {
            const u32 live = guest_call(ctx, K_Battle_IsPlayerSlotLive, d8, (u32)g_s16(ctx, ai + AI_PLAYER));
            range += guest_call(ctx, K_Card_GetRange, d8, live);
        }
    }

    /* distance from the controlled player's own SC (slot 0) to the target's square */
    guest_call(ctx, K_Sim_GetCardGridPos, SIM(ctx, ai), target_id, p_ox, p_oy);
    const u32 own_sc = guest_call(ctx, K_Sim_GetCardSlot, SIM(ctx, ai), (u32)g_s16(ctx, ai + AI_PLAYER), 0);
    const s32 dist = (s32)guest_call(ctx, K_GridDistance, S8(g_u8(ctx, own_sc + CARD_X)), S8(g_u8(ctx, own_sc + CARD_Y)),
                                     g_u32(ctx, p_ox), g_u32(ctx, p_oy));
    s32 score = (s32)(range * (u32)n_targets);

    /* distance weights: 2 squares -> 0x44 (own side) / 0x4C (enemy), 3 or more -> 0x45 / 0x4D */
    const u32 side = guest_call(ctx, K_Sim_GetPlayerField28, SIM(ctx, ai),
                                guest_call(ctx, K_CardHandle_GetPlayerIndex, target_id));
    if (dist == 2) score += WEIGHT(ctx, ai, side == 0 ? WT_DIST2_OWN : WT_DIST2_ENEMY);
    else if (dist >= 3) score += WEIGHT(ctx, ai, side == 0 ? WT_DIST3_OWN : WT_DIST3_ENEMY);
    if (combo != 0) score += g_s32(ctx, combo + COMBO_TAG);

    /* +1 when the ability record of the actor's player's slot-0 card has a slot (3 of them, 0x20
     * apart at +0xE6) of kind 't' */
    const u32 actor_player = guest_call(ctx, K_CardHandle_GetPlayerIndex, (u32)g_s16(ctx, actor + CARD_ID));
    const u32 slot0 = guest_call(ctx, K_Sim_GetCardSlot, SIM(ctx, ai), actor_player, 0);
    const u32 rec = guest_call(ctx, K_AbilityCtx_GetRecordById, d8, (u32)g_s16(ctx, slot0 + CARD_ID));
    if (rec != 0) {
        bool has_t = false;
        for (u32 i = 0; i < ABILITY_SLOT_COUNT; i++)
            if (g_s8(ctx, rec + ABILITY_SLOT_KIND + i * ABILITY_SLOT_STRIDE) == ABILITY_KIND_T) { has_t = true; break; }
        score += has_t ? 1 : 0;
    }
    return score;
}

/* port_AI_ScoreHunter_44_4d: PSO3_AI_ScoreHunter_44_4d, see score_hunter above (frame 0x190). */
void port_AI_ScoreHunter_44_4d(CPUState* ctx) {
    const u32 out_count = g_u32(ctx, ctx->gpr[1] + 8);   /* the 9th argument, on the caller's stack */
    const u32 sp = port_frame_enter(ctx, SCORE_FRAME);
    const s32 score = score_hunter(ctx, sp, out_count);
    port_frame_leave(ctx, SCORE_FRAME);
    ctx->gpr[3] = (u32)score;
}

/* PSO3_AI_PlanAttackHunter (0x80261450, 516 instructions) - one step of the Hunter attack planner.
 * Called repeatedly by the plan executor. The acting card is always the player's own SC (slot 0);
 * what varies per call is the "candidate" card (ai[0x7BC] counts the finished ones, first to last):
 * the SC's reachable squares are flooded (or just its own square when it may not move: ai[0x2C] > 3,
 * flag 0x80, or Card_CanMove says no) - this is done for every call, before the cursor test - and
 * for the candidate (a card of the player's hand whose card-table record has byte 0x8F == 0, or the
 * SC itself when there is none):
 *   - flag 0x100 set or Card_CanAct says no: skip it (cursor++, return 0);
 *   - two rand() gates from the weights 0x4F / 0x50 (+0x52 when target[4] is 0 or 1) decide how
 *     many attack combos to enumerate (0, 1 or 6 extra ones; "no combo" is always tried);
 *   - for every (combo, reachable square within the movement budget, team index 0..3) it asks
 *     ScoreHunter and keeps the best score (tie: the lower move+action cost) in ai[0x738..0x7BC].
 * When every candidate is done (cursor >= count): with nothing found it falls back to
 * PlanApproachHunter, otherwise it writes the step - the SC moves to the best square (action type
 * 3, kind 2, label "attack") or the best card attacks in place (type 4, kind 3, with the
 * target/combo id lists).
 * Arguments: r3 = ai, r4 = plan step to fill, r5 = target record.
 * Returns r3 = 0 while candidates remain to be scanned, 1 when planning for this step is finished.
 * Host-side effects: OSReport("A ") and the rand() draws (two per candidate). */
static u32 plan_attack_hunter(CPUState* ctx, u32 sp, u32 ai, u32 step, u32 target) {
    const u32 p_score_n = sp + STK_PA_SCORE_N;    /* out: ids written by ScoreHunter */
    const u32 p_atk_n = sp + STK_PA_ATK_N;      /* out: recipe combos found */
    const u32 p_combo_n = sp + STK_PA_COMBO_N;    /* out: action combos found, then both */
    const u32 p_list = sp + STK_PA_LIST;       /* ptr[8]: the candidate cards */
    const u32 p_cards = sp + STK_PA_CARDS;      /* ptr[6]: the own cards that can be used */
    const u32 reach = sp + STK_PA_REACH;        /* region: squares the SC can act from */
    const u32 p_ids = sp + STK_PA_IDS;        /* s16[]: ScoreHunter's target ids */
    const u32 action_ctx = sp + STK_PA_ACTION_CTX;
    const u32 cost_map = sp + STK_PA_COST_MAP;    /* move cost of the SC to every square */
    const u32 combos = sp + STK_PA_COMBOS;      /* combo records, COMBO_SIZE each */
    const u32 best = ai + AI_BEST;

    guest_call(ctx, K_OSReport, K_StrDebugA);
    const u32 d8 = guest_call(ctx, K_Obj_GetD8, SIM(ctx, ai));
    const u32 player = (u32)g_s16(ctx, ai + AI_PLAYER);
    const u32 player_rec = g_u32(ctx, SIM(ctx, ai) + SIM_PLAYERS_PTR) + player * PLAYER_REC_SIZE;
    const s32 move_cap = (s32)guest_call(ctx, K_Battle_GetPlayerMoveCap, d8, player);
    if (move_cap <= 0) return 1;
    if (!guest_call(ctx, K_Record_CheckMismatch, d8)) return 1;

    /* the own cards that have an ability record (6 slots of 0x4C from player_rec + 0x7C) */
    u32 n_cards = 0;
    for (u32 i = 0; i < 6; i++) {
        const u32 rec = player_rec + PLAYER_ABILITY_CARDS + i * COMBO_SIZE;
        const s32 id = g_s16(ctx, rec + CARD_ID);
        if (id != -1 && guest_call(ctx, K_AbilityCtx_GetRecordById_Thunk3, d8, (u32)id) != 0)
            g_w32(ctx, p_cards + 4 * n_cards++, rec);
    }

    const u32 board = g_u32(ctx, SIM(ctx, ai) + SIM_BOARD_PTR);
    const s32 width = g_s16(ctx, board + 4), height = g_s16(ctx, board + 6);
    guest_call(ctx, K_CostMap_Init, cost_map, 0);
    guest_call(ctx, K_GridRegion_Init, reach, 0);

    /* squares the SC can act from */
    const u32 sc = guest_call(ctx, K_Sim_GetCardSlot, SIM(ctx, ai), player, 0);
    const bool may_move = g_s32(ctx, ai + AI_FLAG_2C) <= 3 && (g_u32(ctx, sc + CARD_FLAGS) & CARD_FLAG_NO_MOVE) == 0 &&
                          guest_call(ctx, K_Card_CanMove, d8, player, (u32)g_s16(ctx, sc + CARD_ID), 0) != 0;
    if (!may_move) {                                    /* only its own square, at cost 0 */
        guest_call(ctx, K_GridRegion_Clear, reach);
        guest_call(ctx, K_GridRegion_SetBit, reach, S8(g_u8(ctx, sc + CARD_X)), S8(g_u8(ctx, sc + CARD_Y)));
        guest_call(ctx, K_CostMap_Set, cost_map, S8(g_u8(ctx, sc + CARD_X)), S8(g_u8(ctx, sc + CARD_Y)), 0);
    } else {
        const u32 range = guest_call(ctx, K_GetEffectiveMoveRange, SIM(ctx, ai), sc) - 1;
        guest_call(ctx, K_BuildMoveCostMap, cost_map, d8, (u32)g_s16(ctx, sc + CARD_ID));
        guest_call(ctx, K_CostMap_ThresholdToRegion, cost_map, reach, range, 1);
    }

    /* the candidate cards: the player's hand cards that are present and whose card-table record
     * has byte 0x8F clear; with none at all, the SC itself */
    u32 n_list = 0;
    for (u32 i = 0; i < 8; i++) {
        const u32 rec = player_rec + PLAYER_HAND_CARDS + i * COMBO_SIZE;
        if (g_s16(ctx, rec + CARD_ID) == -1) continue;
        const u32 ct = guest_call(ctx, K_CardTable_GetRecordById_Thunk, (u32)g_s16(ctx, rec + CARD_TABLE_ID));
        if (g_s8(ctx, ct + CARDTAB_CANDIDATE_BYTE) != 0) continue;
        g_w32(ctx, p_list + 4 * n_list++, rec);
    }
    if (n_list == 0) {
        g_w32(ctx, p_list, guest_call(ctx, K_Sim_GetCardSlot, SIM(ctx, ai), player, 0));
        n_list = 1;
    }

    const s32 cursor = g_s32(ctx, ai + AI_CARD_CURSOR);
    if (cursor >= (s32)n_list) {
        /* ---- all candidates scanned: turn the best choice into the plan step ---- */
        if (g_u32(ctx, best) == 0) {
            guest_call(ctx, K_AI_PlanApproachHunter, ai, step, target);
            return 1;
        }
        const u32 own = guest_call(ctx, K_Sim_GetCardSlot, SIM(ctx, ai), player, 0);
        const bool moves = !(g_s8(ctx, ai + AI_BEST_X) == g_s8(ctx, own + CARD_X) &&
                             g_s8(ctx, ai + AI_BEST_Y) == g_s8(ctx, own + CARD_Y));
        if (moves) {
            g_w32(ctx, step + STEP_ACTION_TYPE, 3);
            g_w32(ctx, step + STEP_COST, g_u32(ctx, ai + AI_BEST_MOVE_COST));
            g_w16(ctx, step + STEP_OWNER16, (u32)g_s16(ctx, ai + AI_PLAYER));
            g_w16(ctx, step + STEP_TARGET_ID, (u32)g_s16(ctx, target));
            g_w32(ctx, step + STEP_KIND, 2);
            guest_call(ctx, K_sprintf, step + STEP_LABEL, K_StrAttack);
            g_w32(ctx, step + STEP_OWNER, (u32)g_s16(ctx, ai + AI_PLAYER));
            g_w32(ctx, step + STEP_SRC_FIELD, 0);
            g_w16(ctx, step + STEP_SRC_ID, (u32)g_s16(ctx, own + CARD_ID));
            g_w32(ctx, step + STEP_X, (u32)g_s8(ctx, ai + AI_BEST_X));
            g_w32(ctx, step + STEP_Y, (u32)g_s8(ctx, ai + AI_BEST_Y));
        } else {
            const u32 bcard = g_u32(ctx, ai + AI_BEST_CARD);
            g_w32(ctx, step + STEP_ACTION_TYPE, 4);
            g_w32(ctx, step + STEP_COST, g_u32(ctx, ai + AI_BEST_ACT_COST));
            g_w16(ctx, step + STEP_OWNER16, (u32)g_s16(ctx, ai + AI_PLAYER));
            g_w16(ctx, step + STEP_TARGET_ID, (u32)g_s16(ctx, target));
            g_w32(ctx, step + STEP_KIND, 3);
            g_w32(ctx, step + STEP_OWNER, (u32)g_s16(ctx, ai + AI_PLAYER));
            g_w32(ctx, step + STEP_SRC_FIELD, (u32)g_s8(ctx, bcard + CARD_FLD1));
            g_w16(ctx, step + STEP_SRC_ID, (u32)g_s16(ctx, bcard + CARD_ID));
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

    /* ---- scan candidate card number `cursor` ---- */
    /* skip a card that may not act (flag or Card_CanAct), but still advance the cursor */
    const u32 card = g_u32(ctx, p_list + (u32)cursor * 4);
    const u32 flags = g_u32(ctx, card + CARD_FLAGS);
    const u32 can_act = guest_call(ctx, K_Card_CanAct, d8, (u32)g_s16(ctx, card + CARD_ID));
    if ((flags & CARD_FLAG_NO_ACT) != 0 || can_act == 0) {
        g_w32(ctx, ai + AI_CARD_CURSOR, g_u32(ctx, ai + AI_CARD_CURSOR) + 1);
        return 0;
    }

    /* the two gates: how many combos are tried (none extra / 1 / 6) */
    const f32 pct = g_f32(ctx, K_FloatGateScale), unit = g_f32(ctx, K_FloatRandScale);
    const f32 limit1 = pct * (f32)WEIGHT(ctx, ai, WT_COMBO_GATE1);
    const f32 roll1 = unit * (f32)(s32)guest_call(ctx, K_rand);
    const bool gate1 = roll1 < limit1;
    f32 limit2 = (f32)WEIGHT(ctx, ai, WT_COMBO_GATE2);
    const u32 chooser = g_u32(ctx, target + STEP_CHOOSER);
    if (chooser == 0 || chooser == 1) limit2 = limit2 + (f32)WEIGHT(ctx, ai, WT_COMBO_GATE2_EXTRA);
    const f32 roll2 = unit * (f32)(s32)guest_call(ctx, K_rand);
    const bool gate2 = roll2 < pct * limit2;
    const u32 max_size = gate1 ? (gate2 ? 6u : 1u) : 0u;

    /* enumerate the card's action combos (cap 10), then the attack combos (cap 5), appended after them */
    g_w32(ctx, p_combo_n, 0);
    g_w32(ctx, sp + STK_ARG9, 10);                             /* 9th argument: the output cap */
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
            g_w16(ctx, action_ctx + 4, (u32)g_s16(ctx, card + CARD_ID));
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
                    /* the team index: t + the index of the team mask of the card's slot owner */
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
                    g_w32(ctx, sp + STK_ARG9, p_score_n);                  /* 9th argument */
                    const s32 score = (s32)guest_call(ctx, K_AI_ScoreHunter_Addr, ai, target, (u32)x, (u32)y,
                                                      (u32)team, card, combo, p_ids);
                    const s32 move_cost = (s32)guest_call(ctx, K_CostMap_Get, cost_map, (u32)x, (u32)y);
                    const s32 total = move_cost + action_cost;
                    if (score <= 0) continue;
                    if (score < g_s32(ctx, ai + AI_BEST_SCORE)) continue;
                    if (score == g_s32(ctx, ai + AI_BEST_SCORE) && total >= g_s32(ctx, ai + AI_BEST_TOTAL)) continue;
                    /* new best choice: record the square, costs, card, combo and target ids */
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

/* port_AI_PlanAttackHunter: PSO3_AI_PlanAttackHunter, see plan_attack_hunter above. r3 = ai, r4 = step, r5 = target. */
void port_AI_PlanAttackHunter(CPUState* ctx) {
    const u32 ai = ctx->gpr[3], step = ctx->gpr[4], target = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, PLAN_FRAME);
    const u32 r = plan_attack_hunter(ctx, sp, ai, step, target);
    port_frame_leave(ctx, PLAN_FRAME);
    ctx->gpr[3] = r;
}
