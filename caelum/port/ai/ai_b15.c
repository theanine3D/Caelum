/* ai_b15.c - readable ports of the five Arkz-side AI candidate scorers (draft ai_b15).
 *
 *   0x8026FA44  PSO3_AI_ScoreArkz_Target_22_29       target-player scorer, weights 0x22..0x29
 *   0x8026FC7C  PSO3_AI_ScoreArkz_CardStats_15_21    card-stats scorer,    weights 0x15..0x21 (+0x13)
 *   0x8026FF94  PSO3_AI_ScoreArkz_Target_0d_14       target-player scorer, weights 0x0D..0x14
 *   0x802701CC  PSO3_AI_ScoreArkz_SelfState_00_0c    self-state scorer,    weights 0x00..0x0C
 *   0x8027041C  PSO3_AI_ApplyRepeatTargetPenalty_53_5a  anti-repeat scaling of the candidate list
 *
 * They work on the game's own memory (see port.h). "ai" is the AI context object, "battle" is
 * ai[0xC00]. Every scorer returns a sum of weights from the AIPrm weight table at ai+0x2DC
 * (PSO3_AI_GetWeight returns an s16 weight); the sum is returned in r3.
 * Target_22_29 and Target_0d_14 are the same function with different weight ids (checked
 * against both disassemblies); CardStats and SelfState are one-offs.
 */
#include "port.h"

/* ---- game functions called ---- */
static const u32 K_GetWeight          = PSO3_AI_GetWeight; /* (weights table, id) -> s16 weight */
static const u32 K_CountLiveCards     = PSO3_AI_Sim_CountLiveCards; /* (battle) -> number of live cards */
static const u32 K_GetCardSlot        = PSO3_AI_Sim_GetCardSlot; /* (battle, player, index) -> card slot ptr */
static const u32 K_PlayerIsTeamZero   = PSO3_AI_Sim_PlayerIsTeamZero; /* (battle, player) -> 0/1 */
static const u32 K_GetPlayerTeam      = PSO3_AI_Sim_GetPlayerTeam; /* (battle, player) -> team number */
static const u32 K_IsValidPlayerIndex = PSO3_AI_Sim_IsValidPlayerIndex; /* (player) -> bool */
static const u32 K_GetPlayerField28   = PSO3_AI_Sim_GetPlayerField28; /* (battle, player) -> small state number */
static const u32 K_EvalAreaOverlap    = PSO3_AI_Sim_EvalAreaOverlap; /* (battle, x, y, 1, team0) -> overlap class */
static const u32 K_GridDistance       = PSO3_AI_GridDistance; /* (x1, y1, x2, y2) -> distance */
static const u32 K_GridRegion_Init    = PSO3_GridRegion_Init; /* (region, 0) */
static const u32 K_GridRegion_BuildRadius = PSO3_GridRegion_BuildRadius; /* (region, x, y, radius) */
static const u32 K_GridRegion_TestBit = PSO3_GridRegion_TestBit; /* (region, x, y) -> bool */
static const u32 K_CardTable_GetRecordById = PSO3_CardTable_GetRecordById_Thunk_8022C7C0; /* (card id) -> card definition record */
static const u32 K_CardHandle_GetPlayerIndex = PSO3_CardHandle_GetPlayerIndex_b; /* (card handle id) -> owning player */
static const u32 K_Ctx_HasFlag        = PSO3_AI_Ctx_HasFlag; /* (ai, flag) -> bool */

static const u32 K_R2 = G_QOPC_R2; /* r2: float constant pool base */

