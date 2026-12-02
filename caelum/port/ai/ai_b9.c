/* ai_b9.c - readable ports of fourteen AI-planner functions around the planner driver
 * (draft ai_b9).
 *
 *   0x8025F6F4  PSO3_AI_PlanSetCardArkz          plan step "set a card" (Arkz)
 *   0x8025F85C  PSO3_AI_Sim_ApplyChosenAction    apply a chosen plan step to the sim board
 *   0x8025F9C8  PSO3_AI_SnapshotBoard            replace the private sim board
 *   0x8025FA40  PSO3_AI_TryUseCustomWeightTable  use a per-map custom weight table
 *   0x8025FB2C  PSO3_AI_SelectWeightTableForCtx  select a weight record for the AI
 *   0x8025FCB0  PSO3_AI_InitForPlayer            (re)initialise the AI for its player
 *   0x8025FDA0  PSO3_AI_WeightHandle_Create      AI object constructor
 *   0x8025FE00  PSO3_AI_Sim_PlaceCardViaThunk    PlaceCard pass-through
 *   0x8025FE20  PSO3_AI_Sim_PlaceCard_Thunk      PlaceCard with y = -1
 *   0x8025FEA4  PSO3_AI_SendCommand              emit the committed plan step
 *   0x8025FFEC  PSO3_AI_LogThinkingTime          the AI per-frame think state machine
 *   0x8026015C  PSO3_AI_PlanRecord_Copy          copy a 0x80-byte plan record
 *   0x802602BC  PSO3_AI_ScoreHunter_Dispatch     Hunter: append candidate entries (dispatch)
 *   0x80260398  PSO3_AI_ScoreHunter_SelfStateCombined  Hunter: append candidate entries (self+state)
 *
 * All work on the game's own memory (see port.h). "ai" is the AI context object.
 */
#include "port.h"

/* ---- game functions called (addresses of the recompiled originals) ---- */
static const u32 K_GetD8                = PSO3_Obj_GetD8; /* (battle) -> battle sub-object */
static const u32 K_GetAbilityRecordById = PSO3_AbilityCtx_GetRecordById; /* (d8, card id) -> card record (type at +0x44) */
static const u32 K_ScoreArkz_5c_65      = PSO3_AI_ScoreArkz_5c_65; /* (ai, pos) -> picked card entry or 0 */
static const u32 K_ScoreArkz_7a         = PSO3_AI_ScoreArkz_7a; /* (ai, out_a, out_b, card, pos) */
static const u32 K_ComputeSetCost       = PSO3_Card_ComputeSetCost; /* (d8, player, card id) -> cost */
static const u32 K_IsPlayerSlotLive_A   = PSO3_Battle_IsPlayerSlotLive_ThunkA; /* (d8, player, cost) - result unused */
static const u32 K_PlaceCard            = PSO3_AI_Sim_PlaceCard; /* (battle, slot, x, y) */
static const u32 K_PlaceCard_Thunk      = PSO3_AI_Sim_PlaceCard_Thunk; /* (battle, slot, x) */
static const u32 K_PlaceCardViaThunk    = PSO3_AI_Sim_PlaceCardViaThunk; /* (battle, slot, x, y) */
static const u32 K_BuildLineSegmentsAndResolveWarp = PSO3_AI_BuildLineSegmentsAndResolveWarp; /* (battle, slot, x, y) */
static const u32 K_FindCardSlotById     = PSO3_AI_Sim_FindCardSlotById; /* (battle, card id) -> slot ptr */
static const u32 K_FindOrInitPlayerCardSlot = PSO3_Battle_FindOrInitPlayerCardSlot; /* (battle, slot ptr array, count) */
static const u32 K_BoardSim_Release     = PSO3_AI_BoardSim_Release; /* (board, 1) */
static const u32 K_BoardSim_Create      = PSO3_AI_BoardSim_Create; /* (player) -> board */
static const u32 K_BoardSim_PostCreate  = PSO3_AI_Sim_IsValidPlayerIndex_Thunk2; /* (board, player) */
static const u32 K_Map_CpuGroupIndex    = PSO3_Map_CpuGroupIndex; /* () -> 0..2 or -1 */
static const u32 K_SelectWeightRecord   = PSO3_AI_SelectWeightRecord; /* (weights, table id, arg) */
static const u32 K_BuildCustomWeightRecord = PSO3_AI_BuildCustomWeightRecord; /* (weights, id, record, record + 0x10) */
static const u32 K_FindWeightRecord     = PSO3_AI_FindWeightRecord; /* (weights, table id) */
static const u32 K_Struct_InitMinus1And0= PSO3_Struct_InitMinus1And0_8026B210; /* (weights) */
static const u32 K_ResetPhaseState      = PSO3_AI_ResetPhaseState; /* (ai) */
static const u32 K_PhaseTimerReset_Thunk3 = PSO3_TCardRuler_PhaseTimerReset_Thunk3; /* (committed plan array) */
static const u32 K_Object_CheckState59dc= PSO3_Object_CheckState59dc; /* (game state) -> bool */
static const u32 K_GetPlayerBlock38     = PSO3_Battle_GetPlayerBlock38_8022C75C; /* (player) -> block ptr or 0 */
static const u32 K_CardRef_ToDeckCardId = PSO3_CardRef_ToDeckCardId; /* (card ref) -> deck card id */
static const u32 K_Table80422788_FindIndex = PSO3_Table80422788_FindIndex; /* (deck card id) -> index */
static const u32 K_AITalk_SetProfileForSpeaker = PSO3_AITalk_SetProfileForSpeaker; /* (player, index) */
static const u32 K_Ctx_Construct        = PSO3_AI_Ctx_Construct; /* (ai) */
static const u32 K_WeightHandle_Construct = PSO3_AI_WeightHandle_Construct; /* (weights) */
static const u32 K_IsEnabled            = PSO3_AI_IsEnabled; /* (ai) */
static const u32 K_ActionList_GetActiveField194 = PSO3_ActionList_GetActiveField194_801E5E20; /* (arg) -> action record ptr */
static const u32 K_FindCardSlotAnyPlayer= PSO3_Battle_FindCardSlotAnyPlayer; /* (card id) -> slot ptr or 0 */
static const u32 K_PhaseTimerReset      = PSO3_TCardRuler_PhaseTimerReset; /* (action record) */
static const u32 K_Struct98_AppendSequential6 = PSO3_Struct98_AppendSequential6; /* (plan array, step) */
static const u32 K_PlanRecord_Copy      = PSO3_AI_PlanRecord_Copy; /* (dst, src) */
static const u32 K_GetCardSlot          = PSO3_AI_Sim_GetCardSlot; /* (battle, player, index) -> slot ptr */
static const u32 K_SetAnalysisFlags3C   = PSO3_TCardAIAnalysis_SetFlags3C; /* (ai, flags) */
static const u32 K_OSReport             = SDK_OSReport;
static const u32 K_TimeNow              = 0x8038D970u; /* () -> OSGetTime() / 64 as 32 bit */
static const u32 K_TimeDiff             = 0x8038D9A0u; /* (a, b) -> b - a */
static const u32 K_TimeToUnits          = 0x8038D9A8u; /* (ticks) -> log units */
static const u32 K_PlanDriver           = PSO3_AI_PlanDriver; /* (ai, phase) -> done flag */
static const u32 K_CountLiveCards       = PSO3_AI_Sim_CountLiveCards; /* (battle, player) -> count */
static const u32 K_ScoreHunter_Target_1f_26 = PSO3_AI_ScoreHunter_Target_1f_26; /* (ai, player) -> score */
static const u32 K_ScoreHunter_TargetPriority_27_36 = PSO3_AI_ScoreHunter_TargetPriority_27_36; /* (ai, slot) -> score */
static const u32 K_ScoreHunter_0a_11    = PSO3_AI_ScoreHunter_0a_11; /* (ai, player) -> score */
static const u32 K_ScoreHunter_12_1e    = PSO3_AI_ScoreHunter_12_1e; /* (ai, slot) -> score */
static const u32 K_SelectWeightTableForCtx = PSO3_AI_SelectWeightTableForCtx;
static const u32 K_TryUseCustomWeightTable = PSO3_AI_TryUseCustomWeightTable;
static const u32 K_SnapshotBoard        = PSO3_AI_SnapshotBoard;
static const u32 K_SendCommand          = PSO3_AI_SendCommand;

