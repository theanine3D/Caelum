/* nkmisc1.c - network: connection setup, link/stack bring-up, settings, V2 crypt helpers (draft, 24 ports).
 * See port.h for the rules of a port. Functions marked [SDK] reach the AVE_ socket / modem SDK only through guest_call. */

#include "port.h"

/* ---- callees ---- */
static const u32 K_Memset              = SDK_memset;
static const u32 K_AVE_SetRecvCallback = SDK_AVE_SetRecvCallback;
static const u32 K_AVE_GetStatus       = SDK_AVE_GetStatus;
static const u32 K_AVE_Init            = SDK_AVE_Init;
static const u32 K_ByteSwap32InPlace   = PSO3_ByteSwap32InPlace;
static const u32 K_V2Crypt_Next        = PSO3_V2Crypt_Next_8002A73C;
static const u32 K_V2Crypt_Init        = PSO3_V2Crypt_Init;
static const u32 K_SysState_Get5404Th  = PSO3_SysState_Get5404_Thunk;
static const u32 K_Net_Snd05_Disconnect = PSO3_Net_Snd05_Disconnect;
static const u32 K_TShopWindowBase_Set20 = PSO3_TShopWindowBase_Set_20;
static const u32 K_SysHeap_Alloc       = PSO3_SysHeap_Alloc_8038CF94;
static const u32 K_Net_LoadSettingsFromCard = PSO3_Net_LoadSettingsFromCard;
static const u32 K_IsLinkStateUsable   = PSO3_Net_IsLinkStateUsable;
static const u32 K_Global_Set5810      = PSO3_Global_Set5810;
static const u32 K_Net_BringUpBroadband = PSO3_Net_BringUpBroadband;
static const u32 K_Net_BuildModemInitWithCopy = PSO3_Net_BuildModemInitWithCopy;
static const u32 K_Net_IsLinkStateUsable_ThunkB = PSO3_Net_IsLinkStateUsable_ThunkB;
static const u32 K_Net_IsLinkStateUsable_ThunkA = PSO3_Net_IsLinkStateUsable_ThunkA;
static const u32 K_Global_Get5138      = PSO3_Global_Get5138;
static const u32 K_PadState_ResetAll   = PSO3_PadState_ResetAll;
static const u32 K_GetCalendarTime     = PSO3_GetCalendarTime;
static const u32 K_Time_ToSecondsSince2000 = PSO3_Time_ToSecondsSince2000;
static const u32 K_Heap_Alloc          = PSO3_Heap_Alloc_80134514;
static const u32 K_Object_CreateWithTime = PSO3_Object_CreateWithTime;
static const u32 K_Text_GetStringViaThunk4 = PSO3_Text_GetStringViaThunk4;
static const u32 K_TAdDialingMessageWindow_Create = PSO3_TAdDialingMessageWindow_Create;
static const u32 K_Global_Return0D     = PSO3_Global_Return0D;
static const u32 K_Video_IsModeFlag    = PSO3_Video_IsModeFlag_8000E8D8;
static const u32 K_Global_GetAddr468b9c = PSO3_Global_GetAddr468b9c;
static const u32 K_ParseU32Hex_Thunk   = PSO3_TAdEnterSerialAccessGC_ParseU32Hex_Thunk;
static const u32 K_Net_ConnectWithCredentials = PSO3_Net_ConnectWithCredentials;
static const u32 K_UIObject_MarkForDelete = PSO3_UIObject_MarkForDelete_80017B74;
static const u32 K_TLobby_ResetToState0D = PSO3_TLobby_ResetToState0D;

/* the receive-callback connection table: connection object per socket index */
static const u32 K_ConnTable = G_CONN_TABLE;

/* connection object fields */
enum {
    SOCK_HANDLE   = 0x28,     /* s16 socket handle, -1 = none */
    TCPSOCK_FLAGS = 0x2A,     /* u8 flag bits (bit0 = receive error) */
    SOCK_FLAG_2B  = 0x2B,     /* u8 receive pending */
    SOCK_FIELD_2C   = 0x2C,     /* s16 bytes received */
    SOCK_FIELD_2E   = 0x2E,     /* s16 */
    TCPSOCK_RECV_DATA   = 0x74,     /* receive buffer, CONN_RX_SIZE bytes */
    CONN_RX_SIZE  = 0x2800,
    SOCK_WORD_2880  = 0x2880,   /* u32 guest function called as func(conn) when data arrives */
    LNK_SENDQ_FREE = 0x2874, LNK_SENDQ_LIMIT = 0x2878, CONN_STATUS_C = 0x287C   /* AVE_GetStatus outputs */
};

