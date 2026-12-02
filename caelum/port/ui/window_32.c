/* Batch32: null-checked window thunks, key/value list helpers, menu creation and window updates. */
#include "port.h"

/* Field offsets of the window objects used below (self = r3). */
enum {
    WINDOW_FLAGS         = 0x30,   /* u32 flag bits; 0x80000 selects the scaled panel B draw */
    WINDOW_MENU_ENTRIES  = 0x28,   /* TWindowMenu: -> table of entry pointers */
    WINDOW_MENU_CHILD    = 0x1C,   /* main-menu/window wrapper: -> the wrapped window or menu (null = nothing to do) */
    WINDOW_REF_CHILD     = 0x24,   /* window reference / sub window: -> the referenced window */
    WINDOW_OWNED_CHILD   = 0x20,   /* -> owned child window */
    WINDOW_LINE_CHILD    = 0x28,   /* -> child that receives AddLine */
    WINDOW_KEYBOARD_FIELD = 0x74,  /* TWindowKeyBoardHard: -> the field object */
    WINDOW_CURSOR        = 0x90,   /* s16 cursor index */
    WINDOW_SELECTION     = 0x78,   /* s16 selected index */
    WINDOW_TEXT_CHILD    = 0x20C,  /* -> the text window (null = none) */
    WINDOW_ROW_ID        = 0x30,   /* DrawEntry: row id of the entry in r4 (negative = skipped) */
    WINDOW_ROW_TABLE     = 0x64,   /* DrawEntry: -> text table of the window */
    VSORT_COUNT          = 0x10,   /* VSortList: element count */
    TLOC_RECORD_STRIDE   = 0x124,  /* TLOC record size in bytes */
    TLOC_RECORD_LIST     = 0x5C,   /* offset of the list inside a TLOC record */
    KV_PAIR_SIZE         = 8,      /* {u32 key, u32 value} */
    KV_VALUE             = 4,
    KV_PAIR_COUNT        = 5,      /* fixed 5-entry key/value list */
    KV_LIST_COUNT        = 4,      /* {entries, count} header: count */
    WINDOW_ARG_YESNO_STYLE = 4,    /* CreateYesNo r4 argument */
    WINDOW_ITEM_DISABLED_FLAG = 0x10,        /* AddItem flag: greyed out */
    WINDOW_ITEM_DISABLED_COLOR = 0x909090,   /* low 24 bits of FF909090 (grey) */
};
#define WINDOW_FLAG_SCALED_PANEL 0x80000u /* WINDOW_FLAGS bit: draw scaled panel B instead of the plain bar panel */
#define GAME_SPRITE_CTX_OFFSET (-0x4F50)  /* r13 offset of the global sprite context pointer */
static void child32(CPUState* ctx,u32 off,u32 fn){u32 child=g_u32(ctx,ctx->gpr[3]+off);ctx->gpr[3]=child;if(child)guest_call(ctx,fn);}

/** 8017D1D8 PSO3_Ui_DrawSprite2DAlt_Thunk (11 instructions). Global sprite context at r13-0x4F50. */
void port_Ui_DrawSprite2DAlt_Thunk(CPUState* ctx){u32 p=g_u32(ctx,SMALL_DATA(GAME_SPRITE_CTX_OFFSET));ctx->gpr[3]=p;if(p)guest_call(ctx,PSO3_Ui_DrawSprite2DAlt);}

/** 8016BA0C PSO3_TWindowMenu_IsEntrySelectable (11 instructions). */
void port_TWindowMenu_IsEntrySelectable(CPUState* ctx){
    u32 off=ctx->gpr[4]<<2;ctx->gpr[0]=off;guest_call(ctx,PSO3_TWindowMenu_Entry_IsSelectable,g_u32(ctx,g_u32(ctx,ctx->gpr[3]+WINDOW_MENU_ENTRIES)+off));
}

/** 8016C4BC PSO3_TWindow_AddItemDisabled (11 instructions). Flag0x10, colour FF909090. */
void port_TWindow_AddItemDisabled(CPUState* ctx){ctx->gpr[7]=0xFF000000u|WINDOW_ITEM_DISABLED_COLOR;ctx->gpr[5]|=WINDOW_ITEM_DISABLED_FLAG;guest_call(ctx,PSO3_TWindow_AddItemImpl);}

/** 8016A3C4 PSO3_TWindowMainMenu_RebuildMenuA (11 instructions). Calls BuildMenu only when the wrapped menu exists. */
void port_TWindowMainMenu_RebuildMenuA(CPUState* ctx){u32 w=g_u32(ctx,ctx->gpr[3]+WINDOW_MENU_CHILD);ctx->gpr[0]=w;if(w)guest_call(ctx,PSO3_TWindowMainMenu_BuildMenu);}

/** 8016A398 PSO3_TWindowMainMenu_BeginCloseMenu (11 instructions). */
void port_TWindowMainMenu_BeginCloseMenu(CPUState* ctx){child32(ctx,WINDOW_MENU_CHILD,PSO3_Window_BeginClose);}

