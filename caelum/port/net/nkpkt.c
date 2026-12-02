/* nkpkt.c - net: the packet record helpers of the PSO Ep.III network layer.
 * A packet is a guest-memory record: +0 u8 session byte, +1 u8 size in words, +4 u8 command,
 * +5 u8 local slot, +6 u8 scramble key, +8 s32 sequence (-1 = unset), +0xC u32 timestamp.
 * Most functions here are thunks: "Init" thunks build the header of one packet type, "Send" thunks
 * byte-swap the payload of one packet type and then call Packet_Send. See port.h for the rules. */

#include "port.h"

static const u32 K_Packet_Send             = PSO3_Packet_Send;
static const u32 K_Packet_Init             = PSO3_Packet_Init;
static const u32 K_ActionCtx_PrepareExec   = PSO3_ActionCtx_PrepareExec_801E50A4;
static const u32 K_Record24_Copy           = PSO3_Record24_Copy;
static const u32 K_ByteSwap16At2And32Alt2  = PSO3_ByteSwap16At2And32Alt2;
static const u32 K_TCardMapData_ReleaseBuffers_Thunk = PSO3_TCardMapData_ReleaseBuffers_Thunk;
static const u32 K_Packet_Init_Thunk13     = PSO3_Packet_Init_Thunk13;
static const u32 K_Packet_Send_Thunk8      = PSO3_Packet_Send_Thunk8;
static const u32 K_Packet_Init_Thunk5      = PSO3_Packet_Init_Thunk5;
static const u32 K_Packet_Send_Thunk12     = PSO3_Packet_Send_Thunk12;
static const u32 K_Mem_MoveThunk8          = PSO3_Mem_MoveThunk8;
static const u32 K_ByteSwap16InPlace       = PSO3_ByteSwap16InPlace;
static const u32 K_AI_CopyBlockThunk       = PSO3_AI_CopyBlockThunk;
static const u32 K_Battle_PacketTraceHook  = PSO3_Battle_PacketTraceHook;
static const u32 K_Net_SndCardServerDataAndDispatch = PSO3_Net_SndCardServerDataAndDispatch;
static const u32 K_Net_SendPacket          = PSO3_Net_SendPacket;
static const u32 K_Scene_GetCurrent        = PSO3_Scene_GetCurrent_8000E9C8;

/* packet header field offsets */
enum { PK_SESSION = 0, PK_SIZE = 1, PK_SLOT_WORD = 2, PK_CMD = 4, PK_SLOT = 5, PK_KEY = 6, PK_SEQ = 8, PK_TIME = 0xC };

/* packet payload offsets used by the thunks below (the payload starts after the 0xC-byte header) */
enum { PK_PAYLOAD = 0x10, PK_PAYLOAD_12 = 0x12, PK_PAYLOAD_14 = 0x14, PK_PAYLOAD_16 = 0x16, PK_PAYLOAD_18 = 0x18, PK_PAYLOAD_19 = 0x19 };

/* stack slots (offsets from sp) of the framed functions below */
enum { STK_SWAP_HALF_8 = 8, STK_SWAP_HALF_A = 0xA, STK_PACKET = 8, STK_PACKET_PAYLOAD = 0x18, STK_ENTRY_COPY = 0x18 };

/* table-entry layout of PLAYER_VALID entries (Init_Thunk13_Thunk) and the card map object */
enum { ENTRY_SIZE = 0x14, ENTRY_FLAG_11 = 0x11, CARDMAP_TRANSFER_VALUE = 0x5A48 };

/* global bytes/words (offsets from r13) */
enum { G_LOCAL_SLOT = -0x5bb8, G_SESSION_BYTE = -0x6cd0, G_TIMESTAMP = -0x4428, G_NET_MODE = -0x6a30, G_CARD_OBJ = -0x4280 };

/* The body shared by every "Send thunk": run the type's byte-swap routine on the packet, then send it.
 * The result is whatever Packet_Send leaves in r3. */
static void send_after_swap(CPUState* ctx, u32 swap_fn) {
    const u32 pkt = ctx->gpr[3];
    guest_call(ctx, swap_fn, pkt);
    ctx->gpr[3] = guest_call(ctx, K_Packet_Send, pkt);
}

/* The body shared by every "Init thunk": Packet_Init, then stamp the command (+4) and size (+1).
 * Returns the packet (also left in r3). */
