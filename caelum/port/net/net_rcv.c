/* nkrcv1.c - net: server-packet receive handlers (NetRcv_<id>_*), batch rcv1.
 * See port.h for the rules of a port; PORT_BRIEF.md for the conventions.
 *
 * Most handlers here have the shape  handler(this = r3, pkt = r4):
 *   1. copy (and byte-swap) the packet into a local record on the stack,
 *   2. store a few fields into the client object `this`,
 *   3. call the optional UI hook stored in `this` (a function pointer at this + 0x10000 + HOOK_xx, 0 = none).
 * Hooks take the swapped record (or a field of it) as argument. */

#include "port.h"

/* `lis rX, hi` followed by `addi rY, rX, lo` (both as the disassembly prints them: signed) */
#define LISADDI(hi, lo) ((((u32)(hi) & 0xFFFFu) << 16) + (u32)(s32)(lo))

/* ---- callees ---- */
static const u32 K_Nop2               = PSO3_Nop2;   /* debug print stub (fmt, value) */
static const u32 K_SysAlloc           = PSO3_SysAlloc_8002C654;
static const u32 K_SysFree            = PSO3_SysFree_8002C634;
static const u32 K_LZSS_Decompress    = PSO3_LZSS_Decompress;   /* (workspace, src, srcLen, dst) -> decompressed size */
static const u32 K_OperatorNew        = PSO3_OperatorNew_800A5494;
static const u32 K_OperatorDelete     = PSO3_OperatorDelete_800A546C;
static const u32 K_BS16x4_Thunk5      = PSO3_ByteSwap16InPlace_Thunk5;   /* swap the four u16 at +0,+2,+4,+6 */
static const u32 K_BS16Array_Thunk    = PSO3_ByteSwap16Array_Thunk;   /* (array, count) */
static const u32 K_BS16InPlace_Thunk2 = PSO3_ByteSwap16InPlace_Thunk2;   /* (array, count) */
static const u32 K_TSwitch_LoadFlagTable = PSO3_TSwitch_LoadFlagTable; /* (data, size) */
static const u32 K_Scene_GetCurrentSceneObj_Thunk5 = PSO3_Scene_GetCurrentSceneObj_Thunk5;
static const u32 K_ResetDropTablesIfFlag = PSO3_ItemPmtManager_ResetDropTablesIfFlag;
static const u32 K_BS16x2_Thunk11     = PSO3_ByteSwap16InPlace_Thunk11;   /* swap two u16 at +0,+2 */
static const u32 K_BS32And16_Alt13    = PSO3_ByteSwap32And16Alt13;   /* swap u32 at +0, u16 at +4,+6 */
static const u32 K_memset             = SDK_memset;
static const u32 K_memmove            = SDK_memmove;
static const u32 K_strcmp             = SDK_strcmp;
static const u32 K_strncpy            = SDK_strncpy;
static const u32 K_sprintf            = SDK_sprintf;
static const u32 K_Copy8Bytes         = PSO3_Copy8Bytes;   /* (dst, src) */
static const u32 K_Struct20_CopyRows  = PSO3_Struct20_CopyRows;   /* (dst, src), 0x20 bytes */
static const u32 K_Struct_Copy2WordsH = PSO3_Struct_Copy2WordsH;   /* (dst, src), 8 bytes */
static const u32 K_NetConfig_Copy     = PSO3_NetConfig_Copy;   /* (dst, src), 0x20 bytes */
static const u32 K_Struct1c_CopyPacked = PSO3_Struct1c_CopyPacked;  /* (dst, src), 0x1C bytes */
static const u32 K_Object_Set834AndUpdate = PSO3_Object_Set834AndUpdate; /* (obj, value) */
static const u32 K_BS16AtPlus2        = PSO3_ByteSwap16AtPlus2_Dup;   /* swap the u16 at +2 */
static const u32 K_OnlineQuestMenu_Finish = PSO3_OnlineQuestMenu_Finish;
static const u32 K_Array_DestroyAndFreeC = PSO3_Array_DestroyAndFreeC; /* (array, freeFlag) */

/* byte-swap / copy helpers, each (record) or (dst, src) */
static const u32 K_Rec8_Copy_b_Thunk11   = PSO3_Rec8_Copy_b_Thunk11;
static const u32 K_BS16At2And16Alt4      = PSO3_ByteSwap16At2And16Alt4;
static const u32 K_BS16At2And32Alt24     = PSO3_ByteSwap16At2And32Alt24;
static const u32 K_BS16At2_Thunk25       = PSO3_ByteSwap16At2_Thunk25;
static const u32 K_LobbyRec_CopyOne      = PSO3_LobbyRec_CopyOne;
static const u32 K_BS16And32             = PSO3_ByteSwap16And32;
static const u32 K_Rec8_CopyViaThunk17   = PSO3_Rec8_Copy_bViaThunk17;
static const u32 K_BS16At2_Thunk         = PSO3_ByteSwap16At2_Thunk;
static const u32 K_BS16At2And16          = PSO3_ByteSwap16At2And16;
static const u32 K_BS16At2_Thunk24       = PSO3_ByteSwap16At2_Thunk24;
static const u32 K_Rec8_Copy_b_Thunk9    = PSO3_Rec8_Copy_b_Thunk9;
static const u32 K_BS16And32At4          = PSO3_ByteSwap16And32At4;
static const u32 K_BS16At2And16Alt27     = PSO3_ByteSwap16At2And16Alt27;
static const u32 K_BS16At2_Thunk23       = PSO3_ByteSwap16At2_Thunk23;
static const u32 K_BS16At2And16Alt7      = PSO3_ByteSwap16At2And16Alt7;
static const u32 K_BS16At2_Thunk20       = PSO3_ByteSwap16At2_Thunk20;
static const u32 K_BS16At2And32Alt6      = PSO3_ByteSwap16At2And32Alt6;
static const u32 K_BS16At2And32Alt20     = PSO3_ByteSwap16At2And32Alt20;
static const u32 K_NopAndConstructArray  = PSO3_NopAndConstructArray;
static const u32 K_BSMultiAlt2           = PSO3_ByteSwapMultiAlt2;
static const u32 K_Object_ReleaseSub44   = PSO3_Object_ReleaseSub44;
static const u32 K_BS16At2And32Alt19     = PSO3_ByteSwap16At2And32Alt19;
static const u32 K_BS16At2_Thunk18       = PSO3_ByteSwap16At2_Thunk18;
static const u32 K_BS16At2_Thunk8        = PSO3_ByteSwap16At2_Thunk8;
static const u32 K_Rec8_Copy_b_Thunk14   = PSO3_Rec8_Copy_b_Thunk14;
static const u32 K_Rec8_CopyViaThunk15   = PSO3_Rec8_Copy_bViaThunk15;
static const u32 K_BS16At2_Thunk5        = PSO3_ByteSwap16At2_Thunk5;
static const u32 K_BS16At2_Thunk4        = PSO3_ByteSwap16At2_Thunk4;
static const u32 K_BS16At2_Thunk17       = PSO3_ByteSwap16At2_Thunk17;
static const u32 K_BS16At2_Thunk26       = PSO3_ByteSwap16At2_Thunk26;
static const u32 K_Net_RcvPsoDataBuf     = PSO3_Net_RcvPsoDataBuf;