/* ---- game data ---- */
static const u32 K_CtxVtable            = G_CTX_VTABLE; /* AI object vtable (stored at ai+0x18) */
static const u32 K_GameState            = G_GAME_STATE; /* +4 counter, +0x2434 + group*4 table ids,
                                                          +0x20F8 + group*0x114 custom tables */
static const u32 K_DefaultTableIds      = G_DEFAULT_TABLE_IDS; /* s32[player]: default weight-table id */
static const u32 K_ModeVar              = 0x80581F20u - 0x440Cu; /* r13-0x440c: game mode word */
static const u32 K_ReportThinkFmt       = G_REPORT_THINK_FMT; /* OSReport format of the thinking time */
static const u32 K_ReportSendFmt        = G_REPORT_SEND_FMT; /* OSReport string printed by SendCommand */
static const u32 K_TimeBase             = G_TIME_BASE; /* double: int-to-float magic constant */
static const u32 K_TimeDivisor          = G_TIME_DIVISOR; /* double: divisor of the thinking-time value */

/* ---- the AI context ("ai") fields ---- */
enum {
    AI_VTABLE        = 0x18,  /* vtable pointer (slot at +0x18 is called by the constructor) */
    AI_PLAYER        = 0x1C,  /* s16 player index the AI plays for */
    AI_TABLE_ID      = 0x20,  /* s32 weight-table id (-1 = none) */
    AI_MODE          = 0x28,  /* s32 plan-step mode: 2, 3 or 4 selects the step type to send */
    AI_CANCEL        = 0x34,  /* nonzero: the AI is cancelled */
    AI_COUNTDOWN     = 0x48,  /* think countdown (frames) */
    AI_STATE         = 0x4C,  /* think state: 0 snapshot, 1 plan, 2 wait, then send */
    AI_CARD_COUNT    = 0x6C,  /* s32 number of candidate cards */
    AI_CAND_ARRAY    = 0x98,  /* candidate entries, 0x10 bytes each */
    AI_CAND_COUNT    = 0x2D8, /* number of candidate entries */
    AI_WEIGHTS       = 0x2DC, /* the weight table object */
    AI_STEPS         = 0x2E8, /* candidate plan steps, stride 0xB4 */
    AI_STEP_COUNT    = 0x720, /* s32 number of steps at AI_STEPS */
    AI_COMMITTED     = 0x7C0, /* committed plan array */
    AI_BATTLE        = 0xC00, /* the private sim board */
    AI_PICKED_SLOT   = 0xC04  /* s16 result slot of the dispatch path */
};
/* ---- the player block (GetPlayerBlock38) ---- */
enum { PLAYERBLOCK_DECK = 0x2A };  /* s16 deck card refs of a player block */
/* ---- vtable of the AI object ---- */
enum { AI_VSLOT_INIT = 0x18 };     /* virtual init call made by the constructor */
/* ---- a candidate entry (0x10 bytes at ai + 0x98 + n*0x10) ---- */
enum {
    CE_CARD_ID       = 0x00,  /* s16 card id */
    CE_KIND          = 0x04,  /* 0 lone self-state, 1 target, 2 other, 3 priority target */
    CE_SCORE         = 0x08,  /* s32 score */
    CE_STRIDE        = 0x10
};
/* ---- the sim board object ("battle", ai[0xC00]) ---- */
enum {
    BT_PLAYERS       = 0x10,  /* player array base pointer */
    BT_PLAYER_STRIDE = 0x175C,
    PL_FIELD_8       = 0x08,  /* running resource (decreased by the step cost) */
    PL_FIELD_C       = 0x0C,  /* running resource (decreased by the step cost) */
    PL_SLOTS         = 0x30,  /* card slots, stride 0x4C */
    PL_SLOT_STRIDE   = 0x4C
};
/* ---- the plan step (0xB4 bytes) ---- */
enum {
    ST_ACTION_TYPE   = 0x00,  /* 2 set card, 3 move, 4 attack combo */
    ST_ACTOR         = 0x08,
    ST_SOURCE_FIELD  = 0x0C,
    ST_SOURCE_INST   = 0x10,
    ST_COMBO_IDS     = 0x16,  /* s16[8] card ids of a combo, -1 ends the list */
    ST_TARGET_X      = 0x74,
    ST_TARGET_Y      = 0x78,
    ST_MOVE_COST     = 0x84,
    ST_OWNER         = 0x88,
    ST_TARGET_ID     = 0x8A,
    ST_KIND          = 0x8C,
    ST_FLAG90        = 0x90,  /* nonzero: step is a fixed-position set (actor 0xF / slot in ST_ACTOR) */
    ST_STRIDE        = 0xB4
};
/* ---- a card slot (as returned by GetCardSlot / FindCardSlotAnyPlayer) ---- */
enum {
    SLOT_FLAG_BYTE   = 0x01,  /* s8 flag byte copied into the action actor */
    SLOT_CARD_ID     = 0x08   /* s16 card id */
};
/* ---- the active action record (ActionList_GetActiveField194) ---- */
enum {
    ACT_COPY_FROM    = 0x04,  /* the plan record is copied from step + 4 */
    ACT_ACTOR        = 0x08,  /* actor (0xF = flagged step, else the slot flag byte) */
    ACT_CARD_ID      = 0x0C   /* s16 card id used to find the slot */
};
/* ---- ability / card record (GetAbilityRecordById) ---- */
enum { REC_TYPE = 0x44 };      /* s8 card type: 3 and 5 are handled by PlanSetCardArkz */
/* ---- the game-state record (G_GAME_STATE) ---- */
enum {
    GS_COUNTER       = 0x04,
    GS_GROUP_TABLE   = 0x2434,  /* s32 per CPU group: table id */
    GS_CUSTOM_RECS   = 0x20F8,  /* custom weight records, one per CPU group */
    GS_CUSTOM_STRIDE = 0x114,
    GS_CUSTOM_STORED_ID = 0x110, /* s8 inside a custom record */
    GS_CUSTOM_WEIGHTS = 0x10    /* weight data inside a custom record */
};

