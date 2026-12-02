/* nkrcv2.c - server-packet receive handlers (NetRcv_<id>_*) of the lobby protocol object.
 *
 * Every handler is called as handler(this, packet): `this` (r3) is the protocol/session object, `packet` (r4)
 * the received packet {u8 cmd, u8 flag, u16 size, body...}. A handler copies the packet into a local record on
 * its own stack frame, byte-swaps the fields (the wire is little-endian), and hands the record to a client
 * callback that NetSession_Ctor installed in the object at this+0xDC10..this+0xDD34 (a null callback is
 * skipped). Some handlers also answer the server through the object's vtable (slot 0x28 = send(buf, size),
 * slot 0x1C = disconnect). See pso_ep3_protocol.txt. */

#include "port.h"

/* ---- game functions called ---- */
static const u32 K_memset                = SDK_memset;
static const u32 K_strcmp                = SDK_strcmp;
static const u32 K_strncpy               = SDK_strncpy;
static const u32 K_Object_Set834AndUpdate = PSO3_Object_Set834AndUpdate;
static const u32 K_ByteSwap16AtPlus2     = PSO3_ByteSwap16AtPlus2_Dup;   /* swaps the packet size halfword at +2 */
static const u32 K_ByteSwap16At2And32Alt20 = PSO3_ByteSwap16At2And32Alt20; /* + u32 at +0x44, +0x48 */
static const u32 K_ByteSwap16At2_Thunk16 = PSO3_ByteSwap16At2_Thunk16;
static const u32 K_ByteSwap16At2_Thunk25 = PSO3_ByteSwap16At2_Thunk25;
static const u32 K_ByteSwap16At2_Thunk15 = PSO3_ByteSwap16At2_Thunk15;
static const u32 K_ByteSwap16At2_Thunk14 = PSO3_ByteSwap16At2_Thunk14;
static const u32 K_ByteSwap16At2_Thunk26 = PSO3_ByteSwap16At2_Thunk26;
static const u32 K_ByteSwap16At2_Thunk13 = PSO3_ByteSwap16At2_Thunk13;
static const u32 K_ByteSwap16At2_Thunk2  = PSO3_ByteSwap16At2_Thunk2;
static const u32 K_ByteSwap16At2_Thunk3  = PSO3_ByteSwap16At2_Thunk3;
static const u32 K_ByteSwap16At2_Thunk7  = PSO3_ByteSwap16At2_Thunk7;
static const u32 K_ByteSwap16At2_Thunk   = PSO3_ByteSwap16At2_Thunk;
static const u32 K_ByteSwap16At2_Thunk22 = PSO3_ByteSwap16At2_Thunk22;
static const u32 K_ByteSwap16At2And32Alt12 = PSO3_ByteSwap16At2And32Alt12;
static const u32 K_ByteSwap16At2And32Alt14 = PSO3_ByteSwap16At2And32Alt14;
static const u32 K_ByteSwap16At2And32Alt17 = PSO3_ByteSwap16At2And32Alt17;
static const u32 K_ByteSwap16At2And32Alt21 = PSO3_ByteSwap16At2And32Alt21;
static const u32 K_ByteSwap16At2And32Alt22 = PSO3_ByteSwap16At2And32Alt22;
static const u32 K_ByteSwapU16At2U32At4Alt3 = PSO3_ByteSwapU16At2U32At4Alt3;
static const u32 K_ByteSwapU16At2U32At4Alt  = PSO3_ByteSwapU16At2U32At4Alt;
static const u32 K_ByteSwapMultiAlt      = PSO3_ByteSwapMultiAlt;
static const u32 K_Rec8_Copy_b_Thunk13   = PSO3_Rec8_Copy_b_Thunk13;
static const u32 K_Rec8_Copy_b_Thunk3    = PSO3_Rec8_Copy_b_Thunk3;
static const u32 K_Rec8_Copy_b_Thunk2    = PSO3_Rec8_Copy_b_Thunk2;
static const u32 K_Rec8_Copy_b_Thunk12   = PSO3_Rec8_Copy_b_Thunk12;
static const u32 K_Rec8_CopyAndCopy      = PSO3_Rec8_CopyAndCopy;
static const u32 K_Rec8_Copy_bViaThunk17 = PSO3_Rec8_Copy_bViaThunk17;
static const u32 K_Rec8_Copy_bViaThunk2  = PSO3_Rec8_Copy_bViaThunk2;
static const u32 K_Struct94_Copy         = PSO3_Struct94_Copy;
static const u32 K_Struct_Copy3Words     = PSO3_Struct_Copy3Words;
static const u32 K_Struct1c_CopyPacked   = PSO3_Struct1c_CopyPacked;
static const u32 K_Struct_Copy8AndSetup  = PSO3_Struct_Copy8AndSetup;
static const u32 K_Copy8Bytes            = PSO3_Copy8Bytes;
static const u32 K_Struct20_CopyRows     = PSO3_Struct20_CopyRows;
static const u32 K_LobbyRec_CopyToSlotA  = PSO3_LobbyRec_CopyToSlotA;
static const u32 K_Array_DestroyAndFreeB = PSO3_Array_DestroyAndFreeB;
static const u32 K_Obj_SetU32LE1C_Thunk  = PSO3_Obj_SetU32LE1C_Thunk;
static const u32 K_Net_RcvPsoDataBuf     = PSO3_Net_RcvPsoDataBuf;

