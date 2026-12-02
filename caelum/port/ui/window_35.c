/* Batch35: message log/page windows, com card and help windows, word-select pages and window constructors. */
#include "port.h"

/* Common window object fields (offsets from the object pointer) */
enum {
    WINDOW_VTABLE = 0x18,           /* vtable pointer of every TObject-derived window */
    WINDOW_FLAGS = 0x30,            /* u32 window flags: 0x40 scroll helper, 0x800 skip frame, 0x20000 footer */
    WINDOW_TARGET_Y = 0x40,         /* f32 y the window animates to */
    WINDOW_STATE = 0x54,            /* u32 animation state (3 = closing) */
    WINDOW_SCROLL_HELPER = 0x84,    /* ptr WinScroll helper (TWindow_CreateHelper84) */
    WINDOW_RANGE_HELPER = 0x88,     /* ptr range helper (TWindow_UpdateHelper88) */
    WMENU_FLAGS16 = 0x74,           /* u16 menu flags: 1 wrap stops, 2 refresh, 4 cancelled, 8 muted, 0x20 closing */
    WMENU_ITEM_COUNT = 0x76,        /* s16 entries filled so far */
    WMENU_CURSOR = 0x78,            /* s16 selected entry */
    WMENU_ENTRY_COUNT = 0x7A,       /* s16 number of entries */
    WMENU_REMEMBERED_INDEX = 0x7C,  /* s16 remembered cursor index */
    WINDOW_PARTS = 0x24,            /* window parts record handed to WinParts_UpdateAll */
    WMENU_SCROLL_STATE = 0x6C,      /* scroll record handed to the scrollbar draw */
    MSGLOG_HEIGHT = 0x50,           /* f32 TWindowMessageLog height */
    MSGLOG_SCROLL_A = 0x88,         /* f32 TWindowMessageLog scroll position */
    MSGLOG_SCROLL_B = 0x70,         /* f32 TWindowMessageLog second scroll position */
    WIN_REVEAL = 0x60,              /* text reveal / fade counter, 0x01000000 = restart */
    WMENU_SCROLLBAR = 0x94,         /* message log: scroll bar data */
    INFOBOARD_SELECTED = 0x24,      /* u32 selected board record (-1 none) */
    KEYBOARD_FLAGS = 0x64,          /* u32 soft keyboard flags (0x10 candidate shown) */
    KEYBOARD_CANDIDATE = 0x70,      /* ptr candidate window */
    DECKEDIT_FLAGS = 0x63C          /* u32 deck edit flags (0x20 pending sound) */
};
/* Names shared with the other port files (same field, same class, same spelling) */
enum {
    WINDOW_ROWCOUNT = 0x20,         /* s16 row count handed to the scroll helper */
    WINDOW_ENTRY_TABLE = 0x84,      /* table of 8-byte entries (flag word first) */
    COMCARD_ROOM_ENTRY = 0x24,      /* TWindowComCard: room entry record (name text) */
    HELPKEY_KEY = 0x64,             /* TWindowHelpKey: key shown */
    USERSORT_MODE = 0x64,           /* TWindowUserSort: sort mode */
    USERSORT_ENTRIES = 0x24,        /* TWindowUserSort: entry texts */
    EFFECTLIGHT_POS = 0x1C,         /* TWindowEffectLight: position (vec2) */
    EFFECTLIGHT_KIND = 0x24,        /* u16 effect kind */
    EFFECTLIGHT_FRAMES = 0x26,      /* s16 frames the effect light has lived */
    EFFECTLIGHT_ARG = 0x28,         /* constructor argument */
    INPUTNUM_BUFFER = 0x74,         /* TWindowInputNumber: owned buffer, freed in the destructor */
    BALLOON_COLOR = 0x8C,           /* TChatBalloonBase / TWindowFukidasi: colour of the player */
    SCROLLLIST_ID_TABLE = 0x84,     /* TScrollListWindow: id table */
    SHOPSEQ_NPC = 0x24,             /* TShopSequence: npc */
    SHOPSEQ_MESSAGE_WINDOW = 0x28,  /* TShopSequence: message window */
    DELCARD_CARD = 0x1E,            /* TWindowDeleteCardCtrl: s16 card */
    DELCARD_PLAYER = 0x28,          /* player whose battle stats are read and written */
    HELPCARD_PANEL = 0x30,          /* TWindowHelpCard: panel object */
    MAINMENU_FLAGS = 0x58,          /* TWindowMainMenu: flags */
    MMENU_DEPTH = 0x5C,             /* s16 number of pages entered */
    MAINMENU_ARG = 0x60,            /* constructor argument r5 (player) */
    MMENU_PAGE = 0x68,              /* current page */
    MAINMENU_CUR_OBJ = 0x30,        /* current subwindow object */
    MMENU_MESSAGE_WIN = 0x24,       /* TWindowMainMenu: message window */
    MMENU_STATUS_WIN = 0x28,        /* status window */
    MMENU_KEYS_WIN = 0x2C,          /* keys window */
    DECKEDIT_STATE = 0x128,         /* TCDeckEdit sub-menu: state */
    DECKEDIT_DECK_LAYER = 0xB0,     /* TCDeckEdit: deck layer object */
    DECKEDIT_SELECTED = 0xC4,       /* TCDeckEdit: the chosen kind */
    WDD_ROW_INDEX = 0x20,           /* TWindowDD: current row */
    WDD_ROWS = 0x24,                /* row objects */
    WDD_CHILDREN = 0x28,            /* child windows */
    WDD_PREVIEW_VALUE = 0x7C,       /* preview / level window object */
    WDD_SENTENCE = 0xC4,            /* sentence record */
    WORDSEL_PAGE_MODE = 0xB0,       /* page mode */
    WORDSEL_TITLE = 0x6C,           /* title string */
    KB_TEXT = 0x70,                 /* TWindowKeyBoardBase: typed text */
    KB_COMP_TEXT = 0x88,            /* IME composition text */
    COMLIST_PAGER = 0x98,           /* TWindowSubComCardList: page counter object */
    SHORTCUTLIST_PAGE_LIST = 0x8C,  /* TWindowSubShortCutList: TWindowList page window */
    SHORTCUT_LIST_WIN = 0x2C,       /* TWindowSubShortCut: owned windows 0x2C..0x3C */
    SHORTCUT_EDIT_WIN = 0x3C
};
#define INFOBOARD_RECORD_SIZE 0xBCu /* bytes per board record */
#define INFOBOARD_TEXT_OFFSET 0x14u /* text inside a board record */
#define SE_CANCEL 0x51426u          /* window cancel sound */
#define SE_CURSOR_MOVE 0x51433u     /* menu cursor step sound */
#define SE_51424 0x51424u           /* window select sound */
#define SE_5145C 0x5145Cu           /* deck edit pending sound */

/* f32 constant pool entries (offsets below GUEST_R2) */
#define NPCWIN_OFFSET_X 0x3CC0      /* f32 332.0: NPC window offset x */
#define NPCWIN_OFFSET_Y 0x3CBC      /* f32 80.0: NPC window offset y */
#define WS_STRING_LINE_STEP 0x4C70  /* f32 1.0: draw y step per line */
#define WS_STRING_RESET_VALUE 0x4DB0 /* u32 6: value set after reset */
#define WS_SCROLLBAR_6_0 0x4C90     /* f32 6.0 */
#define WS_SCROLLBAR_0_0 0x4CB0     /* f32 0.0 */
#define WS_LEVEL_PROGRESS 0x4DAC    /* f32 6.0: level window progress value */
#define ROWS_HALF 0x4C28            /* f32 0.5 */
#define ROWS_20_0 0x4DE0            /* f32 20.0 */
#define MSGLOG_ZERO 0x5BB8          /* f32 0.0: no height change */
#define WMENU_CLOSE_Y_BASE 0x5C8C   /* f32 20.0: close y added to the last entry y */
#define WMENU_CLOSE_Y_SCROLL 0x5C88 /* f32 6.0: extra close y with scroll helper */
#define WIN_CLOSE_Y_BASE 0x6158     /* f32 20.0: close y added to the entry y */
#define WIN_CLOSE_Y_SCROLL 0x6154   /* f32 6.0: extra close y with scroll helper */
#define HELPER88_MARGIN_8_0 0x5C60  /* f32 8.0 */
#define HELPER88_MARGIN_5_0 0x5C5C  /* f32 5.0 */
#define RANGE_BASE_0 0x5C58         /* u32 0: range start */
#define RANGE_MARGIN_20_0 0x5C54    /* f32 20.0 */
#define RANGE_TITLE_6_0 0x5C50      /* f32 6.0: shrink for the title flag */
#define RANGE_FOOTER_12_0 0x5C4C    /* f32 12.0: shrink for the footer flag */
#define MENU_BOTTOM_213_0 0x5A10    /* f32 213.0 */
#define MENU_BOTTOM_64_0 0x5A08     /* f32 64.0 */
#define POPUP_WIDTH_205_0 0x59A0    /* f32 205.0 */
#define BAR_INSET_17_0 0x5AB8       /* f32 17.0 */
#define BAR_INSET_7_0 0x5ABC        /* f32 7.0 */
#define BAR_ZERO 0x5AE8             /* u32 0 */
#define BAR_INSET_34_0 0x5AB4       /* f32 34.0 */
static void set_fpr(CPUState* ctx,int r,double v){ctx->fpr[r]=v;ctx->ps1[r]=v;}

/* destructor shape: vtable at +0x18, base destructor with 0, free when the signed delete flag is positive */
static void dtor35(CPUState* ctx,u32 vtable,u32 base){
    u32 self=ctx->gpr[3],flag=ctx->gpr[4];if(!self)return;
    g_w32(ctx,self+WINDOW_VTABLE,vtable);guest_call(ctx,base,self,0);if((s16)flag>0)guest_call(ctx,PSO3_Heap_Free,self);ctx->gpr[3]=self;
}
/* the same with a helper buffer at `field` released (with 1) first */
static void dtorbuf35(CPUState* ctx,u32 vtable,u32 field,u32 freefn,u32 base){
    u32 self=ctx->gpr[3],flag=ctx->gpr[4];if(!self)return;
    g_w32(ctx,self+WINDOW_VTABLE,vtable);guest_call(ctx,freefn,g_u32(ctx,self+field),1);guest_call(ctx,base,self,0);
    if((s16)flag>0)guest_call(ctx,PSO3_Heap_Free,self);ctx->gpr[3]=self;
}
/* cancel soundSE_CANCEL and flag4 unless flag8 is set or `fn` says the window is locked */
static void cancel35(CPUState* ctx,u32 fn,u32 quiet){
    u32 self=ctx->gpr[3],f=g_u16(ctx,self+WMENU_FLAGS16)&8;ctx->gpr[0]=f;if(f)return;if(guest_call(ctx,fn))return;
    if(!(g_u16(ctx,self+WMENU_FLAGS16)&quiet))guest_call(ctx,PSO3_SE_Play_80130608,SE_CANCEL,0,0,0);
    u32 h=g_u16(ctx,self+WMENU_FLAGS16)|4;g_w16(ctx,self+WMENU_FLAGS16,h);ctx->gpr[0]=h;
}

/** 80170D0C PSO3_TWindowMessageLog_Render (26 instructions). The frame is skipped while flag0x800 is set. */
void port_TWindowMessageLog_Render(CPUState* ctx){
    /* build draw params, draw the frame unless skipped, update the parts, then the scroll bar */
    u32 self=ctx->gpr[3],p=guest_call(ctx,PSO3_TWindow_BuildDrawParamsScrolled),f=g_u32(ctx,self+WINDOW_FLAGS)&0x800;ctx->gpr[0]=f;
    if(!f)guest_call(ctx,PSO3_TWindow_DispatchByFlag80000,self,p);guest_call(ctx,PSO3_WinParts_UpdateAll,self,self+WINDOW_PARTS,p);guest_call(ctx,PSO3_TWindowMenu_DrawScrollbarIfNeeded,g_u32(ctx,self+WMENU_SCROLLBAR),p,self+WMENU_SCROLL_STATE);
}

/* TWindowSubInformationBoard fields (named in readability round 3). */
enum {
    BOARD_SIDE_WINDOW = 0x34,   /* ptr help text window that receives the lines */
};

/** 801CBA18 PSO3_TWindowSubInformationBoard_ShowSelectedMessage (26 instructions). Board records of0xBC bytes, text at +0x14. */
void port_TWindowSubInformationBoard_ShowSelectedMessage(CPUState* ctx){
    /* ignore unchanged or invalid index; remember it and copy that board record text into the line buffer */
    u32 self=ctx->gpr[3],i=ctx->gpr[4],cur=g_u32(ctx,self+INFOBOARD_SELECTED);ctx->gpr[0]=cur;if(cur==i||i==0xFFFFFFFFu)return;
    u32 d=guest_call(ctx,PSO3_TWindowSubInformationBoard_GetBoardData);ctx->gpr[0]=d;if(!d)return;
    g_w32(ctx,self+INFOBOARD_SELECTED,i);guest_call(ctx,PSO3_TWindow_AddLine,g_u32(ctx,self+BOARD_SIDE_WINDOW),d+i*INFOBOARD_RECORD_SIZE+INFOBOARD_TEXT_OFFSET,0x80);
}

/** 8015465C PSO3_TWindowComCard_Ctor (26 instructions). */
void port_TWindowComCard_Ctor(CPUState* ctx){
    u32 self=ctx->gpr[3],pos=ctx->gpr[4],slot=ctx->gpr[5];guest_call(ctx,PSO3_TWindowEntryBase_Ctor,self,G_COMCARD_WINDOW_DESC,4,pos);
    g_w32(ctx,self+WINDOW_VTABLE,VTABLE_TWindowComCard);g_w32(ctx,self,g_u32(ctx,G_TWINDOWCOMCARD_CLASS_NAME_PTR));guest_call(ctx,PSO3_TWindowComCard_FillRoomEntry,self+COMCARD_ROOM_ENTRY,slot);ctx->gpr[3]=self;
}

