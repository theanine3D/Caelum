/* ai_b5.c - readable ports of the PSO Ep.III AI-planner "behaviour flag" scorers and the
 * Arkz strategy choosers (cluster ai_b5).
 *
 * The AI context ("ai", the r3 of every function here) is a big object; the fields used:
 *   +0x1C  s16  seat / player index this AI plays
 *   +0x20  s32  faction: 0 = Hunters, otherwise Arkz (picks the weight id of each pair)
 *   +0x2DC      the behaviour weight table (read only through PSO3_AI_GetWeight(ai+0x2DC, id))
 *   +0x50  s32  live-card count tier   +0x6C  s32  hand/set count (> 0 means "has cards")
 *   +0xC00 ptr  the private sim board (battle snapshot)
 *   +0xC18      four buckets of 6 card pointers each (stride 0x18), see ClassifyFieldCards
 *   +0xC78      s32[4] bucket sizes   +0xC80 s32 (checked by ScoreWeighted_G)
 *   +0xC88 s32  count of field cards with rarity >= 4
 *   +0xC8C s32  index of the largest bucket   +0xC90 s32 its size
 *   +0xC94 s32  behaviour flag G   +0xC98 s32[4] per-bucket flag H   +0xCA8 s32 max of H
 *   +0xCAC s32  behaviour flag F   +0xCB4 s32 aggregate flag max(G, H, F)
 */
#include "port.h"

/* ---- callees (file-local; other drafts define the same names) ---- */
static const u32 K_AI_GetWeight                 = PSO3_AI_GetWeight; /* (table, id) -> weight        */
static const u32 K_AI_Sim_CountLiveCards        = PSO3_AI_Sim_CountLiveCards; /* (sim, seat) -> count         */
static const u32 K_AI_Sim_GetCardSlot           = PSO3_AI_Sim_GetCardSlot; /* (sim, seat, 0) -> slot ptr   */
static const u32 K_AI_Sim_FindCardSlotById      = PSO3_AI_Sim_FindCardSlotById; /* (sim, card id) -> slot ptr   */
static const u32 K_AI_Sim_PlayerIsTeamZero      = PSO3_AI_Sim_PlayerIsTeamZero; /* (sim, seat) -> 0/1           */
static const u32 K_AI_GridDistance              = PSO3_AI_GridDistance; /* (x1, y1, x2, y2) -> steps    */
static const u32 K_AI_ApplyPlanContinuityBonus  = PSO3_AI_ApplyPlanContinuityBonus_54_5b; /* (ai, cand, scores[5])        */
static const u32 K_AI_ScoreWeighted_F           = PSO3_AI_ScoreWeighted_F;
static const u32 K_AI_ScoreWeighted_G           = PSO3_AI_ScoreWeighted_G;
static const u32 K_AI_ScoreWeighted_H           = PSO3_AI_ScoreWeighted_H;
static const u32 K_RuleMenu_GetCurrentRules     = PSO3_RuleMenu_GetCurrentRules;
static const u32 K_CardTable_GetRecordById      = PSO3_CardTable_GetRecordById_Thunk_8022C7C0; /* (card id) -> card record     */
static const u32 K_CardHandle_GetPlayerIndex_b  = PSO3_CardHandle_GetPlayerIndex_b; /* (card id) -> seat            */
static const u32 K_GridRegion_Init              = PSO3_GridRegion_Init;
static const u32 K_GridRegion_BuildRadius       = PSO3_GridRegion_BuildRadius; /* (region, x, y, radius)       */
static const u32 K_GridRegion_Intersect         = PSO3_GridRegion_Intersect; /* (dst, a, b)                  */
static const u32 K_GridRegion_PopCount          = PSO3_GridRegion_PopCount;
static const u32 K_rand                         = SDK_rand;

