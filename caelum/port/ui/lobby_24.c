/* Batch24: recorded lobby/menu operations, text formatting and card-view rendering. */
#include "port.h"
/* Field offsets of the game objects touched below (names by meaning where known). */
enum {
    TRADELIST_DELAY = 0x8E,       /* s16 countdown ticked down once per update */
    SHOPSEQ_STATE = 0x20,         /* u32 current sequence state (3/4 = trade states) */
    SHOPSEQ_FIELD_30 = 0x30,      /* u32 cleared when the sequence moves on */
    SHOPSEQ_VTABLE = 0x18,        /* ptr to the object method table */
    SHOPSEQ_SHOW_METHOD = 0x1C    /* slot in that table: show text (self, text, kind) */
};
enum {
    CHAT_FLAGS = 0x1E,            /* u16 flags; bit 2 = input widget exists */
    TRADE_COUNTER_FLAGS = 0x1D,   /* u8 flags; bit 1 = counters need sending */
    WINDOW_PARTS = 0x24,          /* embedded window-parts block passed to WinParts_UpdateAll */
    MENU_FLAGS = 0x74,            /* u16 TWindowMenu flags; 0x200 = pad input disabled */
    INPUTNUM_FLAGS = 0x64,        /* u16 TWindowInputNumber flags; 0x20 = pad input disabled */
    MAINMENU_SUBWINDOW = 0x20,    /* ptr to the open sub-window */
    KEYBOARD_INPUT = 0x70,        /* ptr to the edited input object */
    DEFERRED_RENDERING = 0x1C,    /* u32 flag set while the deferred list is being rendered */
    DELCARD_HELP_OBJECT = 0x38,   /* ptr to the help-card object */
    DELCARD_CARD = 0x1E,          /* s16 card id currently shown in the help */
    WINDOW_PRIORITY = 0x1C,       /* f32 draw priority */
    AELAYER_CHILD = 0x2C,         /* ptr to the child layer drawn by DrawTransformedZeroed */
    TEXT_COUNT = 0,               /* s16 number of text parts (>1 appends a second text) */
    TEXT_FIRST_ID = 4,            /* s16 first text id */
    TEXT_SECOND_ID = 6,           /* s16 text id appended after the first */
    CARDIMG_FIRST_RES = 0x20,     /* first of four resource pointers (0x20..0x2C) */
    CARDIMG_LAST_RES = 0x2C,
    CARDIMG_FLAGS = 0xDC          /* u32 flags; bit 4 = line setup done */
};
#define LOBBY_SLOT_TABLE G_LOBBY_ENTRY_TABLE /* table of lobby slots (4 entries) */
enum {
    LOBBY_ROOM_SLOT_SIZE = 0x1C,  /* bytes per room slot */
    LOBBY_SLOT_COUNT = 4,
    SDA_BIN_MODEL_TABLE = 0x5AC8  /* r13 - 0x5AC8: pointer to the loaded bin-model table */
};
void port_TWindowTradeList_Update(CPUState* ctx){
    /* Run the base menu update, then count the delay down (0 stays 0). */
    u32 self=ctx->gpr[3];guest_call(ctx,PSO3_TVerticalMenuWindow_Update,self);
    s32 delay=g_s16(ctx,self+TRADELIST_DELAY);ctx->gpr[3]=(u32)delay;
    if(delay)g_w16(ctx,self+TRADELIST_DELAY,(u32)delay-1);
}

/** 80298328 PSO3_TCShopTradeSequence_ShowMessageThenExit (16 instructions). */
void port_TCShopTradeSequence_ShowMessageThenExit(CPUState* ctx){
    /* Show the message, switch the shop window to state 0x1D (exit) and clear field 0x30. */
    u32 self=ctx->gpr[3],text=ctx->gpr[4];guest_call(ctx,PSO3_TCShopTradeSequence_ShowMessage,self,text);
    guest_call(ctx,PSO3_TShopWindowBase_Set_20,self,0x1D);g_w32(ctx,self+SHOPSEQ_FIELD_30,0);
}

