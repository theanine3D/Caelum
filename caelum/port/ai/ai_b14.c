/* ai_b14.c - readable ports of five PSO Ep.III AI candidate scorers (the Hunter side).
 *
 * Every scorer here takes the planner object `ai` (r3) and returns an int score: a sum of
 * "weights" read from the AI parameter set at ai+0x2DC with PSO3_AI_GetWeight(set, index).
 * (The Arkz mirrors of these functions use the same indices shifted by +3.)
 *
 * Fields used (all names file-local):
 *   ai   +0x1C s16 own player index        +0x2DC weight set        +0xC00 simulation state
 *   card slot (PSO3_AI_Sim_GetCardSlot result; also the candidate-card argument)
 *        +0x06 s16 card id   +0x08 s16 owner handle   +0x19 s8 board x   +0x1A s8 board y
 *        +0x1C s8 hit points
 *   card record (PSO3_CardTable_GetRecordById)
 *        +0x4B s8 max hit points   +0x4F s8 attack power   +0x53 s8 tech power
 *        +0x8C s8 sub-category (1 and 2 are scored)
 */
#include "port.h"

enum {
    AIB14_PLAYER = 0x1C,    /* ai: s16 own player index */
    AIB14_WEIGHTS = 0x2DC,  /* ai: weight set object */
    AIB14_SIM = 0xC00,      /* ai: pointer to the simulation state */

    AIB14_SLOT_CARDID = 0x06, /* slot: s16 card id */
    AIB14_SLOT_OWNER = 0x08,  /* slot: s16 handle used to find the owning player */
    AIB14_SLOT_X = 0x19,      /* slot: s8 board column */
    AIB14_SLOT_Y = 0x1A,      /* slot: s8 board row */
    AIB14_SLOT_HP = 0x1C,     /* slot: s8 current hit points */

    AIB14_REC_MAXHP = 0x4B,   /* card record: s8 max HP */
    AIB14_REC_AP = 0x4F,      /* card record: s8 attack power */
    AIB14_REC_TP = 0x53,      /* card record: s8 tech power */
    AIB14_REC_SUBCAT = 0x8C,  /* card record: s8 sub-category */

    AIB14_PLAYERS = 4,        /* player indices 0..3 */
    AIB14_FAR = 1000,         /* start value of the min/max searches */

    /* stack slots (sp + offset) */
    STK_REGION = 8,           /* the radius bitmap local (GridRegion) */
    STK_CVT_HI_CUR = 8,       /* int->float magic word 0x43300000 for current HP */
    STK_CVT_LO_CUR = 0xC,     /* current HP ^ 0x80000000 */
    STK_CVT_HI_MAX = 0x10,    /* int->float magic word for max HP */
    STK_CVT_LO_MAX = 0x14,    /* max HP ^ 0x80000000 */
};

/* r2 constant pool offsets of the four HP-ratio thresholds */
#define AIB14_HPRATIO_0_2 0x3D00u   /* f32 0.2 */
#define AIB14_HPRATIO_0_4 0x3CFCu   /* f32 0.4 */
#define AIB14_HPRATIO_0_6 0x3CF8u   /* f32 0.6 */
#define AIB14_HPRATIO_0_8 0x3CF4u   /* f32 0.8 */
#define AIB14_CVT_MAGIC 0x43300000u /* high word of the double 2^52 used for int->float */

