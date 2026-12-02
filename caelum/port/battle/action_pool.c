/* battle5.c - battle port batch 5 (group 5): small readable ports from the Episode III battle code - player/card
 * lookups on the battle context, the card-request "mark movable / playable" helpers, a few card-figure animation and
 * screen-projection helpers, the dice frame roll tracker, the action-record pool queries and the action-record copy.
 *
 * Every function here is a port of recompiled PowerPC code; see port.h for the rules of a port. All callees go
 * through guest_call (ported or not), in the order of the original. Functions that save callee-saved registers
 * (stmw / stw r31) need no code for that: the port wrapper writes those frame words and a port never touches
 * r14..r31. Functions that save f30 / f31 (stfd + psq_st) do it with port_save_fpr and give the caller its f30 / f31
 * back exactly as the epilogue does (ps0 exact, ps1 through a single).
 *
 * Objects in this group put their vtable at +8 (battle objects) - the virtual call is always `vtable[off](obj)`. */

#include "port.h"
#include "leafops.h"

void port_Battle_AnyPlayerActiveHas104(CPUState* ctx);
void port_TCardAeNode_BroadcastSlot8(CPUState* ctx);
void port_Battle_AllPlayersReady(CPUState* ctx);
void port_TCardAeNode_NotifyOwner(CPUState* ctx);
void port_BattlePlayer_QueryStage(CPUState* ctx);
void port_BattleCtx_GetCardStatePtr_Thunk(CPUState* ctx);
void port_Card_FindSlotByIdOffset220(CPUState* ctx);
void port_Card_FindSlotById(CPUState* ctx);
void port_CardReq_MoveCard_MarkMovable(CPUState* ctx);
void port_CardReq_MoveCard_MarkMovableCells(CPUState* ctx);
void port_CardReq_SetCard_MarkPlayableCards(CPUState* ctx);
void port_TCFigureClaw_AnimateUvScroll(CPUState* ctx);
void port_TableC34_LookupPair(CPUState* ctx);
void port_TCFigureHumor_CanUseCard(CPUState* ctx);
void port_TCFigureHumor_SetEquipVisualForCard(CPUState* ctx);
void port_TCFigureCreatureBase_ProjectBoardPosToScreen(CPUState* ctx);
void port_CardFigure_ComputeOverlayTransformAlt(CPUState* ctx);
void port_TCardReadyFrame_DrawSpriteIcon(CPUState* ctx);
void port_TCAeFrmBigCard_Render(CPUState* ctx);
void port_TCAeFrmBigCard_IsNoCardShown(CPUState* ctx);
void port_TCAeFrmBigCard_GetShownCardFlag(CPUState* ctx);
void port_Object_CheckFieldC(CPUState* ctx);
void port_DiceFrame_TrackRoll(CPUState* ctx);
void port_ActionPool_FindDefenseTargets(CPUState* ctx);
void port_Card_FindBlockingForPlayerAlt(CPUState* ctx);
void port_ActionPool_FindNthPhase56Record(CPUState* ctx);
void port_ActionPool_FindFlagged(CPUState* ctx);
void port_ActionPool_Contains(CPUState* ctx);
void port_ActionRecord_Copy(CPUState* ctx);
void port_Battle_PlayerMayActNowFromObj(CPUState* ctx);
void port_BattleCtx_IsSameOrLinkedCard(CPUState* ctx);

/* ---- float helpers: the recompiler's own semantics, on register values (doubles) ---- */
static f64 lfs(CPUState* c, u32 a) { return (f64)g_f32(c, a); }
static void stfs(CPUState* c, u32 a, f64 v) { union { f32 f; u32 u; } x; x.f = (f32)v; g_w32(c, a, x.u); }
static void setf(CPUState* c, u32 r, f64 v) { c->fpr[r] = v; c->ps1[r] = v; }       /* a single argument */
static f64 fadds(f64 a, f64 b) { return (f64)(f32)(a + b); }
static f64 fmuls(f64 a, f64 b) { return (f64)(f32)(a * b); }
static f64 fmadds(CPUState* c, f64 a, f64 m, f64 b) {          /* a * m + b, one rounding */
    f64 r = 0;
    if (!ppc_fma(c, a, m, b, true, false, false, &r)) r = (f64)(f32)(a * m + b);
    return r;
}
static f64 fnmsubs(CPUState* c, f64 a, f64 m, f64 b) {         /* -(a * m - b) */
    f64 r = 0;
    if (!ppc_fma(c, a, m, b, true, true, true, &r)) r = (f64)(f32)(-(a * m - b));
    return r;
}
/* copy one 32-bit word of float data from one guest address to another (an lfs + stfs of a non-signalling value) */
static void copy_word(CPUState* c, u32 to, u32 from) { g_w32(c, to, g_u32(c, from)); }
/* the int -> float magic number trick: the signed byte `v` is stored as 0x43300000 : (v ^ 0x80000000) at sp+off, the
 * double read back and the 2^52+2^31 constant subtracted - exactly (float)v */
static f64 magic_s8(CPUState* c, u32 at, s32 v) {
    g_w32(c, at, 0x43300000u);
    g_w32(c, at + 4, (u32)v ^ 0x80000000u);
    return (f64)(f32)v;
}

/* Field offsets shared by several functions of this file. */
enum {
    OBJ_VTABLE          = 0x08,     /* battle objects: pointer to the vtable */
    VT_CARD_KIND        = 0x14,     /* vtable slots used here (see the functions) */
    VT_NODE_BROADCAST   = 0x20,
    VT_QUERY_STAGE      = 0x44,
    VT_PLAYER_DATA      = 0x58,

    NODE_FIRST_CHILD    = 0x10,     /* TCardAeNode: first child */
    NODE_NEXT_SIBLING   = 0x10,     /* ... and, on a child, the next sibling */
    NODE_OWNER          = 0x30,     /* the owner pointer */

    BCTX_PLAYER_SLOT    = 0x5C,     /* battle context / player object: s16 player slot */
    BCTX_CARD_STATE     = 0x220,    /* battle context: the card-state area (4 players, see CSA_) */

    /* the card-state area: four players, each with sixteen card slots */
    CSA_PLAYERS         = 4,
    CSA_PLAYER_SIZE     = 0x175C,
    CSA_SLOTS           = 16,
    CSA_SLOT_SIZE       = 0x4C,
    CSA_SLOT_RECORD     = 0x30,     /* the address FindSlotById returns, inside the 0x4C entry */
    CSA_SLOT_CARD_ID    = 0x38,     /* s16 */

    /* a card / request record (the 0x80144FA0 record; the move-request record has the same offsets) */
    CREC_PLAYER         = 0x00,     /* s8 */
    CREC_BYTE_1         = 0x01,     /* s8 */
    CREC_FIELD_4        = 0x04,     /* s16 */
    CREC_CARD_ID_6      = 0x06,     /* s16 card id */
    CREC_CARD_ID        = 0x08,     /* s16 card id */
    CREC_FLAGS          = 0x0C,     /* word, bit 0 = movable */
    CREC_TEAM_MASK      = 0x15,     /* s8 */
    CREC_CELL_X         = 0x19,     /* s8 */
    CREC_CELL_Y         = 0x1A,     /* s8 */
    CREC_FLAGS_24       = 0x24,
    CREC_FLAGS_28       = 0x28,
};

/* a virtual call through the vtable at +8: vtable[off](obj) */
static u32 vcall8(CPUState* ctx, u32 obj, u32 off) {
    return guest_call(ctx, g_u32(ctx, g_u32(ctx, obj + OBJ_VTABLE) + off), obj);
}

/* ---- callees ---- */
static const u32 K_Battle_PlayerSlot      = PSO3_ActionList_FindActive;   /* (obj) -> the player slot record of the request object */
static const u32 K_GetPtr_144FA0          = PSO3_CardSlot_GetSubD8_80144FA0;   /* (x) -> pointer to a record */
static const u32 K_Card_Lookup            = PSO3_Battle_GetCardRecordForPlayer_801E97F0;   /* (card id, -1) -> card definition record or 0 */
static const u32 K_Card_Normalize         = PSO3_CardRef_ToCardId_801E9C00;   /* (card id) -> card id */
static const u32 K_Card_Resolve           = PSO3_TableC34_LookupPair_801E9A58;   /* (card id, out halfword) -> nonzero if resolved */
static const u32 K_ActionPool_GetRecord   = PSO3_ActionPool_GetRecord_802175C8;   /* (pool, index) -> action record or 0 */
static const u32 K_Figure_GetOwner        = PSO3_TCFigureCreatureBase_GetCardSlotObj_802109FC;   /* (figure, -1) -> owner object */

/* =====================================================================================
 * 0x801EE324  PSO3_Battle_AnyPlayerActiveHas104  (16 instructions)
 * r3 = a player object. Looks the slot (signed halfword at +0x5C) up with 0x801EB9E4; if that gives nothing the answer
 * is 0, otherwise 1 when 0x801EE2BC (called with that result) returns 0, else 0.
 * ===================================================================================== */
void port_Battle_AnyPlayerActiveHas104(CPUState* ctx)
{
    const u32 obj = ctx->gpr[3];
    const u32 a = guest_call(ctx, PSO3_Battle_IsPlayerActive_801EB9E4, (u32)g_s16(ctx, obj + BCTX_PLAYER_SLOT));
    if (a == 0) { ctx->gpr[3] = 0; return; }
    const u32 b = guest_call(ctx, PSO3_Battle_AnyPlayerHas104, a);
    ctx->gpr[3] = (b == 0) ? 1u : 0u;
}

/* =====================================================================================
 * 0x801EE494  PSO3_TCardAeNode_BroadcastSlot8  (19 instructions)
 * r3 = a node. Walks its child list (first child at +0x10, the next sibling at +0x10 of each child) and calls virtual
 * method +0x20 (vtable at +8) of every child. The result register is whatever the last call left in r3 (the node
 * itself if there was no child).
 * ===================================================================================== */
void port_TCardAeNode_BroadcastSlot8(CPUState* ctx)
{
    u32 r3 = ctx->gpr[3];
    /* walk the child list; every child gets the virtual call */
    u32 child = g_u32(ctx, r3 + NODE_FIRST_CHILD);
    while (child != 0) {
        r3 = vcall8(ctx, child, VT_NODE_BROADCAST);
        child = g_u32(ctx, child + NODE_NEXT_SIBLING);
    }
    ctx->gpr[3] = r3;
}

