/* nksnd3.c - net: client-to-server packet senders of the TNetClient object (guest object in
 * r3; vtable at +0x18, send slot at vtable+0x28 = send(self, buf, len); connected flag at +0x3910).
 * Packet header: byte 0 = command id, byte 1 = flag/sub-command, halfword 2 = total length (the
 * ByteSwap* helpers then swap it to wire order). See pso_ep3_network.md / pso_ep3_protocol.txt.
 * See port.h for the rules of a port.
 *
 * Note: the original's `crclr cr1eq` before each sprintf (no float varargs) is not reproduced. */

#include "port.h"

#include "layout.h"

enum {
    NET_VTABLE    = 0x18,      /* object -> vtable */
    NET_VT_SEND   = 0x28,      /* vtable slot: send(self, buf, len) */
    NET_CONNECTED = 0x3910,    /* non-zero while the connection is up */
    NET_LOGIN_TAG = 0x38F8,    /* 8-byte guild-card/tag block copied into the login packet */
    NET_LOGIN_VER = 0x3908,    /* u16 version word of the login packet */
    NET_LOGIN_SUB = 0x3930,    /* login sub-command byte (stored by Snd04) */
    NET_LOGIN_B11 = 0x3934,    /* word whose low byte goes to login packet byte +0x11 */
    NET_LOGIN_S1  = 0x5F16,    /* 16-byte string 1 of the login packet */
    NET_LOGIN_S2  = 0x5F46,    /* 16-byte string 2 of the login packet */
    NET_LOBBY_TBL = 0x4BA8,    /* table of 12-byte lobby entries (Snd84) */
    NET_MAIL_TAG  = 0x3900     /* 8-byte guild-card block of the local player */
};

/* Packet layout shared by the senders (header: byte 0 command, byte 1 flag, halfword 2 length). */
enum {
    PKT_FLAG = 1,              /* flag / sub-command byte */
    PKT_LEN  = 2,              /* u16 total length */
    PKT_BODY = 4               /* first byte after the 4-byte header */
};

/* Packet command ids sent by this file. */
enum {
    CMD_DISCONNECT = 0x05,
    CMD_CHAT       = 0x06,
    CMD_MENU_INFO  = 0x09,
    CMD_MENU_SEL   = 0x10,
    CMD_GUILDCARD_SEARCH = 0x40,
    CMD_CHANGE_LOBBY = 0x84
};

/* Sizes of the chunked 0x6D send and the chat/mail records. */
enum {
    NET_CHUNK_SIZE = 0x5B4,    /* bytes per network chunk of the large game command */
    LOGIN_PKT_SIZE = 0x34      /* login packet length */
};

/* Offsets inside the packets / records built by the senders below. */
enum {
    PKT_WORD       = 0xC,      /* guild card search: trailing word */
    PKT_SEL_STR1   = 0xC,      /* menu selection: string 1 */
    PKT_SEL_STR2   = 0x1C,     /* menu selection: string 2 */
    PKT_CHAT_TEXT  = 0xC,      /* chat: text (after the optional stage flag byte) */
    PKT_LOGIN_VER  = 0xC,      /* login: version word */
    PKT_LOGIN_B11  = 0x11,     /* login: byte from NET_LOGIN_B11 */
    PKT_LOGIN_S1   = 0x14,     /* login: string 1 */
    PKT_LOGIN_S2   = 0x24,     /* login: string 2 */
    MENU_ITEM_TYPE = 0x1B,     /* menu item: low 2 bits = selection layout */
    MAIL_NAME      = 0xC,      /* simple-mail record: sender name */
    MAIL_NUM       = 0x1C,     /* simple-mail record: number */
    MAIL_NAME_TERM = 0x23,     /* terminator byte of the name */
    MAIL_TEXT      = 0x20,     /* simple-mail record: text */
    MAIL_TEXT_TERM = 0xCB,     /* terminator byte of the text */
    NETOBJ_FLAGS   = 0x1D      /* blocked-senders object: flag byte (bit 0x02 = send pending) */
};

