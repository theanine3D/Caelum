/* ai_b6.c - the Arkz (Ep.III AI "planner") strategy chooser, plan-step dispatcher, combo
 * enumeration and guard step, as readable C on the game's own memory (see port.h for the rules of
 * a port; the semantics are in pso_ep3_ai_scorers.md section 7).
 *
 * The AI context ("ai") is the big per-player planner object. The fields used here:
 *   +0x1C s16  own player index          +0x20 s32  faction flag (0 = recipe row 0x74, else 0x7B)
 *   +0x24 s32  own team                  +0x50 s32  a counter the strategy chooser tests
 *   +0x6C s32  "acting" flag (> 0)       +0x70 u32[] own card list (index 0 = the SC), count +0x94
 *   +0x94 s32  own card count            +0x2DC     weight table (PSO3_AI_GetWeight(ai+0x2DC, id))
 *   +0x730 s32 plan state (0 = pick mode, 1 = run mode)   +0x734 s32 chosen mode
 *   +0x738..   scratch fields (reset by InitFields)       +0x7BC s32 card index
 *   +0x84C     array of 0xB4-byte plan-step records, flag word at +0 of each, count +0xBF8 + +0xBFC
 *   +0xC00 u32 the simulation ("sim") object
 * A plan-step record is 0xB4 bytes (see the PLAN_* offsets below).
 *
 * All callee addresses are file-local constants (other drafts define the same names). */
#include "port.h"

/* ---- callees ---- */
static const u32 K_Sim_GetCardSlot          = PSO3_AI_Sim_GetCardSlot; /* (sim, player index s16, which) -> card slot ptr */
static const u32 K_Sim_PlayerIsTeamZero     = PSO3_AI_Sim_PlayerIsTeamZero; /* (sim, player index) -> 0/1 */
static const u32 K_Sim_GetPlayerTeam        = PSO3_AI_Sim_GetPlayerTeam; /* (sim, player index) -> team */
static const u32 K_Sim_IsValidPlayerIndex   = PSO3_AI_Sim_IsValidPlayerIndex; /* (index) -> bool */
static const u32 K_Sim_GetPlayerField28     = PSO3_AI_Sim_GetPlayerField28; /* (sim, player index) -> s32 */
static const u32 K_Sim_EvalAreaOverlap      = PSO3_AI_Sim_EvalAreaOverlap; /* (sim, x, y, 1, team0) -> overlap count */
static const u32 K_AI_GetWeight             = PSO3_AI_GetWeight; /* (weight table, id) -> s32 */
static const u32 K_AI_Ctx_HasFlag           = PSO3_AI_Ctx_HasFlag; /* (ai, flag) -> bool */
static const u32 K_AI_ApplyContinuityBonus  = PSO3_AI_ApplyPlanContinuityBonus_54_5b; /* (ai, c, s32 scores[2]) */
static const u32 K_AI_ChooseStrategy_44_49  = PSO3_AI_ChooseStrategyArkz_44_49;
static const u32 K_AI_ScoreArkz_4c_51       = PSO3_AI_ScoreArkz_4c_51;
static const u32 K_AI_ChooseStrategy_3a_43  = PSO3_AI_ChooseStrategyArkz_3a_43;
static const u32 K_AI_PlanSetCardArkz       = PSO3_AI_PlanSetCardArkz;
static const u32 K_AI_PlanEscapeArkz        = PSO3_AI_PlanEscapeArkz;
static const u32 K_AI_PlanAttackArkz        = PSO3_AI_PlanAttackArkz;
static const u32 K_AI_SelectPlanModeArkz    = PSO3_AI_SelectPlanModeArkz;
static const u32 K_AI_InitFields            = PSO3_AI_InitFields;
static const u32 K_Obj_GetD8                = PSO3_Obj_GetD8;
static const u32 K_ComboTable_GetEntry      = PSO3_ComboTable_GetEntry;
static const u32 K_ComboRecipe_IsSatisfied  = PSO3_AI_ComboRecipe_IsSatisfied;
static const u32 K_Object_InitFields18      = PSO3_Object_InitFields18;
static const u32 K_CardTable_GetRecordById  = PSO3_CardTable_GetRecordById_Thunk_8022C7C0;
static const u32 K_CardRef_ToDeckCardId     = PSO3_CardRef_ToDeckCardId;
static const u32 K_CardTable_GetRecordById2 = PSO3_CardTable_GetRecordById_Thunk2;
static const u32 K_ActionCtx_PrepareExec    = PSO3_ActionCtx_PrepareExec_801E50A4;
static const u32 K_CardHandle_GetPlayerIdx  = PSO3_CardHandle_GetPlayerIndex_80230910;
static const u32 K_Plan_ComputeActionCost   = PSO3_Plan_ComputeActionCost;
static const u32 K_Action_SumCardStat       = PSO3_Action_SumCardStat;
static const u32 K_AbilityCtx_CondIsSpecial = PSO3_AbilityCtx_CondKindIsSpecial;
static const u32 K_memset                   = SDK_memset;
static const u32 K_sprintf                  = SDK_sprintf;
static const u32 K_AI_GridDistance          = PSO3_AI_GridDistance;
static const u32 K_CostMap_Init             = PSO3_CostMap_Init;
static const u32 K_BuildMoveCostMap         = PSO3_BuildMoveCostMap;
static const u32 K_GridRegion_Init          = PSO3_GridRegion_Init;
static const u32 K_AI_GetEffectiveMoveRange = PSO3_AI_GetEffectiveMoveRange;
static const u32 K_CostMap_ThresholdToRegion = PSO3_CostMap_ThresholdToRegion;
static const u32 K_StructRows_Copy8         = PSO3_StructRows_Copy8;
static const u32 K_GridRegion_ClearBit      = PSO3_GridRegion_ClearBit;
static const u32 K_Card_HasPassThrough      = PSO3_Card_HasPassThroughEffect_80278B78;
static const u32 K_Card_HasEnterOccupied    = PSO3_Card_HasEnterOccupiedAbility;
static const u32 K_Sim_EvaluateMoveWrapper  = PSO3_AI_Sim_EvaluateMoveWrapper;
static const u32 K_GridRegion_TestBit       = PSO3_GridRegion_TestBit;
static const u32 K_GridRegion_DrawLine      = PSO3_GridRegion_DrawLine;
static const u32 K_CostMap_Get              = PSO3_CostMap_Get;

