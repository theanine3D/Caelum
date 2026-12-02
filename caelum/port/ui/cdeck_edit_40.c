/* Batch40: online window controls, symbol chat and shared menu widgets. */
#include "port.h"
#include "pc_prompts.h"
#include <math.h>
static void set_fpr(CPUState* ctx,int r,double v){ctx->fpr[r]=v;ctx->ps1[r]=v;}
static void write_f32(CPUState* ctx,u32 a,double v){union{f32 f;u32 u;}x={(f32)v};g_w32(ctx,a,x.u);}
static f64 i2f40(CPUState* ctx,u32 lo,u32 magic){union{u64 u;f64 d;}m={((u64)g_u32(ctx,magic)<<32)|g_u32(ctx,magic+4)},x={((u64)0x43300000u<<32)|lo};return x.d-m.d;}
static f32 cv40(CPUState* ctx,u32 at,u32 lo,u32 magic){g_w32(ctx,at,0x43300000);g_w32(ctx,at+4,lo);return (f32)i2f40(ctx,lo,magic);}
static void close40(CPUState* ctx,u32 a,u32 fn){u32 o=g_u32(ctx,a);if(o){guest_call(ctx,fn,o);g_w32(ctx,a,0);}}
static int repeat40(CPUState* ctx,u32 mask){return guest_call(ctx,PSO3_Pad_IsPressedRepeat,G_PAD_STATE,mask,6,1)||guest_call(ctx,PSO3_Pad_IsPressedRepeat,G_PAD_RECORD_COPY,mask&0xFF,6,1);}
static int held40(CPUState* ctx,u32 mask){return guest_call(ctx,PSO3_Pad_IsHeld,G_PAD_STATE,mask)||guest_call(ctx,PSO3_Pad_IsHeldWithStick,G_PAD_RECORD_COPY,mask&0xFF);}
static void clamp40(CPUState* ctx,u32 a,int half,int limit){s32 v=half?g_s16(ctx,a):g_s8(ctx,a);if(v<0){if(half)g_w16(ctx,a,0);else g_w8(ctx,a,0);}v=half?g_s16(ctx,a):g_s8(ctx,a);if(v>=limit){if(half)g_w16(ctx,a,limit-1);else g_w8(ctx,a,limit-1);}}

/* Pad button masks as passed to Pad_IsPressedRepeat / Pad_IsHeld (low byte = pad bits, high bits = stick bits). */
#define PAD_DPAD_AND_STICK_REPEAT 0x3C0000F0
#define PAD_UP    0x04000010
#define PAD_DOWN  0x08000020
#define PAD_RIGHT 0x20000080
#define PAD_LEFT  0x10000040
/* TWindowSubSymbolChatFaceType: 2x2 face selector cursor (0..1 each). */
enum{FACETYPE_COLUMN=0x65,FACETYPE_ROW=0x66};
/* TWindowSubSymbolChatParts: part category (wraps 0..3) and index within the category (wraps by count). */
enum{PARTS_CATEGORY=0x76,PARTS_INDEX=0x77,PARTS_INDEX_COUNT=0x78};
/* TWindowSubSymbolChatPartsSet: part kind (0/2 = position, 1/3 = 2x2 orientation), position x/y (s16) and the packed orientation. */
enum{PARTSSET_KIND=0x6D,PARTSSET_X=0x6E,PARTSSET_Y=0x70,PARTSSET_ORIENTATION=0x78};
/* TWindowMainMenu1P highlight animation: flags (bit0 active, bit2 first entry) and two fade counters 0..3. */
enum{MENU1P_FLAGS=0x58,MENU1P_CHATLOG=0x60,MENU1P_ACTIVE_FADE=0x6C,MENU1P_INACTIVE_FADE=0x6D};

/* Shared window layout (TWindowBase family): player slot (s16), part/entry array, flags. */
enum{WINDOW_PLAYER=0x20,WINDOW_PARTS=0x24,WINDOW_FLAGS=0x30};
/* Draw rectangle passed to window draw functions: position and size, draw offset, animation origin/scale, age (<0 = not started) and depth base. */
enum{RECT_X=0,RECT_Y=4,RECT_W=8,RECT_H=0xC,RECT_OFFSET_X=0x10,RECT_OFFSET_Y=0x14,RECT_ORIGIN_X=0x20,RECT_ORIGIN_Y=0x24,RECT_SCALE_X=0x28,RECT_SCALE_Y=0x2C,RECT_AGE=0x30,RECT_DEPTH=0x38};
/* Screen quad handed to Nj_DrawSpriteQuad: corner x/y pairs, then u/v pairs. */
enum{QUAD_X0=0,QUAD_Y0=4,QUAD_X1=8,QUAD_Y1=0xC,QUAD_U0=0x10,QUAD_V0=0x14,QUAD_U1=0x18,QUAD_V1=0x1C};
/* WEntry (text/number entry of a window): x position, laid-out text width and the number it shows. */
enum{WENTRY_X=0xC,WENTRY_TEXT_W=0x14,WENTRY_VALUE=0x24,WENTRY_COLOR=0x28};
#define PAD_ENTRY_SIZE 0x50              /* size of one pad slot in the pad state arrays */
#define COLOR_WHITE 0xFFFFFFFFu          /* RGBA white */
#define OBJ_VTABLE 0x18                  /* vtable pointer of a TObject-derived guest object */
#define VTBL_DELETE 8                    /* vtable slot 2: deleting destructor (obj, 1) */
/* TWindowSubSymbolChat: vtable, mode byte, symbol being edited and the window whose entry is committed into it. */
enum{SYMCHAT_VTABLE=0x18,SYMCHAT_STATE=0x1C,SYMCHAT_SYMBOL=0x28,SYMCHAT_PREVIEW=0x30,SYMCHAT_PREVIEW_B=0x34,SYMCHAT_MENU=0x38,SYMCHAT_MAIN_MENU=0x3C,SYMCHAT_CONFIRM=0x40,SYMCHAT_SOUND_WINDOW=0x44,SYMCHAT_FACE_WINDOW=0x48,SYMCHAT_PARTS_LIST=0x4C,SYMCHAT_PARTS_SET=0x50,SYMCHAT_HELP=0x54,SYMCHAT_KEYBOARD=0x58};
#define SYMCHAT_GLOBAL_SLOT G_SYMCHAT_GLOBAL_SLOT  /* global pointer cleared when the window dies */
/* TWindowList page counter: current page (0-based) and page count. */
enum{LIST_PAGE=0,LIST_PAGE_COUNT=1};
#define PGC_SLASH_CHAR 0x2F              /* SJIS '/' used to measure the separator */
/* TWindowPart: cell position, table pointer and frame style of an icon part. */
enum{WPART_POS_X=0xC,WPART_POS_Y=0x10,WPART_TABLE=0x30,WPART_STYLE=0x38};
#define WPART_HIDDEN 0xFF                /* packed value meaning "no icon" */
#define WPART_STYLE_W_TABLE G_WPART_STYLE_W_TABLE  /* per-style frame width f32 (pairs width,height; stride 8) */
#define WPART_STYLE_H_TABLE G_WPART_STYLE_H_TABLE  /* per-style frame height f32 */
/* TWindowMenuMainMenu: opening tick counter (s16, input is ignored for the first 2 ticks). */
enum{MMENU_OPEN_TICKS=0x8C};
#define MENU_BTN_CONFIRM 4               /* pad mask: confirm */
#define MENU_BTN_CANCEL 2                /* pad mask: cancel */
/* TWindowKeyBoardBase: flag halfwords, typed text, caret, length and the IME composition string. */
enum{KB_FLAGS=0x64,KB_VISIBLE_FLAGS=0x66,KB_TEXT=0x70,KB_CARET=0x74,KB_LENGTH=0x80,KB_COMP_TEXT=0x88,KB_COMP_START=0x8C,KB_COMP_END=0x98};
enum{STK_KB_CARET_X=8,STK_KB_CARET_Y=0xC,STK_KB_PEN_X=0x10,STK_KB_PEN_Y=0x14};
/* SelectKind submenu of TCDeckEdit: tab mode, layers, deck, deck-info object, entry table (9 x 0x10), state, current tab, flags, helper. */
enum{SELKIND_LIST_LAYER=0x24,SELKIND_MODE=0x38,SELKIND_PACKAGE=0x1C,SELKIND_TEXT_LAYER=0x20,SELKIND_DECK=0x2C,SELKIND_DECKINFO=0x34,SELKIND_ENTRIES=0x70,SELKIND_CURRENT=0x11C,SELKIND_STATE=0x128,SELKIND_FLAGS=0x12C,SELKIND_HELPER=0x130};
enum{SELKIND_ENTRY_SIZE=0x10,SELKIND_ENTRY_COLOR=4,SELKIND_ENTRY_COUNT=9,SELKIND_COND_ENTRIES=5};
#define SELKIND_AE_DESC G_SELKIND_AE_DESC          /* AePackage description for the SelectKind layers */
#define SELKIND_ENTRY_POS_TABLE G_SELKIND_ENTRY_POS_TABLE  /* 9 entry positions (vec3, stride 0x10) */
#define SELKIND_LABEL_IDS G_SELKIND_LABEL_IDS        /* 9 text ids for the entry labels */
#define SELKIND_LABEL_BOX_TABLE G_SELKIND_LABEL_BOX_TABLE  /* 9 box descriptors the labels are laid out in */
#define AELAYER_EMBEDDED 0x1C           /* TAeLayer: the layout element embedded in the layer object */
#define SELKIND_DISABLED_COLOR 0xFF333333u   /* grey for unavailable entries */
#define DECKINFO_OBJ_SIZE 0x134              /* sizeof(TAeIconDeckInfo) */
#define SELKIND_HELPER_OBJ_SIZE 0x4C         /* sizeof(TObj8047f230) */
/* Word-select target lists (global at r13-0x4A5C) and the per-player name buffer table (r13-0x4A60). */
#define WS_LISTS G_TEXTTBL_ENTRIES
#define WS_NAME_BUFS SMALL_DATA(-0x4A60)
enum{WSL_PLAYER_WORDS=0x10,WSL_PLAYER_COUNT=0x14,WSL_LIST1=0x18,WSL_LIST1_COUNT=0x1C,WSL_LIST2=0x20,WSL_LIST2_COUNT=0x24,WSL_LIST3=0x28,WSL_LIST3_COUNT=0x2C};
#define WORD_PLAYER_BASE 0x68C           /* word id of lobby player 0; player i = base + i */
#define MAX_LOBBY_PLAYERS 12
#define MAX_WORD_TARGETS 16
#define PLAYER_NAME_BYTES 0x18
/* TWindowStatus entries and lobby data. */
enum{STATUS_ENTRY_NAME=0,STATUS_ENTRY_TITLE=1,STATUS_ENTRY_RATING=2,STATUS_ENTRY_ACTIVITY=3};
enum{STATUS_TEXT_TITLE=0x14E,STATUS_TEXT_ACTIVITY_BASE=0x151};
#define LOBBY_ACTIVITY_STATES G_SHOP_SEAT_STATES  /* s8 per player: 1..3 = busy states with a text label */
/* TWindowSubSymbolChatPartsSet editor extra fields; symbol part records and slot table of the symbol data. */
enum{PARTSSET_PART=0x72,PARTSSET_KIND_OUT=0x74,PARTSSET_FREE_SLOT=0x7C,PARTSSET_FLIPX_PTR=0x80,PARTSSET_FLIPY_PTR=0x84,PARTSSET_DIRTY_PTR=0x88,PARTSSET_SCALE=0x98};
enum{SYMPART_X=1,SYMPART_Y=2,SYMPART_FLIPS=3,SYMDATA_RECORDS=0xC,SYMDATA_SLOTS=4,SYMDATA_SLOT_COUNT=4};
/* TWindow_BattleInfo. */
enum{BINFO_PAGE=0x60,BINFO_IDENTITY_RANK=0x3A0,BINFO_ENTRY_NAME=0,BINFO_ENTRY_RANK=2};
#define BINFO_ENTRY_DESC G_BINFO_ENTRY_DESC     /* window entry description table for the battle info window */
/* TWindowMainMenu: flags, current subwindow object, scroll argument, result subwindow, and the menu object. */
enum{MAINMENU_FLAGS=0x58,MAINMENU_SUBWINDOW=0x20,MAINMENU_CUR_OBJ=0x30,MAINMENU_SCROLL_ARG=0x60,MAINMENU_MENU=0x24,MENU_FADE=0x60};
#define MAINMENU_NO_SELECTION 0x28       /* selection value meaning "nothing chosen" */
/* TCDeckEdit: kind submenu, chosen kind, card index and state. */
enum{DECKEDIT_SELKIND_MENU=0x98,DECKEDIT_DECK_LAYER=0xB0,DECKEDIT_SELECTED=0xC4,DECKEDIT_CARD_INDEX=0x61C,DECKEDIT_STATE=0x630};
#define SELKIND_OBJ_SIZE 0x134           /* sizeof(TCDeckEdit_SubMenu_SelectKind) */
#define DECKEDIT_NONE_SELECTED 0xFFFFFFFFu
/* Word select dialog. */
enum{WORDSEL_SELECTED=0xFC,WORDSEL_ROW_BASE=0x37};
#define WORDSEL_TABLES SMALL_DATA(-0x4A48)
/* Online rating window. */
enum{RATING_ENTRY_ONLINE_ONLY=1,RATING_ENTRY_WIN_RANK=5,RATING_ENTRY_WIN_POINTS=7,RATING_ENTRY_LOSS_RANK=0xD,RATING_ENTRY_LOSS_POINTS=0xF,RATING_ENTRY_TOTAL_WINS=0x16,RATING_ENTRY_TOTAL_LOSSES=0x18,RATING_ENTRY_PLAYTIME=0x1B};
enum{RATING_STATS_LOSS_POINTS=0x1FCC,RATING_MAX_HOURS=9999,RATING_MAX_MINUTES=59};
#define RATING_PLAYTIME_FMT G_RATING_PLAYTIME_FMT  /* "%4d:%02d" */
/* WinBar: bar height. */
enum{WINBAR_HEIGHT=0x50,TWIN_WIDTH=0x4C,STK_WINBAR_QUAD=8};
/* TSpriteWidget. */
enum{SPRITE_FLAGS=2,SPRITE_X=0xC,SPRITE_Y=0x10,SPRITE_W=0x14,SPRITE_H=0x18,SPRITE_DEPTH=0x1C,SPRITE_UV=0x20,SPRITE_COLOR=0x30,SPRITE_TEXLIST_PTR=0x34,SPRITE_TEX_INDEX=0x38};
enum{SPRITE_FLAG_ALPHA_BLEND=8,SPRITE_FLAG_BLEND_2D=12,SPRITE_FLAG_SCALE_RECT=0x10};
enum{STK_SPRITE_QUAD=8,STK_SPRITE_CVT=0x28};
/* WinIcon three-slice: depth base and color, and the cap/center quad stack slots. */
enum{WINICON_DEPTH_BASE=0x38,WINICON_COLOR=0x34,STK_ICON_LEFT_QUAD=8,STK_ICON_MID_QUAD=0x28,STK_ICON_RIGHT_QUAD=0x48};
#define WINICON_UV_TABLE G_WINICON_UV_TABLE     /* 256 icons x (u,v) f32 */
/* LayoutElem text: element table (stride 0x3C, width at +8), depth/z and RGBA multipliers. */
enum{LAYOUT_ELEMS=4,LAYOUT_ELEM_SIZE=0x3C,LAYOUT_ELEM_WIDTH=8,LAYOUT_Z=0xC,LAYOUT_COLOR_R=0x14,LAYOUT_COLOR_G=0x18,LAYOUT_COLOR_B=0x1C,LAYOUT_COLOR_A=0x20};
enum{STK_TEXT_POS=8,STK_TEXT_POS_Y=0xC,STK_TEXT_POS_Z=0x10,STK_TEXT_POS_SRC=0x14,STK_TEXT_POS_SRC_Y=0x18,STK_TEXT_POS_SRC_Z=0x1C,STK_LINE_BUF=0x20};
enum{STK_CVT_R=0x370,STK_CVT_G=0x378,STK_CVT_B=0x368,STK_CVT_A=0x360};
#define PGC_ARROW_X_INSET (GUEST_R2-0x5B54)  /* f32 79.0: arrow x = rect right edge - 79 */
#define PGC_ARROW_Y_INSET (GUEST_R2-0x5B50)  /* f32 22.0: arrow y = rect bottom edge - 22 */
#define PGC_DEPTH_NUM (GUEST_R2-0x5B4C)  /* f32 -1.0: depth numerator */
#define PGC_DEPTH_BIAS (GUEST_R2-0x5B48)  /* f32 0.1495: depth bias added to the rect depth */
#define PGC_ARROW_A_DX (GUEST_R2-0x5B44)  /* f32 40.0: first arrow x offset */
#define PGC_ARROW_DY (GUEST_R2-0x5B40)  /* f32 2.0: arrow y offset */
#define PGC_ARROW_B_DX (GUEST_R2-0x5B3C)  /* f32 69.0: second arrow x offset (to the left) */
#define PGC_TEXT_DEPTH (GUEST_R2-0x5B38)  /* f32 100000.0: depth/priority of the page text */
#define PGC_HALF (GUEST_R2-0x5B34)  /* f32 0.5: half-width of the separator */
#define PGC_SLASH_STR (GUEST_R2-0x5B30)  /* string "/" */
#define PGC_TEXT_Y (GUEST_R2-0x5B80)  /* f32 0.0 */
#define WPART_CELL_PX (GUEST_R2-0x61A0)  /* f32 32.0: pixel size of one icon cell */
#define WPART_ICON_SIZE (GUEST_R2-0x6198)  /* f32 31.0: icon size */
#define WPART_SMALL_X_OFFSET (GUEST_R2-0x6194)  /* f32 5.0: small frame sits 5 left of the icon */
#define WPART_SMALL_W (GUEST_R2-0x6190)  /* f32 50.0: small frame width */
#define WPART_SMALL_H (GUEST_R2-0x618C)  /* f32 40.0: small frame height */
#define WPART_BIG_ICON_SIZE (GUEST_R2-0x6188)  /* f32 30.0: icon size when the large frame is used */
#define BINFO_MAX_PAGE_F (GUEST_R2-0x5970)  /* f32 7.5: page values above this are clamped to 7 */
#define BINFO_RANK_RIGHT_X (GUEST_R2-0x5968)  /* f32 396.0: right edge the rank label aligns to */
#define RATING_PLAYTIME_RIGHT_X (GUEST_R2-0x596C)  /* f32 253.0: right edge the playtime label aligns to */
#define PARTSSET_SCALE_VALUE (GUEST_R2-0x5858)  /* f32 2.0 */
#define WINBAR_TWO_CAPS (GUEST_R2-0x6230)  /* f32 64.0: smallest size with both end caps */
#define WINBAR_HALF (GUEST_R2-0x623C)  /* f32 0.5: each cap is half the bar when short */
#define WINBAR_TILE (GUEST_R2-0x624C)  /* f32 32.0: end cap and tile size */
#define WINBAR_UV_SCALE (GUEST_R2-0x6254)  /* f32 1/256: pixel to uv */
#define WINBAR_ZERO (GUEST_R2-0x6274)  /* f32 0.0 */
#define WINBAR_V_0_125 (GUEST_R2-0x61D8)  /* f32 0.125 */
#define WINBAR_V_0_25 (GUEST_R2-0x6218)  /* f32 0.25 */
#define WINBAR_V_0_375 (GUEST_R2-0x61D4)  /* f32 0.375 */
#define SPRWID_ROW_DIV (GUEST_R2-0x5D9C)  /* f32 21.0: row height used for the stagger */
#define SPRWID_STAGGER (GUEST_R2-0x5D98)  /* f32 7.5: animation delay per cell step */
#define SPRWID_GROW_DENOM_K (GUEST_R2-0x5D90)  /* f32 3.5 */
#define SPRWID_DEPTH_NUM (GUEST_R2-0x5DA4)  /* f32 -1.0: depth numerator */
#define SPRWID_DEPTH_Z_WEIGHT (GUEST_R2-0x5DA0)  /* f32 0.299: weight of the widget depth */
#define SPRWID_GROW_RATE (GUEST_R2-0x5D94)  /* f32 17.0: growth speed */
#define SPRWID_ZERO (GUEST_R2-0x5D8C)  /* f32 0.0 */
#define SPRWID_HALF (GUEST_R2-0x5D88)  /* f32 0.5: fully grown half-extent */
#define WINICON_BOTH_CAPS (GUEST_R2-0x5824)  /* f32 80.0: width of both end caps */
#define WINICON_DEPTH_NUM (GUEST_R2-0x582C)  /* f32 -1.0: depth numerator */
#define WINICON_DEPTH_BIAS (GUEST_R2-0x5828)  /* f32 0.0299: depth bias */
#define WINICON_CAP_W (GUEST_R2-0x5820)  /* f32 40.0: end cap width */
#define WINICON_H (GUEST_R2-0x581C)  /* f32 27.0: icon height */
#define WINICON_UV_SCALE (GUEST_R2-0x5818)  /* f32 1/256: pixel to uv */
#define WINICON_MID_INSET (GUEST_R2-0x5814)  /* f32 20.0: center strip is sampled 20 px around its middle */
#define LAYOUT_ZERO (GUEST_R2-0x4210)  /* f32 0.0 */
#define LAYOUT_BYTE_SCALE (GUEST_R2-0x4204)  /* f32 255.0: float color to byte */
#define LAYOUT_LINE_H (GUEST_R2-0x4200)  /* f32 20.0: line height */


