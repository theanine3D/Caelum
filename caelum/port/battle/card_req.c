/* Battle batch 2c: action contexts, card requests and controller queries.
 * PAL guest-memory replacements; sound/UI/packet services are ordered host
 * effects. Stack buffers retain original initialization and untouched bytes. */
#include "port.h"
#include "layout.h"
/* Virtual call: the vtable pointer lives at obj+8 in every request object. */
#define REQUEST_VF2C(obj, slot) g_u32(ctx, g_u32(ctx, (obj) + REQ_VTABLE) + (slot))

/* Card request object (TCardRequestBase and its subclasses). */
enum { REQ_VTABLE = 8, REQ_PARENT = 0xC, REQ_CHILD = 0x10,
       REQ_STATE = 0x14,      /* state machine step of the Req8046d760 / ThrowCard requests */
       REQ_TIMER = 0x18,      /* frame counter used by Req8046d760 */
       REQUEST_KIND = 0x28, REQUEST_CARD = 0x30, REQUEST_ACTION_CTX = 0x34,
       THROW_CARD_HANDLE = 0x18, THROW_WAIT_FRAMES = 0x1C };
/* Virtual slots (offsets into the vtable) used here. */
enum { VSLOT_GET_CONTROLLER = 0x58 };
/* Stack slots: the action context the functions build on their own frame. */
enum { STK_ACTION = 8,            /* base: first u16 is the player index */
       STK_ACTION_HANDLE = 8 + ACTION_SOURCE,   /* acting card handle (layout.h action record) */
       STK_ACTION_FIRST_CARD = 0x10,
       STK_ACTION_CARDS = 8 + ACTION_CARDS,   /* list of s16 card handles */
       STK_ACTION_CARD2 = 8 + ACTION_CARDS + 2,
       STK_ACTION_TARGET = 0x6A };
/* Stack out-parameters of individual callees. */
enum { STK_COST_OUT = 0x10, STK_TARGET_OUT = 0xC, STK_SIDE_OUT = 8,
       STK_POWER_OUT = 8, STK_COUNT_OUT = 0xC,
       STK_POINT_A = 0x14, STK_POINT_A_Y = 0x18, STK_POINT_B = 8, STK_POINT_B_Y = 0xC };
/* Battle object / per-player block (see layout.h PLAYER_BLOCK_STRIDE). */
enum { BATTLE_SEAT = 0x5C,        /* s16: this player object's seat */
       PBLK_SLOT_RECORDS = 0x250, /* 16 slot records of CARDSTATE_SIZE */
       PBLK_HAND = 0x1448, HAND_ENTRY_SIZE = 0x24, PBLK_HAND_COUNT = 0x1958,
       PBLK_TEAM = 0x24C,
       HANDCARD_ID = 0, HANDCARD_HANDLE = 0x18, HANDCARD_LINKED_HANDLE = 0x1A };
/* Names shared with the other port files (same class, same value). */
enum { DEF_ACTION_SLOTS = 0x220,     /* active action record: slot table base */
       ENTRY_SLOT_BLOCK = 0x220,    /* card slot lookup block passed to the defense marking */
       CARDREC_CATEGORY = 0x96,     /* card record: s16 ability category */
       CARDREC_COST = 0x4B };       /* card record: s8 cost */
/* Card-slot screen points inside the board view. */
enum { VIEW_SEAT_STRIDE = 0xCC, VIEW_POINT_STRIDE = 12, VIEW_POINT_A = 0x88, VIEW_POINT_B = 0x3B8 };
/* EntriedPacket queue inside a TCardAeNode. */
enum { AENODE_TOKENS = 0x84, AENODE_COMPANIONS = 0xC4, AENODE_COUNT = 0x104 };
/* Phase-timer sub-objects inside a TCardPlayerSub. */
enum { PLAYER_PHASE_TIMER_A = 0x114, PLAYER_PHASE_TIMER_B = 0x194 };
/* Flag bits. */
enum { CARDREQ_FLAG_4000 = 0x4000, HUD_FLAG_20000 = 0x20000, HUD_ADD_BITS_C = 0xC };
/* Vtables the base destructors restore. */
#define VTABLE_TCARDREQUESTBASE  G_VTABLE_TCARDREQUESTBASE
#define VTABLE_TCARDREQUESTBASE2 G_VTABLE_TCARDREQUESTBASE2
/* Battle globals. */
#define GAME_BATTLE_MODE_BYTE  G_GAME_BATTLE_MODE_BYTE   /* s8: 1 = flag8 gate active */
#define GAME_BATTLE_PHASE_BYTE G_GAME_BATTLE_PHASE_BYTE   /* u8: current assist phase */
/* OSReport strings. */
#define STR_ENTRY_ARROW      G_STR_ENTRY_ARROW   /* "Entry..>>\n" */
#define STR_THROWCARD_CALL   G_STR_THROWCARD_CALL   /* "TCardClient::task_ptr[pl]->ThrowCard( m_cardinx )" */
#define STR_DRAWCARDREQ_CALL G_STR_DRAWCARDREQ_CALL   /* "TCardClient::task_ptr[pl]->DrawCardReq( pl )" */
#define STR_ENTRIED_LABELED  G_STR_ENTRIED_LABELED   /* "<<EntriedPacket%s:%d\n" */
#define STR_ENTRIED_PLAIN    G_STR_ENTRIED_PLAIN   /* "<<EntriedPacket%d\n" */
/* Float constants (r2 pool). */
#define CP_SCREEN_MIN CONST_POOL_BELOW(0x47F0)  /* f32 0.0 */
#define CP_SCREEN_MAX_X CONST_POOL_BELOW(0x47EC) /* f32 640.0 */
#define CP_SCREEN_MAX_Y CONST_POOL_BELOW(0x47E8) /* f32 480.0 */

/** 801E216C PSO3_UI_IsCardPlayable (50): r3=action,r4=controller,
 * r5=optional cost output; validate action, both cost pools and available target. */
