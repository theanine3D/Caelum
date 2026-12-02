/* Batch30: online lobby/trade thunks, guild-card/save helpers, layout callbacks and window forwarders. */
#include "port.h"

/* Field offsets used below (names local to this file). */
enum {
    PLAYER_SLOT_RECORD = 0x94,   /* offset of the player record inside a lobby player slot */
    LIST_ENTRY_FIELD4  = 0x04,   /* second word of a list entry */
    CHATOWNER_CHAT     = 0x3C,   /* chat owner object: the open chat window */
    ROOMSLOT_WINDOW    = 0x84,   /* room-slot object: its window (current entry is read from it) */
    SHOPSEQ_TEXT       = 0x28,   /* shop sequence: the expanded text object */
    TRADE_HDR_BYTES    = 4,      /* trade packet header before the packed counters */
    TRADE_PACKET_STK   = 8,      /* stack slot: trade packet built in the original frame */
};
#define F32_1000000 (GUEST_R2-0x61B0) /* f32 1000000.0: default text wrap width */
void port_NetCb_GuildCardSearchResult(CPUState* ctx){guest_call(ctx,PSO3_NetConfig_CopySplit_Thunk);}

/** 80298304 PSO3_TCShopTradeSequence_GetText (9 instructions). r4 stays the text id. */
void port_TCShopTradeSequence_GetText(CPUState* ctx){guest_call(ctx,PSO3_CardTrade_FireEvent,ctx->gpr[4]);}

/** 8029A904 PSO3_CardTrade_FireEvent (10 instructions). Shop text group0x11. */
void port_CardTrade_FireEvent(CPUState* ctx){guest_call(ctx,PSO3_TextShop_GetString,0x11,ctx->gpr[3]);}

/** 8002A044 PSO3_Lobby_GetRoomSlot_Thunk3 (11 instructions). */
void port_Lobby_GetRoomSlot_Thunk3(CPUState* ctx){u32 slot=guest_call(ctx,PSO3_Lobby_GetRoomSlot,0);guest_call(ctx,PSO3_LobbySlot_IsValid_Thunk2,slot,0x1C);}

/** 80025EB8 PSO3_PackTradeCounters (11 instructions). Five word pairs to halfwords after a4-byte header. */
void port_PackTradeCounters(CPUState* ctx){
    u32 src=ctx->gpr[3],dst=ctx->gpr[4]+TRADE_HDR_BYTES,last=0;
    for(u32 i=0;i<5;++i){g_w16(ctx,dst,g_u32(ctx,src));last=g_u32(ctx,src+4);g_w16(ctx,dst+2,last);src+=8;dst+=4;}
    ctx->gpr[0]=last;ctx->gpr[3]=src;ctx->gpr[4]=dst;ctx->ctr=0;
}

/** 80028F08 PSO3_Lobby_GetPlayerSlot_Thunk (11 instructions). */
void port_Lobby_GetPlayerSlot_Thunk(CPUState* ctx){u32 slot=guest_call(ctx,PSO3_Lobby_GetPlayerSlot,0);guest_call(ctx,PSO3_LobbySlot_IsValid_Thunk3,slot,0xD2);}

/** 8017528C PSO3_RoomSlot_SendGuildCardForCurrentEntry (12 instructions). Current window entry -> player slot -> guild card -> network send. */
void port_RoomSlot_SendGuildCardForCurrentEntry(CPUState* ctx){
    u32 v=guest_call(ctx,PSO3_Window_GetCurrentEntry,g_u32(ctx,ctx->gpr[3]+ROOMSLOT_WINDOW));v=guest_call(ctx,PSO3_Lobby_GetPlayerSlot,v);
    v=guest_call(ctx,PSO3_RoomSlot_GetGuildCard,v);guest_call(ctx,PSO3_Net_Snd40AndSomething,v);
}

/** 802983F8 PSO3_TCShopTradeSequence_OnClose (13 instructions). */
void port_TCShopTradeSequence_OnClose(CPUState* ctx){u32 self=ctx->gpr[3];guest_call(ctx,PSO3_TShopSequence_OnClose);guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,self);}

/** 80028B68 PSO3_Lobby_GetPlayerSlot_Thunk2 (13 instructions). Player record at slot+0x94. */
void port_Lobby_GetPlayerSlot_Thunk2(CPUState* ctx){u32 slot=guest_call(ctx,PSO3_Lobby_GetPlayerSlot);ctx->gpr[3]=slot?slot+PLAYER_SLOT_RECORD:0;}

