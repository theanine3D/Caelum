/* Batch38: window layout/menus, keyboards, symbol chat, deck-edit character select and shop trade states. */
#include "port.h"
static void set_fpr(CPUState* ctx,int r,double v){ctx->fpr[r]=v;ctx->ps1[r]=v;}
static void write_f32(CPUState* ctx,u32 a,double v){union{f32 f;u32 u;}x={(f32)v};g_w32(ctx,a,x.u);}
static f64 i2f38(CPUState* ctx,u32 lo,u32 magic){
    union{u64 u;f64 d;}m={((u64)g_u32(ctx,magic)<<32)|g_u32(ctx,magic+4)},x={((u64)0x43300000u<<32)|lo};return (f32)(x.d-m.d);
}
static f64 fma38(CPUState* ctx,f64 a,f64 c,f64 b,int sub,int neg){f64 r=(f32)(a*c+b);ppc_fma(ctx,a,c,b,true,sub!=0,neg!=0,&r);return r;}

/* Offsets inside TWindow objects (window base) and their entries. */
enum{
    WINDOW_MAX_ENTRIES=0x7A,   /* s16: number of entries */
    WINDOW_ENTRY_COUNT=0x76,    /* s16: next entry to fill */
    WINDOW_FLAGS=0x30,         /* u32 */
    WINDOW_TARGET_W=0x3C,      /* f32: target width */
    WINDOW_TARGET_H=0x40,      /* f32: target height */
    WINDOW_CONTENT_H=0x80,     /* f32: summed content height */
    WENTRY_TEXT_W=0x14,              /* f32: entry width */
    WENTRY_HEIGHT=0x18,              /* f32: entry height */
    WENTRY_Y=0x10,              /* f32: entry y position */
    DECK_PAGE_COUNTER=0x694,   /* TCDeckEdit main menu: counter, reset when state 618 changes */
    DECKEDIT_OWNFLAGS=0x63C,          /* TCDeckEdit main menu: flag word */
    WINDOW_FLAG_FRAMED=0x40    /* extra frame margin added to the height */
};
/* Constant-pool offsets below r2 (GUEST_R2 - x), values read with tools/port_peek.py. */
enum{
    POOL_SYMCHAT_MENU_X=0x5934,    /* f32 193.0: symbol chat menu scroll position */
    POOL_SYMCHAT_MENU_Y=0x5930,    /* f32 128.0 */
    POOL_SYMCHAT_FADE_END=0x5848,  /* f32 7.5: fade timer threshold (parts set) */
    POOL_SYMCHAT_FACE_FADE_END=0x58E4, /* f32 7.5: fade timer threshold (face type) */
    POOL_SYMCHAT_PARTS_FADE_END=0x585C, /* f32 7.5: fade timer threshold (parts list) */
    POOL_PLAYERS_SCROLL_A=0x5A10,    /* f32 213.0: player list scroll parameter 1 */
    POOL_PLAYERS_SCROLL_B=0x5A1C,    /* f32 124.0: player list scroll parameter 2 */
    POOL_YESNO_MIN_H=0x5C70,       /* f32 104.0: min height before scroll top is set */
    POOL_YESNO_PRIORITY=0x5C6C,    /* f32 30300.0: window priority */
    POOL_COMLIST_SCROLL_X=0x59F0,  /* f32 223.0 */
    POOL_COMLIST_SCROLL_Y=0x59EC,  /* f32 184.0 */
    POOL_BOARD_SCROLL_X=0x4BD8,    /* f32 223.0 */
    POOL_BOARD_SCROLL_Y=0x4BD4,    /* f32 184.0 */
    POOL_CHARA_FADE_ONE=0x3BD8,    /* f32 1.0: full alpha */
    POOL_CHARA_FADE_ZERO=0x3BD4,   /* f32 0.0: no alpha */
    POOL_CHARA_FADE_STEP=0x3BD0,   /* f32 0.1: highlight fade step per frame */
    POOL_CLIP_ALPHA_STEP=0x5960,   /* f32 1/6: alpha factor per frame */
    POOL_PAGE_SLIDE_NEXT=0x5B5C,   /* f32 10.0: page slide speed, next page */
    POOL_PAGE_SLIDE_PREV=0x5B58    /* f32 -10.0: page slide speed, previous page */
};

/* Object layouts used by the functions below. */
enum{
    OBJ_VTABLE=0x18,               /* u32: vtable pointer of a TObject */
    SYMCHAT_FADE_TIMER=0x60,       /* s32: fade-in timer, reset to 0x01000000 when the window has no flag 2 */
    COMLIST_PAGER=0x98,            /* TWindowSubComCardList: page counter object (0xC bytes) */
    COMLIST_ROOM=0x9C,             /* room record array (stride 0x90), or 0 */
    COMLIST_SLOTS=0xA0,            /* player slot array (stride 0x100), or 0 */
    COMLIST_COUNT=0xA4,            /* number of entries (or the kind in the room variant) */
    COMLIST_EMPTY_MODE=0xA8,       /* s8: picks the text shown when the list is empty */
    SELCHARA_CARD_ID=0x20,      /* TCDeckEdit SelectChara submenu: highlighted list index (-1 none) */
    SELCHARA_HIGHLIGHT_ALPHA=0x98, /* f32: highlight alpha */
    SELCHARA_HEAD_LAYER_B=0xA4,  /* layer object that must exist */
    SELCHARA_SPARKLE_LAYER=0xA8, /* layer object whose colour fades */
    SELCHARA_FADE_ALPHA=0x128,     /* f32: fade-out alpha of the layers */
    SELCHARA_FLAGS=0x138,          /* flag word: 2 hides preview, 8 highlight shown, 0x10 fading out, 0x20 faded */
    SHOPTRADE_STATE=0x20,          /* TCShopTradeSequence: current state index */
    SHOPTRADE_MENU=0x40            /* main menu window (0 when closed) */
};

/* Names shared with the other port files (same field, same class, same spelling). */
enum{
    WENTRY_X=0xC, WENTRY_FLAGS=0x2,               /* window entry: x offset (f32), u16 flags */
    WINDOW_PARTS=0x24,                            /* TWindowBase: window parts block */
    INPUTNUM_DIGITS=0x66,                         /* TWindowInputNumber: u8 digit count */
    KB_VISIBLE_FLAGS=0x66, KB_PAGE=0x68, KB_COL=0x69, KB_TEXT=0x70, KB_COMP_TEXT=0x88, /* TWindowKeyBoardBase / KeyBoardSoft */
    PARTSSET_OFFSET_X=0x90, PARTSSET_OFFSET_Y=0x94, PARTSSET_SCALE=0x98, /* TWindowSubSymbolChatPartsSet: draw offset and scale */
    SELCHARA_LAYERS=0xA0, SELCHARA_HEAD_LAYER_A=0xA0, SELCHARA_HEAD_LAYER_C=0xAC, SELCHARA_NAME_LAYER=0xB0,
    SELCHARA_TEXT_LAYER=0xB4, SELCHARA_TYPE_LAYER=0xB8, SELCHARA_FRAME_LAYER=0xC0, SELCHARA_CONTROL=0xC4,
    SELCARD_INPUT_MODE=0x40, SELCARD_FLAGS=0x2558, DECKEDIT_CARD_COUNTS=0xD3C, /* TCDeckEdit_SubMenu_SelectCard */
    SCROLLLIST_ROW_COUNT=0x80, SCROLLLIST_ID_TABLE=0x84, /* TWindowDD word list (scrolling list window) */
    GETCOMCARD_MESSAGE=0x1C, GETCOMCARD_TIMEOUT=0x28    /* TWindowGetComCard: message window, frames until it closes */
};

/* Pad masks used with PSO3_Pad_IsPressed. */
enum{
    PAD_CONFIRM=4, PAD_CANCEL=2,
    PAD_PAGE_NEXT=0x10000, PAD_PAGE_PREV=0x20000, PAD_PAGE_EITHER=0x30000
};


/** 8016BE2C PSO3_TWindow_LayoutEntriesVertical (60 instructions). Stacks wrapped entries and sizes the window. */
void port_TWindow_LayoutEntriesVertical(CPUState* ctx){
    /* wrap each text entry to the width, stack them vertically, then size the window to fit */
    u32 self=ctx->gpr[3];f64 width=ctx->fpr[1],y=g_f32(ctx,GUEST_R2-0x5C90);
    union{u64 u;f64 d;}lim={((u64)g_u32(ctx,G_F64_MENU_MIN_HEIGHT)<<32)|g_u32(ctx,0x803F32F4u)};
    for(u32 i=0;i<(u32)g_s16(ctx,self+WINDOW_MAX_ENTRIES);++i){u32 e=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,i);if(!guest_call(ctx,PSO3_WEntry_GetText))continue;
        f64 h=g_f32(ctx,e+WENTRY_HEIGHT);if(h<lim.d||h==lim.d)continue;ctx->fpr[1]=width;guest_call(ctx,PSO3_TWindowText_MeasureWrap,e);
        y=(f32)(y+(f32)(g_f32(ctx,GUEST_R2-0x5C74)+g_f32(ctx,e+WENTRY_HEIGHT)));}
    y=(f32)(y-g_f32(ctx,GUEST_R2-0x5C74));if(g_u32(ctx,self+WINDOW_FLAGS)&WINDOW_FLAG_FRAMED)y=(f32)(y+g_f32(ctx,GUEST_R2-0x5C88));
    write_f32(ctx,self+WINDOW_TARGET_W,width);f64 top=(f32)(g_f32(ctx,GUEST_R2-0x5C8C)+y);set_fpr(ctx,0,top);write_f32(ctx,self+WINDOW_TARGET_H,top);write_f32(ctx,self+WINDOW_CONTENT_H,y);guest_call(ctx,PSO3_TWindow_SyncRectFromTarget_8014E8F0,self);
}

/** 80176594 PSO3_Window_BuildPlayerListMenuA (60 instructions). Other present players (team mode hides 0-3). */
void port_Window_BuildPlayerListMenuA(CPUState* ctx){
    /* menu title, layout position, then the scrolling menu with room for 12 rows */
    u32 title=guest_call(ctx,PSO3_Text_GetGroup2,0x4E),pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0x8B),menu=guest_call(ctx,PSO3_TWindowMenu_CreateWithScroll_Thunk,pos,0xC,title);
    /* add every present player except the local seat (team mode hides seats 0-3) */
    for(s32 i=0;i<0xC;++i){if(i==(s32)g_u32(ctx,G_GAME_HUD_SEAT))continue;if(g_u32(ctx,G_STORY_MODE_WORD_EZ)==4&&i<4)continue;
        if(!guest_call(ctx,PSO3_PlayerBattleCtx_GetIfNotInBattle,(u32)i))continue;u32 name=guest_call(ctx,PSO3_PlayerBattleCtx_GetName);guest_call(ctx,PSO3_TWindow_AddItem,menu,name,7,(u32)i);}
    /* nobody listed: add one disabled placeholder row */
    if((s16)guest_call(ctx,PSO3_Object_GetSignedHalf76,menu)<=0)guest_call(ctx,PSO3_TWindow_AddItemDisabled,menu,guest_call(ctx,PSO3_Text_GetGroup2,0xF6),7,0);
    /* scroll position from the constant pool, then final window flags */
    guest_call(ctx,PSO3_TWindowBase_SetFlag10,menu);set_fpr(ctx,1,g_f32(ctx,GUEST_R2-POOL_PLAYERS_SCROLL_A));set_fpr(ctx,2,g_f32(ctx,GUEST_R2-POOL_PLAYERS_SCROLL_B));guest_call(ctx,PSO3_TWindow_SetScrollBottom,menu);
    guest_call(ctx,PSO3_TWindow_SetFlag30Bit19,menu);ctx->gpr[3]=menu;
}

/* TWindow fields (named in readability round 3). */
enum {
    WINDOW_CUR_H = 0x4C,   /* f32 current window height (set by FitToEntries) */
};

/** 8016C660 PSO3_TWindowMenu_CreateYesNo (61 instructions). Default texts0x92/0x93. */
void port_TWindowMenu_CreateYesNo(CPUState* ctx){
    /* two-row menu: yes/no texts unless the caller passes its own */
    u32 pos=ctx->gpr[4],a=ctx->gpr[5],b=ctx->gpr[6],menu=guest_call(ctx,PSO3_TWindowMenu_Create,ctx->gpr[3],2,pos);
    guest_call(ctx,PSO3_TWindow_AddItem,menu,a?a:guest_call(ctx,PSO3_Text_GetGroup2,0x92),6,0);guest_call(ctx,PSO3_TWindow_AddItem,menu,b?b:guest_call(ctx,PSO3_Text_GetGroup2,0x93),6,1);
    /* fit to the entries; below 104.0 height the menu stays at the top */
    guest_call(ctx,PSO3_TWindowMenu_FitToEntries,menu);f64 h=g_f32(ctx,menu+WINDOW_CUR_H),m=g_f32(ctx,GUEST_R2-POOL_YESNO_MIN_H);set_fpr(ctx,0,h);set_fpr(ctx,1,m);
    if(!(h>=m))guest_call(ctx,PSO3_TWindow_SetScrollTop,menu);guest_call(ctx,PSO3_TWindow_LayoutEntriesScroll,menu);guest_call(ctx,PSO3_TWindow_SetFlag74Bit0,menu);
    /* priority 30300.0 so the prompt is drawn above other windows */
    set_fpr(ctx,1,g_f32(ctx,GUEST_R2-POOL_YESNO_PRIORITY));guest_call(ctx,PSO3_TWindowBase_SetPriorityAndReinsert,menu);ctx->gpr[3]=menu;
}

/* TWindowKeyBoardBase fields (named in readability round 3). */
enum {
    KB_TEXT_PTR = 0x6C,   /* pointer to the typed-text line (set to self + KB_TEXT) */
    KB_EXTRA_BUF = 0xA0,   /* -> 0x194-byte buffer allocated without a single-byte font */
};