/* ---- AI context field offsets ---- */
enum {
    AI_SEAT         = 0x1C,   /* s16 seat this AI plays */
    AI_FACTION      = 0x20,   /* s32 0 Hunters / else Arkz */
    AI_LIVE_TIER    = 0x50,   /* s32 live-card count tier */
    AI_HAND_COUNT   = 0x6C,   /* s32 hand/set count */
    AI_WEIGHTS      = 0x2DC,  /* weight table */
    AI_SIM          = 0xC00,  /* sim board pointer */
    AI_BUCKETS      = 0xC18,  /* 4 buckets x 6 card pointers (0x18 bytes each) */
    AI_BUCKET_COUNT = 0xC78,  /* s32[4] */
    AI_SPECIAL_CNT  = 0xC80,  /* s32 checked by ScoreWeighted_G */
    AI_RARE_COUNT   = 0xC88,  /* s32 cards with rarity >= 4 */
    AI_BIG_BUCKET   = 0xC8C,  /* s32 index of the largest bucket */
    AI_BIG_SIZE     = 0xC90,  /* s32 its size */
    AI_FLAG_G       = 0xC94,  /* s32 */
    AI_FLAG_H       = 0xC98,  /* s32[4] per bucket */
    AI_FLAG_H_MAX   = 0xCA8,  /* s32 */
    AI_FLAG_F       = 0xCAC,  /* s32 */
    AI_FLAG_ALL     = 0xCB4   /* s32 aggregate */
};

/* sim-board / card-slot fields */
enum {
    SIM_PLAYER_CARDS = 0x10,  /* sim ptr -> base of the per-player card arrays */
    SIM_REGIONS      = 0x18,  /* sim + 0x18 + (team<<6): per-team 64-byte grid region */
    CARDS_PER_PLAYER = 0x175C,
    CARDS_FIRST      = 0x7C,
    CARD_STRIDE      = 0x4C,
    CARD_TYPE        = 0x04,  /* s16 card slot type (2..5 are on-field kinds) */
    CARD_ID          = 0x06,  /* s16 card id */
    SLOT_X           = 0x19,  /* s8 grid x of a card slot */
    SLOT_Y           = 0x1A,  /* s8 grid y of a card slot */
    REC_CLASS_FLAG   = 0x8F,  /* s8 card record: splits type-4 cards into bucket 1 / 2 */
    REC_RARITY       = 0x45,  /* s8 card record rarity/cost */
    REGION_SHIFT     = 6,     /* team region stride is 64 bytes */
    CAND_CARD        = 0x00,  /* s16 candidate: card id */
    CAND_PRIORITY    = 0x08,  /* s32 candidate: priority value */
    BUCKET_STRIDE    = 0x18   /* bytes per bucket of 6 card pointers in ai+AI_BUCKETS */
};

/* Stack slots of the scorers (offsets from sp). */
enum {
    STK_SCORES      = 0x08,   /* ApplyPlanContinuityBonus score array s32[5] (ai_choose_from_scores) */
    STK_SCORE_0     = STK_SCORES + 0x00,  /* scores[0]: strategy 0 */
    STK_SCORE_3     = STK_SCORES + 0x0C,  /* scores[3]: strategy 3 */
    STK_REG_RADIUS  = 0x5C,   /* GridRegion (64 bytes): radius-1 square around the candidate card */
    STK_REG_HIT     = 0x1C    /* GridRegion (64 bytes): overlap with the team region */
};