/* =====================================================================================
 * 0x801EEE30  PSO3_Battle_AllPlayersReady  (38 instructions)
 * r3 = the battle context. If 0x80158288(ctx) says so, the answer is "0x801E5D88(ctx, 0) == 0". Otherwise, if
 * 0x801EB3B0(ctx) is 0 the answer is 0; else it asks each of the four players (0x801EC080(slot)): a player that exists
 * and for whom 0x801E5D88(player, 1) is 0 makes the answer 1; if none does the answer is 0.
 * ===================================================================================== */
void port_Battle_AllPlayersReady(CPUState* ctx)
{
    const u32 obj = ctx->gpr[3];
    if (guest_call(ctx, PSO3_Obj_Get61A0_80158288, obj) != 0) {
        const u32 r = guest_call(ctx, PSO3_ActionList_IsInactiveOrDone, obj, 0u);
        ctx->gpr[3] = (r == 0) ? 1u : 0u;
        return;
    }
    if ((s32)guest_call(ctx, PSO3_Battle_IsPlayerParticipating_801EB3B0, obj) == 0) { ctx->gpr[3] = 0; return; }
    for (u32 slot = 0; (s32)slot < 4; slot++) {
        const u32 p = guest_call(ctx, PSO3_Battle_GetPlayerObj_801EC080, slot);
        if (p != 0) {
            if ((s32)guest_call(ctx, PSO3_ActionList_IsInactiveOrDone, p, 1u) == 0) { ctx->gpr[3] = 1; return; }
        }
    }
    ctx->gpr[3] = 0;
}

/* =====================================================================================
 * 0x801EEEC8  PSO3_TCardAeNode_NotifyOwner  (12 instructions)
 * r3 = this. If the owner pointer at +0x30 is set, calls 0x80229484(owner, this). The result is that call's result,
 * or 0 (the owner pointer) when there was no owner.
 * ===================================================================================== */
void port_TCardAeNode_NotifyOwner(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    const u32 owner = g_u32(ctx, self + NODE_OWNER);
    u32 r3 = owner;
    if (owner != 0) r3 = guest_call(ctx, PSO3_Table_ClearSlot, owner, self);
    ctx->gpr[3] = r3;
}

/* =====================================================================================
 * 0x801EEEF8  PSO3_BattlePlayer_QueryStage  (29 instructions)
 * r3 = this. Returns 0 if 0x801EB3B0(this) is nonzero or the owner at +0x30 is missing. Otherwise asks the object's
 * virtual method +0x44 (vtable at +8) for a value and returns 0x802294D8(owner, this, value).
 * ===================================================================================== */
void port_BattlePlayer_QueryStage(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    if ((s32)guest_call(ctx, PSO3_Battle_IsPlayerParticipating_801EB3B0, self) != 0) { ctx->gpr[3] = 0; return; }
    if (g_u32(ctx, self + NODE_OWNER) == 0) { ctx->gpr[3] = 0; return; }
    /* ask the object for its stage value, then compare it in the owner's table */
    const u32 v = vcall8(ctx, self, VT_QUERY_STAGE);
    ctx->gpr[3] = guest_call(ctx, PSO3_Table_CompareSlot, g_u32(ctx, self + NODE_OWNER), self, v);
}

/* =====================================================================================
 * 0x801EF46C  PSO3_BattleCtx_GetCardStatePtr_Thunk  (16 instructions)
 * r3 = the battle context, r4 = a card id, r5 = a player slot (negative = this context's own slot, the signed halfword
 * at +0x5C). Returns 0x801EF404(card id, slot, ctx + 0x220, ctx): the card-state area is at +0x220.
 * ===================================================================================== */
void port_BattleCtx_GetCardStatePtr_Thunk(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    const u32 card = ctx->gpr[4];
    const s32 slotArg = (s32)ctx->gpr[5];
    /* a negative slot means the context's own player slot */
    const u32 slot = (slotArg < 0) ? (u32)g_s16(ctx, self + BCTX_PLAYER_SLOT) : (u32)slotArg;
    ctx->gpr[3] = guest_call(ctx, PSO3_BattleCtx_GetCardStatePtr, card, slot, self + BCTX_CARD_STATE, self);
}

/* =====================================================================================
 * 0x801EF508  PSO3_Card_FindSlotByIdOffset220  (11 instructions)
 * r3 = the battle context, r4 = a card id. Returns FindSlotById(id, ctx + 0x220).
 * ===================================================================================== */
void port_Card_FindSlotByIdOffset220(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    const u32 id = ctx->gpr[4];
    ctx->gpr[3] = guest_call(ctx, PSO3_Card_FindSlotById, id, self + BCTX_CARD_STATE, self);
}

/* =====================================================================================
 * 0x801EF534  PSO3_Card_FindSlotById  (22 instructions, a leaf)
 * r3 = a card id (signed halfword), r4 = the card-state area. The area holds four players of 0x175C bytes, each with
 * sixteen 0x4C-byte card slots; the slot's signed halfword at +0x38 is its card id. Returns the address of the
 * first slot (+0x30 inside the 0x4C entry) whose id matches, or 0.
 * ===================================================================================== */
void port_Card_FindSlotById(CPUState* ctx)
{
    const s32 id = (s32)(s16)ctx->gpr[3];
    const u32 area = ctx->gpr[4];
    u32 off = 0;
    /* scan every card slot of every player for the id */
    for (u32 player = 0; (s32)player < CSA_PLAYERS; player++, off += CSA_PLAYER_SIZE) {
        const u32 base = area + off;
        for (u32 j = 0, e = 0; j < CSA_SLOTS; j++, e += CSA_SLOT_SIZE) {
            if (id == g_s16(ctx, base + e + CSA_SLOT_CARD_ID)) {
                ctx->gpr[3] = base + e + CSA_SLOT_RECORD;
                return;
            }
        }
    }
    ctx->gpr[3] = 0;
}

/* =====================================================================================
 * 0x801F1BB0  PSO3_CardReq_MoveCard_MarkMovable  (118 instructions)
 * Decides whether a move-request record may be marked "movable" (bit 0 of the word at +0xC).
 * r3 = mode (only 1 does anything), r4 = a count / cost limit, r5 = a player or card value, r7 = the request
 * record (+0 signed player byte, +1 signed byte, +6 / +8 card ids, +0x19 / +0x1A signed cell coordinates, +0x24 / +0x28
 * flag words), r8 = a value passed on, r9 = the card-state area, r10 = a battle helper object.
 * With a helper object (r10): if 0x80273CE8(helper, r5, record card, 1) and 0x80273FC0 (helper, player, record
 * card, sp+8 grid, 0, 0) both succeed and the 16x16 byte grid they fill has any nonzero byte, the flag is set.
 * Without one: the request must be for player r5 and r4 > 0, with none of the flags 0x93 in +0x24 and no 0x2 in +0x28;
 * it asks for the card state (0x801EF404), the card definition (0x801E97F0), the card's cost (0x802451E0 <= r4) and
 * (unless bit 0x20 of +0x28 is set) a nonzero byte at definition +0x57; then runs 0x8022B82C / 0x8027469C and, with both
 * coordinates >= 0, 0x801EF278(x, y, r8, flags); if that succeeds the flag is set. Frame 0x130, the grid at sp+8.
 * ===================================================================================== */
enum {
    MOVE_FRAME          = 0x130,
    MOVE_STK_GRID       = 0x08,     /* sp: the 16 x 16 byte reach grid */
    MOVE_GRID_SIZE      = 16,
    MOVE_MODE_CHECK     = 1,        /* the only mode that does anything */
    CREC_MOVABLE        = 0x01,     /* CREC_FLAGS bit 0 */
    CREC24_BLOCKING     = 0x93,     /* CREC_FLAGS_24 bits that forbid the mark */
    CREC28_BLOCKING     = 0x02,     /* CREC_FLAGS_28 bit that forbids the mark */
    CREC28_SKIP_DEF     = 0x20,     /* CREC_FLAGS_28: skip the definition byte test */
    CARDDEF_BYTE_57     = 0x57,     /* card definition: nonzero when the card may be moved */
    CARDDEF_TYPE        = 0x44,     /* card definition: s8, 0 = plain visual (SetEquipVisualForCard) */
    CARDDEF_CLASS       = 0x96,     /* card definition: s16 class (SetEquipVisualForCard) */
};