/** 80165A6C PSO3_TWindowKeyBoardBase_Ctor (61 instructions). Layout widget0xC3; extra buffer when r13-0x5A04 is clear. */
void port_TWindowKeyBoardBase_Ctor(CPUState* ctx){
    /* base entry window at layout widget 0xC3 with n entries */
    u32 self=ctx->gpr[3],n=ctx->gpr[4],pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0xC3);guest_call(ctx,PSO3_TWindowEntryBase_Ctor,self,G_KEYBOARD_BASE_WINDOW_DESC,(u32)(s32)(s16)n,pos);
    /* vtable, two text lines (+0x70 and +0x88), input line */
    g_w32(ctx,self+OBJ_VTABLE,VTABLE_TWindowKeyBoardBase);guest_call(ctx,PSO3_TextLine_Alloc_Thunk,self+KB_TEXT);guest_call(ctx,PSO3_TextLine_Alloc_Thunk,self+KB_COMP_TEXT);
    g_w32(ctx,self,g_u32(ctx,G_TWINDOWKEYBOARDBASE_CLASS_NAME_PTR));u32 m=g_u32(ctx,G_GAME_FONT_SINGLE_BYTE_OK);guest_call(ctx,PSO3_TWindowChat_InitInputLine,self,0,0);guest_call(ctx,PSO3_TextLine_Alloc,self+KB_COMP_TEXT,0,0);
    /* clear the cursor, page and buffer fields */
    g_w32(ctx,self+KB_TEXT_PTR,self+KB_TEXT);g_w32(ctx,self+0xB8,0);g_w16(ctx,self+KB_VISIBLE_FLAGS,0);g_w8(ctx,self+KB_COL,0xFF);for(u32 o=0xA0;o<=0xB0;o+=4)g_w32(ctx,self+o,0);
    /* no single-byte font: allocate the extra 0x194-byte buffer */
    if(!m){guest_call(ctx,PSO3_TextLine_Alloc,self+KB_COMP_TEXT,0x24,0);g_w32(ctx,self+KB_EXTRA_BUF,guest_call(ctx,PSO3_OperatorNew_800A5494,0x194));g_w32(ctx,self+0xB4,0x94);}
    ctx->gpr[3]=self;
}

/* WWIN fields (named in readability round 3). */
enum {
    WWIN_SCALE = 0x38,   /* f32 window zoom */
    WWIN_X = 0x10,   /* f32 window content x */
    WWIN_Y = 0x14,   /* f32 window content y */
};

/** 80180008 PSO3_SymbolChatHelp_DrawIcon (63 instructions). Icon quad with UVs from 803F373C, built in the original frame. */
void port_SymbolChatHelp_DrawIcon(CPUState* ctx){
    u32 a=ctx->gpr[4],idx=ctx->gpr[5],col=ctx->gpr[6],sp=port_frame_enter(ctx,0x50),t=G_SYMCHAT_HELP_ICON_TABLE+(idx<<3);
    /* scale factor, then colour for the icon quad */
    f64 inv=(f32)(g_f32(ctx,GUEST_R2-0x58E0)/(f32)(g_f32(ctx,GUEST_R2-0x58DC)+g_f32(ctx,a+WWIN_SCALE)));guest_call(ctx,PSO3_Nj_SetColorARGB_8038D954,col);
    u32 lo=idx^0x80000000u;g_w32(ctx,sp+0x2C,lo);g_w32(ctx,sp+0x28,0x43300000u);
    f64 x=g_f32(ctx,a+WWIN_X),f5=g_f32(ctx,GUEST_R2-0x58B0),f1=i2f38(ctx,lo,G_I2D_MAGIC_803F37A8),u0=g_f32(ctx,t),v0=g_f32(ctx,t+4),k=g_f32(ctx,GUEST_R2-0x58A8);
    /* y advances per icon index (constant pool), UVs from the table at 803F373C */
    f64 y=fma38(ctx,f5,f1,g_f32(ctx,a+WWIN_Y),0,0);
    /* quad positions and UV rectangle written to the original frame */
    write_f32(ctx,sp+8,x);write_f32(ctx,sp+0xC,y);write_f32(ctx,sp+0x10,(f32)(f5+x));write_f32(ctx,sp+0x14,(f32)(f5+y));
    write_f32(ctx,sp+0x18,(f32)(u0*k));write_f32(ctx,sp+0x1C,(f32)(v0*k));write_f32(ctx,sp+0x20,(f32)((f32)(f5+u0)*k));write_f32(ctx,sp+0x24,(f32)((f32)(f5+v0)*k));
    /* scale to the window, then draw the quad */
    guest_call(ctx,PSO3_Window_ScaleRect_801585A0,a,sp+8);set_fpr(ctx,1,inv);guest_call(ctx,PSO3_Nj_DrawSpriteQuad_8038D670,sp+8);port_frame_leave(ctx,0x50);
}

/* TWindowPart fields (named in readability round 3). */
enum {
    WPART_POS_X = 0xC,   /* f32 part position x (moved by scaled size) */
    WPART_POS_Y = 0x10,   /* f32 part position y (moved by scaled size) */
    WENTRY_WIDTH = 0x14,   /* f32 part width (stored from the size table) */
};

/** 8015293C PSO3_TWindowPart_SetFlagAndRectAlt (63 instructions). Part size class by index (<0x30, <0x3C, else). */
void port_TWindowPart_SetFlagAndRectAlt(CPUState* ctx){
    u32 self=ctx->gpr[3],a=ctx->gpr[5],b=ctx->gpr[6];s32 i=(s16)ctx->gpr[4];if(i==-1){guest_call(ctx,PSO3_WinFlags2_Set2);return;}
    /* part index picks the size class; the window rect origin is moved by the scaled size */
    guest_call(ctx,PSO3_WinFlags2_Clear2);u32 sz=G_WPART_ALT_SIZE_TABLE+(i<0x30?0:i<0x3C?8:0x10);f64 k=g_f32(ctx,GUEST_R2-0x619C),w=g_f32(ctx,sz),h=g_f32(ctx,sz+4);
    write_f32(ctx,self+WPART_POS_X,fma38(ctx,k,w,g_f32(ctx,self+WPART_POS_X),1,1));write_f32(ctx,self+WPART_POS_Y,fma38(ctx,k,h,g_f32(ctx,self+WPART_POS_Y),1,1));
    /* size stored in the object; UV pair per part index from 803F2944 */
    g_w32(ctx,self+WENTRY_WIDTH,g_u32(ctx,sz));g_w32(ctx,self+WENTRY_HEIGHT,g_u32(ctx,sz+4));u32 uv=G_WPART_ALT_UV_TABLE+((u32)i<<3);
    set_fpr(ctx,1,g_f32(ctx,uv));set_fpr(ctx,2,g_f32(ctx,uv+4));guest_call(ctx,PSO3_TWindowPart_SetScaledRect,self);
    /* optional float swaps */
    if(a)guest_call(ctx,PSO3_Object_SwapFloats20And28,self);if(b)guest_call(ctx,PSO3_Object_SwapFloats24And2c,self);
}

/** 8027CD70 PSO3_TCDeckEdit_MainMenu_SetState618IfMode (64 instructions). */
void port_TCDeckEdit_MainMenu_SetState618IfMode(CPUState* ctx){
    u32 self=ctx->gpr[3];int clear=1;
    if(guest_call(ctx,PSO3_TCDeckEdit_MainMenu_IsMode,self,1)){
        if(guest_call(ctx,PSO3_TCDeckEdit_GetCardObj_Thunk,self))guest_call(ctx,PSO3_TCDeckEdit_SetState618,self,3);
        else if((s32)g_u32(ctx,self+DECK_PAGE_COUNTER)<0xF){guest_call(ctx,PSO3_TCDeckEdit_SetState618,self,0);clear=0;}
        else{guest_call(ctx,PSO3_TCDeckEdit_SetState618,self,5);g_w32(ctx,self+DECKEDIT_OWNFLAGS,g_u32(ctx,self+DECKEDIT_OWNFLAGS)|8);}}
    else if(guest_call(ctx,PSO3_TCDeckEdit_MainMenu_IsMode,self,2)){
        if(guest_call(ctx,PSO3_Object_Check27cAtLeast3,self))guest_call(ctx,PSO3_TCDeckEdit_SetState618,self,4);
        else if((s32)g_u32(ctx,self+DECK_PAGE_COUNTER)<0xF){guest_call(ctx,PSO3_TCDeckEdit_SetState618,self,0);clear=0;}
        else{guest_call(ctx,PSO3_TCDeckEdit_SetState618,self,6);g_w32(ctx,self+DECKEDIT_OWNFLAGS,g_u32(ctx,self+DECKEDIT_OWNFLAGS)|8);}}
    if(clear){ctx->gpr[0]=0;g_w32(ctx,self+DECK_PAGE_COUNTER,0);}
}

/** 80178850 PSO3_TWindowSubComCardList_Ctor (64 instructions). Pages of seven players. */
void port_TWindowSubComCardList_Ctor(CPUState* ctx){
    /* base menu (7 rows, 4 columns), vtable */
    u32 self=ctx->gpr[3];guest_call(ctx,PSO3_TWindowMenu_Ctor,self,7,4,ctx->gpr[4]);g_w32(ctx,self+OBJ_VTABLE,VTABLE_TWindowSubComCardList);g_w32(ctx,self,g_u32(ctx,G_TWINDOWSUBCOMCARDLIST_CLASS_NAME_PTR));
    /* page count: one page per seven valid player slots */
    s32 n=(s32)guest_call(ctx,PSO3_Lobby_CountValidPlayerSlots);u32 pages=1;if(n>7)pages+=((u32)n-1)/7;
    u32 p=guest_call(ctx,PSO3_SysAlloc_8002C654,0xC);if(p)p=guest_call(ctx,PSO3_Struct_Init4b,p,0,(u32)(s32)(s8)pages,g_u32(ctx,G_GAME_HUD_SEAT));g_w32(ctx,self+COMLIST_PAGER,p);
    g_w32(ctx,self+COMLIST_ROOM,0);g_w32(ctx,self+COMLIST_SLOTS,guest_call(ctx,PSO3_Lobby_GetPlayerSlot,0));g_w32(ctx,self+COMLIST_COUNT,0xD2);g_w8(ctx,self+COMLIST_EMPTY_MODE,0);
    /* build the first page and finish the window like the other scrolling menus */
    guest_call(ctx,PSO3_Object_Set74Bit100,self);guest_call(ctx,PSO3_TWindowMenu_SetCursorClamped,self,0);guest_call(ctx,PSO3_TWindowSubComCardList_RebuildPage,self);guest_call(ctx,PSO3_TWindowBase_SetFlag10,self);
    set_fpr(ctx,1,g_f32(ctx,GUEST_R2-POOL_COMLIST_SCROLL_X));set_fpr(ctx,2,g_f32(ctx,GUEST_R2-POOL_COMLIST_SCROLL_Y));guest_call(ctx,PSO3_TWindow_SetScrollBottom,self);guest_call(ctx,PSO3_TWindow_SetFlag30Bit19,self);ctx->gpr[3]=self;
}

/** 8015D4CC PSO3_TWindowInputNumber_LayoutDigits (64 instructions). Right-aligned digits; unused digit entries hidden. */
void port_TWindowInputNumber_LayoutDigits(CPUState* ctx){
    u32 self=ctx->gpr[3],sp=port_frame_enter(ctx,0x50);s32 k=g_s8(ctx,self+INPUTNUM_DIGITS);u32 lo=((u32)k*0xC)^0x80000000u;g_w32(ctx,sp+8,0x43300000u);g_w32(ctx,sp+0xC,lo);
    f64 f3=(f32)(g_f32(ctx,self+WINDOW_TARGET_W)-g_f32(ctx,GUEST_R2-0x5F68)),f30=g_f32(ctx,GUEST_R2-0x5F6C),f1=(f32)(f30*i2f38(ctx,lo,G_I2D_MAGIC_S_INPUTNUMBER));
    f64 x=(f32)(fma38(ctx,f30,f3,f1,0,0)-g_f32(ctx,GUEST_R2-0x5F70)),step=g_f32(ctx,GUEST_R2-0x5F64);s32 i=0;
    for(;i<g_s8(ctx,self+INPUTNUM_DIGITS);++i){u32 e=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,(u32)i);f64 v=fma38(ctx,f30,g_f32(ctx,e+WENTRY_TEXT_W),x,0,0);x=(f32)(x-step);set_fpr(ctx,0,v);write_f32(ctx,e+WENTRY_X,v);}
    for(;i<6;++i){guest_call(ctx,PSO3_TWindowBase_GetEntry,self,(u32)i);guest_call(ctx,PSO3_WinFlags2_Set2);}port_frame_leave(ctx,0x50);
}

/** 802896F4 PSO3_TCDeckEdit_SubMenu_SelectChara_MarkLayersForDelete (64 instructions). Nine layers at +0xA0..+0xC0. */
void port_TCDeckEdit_SubMenu_SelectChara_MarkLayersForDelete(CPUState* ctx){
    u32 self=ctx->gpr[3];for(u32 o=SELCHARA_LAYERS;o<=SELCHARA_FRAME_LAYER;o+=4){u32 l=g_u32(ctx,self+o);if(l){guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,l);ctx->gpr[0]=0;g_w32(ctx,self+o,0);}}
}

/** 8016D8B0 PSO3_TWindow_GetEntryThunk (65 instructions). Fills the next entry; optional relayout at 0x14 spacing. */
void port_TWindow_GetEntryThunk(CPUState* ctx){
    u32 self=ctx->gpr[3],a=ctx->gpr[4],b=ctx->gpr[5],c=ctx->gpr[6],mark=ctx->gpr[7],relay=ctx->gpr[8];
    s32 i=g_s16(ctx,self+WINDOW_ENTRY_COUNT);if(i>=g_s16(ctx,self+WINDOW_MAX_ENTRIES))return;u32 sp=port_frame_enter(ctx,0x50);
    u32 e=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,(u32)i);guest_call(ctx,PSO3_WEntry_SetOwnedStrViaThunk2,e,a,b,c);if(mark)guest_call(ctx,PSO3_Object_Set2Bit400,e);
    if(relay){g_w16(ctx,e+WENTRY_FLAGS,g_u16(ctx,e+WENTRY_FLAGS)|0x1000);f64 k=g_f32(ctx,GUEST_R2-0x5C44);
        for(s32 j=0;j<g_s16(ctx,self+WINDOW_MAX_ENTRIES);++j){u32 x=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,(u32)j),lo=(u32)j^0x80000000u;g_w32(ctx,sp+8,0x43300000u);g_w32(ctx,sp+0xC,lo);
            f64 v=(f32)(k*i2f38(ctx,lo,G_F64_S32_MAGIC_WINDOW));set_fpr(ctx,0,v);write_f32(ctx,x+WENTRY_Y,v);}}
    g_w16(ctx,self+WINDOW_ENTRY_COUNT,(u32)g_s16(ctx,self+WINDOW_ENTRY_COUNT)+1);port_frame_leave(ctx,0x50);
}

/* com card list setup shared by the two constructors */
static void comlist38(CPUState* ctx,u32 self,s32 n){
    u32 pages=1;if(n>7)pages+=((u32)n-1)/7;u32 p=guest_call(ctx,PSO3_SysAlloc_8002C654,0xC);
    if(p)p=guest_call(ctx,PSO3_Struct_Init4b,p,0,(u32)(s32)(s8)pages,g_u32(ctx,G_GAME_HUD_SEAT));g_w32(ctx,self+COMLIST_PAGER,p);
}
static void comtail38(CPUState* ctx,u32 self){
    guest_call(ctx,PSO3_Object_Set74Bit100,self);guest_call(ctx,PSO3_TWindowMenu_SetCursorClamped,self,0);guest_call(ctx,PSO3_TWindowSubComCardList_RebuildPage,self);guest_call(ctx,PSO3_TWindowBase_SetFlag10,self);
    set_fpr(ctx,1,g_f32(ctx,GUEST_R2-POOL_COMLIST_SCROLL_X));set_fpr(ctx,2,g_f32(ctx,GUEST_R2-POOL_COMLIST_SCROLL_Y));guest_call(ctx,PSO3_TWindow_SetScrollBottom,self);guest_call(ctx,PSO3_TWindow_SetFlag30Bit19,self);ctx->gpr[3]=self;
}