/* ---- AI context offsets ---- */
enum {
    AI_PLAYER      = 0x1C,   /* s16 own player index */
    AI_FACTION     = 0x20,   /* s32 0 = recipe weights from 0x74, else from 0x7B */
    AI_TEAM        = 0x24,   /* s32 own team */
    AI_COUNTER     = 0x50,   /* s32 */
    AI_ACTING      = 0x6C,   /* s32, > 0 = the actor can act */
    AI_CARDS       = 0x70,   /* u32[] own card ptrs, [0] is the SC */
    AI_CARD_COUNT  = 0x94,   /* s32 */
    AI_WEIGHTS     = 0x2DC,  /* weight table */
    AI_PLAN_STATE  = 0x730,  /* s32 0 = choose mode, 1 = run mode */
    AI_PLAN_MODE   = 0x734,  /* s32 chosen mode (0 set card, 1 escape, 3 attack) */
    AI_SCRATCH     = 0x738,  /* scratch fields block (InitFields) */
    AI_CARD_INDEX  = 0x7BC,  /* s32 */
    AI_STEPS       = 0x84C,  /* plan-step records, stride 0xB4, flag word at +0 */
    AI_STEP_STRIDE = 0xB4,
    AI_STEPS_N_A   = 0xBF8,  /* s32 count, summed with the next one */
    AI_STEPS_N_B   = 0xBFC,
    AI_SIM         = 0xC00   /* u32 simulation object */
};

/* ---- plan-step record offsets (what PlanGuardArkz writes) ---- */
enum {
    PLAN_TYPE      = 0x00,   /* u32 action type (3 = move) */
    PLAN_OWNER     = 0x08,   /* s32 owner player index */
    PLAN_SRC_FIELD = 0x0C,   /* s32 source card [+1] */
    PLAN_SRC_ID    = 0x10,   /* s16 source card instance id */
    PLAN_TARGET_X  = 0x74,
    PLAN_TARGET_Y  = 0x78,
    PLAN_MOVE_COST = 0x84,
    PLAN_OWNER16   = 0x88,   /* s16 */
    PLAN_TARGET_ID = 0x8A,   /* s16 */
    PLAN_KIND      = 0x8C,   /* u32 step kind (4 = guard) */
    PLAN_LABEL     = 0x94    /* char[] */
};

/* ---- sim / card slot offsets ---- */
enum {
    SIM_PLAYERS    = 0x10,   /* u32 player record array base, stride 0x175C */
    SIM_BOARD      = 0x14,   /* u32 board descriptor: s16 width at +4, s16 height at +6 */
    SIM_RULES_ROWS = 0x98,   /* rows copied into a region (StructRows_Copy8) */
    PLAYER_STRIDE  = 0x175C,
    PLAYER_SC      = 0x30,   /* the player's Story Character card inside the record */
    PLAYER_SET     = 0x244,  /* first set card (stride 0x4C, up to 8) */
    CARD_STRIDE    = 0x4C,
    CARD_ID        = 0x08,   /* s16 card handle / id, -1 = empty */
    CARD_X         = 0x19,   /* s8 board x */
    CARD_Y         = 0x1A,   /* s8 board y */
    CARD_HP        = 0x1C    /* s8 */
};