void port_CardReq_MoveCard_MarkMovable(CPUState* ctx)
{
    const u32 mode = ctx->gpr[3];
    const u32 a4 = ctx->gpr[4], a5 = ctx->gpr[5], rec = ctx->gpr[7], a8 = ctx->gpr[8], a9 = ctx->gpr[9], helper = ctx->gpr[10];
    const u32 sp = port_frame_enter(ctx, MOVE_FRAME);

    if (helper != 0) {
        /* with a helper object: the card must be able to move and reach at least one cell of the grid */
        if (mode == MOVE_MODE_CHECK
            && guest_call(ctx, PSO3_Card_CanMove_80273CE8, helper, (u32)(s32)(s16)a5, (u32)g_s16(ctx, rec + CREC_CARD_ID), 1u) != 0
            && guest_call(ctx, PSO3_Pathfind_ReachAndCost, helper, (u32)g_s8(ctx, rec + CREC_PLAYER), (u32)g_s16(ctx, rec + CREC_CARD_ID), sp + MOVE_STK_GRID, 0u, 0u) != 0) {
            /* any nonzero byte in the 16 x 16 grid */
            s32 any = 0;
            for (u32 row = 0, off = 0; (s32)row < MOVE_GRID_SIZE && any == 0; row++, off += MOVE_GRID_SIZE) {
                for (u32 k = 0; k < MOVE_GRID_SIZE; k++) {
                    if (g_s8(ctx, sp + MOVE_STK_GRID + off + k) != 0) { any = 1; break; }
                }
            }
            if (any != 0) g_w32(ctx, rec + CREC_FLAGS, g_u32(ctx, rec + CREC_FLAGS) | CREC_MOVABLE);
        }
    } else if (mode == MOVE_MODE_CHECK && (s32)a4 > 0 && g_s8(ctx, rec + CREC_PLAYER) == (s32)a5
               && (g_u32(ctx, rec + CREC_FLAGS_24) & CREC24_BLOCKING) == 0 && (g_u32(ctx, rec + CREC_FLAGS_28) & CREC28_BLOCKING) == 0) {
        /* without a helper: the request must be for this player and the card must be affordable */
        const u32 cardState = guest_call(ctx, PSO3_BattleCtx_GetCardStatePtr, (u32)g_s8(ctx, rec + CREC_BYTE_1), (u32)g_s8(ctx, rec + CREC_PLAYER), a9);
        const s32 cx = g_s8(ctx, rec + CREC_CELL_X);
        const s32 cy = g_s8(ctx, rec + CREC_CELL_Y);
        const u32 def = guest_call(ctx, K_Card_Lookup, (u32)g_s16(ctx, rec + CREC_CARD_ID_6), 0xFFFFFFFFu);
        if (def != 0) {
            const u32 cost = guest_call(ctx, PSO3_Card_ApplySlotMultipliers, cardState, 1u);
            if (!((s32)cost > (s32)a4)) {
                if ((g_u32(ctx, rec + CREC_FLAGS_28) & CREC28_SKIP_DEF) != 0 || g_s8(ctx, def + CARDDEF_BYTE_57) != 0) {
                    const u32 sess = guest_call(ctx, PSO3_GetBattleController4414_8022B82C, cost, 1u);
                    guest_call(ctx, PSO3_Card_GetMovePoints_8027469C, sess, (u32)g_s16(ctx, rec + CREC_CARD_ID));
                    if (cx >= 0 && cy >= 0) {
                        if (guest_call(ctx, PSO3_Board_IsSquareWalkable_Thunk, (u32)cx, (u32)cy, a8, g_u32(ctx, rec + CREC_FLAGS_28)) != 0)
                            g_w32(ctx, rec + CREC_FLAGS, g_u32(ctx, rec + CREC_FLAGS) | CREC_MOVABLE);
                    }
                }
            }
        }
    }
    port_frame_leave(ctx, MOVE_FRAME);
}

/* =====================================================================================
 * 0x801F1DE4  PSO3_CardReq_MoveCard_MarkMovableCells  (45 instructions)
 * r3 = the request object, r4 = a cost limit. Gathers the request's player data (virtual method +0x58, vtable at +8;
 * the player slot record 0x801E5F88; 0x801E5E54; the slot's card-state lookups 0x801EF3B0 / 0x801DD2DC / 0x801EE3DC) and
 * hands them to MarkMovable(mode = the word at +0x2C, card-state, ...). Result: that call's.
 * ===================================================================================== */
enum { CREQ_MODE = 0x2C };      /* the request object: word passed on as the mode */

void port_CardReq_MoveCard_MarkMovableCells(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    const u32 limit = ctx->gpr[4];
    /* gather the player data, then hand everything to MarkMovable */
    const u32 r27 = vcall8(ctx, self, VT_PLAYER_DATA);
    const u32 r28 = guest_call(ctx, K_Battle_PlayerSlot, self);
    const u32 t = guest_call(ctx, K_Battle_PlayerSlot, self);
    const u32 r29 = guest_call(ctx, PSO3_ActionList_FindActive_Thunk, t);
    const u32 r30 = guest_call(ctx, PSO3_Object_GetByIndex5c_801EF3B0, guest_call(ctx, K_Battle_PlayerSlot, self), 0xFFFFFFFFu);
    const u32 r31 = (u32)(s32)(s16)guest_call(ctx, PSO3_Card_GetSeatIndex_801DD2DC, guest_call(ctx, K_Battle_PlayerSlot, self));
    const u32 r4 = guest_call(ctx, PSO3_Battle_GetPlayerField234, guest_call(ctx, K_Battle_PlayerSlot, self), 0xFFFFFFFFu);
    ctx->gpr[3] = guest_call(ctx, PSO3_CardReq_MoveCard_MarkMovable, g_u32(ctx, self + CREQ_MODE), r4, r31, r30, limit, r29, r28 + BCTX_CARD_STATE, r27);
}

/* =====================================================================================
 * 0x801F331C  PSO3_CardReq_SetCard_MarkPlayableCards  (59 instructions)
 * r3 = the request object, r4 = a value passed on. Looks up the record for (+0x18, +0x14) with 0x801E5ED8 (its halfword +8
 * is the card id, or -1 when there is none), then gathers the player data as MarkMovableCells does (virtual +0x58,
 * 0x801E5E54, the slot record, 0x801EE460 / 0x801EF394 / 0x801EF3B0 / 0x801DD2DC) and calls 0x801F2D28(word +0x28, ...)
 * with the card id and the virtual-call value passed on the stack at sp+8 / sp+0xC. Frame 0x40.
 * ===================================================================================== */
enum {
    SETCARD_FRAME       = 0x40,
    SETCARD_STK_PLAYER_DATA = 0x08,     /* sp: the virtual-call value, passed on the stack */
    SETCARD_STK_CARD_ID = 0x0C,         /* sp: the card id (-1 = none) */
    SETCARD_REQ_FIELD_14 = 0x14,        /* the request object: second lookup key */
    SETCARD_REQ_FIELD_18 = 0x18,        /* the request object: first lookup key */
    SETCARD_REQ_FIELD_28 = 0x28,        /* the request object: word passed on first */
};

void port_CardReq_SetCard_MarkPlayableCards(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    const u32 a4 = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, SETCARD_FRAME);

    /* the card id of the record for the request's keys, -1 when there is none */
    const u32 rec = guest_call(ctx, PSO3_ActionPool_FindCard, self, g_u32(ctx, self + SETCARD_REQ_FIELD_18), g_u32(ctx, self + SETCARD_REQ_FIELD_14));
    u32 cardId = 0xFFFFFFFFu;
    if (rec != 0) cardId = (u32)g_s16(ctx, rec + CREC_CARD_ID);
    /* gather the player data the same way MarkMovableCells does */
    const u32 r26 = vcall8(ctx, self, VT_PLAYER_DATA);
    const u32 r27 = guest_call(ctx, PSO3_ActionList_FindActive_Thunk, self);
    const u32 r28 = guest_call(ctx, K_Battle_PlayerSlot, self);
    const u32 r29 = guest_call(ctx, PSO3_AI_Sim_GetPlayerField228_801EE460, guest_call(ctx, K_Battle_PlayerSlot, self), 0xFFFFFFFFu);
    const u32 r30 = guest_call(ctx, PSO3_Battle_GetPlayerTeam_801EF394, guest_call(ctx, K_Battle_PlayerSlot, self), 0xFFFFFFFFu);
    const u32 r31 = guest_call(ctx, PSO3_Object_GetByIndex5c_801EF3B0, guest_call(ctx, K_Battle_PlayerSlot, self), 0xFFFFFFFFu);
    const u32 dd = guest_call(ctx, PSO3_Card_GetSeatIndex_801DD2DC, guest_call(ctx, K_Battle_PlayerSlot, self));
    g_w32(ctx, sp + SETCARD_STK_PLAYER_DATA, r26);
    g_w32(ctx, sp + SETCARD_STK_CARD_ID, cardId);
    ctx->gpr[3] = guest_call(ctx, PSO3_HandUI_MarkPlayableCard, g_u32(ctx, self + SETCARD_REQ_FIELD_28), (u32)(s32)(s16)dd, r31, r30, r29, r28 + BCTX_CARD_STATE, a4, r27);
    port_frame_leave(ctx, SETCARD_FRAME);
}

/* =====================================================================================
 * 0x801F7E74  PSO3_TCFigureClaw_AnimateUvScroll  (24 instructions)
 * When the frame counter (r13-0x5BB4) differs from the last one seen (r13-0x4840): remembers it and, if the texture
 * record at 0x8046EE54 has a texture (+0), calls 0x801498B0(texture, halfword +8, halfword +0xA, halfword +0xC as unsigned).
 * ===================================================================================== */
#define CLAW_LAST_TICK     SMALL_DATA(-0x4840)     /* r13-0x4840: the last frame counter seen */
#define CLAW_TEX_RECORD    G_CLAW_TEX_RECORD             /* the texture record: texture at +0, then three shorts */
enum { CLAWREC_TEXTURE = 0x00, CLAWREC_SHIFT_A = 0x08, CLAWREC_SHIFT_B = 0x0A, CLAWREC_SHIFT_C = 0x0C };

void port_TCFigureClaw_AnimateUvScroll(CPUState* ctx)
{
    /* once per new frame counter value */
    const u32 last = g_u32(ctx, CLAW_LAST_TICK);
    const u32 frame = g_u32(ctx, G_GAME_FIGURE_TICK);
    if ((s32)last == (s32)frame) return;
    g_w32(ctx, CLAW_LAST_TICK, frame);
    const u32 rec = CLAW_TEX_RECORD;
    const u32 tex = g_u32(ctx, rec + CLAWREC_TEXTURE);
    if (tex == 0) return;
    const u32 w = (u32)g_s16(ctx, rec + CLAWREC_SHIFT_C) & 0xFFFFu;
    guest_call(ctx, PSO3_Ui2D_ShiftGroupVertices, tex, (u32)g_s16(ctx, rec + CLAWREC_SHIFT_A), (u32)g_s16(ctx, rec + CLAWREC_SHIFT_B), w);
}

/* =====================================================================================
 * 0x801FFCC8  PSO3_TCFigureHumor_CanUseCard  (25 instructions)
 * r3 = the figure, r4 = a card id. Takes the figure's owner (0x802109FC(figure, -1)) and its record (0x80144FA0); if that
 * record's halfword +4 is 1 the answer is 1; otherwise 1 when the card (normalised by 0x801E9C00) resolves with
 * 0x801E9A58(card, 0), else 0.
 * ===================================================================================== */
void port_TCFigureHumor_CanUseCard(CPUState* ctx)
{
    const u32 fig = ctx->gpr[3];
    const u32 card = ctx->gpr[4];
    const u32 owner = guest_call(ctx, K_Figure_GetOwner, fig, 0xFFFFFFFFu);
    const u32 rec = guest_call(ctx, K_GetPtr_144FA0, owner);
    /* a record with field 4 == 1 can always use the card */
    if (g_s16(ctx, rec + CREC_FIELD_4) == 1) { ctx->gpr[3] = 1; return; }
    const u32 id = guest_call(ctx, K_Card_Normalize, card);
    ctx->gpr[3] = (guest_call(ctx, K_Card_Resolve, id, 0u) != 0) ? 1u : 0u;
}

