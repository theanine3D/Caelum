/* Batch39: window items/menus, short mail and symbol chat, deck-edit kind/card/character menus, trade lists and window rendering. */
#include "port.h"
static void set_fpr(CPUState* ctx,int r,double v){ctx->fpr[r]=v;ctx->ps1[r]=v;}
static void write_f32(CPUState* ctx,u32 a,double v){union{f32 f;u32 u;}x={(f32)v};g_w32(ctx,a,x.u);}
static f64 i2f39(CPUState* ctx,u32 lo,u32 magic){
    union{u64 u;f64 d;}m={((u64)g_u32(ctx,magic)<<32)|g_u32(ctx,magic+4)},x={((u64)0x43300000u<<32)|lo};return (f32)(x.d-m.d);
}
static u32 close39(CPUState* ctx,u32 a,u32 fn){u32 o=g_u32(ctx,a);if(o){guest_call(ctx,fn,o);g_w32(ctx,a,0);}return o;}

/* Window (TWindowBase family) object fields used below. */
enum {
    WINDOW_FLAGS        = 0x74,   /* u16: bit 0x100 = entries need ResetF20 */
    WINDOW_ENTRY_COUNT  = 0x76,   /* s16: entries added so far */
    WINDOW_CUR_INDEX    = 0x78,   /* s16: the entry that stays unflagged (flag 2 case) */
    WINDOW_MAX_ENTRIES  = 0x7A,   /* s16: capacity of the item list */
    WINDOW_SLOT_TABLE   = 0x84    /* ptr: per-entry {flags, value} pairs, 8 bytes each */
};
/* Pool constants (r2-relative, read with tools/port_peek.py). */
#define F32_SHORTMAIL_SCROLL_TOP   0x598C  /* f32 179.0 */
#define F32_MAINMENU_SCROLL_A      0x5CA8  /* f32 152.0 */
#define F32_MAINMENU_SCROLL_B      0x5CA4  /* f32 140.0 */
#define F32_TRADELIST_SCROLL_A     0x5A18  /* f32 405.0 */
#define F32_TRADELIST_SCROLL_B     0x5A1C  /* f32 124.0 */
#define F32_COLORMENU_SCROLL_A     0x5934  /* f32 193.0 */
#define F32_COLORMENU_SCROLL_B     0x5930  /* f32 128.0 */
#define F32_MSG_ENTRY_GAP          0x5BD8  /* f32 1.0: gap added below a revealed entry */
#define WINDOW_ENTRY_ROW_HEIGHT    0x14    /* each entry is 20 px tall (y = index * 20) */

/* Common object / window-entry fields. */
enum {
    TOBJ_VTABLE        = 0x18,   /* ptr: the object's vtable */
    WENTRY_Y           = 0x10,   /* f32: entry y */
    WENTRY_HEIGHT      = 0x18,   /* f32: entry height */
    WENTRY_COLOR       = 0x28    /* u32: text colour (ARGB) */
};
/* TCCMenuSeqBase: a menu sequence, linked into a global list and a per-kind table. */
enum {
    MENUSEQ_KIND       = 0x1C,   /* u32: sequence kind, index into MENUSEQ_BY_KIND_TABLE */
    MENUSEQ_FLAGS      = 0x30,   /* u32: bit 4 set by the ctor */
    MENUSEQ_PREV_HEAD  = 0x50,   /* ptr: list head before this sequence was registered */
    MENUSEQ_FONT_OK    = 0x58,   /* u32: copy of the single-byte-font flag */
    MENUSEQ_STATE      = 0x34,   /* s32: menu state */
    MENUSEQ_OWNER      = 0x3C,   /* u32: owning player index */
    MENUSEQ_ECHO_TIMER = 0x40,   /* s32: timer, starts at 30 */
    MS_STATE_TIME      = 0x48,   /* s32: frames in the current state */
    MS_COUNTDOWN       = 0x5C    /* s32: countdown */
};
#define MENUSEQ_BY_KIND_TABLE      G_MENUSEQ_OWNER_TABLE  /* table of sequence objects, 4 bytes per kind */
#define MENUSEQ_LIST_HEAD         G_MENUSEQ_LIST_HEAD  /* newest registered sequence */
#define MENUSEQ_COUNT             G_MENUSEQ_COUNT  /* number of registered sequences */
#define MENUSEQ_SHARED_FLAGS      G_MENUSEQ_SHARED_FLAGS  /* bit 0: keep the list head on destroy */
/* TCDeckEdit_SubMenu_SelectKind (choose the kind of deck / card list). */
enum {
    SELKIND_TITLE_LAYER = 0x20,  /* ptr: layout object of the title / caption */
    SELKIND_LIST_LAYER  = 0x24,  /* ptr: layout object of the kind list */
    SELKIND_OWNER       = 0x28,  /* ptr: ctor argument a */
    SELKIND_DECK        = 0x2C,  /* ptr: the deck being edited (0 = none) */
    SELKIND_DECK_KIND   = 0x38,  /* u32: kind of that deck (Object_Get20C) */
    SELKIND_BUSY        = 0x3C,  /* u32: nonzero = Update does nothing */
    SELKIND_COUNT_TEXT  = 0x54,  /* char[]: "cards / 30" caption */
    SELKIND_LABELS      = 0x70,  /* 9 label records, 16 bytes each */
    SELKIND_CALLBACK    = 0x100, /* u32: ctor argument cb */
    SELKIND_HELP_TEXT   = 0xF0,  /* ptr: help caption text */
    SELKIND_HELP_COLOR  = 0xF4,  /* u32: help caption colour */
    SELKIND_MODE        = 0x11C, /* u32: current kind mode (0, 1 or 2) */
    SELKIND_STATE       = 0x128, /* u32: 1 / 2 / 3 after the intro */
    SELKIND_FLAGS       = 0x12C  /* u32: bit 0 picks the help caption */
};
/* TCDeckEdit_SubMenu_SelectCard (the card selection screen). */
enum {
    SELCARD_CARD_VIEWER = 0x24,  /* ptr: TAeViewCardImage object */
    SELCARD_SUBMENU     = 0x30,  /* ptr: the four-item sub menu window */
    SELCARD_INPUT_MODE  = 0x40,  /* s32: which input handler runs in state 1 */
    SELCARD_SUBMENU_ARGS = 0xC28,/* 4 words: value for each sub menu item */
    SELCARD_STATE       = 0x2550,/* u32: state, jump table 8047EE08 */
    SELCARD_FLAGS       = 0x2558,/* u32: bit 0 set in state 11, bit 0x1000 set when field 256C > 3 */
    SUBDECK_USED_COPY   = 0x50,  /* copy of the owned counts table */
    SUBDECK_USED_COPY_SIZE = 0xBC4,
    SUBDECK_HISTOGRAM   = 0xD3C, /* card count histogram of the deck */
    DECK_GRID_REPEAT_B  = 0x256C /* s32: grid cursor repeat count */
};
/* TCDeckEdit_SubMenu_SelectChara (character selection). */
enum {
    SELCHARA_KIND       = 0x1C,  /* u32: ctor argument kind */
    SELCHARA_CHARA      = 0x20,  /* u32: selected character, -1 = none */
    SELCHARA_LIST_INDEX = 0x8C,  /* u32: list index of the first visible character */
    SELCHARA_LAYERS     = 0xA0,  /* ptr[9]: layer objects (vtable+8 destroys them) */
    SELCHARA_PORTRAIT_LAYER = 0xA8, /* ptr: layer that holds the portrait tiles */
    SELCHARA_FLAGS      = 0x138, /* u32: bit 0x20 = help requested */
    SELCHARA_STATE      = 0x13C, /* u32: 1-2 / 3-4 select the tile table */
    SELCHARA_PREV       = 0x24,  /* u32: previous character id (-1 = none) */
    SELCHARA_SCROLL_POS = 0x94,  /* f32: distance moved so far */
    SELCHARA_REPEAT     = 0x124, /* s32: consecutive scroll repeats */
    SELCHARA_FADE_ALPHA = 0x128, /* f32: fade alpha of the layers */
    SELCHARA_SCROLL_DIR = 0x140, /* u32: scroll direction */
    SELCHARA_LAST_DIR   = 0x144, /* u32: previous scroll direction */
    SELCHARA_TEXT_BOXES = 0xE0   /* 4 text boxes, 16 bytes each */
};
/* TCDeckEdit_MainMenu. */
enum {
    MAINMENU_PROMPT_KIND = 0x634,/* u32: follow-up prompt */
    MAINMENU_PROMPT_ARG  = 0x638,/* u32: argument of the follow-up prompt */
    MAINMENU_SUBSTATE    = 0x61C,/* s32: 6..9 pick a follow-up prompt */
    MAINMENU_DEFAULTS    = 0x660,/* u32[4]: per-prompt arguments */
    DECKMENU_CARD_COUNT  = 0x130,/* s32: number of cards in the deck */
    DECKMENU_SCROLL_POS  = 0x284 /* ptr: scroll position constant */
};
/* TWindowMainMenu / TWindowMainMenu1P. */
enum {
    MMENU_WINDOW  = 0x1C,        /* ptr: the menu window */
    MMENU_DEPTH   = 0x5C,        /* s16: number of pages entered */
    MMENU_CURSOR  = 0x5E,        /* s16: saved cursor */
    MMENU_FLAGS   = 0x58,        /* u32: bit 1 = active, bit 2 = busy */
    MMENU_PLAYER  = 0x60,        /* u32: player index */
    MMENU_PAGE    = 0x68         /* ptr: current page (entries of 8 bytes, next page at +4) */
};
/* TWindowMessage entry delays. */
enum {
    MSG_CURSOR       = 0x74,     /* s32: first entry not yet revealed */
    MSG_SLOT_TABLE   = 0x80,     /* ptr: per-entry {flags, delay} pairs, 8 bytes each */
    MSG_BOTTOM_Y     = 0x88,     /* f32: bottom of the revealed entries */
    MSG_ENTRY_COUNT  = 0x90      /* u32 */
};
/* TScrollListWindow. */
enum {
    SCROLLLIST_ITEM_INDEX = 0x6C,/* u32: index of the cursor in the whole list */
    SCROLLLIST_CURSOR     = 0x70,/* u32: cursor row */
    SCROLLLIST_ROW_COUNT  = 0x80,/* u32 */
    SCROLLLIST_ID_TABLE   = 0x84,/* ptr: s16 text ids */
    SCROLLLIST_DIRTY      = 0x90 /* u32: texts must be rebuilt */
};
/* TWindowSubLog. */
enum {
    SUBLOG_PARENT    = 0x20,     /* ptr: parent window */
    SUBLOG_LOG_VIEW  = 0x24,     /* ptr: log view object (scroll position at +0x40 / +0x50) */
    SUBLOG_INPUT     = 0x28,     /* ptr: chat input widget */
    SUBLOG_CHAT_TEXT = 0x2C      /* char[]: chat text */
};
/* TWindowBase sibling list (sorted by priority). */
enum {
    WINDOW_PREV      = 0x08,
    WINDOW_NEXT      = 0x0C,
    WINDOW_OWNER     = 0x10,
    WINDOW_FIRST_CHILD = 0x14,   /* on the owner: first window of the list */
    WINDOW_DEPTH     = 0x58      /* f32: draw depth, grows with the position in the list */
};
/* TWindowSubShortMail window pointers. */
enum {
    MAIL_WIN_3C = 0x3C, MAIL_MENU_WIN = 0x40, MAIL_ACTION_WIN = 0x44, MAIL_AUTOREPLY_STATUS_WIN = 0x48,
    MAIL_AUTOREPLY_MENU_WIN = 0x4C, MAIL_CONFIRM_WIN = 0x50, MAIL_CARDLIST_WIN = 0x54, MAIL_WIN_58 = 0x58,
    MAIL_KEYBOARD_WIN = 0x5C, MAIL_LIST_WIN = 0x38
};
/* TWindowSubSymbolChatPartsSet: part kind, position, orientation, slot table. */
enum {
    PARTSSET_KIND = 0x6D, PARTSSET_X = 0x6E, PARTSSET_Y = 0x70, PARTSSET_PART = 0x72, PARTSSET_KIND_OUT = 0x74,
    PARTSSET_ORIENTATION = 0x78, PARTSSET_FREE_SLOT = 0x7C, PARTSSET_FLIPX_PTR = 0x80, PARTSSET_FLIPY_PTR = 0x84,
    PARTSSET_DIRTY_PTR = 0x88
};
/* Stack slots. */
enum { STK_ARGS = 8, STK_ENTRY_ID = 8, STK_ENABLED = 0x10, STK_GROUP = 0xC, STK_SCRIPT_PTR = 8, STK_QUAD = 8, STK_VERTS = 8 };
/* More pool constants (r2-relative). */
#define F32_FUKIDASI_WRAP_W        0x6008  /* f32 200.0: wrap width of a bubble */
#define F32_FUKIDASI_PER_CHAR      0x6068  /* f32 3.3: width per character */
#define F32_FUKIDASI_BASE_W        0x606C  /* f32 55.5: base width */
#define F32_STREAK_TIME_LIMIT      0x52EC  /* f32 20.0: past this a third quad is drawn */
#define F32_STREAK_HALF            0x52FC  /* f32 0.5 */
#define F32_STREAK_HEIGHT_SCALE    0x52E8  /* f32 10.0 */
#define F32_STREAK_U_A             0x52E4  /* f32 0.9140625 */
#define F32_STREAK_U_B             0x52E0  /* f32 0.953125 */
#define F32_STREAK_V_B             0x52DC  /* f32 0.578125 */
#define F32_STREAK_U_C             0x52D8  /* f32 0.9921875 */
#define F32_SUBLOG_INPUT_Y         0x59B8  /* f32 200.0: log view target while typing */
#define F32_SUBLOG_IDLE_Y          0x59B4  /* f32 408.0: log view target otherwise */
#define F32_SUBLOG_SCROLL_UP       0x59B0  /* f32 -6.0 */
#define F32_SUBLOG_SCROLL_DOWN     0x59AC  /* f32 6.0 */
#define F32_QUESTLIST_SCROLL_TOP   0x5A00  /* f32 179.0 */
#define F32_SUBMENU_SCROLL_TOP     0x3C0C  /* f32 200.0 */
#define F32_SELCHARA_ZERO          0x3BD4  /* f32 0.0 */
#define F32_SELCHARA_ONE           0x3BD8  /* f32 1.0 */
#define F32_SELCARD_ZERO           0x3C14  /* f32 0.0 */
#define F32_KEYBOARD_Z_NUM         0x5D2C  /* f32 -1.0 */
#define F32_KEYBOARD_Z_BIAS        0x5D28  /* f32 0.0897 */
#define F32_KEYBOARD_LINE_H        0x5D40  /* f32 20.0: line advance */
#define F32_WINDOW_DEPTH_INIT      0x5B24  /* f32 -1.3 */
#define F32_WINDOW_DEPTH_STEP      0x5B28  /* f32 -0.3 */
#define U32_SCROLLLIST_COLOR       0x4CEC  /* u32 0xFFFFFFFF: row colour */
#define U32_SCROLLLIST_CURSOR_COLOR 0x4CE8 /* u32 0xFF000000: cursor row colour */
#define F32_SCROLLLIST_Y_ADJUST    0x4C60  /* f32 1.0 */

/** 802F09C4 PSO3_TCCAeObjCard_Render (8 instructions). Forwards to the card base renderer. */
void port_TCCAeObjCard_Render(CPUState* ctx){ctx->gpr[3]=guest_call(ctx,PSO3_TCCAeObjCardBase_Render,ctx->gpr[3]);}

/** 800CDC3C PSO3_TObjPlayer_IsStoredSubOutsideList (9 instructions). */
void port_TObjPlayer_IsStoredSubOutsideList(CPUState* ctx){ctx->gpr[3]=guest_call(ctx,PSO3_Scene_IsSubOutsideList,guest_call(ctx,PSO3_TObjPlayer_Get3DC,ctx->gpr[3]));}

/** 8016C4E8 PSO3_TWindow_AddItemImpl (81 instructions). Appends an entry at y=count*20; flag bits pick text/entry flags. */
void port_TWindow_AddItemImpl(CPUState* ctx){
    /* r3 window, r4 text, r5 item flags, r6 value stored in the slot, r7 extra word (entry+0x28). */
    u32 self=ctx->gpr[3],text=ctx->gpr[4],flags=ctx->gpr[5],val=ctx->gpr[6],extra=ctx->gpr[7];s32 n=g_s16(ctx,self+WINDOW_ENTRY_COUNT);
    /* Full: return 0 and add nothing. */
    if(n>=g_s16(ctx,self+WINDOW_MAX_ENTRIES)){ctx->gpr[3]=0;return;}
    /* Take the next entry, put it at y = index * 20 and set its text. */
    u32 e=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,(u32)n);n=g_s16(ctx,self+WINDOW_ENTRY_COUNT);u32 slot=g_u32(ctx,self+WINDOW_SLOT_TABLE)+((u32)n<<3);
    write_f32(ctx,e+WENTRY_Y,i2f39(ctx,((u32)n*WINDOW_ENTRY_ROW_HEIGHT)^0x80000000u,G_WINDOW_ENTRY_Y_MAGIC));g_w32(ctx,e+WENTRY_COLOR,extra);
    guest_call(ctx,PSO3_WEntry_SetText,e,text,(flags&1)?0x20u:0u);
    /* Item flag bits 4 / 8 / 0x40 set entry flags 1 / 0x40 / 0x200; bit 2 sets entry flag 8 unless it is the current index. */
    if(flags&4)guest_call(ctx,PSO3_WEntry_SetFlag1,e);if(flags&8)guest_call(ctx,PSO3_WEntry_SetFlag40,e);if(flags&0x40)guest_call(ctx,PSO3_WEntry_SetFlag200,e);
    if(flags&2){if(g_s16(ctx,self+WINDOW_ENTRY_COUNT)==g_s16(ctx,self+WINDOW_CUR_INDEX))flags&=~2u;else guest_call(ctx,PSO3_WEntry_SetFlag8,e);}
    if(g_u16(ctx,self+WINDOW_FLAGS)&0x100)guest_call(ctx,PSO3_TWindow_ResetF20,e);guest_call(ctx,PSO3_TWindowText_MeasureWrapDefault,e);
    /* Store {flags, value} in the slot table and count the entry. */
    g_w32(ctx,slot,flags);g_w32(ctx,slot+4,val);g_w16(ctx,self+WINDOW_ENTRY_COUNT,(u32)(g_s16(ctx,self+WINDOW_ENTRY_COUNT)+1));ctx->gpr[3]=1;
}

static void item39(CPUState* ctx,u32 w,int on,u32 text,u32 val){guest_call(ctx,on?PSO3_TWindow_AddItem:PSO3_TWindow_AddItemDisabled,w,guest_call(ctx,PSO3_Text_GetGroup2,text),6,val);}

