/* nknet.c - the client's network stack bring-up: connect, DNS, modem / PPPoE / broadband setup,
 * socket helpers and the packet send buffer.  See port.h for the rules of a port and PORT_BRIEF.md for
 * the house style.
 *
 * The picture, for modders:
 *   Net_BringUpBroadband   broadband path (DHCP / PPPoE / static IP): starts the AVE-TCP stack, picks the
 *                          address source, opens the interface, then Net_StartConnect + Net_ConfigureDns.
 *   Net_BuildModemInit     modem path: builds the AT init string (default "AT+MS=V34", or the one saved on
 *                          the memory card), starts PPP, waits for the link and then does the same
 *                          StartConnect + ConfigureDns.  BuildModemInitWithCopy tries every saved ISP record
 *                          until one works and remembers its name.
 *   Net_ConfigPppoe        PPPoE login for the broadband path.
 *   Net_ConfigureDns       registers the primary / secondary DNS servers.
 *   Net_ResolveHost        host name (DNS) or dotted-decimal string -> IPv4 address in the link object.
 *   Net_Connect            opens the TCP socket of a link object (bind + connect) and pumps frames until
 *                          the connection is up.
 *   Net_ConnectWithCredentials  resolve + store the four credential strings + call the link's vtable.
 *   Net_AppendToRecvBuf / Net_FlushSendBuf   the 0x5B4-byte coalescing buffer at link+0x28BC.
 *
 * The AVE_* functions and the unnamed 0x803Axxxx..0x803Dxxxx addresses are the AVE-TCP network SDK; they
 * are called, not ported.  The tiny helpers that await a link or the disc cover pump frames the same way:
 * ObjList PreUpdate/UpdateLocked/Draw/Present + Ui_DrawRotScaledSprite + Frame_End (see pump_frame).
 *
 * Small-data globals used here (r13 = 0x80581F20):
 *   -0x57E8 net flags      0x01 stack up, 0x02 connect pending, 0x04 PPP/modem lib up, 0x10 broadband (DHCP)
 *                          lib up, 0x20 / 0x40 / 0x80 ethernet-stack init steps
 *   -0x7CC0 link handle    s32, -1 = no link/socket open
 *   -0x5808 / -0x5804 / -0x5800 / -0x57FC  local IP, primary DNS, secondary DNS, gateway (from the link)
 *   -0x57D4 DNS registered flag, -0x57D0 and -0x5810 cleared on start-up, -0x57D8 ISP record index
 *
 * HOST HOOKS: Net_StackShutdown (0x800A4348) and its thunk (0x800A4328) are intercepted by the PC host
 * (runtime/host.c -> net_host_call); on the PC build the ports below are therefore not reached for those two
 * addresses.  They are ported anyway so that the original behaviour is documented and testable. */

#include "port.h"

#include "layout.h"

/* small-data variables */
enum {
    SD_NET_FLAGS    = -0x57e8,
    SD_NET_HANDLE   = -0x7cc0,
    SD_NET_IP       = -0x5808,
    SD_NET_DNS1     = -0x5804,
    SD_NET_DNS2     = -0x5800,
    SD_NET_GATEWAY  = -0x57fc,
    SD_DNS_ACTIVE   = -0x57d4,
    SD_NET_CLEAR_D0 = -0x57d0,
    SD_ISP_INDEX    = -0x57d8,
    SD_LOCAL_PLAYER = -0x5bb8,
    SD_HOST_PLAYER  = -0x5bac,
    SD_TOBJECT_ROOT = -0x5538
};

/* bits of the net flags word */
enum {
    NETF_STACK_UP    = 0x01,
    NETF_CONNECTING  = 0x02,
    NETF_PPP_UP      = 0x04,
    NETF_DHCP_UP     = 0x10,
    NETF_ETH_STEP_A  = 0x20,
    NETF_ETH_STEP_B  = 0x40,
    NETF_ETH_STEP_C  = 0x80
};

/* fixed guest addresses */
static const u32 K_ObjLayer          = G_GAME_SPECIALCAM_OBJ;   /* the UI object layer pumped while we wait */
static const u32 K_PadObj            = G_PAD_STATE;   /* pad object handed to Pad_IsPressed */
static const u32 K_LinkTable         = G_CONN_TABLE;   /* socket handle -> link object table */
static const u32 K_NetCfg            = G_NET_CFG;   /* network config block (ISP records, 0x20 bytes each from +0x438) */
static const u32 K_NetCfgBase        = G_NET_CFG_BASE;   /* network config block, second view (PPPoE parameter template) */
static const u32 K_IspNameBuf        = G_ISP_NAME_BUF;   /* 0xFF-byte buffer: name of the ISP record that worked */
static const u32 K_IfaceDesc         = G_IFACE_DESC;   /* interface descriptor passed to the AVE open call */
static const u32 K_UdpTestRec        = G_UDP_TEST_REC;   /* two 8-byte records packed by the UDP test */
static const u32 K_Str_ModemInit     = G_STR_MODEM_INIT;   /* "AT+MS=V34" */
static const u32 K_Str_PriDns        = G_STR_PRI_DNS;   /* " pri_dns on ==> %d\n" */
static const u32 K_Str_SecDns        = G_STR_SEC_DNS;   /* " sec_dns on ==> %d\n" */
static const u32 K_Str_UdpTest1      = G_STR_UDP_TEST1;   /* "UDPTEST-1" */
static const u32 K_Str_UdpTest2      = G_STR_UDP_TEST2;   /* "UDPTEST-2" */
static const u32 K_DnsOverride1      = G_DNS_OVERRIDE1;   /* K_NetCfg + 0x558: user-set primary DNS (0 = use the link's) */
static const u32 K_DnsOverride2      = G_DNS_OVERRIDE2;   /* K_NetCfg + 0x55C: user-set secondary DNS */

/* fields of the AVE PPP parameter block (PPPoE: frame slot CFG; modem: PPP_CFG); names by offset where the meaning is unknown */
enum {
    PPPCFG_F00 = 0x00,
    PPPCFG_F02 = 0x02,
    PPPCFG_F04 = 0x04,
    PPPCFG_F08 = 0x08,
    PPPCFG_F0C = 0x0c,
    PPPCFG_ISP_RECORD = 0x10,
    PPPCFG_F14 = 0x14,
    PPPCFG_F18 = 0x18,
    PPPCFG_F1A = 0x1a,
    PPPCFG_F1C = 0x1c,
    PPPCFG_F1E = 0x1e,
    PPPCFG_F20 = 0x20,
    PPPCFG_F24 = 0x24,
    PPPCFG_STR_USED = 0x26,
    PPPCFG_F28 = 0x28,
    PPPCFG_F2A = 0x2a,
    PPPCFG_F2C = 0x2c,
    PPPCFG_STR_PTR = 0x30,
    PPPCFG_F34 = 0x34,
    PPPCFG_MRU = 0x36,
    PPPCFG_MAGIC = 0x38,
    PPPCFG_F3C = 0x3c,
    PPPCFG_F3E = 0x3e,
    PPPCFG_F40 = 0x40,
    PPPCFG_F44 = 0x44,
    PPPCFG_F48 = 0x48,
    PPPCFG_F4C = 0x4c,
    PPPCFG_F50 = 0x50,
    PPPCFG_F54 = 0x54,
    PPPCFG_F58 = 0x58
};

/* fields of the modem line parameter block (frame slot MODEM_CFG) */
enum {
    MODEMCFG_F00 = 0x00,
    MODEMCFG_F02 = 0x02,
    MODEMCFG_F04 = 0x04,
    MODEMCFG_F06 = 0x06,
    MODEMCFG_F08 = 0x08,
    MODEMCFG_F38 = 0x38,
    MODEMCFG_F3C = 0x3c,
    MODEMCFG_F40 = 0x40,
    MODEMCFG_F44 = 0x44,
    MODEMCFG_F48 = 0x48
};

/* network config block (K_NetCfg / K_NetCfgBase / K_IspNameBuf) and interface descriptor fields */
enum {
    NETCFG_F398 = 0x398, NETCFG_ISP_RECORDS = 0x438, NETCFG_F560 = 0x560,
    NETCFGB_PPPOE_A = 0x7c, NETCFGB_PPPOE_B = 0xfc, NETCFGB_BROADBAND_SEL = 0x120,
    ISPBUF_FE64 = 0xe64, ISPBUF_FE6C = 0xe6c, UDPREC_B_WORD = 0xc,
    IFACE_KIND = 0x0, IFACE_IP = 0x4, IFACE_GATEWAY = 0x8, IFACE_PAD = 0xc
};

/* ---- AVE-TCP SDK (called, not ported) ---- */
static const u32 K_AVE_SocketCreate  = SDK_AVE_SocketCreate;
static const u32 K_AVE_SetSockOpt    = SDK_AVE_SetSockOpt;
static const u32 K_AVE_Bind          = SDK_AVE_Bind;
static const u32 K_AVE_Connect       = SDK_AVE_Connect;
static const u32 K_AVE_Close         = SDK_AVE_Close;
static const u32 K_AVE_DnsQueryStart = SDK_AVE_DnsQueryStart;
static const u32 K_AVE_DnsQueryPoll  = SDK_AVE_DnsQueryPoll;
static const u32 K_AVE_DnsQueryRelease = SDK_AVE_DnsQueryRelease;
static const u32 K_OSReport          = SDK_OSReport;