/* ---- the AI context ---- */
enum {
    AI_PLAYER      = 0x1C,   /* s16 player index the AI plays for */
    AI_PARAM_FLAG  = 0x20,   /* s32: 0 selects weight 0x53, otherwise 0x5A in the repeat penalty */
    AI_OPTION_TIER = 0x50,   /* s32 option-count tier (+1) */
    AI_CAND_LIST   = 0x98,   /* candidate entries of 0x10 bytes */
    AI_CAND_COUNT  = 0x2D8,  /* s32 number of candidate entries */
    AI_WEIGHTS     = 0x2DC,  /* weight table base for PSO3_AI_GetWeight */
    AI_PLAN        = 0x7C0,  /* plan steps of 0xB4 bytes */
    AI_PLAN_COUNT_A = 0xBF8, /* plan step count = A + B */
    AI_PLAN_COUNT_B = 0xBFC,
    AI_BATTLE      = 0xC00   /* the battle/board object */
};
/* ---- a candidate entry ---- */
enum {
    CE_STRIDE = 0x10,
    CE_ID     = 0x00,        /* s16 target id */
    CE_SCORE  = 0x08,        /* s32 score */
    CE_HITS   = 0x0C         /* s32 how many plan steps already target this id */
};
/* ---- a plan step ---- */
enum {
    PS_STRIDE   = 0xB4,
    PS_TARGET   = 0x8A,      /* s16 target id */
    PS_KIND     = 0x8C       /* s32 step kind; 2 = ignored by the penalty */
};
/* ---- a card slot ---- */
enum {
    SL_CARD_ID  = 0x06,      /* s16 card id */
    SL_CARD_HANDLE = 0x08,   /* s16 handle id (owner lookup) */
    SL_X        = 0x19,      /* s8 board column */
    SL_Y        = 0x1A,      /* s8 board row */
    SL_STAT     = 0x1C       /* s8 current stat (hp-like) of the card */
};
/* ---- a card definition record ---- */
enum {
    CR_RATIO_DIV = 0x4B,     /* s8, divisor of the self-state ratio */
    CR_STAT_A    = 0x4F,     /* s8 stat bucketed by weights 0x15..0x19 */
    CR_SIGN_FLAG = 0x53,     /* s8, > 0 selects weight 0x20 else 0x21 */
    CR_KIND_FLAG = 0x8C      /* s8, 1 -> weight 0x1E, 2 -> weight 0x1F */
};

/* ---- float constant pool entries, as distances below r2 (K_R2 - x) ---- */
enum {
    POOL_RATIO_20 = 0x3CF0,  /* f32 0.2: self-state ratio bucket 1 limit */
    POOL_RATIO_40 = 0x3CEC,  /* f32 0.4: bucket 2 limit */
    POOL_RATIO_60 = 0x3CE8,  /* f32 0.6: bucket 3 limit */
    POOL_RATIO_80 = 0x3CE4,  /* f32 0.8: bucket 4 limit */
    POOL_PERCENT  = 0x3CE0   /* f32 100.0: percent divisor of the repeat penalty */
};

#define W(id) ((s32)(s16)guest_call(ctx, K_GetWeight, ai + AI_WEIGHTS, (id)))
#define BATTLE() g_u32(ctx, ai + AI_BATTLE)
#define S16W(v) ((u32)(s32)(s16)(v))

/* Shared body of the two target scorers (they differ only in weight ids):
 *   live   = first of four weights picked by the number of live cards (1, 2, 3, 4+)
 *   near_id  = weight when the target stands inside the radius-1 region of the acting card
 *   lowstat  = weight when the target's stat is <= 5
 *   beats    = weight when the target's stat is <= the highest team-mate stat
 *   close_id = weight when the target is no farther than the farthest team-mate
 * Returns the score. */
static s32 score_target(CPUState* ctx, u32 ai, u32 target_player,
                        u32 live, u32 near_id, u32 lowstat, u32 beats, u32 close_id) {
    const u32 SIZE = 0x70;
    const u32 sp = port_frame_enter(ctx, SIZE);
    const u32 region = sp + 8;
    s32 score = 0;

    const s32 n = (s32)guest_call(ctx, K_CountLiveCards, BATTLE()) - 1;
    if (n == 0)      score = W(live);
    else if (n == 1) score = W(live + 1);
    else if (n == 2) score = W(live + 2);
    else if (n >= 3) score = W(live + 3);

    const u32 own = guest_call(ctx, K_GetCardSlot, BATTLE(), S16W(g_s16(ctx, ai + AI_PLAYER)), 0);
    const u32 tgt = guest_call(ctx, K_GetCardSlot, BATTLE(), target_player, 0);

    guest_call(ctx, K_GridRegion_Init, region, 0);
    guest_call(ctx, K_GridRegion_BuildRadius, region,
               (u32)g_s8(ctx, own + SL_X), (u32)g_s8(ctx, own + SL_Y), 1);
    if (guest_call(ctx, K_GridRegion_TestBit, region,
                   (u32)g_s8(ctx, tgt + SL_X), (u32)g_s8(ctx, tgt + SL_Y)) != 0)
        score += W(near_id);
    if (g_s8(ctx, tgt + SL_STAT) <= 5)
        score += W(lowstat);

    /* team-mates of the acting player: highest stat and farthest distance from "own" */
    s32 best_stat = 1000, far_dist = 1000;
    const u32 team0 = guest_call(ctx, K_PlayerIsTeamZero, BATTLE(), S16W(g_s16(ctx, ai + AI_PLAYER)));
    for (s32 p = 0; p < 4; p++) {
        if (team0 != guest_call(ctx, K_GetPlayerTeam, BATTLE(), S16W(p))) continue;
        const u32 mate = guest_call(ctx, K_GetCardSlot, BATTLE(), S16W(p), 0);
        const s32 stat = g_s8(ctx, mate + SL_STAT);
        if (best_stat < stat) best_stat = stat;
        const s32 d = (s32)guest_call(ctx, K_GridDistance,
                                      (u32)g_s8(ctx, own + SL_X), (u32)g_s8(ctx, own + SL_Y),
                                      (u32)g_s8(ctx, mate + SL_X), (u32)g_s8(ctx, mate + SL_Y));
        if (far_dist < d) far_dist = d;
    }
    if (g_s8(ctx, tgt + SL_STAT) <= best_stat)
        score += W(beats);
    const s32 dt = (s32)guest_call(ctx, K_GridDistance,
                                   (u32)g_s8(ctx, own + SL_X), (u32)g_s8(ctx, own + SL_Y),
                                   (u32)g_s8(ctx, tgt + SL_X), (u32)g_s8(ctx, tgt + SL_Y));
    if (dt <= far_dist)
        score += W(close_id);

    port_frame_leave(ctx, SIZE);
    return score;
}