/* Behaviour-weight ids used by the Arkz choosers (Hunters/Arkz pairs of the gates stay numeric). */
enum {
    W_AREA_S0 = 0x44, W_AREA_S3 = 0x45, W_AREA_CEIL = 0x46,   /* AREA chooser: base scores */
    W_AREA_HAS_CARDS = 0x47,    /* +strategy 0: has cards and live tier <= 1 */
    W_AREA_PRIORITY  = 0x48,    /* +strategy 3: candidate priority >= 0x50 */
    W_AREA_OVERLAP   = 0x49,    /* +strategy 3: radius-1 region overlaps the team region */
    W_NEAR_S0 = 0x4C, W_NEAR_S3 = 0x4D, W_NEAR_CEIL = 0x4E,   /* ScoreArkz_4c_51: base scores */
    W_NEAR_HAS_CARDS = 0x4F,    /* +strategy 0: has cards and live tier <= 1 */
    W_NEAR_PRIORITY  = 0x50,    /* +strategy 3: candidate priority >= 0x3C */
    W_NEAR_ADJACENT  = 0x51,    /* +strategy 3: candidate card within 1 grid step */
    W_BONUS_HUNTERS = 0x73, W_BONUS_ARKZ = 0x79   /* shared rule bonus (GetWeightBonusFlag) */
};

/* Candidate priority thresholds. */
enum { PRIORITY_NEAR = 0x3C, PRIORITY_AREA = 0x50 };

/* PSO3_AI_GetWeight(ai + 0x2DC, id) */
static s32 ai_weight(CPUState* ctx, u32 ai, u32 id) {
    return (s32)guest_call(ctx, K_AI_GetWeight, ai + AI_WEIGHTS, id);
}

/* The weight of a Hunters/Arkz pair of ids; the faction is re-read each time like the original. */
static s32 ai_faction_weight(CPUState* ctx, u32 ai, u32 id_hunters, u32 id_arkz) {
    return ai_weight(ctx, ai, g_s32(ctx, ai + AI_FACTION) == 0 ? id_hunters : id_arkz);
}

/* PSO3_AI_GetWeightBonusFlag (0x8025C7D8, 10 ins): the signed byte at +6 of the current battle
 * rules (PSO3_RuleMenu_GetCurrentRules). Non-zero turns on the "+0x73/+0x79" weight bonus in
 * every ScoreWeighted gate. Result in r3. */
void port_AI_GetWeightBonusFlag(CPUState* ctx) {
    u32 rules = guest_call(ctx, K_RuleMenu_GetCurrentRules);
    ctx->gpr[3] = (u32)g_s8(ctx, rules + 6);
}

/* The base weight of one gate plus (when the rule bonus is on) the shared bonus weight 0x73/0x79. */
static s32 ai_gate_weight(CPUState* ctx, u32 ai, u32 id_hunters, u32 id_arkz) {
    s32 w = ai_faction_weight(ctx, ai, id_hunters, id_arkz);
    port_AI_GetWeightBonusFlag(ctx);
    if ((s32)ctx->gpr[3] != 0)
        w += ai_faction_weight(ctx, ai, W_BONUS_HUNTERS, W_BONUS_ARKZ);
    return w;
}

/* The AI probability gate: draws rand() and returns 1 when f32(K1 * (f32)rand) < f32(0.01 * weight),
 * i.e. `weight` is a percent chance. The original goes through the int->double magic-number trick
 * on the stack, so the same four words are written at sp+8..0x17: the rand value at `rand_slot`
 * (0x0C or 0x14), the weight at the other one, each with the 0x43300000 exponent word below it. */
static int ai_gate(CPUState* ctx, u32 sp, s32 weight, u32 rand_slot) {
    u32 weight_slot = 0x20u - rand_slot;
    s32 rnd = (s32)guest_call(ctx, K_rand);
    g_w32(ctx, sp + rand_slot, (u32)rnd ^ 0x80000000u);
    g_w32(ctx, sp + rand_slot - 4, 0x43300000u);
    g_w32(ctx, sp + weight_slot, (u32)weight ^ 0x80000000u);
    g_w32(ctx, sp + weight_slot - 4, 0x43300000u);
    f32 k_rand = g_f32(ctx, GUEST_R2 - 0x3EB8u);   /* f32 3.0517578125e-05 = 1/32768: scale for rand() */
    f32 k_pct  = g_f32(ctx, GUEST_R2 - 0x3EB4u);   /* f32 0.01: percent -> probability */
    f32 roll   = k_rand * (f32)rnd;
    f32 chance = k_pct * (f32)weight;
    return roll < chance;
}

