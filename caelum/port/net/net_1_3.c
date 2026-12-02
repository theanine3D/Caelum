/* nksnd1.c - net: client-to-server packet senders (batch snd1).
 *
 * Every sender builds one packet in a local stack buffer, byte-swaps its header fields to
 * network order with the game's swap helpers, and hands it to the connection object's "send"
 * virtual method: vtable = *(self + 0x18), send = *(vtable + 0x28), called as send(self, packet, length).
 * Packet header: u8 command id, u8 flag/sub-command, u16 total length (swapped by 0x800EFF00).
 * See pso_ep3_network.md / pso_ep3_protocol.txt. Every function here is a host-side effect: it queues a
 * network packet (the fuzzer cannot rewind that). See port.h for the rules of a port. */

#include "port.h"

#include "layout.h"

static const u32 K_Memset              = SDK_memset;
static const u32 K_Memmove             = SDK_memmove;
static const u32 K_Strncpy             = SDK_strncpy;
static const u32 K_Sprintf             = SDK_sprintf;
static const u32 K_ByteSwapHdrLen      = PSO3_ByteSwap16AtPlus2_Dup;   /* swaps the u16 total length at packet + 2 */
static const u32 K_Copy8Bytes          = PSO3_Copy8Bytes;   /* (dst, src): copies 8 bytes */
static const u32 K_StructInitFromArgs  = PSO3_Struct_InitFromArgs;   /* (dst, u16 a, u32 b): {0, 0, a, b}; leaves r3 = dst */
static const u32 K_Nop_Thunk9          = PSO3_Nop_Thunk9;   /* (p): calls an empty function on p + 4 */
static const u32 K_Nop_Thunk10         = PSO3_Nop_Thunk10;   /* same as Thunk9 */
static const u32 K_SwapU16At2U32At4_10 = PSO3_ByteSwapU16At2U32At4Alt10;
static const u32 K_SwapU16At2U32At4_11 = PSO3_ByteSwapU16At2U32At4Alt11;
static const u32 K_SwapAA              = PSO3_ByteSwap16At2And32;   /* AA packet: header, 4 halfwords, 8 words */
static const u32 K_SwapD0              = PSO3_ByteSwap16At2And16Alt8;   /* EE/D0 packet: header, 2 halfwords, 4 x (word, word) */
static const u32 K_SwapHdrThunk22      = PSO3_ByteSwap16At2_Thunk22;
static const u32 K_SwapHdrThunk26      = PSO3_ByteSwap16At2_Thunk26;
static const u32 K_FindValidRoomByGuildCard = PSO3_Lobby_FindValidRoomByGuildCard;
static const u32 K_SndC6_BlockedSenders     = PSO3_Net_SndC6_BlockedSenders;
static const u32 K_Snd05_Disconnect         = PSO3_Net_Snd05_Disconnect;

enum { CONN_VTABLE = 0x18, VT_SEND = 0x28, CONN_ONLINE = 0x3910 };
/* packet layout: u8 command, u8 flag / sub-command, u16 total length, then the body */
enum { PKT_CMD = 0, PKT_FLAG = 1, PKT_LENGTH = 2, PKT_BODY = 4 };
enum { STK_PACKET = 8 };   /* sp offset of the packet buffer in the small sender frames */
enum { STK_LOCAL_BUF = 8 };   /* sp offsets of local buffers (blocked-sender list, debug line, 8-byte records) */
enum { SLOT_LOBBY_CONN = -0x59b0 };                     /* r13 slot: the lobby connection object */

/* send(self, packet, length) through the connection's vtable */
static void conn_send(CPUState* ctx, u32 self, u32 packet, u32 length) {
    const u32 send = g_u32(ctx, g_u32(ctx, self + CONN_VTABLE) + VT_SEND);
    guest_call(ctx, send, self, packet, length);
}

/* the 4-byte header-only packets: cmd, flag, length 4 (stack frame 0x20, packet at sp + STK_PACKET);
 * some of them zero the packet with memset first */
