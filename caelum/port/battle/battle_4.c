/* battle4.c - battle batch 4: the card-battle "player block" queries and small helpers around the battle
 * controller object (0x804D6C30 holds the four player objects, 0x804D6F40 / 0x804D6F58 are the battle rule
 * and board tables). Most of these are tiny predicates over the four player slots ("is this slot in the
 * game, is it ready, is it its turn, does it still have opponents"), plus the visibility flags
 * (this+0x10C..0x10F), the move-cost lookup and the board-state builder at 0x801ED184.
 *
 * Every function here is a port of recompiled PowerPC code; see port.h for the rules of a port. All callees go
 * through guest_call (ported or not), in the original order. Functions that save callee-saved registers
 * (stmw / stw r31 / stfd f31) need no code for that: the port wrapper writes those frame words and a port
 * never touches r26..r31 / f31. Results go to ctx->gpr[3] (a float result to ctx->fpr[1]).
 *
 * Host-side effects: 0x801EA958 / 0x801EAA28 hand a 4-byte visibility list to 0x8022B940 (a network
 * send), 0x801ED184 rebuilds a board-state record and calls virtual methods. Not rewindable by a fuzzer. */

#include "port.h"
#include "leafops.h"

void port_Battle_PlayerHasPendingMove(CPUState* ctx);
void port_Battle_CheckAllReadyAndIdle(CPUState* ctx);
void port_Battle_IsPlayerActive_Thunk(CPUState* ctx);
void port_Battle_PlayerHasCondition(CPUState* ctx);
void port_ActionPool_FindNextActablePlayer(CPUState* ctx);
void port_CardSlot_GetMoveCost(CPUState* ctx);
void port_Battle_IsPlayerOrAllyReady(CPUState* ctx);
void port_Battle_IsPlayerInactiveState(CPUState* ctx);
void port_Battle_GetActivePlayerBlock(CPUState* ctx);
void port_TCardAeNode_BroadcastSlot15(CPUState* ctx);
void port_Battle_GetPlayerBlockIfActive(CPUState* ctx);
void port_Battle_GetActiveParticipatingPlayer(CPUState* ctx);
void port_BattlePlayer_SetVisibility(CPUState* ctx);
void port_TCardRuler_SetVisibilityMask(CPUState* ctx);
void port_BattlePlayer_CanSeePlayer(CPUState* ctx);
void port_Battle_AnyFigureBusy(CPUState* ctx);
void port_Battle_AnyFigureAnimating(CPUState* ctx);
void port_TCardAeNode_SumChildrenSlot11(CPUState* ctx);
void port_Battle_PlayerQueryIfPresent(CPUState* ctx);
void port_Battle_GetPlayerSub8CIfCardBattle(CPUState* ctx);
void port_Battle_IsPlayerActive(CPUState* ctx);
void port_BattlePlayer_IsOutOfOpponents(CPUState* ctx);
void port_Battle_GetPlayerSub8CIfCardBattle_Thunk(CPUState* ctx);
void port_Battle_IsPlayersPhaseTurn(CPUState* ctx);
void port_Battle_PlayerMayActNow(CPUState* ctx);
void port_TCardRuler_IsPlayerActiveAndGet24(CPUState* ctx);
void port_Battle_GetActivePlayerSub(CPUState* ctx);
void port_Battle_FindAssistEntry(CPUState* ctx);
void port_ActionPool_SeekNextPlayerRecord(CPUState* ctx);
void port_Battle_AnyPlayerHas104(CPUState* ctx);

#define RET(v) do { ctx->gpr[3] = (u32)(v); return; } while (0)

#define PLAYER_TABLE G_PLAYER_TABLE    /* four pointers to the player objects */
#define RULE_TABLE   G_GAME_TURN_SE_MODE    /* battle rule bytes (+2 mode, +6 kind) */
#define BOARD_TABLE  G_GAME_BOARD_DIMS    /* board layout: two halfwords + 16-byte cells */
#define MOVECOST_TAB G_LIVE_TCARD_DEMO_RECORD

/* ---- field offsets ---- */
/* battle controller object (this = r3 of most functions here; it is also a node of a child chain) */
enum {
    NODE_VTABLE      = 0x08,   /* -> vtable */
    NODE_NEXT        = 0x10,   /* first child (on the parent) / next sibling (on a child) */
    CTRL_FLAGS       = 0x34,   /* bit 0 / bit 1 steer the idle counter, bit 1 = out of opponents */
    CTRL_STATE       = 0x38,   /* phase code, compared with CTRL_STATE_B */
    CTRL_FLAGS_B     = 0x40,   /* second copy of the flags, compared with CTRL_FLAGS */
    CTRL_STATE_B     = 0x44,   /* second copy of the phase code (9 = special) */
    CTRL_MODE_50     = 0x50,   /* mode value, 2 = no idle counting */
    CTRL_SLOT        = 0x5C,   /* s16: the controller's own player slot 0..3 */
    CTRL_COUNTDOWN   = 0x6C,   /* countdown, decremented to 0 */
    CTRL_IDLE_COUNT  = 0x70,   /* idle frame counter */
    CTRL_VISIBILITY  = 0x10C,  /* four bytes: slot i is visible to the controller's player */
    CTRL_BOARD_REC   = 0x5F90, /* board-state record (BREC_*) */
    BREC_ROWS        = 0x5F94, /* s16 board dimension (copied from BOARD_TABLE+0) */
    BREC_COLS        = 0x5F96, /* s16 board dimension (copied from BOARD_TABLE+2) */
    BREC_CELLS       = 0x5F98, /* one byte per cell, bit 0 = cell is on the board */
    CTRL_BOARD_SRC   = 0x6098  /* source record copied into the board-state record */
};
/* virtual method offsets (vtable = object+8) */
enum { VMT_PHASE = 0x14, VMT_QUERY_FLOAT = 0x2C, VMT_STAMP_BOARD = 0x34, VMT_BROADCAST = 0x3C };
/* rule table (RULE_TABLE) */
enum { RULE_MODE = 2, RULE_KIND = 6 };
/* board table (BOARD_TABLE): two dimension halfwords, then 16-byte cells */
enum { BOARD_DIM_A = 0, BOARD_DIM_B = 2, BOARD_CELL_FLAGS = 4 };
/* records returned by 0x8022C75C (slot record) and 0x801E9CE8 (card record) */
enum {
    SLOTREC_FLAGS = 0x08,      /* bit 0 / 1 / 3 and 0x2001 mean "inactive"-type states */
    CARDREC_FLAGS = 0x04,      /* bit 1 (CARDREC_NO_ACTION) set: slot cannot act */
    CARDREC_NO_ACTION = 2
};
/* card slot record (GetMoveCost) and its card */
enum { SLOT_COST = 0x20, SLOT_CARD_REF = 0x08, CARD_KIND = 0x44, CARD_MOVE_COST = 0x4B, MOVECOST_TAB_BYTE = 0x12B };
/* player block (pblk) */
enum { BLK_WORD_104 = 0x104, BLK_WORD_1958 = 0x1958, BLK_STRIDE = 0x175C };
/* player object assist entries: 0x64 bytes each from +0xEF8, id halfword at +4 */
enum { PLAYER_ASSISTS = 0xEF8, ASSIST_SIZE = 0x64, ASSIST_ID = 4 };
/* board cell reference and cell */
enum { REF_COL = 8, REF_ROW = 9, CELL_FLAGS = 8 };
#define CELL_FLAG_P0 0x20u   /* cell holds a player whose id is 0 */
#define CELL_FLAG_P1 0x40u   /* cell holds any other player */
/* stack frame of the visibility setters */
enum { STK_VIS_LIST = 8 };

