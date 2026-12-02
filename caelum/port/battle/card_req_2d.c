/* Battle batch 2d: grid/movement requests and battle figure/UI services.
 * Original PAL semantics on guest memory. Rendering, sounds and request calls
 * have host side effects; use recorded replay gates, not cold random calls. */
#include "port.h"
#include "leafops.h"
#define VF2D(obj, slot) g_u32(ctx, g_u32(ctx, (obj) + 8) + (slot))
enum { GRID_X = 0x20, GRID_Y = 0x24, PLAYER_STRIDE2D = 0x175C };

/* Object vtable: every game object keeps its vtable pointer at +8 (VF2D reads it).
 * Slot offsets used through VF2D / direct vtable reads in this file. */
enum {
    OBJ_VTABLE = 0x88,            /* figure / icon objects: vtable pointer */
    REQ_VF_START = 8,             /* TCardPlayerSub vtable slot: start */
    REQ_VF_GET_MODE = 0x14,       /* request vtable slot: returns the request mode (7 = display) */
    REQ_VF_GET_CONTROLLER = 0x58, /* request vtable slot: returns the battle controller */
    ICON_VF_GET_SCREEN_POS = 0x14,/* icon vtable slot: screen position into out buffer */
    ICON_VF_GET_TARGET_ALT = 0xC, /* icon vtable slot: target point (select != 0) */
    ICON_VF_GET_TARGET = 0x10,    /* icon vtable slot: target point (select == 0) */
    ICON_VF_NOTIFY = 0x3C,        /* icon vtable slot: notify with one argument */
    FIGURE_VF_EVENT = 0x40        /* figure vtable slot: handle battle event */
};
/* Request (move / set card) object fields. */
enum {
    REQ_CURSOR_XY_PTR = 0x34,     /* grid request: cursor world position (3 x f32) */
    REQ_SET_MODE = 0x28,          /* set-card request: step (3 = ready) */
    REQ_SET_HANDLE = 0x2C,        /* set-card request: s16 card handle; move request: path source handle */
    REQ_MOVE_COST = 0x30,         /* move request: cost computed by MarkPathAndCost */
    REQ_MOVE_DEST_A = 0x14,       /* move request: destination id (negative = none) */
    REQ_MOVE_DEST_B = 0x18        /* move request: destination id (negative = none) */
};
/* Board / player-data cell and display values. */
enum {
    CELL_FLAGS = 8,               /* board cell flag byte offset */
    CELL_FLAG_CURSOR = 0x80,      /* cursor cell usable */
    DISPLAY_FLAG_ACTIVE_SEAT = 0x200,
    DISPLAY_FLAGS_MODE7 = 0x00080040,
    PLAYER_DATA_POINTS = 0xC      /* player data: remaining move / set cost points */
};
/* Action queue (records of 0x15C bytes). */
enum {
    ACTQ_RECORDS = 0x24,          /* pointer to the record array */
    ACTQ_COUNT = 0x28,            /* s32 record count */
    ACTQ_REVISION = 8,            /* u32 revision counter */
    ACTQ_CAPACITY = 128,
    ACTREC_SIZE = 0x15C,
    ACTREC_KIND = 0,              /* u32 action kind */
    ACTQ_BATTLE_COUNT = 0x3120,   /* battle context queue: s32 action count */
    ACTQ_BATTLE_FIRST = 0x30      /* battle context queue: first action record */
};
/* Figure fields. */
enum {
    FIG_REACTION = 0xB8,          /* claw figure: u16 reaction state */
    FIG_POS = 0x174,              /* claw figure: position vector */
    FIG_HURT_TIMER = 0x558,       /* claw figure: cached hurt timer */
    DICE_VTABLE_PTR = 0x88,       /* dice frame: vtable pointer */
    DICE_AUX_RECORD = 0xE4        /* dice frame: auxiliary record */
};
/* Names shared with the other port files (same class, same value). */
enum {
    CL_PENDING_FN = 0x68,         /* TCardPlayerSub: nonzero = table function already run once */
    ACTREC_CELL_X = 0x70,         /* active action record: chosen cell x */
    ACTREC_CELL_Y = 0x74,         /* active action record: chosen cell y */
    DEF_ACTION_SLOTS = 0x220,     /* active action record: slot table base */
    HUMOR_PLAYER_SLOT = 0x538,    /* TCFigureHumor: slot number of the player it drives */
    HUMOR_PLAYER_LINK = 0x14,     /* TCFigureHumor: the player object it drives */
    HUMOR_INIT_FLAGS = 0x53C,     /* TCFigureHumor: flags passed to InitDisplayHP; high half 2 = large display */
    FIGURE_MARKER_STATE = 0x4F8,  /* figure: player-marker state sub-object */
    FIGURE_MARKER_PARTICLE = 0x504, /* figure: player-marker particle sub-object */
    AREC_FLAGS = 0x154,           /* action record: u32 flags */
    AREC_COND = 0x150,            /* action record: s8 condition code */
    AREC_CARD = 0x58,             /* action record: s16 card the list is sorted by */
    AREC_SET_CARD = 0xF0,         /* action record: s16 set card, -1 = none */
    AREC_HANDLE = 0xC,            /* action record: s16 acting card handle (-1 = none) */
    HOST_SLOT_FLAGS_IN = 0x66F0,  /* battle context: per seat (stride 0x40) x 16: extra flag bits merged into the state */
    HOST_SLOT_CARDS_B = 0x5B90,   /* battle context: per player (stride 0x80): 0x20 second slot objects */
    HOST_SLOT_CARDS = 0x5910,     /* battle context: per player (stride 0x80): 0x20 slot card object pointers */
    HOST_STACK_COUNT = 0x5DF4,    /* battle context: s32[5] card count of each card stack */
    HOST_STACK_CARDS = 0x5E1C,    /* battle context: per stack (stride 0x104): card object pointers */
    HOST_LIST_C = 0x66E8          /* battle context: child list */
};
/* Constants. */
#define CLAW_SE_HURT   0x40038F10u /* sound effect: claw hurt */
#define CLAW_SE_DEFEAT 0x40038F31u /* sound effect: claw defeat */
#define VTABLE_DICE_FRAME G_VTABLE_DICE_FRAME /* TCAeFrmDice vtable */
#define SKIP_FP_NONE   0xFFFFFFFFu /* -1: all / none argument */
static void set_fpr_single(CPUState* ctx, unsigned reg, f64 value)
{
    ctx->fpr[reg] = (f64)(f32)value; ctx->ps1[reg] = ctx->fpr[reg];
}
static void restore2d(CPUState* ctx, unsigned reg, f64 scalar, f64 paired)
{
    union { f32 f; u32 u; } p = {(f32)paired};
    if (!(p.u & 0x7F800000u) && (p.u & 0x7FFFFFu)) p.u = 0;
    ctx->fpr[reg] = scalar; ctx->ps1[reg] = p.f;
}

