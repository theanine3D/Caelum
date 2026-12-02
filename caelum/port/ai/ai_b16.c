/* ai_b16.c - readable ports of the PSO Ep.III AI planner:
 *   0x80270534 - 0x80270860  plan driver: penalty thunk, continuity bonus, plan state machine, begin, driver
 *   0x802ABC04 / 0x802AC5D8 / 0x802AC94C  combo slot finder, card-class dispatcher, action card chooser
 *
 * "ai" is the planner context object (the `this` of every function here). Offsets (file-local):
 *   +0x1C s16 own player index
 *   +0x20 s32 AI kind (0 = Hunter, 1 = Arkz) - picks which scorer / step function runs
 *   +0x98 candidate list, 16-byte entries; count at +0x2D8
 *   +0x2DC weight set  (PSO3_AI_GetWeight(ai + 0x2DC, id))
 *   +0x2E8 plan steps, 0xB4 bytes each (max 6 per plan)
 *   +0x7C0 record list of the steps already chosen (per-record: +0x8A s16 target, +0x8C s32 slot)
 *   +0xBF8 / +0xBFC the two counts that make up the record-list length
 *   +0xC00 simulation object ("sim"); +0xC04 s16 last chosen action card
 *   +0x720 s32 steps chosen so far      +0x724 s32 driver state (0 begin, 1 run, 2 done)
 *   +0x728 s32 candidate cursor         +0x72C s32 state-machine state (0 pick a step, 1 apply it)
 */
#include "port.h"

/* ---- AI context offsets ---- */
enum {
    HB16_PLAYER = 0x1C,         /* s16: own player index */
    HB16_KIND = 0x20,           /* s32: 0 Hunter, 1 Arkz */
    HB16_CAND_LIST = 0x98,      /* candidate entries, 16 bytes each */
    HB16_CAND_SIZE = 16,
    HB16_CAND_COUNT = 0x2D8,    /* s32 */
    HB16_WEIGHTS = 0x2DC,       /* weight set object */
    HB16_STEPS = 0x2E8,         /* plan step records */
    HB16_STEP_SIZE = 0xB4,
    HB16_STEP_MAX = 6,          /* a plan holds at most this many steps */
    HB16_STEP_TYPE_END = 6,     /* step type 6 = end of plan (not applied to the sim) */
    HB16_CHOSEN = 0x7C0,        /* list of chosen-step records */
    HB16_CHOSEN_REC_SIZE = 0xB4,
    HB16_CHOSEN_TARGET = 0x8A,  /* s16 inside a chosen record: target card */
    HB16_CHOSEN_SLOT = 0x8C,    /* s32 inside a chosen record: score slot 0..4 */
    HB16_CHOSEN_COUNT_A = 0xBF8,
    HB16_CHOSEN_COUNT_B = 0xBFC,
    HB16_SIM = 0xC00,           /* pointer to the simulation object */
    HB16_LAST_ACTION = 0xC04,   /* s16: last chosen action card id (-1 none) */
    HB16_STEP_COUNT = 0x720,    /* s32: steps chosen so far */
    HB16_DRV_STATE = 0x724,     /* s32: driver state */
    HB16_CURSOR = 0x728,        /* s32: candidate cursor */
    HB16_SM_STATE = 0x72C,      /* s32: state machine state */
};

/* ---- sim / records ---- */
enum {
    HB16_SIM_PLAYERS = 0x10,    /* sim -> player array base; player stride 0x175C */
    HB16_PLAYER_STRIDE = 0x175C,
    HB16_PLAYER_ACTIVE = 0x08,  /* s32 in a player record: > 0 = player has cards to act */
    HB16_PLAYER_SLOTS = 0x7C,   /* 6 card slots of 0x4C bytes start here; +6 s16 = card id */
    HB16_SLOT_SIZE = 0x4C,
    HB16_SLOT_ID = 0x06,
    HB16_SLOT_COUNT = 6,