/* Local packet slot at the start of most sender frames. */
enum { STK_PKT = 8, STK_WRAP_PKT = 0x88 /* packet buffer of the wrapped senders */,
       STK_SEL_STR1 = 0x30, STK_SEL_STR2 = 0x14, STK_SEL_BOTH = 0x4C /* menu selection slots */ };

/* the global net-client object pointer: lwz -0x59b0(r13) */
#define G_NET (g_u32(ctx, G_NET_OBJECT))
#define G_TRADE_FLAGS G_TRADE_FLAGS_8057D1D0      /* u16 trade flag bits */

static const u32 K_Memset   = SDK_memset;
static const u32 K_Memmove  = SDK_memmove;
static const u32 K_Sprintf  = SDK_sprintf;
static const u32 K_Strncpy  = SDK_strncpy;
static const u32 K_Strlen   = SDK_strlen;
static const u32 K_Copy8    = PSO3_Copy8Bytes;
static const u32 K_Copy2WordsH = PSO3_Struct_Copy2WordsH;
static const u32 K_SysAlloc = PSO3_SysAlloc_8002C654;
static const u32 K_SysFree  = PSO3_SysFree_8002C634;
static const u32 K_TickNetPoll = PSO3_Frame_TickWithNetPoll;
static const u32 K_StageFlag4418 = PSO3_Battle_GetStageFlag4418;
static const u32 K_Swap_Plus2Dup = PSO3_ByteSwap16AtPlus2_Dup;
static const u32 K_Swap_At2_26   = PSO3_ByteSwap16At2_Thunk26;
static const u32 K_Swap_At2_14   = PSO3_ByteSwap16At2_Thunk14;
static const u32 K_Swap_At2U32_3  = PSO3_ByteSwapU16At2U32At4Alt3;
static const u32 K_Swap_At2U32_4  = PSO3_ByteSwapU16At2U32At4Alt4;
static const u32 K_Swap_At2U32_5  = PSO3_ByteSwapU16At2U32At4Alt5;
static const u32 K_Swap_At2U32_6  = PSO3_ByteSwapU16At2U32At4Alt6;
static const u32 K_Swap_At2U32_7  = PSO3_ByteSwapU16At2U32At4Alt7;
static const u32 K_Swap_At2U32_10 = PSO3_ByteSwapU16At2U32At4Alt10;
static const u32 K_Swap_At2And32_13 = PSO3_ByteSwap16At2And32Alt13;
static const u32 K_Swap_At2And32_15 = PSO3_ByteSwap16At2And32Alt15;
static const u32 K_Nop_Thunk   = PSO3_Nop_Thunk;
static const u32 K_Nop_Thunk2  = PSO3_Nop_Thunk2;
static const u32 K_Nop_Thunk3  = PSO3_Nop_Thunk3;
static const u32 K_Nop_Thunk4  = PSO3_Nop_Thunk4;
static const u32 K_Nop_Thunk5  = PSO3_Nop_Thunk5;
static const u32 K_Nop_Thunk6  = PSO3_Nop_Thunk6;
static const u32 K_Nop_Thunk7  = PSO3_Nop_Thunk7;
static const u32 K_Nop_Thunk9  = PSO3_Nop_Thunk9;
static const u32 K_ReleaseSub4 = PSO3_Object_ReleaseSub4;
static const u32 K_GlobalGet5d40 = PSO3_Global_Get5d40;
static const u32 K_ObjectGetAt8E = PSO3_Object_GetAt8E;
static const u32 K_Snd81_SimpleMail = PSO3_Net_Snd81_SimpleMail;
static const u32 K_Snd40_GuildCardSearch = PSO3_Net_Snd40_GuildCardSearch;
static const u32 K_SndC6_BlockedSenders_Thunk = PSO3_Net_SndC6_BlockedSenders_Thunk;
static const u32 K_SndD4_TradeCancel = PSO3_Net_SndD4_TradeCancel;
static const u32 K_SndEE_CardTradeCancel = PSO3_Net_SndEE_D4_CardTradeCancel;