/* r13-relative globals of the network stack */
enum {
    SD_NET_FLAGS    = -0x57E8,   /* u32 stack flags: 1 modem ok, 2 connecting, 4 pppoe cfg, 8 started, 0x10 dhcp cfg */
    NET_CONN_ARG = -0x57E4,   /* u32 argument given to the connect request */
    NET_BROADBAND = -0x57DC,  /* u32 non-zero = broadband adapter, 0 = modem */
    SD_NET_CLEAR_D0 = -0x57D0,   /* u32 stack running flag */
    NET_OBJECT = -0x59B0, /* u32 lobby link object (0 = none) */
    NET_SHOP_WINDOW = -0x51B0 /* u32 open shop window (0 = none) */
};

/* names shared with the other network files (same values) */
enum {
    LG_596C = -0x596C, LG_5990 = -0x5990, LG_5994 = -0x5994,
    NET_CARD_INITIALISED = -0x5812, NET_CARD_WORKAREA = -0x5818,
    SD_NET_HANDLE = -0x7CC0, SD_NET_IP = -0x5808, SD_NET_DNS1 = -0x5804, SD_NET_DNS2 = -0x5800,
    SD_NET_GATEWAY = -0x57FC, SD_DNS_ACTIVE = -0x57D4,
    SETTINGS_CARD_LOGIN = 0xD40,     /* card login record inside the settings block at G_ISP_NAME_BUF */
    LOGIN_TEXT_1C = 0x1C
};

/* SD_NET_FLAGS bits */
enum { NETF_CONNECTING = 2, NETF_STARTED = 8, NETF_DHCP = 0x10 };

/* stack slot shared by the small SDK wrappers: the SDK's output value */
enum { STK_OUT = 8 };

/* connect-request object fields (PSO3_Net_SubmitConnectRecord) */
enum {
    REQ_REQUEST     = 0x04,   /* u32 request object created by the factory */
    REQ_STATE       = 0x48,   /* u32 request state (0x11 = connect) */
    REQ_RECORD      = 0x28,   /* connect record (0x20 bytes) */
    REQ_PENDING     = 0x9C,   /* u32 pending request id (0 = none) */
    REQ_PENDING_COPY = 0xA0,  /* u32 copy of the pending id */
    REQ_DATA        = 0xA4    /* data handed to the request's vtable[6] */
};

/* ================================================================================================
 * 0x80026860 PSO3_Net_StartReceive (25 instr) [SDK]
 * Arm the socket receive callback: clears the receive buffer, marks a receive as pending and
 * registers PSO3_Net_OnReceive with the buffer. Does nothing when the connection has no socket.
 * r3 = connection object.
 * ============================================================================================== */
void port_Net_StartReceive(CPUState* ctx) {
    const u32 conn = ctx->gpr[3];
    if (g_s16(ctx, conn + SOCK_HANDLE) != -1) {
        guest_call(ctx, K_Memset, conn + TCPSOCK_RECV_DATA, 0, CONN_RX_SIZE);
        g_w8(ctx, conn + SOCK_FLAG_2B, 1);
        ctx->gpr[3] = guest_call(ctx, K_AVE_SetRecvCallback, (u32)g_s16(ctx, conn + SOCK_HANDLE), PSO3_Net_OnReceive,
                                 CONN_RX_SIZE, conn + TCPSOCK_RECV_DATA);
    }
}

/* ================================================================================================
 * 0x800268C4 PSO3_Net_OnReceive (30 instr)
 * The socket receive callback. r3 = bytes received (<= 0 = error), r4 = socket index into the
 * connection table. Stores the length, clears the busy flag and calls the connection's handler.
 * ============================================================================================== */
