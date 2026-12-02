/* Battle batch 2g: attack ranges, condition flags and battle effects.
 * PAL guest accesses and ordered virtual calls. Replay proof required. */
#include "port.h"
#include "leafops.h"
/* Offsets inside the battle context (BATCTX), action records (ACT), card
 * records (CARDREC), field entries (ENTRY) and other objects used below. */
enum {
    BATCTX_VTABLE = 0x18,        /* virtual-call table: slots below */
    BATCTX_SEAT_LEADER = 0x2C,   /* u32[4]: leader entry per seat */
    BATCTX_ASSIST_LIST = 0x74,   /* assist-effect list object */
    BATCTX_SEAT_TEAM = 0x78,     /* u32[4]: team value per seat */

    VSLOT_RESOLVE_CARD = 0x18,   /* (context, card) -> base card id */
    VSLOT_GET_RECORD = 0x1C,     /* (context, card id) -> card record */

    ACT_DIRECTION = 3,           /* u8: facing of the attack */
    ACT_CARD = 4,                /* s16: acting card handle */
    ACT_COND_IDS_PREV = 0x4E,    /* ACT_COND_IDS - 2: the entry before the list */
    ACT_COND_IDS = 0x50,         /* s16[]: condition card ids, -1 terminated */

    CARDREC_KIND = 0x44,         /* s8: card kind (1 = item) */
    CARDREC_RARITY = 0x93,       /* s8: rarity 1..13 */
    CARDREC_CATEGORY = 0x96,     /* s16: ability category (0x20, 0x21, 0x22, 0x24 ...) */
    CARDREC_RANGE_MODE = 0x8C,   /* s8: range/target mode */
    CARDREC_EFFECTS = 0xC8,      /* effect blocks: type byte first */
    CARDREC_EFFECT_STRIDE = 0x20,

    ENTRY_HP = 2,                /* s16: current HP */
    ENTRY_FLAGS = 4,             /* u32 flags, bit 1 = flag2 */
    ENTRY_POS = 8,               /* u32: board position */

    LIVECOND_STRIDE = 0x10,      /* live-state condition slots (9 of them) */
    LIVECOND_TYPE = 0x70,        /* s8, relative to the live state */
    LIVECOND_INDEX = 0x75,       /* s8 */
    LIVECOND_CARD = 0x76,        /* s16 */

    T110_KIND = 1,               /* Table110 entry fields */
    T110_TEAM = 3,
    T110_DECK = 0x38
};
#define CARD_CATEGORY_22 0x22
#define CARD_CATEGORY_20 0x20
#define CARD_CATEGORY_21 0x21
#define CARD_CATEGORY_24 0x24
/* Constant-pool offsets (GUEST_R2 - x) */
#define POOL_F32_90_0 0x3B44        /* f32 90.0 */
#define POOL_F32_182_044 0x3B48     /* f32 182.04445 (65536 / 360: degrees to angle units) */
#define POOL_F32_1_0 0x3B3C         /* f32 1.0 */
#define POOL_F32_93_5 0x3B40        /* f32 93.5 */
#define POOL_F32_1_32768 0x3A14     /* f32 3.0517578e-05 = 1/32768 */
#define POOL_F32_256_0 0x3A10       /* f32 256.0 */
#define POOL_F32_NEG1_0 0x3748      /* f32 -1.0 */
/* int-to-double conversion trick: high word 0x43300000 + (value ^ 0x80000000) */
#define CVT_HI_WORD 0x43300000
#define CVT_SIGN_FLIP 0x80000000u
#define CVT_BIAS_F64_ECC0 G_CVT_BIAS_F64_ECC0    /* f64 2^52 + 2^31 */
#define CVT_BIAS_F64_EEF8 G_CVT_BIAS_F64_EEF8    /* f64 2^52 + 2^31 */
#define CVT_BIAS_F64_DA0 G_CVT_BIAS_F64_DA0     /* f64 2^52 + 2^31 */
enum { STK_CVT_HI = 8, STK_CVT_LO = 0xC, STK_FCTIW = 0x10, STK_FCTIW_LO = 0x14 };
/* Deck-rule violation bits */
#define DECK_VIOL_TYPE5 0x8000
#define DECK_VIOL_RARITY_2_8_10 0x10000
#define DECK_VIOL_RARITY_3_11 0x20000
#define DECK_VIOL_RARITY_4 0x40000
#define DECK_VIOL_RARITY_12_UP 0x80000
/* Battle statistics block: scrambled flag at +0, key at +1, data from +4 */
enum { BSTATS_KEY = 1, BSTATS_DATA = 4, BSTATS_SAVE_OFFSET = 0x1390 };
#define BSTATS_DATA_SIZE 0x12DC
/* Card-battle stage timing tables (5 frame counts each) */
#define STAGE_FRAMES_TABLE_A G_STAGE_FRAMES_TABLE_A   /* 30 30 45 60 60 */
#define STAGE_FRAMES_TABLE_B G_STAGE_FRAMES_TABLE_B   /* 30 60 60 99 99 */
#define TABLE_804F2520 G_TABLE_804F2520         /* u32[]: zero-initialised table */
#define TEXT_BUFFER_804F2530 G_TEXT_BUFFER_804F2530   /* sprintf target for the detail page */
#define FMT_INT_SLASH_INT G_FMT_INT_SLASH_INT      /* "%d/%d" */
/* Card detail page object */
enum { DETAIL_PANEL = 0x20, DETAIL_FLAGS = 0xF0, PANEL_LAYOUT = 0x1C,
       DETAIL_STK_SLOT = 8, DETAIL_STK_SLOT_CARD = 0xE, DETAIL_STK_SLOT_FLAGS = 0x30 };
/* Post-battle outcome object */
enum { POST_STATE = 0x34, POST_REWARD_INDEX = 0x60, POST_REWARD_KIND = 0x64,
       POST_REWARD_ARG = 0x68, POST_CHILD = 0x8C,
       POST_STATE_REWARDS = 4, POST_STATE_SAVE_AND_FINISH = 7, POST_STATE_PERFORM_EXIT = 8 };
