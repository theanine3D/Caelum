/* ai_b4.c - readable ports of the PSO Ep.III AI planner (0x8025B22C - 0x8025BAFC).
 *
 * The "AI context" (called `ai` below, the `this` of every function here) is the CPU player's
 * planner object. Offsets used here (all names are file-local):
 *   +0x18 vtable          +0x1C own player index (s16)   +0x20 side flag (0 = first player side)
 *   +0x24 team            +0x98 candidate list: 16-byte entries {s16 card id, u32 kind, s32 score}
 *   +0x2D8 candidate count  +0x2DC weight set (PSO3_AI_GetWeight(ai+0x2DC, index) -> s16 weight)
 *   +0xC00 simulation state (PSO3_AI_Sim_*)
 *   +0xC08 chosen-card list (short list: Contains / Append)   +0xC18 buckets of cards, 6 slots of
 *   4 bytes each, 0x18 bytes per bucket   +0xC78 bucket sizes (4 x u32)   +0xC88 planner mode
 *   +0xC8C largest bucket index   +0xC94 its size   +0xCA8 / +0xCAC / +0xCB0 pick caps / mode
 *   +0xCB4 number of cards wanted   +0xCB8 number picked so far
 */
#include "port.h"

/* ---- file-local constants ---- */
enum {
    AIB4_VTABLE = 0x18,       /* object vtable pointer */
    AIB4_PLAYER = 0x1C,       /* s16: own player index */
    AIB4_SIDE = 0x20,         /* u32: 0 / nonzero selects which weight row is used */
    AIB4_TEAM = 0x24,         /* s32: own team */
    AIB4_CAND_LIST = 0x98,    /* candidate entries start here, 16 bytes each */
    AIB4_CAND_COUNT = 0x2D8,  /* u32: number of candidate entries written */
    AIB4_WEIGHTS = 0x2DC,     /* weight set object (arg 0 of PSO3_AI_GetWeight) */
    AIB4_SIM = 0xC00,         /* pointer to the simulation state */
    AIB4_PICKED = 0xC08,      /* short list of cards already chosen */
    AIB4_BUCKETS = 0xC18,     /* bucket card pointers: [bucket * 0x18 + slot * 4] */
    AIB4_BUCKET_SIZE = 0xC78, /* u32 x 4: cards in each bucket */
    AIB4_MODE = 0xC88,        /* planner mode used by ScoreWeighted_F */
    AIB4_BIGGEST = 0xC8C,     /* index of the largest bucket */
    AIB4_BIGGEST_N = 0xC94,   /* size of the largest bucket */
    AIB4_CAP_BUCKETS = 0xCA8, /* most cards to take from the crowded buckets */
    AIB4_CAP_RARITY = 0xCAC,  /* most cards to take by rarity class (also the weighted-F result) */
    AIB4_RARITY_MODE = 0xCB0, /* 0 = take common (class < 4), nonzero = take rare (class >= 4) */
    AIB4_WANTED = 0xCB4,      /* number of cards the plan wants in total */
    AIB4_HAVE = 0xCB8,        /* number of cards picked so far */

    AIB4_CAND_SIZE = 16,      /* candidate entry: +0 s16 card id, +4 u32 kind, +8 s32 score */
    AIB4_CAND_ID = 0,
    AIB4_CAND_KIND = 4,
    AIB4_CAND_SCORE = 8,

    AIB4_SLOT_CARDID = 8,     /* card slot (from GetCardSlot): s16 card id */
    AIB4_SLOT_FLAGS = 0x24,   /* card slot: u32 flags, bit 0x2 = card is excluded from targeting */
    AIB4_SLOT_FLAG_EXCLUDED = 0x2,

