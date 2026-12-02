/* Batch28: trade/session flow, mail, symbol-chat geometry and menu factories. */
#include "port.h"
/* Field offsets of the window objects handled here (self = r3). */
enum {
    SYMCHAT_PARTS_MODE = 0x6D,      /* s8: 1 or 3 = a cursor frame is drawn */
    SYMCHAT_PARTS_COLUMN = 0x76,    /* s8: cursor column in the symbol grid */
    SYMCHAT_PARTS_ROW = 0x77,       /* s8: cursor row in the symbol grid */
    SYMCHAT_PARTS_ENTRY = 0x78,     /* u32: index of the selected entry */
    SYMCHAT_PARTS_RANGE = 0x6C,     /* f32 pair (x, y) handed to Float_ClampGap */
    SYMCHAT_PARTS_SCROLL_Y = 0x70,  /* f32: vertical scroll, the second float of the range */
    SYMCHAT_PARTS_HEIGHT = 0x50,    /* f32: window height */
    SYMCHAT_PARTS_CLAMP_HELPER = 0x90, /* u32: object whose Float_ClampGap runs */
    SYMCHAT_SYMBOL = 0x28,          /* TWindowSubSymbolChat: symbol being edited */
    SYMCHAT_ENTRY_X = 0xC,          /* f32 in a window entry: x position */
    SYMCHAT_ENTRY_Y = 0x10,         /* f32 in a window entry: y position */
    TRADESEQ_TIMER = 0x30,          /* u32: frame counter of the current delay state */
    TRADESEQ_STATE = 0x20,          /* u32: sequence state (TShopWindowBase_Set_20) */
    TRADESEQ_WINDOW = 0x2C,         /* u32: the message window */
    TRADESEQ_REQUEST_SENT = 0x38,     /* u32: nonzero while a trade is open on the network */
    TRADESEQ_MENU = 0x44,           /* u32: the player-select menu */
    TRADESEQ_CARD_SELECT = 0x4C,    /* u32: nonzero when the card view is not created */
    TRADESEQ_CHILD = 0x54,          /* u32: child object deleted at teardown */
    TRADESEQ_CARD_VIEW = 0x58,      /* u32: the card view window */
    TRADELIST_PARTS = 0x24,         /* window parts, updated every frame */
    TRADELIST_SCROLL = 0x6C,        /* scroll state passed to the scrollbar */
    TRADELIST_CHILD_A = 0x84,       /* u32: child drawn after the tab */
    TRADELIST_SCROLLBAR = 0x88,     /* u32: scrollbar child */
    TRADELIST_TAB_KIND = 0x8C,      /* s16: 4 = no tab is drawn */
    SHORTMAIL_RECIPIENT = 0x2C,     /* u32: recipient id sent with the mail */
    SHORTMAIL_KEY = 0x30,           /* u32: key matched against the record's field 4F */
    SHORTMAIL_INPUT = 0x5C,         /* u32: the typed text input */
    SHOPWIN_VTABLE = 0x18,          /* u32: vtable pointer (also in the other objects here) */
    SHOPWIN_FIELD_1C = 0x1C,        /* u32: cleared by the constructor */
    SHOPWIN_STATE = 0x20,           /* u32: state, cleared by the constructor */
    SHOPWIN_FIELD_24 = 0x24,        /* u32: cleared by the constructor */
    BOARD_WINDOW_FIELD = 0x24,      /* u32: set to -1 when a board message window is made */
    MAINMENU1P_FLAGS = 0x58,        /* u32: bit 0 = the submenu is blocked */
    MAINMENU1P_PLAYER = 0x60,       /* u32: player whose battle context is checked */
    WSWORD_DESCRIPTOR = 0x74,       /* u32: word-list descriptor */
    WSWORD_SCROLL_DIRTY = 0x90,     /* u32: set to 1 after the list is reloaded */
    CAMCTRL_EYE = 0x178,            /* vec3 in the game camera object: live eye */
    CAMCTRL_TARGET = 0x184,         /* vec3 in the game camera object: live target */
    TSRV_FLAGS = 0x1C,              /* TTradeCardServer: bit 0 = event pending */
    TSRV_REQ = 0x2C,               /* u32[4]: request slot per seat (4 = none) */
    TSRV_ANS = 0x34,               /* u32[4]: answer slot per seat (4 = none) */
    CAMLIGHT_VTABLE = 0x18,         /* u32: vtable pointer */
    CAMLIGHT_DIR = 0x1C,            /* vec3: light direction */
    CAMLIGHT_COLOR = 0x28,          /* vec3: light colour */
    CAMLIGHT_MODE = 0x34,           /* u32: camera mode */
};

