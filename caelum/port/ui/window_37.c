/* Batch37: word-select dispatch, status/number/shortcut windows, deck-edit character selection and log windows. */
#include "port.h"
static void set_fpr(CPUState* ctx,int r,double v){ctx->fpr[r]=v;ctx->ps1[r]=v;}
static void write_f32(CPUState* ctx,u32 a,double v){union{f32 f;u32 u;}x={(f32)v};g_w32(ctx,a,x.u);}
/* Field offsets (object = guest pointer `self`; all windows share the TObject/TWindow header). */
enum {
    WINDOW_VTABLE      = 0x18,   /* -> the class vtable (set by every ctor / dtor) */
    WINDOW_PLAYER_SLOT = 0x20,   /* s16: the player seat the window belongs to */
    WINDOW_SCROLL      = 0x64    /* ShortCut: owned scroll-bar helper (WinScroll) */
};
/* TWindowDD word-select window */
enum {
    WORDSEL_INDEX      = 0x20,   /* index of the highlighted word in the entry array */
    WORDSEL_LIST_A    = 0x24,   /* ptr[8]: word windows per slot (their first entry holds the word id) */
    WORDSEL_PREVIEW    = 0x70,   /* -> the sentence preview window */
    WORDSEL_HL_MODE    = 0x98,   /* 0 = no pending category word, 1 = one pushed on the sentence stack */
    WORDSEL_HL_LAST    = 0x9C,   /* the word id highlighted last time (skips redundant updates) */
    WORDSEL_PAGE_MODE  = 0xB0,   /* page mode 0..20, index into the page handler table */
    WORDSEL_SENTENCE_A   = 0xC4,   /* word stack of the sentence being built */
    WORDSEL_CATEGORY   = 0xC6    /* s16: category of the chosen word */
};
/* TWindowDeleteCardCtrl */
enum {
    DELCARD_CARD_ID    = 0x20,   /* s16: card id of the entry being deleted */
    DELCARD_PLAYER      = 0x28,   /* player whose battle stats (card counts) are read and written */
    DELCARD_LIST_WIN   = 0x2C,   /* -> the card list window */
    DELCARD_COUNTS     = 0x3C    /* card count list: (card id, count) pairs, 8 bytes each */
};
/* TKeyBoardControl */
enum {
    KBCTRL_FLAGS       = 0x1C,   /* u16: bit 0 = keyboard hidden */
    KBCTRL_PLAYER_SLOT = 0x1E,   /* s16 */
    KBCTRL_KEYBOARD    = 0x24,   /* -> the keyboard object */
    KBCTRL_WINDOW      = 0x28    /* -> the keyboard window */
};
/* more TWindowDD word-select fields (same names as the other files) */
enum {
    WORDSEL_STR_FIELDS = 0x64,   /* ptr[6]: string-field windows */
    WORDSEL_SCROLLBAR  = 0x7C,   /* -> the scroll bar window */
    WSEL_SENTENCE_WIN  = 0x80,   /* -> the sentence window */
    WSEL_CATEGORY      = 0xB4    /* category page the window shows */
};
/* TWindowSubStatusDisp: tables of three pointer-to-member functions, dispatched by a mode byte */
enum {
    STATUSDISP_MODE_OBJ   = 0x68,    /* -> object whose first byte selects the ptmf row */
    STATUSDISP_PTMF_A_INIT = 0x6CC,  /* initial row of table A (copied to STATUSDISP_PTMF_A on first use) */
    STATUSDISP_PTMF_A     = 0x6F0,
    STATUSDISP_PTMF_B_INIT = 0x684,
    STATUSDISP_PTMF_B     = 0x6A8
};
/* TScrollListWindow (same names as the other files) */
enum {
    SCROLLLIST_ITEM_INDEX = 0x6C,    /* index of the cursor item in the whole list */
    SCROLLLIST_CURSOR     = 0x70,    /* cursor row */
    SCROLL_ROW_COUNT      = 0x78,
    SCROLL_VISIBLE_ROWS   = 0x7C
};
/* TCDeckEdit_SubMenu_SelectChara */
enum {
    SELCHARA_CHARA        = 0x20,    /* selected character, -1 = none */
    SELCHARA_LIST_INDEX   = 0x8C     /* list index of the first visible character */
};
/* TWindowInputNumber */
enum {
    INPUTNUM_FLAGS   = 0x64,         /* u16 flags */
    INPUTNUM_MIN     = 0x68,         /* ctor argument: lowest value */
    INPUTNUM_MAX     = 0x6C,         /* ctor argument: highest value (sets the digit count) */
    INPUTNUM_CURRENT = 0x70          /* ctor argument: initial / current value */
};
/* TWindowShortCut */
enum {
    SHORTCUT_PREVIEW_WIN = 0x68,
    SHORTCUT_SYMBOL_WIN  = 0x6C
};
/* TWindowSubShortCut: owned windows */
enum {
    SHORTCUT_LIST_WIN    = 0x2C,
    SHORTCUT_MENU_WIN    = 0x30,
    SHORTCUT_CONFIRM_WIN = 0x34,
    SHORTCUT_INPUT_WIN   = 0x38,
    SHORTCUT_EDIT_WIN    = 0x3C
};
/* TWindowSubCardList: owned windows and the scratch block */
enum {
    CARDLIST_MAIN_MENU = 0x2C,
    CARDLIST_SORT_MENU = 0x30,
    CARDLIST_LIST_WIN  = 0x34,
    CARDLIST_HELP_WIN  = 0x38,
    CARDLIST_DONE_WIN  = 0x3C,
    CARDLIST_SCRATCH   = 0x40        /* embedded block freed on leaving a list */
};
/* more TWindowDeleteCardCtrl fields */
enum {
    DELCARD_STATE     = 0x1C,        /* u8 state */
    DELCARD_CARD      = 0x1E,        /* s16 */
    DELCARD_QTY       = 0x24,        /* chosen quantity */
    DELCARD_MSG_WIN   = 0x30,        /* confirmation / message window */
    DELCARD_QTY_WIN   = 0x34,        /* quantity input window */
    DELCARD_HELP_WIN  = 0x38         /* help card window */
};
/* TWindowGetComCard */
enum {
    GETCOMCARD_TEXT   = 0x1C,        /* message window */
    GETCOMCARD_PROMPT = 0x20         /* yes/no prompt window */
};
/* TWindowKeyBoardSoft */
enum {
    KBSOFT_BLINK = 0x6C,             /* f32 cursor blink value */
    KBSOFT_OWNER = 0x70              /* -> owner object */
};
/* TWindowMessageQuest and the draw-params record (same names as the other files) */
enum {
    MSGQUEST_MODE = 0x94,            /* 0 = bar frame, 1 = dispatch by flag */
    WINDOW_COUNT  = 0x60,            /* animation counter */
    DRAWP_SCALE_X = 0x28,
    DRAWP_SCALE_Y = 0x2C,
    DRAWP_SKIP    = 0x30
};
/* TCDeckEdit main menu */
enum { DECKEDIT_LAYER_LIST = 0xC8 }; /* u32[26] layers */
/* AePackage tables (G_AEPKG_TABLES) */
enum {
    AEPKG_FLAGS   = 0xFC,            /* u32[48]: 1 = layer request pending */
    AEPKG_BUFFERS = 0x1BC,           /* u32[48]: data blocks (SysFree) */
    AEPKG_OBJECTS = 0x27C            /* u32[48]: objects (operator delete) */
};
/* TWindowHelpCard */
enum {
    HELPCARD_X       = 0x1C,         /* f32 */
    HELPCARD_Y       = 0x20,         /* f32 */
    HELPCARD_TABLE_KEY = 0x24,       /* key of Table_GetPointer5; 1 shifts x */
    HELPCARD_DELAY   = 0x28,         /* frames until the shown card follows the wanted one */
    HELPCARD_WANTED  = 0x2C,         /* s16 card id the cursor is on */
    HELPCARD_SHOWN   = 0x2E,         /* s16 card id currently shown */
    HELPCARD_PANEL   = 0x30          /* -> TCardHelpPanel */
};
/* TWindowSubSymbolChat / TWindowSubSymbolChatParts / PartsSet / Fukidasi / DD_WS_String */
enum {
    SYMCHAT_PREVIEW     = 0x30,
    SYMCHAT_PREVIEW_B   = 0x34,
    PARTS_CATEGORY      = 0x76,
    PARTS_INDEX         = 0x77,
    SYMCHAT_CELL_COUNT  = 0x7A,
    SYMCHAT_PTR_ARG8    = 0x80,
    SYMCHAT_PTR_ARG9    = 0x84,
    PARTS_SCROLL        = 0x8C,      /* owned scroll-bar helper (WinScroll) */
    WINDOW_FLAGS        = 0x30,
    PARTSSET_X          = 0x6E,
    PARTSSET_Y          = 0x70,
    PARTSSET_PART       = 0x72,
    PARTSSET_KIND_OUT   = 0x74,
    FUKIDASI_SLOT       = 0x7C,      /* s16 speaker seat */
    FUKIDASI_NAME       = 0x80,      /* own copy of the speaker name */
    FUKIDASI_WIDTH      = 0x84,      /* f32 */
    WSSTR_KIND          = 0x64,
    WSSTR_POS           = 0x68,
    WSSTR_SIZE          = 0x70
};
/* Float constants from the pool (r2 = GUEST_R2) */
#define F32_0_25_R2        (GUEST_R2-0x58A0)   /* f32 0.25 */
#define F32_170_0_R2       (GUEST_R2-0x589C)   /* f32 170.0 */
#define F32_18_0_R2        (GUEST_R2-0x5898)   /* f32 18.0 */
#define F32_40_0_R2        (GUEST_R2-0x5894)   /* f32 40.0 */
#define PREVIEW_RIGHT_EDGE (GUEST_R2-0x4C34)   /* f32 580.0: right limit of the preview line */
#define PREVIEW_MARGIN     (GUEST_R2-0x4C38)   /* f32 10.0 */
#define PREVIEW_ZERO       (GUEST_R2-0x4C30)   /* f32 0.0 */
#define BLINK_DECAY        (GUEST_R2-0x5CB4)   /* f32 0.15: cursor blink decay factor */
#define FADE_FRAMES        (GUEST_R2-0x5B90)   /* f32 7.5: counter divisor of the bar fade */
static f64 i2f37(CPUState* ctx,u32 lo,u32 magic){
    union{u64 u;f64 d;}m={((u64)g_u32(ctx,magic)<<32)|g_u32(ctx,magic+4)},x={((u64)0x43300000u<<32)|lo};return (f32)(x.d-m.d);
}

/** 801C4450 PSO3_WordSelect_HandleCancelPage (45 instructions). Confirm picks the word's category, cancel finishes. */
void port_WordSelect_HandleCancelPage(CPUState* ctx){
    /* refresh the preview; on confirm record the word and its category, else on cancel play the SE and finish */
    u32 self=ctx->gpr[3];guest_call(ctx,PSO3_WordSelect_RefreshPreviewText);
    if(guest_call(ctx,PSO3_TWindowDD_IsConfirmPressed,self)){guest_call(ctx,PSO3_TWindowDD_PlayConfirmSE);u32 i=g_u32(ctx,self+WORDSEL_INDEX);
        u32 w=guest_call(ctx,PSO3_Window_GetEntryShortOrDefault,g_u32(ctx,self+(i<<2)+WORDSEL_LIST_A));g_w16(ctx,self+WORDSEL_CATEGORY,guest_call(ctx,PSO3_IdGroupTable_LookupCategory_Thunk2,self,w));
        g_w32(ctx,self+WSEL_CATEGORY,guest_call(ctx,PSO3_IdGroupTable_LookupCategory_Thunk3,self,(u32)(s32)(s16)w));guest_call(ctx,PSO3_Table_ShiftAndInsert,w);
        ctx->gpr[0]=0;g_w32(ctx,self+0x104,0);guest_call(ctx,PSO3_WordSelect_EnterCategoryPage,self);}
    else if(guest_call(ctx,PSO3_TWindowDD_IsCancelPressed,self)){guest_call(ctx,PSO3_TWindowDD_PlayCancelSE);guest_call(ctx,PSO3_TWindowDD_FinishCancel,self);}
}