/* ---- the client object (`this`, r3 of the lobby handlers) ----
 * +0x18 connection object (vtable slot 0x1C = disconnect(conn), slot 0x28 = send(conn, buf, len)).
 * The UI hooks live at this + 0x10000 + HOOK_xx. */
enum {
    CL_CONN         = 0x18,
    CL_ENTRY_COUNT  = 0x3920,    /* s32: number of list entries received */
    CL_ENTRIES      = 0x3DA8,    /* list entries, 0x1C bytes each */
    CL_BATTLE_FLAG  = 0x3914,    /* set to 1 by E8 */
    CL_RESULT_CODE  = 0x390C,    /* u32 result byte of the 9A/9C/92/90 replies */
    CL_INIT_DONE    = 0x38F4,    /* set to 1 once the server-init packet was accepted */
    CL_LOGIN_FLAG   = 0x3918,    /* nonzero: send the long (0x150) login record; cleared after the init */
    CL_QUEST_FLAG   = 0x2A,      /* byte set to 1 by AC */
    CL_KEY_OBJ_A    = 0x30BC,    /* encryption object, gets record key word 0 */
    CL_KEY_OBJ_B    = 0x2884,    /* encryption object, gets record key word 1 */
    CL_ENTRY_FLAGS  = 0x3DC3,    /* byte inside entry (CL_ENTRIES + 0x1B): bit 2 / bit 1 set by E2 */
    CL_LOGIN_BYTE1  = 0x3930,    /* login record byte +1 */
    CL_LOGIN_ID8    = 0x3900,    /* 8 bytes copied to login record +4 */
    CL_LOGIN_WORDS  = 0x38F8,    /* 2 words copied to the login record */
    CL_LOGIN_U16    = 0x3908,    /* u16 stored (widened) in the login record */
    CL_LOGIN_BYTE19 = 0x3934,    /* login record byte +0x19 */
    CL_STR_A        = 0x5EF4,    /* 0x10-byte account strings, copied to the login record */
    CL_STR_B        = 0x5F05,
    CL_STR_C        = 0x5FC6,
    CL_STR_D        = 0x5FD7,
    CL_STR_E        = 0x5F16,    /* 0x30-byte strings */
    CL_STR_F        = 0x5F46,
    CL_STR_G        = 0x5F76,
    CL_STR_H        = 0x5FB6,    /* 0x10-byte string */
    CL_ROWS20       = 0x5FE8     /* 0x20 bytes copied to the login record / 9F reply */
};

enum {   /* connection object vtable slots (byte offsets) */
    CONN_VT_DISCONNECT = 0x1C,
    CONN_VT_SEND       = 0x28
};

enum {   /* stack slots (sp-relative): the swapped copy of the packet starts at sp + STK_REC */
    STK_REC       = 8,        /* record: cmd byte, byte +1 = flag/count, u16 +2 = size */
    STK_REC_BYTE1 = 9,
    STK_REC_SIZE  = 0xA,
    STK_REC4      = 0xC,      /* record + 4: payload after the header */
    STK_REC5      = 0xD,
    STK_LOGIN_OUT = 0x54,     /* reply record built by the server-init handlers */
    STK_KEY_A     = 0x4C,     /* record + 0x44: first key word of the server init */
    STK_KEY_B     = 0x50,     /* record + 0x48: second key word */
    STK_TRADE_TEXT = 8        /* RcvTradeList: sprintf debug text buffer */
};

/* record layouts (offsets inside the swapped frame copy of a packet) */
enum {
    E7_ENTRY_STRIDE   = 0x2C,   /* E7 / E2 entries: 0x2C bytes, first 8 bytes are copied */
    E7_ENTRY_FIRST    = 8,      /* offset of the first E7 / E2 entry in the record */
    E2_ENTRY_BYTE_11  = 0x11,   /* entry byte: nonzero -> flag bit 2 */
    E2_ENTRY_BYTE_12  = 0x12,   /* entry byte: zero -> flag bit 1 */
    E6_ENTRY_FIRST    = 0x20,   /* E6: first 0x1C-byte entry */
    E0_ENTRY_STRIDE   = 0x38,   /* E0: entries of 0x38 bytes from +4 */
    E0_ENTRY_FIRST    = 4,
    CL_ENTRY_STRIDE   = 0x1C    /* stride of CL_ENTRIES */
};
enum {   /* trade list: the 0x288-byte record sits at sp + STK_TRADE_REC */
    STK_TRADE_REC   = 0x88,
    STK_TRADE_U16_A = 0x8C,     /* record + 4 */
    STK_TRADE_U16_B = 0x8E      /* record + 6 */
};
enum {   /* B1 server time: packet bytes +0x1D..+0x1F inside the record copy */
    STK_TIME_B0 = 0x25, STK_TIME_B1 = 0x26, STK_TIME_B2 = 0x27
};
enum {   /* login record (cmd 0x9E / 0xDB) built in the frame: field offsets inside the record */
    LOGIN_REC_ID8     = 4,      /* 8 bytes: CL_LOGIN_ID8 */
    LOGIN_REC_WORDS   = 0xC,    /* 2 words: CL_LOGIN_WORDS */
    LOGIN_REC_U16     = 0x14,   /* widened u16: CL_LOGIN_U16 */
    LOGIN_REC_LONG    = 0x18,   /* 1 when the long record is sent */
    LOGIN_REC_BYTE19  = 0x19
};
#define NET_LZSS_WORKSPACE_SIZE 0x7230u   /* workspace for LZSS_Decompress */

#define HOOK_BASE 0x10000u   /* hook slots are at this + HOOK_BASE + HOOK_xx */

enum {   /* hook slots, signed offsets from this + 0x10000 */
    HOOK_E7 = -0x2324, HOOK_EA = -0x2314, HOOK_E9 = -0x22E8, HOOK_E8 = -0x22EC, HOOK_E6 = -0x22E4,
    HOOK_E3 = -0x2320, HOOK_E2 = -0x2324, HOOK_E1 = -0x2328, HOOK_E0 = -0x232C, HOOK_AB = -0x2330,
    HOOK_DA = -0x2334, HOOK_D5 = -0x23CC, HOOK_D4 = -0x22F4, HOOK_TRADELIST = -0x22F8, HOOK_D1 = -0x22F0,
    HOOK_D8 = -0x2370, HOOK_C5 = -0x2338, HOOK_9C = -0x2398, HOOK_92 = -0x2398, HOOK_9A = -0x239C,
    HOOK_90 = -0x239C, HOOK_8A = -0x233C, HOOK_88 = -0x2340, HOOK_C4 = -0x2374, HOOK_C0 = -0x2378,
    HOOK_B1 = -0x237C, HOOK_97 = -0x2380, HOOK_95 = -0x2390
};