/* Layout element ids on the pre-dice panel */
enum { PREDICE_ELEM_PARTICIPATION = 0x7F, PREDICE_ELEM_PLAYER_NAME = 0x7D };
/* TFileBrowserList (same name as sys/cae_frm.c) */
enum { FILELIST_OWNER = 0x68 };
/* Per-function stack slots */
enum { BR_STK_CARD = 8, BR_STK_RANGE = 0xA, BR_STK_POS = 0xC, BR_STK_DIR = 0xE, BR_STK_MODE = 0x10 };
enum { SGB_STK_SOURCE = 8, SGB_STK_RANGE = 0xA, SGB_STK_MODE = 0xC, SGB_STK_VETO = 0x10 };
enum { UBC_STK_ARG = 8 };
static void set_fpr_single(CPUState* ctx, unsigned reg, f64 value)
{ ctx->fpr[reg] = (f64)(f32)value; ctx->ps1[reg] = ctx->fpr[reg]; }
static f64 read_f64(CPUState* ctx, u32 at)
{ return lf_f64(((u64)g_u32(ctx, at) << 32) | g_u32(ctx, at + 4)); }
static void store_double2g(CPUState* ctx, u32 at, f64 value)
{ u64 bits = lf_f64bits(value); g_w32(ctx, at, (u32)(bits >> 32)); g_w32(ctx, at + 4, (u32)bits); }
static void restore2g(CPUState* ctx, unsigned reg, f64 scalar, f64 paired)
{
    union { f32 f; u32 u; } p = {(f32)paired};
    if (!(p.u & 0x7F800000u) && (p.u & 0x7FFFFFu)) p.u = 0;
    ctx->fpr[reg] = scalar; ctx->ps1[reg] = p.f;
}

/** 802751E4 PSO3_AbilityCtx_LastCondIsType22 (29): inspect final card
 * of sentinel-terminated action list for category22. */
void port_AbilityCtx_LastCondIsType22(CPUState* ctx)
{
    u32 context = ctx->gpr[3], action = ctx->gpr[4], cond_count = 0;
    while (g_s16(ctx, action + ACT_COND_IDS + cond_count * 2) != -1) ++cond_count;
    u32 rec = cond_count ? guest_call(ctx, PSO3_AbilityCtx_GetRecordById, context, (s32)g_s16(ctx, action + ACT_COND_IDS_PREV + cond_count * 2)) : 0;
    ctx->gpr[3] = rec && g_s16(ctx, rec + CARDREC_CATEGORY) == CARD_CATEGORY_22;
}
/* BattleContext fields (named in readability round 3). */
enum {
    BATCTX_MAP_SIZE = 0x6C,   /* -> s16 width, s16 height of the board (0 = unbounded) */
};

/** 80275644 PSO3_Board_BuildRangeMaskForAttack (57): derive range,
 * build mask from source position/direction and optionally apply LOS. */
void port_Board_BuildRangeMaskForAttack(CPUState* ctx)
{
    u32 context = ctx->gpr[3], action = ctx->gpr[4], output = ctx->gpr[5], sp = port_frame_enter(ctx, 0x30);
    /* Look up the acting card's seat and field entry, and its range/mode. */
    u32 seat = guest_call(ctx, PSO3_CardHandle_GetPlayerIndex_80230910, (s32)g_s16(ctx, action + ACT_CARD));
    u32 entry = guest_call(ctx, PSO3_BattleCtx_FindCardEntry, context, (s32)g_s16(ctx, action + ACT_CARD));
    u32 ok = guest_call(ctx, PSO3_Attack_GetRangeAndTargetMode, context, action, sp + BR_STK_RANGE, sp + BR_STK_MODE, sp + BR_STK_CARD);
    /* Any lookup failing means no mask: return 0. */
    if (!ok || (s16)seat == -1 || !entry) { ctx->gpr[3] = 0; port_frame_leave(ctx, 0x30); return; }
    /* Copy the source position and direction to the stack, build the mask, then apply line of sight unless mode 2. */
    g_w32(ctx, sp + BR_STK_POS, g_u32(ctx, entry + ENTRY_POS));
    u32 teamzero = !g_u32(ctx, context + BATCTX_SEAT_TEAM + (u32)(s32)(s16)seat * 4);
    u32 direction = g_u8(ctx, action + ACT_DIRECTION); g_w8(ctx, sp + BR_STK_DIR, direction);
    guest_call(ctx, PSO3_Board_BuildRangeMask_80230D80, output, (s32)g_s16(ctx, sp + BR_STK_RANGE), sp + BR_STK_POS, g_u32(ctx, context + BATCTX_MAP_SIZE), direction);
    if (g_u32(ctx, sp + BR_STK_MODE) != 2) guest_call(ctx, PSO3_Board_ApplyLineOfSight, context, output, sp + BR_STK_POS, teamzero);
    ctx->gpr[3] = 1; port_frame_leave(ctx, 0x30);
}
/** 8027689C PSO3_Card_IsValidTarget (65): live valid record; items
 * require their owner's leader not to have flag2. */
void port_Card_IsValidTarget(CPUState* ctx)
{
    u32 context = ctx->gpr[3], card = ctx->gpr[4]; ctx->gpr[3] = 0;
    if ((s16)card == -1) return;
    u32 entry = guest_call(ctx, PSO3_BattleCtx_FindCardEntry, context, card);
    if (!entry || !guest_call(ctx, PSO3_AbilityCtx_IsEntryLive, context, entry)) { ctx->gpr[3] = 0; return; }
    u32 rec = guest_call(ctx, PSO3_AbilityCtx_GetRecordById, context, (s32)g_s16(ctx, entry));
    if (!rec) { ctx->gpr[3] = 0; return; }
    s32 kind = (s8)g_u8(ctx, rec + CARDREC_KIND);
    if (kind != 1) { ctx->gpr[3] = kind == 0 || kind == 2 || kind == 3; return; }
    s32 seat = (s16)guest_call(ctx, PSO3_CardHandle_GetPlayerIndex_80230910, card);
    u32 owner = seat == -1 ? 0 : g_u32(ctx, context + BATCTX_SEAT_LEADER + (u32)seat * 4);
    ctx->gpr[3] = owner && !(g_u32(ctx, owner + ENTRY_FLAGS) & 2);
}
/** 80276C04 PSO3_AbilityCtx_CondKindIsSpecial (38): default1, special
 * categories20/24/21 yield2; stop at -1 or after original nine queries. */