/* ---- weight-table ids used by the strategy chooser (PSO3_AI_GetWeight ids) ---- */
enum {
    W_SC_BASE_ACT    = 0x3A,  /* s0: the "act now" score */
    W_SC_BASE_HOLD   = 0x3B,  /* s3: the "hold / stay active" score */
    W_SC_BASE_C      = 0x3C,  /* c: the third score */
    W_SC_ACT_BONUS   = 0x3D,  /* added to s0 when acting and the counter is <= 1 */
    W_SC_FLAG2_BONUS = 0x3E,  /* added to s3 when ctx flag 2 is set */
    W_SC_OVERLAP     = 0x3F,  /* added to s3 when the SC's square overlaps */
    W_SC_LOW_HP      = 0x42,  /* added to c when the SC's HP is far above the team's lowest */
    W_SC_FLAG8_BONUS = 0x43,  /* added to s3 when ctx flag 8 is set */
    W_RECIPE_ROW_A   = 0x74,  /* first of the 5 recipe weight rows (faction flag 0) */
    W_RECIPE_ROW_B   = 0x7B   /* first of the 5 recipe weight rows (faction flag != 0) */
};

/* ---- combo record (0x4C bytes, written by EnumerateAttackCombos) ---- */
enum {
    COMBO_CARDS    = 0x00,   /* u32[] matched card ptrs */
    COMBO_SUM_STAT = 0x30,   /* s32 Action_SumCardStat result */
    COMBO_COUNT    = 0x34,   /* s32 number of cards */
    COMBO_COST     = 0x38,   /* s32 action cost */
    COMBO_FLAGS    = 0x3C,   /* u32 OR of the cards' CARD_FLAGS */
    COMBO_SPECIAL  = 0x40,   /* "special" cond kind */
    COMBO_VALID    = 0x44,   /* s32 1 = valid */
    COMBO_TAG      = 0x48,   /* s32 recipe tag (0x19) */
    COMBO_TAG_VALUE = 0x19
};

/* ---- recipe / card-table record / action description offsets ---- */
enum {
    RECIPE_ID_LIST   = 0x10,  /* u32 ptr: s16 count, then s16 card ids */
    CARDREC_KIND     = 0x44,  /* u8 card record kind (4 = action card) */
    CARDREC_ACTION   = 4,
    CARD_FLAGS       = 0x28,  /* u32 card flag word */
    ACT_OWNER        = 0x00,  /* s16 owner player index */
    ACT_CARD_ID      = 0x04,  /* s16 acting card id */
    ACT_USED_CARDS   = 0x50   /* s16[] ids of the used cards */
};

/* ---- GuardArkz: move-cost-map modes and limits ---- */
enum {
    MOVE_MODE_PASS_THROUGH = 1,
    MOVE_MODE_ENTER_OCCUPIED = 2,
    MOVE_MODE_REACHABLE = 3,
    MOVE_COST_LIMIT = 0x7F,   /* max cost threshold of the enemy cost map */
    STEP_TYPE_MOVE = 3,
    STEP_KIND_GUARD = 4
};

static inline u32 cardslot(CPUState* ctx, u32 ai) {
    return guest_call(ctx, K_Sim_GetCardSlot, g_u32(ctx, ai + AI_SIM), (u32)g_s16(ctx, ai + AI_PLAYER), 0);
}
static inline s32 weight(CPUState* ctx, u32 ai, u32 id) {
    return (s32)guest_call(ctx, K_AI_GetWeight, ai + AI_WEIGHTS, id);
}

/* PSO3_AI_ChooseStrategyArkz_3a_43 (original 0x8025CC90, 159 instructions).
 * The Arkz strategy chooser for the case where the planner's own card is the SC. Three scores
 * from the weight table: s0 = w[0x3A] (+w[0x3D] when the acting flag is set and the counter at
 * +0x50 is <= 1), s3 = w[0x3B] (+w[0x3F] if the SC's square overlaps, +w[0x3E] / +w[0x43] when
 * ctx flags 2 / 8 are set, all only while "active"), c = w[0x3C] (+w[0x42] when the SC's HP is
 * >= 10 above the lowest HP among the own team's SC slots). ApplyPlanContinuityBonus then
 * adjusts s0/s3 (a guest-stack pair). Result 0 when the acting flag is set and s0 >= s3, c;
 * 1 when "active" (card count > 0 and card list[0] is the SC slot) and s3 >= s0, c; else 5.
 * Args: r3 = ai ctx, r4 = unused, r5 = context passed on to the bonus.
 * (The weight 0x40 branch of the original is unreachable and omitted.) */