/* Float constant-pool offsets below r2 (GUEST_R2 - x) used by the symbol-chat windows. */
enum {
    SYMCHAT_CELL_STEP = 0x5894,     /* f32 40.0: pitch of a symbol cell */
    SYMCHAT_MARGIN = 0x5890,        /* f32 16.0: left margin of the scrolled view */
    SYMCHAT_ROW_BASE = 0x588C,      /* f32 9.0: y of row 0 */
    SYMCHAT_SCROLL_BIAS = 0x5888,   /* f32 81.0: scroll offset subtracted from the row position */
    SYMCHAT_SCROLL_MIN = 0x5884,    /* f32 0.0: lower scroll limit */
    SYMCHAT_SCROLL_SLACK = 0x5880,  /* f32 10.0: slack subtracted from the window height / column base */
    SYMCHAT_FRAME_INSET = 0x587C,   /* f32 3.0: cursor frame inset (grid view) */
    SYMCHAT_FRAME_W = 0x5878,       /* f32 38.0: cursor frame width (grid view) */
    SYMCHAT_FRAME_H = 0x5874,       /* f32 0.1: cursor frame height argument (grid view) */
    SYMCHAT_LIST_INSET = 0x5854,    /* f32 3.0: cursor frame inset (list view) */
    SYMCHAT_LIST_FRAME_W = 0x5850,  /* f32 38.0: cursor frame width (list view) */
    SYMCHAT_LIST_FRAME_H = 0x584C,  /* f32 0.1: cursor frame height argument (list view) */
    MESSAGE_PRIORITY = 0x5A34,      /* f32 30900.0: window priority of the quest message */
};

static void set_fpr(CPUState* ctx,u32 r,double v){ctx->fpr[r]=v;ctx->ps1[r]=v;}
static void write_f32(CPUState* ctx,u32 a,double v){union{float f;u32 u;}x={(float)v};g_w32(ctx,a,x.u);}
static double add28(double a,double b){return (double)(float)(a+b);}
static double sub28(double a,double b){return (double)(float)(a-b);}
static double madd28(CPUState* ctx,double a,double m,double b){double r=0;if(!ppc_fma(ctx,a,m,b,true,false,false,&r))r=(double)(float)(a*m+b);return r;}
static void convert_scratch28(CPUState* ctx,u32 a,s32 value){g_w32(ctx,a,0x43300000);g_w32(ctx,a+4,(u32)value^0x80000000u);}
static void finish_keyboard28(CPUState* ctx,u32 keyboard){
    u32 layout=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0xC7);guest_call(ctx,PSO3_WindowObj_SetPosition,keyboard,layout);
    guest_call(ctx,PSO3_Object_ProcessSub20E,keyboard);guest_call(ctx,PSO3_Object_UpdateIfField28,keyboard);guest_call(ctx,PSO3_TWindow_SetFlag30Bit19_Thunk,keyboard);ctx->gpr[3]=keyboard;
}

/** 8017B448 PSO3_TWindowSubShortMail_CreateKeyboard (34 instructions). */
void port_TWindowSubShortMail_CreateKeyboard(CPUState* ctx){
    u32 keyboard=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x2C);
    if(keyboard)keyboard=guest_call(ctx,PSO3_TKeyBoardControl_Ctor,keyboard,g_u32(ctx,G_WINDOWCTRL_OWNER),0xC6,5,4,g_u32(ctx,G_GAME_HUD_SEAT));
    guest_call(ctx,PSO3_TWindowMakeTeam_ApplyKeyboardLangHook,keyboard);finish_keyboard28(ctx,keyboard);
}