    HB16_COMBO_RECIPE = 0x10,   /* combo table entry -> recipe; recipe +2 s16 = card id */
    HB16_COMBO_TRIES = 5,

    HB16_REQ_CLASS_CARD = 0x06, /* s16 in the request: card id whose class decides the dispatch */
    HB16_CARDREC_CLASS = 0x98,  /* s16 in a card table record: class code (thousands digit used) */

    HB16_INFO_ENTRY_SIZE = 0x20,/* player-info buffer: 4 entries */
    HB16_INFO_ENTRIES = 4,
    HB16_INFO_A = 0x04,         /* s32 in an info entry: must be nonzero to count */
    HB16_INFO_B = 0x08,         /* s32 in an info entry: must be nonzero to count */
    HB16_INFO_MODE = 0x14,      /* s32 in an info entry: counted only when == HB16_INFO_MODE_COUNTED */
    HB16_INFO_MODE_COUNTED = 3,

    HB16_REQ_COUNT = 0x0C,      /* s32 in the request: bonus pass runs only when > 0 */
    HB16_SCORE_SLOTS = 5,       /* u32 scores per candidate */
};

/* weight ids (PSO3_AI_GetWeight): continuity bonus and combo recipe bases, Hunter / Arkz */
#define HB16_W_CONTINUITY_HUNTER 0x54u
#define HB16_W_CONTINUITY_ARKZ 0x5Bu
#define HB16_W_COMBO_HUNTER 0x74u
#define HB16_W_COMBO_ARKZ 0x7Bu

/* ---- game functions called ---- */
static const u32 K_HB16_ZeroList98 = PSO3_Mem_ZeroThunkZ;          /* (ai + 0x98) clear the candidate list */
static const u32 K_HB16_ScoreHunter = PSO3_AI_ScoreHunter_CombinedDispatch;         /* (ai) Hunter combined scorer dispatch */
static const u32 K_HB16_ScoreArkz = PSO3_AI_ScoreArkz_CombinedDispatch;           /* (ai) Arkz combined scorer dispatch */
static const u32 K_HB16_PenaltyThunk = PSO3_AI_ApplyRepeatTargetPenalty_Thunk;        /* (ai) this file's ApplyRepeatTargetPenalty_Thunk */
static const u32 K_HB16_RepeatPenalty = PSO3_AI_ApplyRepeatTargetPenalty_53_5a;       /* (ai) repeat-target penalty */
static const u32 K_HB16_SortByKey = PSO3_List_SortByKeyAt8;           /* (list) sort entries by key at +8 */
static const u32 K_HB16_GetWeight = PSO3_AI_GetWeight;           /* (weights, id) -> weight */
static const u32 K_HB16_PlanStepModeA = PSO3_AI_PlanStep_ModeA;       /* (ai, step, cand) -> done (Hunter) */
static const u32 K_HB16_PlanStepModeB = PSO3_AI_PlanStep_ModeB;       /* (ai, step, cand) -> done (Arkz) */
static const u32 K_HB16_ApplyChosenAction = PSO3_AI_Sim_ApplyChosenAction;   /* (ai, step) apply a step to the sim */
static const u32 K_HB16_RefreshCounts = PSO3_AI_RefreshCounts;       /* (ai) */
static const u32 K_HB16_AppendChosen = PSO3_Struct98_AppendOffset6;        /* (list, step) append a step record */
static const u32 K_HB16_ResetStateHunter = PSO3_AI_ResetState;    /* (ai) */
static const u32 K_HB16_ResetStateArkz = PSO3_AI_ResetStateAlt;      /* (ai) */
static const u32 K_HB16_StepsPhaseReset = PSO3_TCardRuler_PhaseTimerReset_Thunk2;     /* (ai + 0x2E8) clear the step records */
static const u32 K_HB16_ClearChosen = PSO3_Object_Clear43c;         /* (ai + 0x7C0) clear the chosen list */
static const u32 K_HB16_PlanBegin = PSO3_AI_PlanBegin;           /* (ai) -> 1 */
static const u32 K_HB16_PlanStateMachine = PSO3_AI_PlanStateMachine;    /* (ai) -> 1 when the plan is finished */
static const u32 K_HB16_Sim_GetD8 = PSO3_Obj_GetD8;           /* (sim) -> object used by the recipe test */
static const u32 K_HB16_ComboTable_GetEntry = PSO3_ComboTable_GetEntry; /* (id) -> combo entry or 0 */
static const u32 K_HB16_CardHandle_GetPlayer = PSO3_CardHandle_GetPlayerIndex_b;/* (card id) -> owning player index */
static const u32 K_HB16_ComboRecipe_IsSatisfied = PSO3_AI_ComboRecipe_IsSatisfied; /* (obj, player, other, -1, entry, 2) */
static const u32 K_HB16_CardTable_GetRecord = PSO3_CardTable_GetRecordById_Thunk_8022C7C0; /* (card id) -> card table record */
static const u32 K_HB16_Deck_BuildShuffledOrder = PSO3_Deck_BuildShuffledOrder;   /* class 0 */
static const u32 K_HB16_CardTable_ViaThunk = PSO3_CardTable_GetRecordByIdViaThunk;        /* class 1 */
static const u32 K_HB16_Card_SelectByPriority = PSO3_Card_SelectEntryByPriority;     /* class 2 */
static const u32 K_HB16_CardTable_Thunk3 = PSO3_CardTable_GetRecordById_Thunk3;          /* class 3 */
static const u32 K_HB16_GatherPlayerInfo = PSO3_BattleHud_GatherPlayerInfo;    /* (ai, info[4 x 0x20]) */
static const u32 K_HB16_LookupRecord = PSO3_Card_LookupRecordThunk;        /* (ai, info) -> request record or 0 */
static const u32 K_HB16_DispatchByCardClass = PSO3_AI_DispatchByCardClass; /* (ai, req, info) -> card id or -1 */