void port_AbilityCtx_CondKindIsSpecial(CPUState* ctx)
{
    u32 context = ctx->gpr[3], action = ctx->gpr[4];
    for (u32 i = 0; g_s16(ctx, action + ACT_COND_IDS + i * 2) != -1; ++i) {
        if (i > 8) break;
        u32 rec = guest_call(ctx, PSO3_AbilityCtx_GetRecordById, context, (s32)g_s16(ctx, action + ACT_COND_IDS + i * 2));
        if (rec) { s32 type = g_s16(ctx, rec + CARDREC_CATEGORY); if (type == CARD_CATEGORY_20 || type == CARD_CATEGORY_24 || type == CARD_CATEGORY_21) { ctx->gpr[3] = 2; return; } }
    }
    ctx->gpr[3] = 1;
}
static u32 virtual2g(CPUState* ctx, u32 context, u32 slot, u32 value)
{ return guest_call(ctx, g_u32(ctx, g_u32(ctx, context + BATCTX_VTABLE) + slot), context, value); }
/** 80276E34 PSO3_Attack_GetRangeAndTargetMode (122): resolve final
 * action/base range via context virtuals, effect5b and ordered assist overrides. */
void port_Attack_GetRangeAndTargetMode(CPUState* ctx)
{
    u32 context = ctx->gpr[3], action = ctx->gpr[4], out_range = ctx->gpr[5], out_mode = ctx->gpr[6], out_card = ctx->gpr[7], n = 0;
    while (g_s16(ctx, action + ACT_COND_IDS + n * 2) != -1) { if (n > 8) { ctx->gpr[3] = 0; return; } ++n; }
    s32 card = g_s16(ctx, action + (n ? 0x4E + n * 2 : 4));
    u32 range = virtual2g(ctx, context, VSLOT_RESOLVE_CARD, card);
    if ((s16)range == -1) { ctx->gpr[3] = 0; return; }
    u32 rec = virtual2g(ctx, context, VSLOT_GET_RECORD, range);
    u32 seat = guest_call(ctx, PSO3_CardHandle_GetPlayerIndex_80230910, (s32)g_s16(ctx, action + ACT_CARD));
    if ((s16)seat == -1 || !rec) { ctx->gpr[3] = 0; return; }
    s32 mode = (s8)g_u8(ctx, rec + CARDREC_RANGE_MODE); if (out_card) g_w16(ctx, out_card, card);
    if (guest_call(ctx, PSO3_Card_HasEffect5b_SelfOrOwner, context, (s32)g_s16(ctx, action + ACT_CARD))) {
        range = virtual2g(ctx, context, VSLOT_RESOLVE_CARD, (s32)g_s16(ctx, action + ACT_CARD));
        rec = virtual2g(ctx, context, VSLOT_GET_RECORD, range);
        if (rec && mode < 6) mode = (s8)g_u8(ctx, rec + CARDREC_RANGE_MODE);
    }
    s32 count = (s32)guest_call(ctx, PSO3_AssistList_Rebuild_802695A4, g_u32(ctx, context + BATCTX_ASSIST_LIST), seat);
    for (s32 i = 0; i < count; ++i) {
        u32 effect = guest_call(ctx, PSO3_AssistList_GetEffectCodeAt_8026925C, g_u32(ctx, context + BATCTX_ASSIST_LIST), i);
        if (effect == 0x1D) range = 0xFFFFFFFEu;
        else if (effect == 0x2E) range = virtual2g(ctx, context, VSLOT_RESOLVE_CARD, (s32)g_s16(ctx, action + ACT_CARD));
    }
    g_w32(ctx, out_mode, mode); g_w16(ctx, out_range, range); ctx->gpr[3] = 1;
}
/** 802775D8 PSO3_Attack_ScanGroupB (137): validate source, scan action
 * effects backwards then nine live conditions backwards; stop on veto/output. */
void port_Attack_ScanGroupB(CPUState* ctx)
{
    u32 context = ctx->gpr[3], action = ctx->gpr[4], target = ctx->gpr[5], sp = port_frame_enter(ctx, 0x40), result = 0;
    g_w32(ctx, sp + SGB_STK_VETO, 0);
    u32 kind = guest_call(ctx, PSO3_AbilityCtx_CondKindIsSpecial, context, action);
    if (!guest_call(ctx, PSO3_Attack_GetRangeAndTargetMode, context, action, sp + SGB_STK_RANGE, sp + SGB_STK_MODE, sp + SGB_STK_SOURCE)) goto done;
    s32 source = g_s16(ctx, sp + SGB_STK_SOURCE);
    if (source != -1 && source != g_s16(ctx, action + ACT_CARD) &&
        !guest_call(ctx, PSO3_StatusSlot_EvalConditionByHandles_802788F0, context, source, (s32)g_s16(ctx, action + ACT_CARD), target, 0xFFFFFFFFu, 0xFFFFFFFFu)) goto done;
    /* Find the last condition (max 8), then scan the action's condition effects backwards. */
    s32 last = -1;
    for (s32 i = 0; i < 8 && g_s16(ctx, action + ACT_COND_IDS + i * 2) != -1; ++i) last = i;
    for (s32 i = last; i >= 0; --i) {
        u32 rec = guest_call(ctx, PSO3_AbilityCtx_GetRecordById, context, (s32)g_s16(ctx, action + ACT_COND_IDS + i * 2)); if (!rec) continue;
        s32 effectlast = -1;
        for (s32 j = 0; j < 3 && g_u8(ctx, rec + CARDREC_EFFECTS + j * CARDREC_EFFECT_STRIDE); ++j) effectlast = j;
        for (s32 j = effectlast; j >= 0; --j) {
            if (guest_call(ctx, PSO3_AttackFlag_ClassifyGroupB, context, target, g_u8(ctx, rec + CARDREC_EFFECTS + j * CARDREC_EFFECT_STRIDE), sp + SGB_STK_VETO,
                           (s32)g_s16(ctx, action + ACT_CARD), (s32)g_s16(ctx, action + ACT_COND_IDS + i * 2), j, kind)) { result = 1; goto done; }
            if (g_u32(ctx, sp + SGB_STK_VETO)) goto done;
        }
    }
    /* No veto or hit yet: scan the card's nine live conditions backwards. */
    u32 live = guest_call(ctx, PSO3_Card_GetLiveState, context, (s32)g_s16(ctx, action + ACT_CARD));
    if (live) for (s32 i = 8; i >= 0; --i) {
        u32 cond = live + i * LIVECOND_STRIDE;
        if (guest_call(ctx, PSO3_AttackFlag_ClassifyGroupB, context, target, (s32)(s8)g_u8(ctx, cond + LIVECOND_TYPE), sp + SGB_STK_VETO,
                       (s32)g_s16(ctx, action + ACT_CARD), (s32)g_s16(ctx, cond + LIVECOND_CARD), (s32)(s8)g_u8(ctx, cond + LIVECOND_INDEX), kind)) { result = 1; goto done; }
        if (g_u32(ctx, sp + SGB_STK_VETO)) goto done;
    }
done:
    ctx->gpr[3] = result; port_frame_leave(ctx, 0x40);
}
/** 80277C88 PSO3_AttackFlag_ClassifyGroupA (101): evaluate condition
 * first; selected flags veto, HP/field-count flags gate the evaluated result. */