/** 80181B60 PSO3_TWindowSubSymbolChatPartsSet_DrawCursorFrame (35 instructions).
 * Draws the cursor frame around the selected symbol-chat entry (only in modes 1 and 3):
 * the frame position is the entry position minus an inset, the size comes from the constant pool. */
void port_TWindowSubSymbolChatPartsSet_DrawCursorFrame(CPUState* ctx){
    u32 self=ctx->gpr[3],params=ctx->gpr[4];s32 mode=g_s8(ctx,self+SYMCHAT_PARTS_MODE);if(mode!=1&&mode!=3)return;
    u32 sp=port_frame_enter(ctx,0x20),entry=guest_call(ctx,PSO3_TWindow_GetEntry_Thunk5,self,g_u32(ctx,self+SYMCHAT_PARTS_ENTRY));
    double inset=g_f32(ctx,GUEST_R2-SYMCHAT_LIST_INSET);write_f32(ctx,sp+8,sub28(g_f32(ctx,entry+SYMCHAT_ENTRY_X),inset));
    write_f32(ctx,sp+12,sub28(g_f32(ctx,entry+SYMCHAT_ENTRY_Y),inset));set_fpr(ctx,1,g_f32(ctx,GUEST_R2-SYMCHAT_LIST_FRAME_W));set_fpr(ctx,2,g_f32(ctx,GUEST_R2-SYMCHAT_LIST_FRAME_H));
    guest_call(ctx,PSO3_SymbolChat_DrawCursorFrame,params,sp+8);port_frame_leave(ctx,0x20);
}

/** 80299100 PSO3_TCShopTradeSequence_St03_PickPlayer (35 instructions).
 * Trade state 3: with 1 or fewer players go straight to the delete/trade step, otherwise show the
 * prompt and open the player-select menu. */
void port_TCShopTradeSequence_St03_PickPlayer(CPUState* ctx){
    u32 self=ctx->gpr[3];if((s32)guest_call(ctx,PSO3_GetGlobal7A98)<=1){guest_call(ctx,PSO3_TCShopTradeSequence_GoToDeleteOrTrade,self);return;}
    guest_call(ctx,PSO3_TCShopTradeSequence_ShowTextById,self,0,1);u32 menu=guest_call(ctx,PSO3_TCShopTradeSequence_CreatePlayerSelectMenu,self,0xE6,4);g_w32(ctx,self+TRADESEQ_MENU,menu);
    guest_call(ctx,PSO3_TShopWindowBase_Set_20,self,g_u32(ctx,self+TRADESEQ_STATE)==3?4:0x14);
}

/** 802980B8 PSO3_CardTrade_SessionTeardown (37 instructions).
 * Ends a trade: tells the server if a trade is open, deletes the child object, advances the global
 * state and shows the given message. */
void port_CardTrade_SessionTeardown(CPUState* ctx){
    u32 self=ctx->gpr[3],text=ctx->gpr[4],sp=port_frame_enter(ctx,0x20);
    if(g_u32(ctx,self+TRADESEQ_REQUEST_SENT)){guest_call(ctx,PSO3_GetGlobalByte6CC8ViaThunk,sp+8);g_w8(ctx,sp+0x10,0);guest_call(ctx,PSO3_Net_PrepareAndSend,sp+8);g_w32(ctx,self+TRADESEQ_REQUEST_SENT,0);}
    u32 child=g_u32(ctx,self+TRADESEQ_CHILD);ctx->gpr[3]=child;
    if(child){guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,child);g_w32(ctx,self+TRADESEQ_CHILD,0);}
    guest_call(ctx,PSO3_State_AdvanceGlobal);guest_call(ctx,PSO3_TCShopTradeSequence_ShowMessage,self,text);guest_call(ctx,PSO3_TShopWindowBase_Set_20,self,0x1D);g_w32(ctx,self+TRADESEQ_TIMER,0);
    port_frame_leave(ctx,0x20);
}

/** 80298FE0 PSO3_TCShopTradeSequence_St05_OpenCardView (37 instructions).
 * Trade state 5: creates the card view for the chosen player, closes the message window and the
 * player menu, and moves to state 6. */