void port_UI_IsCardPlayable(CPUState* ctx)
{
    u32 action = ctx->gpr[3], controller = ctx->gpr[4], output = ctx->gpr[5];
    u32 sp = port_frame_enter(ctx, 0x30), result = 0;
    /* Step 1: the action itself must be a legal attack for this controller. */
    if (guest_call(ctx, PSO3_Battle_ValidateAttack, controller, action)) {
        u32 cost = guest_call(ctx, PSO3_Plan_ComputeActionCost, controller, action, 1, sp + STK_COST_OUT);
        /* Step 2: report the cost, then compare it with the move capacity and team ATK points. */
        if (output) g_w32(ctx, output, cost);
        u32 capacity = guest_call(ctx, PSO3_Battle_GetPlayerMoveCap, controller, (u32)g_s16(ctx, action));
        if ((s32)cost <= (s32)capacity) {
            u32 team = guest_call(ctx, PSO3_Player_GetBestTeammateATKPoints, controller, (u32)g_s16(ctx, action));
            if (g_s32(ctx, sp + STK_COST_OUT) <= (s32)team) {
                /* Step 3: playable only when a target exists. */
                guest_call(ctx, PSO3_AI_ChooseBestTargetSide, sp + STK_TARGET_OUT, sp + STK_SIDE_OUT, action, 0, controller);
                result = g_u32(ctx, sp + STK_TARGET_OUT) != 0;
            }
        }
    }
    ctx->gpr[3] = result; port_frame_leave(ctx, 0x30);
}

/** 801E2234 PSO3_CardReq_ExecAction_MarkUnusableCards (25): r3=request,
 * r4=seat,r5=flags pointer; set4000 only for active seat without controller. */
void port_CardReq_ExecAction_MarkUnusableCards(CPUState* ctx)
{
    u32 request = ctx->gpr[3], seat = ctx->gpr[4], flags = ctx->gpr[5];
    /* Only the active seat is marked, and only while it has no controller. */
    u32 active = guest_call(ctx, PSO3_ActionList_FindActive, request);
    if ((s32)seat == (s16)guest_call(ctx, PSO3_Card_GetSeatIndex_801DD2DC, active)) {
        active = guest_call(ctx, PSO3_ActionList_FindActive, request);
        if (!guest_call(ctx, PSO3_GetBattleController4414_Thunk_801E9D48, active)) g_w32(ctx, flags, g_u32(ctx, flags) | CARDREQ_FLAG_4000);
    }
}

/** 801E2298 PSO3_ActionCtx_SetupTargeting (71): r3=destination,r4=template
 * or null,r5=append handle,r6=acting handle,r7=second append (-1=unspecified).
 * Prepare scratch context, copy template card handles and publish; returns1. */
void port_ActionCtx_SetupTargeting(CPUState* ctx)
{
    u32 dest = ctx->gpr[3], source = ctx->gpr[4], append = ctx->gpr[5];
    u32 acting = ctx->gpr[6], second = ctx->gpr[7], sp = port_frame_enter(ctx, 0x90);
    guest_call(ctx, PSO3_ActionCtx_PrepareExec_801E50A4, sp + STK_ACTION);
    /* A -1 acting handle means: take the template's handle. */
    if ((s16)acting == -1) acting = (u32)g_s16(ctx, source + ACTION_SOURCE);
    if (source) {
        /* Copy the template's card handles, then append the optional extra handles. */
        for (s32 i = 0; i < g_s8(ctx, source + AS_ACTION_COUNT); ++i)
            g_w16(ctx, sp + STK_ACTION_CARDS + (u32)i * 2, (u32)g_s16(ctx, source + AS_ACTION_CARDS + (u32)i * 2));
        s32 count = g_s8(ctx, source + AS_ACTION_COUNT);
        if ((s16)append != -1) g_w16(ctx, sp + STK_ACTION_CARDS + (u32)count * 2, append);
        if ((s16)second != -1)
            g_w16(ctx, sp + STK_ACTION_CARD2 + (u32)g_s8(ctx, source + AS_ACTION_COUNT) * 2, second);
    } else {
        if ((s16)append != -1) g_w16(ctx, sp + STK_ACTION_CARDS, append);
        if ((s16)second != -1) g_w16(ctx, sp + STK_ACTION_CARD2, second);
    }
    /* Stamp the acting handle and its player index, then publish to the destination. */
    g_w16(ctx, sp + STK_ACTION_HANDLE, acting);
    g_w16(ctx, sp + STK_ACTION, guest_call(ctx, PSO3_CardHandle_GetPlayerIndex_b, acting));
    guest_call(ctx, PSO3_ActionCtx_Copy_801E23B4, dest, sp + STK_ACTION);
    ctx->gpr[3] = 1; port_frame_leave(ctx, 0x90);
}

/** 801E249C PSO3_StatusSlot_EvalCondition (24): r3=slot,r4/r5=handles;
 * resolve controller and evaluate condition with two unspecified selectors. */
void port_StatusSlot_EvalCondition(CPUState* ctx)
{
    u32 slot = ctx->gpr[3], a = ctx->gpr[4], b = ctx->gpr[5];
    if (guest_call(ctx, PSO3_GetBattleController4414_8022B82C)) {
        u32 controller = guest_call(ctx, PSO3_GetBattleController4414_8022B82C);
        guest_call(ctx, PSO3_StatusSlot_EvalConditionByHandles_802788F0, controller, slot, a, b, 0xFFFFFFFFu, 0xFFFFFFFFu);
    } else ctx->gpr[3] = 0;
}

/* PlayerData fields (named in readability round 3). */
enum {
    PLAYER_DATA_POINTS = 0xC,   /* s32 remaining move / set cost points */
};

/** 801E3050 PSO3_CardReq_ExecAction_DeductActionCost (47): r3=request,
 * r4=player data; deduct eligible active request cost, clamping remaining to0. */
