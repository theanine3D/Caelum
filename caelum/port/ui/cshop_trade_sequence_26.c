/* Batch26: online menu lifecycle, lobby/mail records and rendering. */
#include "port.h"
static void float26(CPUState* ctx,u32 at,float value){union{float f;u32 u;}v={value};g_w32(ctx,at,v.u);}
static void set_fpr(CPUState* ctx,u32 reg,double value){ctx->fpr[reg]=value;ctx->ps1[reg]=value;}

/* Field offsets of the objects handled in this file. */
enum {
    /* TCShopTradeSequence (card shop trade sequence) */
    TRADESEQ_WAIT_TIMER = 0x30,   /* frames waited so far, counted up as an int */
    TRADESEQ_REQUEST_SENT = 0x38, /* set to 1 once the trade request was sent */
    TRADESEQ_CARD_VIEW = 0x58,    /* card view object, 0 when none */
    /* TWindowSubSymbolChatFaceType */
    CHATFACE_SOURCE_PTR = 0x68,   /* points at the s8 that selects the icon table entry */
    CHATFACE_CHILD_WINDOW = 0x6C, /* child object drawn after the face window */
    CHATFACE_ENTRY_ICON = 0x30,   /* entry: icon pointer */
    CHATFACE_ENTRY_X = 0xC,       /* entry: x position */
    CHATFACE_ENTRY_Y = 0x10,      /* entry: y position */
    /* Window parts list, shared by the window classes (self + 0x24) */
    WINDOW_PARTS = 0x24,
    /* TWindowChat */
    CHAT_INPUT = 0x80,
    /* TWindowTradeList */
    TRADELIST_VTABLE = 0x18,
    TRADELIST_FIELD_8C = 0x8C,
    TRADELIST_FIELD_8E = 0x8E,
    /* TWindowShortCut */
    SHORTCUT_OBJECT = 0x64,
    /* WindowObj */
    WINDOWOBJ_TARGET = 0x20,      /* target window whose rect is moved */
    WINDOWOBJ_TARGET_X = 0x34,
    WINDOWOBJ_TARGET_Y = 0x38,
    /* TCDeckEdit sub menu "select kind" */
    DECKEDIT_STATE = 0x128,
    DECKEDIT_OPPONENT = 0x28,
    DECKEDIT_VIEW = 0x130,
    /* TCCAeObjCard */
    AEOBJCARD_FLAGS = 0x49,
    /* TAeLayer */
    AELAYER_EMBEDDED = 0x1C,      /* the embedded layout element (what the LayoutElem_* calls take) */
    /* Lobby room record array: size of one record in bytes */
    LOBBY_RECORD_SIZE = 0x90,
    /* Constant pool offsets (GUEST_R2 - x) */
    CP_CURSOR_INSET = 0x58F0,     /* f32 3.0: cursor frame inset */
    CP_CURSOR_W = 0x58EC,         /* f32 66.0 */
    CP_CURSOR_H = 0x58E8,         /* f32 0.3 */
    CP_TEARDOWN_FRAMES = 0x3A9C,  /* f32 90.0: frames before cancel is accepted */
    CP_POS_X_BIAS = 0x6EB0,       /* f32 4.0: subtracted from x */
    CP_POS_Y_BIAS = 0x6EAC        /* f32 10.0: subtracted from y */
};

/* LobbyEntry fields (named in readability round 3). */
enum {
    LOBBYENTRY_ID = 0xC,   /* u32 id copied to the profile record's first word */
};

/** 8014D8A4 PSO3_NetConfig_CopySplit_Thunk (22 instructions). */
void port_NetConfig_CopySplit_Thunk(CPUState* ctx){
    u32 entry=ctx->gpr[3],index=guest_call(ctx,PSO3_List_RemoveMatching,g_u32(ctx,entry+LOBBYENTRY_ID));
    guest_call(ctx,PSO3_NetConfig_CopySplit,G_NET_CONFIG_ARRAY+index*0xBC,entry);
    u32 old=g_u32(ctx,G_NETCONFIG_THUNK_SERIAL);ctx->gpr[3]=old;g_w32(ctx,G_NETCONFIG_THUNK_SERIAL,old+1);
    guest_call(ctx,PSO3_Global_Set4fc4Bit2);
}