/** 8019473C PSO3_TWindowSub_SetMenuCursor (11 instructions). */
void port_TWindowSub_SetMenuCursor(CPUState* ctx){child32(ctx,WINDOW_REF_CHILD,PSO3_TWindowMenu_SetCursorClamped);}

/** 8030C2CC PSO3_TWindowBase_GetFlag2ViaThunk (11 instructions). */
void port_TWindowBase_GetFlag2ViaThunk(CPUState* ctx){guest_call(ctx,PSO3_TWindowBase_GetFlag2,g_u32(ctx,ctx->gpr[3]+WINDOW_MENU_CHILD));}

/** 801670A4 PSO3_TWindowKeyBoardHard_RefreshField (11 instructions). */
void port_TWindowKeyBoardHard_RefreshField(CPUState* ctx){child32(ctx,WINDOW_KEYBOARD_FIELD,PSO3_GameData_TestAnyFlags10x4);}

/** 801946E0 PSO3_WindowRef_SetFlag10 (11 instructions). */
void port_WindowRef_SetFlag10(CPUState* ctx){child32(ctx,WINDOW_REF_CHILD,PSO3_TWindowBase_SetFlag10);}

/** 8008C6A4 PSO3_TWindow_SetFlag30Bit19_Thunk (11 instructions). */
void port_TWindow_SetFlag30Bit19_Thunk(CPUState* ctx){child32(ctx,WINDOW_OWNED_CHILD,PSO3_TWindow_SetFlag30Bit19);}

/** 80025F34 PSO3_List_SetValueByKey (11 instructions). Five {key,value} pairs; first match only. */
void port_List_SetValueByKey(CPUState* ctx){
    u32 p=ctx->gpr[3],key=ctx->gpr[4]&0xFFFF,v=0;ctx->gpr[4]=key;
    for(u32 i=0;i<KV_PAIR_COUNT;++i,p+=KV_PAIR_SIZE){v=g_u32(ctx,p);if(v==key){g_w32(ctx,p+KV_VALUE,ctx->gpr[5]);ctx->gpr[0]=v;ctx->gpr[3]=p;ctx->ctr=KV_PAIR_COUNT-i;return;}}
    ctx->gpr[0]=v;ctx->gpr[3]=p;ctx->ctr=0;
}

/** 80153448 PSO3_TWindow_SetSelection (11 instructions). Cursor and selection halfwords. */
void port_TWindow_SetSelection(CPUState* ctx){u32 self=ctx->gpr[3];g_w16(ctx,self+WINDOW_CURSOR,ctx->gpr[4]);g_w16(ctx,self+WINDOW_SELECTION,ctx->gpr[4]);guest_call(ctx,PSO3_TWindow_PlaySEAndGetEntry,self,0);}

/** 8016B394 PSO3_TWindowMakeTeam_ApplyKeyboardLangHook (11 instructions). */
void port_TWindowMakeTeam_ApplyKeyboardLangHook(CPUState* ctx){child32(ctx,WINDOW_OWNED_CHILD,PSO3_Object_Set66Bit2);}

/** 8016A3F0 PSO3_TWindowMainMenu_RebuildMenuB (11 instructions). */
void port_TWindowMainMenu_RebuildMenuB(CPUState* ctx){u32 w=g_u32(ctx,ctx->gpr[3]+WINDOW_MENU_CHILD);ctx->gpr[0]=w;if(w)guest_call(ctx,PSO3_TWindowMainMenu_BuildMenu);}

/** 8027E370 PSO3_VSortList_QuickSort_Thunk (11 instructions). Sort 0..count-1. */
void port_VSortList_QuickSort_Thunk(CPUState* ctx){u32 self=ctx->gpr[3];guest_call(ctx,PSO3_VSortList_QuickSort,self,0,g_u32(ctx,self+VSORT_COUNT)-1);}

/** 80157E3C PSO3_TWindow_AddLine_Thunk3 (11 instructions). */
void port_TWindow_AddLine_Thunk3(CPUState* ctx){child32(ctx,WINDOW_LINE_CHILD,PSO3_TWindow_AddLine);}

/** 801698C4 PSO3_Window_BeginCloseViaThunk (11 instructions). */
void port_Window_BeginCloseViaThunk(CPUState* ctx){child32(ctx,WINDOW_MENU_CHILD,PSO3_Window_BeginClose);}

/** 801698F0 PSO3_TWindow_OpenWithSEViaThunk (11 instructions). */
void port_TWindow_OpenWithSEViaThunk(CPUState* ctx){child32(ctx,WINDOW_MENU_CHILD,PSO3_TWindow_OpenWithSE);}

/** 8016C754 PSO3_TWindowMenu_CreateYesNo_Thunk (11 instructions). */
void port_TWindowMenu_CreateYesNo_Thunk(CPUState* ctx){ctx->gpr[4]=WINDOW_ARG_YESNO_STYLE;ctx->gpr[5]=0;ctx->gpr[6]=0;guest_call(ctx,PSO3_TWindowMenu_CreateYesNo);}