/* the hook function pointer stored in the client object (0 = none) */
static u32 net_hook(CPUState* ctx, u32 self, s32 slot) { return g_u32(ctx, self + HOOK_BASE + (u32)slot); }

/* the original's `lwz/lwzu` copy loop: n bytes of packet to a frame local */
static void net_copy(CPUState* ctx, u32 dst, u32 src, u32 n) {
    for (u32 i = 0; i < n; i++) g_w8(ctx, dst + i, g_u8(ctx, src + i));
}

/* call connection->send(conn, buf, len): vtable slot 0x28 (SENDS A NETWORK PACKET) */
static void conn_send(CPUState* ctx, u32 self, u32 buf, u32 len) {
    const u32 conn = g_u32(ctx, self + CL_CONN);
    guest_call(ctx, g_u32(ctx, g_u32(ctx, self + CL_CONN) + CONN_VT_SEND), self, buf, len);
    (void)conn;
}

/* the 4-byte-header replies (cmd, flag, u16 size): copy the first word to sp+8, swap the size */
static u32 short_reply_prepare(CPUState* ctx, u32 sp, u32 pkt) {
    g_w32(ctx, sp + STK_REC, g_u32(ctx, pkt));
    guest_call(ctx, K_BS16AtPlus2, sp + STK_REC);
    return sp + STK_REC;
}

/* =====================================================================================
 *  Compressed battle-table downloads (0x800932E4 ..)
 * ===================================================================================== */
static bool net_in_session_mode(CPUState* ctx) {
    if (g_s16(ctx, G_CITY_WARP_FLAG) != 0) return false;
    const s32 mode = g_s32(ctx, G_LOBBY_MENU_STATE_8057C588);
    return mode == 0xF || mode == 0x10;
}

/* PSO3_Net_RcvSetFlag (original: 0x800932E4, 56 ins): packet {hdr; u32 size at +4; LZSS data at +8}. Only in session
 * mode: decompress to a 0x4008-byte buffer, byte-swap the three sections (header words, u16 array of count hdr[2],
 * second array of hdr[4] words), load the flag table (count hdr[6]) and refresh the scene object. */
void port_Net_RcvSetFlag(CPUState* ctx) {
    const u32 pkt = ctx->gpr[3];
    if (!net_in_session_mode(ctx)) return;
    guest_call(ctx, K_Nop2, LISADDI(-0x7fc1, -0x4f9c), g_u32(ctx, pkt + 4));
    const u32 buf = guest_call(ctx, K_SysAlloc, 0x4008);
    if (buf == 0) return;
    const u32 work = guest_call(ctx, K_SysAlloc, NET_LZSS_WORKSPACE_SIZE);
    if (work != 0) {
        guest_call(ctx, K_LZSS_Decompress, work, pkt + 8, g_u32(ctx, pkt + 4), buf);
        guest_call(ctx, K_SysFree, work);
        guest_call(ctx, K_BS16x4_Thunk5, buf);
        guest_call(ctx, K_BS16Array_Thunk, buf + 8, g_u16(ctx, buf + 2));
        const u32 n2 = g_u16(ctx, buf + 2);
        guest_call(ctx, K_BS16InPlace_Thunk2, buf + (n2 + 8), g_u16(ctx, buf + 4));
        guest_call(ctx, K_TSwitch_LoadFlagTable, buf + ((n2 + g_u16(ctx, buf + 4)) + 8), g_u16(ctx, buf + 6));
        guest_call(ctx, K_Scene_GetCurrentSceneObj_Thunk5);
    }
    guest_call(ctx, K_SysFree, buf);
}

/* PSO3_Net_RcvItemCondition (original: 0x80093408, 43 ins): packet {u32 size at +4; LZSS data at +8}. Session mode only:
 * decompress into a 0x10000-0x8000 = 0x8000-byte temporary, reset the item drop tables if the flag says so,
 * free the temporary. */
void port_Net_RcvItemCondition(CPUState* ctx) {
    const u32 pkt = ctx->gpr[3];
    if (!net_in_session_mode(ctx)) return;
    const u32 len = g_u32(ctx, pkt + 4) - 8;
    guest_call(ctx, K_Nop2, LISADDI(-0x7fc1, -0x4f88), g_u32(ctx, pkt + 4));
    const u32 dst = guest_call(ctx, K_OperatorNew, 0x8000);
    if (dst == 0) return;
    const u32 work = guest_call(ctx, K_SysAlloc, NET_LZSS_WORKSPACE_SIZE);
    if (work != 0) {
        guest_call(ctx, K_LZSS_Decompress, work, pkt + 8, len, dst);
        guest_call(ctx, K_SysFree, work);
    }
    guest_call(ctx, K_ResetDropTablesIfFlag, dst);
    guest_call(ctx, K_OperatorDelete, dst);
}

/* PSO3_Net_RcvObjectCondition (original: 0x800934B4, 47 ins): session mode only: decompress the packet into the
 * object-condition table (pointer r13-0x5220), store its entry count (bytes / 4) at r13-0x5218 and byte-swap each
 * 4-byte entry (two u16). */
void port_Net_RcvObjectCondition(CPUState* ctx) {
    const u32 pkt = ctx->gpr[3];
    if (!net_in_session_mode(ctx)) return;
    const u32 len = g_u32(ctx, pkt + 4) - 8;
    guest_call(ctx, K_Nop2, LISADDI(-0x7fc1, -0x4f6c), g_u32(ctx, pkt + 4));
    const u32 work = guest_call(ctx, K_SysAlloc, NET_LZSS_WORKSPACE_SIZE);
    if (work == 0) return;
    const u32 got = guest_call(ctx, K_LZSS_Decompress, work, pkt + 8, len, g_u32(ctx, G_SETDATA_TABLE_C));
    guest_call(ctx, K_SysFree, work);
    const s32 count = (s32)(got >> 2);
    const u32 table = g_u32(ctx, G_SETDATA_TABLE_C);
    g_w32(ctx, G_BATTLE_DEBUG_NAME_INDEX_B, (u32)count);
    for (s32 i = 0; i < count; i++) guest_call(ctx, K_BS16x2_Thunk11, table + 4u * (u32)i);
}

/* PSO3_Net_RcvEnemyCondition (original: 0x800935A4, 48 ins): like RcvObjectCondition but into the table at
 * r13-0x521C, 12-byte entries (count = bytes / 12 at r13-0x5214, each entry {u32, u16, u16, ...} swapped). */
