/* Batch29: online lobby/trade profiles, symbol-chat and keyboard/window lifecycle. */
#include "port.h"
/* Field offsets of the game objects handled in this file. */
enum {
    OBJ_VTABLE = 0x18,            /* every TObject/TWindow: vtable pointer */
    TRADESEQ_KIND = 0x24,         /* kind argument of the constructor */
    TRADESEQ_MESSAGE = 0x2C,      /* message window, closed when the delete-card control opens */
    TRADESEQ_MODE = 0x34,         /* mode argument of the constructor */
    TRADESEQ_MENU = 0x44,         /* menu window (current entry = chosen player) */
    TRADESEQ_DELETE_CARD_CTRL = 0x4C, /* TWindowDeleteCardCtrl, created on demand */
    MSGPAGE_PENDING_TEXT = 0x98,  /* TWindowMessagePage: rest of the text still to add */
    MSGPAGE_LINE_FLAGS = 0x94,    /* TWindowMessagePage: flags passed to AddLine */
    MSGLOG_SCROLL_DELTA = 0x98,   /* TWindowMessageLog: pending scroll amount (f32) */
    MSGLOG_SCROLL_A = 0x88,       /* TWindowMessageLog: scroll position (f32) */
    MSGLOG_SCROLL_B = 0x70,       /* TWindowMessageLog: second scroll position (f32) */
    MSGQUEST_FIELD_94 = 0x94,     /* TWindowMessageQuest: cleared in the constructor */
    TRADESEQ_STATE = 0x20,        /* TCShopTradeSequence: sequence state */
    TRADESEQ_REQUEST_SENT = 0x38, /* TCShopTradeSequence: set once the trade request was sent */
    TRADESEQ_SAVE_FLAG = 0x3C,    /* TCShopTradeSequence: nonzero when the save must be written */
    TRADESEQ_SECOND_WINDOW = 0x48, /* TCShopTradeSequence: second player window */
    TRADESEQ_TALK = 0x50,         /* TCShopTradeSequence: NPC talk object */
    TRADESEQ_CHILD = 0x54,        /* TCShopTradeSequence: child object deleted at teardown */
    TRADESEQ_CARD_VIEW = 0x58     /* TCShopTradeSequence: card view window, 0 when none */
};
static void write_f32(CPUState* ctx,u32 a,double v){union{float f;u32 u;}x={(float)v};g_w32(ctx,a,x.u);}

/* TWindowSubShortMail fields (named in readability round 3). */
enum {
    MAIL_PARENT = 0x34,   /* -> owner object given to the ctor, notified on close */
    MAIL_SEND_ARG = 0x20,   /* u32 mode argument given to the ctor */
    MAIL_CARDLIST_ENTRY = 0x28,   /* s32 selected card-list entry, -1 = none */
    MAIL_PEER_CARD = 0x2C,   /* u32 guild card of the mail recipient */
    MAIL_RECORD_KEY = 0x30,   /* s32 key of the selected mail record, -1 = none */
    MAIL_STATE = 0x1C,   /* u8 update state machine state */
};

/** 8017C3BC PSO3_TWindowSubShortMail_Ctor (38 instructions). */
void port_TWindowSubShortMail_Ctor(CPUState* ctx){
    u32 self=ctx->gpr[3],owner=ctx->gpr[4],mode=ctx->gpr[5];guest_call(ctx,PSO3_TObject_Ctor_80134A60,self,owner);
    g_w32(ctx,self+OBJ_VTABLE,VTABLE_TWindowSubShortMail);g_w32(ctx,self,g_u32(ctx,G_TWINDOWSUBSHORTMAIL_CLASS_NAME_PTR));g_w32(ctx,self+MAIL_PARENT,owner);g_w32(ctx,self+MAIL_SEND_ARG,mode);
    static const u32 zero[]={0x40,0x54,0x58,0x38,0x3C,0x44,0x48,0x4C,0x5C,0x50};
    for(u32 i=0;i<sizeof(zero)/sizeof(zero[0]);++i)g_w32(ctx,self+zero[i],0);
    g_w32(ctx,self+0x24,0xFFFFFFFF);g_w32(ctx,self+MAIL_CARDLIST_ENTRY,0xFFFFFFFF);g_w32(ctx,self+MAIL_PEER_CARD,0);g_w32(ctx,self+MAIL_RECORD_KEY,0);g_w8(ctx,self+MAIL_STATE,0);ctx->gpr[3]=self;
}

