/* Battle batch 2f: movement costs, AI dispatch and ability contexts.
 * PAL guest memory and callback order; requires replay proof before staging. */
#include "port.h"
#include "leafops.h"
static void set_fpr_single(CPUState* ctx, unsigned reg, f64 value)
{ ctx->fpr[reg] = (f64)(f32)value; ctx->ps1[reg] = ctx->fpr[reg]; }
/* ---- names for stack slots and object fields used below ---- */
enum {
    /* PSO3_BuildMoveCostMap stack frame */
    STK_ROUTE = 0x14,         /* route object handed to the pathfinder */
    STK_ROUTE_X = 0x1C,       /* byte: route target column */
    STK_ROUTE_Y = 0x1D,       /* byte: route target row */
    STK_ROUTE_FLAG = 0x1E,    /* byte: route flag, cleared */
    STK_REACH_GRID = 0x54,    /* 16x16 byte grid of reachable cells */
    STK_COST_OUT = 0x10,      /* path cost written by the pathfinder */
    STK_ROW = 8,              /* loop counter: grid row */
    STK_COL = 0xC,            /* loop counter: grid column */
    COSTMAP_UNREACHABLE = 0x7F, /* cost value meaning "cannot reach" */
    GRID_SIZE = 16,           /* movement grid is 16x16 cells */
    GRID_BYTES = 0x100,       /* 16 * 16 */
    /* card slot state record (stride 0x4C) */
    SLOTSTATE_STRIDE = 0x4C,
    SLOTSTATE_CARD_ID = 6,    /* s16, -1 = empty slot */
    SLOTSTATE_INDEX = 1,      /* byte: renumbered slot index */
    /* AI analysis object */
    AIANA_SUBMIT_FLAG = 0x34, /* nonzero: initial analysis refresh pending */
    AIANA_TICK_TIMER = 0x48,  /* countdown between queued-card submissions */
    AI_PLAYER = 0x1C,         /* s16: player index the AI plays for */
    AIANA_QUEUE_COUNT = 0xC14,/* number of queued cards */
    AIANA_QUEUE_CARDS = 0xC06,/* s16 array of queued card handles */
    AIANA_EMPTY_STUB = 0xC08,
    AIANA_SUBMIT_INTERVAL = 20, /* ticks between submissions */
    /* active action record (ActionList_GetActiveField194) */
    ACTREC_PLAYER = 0x4,      /* u32 seat that acts */
    ACTREC_SLOT_ID = 0x8,     /* u32 id byte of the chosen card slot */
    ACT_CARD_ID = 0xC,        /* s16 card handle */
    /* action list object */
    ACTLIST_PROVIDER = 0x38,  /* pointer to the active-list owner */
    /* TCAeLayBattle0 plan arrays */
    LAYBATTLE_PLAN_COUNT = 36,
    LAYBATTLE_COUNT = 0x120,  /* layer count */
    LAYBATTLE_SECOND_ARRAY = 0x90, /* second array of plans, 36 * 4 bytes in */
    /* floating card material object */
    FCM_STATE = 0xCC,         /* animation state, 0 and 8 = not drawn */
    FCM_MODEL = 0xB8,         /* model pointer */
    FCM_MOTION = 0xBC,        /* motion pointer */
    FCM_SCALE = 0xA4,         /* f32 motion frame */
    FCM_POS = 0x90,           /* current position (3 x f32) */
    FCM_TARGET_PTR = 0x9C,    /* pointer to target position */
    FCM_SOURCE_PTR = 0xA0,    /* pointer to source position */
    FLOATCARD_SCALE_X = 0xAC, FLOATCARD_SCALE_Y = 0xB0, FLOATCARD_SCALE_Z = 0xB4,
    MODEL_POS = 0x20,         /* model position (3 x f32) */
    /* battle context */
    BCTX_TEAM_ARRAY = 0x78,   /* s32 team id per player */
    BCTX_PLAYER_ARRAY = 0x1C, /* player state pointer per seat */
    BCTX_ERROR_CODE = 0x90,   /* last illegal-action error */
    BCTX_ASSIST_LIST = 0x74,
    /* action record */
    ACT_SEAT = 0,
    ACT_ATTACKER = 8,
    ACT_ABILITY = 0x50,
    ACT_TARGET = 0x62,
    /* card entry */
    ENTRY_POS_X = 8,
    ENTRY_POS_Y = 9,
    ENTRY_STRIDE = 16,        /* field entry stride */
    ENTRY_FIELD_FIRST = 0x70, /* offset of the first field entry after the leader */
    ENTRY_FIELD_END = 0xF0,   /* end of the eight field entries */
    /* action list / vtable access */
    ACTION_VTABLE = 8,        /* pointer to the action's vtable */
    VTABLE_KIND_FN = 0x14,    /* vtable slot: function returning the action kind */
    ACTLIST_KIND_COUNT = 11,  /* number of virtual action kinds */
    ACTLIST_KIND_OTHER = 8,   /* AI category for unknown / missing actions */
    /* card cursor frame */
    CURSORFRAME_VTABLE = 0x88,/* vtable pointer reset before the base dtor */
    /* AiPlan_EnumerateActionCombos_Thunk stack frame */
    STK_COMBO_ARG6 = 8,       /* copy of stack arg 6 (r9) */
    STK_COMBO_ARG7 = 0xC,     /* copy of stack arg 7 (r10) */
    STK_COMBO_ARG_LAST = 0x10,/* copy of the caller's last stack argument */
    STK_COMBO_STATE = 0x18,   /* local enumeration state object */
    STK_CALLER_ARG = 0x98,    /* caller's stack argument (frame 0x90 + 8) */
    /* card record (from the card table) */
    CARDREC_ATTRS_A = 0x60,   /* up to 8 attribute bytes, zero terminated */
    CARDREC_ATTRS_B = 0x58,   /* second attribute list */
    CARDREC_ATTR_COUNT = 8,
    /* player state record */
    PSTATE_HAND_SLOTS = 0x2C, /* s16 hand slots */
    PSTATE_HAND_COUNT = 6,
    /* ability context / live state */
    LIVE_ATTACH_COUNT = 0x18, /* s8: number of attached cards */
    LIVE_ATTACH_IDS = 8,      /* s16 array of attached card handles */
    ABILITY_ID_5B = 0x5B,     /* ability queried by Card_HasEffect5b */
    ABREC_TYPE = 0x44,        /* byte: record type (2 = creature-owned, 4 = action) */
    ABREC_CLASS = 0x92,       /* s8: ability class */
    ABREC_COST_CATEGORY = 0x96, /* s16: cost category */
    ABREC_EFFECTS = 0xC8,     /* effect array: 3 entries of 0x20 bytes */
    ABREC_EFFECT_STRIDE = 0x20,
    ABREC_EFFECT_COUNT = 3,
    EFFECT_ID_16 = 0x16,      /* effect id searched for */
    BCTX_LEADER_ARRAY = 0x2C, /* leader card handle pointer per seat */
    COSTCAT_1F = 0x1F,
    PLAN_CARD = 4,            /* s16: base card handle, -1 = none */
    STK_POS_COPY = 8,         /* BattleCtx_FindCardEntryAndIsLive: position copy */
};
#define CURSORFRAME_VTABLE_ADDR G_CURSORFRAME_VTABLE_ADDR /* vtable of the TCardCursorFrame base (TCFrameItem) */
#define F64_0_5_ADDR G_F64_0_5_ADDR /* f64 0.5: "vertical residual is small" threshold */
static void restore2f(CPUState* ctx, unsigned reg, f64 scalar, f64 paired)
{
    union { f32 f; u32 u; } p = {(f32)paired};
    if (!(p.u & 0x7F800000u) && (p.u & 0x7FFFFFu)) p.u = 0;
    ctx->fpr[reg] = scalar; ctx->ps1[reg] = p.f;
}

