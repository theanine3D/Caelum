/* nksend.c - the network "send" layer: packet send thunks (byte-swap the packet, then send it
 * through one of the senders), the senders themselves, and the trade-card server message senders.
 * See port.h for the rules of a port and PORT_BRIEF.md for the house style.
 *
 * The senders, from the lowest level up:
 *   Net_SendPsoData2 (0x800F59DC)   hand a packet to the network object, for one target player
 *   Net_SendToPlayerOrLoopback      target == local player -> dispatch to ourselves, else send to the net
 *   Net_SendViaDispatch (0x800FD094) send to the net object, then also dispatch locally
 *   Net_SendPacket                  same, but through the "card client data" sender (with a debug sprintf)
 *   Net_SendPacketTraced            trace hook, then Net_SendPacket
 * The local dispatch runs with the small-data flag r13-0x5530 set to 1 so the handlers know the packet
 * is our own.  A packet's byte 1 is its size in 32-bit words. */

#include "port.h"

#include "layout.h"

/* `lis rX, hi` followed by `addi rY, rX, lo` (both as the disassembly prints them: signed) */
#define LISADDI(hi, lo) ((((u32)(hi) & 0xFFFFu) << 16) + (u32)(s32)(lo))

/* small-data variables */
enum {
    SD_NET_OBJ       = -0x59b0,   /* the network object (0 while offline) */
    SD_LOCAL_PLAYER  = -0x5bb8,   /* this client's player slot */
    SD_HOST_PLAYER   = -0x5bac,   /* the host's player slot (equal to the local one on the host) */
    SD_LOCAL_DISPATCH = -0x5530   /* 1 while a packet we sent ourselves is being dispatched locally */
};

/* the network object (SD_NET_OBJ): a vtable pointer at +0x18; the send method sits in slot 0x28 */
enum {
    NETOBJ_VTABLE        = 0x18,
    NETVT_SEND           = 0x28,   /* send(obj, data, size) */
    NETOBJ_CARD_SEND_ON  = 0x3910  /* non-zero = wrap packets in the kind-0xC9 envelope and send them */
};

/* packet / record kind bytes (byte 0 of a packet, or the first byte of a record built by Record_InitKindXX) */
enum {
    PKT_KIND_READY_FLAG = 0xdc,   /* 4 bytes: kind, flag, size (u16 at +2) */
    PKT_KIND_ENVELOPE   = 0xc9,   /* wraps another packet: kind, 0, total size (u16 at +2), then the packet */
    PKT_KIND_LOOPBACK_NOTE = 0x71,
    PKT_LEN_WORDS_BYTE  = 1       /* byte 1 of a packet = its size in 32-bit words */
};

/* ---- the senders ---- */
static const u32 K_Net_SendViaDispatch      = PSO3_Net_SendViaDispatch;
static const u32 K_Net_SendToPlayerOrLoopback = PSO3_Net_SendToPlayerOrLoopback;
static const u32 K_Net_SendPacket           = PSO3_Net_SendPacket;
static const u32 K_Net_SendPacketTraced     = PSO3_Net_SendPacketTraced;
static const u32 K_Net_SendCardClientData   = PSO3_Net_SendCardClientData;
static const u32 K_Net_SndPsoData2          = PSO3_Net_SndPsoData2;
static const u32 K_Net_DispatchPacket       = PSO3_Net_DispatchPacket;
static const u32 K_Scene_GetCurrent         = PSO3_Scene_GetCurrent_8000E9C8;
static const u32 K_sprintf                  = SDK_sprintf;
static const u32 K_memmove                  = SDK_memmove;

/* ---- byte-swap helpers called by the thunks (each swaps the fields of one packet kind) ---- */
static const u32 K_ByteSwap16At2_Thunk29    = PSO3_ByteSwap16At2_Thunk29;
static const u32 K_ByteSwapPlus2_Dup        = PSO3_ByteSwap16AtPlus2_Dup;
static const u32 K_ByteSwap16At2_Thunk26    = PSO3_ByteSwap16At2_Thunk26;
static const u32 K_PacketTraceHook          = PSO3_Battle_PacketTraceHook;
static const u32 K_SetLocalPlayerSlotAndSwap = PSO3_Packet_SetLocalPlayerSlotAndSwap;