static inline double g_f64(CPUState* ctx, u32 a) {
    union { u64 u; double d; } x;
    x.u = ((u64)g_u32(ctx, a) << 32) | g_u32(ctx, a + 4);
    return x.d;
}

/* ---------------------------------------------------------------------------------------- */

/* 0x8025F6F4 PSO3_AI_PlanSetCardArkz (90 ins)
 * Fills plan step r4 with a "set card" action for the card the Arkz picker chose.
 *   r3 = ai, r4 = plan step to write, r5 = position record (s16 target id at +0). No result.
 * Does nothing when there are no candidate cards or the picker finds no card. The card record's
 * type picks the layout: type 3 additionally asks ScoreArkz_7a for a placement square and needs it
 * to be valid (first value >= 0); type 5 is written directly. Other types leave the step alone. */
void port_AI_PlanSetCardArkz(CPUState* ctx) {
    enum { FRAME = 0x30, LOC_B = 8, LOC_A = 0xC };
    u32 sp = port_frame_enter(ctx, FRAME);
    u32 ai = ctx->gpr[3], step = ctx->gpr[4], pos = ctx->gpr[5];

    if (g_s32(ctx, ai + AI_CARD_COUNT) >= 1) {
        u32 card = guest_call(ctx, K_ScoreArkz_5c_65, ai, pos);
        if (card != 0) {
            u32 d8 = guest_call(ctx, K_GetD8, g_u32(ctx, ai + AI_BATTLE));
            u32 rec = guest_call(ctx, K_GetAbilityRecordById, d8, (u32)g_s16(ctx, card + SLOT_CARD_ID));
            s32 type = g_s8(ctx, rec + REC_TYPE);
            if (type == 3) {
                guest_call(ctx, K_ScoreArkz_7a, ai, sp + LOC_A, sp + LOC_B, card, pos);
                if (g_s32(ctx, sp + LOC_A) >= 0) {
                    g_w32(ctx, step + ST_ACTION_TYPE, 2);
                    g_w32(ctx, step + ST_MOVE_COST,
                          guest_call(ctx, K_ComputeSetCost, d8, (u32)g_s16(ctx, ai + AI_PLAYER),
                                     (u32)g_s16(ctx, card + SLOT_CARD_ID)));
                    g_w16(ctx, step + ST_OWNER, g_u16(ctx, ai + AI_PLAYER));
                    g_w16(ctx, step + ST_TARGET_ID, g_u16(ctx, pos));
                    g_w32(ctx, step + ST_KIND, 0);
                    g_w32(ctx, step + ST_ACTOR, (u32)g_s16(ctx, ai + AI_PLAYER));
                    g_w32(ctx, step + ST_SOURCE_FIELD, (u32)g_s8(ctx, card + SLOT_FLAG_BYTE));
                    g_w16(ctx, step + ST_SOURCE_INST, g_u16(ctx, card + SLOT_CARD_ID));
                    g_w32(ctx, step + ST_TARGET_X, g_u32(ctx, sp + LOC_A));
                    g_w32(ctx, step + ST_TARGET_Y, g_u32(ctx, sp + LOC_B));
                }
            } else if (type == 5) {
                g_w32(ctx, step + ST_ACTION_TYPE, 2);
                g_w32(ctx, step + ST_MOVE_COST,
                      guest_call(ctx, K_ComputeSetCost, d8, (u32)g_s16(ctx, ai + AI_PLAYER),
                                 (u32)g_s16(ctx, card + SLOT_CARD_ID)));
                g_w16(ctx, step + ST_OWNER, g_u16(ctx, ai + AI_PLAYER));
                g_w16(ctx, step + ST_TARGET_ID, g_u16(ctx, pos));
                g_w32(ctx, step + ST_KIND, 0);
                g_w32(ctx, step + ST_FLAG90, 1);
                g_w32(ctx, step + ST_ACTOR, (u32)g_s16(ctx, ai + AI_PICKED_SLOT));
                g_w32(ctx, step + ST_SOURCE_FIELD, (u32)g_s8(ctx, card + SLOT_FLAG_BYTE));
                g_w16(ctx, step + ST_SOURCE_INST, g_u16(ctx, card + SLOT_CARD_ID));
            }
        }
    }
    port_frame_leave(ctx, FRAME);
}