/* ---- callees ---- */
static const u32 K_PlayerBlock   = PSO3_Battle_GetPlayerObj_801EC080;   /* (i) -> the battle player block of slot i, or 0 */
static const u32 K_IsActive      = PSO3_Battle_IsPlayerActive_801EB9E4;   /* (i) -> slot i takes part */
static const u32 K_Block_Flag398 = PSO3_Object_Get78Bit1_801EB398;
static const u32 K_Block_Flag3A4 = PSO3_Object_Get78Bit0;
static const u32 K_Block_Flag3B0 = PSO3_Battle_IsPlayerParticipating_801EB3B0;
static const u32 K_Block_Flag3BC = PSO3_Battle_GetRuleByte5;
static const u32 K_Block_Query3D0= PSO3_Battle_IsPlayerActionPhaseOpen;
static const u32 K_Online        = PSO3_Scene_IsCardBattle_8022D79C;   /* () -> nonzero in an online game */
static const u32 K_PlayerIdOf    = PSO3_TCardRuler_Get24;   /* (player object) -> id, -1 = none */
static const u32 K_PlayerRec     = PSO3_Battle_GetPlayerBlock38_8022C75C;   /* (slot) -> record of the slot, or 0 */
static const u32 K_Figure        = PSO3_Obj_Get61A0_80158288;   /* (block) -> its figure object */
static const u32 K_PlayerObjFlag = PSO3_Object_Test1b7a;

static u32 pblk(CPUState* ctx, u32 i)    { return guest_call(ctx, K_PlayerBlock, i); }
static int pactive(CPUState* ctx, u32 i) { return guest_call(ctx, K_IsActive, i) != 0; }
static u32 player_obj(CPUState* ctx, u32 i) { return g_u32(ctx, PLAYER_TABLE + (i << 2)); }
static u32 this_slot(CPUState* ctx, u32 t)  { return (u32)g_s16(ctx, t + CTRL_SLOT); }   /* lha 0x5c(this) */
/* call virtual method `off` of vtable (object+8) with (obj) -> r3 */
static u32 vcall(CPUState* ctx, u32 obj, u32 off) {
    return guest_call(ctx, g_u32(ctx, g_u32(ctx, obj + NODE_VTABLE) + off), obj);
}

/* =====================================================================================
 * 0x801E9EBC  PSO3_Battle_PlayerHasPendingMove  (43 instructions)
 * True (1) if 0x801E9F68(this, 1) says no, or if the two state pairs (+0x44/+0x38 and +0x34/+0x40) are
 * equal. Otherwise scans the four slots: the first active slot whose block passes 0x801E9E78 makes the
 * answer 0; if none does the answer is 1.
 * ===================================================================================== */
void port_Battle_PlayerHasPendingMove(CPUState* ctx)
{
    const u32 t = ctx->gpr[3];
    if (guest_call(ctx, PSO3_Action_CheckFields, t, 1u) == 0) RET(1);
    if (g_s32(ctx, t + CTRL_STATE_B) == g_s32(ctx, t + CTRL_STATE) && g_s32(ctx, t + CTRL_FLAGS) == g_s32(ctx, t + CTRL_FLAGS_B)) RET(1);
    for (u32 i = 0; i < 4; i++) {
        const u32 blk = pblk(ctx, i);
        if (blk == 0) continue;
        if (!pactive(ctx, i)) continue;
        if (guest_call(ctx, PSO3_PlayerState_HasPendingMove, blk) == 0) continue;
        RET(0);
    }
    RET(1);
}

/* =====================================================================================
 * 0x801E9FD0  PSO3_Battle_CheckAllReadyAndIdle  (67 instructions)
 * Per-frame upkeep of the idle counters of a battle controller (this = r3). If the phase pairs differ and
 * either no figure is animating or the state at +0x44 is 9, the countdown at +0x6C is decremented (if
 * nonzero). Then the idle counter at +0x70 is cleared unless the controller is in the "waiting" shape
 * (+0x34 bit 0 set, bit 1 clear, +0x38 != 10, +0x50 != 2, r13-0x48EC == 0); in that shape, when the figure
 * of the controller is present, nothing is animating and the state allows it (0x801EEE30 or the
 * 0x802537A0 check), the counter is incremented.
 * ===================================================================================== */
