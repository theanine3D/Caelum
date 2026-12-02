#include "enhance_ar.h"
/* nksnd2.c - net: client-to-server packet senders (trade, info board, auto reply, choice search,
 * login/register, list requests, server time).  See port.h for the rules of a port.
 *
 * Every sender follows one pattern: build the packet in a local buffer on the guest stack, let a
 * byte-swap helper convert the header (and, for some, body) fields to wire order, then call the
 * network object's "send" virtual function:  obj->vtable(+0x18)->slot at +0x28 (obj, packet, size).
 * Packet header: u8 command, u8 flag/slot, u16 size (bytes, multiple of 4).
 * The helpers (memset, strncpy, byte swaps, structure copies) are still the game's own functions and
 * are called in the original order. */

#include "port.h"

/* `lis rX, hi` followed by `addi rY, rX, lo` (both as the disassembly prints them: signed) */
#define LISADDI(hi, lo) ((((u32)(hi) & 0xFFFFu) << 16) + (u32)(s32)(lo))

/* ---- packet header and stack slots ---- */
enum {
    PKT_FLAG = 1,       /* byte 1 of the packet header (slot / count / flag, depends on the command) */
    PKT_SIZE = 2,       /* u16: packet size in bytes */
    PKT_BODY = 4,       /* first byte after the 4-byte header */
    STK_PKT = 8,        /* sp + 8: the packet buffer on the guest stack (most senders) */
    STK_LOG_TEXT = 8,   /* SndTradeList: sprintf log string (sp + 8), never read afterwards */
    STK_TRADE_PKT = 0x88 /* SndTradeList: the 0x288-byte packet */
};

/* ---- the network object (the first argument of every sender) ---- */
enum {
    NET_VTABLE       = 0x18,    /* pointer to the object's vtable */
    NET_VF_SEND      = 0x28,    /* vtable slot: send(obj, packet, size) */
    NET_CONNECTED    = 0x3910,  /* word: non-zero once the connection is up (several senders do nothing without it) */
    NET_OWN_ID_RECORD   = 0x3900,  /* 8 bytes copied into list-request/login packets */
    NET_LOGIN_TAG = 0x38F8,  /* 8 bytes copied into register/login packets */
    NET_LOGIN_VER  = 0x3908,  /* u16 copied into register/login packets */
    NET_LOGIN_SUB   = 0x3930,  /* word set by the login (packet byte 1) */
    NET_LOGIN_B11     = 0x3934,  /* word whose low byte goes into the register/login packet */
    NET_STR_5EF4     = 0x5EF4,  /* login strings (16 bytes each) */
    NET_STR_5F05     = 0x5F05,
    NET_LOGIN_S1     = 0x5F16,  /* 0x30-byte strings */
    NET_LOGIN_S2     = 0x5F46,
    NET_STR_5F76     = 0x5F76,
    NET_NAME         = 0x5FB6,  /* 16-byte user name (login) */
    NET_STR_5FC6     = 0x5FC6,
    NET_STR_5FD7     = 0x5FD7,
    NET_ROWS_5FE8    = 0x5FE8   /* 4 x 8 bytes copied by Struct20_CopyRows */
};

/* ---- offsets inside the packets / records built below ---- */
enum {
    PKT_96_B      = 8,      /* Snd96: second word */
    TRADE_REC_HW4 = 4,      /* offer record: halfword (logged) */
    TRADE_REC_HW6 = 6,      /* offer record: halfword (logged) */
    PKT_9E_TAG    = 0xC,    /* login 9E: 8-byte tag from NET_LOGIN_TAG */
    PKT_9E_VER    = 0x14,   /* login 9E: version word */
    PKT_9E_B19    = 0x19,   /* login 9E: byte from NET_LOGIN_B11 */
    PKT_9E_STR1   = 0x1C,   /* login 9E: 16-byte strings */
    PKT_9E_STR2   = 0x2C,
    PKT_9E_STR3   = 0x3C,
    PKT_9E_STR4   = 0x4C,
    PKT_9E_LS1    = 0x5C,   /* login 9E: 0x30-byte strings */
    PKT_9E_LS2    = 0x8C,
    PKT_9E_NAME   = 0xBC,   /* login 9E: user name */
    PKT_9E_ROWS   = 0xCC,   /* login 9E: row block */
    PKT_9C_VER    = 0xC,    /* register 9C: version word */
    PKT_9C_B11    = 0x11,   /* register 9C: byte from NET_LOGIN_B11 */
    PKT_9C_LS1    = 0x14,   /* register 9C: 0x30-byte strings */
    PKT_9C_LS2    = 0x44,
    PKT_9C_LS3    = 0x74
};

