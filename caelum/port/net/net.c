/* net.c - net: 46 port(s), split out of hand_drwa.c, hand_drwb.c, hand_drwc.c, hand_scrd.c; the original headers are in
 * caelum/port/_split_done/. See port.h for the rules of a port. */

#include "port.h"

#include "layout.h"

#include <stdio.h>


/* `lis rX, hi` followed by `addi rY, rX, lo` (both as the disassembly prints them: signed) */
#define LISADDI(hi, lo) ((((u32)(hi) & 0xFFFFu) << 16) + (u32)(s32)(lo))

static const u32 K_ItemTrade_BuildOfferPacket = PSO3_ItemTrade_BuildOfferPacket;

static const u32 K_Net_SndTradeList    = PSO3_Net_SndTradeList;

static const u32 K_Object_Set1cByte1e  = PSO3_Object_Set1cByte1e;

static const u32 K_Net_SndD4_TradeCancel_Thunk = PSO3_Net_SndD4_TradeCancel_Thunk;

static const u32 K_ChrSel_SendToPlayer_Thunk = PSO3_ChrSel_SendToPlayer_Thunk;

static const u32 K_Object_ProcessSub40B = PSO3_Object_ProcessSub40B;

static const u32 K_MatchResult_SendForPlayerAndReset = PSO3_MatchResult_SendForPlayerAndReset;

static const u32 K_MatchResult_SendForPlayerAndResetAlt = PSO3_MatchResult_SendForPlayerAndResetAlt;

static const u32 K_ItemTrade_UpdateConfirmTimers = PSO3_ItemTrade_UpdateConfirmTimers;

static const u32 K_ItemTrade_UpdateSendState = PSO3_ItemTrade_UpdateSendState;

/* =====================================================================================
 *  Item trade state (r13-0x4D4D state byte, r13-0x4D50 flag halfword, r13-0x4D48 timer)
 * ===================================================================================== */
enum {
    TRADE_STATE = -0x4d4d,       /* s8 trade state */
    TRADE_FLAGS = -0x4d50,       /* u16 flag bits */
    TRADE_TIMER = -0x4d48,       /* frames waited for the other side */
    TRADE_PEER  = -0x4d4e,       /* s8 peer slot */
    TRADE_WIN   = -0x4d40        /* the trade window object */
};

/* ---- small-data globals of the network layer (r13 offsets) ---- */
enum {
    NET_OBJECT         = -0x59b0,   /* the network object (0 = offline) */
    NET_LOCAL_DISPATCH = -0x5530,   /* 1 while a packet is dispatched locally */
    INFOLIST_WINDOW    = -0x5958,   /* the info / kansen list window */
    MSGLIST_WINDOW     = -0x595c,   /* the 0xD4 / 0xD5 message window */
    RECV_BUFFER        = -0x55e0,   /* receive buffer pointer */
    RECV_CURSOR        = -0x55dc,   /* read offset into it */
    RECV_MODE          = -0x55d4,
    KANSEN_INIT_DONE   = -0x58dc,   /* byte: kansen list layout set up */
    KANSEN_LAYOUT      = -0x58e0,   /* widget layout pointer of the kansen list */
    LOBBY_STATE        = -0x5998,
    UI_OBJECT_5954     = -0x5954,   /* UI object flagged by the download error state */
    RECORD_COUNTS      = -0x5b28,   /* per slot: record count */
    RECORD_LISTS       = -0x5b2c    /* per slot: 0x24-byte record list */
};

/* TTradeCardServer fields: flags +0x1C, countdown +0x20, state +0x24, +0x28 the s16 sent with states 1/2,
 * request slots +0x2C / +0x30 (one per side), answer slots +0x34 / +0x38, +0x3C the trade result */
enum { TSRV_FLAGS = 0x1c, TSRV_COUNTDOWN = 0x20, TSRV_STATE = 0x24, TSRV_SIDE_ARG = 0x28, TSRV_REQ = 0x2c,
       TSRV_REQ_B = 0x30, TSRV_ANS = 0x34, TSRV_RESULT = 0x3c };

/* the 0x1C-byte list entries of the info list (names as in nkrest.c) */
enum { LISTENTRY_SIZE = 0x1c, LISTENTRY_NAME = 0xa };

/* the 0x38-byte entries of the kansen (spectator) list, as sent by packet 0xE0 (E0_ENTRY_STRIDE in net_rcv.c) */
enum { E0_ENTRY_STRIDE = 0x38, KANSEN_ENT_BYTE9 = 0x9, KANSEN_ENT_BYTE_A = 0xa, KANSEN_ENT_WORD_C = 0xc,
       KANSEN_ENT_NAME = 0x10, KANSEN_ENT_H30 = 0x30, KANSEN_ENT_H32 = 0x32, KANSEN_ENT_H34 = 0x34, KANSEN_ENT_H36 = 0x36 };

/* the 0x24-byte per-slot records (RECORD_LISTS): halfword sort key +0xE, word sent in the packet +0x1C */
enum { SLOTREC_SIZE = 0x24, SLOTREC_KEY = 0xe, SLOTREC_VALUE = 0x1c };

/* TGameProtocol fields: receive buffer end (s16) +0x2C, read position (s16) +0x2E, buffer from +0x74 */
enum { GP_END_POS = 0x2c, GP_READ_POS = 0x2e, GP_BUFFER = 0x74 };

/* TQuestVmDownLoadServer fields: embedded TShopSequence at +0x1C, card channel +0x25C, file buffer +0x260,
 * block count +0x268, message window +0x294, card select object +0x29C, state +0x2A0, error kind +0x2A4 */
enum { QV_SHOP_SEQ = 0x1c, QV_CARD_CHAN = 0x25c, QV_FILE_BUF = 0x260, QV_BLOCKS = 0x268, QV_MSG_WINDOW = 0x294,
       QV_MC_SELECT = 0x29c, QV_STATE = 0x2a0, QV_ERROR_KIND = 0x2a4 };

enum { NAME_GUILDCARD = G_STR_CARD_GUILD_FALLBACK, NAME_CHARACTER = G_CF_FILE_REC, NAME_SYSTEM = G_STR_CARD_SYSTEM };

enum { AE_LAYER_VTABLE = VTABLE_TAeLayer, AE_CLIP_VTABLE = 0x8047B8C4, AE_OBJ_VTABLE = VTABLE_TAeObject };

static const u32 K_TObjPlayer_GetBySlot_Thunk13 = PSO3_TObjPlayer_GetBySlot_Thunk13;

static const u32 K_Net_SendViaDispatch_Thunk16 = PSO3_Net_SendViaDispatch_Thunk16;

static const u32 K_Net_SendViaDispatch_Thunk17 = PSO3_Net_SendViaDispatch_Thunk17;

static const u32 K_Net_SendViaDispatch_Thunk15 = PSO3_Net_SendViaDispatch_Thunk15;

static const u32 K_Net_SendToPlayerOrLoopback_Thunk3 = PSO3_Net_SendToPlayerOrLoopback_Thunk3;

static const u32 K_TradeCard_RequestResult = PSO3_TradeCard_RequestResult;

static const u32 K_TTradeCardServer_UpdateStateMachine = PSO3_TTradeCardServer_UpdateStateMachine;

static const u32 K_TTradeCardServer_OnRequestAnswered = PSO3_TTradeCardServer_OnRequestAnswered;

static const u32 K_TTradeCardServer_DropDisconnectedSides = PSO3_TTradeCardServer_DropDisconnectedSides;

/* ---- skipped functions ----
 * none: all 120 functions of the list are ported above (see hand_scrd.rows).
 * Items worth a second look when proving: 0x801AE1E8 (frame leftovers of the table copy), 0x80250E38 (FPR
 * spill words via port_save_fpr; ps1 of f29..f31 is not re-quantised), 0x802A5C40 (large state machine),
 * 0x803167DC (PRS core: per-byte guest calls, ends only on the stream's end flag). */

static const u32 K_Net_SendViaDispatch = PSO3_Net_SendViaDispatch;

static const u32 K_Record_InitKind63    = PSO3_Record_InitKind63;

static const u32 K_Net_SendSwappedViaDispatch7 = PSO3_Net_SendSwappedViaDispatch7;

static const u32 K_ByteSwap16At2And32Alt41 = PSO3_ByteSwap16At2And32Alt41;

static const u32 K_ByteSwap16At2_Thunk12 = PSO3_ByteSwap16At2_Thunk12;

static const u32 K_UIObject_MarkForDelete = PSO3_UIObject_MarkForDelete_80017B74;