void port_Net_OnReceive(CPUState* ctx) {
    const s32 len = (s16)ctx->gpr[3];
    const s32 idx = (s16)ctx->gpr[4];
    const u32 conn = g_u32(ctx, K_ConnTable + ((u32)idx << 2));
    if (conn == 0) return;
    if (len > 0) {
        g_w8(ctx, conn + SOCK_FLAG_2B, 0);
        g_w16(ctx, conn + SOCK_FIELD_2C, ctx->gpr[3]);
        g_w16(ctx, conn + SOCK_FIELD_2E, 0);
        const u32 fn = g_u32(ctx, conn + SOCK_WORD_2880);
        if (fn != 0) guest_call(ctx, fn, conn);
    } else {
        g_w8(ctx, conn + TCPSOCK_FLAGS, g_u8(ctx, conn + TCPSOCK_FLAGS) | 1);
    }
}

/* ================================================================================================
 * 0x80026CE4 PSO3_Net_PollState (19 instr) [SDK]
 * Reads the socket status into the connection (+0x2874/+0x2878/+0x287C). r3 = connection.
 * Returns the (s16) status result, 0 when there is no socket.
 * ============================================================================================== */
void port_Net_PollState(CPUState* ctx) {
    const u32 conn = ctx->gpr[3];
    const s32 sock = g_s16(ctx, conn + SOCK_HANDLE);
    if (sock == -1) { ctx->gpr[3] = 0; return; }
    const u32 r = guest_call(ctx, K_AVE_GetStatus, (u32)sock, conn + LNK_SENDQ_FREE, 0, conn + LNK_SENDQ_LIMIT,
                             conn + CONN_STATUS_C);
    ctx->gpr[3] = (u32)(s32)(s16)r;
}

/* ================================================================================================
 * 0x8002A658 PSO3_V2Crypt_NextAndByteSwap (31 instr)
 * Decrypt/encrypt a buffer with the V2 stream cipher: for each 32-bit word, byte-swap it, xor it with
 * the next keystream word, byte-swap back. r3 = cipher state, r4 = buffer, r5 = byte count
 * (rounded up to whole words).
 * ============================================================================================== */
void port_V2Crypt_NextAndByteSwap(CPUState* ctx) {
    const u32 crypt = ctx->gpr[3], buf = ctx->gpr[4];
    const s32 t = (s32)(ctx->gpr[5] + 3);
    const s32 count = (t >> 2) + ((t < 0 && (t & 3) != 0) ? 1 : 0);   /* srawi + addze */
    u32 off = 0;
    for (s32 i = 0; i < count; i++, off += 4) {
        const u32 p = buf + off;
        guest_call(ctx, K_ByteSwap32InPlace, p);
        const u32 key = guest_call(ctx, K_V2Crypt_Next, crypt);
        g_w32(ctx, p, g_u32(ctx, p) ^ key);
        guest_call(ctx, K_ByteSwap32InPlace, p);
    }
}

/* ================================================================================================
 * 0x8002A87C PSO3_V2Crypt_Init_Thunk (12 instr)
 * Runs PSO3_V2Crypt_Init(state) and returns the state pointer. r3 = cipher state.
 * ============================================================================================== */
void port_V2Crypt_Init_Thunk(CPUState* ctx) {
    const u32 st = ctx->gpr[3];
    guest_call(ctx, K_V2Crypt_Init, st);
    ctx->gpr[3] = st;
}

/* ================================================================================================
 * 0x80091E40 PSO3_Net_CopyBlock11c (32 instr)
 * Copies a 0x11C-byte settings record: r3 = destination, r4 = source (word copies of 0..0x103, then
 * nine halfwords 0x104..0x113, then words 0x114 and 0x118), in the original's order.
 * ============================================================================================== */
void port_Net_CopyBlock11c(CPUState* ctx) {
    const u32 d = ctx->gpr[3], s = ctx->gpr[4];
    g_w32(ctx, d, g_u32(ctx, s));
    for (u32 k = 0; k < 32; k++) {                       /* words at 8k+4 and 8k+8 */
        const u32 a = g_u32(ctx, s + 8 * k + 4);
        const u32 b = g_u32(ctx, s + 8 * k + 8);
        g_w32(ctx, d + 8 * k + 4, a);
        g_w32(ctx, d + 8 * k + 8, b);
    }
    for (u32 o = 0x104; o <= 0x112; o += 2) g_w16(ctx, d + o, g_u16(ctx, s + o));
    g_w32(ctx, d + 0x114, g_u32(ctx, s + 0x114));
    g_w32(ctx, d + 0x118, g_u32(ctx, s + 0x118));
}

