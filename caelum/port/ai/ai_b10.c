/* ai_b10.c - readable ports of the PSO Ep.III AI planner (0x80260480 - 0x80260D34):
 * the HUNTER side of the candidate builder, strategy choosers and plan-step state machine. Each
 * function is the mirror of an Arkz function in hand_ai_b4 .. b7; where the Hunter one differs
 * (weight ids, kinds, thresholds, a missing call) the difference is stated in its comment.
 *
 * "ai" is the planner's context object (the `this` of every function here). Offsets (file-local):
 *   +0x1C s16 own player index         +0x24 s32 own team
 *   +0x50 s32 live-card tier counter   +0x6C s32 "acting" count (> 0 = has something to do)
 *   +0x70 u32[] own card list, count at +0x94
 *   +0x98 candidate entries, 16 bytes each {s16 card id, u32 kind, s32 score}; count at +0x2D8
 *   +0x2DC weight set  (PSO3_AI_GetWeight(ai + 0x2DC, id))
 *   +0x730 plan state (0 = choose a mode, 1 = run it)   +0x734 chosen mode
 *   +0x738.. scratch block (reset by InitFields)       +0x7BC card cursor
 *   +0xC00 simulation object ("sim")
 */
#include "port.h"

/* ---- AI context offsets ---- */
enum {
    HB10_PLAYER = 0x1C,        /* s16: own player index */
    HB10_TEAM = 0x24,          /* s32: own team */
    HB10_TIER = 0x50,          /* s32: live-card tier counter */
    HB10_ACTING = 0x6C,        /* s32: > 0 means the AI has cards to act with */
    HB10_CARDS = 0x70,         /* u32[]: own card slot pointers */
    HB10_CARD_COUNT = 0x94,    /* s32 */
    HB10_CAND_LIST = 0x98,     /* candidate entries start here */
    HB10_CAND_COUNT = 0x2D8,   /* u32: candidate entries written so far */
    HB10_WEIGHTS = 0x2DC,      /* the weight set object */
    HB10_PLAN_STATE = 0x730,   /* s32: 0 choose mode, 1 run mode */
    HB10_PLAN_MODE = 0x734,    /* s32: chosen mode (0 set card, 1 escape, 3 attack, 5 none) */
    HB10_SCRATCH = 0x738,      /* scratch block cleared by InitFields */
    HB10_CARD_CURSOR = 0x7BC,  /* s32 */
    HB10_SIM = 0xC00,          /* pointer to the simulation object */

    HB10_CAND_SIZE = 16,       /* candidate entry: +0 s16 card id, +4 u32 kind, +8 s32 score */
    HB10_CAND_KIND = 4,
    HB10_CAND_SCORE = 8,
};

/* ---- card slot / sim / candidate / plan-step fields ---- */
enum {
    HB10_SLOT_FLD1 = 0x01,     /* s8 */
    HB10_SLOT_ID = 0x08,       /* s16 card id */
    HB10_SLOT_X = 0x19,        /* s8 grid x */
    HB10_SLOT_Y = 0x1A,        /* s8 grid y */
    HB10_SLOT_HP = 0x1C,       /* s8 */
    HB10_SLOT_FLAGS = 0x24,    /* u32: bit 0x2 = the player is out of play */

    HB10_SIM_BOARD = 0x14,     /* sim -> board (s16 width at +4, s16 height at +6) */
    HB10_SIM_REGIONS = 0x18,   /* sim + 0x18 + (team0 << 6): per-team 64-byte grid region */
    HB10_SIM_BLOCK = 0x98,     /* sim + 0x98: blocked-squares region rows */

    HB10_REQ_CARD = 0x00,      /* s16: card id of the request / target record */
    HB10_REQ_KIND = 0x04,      /* s32: request kind (0..3) */
    HB10_REQ_PRIORITY = 0x08,  /* s32 */

    HB10_STEP_TYPE = 0x00,     /* u32: 3 = move */
    HB10_STEP_OWNER = 0x08,    /* u32 */
    HB10_STEP_SRC_FIELD = 0x0C,/* u32: card[+1] */
    HB10_STEP_SRC_ID = 0x10,   /* u16: card id */
    HB10_STEP_X = 0x74,        /* u32 */
    HB10_STEP_Y = 0x78,        /* u32 */
    HB10_STEP_COST = 0x84,     /* u32 */
    HB10_STEP_OWNER16 = 0x88,  /* u16 */
    HB10_STEP_TARGET = 0x8A,   /* u16 */
    HB10_STEP_KIND = 0x8C,     /* u32: 3 = approach */
    HB10_STEP_LABEL = 0x94,    /* char[] */
};