static const u32 K_Scene_GetCurrentSub    = PSO3_Scene_GetCurrentSub_8011BAB0;

static const u32 K_AllocAndGetWidgetPos   = PSO3_AllocAndGetWidgetPos;

static const u32 K_TWindow_GetEntryAndCopyName = PSO3_TWindow_GetEntryAndCopyName;

static const u32 K_TWindow_UpdateHelper88 = PSO3_TWindow_UpdateHelper88;

static const u32 K_Object_Set74Bit200B    = PSO3_Object_Set74Bit200B;

/* =====================================================================================
 *  Lobby windows, main cursor
 * ===================================================================================== */
static const u32 K_QuestWindow_New_Thunk       = PSO3_QuestWindow_New_Thunk;

static const u32 K_TWindow_SetOwnedStrFromEntry = PSO3_TWindow_SetOwnedStrFromEntry;

  /* (window, entry*, index) */
static const u32 K_Lobby_ShowMenuWidget_0xcf_Thunk2 = PSO3_Lobby_ShowMenuWidget_0xcf_Thunk2;

static const u32 K_UiLayout_GetWidgetPos       = PSO3_UiLayout_GetWidgetPos;

  /* (id) */
static const u32 K_TWindowMessage_NewScaledSize = PSO3_TWindowMessage_NewScaledSize;

 /* (pos, size2*) */
static const u32 K_TWindow_AddLine             = PSO3_TWindow_AddLine;

  /* (window, text, mode) */
static const u32 K_Net_NotifyRecordReceived    = PSO3_Net_NotifyRecordReceived;

static const u32 K_TWindowBase_SetPriorityAndReinsert = PSO3_TWindowBase_SetPriorityAndReinsert;

static const u32 K_ByteSwap16 = PSO3_ByteSwap16;

static const u32 K_ByteSwap16And32At2 = PSO3_ByteSwap16And32At2;

static const u32 K_ByteSwap16And32At2Alt = PSO3_ByteSwap16And32At2Alt;

static const u32 K_ByteSwap16At2And16Alt12 = PSO3_ByteSwap16At2And16Alt12;

static const u32 K_ByteSwap16At2And16Alt13 = PSO3_ByteSwap16At2And16Alt13;

static const u32 K_ByteSwap16At2And16Alt23 = PSO3_ByteSwap16At2And16Alt23;

static const u32 K_ByteSwap16At2And16Alt24 = PSO3_ByteSwap16At2And16Alt24;

static const u32 K_ByteSwap16At2And16Alt26 = PSO3_ByteSwap16At2And16Alt26;

static const u32 K_ByteSwap16At2And16Alt28 = PSO3_ByteSwap16At2And16Alt28;

static const u32 K_ByteSwap16At2And32Alt27 = PSO3_ByteSwap16At2And32Alt27;

static const u32 K_ByteSwap16At2And32Alt30 = PSO3_ByteSwap16At2And32Alt30;

static const u32 K_ByteSwap16At2And32Alt31 = PSO3_ByteSwap16At2And32Alt31;

static const u32 K_ByteSwap16At2And32Alt39 = PSO3_ByteSwap16At2And32Alt39;

static const u32 K_ByteSwap16At2And32Alt49 = PSO3_ByteSwap16At2And32Alt49;

static const u32 K_ByteSwap16At2And32Alt50 = PSO3_ByteSwap16At2And32Alt50;

static const u32 K_ByteSwap16At2_Thunk11 = PSO3_ByteSwap16At2_Thunk11;

static const u32 K_ByteSwap32InPlace = PSO3_ByteSwap32InPlace;

static const u32 K_ByteSwapVec2AndHeader = PSO3_ByteSwapVec2AndHeader;

static const u32 K_Global_Clear538c = PSO3_Global_Clear538c;

static const u32 K_Heap_Alloc = PSO3_Heap_Alloc_80134514;

static const u32 K_Net_DispatchPacket = PSO3_Net_DispatchPacket;

static const u32 K_Net_Snd6D_LargeGameCommand = PSO3_Net_Snd6D_LargeGameCommand;

static const u32 K_Net_SndCardServerData = PSO3_Net_SndCardServerData;

static const u32 K_Net_SndKansenPsoData = PSO3_Net_SndKansenPsoData;

static const u32 K_Net_SndPsoData = PSO3_Net_SndPsoData;

static const u32 K_Object_ProcessN = PSO3_Object_ProcessN;

static const u32 K_Pad_IsPressed = PSO3_Pad_IsPressed;

static const u32 K_QuestList_GetEntry = PSO3_QuestList_GetEntry;

static const u32 K_Scene_GetCurrent = PSO3_Scene_GetCurrent_8000E9C8;

static const u32 K_Stub_Nop_FL = PSO3_Stub_Nop_FL;

static const u32 K_TAdMcSelectMcCard_Create = PSO3_TAdMcSelectMcCard_Create;

static const u32 K_TItemWeapon_GetIndex0To10_Thunk = PSO3_TItemWeapon_GetIndex0To10_Thunk;

static const u32 K_TProtocol_DispatchServerCmd = PSO3_TProtocol_DispatchServerCmd;

static const u32 K_TQuestVmDownLoadServer_ShowMessage = PSO3_TQuestVmDownLoadServer_ShowMessage;

static const u32 K_TShopSequence_CreateMessageWindow = PSO3_TShopSequence_CreateMessageWindow;

static const u32 K_TShopSequence_ShowExpandedText = PSO3_TShopSequence_ShowExpandedText;

static const u32 K_TWindowText_AllEntriesFinished_Thunk3 = PSO3_TWindowText_AllEntriesFinished_Thunk3;

static const u32 K_Text_GetString = PSO3_Text_GetString_8008DBDC;

static const u32 K_UIObject_SetFlag0x10 = PSO3_UIObject_SetFlag0x10_80018538;

static const u32 K_sprintf = SDK_sprintf;

/* mine-display state (+0xA4): 0 = waiting for the owner to come near, 2 = following the owner's target */
enum { MINEDISP_STATE = 0xA4, MINEDISP_OWNER = 0x10, MINEDISP_SLOT = 0xA8, MINETRAP_SLOT = 0xAC };

/* vtables of the two display classes */
enum { VT_TOMINETRAPDISP = VTABLE_TOMineTrapDisp, VT_TOMINEDISP = VTABLE_TOMineDisp };

/* The chip objects draw `count` (+0x54) chips from the array at +0x70 (0x38 bytes each: position at
 * +0, rotation ints at +0x18..+0x20, alpha float at +0x30), model +0x64, uniform scale +0x60.
 * Flag +0x6C bit 4 = fade (per-chip constant-material colour from a 4-word table, alpha from +0x30
 * of the chip), bit 8 = environment-mapped. */
enum { CHIP_FLAGS = 0x6C, CHIP_COUNT = 0x54, CHIP_ARRAY = 0x70, CHIP_STRIDE = 0x38 };

/* the packet-handler table: 8-byte entries {u16 command, u16 scene mask, u32 handler}, ends at command 0;
 * the scene mask byte for the current scene is read from 0x80452008 + Scene_GetCurrentSub() */
enum { NET_CMD_TABLE = 0x8045202C, NET_SCENE_MASKS = G_NET_SCENE_MASKS };

/* ---- the quad-sprite classes: Base is the shared list owner; Col / Normal / Scl differ only in how the
 * sprites are projected and when they are drawn (see quad_sprite_render) ---- */
enum { QS_VT_COL = VTABLE_TQuadSpriteCol, QS_VT_NORMAL = VTABLE_TQuadSpriteNormal, QS_VT_SCL = VTABLE_TQuadSpriteScl,
       QS_VT_SCLCOL = VTABLE_TQuadSpriteSclCol, QS_VT_SCLCOLROT = VTABLE_TQuadSpriteSclColRot };

enum { QS_COL = 0, QS_NORMAL = 1, QS_SCL = 2 };

/* shared by the two scene model walkers: one node's start (fog / flag bits) and end */
enum { SCN_FOG = 1, SCN_FLAG2 = 2, SCN_SHADOW = 0x10 };

/* ---- float helpers: the recompiler's own semantics, on register values (doubles) ---- */
static f64 pl(CPUState* c, u32 off) { return (f64)g_f32(c, GUEST_R2 - off); }

static void setf(CPUState* c, u32 r, f64 v) { c->fpr[r] = v; c->ps1[r] = v; }

/* the "make the window if it does not exist yet" step the message widgets share: when the pointer
 * at `slot` is 0, the two size words at `sizeAddr` go to frame +8 and the window is created with
 * TWindowMessage_NewScaledSize(UiLayout_GetWidgetPos(id), frame+8); returns the window */