/** 8016D784 PSO3_TWindow_PlaySEAndGetEntry (26 instructions). */
void port_TWindow_PlaySEAndGetEntry(CPUState* ctx){
    u32 self=ctx->gpr[3],se=ctx->gpr[4],e=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,(u32)g_s16(ctx,self+WMENU_CURSOR));
    if(guest_call(ctx,PSO3_Object_Mask2_80B))return;if(se)guest_call(ctx,PSO3_SE_Play_80130608,SE_51424,0,0,0);guest_call(ctx,PSO3_Object_Normalize21Down,e);
}

/** 801C3A6C PSO3_WordSelect_PageHandlerI (26 instructions). Confirm sends, cancel returns to the word list. */
void port_WordSelect_PageHandlerI(CPUState* ctx){
    u32 self=ctx->gpr[3];guest_call(ctx,PSO3_TWindowDD_UpdateHighlightField);
    if(guest_call(ctx,PSO3_TWindowDD_IsConfirmPressed,self)){guest_call(ctx,PSO3_TWindowDD_PlayConfirmSE);guest_call(ctx,PSO3_TWindowDD_FinishSend,self);}
    else if(guest_call(ctx,PSO3_TWindowDD_IsCancelPressed,self)){guest_call(ctx,PSO3_TWindowDD_PlayCancelSE);guest_call(ctx,PSO3_WordSelect_EnterWordListPage,self);}
}

/** 8016E0B4 PSO3_TWindow_CreateHelper84 (26 instructions). Scroll helper created once. */
void port_TWindow_CreateHelper84(CPUState* ctx){
    /* create the scroll helper once and mark the window as having one */
    u32 self=ctx->gpr[3],pos=ctx->gpr[4],h=g_u32(ctx,self+WINDOW_SCROLL_HELPER);ctx->gpr[0]=h;if(h)return;
    u32 s=guest_call(ctx,PSO3_SysAlloc_8002C654,0x24);if(s)s=guest_call(ctx,PSO3_WinScroll_Ctor,s,pos,(u32)g_s16(ctx,self+WINDOW_ROWCOUNT));
    g_w32(ctx,self+WINDOW_SCROLL_HELPER,s);u32 f=g_u32(ctx,self+WINDOW_FLAGS)|0x40;g_w32(ctx,self+WINDOW_FLAGS,f);ctx->gpr[0]=f;
}

/** 801787E8 PSO3_TWindowSubComCardList_Dtor (26 instructions). */
void port_TWindowSubComCardList_Dtor(CPUState* ctx){dtorbuf35(ctx,VTABLE_TWindowSubComCardList,COMLIST_PAGER,PSO3_SysFree_Thunk31,PSO3_TWindowMenu_Dtor);}

/** 802E7898 PSO3_TWindowHelpKey_Ctor (26 instructions). Layout widget0x1B. */
void port_TWindowHelpKey_Ctor(CPUState* ctx){
    u32 self=ctx->gpr[3],key=ctx->gpr[4],pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0x1B);guest_call(ctx,PSO3_TWindowEntryBase_Ctor,self,G_WINDOW_HELPKEY_LAYOUT,4,pos);
    g_w32(ctx,self+WINDOW_VTABLE,VTABLE_TWindowHelpKey);u32 vt=g_u32(ctx,G_TWINDOW_HELP_KEY_VTABLE_PTR);g_w32(ctx,self,vt);g_w32(ctx,self+HELPKEY_KEY,key);ctx->gpr[0]=vt;ctx->gpr[3]=self;
}

/* TKeyBoardControl fields (named in readability round 3). */
enum {
    KBCTL_MODE_BITS = 0x1C,   /* u16 flag bits (bit 4 = closing, bit 1) */
    KBCTL_HARD_KB = 0x24,   /* -> TWindowKeyBoardHard */
    KBCTL_SOFT_KB = 0x28,   /* -> TWindowKeyBoardSoft (keyboard window) */
};

/** 8008C62C PSO3_TWindow_OpenWithSE_Thunk (26 instructions). Reopens a closing window and its widget. */
void port_TWindow_OpenWithSE_Thunk(CPUState* ctx){
    u32 self=ctx->gpr[3],h=g_u16(ctx,self+KBCTL_MODE_BITS);ctx->gpr[3]=h;ctx->gpr[0]=h&4;if(!(h&4))return;
    g_w16(ctx,self+KBCTL_MODE_BITS,h&~4u);u32 w=g_u32(ctx,self+KBCTL_HARD_KB);ctx->gpr[3]=w;if(w)guest_call(ctx,PSO3_Object_Clear64BitsB,w);
    u32 f=g_u16(ctx,self+KBCTL_MODE_BITS)&1;ctx->gpr[0]=f;if(f)return;
    w=g_u32(ctx,self+KBCTL_SOFT_KB);ctx->gpr[3]=w;if(w)guest_call(ctx,PSO3_TWindow_OpenWithSE,w);
}

/** 80178640 PSO3_TWindowSubComCardList_CreateMenu (26 instructions). */
void port_TWindowSubComCardList_CreateMenu(CPUState* ctx){
    u32 a=ctx->gpr[3],b=ctx->gpr[4],c=ctx->gpr[5],d=ctx->gpr[6];guest_call(ctx,PSO3_Global_Store3At4B,7);u32 p=guest_call(ctx,PSO3_Heap_Alloc_80134514,0xAC);
    if(p)p=guest_call(ctx,PSO3_TWindowSubComCardList_BuildMenu,p,a,b,c,d);ctx->gpr[0]=p;ctx->gpr[3]=p;
}

/** 8017ADE0 PSO3_TWindowSubShortCutList_Dtor (26 instructions). */
void port_TWindowSubShortCutList_Dtor(CPUState* ctx){dtorbuf35(ctx,VTABLE_TWindowSubShortCutList,SHORTCUTLIST_PAGE_LIST,PSO3_SysFree_Thunk31,PSO3_TVerticalMenuWindow_Dtor);}

/** 801C1EF8 PSO3_TWindowEntryBase_CreateThunk (26 instructions). Parameters at 8046A590. */
void port_TWindowEntryBase_CreateThunk(CPUState* ctx){
    u32 self=ctx->gpr[3],t=G_TWINDOWENTRY_CREATETHUNK_CLASSINFO;guest_call(ctx,PSO3_TWindowEntryBase_Ctor,self,t+8,4,t);
    g_w32(ctx,self+WINDOW_VTABLE,t+0x1C);g_w32(ctx,self+0x64,1);g_w32(ctx,self+0x68,2);g_w32(ctx,self+0x6C,2);g_w32(ctx,self+WIN_REVEAL,0x01000000u);
    ctx->gpr[0]=0x01000000u;ctx->gpr[4]=2;ctx->gpr[5]=1;ctx->gpr[3]=self;
}

/** 8017D0C8 PSO3_TWindowSubStatusDisp_Dtor (26 instructions). */
void port_TWindowSubStatusDisp_Dtor(CPUState* ctx){dtorbuf35(ctx,VTABLE_TWindowSubStatusDisp,0x68,PSO3_SysFree_Thunk31,PSO3_TWindowEntryBase_Dtor);}

/** 801C9344 PSO3_TWindowDD_WS_String_SetTextFromTable (26 instructions). 1 when the text was set. */
void port_TWindowDD_WS_String_SetTextFromTable(CPUState* ctx){
    u32 s=g_u32(ctx,ctx->gpr[3]+WORDSEL_TITLE),r=0;
    if(s){u32 t=guest_call(ctx,PSO3_TextTable_GetString,ctx->gpr[4]);if(t){guest_call(ctx,PSO3_TWindowDD_WS_String_SetText,s,t);guest_call(ctx,PSO3_TWindowText_MeasureWrapDefault_Thunk,s);guest_call(ctx,PSO3_TWindowDD_WS_String_ResetPosAndSet54,s,g_u32(ctx,GUEST_R2-WS_STRING_RESET_VALUE));r=1;}}
    ctx->gpr[3]=r;
}

/* WindowDrawParams fields (named in readability round 3). */
enum {
    WINDRAW_OFFSET_Y = 0x14,   /* f32 y draw offset of the draw-params record */
};

/** 801C265C PSO3_TWindowDD_WS_String_Render (27 instructions). Advances the draw y by the line step. */
void port_TWindowDD_WS_String_Render(CPUState* ctx){
    u32 self=ctx->gpr[3],p=guest_call(ctx,PSO3_TWindow_BuildDrawParams_Thunk);guest_call(ctx,PSO3_Ui_BuildCornerQuads,self,p);guest_call(ctx,PSO3_TWindowDD_WS_String_DrawEntry,self,p);
    f64 y=g_f32(ctx,p+WINDRAW_OFFSET_Y),step=g_f32(ctx,GUEST_R2-WS_STRING_LINE_STEP);union{f32 f;u32 u;}v={(f32)(y+step)};set_fpr(ctx,1,y);set_fpr(ctx,0,v.f);g_w32(ctx,p+WINDRAW_OFFSET_Y,v.u);
    guest_call(ctx,PSO3_WinParts_UpdateAll,self,self+WINDOW_PARTS,p);
}

/** 801C9B9C PSO3_WordSelect_BuildPhraseDispatch (27 instructions). Phrase kind from r13-0x4A70. */
void port_WordSelect_BuildPhraseDispatch(CPUState* ctx){
    s32 k=(s32)g_u32(ctx,G_TEXTTBL_MODE);ctx->gpr[0]=(u32)k;
    guest_call(ctx,k==0?PSO3_WordSelect_BuildPhraseKind0:k==2?PSO3_WordSelect_BuildPhraseKind2:k==3?PSO3_WordSelect_BuildPhraseKind1_3:k==4?PSO3_WordSelect_BuildPhraseKind4:PSO3_WordSelect_BuildSentence);
}

/** 801C1F60 PSO3_TWindowEntryBase_Create (27 instructions). */
void port_TWindowEntryBase_Create(CPUState* ctx){u32 p=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x70);if(p)p=guest_call(ctx,PSO3_TWindowEntryBase_CreateThunk);ctx->gpr[0]=p;ctx->gpr[3]=p;}

/** 803043D8 PSO3_TWindowDeleteCardCtrl_CreateHelpCard (27 instructions). */
void port_TWindowDeleteCardCtrl_CreateHelpCard(CPUState* ctx){
    u32 self=ctx->gpr[3],p=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x34);
    if(p){u32 pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,2);p=guest_call(ctx,PSO3_TWindowHelpCard_Ctor,p,self,pos,g_u32(ctx,self+DELCARD_PLAYER));}
    guest_call(ctx,PSO3_TWindowTradeCtrl_Nop_2a00d0,p);ctx->gpr[0]=0xFFFFFFFFu;g_w16(ctx,self+DELCARD_CARD,0xFFFF);ctx->gpr[3]=p;
}

/** 8017065C PSO3_TWindowMessageLog_RebuildLines (27 instructions). Thirty saved lines at 804ACA78. */
void port_TWindowMessageLog_RebuildLines(CPUState* ctx){
    u32 self=ctx->gpr[3];for(u32 i=0;i<0x1E;++i){u32 s=g_u32(ctx,G_WIN_SUB_HEAP_TABLE+i*4);if(s)guest_call(ctx,PSO3_TWindowMessageLog_AddAndClamp,self,s);}
    guest_call(ctx,PSO3_TWindow_ResetLines,self);guest_call(ctx,PSO3_TWindowMessageLog_ClampScroll,self);
}

/** 80170E18 PSO3_TWindowMessageLog_Dtor (27 instructions). */
void port_TWindowMessageLog_Dtor(CPUState* ctx){
    u32 self=ctx->gpr[3],flag=ctx->gpr[4];if(!self)return;
    g_w32(ctx,self+WINDOW_VTABLE,VTABLE_TWindowMessageLog);guest_call(ctx,PSO3_SysFree_Thunk30,g_u32(ctx,self+WMENU_SCROLLBAR),1);guest_call(ctx,PSO3_TWindowMessageLog_ClearLogOption);
    guest_call(ctx,PSO3_TWindowMessage_Dtor,self,0);if((s16)flag>0)guest_call(ctx,PSO3_Heap_Free,self);ctx->gpr[3]=self;
}

/** 8018333C PSO3_TWindowUserSort_Ctor (27 instructions). */
void port_TWindowUserSort_Ctor(CPUState* ctx){
    u32 self=ctx->gpr[3],pos=ctx->gpr[4],mode=ctx->gpr[5];guest_call(ctx,PSO3_TWindowEntryBase_Ctor,self,G_WINDOWUSERSORT_POS,4,pos);
    g_w32(ctx,self+WINDOW_VTABLE,VTABLE_TWindowUserSort);g_w32(ctx,self,g_u32(ctx,G_TWINDOWUSERSORT_CLASS_NAME_PTR));g_w32(ctx,self+USERSORT_MODE,mode);guest_call(ctx,PSO3_TWindowUserSort_FillEntryTexts,self+USERSORT_ENTRIES,mode);ctx->gpr[3]=self;
}

/* TCShopDeckSequence fields (named in readability round 3). */
enum {
    SHOPDECK_NPC_WINDOW = 0x2C,   /* -> NPC/plain shop window created in state 1, opened in state 9 */
    SHOPDECK_CHILD = 0x44,   /* -> NPC talk object (NpcTalk_NewForArea 7) */
};