/** 8017F9C4 PSO3_TWindowSubSymbolChatFaceType_RefreshEntryIcons (23 instructions). */
void port_TWindowSubSymbolChatFaceType_RefreshEntryIcons(CPUState* ctx){
    u32 self=ctx->gpr[3];for(u32 i=0;i<4;++i){
        u32 entry=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,i),source=g_u32(ctx,self+CHATFACE_SOURCE_PTR);
        u32 icon=guest_call(ctx,PSO3_Table_GetPointer6,(u32)g_s8(ctx,source));g_w32(ctx,entry+CHATFACE_ENTRY_ICON,icon);
    }
}

/** 801752BC PSO3_TWindowChat_MaskAndFreeInput (26 instructions). */
void port_TWindowChat_MaskAndFreeInput(CPUState* ctx){
    u32 encoded=guest_call(ctx,PSO3_TWindowChat_NewEncodedInput,g_u32(ctx,ctx->gpr[3]+CHAT_INPUT));
    u32 target=guest_call(ctx,PSO3_Global_GetAddr38c160),buffer=guest_call(ctx,PSO3_StrBuf_GetBase,target);
    guest_call(ctx,PSO3_WordFilter_MaskBadWords,encoded,buffer);buffer=guest_call(ctx,PSO3_StrBuf_GetBase);
    u32 recipient=guest_call(ctx,PSO3_Object_Get0WordE,target);guest_call(ctx,PSO3_Net_Snd81_SimpleMailWithCopy,recipient,buffer);
    guest_call(ctx,PSO3_OperatorDelete_800A546C,encoded);
}

/** 80029A30 PSO3_LobbyRoom_RemoveAndClearValid (27 instructions). */
void port_LobbyRoom_RemoveAndClearValid(CPUState* ctx){
    u32 index=ctx->gpr[3],records=ctx->gpr[4],count=ctx->gpr[5];
    if((s32)index<(s32)(count-1)){
        u32 dest=records+index*LOBBY_RECORD_SIZE,words=((count-index-1)*LOBBY_RECORD_SIZE)>>2;
        guest_call(ctx,0x8038CF18,dest,dest+LOBBY_RECORD_SIZE,words);
    }
    guest_call(ctx,PSO3_LobbyRoom_ClearValid,records+(count-1)*LOBBY_RECORD_SIZE);
}

/** 80298F70 PSO3_TCShopTradeSequence_St06_WaitCardView (28 instructions). */
void port_TCShopTradeSequence_St06_WaitCardView(CPUState* ctx){
    /* Wait until the card view reports done, then delete it and show the exit message. */
    u32 self=ctx->gpr[3],view=g_u32(ctx,self+TRADESEQ_CARD_VIEW);ctx->gpr[3]=view;
    if(!view||!guest_call(ctx,PSO3_Object_Get2558Bit0,view))return;
    view=g_u32(ctx,self+TRADESEQ_CARD_VIEW);ctx->gpr[3]=view;
    if(view){guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,view);g_w32(ctx,self+TRADESEQ_CARD_VIEW,0);}
    u32 text=guest_call(ctx,PSO3_TCShopTradeSequence_GetText,self,1);guest_call(ctx,PSO3_TCShopTradeSequence_ShowMessageThenExit,self,text);
}