/* ---- unnamed SDK helpers (arguments as the originals pass them) ---- */
static const u32 K_Sdk_PppEnd        = 0x803AAE74u;   /* (s16* state)   tear a PPP session down, state in/out */
static const u32 K_Sdk_PppStatus     = 0x803AAE54u;   /* (struct* out)  poll PPP status into out[] */
static const u32 K_Sdk_PppStart      = 0x803AACE8u;   /* ()             open the PPP device, returns handle or -1 */
static const u32 K_Sdk_PppSetup      = 0x803AAB34u;   /* (mode, arg)    */
static const u32 K_Sdk_PppDial       = 0x803AAF60u;   /* (cfg*)         start PPP with a parameter block */
static const u32 K_Sdk_PppCfgModem   = 0x803AADF0u;   /* (cfg*)         modem line parameters */
static const u32 K_Sdk_PppLibExit    = 0x803AAC70u;
static const u32 K_Sdk_EthExitA      = 0x803C5670u;
static const u32 K_Sdk_EthExitB      = 0x803B8BC0u;
static const u32 K_Sdk_EthExitC      = 0x803B76B0u;
static const u32 K_Sdk_DhcpExit      = 0x803D56F4u;
static const u32 K_Sdk_EthInitC      = 0x803B7710u;
static const u32 K_Sdk_EthInitB      = 0x803B8BE0u;
static const u32 K_Sdk_StackMode     = 0x803D76FCu;   /* (mode) */
static const u32 K_Sdk_EthInitA      = 0x803C56C0u;
static const u32 K_Sdk_AttachIface   = 0x803D39DCu;   /* (handle, iface desc*, flags) */
static const u32 K_Sdk_DnsInit       = 0x803BA944u;
static const u32 K_Sdk_DnsAddServer  = 0x803BB304u;   /* (struct{kind=4; ip}*) */
static const u32 K_Sdk_DnsShutdownA  = 0x803BB280u;
static const u32 K_Sdk_DnsShutdownB  = 0x803BA8A8u;
static const u32 K_Sdk_GetUserModemInit = 0x803A4ED8u; /* (buf, size) saved AT string from the card */

/* ---- game functions ---- */
static const u32 K_Table_GetNegatedIndex = PSO3_Table_GetNegatedIndex;
static const u32 K_Object_ProcessArg     = PSO3_Object_ProcessArg;
static const u32 K_Net_PollState         = PSO3_Net_PollState;
static const u32 K_Stub_Nop_FU           = PSO3_Stub_Nop_FU;
static const u32 K_Net_IsLinkUp          = PSO3_Net_IsLinkUp;
static const u32 K_Nj_ApplyViewport      = PSO3_Nj_ApplyViewport_8038B558;
static const u32 K_Pad_Update            = PSO3_Pad_Update_800C97E8;
static const u32 K_Disc_PollError        = PSO3_Disc_PollError_800C96DC;
static const u32 K_Pad_IsPressed         = PSO3_Pad_IsPressed;
static const u32 K_Pad_Thunk917c         = PSO3_Thunk_800c917c;
static const u32 K_ObjList_PreUpdate     = PSO3_ObjList_PreUpdate_Stub_80133498;
static const u32 K_ObjList_UpdateLocked  = PSO3_ObjLayer5070_UpdateLocked;
static const u32 K_ObjList_Draw          = PSO3_ObjList_Draw_80133834;
static const u32 K_ObjList_Present       = PSO3_ObjList_Present_80133440;
static const u32 K_Ui_DrawRotScaled_Thunk = PSO3_Ui_DrawRotScaledSprite_Thunk;
static const u32 K_Frame_End             = PSO3_Frame_End_800FC81C;
static const u32 K_Frame_BlockingVsync   = PSO3_Frame_BlockingVsyncTick_Thunk;
static const u32 K_ByteSwap32InPlace     = PSO3_ByteSwap32InPlace;
static const u32 K_Obj_SetU32LE1C        = PSO3_Obj_SetU32LE1C;
static const u32 K_Object_SetField20     = PSO3_Object_SetField20;
static const u32 K_Table_GetBits180      = PSO3_Table_GetBits180;
static const u32 K_ParseDecimal          = PSO3_ParseDecimal_80348A40;
static const u32 K_memset                = SDK_memset;
static const u32 K_strncpy               = SDK_strncpy;
static const u32 K_strcpy                = SDK_strcpy;
static const u32 K_strlen                = SDK_strlen;
static const u32 K_strlen_Veneer         = SDK_strlen_Veneer;
static const u32 K_Net_CheckByteValue    = PSO3_Net_CheckByteValue;
static const u32 K_CheckDevicePresent    = PSO3_CheckDevicePresent;
static const u32 K_Net_ShutdownStack     = PSO3_Net_ShutdownStack;
static const u32 K_Frame_EndViaThunk     = PSO3_Frame_EndViaThunk;
static const u32 K_Net_ShutdownIfFlag    = PSO3_Net_ShutdownIfFlag;
static const u32 K_Net_StackShutdown     = PSO3_Net_StackShutdown;
static const u32 K_Global_Clear5810      = PSO3_Global_Clear5810;
static const u32 K_Disc_PollError_Thunk  = PSO3_Disc_PollError_Thunk;
static const u32 K_Net_ConfigDhcp        = PSO3_Net_ConfigDhcp;
static const u32 K_Net_ConfigPppoe       = PSO3_Net_ConfigPppoe;
static const u32 K_Net_ConfigStaticIp    = PSO3_Net_ConfigStaticIp;
static const u32 K_Net_StartConnect      = PSO3_Net_StartConnect;
static const u32 K_Net_ConfigureDns      = PSO3_Net_ConfigureDns;
static const u32 K_Net_IsLinkStateUsable = PSO3_Net_IsLinkStateUsable;
static const u32 K_Table_GetRecord20     = PSO3_Table_GetRecord20;
static const u32 K_Global_Return3        = PSO3_Global_Return3;
static const u32 K_Global_GetAddr4616b4  = PSO3_Global_GetAddr4616b4;
static const u32 K_Global_GetAddr46a038  = PSO3_Global_GetAddr46a038;
static const u32 K_Net_CheckZero         = PSO3_Net_CheckZero;
static const u32 K_Str_LengthThunk       = PSO3_Str_LengthThunk;
static const u32 K_Net_GetSocketAddrs    = PSO3_Net_GetSocketAddrs;
static const u32 K_Net_BuildModemInit    = PSO3_Net_BuildModemInit;
static const u32 K_Net_MapResult         = PSO3_Net_MapResult;
static const u32 K_Net_ResolveHost       = PSO3_Net_ResolveHost;
static const u32 K_Net_FlushSendBuf      = PSO3_Net_FlushSendBuf;
static const u32 K_Object_Clear28b8      = PSO3_Object_Clear28b8;
static const u32 K_Record_PackBE32       = PSO3_Record_PackBE32;
static const u32 K_ConstructArray_Thunk4 = PSO3_ConstructArray_Thunk4;
static const u32 K_Net_Cmd_GameStart     = PSO3_Net_Cmd_GameStart;
static const u32 K_TObject_DeleteChildren = PSO3_TObject_DeleteChildren_801348F0;
static const u32 K_Stub_Nop_EO           = PSO3_Stub_Nop_EO;
static const u32 K_Array_DestroyAndFreeE = PSO3_Array_DestroyAndFreeE;

/* ---- helpers ---- */

/* `lis rX,hi ; addi rY,rX,lo` as the disassembly prints them */
#define LISADDI(hi, lo) ((((u32)(hi) & 0xFFFFu) << 16) + (u32)(s32)(lo))

/* one frame of the "please wait" loops: update and draw the UI object layer, present, end the frame */
static void pump_frame(CPUState* ctx) {
    guest_call(ctx, K_ObjList_PreUpdate, K_ObjLayer);
    guest_call(ctx, K_ObjList_UpdateLocked, K_ObjLayer);
    guest_call(ctx, K_ObjList_Draw, K_ObjLayer);
    guest_call(ctx, K_ObjList_Present, K_ObjLayer);
    guest_call(ctx, K_Ui_DrawRotScaled_Thunk);
    guest_call(ctx, K_Frame_End);
}

static void net_flags_set(CPUState* ctx, u32 bits) { g_w32(ctx, SMALL_DATA(SD_NET_FLAGS), g_u32(ctx, SMALL_DATA(SD_NET_FLAGS)) | bits); }
static void net_flags_clear(CPUState* ctx, u32 bits) { g_w32(ctx, SMALL_DATA(SD_NET_FLAGS), g_u32(ctx, SMALL_DATA(SD_NET_FLAGS)) & ~bits); }
static int net_flag_test(CPUState* ctx, u32 bits) { return (g_u32(ctx, SMALL_DATA(SD_NET_FLAGS)) & bits) != 0; }

/* the user's way out of a connect wait: B/cancel on the pad (code 0x10) or the disc cover opened (code 0x11).
 * Returns 1 when the wait must be abandoned and stores the error code (the later reason wins). */
static int connect_abort_requested(CPUState* ctx, u32* code) {
    int abort_wait = 0;
    if (guest_call(ctx, K_Pad_IsPressed, K_PadObj, 2) != 0 || guest_call(ctx, K_Pad_Thunk917c, 0x4c) != 0) {
        abort_wait = 1;
        *code = 0x10;
    }
    if ((s8)guest_call(ctx, K_Disc_PollError) != 0) {
        abort_wait = 1;
        *code = 0x11;
    }
    return abort_wait;
}