/* =====================================================================================
 * 0x801FFD2C  PSO3_TCFigureHumor_SetEquipVisualForCard  (121 instructions)
 * r4 = the figure, r5 = a card request record (halfword +8 = card id). Normalises the card id (0x801E9C00) and, if it
 * resolves (0x801E9A58 writes a halfword at sp+8), uses the resolved id. Looks the definition up (0x801E97F0(id, -1)); no
 * definition: returns 0. A definition of type 0 (byte +0x44) sets the plain visual (0x80209998(figure, 0, 0, id)) and returns 1.
 * Otherwise by the definition's class (halfword +0x96): 0..2 and 0x18..0x1A look the card up in the 0xD9-entry table at
 * 0x8041688C (id, value) and set visual 0 to the value; 0x15 uses the 0x11-entry table at 0x80416F54 (visual 1, value << 16
 * | 2); 0x17 the 0x1E-entry table at 0x80416FDC (visual 2, (value & 0xFFFF) | 0x50000). Returns 1 on a match, else 0.
 * Frame 0x20 (the resolved id at sp+8).
 * ===================================================================================== */
#define EQUIP_TABLE_B      G_EQUIP_TABLE_B     /* 0x11 (card id, value) pairs: visual slot 1 */
#define EQUIP_TABLE_C      G_EQUIP_TABLE_C     /* 0x1E (card id, value) pairs: visual slot 2 */
enum {
    EQUIP_FRAME         = 0x20,
    EQUIP_STK_RESOLVED  = 0x08,     /* sp: the resolved card id (halfword) */
    EQUIP_COUNT_A       = 0xD9,     /* entries of G_SCWEAPON_TABLE */
    EQUIP_COUNT_B       = 0x11,
    EQUIP_COUNT_C       = 0x1E,
    EQUIP_ENTRY_SIZE    = 8,        /* s32 card id, u32 value */
};

static int equip_table(CPUState* ctx, u32 table, u32 count, s32 id, u32* value)
{
    for (u32 i = 0, off = 0; i < count; i++, off += EQUIP_ENTRY_SIZE) {
        if (id == g_s32(ctx, table + off)) { *value = g_u32(ctx, table + off + 4); return 1; }
    }
    return 0;
}

void port_TCFigureHumor_SetEquipVisualForCard(CPUState* ctx)
{
    const u32 fig = ctx->gpr[4];
    const u32 req = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, EQUIP_FRAME);
    u32 result = 0;

    /* normalise the card id; a card that borrows another's visuals resolves to the borrowed id */
    u32 id = guest_call(ctx, K_Card_Normalize, (u32)g_s16(ctx, req + CREC_CARD_ID));
    if (guest_call(ctx, K_Card_Resolve, id, sp + EQUIP_STK_RESOLVED) != 0) id = (u32)g_s16(ctx, sp + EQUIP_STK_RESOLVED);
    const u32 def = guest_call(ctx, K_Card_Lookup, id, 0xFFFFFFFFu);
    if (def != 0) {
        const s32 sid = (s32)(s16)id;
        u32 v = 0;
        if (g_s8(ctx, def + CARDDEF_TYPE) == 0) {
            guest_call(ctx, PSO3_TCFigureCreatureBase_EquipVisual_SetSlot, fig, 0u, 0u, (u32)g_s16(ctx, req + CREC_CARD_ID));
            result = 1;
        } else {
            const s32 cls = g_s16(ctx, def + CARDDEF_CLASS);
            int kind = -1;                          /* 0 = table A, 1 = table B, 2 = table C */
            if (cls == 0x16) kind = -1;
            else if (cls >= 0x16) { if (cls < 0x1B) kind = (cls >= 0x18) ? 0 : 2; }
            else if (cls >= 3) { if (cls >= 0x15) kind = 1; }
            else if (cls >= 0) kind = 0;
            if (kind == 0 && equip_table(ctx, G_SCWEAPON_TABLE, EQUIP_COUNT_A, sid, &v)) {
                guest_call(ctx, PSO3_TCFigureCreatureBase_EquipVisual_SetSlot, fig, 0u, v, (u32)g_s16(ctx, req + CREC_CARD_ID));
                result = 1;
            } else if (kind == 1 && equip_table(ctx, EQUIP_TABLE_B, EQUIP_COUNT_B, sid, &v)) {
                guest_call(ctx, PSO3_TCFigureCreatureBase_EquipVisual_SetSlot, fig, 1u, (v << 16) | 2u, (u32)g_s16(ctx, req + CREC_CARD_ID));
                result = 1;
            } else if (kind == 2 && equip_table(ctx, EQUIP_TABLE_C, EQUIP_COUNT_C, sid, &v)) {
                guest_call(ctx, PSO3_TCFigureCreatureBase_EquipVisual_SetSlot, fig, 2u, (v & 0xFFFFu) | 0x50000u, (u32)g_s16(ctx, req + CREC_CARD_ID));
                result = 1;
            }
        }
    }
    ctx->gpr[3] = result;
    port_frame_leave(ctx, EQUIP_FRAME);
}

/* =====================================================================================
 * 0x8020D6FC  PSO3_TCFigureCreatureBase_ProjectBoardPosToScreen  (133 instructions)
 * r3 = the figure, r4 / r6 = two projection targets (r6 optional), r5 = an output record. Gets the figure's owner
 * (0x802109FC(figure, -1)) and its board position: 0x802102F0(figure, sp+8) fills a record whose floats +8 / +0xC are used if it
 * answers nonzero, else the position is the owner record's signed bytes +0x19 / +0x1A as floats. The position (x, const r2-0x441C, y)
 * is built at sp+0x18 and projected with 0x80219A08(target, sp+0x18, 0) - a zero answer returns 0. If the owner record's byte
 * +0x15 is set, record+4 = 0x801E5178(byte) and the figure's +0x190 / +0x194 remember it, else record+4 = figure +0x190;
 * record +0 and +8 are cleared. With a second target (r6), the same is done with 0x802103F4 and the answer is whether
 * that projection also worked. Returns 1 on success. Frame 0x60; f31 is saved and restored (the position x lives in it).
 * ===================================================================================== */
enum {
    PROJ_FRAME          = 0x60,
    PROJ_STK_QUERY      = 0x08,     /* sp: the position record the walk queries fill */
    PROJ_STK_QUERY_X    = 0x10,     /* sp: its x float (record +8) */
    PROJ_STK_QUERY_Y    = 0x14,     /* sp: its y float (record +0xC) */
    PROJ_STK_POS        = 0x18,     /* sp: the position (x, constant, y) that is projected */
    PROJ_STK_POS_Y      = 0x1C,
    PROJ_STK_POS_Z      = 0x20,
    PROJ_STK_SAVE_F31   = 0x50,
    PROJ_STK_MAGIC_A    = 0x28,     /* sp: the int -> float scratch doubles */
    PROJ_STK_MAGIC_B    = 0x30,
    FIG_TEAM_INDEX      = 0x190,    /* figure: remembered team index */
    FIG_TEAM_MASK       = 0x194,    /* figure: remembered team mask byte */
    PROJOUT_ZERO_0      = 0x00,     /* output record: cleared */
    PROJOUT_TEAM_INDEX  = 0x04,
    PROJOUT_ZERO_8      = 0x08,     /* output record: cleared */
};

/* the board position for a projection: from the 0x1xx query record at sp+8 when `queried`, else from the owner record's bytes;
 * the three floats of the projected position go to sp+0x18 */
static void proj_build(CPUState* ctx, u32 sp, int queried, u32 owner, u32 magicA, u32 magicB)
{
    u32 xbits, ybits;
    if (queried) {
        xbits = g_u32(ctx, sp + PROJ_STK_QUERY_X);
        ybits = g_u32(ctx, sp + PROJ_STK_QUERY_Y);
    } else {
        union { f32 f; u32 u; } x, y;
        u32 p = guest_call(ctx, K_GetPtr_144FA0, owner);
        x.f = (f32)magic_s8(ctx, sp + magicA, g_s8(ctx, p + CREC_CELL_X));
        p = guest_call(ctx, K_GetPtr_144FA0, owner);
        y.f = (f32)magic_s8(ctx, sp + magicB, g_s8(ctx, p + CREC_CELL_Y));
        xbits = x.u; ybits = y.u;
    }
    g_w32(ctx, sp + PROJ_STK_POS, xbits);
    copy_word(ctx, sp + PROJ_STK_POS_Y, G_F_OFFSET_XY);       /* f32 0.0: the height */
    g_w32(ctx, sp + PROJ_STK_POS_Z, ybits);
}

void port_TCFigureCreatureBase_ProjectBoardPosToScreen(CPUState* ctx)
{
    const u32 fig = ctx->gpr[3], t1 = ctx->gpr[4], outRec = ctx->gpr[5], t2 = ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, PROJ_FRAME);
    const f64 save_ps0 = ctx->fpr[31], save_ps1 = ctx->ps1[31];
    port_save_fpr(ctx, sp + PROJ_STK_SAVE_F31, 31);
    u32 result;

    /* project the first target from the end of the walk path */
    const u32 owner = guest_call(ctx, K_Figure_GetOwner, fig, 0xFFFFFFFFu);
    int q = guest_call(ctx, PSO3_TCFigureCreatureBase_MovePath_GetLastWalk, fig, sp + PROJ_STK_QUERY) != 0;
    proj_build(ctx, sp, q, owner, PROJ_STK_MAGIC_A, PROJ_STK_MAGIC_B);
    if (guest_call(ctx, PSO3_Battle_ProjectToScreen, t1, sp + PROJ_STK_POS, 0u) == 0) {
        result = 0;
    } else {
        u32 p = guest_call(ctx, K_GetPtr_144FA0, owner);
        /* a set team mask is converted and remembered on the figure, otherwise the remembered index is used */
        if (g_s8(ctx, p + CREC_TEAM_MASK) != 0) {
            p = guest_call(ctx, K_GetPtr_144FA0, owner);
            const u32 b = (u32)g_s8(ctx, p + CREC_TEAM_MASK);
            const u32 v = guest_call(ctx, PSO3_TeamMask_ToIndex_Thunk, b);
            g_w32(ctx, outRec + PROJOUT_TEAM_INDEX, v);
            g_w32(ctx, fig + FIG_TEAM_INDEX, g_u32(ctx, outRec + PROJOUT_TEAM_INDEX));
            g_w32(ctx, fig + FIG_TEAM_MASK, b);
        } else {
            g_w32(ctx, outRec + PROJOUT_TEAM_INDEX, g_u32(ctx, fig + FIG_TEAM_INDEX));
        }
        g_w32(ctx, outRec + PROJOUT_ZERO_0, 0);
        g_w32(ctx, outRec + PROJOUT_ZERO_8, 0);
        if (t2 == 0) {
            result = 1;
        } else {
            /* the second target is projected from the start of the walk path */
            q = guest_call(ctx, PSO3_TCFigureCreatureBase_MovePath_GetFirstWalk, fig, sp + PROJ_STK_QUERY) != 0;
            proj_build(ctx, sp, q, owner, PROJ_STK_MAGIC_B, PROJ_STK_MAGIC_A);
            result = (guest_call(ctx, PSO3_Battle_ProjectToScreen, t2, sp + PROJ_STK_POS, 0u) != 0) ? 1u : 0u;
        }
    }
    ctx->gpr[3] = result;
    ctx->fpr[31] = save_ps0;
    ctx->ps1[31] = (f64)(f32)save_ps1;
    port_frame_leave(ctx, PROJ_FRAME);
}