void port_AI_ChooseStrategyArkz_3a_43(CPUState* ctx) {
    const u32 ai = ctx->gpr[3], c_arg = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x50);
    enum { S0 = 8, S3 = 0xC };                         /* the two guest-stack scores */

    const u32 slot = cardslot(ctx, ai);                /* own SC card slot */
    const u32 sim = g_u32(ctx, ai + AI_SIM);
    const u32 team0 = guest_call(ctx, K_Sim_PlayerIsTeamZero, sim, (u32)g_s16(ctx, ai + AI_PLAYER));

    /* actor_self: the acting flag is positive */
    const int actor_self = g_s32(ctx, ai + AI_ACTING) > 0;
    /* active: more than 0 own cards and card list[0] is the SC slot */
    int active = (g_s32(ctx, ai + AI_CARD_COUNT) > 0 && g_u32(ctx, ai + AI_CARDS) == slot);

    s32 s0 = weight(ctx, ai, W_SC_BASE_ACT);
    s32 s3 = weight(ctx, ai, W_SC_BASE_HOLD);
    s32 c  = weight(ctx, ai, W_SC_BASE_C);
    if (actor_self && (s32)((u32)g_s32(ctx, ai + AI_COUNTER) - 1u) <= 0)
        s0 += weight(ctx, ai, W_SC_ACT_BONUS);

    if (active) {
        s32 ov = (s32)guest_call(ctx, K_Sim_EvalAreaOverlap, sim,
                                 (u32)g_s8(ctx, slot + CARD_X), (u32)g_s8(ctx, slot + CARD_Y), 1, team0);
        if (ov >= 1) s3 += weight(ctx, ai, W_SC_OVERLAP);
        if (guest_call(ctx, K_AI_Ctx_HasFlag, ai, 2)) s3 += weight(ctx, ai, W_SC_FLAG2_BONUS);
        if (guest_call(ctx, K_AI_Ctx_HasFlag, ai, 8)) s3 += weight(ctx, ai, W_SC_FLAG8_BONUS);
    }

    /* the lowest HP of the SC slots of the own team's players */
    {
        s32 own_hp = g_s8(ctx, slot + CARD_HP), lowest = 1000;
        for (s32 i = 0; i < 4; i++) {
            s32 team = (s32)guest_call(ctx, K_Sim_GetPlayerTeam, g_u32(ctx, ai + AI_SIM), (u32)i);
            if ((s32)team0 == team) {
                u32 other = guest_call(ctx, K_Sim_GetCardSlot, g_u32(ctx, ai + AI_SIM), (u32)i, 0);
                s32 hp = g_s8(ctx, other + CARD_HP);
                if (lowest > hp) lowest = hp;
            }
        }
        if (own_hp - lowest >= 10) c += weight(ctx, ai, W_SC_LOW_HP);
    }

    g_w32(ctx, sp + S0, (u32)s0);
    g_w32(ctx, sp + S3, (u32)s3);
    guest_call(ctx, K_AI_ApplyContinuityBonus, ai, c_arg, sp + S0);
    s0 = g_s32(ctx, sp + S0);
    s3 = g_s32(ctx, sp + S3);

    {
        int win_first  = actor_self && s0 >= s3 && s0 >= c;
        int win_second = active && s3 >= s0 && s3 >= c;
        ctx->gpr[3] = win_first ? 0u : (win_second ? 1u : 5u);
    }
    port_frame_leave(ctx, 0x50);
}

/* PSO3_AI_SelectPlanModeArkz (original 0x8025CF0C, 50 instructions).
 * Picks the plan mode: if the player in `step` (s16 at +0) is the own SC slot's card, use the
 * 3a_43 chooser; otherwise by the step's kind word (+4): 0 or 2 -> chooser 44_49, 1 or 3 ->
 * ScoreArkz_4c_51, anything else -> mode 5.
 * Args: r3 = ai ctx, r4 = pass-through, r5 = step. Result: r3 = mode. */
void port_AI_SelectPlanModeArkz(CPUState* ctx) {
    const u32 ai = ctx->gpr[3], a4 = ctx->gpr[4], step = ctx->gpr[5];
    const u32 slot = cardslot(ctx, ai);
    u32 result = 5;
    if (g_s16(ctx, step) == g_s16(ctx, slot + CARD_ID)) {
        result = guest_call(ctx, K_AI_ChooseStrategy_3a_43, ai, a4, step);
    } else {
        const s32 kind = g_s32(ctx, step + 4);
        if (kind == 0 || kind == 2)      result = guest_call(ctx, K_AI_ChooseStrategy_44_49, ai, a4, step);
        else if (kind == 1 || kind == 3) result = guest_call(ctx, K_AI_ScoreArkz_4c_51, ai, a4, step);
    }
    ctx->gpr[3] = result;
}

/* PSO3_AI_PlanStep_ModeB (original 0x8025CFD4, 41 instructions).
 * One tick of the plan state machine. State 0: choose the mode (SelectPlanModeArkz) and store it
 * at +0x734, switch to state 1, return 0. State 1: run the chosen mode - 0 set card, 1 escape
 * (both return "done" = 1), 3 attack (returns its result), other = 1. Other states return 0.
 * Args: r3 = ai ctx, r4/r5 pass-through. Result: r3 = done flag. */