/** 8017F954 PSO3_TWindowSubSymbolChatFaceType_DrawCursor (28 instructions). */
void port_TWindowSubSymbolChatFaceType_DrawCursor(CPUState* ctx){
    u32 self=ctx->gpr[3],params=ctx->gpr[4],sp=port_frame_enter(ctx,0x20);
    u32 index=guest_call(ctx,PSO3_TWindowSubSymbolChat_Face_GetSelectedIndex,self),entry=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,index);
    float inset=g_f32(ctx,GUEST_R2-CP_CURSOR_INSET);
    float26(ctx,sp+8,(float)(g_f32(ctx,entry+CHATFACE_ENTRY_X)-inset));
    float26(ctx,sp+12,(float)(g_f32(ctx,entry+CHATFACE_ENTRY_Y)-inset));
    set_fpr(ctx,1,g_f32(ctx,GUEST_R2-CP_CURSOR_W));set_fpr(ctx,2,g_f32(ctx,GUEST_R2-CP_CURSOR_H));
    guest_call(ctx,PSO3_SymbolChat_DrawCursorFrame,params,sp+8);port_frame_leave(ctx,0x20);
}

/** 8017FA20 PSO3_TWindowSubSymbolChatFaceType_Render (28 instructions). */
void port_TWindowSubSymbolChatFaceType_Render(CPUState* ctx){
    u32 self=ctx->gpr[3],params=guest_call(ctx,PSO3_TWindow_BuildDrawParams_Thunk,self);
    guest_call(ctx,PSO3_TWindowSubSymbolChatFaceType_RefreshEntryIcons,self);guest_call(ctx,PSO3_TWindow_DispatchByFlag80000,self,params);guest_call(ctx,PSO3_TWindowSubSymbolChatFaceType_DrawCursor,self,params);
    guest_call(ctx,PSO3_Thunk_80182978,g_u32(ctx,self+CHATFACE_CHILD_WINDOW),params);guest_call(ctx,PSO3_WinParts_UpdateAll,self,self+WINDOW_PARTS,params);
}

/* Original pairs load both words before either store, including for overlaps. */
static void copy_pair26(CPUState* ctx,u32 dest,u32 source){
    u32 a=g_u32(ctx,source),b=g_u32(ctx,source+4);g_w32(ctx,dest,a);g_w32(ctx,dest+4,b);
}
/* NetConfig fields (named in readability round 3). */
enum {
    NETCONFIG_GAP_WORD = 0x40,   /* u32 lone word between the two 8-byte-pair blocks */
};

/** 800F3BD4 PSO3_NetConfig_Copy (28 instructions). */
void port_NetConfig_Copy(CPUState* ctx){
    u32 dest=ctx->gpr[3],source=ctx->gpr[4];
    for(u32 i=0;i<0x40;i+=8)copy_pair26(ctx,dest+i,source+i);
    g_w32(ctx,dest+NETCONFIG_GAP_WORD,g_u32(ctx,source+NETCONFIG_GAP_WORD));
    for(u32 i=0x44;i<=0x5C;i+=8)copy_pair26(ctx,dest+i,source+i);
}

/** 80298AA8 PSO3_TCShopTradeSequence_St09_SendTradeRequest (28 instructions). */
void port_TCShopTradeSequence_St09_SendTradeRequest(CPUState* ctx){
    /* Show the request message, reset the wait timer and send the trade request packet. */
    u32 self=ctx->gpr[3],sp=port_frame_enter(ctx,0x20),text=guest_call(ctx,PSO3_TCShopTradeSequence_GetText,self,4);
    guest_call(ctx,PSO3_TCShopTradeSequence_ShowMessage,self,text);guest_call(ctx,PSO3_TShopWindowBase_Set_20,self,0xA);g_w32(ctx,self+TRADESEQ_WAIT_TIMER,0);
    guest_call(ctx,PSO3_GetGlobalByte6CC8ViaThunk,sp+8);g_w8(ctx,sp+0x10,2);guest_call(ctx,PSO3_Net_PrepareAndSend,sp+8);
    g_w32(ctx,self+TRADESEQ_REQUEST_SENT,1);port_frame_leave(ctx,0x20);
}