void port_CardReq_ExecAction_DeductActionCost(CPUState* ctx)
{
    u32 request = ctx->gpr[3], player = ctx->gpr[4], sp = port_frame_enter(ctx, 0x80);
    u32 active = guest_call(ctx, PSO3_ActionList_FindActive, request);
    s32 seat = (s16)guest_call(ctx, PSO3_Card_GetSeatIndex_801DD2DC, active);
    /* Only for the active seat's own kind-3 request that names a card. */
    if (g_s32(ctx, player) == seat && g_u32(ctx, request + REQUEST_KIND) == 3 &&
        g_s16(ctx, request + REQUEST_CARD) != -1) {
        guest_call(ctx, PSO3_ActionCtx_PrepareExec_801E50A4, sp + STK_ACTION);
        if (guest_call(ctx, PSO3_ActionCtx_SetupTargeting, sp + STK_ACTION, request + REQUEST_ACTION_CTX, 0xFFFFFFFFu,
                       (u32)g_s16(ctx, request + REQUEST_CARD), 0xFFFFFFFFu)) {
            u32 controller = guest_call(ctx, REQUEST_VF2C(request, VSLOT_GET_CONTROLLER), request);
            u32 cost = guest_call(ctx, PSO3_Plan_ComputeActionCost, controller, sp + STK_ACTION, 1, 0);
            /* Subtract the cost from the player's remaining points, clamped at 0. */
            u32 remaining = g_u32(ctx, player + PLAYER_DATA_POINTS) - cost;
            g_w32(ctx, player + PLAYER_DATA_POINTS, (s32)remaining < 0 ? 0 : remaining);
        }
    }
    port_frame_leave(ctx, 0x80);
}

/* CardReq_ExecAction fields (named in readability round 3). */
enum {
    EXEC_TEAM_MASK = 0x14,   /* u32 team mask of the action source */
    EXEC_CARD_SLOT = 0x1C,   /* s32 card slot of the action (-1 none) */
    EXEC_SEAT = 0x18,   /* s32 seat / team index of the action (-1 none) */
    EXEC_TARGET_CARD = 0x32,   /* s16 second card id (REQUEST_CARD+2), -1 none */
};

/** 801E3864 PSO3_CardReq_ExecAction_RefreshActionRange (35): r3=request,
 * r4=range output; derive active source and stamp action range via all8 arguments. */
void port_CardReq_ExecAction_RefreshActionRange(CPUState* ctx)
{
    u32 request = ctx->gpr[3], output = ctx->gpr[4], source = g_u32(ctx, request + EXEC_TEAM_MASK);
    /* Kind-3 requests take the source from the active record instead. */
    if (g_u32(ctx, request + REQUEST_KIND) == 3)
        source = g_u32(ctx, guest_call(ctx, PSO3_ActionList_GetActiveField194_801E5E20, request) + 0x6C);
    u32 controller = guest_call(ctx, REQUEST_VF2C(request, VSLOT_GET_CONTROLLER), request);
    u32 active = guest_call(ctx, PSO3_ActionList_FindActive, request);
    guest_call(ctx, PSO3_CardReq_ExecAction_StampActionRange, g_u32(ctx, request + REQUEST_KIND), source,
        g_u32(ctx, request + EXEC_CARD_SLOT), g_u32(ctx, request + EXEC_SEAT),
        (u32)g_s16(ctx, request + EXEC_TARGET_CARD), active + DEF_ACTION_SLOTS, output, controller);
}

/** 801E5138 PSO3_ActionList_CallActiveVf78 (16): r3=list;
 * invoke active request's virtual callback78, passing list as r4. */
void port_ActionList_CallActiveVf78(CPUState* ctx)
{
    u32 list = ctx->gpr[3], active = guest_call(ctx, PSO3_ActionList_FindActive, list);
    guest_call(ctx, REQUEST_VF2C(active, 0x78), active, list);
}

static u32 sound_seat2c(CPUState* ctx, u32 active, u32 kind, u32 seat)
{
    if ((s32)seat < 0) seat = (u32)(s32)(s16)guest_call(ctx, PSO3_Card_GetSeatIndex_801DD2DC, active);
    if (kind == 1 && (s32)guest_call(ctx, PSO3_AI_Sim_GetPlayerField224LowNibble, active, seat) >= 7 &&
        (s32)guest_call(ctx, PSO3_AI_Sim_GetPlayerField224LowNibble, active, seat) <= 10) seat = 4;
    return seat;
}
/** 801E5450 PSO3_TBoardViewHelpers_PlayCardSe (43): r3=list,r4=kind,
 * r5=sound argument,r6=seat(-1=active); route sound notification to board view. */
void port_TBoardViewHelpers_PlayCardSe(CPUState* ctx)
{
    u32 list = ctx->gpr[3], kind = ctx->gpr[4], arg = ctx->gpr[5], seat = ctx->gpr[6];
    u32 active = guest_call(ctx, PSO3_ActionList_FindActive, list), view = guest_call(ctx, PSO3_Obj_Get61A0_80158288, active);
    seat = sound_seat2c(ctx, active, kind, seat);
    if (view) guest_call(ctx, PSO3_Action_NotifyObject, view, seat, kind, arg);
    else ctx->gpr[3] = 0;
}
/** 801E54FC PSO3_TBoardViewHelpers_PlayCardSeEx (47): r3=list,r4=kind,
 * r5/r6/r7=arguments,r8=seat; extended board sound/target-point notification. */
void port_TBoardViewHelpers_PlayCardSeEx(CPUState* ctx)
{
    u32 list = ctx->gpr[3], kind = ctx->gpr[4], a = ctx->gpr[5], b = ctx->gpr[6];
    u32 c = ctx->gpr[7], seat = ctx->gpr[8];
    u32 active = guest_call(ctx, PSO3_ActionList_FindActive, list), view = guest_call(ctx, PSO3_Obj_Get61A0_80158288, active);
    seat = sound_seat2c(ctx, active, kind, seat);
    if (view) guest_call(ctx, PSO3_Action_GetTargetPointDefault, view, kind, a, b, c, seat);
    else ctx->gpr[3] = 0;
}

/** 801E581C PSO3_TCardRequestBase_Dtor (22): r3=request,r4=delete flag;
 * restore vtable, destroy base and optionally free; return original pointer. */
void port_TCardRequestBase_Dtor(CPUState* ctx)
{
    u32 obj = ctx->gpr[3], flag = ctx->gpr[4];
    if (obj) {
        g_w32(ctx, obj + REQ_VTABLE, VTABLE_TCARDREQUESTBASE); guest_call(ctx, PSO3_TCardRequestBase2_Dtor, obj, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_SysFree_8002C634, obj);
    }
    ctx->gpr[3] = obj;
}

/** 801E5D5C PSO3_CardReq_ExecAction_PokeActiveAction (11): r3=list;
 * notify active action if present. */