static void send_header_only(CPUState* ctx, u32 cmd, u32 flag, int zero_first) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    if (zero_first) guest_call(ctx, K_Memset, sp + STK_PACKET, 0, 4);
    g_w8(ctx, sp + STK_PACKET + PKT_CMD, cmd);
    g_w8(ctx, sp + STK_PACKET + PKT_FLAG, flag);
    g_w16(ctx, sp + STK_PACKET + PKT_LENGTH, 4);
    guest_call(ctx, K_ByteSwapHdrLen, sp + STK_PACKET);
    conn_send(ctx, self, sp + STK_PACKET, 4);
    port_frame_leave(ctx, 0x20);
}

/* gated 4-byte packets: only sent when the connection is online (+0x3910 != 0) */
static void send_header_only_online(CPUState* ctx, u32 cmd) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    if (g_u32(ctx, self + CONN_ONLINE) != 0) {
        g_w8(ctx, sp + STK_PACKET + PKT_CMD, cmd);
        g_w8(ctx, sp + STK_PACKET + PKT_FLAG, 0);
        g_w16(ctx, sp + STK_PACKET + PKT_LENGTH, 4);
        guest_call(ctx, K_ByteSwapHdrLen, sp + STK_PACKET);
        conn_send(ctx, self, sp + STK_PACKET, 4);
    }
    port_frame_leave(ctx, 0x20);
}

/* PSO3_Net_SndC6_BlockedSenders_Thunk, 8002A014, 12 instructions: builds the guild-card list of the valid
 * room slots in a local record (FindValidRoomByGuildCard) and sends it as C6 (blocked senders) on the
 * lobby connection. No arguments. */
void port_Net_SndC6_BlockedSenders_Thunk_nksnd1(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x90);
    guest_call(ctx, K_FindValidRoomByGuildCard, sp + STK_LOCAL_BUF);
    guest_call(ctx, K_SndC6_BlockedSenders, g_u32(ctx, SMALL_DATA(SLOT_LOBBY_CONN)), sp + STK_LOCAL_BUF);
    port_frame_leave(ctx, 0x90);
}

/* PSO3_Net_Snd05_Disconnect_Thunk, 80098958, 11 instructions: if the lobby connection exists, sends
 * command 05 (disconnect) on it. No arguments. */
void port_Net_Snd05_Disconnect_Thunk(CPUState* ctx) {
    const u32 conn = g_u32(ctx, SMALL_DATA(SLOT_LOBBY_CONN));
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    if (conn != 0) guest_call(ctx, K_Snd05_Disconnect, conn);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_Net_SndKansenPsoData, 800F07E8, 44 instructions: relays a block of PSO data to the server as
 * command CB. self = connection (r3), data = source buffer (r4), size = byte count (r5).
 * Always formats a debug line with sprintf (first data byte as signed char, size) into the local frame;
 * the packet is sent only when the connection is online (+0x3910 != 0).
 * Packet: u8 0xCB, u8 0, u16 length = size + 4, then the data (memmove) at +4. Frame 0x4A0, packet at sp + 0x88. */
enum { STK_KANSEN_DEBUG = 8, STK_KANSEN_PACKET = 0x88 };   /* sp offsets in the 0x4A0 frame of SndKansenPsoData */

void port_Net_SndKansenPsoData(CPUState* ctx) {
    const u32 self = ctx->gpr[3], data = ctx->gpr[4], size = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x4A0);
    const u32 pkt = sp + STK_KANSEN_PACKET;
    guest_call(ctx, K_Sprintf, sp + STK_KANSEN_DEBUG, G_STR_SND_KANSEN_PSO_DATA_PCT_D_PCT_D, (u32)g_s8(ctx, data), size);
    if (g_u32(ctx, self + CONN_ONLINE) != 0) {
        const u32 length = (size + 4) & 0xFFFFu;
        g_w8(ctx, pkt, 0xCB);
        g_w8(ctx, pkt + PKT_FLAG, 0);
        g_w16(ctx, pkt + PKT_LENGTH, size + 4);
        guest_call(ctx, K_Memmove, pkt + PKT_BODY, data, size);
        guest_call(ctx, K_SwapHdrThunk26, pkt);
        conn_send(ctx, self, pkt, length);
    }
    port_frame_leave(ctx, 0x4A0);
}

