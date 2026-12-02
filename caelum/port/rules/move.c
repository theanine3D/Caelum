/* move.c - moving a card on the board (see port.h for the rules of a port, layout.h for the offsets). */
#include "port.h"
#include "layout.h"

enum {
    /* stack slots of port_Card_CanMoveTo (frame 0x20) and port_Card_Move (frame 0x40) */
    MOVE_STK_COST2      = 0x8,      /* out: the second cost value of the path (spent from pool 2) */
    MOVE_STK_COST       = 0xC,      /* out: the path's movement cost */
    MOVE_STK_PACKET     = 0x10,     /* battle packet kind 0x2C, built on the stack (warp notice) */

    /* warp table in the battle server: MOVE_WARP_PAIRS pairs, each 4 bytes = two ends (x, y) of 2 bytes */
    MOVE_WARP_PAIRS     = 5,
    MOVE_WARP_ENDS      = 2,
    MOVE_WARP_PAIR_SIZE = 4,
    MOVE_WARP_END_SIZE  = 2,

    /* the warp packet (kind 0x2C) */
    MOVE_PKT_BYTE8      = 0x8,      /* u8, set to 0 */
    MOVE_PKT_INSTANCE   = 0xA,      /* s16: the moving card's instance id */
    MOVE_PKT_FROM_X     = 0x10,     /* u8: the square it stepped on */
    MOVE_PKT_FROM_Y     = 0x11,

    MOVE_SESSION_NO_MOVE = 0x80,    /* session state flag: the player may not move cards now */
    MOVE_PATH_STEP      = 1,        /* argument of PSO3_Card_CanMove (constant 1) */
    MOVE_NO_PATH_COST   = 0         /* result: path found */
};

/* PSO3_Card_CanMoveWithReachCopy(card, destination) (original: 0x80238C40) -> 0 or an error code */
void port_Card_CanMoveTo(CPUState* ctx) {
    const u32 card = ctx->gpr[3], dest = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x20);
    s32 r;
    /* the checks in order: player barred from moving, card destroyed, card unable to move, no path to dest */
    if (g_u32(ctx, g_u32(ctx, card + CARD_SESSION) + SESSION_STATE_FLAGS) & MOVE_SESSION_NO_MOVE) r = ERR_MAY_NOT_MOVE;
    else if (g_u32(ctx, card + CARD_FLAGS) & CARD_FLAG_DESTROYED) r = ERR_DESTROYED;
    else if (!guest_call(ctx, PSO3_Card_CanMove, g_u32(ctx, g_u32(ctx, card + CARD_SERVER) + SERVER_COND_CTX),
                         (u32)g_s16(ctx, card + CARD_OWNER_SLOT), (u32)g_s16(ctx, card + CARD_INSTANCE), MOVE_PATH_STEP))
        r = ERR_CANNOT_MOVE;
    else
        r = guest_call(ctx, PSO3_Pathfind_ReachAndCostCopy, g_u32(ctx, g_u32(ctx, card + CARD_SERVER) + SERVER_COND_CTX),
                       (u32)g_s16(ctx, card + CARD_OWNER_SLOT), (u32)g_s16(ctx, card + CARD_INSTANCE), dest, f + MOVE_STK_COST, f + MOVE_STK_COST2)
            ? MOVE_NO_PATH_COST : ERR_NO_PATH;
    port_frame_leave(ctx, 0x20);
    ctx->gpr[3] = (u32)r;
}

/* PSO3_Battle_SendCmd2CWithCost(card, destination) (original: 0x80238ABC) - the card MOVES.
 * After the checks above, the path's cost is counted and paid (PSO3_Session_SpendPool2), the
 * card takes the destination (4 bytes: x, y, facing...) and flag 0x80. If it now stands on one
 * end of a warp pair it is put on the other end and a packet (kind 0x2C: instance, the square
 * it stepped on) is sent. -> 0 or an error code. */