/* ---- guest stack slots (sp + offset) and board fields ---- */
enum {
    STK_SCORE0 = 0x08,         /* choosers: score array {s0, s1 / s3} passed to the continuity bonus */
    STK_SCORE1 = 0x0C,         /* 37_3d: second score (s1) */
    STK_SCORE3 = 0x14,         /* 46_4b / 3e_43: fourth score slot (s3) */
    STK_AREA_HIT = 0x1C,       /* 3e_43: grid region, overlap with the team region */
    STK_AREA_RADIUS = 0x5C,    /* 3e_43: grid region, radius-1 square around the card */
    STK_TARGET_Y = 0x08,       /* PlanApproach: target square y (written by GetCardGridPos) */
    STK_TARGET_X = 0x0C,       /* PlanApproach: target square x */
    STK_FLOOD = 0x10,          /* PlanApproach: grid region, squares with a finite cost */
    STK_BLOCKED = 0x50,        /* PlanApproach: grid region, blocked squares */
    STK_REACH = 0x90,          /* PlanApproach: grid region, squares the card can step to */
    STK_COST_TARGET = 0xD0,    /* PlanApproach: cost map, every square to the target */
    STK_COST_OWN = 0x1D0,      /* PlanApproach: cost map, the card's own move cost */

    BOARD_WIDTH = 4,           /* board: s16 width */
    BOARD_HEIGHT = 6,          /* board: s16 height */
};

/* ---- game functions called ---- */
static const u32 K_HB10_Sim_GetCardSlot = PSO3_AI_Sim_GetCardSlot;       /* (sim, player, index) -> card slot */
static const u32 K_HB10_Sim_FindCardSlotById = PSO3_AI_Sim_FindCardSlotById;  /* (sim, card id) -> card slot */
static const u32 K_HB10_Sim_GetPlayerTeam = PSO3_AI_Sim_GetPlayerTeam;     /* (sim, player) -> team or -1 */
static const u32 K_HB10_Sim_GetPlayerField28 = PSO3_AI_Sim_GetPlayerField28;  /* (sim, player) -> 0 / 1 / .. */
static const u32 K_HB10_Sim_PlayerIsTeamZero = PSO3_AI_Sim_PlayerIsTeamZero;  /* (sim, player) -> 0 / 1 */
static const u32 K_HB10_Sim_EvalAreaOverlap = PSO3_AI_Sim_EvalAreaOverlap;   /* (sim, x, y, 1, team0) -> count */
static const u32 K_HB10_Sim_GetCardGridPos = PSO3_AI_Sim_GetCardGridPos_Thunk;    /* (sim, card id, &x, &y) */
static const u32 K_HB10_GetEffectiveMoveRange = PSO3_AI_GetEffectiveMoveRange; /* (sim, card) -> range */
static const u32 K_HB10_GetWeight = PSO3_AI_GetWeight;             /* (weights, id) -> weight */
static const u32 K_HB10_Ctx_HasFlag = PSO3_AI_Ctx_HasFlag;           /* (ai, flag) -> bool */
static const u32 K_HB10_ApplyContinuityBonus = PSO3_AI_ApplyPlanContinuityBonus_54_5b;  /* (ai, request, s32 scores[]) */
static const u32 K_HB10_GridDistance = PSO3_AI_GridDistance;          /* (x1, y1, x2, y2) -> steps */
static const u32 K_HB10_CardHandle_GetPlayerIndex = PSO3_CardHandle_GetPlayerIndex_b; /* (card id) -> player */
static const u32 K_HB10_GridRegion_Init = PSO3_GridRegion_Init;
static const u32 K_HB10_GridRegion_BuildRadius = PSO3_GridRegion_BuildRadius; /* (region, x, y, radius) */
static const u32 K_HB10_GridRegion_Intersect = PSO3_GridRegion_Intersect;   /* (dst, a, b) */
static const u32 K_HB10_GridRegion_PopCount = PSO3_GridRegion_PopCount;
static const u32 K_HB10_GridRegion_TestBit = PSO3_GridRegion_TestBit;     /* (region, x, y) */
static const u32 K_HB10_GridRegion_ClearBit = PSO3_GridRegion_ClearBit;    /* (region, x, y) */
static const u32 K_HB10_StructRows_Copy8 = PSO3_StructRows_Copy8;       /* (dst, src) */
static const u32 K_HB10_CostMap_Init = PSO3_CostMap_Init;           /* (costMap, fill) */
static const u32 K_HB10_CostMap_Get = PSO3_CostMap_Get;            /* (costMap, x, y) -> cost */
static const u32 K_HB10_CostMap_ThresholdToRegion = PSO3_CostMap_ThresholdToRegion; /* (costMap, region, limit, mode) */
static const u32 K_HB10_BuildMoveCostMap = PSO3_BuildMoveCostMap;       /* (costMap, d8, card id) */
static const u32 K_HB10_EvaluateMoveWrapper = PSO3_AI_Sim_EvaluateMoveWrapper;    /* (costMap, x, y, limit, blocked, sim, mode) */
static const u32 K_HB10_Obj_GetD8 = PSO3_Obj_GetD8;              /* (sim) -> battle object */
static const u32 K_HB10_Card_HasPassThrough = PSO3_Card_HasPassThroughEffect_80278B78;    /* (d8, card id) */
static const u32 K_HB10_Card_HasEnterOccupied = PSO3_Card_HasEnterOccupiedAbility;  /* (d8, card id) */
static const u32 K_HB10_InitFields = PSO3_AI_InitFields;             /* (scratch block) */
static const u32 K_HB10_sprintf = SDK_sprintf;