/** 8027195C PSO3_TCShopDeckSequence_State1_CreateNpcWindow (27 instructions). Window offset in the original frame. */
void port_TCShopDeckSequence_State1_CreateNpcWindow(CPUState* ctx){
    u32 self=ctx->gpr[3],sp=port_frame_enter(ctx,0x20);
    set_fpr(ctx,1,g_f32(ctx,GUEST_R2-NPCWIN_OFFSET_X));set_fpr(ctx,0,g_f32(ctx,GUEST_R2-NPCWIN_OFFSET_Y));g_w32(ctx,sp+8,g_u32(ctx,GUEST_R2-NPCWIN_OFFSET_X));g_w32(ctx,sp+0xC,g_u32(ctx,GUEST_R2-NPCWIN_OFFSET_Y));
    u32 pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0x2C);g_w32(ctx,self+SHOPDECK_NPC_WINDOW,guest_call(ctx,PSO3_TShopSequence_CreateNpcOrPlainWindow,self,pos,sp+8));
    guest_call(ctx,PSO3_TShopWindowBase_Set_20,self,2);g_w32(ctx,self+SHOPDECK_CHILD,guest_call(ctx,PSO3_NpcTalk_NewForArea,7));port_frame_leave(ctx,0x20);
}

/* TWindowMenu fields (named in readability round 3). */
enum {
    MENU_SUBOBJ = 0x90,   /* WinScroll object (0x24 bytes) drawn after the cursors */
};

/** 8016C804 PSO3_TWindowMenu_CreateWithScroll (28 instructions). */
void port_TWindowMenu_CreateWithScroll(CPUState* ctx){
    u32 pos=ctx->gpr[5],n=ctx->gpr[6];ctx->gpr[5]=n;u32 m=guest_call(ctx,PSO3_TWindowMenu_Create),s=guest_call(ctx,PSO3_SysAlloc_8002C654,0x24);
    if(s)s=guest_call(ctx,PSO3_WinScroll_Ctor,s,pos,n);g_w32(ctx,m+MENU_SUBOBJ,s);u32 f=g_u32(ctx,m+WINDOW_FLAGS)|0x40;g_w32(ctx,m+WINDOW_FLAGS,f);ctx->gpr[0]=f;ctx->gpr[3]=m;
}

/** 8016B860 PSO3_TWindow_PlaySEIfFlag2 (28 instructions). Silent while flag0x400 is set. */
void port_TWindow_PlaySEIfFlag2(CPUState* ctx){cancel35(ctx,PSO3_TWindowBase_GetFlag2,0x400);}

/** 801990C8 PSO3_TWindowEffectLight_Ctor (28 instructions). */
void port_TWindowEffectLight_Ctor(CPUState* ctx){
    u32 self=ctx->gpr[3],pos=ctx->gpr[4],kind=ctx->gpr[5],arg=ctx->gpr[6];guest_call(ctx,PSO3_TObject_Ctor_80134A60,self,g_u32(ctx,G_OBJ_LAYER_UI_MAIN));
    g_w32(ctx,self+WINDOW_VTABLE,VTABLE_TWindowEffectLight);g_w32(ctx,self,g_u32(ctx,G_CLASSNAME_TWINDOWEFFECTLIGHT));guest_call(ctx,PSO3_Vec2_Copy_8002AE98,self+EFFECTLIGHT_POS,pos);
    g_w16(ctx,self+EFFECTLIGHT_KIND,kind);g_w16(ctx,self+EFFECTLIGHT_FRAMES,0xFFFF);g_w32(ctx,self+EFFECTLIGHT_ARG,arg);ctx->gpr[0]=0xFFFFFFFFu;ctx->gpr[3]=self;
}

/** 8016DFCC PSO3_TWindowMenu_IsEntrySelectable_Thunk (28 instructions). Moves the cursor down to the nearest selectable entry. */
void port_TWindowMenu_IsEntrySelectable_Thunk(CPUState* ctx){
    /* walk the index down until an entry is selectable, then store it as the cursor */
    u32 self=ctx->gpr[3],i=ctx->gpr[4];if((s16)i<0)return;s32 n=g_s16(ctx,self+WMENU_ENTRY_COUNT);ctx->gpr[0]=(u32)n;if((s16)i>=n)return;
    while(!guest_call(ctx,PSO3_TWindowMenu_IsEntrySelectable,self,(u32)(s32)(s16)i)){if((s16)i<=0)break;--i;}
    g_w16(ctx,self+WMENU_CURSOR,i);
}

/** 801C2454 PSO3_TWindowDD_WS_ScrollBar_Ctor (28 instructions). Parameters at 8046A5C8. */
void port_TWindowDD_WS_ScrollBar_Ctor(CPUState* ctx){
    u32 self=ctx->gpr[3],t=G_TWINDOWDD_WS_SCROLLBAR_CLASSINFO;guest_call(ctx,PSO3_TWindowEntryBase_Ctor,self,t+8,4,t);
    g_w32(ctx,self+WINDOW_VTABLE,t+0x1C);u32 vt=g_u32(ctx,G_CLASSDESC_TWINDOWDD_WS_SCROLLBAR),a=g_u32(ctx,GUEST_R2-WS_SCROLLBAR_6_0),b=g_u32(ctx,GUEST_R2-WS_SCROLLBAR_0_0);
    set_fpr(ctx,1,g_f32(ctx,GUEST_R2-WS_SCROLLBAR_6_0));set_fpr(ctx,0,g_f32(ctx,GUEST_R2-WS_SCROLLBAR_0_0));
    g_w32(ctx,self,vt);g_w32(ctx,self+0x68,a);g_w32(ctx,self+0x6C,a);g_w32(ctx,self+0x70,b);g_w32(ctx,self+WIN_REVEAL,0x01000000u);
    ctx->gpr[0]=0x01000000u;ctx->gpr[4]=vt;ctx->gpr[3]=self;
}

/* GameData fields (named in readability round 3). */
enum {
    GAMEDATA_OWN_BOARD_MESSAGE = 0x109C,   /* char[0xAC] own information board message (filtered) */
};

/** 801CB0C0 PSO3_TWindowSubInformationBoard_SetOwnMessage (28 instructions). Filtered copy into the game data, 0xAB bytes. */
void port_TWindowSubInformationBoard_SetOwnMessage(CPUState* ctx){
    u32 text=ctx->gpr[3],dst=guest_call(ctx,PSO3_GetCurrentGameData,0xFFFF)+GAMEDATA_OWN_BOARD_MESSAGE,buf=guest_call(ctx,PSO3_StrBuf_GetBase);
    guest_call(ctx,PSO3_WordFilter_MaskBadWords,text,buf);buf=guest_call(ctx,PSO3_StrBuf_GetBase);guest_call(ctx,SDK_strncpy,dst,buf,0xAB);
    g_w8(ctx,dst+0xAB,0);u32 f=g_u32(ctx,G_INFOBOARD_FLAGS)|1;g_w32(ctx,G_INFOBOARD_FLAGS,f);ctx->gpr[0]=f;
}

/* TCDeckEdit_SubMenu_SelectCard fields (named in readability round 3). */
enum {
    SELCARD_GLOBAL_HELD = 0x3C,   /* u32 nonzero: dtor runs DeleteGlobal42A0 */
};

/** 80284AA0 PSO3_TCDeckEdit_SubMenu_SelectCard_Dtor (28 instructions). */
void port_TCDeckEdit_SubMenu_SelectCard_Dtor(CPUState* ctx){
    u32 self=ctx->gpr[3],flag=ctx->gpr[4];if(!self)return;
    g_w32(ctx,self+WINDOW_VTABLE,VTABLE_TCDeckEdit_SubMenu_SelectCard);u32 g=g_u32(ctx,self+SELCARD_GLOBAL_HELD);ctx->gpr[0]=g;if(g)guest_call(ctx,PSO3_TCDeckEdit_DeleteGlobal42A0);
    guest_call(ctx,PSO3_Object_DeleteTwo);guest_call(ctx,PSO3_TObject_Dtor,self,0);if((s16)flag>0)guest_call(ctx,PSO3_Heap_Free,self);ctx->gpr[3]=self;
}

/** 80155ED0 PSO3_Window_CloseIfAlive_Thunk (28 instructions). */
void port_Window_CloseIfAlive_Thunk(CPUState* ctx){
    u32 id=ctx->gpr[3],a=ctx->gpr[4],b=ctx->gpr[5],w=g_u32(ctx,G_WINCTRL_INSTANCE);ctx->gpr[0]=w;ctx->gpr[7]=id;if(!w){ctx->gpr[3]=0;return;}
    u32 r=guest_call(ctx,PSO3_Window_CloseIfAlive,w,id);if(!r){ctx->gpr[3]=0;return;}guest_call(ctx,PSO3_TWindowChatLog_SetFlagsAndFree,r,a,b);ctx->gpr[3]=r;
}

/** 8015DD88 PSO3_TWindowInputNumber_Dtor (28 instructions). */
void port_TWindowInputNumber_Dtor(CPUState* ctx){
    u32 self=ctx->gpr[3],flag=ctx->gpr[4];if(!self)return;
    g_w32(ctx,self+WINDOW_VTABLE,VTABLE_TWindowInputNumber);u32 p=g_u32(ctx,self+INPUTNUM_BUFFER);if(p)guest_call(ctx,PSO3_SysFreeAndFree3,p,1);
    guest_call(ctx,PSO3_TWindowEntryBase_Dtor,self,0);if((s16)flag>0)guest_call(ctx,PSO3_Heap_Free,self);ctx->gpr[3]=self;
}

/** 80284F68 PSO3_TCDeckEdit_SubMenu_SelectCard_Create2 (28 instructions). Mode3 with stack flag1. */
void port_TCDeckEdit_SubMenu_SelectCard_Create2(CPUState* ctx){
    u32 a=ctx->gpr[3],b=ctx->gpr[4],c=ctx->gpr[5],sp=port_frame_enter(ctx,0x20),p=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x2570);
    if(p){g_w32(ctx,sp+8,1);p=guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectCard_Ctor,p,3,a,b,c,0,0,0);}ctx->gpr[0]=p;ctx->gpr[3]=p;port_frame_leave(ctx,0x20);
}

/** 8027DD40 PSO3_TCDeckEdit_MainMenu_Update (29 instructions). Pending sound bit0x20 plays SE_5145C once. */
void port_TCDeckEdit_MainMenu_Update(CPUState* ctx){
    /* run the state update, then play the pending sound once and clear its flag */
    u32 self=ctx->gpr[3];if(guest_call(ctx,PSO3_Object_Get63cBit0))return;guest_call(ctx,PSO3_CharCtl_TickState,self);guest_call(ctx,PSO3_TCDeckEdit_MainMenu_UpdateHelpLine,self);
    u32 f=g_u32(ctx,self+DECKEDIT_FLAGS)&0x20;ctx->gpr[0]=f;if(!f)return;
    guest_call(ctx,PSO3_SE_Play_80130608,SE_5145C,0,0,0);f=g_u32(ctx,self+DECKEDIT_FLAGS)&~0x20u;g_w32(ctx,self+DECKEDIT_FLAGS,f);ctx->gpr[0]=f;
}

/** 801C9F38 PSO3_Ui_BuildRows30 (29 instructions). Four0x30 rows from the row index, single precision. */
void port_Ui_BuildRows30(CPUState* ctx){
    u32 src=ctx->gpr[3],dst=ctx->gpr[4],lo=ctx->gpr[5]^0x80000000u,sp=port_frame_enter(ctx,0x10);
    g_w32(ctx,sp+0xC,lo);g_w32(ctx,sp+8,0x43300000u);
    f64 f1=(f32)(g_f32(ctx,GUEST_R2-ROWS_HALF)*g_f32(ctx,src+0xC)),f5=g_f32(ctx,src+0x2C),f3=(f32)(g_f32(ctx,src+4)+f1),f4=g_f32(ctx,GUEST_R2-ROWS_20_0),f2,f0,r;
    union{u64 u;f64 d;}m={((u64)g_u32(ctx,G_I2F_MAGIC_BUILD_ROWS)<<32)|g_u32(ctx,0x80413974u)},x={((u64)0x43300000u<<32)|lo};
    f2=(f32)(f1*f5);f4=(f32)(f4*f5);f2=(f32)(f3-f2);f0=(f32)(x.d-m.d);
    set_fpr(ctx,3,f3);set_fpr(ctx,5,f5);set_fpr(ctx,4,f4);ctx->fpr[1]=m.d;
    if(ppc_fma(ctx,f4,f0,f2,true,false,false,&r))f2=r;set_fpr(ctx,2,f2);f0=(f32)(f2+f4);set_fpr(ctx,0,f0);
    union{f32 f;u32 u;}a={(f32)f2},b={(f32)f0};for(u32 i=0;i<4;++i,dst+=0x30){g_w32(ctx,dst+4,a.u);g_w32(ctx,dst+0x1C,b.u);}
    ctx->gpr[0]=4;ctx->gpr[4]=dst;ctx->gpr[5]=0x43300000u;ctx->gpr[6]=0x80410000u;ctx->ctr=0;port_frame_leave(ctx,0x10);
}

/** 801707F8 PSO3_TWindowMessageLog_AnimateRectKeepScroll (29 instructions). Moves the scroll with the window height change. */
void port_TWindowMessageLog_AnimateRectKeepScroll(CPUState* ctx){
    /* run the rect animation, then shift scroll positions by the height change */
    u32 self=ctx->gpr[3];f64 old=g_f32(ctx,self+MSGLOG_HEIGHT);guest_call(ctx,PSO3_Window_AnimateRectStep);
    f64 d=(f32)(g_f32(ctx,self+MSGLOG_HEIGHT)-old),z=g_f32(ctx,GUEST_R2-MSGLOG_ZERO);set_fpr(ctx,1,d);set_fpr(ctx,0,z);if(z==d)return;
    union{f32 f;u32 u;}v={(f32)(g_f32(ctx,self+MSGLOG_SCROLL_A)-d)};g_w32(ctx,self+MSGLOG_SCROLL_A,v.u);
    v.f=(f32)(g_f32(ctx,self+MSGLOG_SCROLL_B)-d);g_w32(ctx,self+MSGLOG_SCROLL_B,v.u);set_fpr(ctx,0,v.f);guest_call(ctx,PSO3_TWindowMessageLog_ClampScroll,self);
}