/* format strings of the debug sprintf in the three data senders */
static const u32 K_FmtCardServerData = G_FMT_CARD_SERVER_DATA;
static const u32 K_FmtPsoData2       = G_FMT_PSO_DATA2;
static const u32 K_FmtPsoData        = G_FMT_PSO_DATA;

/* net->send(buf, len): the virtual call through vtable slot 0x28 */
static void nk_send(CPUState* ctx, u32 self, u32 buf, u32 len) {
    guest_call(ctx, g_u32(ctx, g_u32(ctx, self + NET_VTABLE) + NET_VT_SEND), self, buf, len);
}

/* Header store used by every sender: byte 0 = command, byte 1 = flag, halfword 2 = length. */
static void nk_hdr(CPUState* ctx, u32 pkt, u32 cmd, u32 flag, u32 len) {
    g_w8(ctx, pkt, cmd);
    g_w8(ctx, pkt + PKT_FLAG, flag);
    g_w16(ctx, pkt + PKT_LEN, len);
}

/* PSO3_Net_Snd40_GuildCardSearch(self, tag8, word) (original: 0x800F54D8, 38 ins): sends packet 0x40
 * (guild card search, 0x10 bytes: +4 = 8-byte guild-card block at tag8, +0xC = word) if connected. */
void port_Net_Snd40_GuildCardSearch_nksnd3(CPUState* ctx) {
    const u32 self = ctx->gpr[3], tag8 = ctx->gpr[4], word = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x30);
    if (g_u32(ctx, self + NET_CONNECTED) != 0) {
        const u32 pkt = sp + STK_PKT;
        guest_call(ctx, K_Nop_Thunk7, pkt);
        guest_call(ctx, K_Memset, pkt, 0, 0x10);
        g_w8(ctx, pkt, CMD_GUILDCARD_SEARCH);
        g_w16(ctx, pkt + PKT_LEN, 0x10);
        guest_call(ctx, K_Copy8, pkt + PKT_BODY, tag8);
        g_w32(ctx, pkt + PKT_WORD, word);
        guest_call(ctx, K_Swap_At2And32_15, pkt);
        nk_send(ctx, self, pkt, 0x10);
    }
    port_frame_leave(ctx, 0x30);
}

/* PSO3_Net_Snd84_ChangeLobby(self, index) (original: 0x800F55E0, 36 ins): sends packet 0x84 (change
 * lobby, 0xC bytes: +4 = entry `index` of the 12-byte lobby table at self+0x4BA8) if connected. */
void port_Net_Snd84_ChangeLobby(CPUState* ctx) {
    const u32 self = ctx->gpr[3], index = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x20);
    if (g_u32(ctx, self + NET_CONNECTED) != 0) {
        const u32 pkt = sp + STK_PKT;
        guest_call(ctx, K_Nop_Thunk6, pkt);
        nk_hdr(ctx, pkt, CMD_CHANGE_LOBBY, 0, 0xC);
        guest_call(ctx, K_Copy8, pkt + PKT_BODY, self + index * 0xC + NET_LOBBY_TBL);
        guest_call(ctx, K_Swap_At2U32_7, pkt);
        nk_send(ctx, self, pkt, 0xC);
    }
    port_frame_leave(ctx, 0x20);
}

/* Shared body of the three "wrap data in a 4-byte header" senders (0xCA, 0x62, 0x60): after the
 * debug sprintf, if connected, builds [cmd, flag, u16 len+4, data...] at sp+0x88 and sends len+4. */
static void nk_send_wrapped(CPUState* ctx, u32 self, u32 sp, u32 cmd, u32 flag, u32 data, u32 len) {
    if (g_u32(ctx, self + NET_CONNECTED) != 0) {
        const u32 pkt = sp + STK_WRAP_PKT;
        const u32 total = len + 4;
        nk_hdr(ctx, pkt, cmd, flag, total);
        guest_call(ctx, K_Memmove, pkt + PKT_BODY, data, len);
        guest_call(ctx, K_Swap_At2_26, pkt);
        nk_send(ctx, self, pkt, total & 0xFFFFu);
    }
}