/* PSO3_Net_SndB9_RelayAck, 800F0970, 25 instructions: sends command B9 (relay acknowledge), flag 0, length 4. */
void port_Net_SndB9_RelayAck(CPUState* ctx) { send_header_only(ctx, 0xB9, 0, 0); }

/* PSO3_Net_SndEF_AuctionRequest, 800F0B68, 25 instructions: sends command EF (auction request), flag 0, length 4. */
void port_Net_SndEF_AuctionRequest(CPUState* ctx) { send_header_only(ctx, 0xEF, 0, 0); }

/* PSO3_Net_SndEE_D4_CardTradeCancel, 800F0CC8, 25 instructions: sends EE sub D4 (card trade cancel), length 4. */
void port_Net_SndEE_D4_CardTradeCancel(CPUState* ctx) { send_header_only(ctx, 0xEE, 0xD4, 0); }

/* PSO3_Net_SndEE_D2_CardTradeCommitted, 800F0D2C, 25 instructions: sends EE sub D2 (card trade committed), length 4. */
void port_Net_SndEE_D2_CardTradeCommitted(CPUState* ctx) { send_header_only(ctx, 0xEE, 0xD2, 0); }

/* PSO3_Net_SndAC_QuestReady, 800F2AA0, 25 instructions: sends command AC (quest ready), flag 0, length 4. */
void port_Net_SndAC_QuestReady(CPUState* ctx) { send_header_only(ctx, 0xAC, 0, 0); }

/* PSO3_Net_SndD6_MessageBoxClosed, 800F2EA8, 25 instructions: sends command D6 (message box closed), length 4. */
void port_Net_SndD6_MessageBoxClosed(CPUState* ctx) { send_header_only(ctx, 0xD6, 0, 0); }

/* PSO3_Net_SndE6_00_RequestList, 800F22B4, 29 instructions: zeroes the packet, sends E6 sub 00 (request list), length 4. */
void port_Net_SndE6_00_RequestList(CPUState* ctx) { send_header_only(ctx, 0xE6, 0, 1); }

/* PSO3_Net_SndE2_02_CancelTournamentEntry, 800F25D4, 29 instructions: zeroes the packet, sends E2 sub 02, length 4. */
void port_Net_SndE2_02_CancelTournamentEntry(CPUState* ctx) { send_header_only(ctx, 0xE2, 2, 1); }

/* PSO3_Net_SndE2_01_TournamentEntryCheck, 800F2648, 29 instructions: zeroes the packet, sends E2 sub 01, length 4. */
void port_Net_SndE2_01_TournamentEntryCheck(CPUState* ctx) { send_header_only(ctx, 0xE2, 1, 1); }

/* PSO3_Net_SndE2_TeamList03_04, 800F26BC, 29 instructions: zeroes the packet, sends E2 with the sub-command
 * given in r4 (03 or 04, team list; stored as a byte), length 4. self = r3. */
void port_Net_SndE2_TeamList03_04(CPUState* ctx) {
    const u32 self = ctx->gpr[3], sub = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x20);
    guest_call(ctx, K_Memset, sp + STK_PACKET, 0, 4);
    g_w8(ctx, sp + STK_PACKET + PKT_CMD, 0xE2);
    g_w8(ctx, sp + STK_PACKET + PKT_FLAG, sub);
    g_w16(ctx, sp + STK_PACKET + PKT_LENGTH, 4);
    guest_call(ctx, K_ByteSwapHdrLen, sp + STK_PACKET);
    conn_send(ctx, self, sp + STK_PACKET, 4);
    port_frame_leave(ctx, 0x20);
}