void port_AttackFlag_ClassifyGroupA(CPUState* ctx)
{
    u32 context = ctx->gpr[3], seat = ctx->gpr[4], type = ctx->gpr[5], veto = ctx->gpr[6];
    u32 a = ctx->gpr[7], b = ctx->gpr[8], c = ctx->gpr[9], d = ctx->gpr[10];
    /* The owner is the seat's leader entry (0 for no seat). */
    u32 owner = (s16)seat == -1 ? 0 : g_u32(ctx, context + BATCTX_SEAT_LEADER + (u32)(s32)(s16)seat * 4);
    g_w32(ctx, veto, 0); if (!type) { ctx->gpr[3] = 0; return; }
    u32 evaluated = guest_call(ctx, PSO3_StatusSlot_EvalConditionByHandles_802788F0, context, b, a, (s32)g_s16(ctx, owner), c, d);
    /* Type 0xE passes the evaluation straight through. */
    if (type == 0xE) { ctx->gpr[3] = evaluated; return; }
    if (type == 2 || type == 0x20 || type == 0x21 || type == 0x4C || type == 0x4D) {
        g_w32(ctx, veto, 1); ctx->gpr[3] = 0; return;
    }
    /* 0x4A: owner HP at most half of effective HP; 0x4B: at least three live conditions on a kind-0 card. */
    if (type == 0x4A && owner) {
        u32 rec = guest_call(ctx, PSO3_AbilityCtx_GetRecordById, context, (s32)g_s16(ctx, owner));
        if (rec) {
            s32 hp = (s32)guest_call(ctx, PSO3_AbilityCtx_GetEffectiveHP_802780A8, context, (s32)g_s16(ctx, owner));
            if ((s32)g_s16(ctx, owner + ENTRY_HP) * 2 >= hp) { ctx->gpr[3] = evaluated; return; }
        }
    } else if (type == 0x4B && owner) {
        u32 rec = guest_call(ctx, PSO3_AbilityCtx_GetRecordById, context, (s32)g_s16(ctx, owner));
        if (rec && !g_u8(ctx, rec + CARDREC_KIND)) {
            u32 count = 0;
            for (u32 i = 0x70; i < 0xF0; i += 16) if (guest_call(ctx, PSO3_AbilityCtx_IsEntryLive, context, owner + i)) ++count;
            if (count >= 3) { ctx->gpr[3] = evaluated; return; }
        }
    }
    ctx->gpr[3] = 0;
}
/** 802788AC PSO3_Card_IsUsableByChar (17): target mode evaluation with
 * original wildcard arguments and one extra stack argument. */
void port_Card_IsUsableByChar(CPUState* ctx)
{
    u32 context = ctx->gpr[3], card = ctx->gpr[4], character = ctx->gpr[5], sp = port_frame_enter(ctx, 0x10);
    g_w32(ctx, sp + UBC_STK_ARG, 0xFFFFFFFFu);
    guest_call(ctx, PSO3_Ability_EvalTargetMode, context, 0xFFFFFFFFu, card, 0xFFFFFFFFu, character, 0xFFFFFFFFu, 0xFFFFFFFFu, 1);
    port_frame_leave(ctx, 0x10);
}
/** 80278AF0 PSO3_Card_CanEnterOccupied (22): either movement ability. */
void port_Card_CanEnterOccupied(CPUState* ctx)
{
    u32 context = ctx->gpr[3], card = ctx->gpr[4];
    ctx->gpr[3] = guest_call(ctx, PSO3_Card_HasEnterOccupiedAbility, context, card) || guest_call(ctx, PSO3_Card_HasPassThroughEffect_80278B78, context, card);
}
/** 80278B48 PSO3_Card_HasEnterOccupiedAbility (12): ability27 query. */
void port_Card_HasEnterOccupiedAbility(CPUState* ctx)
{ guest_call(ctx, PSO3_Card_QueryAbility_802789D8, ctx->gpr[3], ctx->gpr[4], 0x27, 0, 0, 0); }
/** 8027E51C PSO3_Card_GetActionCategory (38): map signed record type
 * to action category, absent/unsupported is -1. */
void port_Card_GetActionCategory(CPUState* ctx)
{
    u32 rec = guest_call(ctx, PSO3_CardTable_GetRecordById_8023D5C8, (s32)(s16)ctx->gpr[3]);
    s32 kind = rec ? (s8)g_u8(ctx, rec + CARDREC_KIND) : -1;
    static const u32 categories[6] = {5,5,1,2,3,4};
    ctx->gpr[3] = kind >= 0 && kind < 6 ? categories[kind] : 0xFFFFFFFFu;
}
/** 80289E28 PSO3_Battle_ValidateDeckWithTable110 (41): count matching
 * type2 table entries whose server-deck validation returns zero. */
