/* Batch27: symbol-chat lifecycle, auto replies, record lists and UI layout. */
#include "port.h"

/* Field offsets (bytes) of the window objects used below. */
enum {
    WIN_VTABLE = 0x18,            /* every window: -> its vtable */
    SYMCHAT_PARTS_COUNT_ARG = 0x1E, /* TWindowSubSymbolChat: s16 passed on to the parts-set window */
    SYMCHAT_STATE = 0x1C,         /* TWindowSubSymbolChat: s8 menu state (0x18 / 0x14 / 4) */
    SYMCHAT_CONFIRM_PARENT = 0x24, /* TWindowSubSymbolChat: -> parent given to the overwrite popup */
    SYMCHAT_PARTS_LIST_ENTRY = 0x30, /* TWindowSubSymbolChat: -> window part whose line task is cleared */
    SYMCHAT_PARTS_LIST = 0x38,    /* TWindowSubSymbolChat: -> list window queried for the current entry */
    SYMCHAT_SLOT_LIST = 0x4C,     /* TWindowSubSymbolChat: -> slot list */
    SYMCHATHELP_FLAG = 0x64,      /* TWindowSubSymbolChatHelp: u8, cleared in ctor */
    SYMCHATHELP_FIRST = 0x68,     /* TWindowSubSymbolChatHelp: first ctor argument */
    SYMCHATHELP_SECOND = 0x6C,    /* TWindowSubSymbolChatHelp: second ctor argument */
    SYMCHATHELP_FIELD_70 = 0x70,  /* TWindowSubSymbolChatHelp: cleared in ctor */
    SYMCHATHELP_FIELD_74 = 0x74,  /* TWindowSubSymbolChatHelp: cleared in ctor */
    SYMCHATPARTS_ROW_COUNT = 0x7A, /* TWindowSubSymbolChatParts: s16 number of usable parts */
    SYMCHATPARTS_FLAGS = 0x74,    /* TWindowSubSymbolChatParts: u8 flags, bit 0 = a part was chosen */
    SYMCHATPARTS_WIDGET = 0x8C,   /* TWindowSubSymbolChatParts: -> widget refreshed after a choice */
    SHORTCUTLIST_PAGE_LIST = 0x8C, /* TWindowSubShortCutList: -> TWindowList page window (page counter / page input) */
    WENTRY_WIDTH = 0x14,          /* TWindowPart/window entry: f32 width */
    BALLOON_BOUND_W = 0x3C,       /* TChatBalloon: f32 max width */
    BALLOON_BOUND_H = 0x40,       /* TChatBalloon: f32 max height */
    SHOPTRADE_MODE = 0x34,        /* TCShopTradeSequence: u32 mode (0 / 1 have an NPC talk) */
    SHOPTRADE_TALK = 0x50,        /* TCShopTradeSequence: -> NPC talk object */
    CHOICESETTING_FIELD_84 = 0x84, /* TWindowChoiceSetting: s16 cleared in ctor */
    INPUTNUM_DIGITS = 0x66,       /* TWindowInputNumber: u8 digit count */
    INPUTNUM_VALUE = 0x6C,        /* TWindowInputNumber: s32 value being typed */
    DECKEDIT_TABLE_KEY = 0x61C,   /* TCDeckEdit: key looked up in the wrapped table */
    WINDOW_MODE = 0x94,           /* TWindow: s32 line-add mode (0 / 1 / 2) */
    TEXTWIN_X = 0x3C,             /* TWindowText: f32 computed position */
    SCALEDRECT_ICON = 0x30        /* TWindowPart: -> icon from the type table */
};
static void set_fpr(CPUState* ctx,u32 r,double v){ctx->fpr[r]=v;ctx->ps1[r]=v;}
static void store_float27(CPUState* ctx,u32 a,double v){union{float f;u32 u;}x={(float)v};g_w32(ctx,a,x.u);}

/** 8017DC90 PSO3_TWindowSubSymbolChat_CreatePartsWindow (22 instructions). */
/* Allocate the parts window and build it from layout widget 0x85. */
void port_TWindowSubSymbolChat_CreatePartsWindow(CPUState* ctx){
    u32 object=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x94);if(object){u32 layout=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0x85);
        guest_call(ctx,PSO3_TWindowSubSymbolChatParts_Ctor,object,layout,G_SD_SYMCHAT_MODE_WORD,G_SYMCHAT_MODE_WORD2);}
}