/* ---- protocol object fields (offsets from `this`) ---- */
enum {
    OBJ_VTABLE        = 0x18,     /* vtable pointer */
    VT_DISCONNECT     = 0x1C,     /* vtable slot: disconnect(this) */
    VT_SEND           = 0x28,     /* vtable slot: send(this, buf, size) */
    OBJ_CALLBACK_BASE = 0x10000,  /* callbacks are at this + 0x10000 + (negative offset) */
    OBJ_FLAG_SECURITY = 0x3900,   /* 8 bytes: guild-card security data (cmd 04) */
    OBJ_KEY_30BC      = 0x30bc,   /* key stored from cmd 91 (word at record+0x44) */
    OBJ_KEY_2884      = 0x2884,   /* key stored from cmd 91 (word at record+0x48) */
    OBJ_FLAG_2A       = 0x2a,     /* byte set to 1 by cmd 19 */
    OBJ_FLAG_390C     = 0x390c,   /* flag from cmd 03 */
    OBJ_STATE_3910    = 0x3910,   /* cleared on disconnect, set by cmd 04 */
    OBJ_STATE_3914    = 0x3914,   /* set to 1 when a lobby is joined */
    OBJ_COUNT_3920    = 0x3920,   /* entry count of the last list packet */
    OBJ_COUNT_3928    = 0x3928,   /* entry count of the lobby list */
    OBJ_CONNECTED     = 0x38f4,   /* session-open flag */
    OBJ_STATE_6008    = 0x6008,
    OBJ_STATE_600C    = 0x600c,
    OBJ_CRYPT_NAME_A  = 0x5ef4,   /* 16-byte name strings answered in cmd 91 */
    OBJ_CRYPT_NAME_B  = 0x5f05,
    OBJ_SERIAL_REC    = 0x5fe8,   /* 0x20-byte security record (cmd 04) */
    OBJ_QUEST_ENTRIES = 0x4ca4,   /* download quest menu entries, 0x98 bytes each */
    OBJ_LOBBY_ENTRIES = 0x4ba8,   /* lobby list entries, 12 bytes each */
    OBJ_MENU_ENTRIES  = 0x3da8    /* menu / game list entries, 0x1c bytes each */
};

/* Stack slots shared by the handlers (offsets from the frame pointer `sp`). */
enum {
    STK_RECORD      = 8,   /* local copy of the packet: {u8 cmd, u8 flag, u16 size, body...} (the ack buffer in file handlers) */
    STK_RECORD_FLAG = 9,   /* record byte 1: flag / entry count */
    STK_RECORD_SIZE = 0xa, /* record halfword at +2: packet size */
    STK_BODY        = 0xc, /* record+4: first body byte; STK_BODY_n = STK_BODY + n */
    STK_BODY_1      = 0xd,
    STK_BODY_2      = 0xe,
    STK_BODY_3      = 0xf,
    STK_BODY_4      = 0x10,
    STK_BODY_5      = 0x11,
    STK_BODY_6      = 0x12,
    STK_BODY_8      = 0x14,
    STK_BODY_C      = 0x18,
    STK_FILE_COPY      = 0x1c, /* file handlers: the swapped copy of the packet (cmd, flag, size, 16-byte name...) */
    STK_FILE_COPY_FLAG = 0x1d, /* its flag byte */
    STK_CMD91          = 0x30, /* cmd 91: copy of the 76-byte packet */
    STK_CMD91_NAME     = 0x34, /* its server name string */
    STK_CMD91_KEY_A    = 0x74, /* word at +0x44 */
    STK_CMD91_KEY_B    = 0x78, /* word at +0x48 */
    STK_CMD91_NAME_B   = 0x1d, /* cmd 91 reply: second 16-byte string */
    MENU_REC_ENTRIES   = 0x20  /* menu-list record: first 0x1c-byte entry */
};

/* The client callbacks: negative offsets from this + 0x10000. */
enum {
    CB_MESSAGE_BOX       = -0x23d8,  /* cmd 01 */
    CB_SET_FLAG          = -0x23ec,  /* cmd 03 */
    CB_SET_SECURITY      = -0x23e8,  /* cmd 04 */
    CB_CLOSE_SESSION     = -0x23e4,  /* cmd 05 */
    CB_CHAT              = -0x23d4,  /* cmd 06 */
    CB_MENU_LIST         = -0x23e0,  /* cmd 07 / A0 / A1 */
    CB_GAME_LIST         = -0x23dc,  /* cmd 08 */
    CB_INFO_MESSAGE      = -0x23d0,  /* cmd 11 */
    CB_WRITE_QUEST_FILE  = -0x2360,  /* cmd 13 */
    CB_LARGE_MESSAGE_BOX = -0x23cc,  /* cmd 1A */
    CB_INFO_MENU         = -0x2348,  /* cmd 1F */
    CB_GUILDCARD_RESULT  = -0x2388,  /* cmd 41 */
    CB_OPEN_QUEST_FILE   = -0x2364,  /* cmd 44 */
    CB_ADD_PLAYER_GAME   = -0x23ac,  /* cmd 65 */
    CB_PLAYER_LEFT_GAME  = -0x23a8,  /* cmd 66 */
    CB_JOIN_LOBBY        = -0x23b8,  /* cmd 67 */
    CB_ADD_PLAYER_LOBBY  = -0x23a4,  /* cmd 68 */
    CB_PLAYER_LEFT_LOBBY = -0x23a0,  /* cmd 69 */
    CB_IGNORED           = -0x23b4,  /* cmd 80 */
    CB_SIMPLE_MAIL       = -0x238c,  /* cmd 81 */
    CB_QUEST_MENU        = -0x236c,  /* cmd A2 */
    CB_QUEST_INFO        = -0x2368,  /* cmd A3 */
    CB_DL_QUEST_MENU     = -0x235c,  /* cmd A4 */
    CB_DL_QUEST_INFO     = -0x2358,  /* cmd A5 */
    CB_OPEN_DL_FILE      = -0x2354,  /* cmd A6 */
    CB_WRITE_DL_FILE     = -0x2350,  /* cmd A7 */
    CB_TEXT_MESSAGE      = -0x2344   /* cmd B0 */
};