/** 8002A228 PSO3_Lobby_RequestFreeBattle (16 instructions). */
void port_Lobby_RequestFreeBattle(CPUState* ctx){
    /* Submit a free-battle room for the player slot unless the slot already has a room entry. */
    u32 slot=guest_call(ctx,PSO3_Lobby_GetPlayerSlot,ctx->gpr[3]);
    if(!guest_call(ctx,PSO3_Lobby_GetRoomSlot_Thunk2,slot))guest_call(ctx,PSO3_Lobby_SubmitBattleRoom,slot);
}

/** 8015173C PSO3_TWindowChat_RecreateInput (16 instructions). */
void port_TWindowChat_RecreateInput(CPUState* ctx){
    /* Close the input widgets, clear the input-exists flag, then build a fresh input widget. */
    u32 self=ctx->gpr[3];guest_call(ctx,PSO3_TWindowChat_CloseInputWidgets,self);
    g_w16(ctx,self+CHAT_FLAGS,g_u16(ctx,self+CHAT_FLAGS)&~2u);guest_call(ctx,PSO3_TWindowChat_CreateInputWidget,self);
}

/** 80174F78 PSO3_SendTradeCounters_Thunk (17 instructions). */
void port_SendTradeCounters_Thunk(CPUState* ctx){
    /* Send the trade counters once when flagged, then clear the flag. */
    u32 self=ctx->gpr[3];if(g_u8(ctx,self+TRADE_COUNTER_FLAGS)&1){
        guest_call(ctx,PSO3_SendTradeCounters,self);g_w8(ctx,self+TRADE_COUNTER_FLAGS,g_u8(ctx,self+TRADE_COUNTER_FLAGS)&~1u);
    }
}

/** 802983B4 PSO3_TCShopTradeSequence_GoToDeleteOrTrade (17 instructions). */
void port_TCShopTradeSequence_GoToDeleteOrTrade(CPUState* ctx){
    /* States 3/4 go to state 5, everything else to state 0x15. */
    u32 self=ctx->gpr[3],state=g_u32(ctx,self+SHOPSEQ_STATE);
    guest_call(ctx,PSO3_TShopWindowBase_Set_20,self,(state==3||state==4)?5:0x15);
}

/** 80298E1C PSO3_TCShopTradeSequence_St07_BeginOnlineTrade (17 instructions). */
void port_TCShopTradeSequence_St07_BeginOnlineTrade(CPUState* ctx){
    /* Look up the trade side, update the battle state from it, go to state 8 and clear field 0x30. */
    u32 self=ctx->gpr[3],side=guest_call(ctx,PSO3_TCShopTradeSequence_IsTradeMode,self);
    guest_call(ctx,PSO3_Battle_SetStateFromSlotIfActive,side);guest_call(ctx,PSO3_TShopWindowBase_Set_20,self,8);g_w32(ctx,self+SHOPSEQ_FIELD_30,0);
}

/** 8002A070 PSO3_Lobby_RequestRatedBattle (17 instructions). */
void port_Lobby_RequestRatedBattle(CPUState* ctx){
    /* Remove the entry from the room slot (and clear it) for a rated-battle request. */
    u32 entry=ctx->gpr[3],rooms=guest_call(ctx,PSO3_Lobby_GetRoomSlot,0);guest_call(ctx,PSO3_LobbyRoom_RemoveAndClearValid,entry,rooms,LOBBY_ROOM_SLOT_SIZE);
}

/** 8002A0B4 PSO3_Lobby_GetRoomSlot_Thunk2 (17 instructions). */
void port_Lobby_GetRoomSlot_Thunk2(CPUState* ctx){
    /* Update the participant record of the entry in the room slot. */
    u32 entry=ctx->gpr[3],rooms=guest_call(ctx,PSO3_Lobby_GetRoomSlot,0);guest_call(ctx,PSO3_LobbyRoom_FindAndUpdateParticipant,entry,rooms,LOBBY_ROOM_SLOT_SIZE);
}

/** 8002A268 PSO3_Lobby_SubmitBattleRoom (17 instructions). */
void port_Lobby_SubmitBattleRoom(CPUState* ctx){
    /* Fill the room slot from the entry to submit the battle room. */
    u32 entry=ctx->gpr[3],rooms=guest_call(ctx,PSO3_Lobby_GetRoomSlot,0);guest_call(ctx,PSO3_LobbySlot_FillValidFromEntry,entry,rooms,LOBBY_ROOM_SLOT_SIZE);
}