/* PSO3_Net_SndCardServerData(self, data, len) (original: 0x800F574C, 44 ins): sends packet 0xCA
 * (card server data, flag 0, length len+4) with `data` as body, if connected. */
void port_Net_SndCardServerData(CPUState* ctx) {
    const u32 self = ctx->gpr[3], data = ctx->gpr[4], len = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x4A0);
    guest_call(ctx, K_Sprintf, sp + STK_PKT, K_FmtCardServerData, (u32)g_s8(ctx, data), len);
    nk_send_wrapped(ctx, self, sp, 0xCA, 0, data, len);
    port_frame_leave(ctx, 0x4A0);
}

/* PSO3_Net_Snd6D_LargeGameCommand(self, flag, data, len) (original: 0x800F58AC, 68 ins): sends packet
 * 0x6D (game command, flag byte, length len+4) with `data` as body, in 0x5B4-byte chunks, each
 * preceded by a network poll tick that aborts the send if it returns non-zero. Uses a 0x8004-byte
 * SysAlloc buffer, freed at the end. The loop count comes from len, so a huge garbage len is slow. */
void port_Net_Snd6D_LargeGameCommand(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4], data = ctx->gpr[5], len = ctx->gpr[6];
    port_frame_enter(ctx, 0x20);
    if (g_u32(ctx, self + NET_CONNECTED) != 0) {
        const u32 buf = guest_call(ctx, K_SysAlloc, 0x10000u - 0x7FFCu);
        const u32 total = len + 4;
        guest_call(ctx, K_Memmove, buf + 4, data, len);
        nk_hdr(ctx, buf, 0x6D, flag, total);
        guest_call(ctx, K_Swap_At2_14, buf);
        s32 chunks = port_div((s32)total, NET_CHUNK_SIZE);
        const s32 rest = (s32)total - chunks * NET_CHUNK_SIZE;
        u32 off = 0;
        int aborted = 0;
        while (chunks > 0) {
            if (guest_call(ctx, K_TickNetPoll, self) != 0) { aborted = 1; break; }
            nk_send(ctx, self, buf + off, NET_CHUNK_SIZE);
            chunks--;
            off += NET_CHUNK_SIZE;
        }
        if (!aborted && guest_call(ctx, K_TickNetPoll, self) == 0 && rest > 0)
            nk_send(ctx, self, buf + off, (u32)rest);
        guest_call(ctx, K_SysFree, buf);
    }
    port_frame_leave(ctx, 0x20);
}

/* PSO3_Net_SndPsoData2(self, sub, data, len) (original: 0x800F59DC, 44 ins): sends packet 0x62
 * (targeted game command, flag byte = sub, length len+4) with `data` as body, if connected. */
void port_Net_SndPsoData2_nksnd3(CPUState* ctx) {
    const u32 self = ctx->gpr[3], sub = ctx->gpr[4], data = ctx->gpr[5], len = ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0x4B0);
    guest_call(ctx, K_Sprintf, sp + STK_PKT, K_FmtPsoData2, (u32)g_s8(ctx, data), len, sub);
    nk_send_wrapped(ctx, self, sp, 0x62, sub & 0xFF, data, len);
    port_frame_leave(ctx, 0x4B0);
}

/* PSO3_Net_SndPsoData(self, data, len) (original: 0x800F5A8C, 44 ins): sends packet 0x60 (game
 * command, flag 0, length len+4) with `data` as body, if connected. */
void port_Net_SndPsoData(CPUState* ctx) {
    const u32 self = ctx->gpr[3], data = ctx->gpr[4], len = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x4A0);
    guest_call(ctx, K_Sprintf, sp + STK_PKT, K_FmtPsoData, (u32)g_s8(ctx, data), len);
    nk_send_wrapped(ctx, self, sp, 0x60, 0, data, len);
    port_frame_leave(ctx, 0x4A0);
}

/* Shared body of the two header-only requests (4 bytes: command, 0, length 4). */
static void nk_send_empty(CPUState* ctx, u32 cmd) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    if (g_u32(ctx, self + NET_CONNECTED) != 0) {
        const u32 pkt = sp + STK_PKT;
        nk_hdr(ctx, pkt, cmd, 0, 4);
        guest_call(ctx, K_Swap_Plus2Dup, pkt);
        nk_send(ctx, self, pkt, 4);
    }
    port_frame_leave(ctx, 0x20);
}

