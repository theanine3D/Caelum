/* Batch45: collection/shortcut/deck menus, range masks and supporting UI code. */
#include "port.h"
#include <math.h>

#define C45(off) g_f32(ctx,GUEST_R2-(off))

/* Constant-pool offsets below GUEST_R2 (read with C45). */
enum {
    C45_F32_0_0_A     = 0x5E7C, /* f32 0.0: entry scale/size */
    C45_F32_NEG_18    = 0x5E78, /* f32 -18.0: icon entry scale */
    C45_F32_8_0       = 0x5C60, /* f32 8.0: height margin subtracted from window height */
    C45_F32_0_0_B     = 0x5C58, /* f32 0.0: auxiliary object origin */
    C45_F32_0_0_C     = 0x580C, /* f32 0.0: zero / aspect threshold */
    C45_F32_100000    = 0x57FC, /* f32 100000.0: large fallback value */
    C45_F32_0_0_D     = 0x4C6C, /* f32 0.0: minimum size for rect shrink */
    C45_F32_213       = 0x5A10, /* f32 213.0: popup width */
    C45_F32_0_0_E     = 0x5D80, /* f32 0.0: string entry scale */
    C45_F32_30200     = 0x3C84, /* f32 30200.0: window priority */
    C45_DIST_MAX_SQ   = 0x6558, /* f32 90000.0: squared distance cutoff (300 units) */
    C45_DIST_OFFSET   = 0x6554, /* f32 40.0: distance offset */
    C45_DIST_RANGE    = 0x6550, /* f32 260.0: attenuation range */
    C45_F32_0_0_F     = 0x655C, /* f32 0.0: lower clamp */
    C45_DIST_SCALE    = 0x654C  /* f32 127.0: maximum attenuation */
};

/* Widget entry (TWindowBase entry) field offsets. */
enum {
    WENTRY_FLAGS      = 0x02,  /* u16 ownership/state flags */
    WENTRY_SCALE      = 0x0C,  /* f32 */
    WENTRY_DATA       = 0x1C,  /* user data */
    WENTRY_KIND       = 0x20,  /* u8 kind (0x35 = none) */
    WENTRY_ICON       = 0x21,  /* u8 icon id (0x35 = none) */
    WENTRY_TEXT       = 0x24,  /* owned text string */
    WENTRY_TEXT2      = 0x28,  /* second owned string */
    WENTRY_COLOR      = 0x2C,  /* color / -1 */
    WENTRY_COLOR1     = 0x34,  /* u32: colour of text 1, -1 = default */
    WENTRY_COLOR2     = 0x38   /* u32: colour of text 2, -1 = default */
};

/* Common object / widget header fields. */
enum {
    WIDGET_VTABLE       = 0x08,  /* widget base: vtable pointer */
    TOBJ_VTABLE         = 0x18,  /* TObject: vtable pointer */
    TOBJ_ARG            = 0x1C   /* TObject: constructor argument kept by the object */
};

/* Card-id limits, card-table records and the opponent-record array. */
enum {
    CARD_ID_MAX         = 0x2F0, /* highest valid card id (counts tables hold CARD_ID_MAX + 1 entries) */
    CARDREC_KIND        = 0x44,  /* s8 in a card-table record: 0/1 = the two factions */
    CARDREC_RANGE       = 0x70,  /* packed 6x5 nibble range grid inside a card-table record */
    OPP_RECORD_SIZE     = 0x84,  /* size of one opponent record */
    BSTATS_OPP_RECORDS  = 0x12E0,/* battle-stats: array of 25 opponent records */
    BSTATS_COUNTS_COPY  = 0x134, /* snapshot object: heap copy of the per-card counts */
    BSTATS_OWNER_ID     = 0xBC,  /* snapshot object: id passed to GetBattleStats */
    CARDCOUNT_BASE      = 4      /* per-card count bytes start here in a card-count table */
};

/* TAdjustDeck fields. */
enum {
    ADJDECK_RECORD_COUNT = 0x84, /* number of opponent records to copy */
    ADJDECK_WINDOW       = 0x66C, /* window object, released in the destructor */
    ADJDECK_STATE        = 0x674, /* state (4 = no battle stats available) */
    ADJDECK_RESULT_FLAGS = 0x678  /* result bits (1 = repaired, 2 = date updated) */
};

/* TCDeckEdit fields. */
enum {
    DECKEDIT_ROOT_LAYER     = 0x60,   /* root layer */
    DECKEDIT_LIST_COUNT     = 0x130,  /* number of list entries */
    DECKEDIT_AE_OBJS        = 0xC8,   /* 26 object pointers that get deck layers */
    DECKEDIT_AE_OBJ_EXTRA   = 0xB0,   /* extra object that gets a deck layer */
    DECKEDIT_FADE_ALT       = 0x688,  /* fade object used by PushStateWithFadeAlt */
    DECKEDIT_FADE_ARG       = 0x274,  /* argument given to UiFade_Start (alt fade) */
    DECKEDIT_FADE_MODE_OBJ  = 0xD30,  /* fade object used by PushModeWithFade */
    DECKEDIT_FADE_MODE_ARG  = 0xCF4,  /* argument given to UiFade_Start (mode fade) */
    DECKEDIT_CARD_COUNTS    = 0xD3C,  /* per-card-id count table */
    DECKEDIT_TOTAL_COUNT    = 0xC14,  /* total of all counts */
    DECKEDIT_STATE          = 0x618,  /* current menu state (0 = idle) */
    DECKEDIT_CURSOR         = 0x61C,  /* current main-menu cursor */
    DECKEDIT_PREV_CURSOR    = 0x620,  /* cursor to return to */
    DECKEDIT_MODE           = 0x630,  /* current mode (read by IsState630) */
    DECKEDIT_NEXT_MODE      = 0x634,  /* mode selected by the cursor */
    DECKEDIT_PROTECTED      = 0x638,  /* non-zero: protected deck, edits denied */
    DECKEDIT_FLAGS          = 0x63C,  /* flag bits (8 = direction held, 0x20 = cursor moved, 0x80 / 16 = layout kinds) */
    DECKEDIT_HELD_DIR       = 0x690,  /* direction currently held */
    DECKEDIT_HELD_COUNT     = 0x694,  /* frames the same direction was held */
    DECKEDIT_SAVED_MODE     = 0x670,  /* mode saved before a sub-state */
    DECKEDIT_SAVED_CURSOR   = 0x674   /* cursor saved before a sub-state */
};

/* TCShopDeckSequence fields. */
enum {
    SHOPDECK_STATE      = 0x20,  /* sequence state 0..10 */
    SHOPDECK_DATA       = 0x24,  /* constructor data */
    SHOPDECK_EDITOR     = 0x34,  /* deck editor object */
    SHOPDECK_YESNO_WIN  = 0x3C,  /* yes/no menu window */
    SHOPDECK_WINDOW_A   = 0x38,  /* window slot, cleared by the constructor */
    SHOPDECK_DECK_MENU  = 0x40,  /* deck-selection menu */
    SHOPDECK_CHILD      = 0x44   /* child object, cleared by the constructor */
};
#define SHOPDECK_STATE_JUMPTAB G_SHOPDECK_STATE_JUMPTAB /* jump table of the state handlers */
#define SHOPDECK_AREA_FLAGS    G_SHOP_NPC_SLOTS /* per-area flag words */
#define SHOPDECK_DECK_IDS      G_SHOPDECK_DECK_IDS /* deck ids behind the selection menu */

/* Fields shared by the three window state machines below (DeleteCardCtrl, ShortCut, CardList). */
enum {
    DELCARD_STATE       = 0x1C,  /* u8 state */
    DELCARD_CARD_ID     = 0x20,  /* chosen card id */
    DELCARD_QTY         = 0x24,  /* chosen quantity */
    DELCARD_PLAYER      = 0x28,  /* player id -> pad slot */
    DELCARD_LIST_WIN    = 0x2C,  /* card list window */
    DELCARD_MSG_WIN     = 0x30,  /* confirmation / message window */
    DELCARD_QTY_WIN     = 0x34,  /* quantity input window */
    DELCARD_HELP_WIN    = 0x38,  /* help card window */
    DELCARD_COUNTS      = 0x3C,  /* card count matches */

    SHORTCUT_STATE      = 0x1C,  /* u8 state */
    SHORTCUT_SELECTED   = 0x24,  /* selected shortcut entry */
    SHORTCUT_NOTIFY     = 0x28,  /* window notified when the menu closes */
    SHORTCUT_LIST_WIN   = 0x2C,  /* shortcut list window */
    SHORTCUT_MENU_WIN   = 0x30,  /* entry action menu */
    SHORTCUT_CONFIRM_WIN= 0x34,  /* save / clear confirmation */
    SHORTCUT_INPUT_WIN  = 0x38,  /* text input window */
    SHORTCUT_EDIT_WIN   = 0x3C,  /* shortcut edit window */
    SHORTCUT_DATA       = 0x40,  /* embedded shortcut data */

    CARDLIST_STATE      = 0x1C,  /* u8 state */
    CARDLIST_PLAYER     = 0x20,  /* player id -> pad slot */
    CARDLIST_SORT_SEL   = 0x24,  /* chosen sort entry */
    CARDLIST_NOTIFY     = 0x28,  /* window notified on exit */
    CARDLIST_MAIN_MENU  = 0x2C,  /* main menu */
    CARDLIST_SORT_MENU  = 0x30,  /* sort menu */
    CARDLIST_LIST_WIN   = 0x34,  /* collection / battle card list */
    CARDLIST_HELP_WIN   = 0x38,  /* help card */
    CARDLIST_DONE_WIN   = 0x3C,  /* completion message */
    CARDLIST_SCRATCH    = 0x40   /* embedded block freed on leaving a list */
};

/* TAeIconDeckInfo fields. */
enum {
    AEICON_PACKAGE      = 0xEC,  /* language package */
    AEICON_LAYER_25     = 0xF0,  /* layer created from element 25 */
    AEICON_LAYER_12     = 0xF4,  /* layer created from element 12 (flag 0x20 set) */
    AEICON_LAYER_0      = 0xF8,  /* layer created from element 0 (flag 0x20 set) */
    AEICON_LAYERS_READY = 0x12C  /* 1 once the layers exist */
};

/* Text box, rectangle and table helpers. */
enum {
    TEXTBOX_TEXT        = 0x70,  /* glyph cursor / text pointer */
    WINDOW_MAX_ENTRIES  = 0x7A,  /* s16: entry capacity */
    TEXTBOX_FLAGS       = 0xB8,  /* flag word (16 = no padding) */
    RECT_X              = 0x34,  /* f32 */
    RECT_Y              = 0x38,  /* f32 */
    RECT_W              = 0x3C,  /* f32 */
    RECT_H              = 0x40,  /* f32 */
    RECT_LIMIT          = 0x44,  /* f32 compared with the x extent (the original tests this, not x + w) */
    OPTRUMBLE_WIN_A     = 0x28,  /* first option window */
    OPTRUMBLE_WIN_B     = 0x2C,  /* second option window */
    STRUCT_TEXT_SLOTS   = 8,     /* four fixed-size text fields start here */
    STRUCT_TEXT_LEN     = 17     /* size of one text field */
};

/* Names shared with the other port files (same field, same class, same value). */
enum {
    RNGOBJ_FLAGS        = 0x08,  /* window: flag bits (0x80 = random shake wanted) */
    RNGOBJ_OUT_70       = 0x70,  /* window: random x displacement */
    RNGOBJ_OUT_74       = 0x74,  /* window: random y displacement */
    WIN_STEPS           = 0x54,  /* window: animation steps left */
    WINDOW_FLAGS        = 0x30,  /* window: flag word */
    SCROLLBAR_HEIGHT    = 0x3C,  /* f32: window height the scroll bar is sized from */
    MENULAYOUT_SCROLLBAR = 0x88, /* scroll bar object */
    TW_SCALE            = 0x1C,  /* TTypewriterText: f32 scale */
    TW_MAX_WIDTH        = 0x20,  /* TTypewriterText: f32 maximum wrap width */
    TW_TEXT_X           = 0x04,  /* f32 text offset x from the window origin (as in PendingText) */
    TW_TEXT_Y           = 0x08,  /* f32 text offset y from the window origin */
    WENTRY_FIELD_30     = 0x30,  /* u32 reset to -1 with the colour words (meaning not identified) */
    PAIRTEXT_VALUE      = 0x20,  /* TPairText entry: value paired with the key at +0x1C */
    POPUP_PLAYER        = 0x20,  /* menu owner: player slot handed to the popup window */
    VT_SLOT7            = 0x1C,  /* vtable slot by index (byte offset) */
    VT_SLOT9            = 0x24,
    VT_SLOT12           = 0x30,
    VT_SLOT13           = 0x34,
    DECKEDIT_SEL_PREV_MODE = 0x640, /* TCDeckEdit: per-seat array of 4 */
    DECKEDIT_SEL_MODE   = 0x650     /* TCDeckEdit: per-seat array of 4 */
};

