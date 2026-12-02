/* Batch47: mail, panel rendering, Word Select, keyboard glyphs and deck navigation. */
#include "port.h"
#include <math.h>
#define C47(off) g_f32(ctx,GUEST_R2-(off))
/* Constant-pool offsets (guest r2 - x) of this file; values read with tools/port_peek.py. */
enum{POOL_F32_1_0=0x5D10,/* 1.0 */ POOL_F32_0_0=0x5CF8,/* 0.0 */ POOL_F32_0_5=0x5D08,/* 0.5 */
 POOL_KB_CELL_PITCH=0x5D0C,/* 19.0: keyboard cell pitch */ POOL_KB_GRID_TOP=0x5CF4,/* 26.0: grid top offset */
 POOL_KB_STRIP_SIZE=0x5CE8,/* 18.0: control-key strip size */ POOL_F32_NEG_1_0=0x5CF0,/* -1.0 */
 POOL_KB_DEPTH_BIAS=0x5CEC,/* 0.1196 */ POOL_F32_1_256=0x5CE4,/* 0.00390625 */ POOL_F32_2_0=0x5CDC,/* 2.0 */
 POOL_F32_1_128=0x5CD8,/* 0.0078125 */ POOL_F32_0_0703125=0x5CE0,/* 0.0703125 */
 POOL_F32_NEG_1_0_B=0x6264,/* -1.0 */ POOL_F32_NEG_1_0_C=0x62BC,/* -1.0 */ POOL_PANEL_BORDER=0x6234,/* 4.0: panel border inset */
 POOL_PANEL_BORDER_Y=0x6258,/* 16.0: expanded panel vertical inset */ POOL_PANEL_ALPHA_SCALE=0x6238/* 196.0 */};
/* Names shared with the other port files (same class, same value). */
enum{OBJ_VTABLE=0x18,/* every TObject: vtable pointer */ VT_DTOR=0x8,/* vtable slot 2: deleting destructor (obj, 1) */ VT_SLOT9=0x24,VT_SLOT10=0x28,/* vtable slots by index */
 CCAE_LAYER_ELEM=0x1C,/* the layout element embedded in a layer / card object */ WINDOW_DEPTH=0x58,/* TWindowBase: f32 draw depth scale */
 KB_PAGE=0x68,/* TWindowKeyBoardSoft: s8 current key page */ DECKEDIT_SELECTED=0x61C};
/* Constant pool of the window panel (frame) drawing, values read with tools/port_peek.py. */
enum{POOL_PANEL_EXPAND_W=0x6214,/* 8.0 */ POOL_PANEL_EXPAND_H=0x624C,/* 32.0 */ POOL_PANEL_EDGE_X=0x6230,/* 64.0: corner width */ POOL_PANEL_EDGE_X_EXPANDED=0x6210,/* 40.0 */
 POOL_PANEL_EDGE_Y_EXPANDED=0x620C,/* 24.0 */ POOL_UV_0_3125=0x622C,POOL_UV_0_8125=0x6228,POOL_UV_0_5625=0x6224,POOL_UV_0_875=0x6220,POOL_UV_0_0=0x6274,
 POOL_UV_0_9375=0x621C,POOL_UV_0_25=0x6218,POOL_UV_1_0=0x6280,POOL_UV_0_5703125=0x6208,POOL_UV_0_75=0x6204,POOL_UV_0_7265625=0x6200,
 POOL_UV_0_84375=0x61FC,POOL_UV_0_7890625=0x61F8,POOL_UV_0_9453125=0x61F4,POOL_UV_0_90625=0x61F0};
/* Stack slots of the panel drawing (panel47, frame 0x100). */
enum{STK_PANEL_COLORS=8,/* u32[4] corner colors */ STK_PANEL_STRIP=0x18,/* strip descriptor: vertices, colors, 0, count */ STK_PANEL_QUAD=0x28,/* f32 x0,y0,x1,y1 + u0,v0,u1,v1 (UV at +0x10) */ STK_PANEL_UV=0x38,STK_PANEL_VERTS=0x48};
static void set_fpr(CPUState* ctx,int r,double v){ctx->fpr[r]=v;ctx->ps1[r]=v;}
static void write_f32(CPUState* ctx,u32 at,double v){union{float f;u32 u;}x={(float)v};g_w32(ctx,at,x.u);}
static double ma47(CPUState* ctx,double a,double c,double b,int sub,int neg){double v;if(!ppc_fma(ctx,a,c,b,true,sub,neg,&v))port_branch("batch47 fused operation refused");return v;}
static float cv47(CPUState* ctx,u32 at,u32 low,u32 bias){union{u64 u;double d;}x={((u64)0x43300000u<<32)|low},b={((u64)g_u32(ctx,bias)<<32)|g_u32(ctx,bias+4)};g_w32(ctx,at,0x43300000);g_w32(ctx,at+4,low);return (float)(x.d-b.d);}
static void release47(CPUState* ctx,u32 at,u32 fn){u32 p=g_u32(ctx,at);ctx->gpr[3]=p;if(p){guest_call(ctx,fn,p);g_w32(ctx,at,0);}}
static void play_sound(CPUState* ctx,u32 id){guest_call(ctx,PSO3_SE_Play_80130608,id,0,0,0);}
/* Short Mail window (TWindowSubShortMail) object fields. */
enum{MAIL_STATE=0x1C,MAIL_SEND_ARG=0x20,MAIL_CARDLIST_ENTRY=0x28,MAIL_PEER_CARD=0x2C,MAIL_RECORD_KEY=0x30,MAIL_PARENT=0x34,
 MAIL_LIST_WIN=0x38,MAIL_WIN_3C=0x3C,MAIL_MENU_WIN=0x40,MAIL_ACTION_WIN=0x44,MAIL_AUTOREPLY_STATUS_WIN=0x48,
 MAIL_AUTOREPLY_MENU_WIN=0x4C,MAIL_CONFIRM_WIN=0x50,MAIL_CARDLIST_WIN=0x54,MAIL_WIN_58=0x58,MAIL_KEYBOARD_WIN=0x5C};
/* Update state machine values stored in the MAIL_STATE byte (the *_OPEN states create a child window, the next state polls it). */
enum{MAILST_RESET=1,MAILST_MENU=2,MAILST_CARDLIST_OPEN=3,MAILST_CARDLIST=4,MAILST_LIST_OPEN=7,MAILST_LIST=8,
 MAILST_ACTION_OPEN=9,MAILST_ACTION=10,MAILST_KEYBOARD_OPEN=11,MAILST_KEYBOARD=12,MAILST_CONFIRM_SEND_OPEN=13,
 MAILST_CONFIRM_SEND=14,MAILST_BLOCK=15,MAILST_BLOCK_DONE=16,MAILST_CONFIRM_DELETE_OPEN=17,MAILST_CONFIRM_DELETE=18,
 MAILST_AUTOREPLY_CHECK=19,MAILST_SETTINGS_OPEN=20,MAILST_SETTINGS=21,MAILST_AUTOREPLY_MENU_OPEN=22,
 MAILST_AUTOREPLY_MENU=23,MAILST_AR_KEYBOARD_OPEN=24,MAILST_AR_KEYBOARD=25,MAILST_AR_CONFIRM_OPEN=26,
 MAILST_AR_CONFIRM=27,MAILST_CLOSED=28};