/** 801EC12C PSO3_TCardPlayerSub_StartOnceIfNoPending (33): r3=player;
 * refresh records and call virtual start only once when no kind2 pending; bool. */
void port_TCardPlayerSub_StartOnceIfNoPending(CPUState* ctx)
{
    u32 obj = ctx->gpr[3], result = 0;
    /* refresh the player's records, then start it once if nothing is pending */
    guest_call(ctx, PSO3_BattlePlayer_Set21C, obj, 1);
    guest_call(ctx, PSO3_ActionList_GetActiveRecord_801E5F24, obj); guest_call(ctx, PSO3_ActionList_GetActiveRecord_801E5F24, obj);
    if (!guest_call(ctx, PSO3_List_FindLastKind2_801E58CC, obj) && !g_u32(ctx, obj + CL_PENDING_FN)) {
        guest_call(ctx, VF2D(obj, REQ_VF_START), obj); g_w32(ctx, obj + CL_PENDING_FN, 1); result = 1;
    }
    ctx->gpr[3] = result;
}
/** 801EC9A8 PSO3_Card_HasBlockingCondition (31): r3=positive card ID;
 * test special IDs, then aggregate condition mask0ff80400; returns bool. */
void port_Card_HasBlockingCondition(CPUState* ctx)
{
    u32 id = ctx->gpr[3], result = 0;
    if ((s32)id > 0) {
        if (guest_call(ctx, PSO3_Card_IsSpecialId, id) || guest_call(ctx, PSO3_Card_IsId7d, id)) result = 1;
        else result = (guest_call(ctx, PSO3_Table_OrMasksById, id) & 0x0FF80400u) != 0;
    }
    ctx->gpr[3] = result;
}
/** 801EEDE4 PSO3_Battle_RefreshAllPlayers (19): refresh each present seat. */
void port_Battle_RefreshAllPlayers(CPUState* ctx)
{
    for (u32 i = 0; i < 4; ++i) {
        u32 player = guest_call(ctx, PSO3_Battle_GetPlayerObj_801EC080, i);
        if (player) guest_call(ctx, PSO3_BattlePlayer_Set21C, player, 1);
    }
}

/** 801F0B30 PSO3_TMapGrid16_AdjustCardDisplayFlags (32): r3=request,
 * r4=seat,r5=flags; mark active seat and request-mode7 display flags. */
void port_TMapGrid16_AdjustCardDisplayFlags(CPUState* ctx)
{
    u32 request = ctx->gpr[3], seat = ctx->gpr[4], flags = ctx->gpr[5];
    u32 active = guest_call(ctx, PSO3_ActionList_FindActive, request);
    if ((s32)seat == (s16)guest_call(ctx, PSO3_Card_GetSeatIndex_801DD2DC, active))
        g_w32(ctx, flags, g_u32(ctx, flags) | DISPLAY_FLAG_ACTIVE_SEAT);
    active = guest_call(ctx, PSO3_ActionList_FindActive, request);
    /* mode 7 requests add the display flags */
    if (guest_call(ctx, VF2D(active, REQ_VF_GET_MODE), active) == 7)
        g_w32(ctx, flags, g_u32(ctx, flags) | DISPLAY_FLAGS_MODE7);
}
/** 801F0DC8 PSO3_TMapGrid16_FlagCursorCell (25): r3=grid request,r4=board;
 * set cell80 for usable cursor location. */
void port_TMapGrid16_FlagCursorCell(CPUState* ctx)
{
    u32 grid = ctx->gpr[3], board = ctx->gpr[4];
    if (guest_call(ctx, PSO3_TMapGrid16_IsCellUsable, grid, g_u32(ctx, grid + GRID_X), g_u32(ctx, grid + GRID_Y), 0)) {
        u32 cell = board + g_u32(ctx, grid + GRID_Y) * 16 + g_u32(ctx, grid + GRID_X);
        ctx->gpr[3] = cell; g_w8(ctx, cell + CELL_FLAGS, g_u8(ctx, cell + CELL_FLAGS) | CELL_FLAG_CURSOR);
    }
}
/** 801F0E2C PSO3_TMapGrid16_IsCellUsable (44): r3=request,r4=x,r5=y,
 * r6=loose flag; return bit1 for loose mode, otherwise11/03 cell combinations. */
void port_TMapGrid16_IsCellUsable(CPUState* ctx)
{
    u32 grid = ctx->gpr[3], x = ctx->gpr[4], y = ctx->gpr[5], loose = ctx->gpr[6];
    u32 result = 0;
    if ((s32)x >= 0 && (s32)y >= 0 && (s32)x < 16 && (s32)y < 16) {
        u32 board = guest_call(ctx, PSO3_ActionList_FindActive_Thunk, grid), cell = g_u8(ctx, board + x + y * 16 + 8);
        result = loose ? (cell & 1) != 0 : (cell & 0x11) == 0x11 || (cell & 3) == 3;
    }
    ctx->gpr[3] = result;
}

/** 801F0F24 PSO3_TMapGrid16_RenderDirectionArrows (127): r3=grid;
 * project cursor, save Ninja state and draw four availability-colored arrows
 * in north/south/west/east order; restore matrix and paired FPR state. */