/* =====================================================================================
 * 0x80211B44  PSO3_CardFigure_ComputeOverlayTransformAlt  (77 instructions)
 * r3 = a model-list record (+0 byte 1, +1 byte 0xC, +4 word 0x41 identify the kind, +2 point count, +8 points: 12-byte x,y,z).
 * For that kind: clears the word at +0x458 of the figure state (r13-0x452C), loads the matrix of r13-0x4534 (0x80386FE8), pushes
 * it (0x803881B4), sets the unit matrix (0x803879A8(0, r13-0x453C)) and transforms every point twice (0x80386F90 into sp+8 and
 * again in place with matrix 0), tracking the largest and smallest z (sp+0x10) from the constant at r2-0x441C; pops the matrix
 * (0x80388200) and widens the figure state's max z (+0x46C: when the new max is greater, or the stored value equals the
 * constant r2-0x43F4) and min z (+0x470: when smaller, or equal to the constant r2-0x43F0). Frame 0x40; f30 / f31 saved.
 * ===================================================================================== */
#define OVERLAY_MODEL_PTR  SMALL_DATA(-0x4534)    /* r13-0x4534: the model whose matrix is used */
enum {
    OVERLAY_FRAME       = 0x40,
    OVERLAY_STK_POINT   = 0x08,     /* sp: the transformed point (x, y, z) */
    OVERLAY_STK_POINT_Z = 0x10,
    OVERLAY_STK_SAVE_F31 = 0x30,
    OVERLAY_STK_SAVE_F30 = 0x20,
    OVERLAY_POINT_SIZE  = 0x0C,     /* a point: three floats */
    MLIST_KIND_BYTE0    = 0x00,     /* model-list record: u8, 1 for this kind */
    MLIST_KIND_BYTE1    = 0x01,     /* u8, 0xC for this kind */
    MLIST_COUNT         = 0x02,     /* u16 point count */
    MLIST_KIND_WORD     = 0x04,     /* word, 0x41 for this kind */
    MLIST_POINTS        = 0x08,     /* pointer to the points */
    OVFIG_CLEARED       = 0x458,    /* figure state: word cleared */
    OVFIG_MAX_Z         = 0x46C,    /* figure state: f32 largest z */
    OVFIG_MIN_Z         = 0x470,    /* figure state: f32 smallest z */
};

void port_CardFigure_ComputeOverlayTransformAlt(CPUState* ctx)
{
    const u32 rec = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, OVERLAY_FRAME);
    const f64 s31_0 = ctx->fpr[31], s31_1 = ctx->ps1[31], s30_0 = ctx->fpr[30], s30_1 = ctx->ps1[30];
    port_save_fpr(ctx, sp + OVERLAY_STK_SAVE_F31, 31);
    port_save_fpr(ctx, sp + OVERLAY_STK_SAVE_F30, 30);

    if (g_u8(ctx, rec + MLIST_KIND_BYTE0) == 1 && g_u8(ctx, rec + MLIST_KIND_BYTE1) == 0xC && g_u32(ctx, rec + MLIST_KIND_WORD) == 0x41) {
        u32 pt = g_u32(ctx, rec + MLIST_POINTS);
        g_w32(ctx, g_u32(ctx, G_GAME_OVERLAY_FIG) + OVFIG_CLEARED, 0);
        u32 n = g_u16(ctx, rec + MLIST_COUNT);
        /* push the model's matrix and set the unit matrix */
        guest_call(ctx, PSO3_Nj_GetMatrix_80386FE8, g_u32(ctx, OVERLAY_MODEL_PTR));
        guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
        guest_call(ctx, PSO3_Nj_SetMatrix_803879A8, 0u, g_u32(ctx, G_GAME_OVERLAY_VIEW_MTX));
        /* transform every point twice, tracking the largest (f31) and smallest (f30) z, both starting at f32 0.0 */
        f64 f31 = lfs(ctx, G_F_OFFSET_XY);
        f64 f30 = f31;
        while (n != 0) {
            n--;
            guest_call(ctx, PSO3_Nj_CalcPoint_80386F90, g_u32(ctx, OVERLAY_MODEL_PTR), pt, sp + OVERLAY_STK_POINT);
            guest_call(ctx, PSO3_Nj_CalcPoint_80386F90, 0u, sp + OVERLAY_STK_POINT, sp + OVERLAY_STK_POINT);
            const f64 z = lfs(ctx, sp + OVERLAY_STK_POINT_Z);
            if (z > f31) f31 = z;
            if (z < f30) f30 = z;
            pt += OVERLAY_POINT_SIZE;
        }
        guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
        /* widen the figure state's z range (f32 500.0 / -500.0 are the "unset" values) */
        u32 st = g_u32(ctx, G_GAME_OVERLAY_FIG);
        f64 cur = lfs(ctx, st + OVFIG_MAX_Z);
        if (f31 > cur || lfs(ctx, G_POOL_BAND_UNSET_43F4) == cur) stfs(ctx, st + OVFIG_MAX_Z, f31);
        st = g_u32(ctx, G_GAME_OVERLAY_FIG);
        cur = lfs(ctx, st + OVFIG_MIN_Z);
        if (f30 < cur || lfs(ctx, G_POOL_NONE_43F0) == cur) stfs(ctx, st + OVFIG_MIN_Z, f30);
    }
    ctx->fpr[31] = s31_0; ctx->ps1[31] = (f64)(f32)s31_1;
    ctx->fpr[30] = s30_0; ctx->ps1[30] = (f64)(f32)s30_1;
    port_frame_leave(ctx, OVERLAY_FRAME);
}

/* =====================================================================================
 * 0x80212C34  PSO3_TCardReadyFrame_DrawSpriteIcon  (89 instructions)
 * r3 = the icon, f1 = a scale (kept in f31), f2 = an alpha factor. With a colour word (+0x54) whose top byte is nonzero and a
 * sprite index (+0x30) in 0..0x11: builds a colour (alpha = 0x803406D8(const r2-0x436C * f2) in the top byte, then 0xFFFFFF)
 * mixed by 0x80228548(colour, +0x54), copies the position (0x8000EF4C(sp+0x34, icon+0x5C)), adds the offset (+0x7C) to x / y and a
 * constant (r2-0x4368) to z, asks the sprite layout 0x80226004(sprite, +0x34 + +0x38, ...six outputs sp+0x18..0x30, the stack
 * arguments sp+8 = &sp+0x1C, sp+0xC = 1, sp+0x10 = 0), scales the layout (width +0x78 * f31, (1 - f31 * +0x78)) into the position
 * and draws it with 0x80226C34(position, colour, sprite, (+0x34 + +0x38) | 0x08000000, 1; f1 = f2 = +0x78 * f31).
 * Frame 0x60; f31 saved and restored.
 * ===================================================================================== */
#define ICON_ALPHA_SCALE   CONST_POOL(-0x436C)     /* f32 255.0 */
#define ICON_Z_BIAS        CONST_POOL(-0x4368)     /* f32 0.001: added to z */
#define ICON_ONE           CONST_POOL(-0x4380)     /* f32 1.0 */
#define ICON_QUARTER       CONST_POOL(-0x4370)     /* f32 0.25 */
enum {
    ICON_FRAME          = 0x60,
    ICON_STK_ARG_8      = 0x08,     /* sp: stack arguments of the layout call */
    ICON_STK_ARG_C      = 0x0C,
    ICON_STK_ARG_10     = 0x10,
    ICON_STK_LAYOUT_1C  = 0x1C,     /* sp: layout outputs (x scale at +0x1C, y scale at +0x20) */
    ICON_STK_LAYOUT_20  = 0x20,
    ICON_STK_OUT_18     = 0x18,
    ICON_STK_OUT_24     = 0x24,
    ICON_STK_OUT_28     = 0x28,
    ICON_STK_OUT_2C     = 0x2C,
    ICON_STK_OUT_30     = 0x30,
    ICON_STK_POS_X      = 0x34,     /* sp: the position copied from the icon, then adjusted */
    ICON_STK_POS_Y      = 0x38,
    ICON_STK_POS_Z      = 0x3C,
    ICON_STK_SAVE_F31   = 0x50,
    ICON_SPRITE         = 0x30,     /* icon: s32 sprite index (0..0x11) */
    ICON_FLAGS_A        = 0x34,     /* icon: word, summed with ICON_FLAGS_B */
    ICON_FLAGS_B        = 0x38,
    ICON_COLOUR         = 0x54,     /* icon: colour word, top byte = alpha */
    ICON_POS            = 0x5C,     /* icon: position (3 floats) */
    ICON_SCALE          = 0x78,     /* icon: f32 */
    ICON_OFFSET         = 0x7C,     /* icon: f32 x / y offset */
    ICON_SPRITE_COUNT   = 0x12,
    ICON_DRAW_FLAG      = 0x08000000,
};