static const u32 K_memset  = SDK_memset;
static const u32 K_strncpy = SDK_strncpy;
static const u32 K_strlen  = SDK_strlen;
static const u32 K_sprintf = SDK_sprintf;

static const u32 K_ByteSwap16AtPlus2_Dup    = PSO3_ByteSwap16AtPlus2_Dup;    /* swaps the u16 at packet+2 */
static const u32 K_ByteSwap16At2And16Alt7   = PSO3_ByteSwap16At2And16Alt7;    /* trade list: +2, +4, +6 halfwords, 32 rows of word at +8+0x14*i */
static const u32 K_ByteSwap16At2_Thunk21    = PSO3_ByteSwap16At2_Thunk21;
static const u32 K_ByteSwap16At2_Thunk19    = PSO3_ByteSwap16At2_Thunk19;
static const u32 K_ByteSwap16At2And32Alt3   = PSO3_ByteSwap16At2And32Alt3;    /* blocked senders: +2 halfword, byte[1] words from +4 (max 0x1e) */
static const u32 K_ByteSwap16At2And32Alt23  = PSO3_ByteSwap16At2And32Alt23;
static const u32 K_ByteSwapU16At2U32At4Alt8 = PSO3_ByteSwapU16At2U32At4Alt8;
static const u32 K_ByteSwap16At2And32Alt18  = PSO3_ByteSwap16At2And32Alt18;
static const u32 K_ByteSwap16At2And32Alt17  = PSO3_ByteSwap16At2And32Alt17;
static const u32 K_ByteSwap16At2And32Alt16  = PSO3_ByteSwap16At2And32Alt16;
static const u32 K_ByteSwapMultiAlt2        = PSO3_ByteSwapMultiAlt2;

static const u32 K_Nop_Thunk8           = PSO3_Nop_Thunk8;
static const u32 K_Struct1c_CopyWords2  = PSO3_Struct1c_CopyWords2;
static const u32 K_Object_ReleaseSub4B  = PSO3_Object_ReleaseSub4B;
static const u32 K_Struct_Copy2WordsH   = PSO3_Struct_Copy2WordsH;
static const u32 K_NopAndConstructArray = PSO3_NopAndConstructArray;
static const u32 K_Struct20_CopyRows    = PSO3_Struct20_CopyRows;
static const u32 K_Copy8Bytes           = PSO3_Copy8Bytes;

/* The network object's send virtual function: send(obj, packet, size).  Returns its result. */
static u32 net_send(CPUState* ctx, u32 obj, u32 pkt, u32 size) {
    const u32 vtable = g_u32(ctx, obj + NET_VTABLE);
    const u32 fn = g_u32(ctx, vtable + NET_VF_SEND);
    return guest_call(ctx, fn, obj, pkt, size);
}

/* Header of a 4-byte packet on the guest stack at `pkt`: command, byte 1, size 4; then the halfword swap. */
static void net_header4(CPUState* ctx, u32 pkt, u32 cmd, u32 b1) {
    g_w8(ctx, pkt, cmd);
    g_w8(ctx, pkt + PKT_FLAG, b1);
    g_w16(ctx, pkt + PKT_SIZE, 4);
    guest_call(ctx, K_ByteSwap16AtPlus2_Dup, pkt);
}

