/* ai_b12.c - readable ports of nine Hunter-side AI-planner / weight-table functions (draft ai_b12).
 *
 *   0x80261C88  PSO3_AI_PlanEscapeHunter         the "escape" plan step (Hunter AI)
 *   0x80261F08  PSO3_AI_ScoreHunter_55_5f        the Hunter assist/monster card picker (weights 0x55..0x5F)
 *   0x8026235C  PSO3_AI_PlanSetCardHunter        the "set a card" plan step (Hunter AI)
 *   0x8026AE40  PSO3_AI_ResetStateAndCounts      re-count a table of 31 category indices
 *   0x8026AEE4  PSO3_AI_InitCategoryTable        clear the table and mark its first category
 *   0x8026B044  PSO3_AI_GetWeightRecordN         the n-th record of the AIPrm.dat chain
 *   0x8026B10C  PSO3_AI_SelectWeightRecord       remember record n when its table type matches
 *   0x8026B160  PSO3_AI_BuildCustomWeightRecord  build a weight record from caller data
 *   0x8026B280  PSO3_AI_WeightHandle_Construct   construct a weight handle with a 0x118-byte buffer
 *
 * All of them work on the game's own memory (see port.h). The "ai" argument is the AI context
 * object; its field offsets are named below. The Hunter functions mirror the Arkz ones in
 * ai_b8.c but are NOT identical (different weight ids, a split candidate list, other
 * constants), each was checked against its own disassembly.
 */
#include "port.h"

/* ---- game functions called (addresses of the recompiled originals) ---- */
static const u32 K_Sprintf              = SDK_sprintf;
static const u32 K_Rand                 = SDK_rand;
static const u32 K_Memset               = SDK_memset; /* (dest, value, size) */
static const u32 K_Memmove              = SDK_memmove; /* (dest, src, size) */
static const u32 K_SysAlloc2            = PSO3_SysAlloc2_8002C6BC; /* (size) -> block */
static const u32 K_GetCardSlot          = PSO3_AI_Sim_GetCardSlot; /* (battle, player, index) -> card slot ptr */
static const u32 K_GetEffectiveMoveRange= PSO3_AI_GetEffectiveMoveRange; /* (battle, slot) -> move range */
static const u32 K_PlayerIsTeamZero     = PSO3_AI_Sim_PlayerIsTeamZero; /* (battle, player) -> 0/1 */
static const u32 K_GetD8                = PSO3_Obj_GetD8; /* (battle) -> battle sub-object */
static const u32 K_CostMap_Init         = PSO3_CostMap_Init;
static const u32 K_CostMap_Get          = PSO3_CostMap_Get;
static const u32 K_CostMap_ThresholdToRegion = PSO3_CostMap_ThresholdToRegion;
static const u32 K_BuildThreatMap       = PSO3_AI_BuildThreatMap;
static const u32 K_BuildMoveCostMap     = PSO3_BuildMoveCostMap;
static const u32 K_GridRegion_Init      = PSO3_GridRegion_Init;
static const u32 K_GridRegion_TestBit   = PSO3_GridRegion_TestBit;
static const u32 K_Board_IsPassable     = PSO3_Board_IsPassable;
static const u32 K_GetWeight            = PSO3_AI_GetWeight; /* (weights table, id) -> s16 weight */
static const u32 K_GetWeightRecordN     = PSO3_AI_GetWeightRecordN;
static const u32 K_Struct_InitMinus1And0= PSO3_Struct_InitMinus1And0_8026B210; /* (p): p[0] = -1, p[4] = 0 */
static const u32 K_FindComboSlot        = PSO3_AI_FindComboSlot;
static const u32 K_GatherPlayerInfo     = PSO3_BattleHud_GatherPlayerInfo;
static const u32 K_DispatchByCardClass  = PSO3_AI_DispatchByCardClass;
static const u32 K_CardTable_GetRecordById = PSO3_CardTable_GetRecordById_Thunk_8022C7C0;
static const u32 K_ChooseActionCard     = PSO3_AI_ChooseActionCard;
static const u32 K_Rand_ShuffledIndices = PSO3_Rand_ShuffledIndices;
static const u32 K_AbilityCtx_GetRecordById = PSO3_AbilityCtx_GetRecordById; /* (battle sub-object, card id) -> record */
static const u32 K_Card_ComputeSetCost  = PSO3_Card_ComputeSetCost;     /* (battle sub-object, player, card id) -> cost */
static const u32 K_ScoreHunter_55_5f    = PSO3_AI_ScoreHunter_55_5f;     /* (ai, tgt) -> picked card handle or 0 */