void port_TCShopTradeSequence_St05_OpenCardView(CPUState* ctx){
    u32 self=ctx->gpr[3],menu=g_u32(ctx,self+TRADESEQ_MENU),player=menu?guest_call(ctx,PSO3_Window_GetCurrentEntry,menu):g_u32(ctx,G_GAME_HUD_SEAT);
    if(!g_u32(ctx,self+TRADESEQ_CARD_SELECT)){u32 view=guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectCard_Create2,self,player,0);g_w32(ctx,self+TRADESEQ_CARD_VIEW,view);}
    u32 window=g_u32(ctx,self+TRADESEQ_WINDOW);if(window)guest_call(ctx,PSO3_Window_BeginClose,window);
    menu=g_u32(ctx,self+TRADESEQ_MENU);if(menu){guest_call(ctx,PSO3_Window_Close,menu);g_w32(ctx,self+TRADESEQ_MENU,0);}
    guest_call(ctx,PSO3_TShopWindowBase_Set_20,self,6);
}

/** 801809D4 PSO3_TWindowSubSymbolChatParts_UpdateScroll (39 instructions).
 * Recomputes the vertical scroll so the cursor row stays visible, then clamps the scroll range. */
void port_TWindowSubSymbolChatParts_UpdateScroll(CPUState* ctx){
    u32 self=ctx->gpr[3],sp=port_frame_enter(ctx,0x20);s32 row=g_s8(ctx,self+SYMCHAT_PARTS_ROW);convert_scratch28(ctx,sp+0x10,row);
    double step=g_f32(ctx,GUEST_R2-SYMCHAT_CELL_STEP),margin=g_f32(ctx,GUEST_R2-SYMCHAT_MARGIN),old=g_f32(ctx,self+SYMCHAT_PARTS_SCROLL_Y);
    double value=madd28(ctx,step,(double)row,g_f32(ctx,GUEST_R2-SYMCHAT_ROW_BASE));value=add28(margin,value);
    value=sub28(value,g_f32(ctx,GUEST_R2-SYMCHAT_SCROLL_BIAS));value=sub28(value,old);value=add28(old,value);write_f32(ctx,self+SYMCHAT_PARTS_SCROLL_Y,value);
    write_f32(ctx,sp+8,g_f32(ctx,GUEST_R2-SYMCHAT_SCROLL_MIN));write_f32(ctx,sp+12,sub28(sub28(g_f32(ctx,self+SYMCHAT_PARTS_HEIGHT),g_f32(ctx,GUEST_R2-SYMCHAT_SCROLL_SLACK)),margin));
    guest_call(ctx,PSO3_Float_ClampGap,g_u32(ctx,self+SYMCHAT_PARTS_CLAMP_HELPER),self+SYMCHAT_PARTS_RANGE,sp+8);port_frame_leave(ctx,0x20);
}

/** 802A088C PSO3_TWindowTradeList_Render (40 instructions).
 * Draws the trade list: window parts, cursor bar, the tab (unless kind 4), then the two children. */
void port_TWindowTradeList_Render(CPUState* ctx){
    u32 self=ctx->gpr[3],params=guest_call(ctx,PSO3_TWindow_BuildDrawParamsScrolled,self);guest_call(ctx,PSO3_TWindow_DispatchByFlag80000,self,params);
    guest_call(ctx,PSO3_WinParts_UpdateAll,self,self+TRADELIST_PARTS,params);guest_call(ctx,PSO3_TWindowMenu_DrawCursorBarIfSelectable,self,params);
    if(g_s16(ctx,self+TRADELIST_TAB_KIND)!=4)guest_call(ctx,PSO3_TWindowTradeList_DrawTab,self,params);
    u32 child=g_u32(ctx,self+TRADELIST_CHILD_A);ctx->gpr[3]=child;if(child)guest_call(ctx,PSO3_Thunk_80182978,child,params);
    child=g_u32(ctx,self+TRADELIST_SCROLLBAR);ctx->gpr[3]=child;if(child)guest_call(ctx,PSO3_TWindowMenu_DrawScrollbarIfNeeded,child,params,self+TRADELIST_SCROLL);
}