/* PPP error halfword (from Net_GetSocketAddrs) -> the error code the UI shows:
 * 3 -> 5, 2 -> 7, 6 -> 8, anything else -> 4 */
static u32 ppp_error_to_code(s32 err) {
    switch (err) {
        case 3: return 5;
        case 2: return 7;
        case 6: return 8;
        default: return 4;
    }
}

/* =====================================================================================
 *  Net_Connect / Net_ResolveHost / Net_ConnectWithCredentials
 * ===================================================================================== */

/* offsets in the link object */
enum {
    LNK_VTABLE      = 0x18,     /* vtable pointer */
    LNK_ADDR_IP     = 0x1c,     /* u32 remote IPv4 address (bytes in network order) */
    LNK_PORT_BIND   = 0x20,     /* u16 remote port (connect) -- also written by Object_SetField20 */
    LNK_PORT_LOCAL  = 0x22,     /* u16 local port for bind */
    LNK_HANDLE      = 0x28,     /* s16 socket handle, -1 = none */
    LNK_OPT_2B      = 0x2b,
    LNK_SENDQ_FREE  = 0x2874,   /* s16 send queue state; < 0 = unusable, >= 4 = connected */
    LNK_RECV_FILL   = 0x28b8,   /* number of bytes in the coalescing buffer */
    LNK_RECV_BUF    = 0x28bc,   /* the buffer itself (0x5B4 bytes max) */
    LNK_CLEAR_38F4  = 0x38f4,
    LNK_ZERO_2C     = 0x2c,     /* s16, cleared at socket creation */
    LNK_ZERO_2E     = 0x2e,     /* s16, cleared at socket creation */
    LNK_ZERO_30     = 0x30      /* u32, cleared at socket creation */
};

/* vtable slots of the link object (byte offsets into the vtable) */
enum {
    VT_CONNECT = 0x18,          /* connect to the server; < 0 = failed */
    VT_START   = 0x20,          /* start the session after a successful connect */
    VT_SEND    = 0x28           /* raw send: (link, buffer, byte count) */
};

/* PSO3_Net_Connect(link) (original: 0x80026DA4, 121 ins): creates the TCP socket of a link object, sets option
 * 0x2001 to 1, binds to the local port (link+0x22), connects to link+0x1c : link+0x20 and then pumps UI frames
 * until the send queue state (link+0x2874) reaches 4 (connected).  On success registers the link in the
 * socket->link table at 0x80434F68 and returns the socket handle.
 * Returns -1 (socket/bind/connect error, reported through Object_ProcessArg), -2 (link poll error, queue
 * negative, or the disc cover opened), -3 (the link layer is down).
 * Host-side effects: opens a socket, draws UI frames while waiting.  Loops until connected (no timeout here). */
void port_Net_Connect(CPUState* ctx) {
    enum { FRAME = 0x60, OPT = 8, ADDR_LEN = 0xc, BIND = 0x1c, PEER = 0x30 };
    const u32 link = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    s32 result;

    g_w16(ctx, link + LNK_HANDLE, 0xffff);
    g_w32(ctx, link + LNK_CLEAR_38F4, 0);
    g_w16(ctx, link + LNK_ZERO_2C, 0);
    g_w16(ctx, link + LNK_ZERO_2E, 0);
    g_w8(ctx, link + LNK_OPT_2B, 1);
    g_w32(ctx, link + LNK_ZERO_30, 0);
    ctx->gpr[3] = guest_call(ctx, K_AVE_SocketCreate);
    g_w16(ctx, link + LNK_HANDLE, ctx->gpr[3]);
    const s32 handle = (s16)g_u16(ctx, link + LNK_HANDLE);
    if (handle < 0) {
        const u32 entry = guest_call(ctx, K_Table_GetNegatedIndex, (u32)handle);
        guest_call(ctx, K_Object_ProcessArg, link, entry);
        result = -1;
        goto out;
    }
    g_w32(ctx, sp + OPT, 1);
    guest_call(ctx, K_AVE_SetSockOpt, (u32)handle, 0x2001, sp + OPT);

    g_w32(ctx, sp + BIND, 4);                       /* sockaddr_in-like: length 4, address 0 = any */
    g_w32(ctx, sp + BIND + 4, 0);
    guest_call(ctx, K_AVE_Bind, (u32)(s32)(s16)g_u16(ctx, link + LNK_HANDLE), sp + BIND, g_u16(ctx, link + LNK_PORT_LOCAL));

    g_w32(ctx, sp + PEER, 4);                       /* the peer: length 4 + the IPv4 address from the link */
    g_w32(ctx, sp + PEER + 4, g_u32(ctx, link + LNK_ADDR_IP));
    g_w32(ctx, sp + ADDR_LEN, 4);
    g_w8(ctx, sp + 0x10, 0x78);
    g_w8(ctx, sp + 0x11, 0);
    g_w8(ctx, sp + 0x12, 0);
    const s32 conn = (s16)guest_call(ctx, K_AVE_Connect, (u32)(s32)(s16)g_u16(ctx, link + LNK_HANDLE), sp + PEER,
                                     g_u16(ctx, link + LNK_PORT_BIND), sp + ADDR_LEN);
    if (conn != 0) {
        const u32 entry = guest_call(ctx, K_Table_GetNegatedIndex, (u32)(s32)(s16)g_u16(ctx, link + LNK_HANDLE));
        guest_call(ctx, K_Object_ProcessArg, link, entry);
        result = -1;
        goto out;
    }

    /* wait for the connection: one UI frame per iteration */
    for (;;) {
        guest_call(ctx, K_Nj_ApplyViewport);
        guest_call(ctx, K_Pad_Update);
        const u32 poll = guest_call(ctx, K_Net_PollState, link);
        if ((s16)poll != 0) {
            const u32 entry = guest_call(ctx, K_Table_GetNegatedIndex, poll);
            guest_call(ctx, K_Object_ProcessArg, link, entry);
            result = -2;
            goto out;
        }
        if ((s16)g_u16(ctx, link + LNK_SENDQ_FREE) < 0) {
            result = -2;
            goto out;
        }
        guest_call(ctx, K_Stub_Nop_FU, link);
        if ((s16)g_u16(ctx, link + LNK_SENDQ_FREE) >= 4) break;       /* connected */
        if (guest_call(ctx, K_Net_IsLinkUp) == 0) {
            result = -3;
            goto out;
        }
        if ((s8)guest_call(ctx, K_Disc_PollError) != 0) {
            result = -2;
            goto out;
        }
        pump_frame(ctx);
    }
    g_w32(ctx, K_LinkTable + (u32)((s32)(s16)g_u16(ctx, link + LNK_HANDLE) << 2), link);
    result = (s16)g_u16(ctx, link + LNK_HANDLE);
out:
    ctx->gpr[3] = (u32)result;
    port_frame_leave(ctx, FRAME);
}

/* PSO3_Net_ResolveHost(link, host) (original: 0x80027070, 155 ins): turns the server name `host` (max 31 chars)
 * into an IPv4 address.  A name whose first character is not a digit goes through the DNS: DnsQueryStart then
 * DnsQueryPoll once per UI frame (at most 0x1518 polls, or until the disc cover opens), the address is
 * byte-swapped and stored with Obj_SetU32LE1C(link, ip).  A dotted-decimal string "a.b.c.d" is parsed
 * directly into link+0x1c..0x1f.
 * Returns 0 (ok), 2 (poll -1 / -0x45: still pending / timeout), 3 (-2, -0x42, -0x44, -0x46), 4 (query could not
 * start), 5 (-0x47), 6 (any other error).  On a DNS failure the link address is set to 0.
 * Host-side effects: DNS query on the network, draws UI frames while waiting. */
void port_Net_ResolveHost(CPUState* ctx) {
    enum { FRAME = 0x60, BUF = 0x20, ANS_A = 8, ANS_B = 0xa, ANS_LEN = 0xc, ANS_IP = 0x10, MAX_POLLS = 0x1518 /* ~ 5400 frames: DNS timeout */ };
    const u32 link = ctx->gpr[3];
    const u32 host = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, FRAME);
    u32 ret;

    guest_call(ctx, K_memset, sp + BUF, 0, 0x20);
    guest_call(ctx, K_strncpy, sp + BUF, host, 0x1f);
    const u32 first = (u32)(s32)(s8)g_u8(ctx, sp + BUF);
    if (guest_call(ctx, K_Table_GetBits180, first) != 0) {
        /* a name: ask the DNS */
        const u32 len = guest_call(ctx, K_strlen_Veneer, sp + BUF);
        const u32 query = guest_call(ctx, K_AVE_DnsQueryStart, sp + BUF, (u32)(s32)(s8)len, 4);
        if ((s16)query < 0) {
            guest_call(ctx, K_Obj_SetU32LE1C, link, 0);
            ret = 4;
        } else {
            u32 polls = 0;
            s32 st;
            g_w32(ctx, sp + ANS_LEN, 4);
            g_w16(ctx, sp + ANS_B, 1);
            g_w16(ctx, sp + ANS_A, 0);
            for (;;) {
                st = (s16)guest_call(ctx, K_AVE_DnsQueryPoll, query, sp + ANS_LEN, sp + ANS_B, 0, sp + ANS_A, (u32)-1);
                polls++;
                if ((s16)polls > MAX_POLLS) break;
                guest_call(ctx, K_Nj_ApplyViewport);
                guest_call(ctx, K_Pad_Update);
                if ((s8)guest_call(ctx, K_Disc_PollError) != 0) break;
                pump_frame(ctx);
                if (st != -1) break;                      /* -1 = still resolving */
            }
            switch (st) {
                case 0:                                   /* resolved */
                    guest_call(ctx, K_ByteSwap32InPlace, sp + ANS_IP);
                    guest_call(ctx, K_Obj_SetU32LE1C, link, g_u32(ctx, sp + ANS_IP));
                    ret = 0;
                    break;
                case -2: case -0x42: case -0x44: case -0x46:
                    guest_call(ctx, K_Obj_SetU32LE1C, link, 0);
                    ret = 3;
                    break;
                case -0x47:
                    guest_call(ctx, K_Obj_SetU32LE1C, link, 0);
                    ret = 5;
                    break;
                case -1: case -0x45:
                    guest_call(ctx, K_Obj_SetU32LE1C, link, 0);
                    ret = 2;
                    break;
                default:
                    guest_call(ctx, K_Obj_SetU32LE1C, link, 0);
                    ret = 6;
                    break;
            }
            guest_call(ctx, K_AVE_DnsQueryRelease, query);
        }
    } else {
        /* dotted decimal: four numbers separated by '.', terminated by the end of the string */
        u32 cursor = sp + BUF, field = sp + BUF;
        s32 idx = 0, octet = 0;
        while (octet < 4) {
            const u32 c = g_u8(ctx, cursor);
            if (c == 0x2e || (s8)c == 0) {
                g_w8(ctx, cursor, 0);
                const u32 v = guest_call(ctx, K_ParseDecimal, field);
                g_w8(ctx, link + LNK_ADDR_IP + (u32)octet, v);
                field = sp + 0x21 + (u32)idx;
                octet++;
            }
            idx++;
            cursor++;
        }
        ret = 0;
    }
    ctx->gpr[3] = ret;
    port_frame_leave(ctx, FRAME);
}