/* ---- the AI context ("ai") fields ---- */
enum {
    AI_PLAYER        = 0x1C,  /* s16 player index the AI plays for */
    AI_OPTION_COUNT  = 0x50,  /* option-count tier (+1) */
    AI_CARDS         = 0x54,  /* u32[] handles of the candidate cards */
    AI_CARD_COUNT    = 0x6C,  /* number of entries in AI_CARDS */
    AI_OWN_SLOT      = 0x70,  /* the controlled card slot ptr */
    AI_CONTROL_FLAG  = 0x94,  /* >= 1 when this AI controls a card */
    AI_WEIGHTS       = 0x2DC, /* the weight table (PSO3_AI_GetWeight base) */
    AI_BATTLE        = 0xC00, /* the battle/board object */
    AI_PICKED_SLOT   = 0xC04  /* s16 result slot of the dispatch path */
};
/* ---- the battle object ("battle", ai[0xC00]) ---- */
enum {
    BT_PLAYERS       = 0x10,  /* pointer to the per-player records (0x175C bytes each) */
    BT_TEAM_REGIONS  = 0x18   /* 2 grid regions of 0x40 bytes (per team) */
};
/* ---- a player record: 8 card entries of 0x4C bytes starting at +0x244 ---- */
enum {
    PL_STRIDE        = 0x175C,
    PL_CARDS         = 0x244,
    PC_STRIDE        = 0x4C,
    PC_COUNT         = 8,
    PC_CARD_ID       = 0x06,  /* s16 id of the card in this entry (-1 at +8 = empty) */
    PC_INST_ID       = 0x08   /* s16 instance id, -1 when the entry is empty */
};
/* ---- a card slot ("slot") ---- */
enum {
    SL_FLAG1         = 0x01,  /* s8 */
    SL_CARD_ID       = 0x08,  /* s16 card id */
    SL_X             = 0x19,  /* s8 board column */
    SL_Y             = 0x1A   /* s8 board row */
};
/* ---- a card record from CardTable_GetRecordById ---- */
enum {
    CR_KIND          = 0x44,  /* u8 card kind */
    CR_VALUE         = 0x45,  /* s8 card value */
    CR_FLAG          = 0x8F   /* s8 flag: 0 = the plain variant */
};
/* ---- the plan step being written (0xB4 bytes, see pso_ep3_ai_scorers.md) ---- */
enum {
    ST_ACTION_TYPE   = 0x00,
    ST_ACTOR         = 0x08,
    ST_SOURCE_FIELD  = 0x0C,
    ST_SOURCE_INST   = 0x10,
    ST_TARGET_X      = 0x74,
    ST_TARGET_Y      = 0x78,
    ST_MOVE_COST     = 0x84,
    ST_OWNER         = 0x88,
    ST_TARGET_ID     = 0x8A,
    ST_KIND          = 0x8C,
    ST_SETCARD_FLAG  = 0x90,
    ST_LABEL         = 0x94
};

/* ---- a candidate card handle (entries of AI_CARDS / the picked card) ---- */
enum {
    CH_FLAG1         = 0x01,  /* s8 copied into the plan step's source field */
    CH_CARD_ID       = 0x06,  /* s16 id used to look up the card record */
    CH_INST_ID       = 0x08   /* s16 id stored in the plan step as source instance */
};
/* ---- the category-count object (ResetStateAndCounts / InitCategoryTable) ---- */
enum {
    CAT_TABLE        = 0x00,  /* u32* table of counts */
    CAT_STATE        = 0x04,  /* 0 = Hunters, otherwise Arkz */
    CAT_FILLED       = 0x08,  /* number of categories counted in */
    CAT_LENGTH       = 0x0C,  /* number of table entries */
    CAT_START        = 0x1C,  /* derived from the state: 0x4E / 0x151 (Reset) or 0 / 0x27 (Init) */
    CAT_DERIVED      = 0x20,  /* derived from the state */
    CAT_INDEX_COUNT  = 0x1F   /* 31 category indices are counted in */
};
/* ---- an AIPrm.dat weight record: 0x18-byte header, then the weights ---- */
enum {
    REC_PAYLOAD_SIZE = 0x00,  /* u32 bytes of weights after the header */
    REC_TYPE         = 0x04,  /* s16 table type (0 = Hunters, 1 = Arkz) */
    REC_HAS_NEXT     = 0x06,  /* s16 0 = last record of the chain */
    REC_NAME         = 0x08,  /* char[0x10] */
    REC_WEIGHTS      = 0x18,
    REC_HEADER_SIZE  = 0x18,
    REC_NAME_SIZE    = 0x10,
    REC_HUNTER_SIZE  = 0xF2,  /* weight bytes of a Hunters record */
    REC_ARKZ_SIZE    = 0x100  /* weight bytes of an Arkz record */
};
/* ---- the weight handle ---- */
enum {
    WH_FIRST         = 0x00,  /* -1 after Struct_InitMinus1And0, 0 after BuildCustomWeightRecord */
    WH_RECORD        = 0x04,  /* 0 after Struct_InitMinus1And0, the record after BuildCustomWeightRecord */
    WH_BUFFER        = 0x08,
    WH_BUFFER_SIZE   = 0x118
};
/* ---- a record selection {index, record} (SelectWeightRecord's out) ---- */
enum {
    SEL_INDEX        = 0x00,
    SEL_RECORD       = 0x04
};
/* ---- Hunter weight ids used by ScoreHunter_55_5f ---- */
enum {
    HW_HIGHEST_PLAIN   = 0x55,  /* weight of the highest-value plain candidate */
    HW_LOWEST_PLAIN    = 0x56,
    HW_HIGHEST_FLAGGED = 0x57,
    HW_CHOSEN          = 0x58,  /* the card ChooseActionCard picked */
    HW_RANDOM          = 0x59,
    HW_NO_PLAIN_HELD   = 0x5A,  /* added to the flagged candidate when the player holds no plain card */
    HW_NO_FLAGGED_HELD = 0x5B,  /* added to the flagged candidate when the player holds no flagged card */
    HW_OPTIONS_0       = 0x5C,  /* added to HW_CHOSEN by option count 0 */
    HW_OPTIONS_1       = 0x5D,  /* ... option count 1 */
    HW_MODE_1          = 0x5E,  /* ... ChooseActionCard mode 1 */
    HW_MODE_2_PLUS     = 0x5F   /* ... ChooseActionCard mode >= 2 */
};
/* ---- stack slots ---- */
enum {
    /* PlanEscapeHunter */
    ESC_STK_THREAT_MAP = 0x148,
    ESC_STK_COST_MAP   = 0x48,
    ESC_STK_REGION     = 0x08,
    /* ScoreHunter_55_5f */
    SCO_STK_INFO       = 0x54,  /* player info (gathered for the dispatch) */
    SCO_STK_CAND       = 0x40,  /* u32[5] candidates, the 6th word is the info's first word */
    SCO_STK_CAND_LIST  = 0x28,
    SCO_STK_CUM        = 0x14,
    SCO_STK_CHOOSE_A   = 0x4C,  /* ChooseActionCard out args */
    SCO_STK_CHOOSE_B   = 0x08,
    SCO_STK_MODE       = 0x10,  /* ChooseActionCard's mode out value */
    SCO_STK_PICK_INDEX = 0x0C,  /* ShuffledIndices out: index of the random pick */
    SCO_STK_RANDOM     = 0x50   /* the random candidate (5th candidate word) */
};