/* Range mask (Board_BuildRangeMask): 9x9 byte grid. */
enum {
    RANGE_MASK_BYTES    = 81,
    BOARDPOS_Y          = 1,     /* s8 row of the origin */
    BOARDPOS_DIR        = 2,     /* s8 facing 0..3 */
    BOARDSIZE_H         = 2      /* s16 board height (width is at +0) */
};
#define RANGE_DEFAULT_DATA G_RANGE_DEFAULT_DATA /* range grid used for card id -2 */
#define RANGE_FULL_MARKER  0x000FFFFF  /* first word of a "whole board" range */
#define ID_GROUP_TABLE     G_ID_GROUP_TABLE_8046A998 /* four { ids, count, category } groups */

/* Stack slots (sp + n). */
enum {
    STK_PART_BUF        = 8,     /* StrBuf_ResetAndAppend: one comma-separated part */
    STK_RANGE_TMP       = 8,     /* BuildRangeMask: unpacked 9x9 grid */
    STK_ENTRY_PTR       = 8,     /* GetCurrentEntry out: entry pointer */
    STK_ADV_OUT0        = 8,     /* AdvanceGlyph out values */
    STK_ADV_OUT1        = 12,
    STK_ADV_OUT2        = 16
};

/* Menu navigation tables (rows of 16 bytes: four neighbours per cursor position). */
#define DECKEDIT_NAV_DEST_DIRTY  G_DECKEDIT_NAV_DEST_DIRTY
#define DECKEDIT_NAV_DEST_CLEAN  G_DECKEDIT_NAV_DEST_CLEAN
#define DECKEDIT_NAV_STATE_DIRTY G_DECKEDIT_NAV_STATE_DIRTY
#define DECKEDIT_NAV_STATE_CLEAN G_DECKEDIT_NAV_STATE_CLEAN

/* Sound effects. */
enum {
    SFX_CONFIRM         = 0x51424,
    SFX_BACK            = 0x51426,
    SFX_DENIED          = 0x51435
};

/** 8016E03C PSO3_SysAlloc_ThunkA (30 instructions). Lazily create the window's auxiliary position object. */
void port_SysAlloc_ThunkA(CPUState* ctx){u32 s=ctx->gpr[3],sp=port_frame_enter(ctx,0x20);if(!g_u32(ctx,s+MENULAYOUT_SCROLLBAR)){union{float f;u32 u;}a={(float)(g_f32(ctx,s+SCROLLBAR_HEIGHT)-C45(C45_F32_8_0))},b={C45(C45_F32_0_0_B)};g_w32(ctx,sp+8,a.u);g_w32(ctx,sp+12,b.u);u32 p=guest_call(ctx,PSO3_SysAlloc_8002C654,12);if(p)p=guest_call(ctx,PSO3_Object_InitAndClear8,p,sp+8);g_w32(ctx,s+MENULAYOUT_SCROLLBAR,p);g_w32(ctx,s+WINDOW_FLAGS,g_u32(ctx,s+WINDOW_FLAGS)|0x80);}port_frame_leave(ctx,0x20);}
/** 80285054 PSO3_TCDeckEditSubBase_Create (30 instructions). Allocate and forward constructor arguments, including the stack argument. */
void port_TCDeckEditSubBase_Create(CPUState* ctx){u32 a=ctx->gpr[3],b=ctx->gpr[4],c=ctx->gpr[5],d=ctx->gpr[6],e=ctx->gpr[7],f=ctx->gpr[8],sp=port_frame_enter(ctx,0x30),p=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x2570);if(p){g_w32(ctx,sp+8,f);p=guest_call(ctx,PSO3_TCDeckEditSubBase_Ctor,p,0,a,a,b,c,d,e);}port_frame_leave(ctx,0x30);ctx->gpr[3]=p;}
/** 8016626C PSO3_Kbd_GetLayoutKind_Thunk (31 instructions). Map keyboard layout codes to window layout indices. */
void port_Kbd_GetLayoutKind_Thunk(CPUState* ctx){if(g_u32(ctx,ctx->gpr[3]+0x64)&0x40){ctx->gpr[3]=3;return;}u32 k=guest_call(ctx,PSO3_Kbd_GetLayoutKind_8008D108,G_KBD_STATE)&255;ctx->gpr[3]=k==2?0:k==3?2:k==4?1:3;}
/** 8015FE78 PSO3_WEntry_SetOwnedStr_Thunk4 (31 instructions). Configure icons, owned text, color and entry payload. */
void port_WEntry_SetOwnedStr_Thunk4(CPUState* ctx){u32 s=ctx->gpr[3],a=ctx->gpr[4],b=ctx->gpr[5],col=ctx->gpr[6]&255,t=ctx->gpr[7],data=ctx->gpr[8];union{float f;u32 u;}v={C45(C45_F32_0_0_A)};g_w32(ctx,s+WENTRY_SCALE,v.u);g_w8(ctx,s+WENTRY_KIND,a);g_w8(ctx,s+WENTRY_ICON,b);g_w32(ctx,s+WENTRY_COLOR,col);g_w32(ctx,s+WENTRY_FIELD_30,-1);g_w32(ctx,s+WENTRY_TEXT,guest_call(ctx,PSO3_WEntry_SetOwnedStr,s,t,g_u32(ctx,s+WENTRY_TEXT),8,1));g_w32(ctx,s+WENTRY_COLOR1,-1);g_w32(ctx,s+WENTRY_DATA,data);g_w16(ctx,s+WENTRY_FLAGS,g_u16(ctx,s+WENTRY_FLAGS)|0x245);}
/** 80160088 PSO3_WEntry_SetOwnedStr_Thunk2 (32 instructions). Set standard icon text and reset optional text slots. */
void port_WEntry_SetOwnedStr_Thunk2(CPUState* ctx){u32 s=ctx->gpr[3],icon=ctx->gpr[4],text=ctx->gpr[5],data=ctx->gpr[6];union{float f;u32 u;}v={C45(C45_F32_NEG_18)};g_w32(ctx,s+WENTRY_SCALE,v.u);g_w8(ctx,s+WENTRY_KIND,0x35);g_w8(ctx,s+WENTRY_ICON,icon);g_w32(ctx,s+WENTRY_COLOR,-1);g_w32(ctx,s+WENTRY_FIELD_30,-1);g_w32(ctx,s+WENTRY_TEXT,guest_call(ctx,PSO3_WEntry_SetOwnedStr,s,text,g_u32(ctx,s+WENTRY_TEXT),8,1));g_w32(ctx,s+WENTRY_COLOR1,-1);g_w32(ctx,s+WENTRY_COLOR2,-1);g_w32(ctx,s+WENTRY_DATA,data);g_w16(ctx,s+WENTRY_FLAGS,g_u16(ctx,s+WENTRY_FLAGS)|0x45);}
/** 8016EA4C PSO3_TPairText_TestFlag4WithEntry (32 instructions). Find an enabled pair-text entry with the requested payload. */
void port_TPairText_TestFlag4WithEntry(CPUState* ctx){u32 s=ctx->gpr[3],key=ctx->gpr[4];for(s32 i=0;i<g_s16(ctx,s+WINDOW_MAX_ENTRIES);++i){u32 p=guest_call(ctx,PSO3_TWindowBase_GetEntry,s,i);if(p&&guest_call(ctx,PSO3_TPairText_TestFlag4,p)&&guest_call(ctx,PSO3_Object_Get1cC,p)==key){ctx->gpr[3]=g_u32(ctx,p+PAIRTEXT_VALUE);return;}}ctx->gpr[3]=0;}
static void set_fpr(CPUState* ctx,int r,double v){ctx->fpr[r]=v;ctx->ps1[r]=v;}
static void write_f32(CPUState* ctx,u32 at,double v){union{f32 f;u32 u;}x={(f32)v};g_w32(ctx,at,x.u);}
static f32 cv45(CPUState* ctx,u32 at,u32 low,u32 bias){union{u64 u;f64 d;}x={((u64)0x43300000u<<32)|low},b={((u64)g_u32(ctx,bias)<<32)|g_u32(ctx,bias+4)};g_w32(ctx,at,0x43300000);g_w32(ctx,at+4,low);return (f32)(x.d-b.d);}
static void play_sound(CPUState* ctx,u32 id){guest_call(ctx,PSO3_SE_Play_80130608,id,0,0,0);}
static void release45(CPUState* ctx,u32 at,u32 call){u32 p=g_u32(ctx,at);if(p){guest_call(ctx,call,p);g_w32(ctx,at,0);}}
static void notify45(CPUState* ctx,u32 object){guest_call(ctx,g_u32(ctx,g_u32(ctx,object+TOBJ_VTABLE)+VT_SLOT9),object);}
/** 80170B54 PSO3_MsgLog_PushLine (40 instructions). Allocate a message-log line, reclaiming old entries on allocation failure. The line is copied into a heap block whose pointer is stored in the sub-window heap table; if allocation fails, old table entries are freed one at a time until it succeeds. */
void port_MsgLog_PushLine(CPUState* ctx){u32 text=ctx->gpr[3],len=guest_call(ctx,SDK_strlen,text),slot=guest_call(ctx,PSO3_Heap_FreeTo_Thunk4,len),buf=guest_call(ctx,PSO3_Heap_AllocFrom_8009E8B4,g_u32(ctx,G_MSGLOG_HEAP),len+1);if(!buf){do{guest_call(ctx,PSO3_Heap_FreeTo_Thunk,0);buf=guest_call(ctx,PSO3_Heap_AllocFrom_8009E8B4,g_u32(ctx,G_MSGLOG_HEAP),len+1);}while(!buf);slot=guest_call(ctx,PSO3_Heap_FreeTo_Thunk4,buf);}u32 slot_addr=G_WIN_SUB_HEAP_TABLE+slot*4;g_w32(ctx,slot_addr,buf);guest_call(ctx,SDK_strncpy,buf,text,len);g_w8(ctx,g_u32(ctx,slot_addr)+len,0);ctx->gpr[3]=0;}
/** 80271A00 PSO3_TCShopDeckSequence_UpdateState (41 instructions). Dispatch the deck-shop sequence state, including virtual opening and closing handlers. The state handler is looked up in the jump table by state (0..10); states with a virtual handler call vtable slot 0x30 or 0x34 instead. */
void port_TCShopDeckSequence_UpdateState(CPUState* ctx){u32 s=ctx->gpr[3],state=g_u32(ctx,s+SHOPDECK_STATE);if(state>10)return;u32 target=g_u32(ctx,SHOPDECK_STATE_JUMPTAB+state*4),fn=0;switch(target){case 0x80271A30:fn=g_u32(ctx,g_u32(ctx,s+TOBJ_VTABLE)+VT_SLOT12);break;case 0x80271A44:fn=PSO3_TCShopDeckSequence_State1_CreateNpcWindow;break;case 0x80271A4C:fn=PSO3_TCShopDeckSequence_State3_HandleDeckChoice;break;case 0x80271A54:fn=PSO3_TCShopDeckSequence_State2_ShowYesNo;break;case 0x80271A5C:fn=PSO3_TCShopDeckSequence_State3_HandleYesNo;break;case 0x80271A64:fn=PSO3_TCShopDeckSequence_State4_RunDeckEditor;break;case 0x80271A6C:fn=PSO3_TCShopDeckSequence_State2_ShowDeckPrompt;break;case 0x80271A74:fn=PSO3_TCShopDeckSequence_State10_ShowCancelled;break;case 0x80271A7C:fn=PSO3_TCShopDeckSequence_State9_ShowGoodbye;break;case 0x80271A84:fn=g_u32(ctx,g_u32(ctx,s+TOBJ_VTABLE)+VT_SLOT13);break;}if(fn)guest_call(ctx,fn,s);}
/** 801605C4 PSO3_WEntry_SetOwnedStr (41 instructions). Release owned text and optionally duplicate its replacement. */
void port_WEntry_SetOwnedStr(CPUState* ctx){u32 s=ctx->gpr[3],text=ctx->gpr[4],old=ctx->gpr[5],mask=ctx->gpr[6],copy=ctx->gpr[7];if(old&&(g_u16(ctx,s+WENTRY_FLAGS)&mask)){g_w16(ctx,s+WENTRY_FLAGS,g_u16(ctx,s+WENTRY_FLAGS)&~mask);guest_call(ctx,PSO3_OperatorDelete_800A546C,old);}u32 p=text;if(text&&copy){u32 n=guest_call(ctx,PSO3_Str_Len256,text);p=guest_call(ctx,PSO3_OperatorNew_800A5494,n+1);guest_call(ctx,SDK_strncpy,p,text,n+1);g_w16(ctx,s+WENTRY_FLAGS,g_u16(ctx,s+WENTRY_FLAGS)|mask);}ctx->gpr[3]=p;}
/** 8027D374 PSO3_TCDeckEdit_PushStateWithFadeAlt (41 instructions). Finish a fade by selecting the return state and releasing deck graphics when requested. Lazily creates the fade object at +0x688; once it reports done, state 10 is pushed (and the deck graphics destroyed) when flag 16 is set in the flags word, otherwise state 13. */
void port_TCDeckEdit_PushStateWithFadeAlt(CPUState* ctx){u32 s=ctx->gpr[3];if(!g_u32(ctx,s+DECKEDIT_FADE_ALT)){u32 p=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x4C);if(p)p=guest_call(ctx,PSO3_TObj8047f230_Ctor,p,s);g_w32(ctx,s+DECKEDIT_FADE_ALT,p);guest_call(ctx,PSO3_UiFade_Start,p,0,g_u32(ctx,s+DECKEDIT_FADE_ARG));}if(!guest_call(ctx,PSO3_Field20_IsZero,g_u32(ctx,s+DECKEDIT_FADE_ALT))){if(g_u32(ctx,s+DECKEDIT_FLAGS)&16){guest_call(ctx,PSO3_PushState624,s,10);guest_call(ctx,PSO3_TCCAeObjDeck_Destroy,s);}else guest_call(ctx,PSO3_PushState624,s,13);}}
/** 802A2498 PSO3_OpponentRecords_CountValid (41 instructions). Count valid opponent cards filtered by the requested faction. Walks the 25 opponent records at +0x12E0; a record counts when its card-table entry has faction 0 or 1 and matches filter (0 = faction 0 only, 1 = faction 1 only, other = both). */
void port_OpponentRecords_CountValid(CPUState* ctx){u32 s=ctx->gpr[3],filter=ctx->gpr[4],n=0;for(u32 i=0;i<25;++i){u32 id=guest_call(ctx,PSO3_OpponentRecord_IsValid,s+BSTATS_OPP_RECORDS+i*OPP_RECORD_SIZE),p=guest_call(ctx,PSO3_CardTable_GetRecordById_8023D5C8,id);if(p){s32 kind=g_s8(ctx,p+CARDREC_KIND);if((kind==0||kind==1)&&!(filter==0&&kind==1)&&!(filter==1&&kind==0))++n;}}ctx->gpr[3]=n;}
/** 8015F840 PSO3_OperatorDelete_Thunk (42 instructions). Reset entry fields and release both strings according to ownership flags. */
void port_OperatorDelete_Thunk(CPUState* ctx){u32 s=ctx->gpr[3];g_w8(ctx,s+WENTRY_KIND,0x35);g_w8(ctx,s+WENTRY_ICON,0x35);for(u32 o=0x2C;o<=0x38;o+=4)g_w32(ctx,s+o,-1);g_w32(ctx,s+WENTRY_DATA,0);u32 p=g_u32(ctx,s+WENTRY_TEXT2);if(p&&(g_u16(ctx,s+WENTRY_FLAGS)&16))guest_call(ctx,PSO3_OperatorDelete_800A546C,p);g_w32(ctx,s+WENTRY_TEXT2,0);p=g_u32(ctx,s+WENTRY_TEXT);if(p&&(g_u16(ctx,s+WENTRY_FLAGS)&8))guest_call(ctx,PSO3_OperatorDelete_800A546C,p);g_w32(ctx,s+WENTRY_TEXT,0);g_w16(ctx,s+WENTRY_FLAGS,g_u16(ctx,s+WENTRY_FLAGS)&0xE402);}
/* TAdjustDeck fields (named in readability round 3). */
enum {
    ADJDECK_VALIDATE_OUT = 0x88,   /* 0x5E2-byte deck validation output buffer (cleared in ctor) */
};