void port_TCardReadyFrame_DrawSpriteIcon(CPUState* ctx)
{
    const u32 icon = ctx->gpr[3];
    const f64 arg1 = ctx->fpr[1], arg2 = ctx->fpr[2];
    const u32 sp = port_frame_enter(ctx, ICON_FRAME);
    const f64 save_ps0 = ctx->fpr[31], save_ps1 = ctx->ps1[31];
    port_save_fpr(ctx, sp + ICON_STK_SAVE_F31, 31);

    u32 colour = g_u32(ctx, icon + ICON_COLOUR);
    const f64 f31 = arg1;
    const s32 sprite = g_s32(ctx, icon + ICON_SPRITE);
    if ((colour & 0xFF000000u) != 0 && sprite >= 0 && sprite < ICON_SPRITE_COUNT) {
        /* colour: alpha = 255 * alpha factor in the top byte, mixed with the icon colour */
        setf(ctx, 1, fmuls(lfs(ctx, ICON_ALPHA_SCALE), arg2));
        const u32 a = guest_call(ctx, SDK___cvt_fp2unsigned);
        colour = guest_call(ctx, PSO3_Color_Modulate_80228548, (a << 24) | 0x00FFFFFFu, colour);
        /* the draw position: the icon's position plus its x / y offset, z nudged by a small bias */
        guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + ICON_STK_POS_X, icon + ICON_POS);
        const f64 off = lfs(ctx, icon + ICON_OFFSET);
        const f64 px = fadds(lfs(ctx, sp + ICON_STK_POS_X), off);
        const f64 py = fadds(lfs(ctx, sp + ICON_STK_POS_Y), off);
        const f64 pz = fadds(lfs(ctx, sp + ICON_STK_POS_Z), lfs(ctx, ICON_Z_BIAS));
        stfs(ctx, sp + ICON_STK_POS_X, px);
        stfs(ctx, sp + ICON_STK_POS_Y, py);
        stfs(ctx, sp + ICON_STK_POS_Z, pz);
        /* ask the sprite layout (six outputs; three more arguments on the stack) */
        g_w32(ctx, sp + ICON_STK_ARG_8, sp + ICON_STK_LAYOUT_1C);
        g_w32(ctx, sp + ICON_STK_ARG_C, 1);
        g_w32(ctx, sp + ICON_STK_ARG_10, 0);
        guest_call(ctx, PSO3_BattleRes_GetSpriteUV_80226004, g_u32(ctx, icon + ICON_SPRITE), g_u32(ctx, icon + ICON_FLAGS_B) + g_u32(ctx, icon + ICON_FLAGS_A),
                   sp + ICON_STK_OUT_18, sp + ICON_STK_OUT_30, sp + ICON_STK_OUT_2C, sp + ICON_STK_OUT_28, sp + ICON_STK_OUT_24, sp + ICON_STK_LAYOUT_20);
        /* scale the layout by (1 - scale * icon scale) and move the position by a quarter of it */
        const f64 w = lfs(ctx, icon + ICON_SCALE);
        const f64 prod = fmuls(w, f31);
        const f64 k = fnmsubs(ctx, f31, w, lfs(ctx, ICON_ONE));
        const f64 f4 = fmuls(lfs(ctx, sp + ICON_STK_LAYOUT_20), k);
        const f64 f2 = fmuls(lfs(ctx, sp + ICON_STK_LAYOUT_1C), k);
        const f64 c5 = lfs(ctx, ICON_QUARTER);
        const f64 nx = fmadds(ctx, c5, f4, lfs(ctx, sp + ICON_STK_POS_X));
        const f64 ny = fmadds(ctx, c5, f2, lfs(ctx, sp + ICON_STK_POS_Y));
        stfs(ctx, sp + ICON_STK_POS_X, nx);
        stfs(ctx, sp + ICON_STK_POS_Y, ny);
        /* draw it; f1 = f2 = icon scale * f31 */
        const u32 sum = g_u32(ctx, icon + ICON_FLAGS_B) + g_u32(ctx, icon + ICON_FLAGS_A);
        setf(ctx, 1, prod);
        setf(ctx, 2, prod);
        guest_call(ctx, PSO3_CardModTex_QueueSprite_80226C34, sp + ICON_STK_POS_X, colour, g_u32(ctx, icon + ICON_SPRITE), sum | ICON_DRAW_FLAG, 1u);
    }
    ctx->fpr[31] = save_ps0;
    ctx->ps1[31] = (f64)(f32)save_ps1;
    port_frame_leave(ctx, ICON_FRAME);
}

/* =====================================================================================
 * 0x80213720  PSO3_TCAeFrmBigCard_Render  (8 instructions)
 * Tail-calls 0x8021DEB0 with the same object and returns its result.
 * ===================================================================================== */
void port_TCAeFrmBigCard_Render(CPUState* ctx)
{
    ctx->gpr[3] = guest_call(ctx, PSO3_TCAeFrm_Render_8021DEB0, ctx->gpr[3]);
}

/* =====================================================================================
 * 0x80213740  PSO3_TCAeFrmBigCard_IsNoCardShown  (10 instructions)
 * Returns 1 when 0x802145F0(object) is 0, else 0.
 * ===================================================================================== */
void port_TCAeFrmBigCard_IsNoCardShown(CPUState* ctx)
{
    ctx->gpr[3] = (guest_call(ctx, PSO3_Object_Check6cPositive, ctx->gpr[3]) == 0) ? 1u : 0u;
}

/* =====================================================================================
 * 0x80213DCC  PSO3_TCAeFrmBigCard_GetShownCardFlag  (41 instructions)
 * r3 = the frame. Gets the player slot (halfword +4 of the record 0x802132E4(frame)) and the card object for it
 * (0x801DD254(0x80201DA0(frame), slot)). The answer is the word at +0x17C, except when the slot is below 4 and
 * 0x800C89C8(slot) is nonzero: then it is 0 unless the card object exists and its virtual method +0x14 (vtable at +8)
 * returns 8.
 * ===================================================================================== */
enum { BIGCARD_SHOWN_FLAG = 0x17C, BIGCARD_SLOT_LIMIT = 4, BIGCARD_VF_KIND_SHOWN = 8 };

void port_TCAeFrmBigCard_GetShownCardFlag(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    u32 rec = guest_call(ctx, PSO3_TCAeFrm_GetRectPtr_802132E4, self);
    const u32 slot0 = (u32)g_s16(ctx, rec + CREC_FIELD_4);
    const u32 owner = guest_call(ctx, PSO3_TCFrameItem_Get_20_80201DA0, self);
    const u32 card = guest_call(ctx, PSO3_TObject_CallVf12_801DD254, owner, slot0);

    rec = guest_call(ctx, PSO3_TCAeFrm_GetRectPtr_802132E4, self);
    if (g_s16(ctx, rec + CREC_FIELD_4) < BIGCARD_SLOT_LIMIT) {
        rec = guest_call(ctx, PSO3_TCAeFrm_GetRectPtr_802132E4, self);
        if (guest_call(ctx, PSO3_GameData_TestFlags10_ThunkF, (u32)g_s16(ctx, rec + CREC_FIELD_4)) != 0) {
            if (card == 0 || (s32)vcall8(ctx, card, VT_CARD_KIND) != BIGCARD_VF_KIND_SHOWN) { ctx->gpr[3] = 0; return; }
        }
    }
    ctx->gpr[3] = g_u32(ctx, self + BIGCARD_SHOWN_FLAG);
}

/* =====================================================================================
 * 0x80214594  PSO3_Object_CheckFieldC  (19 instructions)
 * r3 = the object. Returns 1 (as a byte) when 0x802145E0(object) is >= 0 and the signed halfword at +0xC is not -1, else 0.
 * ===================================================================================== */
enum { OBJ_FIELD_C = 0x0C };      /* s16, -1 = none */

void port_Object_CheckFieldC(CPUState* ctx)
{
    const u32 obj = ctx->gpr[3];
    u32 r = 0;
    if ((s32)guest_call(ctx, PSO3_Object_Get0WordD, obj) >= 0 && g_s16(ctx, obj + OBJ_FIELD_C) != -1) r = 1;
    ctx->gpr[3] = r;
}

/* =====================================================================================
 * 0x8021462C  PSO3_DiceFrame_TrackRoll  (78 instructions)
 * r3 = the tracker (three roll words at +0, +4, +8 and a countdown at +0xC), r4 = the newest roll (negative = none),
 * r5 = the frame object. Pushes the roll history (word +8 = +4, +4 = +0, +0 = r4). If the frame object is active
 * (0x80214F18(frame) has a top-nibble bit), the roll is >= 0 and the three words are not all alike in adjacent pairs
 * (+0 != +4 and +4 != +8), the countdown is set to 10, else it counts down towards 0. When active and the countdown is
 * nonzero it starts the sound effect 0x80130424(0x5144A, 0x8021AB20(0x80201DA0(frame)), 0, 0, 0); when active, the roll is
 * >= 0, +0 != +4 and the countdown is 0 it starts 0x80130608(0x51453, 0, -1000, 0).
 * ===================================================================================== */
enum {
    DICE_ROLL_NEWEST    = 0x00,     /* tracker: the three most recent rolls */
    DICE_ROLL_PREV      = 0x04,
    DICE_ROLL_OLDEST    = 0x08,
    DICE_COUNTDOWN      = 0x0C,     /* tracker: frames left of the "rolling" sound */
    DICE_COUNTDOWN_START = 10,
    DICE_ACTIVE_MASK    = 0xF0000000u,     /* top nibble of the frame's state word */
};
#define SE_5144A    0x5144Au        /* the rolling sound effect */
#define SE_51453    0x51453u        /* the sound effect for a new roll */

static int dice_active(CPUState* ctx, u32 frame) { return (guest_call(ctx, PSO3_Object_Get54, frame) & DICE_ACTIVE_MASK) != 0; }