    /* phase state reset by ResetPhaseState (all u32) */
    AIB4_PH_LIMIT_A = 0x28,   /* start value 8 */
    AIB4_PH_LIMIT_B = 0x2C,   /* start value 8 */
    AIB4_PH_LIMIT_C = 0x30,   /* start value 8 */
    AIB4_PH_FLAG = 0x34,      /* start value 1 */
    AIB4_PH_COUNT_A = 0x38,   /* start value 0 */
    AIB4_PH_COUNT_B = 0x40,   /* start value 0 */

    /* vtable slot 6 of the planner vtable (byte offset 0x18): virtual init */
    AIB4_VT_INIT = 0x18,

    /* sim state: pointer to the player blocks at +0x10, each 0x175C bytes; six 0x4C-byte card entries from +0x7C */
    AIB4_SIM_PLAYERS = 0x10,
    AIB4_PLAYER_BLOCK_SIZE = 0x175C,
    AIB4_PLAYER_CARDS = 0x7C,
    AIB4_CARD_ENTRY_SIZE = 0x4C,
    AIB4_CARD_ENTRY_DEFID = 6,   /* s16: card definition id (for CardTable_Record) */
    AIB4_CARD_ENTRY_ID = 8,      /* s16: card id, -1 = empty slot */
    AIB4_REC_CLASS = 0x45,       /* card definition record: s8 rarity class */

    /* stack slots of the PickTargets functions */
    AIB4_STK_IDS = 8,            /* s16 array of candidate card ids */
    AIB4_STK_SHUFFLE = 0x14,     /* u32 array of shuffled indices */

    /* weight indices of the bonus weight in the weighted roll */
    AIB4_W_BONUS_FIRST = 0x73,
    AIB4_W_BONUS_SECOND = 0x79,
};

#define AIB4_VTABLE_PLANNER G_AIB4_VTABLE_PLANNER       /* planner vtable */
#define AIB4_RAND_BIAS_DOUBLE G_AIB4_RAND_BIAS_DOUBLE     /* f64 bias constant of the int->double trick (2^52 + 2^31) */
#define AIB4_RAND_SCALE_OFF 0x3EB8u           /* r2-0x3EB8: f32 3.0517578125e-05 (2^-15): scale of rand() */
#define AIB4_WEIGHT_SCALE_OFF 0x3EB4u         /* r2-0x3EB4: f32 0.01: scale of the weight percent */

/* game functions called here */
static const u32 AIB4_Sim_GetCardSlot = PSO3_AI_Sim_GetCardSlot;     /* (sim, player, index) -> card slot ptr */
static const u32 AIB4_Sim_CountLiveCards = PSO3_AI_Sim_CountLiveCards;  /* (sim, player) -> count */
static const u32 AIB4_Sim_GetPlayerTeam = PSO3_AI_Sim_GetPlayerTeam;   /* (sim, player) -> team or -1 */
static const u32 AIB4_Sim_GetPlayerField28 = PSO3_AI_Sim_GetPlayerField28;/* (sim, player) -> small state number */
static const u32 AIB4_List_ContainsShort = PSO3_List_ContainsShort6;  /* (list, s16) -> bool */
static const u32 AIB4_List_AppendShort = PSO3_List_AppendShort;    /* (list, s16) */
static const u32 AIB4_Rand_Shuffled = PSO3_Rand_ShuffledIndices_Thunk;       /* (out u32[], count, total) */
static const u32 AIB4_CardTable_Record = PSO3_CardTable_GetRecordById_Thunk_8022C7C0;    /* (card id) -> card definition record */
static const u32 AIB4_GetWeight = PSO3_AI_GetWeight;           /* (weights, index) -> s16 weight */
static const u32 AIB4_GetWeightBonusFlag = PSO3_AI_GetWeightBonusFlag;  /* () -> s8 rules flag */
static const u32 AIB4_Rand = SDK_rand;                /* () -> int */