/* PSO3_Net_SndE2_00_TournamentList, 800F2730, 29 instructions: zeroes the packet, sends E2 sub 00, length 4. */
void port_Net_SndE2_00_TournamentList(CPUState* ctx) { send_header_only(ctx, 0xE2, 0, 1); }

/* PSO3_Net_SndB8_RoomDataAck, 800F108C, 28 instructions: if online, sends command B8 (room data ack), length 4. */
void port_Net_SndB8_RoomDataAck(CPUState* ctx) { send_header_only_online(ctx, 0xB8); }

/* PSO3_Net_SndB7_TurnStartAck, 800F11B8, 28 instructions: if online, sends command B7 (turn start ack), length 4. */
void port_Net_SndB7_TurnStartAck(CPUState* ctx) { send_header_only_online(ctx, 0xB7); }

/* PSO3_Net_SndCardTradeList, 800F0D90, 42 instructions: sends EE sub D0 (card trade list), 0x28 bytes.
 * self = connection (r3), list = 0x28-byte record (r4) copied word by word into the packet; the header
 * is then overwritten (cmd EE, flag D0, length 0x28). Always formats a debug line with sprintf
 * (the record's halfwords at +6 and +4) at sp + 0x30. Frame 0xC0, packet at sp + STK_PACKET. */
enum { STK_TRADE_DEBUG = 0x30, TL_HALF_4 = 4, TL_HALF_6 = 6 };   /* debug-line slot; halfwords of the trade-list record printed by the debug line */

void port_Net_SndCardTradeList(CPUState* ctx) {
    const u32 self = ctx->gpr[3], list = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0xC0);
    guest_call(ctx, K_Sprintf, sp + STK_TRADE_DEBUG, G_STR_SND_CARD_TRADE_LIST_PCT_D_PCT_D, g_u16(ctx, list + TL_HALF_6), g_u16(ctx, list + TL_HALF_4));
    for (u32 i = 0; i < 10; i++) g_w32(ctx, sp + STK_PACKET + 4 * i, g_u32(ctx, list + 4 * i));
    g_w8(ctx, sp + STK_PACKET + PKT_CMD, 0xEE);
    g_w8(ctx, sp + STK_PACKET + PKT_FLAG, 0xD0);
    g_w16(ctx, sp + STK_PACKET + PKT_LENGTH, 0x28);
    guest_call(ctx, K_SwapD0, sp + STK_PACKET);
    conn_send(ctx, self, sp + STK_PACKET, 0x28);
    port_frame_leave(ctx, 0xC0);
}

/* PSO3_Net_SndEC_TeamNames, 800F125C, 54 instructions: if online, sends command EC (team names), flag 4,
 * 0x30 bytes. self = r3, name1 = r4 (16-byte string at packet +0xC), name2 = r5 (16-byte string at +0x1C),
 * r6 = byte stored at packet +0x2E. Packet +4 gets an 8-byte record (StructInitFromArgs(.., 0, 0) then
 * Copy8Bytes); +0x2C/+0x2D are 0, +0x2F is 3. Frame 0x50, packet at sp + 0x10. */
/* EC / E7 packet layout (offsets in the packet): two 16-byte names; EC also has trailing bytes */
enum { NAMES_NAME1 = 0xC, NAMES_NAME2 = 0x1C, EC_ZERO_A = 0x2C, EC_ZERO_B = 0x2D, EC_EXTRA = 0x2E, EC_TAIL = 0x2F, STK_EC_PACKET = 0x10 };