/* PSO3_Net_ConnectWithCredentials(link, user, pass, user2, pass2, host, port) (original: 0x800F3EC4, 72 ins):
 * r4..r7 = the four login strings, r8 = host name, r9 = port.  Resolves the host (Net_ResolveHost), stores the
 * port in the link (Object_SetField20, byte-swapped halfword at +0x20), zeroes and fills the four credential
 * fields at link+0x5EF4 (8 chars), +0x5F05 (12), +0x5FC6 (8), +0x5FD7 (12) and then calls the link's virtual
 * "connect" (vtable slot 0x18) and, if that did not fail (>= 0), the "start" slot 0x20.
 * Returns 0 ok, 2 host resolution failed, 1 connect failed.
 * Host-side effects: network (through the callees). */
void port_Net_ConnectWithCredentials(CPUState* ctx) {
    const u32 link = ctx->gpr[3];
    const u32 s_a = ctx->gpr[4], s_b = ctx->gpr[5], s_c = ctx->gpr[6], s_d = ctx->gpr[7];
    const u32 host = ctx->gpr[8];
    const s32 port = (s16)ctx->gpr[9];
    enum { CRED_A = 0x5ef4, CRED_B = 0x5f05, CRED_C = 0x5fc6, CRED_D = 0x5fd7 };
    u32 ret;

    const u32 resolved = guest_call(ctx, K_Net_ResolveHost, link, host);
    guest_call(ctx, K_Object_SetField20, link, (u32)port);
    if (resolved != 0) {
        ctx->gpr[3] = 2;
        return;
    }
    guest_call(ctx, K_memset, link + CRED_A, 0, 0x11);
    guest_call(ctx, K_memset, link + CRED_B, 0, 0x11);
    guest_call(ctx, K_memset, link + CRED_C, 0, 0x11);
    guest_call(ctx, K_memset, link + CRED_D, 0, 0x11);
    guest_call(ctx, K_strncpy, link + CRED_A, s_a, 8);
    guest_call(ctx, K_strncpy, link + CRED_B, s_b, 0xc);
    guest_call(ctx, K_strncpy, link + CRED_C, s_c, 8);
    guest_call(ctx, K_strncpy, link + CRED_D, s_d, 0xc);
    const u32 vt = g_u32(ctx, link + LNK_VTABLE);
    const s32 r = (s32)guest_call(ctx, g_u32(ctx, vt + VT_CONNECT), link);
    if (r < 0) {
        ret = 1;
    } else {
        guest_call(ctx, g_u32(ctx, g_u32(ctx, link + LNK_VTABLE) + VT_START), link);
        ret = 0;
    }
    ctx->gpr[3] = ret;
}

/* =====================================================================================
 *  Stack bring-up / shutdown
 * ===================================================================================== */

/* PSO3_Net_MapResult(code) (original: 0x800A4078, 12 ins): classifies a Net_BuildModemInit result code.
 * Returns 0 for the codes the caller treats as final (0, 1, 2, 5, 6, 8, 11, 16, 17) and 1 for all others
 * (including codes above 0x11).  The original is a jump table at 0x804472D0 (18 entries). */
void port_Net_MapResult(CPUState* ctx) {
    const u32 code = ctx->gpr[3];
    u32 ret = 1;
    if (code <= 0x11) {
        switch (code) {
            case 0: case 1: case 2: case 5: case 6: case 8: case 11: case 16: case 17: ret = 0; break;
            default: ret = 1; break;
        }
    }
    ctx->gpr[3] = ret;
}

/* PSO3_Net_StackShutdown_Thunk (original: 0x800A4328, 8 ins): calls Net_StackShutdown and returns its r3.
 * HOST-HOOKED on the PC build (net_host_call). */