/* Shared destructor body: restore the vtable, free the optional buffers, run the base destructor, free self if asked. */
static void symbol_dtor27(CPUState* ctx,u32 vtable,u32 base,u32 child_offset,u32 first_free){
    u32 self=ctx->gpr[3],destroy=ctx->gpr[4];if(self){
        g_w32(ctx,self+WIN_VTABLE,vtable);
        if(first_free)guest_call(ctx,PSO3_SysFree_Thunk30,g_u32(ctx,self+first_free),1);
        if(child_offset)guest_call(ctx,PSO3_SysFreeAndFree3,g_u32(ctx,self+child_offset),1);
        guest_call(ctx,base,self,0);if((s16)destroy>0)guest_call(ctx,PSO3_Heap_Free,self);
    }
    ctx->gpr[3]=self;
}
/** 80180548 PSO3_TWindowSubSymbolChatHelp_Dtor (22 instructions). */
void port_TWindowSubSymbolChatHelp_Dtor(CPUState* ctx){symbol_dtor27(ctx,VTABLE_TWindowSubSymbolChatHelp,PSO3_TWindowEntryBase_Dtor,0,0);}
/** 8017FBB0 PSO3_TWindowSubSymbolChatFaceType_Dtor (26 instructions). */
void port_TWindowSubSymbolChatFaceType_Dtor(CPUState* ctx){symbol_dtor27(ctx,VTABLE_TWindowSubSymbolChatFaceType,PSO3_TWindowEntryBase_Dtor,0x6C,0);}
/** 8018239C PSO3_TWindowSubSymbolChatPartsSet_Dtor (26 instructions). */
void port_TWindowSubSymbolChatPartsSet_Dtor(CPUState* ctx){symbol_dtor27(ctx,VTABLE_TWindowSubSymbolChatPartsSet,PSO3_TWindowChatSymbol_Dtor,0x8C,0);}
/** 801816FC PSO3_TWindowSubSymbolChatParts_Dtor (29 instructions). */
void port_TWindowSubSymbolChatParts_Dtor(CPUState* ctx){symbol_dtor27(ctx,VTABLE_TWindowSubSymbolChatParts,PSO3_TChatBalloonBase_Dtor,0x8C,0x90);}

/** 8017DC30 PSO3_TWindowSubSymbolChat_CreatePartsSetWindow (24 instructions). */
void port_TWindowSubSymbolChat_CreatePartsSetWindow(CPUState* ctx){
    u32 self=ctx->gpr[3],object=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x9C);
    if(object){u32 layout=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0x85);
        guest_call(ctx,PSO3_TWindowSubSymbolChatPartsSet_Ctor,object,layout,(u32)g_s16(ctx,self+SYMCHAT_PARTS_COUNT_ARG),G_SD_SYMCHAT_MODE_WORD,G_SYMCHAT_MODE_WORD2);}
}

/** 8017E164 PSO3_TWindowSubSymbolChat_CreatePreviewWindow (27 instructions). */
void port_TWindowSubSymbolChat_CreatePreviewWindow(CPUState* ctx){
    u32 kind=ctx->gpr[4],object=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x6C);
    if(object){u32 layout=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,kind+0x83);object=guest_call(ctx,PSO3_TWindowChatSymbol_Ctor,object,layout,G_SYMCHAT_PREVIEW_WINDOW_PARAMS);}
    set_fpr(ctx,1,g_f32(ctx,GUEST_R2-0x5920));guest_call(ctx,PSO3_TWindowBase_SetPriorityAndReinsert,object);ctx->gpr[3]=object;
}

/** 80159C20 PSO3_TChatBalloon_ClampToContentSize (27 instructions). */
void port_TChatBalloon_ClampToContentSize(CPUState* ctx){
    u32 self=ctx->gpr[3],out=ctx->gpr[4],sp=port_frame_enter(ctx,0x20);guest_call(ctx,PSO3_TChatBalloon_GetContentSize,self,sp+8);
    float bound=g_f32(ctx,self+BALLOON_BOUND_W),content=g_f32(ctx,sp+8);store_float27(ctx,out,bound>content?content:bound);
    bound=g_f32(ctx,self+BALLOON_BOUND_H);content=g_f32(ctx,sp+12);store_float27(ctx,out+4,bound>content?content:bound);
    port_frame_leave(ctx,0x20);
}