/* 0x8025F85C PSO3_AI_Sim_ApplyChosenAction (91 ins)
 * Applies a chosen plan step to the AI's private sim board: charges its cost to the owning
 * player's running resources, then performs the action (set card 2, move 3, combo 4).
 *   r3 = ai, r4 = plan step. A step with cost 0 is ignored entirely. No result. */
void port_AI_Sim_ApplyChosenAction(CPUState* ctx) {
    enum { FRAME = 0x50, LOC_SLOTS = 8 };
    u32 sp = port_frame_enter(ctx, FRAME);
    u32 ai = ctx->gpr[3], step = ctx->gpr[4];

    u32 cost = g_u32(ctx, step + ST_MOVE_COST);
    if (cost != 0) {
        u32 battle = g_u32(ctx, ai + AI_BATTLE);
        u32 player = g_u32(ctx, battle + BT_PLAYERS) + (u32)g_s16(ctx, step + ST_OWNER) * BT_PLAYER_STRIDE;
        u32 slot = player + g_u32(ctx, step + ST_SOURCE_FIELD) * PL_SLOT_STRIDE + PL_SLOTS;

        g_w32(ctx, player + PL_FIELD_8, g_u32(ctx, player + PL_FIELD_8) - cost);
        g_w32(ctx, player + PL_FIELD_C, g_u32(ctx, player + PL_FIELD_C) - g_u32(ctx, step + ST_MOVE_COST));

        u32 d8 = guest_call(ctx, K_GetD8, g_u32(ctx, ai + AI_BATTLE));
        guest_call(ctx, K_IsPlayerSlotLive_A, d8, (u32)g_s16(ctx, step + ST_OWNER),
                   g_u32(ctx, step + ST_MOVE_COST));

        s32 type = g_s32(ctx, step + ST_ACTION_TYPE);
        if (type == 3) {
            guest_call(ctx, K_BuildLineSegmentsAndResolveWarp, g_u32(ctx, ai + AI_BATTLE), slot,
                       g_u32(ctx, step + ST_TARGET_X), g_u32(ctx, step + ST_TARGET_Y));
        } else if (type == 2) {
            if (g_s32(ctx, step + ST_FLAG90) != 0) {
                guest_call(ctx, K_PlaceCard_Thunk, g_u32(ctx, ai + AI_BATTLE), slot,
                           g_u32(ctx, step + ST_ACTOR));
            } else {
                guest_call(ctx, K_PlaceCardViaThunk, g_u32(ctx, ai + AI_BATTLE), slot,
                           g_u32(ctx, step + ST_TARGET_X), g_u32(ctx, step + ST_TARGET_Y));
            }
        } else if (type == 4) {
            /* collect the slots of the combo's cards: the source first, then each id (max 8) */
            u32 n = 1, found = 0;
            g_w32(ctx, sp + LOC_SLOTS,
                  guest_call(ctx, K_FindCardSlotById, g_u32(ctx, ai + AI_BATTLE),
                             (u32)g_s16(ctx, step + ST_SOURCE_INST)));
            do {
                s32 id = g_s16(ctx, step + ST_COMBO_IDS + found * 2);
                if (id == -1) break;
                u32 s = guest_call(ctx, K_FindCardSlotById, g_u32(ctx, ai + AI_BATTLE), (u32)id);
                found++;
                g_w32(ctx, sp + LOC_SLOTS + n * 4, s);
                n++;
            } while (found < 8);
            guest_call(ctx, K_FindOrInitPlayerCardSlot, g_u32(ctx, ai + AI_BATTLE), sp + LOC_SLOTS, n);
        }
    }
    port_frame_leave(ctx, FRAME);
}

