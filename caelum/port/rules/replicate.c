/* replicate.c - sending a card's state to the clients (see port.h for the rules of a port, layout.h for the offsets). */
#include "port.h"
#include "layout.h"

/* Replication packets (kinds 0x4C/0x4D/0x4E) and the mirror copies of what was last sent. */
enum {
    REPL_STATUS_BYTES   = 0x90,   /* the nine status slots at card+0xCC */
    REPL_ATTACK_BYTES   = 0x70,   /* the attack state at card+0x5C */
    REPL_DEFENSE_BYTES  = 0x74,   /* the defense state at card+0x15C */
    REPL_MIRROR_STRIDE  = 0x100,  /* mirror slot size per board slot (status and attack mirrors) */
    REPL_PKT_OWNER      = 8,      /* packet byte: owner slot of the card */
    REPL_PKT_BOARD_SLOT = 9,      /* packet byte: board slot of the card */
    REPL_PKT_PAYLOAD    = 0xC,    /* packet payload start */
    REPL_CARD_STAT_A_B  = 0x7E,   /* card byte: low byte of CARD_STAT_A (set before replicating) */
    REPL_CARD_STAT_B_B  = 0x7F    /* card byte: low byte of CARD_STAT_B */
};

/* the card's board slot for replication: 0 = the Story Character, 1..8 = set cards, -1 = not on the board */
static s32 board_slot_of(CPUState* ctx, u32 card) {
    if (g_s16(ctx, card + CARD_INSTANCE) == (int16_t)guest_call(ctx, PSO3_Object_GetSignedHalf60, g_u32(ctx, card + CARD_SESSION)))
        return 0;
    for (u32 i = 0; i < 8; i++)
        if (g_s16(ctx, card + CARD_INSTANCE) == (int16_t)guest_call(ctx, PSO3_Player_GetBoardCardAt, g_u32(ctx, card + CARD_SESSION), i))
            return (s32)i + 1;
    return -1;
}

/* PSO3_Card_ReplicateStatusSlots(card, force) (original: 0x80237680): the nine status slots go
 * to the clients (packet kind 0x4E) when they differ from the copy last sent, or when forced. */
void port_Card_ReplicateStatusSlots(CPUState* ctx) {
    const u32 card = ctx->gpr[3], force = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0xC0);
    const u32 packet = f + 8;
    /* only cards on the board are replicated */
    s32 slot = board_slot_of(ctx, card);
    if (slot >= 0) {
        /* send when the slots differ from the mirror, then refresh the mirror */
        u32 mirror = g_u32(ctx, card + CARD_SESSION) + SESSION_MIRROR_A2 + (u32)slot * REPL_MIRROR_STRIDE;
        if (guest_call(ctx, PSO3_memcmp, mirror, card + CARD_STATUS, REPL_STATUS_BYTES) != 0 || force) {
            guest_call(ctx, PSO3_memmove, mirror, card + CARD_STATUS, REPL_STATUS_BYTES);
            if (!guest_call(ctx, PSO3_Battle_IsReplicationBatched, g_u32(ctx, card + CARD_SERVER))) {
                guest_call(ctx, PSO3_BattlePkt_Init4E, packet);
                g_w8(ctx, packet + REPL_PKT_OWNER, (u32)g_s16(ctx, card + CARD_OWNER_SLOT));
                g_w8(ctx, packet + REPL_PKT_BOARD_SLOT, (u32)slot);
                guest_call(ctx, PSO3_memmove, packet + REPL_PKT_PAYLOAD, card + CARD_STATUS, REPL_STATUS_BYTES);
                guest_call(ctx, PSO3_BattlePkt_Swap4E, packet);
                guest_call(ctx, PSO3_Battle_SendEventPacket, g_u32(ctx, card + CARD_SERVER), packet);
            }
        }
    }
    port_frame_leave(ctx, 0xC0);
}

/* PSO3_Card_ReplicateState(card, force) (original: 0x80237794): the card's state goes to the
 * clients in three parts, each only when it differs from the copy last sent (or when forced):
 * the status slots (above), the attack state card+0x5C (0x70 bytes, kind 0x4C - not while the
 * server batches replication) and the defense state card+0x15C (0x74 bytes, kind 0x4D). */
void port_Card_ReplicateState(CPUState* ctx) {
    const u32 card = ctx->gpr[3], force = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x120);
    const u32 packet_a = f + 0x88, packet_b = f + 8;
    s32 slot = board_slot_of(ctx, card);
    if (slot >= 0) {
        g_w8(ctx, card + REPL_CARD_STAT_A_B, (u32)g_s16(ctx, card + CARD_STAT_A));
        g_w8(ctx, card + REPL_CARD_STAT_B_B, (u32)g_s16(ctx, card + CARD_STAT_B));
        const u32 session = g_u32(ctx, card + CARD_SESSION);
        guest_call(ctx, PSO3_Card_ReplicateStatusSlots, card, force);

        u32 mirror = session + SESSION_MIRROR_A + (u32)slot * REPL_MIRROR_STRIDE;
        if (guest_call(ctx, PSO3_memcmp, mirror, card + STATUS_BASE, REPL_ATTACK_BYTES) != 0 || force) {
            guest_call(ctx, PSO3_memmove, mirror, card + STATUS_BASE, REPL_ATTACK_BYTES);
            if (!guest_call(ctx, PSO3_Battle_IsReplicationBatched, g_u32(ctx, card + CARD_SERVER))) {
                guest_call(ctx, PSO3_BattlePkt_Init4C, packet_a);
                g_w8(ctx, packet_a + REPL_PKT_OWNER, (u32)g_s16(ctx, card + CARD_OWNER_SLOT));
                g_w8(ctx, packet_a + REPL_PKT_BOARD_SLOT, (u32)slot);
                guest_call(ctx, PSO3_CardStruct_CopyWithNineRows, packet_a + REPL_PKT_PAYLOAD, card + STATUS_BASE);
                guest_call(ctx, PSO3_BattlePkt_Swap4C, packet_a);
                guest_call(ctx, PSO3_Battle_SendEventPacket, g_u32(ctx, card + CARD_SERVER), packet_a);
            }
        }
        mirror = session + SESSION_MIRROR_B + (u32)slot * REPL_DEFENSE_BYTES;
        if (guest_call(ctx, PSO3_memcmp, mirror, card + CARD_GUARD_BITS, REPL_DEFENSE_BYTES) != 0 || force) {
            guest_call(ctx, PSO3_ActionRec_Copy, mirror, card + CARD_GUARD_BITS);
            guest_call(ctx, PSO3_BattlePkt_Init4D, packet_b);
            g_w8(ctx, packet_b + REPL_PKT_OWNER, (u32)g_s16(ctx, card + CARD_OWNER_SLOT));
            g_w8(ctx, packet_b + REPL_PKT_BOARD_SLOT, (u32)slot);
            guest_call(ctx, PSO3_ActionRec_Copy, packet_b + REPL_PKT_PAYLOAD, card + CARD_GUARD_BITS);
            guest_call(ctx, PSO3_BattlePkt_Swap4D, packet_b);
            guest_call(ctx, PSO3_Battle_SendEventPacket, g_u32(ctx, card + CARD_SERVER), packet_b);
        }
    }
    port_frame_leave(ctx, 0x120);
}
