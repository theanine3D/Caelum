/* Batch25: online trade/lobby records, symbol chat, status windows and motion. */
#include "port.h"

/* Field offsets of the objects touched in this file. */
enum {
    TRADESEQ_TIMER = 0x30,          /* TCShopTradeSequence: frame counter of the current delay state */
    TRADESEQ_SAVE_FLAG = 0x3C,      /* TCShopTradeSequence: nonzero when the save must be written */
    TRADESEQ_WINDOW = 0x2C,         /* TCShopTradeSequence: message window */
    TRADESEQ_OWNER = 0x18,          /* TCShopTradeSequence: owner whose vtable holds the show-message method */
    OWNER_SHOW_MESSAGE_SLOT = 0x1C, /* owner vtable slot: show message */
    SYMCHAT_PARTS_FLAGS = 0x74,     /* symbol chat parts window: flag byte (bit 1 = cancelled) */
    WINDOW_ONDRAW_CALLBACK = 0x64,  /* TWindowCallBack: render callback method */
    WINDOW_ENTRY_COUNT = 0x7A,      /* TWindow: number of entries (s16) */
    WINDOW_ENTRY_INDEX = 0x7C,      /* TWindow: current entry index (s16) */
    WINDOW_CHILD_A = 0x20,          /* TWindowSub: first child window */
    WINDOW_CHILD_B = 0x24,          /* TWindowSub: second child window */
    INPUTNUM_FLAGS = 0x64,          /* TWindowInputNumber: flags (bit 5 = input disabled) */
    MOTION_FLAGS = 0xB0,            /* TObjMotion: motion flags */
    MOTION_STATE_A = 0xB8,          /* TObjMotion: s16 compared with MOTION_STATE_B */
    MOTION_STATE_B = 0xBA,
    MOTION_FRAME = 0xC0,            /* TObjMotion: current frame (f32) */
    MOTION_FRAME_STEP = 0xC8,       /* TObjMotion: frame advance added to the start frame (f32) */
    SUBCMD_MOTION_INDEX = 4,        /* sub command: motion index (s16) */
    STK_TRADE_COUNTERS = 8,         /* SendTradeCounters: packed counter buffer */
    STK_FLOAT_HI = 8,               /* St18_Delay: int-to-double conversion scratch, high word */
    STK_FLOAT_LO = 12               /* St18_Delay: low word */
};
void port_TLOC_End_CommitTradeSlot(CPUState* ctx){
    u32 self=ctx->gpr[3],id=guest_call(ctx,PSO3_TLOC_End_GetPendingCardId,self);
    guest_call(ctx,PSO3_TLOC_End_SetCardId,self,id);guest_call(ctx,PSO3_TLOC_End_GetTargetProgress,self);
    guest_call(ctx,PSO3_TLOC_End_SetProgress,self); /* Getter returns progress in f1. */
}

/** 80298D14 PSO3_TCShopTradeSequence_St17_BonusIntro (20 instructions). */
void port_TCShopTradeSequence_St17_BonusIntro(CPUState* ctx){
    u32 self=ctx->gpr[3],text=guest_call(ctx,PSO3_TCShopTradeSequence_GetText,self,0x29);
    guest_call(ctx,PSO3_TCShopTradeSequence_ShowMessage,self,text);g_w32(ctx,self+TRADESEQ_TIMER,0);guest_call(ctx,PSO3_TShopWindowBase_Set_20,self,0x18);
}

/** 80029178 PSO3_Lobby_AddPlayerFromGuildCard (21 instructions). */
void port_Lobby_AddPlayerFromGuildCard(CPUState* ctx){
    u32 entry=ctx->gpr[3];if(guest_call(ctx,PSO3_LobbySlot_IsInvalid,entry))return;
    u32 players=guest_call(ctx,PSO3_Lobby_GetPlayerSlot,0);guest_call(ctx,PSO3_Lobby_FindOwnSlotAndFill,entry,players,210);
    guest_call(ctx,PSO3_MemCard_OpenGuildCardForUpdate);
}