/* the score callees of the candidate builders */
static const u32 AIB4_Score_Target_22_29 = PSO3_AI_ScoreArkz_Target_22_29;     /* (ai, player) -> score */
static const u32 AIB4_Score_TargetPriority = PSO3_AI_ScoreArkz_TargetPriority_2a_39;   /* (ai, card slot) -> score */
static const u32 AIB4_Score_Target_0d_14 = PSO3_AI_ScoreArkz_Target_0d_14;     /* (ai, player) -> score */
static const u32 AIB4_Score_CardStats = PSO3_AI_ScoreArkz_CardStats_15_21;        /* (ai, card slot) -> score */
static const u32 AIB4_Score_SelfState = PSO3_AI_ScoreArkz_SelfState_00_0c;        /* (ai) -> score */

static u32 aib4_sim(CPUState* ctx, u32 ai) { return g_u32(ctx, ai + AIB4_SIM); }

/* Appends one candidate entry {card id, kind, score} to the list at ai+0x98 and counts it. */
static u32 aib4_cand_entry(CPUState* ctx, u32 ai) {
    return ai + AIB4_CAND_LIST + g_u32(ctx, ai + AIB4_CAND_COUNT) * AIB4_CAND_SIZE;
}
static void aib4_cand_bump(CPUState* ctx, u32 ai) {
    g_w32(ctx, ai + AIB4_CAND_COUNT, g_u32(ctx, ai + AIB4_CAND_COUNT) + 1);
}

/* PSO3_AI_ResetPhaseState (original: 0x8025B22C, 17 instructions).
 * Puts the planner's phase fields back to their start values: three limits = 8, a flag = 1, two
 * counters = 0, then clears the analysis flags (PSO3_TCardAIAnalysis_ResetFlags3C).
 * Arg r3 = ai. No result. */
void port_AI_ResetPhaseState(CPUState* ctx) {
    const u32 ai = ctx->gpr[3];
    g_w32(ctx, ai + AIB4_PH_LIMIT_A, 8);
    g_w32(ctx, ai + AIB4_PH_LIMIT_B, 8);
    g_w32(ctx, ai + AIB4_PH_LIMIT_C, 8);
    g_w32(ctx, ai + AIB4_PH_FLAG, 1);
    g_w32(ctx, ai + AIB4_PH_COUNT_A, 0);
    g_w32(ctx, ai + AIB4_PH_COUNT_B, 0);
    guest_call(ctx, PSO3_TCardAIAnalysis_ResetFlags3C, ai, 1, 8);   /* r4 = 1, r5 = 8 are still live from the stores above */
}

/* PSO3_AI_Ctx_Construct (original: 0x8025B270, 33 instructions).
 * Constructor of the AI context: runs the TObject constructor (arg r4 is its parent), installs the
 * planner vtable 0x8047D880, stores the player index (s16 r5) at +0x1C, looks up that player's
 * object in the table at 0x804D6C30 and caches two of its fields at +0x20 / +0x24, then calls
 * vtable slot 6 (offset 0x18) of the new vtable on the object. Returns the object (r3).
 * INDIRECT CALL: the slot is read from guest memory. */
void port_AI_Ctx_Construct(CPUState* ctx) {
    const u32 ai = ctx->gpr[3], parent = ctx->gpr[4], player = ctx->gpr[5];
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, ai, parent);
    g_w32(ctx, ai + AIB4_VTABLE, AIB4_VTABLE_PLANNER);
    const s32 idx = (int16_t)player;
    const u32 obj = g_u32(ctx, G_PLAYER_TABLE + ((u32)idx << 2));
    g_w16(ctx, ai + AIB4_PLAYER, player);
    g_w32(ctx, ai + AIB4_SIDE, guest_call(ctx, PSO3_Object_Get20D, obj));
    g_w32(ctx, ai + AIB4_TEAM, guest_call(ctx, PSO3_TCardRuler_Get24, obj));
    const u32 vt = g_u32(ctx, ai + AIB4_VTABLE);
    guest_call(ctx, g_u32(ctx, vt + AIB4_VT_INIT), ai);                       /* virtual init */
    ctx->gpr[3] = ai;
}