/* PSO3_Net_Snd1F_InfoMenuRequest(self) (original: 0x800F5B3C, 28 ins): sends packet 0x1F (info menu
 * request, header only, 4 bytes) if connected. */
void port_Net_Snd1F_InfoMenuRequest(CPUState* ctx) { nk_send_empty(ctx, 0x1F); }

/* PSO3_Net_Snd08_GameListRequest(self) (original: 0x800F5BAC, 28 ins): sends packet 0x08 (game list
 * request, header only, 4 bytes) if connected. */
void port_Net_Snd08_GameListRequest(CPUState* ctx) { nk_send_empty(ctx, 0x08); }

/* PSO3_Net_Snd09_MenuItemInfoRequest(self, item8) (original: 0x800F5C1C, 34 ins): sends packet 0x09
 * (menu item info request, 0xC bytes: +4 = 8-byte menu/item id at item8) if connected. */
void port_Net_Snd09_MenuItemInfoRequest(CPUState* ctx) {
    const u32 self = ctx->gpr[3], item8 = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x20);
    if (g_u32(ctx, self + NET_CONNECTED) != 0) {
        const u32 pkt = sp + STK_PKT;
        guest_call(ctx, K_Nop_Thunk9, pkt);
        nk_hdr(ctx, pkt, CMD_MENU_INFO, 0, 0xC);
        guest_call(ctx, K_Copy8, pkt + PKT_BODY, item8);
        guest_call(ctx, K_Swap_At2U32_10, pkt);
        nk_send(ctx, self, pkt, 0xC);
    }
    port_frame_leave(ctx, 0x20);
}

/* Shared body of the two packet-0x10 menu selection senders. The menu item (8-byte id at item8) has
 * a type in the low 2 bits of its byte +0x1B: 0 = plain selection (0xC bytes, flag = flag0),
 * 1 = with string1 (0x1C bytes), 2 = with string2 (0x1C bytes), 3 = with both (0x2C bytes). Each
 * variant has its own scratch slot in the 0x90 frame (sp+8, +0x30, +0x14, +0x4C), its own no-op
 * constructor thunk and byte-swap helper. */
static void nk_send_menu_selection(CPUState* ctx, u32 self, u32 sp, u32 item8, u32 flag0, u32 str1, u32 str2) {
    if (g_u32(ctx, self + NET_CONNECTED) == 0) return;
    switch (g_u8(ctx, item8 + MENU_ITEM_TYPE) & 3) {
    case 0: {
        const u32 pkt = sp + STK_PKT;
        guest_call(ctx, K_Nop_Thunk9, pkt);
        nk_hdr(ctx, pkt, CMD_MENU_SEL, flag0, 0xC);
        guest_call(ctx, K_Copy8, pkt + PKT_BODY, item8);
        guest_call(ctx, K_Swap_At2U32_10, pkt);
        nk_send(ctx, self, pkt, 0xC);
        break;
    }
    case 1: {
        const u32 pkt = sp + STK_SEL_STR1;
        guest_call(ctx, K_Nop_Thunk3, pkt);
        nk_hdr(ctx, pkt, CMD_MENU_SEL, 1, 0x1C);
        guest_call(ctx, K_Copy8, pkt + PKT_BODY, item8);
        guest_call(ctx, K_Strncpy, pkt + PKT_SEL_STR1, str1, 0x10);
        guest_call(ctx, K_Swap_At2U32_4, pkt);
        nk_send(ctx, self, pkt, 0x1C);
        break;
    }
    case 2: {
        const u32 pkt = sp + STK_SEL_STR2;
        guest_call(ctx, K_Nop_Thunk4, pkt);
        nk_hdr(ctx, pkt, CMD_MENU_SEL, 2, 0x1C);
        guest_call(ctx, K_Copy8, pkt + PKT_BODY, item8);
        guest_call(ctx, K_Strncpy, pkt + PKT_SEL_STR1, str2, 0x10);
        guest_call(ctx, K_Swap_At2U32_5, pkt);
        nk_send(ctx, self, pkt, 0x1C);
        break;
    }
    default: {
        const u32 pkt = sp + STK_SEL_BOTH;
        guest_call(ctx, K_Nop_Thunk5, pkt);
        nk_hdr(ctx, pkt, CMD_MENU_SEL, 3, 0x2C);
        guest_call(ctx, K_Copy8, pkt + PKT_BODY, item8);
        guest_call(ctx, K_Strncpy, pkt + PKT_SEL_STR1, str1, 0x10);
        guest_call(ctx, K_Strncpy, pkt + PKT_SEL_STR2, str2, 0x10);
        guest_call(ctx, K_Swap_At2U32_6, pkt);
        nk_send(ctx, self, pkt, 0x2C);
        break;
    }
    }
}

