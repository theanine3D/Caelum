/* Batch23: recorded online menus, lobby records, chat/mail and card rendering. */
#include "port.h"
#include "layout.h"

/* Lobby player slots: a table of LOBBY_SLOT_COUNT records of LOBBY_SLOT_SIZE bytes
 * (1 << LOBBY_SLOT_SHIFT) each, starting LOBBY_SLOTS_OFFSET bytes into the lobby object. */
#define LOBBY_SLOT_COUNT 210u
#define LOBBY_SLOT_SIZE 0x100u
#define LOBBY_SLOT_SHIFT 8
#define LOBBY_SLOTS_OFFSET 0xC4u
#define LOBBY_SCRATCH_ENTRY_SIZE 0x110u
/* Guest table of lobby participant entries used when a 6x06 packet adds a player. */
#define LOBBY_ENTRY_TABLE G_LOBBY_ENTRY_TABLE

/* Information board globals, addressed relative to r13 (small-data area). */
#define GSD_INFOBOARD_FLAGS (-0x49E8)   /* bit0: write pending, bit1: request pending */
#define GSD_INFOBOARD_REQUESTED (-0x49E4)
#define GSD_INFOBOARD_NET (-0x59B0)     /* network connection used for D8/D9 board packets */
#define INFOBOARD_DIRTY 1u
#define INFOBOARD_REQUEST_PENDING 2u

/* Constant-pool offsets of the float spacing used by the mail popups (f32 205.0 / 206.0). */
#define MAILPOP_SPACING_SEND 0x5990     /* r2-0x5990 = f32 205.0 */
#define MAILPOP_SPACING_AUTOREPLY 0x5998 /* r2-0x5998 = f32 206.0 */
#define TEXT_GROUP_YESNO 0x4F           /* text id of the Yes/No choice labels */

/* Window pad/input fields shared by several TWindow subclasses. */
enum {
    WIN_PAD_PRESSED = 0x64,         /* u16/u8: buttons pressed this frame */
    WIN_SCROLL_X = 0x6C,            /* f32 scroll offset (BuildDrawParamsScrolled) */
    WIN_SCROLL_Y = 0x70,
};
/* TWindowChat */
enum {
    CHAT_FLAGS = 0xB8,              /* bit 0x20: use CycleCandidate; 0x380: input locked */
    CHAT_TEXTBOX = 0x6C,
};
/* TWindowSubSymbolChatHelp / PartsSet */
enum {
    SYMCHAT_VALUE_PTR = 0x68,       /* pointer to the byte cycled by the button */
    SYMCHAT_MODE = 0x6D,
    SYMCHAT_PART_COUNT = 0x7C,
    SYMCHAT_MIRROR_PTR = 0x88,      /* pointer to the mirror flag (0/1) */
};
/* TWindowKeyBoardSoft */
enum {
    KEYBOARD_CURSOR_X = 0x69,
    KEYBOARD_CURSOR_Y = 0x6A,
};
#define KEYBOARD_KEY_TYPE_TABLE G_KB_KEY_TABLE  /* u8 per key cell: key type */
#define KEYBOARD_KEY_DELTA_TABLE G_KB_STEP_LEFT_TABLE /* s8 per key type: index adjustment */
/* TCCAeObj card/deck renderers */
enum {
    CCAE_CARD_LAYER = 0x2C,         /* layout element (layer) the card draws into */
    CCAE_CARD_STATE = 0x32,         /* u8: 2 = hidden */
    CCAE_CARD_ID = 0x1C,            /* s16 */
    CCAE_CARD_TEXTURE = 0x38,
    CCAE_DECK_LAYER = 0xB8,
    CCAE_DECK_KIND = 0xA8,
    CCAE_LAYER_ELEM = 0x1C,         /* offset of the layout element inside a layer */
};
/* Misc window fields */
enum {
    WINLIST_SLOT = 0x28,            /* TWindow_AddLine_Thunk: last slot shown */
    WINLIST_TEXTBOX = 0x6C,
    WINDD_STATE = 0x94,             /* bit 2: cancel requested */
    WINDD_PAD = 0x1C,
    MAINMENU_CURSOR_PAGE = 0x5E,    /* s16 */
    MAINMENU_RESET_FLAG = 0x60,
    ENTRY_MODE = 0x8C,
    ENTRY_CURRENT = 0x78,           /* s16 */
    ENTRY_LAST = 0x90,              /* s16 */
    USERSORT_PARTS = 0x24,
    MENU_FLAGS = 0x74,              /* bit 0x200: input disabled */
    SHORTMAIL_PARENT = 0x20,
};
/* TCShopTradeSequence */
enum {
    TRADE_VTABLE = 0x18,
    TRADE_METHOD = 0x28,            /* vtable slot of the wait-exit check */
    TRADE_TIMER = 0x30,             /* frames spent waiting */
    TRADE_CHILD = 0x4C,             /* child object (delete-card dialog) */
};
#define TRADE_EXIT_FRAMES 150