/* ---- table addresses (read-only game data) ---- */
static const u32 K_RangeStartTable  = G_RANGE_START_TABLE; /* u32[range+1]: first index into the offset ring list */
static const u32 K_OffsetTable      = G_OFFSET_TABLE; /* {s16 dx, s16 dy}[] ring offsets */
static const u32 K_EscapeLabel      = G_ESCAPE_LABEL_8041B350; /* "escape" */
static const u32 K_CategoryBitTable = G_CATEGORY_BIT_TABLE; /* u32[0x28]: the table slot of each category */
static const u32 K_WeightListHead   = G_WEIGHT_LIST_HEAD; /* r13 - 0x42E8: head of the AIPrm.dat record chain */
static const u32 K_R2               = G_QOPC_R2;

static inline u32 sign_extend16(s32 v) { return (u32)(s32)(s16)v; }

/* the PowerPC fctiwz: truncate toward zero, saturating; NaN gives the minimum */
static inline s32 ppc_fctiwz(double d) {
    if (d != d) return (s32)0x80000000;
    if (d >= 2147483648.0) return 0x7FFFFFFF;
    if (d <= -2147483648.0) return (s32)0x80000000;
    return (s32)d;
}

/* ====================================================================================
 * PSO3_AI_PlanEscapeHunter (0x80261C88, 160 instructions) - the Hunter "escape" plan step.
 *   r3 ai     the AI context
 *   r4 step   the plan step to fill (0xB4 bytes)
 *   r5 tgt    pointer whose first s16 is the target card id
 * When the AI controls a card and the controlled slot is its own card, take min(3, move
 * range), build a threat map and a move-cost map, threshold the cost map to a region and scan
 * the ring offsets for the reachable passable square with the lowest threat (ties: lowest move
 * cost, later squares win a tie). If that square differs from the card's own square, write an
 * escape step (action 3, kind 1, label "escape"). No result.
 * ==================================================================================== */