/* Run the kind-specific "reset to the beginning" function (Hunter / Arkz); other kinds do nothing. */
static void hb16_reset_state(CPUState* ctx, u32 ai) {
    const s32 kind = g_s32(ctx, ai + HB16_KIND);
    if (kind == 0) guest_call(ctx, K_HB16_ResetStateHunter, ai);
    else if (kind == 1) guest_call(ctx, K_HB16_ResetStateArkz, ai);
}

/* PSO3_AI_ApplyRepeatTargetPenalty_Thunk (original: 0x80270534, 27 instructions).
 * Rebuild the candidate list scores: clear the list at +0x98, run the Hunter (kind 0) or Arkz
 * (kind 1) combined scorer, apply the repeat-target penalty, sort the list by score.
 * Args: r3 = ai. Result r3 = 1. */
void port_AI_ApplyRepeatTargetPenalty_Thunk(CPUState* ctx) {
    const u32 ai = ctx->gpr[3];
    const u32 list = ai + HB16_CAND_LIST;
    /* clear the candidate list */
    guest_call(ctx, K_HB16_ZeroList98, list);
    /* score the candidates with the scorer of this AI kind */
    const s32 kind = g_s32(ctx, ai + HB16_KIND);
    if (kind == 0) guest_call(ctx, K_HB16_ScoreHunter, ai);
    else if (kind == 1) guest_call(ctx, K_HB16_ScoreArkz, ai);
    /* penalise targets that were already picked, then sort by score */
    guest_call(ctx, K_HB16_RepeatPenalty, ai);
    guest_call(ctx, K_HB16_SortByKey, list);
    ctx->gpr[3] = 1;
}