/* the callback pointer stored in the object, 0 when not installed */
static u32 callback(CPUState* ctx, u32 self, s32 off) {
    return g_u32(ctx, self + (u32)OBJ_CALLBACK_BASE + (u32)off);
}

/* copy `bytes` (a multiple of 4) of guest memory, word by word in ascending order (the original's lwz/stw loops) */
static void copy_words(CPUState* ctx, u32 dst, u32 src, u32 bytes) {
    for (u32 i = 0; i < bytes; i += 4) g_w32(ctx, dst + i, g_u32(ctx, src + i));
}

/* vtable slot `slot` of the protocol object */
static u32 vtable_fn(CPUState* ctx, u32 self, u32 slot) {
    return g_u32(ctx, g_u32(ctx, self + OBJ_VTABLE) + slot);
}

/* Shared body of the "copy record, swap, optional callback(record)" handlers (01, 11-like, A2, 81, 41, B0). */
static void rcv_record_cb(CPUState* ctx, u32 frame, u32 copy_fn, u32 swap_fn, s32 cb_off, u32 cb_arg_off) {
    const u32 self = ctx->gpr[3], pkt = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, frame);
    guest_call(ctx, copy_fn, sp + STK_RECORD, pkt);
    guest_call(ctx, swap_fn, sp + STK_RECORD);
    const u32 cb = callback(ctx, self, cb_off);
    if (cb) guest_call(ctx, cb, sp + cb_arg_off);
    port_frame_leave(ctx, frame);
}

/* Shared body of the quest-info handlers: copy 292 bytes, swap, callback(record). */
static void rcv_copy292_cb(CPUState* ctx, s32 cb_off) {
    const u32 self = ctx->gpr[3], pkt = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x140);
    copy_words(ctx, sp + STK_RECORD, pkt, 292);
    guest_call(ctx, K_ByteSwap16At2_Thunk13, sp + STK_RECORD);
    const u32 cb = callback(ctx, self, cb_off);
    if (cb) guest_call(ctx, cb, sp + STK_RECORD);
    port_frame_leave(ctx, 0x140);
}

/* Shared body of the 8-byte player-left handlers (cmd 66, 69): copy the 8-byte packet, swap, callback with the
 * signed bytes at +0xC.. of the record. */
static void rcv_small_player(CPUState* ctx, u32 swap_fn, s32 cb_off, int nbytes) {
    const u32 self = ctx->gpr[3], pkt = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x20);
    g_w32(ctx, sp + STK_RECORD, g_u32(ctx, pkt));
    g_w32(ctx, sp + STK_BODY, g_u32(ctx, pkt + 4));
    guest_call(ctx, swap_fn, sp + STK_RECORD);
    const u32 cb = callback(ctx, self, cb_off);
    if (cb) {
        if (nbytes == 2) guest_call(ctx, cb, (u32)g_s8(ctx, sp + STK_BODY), (u32)g_s8(ctx, sp + STK_BODY_1));
        else guest_call(ctx, cb, (u32)g_s8(ctx, sp + STK_BODY), (u32)g_s8(ctx, sp + STK_BODY_1), (u32)g_s8(ctx, sp + STK_BODY_2));
    }
    port_frame_leave(ctx, 0x20);
}

/* Shared body of the file-transfer handlers (13, A7, A6, 44): copy the packet, swap it, call the callback
 * (record), then send a 0x14-byte acknowledgement {cmd/flag copied from the packet, size 0x14, 16-byte file name}. */
static void rcv_file_cmd(CPUState* ctx, u32 frame, u32 bytes, u32 swap_fn, u32 name_off, s32 cb_off) {
    const u32 self = ctx->gpr[3], pkt = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, frame);
    copy_words(ctx, sp + STK_FILE_COPY, pkt, bytes);
    guest_call(ctx, swap_fn, sp + STK_FILE_COPY);
    g_w8(ctx, sp + STK_RECORD, g_u8(ctx, sp + STK_FILE_COPY));
    g_w8(ctx, sp + STK_RECORD_FLAG, g_u8(ctx, sp + STK_FILE_COPY_FLAG));
    g_w16(ctx, sp + STK_RECORD_SIZE, 0x14);
    guest_call(ctx, K_strncpy, sp + STK_BODY, sp + name_off, 0x10);
    guest_call(ctx, K_ByteSwap16At2_Thunk22, sp + STK_RECORD);
    const u32 cb = callback(ctx, self, cb_off);
    if (cb) guest_call(ctx, cb, sp + STK_FILE_COPY);
    guest_call(ctx, vtable_fn(ctx, self, VT_SEND), self, sp + STK_RECORD, 0x14);
    port_frame_leave(ctx, frame);
}

