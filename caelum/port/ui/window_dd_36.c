/* Batch36: word-select pages, message/keyboard windows, menu entry loops, deck-edit and shop helpers. */
#include "port.h"
static void set_fpr(CPUState* ctx,int r,double v){ctx->fpr[r]=v;ctx->ps1[r]=v;}
/* TWindowBase layout shared by all windows in this file (offsets from the window object). */
enum {
    WIN_VTABLE_PTR  = 0x18,  /* secondary vtable pointer written by the dtors/ctors */
    WIN_FLAGS       = 0x30,  /* TWindow flag word (bit 1 = text finished/shown) */
    WIN_REVEAL      = 0x60,  /* text reveal counter, 0x01000000 = restart */
    WIN_CUR_ENTRY   = 0x78,  /* s16 selected entry index */
    WIN_ENTRY_COUNT = 0x7A,  /* s16 number of entries */
    /* TWindowMessageLog */
    LOG_CUR_LINE    = 0x8C,  /* newest line index (ring) */
    LOG_LINE_COUNT  = 0x90,  /* number of lines (also used by TWindow_ResetLines) */
    LOG_SCROLL_RANGE = 0x94, /* scroll range object */
    /* TWindowInputNumber */
    INPUTNUM_FLAGS     = 0x64,  /* u16 flags: 0x80 = clamp instead of wrap, 2 = confirmed */
    INPUTNUM_MIN       = 0x68,
    INPUTNUM_MAX       = 0x6C,
    INPUTNUM_CURRENT     = 0x70,
    INNUM_WIDGET    = 0x74,
    INNUM_DIGIT     = 0x67   /* s8 selected digit */
};
/* More object layouts used below (offsets from the object; names are per class). */
enum {
    /* TWindowDD word-select window: stack of up to 8 level windows */
    WSEL_LEVEL         = 0x20,  /* u32 current level (index into the arrays below) */
    WSEL_LEVEL_WINDOWS = 0x24,  /* u32[8] word window of each level */
    WSEL_LEVEL_MODES   = 0x44,  /* u32[8] saved mode of each level */
    WSEL_HIST0         = 0x88,  /* selection history, shifted by PushLevel */
    WSEL_HIST1         = 0x8C,
    WSEL_HIST2         = 0x90,
    WSEL_MODE          = 0xB0,  /* current mode (1 = category page) */
    WSEL_NEXT_MODE     = 0xB4,
    /* TCShopDeckSequence */
    SHOPSEQ_MSG_WIN    = 0x2C,  /* message window */
    SHOPSEQ_CHOICE_WIN = 0x40,  /* yes/no choice window */
    /* window controllers that wrap one choice window and a result record */
    WCTL_FLAGS         = 0x1E,  /* u16 flags: 0x80 = play the entry sound */
    WCTL_WINDOW_A      = 0x20,  /* choice window (GetEntryFlags) */
    WCTL_WINDOW_B      = 0x30,  /* choice window (GetFlagsAndPlaySE) */
    WCTL_RECORD        = 0x3C,  /* result record: +4 = confirmed entry, +8 = cleared */
    /* TVerticalMenuWindow */
    VMENU_FLAGS        = 0x74,  /* u16: 0x20 = cursor follows the entry, 0x100 = silent confirm, 2 = confirmed */
    VMENU_WIDGET       = 0x84,  /* widget refreshed on confirm */
    VMENU_BUF_A        = 0x88,  /* heap block freed by the dtor */
    /* cursor easing shared by the vertical menu and the choice-setting window */
    WIN_EASE_TOP       = 0x40,
    WIN_EASE_BASE      = 0x50,
    WIN_EASE_COUNTER   = 0x54,  /* frames left of the ease */
    WIN_EASE_POS       = 0x70,  /* f32 current bar/cursor Y */
    /* window entry (TWindowBase_GetEntry result) */
    WENTRY_Y           = 0x10,  /* f32 Y position */
    WENTRY_H           = 0x18,  /* f32 height */
    /* TWindowMessageLog extras */
    MSGLOG_SCROLL_B     = 0x70,  /* f32 */
    LOG_LINE_FLAGS     = 0x80,  /* u32 pairs per line, bit 8 = revealed */
    MSGLOG_SCROLL_A  = 0x88,  /* f32 */
    WIN_WIDTH_4C       = 0x4C,
    /* TWindowMessagePage */
    MSGPAGE_SENDER     = 0x20,  /* s16 sender slot */
    /* TWindowMainMenu */
    MMENU_SUBWIN       = 0x30,
    MMENU_FLAGS        = 0x58,  /* bit 1 cleared on rebuild */
    MMENU_PAGE         = 0x68,
    /* TCCAeObjDeck */
    AEDECK_KIND        = 0x20,
    AEDECK_MENU_FLAGS  = 0x348, /* bit 0/2 = locked (story side), bit 1 = no cards */
    /* TCDeckEdit_SubMenu_SelectKind */
    SELKIND_LAYOUT     = 0x24,
    SELKIND_CUR        = 0x11C, /* selected kind */
    SELKIND_SHOWN      = 0x120, /* kind currently shown */
    /* shop window */
    SHOPWIN_MSG_PAGE   = 0x20C
};
/* Names shared with the other port files (same field, same class, same spelling). */
enum {
    WINDOW_PARTS = 0x24,      /* window parts block (TWindowBase) */
    WINDOW_PLAYER = 0x20,     /* s16 player slot (TWindowBase family) */
    WINDOW_FLAGS = 0x74,      /* u16 flags */
    WIN_FILL_INDEX = 0x76,    /* s16 next entry to fill */
    WIN_CURSOR_ALT = 0x7C,
    /* TWindowKeyBoardSoft */
    KBSOFT_FLAGS = 0x64, KBSOFT_PAGE = 0x68, KBSOFT_COL = 0x69, KBSOFT_ROW = 0x6A, KBSOFT_BLINK = 0x6C, KBSOFT_OWNER = 0x70,
    /* TWindowMessageLog */
    MSGLOG_SCROLL_DELTA = 0x98,
    /* TCCWindowSelSortBase */
    SELSORT_KEY_IDS = 0x44, SELSORT_KIND = 0xA8, SELSORT_SCROLLTOP = 0xB4,
    /* TWindowHelpCard */
    HELPCARD_TABLE_KEY = 0x24, HELPCARD_DELAY = 0x28, HELPCARD_WANTED = 0x2C, HELPCARD_SHOWN = 0x2E, HELPCARD_PANEL = 0x30,
    /* TWindowSubStatusDisp */
    STATUSDISP_MODE_OBJ = 0x68,
    /* TWindowSubLog */
    SUBLOG_PARENT = 0x20, SUBLOG_LOG_VIEW = 0x24, SUBLOG_INPUT = 0x28,
    /* TWindowSubSymbolChat */
    SYMCHAT_STATE = 0x1C, SYMCHAT_SLOT_ID = 0x20, SYMCHAT_SYMBOL = 0x28, SYMCHAT_PARENT = 0x2C,
    SYMCHAT_PREVIEW = 0x30, SYMCHAT_PREVIEW_B = 0x34, SYMCHAT_MENU = 0x38, SYMCHAT_MAIN_MENU = 0x3C,
    SYMCHAT_CONFIRM = 0x40, SYMCHAT_SOUND_WINDOW = 0x44, SYMCHAT_FACE_WINDOW = 0x48, SYMCHAT_PARTS_LIST = 0x4C,
    SYMCHAT_PARTS_SET = 0x50, SYMCHAT_HELP = 0x54, SYMCHAT_KEYBOARD = 0x58
};
#define I2D_EXP_HI        0x43300000u  /* high word of the int-to-double magic (2^52 exponent) */
#define I2D_MAGIC_2C20    G_I2D_MAGIC_2C20  /* f64 magic pair (hi = 0x43300000, lo = 0) */
#define I2D_MAGIC_3340    G_I2D_MAGIC_3340  /* f64 magic pair, unsigned */
#define I2D_MAGIC_3370    G_I2D_MAGIC_3370  /* f64 magic pair, unsigned */
#define I2D_MAGIC_33F0    G_I2D_MAGIC_33F0  /* f64 magic pair, signed (lo = 0x80000000) */
#define INNUM_STEP_TABLE  G_INNUM_STEP_TABLE  /* u32[6] place values 1, 10, 100 ... 100000 */
#define SELKIND_LABELS    G_SELKIND_LABELS  /* u32[6] layout label ids 97..101 */
#define CHARA_LIST_TABLE  G_TBL_CHARA_IDS  /* 24 character entries */
#define STRFIELD_PARAMS   G_STRFIELD_PARAMS  /* width + default height of the string field */
#define WORD_WIN_PARAMS   G_WINENT_DESC_COUNT_REF  /* word window ctor parameters; +4 = kind */
#define F32_20_0_BELOW    (GUEST_R2-0x4DE0)  /* f32 20.0: default string field height */
#define F32_0_0_4C58      (GUEST_R2-0x4C58)  /* f32 0.0 */
#define F32_0_0_5C58      (GUEST_R2-0x5C58)  /* f32 0.0 */
#define F32_0_0_5BDC      (GUEST_R2-0x5BDC)  /* f32 0.0 */
#define F32_0_0_5BB8      (GUEST_R2-0x5BB8)  /* f32 0.0 */
#define F32_0_0_5CF8      (GUEST_R2-0x5CF8)  /* f32 0.0 */
#define F32_0_0_6160      (GUEST_R2-0x6160)  /* f32 0.0 */
#define F32_8_0_BELOW     (GUEST_R2-0x5BA0)  /* f32 8.0 */
#define F32_0_5_615C      (GUEST_R2-0x615C)  /* f32 0.5: ease factor */
#define F32_400_0_BELOW   (GUEST_R2-0x5BF4)  /* f32 400.0 */
#define F32_213_0_BELOW   (GUEST_R2-0x5A10)  /* f32 213.0 */
#define F32_282_0_BELOW   (GUEST_R2-0x2DB0)  /* f32 282.0 */
/* f32 constants in the r2 pool */
#define F32_4_0_BELOW   (GUEST_R2-0x5BB0u)  /* f32 4.0 */
#define F32_9_0_BELOW   (GUEST_R2-0x5BACu)  /* f32 9.0 */
#define F32_7_5_BELOW   (GUEST_R2-0x5BA4u)  /* f32 7.5: reveal counter threshold */
#define F32_2_0_BELOW   (GUEST_R2-0x5BE0u)  /* f32 2.0: line gap */
#define F32_0_5_BELOW   (GUEST_R2-0x5C20u)  /* f32 0.5 */
#define F32_6_0_BELOW   (GUEST_R2-0x4DACu)  /* f32 6.0 */