/* ================================================================================================
 * 0x80091F44 PSO3_Net_IsConnectionConfigured (24 instr)
 * By system state (callee result): 0 -> the r13-0x57DC value, 2 -> 1, anything else -> 0.
 * ============================================================================================== */
void port_Net_IsConnectionConfigured(CPUState* ctx) {
    const s32 st = (s32)guest_call(ctx, K_SysState_Get5404Th);
    u32 r;
    if (st == 1) r = 0;
    else if (st < 1) r = (st >= 0) ? g_u32(ctx, SMALL_DATA(NET_BROADBAND)) : 0;
    else r = (st >= 3) ? 0 : 1;
    ctx->gpr[3] = r;
}

/* ================================================================================================
 * 0x80091FF0 PSO3_Net_DisconnectIfConnected (13 instr)
 * If the lobby link object (r13-0x59B0) exists, sends the disconnect packet (05) through it.
 * HOST EFFECT: network packet.
 * ============================================================================================== */
void port_Net_DisconnectIfConnected(CPUState* ctx) {
    const u32 link = g_u32(ctx, SMALL_DATA(NET_OBJECT));
    if (link != 0) ctx->gpr[3] = guest_call(ctx, K_Net_Snd05_Disconnect, link);
    else ctx->gpr[3] = link;
}

/* ================================================================================================
 * 0x80095D88 PSO3_Net_NotifyRecordReceived (13 instr)
 * Forwards a received record (r3) to the shop window (r13-0x51B0) if one is open:
 * TShopWindowBase_Set_20(window, record).
 * ============================================================================================== */
void port_Net_NotifyRecordReceived(CPUState* ctx) {
    const u32 rec = ctx->gpr[3];
    const u32 win = g_u32(ctx, SMALL_DATA(NET_SHOP_WINDOW));
    if (win != 0) ctx->gpr[3] = guest_call(ctx, K_TShopWindowBase_Set20, win, rec);
    else ctx->gpr[3] = rec;
}

/* ================================================================================================
 * 0x80098984 PSO3_Net_StartConnectFlow (163 instr)
 * The "dialing" flow of the online menu. If no connection is in progress (r13-0x596C == 0): resets the
 * pad state, stamps the current time, creates the dialing message window, then connects with the
 * credentials record picked by the network mode (PSO3_Global_Return0D: 0/1 -> record 0, 2 -> record 1,
 * else record 2; the second half of each record is used when the video mode flag is set). Then
 * deletes the window and sends the lobby to state 8 (9 for result 2, nothing for result 0).
 * r3 = argument for the time object. HOST EFFECTS: network connect, creates/deletes UI objects.
 * ============================================================================================== */
void port_Net_StartConnectFlow(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    const u32 table = 0x804469C0u;                      /* credentials records, 0x10 bytes each */
    if (g_u32(ctx, SMALL_DATA(LG_596C)) != 0) return;
    const u32 sp = port_frame_enter(ctx, 0x30);

    guest_call(ctx, K_PadState_ResetAll);
    guest_call(ctx, K_GetCalendarTime, sp + 8);
    guest_call(ctx, K_Time_ToSecondsSince2000, sp + 8, SMALL_DATA(LG_5990));
    const u32 obj = guest_call(ctx, K_Heap_Alloc, 0x2C);
    if (obj != 0) guest_call(ctx, K_Object_CreateWithTime, obj, arg);
    g_w32(ctx, SMALL_DATA(LG_5994), 1);
    const u32 str = guest_call(ctx, K_Text_GetStringViaThunk4, 7);
    const u32 dlg = guest_call(ctx, K_TAdDialingMessageWindow_Create, str, 1);

    const s32 mode = (s8)guest_call(ctx, K_Global_Return0D);
    u32 rec;
    if (mode == 2) rec = table + 0x10;
    else if (mode >= 0 && mode < 2) rec = table;
    else rec = table + 0x20;

    const u32 video = guest_call(ctx, K_Video_IsModeFlag);
    const u32 wordA = rec + (video == 0 ? 0 : 8);
    const u32 wordB = wordA + 4;
    const u32 addr = guest_call(ctx, K_Global_GetAddr468b9c);
    const u32 hex = guest_call(ctx, K_ParseU32Hex_Thunk);
    const u32 w8 = g_u32(ctx, wordA);
    const u32 w9 = g_u32(ctx, wordB) & 0xFFFFu;
    const u32 placeholder = GUEST_R2 - 0x6E70u;
    const s32 res = (s32)guest_call(ctx, K_Net_ConnectWithCredentials, g_u32(ctx, SMALL_DATA(NET_OBJECT)), placeholder,
                                    placeholder, hex, addr, w8, w9);

    if (dlg != 0) guest_call(ctx, K_UIObject_MarkForDelete, dlg);
    if (res == 1) guest_call(ctx, K_TLobby_ResetToState0D, 8);
    else if (res == 2) guest_call(ctx, K_TLobby_ResetToState0D, 9);
    else if (res < 0 || res >= 3) guest_call(ctx, K_TLobby_ResetToState0D, 8);
    port_frame_leave(ctx, 0x30);
}