/* Shared body of the menu-list handlers (07/A0/A1, 08, 1F): up to 64 entries of 0x1c bytes. */
static void rcv_menu_list(CPUState* ctx, s32 cb_off) {
    const u32 self = ctx->gpr[3], pkt = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x740);
    guest_call(ctx, K_Rec8_Copy_bViaThunk17, sp + STK_RECORD, pkt);
    guest_call(ctx, K_ByteSwap16At2_Thunk, sp + STK_RECORD);
    g_w32(ctx, self + OBJ_COUNT_3920, g_u8(ctx, sp + STK_RECORD_FLAG));
    s32 i = 0;
    u32 off = 0;
    while (i < g_s32(ctx, self + OBJ_COUNT_3920)) {
        guest_call(ctx, K_Struct1c_CopyPacked, self + OBJ_MENU_ENTRIES + off, sp + STK_RECORD + off + MENU_REC_ENTRIES);
        i++;
        off += 0x1c;
    }
    const u32 cb = callback(ctx, self, cb_off);
    if (cb) guest_call(ctx, cb, g_u32(ctx, self + OBJ_COUNT_3920), self + OBJ_MENU_ENTRIES, sp + STK_BODY);
    port_frame_leave(ctx, 0x740);
}

/* ===================================================================== */

/* 0x800F5064 PSO3_NetRcv_91_Cmd91 (67 insns). Cmd 0x91: the server sends a 76-byte record containing a
 * name string; if it equals the client's expected name (r13-0x7a64), the two 32-bit keys at +0x44/+0x48 are
 * stored into the object (this+0x30bc, this+0x2884), the session is marked open and a 0x28-byte reply
 * {cmd 0x90, size 0x28, two 16-byte strings from this+0x5ef4 / this+0x5f05} is sent. Otherwise the session is
 * disconnected (vtable slot 0x1C). */
void port_NetRcv_91_Cmd91(CPUState* ctx) {
    const u32 self = ctx->gpr[3], pkt = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x90);
    copy_words(ctx, sp + STK_CMD91, pkt, 76);
    guest_call(ctx, K_ByteSwap16At2And32Alt20, sp + 0x30);
    if (guest_call(ctx, K_strcmp, g_u32(ctx, G_PTR_STR_DC_PORT_MAP_BANNER), sp + STK_CMD91_NAME) == 0) {
        guest_call(ctx, K_Object_Set834AndUpdate, self + OBJ_KEY_30BC, g_u32(ctx, sp + STK_CMD91_KEY_A));
        guest_call(ctx, K_Object_Set834AndUpdate, self + OBJ_KEY_2884, g_u32(ctx, sp + STK_CMD91_KEY_B));
        g_w32(ctx, self + OBJ_CONNECTED, 1);
        guest_call(ctx, K_memset, sp + STK_RECORD, 0, 0x28);
        g_w8(ctx, sp + STK_RECORD, 0x90);
        g_w16(ctx, sp + STK_RECORD_SIZE, 0x28);
        guest_call(ctx, K_strncpy, sp + STK_BODY, self + OBJ_CRYPT_NAME_A, 0x10);
        guest_call(ctx, K_strncpy, sp + STK_CMD91_NAME_B, self + OBJ_CRYPT_NAME_B, 0x10);
        guest_call(ctx, K_ByteSwap16At2_Thunk16, sp + STK_RECORD);
        guest_call(ctx, vtable_fn(ctx, self, VT_SEND), self, sp + STK_RECORD, 0x28);
    } else {
        guest_call(ctx, vtable_fn(ctx, self, VT_DISCONNECT), self);
    }
    port_frame_leave(ctx, 0x90);
}

/* 0x800F5190 PSO3_NetRcv_69_PlayerLeftLobby (26 insns). Cmd 0x69: 8-byte packet; calls the client callback
 * with the signed bytes at +0xC and +0xD (client id, leader id). */
void port_NetRcv_69_PlayerLeftLobby(CPUState* ctx) { rcv_small_player(ctx, K_ByteSwap16At2_Thunk25, CB_PLAYER_LEFT_LOBBY, 2); }

/* 0x800F51F8 PSO3_NetRcv_68_AddPlayerToLobby (26 insns). Cmd 0x68: lobby record (0x32e0 bytes); callback gets
 * (record+0x10, signed byte at +0xD). The temporary record array is destroyed afterwards. */
void port_NetRcv_68_AddPlayerToLobby(CPUState* ctx) {
    const u32 pkt = ctx->gpr[4], self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x32f0);
    guest_call(ctx, K_LobbyRec_CopyToSlotA, sp + STK_RECORD, pkt);
    guest_call(ctx, K_ByteSwap16At2_Thunk3, sp + STK_RECORD);
    const u32 cb = callback(ctx, self, CB_ADD_PLAYER_LOBBY);
    if (cb) guest_call(ctx, cb, sp + STK_BODY_C, (u32)g_s8(ctx, sp + STK_BODY_1));
    guest_call(ctx, K_Array_DestroyAndFreeB, sp + STK_RECORD, 0xFFFFFFFFu);
    port_frame_leave(ctx, 0x32f0);
}

/* 0x800F53D8 PSO3_NetRcv_66_PlayerLeftGame (28 insns). Cmd 0x66: 8-byte packet; callback gets the signed bytes
 * at +0xC, +0xD, +0xE. */
void port_NetRcv_66_PlayerLeftGame(CPUState* ctx) { rcv_small_player(ctx, K_ByteSwap16At2_Thunk15, CB_PLAYER_LEFT_GAME, 3); }