/* ---- other callees ---- */
static const u32 K_List_FindFreeSlot        = PSO3_List_FindFreeSlot;
static const u32 K_Slot_SetBytes            = PSO3_Slot_SetBytes;
static const u32 K_ByteSwap32InPlace_ThunkY = PSO3_ByteSwap32InPlace_ThunkY;
static const u32 K_Net_IsLinkUp             = PSO3_Net_IsLinkUp;
static const u32 K_Net_PollState            = PSO3_Net_PollState;
static const u32 K_Table_GetNegatedIndex    = PSO3_Table_GetNegatedIndex;
static const u32 K_Object_ProcessArg        = PSO3_Object_ProcessArg;
static const u32 K_AVE_Send                 = SDK_AVE_Send;
static const u32 K_Battle_IsLocalIdxEq5BAC  = PSO3_Battle_IsLocalIdxEq5BAC;
static const u32 K_BattlePkt_Init1D         = PSO3_BattlePkt_Init1D;
static const u32 K_Packet_Send_Thunk13      = PSO3_Packet_Send_Thunk13;
static const u32 K_GetGlobalByte6CC8_ThunkG = PSO3_GetGlobalByte6CC8_ThunkG;
static const u32 K_Net_SendPacketTraced_Thunk7 = PSO3_Net_SendPacketTraced_Thunk7;
static const u32 K_Record_InitKind69        = PSO3_Record_InitKind69;
static const u32 K_Net_PrepareAndSendDispatch = PSO3_Net_PrepareAndSendDispatch;
static const u32 K_Record_InitKindBA        = PSO3_Record_InitKindBA;
static const u32 K_Scene_IsOnlineOrOffline  = PSO3_Scene_IsOnlineOrOffline;
static const u32 K_CardTradeList_GetOwnerGameData_ThunkA = PSO3_CardTradeList_GetOwnerGameData_ThunkA;
static const u32 K_Net_SendToPlayerOrLoopback_Thunk2 = PSO3_Net_SendToPlayerOrLoopback_Thunk2;
static const u32 K_Net_SendToPlayerOrLoopbackThunk = PSO3_Net_SendToPlayerOrLoopbackThunk;
static const u32 K_Record_InitKindBB        = PSO3_Record_InitKindBB;
static const u32 K_Net_SendViaDispatch_Thunk2 = PSO3_Net_SendViaDispatch_Thunk2;
static const u32 K_Net_SendToPlayerOrLoopback_Thunk = PSO3_Net_SendToPlayerOrLoopback_Thunk;
static const u32 K_Net_SendToPlayerOrLoopback_Thunk3 = PSO3_Net_SendToPlayerOrLoopback_Thunk3;
static const u32 K_Record_InitKindBE        = PSO3_Record_InitKindBE;
static const u32 K_Net_SendKansenAndDispatch_Thunk = PSO3_Net_SendKansenAndDispatch_Thunk;
static const u32 K_Record_InitKindBF        = PSO3_Record_InitKindBF;
static const u32 K_Net_SendViaDispatchViaThunk2 = PSO3_Net_SendViaDispatchViaThunk2;
static const u32 K_Net_SendKansenAndDispatch = PSO3_Net_SendKansenAndDispatch;

/* ---- helpers ---- */

/* "prepare the packet, then send it": first(pkt), then r3 = second(pkt).  Every swap-and-send thunk is this. */
static void call_then(CPUState* ctx, u32 first, u32 second) {
    const u32 pkt = ctx->gpr[3];
    guest_call(ctx, first, pkt);
    ctx->gpr[3] = guest_call(ctx, second, pkt);
}

/* the same for a sender that takes a target player as its second argument (r4 stays in place between the calls) */
static void call_then_target(CPUState* ctx, u32 first, u32 second) {
    const u32 pkt = ctx->gpr[3], target = ctx->gpr[4];
    guest_call(ctx, first, pkt, target);
    ctx->gpr[3] = guest_call(ctx, second, pkt, target);
}

/* hand `pkt` (byte 1 = size in words) to the network object, or - when `loopback` - dispatch it to ourselves */
static void dispatch_locally(CPUState* ctx, u32 pkt) {
    g_w32(ctx, SMALL_DATA(SD_LOCAL_DISPATCH), 1);
    guest_call(ctx, K_Net_DispatchPacket, pkt);
    g_w32(ctx, SMALL_DATA(SD_LOCAL_DISPATCH), 0);
}

/* call a method of the network object's vtable: slot `off` of the table at obj+NETOBJ_VTABLE */
static u32 net_obj_method(CPUState* ctx, u32 obj, u32 off, u32 a, u32 b) {
    return guest_call(ctx, g_u32(ctx, g_u32(ctx, obj + NETOBJ_VTABLE) + off), obj, a, b);
}

/* the kind-0xDC "ready flag" packet (4 bytes: kind, flag, size) sent through the net object's vtable slot 0x28 */
static void send_ready_flag(CPUState* ctx, u32 flag) {
    enum { FRAME = 0x20, PKT = 8 };
    const u32 obj = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    g_w8(ctx, sp + PKT, PKT_KIND_READY_FLAG);
    g_w8(ctx, sp + PKT + 1, flag);
    g_w16(ctx, sp + PKT + 2, 4);
    guest_call(ctx, K_ByteSwapPlus2_Dup, sp + PKT);
    ctx->gpr[3] = net_obj_method(ctx, obj, NETVT_SEND, sp + PKT, 4);
    port_frame_leave(ctx, FRAME);
}

/* a trade-card-server message: a kind-BB record in the frame (halfwords from +4 of the record, extra words from +8),
 * filled by `fill`, sent through `send`; the server then waits 0x1E frames (word +0x20 of the server object) */
enum { TCS_COOLDOWN = 0x20, TCS_COOLDOWN_FRAMES = 0x1e,
       TCS_REQUEST = 0x2c,    /* word per side (this + side*4): the request slot, 4 = none */
       TCS_ANSWER = 0x34 };   /* word per side: the answer slot, 4 = none */

/* =====================================================================================
 *  Senders
 * ===================================================================================== */

/* PSO3_Net_SendSmallPacket(this, a, b, c, d, e) (original: 0x800259C4, 30 ins): finds the first free slot
 * (List_FindFreeSlot(this, 0)); when there is one (< 12) fills it (Slot_SetBytes(this, slot, a, b, c, d, e))
 * and sets bit 0 of the word at this+0.  Returns the last callee's r3.  Queues data, no packet is sent here. */