/** 8017B608 PSO3_TWindowSubShortMail_CreateMainMenu (82 instructions). Items enabled only in scene15 / with mail. */
void port_TWindowSubShortMail_CreateMainMenu(CPUState* ctx){
    /* Menu window with 3 items; item 0x8E and 0x128 need scene 15, item 0xF2 needs mail (global 5144 > 0). */
    u32 t=guest_call(ctx,PSO3_Text_GetGroup2,0x4C),w=guest_call(ctx,PSO3_TWindowMenu_CreateWithScroll_Thunk,guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0xA2),3,t);
    item39(ctx,w,guest_call(ctx,PSO3_Scene_GetCurrent_8000E9C8)==0xF,0x8E,3);item39(ctx,w,(s32)guest_call(ctx,PSO3_Global_Get5144)>0,0xF2,7);
    item39(ctx,w,guest_call(ctx,PSO3_Scene_GetCurrent_8000E9C8)==0xF,0x128,0x13);
    /* Scroll the window to y 179.0 and lay out the entries. */
    guest_call(ctx,PSO3_TWindowBase_SetFlag10,w);set_fpr(ctx,1,g_f32(ctx,GUEST_R2-F32_SHORTMAIL_SCROLL_TOP));guest_call(ctx,PSO3_TWindow_SetScrollTop,w);guest_call(ctx,PSO3_TWindow_LayoutEntriesScroll,w);
    guest_call(ctx,PSO3_TWindow_SetFlag30Bit19,w);ctx->gpr[3]=w;
}

/* TWindowSubSymbolChat fields. */
enum {
    SYMCHAT_SLOT_INDEX = 0x1E,   /* s16: index of the symbol slot being edited */
    SYMCHAT_PLAYER     = 0x28,   /* ptr: player slot object that receives the change */
    SYMCHAT_PART       = 0x50    /* ptr: object that holds the part's two signed halves (a, b) */
};
/* TWindowSubSymbolChat chat record fields (named in readability round 3). */
enum {
    SCREC_FACES = 0xC,   /* face parts, 4 bytes each (id at +0) */
};

/** 8017D540 PSO3_TWindowSubSymbolChat_ApplyPartToSymbol (82 instructions). Sets the slot bytes or packs flags into a free slot. */
void port_TWindowSubSymbolChat_ApplyPartToSymbol(CPUState* ctx){
    /* a / b: the part values; used = occupied-slot map; tab = slot table; freen = number of free slots. */
    u32 self=ctx->gpr[3];s32 a=(s16)guest_call(ctx,PSO3_Object_GetSignedHalf6e,g_u32(ctx,self+SYMCHAT_PART)),b=(s16)guest_call(ctx,PSO3_Object_GetSignedHalf70,g_u32(ctx,self+SYMCHAT_PART));
    u32 used=guest_call(ctx,PSO3_Global_Get5d70),tab=guest_call(ctx,PSO3_Object_GetAt1cB);s32 freen=(s32)guest_call(ctx,PSO3_Object_GetFreeSlots),idx=g_s16(ctx,self+SYMCHAT_SLOT_INDEX);
    /* Slot index inside the free range: write the bytes directly, and tell the network if the flag is set. */
    if(freen>idx){
        guest_call(ctx,PSO3_Slot_SetBytes,g_u32(ctx,self+SYMCHAT_PLAYER),(u32)idx,(u32)g_s8(ctx,tab+((u32)idx<<2)+SCREC_FACES),(u32)a,(u32)b,g_u32(ctx,G_SD_SYMCHAT_MODE_WORD),g_u32(ctx,G_SYMCHAT_MODE_WORD2));
        if(!g_u32(ctx,G_SD_SYMCHAT_MIRROR_FLAG))return;idx=g_s16(ctx,self+SYMCHAT_SLOT_INDEX);
        guest_call(ctx,PSO3_Net_SendSmallPacket,g_u32(ctx,self+SYMCHAT_PLAYER),(u32)g_s8(ctx,tab+((u32)idx<<2)+SCREC_FACES),(u32)(0x40-a),(u32)b,g_u32(ctx,G_SD_SYMCHAT_MODE_WORD)==0,g_u32(ctx,G_SYMCHAT_MODE_WORD2));
        return;}
    /* Otherwise pack a + b*2 into the skip-th occupied slot (slots 0-3). */
    s32 skip=idx-freen;u32 packed=(u32)(a+b*2);
    for(u32 i=0;i<4;++i){if(!guest_call(ctx,PSO3_IsByteNotFFAtIndexed,used,i))continue;if(skip-- >0)continue;
        u32 v=g_u16(ctx,tab+(i<<1)+4)&0xFF;guest_call(ctx,PSO3_Object_SetFFAt20,g_u32(ctx,self+SYMCHAT_PLAYER),i);
        guest_call(ctx,PSO3_PlayerSlot_SetPackedFlags,g_u32(ctx,self+SYMCHAT_PLAYER),v,(u32)g_s8(ctx,G_SYMCHAT_SELECTED_BYTE),packed,g_u32(ctx,G_SD_SYMCHAT_MODE_WORD),g_u32(ctx,G_SYMCHAT_MODE_WORD2));return;}
}

/* TCDeckEdit_SubMenu_SelectKind fields (named in readability round 3). */
enum {
    DECKEDIT_RESULT = 0x124,   /* s32 chosen kind, -1 = none */
};

/** 8027F738 PSO3_TCDeckEdit_SubMenu_SelectKind_Ctor (82 instructions). Mode -1 becomes0; deck kind swaps modes1/2. */
void port_TCDeckEdit_SubMenu_SelectKind_Ctor(CPUState* ctx){
    u32 self=ctx->gpr[3],a=ctx->gpr[4],deck=ctx->gpr[5],mode=ctx->gpr[6],cb=ctx->gpr[7];guest_call(ctx,PSO3_TObject_Ctor_80134A60,self,a,deck,mode,cb);
    /* Install the vtable; without a deck the object stays bare. */
    g_w32(ctx,self+TOBJ_VTABLE,VTABLE_TCDeckEdit_SubMenu_SelectKind);g_w32(ctx,self,g_u32(ctx,G_CLASSNAME_TCDECKEDIT_SUBMENU_SELECTKIND));ctx->gpr[3]=self;if(!deck)return;
    g_w32(ctx,self+SELKIND_OWNER,a);g_w32(ctx,self+SELKIND_DECK,deck);g_w32(ctx,self+SELKIND_DECK_KIND,guest_call(ctx,PSO3_Object_Get20C,deck));
    /* Remember the arguments and clear the layer / state fields. */
    static const u16 z[]={0x3C,0x44,0x40,0x48,0x4C,0x50,0x30,0x34,0x120,0x128,0x24,0x130,0x12C};for(u32 i=0;i<13;++i)g_w32(ctx,self+z[i],0);
    g_w32(ctx,self+SELKIND_MODE,mode==0xFFFFFFFFu?0:mode);g_w32(ctx,self+DECKEDIT_RESULT,0xFFFFFFFFu);g_w32(ctx,self+SELKIND_CALLBACK,cb);
    /* Deck kind 0 cannot use mode 2, kind 1 cannot use mode 1. */
    u32 k=g_u32(ctx,self+SELKIND_DECK_KIND),m=g_u32(ctx,self+SELKIND_MODE);if(k==0){if(m==2)g_w32(ctx,self+SELKIND_MODE,1);}else if(k==1&&m==1)g_w32(ctx,self+SELKIND_MODE,2);
    ctx->gpr[3]=self;
}

/* TCCMenuSeqBase fields (named in readability round 3). */
enum {
    MENUSEQ_PREV_STATE = 0x38,   /* s32 previous menu state (-1 at start) */
    MENUSEQ_FRAME_COUNT = 0x44,   /* s32 frames since creation, +1 per update */
};

/** 802AAADC PSO3_TCCMenuSeqBase_Ctor (83 instructions). Registers the sequence and closes leftover menu windows. */
void port_TCCMenuSeqBase_Ctor(CPUState* ctx){
    u32 self=ctx->gpr[3],kind=ctx->gpr[5];guest_call(ctx,PSO3_TObject_Ctor_80134A60,self,ctx->gpr[4],kind);
    /* Vtable and default field values. */
    g_w32(ctx,self+TOBJ_VTABLE,VTABLE_TCCMenuSeqBase);g_w32(ctx,self,g_u32(ctx,G_TCCMENUSEQBASE_CLASS_PTR));
    g_w32(ctx,self+MENUSEQ_STATE,0);g_w32(ctx,self+MENUSEQ_PREV_STATE,0xFFFFFFFFu);g_w32(ctx,self+MENUSEQ_FLAGS,0);g_w32(ctx,self+MS_STATE_TIME,0);g_w32(ctx,self+MENUSEQ_OWNER,0);g_w32(ctx,self+MENUSEQ_ECHO_TIMER,0x1E);
    g_w32(ctx,self+MENUSEQ_KIND,kind);g_w32(ctx,self+0x54,0);g_w32(ctx,self+MS_COUNTDOWN,0);g_w32(ctx,self+MENUSEQ_FRAME_COUNT,0);g_w32(ctx,self+0x4C,0);
    g_w32(ctx,self+MENUSEQ_FONT_OK,g_u32(ctx,G_GAME_FONT_SINGLE_BYTE_OK)!=0);g_w32(ctx,self+MENUSEQ_FLAGS,g_u32(ctx,self+MENUSEQ_FLAGS)|4);
    /* Per player slot: set or clear the slot flags depending on the battle context. */
    for(u32 i=0;i<4;++i)guest_call(ctx,guest_call(ctx,PSO3_PlayerBattleCtx_GetIfNotInBattle,i)?PSO3_TCCMenuSeqBase_SetPlayerSlotFlags:PSO3_TCCMenuSeqBase_ClearPlayerSlotFlags,i,1);
    /* Push this sequence on the global list and count it. */
    g_w32(ctx,self+MENUSEQ_PREV_HEAD,g_u32(ctx,MENUSEQ_LIST_HEAD));g_w32(ctx,MENUSEQ_LIST_HEAD,self);g_w32(ctx,MENUSEQ_COUNT,g_u32(ctx,MENUSEQ_COUNT)+1);
    /* Register by kind, then close leftover menu windows. */
    g_w32(ctx,MENUSEQ_BY_KIND_TABLE+(g_u32(ctx,self+MENUSEQ_KIND)<<2),self);
    close39(ctx,G_YESNO_WINDOW,PSO3_UIObject_DeleteWrap);close39(ctx,G_MESSAGE_PAGE_8057DD8C,PSO3_Window_Close);close39(ctx,G_SCROLLBAR_WINDOW_8057DD90,PSO3_Window_Close);ctx->gpr[3]=self;
}

/* TWindowMainMenu fields (named in readability round 3). */
enum {
    MMENU_HOVER = 0x54,   /* u32: hovered entry id (0x28 = none) */
};

/** 8016A504 PSO3_TWindowMainMenu_BuildMenu (84 instructions). Up to8 entries until id0x28; ResolveEntry picks enabled/group. */
void port_TWindowMainMenu_BuildMenu(CPUState* ctx){
    u32 self=ctx->gpr[3],list=ctx->gpr[4],sp=port_frame_enter(ctx,0x30);
    /* Create the menu window on first use. */
    if(!g_u32(ctx,self+MMENU_WINDOW)){u32 pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0x1A);g_w32(ctx,self+MMENU_WINDOW,guest_call(ctx,PSO3_TWindowMenuMainMenu_Create,pos,g_u32(ctx,self+MMENU_PLAYER)));g_w32(ctx,self+MMENU_HOVER,0x28);}
    /* Reset the window and open it. */
    u32 w=g_u32(ctx,self+MMENU_WINDOW);guest_call(ctx,PSO3_TCameraEditor_ClearConfirmFlagAndRefresh,w);guest_call(ctx,PSO3_TWindowMainMenu_Menu_ClearFlag4,w);guest_call(ctx,PSO3_TWindow_OpenWithSE,w);guest_call(ctx,PSO3_TWindowMenu_ClearItems,w);
    /* Add up to 8 entries until id 0x28; ResolveEntry gives the final id, enabled and group flags. */
    for(u32 i=0;i<8;++i,list+=8){s32 id=g_s16(ctx,list);g_w16(ctx,sp+STK_ENTRY_ID,(u32)id);if(id==0x28)break;
        if(!guest_call(ctx,PSO3_TWindowMainMenu_ResolveEntry,self,sp+STK_ENTRY_ID,sp+STK_ENABLED,sp+STK_GROUP))continue;u32 v=(u32)g_s16(ctx,sp+STK_ENTRY_ID);
        if(!g_u32(ctx,sp+STK_ENABLED))guest_call(ctx,PSO3_TWindow_AddItemDisabledFromGroup2,w,v);else guest_call(ctx,g_u32(ctx,sp+STK_GROUP)?PSO3_TWindow_AddItemFromGroup2A:PSO3_TWindow_AddItemFromGroup2B,w,v);}
    /* Scroll limits 152.0 / 140.0, restore the cursor and play the open sound. */
    set_fpr(ctx,1,g_f32(ctx,GUEST_R2-F32_MAINMENU_SCROLL_A));set_fpr(ctx,2,g_f32(ctx,GUEST_R2-F32_MAINMENU_SCROLL_B));guest_call(ctx,PSO3_TWindow_SetScrollBottom,w);guest_call(ctx,PSO3_TWindow_LayoutEntriesScroll,w);
    guest_call(ctx,PSO3_TWindowMenu_SetCursorClamped,w,(u32)g_s16(ctx,self+MMENU_CURSOR));guest_call(ctx,PSO3_TWindowMainMenu_SetHoverEntry,self,guest_call(ctx,PSO3_Window_GetCurrentEntry,w));
    guest_call(ctx,PSO3_SE_Play_80130608,0x5142Bu,0,0,0);port_frame_leave(ctx,0x30);
}

/** 8016FB80 PSO3_TWindowMessage_TickEntryDelays (84 instructions). Counts down delays, then reveals ready entries from the cursor. */
void port_TWindowMessage_TickEntryDelays(CPUState* ctx){
    u32 self=ctx->gpr[3];
    /* Count down the delay of every waiting entry that has text (slot flag 4 = waiting). */
    for(u32 i=0;i<g_u32(ctx,self+MSG_ENTRY_COUNT);++i){if(!guest_call(ctx,PSO3_WEntry_GetText,guest_call(ctx,PSO3_TWindowBase_GetEntry,self,i)))continue;
        u32 p=g_u32(ctx,self+MSG_SLOT_TABLE)+(i<<3);if((g_u32(ctx,p)&4)&&(s32)g_u32(ctx,p+4)>0)g_w32(ctx,p+4,g_u32(ctx,p+4)-1);}
    /* From the cursor on, reveal every entry whose delay ran out and grow the bottom edge. */
    s32 k=(s32)g_u32(ctx,self+MSG_CURSOR);u32 e=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,(u32)k),p=g_u32(ctx,self+MSG_SLOT_TABLE)+((u32)k<<3);f64 gap=g_f32(ctx,GUEST_R2-F32_MSG_ENTRY_GAP);
    while(guest_call(ctx,PSO3_WEntry_GetText,e)&&(s32)g_u32(ctx,p+4)<=0&&(g_u32(ctx,p)&4)){
        g_w32(ctx,p,g_u32(ctx,p)&~4u);f64 v=(f32)(gap+(f32)(g_f32(ctx,e+WENTRY_Y)+g_f32(ctx,e+WENTRY_HEIGHT)));if(!(g_f32(ctx,self+MSG_BOTTOM_Y)>=v))write_f32(ctx,self+MSG_BOTTOM_Y,v);
        if(++k>=(s32)g_u32(ctx,self+MSG_ENTRY_COUNT))k=0;if(k==(s32)g_u32(ctx,self+MSG_CURSOR))break;
        e=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,(u32)k);p=g_u32(ctx,self+MSG_SLOT_TABLE)+((u32)k<<3);}
}

/** 801498B0 PSO3_Ui2D_ShiftGroupVertices (85 instructions). Walks a script stream, offsetting vertices of group `id` (record8). */
void port_Ui2D_ShiftGroupVertices(CPUState* ctx){
    u32 sp=port_frame_enter(ctx,0x20),id=ctx->gpr[6]&0xFFFF;g_w32(ctx,sp+STK_SCRIPT_PTR,ctx->gpr[3]);s32 d[2];u32 in[2]={ctx->gpr[4],ctx->gpr[5]};
    /* Byte-swap the two 16-bit offsets (x, y) into d[]. */
    for(int j=0;j<2;++j){s32 x=(s16)in[j];u32 s=(u32)x>>31,t=((u32)x<<24)-s;t=(t<<8)|(t>>24);d[j]=(s16)(t+s);}
    /* Walk the stream: records other than type 8 / group id are skipped. */
    for(;;){u32 p=g_u32(ctx,sp+STK_SCRIPT_PTR);u32 h=(u32)g_s16(ctx,p);if((h&0xFF)==0xFF)break;
        if((h&0xFF)!=8||(g_s16(ctx,p+2)&0x1FFF)!=(s32)id){guest_call(ctx,PSO3_ScriptStream_SkipValueAlt,sp+STK_SCRIPT_PTR);continue;}
        g_w16(ctx,p,h&~0x3000u);guest_call(ctx,PSO3_ScriptStream_SkipValueAlt,sp+STK_SCRIPT_PTR);p=g_u32(ctx,sp+STK_SCRIPT_PTR)+4;u32 n=(u32)(g_s16(ctx,p)&0x1FFF);g_w32(ctx,sp+STK_SCRIPT_PTR,p+2);
        for(;n&0xFFFF;--n){p=g_u32(ctx,sp+STK_SCRIPT_PTR);s32 c=g_s16(ctx,p);if((s16)c<0)c=(s16)-c;g_w32(ctx,sp+STK_SCRIPT_PTR,p+2);
            while((s16)c){--c;p=g_u32(ctx,sp+STK_SCRIPT_PTR)+2;g_w32(ctx,sp+STK_SCRIPT_PTR,p);g_w16(ctx,p,(u32)(g_s16(ctx,p)+d[0]));
                p=g_u32(ctx,sp+STK_SCRIPT_PTR)+2;g_w32(ctx,sp+STK_SCRIPT_PTR,p);g_w16(ctx,p,(u32)(g_s16(ctx,p)+d[1]));g_w32(ctx,sp+STK_SCRIPT_PTR,p+2);}}}
    port_frame_leave(ctx,0x20);
}