void port_TMapGrid16_RenderDirectionArrows(CPUState* ctx)
{
    u32 grid = ctx->gpr[3], sp = port_frame_enter(ctx, 0x70);
    f64 saved[3] = {ctx->fpr[29],ctx->fpr[30],ctx->fpr[31]};
    f64 paired[3] = {ctx->ps1[29],ctx->ps1[30],ctx->ps1[31]};
    u32 active = guest_call(ctx, PSO3_ActionList_FindActive, grid); guest_call(ctx, PSO3_Obj_Get61A0_80158288, active);
    if (guest_call(ctx, PSO3_Battle_ProjectToScreen, sp + 8, grid + REQ_CURSOR_XY_PTR, 0)) {
        guest_call(ctx, PSO3_NjStateSave_Ctor_8022199C, sp + 0x14);
        g_w32(ctx, G_NJ_RENDER_MODE, g_u32(ctx, G_NJ_RENDER_MODE) | 0x400);
        set_fpr_single(ctx, 31, g_f32(ctx, sp + 8)); set_fpr_single(ctx, 30, g_f32(ctx, sp + 0xC));
        set_fpr_single(ctx, 29, g_f32(ctx, sp + 0x10));
        active = guest_call(ctx, PSO3_ActionList_FindActive, grid);
        u32 seat = (u32)(s32)(s16)guest_call(ctx, PSO3_Card_GetSeatIndex_801DD2DC, active);
        const s32 dx[4] = {0,0,-1,1}, dy[4] = {-1,1,0,0};
        const u32 yaw[3] = {0xFFFFC000u,0x4000u,0x8000u};
        for (u32 d = 0; d < 4; ++d) {
            guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
            set_fpr_single(ctx, 0, g_f32(ctx, GUEST_R2 - 0x4780)); /* f32 15.0: arrow offset from cursor */
            ctx->fpr[1] = ctx->fpr[31]; ctx->fpr[2] = ctx->fpr[30]; ctx->fpr[3] = ctx->fpr[29];
            if (d == 0) set_fpr_single(ctx, 3, ctx->fpr[29] + ctx->fpr[0]);
            if (d == 1) set_fpr_single(ctx, 3, ctx->fpr[29] - ctx->fpr[0]);
            if (d == 2) set_fpr_single(ctx, 1, ctx->fpr[31] - ctx->fpr[0]);
            if (d == 3) set_fpr_single(ctx, 1, ctx->fpr[31] + ctx->fpr[0]);
            guest_call(ctx, PSO3_Nj_TranslateM_80387CA8, 0);
            if (d < 3) guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, yaw[d]);
            u32 usable = guest_call(ctx, PSO3_TMapGrid16_IsCellUsable, grid,
                g_u32(ctx, grid + GRID_X) + (u32)dx[d], g_u32(ctx, grid + GRID_Y) + (u32)dy[d], 0);
            guest_call(ctx, PSO3_CardModTex_DrawFujiyajiLogo, usable == 0, seat);
            guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
        }
        guest_call(ctx, PSO3_NjStateSave_Dtor_80221934, sp + 0x14, 0xFFFFFFFFu);
    }
    for (u32 r = 29; r <= 31; ++r) restore2d(ctx, r, saved[r-29], paired[r-29]);
    port_frame_leave(ctx, 0x70);
}

/** 801F1D88 PSO3_CardReq_MoveCard_DeductMoveCost (23): r3=request,
 * r4=player data; subtract positive move cost for active seat (no clamp). */
void port_CardReq_MoveCard_DeductMoveCost(CPUState* ctx)
{
    u32 request = ctx->gpr[3], player = ctx->gpr[4];
    u32 active = guest_call(ctx, PSO3_ActionList_FindActive, request);
    if (g_s32(ctx, player) == (s16)guest_call(ctx, PSO3_Card_GetSeatIndex_801DD2DC, active)) {
        u32 cost = g_u32(ctx, request + REQ_MOVE_COST); ctx->gpr[3] = cost;
        if ((s32)cost > 0) g_w32(ctx, player + PLAYER_DATA_POINTS, g_u32(ctx, player + PLAYER_DATA_POINTS) - cost);
    }
}
/** 801F2204 PSO3_CardReq_MoveCard_MarkPathAndCost (53): r3=request,
 * r4=output; derive active map/source/controller and mark path, storing cost30. */
void port_CardReq_MoveCard_MarkPathAndCost(CPUState* ctx)
{
    u32 obj = ctx->gpr[3], output = ctx->gpr[4]; g_w32(ctx, obj + REQ_MOVE_COST, 0);
    /* nothing to mark without both destination ids */
    if (g_s32(ctx, obj + REQ_MOVE_DEST_B) < 0 || g_s32(ctx, obj + REQ_MOVE_DEST_A) < 0) return;
    u32 record = guest_call(ctx, PSO3_ActionList_GetActiveField194_801E5E20, obj), a = g_u32(ctx, record + ACTREC_CELL_X);
    record = guest_call(ctx, PSO3_ActionList_GetActiveField194_801E5E20, obj); u32 b = g_u32(ctx, record + ACTREC_CELL_Y);
    u32 card = guest_call(ctx, PSO3_ActionPool_FindCard, obj, g_u32(ctx, obj + REQ_MOVE_DEST_B), g_u32(ctx, obj + REQ_MOVE_DEST_A));
    u32 controller = guest_call(ctx, VF2D(obj, REQ_VF_GET_CONTROLLER), obj);
    u32 active = guest_call(ctx, PSO3_ActionList_FindActive, obj), active_again = guest_call(ctx, PSO3_ActionList_FindActive, obj);
    u32 field = guest_call(ctx, PSO3_Battle_GetPlayerField234, active_again, SKIP_FP_NONE);
    u32 cost = guest_call(ctx, PSO3_CardReq_MoveCard_MarkPathCells, g_u32(ctx, obj + REQ_SET_HANDLE), card, a, b, field, output, active + DEF_ACTION_SLOTS, controller);
    g_w32(ctx, obj + REQ_MOVE_COST, cost);
}
/* CardSlotRec fields (named in readability round 3). */
enum {
    CREC_FLAGS = 0xC,   /* u32 flags, bit 0 = usable (cursor flag) */
};

/** 801F2824 PSO3_CardReq_ReInitCard_FlagCursorCard (23): r3=request,
 * r4=card record; flag selected active-seat card when its enable byte is nonzero. */
void port_CardReq_ReInitCard_FlagCursorCard(CPUState* ctx)
{
    u32 request = ctx->gpr[3], card = ctx->gpr[4];
    u32 active = guest_call(ctx, PSO3_ActionList_FindActive, request);
    if (g_s8(ctx, card) == (s16)guest_call(ctx, PSO3_Card_GetSeatIndex_801DD2DC, active) && g_s8(ctx, card + 1))
        g_w32(ctx, card + CREC_FLAGS, g_u32(ctx, card + CREC_FLAGS) | 1); /* cursor flag */
}

/** 801F3284 PSO3_CardReq_SetCard_DeductSetCost (38): r3=request,r4=player;
 * deduct valid active-seat set cost, clamping remainder at0. */