/* PSO3_AI_ScoreWeighted_G (0x8025BEF4, 120 ins): behaviour flag G, stored at ai+0xC94.
 * Argument r3 = ai context. Two situations:
 *   - few live cards (count <= 1) and bucket-0 count <= 0: gate on weight 0x72/0x78 (+bonus);
 *   - otherwise, if the +0xC80 count is <= 0: gate on weight 0x71/0x77 (+bonus);
 *   - else the flag is 0.
 * Host-side effect: draws one rand() (advances the game RNG). */
void port_AI_ScoreWeighted_G(CPUState* ctx) {
    u32 ai = ctx->gpr[3];
    u32 sp = port_frame_enter(ctx, 0x30);
    s32 flag = 0;

    s32 live = (s32)guest_call(ctx, K_AI_Sim_CountLiveCards, g_u32(ctx, ai + AI_SIM),
                               (u32)g_s16(ctx, ai + AI_SEAT));
    int few_cards = !((s32)((u32)live - 1u) > 0) && !(g_s32(ctx, ai + AI_BUCKET_COUNT) > 0);
    if (few_cards) {
        s32 w = ai_gate_weight(ctx, ai, 0x72, 0x78);
        if (ai_gate(ctx, sp, w, 0x0C)) flag = 1;
    } else if (!(g_s32(ctx, ai + AI_SPECIAL_CNT) > 0)) {
        s32 w = ai_gate_weight(ctx, ai, 0x71, 0x77);
        if (ai_gate(ctx, sp, w, 0x14)) flag = 1;
    }
    g_w32(ctx, ai + AI_FLAG_G, (u32)flag);
    port_frame_leave(ctx, 0x30);
}

/* PSO3_AI_ScoreWeighted_H (0x8025C0D4, 264 ins): per-bucket behaviour flags, ai+0xC98[i], and
 * their maximum at ai+0xCA8, for the four buckets of ClassifyFieldCards. Argument r3 = ai.
 * Bucket size 2/3/4 gates once on weight 0x67/0x68/0x69 (Hunters; +6 for Arkz) -> flag 1.
 * Bucket size 5 gates twice: weight 0x6A/0x70 -> flag 1, then weight 0x6B/0x71 -> flag 2.
 * Every gate adds the rule bonus 0x73/0x79 when GetWeightBonusFlag != 0.
 * Host-side effect: draws up to 2 rand() per bucket (advances the game RNG). */
void port_AI_ScoreWeighted_H(CPUState* ctx) {
    u32 ai = ctx->gpr[3];
    u32 sp = port_frame_enter(ctx, 0x40);

    for (u32 i = 0; i < 4; i++) {
        s32 flag = 0;
        s32 size = g_s32(ctx, ai + AI_BUCKET_COUNT + 4 * i);

        if (size == 2) {
            if (ai_gate(ctx, sp, ai_gate_weight(ctx, ai, 0x67, 0x6D), 0x0C)) flag = 1;
        } else if (size == 3) {
            if (ai_gate(ctx, sp, ai_gate_weight(ctx, ai, 0x68, 0x6E), 0x14)) flag = 1;
        } else if (size == 4) {
            if (ai_gate(ctx, sp, ai_gate_weight(ctx, ai, 0x69, 0x6F), 0x14)) flag = 1;
        }
        if (size == 5) {
            if (ai_gate(ctx, sp, ai_gate_weight(ctx, ai, 0x6A, 0x70), 0x14)) flag = 1;
            if (ai_gate(ctx, sp, ai_gate_weight(ctx, ai, 0x6B, 0x71), 0x14)) flag = 2;
        }

        g_w32(ctx, ai + AI_FLAG_H + 4 * i, (u32)flag);
        if (g_s32(ctx, ai + AI_FLAG_H_MAX) < flag)
            g_w32(ctx, ai + AI_FLAG_H_MAX, (u32)flag);
    }
    port_frame_leave(ctx, 0x40);
}