/* 0x800F5468 PSO3_NetRcv_65_AddPlayerToGame (28 insns). Cmd 0x65: lobby record; callback gets (record+0x10,
 * signed bytes at +0xD and +0xE). */
void port_NetRcv_65_AddPlayerToGame(CPUState* ctx) {
    const u32 pkt = ctx->gpr[4], self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x32f0);
    guest_call(ctx, K_LobbyRec_CopyToSlotA, sp + STK_RECORD, pkt);
    guest_call(ctx, K_ByteSwap16At2_Thunk3, sp + STK_RECORD);
    const u32 cb = callback(ctx, self, CB_ADD_PLAYER_GAME);
    if (cb) guest_call(ctx, cb, sp + STK_BODY_C, (u32)g_s8(ctx, sp + STK_BODY_1), (u32)g_s8(ctx, sp + STK_BODY_2));
    guest_call(ctx, K_Array_DestroyAndFreeB, sp + STK_RECORD, 0xFFFFFFFFu);
    port_frame_leave(ctx, 0x32f0);
}

/* 0x800F65D0 PSO3_NetRcv_B0_TextMessage (21 insns). Cmd 0xB0: text message record; callback(record+0x14 = text). */
void port_NetRcv_B0_TextMessage(CPUState* ctx) {
    rcv_record_cb(ctx, 0x220, K_Rec8_CopyAndCopy, K_ByteSwapU16At2U32At4Alt3, CB_TEXT_MESSAGE, 0x14);
}

/* 0x800F6680 PSO3_NetRcv_A5_DownloadQuestInfo (30 insns). Cmd 0xA5: 292-byte quest info; callback(record). */
void port_NetRcv_A5_DownloadQuestInfo(CPUState* ctx) { rcv_copy292_cb(ctx, CB_DL_QUEST_INFO); }

/* 0x800F6718 PSO3_NetRcv_A4_DownloadQuestMenu (38 insns). Cmd 0xA4: menu of up to 30 entries of 0x98 bytes.
 * Stores the count (byte at +9) at this+0x3920, copies each entry to this+0x4ca4+0x98*i, then
 * callback(count, record). */
void port_NetRcv_A4_DownloadQuestMenu(CPUState* ctx) {
    const u32 self = ctx->gpr[3], pkt = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x11f0);
    guest_call(ctx, K_Rec8_Copy_b_Thunk13, sp + STK_RECORD, pkt);
    guest_call(ctx, K_ByteSwap16At2_Thunk2, sp + STK_RECORD);
    g_w32(ctx, self + OBJ_COUNT_3920, g_u8(ctx, sp + STK_RECORD_FLAG));
    s32 i = 0;
    u32 off = 0;
    while (i < g_s32(ctx, self + OBJ_COUNT_3920)) {
        guest_call(ctx, K_Struct94_Copy, self + OBJ_QUEST_ENTRIES + off, sp + STK_RECORD + off + 4);
        i++;
        off += 0x98;
    }
    const u32 cb = callback(ctx, self, CB_DL_QUEST_MENU);
    if (cb) guest_call(ctx, cb, g_u8(ctx, sp + STK_RECORD_FLAG), sp + STK_RECORD);
    port_frame_leave(ctx, 0x11f0);
}

/* 0x800F6964 PSO3_NetRcv_A3_QuestInfo (30 insns). Cmd 0xA3: 292-byte quest info; callback(record). */
void port_NetRcv_A3_QuestInfo(CPUState* ctx) { rcv_copy292_cb(ctx, CB_QUEST_INFO); }

/* 0x800F69DC PSO3_NetRcv_A2_QuestMenu (21 insns). Cmd 0xA2: quest menu record; callback(record). */
void port_NetRcv_A2_QuestMenu(CPUState* ctx) {
    rcv_record_cb(ctx, 0x11f0, K_Rec8_Copy_b_Thunk13, K_ByteSwap16At2_Thunk2, CB_QUEST_MENU, 8);
}

/* 0x800F6A30 PSO3_NetRcv_81_SimpleMail (21 insns). Cmd 0x81: simple mail record; callback(record). */
void port_NetRcv_81_SimpleMail(CPUState* ctx) {
    rcv_record_cb(ctx, 0x230, K_Rec8_Copy_b_Thunk3, K_ByteSwap16At2And32Alt17, CB_SIMPLE_MAIL, 8);
}

/* 0x800F6B14 PSO3_NetRcv_1D_Ping (25 insns). Cmd 0x1D: server ping; answers with the 4-byte packet
 * {0x1D, 0, size 4} (network send). */
void port_NetRcv_1D_Ping(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    g_w8(ctx, sp + STK_RECORD, 0x1d);
    g_w8(ctx, sp + STK_RECORD_FLAG, 0);
    g_w16(ctx, sp + STK_RECORD_SIZE, 4);
    guest_call(ctx, K_ByteSwap16AtPlus2, sp + STK_RECORD);
    guest_call(ctx, vtable_fn(ctx, self, VT_SEND), self, sp + STK_RECORD, 4);
    port_frame_leave(ctx, 0x20);
}

/* 0x800F6B78 PSO3_NetRcv_41_GuildCardSearchResult (21 insns). Cmd 0x41: guild card search result; callback(record). */
void port_NetRcv_41_GuildCardSearchResult_nkrcv2(CPUState* ctx) {
    rcv_record_cb(ctx, 0xe0, K_Rec8_Copy_b_Thunk2, K_ByteSwapMultiAlt, CB_GUILDCARD_RESULT, 8);
}