void port_Net_SendSmallPacket_nksend(CPUState* ctx) {
    const u32 self = ctx->gpr[3], a = ctx->gpr[4], b = ctx->gpr[5], c = ctx->gpr[6], d = ctx->gpr[7], e = ctx->gpr[8];
    const u32 slot = guest_call(ctx, K_List_FindFreeSlot, self, 0);
    ctx->gpr[3] = slot;
    if ((s32)slot < 0xc) {
        ctx->gpr[3] = guest_call(ctx, K_Slot_SetBytes, self, slot, a, b, c, d, e);
        g_w32(ctx, self, g_u32(ctx, self) | 1);
    }
}

/* offsets in the link object (the `this` of Net_Send) */
enum {
    LNK_HANDLE = 0x28,          /* s16 link handle, -1 = not open */
    LNK_STATUS = 0x2a,          /* s8 status; bit 0 = an error happened */
    LNK_SEND_STATE = 0x30,
    LNK_SENDQ_FREE = 0x2874,    /* s16: <0 = the send queue is unusable */
    LNK_SENDQ_LIMIT = 0x2878,   /* largest packet that fits */
    LNK_SWAP_BUF = 0x2884,      /* buffer byte-swapped in place when the flag below is set */
    LNK_SWAP_FLAG = 0x38f4,
    LNK_VTABLE = 0x18,          /* vtable pointer of the link object */
    LNK_VT_ON_ERROR = 0x1c      /* vtable slot called after a send error */
};

/* the body of Net_Send, run inside its 0x20-byte frame; returns the result as a signed value */
static s32 net_send_body(CPUState* ctx, u32 sp, u32 self, u32 data, u32 len) {
    if ((s16)g_u16(ctx, self + LNK_HANDLE) == -1) return -1;
    if (g_u32(ctx, self + LNK_SWAP_FLAG) != 0) guest_call(ctx, K_ByteSwap32InPlace_ThunkY, self + LNK_SWAP_BUF);
    if ((s8)g_u8(ctx, self + LNK_STATUS) != 0) return -1;
    if (guest_call(ctx, K_Net_IsLinkUp) == 0) return -1;

    const s32 poll = (s16)guest_call(ctx, K_Net_PollState, self);
    if (poll != 0) {
        /* the link reports a problem: report the table entry for it to the link object, mark the error */
        const u32 entry = guest_call(ctx, K_Table_GetNegatedIndex, (u32)poll);
        guest_call(ctx, K_Object_ProcessArg, self, entry);
        g_w8(ctx, self + LNK_STATUS, g_u8(ctx, self + LNK_STATUS) | 1);
        return 1;
    }
    if (g_u32(ctx, self + LNK_SENDQ_LIMIT) <= len) {            /* packet does not fit */
        g_w8(ctx, self + LNK_STATUS, g_u8(ctx, self + LNK_STATUS) | 1);
        return 1;
    }
    if ((s16)g_u16(ctx, self + LNK_SENDQ_FREE) < 0) {          /* queue unusable */
        g_w8(ctx, self + LNK_STATUS, g_u8(ctx, self + LNK_STATUS) | 1);
        return 1;
    }
    /* the send descriptor in the frame: halfword length at +0, data pointer at +4 */
    g_w32(ctx, sp + 0xc, data);
    g_w16(ctx, sp + 8, len);
    g_w32(ctx, self + LNK_SEND_STATE, 0);
    const s32 res = (s16)guest_call(ctx, K_AVE_Send, (u32)(s32)(s16)g_u16(ctx, self + LNK_HANDLE), 0, 1, sp + 8);
    if (res >= 1 || res < -1) {
        /* a send error (or a positive code): flag it, report it, and let the link object's vtable slot 0x1C react */
        g_w8(ctx, self + LNK_STATUS, g_u8(ctx, self + LNK_STATUS) | 1);
        const u32 entry = guest_call(ctx, K_Table_GetNegatedIndex, (u32)res);
        guest_call(ctx, K_Object_ProcessArg, self, entry);
        guest_call(ctx, g_u32(ctx, g_u32(ctx, self + LNK_VTABLE) + LNK_VT_ON_ERROR), self);
    }
    return res;
}

/* PSO3_Net_Send(this, data, len) (original: 0x8002693C, 87 ins): sends `len` bytes at `data` over the link
 * object `this`.  Returns -1 when the link is closed / has an error flag / is down, 1 when the link reports a
 * problem or the packet is too large or the queue is unusable (all of these set the error bit 0 of
 * this+0x2A), otherwise the result of AVE_Send (a send error also flags and reports it).
 * Host-side effect: sends data (AVE_Send). */
void port_Net_Send(CPUState* ctx) {
    enum { FRAME = 0x20 };
    const u32 self = ctx->gpr[3], data = ctx->gpr[4], len = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, FRAME);
    const s32 r = net_send_body(ctx, sp, self, data, len);
    port_frame_leave(ctx, FRAME);
    ctx->gpr[3] = (u32)r;
}

/* PSO3_Net_SendCardClientData(net, pkt, size) (original: 0x800F57FC, 44 ins): formats a debug line (sprintf of
 * the packet's first byte and the size into the frame), and, when the net object's flag at +0x3910 is set,
 * wraps the packet in a kind-0xC9 envelope (size + 4) in the frame (copy at +4) and sends that through the
 * net object's vtable slot 0x28.  Host-side effect: sends a network packet. */