/** 8017C268 PSO3_TWindowSubShortMail_Dtor (85 instructions). Closes sub windows, syncs auto-reply, frees when asked. */
void port_TWindowSubShortMail_Dtor(CPUState* ctx){
    u32 self=ctx->gpr[3],fl=ctx->gpr[4];if(!self){ctx->gpr[3]=0;return;}g_w32(ctx,self+TOBJ_VTABLE,VTABLE_TWindowSubShortMail);
    /* Close the sub objects and windows, then sync auto-reply with the server. */
    close39(ctx,self+MAIL_CONFIRM_WIN,PSO3_UIObject_DeleteWrap);close39(ctx,self+MAIL_KEYBOARD_WIN,PSO3_UIObject_MarkForDelete_80017B74);
    static const u8 w[]={MAIL_AUTOREPLY_MENU_WIN,MAIL_AUTOREPLY_STATUS_WIN,MAIL_ACTION_WIN,MAIL_WIN_3C,MAIL_LIST_WIN,MAIL_WIN_58,MAIL_CARDLIST_WIN,MAIL_MENU_WIN};for(u32 i=0;i<8;++i)close39(ctx,self+w[i],PSO3_Window_Close);
    guest_call(ctx,PSO3_List_ProcessActive8);guest_call(ctx,PSO3_AutoReply_SyncToServer);guest_call(ctx,PSO3_TObject_Dtor,self,0);if((s16)fl>0)guest_call(ctx,PSO3_Heap_Free,self);ctx->gpr[3]=self;
}

/* LobbyMenu fields (named in readability round 3). */
enum {
    LOBBY_WIN_QUEST = 0x7C,   /* -> the quest/trade list window */
};

/* TWindow fields (named in readability round 3). */
enum {
    WINDOW_PLAYER_SLOT = 0x20,   /* s16 player seat the window belongs to */
};

/** 80175D1C PSO3_TWindow_TradeList_Open (86 instructions). Key0 gives two fixed items, else the trade entries for that key. */
void port_TWindow_TradeList_Open(CPUState* ctx){
    u32 self=ctx->gpr[3],list=ctx->gpr[4],key=ctx->gpr[5],t=guest_call(ctx,PSO3_TPairText_TestFlag4WithEntry,g_u32(ctx,self+LOBBY_WIN_QUEST),key);
    u32 w=guest_call(ctx,PSO3_TWindowMenu_CreateWithScroll_Thunk,guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0x95),0x20,t);
    /* Key 0 lists two fixed items; otherwise one item per trade entry with that key (32 bytes each). */
    if(!key){for(u32 i=0;i<2;++i)guest_call(ctx,PSO3_TWindow_AddItem,w,guest_call(ctx,PSO3_Text_GetGroup2_Thunk2,self,i),6,i);
        guest_call(ctx,PSO3_TWindowMenu_SetCursorClamped,w,(u32)(s32)(s16)guest_call(ctx,PSO3_GameData_TestFlags10_ThunkL,g_u32(ctx,self+WINDOW_PLAYER_SLOT)));}
    else{u32 cur=guest_call(ctx,PSO3_List_Find5ByKey,list,key&0xFFFF)&0xFFFF,d=guest_call(ctx,PSO3_TradeDataPtr_Get);s32 n=g_u8(ctx,d+1);u32 p=d+4,row=0;
        for(s32 i=0;i<n;++i,p+=0x20){if(g_u16(ctx,p)!=key)continue;u32 v=g_u16(ctx,p+2);guest_call(ctx,PSO3_TWindow_AddItem,w,p+4,6,v);
            if(cur==v)guest_call(ctx,PSO3_TWindowMenu_SetCursorClamped,w,(u32)(s32)(s16)row);++row;}}
    /* Scroll limits 405.0 / 124.0 and lay out. */
    guest_call(ctx,PSO3_TWindowBase_SetFlag10,w);set_fpr(ctx,1,g_f32(ctx,GUEST_R2-F32_TRADELIST_SCROLL_A));set_fpr(ctx,2,g_f32(ctx,GUEST_R2-F32_TRADELIST_SCROLL_B));guest_call(ctx,PSO3_TWindow_SetScrollBottom,w);
    guest_call(ctx,PSO3_TWindow_LayoutEntriesScroll,w);guest_call(ctx,PSO3_TWindow_SetFlag30Bit19,w);ctx->gpr[3]=w;
}

/** 802AA984 PSO3_TCCMenuSeqBase_Dtor (86 instructions). Unregisters the sequence; last one restores menu seq0x21C. */
void port_TCCMenuSeqBase_Dtor(CPUState* ctx){
    u32 self=ctx->gpr[3],fl=ctx->gpr[4];if(!self){ctx->gpr[3]=0;return;}g_w32(ctx,self+TOBJ_VTABLE,VTABLE_TCCMenuSeqBase);
    close39(ctx,G_YESNO_WINDOW,PSO3_UIObject_DeleteWrap);close39(ctx,G_MESSAGE_PAGE_8057DD8C,PSO3_Window_Close);close39(ctx,G_SCROLLBAR_WINDOW_8057DD90,PSO3_Window_Close);
    /* Pop this sequence off the global list. */
    u32 b=g_u32(ctx,MENUSEQ_SHARED_FLAGS)&1;g_w32(ctx,MENUSEQ_LIST_HEAD,b?0:g_u32(ctx,self+MENUSEQ_PREV_HEAD));
    u32 n=g_u32(ctx,MENUSEQ_COUNT)-1;g_w32(ctx,MENUSEQ_COUNT,n);
    /* Last sequence gone: kinds 1, 2 and 0x11 restore menu seq 0x21C. */
    if(!n){u32 k=g_u32(ctx,self+MENUSEQ_KIND);if(k==1||k==2||k==0x11)guest_call(ctx,PSO3_TCCMenuSeqBase_SetActiveMenuSeq,0x21C);g_w32(ctx,MENUSEQ_SHARED_FLAGS,0);close39(ctx,G_PLAYERSEL_WINDOW,PSO3_Window_Close);}
    /* Clear the card grid and unregister. */
    u32 g=guest_call(ctx,PSO3_TCCMenuSeqBase_GetCardGridEntry,g_u32(ctx,self+MENUSEQ_KIND),0,0);if(g)guest_call(ctx,SDK_memset,g,0,0x960);
    g_w32(ctx,MENUSEQ_BY_KIND_TABLE+(g_u32(ctx,self+MENUSEQ_KIND)<<2),0);guest_call(ctx,PSO3_TObject_Dtor,self,0);if((s16)fl>0)guest_call(ctx,PSO3_Heap_Free,self);ctx->gpr[3]=self;
}

/* TAeLayer fields (named in readability round 3). */
enum {
    AE_ELEM = 0x1C,   /* layout element embedded in an Ae layer */
};

/** 8027EC8C PSO3_TCDeckEdit_SubMenu_SelectKind_StateIntroDone (88 instructions). Fills the kind labels after the intro. */
void port_TCDeckEdit_SubMenu_SelectKind_StateIntroDone(CPUState* ctx){
    u32 self=ctx->gpr[3],o=g_u32(ctx,self+SELKIND_TITLE_LAYER);if(!o||!guest_call(ctx,PSO3_CardObjFlags_Test80,o+AE_ELEM))return;
    guest_call(ctx,PSO3_CardObjFlags_Set20_8024F244,g_u32(ctx,self+SELKIND_TITLE_LAYER)+AE_ELEM);o=g_u32(ctx,self+SELKIND_LIST_LAYER);if(!o)return;guest_call(ctx,PSO3_AeFlags4_ClearE0,o+AE_ELEM);
    /* Set the nine kind labels (kind 1 / 2 hidden for the matching deck kind). */
    for(u32 k=0;k<9;++k){u32 m=g_u32(ctx,self+SELKIND_DECK_KIND);if((k==1&&m==1)||(k==2&&m==0))continue;u32 l=g_u32(ctx,self+SELKIND_LIST_LAYER);if(l)l+=0x1C;
        guest_call(ctx,PSO3_LayoutElem_SetTextBoxed_80224D64,l,g_u32(ctx,G_SELKIND_LABEL_TEXT_IDS+(k<<2)),self+SELKIND_LABELS+(k<<4));}
    o=g_u32(ctx,self+SELKIND_LIST_LAYER);guest_call(ctx,PSO3_LayoutElem_SetTextByIndex_8024EFF0,o+AE_ELEM,g_u32(ctx,G_SELKIND_LABELS+(g_u32(ctx,self+SELKIND_MODE)<<2)),0x1E,o);
    /* A deck with flag 0x10: show the text-27 note and enter state 2, otherwise state 3. */
    u32 deck=g_u32(ctx,self+SELKIND_DECK);
    if(deck&&guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectKind_Deck_TestFlag348,deck,0x10)){u32 t=guest_call(ctx,PSO3_Text27_GetOrDefault,0x4F);guest_call(ctx,PSO3_TWindow_AddLine_Thunk2,G_CDECKEDIT_SELKIND_WINDOW_RECT,G_SELKIND_ADDLINE_VEC2,t,0);
        guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectKind_Deck_ClearFlag10,g_u32(ctx,self+SELKIND_DECK));g_w32(ctx,self+SELKIND_STATE,2);}
    else g_w32(ctx,self+SELKIND_STATE,3);
}

static f64 fma39(CPUState* ctx,f64 a,f64 c,f64 b,int sub,int neg){f64 r=(f32)(a*c+(sub?-b:b));if(neg)r=-r;ppc_fma(ctx,a,c,b,true,sub!=0,neg!=0,&r);return r;}
static u32 ctiwz39(f64 v){if(v!=v)return 0x80000000u;if(v>=2147483648.0)return 0x7FFFFFFFu;if(v<=-2147483649.0)return 0x80000000u;return (u32)(s32)v;}

/* ShortCut fields (named in readability round 3). */
enum {
    SHORTCUTLIST_PAGE_LIST = 0x8C,   /* -> TWindowList page window (page counter) */
};

/** 8017AB40 PSO3_ShortCut_RebuildList (89 instructions). Four shortcut rows labelled by entry kind0-4. */
void port_ShortCut_RebuildList(CPUState* ctx){
    u32 self=ctx->gpr[3];guest_call(ctx,PSO3_TWindow_SelectedEntryArg_Thunk,self);guest_call(ctx,PSO3_TWindow_ResetEntries,self);
    u32 k=(u32)((s32)(s8)guest_call(ctx,PSO3_Object_GetByte0,g_u32(ctx,self+SHORTCUTLIST_PAGE_LIST))<<2);
    /* Four rows; the label text depends on the shortcut entry type 0-4. */
    for(u32 i=0;i<4;++i,++k){u32 e=guest_call(ctx,PSO3_GameData_GetEntry54,k);s32 t=(s32)g_u32(ctx,e);
        switch(t){
        case 0:guest_call(ctx,PSO3_TWindow_SetOwnedStrInEntry2,self,k,0x35,0,k);break;
        case 1:guest_call(ctx,PSO3_TWindow_SetOwnedStrInEntry2,self,k,0x12,guest_call(ctx,PSO3_Stub_Nop_FV,e+4),k);break;
        case 2:{u32 b=guest_call(ctx,PSO3_StrBuf_GetBase);guest_call(ctx,PSO3_WordSelect_BuildPhraseDispatch,e+4,b,g_u32(ctx,G_GAME_HUD_SEAT)&0xFFFF);
            guest_call(ctx,PSO3_TWindow_SetOwnedStrInEntry2,self,k,0x10,guest_call(ctx,PSO3_StrBuf_GetBase),k);break;}
        case 3:guest_call(ctx,PSO3_TWindow_SetOwnedStrInEntry2,self,k,0x11,guest_call(ctx,PSO3_Text_GetGroup2_Thunk,guest_call(ctx,PSO3_GameData_GetEntry58ViaThunk3,e+4)),k);break;
        case 4:guest_call(ctx,PSO3_TWindow_SetOwnedStrInEntry2,self,k,0x33,guest_call(ctx,PSO3_Text_GetGroup2ViaThunk,g_u32(ctx,e+4)),k);break;}}
    guest_call(ctx,PSO3_TWindowMenu_ClampCursorToValid,self);
}

/* TCDeckEdit_SubMenu_SelectChara fields (named in readability round 3). */
enum {
    SELCHARA_GLOW_SCALE = 0x98,   /* f32 glow scale */
    SELCHARA_FADE_ARG = 0xCC,   /* u32 argument for UiFade_Start (starts at 10) */
};

/** 802898B0 PSO3_TCDeckEdit_SubMenu_SelectChara_Ctor (90 instructions). Four labelled anchors, then builds the list at index-4. */
void port_TCDeckEdit_SubMenu_SelectChara_Ctor(CPUState* ctx){
    u32 self=ctx->gpr[3],kind=ctx->gpr[5];guest_call(ctx,PSO3_TObject_Ctor_80134A60,self,ctx->gpr[4],kind);
    g_w32(ctx,self+TOBJ_VTABLE,VTABLE_TCDeckEdit_SubMenu_SelectChara);g_w32(ctx,self+SELCHARA_KIND,kind);g_w32(ctx,self,g_u32(ctx,G_CLASSNAME_TCDECKEDIT_SUBMENU_SELECTCHARA));u32 f=g_u32(ctx,GUEST_R2-F32_SELCHARA_ZERO);
    /* Clear the layer and state fields. */
    static const u16 z[]={SELCHARA_STATE,0xD0,0xD8,0xD4,0x88,SELCHARA_LIST_INDEX,SELCHARA_FLAGS,SELCHARA_REPEAT,SELCHARA_SCROLL_DIR,SELCHARA_LAST_DIR};for(u32 i=0;i<10;++i)g_w32(ctx,self+z[i],0);
    g_w32(ctx,self+SELCHARA_SCROLL_POS,f);g_w32(ctx,self+SELCHARA_GLOW_SCALE,f);g_w32(ctx,self+SELCHARA_FADE_ARG,10);g_w32(ctx,self+SELCHARA_CHARA,0xFFFFFFFFu);g_w32(ctx,self+SELCHARA_PREV,0xFFFFFFFFu);
    guest_call(ctx,SDK_memset,self+0x28,0,0x60);f=g_u32(ctx,GUEST_R2-F32_SELCHARA_ONE);for(u32 o=SELCHARA_FADE_ALPHA;o<=0x134;o+=4)g_w32(ctx,self+o,f);
    for(u32 o=SELCHARA_LAYERS;o<=0xC8;o+=4)g_w32(ctx,self+o,0);for(u32 o=0x148;o<=0x150;o+=4)g_w32(ctx,self+o,0);
    /* Four labelled anchors (position copied from table 8047EF68, label text id from 8041DF38). */
    for(u32 k=0;k<4;++k){guest_call(ctx,PSO3_Vec3_Copy_ThunkN,self+SELCHARA_TEXT_BOXES+(k<<4),0x8047EF68u+(k<<4));g_w32(ctx,self+SELCHARA_TEXT_BOXES+(k<<4),guest_call(ctx,PSO3_Text27_GetOrDefault,g_u32(ctx,G_SELCHARA_NAME_TEXT_IDS+(k<<2))));}
    /* Build the character list and select the entry 4 rows back. */
    guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_BuildCharaList,self);g_w32(ctx,self+SELCHARA_LIST_INDEX,guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_WrapListIndex,self,0xFFFFFFFCu));g_w32(ctx,self+SELCHARA_CHARA,guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_GetSelectedChara,self));ctx->gpr[3]=self;
}

/* TWindowBase entry fields (named in readability round 3). */
enum {
    WENTRY_X = 0xC,   /* f32 entry x offset */
    WENTRY_TEXT_W = 0x14,   /* f32 entry text width */
};

/** 8015423C PSO3_TWindowComCard_FillRoomEntry (91 instructions). Name, type, count, mode, guild card and comment columns. */
void port_TWindowComCard_FillRoomEntry(CPUState* ctx){
    u32 room=ctx->gpr[4],c=g_u32(ctx,ctx->gpr[3]+4),e[6];for(u32 i=0;i<6;++i)e[i]=g_u32(ctx,c+(i<<2));
    /* Column texts: name, type (max 5), participants (max 12), mode (max 10). */
    guest_call(ctx,PSO3_WEntry_SetText,e[0],guest_call(ctx,PSO3_Object_GetAt8E,room),0x220);
    s32 v=(s8)guest_call(ctx,PSO3_Object_GetByte8d,room);if(v>5)v=5;guest_call(ctx,PSO3_WEntry_SetText_Thunk,e[3],g_u32(ctx,G_COMCARD_ROOM_TEXT_TABLE+((u32)v<<2)));
    v=(s8)guest_call(ctx,PSO3_LobbyRoom_GetParticipantCount,room);if(v>0xC)v=0xC;guest_call(ctx,PSO3_WEntry_SetText_Thunk,e[2],guest_call(ctx,PSO3_Global_GetIndexedPointer,(u32)v));
    v=(s8)guest_call(ctx,PSO3_LobbyRoom_GetMode,room);if(v>0xA)v=0xA;guest_call(ctx,PSO3_WEntry_SetText_Thunk,e[4],guest_call(ctx,PSO3_Table_GetPointer8,(u32)v));
    /* Guild card column: shown only for open rooms with a guild card. */
    u32 gc=guest_call(ctx,PSO3_LobbyRoom_IsOpen,room)?guest_call(ctx,PSO3_RoomSlot_GetGuildCard,room):0;
    if(!gc)guest_call(ctx,PSO3_WinFlags2_Set2,e[1]);
    else{guest_call(ctx,PSO3_StrBuf_Reset,gc);guest_call(ctx,PSO3_StrBuf_AppendInt,gc);guest_call(ctx,PSO3_WEntry_SetText,e[1],guest_call(ctx,PSO3_StrBuf_GetBase),0x20);guest_call(ctx,PSO3_TWindowText_MeasureWrapDefault,e[1]);
        write_f32(ctx,e[1]+WENTRY_X,(f32)(g_f32(ctx,GUEST_R2-0x6144)-g_f32(ctx,e[1]+WENTRY_TEXT_W)));guest_call(ctx,PSO3_WinFlags2_Clear2,e[1]);}
    guest_call(ctx,PSO3_WEntry_SetText,e[5],guest_call(ctx,PSO3_Object_GetAt20D,room),0x220);
}

/** 802845CC PSO3_TCDeckEdit_SubMenu_SelectCard_UpdateStates (92 instructions). State jump table 8047EE08 (12 states). */
void port_TCDeckEdit_SubMenu_SelectCard_UpdateStates(CPUState* ctx){
    u32 self=ctx->gpr[3],s=g_u32(ctx,self+SELCARD_STATE);
    /* Run the handler of the current state. */
    switch(s){
    case 0:guest_call(ctx,PSO3_TCDeckEdit_EnterSelectCard,self);break;
    case 1:if(!guest_call(ctx,PSO3_TCDeckEdit_UpdateGridCursor,self,0xFFFFFFFFu)){s32 m=(s32)g_u32(ctx,self+SELCARD_INPUT_MODE);
            guest_call(ctx,m==0?PSO3_TCDeckEdit_SubMenu_SelectCard_Input_Mode0:m==2?PSO3_TCDeckEdit_SubMenu_SelectCard_Input_Mode2:m==3?PSO3_TCDeckEdit_SubMenu_SelectCard_Input_Mode3:PSO3_TCDeckEdit_SubMenu_SelectCard_Input_Mode1Confirm,self);}
        guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectCard_BeginHoldIfStickHeld,self);break;
    case 2:guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectCard_State2_HoldAddRemove,self);break;
    case 3:guest_call(ctx,PSO3_TCDeckEdit_BuildSortKeysAndPush,self);break;
    case 4:guest_call(ctx,PSO3_TCDeckEdit_SubMenuWindow_HandleInput,self);break;
    case 5:guest_call(ctx,PSO3_TCDeckEdit_UpdateCardViewer,self);break;
    case 7:guest_call(ctx,PSO3_TCDeckEdit_OpenPopupFromGlobal42A0,self);break;
    case 8:guest_call(ctx,PSO3_TCDeckEdit_OpenPopupFromGlobal42A0Alt2,self);break;
    case 9:guest_call(ctx,PSO3_TCDeckEdit_PushModeWithFade,self);break;
    case 10:guest_call(ctx,PSO3_TCDeckEdit_RecordResultsAndPush,self);break;
    case 11:g_w32(ctx,self+SELCARD_FLAGS,g_u32(ctx,self+SELCARD_FLAGS)|1);break;}
    /* States 1-3 and 5 also advance the current entry and refresh the status text. */
    s32 n=(s32)g_u32(ctx,self+SELCARD_STATE);if((n>=1&&n<4)||n==5){guest_call(ctx,PSO3_TCDeckEdit_AdvanceCurrentEntry,self);guest_call(ctx,PSO3_TCDeckEdit_UpdateStatusText,self);}
    /* Flag 0x1000 mirrors field 256C > 3. */
    u32 f=g_u32(ctx,self+SELCARD_FLAGS);g_w32(ctx,self+SELCARD_FLAGS,(s32)g_u32(ctx,self+DECK_GRID_REPEAT_B)>3?f|0x1000u:f&~0x1000u);
}