/* TWindowSubSymbolChatFaceType fields (named in readability round 3). */
enum {
    FACETYPE_FLAGS = 0x64,   /* u8 flags, bit0 set by OnConfirm */
    FACETYPE_COLUMN = 0x65,   /* u8 face selector column cursor */
    FACETYPE_ROW = 0x66,   /* u8 face selector row cursor */
    FACETYPE_WIDGET = 0x6C,   /* -> WinScroll widget created in the ctor */
};

/* TWindow fields (named in readability round 3). */
enum {
    WINDOW_PLAYER_SLOT = 0x20,   /* s16 player seat the window belongs to */
};

/** 8017FC18 PSO3_TWindowSubSymbolChatFaceType_Ctor (40 instructions). */
void port_TWindowSubSymbolChatFaceType_Ctor(CPUState* ctx){
    u32 self=ctx->gpr[3],layout=ctx->gpr[4],value=ctx->gpr[5];guest_call(ctx,PSO3_TWindowEntryBase_Ctor,self,G_SYMBOLCHATFACETYPE_POS,4,layout);
    g_w32(ctx,self+OBJ_VTABLE,VTABLE_TWindowSubSymbolChatFaceType);g_w32(ctx,self,g_u32(ctx,G_TWINDOWSUBSYMBOLCHATFACETYPE_CLASS_NAME_PTR));g_w8(ctx,self+FACETYPE_FLAGS,0);g_w8(ctx,self+FACETYPE_COLUMN,0);g_w8(ctx,self+FACETYPE_ROW,0);g_w32(ctx,self+0x68,value);
    u32 widget=guest_call(ctx,PSO3_SysAlloc_8002C654,0x24);if(widget){u32 text=guest_call(ctx,PSO3_Text_GetGroup2,0x62);widget=guest_call(ctx,PSO3_WinScroll_Ctor,widget,text,(u32)g_s16(ctx,self+WINDOW_PLAYER_SLOT));}
    g_w32(ctx,self+FACETYPE_WIDGET,widget);ctx->gpr[3]=self;
}

/** 80298EC8 PSO3_TCShopTradeSequence_St15_OpenDeleteCard (42 instructions). */
void port_TCShopTradeSequence_St15_OpenDeleteCard(CPUState* ctx){
    u32 self=ctx->gpr[3],menu=g_u32(ctx,self+TRADESEQ_MENU),player=menu?guest_call(ctx,PSO3_Window_GetCurrentEntry,menu):g_u32(ctx,G_GAME_HUD_SEAT);
    if(!g_u32(ctx,self+TRADESEQ_DELETE_CARD_CTRL)){u32 object=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x44);if(object)object=guest_call(ctx,PSO3_TWindowDeleteCardCtrl_Ctor,object,self,player);g_w32(ctx,self+TRADESEQ_DELETE_CARD_CTRL,object);}
    u32 message=g_u32(ctx,self+TRADESEQ_MESSAGE);if(message)guest_call(ctx,PSO3_Window_BeginClose,message);
    menu=g_u32(ctx,self+TRADESEQ_MENU);if(menu){guest_call(ctx,PSO3_Window_Close,menu);g_w32(ctx,self+TRADESEQ_MENU,0);}
    guest_call(ctx,PSO3_TShopWindowBase_Set_20,self,0x16);
}

/* TWindowSubSymbolChatHelp fields (named in readability round 3). */
enum {
    SYMCHATHELP_FLAG = 0x64,   /* u8 flags, bit 2 enables the toggle buttons */
};