/* PSO3_AI_ApplyPlanContinuityBonus_54_5b (original: 0x802705A0, 51 instructions).
 * If the request's count (+0xC) is positive: every already-chosen record whose target (+0x8A)
 * equals the request's card id (s16 at +0) adds the continuity weight (id 0x54 for Hunter, 0x5B
 * for Arkz) to the score slot out[record +0x8C] (five u32 scores).
 * Args: r3 = ai, r4 = request, r5 = out score array (5 x u32). Result r3 = the weight when the
 * bonus pass ran (otherwise r3 is left as the argument). */
void port_AI_ApplyPlanContinuityBonus_54_5b(CPUState* ctx) {
    const u32 ai = ctx->gpr[3], req = ctx->gpr[4], out = ctx->gpr[5];
    if (g_s32(ctx, req + HB16_REQ_COUNT) <= 0) return;

    u32 rec = ai + HB16_CHOSEN;
    const s32 count = g_s32(ctx, ai + HB16_CHOSEN_COUNT_A) + g_s32(ctx, ai + HB16_CHOSEN_COUNT_B);
    const u32 wid = (g_s32(ctx, ai + HB16_KIND) == 0) ? HB16_W_CONTINUITY_HUNTER : HB16_W_CONTINUITY_ARKZ;
    const u32 weight = guest_call(ctx, K_HB16_GetWeight, ai + HB16_WEIGHTS, wid);

    /* each chosen record aimed at this card boosts the score slot it belongs to */
    for (s32 i = 0; i < count; i++, rec += HB16_CHOSEN_REC_SIZE) {
        if (g_s16(ctx, req) != g_s16(ctx, rec + HB16_CHOSEN_TARGET)) continue;
        for (s32 slot = 0; slot < HB16_SCORE_SLOTS; slot++) {
            if (g_s32(ctx, rec + HB16_CHOSEN_SLOT) == slot)
                g_w32(ctx, out + 4 * (u32)slot, g_u32(ctx, out + 4 * (u32)slot) + weight);
        }
    }
    ctx->gpr[3] = weight;
}

/* PSO3_AI_PlanStateMachine (original: 0x8027066C, 93 instructions).
 * Builds the plan one step at a time; called once per tick by the driver.
 *  state 0 (+0x72C): if the cursor (+0x728) is still inside the candidate list, the player has
 *      something to do (player record +8 > 0) and fewer than 6 steps exist, run the kind's step
 *      picker (Hunter ModeA / Arkz ModeB) on the next free step record (+0x2E8 + count*0xB4) and
 *      the candidate at the cursor; when it reports "ready" move to state 1. Return 0. Otherwise
 *      (list exhausted, nothing to do, step table full, unknown kind) return 1 = plan finished.
 *  state 1: advance the cursor; unless the step is type 6 (end), apply it to the sim, refresh
 *      the counts, count the step, append it to the chosen list, rebuild/re-sort the candidates
 *      and reset the cursor to 0. Then reset the kind-specific picker state, go back to state 0.
 *      Return 0.
 *  any other state: return 0.
 * Args: r3 = ai. Result r3 = 1 when finished, else 0. */