void port_CardReq_ExecAction_PokeActiveAction(CPUState* ctx)
{
    u32 active = guest_call(ctx, PSO3_ActionList_FindActive, ctx->gpr[3]);
    if (active) guest_call(ctx, PSO3_Object_Set110, active);
}
/** 801E5FFC PSO3_TCardRequestBase_ForwardSlot3ToChild (14): r3=request;
 * forward to child's virtual slot0c, preserving forwarded r4 argument. */
void port_TCardRequestBase_ForwardSlot3ToChild(CPUState* ctx)
{
    u32 child = g_u32(ctx, ctx->gpr[3] + REQ_CHILD), arg = ctx->gpr[4];
    ctx->gpr[3] = child;
    if (child) guest_call(ctx, REQUEST_VF2C(child, 0xC), child, arg);
}
/** 801E6034 PSO3_CardReq_Req8046dc68_SetEventCode (15): r3=request;
 * forward event to child's virtual slot08 with original r4 argument. */
void port_CardReq_Req8046dc68_SetEventCode(CPUState* ctx)
{
    u32 child = g_u32(ctx, ctx->gpr[3] + REQ_CHILD), arg = ctx->gpr[4];
    ctx->gpr[3] = child;
    if (child) guest_call(ctx, REQUEST_VF2C(child, 8), child, arg);
}

/** 801E6094 PSO3_TCardRequestBase2_Dtor (37): r3=request,r4=delete flag;
 * unlink parent backlink, destroy child and optionally free, returning request. */
void port_TCardRequestBase2_Dtor(CPUState* ctx)
{
    u32 obj = ctx->gpr[3], flag = ctx->gpr[4];
    if (obj) {
        g_w32(ctx, obj + REQ_VTABLE, VTABLE_TCARDREQUESTBASE2);
        /* Clear the parent's link to this object, then destroy the child. */
        u32 parent = g_u32(ctx, obj + REQ_PARENT);
        if (parent && g_u32(ctx, parent + REQ_CHILD) == obj) g_w32(ctx, parent + REQ_CHILD, 0);
        u32 child = g_u32(ctx, obj + REQ_CHILD);
        if (child) guest_call(ctx, REQUEST_VF2C(child, 0x10), child, 1);
        if ((s16)flag > 0) guest_call(ctx, PSO3_SysFree_8002C634, obj);
    }
    ctx->gpr[3] = obj;
}
/** 801E61F4 PSO3_CardReq_Defense_AdjustHudFlags (27): r3=request,r4=seat,
 * r5=HUD flags; add low bits0c for active-seat defense when flag20000 is set. */
void port_CardReq_Defense_AdjustHudFlags(CPUState* ctx)
{
    u32 request = ctx->gpr[3], seat = ctx->gpr[4], flags = ctx->gpr[5];
    u32 active = guest_call(ctx, PSO3_ActionList_FindActive, request);
    if ((s32)seat == (s16)guest_call(ctx, PSO3_Card_GetSeatIndex_801DD2DC, active)) {
        active = guest_call(ctx, PSO3_ActionList_FindActive, request);
        if ((guest_call(ctx, PSO3_Object_Get54B_801E0708, active) & 1) && (g_u32(ctx, flags) & HUD_FLAG_20000)) {
            ctx->gpr[3] = g_u32(ctx, flags);
            g_w32(ctx, flags, ctx->gpr[3] | HUD_ADD_BITS_C);
        }
    }
}

/** 801E6260 PSO3_Battle_TeamHasUsableDefense (75): r3=battle context;
 * scan team hand and six field slots for any usable defense; returns bool. */
void port_Battle_TeamHasUsableDefense(CPUState* ctx)
{
    u32 battle = ctx->gpr[3], sp = port_frame_enter(ctx, 0x30), result = 0;
    s32 seat = (s16)guest_call(ctx, PSO3_Card_GetSeatIndex_801DD2DC, battle);
    s32 count = (s32)guest_call(ctx, PSO3_Battle_TeamHandCount, battle);
    /* Walk every team hand card: a linked or owned handle means usable at once. */
    for (s32 i = 0; i < count && !result; ++i) {
        u32 card = guest_call(ctx, PSO3_Battle_GetTeamHandCardAt, battle, (u32)i);
        if (!card) continue;
        if (g_s16(ctx, card + HANDCARD_LINKED_HANDLE) != -1) { result = 1; break; }
        s32 handle = g_s16(ctx, card + HANDCARD_HANDLE);
        if (handle != -1 && (s16)guest_call(ctx, PSO3_CardHandle_GetSlotOwner_801E9B7C, (u32)handle) == seat) {
            result = 1; break;
        }
        /* Otherwise try each of the six field slots as a defense. */
        for (u32 slot = 1; slot < 7; ++slot) {
            u32 defense = guest_call(ctx, PSO3_BattlePlayer_GetCardSlotRec_801EF5EC, battle, slot, 0xFFFFFFFFu);
            u32 target = guest_call(ctx, PSO3_Card_FindSlotByIdOffset220, battle, (u32)g_s16(ctx, card + HANDCARD_HANDLE));
            if (!defense || !target || (g_u32(ctx, target + CARDSTATE_BITS) & 8) ||
                g_s16(ctx, card + HANDCARD_LINKED_HANDLE) != -1) continue;
            if (guest_call(ctx, PSO3_CardReq_Defense_CanUseDefense, (u32)g_s16(ctx, card + HANDCARD_HANDLE),
                (u32)g_s16(ctx, defense + 8), (u32)g_s16(ctx, card + HANDCARD_ID),
                (u32)seat, battle + ENTRY_SLOT_BLOCK, sp + STK_POWER_OUT, 0, sp + STK_COUNT_OUT)) { result = 1; break; }
        }
    }
    ctx->gpr[3] = result; port_frame_leave(ctx, 0x30);
}

/* CardState fields (named in readability round 3). */
enum {
    CARDSTATE_EXTRA_BYTE = 0x18,   /* s8 extra value of the card state */
};

/** 801E6704 PSO3_CardReq_Defense_CanUseDefense (94): r3=first handle,
 * r4=defense handle,r5=target handle,r6=seat,r7=player table,r8=power byte out,
 * r9=cost byte out,r10=target count out. Validate condition/cost/card state/legal
 * action in order, returning bool. Optional outputs retain original write timing. */