/** 80180394 PSO3_TWindowSubSymbolChatHelp_HandleToggleButtons (44 instructions). */
void port_TWindowSubSymbolChatHelp_HandleToggleButtons(CPUState* ctx){
    u32 self=ctx->gpr[3];if(!(g_u8(ctx,self+SYMCHATHELP_FLAG)&4))return;
    if(guest_call(ctx,PSO3_Pad_IsPressed,G_PAD_STATE,0x10000)){u32 p=g_u32(ctx,self+0x70);ctx->gpr[3]=p;g_w32(ctx,p,g_u32(ctx,p)?0:1);}
    if(guest_call(ctx,PSO3_Pad_IsPressed,G_PAD_STATE,0x20000)){u32 p=g_u32(ctx,self+0x74);ctx->gpr[3]=p;g_w32(ctx,p,g_u32(ctx,p)?0:1);}
}

/* Lobby fields (named in readability round 3). */
enum {
    LOBBY_MESSAGE_ARG = 0x28,   /* s32 trade-confirm index shown in the message window (-1 = none) */
    LOBBY_WIN_MESSAGE = 0x6C,   /* -> the message window that receives the added line */
};

/** 80175380 PSO3_Window_AddTradeConfirmLine (44 instructions). */
void port_Window_AddTradeConfirmLine(CPUState* ctx){
    u32 self=ctx->gpr[3],index=ctx->gpr[4];if(g_u32(ctx,self+LOBBY_MESSAGE_ARG)==index)return;g_w32(ctx,self+LOBBY_MESSAGE_ARG,index);
    u32 base=guest_call(ctx,PSO3_TradeConfirm_Get),record=base+index*0xD4+4;guest_call(ctx,PSO3_NetConfig_BuildProfileString,record);
    u32 profile=guest_call(ctx,PSO3_Global_GetAddr38c160);guest_call(ctx,PSO3_StrBuf_Reset,profile);guest_call(ctx,PSO3_StrBuf_Append,record+0x14);
    u32 text=guest_call(ctx,PSO3_Object_GetAt19,profile);guest_call(ctx,PSO3_StrBuf_Append,text);guest_call(ctx,PSO3_StrBuf_Append,GUEST_R2-0x5A38);
    text=guest_call(ctx,PSO3_Object_GetAt2a,profile);guest_call(ctx,PSO3_StrBuf_Append,text);guest_call(ctx,PSO3_StrBuf_Append,GUEST_R2-0x5A38);
    text=guest_call(ctx,PSO3_Object_GetAt3b,profile);guest_call(ctx,PSO3_StrBuf_Append,text);text=guest_call(ctx,PSO3_StrBuf_GetBase);guest_call(ctx,PSO3_TWindow_AddLine,g_u32(ctx,self+LOBBY_WIN_MESSAGE),text,0x82);
}

/** 80298D64 PSO3_TCShopTradeSequence_St08_HandleOnlineResult (46 instructions). */
void port_TCShopTradeSequence_St08_HandleOnlineResult(CPUState* ctx){
    u32 self=ctx->gpr[3],state=guest_call(ctx,PSO3_Global_Get24OrNull);if(state>9)return;
    /* Original table8047F3E0: 0 idle; 1/3 wait; 2/4/5 errors; 6..9 ready. */
    if(state==1||state==3)guest_call(ctx,PSO3_TCShopTradeSequence_WaitThenTeardown,self);
    else if(state==2||state==4||state==5){u32 text=guest_call(ctx,PSO3_TCShopTradeSequence_GetText,self,state==2?6:state==4?3:5);guest_call(ctx,PSO3_CardTrade_SessionTeardown,self,text);}
    else if(state>=6)guest_call(ctx,PSO3_TShopWindowBase_Set_20,self,9);
    else ctx->gpr[3]=G_SWITCHDATA_D_F3E0; /* Table base remains in r3 in the idle arm. */
}

