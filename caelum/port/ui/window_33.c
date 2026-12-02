/* Batch33: window update/close chains, create defaults, small list scans and scroll/sentence helpers. */
#include "port.h"

/* Field offsets of the window objects used in this file. */
enum {
    WINDOW_TIMER = 0x22,          /* u16: open/close timer */
    WINREF_MENU = 0x24,           /* u32: the menu the window reference points at (0 = none) */
    EFFECTLIGHT_FRAMES = 0x26,    /* s16: frames the effect light has lived */
    WINDOW_FLAGS = 0x30,          /* u32: low 3 bits open state, bit 0x10 closing */
    INPUTNUM_WIDTH = 0x3C,        /* f32: width the digits are laid out in */
    WS_STRING_CHILDREN = 0x64,    /* u32[]: child string objects, indexed by slot */
    SCROLLLIST_POSITION = 0x6C,   /* s32: current selection position */
    SCROLLLIST_MOVED = 0x90,      /* u32: set to 1 when the position moved */
    WINDOW_SELECTED = 0x78,       /* s16: current selection */
    WINDOW_SELECTED_SAVED = 0x7C, /* s16: remembered selection */
    WINDOW_SELECTED_ARG = 0x80,   /* u32: argument of the remembered selection */
    SHOPWIN_VTABLE = 0x18,        /* u32: table of virtual slots */
    SHOPWIN_UPDATE_SLOT = 0x2C,   /* offset of the virtual update slot in that table */
    LIST_COUNT = 0xC8             /* u32: number of s16 entries in the list */
};
/* Sentence object (TWindowDD): two u16 words, eight u16 slots from +4, then two u32 words. */
enum { SENTENCE_SLOTS = 4, SENTENCE_WORD14 = 0x14, SENTENCE_WORD18 = 0x18 };
/* Stride and offsets of the float pairs written by Ui_FillEightPairs. */
enum { PAIRS_DST_STRIDE = 0x18, PAIRS_DST_X = 0xC, PAIRS_DST_Y = 0x10 };

#define WINDOW_OPEN_STATE_MASK 0xFFFFFFF8u /* clears the low 3 state bits */
#define WINDOW_FLAG_CLOSING 0x10           /* set once the window began closing */
#define SE_CONFIRM 0x51424                 /* confirm sound effect id */
#define GLOBAL_WINDOW_OFS (-0x4194)        /* small-data slot: pointer to the global window */
#define SHOP_GATE_OFS (-0x596C)            /* small-data slot: when non-zero the shop update is skipped */
#define WS_STRING_ARG_R2_OFS 0x4DB0        /* r2 - this: u32 argument passed to String_ResetPosAndSet54 */
#define COMCARD_LAYOUT_WIDGET 0x8E         /* layout widget of the com card window */
#define MESSAGE_LINE_FLAGS 0x502           /* flags of the added message line */
#define FILL_PAIRS_TABLE G_TEXTTBL_MATRICES       /* float pair tables, 0x40 bytes per index */
#define SUB_OUTSIDE_LIST G_SUB_OUTSIDE_LIST       /* -1 terminated u32 list: 0, 15, 18 */
void port_TWindowThunkB_Update(CPUState* ctx){u32 self=ctx->gpr[3];guest_call(ctx,PSO3_TWindow_Thunk150ebc);guest_call(ctx,PSO3_Window_AnimateRectStep,self);}

/** 80153570 PSO3_Window_Create16d8b0_Default (13 instructions). Arguments shift up; index0, flags0. */
void port_Window_Create16d8b0_Default(CPUState* ctx){
    /* shift the arguments up one place and pass index 0, flags 0 */
    ctx->gpr[6]=ctx->gpr[5];ctx->gpr[5]=ctx->gpr[4];ctx->gpr[4]=0;ctx->gpr[7]=0;ctx->gpr[8]=0;guest_call(ctx,PSO3_TWindow_GetEntryThunk);
}

/** 80194768 PSO3_WindowRef_GetCurrentEntry (13 instructions). -1 without a menu. */
void port_WindowRef_GetCurrentEntry(CPUState* ctx){u32 m=g_u32(ctx,ctx->gpr[3]+WINREF_MENU);if(m)guest_call(ctx,PSO3_Window_GetCurrentEntry,m);else ctx->gpr[3]=0xFFFFFFFFu;}

/** 8014EA24 PSO3_TWindow_ResetOpenState (13 instructions). Clears the low3 state bits and the timer. */
void port_TWindow_ResetOpenState(CPUState* ctx){
    /* clear the open-state bits and the timer, then set the flag on the object */
    u32 self=ctx->gpr[3],f=g_u32(ctx,self+WINDOW_FLAGS)&WINDOW_OPEN_STATE_MASK;g_w32(ctx,self+WINDOW_FLAGS,f);g_w16(ctx,self+WINDOW_TIMER,0);
    ctx->gpr[0]=0;ctx->gpr[4]=f;guest_call(ctx,PSO3_UIObject_SetFlag0x10_80018538);
}

