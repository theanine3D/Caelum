/* ai_b8.c - readable ports of three Arkz AI-planner functions (draft ai_b8).
 *
 *   0x8025E8F0  PSO3_AI_PlanEscapeArkz       the "escape" plan step
 *   0x8025EB60  PSO3_AI_ScoreArkz_7a         the placement square for a monster being set
 *   0x8025F288  PSO3_AI_ScoreArkz_5c_65      the Arkz assist/monster card picker (weights 0x5C..0x65)
 *
 * All three work on the game's own memory (see port.h). The "ai" argument is the AI context
 * object; its field offsets are named below.
 */
#include "port.h"

/* ---- game functions called (addresses of the recompiled originals) ---- */
static const u32 K_Sprintf              = SDK_sprintf;
static const u32 K_Rand                 = SDK_rand;
static const u32 K_GetCardSlot          = PSO3_AI_Sim_GetCardSlot; /* (battle, player, index) -> card slot ptr */
static const u32 K_GetEffectiveMoveRange= PSO3_AI_GetEffectiveMoveRange; /* (battle, slot) -> move range */
static const u32 K_PlayerIsTeamZero     = PSO3_AI_Sim_PlayerIsTeamZero; /* (battle, player) -> 0/1 */
static const u32 K_GetPlayerTeam        = PSO3_AI_Sim_GetPlayerTeam; /* (battle, player) -> team */
static const u32 K_CountLiveCards       = PSO3_AI_Sim_CountLiveCards; /* (battle, player) -> count */
static const u32 K_GetPlayerField28     = PSO3_AI_Sim_GetPlayerField28; /* (battle, player) -> field +0x28 */
static const u32 K_FindCardSlotById     = PSO3_AI_Sim_FindCardSlotById; /* (battle, card id) -> slot ptr */
static const u32 K_GetD8                = PSO3_Obj_GetD8; /* (battle) -> battle sub-object */
static const u32 K_CostMap_Init         = PSO3_CostMap_Init;
static const u32 K_CostMap_Get          = PSO3_CostMap_Get;
static const u32 K_CostMap_ThresholdToRegion = PSO3_CostMap_ThresholdToRegion;
static const u32 K_BuildThreatMap       = PSO3_AI_BuildThreatMap;
static const u32 K_BuildMoveCostMap     = PSO3_BuildMoveCostMap;
static const u32 K_GridRegion_Init      = PSO3_GridRegion_Init;
static const u32 K_GridRegion_Clear     = PSO3_GridRegion_Clear;
static const u32 K_GridRegion_SetBit    = PSO3_GridRegion_SetBit;
static const u32 K_GridRegion_ClearBit  = PSO3_GridRegion_ClearBit;
static const u32 K_GridRegion_TestBit   = PSO3_GridRegion_TestBit;
static const u32 K_GridRegion_AnyBit    = PSO3_GridRegion_AnyBit;
static const u32 K_GridRegion_PopCount  = PSO3_GridRegion_PopCount;
static const u32 K_GridRegion_Intersect = PSO3_GridRegion_Intersect;
static const u32 K_GridRegion_DrawLine  = PSO3_GridRegion_DrawLine;
static const u32 K_GridRegion_BuildRadius = PSO3_GridRegion_BuildRadius;
static const u32 K_Board_IsPassable     = PSO3_Board_IsPassable;
static const u32 K_GridDistance         = PSO3_AI_GridDistance;
static const u32 K_EvaluateMoveWrapper  = PSO3_AI_Sim_EvaluateMoveWrapper;
static const u32 K_ActionList_FindActive= PSO3_ActionList_FindActive_Thunk2;
static const u32 K_MarkPlayableSquares  = PSO3_HandUI_MarkPlayableSquares;
static const u32 K_CardHandle_GetPlayerIndex_b = PSO3_CardHandle_GetPlayerIndex_b;
static const u32 K_TeamSlots_FindIndexById = PSO3_TeamSlots_FindIndexById;
static const u32 K_IsPlayerSlotLive     = PSO3_Battle_IsPlayerSlotLive_ThunkD;
static const u32 K_FindCardEntry        = PSO3_BattleCtx_FindCardEntry;
static const u32 K_GetWeight            = PSO3_AI_GetWeight; /* (weights table, id) -> weight */
static const u32 K_Vec3_Normalize       = PSO3_Nj_Vec3_Normalize;
static const u32 K_Vec3_Dot             = PSO3_Nj_Vec3_Dot_80387044; /* result in f1 */
static const u32 K_Vec3_Cross           = 0x8038709Cu; /* (a, b, out) */
static const u32 K_Float_Round4         = PSO3_Float_Round4; /* f1 -> f1 */
static const u32 K_FindComboSlot        = PSO3_AI_FindComboSlot;
static const u32 K_GatherPlayerInfo     = PSO3_BattleHud_GatherPlayerInfo;
static const u32 K_DispatchByCardClass  = PSO3_AI_DispatchByCardClass;
static const u32 K_CardTable_GetRecordById = PSO3_CardTable_GetRecordById_Thunk_8022C7C0;
static const u32 K_ChooseActionCard     = PSO3_AI_ChooseActionCard;
static const u32 K_Rand_ShuffledIndices = PSO3_Rand_ShuffledIndices;