void port_CardReq_SetCard_DeductSetCost(CPUState* ctx)
{
    u32 obj = ctx->gpr[3], player = ctx->gpr[4], active = guest_call(ctx, PSO3_ActionList_FindActive, obj);
    s32 seat = (s16)guest_call(ctx, PSO3_Card_GetSeatIndex_801DD2DC, active);
    u32 player_seat = g_u32(ctx, player);
    if ((s32)player_seat != seat || g_u32(ctx, obj + REQ_SET_MODE) != 3) return;
    s32 handle = g_s16(ctx, obj + REQ_SET_HANDLE);
    if (handle == -1) return;
    u32 controller = guest_call(ctx, VF2D(obj, REQ_VF_GET_CONTROLLER), obj);
    u32 cost = guest_call(ctx, PSO3_Card_ComputeSetCost, controller, (u32)(s32)(s16)player_seat, (u32)handle);
    if ((s32)cost >= 0) {
        u32 left = g_u32(ctx, player + PLAYER_DATA_POINTS) - cost;
        g_w32(ctx, player + PLAYER_DATA_POINTS, (s32)left < 0 ? 0 : left);
    }
}
/** 801F37FC PSO3_CardReq_SetCard_MarkValidSetSquares (27): r3=request,
 * r4=board; derive team/controller and mark valid cells with flag10. */
void port_CardReq_SetCard_MarkValidSetSquares(CPUState* ctx)
{
    u32 obj = ctx->gpr[3], board = ctx->gpr[4], controller = guest_call(ctx, VF2D(obj, REQ_VF_GET_CONTROLLER), obj);
    u32 active = guest_call(ctx, PSO3_ActionList_FindActive, obj);
    u32 team = guest_call(ctx, PSO3_Battle_GetPlayerTeam_801EF394, active, SKIP_FP_NONE);
    guest_call(ctx, PSO3_Board_MarkValidSetSquares, g_u32(ctx, obj + REQ_SET_MODE), (u32)g_s16(ctx, obj + REQ_SET_HANDLE), team, board, 0x10, controller);
}

static void cached_timer2d(CPUState* ctx, u32 sp, s32 ready, s32 timer, s32 input)
{
    if (!g_s8(ctx, SMALL_DATA(ready))) {
        set_fpr_single(ctx, 0, g_f32(ctx, SMALL_DATA(input))); g_w8(ctx, SMALL_DATA(ready), 1);
        lf_fctiw(ctx, 0, 0, 1);
        u64 bits = lf_f64bits(ctx->fpr[0]);
        g_w32(ctx, sp + 8, (u32)(bits >> 32)); g_w32(ctx, sp + 0xC, (u32)bits);
        g_w32(ctx, SMALL_DATA(timer), g_u32(ctx, sp + 0xC));
    }
}
/** 801F7F24 PSO3_TCFigureClaw_OnActionFlags (92): r3=figure,r4=flags;
 * apply ordered reaction states, sounds and cached hurt timers; returns0. */
void port_TCFigureClaw_OnActionFlags(CPUState* ctx)
{
    u32 obj = ctx->gpr[3], flags = ctx->gpr[4], sp = port_frame_enter(ctx, 0x20);
    if (flags & 1) g_w16(ctx, obj + FIG_REACTION, 0);
    if (flags & 2) g_w16(ctx, obj + FIG_REACTION, 1);
    if (flags & 8) g_w16(ctx, obj + FIG_REACTION, 1);
    if (flags & 0x10) {
        guest_call(ctx, PSO3_SE_Play_80130608, CLAW_SE_HURT, obj + FIG_POS, 0, 0);
        g_w16(ctx, obj + FIG_REACTION, 2); cached_timer2d(ctx, sp, -0x482C, -0x4830, -0x7000);
        g_w32(ctx, obj + FIG_HURT_TIMER, g_u32(ctx, G_TCFIGURE_CLAW_HURT_TIMER_A));
    }
    if (flags & 0x400) {
        guest_call(ctx, PSO3_SE_Play_80130608, CLAW_SE_HURT, obj + FIG_POS, 0, 0);
        g_w16(ctx, obj + FIG_REACTION, 2); cached_timer2d(ctx, sp, -0x4824, -0x4828, -0x4848);
        g_w32(ctx, obj + FIG_HURT_TIMER, g_u32(ctx, G_TCFIGURE_CLAW_HURT_TIMER_B));
    }
    if (flags & 4) g_w16(ctx, obj + FIG_REACTION, 1);
    if (flags & 0x20) {
        guest_call(ctx, PSO3_SE_Play_80130608, CLAW_SE_DEFEAT, obj + FIG_POS, 0, 0); g_w16(ctx, obj + FIG_REACTION, 3);
    }
    if (flags & 0x40) {
        guest_call(ctx, PSO3_SE_Play_80130608, CLAW_SE_DEFEAT, obj + FIG_POS, 0, 0); g_w16(ctx, obj + FIG_REACTION, 4);
    }
    ctx->gpr[3] = 0; port_frame_leave(ctx, 0x20);
}

/** 802005B8 PSO3_TCFigureHumor_OnActionFlags (116): r3=figure,r4=flags;
 * validate associated player then apply every flagged reaction in original
 * priority/order, including sounds and guard effects. Returns-1 invalid,0 valid. */