/* the Hunter-side callees */
static const u32 K_HB10_ScoreHunter_SelfStateCombined = PSO3_AI_ScoreHunter_SelfStateCombined;
static const u32 K_HB10_ScoreHunter_Dispatch = PSO3_AI_ScoreHunter_Dispatch;
static const u32 K_HB10_ScoreHunter_SelfStateEntry = PSO3_AI_ScoreHunter_SelfStateEntry;
static const u32 K_HB10_ScoreHunter_DispatchCombined = PSO3_AI_ScoreHunter_DispatchCombined;
static const u32 K_HB10_ScoreHunter_SelfState_00_09 = PSO3_AI_ScoreHunter_SelfState_00_09;
static const u32 K_HB10_Choose_3e_43 = PSO3_AI_ChooseStrategyHunter_3e_43;
static const u32 K_HB10_Choose_37_3d = PSO3_AI_ChooseStrategyHunter_37_3d;
static const u32 K_HB10_Score_46_4b = PSO3_AI_ScoreHunter_46_4b;
static const u32 K_HB10_SelectPlanModeHunter = PSO3_AI_SelectPlanModeHunter;
static const u32 K_HB10_PlanSetCardHunter = PSO3_AI_PlanSetCardHunter;
static const u32 K_HB10_PlanEscapeHunter = PSO3_AI_PlanEscapeHunter;
static const u32 K_HB10_PlanAttackHunter = PSO3_AI_PlanAttackHunter;

/* guest data */
static const u32 K_HB10_StrApproach = G_HB10_STR_APPROACH;  /* "approch" (sic): label of an approach step */

static u32 hb10_sim(CPUState* ctx, u32 ai) { return g_u32(ctx, ai + HB10_SIM); }

static s32 hb10_weight(CPUState* ctx, u32 ai, u32 id) {
    return (s32)guest_call(ctx, K_HB10_GetWeight, ai + HB10_WEIGHTS, id);
}

/* the AI's own first card slot */
static u32 hb10_own_slot(CPUState* ctx, u32 ai) {
    return guest_call(ctx, K_HB10_Sim_GetCardSlot, hb10_sim(ctx, ai), (u32)g_s16(ctx, ai + HB10_PLAYER), 0);
}

/* x > 0, the way the original tests it (sign bit of (-x & ~x)) */
static int hb10_positive(s32 x) { return x > 0; }

/* "tier - 1 <= 0" with the original's wrap-around (addic.) */
static int hb10_tier_low(CPUState* ctx, u32 ai) {
    return !((s32)((u32)g_s32(ctx, ai + HB10_TIER) - 1u) > 0);
}

/* The common tail of the 46_4b and 3e_43 choosers: two scores s0 / s3 and a threshold are put in
 * a guest-stack array (slots 0 and 3, at sp+8 / sp+0x14), the plan-continuity bonus may change
 * them, then the strategy is: 0 when the AI is acting and s0 >= s3 and s0 >= threshold; 3 when
 * s3 >= s0 and s3 >= threshold; otherwise 5. */
static u32 hb10_choose_s0_s3(CPUState* ctx, u32 ai, u32 req, u32 sp, s32 s0, s32 s3, s32 threshold,
                             int acting) {
    g_w32(ctx, sp + STK_SCORE0, (u32)s0);
    g_w32(ctx, sp + STK_SCORE3, (u32)s3);
    guest_call(ctx, K_HB10_ApplyContinuityBonus, ai, req, sp + STK_SCORE0);
    s0 = g_s32(ctx, sp + STK_SCORE0);
    s3 = g_s32(ctx, sp + STK_SCORE3);
    if (acting && s0 >= s3 && s0 >= threshold) return 0;
    if (s3 >= s0 && s3 >= threshold) return 3;
    return 5;
}

/* PSO3_AI_ScoreHunter_DispatchCombined (original: 0x80260480, 43 instructions).
 * For each of the four players: skip a player with no team, on the AI's own team, or whose first
 * card has flag 0x2 set. Otherwise Field28 == 0 -> SelfStateCombined(ai, player), Field28 == 1 ->
 * Dispatch(ai, player); both add candidate entries. Arg r3 = ai. No result. */