/** 8017CE38 PSO3_TWindowSubStatusDisp_DispatchByModeA (45 instructions). */
void port_TWindowSubStatusDisp_DispatchByModeA(CPUState* ctx){
    u32 self=ctx->gpr[3],base=G_BINFO_ENTRY_DESC;
    if(!g_s8(ctx,G_STATUSDISP_PTMF_A_INIT_DONE)){for(u32 i=0;i<9;++i)g_w32(ctx,base+STATUSDISP_PTMF_A+i*4,g_u32(ctx,base+STATUSDISP_PTMF_A_INIT+i*4));ctx->gpr[0]=1;g_w8(ctx,G_STATUSDISP_PTMF_A_INIT_DONE,1);}
    s32 m=(s8)guest_call(ctx,PSO3_Object_GetByte0,g_u32(ctx,self+STATUSDISP_MODE_OBJ));ctx->gpr[4]=(u32)m*0xC;ctx->gpr[0]=base+STATUSDISP_PTMF_A;
    ctx->gpr[12]=base+STATUSDISP_PTMF_A+(u32)m*0xC;ctx->gpr[3]=self;guest_call(ctx,SDK___ptmf_scall);
}

/* TWindowSubSymbolChatParts fields (named in readability round 3). */
enum {
    PARTS_INDEX_COUNT = 0x78,   /* u8 row count = round(cells*0.25); PARTS_INDEX wraps by it */
    PARTS_SCROLL_SIZE = 0x90,   /* -> scroll record, set to the pair (170.0, 18+40*rows) */
};

/** 80180620 PSO3_Window_Compute78From7a (45 instructions). Rounded row count and scroll range from the entry count. */
void port_Window_Compute78From7a(CPUState* ctx){
    u32 self=ctx->gpr[3],sp=port_frame_enter(ctx,0x30);s32 n=g_s16(ctx,self+SYMCHAT_CELL_COUNT);u32 lo=(u32)n^0x80000000u;
    g_w32(ctx,sp+0x10,0x43300000u);g_w32(ctx,sp+0x14,lo);f64 k=g_f32(ctx,F32_0_25_R2);set_fpr(ctx,0,k);
    set_fpr(ctx,1,(f32)(i2f37(ctx,lo,G_F64_INT_BIAS_803F37D0)*k));guest_call(ctx,0x8038473C);
    u64 bits;union{u64 u;f64 d;}x;if(ppc_fctiw(ctx,ctx->fpr[1],true,&bits)){x.u=bits;ctx->fpr[0]=x.d;}else x.d=ctx->fpr[0];
    g_w32(ctx,sp+0x20,0x43300000u);g_w32(ctx,sp+0x18,(u32)(x.u>>32));g_w32(ctx,sp+0x1C,(u32)x.u);g_w8(ctx,self+PARTS_INDEX_COUNT,(u32)x.u);
    g_w32(ctx,sp+8,g_u32(ctx,F32_170_0_R2));s32 b=g_s8(ctx,self+PARTS_INDEX_COUNT);u32 lb=(u32)b^0x80000000u;g_w32(ctx,sp+0x24,lb);
    f64 f1=i2f37(ctx,lb,G_F64_INT_BIAS_803F37D0),f3=g_f32(ctx,F32_40_0_R2),f0=g_f32(ctx,F32_18_0_R2),r;
    if(ppc_fma(ctx,f3,f1,f0,true,false,false,&r))f0=r;set_fpr(ctx,3,f3);set_fpr(ctx,1,f1);set_fpr(ctx,0,f0);write_f32(ctx,sp+0xC,f0);
    ctx->gpr[0]=lb;guest_call(ctx,PSO3_CopyPairOrDefault,g_u32(ctx,self+PARTS_SCROLL_SIZE),sp+8);port_frame_leave(ctx,0x30);
}

/* TWindowInputNumber fields (named in readability round 3). */
enum {
    INNUM_DIGIT = 0x67,   /* s8 index of the selected digit (0 at start) */
    INPUTNUM_BUFFER = 0x74,   /* owned sub-object pointer, null at start */
};

/** 8015DDF8 PSO3_TWindowInputNumber_Ctor (45 instructions). */
void port_TWindowInputNumber_Ctor(CPUState* ctx){
    u32 self=ctx->gpr[3],pos=ctx->gpr[4],lo=ctx->gpr[5],hi=ctx->gpr[6],v=ctx->gpr[7],n=ctx->gpr[8];guest_call(ctx,PSO3_TWindowEntryBase_Ctor,self,G_INPUT_NUMBER_WINDOW_DESC,n,pos);
    g_w32(ctx,self+WINDOW_VTABLE,VTABLE_TWindowInputNumber);g_w32(ctx,self,g_u32(ctx,G_TWINDOWINPUTNUMBER_CLASS_NAME_PTR));g_w16(ctx,self+WINDOW_PLAYER_SLOT,n);g_w16(ctx,self+INPUTNUM_FLAGS,0);g_w8(ctx,self+INNUM_DIGIT,0);
    g_w32(ctx,self+INPUTNUM_MIN,lo);g_w32(ctx,self+INPUTNUM_MAX,hi);g_w32(ctx,self+INPUTNUM_CURRENT,v);g_w32(ctx,self+INPUTNUM_BUFFER,0);
    u32 z=g_u32(ctx,GUEST_R2-0x5F5C);set_fpr(ctx,0,g_f32(ctx,GUEST_R2-0x5F5C));g_w32(ctx,self+0x78,z);g_w32(ctx,self+0x7C,z);
    guest_call(ctx,PSO3_TWindowInputNumber_ComputeDigitCount,self);guest_call(ctx,PSO3_TWindowInputNumber_RefreshDigitEntries,self);guest_call(ctx,PSO3_TWindowInputNumber_LayoutDigits,self);ctx->gpr[3]=self;
}

/* TWindowShortCut fields (named in readability round 3). */
enum {
    SHORTCUT_ID = 0x70,   /* u32 shortcut id (ctor arg a, passed on to SetupEntries) */
    SHORTCUT_PAYLOAD = 0x74,   /* u32 -> payload record (ctor arg b, passed to SetupEntries) */
};

/** 80174130 PSO3_TWindowShortCut_Ctor (45 instructions). */
void port_TWindowShortCut_Ctor(CPUState* ctx){
    u32 self=ctx->gpr[3],pos=ctx->gpr[4],a=ctx->gpr[5],b=ctx->gpr[6];guest_call(ctx,PSO3_TWindowEntryBase_Ctor,self,G_WINDOWSHORTCUT_POS,4,pos);
    g_w32(ctx,self+WINDOW_VTABLE,VTABLE_TWindowShortCut);g_w32(ctx,self,g_u32(ctx,G_TWINDOWSHORTCUT_CLASS_NAME_PTR));
    u32 s=guest_call(ctx,PSO3_SysAlloc_8002C654,0x24);if(s){u32 t=guest_call(ctx,PSO3_Text_GetGroup2,0x64);s=guest_call(ctx,PSO3_WinScroll_Ctor,s,t,(u32)g_s16(ctx,self+WINDOW_PLAYER_SLOT));}
    g_w32(ctx,self+WINDOW_SCROLL,s);g_w32(ctx,self+SHORTCUT_PREVIEW_WIN,0);g_w32(ctx,self+SHORTCUT_SYMBOL_WIN,0);g_w32(ctx,self+SHORTCUT_ID,a);g_w32(ctx,self+SHORTCUT_PAYLOAD,b);
    guest_call(ctx,PSO3_TWindowShortCut_SetupEntries,self,a,b);ctx->gpr[3]=self;
}

/** 8017CEEC PSO3_TWindowSubStatusDisp_DispatchByModeB (45 instructions). */
void port_TWindowSubStatusDisp_DispatchByModeB(CPUState* ctx){
    u32 self=ctx->gpr[3],base=G_BINFO_ENTRY_DESC;
    if(!g_s8(ctx,G_STATUSDISP_PTMF_B_INIT_DONE)){for(u32 i=0;i<9;++i)g_w32(ctx,base+STATUSDISP_PTMF_B+i*4,g_u32(ctx,base+STATUSDISP_PTMF_B_INIT+i*4));ctx->gpr[0]=1;g_w8(ctx,G_STATUSDISP_PTMF_B_INIT_DONE,1);}
    s32 m=(s8)guest_call(ctx,PSO3_Object_GetByte0,g_u32(ctx,self+STATUSDISP_MODE_OBJ));ctx->gpr[4]=(u32)m*0xC;ctx->gpr[0]=base+STATUSDISP_PTMF_B;
    ctx->gpr[12]=base+STATUSDISP_PTMF_B+(u32)m*0xC;ctx->gpr[3]=self;guest_call(ctx,SDK___ptmf_scall);
}

/** 80287908 PSO3_TCDeckEdit_SelectChara_CommitSelection (46 instructions). Centres the wheel on the chosen character. */
void port_TCDeckEdit_SelectChara_CommitSelection(CPUState* ctx){
    u32 self=ctx->gpr[3],total=sc_list_count(ctx),w=guest_call(ctx,PSO3_CardWheel_FindRank,ctx->gpr[4],total),i=guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_WrapListIndex,self,w);
    u32 v=g_u32(ctx,sc_row_addr(ctx,self,i));ctx->gpr[4]=v;if(v==0xFFFFFFFFu)return;if(g_u32(ctx,sc_state_addr(ctx,self,i))&4)return;
    for(u32 k=0;k<total;++k)if(g_u32(ctx,sc_row_addr(ctx,self,k))==v){g_w32(ctx,self+SELCHARA_LIST_INDEX,guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_WrapListIndex,self,k-4));g_w32(ctx,self+SELCHARA_CHARA,guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_GetSelectedChara,self));return;}
}

/** 801C2F5C PSO3_TScrollListWindow_ShouldScrollInsteadOfMove (46 instructions). */
void port_TScrollListWindow_ShouldScrollInsteadOfMove(CPUState* ctx){
    u32 self=ctx->gpr[3];s32 dir=(s32)ctx->gpr[4];if(!guest_call(ctx,PSO3_TScrollListWindow_IsListLongerThanView)){ctx->gpr[3]=0;return;}
    s32 n=(s32)g_u32(ctx,self+SCROLL_VISIBLE_ROWS),half=n/2,p=(s32)g_u32(ctx,self+SCROLLLIST_CURSOR);ctx->gpr[5]=(u32)half;
    if(dir>0){if(p<half){ctx->gpr[3]=0;return;}u32 x=g_u32(ctx,self+SCROLLLIST_ITEM_INDEX)+(u32)(n-p),y=g_u32(ctx,self+SCROLL_ROW_COUNT),t=y^x;
        u32 r=(u32)((s32)t>>1)-(t&y);ctx->gpr[0]=r;ctx->gpr[4]=y;ctx->gpr[3]=r>>31;return;}
    if(p>=half){ctx->gpr[3]=0;return;}u32 r=g_u32(ctx,self+SCROLLLIST_ITEM_INDEX)-(u32)(p+1);ctx->gpr[0]=r>>31;ctx->gpr[3]=(r>>31)^1;
}

/* TAnonVt18489fc8 fields (named in readability round 3). */
enum {
    ANONWIN_WINDOW = 0x1C,   /* owned scroll menu window (39 entries) */
};