/** 80175558 PSO3_TWindowSub_SyncSelection (29 instructions). Refills the com card for the own slot on change. */
void port_TWindowSub_SyncSelection(CPUState* ctx){
    u32 menu=ctx->gpr[3],card=ctx->gpr[4],last=ctx->gpr[5],slot=guest_call(ctx,PSO3_Lobby_GetPlayerSlot,0);if(!menu||!card)return;
    u32 e=guest_call(ctx,PSO3_Window_GetCurrentEntry,menu),prev=g_u32(ctx,last);ctx->gpr[0]=prev;ctx->gpr[4]=e;if(e==prev)return;
    g_w32(ctx,last,e);guest_call(ctx,PSO3_TWindowComCard_FillRoomEntryViaThunkB,card,e,slot);
}

/** 8016DA8C PSO3_TWindow_SetCardNameAndOwnedInEntry (29 instructions). Fills the next entry while any are left. */
void port_TWindow_SetCardNameAndOwnedInEntry(CPUState* ctx){
    /* fill the next entry and advance the fill counter while entries are left */
    u32 self=ctx->gpr[3],a=ctx->gpr[4],b=ctx->gpr[5],c=ctx->gpr[6],d=ctx->gpr[7],e8=ctx->gpr[8];s32 i=g_s16(ctx,self+WMENU_ITEM_COUNT),n=g_s16(ctx,self+WMENU_ENTRY_COUNT);ctx->gpr[0]=(u32)n;
    if(i>=n){ctx->gpr[4]=(u32)i;return;}
    u32 e=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,(u32)i);guest_call(ctx,PSO3_WEntry_SetCardNameAndOwned,e,a,b,c,d,e8);
    u32 next=(u32)g_s16(ctx,self+WMENU_ITEM_COUNT)+1;g_w16(ctx,self+WMENU_ITEM_COUNT,next);ctx->gpr[0]=next;
}

/* TWindow fields (named in readability round 3). */
enum {
    WINDOW_CONTENT_H = 0x80,   /* f32 summed content height / scroll range */
};

/** 8016BF1C PSO3_TWindow_SetScrollBottom (29 instructions). */
void port_TWindow_SetScrollBottom(CPUState* ctx){
    u32 self=ctx->gpr[3];f64 bottom=ctx->fpr[2];guest_call(ctx,PSO3_TWindow_SetScrollTop);
    f64 cur=g_f32(ctx,self+WINDOW_TARGET_Y);set_fpr(ctx,0,cur);if(!(cur<=bottom))guest_call(ctx,PSO3_SysAlloc_ThunkB,self);
    f64 m=g_f32(ctx,GUEST_R2-WMENU_CLOSE_Y_BASE);union{f32 f;u32 u;}v={(f32)bottom};g_w32(ctx,self+WINDOW_TARGET_Y,v.u);
    v.f=(f32)(bottom-m);g_w32(ctx,self+WINDOW_CONTENT_H,v.u);set_fpr(ctx,0,v.f);guest_call(ctx,PSO3_TWindow_SyncRectFromTarget_8014E8F0,self);guest_call(ctx,PSO3_Object_SendScrollToWidget,self);
}

/* TWindow fields (named in readability round 3). */
enum {
    WMENU_SUBOBJ = 0x7C,   /* -> optional widget refreshed by SetByte18AndRefresh */
};

/** 8016ED90 PSO3_TWindow_PlaySEAndRefreshWidget (29 instructions). */
void port_TWindow_PlaySEAndRefreshWidget(CPUState* ctx){
    /* play the select sound, flag the window for refresh and update its widget */
    u32 self=ctx->gpr[3];guest_call(ctx,PSO3_TWindowBase_GetEntry,self,(u32)g_s16(ctx,self+WMENU_CURSOR));if(guest_call(ctx,PSO3_Object_Mask2_80))return;
    guest_call(ctx,PSO3_SE_Play_80130608,SE_51424,0,0,0);u32 h=g_u16(ctx,self+WMENU_FLAGS16)|2;g_w16(ctx,self+WMENU_FLAGS16,h);ctx->gpr[0]=h;
    u32 w=g_u32(ctx,self+WMENU_SUBOBJ);ctx->gpr[3]=w;if(w)guest_call(ctx,PSO3_Widget_SetByte18AndRefresh,w,2);
}

/** 8016C290 PSO3_TWindowMenu_StartClose (29 instructions). Close target y from the last entry, state3. */
void port_TWindowMenu_StartClose(CPUState* ctx){
    /* once only: compute the close y from the last entry and start the closing state */
    u32 self=ctx->gpr[3],h=g_u16(ctx,self+WMENU_FLAGS16);ctx->gpr[4]=h;ctx->gpr[0]=h&0x20;if(h&0x20)return;
    g_w16(ctx,self+WMENU_FLAGS16,h|0x20);u32 e=guest_call(ctx,PSO3_TWindow_GetEntry_Thunk2);
    union{f32 f;u32 u;}v={(f32)(g_f32(ctx,GUEST_R2-WMENU_CLOSE_Y_BASE)+g_f32(ctx,e+0x18))};g_w32(ctx,self+WINDOW_TARGET_Y,v.u);set_fpr(ctx,1,g_f32(ctx,GUEST_R2-WMENU_CLOSE_Y_BASE));set_fpr(ctx,0,v.f);
    if(g_u32(ctx,self+WINDOW_FLAGS)&0x40){f64 y=g_f32(ctx,self+WINDOW_TARGET_Y);v.f=(f32)(y+g_f32(ctx,GUEST_R2-WMENU_CLOSE_Y_SCROLL));g_w32(ctx,self+WINDOW_TARGET_Y,v.u);set_fpr(ctx,1,y);set_fpr(ctx,0,v.f);}
    ctx->gpr[0]=3;g_w32(ctx,self+WINDOW_STATE,3);
}

/** 8016E9A8 PSO3_TWindowAdditionList_Ctor (29 instructions). Fills itself through vtable slot0x18. */
void port_TWindowAdditionList_Ctor(CPUState* ctx){
    u32 self=ctx->gpr[3],pos=ctx->gpr[4],a=ctx->gpr[5],n=ctx->gpr[6];guest_call(ctx,PSO3_TWindowAdditionEx_Ctor,self,G_WINDOWADDITIONLIST_POS,n,pos);
    g_w32(ctx,self+WINDOW_VTABLE,G_VTABLE_TWINDOWADDITIONLIST);u32 fn=g_u32(ctx,g_u32(ctx,self+WINDOW_VTABLE)+0x18);ctx->gpr[12]=fn;ctx->ctr=fn;
    guest_call(ctx,fn,self,a,(u32)(s32)(s16)n);ctx->gpr[3]=self;
}

/** 8012EC98 PSO3_TShopSequence_CreateNpcOrPlainWindow (29 instructions). */
void port_TShopSequence_CreateNpcOrPlainWindow(CPUState* ctx){
    u32 self=ctx->gpr[3],a=ctx->gpr[4],b=ctx->gpr[5],w=g_u32(ctx,self+SHOPSEQ_MESSAGE_WINDOW);ctx->gpr[0]=w;if(!w){ctx->gpr[3]=0;return;}
    u32 npc=g_u32(ctx,self+SHOPSEQ_NPC);
    if(npc){u32 k=guest_call(ctx,PSO3_TObjFieldBase_GetU16_1C_8000F0E0,npc)&0xFFFF;guest_call(ctx,PSO3_Window_SetXYIfMode,g_u32(ctx,self+SHOPSEQ_MESSAGE_WINDOW),a,b,k);}
    else guest_call(ctx,PSO3_TShopSequence_CreateMessageWindow,w);
}

/** 801C37D8 PSO3_TScrollListWindow_Dtor (29 instructions). */
void port_TScrollListWindow_Dtor(CPUState* ctx){
    u32 self=ctx->gpr[3],flag=ctx->gpr[4];if(!self)return;
    g_w32(ctx,self+WINDOW_VTABLE,G_TSCROLLLISTWINDOW_VTABLE);u32 p=g_u32(ctx,self+SCROLLLIST_ID_TABLE);if(p){guest_call(ctx,PSO3_OperatorDelete_800A546C,p);ctx->gpr[0]=0;g_w32(ctx,self+SCROLLLIST_ID_TABLE,0);}
    guest_call(ctx,PSO3_TWindowEntryBase_Dtor,self,0);if((s16)flag>0)guest_call(ctx,PSO3_Heap_Free,self);ctx->gpr[3]=self;
}

/** 8015B268 PSO3_TWindowFukidasi_SetPlayerColor (29 instructions). Default FFF8F8F8, else the slot colour table at 803F2D78. */
void port_TWindowFukidasi_SetPlayerColor(CPUState* ctx){
    u32 self=ctx->gpr[3],slot=ctx->gpr[4]&0xFFFF;g_w32(ctx,self+BALLOON_COLOR,0xFFF8F8F8u);
    if(!guest_call(ctx,PSO3_PlayerBattleCtx_GetIfNotInBattle,slot))return;
    u32 mode=g_u32(ctx,G_STORY_MODE_WORD_EZ);ctx->gpr[0]=mode;if(mode==4&&slot>=4){ctx->gpr[0]=slot;return;}
    u32 c=g_u32(ctx,G_BALLOON_PLAYER_COLORS+(slot<<2));ctx->gpr[3]=G_BALLOON_PLAYER_COLORS;ctx->gpr[0]=c;g_w32(ctx,self+BALLOON_COLOR,c);
}

/** 8016F544 PSO3_TWindowMenuScreen_Dtor (29 instructions). */
void port_TWindowMenuScreen_Dtor(CPUState* ctx){
    u32 self=ctx->gpr[3],flag=ctx->gpr[4];if(!self)return;
    g_w32(ctx,self+WINDOW_VTABLE,G_VTABLE_TWINDOWMENUINFOMATION);guest_call(ctx,PSO3_SysFree_Thunk30,g_u32(ctx,self+0x80),1);guest_call(ctx,PSO3_SysFreeAndFree3,g_u32(ctx,self+WMENU_SUBOBJ),1);
    guest_call(ctx,PSO3_TChatBalloonBase_Dtor,self,0);if((s16)flag>0)guest_call(ctx,PSO3_Heap_Free,self);ctx->gpr[3]=self;
}

/* TCDeckEdit fields (named in readability round 3). */
enum {
    DECKEDIT_SELECTED_CHARA = 0xC0,   /* u16 selected character, 0xFFFF = none */
};

/** 8027A560 PSO3_TCDeckEdit_ResetSelection (29 instructions). */
void port_TCDeckEdit_ResetSelection(CPUState* ctx){
    u32 self=ctx->gpr[3];g_w16(ctx,self+DECKEDIT_SELECTED_CHARA,0xFFFF);g_w32(ctx,self+DECKEDIT_SELECTED,0xFFFFFFFFu);
    guest_call(ctx,PSO3_PushState624,self,2);guest_call(ctx,PSO3_Set62C_8027e174,self,0);guest_call(ctx,PSO3_Object_Set630,self,0);
    u32 o=g_u32(ctx,self+DECKEDIT_DECK_LAYER);ctx->gpr[3]=o;if(o){guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,o);ctx->gpr[0]=0;g_w32(ctx,self+DECKEDIT_DECK_LAYER,0);}
    guest_call(ctx,PSO3_Widget_ReleaseFour,self);
}

/** 802A4EB0 PSO3_TWindowHelpCard_Dtor (29 instructions). */
void port_TWindowHelpCard_Dtor(CPUState* ctx){
    u32 self=ctx->gpr[3],flag=ctx->gpr[4];if(!self)return;
    g_w32(ctx,self+WINDOW_VTABLE,VTABLE_TWindowHelpCard);u32 o=g_u32(ctx,self+HELPCARD_PANEL);if(o){guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,o);ctx->gpr[0]=0;g_w32(ctx,self+HELPCARD_PANEL,0);}
    guest_call(ctx,PSO3_TObject_Dtor,self,0);if((s16)flag>0)guest_call(ctx,PSO3_Heap_Free,self);ctx->gpr[3]=self;
}

/* TWindowSubShortCut fields (named in readability round 3). */
enum {
    SHORTCUT_NOTIFY = 0x28,   /* window notified when the menu closes (ctor arg r4) */
    SHORTCUT_PLAYER = 0x20,   /* player id (ctor arg r5), passed to MessageYesNo_Create */
    SHORTCUT_SELECTED = 0x24,   /* selected shortcut entry (cleared in ctor) */
    SHORTCUT_STATE = 0x1C,   /* u8 state machine state */
};

/** 8017AACC PSO3_TWindowSubShortCut_Ctor (29 instructions). */
void port_TWindowSubShortCut_Ctor(CPUState* ctx){
    u32 self=ctx->gpr[3],a=ctx->gpr[4],b=ctx->gpr[5];guest_call(ctx,PSO3_TObject_Ctor_80134A60);g_w32(ctx,self+WINDOW_VTABLE,VTABLE_TWindowSubShortCut);
    u32 vt=g_u32(ctx,G_TWINDOWSUBSHORTCUT_CLASS_NAME_PTR);g_w32(ctx,self,vt);g_w32(ctx,self+SHORTCUT_NOTIFY,a);g_w32(ctx,self+SHORTCUT_PLAYER,b);
    for(u32 o=SHORTCUT_LIST_WIN;o<=SHORTCUT_EDIT_WIN;o+=4)g_w32(ctx,self+o,0);g_w32(ctx,self+SHORTCUT_SELECTED,0);g_w8(ctx,self+SHORTCUT_STATE,0);ctx->gpr[0]=0;ctx->gpr[4]=vt;ctx->gpr[3]=self;
}