/* TWindowSubSymbolChat fields (named in readability round 3). */
enum {
    SYMCHAT_CALLBACK_WINDOW = 0x5C,   /* ptr: draw-callback object, closed in the dtor */
};

/** 8017F12C PSO3_TWindowSubSymbolChat_Dtor (115 instructions). Close every owned window and object, commit the edited symbol through the entry window when the mode byte allows it, clear the global slot and release the object. */
void port_TWindowSubSymbolChat_Dtor(CPUState* ctx){
 u32 self=ctx->gpr[3],destroy=ctx->gpr[4];if(self){
  /* Restore the base vtable, then close the overlay object. */
  g_w32(ctx,self+SYMCHAT_VTABLE,VTABLE_TWindowSubSymbolChat);close40(ctx,self+SYMCHAT_KEYBOARD,PSO3_UIObject_MarkForDelete_80017B74);
  /* If the entry window exists, commit its entry into the symbol before closing it. */
  if(g_u32(ctx,self+SYMCHAT_SOUND_WINDOW)){
   if(guest_call(ctx,PSO3_Global_Test4fb4)&&g_u8(ctx,self+SYMCHAT_STATE)==0x27){u32 entry=guest_call(ctx,PSO3_TWindow_GetEntryAndWEntry1C_Thunk,g_u32(ctx,self+SYMCHAT_SOUND_WINDOW));guest_call(ctx,PSO3_Slot_SetBit9,g_u32(ctx,self+SYMCHAT_SYMBOL),entry);}
   close40(ctx,self+SYMCHAT_SOUND_WINDOW,PSO3_Window_Close);
  }
  close40(ctx,self+SYMCHAT_CONFIRM,PSO3_UIObject_DeleteWrap);
  /* Close the remaining part windows (offsets in close order). */
  static const u8 windows[]={SYMCHAT_HELP,SYMCHAT_FACE_WINDOW,SYMCHAT_PARTS_SET,SYMCHAT_PARTS_LIST,SYMCHAT_MAIN_MENU,SYMCHAT_MENU,SYMCHAT_PREVIEW_B,SYMCHAT_PREVIEW};
  for(u32 i=0;i<sizeof(windows);++i)close40(ctx,self+windows[i],PSO3_Window_Close);
  close40(ctx,self+SYMCHAT_SYMBOL,PSO3_TWindowSubSymbolChat_Symbol_ClearDirty);close40(ctx,self+SYMCHAT_CALLBACK_WINDOW,PSO3_Window_Close);g_w32(ctx,SYMCHAT_GLOBAL_SLOT,0);
  /* Run the base destructor and free the object when the delete flag is set. */
  guest_call(ctx,PSO3_TObject_Dtor,self,0);if((s16)destroy>0)guest_call(ctx,PSO3_Heap_Free,self);
 }ctx->gpr[3]=self;
}

/** 8017F478 PSO3_TWindowSubSymbolChatFaceType_HandleCursorInput (138 instructions). Move and clamp the two-by-two face selector. */
void port_TWindowSubSymbolChatFaceType_HandleCursorInput(CPUState* ctx){
 u32 self=ctx->gpr[3];if(!repeat40(ctx,PAD_DPAD_AND_STICK_REPEAT))return;guest_call(ctx,PSO3_SE_Play_80130608,0x51433,0,0,0);
 if(repeat40(ctx,PAD_UP))g_w8(ctx,self+FACETYPE_ROW,g_u8(ctx,self+FACETYPE_ROW)-1);
 if(repeat40(ctx,PAD_DOWN))g_w8(ctx,self+FACETYPE_ROW,g_u8(ctx,self+FACETYPE_ROW)+1);
 if(repeat40(ctx,PAD_RIGHT))g_w8(ctx,self+FACETYPE_COLUMN,g_u8(ctx,self+FACETYPE_COLUMN)+1);
 if(repeat40(ctx,PAD_LEFT))g_w8(ctx,self+FACETYPE_COLUMN,g_u8(ctx,self+FACETYPE_COLUMN)-1);
 clamp40(ctx,self+FACETYPE_COLUMN,0,2);clamp40(ctx,self+FACETYPE_ROW,0,2);
}

/** 80180A70 PSO3_TWindowSubSymbolChatParts_UpdateCursorInput (141 instructions). Wrap the part category and part index after pad repeat. */
void port_TWindowSubSymbolChatParts_UpdateCursorInput(CPUState* ctx){
 u32 self=ctx->gpr[3];if(!repeat40(ctx,PAD_DPAD_AND_STICK_REPEAT))return;guest_call(ctx,PSO3_SE_Play_80130608,0x51433,0,0,0);
 if(repeat40(ctx,PAD_RIGHT))g_w8(ctx,self+PARTS_CATEGORY,g_u8(ctx,self+PARTS_CATEGORY)+1);
 if(repeat40(ctx,PAD_LEFT))g_w8(ctx,self+PARTS_CATEGORY,g_u8(ctx,self+PARTS_CATEGORY)-1);
 if(g_s8(ctx,self+PARTS_CATEGORY)<0)g_w8(ctx,self+PARTS_CATEGORY,g_u8(ctx,self+PARTS_CATEGORY)+4);
 if(g_s8(ctx,self+PARTS_CATEGORY)>=4)g_w8(ctx,self+PARTS_CATEGORY,g_u8(ctx,self+PARTS_CATEGORY)-4);
 if(repeat40(ctx,PAD_UP))g_w8(ctx,self+PARTS_INDEX,g_u8(ctx,self+PARTS_INDEX)-1);
 if(repeat40(ctx,PAD_DOWN))g_w8(ctx,self+PARTS_INDEX,g_u8(ctx,self+PARTS_INDEX)+1);
 if(g_s8(ctx,self+PARTS_INDEX)<0)g_w8(ctx,self+PARTS_INDEX,g_u8(ctx,self+PARTS_INDEX)+g_u8(ctx,self+PARTS_INDEX_COUNT));
 if(g_s8(ctx,self+PARTS_INDEX)>=g_s8(ctx,self+PARTS_INDEX_COUNT))g_w8(ctx,self+PARTS_INDEX,g_u8(ctx,self+PARTS_INDEX)-g_u8(ctx,self+PARTS_INDEX_COUNT));
}

/** 80181EF8 PSO3_TWindowSubSymbolChatPartsSet_UpdatePositionInput (150 instructions). Position a symbol part or select its two-by-two orientation. */
void port_TWindowSubSymbolChatPartsSet_UpdatePositionInput(CPUState* ctx){
 u32 self=ctx->gpr[3];if(!held40(ctx,PAD_DPAD_AND_STICK_REPEAT))return;
 if(held40(ctx,PAD_RIGHT))g_w16(ctx,self+PARTSSET_X,g_s16(ctx,self+PARTSSET_X)+1);
 if(held40(ctx,PAD_LEFT))g_w16(ctx,self+PARTSSET_X,g_s16(ctx,self+PARTSSET_X)-1);
 if(held40(ctx,PAD_UP))g_w16(ctx,self+PARTSSET_Y,g_s16(ctx,self+PARTSSET_Y)-1);
 if(held40(ctx,PAD_DOWN))g_w16(ctx,self+PARTSSET_Y,g_s16(ctx,self+PARTSSET_Y)+1);
 s32 kind=g_s8(ctx,self+PARTSSET_KIND);if(kind==0||kind==2){clamp40(ctx,self+PARTSSET_X,1,64);clamp40(ctx,self+PARTSSET_Y,1,64);}
 else if(kind==1||kind==3){clamp40(ctx,self+PARTSSET_X,1,2);clamp40(ctx,self+PARTSSET_Y,1,2);g_w32(ctx,self+PARTSSET_ORIENTATION,g_s16(ctx,self+PARTSSET_X)+2*g_s16(ctx,self+PARTSSET_Y));guest_call(ctx,PSO3_TWindowPart_ClearLineTaskAndSetRect,self);}
}