/** 802590B8 PSO3_BuildMoveCostMap (91): fill unreachable costs, enumerate
 * reachable grid cells and query their path cost, then zero the origin. */
void port_BuildMoveCostMap(CPUState* ctx)
{
    /* r3 = cost map, r4 = battle context, r5 = moving card handle */
    u32 map = ctx->gpr[3], context = ctx->gpr[4], card = ctx->gpr[5];
    u32 sp = port_frame_enter(ctx, 0x170);
    guest_call(ctx, PSO3_CostMap_Fill, map, COSTMAP_UNREACHABLE);
    u32 seat = guest_call(ctx, PSO3_CardHandle_GetPlayerIndex_80230910, card);
    if (guest_call(ctx, PSO3_AI_Sim_IsValidPlayerIndex, seat)) {
        guest_call(ctx, SDK_memset, sp + STK_REACH_GRID, 0, GRID_BYTES);
        guest_call(ctx, PSO3_Object_ProcessA, sp + STK_ROUTE); guest_call(ctx, PSO3_Object_InitSentinels, sp + STK_ROUTE);
        guest_call(ctx, PSO3_Pathfind_ReachAndCost, context, seat, card, sp + STK_REACH_GRID, 0, 0);
        g_w32(ctx, sp + STK_ROW, 0);
        while (g_s32(ctx, sp + STK_ROW) < GRID_SIZE) {
            g_w32(ctx, sp + STK_COL, 0);
            while (g_s32(ctx, sp + STK_COL) < GRID_SIZE) {
                u32 x = g_u32(ctx, sp + STK_COL), y = g_u32(ctx, sp + STK_ROW);
                if (g_u8(ctx, sp + STK_REACH_GRID + x * GRID_SIZE + y)) {
                    guest_call(ctx, PSO3_Object_InitSentinels, sp + STK_ROUTE);
                    g_w8(ctx, sp + STK_ROUTE_X, g_u32(ctx, sp + STK_COL));
                    g_w8(ctx, sp + STK_ROUTE_Y, g_u32(ctx, sp + STK_ROW)); g_w8(ctx, sp + STK_ROUTE_FLAG, 0);
                    guest_call(ctx, PSO3_Pathfind_ReachAndCost, context, seat, card, sp + STK_REACH_GRID, sp + STK_ROUTE, sp + STK_COST_OUT);
                    guest_call(ctx, PSO3_CostMap_Set, map, g_u32(ctx, sp + STK_COL), g_u32(ctx, sp + STK_ROW), g_u32(ctx, sp + STK_COST_OUT));
                }
                g_w32(ctx, sp + STK_COL, g_u32(ctx, sp + STK_COL) + 1);
            }
            g_w32(ctx, sp + STK_ROW, g_u32(ctx, sp + STK_ROW) + 1);
        }
        guest_call(ctx, PSO3_AI_Sim_GetCardGridPos, context, card, sp + STK_COL, sp + STK_ROW);
        guest_call(ctx, PSO3_CostMap_Set, map, g_u32(ctx, sp + STK_COL), g_u32(ctx, sp + STK_ROW), 0);
    }
    port_frame_leave(ctx, 0x170);
}
/** 802592A4 PSO3_CostMap_Fill (10): memset 256 bytes with low byte. */
void port_CostMap_Fill(CPUState* ctx)
{ guest_call(ctx, SDK_memset, ctx->gpr[3], ctx->gpr[4] & 255, 256); }
/** 802592CC PSO3_CostMap_Init (15): optional 7f fill, return map. */
void port_CostMap_Init(CPUState* ctx)
{
    u32 obj = ctx->gpr[3]; if (ctx->gpr[4]) guest_call(ctx, PSO3_CostMap_Fill, obj, COSTMAP_UNREACHABLE);
    ctx->gpr[3] = obj;
}
/** 8025A498 PSO3_CardSlotState_CopyAndInit (37): compact live slots
 * within the selected span, clear moved sources and renumber live entries. */