void port_AI_ScoreHunter_DispatchCombined(CPUState* ctx) {
    const u32 ai = ctx->gpr[3];
    for (s32 p = 0; p < 4; p++) {
        const s32 team = (s32)guest_call(ctx, K_HB10_Sim_GetPlayerTeam, hb10_sim(ctx, ai), (u32)p);
        if (team == -1 || team == g_s32(ctx, ai + HB10_TEAM)) continue;
        const u32 slot = guest_call(ctx, K_HB10_Sim_GetCardSlot, hb10_sim(ctx, ai), (u32)p, 0);
        if (g_u32(ctx, slot + HB10_SLOT_FLAGS) & 0x2u) continue;
        const s32 kind = (s32)guest_call(ctx, K_HB10_Sim_GetPlayerField28, hb10_sim(ctx, ai), (u32)p);
        if (kind == 0)
            guest_call(ctx, K_HB10_ScoreHunter_SelfStateCombined, ai, (u32)p);
        else if (kind == 1)
            guest_call(ctx, K_HB10_ScoreHunter_Dispatch, ai, (u32)p);
    }
}

/* PSO3_AI_ScoreHunter_SelfStateEntry (original: 0x8026052C, 28 instructions).
 * Adds the candidate entry for the AI's own first card: {card id, kind 0, SelfState_00_09(ai)}
 * at ai+0x98+count*16, then count++. (The Arkz mirror writes kind 1, the Hunter one kind 0.)
 * The entry address is computed from the count BEFORE the score callee runs, the count is
 * re-read afterwards. Arg r3 = ai. No result. */
void port_AI_ScoreHunter_SelfStateEntry(CPUState* ctx) {
    const u32 ai = ctx->gpr[3];
    const u32 slot = hb10_own_slot(ctx, ai);
    const u32 entry = ai + HB10_CAND_LIST + g_u32(ctx, ai + HB10_CAND_COUNT) * HB10_CAND_SIZE;
    g_w16(ctx, entry, (u32)g_s16(ctx, slot + HB10_SLOT_ID));
    g_w32(ctx, entry + HB10_CAND_KIND, 0);
    g_w32(ctx, entry + HB10_CAND_SCORE, guest_call(ctx, K_HB10_ScoreHunter_SelfState_00_09, ai));
    g_w32(ctx, ai + HB10_CAND_COUNT, g_u32(ctx, ai + HB10_CAND_COUNT) + 1);
}

/* PSO3_AI_ScoreHunter_CombinedDispatch (original: 0x8026059C, 13 instructions).
 * Builds the whole candidate list: the AI's own entry (SelfStateEntry), then the other players
 * (DispatchCombined). Arg r3 = ai. No result. */
void port_AI_ScoreHunter_CombinedDispatch(CPUState* ctx) {
    const u32 ai = ctx->gpr[3];
    guest_call(ctx, K_HB10_ScoreHunter_SelfStateEntry, ai);
    guest_call(ctx, K_HB10_ScoreHunter_DispatchCombined, ai);
}

/* PSO3_AI_ScoreHunter_46_4b (original: 0x802605D0, 104 instructions, frame 0x40).
 * Strategy chooser for a request on an ordinary card (kinds 1 and 3). Args: r3 = ai,
 * r4 = unused, r5 = request. Weights: s0 = w46, s3 = w47, threshold = w48; +w49 to s0 when the
 * AI is acting and the tier counter is <= 1; +w4b to s3 when the request's card is within 1 grid
 * step of the AI's own card; +w4a to s3 when the request's priority (+8) >= 0x3C. Then the
 * continuity bonus and the 0 / 3 / 5 choice. Result r3 = strategy. No host-side effects. */
void port_AI_ScoreHunter_46_4b(CPUState* ctx) {
    const u32 ai = ctx->gpr[3], req = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x40);

    s32 s0 = hb10_weight(ctx, ai, 0x46);
    s32 s3 = hb10_weight(ctx, ai, 0x47);
    const s32 threshold = hb10_weight(ctx, ai, 0x48);
    const int acting = hb10_positive(g_s32(ctx, ai + HB10_ACTING));
    if (acting && hb10_tier_low(ctx, ai)) s0 += hb10_weight(ctx, ai, 0x49);

    const u32 own = hb10_own_slot(ctx, ai);
    const u32 other = guest_call(ctx, K_HB10_Sim_FindCardSlotById, hb10_sim(ctx, ai),
                                 (u32)g_s16(ctx, req + HB10_REQ_CARD));
    const s32 dist = (s32)guest_call(ctx, K_HB10_GridDistance,
                                     (u32)g_s8(ctx, own + HB10_SLOT_X), (u32)g_s8(ctx, own + HB10_SLOT_Y),
                                     (u32)g_s8(ctx, other + HB10_SLOT_X), (u32)g_s8(ctx, other + HB10_SLOT_Y));
    if (dist <= 1) s3 += hb10_weight(ctx, ai, 0x4B);
    if (g_s32(ctx, req + HB10_REQ_PRIORITY) >= 0x3C) s3 += hb10_weight(ctx, ai, 0x4A);

    ctx->gpr[3] = hb10_choose_s0_s3(ctx, ai, req, sp, s0, s3, threshold, acting);
    port_frame_leave(ctx, 0x40);
}