void port_AI_PlanStep_ModeB(CPUState* ctx) {
    const u32 ai = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5];
    u32 done = 0;
    const s32 state = g_s32(ctx, ai + AI_PLAN_STATE);
    if (state == 0) {
        g_w32(ctx, ai + AI_PLAN_MODE, guest_call(ctx, K_AI_SelectPlanModeArkz, ai, a4, a5));
        g_w32(ctx, ai + AI_PLAN_STATE, 1);
    } else if (state == 1) {
        const s32 mode = g_s32(ctx, ai + AI_PLAN_MODE);
        if (mode == 0) {
            guest_call(ctx, K_AI_PlanSetCardArkz, ai, a4, a5);
            done = 1;
        } else if (mode == 1) {
            guest_call(ctx, K_AI_PlanEscapeArkz, ai, a4, a5);
            done = 1;
        } else if (mode == 3) {
            done = guest_call(ctx, K_AI_PlanAttackArkz, ai, a4, a5);
        } else {
            done = 1;
        }
    }
    ctx->gpr[3] = done;
}

/* PSO3_AI_ResetStateAlt (original 0x8025D078, 16 instructions).
 * Back to plan state 0, clear the scratch fields (+0x738, via InitFields) and the card index.
 * Args: r3 = ai ctx. Result: r3 = InitFields' return value. */
void port_AI_ResetStateAlt(CPUState* ctx) {
    const u32 ai = ctx->gpr[3];
    g_w32(ctx, ai + AI_PLAN_STATE, 0);
    ctx->gpr[3] = guest_call(ctx, K_AI_InitFields, ai + AI_SCRATCH);
    g_w32(ctx, ai + AI_CARD_INDEX, 0);
}

/* PSO3_AI_EnumerateAttackCombos (original 0x8025D0B8, 177 instructions).
 * Walks the 5 recipe weights (row 0x74 + i, or 0x7B + i when the faction flag is set), looks the
 * weight value up in the combo table, and for every recipe whose card requirements are met by the
 * candidate cards appends a 0x4C-byte combo record to `out`:
 *   +0x00 card ptrs (4 each), +0x30 sum stat, +0x34 card count, +0x38 action cost, +0x3C OR of the
 *   cards' [+0x28] flags, +0x40 "special" cond kind, +0x44 = 1 (valid), +0x48 = 0x19 (recipe tag).
 * A combo costing more than `budget` is dropped. Nothing is enumerated when `guard` <= 0.
 * Args: r3 = ai ctx, r4 = acting card, r5 = candidate card ptr array, r6 = candidate count (s32),
 *       r7 = budget (s32), r8 = output combo records, r9 = output count (s32*, set to 0 first),
 *       r10 = guard (s32). Result: r3 unspecified (a leftover of the last callee). */