void port_Net_RcvEnemyCondition(CPUState* ctx) {
    const u32 pkt = ctx->gpr[3];
    if (!net_in_session_mode(ctx)) return;
    const u32 len = g_u32(ctx, pkt + 4) - 8;
    guest_call(ctx, K_Nop2, LISADDI(-0x7fc1, -0x4f50), g_u32(ctx, pkt + 4));
    const u32 work = guest_call(ctx, K_SysAlloc, NET_LZSS_WORKSPACE_SIZE);
    if (work == 0) return;
    const u32 got = guest_call(ctx, K_LZSS_Decompress, work, pkt + 8, len, g_u32(ctx, G_SETDATA_TABLE_D));
    guest_call(ctx, K_SysFree, work);
    const u32 table = g_u32(ctx, G_SETDATA_TABLE_D);
    const s32 count = (s32)(got / 12u);
    g_w32(ctx, G_BATTLE_DEBUG_NAME_INDEX_A, (u32)count);
    for (s32 i = 0; i < count; i++) guest_call(ctx, K_BS32And16_Alt13, table + 12u * (u32)i);
}

/* PSO3_Net_RcvPsoDataBuf_Thunk (original: 0x800F0768, 24 ins): copy the 0x404-byte packet (r4) to a frame local, swap its
 * size field and hand the payload (record + 4, size - 4) to Net_RcvPsoDataBuf; returns its result. */
void port_Net_RcvPsoDataBuf_Thunk(CPUState* ctx) {
    const u32 pkt = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x410);
    net_copy(ctx, sp + STK_REC, pkt, 0x404);
    guest_call(ctx, K_BS16At2_Thunk26, sp + STK_REC);
    ctx->gpr[3] = guest_call(ctx, K_Net_RcvPsoDataBuf, sp + STK_REC4, g_u16(ctx, sp + STK_REC_SIZE) - 4);
    port_frame_leave(ctx, 0x410);
}

/* =====================================================================================
 *  Lists with entries stored into the client object (E7 / E2 / E6 / E0)
 * ===================================================================================== */

/* PSO3_NetRcv_E7_InfoCounterListPlain (original: 0x800F15C8, 39 ins): packet 0xE7: record {cmd, u8 count at +1, ...,
 * 0x2C-byte entries at +8}. Stores count at this+0x3920, copies the first 8 bytes of each entry to this+0x3DA8 + 0x1C*i
 * and calls hook(record). */
void port_NetRcv_E7_InfoCounterListPlain(CPUState* ctx) {
    const u32 self = ctx->gpr[3], pkt = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x5B0);
    /* copy and byte-swap the packet into the frame record */
    guest_call(ctx, K_Rec8_Copy_b_Thunk11, sp + STK_REC, pkt);
    guest_call(ctx, K_BS16At2And16Alt4, sp + STK_REC);
    g_w32(ctx, self + CL_ENTRY_COUNT, g_u8(ctx, sp + STK_REC_BYTE1));
    for (s32 i = 0; i < g_s32(ctx, self + CL_ENTRY_COUNT); i++)
        guest_call(ctx, K_Copy8Bytes, self + CL_ENTRIES + 0x1Cu * i, sp + STK_REC + (u32)E7_ENTRY_STRIDE * i + E7_ENTRY_FIRST);
    const u32 hook = net_hook(ctx, self, HOOK_E7);
    if (hook) guest_call(ctx, hook, sp + STK_REC);
    port_frame_leave(ctx, 0x5B0);
}

/* PSO3_NetRcv_E2_InfoCounterList (original: 0x800F2500, 53 ins): packet 0xE2: as E7, and per entry a flag byte at
 * entry+0x1B (bit 2 if entry byte +0x11 != 0, bit 1 if entry byte +0x12 == 0); then hook(record). */
void port_NetRcv_E2_InfoCounterList(CPUState* ctx) {
    const u32 self = ctx->gpr[3], pkt = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x5B0);
    /* copy and byte-swap the packet into the frame record */
    guest_call(ctx, K_Rec8_Copy_b_Thunk11, sp + STK_REC, pkt);
    guest_call(ctx, K_BS16At2And16Alt4, sp + STK_REC);
    g_w32(ctx, self + CL_ENTRY_COUNT, g_u8(ctx, sp + STK_REC_BYTE1));
    for (s32 i = 0; i < g_s32(ctx, self + CL_ENTRY_COUNT); i++) {
        const u32 dst = self + (u32)CL_ENTRY_STRIDE * i;
        const u32 src = sp + STK_REC + (u32)E7_ENTRY_STRIDE * i;
        guest_call(ctx, K_Copy8Bytes, dst + CL_ENTRIES, src + E7_ENTRY_FIRST);
        g_w8(ctx, dst + CL_ENTRY_FLAGS, 0);
        if (g_u8(ctx, src + E2_ENTRY_BYTE_11) != 0) g_w8(ctx, dst + CL_ENTRY_FLAGS, g_u8(ctx, dst + CL_ENTRY_FLAGS) | 2);
        if (g_u8(ctx, src + E2_ENTRY_BYTE_12) == 0) g_w8(ctx, dst + CL_ENTRY_FLAGS, g_u8(ctx, dst + CL_ENTRY_FLAGS) | 1);
    }
    const u32 hook = net_hook(ctx, self, HOOK_E2);
    if (hook) guest_call(ctx, hook, sp + STK_REC);
    port_frame_leave(ctx, 0x5B0);
}

/* PSO3_NetRcv_E6_TeamSelectList (original: 0x800F1EC8, 38 ins): packet 0xE6: record with u8 count at +1 and 0x1C-byte
 * entries from +0x20; entries are copied to this+0x3DA8; hook(count, entries, record + 4). */
void port_NetRcv_E6_TeamSelectList(CPUState* ctx) {
    const u32 self = ctx->gpr[3], pkt = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x740);
    guest_call(ctx, K_Rec8_CopyViaThunk17, sp + STK_REC, pkt);
    guest_call(ctx, K_BS16At2_Thunk, sp + STK_REC);
    g_w32(ctx, self + CL_ENTRY_COUNT, g_u8(ctx, sp + STK_REC_BYTE1));
    for (s32 i = 0; i < g_s32(ctx, self + CL_ENTRY_COUNT); i++)
        guest_call(ctx, K_Struct1c_CopyPacked, self + CL_ENTRIES + (u32)CL_ENTRY_STRIDE * i, sp + STK_REC + E6_ENTRY_FIRST + (u32)CL_ENTRY_STRIDE * i);
    const u32 count = g_u32(ctx, self + CL_ENTRY_COUNT);
    const u32 hook = net_hook(ctx, self, HOOK_E6);
    if (hook) guest_call(ctx, hook, count, self + CL_ENTRIES, sp + STK_REC4);
    port_frame_leave(ctx, 0x740);
}