/** 80183448 PSO3_TWindowMainMenu1P_UpdateHighlightAnim (115 instructions). Fade the active/inactive menu highlights. */
void port_TWindowMainMenu1P_UpdateHighlightAnim(CPUState* ctx){
 u32 self=ctx->gpr[3],sp=port_frame_enter(ctx,0x20),flags=g_u32(ctx,self+MENU1P_FLAGS);
 if(!(flags&1)){g_w8(ctx,self+MENU1P_ACTIVE_FADE,g_u8(ctx,self+MENU1P_ACTIVE_FADE)-1);g_w8(ctx,self+MENU1P_INACTIVE_FADE,g_u8(ctx,self+MENU1P_INACTIVE_FADE)-1);if(g_s8(ctx,self+MENU1P_ACTIVE_FADE)<0)g_w8(ctx,self+MENU1P_ACTIVE_FADE,0);if(g_s8(ctx,self+MENU1P_INACTIVE_FADE)<0)g_w8(ctx,self+MENU1P_INACTIVE_FADE,0);}
 else if(flags&4){g_w8(ctx,self+MENU1P_ACTIVE_FADE,g_u8(ctx,self+MENU1P_ACTIVE_FADE)+1);g_w8(ctx,self+MENU1P_INACTIVE_FADE,g_u8(ctx,self+MENU1P_INACTIVE_FADE)-1);
  if(cv40(ctx,sp+8,(u32)g_s8(ctx,self+MENU1P_ACTIVE_FADE)^0x80000000u,G_I2F_BIAS_MAINMENU1P_FADE)>g_f32(ctx,GUEST_R2-0x57D0))g_w8(ctx,self+MENU1P_ACTIVE_FADE,3);if(g_s8(ctx,self+MENU1P_INACTIVE_FADE)<0)g_w8(ctx,self+MENU1P_INACTIVE_FADE,0);
 }else{g_w8(ctx,self+MENU1P_ACTIVE_FADE,g_u8(ctx,self+MENU1P_ACTIVE_FADE)-1);g_w8(ctx,self+MENU1P_INACTIVE_FADE,g_u8(ctx,self+MENU1P_INACTIVE_FADE)+1);if(g_s8(ctx,self+MENU1P_ACTIVE_FADE)<0)g_w8(ctx,self+MENU1P_ACTIVE_FADE,0);
  if(cv40(ctx,sp+8,(u32)g_s8(ctx,self+MENU1P_INACTIVE_FADE)^0x80000000u,G_I2F_BIAS_MAINMENU1P_FADE)>g_f32(ctx,GUEST_R2-0x57D0))g_w8(ctx,self+MENU1P_INACTIVE_FADE,3);}
 f32 n=cv40(ctx,sp+8,(u32)g_s8(ctx,self+MENU1P_ACTIVE_FADE)^0x80000000u,G_I2F_BIAS_MAINMENU1P_FADE);set_fpr(ctx,1,(f32)(g_f32(ctx,GUEST_R2-0x57CC)*n));guest_call(ctx,PSO3_ChatLog_GetBlockViaThunkB,g_u32(ctx,self+MENU1P_CHATLOG));
 n=cv40(ctx,sp+0x10,(u32)g_s8(ctx,self+MENU1P_INACTIVE_FADE)^0x80000000u,G_I2F_BIAS_MAINMENU1P_FADE);set_fpr(ctx,1,-fmaf(g_f32(ctx,GUEST_R2-0x57C4),n,-g_f32(ctx,GUEST_R2-0x57C8)));guest_call(ctx,PSO3_ChatLog_GetBlockViaThunkA,g_u32(ctx,self+MENU1P_CHATLOG));port_frame_leave(ctx,0x20);
}

/** 80172A84 PSO3_TWindowList_DrawPageCounter (115 instructions). Draw the two page arrows at the bottom-right of the list rectangle and a right-aligned "current/total" page label. Does nothing until the rectangle has started animating (age >= 0). */
void port_TWindowList_DrawPageCounter(CPUState* ctx){
 u32 self=ctx->gpr[3],rect=ctx->gpr[4];if(g_s32(ctx,rect+RECT_AGE)<0)return;u32 sp=port_frame_enter(ctx,0x40);
 /* Arrow anchor: right/bottom corner of the rect minus fixed insets (sp+8 = x, sp+0xC = y). */
 write_f32(ctx,sp+8,(f32)((f32)(g_f32(ctx,rect)+g_f32(ctx,rect+RECT_W))-g_f32(ctx,PGC_ARROW_X_INSET)));
 write_f32(ctx,sp+0xC,(f32)((f32)(g_f32(ctx,rect+RECT_Y)+g_f32(ctx,rect+RECT_H))-g_f32(ctx,PGC_ARROW_Y_INSET)));
 /* Scale from the rect depth. */
 f32 scale=(f32)(g_f32(ctx,PGC_DEPTH_NUM)/(f32)(g_f32(ctx,PGC_DEPTH_BIAS)+g_f32(ctx,rect+RECT_DEPTH)));
 /* Draw the two arrow sprites. */
 guest_call(ctx,PSO3_Nj_Begin2D_8038D610,1);guest_call(ctx,PSO3_Nj_SetTexList_80388E20,g_u32(ctx,G_GAME_WINICON_TEXLIST));guest_call(ctx,PSO3_Nj_SetSpriteTexAndColor_8038D904,0,COLOR_WHITE);
 set_fpr(ctx,1,(f32)(g_f32(ctx,PGC_ARROW_A_DX)+g_f32(ctx,sp+8)));set_fpr(ctx,2,(f32)(g_f32(ctx,PGC_ARROW_DY)+g_f32(ctx,sp+0xC)));set_fpr(ctx,3,scale);set_fpr(ctx,4,g_f32(ctx,self+8));guest_call(ctx,PSO3_Window_DrawScaledSpriteQuadA,rect);
 set_fpr(ctx,1,(f32)(g_f32(ctx,sp+8)-g_f32(ctx,PGC_ARROW_B_DX)));set_fpr(ctx,2,(f32)(g_f32(ctx,PGC_ARROW_DY)+g_f32(ctx,sp+0xC)));set_fpr(ctx,3,scale);set_fpr(ctx,4,g_f32(ctx,self+8));guest_call(ctx,PSO3_Window_DrawScaledSpriteQuadB,rect);guest_call(ctx,PSO3_Nj_End2D_8038D650);
 /* Reset the text state, then print "current" (page + 1). */
 set_fpr(ctx,1,scale);set_fpr(ctx,2,g_f32(ctx,PGC_TEXT_DEPTH));guest_call(ctx,PSO3_UI_SetPending4F98_801599CC,rect,0,1);guest_call(ctx,PSO3_StrBuf_Reset);
 guest_call(ctx,PSO3_StrBuf_AppendInt,(u32)(g_s8(ctx,self+LIST_PAGE)+1));u32 text=guest_call(ctx,PSO3_StrBuf_GetBase),width=guest_call(ctx,PSO3_Font_MeasureWidth_800A239C,text);
 /* Move left by the width of the number plus half the separator. */
 f32 w=cv40(ctx,sp+0x10,width,G_F64_U32_MAGIC_PAGE_COUNTER);write_f32(ctx,sp+8,(f32)(g_f32(ctx,sp+8)-w));
 u32 glyph=guest_call(ctx,PSO3_SJIS_ToGlyphIndex_800A2700,PGC_SLASH_CHAR),cls=guest_call(ctx,PSO3_Text_GetCharWidthClass_800A2678,glyph);w=cv40(ctx,sp+0x18,cls&0xFF,G_F64_U32_MAGIC_PAGE_COUNTER);
 write_f32(ctx,sp+8,-fmaf(g_f32(ctx,PGC_HALF),w,-g_f32(ctx,sp+8)));guest_call(ctx,PSO3_StrBuf_Append,PGC_SLASH_STR);
 guest_call(ctx,PSO3_StrBuf_AppendInt,(u32)g_s8(ctx,self+LIST_PAGE_COUNT));text=guest_call(ctx,PSO3_StrBuf_GetBase);set_fpr(ctx,1,g_f32(ctx,PGC_TEXT_DEPTH));set_fpr(ctx,2,g_f32(ctx,PGC_TEXT_Y));guest_call(ctx,PSO3_Font_DrawText_8015961C,sp+8,text,COLOR_WHITE,0);port_frame_leave(ctx,0x40);
}

/** 80152AC0 PSO3_TWindowPart_SetFlagAndRect (115 instructions). Show or hide an icon part and its two frames. The packed value holds the icon cell column (bits 0-2), row (bits 3-5) and frame style (bits 6-7); WPART_HIDDEN hides everything. Small ids (<= 0x12) use the small frame, others the large one. */
void port_TWindowPart_SetFlagAndRect(CPUState* ctx){
 u32 icon=ctx->gpr[3],large=ctx->gpr[4],small=ctx->gpr[5],packed=ctx->gpr[6],table=ctx->gpr[7],flipx=ctx->gpr[8],flipy=ctx->gpr[9],style=ctx->gpr[10];
 /* Hidden: set flag 2 on all three parts; otherwise clear it. */
 u32 fn=(u16)packed==WPART_HIDDEN?PSO3_WinFlags2_Set2:PSO3_WinFlags2_Clear2;guest_call(ctx,fn,small);guest_call(ctx,fn,icon);guest_call(ctx,fn,large);if((u16)packed==WPART_HIDDEN)return;
 /* Icon cell offset in pixels from the packed column/row. */
 u32 sp=port_frame_enter(ctx,0x60);f32 x=(f32)(g_f32(ctx,WPART_CELL_PX)*cv40(ctx,sp+8,(packed&7)^0x80000000u,G_F64_I2D_BIAS_2BD0));
 f32 y=(f32)(g_f32(ctx,WPART_CELL_PX)*cv40(ctx,sp+0x10,((packed>>3)&7)^0x80000000u,G_F64_I2D_BIAS_2BD0));g_w32(ctx,icon+WPART_STYLE,((packed>>6)&3)+4);g_w32(ctx,icon+WPART_TABLE,guest_call(ctx,PSO3_Table_GetPointer6,table));
 /* Place the frames: small frame next to the icon, or only the large frame. */
 if((u16)packed<=0x12){set_fpr(ctx,1,g_f32(ctx,WPART_ICON_SIZE));set_fpr(ctx,2,ctx->fpr[1]);guest_call(ctx,PSO3_Object_StoreVec2At14,icon);
  write_f32(ctx,small+WPART_POS_X,(f32)(g_f32(ctx,icon+WPART_POS_X)-g_f32(ctx,WPART_SMALL_X_OFFSET)));g_w32(ctx,small+WPART_POS_Y,g_u32(ctx,icon+WPART_POS_Y));set_fpr(ctx,1,g_f32(ctx,WPART_SMALL_W));set_fpr(ctx,2,g_f32(ctx,WPART_SMALL_H));guest_call(ctx,PSO3_Object_StoreVec2At14,small);
  set_fpr(ctx,1,g_f32(ctx,WPART_STYLE_W_TABLE+(style<<3)));set_fpr(ctx,2,g_f32(ctx,WPART_STYLE_H_TABLE+(style<<3)));guest_call(ctx,PSO3_TWindowPart_SetScaledRect,small);guest_call(ctx,PSO3_WinFlags2_Set2,large);
 }else{set_fpr(ctx,1,g_f32(ctx,WPART_BIG_ICON_SIZE));set_fpr(ctx,2,ctx->fpr[1]);guest_call(ctx,PSO3_Object_StoreVec2At14,icon);g_w32(ctx,large+WPART_POS_X,g_u32(ctx,icon+WPART_POS_X));g_w32(ctx,large+WPART_POS_Y,g_u32(ctx,icon+WPART_POS_Y));guest_call(ctx,PSO3_WinFlags2_Set2,small);}
 /* Apply the cell offset and optional axis flips. */
 set_fpr(ctx,1,x);set_fpr(ctx,2,y);guest_call(ctx,PSO3_TWindowPart_SetScaledRect,icon);if(flipx)guest_call(ctx,PSO3_Object_SwapFloats20And28,icon);if(flipy)guest_call(ctx,PSO3_Object_SwapFloats24And2c,icon);port_frame_leave(ctx,0x60);
}