/** 80297FC4 PSO3_TCShopTradeSequence_WaitThenTeardown (33 instructions). */
void port_TCShopTradeSequence_WaitThenTeardown(CPUState* ctx){
    /* Count frames; after 90 frames a cancel press tears the trade session down. */
    u32 self=ctx->gpr[3],sp=port_frame_enter(ctx,0x20),old=g_u32(ctx,self+TRADESEQ_WAIT_TIMER);
    g_w32(ctx,sp+8,0x43300000);g_w32(ctx,sp+12,old^0x80000000u);g_w32(ctx,self+TRADESEQ_WAIT_TIMER,old+1);
    float elapsed=(float)(s32)old;set_fpr(ctx,1,elapsed);
    if(elapsed>g_f32(ctx,GUEST_R2-CP_TEARDOWN_FRAMES)&&guest_call(ctx,PSO3_TShopSequence_IsCancelPressed,self)){
        u32 text=guest_call(ctx,PSO3_TCShopTradeSequence_GetText,self,0x1D);guest_call(ctx,PSO3_CardTrade_SessionTeardown,self,text);
    }
    port_frame_leave(ctx,0x20);
}

/** 80029610 PSO3_LobbySlot_FillValidFromEntry (33 instructions). */
void port_LobbySlot_FillValidFromEntry(CPUState* ctx){
    u32 source=ctx->gpr[3],record=ctx->gpr[4];s32 count=(s32)ctx->gpr[5],i=0;
    u32 guild=guest_call(ctx,PSO3_RoomSlot_GetGuildCard,source);
    for(;i<count;++i,record+=LOBBY_RECORD_SIZE){
        if(!guest_call(ctx,PSO3_LobbySlot_IsValid,record)||guest_call(ctx,PSO3_RoomSlot_GetGuildCard,record)==guild)break;
    }
    if(i<count)guest_call(ctx,PSO3_LobbySlot_FillFromEntry,record,source);
}

/** 8029982C PSO3_TCShopTradeSequence_CreateB (20 instructions). */
void port_TCShopTradeSequence_CreateB(CPUState* ctx){
    u32 mode=ctx->gpr[3],object=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x5C);
    if(object)guest_call(ctx,PSO3_TCShopTradeSequence_Ctor,object,g_u32(ctx,G_WEIGHT_OWNER_PTR),mode,1);
}

/** 802A096C PSO3_TWindowTradeList_Dtor (22 instructions). */
void port_TWindowTradeList_Dtor(CPUState* ctx){
    u32 self=ctx->gpr[3],destroy=ctx->gpr[4];if(self){
        g_w32(ctx,self+TRADELIST_VTABLE,VTABLE_TWindowTradeList);guest_call(ctx,PSO3_TVerticalMenuWindow_Dtor,self,0);
        if((s16)destroy>0)guest_call(ctx,PSO3_Heap_Free,self);
    }
    ctx->gpr[3]=self;
}

/** 802A0828 PSO3_TWindowTradeList_Create (25 instructions). */
void port_TWindowTradeList_Create(CPUState* ctx){
    u32 owner=ctx->gpr[3],params=ctx->gpr[4],kind=ctx->gpr[5],count=ctx->gpr[6];
    guest_call(ctx,PSO3_Params8045bbdc_Set,params,kind);u32 object=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x90);
    if(object)guest_call(ctx,PSO3_TWindowTradeList_Ctor,object,owner,count,kind);
}

/** 802A09C4 PSO3_TWindowTradeList_Ctor (26 instructions). */
void port_TWindowTradeList_Ctor(CPUState* ctx){
    u32 self=ctx->gpr[3],owner=ctx->gpr[4],count=ctx->gpr[5],kind=ctx->gpr[6];
    guest_call(ctx,PSO3_TWindowAdditionList_Ctor,self,owner,kind,(u32)(s32)(s16)count);
    g_w32(ctx,self+TRADELIST_VTABLE,VTABLE_TWindowTradeList);g_w32(ctx,self,g_u32(ctx,G_TWINDOWTRADELIST_CLASS_PTR));
    guest_call(ctx,PSO3_SysAlloc_ThunkA,self);g_w16(ctx,self+TRADELIST_FIELD_8C,4);g_w16(ctx,self+TRADELIST_FIELD_8E,0);ctx->gpr[3]=self;
}