/* ---- the AI context ("ai") fields ---- */
enum {
    AI_PLAYER        = 0x1C,  /* s16 player index the AI plays for */
    AI_TEAM_AREA     = 0x24,  /* team-area index: region = battle + idx*0x40 + 0x18 */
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
    BT_MODE          = 0x08,  /* set to 3 by the placement scorer */
    BT_BOARD         = 0x14,  /* board: +4 s16 width, +6 s16 height, +8 + y*16 + x flag bytes */
    BT_TEAM_REGIONS  = 0x18,  /* 2 grid regions of 0x40 bytes (per team) */
    BT_COST_ARG      = 0x98   /* pointer passed to Sim_EvaluateMoveWrapper */
};
/* ---- a card slot ("slot") ---- */
enum {
    SL_FLAG1         = 0x01,  /* s8 */
    SL_CARD_ID       = 0x08,  /* s16 card id */
    SL_X             = 0x19,  /* s8 board column */
    SL_Y             = 0x1A   /* s8 board row */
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
    ST_LABEL         = 0x94
};

/* ---- table addresses (read-only game data) ---- */
static const u32 K_RangeStartTable  = G_RANGE_START_TABLE; /* u32[range+1]: first index into the offset ring list */
static const u32 K_OffsetTable      = G_OFFSET_TABLE; /* {s16 dx, s16 dy}[] ring offsets */
static const u32 K_EscapeLabel      = G_ESCAPE_LABEL; /* "escape" */
static const u32 K_Vec0Init         = G_VEC0_INIT; /* 3 floats copied to the reference vector */
static const u32 K_Vec1Init         = G_VEC1_INIT; /* 3 floats copied to the work vector */
static const u32 K_AngleScale       = G_ANGLE_SCALE_8041B2E8; /* double: scale applied to dot before truncation */
static const u32 K_AngleUnscale     = G_ANGLE_UNSCALE; /* double: scale applied after truncation */
static const u32 K_SectorTableOn    = G_SECTOR_TABLE_ON; /* 4 x 14 words, used when weight 0x7A == 1 */
static const u32 K_SectorTableOff   = G_SECTOR_TABLE_OFF; /* 4 x 14 words, otherwise */
static const u32 K_R2               = G_QOPC_R2;