void port_Net_SndEC_TeamNames(CPUState* ctx) {
    const u32 self = ctx->gpr[3], name1 = ctx->gpr[4], name2 = ctx->gpr[5], extra = ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0x50);
    if (g_u32(ctx, self + CONN_ONLINE) != 0) {
        const u32 pkt = sp + STK_EC_PACKET;
        guest_call(ctx, K_Nop_Thunk10, pkt);
        g_w8(ctx, pkt + PKT_CMD, 0xEC);
        g_w8(ctx, pkt + PKT_FLAG, 4);
        g_w16(ctx, pkt + PKT_LENGTH, 0x30);
        const u32 rec = guest_call(ctx, K_StructInitFromArgs, sp + STK_LOCAL_BUF, 0, 0);
        guest_call(ctx, K_Copy8Bytes, pkt + PKT_BODY, rec);
        g_w8(ctx, pkt + EC_ZERO_A, 0);
        g_w8(ctx, pkt + EC_ZERO_B, 0);
        g_w8(ctx, pkt + EC_EXTRA, extra);
        g_w8(ctx, pkt + EC_TAIL, 3);
        guest_call(ctx, K_Strncpy, pkt + NAMES_NAME1, name1, 0x10);
        guest_call(ctx, K_Strncpy, pkt + NAMES_NAME2, name2, 0x10);
        guest_call(ctx, K_SwapU16At2U32At4_11, pkt);
        conn_send(ctx, self, pkt, 0x30);
    }
    port_frame_leave(ctx, 0x50);
}

/* PSO3_Net_SndE7_EntryNames, 800F211C, 45 instructions: sends command E7 (entry names), flag 0, 0x30 bytes.
 * self = r3, id = r4 (8-byte record copied to packet +4), name1 = r5 (16-byte string at +0xC),
 * name2 = r6 (16-byte string at +0x1C). The packet is zeroed first. Frame 0x50, packet at sp + STK_PACKET. */
void port_Net_SndE7_EntryNames(CPUState* ctx) {
    const u32 self = ctx->gpr[3], id = ctx->gpr[4], name1 = ctx->gpr[5], name2 = ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0x50);
    guest_call(ctx, K_Nop_Thunk10, sp + STK_PACKET);
    guest_call(ctx, K_Memset, sp + STK_PACKET, 0, 0x30);
    g_w8(ctx, sp + STK_PACKET + PKT_CMD, 0xE7);
    g_w8(ctx, sp + STK_PACKET + PKT_FLAG, 0);
    g_w16(ctx, sp + STK_PACKET + PKT_LENGTH, 0x30);
    guest_call(ctx, K_Copy8Bytes, sp + STK_PACKET + PKT_BODY, id);
    guest_call(ctx, K_Strncpy, sp + STK_PACKET + NAMES_NAME1, name1, 0x10);
    guest_call(ctx, K_Strncpy, sp + STK_PACKET + NAMES_NAME2, name2, 0x10);
    guest_call(ctx, K_SwapU16At2U32At4_11, sp + STK_PACKET);
    conn_send(ctx, self, sp + STK_PACKET, 0x30);
    port_frame_leave(ctx, 0x50);
}

/* PSO3_Net_SndE6_01_SelectEntry, 800F21D0, 31 instructions: sends E6 sub 01 (select entry), 0xC bytes.
 * self = r3, entry = r4 (8-byte record copied to packet +4). Frame 0x20, packet at sp + STK_PACKET. */
void port_Net_SndE6_01_SelectEntry(CPUState* ctx) {
    const u32 self = ctx->gpr[3], entry = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x20);
    guest_call(ctx, K_Nop_Thunk9, sp + STK_PACKET);
    g_w8(ctx, sp + STK_PACKET + PKT_CMD, 0xE6);
    g_w8(ctx, sp + STK_PACKET + PKT_FLAG, 1);
    g_w16(ctx, sp + STK_PACKET + PKT_LENGTH, 0xC);
    guest_call(ctx, K_Copy8Bytes, sp + STK_PACKET + PKT_BODY, entry);
    guest_call(ctx, K_SwapU16At2U32At4_10, sp + STK_PACKET);
    conn_send(ctx, self, sp + STK_PACKET, 0xC);
    port_frame_leave(ctx, 0x20);
}