void port_Battle_ValidateDeckWithTable110(CPUState* ctx)
{
    u32 team = ctx->gpr[3], kind = ctx->gpr[4], count = 0;
    if (kind) for (u32 i = 0; i < 4; ++i) {
        u32 entry = guest_call(ctx, PSO3_Table110_Get, i);
        if (g_u8(ctx, entry) == 2 && (s32)(s8)g_u8(ctx, entry + T110_KIND) == (s32)kind && (s32)(s8)g_u8(ctx, entry + T110_TEAM) == (s32)team) {
            u32 controller = guest_call(ctx, PSO3_GetBattleController4414_8022B82C, entry);
            if (!guest_call(ctx, PSO3_Battle_ValidateDeckServer, controller, entry + T110_DECK, 0)) ++count;
        }
    }
    ctx->gpr[3] = count;
}
/** 80289F50 PSO3_Battle_ValidateDeckWithTable110_Thunk (14): count>=1. */
void port_Battle_ValidateDeckWithTable110_Thunk(CPUState* ctx)
{ ctx->gpr[3] = (s32)guest_call(ctx, PSO3_Battle_ValidateDeckWithTable110, ctx->gpr[3], 1) >= 1; }
/** 8028A100 PSO3_BattlePrep_CheckStartable (48): collect local/deck
 * validity flags, then team balance unless already in card battle. */
void port_BattlePrep_CheckStartable(CPUState* ctx)
{
    u32 flags = 0;
    if (guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C, ctx->gpr[3])) {
        if (!guest_call(ctx, PSO3_TObjLocalPlayer_GetU16_1C)) flags |= 1;
    } else {
        if (g_u32(ctx, G_STORY_MODE_WORD_EZ) == 2) {
            if (!guest_call(ctx, PSO3_TObjLocalPlayer_GetU16_1C)) flags |= 1;
        } else for (u32 i = 0; i < 4; ++i) {
            if (guest_call(ctx, PSO3_PlayerBattleCtx_GetIfNotInBattle, i) && !guest_call(ctx, PSO3_Battle_ValidateDeckWithTable110_Thunk, i)) {
                flags |= guest_call(ctx, PSO3_GetGlobal7A98) == 1 ? 1 : 2; break;
            }
        }
        flags |= guest_call(ctx, PSO3_BattlePrep_CheckTeamBalance);
    }
    ctx->gpr[3] = flags;
}
/** 8028FDA4 PSO3_Table_GetFieldOrOne (20): positive global forces one. */
void port_Table_GetFieldOrOne(CPUState* ctx)
{
    u32 index = ctx->gpr[3];
    ctx->gpr[3] = (s32)guest_call(ctx, PSO3_Global_Get419c, index) > 0 ? 1 : g_u32(ctx, TABLE_804F2520 + index * 4);
}
/* TCardDetailPage fields (named in readability round 3). */
enum {
    DETAIL_FLIP_TIMER = 0xCC,   /* f32 flip animation timer, drives sin() scale */
    DETAIL_POS_X = 0xD0,   /* f32 resting x of the panel (offset added to the animated x) */
    DETAIL_POS_Y = 0xD4,   /* f32 y of the panel passed to CardObj_SetXY18 */
    DETAIL_SLOT_CARD = 0x3A,   /* u16 card id inside the embedded slot state (+0x34, +6) */
    DETAIL_SLOT_STATE = 0x34,   /* embedded card slot state passed to FillCompact */
    DETAIL_PAGE = 0x2C,   /* s32 current page number */
    DETAIL_LAST_PAGE = 0x30,   /* s32 last page number */
};

/** 802909FC PSO3_TCardDetailPage_Render (91): animate detail scale and
 * horizontal position, fill compact card info and optional right-aligned text. */
void port_TCardDetailPage_Render(CPUState* ctx)
{
    u32 page = ctx->gpr[3], sp = port_frame_enter(ctx, 0x80);
    f64 scalar = ctx->fpr[31], paired = ctx->ps1[31];
    /* Only animate while the panel exists and flag 0x10 is clear: sin(fabs(value) * 90.0 * 182.04 angle units) drives scale and x. */
    if (g_u32(ctx, page + DETAIL_PANEL) && !(g_u32(ctx, page + DETAIL_FLAGS) & 0x10)) {
        set_fpr_single(ctx, 1, g_f32(ctx, page + DETAIL_FLIP_TIMER)); guest_call(ctx, PSO3_fabsf_80013FE8, page);
        set_fpr_single(ctx, 2, g_f32(ctx, GUEST_R2 - POOL_F32_90_0)); set_fpr_single(ctx, 0, g_f32(ctx, GUEST_R2 - POOL_F32_182_044));
        set_fpr_single(ctx, 1, ctx->fpr[2] * ctx->fpr[1]); set_fpr_single(ctx, 0, ctx->fpr[0] * ctx->fpr[1]);
        lf_fctiw(ctx, 0, 0, 1); store_double2g(ctx, sp + 0x58, ctx->fpr[0]);
        guest_call(ctx, PSO3_Nj_Sin_80384780, g_u32(ctx, sp + 0x5C)); ctx->fpr[31] = ctx->fpr[1];
        if (g_u32(ctx, page + DETAIL_FLAGS) & 0x80) {
            set_fpr_single(ctx, 0, g_f32(ctx, GUEST_R2 - POOL_F32_1_0)); set_fpr_single(ctx, 1, ctx->fpr[0] - ctx->fpr[31]);
            set_fpr_single(ctx, 3, g_f32(ctx, GUEST_R2 - POOL_F32_93_5)); set_fpr_single(ctx, 0, g_f32(ctx, page + DETAIL_POS_X));
            set_fpr_single(ctx, 2, g_f32(ctx, page + DETAIL_POS_Y)); lf_fma(ctx, 1, 3, 1, 0, 1, 0, 0);
            guest_call(ctx, PSO3_CardObj_SetXY18_8024F2E0, g_u32(ctx, page + DETAIL_PANEL) + PANEL_LAYOUT);
        }
        ctx->fpr[1] = ctx->fpr[31]; set_fpr_single(ctx, 2, g_f32(ctx, GUEST_R2 - POOL_F32_1_0));
        guest_call(ctx, PSO3_CardObj_SetScale28_8024F2CC, g_u32(ctx, page + DETAIL_PANEL) + PANEL_LAYOUT);
        if (g_u32(ctx, page + DETAIL_FLAGS) & 0x68) {
            guest_call(ctx, PSO3_CardSlotState_Init_801DEAC0, sp + DETAIL_STK_SLOT); g_w16(ctx, sp + DETAIL_STK_SLOT_CARD, g_u16(ctx, page + DETAIL_SLOT_CARD));
            u32 flags = g_u32(ctx, sp + DETAIL_STK_SLOT_FLAGS) | 0x40000000u;
            g_w8(ctx, sp + DETAIL_STK_SLOT, g_u32(ctx, page + 0xD8)); g_w32(ctx, sp + DETAIL_STK_SLOT_FLAGS, flags);
            u32 panel = g_u32(ctx, page + DETAIL_PANEL); guest_call(ctx, PSO3_CardInfoPanel_FillCompact, sp + DETAIL_STK_SLOT, panel ? panel + PANEL_LAYOUT : 0, 0);
        } else {
            u32 panel = g_u32(ctx, page + DETAIL_PANEL);
            guest_call(ctx, PSO3_CardInfoPanel_FillCompact, page + DETAIL_SLOT_STATE, panel ? panel + PANEL_LAYOUT : 0, g_u32(ctx, page + DETAIL_PAGE));
            ctx->cr &= ~0x02000000u;
            guest_call(ctx, SDK_sprintf, TEXT_BUFFER_804F2530, FMT_INT_SLASH_INT, g_u32(ctx, page + DETAIL_PAGE), g_u32(ctx, page + DETAIL_LAST_PAGE));
            panel = g_u32(ctx, page + DETAIL_PANEL); guest_call(ctx, PSO3_LayoutElem_SetTextRightAligned, panel ? panel + PANEL_LAYOUT : 0, 0x5E, TEXT_BUFFER_804F2530);
        }
    }
    restore2g(ctx, 31, scalar, paired); port_frame_leave(ctx, 0x80);
}
/** 8029B098 PSO3_Deck_CheckRuleNoType5 (44): rule0 allows, rule1
 * rejects type5 or invalid cards; unknown rule yields one. */