/** 800299DC PSO3_LobbyRoom_RemoveAndClear (18 instructions). */
void port_LobbyRoom_RemoveAndClear(CPUState* ctx){
    /* Clear the lobby slot table; if no slot is valid any more, mark the lobby UI object for deletion. */
    guest_call(ctx,PSO3_LobbyRoom_RemoveAndClearValid,0,LOBBY_SLOT_TABLE,LOBBY_SLOT_COUNT);
    if(!guest_call(ctx,PSO3_LobbySlot_IsValid,LOBBY_SLOT_TABLE))guest_call(ctx,PSO3_UIObject_MarkForDelete_ThunkA);
}

/** 801804C0 PSO3_TWindowSubSymbolChatHelp_Render (19 instructions). */
void port_TWindowSubSymbolChatHelp_Render(CPUState* ctx){
    /* Build draw params, dispatch the window draw, then draw the button hints. */
    u32 self=ctx->gpr[3],params=guest_call(ctx,PSO3_TWindow_BuildDrawParams_Thunk,self);
    guest_call(ctx,PSO3_TWindow_DispatchByFlag80000,self,params);guest_call(ctx,PSO3_TWindowSubSymbolChatHelp_DrawButtonHints,self,params);
}

/** 80298368 PSO3_TCShopTradeSequence_ShowTextById (19 instructions). */
void port_TCShopTradeSequence_ShowTextById(CPUState* ctx){
    /* Look up the text and call the virtual show-text method (r12 = method for the call). */
    u32 self=ctx->gpr[3],id=ctx->gpr[4],kind=ctx->gpr[5];
    u32 text=guest_call(ctx,PSO3_TCShopTradeSequence_GetText,self,id),method=g_u32(ctx,g_u32(ctx,self+SHOPSEQ_VTABLE)+SHOPSEQ_SHOW_METHOD);
    ctx->gpr[12]=method;guest_call(ctx,method,self,text,kind);
}

/** 80175508 PSO3_Lobby_GetRoomSlot_Thunk (20 instructions). */
void port_Lobby_GetRoomSlot_Thunk(CPUState* ctx){
    /* Fetch the room slot and forward it with the arguments to the current-entry helper. */
    u32 self=ctx->gpr[3],target=ctx->gpr[4],cached=ctx->gpr[5],rooms=guest_call(ctx,PSO3_Lobby_GetRoomSlot,0);
    guest_call(ctx,PSO3_Window_GetCurrentEntry_Thunk4,self,target,cached,rooms);
}

/* This packet's original header, padding and record reside on the guest stack. */
/** 800292EC PSO3_LobbySlot_CopyFields_Thunk (20 instructions). */
void port_LobbySlot_CopyFields_Thunk(CPUState* ctx){
    u32 player=ctx->gpr[3],sp=port_frame_enter(ctx,0xB0);guest_call(ctx,PSO3_Nop_Thunk16,sp+8);
    u32 record=guest_call(ctx,PSO3_Global_Get5d40);guest_call(ctx,PSO3_LobbySlot_CopyFields,sp+12,record);
    guest_call(ctx,PSO3_Net_SendToPlayerOrLoopback_Thunk5,sp+8,player);port_frame_leave(ctx,0xB0);
}

/** 80151560 PSO3_TWindowBreakIn_Render (16 instructions). */
void port_TWindowBreakIn_Render(CPUState* ctx){
    /* Build draw params, then update all window parts. */
    u32 self=ctx->gpr[3],params=guest_call(ctx,PSO3_TWindow_BuildDrawParams_Thunk,self);guest_call(ctx,PSO3_WinParts_UpdateAll,self,self+WINDOW_PARTS,params);
}

/** 80170578 PSO3_TWindowMessageInfomation_Render (16 instructions). */
void port_TWindowMessageInfomation_Render(CPUState* ctx){
    /* Build scrolled draw params, then update all window parts. */
    u32 self=ctx->gpr[3],params=guest_call(ctx,PSO3_TWindow_BuildDrawParamsScrolled,self);guest_call(ctx,PSO3_WinParts_UpdateAll,self,self+WINDOW_PARTS,params);
}