/* PSO3_AI_ScoreWeighted_FGH (0x8025C4F4, 25 ins): runs the three behaviour gates H, G, F (in that
 * order) and stores the largest of the flags G (+0xC94), H-max (+0xCA8) and F (+0xCAC) at
 * ai+0xCB4. Argument r3 = ai; the aggregate is also left in r3. Host-side effect: rand() draws. */
void port_AI_ScoreWeighted_FGH(CPUState* ctx) {
    u32 ai = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, K_AI_ScoreWeighted_H, ai);
    guest_call(ctx, K_AI_ScoreWeighted_G, ai);
    guest_call(ctx, K_AI_ScoreWeighted_F, ai);

    s32 best = g_s32(ctx, ai + AI_FLAG_G);
    s32 h = g_s32(ctx, ai + AI_FLAG_H_MAX);
    if (best < h) best = h;
    s32 f = g_s32(ctx, ai + AI_FLAG_F);
    if (best < f) best = f;
    g_w32(ctx, ai + AI_FLAG_ALL, (u32)best);
    ctx->gpr[3] = (u32)best;
    port_frame_leave(ctx, 0x10);
}

/* PSO3_AI_ClassifyFieldCards (0x8025C558, 79 ins): sorts the six card slots of this AI's player
 * into four buckets (pointers stored at ai+0xC18 + bucket*0x18 + n*4, sizes at ai+0xC78[]):
 *   slot type 2,3 -> bucket 0;  type 4 -> bucket 1 (record+0x8F == 0) or 2;  type 5 -> bucket 3;
 *   other types are not classified.
 * Counts classified cards whose record rarity (+0x45, signed) is >= 4 into ai+0xC88, and keeps
 * the largest bucket's size/index in ai+0xC90/+0xC8C (updated only when strictly larger than the
 * value already there). Argument r3 = ai; no result. Calls the card-table lookup in the original
 * order (once more for type 4 before the bucket is chosen). */
void port_AI_ClassifyFieldCards(CPUState* ctx) {
    u32 ai = ctx->gpr[3];
    u32 sim = g_u32(ctx, ai + AI_SIM);
    u32 card = g_u32(ctx, sim + SIM_PLAYER_CARDS)
             + (u32)g_s16(ctx, ai + AI_SEAT) * CARDS_PER_PLAYER + CARDS_FIRST;

    port_frame_enter(ctx, 0x20);
    for (int slot = 0; slot < 6; slot++, card += CARD_STRIDE) {
        int type = g_s16(ctx, card + CARD_TYPE);
        int bucket = 4;                              /* 4 = not classified */

        if (type == 4) {
            u32 rec = guest_call(ctx, K_CardTable_GetRecordById, (u32)g_s16(ctx, card + CARD_ID));
            bucket = (g_s8(ctx, rec + REC_CLASS_FLAG) != 0) ? 2 : 1;
        } else if (type >= 2 && type < 4) {
            bucket = 0;
        } else if (type == 5) {
            bucket = 3;
        }

        if (bucket != 4) {
            u32 count_at = ai + AI_BUCKET_COUNT + 4 * (u32)bucket;
            u32 n = g_u32(ctx, count_at);
            g_w32(ctx, count_at, n + 1);
            g_w32(ctx, ai + AI_BUCKETS + (u32)bucket * BUCKET_STRIDE + n * 4, card);

            u32 rec = guest_call(ctx, K_CardTable_GetRecordById, (u32)g_s16(ctx, card + CARD_ID));
            if (g_s8(ctx, rec + REC_RARITY) >= 4)
                g_w32(ctx, ai + AI_RARE_COUNT, g_u32(ctx, ai + AI_RARE_COUNT) + 1);
        }
    }

    for (u32 i = 0; i < 4; i++) {
        s32 count = g_s32(ctx, ai + AI_BUCKET_COUNT + 4 * i);
        if (count > g_s32(ctx, ai + AI_BIG_SIZE)) {
            g_w32(ctx, ai + AI_BIG_SIZE, (u32)count);
            g_w32(ctx, ai + AI_BIG_BUCKET, i);
        }
    }
    port_frame_leave(ctx, 0x20);
}