/* 0x8025F9C8 PSO3_AI_SnapshotBoard (21 ins)
 * Throws away the AI's old private sim board (if any) and builds a fresh one for its player.
 *   r3 = ai. */
void port_AI_SnapshotBoard(CPUState* ctx) {
    u32 ai = ctx->gpr[3];
    u32 old = g_u32(ctx, ai + AI_BATTLE);
    if (old != 0) guest_call(ctx, K_BoardSim_Release, old, 1);
    g_w32(ctx, ai + AI_BATTLE, guest_call(ctx, K_BoardSim_Create, (u32)g_s16(ctx, ai + AI_PLAYER)));
    ctx->gpr[3] = guest_call(ctx, K_BoardSim_PostCreate, g_u32(ctx, ai + AI_BATTLE),
                             (u32)g_s16(ctx, ai + AI_PLAYER));
}

/* 0x8025FA40 PSO3_AI_TryUseCustomWeightTable (59 ins)
 * For players 1..3 with a table id set, picks a per-map weight configuration.
 *   r3 = ai; returns 1 if a table was installed, 0 if the default must be used.
 * The game-state record holds, per CPU group (0..2): a table id (>= 0: select that id) or, when
 * negative, a custom 0x114-byte record usable only if its stored id (+0x110) equals the AI's. */
void port_AI_TryUseCustomWeightTable(CPUState* ctx) {
    u32 ai = ctx->gpr[3];
    u32 result = 0;
    s32 player = g_s16(ctx, ai + AI_PLAYER);

    if (player >= 1 && player <= 3 && g_s32(ctx, ai + AI_TABLE_ID) != -1 &&
        g_s32(ctx, K_GameState + GS_COUNTER) > 0) {
        s32 group = (s32)guest_call(ctx, K_Map_CpuGroupIndex, (u32)player);   /* r3 still holds the player index */
        if (group >= 0 && group < 3) {
            s32 table = g_s32(ctx, K_GameState + GS_GROUP_TABLE + (u32)group * 4);
            if (table >= 0) {
                guest_call(ctx, K_SelectWeightTableForCtx, ai, (u32)table);
                result = 1;
            } else {
                u32 rec = K_GameState + (u32)group * GS_CUSTOM_STRIDE + GS_CUSTOM_RECS;
                s32 stored = g_s8(ctx, rec + GS_CUSTOM_STORED_ID);
                if (g_s32(ctx, ai + AI_TABLE_ID) == stored) {
                    guest_call(ctx, K_BuildCustomWeightRecord, ai + AI_WEIGHTS, (u32)stored, rec, rec + GS_CUSTOM_WEIGHTS);
                    result = 1;
                }
            }
        }
    }
    ctx->gpr[3] = result;
}

/* 0x8025FB2C PSO3_AI_SelectWeightTableForCtx (11 ins)
 * Selects weight record `r4` of the AI's table id into the AI's weight object.
 *   r3 = ai, r4 = argument passed through; returns the callee's result. */
void port_AI_SelectWeightTableForCtx(CPUState* ctx) {
    u32 ai = ctx->gpr[3], arg = ctx->gpr[4];
    ctx->gpr[3] = guest_call(ctx, K_SelectWeightRecord, ai + AI_WEIGHTS, g_u32(ctx, ai + AI_TABLE_ID), arg);
}

/* 0x8025FCB0 PSO3_AI_InitForPlayer (60 ins)
 * Resets the AI for its player: phase state, weight object, sim board, plan timer; chooses the
 * weight table (the custom per-map one in modes where it applies, else the player's default id),
 * and sets the talk-profile speaker from the player's deck card.
 *   r3 = ai. Returns the last callee's result. */