/* ====================================================================================
 * PSO3_AI_ScoreArkz_Target_22_29 (0x8026FA44, 142 instructions).
 *   r3 ai, r4 target player index.  Returns r3 = score.
 * Live-card weight 0x23..0x26; +0x29 when the target stands within radius 1 of the acting
 * card; +0x27 when the target's stat is <= 5; +0x22 when it is <= the highest team stat;
 * +0x28 when it is no farther than the farthest team card.
 * ==================================================================================== */
void port_AI_ScoreArkz_Target_22_29(CPUState* ctx) {
    const u32 ai = ctx->gpr[3];
    ctx->gpr[3] = (u32)score_target(ctx, ai, ctx->gpr[4], 0x23, 0x29, 0x27, 0x22, 0x28);
}

/* ====================================================================================
 * PSO3_AI_ScoreArkz_Target_0d_14 (0x8026FF94, 142 instructions).
 *   r3 ai, r4 target player index.  Returns r3 = score.
 * Same structure as Target_22_29 with live weights 0x0E..0x11, near 0x14, low stat 0x12,
 * beats team 0x0D, close 0x13.
 * ==================================================================================== */
void port_AI_ScoreArkz_Target_0d_14(CPUState* ctx) {
    const u32 ai = ctx->gpr[3];
    ctx->gpr[3] = (u32)score_target(ctx, ai, ctx->gpr[4], 0x0E, 0x14, 0x12, 0x0D, 0x13);
}

/* ====================================================================================
 * PSO3_AI_ScoreArkz_CardStats_15_21 (0x8026FC7C, 198 instructions).
 *   r3 ai, r4 candidate card slot.  Returns r3 = score.
 * Buckets the card record's stat (+0x4F: 0, <=2, <=4, <=6, 7+ -> weights 0x15..0x19), the slot's
 * stat (<=2, <=4, <=6, 7+ -> 0x1A..0x1D), record flag +0x8C (1 -> 0x1E, 2 -> 0x1F) and +0x53
 * (>0 -> 0x20 else 0x21). Then, if the card's owner has a team-mate with state 0, and the
 * owner's slot is the slot nearest to the acting player (first nearest on ties), adds 0x13.
 * ==================================================================================== */