void port_Deck_CheckRuleNoType5(CPUState* ctx)
{
    s32 rule = (s32)ctx->gpr[3]; u32 cards = ctx->gpr[4], count = ctx->gpr[5];
    if (rule < 0) { u32 defaults = guest_call(ctx, PSO3_RuleMenu_GetDefaultTable, rule); rule = (s8)g_u8(ctx, defaults + 9); }
    if (!rule) { ctx->gpr[3] = 0; return; }
    if (rule != 1) { ctx->gpr[3] = 1; return; }
    for (s32 i = 0; i < (s32)count; ++i) {
        u32 rec = guest_call(ctx, PSO3_CardTable_GetRecordById_8023D5C8, (s32)g_s16(ctx, cards + i * 2));
        if (!rec) { ctx->gpr[3] = 2; return; }
        if (g_u8(ctx, rec + CARDREC_KIND) == 5) { ctx->gpr[3] = DECK_VIOL_TYPE5; return; }
    }
    ctx->gpr[3] = 0;
}
/** 8029B148 PSO3_Deck_CheckRuleRarity (120): aggregate rarity rule
 * violations for cards after the leader, failing invalid IDs/rule values. */
void port_Deck_CheckRuleRarity(CPUState* ctx)
{
    s32 rule = (s32)ctx->gpr[3]; u32 cards = ctx->gpr[4], count = ctx->gpr[5], flags = 0;
    for (s32 i = 1; i < (s32)count; ++i) {
        u32 rec = guest_call(ctx, PSO3_CardTable_GetRecordById_8023D5C8, (s32)g_s16(ctx, cards + i * 2));
        if (!rec) { ctx->gpr[3] = 2; return; }
        if (rule < 0) { u32 defaults = guest_call(ctx, PSO3_RuleMenu_GetDefaultTable, rec); rule = (s8)g_u8(ctx, defaults + 2); }
        s32 rarity = (s8)g_u8(ctx, rec + CARDREC_RARITY);
        if (rule < 0 || rule > 3 || rarity < 1 || rarity > 13) { ctx->gpr[3] = 2; return; }
        if (rarity >= 12) flags |= DECK_VIOL_RARITY_12_UP;
        else if (rule >= 1 && rarity == 4) flags |= DECK_VIOL_RARITY_4;
        else if ((rule == 1 || rule == 2) && (rarity == 3 || rarity == 11)) flags |= DECK_VIOL_RARITY_3_11;
        else if (rule == 1 && (rarity == 2 || (rarity >= 8 && rarity <= 10))) flags |= DECK_VIOL_RARITY_2_8_10;
    }
    ctx->gpr[3] = flags;
}
/** 802A1FB4 PSO3_BattleStats_Unscramble (20): key signed byte, reset
 * scrambled marker after XOR service completes. */
void port_BattleStats_Unscramble(CPUState* ctx)
{
    u32 stats = ctx->gpr[3];
    if (g_u8(ctx, stats) == 1) { guest_call(ctx, PSO3_Xor_Lcg5Mask, stats + BSTATS_DATA, BSTATS_DATA_SIZE, (s32)(s8)g_u8(ctx, stats + BSTATS_KEY)); g_w8(ctx, stats, 0); }
}
/** 802A2004 PSO3_BattleStats_Scramble (37): generate original rounded
 * random byte seed and XOR statistics only when not already scrambled. */
void port_BattleStats_Scramble(CPUState* ctx)
{
    u32 stats = ctx->gpr[3], sp = port_frame_enter(ctx, 0x20);
    if (!g_u8(ctx, stats)) {
        u32 random = guest_call(ctx, SDK_rand, stats);
        g_w32(ctx, sp + STK_CVT_LO, random ^ CVT_SIGN_FLIP); g_w32(ctx, sp + STK_CVT_HI, CVT_HI_WORD);
        ctx->fpr[3] = read_f64(ctx, G_CVT_BIAS_F64_ECC0); set_fpr_single(ctx, 1, g_f32(ctx, GUEST_R2 - POOL_F32_1_32768));
        ctx->fpr[2] = read_f64(ctx, sp + STK_CVT_HI); set_fpr_single(ctx, 0, g_f32(ctx, GUEST_R2 - POOL_F32_256_0));
        set_fpr_single(ctx, 2, ctx->fpr[2] - ctx->fpr[3]); set_fpr_single(ctx, 1, ctx->fpr[1] * ctx->fpr[2]);
        set_fpr_single(ctx, 0, ctx->fpr[0] * ctx->fpr[1]); lf_fctiw(ctx, 0, 0, 1);
        store_double2g(ctx, sp + STK_FCTIW, ctx->fpr[0]); g_w8(ctx, stats + BSTATS_KEY, g_u32(ctx, sp + STK_FCTIW_LO));
        guest_call(ctx, PSO3_Xor_Lcg5Mask, stats + BSTATS_DATA, BSTATS_DATA_SIZE, (s32)(s8)g_u8(ctx, stats + BSTATS_KEY)); g_w8(ctx, stats, 1);
    }
    port_frame_leave(ctx, 0x20);
}
/** 802A2318 PSO3_BattleStats_GetCardCount (24): unwrap statistics,
 * read card count and re-scramble before returning the saved count. */