/* 0x800F6CF0 PSO3_NetRcv_83_LobbyList (46 insns). Cmd 0x83: lobby list of 12-byte entries. Stores the count
 * (byte at +9) at this+0x3928. If the global at r13-0x7fa0 is nonzero it copies that many entries to
 * this+0x4ba8, otherwise always 10 entries. No callback. */
void port_NetRcv_83_LobbyList(CPUState* ctx) {
    const u32 self = ctx->gpr[3], pkt = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x120);
    guest_call(ctx, K_Rec8_Copy_b_Thunk12, sp + STK_RECORD, pkt);
    guest_call(ctx, K_ByteSwap16At2_Thunk7, sp + STK_RECORD);
    g_w32(ctx, self + OBJ_COUNT_3928, g_u8(ctx, sp + STK_RECORD_FLAG));
    s32 i = 0;
    u32 off = 0;
    if (g_s32(ctx, G_TRY_STEP_ENABLED) != 0) {
        while (i < g_s32(ctx, self + OBJ_COUNT_3928)) {
            guest_call(ctx, K_Struct_Copy3Words, self + OBJ_LOBBY_ENTRIES + off, sp + STK_RECORD + off + 4);
            i++;
            off += 0xc;
        }
    } else {
        do {
            guest_call(ctx, K_Struct_Copy3Words, self + OBJ_LOBBY_ENTRIES + off, sp + STK_RECORD + off + 4);
            i++;
            off += 0xc;
        } while (i < 10);
    }
    port_frame_leave(ctx, 0x120);
}

/* 0x800F6EE0 PSO3_NetRcv_80_Ignored (29 insns). Cmd 0x80: 16-byte record; if a callback is installed the
 * record is copied (4 words) to a second buffer and callback(copy) is called. */
void port_NetRcv_80_Ignored(CPUState* ctx) {
    const u32 self = ctx->gpr[3], pkt = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x30);
    guest_call(ctx, K_Struct_Copy8AndSetup, sp + STK_BODY_C, pkt);
    guest_call(ctx, K_ByteSwap16At2And32Alt14, sp + STK_BODY_C);
    const u32 cb = callback(ctx, self, CB_IGNORED);
    if (cb) {
        copy_words(ctx, sp + STK_RECORD, sp + STK_BODY_C, 16);
        guest_call(ctx, cb, sp + STK_RECORD);
    }
    port_frame_leave(ctx, 0x30);
}

/* 0x800F6FC4 PSO3_NetRcv_6C_6D_LargeGameCommand (16 insns). Cmd 0x6C/0x6D: large in-game command, processed
 * in place. Swaps the size, then hands the payload (packet+4, size-4) to Net_RcvPsoDataBuf. */
void port_NetRcv_6C_6D_LargeGameCommand(CPUState* ctx) {
    const u32 pkt = ctx->gpr[4];
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, K_ByteSwap16At2_Thunk14, pkt);
    guest_call(ctx, K_Net_RcvPsoDataBuf, pkt + 4, g_u16(ctx, pkt + 2) - 4);
    port_frame_leave(ctx, 0x10);
}

/* 0x800F7004 PSO3_NetRcv_60_62_C9_GameCommand (25 insns). Cmd 0x60/0x62/0xC9: in-game command; copies the
 * packet (1028 bytes) to the stack, swaps the size, hands the payload (record+4, size-4) to Net_RcvPsoDataBuf. */
void port_NetRcv_60_62_C9_GameCommand(CPUState* ctx) {
    const u32 pkt = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x410);
    copy_words(ctx, sp + STK_RECORD, pkt, 1028);
    guest_call(ctx, K_ByteSwap16At2_Thunk26, sp + STK_RECORD);
    guest_call(ctx, K_Net_RcvPsoDataBuf, sp + STK_BODY, g_u16(ctx, sp + STK_RECORD_SIZE) - 4);
    port_frame_leave(ctx, 0x410);
}

/* 0x800F7068 PSO3_NetRcv_1B_Cmd1B (11 insns). Cmd 0x1B: copies the 4-byte header and swaps the size; no further effect. */
void port_NetRcv_1B_Cmd1B(CPUState* ctx) {
    const u32 pkt = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x10);
    g_w32(ctx, sp + STK_RECORD, g_u32(ctx, pkt));
    guest_call(ctx, K_ByteSwap16AtPlus2, sp + STK_RECORD);
    port_frame_leave(ctx, 0x10);
}

/* 0x800F713C PSO3_NetRcv_19_Redirect (38 insns). Cmd 0x19: redirect to another server. Saves the new address
 * (u32 at record+0xC -> r13-0x5564) and port (record+0x10 -> r13-0x5560), disconnects, resets the session
 * state fields and, if Obj_SetU32LE1C_Thunk says so, sets this+0x2a = 1. */
void port_NetRcv_19_Redirect(CPUState* ctx) {
    const u32 self = ctx->gpr[3], pkt = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x20);
    copy_words(ctx, sp + STK_RECORD, pkt, 12);
    guest_call(ctx, K_ByteSwap16At2And32Alt12, sp + STK_RECORD);
    g_w16(ctx, G_NET_REDIRECT_PORT, (u32)g_s16(ctx, sp + STK_BODY_4));
    g_w32(ctx, G_NET_REDIRECT_ADDR, g_u32(ctx, sp + STK_BODY));
    guest_call(ctx, vtable_fn(ctx, self, VT_DISCONNECT), self);
    g_w32(ctx, self + OBJ_CONNECTED, 0);
    g_w32(ctx, self + OBJ_STATE_3910, 0);
    g_w32(ctx, self + OBJ_STATE_6008, 0);
    g_w32(ctx, self + OBJ_STATE_600C, 0);
    if (guest_call(ctx, K_Obj_SetU32LE1C_Thunk, self) != 0) g_w8(ctx, self + OBJ_FLAG_2A, 1);
    port_frame_leave(ctx, 0x20);
}