void port_Battle_CheckAllReadyAndIdle(CPUState* ctx)
{
    const u32 t = ctx->gpr[3];
    if (g_s32(ctx, t + CTRL_STATE_B) != g_s32(ctx, t + CTRL_STATE) || g_s32(ctx, t + CTRL_FLAGS) != g_s32(ctx, t + CTRL_FLAGS_B)) {
        if (guest_call(ctx, PSO3_Battle_AnyFigureAnimating) == 0 || g_s32(ctx, t + CTRL_STATE_B) == 9) {
            const u32 c = g_u32(ctx, t + CTRL_COUNTDOWN);
            if (c != 0) g_w32(ctx, t + CTRL_COUNTDOWN, c - 1);
        }
    }
    const u32 f = g_u32(ctx, t + CTRL_FLAGS);
    if ((f & 1) == 0 || (f & 2) != 0 || g_s32(ctx, t + CTRL_STATE) == 0xA || g_s32(ctx, t + CTRL_MODE_50) == 2 ||
        g_s32(ctx, SMALL_DATA(-0x48EC)) != 0) {
        g_w32(ctx, t + CTRL_IDLE_COUNT, 0);
        return;
    }
    const u32 fig = guest_call(ctx, K_Figure, t);
    if (fig == 0) return;
    if (guest_call(ctx, PSO3_Battle_AnyFigureAnimating) != 0) return;
    if (guest_call(ctx, PSO3_Battle_AllPlayersReady_801EEE30, t) == 0) {
        const u32 x = guest_call(ctx, K_Figure, t);
        const u32 y = guest_call(ctx, PSO3_Obj_GetWord0_801DEA04, x);
        if (guest_call(ctx, PSO3_CheckThresholdForIndex_802537A0, g_u32(ctx, y + 0xB8)) == 0) return;
    }
    g_w32(ctx, t + CTRL_IDLE_COUNT, g_u32(ctx, t + CTRL_IDLE_COUNT) + 1);
}

/* =====================================================================================
 * 0x801EA0DC  PSO3_Battle_IsPlayerActive_Thunk  (22 instructions)
 * If the controller's own slot (+0x5C) is active, returns 0x8022B4C0(player object of that slot), else 0.
 * ===================================================================================== */
void port_Battle_IsPlayerActive_Thunk(CPUState* ctx)
{
    const u32 t = ctx->gpr[3];
    const u32 slot = this_slot(ctx, t);
    if (!pactive(ctx, slot)) RET(0);
    RET(guest_call(ctx, K_PlayerObjFlag, player_obj(ctx, slot)));
}

/* =====================================================================================
 * 0x801EA134  PSO3_Battle_PlayerHasCondition  (25 instructions)
 * If the controller's own slot is active, returns 0x8022B424(player object, cond, 0) with cond = r4,
 * else 0.
 * ===================================================================================== */
void port_Battle_PlayerHasCondition(CPUState* ctx)
{
    const u32 t = ctx->gpr[3], cond = ctx->gpr[4];
    const u32 slot = this_slot(ctx, t);
    if (!pactive(ctx, slot)) RET(0);
    RET(guest_call(ctx, PSO3_Battle_FindObjectByField24, player_obj(ctx, slot), cond, 0u));
}

/* =====================================================================================
 * 0x801EA198  PSO3_ActionPool_FindNextActablePlayer  (44 instructions)
 * Gathers the state of the controller's slot: the next player record from 0x801EE0C8 goes to *r4, and a
 * flag word to *r5 with bit 1 = 0x801EBD60 set (2), bit 0 = 0x801EBDB0(this, record) nonzero (1),
 * bit 2 = 0x801EA134(this, 0) nonzero (4), bit 3 = 0x801EA0DC(this) nonzero (8).
 * ===================================================================================== */
void port_ActionPool_FindNextActablePlayer(CPUState* ctx)
{
    const u32 t = ctx->gpr[3], out_rec = ctx->gpr[4], out_flags = ctx->gpr[5];
    const u32 rec = guest_call(ctx, PSO3_ActionPool_SeekNextPlayerRecord, t);
    const u32 f2 = guest_call(ctx, PSO3_Battle_GetPlayerSub8CIfCardBattle_Thunk, t) != 0 ? 2u : 0u;
    const u32 f1 = guest_call(ctx, PSO3_Battle_IsPlayersPhaseTurn_801EBDB0, t, rec) != 0 ? 1u : 0u;
    const u32 f4 = guest_call(ctx, PSO3_Battle_PlayerHasCondition, t, 0u) != 0 ? 4u : 0u;
    const u32 f8 = guest_call(ctx, PSO3_Battle_IsPlayerActive_Thunk, t) != 0 ? 8u : 0u;
    g_w32(ctx, out_rec, rec);
    g_w32(ctx, out_flags, f8 | (f4 | (f1 | f2)));
}

/* =====================================================================================
 * 0x801EA324  PSO3_CardSlot_GetMoveCost  (39 instructions)
 * Move cost of a card slot record (r3, 0 = none): a positive signed byte at +0x20 wins. Otherwise the
 * card is looked up (0x801E9C00(halfword +8) then 0x801E97F0(.., -1)); no card gives 0. A card whose byte
 * +0x44 is 0 or 1 uses the table byte at 0x804D7068+0x12B when that is positive; in every other case the
 * result is the signed byte at card+0x4B.
 * ===================================================================================== */
void port_CardSlot_GetMoveCost(CPUState* ctx)
{
    const u32 p = ctx->gpr[3];
    if (p == 0) RET(0);
    const s32 b = g_s8(ctx, p + SLOT_COST);
    if (b > 0) RET(b);
    u32 r = guest_call(ctx, PSO3_CardRef_ToCardId_801E9C00, (u32)g_s16(ctx, p + SLOT_CARD_REF));
    r = guest_call(ctx, PSO3_Battle_GetCardRecordForPlayer_801E97F0, r, 0xFFFFFFFFu);
    if (r == 0) RET(0);
    const s32 k = g_s8(ctx, r + CARD_KIND);
    if (k == 0 || k == 1) {
        const s32 v = g_s8(ctx, MOVECOST_TAB + MOVECOST_TAB_BYTE);
        if (v > 0) RET(v);
    }
    RET(g_s8(ctx, r + CARD_MOVE_COST));
}

/* =====================================================================================
 * 0x801EA464  PSO3_Battle_IsPlayerOrAllyReady  (74 instructions)
 * For slot i (r3): 0 if the slot is not active. 1 if its player object passes 0x8022B4C0. 0 if the slot
 * is not "inactive" by 0x801EA58C, or not online. Otherwise looks for another active slot with the same
 * player id (0x8022B9A8) that is not inactive and whose card record (0x801E9CE8) exists and has bit 1 of
 * +4 clear: then 1, else 0.
 * ===================================================================================== */