static void write_f32(CPUState* ctx,u32 a,double v){union{f32 f;u32 u;}x={(f32)v};g_w32(ctx,a,x.u);}

/** 801C43C0 PSO3_WordSelect_PageHandlerE (36 instructions). Confirm in mode1 opens the category page. */
void port_WordSelect_PageHandlerE(CPUState* ctx){
    u32 self=ctx->gpr[3];guest_call(ctx,PSO3_TWindowDD_UpdateHighlightField);
    /* confirm: remember the mode; mode 1 opens the category page, anything else finishes and sends */
    
    if(guest_call(ctx,PSO3_TWindowDD_IsConfirmPressed,self)){guest_call(ctx,PSO3_TWindowDD_PlayConfirmSE);u32 m=g_u32(ctx,self+WSEL_MODE);ctx->gpr[0]=m;
        if(m==1){g_w32(ctx,self+WSEL_NEXT_MODE,0x14);g_w32(ctx,self+WSEL_HIST1,0xFFFFFFC4u);ctx->gpr[0]=0xFFFFFFC4u;guest_call(ctx,PSO3_WordSelect_EnterCategoryPage,self);}
        else guest_call(ctx,PSO3_TWindowDD_FinishSend,self);}
    /* cancel: back to the word list page */
    else if(guest_call(ctx,PSO3_TWindowDD_IsCancelPressed,self)){guest_call(ctx,PSO3_TWindowDD_PlayCancelSE);guest_call(ctx,PSO3_WordSelect_EnterWordListPage,self);}
}

/** 802716D4 PSO3_TCShopDeckSequence_State3_HandleDeckChoice (37 instructions). Yes -> state5, no -> close and state7. */
void port_TCShopDeckSequence_State3_HandleDeckChoice(CPUState* ctx){
    u32 self=ctx->gpr[3],m=g_u32(ctx,self+SHOPSEQ_CHOICE_WIN);ctx->gpr[3]=m;if(!m)return;
    /* choice window says yes: close the message window and the choice, go to state 5 */
    if(guest_call(ctx,PSO3_TWindowBase_GetFlag2)){u32 w=g_u32(ctx,self+SHOPSEQ_MSG_WIN);ctx->gpr[3]=w;if(w)guest_call(ctx,PSO3_TWindow_ResetOpenState,w);guest_call(ctx,PSO3_TWindow_ResetOpenState,g_u32(ctx,self+SHOPSEQ_CHOICE_WIN));guest_call(ctx,PSO3_TShopWindowBase_Set_20,self,5);}
    /* choice window says no: close it and go to state 7 */
    else if(guest_call(ctx,PSO3_TWindowBase_GetFlag4,g_u32(ctx,self+SHOPSEQ_CHOICE_WIN))){guest_call(ctx,PSO3_Window_Close,g_u32(ctx,self+SHOPSEQ_CHOICE_WIN));ctx->gpr[0]=0;g_w32(ctx,self+SHOPSEQ_CHOICE_WIN,0);guest_call(ctx,PSO3_TShopWindowBase_Set_20,self,7);}
}

/** 80151844 PSO3_TWindow_GetEntryFlags (37 instructions). 1 on cancel or confirm (records the confirmed entry). */
void port_TWindow_GetEntryFlags(CPUState* ctx){
    u32 self=ctx->gpr[3],w=g_u32(ctx,self+WCTL_WINDOW_A);if(!w){ctx->gpr[3]=0;return;}
    /* cancelled: report 1 */
    if(guest_call(ctx,PSO3_TWindowBase_GetFlag4ViaThunk,w)){guest_call(ctx,PSO3_Object_Set1eBit5,self);ctx->gpr[3]=1;return;}
    /* confirmed: store the chosen entry in the record */
    if(!guest_call(ctx,PSO3_TWindowBase_GetFlag2ViaThunk,g_u32(ctx,self+WCTL_WINDOW_A))){ctx->gpr[3]=0;return;}
    guest_call(ctx,PSO3_Object_Set1eBit4,self);u32 rec=g_u32(ctx,self+WCTL_RECORD);g_w32(ctx,rec+4,guest_call(ctx,PSO3_Window_GetCurrentEntryViaThunk,g_u32(ctx,self+WCTL_WINDOW_A)));
    ctx->gpr[0]=0;g_w32(ctx,rec+8,0);ctx->gpr[3]=1;
}

/** 8016E8A4 PSO3_TVerticalMenuWindow_Dtor (37 instructions). */
void port_TVerticalMenuWindow_Dtor(CPUState* ctx){
    u32 self=ctx->gpr[3],flag=ctx->gpr[4];if(!self)return;g_w32(ctx,self+WIN_VTABLE_PTR,G_VTABLE_TWINDOWADDITIONLIST);
    /* free the two owned blocks, then the base dtor */
    u32 p=g_u32(ctx,self+VMENU_BUF_A);if(p){guest_call(ctx,PSO3_SysFree_Thunk30,p,1);ctx->gpr[0]=0;g_w32(ctx,self+VMENU_BUF_A,0);}
    p=g_u32(ctx,self+VMENU_WIDGET);if(p){guest_call(ctx,PSO3_SysFreeAndFree3,p,1);ctx->gpr[0]=0;g_w32(ctx,self+VMENU_WIDGET,0);}
    guest_call(ctx,PSO3_TChatBalloonBase_Dtor,self,0);if((s16)flag>0)guest_call(ctx,PSO3_Heap_Free,self);ctx->gpr[3]=self;
}

/** 801C29C0 PSO3_TWindowDD_NewStringField (37 instructions). Width f1 and the default height go to 8046A624. */
void port_TWindowDD_NewStringField(CPUState* ctx){
    u32 a=ctx->gpr[3],b=ctx->gpr[4],c=ctx->gpr[5],d=ctx->gpr[6];f64 h=g_f32(ctx,F32_20_0_BELOW);set_fpr(ctx,0,h);
    /* publish width (f1) and default height for the ctor */
    write_f32(ctx,STRFIELD_PARAMS,ctx->fpr[1]);g_w32(ctx,STRFIELD_PARAMS+4,g_u32(ctx,F32_20_0_BELOW));ctx->gpr[7]=STRFIELD_PARAMS;
    /* allocate and construct the 0x78-byte string field */
    u32 p=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x78);if(p)p=guest_call(ctx,PSO3_TWindowDD_WS_String_Ctor,p,a,b,c,d);ctx->gpr[0]=p;ctx->gpr[3]=p;
}

/** 80153474 PSO3_TWindowBase_SetEntriesEnabledById (37 instructions). */
void port_TWindowBase_SetEntriesEnabledById(CPUState* ctx){
    u32 self=ctx->gpr[3],down=ctx->gpr[4],key=ctx->gpr[5];
    /* every enabled entry whose key matches is pressed down or released up */
    for(s32 i=0;i<g_s16(ctx,self+WIN_ENTRY_COUNT);++i){u32 e=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,(u32)i);
        if(e&&guest_call(ctx,PSO3_Object_Mask2_4)&&guest_call(ctx,PSO3_WEntry_Get1C,e)==key)guest_call(ctx,down?PSO3_Object_Normalize21Down:PSO3_Object_Normalize21Up,e);}
    ctx->gpr[0]=(u32)g_s16(ctx,self+WIN_ENTRY_COUNT);
}

/* TScrollListWindow fields (named in readability round 3). */
enum {
    SCROLL_VISIBLE_ROWS = 0x7C,   /* u32 number of rows visible at once (ctor arg kind) */
    SCROLL_OFFSET = 0x8C,   /* f32 animated scroll offset, zeroed by ctor */
    SCROLL_PAD = 0x64,   /* pad record scanned for row repeats, zeroed by ctor */
    WSWORD_DESCRIPTOR = 0x74,   /* u32 text table entry id of the word list (ctor arg list) */
};

/** 801C384C PSO3_TWindowDD_WS_Word_Ctor (37 instructions). Parameters at 8046A650. */
void port_TWindowDD_WS_Word_Ctor(CPUState* ctx){
    u32 self=ctx->gpr[3],list=ctx->gpr[4],kind=ctx->gpr[5],t=WORD_WIN_PARAMS;guest_call(ctx,PSO3_TWindowEntryBase_Ctor,self,t+0x2C,4,t+0x24);
    /* secondary vtable, kind and list, zeroed scroll */
    g_w32(ctx,self+WIN_VTABLE_PTR,t+0x40);g_w32(ctx,self,g_u32(ctx,G_CLASSDESC_TWINDOWDD_WS_WORD));g_w32(ctx,self+SCROLL_VISIBLE_ROWS,kind);g_w32(ctx,self+0x68,0);
    u32 z=g_u32(ctx,F32_0_0_4C58);set_fpr(ctx,0,g_f32(ctx,F32_0_0_4C58));g_w32(ctx,self+SCROLL_OFFSET,z);g_w32(ctx,self+0x88,z);g_w32(ctx,self+SCROLL_PAD,0);g_w32(ctx,self+WSWORD_DESCRIPTOR,list);
    /* reset scroll, load the words, restart the reveal */
    guest_call(ctx,PSO3_TWindowDD_WS_Word_ResetScroll,self);guest_call(ctx,PSO3_TWindowDD_WS_Word_LoadWordList,self);g_w32(ctx,self+WIN_REVEAL,0x01000000u);ctx->gpr[0]=0x01000000u;ctx->gpr[3]=self;
}