/* PSO3_Net_Snd10_MenuSelectionEx(self, item8, flag0, str1, str2) (original: 0x800F5CA4, 127 ins):
 * sends packet 0x10 (menu selection) in one of four layouts chosen by item8[0x1B] & 3; flag0 is the
 * flag byte of the plain layout. */
void port_Net_Snd10_MenuSelectionEx(CPUState* ctx) {
    const u32 self = ctx->gpr[3], item8 = ctx->gpr[4], flag0 = ctx->gpr[5], s1 = ctx->gpr[6], s2 = ctx->gpr[7];
    const u32 sp = port_frame_enter(ctx, 0x90);
    nk_send_menu_selection(ctx, self, sp, item8, flag0 & 0xFF, s1, s2);
    port_frame_leave(ctx, 0x90);
}

/* PSO3_Net_SndMenuSelection(self, item8, str1, str2) (original: 0x800F5FD8, 127 ins): same as
 * Snd10_MenuSelectionEx but the plain layout always has flag 0. */
void port_Net_SndMenuSelection(CPUState* ctx) {
    const u32 self = ctx->gpr[3], item8 = ctx->gpr[4], s1 = ctx->gpr[5], s2 = ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0x90);
    nk_send_menu_selection(ctx, self, sp, item8, 0, s1, s2);
    port_frame_leave(ctx, 0x90);
}

/* PSO3_Net_Snd06_Chat(self, tag8, text) (original: 0x800F61D4, 56 ins): sends packet 0x06 (chat) if
 * connected: +4 = 8-byte guild-card block, +0xC = [stage flag byte if >0] + text; length = strlen of
 * that +0x12, rounded down to a multiple of 4. */
void port_Net_Snd06_Chat(CPUState* ctx) {
    const u32 self = ctx->gpr[3], tag8 = ctx->gpr[4], text = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x230);
    if (g_u32(ctx, self + NET_CONNECTED) != 0) {
        const u32 pkt = sp + STK_PKT;
        guest_call(ctx, K_Nop_Thunk2, pkt);
        guest_call(ctx, K_Memset, pkt, 0, 0x20C);
        g_w8(ctx, pkt, CMD_CHAT);
        g_w8(ctx, pkt + PKT_FLAG, 0);
        guest_call(ctx, K_Copy8, pkt + PKT_BODY, tag8);
        const u32 stage = guest_call(ctx, K_StageFlag4418);
        if ((s8)stage > 0) {
            g_w8(ctx, pkt + PKT_CHAT_TEXT, stage);
            guest_call(ctx, K_Strncpy, pkt + PKT_CHAT_TEXT + 1, text, 0x1FD);
        } else {
            guest_call(ctx, K_Strncpy, pkt + PKT_CHAT_TEXT, text, 0x1FE);
        }
        const u32 n = guest_call(ctx, K_Strlen, pkt + PKT_CHAT_TEXT);
        const u32 len = (n + 0x12) & 0xFFFCu;
        g_w16(ctx, pkt + PKT_LEN, len);
        guest_call(ctx, K_Swap_At2U32_3, pkt);
        nk_send(ctx, self, pkt, len);
    }
    port_frame_leave(ctx, 0x230);
}