/** 8030C36C PSO3_TWindow_BuildScrollMenuWithScrollBottom (46 instructions). The lobby sound-chat menu: 39 entries, plus a pack's extra sounds. */
void port_TWindow_BuildScrollMenuWithScrollBottom(CPUState* ctx){
    u32 self=ctx->gpr[3];guest_call(ctx,PSO3_TObject_Ctor_80134A60);g_w32(ctx,self+WINDOW_VTABLE,0x80489FC8u);
    const u32 rows=0x27+(u32)game_rules_sound_count();   /* + a pack's extra sound-chat sounds (game rules chat_sound) */
    g_w32(ctx,self+ANONWIN_WINDOW,guest_call(ctx,PSO3_TWindowMenu_Create4,G_SCROLLMENU_BOTTOM_WINDOW_VEC2,rows));guest_call(ctx,PSO3_Object_Set74Bit100,g_u32(ctx,self+ANONWIN_WINDOW));
    for(u32 i=0;i<rows;++i){u32 t=i<0x27?guest_call(ctx,PSO3_Text_GetGroup2ViaThunk,i):game_rules_sound_label(ctx,(int)i-0x27);guest_call(ctx,PSO3_TWindow_AddItem,g_u32(ctx,self+ANONWIN_WINDOW),t,0x66,i);}
    guest_call(ctx,PSO3_TWindowBase_SetFlag10,g_u32(ctx,self+ANONWIN_WINDOW));set_fpr(ctx,1,g_f32(ctx,GUEST_R2-0x2C68));set_fpr(ctx,2,g_f32(ctx,GUEST_R2-0x2C64));
    guest_call(ctx,PSO3_TWindow_SetScrollBottom,g_u32(ctx,self+ANONWIN_WINDOW));guest_call(ctx,PSO3_TWindow_LayoutEntriesScroll,g_u32(ctx,self+ANONWIN_WINDOW));
    set_fpr(ctx,1,g_f32(ctx,GUEST_R2-0x2C60));guest_call(ctx,PSO3_TWindowBase_SetPriorityAndReinsert,g_u32(ctx,self+ANONWIN_WINDOW));guest_call(ctx,PSO3_Object_Set74Bit2000,g_u32(ctx,self+ANONWIN_WINDOW));ctx->gpr[3]=self;
}

/** 8016968C PSO3_TWindowKeyBoardSoft_Update (47 instructions). Input handlers while idle, then the cursor blink decay. */
void port_TWindowKeyBoardSoft_Update(CPUState* ctx){
    /* idle: run the five input handlers for the owning player, then decay the cursor blink value at +0x6C */
    u32 self=ctx->gpr[3],c=g_u32(ctx,self+KBSOFT_OWNER);ctx->gpr[0]=c;if(!c)return;
    if(guest_call(ctx,PSO3_TWindow_IsIdleAndNotFlag4)&&!guest_call(ctx,PSO3_Object_Get64HalfBit0B,g_u32(ctx,self+KBSOFT_OWNER))){u32 id=guest_call(ctx,PSO3_Chat_ResolveSenderId,(u32)g_s16(ctx,self+WINDOW_PLAYER_SLOT));
        static const u32 fn[]={PSO3_TWindowKeyBoardSoft_InputSwitchPage,PSO3_TWindowKeyBoardSoft_InputMoveCursor,PSO3_TWindowKeyBoardSoft_InputConfirmKey,PSO3_TWindowKeyBoardSoft_InputToggleTextCursor,PSO3_TWindowKeyBoardSoft_InputCancel};for(int i=0;i<5;++i)guest_call(ctx,fn[i],self,id);}
    guest_call(ctx,PSO3_TWindow_Thunk150ebc,self);guest_call(ctx,PSO3_Window_AnimateRectStep,self);
    f64 a=g_f32(ctx,BLINK_DECAY),b=g_f32(ctx,self+KBSOFT_BLINK),r=b;set_fpr(ctx,1,a);if(ppc_fma(ctx,a,b,b,true,true,true,&r)){}set_fpr(ctx,0,r);write_f32(ctx,self+KBSOFT_BLINK,r);
}

/* TObject fields (named in readability round 3). */
enum {
    TOBJ_VTABLE = 0x18,   /* ptr the object's vtable */
};

/** 801C4DA0 PSO3_TWindowDD_OpenCategory (47 instructions). Original jump table 8046A768 over 21 page modes. */
void port_TWindowDD_OpenCategory(CPUState* ctx){
    /* dispatch on the page mode (above 0x14 = nothing); ctr/r4 mirror the original jump table load */
    static const u32 fn[21]={PSO3_WordSelect_HandleCancelPage,PSO3_WordSelect_PageHandlerE,PSO3_WordSelect_PageHandlerE,PSO3_WordSelect_HandleInput,0,PSO3_WordSelect_PageHandlerF,PSO3_WordSelect_PageHandlerG,PSO3_WordSelect_HandlePageInputD,PSO3_WordSelect_PageHandlerA,PSO3_WordSelect_HandlePageInput,
        PSO3_WordSelect_HandlePageInputA,PSO3_WordSelect_HandlePageInputA,PSO3_WordSelect_HandlePageInputC,PSO3_WordSelect_HandlePageInputB,PSO3_WordSelect_PageHandlerH,PSO3_WordSelect_PageHandlerB,PSO3_WordSelect_HandlePageInputA,PSO3_WordSelect_PageHandlerC,PSO3_WordSelect_PageHandlerD,PSO3_WordSelect_HandlePageInputA,PSO3_WordSelect_PageHandlerI};
    u32 m=g_u32(ctx,ctx->gpr[3]+WORDSEL_PAGE_MODE);ctx->gpr[0]=m;if(m>0x14)return;
    ctx->gpr[4]=G_SWITCHDATA_D_A768;ctx->gpr[0]=g_u32(ctx,G_SWITCHDATA_D_A768+(m<<2));ctx->ctr=ctx->gpr[0];if(fn[m])guest_call(ctx,fn[m]);
}

/* delete the owned object at `field` through its vtable (at +0x18) slot 8 */
static void del37(CPUState* ctx,u32 self,u32 field){
    u32 o=g_u32(ctx,self+field);if(!o)return;u32 fn=g_u32(ctx,g_u32(ctx,o+TOBJ_VTABLE)+8);ctx->gpr[12]=fn;ctx->ctr=fn;guest_call(ctx,fn,o,1);
    ctx->gpr[0]=0;g_w32(ctx,self+field,0);
}

/** 802897F4 PSO3_TCDeckEdit_SubMenu_SelectChara_Dtor (47 instructions). */
void port_TCDeckEdit_SubMenu_SelectChara_Dtor(CPUState* ctx){
    u32 self=ctx->gpr[3],flag=ctx->gpr[4];if(!self)return;g_w32(ctx,self+WINDOW_VTABLE,VTABLE_TCDeckEdit_SubMenu_SelectChara);
    del37(ctx,self,0xC4);guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_DestroyLayersNow,self);del37(ctx,self,0x9C);
    guest_call(ctx,PSO3_TObject_Dtor,self,0);if((s16)flag>0)guest_call(ctx,PSO3_Heap_Free,self);ctx->gpr[3]=self;
}

/** 8015CB1C PSO3_TWindowGetComCard_Dtor (47 instructions). Restores the own presets and the warp state. */
void port_TWindowGetComCard_Dtor(CPUState* ctx){
    u32 self=ctx->gpr[3],flag=ctx->gpr[4];if(!self)return;g_w32(ctx,self+WINDOW_VTABLE,VTABLE_TWindowGetComCard);
    static const u32 f[]={GETCOMCARD_PROMPT,GETCOMCARD_TEXT};for(int i=0;i<2;++i){u32 w=g_u32(ctx,self+f[i]);if(w){guest_call(ctx,PSO3_Window_Close,w);ctx->gpr[0]=0;g_w32(ctx,self+f[i],0);}}
    guest_call(ctx,PSO3_Window_ApplyPreset_ThunkH,g_u32(ctx,G_GAME_HUD_SEAT));guest_call(ctx,PSO3_Window_ApplyPreset_b,g_u32(ctx,G_GAME_HUD_SEAT));
    if(!guest_call(ctx,PSO3_ShortCut_IsActive)){u32 p=guest_call(ctx,PSO3_TObjPlayer_GetBySlot_800D7910,g_u32(ctx,G_GAME_HUD_SEAT));if(p)guest_call(ctx,PSO3_TObjMapWarp_SetAndClearFlags,p);}
    guest_call(ctx,PSO3_TObject_Dtor,self,0);if((s16)flag>0)guest_call(ctx,PSO3_Heap_Free,self);ctx->gpr[3]=self;
}

/* TWindowSubLog fields (named in readability round 3). */
enum {
    SUBLOG_PARENT = 0x20,   /* ptr: parent window (main menu) */
    SUBLOG_PLAYER = 0x1C,   /* u32: player index (ctor arg, main menu +0x60) */
    SUBLOG_LOG_VIEW = 0x24,   /* ptr: log view object (message log window) */
    SUBLOG_CHAT_TEXT = 0x2C,   /* embedded chat text buffer passed to TWindowChat_Ctor */
    SUBLOG_INPUT = 0x28,   /* ptr: chat input widget (TWindowChat) */
};

/** 801798EC PSO3_TWindowSubLog_Ctor (47 instructions). */
void port_TWindowSubLog_Ctor(CPUState* ctx){
    u32 self=ctx->gpr[3],a=ctx->gpr[4],b=ctx->gpr[5];guest_call(ctx,PSO3_TObject_Ctor_80134A60);g_w32(ctx,self+WINDOW_VTABLE,VTABLE_TWindowSubLog);
    g_w32(ctx,self,g_u32(ctx,G_TWINDOWSUBLOG_CLASS_NAME_PTR));g_w32(ctx,self+SUBLOG_PARENT,a);g_w32(ctx,self+SUBLOG_PLAYER,b);
    guest_call(ctx,PSO3_Window_ApplyDefaultPreset,g_u32(ctx,self+SUBLOG_PLAYER));guest_call(ctx,PSO3_Window_BeginCloseViaThunk,g_u32(ctx,self+SUBLOG_PARENT));guest_call(ctx,PSO3_TWindowSubLog_SetFlag4,g_u32(ctx,self+SUBLOG_PARENT));
    g_w32(ctx,self+SUBLOG_LOG_VIEW,guest_call(ctx,PSO3_TWindowMessageLog_Create,G_SUBLOG_VIEW_POS,G_SUBLOG_VIEW_SIZE,g_u32(ctx,self+SUBLOG_PLAYER)));guest_call(ctx,PSO3_TWindow_SetFlag30Bit19,g_u32(ctx,self+SUBLOG_LOG_VIEW));
    u32 p=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x40);if(p)p=guest_call(ctx,PSO3_TWindowChat_Ctor,p,self,self+SUBLOG_CHAT_TEXT);ctx->gpr[0]=p;g_w32(ctx,self+SUBLOG_INPUT,p);
    guest_call(ctx,PSO3_TWindowSubLog_SetFlag200,g_u32(ctx,self+SUBLOG_INPUT));ctx->gpr[3]=self;
}