void port_AI_PlanStateMachine(CPUState* ctx) {
    const u32 ai = ctx->gpr[3];
    const s32 state = g_s32(ctx, ai + HB16_SM_STATE);
    u32 result = 0;

    if (state == 0) {
        /* state 0: pick the next step from the candidate under the cursor */
        const u32 sim = g_u32(ctx, ai + HB16_SIM);
        const u32 player = g_u32(ctx, sim + HB16_SIM_PLAYERS) + (u32)(g_s16(ctx, ai + HB16_PLAYER) * HB16_PLAYER_STRIDE);
        const s32 cursor = g_s32(ctx, ai + HB16_CURSOR);
        const s32 cand_count = g_s32(ctx, ai + HB16_CAND_COUNT);
        const s32 step_count = g_s32(ctx, ai + HB16_STEP_COUNT);

        if (!(cursor < cand_count && g_s32(ctx, player + HB16_PLAYER_ACTIVE) > 0 && step_count < HB16_STEP_MAX)) {
            result = 1;
        } else {
            const u32 step = ai + HB16_STEPS + (u32)step_count * HB16_STEP_SIZE;
            const u32 cand = ai + HB16_CAND_LIST + ((u32)cursor << 4);
            const s32 kind = g_s32(ctx, ai + HB16_KIND);
            if (kind == 0) {
                if (guest_call(ctx, K_HB16_PlanStepModeA, ai, step, cand) != 0) g_w32(ctx, ai + HB16_SM_STATE, 1);
            } else if (kind == 1) {
                if (guest_call(ctx, K_HB16_PlanStepModeB, ai, step, cand) != 0) g_w32(ctx, ai + HB16_SM_STATE, 1);
            } else {
                result = 1;
            }
        }
    } else if (state == 1) {
        /* state 1: commit the picked step, then rebuild the candidates */
        const u32 step = ai + HB16_STEPS + g_u32(ctx, ai + HB16_STEP_COUNT) * HB16_STEP_SIZE;
        g_w32(ctx, ai + HB16_CURSOR, g_u32(ctx, ai + HB16_CURSOR) + 1);
        if (g_s32(ctx, step) != HB16_STEP_TYPE_END) {
            guest_call(ctx, K_HB16_ApplyChosenAction, ai, step);
            guest_call(ctx, K_HB16_RefreshCounts, ai);
            g_w32(ctx, ai + HB16_STEP_COUNT, g_u32(ctx, ai + HB16_STEP_COUNT) + 1);
            guest_call(ctx, K_HB16_AppendChosen, ai + HB16_CHOSEN, step);
            guest_call(ctx, K_HB16_PenaltyThunk, ai);
            g_w32(ctx, ai + HB16_CURSOR, 0);
        }
        hb16_reset_state(ctx, ai);
        g_w32(ctx, ai + HB16_SM_STATE, 0);
    }
    ctx->gpr[3] = result;
}

/* PSO3_AI_PlanBegin (original: 0x802707E0, 32 instructions).
 * Start a new plan: clear the step records and the chosen list, refresh the counts, rebuild the
 * candidates, zero the cursor and the state machine state, reset the kind-specific state.
 * Args: r3 = ai. Result r3 = 1. */
void port_AI_PlanBegin(CPUState* ctx) {
    const u32 ai = ctx->gpr[3];
    /* wipe the previous plan */
    guest_call(ctx, K_HB16_StepsPhaseReset, ai + HB16_STEPS);
    guest_call(ctx, K_HB16_ClearChosen, ai + HB16_CHOSEN);
    guest_call(ctx, K_HB16_RefreshCounts, ai);
    guest_call(ctx, K_HB16_PenaltyThunk, ai);
    /* restart the state machine */
    g_w32(ctx, ai + HB16_CURSOR, 0);
    g_w32(ctx, ai + HB16_SM_STATE, 0);
    hb16_reset_state(ctx, ai);
    ctx->gpr[3] = 1;
}

/* PSO3_AI_PlanDriver (original: 0x80270860, 37 instructions).
 * Drives plan construction. r4 == 0 resets the driver state (+0x724) to 0 and returns 0.
 * State 0: PlanBegin, and when it succeeds go to state 1. State 1: PlanStateMachine, and when it
 * reports finished go to state 2 and return 1. Other states do nothing.
 * Args: r3 = ai, r4 = active flag. Result r3 = 1 only on the tick the plan finishes. */
void port_AI_PlanDriver(CPUState* ctx) {
    const u32 ai = ctx->gpr[3];
    if (ctx->gpr[4] == 0) {
        g_w32(ctx, ai + HB16_DRV_STATE, 0);
        ctx->gpr[3] = 0;
        return;
    }
    u32 finished = 0;
    const s32 state = g_s32(ctx, ai + HB16_DRV_STATE);
    if (state == 0) {
        if (guest_call(ctx, K_HB16_PlanBegin, ai) != 0) g_w32(ctx, ai + HB16_DRV_STATE, 1);
    } else if (state == 1) {
        if (guest_call(ctx, K_HB16_PlanStateMachine, ai) != 0) {
            g_w32(ctx, ai + HB16_DRV_STATE, 2);
            finished = 1;
        }
    }
    ctx->gpr[3] = finished;
}