/** 801CBADC PSO3_TWindowSubInformationBoard_CreateKeyboard (37 instructions). Profile keyboard at layout widget0xC7. */
void port_TWindowSubInformationBoard_CreateKeyboard(CPUState* ctx){
    u32 owner=ctx->gpr[3],p=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x2C);if(p)p=guest_call(ctx,PSO3_TKeyBoardControl_Ctor,p,owner,0xC6,5,4,g_u32(ctx,G_GAME_HUD_SEAT));
    ctx->gpr[3]=p;/* give the keyboard the profile, place it at layout widget 0xC7, flag it */
    u32 prof=guest_call(ctx,PSO3_GetProfilePtr);guest_call(ctx,PSO3_Object_ProcessSub20D,p,prof);u32 pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0xC7);
    guest_call(ctx,PSO3_WindowObj_SetPosition,p,pos);guest_call(ctx,PSO3_Object_ProcessSub20E,p);guest_call(ctx,PSO3_Object_UpdateIfField28,p);guest_call(ctx,PSO3_TWindow_SetFlag30Bit19_Thunk,p);ctx->gpr[3]=p;
}

/** 80116980 PSO3_MemCard_OpenGuildCardForUpdate (38 instructions). FFFF0000 when nothing was attempted. */
void port_MemCard_OpenGuildCardForUpdate(CPUState* ctx){
    u32 r=0xFFFF0000u,act=g_u32(ctx,G_CARD_CHAR_IMAGE);ctx->gpr[0]=act;
    /* only when the guild card update is active and the card is idle and mounts */
    if(act&&!guest_call(ctx,PSO3_MemCard_GetOpState)&&guest_call(ctx,PSO3_MemCard_Mount,g_u32(ctx,G_MC_HANDLE_B))){
        r=guest_call(ctx,PSO3_MemCard_OpenByName,g_u32(ctx,G_MC_HANDLE_B),G_STR_CARD_GUILD_FALLBACK,1);
        /* opened: clear the slot and rewrite the guild card file */
    if(!r){guest_call(ctx,PSO3_MemCard_ClearActiveSlot);if(guest_call(ctx,PSO3_Save_StopRumbleAndBegin)){r=guest_call(ctx,PSO3_MemCard_WriteGuildCardFile,g_u32(ctx,G_MC_HANDLE_B));if(!r)guest_call(ctx,PSO3_Global_Set53f8,0xC);}}}
    ctx->gpr[3]=r;
}

/** 80171244 PSO3_TWindowMessagePage_Update (38 instructions). Sender's A button (or the shared pad) advances the page. */
void port_TWindowMessagePage_Update(CPUState* ctx){
    u32 self=ctx->gpr[3];guest_call(ctx,PSO3_TWindowMessage_Update);u32 id=guest_call(ctx,PSO3_Chat_ResolveSenderId,(u32)g_s16(ctx,self+MSGPAGE_SENDER));
    /* sender pad or shared pad pressed A: advance or restart */
    if(!guest_call(ctx,PSO3_Pad_IsPressed,G_PAD_STATE+id*0x50,4)&&!guest_call(ctx,PSO3_Pad_IsPressedWithStick,G_PAD_RECORD_COPY,4))return;
    guest_call(ctx,guest_call(ctx,PSO3_TWindowText_AllEntriesFinished,self)?PSO3_TWindowMessagePage_AddNextLine:PSO3_TWindow_ResetLines,self);
}

/** 8015D8F4 PSO3_TWindowInputNumber_Render (38 instructions). */
void port_TWindowInputNumber_Render(CPUState* ctx){
    u32 self=ctx->gpr[3],p=guest_call(ctx,PSO3_TWindow_BuildDrawParams,self,self+0x78);guest_call(ctx,PSO3_TWindow_DispatchByFlag80000,self,p);guest_call(ctx,PSO3_WinParts_UpdateAll,self,self+WINDOW_PARTS,p);
    /* arrows around the selected digit, then the attached widget */
    u32 b=guest_call(ctx,PSO3_Object_Get64HalfBit0,self),e=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,(u32)g_s8(ctx,self+INNUM_DIGIT));guest_call(ctx,PSO3_TWindowInputNumber_DrawArrows,self,p,e,b);
    u32 a=g_u32(ctx,self+INNUM_WIDGET);ctx->gpr[3]=a;if(a)guest_call(ctx,PSO3_Thunk_80182978,a,p);
}

/** 802EB428 PSO3_TCCAeObjDeck_UpdateMenuFlags (38 instructions). */
void port_TCCAeObjDeck_UpdateMenuFlags(CPUState* ctx){
    u32 self=ctx->gpr[3];
    /* story mode 2: lock the menu for the opposite side */
    if(g_u32(ctx,G_STORY_MODE_WORD_EZ)==2){u32 x=g_u32(ctx,G_STORY_SIDE_WORD),k=g_u32(ctx,self+AEDECK_KIND);if((x==0&&k==1)||(x==1&&k==0))g_w32(ctx,self+AEDECK_MENU_FLAGS,g_u32(ctx,self+AEDECK_MENU_FLAGS)|5);}
    /* bit 1 = deck has no cards */
    u32 f=g_u32(ctx,self+AEDECK_MENU_FLAGS);f=(s32)guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectKind_GetCardCount,self)>0?(g_u32(ctx,self+AEDECK_MENU_FLAGS)&~2u):(g_u32(ctx,self+AEDECK_MENU_FLAGS)|2);g_w32(ctx,self+AEDECK_MENU_FLAGS,f);ctx->gpr[0]=f;
}

/** 8016D684 PSO3_TWindow_HandlePadAndGetEntry (38 instructions). Raises every entry, lowers the selected one. */
void port_TWindow_HandlePadAndGetEntry(CPUState* ctx){
    u32 self=ctx->gpr[3],se=ctx->gpr[4];guest_call(ctx,PSO3_TWindowBase_GetEntry,self,(u32)g_s16(ctx,self+WIN_CUR_ENTRY));if(guest_call(ctx,PSO3_Object_Mask2_80B))return;
    /* optional click sound */
    if(se)guest_call(ctx,PSO3_SE_Play_80130608,0x51424,0,0,0);
    /* raise every entry, then lower the selected one */
    for(s32 i=0;i<g_s16(ctx,self+WIN_ENTRY_COUNT);++i){guest_call(ctx,PSO3_TWindowBase_GetEntry,self,(u32)i);guest_call(ctx,PSO3_Object_Normalize21Up);}
    guest_call(ctx,PSO3_TWindowBase_GetEntry,self,(u32)g_s16(ctx,self+WIN_CUR_ENTRY));guest_call(ctx,PSO3_Object_Normalize21Down);
}

/* TWindowMainMenu fields (named in readability round 3). */
enum {
    MMENU_VT_LEAVE = 0x20,   /* vtable slot: leave the menu (cancel on the first page) */
    MMENU_HOVER = 0x54,   /* u32: hovered entry id (0x28 = none) */
};

/** 80169A1C PSO3_TWindowMainMenu_RebuildPage (38 instructions). */
void port_TWindowMainMenu_RebuildPage(CPUState* ctx){
    u32 self=ctx->gpr[3];g_w32(ctx,self+MMENU_FLAGS,g_u32(ctx,self+MMENU_FLAGS)&~2u);guest_call(ctx,PSO3_TWindowMainMenu_DeleteSubWindow,self);
    /* no page: call vtable slot 8 (close) */
    u32 o=g_u32(ctx,self+MMENU_SUBWIN);if(o)guest_call(ctx,PSO3_Object_Set1cBit0,o);
    if(!g_u32(ctx,self+MMENU_PAGE)){u32 fn=g_u32(ctx,g_u32(ctx,self+WIN_VTABLE_PTR)+MMENU_VT_LEAVE);ctx->gpr[12]=fn;ctx->ctr=fn;guest_call(ctx,fn,self);ctx->gpr[3]=0;return;}
    /* reload and rebuild the page */
    ctx->gpr[0]=0x28;g_w32(ctx,self+MMENU_HOVER,0x28);guest_call(ctx,PSO3_TWindowMainMenu_LoadPageKey,self);guest_call(ctx,PSO3_TWindowMainMenu_RestorePageCursor,self);guest_call(ctx,PSO3_TWindowMainMenu_RebuildMenuA,self,g_u32(ctx,self+MMENU_PAGE));ctx->gpr[3]=1;
}

/** 80170760 PSO3_TWindowMessageLog_ClampScrollWithEntry (38 instructions). Range from the last two lines. */
void port_TWindowMessageLog_ClampScrollWithEntry(CPUState* ctx){
    u32 self=ctx->gpr[3],cur=g_u32(ctx,self+LOG_CUR_LINE),sp=port_frame_enter(ctx,0x20);/* previous line index, wrapping through the ring */
    s32 prev=(s32)cur-1;if(prev<0)prev=(s32)g_u32(ctx,self+LOG_LINE_COUNT)-1;
    u32 a=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,cur),b=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,(u32)prev);
    /* range = (width - 4 - 9, last line bottom - newest line top) */
    write_f32(ctx,sp+8,(f32)((f32)(g_f32(ctx,self+WIN_WIDTH_4C)-g_f32(ctx,F32_4_0_BELOW))-g_f32(ctx,F32_9_0_BELOW)));
    f64 v=(f32)((f32)(g_f32(ctx,b+WENTRY_Y)+g_f32(ctx,b+WENTRY_H))-g_f32(ctx,a+WENTRY_Y));write_f32(ctx,sp+0xC,v);set_fpr(ctx,0,v);
    guest_call(ctx,PSO3_CopyPairOrDefault,g_u32(ctx,self+LOG_SCROLL_RANGE),sp+8);guest_call(ctx,PSO3_TWindowMessageLog_ClampScroll,self);port_frame_leave(ctx,0x20);
}