/* TWindowSubSymbolChatParts fields (named in readability round 3). */
enum {
    PARTS_VIEW_MODE = 0x75,   /* s8 view: 0 glyph grid, 1 sprite grid, 2 current face */
    PARTS_SCROLL_SIZE = 0x90,   /* -> scroll record drawn as scrollbar */
    SYMCHAT_PARTS_RANGE = 0x6C,   /* f32 pair (x, y) scroll range handed to the scrollbar */
    PARTS_SCROLL = 0x8C,   /* owned scroll-bar helper (WinScroll) */
};

/** 801814FC PSO3_TWindowSubSymbolChatParts_Render (48 instructions). */
void port_TWindowSubSymbolChatParts_Render(CPUState* ctx){
    u32 self=ctx->gpr[3],params=guest_call(ctx,PSO3_TWindow_BuildDrawParamsScrolled,self);guest_call(ctx,PSO3_TWindow_DispatchByFlag80000,self,params);s32 mode=g_s8(ctx,self+PARTS_VIEW_MODE);
    if(mode==0)guest_call(ctx,PSO3_TWindowSubSymbolChatParts_DrawPartsGridGlyphs,self,params);else if(mode==1)guest_call(ctx,PSO3_TWindowSubSymbolChatParts_DrawPartsGridSprites,self,params);else if(mode==2)guest_call(ctx,PSO3_TWindowSubSymbolChatParts_DrawCurrentFace,self,params);
    guest_call(ctx,PSO3_TWindowMenu_DrawScrollbarIfNeeded,g_u32(ctx,self+PARTS_SCROLL_SIZE),params,self+SYMCHAT_PARTS_RANGE);guest_call(ctx,PSO3_TWindowSubSymbolChatParts_DrawCursorFrame,self,params);guest_call(ctx,PSO3_Thunk_80182978,g_u32(ctx,self+PARTS_SCROLL),params);
}

/* TWindowSubSymbolChat fields (named in readability round 3). */
enum {
    SYMCHAT_SYMBOL = 0x28,   /* ptr: symbol being edited */
};

/** 8017D830 PSO3_TWindowSubSymbolChat_CreateSoundSelectWindow (50 instructions). */
void port_TWindowSubSymbolChat_CreateSoundSelectWindow(CPUState* ctx){
    u32 self=ctx->gpr[3],layout=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0x81),window=guest_call(ctx,PSO3_Heap_AllocThunk22,layout,G_SYMBOLCHAT_SOUNDSELECT_POS);
    u32 text=guest_call(ctx,PSO3_Text_GetGroup2,0xCF);guest_call(ctx,PSO3_TWindow_CreateHelper84,window,text);
    text=guest_call(ctx,PSO3_Text_GetGroup2,0xE2);guest_call(ctx,PSO3_Window_Create16d8b0_Flag1,window,text,1);
    text=guest_call(ctx,PSO3_Text_GetGroup2,0xE3);guest_call(ctx,PSO3_Window_Create16d8b0_Flag1,window,text,0);
    u32 enabled=guest_call(ctx,PSO3_Object_Get1cBit8,g_u32(ctx,self+SYMCHAT_SYMBOL));guest_call(ctx,PSO3_TWindow_SetSelection,window,enabled?0:1);
    guest_call(ctx,PSO3_Object_Set74Bit4B,window);guest_call(ctx,PSO3_TWindow_SetFlag30Bit19,window);ctx->gpr[3]=window;
}

/* LobbyEntry fields (named in readability round 3). */
enum {
    LOBBYENTRY_ID = 0xC,   /* u32 id copied to the profile record's first word */
    LOBBYENTRY_WORDS = 0x10,   /* words block copied into NETPROFILE_WORDS */
    LOBBYENTRY_NETCONFIG = 0x60,   /* embedded NetConfig copied into NETPROFILE_NETCONFIG */
    LOBBYENTRY_SPLIT_TEXT = 0x1C,   /* comma-separated text split into four 16-char fields */
};