void port_Battle_IsPlayerOrAllyReady(CPUState* ctx)
{
    const u32 i = ctx->gpr[3];
    if (!pactive(ctx, i)) RET(0);
    const u32 mine = player_obj(ctx, i);
    if (mine != 0 && guest_call(ctx, K_PlayerObjFlag, mine) != 0) RET(1);
    if (guest_call(ctx, PSO3_Battle_IsPlayerInactiveState, i) == 0) RET(0);
    if (guest_call(ctx, K_Online) == 0) RET(0);
    for (u32 j = 0; j < 4; j++) {
        if (pblk(ctx, j) == 0) continue;
        if (j == i) continue;
        if (!pactive(ctx, j)) continue;
        const u32 idA = guest_call(ctx, K_PlayerIdOf, player_obj(ctx, i));
        const u32 idB = guest_call(ctx, K_PlayerIdOf, player_obj(ctx, j));
        if (idB != idA) continue;
        if (guest_call(ctx, PSO3_Battle_IsPlayerInactiveState, j) != 0) continue;
        const u32 rec = guest_call(ctx, PSO3_Battle_GetPlayerSub8C, (u32)(s32)(int16_t)j);
        if (rec == 0) continue;
        if ((g_u32(ctx, rec + CARDREC_FLAGS) & CARDREC_NO_ACTION) != 0) continue;
        RET(1);
    }
    RET(0);
}

/* =====================================================================================
 * 0x801EA58C  PSO3_Battle_IsPlayerInactiveState  (38 instructions)
 * Looks up the slot record (0x8022C75C of the halfword slot r3). Rule kind byte (0x804D6F40+6) == 1:
 * no record -> 1, record flag bit 3 (+8 & 8) set -> 1, else 0. Other rule kinds: no record -> 1,
 * (+8 & 0x2001) nonzero -> 1, else 0.
 * ===================================================================================== */
void port_Battle_IsPlayerInactiveState(CPUState* ctx)
{
    const u32 slot = (u32)(s32)(int16_t)ctx->gpr[3];
    const u32 rule = g_u8(ctx, RULE_TABLE + RULE_KIND);
    const u32 mask = (rule == 1) ? 8u : 0x2001u;
    const u32 rec = guest_call(ctx, K_PlayerRec, slot);
    if (rec == 0) RET(1);
    const u32 rec2 = guest_call(ctx, K_PlayerRec, slot);
    RET((g_u32(ctx, rec2 + SLOTREC_FLAGS) & mask) != 0 ? 1 : 0);
}

/* =====================================================================================
 * 0x801EA704  PSO3_Battle_GetActivePlayerBlock  (33 instructions)
 * Slot r3: 0 if it is not active. If the rule mode byte (0x804D6F40+2) is not 1, or the slot record's
 * flag bit 0 is set, the answer is 1. Otherwise it is 0 if 0x8022CE54(player object) is nonzero, else 1.
 * ===================================================================================== */
void port_Battle_GetActivePlayerBlock(CPUState* ctx)
{
    const u32 i = ctx->gpr[3];
    if (!pactive(ctx, i)) RET(0);
    if (g_u8(ctx, RULE_TABLE + RULE_MODE) != 1) RET(1);
    const u32 rec = guest_call(ctx, K_PlayerRec, (u32)(s32)(int16_t)i);
    if ((g_u32(ctx, rec + SLOTREC_FLAGS) & 1) != 0) RET(1);
    RET(guest_call(ctx, PSO3_Object_CheckCount3, player_obj(ctx, i)) != 0 ? 0 : 1);
}

/* =====================================================================================
 * 0x801EA7D8  PSO3_TCardAeNode_BroadcastSlot15  (23 instructions)
 * Walks the child list of the object r3 (first child at +0x10, next at +0x10) and calls virtual method
 * 0x3C of each child with (child, r4, r5).
 * ===================================================================================== */
void port_TCardAeNode_BroadcastSlot15(CPUState* ctx)
{
    const u32 a = ctx->gpr[4], b = ctx->gpr[5];
    u32 n = g_u32(ctx, ctx->gpr[3] + NODE_NEXT);
    while (n != 0) {
        guest_call(ctx, g_u32(ctx, g_u32(ctx, n + NODE_VTABLE) + VMT_BROADCAST), n, a, b);
        n = g_u32(ctx, n + NODE_NEXT);
    }
}

/* =====================================================================================
 * 0x801EA834  PSO3_Battle_GetPlayerBlockIfActive  (23 instructions)
 * Slot r3: 0 if inactive or it has no slot record (0x8022C75C); else the record's flag word (+8) & 2.
 * ===================================================================================== */
void port_Battle_GetPlayerBlockIfActive(CPUState* ctx)
{
    const u32 i = ctx->gpr[3];
    if (!pactive(ctx, i)) RET(0);
    if (guest_call(ctx, K_PlayerRec, (u32)(s32)(int16_t)i) == 0) RET(0);
    const u32 rec = guest_call(ctx, K_PlayerRec, (u32)(s32)(int16_t)i);
    RET(g_u32(ctx, rec + SLOTREC_FLAGS) & 2);
}

/* =====================================================================================
 * 0x801EA890  PSO3_Battle_GetActiveParticipatingPlayer  (50 instructions)
 * Scans the four slots (this = r3, flag = r4) for one that is not the controller's own slot, is active,
 * has a block that fails 0x801EB3B0 and whose visibility byte (this+0x10C+i) disagrees with the flag
 * (flag set: byte must be nonzero to continue; flag clear: byte must be zero). The first slot that
 * breaks the rule gives 0; if every slot passes the answer is 1.
 * ===================================================================================== */
void port_Battle_GetActiveParticipatingPlayer(CPUState* ctx)
{
    const u32 t = ctx->gpr[3], flag = ctx->gpr[4];
    for (u32 i = 0; i < 4; i++) {
        const u32 blk = pblk(ctx, i);
        if ((s32)i == g_s16(ctx, t + CTRL_SLOT)) continue;
        if (!pactive(ctx, i)) continue;
        if (blk == 0) continue;
        if (guest_call(ctx, K_Block_Flag3B0, blk) != 0) continue;
        const s32 vis = g_s8(ctx, t + CTRL_VISIBILITY + i);
        if (flag != 0) { if (vis != 0) continue; RET(0); }
        if (vis == 0) continue;
        RET(0);
    }
    RET(1);
}

/* the shared tail of the visibility setters: for each slot j, a byte is 1 when the slot may NOT be
 * seen (0x801EAADC says no and j is not the controller's own slot), then the list of four bytes at
 * frame+8 is sent with 0x8022B940 unless the controller's own slot passes 0x801EB364 */