/* PSO3_NetRcv_E0_SpectatorList (original: 0x800F2834, 39 ins): packet 0xE0: record with u8 count at +1 and 0x38-byte
 * entries from +4; first 8 bytes of each go to this+0x3DA8; hook(count, record + 4). */
void port_NetRcv_E0_SpectatorList(CPUState* ctx) {
    const u32 self = ctx->gpr[3], pkt = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x730);
    guest_call(ctx, K_Rec8_Copy_b_Thunk9, sp + STK_REC, pkt);
    guest_call(ctx, K_BS16And32At4, sp + STK_REC);
    g_w32(ctx, self + CL_ENTRY_COUNT, g_u8(ctx, sp + STK_REC_BYTE1));
    for (s32 i = 0; i < g_s32(ctx, self + CL_ENTRY_COUNT); i++)
        guest_call(ctx, K_Copy8Bytes, self + CL_ENTRIES + (u32)CL_ENTRY_STRIDE * i, sp + STK_REC + E0_ENTRY_FIRST + (u32)E0_ENTRY_STRIDE * i);
    const u32 count = g_u32(ctx, self + CL_ENTRY_COUNT);
    const u32 hook = net_hook(ctx, self, HOOK_E0);
    if (hook) guest_call(ctx, hook, count, sp + STK_REC4);
    port_frame_leave(ctx, 0x730);
}

/* =====================================================================================
 *  Whole-record handlers: copy, swap, call hook(record)
 * ===================================================================================== */

/* PSO3_NetRcv_EA_PhaseEndData (original: 0x800F17B0, 28 ins): packet 0xEA (0x1008 bytes): copy, swap, hook(record). */
void port_NetRcv_EA_PhaseEndData(CPUState* ctx) {
    const u32 self = ctx->gpr[3], pkt = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x1020);
    net_copy(ctx, sp + STK_REC, pkt, 0x1008);
    guest_call(ctx, K_BS16At2And32Alt24, sp + STK_REC);
    const u32 hook = net_hook(ctx, self, HOOK_EA);
    if (hook) guest_call(ctx, hook, sp + STK_REC);
    port_frame_leave(ctx, 0x1020);
}

/* PSO3_NetRcv_E3_CardGameInit (original: 0x800F2418, 28 ins): packet 0xE3 (0x740 bytes): copy, swap, hook(record). */
void port_NetRcv_E3_CardGameInit(CPUState* ctx) {
    const u32 self = ctx->gpr[3], pkt = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x750);
    net_copy(ctx, sp + STK_REC, pkt, 0x740);
    guest_call(ctx, K_BS16At2And16, sp + STK_REC);
    const u32 hook = net_hook(ctx, self, HOOK_E3);
    if (hook) guest_call(ctx, hook, sp + STK_REC);
    port_frame_leave(ctx, 0x750);
}

/* PSO3_NetRcv_E1_BattleFullState (original: 0x800F27A4, 28 ins): packet 0xE1 (0x298 bytes): copy, swap, hook(record). */
void port_NetRcv_E1_BattleFullState(CPUState* ctx) {
    const u32 self = ctx->gpr[3], pkt = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x2B0);
    net_copy(ctx, sp + STK_REC, pkt, 0x298);
    guest_call(ctx, K_BS16At2_Thunk24, sp + STK_REC);
    const u32 hook = net_hook(ctx, self, HOOK_E1);
    if (hook) guest_call(ctx, hook, sp + STK_REC);
    port_frame_leave(ctx, 0x2B0);
}

/* PSO3_NetRcv_D8_MiscTrigger4 (original: 0x800F3330, 30 ins): packet 0xD8 (0x8D4 bytes): copy, swap, hook(record). */
void port_NetRcv_D8_MiscTrigger4(CPUState* ctx) {
    const u32 self = ctx->gpr[3], pkt = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x8F0);
    net_copy(ctx, sp + STK_REC, pkt, 0x8D4);
    guest_call(ctx, K_BS16At2_Thunk20, sp + STK_REC);
    const u32 hook = net_hook(ctx, self, HOOK_D8);
    if (hook) guest_call(ctx, hook, sp + STK_REC);
    port_frame_leave(ctx, 0x8F0);
}

/* PSO3_NetRcv_C0_MiscTrigger3 (original: 0x800F4694, 30 ins): packet 0xC0 (0x704 bytes): copy, swap, hook(record). */
void port_NetRcv_C0_MiscTrigger3(CPUState* ctx) {
    const u32 self = ctx->gpr[3], pkt = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x720);
    net_copy(ctx, sp + STK_REC, pkt, 0x704);
    guest_call(ctx, K_BS16At2_Thunk4, sp + STK_REC);
    const u32 hook = net_hook(ctx, self, HOOK_C0);
    if (hook) guest_call(ctx, hook, sp + STK_REC);
    port_frame_leave(ctx, 0x720);
}

/* PSO3_NetRcv_88_KickPlayersByRoom (original: 0x800F40DC, 21 ins): packet 0x88: record via Rec8_Copy_b, swap, hook(record). */
void port_NetRcv_88_KickPlayersByRoom(CPUState* ctx) {
    const u32 self = ctx->gpr[3], pkt = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0xE0);
    guest_call(ctx, K_Rec8_Copy_b_Thunk14, sp + STK_REC, pkt);
    guest_call(ctx, K_BS16At2_Thunk8, sp + STK_REC);
    const u32 hook = net_hook(ctx, self, HOOK_88);
    if (hook) guest_call(ctx, hook, sp + STK_REC);
    port_frame_leave(ctx, 0xE0);
}

/* PSO3_NetRcv_C4_RankingEntries (original: 0x800F424C, 21 ins): packet 0xC4: record via Rec8_Copy_b, swap, hook(record). */
void port_NetRcv_C4_RankingEntries(CPUState* ctx) {
    const u32 self = ctx->gpr[3], pkt = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x1AA0);
    guest_call(ctx, K_Rec8_CopyViaThunk15, sp + STK_REC, pkt);
    guest_call(ctx, K_BS16At2_Thunk5, sp + STK_REC);
    const u32 hook = net_hook(ctx, self, HOOK_C4);
    if (hook) guest_call(ctx, hook, sp + STK_REC);
    port_frame_leave(ctx, 0x1AA0);
}

/* PSO3_NetRcv_D5_LargeInfoText (original: 0x800F2F0C, 25 ins): packet 0xD5 (0x1004 bytes copied, no swap):
 * hook(record + 4) - the text starts after the 4-byte header. */
void port_NetRcv_D5_LargeInfoText(CPUState* ctx) {
    const u32 self = ctx->gpr[3], pkt = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x1010);
    net_copy(ctx, sp + STK_REC, pkt, 0x1004);
    const u32 hook = net_hook(ctx, self, HOOK_D5);
    if (hook) guest_call(ctx, hook, sp + STK_REC4);
    port_frame_leave(ctx, 0x1010);
}