static u32 msg_window_get(CPUState* ctx, u32 sp, u32 slot, u32 id, u32 sizeAddr, bool reinsert) {
    if (g_u32(ctx, slot) == 0) {
        g_w32(ctx, sp + 8, g_u32(ctx, sizeAddr));
        g_w32(ctx, sp + 0xc, g_u32(ctx, sizeAddr + 4));
        const u32 pos = guest_call(ctx, K_UiLayout_GetWidgetPos, id);
        const u32 w = guest_call(ctx, K_TWindowMessage_NewScaledSize, pos, sp + 8);
        g_w32(ctx, slot, w);
        if (reinsert) {
            setf(ctx, 1, pl(ctx, 0x6e58));
            guest_call(ctx, K_TWindowBase_SetPriorityAndReinsert, w);
        }
    }
    return g_u32(ctx, slot);
}

/* a "byte-swap the packet, then send it through the dispatcher" thunk: swap(pkt); return
 * Net_SendViaDispatch(pkt) */
static void net_swap_send(CPUState* ctx, u32 swap_fn) {
    const u32 pkt = ctx->gpr[3];
    guest_call(ctx, swap_fn, pkt);
    ctx->gpr[3] = guest_call(ctx, K_Net_SendViaDispatch, pkt);
}

/* PSO3_ItemTrade_UpdateSendState() (original: 0x801A0CE8, 47 ins): state 5: both ready flags (0x100 and
 * 0x200) set -> state 6.  State 6: build the offer packet in the frame (0x290-byte frame, packet at
 * sp+8), send it (Net_SndTradeList), set flag 0x400, mark the window (+0x1C = 0x1E) and go to state 7.
 * States 7 / 8: unless both 0x100 and 0x200 are set the trade is cancelled (a network packet).
 * Sends a network packet. */
void port_ItemTrade_UpdateSendState(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x290);
    const s32 st = g_s8(ctx, SMALL_DATA(TRADE_STATE));
    if (st == 6) {
        guest_call(ctx, K_ItemTrade_BuildOfferPacket, sp + 8);
        guest_call(ctx, K_Net_SndTradeList, g_u32(ctx, SMALL_DATA(NET_OBJECT)), sp + 8);
        g_w16(ctx, SMALL_DATA(TRADE_FLAGS), g_u16(ctx, SMALL_DATA(TRADE_FLAGS)) | 0x400);
        const u32 win = g_u32(ctx, SMALL_DATA(TRADE_WIN));
        if (win != 0) guest_call(ctx, K_Object_Set1cByte1e, win);
        g_w8(ctx, SMALL_DATA(TRADE_STATE), 7);
    } else if (st == 5) {
        const u32 f = g_u16(ctx, SMALL_DATA(TRADE_FLAGS));
        if ((f & 0x100) && (f & 0x200)) g_w8(ctx, SMALL_DATA(TRADE_STATE), 6);
    } else if (st > 6 && st < 9) {
        const u32 f = g_u16(ctx, SMALL_DATA(TRADE_FLAGS));
        if (!((f & 0x100) && (f & 0x200))) guest_call(ctx, K_Net_SndD4_TradeCancel_Thunk);
    }
    port_frame_leave(ctx, 0x290);
}

/* PSO3_ItemTrade_UpdateConfirmTimers() (original: 0x801A0DA4, 93 ins): the confirm handshake: flags
 * 0x10 / 0x20 / 0x80 / 0x100 select which side answered; each stage sends a message to the other
 * player (ChrSel_SendToPlayer_Thunk(kind, value)), forwards a result code to the trade window
 * (Object_ProcessSub40B) and moves the state byte (3, 4 or 5).  A side that does not answer within
 * 0x1E frames (timer r13-0x4D48) is treated as having declined. Sends network packets. */
void port_ItemTrade_UpdateConfirmTimers(CPUState* ctx) {
    const u32 f = g_u16(ctx, SMALL_DATA(TRADE_FLAGS));
    if ((f & 0x10) == 0) {
        g_w32(ctx, SMALL_DATA(TRADE_TIMER), 0);
        if (f & 0x20) {
            guest_call(ctx, K_ChrSel_SendToPlayer_Thunk, 3, 4);
            g_w16(ctx, SMALL_DATA(TRADE_FLAGS), g_u16(ctx, SMALL_DATA(TRADE_FLAGS)) & ~0x20u);
            const u32 win = g_u32(ctx, SMALL_DATA(TRADE_WIN));
            if (win != 0) guest_call(ctx, K_Object_ProcessSub40B, win, 0);
            g_w8(ctx, SMALL_DATA(TRADE_STATE), 3);
        }
        return;
    }
    if ((f & 0x20) == 0) {
        const s32 t = g_s32(ctx, SMALL_DATA(TRADE_TIMER));
        g_w32(ctx, SMALL_DATA(TRADE_TIMER), (u32)t + 1);
        if (t < 0x1e) return;
        guest_call(ctx, K_ChrSel_SendToPlayer_Thunk, 3, 0);
        g_w16(ctx, SMALL_DATA(TRADE_FLAGS), g_u16(ctx, SMALL_DATA(TRADE_FLAGS)) | 0x20);
        const u32 win = g_u32(ctx, SMALL_DATA(TRADE_WIN));
        if (win != 0) guest_call(ctx, K_Object_ProcessSub40B, win, 1);
        g_w32(ctx, SMALL_DATA(TRADE_TIMER), 0);
        g_w8(ctx, SMALL_DATA(TRADE_STATE), 4);
        return;
    }
    if ((f & 0x80) == 0) {
        g_w32(ctx, SMALL_DATA(TRADE_TIMER), 0);
        if ((f & 0x100) == 0) return;
        guest_call(ctx, K_ChrSel_SendToPlayer_Thunk, 4, 4);
        const u32 win = g_u32(ctx, SMALL_DATA(TRADE_WIN));
        if (win != 0) guest_call(ctx, K_Object_ProcessSub40B, win, 1);
        g_w8(ctx, SMALL_DATA(TRADE_STATE), 4);
        g_w16(ctx, SMALL_DATA(TRADE_FLAGS), g_u16(ctx, SMALL_DATA(TRADE_FLAGS)) & ~0x100u);
        return;
    }
    if (f & 0x100) return;
    const s32 t = g_s32(ctx, SMALL_DATA(TRADE_TIMER));
    g_w32(ctx, SMALL_DATA(TRADE_TIMER), (u32)t + 1);
    if (t < 0x1e) return;
    guest_call(ctx, K_ChrSel_SendToPlayer_Thunk, 4, 0);
    g_w16(ctx, SMALL_DATA(TRADE_FLAGS), g_u16(ctx, SMALL_DATA(TRADE_FLAGS)) | 0x100);
    const u32 win = g_u32(ctx, SMALL_DATA(TRADE_WIN));
    if (win != 0) guest_call(ctx, K_Object_ProcessSub40B, win, 2);
    g_w32(ctx, SMALL_DATA(TRADE_TIMER), 0);
    g_w8(ctx, SMALL_DATA(TRADE_STATE), 5);
}

/* PSO3_Trade_UpdateAndSendMatchResult() (original: 0x801A1BA0, 11 ins): runs the four trade updates
 * in order: peer match-result, own match-result, confirm timers, send state. */
void port_Trade_UpdateAndSendMatchResult(CPUState* ctx) {
    guest_call(ctx, K_MatchResult_SendForPlayerAndReset);
    guest_call(ctx, K_MatchResult_SendForPlayerAndResetAlt);
    guest_call(ctx, K_ItemTrade_UpdateConfirmTimers);
    ctx->gpr[3] = guest_call(ctx, K_ItemTrade_UpdateSendState);
}

/* PSO3_TTradeCardServer_DropDisconnectedSides(this) (original: 0x802A48F0, 36 ins): for both sides
 * (i = 0, 1) of the trade server: a request slot (+0x2C + 4i) other than 4 whose player no longer
 * exists (Thunk13(this, slot) == 0) sets both that slot and the answer slot (+0x34 + 4i) to 4; an
 * answer slot other than 4 whose player is gone is set to 4. */
void port_TTradeCardServer_DropDisconnectedSides(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    for (u32 i = 0; i < 2; i++) {
        const u32 e = self + i * 4;
        u32 v = g_u32(ctx, e + TSRV_REQ);
        if ((s32)v != 4 && guest_call(ctx, K_TObjPlayer_GetBySlot_Thunk13, self, v) == 0) {
            g_w32(ctx, e + TSRV_REQ, 4);
            g_w32(ctx, e + TSRV_ANS, 4);
        }
        v = g_u32(ctx, e + TSRV_ANS);
        if ((s32)v != 4 && guest_call(ctx, K_TObjPlayer_GetBySlot_Thunk13, self, v) == 0)
            g_w32(ctx, e + TSRV_ANS, 4);
    }
}