/* TWindowSubComCard fields (named in readability round 3). */
enum {
    SUBCOM_MENU_ARG = 0x20,   /* u32 argument the main menu passed at creation (ctor arg 3) */
};

/** 8017827C PSO3_TWindowSubComCard_Dtor (93 instructions). Flushes ranking/trade state, closes sub windows. */
void port_TWindowSubComCard_Dtor(CPUState* ctx){
    u32 self=ctx->gpr[3],fl=ctx->gpr[4];if(!self){ctx->gpr[3]=0;return;}g_w32(ctx,self+TOBJ_VTABLE,VTABLE_TWindowSubComCard);
    /* Free ranking and trade state, then close the sub windows. */
    guest_call(ctx,PSO3_RankingBuffers_Free,self);guest_call(ctx,PSO3_Net_SndC6_BlockedSenders_Thunk2,self);guest_call(ctx,PSO3_SendTradeCounters_Thunk,self);
    if(g_u8(ctx,self+0x1C)==0x26)guest_call(ctx,PSO3_Window_ApplyPreset_ThunkJ,g_u32(ctx,self+SUBCOM_MENU_ARG));
    close39(ctx,self+0x7C,PSO3_Window_Close);close39(ctx,self+0x70,PSO3_UIObject_DeleteWrap);close39(ctx,self+0x84,PSO3_Window_Close);close39(ctx,self+0x80,PSO3_UIObject_MarkForDelete_80017B74);
    static const u8 w[]={0x68,0x64,0x78,0x74,0x6C,0x60};for(u32 i=0;i<6;++i)close39(ctx,self+w[i],PSO3_Window_Close);
    guest_call(ctx,PSO3_TObject_Dtor,self,0);if((s16)fl>0)guest_call(ctx,PSO3_Heap_Free,self);ctx->gpr[3]=self;
}

/** 8017D978 PSO3_TWindowSubSymbolChat_CreateColorMenu (93 instructions). Nine colour items (texts0xD9-0xE1). */
void port_TWindowSubSymbolChat_CreateColorMenu(CPUState* ctx){
    u32 t=guest_call(ctx,PSO3_Text_GetGroup2,0xCE),w=guest_call(ctx,PSO3_TWindowMenu_CreateWithScroll_Thunk,guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0x81),9,t);
    for(u32 i=0;i<9;++i)guest_call(ctx,PSO3_TWindow_AddItem,w,guest_call(ctx,PSO3_Text_GetGroup2,0xD9+i),0x26,i);
    guest_call(ctx,PSO3_TWindowBase_SetFlag10,w);set_fpr(ctx,1,g_f32(ctx,GUEST_R2-F32_COLORMENU_SCROLL_A));set_fpr(ctx,2,g_f32(ctx,GUEST_R2-F32_COLORMENU_SCROLL_B));guest_call(ctx,PSO3_TWindow_SetScrollBottom,w);
    guest_call(ctx,PSO3_TWindow_LayoutEntriesScroll,w);guest_call(ctx,PSO3_TWindow_SetFlag30Bit19,w);ctx->gpr[3]=w;
}

/* DrawParams fields (named in readability round 3). */
enum {
    DRAWP_Y = 0x14,   /* f32 window origin y */
};

/* TWindowBase fields (named in readability round 3). */
enum {
    WINDOW_PARTS = 0x24,   /* window parts block passed to WinParts_UpdateAll */
};

/** 801C2A54 PSO3_TScrollListWindow_Render (93 instructions). Refreshes visible row texts when dirty, then the window parts. */
void port_TScrollListWindow_Render(CPUState* ctx){
    u32 self=ctx->gpr[3],dp=guest_call(ctx,PSO3_TWindow_BuildDrawParams_Thunk,self);guest_call(ctx,PSO3_Ui_BuildCornerQuads,self,dp);guest_call(ctx,PSO3_TScrollListWindow_DrawRowStripes,self,dp);
    /* Dirty: refill every row (text from the id table, y = row * 20, normal colour). */
    if(g_u32(ctx,self+SCROLLLIST_DIRTY)){g_w32(ctx,self+SCROLLLIST_DIRTY,0);u32 col=g_u32(ctx,GUEST_R2-U32_SCROLLLIST_COLOR),off=(g_u32(ctx,self+SCROLLLIST_ITEM_INDEX)-g_u32(ctx,self+SCROLLLIST_CURSOR))<<1;
        for(s32 i=0;i<(s32)g_u32(ctx,self+SCROLLLIST_ROW_COUNT);++i,off+=2){u32 e=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,(u32)i);
            guest_call(ctx,PSO3_WEntry_SetText,e,guest_call(ctx,PSO3_TextTable_GetString,(u32)g_s16(ctx,g_u32(ctx,self+SCROLLLIST_ID_TABLE)+off)),0xC0);
            write_f32(ctx,e+WENTRY_Y,i2f39(ctx,((u32)i*0x14)^0x80000000u,G_I2F_MAGIC_SCROLL_LIST));guest_call(ctx,PSO3_TWindowText_MeasureWrapDefault,e);guest_call(ctx,PSO3_TWindow_ResetF20,e);g_w32(ctx,e+WENTRY_COLOR,col);}
        /* With input enabled the cursor row gets its own colour. */
        if(guest_call(ctx,PSO3_TScrollListWindow_IsInputEnabled,self)){col=g_u32(ctx,GUEST_R2-U32_SCROLLLIST_CURSOR_COLOR);
            for(s32 i=0;i<(s32)g_u32(ctx,self+SCROLLLIST_ROW_COUNT);++i){u32 e=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,(u32)i);if(i==(s32)g_u32(ctx,self+SCROLLLIST_CURSOR))g_w32(ctx,e+WENTRY_COLOR,col);}}}
    /* Shift the draw params down by 1.0 and draw the window parts. */
    write_f32(ctx,dp+DRAWP_Y,(f32)(g_f32(ctx,dp+DRAWP_Y)+g_f32(ctx,GUEST_R2-F32_SCROLLLIST_Y_ADJUST)));guest_call(ctx,PSO3_WinParts_UpdateAll,self,self+WINDOW_PARTS,dp);
}

/* TWindowFukidasi fields (named in readability round 3). */
enum {
    BALLOON_INIT_DONE = 0x75,   /* u8 per-bubble state byte (rebuild/init flag) */
    BALLOON_PARTS = 0x24,   /* window parts block / entry array embedded in the window */
    BALLOON_SLOT = 0x20,   /* s16 chat log slot / player slot */
    BALLOON_COUNTDOWN = 0x7A,   /* u16 display countdown / width-derived timer */
    BALLOON_TIMER = 0x60,   /* word display timer */
    BALLOON_STATE = 0x74,   /* u8 balloon state byte */
};

/** 8015B4B4 PSO3_TWindowFukidasi_RebuildText (95 instructions). Speech-bubble text; width from the text length. */
void port_TWindowFukidasi_RebuildText(CPUState* ctx){
    u32 self=ctx->gpr[3],text=ctx->gpr[4],fl=ctx->gpr[5];guest_call(ctx,PSO3_TWindowChatLog_SetFlags,self,fl);guest_call(ctx,PSO3_TWindowFukidasi_ClearFlag78_4,self);
    /* Rebuild the entry array when the rebuild flag is set. */
    if(g_u8(ctx,self+BALLOON_INIT_DONE)){g_w8(ctx,self+BALLOON_INIT_DONE,0);guest_call(ctx,PSO3_WEntryArray_Free,self+BALLOON_PARTS);guest_call(ctx,PSO3_WinEntries_BuildFromDesc,self+BALLOON_PARTS,G_BALLOON_PARTS_DESC,(u32)g_s16(ctx,self+BALLOON_SLOT));}
    /* Set the text; flag 4 measures with the default wrap, otherwise wraps at 200.0. */
    u32 e=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,0);guest_call(ctx,PSO3_WEntry_SetText,e,text,(fl&1)?0x20u:0u);
    if(fl&4){guest_call(ctx,PSO3_WEntry_SetFlag40,e);guest_call(ctx,PSO3_TWindowText_MeasureWrapDefault,e);}else{set_fpr(ctx,1,g_f32(ctx,GUEST_R2-F32_FUKIDASI_WRAP_W));guest_call(ctx,PSO3_TWindowText_MeasureWrap,e);}
    guest_call(ctx,fl&0x80?PSO3_WEntry_SetFlag200:PSO3_Object_Clear2BitsC,e);g_w32(ctx,e+WENTRY_COLOR,0xFF000000u);
    /* Width = 3.3 * length + 55.5; narrow screens drop field 0x60. */
    u32 n=guest_call(ctx,PSO3_strnlen,text,0x100);f64 len=i2f39(ctx,n,G_I2D_MAGIC_U_BALLOON);
    g_w16(ctx,self+BALLOON_COUNTDOWN,ctiwz39(fma39(ctx,g_f32(ctx,GUEST_R2-F32_FUKIDASI_PER_CHAR),len,g_f32(ctx,GUEST_R2-F32_FUKIDASI_BASE_W),0,0)));
    guest_call(ctx,PSO3_Video_GetAspectScale,(u32)g_s16(ctx,self+BALLOON_SLOT));if(!(ctx->fpr[1]<=(f64)g_f32(ctx,GUEST_R2-0x6028)))g_w32(ctx,self+BALLOON_TIMER,0);
    guest_call(ctx,PSO3_SE_Play_80130608,0x52305u,0,0,0);if(g_u8(ctx,self+BALLOON_STATE))g_w8(ctx,self+BALLOON_STATE,5);
}

/* Shift-JIS codes handled by the card font. */
#define SJIS_LONG_VOWEL      0x815B  /* fullwidth long vowel mark */
#define SJIS_MIDDLE_DOT      0x8145  /* fullwidth middle dot */
#define SJIS_SLASH           0x815E  /* fullwidth slash */
#define SJIS_MINUS           0x817C  /* fullwidth minus */
#define SJIS_PLUS            0x817B  /* fullwidth plus */
#define SJIS_QUESTION        0x8148  /* fullwidth question mark, shown as ASCII '?' (0x3F) */
#define SJIS_HIRAGANA_FIRST  0x829E  /* hiragana a (range up to 0x82FD) */
#define SJIS_KATAKANA_FIRST  0x8340  /* katakana a (range up to 0x839D) */
#define SJIS_DIGITS_FIRST    0x824F  /* fullwidth digits and upper-case letters */
#define SJIS_LOWER_FIRST     0x8281  /* fullwidth lower-case letters */
/* CardFont fields (named in readability round 3). */
enum {
    GLYPHTAB_ASCII = 0x40C,   /* glyph id table for codes 0x20-0xDF (index code-0x20) */
    GLYPHTAB_HIRAGANA = 0x70C,   /* glyph id table for hiragana starting at SJIS 0x829E */
    GLYPHTAB_KATAKANA = 0x894,   /* glyph id table for katakana starting at SJIS 0x8340 */
};

/** 80224898 PSO3_CardFont_CharToGlyph (95 instructions). ASCII/kana/Shift-JIS ranges index the glyph table at80477258. */
void port_CardFont_CharToGlyph(CPUState* ctx){
    u32 c=ctx->gpr[3],b=G_GAME_SJIS_GLYPH_TABLES,r=0xFFFFFFFFu;
    /* Punctuation with fixed glyph ids. */
    if(c==SJIS_LONG_VOWEL){ctx->gpr[3]=0x14A;return;}if(c==SJIS_MIDDLE_DOT){ctx->gpr[3]=0x151;return;}
    /* Single-byte codes 0x20-0xDF index the first table directly. */
    if(c>=0x20&&c<=0xDF){ctx->gpr[3]=g_u32(ctx,b+GLYPHTAB_ASCII+(c<<2)-0x80);return;}
    /* Fullwidth symbols map to fixed glyphs. */
    if(c==SJIS_SLASH){ctx->gpr[3]=0x25;return;}if(c==SJIS_MINUS){ctx->gpr[3]=0x23;return;}if(c==SJIS_PLUS){ctx->gpr[3]=0x24;return;}
    if(c==SJIS_QUESTION)c=0x3F;
    /* Range tests pick the table; anything else gives -1 (no glyph). */
    if(c>=SJIS_HIRAGANA_FIRST&&c<0x82FE)r=g_u32(ctx,b+GLYPHTAB_HIRAGANA-0x20000+(c<<2)-0xA78);
    else if(c>=SJIS_KATAKANA_FIRST&&c<0x839E)r=g_u32(ctx,b+GLYPHTAB_KATAKANA-0x20000+(c<<2)-0xD00);
    else if(c>=0x20&&c<=0xDF)r=g_u32(ctx,b+GLYPHTAB_ASCII+(c<<2)-0x80);
    else if(c>=SJIS_DIGITS_FIRST&&c<0x8280)r=g_u32(ctx,b+GLYPHTAB_ASCII-0x20000+(c<<2)-0x8FC);
    else if(c>=SJIS_LOWER_FIRST&&c<0x82A0)r=g_u32(ctx,b+GLYPHTAB_ASCII-0x20000+(c<<2)-0x900);
    ctx->gpr[3]=r;
}

/** 802883F0 PSO3_TCDeckEdit_SubMenu_SelectChara_Render (95 instructions). States1-2 / 3-4 bind the four portrait layers. */
void port_TCDeckEdit_SubMenu_SelectChara_Render(CPUState* ctx){
    u32 self=ctx->gpr[3];if((s32)g_u32(ctx,self+SELCHARA_REPEAT)>0||g_u32(ctx,self+SELCHARA_SCROLL_DIR))return;s32 s=(s32)g_u32(ctx,self+SELCHARA_STATE);u32 tab;
    if(s>=1&&s<3)tab=G_SELCHARA_RENDER_ELEM_IDS_LEFT;else if(s>=3&&s<5)tab=G_SELCHARA_RENDER_ELEM_IDS_RIGHT;else return;
    /* Bind each of the four portrait tiles to its character, or clear it when none is selected. */
    for(u32 k=0;k<4;++k){u32 ch=g_u32(ctx,self+SELCHARA_CHARA),id=g_u32(ctx,tab+(k<<2));
        if(ch!=0xFFFFFFFFu){u32 l=g_u32(ctx,self+SELCHARA_PORTRAIT_LAYER);if(l)l+=0x1C;guest_call(ctx,PSO3_LayoutElem_SetPackedDrawCallback,l,id,3,sc_list_tile(ctx,ch,k)+1,0);}
        else guest_call(ctx,PSO3_LayoutElem_Clear_8024EEE4,g_u32(ctx,self+SELCHARA_PORTRAIT_LAYER)+AE_ELEM,id);}
}

/* TWindowDD word-list window / word-list object fields. */
enum {
    DDWORD_TARGET      = 0x1C,   /* s16: target id (0x7F-based) selecting the word record */
    DDWORDS_COUNT_ALL  = 0x04,   /* u32: total word count (target + common) */
    DDWORDS_TARGET_COUNT = 0x0C  /* u32: number of target-specific words */
};
/** 801C7D6C PSO3_TWindowDD_BuildWordListForTarget (96 instructions). Target words, then the common list (32 max). */
void port_TWindowDD_BuildWordListForTarget(CPUState* ctx){
    /* idx: target slot; rec: its word record (kind 0x11 or 0x12 by global flag); tw: target word table. */
    u32 self=ctx->gpr[3];s32 idx=g_s16(ctx,self+DDWORD_TARGET)-0x7F;
    u32 rec=guest_call(ctx,PSO3_Table_GetRecord8,g_u32(ctx,G_TEXTTBL_MODE)==0?0x11u:0x12u),tw=0;
    if(rec&&idx>=0&&idx<(s32)g_u32(ctx,rec+4))tw=guest_call(ctx,PSO3_TextTable_GetEntryById,(u32)g_s16(ctx,g_u32(ctx,rec)+((u32)idx<<1)));
    /* cw: common word table (id 0xE); o: destination list; a / b: its id arrays. */
    u32 cw=guest_call(ctx,PSO3_TextTable_GetEntryById,0xE),o=g_u32(ctx,G_TEXTTBL_ENTRIES),a=g_u32(ctx,o),b=g_u32(ctx,o+8);s32 n=0;
    /* Copy the target words first (max 32), into both arrays. */
    if(tw)for(s32 j=0;j<(s32)g_u32(ctx,tw+4)&&n<0x20;++j,++n){u32 v=(u32)g_s16(ctx,g_u32(ctx,tw)+((u32)j<<1));g_w16(ctx,b+((u32)n<<1),v);g_w16(ctx,a+((u32)n<<1),v);}
    g_w32(ctx,g_u32(ctx,G_TEXTTBL_ENTRIES)+DDWORDS_TARGET_COUNT,(u32)n);
    /* Then append the common words while room remains. */
    for(s32 j=0;j<(s32)g_u32(ctx,cw+4)&&n<0x20;++j,++n)g_w16(ctx,a+((u32)n<<1),(u32)g_s16(ctx,g_u32(ctx,cw)+((u32)j<<1)));
    g_w32(ctx,g_u32(ctx,G_TEXTTBL_ENTRIES)+DDWORDS_COUNT_ALL,(u32)n);
}