/** 80180CA4 PSO3_TWindowSubSymbolChatParts_DrawCursorFrame (40 instructions).
 * Draws the cursor frame at the cell (column, row): cell pitch times index plus the base, minus an inset. */
void port_TWindowSubSymbolChatParts_DrawCursorFrame(CPUState* ctx){
    u32 self=ctx->gpr[3],params=ctx->gpr[4],sp=port_frame_enter(ctx,0x20);s32 column=g_s8(ctx,self+SYMCHAT_PARTS_COLUMN);convert_scratch28(ctx,sp+0x10,column);
    double step=g_f32(ctx,GUEST_R2-SYMCHAT_CELL_STEP),inset=g_f32(ctx,GUEST_R2-SYMCHAT_FRAME_INSET);
    write_f32(ctx,sp+8,sub28(madd28(ctx,step,(double)column,g_f32(ctx,GUEST_R2-SYMCHAT_SCROLL_SLACK)),inset));
    s32 row=g_s8(ctx,self+SYMCHAT_PARTS_ROW);convert_scratch28(ctx,sp+0x18,row);
    write_f32(ctx,sp+12,sub28(madd28(ctx,step,(double)row,g_f32(ctx,GUEST_R2-SYMCHAT_ROW_BASE)),inset));
    set_fpr(ctx,1,g_f32(ctx,GUEST_R2-SYMCHAT_FRAME_W));set_fpr(ctx,2,g_f32(ctx,GUEST_R2-SYMCHAT_FRAME_H));guest_call(ctx,PSO3_SymbolChat_DrawCursorFrame,params,sp+8);port_frame_leave(ctx,0x20);
}

/** 8017AF54 PSO3_TWindowSubShortMail_SendReply (40 instructions).
 * Sends the typed reply (word-filtered) and then marks the matching record. Preserves r28..r31 like the game. */
void port_TWindowSubShortMail_SendReply(CPUState* ctx){
    /* Descendants spill these registers into stack bytes later sent by Snd81. */
    u32 saved[4];for(u32 r=0;r<4;++r)saved[r]=ctx->gpr[28+r];
    u32 self=ctx->gpr[3];ctx->gpr[28]=self;
    u32 encoded=guest_call(ctx,PSO3_TWindowChat_NewEncodedInput,g_u32(ctx,self+SHORTMAIL_INPUT));ctx->gpr[31]=encoded;
    u32 buffer=guest_call(ctx,PSO3_StrBuf_GetBase);
    guest_call(ctx,PSO3_WordFilter_MaskBadWords,encoded,buffer);buffer=guest_call(ctx,PSO3_StrBuf_GetBase);guest_call(ctx,PSO3_Net_Snd81_SimpleMailWithCopy,g_u32(ctx,self+SHORTMAIL_RECIPIENT),buffer);
    guest_call(ctx,PSO3_OperatorDelete_800A546C,encoded);s32 count=(s32)guest_call(ctx,PSO3_Global_Get5144);ctx->gpr[31]=(u32)count;ctx->gpr[29]=0;
    for(s32 i=0;i<count;++i){ctx->gpr[29]=(u32)i;u32 record=guest_call(ctx,PSO3_Table_GetRecordD0,(u32)i);ctx->gpr[30]=record;
        u32 key=guest_call(ctx,PSO3_Object_Get4F,record);
        if(key==g_u32(ctx,self+SHORTMAIL_KEY)){guest_call(ctx,PSO3_Object_SetBitsCC,record);break;}}
    for(u32 r=0;r<4;++r)ctx->gpr[28+r]=saved[r];
}

/** 8017D788 PSO3_TWindowSubSymbolChat_CreateTitleKeyboard (40 instructions). */
void port_TWindowSubSymbolChat_CreateTitleKeyboard(CPUState* ctx){
    u32 self=ctx->gpr[3],keyboard=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x2C);
    if(keyboard)keyboard=guest_call(ctx,PSO3_TKeyBoardControl_Ctor,keyboard,self,0x90,1,4,g_u32(ctx,G_GAME_HUD_SEAT));
    guest_call(ctx,PSO3_TWindowMakeTeam_ApplyKeyboardLangHook,keyboard);u32 text=guest_call(ctx,PSO3_Object_GetAt4C,g_u32(ctx,self+SYMCHAT_SYMBOL));guest_call(ctx,PSO3_Object_ProcessSub20D,keyboard,text);
    finish_keyboard28(ctx,keyboard);
}