/* PSO3_AI_FindComboSlot (original: 0x802ABC04, 63 instructions).
 * Looks for a combo recipe (five weight ids starting at 0x74 Hunter / 0x7B Arkz, each mapped by
 * the weight set to a combo table entry) that is satisfied for the request's card. For the first
 * satisfied one, returns the address of the own player's card slot (six slots of 0x4C bytes at
 * player + 0x7C) whose card id (s16 at +6) equals the recipe's card id; 0 if none.
 * Args: r3 = ai, r4 = request (s16 card id at +0). Result r3 = card slot address or 0. */
void port_AI_FindComboSlot(CPUState* ctx) {
    const u32 ai = ctx->gpr[3], req = ctx->gpr[4];
    u32 satisfied = 0, entry = 0;

    /* try the five combo recipes of this AI kind until one is satisfied */
    const u32 obj = guest_call(ctx, K_HB16_Sim_GetD8, g_u32(ctx, ai + HB16_SIM));
    const u32 base_id = (g_s32(ctx, ai + HB16_KIND) == 0) ? HB16_W_COMBO_HUNTER : HB16_W_COMBO_ARKZ;

    for (u32 j = 0; j < HB16_COMBO_TRIES; j++) {
        const u32 weight = guest_call(ctx, K_HB16_GetWeight, ai + HB16_WEIGHTS, base_id + j);
        entry = guest_call(ctx, K_HB16_ComboTable_GetEntry, weight);
        if (entry == 0) continue;
        const u32 owner = guest_call(ctx, K_HB16_CardHandle_GetPlayer, (u32)g_s16(ctx, req));
        const s32 own = g_s16(ctx, ai + HB16_PLAYER);
        const s32 owner16 = (s16)owner;
        satisfied = guest_call(ctx, K_HB16_ComboRecipe_IsSatisfied, obj, (u32)own,
                               (owner16 - own) != 0 ? 1u : 0u, 0xFFFFFFFFu, entry, 2u);
        if (satisfied != 0) break;
    }

    /* find the own player's card slot holding the recipe's card */
    u32 found = 0;
    if (satisfied != 0) {
        const u32 sim = g_u32(ctx, ai + HB16_SIM);
        u32 slot = g_u32(ctx, sim + HB16_SIM_PLAYERS)
                 + (u32)(g_s16(ctx, ai + HB16_PLAYER) * HB16_PLAYER_STRIDE) + HB16_PLAYER_SLOTS;
        const s32 want = g_s16(ctx, g_u32(ctx, entry + HB16_COMBO_RECIPE) + 2);
        for (int i = 0; i < HB16_SLOT_COUNT; i++, slot += HB16_SLOT_SIZE) {
            if (g_s16(ctx, slot + HB16_SLOT_ID) == want) { found = slot; break; }
        }
    }
    ctx->gpr[3] = found;
}

/* PSO3_AI_DispatchByCardClass (original: 0x802AC5D8, 59 instructions).
 * Picks the chooser for a request by its card's class: the card table record's s16 at +0x98
 * divided by 1000, then modulo 10 (a signed quotient): 0 -> DeckBuildShuffledOrder, 1 ->
 * CardTable via thunk, 2 -> SelectEntryByPriority, 3 -> CardTable thunk 3; anything else, or a
 * null request, -> -1. The chooser gets (ai, request, info) and its result is returned.
 * Args: r3 = ai, r4 = request, r5 = player info buffer. Result r3 = card id or -1. */