static void mail_notify47(CPUState* ctx,u32 s){u32 p=g_u32(ctx,s+MAIL_PARENT);guest_call(ctx,g_u32(ctx,g_u32(ctx,p+OBJ_VTABLE)+VT_SLOT9),p);g_w8(ctx,s+MAIL_STATE,MAILST_CLOSED);}
static void mail_open_keyboard47(CPUState* ctx,u32 s){u32 pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0xC7);guest_call(ctx,PSO3_Object_SetTargetPos,g_u32(ctx,s+MAIL_KEYBOARD_WIN),pos);guest_call(ctx,PSO3_Object_ProcessSub20,g_u32(ctx,s+MAIL_KEYBOARD_WIN));guest_call(ctx,PSO3_TWindow_OpenWithSE_Thunk,g_u32(ctx,s+MAIL_KEYBOARD_WIN));}
static void mail_close_keyboard47(CPUState* ctx,u32 s){u32 pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0xC8);guest_call(ctx,PSO3_Object_SetTargetPos,g_u32(ctx,s+MAIL_KEYBOARD_WIN),pos);guest_call(ctx,PSO3_Window_BeginClose_Thunk,g_u32(ctx,s+MAIL_KEYBOARD_WIN));}
/** 8017B91C PSO3_TWindowSubShortMail_Update (595 instructions). Drive Short Mail selection, replies, deletion, blocking and auto-reply editing while retaining child-window ownership and same-update transitions. */
void port_TWindowSubShortMail_Update(CPUState* ctx){
 u32 s=ctx->gpr[3],saved30=ctx->gpr[30],saved31=ctx->gpr[31];
 /* Mail packets copy a fixed-size stack buffer, including words left by
    nested callees. Preserve the original live nonvolatile registers so their
    spills remain identical; restore the caller's registers on return. */
 /* Run the current state of the mail state machine; most states fall through into the polling state that follows. */
 ctx->gpr[31]=s;switch(g_u8(ctx,s+MAIL_STATE)){
 case 0:case MAILST_RESET:
  release47(ctx,s+MAIL_AUTOREPLY_STATUS_WIN,PSO3_Window_Close);release47(ctx,s+MAIL_ACTION_WIN,PSO3_Window_Close);release47(ctx,s+MAIL_CONFIRM_WIN,PSO3_UIObject_DeleteWrap);release47(ctx,s+MAIL_KEYBOARD_WIN,PSO3_UIObject_MarkForDelete_80017B74);release47(ctx,s+MAIL_LIST_WIN,PSO3_Window_Close);release47(ctx,s+MAIL_WIN_58,PSO3_Window_Close);release47(ctx,s+MAIL_CARDLIST_WIN,PSO3_Window_Close);
  if(!g_u32(ctx,s+MAIL_MENU_WIN))g_w32(ctx,s+MAIL_MENU_WIN,guest_call(ctx,PSO3_TWindowSubShortMail_CreateMainMenu,s));guest_call(ctx,PSO3_TCameraEditor_ClearConfirmFlagAndRefresh,g_u32(ctx,s+MAIL_MENU_WIN));g_w8(ctx,s+MAIL_STATE,MAILST_MENU);
 case MAILST_MENU:
  if(guest_call(ctx,PSO3_TWindowBase_GetFlag4,g_u32(ctx,s+MAIL_MENU_WIN)))mail_notify47(ctx,s);else if(guest_call(ctx,PSO3_TWindowBase_GetFlag2,g_u32(ctx,s+MAIL_MENU_WIN)))g_w8(ctx,s+MAIL_STATE,guest_call(ctx,PSO3_Window_GetCurrentEntry,g_u32(ctx,s+MAIL_MENU_WIN)));break;
 case MAILST_CARDLIST_OPEN:
  release47(ctx,s+MAIL_ACTION_WIN,PSO3_Window_Close);if(!g_u32(ctx,s+MAIL_CARDLIST_WIN))g_w32(ctx,s+MAIL_CARDLIST_WIN,guest_call(ctx,PSO3_TWindowSubComCardList_CreateAtLayout));
  if(!g_u32(ctx,s+MAIL_WIN_58)){g_w32(ctx,s+MAIL_CARDLIST_ENTRY,guest_call(ctx,PSO3_Window_GetCurrentEntry,g_u32(ctx,s+MAIL_CARDLIST_WIN)));g_w32(ctx,s+MAIL_WIN_58,guest_call(ctx,PSO3_UiLayout_GetWidgetPos_Thunk2,g_u32(ctx,s+MAIL_CARDLIST_ENTRY)));}
  guest_call(ctx,PSO3_TCameraEditor_ClearConfirmFlagAndRefresh,g_u32(ctx,s+MAIL_CARDLIST_WIN));g_w8(ctx,s+MAIL_STATE,MAILST_CARDLIST);
 case MAILST_CARDLIST:
  guest_call(ctx,PSO3_TWindowSub_SyncSelection,g_u32(ctx,s+MAIL_CARDLIST_WIN),g_u32(ctx,s+MAIL_WIN_58),s+MAIL_CARDLIST_ENTRY);
  if(guest_call(ctx,PSO3_TWindowBase_GetFlag4,g_u32(ctx,s+MAIL_CARDLIST_WIN)))g_w8(ctx,s+MAIL_STATE,MAILST_RESET);
  else if(guest_call(ctx,PSO3_TWindowBase_GetFlag2,g_u32(ctx,s+MAIL_CARDLIST_WIN))){g_w32(ctx,s+MAIL_RECORD_KEY,-1);u32 id=guest_call(ctx,PSO3_Window_GetCurrentEntry,g_u32(ctx,s+MAIL_CARDLIST_WIN)),p=guest_call(ctx,PSO3_Lobby_GetPlayerSlot,id);if(p)g_w32(ctx,s+MAIL_PEER_CARD,guest_call(ctx,PSO3_RoomSlot_GetGuildCard,p));g_w8(ctx,s+MAIL_STATE,MAILST_KEYBOARD_OPEN);}break;
 case MAILST_LIST_OPEN:
  release47(ctx,s+MAIL_CONFIRM_WIN,PSO3_UIObject_DeleteWrap);release47(ctx,s+MAIL_KEYBOARD_WIN,PSO3_UIObject_MarkForDelete_80017B74);release47(ctx,s+MAIL_ACTION_WIN,PSO3_Window_Close);
  if(!g_u32(ctx,s+MAIL_LIST_WIN)){g_w32(ctx,s+MAIL_LIST_WIN,guest_call(ctx,PSO3_TWindowSubShortMail_CreateMailList,s));guest_call(ctx,PSO3_TWindow_SetItemNameBFromEntry,g_u32(ctx,s+MAIL_LIST_WIN),-1);}
  guest_call(ctx,PSO3_TWindowSubShortMail_RebuildMailList,s,g_u32(ctx,s+MAIL_LIST_WIN));guest_call(ctx,PSO3_TWindowBase_ClearFlag2,g_u32(ctx,s+MAIL_LIST_WIN));g_w8(ctx,s+MAIL_STATE,MAILST_LIST);
 case MAILST_LIST:
  if(guest_call(ctx,PSO3_Global_Get4fc4Bit0B_8015150C))guest_call(ctx,PSO3_TWindowSubShortMail_RebuildMailList,s,g_u32(ctx,s+MAIL_LIST_WIN));guest_call(ctx,PSO3_TWindowSubShortMail_UpdatePreviewLine,s);
  if(guest_call(ctx,PSO3_TWindowBase_GetFlag4_b,g_u32(ctx,s+MAIL_LIST_WIN)))mail_notify47(ctx,s);else if(guest_call(ctx,PSO3_Field74_Bit1,g_u32(ctx,s+MAIL_LIST_WIN)))g_w8(ctx,s+MAIL_STATE,MAILST_ACTION_OPEN);break;
 case MAILST_ACTION_OPEN:
  release47(ctx,s+MAIL_CONFIRM_WIN,PSO3_UIObject_DeleteWrap);release47(ctx,s+MAIL_WIN_3C,PSO3_Window_Close);if(!g_u32(ctx,s+MAIL_ACTION_WIN))g_w32(ctx,s+MAIL_ACTION_WIN,guest_call(ctx,PSO3_TWindowSubShortMail_CreateMailActionMenu,s));
  guest_call(ctx,PSO3_TCameraEditor_ClearConfirmFlagAndRefresh,g_u32(ctx,s+MAIL_ACTION_WIN));guest_call(ctx,PSO3_TWindowMenu_UndoStartClose,g_u32(ctx,s+MAIL_ACTION_WIN));g_w8(ctx,s+MAIL_STATE,MAILST_ACTION);
 case MAILST_ACTION:
  if(guest_call(ctx,PSO3_Global_Get4fc4Bit0B_8015150C)&&!guest_call(ctx,PSO3_TWindowSubShortMail_RebuildMailList,s,g_u32(ctx,s+MAIL_LIST_WIN))){g_w8(ctx,s+MAIL_STATE,MAILST_LIST_OPEN);break;}
  if(guest_call(ctx,PSO3_TWindowBase_GetFlag4,g_u32(ctx,s+MAIL_ACTION_WIN)))g_w8(ctx,s+MAIL_STATE,MAILST_LIST_OPEN);
  else if(guest_call(ctx,PSO3_TWindowBase_GetFlag2,g_u32(ctx,s+MAIL_ACTION_WIN))){g_w32(ctx,s+MAIL_RECORD_KEY,guest_call(ctx,PSO3_TWindow_SelectedEntryArg,g_u32(ctx,s+MAIL_LIST_WIN)));u32 p=guest_call(ctx,PSO3_List_FindRecordByKey,g_u32(ctx,s+MAIL_RECORD_KEY));if(p)g_w32(ctx,s+MAIL_PEER_CARD,guest_call(ctx,PSO3_Object_Get0WordJ,p));g_w8(ctx,s+MAIL_STATE,guest_call(ctx,PSO3_Window_GetCurrentEntry,g_u32(ctx,s+MAIL_ACTION_WIN)));}break;
 case MAILST_KEYBOARD_OPEN:
  release47(ctx,s+MAIL_CONFIRM_WIN,PSO3_UIObject_DeleteWrap);release47(ctx,s+MAIL_ACTION_WIN,PSO3_Window_Close);release47(ctx,s+MAIL_WIN_3C,PSO3_Window_Close);release47(ctx,s+MAIL_LIST_WIN,PSO3_Window_Close);release47(ctx,s+MAIL_WIN_58,PSO3_Window_Close);release47(ctx,s+MAIL_CARDLIST_WIN,PSO3_Window_Close);release47(ctx,s+MAIL_MENU_WIN,PSO3_Window_Close);
  if(!g_u32(ctx,s+MAIL_KEYBOARD_WIN))g_w32(ctx,s+MAIL_KEYBOARD_WIN,guest_call(ctx,PSO3_TWindowSubShortMail_CreateKeyboard));mail_open_keyboard47(ctx,s);g_w8(ctx,s+MAIL_STATE,MAILST_KEYBOARD);
 case MAILST_KEYBOARD:
  if(guest_call(ctx,PSO3_Object_ProcessSub20C,g_u32(ctx,s+MAIL_KEYBOARD_WIN)))g_w8(ctx,s+MAIL_STATE,MAILST_RESET);else if(guest_call(ctx,PSO3_Object_ProcessSub20B,g_u32(ctx,s+MAIL_KEYBOARD_WIN)))g_w8(ctx,s+MAIL_STATE,MAILST_CONFIRM_SEND_OPEN);break;
 case MAILST_CONFIRM_SEND_OPEN:mail_close_keyboard47(ctx,s);g_w32(ctx,s+MAIL_CONFIRM_WIN,guest_call(ctx,PSO3_TWindowSubShortMail_ConfirmSend,s,g_u32(ctx,s+MAIL_SEND_ARG)));g_w8(ctx,s+MAIL_STATE,MAILST_CONFIRM_SEND);
 case MAILST_CONFIRM_SEND:
  if(guest_call(ctx,PSO3_WindowRef_GetFlag4,g_u32(ctx,s+MAIL_CONFIRM_WIN)))g_w8(ctx,s+MAIL_STATE,MAILST_KEYBOARD_OPEN);
  else if(guest_call(ctx,PSO3_WindowRef_GetFlag2,g_u32(ctx,s+MAIL_CONFIRM_WIN))){if(!guest_call(ctx,PSO3_WindowRef_GetCurrentEntry,g_u32(ctx,s+MAIL_CONFIRM_WIN))){guest_call(ctx,PSO3_TWindowSubShortMail_SendReply,s);g_w8(ctx,s+MAIL_STATE,MAILST_RESET);}else g_w8(ctx,s+MAIL_STATE,MAILST_KEYBOARD_OPEN);}break;
 case MAILST_BLOCK:guest_call(ctx,PSO3_TWindowSubShortMail_BlockSender,s);g_w8(ctx,s+MAIL_STATE,MAILST_BLOCK_DONE);
 case MAILST_BLOCK_DONE:g_w8(ctx,s+MAIL_STATE,MAILST_RESET);break;
 case MAILST_CONFIRM_DELETE_OPEN:guest_call(ctx,PSO3_TWindowMenu_StartClose,g_u32(ctx,s+MAIL_ACTION_WIN));g_w32(ctx,s+MAIL_CONFIRM_WIN,guest_call(ctx,PSO3_TWindowSubShortMail_ConfirmDelete,s));g_w8(ctx,s+MAIL_STATE,MAILST_CONFIRM_DELETE);
 case MAILST_CONFIRM_DELETE:
  if(guest_call(ctx,PSO3_Global_Get4fc4Bit0B_8015150C)&&!guest_call(ctx,PSO3_TWindowSubShortMail_RebuildMailList,s,g_u32(ctx,s+MAIL_LIST_WIN))){g_w8(ctx,s+MAIL_STATE,MAILST_LIST_OPEN);break;}
  if(guest_call(ctx,PSO3_WindowRef_GetFlag4,g_u32(ctx,s+MAIL_CONFIRM_WIN)))g_w8(ctx,s+MAIL_STATE,MAILST_ACTION_OPEN);
  else if(guest_call(ctx,PSO3_WindowRef_GetFlag2,g_u32(ctx,s+MAIL_CONFIRM_WIN))){if(!guest_call(ctx,PSO3_WindowRef_GetCurrentEntry,g_u32(ctx,s+MAIL_CONFIRM_WIN))){u32 id=guest_call(ctx,PSO3_TWindow_SelectedEntryArg,g_u32(ctx,s+MAIL_LIST_WIN));guest_call(ctx,PSO3_List_DestroyRecord8ByMatch,id);g_w8(ctx,s+MAIL_STATE,MAILST_LIST_OPEN);}else g_w8(ctx,s+MAIL_STATE,MAILST_ACTION_OPEN);}break;
 case MAILST_AUTOREPLY_CHECK:g_w8(ctx,s+MAIL_STATE,guest_call(ctx,PSO3_AutoReply_GetText_Thunk,s)?MAILST_SETTINGS_OPEN:MAILST_AR_KEYBOARD_OPEN);break;
 case MAILST_SETTINGS_OPEN:
  release47(ctx,s+MAIL_AUTOREPLY_MENU_WIN,PSO3_Window_Close);if(!g_u32(ctx,s+MAIL_ACTION_WIN))g_w32(ctx,s+MAIL_ACTION_WIN,guest_call(ctx,PSO3_TWindowSubShortMail_CreateSettingsMenu,s));if(!g_u32(ctx,s+MAIL_AUTOREPLY_STATUS_WIN))g_w32(ctx,s+MAIL_AUTOREPLY_STATUS_WIN,guest_call(ctx,PSO3_TWindowSubShortMail_CreateAutoReplyStatus,s));guest_call(ctx,PSO3_TCameraEditor_ClearConfirmFlagAndRefresh,g_u32(ctx,s+MAIL_ACTION_WIN));g_w8(ctx,s+MAIL_STATE,MAILST_SETTINGS);
 case MAILST_SETTINGS:
  if(guest_call(ctx,PSO3_TWindowBase_GetFlag4,g_u32(ctx,s+MAIL_ACTION_WIN)))g_w8(ctx,s+MAIL_STATE,MAILST_RESET);else if(guest_call(ctx,PSO3_TWindowBase_GetFlag2,g_u32(ctx,s+MAIL_ACTION_WIN)))g_w8(ctx,s+MAIL_STATE,guest_call(ctx,PSO3_Window_GetCurrentEntry,g_u32(ctx,s+MAIL_ACTION_WIN)));break;
 case MAILST_AUTOREPLY_MENU_OPEN:if(!g_u32(ctx,s+MAIL_AUTOREPLY_MENU_WIN))g_w32(ctx,s+MAIL_AUTOREPLY_MENU_WIN,guest_call(ctx,PSO3_TWindowSubShortMail_CreateAutoReplyMenu,s));g_w8(ctx,s+MAIL_STATE,MAILST_AUTOREPLY_MENU);
 case MAILST_AUTOREPLY_MENU:
  if(guest_call(ctx,PSO3_TWindowBase_GetFlag4,g_u32(ctx,s+MAIL_AUTOREPLY_MENU_WIN)))g_w8(ctx,s+MAIL_STATE,MAILST_SETTINGS_OPEN);
  else if(guest_call(ctx,PSO3_TWindowBase_GetFlag2,g_u32(ctx,s+MAIL_AUTOREPLY_MENU_WIN))){u32 choice=guest_call(ctx,PSO3_Window_GetCurrentEntry,g_u32(ctx,s+MAIL_AUTOREPLY_MENU_WIN));if(guest_call(ctx,PSO3_AutoReply_IsEnabled_Thunk,choice))release47(ctx,s+MAIL_AUTOREPLY_STATUS_WIN,PSO3_Window_Close);g_w8(ctx,s+MAIL_STATE,MAILST_SETTINGS_OPEN);}break;
 case MAILST_AR_KEYBOARD_OPEN:
  release47(ctx,s+MAIL_CONFIRM_WIN,PSO3_UIObject_DeleteWrap);release47(ctx,s+MAIL_AUTOREPLY_STATUS_WIN,PSO3_Window_Close);release47(ctx,s+MAIL_ACTION_WIN,PSO3_Window_Close);release47(ctx,s+MAIL_MENU_WIN,PSO3_Window_Close);
  if(!g_u32(ctx,s+MAIL_KEYBOARD_WIN)){g_w32(ctx,s+MAIL_KEYBOARD_WIN,guest_call(ctx,PSO3_TWindowSubShortMail_CreateKeyboard));u32 text=guest_call(ctx,PSO3_AutoReply_GetText);guest_call(ctx,PSO3_Object_ProcessSub20D,g_u32(ctx,s+MAIL_KEYBOARD_WIN),text);}mail_open_keyboard47(ctx,s);g_w8(ctx,s+MAIL_STATE,MAILST_AR_KEYBOARD);
 case MAILST_AR_KEYBOARD:
  if(guest_call(ctx,PSO3_Object_ProcessSub20C,g_u32(ctx,s+MAIL_KEYBOARD_WIN)))g_w8(ctx,s+MAIL_STATE,MAILST_RESET);else if(guest_call(ctx,PSO3_Object_ProcessSub20B,g_u32(ctx,s+MAIL_KEYBOARD_WIN)))g_w8(ctx,s+MAIL_STATE,MAILST_AR_CONFIRM_OPEN);break;
 case MAILST_AR_CONFIRM_OPEN:
  mail_close_keyboard47(ctx,s);if(!g_u32(ctx,s+MAIL_CONFIRM_WIN))g_w32(ctx,s+MAIL_CONFIRM_WIN,guest_call(ctx,PSO3_TWindowSubShortMail_ConfirmAutoReplyText,s));g_w8(ctx,s+MAIL_STATE,MAILST_AR_CONFIRM);
 case MAILST_AR_CONFIRM:
  if(guest_call(ctx,PSO3_WindowRef_GetFlag4,g_u32(ctx,s+MAIL_CONFIRM_WIN)))g_w8(ctx,s+MAIL_STATE,MAILST_AR_KEYBOARD_OPEN);
  else if(guest_call(ctx,PSO3_WindowRef_GetFlag2,g_u32(ctx,s+MAIL_CONFIRM_WIN))){if(!guest_call(ctx,PSO3_WindowRef_GetCurrentEntry,g_u32(ctx,s+MAIL_CONFIRM_WIN))){u32 text=guest_call(ctx,PSO3_TWindowChat_NewEncodedInput,g_u32(ctx,s+MAIL_KEYBOARD_WIN));ctx->gpr[30]=text;guest_call(ctx,PSO3_StrBuf_FilterAndGet,text);guest_call(ctx,PSO3_OperatorDelete_800A546C,text);g_w8(ctx,s+MAIL_STATE,MAILST_RESET);}else g_w8(ctx,s+MAIL_STATE,MAILST_AR_KEYBOARD_OPEN);}break;
 }
 ctx->gpr[30]=saved30;ctx->gpr[31]=saved31;
}
/* TCDeckEdit fields used by the grid cursor. */
enum{DECK_ENTRY_COUNT=0xD34,DECK_FLAGS=0x2558,DECK_CURSOR=0x2560,DECK_LAST_DIR=0x2564,DECK_DIR_REPEAT_A=0x2568,DECK_DIR_REPEAT_B=0x256C};
#define DECK_FLAG_HOLD_BLOCK 0x20u   /* direction already handled while held */
#define DECK_FLAG_CURSOR_MOVED 0x800u /* cursor changed this update */
/* Pad direction masks as tested by grid_input47 (stick-merged). */
enum{DECKPAD_UP=0x10,DECKPAD_DOWN=0x20,DECKPAD_RIGHT=0x40,DECKPAD_LEFT=0x80};
static int grid_input47(CPUState* ctx,u32 pad,u32 mask,int repeat){if(guest_call(ctx,PSO3_ShortCut_IsActive_Thunk))return 0;return repeat?guest_call(ctx,PSO3_Pad_IsPressedRepeatWithStick,pad,mask,11,1)!=0:guest_call(ctx,PSO3_Pad_IsHeldWithStick,pad,mask)!=0;}
/** 80282FC0 PSO3_TCDeckEdit_UpdateGridCursor (538 instructions). Navigate the eight-cell deck grid with ordered repeat/held input, manual page steps and fallback selection repair. */
void port_TCDeckEdit_UpdateGridCursor(CPUState* ctx){
 u32 s=ctx->gpr[3];s32 manual=ctx->gpr[4];if(!guest_call(ctx,PSO3_TCDeckEdit_Is255C,s,0)||!g_u32(ctx,s+DECK_ENTRY_COUNT)){ctx->gpr[3]=0;return;}
 /* Read the four directions (repeating) and the held direction, then move the cursor within the 2x4 grid. */
 u32 slot=guest_call(ctx,PSO3_TCDeckEdit_GetC20UnlessPlayerBusy,s),pad=G_PAD_MAIN+slot*0x50;int up=0,down=0,left=0,right=0,next=0,prev=0;
 if(manual==-1){up=grid_input47(ctx,pad,DECKPAD_UP,1);down=grid_input47(ctx,pad,DECKPAD_DOWN,1);left=grid_input47(ctx,pad,DECKPAD_LEFT,1);right=grid_input47(ctx,pad,DECKPAD_RIGHT,1);}else{next=manual==0;prev=manual==1;}
 int held=-1;if(grid_input47(ctx,pad,DECKPAD_UP,0))held=2;else if(grid_input47(ctx,pad,DECKPAD_DOWN,0))held=3;else if(grid_input47(ctx,pad,DECKPAD_LEFT,0))held=0;else if(grid_input47(ctx,pad,DECKPAD_RIGHT,0))held=1;
 if(held==-1){g_w32(ctx,s+DECK_DIR_REPEAT_A,0);g_w32(ctx,s+DECK_DIR_REPEAT_B,0);g_w32(ctx,s+DECK_FLAGS,g_u32(ctx,s+DECK_FLAGS)&~DECK_FLAG_HOLD_BLOCK);if(manual==-1){ctx->gpr[3]=0;return;}}
 if(manual==-1&&!up&&!down&&!left&&!right){ctx->gpr[3]=1;return;}
 if(g_u32(ctx,s+DECK_FLAGS)&DECK_FLAG_HOLD_BLOCK){ctx->gpr[3]=1;return;}
 if((held==2||held==3)&&g_s32(ctx,s+DECK_ENTRY_COUNT)<=4){ctx->gpr[3]=0;return;}
 if(g_s32(ctx,s+DECK_LAST_DIR)==held){g_w32(ctx,s+DECK_DIR_REPEAT_A,g_u32(ctx,s+DECK_DIR_REPEAT_A)+1);g_w32(ctx,s+DECK_DIR_REPEAT_B,g_u32(ctx,s+DECK_DIR_REPEAT_B)+1);}else{g_w32(ctx,s+DECK_DIR_REPEAT_A,1);g_w32(ctx,s+DECK_DIR_REPEAT_B,1);}g_w32(ctx,s+DECK_LAST_DIR,held);
 u32 old=g_u32(ctx,s+DECK_CURSOR);int target=-1,mode=0;
 /* Negative targets encode Set255C; nonnegative targets select a grid entry. */
 if(old<8){
  if(old<4){
   if(old==3&&right)target=2;else if(left)target=(old+1)&3;else if(right)target=(old+3)&3;else if(down)target=old+4;else if(up){target=2;mode=1;}else if(next)target=old+1;else if(prev){if(old==0){target=4;mode=1;}else target=old-1;}
  }else{
   if(old==7&&right)target=6;else if(left)target=4+((old-4+1)&3);else if(right)target=4+((old-4+3)&3);else if(up)target=old-4;else if(down){target=1;mode=1;}else if(next){if(old==7){target=3;mode=1;}else target=old+1;}else if(prev)target=old-1;
  }
 }
 if(target>=0)guest_call(ctx,mode?PSO3_TCDeckEdit_Set255C:PSO3_TCDeckEdit_SetCurrentEntry,s,target);
 while(!guest_call(ctx,PSO3_TCDeckEdit_GetCurrentEntry_Thunk3,s)){
  u32 current=g_u32(ctx,s+DECK_CURSOR);if(current==1&&down){guest_call(ctx,PSO3_TCDeckEdit_Set255C,s,1);goto grid_done;}
  guest_call(ctx,PSO3_TCDeckEdit_SetCurrentEntry,s,current-1);guest_call(ctx,PSO3_TCDeckEdit_Set255C,s,0);
 }
 grid_done:if(old!=g_u32(ctx,s+DECK_CURSOR))g_w32(ctx,s+DECK_FLAGS,g_u32(ctx,s+DECK_FLAGS)|DECK_FLAG_CURSOR_MOVED);ctx->gpr[3]=1;
}
/* Stack slots of port_TWindowKeyBoardSoft_DrawKeyGlyphs (frame 0x110). STK_CVT_* hold int->double conversion pairs. */
enum{STK_PAGE_HI=8,STK_PAGE_LO=12,STK_RECT=0x10,STK_CVT_30=0x30,STK_CVT_38=0x38,STK_CVT_40=0x40,STK_CVT_48=0x48};
/* Sprite rectangle layout: f32 x0,y0,x1,y1 then u0,v0,u1,v1 (x0 is at +0). */
enum{RECT_Y0=4,RECT_X1=8,RECT_Y1=12,RECT_U0=16,RECT_V0=20,RECT_U1=24,RECT_V1=28};
static u32 iw47(CPUState* ctx,u32 at,double v){u64 bits;if(!ppc_fctiw(ctx,v,true,&bits))port_branch("keyboard conversion refused");g_w32(ctx,at,bits>>32);g_w32(ctx,at+4,(u32)bits);return (u32)bits;}
static void glyph_draw47(CPUState* ctx,u32 draw,u32 rect,float depth){guest_call(ctx,PSO3_Window_ScaleRect_801585A0,draw,rect);set_fpr(ctx,1,depth);guest_call(ctx,PSO3_Nj_DrawSpriteQuad_8038D670,rect);}
/* WindowRect fields (named in readability round 3). */
enum {
    RECT_SCALE = 0x38,   /* f32 scale of the window rect (used as depth divisor) */
};