void port_AI_PlanEscapeHunter(CPUState* ctx) {
    const u32 ai = ctx->gpr[3], step = ctx->gpr[4], tgt = ctx->gpr[5];
    const u32 SIZE = 0x290;
    const u32 sp = port_frame_enter(ctx, SIZE);
    const u32 threat_map = sp + ESC_STK_THREAT_MAP, cost_map = sp + ESC_STK_COST_MAP, region = sp + ESC_STK_REGION;

    const u32 slot = guest_call(ctx, K_GetCardSlot, g_u32(ctx, ai + AI_BATTLE),
                                sign_extend16(g_s16(ctx, ai + AI_PLAYER)), 0);

    if (g_s32(ctx, ai + AI_CONTROL_FLAG) >= 1 && g_u32(ctx, ai + AI_OWN_SLOT) == slot) {
        s32 range = (s32)guest_call(ctx, K_GetEffectiveMoveRange, g_u32(ctx, ai + AI_BATTLE), slot);
        if (range > 3) range = 3;

        guest_call(ctx, K_CostMap_Init, threat_map, 0);
        guest_call(ctx, K_CostMap_Init, cost_map, 0);
        u32 team0 = guest_call(ctx, K_PlayerIsTeamZero, g_u32(ctx, ai + AI_BATTLE),
                               sign_extend16(g_s16(ctx, ai + AI_PLAYER)));
        guest_call(ctx, K_BuildThreatMap, threat_map,
                   g_u32(ctx, ai + AI_BATTLE) + (team0 << 6) + BT_TEAM_REGIONS);
        u32 d8 = guest_call(ctx, K_GetD8, g_u32(ctx, ai + AI_BATTLE));
        guest_call(ctx, K_BuildMoveCostMap, cost_map, d8, sign_extend16(g_s16(ctx, slot + SL_CARD_ID)));
        guest_call(ctx, K_GridRegion_Init, region, 0);
        guest_call(ctx, K_CostMap_ThresholdToRegion, cost_map, region, (u32)range, 1);

        /* ring offsets of this range: entries [start[0], start[range+1]) of the offset list */
        const u32 first = g_u32(ctx, K_RangeStartTable);
        const u32 last = g_u32(ctx, K_RangeStartTable + 4 * (u32)range + 4);
        const s32 count = (s32)(last - first);
        u32 ring = K_OffsetTable + first * 4;

        s32 best_threat = 0x7F, best_cost = 0x7F;
        s32 best_x = 0, best_y = 0;
        int found = 0;
        for (s32 i = 0; i < count; i++, ring += 4) {
            s32 x = g_s8(ctx, slot + SL_X) + g_s16(ctx, ring);
            s32 y = g_s8(ctx, slot + SL_Y) + g_s16(ctx, ring + 2);
            if (!guest_call(ctx, K_Board_IsPassable, (u32)x, (u32)y)) continue;
            if (!guest_call(ctx, K_GridRegion_TestBit, region, (u32)x, (u32)y)) continue;
            s32 threat = (s32)guest_call(ctx, K_CostMap_Get, threat_map, (u32)x, (u32)y);
            s32 cost = (s32)guest_call(ctx, K_CostMap_Get, cost_map, (u32)x, (u32)y);
            if (best_threat < threat) continue;
            if (best_threat == threat && best_cost < cost) continue;
            best_threat = threat; best_cost = cost; best_x = x; best_y = y; found = 1;
        }

        /* (when nothing was found the original compares against stale registers, but the
         * step is only written when a square was found, so the result is the same) */
        int moved = !(g_s8(ctx, slot + SL_X) == best_x && g_s8(ctx, slot + SL_Y) == best_y);
        if (found && moved) {
            g_w32(ctx, step + ST_ACTION_TYPE, 3);
            g_w16(ctx, step + ST_TARGET_ID, g_u16(ctx, tgt));
            g_w16(ctx, step + ST_OWNER, g_u16(ctx, ai + AI_PLAYER));
            g_w32(ctx, step + ST_KIND, 1);
            u32 cost = guest_call(ctx, K_CostMap_Get, cost_map, (u32)best_x, (u32)best_y);
            g_w32(ctx, step + ST_MOVE_COST, cost);
            guest_call(ctx, K_Sprintf, step + ST_LABEL, K_EscapeLabel);
            g_w32(ctx, step + ST_ACTOR, (u32)g_s16(ctx, ai + AI_PLAYER));
            g_w32(ctx, step + ST_SOURCE_FIELD, (u32)g_s8(ctx, slot + SL_FLAG1));
            g_w16(ctx, step + ST_SOURCE_INST, g_u16(ctx, slot + SL_CARD_ID));
            g_w32(ctx, step + ST_TARGET_X, (u32)best_x);
            g_w32(ctx, step + ST_TARGET_Y, (u32)best_y);
        }
    }
    port_frame_leave(ctx, SIZE);
}

/* ====================================================================================
 * PSO3_AI_ScoreHunter_55_5f (0x80261F08, 277 instructions) - the Hunter card picker.
 *   r3 ai   the AI context
 * Returns r3 = the picked candidate card handle, or 0 for none.
 *  1. If a "combo" card exists in the candidate list, dispatch it by card class; a valid
 *     answer is stored (s16 at ai+0xC04) and the combo card is returned.
 *  2. Otherwise, among candidate cards whose record kind (+0x44) is 2: the plain ones (flag
 *     +0x8F == 0) give the highest and lowest value (+0x45) candidates, the flagged ones give
 *     their own highest-value candidate; all of them are collected, ChooseActionCard picks one,
 *     and a random one of them is the "any" candidate.
 *  3. Weight the five candidates with weights 0x55..0x5F (adjusted by which kinds of card sit
 *     in the player's 8 card entries, by the option count and by ChooseActionCard's mode) and
 *     draw one by a weighted roll (rand()). Returns 0 if the total is not positive.
 * Host-side effect: rand() draws (shared RNG state) in ShuffledIndices / ChooseActionCard and here.
 * ==================================================================================== */