/* PSO3_TTradeCardServer_UpdateStateMachine(this) (original: 0x802A49F8, 86 ins): the trade server's
 * state machine (state +0x24, countdown +0x20).  While the countdown is positive it is decremented and
 * nothing else happens.  Otherwise state 1 -> send (type 0) and state 3; state 2 -> send (type 2) and
 * state 0; state 10 -> send via Thunk17, state 0; state 7 -> request the trade result (for this
 * client's slot r13-0x5BB8: slot +0x30, else +0x2C) into +0x3C, state 8.  Then, on the host side
 * (r13-0x5BB8 == r13-0x5BAC): any side whose request / answer slots differ is sent to that player
 * (Thunk3), and when both sides are real (not 4) and flag +0x1C bit 0 is clear a dispatch message is
 * sent (Thunk15).  Sends network packets. */
void port_TTradeCardServer_UpdateStateMachine(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const s32 cd = g_s32(ctx, self + TSRV_COUNTDOWN);
    if (cd > 0) {
        g_w32(ctx, self + TSRV_COUNTDOWN, (u32)(cd - 1));
        return;
    }
    const u32 state = g_u32(ctx, self + TSRV_STATE);
    if (state == 1) {
        guest_call(ctx, K_Net_SendViaDispatch_Thunk16, self, 0, (u32)(s32)(s16)g_u32(ctx, self + TSRV_SIDE_ARG));
        g_w32(ctx, self + TSRV_STATE, 3);
    } else if (state == 2) {
        guest_call(ctx, K_Net_SendViaDispatch_Thunk16, self, 2, (u32)(s32)(s16)g_u32(ctx, self + TSRV_SIDE_ARG));
        g_w32(ctx, self + TSRV_STATE, 0);
    } else if (state == 10) {
        guest_call(ctx, K_Net_SendViaDispatch_Thunk17, self);
        g_w32(ctx, self + TSRV_STATE, 0);
    } else if (state == 7) {
        const u32 req = g_u32(ctx, self + TSRV_REQ);
        if (req == g_u32(ctx, G_GAME_HUD_SEAT))
            guest_call(ctx, K_TradeCard_RequestResult, g_u32(ctx, self + TSRV_REQ_B), self + TSRV_RESULT);
        else
            guest_call(ctx, K_TradeCard_RequestResult, req, self + TSRV_RESULT);
        g_w32(ctx, self + TSRV_STATE, 8);
    }
    if (g_s32(ctx, G_GAME_HUD_SEAT) == g_s32(ctx, G_HUD_SEAT_OTHER)) {
        for (u32 i = 0; i < 2; i++) {
            const u32 e = self + i * 4;
            const u32 a = g_u32(ctx, e + TSRV_REQ), b = g_u32(ctx, e + TSRV_ANS);
            if (a != b) guest_call(ctx, K_Net_SendToPlayerOrLoopback_Thunk3, self, i, b, 4);
        }
        if (g_s32(ctx, self + TSRV_REQ) != 4 && g_s32(ctx, self + TSRV_REQ_B) != 4 && (g_u32(ctx, self + TSRV_FLAGS) & 1) == 0)
            /* Retail reloads both participant IDs into r4/r5 here. Callees
             * above may clobber those volatile registers; do not reuse them. */
            guest_call(ctx, K_Net_SendViaDispatch_Thunk15, self, g_u32(ctx, self + TSRV_REQ), g_u32(ctx, self + TSRV_REQ_B));
    }
}

/* PSO3_TTradeCardServer_Update(this) (original: 0x802A4B50, 15 ins): UpdateStateMachine, then
 * OnRequestAnswered, then DropDisconnectedSides (all on `this`). */
void port_TTradeCardServer_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_TTradeCardServer_UpdateStateMachine, self);
    guest_call(ctx, K_TTradeCardServer_OnRequestAnswered, self);
    guest_call(ctx, K_TTradeCardServer_DropDisconnectedSides, self);
    ctx->gpr[3] = self;
}

/* PSO3_Net_SendViaDispatchViaThunk(pkt) (original: 0x8000FF38, 13 ins): runs the byte-swap helper on
 * the packet, then sends it through the dispatcher.  Returns the dispatcher's result.
 * Host-side effect: sends a network packet. */
void port_Net_SendViaDispatchViaThunk(CPUState* ctx) {
    const u32 pkt = ctx->gpr[3];
    guest_call(ctx, PSO3_ByteSwap16At2And16Alt54, pkt);
    ctx->gpr[3] = guest_call(ctx, PSO3_Net_SendViaDispatch, pkt);
}

/* PSO3_Net_SendSwappedViaDispatch9(pkt) (original: 0x8002BBFC, 13 ins): byte-swaps the packet
 * (16 + 32 bit fields at +2, helper 0x8002BC30), then sends it through the dispatcher.
 * Host-side effect: sends a network packet. */
void port_Net_SendSwappedViaDispatch9(CPUState* ctx) {
    const u32 pkt = ctx->gpr[3];
    guest_call(ctx, PSO3_ByteSwap16And32At2Alt5, pkt);
    ctx->gpr[3] = guest_call(ctx, PSO3_Net_SendViaDispatch, pkt);
}

/* PSO3_Net_SendViaDispatchViaThunk18(obj, value) (original: 0x80049EAC, 18 ins): builds a kind-0x9c
 * record in the frame (Record_InitKind9c(sp+8)), sets its halfword +2 to the u16 at obj+0x1c and
 * its word +4 to `value`, and sends it (SendViaDispatch_Thunk18).  Host-side effect: sends a
 * network packet. */
void port_Net_SendViaDispatchViaThunk18(CPUState* ctx) {
    enum { FRAME = 0x20 };
    const u32 obj = ctx->gpr[3], value = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, FRAME);
    guest_call(ctx, PSO3_Record_InitKind9c, sp + 8);
    g_w16(ctx, sp + 0x0a, g_u16(ctx, obj + 0x1c));
    g_w32(ctx, sp + 0x0c, value);
    ctx->gpr[3] = guest_call(ctx, PSO3_Net_SendViaDispatch_Thunk18, sp + 8);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_Net_SendViaDispatch_Thunk18(pkt) (original: 0x80049EF4, 13 ins): ByteSwap16At2And32Alt48(pkt),
 * then SendViaDispatch(pkt).  Host-side effect: sends a network packet. */
void port_Net_SendViaDispatch_Thunk18(CPUState* ctx) {
    const u32 pkt = ctx->gpr[3];
    guest_call(ctx, PSO3_ByteSwap16At2And32Alt48, pkt);
    ctx->gpr[3] = guest_call(ctx, K_Net_SendViaDispatch, pkt);
}

/* PSO3_Net_SendSwappedViaDispatch8(pkt) (original: 0x8004A130, 13 ins): ByteSwap16At2And16Alt37(pkt),
 * then SendViaDispatch(pkt).  Host-side effect: sends a network packet. */
void port_Net_SendSwappedViaDispatch8(CPUState* ctx) {
    const u32 pkt = ctx->gpr[3];
    guest_call(ctx, PSO3_ByteSwap16At2And16Alt37, pkt);
    ctx->gpr[3] = guest_call(ctx, K_Net_SendViaDispatch, pkt);
}

/* PSO3_Net_SendSwappedViaDispatch7_Thunk(slot) (original: 0x8005EF04, 47 ins): when the two small-data
 * ids at r13-0x5BB8 / -0x5BAC are equal: scans the `slot`'s record list (count at
 * *(r13-0x5B28)[slot], 0x24-byte records in *(r13-0x5B2C)[slot]) for the record whose halfword at
 * +0xE is smallest (< 0xFFFF; first wins), builds a kind-0x63 packet record { word +0xC = that
 * record's +0x1C, word +0x10 = slot } in the frame and sends it with SendSwappedViaDispatch7.
 * Sends a network packet. */