static u32 init_header(CPUState* ctx, u32 command, u32 size_words) {
    const u32 pkt = ctx->gpr[3];
    guest_call(ctx, K_Packet_Init, pkt);
    g_w8(ctx, pkt + PK_CMD, command);
    g_w8(ctx, pkt + PK_SIZE, size_words);
    ctx->gpr[3] = pkt;
    return pkt;
}
/* PSO3_Packet_Send_Thunk2 (0x8009E3A4, 13 insns): byte-swap the packet payload with 0x8009E3D8, then Packet_Send(packet).
 * arg r3 = packet; host-side effect: sends a packet. */
static const u32 K_Swap_8009E3A4 = PSO3_ByteSwap16At2_Thunk27;
void port_Packet_Send_Thunk2(CPUState* ctx) { send_after_swap(ctx, K_Swap_8009E3A4); }
/* PSO3_Packet_Send_Thunk6 (0x801EFFF4, 13 insns): byte-swap the packet payload with 0x801F0028, then Packet_Send(packet).
 * arg r3 = packet; host-side effect: sends a packet. */
static const u32 K_Swap_801EFFF4 = PSO3_ByteSwap16At2_Thunk38;
void port_Packet_Send_Thunk6(CPUState* ctx) { send_after_swap(ctx, K_Swap_801EFFF4); }
/* PSO3_Packet_Send_Thunk5 (0x8022DE04, 13 insns): byte-swap the packet payload with 0x8022DE38, then Packet_Send(packet).
 * arg r3 = packet; host-side effect: sends a packet. */
static const u32 K_Swap_8022DE04 = PSO3_ByteSwap16At2_Thunk39;
void port_Packet_Send_Thunk5(CPUState* ctx) { send_after_swap(ctx, K_Swap_8022DE04); }
/* PSO3_Packet_Send_Thunk4 (0x8022E064, 13 insns): byte-swap the packet payload with 0x8022E098, then Packet_Send(packet).
 * arg r3 = packet; host-side effect: sends a packet. */
static const u32 K_Swap_8022E064 = PSO3_ByteSwap16At2And16Alt44;
void port_Packet_Send_Thunk4(CPUState* ctx) { send_after_swap(ctx, K_Swap_8022E064); }
/* PSO3_Packet_Send_Thunk3 (0x8022E1F8, 13 insns): byte-swap the packet payload with 0x8022E22C, then Packet_Send(packet).
 * arg r3 = packet; host-side effect: sends a packet. */
static const u32 K_Swap_8022E1F8 = PSO3_ByteSwap16At2And16Alt41;
void port_Packet_Send_Thunk3(CPUState* ctx) { send_after_swap(ctx, K_Swap_8022E1F8); }
/* PSO3_Packet_Send_Thunk7 (0x8022E2DC, 13 insns): byte-swap the packet payload with 0x8022E310, then Packet_Send(packet).
 * arg r3 = packet; host-side effect: sends a packet. */
static const u32 K_Swap_8022E2DC = PSO3_ByteSwap16At2_Thunk41;
void port_Packet_Send_Thunk7(CPUState* ctx) { send_after_swap(ctx, K_Swap_8022E2DC); }
/* PSO3_Packet_Send_Thunk8 (0x8022E528, 13 insns): byte-swap the packet payload with 0x8022E55C, then Packet_Send(packet).
 * arg r3 = packet; host-side effect: sends a packet. */
static const u32 K_Swap_8022E528 = PSO3_ByteSwap16At2_Thunk35;
void port_Packet_Send_Thunk8(CPUState* ctx) { send_after_swap(ctx, K_Swap_8022E528); }
/* PSO3_Packet_Send_Thunk9 (0x8022E758, 13 insns): byte-swap the packet payload with 0x8022E78C, then Packet_Send(packet).
 * arg r3 = packet; host-side effect: sends a packet. */
static const u32 K_Swap_8022E758 = PSO3_ByteSwap16At2And16Alt55;
void port_Packet_Send_Thunk9(CPUState* ctx) { send_after_swap(ctx, K_Swap_8022E758); }
/* PSO3_Packet_Finalize_And_Send (0x8022EB00, 13 insns): byte-swap the packet payload with 0x8022EB34, then Packet_Send(packet).
 * arg r3 = packet; host-side effect: sends a packet. */