void port_Net_SendCardClientData(CPUState* ctx) {
    enum { FRAME = 0x4a0, TEXT = 8, ENV = 0x88 };
    const u32 net = ctx->gpr[3], pkt = ctx->gpr[4], size = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, FRAME);
    ctx->gpr[3] = guest_call(ctx, K_sprintf, sp + TEXT, LISADDI(-0x7fc1, -0x6a8), (u32)g_s8(ctx, pkt), size);
    if (g_u32(ctx, net + NETOBJ_CARD_SEND_ON) != 0) {
        const u32 total = size + 4;
        g_w8(ctx, sp + ENV, PKT_KIND_ENVELOPE);
        g_w8(ctx, sp + ENV + 1, 0);
        g_w16(ctx, sp + ENV + 2, total);
        guest_call(ctx, K_memmove, sp + ENV + 4, pkt, size);
        guest_call(ctx, K_ByteSwap16At2_Thunk26, sp + ENV);
        ctx->gpr[3] = net_obj_method(ctx, net, NETVT_SEND, sp + ENV, total & 0xFFFF);
    }
    port_frame_leave(ctx, FRAME);
}

/* PSO3_Net_SendPacket(pkt) (original: 0x800FCF28, 24 ins): with a network object, sends the packet (size = byte 1
 * * 4) through Net_SendCardClientData; then dispatches it locally.  Host-side effect: sends a network packet. */
void port_Net_SendPacket(CPUState* ctx) {
    const u32 pkt = ctx->gpr[3];
    const u32 net = g_u32(ctx, SMALL_DATA(SD_NET_OBJ));
    if (net != 0) guest_call(ctx, K_Net_SendCardClientData, net, pkt, g_u8(ctx, pkt + 1) << 2);
    dispatch_locally(ctx, pkt);
}

/* PSO3_Net_SendPsoDataToScene(pkt) (original: 0x800FCF88, 29 ins): in scene 0xE the packet is only dispatched
 * locally; otherwise, with a network object, it is sent to the host's slot (r13-0x5BAC) with Net_SndPsoData2
 * (size = byte 1 * 4).  Host-side effect: sends a network packet. */
void port_Net_SendPsoDataToScene(CPUState* ctx) {
    const u32 pkt = ctx->gpr[3];
    const u32 size = g_u8(ctx, pkt + 1) << 2;
    if (guest_call(ctx, K_Scene_GetCurrent) == 0xe) {
        dispatch_locally(ctx, pkt);
    } else {
        const u32 net = g_u32(ctx, SMALL_DATA(SD_NET_OBJ));
        if (net != 0) guest_call(ctx, K_Net_SndPsoData2, net, g_u32(ctx, SMALL_DATA(SD_HOST_PLAYER)), pkt, size);
    }
}

/* PSO3_Net_SendToPlayerOrLoopback(pkt, target) (original: 0x800FCFFC, 23 ins): when `target` is the local player
 * (r13-0x5BB8) the packet is dispatched to ourselves; otherwise, with a network object, it is sent to `target`
 * with Net_SndPsoData2 (size = byte 1 * 4).  Host-side effect: sends a network packet. */
void port_Net_SendToPlayerOrLoopback(CPUState* ctx) {
    const u32 pkt = ctx->gpr[3], target = ctx->gpr[4];
    const u32 size = g_u8(ctx, pkt + 1) << 2;
    if (g_u32(ctx, SMALL_DATA(SD_LOCAL_PLAYER)) == target) {
        dispatch_locally(ctx, pkt);
    } else {
        const u32 net = g_u32(ctx, SMALL_DATA(SD_NET_OBJ));
        if (net != 0) guest_call(ctx, K_Net_SndPsoData2, net, target, pkt, size);
    }
}

/* PSO3_Net_SendPacketTraced(pkt) (original: 0x80258890, 13 ins): Battle_PacketTraceHook(pkt), then
 * Net_SendPacket(pkt).  Host-side effect: sends a network packet. */
void port_Net_SendPacketTraced(CPUState* ctx) { call_then(ctx, K_PacketTraceHook, K_Net_SendPacket); }

/* =====================================================================================
 *  Swap-and-send thunks: byte-swap the packet with the helper for its kind, then send it
 *  (r3 = the sender's result).  All of them send a network packet.
 * ===================================================================================== */

/* ... through Net_SendToPlayerOrLoopback(pkt, target) */

/* PSO3_Net_SendToPlayerOrLoopback_Thunk5 (original: 0x8002933C, 15 ins): ByteSwapU16At2U32At4AndCopy, send. */
void port_Net_SendToPlayerOrLoopback_Thunk5_nksend(CPUState* ctx) { call_then_target(ctx, PSO3_ByteSwapU16At2U32At4AndCopy, K_Net_SendToPlayerOrLoopback); }

/* PSO3_Net_SendToPlayerOrLoopback_Thunk2 (original: 0x8029B048, 15 ins): ByteSwap16At2And32Alt33, send. */
void port_Net_SendToPlayerOrLoopback_Thunk2(CPUState* ctx) { call_then_target(ctx, PSO3_ByteSwap16At2And32Alt33, K_Net_SendToPlayerOrLoopback); }

/* PSO3_Net_SendToPlayerOrLoopback_Thunk (original: 0x802A4D70, 15 ins): Packet_SetLocalPlayerSlotAndSwap, send. */
void port_Net_SendToPlayerOrLoopback_Thunk(CPUState* ctx) { call_then_target(ctx, K_SetLocalPlayerSlotAndSwap, K_Net_SendToPlayerOrLoopback); }

/* ... through Net_SendPacketTraced(pkt) */

/* PSO3_Net_SendPacketTraced_Thunk4 (original: 0x80091488, 13 ins): ByteSwap16At2And32Alt32, send. */
void port_Net_SendPacketTraced_Thunk4(CPUState* ctx) { call_then(ctx, PSO3_ByteSwap16At2And32Alt32, K_Net_SendPacketTraced); }