/** 8030C074 PSO3_TAdjustDeck_Ctor (42 instructions). Initialize deck-adjustment storage and record arrays. Sets the vtable, clears the status and record count, then zeroes two embedded arrays (0x64 and 0x5E2 bytes). */
void port_TAdjustDeck_Ctor(CPUState* ctx){u32 s=ctx->gpr[3],parent=ctx->gpr[4],data=ctx->gpr[5];guest_call(ctx,PSO3_TObject_Ctor_80134A60,s,parent,data);g_w32(ctx,s+TOBJ_VTABLE,VTABLE_TAdjustDeck);g_w32(ctx,s,g_u32(ctx,G_CLASSNAME_PTR_TADJUSTDECK));g_w32(ctx,s+ADJDECK_STATE,0);g_w32(ctx,s+TOBJ_ARG,data);g_w32(ctx,s+ADJDECK_RECORD_COUNT,0);g_w32(ctx,s+ADJDECK_RESULT_FLAGS,0);g_w32(ctx,s+ADJDECK_WINDOW,0);g_w32(ctx,s+0x670,0);guest_call(ctx,SDK_memset,s+0x20,0,0x64);guest_call(ctx,SDK_memset,s+ADJDECK_VALIDATE_OUT,0,0x5E2);ctx->gpr[3]=s;}
/** 80160AA4 PSO3_TIconRow_Dtor (43 instructions). Release owned strings, destroy the base widget and optionally free storage. Layout matches a widget entry: owned strings at +0x24 / +0x28 are freed only when the matching ownership flag (8 / 16) in the u16 at +2 is set. */
void port_TIconRow_Dtor(CPUState* ctx){u32 s=ctx->gpr[3],del=ctx->gpr[4];if(s){g_w32(ctx,s+WIDGET_VTABLE,G_VTABLE_TICONROW);if(g_u32(ctx,s+WENTRY_TEXT2)&&(g_u16(ctx,s+WENTRY_FLAGS)&16)){g_w16(ctx,s+WENTRY_FLAGS,g_u16(ctx,s+WENTRY_FLAGS)&~16);guest_call(ctx,PSO3_OperatorDelete_800A546C,g_u32(ctx,s+WENTRY_TEXT2));}if(g_u32(ctx,s+WENTRY_TEXT)&&(g_u16(ctx,s+WENTRY_FLAGS)&8)){g_w16(ctx,s+WENTRY_FLAGS,g_u16(ctx,s+WENTRY_FLAGS)&~8);guest_call(ctx,PSO3_OperatorDelete_800A546C,g_u32(ctx,s+WENTRY_TEXT));}guest_call(ctx,PSO3_TUIWidgetBase2_Dtor,s,0);if((s16)del>0)guest_call(ctx,PSO3_SysFree_8002C634,s);}ctx->gpr[3]=s;}
/** 8027A29C PSO3_TCDeckEdit_OpenYesNoPopup (43 instructions). Open and prioritize the mode-specific deck confirmation popup. */
void port_TCDeckEdit_OpenYesNoPopup(CPUState* ctx){u32 text=ctx->gpr[3],slot=guest_call(ctx,PSO3_ReturnZero_80279a1c,text),p=guest_call(ctx,PSO3_TWindowMessageYesNo_Create,g_u32(ctx,G_TOBJECT_PARENT),slot);g_w32(ctx,G_DECKEDIT_YESNO_POPUP,p);if(p){int alt=g_u32(ctx,G_GAME_FONT_SINGLE_BYTE_OK)!=0;set_fpr(ctx,1,g_f32(ctx,alt?G_F32_YESNO_POPUP_WIDTH_WIDE:G_F32_YESNO_POPUP_WIDTH_NARROW));guest_call(ctx,PSO3_Popup_CreateYesNo0,p,text,alt?G_SCREEN_FIT_OFFSET_B:G_SCREEN_FIT_OFFSET_A);guest_call(ctx,PSO3_TWindowSub_SetMenuCursor,g_u32(ctx,G_DECKEDIT_YESNO_POPUP),1);set_fpr(ctx,1,C45(C45_F32_30200));guest_call(ctx,PSO3_TWindowBase_SetPriorityAndReinsertViaThunk,g_u32(ctx,G_DECKEDIT_YESNO_POPUP));}ctx->gpr[3]=g_u32(ctx,G_DECKEDIT_YESNO_POPUP);}
/** 802718B0 PSO3_TCShopDeckSequence_State2_ShowYesNo (43 instructions). Show the shop confirmation menu with player-count scaling. Prints text 0x27/0x49 through the virtual message slot, builds the yes/no menu at layout slot 0x2B and moves to state 3. */
void port_TCShopDeckSequence_State2_ShowYesNo(CPUState* ctx){u32 s=ctx->gpr[3],text=guest_call(ctx,PSO3_Text_GetString_8008DBDC,0x27,0x49);guest_call(ctx,g_u32(ctx,g_u32(ctx,s+TOBJ_VTABLE)+VT_SLOT7),s,text,1);u32 slot=guest_call(ctx,PSO3_TObjFieldBase_GetU16_1C_8000F0E0,g_u32(ctx,s+SHOPDECK_DATA))&65535,pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0x2B);g_w32(ctx,s+SHOPDECK_YESNO_WIN,guest_call(ctx,PSO3_TWindowMenu_CreateYesNo,pos,slot,0,0));guest_call(ctx,PSO3_Mode_GetScaleForPlayerCount,s);double scale=ctx->fpr[1];guest_call(ctx,PSO3_Mode_GetScaleForPlayerCount,s);set_fpr(ctx,2,scale);guest_call(ctx,PSO3_TWindow_SetXY64,g_u32(ctx,s+SHOPDECK_YESNO_WIN));guest_call(ctx,PSO3_TShopWindowBase_Set_20,s,3);}
/** 8027A84C PSO3_TCDeckEdit_RebuildMainScreen (44 instructions). Rebuild deck layers and clear cursor animation state. Resets the selection, builds the main layout and scroll bar, creates a layer for each of the 26 deck objects and the extra one, clears the two four-entry cursor arrays at +0x640 / +0x650 and enters state 7. */
void port_TCDeckEdit_RebuildMainScreen(CPUState* ctx){u32 s=ctx->gpr[3];guest_call(ctx,PSO3_TCDeckEdit_ResetSelection,s);guest_call(ctx,PSO3_TCDeckEdit_BuildMainLayout,s);guest_call(ctx,PSO3_TAeScrollBar_Create,s);for(u32 i=0;i<=25;++i){u32 p=g_u32(ctx,s+DECKEDIT_AE_OBJS+i*4);if(p)guest_call(ctx,PSO3_TCCAeObjDeck_CreateLayer,p,g_u32(ctx,s+DECKEDIT_ROOT_LAYER));}u32 p=g_u32(ctx,s+DECKEDIT_AE_OBJ_EXTRA);if(p)guest_call(ctx,PSO3_TCCAeObjDeck_CreateLayer,p,g_u32(ctx,s+DECKEDIT_ROOT_LAYER));for(u32 i=0;i<4;++i){g_w32(ctx,s+DECKEDIT_SEL_PREV_MODE+i*4,0);g_w32(ctx,s+DECKEDIT_SEL_MODE+i*4,0);}guest_call(ctx,PSO3_TCDeckEdit_SetState618,s,7);}
/** 801CAE88 PSO3_IdGroupTable_LookupCategory (48 instructions). Initialize category lengths and search all four ID groups. On first use the group lengths are copied from the constant table; result 5 means not found, and category 2 degrades to 1 while the flag at small-data -0x4A70 is clear. */
void port_IdGroupTable_LookupCategory(CPUState* ctx){u32 id=ctx->gpr[3],base=ID_GROUP_TABLE;if(!g_u8(ctx,G_ID_GROUP_TABLE_INIT)){for(u32 i=0;i<4;++i)g_w32(ctx,base+i*12+4,g_u32(ctx,GUEST_R2-0x4BF4+i*4));g_w8(ctx,G_ID_GROUP_TABLE_INIT,1);}u32 result=5;for(u32 i=0;i<4&&result==5;++i){u32 at=base+i*12,p=g_u32(ctx,at);s32 n=g_s32(ctx,at+4);for(s32 j=0;j<n;++j)if(g_u32(ctx,p+j*4)==id){result=g_u32(ctx,at+8);break;}}if(result==2&&!g_u32(ctx,G_TEXTTBL_MODE))result=1;ctx->gpr[3]=result;}
/** 8014D630 PSO3_StrBuf_ResetAndAppend (49 instructions). Reorder comma-separated fields through the shared string buffer. Splits the comma-separated text into parts and appends each part, via the stack buffer, to the shared string buffer; returns the buffer base. */
void port_StrBuf_ResetAndAppend(CPUState* ctx){u32 text=ctx->gpr[3],sp=port_frame_enter(ctx,0x30);guest_call(ctx,PSO3_StrBuf_Reset,text);u32 count=1;for(u32 p=text;g_u8(ctx,p);++p)if(g_u8(ctx,p)==',')++count;for(u32 i=0;i<count;++i){guest_call(ctx,PSO3_StrBuf_AppendComma);u32 p=guest_call(ctx,PSO3_Text_CountCommas,text,i,count),out=sp+STK_PART_BUF;while(g_u8(ctx,p)&&g_u8(ctx,p)!=',')g_w8(ctx,out++,g_u8(ctx,p++));g_w8(ctx,out,0);guest_call(ctx,PSO3_StrBuf_Append,sp+STK_PART_BUF);}u32 result=guest_call(ctx,PSO3_StrBuf_GetBase);port_frame_leave(ctx,0x30);ctx->gpr[3]=result;}
/** 8014D4C8 PSO3_CopyStruct_Thunk (49 instructions). Copy the fixed header, four strings and trailing word array. Fields are copied in the same word order as the original, including the four 17-byte text fields. */
void port_CopyStruct_Thunk(CPUState* ctx){u32 dst=ctx->gpr[3],src=ctx->gpr[4];g_w32(ctx,dst,g_u32(ctx,src));g_w32(ctx,dst+4,g_u32(ctx,src+4));for(u32 i=0;i<4;++i)guest_call(ctx,SDK___copy,dst+STRUCT_TEXT_SLOTS+i*STRUCT_TEXT_LEN,src+STRUCT_TEXT_SLOTS+i*STRUCT_TEXT_LEN,STRUCT_TEXT_LEN);u32 a=g_u32(ctx,src+0x4C),b=g_u32(ctx,src+0x50);g_w32(ctx,dst+0x4C,a);g_w32(ctx,dst+0x50,b);g_w32(ctx,dst+0x54,g_u32(ctx,src+0x54));for(u32 o=0x58;o<0xB8;o+=8){u32 x=g_u32(ctx,src+o),y=g_u32(ctx,src+o+4);g_w32(ctx,dst+o,x);g_w32(ctx,dst+o+4,y);}g_w32(ctx,dst+0xB8,g_u32(ctx,src+0xB8));ctx->gpr[3]=dst;}
/* TWindowKeyBoardHard owner fields (named in readability round 3). */
enum {
    OWNER_FLAGS = 0xB8,   /* u32 keyboard-owner flag bits (bit i = Flags10 thunk i) */
};