/** 802A42E4 PSO3_CardTrade_FireEventAndTeardown_Thunk (40 instructions). */
void port_CardTrade_FireEventAndTeardown_Thunk(CPUState* ctx){
    u32 self=ctx->gpr[3],packet=ctx->gpr[4],slot=self+(u32)g_s16(ctx,packet+6)*4+TSRV_ANS,value=g_u32(ctx,slot);ctx->gpr[3]=value;
    if(value!=g_u16(ctx,packet+2))return;
    ctx->gpr[3]=4;g_w32(ctx,slot,4);if(!(g_u32(ctx,self+TSRV_FLAGS)&1))return;
    g_w32(ctx,self+TSRV_REQ,4);g_w32(ctx,self+TSRV_ANS,4);g_w32(ctx,self+TSRV_REQ+4,4);g_w32(ctx,self+TSRV_ANS+4,4);
    guest_call(ctx,PSO3_CardTrade_FireEventAndTeardown,4);g_w32(ctx,self+TSRV_FLAGS,g_u32(ctx,self+TSRV_FLAGS)&~1u);
}

/** 80025FD4 PSO3_WriteTradeData (41 instructions).
 * Writes (key, value) pairs of 8 bytes for each trade-list entry whose first u16 is 0 into dest. */
void port_WriteTradeData(CPUState* ctx){
    u32 dest=ctx->gpr[3],list=ctx->gpr[4],sp=port_frame_enter(ctx,0x50);guest_call(ctx,PSO3_Struct28_CopyRows,sp+8,dest);guest_call(ctx,PSO3_Array_Clear40Bytes,dest);
    u32 count=g_u8(ctx,list+1),out=dest;for(u32 i=0;i<count;++i){u32 entry=list+4+i*0x20;
        if(!g_u16(ctx,entry)){u32 key=g_u16(ctx,entry+2);g_w32(ctx,out,key);u32 previous=guest_call(ctx,PSO3_List_Find5ByKey,sp+8,key);
            u32 value=guest_call(ctx,PSO3_List_FindByKeyNonNull,list,key,previous);g_w32(ctx,out+4,value&0xFFFF);out+=8;}}
    port_frame_leave(ctx,0x50);
}

/** 8012F30C PSO3_TShopWindowBase_Ctor (21 instructions). */
void port_TShopWindowBase_Ctor(CPUState* ctx){
    u32 self=ctx->gpr[3],parent=ctx->gpr[4];guest_call(ctx,PSO3_TObject_Ctor_80134A60,self,parent);g_w32(ctx,self+SHOPWIN_VTABLE,VTABLE_TShopWindowBase);
    g_w32(ctx,self,g_u32(ctx,G_TSHOPWINDOWBASE_CLASS_PTR));g_w32(ctx,self+SHOPWIN_FIELD_1C,0);g_w32(ctx,self+SHOPWIN_STATE,0);g_w32(ctx,self+SHOPWIN_FIELD_24,0);ctx->gpr[3]=self;
}

/** 80153AA8 PSO3_TWindowCheckBox_Create (21 instructions). */
void port_TWindowCheckBox_Create(CPUState* ctx){
    u32 self=ctx->gpr[3],parent=ctx->gpr[4],count=ctx->gpr[5];guest_call(ctx,PSO3_TWindowAdditionList_Ctor,self,parent,6,(u32)(s32)(s16)count);
    g_w32(ctx,self+SHOPWIN_VTABLE,G_TVERTICALMENUWINDOWB_VTABLE);guest_call(ctx,PSO3_TWindowCheckBox_Ctor,self,count);ctx->gpr[3]=self;
}