void port_CardSlotState_CopyAndInit(CPUState* ctx)
{
    u32 first = ctx->gpr[5], count = ctx->gpr[6], src = ctx->gpr[4] + first * SLOTSTATE_STRIDE, dest = src, live = 0;
    /* slide live slots down over dead ones (card id -1 = empty) */
    for (s32 i = 0; i < (s32)count; ++i, src += SLOTSTATE_STRIDE) {
        if (g_s16(ctx, src + SLOTSTATE_CARD_ID) == -1) continue;
        if (dest != src) { guest_call(ctx, PSO3_CardSlotState_Copy_801EDB50, dest, src); guest_call(ctx, PSO3_CardSlotState_Init_801DEAC0, src); }
        g_w8(ctx, dest + SLOTSTATE_INDEX, first + live); dest += SLOTSTATE_STRIDE; ++live;
    }
}
/** 8025AD74 PSO3_TCardAI_TickCountdown60_s8 (9): fixed sixty-tick timer
 * (r3 = AI object, passes 60 as the countdown length). */
void port_TCardAI_TickCountdown60_s8(CPUState* ctx) { guest_call(ctx, PSO3_TCardAI_TickCountdown, ctx->gpr[3], 60); }
/* ActionList fields (named in readability round 3). */
enum {
    ACTLIST_PROVIDER_LIST = 0xC,   /* action list of the provider object, passed to ActionList_FindActive */
};

/** 8025AE40 PSO3_ActionList_FindActive_Thunk2 (14): nullable AI action list. */
void port_ActionList_FindActive_Thunk2(CPUState* ctx)
{
    u32 obj = g_u32(ctx, ctx->gpr[3] + ACTLIST_PROVIDER);
    if (obj) guest_call(ctx, PSO3_ActionList_FindActive, g_u32(ctx, obj + ACTLIST_PROVIDER_LIST)); else ctx->gpr[3] = 0;
}
/** 8025AEEC PSO3_ActionList_FindActiveViaThunk2 (41): map virtual action
 * kind to the AI's eight action categories, default eight. */
void port_ActionList_FindActiveViaThunk2(CPUState* ctx)
{
    /* find the active action; none -> category 8 */
    u32 action = guest_call(ctx, PSO3_ActionList_FindActive_Thunk2, ctx->gpr[3]);
    if (!action) { ctx->gpr[3] = ACTLIST_KIND_OTHER; return; }
    /* virtual call: action->vtable->kind(action), then table lookup */
    u32 kind = guest_call(ctx, g_u32(ctx, g_u32(ctx, action + ACTION_VTABLE) + VTABLE_KIND_FN), action);
    static const u32 kinds[ACTLIST_KIND_COUNT] = {8,8,0,1,6,3,2,4,5,8,7};
    ctx->gpr[3] = kind < ACTLIST_KIND_COUNT ? kinds[kind] : ACTLIST_KIND_OTHER;
}
/** 8025C6F0 PSO3_TCardAIAnalysis_ThinkSubmitQueuedCards (58): refresh
 * initial analysis, then every twenty ticks submit one queued card. */
void port_TCardAIAnalysis_ThinkSubmitQueuedCards(CPUState* ctx)
{
    u32 obj = ctx->gpr[3];
    if (g_u32(ctx, obj + AIANA_SUBMIT_FLAG)) {
        guest_call(ctx, PSO3_AI_SnapshotBoard, obj); guest_call(ctx, PSO3_AI_RefreshCounts, obj);
        guest_call(ctx, PSO3_TCardAIAnalysis_AnalyzeField, obj); guest_call(ctx, PSO3_TCardAIAnalysis_EmptyStub, obj + AIANA_EMPTY_STUB);
        g_w32(ctx, obj + AIANA_TICK_TIMER, AIANA_SUBMIT_INTERVAL); ctx->gpr[3] = 0; return;
    }
    s32 timer = g_s32(ctx, obj + AIANA_TICK_TIMER); g_w32(ctx, obj + AIANA_TICK_TIMER, (u32)timer - 1);
    if (timer > 0) { ctx->gpr[3] = 0; return; }
    g_w32(ctx, obj + AIANA_TICK_TIMER, AIANA_SUBMIT_INTERVAL);
    if (g_s32(ctx, obj + AIANA_QUEUE_COUNT) > 0) {
        /* r3 still contains the analysis object when the timer expires. */
        u32 active = guest_call(ctx, PSO3_AI_IsEnabled, obj);
        guest_call(ctx, PSO3_ActionList_GetActiveRecord_801E5F24, active);
        active = guest_call(ctx, PSO3_AI_IsEnabled, obj);
        u32 field = guest_call(ctx, PSO3_ActionList_GetActiveField194_801E5E20, active);
        u32 count = g_u32(ctx, obj + AIANA_QUEUE_COUNT); s32 card = g_s16(ctx, obj + count * 2 + AIANA_QUEUE_CARDS);
        u32 slot = guest_call(ctx, PSO3_Battle_FindCardSlotAnyPlayer, card);
        g_w32(ctx, field + ACTREC_PLAYER, (s32)g_s16(ctx, obj + AI_PLAYER)); g_w16(ctx, field + ACT_CARD_ID, card);
        g_w32(ctx, field + ACTREC_SLOT_ID, (s32)(s8)g_u8(ctx, slot + SLOTSTATE_INDEX));
        g_w32(ctx, obj + AIANA_QUEUE_COUNT, g_u32(ctx, obj + AIANA_QUEUE_COUNT) - 1);
    }
    ctx->gpr[3] = 1;
}
/** 8025FE44 PSO3_TCardAIAnalysis_LogThinkingTime_s11 (8): log thunk
 * (r3 = AI analysis object, forwarded to the thinking-time logger). */