static const u32 K_Swap_8022EB00 = PSO3_ByteSwap16At2And16Alt56;
void port_Packet_Finalize_And_Send(CPUState* ctx) { send_after_swap(ctx, K_Swap_8022EB00); }
/* PSO3_Packet_Send_Thunk10 (0x8022EBA8, 13 insns): byte-swap the packet payload with 0x8022EBDC, then Packet_Send(packet).
 * arg r3 = packet; host-side effect: sends a packet. */
static const u32 K_Swap_8022EBA8 = PSO3_ByteSwap16At2And16Alt57;
void port_Packet_Send_Thunk10(CPUState* ctx) { send_after_swap(ctx, K_Swap_8022EBA8); }
/* PSO3_Packet_Send_Thunk11 (0x80260214, 13 insns): byte-swap the packet payload with 0x80260248, then Packet_Send(packet).
 * arg r3 = packet; host-side effect: sends a packet. */
static const u32 K_Swap_80260214 = PSO3_ByteSwap16At2And32Alt55;
void port_Packet_Send_Thunk11(CPUState* ctx) { send_after_swap(ctx, K_Swap_80260214); }
/* PSO3_Packet_Send_Thunk12 (0x802860D4, 13 insns): byte-swap the packet payload with 0x80286108, then Packet_Send(packet).
 * arg r3 = packet; host-side effect: sends a packet. */
static const u32 K_Swap_802860D4 = PSO3_ByteSwap16At2_Thunk36;
void port_Packet_Send_Thunk12(CPUState* ctx) { send_after_swap(ctx, K_Swap_802860D4); }
/* PSO3_Packet_Send_Thunk (0x802BC9B8, 13 insns): byte-swap the packet payload with 0x802BC9EC, then Packet_Send(packet).
 * arg r3 = packet; host-side effect: sends a packet. */
static const u32 K_Swap_802BC9B8 = PSO3_ByteSwap16At2_Thunk51;
void port_Packet_Send_Thunk(CPUState* ctx) { send_after_swap(ctx, K_Swap_802BC9B8); }
/* PSO3_Packet_InitViaThunk (0x8009E400, 16 insns): Packet_Init(packet), then command 0x49, size 193 words.
 * arg r3 = packet; returns the packet. */
void port_Packet_InitViaThunk(CPUState* ctx) {
    init_header(ctx, 0x49, 193);
}
/* PSO3_Packet_Init_Thunk17 (0x801F0048, 16 insns): Packet_Init(packet), then command 0x37, size 5 words.
 * arg r3 = packet; returns the packet. */
void port_Packet_Init_Thunk17(CPUState* ctx) {
    init_header(ctx, 0x37, 5);
}
/* PSO3_Packet_Init_Thunk16 (0x8022DE58, 16 insns): Packet_Init(packet), then command 0x48, size 5 words.
 * arg r3 = packet; returns the packet. */
void port_Packet_Init_Thunk16(CPUState* ctx) {
    init_header(ctx, 0x48, 5);
}
/* PSO3_Packet_Init_Thunk15 (0x8022E0CC, 16 insns): Packet_Init(packet), then command 0x34, size 5 words.
 * arg r3 = packet; returns the packet. */
void port_Packet_Init_Thunk15(CPUState* ctx) {
    init_header(ctx, 0x34, 5);
}
/* PSO3_Packet_Init_Thunk3 (0x8022E260, 18 insns): Packet_Init(packet), then command 0x2B, size 5 words, plus field writes.
 * arg r3 = packet; returns the packet. */
void port_Packet_Init_Thunk3(CPUState* ctx) {
    const u32 pkt = init_header(ctx, 0x2B, 5);
    g_w16(ctx, pkt + PK_PAYLOAD, 0xFFFF);
}
/* PSO3_Packet_Init_Thunk14 (0x8022E330, 16 insns): Packet_Init(packet), then command 0x28, size 5 words.
 * arg r3 = packet; returns the packet. */
void port_Packet_Init_Thunk14(CPUState* ctx) {
    init_header(ctx, 0x28, 5);
}
/* PSO3_Packet_Init_Thunk13 (0x8022E590, 16 insns): Packet_Init(packet), then command 0x1B, size 9 words.
 * arg r3 = packet; returns the packet. */