void port_AI_InitForPlayer(CPUState* ctx) {
    u32 ai = ctx->gpr[3];

    guest_call(ctx, K_ResetPhaseState, ai);
    guest_call(ctx, K_Struct_InitMinus1And0, ai + AI_WEIGHTS);
    guest_call(ctx, K_FindWeightRecord, ai + AI_WEIGHTS, g_u32(ctx, ai + AI_TABLE_ID));
    u32 board = g_u32(ctx, ai + AI_BATTLE);
    if (board != 0) {
        guest_call(ctx, K_BoardSim_Release, board, 1);
        g_w32(ctx, ai + AI_BATTLE, 0);
    }
    guest_call(ctx, K_PhaseTimerReset_Thunk3, ai + AI_COMMITTED);

    int mode_is_2 = g_u32(ctx, K_ModeVar) == 2;
    int custom_used = 0;
    if (guest_call(ctx, K_Object_CheckState59dc, K_GameState) != 0 || mode_is_2)
        custom_used = guest_call(ctx, K_TryUseCustomWeightTable, ai) != 0;
    if (!custom_used) {
        u32 id = g_u32(ctx, K_DefaultTableIds + (u32)g_s16(ctx, ai + AI_PLAYER) * 4);
        guest_call(ctx, K_SelectWeightTableForCtx, ai, id);
    }

    u32 block = guest_call(ctx, K_GetPlayerBlock38, (u32)g_s16(ctx, ai + AI_PLAYER));
    u32 ref = (block != 0) ? (u32)g_s16(ctx, block + PLAYERBLOCK_DECK) : 0xFFFFFFFFu;
    u32 deck_id = guest_call(ctx, K_CardRef_ToDeckCardId, ref);
    u32 idx = guest_call(ctx, K_Table80422788_FindIndex, deck_id);
    ctx->gpr[3] = guest_call(ctx, K_AITalk_SetProfileForSpeaker, (u32)g_s16(ctx, ai + AI_PLAYER), idx);
}

/* 0x8025FDA0 PSO3_AI_WeightHandle_Create (24 ins, indirect call)
 * Constructor of the AI object: base constructor, vtable, weight object, no sim board, then
 * the virtual call vtable[+0x18](this). Returns `this`.
 *   r3 = ai. */
void port_AI_WeightHandle_Create(CPUState* ctx) {
    u32 ai = ctx->gpr[3];
    guest_call(ctx, K_Ctx_Construct, ai);
    g_w32(ctx, ai + AI_VTABLE, K_CtxVtable);
    guest_call(ctx, K_WeightHandle_Construct, ai + AI_WEIGHTS);
    g_w32(ctx, ai + AI_BATTLE, 0);
    u32 vtable = g_u32(ctx, ai + AI_VTABLE);
    u32 fn = g_u32(ctx, vtable + AI_VSLOT_INIT);
    guest_call(ctx, fn, ai);
    ctx->gpr[3] = ai;
}

/* 0x8025FE00 PSO3_AI_Sim_PlaceCardViaThunk (8 ins)
 * Forwards (battle, slot, x, y) to PSO3_AI_Sim_PlaceCard unchanged. */
void port_AI_Sim_PlaceCardViaThunk(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_PlaceCard, ctx->gpr[3], ctx->gpr[4], ctx->gpr[5], ctx->gpr[6]);
}

/* 0x8025FE20 PSO3_AI_Sim_PlaceCard_Thunk (9 ins)
 * PSO3_AI_Sim_PlaceCard(battle, slot, x, y = -1). */
void port_AI_Sim_PlaceCard_Thunk(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_PlaceCard, ctx->gpr[3], ctx->gpr[4], ctx->gpr[5], 0xFFFFFFFFu);
}

/* 0x8025FEA4 PSO3_AI_SendCommand (82 ins)
 * Looks through the AI's candidate steps for the first whose action type equals the wanted type
 * (from ai+0x28: 2, 3 or 4; any other mode leaves the wanted value as the ai pointer itself, which
 * matches nothing), then issues it: copies the step into the active action record, sets its
 * actor (0xF for flagged steps, else the card slot's flag byte), appends it to the committed
 * plan, optionally sets analysis flag 4, and logs.
 *   r3 = ai; returns 1 if a step was sent, 0 otherwise (none found, or the card slot vanished).
 * HOST SIDE EFFECT: OSReport. */