void port_CardReq_Defense_CanUseDefense(CPUState* ctx)
{
    u32 first = ctx->gpr[3], defense = ctx->gpr[4], target = ctx->gpr[5], seat = ctx->gpr[6];
    u32 players = ctx->gpr[7], power_out = ctx->gpr[8], cost_out = ctx->gpr[9], count_out = ctx->gpr[10];
    u32 sp = port_frame_enter(ctx, 0xA0), result = 0;
    u32 id = guest_call(ctx, PSO3_CardRef_ToCardId_801E9C00, first);
    u32 first_record = guest_call(ctx, PSO3_Battle_GetCardRecordForPlayer_801E97F0, id, 0xFFFFFFFFu);
    id = guest_call(ctx, PSO3_CardRef_ToCardId_801E9C00, defense);
    u32 defense_record = guest_call(ctx, PSO3_Battle_GetCardRecordForPlayer_801E97F0, id, 0xFFFFFFFFu);
    if (first_record && defense_record && g_s16(ctx, defense_record + CARDREC_CATEGORY) == 0x1F &&
        guest_call(ctx, PSO3_StatusSlot_EvalCondition, defense, first, target)) {
        /* Build the action context: first card, the defense, its target and the seat. */
        guest_call(ctx, PSO3_ActionCtx_PrepareExec_801E50A4, sp + STK_ACTION);
        g_w16(ctx, sp + STK_ACTION_FIRST_CARD, first); g_w16(ctx, sp + STK_ACTION_CARDS, defense);
        g_w16(ctx, sp + STK_ACTION_TARGET, target); g_w16(ctx, sp + STK_ACTION, seat);
        u32 controller = guest_call(ctx, PSO3_GetBattleController4414_8022B82C);
        u32 cost = guest_call(ctx, PSO3_Plan_ComputeActionCost, controller, sp + STK_ACTION, 0, 0);
        /* The player must afford the cost; then find the target's card state. */
        if (g_s32(ctx, players + seat * PLAYER_BLOCK_STRIDE + 0x10) >= (s32)cost) {
            if (cost_out) g_w8(ctx, cost_out, cost);
            for (u32 i = 0; i < 16; ++i) {
                u32 owner = guest_call(ctx, PSO3_CardHandle_GetPlayerIndex_b, target);
                u32 state = guest_call(ctx, PSO3_BattleCtx_GetCardStatePtr, i, (u32)(s32)(s16)owner, players);
                if (!state || g_s16(ctx, state + 4) != (s16)target) continue;
                if (power_out) g_w8(ctx, power_out, g_u8(ctx, defense_record + CARDREC_COST));
                if (count_out) g_w32(ctx, count_out, (u32)g_s8(ctx, state + CARDSTATE_EXTRA_BYTE));
                controller = guest_call(ctx, PSO3_GetBattleController4414_8022B82C);
                result = guest_call(ctx, PSO3_Action_CheckLegal, controller, sp + STK_ACTION);
                break;
            }
        }
    }
    ctx->gpr[3] = result; port_frame_leave(ctx, 0xA0);
}

/** 801E765C PSO3_CardReq_Req8046d760 (89): r3=request;
 * advance delayed comparison/request state machine; may issue a client request. */
void port_CardReq_Req8046d760(CPUState* ctx)
{
    u32 obj = ctx->gpr[3];
    /* States: 0 start, 1 wait 13 frames then compare, 3 wait 15, 4 wait 8, 2 issue request. */
    switch (g_s32(ctx, obj + REQ_STATE)) {
    case 0: {
        g_w32(ctx, obj + REQ_STATE, 1);
        u32 active = guest_call(ctx, PSO3_ActionList_FindActive, obj);
        guest_call(ctx, REQUEST_VF2C(active, 0x74), active); break;
    }
    case 1: {
        u32 tick = g_u32(ctx, obj + REQ_TIMER) + 1; g_w32(ctx, obj + REQ_TIMER, tick);
        if ((s32)tick <= 13) break;
        g_w32(ctx, obj + REQ_TIMER, 0);
        u32 active = guest_call(ctx, PSO3_ActionList_FindActive, obj);
        s32 seat = (s16)guest_call(ctx, PSO3_Card_GetSeatIndex_801DD2DC, active);
        active = guest_call(ctx, PSO3_ActionList_FindActive, obj);
        u32 a = guest_call(ctx, PSO3_CardMgr_GetPlayerCardObj, active, 1, (u32)seat);
        active = guest_call(ctx, PSO3_ActionList_FindActive, obj);
        seat = (s16)guest_call(ctx, PSO3_Card_GetSeatIndex_801DD2DC, active);
        active = guest_call(ctx, PSO3_ActionList_FindActive, obj);
        u32 b = guest_call(ctx, PSO3_CardMgr_GetPlayerCardObj, active, 0, (u32)seat);
        g_w32(ctx, obj + REQ_STATE, (s32)b < (s32)a ? 3 : 4); break;
    }
    case 3: {
        u32 tick = g_u32(ctx, obj + REQ_TIMER) + 1; g_w32(ctx, obj + REQ_TIMER, tick);
        if ((s32)tick > 15) { g_w32(ctx, obj + REQ_TIMER, 0); g_w32(ctx, obj + REQ_STATE, 4); ctx->gpr[3] = 0; }
        break;
    }
    case 4: {
        u32 tick = g_u32(ctx, obj + REQ_TIMER) + 1; g_w32(ctx, obj + REQ_TIMER, tick);
        if ((s32)tick > 8) g_w32(ctx, obj + REQ_STATE, 2);
        break;
    }
    case 2: {
        u32 active = guest_call(ctx, PSO3_ActionList_FindActive, obj);
        guest_call(ctx, PSO3_CardClient_IssueRequest, active, 0); g_w32(ctx, obj + REQ_STATE, 5); break;
    }
    }
}

/** 801E7A80 PSO3_TCardRuler_ThrowCard (115): r3=request; run discard
 * request/animation/wait phases, preserving debug reports and sequence callbacks.
 * Issues network-capable services; not safe for cold speculative fuzzing. */