/** 80153508 PSO3_Window_Create16d8b0_Flag1 (13 instructions). */
void port_Window_Create16d8b0_Flag1(CPUState* ctx){
    ctx->gpr[6]=ctx->gpr[5];ctx->gpr[5]=ctx->gpr[4];ctx->gpr[4]=0;ctx->gpr[7]=1;ctx->gpr[8]=0;guest_call(ctx,PSO3_TWindow_GetEntryThunk);
}

/** 801C9824 PSO3_TWindowDD_PlayConfirmSE (13 instructions). Sound 0x51424. */
void port_TWindowDD_PlayConfirmSE(CPUState* ctx){guest_call(ctx,PSO3_SE_Play_80130608,SE_CONFIRM,0,0,0);}

/** 802A9ACC PSO3_UI_CloseWindow4194 (13 instructions). Closes and forgets the global window. */
void port_UI_CloseWindow4194(CPUState* ctx){
    /* nothing to do without a global window; otherwise close it and forget it */
    u32 w=g_u32(ctx,SMALL_DATA(GLOBAL_WINDOW_OFS));ctx->gpr[3]=w;if(!w)return;
    guest_call(ctx,PSO3_Window_Close,w);ctx->gpr[0]=0;g_w32(ctx,SMALL_DATA(GLOBAL_WINDOW_OFS),0);
}

/** 801C377C PSO3_TScrollListWindow_MoveSelection (13 instructions). */
void port_TScrollListWindow_MoveSelection(CPUState* ctx){
    /* move the position by the delta, flag it moved, play the move sound */
    u32 self=ctx->gpr[3],old=g_u32(ctx,self+SCROLLLIST_POSITION),pos=old+ctx->gpr[4];g_w32(ctx,self+SCROLLLIST_POSITION,pos);g_w32(ctx,self+SCROLLLIST_MOVED,1);
    ctx->gpr[0]=1;ctx->gpr[4]=pos;ctx->gpr[5]=old;guest_call(ctx,PSO3_SE_Play_Thunk6);
}

/** 8011BAF4 PSO3_Scene_IsBattleOrSubOutsideList (14 instructions). */
void port_Scene_IsBattleOrSubOutsideList(CPUState* ctx){
    if(guest_call(ctx,PSO3_Scene_IsInBattleStage_8022CDD4)){ctx->gpr[3]=1;return;}
    guest_call(ctx,PSO3_Scene_GetCurrentSub_8011BAB0);guest_call(ctx,PSO3_Scene_IsSubOutsideList);
}

/** 8014ED4C PSO3_TWindow_BuildDrawParams_Thunk (14 instructions). */
void port_TWindow_BuildDrawParams_Thunk(CPUState* ctx){u32 self=ctx->gpr[3],g=guest_call(ctx,PSO3_Global_GetAddr313490);guest_call(ctx,PSO3_TWindow_BuildDrawParams,self,g);}

/** 8012F27C PSO3_TShopWindowBase_Update (14 instructions). Virtual slot0x2C unless the global gate is set. */
void port_TShopWindowBase_Update(CPUState* ctx){
    /* skip while the gate is set, else call the virtual update slot */
    u32 gate=g_u32(ctx,SMALL_DATA(SHOP_GATE_OFS));ctx->gpr[0]=gate;if(gate)return;
    u32 fn=g_u32(ctx,g_u32(ctx,ctx->gpr[3]+SHOPWIN_VTABLE)+SHOPWIN_UPDATE_SLOT);ctx->gpr[12]=fn;ctx->ctr=fn;guest_call(ctx,fn);
}

/** 801CA01C PSO3_Ui_FillEightPairs (14 instructions). Eight float pairs from 804D5940[index] into a0x18 stride. */
void port_Ui_FillEightPairs(CPUState* ctx){
    /* copy eight float pairs of table entry idx into every 0x18 bytes of the destination */
    u32 dst=ctx->gpr[3],idx=ctx->gpr[4],src=FILL_PAIRS_TABLE+(idx<<6);
    for(u32 i=0;i<8;++i,src+=8,dst+=PAIRS_DST_STRIDE){g_w32(ctx,dst+PAIRS_DST_X,g_u32(ctx,src));g_w32(ctx,dst+PAIRS_DST_Y,g_u32(ctx,src+4));}
    f64 last=g_f32(ctx,src-4);ctx->fpr[0]=last;ctx->ps1[0]=last;
    ctx->gpr[0]=8;ctx->gpr[3]=dst;ctx->gpr[4]=src;ctx->gpr[5]=0x804D0000u;ctx->gpr[6]=idx<<6;ctx->ctr=0;
}