void port_BattleStats_GetCardCount(CPUState* ctx)
{
    u32 card = ctx->gpr[4], stats = guest_call(ctx, PSO3_GetBattleStats, ctx->gpr[3]);
    if (!stats) { ctx->gpr[3] = 0; return; }
    guest_call(ctx, PSO3_BattleStats_Unscramble, stats); u32 count = guest_call(ctx, PSO3_CardCount_Get, stats, card);
    guest_call(ctx, PSO3_BattleStats_Scramble, stats); ctx->gpr[3] = count;
}
/** 802A25A4 PSO3_GetBattleStats (30): scene selects local or requested
 * player's save data; return nullable statistics block1390. */
void port_GetBattleStats(CPUState* ctx)
{
    u32 player = ctx->gpr[3], data = 0;
    if (guest_call(ctx, PSO3_Battle_IsScene0EAnd440CIs1, player)) {
        if (guest_call(ctx, PSO3_Table80466b38_IsNotMinusOne, player)) data = guest_call(ctx, PSO3_GetCurrentGameData, player);
    } else data = guest_call(ctx, PSO3_GetCurrentGameData, 0);
    ctx->gpr[3] = data ? data + BSTATS_SAVE_OFFSET : 0;
}
/** 802A6850 PSO3_GetCardAnim_GetStageFrames (46): select stage timing
 * table by battle flag and scale by video frame step, truncating as PPC. */
void port_GetCardAnim_GetStageFrames(CPUState* ctx)
{
    s32 stage = (s32)ctx->gpr[3]; u32 sp = port_frame_enter(ctx, 0x20);
    if (stage < 0 || stage >= 5) ctx->gpr[3] = 0;
    else {
        u32 table = g_u8(ctx, G_BATTLE_SPECIAL_MODE) ? STAGE_FRAMES_TABLE_A : STAGE_FRAMES_TABLE_B;
        u32 frames = g_u32(ctx, table + stage * 4); guest_call(ctx, PSO3_Video_GetFrameStep, table);
        g_w32(ctx, sp + STK_CVT_LO, frames ^ CVT_SIGN_FLIP); g_w32(ctx, sp + STK_CVT_HI, CVT_HI_WORD);
        ctx->fpr[2] = read_f64(ctx, CVT_BIAS_F64_EEF8); ctx->fpr[0] = read_f64(ctx, sp + STK_CVT_HI);
        set_fpr_single(ctx, 0, ctx->fpr[0] - ctx->fpr[2]); set_fpr_single(ctx, 0, ctx->fpr[0] * ctx->fpr[1]);
        lf_fctiw(ctx, 0, 0, 1); store_double2g(ctx, sp + STK_FCTIW, ctx->fpr[0]); ctx->gpr[3] = g_u32(ctx, sp + STK_FCTIW_LO);
    }
    port_frame_leave(ctx, 0x20);
}
/** 802A6D48 PSO3_TPostBattleOutcome_State4_ShowPlayerRewards (75):
 * progress through four player rewards, close each child and select next state. */
void port_TPostBattleOutcome_State4_ShowPlayerRewards(CPUState* ctx)
{
    u32 outcome = ctx->gpr[3];
    if (g_u32(ctx, G_STORY_MODE_WORD_EZ) == 2 && guest_call(ctx, PSO3_Scenario_GetCurrentIfBattleMode2Alt3, outcome)) { guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, outcome, POST_STATE_PERFORM_EXIT); return; }
    if (guest_call(ctx, PSO3_TCCMenuSeqBase_IsStateJustChanged, outcome)) {
        u32 index = g_u32(ctx, outcome + POST_REWARD_INDEX);
        if ((s32)index >= 4) { guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, outcome, POST_STATE_SAVE_AND_FINISH); return; }
        u32 kind = g_u32(ctx, outcome + POST_REWARD_KIND + index * 8);
        if (kind != 1 && kind != 2) {
            g_w32(ctx, outcome + POST_REWARD_INDEX, index + 1); guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, outcome, POST_STATE_REWARDS); return;
        }
        u32 child = guest_call(ctx, PSO3_TCCGetCardCtrl_Create, outcome, g_u32(ctx, outcome + POST_REWARD_ARG + index * 8), kind == 1);
        g_w32(ctx, outcome + POST_CHILD, child); g_w32(ctx, outcome + POST_REWARD_INDEX, g_u32(ctx, outcome + POST_REWARD_INDEX) + 1);
    }
    /* Wait for the reward child; close it once it requests, then go back to this state for the next player. */
    u32 child = g_u32(ctx, outcome + POST_CHILD);
    if (!child) { guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, outcome, POST_STATE_SAVE_AND_FINISH); return; }
    if (guest_call(ctx, PSO3_TCCMenuSeqBase_IsCloseRequested, child)) {
        child = g_u32(ctx, outcome + POST_CHILD);
        if (child) { guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, child); g_w32(ctx, outcome + POST_CHILD, 0); }
        guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, outcome, POST_STATE_REWARDS);
    }
}
/** 802A73BC PSO3_TPostBattleOutcome_UpdateStates (49): setup camera
 * and dispatch one of ten ordered outcome states. */