/** 80178950 PSO3_TWindowSubComCardList_BuildMenu (65 instructions). Room-member variant. */
void port_TWindowSubComCardList_BuildMenu(CPUState* ctx){
    /* room-member variant: same base menu as the lobby list */
    u32 self=ctx->gpr[3],room=ctx->gpr[5],kind=ctx->gpr[6],flag=ctx->gpr[7];guest_call(ctx,PSO3_TWindowMenu_Ctor,self,7,4,ctx->gpr[4]);
    g_w32(ctx,self+OBJ_VTABLE,VTABLE_TWindowSubComCardList);g_w32(ctx,self,g_u32(ctx,G_TWINDOWSUBCOMCARDLIST_CLASS_NAME_PTR));comlist38(ctx,self,(s32)guest_call(ctx,PSO3_LobbySlot_IsValid_Thunk,room,kind));
    g_w32(ctx,self+COMLIST_ROOM,room);g_w32(ctx,self+COMLIST_SLOTS,0);g_w32(ctx,self+COMLIST_COUNT,kind);g_w8(ctx,self+COMLIST_EMPTY_MODE,flag);comtail38(ctx,self);
}

/* INFOBOARD_REC fields (named in readability round 3). */
enum {
    INFOBOARD_REC_ENABLED = 0x10,   /* s8 nonzero = selectable entry, zero = disabled */
};

/** 801CBC18 PSO3_TWindowSubInformationBoard_CreatePlayerList (65 instructions). Board records of 0xBC bytes. */
void port_TWindowSubInformationBoard_CreatePlayerList(CPUState* ctx){
    u32 d=guest_call(ctx,PSO3_TWindowSubInformationBoard_GetBoardData);if(!d){ctx->gpr[3]=0;return;}
    u32 t=guest_call(ctx,PSO3_Text_GetGroup2,0x4C),pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0xAE),w=guest_call(ctx,PSO3_TWindowMenu_CreateWithScroll_Thunk,pos,0xC,t);s32 n=(s32)g_u8(ctx,d+1);u32 rec=d+4;
    for(s32 i=0;i<n;++i,rec+=0xBC)guest_call(ctx,g_s8(ctx,rec+INFOBOARD_REC_ENABLED)?PSO3_TWindow_AddItem:PSO3_TWindow_AddItemDisabled,w,rec,0x16,(u32)i);
    if((s16)guest_call(ctx,PSO3_Object_GetSignedHalf76,w)<=0)guest_call(ctx,PSO3_TWindow_AddItemDisabled,w,guest_call(ctx,PSO3_Text_GetGroup2,0xF6),6,0xFFFFFFFFu);
    guest_call(ctx,PSO3_TWindowBase_SetFlag10,w);set_fpr(ctx,1,g_f32(ctx,GUEST_R2-POOL_BOARD_SCROLL_X));set_fpr(ctx,2,g_f32(ctx,GUEST_R2-POOL_BOARD_SCROLL_Y));guest_call(ctx,PSO3_TWindow_SetScrollBottom,w);guest_call(ctx,PSO3_TWindow_SetFlag30Bit19,w);ctx->gpr[3]=w;
}

/** 8015CBD8 PSO3_TWindowGetComCard_Ctor (65 instructions). */
void port_TWindowGetComCard_Ctor(CPUState* ctx){
    u32 self=ctx->gpr[3];guest_call(ctx,PSO3_TObject_Ctor_80134A60);g_w32(ctx,self+OBJ_VTABLE,VTABLE_TWindowGetComCard);g_w32(ctx,self,g_u32(ctx,G_TWINDOWGETCOMCARD_CLASS_NAME_PTR));
    /* message window with the two default texts */
    g_w32(ctx,self+GETCOMCARD_MESSAGE,guest_call(ctx,PSO3_TWindowMessage_New_b,G_GETCOMCARD_MSG_POS,G_GETCOMCARD_MSG_SIZE,1));g_w32(ctx,self+0x20,0);
    /* a player slot exists: "<name><text 0x65>" line; else the fallback text 0x66 with a 900-frame timeout */
    if(guest_call(ctx,PSO3_Lobby_GetPlayerSlot_Thunk)){u32 s=guest_call(ctx,PSO3_Global_GetAddr466f70);guest_call(ctx,PSO3_StrBuf_Reset);guest_call(ctx,PSO3_Object_GetAt8E,s);guest_call(ctx,PSO3_StrBuf_Append);
        guest_call(ctx,PSO3_Text_GetGroup2,0x65);guest_call(ctx,PSO3_StrBuf_Append);u32 b=guest_call(ctx,PSO3_StrBuf_GetBase);guest_call(ctx,PSO3_TWindow_AddLine,g_u32(ctx,self+GETCOMCARD_MESSAGE),b,2);g_w32(ctx,self+GETCOMCARD_TIMEOUT,0);}
    else{u32 t=guest_call(ctx,PSO3_Text_GetGroup2,0x66);guest_call(ctx,PSO3_TWindow_AddLine,g_u32(ctx,self+GETCOMCARD_MESSAGE),t,0);g_w32(ctx,self+GETCOMCARD_TIMEOUT,0x384);}
    /* clear the area warp flags of the local player object and apply the window presets */
    u32 p=guest_call(ctx,PSO3_TObjPlayer_GetBySlot_800D7910,g_u32(ctx,G_GAME_HUD_SEAT));if(p)guest_call(ctx,PSO3_TObjAreaWarp_ClearAndOrFlags,p);
    guest_call(ctx,PSO3_Window_ApplyPreset8045af18_8015536C,g_u32(ctx,G_GAME_HUD_SEAT));guest_call(ctx,PSO3_Window_ApplyPreset_ThunkI,g_u32(ctx,G_GAME_HUD_SEAT));ctx->gpr[0]=0;g_w32(ctx,self+0x24,0);ctx->gpr[3]=self;
}

/* TWindowMainMenu fields (named in readability round 3). */
enum {
    SCROLLMENU_PLAYER = 0x20,   /* u32: player index (main menu +0x60 passed on) */
    SCROLLMENU_PARENT = 0x24,   /* ptr: parent main menu window (scrolling option menu object) */
};

/** 8017A0BC PSO3_TWindowMainMenu_BuildScrollingWindow (65 instructions). Four-item scrolling menu at layout widget0x15. */
void port_TWindowMainMenu_BuildScrollingWindow(CPUState* ctx){
    u32 self=ctx->gpr[3],t=guest_call(ctx,PSO3_Text_GetGroup2,0x59),pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0x15),w=guest_call(ctx,PSO3_TWindowMenu_CreateWithScroll,pos,7,t,g_u32(ctx,self+SCROLLMENU_PLAYER));
    static const u32 it[4][2]={{0x9D,0},{0xA1,4},{0xA2,5},{0xA4,6}};for(int i=0;i<4;++i)guest_call(ctx,PSO3_TWindow_AddItem,w,guest_call(ctx,PSO3_Text_GetGroup2,it[i][0]),6,it[i][1]);
    guest_call(ctx,PSO3_TWindowBase_SetFlag10,w);set_fpr(ctx,1,g_f32(ctx,GUEST_R2-0x59A8));guest_call(ctx,PSO3_TWindow_SetScrollTop,w);guest_call(ctx,PSO3_TWindow_LayoutEntriesScroll,w);
    guest_call(ctx,PSO3_TWindowMainMenu_GetScrollOffset,g_u32(ctx,self+SCROLLMENU_PARENT),0);guest_call(ctx,PSO3_TWindowBase_SetPriorityAndReinsert,w);guest_call(ctx,PSO3_TWindow_SetFlag30Bit19,w);ctx->gpr[3]=w;
}

/* TWindowKeyBoardSoft fields (named in readability round 3). */
enum {
    KB_PAGE_SLIDE = 0x6C,   /* f32 page-flip slide offset (+10.0 next page, -10.0 prev), decays */
};

/** 8016827C PSO3_TWindowKeyBoardSoft_InputSwitchPage (66 instructions). L/R cycle the page within its range. */
void port_TWindowKeyBoardSoft_InputSwitchPage(CPUState* ctx){
    /* L/R pressed: play sound, get the page range, step the page and wrap inside the range */
    u32 self=ctx->gpr[3],pad=G_PAD_STATE+ctx->gpr[4]*0x50;if(!guest_call(ctx,PSO3_Pad_IsPressed,pad,PAD_PAGE_EITHER))return;u32 sp=port_frame_enter(ctx,0x20);
    guest_call(ctx,PSO3_SE_Play_80130608,0x51433,0,0,0);guest_call(ctx,PSO3_TWindowKeyBoardSoft_GetPageRange,self,sp+0xC,sp+8);
    if(guest_call(ctx,PSO3_Pad_IsPressed,pad,PAD_PAGE_NEXT)){g_w32(ctx,self+KB_PAGE_SLIDE,g_u32(ctx,GUEST_R2-0x5D00));g_w8(ctx,self+KB_PAGE,g_u8(ctx,self+KB_PAGE)+1);}
    if(guest_call(ctx,PSO3_Pad_IsPressed,pad,PAD_PAGE_PREV)){g_w32(ctx,self+KB_PAGE_SLIDE,g_u32(ctx,GUEST_R2-0x5CFC));g_w8(ctx,self+KB_PAGE,g_u8(ctx,self+KB_PAGE)-1);}
    s32 lo=(s32)g_u32(ctx,sp+0xC),hi=(s32)g_u32(ctx,sp+8);if(g_s8(ctx,self+KB_PAGE)<lo)g_w8(ctx,self+KB_PAGE,(u32)hi);if(g_s8(ctx,self+KB_PAGE)>hi)g_w8(ctx,self+KB_PAGE,(u32)lo);
    guest_call(ctx,PSO3_TWindowKeyBoardSoft_UpdateInputMode,self);port_frame_leave(ctx,0x20);
}

/* TPairText fields (named in readability round 3). */
enum {
    PAIRTEXT_VALUE = 0x20,   /* TPairText entry: value text pointer */
};

/** 8016263C PSO3_TPairText_DrawPairText (67 instructions). Label, separator and value at the entry position. */
void port_TPairText_DrawPairText(CPUState* ctx){
    /* skip when flag 4 is clear or the entry is hidden (negative +0x30) */
    u32 self=ctx->gpr[3],o=ctx->gpr[4];if(!guest_call(ctx,PSO3_TPairText_TestFlag4))return;if((s32)g_u32(ctx,o+0x30)<0)return;u32 sp=port_frame_enter(ctx,0x20);
    /* label position = entry position + window origin */
    write_f32(ctx,sp+8,(f32)(g_f32(ctx,o+0x10)+g_f32(ctx,self+0xC)));write_f32(ctx,sp+0xC,(f32)(g_f32(ctx,o+0x14)+g_f32(ctx,self+0x10)));
    set_fpr(ctx,3,g_f32(ctx,GUEST_R2-0x5D74));set_fpr(ctx,2,g_f32(ctx,GUEST_R2-0x5D6C));set_fpr(ctx,1,(f32)(g_f32(ctx,GUEST_R2-0x5D74)/(f32)(g_f32(ctx,GUEST_R2-0x5D70)+g_f32(ctx,o+0x38))));
    /* draw the label text, a separator unless flag 0x10 is set, then the value text */
    guest_call(ctx,PSO3_UI_SetPending4F98_801599CC,o,1,1);set_fpr(ctx,1,g_f32(ctx,GUEST_R2-0x5D6C));set_fpr(ctx,2,g_f32(ctx,GUEST_R2-0x5D80));guest_call(ctx,PSO3_Font_DrawText_8015961C,sp+8,g_u32(ctx,self+PAIRTEXT_VALUE),g_u32(ctx,self+0x28),1);
    if(!(g_u16(ctx,self+2)&0x10)){write_f32(ctx,sp+8,(f32)(g_f32(ctx,sp+8)+g_f32(ctx,GUEST_R2-0x5D68)));set_fpr(ctx,1,g_f32(ctx,GUEST_R2-0x5D6C));set_fpr(ctx,2,g_f32(ctx,GUEST_R2-0x5D80));
        guest_call(ctx,PSO3_Font_DrawText_8015961C,sp+8,GUEST_R2-0x5D64,g_u32(ctx,self+0x28),0);}
    write_f32(ctx,sp+8,(f32)(g_f32(ctx,sp+8)+g_f32(ctx,GUEST_R2-0x5D60)));set_fpr(ctx,1,g_f32(ctx,GUEST_R2-0x5D6C));set_fpr(ctx,2,g_f32(ctx,GUEST_R2-0x5D80));
    guest_call(ctx,PSO3_Font_DrawText_8015961C,sp+8,g_u32(ctx,self+0x24),g_u32(ctx,self+0x28),1);port_frame_leave(ctx,0x20);
}

/* sort comparator through vtable slot 8 (vtable at +0x18) */
static u32 cmp38(CPUState* ctx,u32 self,u32 a,u32 b){u32 fn=g_u32(ctx,g_u32(ctx,self+0x18)+8);ctx->gpr[12]=fn;ctx->ctr=fn;return guest_call(ctx,fn,self,a,b,g_u32(ctx,self+4),g_u32(ctx,self+0xC),0);}

/** 802F95A0 PSO3_VSortList_QuickSort (68 instructions). Middle pivot moved to the end. */
void port_VSortList_QuickSort(CPUState* ctx){
    u32 self=ctx->gpr[3];s32 lo=(s32)ctx->gpr[4],hi=(s32)ctx->gpr[5];if(lo>=hi)return;
    /* median-of-middle pivot moved to the end, then partition */
    guest_call(ctx,PSO3_List_SwapRecords,self,(u32)((lo+hi)/2),(u32)hi);s32 i=lo-1,j=hi;
    do{do ++i;while(cmp38(ctx,self,(u32)i,(u32)hi));
       for(;;){--j;if(j<=i)break;if(!cmp38(ctx,self,(u32)hi,(u32)j))break;}
       if(i<j)guest_call(ctx,PSO3_List_SwapRecords,self,(u32)i,(u32)j);}while(j>i);
    /* pivot into place and recurse on both halves */
    guest_call(ctx,PSO3_List_SwapRecords,self,(u32)i,(u32)hi);guest_call(ctx,PSO3_VSortList_QuickSort,self,(u32)lo,(u32)(i-1));guest_call(ctx,PSO3_VSortList_QuickSort,self,(u32)(i+1),(u32)hi);
}