void port_AI_ScoreHunter_55_5f(CPUState* ctx) {
    const u32 ai = ctx->gpr[3];
    const u32 SIZE = 0x120;
    const u32 sp = port_frame_enter(ctx, SIZE);
    const u32 info = sp + SCO_STK_INFO;       /* player info for the dispatch (also the 6th "cand" word) */
    const u32 cand = sp + SCO_STK_CAND;       /* u32[5]: highest plain, lowest plain, highest flagged,
                                         ChooseActionCard's pick, random */
    const u32 cand_list = sp + SCO_STK_CAND_LIST;  /* u32[] all kind-2 candidates */
    const u32 cum = sp + SCO_STK_CUM;        /* s32[5] cumulative weights (0x14..0x24) */
    #define W(id) ((s32)guest_call(ctx, K_GetWeight, ai + AI_WEIGHTS, (id)))
    #define BATTLE() g_u32(ctx, ai + AI_BATTLE)

    u32 result = 0;

    /* 1. the combo card, when it is among the candidates */
    u32 combo = guest_call(ctx, K_FindComboSlot, ai);
    if (combo != 0) {
        int found = 0;
        for (s32 i = 0; i < g_s32(ctx, ai + AI_CARD_COUNT); i++)
            if (combo == g_u32(ctx, ai + AI_CARDS + (u32)i * 4)) { found = 1; break; }
        if (found) {
            guest_call(ctx, K_GatherPlayerInfo, ai, info);
            u32 r = guest_call(ctx, K_DispatchByCardClass, ai, combo, info);
            if ((s16)r != -1) {
                g_w16(ctx, ai + AI_PICKED_SLOT, r);
                result = combo;
                goto done;
            }
        }
    }

    /* 2. the highest / lowest value candidates and the list of all kind-2 candidates */
    for (u32 i = 0; i < 5; i++) g_w32(ctx, cand + i * 4, 0);
    s32 hi = 0, lo = 0x3E8, hi_flagged = 0, n_cards = 0;
    for (s32 i = 0; i < g_s32(ctx, ai + AI_CARD_COUNT); i++) {
        u32 h = g_u32(ctx, ai + AI_CARDS + (u32)i * 4);
        u32 rec = guest_call(ctx, K_CardTable_GetRecordById, sign_extend16(g_s16(ctx, h + CH_CARD_ID)));
        u32 kind = g_u8(ctx, rec + CR_KIND);
        s32 val = g_s8(ctx, rec + CR_VALUE);
        if (kind != 2) continue;
        if (g_s8(ctx, rec + CR_FLAG) == 0) {
            if (hi < val) { hi = val; g_w32(ctx, cand + 0, h); }
            if (lo > val) { g_w32(ctx, cand + 4, h); lo = val; }
        } else {
            if (hi_flagged < val) { hi_flagged = val; g_w32(ctx, cand + 8, h); }
        }
        g_w32(ctx, cand_list + (u32)n_cards * 4, h);
        n_cards++;
    }
    guest_call(ctx, K_ChooseActionCard, ai, sp + SCO_STK_CHOOSE_A, sp + SCO_STK_CHOOSE_B, sp + SCO_STK_MODE);
    if (n_cards > 0) {
        guest_call(ctx, K_Rand_ShuffledIndices, sp + SCO_STK_PICK_INDEX, 1, (u32)n_cards);
        u32 idx = g_u32(ctx, sp + SCO_STK_PICK_INDEX);
        g_w32(ctx, sp + SCO_STK_RANDOM, g_u32(ctx, cand_list + idx * 4));
    }

    /* which kinds of card does the player hold: plain (has_plain) and flagged (has_flagged) */
    int has_plain = 0, has_flagged = 0;
    {
        s32 player = g_s16(ctx, ai + AI_PLAYER);
        u32 entry = g_u32(ctx, BATTLE() + BT_PLAYERS) + (u32)(player * PL_STRIDE) + PL_CARDS;
        for (s32 i = 0; i < PC_COUNT; i++, entry += PC_STRIDE) {
            if (g_s16(ctx, entry + PC_INST_ID) == -1) continue;
            u32 rec = guest_call(ctx, K_CardTable_GetRecordById, sign_extend16(g_s16(ctx, entry + PC_CARD_ID)));
            if (g_s8(ctx, rec + CR_FLAG) == 0) has_plain = 1;
            else has_flagged = 1;
        }
    }

    /* 3. cumulative weights of the five candidates */
    s32 options = g_s32(ctx, ai + AI_OPTION_COUNT) - 1;

    s32 w1 = W(HW_HIGHEST_PLAIN);
    if (g_u32(ctx, cand + 0) == 0 || w1 < 0) w1 = 0;
    g_w32(ctx, cum + 0, (u32)w1);

    s32 w2 = W(HW_LOWEST_PLAIN);
    if (g_u32(ctx, cand + 4) == 0 || w2 < 0) w2 = 0;
    s32 cum2 = w1 + w2;
    g_w32(ctx, cum + 4, (u32)cum2);

    s32 w3 = W(HW_HIGHEST_FLAGGED);
    s32 w3b = has_plain ? 0 : W(HW_NO_PLAIN_HELD);
    s32 w3c;
    s32 sum3 = w3 + w3b;
    w3c = has_flagged ? 0 : W(HW_NO_FLAGGED_HELD);
    sum3 += w3c;
    if (g_u32(ctx, cand + 8) == 0 || sum3 < 0) sum3 = 0;
    s32 cum3 = cum2 + sum3;
    g_w32(ctx, cum + 8, (u32)cum3);

    s32 w4 = W(HW_CHOSEN);
    if (options == 0) w4 += W(HW_OPTIONS_0);
    else if (options == 1) w4 += W(HW_OPTIONS_1);
    s32 mode = g_s32(ctx, sp + SCO_STK_MODE);
    if (mode == 1) w4 += W(HW_MODE_1);
    else if (mode >= 2) w4 += W(HW_MODE_2_PLUS);
    if (g_u32(ctx, cand + 12) == 0 || w4 < 0) w4 = 0;
    s32 cum4 = cum3 + w4;
    g_w32(ctx, cum + 12, (u32)cum4);

    s32 w5 = W(HW_RANDOM);
    if (g_u32(ctx, cand + 16) == 0 || w5 < 0) w5 = 0;
    s32 total = cum4 + w5;
    g_w32(ctx, cum + 16, (u32)total);
    if (total <= 0) { result = 0; goto done; }

    /* the weighted roll: rand() / 32768 * total, truncated, against the cumulative weights;
     * no match reads the word after the candidates (the first word of the player info) */
    {
        s32 r = (s32)guest_call(ctx, K_Rand);
        float fr = (float)r;
        float scale = g_f32(ctx, K_R2 - 0x3E84);   /* 1/32768 */
        float f1 = scale * fr;
        float ft = (float)total;
        float f0 = ft * f1;
        s32 pick = ppc_fctiwz((double)f0);
        u32 which = 5;
        for (u32 i = 0; i < 5; i++) {
            if (pick < g_s32(ctx, cum + i * 4)) { which = i; break; }
        }
        result = g_u32(ctx, cand + which * 4);
    }

done:
    ctx->gpr[3] = result;
    port_frame_leave(ctx, SIZE);
    #undef W
    #undef BATTLE
}