/* NetProfile fields (named in readability round 3). */
enum {
    NETPROFILE_WORDS = 0x4C,   /* words block copied by Struct_CopyWords */
    NETPROFILE_NETCONFIG = 0x58,   /* embedded 0x60-byte NetConfig (NetConfig_Copy target) */
    NETPROFILE_NAME_END = 0x18,   /* u8 NUL terminator after the 0x10-char name at +8 */
    NETPROFILE_SPLIT_1 = 0x19,   /* first 16-char comma-split text field */
    NETPROFILE_SPLIT_2 = 0x2A,   /* second 16-char comma-split text field */
    NETPROFILE_SPLIT_4 = 0x3B,   /* last 16-char comma-split text field */
};

/** 8014D770 PSO3_NetConfig_CopySplit (52 instructions). */
void port_NetConfig_CopySplit(CPUState* ctx){
    u32 dest=ctx->gpr[3],source=ctx->gpr[4];g_w32(ctx,dest,g_u32(ctx,source+LOBBYENTRY_ID));u32 serial=g_u32(ctx,G_NETCONFIG_COPY_SERIAL);g_w32(ctx,G_NETCONFIG_COPY_SERIAL,serial+1);g_w32(ctx,dest+4,serial);
    guest_call(ctx,PSO3_Struct_CopyWords,dest+NETPROFILE_WORDS,source+LOBBYENTRY_WORDS);guest_call(ctx,PSO3_NetConfig_Copy,dest+NETPROFILE_NETCONFIG,source+LOBBYENTRY_NETCONFIG);
    u32 guild=guest_call(ctx,PSO3_Object_Get0WordE,dest),slot=guest_call(ctx,PSO3_LobbySlot_FindByGuildCard,guild),name;
    if(slot)name=guest_call(ctx,PSO3_Object_GetAt8E,slot);else name=guest_call(ctx,PSO3_Object_GetAt9c,dest);
    guest_call(ctx,SDK_strncpy,dest+8,name,0x10);g_w8(ctx,dest+NETPROFILE_NAME_END,0);guest_call(ctx,PSO3_StrBuf_ResetAndAppend,source+LOBBYENTRY_SPLIT_TEXT);
    guest_call(ctx,PSO3_Str_SplitComma16,ctx->gpr[3],dest+NETPROFILE_SPLIT_1);guest_call(ctx,PSO3_Str_SplitComma16,ctx->gpr[3],dest+NETPROFILE_SPLIT_2);
    guest_call(ctx,PSO3_Str_SplitComma16,ctx->gpr[3],dest+NETPROFILE_SPLIT_2);guest_call(ctx,PSO3_Str_SplitComma16,ctx->gpr[3],dest+NETPROFILE_SPLIT_4);
}

static void update_participant29(CPUState* ctx,u32 stride){
    u32 source=ctx->gpr[3],record=ctx->gpr[4];s32 count=(s32)ctx->gpr[5];u32 guild=guest_call(ctx,PSO3_RoomSlot_GetGuildCard,source);
    for(s32 i=0;i<count;++i,record+=stride){
        if(!guest_call(ctx,PSO3_LobbySlot_IsValid,record)){ctx->gpr[3]=0;return;}
        if(guest_call(ctx,PSO3_RoomSlot_GetGuildCard,record)!=guild)continue;
        if(guest_call(ctx,PSO3_LobbyRoom_IsOpen,source))guest_call(ctx,PSO3_LobbySlot_FillFromEntry,record,source);
        else if(!guest_call(ctx,PSO3_LobbyRoom_IsOpen,record)){
            s32 type=stride==0x90?g_s8(ctx,source+0x8F):(s8)guest_call(ctx,PSO3_LobbyRoom_GetParticipantCount,source);
            if(type<12)guest_call(ctx,PSO3_LobbySlot_FillFromEntry,record,source);else guest_call(ctx,PSO3_LobbyRoom_GetParticipantCount,record);
        }
        ctx->gpr[3]=1;return;
    }
    ctx->gpr[3]=0;
}
/** 80029534 PSO3_LobbyRoom_FindAndUpdateParticipant (55 instructions). */
void port_LobbyRoom_FindAndUpdateParticipant(CPUState* ctx){update_participant29(ctx,0x90);}
/** 80028FA0 PSO3_LobbyRoom_UpdateParticipant (56 instructions). */
void port_LobbyRoom_UpdateParticipant(CPUState* ctx){update_participant29(ctx,0x100);}