static void set_fpr(CPUState* ctx,double value){ctx->fpr[1]=value;ctx->ps1[1]=value;}

/** 80028C08 PSO3_Lobby_GetPlayerSlot (21 instructions).
 * Returns the address of lobby player slot r3, or 0 when out of range. */
void port_Lobby_GetPlayerSlot(CPUState* ctx){
    s32 slot=(s32)ctx->gpr[3];
    if(slot<0||slot>=(s32)LOBBY_SLOT_COUNT){ctx->gpr[3]=0;return;}
    ctx->gpr[3]=guest_call(ctx,PSO3_Lobby_GetObject)+LOBBY_SLOTS_OFFSET+((u32)slot<<LOBBY_SLOT_SHIFT);
}

/* Swap through a guest record: the copies may leave original stack bytes visible. */
/** 80028C64 PSO3_Lobby_GetAndFillPlayerSlot (29 instructions). */
void port_Lobby_GetAndFillPlayerSlot(CPUState* ctx){
    u32 a=ctx->gpr[3],b=ctx->gpr[4],sp=port_frame_enter(ctx,LOBBY_SCRATCH_ENTRY_SIZE);
    guest_call(ctx,PSO3_Nop_Thunk15ViaThunk2,sp+8);
    u32 first=guest_call(ctx,PSO3_Lobby_GetPlayerSlot,a),second=guest_call(ctx,PSO3_Lobby_GetPlayerSlot,b);
    guest_call(ctx,PSO3_LobbySlot_FillFromEntryThunk,sp+8,first);
    guest_call(ctx,PSO3_LobbySlot_FillFromEntryThunk,first,second);
    guest_call(ctx,PSO3_LobbySlot_FillFromEntryThunk,second,sp+8);port_frame_leave(ctx,LOBBY_SCRATCH_ENTRY_SIZE);
}

/** 80028B9C PSO3_LobbySlot_FindByGuildCard (25 instructions).
 * Scans all slots for the one holding guild card r3; returns it or 0. */
void port_LobbySlot_FindByGuildCard(CPUState* ctx){
    u32 guild=ctx->gpr[3],record=guest_call(ctx,PSO3_Lobby_GetPlayerSlot,0);
    for(u32 i=0;i<LOBBY_SLOT_COUNT;i++,record+=LOBBY_SLOT_SIZE)
        if(guest_call(ctx,PSO3_RoomSlot_GetGuildCard,record)==guild){ctx->gpr[3]=record;return;}
    ctx->gpr[3]=0;
}

/* This counts the contiguous valid prefix, stopping at the first invalid slot. */
/** 8002941C PSO3_Lobby_CountValidPlayerSlots (22 instructions). */
void port_Lobby_CountValidPlayerSlots(CPUState* ctx){
    u32 record=guest_call(ctx,PSO3_Lobby_GetPlayerSlot,0),count=0;
    while(count<LOBBY_SLOT_COUNT&&guest_call(ctx,PSO3_LobbySlot_IsValid,record)) {++count;record+=LOBBY_SLOT_SIZE;}
    ctx->gpr[3]=count;
}