void port_TCardAIAnalysis_LogThinkingTime_s11(CPUState* ctx) { guest_call(ctx, PSO3_AI_LogThinkingTime, ctx->gpr[3]); }
/** 8025FE64 PSO3_TCardAIAnalysis_LogThinkingTime_s10 (8): log thunk
 * (r3 = AI analysis object, forwarded to the thinking-time logger). */
void port_TCardAIAnalysis_LogThinkingTime_s10(CPUState* ctx) { guest_call(ctx, PSO3_AI_LogThinkingTime, ctx->gpr[3]); }
/** 8025FE84 PSO3_TCardAIAnalysis_LogThinkingTime_s9 (8): log thunk
 * (r3 = AI analysis object, forwarded to the thinking-time logger). */
void port_TCardAIAnalysis_LogThinkingTime_s9(CPUState* ctx) { guest_call(ctx, PSO3_AI_LogThinkingTime, ctx->gpr[3]); }
/** 8026417C PSO3_TCAeLayBattle0_ReleaseAll (43): release both ordered
 * arrays of 36 plans and reset counters/vectors to the guest float constant. */
void port_TCAeLayBattle0_ReleaseAll(CPUState* ctx)
{
    u32 obj = ctx->gpr[3]; set_fpr_single(ctx, 0, g_f32(ctx, G_AIPLAN_F32_ZERO /* f32 0.0 */));
    g_w32(ctx, obj + 0x140, lf_f32bits((f32)ctx->fpr[0]));
    g_w32(ctx, obj + 0x13C, lf_f32bits((f32)ctx->fpr[0]));
    for (u32 i = 0; i < LAYBATTLE_PLAN_COUNT; ++i) {
        u32 at = obj + i * 4, plan = g_u32(ctx, at);
        if (plan) { guest_call(ctx, PSO3_AiPlan_ResetAndFree, plan, 1); g_w32(ctx, at, 0); }
        plan = g_u32(ctx, at + LAYBATTLE_SECOND_ARRAY);
        if (plan) { guest_call(ctx, PSO3_AiPlan_ResetAndFree, plan, 1); g_w32(ctx, at + LAYBATTLE_SECOND_ARRAY, 0); }
    }
    set_fpr_single(ctx, 0, g_f32(ctx, G_AIPLAN_F32_ZERO /* f32 0.0 */)); g_w32(ctx, obj + LAYBATTLE_COUNT, 0);
    static const u32 offsets[] = {0x130,0x124,0x134,0x128,0x138,0x12C};
    for (u32 i = 0; i < 6; ++i) g_w32(ctx, obj + offsets[i], lf_f32bits((f32)ctx->fpr[0]));
}
/** 802679D4 PSO3_BattleHud_SetSlotIconFromCard (21): obtain/create icon
 * then assign kind4 layout only if the icon exists. */
void port_BattleHud_SetSlotIconFromCard(CPUState* ctx)
{
    /* r3 = HUD frame, r4/r5 = layout arguments passed through, r6 = card */
    u32 layout_a = ctx->gpr[4], layout_b = ctx->gpr[5], card = ctx->gpr[6];
    /* fetch the slot owner object, then its icon for this card */
    u32 obj = guest_call(ctx, PSO3_TCFrameItem_Get_20_80201DA0, ctx->gpr[3]);
    u32 icon = guest_call(ctx, PSO3_BattleHud_GetOrCreateSlotIcon, obj, card);
    /* only assign the layout when an icon exists */
    if (icon) guest_call(ctx, PSO3_LayoutElem_SetKind4, layout_a, layout_b, icon, 0);
}
/** 802690FC PSO3_TCardCursorFrame_Dtor (22): frame base destroy/free. */
void port_TCardCursorFrame_Dtor(CPUState* ctx)
{
    /* r3 = frame (may be null), r4 = delete flag: >0 also frees the memory */
    u32 obj = ctx->gpr[3], flag = ctx->gpr[4];
    if (obj) {
        /* reset the vtable to the base class, run the base destructor */
        g_w32(ctx, obj + CURSORFRAME_VTABLE, CURSORFRAME_VTABLE_ADDR); guest_call(ctx, PSO3_TCFrameItem_Dtor, obj, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_SysFree_8002C634, obj);
    }
    ctx->gpr[3] = obj;
}
/** 802698A8 PSO3_AiPlan_EnumerateActionCombos_Thunk (35): create local
 * enumeration state and forward eight register plus three stack arguments. */
void port_AiPlan_EnumerateActionCombos_Thunk(CPUState* ctx)
{
    /* capture r3..r10, read the caller's stack argument */
    u32 a[8]; for (u32 i = 0; i < 8; ++i) a[i] = ctx->gpr[3 + i];
    u32 sp = port_frame_enter(ctx, 0x90), last = g_u32(ctx, sp + STK_CALLER_ARG);
    /* init the local state; a[7] is an output word that starts at zero */
    guest_call(ctx, PSO3_Object_InitFields18, sp + STK_COMBO_STATE); g_w32(ctx, a[7], 0);
    /* spill the extra arguments to the stack for the callee */
    g_w32(ctx, sp + STK_COMBO_ARG6, a[6]); g_w32(ctx, sp + STK_COMBO_ARG7, a[7]); g_w32(ctx, sp + STK_COMBO_ARG_LAST, last);
    guest_call(ctx, PSO3_AiPlan_EnumerateActionCombos, a[0], a[1], a[2], a[3], a[4], a[5], 0, sp + STK_COMBO_STATE);
    ctx->gpr[3] = 1; port_frame_leave(ctx, 0x90);
}
static u32 attr_mask2f(CPUState* ctx, u32 record, u32 offset)
{
    u32 mask = 0;
    for (u32 i = 0; i < CARDREC_ATTR_COUNT; ++i) {
        s32 attr = (s8)g_u8(ctx, record + offset + i); if (!attr) break;
        u32 shift = (u32)attr & 63; if (shift < 32) mask |= 1u << shift;
    }
    return mask;
}
/** 80269D38 PSO3_CardTable_GetRecordById_Thunk2 (47): stop each attribute
 * list at its first zero and return whether their PPC shift masks overlap. */