void port_TCFigureHumor_OnActionFlags(CPUState* ctx)
{
    u32 obj = ctx->gpr[3], flags = ctx->gpr[4];
    u32 player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, g_u32(ctx, obj + HUMOR_PLAYER_SLOT));
    if (!player || g_u32(ctx, obj + HUMOR_PLAYER_LINK) != player) { ctx->gpr[3] = 0xFFFFFFFFu; return; }
    if (flags & 0xC0000) guest_call(ctx, PSO3_TCFigureHumor_ApplyAction, player, flags & 0x40000 ? 0x14 : 0x15);
    else if (flags & 1) guest_call(ctx, PSO3_TCFigureHumor_ApplyAction, player, 1);
    if (flags & 2) guest_call(ctx, PSO3_TCFigureHumor_ApplyAction, player, 2);
    if (flags & 8) guest_call(ctx, PSO3_TCFigureHumor_ApplyAction, player, 2);
    if (flags & 0x10) {
        if ((s16)guest_call(ctx, PSO3_Object_GetSignedHalf326, player) != 9) guest_call(ctx, PSO3_TCFigureHumor_ApplyAction, player, 5);
        g_w32(ctx, obj + 0x550, 1);
    }
    if (flags & 4) guest_call(ctx, PSO3_TCFigureHumor_ApplyAction, player, 4);
    if (flags & 0x20) {
        int alternate = (flags & 0x4000) != 0;
        guest_call(ctx, PSO3_TCFigureHumor_ApplyAction, player, alternate ? 0xE : 0xD);
        guest_call(ctx, PSO3_TCFigureCreatureBase_PlaySeAtPos, obj, alternate ? 0x40009913u : 0x40009912u, 0);
    }
    if (flags & 0x40) guest_call(ctx, PSO3_TCFigureHumor_ApplyAction, player, 0xF);
    if (flags & 0x1000) guest_call(ctx, PSO3_TCFigureHumor_ApplyAction, player, 0xA);
    if ((flags & 0x400) && (g_u32(ctx, obj + HUMOR_INIT_FLAGS) >> 16) != 2 &&
        (s16)guest_call(ctx, PSO3_Object_GetSignedHalf326, player) != 9) guest_call(ctx, PSO3_TCFigureHumor_ApplyAction, player, 8);
    if (flags & 0x2000) {
        guest_call(ctx, PSO3_TCFigureCreatureBase_CreateGuardEffect, obj); guest_call(ctx, PSO3_TCFigureCreatureBase_PlaySeAtPos, obj, 0x40018A1Eu, 0);
    }
    ctx->gpr[3] = 0;
}

/** 8020C4A8 PSO3_TCFigureCreatureBase_UpdateGroundEffectFlags (66): r3=figure;
 * probe elevated position, rebuild floor-effect flags and direction vectors. */
void port_TCFigureCreatureBase_UpdateGroundEffectFlags(CPUState* ctx)
{
    u32 obj = ctx->gpr[3], sp = port_frame_enter(ctx, 0x30);
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + 8, obj + FIG_POS);
    set_fpr_single(ctx, 1, g_f32(ctx, sp + 0xC));
    set_fpr_single(ctx, 0, ctx->fpr[1] + g_f32(ctx, GUEST_R2 - 0x4414));
    g_w32(ctx, sp + 0xC, lf_f32bits((f32)ctx->fpr[0]));
    u32 floor = guest_call(ctx, PSO3_csnVecterUnder_Thunk_801F4240, sp + 8);
    guest_call(ctx, PSO3_TObjPlayer_ClearBits_Thunk, obj + FIGURE_MARKER_STATE);
    if (floor) {
        u32 flags = g_u32(ctx, floor);
        if (flags & 0x10) {
            guest_call(ctx, PSO3_TObjPlayer_SetBit2, obj + FIGURE_MARKER_STATE);
            guest_call(ctx, PSO3_TObjPlayer_CopyVecAt18, obj + FIGURE_MARKER_PARTICLE, g_u32(ctx, floor + 4) + 0x1C);
        }
        if ((flags & 4) && guest_call(ctx, PSO3_Scene_GetCurrentSubAlt2)) {
            guest_call(ctx, PSO3_TObjPlayer_SetBit4, obj + FIGURE_MARKER_STATE);
            guest_call(ctx, PSO3_TObjPlayer_CopyVecAt24, obj + FIGURE_MARKER_PARTICLE, g_u32(ctx, floor + 4) + 0x38);
        }
        if ((flags & 2) && guest_call(ctx, PSO3_Scene_GetCurrentSubAlt2)) {
            guest_call(ctx, PSO3_TObjPlayer_SetBit8, obj + FIGURE_MARKER_STATE);
            guest_call(ctx, PSO3_TObjPlayer_CopyVecAt24, obj + FIGURE_MARKER_PARTICLE, g_u32(ctx, floor + 4) + 0x54);
        }
        if (flags & 8) {
            u32 card = guest_call(ctx, PSO3_TCFigureCreatureBase_GetCardSlotObj_802109FC, obj, 0xFFFFFFFFu);
            u32 state = guest_call(ctx, PSO3_CardSlot_GetSubD8_80144FA0, card);
            if (!(g_u32(ctx, state + 0x28) & 0x20000)) guest_call(ctx, PSO3_TObjPlayer_SetBit10, obj + FIGURE_MARKER_STATE);
        }
    }
    port_frame_leave(ctx, 0x30);
}

/** 802147C8 PSO3_TCAeFrmDice_Create (20): r3/r4=constructor args;
 * allocate f4-byte dice frame and construct it; returns object/null. */
void port_TCAeFrmDice_Create(CPUState* ctx)
{
    u32 a = ctx->gpr[3], b = ctx->gpr[4], obj = guest_call(ctx, PSO3_SysAlloc_8002C654, 0xF4);
    if (obj) guest_call(ctx, PSO3_TCAeFrmDice_Ctor, obj, a, b);
    else ctx->gpr[3] = 0;
}
/** 80214E3C PSO3_TCAeFrmDice_Dtor (26): r3=frame,r4=delete flag;
 * destroy auxiliary record and frame base, optionally free, return object. */
void port_TCAeFrmDice_Dtor(CPUState* ctx)
{
    u32 obj = ctx->gpr[3], flag = ctx->gpr[4];
    if (obj) {
        g_w32(ctx, obj + DICE_VTABLE_PTR, VTABLE_DICE_FRAME);
        guest_call(ctx, PSO3_SysFree_Thunk23_80214764, obj + DICE_AUX_RECORD, 0xFFFFFFFFu);
        guest_call(ctx, PSO3_TCAeFrm_Dtor, obj, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_SysFree_8002C634, obj);
    }
    ctx->gpr[3] = obj;
}
/* TCAeFrmDice fields (named in readability round 3). */
enum {
    DICE_FACE = 0xD8,   /* s32 shown dice face (-1 = none) */
    DICE_HELD = 0xE0,   /* u32 1 while the dice slot is held */
};

/** 80214EA4 PSO3_TCAeFrmDice_Ctor (29): r3=object,r4/r5=base args;
 * construct named dice frame and its auxiliary record, return object. */
void port_TCAeFrmDice_Ctor(CPUState* ctx)
{
    u32 obj = ctx->gpr[3], a = ctx->gpr[4], b = ctx->gpr[5];
    guest_call(ctx, PSO3_TCAeFrm_Ctor, obj, a, b); g_w32(ctx, obj + DICE_VTABLE_PTR, VTABLE_DICE_FRAME);
    guest_call(ctx, PSO3_Record_Clear10, obj + DICE_AUX_RECORD);
    guest_call(ctx, PSO3_TCFrameItem_SetClassName, obj, obj, G_STR_TCAE_FRM_DICE);
    g_w32(ctx, obj + DICE_FACE, 0xFFFFFFFFu); g_w32(ctx, obj + 0xCC, 1);
    g_w32(ctx, obj + 0xDC, 0); g_w32(ctx, obj + DICE_HELD, 0); ctx->gpr[3] = obj;
}