void port_Net_StackShutdown_Thunk(CPUState* ctx) {
    enum { FRAME = 0x10 };
    port_frame_enter(ctx, FRAME);
    ctx->gpr[3] = guest_call(ctx, K_Net_StackShutdown);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_Net_StackShutdown (original: 0x800A4348, 75 ins): takes the whole network stack down.  Clears the
 * "stack up" flag, shuts the DNS down, then depending on the connection type (broadband via Net_CheckByteValue,
 * else modem / PPPoE via CheckDevicePresent) closes the socket handle (AVE_Close), ends the PPP session and
 * waits (one vsync per poll) until the PPP status reports it is gone, then tears down the SDK layers whose
 * flag bits (0x10 / 0x04 / 0x20 / 0x40 / 0x80) are set, in that fixed order, and sets the handle to -1.
 * Return value is whatever the last executed callee left in r3 (-1 if none ran).
 * HOST-HOOKED on the PC build (net_host_call).  Host-side effects: closes the socket, waits vsyncs. */
void port_Net_StackShutdown(CPUState* ctx) {
    enum { FRAME = 0x50, ST_A = 8, ST_POLL = 0xc, ST_POLL_FLAG = 0x10 };
    const u32 sp = port_frame_enter(ctx, FRAME);
    u32 r3;

    net_flags_clear(ctx, NETF_STACK_UP);
    guest_call(ctx, K_Net_ShutdownStack);
    if (guest_call(ctx, K_Net_CheckByteValue) != 0) {
        if (net_flag_test(ctx, NETF_DHCP_UP)) {
            const u32 h = g_u32(ctx, SMALL_DATA(SD_NET_HANDLE));
            guest_call(ctx, K_Frame_EndViaThunk, (u32)(s32)(s16)h, g_u32(ctx, SMALL_DATA(SD_NET_IP)));
            net_flags_clear(ctx, NETF_DHCP_UP);
            guest_call(ctx, K_Sdk_DhcpExit);
        }
    } else if (guest_call(ctx, K_CheckDevicePresent) != 0) {
        const u32 h = g_u32(ctx, SMALL_DATA(SD_NET_HANDLE));
        if (h != 0xffffffffu) {
            guest_call(ctx, K_AVE_Close, (u32)(s32)(s16)h, 0);
            g_w16(ctx, sp + ST_A, 0);
            guest_call(ctx, K_Sdk_PppEnd, sp + ST_A);
            do {
                guest_call(ctx, K_Sdk_PppStatus, sp + ST_POLL);
                guest_call(ctx, K_Frame_BlockingVsync);
            } while ((s16)g_u16(ctx, sp + ST_POLL_FLAG) != 0);
        }
        if (net_flag_test(ctx, NETF_PPP_UP)) {
            guest_call(ctx, K_Sdk_PppLibExit);
            net_flags_clear(ctx, NETF_PPP_UP);
        }
    }
    g_w32(ctx, SMALL_DATA(SD_NET_HANDLE), 0xffffffffu);
    r3 = 0xffffffffu;
    if (net_flag_test(ctx, NETF_ETH_STEP_A)) {
        r3 = guest_call(ctx, K_Sdk_EthExitA);
        net_flags_clear(ctx, NETF_ETH_STEP_A);
    }
    if (net_flag_test(ctx, NETF_ETH_STEP_B)) {
        r3 = guest_call(ctx, K_Sdk_EthExitB);
        net_flags_clear(ctx, NETF_ETH_STEP_B);
    }
    if (net_flag_test(ctx, NETF_ETH_STEP_C)) {
        r3 = guest_call(ctx, K_Sdk_EthExitC);
        net_flags_clear(ctx, NETF_ETH_STEP_C);
    }
    ctx->gpr[3] = r3;
    port_frame_leave(ctx, FRAME);
}

/* PSO3_Net_ShutdownStack (original: 0x800A4B38, 14 ins): when DNS is active (flag at r13-0x57D4) shuts both DNS
 * layers down and clears the flag.  No result. */
void port_Net_ShutdownStack(CPUState* ctx) {
    enum { FRAME = 0x10 };
    port_frame_enter(ctx, FRAME);
    if (g_u32(ctx, SMALL_DATA(SD_DNS_ACTIVE)) != 0) {
        guest_call(ctx, K_Sdk_DnsShutdownA);
        ctx->gpr[3] = guest_call(ctx, K_Sdk_DnsShutdownB);
        g_w32(ctx, SMALL_DATA(SD_DNS_ACTIVE), 0);
    }
    port_frame_leave(ctx, FRAME);
}

/* PSO3_Net_ConfigureDns (original: 0x800A4B70, 57 ins): after the interface is up, initialises the DNS client
 * and registers the primary and secondary servers.  Each server is the user's override from the config block
 * (0x804A157C / 0x804A1580) when non-zero, else the one the link reported (r13-0x5804 / -0x5800).  Prints
 * " pri_dns on ==> %d" / " sec_dns on ==> %d" through OSReport.
 * Returns 0 when at least one server was registered (the SDK returns 0 on success), 0xB when the DNS client
 * would not start or both registrations failed. */
void port_Net_ConfigureDns(CPUState* ctx) {
    enum { FRAME = 0x30, REQ = 8 };
    const u32 sp = port_frame_enter(ctx, FRAME);
    u32 ret;

    if ((s16)guest_call(ctx, K_Sdk_DnsInit) != 0) {
        ret = 0xb;
    } else {
        const u32 ovr1 = g_u32(ctx, K_DnsOverride1);
        const u32 ip1 = g_u32(ctx, SMALL_DATA(SD_NET_DNS1));
        g_w32(ctx, SMALL_DATA(SD_DNS_ACTIVE), 1);
        g_w32(ctx, sp + REQ, 4);
        g_w32(ctx, sp + REQ + 4, ip1);
        if (ovr1 != 0) g_w32(ctx, sp + REQ + 4, ovr1);
        const s32 r1 = (s16)guest_call(ctx, K_Sdk_DnsAddServer, sp + REQ);

        const u32 ip2 = g_u32(ctx, SMALL_DATA(SD_NET_DNS2));
        const u32 ovr2 = g_u32(ctx, K_DnsOverride2);
        g_w32(ctx, sp + REQ + 4, ip2);
        if (ovr2 != 0) g_w32(ctx, sp + REQ + 4, ovr2);
        const s32 r2 = (s16)guest_call(ctx, K_Sdk_DnsAddServer, sp + REQ);

        guest_call(ctx, K_OSReport, K_Str_PriDns, (u32)r1);
        guest_call(ctx, K_OSReport, K_Str_SecDns, (u32)r2);
        ret = (r1 == 0 || r2 == 0) ? 0 : 0xb;
    }
    ctx->gpr[3] = ret;
    port_frame_leave(ctx, FRAME);
}

/* PSO3_Net_CloseConnection (original: 0x800A4C54, 29 ins): closes the open handle (AVE_Close + PPP end), runs
 * Net_ShutdownIfFlag, ends the PPP library if it was up, shuts the DNS and sets the handle to -1.  Returns 0. */
void port_Net_CloseConnection(CPUState* ctx) {
    enum { FRAME = 0x10, ST = 8 };
    const u32 sp = port_frame_enter(ctx, FRAME);
    const u32 h = g_u32(ctx, SMALL_DATA(SD_NET_HANDLE));
    if (h != 0xffffffffu) {
        guest_call(ctx, K_AVE_Close, (u32)(s32)(s16)h, 0);
        g_w16(ctx, sp + ST, 1);
        guest_call(ctx, K_Sdk_PppEnd, sp + ST);
    }
    guest_call(ctx, K_Net_ShutdownIfFlag);
    if (net_flag_test(ctx, NETF_PPP_UP)) {
        guest_call(ctx, K_Sdk_PppLibExit);
        net_flags_clear(ctx, NETF_PPP_UP);
    }
    guest_call(ctx, K_Net_ShutdownStack);
    g_w32(ctx, SMALL_DATA(SD_NET_HANDLE), 0xffffffffu);
    ctx->gpr[3] = 0;
    port_frame_leave(ctx, FRAME);
}

/* PSO3_Net_GetSocketAddrs(out_a, out_b) (original: 0x800A4CC8, 21 ins): polls the PPP/link status (a small
 * struct in the frame) and copies its two state halfwords to *out_a and *out_b.  When the poll fails the
 * first halfword is forced to 0.  (Used as "state" and "error" by the dial-up wait loops.) */
void port_Net_GetSocketAddrs(CPUState* ctx) {
    enum { FRAME = 0x50, ST = 8, ST_STATE = 0xc, ST_ERROR = 0xe };
    const u32 out_a = ctx->gpr[3], out_b = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, FRAME);
    const u32 r = guest_call(ctx, K_Sdk_PppStatus, sp + ST);
    if ((s16)r < 0) g_w16(ctx, sp + ST_STATE, 0);
    g_w16(ctx, out_a, g_u16(ctx, sp + ST_STATE));
    g_w16(ctx, out_b, g_u16(ctx, sp + ST_ERROR));
    port_frame_leave(ctx, FRAME);
}

/* PSO3_Net_ConfigPppoe(out_ip_ptr) (original: 0x800A3C90, 157 ins): PPPoE login for the broadband path.  Opens
 * the PPP device (handle -> r13-0x7CC0, flag 0x04), fills a 0x4C..0xA4 parameter block in the frame (LCP /
 * IPCP timeouts 0x5A and 0x14, MRU 0x5DC, magic 0x12345678 ...), starts it and waits, one vsync per poll,
 * until the status is 4 (up), 5 or 8 (error).  The wait can be abandoned with the cancel button or when the
 * disc cover opens.  On success stores the IPv4 triple (our IP, DNS1/2, gateway) in r13-0x5808.. and
 * *out_ip_ptr = 0.
 * Returns 0 ok; 9 PPP device would not open; 0x10 cancelled; 0x11 disc cover; otherwise 5, 7, 8 or 4 mapped
 * from the PPP error state.  Host-side effects: network, waits vsyncs. */
void port_Net_ConfigPppoe(CPUState* ctx) {
    enum { FRAME = 0xd0, ST_A = 8, ST_END = 0xc, ERR = 0x10, STATE = 0x12, STAT = 0x14, CFG = 0x4c,
           STAT_IP = 0x24, STAT_DNS1 = 0x2c, STAT_DNS2 = 0x30 /* fields of the PppStatus result at STAT */ };
    const u32 out = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    u32 ret;

    const s32 dev = (s16)guest_call(ctx, K_Sdk_PppStart);
    g_w32(ctx, SMALL_DATA(SD_NET_HANDLE), (u32)dev);
    net_flags_set(ctx, NETF_PPP_UP);
    if (dev == -1) {
        ctx->gpr[3] = 9;
        port_frame_leave(ctx, FRAME);
        return;
    }

    /* the PPPoE parameter block */
    g_w16(ctx, sp + CFG + PPPCFG_F00, 5);
    g_w16(ctx, sp + CFG + PPPCFG_F02, 4);
    g_w16(ctx, sp + CFG + PPPCFG_F04, 0);
    g_w32(ctx, sp + CFG + PPPCFG_F08, K_NetCfgBase + NETCFGB_PPPOE_A);
    g_w32(ctx, sp + CFG + PPPCFG_F0C, K_NetCfgBase + NETCFGB_PPPOE_B);
    g_w32(ctx, sp + CFG + PPPCFG_ISP_RECORD, 0);
    g_w32(ctx, sp + CFG + PPPCFG_F14, 0);
    g_w16(ctx, sp + CFG + PPPCFG_F18, 6);
    g_w16(ctx, sp + CFG + PPPCFG_F1A, 0);
    g_w16(ctx, sp + CFG + PPPCFG_F1C, 0);
    g_w16(ctx, sp + CFG + PPPCFG_F1E, 3);
    g_w16(ctx, sp + CFG + PPPCFG_F20, 1);
    g_w16(ctx, sp + CFG + PPPCFG_F24, 0);
    g_w16(ctx, sp + CFG + PPPCFG_STR_USED, 0);
    g_w16(ctx, sp + CFG + PPPCFG_F28, 0x5a);
    g_w16(ctx, sp + CFG + PPPCFG_F2A, 0);
    g_w16(ctx, sp + CFG + PPPCFG_F2C, 0x14);
    g_w32(ctx, sp + CFG + PPPCFG_STR_PTR, 0);
    g_w16(ctx, sp + CFG + PPPCFG_F34, 4);
    g_w16(ctx, sp + CFG + PPPCFG_MRU, 0x5dc);
    g_w32(ctx, sp + CFG + PPPCFG_MAGIC, 0x12345678u);
    g_w16(ctx, sp + CFG + PPPCFG_F3C, 0);
    g_w16(ctx, sp + CFG + PPPCFG_F3E, 0);
    g_w16(ctx, sp + CFG + PPPCFG_F40, 1);
    g_w32(ctx, sp + CFG + PPPCFG_F44, 0);
    g_w32(ctx, sp + CFG + PPPCFG_F48, 0);
    g_w32(ctx, sp + CFG + PPPCFG_F4C, 0);
    g_w32(ctx, sp + CFG + PPPCFG_F50, 0);
    g_w32(ctx, sp + CFG + PPPCFG_F54, 0);
    g_w32(ctx, sp + CFG + PPPCFG_F58, 0);
    guest_call(ctx, K_Sdk_PppSetup, 1, 0xa);
    guest_call(ctx, K_Sdk_PppDial, sp + CFG);

    g_w16(ctx, sp + STATE, 0xffff);
    u32 code = 0;
    for (;;) {
        if (connect_abort_requested(ctx, &code)) {
            g_w16(ctx, sp + ST_END, 1);
            guest_call(ctx, K_Sdk_PppEnd, sp + ST_END);
            g_w32(ctx, SMALL_DATA(SD_NET_HANDLE), 0xffffffffu);
            ctx->gpr[3] = code;
            port_frame_leave(ctx, FRAME);
            return;
        }
        guest_call(ctx, K_Net_GetSocketAddrs, sp + STATE, sp + ERR);
        s32 st = (s16)g_u16(ctx, sp + STATE);
        if (st == 5 || st == 8 || st == 4) break;
        guest_call(ctx, K_Frame_BlockingVsync);
        if ((s16)g_u16(ctx, sp + STATE) == 4) break;
    }
    if ((s16)g_u16(ctx, sp + STATE) == 4) {
        guest_call(ctx, K_Sdk_PppStatus, sp + STAT);
        const u32 ip = g_u32(ctx, sp + STAT_IP);
        g_w32(ctx, SMALL_DATA(SD_NET_IP), ip);
        g_w32(ctx, out, 0);
        g_w32(ctx, SMALL_DATA(SD_NET_DNS1), g_u32(ctx, sp + STAT_DNS1));
        g_w32(ctx, SMALL_DATA(SD_NET_DNS2), g_u32(ctx, sp + STAT_DNS2));
        g_w32(ctx, SMALL_DATA(SD_NET_GATEWAY), g_u32(ctx, sp + STAT_IP));
        ret = 0;
    } else {
        g_w16(ctx, sp + ST_A, 1);
        guest_call(ctx, K_Sdk_PppEnd, sp + ST_A);
        ret = ppp_error_to_code((s16)g_u16(ctx, sp + ERR));
    }
    ctx->gpr[3] = ret;
    port_frame_leave(ctx, FRAME);
}