/** 8027E8F8 PSO3_TCDeckEdit_SubMenu_SelectKind_StateWaitFadeOut (18 instructions). */
void port_TCDeckEdit_SubMenu_SelectKind_StateWaitFadeOut(CPUState* ctx){
    u32 self=ctx->gpr[3],view=g_u32(ctx,self+DECKEDIT_VIEW);ctx->gpr[3]=view;
    if(view&&!guest_call(ctx,PSO3_Field20_IsZero,view))g_w32(ctx,self+DECKEDIT_STATE,7);
}

static void message_layout26(CPUState* ctx,u32 layout,u32 style){
    u32 params=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,layout),window=guest_call(ctx,PSO3_TWindowMessage_New_b,params,style,1);
    guest_call(ctx,PSO3_TWindow_SetFlag30Bit19,window);ctx->gpr[3]=window;
}
/** 801760A0 PSO3_TWindowMessage_CreateWithLayoutAlt (18 instructions). */
void port_TWindowMessage_CreateWithLayoutAlt(CPUState* ctx){message_layout26(ctx,0x88,G_TWINDOWMESSAGE_LAYOUT_ALT_RECT);}
/** 80175C04 PSO3_TWindowMessage_CreateWithLayoutAlt2 (18 instructions). */
void port_TWindowMessage_CreateWithLayoutAlt2(CPUState* ctx){message_layout26(ctx,0x97,G_TWINDOWMESSAGE_LAYOUT_ALT2_RECT);}

/** 802E77D4 PSO3_TWindowHelpKey_Render (19 instructions). */
void port_TWindowHelpKey_Render(CPUState* ctx){
    u32 self=ctx->gpr[3],params=guest_call(ctx,PSO3_TWindow_BuildDrawParams_Thunk,self);
    guest_call(ctx,PSO3_TWindow_DispatchByFlag80000,self,params);guest_call(ctx,PSO3_TWindowHelpKey_DrawIfVisible,self,params);
}

/** 8017404C PSO3_TWindowShortCut_Update (19 instructions). */
void port_TWindowShortCut_Update(CPUState* ctx){
    u32 self=ctx->gpr[3];guest_call(ctx,PSO3_Object_ProcessQ,g_u32(ctx,self+SHORTCUT_OBJECT));
    guest_call(ctx,PSO3_TWindow_Thunk150ebc,self);guest_call(ctx,PSO3_Window_AnimateRectStep,self);guest_call(ctx,PSO3_WinParts_DrawAll,self,self+WINDOW_PARTS);
}

/** 8008C7F0 PSO3_WindowObj_SetPosition (19 instructions). */
void port_WindowObj_SetPosition(CPUState* ctx){
    u32 self=ctx->gpr[3],position=ctx->gpr[4];
    float x=(float)(g_f32(ctx,position)-g_f32(ctx,GUEST_R2-CP_POS_X_BIAS)),offset_y=g_f32(ctx,GUEST_R2-CP_POS_Y_BIAS);
    float26(ctx,g_u32(ctx,self+WINDOWOBJ_TARGET)+WINDOWOBJ_TARGET_X,x);
    float y=g_f32(ctx,position+4);float26(ctx,g_u32(ctx,self+WINDOWOBJ_TARGET)+WINDOWOBJ_TARGET_Y,(float)(y-offset_y));
    guest_call(ctx,PSO3_TWindow_SyncRectFromTarget_8014E8F0,g_u32(ctx,self+WINDOWOBJ_TARGET));
}

/** 80175194 PSO3_TWindowSubComCardList_SetLayoutForRoom (19 instructions). */
void port_TWindowSubComCardList_SetLayoutForRoom(CPUState* ctx){
    u32 owner=ctx->gpr[3],rooms=guest_call(ctx,PSO3_Lobby_GetRoomSlot,0),params=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0x9A);
    guest_call(ctx,PSO3_TWindowComCard_Create2,params,owner,rooms);
}
/** 80175218 PSO3_TWindowSubComCardList_CreateMenuAtRoom (19 instructions). */
void port_TWindowSubComCardList_CreateMenuAtRoom(CPUState* ctx){
    u32 rooms=guest_call(ctx,PSO3_Lobby_GetRoomSlot,0),params=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0x99);
    guest_call(ctx,PSO3_TWindowSubComCardList_CreateMenu,params,rooms,0x1C,1);
}