/** 80163C2C PSO3_GameData_TestAnyFlags10x4 (50 instructions). Refresh four game-data flag bits or apply the alternate-mode mask. */
void port_GameData_TestAnyFlags10x4(CPUState* ctx){u32 s=ctx->gpr[3];s32 mode=g_s32(ctx,G_GAME_FONT_SINGLE_BYTE_OK);if(mode==0){g_w32(ctx,s+OWNER_FLAGS,0);const u32 calls[]={PSO3_GameData_TestFlags10_ThunkA,PSO3_GameData_TestFlags10_ThunkB,PSO3_GameData_TestFlags10_ThunkC,PSO3_GameData_TestFlags10_ThunkD};for(u32 i=0;i<4;++i)if(guest_call(ctx,calls[i],g_u32(ctx,G_GAME_HUD_SEAT)))g_w32(ctx,s+OWNER_FLAGS,g_u32(ctx,s+OWNER_FLAGS)|(1u<<i));}else if(mode>0&&mode<5)g_w32(ctx,s+OWNER_FLAGS,6);}
/* TAeIconDeckInfo fields (named in readability round 3). */
enum {
    DECKINFO_FLAGS = 0x130,   /* u32 flags: bit 1 text dirty, bit 2 hidden */
    DECKINFO_GENERATION = 0x20,   /* s32 generation of the deck the cache was built from */
    DECKINFO_TYPE = 0x24,   /* s32 deck type 0/1 (selects active layer), -1 none */
    DECKINFO_TITLE = 0x28,   /* char[0x19] deck title buffer */
    DECKINFO_CARD_NAME = 0x41,   /* char[11] localized name of the first card */
    DECKINFO_COUNTS = 0x4C,   /* 18 digit-word fields, stride 8 (0x90 bytes) */
    DECKINFO_DATE = 0xDC,   /* char[16] formatted date text */
};

/** 8030F53C PSO3_TAeIconDeckInfo_Ctor (50 instructions). Initialize deck-info icons, caches and layer references. Sets the vtable, the layer pointers (+0xEC..+0xF8) and the ready flag to zero, and clears the text / cache blocks. */
void port_TAeIconDeckInfo_Ctor(CPUState* ctx){u32 s=ctx->gpr[3],parent=ctx->gpr[4],data=ctx->gpr[5];guest_call(ctx,PSO3_TObject_Ctor_80134A60,s,parent,data);g_w32(ctx,s+TOBJ_VTABLE,VTABLE_TAeIconDeckInfo);g_w32(ctx,s,g_u32(ctx,G_CLASSNAME_PTR_TAEICONDECKINFO));g_w32(ctx,s+DECKINFO_FLAGS,0);g_w32(ctx,s+DECKINFO_GENERATION,-1);g_w32(ctx,s+AEICON_LAYERS_READY,0);g_w32(ctx,s+TOBJ_ARG,data);g_w32(ctx,s+DECKINFO_TYPE,-1);guest_call(ctx,SDK_memset,s+DECKINFO_TITLE,0,0x19);guest_call(ctx,SDK_memset,s+DECKINFO_CARD_NAME,0,11);guest_call(ctx,SDK_memset,s+DECKINFO_COUNTS,0,0x90);guest_call(ctx,SDK_memset,s+DECKINFO_DATE,0,16);guest_call(ctx,SDK_memset,s+0xFC,0,0x30);g_w32(ctx,s+AEICON_PACKAGE,0);g_w32(ctx,s+AEICON_LAYER_25,0);g_w32(ctx,s+AEICON_LAYER_12,0);g_w32(ctx,s+AEICON_LAYER_0,0);ctx->gpr[3]=s;}
/** 80182A04 PSO3_Widget_SetByte18AndRefreshAspect (36 instructions). Initialize text positioning and aspect-dependent spacing. */
void port_Widget_SetByte18AndRefreshAspect(CPUState* ctx){u32 s=ctx->gpr[3],pos=ctx->gpr[4],text=ctx->gpr[5],v=ctx->gpr[6],aspect=ctx->gpr[7];g_w32(ctx,s+TW_TEXT_X,g_u32(ctx,pos));g_w32(ctx,s+TW_TEXT_Y,g_u32(ctx,pos+4));guest_call(ctx,PSO3_Font_MeasureWidth_Thunk,s,text);g_w8(ctx,s+0x19,0);write_f32(ctx,s+TW_SCALE,C45(C45_F32_0_0_C));guest_call(ctx,PSO3_Widget_SetByte18AndRefresh,s,v);guest_call(ctx,PSO3_Video_GetAspectScale,aspect);write_f32(ctx,s+TW_MAX_WIDTH,ctx->fpr[1]);if(g_f32(ctx,s+TW_MAX_WIDTH)<=C45(C45_F32_0_0_C))write_f32(ctx,s+TW_SCALE,C45(C45_F32_100000));ctx->gpr[3]=s;}
/** 80163A54 PSO3_TextBox_AdvanceGlyph_Thunk2 (37 instructions). Count glyph lines and apply the window's padding policy. Feeds every glyph of the text to AdvanceGlyph until it asks to stop, returns count + 1 (+2 more unless flag 16 is set). */
void port_TextBox_AdvanceGlyph_Thunk2(CPUState* ctx){u32 s=ctx->gpr[3],sp=port_frame_enter(ctx,0x20),glyphs=g_u32(ctx,s+TEXTBOX_TEXT);g_w32(ctx,sp+STK_ADV_OUT0,0);g_w32(ctx,sp+STK_ADV_OUT1,0);g_w32(ctx,sp+STK_ADV_OUT2,0);while(g_u16(ctx,glyphs)){u32 glyph=g_u16(ctx,glyphs);glyphs+=2;if(guest_call(ctx,PSO3_TextBox_AdvanceGlyph,s+TEXTBOX_TEXT,glyph,sp+STK_ADV_OUT2,sp+STK_ADV_OUT1,sp+STK_ADV_OUT0))break;}u32 n=g_u32(ctx,sp+STK_ADV_OUT0)+1;g_w32(ctx,sp+STK_ADV_OUT0,n);if(!(g_u32(ctx,s+TEXTBOX_FLAGS)&16)){n+=2;g_w32(ctx,sp+STK_ADV_OUT0,n);}port_frame_leave(ctx,0x20);ctx->gpr[3]=n;}
/* TPairText fields (named in readability round 3). */
enum {
    PAIRTEXT_TEXT_A = 0x20,   /* owned text string pointer (first text) */
};