/** 802951E8 PSO3_UiFade_Start (68 instructions). Fade-in (mode1) or fade-out colour pairs copied to the original frame. */
void port_UiFade_Start(CPUState* ctx){
    /* mode 1 uses the fade-in colour pairs, otherwise fade-out; copy both pairs to the frame */
    u32 self=ctx->gpr[3],in=ctx->gpr[4]==1,len=ctx->gpr[5],sp=port_frame_enter(ctx,0x60),a=in?G_UI_FADE_IN_RGBA_PAIR:G_UI_FADE_OUT_RGBA_PAIR,b=a+0x10;
    u32 da=sp+(in?0x38:0x18),db=sp+(in?0x28:8);for(u32 i=0;i<16;i+=4){g_w32(ctx,da+i,g_u32(ctx,a+i));g_w32(ctx,db+i,g_u32(ctx,b+i));}
    /* store mode, reset the timer, hand the colour pairs and length to the particle controller */
    g_w32(ctx,self+0x1C,in);g_w32(ctx,self+0x20,0);ctx->gpr[0]=0;guest_call(ctx,PSO3_ParticleCtrl_CopyRgba_Thunk,self+0x24,da,db,len);port_frame_leave(ctx,0x60);
}

/* TAeLayer fields (named in readability round 3). */
enum {
    AE_ELEM = 0x1C,   /* layout element embedded in an Ae layer */
};

/** 80287A18 PSO3_TCDeckEdit_SubMenu_SelectChara_FadeOutLayers (69 instructions). */
void port_TCDeckEdit_SubMenu_SelectChara_FadeOutLayers(CPUState* ctx){
    /* one-time init of a function-local static (fade step 1.0) */
    u32 self=ctx->gpr[3];if(!g_s8(ctx,G_SELCHARA_FADE_STEP_INIT)){g_w8(ctx,G_SELCHARA_FADE_STEP_INIT,1);g_w32(ctx,G_SELCHARA_FADE_STEP,g_u32(ctx,GUEST_R2-POOL_CHARA_FADE_ONE));}
    /* only while the fade-out flag 0x10 is set */
    u32 f=g_u32(ctx,self+SELCHARA_FLAGS)&0x10;ctx->gpr[0]=f;if(!f)return;
    /* push the current fade alpha into the six layers */
    static const u32 l[]={SELCHARA_HEAD_LAYER_A,SELCHARA_HEAD_LAYER_C,SELCHARA_HEAD_LAYER_B,SELCHARA_NAME_LAYER,SELCHARA_TEXT_LAYER,SELCHARA_TYPE_LAYER};for(int i=0;i<6;++i){u32 o=g_u32(ctx,self+l[i]);if(o)guest_call(ctx,PSO3_AeObj_UpdateParticleCtrl34_8024F2A0,o+AE_ELEM,self+SELCHARA_FADE_ALPHA);}
    /* alpha minus the step, floor at zero */
    f64 v=(f32)(g_f32(ctx,self+SELCHARA_FADE_ALPHA)-g_f32(ctx,G_SELCHARA_FADE_STEP)),z=g_f32(ctx,GUEST_R2-POOL_CHARA_FADE_ZERO);write_f32(ctx,self+SELCHARA_FADE_ALPHA,v);set_fpr(ctx,1,v);set_fpr(ctx,0,z);
    if(v<z||v==z){g_w32(ctx,self+SELCHARA_FADE_ALPHA,g_u32(ctx,GUEST_R2-POOL_CHARA_FADE_ZERO));g_w32(ctx,self+SELCHARA_FLAGS,g_u32(ctx,self+SELCHARA_FLAGS)|0x20);}
}

/** 801760E8 PSO3_TWindowMainMenu_BuildCounterMenu (69 instructions). Records newest first; keeps the cursor on the same id. */
void port_TWindowMainMenu_BuildCounterMenu(CPUState* ctx){
    u32 w=ctx->gpr[4],cur=guest_call(ctx,PSO3_Window_GetCurrentEntry,w);s32 sel=-1;guest_call(ctx,PSO3_Global_Clear4fc4Bit1);u32 c=guest_call(ctx,PSO3_TWindowMainMenu_GetCounter7c,w);guest_call(ctx,PSO3_TWindowMenu_ClearItems,w);
    s32 n=(s32)guest_call(ctx,PSO3_Global_Get4fdc),top=n-1;
    for(s32 k=n-1;k>=0;--k){u32 rec=guest_call(ctx,PSO3_Table_GetRecordBc,(u32)k),id=guest_call(ctx,PSO3_Object_Get4E),tx=guest_call(ctx,PSO3_Object_GetAt8D,rec);
        guest_call(ctx,PSO3_TWindow_AddItem,w,tx,7,id);if(guest_call(ctx,PSO3_Object_Get4E,rec)==cur)sel=(s16)(top-k);}
    if(n<=0)guest_call(ctx,PSO3_TWindow_AddItemDisabled,w,guest_call(ctx,PSO3_Text_GetGroup2,0xF8),6,0xFFFFFFFFu);
    set_fpr(ctx,1,g_f32(ctx,GUEST_R2-0x5A14));guest_call(ctx,PSO3_TWindow_SetScrollTop,w);guest_call(ctx,PSO3_TWindowMenu_SetCursorClamped,w,sel==-1?c:(u32)sel);
}

/* TCDeckEdit_SubMenu_SelectCard fields (named in readability round 3). */
enum {
    DECKEDIT_PACKAGE = 0x24C8,   /* ptr: Ae package of the screen (0 = none) */
    SELCARD_GLOBAL_HELD = 0x3C,   /* u32 nonzero: dtor runs DeleteGlobal42A0 */
    SUBDECK_DECK = 0x1900,   /* ptr: deck being edited (0 = none) */
    SUBDECK_OWNED_COUNTS = 0x48,   /* ptr: object with the per-card owned counts */
    SUBDECK_PAD_SLOT = 0xC20,   /* u32 controller slot of the editing player */
    SUBDECK_DECK_TYPE = 0xC24,   /* s32 deck type of the edited deck, -1 = none */
    SUBDECK_USED_COPY = 0x50,   /* copy of the owned counts table (0xBC4 bytes) */
    SELCARD_CARD_LIST = 0xC38,   /* u32[25] card ids copied from the caller list */
    SELCARD_CARD_LIST_COUNT = 0xC9C,   /* s32 number of entries in the list at +0xC38 */
};

/** 80284CDC PSO3_TCDeckEdit_SubMenu_SelectCard_Ctor (69 instructions). Ninth argument on the caller's stack. */
void port_TCDeckEdit_SubMenu_SelectCard_Ctor(CPUState* ctx){
    u32 self=ctx->gpr[3],mode=ctx->gpr[4],a6=ctx->gpr[6],a7=ctx->gpr[7],cards=ctx->gpr[8],n=ctx->gpr[9],src=ctx->gpr[10],flag=g_u32(ctx,ctx->gpr[1]+8);
    /* base object, vtable, small data slot */
    guest_call(ctx,PSO3_TObject_Ctor_80134A60,self,ctx->gpr[5]);g_w32(ctx,self+OBJ_VTABLE,VTABLE_TCDeckEdit_SubMenu_SelectCard);g_w32(ctx,self,g_u32(ctx,G_CLASSNAME_TCDECKEDIT_SUBMENU_SELECTCARD));
    /* clear counters and selection fields */
    g_w32(ctx,self+DECKEDIT_PACKAGE,0);g_w32(ctx,self+SELCARD_INPUT_MODE,mode);g_w32(ctx,self+SELCARD_FLAGS,0);g_w32(ctx,self+SELCARD_GLOBAL_HELD,0);g_w32(ctx,self+SUBDECK_DECK,0);
    g_w32(ctx,self+SUBDECK_OWNED_COUNTS,a6);g_w32(ctx,self+SUBDECK_PAD_SLOT,a7);g_w32(ctx,self+SUBDECK_DECK_TYPE,0xFFFFFFFFu);g_w32(ctx,self+0x44,0);
    /* flag from the caller stack sets a bit in +0x2558; then reset all fields */
    if(flag)guest_call(ctx,PSO3_Object_Set2558Bit4,self);guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectCard_ResetFields,self);
    /* card counts: copy from the caller buffer or dump the current counts */
    if(src)guest_call(ctx,SDK_memmove,self+SUBDECK_USED_COPY,src,0xBC4);else guest_call(ctx,PSO3_CardCount_DumpAll,g_u32(ctx,self+SUBDECK_OWNED_COUNTS),self+SUBDECK_USED_COPY);
    if(cards){guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectCard_TallyCardCounts,self,cards,n,self+DECKEDIT_CARD_COUNTS);u32 m=g_u32(ctx,self+SELCARD_INPUT_MODE);if(m==1||m==4){guest_call(ctx,SDK_memmove,self+SELCARD_CARD_LIST,cards,0x64);g_w32(ctx,self+SELCARD_CARD_LIST_COUNT,n);}}
    ctx->gpr[3]=self;
}

/** 80150DA4 PSO3_Rand_SelectValue (70 instructions). Idle-animation timer state machine (rand delay, then grow). */
void port_Rand_SelectValue(CPUState* ctx){
    /* idle timer state at small-data -0x4FCC: 0 pick random delay, 1 count down, 2 grow */
    u32 sp=port_frame_enter(ctx,0x20);s32 s=(s32)g_u16(ctx,G_WINDOW_IDLE_ANIM_STATE);ctx->gpr[0]=(u32)s;
    if(s==0){u32 r=guest_call(ctx,SDK_rand),lo=r^0x80000000u;g_w32(ctx,sp+0xC,lo);g_w32(ctx,sp+8,0x43300000u);g_w16(ctx,G_WINDOW_IDLE_ANIM_STATE,1);
        f64 f2=i2f38(ctx,lo,G_F64_I2D_BIAS),f1=(f32)(g_f32(ctx,GUEST_R2-0x61BC)*f2),c=g_f32(ctx,GUEST_R2-0x61C0),f0=fma38(ctx,c,f1,c,0,0);
        set_fpr(ctx,2,f2);set_fpr(ctx,1,f1);u64 bits;union{u64 u;f64 d;}x;if(ppc_fctiw(ctx,f0,true,&bits)){x.u=bits;ctx->fpr[0]=x.d;}else x.d=f0;
        g_w32(ctx,sp+0x10,(u32)(x.u>>32));g_w32(ctx,sp+0x14,(u32)x.u);g_w16(ctx,G_WINDOW_IDLE_ANIM_TIMER,(u32)x.u);ctx->gpr[4]=0x803F0000u;s=1;}
    /* state 1: count the delay down; below zero switch to state 2 */
    if(s==1){s32 v=g_s16(ctx,G_WINDOW_IDLE_ANIM_TIMER);ctx->gpr[4]=(u32)v;ctx->gpr[3]=(u32)(v-1);g_w16(ctx,G_WINDOW_IDLE_ANIM_TIMER,(u32)(v-1));
        if(v<0){ctx->gpr[3]=0;ctx->gpr[0]=2;g_w16(ctx,G_WINDOW_IDLE_ANIM_TIMER,0);g_w16(ctx,G_WINDOW_IDLE_ANIM_STATE,2);}else ctx->gpr[0]=(u32)v;}
    /* state 2: grow the value each frame; reset to state 0 when the limit is reached */
    else if(s==2){g_w16(ctx,G_WINDOW_IDLE_ANIM_TIMER,(u32)g_s16(ctx,G_WINDOW_IDLE_ANIM_TIMER)+1);set_fpr(ctx,1,g_f32(ctx,GUEST_R2-0x61B8));guest_call(ctx,0x803846F8);
        u32 lo=(u32)g_s16(ctx,G_WINDOW_IDLE_ANIM_TIMER)^0x80000000u;g_w32(ctx,sp+0x10,0x43300000u);g_w32(ctx,sp+0x14,lo);
        f64 f3=i2f38(ctx,lo,G_F64_I2D_BIAS),f4=g_f32(ctx,GUEST_R2-0x61C8),f2=g_f32(ctx,GUEST_R2-0x6248),lim=g_f32(ctx,GUEST_R2-0x61B4);
        f64 f1=(f32)(f2*fma38(ctx,f4,ctx->fpr[1],f3,1,1));set_fpr(ctx,3,f3);set_fpr(ctx,4,f4);set_fpr(ctx,2,f2);set_fpr(ctx,0,lim);set_fpr(ctx,1,f1);ctx->gpr[3]=0x803F0000u;ctx->gpr[4]=lo^0x80000000u;
        if(f1>lim||f1==lim){ctx->gpr[0]=0;g_w16(ctx,G_WINDOW_IDLE_ANIM_STATE,0);}else ctx->gpr[0]=lo;}
    port_frame_leave(ctx,0x20);
}

/** 8016C090 PSO3_TWindowMenu_FitToEntries (70 instructions). Widest entry and summed heights. */
void port_TWindowMenu_FitToEntries(CPUState* ctx){
    u32 self=ctx->gpr[3];f64 w=g_f32(ctx,GUEST_R2-0x5C90),h=w,gap=g_f32(ctx,GUEST_R2-0x5C74);
    union{u64 u;f64 d;}lim={((u64)g_u32(ctx,G_F64_MENU_MIN_HEIGHT)<<32)|g_u32(ctx,0x803F32F4u)};
    for(u32 i=0;i<(u32)g_s16(ctx,self+WINDOW_MAX_ENTRIES);++i){u32 e=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,i);if(!guest_call(ctx,PSO3_WEntry_GetText))continue;
        f64 ew=g_f32(ctx,e+WENTRY_TEXT_W);if(!(ew<w||ew==w))w=ew;f64 eh=g_f32(ctx,e+WENTRY_HEIGHT);if(!(eh<lim.d||eh==lim.d))h=(f32)(h+(f32)(gap+eh));}
    h=(f32)(h-g_f32(ctx,GUEST_R2-0x5C74));write_f32(ctx,self+WINDOW_CONTENT_H,h);if(g_u32(ctx,self+WINDOW_FLAGS)&WINDOW_FLAG_FRAMED)h=(f32)(h+g_f32(ctx,GUEST_R2-0x5C88));
    f64 a=(f32)(g_f32(ctx,GUEST_R2-0x5C84)+w),b=(f32)(g_f32(ctx,GUEST_R2-0x5C8C)+h);set_fpr(ctx,1,a);set_fpr(ctx,0,b);write_f32(ctx,self+WINDOW_TARGET_W,a);write_f32(ctx,self+WINDOW_TARGET_H,b);
    guest_call(ctx,PSO3_TWindow_SyncRectFromTarget_8014E8F0,self);
}

/* BSTYLE fields (named in readability round 3). */
enum {
    BSTYLE_POS_X = 0x10,   /* f32 draw x offset (Vec2 pos at +0x10) */
    BSTYLE_SCALE_X = 0x28,   /* f32 draw scale x */
    BSTYLE_SCALE_Y = 0x2C,   /* f32 draw scale y */
    BSTYLE_POS_Y = 0x14,   /* f32 draw y offset (Vec2 pos at +0x10) */
};

/* TWindowSubSymbolChatPartsSet fields (named in readability round 3). */
enum {
    PARTS_SCROLL = 0x8C,   /* owned scroll-bar helper (WinScroll) */
};