void port_DiceFrame_TrackRoll(CPUState* ctx)
{
    const u32 t = ctx->gpr[3];
    const s32 roll = (s32)ctx->gpr[4];
    const u32 frame = ctx->gpr[5];

    /* push the roll history */
    g_w32(ctx, t + DICE_ROLL_OLDEST, g_u32(ctx, t + DICE_ROLL_PREV));
    g_w32(ctx, t + DICE_ROLL_PREV, g_u32(ctx, t + DICE_ROLL_NEWEST));
    g_w32(ctx, t + DICE_ROLL_NEWEST, (u32)roll);

    /* a changing roll restarts the countdown, otherwise it runs down */
    if (dice_active(ctx, frame) && roll >= 0
        && g_s32(ctx, t + DICE_ROLL_NEWEST) != g_s32(ctx, t + DICE_ROLL_PREV) && g_s32(ctx, t + DICE_ROLL_PREV) != g_s32(ctx, t + DICE_ROLL_OLDEST)) {
        g_w32(ctx, t + DICE_COUNTDOWN, DICE_COUNTDOWN_START);
    } else {
        const u32 c = g_u32(ctx, t + DICE_COUNTDOWN);
        if ((s32)c != 0) g_w32(ctx, t + DICE_COUNTDOWN, c - 1);
    }
    /* while counting: the rolling sound */
    if (dice_active(ctx, frame) && g_s32(ctx, t + DICE_COUNTDOWN) != 0) {
        const u32 owner = guest_call(ctx, PSO3_TCFrameItem_Get_20_80201DA0, frame);
        const u32 snd = guest_call(ctx, PSO3_Object_Get66dc_8021AB20, owner);
        guest_call(ctx, PSO3_SE_PlayKeyed_80130424, SE_5144A, snd, 0u, 0u, 0u);
    }
    /* a new roll once the countdown has run out: the roll sound (the -1000 is its pitch / volume argument) */
    if (dice_active(ctx, frame) && roll >= 0 && g_s32(ctx, t + DICE_ROLL_NEWEST) != g_s32(ctx, t + DICE_ROLL_PREV) && g_s32(ctx, t + DICE_COUNTDOWN) == 0) {
        guest_call(ctx, PSO3_SE_Play_80130608, SE_51453, 0u, 0xFFFFFC18u, 0u);
    }
}

/* =====================================================================================
 * 0x802167F4  PSO3_ActionPool_FindDefenseTargets  (63 instructions)
 * r3 = the action pool, r4 / r5 = optional halfword outputs (preset to -1). Scans the pool's records (0x802175C8(pool, i)): the first
 * must be of kind 5 or 6; then each kind-5/6 record up to and including the first kind-5 one that has flag 0x800 in +0x154 is
 * reported: the answer becomes 1, and its halfword +0xC (when it equals the halfword +0x58) goes to *r4, otherwise +0x58 goes to *r5.
 * Returns 1 if any record was reported, else 0.
 * ===================================================================================== */
/* the action pool and its records (0x15C bytes each); see also layout.h THE ACTION RECORD */
enum {
    POOL_RECORDS        = 0x24,     /* pool: pointer to the record array */
    POOL_COUNT          = 0x28,     /* pool: record count */
    AREC_SIZE         = 0x15C,
    AREC_KIND         = 0x00,     /* s32 record kind (1, 5 and 6 are used here) */
    AREC_HANDLE       = 0x0C,     /* s16 */
    AREC_PLAYER      = 0x50,     /* s8 */
    AREC_CARD       = 0x58,     /* s16 */
    AREC_SET_CARD   = 0xF0,     /* s16, -1 = none */
    AREC_COND     = 0x150,    /* s8 */
    AREC_FLAGS        = 0x154,    /* flag word */
    AREC_FIELD_134    = 0x134,    /* word (first field after the 0x134-byte head) */
    AREC_FIELD_138    = 0x138,    /* halfword */
    AREC_IDS          = 0x13A,    /* s16[]: ids (8 bytes copied), as in battle/action.c */
    AREC_IDS_2        = 0x142,    /* the following 8 bytes of the id list */
    AREC_ID_COUNT     = 0x14C,    /* s32 */
    AREC_VALUE_A      = 0x158,    /* u8 (+0x158 / +0x159 copied) */
    ACTKIND_1           = 1,
    ACTKIND_5           = 5,
    ACTKIND_6           = 6,
    ACTF_3              = 0x03,
    ACTF_4              = 0x04,
    ACTF_8              = 0x08,
    ACTF_10             = 0x10,
    ACTF_800            = 0x800,
};

void port_ActionPool_FindDefenseTargets(CPUState* ctx)
{
    const u32 pool = ctx->gpr[3], out1 = ctx->gpr[4], out2 = ctx->gpr[5];
    u32 found = 0;
    if (out1 != 0) g_w16(ctx, out1, 0xFFFF);
    if (out2 != 0) g_w16(ctx, out2, 0xFFFF);

    /* the first record must be of kind 5 or 6 */
    u32 p = guest_call(ctx, K_ActionPool_GetRecord, pool, 0u);
    if (p == 0) { ctx->gpr[3] = 0; return; }
    s32 k = g_s32(ctx, p + AREC_KIND);
    if (k >= 7 || k < 5) { ctx->gpr[3] = 0; return; }

    /* walk the kind-5/6 records, up to and including the first kind-5 one */
    for (u32 i = 0; ; ) {
        p = guest_call(ctx, K_ActionPool_GetRecord, pool, i);
        if (p == 0) break;
        k = g_s32(ctx, p + AREC_KIND);
        if (k != ACTKIND_6 && k != ACTKIND_5) break;
        if ((g_u32(ctx, p + AREC_FLAGS) & ACTF_800) != 0) {
            const s32 a = g_s16(ctx, p + AREC_HANDLE);
            const s32 b = g_s16(ctx, p + AREC_CARD);
            found = 1;
            if (a == b) { if (out1 != 0) g_w16(ctx, out1, (u32)a); }
            else        { if (out2 != 0) g_w16(ctx, out2, (u32)b); }
        }
        i++;
        if (g_s32(ctx, p + AREC_KIND) == ACTKIND_5) break;
    }
    ctx->gpr[3] = found;
}

/* =====================================================================================
 * 0x80216FB0  PSO3_Card_FindBlockingForPlayerAlt  (115 instructions)
 * r3 = the action pool, r4 = a card record (halfword +8 = its owner, -1 = none), r5..r8 = optional word outputs: r5 = number of
 * records whose target (+0xC) is the owner, r6 = number of records whose source (+0x58) is the owner, r7 = the OR of the
 * flag words (+0x154) of the records counted as sources, r8 = a source class (1 same, 2 different). Walks the pool from record 0
 * (0x802175C8): a kind-1 record counts as a source when +0x58 is the owner and as a target when +0xC is; kind-5 / kind-6 records
 * count only when they carry flag 3 or (flag 4 and (byte +0x150 is 0x7E or 0x801EC9A8(byte) is nonzero)); a kind-6 record lets the
 * walk continue to the next record, anything else ends it. For a counted source the class compares 0x80230910 of the
 * owner and of the record's halfword +0xF0 (when that is not -1). Returns 1 if any source or target was found, else 0 (0 also with
 * no owner).
 * ===================================================================================== */
void port_Card_FindBlockingForPlayerAlt(CPUState* ctx)
{
    const u32 pool = ctx->gpr[3], rec = ctx->gpr[4];
    const u32 outTargets = ctx->gpr[5], outSources = ctx->gpr[6], outFlags = ctx->gpr[7], outClass = ctx->gpr[8];

    if (rec == 0 || g_s16(ctx, rec + CREC_CARD_ID) == -1) { ctx->gpr[3] = 0; return; }

    u32 targets = 0, sources = 0, flags = 0, cls = 0, idx = 0, cont = 0;
    u32 p = guest_call(ctx, K_ActionPool_GetRecord, pool, idx);
    while (p != 0) {
        const s32 kind = g_s32(ctx, p + AREC_KIND);
        idx++;
        int asSource = 0;                          /* 1 = the kind-5/6 test, 2 = the kind-1 test, 0 = skip */
        if (kind == ACTKIND_5) asSource = 1;
        else if (kind < 5) { if (kind == ACTKIND_1) asSource = 2; }
        else if (kind < 7) { cont = 1; asSource = 1; }

        if (asSource == 1) {
            /* a kind-5/6 record counts when it carries flag 3, or flag 4 with a blocking condition */
            const u32 fl = g_u32(ctx, p + AREC_FLAGS);
            int ok = 0;
            if ((fl & ACTF_3) != 0) ok = 1;
            else if ((fl & ACTF_4) != 0) {
                const s32 b = g_s8(ctx, p + AREC_COND);
                if (b == 0x7E) ok = 1;
                else if (guest_call(ctx, PSO3_Card_HasBlockingCondition, (u32)b) != 0) ok = 1;
            }
            if (ok) {
                const s32 owner = g_s16(ctx, rec + CREC_CARD_ID);
                flags |= g_u32(ctx, p + AREC_FLAGS);
                if (g_s16(ctx, p + AREC_CARD) == owner) {
                    if (g_s16(ctx, p + AREC_SET_CARD) != -1) {
                        const s32 a = (s16)guest_call(ctx, PSO3_CardHandle_GetPlayerIndex_80230910, (u32)owner);
                        cls = (u32)a;
                        const s32 b = (s16)guest_call(ctx, PSO3_CardHandle_GetPlayerIndex_80230910, (u32)g_s16(ctx, p + AREC_SET_CARD));
                        cls = (b == a) ? 1u : 2u;
                    }
                    sources++;
                }
                if (g_s16(ctx, p + AREC_HANDLE) == g_s16(ctx, rec + CREC_CARD_ID)) targets++;
            }
        } else if (asSource == 2) {
            const s32 owner = g_s16(ctx, rec + CREC_CARD_ID);
            flags |= g_u32(ctx, p + AREC_FLAGS);
            if (g_s16(ctx, p + AREC_CARD) == owner) sources++;
            if (g_s16(ctx, p + AREC_HANDLE) == owner) targets++;
        }
        if (cont == 0) break;
        cont = 0;
        p = guest_call(ctx, K_ActionPool_GetRecord, pool, idx);
    }
    if (outClass != 0) g_w32(ctx, outClass, cls);
    if (outTargets != 0) g_w32(ctx, outTargets, targets);
    if (outSources != 0) g_w32(ctx, outSources, sources);
    if (outFlags != 0) g_w32(ctx, outFlags, flags);
    ctx->gpr[3] = (sources != 0 || targets != 0) ? 1u : 0u;
}