/* The common tail of the two Arkz choosers: adds the plan-continuity bonus to the candidate
 * scores (a 5-int array at sp+8 whose [0] and [3] are `s0`/`s3`; slots 1,2,4 stay as the stack
 * left them, exactly like the original) and picks the strategy.
 *   returns 0 when `has_cards` and s0 >= s3 and s0 >= ceiling      (strategy 0)
 *           3 when s3 >= s0 and s3 >= ceiling                       (strategy 3)
 *           5 otherwise. */
static u32 ai_choose_from_scores(CPUState* ctx, u32 ai, u32 cand, u32 sp, s32 s0, s32 s3,
                                 s32 ceiling, int has_cards) {
    g_w32(ctx, sp + STK_SCORE_0, (u32)s0);            /* scores[0] */
    g_w32(ctx, sp + STK_SCORE_3, (u32)s3);            /* scores[3] */
    guest_call(ctx, K_AI_ApplyPlanContinuityBonus, ai, cand, sp + STK_SCORES);
    s0 = g_s32(ctx, sp + STK_SCORE_0);
    s3 = g_s32(ctx, sp + STK_SCORE_3);

    if (has_cards && s0 >= s3 && s0 >= ceiling) return 0;
    if (s3 >= s0 && s3 >= ceiling) return 3;
    return 5;
}

/* The original tests "x > 0" as bit 31 of (-x & ~x): true for 1..INT_MAX only. */
static int positive(s32 x) { return x > 0; }

/* PSO3_AI_ScoreArkz_4c_51 (0x8025C914, 104 ins): Arkz chooser for a candidate (r3 = ai,
 * r5 = candidate, r4 unused). Weights: 0x4C/0x4D/0x4E base scores for strategy 0 / 3 / threshold;
 * +0x4F to strategy 0 when the AI has cards (+0x6C > 0) and live tier <= 1; +0x51 to strategy 3
 * when the candidate's card is within 1 grid step of the AI's own card; +0x50 to strategy 3 when
 * the candidate priority (+8) >= 0x3C. Returns 0, 3 or 5 in r3. No host-side effects. */
void port_AI_ScoreArkz_4c_51(CPUState* ctx) {
    u32 ai = ctx->gpr[3], cand = ctx->gpr[5];
    u32 sp = port_frame_enter(ctx, 0x40);

    s32 s0   = ai_weight(ctx, ai, W_NEAR_S0);
    s32 s3   = ai_weight(ctx, ai, W_NEAR_S3);
    s32 ceil = ai_weight(ctx, ai, W_NEAR_CEIL);
    int has_cards = positive(g_s32(ctx, ai + AI_HAND_COUNT));
    if (has_cards && !((s32)((u32)g_s32(ctx, ai + AI_LIVE_TIER) - 1u) > 0))
        s0 += ai_weight(ctx, ai, W_NEAR_HAS_CARDS);

    u32 own = guest_call(ctx, K_AI_Sim_GetCardSlot, g_u32(ctx, ai + AI_SIM),
                         (u32)g_s16(ctx, ai + AI_SEAT), 0);
    u32 other = guest_call(ctx, K_AI_Sim_FindCardSlotById, g_u32(ctx, ai + AI_SIM),
                           (u32)g_s16(ctx, cand + CAND_CARD));
    s32 dist = (s32)guest_call(ctx, K_AI_GridDistance,
                               (u32)g_s8(ctx, own + SLOT_X), (u32)g_s8(ctx, own + SLOT_Y),
                               (u32)g_s8(ctx, other + SLOT_X), (u32)g_s8(ctx, other + SLOT_Y));
    if (dist <= 1) s3 += ai_weight(ctx, ai, W_NEAR_ADJACENT);
    if (g_s32(ctx, cand + CAND_PRIORITY) >= PRIORITY_NEAR) s3 += ai_weight(ctx, ai, W_NEAR_PRIORITY);

    ctx->gpr[3] = ai_choose_from_scores(ctx, ai, cand, sp, s0, s3, ceil, has_cards);
    port_frame_leave(ctx, 0x40);
}