/** 80182150 PSO3_TWindowSubSymbolChatPartsSet_Render (71 instructions). Draws at the set offset/scale, then restores the rect. */
void port_TWindowSubSymbolChatPartsSet_Render(CPUState* ctx){
    /* copy the draw params offset/scale so they can be restored after drawing */
    u32 self=ctx->gpr[3],sp=port_frame_enter(ctx,0x30),p=guest_call(ctx,PSO3_TWindow_BuildDrawParams_Thunk);guest_call(ctx,PSO3_Vec2_Copy_8002AE98,sp+BSTYLE_POS_X,p+BSTYLE_POS_X);guest_call(ctx,PSO3_Vec2_Copy_8002AE98,sp+8,p+BSTYLE_SCALE_X);
    /* negative flag word: derive the scale from the fade timer */
    if((s32)g_u32(ctx,p+0x30)<0){u32 lo=g_u32(ctx,self+SYMCHAT_FADE_TIMER)^0x80000000u;g_w32(ctx,sp+0x18,0x43300000u);g_w32(ctx,sp+0x1C,lo);
        f64 v=(f32)(i2f38(ctx,lo,G_I2F_BIAS_SYMCHAT_FADE)/g_f32(ctx,GUEST_R2-POOL_SYMCHAT_FADE_END));set_fpr(ctx,0,v);write_f32(ctx,p+BSTYLE_SCALE_X,v);g_w32(ctx,p+BSTYLE_SCALE_Y,g_u32(ctx,p+BSTYLE_SCALE_X));}
    /* draw frame, then apply the set offset and scale to the params */
    guest_call(ctx,PSO3_WinBar_DrawFrame,self,p);write_f32(ctx,p+BSTYLE_POS_X,(f32)(g_f32(ctx,p+BSTYLE_POS_X)+g_f32(ctx,self+PARTSSET_OFFSET_X)));write_f32(ctx,p+BSTYLE_POS_Y,(f32)(g_f32(ctx,p+BSTYLE_POS_Y)+g_f32(ctx,self+PARTSSET_OFFSET_Y)));
    write_f32(ctx,p+BSTYLE_SCALE_X,(f32)(g_f32(ctx,p+BSTYLE_SCALE_X)*g_f32(ctx,self+PARTSSET_SCALE)));write_f32(ctx,p+BSTYLE_SCALE_Y,(f32)(g_f32(ctx,p+BSTYLE_SCALE_Y)*g_f32(ctx,self+PARTSSET_SCALE)));
    /* draw parts and cursor frame, restore offset/scale */
    guest_call(ctx,PSO3_WinParts_UpdateAll,self,self+WINDOW_PARTS,p);guest_call(ctx,PSO3_TWindowSubSymbolChatPartsSet_DrawCursorFrame,self,p);guest_call(ctx,PSO3_Vec2_Copy_8002AE98,p+BSTYLE_POS_X,sp+BSTYLE_POS_X);guest_call(ctx,PSO3_Vec2_Copy_8002AE98,p+BSTYLE_SCALE_X,sp+8);
    guest_call(ctx,PSO3_Thunk_80182978,g_u32(ctx,self+PARTS_SCROLL),p);port_frame_leave(ctx,0x30);
}

/** 8017DF30 PSO3_TWindowSubSymbolChat_CreateMainMenu (71 instructions). Six items at layout widget0x80. */
void port_TWindowSubSymbolChat_CreateMainMenu(CPUState* ctx){
    u32 t=guest_call(ctx,PSO3_Text_GetGroup2,0x4C),pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0x80),w=guest_call(ctx,PSO3_TWindowMenu_CreateWithScroll_Thunk,pos,6,t);
    /* (text id, item id) of the six main menu items */
    static const u32 it[6][2]={{0xCB,6},{0xCC,0xA},{0xCD,0x14},{0xCE,0x22},{0xCF,0x26},{0xD0,0x28}};
    /* add the six items */
    for(int i=0;i<6;++i)guest_call(ctx,PSO3_TWindow_AddItem,w,guest_call(ctx,PSO3_Text_GetGroup2,it[i][0]),6,it[i][1]);
    /* scroll offset from the constant pool, layout, finish flags */
    guest_call(ctx,PSO3_TWindowBase_SetFlag10,w);set_fpr(ctx,1,g_f32(ctx,GUEST_R2-POOL_SYMCHAT_MENU_X));guest_call(ctx,PSO3_TWindow_SetScrollTop,w);guest_call(ctx,PSO3_TWindow_LayoutEntriesScroll,w);guest_call(ctx,PSO3_TWindow_SetFlag30Bit19,w);ctx->gpr[3]=w;
}

/** 8017D204 PSO3_Ui_DrawSprite2DAlt (71 instructions). Fading clipboard sprite; alpha steps of 255 over six frames. */
void port_Ui_DrawSprite2DAlt(CPUState* ctx){
    /* sprite object at +0x34; alpha = frame*255 while frame < 6 (fade-in), else opaque */
    u32 self=ctx->gpr[3],o=g_u32(ctx,self+0x34);ctx->gpr[4]=o;if(!o)return;u32 sp=port_frame_enter(ctx,0x50);s32 k=(s32)g_u32(ctx,o+0x60);u32 color=0xFFFFFFFFu;
    if(k<6){u32 lo=((u32)k*0xFF)^0x80000000u;g_w32(ctx,sp+0x28,0x43300000u);g_w32(ctx,sp+0x2C,lo);
        f64 a=(f32)(g_f32(ctx,GUEST_R2-POOL_CLIP_ALPHA_STEP)*i2f38(ctx,lo,G_I2F_BIAS_SPRITE2D_ALPHA));u64 bits;union{u64 u;f64 d;}x;if(ppc_fctiw(ctx,a,true,&bits)){x.u=bits;ctx->fpr[0]=x.d;}else x.d=a;
        g_w32(ctx,sp+0x30,(u32)(x.u>>32));g_w32(ctx,sp+0x34,(u32)x.u);color=((u32)x.u<<24)|0x00FFFFFFu;}
    /* scale from the clipboard float, then draw the quad with the window icon texture list */
    guest_call(ctx,PSO3_Global_GetFloat4fa4,g_u32(ctx,self+0x24));f64 inv=(f32)(g_f32(ctx,GUEST_R2-0x595C)/ctx->fpr[1]);
    guest_call(ctx,PSO3_Nj_Begin2D_8038D610,1);guest_call(ctx,PSO3_Nj_SetTexList_80388E20,g_u32(ctx,G_GAME_WINICON_TEXLIST));guest_call(ctx,PSO3_Nj_SetSpriteTexAndColor_8038D904,0,color);
    f64 x0=g_f32(ctx,GUEST_R2-0x5958),y0=g_f32(ctx,GUEST_R2-0x5954);write_f32(ctx,sp+8,x0);write_f32(ctx,sp+0xC,y0);
    write_f32(ctx,sp+0x10,(f32)(g_f32(ctx,GUEST_R2-0x5950)+x0));write_f32(ctx,sp+0x14,(f32)(g_f32(ctx,GUEST_R2-0x594C)+y0));
    for(u32 i=0;i<4;++i)g_w32(ctx,sp+0x18+i*4,g_u32(ctx,GUEST_R2-0x5948+i*4));set_fpr(ctx,1,inv);guest_call(ctx,PSO3_Nj_DrawSpriteQuad_8038D670,sp+8);guest_call(ctx,PSO3_Nj_End2D_8038D650);port_frame_leave(ctx,0x50);
}

/** 80288690 PSO3_TCDeckEdit_SubMenu_SelectChara_UpdateHighlightFade (71 instructions). */
void port_TCDeckEdit_SubMenu_SelectChara_UpdateHighlightFade(CPUState* ctx){
    u32 self=ctx->gpr[3];if(!g_u32(ctx,self+SELCHARA_HEAD_LAYER_B))return;
    /* highlight already shown: raise its alpha up to 1.0 */
    if(g_u32(ctx,self+SELCHARA_FLAGS)&8){f64 c=g_f32(ctx,self+SELCHARA_HIGHLIGHT_ALPHA),m=g_f32(ctx,GUEST_R2-POOL_CHARA_FADE_ONE);if(c>=m)return;u32 sp=port_frame_enter(ctx,0x30);
        f64 v=(f32)(c+g_f32(ctx,GUEST_R2-POOL_CHARA_FADE_STEP));write_f32(ctx,self+SELCHARA_HIGHLIGHT_ALPHA,v);if(v>m)write_f32(ctx,self+SELCHARA_HIGHLIGHT_ALPHA,m);
    /* colour block copied from 8041E0E0 with the new alpha, sent to the highlight layer */
        for(u32 i=0;i<16;i+=4)g_w32(ctx,sp+8+i,g_u32(ctx,G_SELCHARA_HIGHLIGHT_VEC_INIT+i));g_w32(ctx,sp+8,g_u32(ctx,self+SELCHARA_HIGHLIGHT_ALPHA));
        guest_call(ctx,PSO3_AeObj_UpdateParticleCtrl34_8024F2A0,g_u32(ctx,self+SELCHARA_SPARKLE_LAYER)+AE_ELEM,sp+8);port_frame_leave(ctx,0x30);return;}
    /* highlight not shown yet: wait until all four tile textures are loaded */
    int ok=1;for(u32 k=0;k<4;++k){u32 id=sc_list_tile(ctx,g_u32(ctx,self+SELCHARA_CARD_ID),k)+1;if(!guest_call(ctx,PSO3_CardModTex_GetTexture_Thunk,3,id,0,0)){ok=0;break;}}
    if(ok)g_w32(ctx,self+SELCHARA_FLAGS,g_u32(ctx,self+SELCHARA_FLAGS)|8);
}

/* TWindowSubSymbolChatFaceType fields (named in readability round 3). */
enum {
    FACETYPE_WIDGET = 0x6C,   /* -> WinScroll widget created in the ctor */
};

/** 8017FA90 PSO3_TWindowSubSymbolChatFaceType_Update (72 instructions). */
void port_TWindowSubSymbolChatFaceType_Update(CPUState* ctx){
    /* restart the fade timer unless the window keeps flag 2 */
    u32 self=ctx->gpr[3],sp=port_frame_enter(ctx,0x20);if(!(g_u32(ctx,self+WINDOW_FLAGS)&2))g_w32(ctx,self+SYMCHAT_FADE_TIMER,0x01000000u);
    /* not confirmed yet: handle cursor input, then confirm and cancel presses (pad or recorded pad) */
    if(!guest_call(ctx,PSO3_TWindowSubSymbolChat_Face_IsConfirmed,self)){guest_call(ctx,PSO3_TWindowSubSymbolChatFaceType_HandleCursorInput,self);
        if(guest_call(ctx,PSO3_Pad_IsPressed,G_PAD_STATE,PAD_CONFIRM)||guest_call(ctx,PSO3_Pad_IsPressedWithStick,G_PAD_RECORD_COPY,PAD_CONFIRM))guest_call(ctx,PSO3_TWindowSubSymbolChatFaceType_OnConfirm,self);
        if(guest_call(ctx,PSO3_Pad_IsPressed,G_PAD_STATE,PAD_CANCEL)||guest_call(ctx,PSO3_Pad_IsPressedWithStick,G_PAD_RECORD_COPY,PAD_CANCEL))guest_call(ctx,PSO3_TWindowSubSymbolChatFaceType_OnCancel,self);}
    /* fade timer as double; once it reaches the threshold the confirmed object is processed */
    u32 lo=g_u32(ctx,self+SYMCHAT_FADE_TIMER)^0x80000000u;g_w32(ctx,sp+8,0x43300000u);g_w32(ctx,sp+0xC,lo);f64 v=i2f38(ctx,lo,G_I2D_MAGIC_803F3718),m=g_f32(ctx,GUEST_R2-POOL_SYMCHAT_FACE_FADE_END);
    set_fpr(ctx,1,v);set_fpr(ctx,0,m);if(v>m||v==m)guest_call(ctx,PSO3_Object_ProcessQ,g_u32(ctx,self+FACETYPE_WIDGET));
    /* draw the window and its parts */
    guest_call(ctx,PSO3_TWindow_Thunk150ebc,self);guest_call(ctx,PSO3_WinParts_DrawAll,self,self+WINDOW_PARTS);port_frame_leave(ctx,0x20);
}

/* TWindowEffectLight fields (named in readability round 3). */
enum {
    EFFECTLIGHT_ARG = 0x28,   /* u32 constructor argument, the owner player slot */
    EFFECTLIGHT_KIND = 0x24,   /* u16 effect kind 0-6 (glow colours / streaks) */
};

/** 80198F18 PSO3_TWindowEffectLight_Render (72 instructions). Effect kinds 0-6 via the original table 80466880. */
void port_TWindowEffectLight_Render(CPUState* ctx){
    u32 self=ctx->gpr[3];if(!guest_call(ctx,PSO3_UiLayout_IsFlag0Clear))return;
    /* split screen: draw only for the player whose slot matches */
    if(guest_call(ctx,PSO3_SplitScreen_IsActive_800C64F0)){guest_call(ctx,PSO3_Battle_GetLocalPlayerIndexEx_800C66E0);u32 s=guest_call(ctx,PSO3_Lobby_GetNthPlayerSlot)&0xFFFF;if(g_u32(ctx,self+EFFECTLIGHT_ARG)!=s)return;}
    guest_call(ctx,PSO3_Fog_Disable_800FB938);guest_call(ctx,PSO3_Gx_ResetFullScreenView_8001E7A8);guest_call(ctx,PSO3_Nj_SetAlphaBlendDefault_8009F5B8);guest_call(ctx,PSO3_Nj_Begin2D_8038D610,1);guest_call(ctx,PSO3_Nj_SetTexList_80388E20,g_u32(ctx,G_GAME_WINICON_TEXLIST));
    /* kinds 0-2: glow in a fixed colour; kinds 3-6: streak with a pool float */
    u32 k=(u32)g_s16(ctx,self+EFFECTLIGHT_KIND);static const u32 col[3]={0x0000AA0Eu,0x00FF2417u,0x00FFFFFFu};static const u32 fk[4]={0x52EC,0x52B8,0x52B4,0x52B0};
    if(k<3)guest_call(ctx,PSO3_TWindowEffectLight_DrawGlow,self,col[k]);else if(k<=6){set_fpr(ctx,1,g_f32(ctx,GUEST_R2-fk[k-3]));guest_call(ctx,PSO3_TWindowEffectLight_DrawStreak,self);}
    guest_call(ctx,PSO3_Nj_End2D_8038D650);guest_call(ctx,PSO3_Nj_SetBlendSrcAlpha_8009F584);guest_call(ctx,PSO3_Gx_ApplyScreenShift_8001E674);guest_call(ctx,PSO3_Fog_Enable_800FB95C);
}

/* TWindowSubSymbolChatHelp fields (named in readability round 3). */
enum {
    SYMCHATHELP_SECOND = 0x6C,   /* second ctor argument (pointer to mode word; 1 = alternate glyph) */
};