void port_Net_SendSwappedViaDispatch7_Thunk(CPUState* ctx) {
    enum { FRAME = 0x20, REC = 8 };
    const u32 slot = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    if (g_u32(ctx, G_GAME_HUD_SEAT) == g_u32(ctx, G_HUD_SEAT_OTHER)) {
        const u32 off = slot << 2;
        const u32 count = g_u32(ctx, g_u32(ctx, SMALL_DATA(RECORD_COUNTS)) + off);
        const u32 lists = g_u32(ctx, SMALL_DATA(RECORD_LISTS));
        u32 best = 0, bestKey = 0xFFFF, pos = 0;
        for (u32 i = 0; i < count; i++, pos += SLOTREC_SIZE) {
            const u32 key = g_u16(ctx, g_u32(ctx, lists + off) + pos + SLOTREC_KEY);
            if (key < (bestKey & 0xFFFF)) { best = i; bestKey = key; }
        }
        const u32 value = g_u32(ctx, g_u32(ctx, lists + off) + best * SLOTREC_SIZE + SLOTREC_VALUE);
        guest_call(ctx, K_Record_InitKind63, sp + REC);
        g_w32(ctx, sp + REC + 4, value);
        g_w32(ctx, sp + REC + 8, slot);
        guest_call(ctx, K_Net_SendSwappedViaDispatch7, sp + REC);
    }
    port_frame_leave(ctx, FRAME);
}

/* PSO3_Net_SendSwappedViaDispatch7(rec) (original: 0x8005EFC0, 13 ins): byte-swaps the 16-bit field
 * at +2 and the 32-bit words at +4 / +8 of the record and sends it (Net_SendViaDispatch); returns
 * that call's r3.  Sends a network packet. */
void port_Net_SendSwappedViaDispatch7(CPUState* ctx) {
    const u32 rec = ctx->gpr[3];
    guest_call(ctx, K_ByteSwap16At2And32Alt41, rec);
    ctx->gpr[3] = guest_call(ctx, K_Net_SendViaDispatch, rec);
}

/* PSO3_Net_SendViaDispatch_Thunk14(rec) (original: 0x80075B34, 13 ins): byte-swaps the record's
 * 16-bit field at +2 (ByteSwap16At2_Thunk12) and sends it (Net_SendViaDispatch); returns that r3.
 * Sends a network packet. */
void port_Net_SendViaDispatch_Thunk14(CPUState* ctx) {
    const u32 rec = ctx->gpr[3];
    guest_call(ctx, K_ByteSwap16At2_Thunk12, rec);
    ctx->gpr[3] = guest_call(ctx, K_Net_SendViaDispatch, rec);
}

/* PSO3_Net_Cmd_ShowInfoList_KansenList(count, list) (original: 0x80091BA0, 63 ins): first use sets the
 * byte r13-0x58DC and the widget-layout pointer r13-0x58E0; deletes the previous list window
 * (r13-0x5958); in scene sub 0xF builds a new one: one TWindow_GetEntryAndCopyName per 0x38-byte
 * record (name data at +0x10, bytes +9 / +0xA, word +0xC, halfwords +0x30..0x36; the index and two
 * values go as the stack arguments at sp+8 / +0xC / +0x10), then UpdateHelper88 / Set74Bit200B and
 * stores the window.  Creates UI objects. */
void port_Net_Cmd_ShowInfoList_KansenList(CPUState* ctx) {
    enum { FRAME = 0x30, ARG9 = 8, ARG10 = 0xc, ARG11 = 0x10 };
    const u32 count = ctx->gpr[3], list = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, FRAME);
    if ((s8)g_u8(ctx, SMALL_DATA(KANSEN_INIT_DONE)) == 0) {
        g_w8(ctx, SMALL_DATA(KANSEN_INIT_DONE), 1);
        g_w32(ctx, SMALL_DATA(KANSEN_LAYOUT), LISADDI(-0x7fc1, -0x501c));
    }
    const u32 old = g_u32(ctx, SMALL_DATA(INFOLIST_WINDOW));
    if (old != 0) {
        guest_call(ctx, K_UIObject_MarkForDelete, old);
        g_w32(ctx, SMALL_DATA(INFOLIST_WINDOW), 0);
    }
    if (guest_call(ctx, K_Scene_GetCurrentSub) == 0xf) {
        const u32 w = guest_call(ctx, K_AllocAndGetWidgetPos, g_u32(ctx, SMALL_DATA(KANSEN_LAYOUT)));
        u32 off = 0;
        for (s32 i = 0; i < (s32)count; i++, off += E0_ENTRY_STRIDE) {
            const u32 e = list + off;
            g_w32(ctx, sp + ARG9, (u32)g_s8(ctx, e + KANSEN_ENT_BYTE_A));
            g_w32(ctx, sp + ARG10, g_u32(ctx, e + KANSEN_ENT_WORD_C));
            g_w32(ctx, sp + ARG11, (u32)i);
            const u32 r7 = (u32)(s32)(s8)g_u16(ctx, e + KANSEN_ENT_H30);
            const u32 r8 = (u32)(s32)(s8)g_u16(ctx, e + KANSEN_ENT_H32);
            const u32 r9 = (u32)(s32)(s8)(u32)g_s16(ctx, e + KANSEN_ENT_H34);
            const u32 r10 = (u32)(s32)(s8)(u32)g_s16(ctx, e + KANSEN_ENT_H36);
            guest_call(ctx, K_TWindow_GetEntryAndCopyName, w, g_u8(ctx, e + KANSEN_ENT_BYTE9), 0, e + KANSEN_ENT_NAME, r7, r8, r9, r10);
        }
        guest_call(ctx, K_TWindow_UpdateHelper88, w);
        guest_call(ctx, K_Object_Set74Bit200B, w);
        g_w32(ctx, SMALL_DATA(INFOLIST_WINDOW), w);
    }
    port_frame_leave(ctx, FRAME);
}

/* PSO3_Net_DispatchAndSendGameCommandAlt(a, b) (original: 0x80093200, 15 ins): byte-swap helper
 * ByteSwap16And32_Alt13(a, b), then Net_DispatchAndSendGameCommand(a, b); returns its r3.  Sends a
 * network packet. */
void port_Net_DispatchAndSendGameCommandAlt(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4];
    guest_call(ctx, PSO3_ByteSwap16And32_Alt13, a, b);
    ctx->gpr[3] = guest_call(ctx, PSO3_Net_DispatchAndSendGameCommand, a, b);
}

 /* (window, f1) */

/* PSO3_Net_SendViaDispatch_Thunk13(rec) (original: 0x80094480, 13 ins): ByteSwap16At2_Thunk29(rec),
 * then Net_SendViaDispatch(rec); returns that r3.  Sends a network packet. */
void port_Net_SendViaDispatch_Thunk13(CPUState* ctx) {
    const u32 rec = ctx->gpr[3];
    guest_call(ctx, PSO3_ByteSwap16At2_Thunk29, rec);
    ctx->gpr[3] = guest_call(ctx, K_Net_SendViaDispatch, rec);
}

/* PSO3_Net_Cmd_ShowInfoList(count, list) (original: 0x8009500C, 39 ins): deletes the previous info
 * window (r13-0x5958), creates a quest window from the constant at LISADDI(-0x7fc1,-0x4e4c), sets one
 * string per 0x1C-byte entry (entry text at +0xA) and runs UpdateHelper88 and the 0xCF menu widget
 * thunk.  Creates UI objects. */
void port_Net_Cmd_ShowInfoList(CPUState* ctx) {
    const u32 count = ctx->gpr[3], list = ctx->gpr[4];
    const u32 layout = LISADDI(-0x7fc1, -0x4e4c);
    const u32 old = g_u32(ctx, SMALL_DATA(INFOLIST_WINDOW));
    if (old != 0) {
        guest_call(ctx, K_UIObject_MarkForDelete, old);
        g_w32(ctx, SMALL_DATA(INFOLIST_WINDOW), 0);
    }
    g_w32(ctx, SMALL_DATA(INFOLIST_WINDOW), guest_call(ctx, K_QuestWindow_New_Thunk, layout));
    u32 off = 0;
    for (s32 i = 0; i < (s32)count; i++, off += LISTENTRY_SIZE)
        guest_call(ctx, K_TWindow_SetOwnedStrFromEntry, g_u32(ctx, SMALL_DATA(INFOLIST_WINDOW)), list + off + LISTENTRY_NAME, (u32)i);
    guest_call(ctx, K_TWindow_UpdateHelper88, g_u32(ctx, SMALL_DATA(INFOLIST_WINDOW)));
    ctx->gpr[3] = guest_call(ctx, K_Lobby_ShowMenuWidget_0xcf_Thunk2);
}

/* PSO3_Net_Cmd_ShowMessage_0xd5(text) (original: 0x80095294, 28 ins): the 0xD5 message window
 * (pointer r13-0x595C, created on demand) gets `text` as a line (mode 3). */