/** 8027E8AC PSO3_TCDeckEdit_SubMenu_SelectKind_StateFinish (19 instructions). */
void port_TCDeckEdit_SubMenu_SelectKind_StateFinish(CPUState* ctx){
    u32 self=ctx->gpr[3];if(guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectKind_GetResultFlag40,self)){
        guest_call(ctx,PSO3_BattleResult_Record,g_u32(ctx,self+DECKEDIT_OPPONENT));guest_call(ctx,PSO3_OpponentRecords_Rebuild,g_u32(ctx,self+DECKEDIT_OPPONENT));
    }
    g_w32(ctx,self+DECKEDIT_STATE,9);
}

static void render_parts26(CPUState* ctx,u32 builder,u32 draw){
    u32 self=ctx->gpr[3],params=guest_call(ctx,builder,self);
    guest_call(ctx,draw,self,params);guest_call(ctx,PSO3_WinParts_UpdateAll,self,self+WINDOW_PARTS,params);
}
/** 80174D68 PSO3_TWindowStatus_Render (20 instructions). */
void port_TWindowStatus_Render(CPUState* ctx){render_parts26(ctx,PSO3_TWindow_BuildDrawParams_Thunk,PSO3_TWindowStatus_DrawGaugeDefault);}
/** 80173258 PSO3_TWindowRoom_Render (20 instructions). */
void port_TWindowRoom_Render(CPUState* ctx){render_parts26(ctx,PSO3_TWindow_BuildDrawParams_Thunk,PSO3_TWindowRoom_DrawHeaderBar);}
/** 801702D8 PSO3_TWindowMessage_Render (20 instructions). */
void port_TWindowMessage_Render(CPUState* ctx){render_parts26(ctx,PSO3_TWindow_BuildDrawParamsScrolled,PSO3_TWindow_DispatchByFlag80000);}
/** 801AC8DC PSO3_TWindowPartyStatus_Render (20 instructions). */
void port_TWindowPartyStatus_Render(CPUState* ctx){render_parts26(ctx,PSO3_TWindow_BuildDrawParams_Thunk,PSO3_TWindowPartyStatus_DrawGauge);}
/** 80154574 PSO3_TWindowComCard_Render (20 instructions). */
void port_TWindowComCard_Render(CPUState* ctx){render_parts26(ctx,PSO3_TWindow_BuildDrawParams_Thunk,PSO3_TWindow_DispatchByFlag80000);}

/** 802F0574 PSO3_TCCAeObjCard_ApplyCardTexture (44 instructions). */
void port_TCCAeObjCard_ApplyCardTexture(CPUState* ctx){
    u32 self=ctx->gpr[3],layer=guest_call(ctx,PSO3_TCCAeObjCardBase_Get_2C,self);
    if(layer){
        if(g_u8(ctx,self+AEOBJCARD_FLAGS)&1)guest_call(ctx,PSO3_LayoutElem_SetTextByIndex_8024EFF0,layer+AELAYER_EMBEDDED,6,2);
        else guest_call(ctx,PSO3_LayoutElem_Clear_8024EEE4,layer+AELAYER_EMBEDDED,6);
        u32 flags=g_u8(ctx,self+AEOBJCARD_FLAGS);
        if(flags&0x12)guest_call(ctx,PSO3_LayoutElem_SetKind2_8024EFA4,layer+AELAYER_EMBEDDED,0xD,0xF);
        else if(flags&8)guest_call(ctx,PSO3_LayoutElem_SetKind2_8024EFA4,layer+AELAYER_EMBEDDED,0xD,0x15);
        else guest_call(ctx,PSO3_LayoutElem_Clear_8024EEE4,layer+AELAYER_EMBEDDED,0xD);
    }
    guest_call(ctx,PSO3_TCCAeObjCardBase_ApplyCardTexture,self);
}