static const u32 K_GetCardSlot = PSO3_AI_Sim_GetCardSlot;       /* (sim, player, index) -> card slot */
static const u32 K_CountLiveCards = PSO3_AI_Sim_CountLiveCards;    /* (sim, player) -> number of live cards */
static const u32 K_PlayerIsTeamZero = PSO3_AI_Sim_PlayerIsTeamZero;  /* (sim, player) -> bool */
static const u32 K_GetPlayerTeam = PSO3_AI_Sim_GetPlayerTeam;     /* (sim, player) -> team or -1 */
static const u32 K_GetPlayerField28 = PSO3_AI_Sim_GetPlayerField28;  /* (sim, player) -> small state number */
static const u32 K_IsValidPlayerIndex = PSO3_AI_Sim_IsValidPlayerIndex;/* (player s16) -> bool */
static const u32 K_GridDistance = PSO3_AI_GridDistance;      /* (x1, y1, x2, y2) -> distance */
static const u32 K_GridRegion_Init = PSO3_GridRegion_Init;   /* (region, value) */
static const u32 K_GridRegion_BuildRadius = PSO3_GridRegion_BuildRadius; /* (region, x, y, radius) */
static const u32 K_GridRegion_TestBit = PSO3_GridRegion_TestBit;/* (region, x, y) -> bool */
static const u32 K_GetWeight = PSO3_AI_GetWeight;         /* (set, index) -> weight */
static const u32 K_CardTable_Record = PSO3_CardTable_GetRecordById_Thunk_8022C7C0;  /* (card id) -> card record */
static const u32 K_CardHandle_PlayerIndex = PSO3_CardHandle_GetPlayerIndex_b; /* (handle) -> player index */

static s32 aib14_weight(CPUState* ctx, u32 ai, u32 index) {
    return (s32)guest_call(ctx, K_GetWeight, ai + AIB14_WEIGHTS, index);
}

static u32 aib14_slot(CPUState* ctx, u32 ai, u32 player, u32 index) {
    return guest_call(ctx, K_GetCardSlot, g_u32(ctx, ai + AIB14_SIM), player, index);
}

/* board distance between two card slots */
static s32 aib14_dist(CPUState* ctx, u32 a, u32 b) {
    return (s32)guest_call(ctx, K_GridDistance,
                           (u32)g_s8(ctx, a + AIB14_SLOT_X), (u32)g_s8(ctx, a + AIB14_SLOT_Y),
                           (u32)g_s8(ctx, b + AIB14_SLOT_X), (u32)g_s8(ctx, b + AIB14_SLOT_Y));
}

/* Shared body of the two "target player" scorers (Target_1f_26 and 0a_11, which differ only in
 * the weight indices). Scores the player `target` from the own side's view:
 *  - how many cards `target` has alive (1 / 2 / 3 / 4+)               -> w_live + 0..3
 *  - target's summoner inside the own summoner's radius-1 region        -> w_near
 *  - target summoner HP <= 5                                            -> w_low_hp
 *  - target summoner HP <= the HP bound found below                     -> w_hp_bound
 *  - own-to-target distance <= the distance bound found below           -> w_dist_bound
 * The two "bounds" are found by scanning the own team's players; they start at 1000 and are
 * only ever raised by a larger value, so on a sane board they stay 1000 (the original's quirk,
 * kept as is). */