/* PSO3_Net_PrepareAndSend (original: 0x800944C8, 13 ins): ByteSwap16At2_Thunk28, send. */
void port_Net_PrepareAndSend(CPUState* ctx) { call_then(ctx, PSO3_ByteSwap16At2_Thunk28, K_Net_SendPacketTraced); }

/* PSO3_Net_SendPacketTraced_Thunk6 (original: 0x801E8038, 13 ins): ByteSwap16At2_Thunk37, send. */
void port_Net_SendPacketTraced_Thunk6(CPUState* ctx) { call_then(ctx, PSO3_ByteSwap16At2_Thunk37, K_Net_SendPacketTraced); }

/* PSO3_Net_SendTracedSwapped51 (original: 0x8021D490, 13 ins): ByteSwap16At2And32Alt51, send. */
void port_Net_SendTracedSwapped51(CPUState* ctx) { call_then(ctx, PSO3_ByteSwap16At2And32Alt51, K_Net_SendPacketTraced); }

/* PSO3_Net_SendPacketTraced_Thunk5 (original: 0x8022DECC, 13 ins): ByteSwap16At2And32Alt44, send. */
void port_Net_SendPacketTraced_Thunk5(CPUState* ctx) { call_then(ctx, PSO3_ByteSwap16At2And32Alt44, K_Net_SendPacketTraced); }

/* PSO3_Net_SendPacketTraced_Thunk7 (original: 0x8022E4B4, 13 ins): ByteSwap16At2_Thunk44, send. */
void port_Net_SendPacketTraced_Thunk7(CPUState* ctx) { call_then(ctx, PSO3_ByteSwap16At2_Thunk44, K_Net_SendPacketTraced); }

/* PSO3_Net_SendPacketTraced_Thunk8 (original: 0x802307C4, 13 ins): ByteSwap16At2_Thunk45, send. */
void port_Net_SendPacketTraced_Thunk8(CPUState* ctx) { call_then(ctx, PSO3_ByteSwap16At2_Thunk45, K_Net_SendPacketTraced); }

/* PSO3_Net_SendPacketTraced_Thunk9 (original: 0x8028F9A4, 13 ins): ByteSwap16At2And16And32Alt5, send. */
void port_Net_SendPacketTraced_Thunk9(CPUState* ctx) { call_then(ctx, PSO3_ByteSwap16At2And16And32Alt5, K_Net_SendPacketTraced); }

/* PSO3_Net_SendPacketTraced_Thunk3 (original: 0x802A26B0, 13 ins): ByteSwap16At2_Thunk49, send. */
void port_Net_SendPacketTraced_Thunk3(CPUState* ctx) { call_then(ctx, PSO3_ByteSwap16At2_Thunk49, K_Net_SendPacketTraced); }

/* PSO3_Net_SendPacketTraced_Thunk2 (original: 0x802AAF2C, 13 ins): ByteSwap16At2_Thunk50, send. */
void port_Net_SendPacketTraced_Thunk2(CPUState* ctx) { call_then(ctx, PSO3_ByteSwap16At2_Thunk50, K_Net_SendPacketTraced); }

/* PSO3_Net_SendPacketSwapped (original: 0x802AAFC0, 13 ins): ByteSwap16At2And16Alt14, send. */
void port_Net_SendPacketSwapped(CPUState* ctx) { call_then(ctx, PSO3_ByteSwap16At2And16Alt14, K_Net_SendPacketTraced); }

/* PSO3_Net_SendPacketTraced_Thunk (original: 0x802EE728, 13 ins): ByteSwap16At2_Thunk52, send. */
void port_Net_SendPacketTraced_Thunk(CPUState* ctx) { call_then(ctx, PSO3_ByteSwap16At2_Thunk52, K_Net_SendPacketTraced); }

/* ... through Net_SendViaDispatch(pkt) */

/* PSO3_Net_SendSwappedViaDispatch (original: 0x8012415C, 13 ins): ByteSwap16At2And16Alt20, send. */
void port_Net_SendSwappedViaDispatch(CPUState* ctx) { call_then(ctx, PSO3_ByteSwap16At2And16Alt20, K_Net_SendViaDispatch); }

/* PSO3_Net_SendViaDispatch_Thunk3 (original: 0x8013F640, 13 ins): ByteSwap16At2And16Alt46, send. */
void port_Net_SendViaDispatch_Thunk3(CPUState* ctx) { call_then(ctx, PSO3_ByteSwap16At2And16Alt46, K_Net_SendViaDispatch); }

/* PSO3_Net_SendViaDispatchWithSwap (original: 0x801CA3F4, 13 ins): ByteSwap16And32_Alt12, send. */
void port_Net_SendViaDispatchWithSwap(CPUState* ctx) { call_then(ctx, PSO3_ByteSwap16And32_Alt12, K_Net_SendViaDispatch); }

/* PSO3_Net_PrepareAndSendDispatch (original: 0x801CDA2C, 13 ins): ByteSwap16At2And16Alt49, send. */
void port_Net_PrepareAndSendDispatch(CPUState* ctx) { call_then(ctx, PSO3_ByteSwap16At2And16Alt49, K_Net_SendViaDispatch); }