/** 801992C4 PSO3_TWindowMenuMainMenu_Update (116 instructions). Lay out the entry heights, then (once the menu has been open for 2 ticks and nothing blocks it) handle pad up/down with repeat, confirm and cancel; finally draw all parts. */
void port_TWindowMenuMainMenu_Update(CPUState* ctx){
 u32 self=ctx->gpr[3];/* Lay out entries; a closed menu starts with its first-frame value. */
 guest_call(ctx,PSO3_TWindowMenu_LayoutEntryHeights,self);if(!(g_u32(ctx,self+WINDOW_FLAGS)&2))g_w32(ctx,self+MENU_FADE,0x01000000);
 if(!guest_call(ctx,PSO3_TWindowMenu_IsFlag74Bit6,self)&&!guest_call(ctx,PSO3_TWindowBase_GetFlag2,self)&&guest_call(ctx,PSO3_UiLayout_IsFlag0Clear)&&guest_call(ctx,PSO3_TWindow_IsIdleAndNotFlag4,self)){
  /* Find the pad of the player that owns this menu. */
  u32 sender=guest_call(ctx,PSO3_Chat_ResolveSenderId,(u32)g_s16(ctx,self+WINDOW_PLAYER)),pad=G_PAD_STATE+sender*PAD_ENTRY_SIZE;
  /* Ignore input while the menu is still opening. */
  if(g_s16(ctx,self+MMENU_OPEN_TICKS)<2){if(!(g_u32(ctx,self+WINDOW_FLAGS)&2))g_w16(ctx,self+MMENU_OPEN_TICKS,g_s16(ctx,self+MMENU_OPEN_TICKS)+1);else guest_call(ctx,PSO3_Pad_ClearHoldCounters,pad);}
  else{
   /* Up / down move the cursor (pad or remote), confirm and cancel act on the entry. */
   if(guest_call(ctx,PSO3_Pad_IsPressedRepeat,pad,PAD_UP,6,1)||guest_call(ctx,PSO3_TWindowMenu_Pad_PressedRepeat,self,0x10))guest_call(ctx,PSO3_TWindowMenu_CursorUpSkipping,self);
   if(guest_call(ctx,PSO3_Pad_IsPressedRepeat,pad,PAD_DOWN,6,1)||guest_call(ctx,PSO3_TWindowMenu_Pad_PressedRepeat,self,0x20))guest_call(ctx,PSO3_TWindowMenu_CursorDownSkipping,self);
   if(guest_call(ctx,PSO3_Pad_IsPressed,pad,MENU_BTN_CONFIRM)||guest_call(ctx,PSO3_TWindowMenu_Pad_Pressed,self,MENU_BTN_CONFIRM))guest_call(ctx,PSO3_TWindowMenu_OnConfirm,self);
   if(guest_call(ctx,PSO3_Pad_IsPressed,pad,MENU_BTN_CANCEL)||guest_call(ctx,PSO3_TWindowMenu_Pad_Pressed,self,MENU_BTN_CANCEL))guest_call(ctx,PSO3_TWindow_PlaySEIfFlag2,self);
  }
 }else g_w16(ctx,self+MMENU_OPEN_TICKS,0);
 /* Per-frame update and draw. */
 guest_call(ctx,PSO3_TWindow_Thunk150ebc,self);guest_call(ctx,PSO3_WinParts_DrawAll,self,self+WINDOW_PARTS);
}

/** 80165758 PSO3_TWindowKeyBoardBase_DrawInputLine (118 instructions). Lay out and draw the typed text, the IME composition and the caret background. The typed text is drawn in two halves around the caret; the composition string is drawn at the caret and underlined. */
void port_TWindowKeyBoardBase_DrawInputLine(CPUState* ctx){
 u32 self=ctx->gpr[3],rect=ctx->gpr[4];if((g_u16(ctx,self+KB_VISIBLE_FLAGS)&2)&&g_s32(ctx,rect+RECT_AGE)<0)return;
 u32 sp=port_frame_enter(ctx,0x30);int caret=1;g_w32(ctx,sp+STK_KB_PEN_X,g_u32(ctx,rect+RECT_OFFSET_X));g_w32(ctx,sp+STK_KB_PEN_Y,g_u32(ctx,rect+RECT_OFFSET_Y));
 /* Measure pass: lay out the text before the caret (pen advances). */
 guest_call(ctx,PSO3_TWindowKeyBoard_DrawWideText,self,rect,sp+STK_KB_PEN_X,g_u32(ctx,self+KB_TEXT),g_u32(ctx,self+KB_CARET),0);
 u32 flags=g_u16(ctx,self+KB_FLAGS);if(flags&2){if(flags&4){guest_call(ctx,PSO3_Font_LayoutGlyphAdvances,self,rect,sp+STK_KB_PEN_X);caret=0;}else guest_call(ctx,PSO3_Font_LayoutGlyphAdvancesAlt,self,rect,sp+STK_KB_PEN_X,g_u32(ctx,self+KB_COMP_TEXT),g_u32(ctx,self+KB_COMP_END));}
 /* Draw pass: restart at the rect origin and draw the text before the caret. */
 guest_call(ctx,PSO3_Nj_Begin2DAndSetSprite_800A2BD4,0);g_w32(ctx,sp+STK_KB_PEN_X,g_u32(ctx,rect+RECT_OFFSET_X));g_w32(ctx,sp+STK_KB_PEN_Y,g_u32(ctx,rect+RECT_OFFSET_Y));
 guest_call(ctx,PSO3_TWindowKeyBoard_DrawWideText,self,rect,sp+STK_KB_PEN_X,g_u32(ctx,self+KB_TEXT),g_u32(ctx,self+KB_CARET),1);
 flags=g_u16(ctx,self+KB_FLAGS);if(flags&2){if(flags&4)guest_call(ctx,PSO3_Font_DrawGlyphSprite,self,rect,sp+STK_KB_PEN_X);
  else{guest_call(ctx,PSO3_TWindowKeyBoard_DrawWideText,self,rect,sp+STK_KB_PEN_X,g_u32(ctx,self+KB_COMP_TEXT),g_u32(ctx,self+KB_COMP_START),1);g_w32(ctx,sp+STK_KB_CARET_X,g_u32(ctx,sp+STK_KB_PEN_X));g_w32(ctx,sp+STK_KB_CARET_Y,g_u32(ctx,sp+STK_KB_PEN_Y));
   u32 start=g_u32(ctx,self+KB_COMP_START),n=g_u32(ctx,self+KB_COMP_END)-start;if(n)guest_call(ctx,PSO3_TWindowKeyBoard_DrawWideText,self,rect,sp+STK_KB_PEN_X,g_u32(ctx,self+KB_COMP_TEXT)+(start<<1),n,1);}
 }else{g_w32(ctx,sp+STK_KB_CARET_X,g_u32(ctx,sp+STK_KB_PEN_X));g_w32(ctx,sp+STK_KB_CARET_Y,g_u32(ctx,sp+STK_KB_PEN_Y));}
 /* Text after the caret, then the caret background. */
 u32 start=g_u32(ctx,self+KB_CARET),n=g_u32(ctx,self+KB_LENGTH)-start;if(n)guest_call(ctx,PSO3_TWindowKeyBoard_DrawWideText,self,rect,sp+STK_KB_PEN_X,g_u32(ctx,self+KB_TEXT)+(start<<1),n,1);
 guest_call(ctx,PSO3_Nj_End2D_Thunk_800A2BB4);if(caret&&!(g_u32(ctx,self+WINDOW_FLAGS)&2))guest_call(ctx,PSO3_TWindowChat_DrawInputBg,rect,sp+STK_KB_CARET_X);port_frame_leave(ctx,0x30);
}

/** 8027F348 PSO3_TCDeckEdit_SubMenu_SelectKind_HandleCursorInput (118 instructions). Cycle the available deck-card kind tabs with pad up/down (ignored while a shortcut is active). Plays the cursor sound and returns 1 when the tab changed, else 0. */
void port_TCDeckEdit_SubMenu_SelectKind_HandleCursorInput(CPUState* ctx){
 u32 self=ctx->gpr[3];if(g_u32(ctx,self+SELKIND_STATE)!=3){ctx->gpr[3]=0;return;}
 /* Pad of the owning player; up/down repeat. */
 u32 slot=guest_call(ctx,PSO3_ReturnZero_80279a1c),pad=G_PAD_MAIN+slot*PAD_ENTRY_SIZE;int up=0,down=0;
 if(!guest_call(ctx,PSO3_ShortCut_IsActive_Thunk))up=guest_call(ctx,PSO3_Pad_IsPressedRepeatWithStick,pad,0x10,6,1)!=0;
 if(!guest_call(ctx,PSO3_ShortCut_IsActive_Thunk))down=guest_call(ctx,PSO3_Pad_IsPressedRepeatWithStick,pad,0x20,6,1)!=0;
 if(!up&&!down){ctx->gpr[3]=0;return;}guest_call(ctx,PSO3_SE_Play_80130608,0x5145C,0,0,0);g_w32(ctx,self+SELKIND_FLAGS,g_u32(ctx,self+SELKIND_FLAGS)&~1u);
 /* Tab order: 0,(1|2),3,4,5. Tab 1 or 2 is only present depending on the mode. */
 s32 kind=g_s32(ctx,self+SELKIND_CURRENT);u32 first=g_u32(ctx,self+SELKIND_MODE)==0?1:2;
 switch(kind){case 0:g_w32(ctx,self+SELKIND_CURRENT,up?5:first);break;case 1:case 2:g_w32(ctx,self+SELKIND_CURRENT,up?0:3);break;case 3:g_w32(ctx,self+SELKIND_CURRENT,up?first:4);break;case 4:g_w32(ctx,self+SELKIND_CURRENT,up?3:5);break;case 5:g_w32(ctx,self+SELKIND_CURRENT,up?4:0);break;}
 ctx->gpr[3]=1;
}

/** 8027EDEC PSO3_TCDeckEdit_SubMenu_SelectKind_StateLoad (118 instructions). Load the localized layers, create the nine kind labels (greying out unavailable ones), the deck-info object and the helper object, then enter state 1. */
void port_TCDeckEdit_SubMenu_SelectKind_StateLoad(CPUState* ctx){
 u32 self=ctx->gpr[3];/* Load the language package and its layers. */
 g_w32(ctx,self+SELKIND_PACKAGE,guest_call(ctx,PSO3_AePackage_CreateForLang,self,SELKIND_AE_DESC,1,5));
 g_w32(ctx,self+SELKIND_TEXT_LAYER,guest_call(ctx,PSO3_TAeLayer_Create,g_u32(ctx,self+SELKIND_PACKAGE),0x69,0x10));g_w32(ctx,self+SELKIND_LIST_LAYER,guest_call(ctx,PSO3_TAeLayer_Create,g_u32(ctx,self+SELKIND_PACKAGE),0x49,1));
 u32 layer=g_u32(ctx,self+SELKIND_LIST_LAYER);if(layer)guest_call(ctx,PSO3_CardObjFlags_Set20_8024F244,layer+AELAYER_EMBEDDED);
 /* Build the nine label entries; the first five are grey when their condition fails. */
 for(u32 i=0;i<SELKIND_ENTRY_COUNT;++i){u32 e=self+SELKIND_ENTRIES+i*SELKIND_ENTRY_SIZE;guest_call(ctx,PSO3_Vec3_Copy_ThunkN,e,SELKIND_ENTRY_POS_TABLE+i*SELKIND_ENTRY_SIZE);g_w32(ctx,e,guest_call(ctx,PSO3_Text27_GetOrDefault,g_u32(ctx,SELKIND_LABEL_IDS+i*4)));if(i<SELKIND_COND_ENTRIES&&!guest_call(ctx,PSO3_Card_CheckCondition,self,i))g_w32(ctx,e+SELKIND_ENTRY_COLOR,SELKIND_DISABLED_COLOR);}
 /* Lay the labels out in the text layer (entry 1 or 2 is skipped depending on the mode). */
 for(u32 i=0;i<SELKIND_ENTRY_COUNT;++i){u32 k=g_u32(ctx,self+SELKIND_MODE);if((i==1&&k==1)||(i==2&&k==0))continue;layer=g_u32(ctx,self+SELKIND_TEXT_LAYER);guest_call(ctx,PSO3_LayoutElem_SetTextBoxed_80224D64,layer?layer+AELAYER_EMBEDDED:0,g_u32(ctx,SELKIND_LABEL_BOX_TABLE+i*4),self+SELKIND_ENTRIES+i*SELKIND_ENTRY_SIZE);}
 /* Deck-info object, refreshed from the deck when both exist. */
 u32 obj=guest_call(ctx,PSO3_Heap_Alloc_80134514,DECKINFO_OBJ_SIZE);if(obj)obj=guest_call(ctx,PSO3_TAeIconDeckInfo_Ctor,obj,self,1);g_w32(ctx,self+SELKIND_DECKINFO,obj);
 if(g_u32(ctx,self+SELKIND_DECK)&&g_u32(ctx,self+SELKIND_DECKINFO))guest_call(ctx,PSO3_DeckInfoPanel_Refresh,g_u32(ctx,self+SELKIND_DECKINFO),g_u32(ctx,self+SELKIND_DECK),1);
 /* Create the helper object once and enter state 1. */
 if(!g_u32(ctx,self+SELKIND_HELPER)){obj=guest_call(ctx,PSO3_Heap_Alloc_80134514,SELKIND_HELPER_OBJ_SIZE);if(obj)obj=guest_call(ctx,PSO3_TObj8047f230_Ctor,obj,self);g_w32(ctx,self+SELKIND_HELPER,obj);}g_w32(ctx,self+SELKIND_STATE,1);
}

/** 801C8594 PSO3_TWindowDD_BuildPlayerNameList (120 instructions). Copy the names of the lobby players into the name buffers and build the three word-select target lists (player words plus fixed list-end words). */
void port_TWindowDD_BuildPlayerNameList(CPUState* ctx){
 u32 table=g_u32(ctx,g_u32(ctx,WS_LISTS)+WSL_PLAYER_WORDS),count=1;g_w16(ctx,table,0x2C7);
 /* Per lobby seat: copy the name (or clear the buffer) and collect the other players as targets. */
 for(u32 i=0;i<MAX_LOBBY_PLAYERS;++i){u32 player=guest_call(ctx,PSO3_PlayerBattleCtx_GetIfNotInBattle,i);
  if(player){u32 name=guest_call(ctx,PSO3_PlayerBattleCtx_GetName,player);guest_call(ctx,SDK_strncpy,g_u32(ctx,g_u32(ctx,WS_NAME_BUFS)+i*4),name,PLAYER_NAME_BYTES);
   if(i!=g_u32(ctx,G_GAME_HUD_SEAT)){g_w16(ctx,table+count*2,WORD_PLAYER_BASE+i);if(++count>=MAX_WORD_TARGETS)break;}}
  else g_w8(ctx,g_u32(ctx,g_u32(ctx,WS_NAME_BUFS)+i*4),0);
 }
 /* First list: "blank" word, the players, then three fixed end words. */
 g_w32(ctx,g_u32(ctx,WS_LISTS)+WSL_PLAYER_COUNT,count);u32 list=g_u32(ctx,g_u32(ctx,WS_LISTS)+WSL_LIST1);g_w16(ctx,list,0x2C4);
 for(u32 i=1;i<count;++i)g_w16(ctx,list+i*2,g_u16(ctx,table+i*2));g_w16(ctx,list+count*2,0x2C5);g_w16(ctx,list+(count+1)*2,0x2C6);g_w16(ctx,list+(count+2)*2,0x2C7);g_w32(ctx,g_u32(ctx,WS_LISTS)+WSL_LIST1_COUNT,count+3);
 /* Second and third lists: same players followed by fixed words. */
 u32 root=g_u32(ctx,WS_LISTS),list2=g_u32(ctx,root+WSL_LIST2),list3=g_u32(ctx,root+WSL_LIST3);g_w16(ctx,list2,0x2C4);g_w16(ctx,list3,0x2C4);
 for(u32 i=1;i<count;++i){u32 word=g_u16(ctx,table+i*2);g_w16(ctx,list2+i*2,word);g_w16(ctx,list3+i*2,word);}g_w16(ctx,list2+count*2,0x2C7);g_w16(ctx,list3+count*2,0x2C7);g_w16(ctx,list2+(count+1)*2,0x2C8);g_w32(ctx,g_u32(ctx,WS_LISTS)+WSL_LIST2_COUNT,count+2);g_w32(ctx,g_u32(ctx,WS_LISTS)+WSL_LIST3_COUNT,count+1);
}