void port_AI_SendCommand(CPUState* ctx) {
    u32 ai = ctx->gpr[3];
    u32 want = ai;
    switch (g_s32(ctx, ai + AI_MODE)) {
    case 2: want = 2; break;
    case 3: want = 3; break;
    case 4: want = 4; break;
    default: break;
    }

    s32 n = g_s32(ctx, ai + AI_STEP_COUNT);
    u32 step = ai + AI_STEPS;
    for (s32 i = 0; i < n; i++, step += ST_STRIDE) {
        if (g_u32(ctx, step) != want) continue;

        u32 en = guest_call(ctx, K_IsEnabled, ai);
        u32 act = guest_call(ctx, K_ActionList_GetActiveField194, en);
        guest_call(ctx, K_PlanRecord_Copy, act, step + ACT_COPY_FROM);
        if (g_s32(ctx, step + ST_FLAG90) != 0) {
            g_w32(ctx, act + ACT_ACTOR, 0xF);
        } else {
            u32 slot = guest_call(ctx, K_FindCardSlotAnyPlayer, (u32)g_s16(ctx, act + ACT_CARD_ID));
            if (slot == 0) {
                guest_call(ctx, K_PhaseTimerReset, act);
                ctx->gpr[3] = 0;
                return;
            }
            g_w32(ctx, act + ACT_ACTOR, (u32)g_s8(ctx, slot + SLOT_FLAG_BYTE));
        }
        guest_call(ctx, K_Struct98_AppendSequential6, ai + AI_COMMITTED, step);
        u32 own = guest_call(ctx, K_GetCardSlot, g_u32(ctx, ai + AI_BATTLE),
                             (u32)g_s16(ctx, ai + AI_PLAYER), 0);
        if (g_s16(ctx, step + ST_TARGET_ID) == g_s16(ctx, own + SLOT_CARD_ID) &&
            g_s32(ctx, step + ST_KIND) == 1) {
            guest_call(ctx, K_SetAnalysisFlags3C, ai, 4);
        }
        guest_call(ctx, K_OSReport, K_ReportSendFmt);
        ctx->gpr[3] = 1;
        return;
    }
    ctx->gpr[3] = 0;
}

/* 0x8025FFEC PSO3_AI_LogThinkingTime (92 ins)
 * The AI per-frame think state machine, timed and logged.
 *   r3 = ai; returns 1 on the frame the command was sent, else 0.
 * If the AI is cancelled (ai+0x34) the state is reset to 0 and 0 is returned. Otherwise the
 * countdown ticks and, by state: 0 snapshot the board, set countdown 10, run planning phase 0 and
 * go to 1; 1 run planning phase 1 (non-zero result -> state 2); 2 once the countdown has run out
 * send the command (state back to 0, return 1). In states 0 and 1 the elapsed time of the frame is
 * printed with OSReport.
 * HOST SIDE EFFECTS: reads the clock (OSGetTime), OSReport, plus whatever PlanDriver/SendCommand do. */
void port_AI_LogThinkingTime(CPUState* ctx) {
    u32 ai = ctx->gpr[3];

    if (g_u32(ctx, ai + AI_CANCEL) != 0) {
        g_w32(ctx, ai + AI_STATE, 0);
        ctx->gpr[3] = 0;
        return;
    }
    g_w32(ctx, ai + AI_COUNTDOWN, g_u32(ctx, ai + AI_COUNTDOWN) - 1);
    u32 t0 = guest_call(ctx, K_TimeNow);
    s32 state = g_s32(ctx, ai + AI_STATE);
    int log_it = (state == 0 || state == 1);
    u32 sent = 0;

    if (state == 0) {
        guest_call(ctx, K_SnapshotBoard, ai);
        g_w32(ctx, ai + AI_STATE, 1);
        g_w32(ctx, ai + AI_COUNTDOWN, 10);
        guest_call(ctx, K_PlanDriver, ai, 0);
    } else if (state == 1) {
        if (guest_call(ctx, K_PlanDriver, ai, 1) != 0) g_w32(ctx, ai + AI_STATE, 2);
    } else if (state == 2) {
        if (g_s32(ctx, ai + AI_COUNTDOWN) <= 0) {
            guest_call(ctx, K_SendCommand, ai);
            g_w32(ctx, ai + AI_STATE, 0);
            sent = 1;
        }
    }

    u32 t1 = guest_call(ctx, K_TimeNow);
    u32 diff = guest_call(ctx, K_TimeDiff, t0, t1);
    u32 units = guest_call(ctx, K_TimeToUnits, diff);
    if (log_it) {
        /* the u32 `units` as double via the 0x43300000 magic, minus the magic base, rounded to
         * single (fsubs), then divided in double precision (fdiv) */
        union { u64 u; double d; } big;
        big.u = ((u64)0x43300000u << 32) | units;
        float v = (float)(big.d - g_f64(ctx, K_TimeBase));
        double q = (double)v / g_f64(ctx, K_TimeDivisor);
        ctx->fpr[1] = q;
        ctx->ps1[1] = q;
        guest_call(ctx, K_OSReport, K_ReportThinkFmt);
    }
    ctx->gpr[3] = sent;
}

/* 0x8026015C PSO3_AI_PlanRecord_Copy (40 ins)
 * Copies a plan record field by field: r3 = destination, r4 = source. Bytes +0x6A..+0x6B and
 * everything from +0x80 on are not copied. r3 stays the destination. */
void port_AI_PlanRecord_Copy(CPUState* ctx) {
    u32 dst = ctx->gpr[3], src = ctx->gpr[4];

    g_w32(ctx, dst + 0x00, g_u32(ctx, src + 0x00));
    g_w32(ctx, dst + 0x04, g_u32(ctx, src + 0x04));
    g_w32(ctx, dst + 0x08, g_u32(ctx, src + 0x08));
    g_w16(ctx, dst + 0x0C, g_u16(ctx, src + 0x0C));
    g_w16(ctx, dst + 0x0E, g_u16(ctx, src + 0x0E));
    g_w16(ctx, dst + 0x10, g_u16(ctx, src + 0x10));
    {   /* unaligned word pairs, each pair read before it is written */
        u32 a = g_u32(ctx, src + 0x12), b = g_u32(ctx, src + 0x16);
        g_w32(ctx, dst + 0x12, a);
        g_w32(ctx, dst + 0x16, b);
        a = g_u32(ctx, src + 0x1A);
        b = g_u32(ctx, src + 0x1E);
        g_w32(ctx, dst + 0x1A, a);
        g_w32(ctx, dst + 0x1E, b);
    }
    for (u32 k = 0; k < 9; k++) {   /* words +0x22 .. +0x66, pairwise */
        u32 off = 0x22 + k * 8;
        u32 a = g_u32(ctx, src + off), b = g_u32(ctx, src + off + 4);
        g_w32(ctx, dst + off, a);
        g_w32(ctx, dst + off + 4, b);
    }
    for (u32 off = 0x6C; off <= 0x7C; off += 4) g_w32(ctx, dst + off, g_u32(ctx, src + off));
    ctx->gpr[3] = dst;
}