/* ConnectRecord fields (named in readability round 3). */
enum {
    CONNREC_SIZE = 0x1C,   /* s32 size returned by the record-size call; checked against a limit */
    CONNREC_PENDING_ID = 0x18,   /* u32 copy of the pending request id (REQ_PENDING_COPY) */
};

/* ================================================================================================
 * 0x800A1578 PSO3_Net_SubmitConnectRecord (63 instr)
 * Builds a connect request inside object r3 (+0x28 record) from the saved settings (r13-0x5840..0x5834),
 * asks the first factory (r13-0x4CC8) for a size, and when it fits (<= r13-0x5858) creates the request
 * object through the second factory (r13-0x4CC4), stores it at +4, hands it the data at +0xA4 through
 * its vtable[6] and finally calls vtable[11] with PSO3_Global_Get5138(). r4 = flag (passed through).
 * Does nothing when the object has no pending request (+0x9C == 0). HOST EFFECT: calls through
 * guest function pointers (may send packets).
 * ============================================================================================== */
void port_Net_SubmitConnectRecord(CPUState* ctx) {
    const u32 obj = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 pending = g_u32(ctx, obj + REQ_PENDING);
    if (pending == 0) return;
    const u32 rec = obj + REQ_RECORD;
    g_w32(ctx, obj + REQ_PENDING_COPY, pending);
    g_w32(ctx, obj + REQ_STATE, 0x11);
    g_w32(ctx, rec, 1);
    g_w32(ctx, rec + 4,    g_u32(ctx, G_NET_CONNECT_SETTING_0));
    g_w32(ctx, rec + 8,    g_u32(ctx, G_NET_CONNECT_SETTING_1));
    g_w32(ctx, rec + 0xC,  g_u32(ctx, G_NET_CONNECT_SETTING_2));
    g_w32(ctx, rec + 0x10, g_u32(ctx, G_NET_CONNECT_SETTING_3));
    const u32 size = guest_call(ctx, g_u32(ctx, G_NET_CONNECT_SIZE_FN), rec, flag);
    g_w32(ctx, rec + CONNREC_SIZE, size);
    if ((s32)g_u32(ctx, rec + CONNREC_SIZE) > (s32)g_u32(ctx, G_MOVIE_BUF_SIZE_8057C6C8)) return;
    const u32 p0 = g_u32(ctx, obj + REQ_PENDING_COPY);
    g_w32(ctx, rec + CONNREC_PENDING_ID, p0);
    g_w32(ctx, rec + 0x14, 1);
    const u32 req = guest_call(ctx, g_u32(ctx, G_NET_REQUEST_FACTORY_FN), rec, p0);
    g_w32(ctx, obj + REQ_REQUEST, req);
    guest_call(ctx, g_u32(ctx, g_u32(ctx, req) + 0x18), req, obj + REQ_DATA, g_u32(ctx, req));
    const u32 g = guest_call(ctx, K_Global_Get5138);
    guest_call(ctx, g_u32(ctx, g_u32(ctx, req) + 0x2C), req, g, g_u32(ctx, req));
}

/* ================================================================================================
 * 0x800A3724 PSO3_Net_IsLinkStateUsable (35 instr) [SDK]
 * Reads the link state (SDK 0x803E0B58) and says whether it is usable for mode r3:
 * state 2 -> usable only for mode 1; states 4,5 -> usable unless mode 1; others -> 0.
 * ============================================================================================== */