/** 8009BB1C PSO3_TLOC_ListClear_MarkDone_Thunk2 (12 instructions). Record stride0x124, list at +0x5C. */
void port_TLOC_ListClear_MarkDone_Thunk2(CPUState* ctx){
    u32 base=ctx->gpr[3],off=ctx->gpr[4]*TLOC_RECORD_STRIDE;ctx->gpr[4]=off;ctx->gpr[0]=base;guest_call(ctx,PSO3_TLOC_ListClear_MarkDone_Thunk,base+off+TLOC_RECORD_LIST);
}

/** 80025F60 PSO3_List_Find5ByKey (12 instructions). Value of the first matching key, else 0. */
void port_List_Find5ByKey(CPUState* ctx){
    u32 p=ctx->gpr[3],key=ctx->gpr[4]&0xFFFF,v=0;ctx->gpr[4]=key;
    for(u32 i=0;i<KV_PAIR_COUNT;++i,p+=KV_PAIR_SIZE){v=g_u32(ctx,p);if(v==key){ctx->gpr[0]=v;ctx->gpr[3]=g_u32(ctx,p+KV_VALUE);ctx->ctr=KV_PAIR_COUNT-i;return;}}
    ctx->gpr[0]=v;ctx->gpr[3]=0;ctx->ctr=0;
}

/** 802B603C PSO3_List_FindEntryByKey (12 instructions). {entries,count} header; returns the entry. */
void port_List_FindEntryByKey(CPUState* ctx){
    u32 n=g_u32(ctx,ctx->gpr[3]+KV_LIST_COUNT),p=g_u32(ctx,ctx->gpr[3]),key=ctx->gpr[4];ctx->gpr[0]=n;ctx->ctr=n;
    if((s32)n<=0){ctx->gpr[3]=0;return;}
    for(u32 left=n;;){u32 k=g_u32(ctx,p);ctx->gpr[0]=k;if(key==k){ctx->gpr[3]=p;ctx->ctr=left;return;}p+=KV_PAIR_SIZE;if(--left==0)break;}
    ctx->gpr[3]=0;ctx->ctr=0;
}

/** 80150C7C PSO3_TWindow_DispatchByFlag80000 (13 instructions). Scaled panel B or plain bar panel. */
void port_TWindow_DispatchByFlag80000(CPUState* ctx){u32 f=g_u32(ctx,ctx->gpr[3]+WINDOW_FLAGS)&WINDOW_FLAG_SCALED_PANEL;ctx->gpr[0]=f;guest_call(ctx,f?PSO3_Window_DrawScaledPanelB:PSO3_WinBar_DrawPanel);}

/** 8015835C PSO3_TWindowCtrlPlayer_Update (13 instructions). */
void port_TWindowCtrlPlayer_Update(CPUState* ctx){u32 self=ctx->gpr[3];guest_call(ctx,PSO3_TWindowCtrlPlayer_EmptyStub);guest_call(ctx,PSO3_TWindowCtrlPlayer_UpdateAll,self);}

/** 80198A64 PSO3_TWindowCallBack_Update (13 instructions). */
void port_TWindowCallBack_Update(CPUState* ctx){u32 self=ctx->gpr[3];guest_call(ctx,PSO3_TWindow_Thunk150ebc);guest_call(ctx,PSO3_Window_AnimateRectStep,self);}

/** 801947D0 PSO3_WindowRef_GetFlag2 (13 instructions). */
void port_WindowRef_GetFlag2(CPUState* ctx){child32(ctx,WINDOW_REF_CHILD,PSO3_TWindowBase_GetFlag2);}

/** 8019479C PSO3_WindowRef_GetFlag4 (13 instructions). */
void port_WindowRef_GetFlag4(CPUState* ctx){child32(ctx,WINDOW_REF_CHILD,PSO3_TWindowBase_GetFlag4);}

/** 801C26C8 PSO3_TWindowDD_WS_String_DrawEntry (13 instructions). Rows with a negative id are skipped. */
void port_TWindowDD_WS_String_DrawEntry(CPUState* ctx){
    u32 id=g_u32(ctx,ctx->gpr[4]+WINDOW_ROW_ID);ctx->gpr[0]=id;if((s32)id<0)return;
    f64 x=g_f32(ctx,GUEST_R2-0x4C6C);ctx->gpr[5]=g_u32(ctx,ctx->gpr[3]+WINDOW_ROW_TABLE);ctx->fpr[1]=x;ctx->ps1[1]=x;guest_call(ctx,PSO3_Text_DrawTableRow);
}

/** 8012E4B8 PSO3_TWindowText_AllEntriesFinished_Thunk3 (13 instructions). No text window counts as finished. */
void port_TWindowText_AllEntriesFinished_Thunk3(CPUState* ctx){u32 t=g_u32(ctx,ctx->gpr[3]+WINDOW_TEXT_CHILD);if(t)guest_call(ctx,PSO3_TWindowText_AllEntriesFinished_Thunk,t);else ctx->gpr[3]=1;}

/** 801C1D08 PSO3_TWindowThunkA_Update (13 instructions). */
void port_TWindowThunkA_Update(CPUState* ctx){u32 self=ctx->gpr[3];guest_call(ctx,PSO3_TWindow_Thunk150ebc);guest_call(ctx,PSO3_Window_AnimateRectStep,self);}