/** 80298B18 PSO3_TCShopTradeSequence_St1B_SaveAndExit (21 instructions). */
void port_TCShopTradeSequence_St1B_SaveAndExit(CPUState* ctx){
    u32 self=ctx->gpr[3];if(g_u32(ctx,self+TRADESEQ_SAVE_FLAG)){guest_call(ctx,PSO3_Save_WriteAll,self);guest_call(ctx,PSO3_CharSave_RunBlocking);}
    u32 text=guest_call(ctx,PSO3_TCShopTradeSequence_GetText,self,0x2B);guest_call(ctx,PSO3_TCShopTradeSequence_ShowMessageThenExit,self,text);
}

/** 802982AC PSO3_TCShopTradeSequence_ShowMessage (22 instructions). */
void port_TCShopTradeSequence_ShowMessage(CPUState* ctx){
    u32 self=ctx->gpr[3],text=ctx->gpr[4],window=g_u32(ctx,self+TRADESEQ_WINDOW);
    if(window)guest_call(ctx,PSO3_TWindow_OpenWithSE,window);
    u32 method=g_u32(ctx,g_u32(ctx,self+TRADESEQ_OWNER)+OWNER_SHOW_MESSAGE_SLOT);ctx->gpr[12]=method;
    guest_call(ctx,method,self,text,1);
}

/* Count the valid prefix of compact 0x90-byte records; count is signed. */
/** 800293C4 PSO3_LobbySlot_IsValid_Thunk (22 instructions). */
void port_LobbySlot_IsValid_Thunk(CPUState* ctx){
    u32 record=ctx->gpr[3];s32 size=(s32)ctx->gpr[4],count=0;
    while(count<size&&guest_call(ctx,PSO3_LobbySlot_IsValid,record)){++count;record+=0x90;}
    ctx->gpr[3]=(u32)count;
}

static void symbol_confirm25(CPUState* ctx,u32 flag_offset,u32 widget_offset){
    u32 self=ctx->gpr[3];guest_call(ctx,PSO3_SE_Play_80130608,0x51424,0,0,0);
    g_w8(ctx,self+flag_offset,g_u8(ctx,self+flag_offset)|1);
    guest_call(ctx,PSO3_Widget_SetByte18AndRefresh,g_u32(ctx,self+widget_offset),2);
}
/** 8017F420 PSO3_TWindowSubSymbolChatFaceType_OnConfirm (22 instructions). */
void port_TWindowSubSymbolChatFaceType_OnConfirm(CPUState* ctx){symbol_confirm25(ctx,0x64,0x6C);}
/** 80181C44 PSO3_TWindowSubSymbolChatPartsSet_OnConfirm (22 instructions). */
void port_TWindowSubSymbolChatPartsSet_OnConfirm(CPUState* ctx){symbol_confirm25(ctx,0x6C,0x8C);}

/** 8002909C PSO3_Lobby_FindInvalidSlotAndGetPlayer (22 instructions). */
void port_Lobby_FindInvalidSlotAndGetPlayer(CPUState* ctx){
    u32 entry=ctx->gpr[3];if(guest_call(ctx,PSO3_LobbySlot_IsInvalid,entry)){ctx->gpr[3]=0;return;}
    u32 players=guest_call(ctx,PSO3_Lobby_GetPlayerSlot,0);guest_call(ctx,PSO3_LobbyRoom_UpdateParticipant,entry,players,210);
}

/** 80180850 PSO3_TWindowSubSymbolChatParts_OnCancel (22 instructions). */
void port_TWindowSubSymbolChatParts_OnCancel(CPUState* ctx){
    u32 self=ctx->gpr[3];if(!guest_call(ctx,PSO3_TWindowSubSymbolChat_PartsList_IsConfirmed,self)){
        guest_call(ctx,PSO3_SE_Play_80130608,0x51426,0,0,0);g_w8(ctx,self+SYMCHAT_PARTS_FLAGS,g_u8(ctx,self+SYMCHAT_PARTS_FLAGS)|2);
    }
}