/* PSO3_AI_ScoreArkz_Dispatch (original: 0x8025B41C, 55 instructions).
 * Adds the candidate entries for one enemy player `player` (r4): the player's first card as
 * kind 1 scored by Target_22_29, then every further live card (index 1..n-1) as kind 3 scored by
 * TargetPriority. Each entry is {card id, kind, score} at ai+0x98+count*16; count (ai+0x2D8) grows
 * by one per entry. Args: r3 = ai, r4 = player. No result. */
void port_AI_ScoreArkz_Dispatch(CPUState* ctx) {
    const u32 ai = ctx->gpr[3], player = ctx->gpr[4];
    u32 entry = aib4_cand_entry(ctx, ai);
    u32 slot = guest_call(ctx, AIB4_Sim_GetCardSlot, aib4_sim(ctx, ai), player, 0);
    g_w16(ctx, entry + AIB4_CAND_ID, (u32)g_s16(ctx, slot + AIB4_SLOT_CARDID));
    g_w32(ctx, entry + AIB4_CAND_KIND, 1);
    g_w32(ctx, entry + AIB4_CAND_SCORE, guest_call(ctx, AIB4_Score_Target_22_29, ai, player));
    entry += AIB4_CAND_SIZE;
    aib4_cand_bump(ctx, ai);

    const s32 live = (s32)guest_call(ctx, AIB4_Sim_CountLiveCards, aib4_sim(ctx, ai), player);
    for (s32 i = 1; i < live; i++) {
        slot = guest_call(ctx, AIB4_Sim_GetCardSlot, aib4_sim(ctx, ai), player, (u32)i);
        g_w16(ctx, entry + AIB4_CAND_ID, (u32)g_s16(ctx, slot + AIB4_SLOT_CARDID));
        g_w32(ctx, entry + AIB4_CAND_KIND, 3);
        g_w32(ctx, entry + AIB4_CAND_SCORE, guest_call(ctx, AIB4_Score_TargetPriority, ai, slot));
        entry += AIB4_CAND_SIZE;
        aib4_cand_bump(ctx, ai);
    }
}

/* PSO3_AI_ScoreArkz_SelfStateCombined (original: 0x8025B4F8, 58 instructions).
 * Candidate entries for the cards of friendly player `player` (r4): base = Target_0d_14(ai,
 * player). If the player has exactly one live card, one entry {card 0, kind 0, base}. Then every
 * card index 1..n-1 gets an entry of kind 2 scored base + CardStats(ai, slot). Args: r3 = ai,
 * r4 = player. No result. */
void port_AI_ScoreArkz_SelfStateCombined(CPUState* ctx) {
    const u32 ai = ctx->gpr[3], player = ctx->gpr[4];
    const u32 base = guest_call(ctx, AIB4_Score_Target_0d_14, ai, player);
    const s32 live = (s32)guest_call(ctx, AIB4_Sim_CountLiveCards, aib4_sim(ctx, ai), player);
    u32 entry = aib4_cand_entry(ctx, ai);
    if (live == 1) {
        u32 slot = guest_call(ctx, AIB4_Sim_GetCardSlot, aib4_sim(ctx, ai), player, 0);
        g_w16(ctx, entry + AIB4_CAND_ID, (u32)g_s16(ctx, slot + AIB4_SLOT_CARDID));
        g_w32(ctx, entry + AIB4_CAND_KIND, 0);
        g_w32(ctx, entry + AIB4_CAND_SCORE, base);
        entry += AIB4_CAND_SIZE;
        aib4_cand_bump(ctx, ai);
    }
    for (s32 i = 1; i < live; i++) {
        u32 slot = guest_call(ctx, AIB4_Sim_GetCardSlot, aib4_sim(ctx, ai), player, (u32)i);
        g_w16(ctx, entry + AIB4_CAND_ID, (u32)g_s16(ctx, slot + AIB4_SLOT_CARDID));
        g_w32(ctx, entry + AIB4_CAND_KIND, 2);
        g_w32(ctx, entry + AIB4_CAND_SCORE, base + guest_call(ctx, AIB4_Score_CardStats, ai, slot));
        entry += AIB4_CAND_SIZE;
        aib4_cand_bump(ctx, ai);
    }
}