/** 800290F4 PSO3_Lobby_FindOwnSlotAndFill (33 instructions).
 * Finds the slot with the same guild card as the source entry (within r5 slots) and refreshes it. */
void port_Lobby_FindOwnSlotAndFill(CPUState* ctx){
    u32 source=ctx->gpr[3],record=ctx->gpr[4];s32 count=(s32)ctx->gpr[5];
    u32 guild=guest_call(ctx,PSO3_RoomSlot_GetGuildCard,source);s32 i=0;
    for(;i<count;i++,record+=LOBBY_SLOT_SIZE){
        if(!guest_call(ctx,PSO3_LobbySlot_IsValid,record))break;
        if(guest_call(ctx,PSO3_RoomSlot_GetGuildCard,record)==guild)break;
    }
    if(i<count)guest_call(ctx,PSO3_LobbySlot_FillFromEntry,record,source);
}

/** 800291CC PSO3_Sub6x06_StoreLobbySlotData4 (33 instructions). */
void port_Sub6x06_StoreLobbySlotData4(CPUState* ctx){
    u32 packet=ctx->gpr[3];guest_call(ctx,PSO3_ByteSwapU16At2U32At4AndCopy,packet);u32 entry=packet+4;
    if(!guest_call(ctx,PSO3_LobbySlot_IsInvalid,entry)&&!guest_call(ctx,PSO3_Lobby_FindInvalidSlotAndGetPlayer,entry)){
        guest_call(ctx,PSO3_Global_Set4fc4Bit1);
        if(!guest_call(ctx,PSO3_LobbyRoom_FindAndUpdateParticipant,entry,LOBBY_ENTRY_TABLE,4))guest_call(ctx,PSO3_LobbySlot_FillValidFromEntry,entry,LOBBY_ENTRY_TABLE,4);
    }
}

/** 801CB044 PSO3_TWindowSubInformationBoard_SendBoardWriteIfDirty (20 instructions).
 * Sends the info-board write packet when the dirty bit is set, then clears the bit. */
void port_TWindowSubInformationBoard_SendBoardWriteIfDirty(CPUState* ctx){
    if(!(g_u32(ctx,SMALL_DATA(GSD_INFOBOARD_FLAGS))&INFOBOARD_DIRTY))return;
    if(g_u32(ctx,SMALL_DATA(GSD_INFOBOARD_NET))){u32 profile=guest_call(ctx,PSO3_GetProfilePtr);
        guest_call(ctx,PSO3_Net_SndD9_InfoBoardWrite,g_u32(ctx,SMALL_DATA(GSD_INFOBOARD_NET)),profile);}
    g_w32(ctx,SMALL_DATA(GSD_INFOBOARD_FLAGS),g_u32(ctx,SMALL_DATA(GSD_INFOBOARD_FLAGS))&~INFOBOARD_DIRTY);
}

/** 801CAFF8 PSO3_TWindowSubInformationBoard_RequestBoard (19 instructions).
 * Remembers the requested board and sends a board request once; clears the request-pending bit. */
void port_TWindowSubInformationBoard_RequestBoard(CPUState* ctx){
    if(g_u32(ctx,SMALL_DATA(GSD_INFOBOARD_REQUESTED)))return;
    u32 flags=g_u32(ctx,SMALL_DATA(GSD_INFOBOARD_FLAGS)),net=g_u32(ctx,SMALL_DATA(GSD_INFOBOARD_NET));
    g_w32(ctx,SMALL_DATA(GSD_INFOBOARD_REQUESTED),ctx->gpr[3]);g_w32(ctx,SMALL_DATA(GSD_INFOBOARD_FLAGS),flags&~INFOBOARD_REQUEST_PENDING);
    if(net)guest_call(ctx,PSO3_Net_SndD8_InfoBoardRequest,net);
}