/* ---- skipped functions ----
 * none: all 23 functions of the list are ported below. */

/* 0x800F2F70 PSO3_Net_SndD4_TradeCancel (25 instructions)
 * Packet D4 (cancel the item trade), 4 bytes: [cmd=D4][0][size=4].  Always sent.  r3 = net object. */
void port_Net_SndD4_TradeCancel(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    net_header4(ctx, sp + STK_PKT, 0xD4, 0);
    ctx->gpr[3] = net_send(ctx, obj, sp + STK_PKT, 4);
    port_frame_leave(ctx, 0x20);
}

/* 0x800F3114 PSO3_Net_SndD2_TradeConfirm (25 instructions)
 * Packet D2 (confirm the item trade), 4 bytes: [cmd=D2][0][size=4].  Always sent.  r3 = net object. */
void port_Net_SndD2_TradeConfirm(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    net_header4(ctx, sp + STK_PKT, 0xD2, 0);
    ctx->gpr[3] = net_send(ctx, obj, sp + STK_PKT, 4);
    port_frame_leave(ctx, 0x20);
}

/* 0x800F31CC PSO3_Net_SndTradeList (42 instructions)
 * Packet D0 (the trade item list), 0x288 bytes: [cmd=D0][0][size=0x288] + body copied from the offer
 * record.  r3 = net object, r4 = offer record (0x288 bytes; its halfwords at +4 and +6 are first
 * formatted with sprintf into a log string at sp+8, which nothing reads afterwards).  Always sent. */
void port_Net_SndTradeList(CPUState* ctx) {
    const u32 obj = ctx->gpr[3], rec = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x320);
    const u32 pkt = sp + STK_TRADE_PKT;
    guest_call(ctx, K_sprintf, sp + STK_LOG_TEXT, LISADDI(-0x7fc1, -0x6d4), g_u16(ctx, rec + TRADE_REC_HW6), g_u16(ctx, rec + TRADE_REC_HW4));
    for (u32 i = 0; i < 0x288; i += 4) g_w32(ctx, pkt + i, g_u32(ctx, rec + i));    /* the whole record, word by word */
    g_w8(ctx, pkt, 0xD0);
    g_w8(ctx, pkt + PKT_FLAG, 0);
    g_w16(ctx, pkt + PKT_SIZE, 0x288);
    guest_call(ctx, K_ByteSwap16At2And16Alt7, pkt);
    ctx->gpr[3] = net_send(ctx, obj, pkt, 0x288);
    port_frame_leave(ctx, 0x320);
}

/* 0x800F3274 PSO3_Net_SndD9_InfoBoardWrite (39 instructions)
 * Packet D9 (write the info board): [cmd=D9][0][size] + zero-padded text (up to 0xAC bytes at +4).
 * size = (strlen(text) + 8) rounded down to a multiple of 4; the same value is the send length.
 * r3 = net object, r4 = text (guest string).  Always sent. */
void port_Net_SndD9_InfoBoardWrite(CPUState* ctx) {
    const u32 obj = ctx->gpr[3], text = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0xD0);
    const u32 pkt = sp + STK_PKT;
    guest_call(ctx, K_memset, pkt, 0, 0xB0);
    g_w8(ctx, pkt, 0xD9);
    g_w8(ctx, pkt + PKT_FLAG, 0);
    guest_call(ctx, K_strncpy, pkt + PKT_BODY, text, 0xAC);
    enhance_ar_info_text(ctx, pkt + PKT_BODY,0xAC);
    const u32 len = guest_call(ctx, K_strlen, pkt + PKT_BODY) + 8;
    g_w16(ctx, pkt + PKT_SIZE, len & 0xFFFCu);
    guest_call(ctx, K_ByteSwap16At2_Thunk21, pkt);
    ctx->gpr[3] = net_send(ctx, obj, pkt, len & ~3u);
    port_frame_leave(ctx, 0xD0);
}