/** 80299754 PSO3_TCShopTradeSequence_Ctor (54 instructions). */
void port_TCShopTradeSequence_Ctor(CPUState* ctx){
    u32 self=ctx->gpr[3],owner=ctx->gpr[4],kind=ctx->gpr[5],mode=ctx->gpr[6];guest_call(ctx,PSO3_TShopSequence_Ctor,self,owner,kind,mode);
    g_w32(ctx,self+OBJ_VTABLE,VTABLE_TCShopTradeSequence);g_w32(ctx,self,g_u32(ctx,G_TCSHOPTRADESEQUENCE_CLASS_PTR));g_w32(ctx,self+TRADESEQ_STATE,0);g_w32(ctx,self+TRADESEQ_KIND,kind);
    static const u32 zero[]={TRADESEQ_MESSAGE,0x40,TRADESEQ_MENU,TRADESEQ_SECOND_WINDOW,TRADESEQ_DELETE_CARD_CTRL,TRADESEQ_CARD_VIEW,TRADESEQ_CHILD,TRADESEQ_TALK};for(u32 i=0;i<sizeof(zero)/sizeof(zero[0]);++i)g_w32(ctx,self+zero[i],0);
    g_w32(ctx,self+TRADESEQ_MODE,mode);g_w32(ctx,self+TRADESEQ_REQUEST_SENT,0);g_w32(ctx,self+TRADESEQ_SAVE_FLAG,0);u32 area=guest_call(ctx,PSO3_TShopSequence_GetNpcAreaId,self);g_w32(ctx,G_SHOP_TRADE_MODE_BY_AREA+area*4,mode);ctx->gpr[3]=self;
}

/* TaskList fields (named in readability round 3). */
enum {
    TASK_NEXT = 0x38,   /* u32: next task in the task list */
};

/** 8004D860 PSO3_TaskList_PopFront (19 instructions). */
void port_TaskList_PopFront(CPUState* ctx){
    u32 first=g_u32(ctx,G_SCRB_FS_TASK);ctx->gpr[3]=first;
    if(first){u32 next=g_u32(ctx,first+TASK_NEXT);guest_call(ctx,PSO3_Heap_FreeToViaThunk4Alt,first,1);g_w32(ctx,G_SCRB_FS_TASK,next);}else g_w32(ctx,G_SCRB_FS_TASK,0);
}

/** 80171580 PSO3_TWindowMessageQuest_Ctor (21 instructions). */
void port_TWindowMessageQuest_Ctor(CPUState* ctx){
    u32 self=ctx->gpr[3],layout=ctx->gpr[4];guest_call(ctx,PSO3_TWindowMessage_Ctor,self,layout,1,g_u32(ctx,G_GAME_HUD_SEAT));
    g_w32(ctx,self+OBJ_VTABLE,VTABLE_TWindowMessageQuest);g_w32(ctx,self,g_u32(ctx,G_TWINDOWMESSAGEQUEST_CLASS_NAME_PTR));g_w32(ctx,self+MSGQUEST_FIELD_94,0);ctx->gpr[3]=self;
}

/* TCardPsoText2 fields (named in readability round 3). */
enum {
    TCPT_ENTRIES = 0x24,   /* head of the entry list */
};