/** 80174F00 PSO3_PackTradeCountersAndSend (13 instructions). Packet built in the original frame at sp+8. */
void port_PackTradeCountersAndSend(CPUState* ctx){
    u32 counters=ctx->gpr[4],sp=port_frame_enter(ctx,0x20);
    guest_call(ctx,PSO3_PackTradeCounters,counters,sp+TRADE_PACKET_STK);guest_call(ctx,PSO3_Net_SndC3_ChoiceSearchQueryB,g_u32(ctx,G_NET_OBJECT),sp+TRADE_PACKET_STK);
    port_frame_leave(ctx,0x20);
}

/** 802B5F30 PSO3_Object_GetField4OfMatch (13 instructions). */
void port_Object_GetField4OfMatch(CPUState* ctx){u32 entry=guest_call(ctx,PSO3_List_FindEntryByKey);ctx->gpr[3]=entry?g_u32(ctx,entry+LIST_ENTRY_FIELD4):0;}

/** 801549B0 PSO3_TWindowChat_Close_Thunk (14 instructions). r3 is0 whenever nothing is closed. */
void port_TWindowChat_Close_Thunk(CPUState* ctx){
    u32 owner=g_u32(ctx,G_WINCTRL_INSTANCE),chat=owner?g_u32(ctx,owner+CHATOWNER_CHAT):0;
    if(chat)guest_call(ctx,PSO3_TWindowChat_Close,chat);else ctx->gpr[3]=0;
}

/** 8018050C PSO3_TWindowSubSymbolChatHelp_Update (15 instructions). */
void port_TWindowSubSymbolChatHelp_Update(CPUState* ctx){
    u32 self=ctx->gpr[3];guest_call(ctx,PSO3_TWindowSubSymbolChatHelp_HandleCycleButton,self);guest_call(ctx,PSO3_TWindowSubSymbolChatHelp_HandleToggleButtons,self);guest_call(ctx,PSO3_TWindow_Thunk150ebc,self);
}

/** 8029807C PSO3_TCShopTradeSequence_AbortTrade (15 instructions). Text0x1F, then session teardown. */
void port_TCShopTradeSequence_AbortTrade(CPUState* ctx){u32 self=ctx->gpr[3],text=guest_call(ctx,PSO3_TCShopTradeSequence_GetText,self,0x1F);guest_call(ctx,PSO3_CardTrade_SessionTeardown,self,text);}

/** 80118180 PSO3_SaveFile_CryptCRCAndHeaderAndGuild (17 instructions). Seed both words at804A7D28. */
void port_SaveFile_CryptCRCAndHeaderAndGuild(CPUState* ctx){
    u32 seed=guest_call(ctx,PSO3_GetGlobal5404_Field118_Thunk),pair=G_CRYPT_SEEDS;g_w32(ctx,pair+4,seed);g_w32(ctx,pair,seed);
    guest_call(ctx,PSO3_SaveFile_CryptBlockWithCRC,g_u32(ctx,G_CARD_CHAR_IMAGE),pair);guest_call(ctx,PSO3_MemCard_FillCharacterFileHeader);
    guest_call(ctx,PSO3_MemCard_DecryptGuildCard,g_u32(ctx,G_CARD_CHAR_IMAGE));
}

/** 8024ECF4 PSO3_LayoutElem_SetAeSprite (11 instructions). Callback8024EBEC; r7 keeps its high half. */
void port_LayoutElem_SetAeSprite(CPUState* ctx){ctx->gpr[7]=0x80250000u;ctx->gpr[6]=ctx->gpr[5];ctx->gpr[5]=PSO3_LayoutElem_DrawAeSprite;guest_call(ctx,PSO3_LayoutElem_SetDrawCallback_8024EF14);}

/** 80224D90 PSO3_LayoutElem_SetDrawCallback_Thunk7 (11 instructions). Callback80223A94. */
void port_LayoutElem_SetDrawCallback_Thunk7(CPUState* ctx){ctx->gpr[7]=0x80220000u;ctx->gpr[6]=ctx->gpr[5];ctx->gpr[5]=PSO3_Font_DrawModulatedString;guest_call(ctx,PSO3_LayoutElem_SetDrawCallback_8024EF14);}