void port_Packet_Init_Thunk13(CPUState* ctx) {
    init_header(ctx, 0x1B, 9);
}
/* PSO3_Packet_Init_Thunk2 (0x8022E640, 18 insns): Packet_Init(packet), then command 0x14, size 27 words, plus field writes.
 * arg r3 = packet; returns the packet. */
void port_Packet_Init_Thunk2(CPUState* ctx) {
    const u32 pkt = init_header(ctx, 0x14, 27);
    g_w8(ctx, pkt + PK_PAYLOAD_12, 0);
}
/* PSO3_Packet_Init_Thunk12 (0x8022E718, 16 insns): Packet_Init(packet), then command 0x0D, size 7 words.
 * arg r3 = packet; returns the packet. */
void port_Packet_Init_Thunk12_nkpkt(CPUState* ctx) {
    init_header(ctx, 0x0D, 7);
}
/* PSO3_Packet_Init_Thunk11 (0x8022E7C0, 16 insns): Packet_Init(packet), then command 0x12, size 5 words.
 * arg r3 = packet; returns the packet. */
void port_Packet_Init_Thunk11(CPUState* ctx) {
    init_header(ctx, 0x12, 5);
}
/* PSO3_Packet_Init_Thunk10 (0x8022E930, 16 insns): Packet_Init(packet), then command 0x10, size 6 words.
 * arg r3 = packet; returns the packet. */
void port_Packet_Init_Thunk10(CPUState* ctx) {
    init_header(ctx, 0x10, 6);
}
/* PSO3_Packet_Init_Thunk9 (0x8022EAC0, 16 insns): Packet_Init(packet), then command 0x0E, size 5 words.
 * arg r3 = packet; returns the packet. */
void port_Packet_Init_Thunk9(CPUState* ctx) {
    init_header(ctx, 0x0E, 5);
}
/* PSO3_Packet_StartGame_Init (0x8022EB68, 16 insns): Packet_Init(packet), then command 0x0C, size 5 words.
 * arg r3 = packet; returns the packet. */
void port_Packet_StartGame_Init(CPUState* ctx) {
    init_header(ctx, 0x0C, 5);
}
/* PSO3_Packet_Init_Thunk8 (0x8022EC10, 16 insns): Packet_Init(packet), then command 0x0B, size 5 words.
 * arg r3 = packet; returns the packet. */
void port_Packet_Init_Thunk8(CPUState* ctx) {
    init_header(ctx, 0x0B, 5);
}
/* PSO3_Packet_Init_Thunk6 (0x8026027C, 16 insns): Packet_Init(packet), then command 0x21, size 5 words.
 * arg r3 = packet; returns the packet. */
void port_Packet_Init_Thunk6(CPUState* ctx) {
    init_header(ctx, 0x21, 5);
}
/* PSO3_Packet_Init_Thunk5 (0x8028613C, 16 insns): Packet_Init(packet), then command 0x41, size 5 words.
 * arg r3 = packet; returns the packet. */
void port_Packet_Init_Thunk5(CPUState* ctx) {
    init_header(ctx, 0x41, 5);
}
/* PSO3_Packet_Init_Thunk4 (0x802BCA0C, 16 insns): Packet_Init(packet), then command 0x40, size 4 words.
 * arg r3 = packet; returns the packet. */
void port_Packet_Init_Thunk4(CPUState* ctx) {
    init_header(ctx, 0x40, 4);
}

/* PSO3_Packet_Send_Thunk13 (0x8022E3E4, 8 insns): Packet_Send(packet) with no swap. arg r3 = packet.
 * Host-side effect: sends a packet. */
void port_Packet_Send_Thunk13(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_Packet_Send, ctx->gpr[3]);
}

/* PSO3_Packet_InitAndPrepareExec (0x8022E870, 18 insns): Packet_Init(packet), ActionCtx_PrepareExec on the
 * action record at packet+0x14, then command 0x11, size 0x1E words. Returns the packet. */
void port_Packet_InitAndPrepareExec(CPUState* ctx) {
    const u32 pkt = ctx->gpr[3];
    guest_call(ctx, K_Packet_Init, pkt);
    guest_call(ctx, K_ActionCtx_PrepareExec, pkt + PK_PAYLOAD_14);
    g_w8(ctx, pkt + PK_CMD, 0x11);
    g_w8(ctx, pkt + PK_SIZE, 0x1E);
    ctx->gpr[3] = pkt;
}