/* PSO3_Net_BringUpBroadband (original: 0x800A44CC, 93 ins): the broadband ("Ethernet adapter") bring-up.
 * Clears the stack-up flag and r13-0x5810, checks the config block says broadband is selected
 * (0x804A16A8 != 0, else returns 0xE), initialises the ethernet SDK layers (flags 0x80, 0x40, 0x01, 0x20),
 * checks the adapter via Disc_PollError_Thunk (0 -> 0xF, 1 -> 0x11), then configures the address through
 * DHCP (Net_CheckByteValue), PPPoE (CheckDevicePresent) or a static IP.  On success fills the interface
 * descriptor at 0x804A0948 {4, ip, gateway-out, 0}, attaches it, StartConnect(gateway) and ConfigureDns.
 * Returns 0 ok; 0xD attach failed; 0xE init failed; 0xF / 0x11 adapter/disc problems; or the config
 * function's error code.  Host-side effects: network, vsync waits. */
void port_Net_BringUpBroadband(CPUState* ctx) {
    enum { FRAME = 0x20, OUT = 8 };
    const u32 sp = port_frame_enter(ctx, FRAME);
    u32 ret;

    net_flags_clear(ctx, NETF_STACK_UP);
    guest_call(ctx, K_Global_Clear5810);
    if (g_u32(ctx, K_NetCfgBase + NETCFGB_BROADBAND_SEL) == 0) {
        ctx->gpr[3] = 0xe;
        port_frame_leave(ctx, FRAME);
        return;
    }
    guest_call(ctx, K_Sdk_EthInitC);
    net_flags_set(ctx, NETF_ETH_STEP_C);
    const s32 link = (s16)guest_call(ctx, K_Sdk_EthInitB);
    net_flags_set(ctx, NETF_ETH_STEP_B);
    const u32 adapter = guest_call(ctx, K_Disc_PollError_Thunk);
    if (adapter == 0) {
        ctx->gpr[3] = 0xf;
        port_frame_leave(ctx, FRAME);
        return;
    }
    if (adapter == 1) {
        ctx->gpr[3] = 0x11;
        port_frame_leave(ctx, FRAME);
        return;
    }
    net_flags_set(ctx, NETF_STACK_UP);
    guest_call(ctx, K_Sdk_StackMode, 4);
    const s32 init = (s16)guest_call(ctx, K_Sdk_EthInitA);
    g_w32(ctx, SMALL_DATA(SD_NET_CLEAR_D0), 0);
    net_flags_set(ctx, NETF_ETH_STEP_A);
    if (init != 0) {
        ctx->gpr[3] = 0xe;
        port_frame_leave(ctx, FRAME);
        return;
    }
    if (guest_call(ctx, K_Net_CheckByteValue) != 0) {
        g_w32(ctx, SMALL_DATA(SD_NET_HANDLE), (u32)link);
        ret = guest_call(ctx, K_Net_ConfigDhcp, sp + OUT);
    } else if (guest_call(ctx, K_CheckDevicePresent) != 0) {
        ret = guest_call(ctx, K_Net_ConfigPppoe, sp + OUT);
    } else {
        g_w32(ctx, SMALL_DATA(SD_NET_HANDLE), (u32)link);
        ret = guest_call(ctx, K_Net_ConfigStaticIp, sp + OUT);
    }
    if (ret != 0) {
        ctx->gpr[3] = ret;
        port_frame_leave(ctx, FRAME);
        return;
    }
    g_w32(ctx, K_IfaceDesc + IFACE_KIND, 4);
    g_w32(ctx, K_IfaceDesc + IFACE_IP, g_u32(ctx, SMALL_DATA(SD_NET_IP)));
    g_w32(ctx, K_IfaceDesc + IFACE_GATEWAY, g_u32(ctx, sp + OUT));
    g_w32(ctx, K_IfaceDesc + IFACE_PAD, 0);
    const u32 h = g_u32(ctx, SMALL_DATA(SD_NET_HANDLE));
    if ((s16)guest_call(ctx, K_Sdk_AttachIface, (u32)(s32)(s16)h, K_IfaceDesc, 0) == 0) {
        guest_call(ctx, K_Net_StartConnect, g_u32(ctx, SMALL_DATA(SD_NET_GATEWAY)));
        ret = guest_call(ctx, K_Net_ConfigureDns);
    } else {
        ret = 0xd;
    }
    ctx->gpr[3] = ret;
    port_frame_leave(ctx, FRAME);
}

/* =====================================================================================
 *  Modem
 * ===================================================================================== */

/* PSO3_Net_BuildModemInit(isp_index, handle) (original: 0x800A4D1C, 350 ins): dial-up bring-up for ISP record
 * `isp_index` (records of 0x20 bytes at 0x804A1024+0x438; byte 0 of the record is 0 = unused).  Fails early with
 * 6 (link state unusable), 1 (no modem selected / no ISP table), 3 (record empty), 2 (handle == -1).
 * Builds the modem AT init string: the card-saved one (Sdk 0x803A4ED8) or the default "AT+MS=V34", terminated
 * by "\r\0" (CR 0x0D), and the PPP parameter blocks (modem line, ISP login, DNS, MRU 0x5DC ...), dials and
 * waits one vsync per poll for PPP state 4 (up), 5 or 8 (error), the user can cancel (0x10) or open the disc
 * cover (0x11).  On success fills the interface descriptor (0x804A0948), attaches it, StartConnect and
 * ConfigureDns (its result is returned).  On failure ends PPP and maps the PPP error: 3 -> 5, 2 -> 7, 6 -> 8,
 * else 4.  Returns 9 when the saved AT-string call reports an error (-5, -3, -2, -1).
 * Host-side effects: dials, waits vsyncs, network. */