/* Incoming owner/parent arguments both belong to the popup constructor. */
static void mail_popup23(CPUState* ctx,u32 owner,u32 parent,u32 layout,u32 text,u32 spacing){
    u32 popup=guest_call(ctx,PSO3_TWindowMessageYesNo_Create,owner,parent);
    u32 pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,layout),message=guest_call(ctx,PSO3_Text_GetGroup2,text);
    u32 yesno=guest_call(ctx,PSO3_Text_GetGroup2,TEXT_GROUP_YESNO);
    set_fpr(ctx,g_f32(ctx,GUEST_R2-spacing));guest_call(ctx,PSO3_Popup_CreateWithYesNo,popup,yesno,message,pos);
    guest_call(ctx,PSO3_TWindowSub_SetMenuCursor,popup,0);guest_call(ctx,PSO3_WindowRef_SetFlag10,popup);
    guest_call(ctx,PSO3_TWindowSub_SetBothFlag19,popup);ctx->gpr[3]=popup;
}
/** 8017B3C0 PSO3_TWindowSubShortMail_ConfirmSend (34 instructions). */
void port_TWindowSubShortMail_ConfirmSend(CPUState* ctx){mail_popup23(ctx,ctx->gpr[3],ctx->gpr[4],0xA6,0x73,MAILPOP_SPACING_SEND);}
/** 8017B08C PSO3_TWindowSubShortMail_ConfirmAutoReplyText (35 instructions). */
void port_TWindowSubShortMail_ConfirmAutoReplyText(CPUState* ctx){u32 self=ctx->gpr[3];mail_popup23(ctx,self,g_u32(ctx,self+SHORTMAIL_PARENT),0xAB,0x129,MAILPOP_SPACING_AUTOREPLY);}

/** 80163420 PSO3_TWindowChat_SubmitAndCycleAlt (31 instructions). */
void port_TWindowChat_SubmitAndCycleAlt(CPUState* ctx){
    u32 self=ctx->gpr[3],pressed=g_u16(ctx,self+WIN_PAD_PRESSED);
    if(pressed&4){guest_call(ctx,(g_u32(ctx,self+CHAT_FLAGS)&0x20)?PSO3_TWindowChat_CycleCandidate:PSO3_TWindowChat_NextCandidate,self);return;}
    if(pressed&2){guest_call(ctx,PSO3_TWindowChat_SubmitInput,self);return;}
    if(!(g_u32(ctx,self+CHAT_FLAGS)&0x380))guest_call(ctx,PSO3_TextBox_AdvanceGlyph_Thunk3,g_u32(ctx,self+CHAT_TEXTBOX),0x20);
}

/** 80180444 PSO3_TWindowSubSymbolChatHelp_HandleCycleButton (31 instructions). */
void port_TWindowSubSymbolChatHelp_HandleCycleButton(CPUState* ctx){
    u32 self=ctx->gpr[3];
    if((g_u8(ctx,self+WIN_PAD_PRESSED)&2)&&guest_call(ctx,PSO3_Pad_IsPressed,G_PAD_STATE,0x200)){
        u32 p=g_u32(ctx,self+SYMCHAT_VALUE_PTR);g_w8(ctx,p,g_u8(ctx,p)+1);
        p=g_u32(ctx,self+SYMCHAT_VALUE_PTR);u32 value=g_u8(ctx,p);ctx->gpr[3]=value;
        if((s8)value>=8)g_w8(ctx,p,value-8);
    }
}

/** 80181E60 PSO3_TWindowSubSymbolChatPartsSet_ToggleMirrorPair (38 instructions). */
void port_TWindowSubSymbolChatPartsSet_ToggleMirrorPair(CPUState* ctx){
    u32 self=ctx->gpr[3];s32 mode=g_s8(ctx,self+SYMCHAT_MODE);
    if((mode==0||mode==2)&&g_u32(ctx,self+SYMCHAT_PART_COUNT)<12&&guest_call(ctx,PSO3_Pad_IsPressed,G_PAD_STATE,0x400)){
        u32 mirror=g_u32(ctx,self+SYMCHAT_MIRROR_PTR);ctx->gpr[3]=mirror;g_w32(ctx,mirror,g_u32(ctx,mirror)?0:1);
    }
}