/** 801678D0 PSO3_TWindowKeyBoardSoft_InputToggleTextCursor (30 instructions). Pad button0x400 cycles the candidate. */
void port_TWindowKeyBoardSoft_InputToggleTextCursor(CPUState* ctx){
    /* on the pad button cycle the candidate window and flag it shown */
    u32 self=ctx->gpr[3],pad=G_BATTLE_CARD_TABLE+ctx->gpr[4]*0x50+0x20;if(!guest_call(ctx,PSO3_Pad_IsPressed,pad,0x400))return;
    u32 c=g_u32(ctx,self+KEYBOARD_CANDIDATE);ctx->gpr[3]=c;if(!c)return;guest_call(ctx,PSO3_TWindowChat_CycleCandidateAndSubmit,c);
    if(guest_call(ctx,PSO3_Object_Get64HalfBit1,g_u32(ctx,self+KEYBOARD_CANDIDATE))){u32 f=g_u32(ctx,self+KEYBOARD_FLAGS)|0x10;g_w32(ctx,self+KEYBOARD_FLAGS,f);ctx->gpr[0]=f;}
}

/* TCDeckEdit_SubMenu_SelectChara fields (named in readability round 3). */
enum {
    SELCHARA_STATE = 0x13C,   /* u32 state, nonzero = run scroll/preview updates */
};

/** 80289494 PSO3_TCDeckEdit_SubMenu_SelectChara_Update (30 instructions). */
void port_TCDeckEdit_SubMenu_SelectChara_Update(CPUState* ctx){
    u32 self=ctx->gpr[3];if(guest_call(ctx,PSO3_Object_GetD0))return;
    if(!guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_HandleScrollInput,self))guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_HandleButtons,self);guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_RunState,self);
    u32 on=g_u32(ctx,self+SELCHARA_STATE);ctx->gpr[0]=on;if(!on)return;
    guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_UpdateScrollAnim,self);guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_UpdateCardPreview,self);guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_UpdateHighlightFade,self);
}

/* WordSelect fields (named in readability round 3). */
enum {
    WORDSEL_TEMPLATE = 0x88,   /* sentence template index */
    WORDSEL_TEMPLATE_B = 0x8C,   /* formatted preview text id, reloaded into the word window when it changes */
};

/** 801C91F8 PSO3_WordSelect_RefreshPreviewText (30 instructions). Reloads the word list when the formatted text changes. */
void port_WordSelect_RefreshPreviewText(CPUState* ctx){
    u32 self=ctx->gpr[3],i=g_u32(ctx,self+WDD_ROW_INDEX),a=guest_call(ctx,PSO3_Object_Get6c,g_u32(ctx,self+(i<<2)+WDD_ROWS));
    u32 r=guest_call(ctx,PSO3_TextTable_FormatByLanguage,self,g_u32(ctx,self+WORDSEL_PAGE_MODE),g_u32(ctx,self+WORDSEL_TEMPLATE),a),cur=g_u32(ctx,self+WORDSEL_TEMPLATE_B);ctx->gpr[0]=cur;if(r==cur)return;
    g_w32(ctx,self+WORDSEL_TEMPLATE_B,r);i=g_u32(ctx,self+WDD_ROW_INDEX);ctx->gpr[0]=i<<2;guest_call(ctx,PSO3_TWindowDD_WS_Word_LoadAndResetScroll,g_u32(ctx,self+(i<<2)+WDD_CHILDREN),r);
}

/** 801544FC PSO3_TWindowComCard_Create (30 instructions). Own com card; fills an invalid slot's name first. */
void port_TWindowComCard_Create(CPUState* ctx){
    u32 pos=ctx->gpr[3],s=guest_call(ctx,PSO3_Global_Get5d40);if(!s){ctx->gpr[3]=0;return;}
    if(guest_call(ctx,PSO3_LobbySlot_IsInvalid))guest_call(ctx,PSO3_CopyCharacterName_Thunk,s,g_u32(ctx,G_GAME_HUD_SEAT));
    u32 p=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x64);if(p)p=guest_call(ctx,PSO3_TWindowComCard_Ctor,p,pos,s);ctx->gpr[0]=p;ctx->gpr[3]=p;
}

/* TWindowSubInformationBoard fields (named in readability round 3). */
enum {
    BOARD_OWNER = 0x28,   /* ptr owner object (ctor arg a), its vtable is called on close */
    BOARD_STATE = 0x1C,   /* u8 state machine step (0 start, 2 menu, 12 done) */
};

/** 801CC1A0 PSO3_TWindowSubInformationBoard_Ctor (30 instructions). */
void port_TWindowSubInformationBoard_Ctor(CPUState* ctx){
    u32 self=ctx->gpr[3],a=ctx->gpr[4],b=ctx->gpr[5];guest_call(ctx,PSO3_TObject_Ctor_80134A60);g_w32(ctx,self+WINDOW_VTABLE,VTABLE_TWindowSubInformationBoard);
    u32 vt=g_u32(ctx,G_CLASSDESC_TWINDOWSUBINFORMATIONBOARD);g_w32(ctx,self,vt);g_w32(ctx,self+0x20,b);g_w32(ctx,self+INFOBOARD_SELECTED,0xFFFFFFFFu);g_w32(ctx,self+BOARD_OWNER,a);
    for(u32 o=0x2C;o<=0x3C;o+=4)g_w32(ctx,self+o,0);g_w8(ctx,self+BOARD_STATE,0);ctx->gpr[0]=0;ctx->gpr[4]=0xFFFFFFFFu;ctx->gpr[5]=vt;ctx->gpr[3]=self;
}

/** 8016B6D0 PSO3_TWindowMenu_ClearItems (31 instructions). Clears every entry text and its pair at +0x84. */
void port_TWindowMenu_ClearItems(CPUState* ctx){
    /* reset counters, then blank every entry text and its pair slot */
    u32 self=ctx->gpr[3];g_w16(ctx,self+WMENU_ITEM_COUNT,0);g_w16(ctx,self+WMENU_CURSOR,0);u32 p=g_u32(ctx,self+WINDOW_ENTRY_TABLE);
    for(s32 i=0;i<g_s16(ctx,self+WMENU_ENTRY_COUNT);++i,p+=8){u32 e=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,(u32)i);guest_call(ctx,PSO3_WEntry_SetText_Thunk,e,0);guest_call(ctx,PSO3_TWindowText_MeasureWrapDefault,e);g_w32(ctx,p,0);g_w32(ctx,p+4,0);}
    ctx->gpr[0]=(u32)g_s16(ctx,self+WMENU_ENTRY_COUNT);
}

/* TWindowKeyBoardBase fields (named in readability round 3). */
enum {
    KB_EXTRA_BUF = 0xA0,   /* -> 0x194-byte buffer allocated without a single-byte font */
};

/** 801659F0 PSO3_TWindowKeyBoardBase_Dtor (31 instructions). */
void port_TWindowKeyBoardBase_Dtor(CPUState* ctx){
    u32 self=ctx->gpr[3],flag=ctx->gpr[4];if(!self)return;
    g_w32(ctx,self+WINDOW_VTABLE,VTABLE_TWindowKeyBoardBase);guest_call(ctx,PSO3_OperatorDelete_800A546C,g_u32(ctx,self+KB_EXTRA_BUF));
    guest_call(ctx,PSO3_DeleteAndFree,self+KB_COMP_TEXT,0xFFFFFFFFu);guest_call(ctx,PSO3_DeleteAndFree,self+KB_TEXT,0xFFFFFFFFu);
    guest_call(ctx,PSO3_TWindowEntryBase_Dtor,self,0);if((s16)flag>0)guest_call(ctx,PSO3_Heap_Free,self);ctx->gpr[3]=self;
}

/** 80176518 PSO3_Window_BuildVerticalMenuWithItems (31 instructions). One item of text0x67 at layout widget0x8C. */
void port_Window_BuildVerticalMenuWithItems(CPUState* ctx){
    u32 pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0x8C),w=guest_call(ctx,PSO3_TWindowMenu_Create4,pos,1),t=guest_call(ctx,PSO3_Text_GetGroup2,0x67);
    guest_call(ctx,PSO3_TWindow_AddItem,w,t,3,0);guest_call(ctx,PSO3_TWindowBase_SetFlag40,w);set_fpr(ctx,1,g_f32(ctx,GUEST_R2-MENU_BOTTOM_213_0));set_fpr(ctx,2,g_f32(ctx,GUEST_R2-MENU_BOTTOM_64_0));
    guest_call(ctx,PSO3_TWindow_SetScrollBottom,w);guest_call(ctx,PSO3_TWindow_SetFlag30Bit19,w);ctx->gpr[3]=w;
}

/** 801158AC PSO3_MemCard_WriteGuildCardFile (32 instructions). Slot from r13-0x5420 when valid, else the argument. */
void port_MemCard_WriteGuildCardFile(CPUState* ctx){
    u32 b=g_u8(ctx,G_MC_ACTIVE_SLOT);s32 slot=(s8)b;u32 v=slot>=0?(u32)slot:ctx->gpr[3],file=slot>=0?G_STR_CARD_GUILD:G_STR_CARD_GUILD_FALLBACK;
    ctx->gpr[0]=(u32)slot;ctx->gpr[4]=b;g_w32(ctx,G_MC_HANDLE_B,v);guest_call(ctx,PSO3_Global_Set4aec,v);ctx->gpr[0]=1;g_w32(ctx,G_QVM_G_WRITING,1);
    guest_call(ctx,PSO3_MemCard_WriteFile,g_u32(ctx,G_MC_HANDLE_B),file,g_u32(ctx,G_CARD_FILE_BUF),g_u32(ctx,G_MEMCARD_GC_FILE_BLOCKS));
}

/* TCDeckEdit_SubMenu_SelectChara fields (named in readability round 3). */
enum {
    SELCHARA_FADE_OBJ = 0xC8,   /* ptr: fade object, created lazily */
    SELCHARA_FADE_ARG = 0xCC,   /* u32 argument for UiFade_Start (starts at 10) */
};

/** 80288A18 PSO3_TCDeckEdit_SubMenu_SelectChara_StateFadeOutExit (32 instructions). State7 once the fade ends. */
void port_TCDeckEdit_SubMenu_SelectChara_StateFadeOutExit(CPUState* ctx){
    u32 self=ctx->gpr[3],f=g_u32(ctx,self+SELCHARA_FADE_OBJ);ctx->gpr[0]=f;
    if(!f){u32 p=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x4C);if(p)p=guest_call(ctx,PSO3_TObj8047f230_Ctor,p,self);g_w32(ctx,self+SELCHARA_FADE_OBJ,p);guest_call(ctx,PSO3_UiFade_Start,g_u32(ctx,self+SELCHARA_FADE_OBJ),0,g_u32(ctx,self+SELCHARA_FADE_ARG));}
    if(!guest_call(ctx,PSO3_Field20_IsZero,g_u32(ctx,self+SELCHARA_FADE_OBJ)))guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_SetState,self,7);
}

/* close the window at `field` and forget it */
static void close35(CPUState* ctx,u32 self,u32 field){
    u32 w=g_u32(ctx,self+field);ctx->gpr[3]=w;if(!w)return;guest_call(ctx,PSO3_Window_Close,w);ctx->gpr[0]=0;g_w32(ctx,self+field,0);
}

/** 80169E5C PSO3_TWindowMainMenu_CloseSubWindows (32 instructions). */
void port_TWindowMainMenu_CloseSubWindows(CPUState* ctx){
    /* reset the sub window, then close the three child windows */
    u32 self=ctx->gpr[3],o=g_u32(ctx,self+MAINMENU_CUR_OBJ);ctx->gpr[3]=o;if(o)guest_call(ctx,PSO3_TWindow_ResetOpenState_Thunk2,o);
    close35(ctx,self,MMENU_KEYS_WIN);close35(ctx,self,MMENU_STATUS_WIN);close35(ctx,self,MMENU_MESSAGE_WIN);
}

/* WEntry fields (named in readability round 3). */
enum {
    WENTRY_HEIGHT = 0x18,   /* f32 entry height */
};

/** 80153BD0 PSO3_TWindow_GetEntry_Thunk (32 instructions). Close target y from the current entry, state3, once. */
void port_TWindow_GetEntry_Thunk(CPUState* ctx){
    /* once only: compute the close y from the current entry and start the closing state */
    u32 self=ctx->gpr[3],h=g_u16(ctx,self+0x84);ctx->gpr[4]=h;ctx->gpr[0]=h&1;if(h&1)return;
    g_w16(ctx,self+0x84,h|1);u32 i=guest_call(ctx,PSO3_Object_GetSignedHalf78),e=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,(u32)(s32)(s16)i);
    union{f32 f;u32 u;}v={(f32)(g_f32(ctx,GUEST_R2-WIN_CLOSE_Y_BASE)+g_f32(ctx,e+WENTRY_HEIGHT))};g_w32(ctx,self+WINDOW_TARGET_Y,v.u);set_fpr(ctx,1,g_f32(ctx,GUEST_R2-WIN_CLOSE_Y_BASE));set_fpr(ctx,0,v.f);
    if(g_u32(ctx,self+WINDOW_FLAGS)&0x40){f64 y=g_f32(ctx,self+WINDOW_TARGET_Y);v.f=(f32)(y+g_f32(ctx,GUEST_R2-WIN_CLOSE_Y_SCROLL));g_w32(ctx,self+WINDOW_TARGET_Y,v.u);set_fpr(ctx,1,y);set_fpr(ctx,0,v.f);}
    ctx->gpr[0]=3;g_w32(ctx,self+WINDOW_STATE,3);
}