/* PSO3_AI_ChooseStrategyHunter_3e_43 (original: 0x80260770, 119 instructions, frame 0xC0).
 * The AREA variant of the chooser for kinds 0 and 2. Args: r3 = ai, r4 = unused, r5 = request.
 * Weights: s0 = w3e, s3 = w3f, threshold = w40; +w41 to s0 when acting and tier <= 1. The square
 * of the request's card (player = GetPlayerIndex_b(card id)) gets a radius-1 region, intersected
 * with this team's region of the sim (sim + 0x18 + (teamzero << 6)); a non-empty overlap adds
 * +w43 to s3, and a request priority >= 0x50 adds +w42 to s3. Then the continuity bonus and the
 * 0 / 3 / 5 choice. Result r3 = strategy. No host-side effects. */
void port_AI_ChooseStrategyHunter_3e_43(CPUState* ctx) {
    const u32 ai = ctx->gpr[3], req = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0xC0);
    const u32 region_radius = sp + STK_AREA_RADIUS;   /* radius-1 square around the request's card */
    const u32 region_hit = sp + STK_AREA_HIT;      /* its overlap with the team region */

    s32 s0 = hb10_weight(ctx, ai, 0x3E);
    s32 s3 = hb10_weight(ctx, ai, 0x3F);
    const s32 threshold = hb10_weight(ctx, ai, 0x40);
    const int acting = hb10_positive(g_s32(ctx, ai + HB10_ACTING));
    if (acting && hb10_tier_low(ctx, ai)) s0 += hb10_weight(ctx, ai, 0x41);

    const u32 player = guest_call(ctx, K_HB10_CardHandle_GetPlayerIndex, (u32)g_s16(ctx, req + HB10_REQ_CARD));
    const u32 slot = guest_call(ctx, K_HB10_Sim_GetCardSlot, hb10_sim(ctx, ai), player, 0);
    guest_call(ctx, K_HB10_GridRegion_Init, region_radius, 0);
    guest_call(ctx, K_HB10_GridRegion_Init, region_hit, 0);
    guest_call(ctx, K_HB10_GridRegion_BuildRadius, region_radius,
               (u32)g_s8(ctx, slot + HB10_SLOT_X), (u32)g_s8(ctx, slot + HB10_SLOT_Y), 1);

    const u32 team0 = guest_call(ctx, K_HB10_Sim_PlayerIsTeamZero, hb10_sim(ctx, ai),
                                 (u32)g_s16(ctx, ai + HB10_PLAYER));
    guest_call(ctx, K_HB10_GridRegion_Intersect, region_hit, region_radius,
               hb10_sim(ctx, ai) + HB10_SIM_REGIONS + (team0 << 6));
    if ((s32)guest_call(ctx, K_HB10_GridRegion_PopCount, region_hit) > 0) s3 += hb10_weight(ctx, ai, 0x43);
    if (g_s32(ctx, req + HB10_REQ_PRIORITY) >= 0x50) s3 += hb10_weight(ctx, ai, 0x42);

    ctx->gpr[3] = hb10_choose_s0_s3(ctx, ai, req, sp, s0, s3, threshold, acting);
    port_frame_leave(ctx, 0xC0);
}

/* PSO3_AI_ChooseStrategyHunter_37_3d (original: 0x8026094C, 143 instructions, frame 0x50).
 * The chooser for the case where the request is the AI's own card. Args: r3 = ai, r4 = unused,
 * r5 = request. `acting` = ai+0x6C > 0; `active` = card count (+0x94) > 0 and card list[0]
 * (+0x70) is the own card slot. s0 = w37, s1 = w38, threshold = w39; +w3a to s0 when acting and
 * tier <= 1. When active: an area overlap of the own square with the team region of >= 2 adds
 * +w3c to s1, and HasFlag(ai, 2) adds +w3b to s1. The own card's HP (+0x1C) minus the lowest HP
 * among the first cards of the players whose team equals PlayerIsTeamZero's value, if >= 10,
 * adds +w3d to the threshold. The two scores (slots 0 and 1 of the guest array at sp+8) go
 * through the continuity bonus. Result: 0 when acting and s0 >= s1 and s0 >= threshold; 1 when
 * active and s1 >= s0 and s1 >= threshold; else 5. (Arkz mirror: 3a_43, which also has a flag-8
 * branch; the overlap test there is >= 1, here >= 2.) No host-side effects. */