/* 0x802602BC PSO3_AI_ScoreHunter_Dispatch (55 ins)
 * Hunter AI: appends candidate entries for one player's cards to the candidate array
 * (ai + 0x98 + n*0x10; count at ai+0x2D8): the first card (kind 1) scored by Target_1f_26, every
 * further live card (kind 3) scored by TargetPriority_27_36.
 *   r3 = ai, r4 = player. No result. */
void port_AI_ScoreHunter_Dispatch(CPUState* ctx) {
    u32 ai = ctx->gpr[3], player = ctx->gpr[4];
    u32 entry = ai + AI_CAND_ARRAY + g_u32(ctx, ai + AI_CAND_COUNT) * CE_STRIDE;

    u32 slot = guest_call(ctx, K_GetCardSlot, g_u32(ctx, ai + AI_BATTLE), player, 0);
    g_w16(ctx, entry + CE_CARD_ID, g_u16(ctx, slot + SLOT_CARD_ID));
    g_w32(ctx, entry + CE_KIND, 1);
    g_w32(ctx, entry + CE_SCORE, guest_call(ctx, K_ScoreHunter_Target_1f_26, ai, player));
    entry += CE_STRIDE;
    g_w32(ctx, ai + AI_CAND_COUNT, g_u32(ctx, ai + AI_CAND_COUNT) + 1);

    s32 n = (s32)guest_call(ctx, K_CountLiveCards, g_u32(ctx, ai + AI_BATTLE), player);
    for (s32 i = 1; i < n; i++) {
        slot = guest_call(ctx, K_GetCardSlot, g_u32(ctx, ai + AI_BATTLE), player, (u32)i);
        g_w16(ctx, entry + CE_CARD_ID, g_u16(ctx, slot + SLOT_CARD_ID));
        g_w32(ctx, entry + CE_KIND, 3);
        g_w32(ctx, entry + CE_SCORE, guest_call(ctx, K_ScoreHunter_TargetPriority_27_36, ai, slot));
        entry += CE_STRIDE;
        g_w32(ctx, ai + AI_CAND_COUNT, g_u32(ctx, ai + AI_CAND_COUNT) + 1);
    }
}

/* 0x80260398 PSO3_AI_ScoreHunter_SelfStateCombined (58 ins)
 * Hunter AI: like ScoreHunter_Dispatch but for the self-state: a base score (ScoreHunter_0a_11) is
 * computed once; a lone card gets one kind-0 entry with exactly that score; every card index
 * 1..n-1 gets a kind-2 entry scored base + ScoreHunter_12_1e(ai, slot).
 *   r3 = ai, r4 = player. No result. */
void port_AI_ScoreHunter_SelfStateCombined(CPUState* ctx) {
    u32 ai = ctx->gpr[3], player = ctx->gpr[4];

    u32 base = guest_call(ctx, K_ScoreHunter_0a_11, ai, player);
    s32 n = (s32)guest_call(ctx, K_CountLiveCards, g_u32(ctx, ai + AI_BATTLE), player);
    u32 entry = ai + AI_CAND_ARRAY + g_u32(ctx, ai + AI_CAND_COUNT) * CE_STRIDE;

    if (n == 1) {
        u32 slot = guest_call(ctx, K_GetCardSlot, g_u32(ctx, ai + AI_BATTLE), player, 0);
        g_w16(ctx, entry + CE_CARD_ID, g_u16(ctx, slot + SLOT_CARD_ID));
        g_w32(ctx, entry + CE_KIND, 0);
        g_w32(ctx, entry + CE_SCORE, base);
        entry += CE_STRIDE;
        g_w32(ctx, ai + AI_CAND_COUNT, g_u32(ctx, ai + AI_CAND_COUNT) + 1);
    }
    for (s32 i = 1; i < n; i++) {
        u32 slot = guest_call(ctx, K_GetCardSlot, g_u32(ctx, ai + AI_BATTLE), player, (u32)i);
        g_w16(ctx, entry + CE_CARD_ID, g_u16(ctx, slot + SLOT_CARD_ID));
        g_w32(ctx, entry + CE_KIND, 2);
        u32 s = guest_call(ctx, K_ScoreHunter_12_1e, ai, slot);
        g_w32(ctx, entry + CE_SCORE, base + s);
        entry += CE_STRIDE;
        g_w32(ctx, ai + AI_CAND_COUNT, g_u32(ctx, ai + AI_CAND_COUNT) + 1);
    }
}