/** 8017FEE4 PSO3_TWindowSubSymbolChatHelp_DrawButtonGlyph (73 instructions). UVs from 803F376C; glyph2 becomes6 in mode1. */
void port_TWindowSubSymbolChatHelp_DrawButtonGlyph(CPUState* ctx){
    u32 self=ctx->gpr[3],a=ctx->gpr[4],idx=ctx->gpr[5],col=ctx->gpr[6],g=idx;if(idx==2&&g_u32(ctx,g_u32(ctx,self+SYMCHATHELP_SECOND))==1)g=6;
    u32 sp=port_frame_enter(ctx,0x50),t=G_SYMCHAT_HELP_GLYPH_TABLE+(g<<3);f64 inv=(f32)(g_f32(ctx,GUEST_R2-0x58E0)/(f32)(g_f32(ctx,GUEST_R2-0x58DC)+g_f32(ctx,a+0x38)));
    guest_call(ctx,PSO3_Nj_SetColorARGB_8038D954,col);f64 f5=g_f32(ctx,GUEST_R2-0x58B0),c=g_f32(ctx,GUEST_R2-0x58AC),k=g_f32(ctx,GUEST_R2-0x58A8),x=(f32)(f5+g_f32(ctx,a+0x10));
    u32 lo=idx^0x80000000u;g_w32(ctx,sp+0x2C,lo);g_w32(ctx,sp+0x28,0x43300000u);f64 y=fma38(ctx,f5,i2f38(ctx,lo,G_I2D_MAGIC_803F37A8),g_f32(ctx,a+0x14),0,0),u0=g_f32(ctx,t),v0=g_f32(ctx,t+4);
    write_f32(ctx,sp+8,x);write_f32(ctx,sp+0xC,y);write_f32(ctx,sp+0x10,(f32)(c+x));write_f32(ctx,sp+0x14,(f32)(f5+y));
    write_f32(ctx,sp+0x18,(f32)(u0*k));write_f32(ctx,sp+0x1C,(f32)(v0*k));write_f32(ctx,sp+0x20,(f32)((f32)(c+u0)*k));write_f32(ctx,sp+0x24,(f32)((f32)(f5+v0)*k));
    guest_call(ctx,PSO3_Window_ScaleRect_801585A0,a,sp+8);set_fpr(ctx,1,inv);guest_call(ctx,PSO3_Nj_DrawSpriteQuad_8038D670,sp+8);port_frame_leave(ctx,0x50);
}

/* release the object at `field` with `fn` and forget it */
static void rel38(CPUState* ctx,u32 self,u32 field,u32 fn){u32 o=g_u32(ctx,self+field);if(o){guest_call(ctx,fn,o);ctx->gpr[0]=0;g_w32(ctx,self+field,0);}}

/* TCShopTradeSequence fields (named in readability round 3). */
enum {
    TRADESEQ_CHILD = 0x54,   /* child object deleted at teardown */
};

/** 80299630 PSO3_TCShopTradeSequence_Dtor (73 instructions). Marks the NPC area state2 at 804F2538. */
void port_TCShopTradeSequence_Dtor(CPUState* ctx){
    u32 self=ctx->gpr[3],flag=ctx->gpr[4];if(!self)return;g_w32(ctx,self+OBJ_VTABLE,VTABLE_TCShopTradeSequence);
    /* release the child objects and windows in reverse creation order */
    u32 x=g_u32(ctx,self+TRADESEQ_CHILD);if(x)g_w32(ctx,x+0x28,0);rel38(ctx,self,0x50,PSO3_UIObject_MarkForDelete_80017B74);rel38(ctx,self,0x54,PSO3_UIObject_MarkForDelete_80017B74);guest_call(ctx,PSO3_Window_CloseViaThunk7Alt,self);
    rel38(ctx,self,0x4C,PSO3_UIObject_MarkForDelete_80017B74);rel38(ctx,self,0x48,PSO3_Window_Close);rel38(ctx,self,0x44,PSO3_Window_Close);rel38(ctx,self,0x40,PSO3_Window_Close);
    /* mark the NPC area state as 2, run the base destructor, free when flagged */
    u32 a=guest_call(ctx,PSO3_TShopSequence_GetNpcAreaId,self);g_w32(ctx,G_SHOP_TRADE_MODE_BY_AREA+(a<<2),2);guest_call(ctx,PSO3_TShopSequence_Dtor,self,0);if((s16)flag>0)guest_call(ctx,PSO3_Heap_Free,self);ctx->gpr[3]=self;
}

/** 8028856C PSO3_TCDeckEdit_SubMenu_SelectChara_UpdateCardPreview (73 instructions). Layout slot 8 or 0x18. */
void port_TCDeckEdit_SubMenu_SelectChara_UpdateCardPreview(CPUState* ctx){
    u32 self=ctx->gpr[3];if(!g_u32(ctx,self+SELCHARA_CONTROL))return;u32 l=g_u32(ctx,self+SELCHARA_TEXT_LAYER);if(!l)return;
    /* preview slot 8 or 0x18 */
    u32 slot=g_u32(ctx,self+SELCHARA_FRAME_LAYER)?0x18:8;s32 idx=(s32)g_u32(ctx,self+SELCHARA_CARD_ID);
    /* card selected: show it in the help panel and bind its sprite to the layout slot */
    if(idx!=-1&&!(g_u32(ctx,self+SELCHARA_FLAGS)&2)){guest_call(ctx,PSO3_TCardHelpPanel_ShowCard,g_u32(ctx,self+SELCHARA_CONTROL),sc_list_card(ctx,(u32)idx));
        u32 o=guest_call(ctx,PSO3_Object_GetField24IfFlag,g_u32(ctx,self+SELCHARA_CONTROL));if(o)o+=0x1C;guest_call(ctx,PSO3_LayoutElem_SetAeSprite,g_u32(ctx,self+SELCHARA_TEXT_LAYER)+AE_ELEM,slot,o,0);}
    /* nothing selected: clear the slot */
    else guest_call(ctx,PSO3_LayoutElem_Clear_8024EEE4,l+AE_ELEM,slot);
}

/** 8017851C PSO3_TWindowSubComCardList_RebuildPage (73 instructions). Seven valid slots per page; the empty text keeps r26 for other modes. */
void port_TWindowSubComCardList_RebuildPage(CPUState* ctx){
    /* first row index = page * 7 */
    u32 self=ctx->gpr[3],r26=ctx->gpr[26];guest_call(ctx,PSO3_TWindowMenu_ClearItems,self);s32 k=(s8)guest_call(ctx,PSO3_Object_GetByte0,g_u32(ctx,self+COMLIST_PAGER))*7;
    for(u32 c=0;c<7;++c,++k){if(k>=(s32)g_u32(ctx,self+COMLIST_COUNT))break;u32 a=g_u32(ctx,self+COMLIST_ROOM),b=g_u32(ctx,self+COMLIST_SLOTS),base;
    /* record address: room array (stride 0x90) or slot array (stride 0x100) */
        if(a)base=a+(u32)k*0x90;else if(b)base=b+((u32)k<<8);else return;
        if(!guest_call(ctx,PSO3_LobbySlot_IsValid,base))break;guest_call(ctx,PSO3_TWindow_AddItem,self,guest_call(ctx,PSO3_Object_GetAt8E,base),7,(u32)k);}
    /* empty list: disabled row whose text depends on the mode */
    if((s16)guest_call(ctx,PSO3_Object_GetSignedHalf76,self)>0)return;s32 m=g_s8(ctx,self+COMLIST_EMPTY_MODE);u32 t=r26;
    if(m==0)t=guest_call(ctx,PSO3_Text_GetGroup2,0xF9);else if(m==1)t=guest_call(ctx,PSO3_Text_GetGroup2,0xF6);guest_call(ctx,PSO3_TWindow_AddItemDisabled,self,t,4,0xFFFFFFFFu);
}

/* TWindowCtrl fields (named in readability round 3). */
enum {
    WINCTRL_WIN2_FIRST = 0x88,   /* 4 window slots 0x88..0x94 (speech balloons / chat logs) */
};

/** 80154F2C PSO3_Window_CloseIfAlive (74 instructions). Reuses or creates the speech balloon for a speaker id. */
void port_Window_CloseIfAlive(CPUState* ctx){
    /* look up the speech balloon slot of this speaker among the four balloons */
    u32 self=ctx->gpr[3],id=ctx->gpr[4],flags=ctx->gpr[5],arg=ctx->gpr[6],sp=port_frame_enter(ctx,0x30);guest_call(ctx,PSO3_Window_OpenItemInfoForPlayer,self,id,sp+0xC,sp+8);
    u32 slot=4;if(!(flags&0x10))for(slot=0;slot<4;++slot){u32 o=g_u32(ctx,self+WINCTRL_WIN2_FIRST+slot*4);if(o&&guest_call(ctx,PSO3_TObject_IsAliveChain_8013453C,o)&&(guest_call(ctx,PSO3_Object_GetHalf7c,o)&0xFFFF)==(id&0xFFFF))break;}
    /* none found: take a free slot, or evict one; create a new balloon in it */
    if(slot>=4){slot=guest_call(ctx,PSO3_Table_CountNonNull4,self);if(slot>=4)slot=guest_call(ctx,PSO3_FieldObj_FindByIdForPlayer,self,id);if(slot>=4){ctx->gpr[3]=0;port_frame_leave(ctx,0x30);return;}
        u32 p=self+WINCTRL_WIN2_FIRST+slot*4;if(g_u32(ctx,p))guest_call(ctx,PSO3_Window_Close,g_u32(ctx,p));u32 n=guest_call(ctx,PSO3_Heap_Alloc_80134514,0xA0);
        if(n){set_fpr(ctx,1,g_f32(ctx,sp+0xC));n=guest_call(ctx,PSO3_WindowFukidasi_Create,n,id,g_u32(ctx,sp+8),arg);}ctx->gpr[0]=n;g_w32(ctx,p,n);}
    ctx->gpr[3]=g_u32(ctx,self+WINCTRL_WIN2_FIRST+slot*4);port_frame_leave(ctx,0x30);
}

/** 801763F0 PSO3_QuestWindow_BuildScrollingList (74 instructions). First item only enabled in scene15. */
void port_QuestWindow_BuildScrollingList(CPUState* ctx){
    u32 t=guest_call(ctx,PSO3_Text_GetGroup2,0x4C),pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0x8F),w=guest_call(ctx,PSO3_TWindowMenu_CreateWithScroll_Thunk,pos,5,t);
    /* first item only enabled in scene 0xF */
    u32 lobby=(s32)guest_call(ctx,PSO3_Scene_GetCurrent_8000E9C8)==0xF;guest_call(ctx,lobby?PSO3_TWindow_AddItem:PSO3_TWindow_AddItemDisabled,w,guest_call(ctx,PSO3_Text_GetGroup2,0x90),6,0xF);
    static const u32 it[4][2]={{0x126,0x11},{0x127,0x13},{0x9A,0x1B},{0x91,0x15}};for(int i=0;i<4;++i)guest_call(ctx,PSO3_TWindow_AddItem,w,guest_call(ctx,PSO3_Text_GetGroup2,it[i][0]),6,it[i][1]);
    /* scroll offset and finish flags */
    guest_call(ctx,PSO3_TWindowBase_SetFlag10,w);set_fpr(ctx,1,g_f32(ctx,GUEST_R2-0x5A20));guest_call(ctx,PSO3_TWindow_SetScrollTop,w);guest_call(ctx,PSO3_TWindow_LayoutEntriesScroll,w);guest_call(ctx,PSO3_TWindow_SetFlag30Bit19,w);ctx->gpr[3]=w;
}

/* TWindowSubSymbolChat fields (named in readability round 3). */
enum {
    SYMCHAT_SYMBOL = 0x28,   /* ptr: symbol being edited */
};

/** 8017DDFC PSO3_TWindowSubSymbolChat_CreateEditMenu (75 instructions). */
void port_TWindowSubSymbolChat_CreateEditMenu(CPUState* ctx){
    u32 self=ctx->gpr[3],t=guest_call(ctx,PSO3_Text_GetGroup2,0xCB),pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0x81),w=guest_call(ctx,PSO3_TWindowMenu_CreateWithScroll_Thunk,pos,3,t);
    /* edit menu items: 0xD6 always, 0xD7 and 0xD8 only when enabled */
    guest_call(ctx,PSO3_TWindow_AddItem,w,guest_call(ctx,PSO3_Text_GetGroup2,0xD6),6,8);u32 a=guest_call(ctx,PSO3_Object_Get0Bit0,g_u32(ctx,self+SYMCHAT_SYMBOL));
    guest_call(ctx,a?PSO3_TWindow_AddItem:PSO3_TWindow_AddItemDisabled,w,guest_call(ctx,PSO3_Text_GetGroup2,0xD7),6,0x1E);u32 b=(s8)guest_call(ctx,PSO3_Global_Get5d6c)>0;
    guest_call(ctx,b?PSO3_TWindow_AddItem:PSO3_TWindow_AddItemDisabled,w,guest_call(ctx,PSO3_Text_GetGroup2,0xD8),6,0x20);guest_call(ctx,PSO3_TWindowBase_SetFlag10,w);
    set_fpr(ctx,1,g_f32(ctx,GUEST_R2-POOL_SYMCHAT_MENU_X));set_fpr(ctx,2,g_f32(ctx,GUEST_R2-POOL_SYMCHAT_MENU_Y));guest_call(ctx,PSO3_TWindow_SetScrollBottom,w);guest_call(ctx,PSO3_TWindow_LayoutEntriesScroll,w);guest_call(ctx,PSO3_TWindow_SetFlag30Bit19,w);ctx->gpr[3]=w;
}

/** 80172C64 PSO3_WinList_HandlePageInput (75 instructions). L/R page with wrap; 1 when the page changed. */
void port_WinList_HandlePageInput(CPUState* ctx){
    u32 self=ctx->gpr[3];guest_call(ctx,PSO3_Object_ScaleFloat8);u32 p=(u32)g_s8(ctx,self),pad=G_PAD_STATE+guest_call(ctx,PSO3_Chat_ResolveSenderId,g_u32(ctx,self+4))*0x50;
    if(!guest_call(ctx,PSO3_Pad_IsPressed,pad,PAD_PAGE_EITHER)){ctx->gpr[3]=0;return;}guest_call(ctx,PSO3_SE_Play_80130608,0x51433,0,0,0);
    /* step the page, wrap at both ends, report whether it changed */
    if(guest_call(ctx,PSO3_Pad_IsPressed,pad,PAD_PAGE_NEXT))p=(u32)(s32)(s8)(p+1);if(guest_call(ctx,PSO3_Pad_IsPressed,pad,PAD_PAGE_PREV))p-=1;
    if((s8)p<0)p=(u32)(s32)(s8)(g_u8(ctx,self+1)-1);if((s8)p>=g_s8(ctx,self+1))p=0;if((s8)p==g_s8(ctx,self)){ctx->gpr[3]=0;return;}
    /* store the page and a slide speed of +/-10.0 depending on direction */
    g_w8(ctx,self,p);u32 next=guest_call(ctx,PSO3_Pad_IsPressed,pad,PAD_PAGE_NEXT);g_w32(ctx,self+8,g_u32(ctx,GUEST_R2-(next?POOL_PAGE_SLIDE_NEXT:POOL_PAGE_SLIDE_PREV)));set_fpr(ctx,0,g_f32(ctx,self+8));ctx->gpr[3]=1;
}