/** 80167620 PSO3_TWindowKeyBoardSoft_GetCursorKeyIndex (20 instructions). */
void port_TWindowKeyBoardSoft_GetCursorKeyIndex(CPUState* ctx){
    u32 self=ctx->gpr[3];u32 index=guest_call(ctx,PSO3_Math_Index16,self,(u32)g_s8(ctx,self+KEYBOARD_CURSOR_X),(u32)g_s8(ctx,self+KEYBOARD_CURSOR_Y));
    u32 key=g_u8(ctx,KEYBOARD_KEY_TYPE_TABLE+index);ctx->gpr[3]=index+(u32)g_s8(ctx,KEYBOARD_KEY_DELTA_TABLE+key);
}

/* DrawParams fields (named in readability round 3). */
enum {
    DPARAMS_INNER_X = 0x10,   /* f32 inner rect left (outer x + border) */
    DPARAMS_INNER_Y = 0x14,   /* f32 inner rect top (outer y + border) */
};

/** 8014E718 PSO3_TWindow_BuildDrawParamsScrolled (20 instructions). */
void port_TWindow_BuildDrawParamsScrolled(CPUState* ctx){
    u32 self=ctx->gpr[3],params=guest_call(ctx,PSO3_TWindow_BuildDrawParams,self,self+WIN_PAD_PRESSED);
    union{float f;u32 u;}v;
    v.f=(float)(g_f32(ctx,params+DPARAMS_INNER_X)-g_f32(ctx,self+WIN_SCROLL_X));g_w32(ctx,params+DPARAMS_INNER_X,v.u);
    v.f=(float)(g_f32(ctx,params+DPARAMS_INNER_Y)-g_f32(ctx,self+WIN_SCROLL_Y));g_w32(ctx,params+DPARAMS_INNER_Y,v.u);
}

/** 80182860 PSO3_WinIcon_DrawThreeSlice_Thunk (22 instructions). */
void port_WinIcon_DrawThreeSlice_Thunk(CPUState* ctx){
    u32 icon=ctx->gpr[3],params=ctx->gpr[4],sp=port_frame_enter(ctx,0x10);union{float f;u32 u;}v;
    v.f=(float)(g_f32(ctx,params)+g_f32(ctx,icon+4));g_w32(ctx,sp+8,v.u);
    v.f=(float)(g_f32(ctx,params+4)+g_f32(ctx,icon+8));g_w32(ctx,sp+12,v.u);
    set_fpr(ctx,g_f32(ctx,icon+12));guest_call(ctx,PSO3_WinIcon_DrawThreeSlice,params,sp+8,g_u8(ctx,icon+0x18));
    port_frame_leave(ctx,0x10);
}

/** 802F0E6C PSO3_TCCAeObjCardBase_Render (21 instructions). */
void port_TCCAeObjCardBase_Render(CPUState* ctx){
    u32 self=ctx->gpr[3];if(g_u8(ctx,self+CCAE_CARD_STATE)==2)return;u32 layer=g_u32(ctx,self+CCAE_CARD_LAYER);
    if(layer)guest_call(ctx,PSO3_LayoutElem_SetPackedDrawCallback,layer+CCAE_LAYER_ELEM,1,2,(u32)g_s16(ctx,self+CCAE_CARD_ID),0);
}

/** 802EBAB8 PSO3_TCCAeObjDeck_Render (27 instructions). */
void port_TCCAeObjDeck_Render(CPUState* ctx){
    u32 self=ctx->gpr[3];if(!g_u32(ctx,self+CCAE_DECK_LAYER))return;
    s32 index=(s32)guest_call(ctx,PSO3_Table26_GetValue,(u32)(s32)(s16)g_u32(ctx,self+CCAE_DECK_KIND));
    if(index>=0){u32 layer=g_u32(ctx,self+CCAE_DECK_LAYER);guest_call(ctx,PSO3_LayoutElem_SetPackedDrawCallback,layer?layer+CCAE_LAYER_ELEM:0,0x55,4,(u32)index+1,0);}
}