/** 80168734 PSO3_TWindowKeyBoardSoft_DrawKeyGlyphs (449 instructions). Draw filtered character glyphs, control-key strips, page tabs and function buttons with original clipping and selection colors. */
void port_TWindowKeyBoardSoft_DrawKeyGlyphs(CPUState* ctx){
 u32 self=ctx->gpr[3],draw=ctx->gpr[4],sp=port_frame_enter(ctx,0x110),rect=sp+STK_RECT,header=g_u32(ctx,G_LANG_TEXT_ARCHIVE);
 float denom=(float)(C47(POOL_KB_DEPTH_BIAS)+g_f32(ctx,draw+RECT_SCALE)),depth=(float)(C47(POOL_F32_NEG_1_0)/denom);
 u32 selected=guest_call(ctx,PSO3_TWindowKeyBoardSoft_GetCursorKeyIndex,self),table=g_u32(ctx,g_u32(ctx,header+4)+(u32)g_s8(ctx,self+KB_PAGE)*4);guest_call(ctx,PSO3_Nj_Begin2DAndSetSprite_800A2BD4,0);
 /* Pass 1: the 7x16 character grid. */
 for(u32 row=0;row<7;++row){
  float rowpos=(float)(C47(POOL_KB_CELL_PITCH)*cv47(ctx,sp+STK_CVT_30,row,G_F64_U32_MAGIC_KEYBOARD));
  for(u32 col=0;col<16;++col){
   u32 key=g_u16(ctx,table);table+=2;if(key<32)continue;
   if(guest_call(ctx,PSO3_TWindowKeyBoardSoft_IsUppercaseOnly,self)&&(key<'A'||key>'Z'))key=22;
   if(guest_call(ctx,PSO3_TWindowKeyBoardSoft_IsCharsetFiltered,self)&&!guest_call(ctx,PSO3_Text_IsAsciiAlnum,key))key=22;
   if(guest_call(ctx,PSO3_TWindowKeyBoardSoft_IsDigitsOnly,self)&&(key<'0'||key>'9'))key=22;
   if(key==22)continue;
   u32 glyph=guest_call(ctx,PSO3_SJIS_ToGlyphIndex_800A2700,key),index=guest_call(ctx,PSO3_Math_Index16,self,col,row),color=index==selected?0xFF000000:0xFFFFFFFF;
   float c=cv47(ctx,sp+STK_CVT_30,col,G_F64_U32_MAGIC_KEYBOARD),x=ma47(ctx,C47(POOL_KB_CELL_PITCH),c,g_f32(ctx,draw),0,0);x=(float)(C47(POOL_F32_1_0)+x);x=(float)(C47(POOL_F32_1_0)+x);
   float y=(float)(g_f32(ctx,draw+4)+rowpos);y=(float)(C47(POOL_KB_GRID_TOP)+y);y=(float)(C47(POOL_F32_1_0)+y);write_f32(ctx,rect,x);write_f32(ctx,rect+RECT_Y0,y);
   u32 width=guest_call(ctx,PSO3_Font_SetupGlyphSprite_800A2AF8,glyph,rect,color);float delta=cv47(ctx,sp+STK_CVT_38,(18-(width&255))^0x80000000u,G_INT_TO_F64_BIAS_A);
   write_f32(ctx,rect,ma47(ctx,C47(POOL_F32_0_5),delta,g_f32(ctx,rect),0,0));guest_call(ctx,PSO3_Font_SetGlyphQuadWidth_800A2324,width,rect);
   if(guest_call(ctx,PSO3_SoftKb_IsPointInRect,self,draw,rect))glyph_draw47(ctx,draw,rect,depth);
  }
 }
 guest_call(ctx,PSO3_Nj_End2D_Thunk_800A2BB4);guest_call(ctx,PSO3_Nj_Begin2D_8038D610,1);guest_call(ctx,PSO3_Nj_SetTexListViaThunk2);guest_call(ctx,PSO3_Nj_SetSpriteTexAndColor_8038D904,0,-1);
 /* Pass 2: the twelve control-key strip tiles. */
 u32 first=guest_call(ctx,PSO3_Math_Index16,self,2,0);
 for(u32 i=0;i<12;++i){
  float col=cv47(ctx,sp+STK_CVT_38,i+2,G_F64_U32_MAGIC_KEYBOARD),a=cv47(ctx,sp+STK_CVT_30,i,G_F64_U32_MAGIC_KEYBOARD),b=cv47(ctx,sp+STK_CVT_40,i+1,G_F64_U32_MAGIC_KEYBOARD),tile=C47(POOL_KB_STRIP_SIZE);
  float x=ma47(ctx,C47(POOL_KB_CELL_PITCH),col,g_f32(ctx,draw),0,0);x=(float)(C47(POOL_F32_1_0)+x);x=(float)(C47(POOL_F32_1_0)+x);
  float y=(float)(C47(POOL_KB_GRID_TOP)+g_f32(ctx,draw+4));y=(float)(C47(POOL_F32_1_0)+y);
  write_f32(ctx,rect,x);write_f32(ctx,rect+RECT_Y0,y);write_f32(ctx,rect+RECT_X1,(float)(tile+x));write_f32(ctx,rect+RECT_Y1,(float)(tile+y));
  write_f32(ctx,rect+RECT_U0,(float)((float)(tile*a)*C47(POOL_F32_1_256)));write_f32(ctx,rect+RECT_V0,C47(POOL_F32_0_0));write_f32(ctx,rect+RECT_U1,(float)((float)(tile*b)*C47(POOL_F32_1_256)));write_f32(ctx,rect+RECT_V1,C47(POOL_F32_0_0703125));
  if(guest_call(ctx,PSO3_SoftKb_IsPointInRect,self,draw,rect)){guest_call(ctx,PSO3_Nj_SetColorARGB_8038D954,first+i==selected?0xFF000000:0xFFFFFFFF);glyph_draw47(ctx,draw,rect,depth);}
 }
 guest_call(ctx,PSO3_Nj_SetTexList_Thunk2);guest_call(ctx,PSO3_Nj_SetSpriteTexAndColor_8038D904,2,-1);guest_call(ctx,PSO3_SoftKb_GetLayoutHeight,self);float pagepos=ctx->fpr[1];guest_call(ctx,PSO3_TWindowKeyBoardSoft_GetPageRange,self,sp+STK_PAGE_LO,sp+STK_PAGE_HI);
 /* Pass 3: page tabs, greyed out when outside the allowed page range. */
 for(u32 i=0;i<g_u8(ctx,header);++i){
  u32 color=i==(u32)g_s8(ctx,self+KB_PAGE)?0xFF000000:i<g_u32(ctx,sp+STK_PAGE_LO)||i>g_u32(ctx,sp+STK_PAGE_HI)?0xFF646464:0xFFFFFFFF;
  float x=(float)(g_f32(ctx,draw)+pagepos);x=(float)(C47(POOL_F32_1_0)+x);
  float a=cv47(ctx,sp+STK_CVT_38,i,G_F64_U32_MAGIC_KEYBOARD),b=cv47(ctx,sp+STK_CVT_48,i+1,G_F64_U32_MAGIC_KEYBOARD),width=cv47(ctx,sp+STK_CVT_40,g_u8(ctx,header+1),G_F64_U32_MAGIC_KEYBOARD),width2=cv47(ctx,sp+STK_CVT_30,g_u8(ctx,header+1),G_F64_U32_MAGIC_KEYBOARD);
  float y=(float)(C47(POOL_F32_NEG_1_0)+g_f32(ctx,draw+4));y=(float)(C47(POOL_F32_1_0)+y);float right=(float)(x+width);right=(float)(right-C47(POOL_F32_2_0));
  write_f32(ctx,rect,x);write_f32(ctx,rect+RECT_Y0,y);write_f32(ctx,rect+RECT_X1,right);write_f32(ctx,rect+RECT_Y1,(float)(C47(POOL_KB_STRIP_SIZE)+y));write_f32(ctx,rect+RECT_U0,C47(POOL_F32_0_0));write_f32(ctx,rect+RECT_V0,(float)((float)(C47(POOL_KB_STRIP_SIZE)*a)*C47(POOL_F32_1_128)));write_f32(ctx,rect+RECT_U1,(float)((float)(width2-C47(POOL_F32_2_0))*C47(POOL_F32_1_128)));write_f32(ctx,rect+RECT_V1,(float)((float)(C47(POOL_KB_STRIP_SIZE)*b)*C47(POOL_F32_1_128)));
  if(guest_call(ctx,PSO3_SoftKb_IsPointInRect,self,draw,rect)){guest_call(ctx,PSO3_Window_ScaleRect_801585A0,draw,rect);guest_call(ctx,PSO3_Nj_SetColorARGB_8038D954,color);set_fpr(ctx,1,depth);guest_call(ctx,PSO3_Nj_DrawSpriteQuad_8038D670,rect);}
  pagepos=(float)(pagepos+cv47(ctx,sp+STK_CVT_48,g_u8(ctx,header+1),G_F64_U32_MAGIC_KEYBOARD));
 }
 /* Pass 4: the ten function buttons from the guest position/size/uv tables. */
 for(u32 i=0;i<10;++i){
  u32 xy=G_KEYBOARD_GLYPH_XY_TABLE+i*8,size=G_KEYBOARD_GLYPH_SIZE_TABLE+i*8,uv=G_KEYBOARD_GLYPH_UV_TABLE+i*8;
  u32 xindex=iw47(ctx,sp+STK_CVT_48,g_f32(ctx,xy)),yindex=iw47(ctx,sp+STK_CVT_40,g_f32(ctx,xy+4)),index=guest_call(ctx,PSO3_Math_Index16,self,xindex,yindex),color=index==selected?0xFF000000:0xFFFFFFFF;
  xindex=iw47(ctx,sp+STK_CVT_38,g_f32(ctx,xy));yindex=iw47(ctx,sp+STK_CVT_30,g_f32(ctx,xy+4));guest_call(ctx,PSO3_FileType_ComputeScaledMagic,self,xindex,yindex);
  float width=g_f32(ctx,size),height=g_f32(ctx,size+4),u=g_f32(ctx,uv),v=g_f32(ctx,uv+4),x=ma47(ctx,C47(POOL_F32_0_5),width,(float)(g_f32(ctx,draw)+ctx->fpr[1]),1,1);
  float y=ma47(ctx,C47(POOL_KB_CELL_PITCH),g_f32(ctx,xy+4),g_f32(ctx,draw+4),0,0);y=(float)(C47(POOL_KB_GRID_TOP)+y);y=(float)(C47(POOL_F32_1_0)+y);
  write_f32(ctx,rect,x);write_f32(ctx,rect+RECT_Y0,y);write_f32(ctx,rect+RECT_X1,(float)(x+width));write_f32(ctx,rect+RECT_Y1,(float)(y+height));write_f32(ctx,rect+RECT_U0,(float)(u*C47(POOL_F32_1_128)));write_f32(ctx,rect+RECT_V0,(float)(v*C47(POOL_F32_1_128)));write_f32(ctx,rect+RECT_U1,(float)((float)(u+width)*C47(POOL_F32_1_128)));write_f32(ctx,rect+RECT_V1,(float)((float)(v+height)*C47(POOL_F32_1_128)));
  if(guest_call(ctx,PSO3_SoftKb_IsPointInRect,self,draw,rect)){guest_call(ctx,PSO3_Nj_SetColorARGB_8038D954,color);glyph_draw47(ctx,draw,rect,depth);}
 }
 guest_call(ctx,PSO3_Nj_End2D_8038D650);port_frame_leave(ctx,0x110);
}
static void panel47(CPUState* ctx,int expanded){
 u32 self=ctx->gpr[3],draw=ctx->gpr[4],saved30=ctx->gpr[30],saved31=ctx->gpr[31],sp=port_frame_enter(ctx,0x100);
 double saved_f[9],saved_ps[9];for(u32 i=0;i<9;++i){saved_f[i]=ctx->fpr[23+i];saved_ps[i]=ctx->ps1[23+i];}
 /* Nested guest spills can later be copied into fixed-size mail packets. */
 ctx->gpr[30]=self;ctx->gpr[31]=draw;
 float depth=(float)(C47(POOL_F32_NEG_1_0_B)/g_f32(ctx,self+WINDOW_DEPTH)),x=g_f32(ctx,draw),y=g_f32(ctx,draw+4),w=g_f32(ctx,draw+8),h=g_f32(ctx,draw+12);
 if(expanded){x=(float)(x-C47(POOL_PANEL_BORDER));y=(float)(y-C47(POOL_PANEL_BORDER_Y));w=(float)(C47(POOL_PANEL_EXPAND_W)+w);h=(float)(C47(POOL_PANEL_EXPAND_H)+h);}
 set_fpr(ctx,23,depth);set_fpr(ctx,31,x);set_fpr(ctx,30,y);set_fpr(ctx,expanded?29:24,w);set_fpr(ctx,expanded?28:27,h);
 guest_call(ctx,PSO3_Object_GetNormalizedCount,draw);set_fpr(ctx,1,(float)(C47(POOL_PANEL_ALPHA_SCALE)*ctx->fpr[1]));u32 alpha=(guest_call(ctx,SDK___cvt_fp2unsigned)&255)<<24;
 if(alpha){
  float mx=C47(POOL_PANEL_BORDER),my=C47(expanded?POOL_PANEL_BORDER_Y:POOL_PANEL_BORDER),left=(float)(mx+x),top=(float)(my+y),right=(float)((float)(x+w)-mx),bottom=(float)((float)(y+h)-my);
  g_w32(ctx,sp+STK_PANEL_STRIP,sp+STK_PANEL_VERTS);g_w32(ctx,sp+STK_PANEL_STRIP+4,sp+STK_PANEL_COLORS);g_w32(ctx,sp+STK_PANEL_STRIP+8,0);g_w32(ctx,sp+STK_PANEL_STRIP+12,4);
  const u32 rgb[]={0x6065,0x1840,0x1840,0x5560};float vertices[]={left,top,right,top,right,bottom,left,bottom};
  for(u32 i=0;i<8;++i)write_f32(ctx,sp+STK_PANEL_VERTS+i*4,vertices[i]);for(u32 i=0;i<4;++i)g_w32(ctx,sp+STK_PANEL_COLORS+i*4,alpha|rgb[i]);
  for(u32 i=0;i<4;++i)guest_call(ctx,PSO3_Vec2_ScaleAboutPivot,draw,sp+STK_PANEL_VERTS+i*8);
  set_fpr(ctx,1,g_f32(ctx,self+WINDOW_DEPTH));guest_call(ctx,PSO3_Gfx_DrawColoredStripRGBA,sp+STK_PANEL_STRIP,4,0x16);
 }
 guest_call(ctx,PSO3_Nj_Begin2D_8038D610,1);guest_call(ctx,PSO3_Nj_SetTexList_80388E20,g_u32(ctx,G_GAME_WINICON_TEXLIST));guest_call(ctx,PSO3_Nj_SetSpriteTexAndColor_8038D904,3,-1);
 float right=(float)(x+w),bottom=(float)(y+h),mx=C47(expanded?POOL_PANEL_EDGE_X_EXPANDED:POOL_PANEL_EDGE_X),my=C47(expanded?POOL_PANEL_EDGE_Y_EXPANDED:POOL_PANEL_BORDER_Y);
 float xs[]={x,(float)(mx+x),(float)(right-mx),right},ys[]={y,(float)(my+y),(float)(bottom-my),bottom};
 static const u8 cells[2][9][4]={
  {{2,0,3,1},{0,2,1,3},{1,0,2,1},{1,2,2,3},{0,1,1,2},{2,1,3,2},{1,1,2,2},{0,0,1,1},{2,2,3,3}},
  {{0,0,1,1},{2,0,3,1},{2,2,3,3},{0,2,1,3},{1,0,2,1},{1,2,2,3},{0,1,1,2},{2,1,3,2},{1,1,2,2}}
 };
 static const u16 uv[2][9][4]={
  {{POOL_UV_0_3125,POOL_UV_0_8125,POOL_UV_0_5625,POOL_UV_0_875},{POOL_UV_0_0,POOL_UV_0_9375,POOL_UV_0_25,POOL_UV_1_0},{POOL_UV_0_25,POOL_UV_0_8125,POOL_UV_0_3125,POOL_UV_0_875},{POOL_UV_0_25,POOL_UV_0_9375,POOL_UV_0_3125,POOL_UV_1_0},{POOL_UV_0_0,POOL_UV_0_875,POOL_UV_0_25,POOL_UV_0_9375},{POOL_UV_0_3125,POOL_UV_0_875,POOL_UV_0_5625,POOL_UV_0_9375},{POOL_UV_0_25,POOL_UV_0_875,POOL_UV_0_3125,POOL_UV_0_9375},{POOL_UV_0_0,POOL_UV_0_8125,POOL_UV_0_25,POOL_UV_0_875},{POOL_UV_0_3125,POOL_UV_0_9375,POOL_UV_0_5625,POOL_UV_1_0}},
  {{POOL_UV_0_5703125,POOL_UV_0_75,POOL_UV_0_7265625,POOL_UV_0_84375},{POOL_UV_0_7890625,POOL_UV_0_75,POOL_UV_0_9453125,POOL_UV_0_84375},{POOL_UV_0_7890625,POOL_UV_0_90625,POOL_UV_0_9453125,POOL_UV_1_0},{POOL_UV_0_5703125,POOL_UV_0_90625,POOL_UV_0_7265625,POOL_UV_1_0},{POOL_UV_0_7265625,POOL_UV_0_75,POOL_UV_0_7890625,POOL_UV_0_84375},{POOL_UV_0_7265625,POOL_UV_0_90625,POOL_UV_0_7890625,POOL_UV_1_0},{POOL_UV_0_5703125,POOL_UV_0_84375,POOL_UV_0_7265625,POOL_UV_0_90625},{POOL_UV_0_7890625,POOL_UV_0_84375,POOL_UV_0_9453125,POOL_UV_0_90625},{POOL_UV_0_7265625,POOL_UV_0_84375,POOL_UV_0_7890625,POOL_UV_0_90625}}
 };
 for(u32 i=0;i<9;++i){
  if(expanded){if(i==0){set_fpr(ctx,24,xs[1]);set_fpr(ctx,27,ys[1]);}else if(i==1){set_fpr(ctx,29,right);set_fpr(ctx,26,xs[2]);}else if(i==2){set_fpr(ctx,28,bottom);set_fpr(ctx,25,ys[2]);}}
  else{if(i==0){set_fpr(ctx,29,right);set_fpr(ctx,26,xs[2]);set_fpr(ctx,25,ys[1]);}else if(i==1){set_fpr(ctx,28,bottom);set_fpr(ctx,24,ys[2]);set_fpr(ctx,27,xs[1]);}}
  const u8* c=cells[expanded][i];write_f32(ctx,sp+STK_PANEL_QUAD,xs[c[0]]);write_f32(ctx,sp+STK_PANEL_QUAD+4,ys[c[1]]);write_f32(ctx,sp+STK_PANEL_QUAD+8,xs[c[2]]);write_f32(ctx,sp+STK_PANEL_QUAD+12,ys[c[3]]);for(u32 j=0;j<4;++j)write_f32(ctx,sp+STK_PANEL_UV+j*4,C47(uv[expanded][i][j]));guest_call(ctx,PSO3_Window_ScaleRect_801585A0,draw,sp+STK_PANEL_QUAD);set_fpr(ctx,1,depth);guest_call(ctx,PSO3_Nj_DrawSpriteQuad_8038D670,sp+STK_PANEL_QUAD);
 }
 guest_call(ctx,PSO3_Nj_End2D_8038D650);for(u32 i=0;i<9;++i){ctx->fpr[23+i]=saved_f[i];ctx->ps1[23+i]=saved_ps[i];}ctx->gpr[30]=saved30;ctx->gpr[31]=saved31;port_frame_leave(ctx,0x100);
}
/** 8014F664 PSO3_Window_DrawScaledPanelB (301 instructions). Draw the scaled gradient panel and its nine textured border/center quads in original order. */
void port_Window_DrawScaledPanelB(CPUState* ctx){panel47(ctx,0);}
/** 8014FB18 PSO3_Window_DrawScaledPanelA (310 instructions). Expand the window rectangle and draw its gradient plus nine textured panel quads. */
void port_Window_DrawScaledPanelA(CPUState* ctx){panel47(ctx,1);}
static void word_char47(CPUState* ctx,u32 c,u32 out,u32 len){guest_call(ctx,PSO3_Str_AppendChar,c,out,len);}
static void word_text47(CPUState* ctx,s32 id,u32 out,u32 len){guest_call(ctx,PSO3_Str_AppendTextId,(u32)id,out,len);}
static void word_dict47(CPUState* ctx,u32 offset,u32 out,u32 len){guest_call(ctx,PSO3_Str_AppendBounded,g_u32(ctx,g_u32(ctx,G_WORDSEL_STRING_TABLE)+offset),out,len);}
static void word_space47(CPUState* ctx,u32 out,u32 len){guest_call(ctx,PSO3_Str_AppendSpaceOrNewline,out,len);}
static void word_upper47(CPUState* ctx,u32 out){g_w8(ctx,out,guest_call(ctx,PSO3_Char_ToUpperLatin1,g_u8(ctx,out)));}
/** 801C7204 PSO3_WordSelect_BuildSentence (346 instructions). Assemble all six Word Select sentence forms with dictionary substitutions, grammatical prefixes and bounded output termination. */
void port_WordSelect_BuildSentence(CPUState* ctx){
 u32 s=ctx->gpr[3],out=ctx->gpr[4],lang=ctx->gpr[5],sp=port_frame_enter(ctx,0x40),len=sp+8;g_w32(ctx,len,0);s32 count=g_s16(ctx,s);
 if(!count){g_w8(ctx,out,0);ctx->gpr[3]=1;goto done_word;}
 switch(g_s16(ctx,s+2)){
 case 1:guest_call(ctx,PSO3_TextTable_DrawAndAppend,s,out,len);break;
 case 2:
  for(s32 i=0;i<count&&i<2;++i){if(i==1)word_char47(ctx,' ',out,len);word_text47(ctx,g_s16(ctx,s+4+i*2),out,len);}
  word_char47(ctx,'?',out,len);if(g_s16(ctx,s)>2){guest_call(ctx,PSO3_Str_FitsIn128_Thunk,out,len);word_text47(ctx,g_s16(ctx,s+8),out,len);}break;
 case 3:
  if(count>1){guest_call(ctx,PSO3_TextTableRef_Normalize,s,sp+12);g_w32(ctx,len,guest_call(ctx,PSO3_WordSelect_BuildSentence,sp+12,out,lang));}
  else word_text47(ctx,g_s16(ctx,s+4),out,len);break;
 case 4:{
  s32 head=g_s16(ctx,s+4);int indirect=0;if(head!=0x2C8)word_text47(ctx,head,out,len);
  if(head==0x2C7){word_char47(ctx,',',out,len);word_dict47(ctx,0xB1C,out,len);indirect=1;}
  else if(head>=0x68C&&head<=0x697){word_char47(ctx,',',out,len);word_dict47(ctx,0xB10,out,len);indirect=1;}
  else if(head==0x698){word_dict47(ctx,0xB10,out,len);indirect=1;}
  if(count>1){s32 id=g_s16(ctx,s+6);word_space47(ctx,out,len);if(!indirect)word_text47(ctx,id,out,len);else{u32 map=g_u32(ctx,g_u32(ctx,G_WORDSEL_INDIRECT_MAP_PTR));s32 key=g_s16(ctx,map+(u32)id*2-0xB58);word_dict47(ctx,(u32)key*4,out,len);}}
  if(count>2){word_space47(ctx,out,len);u32 index=guest_call(ctx,PSO3_Card_MapIdRange1,(u32)g_s16(ctx,s+8)),type=g_u8(ctx,g_u32(ctx,G_WORDSEL_WORD_TYPE_TABLE)+index);if(type==1||type==2){word_dict47(ctx,type==1?0x2008:0x200C,out,len);word_char47(ctx,' ',out,len);}guest_call(ctx,PSO3_TextTable_DrawById,s,(u32)g_s16(ctx,s+8),out,len);}
  if(count>3)word_text47(ctx,g_s16(ctx,s+10),out,len);word_upper47(ctx,out);break;
 }
 case 5:{
  s32 head=g_s16(ctx,s+4);guest_call(ctx,PSO3_TextTable_DrawById,s,(u32)head,out,len);int grammar;
  if(head==0x2C4)grammar=0;else if(head==0x2C7){grammar=2;word_char47(ctx,',',out,len);word_dict47(ctx,0xB1C,out,len);}
  else if(head>=0x68C&&head<=0x697){grammar=1;word_char47(ctx,',',out,len);word_dict47(ctx,0xB10,out,len);}
  else{grammar=3;word_upper47(ctx,out);}
  if(count>1){
   word_space47(ctx,out,len);u32 rules=g_u32(ctx,G_WORDSEL_GRAMMAR_RULES);s32 id=g_s16(ctx,s+6);int prefix=1;
   for(s32 i=0;i<g_s32(ctx,rules+4);++i)if(g_s16(ctx,g_u32(ctx,rules)+(u32)i*2)==id){prefix=0;break;}
   if(prefix){if(grammar==0)word_dict47(ctx,0x1B8C,out,len);else if(grammar==1)word_dict47(ctx,0x1B90,out,len);else if(grammar==3)word_dict47(ctx,0x1B98,out,len);word_space47(ctx,out,len);}
   u32 format=0;if(grammar==2){rules=g_u32(ctx,G_WORDSEL_GRAMMAR_RULES);for(s32 i=0;i<g_s32(ctx,rules+12);++i)if(g_s16(ctx,g_u32(ctx,rules+8)+(u32)i*2)==id){s32 key=g_s16(ctx,g_u32(ctx,rules+16)+(u32)i*2);format=g_u32(ctx,g_u32(ctx,G_WORDSEL_STRING_TABLE)+(u32)key*4);break;}}
   if(format)guest_call(ctx,PSO3_TextTable_FormatWithLevel,s,(u32)id,format,out,len);else guest_call(ctx,PSO3_TextTable_DrawById,s,(u32)id,out,len);
  }
  if(count>2)word_text47(ctx,g_s16(ctx,s+8),out,len);word_upper47(ctx,out);break;
 }
 case 6:guest_call(ctx,PSO3_Str_AppendTextIdList,s,out,len);break;
 }
 {u32 n=g_u32(ctx,len);g_w32(ctx,len,n+1);g_w8(ctx,out+n,0);ctx->gpr[3]=g_u32(ctx,len);}
 done_word:port_frame_leave(ctx,0x40);
}