/** 80171468 PSO3_TWindowMessageQuest_Render (48 instructions). Mode0 fades the bar frame by the counter. */
void port_TWindowMessageQuest_Render(CPUState* ctx){
    /* mode 1 dispatches by flag; mode 0 fades the bar frame by the counter and draws it; then update all parts */
    u32 self=ctx->gpr[3],p=guest_call(ctx,PSO3_TWindow_BuildDrawParamsScrolled);s32 k=(s32)g_u32(ctx,self+MSGQUEST_MODE);ctx->gpr[0]=(u32)k;
    if(k==1)guest_call(ctx,PSO3_TWindow_DispatchByFlag80000,self,p);
    else if(k==0){if((s32)g_u32(ctx,p+DRAWP_SKIP)<0){u32 sp=port_frame_enter(ctx,0x20),lo=g_u32(ctx,self+WINDOW_COUNT)^0x80000000u;g_w32(ctx,sp+8,0x43300000u);g_w32(ctx,sp+0xC,lo);
            f64 f=(f32)(i2f37(ctx,lo,G_F64_S32_MAGIC_MESSAGE_QUEST)/g_f32(ctx,FADE_FRAMES));set_fpr(ctx,0,f);write_f32(ctx,p+DRAWP_SCALE_X,f);g_w32(ctx,p+DRAWP_SCALE_Y,g_u32(ctx,p+DRAWP_SCALE_X));port_frame_leave(ctx,0x20);}
        guest_call(ctx,PSO3_WinBar_DrawFrame,self,p);}
    guest_call(ctx,PSO3_WinParts_UpdateAll,self,self+0x24,p);
}

/** 8017599C PSO3_Window_BuildPlayerListMenuE (48 instructions). Three items at layout widget0x9B. */
void port_Window_BuildPlayerListMenuE(CPUState* ctx){
    u32 t=guest_call(ctx,PSO3_Text_GetGroup2,0x4C),pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0x9B),w=guest_call(ctx,PSO3_TWindowMenu_CreateWithScroll_Thunk,pos,3,t);
    guest_call(ctx,PSO3_TWindow_AddItem,w,guest_call(ctx,PSO3_Text_GetGroup2,0x122),6,0x41);guest_call(ctx,PSO3_TWindow_AddItem,w,guest_call(ctx,PSO3_Text_GetGroup2,0x123),6,0x45);
    guest_call(ctx,PSO3_TWindow_AddItem,w,guest_call(ctx,PSO3_Text_GetGroup2,0x124),6,0x4A);guest_call(ctx,PSO3_TWindowBase_SetFlag10,w);
    set_fpr(ctx,1,g_f32(ctx,GUEST_R2-0x5A28));guest_call(ctx,PSO3_TWindow_SetScrollTop,w);guest_call(ctx,PSO3_TWindow_SetFlag30Bit19,w);ctx->gpr[3]=w;
}

/** 803042D4 PSO3_TWindowDeleteCardCtrl_CreateConfirmDeleteMessage (48 instructions). */
void port_TWindowDeleteCardCtrl_CreateConfirmDeleteMessage(CPUState* ctx){
    u32 self=ctx->gpr[3],rec=guest_call(ctx,PSO3_CardTable_GetRecordById_8023D5C8,(u32)g_s16(ctx,self+DELCARD_CARD_ID));if(!rec){ctx->gpr[3]=0;return;}
    u32 name=guest_call(ctx,PSO3_TCShopTradeSequence_CardRec_GetName),fmt=guest_call(ctx,PSO3_CardTrade_FireEvent,0x26),buf=guest_call(ctx,PSO3_StrBuf_GetBase);
    ctx->cr&=~(1u<<25);guest_call(ctx,SDK_sprintf,buf,fmt,name);
    u32 m=guest_call(ctx,PSO3_TWindowMessageYesNo_Create,self,g_u32(ctx,self+DELCARD_PLAYER)),pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0x66),b=guest_call(ctx,PSO3_StrBuf_GetBase),t=guest_call(ctx,PSO3_Text_GetGroup2,0x4F);
    set_fpr(ctx,1,g_f32(ctx,GUEST_R2-0x2DB0));guest_call(ctx,PSO3_Popup_CreateWithYesNo,m,t,b,pos);guest_call(ctx,PSO3_TWindowSub_SetMenuCursor,m,1);ctx->gpr[3]=m;
}

/** 8008C910 PSO3_TKeyBoardControl_Update (49 instructions). Button0x200 reopens a hidden keyboard; a finished one hides. */
void port_TKeyBoardControl_Update(CPUState* ctx){
    /* hidden: button 0x200 shows the keyboard again; shown: hide it once the keyboard object finished */
    u32 self=ctx->gpr[3],id=guest_call(ctx,PSO3_Chat_ResolveSenderId,(u32)g_s16(ctx,self+KBCTRL_PLAYER_SLOT)),h=g_u16(ctx,self+KBCTRL_FLAGS);ctx->gpr[0]=h&1;
    if(h&1){if(!guest_call(ctx,PSO3_Pad_IsPressed,G_PAD_STATE+id*0x50,0x200))return;g_w16(ctx,self+KBCTRL_FLAGS,g_u16(ctx,self+KBCTRL_FLAGS)&0xFFFE);
        u32 w=g_u32(ctx,self+KBCTRL_KEYBOARD);if(w)guest_call(ctx,PSO3_Object_SetFlag100,w);w=g_u32(ctx,self+KBCTRL_WINDOW);ctx->gpr[3]=w;if(w)guest_call(ctx,PSO3_TWindow_OpenWithSE,w);return;}
    u32 k=g_u32(ctx,self+KBCTRL_KEYBOARD);ctx->gpr[3]=k;if(!k||guest_call(ctx,PSO3_TKeyBoardControl_GetFlag100,k))return;
    g_w16(ctx,self+KBCTRL_FLAGS,g_u16(ctx,self+KBCTRL_FLAGS)|1);u32 w=g_u32(ctx,self+KBCTRL_WINDOW);ctx->gpr[3]=w;if(w)guest_call(ctx,PSO3_Window_BeginClose,w);
}

/** 8027DDB4 PSO3_TCDeckEdit_MainMenu_Dtor (50 instructions). Releases 26 layers and restores the stage BGM. */
void port_TCDeckEdit_MainMenu_Dtor(CPUState* ctx){
    u32 self=ctx->gpr[3],flag=ctx->gpr[4];if(!self)return;g_w32(ctx,self+WINDOW_VTABLE,VTABLE_TCDeckEdit_MainMenu);
    guest_call(ctx,PSO3_Global_ClearBits2,2);guest_call(ctx,PSO3_TCCAeObjDeck_Destroy,self);
    for(u32 k=0;k<=0x19;++k){u32 o=g_u32(ctx,self+DECKEDIT_LAYER_LIST+k*4);if(o){guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,o);g_w32(ctx,self+DECKEDIT_LAYER_LIST+k*4,0);}}
    u32 o=g_u32(ctx,self+0x68C);if(o){guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,o);ctx->gpr[0]=0;g_w32(ctx,self+0x68C,0);}
    guest_call(ctx,PSO3_Battle_GetStageBgmFile);guest_call(ctx,PSO3_BGM_PlayFile_8013125C);guest_call(ctx,PSO3_Global_ClearBits2,4);
    guest_call(ctx,PSO3_TCCMenuSeqBase_Dtor,self,0);if((s16)flag>0)guest_call(ctx,PSO3_Heap_Free,self);ctx->gpr[3]=self;
}

/** 803041A4 PSO3_TWindowDeleteCardCtrl_RemoveCardsFromCollection (50 instructions). */
void port_TWindowDeleteCardCtrl_RemoveCardsFromCollection(CPUState* ctx){
    u32 self=ctx->gpr[3],card=ctx->gpr[4];s32 n=(s32)ctx->gpr[5];u32 s=guest_call(ctx,PSO3_GetBattleStats,g_u32(ctx,self+DELCARD_PLAYER));if(!s)return;
    guest_call(ctx,PSO3_BattleStats_Unscramble);for(s32 k=n;k>0;--k)guest_call(ctx,PSO3_CardCount_Remove,s,card);guest_call(ctx,PSO3_BattleStats_Scramble,s);
    u32 key=(u32)(s32)(s16)card,e=guest_call(ctx,PSO3_List_FindEntryByKey,self+DELCARD_COUNTS,key);if(!e)return;
    g_w32(ctx,e+4,g_u32(ctx,e+4)-(u32)n);if((s32)g_u32(ctx,e+4)<=0)guest_call(ctx,PSO3_List_RemoveByKey,self+DELCARD_COUNTS,key);
    u32 w=g_u32(ctx,self+DELCARD_LIST_WIN);ctx->gpr[3]=w;if(w)guest_call(ctx,PSO3_TWindow_ResetAndClampWithFilter,w,self+DELCARD_COUNTS,0,0,0);
}

/* release the object at `field` with `fn` and forget it */
static void rel37(CPUState* ctx,u32 self,u32 field,u32 fn){u32 o=g_u32(ctx,self+field);if(o){guest_call(ctx,fn,o);ctx->gpr[0]=0;g_w32(ctx,self+field,0);}}

/** 80304924 PSO3_TWindowDeleteCardCtrl_Dtor (51 instructions). */
void port_TWindowDeleteCardCtrl_Dtor(CPUState* ctx){
    u32 self=ctx->gpr[3],flag=ctx->gpr[4];if(!self)return;g_w32(ctx,self+WINDOW_VTABLE,VTABLE_TWindowDeleteCardCtrl);
    guest_call(ctx,PSO3_SysFree_Thunk19,self+DELCARD_COUNTS);guest_call(ctx,PSO3_BattleStats_SyncCardSlots,g_u32(ctx,self+DELCARD_PLAYER));
    rel37(ctx,self,DELCARD_HELP_WIN,PSO3_UIObject_MarkForDelete_Thunk);rel37(ctx,self,DELCARD_QTY_WIN,PSO3_Window_Close);rel37(ctx,self,DELCARD_MSG_WIN,PSO3_UIObject_DeleteWrap);rel37(ctx,self,DELCARD_LIST_WIN,PSO3_Window_Close);
    guest_call(ctx,PSO3_TObject_Dtor,self,0);if((s16)flag>0)guest_call(ctx,PSO3_Heap_Free,self);ctx->gpr[3]=self;
}

/** 80175C4C PSO3_Window_BuildTradePlayerMenu (52 instructions). One item per trade player record (0xD4 stride). */
void port_Window_BuildTradePlayerMenu(CPUState* ctx){
    u32 t=guest_call(ctx,PSO3_Text_GetGroup2,0x8B),pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0x96),w=guest_call(ctx,PSO3_TWindowMenu_CreateWithScroll_Thunk,pos,0x20,t);
    u32 c=guest_call(ctx,PSO3_TradeConfirm_Get);s32 n=(s32)g_u8(ctx,c+1);u32 rec=c+4;for(s32 i=0;i<n;++i,rec+=0xD4)guest_call(ctx,PSO3_TWindow_AddItem,w,rec+4,6,(u32)i);
    if((s16)guest_call(ctx,PSO3_Object_GetSignedHalf76,w)<=0)guest_call(ctx,PSO3_TWindow_AddItemDisabled,w,guest_call(ctx,PSO3_Text_GetGroup2,0xF6),7,0);
    guest_call(ctx,PSO3_TWindowBase_SetFlag10,w);set_fpr(ctx,1,g_f32(ctx,GUEST_R2-0x5A30));set_fpr(ctx,2,g_f32(ctx,GUEST_R2-0x5A1C));guest_call(ctx,PSO3_TWindow_SetScrollBottom,w);
    guest_call(ctx,PSO3_TWindow_SetFlag30Bit19,w);ctx->gpr[3]=w;
}

/* AuctionUi fields (named in readability round 3). */
enum {
    AUCTIONUI_REQUEST_INDEX = 0x30,   /* s16 index of the layer request being started */
    AUCTIONUI_REQUEST_BUFFER = 0x38,   /* u32 data block of the started request (AEPKG_BUFFERS[i]) */
    AUCTIONUI_REQUEST_OBJECT = 0x3C,   /* u32 object of the started request (AEPKG_OBJECTS[i]) */
    AUCTIONUI_VTABLE = 0x18,   /* u32 vtable pointer */
    AUCTIONUI_VT_START_REQUEST = 0x20,   /* vtable slot: starts the layer request (self, layer, base) */
};