/** 8015D144 PSO3_TWindowInputNumber_OnConfirm (38 instructions). Error sound outside the range. */
void port_TWindowInputNumber_OnConfirm(CPUState* ctx){
    u32 self=ctx->gpr[3];s32 v=(s32)g_u32(ctx,self+INPUTNUM_CURRENT);
    /* outside [min,max]: error sound */
    if(v<(s32)g_u32(ctx,self+INPUTNUM_MIN)||v>(s32)g_u32(ctx,self+INPUTNUM_MAX)){guest_call(ctx,PSO3_SE_Play_80130608,0x51437,0,0,0);return;}
    /* in range: confirm sound, mark confirmed, refresh widget */
    guest_call(ctx,PSO3_SE_Play_80130608,0x51424,0,0,0);u32 h=g_u16(ctx,self+INPUTNUM_FLAGS)|2;g_w16(ctx,self+INPUTNUM_FLAGS,h);ctx->gpr[0]=h;
    u32 w=g_u32(ctx,self+INNUM_WIDGET);ctx->gpr[3]=w;if(w)guest_call(ctx,PSO3_Widget_SetByte18AndRefresh,w,2);
}

/* TWindowShortCut fields (named in readability round 3). */
enum {
    WINDOW_SCROLL = 0x64,   /* u32 -> owned scroll-bar helper (WinScroll) */
};

/** 80174098 PSO3_TWindowShortCut_Dtor (38 instructions). */
void port_TWindowShortCut_Dtor(CPUState* ctx){
    u32 self=ctx->gpr[3],flag=ctx->gpr[4];if(!self)return;g_w32(ctx,self+WIN_VTABLE_PTR,VTABLE_TWindowShortCut);
    /* close the two child windows, free the block, base dtor */
    static const u32 f[]={0x6C,0x68};for(int i=0;i<2;++i){u32 w=g_u32(ctx,self+f[i]);if(w){guest_call(ctx,PSO3_Window_Close,w);ctx->gpr[0]=0;g_w32(ctx,self+f[i],0);}}
    guest_call(ctx,PSO3_SysFreeAndFree3,g_u32(ctx,self+WINDOW_SCROLL),1);guest_call(ctx,PSO3_TWindowEntryBase_Dtor,self,0);if((s16)flag>0)guest_call(ctx,PSO3_Heap_Free,self);ctx->gpr[3]=self;
}

/** 8012E6D8 PSO3_Window_SetXYIfMode (39 instructions). Creates the shop message page once, placed by mode. */
void port_Window_SetXYIfMode(CPUState* ctx){
    u32 self=ctx->gpr[3],a=ctx->gpr[4],b=ctx->gpr[5],c=ctx->gpr[6];s32 m=(s32)guest_call(ctx,PSO3_Mode_StubbedModeFlagOrTrue);
    /* scale 0.75 when mode > 2, else 1.0 */
    f64 xy=g_f32(ctx,GUEST_R2-(m>2?0x657C:0x6578));if(g_u32(ctx,self+SHOPWIN_MSG_PAGE)){ctx->gpr[3]=0;return;}
    /* create once and position it */
    g_w32(ctx,self+SHOPWIN_MSG_PAGE,guest_call(ctx,PSO3_TWindowMessagePage_Create,a,b,1,c));ctx->fpr[1]=xy;ctx->fpr[2]=xy;ctx->ps1[1]=ctx->ps1[2]=xy;
    guest_call(ctx,PSO3_TWindow_SetXY64,g_u32(ctx,self+SHOPWIN_MSG_PAGE));ctx->gpr[3]=g_u32(ctx,self+SHOPWIN_MSG_PAGE);
}

/** 801C907C PSO3_WordSelect_CreateWordWindow (39 instructions). One word window per visible slot (max 8). */
void port_WordSelect_CreateWordWindow(CPUState* ctx){
    u32 self=ctx->gpr[3],d=ctx->gpr[4],list=ctx->gpr[5];s32 k=(s32)(g_u32(ctx,self+WSEL_LEVEL)+d);ctx->gpr[0]=(u32)k;if(k>=8){ctx->gpr[3]=0;return;}
    /* reuse the window of this slot, or create one (rounded 6.0 kind) */
    u32 w=g_u32(ctx,self+((u32)k<<2)+WSEL_LEVEL_WINDOWS);
    if(!w){u32 sp=port_frame_enter(ctx,0x20);u64 bits;union{u64 u;f64 dd;}x;if(ppc_fctiw(ctx,g_f32(ctx,F32_6_0_BELOW),true,&bits)){x.u=bits;ctx->fpr[0]=x.dd;}else x.dd=ctx->fpr[0];
        g_w32(ctx,sp+8,(u32)(x.u>>32));g_w32(ctx,sp+0xC,(u32)x.u);w=guest_call(ctx,PSO3_TWindowDD_NewWordWindow,list,g_u32(ctx,sp+0xC));guest_call(ctx,PSO3_Ui_SetTwelveFloats,self,w);
        k=(s32)(g_u32(ctx,self+WSEL_LEVEL)+d);ctx->gpr[0]=(u32)k<<2;g_w32(ctx,self+((u32)k<<2)+WSEL_LEVEL_WINDOWS,w);port_frame_leave(ctx,0x20);}
    ctx->gpr[3]=w;
}

/** 8016F978 PSO3_TWindow_ResetLines (39 instructions). Restarts the text reveal of every line. */
void port_TWindow_ResetLines(CPUState* ctx){
    u32 self=ctx->gpr[3];g_w32(ctx,self+WIN_REVEAL,0x01000000u);g_w32(ctx,self+MSGLOG_SCROLL_B,g_u32(ctx,self+MSGLOG_SCROLL_A));set_fpr(ctx,0,g_f32(ctx,self+MSGLOG_SCROLL_A));
    /* clear the revealed bit of every text line and reset it */
    for(u32 i=0;i<g_u32(ctx,self+LOG_LINE_COUNT);++i){u32 e=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,i),arr=g_u32(ctx,self+LOG_LINE_FLAGS);
        if(guest_call(ctx,PSO3_WEntry_GetText)){u32 v=g_u32(ctx,arr+i*8);if(v&8){g_w32(ctx,arr+i*8,v&~8u);guest_call(ctx,PSO3_Object_Clear2BitsB,e);}guest_call(ctx,PSO3_TWindow_ResetF20,e);}}
    ctx->gpr[0]=g_u32(ctx,self+LOG_LINE_COUNT);
}

/* TAeLayer fields (named in readability round 3). */
enum {
    AE_ELEM = 0x1C,   /* layout element embedded in an Ae layer */
};

/** 8027E80C PSO3_TCDeckEdit_SubMenu_SelectKind_Render (40 instructions). Six layout labels from 8041D824. */
void port_TCDeckEdit_SubMenu_SelectKind_Render(CPUState* ctx){
    u32 self=ctx->gpr[3],l=g_u32(ctx,self+SELKIND_LAYOUT);ctx->gpr[0]=l;if(!l)return;if(g_u32(ctx,self+SELKIND_SHOWN)==g_u32(ctx,self+SELKIND_CUR))return;
    /* clear all six labels, then set the one for the selected kind */
    for(u32 i=0;i<6;++i)guest_call(ctx,PSO3_LayoutElem_Clear_8024EEE4,g_u32(ctx,self+SELKIND_LAYOUT)+AE_ELEM,g_u32(ctx,SELKIND_LABELS+i*4));
    guest_call(ctx,PSO3_LayoutElem_SetTextByIndex_8024EFF0,g_u32(ctx,self+SELKIND_LAYOUT)+AE_ELEM,g_u32(ctx,SELKIND_LABELS+(g_u32(ctx,self+SELKIND_CUR)<<2)),0x1E);
    u32 k=g_u32(ctx,self+SELKIND_CUR);ctx->gpr[0]=k;g_w32(ctx,self+SELKIND_SHOWN,k);
}

/** 8016E2F8 PSO3_TVerticalMenuWindow_UpdateCursorBarY (40 instructions). Eases the bar towards the target over the counter. */
void port_TVerticalMenuWindow_UpdateCursorBarY(CPUState* ctx){
    u32 self=ctx->gpr[3];f64 f4;
    /* target = selected entry Y when the cursor follows entries, else 0 */
    if(g_u16(ctx,self+VMENU_FLAGS)&0x20){u32 e=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,(u32)g_s16(ctx,self+WIN_CUR_ENTRY));f4=g_f32(ctx,e+WENTRY_Y);}else f4=g_f32(ctx,F32_0_0_5C58);
    set_fpr(ctx,4,f4);u32 n=g_u32(ctx,self+WIN_EASE_COUNTER);ctx->gpr[4]=n;if(!n){write_f32(ctx,self+WIN_EASE_POS,f4);return;}
    /* ease: pos += (target - pos) / counter, using the magic-number int-to-float */
    u32 sp=port_frame_enter(ctx,0x20);f64 f0=(f32)(g_f32(ctx,self+WIN_EASE_TOP)-g_f32(ctx,self+WIN_EASE_BASE)),f2=g_f32(ctx,F32_0_5_BELOW),f3=g_f32(ctx,self+WIN_EASE_POS),r;
    g_w32(ctx,sp+0xC,n);g_w32(ctx,sp+8,I2D_EXP_HI);if(ppc_fma(ctx,f2,f0,f4,true,false,false,&r))f4=r;set_fpr(ctx,4,f4);
    union{u64 u;f64 d;}m={((u64)g_u32(ctx,I2D_MAGIC_3340)<<32)|g_u32(ctx,I2D_MAGIC_3340+4)},x={((u64)I2D_EXP_HI<<32)|n};
    f2=(f32)(f4-f3);f0=(f32)(x.d-m.d);f0=(f32)(f2/f0);f0=(f32)(f3+f0);set_fpr(ctx,3,f3);set_fpr(ctx,2,f2);ctx->fpr[1]=m.d;set_fpr(ctx,0,f0);write_f32(ctx,self+WIN_EASE_POS,f0);
    ctx->gpr[0]=I2D_EXP_HI;ctx->gpr[3]=0x803F0000u;port_frame_leave(ctx,0x20);
}