/** 80299484 PSO3_TCShopTradeSequence_OnOpen (28 instructions). Runs the base open, then for modes 0 and 1 creates the NPC talk (area 9 or 0xA). */
void port_TCShopTradeSequence_OnOpen(CPUState* ctx){
    u32 self=ctx->gpr[3];guest_call(ctx,PSO3_TShopSequence_OnOpen,self);u32 mode=g_u32(ctx,self+SHOPTRADE_MODE);
    if(mode==0||mode==1){u32 talk=guest_call(ctx,PSO3_NpcTalk_NewForArea,mode==0?9:0xA);g_w32(ctx,self+SHOPTRADE_TALK,talk);}
    guest_call(ctx,PSO3_TShopWindowBase_Set_20,self,1);
}

/** 801805A0 PSO3_TWindowSubSymbolChatHelp_Ctor (32 instructions). */
void port_TWindowSubSymbolChatHelp_Ctor(CPUState* ctx){
    u32 self=ctx->gpr[3],first=ctx->gpr[4],second=ctx->gpr[5],layout=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0x86);
    guest_call(ctx,PSO3_TWindowEntryBase_Ctor,self,G_SYMBOLCHATHELP_POS,4,layout);g_w32(ctx,self+WIN_VTABLE,VTABLE_TWindowSubSymbolChatHelp);
    g_w32(ctx,self,g_u32(ctx,G_TWINDOWSUBSYMBOLCHATHELP_CLASS_NAME_PTR));g_w8(ctx,self+SYMCHATHELP_FLAG,0);g_w32(ctx,self+SYMCHATHELP_FIRST,first);
    g_w32(ctx,self+SYMCHATHELP_SECOND,second);g_w32(ctx,self+SYMCHATHELP_FIELD_70,0);g_w32(ctx,self+SYMCHATHELP_FIELD_74,0);ctx->gpr[3]=self;
}

/** 8014D90C PSO3_List_RemoveMatching (32 instructions). Removes every record whose word matches the key and returns the new count, capped at 7 (the oldest record is dropped when the list is full). */
void port_List_RemoveMatching(CPUState* ctx){
    u32 key=ctx->gpr[3];s32 count=(s32)guest_call(ctx,PSO3_Global_Get4fdc);
    /* Original advances after a removal; do not revisit the shifted record. */
    for(s32 i=0;i<count;++i){u32 record=guest_call(ctx,PSO3_Table_GetRecordBc,(u32)i);
        if(guest_call(ctx,PSO3_Object_Get0WordE,record)==key){guest_call(ctx,PSO3_List_ShiftRecordsBc,(u32)i);--count;}}
    if(count<8)ctx->gpr[3]=(u32)count;else{guest_call(ctx,PSO3_List_ShiftRecordsBc,0);ctx->gpr[3]=7;}
}

/** 8017D8F8 PSO3_TWindowSubSymbolChat_CreateOverwriteConfirm (32 instructions). */
void port_TWindowSubSymbolChat_CreateOverwriteConfirm(CPUState* ctx){
    u32 self=ctx->gpr[3],popup=guest_call(ctx,PSO3_TWindowMessageYesNo_Create,self,g_u32(ctx,self+SYMCHAT_CONFIRM_PARENT));
    u32 layout=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0x82),text=guest_call(ctx,PSO3_Text_GetGroup2,0x78),yesno=guest_call(ctx,PSO3_Text_GetGroup2,0x4F);
    set_fpr(ctx,1,g_f32(ctx,GUEST_R2-0x5938));guest_call(ctx,PSO3_Popup_CreateWithYesNo,popup,yesno,text,layout);
    guest_call(ctx,PSO3_WindowRef_SetFlag10,popup);guest_call(ctx,PSO3_TWindowSub_SetBothFlag19,popup);ctx->gpr[3]=popup;
}