/* CardSlotState fields (named in readability round 3). */
enum {
    SD_FLAGS = 0x24,   /* u32 slot state flags (0x2 = guarding / out of play) */
    SD_COND = 0x28,   /* u32 condition bits of the slot */
    SLOT_STATE_VAL = 0x2C,   /* s8[32] per-state-flag values, copied as 32 bytes */
};

/** 80216DDC PSO3_Card_FindBlockingForPlayer (117): r3=action queue,r4=card,
 * r5/r6=matching-handle counts,r7=flags,r8=owner relation (optional outputs).
 * Scan chained kind6 actions through the first non-chain; report blocking matches. */
void port_Card_FindBlockingForPlayer(CPUState* ctx)
{
    u32 queue = ctx->gpr[3], card = ctx->gpr[4], first_out = ctx->gpr[5], second_out = ctx->gpr[6];
    u32 flags_out = ctx->gpr[7], relation_out = ctx->gpr[8];
    if (!card || g_s16(ctx, card + 8) == -1) { ctx->gpr[3] = 0; return; }
    u32 first = 0, second = 0, aggregate = 0, relation = 0;
    for (s32 i = 0; i < g_s32(ctx, queue + ACTQ_BATTLE_COUNT); ++i) {
        u32 action = queue + ACTQ_BATTLE_FIRST + (u32)i * ACTREC_SIZE, kind = g_u32(ctx, action);
        if (kind == 5 || kind == 6) {
            u32 flags = g_u32(ctx, action + AREC_FLAGS);
            int eligible = (flags & 3) != 0;
            if (!eligible && (flags & 4)) {
                s32 code = g_s8(ctx, action + AREC_COND);
                eligible = code == 0x7E || guest_call(ctx, PSO3_Card_HasBlockingCondition, (u32)code);
            }
            if (eligible) {
                s32 handle = g_s16(ctx, card + 8); aggregate |= g_u32(ctx, action + AREC_FLAGS);
                if (g_s16(ctx, action + AREC_CARD) == handle) {
                    if (g_s16(ctx, action + AREC_SET_CARD) != -1) {
                        s32 a = (s16)guest_call(ctx, PSO3_CardHandle_GetPlayerIndex_80230910, (u32)handle);
                        s32 b = (s16)guest_call(ctx, PSO3_CardHandle_GetPlayerIndex_80230910, (u32)g_s16(ctx, action + AREC_SET_CARD));
                        relation = a == b ? 1 : 2;
                    }
                    ++second;
                }
                if (g_s16(ctx, action + AREC_HANDLE) == g_s16(ctx, card + 8)) ++first;
            }
        } else if (kind == 1) {
            s32 handle = g_s16(ctx, card + 8); aggregate |= g_u32(ctx, action + AREC_FLAGS);
            if (g_s16(ctx, action + AREC_CARD) == handle) ++second;
            if (g_s16(ctx, action + AREC_HANDLE) == handle) ++first;
        }
        if (kind != 6) break;
    }
    if (relation_out) g_w32(ctx, relation_out, relation);
    if (first_out) g_w32(ctx, first_out, first);
    if (second_out) g_w32(ctx, second_out, second);
    if (flags_out) g_w32(ctx, flags_out, aggregate);
    ctx->gpr[3] = first != 0 || second != 0;
}

static void snapshot_slot2d(CPUState* ctx, u32 destination, u32 card)
{
    if (card && g_u8(ctx, card + 2) != 1) {
        g_w32(ctx, destination + 8, g_u32(ctx, card + SD_FLAGS));
        g_w32(ctx, destination + 0xC, g_u32(ctx, card + SD_COND));
        g_w8(ctx, destination + 4, g_u8(ctx, card + 0x20));
        for (u32 i = 0; i < 4; ++i) g_w8(ctx, destination + i, g_u8(ctx, card + 0x1C + i));
        for (u32 i = 0; i < 32; ++i) g_w8(ctx, destination + 0x10 + i, g_u8(ctx, card + SLOT_STATE_VAL + i));
    }
    if (!card || g_u8(ctx, card + 2) == 1)
        g_w32(ctx, destination + 8, g_u32(ctx, destination + 8) | 2);
}
/** 802185C0 PSO3_Action_BroadcastToFigures (115): r3=context,r4=receiver,
 * r5=action,r6=argument; clone action and enrich both card snapshots before
 * dispatch through receiver vtable at+c, slot28; normalize return to bool. */
void port_Action_BroadcastToFigures(CPUState* ctx)
{
    u32 context = ctx->gpr[3], receiver = ctx->gpr[4], action = ctx->gpr[5], arg = ctx->gpr[6];
    u32 sp = port_frame_enter(ctx, 0x180);
    u32 battle = guest_call(ctx, PSO3_TObject_CallVf12_801DD254, receiver, 0xFFFFFFFFu);
    guest_call(ctx, PSO3_ActionRecord_Copy, sp + 8, action);
    if (battle) {
        u32 card = guest_call(ctx, PSO3_Card_FindSlotByIdOffset220, battle, (u32)g_s16(ctx, sp + 0x60));
        snapshot_slot2d(ctx, sp + 0x74, card);
        card = guest_call(ctx, PSO3_Card_FindSlotByIdOffset220, battle, (u32)g_s16(ctx, sp + 0x14));
        snapshot_slot2d(ctx, sp + 0x28, card);
    }
    u32 target = g_u32(ctx, g_u32(ctx, receiver + 0xC) + 0x28) /* receiver vtable slot 0x28 */;
    ctx->gpr[3] = guest_call(ctx, target, receiver, context, sp + 8, arg) != 0;
    port_frame_leave(ctx, 0x180);
}

/** 80218798 PSO3_ActionRecord_Copy_Thunk (35): r3=queue,r4=prefix count;
 * shift remaining action records down, clamp new length and advance revision. */