static u32 aib14_target_score(CPUState* ctx, u32 ai, u32 target, u32 w_live, u32 w_near,
                              u32 w_low_hp, u32 w_hp_bound, u32 w_dist_bound) {
    const u32 FRAME = 0x70;
    const u32 sp = port_frame_enter(ctx, FRAME);
    const u32 region = sp + STK_REGION;                      /* the radius bitmap local */
    const u32 sim = g_u32(ctx, ai + AIB14_SIM);
    const u32 own = (u32)g_s16(ctx, ai + AIB14_PLAYER);
    s32 score = 0;

    /* the original loads only r3; r4 still holds `target` for the count call */
    const s32 n = (s32)guest_call(ctx, K_CountLiveCards, sim, target) - 1;
    if (n == 0) score = aib14_weight(ctx, ai, w_live + 0);
    else if (n == 1) score = aib14_weight(ctx, ai, w_live + 1);
    else if (n == 2) score = aib14_weight(ctx, ai, w_live + 2);
    else if (n >= 3) score = aib14_weight(ctx, ai, w_live + 3);

    const u32 mine = aib14_slot(ctx, ai, own, 0);       /* own summoner */
    const u32 theirs = aib14_slot(ctx, ai, target, 0);  /* target's summoner */

    guest_call(ctx, K_GridRegion_Init, region, 0);
    guest_call(ctx, K_GridRegion_BuildRadius, region, (u32)g_s8(ctx, mine + AIB14_SLOT_X),
               (u32)g_s8(ctx, mine + AIB14_SLOT_Y), 1);
    if (guest_call(ctx, K_GridRegion_TestBit, region, (u32)g_s8(ctx, theirs + AIB14_SLOT_X),
                   (u32)g_s8(ctx, theirs + AIB14_SLOT_Y)) != 0)
        score += aib14_weight(ctx, ai, w_near);
    if (g_s8(ctx, theirs + AIB14_SLOT_HP) <= 5)
        score += aib14_weight(ctx, ai, w_low_hp);

    s32 hp_bound = AIB14_FAR, dist_bound = AIB14_FAR;
    const u32 team_zero = guest_call(ctx, K_PlayerIsTeamZero, sim, own);
    for (u32 p = 0; p < AIB14_PLAYERS; p++) {
        if (team_zero != guest_call(ctx, K_GetPlayerTeam, sim, p)) continue;
        const u32 slot = aib14_slot(ctx, ai, p, 0);
        const s32 hp = g_s8(ctx, slot + AIB14_SLOT_HP);
        if (hp_bound < hp) hp_bound = hp;
        const s32 d = aib14_dist(ctx, mine, slot);
        if (dist_bound < d) dist_bound = d;
    }
    if (g_s8(ctx, theirs + AIB14_SLOT_HP) <= hp_bound)
        score += aib14_weight(ctx, ai, w_hp_bound);
    if (aib14_dist(ctx, mine, theirs) <= dist_bound)
        score += aib14_weight(ctx, ai, w_dist_bound);

    port_frame_leave(ctx, FRAME);
    return (u32)score;
}

/* PSO3_AI_ScoreHunter_Target_1f_26 (original 0x8026EDC4, 142 instructions).
 * The Hunters' target scorer. Args: r3 = ai, r4 = target player index. Returns the score.
 * Weights 0x20..0x23 (live cards), 0x26 (adjacent), 0x24 (low HP), 0x1F, 0x25 (bounds). */
void port_AI_ScoreHunter_Target_1f_26(CPUState* ctx) {
    const u32 ai = ctx->gpr[3], target = ctx->gpr[4];
    ctx->gpr[3] = aib14_target_score(ctx, ai, target, 0x20, 0x26, 0x24, 0x1F, 0x25);
}

/* PSO3_AI_ScoreHunter_0a_11 (original 0x8026F314, 142 instructions).
 * The same scorer with weights 0x0B..0x0E (live cards), 0x11 (adjacent), 0x0F (low HP),
 * 0x0A and 0x10 (bounds). Args: r3 = ai, r4 = target player index. Returns the score. */
void port_AI_ScoreHunter_0a_11(CPUState* ctx) {
    const u32 ai = ctx->gpr[3], target = ctx->gpr[4];
    ctx->gpr[3] = aib14_target_score(ctx, ai, target, 0x0B, 0x11, 0x0F, 0x0A, 0x10);
}

/* PSO3_AI_ScoreHunter_12_1e (original 0x8026EFFC, 198 instructions).
 * Per-card priority scorer. Args: r3 = ai, r4 = candidate card slot. Returns the score:
 *  - card record attack power: 0 -> w12, <=2 -> w13, <=4 -> w14, <=6 -> w15, >=7 -> w16
 *  - candidate's HP:           <=2 -> w17, <=4 -> w18, <=6 -> w19, >=7 -> w1A
 *  - record sub-category 1 -> w1B, 2 -> w1C;  tech power > 0 -> w1D else w1E
 *  - + w10 when the candidate's owner has a team-mate (another valid player of the same team
 *    with field28 == 0) and the owner's summoner is the own-team summoner closest to the own
 *    summoner (the first one wins ties). */