/* PSO3_Packet_Init_Thunk (0x8022E9F8, 22 insns): Packet_Init(packet), command 0x0F, size 7 words, and the
 * four target-slot halfwords (+0x12, +0x14, +0x16) and bytes (+0x18, +0x19) preset to "none" (-1).
 * Returns the packet. */
void port_Packet_Init_Thunk(CPUState* ctx) {
    const u32 pkt = init_header(ctx, 0x0F, 7);
    g_w16(ctx, pkt + PK_PAYLOAD_12, 0xFFFF);
    g_w16(ctx, pkt + PK_PAYLOAD_14, 0xFFFF);
    g_w16(ctx, pkt + PK_PAYLOAD_16, 0xFFFF);
    g_w8(ctx, pkt + PK_PAYLOAD_19, 0xFF);
    g_w8(ctx, pkt + PK_PAYLOAD_18, 0xFF);
}

/* PSO3_Packet_Init (0x802589AC, 16 insns): the common packet header. Object_Set5FromGlobal stamps
 * +5 = local slot byte and +6 = 0; then +0 = session byte (r13-0x6CD0), +8 = -1 (sequence unset).
 * arg r3 = packet; returns the packet. */
void port_Packet_Init(CPUState* ctx) {
    const u32 pkt = ctx->gpr[3];
    guest_call(ctx, PSO3_Object_Set5FromGlobal, pkt);
    g_w8(ctx, pkt + PK_SESSION, g_u32(ctx, SMALL_DATA(G_SESSION_BYTE)));
    g_w32(ctx, pkt + PK_SEQ, 0xFFFFFFFFu);
    ctx->gpr[3] = pkt;
}

/* PSO3_Packet_Descramble (0x8029555C, 22 insns): undo the payload scrambling of a received packet.
 * If the key byte (+6) is 0 nothing happens. Otherwise every payload byte from +8 for size*4-8 bytes is
 * XORed with a running key  k = (k*7+3) & 0xFF  starting from (key+0x80) & 0xFF; then +6 is cleared.
 * arg r3 = packet. */
void port_Packet_Descramble(CPUState* ctx) {
    const u32 pkt = ctx->gpr[3];
    const u32 key0 = g_u8(ctx, pkt + PK_KEY);
    if (key0 == 0) return;
    u32 k = (key0 + 0x80) & 0xFF;
    const s32 len = (s32)(g_u8(ctx, pkt + PK_SIZE) << 2) - 8;
    for (s32 i = 0; i < len; i++) {
        k = (k * 7 + 3) & 0xFF;
        g_w8(ctx, pkt + PK_SEQ + i, g_u8(ctx, pkt + PK_SEQ + i) ^ k);
    }
    g_w8(ctx, pkt + PK_KEY, 0);
}

/* PSO3_Packet_SetLocalPlayerSlotAndSwap (0x802A4200; the first 8 of the 57 counted insns - the rest
 * are separate functions): +2 (halfword) = local player slot (r13-0x5BB8, low 16 bits), then the
 * byte-swap routine 0x802A4CC8 on the packet. arg r3 = packet. */
void port_Packet_SetLocalPlayerSlotAndSwap_nkpkt(CPUState* ctx) {
    const u32 pkt = ctx->gpr[3];
    g_w16(ctx, pkt + PK_SLOT_WORD, g_u32(ctx, SMALL_DATA(G_LOCAL_SLOT)));
    ctx->gpr[3] = guest_call(ctx, K_ByteSwap16At2And32Alt2, pkt);
}

/* PSO3_Packet_Send (0x802588FC, 44 insns): queue and dispatch a finished packet.
 *  1. push (command, sequence) onto the 64-entry recent-packet history (Mem_MoveThunk8);
 *  2. command 0x0D also pushes its two byte-swapped halfwords (+0x10, +0x12) into the AI block history;
 *  3. trace hook; stamp the timestamp (+0xC) from r13-0x4428;
 *  4. in net mode 1 on scene 0xF send through the card server, otherwise Net_SendPacket.
 * arg r3 = packet. Host-side effect: sends a packet. Frame 0x20: locals +8 and +0xA. */