/** 80298CB8 PSO3_TCShopTradeSequence_St18_Delay (23 instructions). */
void port_TCShopTradeSequence_St18_Delay(CPUState* ctx){
    u32 self=ctx->gpr[3],old=g_u32(ctx,self+TRADESEQ_TIMER),sp=port_frame_enter(ctx,0x10);
    g_w32(ctx,sp+STK_FLOAT_HI,0x43300000);g_w32(ctx,sp+STK_FLOAT_LO,old^0x80000000u);
    g_w32(ctx,self+TRADESEQ_TIMER,old+1);
    float elapsed=(float)(s32)old;ctx->fpr[1]=elapsed;ctx->ps1[1]=elapsed;
    if(elapsed>g_f32(ctx,GUEST_R2-0x3A98)) /* f32 60.0: delay in frames */ guest_call(ctx,PSO3_TShopWindowBase_Set_20,self,0x19);
    port_frame_leave(ctx,0x10);
}

/** 802A44E8 PSO3_Sub6xBB_TradeDispatch (23 instructions). */
void port_Sub6xBB_TradeDispatch(CPUState* ctx){
    u32 packet=ctx->gpr[3];guest_call(ctx,PSO3_ByteSwap16At2And32Alt2,packet);
    if(g_u16(ctx,packet+2)<4&&(g_u16(ctx,packet+4)&0xFF)<5){
        u32 trade=g_u32(ctx,G_TRADE_STATE_OBJECT);ctx->gpr[3]=trade;
        if(trade)guest_call(ctx,PSO3_Ptmf_DispatchState,trade,packet);
    }
}

static void any_invalid25(CPUState* ctx,u32 stride){
    u32 record=ctx->gpr[3];s32 size=(s32)ctx->gpr[4];
    for(s32 i=0;i<size;++i,record+=stride)if(!guest_call(ctx,PSO3_LobbySlot_IsValid,record)){ctx->gpr[3]=1;return;}
    ctx->gpr[3]=0;
}
/** 80029474 PSO3_LobbySlot_IsValid_Thunk2 (24 instructions). */
void port_LobbySlot_IsValid_Thunk2(CPUState* ctx){any_invalid25(ctx,0x90);}
/** 80028E9C PSO3_LobbySlot_IsValid_Thunk3 (24 instructions). */
void port_LobbySlot_IsValid_Thunk3(CPUState* ctx){any_invalid25(ctx,0x100);}

/** 8015487C PSO3_SendTradeCounters (24 instructions). */
void port_SendTradeCounters(CPUState* ctx){
    u32 sp=port_frame_enter(ctx,0x30),data=guest_call(ctx,PSO3_GetCurrentGameData,0xFFFF);
    u32 flag=guest_call(ctx,PSO3_GameData_TestFlags10_ThunkL,g_u32(ctx,G_GAME_HUD_SEAT));
    g_w32(ctx,sp+STK_TRADE_COUNTERS,flag!=0);guest_call(ctx,PSO3_PackTradeCounters,data+0x128C,sp+STK_TRADE_COUNTERS);
    guest_call(ctx,PSO3_Net_SndC2_ChoiceSearchQuery,g_u32(ctx,G_NET_OBJECT),sp+STK_TRADE_COUNTERS);port_frame_leave(ctx,0x30);
}

/* TWindowStatus fields (named in readability round 3). */
enum {
    WINSTATUS_PARTS = 0x24,   /* window parts block handed to WinParts_DrawAll */
};

/** 80174DB8 PSO3_TWindowStatus_Update (18 instructions). */
void port_TWindowStatus_Update(CPUState* ctx){
    u32 self=ctx->gpr[3];guest_call(ctx,PSO3_TWindowStatus_UpdateEntries,self);guest_call(ctx,PSO3_TWindow_Thunk150ebc,self);
    guest_call(ctx,PSO3_Window_AnimateRectStep,self);guest_call(ctx,PSO3_WinParts_DrawAll,self,self+WINSTATUS_PARTS);
}