/* PSO3_AI_ScoreArkz_DispatchCombined (original: 0x8025B5E0, 43 instructions).
 * For each of the four players: skip players with no team or on the AI's own team, or whose first
 * card has bit 0x2 of its +0x24 flags set; otherwise Field28 == 0 -> SelfStateCombined,
 * Field28 == 1 -> Dispatch (both add candidate entries). Arg r3 = ai. No result. */
void port_AI_ScoreArkz_DispatchCombined(CPUState* ctx) {
    const u32 ai = ctx->gpr[3];
    for (s32 p = 0; p < 4; p++) {
        const s32 team = (s32)guest_call(ctx, AIB4_Sim_GetPlayerTeam, aib4_sim(ctx, ai), (u32)p);
        if (team == -1 || team == g_s32(ctx, ai + AIB4_TEAM)) continue;
        const u32 slot = guest_call(ctx, AIB4_Sim_GetCardSlot, aib4_sim(ctx, ai), (u32)p, 0);
        if (g_u32(ctx, slot + AIB4_SLOT_FLAGS) & AIB4_SLOT_FLAG_EXCLUDED) continue;     /* first card flag 0x2 */
        const s32 kind = (s32)guest_call(ctx, AIB4_Sim_GetPlayerField28, aib4_sim(ctx, ai), (u32)p);
        if (kind == 0) {
            guest_call(ctx, PSO3_AI_ScoreArkz_SelfStateCombined, ai, (u32)p);
        } else if (kind == 1) {
            guest_call(ctx, PSO3_AI_ScoreArkz_Dispatch, ai, (u32)p);
        }
    }
}

/* PSO3_AI_ScoreArkz_SelfStateEntry (original: 0x8025B68C, 28 instructions).
 * Adds the entry for the AI's own first card: {card id, kind 1, SelfState_00_0c(ai)} at
 * ai+0x98+count*16 and counts it. Arg r3 = ai. No result. */
void port_AI_ScoreArkz_SelfStateEntry(CPUState* ctx) {
    const u32 ai = ctx->gpr[3];
    const u32 slot = guest_call(ctx, AIB4_Sim_GetCardSlot, aib4_sim(ctx, ai),
                                (u32)g_s16(ctx, ai + AIB4_PLAYER), 0);
    const u32 entry = aib4_cand_entry(ctx, ai);
    g_w16(ctx, entry + AIB4_CAND_ID, (u32)g_s16(ctx, slot + AIB4_SLOT_CARDID));
    g_w32(ctx, entry + AIB4_CAND_KIND, 1);
    g_w32(ctx, entry + AIB4_CAND_SCORE, guest_call(ctx, AIB4_Score_SelfState, ai));
    aib4_cand_bump(ctx, ai);
}

/* PSO3_AI_ScoreArkz_CombinedDispatch (original: 0x8025B6FC, 13 instructions).
 * Builds the whole candidate list: own entry (SelfStateEntry) then the other players
 * (DispatchCombined). Arg r3 = ai. No result. */
void port_AI_ScoreArkz_CombinedDispatch(CPUState* ctx) {
    const u32 ai = ctx->gpr[3];
    guest_call(ctx, PSO3_AI_ScoreArkz_SelfStateEntry, ai);
    guest_call(ctx, PSO3_AI_ScoreArkz_DispatchCombined, ai);
}

/* Shared tail of the three PickTargets functions: shuffle the first `have` of `total` candidate
 * indices (the host helper writes u32 indices to sp+0x14), then append each chosen card id (the
 * s16 array at sp+8) to the chosen list at ai+0xC08 and count it at ai+0xCB8. */