/* PSO3_NetRcv_C5_RankingEntries2 (original: 0x800F3634, 31 ins): packet 0xC5 (0xD54 bytes): copy, swap,
 * hook(record + 4, u8 record[1]). */
void port_NetRcv_C5_RankingEntries2(CPUState* ctx) {
    const u32 self = ctx->gpr[3], pkt = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0xD70);
    net_copy(ctx, sp + STK_REC, pkt, 0xD54);
    guest_call(ctx, K_BS16At2And32Alt6, sp + STK_REC);
    const u32 hook = net_hook(ctx, self, HOOK_C5);
    if (hook) guest_call(ctx, hook, sp + STK_REC4, g_u8(ctx, sp + STK_REC_BYTE1));
    port_frame_leave(ctx, 0xD70);
}

/* PSO3_NetRcv_8A_Cmd8A (original: 0x800F3FE4, 30 ins): packet 0x8A (0x14 bytes): copy, swap, hook(record + 4). */
void port_NetRcv_8A_Cmd8A(CPUState* ctx) {
    const u32 self = ctx->gpr[3], pkt = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x30);
    net_copy(ctx, sp + STK_REC, pkt, 0x14);
    guest_call(ctx, K_BS16At2_Thunk18, sp + STK_REC);
    const u32 hook = net_hook(ctx, self, HOOK_8A);
    if (hook) guest_call(ctx, hook, sp + STK_REC4);
    port_frame_leave(ctx, 0x30);
}

/* PSO3_Net_RcvTradeList (original: 0x800F3028, 35 ins): trade-list packet (0x288 bytes, copied to frame +0x88):
 * swap, format a debug string "..%d..%d" from the two u16 at +4 and +6 into frame +8 (sprintf, result unused),
 * hook(record). */
void port_Net_RcvTradeList(CPUState* ctx) {
    const u32 self = ctx->gpr[3], pkt = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x320);
    net_copy(ctx, sp + STK_TRADE_REC, pkt, 0x288);
    guest_call(ctx, K_BS16At2And16Alt7, sp + STK_TRADE_REC);
    guest_call(ctx, K_sprintf, sp + STK_TRADE_TEXT, LISADDI(-0x7fc1, -0x6e8), g_u16(ctx, sp + STK_TRADE_U16_B), g_u16(ctx, sp + STK_TRADE_U16_A));
    const u32 hook = net_hook(ctx, self, HOOK_TRADELIST);
    if (hook) guest_call(ctx, hook, sp + STK_TRADE_REC);
    port_frame_leave(ctx, 0x320);
}

/* PSO3_NetRcv_E8_BattleStartConfig (original: 0x800F1AF8, 31 ins): packet 0xE8: copy the lobby record, swap, copy its
 * 0x80-byte config (record + 4) to 0x804A605C, set this+0x3914 = 1, hook(record), then destroy the temporary
 * record array (Array_DestroyAndFreeC(record, -1)). */
void port_NetRcv_E8_BattleStartConfig(CPUState* ctx) {
    const u32 self = ctx->gpr[3], pkt = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x1460);
    guest_call(ctx, K_LobbyRec_CopyOne, sp + STK_REC, pkt);
    guest_call(ctx, K_BS16And32, sp + STK_REC);
    guest_call(ctx, K_memmove, LISADDI(-0x7fb6, 0x605C), sp + STK_REC4, 0x80);
    g_w32(ctx, self + CL_BATTLE_FLAG, 1);
    const u32 hook = net_hook(ctx, self, HOOK_E8);
    if (hook) guest_call(ctx, hook, sp + STK_REC);
    guest_call(ctx, K_Array_DestroyAndFreeC, sp + STK_REC, 0xFFFFFFFFu);
    port_frame_leave(ctx, 0x1460);
}

/* PSO3_NetRcv_E9_UpdateRosterSlot (original: 0x800F1A70, 26 ins): packet 0xE9: copy the first 8 bytes, swap, then
 * hook(s8 record[4], s8 record[5]). */
void port_NetRcv_E9_UpdateRosterSlot(CPUState* ctx) {
    const u32 self = ctx->gpr[3], pkt = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x20);
    g_w32(ctx, sp + STK_REC, g_u32(ctx, pkt));
    g_w32(ctx, sp + STK_REC4, g_u32(ctx, pkt + 4));
    guest_call(ctx, K_BS16At2_Thunk25, sp + STK_REC);
    const u32 hook = net_hook(ctx, self, HOOK_E9);
    if (hook) guest_call(ctx, hook, (u32)g_s8(ctx, sp + STK_REC4), (u32)g_s8(ctx, sp + STK_REC5));
    port_frame_leave(ctx, 0x20);
}

/* PSO3_NetRcv_AB_LoadPlayerExtraData (original: 0x800F2B04, 20 ins): packet 0xAB: swap the packet IN PLACE
 * (size and the u16 at +4), then hook(u16 pkt[4]). */
void port_NetRcv_AB_LoadPlayerExtraData(CPUState* ctx) {
    const u32 self = ctx->gpr[3], pkt = ctx->gpr[4];
    guest_call(ctx, K_BS16At2And16Alt27, pkt);
    const u32 hook = net_hook(ctx, self, HOOK_AB);
    if (hook) guest_call(ctx, hook, g_u16(ctx, pkt + 4));
}

/* PSO3_NetRcv_AC_CmdAC (original: 0x800F2A68, 14 ins): packet 0xAC: if pkt[1] == 0 finish the online quest menu,
 * else set the flag byte this+0x2A = 1. */
void port_NetRcv_AC_CmdAC(CPUState* ctx) {
    const u32 self = ctx->gpr[3], pkt = ctx->gpr[4];
    if (g_u8(ctx, pkt + 1) == 0) guest_call(ctx, K_OnlineQuestMenu_Finish, self);
    else g_w8(ctx, self + CL_QUEST_FLAG, 1);
}

/* PSO3_NetRcv_D7_CmdD7 (original: 0x800F2DC0, 8 ins): packet 0xD7: sets the flag word r13-0x4B68 to 1
 * (inlined Global_Set4b68One). */
void port_NetRcv_D7_CmdD7(CPUState* ctx) {
    g_w32(ctx, G_NET_RCV_D7_FLAG, 1);
}

/* =====================================================================================
 *  4-byte replies: {cmd, value byte at +1, u16 size}
 * ===================================================================================== */

/* PSO3_NetRcv_DA_LobbySessionState (original: 0x800F2D6C, 21 ins): packet 0xDA: hook(u8 value). */
void port_NetRcv_DA_LobbySessionState(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 rec = short_reply_prepare(ctx, sp, ctx->gpr[4]);
    const u32 hook = net_hook(ctx, self, HOOK_DA);
    if (hook) guest_call(ctx, hook, g_u8(ctx, rec + 1));
    port_frame_leave(ctx, 0x20);
}