/** 8016CDB4 PSO3_TWindowMenu_Pad_Pressed (16 instructions). */
void port_TWindowMenu_Pad_Pressed(CPUState* ctx){
    /* Result 0 when pad input is disabled, else whether the button mask is pressed. */
    u32 self=ctx->gpr[3],mask=ctx->gpr[4];
    ctx->gpr[3]=(g_u16(ctx,self+MENU_FLAGS)&0x200)?0:guest_call(ctx,PSO3_Pad_IsPressedWithStick,G_PAD_RECORD_COPY,mask);
}

/** 8015DD00 PSO3_TWindowInputNumber_Pad_Pressed (16 instructions). */
void port_TWindowInputNumber_Pad_Pressed(CPUState* ctx){
    /* Result 0 when pad input is disabled, else whether the button mask is pressed. */
    u32 self=ctx->gpr[3],mask=ctx->gpr[4];
    ctx->gpr[3]=(g_u16(ctx,self+INPUTNUM_FLAGS)&0x20)?0:guest_call(ctx,PSO3_Pad_IsPressedWithStick,G_PAD_RECORD_COPY,mask);
}

/** 8015579C PSO3_Window_ApplyPreset (16 instructions). */
void port_Window_ApplyPreset(CPUState* ctx){
    /* If the shortcut has an entry, call it as a pointer-to-member function. */
    u32 member=ctx->gpr[4],entry=guest_call(ctx,PSO3_ShortCut_GetEntry,ctx->gpr[3]);
    if(entry){ctx->gpr[12]=member;guest_call(ctx,SDK___ptmf_scall,entry);}
}

/** 8016A154 PSO3_TWindowMainMenu_DeleteSubWindow (16 instructions). */
void port_TWindowMainMenu_DeleteSubWindow(CPUState* ctx){
    /* Delete the open sub-window, if any, and forget it. */
    u32 self=ctx->gpr[3],child=g_u32(ctx,self+MAINMENU_SUBWINDOW);ctx->gpr[3]=child;
    if(child){guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,child);g_w32(ctx,self+MAINMENU_SUBWINDOW,0);}
}

/** 801684B8 PSO3_TWindowKeyBoardSoft_RefreshAfterEdit (16 instructions). */
void port_TWindowKeyBoardSoft_RefreshAfterEdit(CPUState* ctx){
    /* With an input object, refresh its language state and the input mode. */
    u32 self=ctx->gpr[3],input=g_u32(ctx,self+KEYBOARD_INPUT);ctx->gpr[3]=input;
    if(input){guest_call(ctx,PSO3_Object_SetLangState,input);guest_call(ctx,PSO3_TWindowKeyBoardSoft_UpdateInputMode,self);}
}

/** 801B6F20 PSO3_TDeferredRenderList_Render (17 instructions). */
void port_TDeferredRenderList_Render(CPUState* ctx){
    /* Render everything with the rendering flag set, then clear the flag and the list. */
    u32 self=ctx->gpr[3];g_w32(ctx,self+DEFERRED_RENDERING,1);guest_call(ctx,PSO3_TDeferredRenderList_RenderAll,self);
    g_w32(ctx,self+DEFERRED_RENDERING,0);guest_call(ctx,PSO3_TDeferredRenderList_Clear,self);
}

/** 80304394 PSO3_TWindowDeleteCardCtrl_UpdateHelpCardIfChanged (17 instructions). */
void port_TWindowDeleteCardCtrl_UpdateHelpCardIfChanged(CPUState* ctx){
    /* Only when a help object exists and the card changed: store it and tell the help object. */
    u32 self=ctx->gpr[3],card=ctx->gpr[4];
    if(g_u32(ctx,self+DELCARD_HELP_OBJECT)&&(s16)card!=g_s16(ctx,self+DELCARD_CARD)){
        g_w16(ctx,self+DELCARD_CARD,card);guest_call(ctx,PSO3_Object_SetHalf2c,g_u32(ctx,self+DELCARD_HELP_OBJECT),card);
    }
}

/** 8014ED84 PSO3_TWindowBase_SetPriorityAndReinsert (17 instructions). */
void port_TWindowBase_SetPriorityAndReinsert(CPUState* ctx){
    /* f1 = new priority (stored as f32); tick timers, store, then re-sort the window by priority. */
    u32 self=ctx->gpr[3];double priority=ctx->fpr[1];guest_call(ctx,PSO3_Object_TickListTimers,self);
    union{float f;u32 u;}v;v.f=(float)priority;g_w32(ctx,self+WINDOW_PRIORITY,v.u);guest_call(ctx,PSO3_TWindowBase_ReinsertByPriority,self);
}