void port_Net_BuildModemInit(CPUState* ctx) {
    enum {
        FRAME = 0x390, SEL = 0x8, STATE = 0xe, ERR = 0xc,
        MODEM_CFG = 0xa0, SCRIPT_LEN = 0xf8, SCRIPT_PTR = 0xfc,
        PPP_CFG = 0x100, STR_BUF = 0x10 /* string buffer tested for length; not written here */, MODEM_TAIL_A = 0xec, MODEM_TAIL_B = 0xf0, MODEM_TAIL_C = 0xf4, AT_BUF = 0x16c, USER_AT = 0x26c, STAT = 0x68, TMP_STAT = 0x30,
        STAT_IP = 0x78, STAT_DNS1 = 0x80, STAT_DNS2 = 0x84   /* fields of the PppStatus result at STAT */
    };
    const u32 isp_index = ctx->gpr[3];
    const u32 handle_arg = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, FRAME);
    u32 ret;

    if (guest_call(ctx, K_Net_IsLinkStateUsable, 1) == 0) { ret = 6; goto out; }
    if (g_u32(ctx, K_NetCfg + NETCFG_F560) == 0) { ret = 1; goto out; }
    if (g_u32(ctx, K_IspNameBuf + ISPBUF_FE64 + 4) == 0) { ret = 1; goto out; }
    if ((s8)g_u8(ctx, K_NetCfg + (isp_index << 5) + NETCFG_ISP_RECORDS) == 0) { ret = 3; goto out; }
    const s32 handle = (s16)handle_arg;
    g_w32(ctx, SMALL_DATA(SD_NET_HANDLE), (u32)handle);
    if (handle == -1) { ret = 2; goto out; }

    /* ---- modem line parameter block (0xA0..0xE8) ---- */
    g_w16(ctx, sp + MODEM_CFG + MODEMCFG_F00, 1);
    g_w16(ctx, sp + MODEM_CFG + MODEMCFG_F02, 1);
    g_w16(ctx, sp + MODEM_CFG + MODEMCFG_F04, 1);
    g_w16(ctx, sp + MODEM_CFG + MODEMCFG_F06, 0);
    g_w16(ctx, sp + MODEM_CFG + MODEMCFG_F08, 0);
    for (u32 o = 0x0c; o <= 0x34; o += 4) g_w32(ctx, sp + MODEM_CFG + o, 0);
    g_w8(ctx, sp + MODEM_CFG + MODEMCFG_F38, 0xd);
    g_w32(ctx, sp + MODEM_CFG + MODEMCFG_F3C, 0);
    g_w32(ctx, sp + MODEM_CFG + MODEMCFG_F40, 0);
    g_w32(ctx, sp + MODEM_CFG + MODEMCFG_F44, 0);
    g_w32(ctx, sp + MODEM_CFG + MODEMCFG_F48, 0x80580578u);       /* r2 - 0x6dc8: a small-data constant */

    /* ---- AT init string: default first, then the card-saved one if any ---- */
    u32 len = guest_call(ctx, K_strlen, K_Str_ModemInit);
    guest_call(ctx, K_memset, sp + AT_BUF, 0, 0x100);
    guest_call(ctx, K_strncpy, sp + AT_BUF, K_Str_ModemInit, len);
    g_w8(ctx, sp + AT_BUF + len, 0xd);
    g_w8(ctx, sp + AT_BUF + 1 + len, 0);
    g_w32(ctx, sp + SCRIPT_LEN, 1);
    g_w32(ctx, sp + SCRIPT_PTR, sp + AT_BUF);
    guest_call(ctx, K_memset, sp + USER_AT, 0, 0x100);
    const s32 saved = (s32)guest_call(ctx, K_Sdk_GetUserModemInit, sp + USER_AT, 0x100);
    if (saved == -5 || saved == -3 || saved == -2 || saved == -1) { ret = 9; goto out; }
    if (saved == 0) {
        guest_call(ctx, K_memset, sp + AT_BUF, 0, 0x100);
        const s32 ulen = (s32)guest_call(ctx, K_strlen, sp + USER_AT);
        if (ulen < 0xfe) {
            if (ulen != 0) {
                guest_call(ctx, K_strncpy, sp + AT_BUF, sp + USER_AT, (u32)ulen);
                g_w8(ctx, sp + AT_BUF + (u32)ulen, 0xd);
                g_w8(ctx, sp + AT_BUF + 1 + (u32)ulen, 0);
                g_w32(ctx, sp + SCRIPT_LEN, 1);
                g_w32(ctx, sp + SCRIPT_PTR, sp + AT_BUF);
            } else {
                const u32 dlen = guest_call(ctx, K_strlen, K_Str_ModemInit);
                guest_call(ctx, K_memset, sp + AT_BUF, 0, 0x100);
                guest_call(ctx, K_strncpy, sp + AT_BUF, K_Str_ModemInit, dlen);
                g_w8(ctx, sp + AT_BUF + dlen, 0xd);
                g_w8(ctx, sp + AT_BUF + 1 + dlen, 0);
                g_w32(ctx, sp + SCRIPT_LEN, 1);
                g_w32(ctx, sp + SCRIPT_PTR, sp + AT_BUF);
            }
        }
    }
    g_w32(ctx, sp + MODEM_TAIL_A, 2);
    g_w32(ctx, sp + MODEM_TAIL_B, 0);
    g_w32(ctx, sp + MODEM_TAIL_C, 0);
    guest_call(ctx, K_Sdk_PppCfgModem, sp + MODEM_CFG);

    /* ---- PPP / ISP parameter block (0x100..0x158) ---- */
    g_w16(ctx, sp + PPP_CFG + PPPCFG_F00, 1);
    g_w16(ctx, sp + PPP_CFG + PPPCFG_F04, 0);
    g_w32(ctx, sp + PPP_CFG + PPPCFG_F08, K_NetCfg + NETCFG_F398);
    const u32 a4616 = guest_call(ctx, K_Global_GetAddr4616b4, 0);
    if ((s8)g_u8(ctx, a4616) == 0)
        g_w32(ctx, sp + PPP_CFG + PPPCFG_F0C, guest_call(ctx, K_Global_GetAddr46a038));
    else
        g_w32(ctx, sp + PPP_CFG + PPPCFG_F0C, K_IspNameBuf + ISPBUF_FE6C);
    g_w32(ctx, sp + PPP_CFG + PPPCFG_ISP_RECORD, guest_call(ctx, K_Table_GetRecord20, isp_index));
    g_w32(ctx, sp + PPP_CFG + PPPCFG_F14, 0);
    g_w16(ctx, sp + PPP_CFG + PPPCFG_F02, 4);
    g_w16(ctx, sp + PPP_CFG + PPPCFG_F18, 6);
    g_w16(ctx, sp + PPP_CFG + PPPCFG_F1A, 0);
    g_w16(ctx, sp + PPP_CFG + PPPCFG_F1C, 0);
    g_w16(ctx, sp + PPP_CFG + PPPCFG_F1E, 3);
    g_w16(ctx, sp + PPP_CFG + PPPCFG_F20, 1);
    g_w16(ctx, sp + PPP_CFG + PPPCFG_F24, guest_call(ctx, K_Net_CheckZero) != 0 ? 0 : 1);
    g_w16(ctx, sp + PPP_CFG + PPPCFG_F28, 0x5a);
    g_w16(ctx, sp + PPP_CFG + PPPCFG_F2A, 0);
    g_w16(ctx, sp + PPP_CFG + PPPCFG_F2C, 0x14);
    if (guest_call(ctx, K_Str_LengthThunk, sp + STR_BUF) != 0) {
        g_w16(ctx, sp + PPP_CFG + PPPCFG_STR_USED, 1);
        g_w32(ctx, sp + PPP_CFG + PPPCFG_STR_PTR, sp + STR_BUF);
    } else {
        g_w16(ctx, sp + PPP_CFG + PPPCFG_STR_USED, 0);
        g_w32(ctx, sp + PPP_CFG + PPPCFG_STR_PTR, 0);
    }
    g_w16(ctx, sp + PPP_CFG + PPPCFG_F34, 4);
    g_w16(ctx, sp + PPP_CFG + PPPCFG_MRU, 0x5dc);
    g_w32(ctx, sp + PPP_CFG + PPPCFG_MAGIC, 0x12345678u);
    g_w16(ctx, sp + PPP_CFG + PPPCFG_F3C, 0);
    g_w16(ctx, sp + PPP_CFG + PPPCFG_F3E, 0);
    g_w16(ctx, sp + PPP_CFG + PPPCFG_F40, 1);
    for (u32 o = 0x44; o <= 0x58; o += 4) g_w32(ctx, sp + PPP_CFG + o, 0);
    guest_call(ctx, K_Sdk_PppDial, sp + PPP_CFG);

    /* ---- wait for the link (the dial-up can take a long time) ---- */
    net_flags_set(ctx, NETF_PPP_UP);
    g_w16(ctx, sp + STATE, 0xffff);
    int cancelled = 0;
    u32 code = 0x10;
    for (;;) {
        /* r27 (a skip counter) is zero for the whole loop in the original, so the checks run every pass */
        if (guest_call(ctx, K_Pad_IsPressed, K_PadObj, 2) != 0 || guest_call(ctx, K_Pad_Thunk917c, 0x4c) != 0) {
            cancelled = 1;
            code = 0x10;
        }
        if ((s8)guest_call(ctx, K_Disc_PollError) != 0) {
            cancelled = 1;
            code = 0x11;
        }
        guest_call(ctx, K_Net_GetSocketAddrs, sp + STATE, sp + ERR);
        const s32 st = (s16)g_u16(ctx, sp + STATE);
        if (st == 5 || st == 8 || st == 4 || cancelled) break;
        guest_call(ctx, K_Frame_BlockingVsync);
        if ((s16)g_u16(ctx, sp + STATE) == 4) break;
    }
    if ((s16)g_u16(ctx, sp + STATE) == 4 && !cancelled) {
        guest_call(ctx, K_Sdk_PppStatus, sp + STAT);
        const u32 peer_ip = g_u32(ctx, sp + STAT_IP);
        g_w32(ctx, K_IfaceDesc + IFACE_IP, peer_ip);
        g_w32(ctx, K_IfaceDesc + IFACE_KIND, 4);
        g_w32(ctx, K_IfaceDesc + IFACE_GATEWAY, 0);
        g_w32(ctx, K_IfaceDesc + IFACE_PAD, 0);
        guest_call(ctx, K_Sdk_AttachIface, (u32)(s32)(s16)g_u32(ctx, SMALL_DATA(SD_NET_HANDLE)), K_IfaceDesc, 0);
        guest_call(ctx, K_Net_StartConnect, g_u32(ctx, sp + STAT_IP));
        g_w32(ctx, SMALL_DATA(SD_NET_DNS1), g_u32(ctx, sp + STAT_DNS1));
        g_w32(ctx, SMALL_DATA(SD_NET_DNS2), g_u32(ctx, sp + STAT_DNS2));
        ret = guest_call(ctx, K_Net_ConfigureDns);
        goto out;
    }
    /* failed or cancelled: end PPP and wait for it to be gone */
    g_w32(ctx, SMALL_DATA(SD_NET_HANDLE), 0xffffffffu);
    g_w16(ctx, sp + SEL, 0);
    guest_call(ctx, K_Sdk_PppEnd, sp + SEL);
    do {
        guest_call(ctx, K_Sdk_PppStatus, sp + TMP_STAT);
        guest_call(ctx, K_Frame_BlockingVsync);
    } while ((s16)g_u16(ctx, sp + TMP_STAT + 4) != 0);
    if (cancelled) { ret = code; goto out; }
    ret = ppp_error_to_code((s16)g_u16(ctx, sp + ERR));