/* PSO3_NetRcv_D4_MatchResultResponse (original: 0x800F2FD4, 21 ins): packet 0xD4: hook(u8 value). */
void port_NetRcv_D4_MatchResultResponse(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 rec = short_reply_prepare(ctx, sp, ctx->gpr[4]);
    const u32 hook = net_hook(ctx, self, HOOK_D4);
    if (hook) guest_call(ctx, hook, g_u8(ctx, rec + 1));
    port_frame_leave(ctx, 0x20);
}

/* PSO3_NetRcv_D1_TradeStateUpdate (original: 0x800F3178, 21 ins): packet 0xD1: hook(u8 value). */
void port_NetRcv_D1_TradeStateUpdate(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 rec = short_reply_prepare(ctx, sp, ctx->gpr[4]);
    const u32 hook = net_hook(ctx, self, HOOK_D1);
    if (hook) guest_call(ctx, hook, g_u8(ctx, rec + 1));
    port_frame_leave(ctx, 0x20);
}

/* PSO3_NetRcv_97_SaveEnableCharSelect (original: 0x800F4A90, 21 ins): packet 0x97: hook(u8 value). */
void port_NetRcv_97_SaveEnableCharSelect(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 rec = short_reply_prepare(ctx, sp, ctx->gpr[4]);
    const u32 hook = net_hook(ctx, self, HOOK_97);
    if (hook) guest_call(ctx, hook, g_u8(ctx, rec + 1));
    port_frame_leave(ctx, 0x20);
}

/* PSO3_NetRcv_95_RequestCharData (original: 0x800F4E2C, 20 ins): packet 0x95: hook() - it is called with
 * r3 = this + 0x10000 (a leftover of the hook address computation). */
void port_NetRcv_95_RequestCharData(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    short_reply_prepare(ctx, sp, ctx->gpr[4]);
    const u32 hook = net_hook(ctx, self, HOOK_95);
    if (hook) guest_call(ctx, hook, self + 0x10000u);
    port_frame_leave(ctx, 0x20);
}

/* the result-code replies: store the value byte at this+0x390C, then hook(value) */
static void result_reply(CPUState* ctx, s32 hookSlot) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 rec = short_reply_prepare(ctx, sp, ctx->gpr[4]);
    g_w32(ctx, self + CL_RESULT_CODE, g_u8(ctx, rec + 1));
    const u32 hook = net_hook(ctx, self, hookSlot);
    if (hook) guest_call(ctx, hook, g_u8(ctx, rec + 1));
    port_frame_leave(ctx, 0x20);
}

/* PSO3_NetRcv_9C_RegisterResult (original: 0x800F397C, 23 ins): packet 0x9C: result byte -> this+0x390C, hook(result). */
void port_NetRcv_9C_RegisterResult(CPUState* ctx) { result_reply(ctx, HOOK_9C); }

/* PSO3_NetRcv_9A_LicenseVerifyResult (original: 0x800F3C80, 23 ins): packet 0x9A: as 9C with the license hook. */
void port_NetRcv_9A_LicenseVerifyResult(CPUState* ctx) { result_reply(ctx, HOOK_9A); }

/* PSO3_NetRcv_92_NameCheckResult2 (original: 0x800F4E7C, 23 ins): packet 0x92: as 9C. */
void port_NetRcv_92_NameCheckResult2(CPUState* ctx) { result_reply(ctx, HOOK_92); }

/* PSO3_NetRcv_18_90_LicenseResult (original: 0x800F5008, 23 ins): packets 0x18 / 0x90: as 9A. */
void port_NetRcv_18_90_LicenseResult(CPUState* ctx) { result_reply(ctx, HOOK_90); }

/* PSO3_NetRcv_B1_ServerTime (original: 0x800F480C, 42 ins): packet 0xB1 (0x20 bytes): the three bytes at packet
 * +0x1D..+0x1F (record +0x25..+0x27) are packed into the word r13-0x555C (b0 | b1 << 8 | b2 << 16; the original
 * writes it in four steps and the sign-extension of b0 / b2 is masked away), then swap and hook(record + 4). */
void port_NetRcv_B1_ServerTime(CPUState* ctx) {
    const u32 self = ctx->gpr[3], pkt = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x30);
    net_copy(ctx, sp + STK_REC, pkt, 0x20);
    const u32 b0 = g_u8(ctx, sp + STK_TIME_B0), b1 = g_u8(ctx, sp + STK_TIME_B1), b2 = g_u8(ctx, sp + STK_TIME_B2);
    u32 v = (b1 << 8) | b0;
    g_w32(ctx, G_NET_SERVER_TIME, 0);
    g_w32(ctx, G_NET_SERVER_TIME, b0);
    g_w32(ctx, G_NET_SERVER_TIME, v);
    v = (v & ~0x00FF0000u) | ((b2 << 16) & 0x00FF0000u);
    g_w32(ctx, G_NET_SERVER_TIME, v);
    guest_call(ctx, K_BS16At2_Thunk17, sp + STK_REC);
    const u32 hook = net_hook(ctx, self, HOOK_B1);
    if (hook) guest_call(ctx, hook, sp + STK_REC4);
    port_frame_leave(ctx, 0x30);
}

/* PSO3_NetRcv_9F_Cmd9F (original: 0x800F2CAC, 30 ins): packet 0x9F reply: SENDS a 0x24-byte packet {0x9F, 0, size 0x24,
 * 0x20 bytes copied from this+0x5FE8} through connection->send. Network side effect. */
void port_NetRcv_9F_Cmd9F(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x40);
    guest_call(ctx, K_memset, sp + STK_REC, 0, 0x24);
    g_w8(ctx, sp + STK_REC, 0x9F);
    g_w16(ctx, sp + STK_REC_SIZE, 0x24);
    guest_call(ctx, K_Struct20_CopyRows, sp + STK_REC4, self + CL_ROWS20);
    guest_call(ctx, K_BS16At2_Thunk23, sp + STK_REC);
    const u32 conn = g_u32(ctx, self + CL_CONN);
    guest_call(ctx, g_u32(ctx, g_u32(ctx, self + CL_CONN) + CONN_VT_SEND), self, sp + STK_REC, 0x24);
    (void)conn;
    port_frame_leave(ctx, 0x40);
}

/* =====================================================================================
 *  Server init (0x02 and 0x17 / 0x9B): check the copyright string, answer with the login record
 * ===================================================================================== */

/* strncpy of one fixed-size field of the client object into the reply */
static void put_field(CPUState* ctx, u32 dst, u32 src, u32 n) { guest_call(ctx, K_strncpy, dst, src, n); }