void port_CardTable_GetRecordById_Thunk2(CPUState* ctx)
{
    /* r3/r4 = two card slot states (card id at +6); look up each card's record */
    u32 b = ctx->gpr[4], rec = guest_call(ctx, PSO3_CardTable_GetRecordById_Thunk_8022C7C0, (s32)g_s16(ctx, ctx->gpr[3] + SLOTSTATE_CARD_ID));
    /* mask of the first card's list A, then overlap with the second card's list B */
    u32 mask = attr_mask2f(ctx, rec, CARDREC_ATTRS_A);
    rec = guest_call(ctx, PSO3_CardTable_GetRecordById_Thunk_8022C7C0, (s32)g_s16(ctx, b + SLOTSTATE_CARD_ID));
    ctx->gpr[3] = !!(mask & attr_mask2f(ctx, rec, CARDREC_ATTRS_B));
}
/* PlanStep fields (named in readability round 3). */
enum {
    STEP_COST = 0x84,   /* u32 move cost of the plan step */
    STEP_OWNER16 = 0x88,   /* u16 owner */
    STEP_TARGET_ID = 0x8A,   /* u16 target id, 0xFFFF = none */
    STEP_KIND = 0x8C,   /* u32 step kind */
    STEP_LABEL = 0x94,   /* char[] label, first byte cleared */
};

/** 8026D430 PSO3_TCardRuler_PhaseTimerReset_Thunk (24): initialise timer
 * record with six and defaults, retaining base-reset callback ordering. */
void port_TCardRuler_PhaseTimerReset_Thunk(CPUState* ctx)
{
    u32 obj = ctx->gpr[3]; g_w32(ctx, obj, 6); guest_call(ctx, PSO3_TCardRuler_PhaseTimerReset, obj + 4);
    g_w32(ctx, obj + STEP_COST, 0); g_w16(ctx, obj + STEP_OWNER16, 4); g_w16(ctx, obj + STEP_TARGET_ID, 0xFFFF);
    g_w32(ctx, obj + STEP_KIND, 5); g_w32(ctx, obj + 0x90, 0); g_w8(ctx, obj + STEP_LABEL, 0);
    ctx->gpr[3] = 0xFFFFFFFFu;
}
/* TObj fields (named in readability round 3). */
enum {
    OBJ_POSITION = 0x38,   /* vec3 object position */
    OBJ_ANGLE_Y = 0x60,   /* s32 yaw (Ninja angle units) */
    OBJ_SCALE = 0x68,   /* vec3 object scale */
};

/** 80270ABC PSO3_TObj_FloatingCardMaterial_Render (63): temporarily
 * replace model position, draw transformed motion, restore model/FPR state. */
void port_TObj_FloatingCardMaterial_Render(CPUState* ctx)
{
    u32 obj = ctx->gpr[3], state = g_u32(ctx, obj + FCM_STATE);
    f64 scalar[3], paired[3];
    for (u32 i = 0; i < 3; ++i) { scalar[i] = ctx->fpr[29 + i]; paired[i] = ctx->ps1[29 + i]; }
    if (state && state != 8) {
        u32 model = g_u32(ctx, obj + FCM_MODEL);
        set_fpr_single(ctx, 0, g_f32(ctx, obj + FLOATCARD_SCALE_X));
        set_fpr_single(ctx, 31, g_f32(ctx, model + MODEL_POS)); set_fpr_single(ctx, 30, g_f32(ctx, model + MODEL_POS + 4));
        set_fpr_single(ctx, 29, g_f32(ctx, model + MODEL_POS + 8));
        g_w32(ctx, model + MODEL_POS, lf_f32bits((f32)ctx->fpr[0]));
        set_fpr_single(ctx, 0, g_f32(ctx, obj + FLOATCARD_SCALE_Y));
        g_w32(ctx, g_u32(ctx, obj + FCM_MODEL) + MODEL_POS + 4, lf_f32bits((f32)ctx->fpr[0]));
        set_fpr_single(ctx, 0, g_f32(ctx, obj + FLOATCARD_SCALE_Z));
        g_w32(ctx, g_u32(ctx, obj + FCM_MODEL) + MODEL_POS + 8, lf_f32bits((f32)ctx->fpr[0]));
        guest_call(ctx, PSO3_Nj_SetTexList_80388E20, g_u32(ctx, G_CARD_CITY_TEXLIST)); guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
        guest_call(ctx, PSO3_Nj_Translate_80388288, obj + OBJ_POSITION); guest_call(ctx, PSO3_Nj_Translate_80388288, obj + FCM_POS);
        guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, g_u32(ctx, obj + OBJ_ANGLE_Y)); guest_call(ctx, PSO3_Nj_ScaleV_80388228, obj + OBJ_SCALE);
        set_fpr_single(ctx, 1, g_f32(ctx, obj + FCM_SCALE));
        guest_call(ctx, PSO3_Nj_DrawMotion_8038AFF0, g_u32(ctx, obj + FCM_MODEL), g_u32(ctx, obj + FCM_MOTION));
        guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
        g_w32(ctx, g_u32(ctx, obj + FCM_MODEL) + MODEL_POS, lf_f32bits((f32)ctx->fpr[31]));
        g_w32(ctx, g_u32(ctx, obj + FCM_MODEL) + MODEL_POS + 4, lf_f32bits((f32)ctx->fpr[30]));
        g_w32(ctx, g_u32(ctx, obj + FCM_MODEL) + MODEL_POS + 8, lf_f32bits((f32)ctx->fpr[29]));
    }
    for (u32 i = 0; i < 3; ++i) restore2f(ctx, 29 + i, scalar[i], paired[i]);
}
/** 80270BB8 PSO3_TObj_FloatingCardMaterial_StepTowardTarget (44): add
 * scaled target delta to position; return whether vertical residual is small. */