/** 801697A0 PSO3_TWindowKeyBoardSoft_Ctor (40 instructions). Layout widget0xC6. */
void port_TWindowKeyBoardSoft_Ctor(CPUState* ctx){
    u32 self=ctx->gpr[3],a=ctx->gpr[4],n=ctx->gpr[5],pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0xC6);
    guest_call(ctx,PSO3_TWindowEntryBase_Ctor,self,G_KEYBOARD_SOFT_WINDOW_DESC,(u32)(s32)(s16)n,pos);g_w32(ctx,self+WIN_VTABLE_PTR,VTABLE_TWindowKeyBoardSoft);g_w32(ctx,self,g_u32(ctx,G_TWINDOWKEYBOARDSOFT_CLASS_NAME_PTR));
    /* initial editing state */
    g_w32(ctx,self+KBSOFT_FLAGS,0);g_w8(ctx,self+KBSOFT_PAGE,0);g_w8(ctx,self+KBSOFT_COL,2);g_w8(ctx,self+KBSOFT_ROW,1);set_fpr(ctx,0,g_f32(ctx,F32_0_0_5CF8));g_w32(ctx,self+KBSOFT_BLINK,g_u32(ctx,F32_0_0_5CF8));
    g_w32(ctx,self+KBSOFT_OWNER,a);guest_call(ctx,PSO3_TWindowKeyBoardSoft_RefreshAfterEdit,self);ctx->gpr[3]=self;
}

/* TWindowSubComCard fields (named in readability round 3). */
enum {
    SUBCOM_PARENT = 0x5C,   /* u32 parent main-menu window passed to the ctor */
    SUBCOM_MENU_ARG = 0x20,   /* u32 argument the main menu passed at creation (ctor arg 3) */
};

/** 801783F0 PSO3_TWindowSubComCard_Ctor (40 instructions). */
void port_TWindowSubComCard_Ctor(CPUState* ctx){
    u32 self=ctx->gpr[3],a=ctx->gpr[4],b=ctx->gpr[5];guest_call(ctx,PSO3_TObject_Ctor_80134A60);g_w32(ctx,self+WIN_VTABLE_PTR,VTABLE_TWindowSubComCard);
    g_w32(ctx,self,g_u32(ctx,G_TWINDOWSUBCOMCARD_CLASS_NAME_PTR));g_w32(ctx,self+SUBCOM_PARENT,a);g_w32(ctx,self+SUBCOM_MENU_ARG,b);
    /* clear all state words */
    static const u32 z[]={0x60,0x64,0x74,0x78,0x68,0x6C,0x70,0x80,0x84,0x7C,0x58};for(u32 i=0;i<sizeof(z)/sizeof(z[0]);++i)g_w32(ctx,self+z[i],0);
    g_w8(ctx,self+0x1D,0);g_w32(ctx,self+0x24,0xFFFFFFFFu);guest_call(ctx,PSO3_Array_Clear40Bytes,self+0x30);ctx->gpr[0]=0;g_w8(ctx,self+0x1C,0);ctx->gpr[3]=self;
}

/** 802F8F78 PSO3_TCCWindowSelCardSort_Dtor (40 instructions). */
void port_TCCWindowSelCardSort_Dtor(CPUState* ctx){
    u32 self=ctx->gpr[3],flag=ctx->gpr[4];if(!self)return;g_w32(ctx,self+WIN_VTABLE_PTR,VTABLE_TCCWindowSelCardSort);ctx->gpr[5]=G_CARDRULER_HI;
    guest_call(ctx,PSO3_TCCWindowSelSortBase_Dtor,self,0);if((s16)flag>0)guest_call(ctx,PSO3_Heap_Free,self);ctx->gpr[3]=self;
}

/* digit step of the number input: wrap or clamp (flag0x80) at the range ends */
static void digit36(CPUState* ctx,int up){
    u32 self=ctx->gpr[3];guest_call(ctx,PSO3_SE_Play_80130608,0x51433,0,0,0);
    /* step = place value of the selected digit (table at 803F2E2C); apply it up or down */
    s32 step=(s32)g_u32(ctx,INNUM_STEP_TABLE+((u32)g_s8(ctx,self+INNUM_DIGIT)<<2)),v=(s32)g_u32(ctx,self+INPUTNUM_CURRENT)+(up?step:-step);g_w32(ctx,self+INPUTNUM_CURRENT,(u32)v);
    s32 lo=(s32)g_u32(ctx,self+INPUTNUM_MIN),hi=(s32)g_u32(ctx,self+INPUTNUM_MAX);int clamp=(g_u16(ctx,self+INPUTNUM_FLAGS)&0x80)!=0;
    /* past either end: wrap to the other end, or stay at the end when flag 0x80 is set */
    if(!up&&v<lo)g_w32(ctx,self+INPUTNUM_CURRENT,(u32)(clamp?lo:hi));
    if(up&&v>hi)g_w32(ctx,self+INPUTNUM_CURRENT,(u32)(clamp?hi:lo));
    guest_call(ctx,PSO3_TWindowInputNumber_RefreshDigitEntries,self);guest_call(ctx,PSO3_TWindowInputNumber_LayoutDigits,self);
}

/** 8015D1DC PSO3_TWindowInputNumber_DecrementDigit (40 instructions). Step table 803F2E2C. */
void port_TWindowInputNumber_DecrementDigit(CPUState* ctx){digit36(ctx,0);}

/** 8015D27C PSO3_TWindowInputNumber_IncrementDigit (40 instructions). */
void port_TWindowInputNumber_IncrementDigit(CPUState* ctx){digit36(ctx,1);}

/* TWindowDeleteCardCtrl fields (named in readability round 3). */
enum {
    DELCARD_PLAYER = 0x28,   /* player whose battle stats are read and written */
};

/** 80304444 PSO3_TWindowDeleteCardCtrl_CreateQuantityInput (40 instructions). */
void port_TWindowDeleteCardCtrl_CreateQuantityInput(CPUState* ctx){
    u32 self=ctx->gpr[3],max=ctx->gpr[4],widget=ctx->gpr[5],p=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x80);
    /* quantity input 1..max at the given layout widget */
    if(p){u32 pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,widget);p=guest_call(ctx,PSO3_TWindowInputNumber_Ctor,p,pos,1,max,1,(u32)(s32)(s16)g_u32(ctx,self+DELCARD_PLAYER));}
    u32 t=guest_call(ctx,PSO3_Text_GetGroup2,0x57);guest_call(ctx,PSO3_WinScroll_Create,p,t);set_fpr(ctx,1,g_f32(ctx,F32_282_0_BELOW));
    guest_call(ctx,PSO3_TWindowInputNumber_LayoutDigitsThunk,p);guest_call(ctx,PSO3_Object_Set30Bit8000,p);guest_call(ctx,PSO3_Object_Set64Bit80,p);ctx->gpr[3]=p;
}

/** 80170D74 PSO3_TWindowMessageLog_Update (41 instructions). */
void port_TWindowMessageLog_Update(CPUState* ctx){
    u32 self=ctx->gpr[3],sp=port_frame_enter(ctx,0x20);if(!(g_u32(ctx,self+WIN_FLAGS)&2))g_w32(ctx,self+WIN_REVEAL,0x01000000u);
    /* reveal counter as float (signed magic); at or past 7.5 bump the scroll range */
    u32 v=g_u32(ctx,self+WIN_REVEAL),lo=v^0x80000000u;g_w32(ctx,sp+8,I2D_EXP_HI);g_w32(ctx,sp+0xC,lo);
    union{u64 u;f64 d;}m={((u64)g_u32(ctx,I2D_MAGIC_33F0)<<32)|g_u32(ctx,I2D_MAGIC_33F0+4)},x={((u64)I2D_EXP_HI<<32)|lo};
    f64 a=(f32)(x.d-m.d),b=g_f32(ctx,F32_7_5_BELOW);set_fpr(ctx,1,a);set_fpr(ctx,0,b);ctx->fpr[2]=m.d;ctx->gpr[4]=v;ctx->gpr[0]=lo;ctx->gpr[3]=0x803F0000u;
    if(a>b||a==b)guest_call(ctx,PSO3_Object_Inc8,g_u32(ctx,self+LOG_SCROLL_RANGE));
    /* scroll, animate and draw */
    guest_call(ctx,PSO3_TWindowMessageLog_ApplyPendingScroll,self);guest_call(ctx,PSO3_TWindowMessage_StepScroll,self);guest_call(ctx,PSO3_TWindow_Thunk150ebc,self);guest_call(ctx,PSO3_TWindowMessageLog_AnimateRectKeepScroll,self);
    guest_call(ctx,PSO3_WinParts_DrawAll,self,self+WINDOW_PARTS);port_frame_leave(ctx,0x20);
}

/** 8016F8D4 PSO3_TWindowText_AllEntriesFinished (41 instructions). */
void port_TWindowText_AllEntriesFinished(CPUState* ctx){
    u32 self=ctx->gpr[3];if(!guest_call(ctx,PSO3_Object_TestCounter60)){ctx->gpr[3]=0;return;}
    /* finished when the scroll reached its target */
    f64 a=g_f32(ctx,self+MSGLOG_SCROLL_B),b=g_f32(ctx,self+MSGLOG_SCROLL_A);set_fpr(ctx,1,a);set_fpr(ctx,0,b);if(!(a==b)){ctx->gpr[3]=0;return;}
    /* and every text line has finished revealing */
    for(u32 i=0;i<g_u32(ctx,self+LOG_LINE_COUNT);++i){u32 e=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,i);if(guest_call(ctx,PSO3_WEntry_GetText)&&!guest_call(ctx,PSO3_Object_Mask2_10,e)){ctx->gpr[3]=0;return;}}
    ctx->gpr[0]=g_u32(ctx,self+LOG_LINE_COUNT);ctx->gpr[3]=1;
}