out:
    ctx->gpr[3] = ret;
    port_frame_leave(ctx, FRAME);
}

/* PSO3_Net_BuildModemInitWithCopy(handle) (original: 0x800A52A0, 57 ins): tries every saved ISP record in
 * turn (count = Global_Return3() = 3): clears the ISP-name buffer (0x804A0848, 0xFF bytes) and the index
 * r13-0x57D8, copies each record's name (0x81 bytes) into the frame, skips empty ones, calls
 * Net_BuildModemInit(index, handle) and stops at the first result Net_MapResult calls final (0).  A record
 * that was only "not final" has its name copied to the ISP-name buffer.  Returns the last BuildModemInit
 * result (4 when no record was tried).  Host-side effects: dials (through BuildModemInit). */
void port_Net_BuildModemInitWithCopy(CPUState* ctx) {
    enum { FRAME = 0xa0, NAME = 8 };
    const u32 handle = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    u32 last = 4;

    const s32 count = (s32)guest_call(ctx, K_Global_Return3);
    guest_call(ctx, K_memset, K_IspNameBuf, 0, 0xff);
    g_w32(ctx, SMALL_DATA(SD_ISP_INDEX), 0);
    while ((s32)g_u32(ctx, SMALL_DATA(SD_ISP_INDEX)) < count) {
        guest_call(ctx, K_memset, sp + NAME, 0, 0x81);
        const u32 rec = guest_call(ctx, K_Table_GetRecord20, g_u32(ctx, SMALL_DATA(SD_ISP_INDEX)));
        guest_call(ctx, K_strncpy, sp + NAME, rec, 0x81);
        if ((s8)g_u8(ctx, sp + NAME) != 0) {
            last = guest_call(ctx, K_Net_BuildModemInit, g_u32(ctx, SMALL_DATA(SD_ISP_INDEX)), (u32)(s32)(s16)handle);
            if (guest_call(ctx, K_Net_MapResult, last) == 0) {
                ctx->gpr[3] = last;
                port_frame_leave(ctx, FRAME);
                return;
            }
            const u32 rec2 = guest_call(ctx, K_Table_GetRecord20, g_u32(ctx, SMALL_DATA(SD_ISP_INDEX)));
            guest_call(ctx, K_strncpy, K_IspNameBuf, rec2, 0xff);
        }
        g_w32(ctx, SMALL_DATA(SD_ISP_INDEX), g_u32(ctx, SMALL_DATA(SD_ISP_INDEX)) + 1);
    }
    ctx->gpr[3] = last;
    port_frame_leave(ctx, FRAME);
}

/* =====================================================================================
 *  UDP test and the packet coalescing buffer
 * ===================================================================================== */

/* PSO3_Net_UdpSendTest (original: 0x800C744C, 64 ins): a leftover debug path.  Packs two 8-byte records at
 * 0x804506E8 / 0x804506F0, builds the "game start" structure in the frame (0x1184 bytes, zeroed): local and host
 * player slots at +0x104/+0x105 (bytes), two address records with the strings "UDPTEST-1" / "UDPTEST-2" and
 * the magic ids 0x013158B7 / 0x013158B8, then sends it with Net_Cmd_GameStart, deletes the children of the
 * TObject root (r13-0x5538), calls a nop with 1 - local slot and destroys the array.  No result.
 * Host-side effect: Net_Cmd_GameStart sends a packet. */
void port_Net_UdpSendTest(CPUState* ctx) {
    enum { FRAME = 0x1190, REC = 8, GS_E0_FLAG = 0x8e, GS_E0_ID = 0x90, GS_E0_ADDR = 0x94, GS_E0_SLOT = 0x98, GS_E0_NAME = 0x9c,
           GS_E1_FLAG = 0xae, GS_E1_ID = 0xb0, GS_E1_ADDR = 0xb4, GS_E1_SLOT = 0xb8, GS_E1_NAME = 0xbc,
           GS_LOCAL_SLOT = 0x10c, GS_HOST_SLOT = 0x10d, GS_SLOT_PAD = 0x10e };
    const u32 sp = port_frame_enter(ctx, FRAME);

    guest_call(ctx, K_Record_PackBE32, K_UdpTestRec);
    guest_call(ctx, K_Record_PackBE32, K_UdpTestRec + 8);
    guest_call(ctx, K_ConstructArray_Thunk4, sp + REC);
    guest_call(ctx, K_memset, sp + REC, 0, 0x1184);
    const u32 local = g_u32(ctx, SMALL_DATA(SD_LOCAL_PLAYER));
    const u32 host  = g_u32(ctx, SMALL_DATA(SD_HOST_PLAYER));
    const u32 rec_w = g_u32(ctx, K_UdpTestRec + 4);
    g_w8(ctx, sp + GS_LOCAL_SLOT, local);
    g_w8(ctx, sp + GS_HOST_SLOT, host);
    g_w8(ctx, sp + GS_SLOT_PAD, 0);
    g_w16(ctx, sp + GS_E0_FLAG, 1);
    g_w32(ctx, sp + GS_E0_ID, 0x013158b7u);
    g_w32(ctx, sp + GS_E0_ADDR, rec_w);
    g_w32(ctx, sp + GS_E0_SLOT, 0);
    guest_call(ctx, K_strcpy, sp + GS_E0_NAME, K_Str_UdpTest1);

    const u32 rec_w2 = g_u32(ctx, K_UdpTestRec + UDPREC_B_WORD);
    g_w16(ctx, sp + GS_E1_FLAG, 1);
    g_w32(ctx, sp + GS_E1_ID, 0x013158b8u);
    g_w32(ctx, sp + GS_E1_ADDR, rec_w2);
    g_w32(ctx, sp + GS_E1_SLOT, 1);
    guest_call(ctx, K_strcpy, sp + GS_E1_NAME, K_Str_UdpTest2);

    guest_call(ctx, K_Net_Cmd_GameStart, sp + REC);
    guest_call(ctx, K_TObject_DeleteChildren, g_u32(ctx, SMALL_DATA(SD_TOBJECT_ROOT)));
    guest_call(ctx, K_Stub_Nop_EO, 1u - g_u32(ctx, SMALL_DATA(SD_LOCAL_PLAYER)));
    ctx->gpr[3] = guest_call(ctx, K_Array_DestroyAndFreeE, sp + REC, (u32)-1);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_Net_FlushSendBuf(link) (original: 0x800C8E6C, 23 ins): when the buffer at link+0x28BC holds bytes
 * (count at link+0x28B8 > 0) rounds the count up to a multiple of 4 and calls the link's vtable slot 0x28
 * with (link, buffer, count) -- the link's raw send.  Host-side effect: sends data. */
void port_Net_FlushSendBuf(CPUState* ctx) {
    enum { FRAME = 0x10 };
    const u32 link = ctx->gpr[3];
    port_frame_enter(ctx, FRAME);
    const s32 fill = g_s32(ctx, link + LNK_RECV_FILL);
    if (fill > 0) {
        if ((fill & 3) != 0) {
            g_w32(ctx, link + LNK_RECV_FILL, (u32)fill + 3);
            g_w32(ctx, link + LNK_RECV_FILL, g_u32(ctx, link + LNK_RECV_FILL) & ~3u);
        }
        const u32 fn = g_u32(ctx, g_u32(ctx, link + LNK_VTABLE) + VT_SEND);
        ctx->gpr[3] = guest_call(ctx, fn, link, link + LNK_RECV_BUF, g_u32(ctx, link + LNK_RECV_FILL));
    }
    port_frame_leave(ctx, FRAME);
}

/* PSO3_Net_AppendToRecvBuf(link, pkt) (original: 0x800C8EC8, 32 ins): appends a packet (size in 32-bit words
 * in byte 1) to the coalescing buffer at link+0x28BC.  When it would not fit (fill + bytes > 0x5B4) the
 * buffer is first flushed with Net_FlushSendBuf and cleared (fill = 0).  Then the bytes are copied one at a
 * time, bumping the fill count.  Host-side effect: may send the previous contents. */
void port_Net_AppendToRecvBuf(CPUState* ctx) {
    enum { FRAME = 0x20, BUF_MAX = 0x5b4 };
    const u32 link = ctx->gpr[3];
    const u32 pkt = ctx->gpr[4];
    port_frame_enter(ctx, FRAME);
    const u32 bytes = g_u8(ctx, pkt + 1) << 2;
    u32 r3 = link;
    if ((s32)(g_u32(ctx, link + LNK_RECV_FILL) + bytes) > BUF_MAX) {
        guest_call(ctx, K_Net_FlushSendBuf, link);
        r3 = guest_call(ctx, K_Object_Clear28b8, link);
    }
    for (u32 i = 0; i < bytes; i++) {
        const u32 fill = g_u32(ctx, link + LNK_RECV_FILL);
        const u32 b = g_u8(ctx, pkt + i);
        r3 = fill + 1;
        g_w32(ctx, link + LNK_RECV_FILL, fill + 1);
        g_w8(ctx, link + LNK_RECV_BUF + fill, b);
    }
    ctx->gpr[3] = r3;
    port_frame_leave(ctx, FRAME);
}