/* PSO3_NetRcv_02_ServerInitAndLogin (original: 0x800F39D8, 127 ins): packet 0x02 (server init, 0x4C bytes): compare the
 * copyright text at record +4 with the expected string (pointer r13-0x7A68). Match: hand the two key words
 * (record +0x44 / +0x48) to the encryption objects at this+0x30BC and this+0x2884, set this+0x38F4 = 1 and SEND the
 * login record (cmd 0x9E, 0x150 bytes if this+0x3918 != 0, else 0xEC bytes) built from the client object's
 * account fields. No match: disconnect (vtable slot 0x1C). Always clears this+0x3918. Network side effect. */
void media_login_marker(CPUState* ctx, u32 pkt); /* media.c */
void port_NetRcv_02_ServerInitAndLogin(CPUState* ctx) {
    const u32 self = ctx->gpr[3], pkt = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x1B0);
    net_copy(ctx, sp + STK_REC, pkt, 0x4C);
    guest_call(ctx, K_BS16At2And32Alt20, sp + STK_REC);
    if (guest_call(ctx, K_strcmp, g_u32(ctx, G_PTR_STR_DC_LOBBY_SERVER_BANNER), sp + STK_REC4) == 0) {
        const u32 out = sp + STK_LOGIN_OUT;
        guest_call(ctx, K_Object_Set834AndUpdate, self + CL_KEY_OBJ_A, g_u32(ctx, sp + STK_KEY_A));
        guest_call(ctx, K_Object_Set834AndUpdate, self + CL_KEY_OBJ_B, g_u32(ctx, sp + STK_KEY_B));
        g_w32(ctx, self + CL_INIT_DONE, 1);
        guest_call(ctx, K_NopAndConstructArray, out);
        guest_call(ctx, K_memset, out, 0, 0x150);
        g_w8(ctx, out, 0x9E);
        g_w8(ctx, out + 1, g_u32(ctx, self + CL_LOGIN_BYTE1));
        guest_call(ctx, K_Copy8Bytes, out + LOGIN_REC_ID8, self + CL_LOGIN_ID8);
        guest_call(ctx, K_Struct_Copy2WordsH, out + LOGIN_REC_WORDS, self + CL_LOGIN_WORDS);
        g_w32(ctx, out + LOGIN_REC_U16, g_u16(ctx, self + CL_LOGIN_U16));
        g_w8(ctx, out + LOGIN_REC_BYTE19, g_u32(ctx, self + CL_LOGIN_BYTE19));
        put_field(ctx, sp + 0x70, self + CL_STR_A, 0x10);
        put_field(ctx, sp + 0x80, self + CL_STR_B, 0x10);
        put_field(ctx, sp + 0x90, self + CL_STR_C, 0x10);
        put_field(ctx, sp + 0xA0, self + CL_STR_D, 0x10);
        put_field(ctx, sp + 0xB0, self + CL_STR_E, 0x30);
        put_field(ctx, sp + 0xE0, self + CL_STR_F, 0x30);
        put_field(ctx, sp + 0x110, self + CL_STR_H, 0x10);
        guest_call(ctx, K_Struct20_CopyRows, sp + 0x120, self + CL_ROWS20);
        if (g_s32(ctx, self + CL_LOGIN_FLAG) != 0) {
            g_w8(ctx, out + LOGIN_REC_LONG, 1);
            guest_call(ctx, K_NetConfig_Copy, sp + 0x140, LISADDI(-0x7fb6, 0x5FF8));
            g_w16(ctx, out + 2, 0x150);
            guest_call(ctx, K_BSMultiAlt2, out);
            media_login_marker(ctx, out);
            conn_send(ctx, self, out, 0x150);
        } else {
            g_w16(ctx, out + 2, 0xEC);
            guest_call(ctx, K_BSMultiAlt2, out);
            media_login_marker(ctx, out);
            conn_send(ctx, self, out, 0xEC);
        }
    } else {
        guest_call(ctx, g_u32(ctx, g_u32(ctx, self + CL_CONN) + CONN_VT_DISCONNECT), self);
    }
    g_w32(ctx, self + CL_LOGIN_FLAG, 0);
    port_frame_leave(ctx, 0x1B0);
}

/* PSO3_NetRcv_17_9B_ServerInitGC (original: 0x800F3CDC, 94 ins): packets 0x17 / 0x9B (GameCube server init): same
 * check against the string at r13-0x7A64; on a match SENDS the 0xE0-byte login record (cmd 0xDB, fields from the
 * client object), otherwise disconnects (slot 0x1C). Network side effect. */
void port_NetRcv_17_9B_ServerInitGC(CPUState* ctx) {
    const u32 self = ctx->gpr[3], pkt = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x140);
    net_copy(ctx, sp + STK_REC, pkt, 0x4C);
    guest_call(ctx, K_BS16At2And32Alt20, sp + STK_REC);
    if (guest_call(ctx, K_strcmp, g_u32(ctx, G_PTR_STR_DC_PORT_MAP_BANNER), sp + STK_REC4) == 0) {
        const u32 out = sp + STK_LOGIN_OUT;
        guest_call(ctx, K_Object_Set834AndUpdate, self + CL_KEY_OBJ_A, g_u32(ctx, sp + STK_KEY_A));
        guest_call(ctx, K_Object_Set834AndUpdate, self + CL_KEY_OBJ_B, g_u32(ctx, sp + STK_KEY_B));
        g_w32(ctx, self + CL_INIT_DONE, 1);
        guest_call(ctx, K_Object_ReleaseSub44, out);
        guest_call(ctx, K_memset, out, 0, 0xE0);
        g_w8(ctx, out, 0xDB);
        g_w16(ctx, out + 2, 0xE0);
        put_field(ctx, sp + 0x58, self + CL_STR_A, 0x10);
        put_field(ctx, sp + 0x68, self + CL_STR_B, 0x10);
        put_field(ctx, sp + 0x78, self + CL_STR_C, 0x10);
        put_field(ctx, sp + 0x88, self + CL_STR_D, 0x10);
        guest_call(ctx, K_Struct_Copy2WordsH, sp + 0x98, self + CL_LOGIN_WORDS);
        g_w32(ctx, sp + 0xA0, g_u16(ctx, self + CL_LOGIN_U16));
        put_field(ctx, sp + 0xA4, self + CL_STR_E, 0x30);
        put_field(ctx, sp + 0xD4, self + CL_STR_F, 0x30);
        put_field(ctx, sp + 0x104, self + CL_STR_G, 0x30);
        guest_call(ctx, K_BS16At2And32Alt19, out);
        conn_send(ctx, self, out, 0xE0);
    } else {
        guest_call(ctx, g_u32(ctx, g_u32(ctx, self + CL_CONN) + CONN_VT_DISCONNECT), self);
    }
    port_frame_leave(ctx, 0x140);
}