void port_TCardRuler_ThrowCard(CPUState* ctx)
{
    u32 obj = ctx->gpr[3];
    /* States: 0 start, 1 notify, 2 send ThrowCard, 4 wait/send DrawCardReq (max 50 frames), 3 finish. */
    switch (g_s32(ctx, obj + REQ_STATE)) {
    case 0: g_w32(ctx, obj + REQ_STATE, 1); break;
    case 1: {
        u32 active = guest_call(ctx, PSO3_ActionList_FindActive, obj);
        guest_call(ctx, REQUEST_VF2C(active, 0x74), active); break;
    }
    case 2: {
        if (g_s16(ctx, obj + THROW_CARD_HANDLE) == -1) {
            g_w32(ctx, obj + THROW_WAIT_FRAMES, 0); g_w32(ctx, obj + REQ_STATE, 4); ctx->gpr[3] = 0; break;
        }
        u32 active = guest_call(ctx, PSO3_ActionList_FindActive, obj);
        s32 seat = (s16)guest_call(ctx, PSO3_Card_GetSeatIndex_801DD2DC, active);
        guest_call(ctx, PSO3_Stub_NoOp);
        ctx->cr &= ~0x02000000u; guest_call(ctx, SDK_OSReport, STR_ENTRY_ARROW);
        u32 sequence = guest_call(ctx, PSO3_Battle_AllocSeqId_Thunk4,
            g_u32(ctx, G_PLAYER_TABLE + (u32)seat * 4), (u32)g_s16(ctx, obj + THROW_CARD_HANDLE));
        guest_call(ctx, REQUEST_VF2C(obj, 0x24), obj, sequence, STR_THROWCARD_CALL);
        guest_call(ctx, PSO3_Stub_NoOp); g_w32(ctx, obj + REQ_STATE, 3); break;
    }
    case 4: {
        u32 active = guest_call(ctx, PSO3_ActionList_FindActive, obj), view = guest_call(ctx, PSO3_Obj_Get61A0_80158288, active);
        if (view) {
            active = guest_call(ctx, PSO3_ActionList_FindActive, obj); view = guest_call(ctx, PSO3_Obj_Get61A0_80158288, active);
            if (guest_call(ctx, PSO3_Object_Get6934, view)) break;
        }
        active = guest_call(ctx, PSO3_ActionList_FindActive, obj);
        s32 seat = (s16)guest_call(ctx, PSO3_Card_GetSeatIndex_801DD2DC, active);
        u32 previous = g_u32(ctx, obj + THROW_WAIT_FRAMES); g_w32(ctx, obj + THROW_WAIT_FRAMES, previous + 1);
        if (!previous) {
            guest_call(ctx, PSO3_Stub_NoOp);
            ctx->cr &= ~0x02000000u; guest_call(ctx, SDK_OSReport, STR_ENTRY_ARROW);
            u32 sequence = guest_call(ctx, PSO3_Battle_SendWithSeqId, (u32)seat);
            guest_call(ctx, REQUEST_VF2C(obj, 0x24), obj, sequence, STR_DRAWCARDREQ_CALL);
            guest_call(ctx, PSO3_Stub_NoOp);
        }
        if (g_s32(ctx, obj + THROW_WAIT_FRAMES) > 50) {
            active = guest_call(ctx, PSO3_ActionList_FindActive, obj);
            guest_call(ctx, PSO3_CardClient_IssueRequest, active, 0); g_w32(ctx, obj + REQ_STATE, 5);
        }
        break;
    }
    case 3: {
        u32 active = guest_call(ctx, PSO3_ActionList_FindActive, obj);
        guest_call(ctx, PSO3_CardClient_IssueRequest, active, 1); g_w32(ctx, obj + REQ_STATE, 5); break;
    }
    }
}

/** 801E85E0 PSO3_TBoardViewHelpers_IsCardSlotOnScreen (74): r3=view,
 * r4=slot,r5=seat,r6=bypass flag; validate live slot and both stored screen points.
 * Slot16 is special and never bypasses coordinate bounds. */
void port_TBoardViewHelpers_IsCardSlotOnScreen(CPUState* ctx)
{
    u32 view = ctx->gpr[3], slot = ctx->gpr[4], seat = ctx->gpr[5], bypass = ctx->gpr[6];
    u32 sp = port_frame_enter(ctx, 0x40), record = 0, result = 0;
    if ((s32)slot < 16) {
        u32 active = guest_call(ctx, PSO3_ActionList_FindActive, view);
        record = active + seat * PLAYER_BLOCK_STRIDE + slot * CARDSTATE_SIZE + PBLK_SLOT_RECORDS;
    }
    /* Fetch both stored screen points of this slot onto the stack. */
    u32 points = view + seat * VIEW_SEAT_STRIDE + slot * VIEW_POINT_STRIDE;
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + STK_POINT_A, points + VIEW_POINT_A);
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + STK_POINT_B, points + VIEW_POINT_B);
    if ((s32)slot >= 16 || (record && (g_u32(ctx, record + 0xC) & 1))) {
        if (bypass && slot != 16) result = 1;
        else {
            f64 lower = g_f32(ctx, CP_SCREEN_MIN);
            f64 max_x = g_f32(ctx, CP_SCREEN_MAX_X), max_y = g_f32(ctx, CP_SCREEN_MAX_Y);
            f64 x1 = g_f32(ctx, sp + STK_POINT_A), y1 = g_f32(ctx, sp + STK_POINT_A_Y);
            f64 x2 = g_f32(ctx, sp + STK_POINT_B), y2 = g_f32(ctx, sp + STK_POINT_B_Y);
            result = x1 >= lower && x1 < max_x && y1 >= lower && y1 < max_y &&
                     x2 >= lower && x2 < max_x && y2 >= lower && y2 < max_y;
        }
    }
    ctx->gpr[3] = result; port_frame_leave(ctx, 0x40);
}

/* Original bulk-copy loops load both words before writing either one. Retain
 * that ordering even if source and destination overlap by one word. */
static void copy_pair2c(CPUState* ctx, u32 dst, u32 src)
{
    u32 a = g_u32(ctx, src), b = g_u32(ctx, src + 4);
    g_w32(ctx, dst, a); g_w32(ctx, dst + 4, b);
}
/* CardRecord fields (named in readability round 3). */
enum {
    REC_SHORT_JP = 0xB4,   /* short name, two-byte font (0xB bytes) */
    REC_SHORT_EN = 0xBF,   /* short name, single-byte font (8 bytes) */
    CARDREC_ABILITIES = 0xC7,   /* first ability entry (0x60 bytes, 3 entries of stride 0x20) */
};