/* 0x800F71D4 PSO3_NetRcv_11_InfoMessage (23 insns). Cmd 0x11: info message; callback(record+0x14 = text, byte at +9). */
void port_NetRcv_11_InfoMessage(CPUState* ctx) {
    const u32 self = ctx->gpr[3], pkt = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x220);
    guest_call(ctx, K_Rec8_CopyAndCopy, sp + STK_RECORD, pkt);
    guest_call(ctx, K_ByteSwapU16At2U32At4Alt3, sp + STK_RECORD);
    const u32 cb = callback(ctx, self, CB_INFO_MESSAGE);
    if (cb) guest_call(ctx, cb, sp + STK_BODY_8, g_u8(ctx, sp + STK_RECORD_FLAG));
    port_frame_leave(ctx, 0x220);
}

/* 0x800F7230 PSO3_NetRcv_13_WriteQuestFile (47 insns). Cmd 0x13: a block of a quest file (1048 bytes). Calls
 * callback(block), then answers with the 0x14-byte acknowledgement (network send). */
void port_NetRcv_13_WriteQuestFile(CPUState* ctx) { rcv_file_cmd(ctx, 0x440, 1048, K_ByteSwap16At2And32Alt22, 0x20, CB_WRITE_QUEST_FILE); }

/* 0x800F7320 PSO3_NetRcv_A7_WriteDownloadFile (47 insns). Cmd 0xA7: a block of a download file; as cmd 0x13. */
void port_NetRcv_A7_WriteDownloadFile(CPUState* ctx) { rcv_file_cmd(ctx, 0x440, 1048, K_ByteSwap16At2And32Alt22, 0x20, CB_WRITE_DL_FILE); }

/* 0x800F73DC PSO3_NetRcv_A6_OpenDownloadFile (49 insns). Cmd 0xA6: open a download file (60-byte packet);
 * callback(record), then the 0x14-byte acknowledgement (network send). */
void port_NetRcv_A6_OpenDownloadFile(CPUState* ctx) { rcv_file_cmd(ctx, 0x60, 60, K_ByteSwap16At2And32Alt21, 0x44, CB_OPEN_DL_FILE); }

/* 0x800F74D4 PSO3_NetRcv_44_OpenQuestFile (51 insns). Cmd 0x44: open a quest file; as cmd 0xA6. */
void port_NetRcv_44_OpenQuestFile(CPUState* ctx) { rcv_file_cmd(ctx, 0x60, 60, K_ByteSwap16At2And32Alt21, 0x44, CB_OPEN_QUEST_FILE); }

/* 0x800F75A0 PSO3_NetRcv_67_JoinLobby (39 insns). Cmd 0x67: join a lobby; lobby record. Sets this+0x3914 = 1,
 * then callback(record+0x10, byte at +9, signed bytes at +0xC, +0xD, +0xF, +0x10, +0x11, +0x12). */
void port_NetRcv_67_JoinLobby(CPUState* ctx) {
    const u32 self = ctx->gpr[3], pkt = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x32f0);
    guest_call(ctx, K_LobbyRec_CopyToSlotA, sp + STK_RECORD, pkt);
    guest_call(ctx, K_ByteSwap16At2_Thunk3, sp + STK_RECORD);
    g_w32(ctx, self + OBJ_STATE_3914, 1);
    const u32 cb = callback(ctx, self, CB_JOIN_LOBBY);
    if (cb) {
        guest_call(ctx, cb, sp + STK_BODY_C, g_u8(ctx, sp + STK_RECORD_FLAG), (u32)g_s8(ctx, sp + STK_BODY), (u32)g_s8(ctx, sp + STK_BODY_1),
                   (u32)g_s8(ctx, sp + STK_BODY_3), (u32)g_s8(ctx, sp + STK_BODY_4), (u32)g_s8(ctx, sp + STK_BODY_5),
                   (u32)g_s8(ctx, sp + STK_BODY_6));
    }
    guest_call(ctx, K_Array_DestroyAndFreeB, sp + STK_RECORD, 0xFFFFFFFFu);
    port_frame_leave(ctx, 0x32f0);
}

/* 0x800F7B8C PSO3_NetRcv_1F_InformationMenu (38 insns). Cmd 0x1F: information menu list (up to 64 entries of
 * 0x1c bytes copied to this+0x3da8, count at this+0x3920); callback(count, entries, record+4). */
void port_NetRcv_1F_InformationMenu(CPUState* ctx) { rcv_menu_list(ctx, CB_INFO_MENU); }

/* 0x800F7C24 PSO3_NetRcv_08_GameList (38 insns). Cmd 0x08: game list; as cmd 0x1F. */
void port_NetRcv_08_GameList(CPUState* ctx) { rcv_menu_list(ctx, CB_GAME_LIST); }