/* 0x800F33C8 PSO3_Net_SndD8_InfoBoardRequest (29 instructions)
 * Packet D8 (request the info board), 4 bytes: [cmd=D8][0][size=4].  Always sent.  r3 = net object. */
void port_Net_SndD8_InfoBoardRequest(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    guest_call(ctx, K_memset, sp + STK_PKT, 0, 4);
    net_header4(ctx, sp + STK_PKT, 0xD8, 0);
    ctx->gpr[3] = net_send(ctx, obj, sp + STK_PKT, 4);
    port_frame_leave(ctx, 0x20);
}

/* 0x800F343C PSO3_Net_SndC8_DisableAutoReply (25 instructions)
 * Packet C8 (switch the auto-reply off), 4 bytes: [cmd=C8][0][size=4].  Always sent.  r3 = net object. */
void port_Net_SndC8_DisableAutoReply(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    net_header4(ctx, sp + STK_PKT, 0xC8, 0);
    ctx->gpr[3] = net_send(ctx, obj, sp + STK_PKT, 4);
    port_frame_leave(ctx, 0x20);
}

/* 0x800F34A0 PSO3_Net_SndC7_AutoReplyText (42 instructions)
 * Packet C7 (set the auto-reply text): [cmd=C7][0][size] + text (up to 0x1FF bytes at +4), size =
 * (strlen + 8) rounded down to a multiple of 4.  Only when connected (obj+0x3910 != 0).
 * r3 = net object, r4 = text. */
void port_Net_SndC7_AutoReplyText(CPUState* ctx) {
    const u32 obj = ctx->gpr[3], text = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x220);
    const u32 pkt = sp + STK_PKT;
    if (g_u32(ctx, obj + NET_CONNECTED) != 0) {
        guest_call(ctx, K_memset, pkt, 0, 0x204);
        g_w8(ctx, pkt, 0xC7);
        g_w8(ctx, pkt + PKT_FLAG, 0);
        guest_call(ctx, K_strncpy, pkt + PKT_BODY, text, 0x1FF);
        enhance_ar_info_text(ctx, pkt + PKT_BODY,0xAC);
    const u32 len = guest_call(ctx, K_strlen, pkt + PKT_BODY) + 8;
        g_w16(ctx, pkt + PKT_SIZE, len & 0xFFFCu);
        guest_call(ctx, K_ByteSwap16At2_Thunk19, pkt);
        ctx->gpr[3] = net_send(ctx, obj, pkt, len & ~3u);
    }
    port_frame_leave(ctx, 0x220);
}

/* 0x800F3568 PSO3_Net_SndC6_BlockedSenders (27 instructions)
 * Packet C6 (the blocked-senders list), 0x7C bytes, built IN PLACE in the caller's buffer:
 * [cmd=C6][byte 1 left as the caller set it = entry count][size=0x7C] + entries.  Only when connected.
 * r3 = net object, r4 = packet buffer. */
void port_Net_SndC6_BlockedSenders_nksnd2(CPUState* ctx) {
    const u32 obj = ctx->gpr[3], pkt = ctx->gpr[4];
    if (g_u32(ctx, obj + NET_CONNECTED) != 0) {
        g_w8(ctx, pkt, 0xC6);
        g_w16(ctx, pkt + PKT_SIZE, 0x7C);
        guest_call(ctx, K_ByteSwap16At2And32Alt3, pkt);
        ctx->gpr[3] = net_send(ctx, obj, pkt, 0x7C);
    }
}

/* 0x800F3700 PSO3_Net_Snd9E_LoginWithName (84 instructions)
 * Packet 9E (login with name), 0x150 bytes: [cmd=9E][byte 1 = low byte of the flag at obj+0x3930][size=0x150]
 * then the 8-byte access key (+4), 8-byte serial (+0xC), halfword (+0x14), byte (+0x19), row block (+0xCC),
 * and the strings at +0x1C, +0x2C, +0x3C, +0x4C (16 each), +0x5C, +0x8C (0x30 each), +0xBC (name, 16).
 * r3 = net object, r4 = user name (copied into obj+0x5FB6, 16 bytes), r5 = the login flag stored at
 * obj+0x3930.  Always sent.  Returns 0 in r3. */