/** 80282A34 PSO3_TCDeckEdit_SubMenu_SelectCard_Input_Mode3 (96 instructions). Pad buttons2/4/0x400 push modes9/5/4. */
void port_TCDeckEdit_SubMenu_SelectCard_Input_Mode3(CPUState* ctx){
    u32 self=ctx->gpr[3],pad=G_BATTLE_SEAT_TABLE+guest_call(ctx,PSO3_TCDeckEdit_GetC20UnlessPlayerBusy,self)*0x50+0x20;
    /* Only act in mode 1 once the 255C flag is clear. */
    if(!guest_call(ctx,PSO3_TCDeckEdit_Is255C,self,0)||!guest_call(ctx,PSO3_TCDeckEdit_IsMode,self,1))return;
    if(!guest_call(ctx,PSO3_ShortCut_IsActive_Thunk)&&guest_call(ctx,PSO3_Pad_IsPressed,pad,2)&&guest_call(ctx,PSO3_TCDeckEdit_IsMode,self,1)){
        guest_call(ctx,PSO3_TCDeckEdit_PushMode,self,9);guest_call(ctx,PSO3_SE_Play_80130608,0x51424u,0,0,0);return;}
    /* Button 4: close the viewer and push mode 5. */
    if(!guest_call(ctx,PSO3_ShortCut_IsActive_Thunk)&&guest_call(ctx,PSO3_Pad_IsPressed,pad,4)){u32 v=g_u32(ctx,self+SELCARD_CARD_VIEWER);if(v)guest_call(ctx,PSO3_TAeViewCardImage_UpdateAndClear,v);
        guest_call(ctx,PSO3_TCDeckEdit_Set255C,self,9);guest_call(ctx,PSO3_TCDeckEdit_PushMode,self,5);guest_call(ctx,PSO3_SE_Play_80130608,0x51424u,0,0,0);return;}
    if(g_u32(ctx,self+SELCARD_INPUT_MODE)==3&&!guest_call(ctx,PSO3_ShortCut_IsActive_Thunk)&&guest_call(ctx,PSO3_Pad_IsPressed,pad,0x400))guest_call(ctx,PSO3_TCDeckEdit_PushMode,self,4);
}

/** 80167464 PSO3_TWindowKeyBoardSoft_GetPageRange (99 instructions). First/last keyboard page for the input mode. */
void port_TWindowKeyBoardSoft_GetPageRange(CPUState* ctx){
    u32 self=ctx->gpr[3],lo=ctx->gpr[4],hi=ctx->gpr[5];s32 m=(s32)g_u32(ctx,G_GAME_FONT_SINGLE_BYTE_OK);u32 a,b;if(m<0||m>=5)return;
    /* fixed = uppercase-only, filtered or digits-only: no page switching. */
    int fixed=guest_call(ctx,PSO3_TWindowKeyBoardSoft_IsUppercaseOnly,self)||guest_call(ctx,PSO3_TWindowKeyBoardSoft_IsCharsetFiltered,self)||guest_call(ctx,PSO3_TWindowKeyBoardSoft_IsDigitsOnly,self);
    if(m==0){if(fixed)a=b=4;else{a=guest_call(ctx,PSO3_TWindowKeyBoardSoft_IsShiftOn,self)?4:0;b=5;}}
    else if(m==1){a=0;b=fixed?0:1;}
    else{a=0;b=fixed?0:guest_call(ctx,PSO3_TWindowKeyBoardSoft_IsShiftOn,self)?1:2;}
    g_w32(ctx,lo,a);g_w32(ctx,hi,b);
}

/* TWindowEffectLight fields (named in readability round 3). */
enum {
    EFFECTLIGHT_POS = 0x1C,   /* vec2 position (x) of the effect light */
    EFFECTLIGHT_POS_Y = 0x20,   /* f32 y of the position vec2 (EFFECTLIGHT_POS + 4) */
};

/** 80198CAC PSO3_TWindowEffectLight_DrawStreak (99 instructions). Two (or three past the midpoint) streak quads. */
void port_TWindowEffectLight_DrawStreak(CPUState* ctx){
    u32 self=ctx->gpr[3],sp=port_frame_enter(ctx,0x60);f64 x=ctx->fpr[1];u32 col=guest_call(ctx,PSO3_TWindowEffectLight_GetAlpha,self)|0x00FFFFFFu;guest_call(ctx,PSO3_TWindowEffectLight_GetScale,self);f64 s=ctx->fpr[1];
    guest_call(ctx,PSO3_Nj_SetSpriteTexAndColor_8038D904,2,col);
    f64 c0=g_f32(ctx,GUEST_R2-F32_STREAK_TIME_LIMIT),c1=g_f32(ctx,GUEST_R2-F32_STREAK_HALF),c2=g_f32(ctx,GUEST_R2-F32_STREAK_HEIGHT_SCALE),c3=g_f32(ctx,GUEST_R2-F32_STREAK_U_A),c4=g_f32(ctx,GUEST_R2-F32_STREAK_U_B),c5=g_f32(ctx,GUEST_R2-F32_STREAK_V_B),c6=g_f32(ctx,GUEST_R2-F32_STREAK_U_C);
    f64 h=(f32)(c2*s),off=(f32)(c1*(f32)(x-c0));
    /* Quad 1 on the left of the centre, quad 2 on the right, quad 3 (past the time limit) across the middle. */
    f64 q[3][8];f64 cx=g_f32(ctx,self+EFFECTLIGHT_POS),cy;
    {f64 m=(f32)(cx-off);cy=g_f32(ctx,self+EFFECTLIGHT_POS_Y);f64 v[8]={(f32)(m-h),(f32)(cy-h),m,(f32)(cy+h),c3,c1,c4,c5};for(int i=0;i<8;++i)q[0][i]=v[i];}
    for(int i=0;i<8;++i)write_f32(ctx,sp+STK_QUAD+4*i,q[0][i]);set_fpr(ctx,1,c1);guest_call(ctx,PSO3_Nj_DrawSpriteQuad_8038D670,sp+STK_QUAD);
    {f64 p=(f32)(g_f32(ctx,self+EFFECTLIGHT_POS)+off);cy=g_f32(ctx,self+EFFECTLIGHT_POS_Y);f64 v[8]={p,(f32)(cy-h),(f32)(p+h),(f32)(cy+h),c4,c1,c6,c5};for(int i=0;i<8;++i)q[1][i]=v[i];}
    for(int i=0;i<8;++i)write_f32(ctx,sp+STK_QUAD+4*i,q[1][i]);set_fpr(ctx,1,c1);guest_call(ctx,PSO3_Nj_DrawSpriteQuad_8038D670,sp+STK_QUAD);
    if(!(x<=c0)){cx=g_f32(ctx,self+EFFECTLIGHT_POS);cy=g_f32(ctx,self+EFFECTLIGHT_POS_Y);f64 v[8]={(f32)(cx-off),(f32)(cy-h),(f32)(cx+off),(f32)(cy+h),c4,c1,c4,c5};
        for(int i=0;i<8;++i)write_f32(ctx,sp+STK_QUAD+4*i,v[i]);set_fpr(ctx,1,c1);guest_call(ctx,PSO3_Nj_DrawSpriteQuad_8038D670,sp+STK_QUAD);}
    port_frame_leave(ctx,0x60);
}

/* TCDeckEdit_SubMenu_SelectCard fields (named in readability round 3). */
enum {
    CDE_FIRST_SLOT = 0xCF8,   /* s32 first slot of the card bar (starts at 8) */
    CDE_ANIM_PROGRESS = 0xD04,   /* f32 bar animation progress */
    DECK_TOGGLE_FLAG = 0xC18,   /* u32 toggle flag (starts at 1) */
    DECK_LAST_DIR = 0x2564,   /* s32 last grid direction, -1 = none */
    SELCARD_SORT_STATE = 0xCC4,   /* sort settings record handed to the sort window */
    DECKEDIT_FADE_MODE_ARG = 0xCF4,   /* u32 argument for UiFade_Start (starts at 10) */
    DECKEDIT_TIMELIMIT_TEXT = 0xD18,   /* char[0x14] time limit text buffer */
    DECKEDIT_TIMELIMIT_COLOUR = 0xD0C,   /* u32 colour of the time limit text box */
    DECKEDIT_TIMELIMIT_FLAG = 0xD10,   /* u32 flag of the time limit text box */
    DECKEDIT_TIMELIMIT_TEXT_B = 0xD08,   /* text box record pointing at the buffer +0xD18 */
    CDE_MODE_TEXT0 = 0x24E0,   /* text box records, 0x10 apart */
    DECKEDIT_CARD_OBJS = 0x1904,   /* u32[0x2F1] per-card display objects */
    SELCARD_CARD_LIST = 0xC38,   /* u32[25] card ids copied from the caller list */
};

/** 80284B10 PSO3_TCDeckEdit_SubMenu_SelectCard_ResetFields (99 instructions). Clears the card-select state and buffers. */
void port_TCDeckEdit_SubMenu_SelectCard_ResetFields(CPUState* ctx){
    u32 self=ctx->gpr[3];
    static const u16 z[]={0xD34,0xD38,0x4C,0x2550,0x255C,0x2560,0xCFC,0x28,0x2C,0x30,0x24D0,0x24D4,0x24DC,0x1C,0xD30,0x24D8,0x34,0x38,0x24,0xC1C,0x2568,0x256C,0xC9C};
    /* Zero the scalar fields. */
    for(u32 i=0;i<sizeof z/sizeof*z;++i)g_w32(ctx,self+z[i],0);
    g_w32(ctx,self+CDE_FIRST_SLOT,8);g_w32(ctx,self+CDE_ANIM_PROGRESS,g_u32(ctx,GUEST_R2-F32_SELCARD_ZERO));g_w32(ctx,self+DECK_TOGGLE_FLAG,1);g_w32(ctx,self+DECK_LAST_DIR,0xFFFFFFFFu);
    guest_call(ctx,PSO3_Struct10_CopyWords,self+SELCARD_SORT_STATE,G_SELCARD_SORT_STATE_INIT);g_w32(ctx,self+DECKEDIT_FADE_MODE_ARG,10);g_w32(ctx,self+0xCA0,0);
    guest_call(ctx,SDK_memset,self+0xCA4,0,0x20);guest_call(ctx,SDK_memset,self+DECKEDIT_TIMELIMIT_TEXT,0,0x14);
    g_w32(ctx,self+DECKEDIT_TIMELIMIT_COLOUR,0xFF333333u);g_w32(ctx,self+DECKEDIT_TIMELIMIT_FLAG,1);g_w32(ctx,self+DECKEDIT_TIMELIMIT_TEXT_B,self+DECKEDIT_TIMELIMIT_TEXT);
    /* Seven 16-byte records with colour 0xFF333333. */
    for(u32 i=0;i<7;++i){u32 p=self+CDE_MODE_TEXT0+(i<<4);g_w32(ctx,p,0);g_w32(ctx,p+4,0xFF333333u);g_w32(ctx,p+8,1);}
    for(u32 i=0;i<0x2F1;++i)g_w32(ctx,self+DECKEDIT_CARD_OBJS+(i<<2),0);
    /* Clear the card lists and buffers. */
    guest_call(ctx,SDK_memset,self+SUBDECK_HISTOGRAM,0,SUBDECK_USED_COPY_SIZE);guest_call(ctx,SDK_memset,self+SUBDECK_USED_COPY,0,SUBDECK_USED_COPY_SIZE);guest_call(ctx,SDK_memset,self+SELCARD_SUBMENU_ARGS,0,0x10);guest_call(ctx,SDK_memset,self+SELCARD_CARD_LIST,0,0x64);
}

/** 80169C80 PSO3_TWindowMainMenu_ResolveEntry (100 instructions). Jump table 8045B920 (ids5-36): availability and remapped ids. */
void port_TWindowMainMenu_ResolveEntry(CPUState* ctx){
    u32 self=ctx->gpr[3],idp=ctx->gpr[4],en=ctx->gpr[5],gr=ctx->gpr[6];g_w32(ctx,en,1);g_w32(ctx,gr,1);guest_call(ctx,PSO3_Scene_GetCurrentSub_8011BAB0,self);
    s32 id=g_s16(ctx,idp);
    /* Per-id rules (scene 15 = lobby): remap the id, disable it (en = 0) or hide its group (gr = 0). */
    switch(id){
    case 5:if(guest_call(ctx,PSO3_Scene_GetCurrent_8000E9C8)==0xF)g_w16(ctx,idp,7);else if(g_u32(ctx,G_STORY_MODE_WORD_EZ)==1)g_w32(ctx,en,0);break;
    case 9:if(guest_call(ctx,PSO3_Scene_GetCurrent_8000E9C8)!=0xF)break;
        if(g_u32(ctx,G_STORY_MODE_WORD_EZ)==4)g_w16(ctx,idp,0xC);else g_w16(ctx,idp,guest_call(ctx,PSO3_Scene_IsInBattleStage_8022CDD4)?0xB:0xA);break;
    case 0x17:if(guest_call(ctx,PSO3_Scene_GetCurrent_8000E9C8)!=0xF&&(s32)guest_call(ctx,PSO3_Global_Get5144)<=0)g_w32(ctx,en,0);break;
    case 0x19:if(guest_call(ctx,PSO3_TWindowMainMenu_IsLogWindowBlocked,(u32)id))g_w32(ctx,en,0);break;
    case 0x1E:g_w32(ctx,gr,0);break;
    case 0x22:if(!guest_call(ctx,PSO3_Scene_IsInBattleStage_8022CDD4))g_w16(ctx,idp,0x23);
        if(!guest_call(ctx,PSO3_BattleField_GetStatePtr)){g_w32(ctx,en,0);g_w16(ctx,idp,(u32)(g_s16(ctx,idp)-1));}break;
    case 0x24:if(guest_call(ctx,PSO3_Scene_GetCurrentSub_8011BAB0)==0xF)g_w32(ctx,en,0);break;}
    /* Disabled entries use the next id. */
    if(!g_u32(ctx,en))g_w16(ctx,idp,(u32)(g_s16(ctx,idp)+1));ctx->gpr[3]=1;
}

static void text39(CPUState* ctx,u32 e,u32 s1,u32 s2){guest_call(ctx,PSO3_StrBuf_Reset);if(s1)guest_call(ctx,PSO3_StrBuf_Append,s1);guest_call(ctx,PSO3_StrBuf_Append,s2);if(!s1)guest_call(ctx,PSO3_StrBuf_Append,guest_call(ctx,PSO3_Text_GetGroup2,0x79));
    guest_call(ctx,PSO3_WEntry_SetText,e,guest_call(ctx,PSO3_StrBuf_GetBase),0x60);}

/* TWindowUserSort fields (named in readability round 3). */
enum {
    USERSORT_ROW3_TEXT = 0xC,   /* entry record: text row 3 (Object_GetAt19 column) */
    USERSORT_ROW5_TEXT = 0x14,   /* entry record: text row 5 (Object_GetAt2a column) */
    USERSORT_ROW7_TEXT = 0x1C,   /* entry record: optional comment text row 7 (GetAt3b) */
    USERSORT_ROW6_LABEL = 0x18,   /* entry record: row 6, shown/hidden together with row 7 */
    USERSORT_ROW8_ALIAS = 0x20,   /* entry record: alias text row 8, only when differs from name */
};

/** 801830C0 PSO3_TWindowUserSort_FillEntryTexts (101 instructions). Prefixed name/columns; optional comment and alias rows. */
void port_TWindowUserSort_FillEntryTexts(CPUState* ctx){
    u32 obj=ctx->gpr[4],c=g_u32(ctx,ctx->gpr[3]+4),pre=GUEST_R2-0x57D8;
    u32 e1=g_u32(ctx,c+4),e3=g_u32(ctx,c+USERSORT_ROW3_TEXT),e5=g_u32(ctx,c+USERSORT_ROW5_TEXT),e7=g_u32(ctx,c+USERSORT_ROW7_TEXT),e6=g_u32(ctx,c+USERSORT_ROW6_LABEL),e8=g_u32(ctx,c+USERSORT_ROW8_ALIAS);
    /* Name and columns with the prefix; rows 6-7 only if an alias exists, row 8 only if it differs. */
    text39(ctx,e1,pre,guest_call(ctx,PSO3_Object_GetAt9c,obj));text39(ctx,e3,pre,guest_call(ctx,PSO3_Object_GetAt19,obj));text39(ctx,e5,pre,guest_call(ctx,PSO3_Object_GetAt2a,obj));
    if(g_s8(ctx,guest_call(ctx,PSO3_Object_GetAt3b,obj))){text39(ctx,e7,pre,guest_call(ctx,PSO3_Object_GetAt3b,obj));guest_call(ctx,PSO3_WinFlags2_Clear2,e6);guest_call(ctx,PSO3_WinFlags2_Clear2,e7);}
    else{guest_call(ctx,PSO3_WinFlags2_Set2,e6);guest_call(ctx,PSO3_WinFlags2_Set2,e7);}
    u32 a=guest_call(ctx,PSO3_Object_GetAt9c,obj);
    if(guest_call(ctx,SDK_strcmp,guest_call(ctx,PSO3_Object_GetAt8D,obj),a)){text39(ctx,e8,0,guest_call(ctx,PSO3_Object_GetAt8D,obj));guest_call(ctx,PSO3_WinFlags2_Clear2,e8);}
    else guest_call(ctx,PSO3_WinFlags2_Set2,e8);
}

/** 80172F18 PSO3_TWindowBase_ReinsertByPriority (102 instructions). Moves a window into its sibling list by priority (float1c). */
void port_TWindowBase_ReinsertByPriority(CPUState* ctx){
    u32 self=ctx->gpr[3];g_w32(ctx,self+WINDOW_DEPTH,g_u32(ctx,GUEST_R2-F32_WINDOW_DEPTH_INIT));if(!guest_call(ctx,PSO3_Global_Test4fb4))return;
    /* Unlink the window from its owner list. */
    u32 prev=g_u32(ctx,self+WINDOW_PREV);if(prev==self)return;u32 own=g_u32(ctx,self+WINDOW_OWNER);
    if(g_u32(ctx,own+WINDOW_FIRST_CHILD)==self){g_w32(ctx,own+WINDOW_FIRST_CHILD,g_u32(ctx,self+WINDOW_NEXT));g_w32(ctx,g_u32(ctx,self+WINDOW_PREV)+WINDOW_NEXT,0);u32 n=g_u32(ctx,self+WINDOW_NEXT);if(n)g_w32(ctx,n+WINDOW_PREV,g_u32(ctx,self+WINDOW_PREV));}
    else{g_w32(ctx,prev+WINDOW_NEXT,g_u32(ctx,self+WINDOW_NEXT));u32 n=g_u32(ctx,self+WINDOW_NEXT);g_w32(ctx,n?n+WINDOW_PREV:g_u32(ctx,own+WINDOW_FIRST_CHILD)+WINDOW_PREV,g_u32(ctx,self+WINDOW_PREV));}
    /* Find the insert point: the first window whose priority (float 1c) is lower; each window passed gets its depth shifted. */
    guest_call(ctx,PSO3_Object_GetFloat1c,self);f64 p=ctx->fpr[1],k=g_f32(ctx,GUEST_R2-F32_WINDOW_DEPTH_STEP);write_f32(ctx,G_GLOBAL_WINDOW_DEPTH,(f32)(g_f32(ctx,G_GLOBAL_WINDOW_DEPTH)+k));
    u32 cur=g_u32(ctx,own+WINDOW_FIRST_CHILD),last=ctx->gpr[28];
    while(cur){last=cur;guest_call(ctx,PSO3_Object_GetFloat1c,cur);if(p>=ctx->fpr[1])break;write_f32(ctx,cur+WINDOW_DEPTH,(f32)(g_f32(ctx,cur+WINDOW_DEPTH)+k));cur=g_u32(ctx,cur+WINDOW_NEXT);}
    /* Priority lowest of all: append at the tail. */
    if(!cur){g_w32(ctx,g_u32(ctx,own+WINDOW_FIRST_CHILD)+WINDOW_PREV,self);g_w32(ctx,last+WINDOW_NEXT,self);g_w32(ctx,self+WINDOW_NEXT,0);g_w32(ctx,self+WINDOW_PREV,last);return;}
    if(cur==g_u32(ctx,own+WINDOW_FIRST_CHILD))g_w32(ctx,own+WINDOW_FIRST_CHILD,self);
    g_w32(ctx,self+WINDOW_PREV,g_u32(ctx,cur+WINDOW_PREV));g_w32(ctx,self+WINDOW_NEXT,cur);u32 t=g_u32(ctx,cur+WINDOW_PREV);if(g_u32(ctx,t+WINDOW_NEXT))g_w32(ctx,t+WINDOW_NEXT,self);g_w32(ctx,cur+WINDOW_PREV,self);
    for(;cur;cur=g_u32(ctx,cur+WINDOW_NEXT))write_f32(ctx,self+WINDOW_DEPTH,(f32)(g_f32(ctx,self+WINDOW_DEPTH)+k));
}