/** 802F0D9C PSO3_AuctionUi_EnsureLayers_Thunk (52 instructions). Starts the first pending layer request from 804F67A8. */
void port_AuctionUi_EnsureLayers_Thunk(CPUState* ctx){
    u32 self=ctx->gpr[3],base=G_AEPKG_TABLES;if(g_u32(ctx,self+0x2C)){ctx->gpr[3]=1;return;}
    if(!guest_call(ctx,PSO3_AuctionUi_EnsureLayers)){ctx->gpr[3]=0;return;}
    for(u32 i=0;i<0x30;++i){if(!g_u32(ctx,base+AEPKG_FLAGS+i*4))continue;
        g_w16(ctx,self+AUCTIONUI_REQUEST_INDEX,i);g_w32(ctx,base+AEPKG_FLAGS+i*4,0);g_w32(ctx,self+AUCTIONUI_REQUEST_BUFFER,g_u32(ctx,base+AEPKG_BUFFERS+i*4));g_w32(ctx,self+AUCTIONUI_REQUEST_OBJECT,g_u32(ctx,base+AEPKG_OBJECTS+i*4));
        u32 fn=g_u32(ctx,g_u32(ctx,self+AUCTIONUI_VTABLE)+AUCTIONUI_VT_START_REQUEST);ctx->gpr[12]=fn;ctx->ctr=fn;guest_call(ctx,fn,self,g_u32(ctx,base+i*4),base);ctx->gpr[3]=1;return;}
    ctx->gpr[3]=0;
}

/** 80288A98 PSO3_TCDeckEdit_SubMenu_SelectChara_StateConfirmQuit (52 instructions). */
void port_TCDeckEdit_SubMenu_SelectChara_StateConfirmQuit(CPUState* ctx){
    u32 self=ctx->gpr[3],g=guest_call(ctx,PSO3_TCDeckEdit_GetGlobal42A0);
    if(!g){u32 t=guest_call(ctx,PSO3_Text27_GetOrDefault,0x18);g=guest_call(ctx,PSO3_TCDeckEdit_OpenYesNoPopup,t,0);if(!g){guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_SetState,self,6);return;}}
    if(guest_call(ctx,PSO3_WindowRef_GetFlag2,g)){s32 e=(s32)guest_call(ctx,PSO3_WindowRef_GetCurrentEntry,g);if(e==0)guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_SetState,self,6);else if(e==1)guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_SetState,self,3);guest_call(ctx,PSO3_TCDeckEdit_DeleteGlobal42A0);}
    else if(guest_call(ctx,PSO3_WindowRef_GetFlag4,g)){guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_SetState,self,3);guest_call(ctx,PSO3_TCDeckEdit_DeleteGlobal42A0);}
}

/** 80175A5C PSO3_Window_BuildScrollListMenu (52 instructions). Second item disabled without a room slot. */
void port_Window_BuildScrollListMenu(CPUState* ctx){
    u32 t=guest_call(ctx,PSO3_Text_GetGroup2,0x11D),pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0x98),w=guest_call(ctx,PSO3_TWindowMenu_CreateWithScroll_Thunk,pos,2,t);
    guest_call(ctx,PSO3_TWindow_AddItem,w,guest_call(ctx,PSO3_Text_GetGroup2,0x11F),6,0x3B);u32 ok=guest_call(ctx,PSO3_Lobby_GetRoomSlot_Thunk3);
    guest_call(ctx,ok?PSO3_TWindow_AddItem:PSO3_TWindow_AddItemDisabled,w,guest_call(ctx,PSO3_Text_GetGroup2,0x120),6,0x3F);guest_call(ctx,PSO3_TWindowBase_SetFlag10,w);
    set_fpr(ctx,1,g_f32(ctx,GUEST_R2-0x5A24));guest_call(ctx,PSO3_TWindow_SetScrollTop,w);guest_call(ctx,PSO3_TWindow_SetFlag30Bit19,w);ctx->gpr[3]=w;
}

/** 8017AE48 PSO3_TWindowSubShortCutList_Ctor (52 instructions). Four columns: row = index/4, column = index%4. */
void port_TWindowSubShortCutList_Ctor(CPUState* ctx){
    u32 self=ctx->gpr[3],pos=ctx->gpr[4];s32 x=(s32)ctx->gpr[5],row=x/4,col=x%4;
    guest_call(ctx,PSO3_TWindowAdditionList_Ctor,self,pos,4,(u32)(s32)(s16)g_u32(ctx,G_GAME_HUD_SEAT));g_w32(ctx,self+WINDOW_VTABLE,VTABLE_TWindowSubShortCutList);g_w32(ctx,self,g_u32(ctx,G_TWINDOWSUBSHORTCUTLIST_CLASS_NAME_PTR));
    guest_call(ctx,PSO3_TWindow_CreateHelper84,self,guest_call(ctx,PSO3_Text_GetGroup2,0x5C));u32 p=guest_call(ctx,PSO3_SysAlloc_8002C654,0xC);
    if(p)p=guest_call(ctx,PSO3_Struct_Init4b,p,(u32)(s32)(s8)row,5,g_u32(ctx,G_GAME_HUD_SEAT));ctx->gpr[0]=p;g_w32(ctx,self+0x8C,p);
    guest_call(ctx,PSO3_Object_Set74Bit4B,self);guest_call(ctx,PSO3_ShortCut_RebuildList,self);guest_call(ctx,PSO3_TWindowMenu_IsEntrySelectable_Thunk,self,(u32)(s32)(s16)col);guest_call(ctx,PSO3_TWindow_SetFlag30Bit19,self);ctx->gpr[3]=self;
}

/* WEntry fields (named in readability round 3). */
enum {
    WENTRY_TEXT_W = 0x14,   /* f32 measured text width */
    WENTRY_X = 0xC,   /* f32 entry x offset */
};

/* TWindow fields (named in readability round 3). */
enum {
    WINDOW_DST_H = 0x3C,   /* f32 target rect height */
};

/** 801C9270 PSO3_TWindowDD_UpdatePreview (53 instructions). Builds the phrase and fits the preview line. */
void port_TWindowDD_UpdatePreview(CPUState* ctx){
    /* build the sentence phrase, then keep the preview line inside the right edge (580) and place it */
    u32 self=ctx->gpr[3];guest_call(ctx,PSO3_WordSelect_BuildPhraseDispatch,ctx->gpr[4],g_u32(ctx,G_TEXTTBL_BUF_A),g_u32(ctx,G_GAME_HUD_SEAT)&0xFFFF);
    u32 w=g_u32(ctx,self+WORDSEL_PREVIEW);if(!w)return;u32 e=guest_call(ctx,PSO3_TWindowBase_GetEntry,w,0);if(!e)return;guest_call(ctx,PSO3_TWindowText_MeasureWrapDefault);
    f64 f2=g_f32(ctx,e+WENTRY_TEXT_W),f1=g_f32(ctx,PREVIEW_RIGHT_EDGE),f3=(f32)(g_f32(ctx,PREVIEW_MARGIN)+f2);
    if(f3>f1||f3==f1){write_f32(ctx,e+WENTRY_X,(f32)(f1-f2));f3=f1;}else g_w32(ctx,e+WENTRY_X,g_u32(ctx,PREVIEW_ZERO));
    f64 a=g_f32(ctx,GUEST_R2-0x4C2C),c=g_f32(ctx,GUEST_R2-0x4DA8),lim=g_f32(ctx,PREVIEW_ZERO),r=f3;
    set_fpr(ctx,2,a);set_fpr(ctx,3,f3);set_fpr(ctx,0,lim);if(ppc_fma(ctx,a,c,f3,true,false,false,&r)){}set_fpr(ctx,1,r);write_f32(ctx,w+WINDOW_DST_H,r);
    guest_call(ctx,(f3<lim||f3==lim)?PSO3_Vec2_Copy_Thunk12:PSO3_TWindowDD_WS_String_ResetPosAndSet54,w,g_u32(ctx,GUEST_R2-0x4DB0));
}

/** 801C9AA0 PSO3_TWindowDD_CloseAllWindows (53 instructions). */
void port_TWindowDD_CloseAllWindows(CPUState* ctx){
    u32 self=ctx->gpr[3];rel37(ctx,self,0x84,PSO3_Window_Close);rel37(ctx,self,WSEL_SENTENCE_WIN,PSO3_Window_Close);rel37(ctx,self,WORDSEL_SCROLLBAR,PSO3_Window_Close);
    for(u32 k=0;k<6;++k){u32 o=g_u32(ctx,self+WORDSEL_STR_FIELDS+k*4);if(o){guest_call(ctx,PSO3_Window_Close,o);g_w32(ctx,self+WORDSEL_STR_FIELDS+k*4,0);}}
    for(s32 k=7;k>=0;--k){u32 o=g_u32(ctx,self+WORDSEL_LIST_A+(u32)k*4);if(o){guest_call(ctx,PSO3_Window_Close,o);g_w32(ctx,self+WORDSEL_LIST_A+(u32)k*4,0);}}
}

/** 8017A9F8 PSO3_TWindowSubShortCut_Dtor (53 instructions). */
void port_TWindowSubShortCut_Dtor(CPUState* ctx){
    u32 self=ctx->gpr[3],flag=ctx->gpr[4];if(!self)return;g_w32(ctx,self+WINDOW_VTABLE,VTABLE_TWindowSubShortCut);
    rel37(ctx,self,SHORTCUT_INPUT_WIN,PSO3_UIObject_MarkForDelete_80017B74);rel37(ctx,self,SHORTCUT_CONFIRM_WIN,PSO3_UIObject_DeleteWrap);rel37(ctx,self,SHORTCUT_EDIT_WIN,PSO3_Window_Close);rel37(ctx,self,SHORTCUT_MENU_WIN,PSO3_Window_Close);rel37(ctx,self,SHORTCUT_LIST_WIN,PSO3_Window_Close);
    guest_call(ctx,PSO3_TObject_Dtor,self,0);if((s16)flag>0)guest_call(ctx,PSO3_Heap_Free,self);ctx->gpr[3]=self;
}

/** 803049F0 PSO3_TWindowDeleteCardCtrl_Ctor (53 instructions). Lists every owned card (752 ids), sorted by name. */
void port_TWindowDeleteCardCtrl_Ctor(CPUState* ctx){
    u32 self=ctx->gpr[3],stats=ctx->gpr[5];guest_call(ctx,PSO3_TObject_Ctor_80134A60);g_w32(ctx,self+WINDOW_VTABLE,VTABLE_TWindowDeleteCardCtrl);g_w32(ctx,self,g_u32(ctx,G_TWINDOW_DELETE_CARD_CTRL_VTABLE_PTR));
    g_w8(ctx,self+DELCARD_STATE,0);g_w32(ctx,self+DELCARD_PLAYER,stats);for(u32 o=DELCARD_LIST_WIN;o<=DELCARD_HELP_WIN;o+=4)g_w32(ctx,self+o,0);g_w16(ctx,self+DELCARD_CARD,0xFFFF);g_w16(ctx,self+DELCARD_CARD_ID,0xFFFF);g_w32(ctx,self+DELCARD_QTY,0);
    guest_call(ctx,PSO3_CardCountList_Alloc,self+DELCARD_COUNTS,0x2F0);u32 p=g_u32(ctx,self+DELCARD_COUNTS),s=guest_call(ctx,PSO3_GetBattleStats,g_u32(ctx,self+DELCARD_PLAYER));guest_call(ctx,PSO3_BattleStats_Unscramble);
    for(u32 i=0;i<0x2F0;++i){s32 c=(s32)guest_call(ctx,PSO3_CardCount_Get,s,i);if(c>0){g_w32(ctx,p,i);g_w32(ctx,p+4,(u32)c);p+=8;}}
    guest_call(ctx,PSO3_BattleStats_Scramble,s);guest_call(ctx,PSO3_CardCountList_SortByName,self+DELCARD_COUNTS);ctx->gpr[3]=self;
}

