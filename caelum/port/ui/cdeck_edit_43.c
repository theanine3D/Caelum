/* Batch43: deck/word-select/soft-keyboard input, cursor creation and UI drawing. */
#include "port.h"
#include <math.h>
#define C43(off) g_f32(ctx,GUEST_R2-(off))
static void set_fpr(CPUState* ctx,int r,double v){ctx->fpr[r]=v;ctx->ps1[r]=v;}
static void write_f32(CPUState* ctx,u32 at,double v){union{f32 f;u32 u;}x={(f32)v};g_w32(ctx,at,x.u);}
static f32 cv43(CPUState* ctx,u32 at,u32 low,u32 bias){
 union{u64 u;f64 d;}x={((u64)0x43300000u<<32)|low},b={((u64)g_u32(ctx,bias)<<32)|g_u32(ctx,bias+4)};
 g_w32(ctx,at,0x43300000u);g_w32(ctx,at+4,low);return (f32)(x.d-b.d);
}
static void play_sound(CPUState* ctx,u32 id){guest_call(ctx,PSO3_SE_Play_80130608,id,0,0,0);}

/* Object field offsets (TCDeckEdit sub-menu, TWindowDD word select, TWindowKeyBoardSoft). */
enum {
 /* TCDeckEdit */
 DECKEDIT_INFO_PANEL = 0x38, DECKEDIT_KIND = 0x100, DECKEDIT_SEL_KIND = 0x11C, DECKEDIT_RESULT = 0x124,
 DECKEDIT_STATE = 0x128, DECKEDIT_ERR_FLAGS = 0x12C, DECKEDIT_FADE = 0x130, DECKEDIT_REPEAT_TIMER = 0xC1C,
 DECKEDIT_DECK = 0x1900, DECKEDIT_HOLD_FLAGS = 0x2558,
 /* TWindowDD */
 WDD_ROW_INDEX = 0x20, WDD_ROWS = 0x24, WDD_CHILDREN = 0x28, WDD_PAD = 0x1C, WDD_PREVIEW_VALUE = 0x7C,
 WDD_CHOICE = 0x80, WDD_FLAGS = 0x94, WDD_MODE = 0xA8, WDD_PENDING = 0xAC, WDD_SENTENCE = 0xC4, WDD_SAVED_SENTENCE = 0xE0,
 WORDSEL_PAGE_MODE = 0xB0, WORDSEL_SENTENCE = 0xC0,
 /* TWindow (child window of the word select) */
 WINDOW_FRAMES_LEFT = 0x54,
 /* TWindowKeyBoardSoft */
 KB_FLAGS = 0x64, KB_PAGE = 0x68, KB_COL = 0x69, KB_ROW = 0x6A, KB_CHAT = 0x70,
 /* stack slots */
 STK_ENTRY = 8
};
/* Sound effect ids. */
#define SE_CONFIRM 0x51424u
#define SE_CANCEL 0x51426u
#define SE_ERROR 0x51435u
#define SE_CURSOR_MOVE 0x51433u
#define SE_CARD_CHANGE 0x5145Cu
#define SE_DECK_FULL 0x51208u
/* Soft keyboard key tables: cell -> key id, key id -> width-1 / step back. */
#define KB_KEY_TABLE G_KB_KEY_TABLE
#define KB_STEP_RIGHT_TABLE G_KB_STEP_RIGHT_TABLE
#define KB_STEP_LEFT_TABLE G_KB_STEP_LEFT_TABLE
static void kind_exit43(CPUState* ctx,u32 self){
 switch(g_s32(ctx,self+DECKEDIT_KIND)){
 case 5:g_w32(ctx,self+DECKEDIT_STATE,5);break;
 case 7:g_w32(ctx,self+DECKEDIT_STATE,8);break;
 case 6:{u32 fade=g_u32(ctx,self+DECKEDIT_FADE);if(fade)guest_call(ctx,PSO3_UiFade_Start,fade,0,0);
  g_w32(ctx,self+DECKEDIT_STATE,6);g_w32(ctx,self+DECKEDIT_RESULT,0xFFFFFFFFu);g_w32(ctx,self+0x4C,1);g_w32(ctx,self+0x44,1);break;}
 }
}
/* TCDeckEdit_SubMenu_SelectKind fields (named in readability round 3). */
enum {
    SELKIND_CANCELLED = 0x48,   /* u32 set when the menu is cancelled */
};