static void send_visibility_list(CPUState* ctx, u32 t, u32 sp)
{
    for (u32 j = 0; j < 4; j++) {
        u32 seen = 0;
        if (guest_call(ctx, PSO3_BattlePlayer_CanSeePlayer_801EAADC, t, j) != 0 || (s32)j == g_s16(ctx, t + CTRL_SLOT)) seen = 1;
        g_w8(ctx, sp + STK_VIS_LIST + j, seen == 0 ? 1 : 0);
    }
    if (guest_call(ctx, PSO3_Battle_PlayerQueryIfPresent_801EB364, this_slot(ctx, t)) == 0)
        guest_call(ctx, PSO3_Flags_BuildFromFourBytes, sp + STK_VIS_LIST);
}

/* =====================================================================================
 * 0x801EA958  PSO3_BattlePlayer_SetVisibility  (52 instructions)
 * Sets the visibility byte (this+0x10C+i) of slot i (r4, must be 0..3 and not the controller's own slot)
 * to 1 or 0 by flag r5, then recomputes and sends the visibility list (see send_visibility_list).
 * ===================================================================================== */
void port_BattlePlayer_SetVisibility(CPUState* ctx)
{
    const u32 t = ctx->gpr[3];
    const s32 i = (s32)ctx->gpr[4];
    const u32 flag = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x20);
    if (i >= 0 && i < 4 && i != g_s16(ctx, t + CTRL_SLOT))
        g_w8(ctx, t + (u32)i + CTRL_VISIBILITY, flag != 0 ? 1 : 0);
    send_visibility_list(ctx, t, sp);
    port_frame_leave(ctx, 0x20);
}

/* =====================================================================================
 * 0x801EAA28  PSO3_TCardRuler_SetVisibilityMask  (45 instructions)
 * Sets all four visibility bytes (this+0x10C..0x10F) to (mask != 0), then recomputes and sends the
 * visibility list like 0x801EA958.
 * ===================================================================================== */
void port_TCardRuler_SetVisibilityMask(CPUState* ctx)
{
    const u32 t = ctx->gpr[3];
    const u32 mask = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x20);
    for (u32 k = 0; k < 4; k++) g_w8(ctx, t + CTRL_VISIBILITY + k, mask != 0 ? 1 : 0);
    send_visibility_list(ctx, t, sp);
    port_frame_leave(ctx, 0x20);
}

/* =====================================================================================
 * 0x801EAADC  PSO3_BattlePlayer_CanSeePlayer  (40 instructions)
 * Can the controller's player see slot i (r4)? 0 for a slot outside 0..3. Otherwise 1 when (it is the
 * controller's own slot or its visibility byte is nonzero) and the slot is active, has a block and the
 * block fails 0x801EB3B0; else 0.
 * ===================================================================================== */
void port_BattlePlayer_CanSeePlayer(CPUState* ctx)
{
    const u32 t = ctx->gpr[3];
    const s32 i = (s32)ctx->gpr[4];
    const u32 blk = pblk(ctx, (u32)i);
    if (i < 0 || i >= 4) RET(0);
    u32 res = 0;
    if (g_s16(ctx, t + CTRL_SLOT) == i || g_s8(ctx, t + (u32)i + CTRL_VISIBILITY) != 0) {
        if (pactive(ctx, (u32)i) && blk != 0 && guest_call(ctx, K_Block_Flag3B0, blk) == 0) res = 1;
    }
    RET(res);
}

/* =====================================================================================
 * 0x801EAB7C  PSO3_Battle_AnyFigureBusy  (44 instructions)
 * flag = r3. For each slot with a block and a figure (0x80158288): 1 if the figure has a sub-object
 * (0x801DEA0C) for which 0x802175B4 is true; otherwise, with the flag set, 1 if 0x80216794(figure) is
 * zero. 0 if no slot qualifies.
 * ===================================================================================== */
void port_Battle_AnyFigureBusy(CPUState* ctx)
{
    const u32 flag = ctx->gpr[3];
    for (u32 i = 0; i < 4; i++) {
        const u32 blk = pblk(ctx, i);
        if (blk == 0) continue;
        const u32 fig = guest_call(ctx, K_Figure, blk);
        if (fig == 0) continue;
        const u32 sub = guest_call(ctx, PSO3_Obj_GetSub20_801DEA0C, fig);
        if (sub != 0) {
            const u32 s2 = guest_call(ctx, PSO3_Obj_GetSub20_801DEA0C, fig);
            if (guest_call(ctx, PSO3_ActionPool_GetCount, s2) != 0) RET(1);
        }
        if (flag == 0) continue;
        if (guest_call(ctx, PSO3_StageComp_ChildHost_IsStageInteractive_80216794, fig) == 0) RET(1);
    }
    RET(0);
}

/* =====================================================================================
 * 0x801EAC2C  PSO3_Battle_AnyFigureAnimating  (28 instructions)
 * 1 if any slot has a block with a figure for which 0x8021CB48 is true, else 0.
 * ===================================================================================== */
void port_Battle_AnyFigureAnimating(CPUState* ctx)
{
    for (u32 i = 0; i < 4; i++) {
        const u32 blk = pblk(ctx, i);
        if (blk == 0) continue;
        const u32 fig = guest_call(ctx, K_Figure, blk);
        if (fig == 0) continue;
        if (guest_call(ctx, PSO3_TCFigure_IsAnimPlaying_8021CB48, fig) != 0) RET(1);
    }
    RET(0);
}

/* =====================================================================================
 * 0x801EAD34  PSO3_TCardAeNode_SumChildrenSlot11  (31 instructions)
 * Sums (single-precision) the result of virtual method 0x2C(child, r4) over the child list of the object
 * r3 (first child at +0x10, next at +0x10). With r4 == 0 it returns the constant at r2-0x479C (0.0)
 * without calling anything. The sum accumulates in f31 in the original; here in a local float, so f31
 * itself is left as the epilogue restores it. The result goes to f1.
 * ===================================================================================== */
void port_TCardAeNode_SumChildrenSlot11(CPUState* ctx)
{
    const u32 arg = ctx->gpr[4];
    u32 n = g_u32(ctx, ctx->gpr[3] + NODE_NEXT);
    const float zero = g_f32(ctx, G_F32_ZERO_2BA4);
    if (arg == 0) {
        ctx->fpr[1] = (double)zero; ctx->ps1[1] = ctx->fpr[1];
        return;
    }
    float sum = zero;
    while (n != 0) {
        guest_call(ctx, g_u32(ctx, g_u32(ctx, n + NODE_VTABLE) + VMT_QUERY_FLOAT), n, arg);
        sum = (float)((double)sum + ctx->fpr[1]);
        n = g_u32(ctx, n + NODE_NEXT);
    }
    ctx->fpr[1] = (double)sum;
}