void port_AI_ScoreHunter_12_1e(CPUState* ctx) {
    const u32 ai = ctx->gpr[3], card = ctx->gpr[4];
    const u32 sim = g_u32(ctx, ai + AIB14_SIM);
    const u32 rec = guest_call(ctx, K_CardTable_Record, (u32)g_s16(ctx, card + AIB14_SLOT_CARDID));
    const s32 ap = g_s8(ctx, rec + AIB14_REC_AP);
    const s32 hp = g_s8(ctx, card + AIB14_SLOT_HP);
    s32 score = 0;

    if (ap == 0) score = aib14_weight(ctx, ai, 0x12);
    else if (ap <= 2) score = aib14_weight(ctx, ai, 0x13);
    else if (ap <= 4) score = aib14_weight(ctx, ai, 0x14);
    else if (ap <= 6) score = aib14_weight(ctx, ai, 0x15);
    else score = aib14_weight(ctx, ai, 0x16);

    if (hp <= 2) score += aib14_weight(ctx, ai, 0x17);
    else if (hp <= 4) score += aib14_weight(ctx, ai, 0x18);
    else if (hp <= 6) score += aib14_weight(ctx, ai, 0x19);
    else score += aib14_weight(ctx, ai, 0x1A);

    const s32 subcat = g_s8(ctx, rec + AIB14_REC_SUBCAT);
    if (subcat == 1) score += aib14_weight(ctx, ai, 0x1B);
    else if (subcat == 2) score += aib14_weight(ctx, ai, 0x1C);

    if (g_s8(ctx, rec + AIB14_REC_TP) > 0) score += aib14_weight(ctx, ai, 0x1D);
    else score += aib14_weight(ctx, ai, 0x1E);

    /* who owns the candidate card? */
    const u32 owner = guest_call(ctx, K_CardHandle_PlayerIndex,
                                 (u32)g_s16(ctx, card + AIB14_SLOT_OWNER));
    const u32 owner_slot = aib14_slot(ctx, ai, owner, 0);

    /* is there another valid player on the owner's team with field28 == 0 ? */
    bool mate = false;
    for (s32 p = 0; p < AIB14_PLAYERS; p++) {
        if (p == (s32)(int16_t)owner) continue;
        if (guest_call(ctx, K_IsValidPlayerIndex, (u32)p) == 0) continue;
        aib14_slot(ctx, ai, (u32)p, 0);     /* result unused, the call is kept */
        const u32 team_owner = guest_call(ctx, K_GetPlayerTeam, sim, owner);
        if (guest_call(ctx, K_GetPlayerTeam, sim, (u32)p) != team_owner) continue;
        if (guest_call(ctx, K_GetPlayerField28, sim, (u32)p) != 0) continue;
        mate = true;
        break;
    }

    if (mate) {
        const u32 own = (u32)g_s16(ctx, ai + AIB14_PLAYER);
        const u32 mine = aib14_slot(ctx, ai, own, 0);
        const u32 team_zero = guest_call(ctx, K_PlayerIsTeamZero, sim, own);
        u32 closest = 0;
        s32 best = 0;
        for (u32 p = 0; p < AIB14_PLAYERS; p++) {
            if (team_zero != guest_call(ctx, K_GetPlayerTeam, sim, p)) continue;
            const u32 slot = aib14_slot(ctx, ai, p, 0);
            const s32 d = aib14_dist(ctx, mine, slot);
            if (best != 0 && best < d) continue;
            best = d;
            closest = slot;
        }
        if (owner_slot == closest) score += aib14_weight(ctx, ai, 0x10);
    }
    ctx->gpr[3] = (u32)score;
}