/** 8017D464 PSO3_TWindowSubSymbolChat_OnPartsListConfirm (33 instructions). */
void port_TWindowSubSymbolChat_OnPartsListConfirm(CPUState* ctx){
    u32 self=ctx->gpr[3],choice=guest_call(ctx,PSO3_Window_GetCurrentEntry,g_u32(ctx,self+SYMCHAT_PARTS_LIST));
    if(choice==0x16)g_w8(ctx,self+SYMCHAT_STATE,0x18);
    else if(choice==0x1A){guest_call(ctx,PSO3_SlotList_AssignNext,g_u32(ctx,self+SYMCHAT_SLOT_LIST));
        guest_call(ctx,PSO3_TWindowPart_ClearLineTaskAndSetRect,g_u32(ctx,self+SYMCHAT_PARTS_LIST_ENTRY));s32 count=(s32)guest_call(ctx,PSO3_Object_SumCounts2);
        g_w8(ctx,self+SYMCHAT_STATE,count>0?0x14:4);}
}

/** 80180950 PSO3_TWindowSubSymbolChatParts_OnConfirm (33 instructions). */
void port_TWindowSubSymbolChatParts_OnConfirm(CPUState* ctx){
    u32 self=ctx->gpr[3];s32 choice=(s32)guest_call(ctx,PSO3_Window_GetRowColPacked,self);
    if(choice>=g_s16(ctx,self+SYMCHATPARTS_ROW_COUNT)){guest_call(ctx,PSO3_SE_Play_80130608,0x51437,0,0,0);return;}
    guest_call(ctx,PSO3_SE_Play_80130608,0x51424,0,0,0);g_w8(ctx,self+SYMCHATPARTS_FLAGS,g_u8(ctx,self+SYMCHATPARTS_FLAGS)|1);
    guest_call(ctx,PSO3_Widget_SetByte18AndRefresh,g_u32(ctx,self+SYMCHATPARTS_WIDGET),2);
}

/** 8001A7AC PSO3_AutoReply_SyncToServer (34 instructions). */
void port_AutoReply_SyncToServer(CPUState* ctx){
    u32 flags=g_u32(ctx,G_AUTOREPLY_FLAGS);
    if(!(flags&4)){ctx->gpr[3]=flags&1;if((flags&1)==((flags>>1)&1))return;}
    if(guest_call(ctx,PSO3_AutoReply_IsEnabled)){u32 text=guest_call(ctx,PSO3_AutoReply_GetText);guest_call(ctx,PSO3_Net_SndC7_AutoReplyText,g_u32(ctx,G_NET_OBJECT),text);}
    else guest_call(ctx,PSO3_Net_SndC8_DisableAutoReply,g_u32(ctx,G_NET_OBJECT));
    g_w32(ctx,G_AUTOREPLY_FLAGS,g_u32(ctx,G_AUTOREPLY_FLAGS)&~4u);
    u32 enabled=guest_call(ctx,PSO3_AutoReply_IsEnabled);flags=g_u32(ctx,G_AUTOREPLY_FLAGS);
    ctx->gpr[3]=enabled?(flags|2):(flags&~2u);g_w32(ctx,G_AUTOREPLY_FLAGS,ctx->gpr[3]);
}

/** 8014E7FC PSO3_TWindowAdditionEx_Ctor (19 instructions). */
void port_TWindowAdditionEx_Ctor(CPUState* ctx){
    u32 self=ctx->gpr[3],descriptor=ctx->gpr[4],count=ctx->gpr[5],layout=ctx->gpr[6];
    guest_call(ctx,PSO3_TWindowEntryBase_Ctor,self,descriptor,count,layout);g_w32(ctx,self+WIN_VTABLE,G_TWINDOWADDITIONEX_VTABLE);
    guest_call(ctx,PSO3_TWindowAddition_Ctor,self,descriptor);ctx->gpr[3]=self;
}

/** 80154064 PSO3_TWindowChoiceSetting_Ctor (19 instructions). */
void port_TWindowChoiceSetting_Ctor(CPUState* ctx){
    u32 self=ctx->gpr[3],layout=ctx->gpr[4],extra=ctx->gpr[5];guest_call(ctx,PSO3_TWindowMenuInfomation_Create,self,layout,extra);
    g_w32(ctx,self+WIN_VTABLE,VTABLE_TWindowChoiceSetting);g_w32(ctx,self,g_u32(ctx,G_TWINDOWCHOICESETTING_CLASS_NAME_PTR));g_w16(ctx,self+CHOICESETTING_FIELD_84,0);ctx->gpr[3]=self;
}