/** 8016D0E4 PSO3_TWindowMenu_ClampCursorToValid (32 instructions). Walks the remembered index back to a valid entry. */
void port_TWindowMenu_ClampCursorToValid(CPUState* ctx){
    /* step the remembered index back to the nearest valid entry and store it as cursor */
    u32 self=ctx->gpr[3];s32 n=g_s16(ctx,self+WMENU_ITEM_COUNT);ctx->gpr[5]=(u32)n;ctx->gpr[0]=(u32)n;if(n<0)return;
    s32 c=g_s16(ctx,self+WMENU_REMEMBERED_INDEX);ctx->gpr[4]=(u32)c;if(c>=n){ctx->gpr[0]=(u32)(n-1);g_w16(ctx,self+WMENU_CURSOR,(u32)(n-1));return;}
    guest_call(ctx,PSO3_TWindowBase_GetEntry);
    while(!guest_call(ctx,PSO3_Object_Mask2_4)){u32 d=(u32)g_s16(ctx,self+WMENU_REMEMBERED_INDEX)-1;g_w16(ctx,self+WMENU_REMEMBERED_INDEX,d);guest_call(ctx,PSO3_TWindowBase_GetEntry,self,(u32)g_s16(ctx,self+WMENU_REMEMBERED_INDEX));}
    u32 v=(u32)g_s16(ctx,self+WMENU_REMEMBERED_INDEX);ctx->gpr[0]=v;g_w16(ctx,self+WMENU_CURSOR,v);
}

/** 801C9628 PSO3_TWindowDD_FocusLevelWindow (32 instructions). Progress values for the level window. */
void port_TWindowDD_FocusLevelWindow(CPUState* ctx){
    /* clear the object, then feed the level window its progress values */
    u32 self=ctx->gpr[3],o=ctx->gpr[4],sp=port_frame_enter(ctx,0x20);guest_call(ctx,PSO3_Object_Clear64Set90,o);guest_call(ctx,PSO3_Object_Clear68,o);
    u32 lv=g_u32(ctx,self+WDD_PREVIEW_VALUE);ctx->gpr[0]=lv;
    if(lv){u32 v=guest_call(ctx,PSO3_Object_Get78,o);f64 k=g_f32(ctx,GUEST_R2-WS_LEVEL_PROGRESS);u64 bits;
        union{u64 u;f64 d;}x;if(ppc_fctiw(ctx,k,true,&bits)){x.u=bits;ctx->fpr[0]=x.d;}else{set_fpr(ctx,0,k);x.d=ctx->fpr[0];}
        g_w32(ctx,sp+8,(u32)(x.u>>32));g_w32(ctx,sp+0xC,(u32)x.u);
        guest_call(ctx,PSO3_Ui_SetProgressFloats,g_u32(ctx,self+WDD_PREVIEW_VALUE),v,g_u32(ctx,sp+0xC));u32 d=guest_call(ctx,PSO3_Object_Sub6c70,o);guest_call(ctx,PSO3_Ui_SetFloat70FromInt,g_u32(ctx,self+WDD_PREVIEW_VALUE),d);}
    port_frame_leave(ctx,0x20);
}

/** 80169B18 PSO3_TWindowMainMenu_BuildMenuWithCursor (32 instructions). */
void port_TWindowMainMenu_BuildMenuWithCursor(CPUState* ctx){
    /* rebuild the main menu with the given cursor and clear the player warp */
    u32 self=ctx->gpr[3],cur=ctx->gpr[4];if(!guest_call(ctx,PSO3_PlayerBattleCtx_GetIfNotInBattle,g_u32(ctx,self+MAINMENU_ARG)))return;
    g_w32(ctx,self+MAINMENU_FLAGS,g_u32(ctx,self+MAINMENU_FLAGS)|1);g_w32(ctx,self+MMENU_PAGE,cur);g_w16(ctx,self+MMENU_DEPTH,0);ctx->gpr[0]=0;
    guest_call(ctx,PSO3_TWindowMainMenu_RestoreCursorOrReset,self);guest_call(ctx,PSO3_TWindowMainMenu_BuildMenu,self,g_u32(ctx,self+MMENU_PAGE));guest_call(ctx,PSO3_TObjPlayer_ClearWarpForPlayer,g_u32(ctx,self+MAINMENU_ARG));
    u32 o=g_u32(ctx,self+MAINMENU_CUR_OBJ);ctx->gpr[3]=o;if(o)guest_call(ctx,PSO3_Object_Set1cBit0,o);
}

/* TWindowCallBack fields (named in readability round 3). */
enum {
    CBWIN_SIZE = 0x3C,   /* vec2 window size copied from the ctor argument */
};

/** 80198AF0 PSO3_TWindowCallBack_Ctor (32 instructions). */
void port_TWindowCallBack_Ctor(CPUState* ctx){
    u32 self=ctx->gpr[3],pos=ctx->gpr[4],xy=ctx->gpr[5],cb=ctx->gpr[6];guest_call(ctx,PSO3_TWindowEntryBase_Ctor,self,G_WINDOWCALLBACK_POS,4,pos);
    g_w32(ctx,self+WINDOW_VTABLE,VTABLE_TWindowCallBack);g_w32(ctx,self,g_u32(ctx,G_CLASSNAME_TWINDOWCALLBACK));guest_call(ctx,PSO3_Vec2_Copy_8002AE98,self+CBWIN_SIZE,xy);
    guest_call(ctx,PSO3_TWindow_SyncRectFromTarget_8014E8F0,self);guest_call(ctx,PSO3_TWindowCallBack_SetCallback,self,cb);ctx->gpr[3]=self;
}

/** 802B60AC PSO3_CardCountList_Alloc (32 instructions). Count pairs initialised to {-1,0}. */
void port_CardCountList_Alloc(CPUState* ctx){
    u32 self=ctx->gpr[3];s32 n=(s32)ctx->gpr[4];g_w32(ctx,self+4,(u32)n);
    if(n<=0){ctx->gpr[0]=0;g_w32(ctx,self,0);}else g_w32(ctx,self,guest_call(ctx,PSO3_OperatorNew_800A5494,g_u32(ctx,self+4)<<3));
    u32 p=g_u32(ctx,self);s32 i=0;for(;i<(s32)g_u32(ctx,self+4);++i,p+=8){g_w32(ctx,p,0xFFFFFFFFu);g_w32(ctx,p+4,0);}
    ctx->gpr[0]=g_u32(ctx,self+4);ctx->gpr[3]=0;ctx->gpr[4]=0xFFFFFFFFu;ctx->gpr[5]=(u32)i;ctx->gpr[6]=p;
}

/* sort window base: width 400 or the narrow default as a single, in the original frame */
static void sortctor35(CPUState* ctx,u32 params,u32 narrow,u32 vtable,s32 vtoff){
    u32 self=ctx->gpr[3],sp=port_frame_enter(ctx,0x20),n=g_u32(ctx,G_GAME_FONT_SINGLE_BYTE_OK)?0x190:narrow,lo=n^0x80000000u;
    g_w32(ctx,sp+0xC,lo);g_w32(ctx,sp+8,0x43300000u);union{u64 u;f64 d;}m={((u64)g_u32(ctx,G_F64_MAGIC_SIGNED_C598)<<32)|g_u32(ctx,0x8042C59Cu)},x={((u64)0x43300000u<<32)|lo};
    ctx->fpr[0]=x.d;set_fpr(ctx,1,(f32)(x.d-m.d));ctx->gpr[0]=0x43300000u;ctx->gpr[6]=params;ctx->gpr[7]=lo;ctx->gpr[8]=0x80430000u;guest_call(ctx,PSO3_TCCWindowSelSortBase_Ctor);
    g_w32(ctx,self+WINDOW_VTABLE,vtable);u32 vt=g_u32(ctx,SMALL_DATA(vtoff));g_w32(ctx,self,vt);ctx->gpr[0]=vt;ctx->gpr[4]=G_CARDRULER_HI;ctx->gpr[3]=self;port_frame_leave(ctx,0x20);
}

/** 802F8660 PSO3_TCCWindowSelCardSort_Ctor (32 instructions). */
void port_TCCWindowSelCardSort_Ctor(CPUState* ctx){sortctor35(ctx,G_WINDOW_SEL_CARD_SORT_PARAMS,0xC8,VTABLE_TCCWindowSelCardSort,-0x6648);}

/** 8017A458 PSO3_TWindowSubShortCut_CreateConfirmSaveWindow (32 instructions). */
void port_TWindowSubShortCut_CreateConfirmSaveWindow(CPUState* ctx){
    /* yes/no message window with the save confirmation popup */
    u32 w=guest_call(ctx,PSO3_TWindowMessageYesNo_Create,ctx->gpr[3],g_u32(ctx,ctx->gpr[3]+SHORTCUT_PLAYER)),pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0x7D);
    u32 t1=guest_call(ctx,PSO3_Text_GetGroup2,0x71),t2=guest_call(ctx,PSO3_Text_GetGroup2,0x4F);set_fpr(ctx,1,g_f32(ctx,GUEST_R2-POPUP_WIDTH_205_0));
    guest_call(ctx,PSO3_Popup_CreateWithYesNo,w,t2,t1,pos);guest_call(ctx,PSO3_WindowRef_SetFlag10,w);guest_call(ctx,PSO3_TWindowSub_SetBothFlag19,w);ctx->gpr[3]=w;
}

/** 802F86E0 PSO3_TCCWindowSelDeckSort_Ctor (32 instructions). */
void port_TCCWindowSelDeckSort_Ctor(CPUState* ctx){sortctor35(ctx,G_WINDOW_SEL_DECK_SORT_PARAMS,0xDC,VTABLE_TCCWindowSelDeckSort,-0x664C);}

/** 80153388 PSO3_TWindow_GetEntryAndWEntry1C (33 instructions). Check of the first valid entry with that id, else 0. */
void port_TWindow_GetEntryAndWEntry1C(CPUState* ctx){
    u32 self=ctx->gpr[3],key=ctx->gpr[4];
    for(s32 i=0;i<g_s16(ctx,self+WMENU_ENTRY_COUNT);++i){u32 e=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,(u32)i);
        if(e&&guest_call(ctx,PSO3_Object_Mask2_4)&&guest_call(ctx,PSO3_WEntry_Get1C,e)==key){guest_call(ctx,PSO3_Object_Check21Is14,e);return;}}
    ctx->gpr[0]=(u32)g_s16(ctx,self+WMENU_ENTRY_COUNT);ctx->gpr[3]=0;
}

/** 8016784C PSO3_TWindowKeyBoardSoft_InputCancel (33 instructions). Pad button2 cancels the candidate. */
void port_TWindowKeyBoardSoft_InputCancel(CPUState* ctx){
    /* on the pad cancel hide the candidate, play the cancel sound and reset it */
    u32 self=ctx->gpr[3],pad=G_BATTLE_CARD_TABLE+ctx->gpr[4]*0x50+0x20;if(!guest_call(ctx,PSO3_Pad_IsPressed,pad,2))return;
    u32 c=g_u32(ctx,self+KEYBOARD_CANDIDATE);ctx->gpr[0]=c;if(!c)return;
    g_w32(ctx,self+KEYBOARD_FLAGS,g_u32(ctx,self+KEYBOARD_FLAGS)&~0x10u);guest_call(ctx,PSO3_SE_Play_80130608,SE_CANCEL,0,0,0);guest_call(ctx,PSO3_TWindowChat_CycleCandidateAndResetThunk,g_u32(ctx,self+KEYBOARD_CANDIDATE));
}

/** 8017AD08 PSO3_TWindowSubShortCutList_Render (33 instructions). */
void port_TWindowSubShortCutList_Render(CPUState* ctx){
    /* frame, parts, cursor bar, then icon and page counter */
    u32 self=ctx->gpr[3],p=guest_call(ctx,PSO3_TWindow_BuildDrawParamsScrolled);guest_call(ctx,PSO3_TWindow_DispatchByFlag80000,self,p);guest_call(ctx,PSO3_WinParts_UpdateAll,self,self+WINDOW_PARTS,p);
    guest_call(ctx,PSO3_TWindowMenu_DrawCursorBarIfSelectable,self,p);u32 a=g_u32(ctx,self+0x84);ctx->gpr[3]=a;if(a)guest_call(ctx,PSO3_Thunk_80182978,a,p);
    u32 b=g_u32(ctx,self+SHORTCUTLIST_PAGE_LIST);ctx->gpr[3]=b;if(b)guest_call(ctx,PSO3_TWindowList_DrawPageCounter,b,p);
}

/* every entry with pair-text flag4 and id `key` */
static int match35(CPUState* ctx,u32 e,u32 key){return e&&guest_call(ctx,PSO3_TPairText_TestFlag4)&&guest_call(ctx,PSO3_Object_Get1cC,e)==key;}

/** 8016EBE8 PSO3_TWindowBase_ApplyToEntriesById (33 instructions). Copies the text into every matching entry. */
void port_TWindowBase_ApplyToEntriesById(CPUState* ctx){
    /* copy the text into each entry that matches the id */
    u32 self=ctx->gpr[3],text=ctx->gpr[4],key=ctx->gpr[5];
    for(s32 i=0;i<g_s16(ctx,self+WMENU_ENTRY_COUNT);++i){u32 e=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,(u32)i);if(match35(ctx,e,key))guest_call(ctx,PSO3_Str_DuplicateWithAlloc,e,text);}
    ctx->gpr[0]=(u32)g_s16(ctx,self+WMENU_ENTRY_COUNT);
}