/* PSO3_Net_Snd05_Disconnect(self) (original: 0x800F631C, 27 ins): sends packet 0x05 (disconnect,
 * header only, 4 bytes), then clears the connected flag. (Sends even if not connected.) */
void port_Net_Snd05_Disconnect(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 pkt = sp + STK_PKT;
    nk_hdr(ctx, pkt, CMD_DISCONNECT, 0, 4);
    guest_call(ctx, K_Swap_Plus2Dup, pkt);
    nk_send(ctx, self, pkt, 4);
    g_w32(ctx, self + NET_CONNECTED, 0);
    port_frame_leave(ctx, 0x20);
}

/* Shared login packet (0x34 bytes): +4 = 8-byte tag block (self+0x38F8), +0xC = u16 version
 * (self+0x3908), +0x11 = low byte of self+0x3934, +0x14 = string1 (self+0x5F16, 16 bytes),
 * +0x24 = string2 (self+0x5F46, 16 bytes). `pkt` is the local at sp+8. */
static void nk_send_login(CPUState* ctx, u32 self, u32 pkt, u32 cmd, int with_flag, u32 flag) {
    guest_call(ctx, K_ReleaseSub4, pkt);
    guest_call(ctx, K_Memset, pkt, 0, LOGIN_PKT_SIZE);
    g_w8(ctx, pkt, cmd);
    if (with_flag) g_w8(ctx, pkt + PKT_FLAG, flag);
    g_w16(ctx, pkt + PKT_LEN, LOGIN_PKT_SIZE);
    guest_call(ctx, K_Copy2WordsH, pkt + PKT_BODY, self + NET_LOGIN_TAG);
    g_w32(ctx, pkt + PKT_LOGIN_VER, g_u16(ctx, self + NET_LOGIN_VER));
    g_w8(ctx, pkt + PKT_LOGIN_B11, g_u32(ctx, self + NET_LOGIN_B11));
    guest_call(ctx, K_Strncpy, pkt + PKT_LOGIN_S1, self + NET_LOGIN_S1, 0x10);
    guest_call(ctx, K_Strncpy, pkt + PKT_LOGIN_S2, self + NET_LOGIN_S2, 0x10);
    guest_call(ctx, K_Swap_At2And32_13, pkt);
    nk_send(ctx, self, pkt, LOGIN_PKT_SIZE);
}

/* PSO3_Net_Snd04_LoginShort(self, sub) (original: 0x800F63F0, 48 ins): stores `sub` at self+0x3930
 * and sends packet 0x04 (login, flag byte = sub, 0x34 bytes) unconditionally. Returns 0. */
void port_Net_Snd04_LoginShort(CPUState* ctx) {
    const u32 self = ctx->gpr[3], sub = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x50);
    g_w32(ctx, self + NET_LOGIN_SUB, sub);
    nk_send_login(ctx, self, sp + STK_PKT, 4, 1, g_u32(ctx, self + NET_LOGIN_SUB) & 0xFF);
    port_frame_leave(ctx, 0x50);
    ctx->gpr[3] = 0;
}

/* PSO3_Net_Snd03_LoginLegacy(self) (original: 0x800F6520, 44 ins): sends packet 0x03 (legacy login,
 * flag 0, 0x34 bytes, same body as Snd04) unconditionally. */
void port_Net_Snd03_LoginLegacy(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x50);
    nk_send_login(ctx, self, sp + STK_PKT, 3, 0, 0);       /* flag byte stays 0 from the memset */
    port_frame_leave(ctx, 0x50);
}

/* PSO3_Net_Snd81_SimpleMailWithCopy(num, text) (original: 0x8012F6EC, 40 ins): if the global net
 * client exists, builds a simple-mail record (+4 = local guild-card block, +0xC = name (23 chars)
 * from global object +8, +0x1C = num, +0x20 = text (171 chars, terminated at +0xCB)) and passes it
 * to PSO3_Net_Snd81_SimpleMail (packet 0x81). */