/** 8015D630 PSO3_TWindowInputNumber_ComputeDigitCount (19 instructions). */
void port_TWindowInputNumber_ComputeDigitCount(CPUState* ctx){
    u32 self=ctx->gpr[3];g_w8(ctx,self+INPUTNUM_DIGITS,0);
    for(u32 i=0;i<6;++i){if(g_s32(ctx,self+INPUTNUM_VALUE)<g_s32(ctx,G_INNUM_STEP_TABLE+i*4))break;g_w8(ctx,self+INPUTNUM_DIGITS,i);}
    g_w8(ctx,self+INPUTNUM_DIGITS,g_u8(ctx,self+INPUTNUM_DIGITS)+1);
}

/** 80279EE4 PSO3_TCDeckEdit_MainMenu_IsDirty_Thunk (20 instructions). */
void port_TCDeckEdit_MainMenu_IsDirty_Thunk(CPUState* ctx){
    u32 self=ctx->gpr[3];if(guest_call(ctx,PSO3_TCDeckEdit_MainMenu_IsDirty,self)){ctx->gpr[3]=0;return;}
    ctx->gpr[3]=guest_call(ctx,PSO3_Table_LookupWrapped18,self,g_u32(ctx,self+DECKEDIT_TABLE_KEY))==0;
}

/* TWindowPart parts table fields (named in readability round 3). */
enum {
    WPARTS_ICONS = 0x14,   /* part[4] array of icon parts (arg 1 of SetFlagAndRect) */
    WPARTS_LARGE_FRAMES = 0x24,   /* part[4] array of large frame parts (arg 2 of SetFlagAndRect) */
};

/** 80152CF8 PSO3_TWindowPart_SetFlagAndRect_Thunk (20 instructions). */
void port_TWindowPart_SetFlagAndRect_Thunk(CPUState* ctx){
    u32 flags=ctx->gpr[4],index=ctx->gpr[5],entry=g_u32(ctx,ctx->gpr[3]+4)+index*4;
    guest_call(ctx,PSO3_TWindowPart_SetFlagAndRect,g_u32(ctx,entry+WPARTS_ICONS),g_u32(ctx,entry+WPARTS_LARGE_FRAMES),g_u32(ctx,entry+4),
        flags&0xFF,(flags>>8)&7,(flags>>11)&1,(flags>>12)&1,index);
}

/** 80194A0C PSO3_TWindowMessageYesNo_Create (20 instructions). */
void port_TWindowMessageYesNo_Create(CPUState* ctx){
    u32 owner=ctx->gpr[3],parent=ctx->gpr[4],object=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x2C);
    if(object)guest_call(ctx,PSO3_TWindowMessageYesNo_Ctor,object,owner,parent);
}

/** 80025EE4 PSO3_List_FindByKeyNonNull (20 instructions). */
void port_List_FindByKeyNonNull(CPUState* ctx){
    u32 list=ctx->gpr[3],key=ctx->gpr[4]&0xFFFF,value=ctx->gpr[5];if(value){
        u32 count=g_u8(ctx,list+1);for(u32 i=0;i<count;++i){u32 entry=list+4+i*0x20;
            if(g_u16(ctx,entry)==key&&g_u16(ctx,entry+2)==value){ctx->gpr[3]=value;return;}}}
    ctx->gpr[3]=0;
}

/** 801C27F4 PSO3_TWindowText_MeasureWrapDefault_Thunk (20 instructions). */
void port_TWindowText_MeasureWrapDefault_Thunk(CPUState* ctx){
    u32 self=ctx->gpr[3],entry=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,0);if(!entry)return;
    guest_call(ctx,PSO3_TWindowText_MeasureWrapDefault,entry);double a=g_f32(ctx,GUEST_R2-0x4C68),m=g_f32(ctx,GUEST_R2-0x4DA8),b=g_f32(ctx,entry+WENTRY_WIDTH),result=0;
    if(!ppc_fma(ctx,a,m,b,true,false,false,&result))result=(double)(float)(a*m+b);
    store_float27(ctx,self+TEXTWIN_X,result);
}

/** 801786A8 PSO3_TWindowSubComCardList_Create (20 instructions). */
void port_TWindowSubComCardList_Create(CPUState* ctx){
    u32 layout=ctx->gpr[3];guest_call(ctx,PSO3_Global_Store3At4B,7);u32 object=guest_call(ctx,PSO3_Heap_Alloc_80134514,0xAC);
    if(object)guest_call(ctx,PSO3_TWindowSubComCardList_Ctor,object,layout);
}