/** 80157900 PSO3_TWindowCtrlMain_Render (18 instructions). */
void port_TWindowCtrlMain_Render(CPUState* ctx){
    guest_call(ctx,PSO3_Nj_SetBlendSrcAlpha_8009F584);guest_call(ctx,PSO3_Fog_Disable_800FB938);guest_call(ctx,PSO3_Gx_ResetFullScreenView_8001E7A8);
    guest_call(ctx,PSO3_Global_Set4fbc,5);u32 root=guest_call(ctx,PSO3_TWindowCtrlMain_GetInstance);guest_call(ctx,PSO3_TObject_RenderChildren_80134750,root);
    guest_call(ctx,PSO3_Global_Set4fbc,6);guest_call(ctx,PSO3_Gx_ApplyScreenShift_8001E674);guest_call(ctx,PSO3_Fog_Enable_800FB95C);
}

/** 802F8DA4 PSO3_TCCWindowSelSortBase_Update (18 instructions). */
void port_TCCWindowSelSortBase_Update(CPUState* ctx){
    u32 self=ctx->gpr[3],state=g_u32(ctx,self+TRADESEQ_SAVE_FLAG);
    if(state==0)guest_call(ctx,PSO3_TCCWindowSelSortBase_State_PickField,self);else if(state==1)guest_call(ctx,PSO3_TCCWindowSelSortBase_State_PickValue,self);
}

/** 80198A1C PSO3_TWindowCallBack_Render (18 instructions). */
void port_TWindowCallBack_Render(CPUState* ctx){
    u32 self=ctx->gpr[3],params=guest_call(ctx,PSO3_TWindow_BuildDrawParams_Thunk,self),method=g_u32(ctx,self+WINDOW_ONDRAW_CALLBACK);
    ctx->gpr[4]=params;ctx->gpr[12]=method;if(method)guest_call(ctx,method,self,params);
}

/** 8016B818 PSO3_TWindow_GetEntry_Thunk2 (18 instructions). */
void port_TWindow_GetEntry_Thunk2(CPUState* ctx){
    u32 self=ctx->gpr[3];s32 index=g_s16(ctx,self+WINDOW_ENTRY_INDEX);
    if(index<0||index>=g_s16(ctx,self+WINDOW_ENTRY_COUNT))ctx->gpr[3]=0;
    else guest_call(ctx,PSO3_TWindowBase_GetEntry,self,(u32)index);
}

/** 8015DD40 PSO3_TWindowInputNumber_Pad_PressedRepeat (18 instructions). */
void port_TWindowInputNumber_Pad_PressedRepeat(CPUState* ctx){
    u32 self=ctx->gpr[3],mask=ctx->gpr[4];
    ctx->gpr[3]=(g_u16(ctx,self+INPUTNUM_FLAGS)&0x20)?0:guest_call(ctx,PSO3_Pad_IsPressedRepeat,G_PAD_RECORD_COPY,mask,6,1);
}

static void add_group2_item25(CPUState* ctx,u32 function,u32 flags){
    u32 self=ctx->gpr[3],id=ctx->gpr[4],text=guest_call(ctx,PSO3_Text_GetGroup2,id);
    guest_call(ctx,function,self,text,flags,id);
}
/** 80199220 PSO3_TWindow_AddItemFromGroup2A (18 instructions). */
void port_TWindow_AddItemFromGroup2A(CPUState* ctx){add_group2_item25(ctx,PSO3_TWindow_AddItem,4);}
/** 80199190 PSO3_TWindow_AddItemDisabledFromGroup2 (18 instructions). */
void port_TWindow_AddItemDisabledFromGroup2(CPUState* ctx){add_group2_item25(ctx,PSO3_TWindow_AddItemDisabled,4);}
/** 801991D8 PSO3_TWindow_AddItemFromGroup2B (18 instructions). */
void port_TWindow_AddItemFromGroup2B(CPUState* ctx){add_group2_item25(ctx,PSO3_TWindow_AddItem,0x34);}