void port_AI_EnumerateAttackCombos(CPUState* ctx) {
    const u32 ai = ctx->gpr[3], actor = ctx->gpr[4], cands = ctx->gpr[5];
    const s32 ncand = (s32)ctx->gpr[6];
    const u32 out_count_ptr = ctx->gpr[9];
    u32 out = ctx->gpr[8];
    const u32 sp = port_frame_enter(ctx, 0xE0);
    enum { L_BUDGET = 8, L_GUARD = 0xC, L_COSTOUT = 0x10, L_USED = 0x14, L_ACTION = 0x2C };

    g_w32(ctx, sp + L_BUDGET, ctx->gpr[7]);
    g_w32(ctx, sp + L_GUARD, ctx->gpr[10]);
    g_w32(ctx, out_count_ptr, 0);

    const u32 obj = guest_call(ctx, K_Obj_GetD8, g_u32(ctx, ai + AI_SIM));
    const u32 base = g_s32(ctx, ai + AI_FACTION) == 0 ? W_RECIPE_ROW_A : W_RECIPE_ROW_B;

    for (u32 row = 0; row < 5; row++) {
        if (g_s32(ctx, sp + L_GUARD) <= 0) break;       /* re-tested every row, as the original */

        const u32 wv = guest_call(ctx, K_AI_GetWeight, ai + AI_WEIGHTS, base + row);
        const u32 recipe = guest_call(ctx, K_ComboTable_GetEntry, wv);
        if (!recipe) continue;
        if (!guest_call(ctx, K_ComboRecipe_IsSatisfied, obj, (u32)g_s16(ctx, ai + AI_PLAYER), 1,
                        (u32)g_s16(ctx, actor + CARD_ID), recipe, 4))
            continue;

        guest_call(ctx, K_Object_InitFields18, out);

        /* the recipe's id list: s16 count, then the base card id (dropped unless it is an
         * action card, record+0x44 == 4), then the s16 card ids */
        const u32 list = g_u32(ctx, recipe + RECIPE_ID_LIST);
        u32 ids = list + 2;
        s32 count = g_s16(ctx, list);
        {
            const u32 base_rec = guest_call(ctx, K_CardTable_GetRecordById, (u32)g_s16(ctx, list + 2));
            if (g_u8(ctx, base_rec + CARDREC_KIND) != CARDREC_ACTION) { ids += 2; count -= 1; }
        }

        /* match each recipe id to a not-yet-used candidate card, in candidate order */
        guest_call(ctx, K_memset, sp + L_USED, 0, 0x18);
        s32 matched = 0;
        u32 out_off = 0;
        for (s32 slot = 0; slot < count; slot++) {
            for (s32 ci = 0; ci < ncand; ci++) {
                const u32 card = g_u32(ctx, cands + (u32)ci * 4);
                const u32 deck_id = guest_call(ctx, K_CardRef_ToDeckCardId, (u32)g_s16(ctx, card + CARD_ID));
                const u32 used = sp + L_USED + (u32)ci * 4;
                if (g_u32(ctx, used) == 0 &&
                    (int16_t)deck_id == (int16_t)g_s16(ctx, ids + (u32)slot * 2)) {
                    g_w32(ctx, used, 1);
                    matched++;
                    g_w32(ctx, out + out_off, card);
                    out_off += 4;
                }
            }
        }
        if (matched != count) continue;
        g_w32(ctx, out + COMBO_COUNT, (u32)count);

        /* walk the matched cards (the thunk's result only decides which one is carried forward) */
        {
            u32 prev = actor;
            for (s32 i = 0; i < g_s32(ctx, out + COMBO_COUNT); i++) {
                const u32 c = g_u32(ctx, out + (u32)i * 4);
                if (guest_call(ctx, K_CardTable_GetRecordById2, prev, c)) prev = c;
            }
        }

        /* build the action description on the guest stack and price it */
        guest_call(ctx, K_ActionCtx_PrepareExec, sp + L_ACTION);
        g_w16(ctx, sp + L_ACTION + ACT_OWNER, guest_call(ctx, K_CardHandle_GetPlayerIdx, (u32)g_s16(ctx, actor + CARD_ID)));
        g_w16(ctx, sp + L_ACTION + ACT_CARD_ID, (u32)g_s16(ctx, actor + CARD_ID));
        for (s32 i = 0; i < g_s32(ctx, out + COMBO_COUNT); i++) {
            const u32 c = g_u32(ctx, out + (u32)i * 4);
            g_w16(ctx, sp + L_ACTION + ACT_USED_CARDS + (u32)i * 2, (u32)g_s16(ctx, c + CARD_ID));
        }
        const s32 cost = (s32)guest_call(ctx, K_Plan_ComputeActionCost, obj, sp + L_ACTION, 1, sp + L_COSTOUT);
        if (cost > g_s32(ctx, sp + L_BUDGET)) continue;

        g_w32(ctx, out + COMBO_COST, (u32)cost);
        g_w32(ctx, out + COMBO_SUM_STAT, guest_call(ctx, K_Action_SumCardStat, obj, sp + L_ACTION));
        g_w32(ctx, out + COMBO_VALID, 1);
        g_w32(ctx, out + COMBO_SPECIAL, guest_call(ctx, K_AbilityCtx_CondIsSpecial, obj, sp + L_ACTION));
        for (s32 i = 0; i < g_s32(ctx, out + COMBO_COUNT); i++) {
            const u32 c = g_u32(ctx, out + (u32)i * 4);
            g_w32(ctx, out + COMBO_FLAGS, g_u32(ctx, out + COMBO_FLAGS) | g_u32(ctx, c + CARD_FLAGS));
        }
        g_w32(ctx, out + COMBO_TAG, COMBO_TAG_VALUE);
        out += CARD_STRIDE;                             /* next combo record (0x4C) */
        g_w32(ctx, out_count_ptr, g_u32(ctx, out_count_ptr) + 1);
    }
    port_frame_leave(ctx, 0xE0);
}

/* PSO3_AI_CheckAnyFlag (original 0x8025D37C, 16 instructions).
 * True when any of the first (count A + count B) plan-step records (0xB4 bytes each, from +0x84C)
 * has its first word equal to 1. Args: r3 = ai ctx. Result: r3 = 0/1.
 * (Loops count A + count B times; a garbage count walks past the structure.) */
void port_AI_CheckAnyFlag(CPUState* ctx) {
    const u32 ai = ctx->gpr[3];
    const s32 n = (s32)((u32)g_s32(ctx, ai + AI_STEPS_N_A) + (u32)g_s32(ctx, ai + AI_STEPS_N_B));
    u32 result = 0;
    if (n > 0) {
        u32 off = 0;
        for (u32 i = 0; i < (u32)n; i++, off += AI_STEP_STRIDE) {
            if (g_s32(ctx, ai + AI_STEPS + off) == 1) { result = 1; break; }
        }
    }
    ctx->gpr[3] = result;
}

/* PSO3_AI_PlanGuardArkz (original 0x8025D3BC, 302 instructions).
 * When the AI has more than one own card: find the enemy card nearest to the own SC (over the
 * enemy teams' SCs and, if their field28 == 1, their set cards; ties keep the last), then the own
 * non-SC card nearest to that enemy. Build the own card's move-cost map and reachable region, the
 * enemy's move-cost map, and a line region from the enemy to the own SC; among squares on the line
 * that the own card can reach, take the one with the lowest enemy cost (the update is skipped only
 * when the best so far has an own cost > 0 and this square's enemy cost is higher). If a square was
 * found and it is not where the own card already stands, write a "guard" move step into `step`
 * (type 3, kind 4, label "guard", target x/y, own move cost).
 * Args: r3 = ai ctx, r4 = plan-step record to fill, r5 = context (s16 at +0 = target card id).
 * No result. Callees only fill guest scratch, the single host-visible effect is the step write. */