/* Four-column selection grid object (fields), stack slots and constants of port_Float_ClampGap_Thunk. */
enum{SEL4_RECT=0x6C,/* rect passed to the clamp helper */ SEL4_Y=0x70,/* f32 y position of the cursor row */ SEL4_VIEW_F50=0x50,/* f32 */
 SEL4_COL=0x76,/* cursor column 0..3 */ SEL4_ROW=0x77,/* cursor row */ SEL4_COUNT=0x7A,/* number of entries */ SEL4_CLAMP_HELPER=0x90};
enum{STK_CLAMP_ZERO=8,STK_CLAMP_LIMIT=12,STK_INT_TO_FLOAT=16};
enum{POOL_SEL4_ROW_PITCH=0x5894,/* 40.0 */ POOL_SEL4_BASE=0x588C,/* 9.0 */ POOL_SEL4_16=0x5890,/* 16.0 */ POOL_SEL4_ORIGIN=0x5888,/* 81.0 */
 POOL_SEL4_ZERO=0x5884,/* 0.0 */ POOL_SEL4_MARGIN=0x5880/* 10.0 */};
#define INT_TO_DOUBLE_BIAS G_F64_INT_BIAS_803F37D0 /* f64 2^52+2^31 magic of the int-to-float conversion */
/** 80180784 PSO3_Float_ClampGap_Thunk (51 instructions). Place the cursor of a four-column selection grid on entry index (row = index/4, column = index%4), compute its y position (40.0 per row) and clamp the helper rectangle within the visible area. */
void port_Float_ClampGap_Thunk(CPUState* ctx){u32 s=ctx->gpr[3],sp=port_frame_enter(ctx,0x20);s32 index=ctx->gpr[4],n=g_s16(ctx,s+SEL4_COUNT);if(index>=n)index=n-1;g_w8(ctx,s+SEL4_ROW,index/4);g_w8(ctx,s+SEL4_COL,index%4);float row=cv47(ctx,sp+STK_INT_TO_FLOAT,(u32)g_s8(ctx,s+SEL4_ROW)^0x80000000u,INT_TO_DOUBLE_BIAS),v=ma47(ctx,C47(POOL_SEL4_ROW_PITCH),row,C47(POOL_SEL4_BASE),0,0);v=(float)(C47(POOL_SEL4_16)+v);write_f32(ctx,s+SEL4_Y,(float)(v-C47(POOL_SEL4_ORIGIN)));write_f32(ctx,sp+STK_CLAMP_ZERO,C47(POOL_SEL4_ZERO));v=(float)(g_f32(ctx,s+SEL4_VIEW_F50)-C47(POOL_SEL4_MARGIN));write_f32(ctx,sp+STK_CLAMP_LIMIT,(float)(v-C47(POOL_SEL4_16)));guest_call(ctx,PSO3_Float_ClampGap,g_u32(ctx,s+SEL4_CLAMP_HELPER),s+SEL4_RECT,sp+STK_CLAMP_ZERO);port_frame_leave(ctx,0x20);}
/* TCDeckEdit fields. */
enum{DECKEDIT_WIDGET_COUNT=0x130,DECKEDIT_OWNED_COUNTS=0x134,/* -> u32 owned count per card id */ DECKEDIT_CATEGORY_TOTALS=0x138,/* [0]=grand total, [1..5]=per action category */
 DECKEDIT_LAYOUT=0x6C,DECKEDIT_WIDGETS=0xC8,/* u32[25] widgets added by CloseWidget */ DECKEDIT_ADJUST_WIN=0xB4,DECKEDIT_LAYOUT_SLOTS=0x278};