/** 801943F4 PSO3_TWindowSub_SetBothFlag19 (18 instructions). */
void port_TWindowSub_SetBothFlag19(CPUState* ctx){
    u32 self=ctx->gpr[3],child=g_u32(ctx,self+WINDOW_CHILD_A);ctx->gpr[3]=child;
    if(child)guest_call(ctx,PSO3_TWindow_SetFlag30Bit19,child);
    child=g_u32(ctx,self+WINDOW_CHILD_B);ctx->gpr[3]=child;if(child)guest_call(ctx,PSO3_TWindow_SetFlag30Bit19,child);
}

/** 800D0AA4 PSO3_TObjPlayer_PlaySeOnMotionFrame (18 instructions). */
void port_TObjPlayer_PlaySeOnMotionFrame(CPUState* ctx){
    u32 self=ctx->gpr[3];if(guest_call(ctx,PSO3_TObjMotion_FrameCrossed_Thunk,self)){
        u32 id=guest_call(ctx,PSO3_Mode_GetClassIdByVariant,self);guest_call(ctx,PSO3_TObjPlayer_PlaySeIfInScene,self,id);
    }
}

/** 800A0504 PSO3_TObjMotion_FrameCrossed (21 instructions). */
void port_TObjMotion_FrameCrossed(CPUState* ctx){
    u32 self=ctx->gpr[3],flags=g_u32(ctx,self+MOTION_FLAGS);double start=ctx->fpr[1];
    if(((flags&4)&&!(flags&1))||g_s16(ctx,self+MOTION_STATE_A)!=g_s16(ctx,self+MOTION_STATE_B)){ctx->gpr[3]=0;return;}
    double frame=g_f32(ctx,self+MOTION_FRAME);float end=(float)(start+(double)g_f32(ctx,self+MOTION_FRAME_STEP));
    ctx->gpr[3]=start<frame&&frame<=(double)end;
}

/** 801622F0 PSO3_TSpriteWidget_Dtor (22 instructions). */
void port_TSpriteWidget_Dtor(CPUState* ctx){
    u32 self=ctx->gpr[3],destroy=ctx->gpr[4];if(self){
        g_w32(ctx,self+8,G_VTABLE_TSPRITEWIDGET);guest_call(ctx,PSO3_TUIWidgetBase_Dtor,self,0);
        if((s16)destroy>0)guest_call(ctx,PSO3_SysFree_8002C634,self);
    }
    ctx->gpr[3]=self;
}

/** 8019572C PSO3_PlyMotionSet_GetMotionCount (24 instructions). */
void port_PlyMotionSet_GetMotionCount(CPUState* ctx){
    u32 mode=guest_call(ctx,PSO3_PlyMotionSet_GetMode);ctx->gpr[3]=mode==0?0x38:mode==1?0x10:mode==2?6:0;
}

/** 801DA09C PSO3_SubCmd_ValidateAndGetMotionCountA (29 instructions). */
void port_SubCmd_ValidateAndGetMotionCountA(CPUState* ctx){
    u32 command=ctx->gpr[3];if(!guest_call(ctx,PSO3_SubCmd_ValidateFieldObjTarget,command)){ctx->gpr[3]=0;return;}
    s32 index=g_s16(ctx,command+SUBCMD_MOTION_INDEX);u32 special=guest_call(ctx,PSO3_TObjPlayer_IsMinusOne,(u32)index);
    if(!special&&g_s16(ctx,command+SUBCMD_MOTION_INDEX)<0){ctx->gpr[3]=0;return;}
    s32 count=(s32)guest_call(ctx,PSO3_PlyMotionSet_GetMotionCount);ctx->gpr[3]=g_s16(ctx,command+SUBCMD_MOTION_INDEX)<count;
}