/* ====================================================================================
 * PSO3_AI_PlanSetCardHunter (0x8026235C, 52 instructions) - the Hunter "set a card" step.
 *   r3 ai     the AI context
 *   r4 step   the plan step to fill (0xB4 bytes)
 *   r5 tgt    pointer whose first s16 is the target id
 * When there are candidate cards, ScoreHunter_55_5f picks one; if it returns a card, write a
 * set-card step (action 2): cost from Card_ComputeSetCost, owner = the AI's player, target =
 * tgt[0], card id/field from the picked card. A card whose ability record has kind 5 also sets
 * step[0x90] = 1 and uses the picked slot (ai+0xC04) as the actor. No result.
 * ==================================================================================== */
void port_AI_PlanSetCardHunter(CPUState* ctx) {
    const u32 ai = ctx->gpr[3], step = ctx->gpr[4], tgt = ctx->gpr[5];
    const u32 SIZE = 0x20;
    port_frame_enter(ctx, SIZE);

    if (g_s32(ctx, ai + AI_CARD_COUNT) >= 1) {
        u32 card = guest_call(ctx, K_ScoreHunter_55_5f, ai, tgt);
        if (card != 0) {
            u32 d8 = guest_call(ctx, K_GetD8, g_u32(ctx, ai + AI_BATTLE));
            u32 rec = guest_call(ctx, K_AbilityCtx_GetRecordById, d8, sign_extend16(g_s16(ctx, card + CH_INST_ID)));
            g_w32(ctx, step + ST_ACTION_TYPE, 2);
            u32 cost = guest_call(ctx, K_Card_ComputeSetCost, d8, sign_extend16(g_s16(ctx, ai + AI_PLAYER)),
                                  sign_extend16(g_s16(ctx, card + CH_INST_ID)));
            g_w32(ctx, step + ST_MOVE_COST, cost);
            g_w16(ctx, step + ST_OWNER, g_u16(ctx, ai + AI_PLAYER));
            g_w16(ctx, step + ST_TARGET_ID, g_u16(ctx, tgt));
            g_w32(ctx, step + ST_KIND, 0);
            g_w32(ctx, step + ST_ACTOR, (u32)g_s16(ctx, ai + AI_PLAYER));
            g_w32(ctx, step + ST_SOURCE_FIELD, (u32)g_s8(ctx, card + CH_FLAG1));
            g_w16(ctx, step + ST_SOURCE_INST, g_u16(ctx, card + CH_INST_ID));
            if (g_u8(ctx, rec + CR_KIND) == 5) {
                g_w32(ctx, step + ST_SETCARD_FLAG, 1);
                g_w32(ctx, step + ST_ACTOR, (u32)g_s16(ctx, ai + AI_PICKED_SLOT));
            }
        }
    }
    port_frame_leave(ctx, SIZE);
}