/** 802C8D38 PSO3_List_FindByKeyAndProcess (22 instructions). */
void port_List_FindByKeyAndProcess(CPUState* ctx){
    u32 node=g_u32(ctx,ctx->gpr[3]+TCPT_ENTRIES),key=ctx->gpr[4],index=ctx->gpr[5];
    while(node){if(g_u32(ctx,node)==key&&g_u32(ctx,node+4)){guest_call(ctx,PSO3_Object_GetAt10,node,index);return;}node=g_u32(ctx,node+8);}
    ctx->gpr[3]=0;
}

/* TWindowKeyBoardHard fields (named in readability round 3). */
enum {
    KBHARD_LABEL_TIMER = 0x6C,   /* s32 frames the IME mode label stays visible (0x3C on typing) */
};

/** 80167244 PSO3_TWindowKeyBoardHard_Render (22 instructions). */
void port_TWindowKeyBoardHard_Render(CPUState* ctx){
    u32 self=ctx->gpr[3];if(g_s32(ctx,self+KBHARD_LABEL_TIMER)<=0)return;
    if(guest_call(ctx,PSO3_TWindowKeyBoardHard_IsCommitRequested,self))return;u32 params=guest_call(ctx,PSO3_TWindow_BuildDrawParams_Thunk,self);guest_call(ctx,PSO3_TWindowKeyBoardHard_DrawImeModeLabel,self,params);
}

/** 8017086C PSO3_TWindowMessageLog_ApplyPendingScroll (22 instructions). */
void port_TWindowMessageLog_ApplyPendingScroll(CPUState* ctx){
    u32 self=ctx->gpr[3];double zero=g_f32(ctx,GUEST_R2-0x5BB8),delta=g_f32(ctx,self+MSGLOG_SCROLL_DELTA);if(zero==delta)return;
    write_f32(ctx,self+MSGLOG_SCROLL_A,(double)(float)((double)g_f32(ctx,self+MSGLOG_SCROLL_A)+delta));
    write_f32(ctx,self+MSGLOG_SCROLL_B,(double)(float)((double)g_f32(ctx,self+MSGLOG_SCROLL_B)+(double)g_f32(ctx,self+MSGLOG_SCROLL_DELTA)));
    write_f32(ctx,self+MSGLOG_SCROLL_DELTA,(double)(float)((double)g_f32(ctx,self+MSGLOG_SCROLL_DELTA)*zero));guest_call(ctx,PSO3_TWindowMessageLog_ClampScroll,self);
}

/** 80169634 PSO3_TWindowKeyBoardSoft_Render (22 instructions). */
void port_TWindowKeyBoardSoft_Render(CPUState* ctx){
    u32 self=ctx->gpr[3],params=guest_call(ctx,PSO3_TWindow_BuildDrawParams_Thunk,self);guest_call(ctx,PSO3_TWindowKeyBoardSoft_DrawKeySprites,self,params);
    guest_call(ctx,PSO3_TWindowKeyBoardSoft_DrawFrameLines,self,params);guest_call(ctx,PSO3_TWindowKeyBoardSoft_DrawKeyGlyphs,self,params);
}

/** 80171088 PSO3_TWindowMessagePage_AddNextLine (22 instructions). */
void port_TWindowMessagePage_AddNextLine(CPUState* ctx){
    u32 self=ctx->gpr[3];if(!g_u32(ctx,self+MSGPAGE_PENDING_TEXT))return;guest_call(ctx,PSO3_StrBuf_Reset,self);
    u32 next=guest_call(ctx,PSO3_Font_ParseEscapeCodesThunk,g_u32(ctx,self+MSGPAGE_PENDING_TEXT));g_w32(ctx,self+MSGPAGE_PENDING_TEXT,next);
    u32 text=guest_call(ctx,PSO3_StrBuf_GetBase);guest_call(ctx,PSO3_TWindow_AddLine,self,text,g_u32(ctx,self+MSGPAGE_LINE_FLAGS));
}