/* PSO3_AI_ScoreHunter_SelfState_00_09 (original 0x8026F54C, 116 instructions).
 * Scores the own summoner's situation. Arg: r3 = ai. Returns the score:
 *  - own live-card count (1 / 2 / 3 / 4 / 5+)  -> weight 0..4
 *  - summoner HP / max HP (f32 ratio, tested <= each of four f32 constants of the r2 pool in
 *    turn)                                     -> weight 5 / 6 / 7 / 8, else 9 */
void port_AI_ScoreHunter_SelfState_00_09(CPUState* ctx) {
    const u32 FRAME = 0x30;
    const u32 ai = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    const u32 sim = g_u32(ctx, ai + AIB14_SIM);
    const u32 own = (u32)g_s16(ctx, ai + AIB14_PLAYER);
    const u32 slot = aib14_slot(ctx, ai, own, 0);
    const u32 rec = guest_call(ctx, K_CardTable_Record, (u32)g_s16(ctx, slot + AIB14_SLOT_CARDID));
    s32 score = 0;

    const s32 n = (s32)guest_call(ctx, K_CountLiveCards, sim, own) - 1;
    if (n == 0) score = aib14_weight(ctx, ai, 0);
    else if (n == 1) score = aib14_weight(ctx, ai, 1);
    else if (n == 2) score = aib14_weight(ctx, ai, 2);
    else if (n == 3) score = aib14_weight(ctx, ai, 3);
    else if (n >= 4) score = aib14_weight(ctx, ai, 4);

    /* the int -> float conversions of the two HP bytes go through the frame (magic 0x43300000) */
    const s32 cur_hp = g_s8(ctx, slot + AIB14_SLOT_HP);
    const s32 max_hp = g_s8(ctx, rec + AIB14_REC_MAXHP);
    g_w32(ctx, sp + STK_CVT_HI_CUR, AIB14_CVT_MAGIC);
    g_w32(ctx, sp + STK_CVT_LO_CUR, (u32)cur_hp ^ 0x80000000u);
    g_w32(ctx, sp + STK_CVT_HI_MAX, AIB14_CVT_MAGIC);
    g_w32(ctx, sp + STK_CVT_LO_MAX, (u32)max_hp ^ 0x80000000u);
    const f32 ratio = (f32)cur_hp / (f32)max_hp;   /* NaN when both are 0: every test fails -> 9 */

    /* lower HP ratio = higher weight index: <=0.2 -> 5, <=0.4 -> 6, <=0.6 -> 7, <=0.8 -> 8 */
    if (ratio <= g_f32(ctx, GUEST_R2 - AIB14_HPRATIO_0_2)) score += aib14_weight(ctx, ai, 5);
    else if (ratio <= g_f32(ctx, GUEST_R2 - AIB14_HPRATIO_0_4)) score += aib14_weight(ctx, ai, 6);
    else if (ratio <= g_f32(ctx, GUEST_R2 - AIB14_HPRATIO_0_6)) score += aib14_weight(ctx, ai, 7);
    else if (ratio <= g_f32(ctx, GUEST_R2 - AIB14_HPRATIO_0_8)) score += aib14_weight(ctx, ai, 8);
    else score += aib14_weight(ctx, ai, 9);

    port_frame_leave(ctx, FRAME);
    ctx->gpr[3] = (u32)score;
}

/* PSO3_AI_ScoreArkz_TargetPriority_2a_39 (original 0x8026F71C, 202 instructions).
 * Per-card target-priority scorer (the Hunter twin 0x8026EA9C uses ids 0x27..0x36; this one uses
 * the same ladder shifted by +3). Args: r3 = ai, r4 = candidate card slot. Returns the score:
 *  - card record attack power: <=2 -> 2A, <=4 -> 2B, <=6 -> 2C, <=8 -> 2D, >=9 -> 2E
 *  - candidate HP: <=2 -> 2F, <=4 -> 30, <=6 -> 31, <=8 -> 32;  HP >= 9 additionally -> 33
 *  - candidate square inside the own summoner's radius-1 region -> 39
 *  - record sub-category 1 -> 34, 2 -> 35;  tech power > 0 -> 36 else 37
 *  - candidate no farther from the own summoner than the nearest non-summoner card of the
 *    own-team players whose field28 == 1 -> 38 */