/** 801624F0 PSO3_Str_CopyAlloc256Alt (38 instructions). Replace owned text and duplicate the secondary string. */
void port_Str_CopyAlloc256Alt(CPUState* ctx){u32 s=ctx->gpr[3],text=ctx->gpr[4],other=ctx->gpr[5],data=ctx->gpr[6];guest_call(ctx,PSO3_OperatorDelete_800A546C,g_u32(ctx,s+PAIRTEXT_TEXT_A));g_w32(ctx,s+PAIRTEXT_TEXT_A,0);if(text){u32 n=guest_call(ctx,PSO3_Str_Len256,text);g_w32(ctx,s+PAIRTEXT_TEXT_A,guest_call(ctx,PSO3_OperatorNew_800A5494,n+1));guest_call(ctx,SDK_strncpy,g_u32(ctx,s+PAIRTEXT_TEXT_A),text,n+1);}g_w32(ctx,s+WENTRY_DATA,data);write_f32(ctx,s+WENTRY_SCALE,C45(C45_F32_0_0_E));g_w16(ctx,s+2,g_u16(ctx,s+WENTRY_FLAGS)|5);guest_call(ctx,PSO3_Str_DuplicateWithAlloc,s,other);}
/** 801307C4 PSO3_DistXZSqToSqrt (39 instructions). Convert player distance to a clamped signed attenuation value. */
void port_DistXZSqToSqrt(CPUState* ctx){
 u32 s=ctx->gpr[3],sp=port_frame_enter(ctx,16);
 if(!s||!g_u32(ctx,G_GAME_CAMERA_OBJ)){ctx->gpr[3]=0;goto done_distance;}
 guest_call(ctx,PSO3_Vec3_DistXZSq_b,s,G_LISTENER_POS);
 if(ctx->fpr[1]>=C45(C45_DIST_MAX_SQ)){ctx->gpr[3]=(u32)-256;goto done_distance;}
 guest_call(ctx,PSO3_sqrtf_80015100);
 float sub=(float)((float)ctx->fpr[1]-C45(C45_DIST_OFFSET)),v=(float)(sub/C45(C45_DIST_RANGE)),lo=C45(C45_F32_0_0_F);
 if(!(v<=lo))lo=v;
 float out=-(float)(C45(C45_DIST_SCALE)*lo);u64 bits;
 if(!ppc_fctiw(ctx,out,true,&bits))port_branch("distance attenuation conversion refused");
 g_w32(ctx,sp+8,(u32)(bits>>32));g_w32(ctx,sp+12,(u32)bits);ctx->gpr[3]=(u32)bits;
 done_distance:port_frame_leave(ctx,16);
}
/** 801C8810 PSO3_TextTable_GetFormatStyle (39 instructions). Classify card IDs for text formatting. Result: 0 for card 0x2E4, 1 / 2 for the two id ranges, 3 / 4 / 5 for cards 0x4F3 / 0x635 / 0x650, otherwise 7. */
void port_TextTable_GetFormatStyle(CPUState* ctx){u32 id=ctx->gpr[3];if((s16)id==0x2E4){ctx->gpr[3]=0;return;}if(guest_call(ctx,PSO3_Card_IsIdRange300,id)){ctx->gpr[3]=1;return;}if(guest_call(ctx,PSO3_Card_IsIdRange45d,id)){ctx->gpr[3]=2;return;}ctx->gpr[3]=(s16)id==0x4F3?3:(s16)id==0x635?4:(s16)id==0x650?5:7;}
/** 80271BA0 PSO3_TCShopDeckSequence_Ctor (39 instructions). Initialize deck-shop state and send its opening notification. Marks the NPC's area as visited in the per-area flag table. */
void port_TCShopDeckSequence_Ctor(CPUState* ctx){u32 s=ctx->gpr[3],parent=ctx->gpr[4],data=ctx->gpr[5],sp=port_frame_enter(ctx,0x30);guest_call(ctx,PSO3_TShopSequence_Ctor,s,parent,data);g_w32(ctx,s+TOBJ_VTABLE,VTABLE_TCShopDeckSequence);g_w32(ctx,s,g_u32(ctx,G_CLASSNAME_TCSHOPDECKSEQUENCE));g_w32(ctx,s+SHOPDECK_STATE,0);g_w32(ctx,s+SHOPDECK_DATA,data);g_w32(ctx,s+SHOPDECK_WINDOW_A,0);g_w32(ctx,s+SHOPDECK_YESNO_WIN,0);g_w32(ctx,s+SHOPDECK_CHILD,0);g_w32(ctx,s+SHOPDECK_EDITOR,0);g_w32(ctx,s+SHOPDECK_DECK_MENU,0);u32 area=guest_call(ctx,PSO3_TShopSequence_GetNpcAreaId,s);g_w32(ctx,SHOPDECK_AREA_FLAGS+area*4,1);guest_call(ctx,PSO3_GetGlobalByte6CC8ViaThunk,sp+8);g_w8(ctx,sp+16,1);guest_call(ctx,PSO3_Net_PrepareAndSend,sp+8);port_frame_leave(ctx,0x30);ctx->gpr[3]=s;}
/** 802A2108 PSO3_CardCount_Remove (39 instructions). Remove a card, updating linked key cards and group totals. Ids outside 1..CARD_ID_MAX return 0; key cards are unlinked and recounted, ordinary cards just lose one copy; returns 1. */
void port_CardCount_Remove(CPUState* ctx){u32 s=ctx->gpr[3],id=ctx->gpr[4];s32 n=(s16)id;if(n<1||n>CARD_ID_MAX){ctx->gpr[3]=0;return;}u32 at=s+n+CARDCOUNT_BASE;if(g_u8(ctx,at)){if(guest_call(ctx,PSO3_IsKeyCard,id)){guest_call(ctx,PSO3_KeyCard_Unlink,s,id);guest_call(ctx,PSO3_KeyCard_Recount,s,id);}else g_w8(ctx,at,g_u8(ctx,at)-1);}guest_call(ctx,PSO3_CardInventory_RecomputeGroupTotals,s);ctx->gpr[3]=1;}
/** 8030B780 PSO3_BattleStats_InitOpponentRecordsThunk (39 instructions). Compact valid opponent records into battle statistics. Without battle stats the status is set to 4; otherwise records whose id is not -1 are copied one after another into the record array. */
void port_BattleStats_InitOpponentRecordsThunk(CPUState* ctx){u32 s=ctx->gpr[3],src=ctx->gpr[4],stats=guest_call(ctx,PSO3_GetBattleStats,g_u32(ctx,s+TOBJ_ARG));if(!stats){g_w32(ctx,s+ADJDECK_STATE,4);return;}guest_call(ctx,PSO3_BattleStats_InitOpponentRecords,stats);u32 dst=stats+BSTATS_OPP_RECORDS;for(s32 i=0;i<g_s32(ctx,s+ADJDECK_RECORD_COUNT);++i,src+=OPP_RECORD_SIZE){if((s16)guest_call(ctx,PSO3_OpponentRecord_IsValid,src)!=-1){guest_call(ctx,PSO3_Struct84_Copy,dst,src);dst+=0x84;}}}
/** 801C2778 PSO3_Vec2_Copy_Thunk12 (31 instructions). Position the widget with negative-coordinate anchoring. */
void port_Vec2_Copy_Thunk12(CPUState* ctx){u32 s=ctx->gpr[3],v=ctx->gpr[4];guest_call(ctx,PSO3_Vec2_Copy_8002AE98,s+RECT_X,s+RNGOBJ_OUT_70);g_w32(ctx,s+WIN_STEPS,v);if(!(g_f32(ctx,s+RNGOBJ_OUT_70)>=C45(C45_F32_0_0_D)))write_f32(ctx,s+RECT_X,g_f32(ctx,s+RECT_X)-g_f32(ctx,s+RECT_W));if(!(g_f32(ctx,s+RNGOBJ_OUT_74)>=C45(C45_F32_0_0_D)))write_f32(ctx,s+RECT_Y,g_f32(ctx,s+RECT_Y)-g_f32(ctx,s+RECT_H));}
/** 801762E8 PSO3_Popup_CreateYesNoWithLayout (31 instructions). Create the layout-specific confirmation popup. */
void port_Popup_CreateYesNoWithLayout(CPUState* ctx){u32 s=ctx->gpr[3],p=guest_call(ctx,PSO3_TWindowMessageYesNo_Create,s,g_u32(ctx,s+POPUP_PLAYER)),pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0x9E),text=guest_call(ctx,PSO3_Text_GetGroup2,0x121);set_fpr(ctx,1,C45(C45_F32_213));guest_call(ctx,PSO3_Popup_CreateYesNo0,p,text,pos);guest_call(ctx,PSO3_TWindowSub_SetMenuCursor,p,1);guest_call(ctx,PSO3_WindowRef_SetFlag10,p);guest_call(ctx,PSO3_TWindowSub_SetBothFlag19,p);ctx->gpr[3]=p;}
/** 80271768 PSO3_TCShopDeckSequence_State2_ShowDeckPrompt (31 instructions). Request deck selection or finish when no selection window is available. Text 0x27/0x48 is shown and the sequence moves to state 4, or state 8 when no deck menu can be opened. */
void port_TCShopDeckSequence_State2_ShowDeckPrompt(CPUState* ctx){u32 s=ctx->gpr[3];if(!guest_call(ctx,PSO3_TCShopDeckSequence_OpenDeckSelectMenu,s+SHOPDECK_DECK_MENU)){guest_call(ctx,PSO3_TShopWindowBase_Set_20,s,8);return;}u32 t=guest_call(ctx,PSO3_Text_GetString_8008DBDC,0x27,0x48);guest_call(ctx,g_u32(ctx,g_u32(ctx,s+TOBJ_VTABLE)+VT_SLOT7),s,t,1);guest_call(ctx,PSO3_TShopWindowBase_Set_20,s,4);}
/** 8014CADC PSO3_Rng_NextLCG_Thunk (32 instructions). Update random offsets while retaining all three generator advances. */
void port_Rng_NextLCG_Thunk(CPUState* ctx){u32 s=ctx->gpr[3];if(g_u32(ctx,s+RNGOBJ_FLAGS)&0x80){u32 r=guest_call(ctx,PSO3_Rng_NextLCG,g_u32(ctx,s));g_w32(ctx,s+RNGOBJ_OUT_70,((r>>16)&0x3FFF)-0x2000);guest_call(ctx,PSO3_Rng_NextLCG,g_u32(ctx,s));g_w32(ctx,s+RNGOBJ_OUT_74,0);r=guest_call(ctx,PSO3_Rng_NextLCG,g_u32(ctx,s));if((r&63)<32)g_w32(ctx,s+RNGOBJ_OUT_74,0-g_u32(ctx,s+RNGOBJ_OUT_74));}}
/** 80283C78 PSO3_TCDeckEdit_PushModeWithFade (32 instructions). Lazily start a fade and push mode ten when it completes. Same fade creation as PushStateWithFadeAlt but with its own object slot; mode 10 is pushed once the fade is done. */
void port_TCDeckEdit_PushModeWithFade(CPUState* ctx){u32 s=ctx->gpr[3];if(!g_u32(ctx,s+DECKEDIT_FADE_MODE_OBJ)){u32 p=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x4C);if(p)p=guest_call(ctx,PSO3_TObj8047f230_Ctor,p,s);g_w32(ctx,s+DECKEDIT_FADE_MODE_OBJ,p);guest_call(ctx,PSO3_UiFade_Start,p,0,g_u32(ctx,s+DECKEDIT_FADE_MODE_ARG));}if(!guest_call(ctx,PSO3_Field20_IsZero,g_u32(ctx,s+DECKEDIT_FADE_MODE_OBJ)))guest_call(ctx,PSO3_TCDeckEdit_PushMode,s,10);}
/** 80281900 PSO3_TCDeckEdit_GetCurrentEntry_Thunk (32 instructions). Adjust the selected card and total counts for valid card IDs. If an entry is current and its id is 0..CARD_ID_MAX, delta is added to that card's count and to the running total. */
void port_TCDeckEdit_GetCurrentEntry_Thunk(CPUState* ctx){u32 s=ctx->gpr[3],delta=ctx->gpr[4],sp=port_frame_enter(ctx,0x20);g_w32(ctx,sp+STK_ENTRY_PTR,0);if(guest_call(ctx,PSO3_TCDeckEdit_GetCurrentEntry,s,sp+STK_ENTRY_PTR)){s32 id=guest_call(ctx,PSO3_Object_GetSignedHalf1cB,g_u32(ctx,sp+STK_ENTRY_PTR));if(id>=0&&id<=CARD_ID_MAX){u32 a=s+DECKEDIT_CARD_COUNTS+id*4;g_w32(ctx,a,g_u32(ctx,a)+delta);g_w32(ctx,s+DECKEDIT_TOTAL_COUNT,g_u32(ctx,s+DECKEDIT_TOTAL_COUNT)+delta);}}port_frame_leave(ctx,0x20);}
/** 80151A0C PSO3_Object_ProcessAsyncResult (33 instructions). Convert completed asynchronous results into object flags. */
void port_Object_ProcessAsyncResult(CPUState* ctx){u32 s=ctx->gpr[3],p=g_u32(ctx,s+0x34);if(!p){ctx->gpr[3]=0;return;}u32 state=guest_call(ctx,PSO3_Object_MapStateA8,p);if(state==2){guest_call(ctx,PSO3_Object_Set1eBit5,s);ctx->gpr[3]=1;}else if(state==1){guest_call(ctx,PSO3_Object_Set1eBit4,s);ctx->gpr[3]=1;}else ctx->gpr[3]=0;}
/** 8030F470 PSO3_TAeIconDeckInfo_TryCreateLayers (34 instructions). Create the language package and its layers once loading is ready. The package is chosen by the language flag in +0x1C. */
void port_TAeIconDeckInfo_TryCreateLayers(CPUState* ctx){u32 s=ctx->gpr[3];if(!g_u32(ctx,s+AEICON_PACKAGE))g_w32(ctx,s+AEICON_PACKAGE,guest_call(ctx,PSO3_AePackage_CreateForLang,s,g_u32(ctx,SMALL_DATA(g_u32(ctx,s+TOBJ_ARG)?-0x650C:-0x6510)),0,5));u32 p=g_u32(ctx,s+AEICON_PACKAGE);if(p&&guest_call(ctx,PSO3_Field28_Bit1_8024F884,p)){guest_call(ctx,PSO3_TAeLayer_CreateWithFlags20,s);g_w32(ctx,s+AEICON_LAYERS_READY,1);}}
/** 8014EDD4 PSO3_Geometry_AabbOverlaps2 (35 instructions). Test strict overlap against a two-dimensional widget rectangle. Strict overlap on both axes; note the x test compares against +0x44 and the y test against +0x38, exactly as the original does. */
void port_Geometry_AabbOverlaps2(CPUState* ctx){u32 s=ctx->gpr[3],point=ctx->gpr[4],size=ctx->gpr[5];float x=g_f32(ctx,point),y=g_f32(ctx,point+4);ctx->gpr[3]=!(x>=(float)(g_f32(ctx,s+RECT_X)+g_f32(ctx,s+RECT_W)))&&!((float)(x+g_f32(ctx,size))<=g_f32(ctx,s+RECT_LIMIT))&&!(y>=(float)(g_f32(ctx,s+RECT_Y)+g_f32(ctx,s+RECT_H)))&&!((float)(y+g_f32(ctx,size+4))<=g_f32(ctx,s+RECT_Y));}
/** 80271648 PSO3_TCShopDeckSequence_State4_RunDeckEditor (35 instructions). Create the selected deck editor and close it on completion. Deck ids come from the table indexed by the current menu entry; state 8 follows once the editor reports bit 0 of +0x63C. */
void port_TCShopDeckSequence_State4_RunDeckEditor(CPUState* ctx){u32 s=ctx->gpr[3];if(!g_u32(ctx,s+SHOPDECK_EDITOR)){u32 choice=guest_call(ctx,PSO3_Window_GetCurrentEntry,g_u32(ctx,s+SHOPDECK_DECK_MENU));g_w32(ctx,s+SHOPDECK_EDITOR,guest_call(ctx,PSO3_TCShopDeckSequence_CreateDeckEditor,s,g_u32(ctx,SHOPDECK_DECK_IDS+choice*4)));}if(guest_call(ctx,PSO3_Object_Get63cBit0,g_u32(ctx,s+SHOPDECK_EDITOR))){guest_call(ctx,PSO3_TShopWindowBase_Set_20,s,8);release45(ctx,s+SHOPDECK_EDITOR,PSO3_UIObject_MarkForDelete_80017B74);}}
/* TAeLayer fields (named in readability round 3). */
enum {
    AELAYER_ELEM = 0x1C,   /* embedded layout element (flags set on it) */
};