/** 801C38E0 PSO3_TWindowDD_NewWordWindow (41 instructions). Remembers the kind at 8046A654. */
void port_TWindowDD_NewWordWindow(CPUState* ctx){
    u32 list=ctx->gpr[3],kind=ctx->gpr[4];g_w32(ctx,WORD_WIN_PARAMS+4,kind);u32 p=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x94);
    if(p)p=guest_call(ctx,PSO3_TWindowDD_WS_Word_Ctor,p,list,kind);ctx->gpr[0]=p;ctx->gpr[3]=p;
}

/* TCDeckEdit_SubMenu_SelectChara fields (named in readability round 3). */
enum {
    SELCHARA_KIND = 0x1C,   /* u32 ctor argument kind */
};

/** 802882A0 PSO3_TCDeckEdit_SubMenu_SelectChara_BuildCharaList (41 instructions). 24 characters from 804245F0. */
void port_TCDeckEdit_SubMenu_SelectChara_BuildCharaList(CPUState* ctx){
    u32 self=ctx->gpr[3];guest_call(ctx,SDK_memset,G_CDECK_EDIT_CHARA_LIST,0,0x60);
    /* skip blocked characters (0x3000), add 0x400 as a locked entry, else a normal one */
    for(u32 i=0;i<0x18;++i){u32 r=guest_call(ctx,PSO3_Deck_ValidateCharacter,sc_list_card(ctx,i),g_u32(ctx,self+SELCHARA_KIND),0,1);
        if(r&0x3000)continue;if(r&0x400)guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_AddListEntry,self,0xFFFFFFFFu,4);else guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_AddListEntry,self,i,1);}
}

/** 80175694 PSO3_TKeyBoardControl_CreateAtLayout (41 instructions). Own-slot keyboard at layout widget0xC7. */
void port_TKeyBoardControl_CreateAtLayout(CPUState* ctx){
    u32 owner=ctx->gpr[3],s=guest_call(ctx,PSO3_Global_Get5d40),p=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x2C);
    if(p)p=guest_call(ctx,PSO3_TKeyBoardControl_Ctor,p,owner,0xC6,3,4,g_u32(ctx,G_GAME_HUD_SEAT));
    /* profile of this slot, place at layout widget 0xC7 and flag */
    u32 x=guest_call(ctx,PSO3_Object_GetAt20D,s);guest_call(ctx,PSO3_Object_ProcessSub20D,p,x);u32 pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0xC7);
    guest_call(ctx,PSO3_WindowObj_SetPosition,p,pos);guest_call(ctx,PSO3_Object_ProcessSub20E,p);guest_call(ctx,PSO3_Object_UpdateIfField28,p);guest_call(ctx,PSO3_TWindow_SetFlag30Bit19_Thunk,p);ctx->gpr[3]=p;
}

/* TWindowChoiceSetting fields (named in readability round 3). */
enum {
    WINCHOICE_FLAGS = 0x84,   /* u16 flags, bit0 = cursor follows the selected entry */
};

/** 80153AFC PSO3_TWindowChoiceSetting_UpdateCursorY (42 instructions). Eases the cursor towards the selected entry. */
void port_TWindowChoiceSetting_UpdateCursorY(CPUState* ctx){
    u32 self=ctx->gpr[3];f64 f4;
    if(g_u16(ctx,self+WINCHOICE_FLAGS)&1){u32 i=guest_call(ctx,PSO3_Object_GetSignedHalf78),e=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,(u32)(s32)(s16)i);f4=g_f32(ctx,e+WENTRY_Y);}else f4=g_f32(ctx,F32_0_0_6160);
    set_fpr(ctx,4,f4);u32 n=g_u32(ctx,self+WIN_EASE_COUNTER);ctx->gpr[4]=n;if(!n){write_f32(ctx,self+WIN_EASE_POS,f4);return;}
    /* same ease as the vertical menu bar */
    u32 sp=port_frame_enter(ctx,0x20);f64 f0=(f32)(g_f32(ctx,self+WIN_EASE_TOP)-g_f32(ctx,self+WIN_EASE_BASE)),f2=g_f32(ctx,F32_0_5_615C),f3=g_f32(ctx,self+WIN_EASE_POS),r;
    g_w32(ctx,sp+0xC,n);g_w32(ctx,sp+8,I2D_EXP_HI);if(ppc_fma(ctx,f2,f0,f4,true,false,false,&r))f4=r;set_fpr(ctx,4,f4);
    union{u64 u;f64 d;}m={((u64)g_u32(ctx,I2D_MAGIC_2C20)<<32)|g_u32(ctx,I2D_MAGIC_2C20+4)},x={((u64)I2D_EXP_HI<<32)|n};
    f2=(f32)(f4-f3);f0=(f32)(x.d-m.d);f0=(f32)(f2/f0);f0=(f32)(f3+f0);set_fpr(ctx,3,f3);set_fpr(ctx,2,f2);ctx->fpr[1]=m.d;set_fpr(ctx,0,f0);write_f32(ctx,self+WIN_EASE_POS,f0);
    ctx->gpr[0]=I2D_EXP_HI;ctx->gpr[3]=0x803F0000u;port_frame_leave(ctx,0x20);
}

/** 801518F8 PSO3_WindowEntry_GetFlagsAndPlaySE (42 instructions). Like GetEntryFlags, plus the entry sound when flagged. */
void port_WindowEntry_GetFlagsAndPlaySE(CPUState* ctx){
    u32 self=ctx->gpr[3],w=g_u32(ctx,self+WCTL_WINDOW_B);if(!w){ctx->gpr[3]=0;return;}
    if(guest_call(ctx,PSO3_TWindowBase_GetFlag4_Thunk,w)){guest_call(ctx,PSO3_Object_Set1eBit5,self);ctx->gpr[3]=1;return;}
    if(!guest_call(ctx,PSO3_TWindowBase_GetFlag2_Thunk2,g_u32(ctx,self+WCTL_WINDOW_B))){ctx->gpr[3]=0;return;}
    guest_call(ctx,PSO3_Object_Set1eBit4,self);u32 rec=g_u32(ctx,self+WCTL_RECORD)+4;g_w32(ctx,rec,guest_call(ctx,PSO3_Window_GetCurrentEntry_Thunk3,g_u32(ctx,self+WCTL_WINDOW_B)));
    /* flag 0x80: play the entry sound */
    u32 f=g_u16(ctx,self+WCTL_FLAGS)&0x80;ctx->gpr[0]=f;if(f){guest_call(ctx,PSO3_GameData_GetEntry58ViaThunk3,rec);guest_call(ctx,PSO3_SE_Play_Thunk4);}ctx->gpr[3]=1;
}

/* TCCWindowSelSortBase fields (named in readability round 3). */
enum {
    SELSORT_PARENT = 0xA4,   /* s32 menu argument set to 4 in ctor (existing name) */
};

/** 802F8E78 PSO3_TCCWindowSelSortBase_Ctor (42 instructions). */
void port_TCCWindowSelSortBase_Ctor(CPUState* ctx){
    u32 self=ctx->gpr[3],a=ctx->gpr[5],b=ctx->gpr[6];f64 w=ctx->fpr[1];guest_call(ctx,PSO3_TObject_Ctor_80134A60);
    g_w32(ctx,self+WIN_VTABLE_PTR,VTABLE_TCCWindowSelSortBase);g_w32(ctx,self,g_u32(ctx,G_TCC_WINDOW_SEL_SORT_BASE_VTABLE_PTR));guest_call(ctx,SDK_memmove,self+SELSORT_KEY_IDS,b,0x60);
    u32 x=guest_call(ctx,PSO3_Struct10_CopyWords,self+0x1C,a);guest_call(ctx,PSO3_Struct10_CopyWords,self+0x2C,x);write_f32(ctx,self+SELSORT_SCROLLTOP,w);
    g_w32(ctx,self+0xAC,0);g_w32(ctx,self+0xB0,0);g_w32(ctx,self+0x3C,2);g_w32(ctx,self+SELSORT_KIND,0);g_w32(ctx,self+0x40,0);g_w32(ctx,self+SELSORT_PARENT,4);
    ctx->gpr[0]=4;ctx->gpr[4]=2;ctx->gpr[5]=0;ctx->gpr[3]=self;
}

/* TWindowHelpCard fields (named in readability round 3). */
enum {
    HELPCARD_X = 0x1C,   /* f32 x of the window position (Vec2 copy of x,y) */
};

/** 802A4F24 PSO3_TWindowHelpCard_Ctor (42 instructions). */
void port_TWindowHelpCard_Ctor(CPUState* ctx){
    u32 self=ctx->gpr[3],xy=ctx->gpr[5],card=ctx->gpr[6];guest_call(ctx,PSO3_TObject_Ctor_80134A60);g_w32(ctx,self+WIN_VTABLE_PTR,VTABLE_TWindowHelpCard);
    g_w32(ctx,self,g_u32(ctx,G_TWINDOWHELPCARD_CLASS_PTR));guest_call(ctx,PSO3_Vec2_Copy_8002AE98,self+HELPCARD_X,xy);g_w32(ctx,self+HELPCARD_TABLE_KEY,card);g_w32(ctx,self+HELPCARD_DELAY,0);
    g_w16(ctx,self+HELPCARD_WANTED,0xFFFF);g_w16(ctx,self+HELPCARD_SHOWN,0xFFFF);u32 p=guest_call(ctx,PSO3_Heap_Alloc_80134514,0xF4);if(p)p=guest_call(ctx,PSO3_DeckCardView_Ctor,p,self,0,0);
    ctx->gpr[0]=p;g_w32(ctx,self+HELPCARD_PANEL,p);if(p)guest_call(ctx,PSO3_TWindowHelpCard_SetFlag80,p);ctx->gpr[3]=self;
}