void port_Net_IsLinkStateUsable(CPUState* ctx) {
    const s32 mode = (s32)ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    guest_call(ctx, 0x803E0B58u, sp + STK_OUT);
    const s32 st = g_s32(ctx, sp + STK_OUT);
    u32 r = 0;
    if (st == 2) r = (mode == 1);
    else if (st == 4 || st == 5) r = (mode != 1);
    ctx->gpr[3] = r;
    port_frame_leave(ctx, 0x20);
}

/* ================================================================================================
 * 0x800A37BC PSO3_Net_CheckZero (17 instr) [SDK]
 * 1 when SDK call 0x803A4B30 succeeds (returns 0) and its output byte is 0, else 0.
 * ============================================================================================== */
void port_Net_CheckZero(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 r = guest_call(ctx, 0x803A4B30u, sp + STK_OUT);
    ctx->gpr[3] = (r == 0 && g_u8(ctx, sp + STK_OUT) == 0) ? 1 : 0;
    port_frame_leave(ctx, 0x10);
}

/* ================================================================================================
 * 0x800A3854 PSO3_Net_CheckByteValue (23 instr) [SDK]
 * SDK call 0x803A502C; returns 1 only when it succeeded (0) and its output byte is 0.
 * (the original's non-zero-byte branch computes a mask that always ends in 0)
 * ============================================================================================== */
void port_Net_CheckByteValue(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 r = guest_call(ctx, 0x803A502Cu, sp + STK_OUT);
    if (r != 0) ctx->gpr[3] = 0;
    else ctx->gpr[3] = (g_u8(ctx, sp + STK_OUT) == 0) ? 1 : 0;
    port_frame_leave(ctx, 0x10);
}

/* ================================================================================================
 * 0x800A3AC8 PSO3_Net_CheckHandshake (13 instr) [SDK]
 * 1 when the link state read by SDK 0x803E0B58 equals 1, else 0.
 * ============================================================================================== */
void port_Net_CheckHandshake(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, 0x803E0B58u, sp + STK_OUT);
    ctx->gpr[3] = (g_u32(ctx, sp + STK_OUT) == 1) ? 1 : 0;
    port_frame_leave(ctx, 0x10);
}

/* ================================================================================================
 * 0x800A3B5C PSO3_Net_LoadSettingsFromCardWithHeap (16 instr) [SDK]
 * Clears the settings globals (r13-0x5810/-0x5812/-0x5818), allocates a work buffer sized by SDK
 * 0x803A4498(0) from the system heap, stores it at r13-0x5818 and runs PSO3_Net_LoadSettingsFromCard.
 * Returns that function's result. HOST EFFECT: memory card access in the callee.
 * ============================================================================================== */
void port_Net_LoadSettingsFromCardWithHeap(CPUState* ctx) {
    g_w32(ctx, SMALL_DATA(-0x5810), 0);
    g_w16(ctx, SMALL_DATA(NET_CARD_INITIALISED), 0);
    g_w32(ctx, SMALL_DATA(NET_CARD_WORKAREA), 0);
    const u32 size = guest_call(ctx, 0x803A4498u, 0);
    const u32 buf = guest_call(ctx, K_SysHeap_Alloc, size);
    g_w32(ctx, SMALL_DATA(NET_CARD_WORKAREA), buf);
    ctx->gpr[3] = guest_call(ctx, K_Net_LoadSettingsFromCard, buf);
}

/* ================================================================================================
 * 0x800A3C10 PSO3_Net_ShutdownIfFlag (17 instr) [SDK]
 * When the "connecting" flag (2) of the stack flags is set: SDK 0x803D21E8(0, 0, connect arg) and clears it.
 * ============================================================================================== */
void port_Net_ShutdownIfFlag(CPUState* ctx) {
    if ((g_u32(ctx, SMALL_DATA(SD_NET_FLAGS)) & NETF_CONNECTING) == 0) return;
    ctx->gpr[3] = guest_call(ctx, 0x803D21E8u, 0, 0, g_u32(ctx, SMALL_DATA(NET_CONN_ARG)));
    g_w32(ctx, SMALL_DATA(SD_NET_FLAGS), g_u32(ctx, SMALL_DATA(SD_NET_FLAGS)) & ~(u32)NETF_CONNECTING);
}

/* ================================================================================================
 * 0x800A3C54 PSO3_Net_StartConnect (15 instr) [SDK]
 * Remembers the connect argument r3 (r13-0x57E4), sets the "connecting" flag and starts the SDK
 * connection: SDK 0x803D2268(0, 0, arg).
 * ============================================================================================== */