void port_ActionRecord_Copy_Thunk(CPUState* ctx)
{
    u32 obj = ctx->gpr[3], remove = ctx->gpr[4];
    for (u32 i = remove; (s32)i < g_s32(ctx, obj + ACTQ_COUNT); ++i) {
        u32 records = g_u32(ctx, obj + ACTQ_RECORDS);
        guest_call(ctx, PSO3_ActionRecord_Copy, records + (i - remove) * ACTREC_SIZE, records + i * ACTREC_SIZE);
    }
    u32 remaining = g_u32(ctx, obj + ACTQ_COUNT) - remove;
    g_w32(ctx, obj + ACTQ_COUNT, remaining);
    if ((s32)remaining < 0) g_w32(ctx, obj + ACTQ_COUNT, 0);
    ctx->gpr[3] = g_u32(ctx, obj + ACTQ_REVISION); g_w32(ctx, obj + ACTQ_REVISION, ctx->gpr[3] + 1);
}
/** 80218824 PSO3_ActionRecordQueue_Push (27): r3=queue,r4=record;
 * append if capacity128 permits; a full kind5 replaces last but still returns0. */
void port_ActionRecordQueue_Push(CPUState* ctx)
{
    u32 obj = ctx->gpr[3], record = ctx->gpr[4], count = g_u32(ctx, obj + ACTQ_COUNT);
    if ((s32)count < ACTQ_CAPACITY) {
        u32 data = g_u32(ctx, obj + ACTQ_RECORDS); g_w32(ctx, obj + ACTQ_COUNT, count + 1);
        guest_call(ctx, PSO3_ActionRecord_Copy, data + count * ACTREC_SIZE, record); ctx->gpr[3] = 1;
    } else {
        if (g_u32(ctx, record) == 5)
            guest_call(ctx, PSO3_ActionRecord_Copy, g_u32(ctx, obj + ACTQ_RECORDS) + (count - 1) * ACTREC_SIZE, record);
        ctx->gpr[3] = 0;
    }
}

/* Battle fields (named in readability round 3). */
enum {
    HUDPKT_ENTRY = 0xC,   /* u32 entry index 0..15 in the player's HUD table */
    HUDPKT_VALUE = 0x10,   /* u32 value stored into the HUD table entry */
};

/** 80218C1C PSO3_Battle_IsPlayerActionPhaseOpen_Thunk (47): r3=packet;
 * byte-swap and validate indices, filter phase-dependent value, update HUD table.
 * This historical name denotes a packet adapter, not a returned predicate. */
void port_Battle_IsPlayerActionPhaseOpen_Thunk(CPUState* ctx)
{
    u32 packet = ctx->gpr[3]; guest_call(ctx, PSO3_ByteSwap16At2And32Alt51, packet);
    if (g_u32(ctx, packet + HUDPKT_ENTRY) >= 16 || g_u32(ctx, packet + 8) >= 4) return;
    s32 sender = g_s8(ctx, packet + 5), current = g_s32(ctx, G_GAME_HUD_SEAT);
    u32 value = g_u32(ctx, packet + HUDPKT_VALUE);
    if (sender == current) value = 0;
    else if (current < 4) {
        if (guest_call(ctx, PSO3_Battle_IsPlayerActionPhaseOpen, (u32)current, 1)) value = 0;
        else if (!guest_call(ctx, PSO3_Battle_IsPlayerActionPhaseOpen, (u32)g_s8(ctx, packet + 5), 1)) value = 0;
    }
    u32 hud = g_u32(ctx, G_HOST_OWNER);
    if (hud) {
        ctx->gpr[3] = hud + g_u32(ctx, packet + 8) * 64 + g_u32(ctx, packet + HUDPKT_ENTRY) * 4;
        g_w32(ctx, ctx->gpr[3] + HOST_SLOT_FLAGS_IN, value);
    }
}

/* CardRecord fields (named in readability round 3). */
enum {
    CARDREC_KIND = 0x44,   /* s8 card kind (copied into the slot state's s16 type) */
};

/** 8021941C PSO3_BattleHud_GetOrCreateSlotIcon (94): r3=HUD,r4=handle;
 * validate owner/index, prepare card-state snapshot, return cached icon or
 * allocate/fill one from resource14. May allocate and invoke UI services. */
void port_BattleHud_GetOrCreateSlotIcon(CPUState* ctx)
{
    u32 hud = ctx->gpr[3], handle = ctx->gpr[4], sp = port_frame_enter(ctx, 0x70), result = 0;
    if ((s16)handle != -1) {
        s32 owner = (s16)guest_call(ctx, PSO3_CardHandle_GetSlotOwner_801E9B7C, handle);
        s32 index = (s32)guest_call(ctx, PSO3_Card_DecodeId_801E9B54, handle);
        if (owner >= 0 && owner < 4 && index >= 0 && index < 32) {
            u32 record = guest_call(ctx, PSO3_CardHandle_GetRecord_801E97B0, handle);
            u32 slot = guest_call(ctx, PSO3_BattleCtx_GetSlotEntry5910_8021CA44, hud, handle);
            if (record) {
                if (slot) {
                    u32 state = guest_call(ctx, PSO3_CardSlot_GetSubD8_80144FA0, slot);
                    guest_call(ctx, PSO3_CardSlotState_Copy_801EDB50, sp + 8, state);
                } else {
                    guest_call(ctx, PSO3_CardSlotState_Init_801DEAC0, sp + 8);
                    g_w8(ctx, sp + 8, (u32)owner); g_w16(ctx, sp + 0x10, handle);
                    g_w16(ctx, sp + 0xC, (u32)g_s8(ctx, record + CARDREC_KIND));
                    g_w16(ctx, sp + 0xE, g_u32(ctx, record));
                }
                u32 cache = hud + (u32)owner * 128 + (u32)index * 4 + HOST_SLOT_CARDS_B;
                result = g_u32(ctx, cache);
                if (!result) {
                    u32 resource = guest_call(ctx, PSO3_BattleRes_GetLazy_802255C4, 14, 1);
                    if (resource) {
                        u32 icon = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x88);
                        if (icon) icon = guest_call(ctx, PSO3_TAeAnimClipPlayer_Ctor2_8024F838, icon, resource, 9, 0, 1);
                        g_w32(ctx, cache, icon);
                        icon = g_u32(ctx, cache);
                        if (icon) {
                            guest_call(ctx, PSO3_CardInfoPanel_Fill_8021F940, sp + 8, icon, 0, 0); result = g_u32(ctx, cache);
                        }
                    }
                }
            }
        }
    }
    ctx->gpr[3] = result; port_frame_leave(ctx, 0x70);
}