/** 8027F04C PSO3_TCDeckEdit_SubMenu_SelectKind_HandleButtons (191 instructions). Handle kind selection, cancellation and confirmation in original input priority order. */
void port_TCDeckEdit_SubMenu_SelectKind_HandleButtons(CPUState* ctx){
 /* Only act while the kind-selection state (3) is active. */
 u32 self=ctx->gpr[3];if(g_s32(ctx,self+DECKEDIT_STATE)!=3)return;
 u32 slot=guest_call(ctx,PSO3_ReturnZero_80279a1c),pad=G_PAD_MAIN+slot*0x50;
 /* Pad bit 8 leaves the menu; bit 2 cancels with fade; bit 4 confirms the highlighted kind. Shortcut menu blocks all three. */
 if(!guest_call(ctx,PSO3_ShortCut_IsActive_Thunk)&&guest_call(ctx,PSO3_Pad_IsPressed,pad,8)){
  kind_exit43(ctx,self);
  if(!guest_call(ctx,PSO3_ShortCut_IsActive_Thunk)&&guest_call(ctx,PSO3_Pad_IsPressed,pad,8))play_sound(ctx,SE_CONFIRM);else play_sound(ctx,SE_CANCEL);
 }else if(!guest_call(ctx,PSO3_ShortCut_IsActive_Thunk)&&guest_call(ctx,PSO3_Pad_IsPressed,pad,2)){
  u32 fade=g_u32(ctx,self+DECKEDIT_FADE);if(fade)guest_call(ctx,PSO3_UiFade_Start,fade,0,10);
  g_w32(ctx,self+DECKEDIT_STATE,6);g_w32(ctx,self+DECKEDIT_RESULT,0xFFFFFFFFu);g_w32(ctx,self+SELKIND_CANCELLED,1);play_sound(ctx,SE_CANCEL);
 }else if(!guest_call(ctx,PSO3_ShortCut_IsActive_Thunk)&&guest_call(ctx,PSO3_Pad_IsPressed,pad,4)){
  if(g_s32(ctx,self+DECKEDIT_SEL_KIND)==5){kind_exit43(ctx,self);play_sound(ctx,SE_CONFIRM);}
  else if(guest_call(ctx,PSO3_Card_CheckCondition,self,g_u32(ctx,self+DECKEDIT_SEL_KIND))){
   g_w32(ctx,self+DECKEDIT_RESULT,g_u32(ctx,self+DECKEDIT_SEL_KIND));u32 fade=g_u32(ctx,self+DECKEDIT_FADE);
   if(fade)guest_call(ctx,PSO3_UiFade_Start,fade,0,0);g_w32(ctx,self+DECKEDIT_STATE,6);play_sound(ctx,SE_CONFIRM);
  }else{play_sound(ctx,SE_ERROR);g_w32(ctx,self+DECKEDIT_ERR_FLAGS,g_u32(ctx,self+DECKEDIT_ERR_FLAGS)|1);}
 }
}
/** 801C4E5C PSO3_TWindowDD_Update (193 instructions). Drive word-select confirmation, preview, category push and pop transitions. */
void port_TWindowDD_Update(CPUState* ctx){
 /* Sync the choice widget state, then the row preview value. */
 u32 self=ctx->gpr[3],choice=g_u32(ctx,self+WDD_CHOICE);
 if(choice)guest_call(ctx,PSO3_Ui_SetClamped68,choice,!g_u32(ctx,self+WORDSEL_PAGE_MODE)?2:g_s16(ctx,self+WDD_SENTENCE)>1?0:1);
 u32 row=g_u32(ctx,self+WDD_ROWS+g_u32(ctx,self+WDD_ROW_INDEX)*4);
 if(g_u32(ctx,self+WDD_PREVIEW_VALUE)&&row){u32 v=guest_call(ctx,PSO3_Object_Sub6c70,row);guest_call(ctx,PSO3_Ui_SetFloat70FromInt,g_u32(ctx,self+WDD_PREVIEW_VALUE),v);}
 /* Mode 1: the choice list is open (confirm/cancel/close). Mode 0: browsing categories and pushing/popping levels. */
 switch(g_s32(ctx,self+WDD_MODE)){
 case 1:{
  guest_call(ctx,PSO3_WordSelect_WaitForKeyRepeat,g_u32(ctx,self+WDD_CHOICE));int close=0;
  if(guest_call(ctx,PSO3_TWindowDD_IsConfirmPressed,self)){
   choice=g_u32(ctx,self+WDD_CHOICE);
   if(choice)switch((s32)guest_call(ctx,PSO3_Object_Get6cB,choice)){
    case 0:guest_call(ctx,PSO3_TWindowDD_PlayConfirmSE);guest_call(ctx,PSO3_TWindowDD_FinishSend,self);guest_call(ctx,PSO3_TWindowDD_Sentence_Copy,g_u32(ctx,self+WORDSEL_SENTENCE),self+WDD_SAVED_SENTENCE);break;
    case 1:guest_call(ctx,PSO3_TWindowDD_PlayCancelSE);g_w32(ctx,self+WDD_FLAGS,g_u32(ctx,self+WDD_FLAGS)|2);close=1;break;
    case 2:guest_call(ctx,PSO3_TWindowDD_PlayCancelSE);guest_call(ctx,PSO3_TWindowDD_FinishCancel,self);break;
   }
  }else if(guest_call(ctx,PSO3_TWindowDD_IsCancelPressed,self)){
   guest_call(ctx,PSO3_TWindowDD_PlayCancelSE);g_w32(ctx,self+WDD_FLAGS,g_u32(ctx,self+WDD_FLAGS)|2);close=1;
  }else if(guest_call(ctx,PSO3_Pad_AnyPressedRepeat,self+WDD_PAD,0x10000040)){guest_call(ctx,PSO3_SE_Play_Thunk6);close=1;}
  if(close){
   g_w32(ctx,self+WDD_MODE,0);guest_call(ctx,PSO3_Object_Set64One,g_u32(ctx,self+WDD_CHOICE));guest_call(ctx,PSO3_Object_Clear64Set90,row);
   if(g_s16(ctx,self+WDD_SENTENCE)>0)guest_call(ctx,PSO3_TWindowDD_UpdatePreview,self,self+WDD_SENTENCE);
  }break;
 }
 case 0:switch(g_s32(ctx,self+WDD_PENDING)){
  case 0:
   if(g_s32(ctx,self+0xB8)!=1&&guest_call(ctx,PSO3_Pad_IsPressedWithStickOrPad,self+WDD_PAD,0x20000080)){
    guest_call(ctx,PSO3_SE_Play_Thunk6);g_w32(ctx,self+WDD_MODE,1);
    u32 v=guest_call(ctx,PSO3_Object_Get70,g_u32(ctx,self+WDD_ROWS+g_u32(ctx,self+WDD_ROW_INDEX)*4));
    guest_call(ctx,PSO3_Ui_SetClampedState,g_u32(ctx,self+WDD_CHOICE),v);guest_call(ctx,PSO3_Object_Set64Set90,row);
    guest_call(ctx,PSO3_TWindowDD_Sentence_Copy,self+WDD_SAVED_SENTENCE,self+WDD_SENTENCE);
    if(g_s16(ctx,self+WDD_SAVED_SENTENCE)>0){g_w16(ctx,self+WDD_SAVED_SENTENCE,g_u16(ctx,self+WDD_SAVED_SENTENCE)-1);guest_call(ctx,PSO3_TWindowDD_UpdatePreview,self,self+WDD_SAVED_SENTENCE);}
   }else{guest_call(ctx,PSO3_TWindowDD_OpenCategory,self);g_w32(ctx,self+WDD_FLAGS,0);}break;
  case 1:{u32 child=g_u32(ctx,self+WDD_CHILDREN+g_u32(ctx,self+WDD_ROW_INDEX)*4);
   if(child&&!g_u32(ctx,child+WINDOW_FRAMES_LEFT)){guest_call(ctx,PSO3_TWindowDD_PushLevel,self);g_w32(ctx,self+WDD_PENDING,0);}break;}
  case 2:if(!g_u32(ctx,g_u32(ctx,self+WDD_ROWS+g_u32(ctx,self+WDD_ROW_INDEX)*4)+WINDOW_FRAMES_LEFT)){guest_call(ctx,PSO3_TWindowDD_PopLevel,self);g_w32(ctx,self+WDD_PENDING,0);}break;
 }break;
 }
}
/** 80167E80 PSO3_TWindowKeyBoardSoft_InputMoveCursor (203 instructions). Move the soft keyboard cursor with pad repeats, candidate shortcuts and variable-width key tables. */
void port_TWindowKeyBoardSoft_InputMoveCursor(CPUState* ctx){
 u32 self=ctx->gpr[3],pad=G_PAD_STATE+ctx->gpr[4]*0x50;
 u32 repeat=(g_u32(ctx,self+KB_FLAGS)&2)?PSO3_Pad_IsPressedRepeat:PSO3_Pad_IsPressedRepeatWithStick;
 if(!guest_call(ctx,repeat,pad,0x3C0000F0,6,2))return;
 s32 dx=0,dy=0;
 if(guest_call(ctx,repeat,pad,0x04000010,6,2))dy=-1;
 if(guest_call(ctx,repeat,pad,0x08000020,6,2))dy=(s8)(dy+1);
 if(guest_call(ctx,repeat,pad,0x10000040,6,2))dx=-1;
 if(guest_call(ctx,repeat,pad,0x20000080,6,2))++dx;
 play_sound(ctx,SE_CURSOR_MOVE);
 /* Flag 0x10: candidate mode, d-pad cycles chat candidates instead of moving the cursor. */
 if(g_u32(ctx,self+KB_FLAGS)&0x10){
  if((s8)dx>0)guest_call(ctx,PSO3_Chat_BuildFilteredAndCheck,g_u32(ctx,self+KB_CHAT));else if((s8)dx<0)guest_call(ctx,PSO3_Chat_BuildAndCheckMessageB_Thunk,g_u32(ctx,self+KB_CHAT));
  if((s8)dy>0)guest_call(ctx,PSO3_TWindowChat_BuildFilteredAndNext,g_u32(ctx,self+KB_CHAT));else if((s8)dy<0)guest_call(ctx,PSO3_TWindowChat_CycleCandidate_Thunk,g_u32(ctx,self+KB_CHAT));
  return;
 }
 if((s8)dx>0){u32 x=g_u8(ctx,self+KB_COL);u32 key=g_u8(ctx,KB_KEY_TABLE+(u32)g_s8(ctx,self+KB_COL)+(u32)g_s8(ctx,self+KB_ROW)*16);
  g_w8(ctx,self+KB_COL,x+g_u8(ctx,KB_STEP_RIGHT_TABLE+key)+1);}
 if((s8)dx<0){u32 x=g_u8(ctx,self+KB_COL);u32 key=g_u8(ctx,KB_KEY_TABLE+(u32)g_s8(ctx,self+KB_COL)+(u32)g_s8(ctx,self+KB_ROW)*16);
  g_w8(ctx,self+KB_COL,x+g_u8(ctx,KB_STEP_LEFT_TABLE+key)-1);}
 /* Vertical move, then wrap columns at 16 and rows at 7. */
 g_w8(ctx,self+KB_ROW,g_u8(ctx,self+KB_ROW)+(u32)dy);
 if(g_s8(ctx,self+KB_COL)<0)g_w8(ctx,self+KB_COL,g_u8(ctx,self+KB_COL)+16);
 if(g_s8(ctx,self+KB_COL)>=16)g_w8(ctx,self+KB_COL,g_u8(ctx,self+KB_COL)-16);
 if(g_s8(ctx,self+KB_ROW)<0)g_w8(ctx,self+KB_ROW,g_u8(ctx,self+KB_ROW)+7);
 if(g_s8(ctx,self+KB_ROW)>=7)g_w8(ctx,self+KB_ROW,g_u8(ctx,self+KB_ROW)-7);
}
/** 80283828 PSO3_TCDeckEdit_SubMenu_SelectCard_State2_HoldAddRemove (203 instructions). Repeat held card additions and removals, retaining error latches, counts and summary refresh order. */
void port_TCDeckEdit_SubMenu_SelectCard_State2_HoldAddRemove(CPUState* ctx){
 /* The current card entry pointer is returned through the stack slot STK_ENTRY. */
 u32 self=ctx->gpr[3],sp=port_frame_enter(ctx,0x20);g_w32(ctx,sp+STK_ENTRY,0);
 if(!guest_call(ctx,PSO3_TCDeckEdit_GetCurrentEntry,self,sp+STK_ENTRY))goto done;
 u32 slot=guest_call(ctx,PSO3_TCDeckEdit_GetC20UnlessPlayerBusy,self);s32 held=0;
 if(!guest_call(ctx,PSO3_ShortCut_IsActive_Thunk))held=g_s16(ctx,G_BATTLE_SEAT_TABLE+slot*0x50+0x3A);
 if(!g_s8(ctx,G_DECKEDIT_ADDREMOVE_INIT)){g_w32(ctx,G_DECKEDIT_ADDREMOVE_ERROR_LATCH,0);g_w8(ctx,G_DECKEDIT_ADDREMOVE_INIT,1);}
 if(!held){guest_call(ctx,PSO3_Object_ClearFlag48,g_u32(ctx,sp+STK_ENTRY));guest_call(ctx,PSO3_TCDeckEdit_PushMode,self,1);g_w32(ctx,G_DECKEDIT_ADDREMOVE_ERROR_LATCH,0);goto done;}
 if(guest_call(ctx,PSO3_Object_Get49Bit3,g_u32(ctx,sp+STK_ENTRY))){
  if(!(g_u32(ctx,self+DECKEDIT_HOLD_FLAGS)&0x4000)){g_w32(ctx,self+DECKEDIT_HOLD_FLAGS,g_u32(ctx,self+DECKEDIT_HOLD_FLAGS)|0x4000);play_sound(ctx,SE_ERROR);}
  g_w32(ctx,G_DECKEDIT_ADDREMOVE_ERROR_LATCH,1);goto done;
 }
 if(guest_call(ctx,PSO3_Object_Get49Bit0,g_u32(ctx,sp+STK_ENTRY))){
  if(!(g_u32(ctx,self+DECKEDIT_HOLD_FLAGS)&0x100)){g_w32(ctx,self+DECKEDIT_HOLD_FLAGS,g_u32(ctx,self+DECKEDIT_HOLD_FLAGS)|0x100);play_sound(ctx,SE_ERROR);}
  g_w32(ctx,G_DECKEDIT_ADDREMOVE_ERROR_LATCH,1);goto done;
 }
 g_w32(ctx,self+DECKEDIT_REPEAT_TIMER,g_u32(ctx,self+DECKEDIT_REPEAT_TIMER)-1);if(g_s32(ctx,self+DECKEDIT_REPEAT_TIMER)>=0)goto done;
 g_w32(ctx,self+DECKEDIT_HOLD_FLAGS,g_u32(ctx,self+DECKEDIT_HOLD_FLAGS)&0xFFFFBE7Fu);
 u32 before=guest_call(ctx,PSO3_Object_GetAc,g_u32(ctx,self+DECKEDIT_DECK));
 if(held<0){
  if((s32)guest_call(ctx,PSO3_Object_GetAc,g_u32(ctx,self+DECKEDIT_DECK))>=50)goto done;
  if(guest_call(ctx,PSO3_TCCAeObjCard_CanIncrement,g_u32(ctx,sp+STK_ENTRY))){
   guest_call(ctx,PSO3_TCCAeObjCard_Increment,g_u32(ctx,sp+STK_ENTRY));guest_call(ctx,PSO3_TCDeckEdit_GetCurrentEntry_Thunk,self,1);
   u32 id=guest_call(ctx,PSO3_Object_GetSignedHalf1cB,g_u32(ctx,sp+STK_ENTRY));guest_call(ctx,PSO3_TCCAeObjDeck_AddCard,g_u32(ctx,self+DECKEDIT_DECK),(u32)(s32)(s16)id,1);
   if(g_u32(ctx,self+DECKEDIT_INFO_PANEL))guest_call(ctx,PSO3_DeckInfoPanel_Refresh,g_u32(ctx,self+DECKEDIT_INFO_PANEL),g_u32(ctx,self+DECKEDIT_DECK),2);
   g_w32(ctx,self+DECKEDIT_REPEAT_TIMER,10);play_sound(ctx,SE_CARD_CHANGE);g_w32(ctx,G_DECKEDIT_ADDREMOVE_ERROR_LATCH,0);
  }else{
   if(guest_call(ctx,PSO3_Object_Get49Bit1,g_u32(ctx,sp+STK_ENTRY)))g_w32(ctx,self+DECKEDIT_HOLD_FLAGS,g_u32(ctx,self+DECKEDIT_HOLD_FLAGS)|0x80);
   if(!g_u32(ctx,G_DECKEDIT_ADDREMOVE_ERROR_LATCH)){play_sound(ctx,SE_ERROR);g_w32(ctx,G_DECKEDIT_ADDREMOVE_ERROR_LATCH,1);}
  }
 }else if(guest_call(ctx,PSO3_TCCAeObjCard_Decrement,g_u32(ctx,sp+STK_ENTRY))){
  guest_call(ctx,PSO3_TCDeckEdit_GetCurrentEntry_Thunk,self,0xFFFFFFFFu);u32 id=guest_call(ctx,PSO3_Object_GetSignedHalf1cB,g_u32(ctx,sp+STK_ENTRY));
  guest_call(ctx,PSO3_TCCAeObjDeck_RefreshSummaryFromCount,g_u32(ctx,self+DECKEDIT_DECK),(u32)(s32)(s16)id,1);
  if(g_u32(ctx,self+DECKEDIT_INFO_PANEL))guest_call(ctx,PSO3_DeckInfoPanel_Refresh,g_u32(ctx,self+DECKEDIT_INFO_PANEL),g_u32(ctx,self+DECKEDIT_DECK),2);
  g_w32(ctx,self+DECKEDIT_REPEAT_TIMER,10);play_sound(ctx,SE_CARD_CHANGE);
 }else if(!g_u32(ctx,G_DECKEDIT_ADDREMOVE_ERROR_LATCH)){play_sound(ctx,SE_ERROR);g_w32(ctx,G_DECKEDIT_ADDREMOVE_ERROR_LATCH,1);}
 u32 after=guest_call(ctx,PSO3_Object_GetAc,g_u32(ctx,self+DECKEDIT_DECK));if(before!=after&&after==31)play_sound(ctx,SE_DECK_FULL);
done:port_frame_leave(ctx,0x20);
}
/* Field offsets, stack slots and float constants of the functions below. */
enum {
 /* TCDeckEdit sub-menu SelectChara layout */
 SELCHARA_CARD_ID = 0x20, SELCHARA_HEAD_LAYER_A = 0xA0, SELCHARA_HEAD_LAYER_B = 0xA4, SELCHARA_SPARKLE_LAYER = 0xA8,
 SELCHARA_HEAD_LAYER_C = 0xAC, SELCHARA_LAYER_SET = 0x9C, SELCHARA_NAME_LAYER = 0xB0, SELCHARA_TEXT_LAYER = 0xB4,
 SELCHARA_TYPE_LAYER = 0xB8, SELCHARA_ATTR_LAYER = 0xBC, SELCHARA_FRAME_LAYER = 0xC0, SELCHARA_CONTROL = 0xC4,
 SELCHARA_FLAGS = 0x138, SELCHARA_SCROLL_X = 0x90, SELCHARA_OFFSET_X = 0x98, SELCHARA_TEXT_BOXES = 0xE0,
 /* TLockOnCursor / lock-on action records / field object volumes */
 LOCKON_ENTRIES = 0x5C, LOCKON_ENTRY_SIZE = 0x124, LOCKON_TARGET_INFO = 0x4EC, LOCKON_TARGET_REF = 0x508,
 FIELDOBJ_VOLUMES = 0xA4, VOLUME_SIZE = 0x2C,
 STK_PARTICLE_VEC = 8, STK_ELEM_RECT = 0x18, STK_RECT_LEFT = 0x1C, STK_RECT_RIGHT = 0x28,
 /* TWindowKeyBoardSoft drawing */
 KBDRAW_ORIGIN_X = 0, KBDRAW_ORIGIN_Y = 4, KBDRAW_SCALE_DIV = 0x38, KBDRAW_COLOR = 0x34, KBDRAW_ALPHA = 0x6C,
 KBDRAW_PAGE_LABELS_PAGE = 0x68,
 STK_KEY_WIDTH = 0x14, STK_KEY_COLOR = 0x10, STK_CVT_SLOT = 0x18, STK_CVT_SLOT2 = 0x20, STK_PAGE_LAST = 8, STK_PAGE_FIRST = 0xC,
 /* TIconRow drawing */
 ICONROW_FLAGS = 2, ICONROW_X = 0xC, ICONROW_Y = 0x10, ICONROW_HEIGHT = 0x18, ICONROW_ICON_A = 0x20, ICONROW_ICON_B = 0x21,
 ICONROW_LEFT_TEXT = 0x24, ICONROW_RIGHT_TEXT = 0x28, ICONROW_COLOR_C = 0x2C, ICONROW_COLOR_D = 0x30, ICONROW_TEXT_COLOR = 0x34,
 ICONROW_RIGHT_COLOR = 0x38,
 ROWDRAW_X = 0x10, ROWDRAW_Y = 0x14, ROWDRAW_WIDTH = 0x18, ROWDRAW_CLIP_TOP = 0x40, ROWDRAW_ALPHA_SEL = 0x44, ROWDRAW_CLIP_BOTTOM = 0x48, ROWDRAW_SCALE_DIV = 0x38,
 STK_ICON_POS = 8, STK_CVT_SLOT3 = 0x10
};
/* Float constants (offsets below r2): -1.0 and 1.0 / 3.0 / 5.0 / 19.0 / 26.0 / 34.0 are soft keyboard layout units. */
#define C43_NEG_ONE 0x5CF0 /* f32 -1.0: key top offset / scale numerator */
#define C43_KEY_STEP 0x5D0C /* f32 19.0: key cell pitch */
#define C43_KEY_LEFT 0x5D10 /* f32 1.0: keyboard left margin */
#define C43_KEY_TOP 0x5CF4 /* f32 26.0: keyboard top margin */
#define C43_CAP_LEFT_X 0x5CBC /* f32 34.0: left end cap x */
#define C43_CAP_Y 0x5CD0 /* f32 3.0: end cap y offset */
#define C43_CAP_RIGHT_X 0x5CB8 /* f32 5.0: right end cap x */
#define C43_ICON_SCALE_NUM 0x5E68 /* f32 -1.0 */
#define C43_ICON_SCALE_BIAS 0x5E64 /* f32 0.1495 */
#define C43_ICON_STEP 0x5E70 /* f32 18.0: icon pitch */
#define C43_NO_CLIP 0x5E60 /* f32 100000.0: unbounded clip */
#define C43_HALF 0x5E5C /* f32 0.5 */
#define C43_TEXT_Y 0x5E7C /* f32 0.0 */
#define C43_NEG_18 0x5E78 /* f32 -18.0 */
#define C43_PARTICLE_X 0x3BD4 /* f32 0.0 */
/* TAeLayer fields (named in readability round 3). */
enum {
    AE_ELEM = 0x1C,   /* layout element embedded in an Ae layer */
};