void media_login_marker(CPUState* ctx, u32 pkt); /* media.c */
void port_Net_Snd9E_LoginWithName(CPUState* ctx) {
    const u32 obj = ctx->gpr[3], name = ctx->gpr[4], flag = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x170);
    const u32 pkt = sp + STK_PKT;
    guest_call(ctx, K_memset, obj + NET_NAME, 0, 0x10);
    guest_call(ctx, K_strncpy, obj + NET_NAME, name, 0x10);
    g_w32(ctx, obj + NET_LOGIN_SUB, flag);
    guest_call(ctx, K_NopAndConstructArray, pkt);
    guest_call(ctx, K_memset, pkt, 0, 0x150);
    g_w8(ctx, pkt, 0x9E);
    guest_call(ctx, K_Copy8Bytes, pkt + PKT_BODY, obj + NET_OWN_ID_RECORD);
    g_w8(ctx, pkt + PKT_FLAG, g_u32(ctx, obj + NET_LOGIN_SUB));
    g_w16(ctx, pkt + PKT_SIZE, 0x150);
    guest_call(ctx, K_Struct_Copy2WordsH, pkt + PKT_9E_TAG, obj + NET_LOGIN_TAG);
    g_w32(ctx, pkt + PKT_9E_VER, g_u16(ctx, obj + NET_LOGIN_VER));
    g_w8(ctx, pkt + PKT_9E_B19, g_u32(ctx, obj + NET_LOGIN_B11));
    guest_call(ctx, K_Struct20_CopyRows, pkt + PKT_9E_ROWS, obj + NET_ROWS_5FE8);
    guest_call(ctx, K_strncpy, pkt + PKT_9E_STR1, obj + NET_STR_5EF4, 0x10);
    guest_call(ctx, K_strncpy, pkt + PKT_9E_STR2, obj + NET_STR_5F05, 0x10);
    guest_call(ctx, K_strncpy, pkt + PKT_9E_STR3, obj + NET_STR_5FC6, 0x10);
    guest_call(ctx, K_strncpy, pkt + PKT_9E_STR4, obj + NET_STR_5FD7, 0x10);
    guest_call(ctx, K_strncpy, pkt + PKT_9E_LS1, obj + NET_LOGIN_S1, 0x30);
    guest_call(ctx, K_strncpy, pkt + PKT_9E_LS2, obj + NET_LOGIN_S2, 0x30);
    guest_call(ctx, K_strncpy, pkt + PKT_9E_NAME, obj + NET_NAME, 0x10);
    guest_call(ctx, K_ByteSwapMultiAlt2, pkt);
    media_login_marker(ctx, pkt);
    net_send(ctx, obj, pkt, 0x150);
    ctx->gpr[3] = 0;
    port_frame_leave(ctx, 0x170);
}

/* 0x800F407C PSO3_Net_Snd89_ArrowColor (24 instructions)
 * Packet 89 (set the lobby arrow colour), 4 bytes: [cmd=89][byte 1 = colour][size=4].  Always sent.
 * r3 = net object, r4 = colour (low byte). */
void port_Net_Snd89_ArrowColor(CPUState* ctx) {
    const u32 obj = ctx->gpr[3], color = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x20);
    net_header4(ctx, sp + STK_PKT, 0x89, color);
    ctx->gpr[3] = net_send(ctx, obj, sp + STK_PKT, 4);
    port_frame_leave(ctx, 0x20);
}

/* 0x800F4540 PSO3_Net_SndC3_ChoiceSearchQueryB (36 instructions)
 * Packet C3 (choice-search query, second form), 0x1C bytes: [cmd=C3][0][size=0x1C] + 24 bytes of query
 * copied from the record into +4.  Only when connected.  r3 = net object, r4 = query record. */