/** 8021989C PSO3_Action_GetTargetPointAndCheck (61): r3=table,r4=kind,
 * r5=optional vector,r6/r7=optional screen XY,r8=seat,r9=callback selector;
 * query active icon position and optionally target point, returning bool. */
void port_Action_GetTargetPointAndCheck(CPUState* ctx)
{
    u32 table = ctx->gpr[3], kind = ctx->gpr[4], vector = ctx->gpr[5];
    u32 x = ctx->gpr[6], y = ctx->gpr[7], seat = ctx->gpr[8], select = ctx->gpr[9];
    u32 sp = port_frame_enter(ctx, 0x30), result = 0;
    u32 icon = guest_call(ctx, PSO3_Table_GetSlotEntry, table, seat, kind);
    if (icon && (guest_call(ctx, PSO3_Object_Get54, icon) & 0xF0000000u)) {
        u32 vtable = g_u32(ctx, icon + OBJ_VTABLE);
        result = guest_call(ctx, g_u32(ctx, vtable + ICON_VF_GET_SCREEN_POS), icon, sp + 8);
        if (result) {
            if (x) { set_fpr_single(ctx, 0, g_f32(ctx, sp + 8)); g_w32(ctx, x, lf_f32bits((f32)ctx->fpr[0])); }
            if (y) { set_fpr_single(ctx, 0, g_f32(ctx, sp + 0xC)); g_w32(ctx, y, lf_f32bits((f32)ctx->fpr[0])); }
            if (vector) {
                vtable = g_u32(ctx, icon + OBJ_VTABLE);
                result = guest_call(ctx, g_u32(ctx, vtable + (select ? ICON_VF_GET_TARGET_ALT : ICON_VF_GET_TARGET)), icon, vector);
            }
        }
    }
    ctx->gpr[3] = result != 0; port_frame_leave(ctx, 0x30);
}
/** 80219990 PSO3_Action_GetTargetPointDefault (9): forward six arguments,
 * selecting the default target-point callback with r9=1. */
void port_Action_GetTargetPointDefault(CPUState* ctx)
{
    guest_call(ctx, PSO3_Action_GetTargetPointAndCheck, ctx->gpr[3], ctx->gpr[4], ctx->gpr[5],
        ctx->gpr[6], ctx->gpr[7], ctx->gpr[8], 1);
}
/** 802199B4 PSO3_Action_NotifyObject (21): r3=table,r4=seat,r5=kind,r6=arg;
 * notify selected icon via slot3c and return whether the icon existed. */
void port_Action_NotifyObject(CPUState* ctx)
{
    u32 table = ctx->gpr[3], seat = ctx->gpr[4], kind = ctx->gpr[5], arg = ctx->gpr[6];
    u32 icon = guest_call(ctx, PSO3_Table_GetSlotEntry, table, seat, kind);
    if (icon) {
        guest_call(ctx, g_u32(ctx, g_u32(ctx, icon + OBJ_VTABLE) + ICON_VF_NOTIFY), icon, arg); ctx->gpr[3] = 1;
    } else ctx->gpr[3] = 0;
}
/** 8021C63C PSO3_BattleCtx_GetSlotOwnerPos (19): r3=context,r4=handle,
 * r5=position out,r6=rotation out; forward to figure if present, else0. */
void port_BattleCtx_GetSlotOwnerPos(CPUState* ctx)
{
    u32 context = ctx->gpr[3], handle = ctx->gpr[4], pos = ctx->gpr[5], rot = ctx->gpr[6];
    u32 figure = guest_call(ctx, PSO3_BattleCtx_GetSlotOwner140, context, handle);
    if (figure) guest_call(ctx, PSO3_TCFigureCreatureBase_GetPosAndRot_802107AC, figure, pos, rot);
    else ctx->gpr[3] = 0;
}

/** 8021C688 PSO3_Battle_BroadcastFigureEvent (90): r3=context,r4=event,
 * r5=packet,r6=phase; notify4x32 live figures then five dynamic extra lists.
 * Preserve all callbacks; type8 early phases count handled, type14 deletes children. */
void port_Battle_BroadcastFigureEvent(CPUState* ctx)
{
    u32 context = ctx->gpr[3], event = ctx->gpr[4], packet = ctx->gpr[5], phase = ctx->gpr[6], handled = 0;
    for (u32 seat = 0; seat < 4; ++seat) {
        for (u32 i = 0; i < 32; ++i) {
            u32 figure = g_u32(ctx, context + seat * 128 + i * 4 + HOST_SLOT_CARDS);
            if (!figure) continue;
            u32 state = guest_call(ctx, PSO3_CardSlot_GetSubD8_80144FA0, figure);
            if (g_s16(ctx, state + 8) == -1) continue;
            u32 handler = g_u32(ctx, g_u32(ctx, figure + OBJ_VTABLE) + FIGURE_VF_EVENT);
            if (guest_call(ctx, handler, figure, event, packet, phase)) handled = 1;
        }
    }
    for (u32 group = 0; group <= 4; ++group) {
        for (s32 i = 0; i < g_s32(ctx, context + HOST_STACK_COUNT + group * 4); ++i) {
            u32 figure = g_u32(ctx, context + group * 0x104 + (u32)i * 4 + HOST_STACK_CARDS);
            if (!figure) continue;
            u32 handler = g_u32(ctx, g_u32(ctx, figure + OBJ_VTABLE) + FIGURE_VF_EVENT);
            if (guest_call(ctx, handler, figure, event, packet, phase)) handled = 1;
        }
    }
    u32 type = g_u32(ctx, packet);
    if (type == 8 && (s32)phase < 30) handled = 1;
    if (type == 14) guest_call(ctx, PSO3_TObject_DeleteChildren_801348F0, g_u32(ctx, context + HOST_LIST_C));
    ctx->gpr[3] = handled;
}
/** 8021D528 PSO3_TCAeFrmDodai_Create (20): r3/r4=constructor arguments;
 * allocate d8-byte base frame and construct, returning object/null. */
void port_TCAeFrmDodai_Create(CPUState* ctx)
{
    u32 a = ctx->gpr[3], b = ctx->gpr[4], obj = guest_call(ctx, PSO3_SysAlloc_8002C654, 0xD8);
    if (obj) guest_call(ctx, PSO3_TCAeFrmDodai_Ctor, obj, a, b);
    else ctx->gpr[3] = 0;
}