/** 80279C80 PSO3_Card_GetActionCategoryOrDefault (51 instructions). Clear the 24-byte category table and sum, per action category, the owned counts of every catalogued card (categories 5 and -1 are skipped); the first word also accumulates the grand total. */
void port_Card_GetActionCategoryOrDefault(CPUState* ctx){u32 s=ctx->gpr[3];guest_call(ctx,SDK_memset,s+DECKEDIT_CATEGORY_TOTALS,0,24);if(g_u32(ctx,s+DECKEDIT_OWNED_COUNTS)){s32 ids[0x400];const s32 n=card_catalog_ids(ctx,ids,0x400);for(s32 i=0;i<n;++i){s32 id=(s16)ids[i];if(g_u32(ctx,g_u32(ctx,s+DECKEDIT_OWNED_COUNTS)+id*4)){s32 category=guest_call(ctx,PSO3_Card_GetActionCategory,id);if(category!=5&&category!=-1){u32 at=s+DECKEDIT_CATEGORY_TOTALS+category*4,count=g_u32(ctx,g_u32(ctx,s+DECKEDIT_OWNED_COUNTS)+id*4);g_w32(ctx,at,g_u32(ctx,at)+count);g_w32(ctx,s+DECKEDIT_CATEGORY_TOTALS,g_u32(ctx,s+DECKEDIT_CATEGORY_TOTALS)+g_u32(ctx,g_u32(ctx,s+DECKEDIT_OWNED_COUNTS)+id*4));}}}}}
#define DECKEDIT_SLOT_KINDS G_CDE_MODE_ELEM_TABLE /* u32[18]: layout kind per widget slot */
/** 8027A438 PSO3_TCDeckEdit_CloseWidget (52 instructions). Append a finished widget to the deck editor (up to 25), linking it into the next layout slot (up to 18); returns 0 and deletes it when the list is full. */
void port_TCDeckEdit_CloseWidget(CPUState* ctx){u32 s=ctx->gpr[3],card=ctx->gpr[4];if(!card){ctx->gpr[3]=0;return;}if(g_s32(ctx,s+DECKEDIT_WIDGET_COUNT)>25){guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,card);ctx->gpr[3]=0;return;}if(g_s32(ctx,s+DECKEDIT_LAYOUT_SLOTS)<18){u32 p=guest_call(ctx,PSO3_Object_GetB8,card);guest_call(ctx,PSO3_LayoutElem_SetKind4,g_u32(ctx,s+DECKEDIT_LAYOUT)+CCAE_LAYER_ELEM,g_u32(ctx,DECKEDIT_SLOT_KINDS+g_u32(ctx,s+DECKEDIT_LAYOUT_SLOTS)*4),p?p+CCAE_LAYER_ELEM:0,0);g_w32(ctx,s+DECKEDIT_LAYOUT_SLOTS,g_u32(ctx,s+DECKEDIT_LAYOUT_SLOTS)+1);}g_w32(ctx,s+DECKEDIT_WIDGETS+g_u32(ctx,s+DECKEDIT_WIDGET_COUNT)*4,card);g_w32(ctx,s+DECKEDIT_WIDGET_COUNT,g_u32(ctx,s+DECKEDIT_WIDGET_COUNT)+1);ctx->gpr[3]=1;}
/** 8027D794 PSO3_TCDeckEdit_OpenAdjustDeckWithScroll (52 instructions). Run deck adjustment and refresh counts, snapshot and scrollbar after completion. */
void port_TCDeckEdit_OpenAdjustDeckWithScroll(CPUState* ctx){u32 s=ctx->gpr[3];if(!g_u32(ctx,s+DECKEDIT_ADJUST_WIN)){u32 p=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x67C);if(p)p=guest_call(ctx,PSO3_TAdjustDeck_Ctor,p,s,g_u32(ctx,s+0xBC));g_w32(ctx,s+DECKEDIT_ADJUST_WIN,p);}u32 p=g_u32(ctx,s+DECKEDIT_ADJUST_WIN);if(p&&guest_call(ctx,PSO3_Object_Check674Is4,p)){guest_call(ctx,PSO3_BattleStats_ScrambleAndGetCardCount,s);guest_call(ctx,PSO3_GetBattleStats_Thunk,s);guest_call(ctx,PSO3_Card_GetActionCategoryOrDefault,s);guest_call(ctx,PSO3_TCDeckEdit_SnapshotDeck,s,g_u32(ctx,s+DECKEDIT_SELECTED),0);guest_call(ctx,PSO3_TAeScrollBar_Create,s);guest_call(ctx,PSO3_TCDeckEdit_SetState618,s,7);guest_call(ctx,PSO3_PushState624,s,2);release47(ctx,s+DECKEDIT_ADJUST_WIN,PSO3_UIObject_MarkForDelete_80017B74);}}
/* Deck slot list: s16 card ids (-1 = empty), reconciled against a per-card count table copied to the stack. */
enum{DECKSLOTS_IDS=0x14,STK_IDS_COPY=8,STK_COUNTS_COPY=0x6C};
/** 802A16A4 PSO3_Mem_MoveThunk5 (53 instructions). Rebuild the 50-entry card id list from a copy of the per-card counts: each repeated id consumes one count, ids with no count left are dropped; returns 1 when the list changed. */
void port_Mem_MoveThunk5(CPUState* ctx){u32 s=ctx->gpr[3],counts=ctx->gpr[4],sp=port_frame_enter(ctx,0xC40);guest_call(ctx,SDK_memmove,sp+STK_COUNTS_COPY,counts,0xBC4);guest_call(ctx,SDK_memmove,sp+STK_IDS_COPY,s+DECKSLOTS_IDS,100);for(u32 i=0;i<50;++i)g_w16(ctx,s+DECKSLOTS_IDS+i*2,-1);u32 out=0,changed=0;for(u32 i=0;i<50;++i){s32 id=g_s16(ctx,sp+STK_IDS_COPY+i*2);if(i==0)g_w16(ctx,s+DECKSLOTS_IDS+(out++)*2,id);else{u32 at=sp+STK_COUNTS_COPY+(u32)id*4,n=g_u32(ctx,at)-1;g_w32(ctx,at,n);if((s32)n>=0)g_w16(ctx,s+DECKSLOTS_IDS+(out++)*2,id);else changed=1;}}port_frame_leave(ctx,0xC40);ctx->gpr[3]=changed;}
/* TCShopDeckSequence fields. */
enum{SHOPDECK_TIMER=0x30,/* frames since open */ SHOPDECK_CHILD=0x44,SHOPDECK_YESNO_WIN=0x3C};
/** 8027149C PSO3_TCShopDeckSequence_OnClose (53 instructions). Close the sequence after about 90 frames, or as soon as any pad button, confirm or cancel is pressed; releases the child window and the sequence itself. */
void port_TCShopDeckSequence_OnClose(CPUState* ctx){u32 s=ctx->gpr[3];if(!guest_call(ctx,g_u32(ctx,g_u32(ctx,s+OBJ_VTABLE)+VT_SLOT10),s))return;s32 old_timer=g_s32(ctx,s+SHOPDECK_TIMER);g_w32(ctx,s+SHOPDECK_TIMER,(u32)old_timer+1);int close=old_timer>90;const u32 pad_tests[]={PSO3_TShopSequence_Pad_Test10,PSO3_TShopSequence_Pad_Test20,PSO3_TShopSequence_Pad_Test40,PSO3_TShopSequence_Pad_Test80,PSO3_TShopWindowBase_IsConfirmPressed,PSO3_TShopSequence_IsCancelPressed};for(u32 i=0;i<6&&!close;++i)close=guest_call(ctx,pad_tests[i],s)!=0;if(close){release47(ctx,s+SHOPDECK_CHILD,PSO3_UIObject_MarkForDelete_80017B74);guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,s);}}
/* AePackage tables (48 slots each) at one guest base address, and r13-relative globals. */
#define AEPKG_TABLES G_AEPKG_TABLES
enum{AEPKG_FLAGS=0xFC,/* set to 1 */ AEPKG_SHORT_TABLE=0xC0,/* 15 entries */ AEPKG_BUFFERS=0x1BC,/* freed with SysFree */ AEPKG_OBJECTS=0x27C/* freed with operator delete */};
#define SD_AEPKG_SELECTED (-0x3BAC)
#define SD_AEPKG_CURRENT (-0x3BB0)
#define SD_AEPKG_CTOR_ARG (-0x66C0)
/** 802F1368 PSO3_AePackage_Create (53 instructions). Reset the 48-slot AePackage tables, delete the previous package object and create a new one (0x5C bytes) under parent. */
void port_AePackage_Create(CPUState* ctx){u32 parent=ctx->gpr[3],base=AEPKG_TABLES;g_w32(ctx,SMALL_DATA(SD_AEPKG_SELECTED),0);for(u32 i=0;i<48;++i){g_w32(ctx,base+i*4,0);g_w32(ctx,base+AEPKG_FLAGS+i*4,1);g_w32(ctx,base+AEPKG_BUFFERS+i*4,0);g_w32(ctx,base+AEPKG_OBJECTS+i*4,0);}for(u32 i=0;i<15;++i)g_w32(ctx,base+AEPKG_SHORT_TABLE+i*4,0);release47(ctx,SMALL_DATA(SD_AEPKG_CURRENT),PSO3_UIObject_MarkForDelete_80017B74);u32 p=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x5C);if(p)p=guest_call(ctx,PSO3_AePackage_Ctor,p,parent,g_u32(ctx,SMALL_DATA(SD_AEPKG_CTOR_ARG)),0);g_w32(ctx,SMALL_DATA(SD_AEPKG_CURRENT),p);}
/* Card-collection packet (command 0xBC, 0x2FC bytes) layout and the received message fields. */
enum{PKT_CMD=0,PKT_FLAG=1,PKT_SEAT=2,PKT_SIZE=4,PKT_PAYLOAD=8,CARDMSG_SEAT=8,CARDMSG_DEST=9,SENDCARD_PAYLOAD_SIZE=0x2F1,SENDCARD_PACKET_SIZE=0x2FC,SENDCARD_CMD=0xBC};
/** 802A1964 PSO3_SendCardCollection (53 instructions). When the request seat matches our seat in a card battle, send the (unscrambled) 0x2F1-byte card collection to the requested destination as a 0xBC game command, then re-scramble it. */
void port_SendCardCollection(CPUState* ctx){u32 s=ctx->gpr[3];guest_call(ctx,PSO3_ByteSwap16At2_Thunk49,s);if(!guest_call(ctx,PSO3_Scene_IsCardBattle_8022D79C)||g_s8(ctx,s+CARDMSG_SEAT)!=g_s32(ctx,G_GAME_HUD_SEAT))return;u32 packet=guest_call(ctx,PSO3_SysAlloc2_8002C6BC,SENDCARD_PACKET_SIZE);if(!packet)return;u32 stats=guest_call(ctx,PSO3_GetBattleStats,0);guest_call(ctx,PSO3_BattleStats_Unscramble,stats);u32 data=guest_call(ctx,PSO3_Object_GetAt4B,stats);guest_call(ctx,SDK_memmove,packet+PKT_PAYLOAD,data,SENDCARD_PAYLOAD_SIZE);g_w8(ctx,packet+PKT_PAYLOAD,1);g_w8(ctx,packet+PKT_CMD,SENDCARD_CMD);g_w8(ctx,packet+PKT_FLAG,0);g_w16(ctx,packet+PKT_SEAT,g_s8(ctx,s+CARDMSG_SEAT));g_w32(ctx,packet+PKT_SIZE,SENDCARD_PACKET_SIZE);guest_call(ctx,PSO3_Net_DispatchAndSendGameCommandAlt,packet,(u32)g_s8(ctx,s+CARDMSG_DEST));guest_call(ctx,PSO3_SysFreeIfNotNull_8002C674,packet);guest_call(ctx,PSO3_BattleStats_Scramble,stats);}
enum{REL4_WIN_98=0x98,REL4_WIN_A0=0xA0,REL4_WIN_9C=0x9C,REL4_WIN_A4=0xA4};
/** 8027AE60 PSO3_Widget_ReleaseFour (54 instructions). Destroy (virtual slot +8, delete flag 1) and clear the four child widgets in the order 0x98, 0xA0, 0x9C, 0xA4. */
void port_Widget_ReleaseFour(CPUState* ctx){u32 s=ctx->gpr[3];const u32 offsets[]={REL4_WIN_98,REL4_WIN_A0,REL4_WIN_9C,REL4_WIN_A4};for(u32 i=0;i<4;++i){u32 p=g_u32(ctx,s+offsets[i]);if(p){guest_call(ctx,g_u32(ctx,g_u32(ctx,p+OBJ_VTABLE)+VT_DTOR),p,1);g_w32(ctx,s+offsets[i],0);}}}
/* Card list header {items,count}; item {s16 id, s32 owned count}; card record kind; window entry count. */
enum{CARDLIST_COUNT=4,CARDITEM_COUNT=4,CARDREC_KIND=0x44,CARDSORT_ENTRY_COUNT=0x76};
/** 802A0750 PSO3_CardSort_TestRecordAgainstFilter (54 instructions). Walk the owned-card list and add each card whose record kind passes the filter to the window; if nothing was added, clear the selected entry, then refresh the window helper. */
void port_CardSort_TestRecordAgainstFilter(CPUState* ctx){u32 s=ctx->gpr[3],list=ctx->gpr[4],filter=ctx->gpr[5],a=ctx->gpr[6],b=ctx->gpr[7];if(!list)return;u32 item=g_u32(ctx,list);for(u32 i=0;i<g_u32(ctx,list+CARDLIST_COUNT);++i,item+=8){s32 owned_count=g_s32(ctx,item+CARDITEM_COUNT),id=(s16)g_u32(ctx,item);if(owned_count>0){u32 record=guest_call(ctx,PSO3_CardTable_GetRecordById_8023D5C8,id);if(record&&guest_call(ctx,PSO3_CardSort_KindMatchesFilter,s,(u32)g_s8(ctx,record+CARDREC_KIND),filter))guest_call(ctx,PSO3_TWindow_SetCardNameAndOwnedInEntry,s,record,owned_count,id,a,b);}}if(g_s16(ctx,s+CARDSORT_ENTRY_COUNT)<=0)guest_call(ctx,PSO3_TWindow_SetItemNameCFromEntry,s,-1);guest_call(ctx,PSO3_TWindow_UpdateHelper88,s);}
/** 80168554 PSO3_Progress_ComputeRatio (55 instructions). Clamp animated progress after removing the leading dimensions and normalizing by the trailing dimensions. */
void port_Progress_ComputeRatio(CPUState* ctx){u32 s=ctx->gpr[3],rect=ctx->gpr[4];double a=ctx->fpr[1],b=ctx->fpr[2],c=ctx->fpr[3],d=ctx->fpr[4];guest_call(ctx,PSO3_Progress_ComputeFromCount,s,rect);float top=C47(POOL_F32_1_0),v=ctx->fpr[1];if(v>=top){set_fpr(ctx,1,top);return;}float sum=(float)(g_f32(ctx,rect+8)+g_f32(ctx,rect+12)),lead=(float)(a+b);v=(float)(v*sum);v=(float)(v-lead);if(v<=C47(POOL_F32_0_0))v=C47(POOL_F32_0_0);else{v=(float)(v/(float)(c+d));if(v>=top)v=top;}set_fpr(ctx,1,v);}
/* Environment sound object fields: three levels clamped to 0..ENVSND_MAX_LEVEL, built from the input fields. */
enum{ENVSND_STATE=4,ENVSND_ARG_D=8,ENVSND_ARG_A=12,ENVSND_ARG_B=16,ENVSND_ARG_C=20,
 ENVSND_LEVEL_A=0x28,ENVSND_LEVEL_B=0x30,ENVSND_LEVEL_C=0x38,ENVSND_IN_3C=0x3C,ENVSND_IN_40=0x40,ENVSND_IN_44=0x44,ENVSND_IN_48=0x48,
 ENVSND_IN_50=0x50,ENVSND_IN_54=0x54,ENVSND_IN_58=0x58,ENVSND_IN_60=0x60,ENVSND_MAX_LEVEL=127,ENVSND_CENTER=64};