void port_Card_Move(CPUState* ctx) {
    const u32 card = ctx->gpr[3], dest = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x40);
    const u32 p_cost2 = f + MOVE_STK_COST2, p_cost = f + MOVE_STK_COST, packet = f + MOVE_STK_PACKET;
#define RETURN(v) do { port_frame_leave(ctx, 0x40); ctx->gpr[3] = (u32)(v); return; } while (0)
    /* first the same checks as above */
    u32 r = guest_call(ctx, PSO3_Card_CanMoveWithReachCopy, card, dest);
    if (r) RETURN(r);
    if (!guest_call(ctx, PSO3_Pathfind_ReachAndCostCopy, g_u32(ctx, g_u32(ctx, card + CARD_SERVER) + SERVER_COND_CTX),
                    (u32)g_s16(ctx, card + CARD_OWNER_SLOT), (u32)g_s16(ctx, card + CARD_INSTANCE), dest, p_cost, p_cost2))
        RETURN(ERR_NO_PATH);
    /* pay: add the cost to the player's statistics and spend it from pool 2 */
    u32 session = g_u32(ctx, card + CARD_SESSION);
    g_w16(ctx, session + SESSION_MOVE_COST, g_u16(ctx, session + SESSION_MOVE_COST) + g_u32(ctx, p_cost));
    guest_call(ctx, PSO3_Session_SpendPool2, g_u32(ctx, card + CARD_SESSION), g_u32(ctx, p_cost2));
    /* the card takes the destination and is marked as moved */
    guest_call(ctx, PSO3_Copy4Bytes, card + CARD_POS_X, dest);
    g_w32(ctx, card + CARD_FLAGS, g_u32(ctx, card + CARD_FLAGS) | CARD_FLAG_MOVED);
    /* warp squares: if the card now stands on one end of a pair, move it to the other end */
    for (u32 pair = 0; pair < MOVE_WARP_PAIRS; pair++) {
        for (u32 end = 0; end < MOVE_WARP_ENDS; end++) {
            u32 here = g_u32(ctx, card + CARD_SERVER) + SERVER_WARPS + pair * MOVE_WARP_PAIR_SIZE + end * MOVE_WARP_END_SIZE;
            const u32 x = g_u8(ctx, card + CARD_POS_X);
            if (g_s8(ctx, here) != (int8_t)x) continue;
            const u32 y = g_u8(ctx, card + CARD_POS_Y);
            if (g_s8(ctx, here + 1) != (int8_t)y) continue;
            port_branch("Move: stepped on a warp");
            u32 there = g_u32(ctx, card + CARD_SERVER) + SERVER_WARPS + pair * MOVE_WARP_PAIR_SIZE + (1 - end) * MOVE_WARP_END_SIZE;
            g_w8(ctx, card + CARD_POS_X, g_u8(ctx, there));
            there = g_u32(ctx, card + CARD_SERVER) + SERVER_WARPS + pair * MOVE_WARP_PAIR_SIZE + (1 - end) * MOVE_WARP_END_SIZE;
            g_w8(ctx, card + CARD_POS_Y, g_u8(ctx, there + 1));
            /* tell the clients: instance id and the square it stepped on */
            guest_call(ctx, PSO3_BattlePkt_Init2C, packet);
            g_w8(ctx, packet + MOVE_PKT_BYTE8, 0);
            g_w16(ctx, packet + MOVE_PKT_INSTANCE, (u32)g_s16(ctx, card + CARD_INSTANCE));
            g_w8(ctx, packet + MOVE_PKT_FROM_X, x);
            g_w8(ctx, packet + MOVE_PKT_FROM_Y, y);
            guest_call(ctx, PSO3_BattlePkt_Swap2C, packet);
            guest_call(ctx, PSO3_Battle_SendEventPacket, g_u32(ctx, card + CARD_SERVER), packet);
            RETURN(0);
        }
    }
    RETURN(0);
#undef RETURN
}