/** 8014EA58 PSO3_Window_Close (14 instructions). Begin close, then flag0x10. */
void port_Window_Close(CPUState* ctx){
    u32 self=ctx->gpr[3];guest_call(ctx,PSO3_Window_BeginClose);u32 f=g_u32(ctx,self+WINDOW_FLAGS)|WINDOW_FLAG_CLOSING;g_w32(ctx,self+WINDOW_FLAGS,f);ctx->gpr[0]=f;
}

/** 80199038 PSO3_TWindowEffectLight_Update (14 instructions). Deletes itself after 8 frames. */
void port_TWindowEffectLight_Update(CPUState* ctx){
    u32 self=ctx->gpr[3],t=(u32)g_s16(ctx,self+EFFECTLIGHT_FRAMES)+1;g_w16(ctx,self+EFFECTLIGHT_FRAMES,t);ctx->gpr[4]=t;
    s32 n=(s16)t;ctx->gpr[0]=(u32)n;if(n>=8)guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74);
}

/** 801751E0 PSO3_UiLayout_GetWidgetPos_Thunk2 (14 instructions). Com card window at layout widget0x8E. */
void port_UiLayout_GetWidgetPos_Thunk2(CPUState* ctx){u32 slot=ctx->gpr[3],pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,COMCARD_LAYOUT_WIDGET);guest_call(ctx,PSO3_TWindowComCard_CreateForSlot,pos,slot);}

/** 8016D164 PSO3_TWindow_SelectedEntryArg_Thunk (14 instructions). Remembers the selection and its argument. */
void port_TWindow_SelectedEntryArg_Thunk(CPUState* ctx){
    u32 self=ctx->gpr[3],sel=(u32)g_s16(ctx,self+WINDOW_SELECTED);g_w16(ctx,self+WINDOW_SELECTED_SAVED,sel);ctx->gpr[0]=sel;
    g_w32(ctx,self+WINDOW_SELECTED_ARG,guest_call(ctx,PSO3_TWindow_SelectedEntryArg));
}

/** 801708E4 PSO3_TWindowMessageLog_AddAndClamp (14 instructions). Line flags0x502. */
void port_TWindowMessageLog_AddAndClamp(CPUState* ctx){u32 self=ctx->gpr[3];ctx->gpr[5]=MESSAGE_LINE_FLAGS;guest_call(ctx,PSO3_TWindow_AddLine);guest_call(ctx,PSO3_TWindowMessageLog_ClampScrollWithEntry,self);}

/** 801CA4F8 PSO3_TWindowDD_Sentence_Clear (14 instructions). Two zero halves, eight -1 word slots, two zero words. */
void port_TWindowDD_Sentence_Clear(CPUState* ctx){
    u32 s=ctx->gpr[3];g_w16(ctx,s+2,0);g_w16(ctx,s,0);for(u32 i=0;i<8;++i)g_w16(ctx,s+SENTENCE_SLOTS+i*2,0xFFFF);
    g_w32(ctx,s+SENTENCE_WORD14,0);g_w32(ctx,s+SENTENCE_WORD18,0);ctx->gpr[0]=0;ctx->gpr[4]=0xFFFFFFFFu;ctx->gpr[5]=0x10;ctx->ctr=0;
}

/** 80289AEC PSO3_TCDeckEdit_SubMenu_SelectChara_GetCharaAtScrollDir (14 instructions). Direction3 -> slot5, else3. */
void port_TCDeckEdit_SubMenu_SelectChara_GetCharaAtScrollDir(CPUState* ctx){ctx->gpr[4]=(s32)ctx->gpr[4]==3?5:3;guest_call(ctx,PSO3_TCDeckEdit_SelectChara_GetVisible);}

/** 801C24C4 PSO3_TWindowDD_WS_ScrollBar_Create (14 instructions). */
void port_TWindowDD_WS_ScrollBar_Create(CPUState* ctx){u32 p=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x74);if(p)p=guest_call(ctx,PSO3_TWindowDD_WS_ScrollBar_Ctor);ctx->gpr[0]=p;ctx->gpr[3]=p;}

/** 801C95B8 PSO3_Ui_ApplyTwoB (14 instructions). */
void port_Ui_ApplyTwoB(CPUState* ctx){u32 o=ctx->gpr[4];guest_call(ctx,PSO3_Object_Set64Set90,o);guest_call(ctx,PSO3_Object_Clear68,o);}