#define ENVSND_UNSET 0x88888888
/** 8014CCF8 PSO3_EnvSound_ComputeLevels (55 instructions). Compute the three environment sound levels (A = sum of four inputs + 127 + the owner bonus at +0x280, B = 64 minus two inputs, C = 64 + two inputs) and clamp each to 0..127. */
void port_EnvSound_ComputeLevels(CPUState* ctx){u32 s=ctx->gpr[3];g_w32(ctx,s+ENVSND_LEVEL_A,g_u32(ctx,s+ENVSND_IN_3C)+g_u32(ctx,s+ENVSND_IN_40)+g_u32(ctx,s+ENVSND_IN_44)+g_u32(ctx,s+ENVSND_IN_48)+ENVSND_MAX_LEVEL);g_w32(ctx,s+ENVSND_LEVEL_B,ENVSND_CENTER-g_u32(ctx,s+ENVSND_IN_50)-g_u32(ctx,s+ENVSND_IN_54));g_w32(ctx,s+ENVSND_LEVEL_C,g_u32(ctx,s+ENVSND_IN_60)+ENVSND_CENTER+g_u32(ctx,s+ENVSND_IN_58));g_w32(ctx,s+ENVSND_LEVEL_A,g_u32(ctx,s+ENVSND_LEVEL_A)+g_u32(ctx,g_u32(ctx,s)+0x280));const u32 offsets[]={ENVSND_LEVEL_A,ENVSND_LEVEL_B,ENVSND_LEVEL_C};for(u32 i=0;i<3;++i){s32 n=g_s32(ctx,s+offsets[i]);if(n<0)g_w32(ctx,s+offsets[i],0);if(g_s32(ctx,s+offsets[i])>ENVSND_MAX_LEVEL)g_w32(ctx,s+offsets[i],ENVSND_MAX_LEVEL);}}
/* TCCAeObjDeck fields. DECKOBJ_IDS is an s16 list (entry 0 is never removed). */
enum{DECKOBJ_IDS=0x44,DECKOBJ_COUNT=0xAC,DECKOBJ_SUMMARY_WIN=0xB8,DECKOBJ_FLAGS=0x348,DECKOBJ_FLAG_SUMMARY_DIRTY=8};
/** 802EB034 PSO3_TCCAeObjDeck_RefreshSummaryFromCount (57 instructions). Remove card id from the deck list (from entry 1 on), shifting later entries down; then recount and refresh the summary text, or just mark the summary dirty when refresh is 0. Returns 1 if removed. */
void port_TCCAeObjDeck_RefreshSummaryFromCount(CPUState* ctx){u32 s=ctx->gpr[3],refresh=ctx->gpr[5];s32 id=(s16)ctx->gpr[4],n=g_s32(ctx,s+DECKOBJ_COUNT);for(s32 i=1;i<n;++i)if(g_s16(ctx,s+DECKOBJ_IDS+i*2)==id){for(s32 j=i;j<g_s32(ctx,s+DECKOBJ_COUNT)-1;++j)g_w16(ctx,s+DECKOBJ_IDS+j*2,g_s16(ctx,s+DECKOBJ_IDS+2+j*2));g_w16(ctx,s+DECKOBJ_IDS-2+g_u32(ctx,s+DECKOBJ_COUNT)*2,0);g_w32(ctx,s+DECKOBJ_COUNT,g_u32(ctx,s+DECKOBJ_COUNT)-1);if(refresh){guest_call(ctx,PSO3_TCCAeObjDeck_CountCardsByType,s);guest_call(ctx,PSO3_TCCAeObjDeck_RefreshSummaryText,s);}else g_w32(ctx,s+DECKOBJ_FLAGS,g_u32(ctx,s+DECKOBJ_FLAGS)|DECKOBJ_FLAG_SUMMARY_DIRTY);ctx->gpr[3]=1;return;}ctx->gpr[3]=0;}
/* TCCAeObjBidCard fields; icon table (one object per icon id) at BIDCARD_ICON_TABLE. */
enum{BIDCARD_LAYER=0x2C,BIDCARD_ICON=0x33,BIDCARD_TEXT_ARG=0x34,BIDCARD_TEXTBOX=0x38,BIDCARD_TEXT_ID=0x3C};
#define BIDCARD_ICON_TABLE G_BIDCARD_ICON_TABLE
/** 802F0C68 PSO3_TCCAeObjBidCard_SetupLayout (59 instructions). Attach the card to its layout layer: right-aligned text, the boxed text (when set) and the icon element, then mark the object updated. */
void port_TCCAeObjBidCard_SetupLayout(CPUState* ctx){u32 s=ctx->gpr[3],layer=ctx->gpr[4];if(!layer)return;g_w32(ctx,s+BIDCARD_LAYER,layer);guest_call(ctx,PSO3_LayoutElem_SetTextRightAligned,layer?layer+CCAE_LAYER_ELEM:0,3,g_u32(ctx,s+BIDCARD_TEXT_ARG));u32 p=g_u32(ctx,s+BIDCARD_TEXTBOX);if(p&&g_u32(ctx,s+BIDCARD_TEXT_ID)){g_w32(ctx,p,g_u32(ctx,s+BIDCARD_TEXT_ID));g_w32(ctx,g_u32(ctx,s+BIDCARD_TEXTBOX)+4,-1);g_w32(ctx,g_u32(ctx,s+BIDCARD_TEXTBOX)+8,2);layer=g_u32(ctx,s+BIDCARD_LAYER);guest_call(ctx,PSO3_LayoutElem_SetTextBoxed_80224D64,layer?layer+CCAE_LAYER_ELEM:0,2,g_u32(ctx,s+BIDCARD_TEXTBOX));}s32 icon=g_s8(ctx,s+BIDCARD_ICON);if(icon){p=g_u32(ctx,BIDCARD_ICON_TABLE+(u32)icon*4);if(p)guest_call(ctx,PSO3_LayoutElem_SetKind4,g_u32(ctx,s+BIDCARD_LAYER)+CCAE_LAYER_ELEM,7,p+CCAE_LAYER_ELEM,0);}guest_call(ctx,PSO3_Object_Set20One,s);}
#define SD_MSGLOG_TEXT (-0x4F64)
#define SD_MSGLOG_HEAP (-0x4F68)
/** 80170A68 PSO3_MsgLog_SetPendingText (59 instructions). Replace the pending message-log text: free the old copy, then copy text into a heap block, prefixing a 9 + language letter (E/J) escape when it has none. */
void port_MsgLog_SetPendingText(CPUState* ctx){u32 text=ctx->gpr[3],p=g_u32(ctx,SMALL_DATA(SD_MSGLOG_TEXT));if(p){guest_call(ctx,PSO3_Heap_FreeTo,g_u32(ctx,SMALL_DATA(SD_MSGLOG_HEAP)),p);g_w32(ctx,SMALL_DATA(SD_MSGLOG_TEXT),0);}if(!text)return;u32 prefix=guest_call(ctx,PSO3_Text_IsLangEscape,text),n=guest_call(ctx,PSO3_Str_Len256,text)+1+(prefix?2:0);p=guest_call(ctx,PSO3_Heap_AllocFrom_8009E8B4,g_u32(ctx,SMALL_DATA(SD_MSGLOG_HEAP)),n);while(!p){guest_call(ctx,PSO3_Heap_FreeTo_Thunk,0);p=guest_call(ctx,PSO3_Heap_AllocFrom_8009E8B4,g_u32(ctx,SMALL_DATA(SD_MSGLOG_HEAP)),n);}g_w32(ctx,SMALL_DATA(SD_MSGLOG_TEXT),p);if(prefix){g_w8(ctx,p,9);g_w8(ctx,p+1,g_u32(ctx,G_GAME_FONT_SINGLE_BYTE_OK)?'E':'J');p+=2;n-=2;}guest_call(ctx,SDK_strncpy,p,text,n);}
#define RANGE_TABLES G_RANGE_TABLES /* table of {low,high} range pointers, selected by kind (and by the owner index for kinds 3, 4, 6) */
enum{RANGE_FIXED=0x3F8,RANGE_KIND3=0x414,RANGE_KIND4=0x468,RANGE_KIND6=0x4BC,RANGE_OWNER_INDEX=0x288};
/** 8014B754 PSO3_Table_LookupRangeOffset (60 instructions). Map offset into a {low,high} range chosen by mode 0 and kind; returns low+offset when it lies within the range, else -1. */
void port_Table_LookupRangeOffset(CPUState* ctx){u32 s=ctx->gpr[3],range_ptr=0,base=RANGE_TABLES;s32 mode=ctx->gpr[4],kind=ctx->gpr[5],offset=ctx->gpr[6];if(mode==0){if(kind>=0&&kind<=2||kind==5)range_ptr=g_u32(ctx,base+RANGE_FIXED+(u32)kind*4);else if(kind==3||kind==4||kind==6){s32 index=g_s32(ctx,s+RANGE_OWNER_INDEX);if(index>=0&&index<21)range_ptr=g_u32(ctx,base+(kind==3?RANGE_KIND3:kind==4?RANGE_KIND4:RANGE_KIND6)+index*4);}}u32 result=-1;if(range_ptr&&offset>=0){u32 low=g_u32(ctx,range_ptr),high=g_u32(ctx,range_ptr+4);if(offset<=(s32)(high-low))result=low+offset;}ctx->gpr[3]=result;}
/* Rng fields (named in readability round 3). */
enum {
    RNGOBJ_OUT_92 = 0x92,   /* u16 output cleared next to RNGOBJ_OUT_90 */
};