void port_TPostBattleOutcome_UpdateStates(CPUState* ctx)
{
    u32 outcome = ctx->gpr[3]; guest_call(ctx, PSO3_MenuScene_SetCameraAndLight, outcome);
    static const u32 funcs[10] = {PSO3_TPostBattleOutcome_State0_SetupLighting,PSO3_TPostBattleOutcome_State1_TournamentResult,PSO3_TPostBattleOutcome_State2_BattleResult,PSO3_TPostBattleOutcome_State3_BattleResultAlt,PSO3_TPostBattleOutcome_State4_ShowPlayerRewards,PSO3_TPostBattleOutcome_State5_ResolveOutcome,PSO3_TPostBattleOutcome_State6_AskRematch,PSO3_TPostBattleOutcome_State7_SaveAndFinish,PSO3_TPostBattleOutcome_State8_PerformExit,PSO3_TCCMenuSeqBase_RequestClose};
    u32 state = g_u32(ctx, outcome + POST_STATE); if (state < 10) guest_call(ctx, funcs[state], outcome);
}
/** 802A98E8 PSO3_Battle_IsCardBattleAndLocal5BAC (18): both predicates. */
void port_Battle_IsCardBattleAndLocal5BAC(CPUState* ctx)
{ ctx->gpr[3] = guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C, ctx->gpr[3]) && guest_call(ctx, PSO3_Battle_IsLocalIdxEq5BAC); }
/** 802A9930 PSO3_Battle_IsCardBattleRemoteSide (18): battle, remote side. */
void port_Battle_IsCardBattleRemoteSide(CPUState* ctx)
{ ctx->gpr[3] = guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C, ctx->gpr[3]) && !guest_call(ctx, PSO3_Battle_IsLocalIdxEq5BAC); }
/** 802AB144 PSO3_TCAeLayPreDice_FillPlayerPanel (92): fill participation,
 * dice, leader card and player name layout elements in original query order. */
void port_TCAeLayPreDice_FillPlayerPanel(CPUState* ctx)
{
    u32 layout = ctx->gpr[3], player = ctx->gpr[4], a = ctx->gpr[5], b = ctx->gpr[6];
    if (guest_call(ctx, PSO3_Battle_IsPlayerParticipating_801EB3B0, player)) guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, layout, PREDICE_ELEM_PARTICIPATION, 0x92);
    else {
        u32 seat = guest_call(ctx, PSO3_Card_GetSeatIndex_801DD2DC, player);
        guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, layout, PREDICE_ELEM_PARTICIPATION, (u32)(s32)(s16)seat * 2 + 0x8A);
    }
    if ((s32)b > 1) {
        if ((s32)a >= 0) guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, layout, 0x7B, a + 0xD0);
        guest_call(ctx, PSO3_LayoutElem_SetPackedDrawCallback, layout, 0x83, 0xE, b + 0x1B7, 0);
    } else if ((s32)a >= 0) guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, layout, 0x79, a + 0xD0);
    u32 slot = guest_call(ctx, PSO3_BattlePlayer_GetCardSlotRec_801EF5EC, player, 0, 0xFFFFFFFFu);
    if (slot && g_s16(ctx, slot + 6) >= 0) {
        guest_call(ctx, PSO3_LayoutElem_SetPackedDrawCallback, layout, 0x76, 2, (s32)g_s16(ctx, slot + 6), 0);
        u32 rec = guest_call(ctx, PSO3_Battle_GetCardRecordForPlayer_801E97F0, (s32)g_s16(ctx, slot + 6), (s32)(s8)g_u8(ctx, slot));
        if (rec) guest_call(ctx, PSO3_LayoutElem_SetDrawCallback_Thunk5, layout, 0x74, rec + (g_u32(ctx, G_GAME_FONT_SINGLE_BYTE_OK) ? 0xA0 : 4));
    }
    u32 seat = guest_call(ctx, PSO3_Card_GetSeatIndex_801DD2DC, player), name = guest_call(ctx, PSO3_Battle_GetPlayerName_801E9724, (s32)(s16)seat);
    if (name) guest_call(ctx, PSO3_LayoutElem_SetTextWrapped, layout, PREDICE_ELEM_PLAYER_NAME, name);
}
/** 802BAB74 PSO3_TFileBrowserList_IsClosedViaThunk (9): child68 close. */
void port_TFileBrowserList_IsClosedViaThunk(CPUState* ctx) { guest_call(ctx, PSO3_TFileBrowserList_IsClosed, g_u32(ctx, ctx->gpr[3] + FILELIST_OWNER)); }
/** 802BB61C PSO3_CardList_GetEntry88_Thunk3 (36): return entry's signed
 * short pair as floats, preserving bias scratch and output write order. */
void port_CardList_GetEntry88_Thunk3(CPUState* ctx)
{
    u32 obj = ctx->gpr[3], x = ctx->gpr[4], y = ctx->gpr[5], index = ctx->gpr[6], sp = port_frame_enter(ctx, 0x20);
    u32 entry = guest_call(ctx, PSO3_CardList_GetEntry88_Thunk, obj, index);
    if (!entry) {
        set_fpr_single(ctx, 0, g_f32(ctx, GUEST_R2 - POOL_F32_NEG1_0));
        g_w32(ctx, x, lf_f32bits((f32)ctx->fpr[0])); g_w32(ctx, y, lf_f32bits((f32)ctx->fpr[0]));
    } else {
        g_w32(ctx, sp + STK_CVT_HI, CVT_HI_WORD); g_w32(ctx, sp + STK_CVT_LO, (u32)(s32)g_s16(ctx, entry) ^ CVT_SIGN_FLIP);
        ctx->fpr[1] = read_f64(ctx, CVT_BIAS_F64_DA0); ctx->fpr[0] = read_f64(ctx, sp + STK_CVT_HI); g_w32(ctx, sp + STK_FCTIW, CVT_HI_WORD);
        set_fpr_single(ctx, 0, ctx->fpr[0] - ctx->fpr[1]); g_w32(ctx, x, lf_f32bits((f32)ctx->fpr[0]));
        g_w32(ctx, sp + STK_FCTIW_LO, (u32)(s32)g_s16(ctx, entry + 2) ^ CVT_SIGN_FLIP);
        ctx->fpr[0] = read_f64(ctx, sp + STK_FCTIW); set_fpr_single(ctx, 0, ctx->fpr[0] - ctx->fpr[1]); g_w32(ctx, y, lf_f32bits((f32)ctx->fpr[0]));
    }
    port_frame_leave(ctx, 0x20);
}