/** 80174B80 PSO3_TWindowStatus_UpdateEntries (122 instructions). Refresh a player status window: name (hidden when the player is gone), rating and the lobby activity label (shown only for busy states 1..3). */
void port_TWindowStatus_UpdateEntries(CPUState* ctx){
 u32 self=ctx->gpr[3],name=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,STATUS_ENTRY_NAME),label=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,STATUS_ENTRY_TITLE),rating=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,STATUS_ENTRY_RATING);
 /* No player or no name: hide the name entry and stop. */
 u32 player=guest_call(ctx,PSO3_PlayerBattleCtx_GetIfNotInBattle,(u32)g_s16(ctx,self+WINDOW_PLAYER));if(!player){guest_call(ctx,PSO3_WinFlags2_Set2,name);return;}
 u32 text=guest_call(ctx,PSO3_PlayerBattleCtx_GetName,player);if(!text){guest_call(ctx,PSO3_WinFlags2_Set2,name);return;}guest_call(ctx,PSO3_WinFlags2_Clear2,name);
 /* Only rewrite the name text when it changed. */
 if(!guest_call(ctx,PSO3_WEntry_GetText,name)||guest_call(ctx,SDK_strcmp,guest_call(ctx,PSO3_WEntry_GetText,name),text))guest_call(ctx,PSO3_WEntry_SetText,name,text,0x20);
 g_w32(ctx,name+WENTRY_COLOR,guest_call(ctx,PSO3_Object_Get28,player));text=guest_call(ctx,PSO3_Text_GetGroup2,STATUS_TEXT_TITLE);guest_call(ctx,PSO3_WEntry_SetText,label,text,0);g_w32(ctx,rating+WENTRY_VALUE,guest_call(ctx,PSO3_Status_GetRatingDisplay,player)+1);
 /* Activity label: look up the state of this seat and its text. */
 label=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,STATUS_ENTRY_ACTIVITY);text=0;if(!guest_call(ctx,PSO3_Scene_GetCurrentSub_8011BAB0)){s32 state=g_s8(ctx,LOBBY_ACTIVITY_STATES+(u32)g_s16(ctx,self+WINDOW_PLAYER));if(state>=1&&state<=3)text=guest_call(ctx,PSO3_Text_GetGroup2,STATUS_TEXT_ACTIVITY_BASE+(u32)state);}
 if(!text){guest_call(ctx,PSO3_WinFlags2_Set2,label);return;}guest_call(ctx,PSO3_WinFlags2_Clear2,label);
 if(!guest_call(ctx,PSO3_WEntry_GetText,label)||guest_call(ctx,SDK_strcmp,guest_call(ctx,PSO3_WEntry_GetText,label),text))guest_call(ctx,PSO3_WEntry_SetText,label,text,0);
}

/** 80181848 PSO3_TWindow_SetEntryFlag2 (122 instructions). Initialize the symbol part editor for an existing part: copy the position, flip flags and slot from the symbol data and pick the editor mode. Returns 0 for a part found at the saved index, 1 when a free slot of a decoration was chosen instead. */
void port_TWindow_SetEntryFlag2(CPUState* ctx){
 u32 self=ctx->gpr[3],kindout=ctx->gpr[4],dirty=ctx->gpr[5];g_w32(ctx,self+PARTSSET_DIRTY_PTR,dirty);g_w32(ctx,g_u32(ctx,self+PARTSSET_DIRTY_PTR),0);
 /* Symbol data: slot usage and part records; free = how many records exist. */
 u32 slots=guest_call(ctx,PSO3_Global_Get5d70),data=guest_call(ctx,PSO3_Object_GetAt1cB);s32 free=guest_call(ctx,PSO3_Object_GetFreeSlots),index=g_s16(ctx,self+PARTSSET_PART);
 /* The saved index still exists: load that record and hide the three entries of each slot. */
  if(free>index){u32 part=data+((u32)index<<2)+SYMDATA_RECORDS;g_w32(ctx,self+PARTSSET_SCALE,g_u32(ctx,PARTSSET_SCALE_VALUE));g_w32(ctx,self+PARTSSET_ORIENTATION,(u32)g_s16(ctx,self+PARTSSET_PART));g_w32(ctx,self+PARTSSET_FREE_SLOT,guest_call(ctx,PSO3_List_FindFreeSlot,slots,0));
  g_w16(ctx,self+PARTSSET_PART,(u32)g_s8(ctx,part));g_w16(ctx,self+PARTSSET_X,g_u8(ctx,part+SYMPART_X));g_w16(ctx,self+PARTSSET_Y,g_u8(ctx,part+SYMPART_Y));g_w32(ctx,g_u32(ctx,self+PARTSSET_FLIPX_PTR),g_u8(ctx,part+SYMPART_FLIPS)&1);g_w32(ctx,g_u32(ctx,self+PARTSSET_FLIPY_PTR),(g_u8(ctx,part+SYMPART_FLIPS)>>1)&1);
  for(u32 i=0;i<SYMDATA_SLOT_COUNT;++i){u32 a=guest_call(ctx,PSO3_TWindow_GetEntry_Thunk5,self,i),b=guest_call(ctx,PSO3_TWindow_GetEntry_Thunk6,self,i),c=guest_call(ctx,PSO3_TWindow_GetEntry_Thunk7,self,i);guest_call(ctx,PSO3_WinFlags2_Set2,a);guest_call(ctx,PSO3_WinFlags2_Set2,b);guest_call(ctx,PSO3_WinFlags2_Set2,c);}g_w8(ctx,self+PARTSSET_KIND,2);ctx->gpr[3]=0;
 /* The record is gone: take the skip-th used slot instead and unpack its packed word. */
  }else{g_w32(ctx,self+PARTSSET_KIND_OUT,kindout);g_w8(ctx,self+PARTSSET_KIND,3);s32 skip=g_s16(ctx,self+PARTSSET_PART)-free;
  for(u32 i=0;i<SYMDATA_SLOT_COUNT;++i){if(!guest_call(ctx,PSO3_IsByteNotFFAtIndexed,slots,i))continue;if(skip-- >0)continue;u32 packed=g_u16(ctx,data+(i<<1)+SYMDATA_SLOTS);
   g_w32(ctx,self+PARTSSET_ORIENTATION,i);g_w32(ctx,self+PARTSSET_FREE_SLOT,i);g_w16(ctx,self+PARTSSET_X,i&1);g_w16(ctx,self+PARTSSET_Y,i/2);g_w16(ctx,self+PARTSSET_PART,packed&0xFF);g_w8(ctx,g_u32(ctx,self+PARTSSET_KIND_OUT),(packed>>8)&7);g_w32(ctx,g_u32(ctx,self+PARTSSET_FLIPX_PTR),(packed>>11)&1);g_w32(ctx,g_u32(ctx,self+PARTSSET_FLIPY_PTR),(packed>>12)&1);break;
  }ctx->gpr[3]=1;
 }
}

/** 8017CC48 PSO3_TWindow_BattleInfo_Open (124 instructions). Build the battle-statistics window: clamp the page, create the entries from the description table, set the localized headings, the player name and the right-aligned rank label. */
void port_TWindow_BattleInfo_Open(CPUState* ctx){
 u32 self=ctx->gpr[3],sp=port_frame_enter(ctx,0x20);if(cv40(ctx,sp+8,g_u32(ctx,self+BINFO_PAGE)^0x80000000u,G_INT_BIAS)>g_f32(ctx,BINFO_MAX_PAGE_F))g_w32(ctx,self+BINFO_PAGE,7);
 guest_call(ctx,PSO3_WinEntries_BuildFromDesc,self+WINDOW_PARTS,BINFO_ENTRY_DESC,(u32)g_s16(ctx,self+WINDOW_PLAYER));/* Heading entries: {entry index, text id}. */
 static const u16 ids[][2]={{0x13,0xBC},{3,0x1E7},{0xB,0x1E8},{0x15,0x1E5},{0x17,0x1E6},{0x19,0xBE}};
 for(u32 i=0;i<sizeof(ids)/sizeof(ids[0]);++i){u32 e=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,ids[i][0]),text=guest_call(ctx,PSO3_Text_GetGroup2,ids[i][1]);guest_call(ctx,PSO3_WEntry_SetText,e,text,0);}
 /* Show the player name. */
 u32 player=guest_call(ctx,PSO3_PlayerBattleCtx_GetIfNotInBattle,(u32)g_s16(ctx,self+WINDOW_PLAYER));if(player){u32 text=guest_call(ctx,PSO3_PlayerBattleCtx_GetName,player),e=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,BINFO_ENTRY_NAME);guest_call(ctx,PSO3_WEntry_SetText,e,text,0x20);}
 /* Show the rank text, right-aligned. */
 u32 identity=guest_call(ctx,PSO3_GetCurrentIdentity_8011B56C,(u32)g_s16(ctx,self+WINDOW_PLAYER));if(identity){u32 text=guest_call(ctx,PSO3_Table_GetPointer8,(u32)g_s8(ctx,identity+BINFO_IDENTITY_RANK)),e=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,BINFO_ENTRY_RANK);guest_call(ctx,PSO3_WEntry_SetText,e,text,0);guest_call(ctx,PSO3_TWindowText_MeasureWrapDefault,e);write_f32(ctx,e+WENTRY_X,(f32)(g_f32(ctx,BINFO_RANK_RIGHT_X)-g_f32(ctx,e+WENTRY_TEXT_W)));}port_frame_leave(ctx,0x20);
}

/** 8016A194 PSO3_TWindowMainMenu_CreateSubWindow (129 instructions). Replace the active subwindow with the one selected by the menu item: delete the old one, then allocate and construct the new one (the item decides class and size). */
void port_TWindowMainMenu_CreateSubWindow(CPUState* ctx){
 u32 self=ctx->gpr[3],item=ctx->gpr[4];g_w32(ctx,self+MAINMENU_FLAGS,g_u32(ctx,self+MAINMENU_FLAGS)|2);/* Mark busy, delete the old subwindow and reset scrolling. */
 guest_call(ctx,PSO3_TWindowMainMenu_DeleteSubWindow,self);guest_call(ctx,PSO3_TWindowMainMenu_ResetScroll,self);u32 obj=g_u32(ctx,self+MAINMENU_CUR_OBJ);if(obj)guest_call(ctx,PSO3_Object_Clear1cBit0,obj);
 /* Pick the object size and constructor for the item. */
 u32 size=0,ctor=0;switch(item){case 8:/* scrolling window */size=0x30;ctor=PSO3_TWindowMainMenu_CreateScrollingWindow;break;case 9:/* game end (9-12) */case 10:case 11:case 12:size=0x2C;ctor=PSO3_TWindowSubGameEnd_Ctor;break;case 18:/* com card */size=0x88;ctor=PSO3_TWindowSubComCard_Ctor;break;case 21:/* shortcut */size=0x94;ctor=PSO3_TWindowSubShortCut_Ctor;break;case 22:/* symbol chat */size=0x60;ctor=PSO3_TWindowSubSymbolChat_Ctor;break;case 23:/* short mail (23-24) */case 24:size=0x60;ctor=PSO3_TWindowSubShortMail_Ctor;break;case 25:/* log */size=0x80;ctor=PSO3_TWindowSubLog_Ctor;break;case 27:/* information board */size=0x914;ctor=PSO3_TWindowSubInformationBoard_Ctor;break;case 34:/* tournament (34-35) */case 35:size=0x28;ctor=PSO3_TWindowTournament_CreateWithRowTableAtLayout;break;case 36:/* card list */case 37:size=0x48;ctor=PSO3_TWindowSubCardList_Ctor;break;default:return;}
 /* Allocate, construct and store the new subwindow. */
 obj=guest_call(ctx,PSO3_Heap_Alloc_80134514,size);if(obj)obj=guest_call(ctx,ctor,obj,self,g_u32(ctx,self+MAINMENU_SCROLL_ARG));g_w32(ctx,self+MAINMENU_SUBWINDOW,obj);
}