/** 8029918C PSO3_TCShopTradeSequence_St02_MainMenuChoice (76 instructions). */
void port_TCShopTradeSequence_St02_MainMenuChoice(CPUState* ctx){
    u32 self=ctx->gpr[3],m=g_u32(ctx,self+SHOPTRADE_MENU);if(!m)return;
    if(guest_call(ctx,PSO3_TWindowBase_GetFlag2,m)){s32 e=(s32)guest_call(ctx,PSO3_Window_GetCurrentEntry,g_u32(ctx,self+SHOPTRADE_MENU));
    /* entry 0 -> state 3, 2 -> 0x13, 3 -> 0x17, 1 -> exit/next */
        if(e==0)guest_call(ctx,PSO3_TShopWindowBase_Set_20,self,3);else if(e==2)guest_call(ctx,PSO3_TShopWindowBase_Set_20,self,0x13);else if(e==3)guest_call(ctx,PSO3_TShopWindowBase_Set_20,self,0x17);
        else if(e==1){if(g_u32(ctx,G_STORY_MODE_WORD_EZ)==2)guest_call(ctx,PSO3_TCShopTradeSequence_ShowMessageThenExit,self,guest_call(ctx,PSO3_TCShopTradeSequence_GetText,self,2));
            else guest_call(ctx,PSO3_TShopWindowBase_Set_20,self,guest_call(ctx,PSO3_Scene_IsOnlineOrOffline)?0xB:7);}
        guest_call(ctx,PSO3_Window_Close,g_u32(ctx,self+SHOPTRADE_MENU));ctx->gpr[0]=0;g_w32(ctx,self+SHOPTRADE_MENU,0);}
    /* cancel: close the menu and go to state 0x1C */
    else if(guest_call(ctx,PSO3_TWindowBase_GetFlag4,g_u32(ctx,self+SHOPTRADE_MENU))){guest_call(ctx,PSO3_Window_Close,g_u32(ctx,self+SHOPTRADE_MENU));g_w32(ctx,self+SHOPTRADE_MENU,0);guest_call(ctx,PSO3_TShopWindowBase_Set_20,self,0x1C);}
}

/** 8018226C PSO3_TWindowSubSymbolChatPartsSet_Update (76 instructions). */
void port_TWindowSubSymbolChatPartsSet_Update(CPUState* ctx){
    /* restart the fade timer unless the window keeps flag 2 */
    u32 self=ctx->gpr[3],sp=port_frame_enter(ctx,0x20);if(!(g_u32(ctx,self+WINDOW_FLAGS)&2))g_w32(ctx,self+SYMCHAT_FADE_TIMER,0x01000000u);
    /* not confirmed yet: position input, then confirm and cancel presses */
    if(!guest_call(ctx,PSO3_TWindowSubSymbolChat_Parts_IsConfirmed,self)){guest_call(ctx,PSO3_TWindowSubSymbolChatPartsSet_UpdatePositionInput,self);
        if(guest_call(ctx,PSO3_Pad_IsPressed,G_PAD_STATE,PAD_CONFIRM)||guest_call(ctx,PSO3_Pad_IsPressedWithStick,G_PAD_RECORD_COPY,PAD_CONFIRM))guest_call(ctx,PSO3_TWindowSubSymbolChatPartsSet_OnConfirm,self);
        if(guest_call(ctx,PSO3_Pad_IsPressed,G_PAD_STATE,PAD_CANCEL)||guest_call(ctx,PSO3_Pad_IsPressedWithStick,G_PAD_RECORD_COPY,PAD_CANCEL))guest_call(ctx,PSO3_TWindowSubSymbolChatPartsSet_OnCancel,self);}
    /* mirror pair toggle and preview parts update */
    guest_call(ctx,PSO3_TWindowSubSymbolChatPartsSet_ToggleMirrorPair,self);guest_call(ctx,PSO3_TWindowSubSymbolChatPartsSet_UpdatePreviewParts,self);
    /* fade timer as double; threshold reached: process the confirmed object */
    u32 lo=g_u32(ctx,self+SYMCHAT_FADE_TIMER)^0x80000000u;g_w32(ctx,sp+8,0x43300000u);g_w32(ctx,sp+0xC,lo);f64 v=i2f38(ctx,lo,G_I2F_BIAS_SYMCHAT_FADE),m=g_f32(ctx,GUEST_R2-POOL_SYMCHAT_FADE_END);
    set_fpr(ctx,1,v);set_fpr(ctx,0,m);if(v>m||v==m)guest_call(ctx,PSO3_Object_ProcessQ,g_u32(ctx,self+PARTS_SCROLL));
    /* draw the window and its parts */
    guest_call(ctx,PSO3_TWindow_Thunk150ebc,self);guest_call(ctx,PSO3_WinParts_DrawAll,self,self+WINDOW_PARTS);port_frame_leave(ctx,0x20);
}

/* TAeLayer fields (named in readability round 3). */
enum {
    AELAYER_ELEM = 0x1C,   /* embedded layout element / card object of a TAeLayer */
};

/* AePackage tables fields (named in readability round 3). */
enum {
    AEPKG_BUFFERS = 0x1BC,   /* u32[48]: data blocks (SysAlloc 0x10) */
    AEPKG_OBJECTS = 0x27C,   /* u32[48]: objects (operator new 0xC) */
    AEPKG_SHORT_TABLE = 0xC0,   /* u32[15]: label layers */
};

/** 802F1238 PSO3_AuctionUi_EnsureLayers (76 instructions). Creates the 48 request layers and 14 label layers once. */
void port_AuctionUi_EnsureLayers(CPUState* ctx){
    u32 base=G_AEPKG_TABLES;if(!g_u32(ctx,G_AUCTION_UI_OWNER)){ctx->gpr[3]=0;return;}if(!guest_call(ctx,PSO3_Field28_Bit1_8024F884,g_u32(ctx,G_AUCTION_UI_OWNER))){ctx->gpr[3]=0;return;}
    if(!(g_u32(ctx,G_AUCTION_UI_FLAGS)&1)){
    /* 48 request layers plus their data blocks */
        for(u32 i=0;i<0x30;++i){u32 o=i*4;g_w32(ctx,base+o,guest_call(ctx,PSO3_TAeLayer_Create,g_u32(ctx,G_AUCTION_UI_OWNER),0,1));guest_call(ctx,PSO3_CardObjFlags_Set20_8024F244,g_u32(ctx,base+o)+AELAYER_ELEM);
            g_w32(ctx,base+AEPKG_BUFFERS+o,guest_call(ctx,PSO3_SysAlloc_8002C654,0x10));g_w32(ctx,base+AEPKG_OBJECTS+o,guest_call(ctx,PSO3_OperatorNew_800A5494,0xC));
            guest_call(ctx,SDK_memset,g_u32(ctx,base+AEPKG_BUFFERS+o),0,0x10);guest_call(ctx,SDK_memset,g_u32(ctx,base+AEPKG_OBJECTS+o),0,0xC);}
    /* 14 label layers */
        for(u32 i=1;i<0xF;++i){u32 o=i*4;g_w32(ctx,base+AEPKG_SHORT_TABLE+o,guest_call(ctx,PSO3_TAeLayer_Create,g_u32(ctx,G_AUCTION_UI_OWNER),g_u32(ctx,G_AUCTION_AE_LAYER_IDS+o),1));guest_call(ctx,PSO3_CardObjFlags_Set80,g_u32(ctx,base+AEPKG_SHORT_TABLE+o)+AELAYER_ELEM);}
        u32 f=g_u32(ctx,G_AUCTION_UI_FLAGS)|1;g_w32(ctx,G_AUCTION_UI_FLAGS,f);ctx->gpr[0]=f;}
    ctx->gpr[3]=1;
}

/* Lobby fields (named in readability round 3). */
enum {
    LOBBY_FLAGS = 0x1D,   /* u8 flag bits (bit 0 = list value changed) */
    LOBBY_WIN_QUEST = 0x7C,   /* -> the quest/trade list window */
    LOBBY_WIN_LIST = 0x64,   /* -> the lobby list window */
};

/** 80174FBC PSO3_TWindowBase_ApplyEntriesById (76 instructions). Game-data flag (key0) or list value (key>0) with entry refresh. */
void port_TWindowBase_ApplyEntriesById(CPUState* ctx){
    u32 self=ctx->gpr[3],list=ctx->gpr[4],key=ctx->gpr[5],v=ctx->gpr[6];
    /* key 0: game data flag; update the title and the five entries */
    if(!key){if(guest_call(ctx,PSO3_GameData_TestFlags10_ThunkL,g_u32(ctx,self+0x20))==v)return;g_w8(ctx,self+LOBBY_FLAGS,g_u8(ctx,self+LOBBY_FLAGS)|1);guest_call(ctx,PSO3_GameData_SetFlags10VariantG,g_u32(ctx,self+0x20),v);
        u32 t=guest_call(ctx,PSO3_Text_GetGroup2_Thunk2,self,v);guest_call(ctx,PSO3_TWindowBase_ApplyToEntriesById,g_u32(ctx,self+LOBBY_WIN_QUEST),t,0);
        for(u32 i=0;i<5;++i){u32 k=g_u32(ctx,list+i*8);if(k)guest_call(ctx,v?PSO3_TWindow_TestEntryPairTextFlag:PSO3_TWindow_SetEntryFlagFromPairText,g_u32(ctx,self+LOBBY_WIN_QUEST),k);}return;}
    /* key > 0: list value; update the matching entry text */
    if(guest_call(ctx,PSO3_List_Find5ByKey,list,key&0xFFFF)==v)return;g_w8(ctx,self+LOBBY_FLAGS,g_u8(ctx,self+LOBBY_FLAGS)|1);guest_call(ctx,PSO3_List_SetValueByKey,list,key&0xFFFF,v);
    guest_call(ctx,PSO3_TWindow_GetEntry_Thunk2,g_u32(ctx,self+LOBBY_WIN_LIST));u32 t=guest_call(ctx,PSO3_WEntry_GetText);guest_call(ctx,PSO3_TWindowBase_ApplyToEntriesById,g_u32(ctx,self+LOBBY_WIN_QUEST),t,key);
}

/* TOptionRumble fields (named in readability round 3). */
enum {
    OPTRUMBLE_MENU = 0x28,   /* option menu window (current entry read from it) */
    OPTRUMBLE_SUBMENU = 0x2C,   /* rumble selection child window */
    OPTRUMBLE_PLAYER = 0x20,   /* player/game-data handle whose flags10 are modified */
};

/** 80179A40 PSO3_TOptionRumble_ApplySelectedOption (78 instructions). Original jump table 8045C378. */
void port_TOptionRumble_ApplySelectedOption(CPUState* ctx){
    u32 self=ctx->gpr[3],e=guest_call(ctx,PSO3_Window_GetCurrentEntry,g_u32(ctx,self+OPTRUMBLE_MENU)),x=guest_call(ctx,PSO3_TWindow_GetEntryAndWEntry1C_Thunk,g_u32(ctx,self+OPTRUMBLE_SUBMENU));ctx->gpr[4]=x;if(e>6)return;
    /* option 0 applies all six stored values */
    if(e==0){static const u32 set[6]={PSO3_GameData_SetFlags10VariantF,PSO3_GameData_SetFlags10VariantE,PSO3_GameData_SetFlags10VariantD,PSO3_GameData_SetFlags10VariantC,PSO3_GameData_SetFlags10VariantB,PSO3_GameData_SetFlags10VariantA};
        for(u32 k=0;k<6;++k){u32 v=guest_call(ctx,PSO3_TWindow_GetEntryAndWEntry1C,g_u32(ctx,self+OPTRUMBLE_SUBMENU),k);guest_call(ctx,set[k],g_u32(ctx,self+OPTRUMBLE_PLAYER),v);}return;}
    /* other options modify one flag word via thunks */
    static const u32 fn[7]={0,PSO3_GameData_ModifyFlags10_Thunk11,PSO3_GameData_ModifyFlags10_Thunk2,PSO3_GameData_ModifyFlags10_Thunk3,PSO3_GameData_ModifyFlags10_Thunk5,PSO3_GameData_ModifyFlags10_Thunk4,PSO3_GameData_ModifyFlags10_Thunk6};guest_call(ctx,fn[e],g_u32(ctx,self+OPTRUMBLE_PLAYER),x);
}

/* the shared tail of the deck-edit confirm: reset selection, and mark the slot outside states5-7 */
static void deckreset38(CPUState* ctx,u32 self){
    int keep=guest_call(ctx,PSO3_TCDeckEdit_IsState630,self,5)||guest_call(ctx,PSO3_TCDeckEdit_IsState630,self,6)||guest_call(ctx,PSO3_TCDeckEdit_IsState630,self,7);
    guest_call(ctx,PSO3_TCDeckEdit_ResetSelection,self);if(!keep)guest_call(ctx,PSO3_State_MarkSlotAndResetIndex,self);
}

/** 8027D5B8 PSO3_TCDeckEdit_HandleConfirmWindow (78 instructions). */
void port_TCDeckEdit_HandleConfirmWindow(CPUState* ctx){
    u32 self=ctx->gpr[3],g=guest_call(ctx,PSO3_TCDeckEdit_GetGlobal42A0);if(!g)return;
    if(guest_call(ctx,PSO3_WindowRef_GetFlag2,g)){s32 e=(s32)guest_call(ctx,PSO3_WindowRef_GetCurrentEntry,g);
        if(e==0){guest_call(ctx,PSO3_TCDeckEdit_DeleteGlobal42A0);guest_call(ctx,PSO3_PushState624,self,5);}else if(e==1){guest_call(ctx,PSO3_TCDeckEdit_DeleteGlobal42A0);deckreset38(ctx,self);}}
    else if(guest_call(ctx,PSO3_WindowRef_GetFlag4,g)){guest_call(ctx,PSO3_TCDeckEdit_DeleteGlobal42A0);deckreset38(ctx,self);}
}

/* TScrollListWindow fields (named in readability round 3). */
enum {
    WSWORD_DESCRIPTOR = 0x74,   /* u32 text table entry id of the word list */
    SCROLL_ROW_COUNT = 0x78,   /* u32 total number of list rows (word ids) */
    SCROLL_VISIBLE_ROWS = 0x7C,   /* u32 number of rows visible at once */
};