void port_AI_ScoreArkz_TargetPriority_2a_39(CPUState* ctx) {
    const u32 FRAME = 0x70;
    const u32 ai = ctx->gpr[3], card = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, FRAME);
    const u32 region = sp + STK_REGION;
    const u32 sim = g_u32(ctx, ai + AIB14_SIM);
    const u32 rec = guest_call(ctx, K_CardTable_Record, (u32)g_s16(ctx, card + AIB14_SLOT_CARDID));
    const s32 hp = g_s8(ctx, card + AIB14_SLOT_HP);
    const s32 ap = g_s8(ctx, rec + AIB14_REC_AP);
    s32 score = 0;

    if (ap <= 2) score = aib14_weight(ctx, ai, 0x2A);
    else if (ap <= 4) score = aib14_weight(ctx, ai, 0x2B);
    else if (ap <= 6) score = aib14_weight(ctx, ai, 0x2C);
    else if (ap <= 8) score = aib14_weight(ctx, ai, 0x2D);
    else score = aib14_weight(ctx, ai, 0x2E);

    if (hp <= 2) score += aib14_weight(ctx, ai, 0x2F);
    else if (hp <= 4) score += aib14_weight(ctx, ai, 0x30);
    else if (hp <= 6) score += aib14_weight(ctx, ai, 0x31);
    else if (hp <= 8) score += aib14_weight(ctx, ai, 0x32);
    if (hp >= 9) score += aib14_weight(ctx, ai, 0x33);

    const u32 own = (u32)g_s16(ctx, ai + AIB14_PLAYER);
    const u32 mine = aib14_slot(ctx, ai, own, 0);
    guest_call(ctx, K_GridRegion_Init, region, 0);
    guest_call(ctx, K_GridRegion_BuildRadius, region, (u32)g_s8(ctx, mine + AIB14_SLOT_X),
               (u32)g_s8(ctx, mine + AIB14_SLOT_Y), 1);
    if (guest_call(ctx, K_GridRegion_TestBit, region, (u32)g_s8(ctx, card + AIB14_SLOT_X),
                   (u32)g_s8(ctx, card + AIB14_SLOT_Y)) != 0)
        score += aib14_weight(ctx, ai, 0x39);

    const s32 subcat = g_s8(ctx, rec + AIB14_REC_SUBCAT);
    if (subcat == 1) score += aib14_weight(ctx, ai, 0x34);
    else if (subcat == 2) score += aib14_weight(ctx, ai, 0x35);

    if (g_s8(ctx, rec + AIB14_REC_TP) > 0) score += aib14_weight(ctx, ai, 0x36);
    else score += aib14_weight(ctx, ai, 0x37);

    const u32 team_zero = guest_call(ctx, K_PlayerIsTeamZero, sim, own);
    s32 nearest = AIB14_FAR;
    for (u32 p = 0; p < AIB14_PLAYERS; p++) {
        if (team_zero != guest_call(ctx, K_GetPlayerTeam, sim, p)) continue;
        if (guest_call(ctx, K_GetPlayerField28, sim, p) != 1) continue;
        const s32 count = (s32)guest_call(ctx, K_CountLiveCards, sim, p);
        for (s32 i = 1; i < count; i++) {
            const u32 other = aib14_slot(ctx, ai, p, (u32)i);
            const s32 d = aib14_dist(ctx, mine, other);
            if (nearest > d) nearest = d;
        }
    }
    if (aib14_dist(ctx, mine, card) <= nearest) score += aib14_weight(ctx, ai, 0x38);

    port_frame_leave(ctx, FRAME);
    ctx->gpr[3] = (u32)score;
}