/** 8012ED64 PSO3_TShopSequence_ShowExpandedText_RenderText (11 instructions). */
void port_TShopSequence_ShowExpandedText_RenderText(CPUState* ctx){u32 text=g_u32(ctx,ctx->gpr[3]+SHOPSEQ_TEXT);if(text)guest_call(ctx,PSO3_TShopSequence_ShowExpandedText,text);else ctx->gpr[3]=0;}

/** 802ED180 PSO3_TPlayerMotionCtrlB_GetMotionKindA (12 instructions). */
void port_TPlayerMotionCtrlB_GetMotionKindA(CPUState* ctx){ctx->gpr[3]=(s32)guest_call(ctx,PSO3_TObjPlayer_Controller_Call19513c)==2?4:1;}

/** 802ED150 PSO3_TPlayerMotionCtrlB_GetMotionKindC (12 instructions). */
void port_TPlayerMotionCtrlB_GetMotionKindC(CPUState* ctx){ctx->gpr[3]=(s32)guest_call(ctx,PSO3_TObjPlayer_Controller_Call19513c)==2?5:2;}

/** 802ED1B0 PSO3_TPlayerMotionCtrlB_GetMotionKindB (13 instructions). Branch-free3-or-0 select. */
void port_TPlayerMotionCtrlB_GetMotionKindB(CPUState* ctx){
    u32 kind=guest_call(ctx,PSO3_TObjPlayer_Controller_Call19513c);ctx->gpr[3]=kind==2?3:0;ctx->gpr[0]=3;
    ctx->xer=kind!=2?ctx->xer|0x20000000u:ctx->xer&~0x20000000u; /* addic carry */
}

/** 800D4494 PSO3_TObjMotion_ClearFlags30_Thunk (12 instructions). Bit0x10000 unless the global gate is set. */
void port_TObjMotion_ClearFlags30_Thunk(CPUState* ctx){
    u32 gate=g_u32(ctx,G_QVM_G_FREEZE);ctx->gpr[0]=gate;if(!gate){ctx->gpr[4]=0x10000;guest_call(ctx,PSO3_TObjMotion_ClearFlags30);}
}

/** 80157948 PSO3_TWindowCtrlMain_Update (8 instructions). */
void port_TWindowCtrlMain_Update(CPUState* ctx){guest_call(ctx,PSO3_Rand_SelectValue_Thunk);}

/** 80171224 PSO3_TWindowMessagePage_Render (8 instructions). */
void port_TWindowMessagePage_Render(CPUState* ctx){guest_call(ctx,PSO3_TWindowMessage_Render);}

/** 802E7820 PSO3_TWindowHelpKey_Update (8 instructions). */
void port_TWindowHelpKey_Update(CPUState* ctx){guest_call(ctx,PSO3_TWindow_Thunk150ebc);}

/** 801833A8 PSO3_TWindowMainMenu1P_ForwardSlot9 (8 instructions). */
void port_TWindowMainMenu1P_ForwardSlot9(CPUState* ctx){guest_call(ctx,PSO3_TWindowMainMenu_RebuildPage);}

/** 80151698 PSO3_TWindowText_MeasureWrapDefault (9 instructions). Default width from r2-0x61B0. */
void port_TWindowText_MeasureWrapDefault(CPUState* ctx){f64 width=g_f32(ctx,F32_1000000);ctx->fpr[1]=width;ctx->ps1[1]=width;guest_call(ctx,PSO3_TWindowText_MeasureWrap);}

/** 8016C62C PSO3_TWindow_AddItem (9 instructions). */
void port_TWindow_AddItem(CPUState* ctx){ctx->gpr[7]=0xFFFFFFFFu;guest_call(ctx,PSO3_TWindow_AddItemImpl);}

/** 8017017C PSO3_TWindow_AddLine (9 instructions). */
void port_TWindow_AddLine(CPUState* ctx){ctx->gpr[6]=0xFFFFFFFFu;guest_call(ctx,PSO3_TWindow_AddLineImpl);}

/** 80170234 PSO3_TWindowMessage_New_b (9 instructions). */
void port_TWindowMessage_New_b(CPUState* ctx){ctx->gpr[6]=4;guest_call(ctx,PSO3_TWindowMessage_New);}