/* TAeLayer fields (named in readability round 3). */
enum {
    AELAYER_ELEM = 0x1C,   /* embedded layout element (arg of DrawTransformed) */
};

/** 802F0BD0 PSO3_TAeLayer_DrawTransformedZeroed (19 instructions). */
void port_TAeLayer_DrawTransformedZeroed(CPUState* ctx){
    /* With a child layer draw it into the matrix; otherwise zero the 0x30-byte matrix. */
    u32 layer=g_u32(ctx,ctx->gpr[3]+AELAYER_CHILD),matrix=ctx->gpr[4];
    if(layer)guest_call(ctx,PSO3_TAeLayer_DrawTransformed_8024ED4C,layer+AELAYER_ELEM,2,matrix);
    else guest_call(ctx,SDK_memset,matrix,0,0x30);
}

/** 801C8A1C PSO3_TextTable_DrawById (22 instructions). */
void port_TextTable_DrawById(CPUState* ctx){
    /* Fetch the string for the id and format it (with level) into the buffer. */
    u32 self=ctx->gpr[3],id=ctx->gpr[4],buffer=ctx->gpr[5],length=ctx->gpr[6];
    u32 text=guest_call(ctx,PSO3_TextTable_GetString,id);guest_call(ctx,PSO3_TextTable_FormatWithLevel,self,id,text,buffer,length);
}

/** 801C89B4 PSO3_TextTable_DrawAndAppend (26 instructions). */
void port_TextTable_DrawAndAppend(CPUState* ctx){
    /* Draw the first text; with more than one part, append the second text id after it. */
    u32 self=ctx->gpr[3],buffer=ctx->gpr[4],length=ctx->gpr[5];
    guest_call(ctx,PSO3_TextTable_DrawById,self,(u32)g_s16(ctx,self+TEXT_FIRST_ID),buffer,length);
    if(g_s16(ctx,self+TEXT_COUNT)>1){
        guest_call(ctx,PSO3_Str_FitsIn128_Thunk,buffer,length);guest_call(ctx,PSO3_Str_AppendTextId,(u32)g_s16(ctx,self+TEXT_SECOND_ID),buffer,length);
    }
}

/** 80312C38 PSO3_TAeViewCardImage_SetupDrawLine (30 instructions). */
void port_TAeViewCardImage_SetupDrawLine(CPUState* ctx){
    /* When resources are ready: set flag 20 on the four resource objects, mark done, set the draw-line flag. */
    u32 self=ctx->gpr[3];if(!guest_call(ctx,PSO3_TAeViewCardImage_AreResourcesReady,self))return;
    for(u32 offset=CARDIMG_FIRST_RES;offset<=CARDIMG_LAST_RES;offset+=4)guest_call(ctx,PSO3_CardObjFlags_Set20_8024F244,g_u32(ctx,self+offset)+0x1C);
    g_w32(ctx,self+CARDIMG_FLAGS,g_u32(ctx,self+CARDIMG_FLAGS)|4);guest_call(ctx,PSO3_TAdDrawLineTask_SetFlag4,self);
}

/** 8006B564 PSO3_BinModel_GetEntryAndAux (23 instructions). */
void port_BinModel_GetEntryAndAux(CPUState* ctx){
    /* Both output pointers are required. Write the model entry (id&0xFF)+2 and the aux value 0. */
    u32 id=ctx->gpr[3],entry=ctx->gpr[4],aux=ctx->gpr[5];if(!entry||!aux)return;
    u32 model=guest_call(ctx,PSO3_BinModel_GetEntry_8001B6B0,g_u32(ctx,SMALL_DATA(-SDA_BIN_MODEL_TABLE)),(id&0xFF)+2);g_w32(ctx,entry,model);
    u32 value=guest_call(ctx,PSO3_BinModel_GetEntryAux0C_8001B69C,g_u32(ctx,SMALL_DATA(-SDA_BIN_MODEL_TABLE)),0);g_w32(ctx,aux,value);
}