void port_Net_SndC3_ChoiceSearchQueryB(CPUState* ctx) {
    const u32 obj = ctx->gpr[3], query = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x30);
    const u32 pkt = sp + STK_PKT;
    if (g_u32(ctx, obj + NET_CONNECTED) != 0) {
        guest_call(ctx, K_memset, pkt, 0, 0x1C);
        g_w8(ctx, pkt, 0xC3);
        g_w8(ctx, pkt + PKT_FLAG, 0);
        g_w16(ctx, pkt + PKT_SIZE, 0x1C);
        guest_call(ctx, K_Struct1c_CopyWords2, pkt + PKT_BODY, query);
        guest_call(ctx, K_ByteSwap16At2And32Alt23, pkt);
        ctx->gpr[3] = net_send(ctx, obj, pkt, 0x1C);
    }
    port_frame_leave(ctx, 0x30);
}

/* 0x800F4604 PSO3_Net_SndC2_ChoiceSearchQuery (36 instructions)
 * Packet C2 (choice-search query), 0x1C bytes: [cmd=C2][0][size=0x1C] + 24 bytes of query copied from
 * the record into +4.  Only when connected.  r3 = net object, r4 = query record. */
void port_Net_SndC2_ChoiceSearchQuery(CPUState* ctx) {
    const u32 obj = ctx->gpr[3], query = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x30);
    const u32 pkt = sp + STK_PKT;
    if (g_u32(ctx, obj + NET_CONNECTED) != 0) {
        guest_call(ctx, K_memset, pkt, 0, 0x1C);
        g_w8(ctx, pkt, 0xC2);
        g_w8(ctx, pkt + PKT_FLAG, 0);
        g_w16(ctx, pkt + PKT_SIZE, 0x1C);
        guest_call(ctx, K_Struct1c_CopyWords2, pkt + PKT_BODY, query);
        guest_call(ctx, K_ByteSwap16At2And32Alt23, pkt);
        ctx->gpr[3] = net_send(ctx, obj, pkt, 0x1C);
    }
    port_frame_leave(ctx, 0x30);
}

/* 0x800F478C PSO3_Net_SndC0_ChoiceSearchOptionsReq (32 instructions)
 * Packet C0 (request the choice-search options), 4 bytes: [cmd=C0][0][size=4].  Only when connected.
 * r3 = net object. */
void port_Net_SndC0_ChoiceSearchOptionsReq(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    if (g_u32(ctx, obj + NET_CONNECTED) != 0) {
        guest_call(ctx, K_memset, sp + STK_PKT, 0, 4);
        net_header4(ctx, sp + STK_PKT, 0xC0, 0);
        ctx->gpr[3] = net_send(ctx, obj, sp + STK_PKT, 4);
    }
    port_frame_leave(ctx, 0x20);
}

/* 0x800F48D4 PSO3_Net_SndB1_ServerTimeRequest (28 instructions)
 * Packet B1 (request the server time), 4 bytes: [cmd=B1][0][size=4].  Only when connected.  r3 = net object. */
void port_Net_SndB1_ServerTimeRequest(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    if (g_u32(ctx, obj + NET_CONNECTED) != 0) {
        net_header4(ctx, sp + STK_PKT, 0xB1, 0);
        ctx->gpr[3] = net_send(ctx, obj, sp + STK_PKT, 4);
    }
    port_frame_leave(ctx, 0x20);
}

/* 0x800F4944 PSO3_Net_Snd99_ServerTimeAck (28 instructions)
 * Packet 99 (acknowledge the server time), 4 bytes: [cmd=99][0][size=4].  Only when connected.  r3 = net object. */
void port_Net_Snd99_ServerTimeAck(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    if (g_u32(ctx, obj + NET_CONNECTED) != 0) {
        net_header4(ctx, sp + STK_PKT, 0x99, 0);
        ctx->gpr[3] = net_send(ctx, obj, sp + STK_PKT, 4);
    }
    port_frame_leave(ctx, 0x20);
}