void port_Net_StartConnect(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    const u32 flags = g_u32(ctx, SMALL_DATA(SD_NET_FLAGS));
    g_w32(ctx, SMALL_DATA(NET_CONN_ARG), arg);
    g_w32(ctx, SMALL_DATA(SD_NET_FLAGS), flags | NETF_CONNECTING);
    ctx->gpr[3] = guest_call(ctx, 0x803D2268u, 0, 0, arg);
}

/* ================================================================================================
 * 0x800A3F3C PSO3_Net_ConfigDhcp (77 instr) [SDK]
 * Configures the IP stack over DHCP for the adapter (r13-0x7CC0): returns 0 on success or 0xC on the
 * first SDK failure. r3 = argument handed to the SDK. Sets flag 0x10 and r13-0x57D0 = 1, writes the
 * lease results to r13-0x5808.. and calls PSO3_Global_Set5810(address). HOST EFFECT: network stack config.
 * ============================================================================================== */
void port_Net_ConfigDhcp(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    const u32 tbl = G_ISP_NAME_BUF;
    const u32 sp = port_frame_enter(ctx, 0x20);
    u32 res = 0;
    do {
        s32 r = (s16)guest_call(ctx, 0x803D5880u, (u32)(s32)(s16)g_u32(ctx, SMALL_DATA(SD_NET_HANDLE)));
        if (r != 0) { res = 0xC; break; }
        const u32 name = tbl + SETTINGS_CARD_LOGIN + LOGIN_TEXT_1C;
        const u32 first = g_u8(ctx, name);
        g_w32(ctx, SMALL_DATA(SD_NET_CLEAR_D0), 1);
        g_w32(ctx, SMALL_DATA(SD_NET_FLAGS), g_u32(ctx, SMALL_DATA(SD_NET_FLAGS)) | NETF_DHCP);
        if ((s8)first != 0) {
            r = (s16)guest_call(ctx, 0x803D4FA8u, name);
            if (r < 0) { res = 0xC; break; }
        }
        g_w32(ctx, SMALL_DATA(SD_NET_IP), 0);
        g_w32(ctx, SMALL_DATA(-0x57F8), 0);
        r = (s16)guest_call(ctx, 0x803D577Cu, (u32)(s32)(s16)g_u32(ctx, SMALL_DATA(SD_NET_HANDLE)), 0, 0, tbl + 0x11C,
                            SMALL_DATA(SD_NET_IP), arg, sp + 8, 0x1E);
        if (r != 0) { res = 0xC; break; }
        r = (s16)guest_call(ctx, 0x803D52E8u, tbl + 0x11C, SMALL_DATA(SD_NET_GATEWAY));
        if (r != 0) { res = 0xC; break; }
        r = (s16)guest_call(ctx, 0x803D5198u, SMALL_DATA(-0x57F4), G_NET_DHCP_QUERY8_OUT, G_NET_DHCP_QUERY9_OUT);
        if (r != 0) { res = 0xC; break; }
        guest_call(ctx, K_Global_Set5810, g_u32(ctx, SMALL_DATA(-0x57F4)));
        r = (s16)guest_call(ctx, 0x803D535Cu, tbl + 0x11C, tbl + 0x6DC, SMALL_DATA(SD_NET_DNS1), SMALL_DATA(SD_NET_DNS2));
        res = (r != 0) ? 0xC : 0;
    } while (0);
    ctx->gpr[3] = res;
    port_frame_leave(ctx, 0x20);
}

/* ================================================================================================
 * 0x800A40B8 PSO3_Net_ProcessStack (13 instr) [SDK]
 * Runs one step of the network stack (SDK 0x803D5028) when it is started (r13-0x57D0 != 0), else 0.
 * ============================================================================================== */
void port_Net_ProcessStack(CPUState* ctx) {
    if ((s32)g_u32(ctx, SMALL_DATA(SD_NET_CLEAR_D0)) != 0) ctx->gpr[3] = guest_call(ctx, 0x803D5028u);
    else ctx->gpr[3] = 0;
}

/* ================================================================================================
 * 0x800A40EC PSO3_Net_IsLinkStateUsable_ThunkB (9 instr)  - IsLinkStateUsable(1)
 * ============================================================================================== */