void port_AI_DispatchByCardClass(CPUState* ctx) {
    const u32 ai = ctx->gpr[3], req = ctx->gpr[4], info = ctx->gpr[5];
    if (req == 0) { ctx->gpr[3] = 0xFFFFFFFFu; return; }

    /* class = (class code / 1000) % 10 of the request card's table record */
    u32 result = 0xFFFFFFFFu;
    const u32 rec = guest_call(ctx, K_HB16_CardTable_GetRecord, (u32)g_s16(ctx, req + HB16_REQ_CLASS_CARD));
    const s32 q = port_div(g_s16(ctx, rec + HB16_CARDREC_CLASS), 1000);
    const s32 cls = q - port_div(q, 10) * 10;
    switch (cls) {
    case 0: result = guest_call(ctx, K_HB16_Deck_BuildShuffledOrder, ai, req, info); break;
    case 1: result = guest_call(ctx, K_HB16_CardTable_ViaThunk, ai, req, info); break;
    case 2: result = guest_call(ctx, K_HB16_Card_SelectByPriority, ai, req, info); break;
    case 3: result = guest_call(ctx, K_HB16_CardTable_Thunk3, ai, req, info); break;
    default: break;
    }
    ctx->gpr[3] = result;
}

/* PSO3_AI_ChooseActionCard (original: 0x802AC94C, 53 instructions).
 * Chooses the action card to play. Initialises the outputs (last action card +0xC04 = -1,
 * *out_rec = 0, *out_id = -1, *out_count = 0), gathers the player info (4 entries of 0x20 bytes
 * in a local buffer), looks up the request record and dispatches by card class. If a card id
 * (not -1) came back: *out_rec = request, *out_id = id, *out_count = number of info entries with
 * +4 and +8 nonzero and +0x14 == 3, and the id is remembered at ai+0xC04.
 * Args: r3 = ai, r4 = &out_rec (u32*), r5 = &out_id (s16*), r6 = &out_count (s32*).
 * Result r3 = the dispatched card id (or 0 / the -1 id when nothing was chosen). */
void port_AI_ChooseActionCard(CPUState* ctx) {
    const u32 ai = ctx->gpr[3], out_rec = ctx->gpr[4], out_id = ctx->gpr[5], out_count = ctx->gpr[6];
    const u32 FRAME = 0xA0;
    const u32 sp = port_frame_enter(ctx, FRAME);
    const u32 info = sp + 8;                         /* 4 x 0x20 bytes of player info */
    u32 ret;

    /* nothing chosen yet */
    g_w16(ctx, ai + HB16_LAST_ACTION, 0xFFFFu);
    g_w32(ctx, out_rec, 0);
    g_w16(ctx, out_id, 0xFFFFu);
    g_w32(ctx, out_count, 0);

    /* gather info, find the request, dispatch by its card class */
    guest_call(ctx, K_HB16_GatherPlayerInfo, ai, info);
    const u32 req = guest_call(ctx, K_HB16_LookupRecord, ai, info);
    ret = req;
    if (req != 0) {
        ret = guest_call(ctx, K_HB16_DispatchByCardClass, ai, req, info);
        if ((s16)ret != -1) {
            g_w32(ctx, out_rec, req);
            g_w16(ctx, out_id, ret);
            for (u32 i = 0; i < HB16_INFO_ENTRIES; i++) {
                const u32 e = info + i * HB16_INFO_ENTRY_SIZE;
                if (g_s32(ctx, e + HB16_INFO_A) != 0 && g_s32(ctx, e + HB16_INFO_B) != 0 && g_s32(ctx, e + HB16_INFO_MODE) == HB16_INFO_MODE_COUNTED)
                    g_w32(ctx, out_count, g_u32(ctx, out_count) + 1);
            }
            g_w16(ctx, ai + HB16_LAST_ACTION, ret);
        }
    }
    port_frame_leave(ctx, FRAME);
    ctx->gpr[3] = ret;
}