/* 0x800F49B4 PSO3_Net_Snd6F_DoneLoading (28 instructions)
 * Packet 6F (finished loading), 4 bytes: [cmd=6F][0][size=4].  Only when connected.  r3 = net object. */
void port_Net_Snd6F_DoneLoading(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    if (g_u32(ctx, obj + NET_CONNECTED) != 0) {
        net_header4(ctx, sp + STK_PKT, 0x6F, 0);
        ctx->gpr[3] = net_send(ctx, obj, sp + STK_PKT, 4);
    }
    port_frame_leave(ctx, 0x20);
}

/* 0x800F4A24 PSO3_Net_SndA9_QuestListCancel (27 instructions)
 * Packet A9 (cancel the quest list), 4 bytes: [cmd=A9][0][size=4].  Always sent.  r3 = net object. */
void port_Net_SndA9_QuestListCancel(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    guest_call(ctx, K_memset, sp + STK_PKT, 0, 4);
    net_header4(ctx, sp + STK_PKT, 0xA9, 0);
    ctx->gpr[3] = net_send(ctx, obj, sp + STK_PKT, 4);
    port_frame_leave(ctx, 0x20);
}

/* 0x800F4AE4 PSO3_Net_Snd96_CharSaveInfo (27 instructions)
 * Packet 96 (character save info), 0xC bytes: [cmd=96][0][size=0xC][u32 a at +4][u32 b at +8].
 * r3 = net object, r4 = a, r5 = b.  Always sent. */
void port_Net_Snd96_CharSaveInfo(CPUState* ctx) {
    const u32 obj = ctx->gpr[3], a = ctx->gpr[4], b = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 pkt = sp + STK_PKT;
    g_w8(ctx, pkt, 0x96);
    g_w8(ctx, pkt + PKT_FLAG, 0);
    g_w16(ctx, pkt + PKT_SIZE, 0xC);
    g_w32(ctx, pkt + PKT_BODY, a);
    g_w32(ctx, pkt + PKT_96_B, b);
    guest_call(ctx, K_ByteSwap16At2And32Alt18, pkt);
    ctx->gpr[3] = net_send(ctx, obj, pkt, 0xC);
    port_frame_leave(ctx, 0x20);
}

/* 0x800F4B8C PSO3_Net_SndA2_QuestListRequest (28 instructions)
 * Packet A2 (request the quest list), 4 bytes: [cmd=A2][0][size=4].  Only when connected.  r3 = net object. */
void port_Net_SndA2_QuestListRequest(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    if (g_u32(ctx, obj + NET_CONNECTED) != 0) {
        net_header4(ctx, sp + STK_PKT, 0xA2, 0);
        ctx->gpr[3] = net_send(ctx, obj, sp + STK_PKT, 4);
    }
    port_frame_leave(ctx, 0x20);
}

/* 0x800F4BFC PSO3_Net_SndA1_BlockListRequest (35 instructions)
 * Packet A1 (request the block list), 0x1C bytes: [cmd=A1][0][size=0x1C] + 8-byte access key (obj+0x3900)
 * at +4.  Only when connected.  r3 = net object. */
void port_Net_SndA1_BlockListRequest(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x30);
    const u32 pkt = sp + STK_PKT;
    if (g_u32(ctx, obj + NET_CONNECTED) != 0) {
        guest_call(ctx, K_Nop_Thunk8, pkt);
        guest_call(ctx, K_memset, pkt, 0, 0x1C);
        g_w8(ctx, pkt, 0xA1);
        g_w16(ctx, pkt + PKT_SIZE, 0x1C);
        guest_call(ctx, K_Copy8Bytes, pkt + PKT_BODY, obj + NET_OWN_ID_RECORD);
        guest_call(ctx, K_ByteSwapU16At2U32At4Alt8, pkt);
        ctx->gpr[3] = net_send(ctx, obj, pkt, 0x1C);
    }
    port_frame_leave(ctx, 0x30);
}