/* PSO3_AI_ChooseStrategyArkz_44_49 (0x8025CAB4, 119 ins): the AREA variant of the Arkz chooser
 * (r3 = ai, r5 = candidate). Weights 0x44/0x45/0x46 base (strategy 0 / 3 / threshold); +0x47 to
 * strategy 0 when the AI has cards and live tier <= 1; +0x49 to strategy 3 when radius 1 around
 * the candidate's card overlaps this team's grid region (ai.sim + 0x18 + (teamzero << 6));
 * +0x48 to strategy 3 when candidate priority (+8) >= 0x50. Returns 0, 3 or 5 in r3. Uses two
 * 64-byte GridRegion locals on the guest stack. No host-side effects. */
void port_AI_ChooseStrategyArkz_44_49(CPUState* ctx) {
    u32 ai = ctx->gpr[3], cand = ctx->gpr[5];
    u32 sp = port_frame_enter(ctx, 0xC0);
    const u32 reg_radius = sp + STK_REG_RADIUS;                 /* GridRegion: radius-1 square */
    const u32 reg_hit    = sp + STK_REG_HIT;                 /* GridRegion: overlap with the team region */

    s32 s0   = ai_weight(ctx, ai, W_AREA_S0);
    s32 s3   = ai_weight(ctx, ai, W_AREA_S3);
    s32 ceil = ai_weight(ctx, ai, W_AREA_CEIL);
    int has_cards = positive(g_s32(ctx, ai + AI_HAND_COUNT));
    if (has_cards && !((s32)((u32)g_s32(ctx, ai + AI_LIVE_TIER) - 1u) > 0))
        s0 += ai_weight(ctx, ai, W_AREA_HAS_CARDS);

    u32 seat = guest_call(ctx, K_CardHandle_GetPlayerIndex_b, (u32)g_s16(ctx, cand + CAND_CARD));
    u32 slot = guest_call(ctx, K_AI_Sim_GetCardSlot, g_u32(ctx, ai + AI_SIM), seat, 0);

    guest_call(ctx, K_GridRegion_Init, reg_radius, 0);
    guest_call(ctx, K_GridRegion_Init, reg_hit, 0);
    guest_call(ctx, K_GridRegion_BuildRadius, reg_radius,
               (u32)g_s8(ctx, slot + SLOT_X), (u32)g_s8(ctx, slot + SLOT_Y), 1);

    u32 team0 = guest_call(ctx, K_AI_Sim_PlayerIsTeamZero, g_u32(ctx, ai + AI_SIM),
                           (u32)g_s16(ctx, ai + AI_SEAT));
    guest_call(ctx, K_GridRegion_Intersect, reg_hit, reg_radius,
               g_u32(ctx, ai + AI_SIM) + SIM_REGIONS + (team0 << REGION_SHIFT));
    s32 overlap = (s32)guest_call(ctx, K_GridRegion_PopCount, reg_hit);

    if (overlap > 0) s3 += ai_weight(ctx, ai, W_AREA_OVERLAP);
    if (g_s32(ctx, cand + CAND_PRIORITY) >= PRIORITY_AREA) s3 += ai_weight(ctx, ai, W_AREA_PRIORITY);

    ctx->gpr[3] = ai_choose_from_scores(ctx, ai, cand, sp, s0, s3, ceil, has_cards);
    port_frame_leave(ctx, 0xC0);
}