/* TWindow fields (named in readability round 3). */
enum {
    WINDOW_DST_X = 0x34,   /* f32 pair: target x/y the window animates to */
    WINDOW_FRAMES_LEFT = 0x54,   /* s32 frames until the target is reached */
};

/* TWindowChatSymbol fields (named in readability round 3). */
enum {
    SYMWIN_FLAG = 0x68,   /* u32 flag set to 1 for the clipboard preview */
};

/** 8017D380 PSO3_TWindowSubSymbolChat_UpdatePreviewWindow (54 instructions). */
void port_TWindowSubSymbolChat_UpdatePreviewWindow(CPUState* ctx){
    u32 self=ctx->gpr[3];
    if(!guest_call(ctx,PSO3_TWindowMainMenu_GetCounterIfEntry)){u32 w=g_u32(ctx,self+SYMCHAT_PREVIEW_B);if(!w)return;guest_call(ctx,PSO3_Window_Close,w);g_w32(ctx,self+SYMCHAT_PREVIEW_B,0);
        u32 pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0x83);guest_call(ctx,PSO3_Vec2_Copy_8002AE98,g_u32(ctx,self+SYMCHAT_PREVIEW)+WINDOW_DST_X,pos);ctx->gpr[0]=6;g_w32(ctx,g_u32(ctx,self+SYMCHAT_PREVIEW)+WINDOW_FRAMES_LEFT,6);return;}
    if(!g_u32(ctx,self+SYMCHAT_PREVIEW_B)){g_w32(ctx,self+SYMCHAT_PREVIEW_B,guest_call(ctx,PSO3_TWindowSubSymbolChat_CreatePreviewWindow,self,0));u32 s=guest_call(ctx,PSO3_TWindowSubSymbolChat_GetClipboardSymbol);guest_call(ctx,PSO3_TWindowPart_ClearLineTaskAndSetRect_Thunk,g_u32(ctx,self+SYMCHAT_PREVIEW_B),s);
        g_w32(ctx,g_u32(ctx,self+SYMCHAT_PREVIEW_B)+SYMWIN_FLAG,1);u32 pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0x84);guest_call(ctx,PSO3_Vec2_Copy_8002AE98,g_u32(ctx,self+SYMCHAT_PREVIEW)+WINDOW_DST_X,pos);g_w32(ctx,g_u32(ctx,self+SYMCHAT_PREVIEW)+WINDOW_FRAMES_LEFT,6);}
    guest_call(ctx,PSO3_TWindowPart_ClearLineTaskAndSetRect,g_u32(ctx,self+SYMCHAT_PREVIEW_B));
}

/* TWindowSubSymbolChatParts fields (named in readability round 3). */
enum {
    SYMCHATPARTS_FLAGS = 0x74,   /* u8 flags, bit 0 = a part was chosen */
};

/** 80181770 PSO3_TWindowSubSymbolChatParts_Ctor (54 instructions). */
void port_TWindowSubSymbolChatParts_Ctor(CPUState* ctx){
    u32 self=ctx->gpr[3],pos=ctx->gpr[4],a=ctx->gpr[5],b=ctx->gpr[6],sp=port_frame_enter(ctx,0x20);guest_call(ctx,PSO3_TWindowAdditionEx_Ctor,self,G_SYMBOLCHATPARTS_POS,4,pos);
    g_w32(ctx,self+WINDOW_VTABLE,VTABLE_TWindowSubSymbolChatParts);g_w32(ctx,self,g_u32(ctx,G_TWINDOWSUBSYMBOLCHATPARTS_CLASS_NAME_PTR));g_w8(ctx,self+SYMCHATPARTS_FLAGS,0);g_w8(ctx,self+PARTS_CATEGORY,0);g_w8(ctx,self+PARTS_INDEX,0);g_w16(ctx,self+SYMCHAT_CELL_COUNT,0);
    g_w32(ctx,self+SYMCHAT_PTR_ARG8,a);g_w32(ctx,self+SYMCHAT_PTR_ARG9,b);u32 s=guest_call(ctx,PSO3_SysAlloc_8002C654,0x24);
    if(s){u32 t=guest_call(ctx,PSO3_Text_GetGroup2,0x62);s=guest_call(ctx,PSO3_WinScroll_Ctor,s,t,(u32)g_s16(ctx,self+WINDOW_PLAYER_SLOT));}g_w32(ctx,self+PARTS_SCROLL,s);
    u32 z=g_u32(ctx,GUEST_R2-0x5884);set_fpr(ctx,0,g_f32(ctx,GUEST_R2-0x5884));g_w32(ctx,sp+8,z);g_w32(ctx,sp+0xC,z);
    u32 p=guest_call(ctx,PSO3_SysAlloc_8002C654,0xC);if(p)p=guest_call(ctx,PSO3_Object_InitAndClear8,p,sp+8);ctx->gpr[0]=p;g_w32(ctx,self+PARTS_SCROLL_SIZE,p);ctx->gpr[3]=self;port_frame_leave(ctx,0x20);
}

/** 802A4DD8 PSO3_TWindowHelpCard_Update (54 instructions). Follows the cursor card after a 10-frame delay. */
void port_TWindowHelpCard_Update(CPUState* ctx){
    u32 self=ctx->gpr[3];f64 x=g_f32(ctx,self+HELPCARD_X);
    if((s32)guest_call(ctx,PSO3_Table_GetPointer5,g_u32(ctx,self+HELPCARD_TABLE_KEY))==1){f64 o=g_f32(ctx,GUEST_R2-0x39F8);set_fpr(ctx,0,x);x=(f32)(o+x);}
    set_fpr(ctx,1,x);set_fpr(ctx,2,g_f32(ctx,self+HELPCARD_Y));guest_call(ctx,PSO3_TWindowHelpCard_SetOffset,g_u32(ctx,self+HELPCARD_PANEL));
    s32 t=(s32)g_u32(ctx,self+HELPCARD_DELAY);if(t>0){ctx->gpr[0]=(u32)(t-1);g_w32(ctx,self+HELPCARD_DELAY,(u32)(t-1));return;}
    s32 cur=g_s16(ctx,self+HELPCARD_SHOWN),want=g_s16(ctx,self+HELPCARD_WANTED);ctx->gpr[0]=(u32)cur;if(cur==want)return;
    g_w16(ctx,self+HELPCARD_SHOWN,(u32)want);u32 rec=guest_call(ctx,PSO3_CardTable_GetRecordById_8023D5C8,(u32)g_s16(ctx,self+HELPCARD_SHOWN));u32 o=guest_call(ctx,PSO3_Object_GetField24IfFlag,g_u32(ctx,self+HELPCARD_PANEL));
    if(rec){guest_call(ctx,PSO3_AeFlags4_ClearE0,o+0x1C);guest_call(ctx,PSO3_TCardHelpPanel_ShowCard,g_u32(ctx,self+HELPCARD_PANEL),(u32)g_s16(ctx,self+HELPCARD_SHOWN));ctx->gpr[0]=0xA;g_w32(ctx,self+HELPCARD_DELAY,0xA);}
    else guest_call(ctx,PSO3_CardObjFlags_Set20_8024F244,o+0x1C);
}

/** 801CBD1C PSO3_TWindowSubInformationBoard_CreateMainMenu (54 instructions). First item only enabled in scene15. */
void port_TWindowSubInformationBoard_CreateMainMenu(CPUState* ctx){
    u32 t=guest_call(ctx,PSO3_Text_GetGroup2,0x4C),pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0xAC),w=guest_call(ctx,PSO3_TWindowMenu_CreateWithScroll_Thunk,pos,2,t);
    u32 lobby=(s32)guest_call(ctx,PSO3_Scene_GetCurrent_8000E9C8)==0xF;guest_call(ctx,lobby?PSO3_TWindow_AddItem:PSO3_TWindow_AddItemDisabled,w,guest_call(ctx,PSO3_Text_GetGroup2,0x147),6,3);
    guest_call(ctx,PSO3_TWindow_AddItem,w,guest_call(ctx,PSO3_Text_GetGroup2,0x148),6,9);guest_call(ctx,PSO3_TWindowBase_SetFlag10,w);set_fpr(ctx,1,g_f32(ctx,GUEST_R2-0x4BD0));
    guest_call(ctx,PSO3_TWindow_SetScrollTop,w);guest_call(ctx,PSO3_TWindow_LayoutEntriesScroll,w);guest_call(ctx,PSO3_TWindow_SetFlag30Bit19,w);ctx->gpr[3]=w;
}

/* release helpers shared by the remaining destructors */
static void dtorend37(CPUState* ctx,u32 self,u32 flag){guest_call(ctx,PSO3_TObject_Dtor,self,0);if((s16)flag>0)guest_call(ctx,PSO3_Heap_Free,self);ctx->gpr[3]=self;}

/* TWindowFukidasi fields (named in readability round 3). */
enum {
    BALLOON_STATE = 0x74,   /* u8 balloon state byte */
    BALLOON_FLAGS78 = 0x78,   /* u16 balloon flag bits */
    BALLOON_INIT_DONE = 0x75,   /* u8 per-bubble state byte (rebuild/init flag) */
    BALLOON_ANCHOR_SLOT = 0x76,   /* u8 anchor slot, 0xFF = none */
    BALLOON_SCALE = 0x88,   /* f32 current scale (ctor stores 0.0 constant) */
    BALLOON_EASED_W = 0x4C,   /* f32 size eased towards SIZE_W */
    BALLOON_EASED_H = 0x50,   /* f32 size eased towards SIZE_H */
};

/** 8015B818 PSO3_TWindowFukidasi_Ctor (54 instructions). Copies the speaker name (max 24) into its own buffer. */
void port_TWindowFukidasi_Ctor(CPUState* ctx){
    u32 self=ctx->gpr[3],slot=ctx->gpr[4],text=ctx->gpr[5],n6=ctx->gpr[6];f64 w=ctx->fpr[1];
    g_w32(ctx,self,g_u32(ctx,G_TWINDOWFUKIDASI_CLASS_NAME_PTR));g_w8(ctx,self+BALLOON_STATE,0);g_w16(ctx,self+BALLOON_FLAGS78,0);g_w8(ctx,self+BALLOON_INIT_DONE,2);g_w8(ctx,self+BALLOON_ANCHOR_SLOT,0xFF);g_w16(ctx,self+FUKIDASI_SLOT,slot);g_w16(ctx,self+WINDOW_PLAYER_SLOT,n6);
    if(text){u32 n=guest_call(ctx,PSO3_strnlen,text,0x18);g_w32(ctx,self+FUKIDASI_NAME,guest_call(ctx,PSO3_OperatorNew_800A5494,n+1));guest_call(ctx,SDK_strncpy,g_u32(ctx,self+FUKIDASI_NAME),text,n+1);}
    else g_w32(ctx,self+FUKIDASI_NAME,0);
    guest_call(ctx,PSO3_TWindowFukidasi_SetPlayerColor,self,slot);u32 z=g_u32(ctx,GUEST_R2-0x6028);set_fpr(ctx,0,g_f32(ctx,GUEST_R2-0x6028));
    g_w32(ctx,self+BALLOON_SCALE,z);write_f32(ctx,self+FUKIDASI_WIDTH,w);g_w32(ctx,self+BALLOON_EASED_W,z);g_w32(ctx,self+BALLOON_EASED_H,z);guest_call(ctx,PSO3_TWindowFukidasi_ClearFlag78_4,self);guest_call(ctx,PSO3_TWindowFukidasi_ClearFlag30_100,self);
}