/* 0x800F7CBC PSO3_NetRcv_07_A0_A1_MenuList (38 insns). Cmd 0x07/0xA0/0xA1: ship/block menu list; as cmd 0x1F. */
void port_NetRcv_07_A0_A1_MenuList(CPUState* ctx) { rcv_menu_list(ctx, CB_MENU_LIST); }

/* 0x800F7D54 PSO3_NetRcv_06_Chat (22 insns). Cmd 0x06: chat; callback(record+4, record+0x14 = text). */
void port_NetRcv_06_Chat(CPUState* ctx) {
    const u32 self = ctx->gpr[3], pkt = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x220);
    guest_call(ctx, K_Rec8_CopyAndCopy, sp + STK_RECORD, pkt);
    guest_call(ctx, K_ByteSwapU16At2U32At4Alt3, sp + STK_RECORD);
    const u32 cb = callback(ctx, self, CB_CHAT);
    if (cb) guest_call(ctx, cb, sp + STK_BODY, sp + STK_BODY_8);
    port_frame_leave(ctx, 0x220);
}

/* 0x800F7DAC PSO3_NetRcv_05_CloseSession (25 insns). Cmd 0x05: server closes the session. Disconnects (vtable
 * slot 0x1C), clears the session state fields, then calls the close callback (with r3 = this+0x10000, as the
 * original leaves it). */
void port_NetRcv_05_CloseSession(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, vtable_fn(ctx, self, VT_DISCONNECT), self);
    g_w32(ctx, self + OBJ_CONNECTED, 0);
    g_w32(ctx, self + OBJ_STATE_3910, 0);
    g_w32(ctx, self + OBJ_STATE_6008, 0);
    g_w32(ctx, self + OBJ_STATE_600C, 0);
    const u32 cb = callback(ctx, self, CB_CLOSE_SESSION);
    if (cb) guest_call(ctx, cb, self + (u32)OBJ_CALLBACK_BASE);
    port_frame_leave(ctx, 0x10);
}

/* 0x800F7E10 PSO3_NetRcv_04_SetGuildCardSecurity (32 insns). Cmd 0x04: guild card / security data. Flag byte
 * (record byte 9) == 0: stores the 8-byte guild card data (record+0xC) at this+0x3900 and the 0x20-byte security
 * record (record+0x14) at this+0x5fe8, sets this+0x3910 = 1. Then callback(flag byte). */
void port_NetRcv_04_SetGuildCardSecurity(CPUState* ctx) {
    const u32 self = ctx->gpr[3], pkt = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x40);
    guest_call(ctx, K_Rec8_Copy_bViaThunk2, sp + STK_RECORD, pkt);
    guest_call(ctx, K_ByteSwapU16At2U32At4Alt, sp + STK_RECORD);
    if (g_u8(ctx, sp + STK_RECORD_FLAG) == 0) {
        guest_call(ctx, K_Copy8Bytes, self + OBJ_FLAG_SECURITY, sp + STK_BODY);
        guest_call(ctx, K_Struct20_CopyRows, self + OBJ_SERIAL_REC, sp + STK_BODY_8);
        g_w32(ctx, self + OBJ_STATE_3910, 1);
    }
    const u32 cb = callback(ctx, self, CB_SET_SECURITY);
    if (cb) guest_call(ctx, cb, g_u8(ctx, sp + STK_RECORD_FLAG));
    port_frame_leave(ctx, 0x40);
}

/* 0x800F7F5C PSO3_NetRcv_03_SetFlag (23 insns). Cmd 0x03: server sets a flag (header byte 1) -> this+0x390c;
 * callback(flag). */
void port_NetRcv_03_SetFlag(CPUState* ctx) {
    const u32 self = ctx->gpr[3], pkt = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x20);
    g_w32(ctx, sp + STK_RECORD, g_u32(ctx, pkt));
    guest_call(ctx, K_ByteSwap16AtPlus2, sp + STK_RECORD);
    g_w32(ctx, self + OBJ_FLAG_390C, g_u8(ctx, sp + STK_RECORD_FLAG));
    const u32 cb = callback(ctx, self, CB_SET_FLAG);
    if (cb) guest_call(ctx, cb, g_u8(ctx, sp + STK_RECORD_FLAG));
    port_frame_leave(ctx, 0x20);
}

/* 0x800F7FB8 PSO3_NetRcv_1A_LargeMessageBox (25 insns). Cmd 0x1A: large message box; copies 1028 bytes to the
 * stack, callback(record+4 = text). */
void port_NetRcv_1A_LargeMessageBox(CPUState* ctx) {
    const u32 self = ctx->gpr[3], pkt = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x410);
    copy_words(ctx, sp + STK_RECORD, pkt, 1028);
    const u32 cb = callback(ctx, self, CB_LARGE_MESSAGE_BOX);
    if (cb) guest_call(ctx, cb, sp + STK_BODY);
    port_frame_leave(ctx, 0x410);
}

/* 0x800F801C PSO3_NetRcv_01_MessageBox (21 insns). Cmd 0x01: message box; callback(record+0x14 = text). */
void port_NetRcv_01_MessageBox(CPUState* ctx) {
    rcv_record_cb(ctx, 0x220, K_Rec8_CopyAndCopy, K_ByteSwapU16At2U32At4Alt3, CB_MESSAGE_BOX, 0x14);
}

/* ---- skipped ----
 * 0x800F78A4 NetRcv_64_JoinGame, 0x800F79D4 NetRcv_0E_Cmd0E (spins forever when the key is not found),
 * 0x800FCA54 Net_RcvPsoDataBuf (68 insns, not analysed). */