/* =====================================================================================
 * 0x801EB364  PSO3_Battle_PlayerQueryIfPresent  (13 instructions)
 * Slot r3: 0 if it has no block, else 0x801EB398(block).
 * ===================================================================================== */
void port_Battle_PlayerQueryIfPresent(CPUState* ctx)
{
    const u32 blk = pblk(ctx, ctx->gpr[3]);
    if (blk == 0) RET(0);
    RET(guest_call(ctx, K_Block_Flag398, blk));
}

/* =====================================================================================
 * 0x801EB840  PSO3_Battle_GetPlayerSub8CIfCardBattle  (42 instructions)
 * Slot i (r3). A slot outside 0..3 gives 1; so does a slot whose card record (0x801E9CE8) has bit 1 of
 * +4 set. 0 if the slot's block passes 0x801EB3A4. In an online game any slot other than the local one
 * (r13-0x5BB8) gives 1; otherwise 0.
 * ===================================================================================== */
void port_Battle_GetPlayerSub8CIfCardBattle(CPUState* ctx)
{
    const s32 i = (s32)ctx->gpr[3];
    if (i < 0 || i >= 4) RET(1);
    const u32 rec = guest_call(ctx, PSO3_Battle_GetPlayerSub8C, (u32)(s32)(int16_t)i);
    if (rec != 0 && (g_u32(ctx, rec + CARDREC_FLAGS) & CARDREC_NO_ACTION) != 0) RET(1);
    const u32 blk = pblk(ctx, (u32)i);
    if (blk != 0 && guest_call(ctx, K_Block_Flag3A4, blk) != 0) RET(0);
    if (guest_call(ctx, K_Online) != 0 && g_s32(ctx, G_GAME_HUD_SEAT) != i) RET(1);
    RET(0);
}

/* =====================================================================================
 * 0x801EB9E4  PSO3_Battle_IsPlayerActive  (29 instructions)
 * Slot r3 (0..3) is in the game: its slot record exists (0x8022C51C), it has a player object, and the
 * object's id (0x8022B9A8) is not -1.
 * ===================================================================================== */
void port_Battle_IsPlayerActive(CPUState* ctx)
{
    const s32 i = (s32)ctx->gpr[3];
    if (i < 0 || i >= 4) RET(0);
    if (guest_call(ctx, PSO3_Battle_IsPlayerEntryValid, (u32)(s32)(int16_t)i) == 0) RET(0);
    const u32 obj = player_obj(ctx, (u32)i);
    if (obj == 0) RET(0);
    if ((s32)guest_call(ctx, K_PlayerIdOf, obj) == -1) RET(0);
    RET(1);
}

/* =====================================================================================
 * 0x801EBC3C  PSO3_BattlePlayer_IsOutOfOpponents  (73 instructions)
 * this = r3. 1 if the controller's slot is not active; 0 if 0x801EB398(this) is true; 1 if flag bit 1 of
 * +0x34 is set; 0 if 0x801EB3B0(this) is false. Otherwise checks every other active slot whose block
 * fails 0x801EB3B0 (online: only the local slot): when 0x801EF394(x, -1) of that block equals that of
 * this, the answer is 0 at once; a differing one marks "has opponents". The result is that mark.
 * ===================================================================================== */
void port_BattlePlayer_IsOutOfOpponents(CPUState* ctx)
{
    const u32 t = ctx->gpr[3];
    if (!pactive(ctx, this_slot(ctx, t))) RET(1);
    if (guest_call(ctx, K_Block_Flag398, t) != 0) RET(0);
    if ((g_u32(ctx, t + CTRL_FLAGS) & 2) != 0) RET(1);
    if (guest_call(ctx, K_Block_Flag3B0, t) == 0) RET(0);
    u32 mark = 0;
    for (u32 j = 0; j < 4; j++) {
        const u32 blk = pblk(ctx, j);
        if (blk == 0) continue;
        if (!pactive(ctx, j)) continue;
        if ((s32)j == g_s16(ctx, t + CTRL_SLOT)) continue;
        if (guest_call(ctx, K_Block_Flag3B0, blk) != 0) continue;
        if (guest_call(ctx, K_Online) != 0 && g_s32(ctx, G_GAME_HUD_SEAT) != (s32)j) continue;
        mark = guest_call(ctx, PSO3_Battle_GetPlayerTeam_801EF394, t, 0xFFFFFFFFu);
        const u32 other = guest_call(ctx, PSO3_Battle_GetPlayerTeam_801EF394, blk, 0xFFFFFFFFu);
        if (other == mark) RET(0);
        mark = 1;
    }
    RET(mark != 0 ? 1 : 0);
}

/* =====================================================================================
 * 0x801EBD60  PSO3_Battle_GetPlayerSub8CIfCardBattle_Thunk  (20 instructions)
 * 1 if 0x801EB398(this) is true or 0x801EB840(own slot) is true, else 0.
 * ===================================================================================== */
void port_Battle_GetPlayerSub8CIfCardBattle_Thunk(CPUState* ctx)
{
    const u32 t = ctx->gpr[3];
    u32 r = 0;
    if (guest_call(ctx, K_Block_Flag398, t) != 0) r = 1;
    else if (guest_call(ctx, PSO3_Battle_GetPlayerSub8CIfCardBattle, this_slot(ctx, t)) != 0) r = 1;
    RET(r);
}

/* =====================================================================================
 * 0x801EBDB0  PSO3_Battle_IsPlayersPhaseTurn  (105 instructions)
 * this = r3, phase = r4 (negative: taken from virtual method 0x14 of this). Phase 10: online, it is the
 * local slot (r13-0x5BB8) == own slot; offline, it is the first active block slot that is a "team" slot
 * (0x801EA788), else the first plain one, else the last active one. Phase 9: 1 when 0x80217294(own slot)
 * exists and 0x80217360(it, slot, 0) is true. Any other phase: 0x801EB3D0(own slot, 0x801EB3B0(this)).
 * ===================================================================================== */