/** 80179698 PSO3_TWindowSubLog_Update (102 instructions). Chat input handling and log scrolling on pad1. */
void port_TWindowSubLog_Update(CPUState* ctx){
    u32 self=ctx->gpr[3],pad=G_PAD_STATE,stick=G_PAD_RECORD_COPY;
    /* Chat input: send the typed message, or create the input widget. */
    if(guest_call(ctx,PSO3_Object_Get1eBit3,g_u32(ctx,self+SUBLOG_INPUT))&&guest_call(ctx,PSO3_Scene_SendChatMessage_Thunk2,self+SUBLOG_CHAT_TEXT))guest_call(ctx,PSO3_TWindowChat_ResetAndCreateInput,g_u32(ctx,self+SUBLOG_INPUT));
    if(guest_call(ctx,PSO3_Object_Get1eBit4,g_u32(ctx,self+SUBLOG_INPUT)))guest_call(ctx,PSO3_TWindowChat_CreateInputWidget_Thunk,g_u32(ctx,self+SUBLOG_INPUT));
    /* While typing the log view sits at y 200.0 and does not scroll. */
    if(guest_call(ctx,PSO3_WEntry_IsActive,g_u32(ctx,self+SUBLOG_INPUT))){set_fpr(ctx,1,g_f32(ctx,GUEST_R2-F32_SUBLOG_INPUT_Y));guest_call(ctx,PSO3_Object_SetFloat40AndState,g_u32(ctx,self+SUBLOG_LOG_VIEW));return;}
    set_fpr(ctx,1,g_f32(ctx,GUEST_R2-F32_SUBLOG_IDLE_Y));guest_call(ctx,PSO3_Object_SetFloat40AndState,g_u32(ctx,self+SUBLOG_LOG_VIEW));
    /* Hold up / down (pad or stick) to scroll the log by -6.0 / +6.0. */
    if(guest_call(ctx,PSO3_Pad_IsHeld,pad,0x04000010u)||guest_call(ctx,PSO3_Pad_IsHeldWithStick,stick,0x10)){set_fpr(ctx,1,g_f32(ctx,GUEST_R2-F32_SUBLOG_SCROLL_UP));guest_call(ctx,PSO3_Object_AddFloat98B,g_u32(ctx,self+SUBLOG_LOG_VIEW));}
    if(guest_call(ctx,PSO3_Pad_IsHeld,pad,0x08000020u)||guest_call(ctx,PSO3_Pad_IsHeldWithStick,stick,0x20)){set_fpr(ctx,1,g_f32(ctx,GUEST_R2-F32_SUBLOG_SCROLL_DOWN));guest_call(ctx,PSO3_Object_AddFloat98C,g_u32(ctx,self+SUBLOG_LOG_VIEW));}
    /* Once the view has settled, button 2 closes the log window (vtable+0x24). */
    u32 o=g_u32(ctx,self+SUBLOG_LOG_VIEW);if(!(g_f32(ctx,o+0x40)==g_f32(ctx,o+0x50)))return;
    if(!guest_call(ctx,PSO3_Pad_IsPressed,pad,2)&&!guest_call(ctx,PSO3_Pad_IsPressedWithStick,stick,2))return;
    guest_call(ctx,PSO3_SE_Play_80130608,0x51426u,0,0,0);u32 w=g_u32(ctx,self+SUBLOG_PARENT);guest_call(ctx,g_u32(ctx,g_u32(ctx,w+TOBJ_VTABLE)+0x24),w);guest_call(ctx,PSO3_TWindowSubLog_ClearFlag4,g_u32(ctx,self+SUBLOG_PARENT));
}

/* CardCountList fields (named in readability round 3). */
enum {
    SORTREC_COUNT = 0x50,   /* u32 owned count in the 0x54-byte sort record */
};

/* CardRecord fields (named in readability round 3). */
enum {
    CARDREC_NAME_ALT = 0xA0,   /* card record: name text used when the single-byte font flag is set */
};

/** 802A042C PSO3_CardCountList_SortByName (102 instructions). Sorts owned (id,count) pairs by card name; unused tail -1/0. */
void port_CardCountList_SortByName(CPUState* ctx){
    u32 list=ctx->gpr[3],sp=port_frame_enter(ctx,0x60);for(u32 i=0;i<4;++i)g_w32(ctx,sp+8+(i<<2),g_u32(ctx,G_SELCARD_SORT_STATE_INIT+(i<<2)));
    guest_call(ctx,PSO3_Vt80486568_Ctor,sp+0x18);if(!list){port_frame_leave(ctx,0x60);return;}
    /* Copy valid (id, count) pairs into a temporary buffer of 0x54-byte records, name at +8. */
    guest_call(ctx,PSO3_Object_SetTwoCounters,sp+8,1,1);s32 n=(s32)g_u32(ctx,list+4);u32 sz=(u32)n*0x54,buf=guest_call(ctx,PSO3_OperatorNew_800A5494,sz);guest_call(ctx,SDK_memset,buf,0,sz);
    u32 src=g_u32(ctx,list),dst=buf;s32 cnt=0;
    for(s32 i=0;i<n;++i,src+=8){s32 id=(s16)g_u32(ctx,src);u32 q=g_u32(ctx,src+4),r=guest_call(ctx,PSO3_CardTable_GetRecordById_8023D5C8,(u32)id);if(!r||(s32)q<=0)continue;
        g_w32(ctx,dst,(u32)id);g_w32(ctx,dst+SORTREC_COUNT,q);guest_call(ctx,SDK_strncpy,dst+8,g_u32(ctx,G_GAME_FONT_SINGLE_BYTE_OK)?r+CARDREC_NAME_ALT:r+4,0x3F);++cnt;dst+=0x54;}
    /* Sort and copy back; the rest is filled with -1 / 0. */
    guest_call(ctx,PSO3_Object_InitWithPair,sp+0x18,sp+8,(u32)cnt,buf);guest_call(ctx,PSO3_VSortList_QuickSort_Thunk,sp+0x18);
    u32 p=buf,d=g_u32(ctx,list);s32 j=0;for(;j<cnt;++j,p+=0x54,d+=8){g_w32(ctx,d,g_u32(ctx,p));g_w32(ctx,d+4,g_u32(ctx,p+SORTREC_COUNT));}
    for(;j<n;++j,d+=8){g_w32(ctx,d,0xFFFFFFFFu);g_w32(ctx,d+4,0);}
    if(buf)guest_call(ctx,PSO3_OperatorDelete_800A546C,buf);port_frame_leave(ctx,0x60);
}

/* Line strip owner fields (f32). */
enum { STRIP_X_OFFSET = 0x44, STRIP_LEFT = 0x48, STRIP_RIGHT = 0x4C, STRIP_TOP = 0x50 };
/** 801505E8 PSO3_Ui_DrawBlendedLineStrip (104 instructions). Video modes>=2: repeated line strips faded by depth. */
void port_Ui_DrawBlendedLineStrip(CPUState* ctx){
    /* self: the strip owner; o: the draw options (alpha at +0x2C). Skipped on low video modes. */
    u32 self=ctx->gpr[3],o=ctx->gpr[4];if(g_u16(ctx,G_WINDOW_IDLE_ANIM_STATE)<2)return;f64 scale=g_f32(ctx,GUEST_R2-0x6218);
    /* a: first row (rounded); n: number of strips to draw. */
    set_fpr(ctx,1,(f32)((f32)(g_f32(ctx,GUEST_R2-0x61CC)+g_f32(ctx,self+STRIP_LEFT))*scale));guest_call(ctx,0x803846F8);s32 a=(s32)ctiwz39(ctx->fpr[1]);
    set_fpr(ctx,1,(f32)((f32)(g_f32(ctx,self+STRIP_TOP)-g_f32(ctx,GUEST_R2-0x620C))*scale));guest_call(ctx,0x803846F8);s32 n=(s32)ctiwz39(ctx->fpr[1]);
    /* y: start height of the first strip, from the video line count; bail if off screen. */
    f64 fa=i2f39(ctx,(u32)a^0x80000000u,G_F64_I2D_BIAS),fb=i2f39(ctx,(u32)g_s16(ctx,G_WINDOW_IDLE_ANIM_TIMER)^0x80000000u,G_F64_I2D_BIAS);
    f64 t=fma39(ctx,g_f32(ctx,GUEST_R2-0x61C8),fa,fb,1,1);t=fma39(ctx,g_f32(ctx,GUEST_R2-0x6248),t,g_f32(ctx,GUEST_R2-0x6244),1,0);
    t=(f32)(t-g_f32(ctx,GUEST_R2-0x61CC));f64 y=(f32)(t-g_f32(ctx,self+STRIP_X_OFFSET));if(y<=(f64)g_f32(ctx,GUEST_R2-0x6274))return;
    f64 lim=(f32)(g_f32(ctx,self+STRIP_RIGHT)-g_f32(ctx,GUEST_R2-0x620C));if((f32)(y-i2f39(ctx,(u32)n^0x80000000u,G_F64_I2D_BIAS))>=lim)return;
    /* Alpha-blend and draw n strips, stepping y downwards each time. */
    guest_call(ctx,PSO3_Global_Set7a58,ctiwz39((f32)(g_f32(ctx,GUEST_R2-0x61CC)*g_f32(ctx,o+0x2C))));guest_call(ctx,PSO3_Nj_SetAlphaBlendDefault_8009F5B8);f64 step=g_f32(ctx,GUEST_R2-0x6280);
    for(s32 i=0;i<n;++i){set_fpr(ctx,1,y);guest_call(ctx,PSO3_Ui_DrawScaledLineStrip,self,(u32)i,o);y=(f32)(y-step);}
    guest_call(ctx,PSO3_Nj_SetBlendSrcAlpha_8009F584);guest_call(ctx,PSO3_Global_Set7a58_C);
}

/** 80176808 PSO3_QuestListWindow_Build (104 instructions). Quest menu; some entries only in scene15 outside battle. */
void port_QuestListWindow_Build(CPUState* ctx){
    u32 t=guest_call(ctx,PSO3_Text_GetGroup2,0x4C),w=guest_call(ctx,PSO3_TWindowMenu_CreateWithScroll_Thunk,guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0x87),6,t);
    /* Three always-on items, then the quest entry and 0xA3 (scene 15 outside battle), then 0x11D (scene 15). */
    item39(ctx,w,1,0x89,3);item39(ctx,w,1,0x8A,0xB);item39(ctx,w,1,0x8B,0x1D);
    int on=guest_call(ctx,PSO3_Scene_GetCurrent_8000E9C8)==0xF&&!guest_call(ctx,PSO3_Scene_IsInBattleStage_8022CDD4);u32 fn=on?PSO3_TWindow_AddItem:PSO3_TWindow_AddItemDisabled;
    guest_call(ctx,fn,w,guest_call(ctx,PSO3_QuestList_GetEntry,0x49),6,0x27);item39(ctx,w,on,0xA3,0x33);item39(ctx,w,guest_call(ctx,PSO3_Scene_GetCurrent_8000E9C8)==0xF,0x11D,0x39);
    guest_call(ctx,PSO3_TWindowBase_SetFlag10,w);set_fpr(ctx,1,g_f32(ctx,GUEST_R2-F32_QUESTLIST_SCROLL_TOP));guest_call(ctx,PSO3_TWindow_SetScrollTop,w);guest_call(ctx,PSO3_TWindow_LayoutEntriesScroll,w);
    guest_call(ctx,PSO3_TWindow_SetFlag30Bit19,w);ctx->gpr[3]=w;
}

/* TCDeckEdit_SubMenu_SelectChara fields (named in readability round 3). */
enum {
    SELCHARA_CHOSEN = 0xD8,   /* u32 1 = a character was chosen */
};

/** 802890C0 PSO3_TCDeckEdit_SubMenu_SelectChara_HandleButtons (105 instructions). Help flag, cancel to state5, confirm to state6. */
void port_TCDeckEdit_SubMenu_SelectChara_HandleButtons(CPUState* ctx){
    u32 self=ctx->gpr[3],pad=G_BATTLE_SEAT_TABLE+guest_call(ctx,PSO3_ReturnZero_80279a1c,self)*0x50+0x20;
    /* States 1-2: buttons 2 / 4 request help (flag 0x20). */
    if((guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_IsState,self,1)||guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_IsState,self,2))&&!guest_call(ctx,PSO3_ShortCut_IsActive_Thunk)&&guest_call(ctx,PSO3_Pad_IsPressed,pad,6))
        g_w32(ctx,self+SELCHARA_FLAGS,g_u32(ctx,self+SELCHARA_FLAGS)|0x20);
    /* State 3: button 2 cancels to state 5, button 4 confirms to state 6 when a character is selected. */
    if(!guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_IsState,self,3)||!guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_IsScrollDir,self,0))return;
    if(!guest_call(ctx,PSO3_ShortCut_IsActive_Thunk)&&guest_call(ctx,PSO3_Pad_IsPressed,pad,2)){guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_SetState,self,5);guest_call(ctx,PSO3_SE_Play_80130608,0x51426u,0,0,0);return;}
    if(guest_call(ctx,PSO3_ShortCut_IsActive_Thunk)||!guest_call(ctx,PSO3_Pad_IsPressed,pad,4))return;
    if(guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_GetSelectedChara,self)!=0xFFFFFFFFu){g_w32(ctx,self+SELCHARA_CHOSEN,1);g_w32(ctx,self+SELCHARA_FADE_ARG,0);guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_SetState,self,6);guest_call(ctx,PSO3_SE_Play_80130608,0x51424u,0,0,0);}
    else guest_call(ctx,PSO3_SE_Play_80130608,0x51435u,0,0,0);
}

/* WWIN fields (named in readability round 3). */
enum {
    WWIN_SCALE = 0x38,   /* f32 window zoom */
};

/** 801730B0 PSO3_TWindowRoom_DrawHeaderBar (106 instructions). Left cap, stretched middle and right cap sprites. */
void port_TWindowRoom_DrawHeaderBar(CPUState* ctx){
    u32 r=ctx->gpr[4],sp=port_frame_enter(ctx,0x40);
#define C39(o) ((f64)g_f32(ctx,GUEST_R2-(o)))
    /* Sprite depth from the window scale. */
    f64 z=(f32)(C39(0x5B20)/(f32)(C39(0x5B1C)+g_f32(ctx,r+WWIN_SCALE)));
    guest_call(ctx,PSO3_Nj_Begin2D_8038D610,1);guest_call(ctx,PSO3_Nj_SetTexList_80388E20,g_u32(ctx,G_GAME_WINICON_TEXLIST));guest_call(ctx,PSO3_Nj_SetSpriteTexAndColor_8038D904,3,0xFFFFFFFFu);
    f64 x=g_f32(ctx,r),y=g_f32(ctx,r+4);
    f64 q1[8]={x,y,(f32)(C39(0x5B18)+x),(f32)(C39(0x5B14)+y),C39(0x5B10),C39(0x5B0C),C39(0x5B08),C39(0x5B04)};
    for(int i=0;i<8;++i)write_f32(ctx,sp+STK_QUAD+4*i,q1[i]);guest_call(ctx,PSO3_Window_ScaleRect_801585A0,r,sp+STK_QUAD);set_fpr(ctx,1,z);guest_call(ctx,PSO3_Nj_DrawSpriteQuad_8038D670,sp+STK_QUAD);
    x=(f32)(C39(0x5B18)+g_f32(ctx,r));y=g_f32(ctx,r+4);
    /* Middle part, stretched between the caps. */
    f64 q2[8]={x,y,(f32)((f32)(x+g_f32(ctx,r+8))-C39(0x5B00)),(f32)(C39(0x5B14)+y),C39(0x5B08),C39(0x5B0C),C39(0x5AFC),C39(0x5B04)};
    for(int i=0;i<8;++i)write_f32(ctx,sp+STK_QUAD+4*i,q2[i]);guest_call(ctx,PSO3_Window_ScaleRect_801585A0,r,sp+STK_QUAD);set_fpr(ctx,1,z);guest_call(ctx,PSO3_Nj_DrawSpriteQuad_8038D670,sp+STK_QUAD);
    x=(f32)((f32)(g_f32(ctx,r)+g_f32(ctx,r+8))-C39(0x5AF8));y=g_f32(ctx,r+4);
    /* Right cap. */
    f64 q3[8]={x,y,(f32)(C39(0x5AF8)+x),(f32)(C39(0x5B14)+y),C39(0x5AFC),C39(0x5B0C),C39(0x5AF4),C39(0x5B04)};
    for(int i=0;i<8;++i)write_f32(ctx,sp+STK_QUAD+4*i,q3[i]);guest_call(ctx,PSO3_Window_ScaleRect_801585A0,r,sp+STK_QUAD);set_fpr(ctx,1,z);guest_call(ctx,PSO3_Nj_DrawSpriteQuad_8038D670,sp+STK_QUAD);
#undef C39
    guest_call(ctx,PSO3_Nj_End2D_8038D650);port_frame_leave(ctx,0x40);
}