void port_Net_Snd81_SimpleMailWithCopy_nksnd3(CPUState* ctx) {
    const u32 num = ctx->gpr[3], text = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x240);
    const u32 rec = sp + STK_PKT;
    guest_call(ctx, K_Nop_Thunk, rec);
    if (G_NET != 0) {
        const u32 g = guest_call(ctx, K_GlobalGet5d40);
        guest_call(ctx, K_Copy8, rec + 4, G_NET + NET_MAIL_TAG);
        const u32 name = guest_call(ctx, K_ObjectGetAt8E, g);
        guest_call(ctx, K_Strncpy, rec + MAIL_NAME, name, 0x17);
        g_w32(ctx, rec + MAIL_NUM, num);
        g_w8(ctx, rec + MAIL_NAME_TERM, 0);
        guest_call(ctx, K_Strncpy, rec + MAIL_TEXT, text, 0xAB);
        g_w8(ctx, rec + MAIL_TEXT_TERM, 0);
        guest_call(ctx, K_Snd81_SimpleMail, G_NET, rec);
    }
    port_frame_leave(ctx, 0x240);
}

/* PSO3_Net_Snd40AndSomething(word) (original: 0x8014D30C, 18 ins): if the global net client exists,
 * copies its 8-byte block at +0x3900 to a local and calls Snd40_GuildCardSearch(client, local, word). */
void port_Net_Snd40AndSomething_nksnd3(CPUState* ctx) {
    const u32 word = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 net = G_NET;
    if (net != 0) {
        const u32 w0 = g_u32(ctx, net + NET_MAIL_TAG), w1 = g_u32(ctx, net + NET_MAIL_TAG + 4);
        g_w32(ctx, sp + STK_PKT, w0);
        g_w32(ctx, sp + STK_PKT + 4, w1);
        guest_call(ctx, K_Snd40_GuildCardSearch, net, sp + STK_PKT, word);
    }
    port_frame_leave(ctx, 0x10);
}

/* PSO3_Net_SndC6_BlockedSenders_Thunk2(obj) (original: 0x80174F34, 17 ins): if bit 0x02 of
 * obj[0x1D] is set, sends the blocked-senders packet 0xC6 (through the thunk) and clears the bit. */
void port_Net_SndC6_BlockedSenders_Thunk2(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    if ((g_u8(ctx, obj + NETOBJ_FLAGS) & 0x02u) != 0) {
        guest_call(ctx, K_SndC6_BlockedSenders_Thunk);
        g_w8(ctx, obj + NETOBJ_FLAGS, g_u8(ctx, obj + NETOBJ_FLAGS) & ~0x02u);
    }
    port_frame_leave(ctx, 0x10);
}

/* PSO3_Net_SndD4_TradeCancel_Thunk() (original: 0x801A11A8, 15 ins): if trade flag 0x0400 is set,
 * sends the trade cancel packet 0xD4 and clears the flag. */
void port_Net_SndD4_TradeCancel_Thunk(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    if ((g_u16(ctx, G_TRADE_FLAGS) & 0x0400u) != 0) {
        guest_call(ctx, K_SndD4_TradeCancel, G_NET);
        g_w16(ctx, G_TRADE_FLAGS, g_u16(ctx, G_TRADE_FLAGS) & ~0x0400u);
    }
    port_frame_leave(ctx, 0x10);
}

/* PSO3_Net_SndD4_TradeCancel_Thunk2(msg) (original: 0x801A15E0, 14 ins): if msg[5] == 4, sends the
 * trade cancel packet 0xD4. */
void port_Net_SndD4_TradeCancel_Thunk2(CPUState* ctx) {
    const u32 msg = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    if (g_u8(ctx, msg + 5) == 4) guest_call(ctx, K_SndD4_TradeCancel, G_NET);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_Net_SndEE_D4_TradeCancel_Thunk() (original: 0x8029AB08, 11 ins): if the global net client
 * exists, sends the card trade cancel packet (0xEE/0xD4) through it. */
void port_Net_SndEE_D4_TradeCancel_Thunk(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    if (G_NET != 0) guest_call(ctx, K_SndEE_CardTradeCancel, G_NET);
    port_frame_leave(ctx, 0x10);
}