/** 8030F2D8 PSO3_TAeLayer_CreateWithFlags20 (35 instructions). Create three deck-info layers and mark the first two. */
void port_TAeLayer_CreateWithFlags20(CPUState* ctx){u32 s=ctx->gpr[3],p=guest_call(ctx,PSO3_TAeLayer_Create,g_u32(ctx,s+AEICON_PACKAGE),12,16);g_w32(ctx,s+AEICON_LAYER_12,p);if(p)guest_call(ctx,PSO3_CardObjFlags_Set20_8024F244,p+AELAYER_ELEM);p=guest_call(ctx,PSO3_TAeLayer_Create,g_u32(ctx,s+AEICON_PACKAGE),0,16);g_w32(ctx,s+AEICON_LAYER_0,p);if(p)guest_call(ctx,PSO3_CardObjFlags_Set20_8024F244,p+AELAYER_ELEM);g_w32(ctx,s+AEICON_LAYER_25,guest_call(ctx,PSO3_TAeLayer_Create,g_u32(ctx,s+AEICON_PACKAGE),25,16));}
/** 8017625C PSO3_Popup_CreateYesNoB (35 instructions). Build the alternate confirmation popup with both prompt strings. */
void port_Popup_CreateYesNoB(CPUState* ctx){u32 s=ctx->gpr[3],p=guest_call(ctx,PSO3_TWindowMessageYesNo_Create,s,g_u32(ctx,s+POPUP_PLAYER)),pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0x9F),yes=guest_call(ctx,PSO3_Text_GetGroup2,0x125),text=guest_call(ctx,PSO3_Text_GetGroup2,0x4F);set_fpr(ctx,1,C45(C45_F32_213));guest_call(ctx,PSO3_Popup_CreateWithYesNo,p,text,yes,pos);guest_call(ctx,PSO3_TWindowSub_SetMenuCursor,p,1);guest_call(ctx,PSO3_WindowRef_SetFlag10,p);guest_call(ctx,PSO3_TWindowSub_SetBothFlag19,p);ctx->gpr[3]=p;}
/** 8017A2DC PSO3_TOptionRumble_Dtor (35 instructions). Close both rumble option windows and destroy the object. Closes the windows in +0x2C then +0x28 order before the base destructor runs. */
void port_TOptionRumble_Dtor(CPUState* ctx){u32 s=ctx->gpr[3],del=ctx->gpr[4];if(s){g_w32(ctx,s+TOBJ_VTABLE,0x8045C360);release45(ctx,s+OPTRUMBLE_WIN_B,PSO3_Window_Close);release45(ctx,s+OPTRUMBLE_WIN_A,PSO3_Window_Close);guest_call(ctx,PSO3_TObject_Dtor,s,0);if((s16)del>0)guest_call(ctx,PSO3_Heap_Free,s);}ctx->gpr[3]=s;}
/** 8027B184 PSO3_BattleStats_ScrambleAndGetCardCount (35 instructions). Snapshot every card count while preserving battle-stat scrambling. The stats are unscrambled while the counts are read and scrambled again afterwards. */
void port_BattleStats_ScrambleAndGetCardCount(CPUState* ctx){u32 s=ctx->gpr[3];g_w32(ctx,s+BSTATS_COUNTS_COPY,guest_call(ctx,PSO3_OperatorNew_800A5494,(CARD_ID_MAX+1)*4));guest_call(ctx,SDK_memset,g_u32(ctx,s+BSTATS_COUNTS_COPY),0,4);u32 stats=guest_call(ctx,PSO3_GetBattleStats,g_u32(ctx,s+BSTATS_OWNER_ID));if(stats){guest_call(ctx,PSO3_BattleStats_Unscramble,stats);for(u32 i=0;i<=CARD_ID_MAX;++i){u32 n=guest_call(ctx,PSO3_CardCount_Get,stats,i);g_w32(ctx,g_u32(ctx,s+BSTATS_COUNTS_COPY)+i*4,n);}guest_call(ctx,PSO3_BattleStats_Scramble,stats);}}
/** 80304568 PSO3_TWindowDeleteCardCtrl_Update (239 instructions). Drive card deletion through selection, quantity, confirmation and empty-collection states. */
void port_TWindowDeleteCardCtrl_Update(CPUState* ctx){
 u32 self=ctx->gpr[3],slot=guest_call(ctx,PSO3_Chat_ResolveSenderId,g_u32(ctx,self+DELCARD_PLAYER));
 /* State byte: 0-1 build the card list, 2 browse, 3 cancel, 4 choose quantity, 5-7 quantity input, 8-10 confirm delete, 11-13 no-cards message. */
 switch(g_u8(ctx,self+DELCARD_STATE)){
 /* States 0-1: create the card list and help card windows. */
 case 0:case 1:
  if(!g_u32(ctx,self+DELCARD_LIST_WIN))g_w32(ctx,self+DELCARD_LIST_WIN,guest_call(ctx,PSO3_TWindowDeleteCardCtrl_CreateCardList,self));
  if(!g_u32(ctx,self+DELCARD_HELP_WIN))g_w32(ctx,self+DELCARD_HELP_WIN,guest_call(ctx,PSO3_TWindowDeleteCardCtrl_CreateHelpCard,self));
  guest_call(ctx,PSO3_TWindowBase_ClearFlag2,g_u32(ctx,self+DELCARD_LIST_WIN));g_w8(ctx,self+DELCARD_STATE,2);
  /* Creation and first input processing occur in the same update. */
 /* State 2: keep the help card in sync with the highlighted card; confirm picks it, cancel leaves. */
 case 2:{
  u32 id=guest_call(ctx,PSO3_TWindow_SelectedEntryArg,g_u32(ctx,self+DELCARD_LIST_WIN));guest_call(ctx,PSO3_TWindowDeleteCardCtrl_UpdateHelpCardIfChanged,self,(u32)(s32)(s16)id);
  if(guest_call(ctx,PSO3_TWindowBase_GetFlag4_b,g_u32(ctx,self+DELCARD_LIST_WIN)))g_w8(ctx,self+DELCARD_STATE,3);
  else if(guest_call(ctx,PSO3_Field74_Bit1,g_u32(ctx,self+DELCARD_LIST_WIN))){g_w16(ctx,self+DELCARD_CARD_ID,guest_call(ctx,PSO3_TWindow_SelectedEntryArg,g_u32(ctx,self+DELCARD_LIST_WIN)));g_w8(ctx,self+DELCARD_STATE,4);}break;
 }
 /* State 3: cancelled; close the windows and finish. */
 case 3:release45(ctx,self+DELCARD_HELP_WIN,PSO3_UIObject_MarkForDelete_Thunk);release45(ctx,self+DELCARD_LIST_WIN,PSO3_Window_Close);g_w8(ctx,self+DELCARD_STATE,14);break;
 /* State 4: card picked; work out how many copies can be deleted. */
 case 4:{
  release45(ctx,self+DELCARD_HELP_WIN,PSO3_UIObject_MarkForDelete_Thunk);s32 id=(s16)guest_call(ctx,PSO3_TWindow_SelectedEntryArg,g_u32(ctx,self+DELCARD_LIST_WIN));
  u32 n=guest_call(ctx,PSO3_Object_GetField4OfMatch,self+DELCARD_COUNTS,(u32)id);
  if(guest_call(ctx,PSO3_TWindowDeleteCardCtrl_AlwaysZero,self,(u32)id)){--n;if((s32)n<=0){g_w8(ctx,self+DELCARD_STATE,11);break;}}
  if((s32)n<=1){g_w32(ctx,self+DELCARD_QTY,1);g_w8(ctx,self+DELCARD_STATE,8);break;}
  if(!g_u32(ctx,self+DELCARD_QTY_WIN))g_w32(ctx,self+DELCARD_QTY_WIN,guest_call(ctx,PSO3_TWindowDeleteCardCtrl_CreateQuantityInput,self,n,99));g_w8(ctx,self+DELCARD_STATE,5);
 }
 /* State 5: quantity input running. */
 case 5:
  if(guest_call(ctx,PSO3_Object_Get64HalfBit1B,g_u32(ctx,self+DELCARD_QTY_WIN)))g_w8(ctx,self+DELCARD_STATE,6);
  if(guest_call(ctx,PSO3_Object_Get64HalfBit0,g_u32(ctx,self+DELCARD_QTY_WIN))){g_w32(ctx,self+DELCARD_QTY,guest_call(ctx,PSO3_Object_Get70B,g_u32(ctx,self+DELCARD_QTY_WIN)));g_w8(ctx,self+DELCARD_STATE,8);}break;
 /* States 6-7: quantity input cancelled. */
 case 6:release45(ctx,self+DELCARD_QTY_WIN,PSO3_Window_Close);g_w8(ctx,self+DELCARD_STATE,1);break;
 case 7:release45(ctx,self+DELCARD_QTY_WIN,PSO3_Window_Close);g_w8(ctx,self+DELCARD_STATE,14);break;
 /* State 8: ask for delete confirmation. */
 case 8:
  release45(ctx,self+DELCARD_QTY_WIN,PSO3_Window_Close);if(!g_u32(ctx,self+DELCARD_MSG_WIN))g_w32(ctx,self+DELCARD_MSG_WIN,guest_call(ctx,PSO3_TWindowDeleteCardCtrl_CreateConfirmDeleteMessage,self));g_w8(ctx,self+DELCARD_STATE,9);
 /* State 9: wait for the answer; yes removes the cards. */
 case 9:
  if(guest_call(ctx,PSO3_WindowRef_GetFlag4,g_u32(ctx,self+DELCARD_MSG_WIN)))g_w8(ctx,self+DELCARD_STATE,10);
  else if(guest_call(ctx,PSO3_WindowRef_GetFlag2,g_u32(ctx,self+DELCARD_MSG_WIN))){
   if(!guest_call(ctx,PSO3_WindowRef_GetCurrentEntry,g_u32(ctx,self+DELCARD_MSG_WIN)))guest_call(ctx,PSO3_TWindowDeleteCardCtrl_RemoveCardsFromCollection,self,(u32)g_s16(ctx,self+DELCARD_CARD_ID),g_u32(ctx,self+DELCARD_QTY));
   g_w8(ctx,self+DELCARD_STATE,10);
  }break;
 /* State 10: close the confirmation. */
 case 10:release45(ctx,self+DELCARD_MSG_WIN,PSO3_UIObject_DeleteWrap);g_w8(ctx,self+DELCARD_STATE,1);break;
 /* States 11-13: collection is empty, show the message until a button is pressed. */
 case 11:if(!g_u32(ctx,self+DELCARD_MSG_WIN))g_w32(ctx,self+DELCARD_MSG_WIN,guest_call(ctx,PSO3_TWindowDeleteCardCtrl_CreateNoCardsMessage,self));g_w8(ctx,self+DELCARD_STATE,12);
 case 12:if(guest_call(ctx,PSO3_Pad_IsPressed,G_PAD_STATE+slot*0x50,2)||guest_call(ctx,PSO3_Pad_IsPressedWithStick,G_PAD_RECORD_COPY,2)){play_sound(ctx,SFX_BACK);g_w8(ctx,self+DELCARD_STATE,13);}break;
 case 13:release45(ctx,self+DELCARD_MSG_WIN,PSO3_UIObject_DeleteWrap);g_w8(ctx,self+DELCARD_STATE,1);break;
 }
}
/** 80230D80 PSO3_Board_BuildRangeMask (244 instructions). Expand packed card ranges into a rotated nine-by-nine mask with optional board-boundary clipping. */
void port_Board_BuildRangeMask(CPUState* ctx){
 u32 out=ctx->gpr[3],id=ctx->gpr[4],origin=ctx->gpr[5],bounds=ctx->gpr[6],sp=port_frame_enter(ctx,0x70);
 /* Start from an empty 9x9 mask. */
 guest_call(ctx,SDK_memset,out,0,RANGE_MASK_BYTES);u32 data;
 /* Range data: -2 selects the default pattern, otherwise the card record's range grid. */
 if((s16)id==-2)data=RANGE_DEFAULT_DATA;else{data=guest_call(ctx,PSO3_CardTable_GetRecordById_8023D5C8,id);if(!data)goto done;data+=0x70;}
 /* A full-board marker fills the whole mask with 2. */
 if(g_u32(ctx,data)==RANGE_FULL_MARKER){guest_call(ctx,SDK_memset,out,2,RANGE_MASK_BYTES);goto done;}
 /* Unpack the 6x5 nibble grid into a temporary 9x9 grid (shifted 2 columns). */
 guest_call(ctx,SDK_memset,sp+STK_RANGE_TMP,0,RANGE_MASK_BYTES);
 for(u32 y=0;y<6;++y){u32 packed=g_u32(ctx,data+y*4);for(u32 x=0;x<5;++x){if(packed&15)g_w8(ctx,sp+STK_RANGE_TMP+y*9+x+2,1);packed=(u32)((s32)packed>>4);}}
 /* The facing direction (0..3) selects the rotation. */
 s32 direction=g_s8(ctx,origin+BOARDPOS_DIR);if(direction<0||direction>3)goto done;
 /* Copy the rotated grid into the output mask, clipping to the board when bounds are given. */
 for(s32 y=0;y<9;++y){
  s32 by=g_s8(ctx,origin+BOARDPOS_Y)+y-4;if(bounds){if(by<0)continue;if(by>=g_s16(ctx,bounds+BOARDSIZE_H))break;}
  for(s32 x=0;x<9;++x){
   s32 bx=g_s8(ctx,origin)+x-4;if(bounds){if(bx<0)continue;if(bx>=g_s16(ctx,bounds))break;}
   /* Rotated source cell for this direction. */
   u32 source=direction==0?(u32)(x*9+8-y):direction==1?(u32)(y*9+x):direction==2?(u32)((8-x)*9+y):(u32)((8-y)*9+8-x);
   g_w8(ctx,out+(u32)y*9+(u32)x,g_u8(ctx,sp+STK_RANGE_TMP+source));
  }
 }
done:port_frame_leave(ctx,0x70);
}
/** 8017A5FC PSO3_TWindowSubShortCut_Update (247 instructions). Manage shortcut selection, text editing and save/clear confirmations while preserving owned-window teardown order. */
void port_TWindowSubShortCut_Update(CPUState* ctx){
 u32 self=ctx->gpr[3];
 /* State byte: 0-1 (re)build the list, 2 browse, 3-4 action menu, 5-6 text input, 7-8 confirm save, 9-10 confirm clear. */
 switch(g_u8(ctx,self+SHORTCUT_STATE)){
 /* States 0-1: close every sub-window and (re)build the shortcut list. */
 case 0:case 1:
  release45(ctx,self+SHORTCUT_INPUT_WIN,PSO3_UIObject_MarkForDelete_80017B74);release45(ctx,self+SHORTCUT_CONFIRM_WIN,PSO3_UIObject_DeleteWrap);release45(ctx,self+SHORTCUT_EDIT_WIN,PSO3_Window_Close);release45(ctx,self+SHORTCUT_MENU_WIN,PSO3_Window_Close);
  if(!g_u32(ctx,self+SHORTCUT_LIST_WIN))g_w32(ctx,self+SHORTCUT_LIST_WIN,guest_call(ctx,PSO3_TWindowSubShortCut_CreateShortcutList,self));guest_call(ctx,PSO3_ShortCut_RebuildList,g_u32(ctx,self+SHORTCUT_LIST_WIN));guest_call(ctx,PSO3_TWindowBase_ClearFlag2,g_u32(ctx,self+SHORTCUT_LIST_WIN));g_w8(ctx,self+SHORTCUT_STATE,2);
 /* State 2: browsing; cancel notifies the parent and leaves. */
 case 2:
  if(guest_call(ctx,PSO3_TWindowBase_GetFlag4_b,g_u32(ctx,self+SHORTCUT_LIST_WIN))){notify45(ctx,g_u32(ctx,self+SHORTCUT_NOTIFY));g_w8(ctx,self+SHORTCUT_STATE,11);}
  else if(guest_call(ctx,PSO3_Field74_Bit1,g_u32(ctx,self+SHORTCUT_LIST_WIN)))g_w8(ctx,self+SHORTCUT_STATE,3);break;
 /* State 3: open the entry action menu. */
 case 3:
  release45(ctx,self+SHORTCUT_CONFIRM_WIN,PSO3_UIObject_DeleteWrap);if(!g_u32(ctx,self+SHORTCUT_MENU_WIN))g_w32(ctx,self+SHORTCUT_MENU_WIN,guest_call(ctx,PSO3_TWindowSubShortCut_CreateEntryActionMenu,self));
  guest_call(ctx,PSO3_TCameraEditor_ClearConfirmFlagAndRefresh,g_u32(ctx,self+SHORTCUT_MENU_WIN));guest_call(ctx,PSO3_TWindowMenu_UndoStartClose,g_u32(ctx,self+SHORTCUT_MENU_WIN));g_w8(ctx,self+SHORTCUT_STATE,4);
 /* State 4: action menu chosen. */
 case 4:
  if(guest_call(ctx,PSO3_TWindowBase_GetFlag4,g_u32(ctx,self+SHORTCUT_MENU_WIN)))g_w8(ctx,self+SHORTCUT_STATE,1);
  else if(guest_call(ctx,PSO3_TWindowBase_GetFlag2,g_u32(ctx,self+SHORTCUT_MENU_WIN)))g_w8(ctx,self+SHORTCUT_STATE,guest_call(ctx,PSO3_Window_GetCurrentEntry,g_u32(ctx,self+SHORTCUT_MENU_WIN)));break;
 /* State 5: create the text input window. */
 case 5:{
  release45(ctx,self+SHORTCUT_MENU_WIN,PSO3_Window_Close);u32 p=g_u32(ctx,self+SHORTCUT_LIST_WIN);
  if(p){g_w32(ctx,self+SHORTCUT_SELECTED,guest_call(ctx,PSO3_TWindow_SelectedEntryArg,p));release45(ctx,self+SHORTCUT_LIST_WIN,PSO3_Window_Close);}
  if(!g_u32(ctx,self+SHORTCUT_INPUT_WIN)){
   p=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x40);if(p)p=guest_call(ctx,PSO3_TWindowChat_Ctor,p,self,self+SHORTCUT_DATA);g_w32(ctx,self+SHORTCUT_INPUT_WIN,p);
   const u32 calls[]={PSO3_Object_ProcessSub24,PSO3_TWindowChat_RecreateInput,PSO3_TWindowSubShortCut_SetFlag80,PSO3_Object_Set1eBit400,PSO3_TWindowSubShortCut_SetFlag800};for(u32 i=0;i<5;++i)guest_call(ctx,calls[i],g_u32(ctx,self+SHORTCUT_INPUT_WIN));
  }g_w8(ctx,self+SHORTCUT_STATE,6);
 }
 /* State 6: text input running. */
 case 6:
  if(guest_call(ctx,PSO3_Object_Get1eBit4,g_u32(ctx,self+SHORTCUT_INPUT_WIN)))g_w8(ctx,self+SHORTCUT_STATE,1);
  else if(guest_call(ctx,PSO3_Object_Get1eBit3,g_u32(ctx,self+SHORTCUT_INPUT_WIN)))g_w8(ctx,self+SHORTCUT_STATE,7);break;
 /* State 7: open the edit window and the save confirmation. */
 case 7:{
  release45(ctx,self+SHORTCUT_INPUT_WIN,PSO3_UIObject_MarkForDelete_80017B74);
  if(!g_u32(ctx,self+SHORTCUT_EDIT_WIN)){u32 p=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x78);if(p){u32 layout=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0x7B);p=guest_call(ctx,PSO3_TWindowShortCut_Ctor,p,layout,g_u32(ctx,self+SHORTCUT_SELECTED),self+SHORTCUT_DATA);}g_w32(ctx,self+SHORTCUT_EDIT_WIN,p);}
  if(!g_u32(ctx,self+SHORTCUT_CONFIRM_WIN))g_w32(ctx,self+SHORTCUT_CONFIRM_WIN,guest_call(ctx,PSO3_TWindowSubShortCut_CreateConfirmSaveWindow,self));g_w8(ctx,self+SHORTCUT_STATE,8);
 }
 /* State 8: save confirmation answered. */
 case 8:
  if(guest_call(ctx,PSO3_WindowRef_GetFlag4,g_u32(ctx,self+SHORTCUT_CONFIRM_WIN)))g_w8(ctx,self+SHORTCUT_STATE,1);
  else if(guest_call(ctx,PSO3_WindowRef_GetFlag2,g_u32(ctx,self+SHORTCUT_CONFIRM_WIN))){if(!guest_call(ctx,PSO3_WindowRef_GetCurrentEntry,g_u32(ctx,self+SHORTCUT_CONFIRM_WIN)))guest_call(ctx,PSO3_GameData_GetEntry54ViaThunk,g_u32(ctx,self+SHORTCUT_SELECTED),self+SHORTCUT_DATA);g_w8(ctx,self+SHORTCUT_STATE,1);}break;
 /* State 9: open the clear confirmation. */
 case 9:
  guest_call(ctx,PSO3_TWindowMenu_StartClose,g_u32(ctx,self+SHORTCUT_MENU_WIN));if(!g_u32(ctx,self+SHORTCUT_CONFIRM_WIN))g_w32(ctx,self+SHORTCUT_CONFIRM_WIN,guest_call(ctx,PSO3_TWindowSubShortCut_CreateConfirmClearWindow,self));g_w8(ctx,self+SHORTCUT_STATE,10);
 /* State 10: clear confirmation answered. */
 case 10:
  if(guest_call(ctx,PSO3_WindowRef_GetFlag4,g_u32(ctx,self+SHORTCUT_CONFIRM_WIN)))g_w8(ctx,self+SHORTCUT_STATE,3);
  else if(guest_call(ctx,PSO3_WindowRef_GetFlag2,g_u32(ctx,self+SHORTCUT_CONFIRM_WIN))){
   if(!guest_call(ctx,PSO3_WindowRef_GetCurrentEntry,g_u32(ctx,self+SHORTCUT_CONFIRM_WIN))){u32 entry=guest_call(ctx,PSO3_TWindow_SelectedEntryArg,g_u32(ctx,self+SHORTCUT_LIST_WIN));guest_call(ctx,PSO3_GameData_GetEntry54ViaThunk2,entry);g_w8(ctx,self+SHORTCUT_STATE,1);}else g_w8(ctx,self+SHORTCUT_STATE,3);
  }break;
 }
}
static int direction45(CPUState* ctx,u32 pad,int repeat){
 const u32 masks[]={0x10,0x20,0x80,0x40};const int dirs[]={2,3,0,1};
 for(u32 i=0;i<4;++i)if(!guest_call(ctx,PSO3_ShortCut_IsActive_Thunk)){
  u32 pressed=repeat?guest_call(ctx,PSO3_Pad_IsPressedRepeatWithStick,pad,masks[i],6,1):guest_call(ctx,PSO3_Pad_IsHeldWithStick,pad,masks[i]);if(pressed)return dirs[i];
 }return -1;
}
/** 8027CE70 PSO3_TCDeckEdit_MainMenu_HandleCursorInput (254 instructions). Navigate the deck menu through its state-dependent transition tables and held/repeat input gates. */
void port_TCDeckEdit_MainMenu_HandleCursorInput(CPUState* ctx){
 /* Nothing to do while a transition or popup is active. */
 u32 self=ctx->gpr[3];if(g_u32(ctx,self+DECKEDIT_STATE)||guest_call(ctx,PSO3_TCDeckEdit_GetGlobal42A0)){ctx->gpr[3]=0;return;}
 /* Read the held direction on the main pad; none clears the repeat state. */
 u32 slot=guest_call(ctx,PSO3_ReturnZero_80279a1c),pad=G_PAD_MAIN+slot*0x50;int held=direction45(ctx,pad,0);
 if(held==-1){g_w32(ctx,self+DECKEDIT_HELD_COUNT,0);g_w32(ctx,self+DECKEDIT_FLAGS,g_u32(ctx,self+DECKEDIT_FLAGS)&~8u);ctx->gpr[3]=0;return;}
 /* Already handled this press. */
 if(g_u32(ctx,self+DECKEDIT_FLAGS)&8){ctx->gpr[3]=0;return;}
 /* Count how long the same direction stays held. */
 g_w32(ctx,self+DECKEDIT_HELD_COUNT,g_s32(ctx,self+DECKEDIT_HELD_DIR)==held?g_u32(ctx,self+DECKEDIT_HELD_COUNT)+1:1);g_w32(ctx,self+DECKEDIT_HELD_DIR,(u32)held);
 /* Pick the neighbour / state tables for a clean or modified menu. */
 u32 destinations=guest_call(ctx,PSO3_TCDeckEdit_MainMenu_IsDirty,self)?DECKEDIT_NAV_DEST_DIRTY:DECKEDIT_NAV_DEST_CLEAN;
 u32 states=guest_call(ctx,PSO3_TCDeckEdit_MainMenu_IsDirty,self)?DECKEDIT_NAV_STATE_DIRTY:DECKEDIT_NAV_STATE_CLEAN,old=g_u32(ctx,self+DECKEDIT_CURSOR);
 /* Direction with key repeat decides the actual move. */
 int dir=direction45(ctx,pad,1);if(dir==-1){ctx->gpr[3]=0;return;}
 /* Sideways moves are ignored on the first rows when there are few entries. */
 if(g_s32(ctx,self+DECKEDIT_CURSOR)<=5&&(dir==2||dir==3)&&g_s32(ctx,self+DECKEDIT_LIST_COUNT)<=3){ctx->gpr[3]=0;return;}
 /* Walk the transition; later passes avoid sideways moves while the menu still reports a modified state. */
 int again=0,step=dir;s32 next;
 do{
  if(again&&(step==2||step==3))step=1;
  u32 current=g_u32(ctx,self+DECKEDIT_CURSOR);next=g_s32(ctx,destinations+current*16+(u32)step*4);if(again&&current==3)next=2;
  if(next==-2)guest_call(ctx,PSO3_TCDeckEdit_Set61CNonNeg,self,0);else if(next!=-1)guest_call(ctx,PSO3_TCDeckEdit_Set61CNonNeg,self,(u32)next);
  again=1;
 }while(guest_call(ctx,PSO3_TCDeckEdit_MainMenu_IsDirtyViaThunk2,self));
 /* Apply the state change for this transition. */
 u32 state=g_u32(ctx,states+old*16+(u32)dir*4);if(state!=0xFFFFFFFEu)guest_call(ctx,PSO3_TCDeckEdit_SetState618,self,state);
 /* Flag a cursor move when the cursor really changed. */
 if(next!=-2&&next!=-1&&old!=(u32)next)g_w32(ctx,self+DECKEDIT_FLAGS,g_u32(ctx,self+DECKEDIT_FLAGS)|0x20);ctx->gpr[3]=1;
}
/** 80304F8C PSO3_TWindowSubCardList_Update (254 instructions). Coordinate card-list menus, sorting, collection/battle lists, help cards and completion messages. */
void port_TWindowSubCardList_Update(CPUState* ctx){
 u32 self=ctx->gpr[3],slot=guest_call(ctx,PSO3_Chat_ResolveSenderId,g_u32(ctx,self+CARDLIST_PLAYER));
 /* State byte: 0-3 main menu, 4-7 sort menu and collection list, 8-9 list browsing, 10-12 completion message, 13-15 battle card list. */
 switch(g_u8(ctx,self+CARDLIST_STATE)){
 /* States 0-1: close sub-windows and (re)open the main menu. */
 case 0:case 1:{
  release45(ctx,self+CARDLIST_HELP_WIN,PSO3_UIObject_MarkForDelete_Thunk);release45(ctx,self+CARDLIST_LIST_WIN,PSO3_Window_Close);release45(ctx,self+CARDLIST_SORT_MENU,PSO3_Window_Close);
  u32 p=g_u32(ctx,self+CARDLIST_MAIN_MENU);if(!p)g_w32(ctx,self+CARDLIST_MAIN_MENU,guest_call(ctx,PSO3_TWindowSubCardList_CreateMainMenu,self));else guest_call(ctx,PSO3_TWindow_OpenWithSE,p);
  guest_call(ctx,PSO3_TCameraEditor_ClearConfirmFlagAndRefresh,g_u32(ctx,self+CARDLIST_MAIN_MENU));g_w8(ctx,self+CARDLIST_STATE,2);
 }
 /* State 2: main menu choice. */
 case 2:
  if(guest_call(ctx,PSO3_TWindowBase_GetFlag4,g_u32(ctx,self+CARDLIST_MAIN_MENU)))g_w8(ctx,self+CARDLIST_STATE,3);
  else if(guest_call(ctx,PSO3_TWindowBase_GetFlag2,g_u32(ctx,self+CARDLIST_MAIN_MENU)))g_w8(ctx,self+CARDLIST_STATE,guest_call(ctx,PSO3_Window_GetCurrentEntry,g_u32(ctx,self+CARDLIST_MAIN_MENU)));break;
 /* State 3: leave and notify the parent. */
 case 3:notify45(ctx,g_u32(ctx,self+CARDLIST_NOTIFY));g_w8(ctx,self+CARDLIST_STATE,16);break;
 /* State 4: open the sort menu. */
 case 4:{
  release45(ctx,self+CARDLIST_HELP_WIN,PSO3_UIObject_MarkForDelete_Thunk);release45(ctx,self+CARDLIST_LIST_WIN,PSO3_Window_Close);
  u32 p=g_u32(ctx,self+CARDLIST_MAIN_MENU);if(p)guest_call(ctx,PSO3_TWindow_OpenWithSE,p);
  p=g_u32(ctx,self+CARDLIST_SORT_MENU);if(!p)g_w32(ctx,self+CARDLIST_SORT_MENU,guest_call(ctx,PSO3_TWindowSubCardList_CreateSortMenu,self));else guest_call(ctx,PSO3_TWindow_OpenWithSE,p);
  guest_call(ctx,PSO3_TCameraEditor_ClearConfirmFlagAndRefresh,g_u32(ctx,self+CARDLIST_SORT_MENU));g_w8(ctx,self+CARDLIST_STATE,5);
 }
 /* State 5: sort menu choice. */
 case 5:
  if(guest_call(ctx,PSO3_TWindowBase_GetFlag4,g_u32(ctx,self+CARDLIST_SORT_MENU)))g_w8(ctx,self+CARDLIST_STATE,6);
  else if(guest_call(ctx,PSO3_TWindowBase_GetFlag2,g_u32(ctx,self+CARDLIST_SORT_MENU)))g_w8(ctx,self+CARDLIST_STATE,7);break;
 /* State 6: sort cancelled, back to the main menu. */
 case 6:g_w8(ctx,self+CARDLIST_STATE,1);break;
 /* State 7: sort chosen; open the collection list and help card. */
 case 7:{
  u32 p=g_u32(ctx,self+CARDLIST_SORT_MENU);if(p){g_w32(ctx,self+CARDLIST_SORT_SEL,guest_call(ctx,PSO3_Window_GetCurrentEntry,p));guest_call(ctx,PSO3_Window_BeginClose,g_u32(ctx,self+CARDLIST_SORT_MENU));}
  p=g_u32(ctx,self+CARDLIST_MAIN_MENU);if(p)guest_call(ctx,PSO3_Window_BeginClose,p);
  if(!g_u32(ctx,self+CARDLIST_LIST_WIN))g_w32(ctx,self+CARDLIST_LIST_WIN,guest_call(ctx,PSO3_TWindowSubCardList_CreateCollectionList,self));
  if(!g_u32(ctx,self+CARDLIST_HELP_WIN))g_w32(ctx,self+CARDLIST_HELP_WIN,guest_call(ctx,PSO3_TWindowSubCardList_CreateHelpCard,self));guest_call(ctx,PSO3_TWindowBase_ClearFlag2,g_u32(ctx,self+CARDLIST_LIST_WIN));g_w8(ctx,self+CARDLIST_STATE,8);
 }
 /* State 8: browse the collection list. */
 case 8:{
  u32 id=guest_call(ctx,PSO3_TWindow_SelectedEntryArg,g_u32(ctx,self+CARDLIST_LIST_WIN));guest_call(ctx,PSO3_TWindowSubCardList_UpdateHelpCardIfChanged,self,(u32)(s32)(s16)id);
  if(guest_call(ctx,PSO3_TWindowBase_GetFlag4_b,g_u32(ctx,self+CARDLIST_LIST_WIN)))g_w8(ctx,self+CARDLIST_STATE,9);
  else if(guest_call(ctx,PSO3_Field74_Bit1,g_u32(ctx,self+CARDLIST_LIST_WIN)))g_w8(ctx,self+CARDLIST_STATE,9);break;
 }
 /* State 9: free the scratch block and return to the sort menu. */
 case 9:guest_call(ctx,PSO3_SysFree_Thunk19,self+CARDLIST_SCRATCH);g_w8(ctx,self+CARDLIST_STATE,4);break;
 /* State 10: show the completion window. */
 case 10:{
  u32 p=g_u32(ctx,self+CARDLIST_MAIN_MENU);if(p)guest_call(ctx,PSO3_Window_BeginClose,p);
  if(!g_u32(ctx,self+CARDLIST_DONE_WIN))g_w32(ctx,self+CARDLIST_DONE_WIN,guest_call(ctx,PSO3_TWindowSubCardList_CreateCompletionWindow,self));g_w8(ctx,self+CARDLIST_STATE,11);
 }
 /* State 11: wait for a button press. */
 case 11:if(guest_call(ctx,PSO3_Pad_IsPressed,G_PAD_STATE+slot*0x50,2)||guest_call(ctx,PSO3_Pad_IsPressedWithStick,G_PAD_RECORD_COPY,2))g_w8(ctx,self+CARDLIST_STATE,12);break;
 /* State 12: close the completion window. */
 case 12:release45(ctx,self+CARDLIST_DONE_WIN,PSO3_Window_Close);g_w8(ctx,self+CARDLIST_STATE,1);break;
 /* State 13: open the battle card list and help card. */
 case 13:{
  u32 p=g_u32(ctx,self+CARDLIST_MAIN_MENU);if(p)guest_call(ctx,PSO3_Window_BeginClose,p);
  if(!g_u32(ctx,self+CARDLIST_LIST_WIN))g_w32(ctx,self+CARDLIST_LIST_WIN,guest_call(ctx,PSO3_TWindowSubCardList_CreateBattleCardList,self));
  if(!g_u32(ctx,self+CARDLIST_HELP_WIN))g_w32(ctx,self+CARDLIST_HELP_WIN,guest_call(ctx,PSO3_TWindowSubCardList_CreateHelpCard,self));guest_call(ctx,PSO3_TWindowBase_ClearFlag2,g_u32(ctx,self+CARDLIST_LIST_WIN));g_w8(ctx,self+CARDLIST_STATE,14);
 }
 /* State 14: browse the battle card list. */
 case 14:{
  u32 id=guest_call(ctx,PSO3_TWindow_SelectedEntryArg,g_u32(ctx,self+CARDLIST_LIST_WIN));guest_call(ctx,PSO3_TWindowSubCardList_UpdateHelpCardIfChanged,self,(u32)(s32)(s16)id);
  if(guest_call(ctx,PSO3_TWindowBase_GetFlag4_b,g_u32(ctx,self+CARDLIST_LIST_WIN)))g_w8(ctx,self+CARDLIST_STATE,15);
  else if(guest_call(ctx,PSO3_Field74_Bit1,g_u32(ctx,self+CARDLIST_LIST_WIN)))g_w8(ctx,self+CARDLIST_STATE,15);break;
 }
 /* State 15: free the scratch block and return to the main menu. */
 case 15:guest_call(ctx,PSO3_SysFree_Thunk19,self+CARDLIST_SCRATCH);g_w8(ctx,self+CARDLIST_STATE,1);break;
 }
}
static int deck_pressed45(CPUState* ctx,u32 mask){
 if(guest_call(ctx,PSO3_ShortCut_IsActive_Thunk))return 0;u32 slot=guest_call(ctx,PSO3_ReturnZero_80279a1c);return guest_call(ctx,PSO3_Pad_IsPressed,G_PAD_MAIN+slot*0x50,mask)!=0;
}
static void deck_popup45(CPUState* ctx,u32 self){
 u32 table=g_u32(ctx,self+DECKEDIT_PROTECTED)?G_DECKEDIT_CONFIRM_TEXT_IDS_PROTECTED:G_DECKEDIT_CONFIRM_TEXT_IDS;
 u32 text=guest_call(ctx,PSO3_Text27_GetOrDefault,g_u32(ctx,table+g_u32(ctx,self+DECKEDIT_MODE)*4));guest_call(ctx,PSO3_TCDeckEdit_OpenYesNoPopup,text,0);guest_call(ctx,PSO3_PushState624,self,4);
}
/** 8027BF5C PSO3_TCDeckEdit_MainMenu_HandleInput (255 instructions). Process deck-menu cancellation, confirmations, protected-deck checks and auxiliary action input in priority order. */
void port_TCDeckEdit_MainMenu_HandleInput(CPUState* ctx){
 /* Ignore input while a state change is pending. */
 u32 self=ctx->gpr[3];if(g_u32(ctx,self+DECKEDIT_STATE))return;
 /* Confirmation screen: hand input to the confirm window. */
 if(guest_call(ctx,PSO3_TCDeckEdit_MainMenu_IsScreen,self,4)){guest_call(ctx,PSO3_TCDeckEdit_HandleConfirmWindow,self);return;}
 /* Cancel button. */
 if(deck_pressed45(ctx,2)){
  if(guest_call(ctx,PSO3_TCDeckEdit_MainMenu_IsScreen,self,2))guest_call(ctx,PSO3_PushState624,self,(g_u32(ctx,self+DECKEDIT_FLAGS)&0x80)?8:9);
  else{guest_call(ctx,PSO3_TCDeckEdit_Set61CNonNeg,self,g_u32(ctx,self+DECKEDIT_PREV_CURSOR));guest_call(ctx,PSO3_TCDeckEdit_ResetSelection,self);guest_call(ctx,PSO3_State_MarkSlotAndResetIndex,self);}play_sound(ctx,SFX_BACK);return;
 }
 /* Confirm button: change mode, open a delete / replace popup, or deny with a buzzer. */
 if(deck_pressed45(ctx,4)){
  if(guest_call(ctx,PSO3_TCDeckEdit_MainMenu_IsScreen,self,2)){
   if(g_u32(ctx,self+DECKEDIT_PROTECTED)){play_sound(ctx,SFX_DENIED);return;}
   guest_call(ctx,PSO3_Object_Set630,self,g_u32(ctx,self+DECKEDIT_NEXT_MODE));g_w32(ctx,self+DECKEDIT_PREV_CURSOR,g_u32(ctx,self+DECKEDIT_CURSOR));
   if(guest_call(ctx,PSO3_TCDeckEdit_IsState630,self,5)||guest_call(ctx,PSO3_TCDeckEdit_IsState630,self,6)){
    u32 deck=guest_call(ctx,PSO3_TCDeckEdit_GetCardObjViaThunk3,self);if(deck&&guest_call(ctx,PSO3_Object_Get348Bit1,deck)){play_sound(ctx,SFX_DENIED);return;}deck_popup45(ctx,self);
   }else{
    guest_call(ctx,PSO3_Object_SetSlotFlag,self);g_w32(ctx,self+DECKEDIT_SAVED_MODE,g_u32(ctx,self+DECKEDIT_NEXT_MODE));g_w32(ctx,self+DECKEDIT_SAVED_CURSOR,g_u32(ctx,self+DECKEDIT_CURSOR));guest_call(ctx,PSO3_TCDeckEdit_Set61CNonNeg,self,0);
    if(guest_call(ctx,PSO3_TCDeckEdit_MainMenu_IsDirty_Thunk,self))guest_call(ctx,PSO3_TCDeckEdit_Set61CNonNeg,self,1);guest_call(ctx,PSO3_PushState624,self,3);
   }
  }else if(guest_call(ctx,PSO3_TCDeckEdit_MainMenu_IsScreen,self,3)&&guest_call(ctx,PSO3_TCDeckEdit_GetCardObjViaThunk2,self,0)){
   u32 deck=guest_call(ctx,PSO3_TCDeckEdit_GetCardObjViaThunk3,self);if(deck&&guest_call(ctx,PSO3_Object_Get348Bit1,deck)){play_sound(ctx,SFX_DENIED);return;}
   if(g_s32(ctx,self+DECKEDIT_NEXT_MODE)==4&&guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectKind_Deck_TestFlag348,deck,2)){play_sound(ctx,SFX_DENIED);return;}deck_popup45(ctx,self);
  }
  play_sound(ctx,SFX_CONFIRM);return;
 }
 /* Auxiliary button. */
 if(deck_pressed45(ctx,0x400)){guest_call(ctx,PSO3_PushState624,self,6);play_sound(ctx,SFX_CONFIRM);}
}