void port_AI_PlanGuardArkz(CPUState* ctx) {
    const u32 ai = ctx->gpr[3], step = ctx->gpr[4], c_arg = ctx->gpr[5];
    if (g_s32(ctx, ai + AI_CARD_COUNT) <= 1) return;

    const u32 sp = port_frame_enter(ctx, 0x370);
    enum { R_LINE = 0x08, R_REACH_ENEMY = 0x48, R_AVOID = 0x88, R_REACH_OWN = 0xC8,
           L_CANDS = 0x108, M_ENEMY = 0x12C, M_OWN = 0x22C };
    const u32 slot = cardslot(ctx, ai);                  /* own SC */

    /* 1. the enemy card nearest to the own SC */
    u32 enemy = 0;
    s32 best = 0;
    for (s32 p = 0; p < 4; p++) {
        if (!guest_call(ctx, K_Sim_IsValidPlayerIndex, (u32)p)) continue;
        if (g_s32(ctx, ai + AI_TEAM) == (s32)guest_call(ctx, K_Sim_GetPlayerTeam, g_u32(ctx, ai + AI_SIM), (u32)p))
            continue;                                    /* a team mate */
        s32 n = 1;
        const u32 player = g_u32(ctx, g_u32(ctx, ai + AI_SIM) + SIM_PLAYERS) + (u32)p * PLAYER_STRIDE;
        g_w32(ctx, sp + L_CANDS, player + PLAYER_SC);
        if ((s32)guest_call(ctx, K_Sim_GetPlayerField28, g_u32(ctx, ai + AI_SIM), (u32)p) == 1) {
            u32 card = player + PLAYER_SET;
            for (int k = 0; k < 8; k++, card += CARD_STRIDE) {
                if (g_s16(ctx, card + CARD_ID) == -1) break;
                g_w32(ctx, sp + L_CANDS + (u32)n * 4, card);
                n++;
            }
        }
        for (s32 i = 0; i < n; i++) {
            const u32 cand = g_u32(ctx, sp + L_CANDS + (u32)i * 4);
            if (g_s16(ctx, cand + CARD_ID) == -1) break;
            s32 d = (s32)guest_call(ctx, K_AI_GridDistance, (u32)g_s8(ctx, cand + CARD_X), (u32)g_s8(ctx, cand + CARD_Y),
                                    (u32)g_s8(ctx, slot + CARD_X), (u32)g_s8(ctx, slot + CARD_Y));
            if (enemy == 0 || d <= best) { best = d; enemy = cand; }
        }
    }
    if (enemy == 0) { port_frame_leave(ctx, 0x370); return; }

    /* 2. the own non-SC card nearest to that enemy (the distance carries over from step 1) */
    u32 own = 0;
    for (s32 i = 1; i < g_s32(ctx, ai + AI_CARD_COUNT); i++) {
        const u32 card = g_u32(ctx, ai + AI_CARDS + (u32)i * 4);
        s32 d = (s32)guest_call(ctx, K_AI_GridDistance, (u32)g_s8(ctx, card + CARD_X), (u32)g_s8(ctx, card + CARD_Y),
                                (u32)g_s8(ctx, enemy + CARD_X), (u32)g_s8(ctx, enemy + CARD_Y));
        if (own == 0 || d <= best) { best = d; own = card; }
    }
    if (own == 0) { port_frame_leave(ctx, 0x370); return; }

    /* 3. the own card's reach: move-cost map thresholded by its move range */
    guest_call(ctx, K_CostMap_Init, sp + M_OWN, 0);
    guest_call(ctx, K_BuildMoveCostMap, sp + M_OWN,
               guest_call(ctx, K_Obj_GetD8, g_u32(ctx, ai + AI_SIM)), (u32)g_s16(ctx, own + CARD_ID));
    guest_call(ctx, K_GridRegion_Init, sp + R_REACH_OWN, 0);
    {
        const u32 range = guest_call(ctx, K_AI_GetEffectiveMoveRange, g_u32(ctx, ai + AI_SIM), own);
        guest_call(ctx, K_CostMap_ThresholdToRegion, sp + M_OWN, sp + R_REACH_OWN, range, 1);
    }

    /* 4. squares the enemy may not enter (the rows block) minus the own card's square */
    guest_call(ctx, K_GridRegion_Init, sp + R_AVOID, 0);
    guest_call(ctx, K_StructRows_Copy8, sp + R_AVOID, g_u32(ctx, ai + AI_SIM) + SIM_RULES_ROWS);
    guest_call(ctx, K_GridRegion_ClearBit, sp + R_AVOID, (u32)g_s8(ctx, own + CARD_X), (u32)g_s8(ctx, own + CARD_Y));

    /* 5. the enemy's cost map over that region, then its reach */
    guest_call(ctx, K_CostMap_Init, sp + M_ENEMY, 0);
    guest_call(ctx, K_GridRegion_Init, sp + R_REACH_ENEMY, 0);
    {
        const u32 obj = guest_call(ctx, K_Obj_GetD8, g_u32(ctx, ai + AI_SIM));
        u32 mode = 0;                                    /* 1 = pass-through, 2 = may enter occupied */
        if (guest_call(ctx, K_Card_HasPassThrough, obj, (u32)g_s16(ctx, own + CARD_ID))) mode = MOVE_MODE_PASS_THROUGH;
        else if (guest_call(ctx, K_Card_HasEnterOccupied, obj, (u32)g_s16(ctx, own + CARD_ID))) mode = MOVE_MODE_ENTER_OCCUPIED;

        const u32 ex = (u32)g_s8(ctx, enemy + CARD_X), ey = (u32)g_s8(ctx, enemy + CARD_Y);
        guest_call(ctx, K_Sim_EvaluateMoveWrapper, sp + M_ENEMY, ex, ey, MOVE_COST_LIMIT, sp + R_AVOID,
                   g_u32(ctx, ai + AI_SIM), mode);
        guest_call(ctx, K_CostMap_ThresholdToRegion, sp + M_ENEMY, sp + R_REACH_ENEMY, MOVE_COST_LIMIT, 0);
        if (guest_call(ctx, K_GridRegion_TestBit, sp + R_REACH_ENEMY,
                       (u32)g_s8(ctx, own + CARD_X), (u32)g_s8(ctx, own + CARD_Y))) {
            /* the enemy can reach the own card's square: redo the map with mode 3 */
            guest_call(ctx, K_Sim_EvaluateMoveWrapper, sp + M_ENEMY, ex, ey, MOVE_COST_LIMIT, sp + R_AVOID,
                       g_u32(ctx, ai + AI_SIM), MOVE_MODE_REACHABLE);
        }
    }

    /* 6. the line enemy -> own SC; choose the best square on it that the own card can reach */
    guest_call(ctx, K_GridRegion_Init, sp + R_LINE, 0);
    guest_call(ctx, K_GridRegion_DrawLine, sp + R_LINE, (u32)g_s8(ctx, enemy + CARD_X), (u32)g_s8(ctx, enemy + CARD_Y),
               (u32)g_s8(ctx, slot + CARD_X), (u32)g_s8(ctx, slot + CARD_Y));

    const u32 board = g_u32(ctx, g_u32(ctx, ai + AI_SIM) + SIM_BOARD);
    const s32 width = g_s16(ctx, board + 4), height = g_s16(ctx, board + 6);
    int found = 0;
    s32 own_cost = 0, enemy_cost = 0, best_x = 0, best_y = 0;
    for (s32 y = 0; y < height; y++) {
        for (s32 x = 0; x < width; x++) {
            if (!guest_call(ctx, K_GridRegion_TestBit, sp + R_LINE, (u32)x, (u32)y)) continue;
            if (!guest_call(ctx, K_GridRegion_TestBit, sp + R_REACH_OWN, (u32)x, (u32)y)) continue;
            const s32 ec = (s32)guest_call(ctx, K_CostMap_Get, sp + M_ENEMY, (u32)x, (u32)y);
            if (own_cost > 0 && ec > enemy_cost) continue;
            found = 1;
            const s32 oc = (s32)guest_call(ctx, K_CostMap_Get, sp + M_OWN, (u32)x, (u32)y);
            enemy_cost = ec;
            own_cost = oc;
            best_x = x;
            best_y = y;
        }
    }

    const int moved = !(g_s8(ctx, own + CARD_X) == best_x && g_s8(ctx, own + CARD_Y) == best_y);
    if (found && moved) {
        g_w32(ctx, step + PLAN_TYPE, STEP_TYPE_MOVE);
        g_w32(ctx, step + PLAN_MOVE_COST, (u32)own_cost);
        g_w16(ctx, step + PLAN_OWNER16, (u32)g_s16(ctx, ai + AI_PLAYER));
        g_w16(ctx, step + PLAN_TARGET_ID, (u32)g_s16(ctx, c_arg));
        g_w32(ctx, step + PLAN_KIND, STEP_KIND_GUARD);
        guest_call(ctx, K_sprintf, step + PLAN_LABEL, G_STR_GUARD);   /* "guard" */
        g_w32(ctx, step + PLAN_OWNER, (u32)g_s16(ctx, ai + AI_PLAYER));
        g_w16(ctx, step + PLAN_SRC_ID, (u32)g_s16(ctx, own + CARD_ID));
        g_w32(ctx, step + PLAN_SRC_FIELD, (u32)g_s8(ctx, own + 1));
        g_w32(ctx, step + PLAN_TARGET_X, (u32)best_x);
        g_w32(ctx, step + PLAN_TARGET_Y, (u32)best_y);
    }
    port_frame_leave(ctx, 0x370);
}