/** 80176684 PSO3_Window_BuildPlayerListMenuC (54 instructions). Second item only enabled in sub-scene15. */
void port_Window_BuildPlayerListMenuC(CPUState* ctx){
    u32 t=guest_call(ctx,PSO3_Text_GetGroup2,0x4C),pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0x93),w=guest_call(ctx,PSO3_TWindowMenu_CreateWithScroll_Thunk,pos,2,t);
    guest_call(ctx,PSO3_TWindow_AddItem,w,guest_call(ctx,PSO3_Text_GetGroup2,0x8E),6,0x21);u32 ok=(s32)guest_call(ctx,PSO3_Scene_GetCurrentSub_8011BAB0)==0xF;
    guest_call(ctx,ok?PSO3_TWindow_AddItem:PSO3_TWindow_AddItemDisabled,w,guest_call(ctx,PSO3_Text_GetGroup2,0x8F),6,0x25);guest_call(ctx,PSO3_TWindowBase_SetFlag10,w);
    set_fpr(ctx,1,g_f32(ctx,GUEST_R2-0x5A04));guest_call(ctx,PSO3_TWindow_SetScrollTop,w);guest_call(ctx,PSO3_TWindow_LayoutEntriesScroll,w);guest_call(ctx,PSO3_TWindow_SetFlag30Bit19,w);ctx->gpr[3]=w;
}

/* TWindowSubInformationBoard fields (named in readability round 3). */
enum {
    BOARD_REQUEST = 0x40,   /* embedded board data request, released in the dtor */
};

/** 801CC0C4 PSO3_TWindowSubInformationBoard_Dtor (55 instructions). */
void port_TWindowSubInformationBoard_Dtor(CPUState* ctx){
    u32 self=ctx->gpr[3],flag=ctx->gpr[4];if(!self)return;g_w32(ctx,self+WINDOW_VTABLE,VTABLE_TWindowSubInformationBoard);
    rel37(ctx,self,0x3C,PSO3_UIObject_MarkForDelete_80017B74);rel37(ctx,self,0x38,PSO3_UIObject_DeleteWrap);rel37(ctx,self,0x34,PSO3_Window_Close);rel37(ctx,self,0x30,PSO3_Window_Close);rel37(ctx,self,0x2C,PSO3_Window_Close);
    guest_call(ctx,PSO3_TWindowSubInformationBoard_ReleaseBoardOwner,self+BOARD_REQUEST);dtorend37(ctx,self,flag);
}

/** 80305384 PSO3_TWindowSubCardList_Dtor (55 instructions). */
void port_TWindowSubCardList_Dtor(CPUState* ctx){
    u32 self=ctx->gpr[3],flag=ctx->gpr[4];if(!self)return;g_w32(ctx,self+WINDOW_VTABLE,VTABLE_TWindowSubCardList);guest_call(ctx,PSO3_SysFree_Thunk19,self+CARDLIST_SCRATCH);
    rel37(ctx,self,CARDLIST_DONE_WIN,PSO3_Window_Close);rel37(ctx,self,CARDLIST_HELP_WIN,PSO3_UIObject_MarkForDelete_Thunk);rel37(ctx,self,CARDLIST_LIST_WIN,PSO3_Window_Close);rel37(ctx,self,CARDLIST_SORT_MENU,PSO3_Window_Close);rel37(ctx,self,CARDLIST_MAIN_MENU,PSO3_Window_Close);
    dtorend37(ctx,self,flag);
}

/* NetProfile fields (named in readability round 3). */
enum {
    NETPROFILE_NAME_END = 0x18,   /* u8 NUL terminator after the 0x10-char name at +8 */
    NETPROFILE_WORDS = 0x4C,   /* words block copied by Struct_CopyWords */
    NETPROFILE_NETCONFIG = 0x58,   /* embedded 0x60-byte NetConfig (NetConfig_Copy target) */
};

/* NetProfileSrc fields (named in readability round 3). */
enum {
    NETPROFILESRC_SPLIT_TEXT = 0x34,   /* comma-separated text split into four 16-char fields */
    NETPROFILESRC_WORDS = 0x64,   /* words block copied into NETPROFILE_WORDS */
    NETPROFILESRC_NETCONFIG = 0x70,   /* embedded NetConfig copied into NETPROFILE_NETCONFIG */
};

/** 8014D354 PSO3_NetConfig_BuildProfileString (56 instructions). Profile record at 804AC160. */
void port_NetConfig_BuildProfileString(CPUState* ctx){
    u32 src=ctx->gpr[3],b=G_NET_PROFILE_BUFFER;g_w32(ctx,b,g_u32(ctx,src));g_w32(ctx,b+4,0);guest_call(ctx,SDK_memset,b+8,0,0x11);
    guest_call(ctx,SDK_strncpy,b+8,src+4,0x10);g_w8(ctx,b+NETPROFILE_NAME_END,0);guest_call(ctx,PSO3_StrBuf_ResetAndAppend,src+NETPROFILESRC_SPLIT_TEXT);
    static const u32 dst[]={0x19,0x2A,0x2A,0x3B};for(int i=0;i<4;++i){ctx->gpr[4]=b+dst[i];guest_call(ctx,PSO3_Str_SplitComma16);}
    guest_call(ctx,PSO3_Struct_CopyWords,b+NETPROFILE_WORDS,src+NETPROFILESRC_WORDS);guest_call(ctx,PSO3_NetConfig_Copy,b+NETPROFILE_NETCONFIG,src+NETPROFILESRC_NETCONFIG);
}

/** 80298BD8 PSO3_TCShopTradeSequence_St19_GrantSaveBonus (56 instructions). */
void port_TCShopTradeSequence_St19_GrantSaveBonus(CPUState* ctx){
    u32 self=ctx->gpr[3],sp=port_frame_enter(ctx,0x20),c=guest_call(ctx,PSO3_TCShopTradeSequence_FindSaveBonusCard,self,sp+8);
    if((s16)c==-1){guest_call(ctx,PSO3_TShopWindowBase_Set_20,self,0x1B);port_frame_leave(ctx,0x20);return;}
    guest_call(ctx,PSO3_SE_Play_80130608,0x5143C,0,0,0);guest_call(ctx,PSO3_TCShopTradeSequence_GrantRewardCard,self,c,g_u32(ctx,sp+8));
    if(!guest_call(ctx,PSO3_CardTable_GetRecordById_8023D5C8,c)){guest_call(ctx,PSO3_TShopWindowBase_Set_20,self,0x1B);port_frame_leave(ctx,0x20);return;}
    u32 name=guest_call(ctx,PSO3_TCShopTradeSequence_CardRec_GetName),fmt=guest_call(ctx,PSO3_TCShopTradeSequence_GetText,self,0x2A),buf=guest_call(ctx,PSO3_StrBuf_GetBase);
    ctx->cr&=~(1u<<25);guest_call(ctx,SDK_sprintf,buf,fmt,name);guest_call(ctx,PSO3_TCShopTradeSequence_ShowMessage,self,guest_call(ctx,PSO3_StrBuf_GetBase));
    guest_call(ctx,PSO3_TShopWindowBase_Set_20,self,0x1A);port_frame_leave(ctx,0x20);
}

/** 801C9118 PSO3_TWindowDD_UpdateHighlightField (56 instructions). Tracks the highlighted word in the sentence stack. */
void port_TWindowDD_UpdateHighlightField(CPUState* ctx){
    /* track the highlighted word: category words are pushed on / popped from the sentence stack, then redraw the preview */
    u32 self=ctx->gpr[3],i=g_u32(ctx,self+WORDSEL_INDEX),w=guest_call(ctx,PSO3_Window_GetEntryShortOrDefault,g_u32(ctx,self+(i<<2)+WORDSEL_LIST_A));s32 sw=(s16)w;
    if(sw==(s32)g_u32(ctx,self+WORDSEL_HL_LAST))return;s32 m=(s32)g_u32(ctx,self+WORDSEL_HL_MODE);
    if(m==0){if(guest_call(ctx,PSO3_Ui_CheckId2c8,w)){guest_call(ctx,PSO3_Stack_PushShort,self+WORDSEL_SENTENCE_A,w);g_w32(ctx,self+WORDSEL_HL_MODE,1);}else guest_call(ctx,PSO3_Array_StoreTailHalfword,self+WORDSEL_SENTENCE_A,w);}
    else if(m==1){if(guest_call(ctx,PSO3_Ui_CheckId2c8,w))guest_call(ctx,PSO3_Array_StoreTailHalfword,self+WORDSEL_SENTENCE_A,w);else{guest_call(ctx,PSO3_Stack_PopShort2,self+WORDSEL_SENTENCE_A);g_w32(ctx,self+WORDSEL_HL_MODE,0);}}
    guest_call(ctx,PSO3_TWindowDD_UpdatePreview,self,self+WORDSEL_SENTENCE_A);ctx->gpr[0]=(u32)sw;g_w32(ctx,self+WORDSEL_HL_LAST,(u32)sw);
}

/* WEntry fields (named in readability round 3). */
enum {
    WENTRY_Y = 0x10,   /* f32 entry y position */
    WENTRY_COLOR = 0x28,   /* u32 text colour (ARGB) */
};

/* TWindow fields (named in readability round 3). */
enum {
    WIN_REVEAL = 0x60,   /* text reveal counter, 0x01000000 = restart */
};

/** 801C28E0 PSO3_TWindowDD_WS_String_Ctor (56 instructions). */
void port_TWindowDD_WS_String_Ctor(CPUState* ctx){
    u32 self=ctx->gpr[3],pos=ctx->gpr[4],size=ctx->gpr[5],text=ctx->gpr[6],kind=ctx->gpr[7];guest_call(ctx,PSO3_TWindowEntryBase_Ctor,self,G_STRFIELD_PARAMS,4,pos);
    g_w32(ctx,self+WINDOW_VTABLE,VTABLE_TWindowDD_WS_String);g_w32(ctx,self,g_u32(ctx,G_CLASSDESC_TWINDOWDD_WS_STRING));guest_call(ctx,PSO3_Vec2_Copy_8002AE98,self+WSSTR_POS,pos);guest_call(ctx,PSO3_Vec2_Copy_8002AE98,self+WSSTR_SIZE,size);
    g_w32(ctx,self+WSSTR_KIND,kind);u32 e=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,0);
    if(e){guest_call(ctx,PSO3_WEntry_SetText,e,text,0x80);u32 z=g_u32(ctx,GUEST_R2-0x4C6C);set_fpr(ctx,0,g_f32(ctx,GUEST_R2-0x4C6C));g_w32(ctx,e+WENTRY_X,z);g_w32(ctx,e+WENTRY_Y,z);
        guest_call(ctx,PSO3_TWindowText_MeasureWrapDefault,e);guest_call(ctx,PSO3_TWindow_ResetF20,e);}
    u32 k=g_u32(ctx,self+WSSTR_KIND);if(k==1||k==3)g_w32(ctx,e+WENTRY_COLOR,g_u32(ctx,GUEST_R2-0x4CE8));g_w32(ctx,self+WIN_REVEAL,0x01000000u);ctx->gpr[0]=0x01000000u;ctx->gpr[3]=self;
}

/* ItemEquip fields (named in readability round 3). */
enum {
    EQUIP_HEIGHT = 0x10,   /* f32 equipment height (balloon scale source) */
};

/* FieldObj fields (named in readability round 3). */
enum {
    FOBJ_VTABLE = 0x18,   /* u32 vtable pointer of the field object */
};