void port_Net_IsLinkStateUsable_ThunkB(CPUState* ctx) { ctx->gpr[3] = guest_call(ctx, K_IsLinkStateUsable, 1); }

/* ================================================================================================
 * 0x800A4110 PSO3_Net_IsLinkStateUsable_ThunkA (9 instr)  - IsLinkStateUsable(4)
 * ============================================================================================== */
void port_Net_IsLinkStateUsable_ThunkA(CPUState* ctx) { ctx->gpr[3] = guest_call(ctx, K_IsLinkStateUsable, 4); }

/* ================================================================================================
 * 0x800A4134 PSO3_Net_IsLinkUp (55 instr) [SDK]
 * Polled every frame: is the network link still up? Modem (r13-0x57DC == 0): down when the SDK status
 * (0x803AAE54) is an error or its state field (+4, s16) is 5..8; every 900th tick (r13-0x5BB4) it also
 * checks ThunkB. Broadband: every 900th tick checks ThunkA, then, if flag 1 is set, SDK 0x803D76A0.
 * Returns 1 = up, 0 = down.
 * ============================================================================================== */
void port_Net_IsLinkUp(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x40);
    u32 up = 1;
    if (g_u32(ctx, SMALL_DATA(NET_BROADBAND)) == 0) {
        const s32 st = (s16)guest_call(ctx, 0x803AAE54u, sp + 8);
        if (st < 0) up = 0;
        else {
            const s32 state = g_s16(ctx, sp + 0xC);
            if (state >= 5 && state < 9) up = 0;
            else if (g_s32(ctx, G_GAME_FIGURE_TICK) % 900 == 0 && (s16)guest_call(ctx, K_Net_IsLinkStateUsable_ThunkB) == 0) up = 0;
        }
    } else {
        if (g_s32(ctx, G_GAME_FIGURE_TICK) % 900 == 0 && (s16)guest_call(ctx, K_Net_IsLinkStateUsable_ThunkA) == 0) up = 0;
        else if ((g_u32(ctx, SMALL_DATA(SD_NET_FLAGS)) & 1) != 0 && (s16)guest_call(ctx, 0x803D76A0u) == 0) up = 0;
    }
    ctx->gpr[3] = up;
    port_frame_leave(ctx, 0x40);
}

/* ================================================================================================
 * 0x800A4278 PSO3_Net_StackStartup (44 instr) [SDK]
 * Starts the SDK network stack: sets the SDK heap sizing (a 0x7C00/0x3000 config built in a local
 * record), allocates the stack heap from the system heap (r13-0x57E0), AVE_Init, sets the "started"
 * flag (8), clears r13-0x57D0/-0x57D4 and brings up broadband (r13-0x57DC != 0) or the modem.
 * HOST EFFECT: network stack init.
 * ============================================================================================== */
void port_Net_StackStartup(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x30);
    guest_call(ctx, 0x803A9988u, 0x10);
    const u32 size = guest_call(ctx, 0x803A81F4u, sp + 8);
    g_w16(ctx, sp + 0xE, 1);
    g_w32(ctx, sp + 0x10, 0x7C00);
    g_w32(ctx, sp + 0x14, 0x3000);
    guest_call(ctx, 0x803A8110u, sp + 8);
    const u32 heap = guest_call(ctx, K_SysHeap_Alloc, size);
    g_w32(ctx, G_NET_STACK_HEAP, heap);
    if (heap != 0) guest_call(ctx, 0x803A7FFCu, heap, size);
    guest_call(ctx, K_AVE_Init);
    const u32 flags = g_u32(ctx, SMALL_DATA(SD_NET_FLAGS)) | NETF_STARTED;
    g_w32(ctx, SMALL_DATA(SD_NET_CLEAR_D0), 0);
    const u32 bb = g_u32(ctx, SMALL_DATA(NET_BROADBAND));
    g_w32(ctx, SMALL_DATA(SD_NET_FLAGS), flags);
    g_w32(ctx, SMALL_DATA(SD_DNS_ACTIVE), 0);
    if (bb != 0) guest_call(ctx, K_Net_BringUpBroadband);
    else {
        const u32 dev = guest_call(ctx, 0x803AACE8u);
        guest_call(ctx, K_Net_BuildModemInitWithCopy, (u32)(s32)(s16)dev);
    }
    port_frame_leave(ctx, 0x30);
}