void port_Battle_IsPlayersPhaseTurn(CPUState* ctx)
{
    const u32 t = ctx->gpr[3];
    s32 phase = (s32)ctx->gpr[4];
    if (phase < 0) phase = (s32)vcall(ctx, t, VMT_PHASE);
    if (phase == 10) {
        if (guest_call(ctx, K_Online) != 0) {
            RET(g_s32(ctx, G_GAME_HUD_SEAT) == g_s16(ctx, t + CTRL_SLOT) ? 1 : 0);
        }
        s32 last = -1, plain = -1, team = -1;
        for (s32 i = 0; i < 4; i++) {
            const u32 blk = pblk(ctx, (u32)i);
            if (blk != 0) {
                if (guest_call(ctx, K_Block_Flag3B0, blk) == 0 && pactive(ctx, (u32)i)) {
                    if (guest_call(ctx, PSO3_Battle_PlayerHasFlag4_801EA788, (u32)i) != 0) { if (team == -1) team = i; }
                    else if (plain == -1) plain = i;
                }
            }
            if (blk != 0 && pactive(ctx, (u32)i)) last = i;
        }
        const s32 want = team >= 0 ? team : (plain >= 0 ? plain : last);
        RET(g_s16(ctx, t + CTRL_SLOT) == want ? 1 : 0);
    }
    if (phase == 9) {
        const u32 a = guest_call(ctx, PSO3_ActionPool_GetInstance_80217294, this_slot(ctx, t));
        if (a != 0 && guest_call(ctx, PSO3_ActionPool_FindNthPhase56Record, a, this_slot(ctx, t), 0u) != 0) RET(1);
        RET(0);
    }
    const u32 x = guest_call(ctx, K_Block_Flag3B0, t);
    RET(guest_call(ctx, K_Block_Query3D0, this_slot(ctx, t), x));
}

/* =====================================================================================
 * 0x801EBF54  PSO3_Battle_PlayerMayActNow  (75 instructions)
 * this = r3, phase arg r4, force flag r5. 0 if the controller's slot is not active. Unless forced (r5):
 * when 0x801EB3B0(this) holds and virtual method 0x14 is not 9, every other active slot whose block
 * fails 0x801EB3B0 gets 0x801EF394(block, -1) and 0x801EF394(this, -1) called; if at least one did and
 * virtual method 0x14 is not 8 the answer is 0. Then 1 if 0x801E9E78(this), else 0x801EBDB0(this, r4).
 * ===================================================================================== */
void port_Battle_PlayerMayActNow(CPUState* ctx)
{
    const u32 t = ctx->gpr[3], arg = ctx->gpr[4], force = ctx->gpr[5];
    if (!pactive(ctx, this_slot(ctx, t))) RET(0);
    if (force == 0 && guest_call(ctx, K_Block_Flag3B0, t) != 0 && (s32)vcall(ctx, t, VMT_PHASE) != 9) {
        u32 any = 0;
        for (u32 i = 0; i < 4; i++) {
            const u32 blk = pblk(ctx, i);
            if (blk == 0) continue;
            if (!pactive(ctx, i)) continue;
            if (guest_call(ctx, K_Block_Flag3B0, blk) != 0) continue;
            guest_call(ctx, PSO3_Battle_GetPlayerTeam_801EF394, blk, 0xFFFFFFFFu);
            guest_call(ctx, PSO3_Battle_GetPlayerTeam_801EF394, t, 0xFFFFFFFFu);
            any = 1;
        }
        if (any != 0 && (s32)vcall(ctx, t, VMT_PHASE) != 8) RET(0);
    }
    if (guest_call(ctx, PSO3_PlayerState_HasPendingMove, t) != 0) RET(1);
    RET(guest_call(ctx, PSO3_Battle_IsPlayersPhaseTurn_801EBDB0, t, arg));
}

/* =====================================================================================
 * 0x801EC1B0  PSO3_TCardRuler_IsPlayerActiveAndGet24  (47 instructions)
 * r4 = board base, r5 = pointer to a cell reference (halfword -1 = none, bytes +8 / +9 = column / row),
 * r6 = slot. If the slot is active and the reference is valid, the 16-byte cell at base + row*16 + column
 * gets flag 0x20 in its byte +8 when 0x8022B9A8(player object of the slot) is 0, flag 0x40 otherwise.
 * (The original leaves a stray value in r3; it is reproduced.)
 * ===================================================================================== */
void port_TCardRuler_IsPlayerActiveAndGet24(CPUState* ctx)
{
    const u32 base = ctx->gpr[4], ref = ctx->gpr[5], slot = ctx->gpr[6];
    u32 r3 = guest_call(ctx, K_IsActive, slot);
    if (r3 != 0 && g_s16(ctx, ref) != -1) {
        const u32 id = guest_call(ctx, K_PlayerIdOf, player_obj(ctx, slot));
        const s32 row = g_s8(ctx, ref + REF_ROW), col = g_s8(ctx, ref + REF_COL);
        const u32 cell = base + ((u32)row << 4) + (u32)col;
        g_w8(ctx, cell + CELL_FLAGS, g_u8(ctx, cell + CELL_FLAGS) | (id == 0 ? CELL_FLAG_P0 : CELL_FLAG_P1));
        r3 = cell;
    }
    ctx->gpr[3] = r3;
}

/* =====================================================================================
 * 0x801ED184  PSO3_Battle_GetActivePlayerSub  (95 instructions)
 * Builds the board-state record at this+0x5F90 (this = r3): copies this+0x6098 into it (0x801EFE78) and
 * resets it (0x801EFE50), takes the two dimensions of the board table (0x804D6F58) into +0x5F94 / +0x5F96
 * and sets bit 0 of every record byte (+0x5F98 + row + column*0x10) whose board cell has bit 0 at
 * cell+4. Then, for each active slot with a card record, stamps the record's own cell (0x801EC1B0) and,
 * if 0x8022C474(player object) == 1, the eight cells at record+0x70.. step 0x10. Finally every object of
 * the child chain starting at this itself gets virtual method 0x34(obj, record).
 * ===================================================================================== */