/** 801C3558 PSO3_TWindowDD_WS_Word_LoadWordList (78 instructions). Copies the word ids and fills visible rows (0x14 apart). */
void port_TWindowDD_WS_Word_LoadWordList(CPUState* ctx){
    u32 self=ctx->gpr[3],sp=port_frame_enter(ctx,0x40),t=guest_call(ctx,PSO3_TextTable_GetEntryById,g_u32(ctx,self+WSWORD_DESCRIPTOR));
    /* copy the word id list */
    if(t){g_w32(ctx,self+SCROLL_ROW_COUNT,g_u32(ctx,t+4));g_w32(ctx,self+SCROLLLIST_ID_TABLE,guest_call(ctx,PSO3_OperatorNew_800A5494,g_u32(ctx,self+SCROLL_ROW_COUNT)<<1));
        for(s32 i=0;i<(s32)g_u32(ctx,self+SCROLL_ROW_COUNT);++i)g_w16(ctx,g_u32(ctx,self+SCROLLLIST_ID_TABLE)+(u32)i*2,(u32)g_s16(ctx,g_u32(ctx,t)+(u32)i*2));}
    else{g_w32(ctx,self+SCROLL_ROW_COUNT,0);g_w32(ctx,self+SCROLLLIST_ID_TABLE,0);}
    /* visible rows = min(count, capacity); fill rows 0x14 apart */
    s32 n=(s32)g_u32(ctx,self+SCROLL_ROW_COUNT),vis=(s32)g_u32(ctx,self+SCROLL_VISIBLE_ROWS);g_w32(ctx,self+SCROLLLIST_ROW_COUNT,(u32)(vis<n?vis:n));
    for(s32 i=0;i<(s32)g_u32(ctx,self+SCROLLLIST_ROW_COUNT);++i){u32 e=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,(u32)i),s=guest_call(ctx,PSO3_TextTable_GetString,(u32)g_s16(ctx,g_u32(ctx,self+SCROLLLIST_ID_TABLE)+(u32)i*2));
        guest_call(ctx,PSO3_WEntry_SetText,e,s,0xC0);u32 lo=((u32)i*0x14)^0x80000000u;g_w32(ctx,sp+8,0x43300000u);g_w32(ctx,sp+0xC,lo);
        f64 y=i2f38(ctx,lo,G_I2F_MAGIC_SCROLL_LIST);set_fpr(ctx,0,y);write_f32(ctx,e+WENTRY_Y,y);guest_call(ctx,PSO3_TWindowText_MeasureWrapDefault,e);}
    port_frame_leave(ctx,0x40);
}

/* TWindow fields (named in readability round 3). */
enum {
    WINDOW_PLAYER_SLOT = 0x20,   /* s16 player seat the window belongs to */
};

/* LobbyMenu fields (named in readability round 3). */
enum {
    LOBBY_TRADE_DATA = 0x58,   /* -> trade data table (count byte at +1, 0x20-byte records from +4) */
};

/* GameData fields (named in readability round 3). */
enum {
    GAMEDATA_TRADE_COUNTERS = 0x128C,   /* trade counters block of the game data */
};

/** 80175E74 PSO3_TWindow_InfoLabel_Open (78 instructions). Option list with quest-defined entries (ids from 0x1F4). */
void port_TWindow_InfoLabel_Open(CPUState* ctx){
    /* option window with quest-defined entries (ids from 0x1F4) */
    u32 self=ctx->gpr[3],gd=guest_call(ctx,PSO3_GetCurrentGameData,0xFFFF),v=guest_call(ctx,PSO3_GameData_TestFlags10_ThunkL,g_u32(ctx,self+WINDOW_PLAYER_SLOT)),pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0x94);
    u32 w=guest_call(ctx,PSO3_TWindowChoiceSetting_Create,pos,G_INFO_LABEL_WINDOW_RECT,6);guest_call(ctx,PSO3_WinScroll_CreateWithSysAlloc,w,guest_call(ctx,PSO3_Text_GetGroup2,0xA3));
    u32 x=guest_call(ctx,PSO3_Text_GetGroup2_Thunk2,self,v);guest_call(ctx,PSO3_TWindow_CopyEntryStrAllocAlt,w,guest_call(ctx,PSO3_Text_GetGroup2,0xA3),x,0);
    u32 tb=g_u32(ctx,self+LOBBY_TRADE_DATA),rec=tb+4;s32 n=(s32)g_u8(ctx,tb+1),j=-1;
    for(s32 i=0;i<n;++i,rec+=0x20){if(g_u16(ctx,rec))continue;u32 id=g_u16(ctx,rec+2);++j;if(id<0x1F4)continue;
        u32 a=guest_call(ctx,PSO3_List_FindByPair,self,gd+GAMEDATA_TRADE_COUNTERS,(u32)j);guest_call(ctx,PSO3_TWindow_CopyEntryStrAllocAlt,w,rec+4,a,id);if(v)guest_call(ctx,PSO3_TWindow_TestEntryPairTextFlag,w,g_u16(ctx,rec+2));}
    guest_call(ctx,PSO3_Object_Set74Bit4,w);guest_call(ctx,PSO3_TWindow_SetFlag30Bit19,w);ctx->gpr[3]=w;
}

/** 802994F4 PSO3_TCShopTradeSequence_UpdateState (79 instructions). Original jump table 8047F408 over 31 states. */
void port_TCShopTradeSequence_UpdateState(CPUState* ctx){
    static const u32 fn[31]={1,PSO3_TCShopTradeSequence_St01_OpenMainMenu,PSO3_TCShopTradeSequence_St02_MainMenuChoice,PSO3_TCShopTradeSequence_St03_PickPlayer,PSO3_TCShopTradeSequence_St04_WaitPlayerChoice,PSO3_TCShopTradeSequence_St05_OpenCardView,PSO3_TCShopTradeSequence_St06_WaitCardView,PSO3_TCShopTradeSequence_St07_BeginOnlineTrade,PSO3_TCShopTradeSequence_St08_HandleOnlineResult,PSO3_TCShopTradeSequence_St09_SendTradeRequest,PSO3_TCShopTradeSequence_St0A_WaitOnlinePartner,PSO3_TCShopTradeSequence_St0B_PickFirstPlayer,
        PSO3_TCShopTradeSequence_St0C_WaitFirstPlayer,PSO3_TCShopTradeSequence_St0D_PickSecondPlayer,PSO3_TCShopTradeSequence_St0E_WaitSecondPlayer,PSO3_TCShopTradeSequence_St0F_PromptPorts,PSO3_TCShopTradeSequence_St10_WaitReady,PSO3_TCShopTradeSequence_St11_StartTrade,PSO3_TCShopTradeSequence_St12_WaitTradeOnline,PSO3_TCShopTradeSequence_St03_PickPlayer,PSO3_TCShopTradeSequence_St04_WaitPlayerChoice,PSO3_TCShopTradeSequence_St15_OpenDeleteCard,PSO3_TCShopTradeSequence_St16_WaitDeleteCard,PSO3_TCShopTradeSequence_St17_BonusIntro,PSO3_TCShopTradeSequence_St18_Delay,
        PSO3_TCShopTradeSequence_St19_GrantSaveBonus,PSO3_TCShopTradeSequence_St1A_WaitConfirm,PSO3_TCShopTradeSequence_St1B_SaveAndExit,PSO3_TCShopTradeSequence_St1C_ShowFarewell,PSO3_TCShopTradeSequence_St1D_WaitExit,2};
    /* current state; jump table 8047F408 is the original dispatch */
    u32 self=ctx->gpr[3],s=g_u32(ctx,self+SHOPTRADE_STATE);ctx->gpr[0]=s;if(s>0x1E)return;ctx->gpr[4]=G_SWITCHDATA_D_F408;ctx->ctr=g_u32(ctx,G_SWITCHDATA_D_F408+(s<<2));
    /* entries 1 and 2 are virtual calls (vtable +0x30/+0x34), others direct */
    if(fn[s]<3){u32 f=g_u32(ctx,g_u32(ctx,self+OBJ_VTABLE)+(fn[s]==1?0x30:0x34));ctx->gpr[12]=f;ctx->ctr=f;guest_call(ctx,f);}else guest_call(ctx,fn[s]);
}

/* TWindowSubSymbolChatParts fields (named in readability round 3). */
enum {
    PARTS_SCROLL_SIZE = 0x90,   /* -> scroll record, counter advanced after the fade */
};

/** 801815BC PSO3_TWindowSubSymbolChatParts_Update (80 instructions). */
void port_TWindowSubSymbolChatParts_Update(CPUState* ctx){
    /* restart the fade timer unless the window keeps flag 2 */
    u32 self=ctx->gpr[3],sp=port_frame_enter(ctx,0x20);if(!(g_u32(ctx,self+WINDOW_FLAGS)&2))g_w32(ctx,self+SYMCHAT_FADE_TIMER,0x01000000u);
    /* not confirmed yet: cursor input, then confirm, confirm-with-default and cancel presses */
    if(!guest_call(ctx,PSO3_TWindowSubSymbolChat_PartsList_IsConfirmed,self)){guest_call(ctx,PSO3_TWindowSubSymbolChatParts_UpdateCursorInput,self);
        if(guest_call(ctx,PSO3_Pad_IsPressed,G_PAD_STATE,PAD_CONFIRM)||guest_call(ctx,PSO3_Pad_IsPressedWithStick,G_PAD_RECORD_COPY,PAD_CONFIRM))guest_call(ctx,PSO3_TWindowSubSymbolChatParts_OnConfirm,self);
        if(guest_call(ctx,PSO3_Pad_IsPressed,G_PAD_STATE,0x400))guest_call(ctx,PSO3_TWindowSubSymbolChatParts_OnConfirmWithDefault,self);
        if(guest_call(ctx,PSO3_Pad_IsPressed,G_PAD_STATE,PAD_CANCEL)||guest_call(ctx,PSO3_Pad_IsPressedWithStick,G_PAD_RECORD_COPY,PAD_CANCEL))guest_call(ctx,PSO3_TWindowSubSymbolChatParts_OnCancel,self);}
    /* scroll update, then the fade timer as double */
    guest_call(ctx,PSO3_TWindowSubSymbolChatParts_UpdateScroll,self);u32 lo=g_u32(ctx,self+SYMCHAT_FADE_TIMER)^0x80000000u;g_w32(ctx,sp+8,0x43300000u);g_w32(ctx,sp+0xC,lo);
    f64 v=i2f38(ctx,lo,G_F64_INT_BIAS_803F37D0),m=g_f32(ctx,GUEST_R2-POOL_SYMCHAT_PARTS_FADE_END);set_fpr(ctx,1,v);set_fpr(ctx,0,m);
    /* threshold reached: process the confirmed object and advance the counter */
    if(v>m||v==m){guest_call(ctx,PSO3_Object_ProcessQ,g_u32(ctx,self+PARTS_SCROLL));guest_call(ctx,PSO3_Object_Inc8,g_u32(ctx,self+PARTS_SCROLL_SIZE));}
    guest_call(ctx,PSO3_TWindow_Thunk150ebc,self);port_frame_leave(ctx,0x20);
}

/* TWindowSubCardList fields (named in readability round 3). */
enum {
    CARDLIST_PLAYER = 0x20,   /* player id -> pad slot */
};

/** 80304E4C PSO3_TWindowSubCardList_CreateMainMenu (80 instructions). */
void port_TWindowSubCardList_CreateMainMenu(CPUState* ctx){
    u32 self=ctx->gpr[3],t=guest_call(ctx,PSO3_Text_GetGroup2,0x4C),pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0x87),w=guest_call(ctx,PSO3_TWindowMenu_CreateWithScroll,pos,3,t,g_u32(ctx,self+CARDLIST_PLAYER));
    /* item a enabled outside battle stages, outside scene 0xF, and not in mode 4 */
    int a=!guest_call(ctx,PSO3_Scene_IsInBattleStage_8022CDD4)&&(s32)guest_call(ctx,PSO3_Scene_GetCurrentSub_8011BAB0)!=0xF&&g_u32(ctx,G_STORY_MODE_WORD_EZ)!=4;
    guest_call(ctx,a?PSO3_TWindow_AddItem:PSO3_TWindow_AddItemDisabled,w,guest_call(ctx,PSO3_Text_GetGroup2,0x156),6,4);guest_call(ctx,PSO3_TWindow_AddItem,w,guest_call(ctx,PSO3_Text_GetGroup2,0x157),6,0xA);
    /* item c only enabled in a battle stage */
    int b=guest_call(ctx,PSO3_Scene_IsInBattleStage_8022CDD4)!=0;guest_call(ctx,b?PSO3_TWindow_AddItem:PSO3_TWindow_AddItemDisabled,w,guest_call(ctx,PSO3_Text_GetGroup2,0x158),6,0xD);
    guest_call(ctx,PSO3_TWindowBase_SetFlag10,w);set_fpr(ctx,1,g_f32(ctx,GUEST_R2-0x2DA8));guest_call(ctx,PSO3_TWindow_SetScrollTop,w);guest_call(ctx,PSO3_TWindow_LayoutEntriesScroll,w);guest_call(ctx,PSO3_TWindow_SetFlag30Bit19,w);ctx->gpr[3]=w;
}

/** 8017DAEC PSO3_TWindowSubSymbolChat_CreatePartsMenu (81 instructions). */
void port_TWindowSubSymbolChat_CreatePartsMenu(CPUState* ctx){
    u32 self=ctx->gpr[3],t=guest_call(ctx,PSO3_Text_GetGroup2,0xCD),pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0x81),w=guest_call(ctx,PSO3_TWindowMenu_CreateWithScroll_Thunk,pos,3,t);
    /* items 0xD3 and 0xD4 are enabled only when the symbol count is positive */
    u32 add=(s32)guest_call(ctx,PSO3_Object_SumCounts2)>0?PSO3_TWindow_AddItem:PSO3_TWindow_AddItemDisabled;guest_call(ctx,add,w,guest_call(ctx,PSO3_Text_GetGroup2,0xD3),6,0x16);guest_call(ctx,add,w,guest_call(ctx,PSO3_Text_GetGroup2,0xD4),6,0x1A);
    /* third item 0xD5 depends on a bit of the object at +0x28 */
    u32 c=guest_call(ctx,PSO3_Object_Get0Bit0,g_u32(ctx,self+SYMCHAT_SYMBOL));guest_call(ctx,c?PSO3_TWindow_AddItem:PSO3_TWindow_AddItemDisabled,w,guest_call(ctx,PSO3_Text_GetGroup2,0xD5),6,0x1C);
    guest_call(ctx,PSO3_TWindowBase_SetFlag10,w);set_fpr(ctx,1,g_f32(ctx,GUEST_R2-POOL_SYMCHAT_MENU_X));set_fpr(ctx,2,g_f32(ctx,GUEST_R2-POOL_SYMCHAT_MENU_Y));guest_call(ctx,PSO3_TWindow_SetScrollBottom,w);guest_call(ctx,PSO3_TWindow_LayoutEntriesScroll,w);guest_call(ctx,PSO3_TWindow_SetFlag30Bit19,w);ctx->gpr[3]=w;
}