void port_AI_ScoreArkz_CardStats_15_21(CPUState* ctx) {
    const u32 ai = ctx->gpr[3], cand = ctx->gpr[4];

    /* card definition record of the candidate, and the two stats to bucket */
    const u32 rec = guest_call(ctx, K_CardTable_GetRecordById, S16W(g_s16(ctx, cand + SL_CARD_ID)));
    const s32 stat_a = g_s8(ctx, rec + CR_STAT_A);
    const s32 stat_s = g_s8(ctx, cand + SL_STAT);
    s32 score = 0;

    /* record stat bucket: weights 0x15..0x19 */
    if (stat_a == 0)      score = W(0x15);
    else if (stat_a <= 2) score = W(0x16);
    else if (stat_a <= 4) score = W(0x17);
    else if (stat_a <= 6) score = W(0x18);
    else if (stat_a >= 7) score = W(0x19);

    /* slot stat bucket: weights 0x1A..0x1D */
    if (stat_s <= 2)      score += W(0x1A);
    else if (stat_s <= 4) score += W(0x1B);
    else if (stat_s <= 6) score += W(0x1C);
    else if (stat_s >= 7) score += W(0x1D);

    /* record kind flag and sign flag */
    const s32 kflag = g_s8(ctx, rec + CR_KIND_FLAG);
    if (kflag == 1)      score += W(0x1E);
    else if (kflag == 2) score += W(0x1F);

    if (g_s8(ctx, rec + CR_SIGN_FLAG) > 0) score += W(0x20);
    else                                   score += W(0x21);

    /* the owner of the candidate card, and whether it has a team-mate with state 0 */
    const u32 owner = guest_call(ctx, K_CardHandle_GetPlayerIndex, S16W(g_s16(ctx, cand + SL_CARD_HANDLE)));
    const u32 owner_slot = guest_call(ctx, K_GetCardSlot, BATTLE(), owner, 0);
    int has_mate = 0;
    for (s32 p = 0; p < 4; p++) {
        if (p == (s32)(s16)owner) continue;
        if (!guest_call(ctx, K_IsValidPlayerIndex, S16W(p))) continue;
        guest_call(ctx, K_GetCardSlot, BATTLE(), S16W(p), 0);           /* result unused */
        const u32 team_owner = guest_call(ctx, K_GetPlayerTeam, BATTLE(), owner);
        const u32 team_p = guest_call(ctx, K_GetPlayerTeam, BATTLE(), S16W(p));
        if (team_p != team_owner) continue;
        if (guest_call(ctx, K_GetPlayerField28, BATTLE(), S16W(p)) != 0) continue;
        has_mate = 1;
        break;
    }

    if (has_mate) {
        /* the card slot of the acting player's team that is nearest (the first one on ties) */
        const u32 me = guest_call(ctx, K_GetCardSlot, BATTLE(), S16W(g_s16(ctx, ai + AI_PLAYER)), 0);
        const u32 team0 = guest_call(ctx, K_PlayerIsTeamZero, BATTLE(), S16W(g_s16(ctx, ai + AI_PLAYER)));
        u32 nearest = 0;
        s32 nearest_d = 0;
        for (s32 p = 0; p < 4; p++) {
            if (team0 != guest_call(ctx, K_GetPlayerTeam, BATTLE(), S16W(p))) continue;
            const u32 s = guest_call(ctx, K_GetCardSlot, BATTLE(), S16W(p), 0);
            const s32 d = (s32)guest_call(ctx, K_GridDistance,
                                          (u32)g_s8(ctx, me + SL_X), (u32)g_s8(ctx, me + SL_Y),
                                          (u32)g_s8(ctx, s + SL_X), (u32)g_s8(ctx, s + SL_Y));
            if (nearest_d != 0 && nearest_d < d) continue;
            nearest_d = d;
            nearest = s;
        }
        if (owner_slot == nearest) score += W(0x13);
    }
    ctx->gpr[3] = (u32)score;
}

/* ====================================================================================
 * PSO3_AI_ScoreArkz_SelfState_00_0c (0x802701CC, 148 instructions).
 *   r3 ai.  Returns r3 = score.
 * Weight 0..3 by the option-count tier (ai+0x50 - 1; 0, 1, 2, 3+); then the ratio
 * (own slot stat) / (own card record +0x4B) is bucketed against four float constants
 * (<= c0 -> 4, <= c1 -> 5, <= c2 -> 6, <= c3 -> 7, else (also NaN) 8); then the overlap class of
 * the own square (EvalAreaOverlap - 1: 1 -> 0xA, 2 -> 0xB, 3+ -> 0xC); then +9 if ai flag 2.
 * ==================================================================================== */