/* CardRecord fields (named in readability round 3). */
enum {
    CARDREC_CATEGORY = 0x96,   /* s16 ability category */
    CARDREC_KIND = 0x44,   /* s8 card kind */
};

/** 80287B2C PSO3_TCDeckEdit_SubMenu_SelectChara_BuildLayoutBig (207 instructions). Create and bind the character-selection layers, card icons, boxed text and scroll geometry. */
void port_TCDeckEdit_SubMenu_SelectChara_BuildLayoutBig(CPUState* ctx){
 u32 self=ctx->gpr[3],sp=port_frame_enter(ctx,0x60);
 const u32 head_off[]={SELCHARA_HEAD_LAYER_A,SELCHARA_HEAD_LAYER_B,SELCHARA_HEAD_LAYER_C},head_id[]={0x3A,0x3D,0x3F};
 /* Three header layers (ids 0x3A, 0x3D, 0x3F) created from the layer set. */
 for(u32 i=0;i<3;++i)g_w32(ctx,self+head_off[i],guest_call(ctx,PSO3_TAeLayer_Create,g_u32(ctx,self+SELCHARA_LAYER_SET),head_id[i],1));
 /* Name/text layers: a different sprite id is used when the font is single-byte OK. */
 int alternate=g_u32(ctx,G_GAME_FONT_SINGLE_BYTE_OK)!=0;
 g_w32(ctx,self+SELCHARA_NAME_LAYER,guest_call(ctx,PSO3_TAeLayer_Create,g_u32(ctx,self+SELCHARA_LAYER_SET),alternate?0x68:0x54,1));
 g_w32(ctx,self+SELCHARA_FRAME_LAYER,guest_call(ctx,PSO3_TAeLayer_Create,g_u32(ctx,self+SELCHARA_LAYER_SET),0x5D,1));
 g_w32(ctx,self+SELCHARA_TEXT_LAYER,guest_call(ctx,PSO3_TAeLayer_Create,g_u32(ctx,self+SELCHARA_LAYER_SET),alternate?0x7A:0x71,1));
 g_w32(ctx,self+SELCHARA_SPARKLE_LAYER,guest_call(ctx,PSO3_TAeLayer_Create,g_u32(ctx,self+SELCHARA_LAYER_SET),0x2E,16));
 /* Sparkle layer: bind it to head layer B as a sprite. */
 guest_call(ctx,PSO3_CardObjFlags_Set80,g_u32(ctx,self+SELCHARA_SPARKLE_LAYER)+AE_ELEM);
 u32 p=g_u32(ctx,self+SELCHARA_SPARKLE_LAYER);guest_call(ctx,PSO3_LayoutElem_SetAeSprite,g_u32(ctx,self+SELCHARA_HEAD_LAYER_B)+AE_ELEM,0x3D,p?p+AE_ELEM:0,0);
 if(!(g_u32(ctx,self+SELCHARA_FLAGS)&8)){
  write_f32(ctx,self+SELCHARA_OFFSET_X,C43(C43_PARTICLE_X));for(u32 i=0;i<16;i+=4)g_w32(ctx,sp+STK_PARTICLE_VEC+i,g_u32(ctx,G_SELCHARA_PARTICLE_VEC_INIT+i));
  guest_call(ctx,PSO3_AeObj_UpdateParticleCtrl34_8024F2A0,g_u32(ctx,self+SELCHARA_SPARKLE_LAYER)+AE_ELEM,sp+STK_PARTICLE_VEC);
 }
 /* Text layer elements 0x1E and 0x1C get kind-2 sprites 0xCB / 0xC9. */
 guest_call(ctx,PSO3_LayoutElem_SetKind2_8024EFA4,g_u32(ctx,self+SELCHARA_TEXT_LAYER)+AE_ELEM,0x1E,0xCB);
 guest_call(ctx,PSO3_LayoutElem_SetKind2_8024EFA4,g_u32(ctx,self+SELCHARA_TEXT_LAYER)+AE_ELEM,0x1C,0xC9);
 if(g_u32(ctx,self+SELCHARA_CONTROL)){
  guest_call(ctx,PSO3_TObjControl_ClearFlag8,g_u32(ctx,self+SELCHARA_CONTROL));p=guest_call(ctx,PSO3_Object_GetField24IfFlag,g_u32(ctx,self+SELCHARA_CONTROL));
  guest_call(ctx,PSO3_LayoutElem_SetAeSprite,g_u32(ctx,self+SELCHARA_TEXT_LAYER)+AE_ELEM,0x18,p?p+AE_ELEM:0,0);
 }
 /* With a card selected, look up its record and create type and attribute icons; otherwise clear element 0x1A. */
 if(g_s32(ctx,self+SELCHARA_CARD_ID)!=-1){
  u32 record=guest_call(ctx,PSO3_CardTable_GetRecordById_8023D5C8,sc_list_card(ctx,g_u32(ctx,self+SELCHARA_CARD_ID)));
  if(!record)goto done;
  u32 type=guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_MapTypeToIndex,self,(u32)g_s16(ctx,record+CARDREC_CATEGORY));
  u32 attr=guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_MapAttrToIndex,self,(u32)g_s8(ctx,record+CARDREC_KIND));
  g_w32(ctx,self+SELCHARA_TYPE_LAYER,guest_call(ctx,PSO3_TAeLayer_Create,g_u32(ctx,self+SELCHARA_LAYER_SET),g_u32(ctx,G_SELCHARA_TYPE_LAYER_IDS_SMALL+type*4),1));
  g_w32(ctx,self+SELCHARA_ATTR_LAYER,guest_call(ctx,PSO3_TAeLayer_Create,g_u32(ctx,self+SELCHARA_LAYER_SET),g_u32(ctx,G_SELCHARA_ATTR_LAYER_IDS+attr*4),1));
  if(g_u32(ctx,self+SELCHARA_ATTR_LAYER)){
   guest_call(ctx,PSO3_CardObjFlags_Set80,g_u32(ctx,self+SELCHARA_ATTR_LAYER)+AE_ELEM);p=g_u32(ctx,self+SELCHARA_ATTR_LAYER);
   guest_call(ctx,PSO3_LayoutElem_SetKind4,g_u32(ctx,self+SELCHARA_TEXT_LAYER)+AE_ELEM,0x1A,p?p+AE_ELEM:0,0);
  }
 }else guest_call(ctx,PSO3_LayoutElem_Clear_8024EEE4,g_u32(ctx,self+SELCHARA_TEXT_LAYER)+AE_ELEM,0x1A);
 /* Bind the four boxed text lines. */
 for(u32 i=0;i<4;++i){p=g_u32(ctx,self+SELCHARA_TEXT_LAYER);guest_call(ctx,PSO3_LayoutElem_SetTextBoxed_80224D64,p?p+AE_ELEM:0,g_u32(ctx,G_SELCHARA_BIG_LABEL_IDS+i*4),self+SELCHARA_TEXT_BOXES+i*0x10);}
 /* Measure the scroll height from the transformed rect (right - left, absolute) and start the scroll. */
 guest_call(ctx,PSO3_TAeLayer_DrawTransformed_8024ED4C,g_u32(ctx,self+SELCHARA_HEAD_LAYER_C)+AE_ELEM,g_u32(ctx,G_SELCHARA_LIST_ELEM_IDS),sp+STK_ELEM_RECT);
 set_fpr(ctx,1,(f32)(g_f32(ctx,sp+STK_RECT_RIGHT)-g_f32(ctx,sp+STK_RECT_LEFT)));guest_call(ctx,PSO3_fabs);
 write_f32(ctx,self+SELCHARA_SCROLL_X,ctx->fpr[1]);guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_SetScrollDir,self,7);