/* PSO3_Net_SendViaDispatchViaThunk2 (original: 0x8030E614, 13 ins): ByteSwap16At2And32Alt58_Thunk, send. */
void port_Net_SendViaDispatchViaThunk2(CPUState* ctx) { call_then(ctx, PSO3_ByteSwap16At2And32Alt58_Thunk, K_Net_SendViaDispatch); }

/* PSO3_Net_SendViaDispatch_Thunk2 (original: 0x802A4D28, 13 ins): Packet_SetLocalPlayerSlotAndSwap, send. */
void port_Net_SendViaDispatch_Thunk2_nksend(CPUState* ctx) { call_then(ctx, K_SetLocalPlayerSlotAndSwap, K_Net_SendViaDispatch); }

/* ... through Net_SendKansenAndDispatch(pkt) */

/* PSO3_Net_SendKansenAndDispatch_Thunk (original: 0x8030C458, 13 ins): ByteSwap16At2And32Alt57_Thunk, send. */
void port_Net_SendKansenAndDispatch_Thunk(CPUState* ctx) { call_then(ctx, PSO3_ByteSwap16At2And32Alt57_Thunk, K_Net_SendKansenAndDispatch); }

/* =====================================================================================
 *  Ready flag
 * ===================================================================================== */

/* PSO3_Net_SendReadyFlagOff(net) (original: 0x800F0BCC, 25 ins): sends the 4-byte kind-0xDC packet with flag 0
 * through the net object (vtable slot 0x28).  Host-side effect: sends a network packet. */
void port_Net_SendReadyFlagOff(CPUState* ctx) { send_ready_flag(ctx, 0); }

/* PSO3_Net_SendReadyFlagOn(net) (original: 0x800F0C64, 25 ins): the same with flag 1. */
void port_Net_SendReadyFlagOn(CPUState* ctx) { send_ready_flag(ctx, 1); }

/* =====================================================================================
 *  Small message senders (records built in the frame)
 * ===================================================================================== */

/* PSO3_Net_SendToPlayerOrLoopbackWithSwap(target) (original: 0x80092B68, 21 ins): builds the 4-byte packet
 * {kind 0x71, 1, 0} in the frame, byte-swaps it (ByteSwap16At2_Thunk29) and sends it to `target`
 * (Net_SendToPlayerOrLoopback).  Host-side effect: sends a network packet. */