static void menu_virtual40(CPUState* ctx,u32 self,u32 off){u32 menu=g_u32(ctx,self+MAINMENU_MENU);guest_call(ctx,g_u32(ctx,g_u32(ctx,menu+OBJ_VTABLE)+off),menu);}
/** 80158074 PSO3_TWindowMainMenu_SelectEntryForBattle (130 instructions). Handle the select button of the main menu for the owning player: close or toggle through the menu object depending on battle and chat state, or select the entry the soft keyboard chose. */
void port_TWindowMainMenu_SelectEntryForBattle(CPUState* ctx){
 u32 self=ctx->gpr[3];if(!g_u32(ctx,self+MAINMENU_MENU)||!guest_call(ctx,PSO3_PlayerBattleCtx_GetIfNotInBattle,g_u32(ctx,self+WINDOW_PLAYER)))return;
 /* Window flags forbid selecting: just close through the menu object. */
 if(guest_call(ctx,PSO3_Object_Get1cHalfBit0B,self)||guest_call(ctx,PSO3_Object_Get1cHalfBit0C,self)){menu_virtual40(ctx,self,0x20);return;}
 /* In a battle stage the menu needs a live player object. */
 if(guest_call(ctx,PSO3_Scene_IsInBattleStage_8022CDD4)){
  if(g_u32(ctx,G_STORY_MODE_WORD_EZ)==1){u32 player=guest_call(ctx,PSO3_Battle_GetPlayerObj_801EC080,g_u32(ctx,self+WINDOW_PLAYER));if(!player||!guest_call(ctx,PSO3_Obj_Get61A0_80158288,player)){menu_virtual40(ctx,self,0x20);return;}}
  int any=0;for(u32 i=0;i<4;++i)if(guest_call(ctx,PSO3_Battle_GetPlayerObj_801EC080,i))any=1;if(!any)return;
 }
 /* Read the confirm button of the owning player (battle: A only, otherwise also Start). */
 u32 sender=guest_call(ctx,PSO3_Chat_ResolveSenderId,g_u32(ctx,self+WINDOW_PLAYER)),selection=guest_call(ctx,PSO3_Kbd_CheckModifiersAndQueue,self),mask=guest_call(ctx,PSO3_Scene_IsInBattleStage_8022CDD4)?8:0x108;
 u32 pad=G_PAD_STATE+sender*PAD_ENTRY_SIZE,pressed=0;
 /* The original's 801581CC call-site hook gives Start to the soft keyboard.
  * guest_call has a sentinel LR, so share that PC adaptation explicitly. */
 if(mask==8||!pc_prompts_menu_start_suppressed(ctx,pad))pressed=guest_call(ctx,PSO3_Pad_IsPressed,pad,mask);
 if(!pressed&&(s16)selection==MAINMENU_NO_SELECTION)return;
 /* A subwindow is open: close or toggle it. */
 if(guest_call(ctx,PSO3_Object_QuerySub24,self)){if(!guest_call(ctx,PSO3_TWindowMainMenu_Window_IsFlag40,self))menu_virtual40(ctx,self,0x20);return;}
 /* Close any chat window, then open the menu or select the chosen entry. */
 if(guest_call(ctx,PSO3_Object_GetSub3c))guest_call(ctx,PSO3_TWindowChat_Close_Thunk);
 if((s16)selection==MAINMENU_NO_SELECTION){if(!guest_call(ctx,PSO3_Object_GetBit1cC))menu_virtual40(ctx,self,0x18);}else guest_call(ctx,PSO3_TWindowMainMenu_TrySelectEntry,g_u32(ctx,self+MAINMENU_MENU),selection);
}

/** 8027B61C PSO3_TCDeckEdit_OpenSelectKindSubMenu (131 instructions). Create the kind submenu if needed (destroying the owned deck-edit objects first), then route its result back into deck editing: rebuild the main screen, advance the card index or store the chosen kind and change state. */
void port_TCDeckEdit_OpenSelectKindSubMenu(CPUState* ctx){
 u32 self=ctx->gpr[3];/* First call: delete the owned objects and create the submenu. */
 if(!g_u32(ctx,self+DECKEDIT_SELKIND_MENU)){guest_call(ctx,PSO3_TCCAeObjDeck_DestroyLayerAndSelf,self);static const u8 owned[]={0xA0,0x9C,0xA4};for(u32 i=0;i<3;++i){u32 obj=g_u32(ctx,self+owned[i]);if(obj){guest_call(ctx,g_u32(ctx,g_u32(ctx,obj+OBJ_VTABLE)+VTBL_DELETE),obj,1);g_w32(ctx,self+owned[i],0);}}
  u32 obj=guest_call(ctx,PSO3_Heap_Alloc_80134514,SELKIND_OBJ_SIZE);if(obj)obj=guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectKind_Ctor,obj,self,g_u32(ctx,self+DECKEDIT_DECK_LAYER),g_u32(ctx,self+DECKEDIT_SELECTED),g_u32(ctx,self+DECKEDIT_STATE));g_w32(ctx,self+DECKEDIT_SELKIND_MENU,obj);
 }
 /* Wait until the submenu is ready; then react to its outcome. */
 if(!guest_call(ctx,PSO3_Object_Get3cB,g_u32(ctx,self+DECKEDIT_SELKIND_MENU)))return;
 /* Finished by the user (confirmed or cancelled). */
 if(guest_call(ctx,PSO3_Object_Get44B,g_u32(ctx,self+DECKEDIT_SELKIND_MENU))){
  if(guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectKind_GetResultFlag40,g_u32(ctx,self+DECKEDIT_SELKIND_MENU))){if(guest_call(ctx,PSO3_TCDeckEdit_IsState630,self,6))guest_call(ctx,PSO3_TCDeckEdit_Set61CNonNeg,self,g_u32(ctx,self+DECKEDIT_CARD_INDEX)+1);guest_call(ctx,PSO3_TCDeckEdit_RebuildMainScreen,self);}
  else if(guest_call(ctx,PSO3_Object_Get4cB,g_u32(ctx,self+DECKEDIT_SELKIND_MENU))){guest_call(ctx,PSO3_Set62C_8027e174,self,5);g_w32(ctx,self+DECKEDIT_SELECTED,guest_call(ctx,PSO3_Object_Get124,g_u32(ctx,self+DECKEDIT_SELKIND_MENU)));}else guest_call(ctx,PSO3_TCDeckEdit_RebuildMainScreen,self);
 }else if(guest_call(ctx,PSO3_Object_Get48C,g_u32(ctx,self+DECKEDIT_SELKIND_MENU))){if(guest_call(ctx,PSO3_TCDeckEdit_IsState630,self,7))guest_call(ctx,PSO3_TCDeckEdit_RebuildMainScreen,self);else if(guest_call(ctx,PSO3_TCDeckEdit_IsState630,self,5)||guest_call(ctx,PSO3_TCDeckEdit_IsState630,self,6))guest_call(ctx,PSO3_Set62C_8027e174,self,4);}
 else{g_w32(ctx,self+DECKEDIT_SELECTED,guest_call(ctx,PSO3_Object_Get124,g_u32(ctx,self+DECKEDIT_SELKIND_MENU)));if(g_u32(ctx,self+DECKEDIT_SELECTED)!=DECKEDIT_NONE_SELECTED)guest_call(ctx,PSO3_Set62C_8027e174,self,3);}
}

/** 801C79D4 PSO3_WordSelect_ComposeSentenceD (131 instructions). Resolve the chosen sentence/template word into the word-select identifier for each dialog kind. Negative results are fixed template ids; the result is returned in r3. */
void port_WordSelect_ComposeSentenceD(CPUState* ctx){
 u32 self=ctx->gpr[3],kind=ctx->gpr[4],group=ctx->gpr[5],choice=ctx->gpr[6];s32 result=-1;
 /* Dispatch on the dialog kind. */
 switch(kind){case 0:{u32 list=guest_call(ctx,PSO3_TWindowDD_GetSentenceTemplateIndex,self);result=(s16)guest_call(ctx,PSO3_ShortList_GetAt,list,choice);if(result==-30){s32 mode=guest_call(ctx,PSO3_TWindowDD_GetLayoutMode,self);if(mode>=0&&mode<=5)result=15+mode;}break;}
 /* Plain kinds use a fixed id. */
 case 1:case 2:case 6:result=-60;break;
 case 3:{u32 word=guest_call(ctx,PSO3_WordSelect_GetWordId,group,choice);if(guest_call(ctx,PSO3_Card_IsIdRange37,word))result=(s16)word==0x43?-70:(s16)word==0x44?-90:-80;else result=-60;break;}
 case 5:result=(s16)guest_call(ctx,PSO3_ShortList_GetAt,0xE,choice);break;
 case 12:{s16 word=guest_call(ctx,PSO3_WordSelect_GetWordId,0xF9,choice);result=word==0x43?-70:word==0x44?-90:-80;break;}
 /* Table-driven kinds: look the row up by the selected index. */
 case 13:{s16 word=guest_call(ctx,PSO3_WordSelect_GetWordId,(u32)-80,choice);u32 table=g_u32(ctx,g_u32(ctx,WORDSEL_TABLES)+(word==0x2C8?0x78:0x80));result=g_s16(ctx,table+((u32)g_s16(ctx,self+WORDSEL_SELECTED)<<1)-0x6E);break;}
 case 14:result=(s16)guest_call(ctx,PSO3_ShortList_GetAt,0xF,(u32)(g_s16(ctx,self+WORDSEL_SELECTED)-WORDSEL_ROW_BASE));break;
 case 15:case 18:result=-50;break;
 case 17:result=(s16)guest_call(ctx,PSO3_ShortList_GetAt,0x11,(u32)(g_s16(ctx,self+WORDSEL_SELECTED)-WORDSEL_ROW_BASE));break;
 }ctx->gpr[3]=(u32)result;
}

/** 8017C9A0 PSO3_TWindow_UpdateRatingDisplay (138 instructions). Refresh the online rating window: win/loss ranks and points, total wins and losses (offline + online) and the playtime label clamped to 9999:59 and right-aligned. */
void port_TWindow_UpdateRatingDisplay(CPUState* ctx){
 u32 self=ctx->gpr[3];if(!guest_call(ctx,PSO3_GetCurrentGameData,(u32)g_s16(ctx,self+WINDOW_PLAYER)))return;u32 entry=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,RATING_ENTRY_ONLINE_ONLY);
 if(g_u32(ctx,G_STORY_MODE_WORD_EZ)==1)guest_call(ctx,PSO3_WinFlags2_Set2,entry);else{u32 visible=guest_call(ctx,PSO3_GlobalFlag_TestBoolViaThunk2);guest_call(ctx,visible?PSO3_WinFlags2_Clear2:PSO3_WinFlags2_Set2,entry);}
 /* Ranks and points from the battle statistics. */
 u32 stats=guest_call(ctx,PSO3_GetBattleStats,(u32)g_s16(ctx,self+WINDOW_PLAYER));entry=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,RATING_ENTRY_WIN_RANK);g_w32(ctx,entry+WENTRY_VALUE,guest_call(ctx,PSO3_WinRating_Get_Thunk,stats)+1);
 entry=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,RATING_ENTRY_LOSS_RANK);g_w32(ctx,entry+WENTRY_VALUE,guest_call(ctx,PSO3_LossRating_GetDisplay,stats)+1);
 entry=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,RATING_ENTRY_WIN_POINTS);g_w32(ctx,entry+WENTRY_VALUE,(u32)((s32)guest_call(ctx,PSO3_WinRating_Get,stats)%100));
 entry=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,RATING_ENTRY_LOSS_POINTS);g_w32(ctx,entry+WENTRY_VALUE,(u32)(g_s32(ctx,stats+RATING_STATS_LOSS_POINTS)%100));
 /* Total wins and losses: offline plus online counters. */
 entry=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,RATING_ENTRY_TOTAL_WINS);u32 offline_n=guest_call(ctx,PSO3_OfflineWins_Get_Thunk,g_u16(ctx,self+WINDOW_PLAYER))&0xFFFF,online_n=guest_call(ctx,PSO3_OnlineWins_Get_Thunk,g_u16(ctx,self+WINDOW_PLAYER))&0xFFFF;g_w32(ctx,entry+WENTRY_VALUE,offline_n+online_n);
 entry=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,RATING_ENTRY_TOTAL_LOSSES);offline_n=guest_call(ctx,PSO3_OfflineLosses_Get_Thunk,g_u16(ctx,self+WINDOW_PLAYER))&0xFFFF;online_n=guest_call(ctx,PSO3_OnlineLosses_Get_Thunk,g_u16(ctx,self+WINDOW_PLAYER))&0xFFFF;g_w32(ctx,entry+WENTRY_VALUE,offline_n+online_n);
 /* Playtime in hours:minutes, clamped. */
 u32 profile=guest_call(ctx,PSO3_GetCurrentGameData,(u32)g_s16(ctx,self+WINDOW_PLAYER)),minutes=guest_call(ctx,PSO3_Profile_UpdatePlaytimeAndTimestamp,profile)/60,hours=minutes/60;minutes%=60;if(hours>RATING_MAX_HOURS){hours=RATING_MAX_HOURS;minutes=RATING_MAX_MINUTES;}
 u32 text=guest_call(ctx,PSO3_StrBuf_GetBase);ctx->cr&=~0x02000000u;guest_call(ctx,SDK_sprintf,text,RATING_PLAYTIME_FMT,hours,minutes);
 /* Show the label right-aligned. */
 entry=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,RATING_ENTRY_PLAYTIME);text=guest_call(ctx,PSO3_StrBuf_GetBase);guest_call(ctx,PSO3_WEntry_SetText,entry,text,0x20);guest_call(ctx,PSO3_TWindowText_MeasureWrapDefault,entry);write_f32(ctx,entry+WENTRY_X,(f32)(g_f32(ctx,RATING_PLAYTIME_RIGHT_X)-g_f32(ctx,entry+WENTRY_TEXT_W)));guest_call(ctx,PSO3_TWindow_ResetF20,entry);
}