/** 801E98A0 PSO3_CardRecord_Copy (110): r3=destination,r4=source;
 * copy mixed card record fields, retaining padding47 and original pair loads;
 * use original three tail-copy calls and return destination. */
void port_CardRecord_Copy(CPUState* ctx)
{
    u32 dest = ctx->gpr[3], source = ctx->gpr[4];
    g_w32(ctx, dest, g_u32(ctx, source));
    for (u32 at = 4; at <= 0x3C; at += 8) copy_pair2c(ctx, dest + at, source + at);
    for (u32 at = 0x44; at <= 0x46; ++at) g_w8(ctx, dest + at, g_u8(ctx, source + at));
    for (u32 at = 0x48; at <= 0x54; at += 4) g_w32(ctx, dest + at, g_u32(ctx, source + at));
    for (u32 at = 0x58; at <= 0x84; at += 8) copy_pair2c(ctx, dest + at, source + at);
    g_w32(ctx, dest + 0x88, g_u32(ctx, source + 0x88));
    for (u32 at = 0x8C; at <= 0x93; ++at) g_w8(ctx, dest + at, g_u8(ctx, source + at));
    for (u32 at = 0x94; at <= 0x9E; at += 2) g_w16(ctx, dest + at, (u32)g_s16(ctx, source + at));
    for (u32 at = 0xA0; at <= 0xA8; at += 8) copy_pair2c(ctx, dest + at, source + at);
    g_w32(ctx, dest + 0xB0, g_u32(ctx, source + 0xB0));
    guest_call(ctx, SDK___copy, dest + REC_SHORT_JP, source + REC_SHORT_JP, 0xB);
    guest_call(ctx, SDK___copy, dest + REC_SHORT_EN, source + REC_SHORT_EN, 8);
    guest_call(ctx, SDK___copy, dest + CARDREC_ABILITIES, source + CARDREC_ABILITIES, 0x60);
    ctx->gpr[3] = dest;
}
/** 801E9D48 PSO3_GetBattleController4414_Thunk (9): return controller's
 * record-mismatch check result, using the original global accessor call. */
void port_GetBattleController4414_Thunk(CPUState* ctx)
{
    u32 controller = guest_call(ctx, PSO3_GetBattleController4414_8022B82C);
    guest_call(ctx, PSO3_Record_CheckMismatch, controller);
}

/** 801EA254 PSO3_Battle_CheckPlayerMayActNow (52): r3=player object;
 * check other same-group players, with own flag fallback if any peers exist. */
void port_Battle_CheckPlayerMayActNow(CPUState* ctx)
{
    u32 obj = ctx->gpr[3], peers = 0, result = 0;
    for (u32 seat = 0; seat < 4; ++seat) {
        u32 other = guest_call(ctx, PSO3_Battle_GetPlayerObj_801EC080, seat);
        if (!other || (s32)seat == g_s16(ctx, obj + BATTLE_SEAT)) continue;
        u32 group = guest_call(ctx, REQUEST_VF2C(other, 0x44), other);
        if (guest_call(ctx, REQUEST_VF2C(obj, 0x44), obj) != group) continue;
        ++peers;
        if (guest_call(ctx, PSO3_Battle_PlayerMayActNow_801EBF54, other, 0xFFFFFFFFu, 0)) { result = 1; break; }
    }
    if (!result && peers) result = guest_call(ctx, PSO3_Object_Get78Bit1_801EB398, obj) != 0;
    ctx->gpr[3] = result;
}

/** 801EA624 PSO3_Battle_AllPlayersFlag8 (56): r3=seat or negative=all;
 * mode-dependent flag8 gate. Missing players are permissive, inactive skipped. */
void port_Battle_AllPlayersFlag8(CPUState* ctx)
{
    s32 seat = (s32)ctx->gpr[3], mode = g_s8(ctx, GAME_BATTLE_MODE_BYTE);
    u32 result = 1;
    if (mode < 1) result = 0;
    else if (mode == 1) {
        if (seat < 0) {
            for (u32 i = 0; i < 4; ++i) {
                if (!guest_call(ctx, PSO3_Battle_IsPlayerActive_801EB9E4, i)) continue;
                if (!guest_call(ctx, PSO3_Battle_GetPlayerBlock38_8022C75C, (u32)(s32)(s16)i)) continue;
                u32 block = guest_call(ctx, PSO3_Battle_GetPlayerBlock38_8022C75C, (u32)(s32)(s16)i);
                if (!(g_u32(ctx, block + 8) & 8)) { result = 0; break; }
            }
        } else if (guest_call(ctx, PSO3_Battle_GetPlayerBlock38_8022C75C, (u32)(s32)(s16)seat)) {
            u32 block = guest_call(ctx, PSO3_Battle_GetPlayerBlock38_8022C75C, (u32)(s32)(s16)seat);
            result = (g_u32(ctx, block + 8) & 8) != 0;
        }
    }
    ctx->gpr[3] = result;
}

/** 801EB27C PSO3_TCardAeNode_QueueEntriedPacket (37): r3=node,r4=token,
 * r5=optional label; report and enqueue one of16 tokens, clearing companion slot. */
void port_TCardAeNode_QueueEntriedPacket(CPUState* ctx)
{
    u32 obj = ctx->gpr[3], token = ctx->gpr[4], label = ctx->gpr[5];
    ctx->cr &= ~0x02000000u;
    if (label) guest_call(ctx, SDK_OSReport, STR_ENTRIED_LABELED, label, token);
    else guest_call(ctx, SDK_OSReport, STR_ENTRIED_PLAIN);
    /* Queue the token (up to 16) and clear its companion slot. */
    u32 count = g_u32(ctx, obj + AENODE_COUNT);
    if ((s32)count < 16) {
        g_w32(ctx, obj + count * 4 + AENODE_COMPANIONS, 0);
        count = g_u32(ctx, obj + AENODE_COUNT);
        g_w32(ctx, obj + AENODE_COUNT, count + 1);
        ctx->gpr[3] = obj + count * 4;
        g_w32(ctx, ctx->gpr[3] + AENODE_TOKENS, token);
    }
}

/** 801EB8E8 PSO3_Battle_GetTeamHandCardAt (38): r3=battle,r4=team-hand
 * index; resolve own hand first, then same-team peers in seat order; return/null. */