/* =====================================================================================
 * 0x80217360  PSO3_ActionPool_FindNthPhase56Record  (51 instructions)
 * r3 = the action pool, r4 = a source value (-1 = any), r5 = n. Walks the records (0x802175C8) as long as they are kind 5 or 6 (the
 * first must be 5 or 6): the record qualifies when flag 8 is set in +0x154 and the signed byte +0x50 equals r4 (or r4 is -1); the n-th
 * qualifying record is returned. A kind-5 record ends the walk. Returns the record or 0.
 * ===================================================================================== */
void port_ActionPool_FindNthPhase56Record(CPUState* ctx)
{
    const u32 pool = ctx->gpr[3];
    const s32 key = (s32)ctx->gpr[4];
    s32 n = (s32)ctx->gpr[5];

    /* the first record must be of kind 5 or 6 */
    u32 p = guest_call(ctx, K_ActionPool_GetRecord, pool, 0u);
    if (p == 0) { ctx->gpr[3] = 0; return; }
    s32 k = g_s32(ctx, p + AREC_KIND);
    if (k >= 7 || k < 5) { ctx->gpr[3] = 0; return; }

    /* count the qualifying records until one is the n-th; a kind-5 record ends the walk */
    for (u32 i = 0; ; i++) {
        p = guest_call(ctx, K_ActionPool_GetRecord, pool, i);
        if (p == 0) break;
        k = g_s32(ctx, p + AREC_KIND);
        if (k != ACTKIND_6 && k != ACTKIND_5) break;
        if ((g_u32(ctx, p + AREC_FLAGS) & ACTF_8) != 0 && (key == -1 || g_s8(ctx, p + AREC_PLAYER) == key)) {
            const s32 left = n;
            n--;
            if (left == 0) { ctx->gpr[3] = p; return; }
        }
        if (k == ACTKIND_5) break;
    }
    ctx->gpr[3] = 0;
}

/* =====================================================================================
 * 0x802175EC  PSO3_ActionPool_FindFlagged  (22 instructions, a leaf)
 * r3 = the action pool (record array at +0x24, count at +0x28, 0x15C bytes per record). Returns 1 if any kind-5 or kind-6 record has
 * flag 0x10 in its flag word (+0x154), else 0.
 * ===================================================================================== */
void port_ActionPool_FindFlagged(CPUState* ctx)
{
    const u32 pool = ctx->gpr[3];
    const s32 count = g_s32(ctx, pool + POOL_COUNT);
    u32 off = 0;
    for (s32 i = 0; i < count; i++, off += AREC_SIZE) {
        const u32 r = g_u32(ctx, pool + POOL_RECORDS) + off;
        const s32 k = g_s32(ctx, r + AREC_KIND);
        if (k < 7 && k >= 5 && (g_u32(ctx, r + AREC_FLAGS) & ACTF_10) != 0) { ctx->gpr[3] = 1; return; }
    }
    ctx->gpr[3] = 0;
}

/* =====================================================================================
 * 0x802176C4  PSO3_ActionPool_Contains  (16 instructions, a leaf)
 * r3 = the action pool, r4 = a value. Returns 1 if any record's first word (records 0x15C bytes apart from the array at +0x24, count at
 * +0x28) equals the value, else 0.
 * ===================================================================================== */
void port_ActionPool_Contains(CPUState* ctx)
{
    const u32 pool = ctx->gpr[3];
    const s32 v = (s32)ctx->gpr[4];
    const s32 count = g_s32(ctx, pool + POOL_COUNT);
    u32 off = 0;
    for (s32 i = 0; i < count; i++, off += AREC_SIZE) {
        if (v == g_s32(ctx, g_u32(ctx, pool + POOL_RECORDS) + off)) { ctx->gpr[3] = 1; return; }
    }
    ctx->gpr[3] = 0;
}

/* =====================================================================================
 * 0x80218454  PSO3_ActionRecord_Copy  (71 instructions, a leaf)
 * r3 = the destination record, r4 = the source. Copies bytes 0..0x133 as words, then the word at +0x134, the halfword +0x138, the two
 * unaligned word pairs +0x13A..0x141 and +0x142..0x149, the word +0x14C, the bytes +0x150 / +0x151, the word +0x154 and the bytes
 * +0x158 / +0x159. The rest of the record is left alone. r3 stays the destination.
 * ===================================================================================== */
static void copy_bytes(CPUState* ctx, u32 to, u32 from, u32 n)
{
    for (u32 i = 0; i < n; i++) g_w8(ctx, to + i, g_u8(ctx, from + i));
}

void port_ActionRecord_Copy(CPUState* ctx)
{
    const u32 dst = ctx->gpr[3], src = ctx->gpr[4];
    copy_bytes(ctx, dst, src, 0x134);
    copy_bytes(ctx, dst + AREC_FIELD_134, src + AREC_FIELD_134, 4);
    copy_bytes(ctx, dst + AREC_FIELD_138, src + AREC_FIELD_138, 2);
    copy_bytes(ctx, dst + AREC_IDS, src + AREC_IDS, 8);
    copy_bytes(ctx, dst + AREC_IDS_2, src + AREC_IDS_2, 8);
    copy_bytes(ctx, dst + AREC_ID_COUNT, src + AREC_ID_COUNT, 4);
    copy_bytes(ctx, dst + AREC_COND, src + AREC_COND, 2);
    copy_bytes(ctx, dst + AREC_FLAGS, src + AREC_FLAGS, 4);
    copy_bytes(ctx, dst + AREC_VALUE_A, src + AREC_VALUE_A, 2);
}

/* =====================================================================================
 * 0x80218EF0  PSO3_Battle_PlayerMayActNowFromObj  (26 instructions)
 * r3 = the context, r4 = a player object. Takes the battle state through 0x8021D430(ctx) -> 0x801DEA04 and its word +0xEC (the
 * acting player's id); 0 if 0x801EF394(player, -1) differs from it, otherwise normalizes
 * 0x801EBF54(player, -1, 0) to 0 or 1 (the original addic/subfe tests nonzero).
 * ===================================================================================== */
enum { BSTATE_ACTING_PLAYER = 0xEC };       /* battle state: id of the acting player */

void port_Battle_PlayerMayActNowFromObj(CPUState* ctx)
{
    const u32 player = ctx->gpr[4];
    /* the battle state, then the acting player's id in it */
    const u32 a = guest_call(ctx, PSO3_Stub_Nop_AM, ctx->gpr[3]);
    const u32 b = guest_call(ctx, PSO3_Obj_GetWord0_801DEA04, a);
    const u32 acting = g_u32(ctx, b + BSTATE_ACTING_PLAYER);
    if (guest_call(ctx, PSO3_Battle_GetPlayerTeam_801EF394, player, 0xFFFFFFFFu) != acting) { ctx->gpr[3] = 0; return; }
    ctx->gpr[3] = (guest_call(ctx, PSO3_Battle_PlayerMayActNow_801EBF54, player, 0xFFFFFFFFu, 0u) != 0) ? 1u : 0u;
}

/* =====================================================================================
 * 0x80219054  PSO3_BattleCtx_IsSameOrLinkedCard  (28 instructions)
 * r3 = the context, r4 / r5 = two card ids (halfwords). 1 if they are equal. Otherwise looks the first up with 0x8021C9AC(ctx, id,
 * id); if that gives a record, its owner record (0x80144FA0) halfword +8 compared with the second id decides (1 if equal), else 0.
 * ===================================================================================== */
void port_BattleCtx_IsSameOrLinkedCard(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], a4 = ctx->gpr[4];
    const s32 idB = (s32)(s16)ctx->gpr[5];
    const s32 idA = (s32)(s16)a4;
    if (idA == idB) { ctx->gpr[3] = 1; return; }
    const u32 r = guest_call(ctx, PSO3_BattleCtx_ResolveSlotOwner, self, a4, (u32)idA);
    if (r == 0) { ctx->gpr[3] = 0; return; }
    const u32 rec = guest_call(ctx, K_GetPtr_144FA0, r);
    ctx->gpr[3] = (idB == g_s16(ctx, rec + CREC_CARD_ID)) ? 1u : 0u;
}

/* =====================================================================================
 * 0x801E9A58  PSO3_TableC34_LookupPair  (card id, s16* out) -> 1 / 0
 * The card whose battle figure / equip visual a card borrows: the {s16 card, s16 borrowed card} pairs at 0x80414C34
 * end at the first negative card id (PAL: 20 pairs, e.g. 28 -> 338, 674 -> 18). On a match the borrowed id goes to
 * *out (when out is not 0) and the result is 1. Callers: the figure class lookup PSO3_ModuleTable_FindById 8021259C,
 * PSO3_TCFigureCreatureBase_Update, the equip visuals (TCFigureHumor_Set/GetEquipVisualForCard), CanUseCard and
 * the card overlay draws.
 * Caelum: a modpack's new card (caelum_card_alias.txt, host_card_alias) is answered as the stock card it was made
 * from, so it gets that card's figure and equip visual and is a variant only if that card is (pso_ep3_new_cards.md).
 * ===================================================================================== */
#define CARD_ALIAS_TABLE   G_CARD_ALIAS_TABLE      /* {s16 card, s16 borrowed card} pairs, ended by a negative id */

void port_TableC34_LookupPair(CPUState* ctx)
{
    const s32 alias = host_card_alias((s32)(s16)ctx->gpr[3]);
    const s32 card = alias > 0 ? alias : (s32)(s16)ctx->gpr[3];   /* a new card stands for its stock card */
    const u32 out = ctx->gpr[4];
    for (u32 a = CARD_ALIAS_TABLE;; a += 4) {
        const s32 id = g_s16(ctx, a);
        if (id < 0) break;
        if (id == card) {
            if (out) g_w16(ctx, out, g_u16(ctx, a + 2));
            ctx->gpr[3] = 1;
            return;
        }
    }
    /* Not a variant. Callers asking only "is it listed" (out 0: the variant material in TCFigureCreatureBase_Update,
     * CanUseCard, the overlay draws) get no, as for the stock card - a yes gave a new card the bright variant look
     * (play_1108_134518.q2). Callers that want the figure / equip card get the stock card. */
    if (alias > 0 && out) { g_w16(ctx, out, (u16)alias); ctx->gpr[3] = 1; return; }
    ctx->gpr[3] = 0;
}