/* ====================================================================================
 * PSO3_AI_ResetStateAndCounts (0x8026AE40, 41 instructions) - re-count the category table.
 *   r3 obj      the category-count object: +0 table (u32[]), +4 state, +8 filled count,
 *               +0xC table length, +0x1C / +0x20 derived from the state
 *   r4 state    the new state (0 = Hunters, otherwise Arkz)
 *   r5 indices  s16[31] category indices to count
 * If the state changed: store it and derive +0x20 (2 for state 0, else 3) and +0x1C (0x4E for
 * state 0, else 0x151). Then zero the whole table, add 1 to table[index] for each of the 31
 * indices and set +8 = 31. No result.
 * ==================================================================================== */
void port_AI_ResetStateAndCounts(CPUState* ctx) {
    const u32 obj = ctx->gpr[3], state = ctx->gpr[4], indices = ctx->gpr[5];

    /* a changed state re-derives the two state-dependent fields */
    if (g_u32(ctx, obj + CAT_STATE) != state) {
        g_w32(ctx, obj + CAT_STATE, state);
        g_w32(ctx, obj + CAT_DERIVED, g_u32(ctx, obj + CAT_STATE) == 0 ? 2 : 3);
        g_w32(ctx, obj + CAT_START, g_u32(ctx, obj + CAT_STATE) == 0 ? 0x4E : 0x151);
    }

    /* zero the whole table */
    for (s32 i = 0; i < g_s32(ctx, obj + CAT_LENGTH); i++)
        g_w32(ctx, g_u32(ctx, obj + CAT_TABLE) + (u32)i * 4, 0);

    /* count the 31 category indices */
    for (u32 k = 0; k < CAT_INDEX_COUNT; k++) {
        u32 at = g_u32(ctx, obj + CAT_TABLE) + (u32)(g_s16(ctx, indices + k * 2) * 4);
        g_w32(ctx, at, g_u32(ctx, at) + 1);
    }
    g_w32(ctx, obj + CAT_FILLED, CAT_INDEX_COUNT);
}

/* ====================================================================================
 * PSO3_AI_InitCategoryTable (0x8026AEE4, 33 instructions) - clear the table, mark category 0.
 *   r3 obj     the category-count object (see ResetStateAndCounts)
 *   r4 state   the state to store (0 = Hunters, otherwise Arkz)
 * Stores the state, sets +0x20 = (state != 0), +0x1C = 0 for state 0 else 0x27, zeroes the
 * table, sets table[CategoryBitTable[+0x1C]] = 1 and +8 = 1. No result.
 * ==================================================================================== */
void port_AI_InitCategoryTable(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];

    /* store the state and derive the two state-dependent fields */
    g_w32(ctx, obj + CAT_STATE, ctx->gpr[4]);
    g_w32(ctx, obj + CAT_DERIVED, g_u32(ctx, obj + CAT_STATE) != 0 ? 1 : 0);
    g_w32(ctx, obj + CAT_START, g_u32(ctx, obj + CAT_STATE) == 0 ? 0 : 0x27);

    /* zero the whole table */
    for (s32 i = 0; i < g_s32(ctx, obj + CAT_LENGTH); i++)
        g_w32(ctx, g_u32(ctx, obj + CAT_TABLE) + (u32)i * 4, 0);

    /* mark the starting category's table slot */
    u32 category = g_u32(ctx, obj + CAT_START);
    u32 table = g_u32(ctx, obj + CAT_TABLE);
    u32 slot = g_u32(ctx, K_CategoryBitTable + category * 4);
    g_w32(ctx, table + slot * 4, 1);
    g_w32(ctx, obj + CAT_FILLED, 1);
}

/* ====================================================================================
 * PSO3_AI_GetWeightRecordN (0x8026B044, 19 instructions) - the n-th AIPrm.dat record.
 *   r4 n    record number (n <= 0 gives the first record)
 * Walks the record chain at r13-0x42E8: each record is {u32 payload_size, s16 type, s16
 * has_next, name[0x10], weights...} and the next one is at record + payload_size + 0x18.
 * Returns r3 = the record, or 0 when the chain is not loaded or ends before record n
 * (a record whose has_next is 0 is the last one).
 * ==================================================================================== */