/** 802F0C1C PSO3_TCCAeObjCardBase_ApplyCardTexture (19 instructions). */
void port_TCCAeObjCardBase_ApplyCardTexture(CPUState* ctx){
    u32 self=ctx->gpr[3],layer=g_u32(ctx,self+CCAE_CARD_LAYER);if(!layer)return;u32 texture=g_u32(ctx,self+CCAE_CARD_TEXTURE);
    if(texture)guest_call(ctx,PSO3_LayoutElem_SetTextBoxed_80224D64,layer+CCAE_LAYER_ELEM,2,texture);
}

/** 802263AC PSO3_CardModTex_GetTexture_Thunk (27 instructions). */
void port_CardModTex_GetTexture_Thunk(CPUState* ctx){
    s32 kind=(s32)ctx->gpr[3];u32 value=ctx->gpr[4];
    if(kind>=1&&kind<10)ctx->gpr[3]=guest_call(ctx,PSO3_CardModTex_GetTexture_802272B0,(u32)kind-1,(value&0x07FFFFFFu)-1)!=0;
    else ctx->gpr[3]=kind>=12&&kind<17;
}

/** 80175330 PSO3_TWindow_AddLine_Thunk (20 instructions). */
void port_TWindow_AddLine_Thunk(CPUState* ctx){
    u32 self=ctx->gpr[3],slot=ctx->gpr[4];if(g_u32(ctx,self+WINLIST_SLOT)==slot)return;
    g_w32(ctx,self+WINLIST_SLOT,slot);u32 text=guest_call(ctx,PSO3_Lobby_GetPlayerSlot_Thunk2,slot);
    guest_call(ctx,PSO3_TWindow_AddLine,g_u32(ctx,self+WINLIST_TEXTBOX),text,0x82);
}

/** 801C9858 PSO3_TWindowDD_IsCancelPressed (21 instructions). */
void port_TWindowDD_IsCancelPressed(CPUState* ctx){
    u32 self=ctx->gpr[3];ctx->gpr[3]=guest_call(ctx,PSO3_Pad_IsPressedWithStickOrPad,self+WINDD_PAD,2)!=0||(g_u32(ctx,self+WINDD_STATE)&2)!=0;
}

/** 80169C10 PSO3_TWindowMainMenu_RestoreCursorOrReset (19 instructions). */
void port_TWindowMainMenu_RestoreCursorOrReset(CPUState* ctx){
    u32 self=ctx->gpr[3];if(guest_call(ctx,PSO3_TWindowMainMenu_IsCursorResetFlag,g_u32(ctx,self+MAINMENU_RESET_FLAG)))g_w16(ctx,self+MAINMENU_CURSOR_PAGE,0);
    else guest_call(ctx,PSO3_TWindowMainMenu_RestorePageCursor,self);
}

/** 801535A4 PSO3_TWindow_HandlePadAndGetEntry_Thunk (20 instructions). */
void port_TWindow_HandlePadAndGetEntry_Thunk(CPUState* ctx){
    u32 self=ctx->gpr[3];if(g_s32(ctx,self+ENTRY_MODE)==0){guest_call(ctx,PSO3_TWindow_GetEntryAndPlaySE2,self,1);return;}
    s32 current=g_s16(ctx,self+ENTRY_CURRENT);if(g_s16(ctx,self+ENTRY_LAST)!=current){g_w16(ctx,self+ENTRY_LAST,(u32)current);guest_call(ctx,PSO3_TWindow_HandlePadAndGetEntry,self,1);}
}