/* Scale horizontal quad coordinates about the window's animation origin. */
static void scalex40(CPUState* ctx,u32 q,u32 rect){for(u32 i=0;i<2;++i){f32 origin=g_f32(ctx,rect+RECT_ORIGIN_X),delta=(f32)(g_f32(ctx,q+i*8)-origin);write_f32(ctx,q+i*8,fmaf(g_f32(ctx,rect+RECT_SCALE_X),delta,origin));}}
static void quad40(CPUState* ctx,u32 q,f32 depth){set_fpr(ctx,1,depth);guest_call(ctx,PSO3_Nj_DrawSpriteQuad_8038D670,q);}
static void bar40(CPUState* ctx,int alt){
 u32 self=ctx->gpr[3],q=ctx->gpr[4],rect=ctx->gpr[5];f32 width=g_f32(ctx,self+TWIN_WIDTH),cap;
 if(alt)cap=width<g_f32(ctx,GUEST_R2-0x6230)?(f32)(g_f32(ctx,GUEST_R2-0x623C)*width):g_f32(ctx,GUEST_R2-0x624C);
 else{cap=(f32)(g_f32(ctx,GUEST_R2-0x623C)*width);if(cap>g_f32(ctx,GUEST_R2-0x624C))cap=g_f32(ctx,GUEST_R2-0x624C);}
 f32 depth=(f32)(g_f32(ctx,GUEST_R2-0x6264)/g_f32(ctx,rect+RECT_DEPTH));
 g_w32(ctx,q,g_u32(ctx,rect));write_f32(ctx,q+QUAD_X1,(f32)(g_f32(ctx,rect)+cap));g_w32(ctx,q+QUAD_U0,g_u32(ctx,GUEST_R2-(alt?0x61EC:0x6274)));write_f32(ctx,q+QUAD_U1,alt?g_f32(ctx,GUEST_R2-0x61E8):(f32)(cap*g_f32(ctx,GUEST_R2-0x6254)));scalex40(ctx,q,rect);quad40(ctx,q,depth);
 write_f32(ctx,q,(f32)((f32)(g_f32(ctx,rect)+g_f32(ctx,self+TWIN_WIDTH))-cap));write_f32(ctx,q+QUAD_X1,(f32)(g_f32(ctx,rect)+g_f32(ctx,self+TWIN_WIDTH)));
 write_f32(ctx,q+QUAD_U0,alt?g_f32(ctx,GUEST_R2-0x61E4):(f32)((f32)(g_f32(ctx,GUEST_R2-0x61C4)-cap)*g_f32(ctx,GUEST_R2-0x6254)));g_w32(ctx,q+QUAD_U1,g_u32(ctx,GUEST_R2-(alt?0x61E0:0x61D4)));scalex40(ctx,q,rect);quad40(ctx,q,depth);
 f32 tile=g_f32(ctx,GUEST_R2-0x624C);write_f32(ctx,q,(f32)(tile+g_f32(ctx,rect)));g_w32(ctx,q+QUAD_U0,g_u32(ctx,GUEST_R2-(alt?0x61E8:0x61D8)));g_w32(ctx,q+QUAD_U1,g_u32(ctx,GUEST_R2-(alt?0x61E4:0x6218)));{f32 o=g_f32(ctx,rect+RECT_ORIGIN_X);write_f32(ctx,q,fmaf(g_f32(ctx,rect+RECT_SCALE_X),(f32)(g_f32(ctx,q)-o),o));}
 f32 left=(f32)(g_f32(ctx,rect+RECT_SCALE_X)*(f32)(g_f32(ctx,self+TWIN_WIDTH)-g_f32(ctx,GUEST_R2-0x6230)));
 while(left>=g_f32(ctx,GUEST_R2-0x6274)){
  if(left<tile){write_f32(ctx,q+QUAD_X1,(f32)(g_f32(ctx,q)+left));write_f32(ctx,q+QUAD_U1,(f32)((f32)(g_f32(ctx,GUEST_R2-(alt?0x61DC:0x624C))+left)*g_f32(ctx,GUEST_R2-0x6254)));}
  else write_f32(ctx,q+QUAD_X1,(f32)(g_f32(ctx,q)+tile));quad40(ctx,q,depth);left=(f32)(left-tile);write_f32(ctx,q,(f32)(g_f32(ctx,q)+tile));
 }
}
/** 8014FFF0 PSO3_WinBar_DrawThreeSliceB (143 instructions). Draw textured end caps and repeated center tiles into the caller's quad. */
void port_WinBar_DrawThreeSliceB(CPUState* ctx){bar40(ctx,1);}
/** 80150788 PSO3_WinBar_DrawThreeSlice (141 instructions). Draw the alternate bar end caps and repeated center tiles. */
void port_WinBar_DrawThreeSlice(CPUState* ctx){bar40(ctx,0);}

static void scaley40(CPUState* ctx,u32 q,u32 rect){for(u32 i=0;i<2;++i){f32 origin=g_f32(ctx,rect+RECT_ORIGIN_Y),delta=(f32)(g_f32(ctx,q+QUAD_Y0+i*8)-origin);write_f32(ctx,q+QUAD_Y0+i*8,fmaf(g_f32(ctx,rect+RECT_SCALE_Y),delta,origin));}}
/** 8015022C PSO3_WinBar_DrawFrame (130 instructions). Draw a window frame from the bar texture: top and bottom end caps, then the middle tiled in 32 px steps. Everything is scaled about the rect animation origin vertically. */
void port_WinBar_DrawFrame(CPUState* ctx){
 u32 self=ctx->gpr[3],rect=ctx->gpr[4],sp=port_frame_enter(ctx,0x80),q=sp+STK_WINBAR_QUAD;guest_call(ctx,PSO3_Nj_Begin2D_8038D610,1);guest_call(ctx,PSO3_Nj_SetTexList_80388E20,g_u32(ctx,G_GAME_WINICON_TEXLIST));guest_call(ctx,PSO3_Nj_SetSpriteTexAndColor_8038D904,1,COLOR_WHITE);
 /* Cap size: half the height for short bars, otherwise a fixed tile. */
 f32 h=g_f32(ctx,self+WINBAR_HEIGHT),cap=h<g_f32(ctx,WINBAR_TWO_CAPS)?(f32)(h*g_f32(ctx,WINBAR_HALF)):g_f32(ctx,WINBAR_TILE);
 /* Top cap. */
 g_w32(ctx,q+QUAD_Y0,g_u32(ctx,rect+RECT_Y));write_f32(ctx,q+QUAD_Y1,(f32)(g_f32(ctx,rect+RECT_Y)+cap));g_w32(ctx,q+QUAD_V0,g_u32(ctx,WINBAR_ZERO));g_w32(ctx,q+QUAD_V1,g_u32(ctx,WINBAR_V_0_125));scaley40(ctx,q,rect);guest_call(ctx,PSO3_WinBar_DrawThreeSliceB,self,q,rect);
 /* Bottom cap. */
 f32 bottom=(f32)(g_f32(ctx,rect+RECT_Y)+g_f32(ctx,self+WINBAR_HEIGHT));write_f32(ctx,q+QUAD_Y0,(f32)(bottom-cap));write_f32(ctx,q+QUAD_Y1,bottom);g_w32(ctx,q+QUAD_V0,g_u32(ctx,WINBAR_V_0_25));g_w32(ctx,q+QUAD_V1,g_u32(ctx,WINBAR_V_0_375));scaley40(ctx,q,rect);guest_call(ctx,PSO3_WinBar_DrawThreeSliceB,self,q,rect);
 /* Middle: repeat the tile, the last one shortened to fit. */
 f32 tile=g_f32(ctx,WINBAR_TILE);write_f32(ctx,q+QUAD_Y0,(f32)(tile+g_f32(ctx,rect+RECT_Y)));g_w32(ctx,q+QUAD_V0,g_u32(ctx,WINBAR_V_0_125));g_w32(ctx,q+QUAD_V1,g_u32(ctx,WINBAR_V_0_25));
 f32 step=(f32)(tile*g_f32(ctx,rect+RECT_SCALE_Y)),left=(f32)(g_f32(ctx,self+WINBAR_HEIGHT)-g_f32(ctx,WINBAR_TWO_CAPS));
 {f32 o=g_f32(ctx,rect+RECT_ORIGIN_Y);write_f32(ctx,q+QUAD_Y0,fmaf(g_f32(ctx,rect+RECT_SCALE_Y),(f32)(g_f32(ctx,q+QUAD_Y0)-o),o));}
 while(left>=g_f32(ctx,WINBAR_ZERO)){if(left<tile){step=(f32)(left*g_f32(ctx,rect+RECT_SCALE_Y));write_f32(ctx,q+QUAD_V1,(f32)((f32)(tile+left)*g_f32(ctx,WINBAR_UV_SCALE)));}
  write_f32(ctx,q+QUAD_Y1,(f32)(g_f32(ctx,q+QUAD_Y0)+step));guest_call(ctx,PSO3_WinBar_DrawThreeSliceB,self,q,rect);left=(f32)(left-tile);write_f32(ctx,q+QUAD_Y0,(f32)(g_f32(ctx,q+QUAD_Y0)+step));}
 guest_call(ctx,PSO3_Nj_End2D_8038D650);port_frame_leave(ctx,0x80);
}

/** 801620E4 PSO3_TSpriteWidget_DrawSprite (131 instructions). Animate, clip and draw a sprite with the widget blend flags. The sprite grows from nothing to half-extent staggered by its grid cell; nothing is drawn before its delay has passed. */
void port_TSpriteWidget_DrawSprite(CPUState* ctx){
 u32 self=ctx->gpr[3],rect=ctx->gpr[4],sp=port_frame_enter(ctx,0x80);
 f32 x=g_f32(ctx,self+SPRITE_X),y=g_f32(ctx,self+SPRITE_Y),ratiox=(f32)(x/g_f32(ctx,rect+0x18)),ratioy=(f32)(y/g_f32(ctx,SPRWID_ROW_DIV));
 /* Age of the rect minus the stagger delay of this cell gives the growth amount. */
 f32 age=cv40(ctx,sp+STK_SPRITE_CVT,g_u32(ctx,rect+RECT_AGE)^0x80000000u,G_I2D_MAGIC_S_SPRITE),delay=(f32)((f32)(ratioy+ratiox)*g_f32(ctx,SPRWID_STAGGER));
 f32 centerx=(f32)(g_f32(ctx,rect+RECT_OFFSET_X)+x),centery=(f32)(g_f32(ctx,rect+RECT_OFFSET_Y)+y),denom=(f32)(g_f32(ctx,SPRWID_GROW_DENOM_K)*g_f32(ctx,self+SPRITE_W));
 f32 depth=(f32)(g_f32(ctx,SPRWID_DEPTH_NUM)/fmaf(g_f32(ctx,SPRWID_DEPTH_Z_WEIGHT),g_f32(ctx,self+SPRITE_DEPTH),g_f32(ctx,rect+RECT_DEPTH)));
 f32 amount=(f32)((f32)(g_f32(ctx,SPRWID_GROW_RATE)*(f32)(age-delay))/denom);
 /* Not started yet: nothing to draw; otherwise cap at the full half-extent. */
 if(amount<=g_f32(ctx,SPRWID_ZERO)){port_frame_leave(ctx,0x80);return;}if(amount>g_f32(ctx,SPRWID_HALF))amount=g_f32(ctx,SPRWID_HALF);
 /* Set up blending, texture list and color from the widget. */
 if(g_u16(ctx,self+SPRITE_FLAGS)&SPRITE_FLAG_ALPHA_BLEND)guest_call(ctx,PSO3_Nj_SetAlphaBlendDefault_8009F5B8);guest_call(ctx,PSO3_Nj_Begin2D_8038D610,(g_u16(ctx,self+SPRITE_FLAGS)&SPRITE_FLAG_BLEND_2D)?1:0);guest_call(ctx,PSO3_Nj_SetTexList_80388E20,g_u32(ctx,g_u32(ctx,self+SPRITE_TEXLIST_PTR)));guest_call(ctx,PSO3_Nj_SetSpriteTexAndColor_8038D904,g_u32(ctx,self+SPRITE_TEX_INDEX),g_u32(ctx,self+SPRITE_COLOR));
 /* Quad corners: centre +- amount * size; uv words copied from the widget. */
 f32 low=(f32)(g_f32(ctx,SPRWID_HALF)-amount),high=(f32)(g_f32(ctx,SPRWID_HALF)+amount);u32 q=sp+STK_SPRITE_QUAD;
 write_f32(ctx,q,fmaf(g_f32(ctx,self+SPRITE_W),low,centerx));write_f32(ctx,q+QUAD_X1,fmaf(g_f32(ctx,self+SPRITE_W),high,centerx));write_f32(ctx,q+QUAD_Y0,fmaf(g_f32(ctx,self+SPRITE_H),low,centery));write_f32(ctx,q+QUAD_Y1,fmaf(g_f32(ctx,self+SPRITE_H),high,centery));for(u32 i=0;i<4;++i)g_w32(ctx,q+QUAD_U0+i*4,g_u32(ctx,self+SPRITE_UV+i*4));
 /* Scale by the rect, or clip against it, then draw. */
 if(g_u16(ctx,self+SPRITE_FLAGS)&SPRITE_FLAG_SCALE_RECT){guest_call(ctx,PSO3_Window_ScaleRect_801585A0,rect,q);quad40(ctx,q,depth);}else if(guest_call(ctx,PSO3_TGaugeBar_ClipAndScaleRect_80158AD8,rect,q))quad40(ctx,q,depth);
 guest_call(ctx,PSO3_Nj_End2D_8038D650);guest_call(ctx,PSO3_Nj_SetBlendSrcAlpha_8009F584);port_frame_leave(ctx,0x80);
}

static void iconquad40(CPUState* ctx,u32 self,u32 q,f32 x0,f32 y0,f32 x1,f32 y1,f32 u0,f32 v0,f32 u1,f32 v1,f32 depth){
 write_f32(ctx,q,x0);write_f32(ctx,q+4,y0);write_f32(ctx,q+QUAD_X1,x1);write_f32(ctx,q+QUAD_Y1,y1);write_f32(ctx,q+QUAD_U0,u0);write_f32(ctx,q+QUAD_V0,v0);write_f32(ctx,q+QUAD_U1,u1);write_f32(ctx,q+QUAD_V1,v1);guest_call(ctx,PSO3_Window_ScaleRect_801585A0,self,q);quad40(ctx,q,depth);
}
/** 80182578 PSO3_WinIcon_DrawThreeSlice (134 instructions). Draw an icon stretched to the width in f1: a left cap, a center strip sampled 20 px around its middle and a right cap, all from one icon cell of the uv table. */
void port_WinIcon_DrawThreeSlice(CPUState* ctx){
 u32 self=ctx->gpr[3],pos=ctx->gpr[4],index=ctx->gpr[5],sp=port_frame_enter(ctx,0xA0);f32 width=(f32)((f32)ctx->fpr[1]+g_f32(ctx,WINICON_BOTH_CAPS)),depth=(f32)(g_f32(ctx,WINICON_DEPTH_NUM)/(f32)(g_f32(ctx,WINICON_DEPTH_BIAS)+g_f32(ctx,self+WINICON_DEPTH_BASE)));
 guest_call(ctx,PSO3_Nj_Begin2D_8038D610,1);guest_call(ctx,PSO3_Nj_SetTexList_80388E20,g_u32(ctx,G_GAME_WINICON_TEXLIST));guest_call(ctx,PSO3_Nj_SetSpriteTexAndColor_8038D904,1,g_u32(ctx,self+WINICON_COLOR));
 /* uv of the icon cell, cap size and uv scale. */
 u32 uv=WINICON_UV_TABLE+((index<<3)&0x7F8);f32 cap=g_f32(ctx,WINICON_CAP_W),height=g_f32(ctx,WINICON_H),scale=g_f32(ctx,WINICON_UV_SCALE);
 f32 x=g_f32(ctx,pos),y=g_f32(ctx,pos+4),u=g_f32(ctx,uv),v=g_f32(ctx,uv+4);
 /* Left cap. */
 iconquad40(ctx,self,sp+STK_ICON_LEFT_QUAD,x,y,(f32)(cap+x),(f32)(height+y),(f32)(u*scale),(f32)(v*scale),(f32)((f32)(cap+u)*scale),(f32)((f32)(height+v)*scale),depth);
 x=g_f32(ctx,pos);y=g_f32(ctx,pos+4);u=g_f32(ctx,uv);v=g_f32(ctx,uv+4);f32 start=(f32)(cap+x),end=(f32)(cap+u),inset=g_f32(ctx,WINICON_MID_INSET);
 /* Center strip stretched over the requested width. */
 iconquad40(ctx,self,sp+STK_ICON_MID_QUAD,start,y,(f32)(start+width),(f32)(height+y),(f32)((f32)(end-inset)*scale),(f32)(v*scale),(f32)((f32)(inset+end)*scale),(f32)((f32)(height+v)*scale),depth);
 x=g_f32(ctx,pos);y=g_f32(ctx,pos+4);u=g_f32(ctx,uv);v=g_f32(ctx,uv+4);start=(f32)(cap+(f32)(x+width));
 /* Right cap. */
 iconquad40(ctx,self,sp+STK_ICON_RIGHT_QUAD,start,y,(f32)(cap+start),(f32)(height+y),(f32)((f32)(cap+u)*scale),(f32)(v*scale),(f32)((f32)(g_f32(ctx,WINICON_BOTH_CAPS)+u)*scale),(f32)((f32)(height+v)*scale),depth);guest_call(ctx,PSO3_Nj_End2D_8038D650);port_frame_leave(ctx,0xA0);
}