/** 802712F4 PSO3_TCShopDeckSequence_OpenDeckSelectMenu (106 instructions). Reopens, or builds the deck list (1 or 4 slots). */
void port_TCShopDeckSequence_OpenDeckSelectMenu(CPUState* ctx){
    u32 self=ctx->gpr[3],w=g_u32(ctx,self);
    /* Menu exists: reopen it. Otherwise build one entry per deck (1 for card battles). */
    if(w){guest_call(ctx,PSO3_TWindow_OpenWithSE,w);guest_call(ctx,PSO3_TCameraEditor_ClearConfirmFlagAndRefresh,g_u32(ctx,self));ctx->gpr[3]=0;return;}
    if(!guest_call(ctx,PSO3_TObjPlayer_GetLocalPlayer)){ctx->gpr[3]=0;return;}u32 u=guest_call(ctx,PSO3_TObjFieldBase_GetU16_1C_8000F0E0);
    u32 n=guest_call(ctx,PSO3_Scene_IsCardBattle_8022D79C)?1:guest_call(ctx,PSO3_GetGlobal7A98);u32 t=guest_call(ctx,PSO3_Text_GetString_8008DBDC,0x27,0x47);
    g_w32(ctx,self,guest_call(ctx,PSO3_TWindowMenu_CreateWithScroll_Thunk,G_DECK_SELECT_MENU_SIZE,n,t));if(!g_u32(ctx,self)){ctx->gpr[3]=0;return;}
    if(guest_call(ctx,PSO3_Scene_IsCardBattle_8022D79C)){u32 s=guest_call(ctx,PSO3_NameString_Get,0,u&0xFFFF);guest_call(ctx,PSO3_TWindow_AddItem,g_u32(ctx,self),s?s:g_u32(ctx,G_DECKSELECT_UNKNOWN_NAME_TEXT),4,0);}
    else{s32 lim=guest_call(ctx,PSO3_Battle_IsScene0EAnd440CIs1)?4:1;u32 row=0;
        for(s32 i=0;i<lim;++i){u32 s=guest_call(ctx,PSO3_NameString_Get,1,(u32)i);if(!s)continue;g_w32(ctx,G_SHOPDECK_DECK_IDS+(row<<2),(u32)i);guest_call(ctx,PSO3_TWindow_AddItem,g_u32(ctx,self),s,4,row);++row;}}
    guest_call(ctx,PSO3_TWindowMenu_SetCursorClamped,g_u32(ctx,self),0);set_fpr(ctx,1,g_f32(ctx,G_DECK_SELECT_MENU_SCROLL_TOP));guest_call(ctx,PSO3_TWindow_SetScrollTop,g_u32(ctx,self));guest_call(ctx,PSO3_TWindow_LayoutEntriesScroll,g_u32(ctx,self));
    guest_call(ctx,PSO3_Object_Set74Bit200,g_u32(ctx,self));guest_call(ctx,PSO3_TCameraEditor_ClearConfirmFlagAndRefresh,g_u32(ctx,self));ctx->gpr[3]=1;
}

/** 8028413C PSO3_TCDeckEdit_SubMenuWindow_HandleInput (106 instructions). Four-item sub menu; pick or cancel returns to mode1. */
void port_TCDeckEdit_SubMenuWindow_HandleInput(CPUState* ctx){
    u32 self=ctx->gpr[3];
    /* Create the four-item menu on first call. */
    if(!g_u32(ctx,self+SELCARD_SUBMENU)){u32 p=guest_call(ctx,PSO3_TCDeckEdit_GetC20UnlessPlayerBusy,self),t=guest_call(ctx,PSO3_Text_GetString_8008DBDC,0x27,0x14);g_w32(ctx,self+SELCARD_SUBMENU,guest_call(ctx,PSO3_TWindowMenu_CreateWithScroll,G_SELCARD_SUBMENU_VEC2,4,t,p));
        if(!g_u32(ctx,self+SELCARD_SUBMENU))return;
        for(u32 k=0;k<4;++k)guest_call(ctx,PSO3_TWindow_AddItem,g_u32(ctx,self+SELCARD_SUBMENU),guest_call(ctx,PSO3_Text_GetString_8008DBDC,0x27,g_u32(ctx,G_CDECKEDIT_SUBMENU_TEXT_ID_TABLE+(k<<2))),5,k);
        guest_call(ctx,PSO3_TWindowMenu_SetCursorClamped,g_u32(ctx,self+SELCARD_SUBMENU),0);set_fpr(ctx,1,g_f32(ctx,GUEST_R2-F32_SUBMENU_SCROLL_TOP));guest_call(ctx,PSO3_TWindow_SetScrollTop,g_u32(ctx,self+SELCARD_SUBMENU));guest_call(ctx,PSO3_TWindow_LayoutEntriesScroll,g_u32(ctx,self+SELCARD_SUBMENU));}
    /* Item picked: apply its value and return to mode 1. */
    if(guest_call(ctx,PSO3_TWindowBase_GetFlag2,g_u32(ctx,self+SELCARD_SUBMENU))){u32 e=guest_call(ctx,PSO3_Window_GetCurrentEntry,g_u32(ctx,self+SELCARD_SUBMENU));guest_call(ctx,PSO3_TCDeckEdit_SetCurrentEntryClamped,self,g_u32(ctx,self+(e<<2)+SELCARD_SUBMENU_ARGS));
        close39(ctx,self+SELCARD_SUBMENU,PSO3_Window_Close);guest_call(ctx,PSO3_TCDeckEdit_PushMode,self,1);return;}
    /* Cancelled (flag 4 or pad button 0x400): close and return to mode 1. */
    if(!guest_call(ctx,PSO3_TWindowBase_GetFlag4,g_u32(ctx,self+SELCARD_SUBMENU))){if(guest_call(ctx,PSO3_ShortCut_IsActive_Thunk))return;
        if(!guest_call(ctx,PSO3_Pad_IsPressed,G_BATTLE_SEAT_TABLE+guest_call(ctx,PSO3_TCDeckEdit_GetC20UnlessPlayerBusy,self)*0x50+0x20,0x400))return;}
    close39(ctx,self+SELCARD_SUBMENU,PSO3_Window_Close);guest_call(ctx,PSO3_TCDeckEdit_PushMode,self,1);guest_call(ctx,PSO3_SE_Play_80130608,0x51426u,0,0,0);
}

/** 8005FFBC PSO3_ItemCode_Matches (107 instructions). Bytes0-1 must match; mask bits pick ==/</> tests for bytes2-4. */
/* Item code layout and match-mask bits. */
enum { ITEM_BYTE_CLASS = 0, ITEM_BYTE_TYPE = 1, ITEM_MASK_CHECK_LAST = 0x40 };
/* cmp39: m bit0 = equal ok, bit1 = less ok, bit2 = greater ok (both = not equal); no bits = always matches. */
static u32 cmp39(u32 m,u32 a,u32 b){if(!(m&7))return 1;u32 r=(m&1)?a==b:0;if((m&2)&&!(m&4))r|=a<b;if(!(m&2)&&(m&4))r|=a>b;if((m&2)&&(m&4))r|=a!=b;return r;}
void port_ItemCode_Matches(CPUState* ctx){
    /* a, b: the two item codes; m: mask (bits 0-2 test byte 2, bits 3-5 byte 3, bit 6 byte 4). Bytes 0-1 must be equal. */
    u32 a=ctx->gpr[3],b=ctx->gpr[4],m=ctx->gpr[5];if(g_u8(ctx,a+ITEM_BYTE_CLASS)!=g_u8(ctx,b+ITEM_BYTE_CLASS)||g_u8(ctx,a+ITEM_BYTE_TYPE)!=g_u8(ctx,b+ITEM_BYTE_TYPE)){ctx->gpr[3]=0;return;}
    u32 r=cmp39(m&7,g_u8(ctx,a+2),g_u8(ctx,b+2))&cmp39((m>>3)&7,g_u8(ctx,a+3),g_u8(ctx,b+3));
    ctx->gpr[3]=r&((m&ITEM_MASK_CHECK_LAST)?g_u8(ctx,a+4)==g_u8(ctx,b+4):1u);
}

/* WindowRect fields (named in readability round 3). */
enum {
    RECT_SCALE = 0x38,   /* f32 window scale added to the glyph z bias */
    RECT_POS_X = 0x10,   /* f32 left edge of the text area */
    RECT_WIDTH = 0x18,   /* f32 width of the text area (right = left + width) */
};

/** 801655AC PSO3_TWindowKeyBoard_DrawWideText (107 instructions). Lays out (and optionally draws) Shift-JIS glyphs with wrapping. */
void port_TWindowKeyBoard_DrawWideText(CPUState* ctx){
    u32 rect=ctx->gpr[4],pos=ctx->gpr[5],s=ctx->gpr[6],n=ctx->gpr[7],draw=ctx->gpr[8],sp=port_frame_enter(ctx,0x70);
    f64 z=(f32)(g_f32(ctx,GUEST_R2-F32_KEYBOARD_Z_NUM)/(f32)(g_f32(ctx,GUEST_R2-F32_KEYBOARD_Z_BIAS)+g_f32(ctx,rect+RECT_SCALE)));
    /* Per character: wrap to the next line when it would pass the right edge, spaces only advance, others are drawn if asked. */
    while(g_u16(ctx,s)&&n--!=0){u32 ch=g_u16(ctx,s);s+=2;u32 g=guest_call(ctx,PSO3_SJIS_ToGlyphIndex_800A2700,ch);
        g=draw?guest_call(ctx,PSO3_Font_SetupGlyphSprite_800A2AF8,g,sp+STK_QUAD,0xFFFFFFFFu):guest_call(ctx,PSO3_Text_GetCharWidthClass_800A2678,g);
        f64 left=g_f32(ctx,rect+RECT_POS_X),right=(f32)(left+g_f32(ctx,rect+RECT_WIDTH));
        if(!((f32)(g_f32(ctx,pos)+i2f39(ctx,g&0xFF,G_MAGIC_U6))<=right)){write_f32(ctx,pos,left);write_f32(ctx,pos+4,(f32)(g_f32(ctx,pos+4)+g_f32(ctx,GUEST_R2-F32_KEYBOARD_LINE_H)));}
        if(ch==0x20){write_f32(ctx,pos,(f32)(g_f32(ctx,pos)+i2f39(ctx,(g&0xFF)^0x80000000u,G_MAGIC_S6)));continue;}
        if(draw){g_w32(ctx,sp+STK_QUAD,g_u32(ctx,pos));g_w32(ctx,sp+0xC,g_u32(ctx,pos+4));guest_call(ctx,PSO3_Font_SetGlyphQuadWidth_800A2324,g,sp+STK_QUAD);guest_call(ctx,PSO3_Window_ScaleRect_801585A0,rect,sp+STK_QUAD);
            set_fpr(ctx,1,z);guest_call(ctx,PSO3_Nj_DrawSpriteQuad_8038D670,sp+STK_QUAD);}
        write_f32(ctx,pos,(f32)(g_f32(ctx,pos)+i2f39(ctx,g&0xFF,G_MAGIC_U6)));}
    port_frame_leave(ctx,0x70);
}

/** 80289540 PSO3_TCDeckEdit_SubMenu_SelectChara_DestroyLayersNow (109 instructions). Deletes the nine layer objects (vtable+8). */
void port_TCDeckEdit_SubMenu_SelectChara_DestroyLayersNow(CPUState* ctx){
    u32 self=ctx->gpr[3];
    for(u32 o=SELCHARA_LAYERS;o<=0xC0;o+=4){u32 p=g_u32(ctx,self+o);if(!p)continue;guest_call(ctx,g_u32(ctx,g_u32(ctx,p+TOBJ_VTABLE)+8),p,1);g_w32(ctx,self+o,0);}
}

/** 8027CBB8 PSO3_TCDeckEdit_MainMenu_CloseAndClear (110 instructions). Picks the follow-up prompt (0x634/0x638) on close. */
void port_TCDeckEdit_MainMenu_CloseAndClear(CPUState* ctx){
    u32 self=ctx->gpr[3];for(u32 o=MAINMENU_DEFAULTS;o<=0x66C;o+=4)g_w32(ctx,self+o,0);s32 v=(s32)g_u32(ctx,self+DECKMENU_CARD_COUNT);
    if(v<=1)for(u32 o=MAINMENU_DEFAULTS;o<=0x66C;o+=4)g_w32(ctx,self+o,1);else if(v>0x19)g_w32(ctx,self+MAINMENU_DEFAULTS,2);
    /* Only screen 2 keeps a follow-up prompt; pick it from the dirty state and the sub state. */
    if(!guest_call(ctx,PSO3_TCDeckEdit_MainMenu_IsScreen,self,2)){g_w32(ctx,self+MAINMENU_PROMPT_ARG,0);return;}guest_call(ctx,PSO3_TCDeckEdit_MainMenu_ClearPair,self+MAINMENU_PROMPT_KIND);
    if(guest_call(ctx,PSO3_TCDeckEdit_MainMenu_IsDirtyViaThunk2,self))return;
    if(guest_call(ctx,PSO3_TCDeckEdit_GetCardObjViaThunk2,self,0)){g_w32(ctx,self+MAINMENU_PROMPT_KIND,guest_call(ctx,PSO3_TCDeckEdit_MainMenu_IsDirty,self)?7:5);g_w32(ctx,self+MAINMENU_PROMPT_ARG,0);return;}
    if(guest_call(ctx,PSO3_Object_ProcessSub61c,self)){s32 s=(s32)g_u32(ctx,self+MAINMENU_SUBSTATE);if(s<6||s>9)return;
        g_w32(ctx,self+MAINMENU_PROMPT_KIND,(u32)(s-5));g_w32(ctx,self+MAINMENU_PROMPT_ARG,g_u32(ctx,self+MAINMENU_DEFAULTS+(u32)(s-6)*4));return;}
    if(guest_call(ctx,PSO3_TCDeckEdit_MainMenu_IsDirty_Thunk,self)){g_w32(ctx,self+MAINMENU_PROMPT_KIND,6);g_w32(ctx,self+MAINMENU_PROMPT_ARG,(s32)g_u32(ctx,self+DECKMENU_CARD_COUNT)>0x19?2:0);}
}

/** 8027F520 PSO3_TCDeckEdit_SubMenu_SelectKind_Update (110 instructions). Input/state, then the card-count and help captions. */
void port_TCDeckEdit_SubMenu_SelectKind_Update(CPUState* ctx){
    u32 self=ctx->gpr[3];if(g_u32(ctx,self+SELKIND_BUSY))return;
    if(!guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectKind_HandleCursorInput,self))guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectKind_HandleButtons,self);guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectKind_RunState,self);if(!g_u32(ctx,self+SELKIND_STATE))return;
    u32 deck=g_u32(ctx,self+SELKIND_DECK);
    /* Show "cards / 30" (red below 30, blue at 30) on the title or list layer. */
    if(deck){u32 c=guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectKind_GetCardCount,deck),t=guest_call(ctx,PSO3_Text27_GetOrDefault,0xE);guest_call(ctx,SDK_sprintf,self+SELKIND_COUNT_TEXT,G_STR_PCT_S_PCT_2D_PCT_2D,t,c,0x1E);
        g_w32(ctx,G_CDECKEDIT_SELKIND_COUNT_TEXT_PTR,self+SELKIND_COUNT_TEXT);g_w32(ctx,G_CDECKEDIT_SELKIND_COUNT_COLOR,c==0x1E?0xFF0000FFu:0xFFFF0000u);
        u32 one=g_u32(ctx,self+SELKIND_STATE)==1,l=g_u32(ctx,self+(one?SELKIND_TITLE_LAYER:SELKIND_LIST_LAYER));if(l)guest_call(ctx,PSO3_LayoutElem_SetTextBoxed_80224D64,l+AE_ELEM,one?0x82:0x66,G_CDECKEDIT_SELKIND_COUNT_TEXT_PTR);}
    /* Help caption by flag. */
    if(g_u32(ctx,self+SELKIND_FLAGS)&1){g_w32(ctx,self+SELKIND_HELP_COLOR,0xFFFF0000u);g_w32(ctx,self+SELKIND_HELP_TEXT,guest_call(ctx,PSO3_Text27_GetOrDefault,0x3D));}
    else{g_w32(ctx,self+SELKIND_HELP_COLOR,g_u32(ctx,G_CDECKEDIT_SELKIND_HELP_COLOR));g_w32(ctx,self+SELKIND_HELP_TEXT,guest_call(ctx,PSO3_Text27_GetOrDefault,0x3C));}
    u32 l=g_u32(ctx,self+SELKIND_LIST_LAYER);if(l)guest_call(ctx,PSO3_LayoutElem_SetTextBoxed_80224D64,l+AE_ELEM,g_u32(ctx,G_SELKIND_HELP_TEXT_IDS),self+SELKIND_HELP_TEXT);
}

/* TWindowMainMenu1P fields (named in readability round 3). */
enum {
    MMENU_BOOK_WIN = 0x30,   /* ptr: book window object (0 when absent) */
    MMENU_VT_LEAVE = 0x20,   /* vtable slot: leave the menu (cancel on the first page) */
};

/** 8016A664 PSO3_TWindowMainMenu1P_UpdateSubmenuNav (112 instructions). Hover, counter button, enter/back through menu pages. */
void port_TWindowMainMenu1P_UpdateSubmenuNav(CPUState* ctx){
    u32 self=ctx->gpr[3],f=g_u32(ctx,self+MMENU_FLAGS);if(!(f&1)||(f&2))return;u32 w=g_u32(ctx,self+MMENU_WINDOW);if(!w)return;
    /* Track the cursor and hover entry. */
    g_w16(ctx,self+MMENU_CURSOR,guest_call(ctx,PSO3_TWindowMainMenu_GetCounter7c,w));u32 e=guest_call(ctx,PSO3_Window_GetCurrentEntry,w);guest_call(ctx,PSO3_TWindowMainMenu_SetHoverEntry,self,e);
    if(g_u32(ctx,self+MMENU_BOOK_WIN)&&guest_call(ctx,PSO3_Pad_IsPressed,G_PAD_STATE+guest_call(ctx,PSO3_Chat_ResolveSenderId,g_u32(ctx,self+MMENU_PLAYER))*0x50,0x400)){
        u32 p=g_u32(ctx,G_STORY_MODE_WORD_EZ)==4?guest_call(ctx,PSO3_Battle_GetPlayerObj_801EC080,guest_call(ctx,PSO3_Battle_GetViewPlayerIndex)):guest_call(ctx,PSO3_Battle_GetPlayerObj_801EC080,g_u32(ctx,self+MMENU_PLAYER));
        if(p)guest_call(ctx,PSO3_TWindowMainMenu_AddCounter7c,p,1);}
    /* Entry chosen: enter its next page, or close and open the sub window when it has none. */
    if(guest_call(ctx,PSO3_TWindowBase_GetFlag2,w)){guest_call(ctx,PSO3_TWindowMainMenu_SavePageCursor,self,(u32)(s32)(s16)e);u32 next=g_u32(ctx,g_u32(ctx,self+MMENU_PAGE)+((u32)g_s16(ctx,self+MMENU_CURSOR)<<3)+4);
        if(next){g_w32(ctx,self+MMENU_PAGE,next);g_w16(ctx,self+MMENU_DEPTH,(u32)(g_s16(ctx,self+MMENU_DEPTH)+1));guest_call(ctx,PSO3_TWindowMainMenu_RestoreCursorOrReset,self);guest_call(ctx,PSO3_TWindowMainMenu_RebuildMenuB,self,g_u32(ctx,self+MMENU_PAGE));}
        else{guest_call(ctx,PSO3_TWindowMainMenu_CloseSubWindows,self);guest_call(ctx,PSO3_TWindowMainMenu_BeginCloseMenu,self);guest_call(ctx,PSO3_TWindowMainMenu_CreateSubWindow,self,e);}return;}
    if(!guest_call(ctx,PSO3_TWindowBase_GetFlag4,w))return;
    /* Cancel: leave the menu on the first page, otherwise go back one page. */
    if(g_s16(ctx,self+MMENU_DEPTH)<=0){guest_call(ctx,g_u32(ctx,g_u32(ctx,self+TOBJ_VTABLE)+MMENU_VT_LEAVE),self);return;}
    guest_call(ctx,PSO3_TWindowMainMenu_SavePageCursor,self,(u32)(s32)(s16)e);g_w16(ctx,self+MMENU_DEPTH,(u32)(g_s16(ctx,self+MMENU_DEPTH)-1));guest_call(ctx,PSO3_TWindowMainMenu_LoadPageKey,self);guest_call(ctx,PSO3_TWindowMainMenu_RestorePageCursor,self);
    guest_call(ctx,PSO3_TWindowMainMenu_RebuildMenuA,self,g_u32(ctx,self+MMENU_PAGE));
}