void port_AI_GetWeightRecordN(CPUState* ctx) {
    const s32 n = (s32)ctx->gpr[4];
    u32 rec = g_u32(ctx, K_WeightListHead);

    if (rec == 0) { ctx->gpr[3] = 0; return; }
    for (s32 i = 0; i < n; i++) {
        if (g_s16(ctx, rec + REC_HAS_NEXT) == 0) { ctx->gpr[3] = 0; return; }
        rec = rec + g_u32(ctx, rec + REC_PAYLOAD_SIZE) + REC_HEADER_SIZE;
    }
    ctx->gpr[3] = rec;
}

/* ====================================================================================
 * PSO3_AI_SelectWeightRecord (0x8026B10C, 21 instructions) - remember record n if its type fits.
 *   r3 out   {s32 index, u32 record} receiving the selection
 *   r4 type  the table type wanted (0 = Hunters, 1 = Arkz)
 *   r5 n     the record number to look at
 * Looks up record n; when it exists and its type (s16 at +4) equals `type`, out[0] = n and
 * out[1] = the record, otherwise out is left untouched. Returns r3 = the record (or 0).
 * ==================================================================================== */
void port_AI_SelectWeightRecord(CPUState* ctx) {
    const u32 out = ctx->gpr[3];
    const s32 type = (s32)ctx->gpr[4], n = (s32)ctx->gpr[5];
    port_frame_enter(ctx, 0x20);

    u32 rec = guest_call(ctx, K_GetWeightRecordN, out, (u32)n);
    if (rec != 0 && g_s16(ctx, rec + REC_TYPE) == type) {
        g_w32(ctx, out + SEL_INDEX, (u32)n);
        g_w32(ctx, out + SEL_RECORD, rec);
    }
    port_frame_leave(ctx, 0x20);
    ctx->gpr[3] = rec;
}

/* ====================================================================================
 * PSO3_AI_BuildCustomWeightRecord (0x8026B160, 44 instructions) - build a weight record.
 *   r3 handle   weight handle: +8 = the 0x118-byte buffer; +4 is set to it, +0 to 0
 *   r4 type     table type (0 = Hunters: 0xF2 payload bytes, 1 = Arkz: 0x100 bytes)
 *   r5 name     16-byte record name to copy, or 0 for none
 *   r6 weights  the weight payload to copy (any other type copies none)
 * Clears the 0x18-byte header, writes type at +4 and has_next = 0 at +6, copies the name to +8
 * and the weights to +0x18. Returns r3 = the address of the payload (record + 0x18), or the
 * result of the last memmove (the same address).
 * ==================================================================================== */
void port_AI_BuildCustomWeightRecord(CPUState* ctx) {
    const u32 handle = ctx->gpr[3];
    const u32 type = ctx->gpr[4], name = ctx->gpr[5], weights = ctx->gpr[6];
    port_frame_enter(ctx, 0x20);

    /* the handle now refers to its buffer as the record */
    g_w32(ctx, handle + WH_RECORD, g_u32(ctx, handle + WH_BUFFER));
    g_w32(ctx, handle + WH_FIRST, 0);
    const u32 rec = g_u32(ctx, handle + WH_RECORD);

    /* clear the header, then fill in type, "last record" and the optional name */
    guest_call(ctx, K_Memset, rec, 0, REC_HEADER_SIZE);
    g_w32(ctx, rec + REC_PAYLOAD_SIZE, 0);
    g_w16(ctx, rec + REC_TYPE, type);
    g_w16(ctx, rec + REC_HAS_NEXT, 0);
    g_w8(ctx, rec + REC_NAME, 0);
    if (name != 0)
        guest_call(ctx, K_Memmove, rec + REC_NAME, name, REC_NAME_SIZE);

    /* copy the weights; the size depends on the table type */
    u32 ret = rec + REC_WEIGHTS;
    if ((s32)type == 0)
        ret = guest_call(ctx, K_Memmove, rec + REC_WEIGHTS, weights, REC_HUNTER_SIZE);
    else if ((s32)type == 1)
        ret = guest_call(ctx, K_Memmove, rec + REC_WEIGHTS, weights, REC_ARKZ_SIZE);
    port_frame_leave(ctx, 0x20);
    ctx->gpr[3] = ret;
}

/* ====================================================================================
 * PSO3_AI_WeightHandle_Construct (0x8026B280, 15 instructions) - construct a weight handle.
 *   r3 self   the handle: +0 = -1, +4 = 0 (Struct_InitMinus1And0), +8 = a new 0x118-byte block
 * Returns r3 = self.
 * ==================================================================================== */
void port_AI_WeightHandle_Construct(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);

    guest_call(ctx, K_Struct_InitMinus1And0, self);
    u32 block = guest_call(ctx, K_SysAlloc2, WH_BUFFER_SIZE);
    g_w32(ctx, self + WH_BUFFER, block);
    port_frame_leave(ctx, 0x10);
    ctx->gpr[3] = self;
}