/** 80154CA4 PSO3_Window_OpenItemInfoForPlayer (56 instructions). Item scale and holder name for a field object. */
void port_Window_OpenItemInfoForPlayer(CPUState* ctx){
    u32 id=ctx->gpr[4],scale=ctx->gpr[5],name=ctx->gpr[6];g_w32(ctx,scale,g_u32(ctx,GUEST_R2-0x6140));g_w32(ctx,name,0);
    u32 o=guest_call(ctx,PSO3_FieldObj_FindById_800B0D30,id);if(o&&(s32)guest_call(ctx,PSO3_Object_Check96Is1,o)!=1)o=0;
    if(guest_call(ctx,PSO3_PlayerBattleCtx_GetIfNotInBattle,id&0xFFFF))g_w32(ctx,name,guest_call(ctx,PSO3_PlayerBattleCtx_GetName));if(!o)return;
    u32 eq=guest_call(ctx,PSO3_ItemEquip_Get2B0,o);if(!eq)g_w32(ctx,scale,g_u32(ctx,GUEST_R2-0x6140));else write_f32(ctx,scale,(f32)(g_f32(ctx,GUEST_R2-0x613C)*g_f32(ctx,eq+EQUIP_HEIGHT)));
    if(!g_u32(ctx,name)&&(id&0xFFFF)<0xC){u32 fn=g_u32(ctx,g_u32(ctx,o+FOBJ_VTABLE)+0x30);ctx->gpr[12]=fn;ctx->ctr=fn;g_w32(ctx,name,guest_call(ctx,fn,o));}
}

/* TWindowCtrl fields (named in readability round 3). */
enum {
    WINCTRL_WIN2_FIRST = 0x88,   /* 4 window slots 0x88..0x94 (speech balloons / chat logs) */
};

/** 80155054 PSO3_Window_CloseIfAlive_Thunk2 (56 instructions). Reactivates a matching chat log instead of opening one. */
void port_Window_CloseIfAlive_Thunk2(CPUState* ctx){
    u32 self=ctx->gpr[3],id=ctx->gpr[4],flags=ctx->gpr[5],text=ctx->gpr[6],a7=ctx->gpr[7];if(!g_u32(ctx,G_WINCTRL_INSTANCE)){ctx->gpr[3]=0;return;}
    if(flags&8)for(u32 i=0;i<4;++i){u32 o=g_u32(ctx,self+WINCTRL_WIN2_FIRST+i*4);if(!o||!guest_call(ctx,PSO3_TObject_IsAliveChain_8013453C,o))continue;
        if((guest_call(ctx,PSO3_Object_GetHalf7c,o)&0xFFFF)!=(id&0xFFFF)||!guest_call(ctx,PSO3_TWindow_CompareEntryText,o,text))continue;guest_call(ctx,PSO3_TWindowChatLog_Activate,o,flags);ctx->gpr[3]=0;return;}
    guest_call(ctx,PSO3_Window_CloseIfAlive,g_u32(ctx,G_WINCTRL_INSTANCE),id,flags,a7);
}

/* Lobby fields (named in readability round 3). */
enum {
    LOBBY_TRADE_DATA = 0x58,   /* -> trade data table (count byte at +1, 0x20-byte records at +4) */
    LOBBY_TRADE_COUNTERS = 0x30,   /* trade counters block handed to List_FindByPair */
};

/** 80175FBC PSO3_Window_BuildQuestListWithScroll (57 instructions). One entry per visible quest record (0x20 stride). */
void port_Window_BuildQuestListWithScroll(CPUState* ctx){
    u32 self=ctx->gpr[3],pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0x94),w=guest_call(ctx,PSO3_TWindowChoiceSetting_Create,pos,G_QUESTLIST_SCROLL_WINDOW_RECT,6);
    guest_call(ctx,PSO3_WinScroll_CreateWithSysAlloc,w,guest_call(ctx,PSO3_QuestList_GetEntry,0x49));u32 t=g_u32(ctx,self+LOBBY_TRADE_DATA),rec=t+4,j=0;s32 n=(s32)g_u8(ctx,t+1);
    for(s32 i=0;i<n;++i,rec+=0x20){if(g_u16(ctx,rec))continue;u32 a=guest_call(ctx,PSO3_List_FindByPair,self,self+LOBBY_TRADE_COUNTERS,j);guest_call(ctx,PSO3_TWindow_CopyEntryStrAllocAlt,w,rec+4,a,g_u16(ctx,rec+2));++j;}
    guest_call(ctx,PSO3_TWindow_GetEntry_Thunk10,w,guest_call(ctx,PSO3_QuestList_GetEntry,0x4A),0);guest_call(ctx,PSO3_Object_Set74Bit4,w);guest_call(ctx,PSO3_TWindow_SetFlag30Bit19,w);ctx->gpr[3]=w;
}

/** 8017A4D8 PSO3_TWindowSubShortCut_CreateEntryActionMenu (58 instructions). */
void port_TWindowSubShortCut_CreateEntryActionMenu(CPUState* ctx){
    u32 a=guest_call(ctx,PSO3_TWindow_SelectedEntryArg,g_u32(ctx,ctx->gpr[3]+SHORTCUT_LIST_WIN)),e=guest_call(ctx,PSO3_GameData_GetEntry54);(void)a;
    u32 t=guest_call(ctx,PSO3_Text_GetGroup2,0x5B),pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0x7C),w=guest_call(ctx,PSO3_TWindowMenu_CreateWithScroll_Thunk,pos,2,t);
    guest_call(ctx,PSO3_TWindow_AddItem,w,guest_call(ctx,PSO3_Text_GetGroup2,0xBA),6,5);u32 has=g_u32(ctx,e);
    guest_call(ctx,has?PSO3_TWindow_AddItem:PSO3_TWindow_AddItemDisabled,w,guest_call(ctx,PSO3_Text_GetGroup2,0x91),6,9);guest_call(ctx,PSO3_TWindowBase_SetFlag10,w);
    set_fpr(ctx,1,g_f32(ctx,GUEST_R2-0x59A0));guest_call(ctx,PSO3_TWindow_SetScrollTop,w);guest_call(ctx,PSO3_TWindow_LayoutEntriesScroll,w);guest_call(ctx,PSO3_TWindow_SetFlag30Bit19,w);ctx->gpr[3]=w;
}

/** 8017E078 PSO3_TWindowSubSymbolChat_CreateSlotMenu (59 instructions). Twelve slots; used ones get flag0x66. */
void port_TWindowSubSymbolChat_CreateSlotMenu(CPUState* ctx){
    u32 self=ctx->gpr[3],t=guest_call(ctx,PSO3_Text_GetGroup2,0x60),pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0x7F),w=guest_call(ctx,PSO3_TWindowMenu_CreateWithScroll_Thunk,pos,0xC,t);
    for(u32 i=0;i<0xC;++i){u32 g=guest_call(ctx,PSO3_GameData_GetEntry58,i),tx=guest_call(ctx,PSO3_Text_GetGroup2_Thunk),st=guest_call(ctx,PSO3_Object_GetStateBits,g);guest_call(ctx,PSO3_TWindow_AddItem,w,tx,st?0x66:0x46,i);}
    guest_call(ctx,PSO3_TWindowBase_SetFlag10,w);set_fpr(ctx,1,g_f32(ctx,GUEST_R2-0x5928));set_fpr(ctx,2,g_f32(ctx,GUEST_R2-0x5924));guest_call(ctx,PSO3_TWindow_SetScrollBottom,w);guest_call(ctx,PSO3_TWindow_LayoutEntriesScroll,w);
    guest_call(ctx,PSO3_TWindowMenu_SetCursorClamped,w,(u32)(s32)(s16)g_u32(ctx,self+WINDOW_PLAYER_SLOT));guest_call(ctx,PSO3_TWindow_SetFlag30Bit19,w);ctx->gpr[3]=w;
}

/* TWindowSubSymbolChatPartsSet fields (named in readability round 3). */
enum {
    PARTSSET_OFFSET_X = 0x90,   /* f32 draw x offset */
    PARTSSET_OFFSET_Y = 0x94,   /* f32 draw y offset */
    PARTSSET_SCALE = 0x98,   /* f32 draw scale */
};

/** 80182404 PSO3_TWindowSubSymbolChatPartsSet_Ctor (59 instructions). */
void port_TWindowSubSymbolChatPartsSet_Ctor(CPUState* ctx){
    u32 self=ctx->gpr[3],set=ctx->gpr[5],a=ctx->gpr[6],b=ctx->gpr[7];ctx->gpr[5]=G_SYMCHAT_PARTSSET_WINDOW_PARAMS;guest_call(ctx,PSO3_TWindowChatSymbol_Ctor);
    g_w32(ctx,self+WINDOW_VTABLE,VTABLE_TWindowSubSymbolChatPartsSet);g_w32(ctx,self,g_u32(ctx,G_TWINDOWSUBSYMBOLCHATPARTSSET_CLASS_NAME_PTR));set_fpr(ctx,1,g_f32(ctx,GUEST_R2-0x5844));guest_call(ctx,PSO3_TWindowBase_SetPriorityAndReinsert,self);
    g_w8(ctx,self+0x6C,0);g_w16(ctx,self+PARTSSET_X,0);g_w16(ctx,self+PARTSSET_Y,0);g_w16(ctx,self+PARTSSET_PART,set);g_w32(ctx,self+PARTSSET_KIND_OUT,0);g_w32(ctx,self+SYMCHAT_PTR_ARG8,a);g_w32(ctx,self+SYMCHAT_PTR_ARG9,b);
    u32 s=guest_call(ctx,PSO3_SysAlloc_8002C654,0x24);if(s){u32 t=guest_call(ctx,PSO3_Text_GetGroup2,0x63);s=guest_call(ctx,PSO3_WinScroll_Ctor,s,t,(u32)g_s16(ctx,self+WINDOW_PLAYER_SLOT));}g_w32(ctx,self+PARTS_SCROLL,s);
    g_w32(ctx,self+PARTSSET_OFFSET_X,g_u32(ctx,GUEST_R2-0x5840));g_w32(ctx,self+PARTSSET_OFFSET_Y,g_u32(ctx,GUEST_R2-0x583C));g_w32(ctx,self+PARTSSET_SCALE,g_u32(ctx,GUEST_R2-0x5838));
    set_fpr(ctx,1,g_f32(ctx,GUEST_R2-0x583C));set_fpr(ctx,0,g_f32(ctx,GUEST_R2-0x5838));g_w32(ctx,self+WINDOW_FLAGS,g_u32(ctx,self+WINDOW_FLAGS)|0x40);
    guest_call(ctx,PSO3_TWindowPart_ClearLineTaskAndSetRect_Thunk,self,guest_call(ctx,PSO3_Global_Get5d70));ctx->gpr[3]=self;
}

/** 80297E00 PSO3_TCShopTradeSequence_FindSaveBonusCard (59 instructions). First memory-card save that grants a bonus card. */
void port_TCShopTradeSequence_FindSaveBonusCard(CPUState* ctx){
    u32 self=ctx->gpr[3],out=ctx->gpr[4],t=G_PTR_STR_PSO_SYSTEM;
    for(u32 i=0;g_s8(ctx,g_u32(ctx,t));++i,t+=8){g_w32(ctx,out,i+0x138A);u32 lo=i<6;
        for(u32 card=0;card<2;++card)if(!guest_call(ctx,PSO3_MemCard_OpenByName,card,g_u32(ctx,t),lo)&&guest_call(ctx,PSO3_GlobalFlag_TestBool_Thunk2,self,(u32)g_s16(ctx,t+4),g_u32(ctx,out))){ctx->gpr[3]=(u32)g_s16(ctx,t+4);return;}}
    g_w32(ctx,out,0);ctx->gpr[0]=0;ctx->gpr[3]=0xFFFFFFFFu;
}

/** 802A0100 PSO3_CardSort_KindMatchesFilter (60 instructions). Kind filter for the card sort window. */
void port_CardSort_KindMatchesFilter(CPUState* ctx){
    s32 k=(s8)ctx->gpr[4],m=(s32)ctx->gpr[5];ctx->gpr[0]=(u32)k;
    if(k==0||k==1){ctx->gpr[3]=0;return;}
    u32 r=m==0?1:m==1?k==2:m==2?k==3:m==3?(k==4||k==6||k==0xE||k==0x18||k==0x10||k==0x1A):m==4?k==5:0;ctx->gpr[3]=r;
}