void port_TObj_FloatingCardMaterial_StepTowardTarget(CPUState* ctx)
{
    u32 obj = ctx->gpr[3];
    for (u32 i = 0; i < 12; i += 4) {
        u32 a = g_u32(ctx, obj + FCM_TARGET_PTR), b = g_u32(ctx, obj + FCM_SOURCE_PTR);
        set_fpr_single(ctx, 1, g_f32(ctx, a + i)); set_fpr_single(ctx, 0, g_f32(ctx, b + i));
        set_fpr_single(ctx, 2, g_f32(ctx, G_FLOATINGCARD_STEP_SCALE)); set_fpr_single(ctx, 1, ctx->fpr[1] - ctx->fpr[0]);
        set_fpr_single(ctx, 0, g_f32(ctx, obj + FCM_POS + i)); lf_fma(ctx, 0, 2, 1, 0, 1, 0, 0);
        g_w32(ctx, obj + FCM_POS + i, lf_f32bits((f32)ctx->fpr[0]));
    }
    set_fpr_single(ctx, 0, g_f32(ctx, obj + FCM_POS + 4)); set_fpr_single(ctx, 1, g_f32(ctx, g_u32(ctx, obj + FCM_TARGET_PTR) + 4));
    set_fpr_single(ctx, 1, ctx->fpr[1] - ctx->fpr[0]); guest_call(ctx, PSO3_fabs, obj);
    ctx->fpr[0] = lf_f64(((u64)g_u32(ctx, F64_0_5_ADDR) << 32) | g_u32(ctx, F64_0_5_ADDR + 4));
    lf_fcmp(ctx, 0, ctx->fpr[1], ctx->fpr[0]); ctx->gpr[3] = ctx->cr >> 31;
}
/** 80272CE0 PSO3_CardHandle_GetPlayerState1C (39): -1 handle succeeds;
 * otherwise check six hand slots of its owner's state record. */
void port_CardHandle_GetPlayerState1C(CPUState* ctx)
{
    u32 context = ctx->gpr[3], card = ctx->gpr[4];
    /* no card (-1) counts as found */
    if ((s16)card == -1) { ctx->gpr[3] = 1; return; }
    /* owner's seat, then its player state record */
    u32 seat = guest_call(ctx, PSO3_CardHandle_GetPlayerIndex_80230910, card), state = guest_call(ctx, PSO3_Battle_GetPlayerState1C_802730CC, context, seat);
    ctx->gpr[3] = 0; if (!state) return;
    /* look for the card in the six hand slots */
    for (u32 i = 0; i < PSTATE_HAND_COUNT; ++i) if (g_s16(ctx, state + PSTATE_HAND_SLOTS + i * 2) == (s16)card) { ctx->gpr[3] = 1; return; }
}
/** 80272E20 PSO3_Card_EnumerateInRange (50): test leader then eight
 * field entries, collecting handles in caller output without a terminator. */
void port_Card_EnumerateInRange(CPUState* ctx)
{
    u32 context = ctx->gpr[3], output = ctx->gpr[4], a = ctx->gpr[5], b = ctx->gpr[6], entries = ctx->gpr[7], count = 0;
    /* r3 = context, r4 = output array, r5/r6 = range, r7 = leader entry */
    u32 special = guest_call(ctx, PSO3_Card_CheckId29f, context, (s32)g_s16(ctx, entries));
    if (guest_call(ctx, PSO3_Board_CheckEntryRange, a, b, entries, special)) { g_w16(ctx, output, g_u16(ctx, entries)); count = 1; }
    /* then the eight field entries */
    for (u32 i = ENTRY_FIELD_FIRST; i < ENTRY_FIELD_END; i += ENTRY_STRIDE) {
        u32 entry = entries + i;
        special = guest_call(ctx, PSO3_Card_CheckId29f, context, (s32)g_s16(ctx, entry));
        if (guest_call(ctx, PSO3_Board_CheckEntryRange, a, b, entry, special)) { g_w16(ctx, output + count * 2, g_u16(ctx, entry)); ++count; }
    }
    ctx->gpr[3] = count;
}
/** 80272FD8 PSO3_AbilityCtx_GetCardLiveState (50): test shared abilities
 * against the leader when no attachments, otherwise each live attachment. */
void port_AbilityCtx_GetCardLiveState(CPUState* ctx)
{
    u32 context = ctx->gpr[3], action = ctx->gpr[4];
    /* record of the ability card, live state of the target card */
    u32 rec = guest_call(ctx, PSO3_AbilityCtx_GetRecordById, context, (s32)g_s16(ctx, action + ACT_ABILITY));
    u32 live = guest_call(ctx, PSO3_Card_GetLiveState, context, (s32)g_s16(ctx, action + ACT_TARGET));
    /* no attachments: test the target itself */
    if ((s8)g_u8(ctx, live + LIVE_ATTACH_COUNT) <= 0) {
        u32 other = guest_call(ctx, PSO3_AbilityCtx_GetRecordById, context, (s32)g_s16(ctx, action + ACT_TARGET));
        if (guest_call(ctx, PSO3_Card_HasAnySharedAbility, other, rec)) { ctx->gpr[3] = 1; return; }
    }
    /* otherwise test each attached card */
    for (s32 i = 0; i < (s8)g_u8(ctx, live + LIVE_ATTACH_COUNT); ++i) {
        u32 other = guest_call(ctx, PSO3_AbilityCtx_GetRecordById, context, (s32)g_s16(ctx, live + LIVE_ATTACH_IDS + i * 2));
        if (guest_call(ctx, PSO3_Card_HasAnySharedAbility, other, rec)) { ctx->gpr[3] = 1; return; }
    }
    ctx->gpr[3] = 0;
}
/** 80273440 PSO3_Card_HasEffect5b_SelfOrOwner (51): query self, then
 * type2 record's owner leader; -1 owner or absent leader fails. */