/* 0x800F4CF0 PSO3_Net_SndA0_ShipListRequest (35 instructions)
 * Packet A0 (request the ship list), 0x1C bytes: [cmd=A0][0][size=0x1C] + 8-byte access key (obj+0x3900)
 * at +4.  Only when connected.  r3 = net object. */
void port_Net_SndA0_ShipListRequest(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x30);
    const u32 pkt = sp + STK_PKT;
    if (g_u32(ctx, obj + NET_CONNECTED) != 0) {
        guest_call(ctx, K_Nop_Thunk8, pkt);
        guest_call(ctx, K_memset, pkt, 0, 0x1C);
        g_w8(ctx, pkt, 0xA0);
        g_w16(ctx, pkt + PKT_SIZE, 0x1C);
        guest_call(ctx, K_Copy8Bytes, pkt + PKT_BODY, obj + NET_OWN_ID_RECORD);
        guest_call(ctx, K_ByteSwapU16At2U32At4Alt8, pkt);
        ctx->gpr[3] = net_send(ctx, obj, pkt, 0x1C);
    }
    port_frame_leave(ctx, 0x30);
}

/* 0x800F4D7C PSO3_Net_Snd81_SimpleMail (29 instructions)
 * Packet 81 (simple mail), 0x220 bytes, built IN PLACE in the caller's buffer: [cmd=81][0][size=0x220]
 * + the mail body the caller already filled in.  Only when connected.
 * r3 = net object, r4 = packet buffer. */
void port_Net_Snd81_SimpleMail_nksnd2(CPUState* ctx) {
    const u32 obj = ctx->gpr[3], pkt = ctx->gpr[4];
    if (g_u32(ctx, obj + NET_CONNECTED) != 0) {
        g_w8(ctx, pkt, 0x81);
        g_w8(ctx, pkt + PKT_FLAG, 0);
        g_w16(ctx, pkt + PKT_SIZE, 0x220);
        guest_call(ctx, K_ByteSwap16At2And32Alt17, pkt);
        ctx->gpr[3] = net_send(ctx, obj, pkt, 0x220);
    }
}

/* 0x800F4ED8 PSO3_Net_Snd9C_Register (48 instructions)
 * Packet 9C (register), 0xA4 bytes: [cmd=9C][0][size=0xA4], 8-byte serial (+4 from obj+0x38F8),
 * halfword (+0xC), byte (+0x11) and three 0x30-byte strings at +0x14, +0x44, +0x74.
 * r3 = net object.  Always sent. */
void port_Net_Snd9C_Register(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0xC0);
    const u32 pkt = sp + STK_PKT;
    guest_call(ctx, K_Object_ReleaseSub4B, pkt);
    guest_call(ctx, K_memset, pkt, 0, 0xA4);
    g_w8(ctx, pkt, 0x9C);
    g_w16(ctx, pkt + PKT_SIZE, 0xA4);
    guest_call(ctx, K_Struct_Copy2WordsH, pkt + PKT_BODY, obj + NET_LOGIN_TAG);
    g_w32(ctx, pkt + PKT_9C_VER, g_u16(ctx, obj + NET_LOGIN_VER));
    g_w8(ctx, pkt + PKT_9C_B11, g_u32(ctx, obj + NET_LOGIN_B11));
    guest_call(ctx, K_strncpy, pkt + PKT_9C_LS1, obj + NET_LOGIN_S1, 0x30);
    guest_call(ctx, K_strncpy, pkt + PKT_9C_LS2, obj + NET_LOGIN_S2, 0x30);
    guest_call(ctx, K_strncpy, pkt + PKT_9C_LS3, obj + NET_STR_5F76, 0x30);
    guest_call(ctx, K_ByteSwap16At2And32Alt16, pkt);
    ctx->gpr[3] = net_send(ctx, obj, pkt, 0xA4);
    port_frame_leave(ctx, 0xC0);
}