void port_Battle_GetTeamHandCardAt(CPUState* ctx)
{
    u32 battle = ctx->gpr[3], index = ctx->gpr[4];
    s32 seat = g_s16(ctx, battle + BATTLE_SEAT);
    u32 own = battle + (u32)seat * PLAYER_BLOCK_STRIDE, count = g_u32(ctx, own + PBLK_HAND_COUNT);
    if ((s32)count > (s32)index) { ctx->gpr[3] = own + PBLK_HAND + index * HAND_ENTRY_SIZE; return; }
    /* Index runs past our hand: continue into same-team peers' hands in seat order. */
    u32 remaining = index - count, team = g_u32(ctx, own + PBLK_TEAM);
    for (u32 i = 0; i < 4; ++i) {
        if ((s32)i == seat) continue;
        u32 player = battle + i * PLAYER_BLOCK_STRIDE;
        if (g_u32(ctx, player + PBLK_TEAM) != team) continue;
        count = g_u32(ctx, player + PBLK_HAND_COUNT);
        if ((s32)count > (s32)remaining) { ctx->gpr[3] = player + PBLK_HAND + remaining * HAND_ENTRY_SIZE; return; }
        remaining -= count;
        if ((s32)remaining < 0) break;
    }
    ctx->gpr[3] = 0;
}
/** 801EB980 PSO3_Battle_TeamHandCount (25): r3=battle;
 * sum four matching-team hand counts using the current-team accessor. */
void port_Battle_TeamHandCount(CPUState* ctx)
{
    u32 battle = ctx->gpr[3], team = guest_call(ctx, PSO3_Battle_GetPlayerTeam_801EF394, battle, 0xFFFFFFFFu), sum = 0;
    for (u32 i = 0; i < 4; ++i) {
        u32 player = battle + i * PLAYER_BLOCK_STRIDE;
        if (g_u32(ctx, player + PBLK_TEAM) == team) sum += g_u32(ctx, player + PBLK_HAND_COUNT);
    }
    ctx->gpr[3] = sum;
}

/** 801EBA58 PSO3_AssistList_ReadForPhase (112): r3=seat;
 * test assist phase restrictions, including same-team-only phase4 targeting. */
void port_AssistList_ReadForPhase(CPUState* ctx)
{
    /* Effect codes 0x11/0x12/0x14 block in phases 2/3/5; 0x13 blocks in phase 4. */
    s32 count = (s32)guest_call(ctx, PSO3_AssistList_GetCountGlobal_8022BAE8, (u32)(s32)(s16)ctx->gpr[3]);
    for (s32 i = 0; i < count; ++i) {
        u32 code = guest_call(ctx, PSO3_AssistList_GetEffectCodeAtGlobal_8022BAC0, (u32)i), phase = g_u8(ctx, GAME_BATTLE_PHASE_BYTE);
        if ((code == 0x11 && phase == 2) || (code == 0x12 && phase == 3) ||
            (code == 0x14 && phase == 5)) { ctx->gpr[3] = 1; return; }
        if (code == 0x13 && phase == 4) {
            u32 state = guest_call(ctx, PSO3_Battle_GetStateBlockIfPhase4);
            if (!state || (s32)guest_call(ctx, PSO3_Battle_GetRuleByte5, state) < 1) { ctx->gpr[3] = 1; return; }
        }
    }
    u32 result = 0;
    if (g_u8(ctx, GAME_BATTLE_PHASE_BYTE) == 4) {
        u32 state = guest_call(ctx, PSO3_Battle_GetStateBlockIfPhase4);
        if (state && (s32)guest_call(ctx, PSO3_Battle_GetRuleByte5, state) >= 1) {
            state = guest_call(ctx, PSO3_Battle_GetStateBlockIfPhase4);
            if (state) {
                s32 owner = (s16)guest_call(ctx, PSO3_CardHandle_GetPlayerIndex_80230910, (u32)g_s16(ctx, state + 4));
                if (owner == -1) result = 1;
                else {
                    u32 team = guest_call(ctx, PSO3_TCardRuler_Get24, g_u32(ctx, G_PLAYER_TABLE + (u32)owner * 4));
                    result = 1;
                    for (u32 i = 0; i < 36; ++i) {
                        s32 handle = g_s16(ctx, state + 8 + i * 2);
                        if (handle == -1) break;
                        owner = (s16)guest_call(ctx, PSO3_CardHandle_GetPlayerIndex_80230910, (u32)handle);
                        if (owner == -1) continue;
                        u32 other = guest_call(ctx, PSO3_TCardRuler_Get24,
                            g_u32(ctx, G_PLAYER_TABLE + (u32)owner * 4));
                        if (other != team) { result = 0; break; }
                    }
                }
            }
        }
    }
    ctx->gpr[3] = result;
}
/** 801EBC18 PSO3_AssistList_ReadForPhase_Thunk (9): r3=battle;
 * forward signed seat to the assist-phase predicate. */
void port_AssistList_ReadForPhase_Thunk(CPUState* ctx)
{
    guest_call(ctx, PSO3_AssistList_ReadForPhase, (u32)g_s16(ctx, ctx->gpr[3] + BATTLE_SEAT));
}

/** 801EC0AC PSO3_TCardPlayerSub_ResetPhaseTimers (32): r3=player,r4=optional
 * notify object; copy active phase header, run virtual transition, reset timers. */
void port_TCardPlayerSub_ResetPhaseTimers(CPUState* ctx)
{
    u32 obj = ctx->gpr[3], notify = ctx->gpr[4];
    guest_call(ctx, PSO3_BattlePlayer_Set21C, obj, 1);
    u32 record = guest_call(ctx, PSO3_ActionList_GetActiveRecord_801E5F24, obj), value = g_u32(ctx, record);
    record = guest_call(ctx, PSO3_ActionList_GetActiveField194_801E5E20, obj); g_w32(ctx, record, value);
    guest_call(ctx, REQUEST_VF2C(obj, 0xC), obj);
    if (notify) guest_call(ctx, PSO3_Object_Set4One, notify);
    guest_call(ctx, PSO3_TCardRuler_PhaseTimerReset, obj + PLAYER_PHASE_TIMER_A); guest_call(ctx, PSO3_TCardRuler_PhaseTimerReset, obj + PLAYER_PHASE_TIMER_B);
}