/** 801832A4 PSO3_TWindowUserSort_Update (16 instructions). */
void port_TWindowUserSort_Update(CPUState* ctx){
    u32 self=ctx->gpr[3];guest_call(ctx,PSO3_TWindow_Thunk150ebc,self);guest_call(ctx,PSO3_Window_AnimateRectStep,self);guest_call(ctx,PSO3_WinParts_DrawAll,self,self+USERSORT_PARTS);
}

/** 80183254 PSO3_TWindowUserSort_Render (20 instructions). */
void port_TWindowUserSort_Render(CPUState* ctx){
    u32 self=ctx->gpr[3],params=guest_call(ctx,PSO3_TWindow_BuildDrawParams_Thunk,self);guest_call(ctx,PSO3_TWindow_DispatchByFlag80000,self,params);
    guest_call(ctx,PSO3_WinParts_UpdateAll,self,self+USERSORT_PARTS,params);
}

/** 8016CDF4 PSO3_TWindowMenu_Pad_PressedRepeat (18 instructions). */
void port_TWindowMenu_Pad_PressedRepeat(CPUState* ctx){
    u32 self=ctx->gpr[3],mask=ctx->gpr[4];if(g_u16(ctx,self+MENU_FLAGS)&0x200){ctx->gpr[3]=0;return;}
    ctx->gpr[3]=guest_call(ctx,PSO3_Pad_IsPressedRepeat,G_PAD_RECORD_COPY,mask,6,1);
}

/** 80298A28 PSO3_TCShopTradeSequence_St0A_WaitOnlinePartner (32 instructions). */
void port_TCShopTradeSequence_St0A_WaitOnlinePartner(CPUState* ctx){
    u32 self=ctx->gpr[3],side=guest_call(ctx,PSO3_TCShopTradeSequence_IsTradeMode,self),client=guest_call(ctx,PSO3_Table_GetSlot2cB,side);
    if(g_u32(ctx,G_GAME_HUD_SEAT)!=client){guest_call(ctx,PSO3_TCShopTradeSequence_AbortTrade,self);return;}
    s32 state=(s32)guest_call(ctx,PSO3_Global_Get24OrNull);
    if(state==9)guest_call(ctx,PSO3_TShopWindowBase_Set_20,self,0x11);
    else if(state>0&&state<9)guest_call(ctx,PSO3_TCShopTradeSequence_WaitThenTeardown,self);
}

/** 8029842C PSO3_TCShopTradeSequence_St1D_WaitExit (32 instructions). */
void port_TCShopTradeSequence_St1D_WaitExit(CPUState* ctx){
    u32 self=ctx->gpr[3],method=g_u32(ctx,g_u32(ctx,self+TRADE_VTABLE)+TRADE_METHOD);
    if(!guest_call(ctx,method,self))return;
    u32 time=g_u32(ctx,self+TRADE_TIMER)+1;g_w32(ctx,self+TRADE_TIMER,time);
    if((s32)time>TRADE_EXIT_FRAMES||guest_call(ctx,PSO3_TShopWindowBase_IsConfirmPressed,self)||guest_call(ctx,PSO3_TShopSequence_IsCancelPressed,self))guest_call(ctx,PSO3_TShopWindowBase_Set_20,self,0x1E);
}

/** 80298E60 PSO3_TCShopTradeSequence_St16_WaitDeleteCard (26 instructions). */
void port_TCShopTradeSequence_St16_WaitDeleteCard(CPUState* ctx){
    u32 self=ctx->gpr[3],child=g_u32(ctx,self+TRADE_CHILD);ctx->gpr[3]=child;
    if(!child||!guest_call(ctx,PSO3_Object_CheckByte1cIsE,child))return;
    guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,g_u32(ctx,self+TRADE_CHILD));g_w32(ctx,self+TRADE_CHILD,0);
    u32 text=guest_call(ctx,PSO3_TCShopTradeSequence_GetText,self,1);guest_call(ctx,PSO3_TCShopTradeSequence_ShowMessageThenExit,self,text);
}