static void preset28(CPUState* ctx,u32 descriptor){
    u32 self=ctx->gpr[3],sp=port_frame_enter(ctx,0x20),a=g_u32(ctx,descriptor),b=g_u32(ctx,descriptor+4),c=g_u32(ctx,descriptor+8);
    g_w32(ctx,sp+8,a);g_w32(ctx,sp+12,b);g_w32(ctx,sp+16,c);guest_call(ctx,PSO3_Window_ApplyPreset,self,sp+8);port_frame_leave(ctx,0x20);
}
/** 801554BC PSO3_Window_ApplyPreset_ThunkG (21 instructions). */
void port_Window_ApplyPreset_ThunkG(CPUState* ctx){preset28(ctx,G_WINDOW_PRESET_G);}
/** 80155510 PSO3_Window_ApplyPreset_ThunkD (21 instructions). */
void port_Window_ApplyPreset_ThunkD(CPUState* ctx){preset28(ctx,G_WINDOW_PRESET_D);}
/** 8015536C PSO3_Window_ApplyPreset8045af18 (21 instructions). */
void port_Window_ApplyPreset8045af18(CPUState* ctx){preset28(ctx,G_WINDOW_PRESET_E);}
/** 801553C0 PSO3_Window_ApplyPreset_b (21 instructions). */
void port_Window_ApplyPreset_b(CPUState* ctx){preset28(ctx,G_WINDOW_PRESET_B);}
/** 80155414 PSO3_Window_ApplyPreset_ThunkI (21 instructions). */
void port_Window_ApplyPreset_ThunkI(CPUState* ctx){preset28(ctx,G_WINDOW_PRESET_I);}
/** 80155468 PSO3_Window_ApplyPreset_ThunkH (21 instructions). */
void port_Window_ApplyPreset_ThunkH(CPUState* ctx){preset28(ctx,G_WINDOW_PRESET_H);}
/** 8015559C PSO3_Window_ApplyDefaultPreset (21 instructions). */
void port_Window_ApplyDefaultPreset(CPUState* ctx){preset28(ctx,G_WINDOW_PRESET_DEFAULT);}
/** 801555F0 PSO3_Window_ApplyPreset_ThunkC (21 instructions). */
void port_Window_ApplyPreset_ThunkC(CPUState* ctx){preset28(ctx,G_WINDOW_PRESET_C);}

static void board_message28(CPUState* ctx,u32 id,u32 style){
    u32 self=ctx->gpr[3],layout=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,id),window=guest_call(ctx,PSO3_TWindowMessage_New_b,layout,style,1);
    guest_call(ctx,PSO3_TWindow_SetFlag30Bit19,window);g_w32(ctx,self+BOARD_WINDOW_FIELD,0xFFFFFFFF);ctx->gpr[3]=window;
}
/** 801CBBC4 PSO3_TWindowSubInformationBoard_CreateHelpWindow (21 instructions). */
void port_TWindowSubInformationBoard_CreateHelpWindow(CPUState* ctx){board_message28(ctx,0xAD,G_BOARD_HELP_WINDOW_STYLE);}
/** 801CBB70 PSO3_TWindowSubInformationBoard_CreateMessageWindow (21 instructions). */
void port_TWindowSubInformationBoard_CreateMessageWindow(CPUState* ctx){board_message28(ctx,0xAF,G_BOARD_MESSAGE_WINDOW_STYLE);}

/** 80175738 PSO3_TWindowMessage_CreateWithLayout (21 instructions). */
void port_TWindowMessage_CreateWithLayout(CPUState* ctx){
    u32 layout=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0xA0),window=guest_call(ctx,PSO3_TWindowMessage_New_b,layout,G_TWINDOWMESSAGE_LAYOUT_RECT,1);
    set_fpr(ctx,1,g_f32(ctx,GUEST_R2-MESSAGE_PRIORITY));guest_call(ctx,PSO3_TWindowBase_SetPriorityAndReinsert,window);guest_call(ctx,PSO3_TWindow_SetFlag30Bit19,window);ctx->gpr[3]=window;
}