/** 80171394 PSO3_TWindow_AddLineToEntry (20 instructions). */
void port_TWindow_AddLineToEntry(CPUState* ctx){
    u32 self=ctx->gpr[3],text=ctx->gpr[4],kind=ctx->gpr[5];s32 mode=g_s32(ctx,self+WINDOW_MODE);
    if(mode==0)guest_call(ctx,PSO3_TWindow_AddLineImpl,self,text,kind,0xFF000000);
    else if(mode==1||mode==2)guest_call(ctx,PSO3_TWindow_AddLine,self,text,kind);else ctx->gpr[3]=0;
}

/** 80149688 PSO3_List_SetType8Flag (21 instructions). */
void port_List_SetType8Flag(CPUState* ctx){
    u32 self=ctx->gpr[3],value=ctx->gpr[4]&0x1FFF;if(!self)return;
    u32 entry=g_u32(ctx,self);for(u32 i=0;i<g_u32(ctx,self+4);++i,entry+=8)if(g_u8(ctx,entry)==8){
        g_w32(ctx,entry+4,g_u32(ctx,entry+4)&0xFFFFE000u);g_w32(ctx,entry+4,g_u32(ctx,entry+4)|value);}
}

/** 801496DC PSO3_List_TestType8Value (21 instructions). */
void port_List_TestType8Value(CPUState* ctx){
    u32 self=ctx->gpr[3],value=ctx->gpr[4]&0xFFFF,result=0;
    if(self){u32 count=g_u32(ctx,self+4),entry=g_u32(ctx,self);for(u32 i=0;i<count;++i,entry+=8)
        if(g_u8(ctx,entry)==8&&(g_u32(ctx,entry+4)&0x1FFF)==value)result=1;}
    ctx->gpr[3]=result;
}

/** 801570A4 PSO3_TWindowCtrlClipOut_Render (21 instructions). */
void port_TWindowCtrlClipOut_Render(CPUState* ctx){
    if(!guest_call(ctx,PSO3_UiLayout_IsFlag0Clear))return;
    guest_call(ctx,PSO3_Nj_SetBlendSrcAlpha_8009F584);guest_call(ctx,PSO3_Fog_Disable_800FB938);guest_call(ctx,PSO3_Gx_ResetFullScreenView_8001E7A8);guest_call(ctx,PSO3_Global_Set4fbc,4);
    u32 root=guest_call(ctx,PSO3_Global_GetAt70);guest_call(ctx,PSO3_TObject_RenderChildren_80134750,root);guest_call(ctx,PSO3_Global_Set4fbc,6);
    guest_call(ctx,PSO3_Gx_ApplyScreenShift_8001E674);guest_call(ctx,PSO3_Fog_Enable_800FB95C);
}

/** 8017AD8C PSO3_TWindowSubShortCutList_Update (21 instructions). */
void port_TWindowSubShortCutList_Update(CPUState* ctx){
    u32 self=ctx->gpr[3];guest_call(ctx,PSO3_TVerticalMenuWindow_Update,self);
    if(!guest_call(ctx,PSO3_Field74_Bit1,self)&&guest_call(ctx,PSO3_WinList_HandlePageInput,g_u32(ctx,self+SHORTCUTLIST_PAGE_LIST)))guest_call(ctx,PSO3_ShortCut_RebuildList,self);
}

/** 80152D48 PSO3_TWindowPart_SetScaledRect_Thunk (21 instructions). */
void port_TWindowPart_SetScaledRect_Thunk(CPUState* ctx){
    u32 self=ctx->gpr[3],flags=ctx->gpr[4],scale=G_WPART_SCALE_TABLE+((flags&3)<<3);
    set_fpr(ctx,1,g_f32(ctx,scale));set_fpr(ctx,2,g_f32(ctx,scale+4));guest_call(ctx,PSO3_TWindowPart_SetScaledRect,self,flags);
    u32 icon=guest_call(ctx,PSO3_Table_GetPointer6,((flags&0xFF)>>2)&7);g_w32(ctx,self+SCALEDRECT_ICON,icon);
}