static void dtor29(CPUState* ctx,u32 vtable,u32 base){
    u32 self=ctx->gpr[3],destroy=ctx->gpr[4];if(self){g_w32(ctx,self+OBJ_VTABLE,vtable);guest_call(ctx,base,self,0);if((s16)destroy>0)guest_call(ctx,PSO3_Heap_Free,self);}ctx->gpr[3]=self;
}
/** 80199070 PSO3_TWindowEffectLight_Dtor (22 instructions). */
void port_TWindowEffectLight_Dtor(CPUState* ctx){dtor29(ctx,VTABLE_TWindowEffectLight,PSO3_TObject_Dtor);}
/** 80154604 PSO3_TWindowComCard_Dtor (22 instructions). */
void port_TWindowComCard_Dtor(CPUState* ctx){dtor29(ctx,VTABLE_TWindowComCard,PSO3_TWindowEntryBase_Dtor);}
/** 80169748 PSO3_TWindowKeyBoardSoft_Dtor (22 instructions). */
void port_TWindowKeyBoardSoft_Dtor(CPUState* ctx){dtor29(ctx,VTABLE_TWindowKeyBoardSoft,PSO3_TWindowEntryBase_Dtor);}
/** 80167380 PSO3_TWindowKeyBoardHard_Dtor (22 instructions). */
void port_TWindowKeyBoardHard_Dtor(CPUState* ctx){dtor29(ctx,VTABLE_TWindowKeyBoardHard,PSO3_TWindowEntryBase_Dtor);}
/** 801C2888 PSO3_TWindowDD_WS_String_Dtor (22 instructions). */
void port_TWindowDD_WS_String_Dtor(CPUState* ctx){dtor29(ctx,VTABLE_TWindowDD_WS_String,PSO3_TWindowEntryBase_Dtor);}
/** 802E7840 PSO3_TWindowHelpKey_Dtor (22 instructions). */
void port_TWindowHelpKey_Dtor(CPUState* ctx){dtor29(ctx,VTABLE_TWindowHelpKey,PSO3_TWindowEntryBase_Dtor);}
/** 8012F2B4 PSO3_TShopWindowBase_Dtor (22 instructions). */
void port_TShopWindowBase_Dtor(CPUState* ctx){dtor29(ctx,VTABLE_TShopWindowBase,PSO3_TObject_Dtor);}
/** 80153A50 PSO3_TVerticalMenuWindowB_Dtor (22 instructions). */
void port_TVerticalMenuWindowB_Dtor(CPUState* ctx){dtor29(ctx,G_TVERTICALMENUWINDOWB_VTABLE,PSO3_TVerticalMenuWindow_Dtor);}
/** 801712DC PSO3_TWindowMessagePage_Dtor (22 instructions). */
void port_TWindowMessagePage_Dtor(CPUState* ctx){dtor29(ctx,VTABLE_TWindowMessagePage,PSO3_TWindowMessage_Dtor);}

/** 80199138 PSO3_TWindowEffectLight_Create (22 instructions). */
void port_TWindowEffectLight_Create(CPUState* ctx){
    u32 owner=ctx->gpr[3],first=ctx->gpr[4],second=ctx->gpr[5],object=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x2C);
    if(object)guest_call(ctx,PSO3_TWindowEffectLight_Ctor,object,owner,first,second);
}

/* Lobby fields (named in readability round 3). */
enum {
    LOBBY_TRADE_DATA = 0x58,   /* -> trade data table (count byte at +1, 0x20-byte records from +4) */
};

/** 80175118 PSO3_List_FindByPair (22 instructions). */
void port_List_FindByPair(CPUState* ctx){
    u32 list=g_u32(ctx,ctx->gpr[3]+LOBBY_TRADE_DATA),pair=ctx->gpr[4]+ctx->gpr[5]*8,count=g_u8(ctx,list+1);
    for(u32 i=0;i<count;++i){u32 row=list+4+i*0x20;if(g_u16(ctx,row)==g_u32(ctx,pair)&&g_u16(ctx,row+2)==g_u32(ctx,pair+4)){ctx->gpr[3]=row+4;return;}}
    ctx->gpr[3]=0;
}