static void aib4_append_shuffled(CPUState* ctx, u32 ai, u32 sp, s32 take, s32 total) {
    guest_call(ctx, AIB4_Rand_Shuffled, sp + AIB4_STK_SHUFFLE, (u32)take, (u32)total);
    for (s32 i = 0; i < take; i++) {
        const u32 pick = g_u32(ctx, sp + AIB4_STK_SHUFFLE + (u32)i * 4);
        const s32 id = g_s16(ctx, sp + AIB4_STK_IDS + (pick << 1));
        guest_call(ctx, AIB4_List_AppendShort, ai + AIB4_PICKED, (u32)id);
        g_w32(ctx, ai + AIB4_HAVE, g_u32(ctx, ai + AIB4_HAVE) + 1);
    }
}

/* PSO3_AI_PickTargets_ByRarityClass (original: 0x8025B730, 85 instructions).
 * While the plan still wants cards (+0xCB4 - +0xCB8 > 0): of the AI player's six deck/hand slots
 * (stride 0x4C in the player block of the sim state) collect the card ids not yet chosen whose
 * card-definition class (+0x45, signed) is >= 4 when ai+0xCB0 != 0, or < 4 when it is 0. Take up
 * to min(wanted, cap +0xCAC, found) of them in random order and append them to the chosen list.
 * Arg r3 = ai. No result. Calls rand through the shuffle (consumes random numbers). */
void port_AI_PickTargets_ByRarityClass(CPUState* ctx) {
    const u32 ai = ctx->gpr[3];
    s32 take = g_s32(ctx, ai + AIB4_WANTED) - g_s32(ctx, ai + AIB4_HAVE);
    if (take <= 0) return;
    const u32 sp = port_frame_enter(ctx, 0x50);
    if (take > g_s32(ctx, ai + AIB4_CAP_RARITY)) take = g_s32(ctx, ai + AIB4_CAP_RARITY);

    u32 entry = g_u32(ctx, aib4_sim(ctx, ai) + AIB4_SIM_PLAYERS) + (u32)(g_s16(ctx, ai + AIB4_PLAYER) * AIB4_PLAYER_BLOCK_SIZE) + AIB4_PLAYER_CARDS;
    s32 found = 0;
    for (s32 i = 0; i < 6; i++, entry += AIB4_CARD_ENTRY_SIZE) {
        const s32 id = g_s16(ctx, entry + AIB4_CARD_ENTRY_ID);
        if (id == -1) continue;
        if (guest_call(ctx, AIB4_List_ContainsShort, ai + AIB4_PICKED, (u32)id)) continue;
        const u32 rec = guest_call(ctx, AIB4_CardTable_Record, (u32)g_s16(ctx, entry + AIB4_CARD_ENTRY_DEFID));
        const s32 cls = g_s8(ctx, rec + AIB4_REC_CLASS);
        const u32 want_rare = g_u32(ctx, ai + AIB4_RARITY_MODE);
        if ((want_rare != 0 && cls >= 4) || (want_rare == 0 && cls < 4)) {
            g_w16(ctx, sp + AIB4_STK_IDS + (u32)found * 2, (u32)id);
            found++;
        }
    }
    if (take > found) take = found;
    aib4_append_shuffled(ctx, ai, sp, take, found);
    port_frame_leave(ctx, 0x50);
}

/* PSO3_AI_PickTargets_FromCrowdedBuckets (original: 0x8025B884, 76 instructions).
 * Same idea, but candidates are the cards of every bucket (4 buckets, sizes at +0xC78) that holds
 * at least 2 cards and is not yet in the chosen list; cap is +0xCA8. Arg r3 = ai. No result.
 * The scratch id array is only 12 bytes before the shuffle array (as in the original, so a very
 * crowded plan overwrites it exactly like the original does). */