/** 801833F4 PSO3_TWindowMainMenu1P_OpenSubmenuIfNotInBattle (21 instructions). */
void port_TWindowMainMenu1P_OpenSubmenuIfNotInBattle(CPUState* ctx){
    u32 self=ctx->gpr[3];if(g_u32(ctx,self+MAINMENU1P_FLAGS)&1)return;
    if(guest_call(ctx,PSO3_PlayerBattleCtx_GetIfNotInBattle,g_u32(ctx,self+MAINMENU1P_PLAYER)))guest_call(ctx,PSO3_TWindowMainMenu_BuildMenuWithCursor,self,G_MAINMENU1P_SUBMENU_DESC);
}

/** 801994EC PSO3_TWindowMenuMainMenu_Ctor (21 instructions). */
void port_TWindowMenuMainMenu_Ctor(CPUState* ctx){
    u32 self=ctx->gpr[3],layout=ctx->gpr[4],extra=ctx->gpr[5];guest_call(ctx,PSO3_TWindowMenu_Ctor,self,8,extra,layout);
    g_w32(ctx,self+SHOPWIN_VTABLE,VTABLE_TWindowMenuMainMenu);g_w32(ctx,self,g_u32(ctx,G_CLASSNAME_TWINDOWMENUMAINMENU));guest_call(ctx,PSO3_Object_Set74Bit100,self);ctx->gpr[3]=self;
}

/** 801C34A4 PSO3_TWindowDD_WS_Word_LoadAndResetScroll (21 instructions). */
void port_TWindowDD_WS_Word_LoadAndResetScroll(CPUState* ctx){
    u32 self=ctx->gpr[3],descriptor=ctx->gpr[4];guest_call(ctx,PSO3_WEntryArray_FreeAndDelete,self,descriptor);g_w32(ctx,self+WSWORD_DESCRIPTOR,descriptor);
    guest_call(ctx,PSO3_WinEntries_BuildFromDesc_Thunk,self);guest_call(ctx,PSO3_TWindowDD_WS_Word_LoadWordList,self);guest_call(ctx,PSO3_TWindowDD_WS_Word_ResetScroll,self);g_w32(ctx,self+WSWORD_SCROLL_DIRTY,1);
}

/** 801713E4 PSO3_TWindowMessageQuest_New (21 instructions). */
void port_TWindowMessageQuest_New(CPUState* ctx){
    u32 owner=ctx->gpr[3],params=ctx->gpr[4];guest_call(ctx,PSO3_Params8045bcf4_Set,params,1);u32 object=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x98);
    if(object)guest_call(ctx,PSO3_TWindowMessageQuest_Ctor,object,owner);
}

/** 80021B64 PSO3_CameraCtrl_CreateWithLight (51 instructions). */
void port_CameraCtrl_CreateWithLight(CPUState* ctx){
    u32 self=ctx->gpr[3],player=ctx->gpr[4],mode=ctx->gpr[5],parent=ctx->gpr[6];guest_call(ctx,PSO3_TObject_Ctor_80134A60,self,parent);
    g_w32(ctx,self+CAMLIGHT_VTABLE,G_VTABLE_TSCENELIGHT);g_w32(ctx,self+CAMLIGHT_MODE,mode);guest_call(ctx,PSO3_TCameraCtrl_RequestMode,9);
    if(guest_call(ctx,PSO3_SplitScreen_IsActive_800C64F0)){
        u32 source=guest_call(ctx,PSO3_Object_GetAtC_d4,g_u32(ctx,G_GAME_CAMERA_OBJ),player);guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,self+CAMLIGHT_DIR,source);
        source=guest_call(ctx,PSO3_Object_GetAtC_104,g_u32(ctx,G_GAME_CAMERA_OBJ),player);guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,self+CAMLIGHT_COLOR,source);
    }else{guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,self+CAMLIGHT_DIR,g_u32(ctx,G_GAME_CAMERA_OBJ)+CAMCTRL_EYE);guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,self+CAMLIGHT_COLOR,g_u32(ctx,G_GAME_CAMERA_OBJ)+CAMCTRL_TARGET);}
    guest_call(ctx,PSO3_Light_SetDirAndColor,self+CAMLIGHT_DIR,self+CAMLIGHT_COLOR);g_w32(ctx,G_CAMERA_LIGHT_ACTIVE,0);ctx->gpr[3]=self;
}