/** 801C95F0 PSO3_Ui_ApplyTwo (14 instructions). */
void port_Ui_ApplyTwo(CPUState* ctx){u32 o=ctx->gpr[4];guest_call(ctx,PSO3_Object_Set64Set90,o);guest_call(ctx,PSO3_Object_Set68Two,o);}

/** 8015D41C PSO3_TWindowInputNumber_LayoutDigitsThunk (14 instructions). Stores f1 as the width. */
void port_TWindowInputNumber_LayoutDigitsThunk(CPUState* ctx){
    u32 self=ctx->gpr[3];union{float f;u32 u;}w={(float)ctx->fpr[1]};g_w32(ctx,self+INPUTNUM_WIDTH,w.u);
    guest_call(ctx,PSO3_TWindow_SyncRectFromTarget_8014E8F0);guest_call(ctx,PSO3_TWindowInputNumber_LayoutDigits,self);
}

/** 8017823C PSO3_Window_GetCurrentEntry_Thunk (14 instructions). */
void port_Window_GetCurrentEntry_Thunk(CPUState* ctx){u32 self=ctx->gpr[3],e=guest_call(ctx,PSO3_Window_GetCurrentEntry);guest_call(ctx,PSO3_Object_SetHalf7e,self,(u32)(s32)(s16)e);}

/** 801C9510 PSO3_TWindowDD_WS_String_ResetPosAndSet54_Thunk (14 instructions). */
void port_TWindowDD_WS_String_ResetPosAndSet54_Thunk(CPUState* ctx){
    u32 off=ctx->gpr[4]<<2,s=g_u32(ctx,ctx->gpr[3]+off+WS_STRING_CHILDREN);ctx->gpr[0]=off;ctx->gpr[3]=s;
    if(s)guest_call(ctx,PSO3_TWindowDD_WS_String_ResetPosAndSet54,s,g_u32(ctx,GUEST_R2-WS_STRING_ARG_R2_OFS));
}

/** 801C9580 PSO3_Ui_ApplyTwoC (14 instructions). */
void port_Ui_ApplyTwoC(CPUState* ctx){u32 o=ctx->gpr[4];guest_call(ctx,PSO3_Object_Set64Set90,o);guest_call(ctx,PSO3_Object_Set68Two,o);}

/** 8011BAB8 PSO3_Scene_IsSubOutsideList (15 instructions). -1 terminated list at 803F0334. */
void port_Scene_IsSubOutsideList(CPUState* ctx){
    u32 sub=ctx->gpr[3],list=SUB_OUTSIDE_LIST,i=0,v;ctx->gpr[5]=list;
    while((v=g_u32(ctx,list+i))!=0xFFFFFFFFu){i+=4;if(sub==v){ctx->gpr[0]=v;ctx->gpr[4]=i;ctx->gpr[3]=0;return;}}
    ctx->gpr[0]=v;ctx->gpr[4]=i;ctx->gpr[3]=1;
}

/** 80158318 PSO3_TWindowCtrlPlayer_UpdateAll (15 instructions). */
void port_TWindowCtrlPlayer_UpdateAll(CPUState* ctx){u32 self=ctx->gpr[3];guest_call(ctx,PSO3_Window_OpenWithSEForPlayer);guest_call(ctx,PSO3_TWindowMainMenu_SelectEntryForBattle,self);guest_call(ctx,PSO3_Window_OpenWithSEAtLayout,self);}

/** 80183614 PSO3_TWindowMainMenu1P_Update (15 instructions). */
void port_TWindowMainMenu1P_Update(CPUState* ctx){u32 self=ctx->gpr[3];guest_call(ctx,PSO3_TWindowMainMenu1P_UpdateSubmenuNav);guest_call(ctx,PSO3_TWindowMainMenu_Nop_169840_Thunk,self);guest_call(ctx,PSO3_TWindowMainMenu1P_UpdateHighlightAnim,self);}

/** 802C696C PSO3_List_ContainsShort2 (15 instructions). Signed halfword list, count at +0xC8. */
void port_List_ContainsShort2(CPUState* ctx){
    u32 self=ctx->gpr[3],n=g_u32(ctx,self+LIST_COUNT);s32 key=(s16)ctx->gpr[4];ctx->gpr[5]=(u32)key;ctx->gpr[0]=n;ctx->ctr=n;ctx->gpr[4]=0;
    if((s32)n<=0){ctx->gpr[3]=0;return;}
    for(u32 off=0,left=n;;off+=2){s32 v=g_s16(ctx,self+off);ctx->gpr[0]=(u32)v;ctx->gpr[4]=off;
        if(key==v){ctx->ctr=left;ctx->gpr[3]=1;return;}if(--left==0){ctx->gpr[4]=off+2;break;}}
    ctx->ctr=0;ctx->gpr[3]=0;
}