void port_AI_ChooseStrategyHunter_37_3d(CPUState* ctx) {
    const u32 ai = ctx->gpr[3], req = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x50);

    const u32 own = hb10_own_slot(ctx, ai);
    const u32 team0 = guest_call(ctx, K_HB10_Sim_PlayerIsTeamZero, hb10_sim(ctx, ai),
                                 (u32)g_s16(ctx, ai + HB10_PLAYER));
    const int acting = hb10_positive(g_s32(ctx, ai + HB10_ACTING));
    const int active = g_s32(ctx, ai + HB10_CARD_COUNT) > 0 && g_u32(ctx, ai + HB10_CARDS) == own;

    s32 s0 = hb10_weight(ctx, ai, 0x37);
    s32 s1 = hb10_weight(ctx, ai, 0x38);
    s32 threshold = hb10_weight(ctx, ai, 0x39);
    if (acting && hb10_tier_low(ctx, ai)) s0 += hb10_weight(ctx, ai, 0x3A);

    if (active) {
        const s32 overlap = (s32)guest_call(ctx, K_HB10_Sim_EvalAreaOverlap, hb10_sim(ctx, ai),
                                            (u32)g_s8(ctx, own + HB10_SLOT_X), (u32)g_s8(ctx, own + HB10_SLOT_Y),
                                            1, team0);
        if (overlap >= 2) s1 += hb10_weight(ctx, ai, 0x3C);
        if (guest_call(ctx, K_HB10_Ctx_HasFlag, ai, 2) != 0) s1 += hb10_weight(ctx, ai, 0x3B);
    }

    /* own HP against the lowest first-card HP among the players whose team == team0 */
    const s32 own_hp = g_s8(ctx, own + HB10_SLOT_HP);
    s32 lowest = 1000;
    for (s32 p = 0; p < 4; p++) {
        const s32 team = (s32)guest_call(ctx, K_HB10_Sim_GetPlayerTeam, hb10_sim(ctx, ai), (u32)p);
        if ((s32)team0 != team) continue;
        const u32 slot = guest_call(ctx, K_HB10_Sim_GetCardSlot, hb10_sim(ctx, ai), (u32)p, 0);
        const s32 hp = g_s8(ctx, slot + HB10_SLOT_HP);
        if (lowest > hp) lowest = hp;
    }
    if (own_hp - lowest >= 10) threshold += hb10_weight(ctx, ai, 0x3D);

    g_w32(ctx, sp + STK_SCORE0, (u32)s0);
    g_w32(ctx, sp + STK_SCORE1, (u32)s1);
    guest_call(ctx, K_HB10_ApplyContinuityBonus, ai, req, sp + STK_SCORE0);
    s0 = g_s32(ctx, sp + STK_SCORE0);
    s1 = g_s32(ctx, sp + STK_SCORE1);

    u32 result = 5;
    if (acting && s0 >= s1 && s0 >= threshold) result = 0;
    else if (active && s1 >= s0 && s1 >= threshold) result = 1;
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x50);
}

/* PSO3_AI_SelectPlanModeHunter (original: 0x80260B88, 50 instructions).
 * Picks the plan mode for a request (r5; r3 = ai, r4 = pass-through): when the request's card
 * (s16 at +0) is the AI's own card use chooser 37_3d; otherwise by the request kind (+4):
 * 0 or 2 -> chooser 3e_43, 1 or 3 -> chooser 46_4b, anything else -> mode 5. Result r3 = mode. */
void port_AI_SelectPlanModeHunter(CPUState* ctx) {
    const u32 ai = ctx->gpr[3], a4 = ctx->gpr[4], req = ctx->gpr[5];
    const u32 own = hb10_own_slot(ctx, ai);
    u32 mode = 5;
    if (g_s16(ctx, req + HB10_REQ_CARD) == g_s16(ctx, own + HB10_SLOT_ID)) {
        mode = guest_call(ctx, K_HB10_Choose_37_3d, ai, a4, req);
    } else {
        const s32 kind = g_s32(ctx, req + HB10_REQ_KIND);
        if (kind == 0 || kind == 2) mode = guest_call(ctx, K_HB10_Choose_3e_43, ai, a4, req);
        else if (kind == 1 || kind == 3) mode = guest_call(ctx, K_HB10_Score_46_4b, ai, a4, req);
    }
    ctx->gpr[3] = mode;
}

/* PSO3_AI_PlanStep_ModeA (original: 0x80260C50, 41 instructions).
 * One tick of the plan state machine. State 0: choose the mode (SelectPlanModeHunter), store it
 * at +0x734, go to state 1, return 0. State 1: run the mode - 0 set card, 1 escape (both return
 * "done" = 1), 3 attack (returns its result), anything else done = 1. Other states return 0.
 * Args: r3 = ai, r4 / r5 are passed through to the callee unchanged. Result r3 = done flag. */