void port_Card_HasEffect5b_SelfOrOwner(CPUState* ctx)
{
    u32 context = ctx->gpr[3], card = ctx->gpr[4];
    /* the card itself has the effect */
    if (guest_call(ctx, PSO3_Card_QueryAbility_802789D8, context, card, ABILITY_ID_5B, 0, 0, 0)) { ctx->gpr[3] = 1; return; }
    /* only type-2 records fall back to their owner's leader */
    u32 rec = guest_call(ctx, PSO3_AbilityCtx_GetRecordById, context, card);
    if (!rec || g_u8(ctx, rec + ABREC_TYPE) != 2) { ctx->gpr[3] = 0; return; }
    s32 seat = (s16)guest_call(ctx, PSO3_CardHandle_GetPlayerIndex_80230910, card);
    u32 owner = seat == -1 ? 0 : g_u32(ctx, context + (u32)seat * 4 + BCTX_LEADER_ARRAY);
    if (!owner) { ctx->gpr[3] = 0; return; }
    /* query the owner's leader */
    ctx->gpr[3] = !!guest_call(ctx, PSO3_Card_QueryAbility_802789D8, context, (s32)g_s16(ctx, owner), ABILITY_ID_5B, 0, 0, 0);
}
/** 802735A0 PSO3_Player_GetBestTeammateATKPoints (43): max teammate
 * cap, retaining the second query when a new maximum is found. */
void port_Player_GetBestTeammateATKPoints(CPUState* ctx)
{
    u32 context = ctx->gpr[3]; s32 seat = (s16)ctx->gpr[4], best = 0;
    if (seat == -1) { ctx->gpr[3] = 0xFFFFFFFFu; return; }
    for (u32 i = 0; i < 4; ++i) {
        s32 team = g_s32(ctx, context + BCTX_TEAM_ARRAY + i * 4);
        if (team != -1 && team == g_s32(ctx, context + BCTX_TEAM_ARRAY + (u32)seat * 4) && i != (u32)seat)
            if ((s32)guest_call(ctx, PSO3_Battle_GetPlayerMoveCap, context, i) > best)
                best = (s32)guest_call(ctx, PSO3_Battle_GetPlayerMoveCap, context, i);
    }
    ctx->gpr[3] = best;
}
/** 802736A4 PSO3_BattleCtx_FindCardEntryAndIsLive (27): copy entry's
 * four-byte position through original helper only when entry is live. */
void port_BattleCtx_FindCardEntryAndIsLive(CPUState* ctx)
{
    u32 context = ctx->gpr[3], id = ctx->gpr[4], out = ctx->gpr[5], sp = port_frame_enter(ctx, 0x20);
    /* find the card's entry; only a live entry gets its position copied out */
    u32 entry = guest_call(ctx, PSO3_BattleCtx_FindCardEntry, context, id, out), ok = 0;
    if (entry && guest_call(ctx, PSO3_AbilityCtx_IsEntryLive, context, entry)) {
        g_w32(ctx, sp + STK_POS_COPY, g_u32(ctx, entry + ENTRY_POS_X)); guest_call(ctx, PSO3_Copy4Bytes_8022F170, out, sp + STK_POS_COPY); ok = 1;
    }
    ctx->gpr[3] = ok; port_frame_leave(ctx, 0x20);
}
static void illegal2f(CPUState* ctx, u32 context, s32 error)
{ g_w32(ctx, context + BCTX_ERROR_CODE, error); ctx->gpr[3] = 0; }
/** 80273ADC PSO3_Action_CheckLegal (131): ordered action validation;
 * set the original error code at the first failure, preserve it on success. */
void port_Action_CheckLegal(CPUState* ctx)
{
    u32 context = ctx->gpr[3], action = ctx->gpr[4];
    if (g_s16(ctx, action + ACT_TARGET) == -1 || g_s16(ctx, action + ACT_ATTACKER) == -1 || g_s16(ctx, action + ACT_ABILITY) == -1 || g_s16(ctx, action) == -1)
        { illegal2f(ctx, context, -101); return; }
    u32 player = g_u32(ctx, context + (u32)(s32)g_s16(ctx, action) * 4 + BCTX_PLAYER_ARRAY);
    if (player && (g_u32(ctx, player + 8) & 0x80)) { illegal2f(ctx, context, -100); return; }
    if (!guest_call(ctx, PSO3_Global_Return1C, context, action)) { illegal2f(ctx, context, -94); return; }
    u32 entry = guest_call(ctx, PSO3_BattleCtx_FindCardEntry, context, (s32)g_s16(ctx, action + ACT_ATTACKER));
    if (!entry || !guest_call(ctx, PSO3_AbilityCtx_IsEntryLive, context, entry) || (g_u32(ctx, entry + 4) & 0x800))
        { illegal2f(ctx, context, -99); return; }
    if (!guest_call(ctx, PSO3_AbilityCtx_GetCardLiveState, context, action)) { illegal2f(ctx, context, -98); return; }
    if (!guest_call(ctx, PSO3_Card_CheckAbilityLegality, context, (s32)g_s16(ctx, action + ACT_ABILITY), (s32)g_s16(ctx, action + ACT_ATTACKER), (s32)g_s16(ctx, action + ACT_TARGET)))
        { illegal2f(ctx, context, -97); return; }
    s32 count = (s32)guest_call(ctx, PSO3_AssistList_Rebuild_802695A4, g_u32(ctx, context + BCTX_ASSIST_LIST), (s32)g_s16(ctx, action));
    for (s32 i = 0; i < count; ++i)
        if (guest_call(ctx, PSO3_AssistList_GetEffectCodeAt_8026925C, g_u32(ctx, context + BCTX_ASSIST_LIST), i) == 0x13)
            { illegal2f(ctx, context, -100); return; }
    if (guest_call(ctx, PSO3_Card_QueryAbility_802789D8, context, (s32)g_s16(ctx, action + ACT_ATTACKER), 6, 0, 0, 0) ||
        guest_call(ctx, PSO3_Card_QueryAbility_802789D8, context, (s32)g_s16(ctx, action + ACT_ATTACKER), 7, 0, 0, 0))
        { illegal2f(ctx, context, -99); return; }
    ctx->gpr[3] = 1;
}
/** 80273FC0 PSO3_Pathfind_ReachAndCost (150): validate movement owner,
 * flood four ordered neighbours and optionally return route cost. */