done:port_frame_leave(ctx,0x60);
}
/* TLockOnCursor fields (named in readability round 3). */
enum {
    LOCKON_ACTION_TARGETS = 0x40,   /* list of 8-byte target inputs (u16 id, s16 part, f32) of the action */
    LOCKON_CANDIDATE_ARRAY = 0x9C,   /* candidate entry: its target list (output entries) */
};

/* Volume fields (named in readability round 3). */
enum {
    VOLUME_FLAGS = 0x18,   /* u32 hit-volume flags (0x08000000 / 0x10000000 used by lock-on) */
};

/** 8009C7D8 PSO3_TMainCursor_CreateForAction (208 instructions). Build action target entries and create eligible main cursors, retaining target and record flag updates. */
void port_TMainCursor_CreateForAction(CPUState* ctx){
 u32 self=ctx->gpr[3],action=self+LOCKON_ENTRIES+ctx->gpr[4]*LOCKON_ENTRY_SIZE;
 /* Walk the action target list; each input is 8 bytes: u16 id, s16 part, f32 value. */
 u32 input=guest_call(ctx,PSO3_Object_GetAt8B,action+LOCKON_ACTION_TARGETS,0);s32 count=(s32)guest_call(ctx,PSO3_Object_Get0WordI,action+LOCKON_ACTION_TARGETS);
 u32 used=0;
 for(s32 i=0;i<count;++i,input+=8){
  /* Skip empty slots and targets that no longer exist. */
 u32 id=g_u16(ctx,input);if(id==0xFFFF)continue;
  u32 target=guest_call(ctx,PSO3_FieldObj_FindById_800B0D30,id);if(!target)continue;
  u32 part=g_u32(ctx,target+FIELDOBJ_VOLUMES)+(u32)g_s16(ctx,input+2)*VOLUME_SIZE;if(!part)continue;
  if((s32)used>=(s32)guest_call(ctx,PSO3_Object_Get4J,action))break;
  /* state 0 = skip, 1 = secondary target, 2 = primary target. */
 int state=0;
  if(g_u16(ctx,self+LOCKON_TARGET_REF)!=0xFFFF){
   if(g_u16(ctx,self+LOCKON_TARGET_REF)==g_u16(ctx,input)&&g_s16(ctx,self+LOCKON_TARGET_REF+2)==g_s16(ctx,input+2))
    state=(u16)guest_call(ctx,PSO3_Object_GetHalf4,self+0x4F8)==0xFFFF?2:1;
   else if((s32)guest_call(ctx,PSO3_Object_Get4J,action)>1)state=1;
  }else state=(u16)guest_call(ctx,PSO3_Object_GetHalf4,self+0x4F8)==0xFFFF?2:1;
  if(!state)continue;
  if((u8)guest_call(ctx,PSO3_TLockOnCursor_Action_GetKind,action)==1){
   if(state==1)continue;
   u32 value=guest_call(ctx,PSO3_Object_ProcessSub98,target);guest_call(ctx,PSO3_Record_SetByte1_Thunk2,action,(u8)value);
  }
  /* Fill the output entry for this target. */
 u32 entry=guest_call(ctx,PSO3_TItemObject_Entry_At,action+LOCKON_CANDIDATE_ARRAY,used);
  guest_call(ctx,PSO3_Object_SetHalf0H,entry,g_u16(ctx,input));set_fpr(ctx,1,g_f32(ctx,input+4));guest_call(ctx,PSO3_Object_SetFloat4B,entry);
  guest_call(ctx,PSO3_Object_SetHalf2E,entry,(u32)g_s16(ctx,input+2));guest_call(ctx,PSO3_Flags_AndNotViaThunk10,entry);
  /* Decide whether the entry is marked. */
 int mark=0;
  if(guest_call(ctx,PSO3_Bits32_Test_Thunk4,self)){
   u32 player=guest_call(ctx,PSO3_TLockOnCursor_GetTargetPlayer,self);
   if(guest_call(ctx,PSO3_Bits32_Test_Thunk,target,(u32)g_s16(ctx,input+2),player)||(g_u32(ctx,part+VOLUME_FLAGS)&0x08000000))mark=1;
  }else mark=1;
  if(mark)guest_call(ctx,PSO3_Bits32_SetViaThunk5,entry);
  if(state==1)guest_call(ctx,PSO3_Flags_AndNotViaThunk9,entry);
 /* Primary target: record it and create a main cursor if none exists yet. */
  else{
   guest_call(ctx,PSO3_Bits32_SetViaThunk4,entry);u32 player=guest_call(ctx,PSO3_TLockOnCursor_GetTargetPlayer,self);
   if(!guest_call(ctx,PSO3_Bits32_Test_Thunk,target,(u32)g_s16(ctx,input+2),player)){
    u32 start=guest_call(ctx,PSO3_Object_GetAtCE,self+LOCKON_TARGET_INFO);guest_call(ctx,PSO3_TLOC_Start_SetCardId,start,g_u16(ctx,input));
    u32 kind=guest_call(ctx,PSO3_TLockOnCursor_Action_GetKind,action);guest_call(ctx,PSO3_Record_SetByte0_Thunk,start,kind);
    u32 action_id=guest_call(ctx,PSO3_TLockOnCursor_Action_GetId,action);guest_call(ctx,PSO3_Record_SetByte1_Thunk,start,action_id);
    guest_call(ctx,PSO3_Object_SetHalf6,start,(u32)g_s16(ctx,input+2));
    if(!guest_call(ctx,PSO3_GetByte0_8009a5ccViaThunk3,self+LOCKON_TARGET_INFO)&&!guest_call(ctx,PSO3_TLockOnCursor_TestFlag2,entry)){
     u32 cursor=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x68);
     if(cursor){
      player=guest_call(ctx,PSO3_TLockOnCursor_GetTargetPlayer,self);action_id=guest_call(ctx,PSO3_TLockOnCursor_Action_GetId,action)&0xFF;
      kind=guest_call(ctx,PSO3_TLockOnCursor_Action_GetKind,action)&0xFF;set_fpr(ctx,1,g_f32(ctx,part+0xC));
      cursor=guest_call(ctx,PSO3_TMainCursor_Ctor,cursor,g_u32(ctx,G_OBJ_LAYER_CURSOR_END),g_u16(ctx,input),(u32)g_s16(ctx,input+2),kind,action_id,player);
     }
     if(cursor)guest_call(ctx,PSO3_TMainCursor_Init,cursor);
    }
   }
  }
  g_w32(ctx,part+VOLUME_FLAGS,g_u32(ctx,part+VOLUME_FLAGS)|0x10000000);
  u32 player=guest_call(ctx,PSO3_TLockOnCursor_GetTargetPlayer,self);guest_call(ctx,PSO3_Bits32_SetViaThunk,target,(u32)g_s16(ctx,input+2),player);++used;
 }
 /* Store the count and terminate the list with 0xFFFF. */
 guest_call(ctx,PSO3_Object_Set0H,action+LOCKON_CANDIDATE_ARRAY,used);
 u32 end=guest_call(ctx,PSO3_TItemObject_Entry_At,action+LOCKON_CANDIDATE_ARRAY,used);guest_call(ctx,PSO3_Object_SetHalf0H,end,0xFFFF);
}
/** 801692DC PSO3_TWindowKeyBoardSoft_DrawKeySprites (214 instructions). Draw variable-width soft keyboard keys, selected page labels and their scaled end caps. */
void port_TWindowKeyBoardSoft_DrawKeySprites(CPUState* ctx){
 u32 self=ctx->gpr[3],draw=ctx->gpr[4],sp=port_frame_enter(ctx,0xB0),labels=g_u32(ctx,G_LANG_TEXT_ARCHIVE);
 /* Scale factor from the draw context. */
 f32 scale=(f32)(C43(C43_NEG_ONE)/g_f32(ctx,draw+KBDRAW_SCALE_DIV));
 u32 selected=guest_call(ctx,PSO3_TWindowKeyBoardSoft_GetCursorKeyIndex,self);guest_call(ctx,PSO3_Nj_Begin2D_8038D610,1);
 guest_call(ctx,PSO3_Nj_SetTexList_80388E20,g_u32(ctx,G_GAME_WINICON_TEXLIST));guest_call(ctx,PSO3_Nj_SetSpriteTexAndColor_8038D904,0,0xFFFFFFFFu);
 const f32 step=C43(C43_KEY_STEP),left=C43(C43_KEY_LEFT),top=C43(C43_KEY_TOP);
 /* Draw the 7 rows of keys; the highlighted key gets a white colour. */
 for(u32 y=0;y<7;++y){
  f32 fy=(f32)fma((double)step,cv43(ctx,sp+STK_CVT_SLOT,y^0x80000000u,G_INT_TO_F64_BIAS_A),(double)top);
  for(u32 x=0;(s32)x<16;){
   u32 key=guest_call(ctx,PSO3_Math_Index16,self,x,y);guest_call(ctx,PSO3_FileType_GetMagic,self,key,sp+STK_KEY_WIDTH,sp+STK_KEY_COLOR);
   guest_call(ctx,PSO3_Math_ScaleIntByConst,self,g_u32(ctx,sp+STK_KEY_WIDTH));double width=ctx->fpr[1];
   int active=key==selected;if(active)g_w32(ctx,sp+STK_KEY_COLOR,0xFFFFFFFFu);
   f32 fx=(f32)fma((double)step,cv43(ctx,sp+STK_CVT_SLOT,x^0x80000000u,G_INT_TO_F64_BIAS_A),(double)left);
   set_fpr(ctx,1,fx);set_fpr(ctx,2,fy);set_fpr(ctx,3,width);set_fpr(ctx,4,scale);
   guest_call(ctx,PSO3_Ui_DrawColoredScaledQuad,self,draw,g_u32(ctx,sp+STK_KEY_COLOR),active);x+=g_u32(ctx,sp+STK_KEY_WIDTH);
  }
 }
 /* Draw the page labels along the bottom; the current page is highlighted, pages outside the range are dimmed. */
 guest_call(ctx,PSO3_SoftKb_GetLayoutHeight,self);double label_x=ctx->fpr[1];guest_call(ctx,PSO3_TWindowKeyBoardSoft_GetPageRange,self,sp+STK_PAGE_FIRST,sp+STK_PAGE_LAST);
 for(s32 i=0;i<(s32)g_u8(ctx,labels);++i){
  int active=i==g_s8(ctx,self+KB_PAGE)?2:0;
  u32 color=active?0xFFFFFFFFu:(i<g_s32(ctx,sp+STK_PAGE_FIRST)||i>g_s32(ctx,sp+STK_PAGE_LAST))?0xFF4D4D4Du:0xFF27434Fu;
  g_w32(ctx,sp+STK_KEY_COLOR,color);
  f32 width=cv43(ctx,sp+STK_CVT_SLOT,(g_u8(ctx,labels+1)+1)^0x80000000u,G_INT_TO_F64_BIAS_A);
  set_fpr(ctx,1,label_x);set_fpr(ctx,2,C43(C43_NEG_ONE));set_fpr(ctx,3,width);set_fpr(ctx,4,scale);
  guest_call(ctx,PSO3_Ui_DrawColoredScaledQuad,self,draw,color,active);
  f32 advance=cv43(ctx,sp+STK_CVT_SLOT2,g_u8(ctx,labels+1),G_F64_U32_MAGIC_KEYBOARD);label_x=(f32)(label_x+advance);
 }
 /* Draw the left end cap, then the right end cap after the label widths. */
 guest_call(ctx,PSO3_Nj_SetColorARGB_8038D954,g_u32(ctx,draw+KBDRAW_COLOR));guest_call(ctx,PSO3_SoftKb_GetLayoutHeight,self);double height=ctx->fpr[1];
 f32 y0=(f32)(C43(C43_NEG_ONE)+g_f32(ctx,draw+KBDRAW_ORIGIN_Y));
 set_fpr(ctx,1,(f32)((f32)(g_f32(ctx,draw)+height)-C43(C43_CAP_LEFT_X)));
 set_fpr(ctx,2,(f32)(C43(C43_CAP_Y)+y0));set_fpr(ctx,3,scale);set_fpr(ctx,4,g_f32(ctx,self+KBDRAW_ALPHA));
 guest_call(ctx,PSO3_Window_DrawScaledSpriteQuadB,draw);
 f32 width=cv43(ctx,sp+STK_CVT_SLOT2,(g_u8(ctx,labels+1)*g_u8(ctx,labels))^0x80000000u,G_INT_TO_F64_BIAS_A);
 y0=(f32)(C43(C43_NEG_ONE)+g_f32(ctx,draw+KBDRAW_ORIGIN_Y));
 f32 end=(f32)(C43(C43_KEY_LEFT)+width);end=(f32)(height+end);end=(f32)(g_f32(ctx,draw)+end);
 set_fpr(ctx,1,(f32)(C43(C43_CAP_RIGHT_X)+end));set_fpr(ctx,2,(f32)(C43(C43_CAP_Y)+y0));set_fpr(ctx,3,scale);set_fpr(ctx,4,g_f32(ctx,self+KBDRAW_ALPHA));
 guest_call(ctx,PSO3_Window_DrawScaledSpriteQuadA,draw);guest_call(ctx,PSO3_Nj_End2D_8038D650);port_frame_leave(ctx,0xB0);
}
/** 80160770 PSO3_TIconRow_DrawIconRow (196 instructions). Draw clipped icon pairs, blended overlays and aligned row text with original single-precision geometry. */
void port_TIconRow_DrawIconRow(CPUState* ctx){
 u32 self=ctx->gpr[3],draw=ctx->gpr[4],sp=port_frame_enter(ctx,0x30);
 /* Skip rows that are masked off or clipped outside the window. */
 if(!guest_call(ctx,PSO3_Object_Mask2_4,self))goto done;
 f32 y=(f32)(g_f32(ctx,draw+ROWDRAW_Y)+g_f32(ctx,self+ICONROW_Y));
 if((f32)(g_f32(ctx,self+ICONROW_HEIGHT)+y)<g_f32(ctx,draw+ROWDRAW_CLIP_TOP)||y>g_f32(ctx,draw+ROWDRAW_CLIP_BOTTOM)||g_s32(ctx,draw+0x30)<0)goto done;
 write_f32(ctx,sp+STK_ICON_POS,(f32)(g_f32(ctx,draw+ROWDRAW_X)+g_f32(ctx,self+ICONROW_X)));write_f32(ctx,sp+STK_ICON_POS+4,y);
 f32 scale=(f32)(C43(C43_ICON_SCALE_NUM)/(f32)(C43(C43_ICON_SCALE_BIAS)+g_f32(ctx,draw+ROWDRAW_SCALE_DIV)));
 /* Flag 0x200: three icons drawn white; otherwise two icons with blending. */
 if(g_u16(ctx,self+ICONROW_FLAGS)&0x200){
  set_fpr(ctx,1,scale);guest_call(ctx,PSO3_WinIcon_DrawSprite,draw,sp+STK_ICON_POS,g_u8(ctx,self+ICONROW_ICON_A),0xFFFFFFFFu);
  write_f32(ctx,sp+STK_ICON_POS,(f32)(g_f32(ctx,sp+STK_ICON_POS)+C43(C43_ICON_STEP)));
  set_fpr(ctx,1,scale);guest_call(ctx,PSO3_WinIcon_DrawSprite,draw,sp+STK_ICON_POS,g_u8(ctx,self+ICONROW_ICON_B),0xFFFFFFFFu);
  write_f32(ctx,sp+STK_ICON_POS,(f32)(g_f32(ctx,sp+STK_ICON_POS)+C43(C43_ICON_STEP)));
  set_fpr(ctx,1,scale);guest_call(ctx,PSO3_WinIcon_DrawSprite,draw,sp+STK_ICON_POS,g_u32(ctx,self+ICONROW_COLOR_C)&0xFF,0xFFFFFFFFu);
  write_f32(ctx,sp+STK_ICON_POS,(f32)(g_f32(ctx,sp+STK_ICON_POS)+C43(C43_ICON_STEP)));
 }else{
  guest_call(ctx,PSO3_Nj_SetAlphaBlendDefault_8009F5B8);
  int shift=(g_u16(ctx,self+ICONROW_FLAGS)&0x100)!=0;
  if(shift)write_f32(ctx,sp+STK_ICON_POS,(f32)(g_f32(ctx,sp+STK_ICON_POS)+C43(C43_ICON_STEP)));
  set_fpr(ctx,1,scale);guest_call(ctx,PSO3_WinIcon_DrawSprite,draw,sp+STK_ICON_POS,g_u8(ctx,self+ICONROW_ICON_A),g_u32(ctx,self+ICONROW_COLOR_C));
  if(!shift)write_f32(ctx,sp+STK_ICON_POS,(f32)(g_f32(ctx,sp+STK_ICON_POS)+C43(C43_ICON_STEP)));
  guest_call(ctx,PSO3_Nj_SetBlendSrcAlpha_8009F584);set_fpr(ctx,1,scale);guest_call(ctx,PSO3_WinIcon_DrawSprite,draw,sp+STK_ICON_POS,g_u8(ctx,self+ICONROW_ICON_B),g_u32(ctx,self+ICONROW_COLOR_D));
  write_f32(ctx,sp+STK_ICON_POS,(f32)(g_f32(ctx,sp+STK_ICON_POS)+C43(C43_ICON_STEP)));
 }
 /* Text clipping set-up. */
 int clipped=(g_u16(ctx,self+ICONROW_FLAGS)&0x1000)!=0;
 set_fpr(ctx,1,scale);set_fpr(ctx,2,clipped?g_f32(ctx,draw+ROWDRAW_ALPHA_SEL):C43(C43_NO_CLIP));guest_call(ctx,PSO3_UI_SetPending4F98_801599CC,draw,1,!clipped);
 /* Flag 0x400: centre the left text. */
 if(g_u16(ctx,self+ICONROW_FLAGS)&0x400){
  write_f32(ctx,sp+STK_ICON_POS,(f32)fma((double)C43(C43_HALF),(double)g_f32(ctx,draw+ROWDRAW_WIDTH),(double)g_f32(ctx,draw+ROWDRAW_X)));
  u32 width=guest_call(ctx,PSO3_Font_MeasureWidth_800A239C,g_u32(ctx,self+ICONROW_LEFT_TEXT));
  f32 value=cv43(ctx,sp+STK_CVT_SLOT3,width,G_I2D_MAGIC_U_ICONROW);
  write_f32(ctx,sp+STK_ICON_POS,(f32)fma(-(double)C43(C43_HALF),(double)value,(double)g_f32(ctx,sp+STK_ICON_POS)));
 }
 /* Draw the left text (flag 0x800 uses the party name colour). */
 u32 color=(g_u16(ctx,self+ICONROW_FLAGS)&0x800)?guest_call(ctx,PSO3_TNECFontEORFunction_GetPartyNameColor_800A2308):g_u32(ctx,self+ICONROW_TEXT_COLOR);
 clipped=(g_u16(ctx,self+ICONROW_FLAGS)&0x1000)!=0;
 set_fpr(ctx,1,C43(C43_NO_CLIP));set_fpr(ctx,2,C43(C43_TEXT_Y));guest_call(ctx,PSO3_Font_DrawText_8015961C,sp+STK_ICON_POS,g_u32(ctx,self+ICONROW_LEFT_TEXT),color,!clipped);
 /* Draw the right text right-aligned. */
 u32 width=guest_call(ctx,PSO3_Font_MeasureWidth_800A239C,g_u32(ctx,self+ICONROW_RIGHT_TEXT));f32 value=cv43(ctx,sp+STK_CVT_SLOT3,width,G_I2D_MAGIC_U_ICONROW);
 write_f32(ctx,sp+STK_ICON_POS,(f32)((f32)(g_f32(ctx,draw+ROWDRAW_X)+g_f32(ctx,draw+ROWDRAW_WIDTH))-value));
 set_fpr(ctx,1,C43(C43_NO_CLIP));set_fpr(ctx,2,C43(C43_TEXT_Y));guest_call(ctx,PSO3_Font_DrawText_8015961C,sp+STK_ICON_POS,g_u32(ctx,self+ICONROW_RIGHT_TEXT),g_u32(ctx,self+ICONROW_RIGHT_COLOR),1);
done:port_frame_leave(ctx,0x30);
}
/* ---- Small utility functions (pass 3): field offsets and constants ---- */
enum {
 /* Global UI manager object (pointer at r13-0x4FC8) */
 UIMGR_FLAGS = 0x1C, UIMGR_ENTRY = 0x3C, UIMGR_OVERLAY = 0x40,
 /* TWindowEntry (WEntry) */
 WENTRY_OFFSET_X = 0xC,
 /* Object with a float counter (Object_TestCounter60) */
 COUNTER_VALUE = 0x60,
 /* TAeIconDeckInfo */
 AEDECKINFO_STATE = 0x12C,
 /* TCDeckEdit extra fields */
 DECKEDIT_CUR_ENTRY_KEY = 0x2560, DECKEDIT_CARD_BASE_SLOT = 0x27C,
 /* Slot table object (Table_LookupWrapped24) */
 SLOTTABLE_BASE = 0xCFC,
 /* Network packet */
 PKT_SLOT = 5, PKT_VALUE = 8,
 /* UI widget base class (vtable pointer at +8) */
 UIW_VTABLE = 8, UIW_FLOATS_FIRST = 0xC, UIW_FLOATS_LAST = 0x18,
 /* Object with two counters */
 COUNTERS_A = 0, COUNTERS_B = 4, COUNTERS_C = 0xC,
 /* Pair of list objects */
 PAIR_FIRST = 8, PAIR_SECOND = 0xC,
 /* Random-driven objects (rng state pointer at +0) */
 RNGOBJ_FLAGS = 8, RNGOBJ_OUT_70 = 0x70, RNGOBJ_OUT_90 = 0x90,
 /* State object */
 STATEOBJ_STATE = 0x24,
 /* BattleStats */
 BSTATS_OPP_RECORDS = 0x12E0, BSREC_SLOTS = 0x14,
 /* Rumble queue event */
 RUMBLE_TYPE = 0, RUMBLE_VALUE_C = 2, RUMBLE_VALUE_A = 0x10, RUMBLE_VALUE_B = 0x12,
 /* WEntryArray */
 WEA_ARRAY = 0x24, WEA_COUNT_78 = 0x78, WEA_COUNT_80 = 0x80, WEA_BUFFER = 0x84,
 /* Sub object with a float */
 OBJ_SUB = 0xC, SUB_FLOAT = 0x24,
 /* stack slot */
 STK_CVT_SLOT_8 = 8
};
#define SD_UI_MANAGER (-0x4FC8) /* r13 global: pointer to the UI manager object */
#define SD_UI_FLAGS (-0x4FC4) /* r13 global: u16 UI flags */
#define SD_STRUCT474_FLAGS (-0x49E8) /* r13 global: flags of the struct474 slot */
#define SD_STRUCT474_PTR (-0x49E4) /* r13 global: pointer to the struct474 slot */
#define SD_TIMED_TABLE (-0x4930) /* r13 global: timed-entry table pointer */
#define SD_SLOT_BYTES (-0x4400) /* r13 global: 4 byte per-slot table */
#define UI_FLAG_2 2u
#define UIMGR_FLAG_20 0x20u
#define STRUCT474_IN_USE 2
#define CVT_BIAS_DOUBLE G_F64_I2D_BIAS /* int->float bias double 2^52+2^31 (high word 0x43300000) */
#define U32_SIGN_BIT 0x80000000u
#define C43_COUNTER_LIMIT 0x6278 /* f32 7.5: counter threshold */
#define C43_ZERO_5E98 0x5E98 /* f32 0.0: initial widget float */
#define C43_ZERO_4AE8 0x4AE8 /* f32 0.0: default sub float */
#define WENTRY_ICON_STR_A 20
#define WENTRY_ICON_STR_B 21
#define LINE_FLAGS_ADD 0xE
#define RECENT_ID_TABLE G_TABLE_BASE /* 16 x s16 recent id list, newest first */
#define RECENT_ID_LAST 30 /* byte offset of the last entry */
#define VT_UIWIDGET_BASE G_VT_UIWIDGET_BASE /* vtable of the UI widget base */
#define VT_UIWIDGET_BASE2 G_VT_UIWIDGET_BASE2 /* vtable of the second UI widget base */
#define VT_NUMBER_WIDGET G_VT_NUMBER_WIDGET /* vtable of TNumberWidget */
#define ID_GROUP_TABLE G_ID_GROUP_TABLE /* category rows of 2 words */
#define STATE_TARGET_TABLE G_STATE_TARGET_TABLE /* state -> target handler address (11 entries) */
#define STATE_MAX 10
#define STATE_HANDLER_4850 0x802A4850
#define STATE_HANDLER_485C 0x802A485C
#define STATE_HANDLER_4868 0x802A4868
#define TIMED_SLOT_COUNT 4
#define DECKEDIT_PAGE_SLOT_OFFSET 6
#define DECKEDIT_MAX_SLOT 25
#define PKT_SLOT_COUNT 4
#define SPLIT_MAX_LEN 16
#define BSTATS_OPP_COUNT 25
#define BSTATS_RECORD_SIZE 0x84
#define BSREC_SLOT_COUNT 50
#define BSREC_INIT_RESULT 100
#define SLOTTABLE_VISIBLE 24
#define SLOTTABLE_MAX_ID 0x2F1
#define CAMERA_MODE_5 5
#define CAMERA_MODE_9 9
#define RUMBLE_EVENT_KIND 13
#define SLOT_MASK16 0xFFFFu
/** 8015FF88 PSO3_WEntry_SetOwnedStrViaThunk2 (16 instructions). Select the appropriate owned icon string and reset its horizontal offset. */
void port_WEntry_SetOwnedStrViaThunk2(CPUState* ctx){u32 self=ctx->gpr[3];guest_call(ctx,PSO3_WEntry_SetOwnedStr_Thunk2,self,ctx->gpr[4]?WENTRY_ICON_STR_A:WENTRY_ICON_STR_B);write_f32(ctx,self+WENTRY_OFFSET_X,C43(C43_NEG_18));}
/** 802B606C PSO3_SysFree_Thunk19 (16 instructions). Free and clear an owned pointer when non-null. */
void port_SysFree_Thunk19(CPUState* ctx){u32 self=ctx->gpr[3],p=g_u32(ctx,self);ctx->gpr[3]=p;if(p){guest_call(ctx,PSO3_SysFree_8002C634,p);g_w32(ctx,self,0);}}
/** 80132B04 PSO3_strnlen (17 instructions). Return the bounded string length, retaining the original byte-read order and null-pointer case. */
void port_strnlen(CPUState* ctx){u32 p=ctx->gpr[3],limit=ctx->gpr[4],n=0;if(p)while(g_u8(ctx,p)){if(n>=limit){n=limit;break;}++p;++n;}ctx->gpr[3]=n;}
/** 801AC5FC PSO3_TPlyFollowParticleCtrl_Update (17 instructions). Delete the follow-particle object when its associated player no longer exists. */
void port_TPlyFollowParticleCtrl_Update(CPUState* ctx){u32 self=ctx->gpr[3],slot=guest_call(ctx,PSO3_TPlyPtclObjectRightHand_GetU16_AC,self);if(!guest_call(ctx,PSO3_TObjPlayer_GetBySlot_800D7910,slot&SLOT_MASK16))guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,self);}
/** 8014CA44 PSO3_Rng_NextLCG_Thunk4 (17 instructions). Update the window random parity only when its animation flag requests it. */
void port_Rng_NextLCG_Thunk4(CPUState* ctx){u32 self=ctx->gpr[3];if(g_u32(ctx,self+RNGOBJ_FLAGS)&0x100)g_w16(ctx,self+RNGOBJ_OUT_90,guest_call(ctx,PSO3_Rng_NextLCG,g_u32(ctx,self))&1);}
/** 8030F4F8 PSO3_TAeIconDeckInfo_Update (17 instructions). Create initial deck-info layers or update their visibility according to the current state. */
void port_TAeIconDeckInfo_Update(CPUState* ctx){u32 self=ctx->gpr[3];switch(g_s32(ctx,self+AEDECKINFO_STATE)){case 0:guest_call(ctx,PSO3_TAeIconDeckInfo_TryCreateLayers,self);break;case 1:guest_call(ctx,PSO3_TAeIconDeckInfo_UpdateLayerVisibility,self);break;}}
/** 8014EB1C PSO3_Object_TestCounter60 (17 instructions). Compare the signed animation counter against its single-precision completion threshold. */
void port_Object_TestCounter60(CPUState* ctx){u32 self=ctx->gpr[3],sp=port_frame_enter(ctx,0x10);f32 count=cv43(ctx,sp+STK_CVT_SLOT_8,g_u32(ctx,self+COUNTER_VALUE)^U32_SIGN_BIT,CVT_BIAS_DOUBLE);set_fpr(ctx,1,count);ctx->gpr[3]=count>=C43(C43_COUNTER_LIMIT);port_frame_leave(ctx,0x10);}
/** 8027A1B0 PSO3_TCDeckEdit_GetCardObj_Thunk2 (17 instructions). Resolve a wrapped deck-card index and return its object, or null for a negative index. */
void port_TCDeckEdit_GetCardObj_Thunk2(CPUState* ctx){u32 self=ctx->gpr[3];s32 i=(s32)guest_call(ctx,PSO3_Table_LookupWrapped18,self,ctx->gpr[4]);if(i<0)ctx->gpr[3]=0;else guest_call(ctx,PSO3_TCDeckEdit_GetCardObj,self,(u32)i);}
/** 801546C4 PSO3_TObjPlayer_GetBySlot_Thunk6 (17 instructions). Clear the shortcut warp flag and notify the available non-battle player context. */
void port_TObjPlayer_GetBySlot_Thunk6(CPUState* ctx){u32 p=g_u32(ctx,SMALL_DATA(SD_UI_MANAGER));if(p){g_w16(ctx,p+UIMGR_FLAGS,g_u16(ctx,p+UIMGR_FLAGS)&~UIMGR_FLAG_20);if(guest_call(ctx,PSO3_PlayerBattleCtx_GetIfNotInBattle))guest_call(ctx,PSO3_TObjPlayer_GetBySlot_Thunk2);}}
/** 80154708 PSO3_TObjPlayer_ClearWarpForPlayer (17 instructions). Set the shortcut warp flag and clear warp state through the available player context. */
void port_TObjPlayer_ClearWarpForPlayer(CPUState* ctx){u32 p=g_u32(ctx,SMALL_DATA(SD_UI_MANAGER));if(p){g_w16(ctx,p+UIMGR_FLAGS,g_u16(ctx,p+UIMGR_FLAGS)|UIMGR_FLAG_20);if(guest_call(ctx,PSO3_PlayerBattleCtx_GetIfNotInBattle))guest_call(ctx,PSO3_TObjPlayer_ClearWarpFlags);}}
/** 801CAF48 PSO3_Flag_TrySetBit1 (17 instructions). Claim the pending board-record flag and copy the record into the registered destination once. */
void port_Flag_TrySetBit1(CPUState* ctx){u32 src=ctx->gpr[3],flags=g_u32(ctx,SMALL_DATA(SD_STRUCT474_FLAGS));if(!(flags&STRUCT474_IN_USE)){u32 dst=g_u32(ctx,SMALL_DATA(SD_STRUCT474_PTR));ctx->gpr[3]=dst;if(dst){g_w32(ctx,SMALL_DATA(SD_STRUCT474_FLAGS),flags|STRUCT474_IN_USE);guest_call(ctx,PSO3_Struct474_Copy,dst,src);}}}
/** 80155FEC PSO3_ShortCut_GetEntry_Thunk (17 instructions). Resolve a shortcut entry and append the supplied line with required display flags. */
void port_ShortCut_GetEntry_Thunk(CPUState* ctx){u32 text=ctx->gpr[4],flags=ctx->gpr[5],entry=guest_call(ctx,PSO3_ShortCut_GetEntry,ctx->gpr[3]);if(entry)guest_call(ctx,PSO3_TWindow_AddLine_Thunk3,entry,text,flags|LINE_FLAGS_ADD);}
/** 801CAD0C PSO3_Table_ShiftAndInsert (17 instructions). Prepend a changed word-select category to the sixteen-entry recent-category list. */
void port_Table_ShiftAndInsert(CPUState* ctx){u32 id=ctx->gpr[3],table=RECENT_ID_TABLE;if((s16)id==g_s16(ctx,table))return;for(u32 i=RECENT_ID_LAST;i;i-=2)g_w16(ctx,table+i,g_u16(ctx,table+i-2));g_w16(ctx,table,id);}
/** 80154A64 PSO3_ShortCut_IsActive (18 instructions). Query the active shortcut child if both the manager and child exist. */
void port_ShortCut_IsActive(CPUState* ctx){u32 p=g_u32(ctx,SMALL_DATA(SD_UI_MANAGER));if(p)p=g_u32(ctx,p+UIMGR_ENTRY);ctx->gpr[3]=p;if(p)guest_call(ctx,PSO3_WEntry_IsActive,p);}
/** 8015DEAC PSO3_TUIWidgetBase_Dtor (18 instructions). Restore the base-widget vtable and conditionally free the object using its signed destructor flag. */
void port_TUIWidgetBase_Dtor(CPUState* ctx){u32 self=ctx->gpr[3];s16 flag=(s16)ctx->gpr[4];if(self){g_w32(ctx,self+UIW_VTABLE,VT_UIWIDGET_BASE);if(flag>0)guest_call(ctx,PSO3_SysFree_8002C634,self);}ctx->gpr[3]=self;}
/** 80281144 PSO3_TCDeckEdit_GetCurrentEntry (18 instructions). Resolve the selected live-card entry, optionally store its pointer and return its presence. */
void port_TCDeckEdit_GetCurrentEntry(CPUState* ctx){u32 self=ctx->gpr[3],out=ctx->gpr[4],p=guest_call(ctx,PSO3_TCDeckEdit_Is255C_Thunk,self,g_u32(ctx,self+DECKEDIT_CUR_ENTRY_KEY));if(out)g_w32(ctx,out,p);ctx->gpr[3]=p!=0;}
/** 801319A4 PSO3_TCameraCtrl_GetCurrentMode_Thunk2 (18 instructions). Return whether the camera is in mode five or nine, preserving the second query when needed. */
void port_TCameraCtrl_GetCurrentMode_Thunk2(CPUState* ctx){if((u16)guest_call(ctx,PSO3_TCameraCtrl_GetCurrentMode)==CAMERA_MODE_5)ctx->gpr[3]=1;else ctx->gpr[3]=(u16)guest_call(ctx,PSO3_TCameraCtrl_GetCurrentMode)==CAMERA_MODE_9;}
/** 801549E8 PSO3_Object_GetSub3c (18 instructions). Query the shortcut child flag only when the manager and child exist. */
void port_Object_GetSub3c(CPUState* ctx){u32 p=g_u32(ctx,SMALL_DATA(SD_UI_MANAGER));if(p)p=g_u32(ctx,p+UIMGR_ENTRY);ctx->gpr[3]=p;if(p)guest_call(ctx,PSO3_Object_CheckBit1Of1eClear,p);}
/** 801CAE40 PSO3_IdGroupTable_LookupCategory_Thunk (18 instructions). Resolve a category and fetch its indexed word from the two-column group table. */
void port_IdGroupTable_LookupCategory_Thunk(CPUState* ctx){u32 column=ctx->gpr[3],category=guest_call(ctx,PSO3_IdGroupTable_LookupCategory,ctx->gpr[4]);ctx->gpr[3]=g_u32(ctx,ID_GROUP_TABLE+category*8+column*4);}
/** 802A482C PSO3_State_Advance24 (18 instructions). Apply the battle sequence's original dispatch-table transition for states zero through ten. */
void port_State_Advance24(CPUState* ctx){u32 self=ctx->gpr[3],state=g_u32(ctx,self+STATEOBJ_STATE);if(state<=STATE_MAX){u32 target=g_u32(ctx,STATE_TARGET_TABLE+state*4);if(target==STATE_HANDLER_4850)g_w32(ctx,self+STATEOBJ_STATE,0);else if(target==STATE_HANDLER_485C)g_w32(ctx,self+STATEOBJ_STATE,2);else if(target==STATE_HANDLER_4868)g_w32(ctx,self+STATEOBJ_STATE,10);}}
/** 801D9B30 PSO3_Table_InitEntryTimedIfValid (18 instructions). Initialize a timed player entry only for a valid slot and available global table. */
void port_Table_InitEntryTimedIfValid(CPUState* ctx){u32 slot=ctx->gpr[3],value=ctx->gpr[4],p=g_u32(ctx,SMALL_DATA(SD_TIMED_TABLE));if(p&&(slot&SLOT_MASK16)<TIMED_SLOT_COUNT)guest_call(ctx,PSO3_Table_InitEntryTimed,p,slot,value);}
/** 8018302C PSO3_SysFreeAndFree3 (19 instructions). Run the base destructor and conditionally release the UI object, returning self. */
void port_SysFreeAndFree3(CPUState* ctx){u32 self=ctx->gpr[3];s16 flag=(s16)ctx->gpr[4];if(self){guest_call(ctx,PSO3_SysFree_Thunk29,self,0);if(flag>0)guest_call(ctx,PSO3_SysFree_8002C634,self);}ctx->gpr[3]=self;}
/** 80279DCC PSO3_TCDeckEdit_GetCardObj_Thunk (19 instructions). Test whether the current deck slot plus six resolves to an existing card object. */
void port_TCDeckEdit_GetCardObj_Thunk(CPUState* ctx){u32 self=ctx->gpr[3],slot=g_u32(ctx,self+DECKEDIT_CARD_BASE_SLOT)+DECKEDIT_PAGE_SLOT_OFFSET;ctx->gpr[3]=(s32)slot<=DECKEDIT_MAX_SLOT&&guest_call(ctx,PSO3_TCDeckEdit_GetCardObj,self,slot)!=0;}
/** 8022B260 PSO3_ByteSwap16At2_Thunk28_Thunk (19 instructions). Convert the packet and update its valid player-slot byte. */
void port_ByteSwap16At2_Thunk28_Thunk(CPUState* ctx){u32 packet=ctx->gpr[3];guest_call(ctx,PSO3_ByteSwap16At2_Thunk28,packet);s32 slot=g_s8(ctx,packet+PKT_SLOT);if(slot>=0&&slot<PKT_SLOT_COUNT)g_w8(ctx,SMALL_DATA(SD_SLOT_BYTES)+(u32)slot,g_u8(ctx,packet+PKT_VALUE));}
/** 8014D5B0 PSO3_Str_SplitComma16 (19 instructions). Copy up to sixteen characters of a comma field and return the cursor after delimiters. */
void port_Str_SplitComma16(CPUState* ctx){u32 src=ctx->gpr[3],dst=ctx->gpr[4];for(u32 i=0;i<SPLIT_MAX_LEN;++i){u32 c=g_u8(ctx,src);if(!c)break;++src;if(c==',')break;g_w8(ctx,dst++,c);}if(g_u8(ctx,src)==',')++src;g_w8(ctx,dst,0);ctx->gpr[3]=src;}
/** 802A0A2C PSO3_Object_SetTwoCounters (19 instructions). Set a primary counter or update and normalize the secondary counter. */
void port_Object_SetTwoCounters(CPUState* ctx){u32 self=ctx->gpr[3],value=ctx->gpr[5];if(!ctx->gpr[4])g_w32(ctx,self,value);else if(g_u32(ctx,self+COUNTERS_B)==value)guest_call(ctx,PSO3_Object_NormalizeC,self);else{g_w32(ctx,self+COUNTERS_B,value);g_w32(ctx,self+COUNTERS_C,0);}}
/** 802A244C PSO3_BattleStats_InitOpponentRecords (19 instructions). Initialize all twenty-five opponent records in table order. */
void port_BattleStats_InitOpponentRecords(CPUState* ctx){u32 self=ctx->gpr[3];for(u32 i=0;i<BSTATS_OPP_COUNT;++i)guest_call(ctx,PSO3_BattleStats_InitOneRecord,self+BSTATS_OPP_RECORDS+i*BSTATS_RECORD_SIZE);}
/** 80149638 PSO3_Pair_CallBoth (20 instructions). Apply the supplied list flag to each non-null member in order. */
void port_Pair_CallBoth(CPUState* ctx){u32 self=ctx->gpr[3],flag=ctx->gpr[4],p=g_u32(ctx,self+PAIR_FIRST);if(p)guest_call(ctx,PSO3_List_SetType8Flag,p,flag);p=g_u32(ctx,self+PAIR_SECOND);ctx->gpr[3]=p;if(p)guest_call(ctx,PSO3_List_SetType8Flag,p,flag);}
/** 8015F7AC PSO3_Vt8045b260_Ctor (20 instructions). Initialize the widget base, install its vtable and clear its four layout floats. */
void port_Vt8045b260_Ctor(CPUState* ctx){u32 self=ctx->gpr[3];guest_call(ctx,PSO3_Vt8045b170_Ctor,self);g_w32(ctx,self+UIW_VTABLE,VT_UIWIDGET_BASE2);for(u32 i=UIW_FLOATS_FIRST;i<=UIW_FLOATS_LAST;i+=4)write_f32(ctx,self+i,C43(C43_ZERO_5E98));ctx->gpr[3]=self;}
/** 8014CA8C PSO3_Rng_NextLCG_Thunk2 (20 instructions). Generate the flagged window's random signed displacement with the original rotated bit slice. */
void port_Rng_NextLCG_Thunk2(CPUState* ctx){u32 self=ctx->gpr[3];if(g_u32(ctx,self+RNGOBJ_FLAGS)&0x40){u32 n=guest_call(ctx,PSO3_Rng_NextLCG,g_u32(ctx,self));u32 value=(((n<<16)|(n>>16))&0x3F00u)-0x2000;g_w32(ctx,self+RNGOBJ_OUT_70,value);ctx->gpr[3]=value;}}
/** 8014DF08 PSO3_Rumble_QueueEvent13 (20 instructions). Populate the next inactive rumble event with its three supplied parameters. */
void port_Rumble_QueueEvent13(CPUState* ctx){u32 a=ctx->gpr[3],b=ctx->gpr[4],c=ctx->gpr[5],p=guest_call(ctx,PSO3_List_FindInactive16);if(p){g_w8(ctx,p+RUMBLE_TYPE,RUMBLE_EVENT_KIND);g_w16(ctx,p+RUMBLE_VALUE_A,a);g_w16(ctx,p+RUMBLE_VALUE_B,b);g_w16(ctx,p+RUMBLE_VALUE_C,c);}}
/** 8015482C PSO3_UIObject_MarkForDelete_ThunkA (20 instructions). Clear the shortcut-global active bit and delete its owned auxiliary window. */
void port_UIObject_MarkForDelete_ThunkA(CPUState* ctx){g_w16(ctx,SMALL_DATA(SD_UI_FLAGS),g_u16(ctx,SMALL_DATA(SD_UI_FLAGS))&~2u);u32 p=g_u32(ctx,SMALL_DATA(SD_UI_MANAGER));if(p)p=g_u32(ctx,p+UIMGR_OVERLAY);ctx->gpr[3]=p;if(p){guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,p);g_w32(ctx,g_u32(ctx,SMALL_DATA(SD_UI_MANAGER))+UIMGR_OVERLAY,0);}}
/** 80281254 PSO3_Table_LookupWrapped24 (21 instructions). Validate a visible card-grid slot and resolve it through the wrapped card table. */
void port_Table_LookupWrapped24(CPUState* ctx){u32 self=ctx->gpr[3],slot=ctx->gpr[4];if(slot>=SLOTTABLE_VISIBLE){ctx->gpr[3]=0xFFFFFFFFu;return;}s32 id=(s32)guest_call(ctx,PSO3_Table_WrapIndex,self,g_u32(ctx,self+SLOTTABLE_BASE)+slot);ctx->gpr[3]=id>=0&&id<SLOTTABLE_MAX_ID?(u32)id:0xFFFFFFFFu;}
/** 801C1A54 PSO3_Pad_IsPressedWithStickOrPad (21 instructions). Combine stick-aware and pad button queries without short-circuiting either read. */
void port_Pad_IsPressedWithStickOrPad(CPUState* ctx){u32 mask=ctx->gpr[4],a=guest_call(ctx,PSO3_Pad_IsPressedWithStick,G_PAD_RECORD_COPY,mask),b=guest_call(ctx,PSO3_Pad_IsPressed,G_PAD_STATE,mask);ctx->gpr[3]=a|b;}
/** 802A17D8 PSO3_BattleStats_InitOneRecord (21 instructions). Clear one battle-stat record and mark its fifty card identifiers as unused. */
void port_BattleStats_InitOneRecord(CPUState* ctx){u32 self=ctx->gpr[3];guest_call(ctx,SDK_memset,self,0,BSTATS_RECORD_SIZE);for(u32 i=0;i<BSREC_SLOT_COUNT;++i)g_w16(ctx,self+BSREC_SLOTS+i*2,0xFFFF);ctx->gpr[3]=BSREC_INIT_RESULT;}
/** 80281194 PSO3_TCDeckEdit_GetCurrentEntry_Thunk3 (21 instructions). Test global availability first, then the current card entry if needed. */
void port_TCDeckEdit_GetCurrentEntry_Thunk3(CPUState* ctx){u32 self=ctx->gpr[3];ctx->gpr[3]=guest_call(ctx,PSO3_Global_Return0B)!=0||guest_call(ctx,PSO3_TCDeckEdit_GetCurrentEntry,self,0)!=0;}
/** 80285184 PSO3_TCDeckEdit_GetCurrentEntry_Thunk2 (21 instructions). Test whether neither the current entry nor global availability is present. */
void port_TCDeckEdit_GetCurrentEntry_Thunk2(CPUState* ctx){u32 self=ctx->gpr[3];ctx->gpr[3]=!guest_call(ctx,PSO3_TCDeckEdit_GetCurrentEntry,self,0)&&!guest_call(ctx,PSO3_Global_Return0B,self);}
/** 801C3450 PSO3_WEntryArray_FreeAndDelete (21 instructions). Delete owned entries, release their array and clear window ownership fields. */
void port_WEntryArray_FreeAndDelete(CPUState* ctx){u32 self=ctx->gpr[3],p=g_u32(ctx,self+WEA_BUFFER);if(p){guest_call(ctx,PSO3_OperatorDelete_800A546C,p);g_w32(ctx,self+WEA_BUFFER,0);}guest_call(ctx,PSO3_WEntryArray_Free,self+WEA_ARRAY);g_w32(ctx,self+WEA_COUNT_78,0);g_w32(ctx,self+WEA_COUNT_80,0);}
/** 801D06B8 PSO3_Object_GetSubFloat24 (22 instructions). Return the active child's float value or the default when absent or inactive. */
void port_Object_GetSubFloat24(CPUState* ctx){u32 self=ctx->gpr[3];f32 value=C43(C43_ZERO_4AE8);if(g_u32(ctx,self+OBJ_SUB)&&guest_call(ctx,PSO3_Object_Get4Bit0B,self)){u32 p=g_u32(ctx,self+OBJ_SUB);ctx->gpr[3]=p;value=g_f32(ctx,p+SUB_FLOAT);}set_fpr(ctx,1,value);}
/** 8015F754 PSO3_TUIWidgetBase2_Dtor (22 instructions). Restore the derived vtable, destroy its widget base and conditionally free self. */
void port_TUIWidgetBase2_Dtor(CPUState* ctx){u32 self=ctx->gpr[3];s16 flag=(s16)ctx->gpr[4];if(self){g_w32(ctx,self+UIW_VTABLE,VT_UIWIDGET_BASE2);guest_call(ctx,PSO3_TUIWidgetBase_Dtor,self,0);if(flag>0)guest_call(ctx,PSO3_SysFree_8002C634,self);}ctx->gpr[3]=self;}
/** 80160F4C PSO3_TNumberWidget_Dtor (22 instructions). Restore the number-widget vtable, destroy its base and conditionally free self. */
void port_TNumberWidget_Dtor(CPUState* ctx){u32 self=ctx->gpr[3];s16 flag=(s16)ctx->gpr[4];if(self){g_w32(ctx,self+UIW_VTABLE,VT_NUMBER_WIDGET);guest_call(ctx,PSO3_TUIWidgetBase2_Dtor,self,0);if(flag>0)guest_call(ctx,PSO3_SysFree_8002C634,self);}ctx->gpr[3]=self;}
/* TCDeckEdit fields (named in readability round 3). */
enum {
    DECKEDIT_WIDGET_COUNT = 0x130,   /* s32 number of widgets in the list (max 25) */
    DECKEDIT_ROOT_LAYER = 0x60,   /* ptr: root layer / Ae package */
};

/** 8027A508 PSO3_TCDeckEdit_CreateAndClose (22 instructions). Create and attach a deck object only while the deck slot is within range. */
void port_TCDeckEdit_CreateAndClose(CPUState* ctx){u32 self=ctx->gpr[3],value=ctx->gpr[4];if(g_s32(ctx,self+DECKEDIT_WIDGET_COUNT)>25){ctx->gpr[3]=0;return;}u32 p=guest_call(ctx,PSO3_TCCAeObjDeck_Create,self,g_u32(ctx,self+DECKEDIT_ROOT_LAYER),value);guest_call(ctx,PSO3_TCDeckEdit_CloseWidget,self,p);}