void port_AI_PlanStep_ModeA(CPUState* ctx) {
    const u32 ai = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5];
    u32 done = 0;
    const s32 state = g_s32(ctx, ai + HB10_PLAN_STATE);
    if (state == 0) {
        g_w32(ctx, ai + HB10_PLAN_MODE, guest_call(ctx, K_HB10_SelectPlanModeHunter, ai, a4, a5));
        g_w32(ctx, ai + HB10_PLAN_STATE, 1);
    } else if (state == 1) {
        const s32 mode = g_s32(ctx, ai + HB10_PLAN_MODE);
        if (mode == 0) {
            guest_call(ctx, K_HB10_PlanSetCardHunter, ai, a4, a5);
            done = 1;
        } else if (mode == 1) {
            guest_call(ctx, K_HB10_PlanEscapeHunter, ai, a4, a5);
            done = 1;
        } else if (mode == 3) {
            done = guest_call(ctx, K_HB10_PlanAttackHunter, ai, a4, a5);
        } else {
            done = 1;
        }
    }
    ctx->gpr[3] = done;
}

/* PSO3_AI_ResetState (original: 0x80260CF4, 16 instructions).
 * Back to plan state 0, clear the scratch block at +0x738 (InitFields) and the card cursor at
 * +0x7BC. Arg r3 = ai. Result r3 = InitFields' return value (left over in r3). */
void port_AI_ResetState(CPUState* ctx) {
    const u32 ai = ctx->gpr[3];
    g_w32(ctx, ai + HB10_PLAN_STATE, 0);
    ctx->gpr[3] = guest_call(ctx, K_HB10_InitFields, ai + HB10_SCRATCH);
    g_w32(ctx, ai + HB10_CARD_CURSOR, 0);
}

/* PSO3_AI_PlanApproachHunter (original: 0x80260D34, 189 instructions, frame 0x310).
 * The Hunter "move toward the target" planner. Args: r3 = ai, r4 = plan step to fill, r5 = target
 * record (s16 card id at +0). Does nothing when the card list (+0x94) is empty. Otherwise the
 * moving card is the AI's own card: its move range is flooded into a region `reach`; the cost
 * from the target's square to every square (passing through what the card may pass, mode 1 =
 * pass-through effect, 2 = enter-occupied ability) is a second cost map. Over the board (rows
 * top to bottom, columns left to right) the square in `reach` with the lowest cost to the target
 * wins (tie: the lower own move cost). If a winner exists and it differs from the card's own
 * square, the step is written as a move (type 3, kind 3, label "approch").
 * Differences from the Arkz mirror: the card is always the own card (no nearest-card pick, no
 * weight 0x59), no PlayerIsTeamZero call, and no CheckAnyFlag / PlanGuard at the end.
 * Result: r3 is a leftover (the move flag, or sprintf's result); callers ignore it.
 * Not host-side: sprintf only formats into guest memory. */