/** 8014D1A8 PSO3_Rng_NextLCG_Thunk5 (60 instructions). Initialise an environment sound object from four arguments (levels 127/64/unset), clear its other fields and, when argument A is 0, run the NextLCG_Thunk4 follow-up with the state set to -1. */
void port_Rng_NextLCG_Thunk5(CPUState* ctx){u32 s=ctx->gpr[3],a=ctx->gpr[4],b=ctx->gpr[5],c=ctx->gpr[6],d=ctx->gpr[7];g_w32(ctx,s+ENVSND_STATE,0);g_w32(ctx,s+ENVSND_ARG_D,d);g_w32(ctx,s+ENVSND_ARG_A,a);g_w32(ctx,s+ENVSND_ARG_B,b);g_w32(ctx,s+ENVSND_ARG_C,c);const u32 zeros[]={0x1C,0x20,0x38,0x3C,0x40,0x44,0x48,0x4C,0x50,0x54,0x58,0x60,0x64,0x6C,0x70,0x74,0x78,0x7C,0x80,0x84,0x98,0x94,0x88};g_w32(ctx,s+ENVSND_LEVEL_A,ENVSND_MAX_LEVEL);g_w32(ctx,s+0x24,ENVSND_UNSET);g_w32(ctx,s+ENVSND_LEVEL_B,ENVSND_CENTER);g_w32(ctx,s+0x2C,ENVSND_UNSET);g_w32(ctx,s+0x34,ENVSND_UNSET);for(u32 i=0;i<sizeof zeros/sizeof zeros[0];++i)g_w32(ctx,s+zeros[i],0);g_w32(ctx,s+0x68,ENVSND_UNSET);g_w16(ctx,s+0x8C,0x3F00);g_w16(ctx,s+0x90,0);g_w16(ctx,s+RNGOBJ_OUT_92,0);write_f32(ctx,s+0x9C,C47(POOL_F32_NEG_1_0_C));if(!g_u32(ctx,s+ENVSND_ARG_A)){g_w32(ctx,s+ENVSND_STATE,-1);guest_call(ctx,PSO3_Rng_NextLCG_Thunk4,s);}ctx->gpr[3]=0;}