/** 80170E9C PSO3_TWindowMessageLog_Ctor (42 instructions). Thirty lines with a scroll range in the original frame. */
void port_TWindowMessageLog_Ctor(CPUState* ctx){
    u32 self=ctx->gpr[3],pos=ctx->gpr[4],a=ctx->gpr[5],sp=port_frame_enter(ctx,0x20);guest_call(ctx,PSO3_TWindowMessage_Ctor,self,pos,0x1E,a);
    g_w32(ctx,self+WIN_VTABLE_PTR,VTABLE_TWindowMessageLog);g_w32(ctx,self,g_u32(ctx,G_TWINDOWMESSAGELOG_CLASS_NAME_PTR));guest_call(ctx,PSO3_TWindowMessageLog_SetLogOption,self);
    f64 h=g_f32(ctx,self+0x3C),m=g_f32(ctx,F32_8_0_BELOW);g_w32(ctx,sp+0xC,g_u32(ctx,F32_0_0_5BB8));write_f32(ctx,sp+8,(f32)(h-m));
    set_fpr(ctx,2,h);set_fpr(ctx,1,(f32)(h-m));set_fpr(ctx,0,g_f32(ctx,F32_0_0_5BB8));
    /* scroll range object of the log (height - 8) */
    u32 p=guest_call(ctx,PSO3_SysAlloc_8002C654,0xC);if(p)p=guest_call(ctx,PSO3_Object_InitAndClear8,p,sp+8);g_w32(ctx,self+LOG_SCROLL_RANGE,p);
    g_w32(ctx,self+WIN_FLAGS,g_u32(ctx,self+WIN_FLAGS)|0x80);g_w32(ctx,self+MSGLOG_SCROLL_DELTA,g_u32(ctx,F32_0_0_5BB8));set_fpr(ctx,0,g_f32(ctx,F32_0_0_5BB8));
    guest_call(ctx,PSO3_TWindowMessageLog_RebuildLines,self);ctx->gpr[3]=self;port_frame_leave(ctx,0x20);
}

/** 8017D130 PSO3_TWindowSubStatusDisp_Ctor (42 instructions). Layout widget0x1B. */
void port_TWindowSubStatusDisp_Ctor(CPUState* ctx){
    u32 self=ctx->gpr[3],slot=ctx->gpr[4],pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0x1B);guest_call(ctx,PSO3_TWindowEntryBase_Ctor,self,G_WINDOWSUBSTATUSDISP_POS,(u32)(s32)(s16)slot,pos);
    g_w32(ctx,self+WIN_VTABLE_PTR,VTABLE_TWindowSubStatusDisp);g_w32(ctx,self,g_u32(ctx,G_TWINDOWSUBSTATUSDISP_CLASS_NAME_PTR));g_w16(ctx,self+WINDOW_PLAYER,slot);
    u32 p=guest_call(ctx,PSO3_SysAlloc_8002C654,0xC);if(p){u32 m=guest_call(ctx,PSO3_TWindowSubStatusDisp_GetDisplayMode,self);p=guest_call(ctx,PSO3_Struct_Init4b,p,0,(u32)(s32)(s8)m,slot);}
    g_w32(ctx,self+STATUSDISP_MODE_OBJ,p);ctx->gpr[3]=p;guest_call(ctx,PSO3_Battle_RequestTurnSeed);guest_call(ctx,PSO3_TWindowSubStatusDisp_DispatchByModeB,self);ctx->gpr[3]=self;
}

/* VSortList fields (named in readability round 3). */
enum {
    VSORT_COUNT = 0x10,   /* s32 element count */
    VSORT_RECORDS = 0x14,   /* -> array of 0x54-byte records being sorted */
};

/** 802F94A4 PSO3_List_SwapRecords (43 instructions). Swaps two0x54-byte records through the original frame. */
void port_List_SwapRecords(CPUState* ctx){
    u32 self=ctx->gpr[3];s32 i=(s32)ctx->gpr[4],j=(s32)ctx->gpr[5],n=(s32)g_u32(ctx,self+VSORT_COUNT);
    /* three-way swap through a stack copy of record i */
    if(i<0||n<=i||j<0||n<=j)return;u32 sp=port_frame_enter(ctx,0x70),base=g_u32(ctx,self+VSORT_RECORDS),a=base+(u32)i*0x54;
    for(u32 o=0;o<0x54;o+=4)g_w32(ctx,sp+8+o,g_u32(ctx,a+o));
    guest_call(ctx,PSO3_Struct54_CopyRows,a,base+(u32)j*0x54);guest_call(ctx,PSO3_Struct54_CopyRows,g_u32(ctx,self+VSORT_RECORDS)+(u32)j*0x54,sp+8);port_frame_leave(ctx,0x70);
}

/** 8017675C PSO3_Window_BuildPlayerListMenuF (43 instructions). Two-item menu (texts0x8C/0x8D) at layout widget0x8A. */
void port_Window_BuildPlayerListMenuF(CPUState* ctx){
    u32 t=guest_call(ctx,PSO3_Text_GetGroup2,0x4D),pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0x8A),w=guest_call(ctx,PSO3_TWindowMenu_CreateWithScroll_Thunk,pos,2,t);
    /* the two items */
    guest_call(ctx,PSO3_TWindow_AddItem,w,guest_call(ctx,PSO3_Text_GetGroup2,0x8C),6,5);guest_call(ctx,PSO3_TWindow_AddItem,w,guest_call(ctx,PSO3_Text_GetGroup2,0x8D),6,9);
    guest_call(ctx,PSO3_TWindowBase_SetFlag10,w);set_fpr(ctx,1,g_f32(ctx,F32_213_0_BELOW));guest_call(ctx,PSO3_TWindow_SetScrollTop,w);guest_call(ctx,PSO3_TWindow_LayoutEntriesScroll,w);guest_call(ctx,PSO3_TWindow_SetFlag30Bit19,w);ctx->gpr[3]=w;
}

/** 801C4A8C PSO3_TWindowDD_PushLevel (43 instructions). */
void port_TWindowDD_PushLevel(CPUState* ctx){
    /* retire the current level window, save the mode, step to the next level */
    u32 self=ctx->gpr[3],i=g_u32(ctx,self+WSEL_LEVEL);guest_call(ctx,PSO3_WEntryArray_FreeAndDelete,g_u32(ctx,self+(i<<2)+WSEL_LEVEL_WINDOWS));
    i=g_u32(ctx,self+WSEL_LEVEL);guest_call(ctx,PSO3_Ui_ApplyTwoB,self,g_u32(ctx,self+(i<<2)+WSEL_LEVEL_WINDOWS));
    i=g_u32(ctx,self+WSEL_LEVEL);g_w32(ctx,self+(i<<2)+WSEL_LEVEL_MODES,g_u32(ctx,self+WSEL_MODE));g_w32(ctx,self+WSEL_LEVEL,i+1);
    i=g_u32(ctx,self+WSEL_LEVEL);guest_call(ctx,PSO3_TWindowDD_FocusLevelWindow,self,g_u32(ctx,self+(i<<2)+WSEL_LEVEL_WINDOWS));
    /* shift mode and selection history */
    g_w32(ctx,self+WSEL_MODE,g_u32(ctx,self+WSEL_NEXT_MODE));g_w32(ctx,self+WSEL_HIST0,g_u32(ctx,self+WSEL_HIST1));g_w32(ctx,self+WSEL_HIST1,g_u32(ctx,self+WSEL_HIST2));
    g_w32(ctx,self+WSEL_HIST2,0xFFFFFFFFu);ctx->gpr[0]=0xFFFFFFFFu;ctx->gpr[3]=g_u32(ctx,self+WSEL_HIST1);
}

/* TWindowSubLog fields (named in readability round 3). */
enum {
    SUBLOG_PLAYER = 0x1C,   /* u32: player index (ctor arg, main menu +0x60) */
};

/** 80179840 PSO3_TWindowSubLog_Dtor (43 instructions). */
void port_TWindowSubLog_Dtor(CPUState* ctx){
    u32 self=ctx->gpr[3],flag=ctx->gpr[4];if(!self)return;g_w32(ctx,self+WIN_VTABLE_PTR,VTABLE_TWindowSubLog);
    /* release the owned objects in reverse order */
    u32 o=g_u32(ctx,self+SUBLOG_INPUT);if(o){guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,o);ctx->gpr[0]=0;g_w32(ctx,self+SUBLOG_INPUT,0);}
    o=g_u32(ctx,self+SUBLOG_LOG_VIEW);if(o){guest_call(ctx,PSO3_Window_Close,o);ctx->gpr[0]=0;g_w32(ctx,self+SUBLOG_LOG_VIEW,0);}
    o=g_u32(ctx,self+SUBLOG_PARENT);if(o){guest_call(ctx,PSO3_TWindowSubLog_ClearFlag4,o);guest_call(ctx,PSO3_TWindow_OpenWithSEViaThunk,g_u32(ctx,self+SUBLOG_PARENT));}
    guest_call(ctx,PSO3_Window_ApplyPreset_ThunkC,g_u32(ctx,self+SUBLOG_PLAYER));guest_call(ctx,PSO3_TObject_Dtor,self,0);if((s16)flag>0)guest_call(ctx,PSO3_Heap_Free,self);ctx->gpr[3]=self;
}

/** 80025258 PSO3_Scene_SendChatMessage (44 instructions). Filtered text in the original frame; sends in scene15, else logs. */
void port_Scene_SendChatMessage(CPUState* ctx){
    u32 text=ctx->gpr[3],c=guest_call(ctx,PSO3_PlayerBattleCtx_GetIfNotInBattle,g_u32(ctx,G_GAME_HUD_SEAT));if(!c)return;u32 sp=port_frame_enter(ctx,0x120),buf=sp+0x18;
    /* mask bad words into the frame buffer; non-empty text is queued */
    guest_call(ctx,PSO3_WordFilter_MaskBadWords,text,buf);if(g_s8(ctx,buf)){guest_call(ctx,PSO3_QuestThread_CreateAndCopy,buf);
        if((s32)guest_call(ctx,PSO3_Scene_GetCurrent_8000E9C8)==0xF){u32 r=guest_call(ctx,PSO3_Struct_InitFromArgs,sp+8,0,0),a=g_u32(ctx,r),b=g_u32(ctx,r+4);
            g_w32(ctx,sp+0x10,a);g_w32(ctx,sp+0x14,b);ctx->gpr[0]=b;guest_call(ctx,PSO3_Net_Snd06_Chat,g_u32(ctx,G_NET_OBJECT),sp+0x10,buf,a);}
        /* other scenes: post to the local chat log */
    else{u32 x=guest_call(ctx,PSO3_Object_GetLow16Of4,c);guest_call(ctx,PSO3_ChatLog_Post,x,buf,0xCB);}}
    else ctx->gpr[0]=0;
    port_frame_leave(ctx,0x120);
}