void port_Battle_GetActivePlayerSub(CPUState* ctx)
{
    const u32 t = ctx->gpr[3];
    const u32 rec = t + CTRL_BOARD_REC;
    guest_call(ctx, PSO3_Struct110_Copy, t + CTRL_BOARD_SRC, rec);
    guest_call(ctx, PSO3_Mem_ZeroThunkO, rec);
    g_w16(ctx, t + BREC_ROWS, (u32)g_s16(ctx, BOARD_TABLE + BOARD_DIM_A));
    g_w16(ctx, t + BREC_COLS, (u32)g_s16(ctx, BOARD_TABLE + BOARD_DIM_B));
    for (s32 y = 0; y < g_s16(ctx, t + BREC_ROWS); y++) {
        for (s32 x = 0, off = 0; x < g_s16(ctx, t + BREC_COLS); x++, off += 0x10) {
            if ((g_u8(ctx, BOARD_TABLE + (u32)y + (u32)off + BOARD_CELL_FLAGS) & 1) != 0) {
                const u32 a = t + (u32)y + (u32)off + BREC_CELLS;
                g_w8(ctx, a, g_u8(ctx, a) | 1);
            }
        }
    }
    for (u32 i = 0; i < 4; i++) {
        u32 card = 0;
        if (pactive(ctx, i)) card = guest_call(ctx, PSO3_Battle_GetPlayerSub8C, (u32)(s32)(int16_t)i);
        if (card == 0) continue;
        guest_call(ctx, PSO3_TCardRuler_IsPlayerActiveAndGet24, t, rec, card, i);
        if (guest_call(ctx, PSO3_Object_Get20D, player_obj(ctx, i)) == 1) {
            for (u32 k = 7, o = 0x70; k < 15; k++, o += 0x10)
                guest_call(ctx, PSO3_TCardRuler_IsPlayerActiveAndGet24, t, rec, card + o, i);
        }
    }
    for (u32 n = t; n != 0; n = g_u32(ctx, n + NODE_NEXT))
        guest_call(ctx, g_u32(ctx, g_u32(ctx, n + NODE_VTABLE) + VMT_STAMP_BOARD), n, rec);
}

/* =====================================================================================
 * 0x801EDC30  PSO3_Battle_FindAssistEntry  (41 instructions)
 * Looks for an assist entry with the halfword id r3: for each active slot, the player object's entries
 * (count from 0x8022D03C, 0x64 bytes each from object+0xEF8, id halfword at +4). Returns the address of
 * the first match, or 0.
 * ===================================================================================== */
void port_Battle_FindAssistEntry(CPUState* ctx)
{
    const s32 want = (int16_t)ctx->gpr[3];
    for (u32 i = 0; i < 4; i++) {
        if (!pactive(ctx, i)) continue;
        u32 off = 0;
        for (s32 k = 0; k < (s32)guest_call(ctx, PSO3_Object_Get34E, player_obj(ctx, i)); k++, off += ASSIST_SIZE) {
            const u32 obj = player_obj(ctx, i);
            if (g_s16(ctx, obj + off + (PLAYER_ASSISTS + ASSIST_ID)) == want) RET(obj + off + PLAYER_ASSISTS);
        }
    }
    RET(0);
}

/* =====================================================================================
 * 0x801EE0C8  PSO3_ActionPool_SeekNextPlayerRecord  (125 instructions)
 * Decides the controller's next phase code (this = r3). 0 if its slot is not active; 9 if some slot i has a
 * 0x80217294(i) record accepted by 0x80217360(rec, i, 0). When the mode byte (0x804D6F40+2) is > 0 and
 * the kind byte (+6) >= 4, counts slots whose block has a nonzero word at +0x1958+i*0x175C or a figure
 * with a sub-object accepted by 0x802175B4; with none and 0x801EAB7C(0) false the phase is 10. Kind 1 gives
 * 1. Otherwise the mode byte maps 0->2, 1->3, 2->6, 3->5, 5->4, 4->7 or 8 (8 when 0x8022BA88 gives a
 * record with 0x801EB3BC >= 1), anything else 0.
 * ===================================================================================== */
void port_ActionPool_SeekNextPlayerRecord(CPUState* ctx)
{
    const u32 t = ctx->gpr[3];
    if (!pactive(ctx, this_slot(ctx, t))) RET(0);
    for (u32 i = 0; i < 4; i++) {
        const u32 a = guest_call(ctx, PSO3_ActionPool_GetInstance_80217294, i);
        if (a != 0 && guest_call(ctx, PSO3_ActionPool_FindNthPhase56Record, a, i, 0u) != 0) RET(9);
    }
    if (g_s8(ctx, RULE_TABLE + RULE_MODE) > 0 && g_s8(ctx, RULE_TABLE + RULE_KIND) >= 4) {
        s32 count = 0;
        u32 stride = 0;
        for (u32 i = 0; i < 4 && count == 0; i++, stride += BLK_STRIDE) {
            const u32 blk = pblk(ctx, i);
            if (blk != 0 && g_u32(ctx, blk + stride + BLK_WORD_1958) != 0) count++;
            if (blk != 0) {
                const u32 fig = guest_call(ctx, K_Figure, blk);
                if (fig != 0) {
                    const u32 sub = guest_call(ctx, PSO3_Obj_GetSub20_801DEA0C, fig);
                    if (sub != 0 && guest_call(ctx, PSO3_ActionPool_GetCount, sub) != 0) count++;
                }
            }
        }
        if (count == 0 && guest_call(ctx, PSO3_Battle_AnyFigureBusy_801EAB7C, 0u) == 0) RET(10);
    }
    if (g_u8(ctx, RULE_TABLE + RULE_KIND) == 1) RET(1);
    switch (g_s8(ctx, RULE_TABLE + RULE_MODE)) {
        case 0: RET(2);
        case 1: RET(3);
        case 2: RET(6);
        case 3: RET(5);
        case 5: RET(4);
        case 4: {
            const u32 r = guest_call(ctx, PSO3_Battle_GetStateBlockIfPhase4);
            if (r != 0 && (s32)guest_call(ctx, K_Block_Flag3BC, r) >= 1) RET(8);
            RET(7);
        }
        default: RET(0);
    }
}

/* =====================================================================================
 * 0x801EE2BC  PSO3_Battle_AnyPlayerHas104  (26 instructions)
 * 1 if any of the four blocks has a nonzero word at +0x104; otherwise 1 when the signed value at
 * r13-0x48F0 is positive, else 0.
 * ===================================================================================== */
void port_Battle_AnyPlayerHas104(CPUState* ctx)
{
    for (u32 i = 0; i < 4; i++) {
        const u32 blk = pblk(ctx, i);
        if (blk != 0 && g_u32(ctx, blk + BLK_WORD_104) != 0) RET(1);
    }
    RET(g_s32(ctx, G_COUNT) > 0 ? 1 : 0);
}