void port_AI_PickTargets_FromCrowdedBuckets(CPUState* ctx) {
    const u32 ai = ctx->gpr[3];
    s32 take = g_s32(ctx, ai + AIB4_WANTED) - g_s32(ctx, ai + AIB4_HAVE);
    if (take <= 0) return;
    const u32 sp = port_frame_enter(ctx, 0x70);
    if (take > g_s32(ctx, ai + AIB4_CAP_BUCKETS)) take = g_s32(ctx, ai + AIB4_CAP_BUCKETS);

    s32 found = 0;
    for (u32 b = 0; b < 4; b++) {
        const s32 size = g_s32(ctx, ai + AIB4_BUCKET_SIZE + b * 4);
        if (size < 2) continue;
        for (s32 i = 0; i < size; i++) {
            const u32 card = g_u32(ctx, ai + b * 0x18 + AIB4_BUCKETS + (u32)i * 4);
            const s32 id = g_s16(ctx, card + AIB4_SLOT_CARDID);
            if (guest_call(ctx, AIB4_List_ContainsShort, ai + AIB4_PICKED, (u32)id)) continue;
            g_w16(ctx, sp + AIB4_STK_IDS + (u32)found * 2, (u32)id);
            found++;
        }
    }
    if (take > found) take = found;
    aib4_append_shuffled(ctx, ai, sp, take, found);
    port_frame_leave(ctx, 0x70);
}

/* PSO3_AI_PickTargets_FromLargestBucket (original: 0x8025B9B4, 67 instructions).
 * Same, but candidates come from the single largest bucket (index +0xC8C, size +0xC94, which is
 * also the cap) and are the cards not yet in the chosen list. Arg r3 = ai. No result. */
void port_AI_PickTargets_FromLargestBucket(CPUState* ctx) {
    const u32 ai = ctx->gpr[3];
    s32 take = g_s32(ctx, ai + AIB4_WANTED) - g_s32(ctx, ai + AIB4_HAVE);
    if (take <= 0) return;
    const u32 sp = port_frame_enter(ctx, 0x50);
    if (take > g_s32(ctx, ai + AIB4_BIGGEST_N)) take = g_s32(ctx, ai + AIB4_BIGGEST_N);

    s32 found = 0;
    for (s32 i = 0; i < g_s32(ctx, ai + AIB4_BIGGEST_N); i++) {
        const u32 off = g_u32(ctx, ai + AIB4_BIGGEST) * 0x18 + (u32)i * 4;
        const u32 card = g_u32(ctx, ai + AIB4_BUCKETS + off);
        const s32 id = g_s16(ctx, card + AIB4_SLOT_CARDID);
        if (guest_call(ctx, AIB4_List_ContainsShort, ai + AIB4_PICKED, (u32)id)) continue;
        g_w16(ctx, sp + AIB4_STK_IDS + (u32)found * 2, (u32)id);
        found++;
    }
    if (take > found) take = found;
    aib4_append_shuffled(ctx, ai, sp, take, found);
    port_frame_leave(ctx, 0x50);
}

/* PSO3_AI_PickTargetsByRarityClassThunk (original: 0x8025BAC0, 15 instructions).
 * The whole target pick: largest bucket first, then crowded buckets, then by rarity class (each
 * stops at once when the plan already has all the cards it wants). Arg r3 = ai. */
void port_AI_PickTargetsByRarityClassThunk(CPUState* ctx) {
    const u32 ai = ctx->gpr[3];
    guest_call(ctx, PSO3_AI_PickTargets_FromLargestBucket, ai);
    guest_call(ctx, PSO3_AI_PickTargets_FromCrowdedBuckets, ai);
    guest_call(ctx, PSO3_AI_PickTargets_ByRarityClass, ai);
}