void port_Pathfind_ReachAndCost(CPUState* ctx)
{
    u32 context = ctx->gpr[3], seat = ctx->gpr[4], card = ctx->gpr[5], reachable = ctx->gpr[6], route = ctx->gpr[7], cost = ctx->gpr[8];
    u32 sp = port_frame_enter(ctx, 0x50), result = 0;
    if ((s16)seat == -1) goto done;
    u32 live = guest_call(ctx, PSO3_Card_GetLiveState, context, card); if (!live) goto done;
    u32 owner = g_u32(ctx, context + (u32)(s32)(s16)seat * 4 + BCTX_PLAYER_ARRAY);
    s32 cap = (s8)g_u8(ctx, owner + 2); if (cap < 0) goto done;
    s32 points = (s32)guest_call(ctx, PSO3_Card_GetMovePoints_8027469C, context, card); if (points <= 0) goto done;
    if (points >= 9) points = 9;
    u32 occupied = guest_call(ctx, PSO3_Card_CanEnterOccupied, context, card);
    u32 passthrough = guest_call(ctx, PSO3_Card_HasPassThroughEffect_80278B78, context, card);
    u32 entry = guest_call(ctx, PSO3_BattleCtx_FindCardEntry, context, card); if (!entry) goto done;
    s32 x = (s8)g_u8(ctx, entry + ENTRY_POS_X), y = (s8)g_u8(ctx, entry + ENTRY_POS_Y);
    guest_call(ctx, SDK_memset, reachable, 0, GRID_BYTES);
    static const s32 dx[4] = {1,0,-1,0}, dy[4] = {0,-1,0,1};
    for (u32 dir = 0; dir < 4; ++dir) {
        g_w32(ctx, sp + 8, passthrough); g_w32(ctx, sp + 0xC, reachable); g_w32(ctx, sp + 0x10, route);
        g_w32(ctx, sp + 0x14, 0); g_w32(ctx, sp + 0x18, 0);
        guest_call(ctx, PSO3_Pathfind_FloodStep, context, live, (u32)x + dx[dir], (u32)y + dy[dir], dir, cap, points, occupied);
    }
    if (route) {
        u32 valid = guest_call(ctx, PSO3_Object_Check0NonNeg, route);
        if (valid && (s32)guest_call(ctx, PSO3_Object_Get0Plus1, route) >= 2) {
            if (cost) g_w32(ctx, cost, guest_call(ctx, PSO3_Object_Get3cD, route));
        } else if (cost) g_w32(ctx, cost, 99);
    }
    result = 1;
done:
    ctx->gpr[3] = result; port_frame_leave(ctx, 0x50);
}
/** 80274218 PSO3_AbilityCtx_GetRecordById_Thunk2 (24): selected signed
 * ability classes 1..3 and 9..28. */
void port_AbilityCtx_GetRecordById_Thunk2(CPUState* ctx)
{
    /* class of the ability record (0 when there is no record) */
    u32 rec = guest_call(ctx, PSO3_AbilityCtx_GetRecordById, ctx->gpr[3], ctx->gpr[4]);
    s32 type = rec ? (s8)g_u8(ctx, rec + ABREC_CLASS) : 0;
    ctx->gpr[3] = (type >= 1 && type < 4) || (type >= 9 && type < 29);
}
/** 80274F50 PSO3_AbilityCtx_GetRecordById_Thunk (27): scan up to three
 * effects, stopping at zero, for effect16. */
void port_AbilityCtx_GetRecordById_Thunk(CPUState* ctx)
{
    u32 rec = guest_call(ctx, PSO3_AbilityCtx_GetRecordById, ctx->gpr[3], ctx->gpr[4]); ctx->gpr[3] = 0;
    /* scan the effect array; a zero id ends it */
    if (rec) for (u32 i = 0; i < ABREC_EFFECT_COUNT; ++i) {
        u32 type = g_u8(ctx, rec + ABREC_EFFECTS + i * ABREC_EFFECT_STRIDE); if (!type) break;
        if (type == EFFECT_ID_16) { ctx->gpr[3] = 1; break; }
    }
}
/** 80275164 PSO3_Plan_GetCostPool (32): type4 action costs use pool1
 * for category1f, pool2 otherwise; nonaction record needs a base card. */
void port_Plan_GetCostPool(CPUState* ctx)
{
    u32 context = ctx->gpr[3], plan = ctx->gpr[4]; if (!plan) { ctx->gpr[3] = 0; return; }
    u32 rec = guest_call(ctx, PSO3_AbilityCtx_GetRecordById, context, (s32)g_s16(ctx, plan + ACT_ABILITY));
    /* action record: pool by cost category; otherwise pool 2 only with a base card */
    if (rec && g_u8(ctx, rec + ABREC_TYPE) == 4) ctx->gpr[3] = g_s16(ctx, rec + ABREC_COST_CATEGORY) == COSTCAT_1F ? 1 : 2;
    else ctx->gpr[3] = g_s16(ctx, plan + PLAN_CARD) == -1 ? 0 : 2;
}