void port_Net_Cmd_ShowMessage_0xd5(CPUState* ctx) {
    enum { FRAME = 0x20 };
    const u32 text = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    msg_window_get(ctx, sp, SMALL_DATA(MSGLIST_WINDOW), 0xd5, LISADDI(-0x7fc1, -0x5054), false);
    ctx->gpr[3] = guest_call(ctx, K_TWindow_AddLine, g_u32(ctx, SMALL_DATA(MSGLIST_WINDOW)), text, 3);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_Net_Cmd_ShowMessage_0xd4(text) (original: 0x80095D08, 32 ins): as 0xD5 with widget 0xD4 and its
 * own size constant; then lobby state r13-0x5998 = 0x15 and Net_NotifyRecordReceived(0xB). */
void port_Net_Cmd_ShowMessage_0xd4(CPUState* ctx) {
    enum { FRAME = 0x20 };
    const u32 text = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    msg_window_get(ctx, sp, SMALL_DATA(MSGLIST_WINDOW), 0xd4, LISADDI(-0x7fc1, -0x505c), false);
    guest_call(ctx, K_TWindow_AddLine, g_u32(ctx, SMALL_DATA(MSGLIST_WINDOW)), text, 3);
    g_w32(ctx, SMALL_DATA(LOBBY_STATE), 0x15);
    ctx->gpr[3] = guest_call(ctx, K_Net_NotifyRecordReceived, 0xb);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_Net_SendViaDispatch_Thunk12(rec) (original: 0x800B3614, 13 ins): ByteSwap16At2And16Alt53(rec),
 * Net_SendViaDispatch(rec); returns that r3.  Sends a network packet. */
void port_Net_SendViaDispatch_Thunk12(CPUState* ctx) {
    const u32 rec = ctx->gpr[3];
    guest_call(ctx, PSO3_ByteSwap16At2And16Alt53, rec);
    ctx->gpr[3] = guest_call(ctx, K_Net_SendViaDispatch, rec);
}

/* ======================================================================================= */

/* PSO3_Net_SendViaDispatch_Thunk11(pkt) (original: 0x800B4B44, 13 ins): byte-swaps the packet's
 * 16-bit field (ByteSwap16At2And16Alt28) and then sends it through the dispatcher. */
void port_Net_SendViaDispatch_Thunk11(CPUState* ctx) {
    const u32 pkt = ctx->gpr[3];
    guest_call(ctx, K_ByteSwap16At2And16Alt28, pkt);
    ctx->gpr[3] = guest_call(ctx, K_Net_SendViaDispatch, pkt);
}

/* PSO3_Net_SendViaDispatch_Thunk10(pkt) (original: 0x800C172C, 13 ins): ByteSwap16At2And32Alt50, send. */
void port_Net_SendViaDispatch_Thunk10(CPUState* ctx) { net_swap_send(ctx, K_ByteSwap16At2And32Alt50); }

/* PSO3_TProtocol_DispatchServerCmd_Thunk() (original: 0x800C8CD4, 32 ins): walks the receive buffer
 * (r13-0x55E0) from offset 0 (cursor r13-0x55DC, mode r13-0x55D4 = 2) up to 0x10000 bytes: for each
 * command (length halfword byte-swapped at +2; stops at a command whose first byte is 0) it calls
 * TProtocol_DispatchServerCmd(r13-0x59B0 object, command) and advances the cursor by the length.
 * NOTE: a command with length 0 and a non-zero first byte never advances (the original loops too). */
void port_TProtocol_DispatchServerCmd_Thunk(CPUState* ctx) {
    g_w32(ctx, SMALL_DATA(RECV_CURSOR), 0);
    g_w32(ctx, SMALL_DATA(RECV_MODE), 2);
    while ((s32)g_u32(ctx, SMALL_DATA(RECV_CURSOR)) < 0x10000) {
        const u32 cmd = g_u32(ctx, SMALL_DATA(RECV_BUFFER)) + g_u32(ctx, SMALL_DATA(RECV_CURSOR));
        const u32 len = guest_call(ctx, K_ByteSwap16, g_u16(ctx, cmd + 2)) & 0xFFFF;
        if (g_u8(ctx, cmd) == 0) break;
        guest_call(ctx, K_TProtocol_DispatchServerCmd, g_u32(ctx, SMALL_DATA(NET_OBJECT)), cmd);
        g_w32(ctx, SMALL_DATA(RECV_CURSOR), g_u32(ctx, SMALL_DATA(RECV_CURSOR)) + len);
    }
}

/* PSO3_Net_SendViaDispatch_Thunk9(pkt) (original: 0x800D2268, 13 ins): ByteSwapVec2AndHeader, send. */
void port_Net_SendViaDispatch_Thunk9(CPUState* ctx) { net_swap_send(ctx, K_ByteSwapVec2AndHeader); }

/* PSO3_Net_SendSwappedViaDispatch6(pkt) (original: 0x800DE96C, 13 ins): ByteSwap16At2And16Alt26, send. */
void port_Net_SendSwappedViaDispatch6(CPUState* ctx) { net_swap_send(ctx, K_ByteSwap16At2And16Alt26); }

/* PSO3_Net_SendViaDispatch_Thunk8(pkt) (original: 0x800DEB84, 13 ins): ByteSwap16At2And32Alt30, send. */
void port_Net_SendViaDispatch_Thunk8(CPUState* ctx) { net_swap_send(ctx, K_ByteSwap16At2And32Alt30); }

/* PSO3_Net_SendViaDispatch_Thunk7(pkt) (original: 0x800DEBFC, 13 ins): ByteSwap16At2And32Alt31, send. */
void port_Net_SendViaDispatch_Thunk7(CPUState* ctx) { net_swap_send(ctx, K_ByteSwap16At2And32Alt31); }

/* PSO3_Net_SendViaDispatch_Thunk6(pkt) (original: 0x800E0218, 13 ins): ByteSwap16At2And32Alt39, send. */
void port_Net_SendViaDispatch_Thunk6(CPUState* ctx) { net_swap_send(ctx, K_ByteSwap16At2And32Alt39); }

/* PSO3_Net_SendViaDispatch_Thunk5(pkt) (original: 0x800E0338, 13 ins): ByteSwap16At2And32Alt49, send. */
void port_Net_SendViaDispatch_Thunk5(CPUState* ctx) { net_swap_send(ctx, K_ByteSwap16At2And32Alt49); }

/* PSO3_Net_SendByteSwapAnd32ViaDispatch(pkt) (original: 0x800E11B0, 13 ins): ByteSwap16And32At2Alt, send. */
void port_Net_SendByteSwapAnd32ViaDispatch(CPUState* ctx) { net_swap_send(ctx, K_ByteSwap16And32At2Alt); }

/* PSO3_Net_SendViaDispatch_Thunk4(pkt) (original: 0x800E2258, 13 ins): ByteSwap16At2_Thunk11, send. */
void port_Net_SendViaDispatch_Thunk4(CPUState* ctx) { net_swap_send(ctx, K_ByteSwap16At2_Thunk11); }

/* PSO3_Net_SendSwappedViaDispatch5(pkt) (original: 0x800E228C, 13 ins): ByteSwap16At2And16Alt24, send. */
void port_Net_SendSwappedViaDispatch5(CPUState* ctx) { net_swap_send(ctx, K_ByteSwap16At2And16Alt24); }

/* PSO3_Net_SendSwappedViaDispatch4(pkt) (original: 0x800E2964, 13 ins): ByteSwap16At2And16Alt13, send. */
void port_Net_SendSwappedViaDispatch4(CPUState* ctx) { net_swap_send(ctx, K_ByteSwap16At2And16Alt13); }

/* PSO3_Net_SendSwappedViaDispatch3(pkt) (original: 0x800E2E90, 13 ins): ByteSwap16At2And16Alt12, send. */
void port_Net_SendSwappedViaDispatch3(CPUState* ctx) { net_swap_send(ctx, K_ByteSwap16At2And16Alt12); }

/* PSO3_Net_SendViaDispatch_Thunk(pkt) (original: 0x800E7170, 17 ins): packet byte 1 (size in words) =
 * (TItemWeapon_GetIndex0To10_Thunk(pkt) >> 2) & 0x3F, ByteSwap16At2And32Alt27, send. */
void port_Net_SendViaDispatch_Thunk(CPUState* ctx) {
    const u32 pkt = ctx->gpr[3];
    const u32 idx = guest_call(ctx, K_TItemWeapon_GetIndex0To10_Thunk, pkt);
    g_w8(ctx, pkt + 1, (idx >> 2) & 0x3F);
    guest_call(ctx, K_ByteSwap16At2And32Alt27, pkt);
    ctx->gpr[3] = guest_call(ctx, K_Net_SendViaDispatch, pkt);
}

/* PSO3_Net_SendSwappedViaDispatch2(pkt) (original: 0x800EC69C, 13 ins): ByteSwap16At2And16Alt23, send. */
void port_Net_SendSwappedViaDispatch2(CPUState* ctx) { net_swap_send(ctx, K_ByteSwap16At2And16Alt23); }

/* PSO3_Net_DispatchPacket(pkt) (original: 0x800FC99C, 46 ins): finds the first table entry whose command
 * equals the packet's first byte; if the entry's scene mask has the current scene's bit, formats the debug
 * line (sprintf of "cmd, size" bytes into the frame, handed to a nop logger) and calls the handler with
 * the packet.  An entry that matches but is masked out is skipped (the scan goes on). */
void port_Net_DispatchPacket(CPUState* ctx) {
    enum { FRAME = 0xA0 };
    const u32 pkt = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    const u32 cmd = g_u8(ctx, pkt);
    for (u32 off = 0;; off += 8) {
        const u32 e = NET_CMD_TABLE + off;
        const u32 id = g_u16(ctx, e);
        if (id == 0) break;
        if (cmd != id) continue;
        const u32 scene = guest_call(ctx, K_Scene_GetCurrentSub);
        if ((g_u16(ctx, e + 2) & g_u8(ctx, NET_SCENE_MASKS + scene)) == 0) continue;
        guest_call(ctx, K_sprintf, sp + 8, G_STR_RCV_PSO_DATA2_PCT_D_PCT_D, g_u8(ctx, pkt), g_u8(ctx, pkt + 1));
        guest_call(ctx, K_Stub_Nop_FL, sp + 8);
        guest_call(ctx, g_u32(ctx, NET_CMD_TABLE + off + 4), pkt);
        break;
    }
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TGameProtocol_DispatchRecvBuffer(this) (original: 0x800FCB64, 61 ins): walks the receive buffer
 * (commands from this + 0x74 + (s16)+0x2E up to (s16)+0x2C): each command is looked up in the same table,
 * logged by sprintf + nop logger and - when its scene mask allows - handled.  The read position (+0x2E)
 * then advances by byte1 * 4 (low 10 bits) or, for byte 1 == 0, by the word at +4 of the command.
 * NOTE: a command that advances by 0 repeats forever (as the original). */
void port_TGameProtocol_DispatchRecvBuffer(CPUState* ctx) {
    enum { FRAME = 0xA0 };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    while (g_s16(ctx, self + GP_READ_POS) < g_s16(ctx, self + GP_END_POS)) {
        const u32 cmd = self + (u32)g_s16(ctx, self + GP_READ_POS) + GP_BUFFER;
        for (u32 off = 0;; off += 8) {
            const u32 e = NET_CMD_TABLE + off;
            const u32 id = g_u16(ctx, e);
            if (id == 0) break;
            if (g_u8(ctx, cmd) != id) continue;
            guest_call(ctx, K_sprintf, sp + 8, G_STR_RCV_PSO_DATA_PCT_D_PCT_D, g_u8(ctx, cmd), g_u8(ctx, cmd + 1));
            guest_call(ctx, K_Stub_Nop_FL, sp + 8);
            const u32 scene = guest_call(ctx, K_Scene_GetCurrentSub);
            if ((g_u16(ctx, e + 2) & g_u8(ctx, NET_SCENE_MASKS + scene)) != 0)
                guest_call(ctx, g_u32(ctx, e + 4), cmd);
            break;
        }
        const u32 b1 = g_u8(ctx, cmd + 1);
        if (b1 != 0) g_w16(ctx, self + GP_READ_POS, (u32)g_s16(ctx, self + GP_READ_POS) + ((b1 << 2) & 0x3FC));
        else g_w16(ctx, self + GP_READ_POS, (u32)g_s16(ctx, self + GP_READ_POS) + g_u32(ctx, cmd + 4));
    }
    port_frame_leave(ctx, FRAME);
}

/* PSO3_Net_DispatchAndSendGameCommand(pkt, target) (original: 0x800FCDDC, 32 ins): byte-swaps a copy of the
 * word at +4 (frame +8).  When `target` equals the local slot (r13-0x5BB8) the packet is dispatched locally
 * (r13-0x5530 set to 1 around the dispatch); otherwise, with a network object (r13-0x59B0), the large game
 * command is sent to the target with the swapped word. */
void port_Net_DispatchAndSendGameCommand(CPUState* ctx) {
    enum { FRAME = 0x20 };
    const u32 pkt = ctx->gpr[3], target = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, FRAME);
    g_w32(ctx, sp + 8, g_u32(ctx, pkt + 4));
    guest_call(ctx, K_ByteSwap32InPlace, sp + 8);
    if (g_u32(ctx, G_GAME_HUD_SEAT) == target) {
        g_w32(ctx, SMALL_DATA(NET_LOCAL_DISPATCH), 1);
        guest_call(ctx, K_Net_DispatchPacket, pkt);
        g_w32(ctx, SMALL_DATA(NET_LOCAL_DISPATCH), 0);
    } else {
        const u32 net = g_u32(ctx, SMALL_DATA(NET_OBJECT));
        if (net != 0) guest_call(ctx, K_Net_Snd6D_LargeGameCommand, net, target, pkt, g_u32(ctx, sp + 8));
    }
    port_frame_leave(ctx, FRAME);
}

/* PSO3_Net_SendKansenAndDispatch(pkt) (original: 0x800FCE5C, 24 ins): with a network object
 * (r13-0x59B0) sends the packet (size = byte1 * 4) as Kansen PSO data, then dispatches it locally. */
void port_Net_SendKansenAndDispatch(CPUState* ctx) {
    const u32 pkt = ctx->gpr[3];
    const u32 net = g_u32(ctx, SMALL_DATA(NET_OBJECT));
    if (net != 0) guest_call(ctx, K_Net_SndKansenPsoData, net, pkt, g_u8(ctx, pkt + 1) << 2);
    g_w32(ctx, SMALL_DATA(NET_LOCAL_DISPATCH), 1);
    guest_call(ctx, K_Net_DispatchPacket, pkt);
    g_w32(ctx, SMALL_DATA(NET_LOCAL_DISPATCH), 0);
}

/* PSO3_Net_SndCardServerDataAndDispatch(pkt) (original: 0x800FCEBC, 27 ins): in scene 0xE the packet
 * is only dispatched locally (r13-0x5530 = 1 around it); otherwise, with a network object, it is sent as
 * card-server data (size = byte1 * 4). */
void port_Net_SndCardServerDataAndDispatch(CPUState* ctx) {
    const u32 pkt = ctx->gpr[3];
    if (guest_call(ctx, K_Scene_GetCurrent) == 0xe) {
        g_w32(ctx, SMALL_DATA(NET_LOCAL_DISPATCH), 1);
        guest_call(ctx, K_Net_DispatchPacket, pkt);
        g_w32(ctx, SMALL_DATA(NET_LOCAL_DISPATCH), 0);
    } else {
        const u32 net = g_u32(ctx, SMALL_DATA(NET_OBJECT));
        if (net != 0) guest_call(ctx, K_Net_SndCardServerData, net, pkt, g_u8(ctx, pkt + 1) << 2);
    }
}

/* PSO3_Net_SendViaDispatch(pkt) (original: 0x800FD094, 24 ins): with a network object (r13-0x59B0) sends
 * the packet (size = byte1 * 4) as PSO data, then dispatches it locally (r13-0x5530 = 1 around it). */
void port_Net_SendViaDispatch(CPUState* ctx) {
    const u32 pkt = ctx->gpr[3];
    const u32 net = g_u32(ctx, SMALL_DATA(NET_OBJECT));
    const u32 size = g_u8(ctx, pkt + 1) << 2;
    if (net != 0) guest_call(ctx, K_Net_SndPsoData, net, pkt, size);
    g_w32(ctx, SMALL_DATA(NET_LOCAL_DISPATCH), 1);
    guest_call(ctx, K_Net_DispatchPacket, pkt);
    g_w32(ctx, SMALL_DATA(NET_LOCAL_DISPATCH), 0);
}

/* PSO3_Net_SendByteSwappedViaDispatch(pkt) (original: 0x801057CC, 13 ins): ByteSwap16And32At2, send. */
void port_Net_SendByteSwappedViaDispatch(CPUState* ctx) { net_swap_send(ctx, K_ByteSwap16And32At2); }

/* PSO3_TQuestVmDownLoadServer_ShowMessage(this, text, flags) (original: 0x8010E518, 32 ins): creates the
 * message window (widget position 0x2F plus the 8-byte rect at 0x803F00D0) when +0x294 is still null,
 * then shows the text (flags | 0x80) in it. */
void port_TQuestVmDownLoadServer_ShowMessage(CPUState* ctx) {
    enum { FRAME = 0x20 };
    const u32 self = ctx->gpr[3], text = ctx->gpr[4], flags = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, FRAME);
    if (g_u32(ctx, self + QV_MSG_WINDOW) == 0) {
        g_w32(ctx, sp + 8, g_u32(ctx, G_QUESTVM_DL_MSG_POS_X));
        g_w32(ctx, sp + 0xc, g_u32(ctx, G_QUESTVM_DL_MSG_POS_Y));
        const u32 pos = guest_call(ctx, K_UiLayout_GetWidgetPos, 0x2f);
        const u32 win = guest_call(ctx, K_TShopSequence_CreateMessageWindow, self + QV_SHOP_SEQ, pos, sp + 8);
        g_w32(ctx, self + QV_MSG_WINDOW, win);
    }
    guest_call(ctx, K_TShopSequence_ShowExpandedText, self + QV_SHOP_SEQ, text, flags | 0x80);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TQuestVmDownLoadServer_StateShowError(this) (original: 0x8010F52C, 116 ins): the download error
 * state.  Waits for the current message window (+0x294) to finish; creates the memory-card select object
 * (+0x29C, 0x1C bytes) once (clearing r13-0x538C and flagging the UI object at r13-0x5954); then, while
 * it exists, pad button 2 (Pad_IsPressed on 0x804A2938) shows quest-list message 0x42 and sets +0x2A0 = 0x14;
 * otherwise, when no window is open, +0x2A4 selects the message: 0 text(0x21,0), 1 quest 0x45, 2 quest
 * 0x60, 3 text(0x21,2), 4 text(0x21,3), 5 text(0x21,4). */
void port_TQuestVmDownLoadServer_StateShowError(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (g_u32(ctx, self + QV_MSG_WINDOW) != 0) {
        if (guest_call(ctx, K_TWindowText_AllEntriesFinished_Thunk3, self + QV_SHOP_SEQ) == 0) return;
    }
    if (g_u32(ctx, self + QV_MC_SELECT) == 0) {
        guest_call(ctx, K_Global_Clear538c);
        const u32 ui = g_u32(ctx, SMALL_DATA(UI_OBJECT_5954));
        if (ui != 0) guest_call(ctx, K_UIObject_SetFlag0x10, ui);
        u32 obj = guest_call(ctx, K_Heap_Alloc, 0x1c);
        if (obj != 0) obj = guest_call(ctx, K_TAdMcSelectMcCard_Create, obj, g_u32(ctx, G_ADLINE_TREE_A));
        g_w32(ctx, self + QV_MC_SELECT, obj);
    }
    if (g_u32(ctx, self + QV_MC_SELECT) != 0) guest_call(ctx, K_Object_ProcessN);
    if (guest_call(ctx, K_Pad_IsPressed, G_PAD_STATE, 2) != 0) {
        guest_call(ctx, K_Object_ProcessN);
        const u32 e = guest_call(ctx, K_QuestList_GetEntry, 0x42);
        guest_call(ctx, K_TQuestVmDownLoadServer_ShowMessage, self, e, 1);
        g_w32(ctx, self + QV_STATE, 0x14);
        return;
    }
    if (g_u32(ctx, self + QV_MSG_WINDOW) != 0) return;
    u32 text;
    switch (g_s32(ctx, self + QV_ERROR_KIND)) {
    case 0: text = guest_call(ctx, K_Text_GetString, 0x21, 0); break;
    case 1: text = guest_call(ctx, K_QuestList_GetEntry, 0x45); break;
    case 2: text = guest_call(ctx, K_QuestList_GetEntry, 0x60); break;
    case 3: text = guest_call(ctx, K_Text_GetString, 0x21, 2); break;
    case 4: text = guest_call(ctx, K_Text_GetString, 0x21, 3); break;
    case 5: text = guest_call(ctx, K_Text_GetString, 0x21, 4); break;
    default: return;
    }
    guest_call(ctx, K_TQuestVmDownLoadServer_ShowMessage, self, text, 1);
}

/* CardFileHeader fields (named in readability round 3). */
enum {
    CARDHDR_COMMENT = 0x12,   /* char[0x22] second string (comment line), the entry's title */
    CARDHDR_DATA = 0x34,   /* 0x10 bytes of icon/banner data */
    CARDHDR_BUFFER = 0x58,   /* u32 data buffer pointer of the file */
    CARDHDR_LENGTH = 0x5C,   /* u32 data length */
};

/* PSO3_TQuestVmDownLoadServer_StateBuildFile2(this) (original: 0x8010EBDC, 98 ins, frame 0x70): download state 0x0B,
 * the second file (entry 0 at 0x804A6F40, the .dat; its block count at +0x268). When the card is free again
 * (MemCard_FinishAndClose(+0x25C) == 0): allocates +0x268 blocks (+0x260), builds the card file (banner/icon, the
 * entry's data and size) with MemCard_BuildFile and goes to state 0x0C (write); no blocks / no memory / a failed build
 * = state 0x11 (AllocFail, which shows the card prompt again). Exactly the original; the Episode III download ending
 * (type 3, no .dat) is fixed by the host (host.c quest_download_ep3_update), so it holds with the ports off too. */
void port_TQuestVmDownLoadServer_StateBuildFile2(CPUState* ctx) {
    enum { FRAME = 0x70, ENTRY0 = G_DLQ_RECORDS };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    const s32 chan = (s32)g_u32(ctx, self + QV_CARD_CHAN);
    if (chan >= 0 && guest_call(ctx, PSO3_MemCard_FinishAndClose, (u32)chan) == 0) {
        if ((s32)g_u32(ctx, self + QV_BLOCKS) <= 0) {
            g_w32(ctx, self + QV_STATE, 0x11);
        } else {
            if (g_u32(ctx, self + QV_FILE_BUF)) {
                guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, g_u32(ctx, self + QV_FILE_BUF));
                g_w32(ctx, self + QV_FILE_BUF, 0);
            }
            g_w32(ctx, self + QV_FILE_BUF, guest_call(ctx, PSO3_SysAlloc2_8002C6BC, g_u32(ctx, self + QV_BLOCKS) << 13));   /* SysAlloc2 */
            if (g_u32(ctx, self + QV_FILE_BUF) == 0) {
                g_w32(ctx, self + QV_STATE, 0x11);
            } else {
                const u32 d = sp + 8;                                       /* the card file description, 0x60 bytes */
                guest_call(ctx, SDK_memset, d, 0, 0x60);
                guest_call(ctx, SDK_strncpy, d, G_CARD_HDR_GAME_NAME, 0x12);         /* strncpy: game name */
                guest_call(ctx, SDK_strncpy, d + CARDHDR_COMMENT, ENTRY0 + 0x10, 0x22);   /* the entry's title */
                guest_call(ctx, SDK_memmove, d + CARDHDR_DATA, G_CARD_HDR_DATA16, 0x10);
                g_w32(ctx, d + 0x44, 0x80580CC8u);
                g_w32(ctx, d + 0x48, 0x80580CCCu);
                g_w16(ctx, d + 0x4c, 1);
                g_w16(ctx, d + 0x4e, 1);
                g_w32(ctx, d + 0x50, 0);
                g_w16(ctx, d + 0x54, 1);
                g_w32(ctx, d + CARDHDR_BUFFER, g_u32(ctx, ENTRY0 + 0x38));            /* data */
                g_w32(ctx, d + CARDHDR_LENGTH, g_u32(ctx, ENTRY0 + 0x34));            /* size */
                guest_call(ctx, PSO3_MemCard_SetFileBannerIcon, d, 3);
                const s32 blocks = (s32)guest_call(ctx, PSO3_MemCard_BuildFile, g_u32(ctx, self + QV_FILE_BUF), d, 0);   /* BuildFile */
                guest_call(ctx, PSO3_Stub_Nop_CE, d);
                if (blocks == -0x100) {
                    g_w32(ctx, self + QV_STATE, 0x11);
                } else {
                    if (blocks != (s32)g_u32(ctx, self + QV_BLOCKS)) g_w32(ctx, self + QV_BLOCKS, (u32)blocks);
                    g_w32(ctx, self + QV_STATE, 0xc);
                }
            }
        }
    }
    port_frame_leave(ctx, FRAME);
}