void port_Packet_Send(CPUState* ctx) {
    const u32 pkt = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    guest_call(ctx, K_Mem_MoveThunk8, (u32)g_s8(ctx, pkt + PK_CMD), g_u32(ctx, pkt + PK_SEQ));
    if (g_u8(ctx, pkt + PK_CMD) == 0x0D) {
        g_w16(ctx, sp + STK_SWAP_HALF_A, g_u16(ctx, pkt + PK_PAYLOAD));
        g_w16(ctx, sp + STK_SWAP_HALF_8, g_u16(ctx, pkt + PK_PAYLOAD_12));
        guest_call(ctx, K_ByteSwap16InPlace, sp + STK_SWAP_HALF_A);
        guest_call(ctx, K_ByteSwap16InPlace, sp + STK_SWAP_HALF_8);
        guest_call(ctx, K_AI_CopyBlockThunk, g_u16(ctx, sp + STK_SWAP_HALF_A), g_u16(ctx, sp + STK_SWAP_HALF_8), g_u32(ctx, pkt + PK_SEQ));
    }
    guest_call(ctx, K_Battle_PacketTraceHook, pkt);
    g_w32(ctx, pkt + PK_TIME, g_u32(ctx, SMALL_DATA(G_TIMESTAMP)));
    u32 r;
    if (g_s32(ctx, SMALL_DATA(G_NET_MODE)) == 1 && (s32)guest_call(ctx, K_Scene_GetCurrent) == 0xF)
        r = guest_call(ctx, K_Net_SndCardServerDataAndDispatch, pkt);
    else
        r = guest_call(ctx, K_Net_SendPacket, pkt);
    port_frame_leave(ctx, 0x20);
    ctx->gpr[3] = r;
}

/* PSO3_Packet_Init_Thunk13_Thunk (0x8022C070, 25 insns): send the 24-byte "table entry" packet for entry
 * `index` (arg r3, s16): clear byte +0x11 of table entry 0x804D71A0 + index*0x14, build a type-0x1B
 * packet in the frame (Init_Thunk13), copy the 0x14-byte entry to packet+0x10 (Record24_Copy), send it
 * (Send_Thunk8). Frame 0x40: packet at +8. Host-side effect: sends a packet. */
void port_Packet_Init_Thunk13_Thunk(CPUState* ctx) {
    const s32 index = (s16)ctx->gpr[3];
    const u32 entry = G_PLAYER_VALID + (u32)index * ENTRY_SIZE;
    const u32 sp = port_frame_enter(ctx, 0x40);
    g_w8(ctx, entry + ENTRY_FLAG_11, 0);
    guest_call(ctx, K_Packet_Init_Thunk13, sp + STK_PACKET);
    guest_call(ctx, K_Record24_Copy, sp + STK_ENTRY_COPY, entry);
    guest_call(ctx, K_Packet_Send_Thunk8, sp + STK_PACKET);
    port_frame_leave(ctx, 0x40);
}

/* PSO3_Packet_Init_Thunk7 (0x80285774, 30 insns): start a card-map transfer. args r3 = card map object,
 * r4 = count (s32), r5 = value. Releases the object's buffers first; fails (r3 = 0) if a transfer is
 * already active (r13-0x4280 != 0) or count <= 0. Otherwise stores r5 at obj+0x5A48, makes obj the
 * active transfer, sends a type-0x41 packet whose +0x10 word is the count; returns 1.
 * Frame 0x30: packet at +8. Host-side effect: sends a packet. */
void port_Packet_Init_Thunk7(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    const s32 count = (s32)ctx->gpr[4];
    const u32 value = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x30);
    u32 result = 0;
    guest_call(ctx, K_TCardMapData_ReleaseBuffers_Thunk, obj);
    if (g_u32(ctx, SMALL_DATA(G_CARD_OBJ)) == 0 && count > 0) {
        g_w32(ctx, obj + CARDMAP_TRANSFER_VALUE, value);
        g_w32(ctx, SMALL_DATA(G_CARD_OBJ), obj);
        guest_call(ctx, K_Packet_Init_Thunk5, sp + STK_PACKET);
        g_w32(ctx, sp + STK_PACKET_PAYLOAD, (u32)count);
        guest_call(ctx, K_Packet_Send_Thunk12, sp + STK_PACKET);
        result = 1;
    }
    port_frame_leave(ctx, 0x30);
    ctx->gpr[3] = result;
}