void port_AI_ScoreArkz_SelfState_00_0c(CPUState* ctx) {
    const u32 ai = ctx->gpr[3];
    const u32 own = guest_call(ctx, K_GetCardSlot, BATTLE(), S16W(g_s16(ctx, ai + AI_PLAYER)), 0);
    const u32 rec = guest_call(ctx, K_CardTable_GetRecordById, S16W(g_s16(ctx, own + SL_CARD_ID)));
    s32 score = 0;

    const s32 tier = g_s32(ctx, ai + AI_OPTION_TIER) - 1;
    if (tier == 0)      score = W(0);
    else if (tier == 1) score = W(1);
    else if (tier == 2) score = W(2);
    else if (tier >= 3) score = W(3);

    /* ratio of current stat to the record's divisor, bucketed against 0.2/0.4/0.6/0.8 */
    const float num = (float)g_s8(ctx, own + SL_STAT);
    const float den = (float)g_s8(ctx, rec + CR_RATIO_DIV);
    const float ratio = num / den;
    if (ratio <= g_f32(ctx, K_R2 - POOL_RATIO_20))      score += W(4);
    else if (ratio <= g_f32(ctx, K_R2 - POOL_RATIO_40)) score += W(5);
    else if (ratio <= g_f32(ctx, K_R2 - POOL_RATIO_60)) score += W(6);
    else if (ratio <= g_f32(ctx, K_R2 - POOL_RATIO_80)) score += W(7);
    else                                          score += W(8);

    const u32 team0 = guest_call(ctx, K_PlayerIsTeamZero, BATTLE(), S16W(g_s16(ctx, ai + AI_PLAYER)));
    const s32 ov = (s32)guest_call(ctx, K_EvalAreaOverlap, BATTLE(),
                                   (u32)g_s8(ctx, own + SL_X), (u32)g_s8(ctx, own + SL_Y), 1, team0) - 1;
    if (ov == 1)      score += W(0x0A);
    else if (ov == 2) score += W(0x0B);
    else if (ov >= 3) score += W(0x0C);

    if (guest_call(ctx, K_Ctx_HasFlag, ai, 2) != 0)
        score += W(9);
    ctx->gpr[3] = (u32)score;
}

/* ====================================================================================
 * PSO3_AI_ApplyRepeatTargetPenalty_53_5a (0x8027041C, 70 instructions).
 *   r3 ai.  No result.
 * For every candidate entry (ai+0x98, 0x10 bytes each, count at ai+0x2D8) and every plan step
 * (ai+0x7C0, 0xB4 bytes each, count ai[0xBF8]+ai[0xBFC]) whose kind (+0x8C) is not 2: when the
 * step's target (s16 +0x8A) equals the candidate's id (s16 +0), the candidate's score (+8) is
 * replaced by trunc(score * ((100 - weight) / const)) and its hit counter (+0xC) incremented.
 * The weight is 0x53 if ai[0x20] == 0, else 0x5A (re-read for every match, as the original).
 * Quirk kept from the original: the plan-step pointer is NOT advanced for a kind-2 step (only the
 * step counter is), so the steps after a kind-2 step are read one slot late.
 * ==================================================================================== */
void port_AI_ApplyRepeatTargetPenalty_53_5a(CPUState* ctx) {
    const u32 ai = ctx->gpr[3];
    const s32 cand_count = g_s32(ctx, ai + AI_CAND_COUNT);
    u32 cand = ai + AI_CAND_LIST;
    for (s32 c = 0; c < cand_count; c++, cand += CE_STRIDE) {
        const s32 steps = (s32)(g_u32(ctx, ai + AI_PLAN_COUNT_A) + g_u32(ctx, ai + AI_PLAN_COUNT_B));
        u32 step = ai + AI_PLAN;
        for (s32 j = 0; j < steps; j++) {
            if (g_s32(ctx, step + PS_KIND) == 2) continue;          /* pointer deliberately not advanced */
            if (g_s16(ctx, cand + CE_ID) == g_s16(ctx, step + PS_TARGET)) {
                const s32 w = (g_s32(ctx, ai + AI_PARAM_FLAG) == 0) ? W(0x53) : W(0x5A);
                const float keep = (float)(100 - w);
                const float ratio = keep / g_f32(ctx, K_R2 - POOL_PERCENT);
                const float scaled = (float)g_s32(ctx, cand + CE_SCORE) * ratio;
                s32 v;
                if (scaled != scaled)              v = (s32)0x80000000;
                else if (scaled >= 2147483648.0f)  v = 0x7FFFFFFF;
                else if (scaled <= -2147483648.0f) v = (s32)0x80000000;
                else                               v = (s32)scaled;
                g_w32(ctx, cand + CE_SCORE, (u32)v);
                g_w32(ctx, cand + CE_HITS, g_u32(ctx, cand + CE_HITS) + 1);
            }
            step += PS_STRIDE;
        }
    }
}