/** 801C8368 PSO3_TWindowDD_GetSentenceTemplateIndex (44 instructions). Odd base by layout mode, +1 with a target. */
void port_TWindowDD_GetSentenceTemplateIndex(CPUState* ctx){
    u32 self=ctx->gpr[3];s32 m=(s32)guest_call(ctx,PSO3_TWindowDD_GetLayoutMode);u32 base=m==0?1:m==1?3:m==2?5:m==3?7:m==4?9:m==5?0xB:0;
    /* +1 when the target field is set */
    u32 t=guest_call(ctx,PSO3_Object_Check1cNotMinus1,self)?1:0;ctx->gpr[3]=base+t;
}

/** 8016DE04 PSO3_TVerticalMenuWindow_OnConfirm (44 instructions). Error sound on a locked entry. */
void port_TVerticalMenuWindow_OnConfirm(CPUState* ctx){
    u32 self=ctx->gpr[3],e=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,(u32)g_s16(ctx,self+WIN_CUR_ENTRY));
    if(!guest_call(ctx,PSO3_Object_Mask2_4)||guest_call(ctx,PSO3_Object_Mask2_80B,e)){guest_call(ctx,PSO3_SE_Play_80130608,0x51437,0,0,0);return;}
    /* confirm sound unless silent, mark confirmed, refresh widget */
    if(!(g_u16(ctx,self+VMENU_FLAGS)&0x100))guest_call(ctx,PSO3_SE_Play_80130608,0x51424,0,0,0);
    u32 h=g_u16(ctx,self+VMENU_FLAGS)|2;g_w16(ctx,self+VMENU_FLAGS,h);ctx->gpr[0]=h;u32 w=g_u32(ctx,self+VMENU_WIDGET);ctx->gpr[3]=w;if(w)guest_call(ctx,PSO3_Widget_SetByte18AndRefresh,w,2);
}

/** 8016F0D8 PSO3_TWindowMenuInfomation_Ctor (44 instructions). Entries stacked 0x14 apart. */
void port_TWindowMenuInfomation_Ctor(CPUState* ctx){
    u32 self=ctx->gpr[3],n=ctx->gpr[4],sp=port_frame_enter(ctx,0x40);g_w32(ctx,self,g_u32(ctx,G_TWINDOWMENUINFOMATION_CLASS_NAME_PTR));
    g_w16(ctx,self+WIN_FILL_INDEX,0);g_w16(ctx,self+WIN_CUR_ENTRY,0);g_w16(ctx,self+WIN_ENTRY_COUNT,n);g_w16(ctx,self+WINDOW_FLAGS,0);g_w32(ctx,self+WIN_CURSOR_ALT,0);g_w32(ctx,self+0x80,0);
    /* entry i sits at Y = i*0x14 */
    union{u64 u;f64 d;}m={((u64)g_u32(ctx,I2D_MAGIC_3370)<<32)|g_u32(ctx,I2D_MAGIC_3370+4)};
    for(u32 i=0;i<n;++i){u32 e=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,i);g_w32(ctx,sp+0xC,i*0x14);g_w32(ctx,sp+8,I2D_EXP_HI);
        union{u64 u;f64 d;}x={((u64)I2D_EXP_HI<<32)|(i*0x14)};ctx->fpr[0]=x.d;f64 y=(f32)(x.d-m.d);set_fpr(ctx,0,y);write_f32(ctx,e+WENTRY_Y,y);}
    set_fpr(ctx,1,g_f32(ctx,F32_400_0_BELOW));guest_call(ctx,PSO3_TWindowBase_SetPriorityAndReinsert,self);port_frame_leave(ctx,0x40);
}

/** 80155134 PSO3_NetCb_ChatReceived (45 instructions). Posts a received chat line for the sender's slot. */
void port_NetCb_ChatReceived(CPUState* ctx){
    u32 pkt=ctx->gpr[3],w=g_u32(ctx,G_WINCTRL_INSTANCE);ctx->gpr[0]=w;if(!w)return;u32 sp=port_frame_enter(ctx,0x20);
    u32 s=guest_call(ctx,PSO3_BattleHud_SetStageText,w,ctx->gpr[4],sp+8);s32 busy=g_s16(ctx,G_CITY_WARP_FLAG);ctx->gpr[0]=(u32)busy;
    if(!busy&&s){u32 id=g_u32(ctx,pkt+4),i=0;
        /* find the slot of the sender id, then post the line */
    for(;i<0xC;++i){u32 c=guest_call(ctx,PSO3_PlayerBattleCtx_GetIfNotInBattle,i);if(c&&guest_call(ctx,PSO3_Object_Get8)==id)break;}
        if(i<0xC){guest_call(ctx,PSO3_Str_CopyN3,i&0xFFFF,s);u32 f=g_u32(ctx,sp+8)|0xCB;ctx->gpr[0]=g_u32(ctx,sp+8);guest_call(ctx,PSO3_ChatLog_Post,i&0xFFFF,s,f);}}
    port_frame_leave(ctx,0x20);
}

/* TWindowSubSymbolChat fields (named in readability round 3). */
enum {
    SYMCHAT_CONFIRM_PARENT = 0x24,   /* ptr: ctor arg, parent given to the overwrite popup */
    SYMCHAT_CALLBACK_WINDOW = 0x5C,   /* ptr: draw-callback object, closed in the dtor */
};

/** 8017F2F8 PSO3_TWindowSubSymbolChat_Ctor (45 instructions). Registers itself as the global symbol-chat owner. */
void port_TWindowSubSymbolChat_Ctor(CPUState* ctx){
    u32 self=ctx->gpr[3],a=ctx->gpr[4],b=ctx->gpr[5];guest_call(ctx,PSO3_TObject_Ctor_80134A60);g_w32(ctx,self+WIN_VTABLE_PTR,VTABLE_TWindowSubSymbolChat);
    g_w32(ctx,self,g_u32(ctx,G_TWINDOWSUBSYMBOLCHAT_CLASS_NAME_PTR));g_w32(ctx,self+SYMCHAT_PARENT,a);g_w32(ctx,self+SYMCHAT_CONFIRM_PARENT,b);
    static const u32 z[]={SYMCHAT_PREVIEW,SYMCHAT_PREVIEW_B,SYMCHAT_MENU,SYMCHAT_MAIN_MENU,SYMCHAT_FACE_WINDOW,SYMCHAT_PARTS_LIST,SYMCHAT_PARTS_SET,SYMCHAT_HELP,SYMCHAT_CONFIRM,SYMCHAT_SOUND_WINDOW,SYMCHAT_KEYBOARD,SYMCHAT_SYMBOL};for(u32 i=0;i<sizeof(z)/sizeof(z[0]);++i)g_w32(ctx,self+z[i],0);
    g_w8(ctx,G_SYMCHAT_SELECTED_BYTE,0);g_w32(ctx,G_SD_SYMCHAT_MODE_WORD,0);g_w32(ctx,G_SYMCHAT_MODE_WORD2,0);g_w32(ctx,self+SYMCHAT_SLOT_ID,0);g_w32(ctx,G_SYMCHAT_GLOBAL_SLOT,self);
    g_w32(ctx,self+SYMCHAT_CALLBACK_WINDOW,guest_call(ctx,PSO3_TWindowCallBack_Create_Thunk,PSO3_Ui_DrawSprite2DAlt_Thunk));ctx->gpr[0]=0;g_w8(ctx,self+SYMCHAT_STATE,0);ctx->gpr[3]=self;
}

/* TWindowMessage fields (named in readability round 3). */
enum {
    TWIN_NEXT_Y = 0x84,   /* f32 y where the next line goes */
};

/** 8016FA14 PSO3_TWindow_SetTextInEntry (45 instructions). Scrolls every line up by the new line's height. */
void port_TWindow_SetTextInEntry(CPUState* ctx){
    u32 self=ctx->gpr[3],line=ctx->gpr[4];f64 d=(f32)(g_f32(ctx,F32_2_0_BELOW)+g_f32(ctx,line+WENTRY_H));
    /* d = line height + 2.0 gap; move scroll and all entries up by d */
    write_f32(ctx,self+MSGLOG_SCROLL_A,(f32)(g_f32(ctx,self+MSGLOG_SCROLL_A)-d));write_f32(ctx,self+MSGLOG_SCROLL_B,(f32)(g_f32(ctx,self+MSGLOG_SCROLL_B)-d));write_f32(ctx,self+TWIN_NEXT_Y,(f32)(g_f32(ctx,self+TWIN_NEXT_Y)-d));
    for(s32 i=0;i<(s32)g_u32(ctx,self+LOG_LINE_COUNT);++i){u32 e=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,(u32)i);write_f32(ctx,e+WENTRY_Y,(f32)(g_f32(ctx,e+WENTRY_Y)-d));}
    /* new line starts at Y 0 with height 0, then gets its text */
    u32 z=g_u32(ctx,F32_0_0_5BDC);set_fpr(ctx,0,g_f32(ctx,F32_0_0_5BDC));g_w32(ctx,line+WENTRY_Y,z);g_w32(ctx,line+WENTRY_H,z);guest_call(ctx,PSO3_WEntry_SetText_Thunk,line,0);
}