static u32 colorbyte40(CPUState* ctx,u32 reg,f32 v,u32 at){u64 bits;union{u64 u;f64 d;}x;x.d=v;if(ppc_fctiw(ctx,v,true,&bits))x.u=bits;ctx->fpr[reg]=x.d;g_w32(ctx,at,(u32)(x.u>>32));g_w32(ctx,at+4,(u32)x.u);return (u32)x.u;}
/** 80223B60 PSO3_LayoutElem_DrawTextWrapped (136 instructions). Wrap text at glyph boundaries to the element width and draw each line, 20 px apart, tinted by the element color and the global text tint. Handles SJIS double-byte characters and newlines. */
void port_LayoutElem_DrawTextWrapped(CPUState* ctx){
 u32 self=ctx->gpr[3],index=ctx->gpr[4],text=ctx->gpr[5],sp=port_frame_enter(ctx,0x3D0);f32 width=g_f32(ctx,g_u32(ctx,self+LAYOUT_ELEMS)+index*LAYOUT_ELEM_SIZE+LAYOUT_ELEM_WIDTH);int sjis=g_u32(ctx,G_GAME_FONT_SINGLE_BYTE_OK)==0;
 /* Text origin vector (x, y = 0, z from the element). */
 g_w32(ctx,sp+STK_TEXT_POS_SRC,g_u32(ctx,LAYOUT_ZERO));g_w32(ctx,sp+STK_TEXT_POS_SRC_Y,g_u32(ctx,LAYOUT_ZERO));g_w32(ctx,sp+STK_TEXT_POS_SRC_Z,g_u32(ctx,self+LAYOUT_Z));f32 byte_scale=g_f32(ctx,LAYOUT_BYTE_SCALE);
 /* Element RGBA (0..1 floats) to bytes, then modulated by the global tint. */
 u32 r=colorbyte40(ctx,1,(f32)(byte_scale*g_f32(ctx,self+LAYOUT_COLOR_R)),sp+STK_CVT_R),g=colorbyte40(ctx,0,(f32)(byte_scale*g_f32(ctx,self+LAYOUT_COLOR_G)),sp+STK_CVT_G),b=colorbyte40(ctx,2,(f32)(byte_scale*g_f32(ctx,self+LAYOUT_COLOR_B)),sp+STK_CVT_B),a=colorbyte40(ctx,1,(f32)(byte_scale*g_f32(ctx,self+LAYOUT_COLOR_A)),sp+STK_CVT_A);
 u32 color=guest_call(ctx,PSO3_Color_Modulate_80228548,(r<<24)|(g<<16)|(b<<8)|a,g_u32(ctx,G_GAME_TEXT_TINT));guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,sp+STK_TEXT_POS,sp+STK_TEXT_POS_SRC);
 /* Fill one line at a time; break at a newline or when the next glyph would exceed the width. */
 u32 cursor=text,last=text;while(g_u8(ctx,cursor)){u32 dst=sp+STK_LINE_BUF;while(g_u8(ctx,cursor)){
   u32 c=g_u8(ctx,cursor);if(c==10){g_w8(ctx,dst,0);++cursor;last=cursor;break;}
   if(sjis&&((c&0xE0)==0x80||(c&0xE0)==0xE0)&&g_u8(ctx,cursor+1)){g_w8(ctx,dst++,g_u8(ctx,cursor++));}
   g_w8(ctx,dst,g_u8(ctx,cursor++));g_w8(ctx,++dst,0);u32 measured=guest_call(ctx,PSO3_Font_MeasureWidth_800A239C,sp+STK_LINE_BUF);f32 line_w=cv40(ctx,sp+STK_CVT_G,measured,G_GAME_MAGIC_U32_M);
   if(line_w>width){g_w8(ctx,dst-(cursor-last),0);cursor=last;break;}last=cursor;
  }
  /* Draw the line and move down one line height. */
  set_fpr(ctx,1,g_f32(ctx,sp+STK_TEXT_POS));set_fpr(ctx,2,g_f32(ctx,sp+STK_TEXT_POS_Y));set_fpr(ctx,3,g_f32(ctx,sp+STK_TEXT_POS_Z));guest_call(ctx,PSO3_Font_DrawString_800A2C18,sp+STK_LINE_BUF,color,6);write_f32(ctx,sp+STK_TEXT_POS_Y,(f32)(g_f32(ctx,sp+STK_TEXT_POS_Y)+g_f32(ctx,LAYOUT_LINE_H)));
 }port_frame_leave(ctx,0x3D0);
}

/** 802F09E4 PSO3_TCCAeObjCard_Update (8 instructions). Shared window/text adapter; preserves the original argument transformation and return value. */
void port_TCCAeObjCard_Update(CPUState* ctx){ctx->gpr[3]=guest_call(ctx,PSO3_TCCAeObjCardBase_Update,ctx->gpr[3]);}

/** 80154A44 PSO3_ShortCut_IsActive_Thunk (8 instructions). Shared window/text adapter; preserves the original argument transformation and return value. */
void port_ShortCut_IsActive_Thunk(CPUState* ctx){ctx->gpr[3]=guest_call(ctx,PSO3_ShortCut_IsActive,ctx->gpr[3]);}

/** 8018300C PSO3_Object_ProcessQ (8 instructions). Shared window/text adapter; preserves the original argument transformation and return value. */
void port_Object_ProcessQ(CPUState* ctx){ctx->gpr[3]=guest_call(ctx,PSO3_Object_Accumulate1cWith20,ctx->gpr[3]);}

/** 80182FEC PSO3_Thunk_80182978 (8 instructions). Shared window/text adapter; preserves the original argument transformation and return value. */
void port_Thunk_80182978(CPUState* ctx){ctx->gpr[3]=guest_call(ctx,PSO3_WinIcon_DrawAndText,ctx->gpr[3]);}

/** 8017CBC8 PSO3_OfflineLosses_Get_Thunk (8 instructions). Shared window/text adapter; preserves the original argument transformation and return value. */
void port_OfflineLosses_Get_Thunk(CPUState* ctx){ctx->gpr[3]=guest_call(ctx,PSO3_OfflineLosses_Get,ctx->gpr[3]);}

/** 8017CC08 PSO3_OfflineWins_Get_Thunk (8 instructions). Shared window/text adapter; preserves the original argument transformation and return value. */
void port_OfflineWins_Get_Thunk(CPUState* ctx){ctx->gpr[3]=guest_call(ctx,PSO3_OfflineWins_Get,ctx->gpr[3]);}

/** 8019471C PSO3_UIObject_DeleteWrap (8 instructions). Shared window/text adapter; preserves the original argument transformation and return value. */
void port_UIObject_DeleteWrap(CPUState* ctx){ctx->gpr[3]=guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,ctx->gpr[3]);}

/** 80153CAC PSO3_Object_SetGlobalPos_Thunk (8 instructions). Shared window/text adapter; preserves the original argument transformation and return value. */
void port_Object_SetGlobalPos_Thunk(CPUState* ctx){ctx->gpr[3]=guest_call(ctx,PSO3_Object_SetGlobalPos,ctx->gpr[3]);}

/** 802A4DAC PSO3_UIObject_MarkForDelete_Thunk (8 instructions). Shared window/text adapter; preserves the original argument transformation and return value. */
void port_UIObject_MarkForDelete_Thunk(CPUState* ctx){ctx->gpr[3]=guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,ctx->gpr[3]);}

/** 80160A80 PSO3_TIconRow_Update (9 instructions). Shared window/text adapter; preserves the original argument transformation and return value. */
void port_TIconRow_Update(CPUState* ctx){ctx->gpr[3]=guest_call(ctx,PSO3_Object_Mask2_4,ctx->gpr[3]);}

/** 80162754 PSO3_TPairText_Update (9 instructions). Shared window/text adapter; preserves the original argument transformation and return value. */
void port_TPairText_Update(CPUState* ctx){ctx->gpr[3]=guest_call(ctx,PSO3_TPairText_TestFlag4,ctx->gpr[3]);}

/** 80161D5C PSO3_WEntry_SetText_Thunk (9 instructions). Shared window/text adapter; preserves the original argument transformation and return value. */
void port_WEntry_SetText_Thunk(CPUState* ctx){ctx->gpr[3]=guest_call(ctx,PSO3_WEntry_SetText,ctx->gpr[3],ctx->gpr[4],0);}

/** 8018283C PSO3_Widget_SetByte18AndRefresh (9 instructions). Shared window/text adapter; preserves the original argument transformation and return value. */
void port_Widget_SetByte18AndRefresh(CPUState* ctx){u32 self=ctx->gpr[3];g_w8(ctx,self+0x18,ctx->gpr[4]);ctx->gpr[3]=guest_call(ctx,PSO3_Object_SetSentinel14,self);}

/** 80132B48 PSO3_Str_Len256 (9 instructions). Shared window/text adapter; preserves the original argument transformation and return value. */
void port_Str_Len256(CPUState* ctx){ctx->gpr[3]=guest_call(ctx,PSO3_strnlen,ctx->gpr[3],0x100);}

/** 8017D51C PSO3_Object_GetFreeSlots (9 instructions). Shared window/text adapter; preserves the original argument transformation and return value. */
void port_Object_GetFreeSlots(CPUState* ctx){ctx->gpr[3]=12-guest_call(ctx,PSO3_Table_CountFree12Default,ctx->gpr[3]);}

/** 801702B4 PSO3_Params8045bcf4_Set (9 instructions). Shared window/text adapter; preserves the original argument transformation and return value. */
void port_Params8045bcf4_Set(CPUState* ctx){u32 self=ctx->gpr[3],x=g_u32(ctx,self),y=g_u32(ctx,self+4);g_w32(ctx,G_WINDOWMESSAGE_POS,x);g_w32(ctx,G_WINDOWMESSAGE_POS_Y,y);g_w32(ctx,0x8045BCD4u,ctx->gpr[4]);}

/** 8030C1C4 PSO3_Text_GetGroup2ViaThunk (9 instructions). Shared window/text adapter; preserves the original argument transformation and return value. */
void port_Text_GetGroup2ViaThunk(CPUState* ctx){ctx->gpr[3]=guest_call(ctx,PSO3_Text_GetGroup2,ctx->gpr[3]+0x1AE);}

/** 8016E514 PSO3_Params8045bbdc_Set (9 instructions). Shared window/text adapter; preserves the original argument transformation and return value. */
void port_Params8045bbdc_Set(CPUState* ctx){u32 self=ctx->gpr[3],x=g_u32(ctx,self),y=g_u32(ctx,self+4);g_w32(ctx,G_WINDOWADDITIONLIST_POS,x);g_w32(ctx,G_WINDOWADDITIONLIST_POS_Y,y);g_w32(ctx,0x8045BBD4u,ctx->gpr[4]);}

/** 801635D8 PSO3_Text_ConvertToU16At70 (9 instructions). Shared window/text adapter; preserves the original argument transformation and return value. */
void port_Text_ConvertToU16At70(CPUState* ctx){ctx->gpr[3]=guest_call(ctx,PSO3_Text_ConvertToU16,ctx->gpr[3]+0x70);}

/** 80175170 PSO3_Text_GetGroup2_Thunk2 (9 instructions). Shared window/text adapter; preserves the original argument transformation and return value. */
void port_Text_GetGroup2_Thunk2(CPUState* ctx){ctx->gpr[3]=guest_call(ctx,PSO3_Text_GetGroup2,ctx->gpr[4]+0xC9);}

/** 8016F200 PSO3_Object_SetGlobalPos (9 instructions). Shared window/text adapter; preserves the original argument transformation and return value. */
void port_Object_SetGlobalPos(CPUState* ctx){u32 self=ctx->gpr[3],x=g_u32(ctx,self),y=g_u32(ctx,self+4);g_w32(ctx,G_WINDOWMENUINFOMATION_POS,x);g_w32(ctx,G_WINDOWMENUINFOMATION_POS_Y,y);g_w32(ctx,0x8045BC14u,ctx->gpr[4]);}

/** 8027E134 PSO3_TCDeckEdit_GetCardObjViaThunk3 (9 instructions). Shared window/text adapter; preserves the original argument transformation and return value. */
void port_TCDeckEdit_GetCardObjViaThunk3(CPUState* ctx){u32 self=ctx->gpr[3];ctx->gpr[3]=guest_call(ctx,PSO3_TCDeckEdit_GetCardObj_Thunk2,self,g_u32(ctx,self+DECKEDIT_CARD_INDEX));}

/** 80156030 PSO3_ShortCut_GetEntry_Thunk4 (9 instructions). Shared window/text adapter; preserves the original argument transformation and return value. */
void port_ShortCut_GetEntry_Thunk4(CPUState* ctx){ctx->gpr[3]=guest_call(ctx,PSO3_ShortCut_GetEntry_Thunk,ctx->gpr[3],ctx->gpr[4],0);}

/** 80025C28 PSO3_Text_GetGroup2 (10 instructions). Shared window/text adapter; preserves the original argument transformation and return value. */
void port_Text_GetGroup2(CPUState* ctx){ctx->gpr[3]=guest_call(ctx,PSO3_Text_GetString_8008DBDC,2,ctx->gpr[3]);}