/* WEntry fields (named in readability round 3). */
enum {
    WENTRY_COLOR = 0x28,   /* u32 text colour (ARGB), -1 default */
};

/** 8016EACC PSO3_TWindow_SetEntryFlagFromPairText (33 instructions). Flags every matching entry, value -1 at +0x28. */
void port_TWindow_SetEntryFlagFromPairText(CPUState* ctx){
    u32 self=ctx->gpr[3],key=ctx->gpr[4];
    for(s32 i=0;i<g_s16(ctx,self+WMENU_ENTRY_COUNT);++i){u32 e=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,(u32)i);if(match35(ctx,e,key)){guest_call(ctx,PSO3_WEntry_SetFlag1,e);g_w32(ctx,e+WENTRY_COLOR,0xFFFFFFFFu);}}
    ctx->gpr[0]=(u32)g_s16(ctx,self+WMENU_ENTRY_COUNT);
}

/* TWindow fields (named in readability round 3). */
enum {
    TWIN_WIDTH = 0x4C,   /* f32 window width (range helper x = width - 8 - 5) */
};

/** 8016D220 PSO3_TWindow_UpdateHelper88 (33 instructions). Scroll helper range from height and entry count. */
void port_TWindow_UpdateHelper88(CPUState* ctx){
    /* size the range helper from the window height and the item count */
    u32 self=ctx->gpr[3],h=g_u32(ctx,self+WINDOW_RANGE_HELPER);ctx->gpr[0]=h;if(!h)return;u32 sp=port_frame_enter(ctx,0x20);
    union{f32 f;u32 u;}a={(f32)(g_f32(ctx,self+TWIN_WIDTH)-g_f32(ctx,GUEST_R2-HELPER88_MARGIN_8_0))};g_w32(ctx,sp+8,a.u);
    union{f32 f;u32 u;}b={(f32)(a.f-g_f32(ctx,GUEST_R2-HELPER88_MARGIN_5_0))};g_w32(ctx,sp+8,b.u);
    s32 n=g_s16(ctx,self+WMENU_ITEM_COUNT);u32 lo=((u32)n*0x14-2)^0x80000000u;g_w32(ctx,sp+0x10,0x43300000u);g_w32(ctx,sp+0x14,lo);
    union{u64 u;f64 d;}m={((u64)g_u32(ctx,G_F64_S32_MAGIC_WINDOW)<<32)|g_u32(ctx,0x803F333Cu)},x={((u64)0x43300000u<<32)|lo};
    union{f32 f;u32 u;}c={(f32)(x.d-m.d)};g_w32(ctx,sp+0xC,c.u);set_fpr(ctx,0,c.f);ctx->fpr[1]=m.d;
    ctx->gpr[0]=lo;ctx->gpr[5]=0x803F0000u;ctx->gpr[6]=(u32)n*0x14;guest_call(ctx,PSO3_CopyPairOrDefault,g_u32(ctx,self+WINDOW_RANGE_HELPER),sp+8);port_frame_leave(ctx,0x20);
}

/* TWindowDeleteCardCtrl fields (named in readability round 3). */
enum {
    DELCARD_COUNTS = 0x3C,   /* card count list: (card id, count) pairs, 8 bytes each */
};

/** 803044E4 PSO3_TWindowDeleteCardCtrl_CreateCardList (33 instructions). */
void port_TWindowDeleteCardCtrl_CreateCardList(CPUState* ctx){
    u32 self=ctx->gpr[3],base=self+DELCARD_COUNTS,pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0x6B);
    u32 w=guest_call(ctx,PSO3_TWindowTradeList_Create,pos,G_DELCARD_LIST_WINDOW_SIZE,g_u32(ctx,base+4),g_u32(ctx,self+DELCARD_PLAYER)),t=guest_call(ctx,PSO3_CardTrade_FireEvent,0x28);
    guest_call(ctx,PSO3_TWindow_CreateHelper84,w,t);guest_call(ctx,PSO3_TWindow_ResetAndClampWithFilter,w,base,0,0,0);ctx->gpr[3]=w;
}

/** 801736B0 PSO3_TWindowMenu_DrawScrollbarIfNeeded (34 instructions). Bar rectangle built in the original frame. */
void port_TWindowMenu_DrawScrollbarIfNeeded(CPUState* ctx){
    /* skip without a draw id or when the bar fits; else build the bar rectangle on the stack and draw */
    u32 bar=ctx->gpr[3],p=ctx->gpr[4];u32 id=g_u32(ctx,p+0x30);ctx->gpr[0]=id;if((s32)id<0)return;
    f64 a=g_f32(ctx,bar+4),b=g_f32(ctx,p+0x1C);set_fpr(ctx,1,a);set_fpr(ctx,0,b);if(a<b||a==b)return;
    u32 sp=port_frame_enter(ctx,0x20);
    f64 f4=(f32)(g_f32(ctx,p)+g_f32(ctx,p+8)),f3=g_f32(ctx,GUEST_R2-BAR_INSET_17_0);
    union{f32 f;u32 u;}v={(f32)(f4-g_f32(ctx,GUEST_R2-BAR_INSET_7_0))};g_w32(ctx,sp+0x10,v.u);
    g_w32(ctx,sp+8,g_u32(ctx,GUEST_R2-BAR_ZERO));v.f=(f32)(f3+g_f32(ctx,p+4));g_w32(ctx,sp+0x14,v.u);set_fpr(ctx,2,v.f);
    f64 c=g_f32(ctx,p+0xC);v.f=(f32)(c-g_f32(ctx,GUEST_R2-BAR_INSET_34_0));g_w32(ctx,sp+0xC,v.u);
    set_fpr(ctx,4,f4);set_fpr(ctx,3,f3);set_fpr(ctx,1,c);set_fpr(ctx,0,v.f);ctx->gpr[6]=sp+0x10;ctx->gpr[7]=sp+8;
    guest_call(ctx,PSO3_WinScroll_DrawBar);port_frame_leave(ctx,0x20);
}

/* the menu render chain: frame, parts, cursor `cursor`, then the optional icon and scroll bar */
static void render35(CPUState* ctx,u32 cursor,u32 icon,u32 bar){
    u32 self=ctx->gpr[3],p=guest_call(ctx,PSO3_TWindow_BuildDrawParamsScrolled);guest_call(ctx,PSO3_TWindow_DispatchByFlag80000,self,p);guest_call(ctx,PSO3_WinParts_UpdateAll,self,self+WINDOW_PARTS,p);
    guest_call(ctx,cursor,self,p);u32 a=g_u32(ctx,self+icon);ctx->gpr[3]=a;if(a)guest_call(ctx,PSO3_Thunk_80182978,a,p);
    u32 b=g_u32(ctx,self+bar);ctx->gpr[3]=b;if(b)guest_call(ctx,PSO3_TWindowMenu_DrawScrollbarIfNeeded,b,p,self+WMENU_SCROLL_STATE);
}

/** 80153CCC PSO3_TWindowChoiceSetting_Render (34 instructions). */
void port_TWindowChoiceSetting_Render(CPUState* ctx){render35(ctx,PSO3_TWindowMenu_DrawCursorIfSelectable,0x7C,0x80);}

/** 801536F4 PSO3_TVerticalMenuWindowB_Render (34 instructions). */
void port_TVerticalMenuWindowB_Render(CPUState* ctx){render35(ctx,PSO3_TWindowMenu_DrawCursorBarIfSelectable,0x84,0x88);}

/* TWindowMenuStringLayout fields (named in readability round 3). */
enum {
    STRLAY_VIEW_TOP = 0x50,   /* f32 view top, range maximum for the scroll clamp */
    STRLAY_SCROLL_PAIR = 0x6C,   /* float pair clamped by Float_ClampGap */
};

/** 8016E270 PSO3_TVerticalMenuWindow_ClampScrollBar (34 instructions). Range shrinks for the title and footer flags. */
void port_TVerticalMenuWindow_ClampScrollBar(CPUState* ctx){
    /* shrink the range for title and footer flags, then clamp the scroll gap */
    u32 self=ctx->gpr[3],h=g_u32(ctx,self+WINDOW_RANGE_HELPER);ctx->gpr[4]=self;ctx->gpr[0]=h;if(!h)return;u32 sp=port_frame_enter(ctx,0x10);
    g_w32(ctx,sp+8,g_u32(ctx,GUEST_R2-RANGE_BASE_0));union{f32 f;u32 u;}v={(f32)(g_f32(ctx,self+STRLAY_VIEW_TOP)-g_f32(ctx,GUEST_R2-RANGE_MARGIN_20_0))};g_w32(ctx,sp+0xC,v.u);set_fpr(ctx,1,v.f);
    set_fpr(ctx,0,g_f32(ctx,GUEST_R2-RANGE_MARGIN_20_0));
    if(g_u32(ctx,self+WINDOW_FLAGS)&0x40){union{f32 f;u32 u;}w={(f32)(v.f-g_f32(ctx,GUEST_R2-RANGE_TITLE_6_0))};g_w32(ctx,sp+0xC,w.u);set_fpr(ctx,0,w.f);}
    if(g_u32(ctx,self+WINDOW_FLAGS)&0x20000){f64 y=g_f32(ctx,sp+0xC);union{f32 f;u32 u;}w={(f32)(y-g_f32(ctx,GUEST_R2-RANGE_FOOTER_12_0))};g_w32(ctx,sp+0xC,w.u);set_fpr(ctx,1,y);set_fpr(ctx,0,w.f);}
    ctx->gpr[0]=g_u32(ctx,self+WINDOW_FLAGS)&0x20000;guest_call(ctx,PSO3_Float_ClampGap,g_u32(ctx,self+WINDOW_RANGE_HELPER),self+STRLAY_SCROLL_PAIR,sp+8);port_frame_leave(ctx,0x10);
}

/* TCDeckEdit_SubMenu_SelectKind fields (named in readability round 3). */
enum {
    SELKIND_BUSY = 0x3C,   /* u32 nonzero = Update does nothing */
};

/** 8027EFC4 PSO3_TCDeckEdit_SubMenu_SelectKind_RunState (34 instructions). Original jump table 8047EBF0. */
void port_TCDeckEdit_SubMenu_SelectKind_RunState(CPUState* ctx){
    static const u32 fn[10]={PSO3_TCDeckEdit_SubMenu_SelectKind_StateLoad,PSO3_TCDeckEdit_SubMenu_SelectKind_StateIntroDone,PSO3_TCDeckEdit_SubMenu_SelectKind_StateWarningPopup,0,PSO3_TCDeckEdit_SubMenu_SelectKind_StateOpenCardList,PSO3_TCDeckEdit_SubMenu_SelectKind_StateConfirmSaveExit,PSO3_TCDeckEdit_SubMenu_SelectKind_StateWaitFadeOut,PSO3_TCDeckEdit_SubMenu_SelectKind_StateFinish,PSO3_TCDeckEdit_SubMenu_SelectKind_StateConfirmQuit,0};
    u32 s=g_u32(ctx,ctx->gpr[3]+DECKEDIT_STATE);ctx->gpr[0]=s;if(s>9)return;
    ctx->gpr[0]=g_u32(ctx,G_SWITCHDATA_D_EBF0+(s<<2));ctx->gpr[4]=G_SWITCHDATA_D_EBF0;ctx->ctr=ctx->gpr[0];
    if(s==9){ctx->gpr[0]=1;g_w32(ctx,ctx->gpr[3]+SELKIND_BUSY,1);}else if(fn[s])guest_call(ctx,fn[s]);
}

/* TWindow fields (named in readability round 3). */
enum {
    WINDOW_PLAYER_SLOT = 0x20,   /* s16 player seat the window belongs to */
};

/** 8016D3A0 PSO3_TWindow_SetOwnedStrInEntry2 (34 instructions). Ownership bytes in the original frame. */
void port_TWindow_SetOwnedStrInEntry2(CPUState* ctx){
    /* look up the ownership bytes on the stack, fill the next entry, advance the fill counter */
    u32 self=ctx->gpr[3],id=ctx->gpr[4],a=ctx->gpr[5],b=ctx->gpr[6],c=ctx->gpr[7];s32 i=g_s16(ctx,self+WMENU_ITEM_COUNT),n=g_s16(ctx,self+WMENU_ENTRY_COUNT);ctx->gpr[0]=(u32)n;
    if(i>=n){ctx->gpr[3]=(u32)i;return;}u32 sp=port_frame_enter(ctx,0x20);
    guest_call(ctx,PSO3_GameData_TestFlags10ViaThunk,id,sp+9,sp+8,(u32)g_s16(ctx,self+WINDOW_PLAYER_SLOT));u32 e=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,(u32)g_s16(ctx,self+WMENU_ITEM_COUNT));
    guest_call(ctx,PSO3_WEntry_SetOwnedStr_Thunk4,e,g_u8(ctx,sp+9),g_u8(ctx,sp+8),a&0xFF,b,c);
    u32 next=(u32)g_s16(ctx,self+WMENU_ITEM_COUNT)+1;g_w16(ctx,self+WMENU_ITEM_COUNT,next);ctx->gpr[0]=next;port_frame_leave(ctx,0x20);
}

/** 8015C850 PSO3_WindowFukidasi_Create (34 instructions). In-place speech balloon construction. */
void port_WindowFukidasi_Create(CPUState* ctx){
    /* construct in place via the addition base, then the balloon ctor */
    u32 self=ctx->gpr[3],a=ctx->gpr[4],b=ctx->gpr[5],c=ctx->gpr[6];f64 f=ctx->fpr[1];
    u32 p=guest_call(ctx,PSO3_Global_GetAddr313488);guest_call(ctx,PSO3_TWindowAdditionEx_Ctor,self,G_WINDOW_FUKIDASI_DESC,(u32)(s32)(s16)c,p);
    g_w32(ctx,self+WINDOW_VTABLE,G_BALLOON_VTABLE_ADDR);ctx->fpr[1]=f;guest_call(ctx,PSO3_TWindowFukidasi_Ctor,self,a,b,c);ctx->gpr[3]=self;
}