/** 80181C9C PSO3_TWindowSubSymbolChatPartsSet_UpdatePreviewParts (113 instructions). Positions/flags the preview part entries by mode. */
void port_TWindowSubSymbolChatPartsSet_UpdatePreviewParts(CPUState* ctx){
    u32 self=ctx->gpr[3];s32 m=g_s8(ctx,self+PARTSSET_KIND);
    /* Modes 0 / 2: position the first entry from the shorts, mirror it in a second entry. */
    if(m==0||m==2){u32 e=guest_call(ctx,PSO3_TWindow_GetEntry_Thunk8,self,g_u32(ctx,self+PARTSSET_ORIENTATION));guest_call(ctx,PSO3_Ui_SetTwoFloatsFromShorts,e,(u32)g_s16(ctx,self+PARTSSET_X),(u32)g_s16(ctx,self+PARTSSET_Y));
        guest_call(ctx,PSO3_TWindowPart_SetFlagAndRectAlt,e,(u32)g_s16(ctx,self+PARTSSET_PART),g_u32(ctx,g_u32(ctx,self+PARTSSET_FLIPX_PTR)),g_u32(ctx,g_u32(ctx,self+PARTSSET_FLIPY_PTR)));
        if(g_u32(ctx,g_u32(ctx,self+PARTSSET_DIRTY_PTR))){u32 e2=guest_call(ctx,PSO3_TWindow_GetEntry_Thunk8,self,g_u32(ctx,self+PARTSSET_FREE_SLOT));guest_call(ctx,PSO3_WinFlags2_Clear2,e2);
            guest_call(ctx,PSO3_Ui_SetTwoFloatsFromShorts,e2,(u32)(s32)(s16)(0x40-g_s16(ctx,self+PARTSSET_X)),(u32)g_s16(ctx,self+PARTSSET_Y));
            guest_call(ctx,PSO3_TWindowPart_SetFlagAndRectAlt,e2,(u32)g_s16(ctx,self+PARTSSET_PART),g_u32(ctx,g_u32(ctx,self+PARTSSET_FLIPX_PTR))==0,g_u32(ctx,g_u32(ctx,self+PARTSSET_FLIPY_PTR)));}
        else if(g_u32(ctx,self+PARTSSET_FREE_SLOT)<0xC)guest_call(ctx,PSO3_WinFlags2_Set2,guest_call(ctx,PSO3_TWindow_GetEntry_Thunk8,self,g_u32(ctx,self+PARTSSET_FREE_SLOT)));
        return;}
    if(m!=1&&m!=3)return;
    /* Mode 3 also resets the entry of field 7C. */
    if(m==3){u32 k=g_u32(ctx,self+PARTSSET_FREE_SLOT),a=guest_call(ctx,PSO3_TWindow_GetEntry_Thunk5,self,k),b=guest_call(ctx,PSO3_TWindow_GetEntry_Thunk6,self,g_u32(ctx,self+PARTSSET_FREE_SLOT)),c=guest_call(ctx,PSO3_TWindow_GetEntry_Thunk7,self,g_u32(ctx,self+PARTSSET_FREE_SLOT));
        guest_call(ctx,PSO3_TWindowPart_SetFlagAndRect,a,b,c,0xFF,0,0,0,0);}
    u32 a=guest_call(ctx,PSO3_TWindow_GetEntry_Thunk5,self,g_u32(ctx,self+PARTSSET_ORIENTATION)),b=guest_call(ctx,PSO3_TWindow_GetEntry_Thunk6,self,g_u32(ctx,self+PARTSSET_ORIENTATION)),c=guest_call(ctx,PSO3_TWindow_GetEntry_Thunk7,self,g_u32(ctx,self+PARTSSET_ORIENTATION));
    guest_call(ctx,PSO3_TWindowPart_SetFlagAndRect,a,b,c,g_u16(ctx,self+PARTSSET_PART),(u32)g_s8(ctx,g_u32(ctx,self+PARTSSET_KIND_OUT)),g_u32(ctx,g_u32(ctx,self+PARTSSET_FLIPX_PTR)),g_u32(ctx,g_u32(ctx,self+PARTSSET_FLIPY_PTR)),g_u32(ctx,self+PARTSSET_ORIENTATION));
}

/* TWindowStatus fields (named in readability round 3). */
enum {
    GAUGE_PARAMS_DEPTH = 0x38,   /* f32 divisor of the strip depth (z = const / this) */
    GAUGE_RECT_U0 = 0x10,   /* f32 texture u at the left edge of the gauge rect */
    GAUGE_RECT_U1 = 0x18,   /* f32 texture u at the right edge of the gauge rect */
    GAUGE_RECT_Y2 = 0xC,   /* f32 bottom edge y of the gauge rect */
    GAUGE_RECT_V0 = 0x14,   /* f32 texture v at the top edge of the gauge rect */
    GAUGE_RECT_V1 = 0x1C,   /* f32 texture v at the bottom edge of the gauge rect */
    GAUGE_VERT_U = 0xC,   /* f32 u of a strip vertex (0x18-byte x,y,z,u,v,color) */
    GAUGE_VERT_V = 0x10,   /* f32 v of a strip vertex */
    GAUGE_VERT_COLOR = 0x14,   /* u32 ARGB colour of a strip vertex */
};

/** 8014F3B8 PSO3_TWindowStatus_DrawGaugeStrip (113 instructions). Six-vertex strip with a faded split at the depth ratio. */
void port_TWindowStatus_DrawGaugeStrip(CPUState* ctx){
    u32 a=ctx->gpr[3],b=ctx->gpr[4];if(g_u16(ctx,G_WINDOW_IDLE_ANIM_STATE)<2)return;u32 sp=port_frame_enter(ctx,0xB0);
#define C39(o) ((f64)g_f32(ctx,GUEST_R2-(o)))
    /* Split point t along the strip; alpha rises then falls around it. */
    f64 d=i2f39(ctx,(u32)g_s16(ctx,G_WINDOW_IDLE_ANIM_TIMER)^0x80000000u,G_F64_I2D_BIAS),f5=fma39(ctx,C39(0x6248),d,C39(0x6244),1,0);
    f64 z=(f32)(C39(0x6264)/g_f32(ctx,b+GAUGE_PARAMS_DEPTH)),x0=g_f32(ctx,a),u0=g_f32(ctx,a+GAUGE_RECT_U0);
    f64 t=(f32)((f32)(f5-g_f32(ctx,b))/g_f32(ctx,b+8));
    f64 xm=fma39(ctx,t,(f32)(g_f32(ctx,a+8)-x0),x0,0,0),um=fma39(ctx,t,(f32)(g_f32(ctx,a+GAUGE_RECT_U1)-u0),u0,0,0);
    u32 al=t<=C39(0x623C)?ctiwz39((f32)(C39(0x6240)*(f32)(C39(0x625C)*t))):ctiwz39((f32)(C39(0x625C)*(f32)(C39(0x6240)*(f32)(C39(0x6280)-t))));
#undef C39
    u32 c1=0x00FFFFFFu,c2=(al<<24)|0x00FFFFFFu;
    f64 xs[6]={x0,x0,xm,xm,g_f32(ctx,a+8),g_f32(ctx,a+8)},us[6]={u0,u0,um,um,g_f32(ctx,a+GAUGE_RECT_U1),g_f32(ctx,a+GAUGE_RECT_U1)};
    u32 ys[2]={a+4,a+GAUGE_RECT_Y2},vs[2]={a+GAUGE_RECT_V0,a+GAUGE_RECT_V1},cs[6]={c1,c1,c2,c2,c1,c1};
    /* Build six vertices (x, y, z, u, v, colour; 0x18 bytes each). */
    for(u32 i=0;i<6;++i){u32 p=sp+STK_VERTS+i*0x18;write_f32(ctx,p,xs[i]);g_w32(ctx,p+4,g_u32(ctx,ys[i&1]));write_f32(ctx,p+8,z);write_f32(ctx,p+GAUGE_VERT_U,us[i]);g_w32(ctx,p+GAUGE_VERT_V,g_u32(ctx,vs[i&1]));g_w32(ctx,p+GAUGE_VERT_COLOR,cs[i]);}
    guest_call(ctx,0x80391FD8,sp+STK_VERTS,6,c2);port_frame_leave(ctx,0xB0);
}

/* TCShopTradeSequence fields (named in readability round 3). */
enum {
    TRADESEQ_MESSAGE = 0x2C,   /* u32 NPC / message window (created first) */
    TRADESEQ_KIND = 0x24,   /* kind argument of the constructor, passed to GetU16_1C */
    TRADESEQ_MAIN_MENU = 0x40,   /* -> four-item trade main menu window (TWindowMenu) */
};

/* TWindowBase fields (named in readability round 3). */
enum {
    WINDOW_CUR_X = 0x44,   /* f32 current x of the animated window rect (vec2 start) */
    WINDOW_CUR_H = 0x4C,   /* f32 current height of the animated window rect */
};

/** 802992BC PSO3_TCShopTradeSequence_St01_OpenMainMenu (114 instructions). NPC window plus the four-item trade menu. */
void port_TCShopTradeSequence_St01_OpenMainMenu(CPUState* ctx){
    u32 self=ctx->gpr[3],sp=port_frame_enter(ctx,0x30);g_w32(ctx,sp+8,g_u32(ctx,GUEST_R2-0x3A94));g_w32(ctx,sp+0xC,g_u32(ctx,GUEST_R2-0x3A90));
    g_w32(ctx,self+TRADESEQ_MESSAGE,guest_call(ctx,PSO3_TShopSequence_CreateNpcOrPlainWindow,self,guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0x2C),sp+8));guest_call(ctx,PSO3_TCShopTradeSequence_ShowTextById,self,0,1);
    u32 u=guest_call(ctx,PSO3_TObjFieldBase_GetU16_1C_8000F0E0,g_u32(ctx,self+TRADESEQ_KIND))&0xFFFF;g_w32(ctx,self+TRADESEQ_MAIN_MENU,guest_call(ctx,PSO3_TWindowMenu_Create,guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0x32),4,u));
    /* Four items; the last one is disabled in story mode 1. */
    static const u8 id[]={0xE,0x10,0xF,0x11};
    for(u32 i=0;i<4;++i)guest_call(ctx,(i<3||g_u32(ctx,G_STORY_MODE_WORD_EZ)!=1)?PSO3_TWindow_AddItem:PSO3_TWindow_AddItemDisabled,g_u32(ctx,self+TRADESEQ_MAIN_MENU),guest_call(ctx,PSO3_TextShop_GetString,0x11,id[i]),6,i);
    guest_call(ctx,PSO3_TWindowMenu_FitToEntries,g_u32(ctx,self+TRADESEQ_MAIN_MENU));guest_call(ctx,PSO3_TWindow_LayoutEntriesScroll,g_u32(ctx,self+TRADESEQ_MAIN_MENU));guest_call(ctx,PSO3_TWindow_SetFlag74Bit0,g_u32(ctx,self+TRADESEQ_MAIN_MENU));
    set_fpr(ctx,1,g_f32(ctx,GUEST_R2-0x3AA0));guest_call(ctx,PSO3_TWindowBase_SetPriorityAndReinsert,g_u32(ctx,self+TRADESEQ_MAIN_MENU));
    guest_call(ctx,PSO3_Mode_GetScaleForPlayerCount,self);f64 y=ctx->fpr[1];guest_call(ctx,PSO3_Mode_GetScaleForPlayerCount,self);set_fpr(ctx,2,y);guest_call(ctx,PSO3_TWindow_SetXY64,g_u32(ctx,self+TRADESEQ_MAIN_MENU));
    guest_call(ctx,PSO3_Vec2_Copy_8002AE98,sp+0x10,g_u32(ctx,self+TRADESEQ_MAIN_MENU)+WINDOW_CUR_X);u32 w=g_u32(ctx,self+TRADESEQ_MAIN_MENU);
    write_f32(ctx,sp+0x10,fma39(ctx,g_f32(ctx,GUEST_R2-0x3A8C),g_f32(ctx,w+WINDOW_CUR_H),g_f32(ctx,sp+0x10),1,1));guest_call(ctx,PSO3_Vec2_Copy_Thunk7,w,sp+0x10);
    guest_call(ctx,PSO3_TShopWindowBase_Set_20,self,2);port_frame_leave(ctx,0x30);
}

/* TCDeckEdit_MainMenu fields (named in readability round 3). */
enum {
    DECKMENU_FLAGS = 0x63C,   /* u32 flag word */
    DECKEDIT_MENU_ARG = 0xBC,   /* u32 ctor r5 argument, handed to sub-menus */
    DECKEDIT_SELECTED_CHARA = 0xC0,   /* u16 selected character, 0xFFFF = none */
    DECKEDIT_SELECTED = 0xC4,   /* u32 chosen kind, -1 = none */
    DECKEDIT_LAYOUT_SLOTS = 0x278,   /* s32 index into the layout element table */
    DECKMENU_ROW_INDEX = 0x27C,   /* s32 row index */
    DECKEDIT_FADE_ARG = 0x274,   /* u32 argument for UiFade_Start (starts at 10) */
    DECKEDIT_ROOT_LAYER = 0x60,   /* ptr: root layer / Ae package */
    CDE_EXT_PACKAGE = 0x64,   /* ptr: package handed in by the caller (a7) */
    DECKEDIT_SEL_PREV_MODE = 0x640,   /* u32[4] per-seat previous mode */
    DECKEDIT_SEL_MODE = 0x650,   /* u32[4] per-seat mode */
    DECKEDIT_LAYER_LIST = 0xC8,   /* u32[26] layers */
    CDE_WRAPPED_TEXT = 0x1A0,   /* char[0xD3] wrapped text */
    DECKEDIT_HELD_COUNT = 0x694,   /* u32 frames the same direction was held */
    DECKEDIT_HELD_DIR = 0x690,   /* s32 direction currently held, -1 = none */
    DECKEDIT_SORT_STATE = 0x678,   /* sort settings record */
};

/** 8027DE7C PSO3_TCDeckEdit_MainMenu_Ctor (114 instructions). Deck-edit main menu sequence (kind0) with cleared state. */
void port_TCDeckEdit_MainMenu_Ctor(CPUState* ctx){
    u32 self=ctx->gpr[3],a5=ctx->gpr[5],dirty=ctx->gpr[6],a7=ctx->gpr[7];guest_call(ctx,PSO3_TCCMenuSeqBase_Ctor,self,ctx->gpr[4],0);
    g_w32(ctx,self+TOBJ_VTABLE,VTABLE_TCDeckEdit_MainMenu);g_w32(ctx,self,g_u32(ctx,G_CLASSNAME_TCDECKEDIT_MAINMENU));g_w32(ctx,self+DECKMENU_FLAGS,0);if(dirty)guest_call(ctx,PSO3_TCDeckEdit_MainMenu_MarkDirty,self);
    g_w32(ctx,self+DECKEDIT_MENU_ARG,a5);g_w16(ctx,self+DECKEDIT_SELECTED_CHARA,0xFFFF);g_w32(ctx,self+DECKEDIT_SELECTED,0xFFFFFFFFu);
    /* Clear the state fields. */
    static const u16 z1[]={0x61C,0x620,0x618,0x624,0x62C,0x630};for(u32 i=0;i<6;++i)g_w32(ctx,self+z1[i],0);g_w32(ctx,self+DECKMENU_SCROLL_POS,g_u32(ctx,GUEST_R2-0x3C80));
    g_w32(ctx,self+DECKMENU_CARD_COUNT,guest_call(ctx,PSO3_TCDeckEdit_MainMenu_IsDirty,self)==0);g_w32(ctx,self+DECKEDIT_LAYOUT_SLOTS,g_u32(ctx,self+DECKMENU_CARD_COUNT)+6);g_w32(ctx,self+DECKMENU_ROW_INDEX,0);g_w32(ctx,self+DECKEDIT_FADE_ARG,10);
    g_w32(ctx,self+DECKEDIT_ROOT_LAYER,0);g_w32(ctx,self+CDE_EXT_PACKAGE,a7);
    /* Clear the remaining fields and arrays. */
    static const u16 z2[]={0x6C,0x68,0x70,0x98,0x9C,0xA0,0xA4,0xA8,0xB0,0x688,0x68C,0x84,0x88,0x134,0x8C,0x90,0xAC,0xB4,0x94,0x670};
    for(u32 i=0;i<sizeof z2/sizeof*z2;++i)g_w32(ctx,self+z2[i],0);g_w32(ctx,G_DECKEDIT_YESNO_POPUP,0);
    for(u32 i=0;i<4;++i){g_w32(ctx,self+0x74+4*i,0);g_w32(ctx,self+DECKEDIT_SEL_PREV_MODE+4*i,0);g_w32(ctx,self+DECKEDIT_SEL_MODE+4*i,0);g_w32(ctx,self+MAINMENU_DEFAULTS+4*i,0);}
    for(u32 i=0;i<0x1A;++i)g_w32(ctx,self+DECKEDIT_LAYER_LIST+4*i,0);
    guest_call(ctx,SDK_strncpy,self+CDE_WRAPPED_TEXT,GUEST_R2-0x3C88,0xD3);g_w32(ctx,self+DECKEDIT_HELD_COUNT,0);g_w32(ctx,self+DECKEDIT_HELD_DIR,0xFFFFFFFFu);
    guest_call(ctx,PSO3_Struct10_CopyWords,self+DECKEDIT_SORT_STATE,G_DECKEDIT_SORT_STATE_INIT);guest_call(ctx,PSO3_TCDeckEdit_MainMenu_ClearPair,self+MAINMENU_PROMPT_KIND);guest_call(ctx,PSO3_TCCMenuSeqBase_SetGlobalMenuFlags,2);guest_call(ctx,PSO3_TCCMenuSeqBase_SetGlobalMenuFlags,4);ctx->gpr[3]=self;
}