void port_AI_PlanApproachHunter(CPUState* ctx) {
    const u32 ai = ctx->gpr[3], step = ctx->gpr[4], target = ctx->gpr[5];
    /* the original compares against r30 before it ever assigns it: with no earlier winner the
     * "equal cost" test reads the caller's r30 (callee-saved, still in the register) */
    s32 best_own_cost = (s32)ctx->gpr[30];

    if (g_s32(ctx, ai + HB10_CARD_COUNT) <= 0) return;
    const u32 sp = port_frame_enter(ctx, 0x310);
    const u32 p_ty = sp + STK_TARGET_Y, p_tx = sp + STK_TARGET_X;            /* the target's square */
    const u32 flood = sp + STK_FLOOD;                         /* squares with a finite cost to the target */
    const u32 blocked = sp + STK_BLOCKED;                       /* blocked squares (own square cleared) */
    const u32 reach = sp + STK_REACH;                         /* squares the card can step to */
    const u32 cost_target = sp + STK_COST_TARGET;                   /* cost of every square to the target */
    const u32 cost_own = sp + STK_COST_OWN;                     /* the card's own move cost map */

    guest_call(ctx, K_HB10_Sim_GetCardGridPos, hb10_sim(ctx, ai), (u32)g_s16(ctx, target + HB10_REQ_CARD),
               p_tx, p_ty);
    const u32 card = hb10_own_slot(ctx, ai);
    const u32 range = guest_call(ctx, K_HB10_GetEffectiveMoveRange, hb10_sim(ctx, ai), card);

    guest_call(ctx, K_HB10_CostMap_Init, cost_own, 0);
    guest_call(ctx, K_HB10_GridRegion_Init, reach, 0);
    guest_call(ctx, K_HB10_GridRegion_Init, blocked, 0);
    guest_call(ctx, K_HB10_StructRows_Copy8, blocked, hb10_sim(ctx, ai) + HB10_SIM_BLOCK);
    guest_call(ctx, K_HB10_GridRegion_ClearBit, blocked,
               (u32)g_s8(ctx, card + HB10_SLOT_X), (u32)g_s8(ctx, card + HB10_SLOT_Y));
    u32 d8 = guest_call(ctx, K_HB10_Obj_GetD8, hb10_sim(ctx, ai));
    guest_call(ctx, K_HB10_BuildMoveCostMap, cost_own, d8, (u32)g_s16(ctx, card + HB10_SLOT_ID));
    guest_call(ctx, K_HB10_CostMap_ThresholdToRegion, cost_own, reach, range, 1);

    /* cost from the target's square to every square */
    guest_call(ctx, K_HB10_CostMap_Init, cost_target, 0);
    guest_call(ctx, K_HB10_GridRegion_Init, flood, 0);
    d8 = guest_call(ctx, K_HB10_Obj_GetD8, hb10_sim(ctx, ai));
    u32 mode = 0;
    if (guest_call(ctx, K_HB10_Card_HasPassThrough, d8, (u32)g_s16(ctx, card + HB10_SLOT_ID)) != 0) {
        mode = 1;
    } else if (guest_call(ctx, K_HB10_Card_HasEnterOccupied, d8, (u32)g_s16(ctx, card + HB10_SLOT_ID)) != 0) {
        mode = 2;
    }
    guest_call(ctx, K_HB10_EvaluateMoveWrapper, cost_target, g_u32(ctx, p_tx), g_u32(ctx, p_ty), 0x7F,
               blocked, hb10_sim(ctx, ai), mode);
    guest_call(ctx, K_HB10_CostMap_ThresholdToRegion, cost_target, flood, 0x7F, 0);
    if (guest_call(ctx, K_HB10_GridRegion_TestBit, flood,
                   (u32)g_s8(ctx, card + HB10_SLOT_X), (u32)g_s8(ctx, card + HB10_SLOT_Y)) != 0) {
        guest_call(ctx, K_HB10_EvaluateMoveWrapper, cost_target, g_u32(ctx, p_tx), g_u32(ctx, p_ty), 0x7F,
                   blocked, hb10_sim(ctx, ai), 3);
    }

    /* the reachable square nearest the target */
    const u32 board = g_u32(ctx, hb10_sim(ctx, ai) + HB10_SIM_BOARD);
    const s32 width = g_s16(ctx, board + BOARD_WIDTH), height = g_s16(ctx, board + BOARD_HEIGHT);
    int found = 0;
    s32 best_cost = 0x7F, best_x = (s32)ctx->gpr[29], best_y = (s32)ctx->gpr[28];  /* caller's, unused unless found */
    for (s32 y = 0; y < height; y++) {
        for (s32 x = 0; x < width; x++) {
            if (!guest_call(ctx, K_HB10_GridRegion_TestBit, reach, (u32)x, (u32)y)) continue;
            const s32 c_target = (s32)guest_call(ctx, K_HB10_CostMap_Get, cost_target, (u32)x, (u32)y);
            const s32 c_own = (s32)guest_call(ctx, K_HB10_CostMap_Get, cost_own, (u32)x, (u32)y);
            if (best_cost < c_target) continue;
            if (best_cost == c_target && best_own_cost < c_own) continue;
            best_cost = c_target;
            best_own_cost = c_own;
            best_x = x;
            best_y = y;
            found = 1;
        }
    }

    const int moves = !(g_s8(ctx, card + HB10_SLOT_X) == best_x && g_s8(ctx, card + HB10_SLOT_Y) == best_y);
    u32 result = moves ? 1u : 0u;
    if (found && moves) {
        g_w32(ctx, step + HB10_STEP_TYPE, 3);
        g_w32(ctx, step + HB10_STEP_COST, (u32)best_own_cost);
        g_w16(ctx, step + HB10_STEP_OWNER16, (u32)g_s16(ctx, ai + HB10_PLAYER));
        g_w16(ctx, step + HB10_STEP_TARGET, (u32)g_s16(ctx, target + HB10_REQ_CARD));
        g_w32(ctx, step + HB10_STEP_KIND, 3);
        result = guest_call(ctx, K_HB10_sprintf, step + HB10_STEP_LABEL, K_HB10_StrApproach);
        g_w32(ctx, step + HB10_STEP_OWNER, (u32)g_s16(ctx, ai + HB10_PLAYER));
        g_w16(ctx, step + HB10_STEP_SRC_ID, (u32)g_s16(ctx, card + HB10_SLOT_ID));
        g_w32(ctx, step + HB10_STEP_SRC_FIELD, (u32)g_s8(ctx, card + HB10_SLOT_FLD1));
        g_w32(ctx, step + HB10_STEP_X, (u32)best_x);
        g_w32(ctx, step + HB10_STEP_Y, (u32)best_y);
    }
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x310);
}