/* ---- constant-pool floats (offsets below the small-data base r2, see K_R2) ---- */
enum {
    R2_F32_ZERO      = 0x3EA0,  /* f32 0.0 */
    R2_F32_360       = 0x3EA4,  /* f32 360.0: full circle in degrees */
    R2_F32_315       = 0x3E90,  /* f32 315.0: sector 0 starts here (wraps to 45) */
    R2_F32_45        = 0x3E94,  /* f32 45.0: end of sector 0 / start of sector 1 */
    R2_F32_135       = 0x3E9C,  /* f32 135.0: end of sector 1 / start of sector 2 */
    R2_F32_225       = 0x3E98,  /* f32 225.0: end of sector 2 / start of sector 3 */
    R2_F32_1_OVER_32768 = 0x3EAC /* f32 3.0517578125e-05 (1/32768): scales rand() to [0,1) */
};
/* ---- card record (database) fields used by the Arkz card picker ---- */
enum {
    REC_KIND         = 0x44,  /* u8 card kind; 3 = monster */
    REC_VALUE        = 0x45   /* s8 value used to rank monster candidates */
};
/* ---- card handle ---- */
enum {
    HANDLE_CARD_ID   = 0x06   /* s16 card id of the handle */
};
/* ---- card board entry (FindCardEntry result) ---- */
enum {
    ENTRY_X          = 0x08,  /* s8 board column */
    ENTRY_Y          = 0x09   /* s8 board row */
};
/* ---- board object (battle->BT_BOARD) ---- */
enum {
    BOARD_WIDTH      = 0x04,  /* s16 */
    BOARD_HEIGHT     = 0x06,  /* s16 */
    BOARD_FLAGS      = 0x08,  /* u8[y*16 + x] per-square flag bytes; 0x10 = playable */
    BOARD_ROW_STRIDE = 16
};
/* ---- stack slots of port_AI_PlanEscapeArkz ---- */
enum {
    ESC_STK_REGION     = 0x08,
    ESC_STK_COST_MAP   = 0x48,
    ESC_STK_THREAT_MAP = 0x148
};
/* ---- stack slots of port_AI_ScoreArkz_7a ---- */
enum {
    PLC_STK_VCROSS     = 0x08,
    PLC_STK_CROSS_Z    = 0x10,  /* z component of the cross product (vcross + 8) */
    PLC_STK_VDIR       = 0x14,
    PLC_STK_VREF       = 0x20,
    PLC_STK_INTER      = 0x2C,
    PLC_STK_LINE       = 0x6C,
    PLC_STK_PLAYABLE   = 0xAC,
    PLC_STK_COST_MAP   = 0xEC
};
/* ---- stack slots of port_AI_ScoreArkz_5c_65 ---- */
enum {
    PICK_STK_ACTION_MODE = 0x10,  /* s32 out of ChooseActionCard (1 / >=2 raise weight 0x64 / 0x65) */
    PICK_STK_CUM         = 0x14,  /* s32[4] cumulative weights at 0x14,0x18,0x1C,0x20 */
    PICK_STK_CUM_1       = 0x18,
    PICK_STK_CUM_2       = 0x1C,
    PICK_STK_CUM_3       = 0x20,
    PICK_STK_CAND        = 0x24,  /* u32[4] candidates: highest, lowest, ChooseActionCard, random */
    PICK_STK_CAND_LOWEST = 0x28,
    PICK_STK_CAND_ACTION = 0x2C,  /* ChooseActionCard's pick */
    PICK_STK_CAND_RANDOM = 0x30,
    PICK_STK_CAND_LIST   = 0x34,
    PICK_STK_REGION_B    = 0x4C,
    PICK_STK_REGION_A    = 0x8C,
    PICK_STK_INFO        = 0xCC,
    PICK_STK_ACTION_OUT  = 0x08,  /* ChooseActionCard out parameter */
    PICK_STK_RANDOM_IDX  = 0x0C   /* shuffled index result */
};

static inline u32 sign_extend16(s32 v) { return (u32)(s32)(s16)v; }

static inline double g_f64(CPUState* ctx, u32 a) {
    union { u64 u; double d; } x;
    x.u = ((u64)g_u32(ctx, a) << 32) | g_u32(ctx, a + 4);
    return x.d;
}

static inline u32 f32_bits(float f) { union { u32 u; float f; } x; x.f = f; return x.u; }

/* the PowerPC fctiwz: truncate toward zero, saturating; NaN gives the minimum */
static inline s32 ppc_fctiwz(double d) {
    if (d != d) return (s32)0x80000000;
    if (d >= 2147483648.0) return 0x7FFFFFFF;
    if (d <= -2147483648.0) return (s32)0x80000000;
    return (s32)d;
}

/* ====================================================================================
 * PSO3_AI_PlanEscapeArkz (0x8025E8F0, 156 instructions) - the same as the Hunter escape.
 *   r3 ai     the AI context
 *   r4 step   the plan step to fill (0xB4 bytes)
 *   r5 tgt    pointer whose first s16 is the target card id
 * When the AI controls a card and the controlled slot is its own card, take min(3, move
 * range), build a threat map and a move-cost map, threshold the cost map to a region and scan
 * the ring offsets for the reachable passable square with the lowest threat (ties: lowest move
 * cost, later squares win a tie). If that square differs from the card's own square, write an
 * escape step (action 3, kind 1, label "escape"). No result.
 * ==================================================================================== */