/* One weighted coin flip of ScoreWeighted_F: weight = GetWeight(set, idx_first or idx_second
 * depending on the side flag), plus the "bonus" weight (index 0x73 / 0x79) when the rules flag is
 * set. Then one rand(): true when  C1 * (float)rand  <  C2 * (float)weight  where C1 and C2 are the
 * two float constants at r2-0x3EB8 / r2-0x3EB4 (the scale of rand and of the weight percent). */
static int aib4_weighted_roll(CPUState* ctx, u32 ai, u32 idx_first, u32 idx_second) {
    const u32 weights = ai + AIB4_WEIGHTS;
    s32 weight = (s32)guest_call(ctx, AIB4_GetWeight, weights, g_u32(ctx, ai + AIB4_SIDE) == 0 ? idx_first : idx_second);
    if ((s32)guest_call(ctx, AIB4_GetWeightBonusFlag) != 0)
        weight += (s32)guest_call(ctx, AIB4_GetWeight, weights, g_u32(ctx, ai + AIB4_SIDE) == 0 ? AIB4_W_BONUS_FIRST : AIB4_W_BONUS_SECOND);
    const s32 r = (s32)guest_call(ctx, AIB4_Rand);

    /* the original converts an int to double with the 0x43300000 / 0x80000000 bias trick,
     * subtracts the bias constant (a double at 0x8041B0D8) and rounds to single */
    union { u64 u; f64 d; } bias, a, b;
    bias.u = ((u64)g_u32(ctx, AIB4_RAND_BIAS_DOUBLE) << 32) | g_u32(ctx, AIB4_RAND_BIAS_DOUBLE + 4);
    a.u = (0x43300000ull << 32) | ((u32)r ^ 0x80000000u);
    b.u = (0x43300000ull << 32) | ((u32)weight ^ 0x80000000u);
    const f32 f_rand = (f32)(a.d - bias.d);
    const f32 f_weight = (f32)(b.d - bias.d);
    const f32 lhs = g_f32(ctx, GUEST_R2 - AIB4_RAND_SCALE_OFF) * f_rand;
    const f32 rhs = g_f32(ctx, GUEST_R2 - AIB4_WEIGHT_SCALE_OFF) * f_weight;
    return lhs < rhs;
}

/* PSO3_AI_ScoreWeighted_F (original: 0x8025BAFC, 254 instructions).
 * Decides how many cards the planner may take by rarity class and stores it at ai+0xCAC. Result
 * (0, 1 or 2) depends on the planner mode at ai+0xC88:
 *   mode 1: weight row 0x6C/0x72  -> 1 on a successful roll
 *   mode 3: weight row 0x6D/0x73  -> 1 on success
 *   mode 4: weight row 0x6E/0x74  -> 1 on success
 *   mode 5: roll with row 0x6F/0x75 -> 1 on success, then a second roll with row 0x70/0x76
 *           -> 2 on success (overrides)
 *   any other mode: 0
 * (first index for ai+0x20 == 0, second for non-zero.) Each roll = two GetWeight calls (second only
 * when the rules bonus flag is set), then rand(). Arg r3 = ai. No result (stores to ai+0xCAC).
 * Host-side effect: draws random numbers. */
void port_AI_ScoreWeighted_F(CPUState* ctx) {
    const u32 ai = ctx->gpr[3];
    u32 count = 0;
    switch (g_u32(ctx, ai + AIB4_MODE)) {
    case 1: if (aib4_weighted_roll(ctx, ai, 0x6C, 0x72)) count = 1; break;
    case 3: if (aib4_weighted_roll(ctx, ai, 0x6D, 0x73)) count = 1; break;
    case 4: if (aib4_weighted_roll(ctx, ai, 0x6E, 0x74)) count = 1; break;
    case 5:
        if (aib4_weighted_roll(ctx, ai, 0x6F, 0x75)) count = 1;
        if (aib4_weighted_roll(ctx, ai, 0x70, 0x76)) count = 2;
        break;
    default: break;
    }
    g_w32(ctx, ai + AIB4_CAP_RARITY, count);
}