void port_Net_SendToPlayerOrLoopbackWithSwap(CPUState* ctx) {
    enum { FRAME = 0x20, PKT = 8 };
    const u32 target = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    g_w8(ctx, sp + PKT, PKT_KIND_LOOPBACK_NOTE);
    g_w8(ctx, sp + PKT + 1, 1);
    g_w16(ctx, sp + PKT + 2, 0);
    guest_call(ctx, K_ByteSwap16At2_Thunk29, sp + PKT);
    ctx->gpr[3] = guest_call(ctx, K_Net_SendToPlayerOrLoopback, sp + PKT, target);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_Net_PrepareAndSendDispatch_Thunk3(value) (original: 0x801CD9E8, 17 ins): a kind-0x69 record in the frame
 * with halfword +4 = value and halfword +8 = 2, sent with Net_PrepareAndSendDispatch.  Sends a network packet. */
void port_Net_PrepareAndSendDispatch_Thunk3(CPUState* ctx) {
    enum { FRAME = 0x20, REC = 8 };
    const u32 value = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    guest_call(ctx, K_Record_InitKind69, sp + REC);
    g_w16(ctx, sp + REC + 4, value);
    g_w16(ctx, sp + REC + 8, 2);
    ctx->gpr[3] = guest_call(ctx, K_Net_PrepareAndSendDispatch, sp + REC);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_Net_PrepareAndSendDispatch_Thunk2(value) (original: 0x801CDA74, 17 ins): as above with halfword +8 = 1. */
void port_Net_PrepareAndSendDispatch_Thunk2(CPUState* ctx) {
    enum { FRAME = 0x20, REC = 8 };
    const u32 value = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    guest_call(ctx, K_Record_InitKind69, sp + REC);
    g_w16(ctx, sp + REC + 4, value);
    g_w16(ctx, sp + REC + 8, 1);
    ctx->gpr[3] = guest_call(ctx, K_Net_PrepareAndSendDispatch, sp + REC);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_Net_PrepareAndSendDispatch_Thunk(a, b) (original: 0x801CDD08, 27 ins): a kind-0x69 record in the frame:
 * halfword +4 = a, +8 = 0, +0xA = b, and +6 = 1 (it is first stored as 0xFFFF and then overwritten, in this
 * order); sent with Net_PrepareAndSendDispatch.  Sends a network packet.  (The last 3 instructions counted in
 * the list, at 0x801CDD68, are a separate tiny function after the blr.) */
void port_Net_PrepareAndSendDispatch_Thunk(CPUState* ctx) {
    enum { FRAME = 0x20, REC = 8 };
    const u32 a = ctx->gpr[3], b = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, FRAME);
    guest_call(ctx, K_Record_InitKind69, sp + REC);
    g_w16(ctx, sp + REC + 6, 0xFFFF);
    g_w16(ctx, sp + REC + 4, a);
    g_w16(ctx, sp + REC + 8, 0);
    g_w16(ctx, sp + REC + 0xa, b);
    g_w16(ctx, sp + REC + 6, 1);
    ctx->gpr[3] = guest_call(ctx, K_Net_PrepareAndSendDispatch, sp + REC);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_Net_SendBattleKind1D() (original: 0x8022BD50, 17 ins): when the local player is the host
 * (r13-0x5BB8 == r13-0x5BAC) builds the battle kind-0x1D packet in the frame and sends it. Returns 0.
 * Sends a network packet. */
void port_Net_SendBattleKind1D(CPUState* ctx) {
    enum { FRAME = 0x20, PKT = 8 };
    const u32 sp = port_frame_enter(ctx, FRAME);
    if (guest_call(ctx, K_Battle_IsLocalIdxEq5BAC) != 0) {
        guest_call(ctx, K_BattlePkt_Init1D, sp + PKT);
        guest_call(ctx, K_Packet_Send_Thunk13, sp + PKT);
    }
    ctx->gpr[3] = 0;
    port_frame_leave(ctx, FRAME);
}

/* PSO3_Net_SendBattleKind1D_Thunk() (original: 0x802955B4, 8 ins): calls Net_SendBattleKind1D; returns its 0.
 * Sends a network packet. */
void port_Net_SendBattleKind1D_Thunk(CPUState* ctx) { ctx->gpr[3] = guest_call(ctx, PSO3_Net_SendBattleKind1D); }

/* PSO3_Net_SendTracedWithGlobalByte() (original: 0x8022C024, 11 ins): GetGlobalByte6CC8_ThunkG fills a packet in
 * the frame (kind byte +4 = 0x1A, size byte +1 = 2, ...); it is then sent with SendPacketTraced_Thunk7.
 * Sends a network packet. */
void port_Net_SendTracedWithGlobalByte(CPUState* ctx) {
    enum { FRAME = 0x10, PKT = 8 };
    const u32 sp = port_frame_enter(ctx, FRAME);
    guest_call(ctx, K_GetGlobalByte6CC8_ThunkG, sp + PKT);
    ctx->gpr[3] = guest_call(ctx, K_Net_SendPacketTraced_Thunk7, sp + PKT);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_Net_SendToPlayerOrLoopbackThunk (original: 0x8029AAA8, 24 ins) (a, b): builds a kind-0xBA record in the
 * frame; unless the scene is 0xF (Scene_IsOnlineOrOffline) it sets halfword +4 = b & 0xFF and sends it to the
 * card-trade owner of `a` (CardTradeList_GetOwnerGameData_ThunkA(a)) with SendToPlayerOrLoopback_Thunk2.
 * Sends a network packet. */
void port_Net_SendToPlayerOrLoopbackThunk_nksend(CPUState* ctx) {
    enum { FRAME = 0x20, REC = 8 };
    const u32 a = ctx->gpr[3], b = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, FRAME);
    guest_call(ctx, K_Record_InitKindBA, sp + REC);
    if (guest_call(ctx, K_Scene_IsOnlineOrOffline) == 0) {
        g_w16(ctx, sp + REC + 4, b & 0xFF);
        const u32 owner = guest_call(ctx, K_CardTradeList_GetOwnerGameData_ThunkA, a);
        ctx->gpr[3] = guest_call(ctx, K_Net_SendToPlayerOrLoopback_Thunk2, sp + REC, owner);
    }
    port_frame_leave(ctx, FRAME);
}

/* PSO3_Net_SendToPlayerOrLoopbackThunk2(a, kind) (original: 0x8029A6EC, 28 ins): maps kind 0, 1, 2, 3 to the
 * message codes 3, 4, 5, 6 and calls SendToPlayerOrLoopbackThunk(a, code); any other kind sends nothing.
 * Sends a network packet. */
void port_Net_SendToPlayerOrLoopbackThunk2_nksend(CPUState* ctx) {
    const u32 a = ctx->gpr[3];
    const s32 kind = (s32)ctx->gpr[4];
    if (kind >= 0 && kind < 4) ctx->gpr[3] = guest_call(ctx, K_Net_SendToPlayerOrLoopbackThunk, a, (u32)(kind + 3));
}

/* =====================================================================================
 *  Trade-card server messages (kind-0xBB records; each also starts the server's 0x1E-frame wait at +0x20)
 * ===================================================================================== */

/* PSO3_Net_SendToPlayerOrLoopback_Thunk4(this, msg) (original: 0x802A4384, 26 ins): msg is {u16 +2 value, s16 +6
 * side}.  When the side's answer slot (this + side*4 + 0x34) is 4 ("none") it takes msg+2; otherwise, when the
 * side's request slot (+0x2C) is not 4 and this client is the host (r13-0x5BB8 == r13-0x5BAC), the value is
 * sent to that side with Thunk3(this, side, request, msg+2).  Sends a network packet. */
void port_Net_SendToPlayerOrLoopback_Thunk4_nksend(CPUState* ctx) {
    const u32 self = ctx->gpr[3], msg = ctx->gpr[4];
    const s32 side = g_s16(ctx, msg + 6);
    const u32 e = self + ((u32)side << 2);
    if ((s32)g_u32(ctx, e + TCS_ANSWER) == 4) {
        g_w32(ctx, e + TCS_ANSWER, g_u16(ctx, msg + 2));
        return;
    }
    const u32 request = g_u32(ctx, e + TCS_REQUEST);
    if ((s32)request == 4) return;
    if (g_s32(ctx, SMALL_DATA(SD_LOCAL_PLAYER)) != g_s32(ctx, SMALL_DATA(SD_HOST_PLAYER))) return;
    ctx->gpr[3] = guest_call(ctx, K_Net_SendToPlayerOrLoopback_Thunk3, self, (u32)side, request, g_u16(ctx, msg + 2));
}

/* PSO3_Net_SendViaDispatch_Thunk17(this) (original: 0x802A4560, 18 ins): kind-0xBB record with halfword +4 = 4,
 * sent with SendViaDispatch_Thunk2; then this+0x20 = 0x1E.  Sends a network packet. */
void port_Net_SendViaDispatch_Thunk17_nksend(CPUState* ctx) {
    enum { FRAME = 0x30, REC = 8 };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    guest_call(ctx, K_Record_InitKindBB, sp + REC);
    g_w16(ctx, sp + REC + 4, 4);
    ctx->gpr[3] = guest_call(ctx, K_Net_SendViaDispatch_Thunk2, sp + REC);
    g_w32(ctx, self + TCS_COOLDOWN, TCS_COOLDOWN_FRAMES);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_Net_SendViaDispatch_Thunk15(this, a, b) (original: 0x802A45A8, 27 ins): kind-0xBB record with halfword
 * +4 = 3 and the words a, b at +8 / +0xC; sent with SendViaDispatch_Thunk2; then this+0x20 = 0x1E.
 * Sends a network packet. */
void port_Net_SendViaDispatch_Thunk15(CPUState* ctx) {
    enum { FRAME = 0x30, REC = 8 };
    const u32 self = ctx->gpr[3], a = ctx->gpr[4], b = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, FRAME);
    guest_call(ctx, K_Record_InitKindBB, sp + REC);
    g_w16(ctx, sp + REC + 4, 3);
    g_w32(ctx, sp + REC + 8, a);
    g_w32(ctx, sp + REC + 0xc, b);
    ctx->gpr[3] = guest_call(ctx, K_Net_SendViaDispatch_Thunk2, sp + REC);
    g_w32(ctx, self + TCS_COOLDOWN, TCS_COOLDOWN_FRAMES);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_Net_SendToPlayerOrLoopback_Thunk3(this, side, value, target) (original: 0x802A4614, 32 ins): kind-0xBB
 * record with halfword +4 = 1, +6 = side and the word `value` at +8; when target == 4 it goes out with
 * SendViaDispatch_Thunk2, otherwise to that player with SendToPlayerOrLoopback_Thunk; then this+0x20 = 0x1E.
 * Sends a network packet. */
void port_Net_SendToPlayerOrLoopback_Thunk3(CPUState* ctx) {
    enum { FRAME = 0x30, REC = 8 };
    const u32 self = ctx->gpr[3], side = ctx->gpr[4], value = ctx->gpr[5], target = ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, FRAME);
    guest_call(ctx, K_Record_InitKindBB, sp + REC);
    g_w16(ctx, sp + REC + 4, 1);
    g_w16(ctx, sp + REC + 6, side);
    g_w32(ctx, sp + REC + 8, value);
    if ((s32)target == 4) ctx->gpr[3] = guest_call(ctx, K_Net_SendViaDispatch_Thunk2, sp + REC);
    else ctx->gpr[3] = guest_call(ctx, K_Net_SendToPlayerOrLoopback_Thunk, sp + REC, target);
    g_w32(ctx, self + TCS_COOLDOWN, TCS_COOLDOWN_FRAMES);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_Net_SendViaDispatch_Thunk16(this, a, b) (original: 0x802A4694, 20 ins): kind-0xBB record with halfwords
 * +4 = a, +6 = b; sent with SendViaDispatch_Thunk2; then this+0x20 = 0x1E.  Sends a network packet. */
void port_Net_SendViaDispatch_Thunk16_nksend(CPUState* ctx) {
    enum { FRAME = 0x30, REC = 8 };
    const u32 self = ctx->gpr[3], a = ctx->gpr[4], b = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, FRAME);
    guest_call(ctx, K_Record_InitKindBB, sp + REC);
    g_w16(ctx, sp + REC + 4, a);
    g_w16(ctx, sp + REC + 6, b);
    ctx->gpr[3] = guest_call(ctx, K_Net_SendViaDispatch_Thunk2, sp + REC);
    g_w32(ctx, self + TCS_COOLDOWN, TCS_COOLDOWN_FRAMES);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_Net_SendKansenAndDispatch_Thunk2(src) (original: 0x8030C17C, 18 ins): kind-0xBE record in the frame with
 * its words +4 / +8 copied from src+0 / src+4, sent with SendKansenAndDispatch_Thunk.  Sends a network packet. */
void port_Net_SendKansenAndDispatch_Thunk2(CPUState* ctx) {
    enum { FRAME = 0x20, REC = 8 };
    const u32 src = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    guest_call(ctx, K_Record_InitKindBE, sp + REC);
    g_w32(ctx, sp + REC + 4, g_u32(ctx, src));
    g_w32(ctx, sp + REC + 8, g_u32(ctx, src + 4));
    ctx->gpr[3] = guest_call(ctx, K_Net_SendKansenAndDispatch_Thunk, sp + REC);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_Net_SendViaDispatchViaThunk2_Thunk(value) (original: 0x8030DCB0, 15 ins): kind-0xBF record with the word
 * +4 = value, sent with SendViaDispatchViaThunk2.  Sends a network packet. */
void port_Net_SendViaDispatchViaThunk2_Thunk(CPUState* ctx) {
    enum { FRAME = 0x20, REC = 8 };
    const u32 value = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    guest_call(ctx, K_Record_InitKindBF, sp + REC);
    g_w32(ctx, sp + REC + 4, value);
    ctx->gpr[3] = guest_call(ctx, K_Net_SendViaDispatchViaThunk2, sp + REC);
    port_frame_leave(ctx, FRAME);
}