void port_AI_PlanEscapeArkz(CPUState* ctx) {
    const u32 ai = ctx->gpr[3], step = ctx->gpr[4], tgt = ctx->gpr[5];
    const u32 SIZE = 0x290;
    const u32 sp = port_frame_enter(ctx, SIZE);
    const u32 threat_map = sp + ESC_STK_THREAT_MAP, cost_map = sp + ESC_STK_COST_MAP, region = sp + ESC_STK_REGION;

    const u32 battle = g_u32(ctx, ai + AI_BATTLE);
    const u32 slot = guest_call(ctx, K_GetCardSlot, battle, sign_extend16(g_s16(ctx, ai + AI_PLAYER)), 0);

    if (g_s32(ctx, ai + AI_CONTROL_FLAG) >= 1 && g_u32(ctx, ai + AI_OWN_SLOT) == slot) {
        s32 range = (s32)guest_call(ctx, K_GetEffectiveMoveRange, g_u32(ctx, ai + AI_BATTLE), slot);
        if (range > 3) range = 3;

        guest_call(ctx, K_CostMap_Init, threat_map, 0);
        guest_call(ctx, K_CostMap_Init, cost_map, 0);
        u32 team0 = guest_call(ctx, K_PlayerIsTeamZero, g_u32(ctx, ai + AI_BATTLE), sign_extend16(g_s16(ctx, ai + AI_PLAYER)));
        guest_call(ctx, K_BuildThreatMap, threat_map, g_u32(ctx, ai + AI_BATTLE) + (team0 << 6) + BT_TEAM_REGIONS);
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
        s32 best_x = (s32)ctx->gpr[24], best_y = (s32)ctx->gpr[23];  /* undefined unless found */
        int found = 0;
        for (s32 i = 0; i < count; i++, ring += 4) {
            s32 x = g_s8(ctx, slot + SL_X) + g_s16(ctx, ring);
            s32 y = g_s8(ctx, slot + SL_Y) + g_s16(ctx, ring + 2);
            if (!guest_call(ctx, K_Board_IsPassable, (u32)x, (u32)y)) continue;
            if (!guest_call(ctx, K_GridRegion_TestBit, region, (u32)x, (u32)y)) continue;
            s32 threat = (s32)guest_call(ctx, K_CostMap_Get, threat_map, (u32)x, (u32)y);
            s32 cost = (s32)guest_call(ctx, K_CostMap_Get, cost_map, (u32)x, (u32)y);
            /* keep the lowest threat, then the lowest move cost; later squares win ties */
            if (best_threat < threat) continue;
            if (best_threat == threat && best_cost < cost) continue;
            best_threat = threat; best_cost = cost; best_x = x; best_y = y; found = 1;
        }

        int moved = !(g_s8(ctx, slot + SL_X) == best_x && g_s8(ctx, slot + SL_Y) == best_y);
        if (found && moved) {
            g_w32(ctx, step + ST_ACTION_TYPE, 3);
            g_w16(ctx, step + ST_TARGET_ID, g_u16(ctx, tgt));
            g_w16(ctx, step + ST_OWNER, g_u16(ctx, ai + AI_PLAYER));
            g_w32(ctx, step + ST_KIND, 1);
            g_w32(ctx, step + ST_MOVE_COST, (u32)best_cost);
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
 * PSO3_AI_ScoreArkz_7a (0x8025EB60, 458 instructions) - where to place a monster card.
 *   r3 ai       the AI context
 *   r4 out_x    receives the chosen column (s32 store)
 *   r5 out_y    receives the chosen row
 *   r6 arg_mark passed through to HandUI_MarkPlayableSquares as its second argument
 *   r7 card_id  pointer to the s16 id of the card being set
 * Marks the playable squares into a region, finds the reference card (the nearest same-team
 * card when the set card is the own card, else the card of the player/slot the id belongs to),
 * and picks a square: first the lowest-cost playable square on the line to that card that is
 * not in the own team area; else, by the direction of the card relative to the own card (an
 * 8-sector angle test) the first passable playable square from a per-sector list; else the
 * lowest-cost playable square anywhere. No result (r3 undefined).
 * Calls the object returned by ActionList_FindActive through its vtable slot 0x58.
 * ==================================================================================== */
void port_AI_ScoreArkz_7a(CPUState* ctx) {
    const u32 ai = ctx->gpr[3], out_x = ctx->gpr[4], out_y = ctx->gpr[5];
    const u32 arg_mark = ctx->gpr[6], id_ptr = ctx->gpr[7];
    const u32 SIZE = 0x260;
    const u32 sp = port_frame_enter(ctx, SIZE);
    const u32 playable = sp + PLC_STK_PLAYABLE;  /* region: playable squares */
    const u32 cost_map = sp + PLC_STK_COST_MAP;  /* move cost from the reference card */
    const u32 line = sp + PLC_STK_LINE;      /* region: the line to the reference card */
    const u32 inter = sp + PLC_STK_INTER;     /* region: scratch intersection */
    const u32 vref = sp + PLC_STK_VREF;      /* 3 floats: the reference direction */
    const u32 vdir = sp + PLC_STK_VDIR;      /* 3 floats: direction own card -> reference card */
    const u32 vcross = sp + PLC_STK_VCROSS;    /* 3 floats: cross product result */

    #define BATTLE() g_u32(ctx, ai + AI_BATTLE)
    #define PLAYER() sign_extend16(g_s16(ctx, ai + AI_PLAYER))

    guest_call(ctx, K_GridRegion_Init, playable, 0);
    guest_call(ctx, K_GridRegion_Clear, playable);
    g_w32(ctx, BATTLE() + BT_MODE, 3);

    /* the active action-list object; its vtable (at +8) slot 0x58 gives the value to mark with */
    u32 obj = guest_call(ctx, K_ActionList_FindActive, ai);
    u32 fn = g_u32(ctx, g_u32(ctx, obj + 8) + 0x58);
    u32 marked = guest_call(ctx, fn, obj);
    guest_call(ctx, K_MarkPlayableSquares, BATTLE(), arg_mark, marked);

    /* collect the playable squares (flag 0x10 of each board byte) into the region */
    s32 width = g_s16(ctx, g_u32(ctx, BATTLE() + BT_BOARD) + BOARD_WIDTH);
    s32 height = g_s16(ctx, g_u32(ctx, BATTLE() + BT_BOARD) + BOARD_HEIGHT);
    for (s32 y = 0; y < height; y++) {
        for (s32 x = 0; x < width; x++) {
            u32 board = g_u32(ctx, BATTLE() + BT_BOARD);
            if (g_u8(ctx, board + (u32)x + BOARD_FLAGS + (u32)y * BOARD_ROW_STRIDE) & 0x10)
                guest_call(ctx, K_GridRegion_SetBit, playable, (u32)x, (u32)y);
        }
    }

    const u32 slot = guest_call(ctx, K_GetCardSlot, BATTLE(), PLAYER(), 0);
    u32 ref = ctx->gpr[23];  /* the reference card slot (undefined if no card is found) */

    if (g_s16(ctx, id_ptr) == g_s16(ctx, slot + SL_CARD_ID)) {
        /* the set card is the own card: reference = the nearest card of the own team */
        s32 best_dist = 0x7F;
        u32 team = guest_call(ctx, K_PlayerIsTeamZero, BATTLE(), PLAYER());
        for (s32 p = 0; p < 4; p++) {
            u32 pteam = guest_call(ctx, K_GetPlayerTeam, BATTLE(), sign_extend16(p));
            if (team != pteam) continue;
            s32 n = (s32)guest_call(ctx, K_CountLiveCards, BATTLE(), sign_extend16(p));
            if (guest_call(ctx, K_GetPlayerField28, BATTLE(), sign_extend16(p)) == 0) n = 1;
            for (s32 c = 0; c < n; c++) {
                u32 cand = guest_call(ctx, K_GetCardSlot, BATTLE(), sign_extend16(p), (u32)c);
                s32 d = (s32)guest_call(ctx, K_GridDistance,
                                        (u32)g_s8(ctx, slot + SL_X), (u32)g_s8(ctx, slot + SL_Y),
                                        (u32)g_s8(ctx, cand + SL_X), (u32)g_s8(ctx, cand + SL_Y));
                if (best_dist > d) { best_dist = d; ref = cand; }
            }
        }
    } else {
        /* reference = the card of the acting player (own slot 0) or the slot found by id */
        u32 player = guest_call(ctx, K_CardHandle_GetPlayerIndex_b, (u32)g_s16(ctx, id_ptr));
        if (guest_call(ctx, K_GetPlayerField28, BATTLE(), player) == 0)
            ref = guest_call(ctx, K_GetCardSlot, BATTLE(), player, 0);
        else
            ref = guest_call(ctx, K_FindCardSlotById, BATTLE(), (u32)g_s16(ctx, id_ptr));
    }

    u32 d8 = guest_call(ctx, K_GetD8, BATTLE());
    int found = 0;
    s32 bx = -1, by = -1;
    guest_call(ctx, K_CostMap_Init, cost_map, 0);
    guest_call(ctx, K_EvaluateMoveWrapper, cost_map, (u32)g_s8(ctx, ref + SL_X), (u32)g_s8(ctx, ref + SL_Y),
               0x7F, BATTLE() + BT_COST_ARG, BATTLE(), 3);

    /* the line from the own card to the reference card, without the own square */
    guest_call(ctx, K_GridRegion_Init, line, 0);
    guest_call(ctx, K_GridRegion_DrawLine, line, (u32)g_s8(ctx, slot + SL_X), (u32)g_s8(ctx, slot + SL_Y),
               (u32)g_s8(ctx, ref + SL_X), (u32)g_s8(ctx, ref + SL_Y));
    guest_call(ctx, K_GridRegion_ClearBit, line, (u32)g_s8(ctx, slot + SL_X), (u32)g_s8(ctx, slot + SL_Y));

    guest_call(ctx, K_GridRegion_Init, inter, 0);
    guest_call(ctx, K_GridRegion_Intersect, inter,
               BATTLE() + g_u32(ctx, ai + AI_TEAM_AREA) * 0x40 + BT_TEAM_REGIONS, line);
    if (!guest_call(ctx, K_GridRegion_AnyBit, inter)) {
        /* the line stays outside the own team area: take its cheapest playable square */
        guest_call(ctx, K_GridRegion_Intersect, line, line, playable);
        s32 best = 0x7F;
        for (s32 y = 0; y < height; y++) {
            for (s32 x = 0; x < width; x++) {
                if (!guest_call(ctx, K_GridRegion_TestBit, line, (u32)x, (u32)y)) continue;
                s32 c = (s32)guest_call(ctx, K_CostMap_Get, cost_map, (u32)x, (u32)y);
                if (best > c) { best = c; bx = x; by = y; found = 1; }
            }
        }
    }

    if (!found) {
        /* the reference position: its card square, or its entry in the battle's card list */
        s32 rx = g_s8(ctx, ref + SL_X), ry = g_s8(ctx, ref + SL_Y);
        u32 rid = sign_extend16(g_s16(ctx, ref + SL_CARD_ID));
        if ((s16)guest_call(ctx, K_TeamSlots_FindIndexById, d8, rid) == -1) {
            u32 live = guest_call(ctx, K_IsPlayerSlotLive, d8, rid);
            u32 entry = guest_call(ctx, K_FindCardEntry, d8, live);
            if (entry != 0) { rx = g_s8(ctx, entry + ENTRY_X); ry = g_s8(ctx, entry + ENTRY_Y); }
        }

        /* 1 when weight 0x7A is exactly 1 */
        int w7a = (guest_call(ctx, K_GetWeight, ai + AI_WEIGHTS, 0x7A) == 1);

        /* angle of (reference - own) from the reference vector, in 8 sectors */
        for (u32 i = 0; i < 12; i += 4) {
            g_w32(ctx, vref + i, g_u32(ctx, K_Vec0Init + i));
            g_w32(ctx, vdir + i, g_u32(ctx, K_Vec1Init + i));
        }
        /* (the original converts ints to float through the 2^52 double trick; (float)(s32) is the same) */
        g_w32(ctx, vdir + 0, f32_bits((float)(rx - g_s8(ctx, slot + SL_X))));
        g_w32(ctx, vdir + 4, f32_bits((float)(ry - g_s8(ctx, slot + SL_Y))));
        guest_call(ctx, K_Vec3_Normalize, vdir);
        guest_call(ctx, K_Vec3_Dot, vref, vdir);       /* f1 = dot */
        guest_call(ctx, K_Float_Round4);               /* f1 = rounded dot */
        double scaled = g_f64(ctx, K_AngleScale) * ctx->fpr[1];
        double back = (double)ppc_fctiwz(scaled);
        float angle = (float)(g_f64(ctx, K_AngleUnscale) * back);
        guest_call(ctx, K_Vec3_Cross, vref, vdir, vcross);
        float cross_z = g_f32(ctx, sp + PLC_STK_CROSS_Z);
        if (cross_z >= g_f32(ctx, K_R2 - R2_F32_ZERO))
            angle = (float)((double)g_f32(ctx, K_R2 - R2_F32_360) - (double)angle);

        /* sector bounds in degrees: 315, 45, 135, 225 (c90 / c94 / c9c / c98 keep the pool offsets) */
        const float c90 = g_f32(ctx, K_R2 - R2_F32_315), c94 = g_f32(ctx, K_R2 - R2_F32_45);
        const float c9c = g_f32(ctx, K_R2 - R2_F32_135), c98 = g_f32(ctx, K_R2 - R2_F32_225);
        /* sector 0 = around 0 deg (315..45), 1 = 45..135, 2 = 135..225, 3 = 225..315 */
        s32 sector;
        if ((c90 <= angle) || (angle < c94)) sector = 0;
        else if ((c94 <= angle) && (angle < c9c)) sector = 1;
        else if ((c9c <= angle) && (angle < c98)) sector = 2;
        else sector = 3;

        /* the sector's candidate list: 14 words, bit 31 = relative to the reference square */
        u32 list = (w7a ? K_SectorTableOn : K_SectorTableOff) + (u32)sector * 0x38;
        u32 offs = K_OffsetTable + g_u32(ctx, K_RangeStartTable + 4) * 4;
        for (s32 k = 0; k < 14; k++, list += 4) {
            u32 word = g_u32(ctx, list);
            s32 sx, sy;
            if (word >> 31) { sx = rx; sy = ry; }
            else { sx = g_s8(ctx, slot + SL_X); sy = g_s8(ctx, slot + SL_Y); }
            u32 o = offs + (word & 0x7FFFFFFFu) * 4;
            sx += g_s16(ctx, o);
            sy += g_s16(ctx, o + 2);
            if (!guest_call(ctx, K_Board_IsPassable, (u32)sx, (u32)sy)) continue;
            if (!guest_call(ctx, K_GridRegion_TestBit, playable, (u32)sx, (u32)sy)) continue;
            bx = sx; by = sy; found = 1;
            break;
        }
    }

    if (!found) {
        /* last resort: the cheapest playable square on the board */
        s32 best = 0x7F;
        for (s32 y = 0; y < height; y++) {
            for (s32 x = 0; x < width; x++) {
                if (!guest_call(ctx, K_GridRegion_TestBit, playable, (u32)x, (u32)y)) continue;
                s32 c = (s32)guest_call(ctx, K_CostMap_Get, cost_map, (u32)x, (u32)y);
                if (best > c) { best = c; bx = x; by = y; }
            }
        }
    }

    g_w32(ctx, out_x, (u32)bx);
    g_w32(ctx, out_y, (u32)by);
    #undef BATTLE
    #undef PLAYER
    port_frame_leave(ctx, SIZE);
}

/* ====================================================================================
 * PSO3_AI_ScoreArkz_5c_65 (0x8025F288, 283 instructions) - the Arkz card picker.
 *   r3 ai   the AI context
 * Returns r3 = the picked candidate card handle, or 0 for none.
 *  1. If a "combo" card exists in the candidate list, dispatch it by card class; a valid
 *     answer is stored (s16 at ai+0xC04) and the combo card is returned.
 *  2. Otherwise, among candidate cards whose record kind (+0x44) is 3, remember the highest
 *     and lowest value (+0x45), collect all of them, run ChooseActionCard, and pick a random
 *     one of them as the "any" candidate.
 *  3. Weight the four candidates (highest, lowest, ChooseActionCard's pick, random) with the
 *     Arkz weights 0x5C..0x65 (adjusted by whether enemy/own cards are in range and by the
 *     option count) and draw one by a weighted roll (rand()). Returns 0 if all weights are 0.
 * Host-side effect: rand() draws (shared RNG state) in both ChooseActionCard/shuffle and here.
 * ==================================================================================== */
void port_AI_ScoreArkz_5c_65(CPUState* ctx) {
    const u32 ai = ctx->gpr[3];
    const u32 SIZE = 0x190;
    const u32 sp = port_frame_enter(ctx, SIZE);
    const u32 cand = sp + PICK_STK_CAND;       /* u32[4] candidates: highest, lowest, ChooseActionCard, random */
    const u32 cand_list = sp + PICK_STK_CAND_LIST;  /* u32[] all monster candidates */
    const u32 cum = sp + PICK_STK_CUM;        /* s32[4] cumulative weights (0x14,0x18,0x1c,0x20) */
    const u32 info = sp + PICK_STK_INFO;       /* player info for the dispatch */
    const u32 region_a = sp + PICK_STK_REGION_A, region_b = sp + PICK_STK_REGION_B;
    #define W(id) ((s32)guest_call(ctx, K_GetWeight, ai + AI_WEIGHTS, (id)))
    #define BATTLE() g_u32(ctx, ai + AI_BATTLE)

    u32 result = 0;
    const u32 count_n = g_u32(ctx, ai + AI_CARD_COUNT);

    /* 1. the combo card, when it is among the candidates */
    u32 combo = guest_call(ctx, K_FindComboSlot, ai);
    if (combo != 0) {
        int found = 0;
        for (s32 i = 0; i < (s32)count_n; i++)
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

    /* 2. highest / lowest value monster candidates and the list of all of them */
    for (u32 i = 0; i < 4; i++) g_w32(ctx, cand + i * 4, 0);
    s32 hi = 0, lo = 0x3E8, n_monsters = 0;
    for (s32 i = 0; i < g_s32(ctx, ai + AI_CARD_COUNT); i++) {
        u32 h = g_u32(ctx, ai + AI_CARDS + (u32)i * 4);
        u32 rec = guest_call(ctx, K_CardTable_GetRecordById, sign_extend16(g_s16(ctx, h + HANDLE_CARD_ID)));
        u32 kind = g_u8(ctx, rec + REC_KIND);
        s32 val = g_s8(ctx, rec + REC_VALUE);
        if (kind != 3) continue;
        if (hi < val) { hi = val; g_w32(ctx, cand + 0, h); }
        if (lo > val) { lo = val; g_w32(ctx, cand + 4, h); }
        g_w32(ctx, cand_list + (u32)n_monsters * 4, h);
        n_monsters++;
    }
    guest_call(ctx, K_ChooseActionCard, ai, sp + PICK_STK_CAND_ACTION, sp + PICK_STK_ACTION_OUT, sp + PICK_STK_ACTION_MODE);
    if (n_monsters > 0) {
        guest_call(ctx, K_Rand_ShuffledIndices, sp + PICK_STK_RANDOM_IDX, 1, (u32)n_monsters);
        u32 idx = g_u32(ctx, sp + PICK_STK_RANDOM_IDX);
        g_w32(ctx, sp + PICK_STK_CAND_RANDOM, g_u32(ctx, cand_list + idx * 4));
    }

    /* the situation: is an enemy / own area card within the radius of the own card? */
    u32 slot = guest_call(ctx, K_GetCardSlot, BATTLE(), sign_extend16(g_s16(ctx, ai + AI_PLAYER)), 0);
    u32 team0 = guest_call(ctx, K_PlayerIsTeamZero, BATTLE(), sign_extend16(g_s16(ctx, ai + AI_PLAYER)));
    int own_area = 0, team_area = 0;
    guest_call(ctx, K_GridRegion_Init, region_a, 0);
    guest_call(ctx, K_GridRegion_Init, region_b, 0);
    s32 sx = g_s8(ctx, slot + SL_X), sy = g_s8(ctx, slot + SL_Y);
    guest_call(ctx, K_GridRegion_BuildRadius, region_a, (u32)sx, (u32)sy, 1);
    guest_call(ctx, K_GridRegion_ClearBit, region_a, (u32)sx, (u32)sy);
    guest_call(ctx, K_GridRegion_Intersect, region_b, region_a,
               BATTLE() + g_u32(ctx, ai + AI_TEAM_AREA) * 0x40 + BT_TEAM_REGIONS);
    if ((s32)guest_call(ctx, K_GridRegion_PopCount, region_b) > 0) own_area = 1;
    guest_call(ctx, K_GridRegion_Intersect, region_b, region_a, BATTLE() + (team0 << 6) + BT_TEAM_REGIONS);
    if ((s32)guest_call(ctx, K_GridRegion_PopCount, region_b) > 0) team_area = 1;

    /* 3. cumulative weights of the four candidates */
    s32 options = g_s32(ctx, ai + AI_OPTION_COUNT) - 1;

    /* candidate 1 (highest value monster): weight 0x5C */
    s32 w1 = W(0x5C);
    if (g_u32(ctx, sp + PICK_STK_CAND) == 0 || w1 < 0) w1 = 0;
    g_w32(ctx, sp + PICK_STK_CUM, (u32)w1);

    /* candidate 2 (lowest value monster): 0x5D, +0x60 when no own-area card is near, +0x61 when a team-area card is */
    s32 w2 = W(0x5D);
    if (!own_area) w2 += W(0x60);
    if (team_area) w2 += W(0x61);
    if (g_u32(ctx, sp + PICK_STK_CAND_LOWEST) == 0 || w2 < 0) w2 = 0;
    s32 cum2 = w1 + w2;
    g_w32(ctx, sp + PICK_STK_CUM_1, (u32)cum2);

    /* candidate 3 (ChooseActionCard): 0x5E, + 0x62/0x63 by option count, + 0x64/0x65 by its mode */
    s32 w3 = W(0x5E);
    if (options == 0) w3 += W(0x62);
    else if (options == 1) w3 += W(0x63);
    s32 mode = g_s32(ctx, sp + PICK_STK_ACTION_MODE);
    if (mode == 1) w3 += W(0x64);
    else if (mode >= 2) w3 += W(0x65);
    if (g_u32(ctx, sp + PICK_STK_CAND_ACTION) == 0 || w3 < 0) w3 = 0;
    s32 cum3 = cum2 + w3;
    g_w32(ctx, sp + PICK_STK_CUM_2, (u32)cum3);

    /* candidate 4 (random monster): weight 0x5F */
    s32 w4 = W(0x5F);
    if (g_u32(ctx, sp + PICK_STK_CAND_RANDOM) == 0 || w4 < 0) w4 = 0;
    s32 total = cum3 + w4;
    g_w32(ctx, sp + PICK_STK_CUM_3, (u32)total);
    if (total <= 0) { result = 0; goto done; }

    /* the weighted roll: rand() / 32768 * total, truncated, against the cumulative weights */
    {
        s32 r = (s32)guest_call(ctx, K_Rand);
        float fr = (float)r;
        float scale = g_f32(ctx, K_R2 - R2_F32_1_OVER_32768);
        float f1 = (float)((double)scale * (double)fr);
        float ft = (float)total;
        float f0 = (float)((double)ft * (double)f1);
        s32 pick = ppc_fctiwz((double)f0);
        u32 which = 4;
        for (u32 i = 0; i < 4; i++) {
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