/* AA packet layout (offsets in the packet) */
enum { AA_SIZE = 0x2C, AA_STAT_A = 4, AA_PAD = 6, AA_STAT_B = 8, AA_STAT_C = 10, AA_WORDS = 0xC };

/* PSO3_Net_SndAA_UpdateQuestStats, 800F2B88, 45 instructions: sends command AA (update quest stats), flag 0,
 * 0x2C bytes. self = r3; r4/r5/r6 = halfwords stored at packet +4, +8, +10 (+6 is 0); r7 = pointer to
 * 8 words copied to packet +0xC..+0x2B. The packet is zeroed first. Frame 0x50, packet at sp + 8. */
void port_Net_SndAA_UpdateQuestStats(CPUState* ctx) {
    const u32 self = ctx->gpr[3], stat_a = ctx->gpr[4], stat_b = ctx->gpr[5], stat_c = ctx->gpr[6], words = ctx->gpr[7];
    const u32 sp = port_frame_enter(ctx, 0x50);
    /* zero the 0x2C-byte packet, then fill in the header */
    guest_call(ctx, K_Memset, sp + STK_PACKET, 0, AA_SIZE);
    g_w8(ctx, sp + STK_PACKET + PKT_CMD, 0xAA);
    g_w8(ctx, sp + STK_PACKET + PKT_FLAG, 0);
    g_w16(ctx, sp + STK_PACKET + PKT_LENGTH, AA_SIZE);
    /* the three stat halfwords (+6 stays 0) */
    g_w16(ctx, sp + STK_PACKET + AA_STAT_A, stat_a);
    g_w16(ctx, sp + STK_PACKET + AA_PAD, 0);
    g_w16(ctx, sp + STK_PACKET + AA_STAT_B, stat_b);
    g_w16(ctx, sp + STK_PACKET + AA_STAT_C, stat_c);
    /* copy the 8 caller words into the packet tail */
    for (u32 i = 0; i < 8; i++) g_w32(ctx, sp + STK_PACKET + AA_WORDS + 4 * i, g_u32(ctx, words + 4 * i));
    /* byte-swap to network order and send */
    guest_call(ctx, K_SwapAA, sp + STK_PACKET);
    conn_send(ctx, self, sp + STK_PACKET, AA_SIZE);
    port_frame_leave(ctx, 0x50);
}

enum { GBA_SIZE = 0x14 };   /* D7 packet size: header + 16-byte file name */

/* PSO3_Net_SndD7_GbaFileRequest, 800F2DEC, 39 instructions: sends command D7 (GBA file request), 0x14 bytes.
 * self = r3, flag = r4 (byte at packet +1), name = r5 (16-byte file name at +4). The packet is zeroed first.
 * The original copies the name twice (same destination): kept. Frame 0x30, packet at sp + 8. */
void port_Net_SndD7_GbaFileRequest(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4], name = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x30);
    /* zero the 0x14-byte packet, then fill in the header */
    guest_call(ctx, K_Memset, sp + STK_PACKET, 0, GBA_SIZE);
    g_w8(ctx, sp + STK_PACKET + PKT_CMD, 0xD7);
    /* file name goes at packet +4 (copied twice, as the original does) */
    guest_call(ctx, K_Strncpy, sp + STK_PACKET + PKT_BODY, name, 0x10);
    g_w8(ctx, sp + STK_PACKET + PKT_FLAG, flag);
    g_w16(ctx, sp + STK_PACKET + PKT_LENGTH, GBA_SIZE);
    guest_call(ctx, K_Strncpy, sp + STK_PACKET + PKT_BODY, name, 0x10);
    /* byte-swap the header and send */
    guest_call(ctx, K_SwapHdrThunk22, sp + STK_PACKET);
    conn_send(ctx, self, sp + STK_PACKET, GBA_SIZE);
    port_frame_leave(ctx, 0x30);
}