/** 8016EB50 PSO3_TWindow_TestEntryPairTextFlag (34 instructions). Clears matching entries, colour FF909090. */
void port_TWindow_TestEntryPairTextFlag(CPUState* ctx){
    u32 self=ctx->gpr[3],key=ctx->gpr[4];
    for(s32 i=0;i<g_s16(ctx,self+WMENU_ENTRY_COUNT);++i){u32 e=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,(u32)i);if(match35(ctx,e,key)){guest_call(ctx,PSO3_Object_Clear2BitsA,e);g_w32(ctx,e+WENTRY_COLOR,0xFF909090u);}}
    ctx->gpr[0]=(u32)g_s16(ctx,self+WMENU_ENTRY_COUNT);
}

/* Word Select window (TWindowDD) fields (named in readability round 3). */
enum {
    WORDSEL_HL_MODE = 0x98,   /* 0 = no pending category word, 1 = pushed on the sentence stack */
    WORDSEL_HL_LAST = 0x9C,   /* word id highlighted last time */
};

/** 801C8FF4 PSO3_TWindowDD_UpdatePreview_Thunk (34 instructions). */
void port_TWindowDD_UpdatePreview_Thunk(CPUState* ctx){
    u32 self=ctx->gpr[3],w=guest_call(ctx,PSO3_Window_GetEntryShortOrDefault,ctx->gpr[4]);u32 ok=guest_call(ctx,PSO3_Ui_CheckId2c8,w);
    if(ok){guest_call(ctx,PSO3_Stack_PushShort,self+WDD_SENTENCE,w);guest_call(ctx,PSO3_TWindowDD_UpdatePreview,self,self+WDD_SENTENCE);}else guest_call(ctx,PSO3_Vec2_CopyViaThunk12,self,3);
    u32 v=(u32)(s32)(s16)w;ctx->gpr[3]=ok?1:0;ctx->gpr[0]=v;g_w32(ctx,self+WORDSEL_HL_MODE,ok?1:0);g_w32(ctx,self+WORDSEL_HL_LAST,v);
}

/** 801CA358 PSO3_TWindowDD_SendSentence (34 instructions). Sentence packet built in the original frame. */
void port_TWindowDD_SendSentence(CPUState* ctx){
    u32 self=ctx->gpr[3],sp=port_frame_enter(ctx,0x60),f=guest_call(ctx,PSO3_Battle_GetStageFlag4418),pk=(s8)f>0?sp+0x28:sp+8;
    guest_call(ctx,(s8)f>0?PSO3_Object_InitTypeBd:PSO3_Record_InitKind74,pk);u32 me=g_u32(ctx,G_GAME_HUD_SEAT);ctx->gpr[0]=me;g_w16(ctx,pk+2,me);
    guest_call(ctx,PSO3_TWindowDD_Sentence_Copy,pk+4,self);if((s8)f>0)g_w8(ctx,sp+0x48,f);guest_call(ctx,PSO3_Net_SendViaDispatchWithSwap,pk);port_frame_leave(ctx,0x60);
}

/** 80178490 PSO3_TWindowSubComCardList_DrawCursorBar (35 instructions). Row within the current page of seven. */
void port_TWindowSubComCardList_DrawCursorBar(CPUState* ctx){
    /* blink on the figure tick; draw the bar only for rows in the current page */
    u32 self=ctx->gpr[3],out=ctx->gpr[4],f=g_u32(ctx,G_GAME_FIGURE_TICK)&0x10;ctx->gpr[0]=f;if(f)return;
    u32 a=guest_call(ctx,PSO3_Object_GetSignedHalf7e),page=guest_call(ctx,PSO3_Object_GetByte0,g_u32(ctx,self+COMLIST_PAGER));s32 row=(s16)(a-(u32)(s32)(s8)page*7);
    ctx->gpr[0]=a-(u32)(s32)(s8)page*7;ctx->gpr[4]=(u32)row;if(row<0||row>=7)return;
    u32 e=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,(u32)row);if(guest_call(ctx,PSO3_TWindowMenu_Entry_IsSelectable))guest_call(ctx,PSO3_TWindowMenu_DrawCursorBar,out,e,1);
}

/* cursor step with wrap (bit0 of +0x74 stops at the ends) to the next selectable entry */
static void step35(CPUState* ctx,u32 field,int dir){
    u32 self=ctx->gpr[3];guest_call(ctx,PSO3_SE_Play_80130608,SE_CURSOR_MOVE,0,0,0);u32 i=(u32)g_s16(ctx,self+field);
    for(;;){i+=dir;s32 n=g_s16(ctx,self+WMENU_ENTRY_COUNT);
        if(dir>0?(s16)i>=n:(s16)i<0){u32 h=g_u16(ctx,self+WMENU_FLAGS16)&1;ctx->gpr[0]=h;if(h)return;i=dir>0?0:(u32)(s32)(s16)(n-1);}
        s32 cur=g_s16(ctx,self+field);ctx->gpr[0]=(u32)cur;if((s16)i==cur)return;
        if(guest_call(ctx,PSO3_TWindowMenu_IsEntrySelectable,self,(u32)(s32)(s16)i)){g_w16(ctx,self+field,i);return;}}
}

/** 8016B980 PSO3_TWindowMenu_CursorDownSkipping (35 instructions). */
void port_TWindowMenu_CursorDownSkipping(CPUState* ctx){step35(ctx,WMENU_REMEMBERED_INDEX,1);}

/** 8016BA44 PSO3_TWindowMenu_CursorUpSkipping (35 instructions). */
void port_TWindowMenu_CursorUpSkipping(CPUState* ctx){step35(ctx,WMENU_REMEMBERED_INDEX,-1);}

/** 8016DEB4 PSO3_TVerticalMenuWindow_CursorDown (35 instructions). */
void port_TVerticalMenuWindow_CursorDown(CPUState* ctx){step35(ctx,WMENU_CURSOR,1);}

/* destructor that closes the windows at the listed fields (zeroing them when `zero`) */
static void dtorwin35(CPUState* ctx,u32 vtable,const u32* fields,int count,int zero){
    u32 self=ctx->gpr[3],flag=ctx->gpr[4];if(!self)return;g_w32(ctx,self+WINDOW_VTABLE,vtable);
    for(int i=0;i<count;++i){u32 w=g_u32(ctx,self+fields[i]);ctx->gpr[3]=w;if(w){guest_call(ctx,PSO3_Window_Close,w);if(zero){ctx->gpr[0]=0;g_w32(ctx,self+fields[i],0);}}}
    guest_call(ctx,PSO3_TObject_Dtor,self,0);if((s16)flag>0)guest_call(ctx,PSO3_Heap_Free,self);ctx->gpr[3]=self;
}

/** 80194A5C PSO3_TWindowMessageYesNo_Dtor (35 instructions). */
void port_TWindowMessageYesNo_Dtor(CPUState* ctx){static const u32 f[]={0x24,0x20};dtorwin35(ctx,VTABLE_TWindowMessageYesNo,f,2,1);}

/** 8016EE10 PSO3_TWindowMenu_CursorNext (35 instructions). */
void port_TWindowMenu_CursorNext(CPUState* ctx){step35(ctx,WMENU_CURSOR,1);}

/* TWindowKeyBoardHard fields (named in readability round 3). */
enum {
    WINDOW_KEYBOARD_FIELD = 0x74,   /* -> the field object edited by the keyboard window */
    KBHARD_LABEL_TIMER = 0x6C,   /* s32 frames the IME mode label stays visible (0x3C on typing) */
};

/** 801673D8 PSO3_TWindowKeyBoardHard_Ctor (35 instructions). Layout widget0xC5. */
void port_TWindowKeyBoardHard_Ctor(CPUState* ctx){
    u32 self=ctx->gpr[3],a=ctx->gpr[4],n=ctx->gpr[5],pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0xC5);
    guest_call(ctx,PSO3_TWindowEntryBase_Ctor,self,G_KBD_HANDLER_TABLE,(u32)(s32)(s16)n,pos);g_w32(ctx,self+WINDOW_VTABLE,VTABLE_TWindowKeyBoardHard);u32 vt=g_u32(ctx,G_TWINDOWKEYBOARDHARD_CLASS_NAME_PTR);g_w32(ctx,self,vt);
    g_w32(ctx,self+KEYBOARD_FLAGS,0);g_w32(ctx,self+WINDOW_KEYBOARD_FIELD,a);g_w32(ctx,self+0x68,0);g_w32(ctx,self+KBHARD_LABEL_TIMER,0);g_w32(ctx,self+0x70,7);
    guest_call(ctx,PSO3_TWindowKeyBoardHard_RefreshField,self);ctx->gpr[3]=self;
}

/** 8008C9E0 PSO3_TKeyBoardControl_Dtor (35 instructions). */
void port_TKeyBoardControl_Dtor(CPUState* ctx){static const u32 f[]={0x28,0x24,0x20};dtorwin35(ctx,VTABLE_TKeyBoardControl,f,3,0);}

/** 8016DF40 PSO3_TVerticalMenuWindow_CursorUp (35 instructions). */
void port_TVerticalMenuWindow_CursorUp(CPUState* ctx){step35(ctx,WMENU_CURSOR,-1);}

/** 801531B4 PSO3_TWindowEntrySync_Dtor (35 instructions). */
void port_TWindowEntrySync_Dtor(CPUState* ctx){static const u32 f[]={0x20,0x1C};dtorwin35(ctx,G_TWINDOWENTRYSYNC_VTABLE,f,2,1);}

/** 8016EE9C PSO3_TWindowMenu_CursorPrev (35 instructions). */
void port_TWindowMenu_CursorPrev(CPUState* ctx){step35(ctx,WMENU_CURSOR,-1);}

/** 802F8DEC PSO3_TCCWindowSelSortBase_Dtor (35 instructions). */
void port_TCCWindowSelSortBase_Dtor(CPUState* ctx){static const u32 f[]={0xAC,0xB0};dtorwin35(ctx,VTABLE_TCCWindowSelSortBase,f,2,1);}

/* TWindowSubCardList fields (named in readability round 3). */
enum {
    CARDLIST_STATE = 0x1C,   /* u8 state */
    CARDLIST_NOTIFY = 0x28,   /* window notified on exit */
    CARDLIST_PLAYER = 0x20,   /* player id -> pad slot */
    CARDLIST_SORT_SEL = 0x24,   /* chosen sort entry */
    CARDLIST_SCRATCH = 0x40,   /* embedded scratch block (CardCountList) */
};

/** 80305460 PSO3_TWindowSubCardList_Ctor (35 instructions). */
void port_TWindowSubCardList_Ctor(CPUState* ctx){
    u32 self=ctx->gpr[3],a=ctx->gpr[4],b=ctx->gpr[5];guest_call(ctx,PSO3_TObject_Ctor_80134A60);g_w32(ctx,self+WINDOW_VTABLE,VTABLE_TWindowSubCardList);
    g_w32(ctx,self,g_u32(ctx,G_TWINDOW_SUB_CARD_LIST_VTABLE_PTR));g_w8(ctx,self+CARDLIST_STATE,0);g_w16(ctx,self+0x1E,0xFFFF);g_w32(ctx,self+CARDLIST_NOTIFY,a);g_w32(ctx,self+CARDLIST_PLAYER,b);g_w32(ctx,self+CARDLIST_SORT_SEL,5);
    for(u32 o=0x2C;o<=0x3C;o+=4)g_w32(ctx,self+o,0);guest_call(ctx,PSO3_CardCountList_Alloc,self+CARDLIST_SCRATCH,0);ctx->gpr[3]=self;
}

/** 801786F8 PSO3_TWindowSubComCardList_Render (36 instructions). */
void port_TWindowSubComCardList_Render(CPUState* ctx){
    /* frame, parts, cursor, cursor bar, then icon and page counter */
    u32 self=ctx->gpr[3],p=guest_call(ctx,PSO3_TWindow_BuildDrawParamsScrolled);guest_call(ctx,PSO3_TWindow_DispatchByFlag80000,self,p);guest_call(ctx,PSO3_WinParts_UpdateAll,self,self+WINDOW_PARTS,p);
    guest_call(ctx,PSO3_TWindowMenu_DrawCursor,self,p);guest_call(ctx,PSO3_TWindowSubComCardList_DrawCursorBar,self,p);
    u32 a=g_u32(ctx,self+0x90);ctx->gpr[3]=a;if(a)guest_call(ctx,PSO3_Thunk_80182978,a,p);
    u32 b=g_u32(ctx,self+0x98);ctx->gpr[3]=b;if(b)guest_call(ctx,PSO3_TWindowList_DrawPageCounter,b,p);
}

/* chat record fields (named in readability round 3). */
enum {
    SCREC_FACES = 0xC,   /* face part descriptors, 4 bytes each (12 entries) */
};

/** 80152DD8 PSO3_TWindowPart_SetRectAndFlag (36 instructions). Rect, four flag halfwords, twelve part descriptors. */
void port_TWindowPart_SetRectAndFlag(CPUState* ctx){
    u32 self=ctx->gpr[3],d=ctx->gpr[4];guest_call(ctx,PSO3_TWindowPart_SetScaledRect_Thunk2,self,g_u32(ctx,d)&0xFF);
    for(u32 i=0;i<4;++i)guest_call(ctx,PSO3_TWindowPart_SetFlagAndRect_Thunk,self,g_u16(ctx,d+4+i*2),i);
    for(u32 i=0;i<12;++i)guest_call(ctx,PSO3_TWindowPart_SetFlagAndRectAlt_Thunk,self,d+SCREC_FACES+i*4,i);
}