#define SD_CURRENT_IDENTITY (-0x5410)
/** 8011B56C PSO3_GetCurrentIdentity (22 instructions). Select the battle identity or the current global identity. */
void port_GetCurrentIdentity(CPUState* ctx){u32 id=ctx->gpr[3];ctx->gpr[3]=guest_call(ctx,PSO3_Battle_IsScene0EAnd440CIs1)?guest_call(ctx,PSO3_GetIdentityObj,id==65535?0:id):g_u32(ctx,SMALL_DATA(SD_CURRENT_IDENTITY));}
/* Per-pad state table (stride 0x50, bit 2 = cancel); the shop sequence keeps its player object at SHOPSEQ_PLAYER. */
#define PAD_STATE_TABLE G_PAD_STATE_TABLE_804A2940
enum{PAD_STATE_STRIDE=0x50,SHOPSEQ_PLAYER=0x24,SHOPSEQ_TEXTBUF=0x28};
/** 8012F1C4 PSO3_TShopSequence_IsCancelPressed (23 instructions). Test player cancel first, then the shared stick input. */
void port_TShopSequence_IsCancelPressed(CPUState* ctx){u32 slot=guest_call(ctx,PSO3_Get3CC,g_u32(ctx,ctx->gpr[3]+SHOPSEQ_PLAYER));ctx->gpr[3]=(g_u32(ctx,PAD_STATE_TABLE+slot*PAD_STATE_STRIDE)&2)?1:guest_call(ctx,PSO3_Pad_IsPressedWithStick,G_PAD_RECORD_COPY,2)!=0;}
/* TTextBuf200 (0x210 bytes): 0x200-byte text buffer at +4, read/write pointers at +0x204/+0x208, message page window at +0x20C. */
#define VTABLE_TTextBuf200 G_VTABLE_TTEXT_BUF200
enum{TEXTBUF_TEXT=4,TEXTBUF_TEXT_SIZE=0x200,TEXTBUF_WORD_204=0x204,TEXTBUF_WORD_208=0x208,TEXTBUF_WINDOW=0x20C};
/** 8012E870 PSO3_TTextBuf200_Ctor (23 instructions). Initialize the fixed text buffer and owned window reference. */
void port_TTextBuf200_Ctor(CPUState* ctx){u32 s=ctx->gpr[3];g_w32(ctx,s,VTABLE_TTextBuf200);g_w32(ctx,s+TEXTBUF_WINDOW,0);guest_call(ctx,SDK_memset,s+TEXTBUF_TEXT,0,TEXTBUF_TEXT_SIZE);g_w32(ctx,s+TEXTBUF_WORD_204,0);g_w32(ctx,s+TEXTBUF_WORD_208,0);ctx->gpr[3]=s;}
/** 802EBBB4 PSO3_TCCAeObjDeck_Dtor (24 instructions). Destroy deck layers and its base before optional deallocation. */
void port_TCCAeObjDeck_Dtor(CPUState* ctx){u32 s=ctx->gpr[3],del=ctx->gpr[4];if(s){g_w32(ctx,s+OBJ_VTABLE,VTABLE_TCCAeObjDeck);guest_call(ctx,PSO3_TCCAeObjDeck_DestroyLayer,s);guest_call(ctx,PSO3_TObject_Dtor,s,0);if((s16)del>0)guest_call(ctx,PSO3_Heap_Free,s);}ctx->gpr[3]=s;}
#define WARPCTL_ACTIVE 1u
enum{WARPCTL_SLOT=4};
/** 802EA71C PSO3_TObjPlayer_GetBySlot_Thunk2 (24 instructions). Apply warp flags to a live player or clear the fallback active bit. */
void port_TObjPlayer_GetBySlot_Thunk2(CPUState* ctx){u32 s=ctx->gpr[3],p=guest_call(ctx,PSO3_TObjPlayer_GetBySlot_800D7910,g_u32(ctx,s+WARPCTL_SLOT));if(p)guest_call(ctx,PSO3_TObjMapWarp_SetAndClearFlags,p);else if(g_s32(ctx,s+WARPCTL_SLOT)<4)guest_call(ctx,PSO3_Battle_ClearActiveBit,g_u32(ctx,s+WARPCTL_SLOT));else g_w32(ctx,s,g_u32(ctx,s)&~WARPCTL_ACTIVE);}
/** 802EA77C PSO3_TObjPlayer_ClearWarpFlags (24 instructions). Clear live-player warp flags or restore its fallback active bit. */
void port_TObjPlayer_ClearWarpFlags(CPUState* ctx){u32 s=ctx->gpr[3],p=guest_call(ctx,PSO3_TObjPlayer_GetBySlot_800D7910,g_u32(ctx,s+WARPCTL_SLOT));if(p)guest_call(ctx,PSO3_TObjAreaWarp_ClearAndOrFlags,p);else if(g_s32(ctx,s+WARPCTL_SLOT)<4)guest_call(ctx,PSO3_Battle_SetActiveBit,g_u32(ctx,s+WARPCTL_SLOT));else g_w32(ctx,s,g_u32(ctx,s)|WARPCTL_ACTIVE);}
#define NPCTALK_TABLE_AREA0 G_NPCTALK_TABLE_AREA0
#define NPCTALK_TABLE_OTHER G_NPCTALK_TABLE_OTHER
/** 8012EBA4 PSO3_NpcTalk_NewForArea (24 instructions). Select the area's NPC talk resource and create its window. */
void port_NpcTalk_NewForArea(CPUState* ctx){u32 id=ctx->gpr[3],table=guest_call(ctx,PSO3_Area_GetCurrent)==0?NPCTALK_TABLE_AREA0:NPCTALK_TABLE_OTHER;guest_call(ctx,PSO3_NpcTalk_New,g_u32(ctx,table+id*4));}
/** 8012EF58 PSO3_TShopSequence_Ctor (24 instructions). Construct the shop base and allocate its owned text buffer. */
void port_TShopSequence_Ctor(CPUState* ctx){u32 s=ctx->gpr[3],a=ctx->gpr[4],b=ctx->gpr[5];guest_call(ctx,PSO3_TShopWindowBase_Ctor,s,a,b);g_w32(ctx,s+OBJ_VTABLE,VTABLE_TShopSequence);g_w32(ctx,s,g_u32(ctx,G_TSHOPSEQUENCE_CLASS_PTR));u32 p=guest_call(ctx,PSO3_SysAlloc_8002C654,0x210);if(p)p=guest_call(ctx,PSO3_TTextBuf200_Ctor,p);g_w32(ctx,s+SHOPSEQ_TEXTBUF,p);ctx->gpr[3]=s;}
#define SLOT_LISTS G_SLOT_LISTS
enum{SLOT_LIST_STRIDE=0xCC,MAX_CARD_ID=0x2F0};
/** 802C4FA8 PSO3_Slot_ValidateAndProcess (25 instructions). Validate player slot and card ID before the short-list lookup. */
void port_Slot_ValidateAndProcess(CPUState* ctx){s32 slot=ctx->gpr[3],id=(s16)ctx->gpr[4];u32 raw_id=ctx->gpr[4];if(slot<0||slot>=4||id<0||id>MAX_CARD_ID){ctx->gpr[3]=0;return;}guest_call(ctx,PSO3_List_ContainsShort2,SLOT_LISTS+slot*SLOT_LIST_STRIDE,raw_id);}
enum{POOL_CARDOBJ_ONE=0x3FEC,/* 1.0 */ POOL_CARDOBJ_ZERO=0x3FF8/* 0.0 */};
/** 8024F134 PSO3_CardObj_ApplyDisplayAndAe (25 instructions). Reset animation, position, scale and layer display parameters. */
void port_CardObj_ApplyDisplayAndAe(CPUState* ctx){u32 s=ctx->gpr[3];guest_call(ctx,PSO3_AeAnim_SetMode_Thunk,s);set_fpr(ctx,1,C47(POOL_CARDOBJ_ONE));set_fpr(ctx,2,ctx->fpr[1]);guest_call(ctx,PSO3_CardObj_SetXY18_8024F2E0,s);set_fpr(ctx,1,C47(POOL_CARDOBJ_ONE));set_fpr(ctx,2,ctx->fpr[1]);guest_call(ctx,PSO3_CardObj_SetScale28_8024F2CC,s);set_fpr(ctx,1,C47(POOL_CARDOBJ_ZERO));guest_call(ctx,PSO3_Object_SetFloat24,s);set_fpr(ctx,1,C47(POOL_CARDOBJ_ONE));guest_call(ctx,PSO3_Ae_SetF30_8024F298,s);}
/** 802EAE7C PSO3_TCCAeObjDeck_CreateThunk (25 instructions). Forward deck header, cards and optional attached object into creation. */
void port_TCCAeObjDeck_CreateThunk(CPUState* ctx){u32 s=ctx->gpr[3],arg=ctx->gpr[4],p=g_u32(ctx,s+0x1C),extra=p?guest_call(ctx,PSO3_TCDeckEdit_GetCardObj_Thunk3,p):0;guest_call(ctx,PSO3_TCCAeObjDeck_CreateWithCtor,g_u32(ctx,s+0x10),g_u32(ctx,s+0x1C),arg,s+0x24,s+0x44,extra,0);}
#define TCCAEOBJDECK_SIZE 0x34C
/** 802EBC14 PSO3_TCCAeObjDeck_Create (26 instructions). Allocate a deck object from a packed deck record. */
void port_TCCAeObjDeck_Create(CPUState* ctx){u32 a=ctx->gpr[3],b=ctx->gpr[4],data=ctx->gpr[5],p=guest_call(ctx,PSO3_Heap_Alloc_80134514,TCCAEOBJDECK_SIZE);if(p)p=guest_call(ctx,PSO3_TCCAeObjDeck_Ctor,p,a,a,b,data,data+0x14,g_u32(ctx,data+0x78),data+0x7C);ctx->gpr[3]=p;}
/** 8012E808 PSO3_TTextBuf200_Dtor (26 instructions). Close the owned message window and conditionally free the text buffer. */
void port_TTextBuf200_Dtor(CPUState* ctx){u32 s=ctx->gpr[3],del=ctx->gpr[4];if(s){g_w32(ctx,s,VTABLE_TTextBuf200);release47(ctx,s+TEXTBUF_WINDOW,PSO3_Window_Close);if((s16)del>0)guest_call(ctx,PSO3_SysFree_8002C634,s);}ctx->gpr[3]=s;}
enum{CAEOBJCARD_STATE=0x48,/* 1 = counted card */ CAEOBJCARD_FLAGS=0x49,CAEOBJCARD_COUNT=0x40};
/** 802F0894 PSO3_TCCAeObjCard_Decrement (26 instructions). Decrement a nonempty editable card count and mark it changed. */
void port_TCCAeObjCard_Decrement(CPUState* ctx){u32 s=ctx->gpr[3];if(g_u8(ctx,s+CAEOBJCARD_STATE)!=1||!guest_call(ctx,PSO3_TCCAeObjCard_HasCount,s)){ctx->gpr[3]=0;return;}g_w16(ctx,s+CAEOBJCARD_COUNT,g_s16(ctx,s+CAEOBJCARD_COUNT)-1);guest_call(ctx,PSO3_Object_Set20One,s);ctx->gpr[3]=1;}
/** 8012DDFC PSO3_TCShopDeckSequence_Create (26 instructions). Allocate the NPC's deck-shop sequence with its global parent. */
void port_TCShopDeckSequence_Create(CPUState* ctx){u32 data=ctx->gpr[3],p=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x44);if(p)p=guest_call(ctx,PSO3_TCShopDeckSequence_Ctor,p,g_u32(ctx,G_WEIGHT_OWNER_PTR),data);ctx->gpr[3]=p;}
enum{BSTATS_CARD_SLOTS=0x12E0,BSTATS_SLOT_STRIDE=0x84,STK_CARD_COUNTS=8};
/** 802999A0 PSO3_BattleStats_SyncCardSlots (26 instructions). Snapshot inventory counts and synchronize all twenty-five opponent deck records. */
void port_BattleStats_SyncCardSlots(CPUState* ctx){u32 s=ctx->gpr[3],sp=port_frame_enter(ctx,0xBE0);guest_call(ctx,PSO3_CardCount_DumpAll,s,sp+STK_CARD_COUNTS);u32 stats=guest_call(ctx,PSO3_GetBattleStats,s);if(stats)for(u32 i=0;i<25;++i)guest_call(ctx,PSO3_Mem_MoveThunk5,stats+BSTATS_CARD_SLOTS+i*BSTATS_SLOT_STRIDE,sp+STK_CARD_COUNTS);port_frame_leave(ctx,0xBE0);}
/** 8012E5B4 PSO3_TShopSequence_ShowExpandedText (27 instructions). Expand message macros into the owned buffer and queue the resulting line. */
void port_TShopSequence_ShowExpandedText(CPUState* ctx){u32 s=ctx->gpr[3],text=ctx->gpr[4],flags=ctx->gpr[5];if(g_u32(ctx,s+TEXTBUF_WINDOW)){guest_call(ctx,SDK_memset,s+TEXTBUF_TEXT,0,TEXTBUF_TEXT_SIZE);guest_call(ctx,PSO3_TShopSequence_ExpandTextMacros,s,text,s+TEXTBUF_TEXT);guest_call(ctx,PSO3_TWindowMessagePage_AddNextLine_Thunk,g_u32(ctx,s+TEXTBUF_WINDOW),s+TEXTBUF_TEXT,flags|0x80);}}
/** 8012EDBC PSO3_TShopSequence_OnClose (32 instructions). Restore shortcut UI, player motion and the NPC preset when the shop closes. */
void port_TShopSequence_OnClose(CPUState* ctx){u32 s=ctx->gpr[3];if(!g_u32(ctx,s+SHOPSEQ_PLAYER))return;guest_call(ctx,PSO3_TShopSequence_OpenShortcutUi,s);u32 id=guest_call(ctx,PSO3_TObjFieldBase_GetU16_1C_8000F0E0,g_u32(ctx,s+SHOPSEQ_PLAYER));guest_call(ctx,PSO3_Window_ApplyPreset_ThunkA,id&65535);if(guest_call(ctx,PSO3_Mode_StubbedModeFlag)!=1)for(u32 i=0;i<12;++i){u32 p=guest_call(ctx,PSO3_TObjPlayer_GetBySlot_800D7910,i);if(p)guest_call(ctx,PSO3_TObj_ClearMotionAndSetVolume,p);}guest_call(ctx,PSO3_TObjMotion_ClearFlags30_Thunk,g_u32(ctx,s+SHOPSEQ_PLAYER));}
/** 8012EE48 PSO3_TShopSequence_OnOpen (32 instructions). Set shop motion state, hide shortcut UI and apply the NPC preset. */
void port_TShopSequence_OnOpen(CPUState* ctx){u32 s=ctx->gpr[3],p=g_u32(ctx,s+SHOPSEQ_PLAYER);if(!p){ctx->gpr[3]=0;return;}guest_call(ctx,PSO3_TObjPlayer_SetMotionWeaponFields,p);if(guest_call(ctx,PSO3_Mode_StubbedModeFlag)!=1)for(u32 i=0;i<12;++i){p=guest_call(ctx,PSO3_TObjPlayer_GetBySlot_800D7910,i);if(p)guest_call(ctx,PSO3_TObjPlayer_SetFlag30_2000000AndNotify,p);}u32 id=guest_call(ctx,PSO3_TObjFieldBase_GetU16_1C_8000F0E0,g_u32(ctx,s+SHOPSEQ_PLAYER));guest_call(ctx,PSO3_Window_ApplyPreset_ThunkB,id&65535);guest_call(ctx,PSO3_TShopSequence_CloseShortcutUi,s);}
/** 802EBD6C PSO3_TCCAeObjDeck_CreateWithCtor (32 instructions). Allocate a deck and preserve all seven constructor arguments. */
void port_TCCAeObjDeck_CreateWithCtor(CPUState* ctx){u32 a=ctx->gpr[3],b=ctx->gpr[4],c=ctx->gpr[5],d=ctx->gpr[6],e=ctx->gpr[7],f=ctx->gpr[8],g=ctx->gpr[9],p=guest_call(ctx,PSO3_Heap_Alloc_80134514,TCCAEOBJDECK_SIZE);if(p)p=guest_call(ctx,PSO3_TCCAeObjDeck_Ctor,p,a,b,c,d,e,f,g);ctx->gpr[3]=p;}
/** 802F0940 PSO3_TCCAeObjCard_SetupLayout (33 instructions). Attach the card layout and select its status badge from card flags. */
void port_TCCAeObjCard_SetupLayout(CPUState* ctx){u32 s=ctx->gpr[3],p=ctx->gpr[4];guest_call(ctx,PSO3_TCCAeObjBidCard_SetupLayout,s,p);p=guest_call(ctx,PSO3_TCCAeObjCardBase_Get_2C,s);if(p){u32 flags=g_u8(ctx,s+CAEOBJCARD_FLAGS);if(flags&0x12)guest_call(ctx,PSO3_LayoutElem_SetKind2_8024EFA4,p+CCAE_LAYER_ELEM,13,15);else if(flags&8)guest_call(ctx,PSO3_LayoutElem_SetKind2_8024EFA4,p+CCAE_LAYER_ELEM,13,21);else guest_call(ctx,PSO3_LayoutElem_Clear_8024EEE4,p+CCAE_LAYER_ELEM,13);}}
/** 8012EED0 PSO3_TShopSequence_Dtor (34 instructions). Destroy the owned text object through its vtable and then destroy the shop base. */
void port_TShopSequence_Dtor(CPUState* ctx){u32 s=ctx->gpr[3],del=ctx->gpr[4];if(s){g_w32(ctx,s+OBJ_VTABLE,VTABLE_TShopSequence);u32 p=g_u32(ctx,s+SHOPSEQ_TEXTBUF);if(p){guest_call(ctx,g_u32(ctx,g_u32(ctx,p)+VT_DTOR),p,1);g_w32(ctx,s+SHOPSEQ_TEXTBUF,0);}guest_call(ctx,PSO3_TShopWindowBase_Dtor,s,0);if((s16)del>0)guest_call(ctx,PSO3_Heap_Free,s);}ctx->gpr[3]=s;}
/** 802EBB24 PSO3_TCCAeObjDeck_Update (36 instructions). Refresh dirty deck summaries and update the protected-deck badge. */
void port_TCCAeObjDeck_Update(CPUState* ctx){u32 s=ctx->gpr[3];if(g_u32(ctx,s+DECKOBJ_FLAGS)&DECKOBJ_FLAG_SUMMARY_DIRTY){guest_call(ctx,PSO3_TCCAeObjDeck_CountCardsByType,s);guest_call(ctx,PSO3_TCCAeObjDeck_RefreshSummaryText,s);g_w32(ctx,s+DECKOBJ_FLAGS,g_u32(ctx,s+DECKOBJ_FLAGS)&~(u32)DECKOBJ_FLAG_SUMMARY_DIRTY);if(g_u32(ctx,s+DECKOBJ_SUMMARY_WIN)){if(guest_call(ctx,PSO3_Object_Get348Bit1,s))guest_call(ctx,PSO3_LayoutElem_SetKind2_8024EFA4,g_u32(ctx,s+DECKOBJ_SUMMARY_WIN)+CCAE_LAYER_ELEM,0x60,0x45);else guest_call(ctx,PSO3_LayoutElem_Clear_8024EEE4,g_u32(ctx,s+DECKOBJ_SUMMARY_WIN)+CCAE_LAYER_ELEM,0x60);}}}
/** 8012E418 PSO3_TShopSequence_ExpandTextMacros (40 instructions). Expand angle-bracket macros while retaining the original invalid-greater-than spin. */
void port_TShopSequence_ExpandTextMacros(CPUState* ctx){u32 s=ctx->gpr[3],text=ctx->gpr[4],out=ctx->gpr[5];guest_call(ctx,PSO3_Object_Set204,s,text,out);while(!guest_call(ctx,PSO3_Object_Test204Byte,s)){u32 c=guest_call(ctx,PSO3_Object_ReadByteAdvance,s);if((s8)c=='<')guest_call(ctx,PSO3_State_CompareAndDispatch,s,c);else if((s8)c=='>'){for(;;){}}else guest_call(ctx,PSO3_TShopSequence_AppendChar,s,c);}guest_call(ctx,PSO3_TShopSequence_AppendChar,s,0);ctx->gpr[3]=out;}
#define PLAYTIME_TIME_STRUCT G_CHAR_TIME_RECORD
enum{STK_TIME_START=12,STK_TIME_NOW=8,GAMEDATA_PLAYTIME=12};
/** 80119A04 PSO3_Profile_UpdatePlaytimeAndTimestamp (45 instructions). Update the calendar timestamp and accrue elapsed time for each active profile. */
void port_Profile_UpdatePlaytimeAndTimestamp(CPUState* ctx){u32 s=ctx->gpr[3];if(g_s32(ctx,G_STORY_MODE_WORD_EZ)!=1){guest_call(ctx,PSO3_UpdatePlaytime,s);return;}u32 sp=port_frame_enter(ctx,0x20);guest_call(ctx,PSO3_Time_ToSecondsSince2000,PLAYTIME_TIME_STRUCT,sp+STK_TIME_START);guest_call(ctx,PSO3_GetCalendarTime,PLAYTIME_TIME_STRUCT);guest_call(ctx,PSO3_Time_ToSecondsSince2000,PLAYTIME_TIME_STRUCT,sp+STK_TIME_NOW);for(u32 i=0;i<4;++i){u32 p=guest_call(ctx,PSO3_GetCurrentGameData,i);if(p)g_w32(ctx,p+GAMEDATA_PLAYTIME,g_u32(ctx,p+GAMEDATA_PLAYTIME)+g_u32(ctx,sp+STK_TIME_NOW)-g_u32(ctx,sp+STK_TIME_START));}u32 result=s?g_u32(ctx,s+GAMEDATA_PLAYTIME):0;port_frame_leave(ctx,0x20);ctx->gpr[3]=result;}
/** 802F1180 PSO3_Object_DeleteTwo (46 instructions). Release both global card-cache arrays and reset their counters. */
void port_Object_DeleteTwo(CPUState* ctx){u32 base=AEPKG_TABLES;g_w32(ctx,SMALL_DATA(SD_AEPKG_CURRENT),0);for(u32 i=0;i<48;++i){u32 o=i*4;g_w32(ctx,base+o,0);g_w32(ctx,base+AEPKG_FLAGS+o,1);release47(ctx,base+AEPKG_BUFFERS+o,PSO3_SysFree_8002C634);release47(ctx,base+AEPKG_OBJECTS+o,PSO3_OperatorDelete_800A546C);}for(u32 i=0;i<15;++i)g_w32(ctx,base+AEPKG_SHORT_TABLE+i*4,0);g_w32(ctx,SMALL_DATA(SD_AEPKG_SELECTED),0);ctx->gpr[3]=60;}
/** 802717E4 PSO3_TCShopDeckSequence_State3_HandleYesNo (51 instructions). Close the yes/no menu and advance to its accepted or cancelled state. */
void port_TCShopDeckSequence_State3_HandleYesNo(CPUState* ctx){u32 s=ctx->gpr[3],p=g_u32(ctx,s+SHOPDECK_YESNO_WIN);if(p&&guest_call(ctx,PSO3_TWindowBase_GetFlag2,p)){u32 choice=guest_call(ctx,PSO3_Window_GetCurrentEntry,g_u32(ctx,s+SHOPDECK_YESNO_WIN));if(choice<=1){release47(ctx,s+SHOPDECK_YESNO_WIN,PSO3_Window_Close);guest_call(ctx,PSO3_TShopWindowBase_Set_20,s,choice?7:6);}}else if(g_u32(ctx,s+SHOPDECK_YESNO_WIN)&&guest_call(ctx,PSO3_TWindowBase_GetFlag4,g_u32(ctx,s+SHOPDECK_YESNO_WIN))){release47(ctx,s+SHOPDECK_YESNO_WIN,PSO3_Window_Close);guest_call(ctx,PSO3_TShopWindowBase_Set_20,s,7);}}
